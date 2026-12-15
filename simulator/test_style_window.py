"""排版草稿预览/取消/应用与重启。 / Typesetting draft preview/cancel/apply and restart."""
import os
import pathlib
import subprocess
import sys
import tempfile
with tempfile.TemporaryDirectory() as directory:
    root = pathlib.Path(directory)
    books = root / "books"
    books.mkdir()
    (books / "book.txt").write_text("Read Pico typesetting changes preserve the anchor.\n" * 300, encoding="utf8")
    args = [sys.argv[1], "--library", str(books), "--state-dir", str(root / "state")]
    script = "enter,next,styles,style-plus,style-preview,style-form,style-cancel,styles,style-plus,style-down,style-down,style-down,style-down,style-plus,style-apply,back,quit"
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_LIBRARY_SCRIPT="library,"+script)
    result = subprocess.run(args, capture_output=True, text=True, env=env, timeout=30)
    assert result.returncode == 0, (result.stdout, result.stderr)
    assert "style_ui command=1 status=0" in result.stdout and "style_ui command=3 status=0 active=0" in result.stdout and "style_ui command=2 status=0 active=0" in result.stdout, result.stdout
    env["PN_SIM_LIBRARY_SCRIPT"] = "library,continue,styles,style-cancel,back,quit"
    reopened = subprocess.run(args, capture_output=True, text=True, env=env, timeout=30)
    assert "style_ui open status=0 pixels=44" in result.stdout, result.stdout
    assert reopened.returncode == 0 and "style_ui open status=0 pixels=46" in reopened.stdout and "used=0 live=0" in reopened.stdout, (reopened.stdout, reopened.stderr)
    assert "tracking=5" in result.stdout, result.stdout
    # 从真实保存载荷检查第七项，避免仅凭运行日志判断恢复。/ Check the actual saved payload for the seventh field rather than inferring restore from logs.
    import struct
    snapshots=list((root / 'state').glob('*.style.*'))
    assert snapshots
    assert any(b'PNTS' in p.read_bytes() and struct.unpack_from('<H',p.read_bytes(),p.read_bytes().index(b'PNTS')+52)[0]==5 for p in snapshots)
    # 明确保留旧字号34的单书设置，不因新默认44而重置。/ Preserve an explicit per-book size of 34 rather than resetting it to the new default of 44.
    # previous脚本发送左箭头，在表单中减少当前字段。/ The previous script sends Left, which decrements the current form field.
    env['PN_SIM_LIBRARY_SCRIPT'] = 'library,continue,styles,' + 'previous,' * 6 + 'style-apply,back,quit'
    legacy = subprocess.run(args, capture_output=True, text=True, env=env, timeout=30)
    assert legacy.returncode == 0 and 'style_ui command=2 status=0 active=0 preview=0 pixels=34' in legacy.stdout and 'used=0 live=0' in legacy.stdout, (legacy.stdout, legacy.stderr)
    env['PN_SIM_LIBRARY_SCRIPT'] = 'library,continue,styles,style-cancel,back,quit'
    legacy_reopen = subprocess.run(args, capture_output=True, text=True, env=env, timeout=30)
    assert legacy_reopen.returncode == 0 and 'style_ui open status=0 pixels=34' in legacy_reopen.stdout and 'used=0 live=0' in legacy_reopen.stdout, (legacy_reopen.stdout, legacy_reopen.stderr)
    standalone_env = dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_INPUT_SCRIPT="styles,style-plus,style-preview,style-form,style-cancel,styles,style-plus,style-apply,quit")
    single = subprocess.run([sys.argv[1], "--book", str(books / "book.txt"), "--state-dir", str(root / "single")], capture_output=True, text=True, env=standalone_env, timeout=30)
    assert single.returncode == 0 and "style_ui command=2 status=0 active=0" in single.stdout and "used=0 live=0" in single.stdout, (single.stdout, single.stderr)
print("style window: real preview/cancel/apply and durable reopen passed")

