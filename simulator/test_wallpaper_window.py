"""SDL壁纸设置页：打开、预览、应用、取消与返回书架。 / SDL wallpaper page: open, preview, apply, cancel and back to the shelf."""
import os,pathlib,re,struct,subprocess,sys,tempfile,zlib

def png(width,height,value):
    raw=b''.join(b'\0'+b''.join(bytes([value,255 if x<width//2 else 0]) for x in range(width)) for y in range(height))
    chunk=lambda kind,data:struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,4,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b'')

with tempfile.TemporaryDirectory() as folder:
    root=pathlib.Path(folder);books=root/'books';books.mkdir();(books/'a.txt').write_text('阅读测试。\n'*20,encoding='utf-8')
    images=root/'wallpapers';images.mkdir();(images/'sea.png').write_bytes(png(240,400,30))
    store=root/'internal';store.mkdir()
    def run(script,*extra,frames=None):
        r=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(root/'state'),*extra],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT="library,"+script,PN_SIM_FRAME_DIR=str(frames) if frames else ""),capture_output=True,text=True,timeout=120)
        assert r.returncode==0,(r.stdout,r.stderr)
        assert 'used=0 live=0' in r.stdout,r.stdout
        return r.stdout
    opts=('--wallpaper-dir',str(images),'--wallpaper-store',str(store))
    # 默认与重启后的偏好分别走真实锁屏入口，单击和超时不能解锁。/ Test default and persisted preferences through the live lock screen, including solitary and late taps.
    pair="tap:260:410,wait:90,tap:265:414"
    def wake_sequence(gestures):
        output=run("enter,lock,"+gestures+",window-close",*opts)
        return [line for line in output.splitlines() if "lock_preview wake status=" in line]
    assert wake_sequence(pair+",enter")==["lock_preview wake status=0 source=key"]
    enable="settings,tap:100:638,tap:186:162,tap:200:472,back,back,window-close"
    assert "settings command=609 status=0" in run(enable,*opts)
    assert wake_sequence("tap:260:410,wait:550,tap:265:414,enter")==["lock_preview wake status=0 source=key"]
    assert wake_sequence(pair)==["lock_preview wake status=0 source=double-tap"]
    assert "settings command=609 status=0" in run(enable,*opts)
    assert wake_sequence(pair+",enter")==["lock_preview wake status=0 source=key"]

    assert wake_sequence("key-middle-long,enter")==["lock_preview wake status=0 source=key"]
    assert "settings command=610 status=0" in run(enable.replace("200:472","200:572"),*opts)
    assert wake_sequence("key-middle-long")==["lock_preview wake status=0 source=middle-hold"]

    # 选图→铺满→Enter应用→Esc返回书架。/ Choose image → cover → Enter apply → Esc back to shelf.
    out=run('wallpaper,tap:100:440,tap:100:800,enter,back,quit',*opts)
    assert 'wallpaper_ui open status=0' in out,out
    assert 'wallpaper_ui command=16 status=0 screen=1 active=1' in out,out
    assert 'wallpaper_ui command=6 status=0 screen=1 active=1' in out,out
    assert 'wallpaper_ui command=11 status=0 screen=0 active=1' in out,out
    assert 'wallpaper_ui command=1 status=0 screen=0 active=0' in out,out
    record=store/'lock.a';assert record.exists() and record.stat().st_size<415872,list(store.iterdir())
    saved=record.read_bytes();assert saved[:6]==b'PNWP\x03\x00' and zlib.crc32(saved[:-4])==int.from_bytes(saved[-4:],'little')
    # 预览后Esc取消不写新记录。/ Esc after previewing cancels without a new record.
    before=record.read_bytes();out=run('wallpaper,tap:600:240,tap:600:80,back,back,quit',*opts)
    assert 'wallpaper_ui command=15 status=0 screen=1 active=1' in out and 'wallpaper_ui command=12 status=0 screen=0 active=1' in out,out
    assert record.read_bytes()==before and not (store/'lock.b').exists()
    # 无记录目录：应用返回不支持。/ Without a record directory, apply reports unsupported.
    out=run('wallpaper,tap:600:240,enter,back,back,quit','--wallpaper-dir',str(images))
    assert 'wallpaper_ui command=11 status=9 screen=1 active=1' in out,out
    # 未给目录时w键无效；选项须配合书库。/ Without the option the w key does nothing; options require the library mode.
    out=run('wallpaper,quit');assert 'wallpaper_ui' not in out,out
    assert subprocess.run([sys.argv[1],'--wallpaper-dir',str(images)],env=dict(os.environ,SDL_VIDEODRIVER='dummy'),capture_output=True).returncode==2
    # PNG透明遮罩独立于锁屏壁纸：阅读中锁屏叠加遮罩，非阅读页锁屏或原图缺失时仍保留已选自定义壁纸。
    # PNG masks are independent of the lock wallpaper: applied while locking from reading, while non-reading locks or missing mask sources preserve the chosen lock wallpaper.
    out=run('wallpaper,tap:330:240,tap:100:440,tap:500:875,enter,back,lock,enter,tap:100:500,lock,next,enter,back,quit',*opts)
    assert 'wallpaper_ui command=14 status=0 screen=0 active=1' in out and 'wallpaper_ui command=11 status=0 screen=0 active=1' in out,out
    assert 'lock_preview status=0 mode=1 cached=0' in out and 'lock_mask status=0' in out and 'lock_preview status=0 mode=4 cached=0' in out and 'lock_preview wake status=0' in out,out
    # 锁前/锁后正文像素必须逐字节相同，只有锁屏帧在左侧叠加不透明遮罩。 / Reading pixels before/after lock must match bytewise; only the lock frame contains the opaque left mask.
    captures=root/'mask-frames';captures.mkdir()
    out=run('wallpaper,tap:500:320,back,tap:100:500,lock,enter,lock,enter,back,quit',*opts,frames=captures)
    assert out.count('lock_preview status=0 mode=4 cached=0')==2,out
    run('wallpaper,tap:500:320,back,quit',*opts)
    pages=[p.read_bytes().split(b'255\n',1)[1] for p in sorted(captures.glob('frame-*.pgm'))]
    probe=10*684+10
    assert any(pages[i-1]==pages[i+1] and pages[i-1][probe]==255 and pages[i][probe]<100 for i in range(1,len(pages)-1)),(len(pages),out)
    latest_mask=max((p.read_bytes() for p in store.glob('mask_port.[ab]')),key=lambda b:int.from_bytes(b[12:20],'little'))
    assert latest_mask[:6]==b'PNWP\x03\x00' and latest_mask[6]==4 and latest_mask[11]==0 and len(latest_mask)<2048
    latest_lock=max((p.read_bytes() for p in store.glob('lock.[ab]')),key=lambda b:int.from_bytes(b[12:20],'little'))
    assert latest_lock[6]==1
    # 横屏四角度直选、点击旋转后裁切重新居中，左右横屏共享；取消与关闭只作用于当前方向。
    # Landscape angle selection recenters crop, both handedness options share it, and cancel/disable affect only that direction.
    portrait_snapshot=latest_mask
    # 首次返回仅取消预览，状态带不返回，已存遮罩保持不变。/ One Back cancels preview only, status is inert, stored mask stays intact.
    out=run('settings,tap:100:638,tap:330:248,tap:110:530,tap:530:875,tap:605:820,tap:80:20,tap:80:90,window-close',*opts)
    assert out.count('wallpaper_ui command=12 status=0 screen=0 active=1')==1 and 'wallpaper_ui command=1 ' not in out,out
    assert max((p.read_bytes() for p in store.glob('mask_port.[ab]')),key=lambda b:int.from_bytes(b[12:20],'little'))==portrait_snapshot
    right=(*opts,'--orientation','landscape-r')
    left=(*opts,'--orientation','landscape-l')
    pick='wallpaper,tap:290:165,tap:120:300,'
    out=run(pick+'tap:1100:272,tap:1150:330,tap:850:210,tap:940:210,tap:1030:210,tap:848:44,tap:1130:210,tap:930:585,back,quit',*right)
    for command in (27,28,29,30,32,9):
        assert f'wallpaper_ui command={command} status=0 screen=1 active=1' in out,out
    land_record=store/'mask_land.a'
    before=land_record.read_bytes()
    assert before[6:10]==bytes([4,1,3,0])
    out=run(pick+'tap:940:210,tap:848:44,tap:930:500,back,back,quit',*left)
    assert 'wallpaper_ui command=12 status=0 screen=0 active=1' in out and land_record.read_bytes()==before,out
    out=run('wallpaper,tap:290:165,tap:740:165,back,quit',*left)
    assert 'wallpaper_ui command=4 status=0 screen=0 active=1' in out and (store/'mask_land.b').read_bytes()[6]==0,out
    assert max((p.read_bytes() for p in store.glob('mask_port.[ab]')),key=lambda b:int.from_bytes(b[12:20],'little'))==portrait_snapshot
    next(images.glob('*.png')).unlink()
    out=run('tap:100:500,lock,enter,back,quit',*opts)
    assert 'lock_mask status=11' in out and 'lock_preview status=0 mode=1 cached=0' in out,out
    # 关闭阅读遮罩不影响锁屏壁纸，再应用书签模式仅更新壁纸槽。/ Disabling the mask preserves the wallpaper; applying bookmark updates lock.* only.
    out=run('wallpaper,tap:330:240,tap:100:320,back,quit',*opts)
    assert 'wallpaper_ui command=4 status=0 screen=0 active=1' in out,out
    # 书签模式无需图片/联网；应用、跨进程重开与锁解锁逐像素恢复。/ Bookmark needs no image/network: apply, reopen across processes, and restore body pixels exactly.
    captures=root/'bookmark-frames';captures.mkdir()
    out=run('wallpaper,tap:600:240,tap:600:1160,back,tap:100:500,lock,enter,back,quit',*opts,frames=captures)
    assert 'wallpaper_ui command=15 status=0 screen=1 active=1' in out and 'lock_preview status=0 mode=5 cached=0' in out and 'lock_preview wake status=0' in out,out
    pages=[p.read_bytes().split(b'255\n',1)[1] for p in sorted(captures.glob('frame-*.pgm'))]
    assert any(pages[i-1]==pages[i+1] and pages[i]!=pages[i-1] for i in range(1,len(pages)-1)),(len(pages),out)
    latest=max((p.read_bytes() for p in store.glob('lock.*')),key=lambda b:int.from_bytes(b[12:20],'little'))
    assert latest[6]==5 and len(latest)<2048
    out=run('tap:100:500,lock,enter,back,quit',*opts)
    assert 'lock_preview status=0 mode=5 cached=0' in out and 'lock_preview wake status=0' in out,out
    # 三列六图：第三列上下行、下一页/上一页、一键重置均走真实窗口命中。/ Three-column gallery: route both third-column rows, next/previous pages and one-tap reset through real window hits.
    gallery=root/'gallery';gallery.mkdir()
    for i in range(8):(gallery/f'{i:02d}.png').write_bytes(png(240,400,20+i*25))
    gallery_opts=('--wallpaper-dir',str(gallery),'--wallpaper-store',str(store))
    out=run('wallpaper,tap:100:240,tap:560:500,back,tap:560:850,back,tap:600:1120,tap:100:500,back,tap:100:1120,tap:100:320,back,quit',*gallery_opts)
    for command,screen in [(18,1),(21,1),(3,0),(16,1),(2,0),(4,0)]:
        assert f'wallpaper_ui command={command} status=0 screen={screen} active=1' in out,out
    latest=max((p.read_bytes() for p in store.glob('lock.*')),key=lambda b:int.from_bytes(b[12:20],'little'))
    assert latest[6]==0 and latest[10]==0 and zlib.crc32(latest[:-4])==int.from_bytes(latest[-4:],'little')
    # 开关跨进程保留。两类素材分开轮播，坏图可跳过，锁屏不改记录。 / Toggles survive restart, the two categories rotate independently, and a bad source leaves settings untouched.
    wallpapers=root/'rotation'/'wallpapers';wallpapers.mkdir(parents=True)
    masks=wallpapers.with_name('masks');masks.mkdir()
    for directory,values in ((wallpapers,(34,68)),(masks,(136,187))):
        for i,value in enumerate(values):
            (directory/f'{i}.png').write_bytes(png(240,400,value))
        (directory/'bad.png').write_bytes(b'invalid PNG')
    rotation_opts=('--wallpaper-dir',str(wallpapers),'--wallpaper-store',str(store))
    out=run('wallpaper,tap:500:320,tap:330:240,tap:500:320,back,quit',*rotation_opts)
    assert out.count('wallpaper_ui command=24 status=0 screen=0 active=1')==2,out
    before_rotation={p.name:p.read_bytes() for p in store.iterdir() if p.is_file()}
    captures=root/'rotation-frames';captures.mkdir()
    out=run('lock,enter,lock,enter,tap:100:500,lock,enter,lock,enter,back,quit',*rotation_opts,frames=captures)
    assert out.count('lock_preview status=0 mode=1 cached=0')==2 and out.count('lock_preview status=0 mode=4 cached=0')==2,out
    pages=[p.read_bytes().split(b'255\n',1)[1] for p in sorted(captures.glob('frame-*.pgm'))]
    values=[page[120*684+10] for page in pages]
    assert {34,68,136,187}.issubset(values),(values,out)
    assert {p.name:p.read_bytes() for p in store.iterdir() if p.is_file()}==before_rotation
    for directory in (wallpapers,masks):
        for i in range(2):(directory/f'{i}.png').unlink()
    out=run('tap:100:500,lock,enter,back,quit',*rotation_opts)
    assert 'lock_preview status=0 mode=0 cached=0' in out,out
    # 四象限原图和半透明遮罩，跨进程核对轮播与固定图分离。/ Quadrant images with alpha test shuffle and fixed settings across restarts.
    sample=root/'angle-fixture';sample.mkdir()
    for name in ('wallpapers','masks','internal'):(sample/name).mkdir()
    for kind in ('wallpapers','masks'):
        def pixel(x,y):
            gray=((34,85),(153,204))[y>=60][x>=80]
            alpha=255 if kind=='wallpapers' else 0 if x>110 else 128 if y>=60 else 255
            return bytes([gray,alpha])
        raw=b''.join(b'\0'+b''.join(pixel(x,y) for x in range(160)) for y in range(120))
        def chunk(k,v):
            return struct.pack('>I',len(v))+k+v+struct.pack('>I',zlib.crc32(k+v))
        (sample/kind/'sample.png').write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',160,120,8,4,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b''))
    opts=('--wallpaper-dir',str(sample/'wallpapers'),'--wallpaper-store',str(sample/'internal'))
    def check_angles(name,orientation,commands,expected):
        frames=sample/name;frames.mkdir()
        out=run('wallpaper,'+commands+',back,lock,enter,'+('tap:100:500' if orientation=='portrait' else 'tap:120:240')+',lock,enter,back,quit',*opts,'--orientation',orientation,frames=frames)
        displayed=[]
        for line in out.splitlines():
            if line.startswith('ui_frame='):index=int(line.split('=')[1].split()[0])
            if line.startswith(('wallpaper_ui command=34 status=0','lock_preview status=0')):
                displayed.append((frames/f'frame-{index:04}.pgm').read_bytes().split(b'255\n',1)[1])
        assert len(displayed)==4 and 'lock_preview status=0 mode=4' in out,out
        wall,mask,wall_lock,mask_lock=displayed
        assert wall==wall_lock
        w,h=(684,1216) if orientation=='portrait' else (1216,684)
        points=[(h//2+y)*w+w//2+x for y in (-100,100) for x in (-100,100)]
        assert [wall[k] for k in points]==expected
        assert mask!=mask_lock
        # 透明区应保留文字笔画和纸色。/ Transparent areas retain both ink and paper.
        assert mask.count(0)>500 and mask.count(255)>500
        # 不透明区域像素一致，透明区域保留不同底图。/ Opaque pixels agree while transparent regions retain their different underlays.
        assert sum(a==b==34 or a==b==85 for a,b in zip(mask,mask_lock))>20000
        return wall,mask
    fixed=run('wallpaper,tap:100:440,tap:100:800,enter,back,quit',*opts)
    assert 'command=11 status=0' in fixed
    original=(sample/'internal/lock.a').read_bytes()
    def lock_bitmap(folder):
        dest=sample/folder;dest.mkdir()
        out=run('lock,enter,quit',*opts,frames=dest)
        assert 'lock_preview status=0 mode=1' in out,out
        return (dest/'frame-0003.pgm').read_bytes()
    baseline=lock_bitmap('baseline')
    port=check_angles('port','portrait','tap:500:320,tap:206:382,tap:595:382,tap:320:739,tap:330:240,tap:500:320,tap:470:382,tap:595:382,tap:320:739',[153,34,204,85])
    right=check_angles('right','landscape-r','tap:595:231,tap:1060:231,tap:520:510,tap:286:166,tap:344:232,tap:1060:231,tap:524:375',[204,153,85,34])
    left=check_angles('left','landscape-l','tap:1060:231,tap:520:510,tap:286:166,tap:1060:231,tap:524:375',[204,153,85,34])
    assert left==right
    again=check_angles('again','portrait','tap:595:382,tap:320:739,tap:330:240,tap:595:382,tap:320:739',[153,34,204,85])
    assert again==port
    assert original==(sample/'internal/lock.a').read_bytes()
    out=run('wallpaper,tap:500:320,tap:330:240,tap:500:320,back,lock,enter,quit',*opts)
    assert 'lock_preview status=0 mode=1 cached=0' in out,out
    assert baseline==lock_bitmap('fixed-again')
    for folder in ('wallpapers','masks'):(sample/folder/'sample.png').unlink()
    out=run('wallpaper,tap:500:320,tap:595:382,tap:330:240,tap:500:320,tap:595:382,back,lock,enter,quit',*opts)
    assert 'command=34' not in out and 'lock_preview status=0 mode=1 cached=0' in out,out
    assert baseline==lock_bitmap('empty')
print('wallpaper window: default/custom choices, preview, mask reading/locking, missing-source fallback, cancel and option validation passed')
