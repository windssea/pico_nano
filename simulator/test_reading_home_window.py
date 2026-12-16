"""独立首页真实阅读、元数据与四栏返回。 / Independent Home with real reading, metadata and four-tab returns."""
import os
import pathlib
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

def png():
    # 原创灰阶三带封面，验证实际解码，不借占位。/ Original three-band cover verifies decoding instead of placeholders.
    raw=b''.join(b'\0'+bytes([40 if y<40 else 180 if y<100 else 70])*120 for y in range(180))
    def chunk(tag,data):return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',120,180,8,0,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b'')

with tempfile.TemporaryDirectory() as directory:
    root=pathlib.Path(directory);books=root/'books';books.mkdir();state=root/'state';state.mkdir();cache=root/'cache';cache.mkdir()
    book=books/'01-file-name.epub'
    with zipfile.ZipFile(book,'w',compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr('mimetype','application/epub+zip',compress_type=zipfile.ZIP_STORED)
        z.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OPS/book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        z.writestr('OPS/book.opf','<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="3.0" unique-identifier="id"><metadata><d:identifier id="id">home-test</d:identifier><d:title>Actual Publication</d:title><d:creator>Actual Author</d:creator></metadata><manifest><item id="text" href="text.xhtml" media-type="application/xhtml+xml"/><item id="cover" href="cover.png" media-type="image/png" properties="cover-image"/></manifest><spine><itemref idref="text"/></spine></package>')
        z.writestr('OPS/text.xhtml','<html xmlns="http://www.w3.org/1999/xhtml"><body>'+ '<p>A quiet page. Read Pico remembers the original position.</p>'*240 +'</body></html>')
        z.writestr('OPS/cover.png',png())
    (books/'02-another.txt').write_text('Another book.\n'*200,encoding='utf-8')
    # 空状态目录和 1 MiB 池必须显示首页、打开正文并正常翻页。/ A fresh 1 MiB session must render Home, open the book and turn pages.
    limited=root/'limited'
    limited.mkdir()
    low=subprocess.run([sys.argv[1],'--library',str(books),'--budget','1048576','--state-dir',str(limited)],
        env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_TIMING='1',
                 PN_SIM_LIBRARY_SCRIPT='library,enter,next,previous,back,window-close'),
        capture_output=True,text=True,timeout=120)
    first_draw=next(line for line in low.stderr.splitlines() if line.startswith('profile phase=ui.shelf '))
    assert low.returncode==0 and ' status=0 ' in first_draw and 'opening end status=0' in low.stdout,(first_draw,low.stdout)
    assert low.stdout.count('library_turn pointer=0 status=0')>=2 and 'used=0 live=0' in low.stdout,low.stdout
    original=book.read_bytes()
    def run(script,frame_name):
        capture=root/frame_name;capture.mkdir()
        result=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state),'--cover-cache',str(cache)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT=script,PN_SIM_FRAME_DIR=str(capture)),capture_output=True,text=True,timeout=120)
        assert result.returncode==0 and 'used=0 live=0' in result.stdout,(result.stdout,result.stderr)
        return result.stdout,[p.read_bytes().split(b'\n',3)[3] for p in sorted(capture.glob('*.pgm'))]

    out,frames=run('tap:300:340,wait:1800,tap:70:420,next,back,home,wait:800,tap:300:340,next,back,tap:427:1150,wait:1500,tap:598:1150,tap:85:1150,tap:256:1150,tap:600:190,window-close','first')
    assert out.startswith('navigation root=home count=0'),out
    assert out.count('library_open name=01-file-name.epub')==2 and out.count('library_return status=0')==2,out
    assert 'navigation root=home count=1' in out and 'settings closed request=25' in out,out
    assert 'hub open status=0' in out and 'hub command=4 status=0' in out,out
    # 等待传书页期间不能被封面队列覆盖。/ Cover completion cannot overwrite Transfer while waiting.
    during=out.split('hub open status=0',1)[1].split('hub command=4',1)[0]
    assert 'navigation root=' not in during,during
    records=[p.read_bytes() for p in cache.glob('*.pnc')]
    assert any(b'Actual Publication\0' in b and b'Actual Author\0' in b for b in records)
    assert book.read_bytes()==original
    # 冷缓存封面完成后的图书封面确为灰阶带；副标题元数据有像素输出。/ The completed cold-cache cover has the decoded bands and visible subtitle pixels.
    assert any(f[250*684+100]<100 and 120<f[300*684+100]<230 for f in frames)
    out,warm=run('wait:800,tap:300:340,back,window-close','warm')
    assert out.startswith('navigation root=home count=1') and 'library_open name=01-file-name.epub' in out,out
    assert 'covers ready=' not in out,out
    assert book.read_bytes()==original and len(warm)>=3

    # 首页横幅缓存原始灰阶，渲染时按「浅/标准/深/原图」四档整条统一混白并跨重启持久化。
    # Home banner caches raw grayscale and applies the four shade presets uniformly across restarts.
    wallpapers=root/'wallpapers';wallpapers.mkdir()
    banners=root/'banners';banners.mkdir()
    def solid_banner_png(val):
        raw=b''.join(b'\0'+bytes([val])*684 for _ in range(146))
        def chunk(tag,data):return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
        return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',684,146,8,0,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b'')
    (banners/'dark-strip.png').write_bytes(solid_banner_png(68))
    for i in range(1,6):
        (banners/f'part-{i}.png').write_bytes(solid_banner_png(170))
    def run_banner(script,frame_name):
        capture=root/frame_name;capture.mkdir()
        result=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state),'--cover-cache',str(cache),'--wallpaper-dir',str(wallpapers)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT=script,PN_SIM_FRAME_DIR=str(capture)),capture_output=True,text=True,timeout=120)
        assert result.returncode==0 and 'used=0 live=0' in result.stdout,(result.stdout,result.stderr)
        return result.stdout,[p.read_bytes().split(b'\n',3)[3] for p in sorted(capture.glob('*.pgm'))]

    # 选中横幅并切到「浅」返回首页，验证整条浅化且左右一致。/ Pick banner and choose Light; Home renders uniformly washed.
    out,light_frames=run_banner('tap:598:1150,tap:100:550,tap:340:165,tap:200:720,tap:200:630,tap:260:390,back,back,back,window-close','banner-light')
    assert 'settings command=908 status=0' in out,out
    home_light=light_frames[-1]
    assert home_light[60*684+20]==home_light[60*684+342]==home_light[60*684+660]
    # 切到「原图」并返回首页，验证整条显著变深且左右保持原图灰阶一致，重启后仍持久化。
    # Switch to Raw and return Home; strip darkens uniformly to raw gray and persists across restart.
    out,raw_frames=run_banner('tap:598:1150,tap:100:550,tap:340:165,tap:200:720,tap:596:390,back,back,back,window-close','banner-raw')
    assert 'settings command=911 status=0' in out,out
    home_raw=raw_frames[-1]
    assert home_raw[60*684+20]==home_raw[60*684+342]==home_raw[60*684+660]
    assert home_raw[60*684+342]<home_light[60*684+342]-80,(home_raw[60*684+342],home_light[60*684+342])
    out,persist_frames=run_banner('window-close','banner-persist')
    assert persist_frames[0][60*684+342]==home_raw[60*684+342]
    banner_settings='tap:598:1150,tap:100:550,tap:340:165,tap:200:720'
    out,hidden=run_banner(f'{banner_settings},tap:602:482,back,back,back,window-close','banner-hide')
    assert 'settings command=912 status=0' in out,out
    shown_preview,hidden_preview=hidden[4:6]
    # 自定义图预览与首页隐藏全部叠字，列表和横幅外页面保持原样。
    # The custom preview and Home hide all overlays and retain the list and the page outside the banner.
    gray=home_raw[60*684+342]
    assert shown_preview[154*684:260*684]!=hidden_preview[154*684:260*684]
    assert all(hidden_preview[y*684+56:y*684+628]==bytes([gray])*572 for y in range(154,260))
    assert shown_preview[550*684:]==hidden_preview[550*684:]
    home_hidden=hidden[-1]
    assert home_hidden[50*684:190*684]==bytes([gray])*(684*140)
    assert home_hidden[:50*684]==home_raw[:50*684] and home_hidden[190*684:]==home_raw[190*684:]
    out,hidden_restart=run_banner('window-close','banner-hide-restart')
    assert hidden_restart[0][50*684:196*684]==home_hidden[50*684:196*684]

    # 112% 下点击第五行之后仍能进入第六张所在的末页，并可返回第一页。
    # At 112%, the sixth image has a reachable final page after the fifth row, with working reverse paging.
    out,large=run_banner(f'{banner_settings},back,tap:550:320,tap:200:720,tap:200:1030,tap:500:1130,tap:200:630,tap:150:1130,tap:602:482,back,back,back,window-close','banner-large-pages')
    actions=re.findall(r'settings command=(\d+) status=0',out)
    assert actions[-7:]==['91','92','90','912','1','1','1'],out
    assert '902' in actions and '96' in actions,out
    assert large[-1][60*684+342]>gray and large[-1][50*684:196*684]!=bytes([large[-1][60*684+342]])*(684*146)
    out,shown_restart=run_banner('window-close','banner-show-restart')
    assert shown_restart[0][50*684:196*684]==large[-1][50*684:196*684]
    out,_=run_banner(f'{banner_settings},back,tap:260:320,back,back,window-close','banner-reset-size')
    assert 'settings command=900 status=0' in out,out
    # 最近记录随开书换位，点击须对应当前可见的前一册。/ Opening reorders recents; each tap must open the currently displayed book.
    out,_=run('library,tap:345:350,back,home,window-close','second-book')
    assert 'library_open name=02-another.txt' in out and 'navigation root=home count=2' in out,out
    settings='tap:598:1150,tap:100:550,tap:340:165'
    for label,x,hit,y,book,command in (('spines',370,210,950,'01-file-name.epub',1045),
                                       ('covers',480,132,910,'02-another.txt',1046),
                                       ('minimal',590,300,850,'01-file-name.epub',1047)):
        out,_=run(f'{settings},tap:{x}:856,tap:540:964,back,back,wait:1700,tap:{hit}:{y},back,window-close',label)
        assert f'library_open name={book}' in out and f'settings command={command} status=0' in out,out
    out,_=run('wait:1700,tap:500:626,back,tap:300:850,back,window-close','styles-persist')
    assert 'stats_view open status=0' in out and 'library_open name=02-another.txt' in out,out

    # 由真实开书、翻页和退出生成全部历史；分页时顶部仍续读最新书。/ Fill history by reading and returning; the top card still resumes the newest book on older pages.
    books=root/'overflow-books';books.mkdir()
    state=root/'overflow-state';state.mkdir()
    cache=root/'overflow-cache';cache.mkdir()
    names=[f'{i:02d}-第{i}卷的漫长书名穿过山谷和图书馆里的旧书架.txt' for i in range(1,21)]
    for i,name in enumerate(names,1):
        (books/name).write_text(f'This is volume {i}. A quiet walk through the valley.\n'*360,encoding='utf-8')
    out,empty=run(f'{settings},tap:370:856,tap:575:320,back,back,window-close','spines-empty')
    assert 'settings command=1045 status=0' in out and 'settings command=902 status=0' in out,out
    assert 'navigation root=home count=0' in out and 'library_open name=' not in out,out
    assert empty[-1][1050*684+342]==255
    assert empty[0][78*684:136*684]!=empty[-1][78*684:136*684]

    taps=[f'tap:{120+222*(i%3)}:{350+262*(i//3)}' for i in range(9)]
    out,one=run(f'library,{taps[0]},next,back,home,tap:100:950,back,window-close','spines-one')
    positions=re.findall(r'library_position offset=(\d+)',out)
    assert out.count(f'library_open name={names[0]}')==2 and positions[0]=='0' and int(positions[1])>0,out
    assert one[-1][1050*684+342]<255 and one[-1][950*684+100]<255
    # 单页书脊标题右侧不显示页码。/ Single-page Home spines hide the top-right page indicator.
    assert all(one[-1][y*684+x]==255 for y in range(774,802) for x in range(580,654))

    script=['library']
    for i in range(1,20):
        if i%9==0:script.append('tap:460:1074')
        script.extend([taps[i%9],'next','back'])
    out,_=run(','.join([*script,'home','window-close']),'spines-fill')
    assert re.findall(r'^library_open name=(.*)$',out,re.M)==names[1:],out
    assert 'recent_page start=0 count=8' in out,out
    # 书脊支持左右滑动翻页、端页不循环、短拖防误开书，标题右侧显示多页页码。
    # Home spines support horizontal swipe paging, non-wrapping end pages, short-drag tap cancellation and top-right page count.
    swipe_next='press:560:950,move:200:950,release:200:950'
    swipe_prev='press:160:950,move:520:950,release:520:950'
    short_drag='press:210:950,move:250:950,release:250:950'
    out,multi=run(f'{swipe_prev},{short_drag},{swipe_next},{swipe_next},{swipe_next},{swipe_prev},{swipe_next},tap:320:950,back,window-close','spines-last-page')
    assert re.findall(r'^recent_page start=(\d+) count=(\d+)$',out,re.M)==[('0','8'),('8','8'),('16','4'),('8','8'),('16','4'),('0','8')],out
    assert f'library_open name={names[0]}' in out and f'library_position offset={positions[1]}' in out,out
    assert any(multi[0][y*684+x]<255 for y in range(774,802) for x in range(580,654))
    out,_=run(f'{swipe_next},tap:300:340,back,tap:210:950,back,window-close','spines-continue')
    assert re.findall(r'^library_open name=(.*)$',out,re.M)==[names[0],names[-1]],out
    assert all(int(offset)>0 for offset in re.findall(r'library_position offset=(\d+)',out)),out
    out,_=run('key-left,key-confirm,key-home,back,window-close','spines-key-focus')
    assert 'recent_page start=8 count=8' in out and f'library_open name={names[12]}' in out,out
    print('reading home: continue, banner, styles, rhythm, 112% single/overflow swipe spines and saved positions passed')
