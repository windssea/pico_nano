"""书架密度/样式保存、二十四本选书与分页回归。 / Shelf density/style persistence, 24-book selection and pagination regression."""
import os
import pathlib
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as folder:
    root = pathlib.Path(folder)
    books = root / "books"
    books.mkdir()
    for i in range(44):
        (books / f"book{i:02}.txt").write_text("Read Pico remembers this book.\n" * 60, encoding="utf8")
    state = root / "state"
    state.mkdir()

    def run(script, capture=None):
        env = dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_LIBRARY_SCRIPT="library,"+script)
        if capture is not None:
            env["PN_SIM_FRAME_DIR"] = str(capture)
        result = subprocess.run(
            [sys.argv[1], "--library", str(books), "--state-dir", str(state)],
            env=env,
            capture_output=True, text=True, timeout=120,
        )
        assert result.returncode == 0 and "used=0 live=0" in result.stdout, (result.stdout, result.stderr)
        return result.stdout

    # 保存四列拟物，退出设置后立即重分页。/ Save four-column skeuomorphism and re-page on leaving settings.
    out = run("settings,tap:100:550,tap:550:320,tap:550:470,back,back,tap:580:650,back,library-next,library-previous,quit")
    assert "columns=4 style=2" in out and "library_open name=book07.txt" in out, out
    assert "library_page first=book12.txt" in out and "library_page first=book00.txt" in out, out
    assert (state / "shelf.a").is_file() or (state / "shelf.b").is_file()
    # 重启仍为四列，第7/8项和分页的命令不冲突。/ Four columns survive restart; books seven/eight do not collide with paging commands.
    out = run("tap:420:650,back,tap:580:650,back,library-next,library-next,library-previous,quit")
    assert "library_open name=book06.txt" in out and "library_open name=book07.txt" in out, out
    assert "library_page first=book12.txt" in out and "library_page first=book12.txt" in out, out
    # 切回三列书脊，同时检查四列书籍菜单与列表仍使用五项分页。/ Return to three-column spines; also verify the fourth-column menu and five-item list paging.
    out = run("press:600:650,wait:800,release:600:650,back,settings,tap:100:550,tap:310:320,tap:180:640,back,back,library-next,tap:600:190,tap:496:338,library-next,quit")
    assert "actions open index=7" in out and "columns=3 style=3" in out, out
    assert "library_page first=book24.txt" in out and "library_page first=book05.txt" in out, out
    out = run("library-next,quit")
    assert "library_page first=book24.txt" in out, out
    # 初始无焦点；主动键盘导航才出现书名下划线，返回书架后恢复。/ No initial focus; deliberate keyboard navigation adds a caption underline and returning clears it.
    capture = root / "focus-frames"
    capture.mkdir()
    out = run("toc-down,toc-down,enter,back,quit", capture)
    assert "library_open name=book01.txt" in out, out
    frames = [p.read_bytes().split(b"\n", 3)[3] for p in sorted(capture.glob("*.pgm"))]
    assert len(frames) >= 5
    def at(frame, x, y):
        return frame[y * 684 + x]
    def marked(frame):
        # 首层书底为 498，焦点线位于其下 6 至 8 像素。/ The focus line spans 6–8 px below the first tier's foot at 498.
        return {x for x in range(684) if at(frame,x,498+7)==0}
    # 封面加载可能多呈现一帧，按焦点事件定位。/ Locate focus updates by event, allowing extra cover frames.
    updates = []
    for line in out.splitlines():
        if line.startswith("ui_frame="):
            current = int(line.split()[0].split("=")[1])-1
        elif line.startswith("shelf_focus before="):
            updates.append(current)
    assert len(updates)>=2 and 0<updates[0]<updates[1], out
    base = marked(frames[updates[0]-1])
    first=marked(frames[updates[0]])-base
    second=marked(frames[updates[1]])-base
    assert first and second and max(first)<min(second)
    assert not marked(frames[-1]).intersection(second)

    # 最后一层最右边的第24本仍能点击、长按和翻页。/ The rightmost book on tier three retains tap, hold and paging.
    out=run("settings,tap:100:550,tap:550:320,back,back,tap:574:920,back,press:574:920,wait:800,release:574:920,back,library-next,library-previous,quit")
    assert "library_open name=book23.txt" in out and "actions open index=23" in out, out
    assert "library_page first=book24.txt" in out and "library_page first=book00.txt count=24" in out, out

    # 纸页恢复可调密度；重启仍按四列十二本分页。/ Paper restores adjustable density and persists twelve-book pages across restart.
    out=run("settings,tap:100:550,tap:550:640,tap:550:320,back,back,quit")
    assert "columns=4 style=4" in out, out
    out=run("library-next,quit")
    assert "library_page first=book12.txt" in out, out

    # 标题只显隐目录，工具在目录隐藏时依然能用，重启后保留选择。
    # The title only toggles the folder picker. Tools remain available after hiding it and restarting.
    out=run("tap:72:100,tap:600:190,tap:496:418,back,quit")
    assert "library folder_hidden=1 status=0" in out and out.count("index open status=0")==1, out
    out=run("tap:170:100,tap:600:190,key:3,key:3,key:3,key-home,back,tap:72:100,quit")
    assert "library folder_hidden=0 status=0" in out and out.count("index open status=0")==1, out
    out=run("tap:600:190,tap:496:488,tap:600:190,tap:496:558,back,tap:600:190,tap:496:628,back,window-close")
    assert "shelf_sort mode=1 status=0" in out, out

    # 横屏样式覆盖跨进程保留，书名扩展命中随实际显示切换。/ Landscape overrides survive restarts and the caption hit area follows visibility.
    land_state = root / "land-state"
    land_state.mkdir()

    def landscape(script, capture=None, orientation="landscape-r"):
        env = dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_LIBRARY_SCRIPT="library," + script)
        if capture is not None:
            env["PN_SIM_FRAME_DIR"] = str(capture)
        result = subprocess.run(
            [sys.argv[1], "--orientation", orientation, "--library", str(books), "--state-dir", str(land_state)],
            env=env, capture_output=True, text=True, timeout=120,
        )
        assert result.returncode == 0 and "used=0 live=0" in result.stdout, (result.stdout, result.stderr)
        return result.stdout

    settings = "settings,tap:800:190,"
    out = landscape(settings + "tap:1050:222,tap:650:455,tap:650:530,tap:540:340,tap:1060:530,tap:360:340,back,back,tap:51:312,library-next,quit")
    for command in (1072, 1075, 1077, 1078):
        assert f"settings command={command} status=0" in out, out
    assert "library_open name=" not in out and "library_page first=book12.txt" in out, out
    out = landscape("tap:51:312,tap:120:200,back," + settings + "tap:540:340,back,back,tap:51:312,back,quit")
    assert out.count("library_open name=book00.txt") == 2, out
    out = landscape(settings + "tap:360:340,tap:1080:612,back,back,tap:51:312,back,quit")
    assert "settings command=1079 status=0" in out and "library_open name=book00.txt" in out, out

    # 检查真实六列卡片和收藏切换，图标内部必须有墨迹。/ Exercise six-column tiles and favorite toggles, checking ink inside the icon.
    for hand in ("landscape-r", "landscape-l"):
        land_state = root / hand
        land_state.mkdir()
        frames = root / (hand+"-frames")
        frames.mkdir()
        toggle = "press:121:203,wait:800,release:121:203,tap:380:418,back,library,"
        out = landscape(settings+"tap:1050:196,tap:1090:332,tap:650:454,tap:1060:530,back,back,library,"+toggle+toggle+"quit",frames,hand)
        assert "active=1 favorite=1" in out and "active=1 favorite=0" in out, out
        def area(number,x,y,w,h):
            data=(frames/f"frame-{number:04}.pgm").read_bytes().split(b"\n255\n",1)[1]
            return b"".join(data[row*1216+x:row*1216+x+w] for row in range(y,y+h))
        for x in (306,1030):
            assert area(8,x,266,140,96).count(0)>=100
        assert area(15,83,142,16,16).count(0)>=20
        assert area(11,78,138,24,24)==area(19,78,138,24,24)

print("shelf appearance: persistence, dense shelf identities, menus, bidirectional paging and list density passed")
