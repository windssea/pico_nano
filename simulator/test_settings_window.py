"""SDL设置页：翻页开关保存与重开、子页跳转。 / SDL settings page: page-turn switches saved across restarts and sub-page jumps."""
import os,pathlib,subprocess,sys,tempfile
with tempfile.TemporaryDirectory() as folder:
    root=pathlib.Path(folder);books=root/'books';books.mkdir();(books/'a.txt').write_text('设置窗口测试。\n'*200,encoding='utf-8')
    state=root/'state';state.mkdir();fonts=root/'fonts';fonts.mkdir()
    wallpapers=root/'wallpapers';wallpapers.mkdir()
    def run(script,*extra):
        r=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state),*extra],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT="library,"+script+",window-close"),capture_output=True,text=True,timeout=120)
        assert r.returncode==0,(r.stdout,r.stderr)
        assert 'used=0 live=0' in r.stdout,r.stdout
        return r.stdout
    # V2 翻页与按键 4 页签直达：Tab 1 屏幕手势关闭滑动，Tab 2 触控区域关闭点击，保存后一次 Back 即回设置首页。
    # V2 Page Turn & Keys 4 direct tabs: Tab 1 Gestures (swipe off), Tab 2 Tap Zones (tap off), single Back returns to Settings root.
    out=run('settings,tap:100:318,tap:264:162,tap:560:294,tap:419:162,tap:150:1060,back,back')
    assert 'settings command=498 status=0' in out and 'settings command=486 status=0' in out,out
    assert 'settings closed request=0' in out and list(state.glob('gestures.[ab]')),out
    # V2 时间、更新与关于 2 页签直达：Tab 0（时间与更新）PC 校时按钮禁用，可切 Tab 1（设备与存储），一次 Back 回设置首页。
    # V2 Time, Update & About 2 direct tabs: Tab 0 disables PC sync, Tab 1 shows Device & Storage, single Back returns to Settings root.
    out=run('settings,tap:100:958,tap:300:445,tap:496:162,tap:186:162,back,back,quit')
    assert 'settings command=867 status=0' in out and 'settings command=866 status=0' in out,out
    assert 'settings command=30' not in out and 'settings command=31' not in out,out
    assert out.count('settings command=1 status=0')==2,out
    # 同屏实验：切换图案、交换位置、整刷参考并返回。/ Run, swap, change patterns and show the full reference.
    out=run('settings,tap:110:740,tap:325:1018,tap:340:1150,tap:128:1150,tap:420:168,tap:340:1150,tap:543:1150,tap:594:168,back,back,back,quit')
    for cmd in (1300,1304,1303,1306,1307):
        assert f'settings command={cmd} status=0' in out,out
    assert out.count('settings command=1305 status=0')==2,out
    # WiFi网络：屏幕键盘输入名称ab与密码12345678；PC不能测试连接，选择仍然保存后写入状态目录。/ WiFi: type the name ab and password 12345678; the PC cannot test the connection, so saving anyway writes the state directory.
    out=run('settings,tap:100:870,tap:510:610,tap:78:948,tap:403:1044,tap:550:632,tap:46:756,tap:111:756,tap:176:756,tap:241:756,tap:306:756,tap:371:756,tap:436:756,tap:501:756,tap:550:632,tap:300:536,back,back,quit')
    assert 'settings command=37 status=0' in out and 'settings command=225 status=0' in out and 'settings command=226 status=0' in out and out.count('settings command=40 status=0')==2 and 'settings wifi_test status=0' in out and 'settings command=48 status=0' in out,out
    assert (state/'network.a').exists() or (state/'network.b').exists(),out
    # 不能关掉全部翻页方式（在 Tab 0 屏下三键关闭 KEY1/KEY3 时返回 PN_LIMIT=4）。/ All page-turn methods cannot be switched off.
    out=run('settings,tap:100:318,tap:580:290,back,back')
    assert 'settings command=441 status=4' in out,out
    # 字体、界面、书架依次切换后回到字体，返回回到设置首页。
    # Cycle Fonts, Display and Shelf, Back returns to Settings root, second Back to shelf.
    out=run('settings,tap:100:550,tap:340:162,tap:550:162,tap:186:162,back,back,quit','--font-dir',str(fonts))
    assert 'settings closed request=3' in out and 'font_manage command=1081 status=0' in out and 'settings command=1085 status=0' in out and 'font_manage command=1 status=0 screen=0 active=0' in out,out
    assert 'settings closed request=0' in out.split('font_manage command=1 ')[1],out
    # 模拟实体键，跨进程与横竖屏恢复，隐藏时两行均不得响应。/ Simulated keys and cross-process rotation preserve disabled choices.
    portrait='settings,tap:100:550,tap:550:162,'
    # 逆向焦点先到第四项封面书脊，再验证三个题字选项。/ Reverse focus starts at cover spines, followed by the three title controls.
    out=run(portrait+'tap:160:640,key-left,key-home,tap:120:1018,tap:120:950,tap:120:854,key-middle-long,back','--font-dir',str(fonts))
    for cmd in (1089,1088,1087,1086):
        assert out.count(f'settings command={cmd} status=0')==1,out
    out=run('settings,tap:800:190,tap:120:412,tap:500:510,tap:500:570,tap:500:630,tap:500:456,back,back','--orientation','landscape-l','--font-dir',str(fonts))
    assert 'settings command=1086 status=0' in out and 'command=1089 status=0' in out and 'command=1087 ' not in out and 'command=1088 ' not in out,out
    out=run(portrait+'tap:520:1050,tap:520:1050,back,back','--font-dir',str(fonts))
    assert out.count('settings command=1079 status=0')==1,out
    # 横屏四分类直达；快捷菜单和界面样式独立保存，字体与书库可往返。/ Four landscape categories; shortcuts and display choices save independently, with a direct route back to Fonts.
    land=('--orientation','landscape-r','--font-dir',str(fonts))
    out=run('settings,tap:800:190,tap:130:262,tap:1090:175,tap:1090:254,tap:130:337,tap:500:355,tap:160:240,tap:400:460,back,tap:130:412,tap:130:183,tap:100:90,back',*land)
    assert 'font_manage command=1081 status=0' in out and 'settings command=1082 status=0' in out,out
    assert 'settings command=902 status=0' in out and 'settings command=905 status=0' in out,out
    assert 'settings command=1200 status=0' in out and 'settings command=1083 status=0' in out,out
    assert 'settings command=1080 status=0' in out and 'font_manage command=1 status=0' in out,out
    for handedness in ('landscape-r','landscape-l'):
        out=run('settings,tap:100:194,tap:1100:45,tap:850:45,tap:1080:90,tap:60:90,back,quit','--orientation',handedness)
        assert out.count('settings command=56 status=0')==1,out
    # V2 锁屏与唤醒双页签：点「锁屏与唤醒」默认直达右侧「壁纸与遮罩」页签，顶栏切左 Tab 0 进入「锁屏与唤醒」参数页，再切回 Tab 1，返回回到设置首页。
    # V2 Lock & Wake 2-tab handoff: defaults to Wallpaper & Mask tab, switches left to Lock & Wake and back, Back returns to Settings root.
    out=run('settings,tap:100:638,tap:186:162,tap:496:162,back,back,quit','--wallpaper-dir',str(wallpapers))
    assert out.count('settings closed request=2')==2 and 'wallpaper_ui command=25 status=0' in out and 'wallpaper_ui command=1 status=0 screen=0 active=0' in out,out
    assert 'settings closed request=0' in out.split('wallpaper_ui command=1 ')[1],out
    # V2 全局排版（样式与显示）→ 正文字体：独立非双页签模式打开，点右半页签位不切换界面，返回回到全局排版而非设置首页。
    # V2 Global Typesetting (Style tab) -> Body Font: standalone non-tabbed font manager, returning back to Global Typesetting.
    out=run('settings,tap:100:230,tap:500:420,tap:180:560,tap:496:162,back,back,back,quit','--font-dir',str(fonts))
    assert 'settings closed request=527' in out and 'font_manage command=11' not in out and 'font_manage command=1 status=0' in out,out
    assert out.split('font_manage command=1 ')[1].count('settings command=1 status=0')==2,out
    # 验证刷新周期、当页补白与次翻补白联动、锁屏恢复和从持久配置读取新档位。/ Verify refresh policies, same-page push linkage, lock/wake and persisted levels.
    out=run('settings,tap:100:726,tap:500:502,tap:340:658,back,back')
    assert 'settings command=1316 status=0' in out and 'settings command=1313' not in out,out
    out=run('settings,tap:100:726,tap:180:502,tap:340:658,back,back')
    assert 'settings command=1315 status=0' in out and 'settings command=1313 status=0' in out,out
    out=run('settings,tap:100:726,tap:100:278,back,back,library,enter,next,previous,lock,lock,back')
    assert 'settings command=13 status=0 flags=208' in out and 'lock_preview wake status=0' in out,out
    out=run('settings,tap:100:726,tap:560:278,back,back')
    assert 'settings open status=0 flags=208' in out and 'settings command=14 status=0 flags=224' in out,out
    # 上下两分方案重开后可在下半屏前翻，在上半屏回到起点。/ Test the persisted top/bottom tap scheme on real reader pages.
    out=run('settings,tap:100:318,tap:419:162,tap:500:350,back,back')
    assert 'settings command=481 status=0' in out,out
    out=run('enter,tap:340:900,tap:340:200,back')
    assert out.count('library_turn pointer=1 status=0')==2 and 'library_confirmed offset=0' in out.split('library_turn pointer=1 status=0')[2],out
    out=run('settings,tap:100:318,tap:419:162,tap:160:350,back,back')
    assert 'settings command=480 status=0' in out,out
    # 中键与手势分别锁屏，书签手势存入后可以直接在正文打开书签列表。/ Lock via both bindings and inspect the bookmark directly from the body.
    out=run('settings,tap:100:318,tap:264:162,tap:342:538,tap:342:646,tap:342:730,tap:342:904,back,back')
    assert 'settings command=426 status=0' in out and 'settings command=430 status=0' in out,out
    out=run('enter,press:340:800,release:340:440,bookmarks,mark-back,press:340:420,release:340:810,enter,key-middle-long,enter,back')
    assert 'bookmark_ui open status=0 mode=1 count=1' in out and out.count('lock_preview wake status=0')==2,out
    # 同一组绑定在四个一级页的真实触控入口生效。/ Exercise both bindings on each root using ordinary pointer events.
    run('settings,tap:100:318,tap:264:162,tap:342:538,tap:342:778,tap:342:730,tap:342:904,back,back')
    for tab,view in ((80,16),(255,17),(428,11),(596,8)):
        out=run(f'tap:{tab}:1150,press:340:800,release:340:440,press:340:420,release:340:810,enter,press:340:800,release:340:440')
        refresh=[line for line in out.splitlines() if line.startswith('root full refresh')]
        assert refresh==[f'root full refresh view={view} status=0']*2,out
        assert out.count('lock_preview status=0')==1 and out.count('lock_preview wake status=0')==1,out
    # 阅读正文「中键长按动作」5 档配置切换、持久化与阅读内真实触发回归（V2 屏下三键直达，KEY2_LONG 在 y=628..723）。
    # Reading-body KEY2 long-press action: switching all 5 segments, persistence, and live trigger regression.
    # 1) 菜单 (476): 阅读中长按打开工具栏，工具栏打开态再长按仍按子页/浮层规范关闭。
    out=run('settings,tap:100:318,tap:215:676,back,back')
    assert 'settings command=476 status=0' in out,out
    out=run('enter,key-middle-long,key-middle-long,back')
    assert 'toolbar open status=0' in out and 'reading settings middle status=0 active=0' in out and 'lock_preview' not in out,out
    # 2) 排版 (477): 阅读中长按直接打开本书排版，排版页内再长按仍取消返回正文。
    out=run('settings,tap:100:318,tap:341:676,back,back')
    assert 'settings command=477 status=0' in out,out
    out=run('enter,key-middle-long,key-middle-long,back')
    assert 'style_ui open status=0' in out and 'lock_preview' not in out,out
    # 3) 首页 (478): 阅读中长按离开阅读返回首页。
    out=run('settings,tap:100:318,tap:467:676,back,back')
    assert 'settings command=478 status=0' in out,out
    out=run('enter,key-middle-long')
    assert 'reading middle home status=0' in out and 'lock_preview' not in out,out
    # 4) 关闭 (479): 阅读中长按无动作，不锁屏也不开工具栏/排版/回首页。
    out=run('settings,tap:100:318,tap:593:676,back,back')
    assert 'settings command=479 status=0' in out,out
    out=run('enter,key-middle-long,back')
    assert 'reading middle long off' in out and 'lock_preview' not in out and 'toolbar open' not in out and 'style_ui open' not in out and 'reading middle home' not in out,out
    # 5) 恢复默认锁屏 (475): 阅读中长按重新触发锁屏并可正常唤醒。
    out=run('settings,tap:100:318,tap:89:676,back,back')
    assert 'settings command=475 status=0' in out,out
    out=run('enter,key-middle-long,enter,back')
    assert 'lock_preview status=0' in out and 'lock_preview wake status=0' in out,out
    # 每次重新启动均从同一目录回读，不传 --orientation。/ Relaunch on the same state without overriding orientation.
    with tempfile.TemporaryDirectory() as isolated:
        state=pathlib.Path(isolated)
        def restart(route,dimensions,target=None):
            captures=state/('frames-'+str(len(list(state.glob('frames-*')))))
            captures.mkdir()
            env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_FRAME_DIR=str(captures),
                     PN_SIM_LIBRARY_SCRIPT='library,settings,'+route+',window-close')
            result=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state)],
                                  env=env,capture_output=True,text=True,timeout=120)
            log=result.stdout
            assert result.returncode==0 and 'used=0 live=0' in log,(route,log,result.stderr)
            assert all(p.read_bytes()[:32].splitlines()[1]==dimensions for p in captures.glob('*.pgm'))
            assert 'settings=0 tab=0' in log,log
            if target is None:
                assert 'orientation_changed=' not in log,log
            else:
                assert f'orientation_changed={target}' in log,log
            return log
        port=b'684 1216'
        land=b'1216 684'
        log=restart('tap:100:726,tap:342:904,tap:80:90,tap:180:686',port)
        assert 'settings command=1063 status=0' in log and not list(state.glob('display_orient.*')),log
        restart('tap:100:726,tap:342:904,tap:480:686',port,1)
        restart('tap:1076:476,tap:748:422',land,2)
        restart('tap:730:476,tap:748:422',land,0)
        log=restart('tap:100:407,tap:95:196,back,tap:80:20,tap:80:90',port)
        assert 'settings command=381 status=0' in log and log.count('settings=21 tab=0')==3,log
        assert log.count('settings=0 tab=0')==2,log

print('settings window: V2 2-layer tabs, seamless handoffs, gesture persistence, vertical taps, refresh levels, lock/wake, all-off refusal, key2 long actions and sub-page navigation passed')
