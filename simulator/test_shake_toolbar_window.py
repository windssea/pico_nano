"""工具栏晃动开关、持久化与 J 键回归。 / Toolbar shake switch, persistence and J key regression."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


with TemporaryDirectory() as temp:
    root = Path(temp)
    books, state = root / "books", root / "state"
    books.mkdir()
    (books / "book.txt").write_text("第一章 山中来信\n" + "今天的山路很安静。\n" * 500, encoding="utf8")
    fixture = root / "ble.txt"
    fixture.write_text("device Free_2 11:22:33:44:3A:7F 1 -48 jw 21:1:vendor\n", encoding="utf8")

    def run(script, ble=False):
        extras = ["--ble-script", str(fixture)] if ble else []
        result = subprocess.run([sys.argv[1], "--library", str(books), "--state-dir", str(state), *extras],
                                env=dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_CLOCK="12:34",
                                         PN_SIM_LIBRARY_SCRIPT=f"library,enter,{script},window-close"),
                                capture_output=True, text=True, timeout=45)
        assert result.returncode == 0 and "used=0 live=0" in result.stdout, (result.stdout, result.stderr)
        return result.stdout

    def saved_shake():
        records = [path.read_bytes() for path in state.glob("gestures.[ab]")]
        latest = max(records, key=lambda raw: int.from_bytes(raw[8:16], "little"))
        at = latest.index(b"PNGS")
        return tuple(latest[at+21:at+23])

    output = run("key:j,tools,tap:342:880,tap:490:880,key:j,tap:320:780,key:j", ble=True)
    assert output.count("toolbar open status=0") == 2 and output.count("shake_turn simulated") == 1, output
    assert saved_shake() == (1, 1)

    # 以无蓝牙全宽布局重开，在左端关闭后 J 立即停止翻页。
    # Reopen in the shake-only layout and disable it from the left half; J stops turning pages immediately.
    output = run("key:j,tools,tap:40:880,back,key:j")
    assert output.count("toolbar open status=0") == 2 and output.count("shake_turn simulated") == 1, output
    assert saved_shake() == (0, 1)

    output = run("key:j,tools,tap:640:880,back,key:j")
    assert output.count("shake_turn simulated") == 1 and saved_shake() == (1, 1), output

    # 破坏夹具日志触发保存失败，开关留在原位置，J 仍保持关闭。
    # Corrupt fixture journals to trigger a rejected save; the sheet stays open and J remains disabled.
    for path in state.glob("gestures.[ab]"):
        path.write_bytes(b"broken")
    output = run("tools,tap:490:880,back,key:j")
    assert output.count("toolbar open status=0") == 2 and "shake_turn simulated" not in output, output

print("Shake toolbar: split/gap hit, full-width hit, restart, rejected save and J key passed")
