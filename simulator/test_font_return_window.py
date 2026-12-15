"""正文字体返回时的逐帧回归。/ Per-frame regression for body font navigation."""
import os
import pathlib
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as folder:
    root=pathlib.Path(folder)
    books=root/'books'
    books.mkdir()
    (books/'a.txt').write_text('排版测试。'*100,encoding='utf-8')
    fonts=root/'fonts'
    fonts.mkdir()
    # 记录每次提交，不能只验证最后一帧。/ Check every submission, not just the settled frame.
    import re
    import shutil
    source=pathlib.Path(__file__).resolve().parents[1]/'assets/fonts/read-pico-ui.ttf'
    shutil.copy(source,fonts/'MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM.ttf')
    for orientation in ('portrait','landscape-r','landscape-l'):
        land=orientation!='portrait'
        routes={'settings':'settings,tap:100:194' if land else 'settings,tap:100:230',
                'appearance':'settings,tap:800:190' if land else 'settings,tap:100:550'}
        if land:
            routes['home']='home,tap:108:530'
        for route,entry in routes.items():
            for change in (False,True):
                frames=root/f'{orientation}-{route}-{change}'
                frames.mkdir()
                (frames/'state').mkdir()
                script=entry
                if route!='appearance':
                    script+=',tap:130:250,tap:620:205' if land else ',tap:520:421,tap:180:560'
                if change:
                    script+=',tap:850:180,tap:120:600,back' if land else ',tap:100:540,tap:100:1000,back' if route=='appearance' else ',tap:100:470,tap:100:1000,back'
                script+=',tap:90:90' if land and route=='appearance' else ',tap:70:40' if land else ',tap:70:90'
                if route!='appearance':
                    script+=',back'
                env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_FRAME_DIR=str(frames),
                         PN_SIM_LIBRARY_SCRIPT='library,'+script+',window-close')
                run_result=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(frames/'state'),
                                           '--font-dir',str(fonts),'--orientation',orientation],
                                          env=env,capture_output=True,text=True,timeout=120)
                out=run_result.stdout
                assert run_result.returncode==0 and 'used=0 live=0' in out,(script,out,run_result.stderr)
                assert ('font_manage command=4 status=0' in out)==change,(script,out)
                if change:
                    assert list((frames/'state').glob('fonts.*')),(script,out)
                print(orientation,route,change,flush=True)
                before,closed,after=out.partition('font_manage command=1 status=0 screen=0 active=0')
                assert closed,(script,out)
                captures=re.findall(r'ui_frame=(\d+) settings=(-?\d+) tab=(\d+) fonts=(\d+)',after)
                expected=[('0','0','0')] if route=='appearance' else [('9','1','0'),('-1' if route=='home' else '0','0','0')]
                assert [frame[1:] for frame in captures]==expected,(script,out)
                if route=='appearance' and change and not land:
                    # 当前阅读字体的长名称不得贴住重置按钮。/ Long reading font names must leave space before Reset.
                    index=re.findall(r'ui_frame=(\d+)',before)[-1]
                    data=(frames/f'frame-{int(index):04d}.pgm').read_bytes().split(b'\n255\n',1)[1]
                    assert all(data[y*684+522:y*684+532]==b'\xff'*10 for y in range(376,406)),(script,index)
                if route!='appearance' and not change:
                    initial=re.findall(r'ui_frame=(\d+) settings=9 tab=1',before)[-1]
                    def pixels(index):
                        # 略过时钟，保留页签及内容。/ Ignore the clock while retaining tabs and content.
                        data=(frames/f'frame-{int(index):04d}.pgm').read_bytes().split(b'\n255\n',1)[1]
                        return data[48*(1216 if land else 684):]
                    assert pixels(initial)==pixels(captures[0][0]),(script,out)
