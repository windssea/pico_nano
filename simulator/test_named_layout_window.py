"""命名排版跨全局、TXT 和 EPUB 的保存、载入与失效保护。/ Cross-scope profile persistence and missing-resource protection."""
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

repo = Path(__file__).resolve().parents[1]
exe = str(Path(sys.argv[1]).resolve())
sys.path.insert(0,str(repo/'tools'))
from make_sim_library import epub as make_epub

with TemporaryDirectory() as temp:
    root = Path(temp)
    books, fonts, state = (root / name for name in ("books", "fonts", "state"))
    for path in (books, fonts, state):
        path.mkdir()
    primary, fallback = fonts / "primary.ttf", fonts / "fallback.ttf"
    shutil.copyfile(repo / "assets/fonts/read-pico-ui.ttf", primary)
    shutil.copyfile(repo / "tests/fixtures/font-fallback.ttf", fallback)
    txt, epub = books / "a.txt", books / "b.epub"
    txt.write_text("第一章 春雨\n" + "测试方案。\n" * 240, encoding="utf8")
    make_epub(epub,"第二册","3.0")

    def run(script, *opts):
        env = dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_LIBRARY_SCRIPT="library," + script + ",window-close")
        r = subprocess.run([exe, "--library", str(books), "--font-dir", str(fonts), "--state-dir", str(state), *opts],
                           capture_output=True, text=True, timeout=65, env=env)
        assert r.returncode == 0 and "used=0 live=0" in r.stdout, (r.stdout, r.stderr)
        return r.stdout

    def latest(stem, magic):
        records = [path.read_bytes() for path in state.glob(stem + ".[ab]")]
        assert records, stem
        sequence = 12 if magic == b"PNFP" else 8
        record = max(records, key=lambda data: struct.unpack_from("<Q", data, sequence)[0])
        start = 20 if magic == b"PNFP" else 16
        assert record[start:start+4] == magic
        return record[start+4:-4]

    picker = "tap:580:350"
    settings = "settings,tap:100:230"
    save = "tap:330:1110,tap:510:620"
    load = "tap:540:1110"
    slot2 = "tap:500:238"
    slot16 = "tap:500:910"
    # 全局基线为紧凑；编号二存默认名称。/ Save the compact global baseline in slot two.
    run(f"{settings},tap:264:350,{picker},{slot2},{save}")
    assert "排版2".encode() in latest("layout-2", b"PNLP")
    # 编号十六同样可正常保存，且空槽位 3..15 不写盘。/ Slot 16 persists cleanly while empty slots 3..15 write nothing.
    run(f"{settings},{picker},{slot16},{save}")
    assert "排版16".encode() in latest("layout-16", b"PNLP")
    for empty_slot in range(3, 16):
        assert not list(state.glob(f"layout-{empty_slot}.*")), empty_slot
    # 改一个底栏槽，再保存当前书的实际正文和备用字体。/ Capture a custom bottom slot and the two effective font files.
    run(f"settings,tap:100:406,tap:337:353,tap:320:902,tap:610:810,back,back,enter,styles,tap:420:350,tap:250:540,{picker},{save}",
        "--font", str(primary), "--fallback-font", str(fallback))
    record = latest("layout-1.0.fonts", b"PNFP")
    assert str(primary).encode() in record and str(fallback).encode() in record, record
    slot_bar = latest("layout-1.0.sbar", b"PNSB")
    assert slot_bar != latest("layout-2.0.sbar", b"PNSB")
    assert slot_bar[0] == 7 and slot_bar[6] == 4 and slot_bar[21] == 5, slot_bar
    # 键盘改名仅改名称，不覆盖正文参数。/ Rename via keyboard without recapturing the layout.
    run(f"{settings},{picker},tap:120:1110,tap:100:620,tap:155:1140,tap:82:950,tap:510:620")
    assert latest("layout-1", b"PNLP")[2:] == b"a\0"
    run(f"{settings},{picker},{load}")
    assert latest("global-layout.0.fonts", b"PNFP") == record
    assert latest("global-layout.0.sbar", b"PNSB") == slot_bar
    assert struct.unpack_from("<H",latest("global-layout.0.style",b"PNTS"),36)[0]==56
    assert struct.unpack_from("<H",latest("global-layout.0.style",b"PNTS"))[0] & 0x200
    # 从同一列表将紧凑方案载入 EPUB，正文重开，其他书与全局保持独立。/ Apply compact to EPUB and reopen at its reading position.
    out=run(f"toc-down,toc-down,enter,styles,{picker},{slot2},{load},wait:250,styles")
    assert out.count("library_open name=b.epub") >= 2 and "pixels=36" in out, out
    book=hashlib.sha256(epub.read_bytes()).hexdigest()+".layout"
    assert struct.unpack_from("<H",latest(book+".0.style",b"PNTS"),36)[0]==36
    assert latest(book+".0.sbar",b"PNSB")==latest("layout-2.0.sbar",b"PNSB")
    # 重新启动再覆盖本书，检查跨进程持久化及上次的非活动配置组。/ Restart and switch book banks once more.
    out=run(f"toc-down,toc-down,enter,styles,{picker},{load},wait:250,styles")
    assert "pixels=36" in out and "pixels=56" in out, out
    assert str(primary).encode() in latest(book+".1.fonts",b"PNFP")
    assert struct.unpack_from("<H",latest(book+".1.style",b"PNTS"))[0] & 0x200
    # 人为移走测试字体，整组载入必须失败，原生效组保持不变。/ Removing the sample font must leave the active group untouched.
    run(f"{settings},{picker},{slot2},{load}")
    # 书内跟随全局应同时清除字体、状态栏、排版覆盖。/ Following global drops all three book overrides together.
    out=run("toc-down,toc-down,enter,styles,tap:140:1150,wait:250,styles")
    assert "pixels=56" in out and "pixels=36" in out,out
    # 在 TXT 上跨范围加载并再次打开。/ Load the same shared layout into TXT and reopen.
    out=run(f"enter,styles,{picker},{load},wait:250,styles")
    assert out.count("library_open name=a.txt")>=2 and "pixels=56" in out,out
    for source in (txt,epub):
        env=dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_INPUT_SCRIPT=f"styles,{picker},{slot2},{load},styles,window-close")
        direct=subprocess.run([exe,"--book",str(source),"--state-dir",str(state)],env=env,capture_output=True,text=True,timeout=35)
        assert direct.returncode==0 and "used=0 live=0" in direct.stdout and "pixels=36" in direct.stdout,(source,direct.stdout,direct.stderr)
    # 中文名称在重新运行后仍能读回。/ A composed Chinese name persists across sessions.
    run(f"{settings},{picker},{slot2},tap:120:1110,tap:100:620,tap:465:1040,tap:505:850,tap:510:620")
    chinese=latest("layout-2",b"PNLP")[2:-1].decode("utf8")
    assert len(chinese)==1 and ord(chinese)>127,chinese
    before={p.name:p.read_bytes() for p in state.glob("global-layout*")}
    primary.unlink()
    out=run(f"{settings},{picker},{load}")
    assert "settings command=3003 status=0" not in out,out
    assert before=={p.name:p.read_bytes() for p in state.glob("global-layout*")}
    # 损坏非活动字体记录，不能提交其前面已写入的排版分量。/ An inactive font write failure must not publish an already staged style.
    shutil.copyfile(repo/"assets/fonts/read-pico-ui.ttf",primary)
    head=latest("global-layout",b"PNLP")
    active=head[1]
    for path in state.glob(f"global-layout.{1-active}.fonts.[ab]"):
        path.write_bytes(b"broken")
    active_records={p.name:p.read_bytes() for p in state.glob(f"global-layout.{active}.*")}
    out=run(f"{settings},{picker},{load}")
    assert "settings command=3003 status=0" not in out and latest("global-layout",b"PNLP")==head,out
    assert active_records=={p.name:p.read_bytes() for p in state.glob(f"global-layout.{active}.*")}
print("Named layouts: names, both font references, reading-bar slots, cross-scope load, restart and missing-asset checks passed")
