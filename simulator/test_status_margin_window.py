"""TXT/EPUB 状态栏偏移与恢复。 / TXT and EPUB status bar offsets and resumes."""
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from make_sim_library import epub as make_epub

exe = str(Path(sys.argv[1]).resolve())
width = 684
progress_y = 1167
settings = "settings,tap:100:406,tap:247:480"
adjust = ",".join(["tap:610:710", "tap:350:880", "tap:160:950",
                   "tap:420:880", "tap:420:880"] + ["tap:610:950"] * 7)

with TemporaryDirectory() as temporary:
    root = Path(temporary)
    for ext in ("txt", "epub"):
        case = root / ext
        books, state, cache = (case / name for name in ("books", "state", "cache"))
        for directory in (books, state, cache):
            directory.mkdir(parents=True)
        book = books / f"远山 PicoNano Letters.{ext}"
        if ext == "txt":
            book.write_text(("第一章 春日 Chapter One\n" +
                             "山中来信。The pages of this book should stay in order.\n" * 100), encoding="utf8")
        else:
            make_epub(book, "远山 PicoNano Letters", "3.0")

        def run(name, script, clock="12:34"):
            frames = case / name
            frames.mkdir()
            env = dict(os.environ, SDL_VIDEODRIVER="dummy", PN_SIM_CLOCK=clock,
                       PN_SIM_LIBRARY_SCRIPT=script + ",window-close",
                       PN_SIM_FRAME_DIR=str(frames), PN_SIM_CAPTURE_READING="1",
                       PN_READING_CACHE=str(cache))
            result = subprocess.run([exe, "--library", str(books), "--state-dir", str(state)],
                                    capture_output=True, text=True, timeout=45, env=env)
            assert result.returncode == 0 and "used=0 live=0" in result.stdout, (result.stdout, result.stderr)
            captures = [int(n) for n in re.findall(r"reading_frame=(\d+)", result.stdout)]
            assert captures, result.stdout
            pixels = [(frames / f"frame-{n:04}.pgm").read_bytes().split(b"\n", 3)[3] for n in captures]
            return pixels, result.stdout

        baseline, _ = run("baseline", settings + ",back,back,library,enter,wait:500")
        adjusted, output = run("adjusted", settings + "," + adjust + ",back,back,library,enter,wait:500")
        assert all(f"settings command={cmd} status=0" in output for cmd in (1051, 1052, 1054, 1057)), output
        body = slice(90 * width, 1130 * width)
        assert baseline[-1][body] == adjusted[-1][body], ext
        base_track = baseline[-1][progress_y * width:(progress_y + 1) * width]
        new_track = adjusted[-1][progress_y * width:(progress_y + 1) * width]
        assert base_track[23] == base_track[660] == 255 and base_track[24] < 255 and base_track[659] < 255, ext
        assert new_track[0] < 255 and new_track[523] < 255 and new_track[524:] == bytes([255]) * 160, ext

        restored, output = run("restored", "library,enter,wait:500,lock,lock,wait:500")
        assert "lock_preview wake status=0" in output, output
        assert restored[-1] == adjusted[-1], ext

        # 只改下栏屏边距：进度轨上移 2px，上栏像素保持，重启后结果一致。
        # Move just the lower bar by 2px while preserving upper pixels and restart consistency.
        split, output = run("split", settings + ",tap:610:810,back,back,library,enter,wait:500")
        assert "settings command=1059 status=0" in output, output
        assert split[-1][:70 * width] == adjusted[-1][:70 * width], ext
        assert split[-1][(progress_y - 2) * width:(progress_y - 1) * width] == new_track, ext
        split_restored, _ = run("split-restored", "library,enter,wait:500")
        assert split_restored[-1] == split[-1], ext
        run("reset-edge", settings + ",tap:420:810,back,back,library,enter,wait:500")

        later, output = run("turn-and-refresh", "library,enter,wait:500,tap:670:1195,back,next,wait:500,previous,wait:500",
                            clock="08:59")
        assert "jump_ui open status=0" in output and output.count("library_turn pointer=0 status=0") == 2, output
        assert later[-1][body] == adjusted[-1][body], ext
        assert later[-1][:70 * width] != adjusted[-1][:70 * width], ext
        later_track = later[-1][progress_y * width:(progress_y + 1) * width]
        assert later_track[0] < 255 and later_track[523] < 255 and later_track[524:] == bytes([255]) * 160, ext

print("Status bar margins: TXT and EPUB, independent offsets, body pixels, full-band tap, page turns and cold/warm recovery passed")
