"""SDL书籍操作：右键（长按）打开面板、收藏与收藏页、删除文件需确认。 / SDL book actions: right click (long press) opens the sheet, favorites and the favorites page, deleting needs confirmation."""
import os,pathlib,subprocess,sys,tempfile
with tempfile.TemporaryDirectory() as folder:
    root=pathlib.Path(folder);books=root/'books';books.mkdir();state=root/'state';state.mkdir()
    for name in ('a.txt','b.txt'):(books/name).write_text('测试。\n',encoding='utf-8')
    frames=[]
    def run(script):
        capture=root/'frames';capture.mkdir(exist_ok=True)
        for f in capture.glob('*.pgm'):f.unlink()
        r=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT="library,"+script,PN_SIM_FRAME_DIR=str(capture)),capture_output=True,text=True,timeout=60)
        assert r.returncode==0,(r.stdout,r.stderr)
        assert 'used=0 live=0' in r.stdout,r.stdout
        files=sorted(capture.glob("*.pgm"));assert files
        frames.append(files[-1].read_bytes().split(b"\n",3)[3])
        return r.stdout
    COVER='rtap:100:520';FAVORITE='tap:300:960';DELETE='tap:300:1060';CONFIRM='tap:500:940';CANCEL='tap:150:940';CLOSE='tap:300:300';FAVORITES='tap:300:190'
    run('quit');unmarked=frames[-1]
    out=run(','.join((COVER,FAVORITE,CLOSE,FAVORITES,'quit')))
    for line in ('actions open index=0 status=0 favorite=0','actions command=2 status=0 active=1 favorite=1','actions command=4 status=0 active=0','favorites_page start=0 count=1'):assert line in out,(line,out)
    # 收藏与取消的封面像素确实改变，重启后仍然正确。/ Cover pixels change on toggle and stay correct after restarting.
    run('quit');marked=frames[-1]
    def badge(image):return b''.join(image[y*684+54:y*684+82] for y in range(276,304))
    assert badge(unmarked)!=badge(marked)
    run('tap:600:190,tap:496:338,quit');marked_list=frames[-1]
    # 再次打开：已收藏；取消收藏。/ Reopen: already a favorite; remove it.
    out=run(','.join((COVER,FAVORITE,CLOSE,'quit')));assert 'actions open index=0 status=0 favorite=1' in out and 'actions command=2 status=0 active=1 favorite=0' in out,out
    assert badge(frames[-1])==badge(unmarked)
    run('tap:600:190,tap:496:338,quit');unmarked_list=frames[-1]
    def list_badge(image):return b''.join(image[y*684+76:y*684+106] for y in range(279,309))
    assert list_badge(marked_list)!=list_badge(unmarked_list)
    # 删除：先进确认页，取消不删；确认才删。/ Delete: the confirmation page first, cancel keeps the file, confirm deletes it.
    out=run(','.join((COVER,DELETE,CANCEL,CLOSE,'quit')));assert (books/'a.txt').exists() and 'actions command=3 status=0 active=1' in out,out
    out=run(','.join((COVER,DELETE,CONFIRM,'quit')));assert not (books/'a.txt').exists() and (books/'b.txt').exists() and 'actions command=5 status=0 active=0' in out,out
    # 原省略号位置恢复为普通开书，长按已另有真实持有旅程。/ The former ellipsis area opens the book normally; actual held contacts are tested separately.
    out=run('tap:180:300,back,quit');assert 'library_open name=b.txt' in out and 'actions open' not in out,out
    # 加载系统字体（持有媒体只读租约）时仍可成功删除书籍，避免WRITE租约返回BUSY。
    # Deleting a book must still succeed when the system font holds a media read lease (preventing WRITE BUSY failures).
    import shutil
    fonts=root/'fonts';fonts.mkdir()
    src_font=pathlib.Path(__file__).resolve().parents[1]/'assets'/'fonts'/'HarmonyOS_Sans_SC_Regular.ttf'
    assert src_font.is_file(),src_font
    shutil.copy2(src_font,fonts/'HarmonyOS_Sans_SC_Regular.ttf')
    (books/'c.txt').write_text('带系统字体删除测试。\n',encoding='utf-8')
    r=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state),'--font-dir',str(fonts)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT='library,'+','.join((COVER,DELETE,CONFIRM,'quit'))),capture_output=True,text=True,timeout=60)
    assert r.returncode==0 and 'used=0 live=0' in r.stdout,(r.stdout,r.stderr)
    assert not (books/'b.txt').exists() and (books/'c.txt').exists() and 'actions command=5 status=0 active=0' in r.stdout,r.stdout
    nested=books/'待删目录'/'嵌套';nested.mkdir(parents=True)
    sample=nested/'示例.txt';sample.write_text('仅用于删除回归。',encoding='utf-8')
    folder_hold='tap:340:242,tap:488:483,press:340:242,wait:720,release:340:242'
    # 默认可选目录，标题收起后原热区失效，再点恢复。/ Folder picker starts visible, and title taps hide and restore its target.
    out=run(folder_hold+',tap:150:940,window-close')
    assert 'shelf folder confirmation status=0' in out and sample.exists(),out
    out=run('tap:72:100,press:340:242,wait:720,release:340:242,window-close')
    assert 'library folder_hidden=1 status=0' in out and 'shelf folder confirmation' not in out,out
    out=run('tap:72:100,'+folder_hold+',tap:150:940,window-close')
    assert 'library folder_hidden=0 status=0' in out and 'shelf folder confirmation status=0' in out,out
    assert sample.exists() and (books/'c.txt').exists()
    out=run(folder_hold+',tap:500:940,window-close')
    assert 'shelf folder confirmation status=0' in out,out
    assert not nested.parent.exists() and (books/'c.txt').exists(),out
    # 超过 8 项时目录弹窗支持 2 列×4 行翻页与第 2 页筛选。/ Folder modal paginates cleanly in 2x4 grid and filters page-2 folders.
    for idx in range(1, 10):
        d = books / f'分组{idx:02d}'
        d.mkdir(exist_ok=True)
        (d / f'b{idx:02d}.txt').write_text('目录分页测试。\n', encoding='utf-8')
    # 点目录胶囊 → 下一页 → 选中第 2 页第 1 项（索引 8）→ 再次打开目录弹窗点上一页并取消。
    # Tap folder pill -> Next page -> select page-2 item 0 (index 8) -> reopen, Prev page, Cancel.
    out = run('tap:340:242,tap:488:810,tap:196:483,tap:340:242,tap:196:810,tap:600:390,window-close')
    assert 'shelf_folder index=8 status=0' in out, out
    # 24 个目录加“全部”占四页；末页只有一项。/ 24 folders plus All need four pages, with one entry on the last.
    for idx in range(10,25):
        d=books/f'分组{idx:02d}'
        d.mkdir()
        (d/f'b{idx:02d}.txt').write_text('分页边界。\n',encoding='utf-8')
    out=run('tap:340:242,'+'tap:488:810,'*3+'tap:488:810,tap:196:483,tap:340:242,tap:196:810,tap:488:483,window-close')
    assert 'folder_page page=4 total=24 focus=24 status=0' in out,out
    assert 'shelf_folder index=24 status=0' in out and 'library_page first=b24.txt count=1' in out,out
    assert 'shelf_folder index=17 status=0' in out and 'library_page first=b17.txt count=1' in out,out
    out=run('tap:340:242,key:1,key-home,tap:340:242,key:3,key-home,window-close')
    assert 'shelf_folder index=24 status=0' in out and 'shelf_folder index=0 status=0' in out,out
print('actions window: long press sheet, favorites toggle and page, confirmed delete (with and without system font) and unobstructed cover passed')