# EPUB与TXT复用同一中文表单，检查真实磁盘载荷。/ EPUB and TXT share the Chinese form; inspect actual disk payloads.
import zipfile
with tempfile.TemporaryDirectory() as directory:
    root=pathlib.Path(directory); books=root/'books'; books.mkdir(); book=books/'book.epub'
    with zipfile.ZipFile(book,'w',compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr('mimetype','application/epub+zip',compress_type=zipfile.ZIP_STORED)
        z.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OPS/book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        z.writestr('OPS/book.opf','<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="2.0" unique-identifier="uid"><metadata><d:title>排版设置测试</d:title><d:identifier id="uid">style-test</d:identifier></metadata><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>')
        z.writestr('OPS/a.xhtml','<html xmlns="http://www.w3.org/1999/xhtml"><body>'+ '<p>首行缩进，行间距，段落间距，字间距。阅读设置预览和取消。</p>'*150 +'</body></html>')
    for mode in ('--book','--library'):
        state=root/('single' if mode=='--book' else 'library')
        script_var='PN_SIM_INPUT_SCRIPT' if mode=='--book' else 'PN_SIM_LIBRARY_SCRIPT'
        prefix='' if mode=='--book' else 'enter,'
        suffix='quit' if mode=='--book' else 'back,quit'
        def run(script):
            env=dict(os.environ,SDL_VIDEODRIVER='dummy',**{script_var:(('library,' if mode=='--library' else '')+prefix+script+suffix)})
            result=subprocess.run([sys.argv[1],mode,str(book if mode=='--book' else books),'--state-dir',str(state)],capture_output=True,text=True,env=env,timeout=40)
            assert result.returncode==0 and 'used=0 live=0' in result.stdout,(result.stdout,result.stderr)
            return result
        run('tap:520:40,style-plus,style-preview,style-form,style-cancel,')
        assert not list(state.glob('*.style.*'))
        # 将舒适默认缩进2改为1，并同时核查字号及字距落盘。/ Change the comfort indent from two to one and verify saved size and tracking together.
        result=run('styles,style-plus,style-down,style-down,style-down,previous,style-down,style-plus,style-preview,style-form,style-apply,')
        assert 'style_ui command=2 status=0 active=0' in result.stdout,result.stdout
        snapshots=list(state.glob('*.style.*')); assert snapshots
        payload=snapshots[0].read_bytes(); at=payload.index(b'PNTS')
        assert struct.unpack_from('<H',payload,at+40)[0]==46 and struct.unpack_from('<H',payload,at+46)[0]==1 and struct.unpack_from('<H',payload,at+52)[0]==5
        before={p.name:p.read_bytes() for p in snapshots}
        run('styles,style-plus,style-preview,window-close,')
        assert {p.name:p.read_bytes() for p in state.glob('*.style.*')}==before
print('EPUB styles: standalone/library pointer entry, draft preview/cancel/apply, durable fields and preview-close passed')

# 阅读线：TXT/EPUB共用设置，正文有线、页脚像素不变，取消/关闭恢复与重开持久化。 / Guides share settings across TXT/EPUB, alter only body pixels, and preserve cancellation/reopen behavior.
with tempfile.TemporaryDirectory() as directory:
    root=pathlib.Path(directory)
    for kind in ('txt','epub'):
        books=root/kind;books.mkdir();state=root/(kind+'-state')
        if kind=='txt':
            (books/'book.txt').write_text('第三章 山中来信\n'+'阅读线跟随真实文字行。关闭后恢复纯正文。\n'*50,encoding='utf-8')
        else:
            with zipfile.ZipFile(books/'book.epub','w',compression=zipfile.ZIP_DEFLATED) as z:
                z.writestr('mimetype','application/epub+zip',compress_type=zipfile.ZIP_STORED)
                z.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
                z.writestr('book.opf','<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="2.0" unique-identifier="uid"><metadata><d:title>阅读线测试</d:title><d:identifier id="uid">guide</d:identifier></metadata><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>')
                z.writestr('a.xhtml','<html xmlns="http://www.w3.org/1999/xhtml"><body><h1>第三章 山中来信</h1>'+'<p>阅读线跟随真实文字行。关闭后恢复纯正文。</p>'*50+'</body></html>')
        def capture(label,script):
            frames=root/(kind+'-'+label);frames.mkdir()
            # 整帧对照固定HUD时钟，避免跨分钟把时间变化误判为取消后的正文差异。
            # Freeze the HUD clock for full-frame comparisons so a minute change cannot masquerade as changed body pixels after cancellation.
            result=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_CLOCK='12:34',PN_SIM_LIBRARY_SCRIPT='library,enter,'+script+'window-close',PN_SIM_FRAME_DIR=str(frames)),capture_output=True,text=True,timeout=45)
            assert result.returncode==0 and 'used=0 live=0' in result.stdout,(result.stdout,result.stderr)
            # 关闭窗口先归还阅读并画书架；取此前最后一张正文。 / Window close returns to the shelf first; inspect the last preceding reader frame.
            assert 'library_return status=0' in result.stdout,result.stdout
            return sorted(frames.glob('frame-*.pgm'))[-2].read_bytes().split(b'255\n',1)[1]
        plain=capture('plain','')
        dashed=capture('dash','styles,tap:500:420,tap:180:865,tap:410:740,tap:590:1180,style-apply,')
        assert plain!=dashed and plain[1144*684:]==dashed[1144*684:], (kind,plain==dashed,[i for i,(a,b) in enumerate(zip(plain,dashed)) if a!=b][:8],[i for i,(a,b) in enumerate(zip(plain[1144*684:],dashed[1144*684:])) if a!=b][:8])
        # 新书阅读线默认“中”深浅（灰阶7→119）。/ New books default to the medium guide shade (gray 7 -> 119).
        assert any(a==255 and b==119 for a,b in zip(plain[:1144*684],dashed[:1144*684]))
        assert capture('reopen','')==dashed
        assert capture('cancel','styles,tap:500:420,tap:180:865,tap:410:740,tap:590:1180,style-cancel,')==dashed
        dotted=capture('dot','styles,tap:500:420,tap:180:865,tap:580:740,tap:285:1080,tap:590:1180,style-apply,')
        assert dotted!=dashed and dotted[1144*684:]==dashed[1144*684:]
        records=[p.read_bytes() for p in state.glob('*.style.*')];payload=max(records,key=lambda b:int.from_bytes(b[8:16],'little'));at=payload.index(b'PNTS')
        assert struct.unpack_from('<H',payload,at+4)[0]==4 and any(struct.unpack_from('<HhH',b,b.index(b'PNTS')+54)==(2,2,1) for b in records)
        off=capture('off','styles,tap:500:420,tap:180:865,tap:100:740,tap:590:1180,style-apply,')
        assert off==plain
        # 跨进程冷开也须绘出章号，含尚未初始化栏位字体的 EPUB 首屏。/ Cold reopen must render the ordinal even before EPUB chrome has initialized its font.
        art=capture('chapter','styles,tap:500:420,tap:180:690,tap:180:665,tap:540:1120,tap:160:690,style-apply,')
        assert art[38*684:300*684]!=plain[38*684:300*684]
        assert capture('chapter-reopen','')[38*684:1080*684]==art[38*684:1080*684]

        # 选择反白跨栏，以冷开实际页校验正负字形。/ Select the knockout composition and compare its live lettering after a cold open.
        columns=capture('columns','styles,tap:500:420,tap:180:690,tap:180:665,tap:160:480,style-apply,')
        assert columns[38*684:300*684]!=art[38*684:300*684]
        # 同一标题左半为白字、右半为墨字，两个取样窗只含题名。/ Sample the live title on both sides of its knockout boundary.
        white_on_ink=b''.join(columns[y*684+120:y*684+260] for y in range(87,155))
        ink_on_paper=b''.join(columns[y*684+290:y*684+417] for y in range(87,155))
        assert white_on_ink.count(255)>200 and white_on_ink.count(0)>len(white_on_ink)//2
        assert ink_on_paper.count(0)>200 and ink_on_paper.count(255)>len(ink_on_paper)//2
        assert capture('columns-reopen','')[38*684:1080*684]==columns[38*684:1080*684]
        # 第三页直接选择反白箭带，验证字形和箭头均落在黑底内。/ Pick the banner directly on page three; both title and arrows must knock out of the band.
        banner=capture('graphic-band','styles,tap:500:420,tap:180:690,tap:180:665,tap:540:1120,tap:510:480,style-apply,')
        title_ink=b''.join(banner[y*684+85:y*684+305] for y in range(92,143))
        arrow_ink=b''.join(banner[y*684+550:y*684+600] for y in range(100,130))
        assert title_ink.count(255)>150 and title_ink.count(17)>len(title_ink)//2
        assert arrow_ink.count(255)>45 and arrow_ink.count(17)>len(arrow_ink)//2
        assert capture('graphic-band-reopen','')[38*684:1080*684]==banner[38*684:1080*684]
