"""正文零边距的跨进程读写与重排。/ Cross-process zero body margins and reflow."""
import os
from pathlib import Path
import struct
import sys
import tempfile
import zlib

from test_landscape_window import make_sample_epub, make_sample_txt, pgm_to_png, run_sim, verify_landscape_pgm


def check(sim, root, kind):
    books, state = root / "books", root / "state"
    books.mkdir(parents=True)
    state.mkdir()
    (make_sample_txt if kind == "txt" else make_sample_epub)(books / f"sample.{kind}")
    # 22 px 底栏，距边 0，含进度条，总占高 52。/ Bottom-only 22 px bar with progress reserves 52 rows.
    payload = b"PNSB" + bytes([3, 0, 1, 1, 22, 0, 0, 3, 0, 0, 8, 1, 3, 0, 0, 8, 1])
    record = b"PNJR" + struct.pack("<HHQ", 1, len(payload), 1) + payload
    (state / "status_bar.a").write_bytes(record + struct.pack("<I", zlib.crc32(record)))

    def run(label, script):
        args = ["--orientation", "landscape-r", "--library", str(books), "--state-dir", str(state)]
        result, frames = run_sim(sim, args, {"PN_SIM_LIBRARY_SCRIPT": f"library,enter,{script},window-close"}, root / label)
        assert "style_ui command=2 status=0" in result.stdout or label == "reopen", result.stdout
        return frames

    # 用面板设定上20下40左右20，再独立开书。/ Set 20/40/20/20 through steppers and reopen.
    run("setup", "styles,tap:624:206,tap:1100:206,tap:820:420,tap:260:490,tap:495:260,"
        "tap:710:260,tap:710:260,tap:170:490,tap:364:400,tap:580:400,tap:70:490,"
        "tap:364:400,tap:580:400,style-apply")
    frames = run("adjust", "styles,tap:820:420,tap:580:260,tap:170:490,tap:580:260,tap:260:490,"
                 "tap:580:260,tap:580:260,tap:580:260,tap:364:260,tap:364:400,tap:580:400,"
                 "tap:510:630,back,style-apply,next,previous")
    reopened = run("reopen", "styles,tap:820:420")
    # 从末帧反推，兼容 EPUB 的开书等待帧。/ Count from the end to allow the extra EPUB loading frame.
    px = verify_landscape_pgm
    assert px(frames[-19]) != px(frames[-18])  # 40 -> 38
    assert px(frames[-17]) != px(frames[-16])  # 38 -> 28
    assert px(frames[-15]) != px(frames[-14]) != px(frames[-13]) == px(frames[-12])  # 28 -> 8 -> 0 -> 0
    # 这两个样本都能排到最后一行像素，进度线与栏文保持分离。/ Both fixtures reach the last body row while leaving the footer guard clear.
    applied = px(frames[-4])
    for left in (0, 632):
        assert min(applied[631 * 1216 + left:631 * 1216 + left + 584]) < 255
    assert min(applied[632 * 1216:643 * 1216]) == 255
    assert min(applied[643 * 1216:]) < 255
    body = applied[:632 * 1216]
    assert body != px(frames[-21])[:632 * 1216]
    assert body == px(frames[-7])[:632 * 1216] == px(frames[-2])[:632 * 1216] == px(reopened[-4])[:632 * 1216]
    assert body != px(frames[-3])[:632 * 1216]
    records = [p.read_bytes() for p in state.glob("*.style.[ab]")]
    saved = max(records, key=lambda r: struct.unpack_from("<Q", r, 8)[0])
    assert struct.unpack_from("<I", saved, 8)[0] == 0xD04E5453
    saved = saved[16:-4]
    assert saved[:4] == b"PNTS" and saved[5] & 0x1A == 2
    assert saved[48:50] == bytes(2) and saved[64:67] == bytes(3)
    out = os.environ.get("PN_LANDSCAPE_SHOT_DIR")
    if out:
        for name, frame in (("initial", frames[-19]), ("minus", frames[-18]), ("zero", reopened[-2]),
                            ("before", frames[-21]), ("preview", frames[-7]), ("applied", frames[-4]),
                            ("next", frames[-3]), ("reopened", reopened[-4])):
            pgm_to_png(frame, Path(out) / f"{kind}-{name}.png")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        for kind in ("txt", "epub"):
            check(sys.argv[1], Path(tmp) / kind, kind)
