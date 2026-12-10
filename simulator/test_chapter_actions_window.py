"""真实 SDL 输入与跨进程存档。 / SDL window input and cross-process persistence."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from zipfile import ZIP_STORED, ZipFile


def make_book(path):
    with ZipFile(path, "w") as epub:
        epub.writestr("mimetype", "application/epub+zip", compress_type=ZIP_STORED)
        epub.writestr("META-INF/container.xml", '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
                      '<rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        manifest = "".join(f'<item id="c{i}" href="c{i}.xhtml" media-type="application/xhtml+xml"/>' for i in range(1, 5))
        spine = '<itemref idref="c1"/><itemref idref="c2"/><itemref idref="c4" linear="no"/><itemref idref="c3"/>'
        epub.writestr("book.opf", '<package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id">'
                      '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>章节测试</dc:title>'
                      f'<dc:identifier id="id">chapters</dc:identifier></metadata><manifest>{manifest}</manifest>'
                      f'<spine>{spine}</spine></package>')
        for i in range(1, 5):
            body = "".join(f"<p>章节 {i} · 段落 {p:02d} · 阅读位置验证。</p>" for p in range(48))
            epub.writestr(f"c{i}.xhtml", '<html xmlns="http://www.w3.org/1999/xhtml">'
                          f"<body><h1>第{i}章</h1>{body}</body></html>")


def verify(root):
    books = root / "books"
    state = root / "state"
    books.mkdir(parents=True)
    state.mkdir()
    book = books / "chapter.epub"
    make_book(book)
    peer = "device Free_2 11:22:33:44:3A:7F 1 -48 jw 21:1:vendor"
    network = "settings,tap:100:870,tap:496:169"
    up = "press:340:800,release:340:440"
    down = "press:340:420,release:340:810"

    def run(name, commands, frames=()):
        script = "library," + commands + ",window-close"
        assert len(script) <= 500
        fixture = root / "ble.txt"
        fixture.write_text("\n".join([peer, *frames]) + "\n", encoding="utf-8")
        env = dict(os.environ, SDL_VIDEODRIVER=os.getenv("PN_CHAPTER_TEST_DRIVER", "dummy"),
                   PN_SIM_LIBRARY_SCRIPT=script, PN_SIM_CLOCK="12:00")
        if os.getenv("PN_CHAPTER_TEST_OUTPUT"):
            frame_dir = root / name
            frame_dir.mkdir()
            env["PN_SIM_FRAME_DIR"] = str(frame_dir)
        result = subprocess.run([sys.argv[1], "--library", str(books), "--state-dir", str(state),
                                 "--ble-script", str(fixture)], env=env, capture_output=True, text=True, timeout=90)
        if os.getenv("PN_CHAPTER_TEST_OUTPUT"):
            (root / f"{name}.log").write_text(result.stdout + result.stderr, encoding="utf-8")
        assert result.returncode == 0 and "used=0 live=0" in result.stdout, (result.stdout, result.stderr)
        return result.stdout

    def opened(out, section):
        assert f"epub_library_position path=c{section}.xhtml element=3 run=0 offset=0" in out, out

    def opened_inside(out, section):
        start = re.search(rf"epub_library_position path=c{section}\.xhtml element=(\d+)", out)
        assert start and int(start[1]) > 3, out

    def turns(out, source):
        return re.findall(rf"library_turn {source} status=(\d+)", out)

    out = run("gesture-settings", "settings,tap:100:318,tap:264:162,tap:342:538,tap:342:1030,"
              "tap:342:712,tap:342:966,back,back")
    assert "settings command=432 status=0" in out and "settings command=431 status=0" in out, out
    out = run("horizontal", f"enter,{down},{up},wait:600,next,wait:2000")
    opened(out, 1)
    assert turns(out, "pointer=1") == ["3", "0"], out
    out = run("horizontal-prev-from-middle", f"enter,{down},wait:600,next,wait:2000")
    opened_inside(out, 2)
    assert turns(out, "pointer=1") == ["0"], out
    out = run("horizontal-next-from-middle", f"enter,{up},{up},{up},{down}")
    opened_inside(out, 1)
    assert turns(out, "pointer=1") == ["0", "0", "3", "0"], out
    out = run("vertical-style", "enter,wait:300,styles,wait:350,tap:250:540,wait:300,style-apply")
    assert "style_ui command=852 status=0" in out and "style_ui command=2 status=0" in out, out
    out = run("vertical", "enter,wait:800,pnt:swipe 340 420 340 810 240,wait:800,"
              "pnt:swipe 340 800 340 440 240,wait:800,pnt:swipe 340 800 340 440 240,wait:800,"
              "pnt:swipe 340 800 340 440 240,wait:300")
    opened(out, 2)
    assert turns(out, "pointer=1") == ["0", "0", "0", "3"], out
    opened(run("gesture-restart", "enter"), 3)

    out = run("pair", network + ",tap:340:268,tap:340:956,tap:340:360,tap:480:736,back,back")
    assert "ble_sim req=1026 state=8 wanted=1 active=0" in out, out
    peer_records = {file.name: file.read_bytes() for file in state.glob("ble_peers.[ab]")}
    assert peer_records

    def notify(key):
        return f"notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 {key:02X}"

    def capture(key):
        return [notify(key), "notify 21 00", notify(key)]

    def steps(count):
        return ",ble-step" * count

    frames = ["tick 400", *capture(1), *capture(2), *capture(1), *capture(3), *capture(4), notify(3), notify(4)]
    commands = network + ",tap:130:858,tap:130:858,tap:340:858" + steps(7) + ",tap:487:786" + steps(6)
    commands += ",tap:586:786" + steps(5) + ",tap:500:886,back,back"
    out = run("learn", commands, frames)
    assert out.count("ble_sim req=1038 state=8") == 2 and "ble_sim req=1029 state=8" in out, out
    assert "ble_sim reader_action=" not in out and list(state.glob("ble_maps0.[ab]")), out
    assert peer_records == {file.name: file.read_bytes() for file in state.glob("ble_peers.[ab]")}

    # 组合帧不匹配；菜单内丢弃；已学习的章键在正文触发一次。/ Ignore a distinct combo and suppress menu input; emit one body action per learned press.
    frames = [notify(3), "notify 21 00", notify(0x34), notify(4), notify(4), "notify 21 00",
              notify(3), "notify 21 00", notify(4), "notify 21 00", notify(3)]
    out = run("ble-restart", "enter,tools" + steps(2) + ",back" + steps(9), frames)
    opened(out, 3)
    assert turns(out, "pointer=0 ble=1") == ["3", "0", "0", "0"], out
    assert re.findall(r"ble_sim reader_action=\d+ bt_action=(\d+)", out) == ["9", "8", "9", "8"], out
    opened(run("ble-position-restart", "enter"), 2)

    book.unlink()
    (books / "plain.txt").write_text("没有章节的纯文本阅读样本。\n" * 240, encoding="utf-8")
    out = run("txt", f"{up},enter,{up},{down}" + steps(1), [notify(4)])
    assert turns(out, "pointer=1") == ["3", "3"] and turns(out, "pointer=0 ble=1") == ["3"], out
    out = run("txt-restart", "enter")
    assert "library_position offset=0" in out, out


output = os.getenv("PN_CHAPTER_TEST_OUTPUT")
if output:
    verify(Path(output))
else:
    with tempfile.TemporaryDirectory() as folder:
        verify(Path(folder))
print("chapter actions: gesture and BLE configuration, EPUB chapter boundaries, TXT no-op, and restart passed")