print('reading guides: TXT/EPUB dashed/dotted/off pixels, unchanged footer, cancel, durable mode and offset passed')

# 从真实面板点击三档，检查落盘的净位移与背景边距符号。
# Tap all three multipliers in both panels, then check the stored displacement and background sign.
with tempfile.TemporaryDirectory() as directory:
    root = pathlib.Path(directory)
    books = root / 'books'
    books.mkdir()
    (books / 'sample.txt').write_text('边距测试示例。\n' * 160, encoding='utf-8')
    for scope, script in (
        ('book', 'enter,styles,tap:500:775,tap:275:555,tap:470:1030,tap:275:555,tap:590:1030,tap:275:555,tap:88:826,tap:590:1030,tap:88:826,tap:480:1156'),
        ('global', 'settings,tap:100:230,tap:500:775,tap:275:520,tap:470:1020,tap:275:520,tap:590:1020,tap:275:520,tap:88:800,tap:590:1020,tap:88:800'),
    ):
        state = root / scope
        state.mkdir()
        result = subprocess.run(
            [sys.argv[1], '--library', str(books), '--state-dir', str(state)],
            env=dict(os.environ, SDL_VIDEODRIVER='dummy', PN_SIM_LIBRARY_SCRIPT=f'library,{script},window-close'),
            capture_output=True, text=True, timeout=45,
        )
        assert result.returncode == 0 and 'used=0 live=0' in result.stdout, (result.stdout, result.stderr)
        stem = '*.style' if scope == 'book' else 'global_style'
        records = [p.read_bytes() for p in state.glob(stem + '.[ab]')]
        assert records, (scope, result.stdout)
        record = max(records, key=lambda data: int.from_bytes(data[8:16], 'little'))
        at = record.index(b'PNTS')
        assert record[at+64] == 2 + 10 + 20 and record[at+67:at+72] == bytes((22, 0, 0, 0, 1)), (
            scope, record[at+64:at+72], result.stdout,
        )

print('Margins: both panels persist 2, 10 and 20 px steps and signed paper margins')
