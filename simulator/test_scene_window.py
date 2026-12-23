"""可见或离屏窗口共用同一回归。/ Run the same regression with visible or headless SDL."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    books = root / "books"
    books.mkdir()
    (books / "roundtrip.txt").write_text("".join(f"{i} 书架与正文往返，核对已确认位置。\n" for i in range(1600)), encoding="utf-8")
    trial = "PN_SIM_FRAME_SLOTS" in os.environ
    script = ("library,settings,key-confirm,key-confirm,key-left,back," if trial else "library,") + "enter,next,previous,back,enter,next,back," * 10 + "close-window"
    assert len(script) <= 500
    env = dict(os.environ, SDL_VIDEODRIVER=os.getenv("SDL_VIDEODRIVER", "dummy"),
               PN_SIM_LIBRARY_SCRIPT=script, PN_SIM_CLOCK="12:00", PN_SIM_TIMING="1",
               PN_SIM_FRAME_DIR=tmp, PN_SIM_CAPTURE_READING="1")
    run = subprocess.run([sys.argv[1], "--library", str(books), "--state-dir", str(root / "state")],
                         env=env, capture_output=True, text=True, timeout=180)
    log = run.stdout
    if trial:
        metrics = next(line for line in log.splitlines() if line.startswith("frame_trial"))
        values = dict(re.findall(r"(\w+)=(\d+)", metrics))
        assert values["slots"] == env["PN_SIM_FRAME_SLOTS"] and values["corrupt"] == "0", metrics
        assert values["requests"] == values["success"] and int(values["requests"]) >= 3, metrics
        # 每次准备翻页只查一次邻页。/ Each turn preparation checks its neighbor once.
        turns = re.findall(r"cache phase=txt\.(next|previous) kind=0 .*? hits=(\d+)", run.stderr)
        hits = {"next": 0, "previous": 0}
        total = 0
        for direction, cumulative in turns:
            delta = int(cumulative) - total
            assert delta in (0, 1)
            hits[direction] += delta
            total += delta
        assert len(turns) == 30 and total == int(values["neighbor_hits"]), metrics
        print(metrics, "next_hits=%d previous_hits=%d" % (hits["next"], hits["previous"]), flush=True)
    assert run.returncode == 0 and "scene_cleanup used=0 live=0 errors=0" in log, (log[-1000:], run.stderr[-500:])
    points = re.findall(r"scene_return used=(\d+) live=\d+ errors=0", log)
    warm = list(map(int, points))
    assert len(warm) == 20 and max(warm) - min(warm) < 384 * 1024, warm
    assert log.count("library_return status=0") == 20 and log.count("library_hot hit=") == 19
    assert log.count("library_turn pointer=0 status=0") == 30
    last = 0
    frames = {}
    count = 0
    for line in log.splitlines():
        if line.startswith("reading_frame="):
            image = root / ("frame-%04d.pgm" % int(line.split("=")[1]))
        elif line.startswith(("library_position offset=", "library_confirmed offset=")):
            offset = int(line.split("=")[1])
            if line.startswith("library_position"):
                assert offset == last
            else:
                assert offset != last
            digest = hashlib.sha256(image.read_bytes()).digest()
            assert frames.setdefault(offset, digest) == digest, (offset, image)
            last = offset
            count += 1
    assert count == 50
    print(f"SDL={env['SDL_VIDEODRIVER']} cycles=20 hits=19 confirmed={count} pages={len(frames)} warm={min(warm)}..{max(warm)} cleanup=0")
