"""SDL进度跳转面板：打开、步进只改草稿、确认后可返回跳转前位置、取消不移动。 / SDL progress jump panel: open, stepping edits the draft, a confirmed jump can be undone, cancel does not move."""
import os,pathlib,re,subprocess,sys,tempfile,zipfile
with tempfile.TemporaryDirectory() as folder:
    root=pathlib.Path(folder);books=root/'books';books.mkdir();state=root/'state'
    (books/'a.txt').write_text(''.join(f'第{i}段：文字沿着清晰的行列展开，调整字距和段落间距，找到舒服的阅读节奏。\n' for i in range(600)),encoding='utf-8')
    def run(script):
        r=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT="library,"+script),capture_output=True,text=True,timeout=120)
        assert r.returncode==0,(r.stdout,r.stderr)
        assert 'used=0 live=0' in r.stdout,r.stdout
        return r.stdout
    # 点页脚右侧打开面板；+10两次再确认；返回跳转前位置。/ Tap the footer's right side to open; +10 twice, confirm, then return to the pre-jump position.
    out=run('enter,tap:540:1180,tap:540:690,tap:540:690,tap:300:860,mark-return,back,quit,quit')
    assert re.findall(r'^jump_ui command=13 status=0 active=1 draft=(\d+)$',out,re.MULTILINE)==['10','20'],out
    for line in ('jump_ui open status=0','jump_ui command=2 status=0 active=0','bookmark_return status=0'):
        assert line in out,(line,out)
    # 取消：不移动，面板关闭。/ Cancel: no move and the panel closes.
    out=run('enter,jump,tap:540:690,back,mark-return,back,quit')
    assert 'jump_ui command=1 status=0 active=0' in out and 'bookmark_return status=0' not in out,out
    # 两个跨取整边界的触点都取松手值；滑出轨道再回来仍取消。/ Both contacts use the release value across a rounding boundary; leaving the track cancels even after re-entry.
    for start,end in ((466,474),(469,470)):
        out=run(f'enter,tools,tap:420:980,pnt:swipe {start} 528 {end} 528 380,back,back,quit')
        assert re.findall(r'^jump_ui command=\d+ status=0 active=1 draft=(\d+)$',out,re.MULTILINE)==['71'],out
        assert 'library_position offset=0' in out and 'jump_ui command=1 status=0 active=0' in out,out
    out=run('enter,tools,tap:420:980,press:466:528,move:466:600,release:474:528,back,back,quit')
    assert re.findall(r'^jump_ui command=(\d+)',out,re.MULTILINE)==['1'],out
    # 接触中显示临时值，离轨后回到原草稿，随后新触点采用松手坐标。/ Show a transient value during contact and restore the draft on exit; the next contact uses its release coordinate.
    out=run('enter,jump,press:180:528,wait:360,move:342:528,wait:360,move:342:600,wait:360,move:420:528,release:600:528,wait:300,press:466:528,release:470:528,wait:300,back,back,quit')
    values=re.findall(r'^jump_preview value=(\d+) settled=0 status=0',out,re.MULTILINE)
    assert values==['24','50','0'],out
    assert re.findall(r'^jump_ui command=\d+ status=0 active=1 draft=(\d+)$',out,re.MULTILINE)==['71'],out
    assert 'box=0,288,684,352' in out and 'library_position offset=0' in out,out
    # 翻页之后返回点失效，不能再跳回原位置。/ Turning a page expires the return point, preventing a return to the old location.
    out=run('enter,jump,tap:540:690,tap:300:860,next,mark-return,back,quit')
    assert 'jump_ui command=2 status=0 active=0' in out and 'library_turn pointer=0 status=0' in out,out
    assert 'bookmark_return status=0' not in out,out
    # 竖排双栏：原底部不打开跳转而触发翻页；左右两侧栏均可打开跳转；确认后底部返回条仍可回到跳转前位置。
    # Vertical dual-rail: old bottom edge turns instead of jumping; both left and right rails open jump; bottom return bar returns cleanly.
    out=run('enter,styles,tap:250:540,style-apply,tap:500:1190,back,quit')
    assert 'jump_ui open' not in out and 'library_turn pointer=1 status=0' in out,out
    out=run('enter,tap:48:600,back,tap:636:600,tap:540:690,tap:300:860,tap:100:1190,back,quit')
    assert out.count('jump_ui open status=0')==2,out
    assert 'jump_ui command=1 status=0 active=0' in out,out
    assert 'jump_ui command=2 status=0 active=0' in out,out
    assert 'bookmark_return status=0' in out,out
    # 单一 spine 的确认位置必须随百分比前进，重开由实际进度恢复。/ Reopen after each toolbar jump to verify persisted positions within one spine.
    books=root/'single';books.mkdir();state=root/'single-state'
    with zipfile.ZipFile(books/'a.epub','w') as epub:
        epub.writestr('mimetype','application/epub+zip')
        epub.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        epub.writestr('book.opf','<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">jump-fixture</dc:identifier><dc:title>Fixture</dc:title></metadata><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>')
        epub.writestr('a.xhtml','<html xmlns="http://www.w3.org/1999/xhtml"><body>'+''.join(f'<p>河岸记录 {i:04d}。</p>' for i in range(240))+'</body></html>')
    def opened_element(output):
        match=re.search(r'epub_library_position path=a.xhtml element=(\d+)',output)
        assert match,output
        return int(match[1])
    def jump(x):
        output=run(f'enter,tools,tap:420:980,tap:{x}:528,tap:342:862,back,quit')
        assert 'jump_ui command=2 status=0 active=0' in output,output
        return opened_element(output)
    first=jump(342);middle=jump(652);last=jump(32)
    assert first<middle<last and opened_element(run('enter,back,quit'))==first
print('jump window: horizontal & vertical rail entry, draft stepping, confirm with return, and cancel passed')
