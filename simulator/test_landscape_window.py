"""横屏模式 Phase 1 & Phase 2 SDL 端到端窗口测试与原生 1216×684 截图采集。
Landscape Mode Phase 1 & Phase 2 SDL end-to-end window tests and native 1216x684 screenshot capture."""
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib


def pgm_to_png(pgm_path: pathlib.Path, png_path: pathlib.Path) -> tuple[int, int, bytes]:
    raw = pgm_path.read_bytes()
    header, pixels = raw.split(b"\n255\n", 1)
    lines = header.decode("ascii").splitlines()
    assert lines[0] == "P5", lines
    w, h = map(int, lines[1].split())
    assert len(pixels) == w * h, (w, h, len(pixels))

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    scanlines = bytearray()
    for y in range(h):
        scanlines.append(0)
        scanlines.extend(pixels[y * w : (y + 1) * w])
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(scanlines), 6))
        + chunk(b"IEND", b"")
    )
    png_path.parent.mkdir(parents=True, exist_ok=True)
    png_path.write_bytes(png)
    return w, h, pixels


def make_sample_txt(path: pathlib.Path) -> None:
    parts = []
    titles = [
        "第106章 山海游记与横屏双栏风雅",
        "第107章 墨水屏古籍版心与留白之美",
        "第108章 清风徐来水波不兴",
    ]
    for ch, title in enumerate(titles, start=1):
        parts.append(f"{title}\n\n")
        for p in range(1, 24):
            parts.append(
                f"天地玄黄，宇宙洪荒。日月盈昃，辰宿列张。寒来暑往，秋收冬藏。"
                f"第{ch}章第{p}段正文用于检验横屏单栏、横屏双栏通栏章头、竖排单栏以及竖排古籍左右摊开双栏（形态A）的真实排版与翻页效果。\n"
            )
        parts.append("\n")
    path.write_text("".join(parts), encoding="utf-8")


def make_sample_epub(path: pathlib.Path) -> None:
    body = "<h1>第一章 古籍双栏风物志</h1>" + (
        "<p>山高月小，水落石出。清风徐来，水波不兴。开卷有益，静以修身，淡泊明志。"
        "此段用于验证横屏双栏 EPUB 正文排版、通栏章头以及翻页与冷回翻闭环。</p>"
    ) * 45
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr("mimetype", "application/epub+zip", compress_type=zipfile.ZIP_STORED)
        z.writestr(
            "META-INF/container.xml",
            '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
            '<rootfiles><rootfile full-path="OPS/book.opf" media-type="application/oebps-package+xml"/>'
            "</rootfiles></container>",
        )
        z.writestr(
            "OPS/book.opf",
            '<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" '
            'version="2.0" unique-identifier="uid">'
            "<metadata><d:title>古籍双栏风物志</d:title><d:identifier id=\"uid\">land-epub-01</d:identifier></metadata>"
            '<manifest><item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/></manifest>'
            '<spine><itemref idref="c1"/></spine></package>',
        )
        z.writestr(
            "OPS/c1.xhtml",
            f'<html xmlns="http://www.w3.org/1999/xhtml"><body>{body}</body></html>',
        )


def run_sim(sim: str, extra_args: list[str], script_env: dict[str, str], frame_dir: pathlib.Path) -> tuple[subprocess.CompletedProcess, list[pathlib.Path]]:
    frame_dir.mkdir(parents=True, exist_ok=True)
    env = dict(
        os.environ,
        SDL_VIDEODRIVER="dummy",
        PN_SIM_CLOCK="12:34",
        PN_SIM_FRAME_DIR=str(frame_dir),
        **script_env,
    )
    res = subprocess.run([sim, *extra_args], capture_output=True, text=True, env=env, timeout=60)
    assert res.returncode == 0, (res.returncode, res.stdout, res.stderr)
    assert "used=0 live=0" in res.stdout, (res.stdout, res.stderr)
    frames = sorted(frame_dir.glob("frame-*.pgm"))
    assert frames, (res.stdout, res.stderr)
    return res, frames


def verify_landscape_pgm(pgm: pathlib.Path) -> bytes:
    raw = pgm.read_bytes()
    header, pixels = raw.split(b"\n255\n", 1)
    assert header.decode("ascii").splitlines() == ["P5", "1216 684"], header
    assert len(pixels) == 1216 * 684
    assert pixels.count(0) > 200 or pixels.count(255) < len(pixels), f"blank frame: {pgm}"
    return pixels


def main() -> None:
    sim = sys.argv[1]
    shot_dir_env = os.environ.get("PN_LANDSCAPE_SHOT_DIR", "").strip()
    shot_dir = pathlib.Path(shot_dir_env) if shot_dir_env else None

    def save_shot(pgm: pathlib.Path, name: str) -> bytes:
        px = verify_landscape_pgm(pgm)
        if shot_dir is not None:
            pgm_to_png(pgm, shot_dir / name)
        return px

    with tempfile.TemporaryDirectory() as td:
        root = pathlib.Path(td)
        books = root / "books"
        books.mkdir()
        txt_book = books / "01_shanhai.txt"
        epub_book = books / "02_guji.epub"
        make_sample_txt(txt_book)
        make_sample_epub(epub_book)
        # Add extra books so 5-column (10/page) and 6-column (12/page) landscape shelf grids look rich
        sample_names = [
            "03_三体全集", "04_红楼梦", "05_围城", "06_百年孤独", "07_活着",
            "08_长安的荔枝", "09_明朝那些事儿", "10_人类简史", "11_平凡的世界",
            "12_白鹿原", "13_瓦尔登湖", "14_小王子",
        ]
        for idx, stem in enumerate(sample_names, start=3):
            (books / f"{stem}.txt").write_text(f"第1章 {stem} 选读\n" + "开卷有益，静以修身。\n" * 40, encoding="utf-8")
        state = root / "state"
        state.mkdir()

        # 1. Open a book briefly so Home has active "正在阅读", then capture 2×2 Home + view dropdown + 5-col / 6-col / 2-col-list Bookshelf
        _, f_home_shelf = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(books), "--state-dir", str(state)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,next,home,library,tap:80:82,tap:80:82,tap:1158:84,tap:1028:296,tap:1158:84,tap:1028:228,window-close"},
            root / "f_home_shelf",
        )
        assert len(f_home_shelf) >= 12, len(f_home_shelf)
        save_shot(f_home_shelf[4], "01_landscape_home_2x2.png")
        px_5col = save_shot(f_home_shelf[5], "04a_shelf_5col.png")
        hidden = save_shot(f_home_shelf[6], "04_collapsed_folder.png")
        assert hidden != px_5col and verify_landscape_pgm(f_home_shelf[7]) == px_5col
        assert hidden[118 * 1216:] == px_5col[118 * 1216:]
        px_menu = save_shot(f_home_shelf[8], "04_shelf_view_menu.png")
        assert px_menu != px_5col, "opening the landscape view dropdown must visibly render the popup"
        px_6col = save_shot(f_home_shelf[9], "04b_shelf_6col.png")
        assert px_6col[118 * 1216:] != px_5col[118 * 1216:], "menu must switch landscape shelf column density"
        px_list = save_shot(f_home_shelf[11], "04d_shelf_2col_list.png")
        assert px_list != px_6col

        # 单书仍可续读，切换当前书后首行和按键焦点都指向上一本。
        # Resume a lone book, then verify the first row and key focus both open the previous book.
        history, _ = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(books), "--state-dir", str(root / "st_recent")],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,home,tap:250:260,home,library,tap:600:215,home,"
                                      "key-home,home,tap:800:410,home,key:3,key-home,home,window-close"},
            root / "f_recent",
        )
        opened = [line.removeprefix("library_open name=") for line in history.stdout.splitlines()
                  if line.startswith("library_open name=")]
        third = "03_三体全集.txt"
        assert opened == [txt_book.name, txt_book.name, third, third, txt_book.name, third], history.stdout

        # 1b. Settings 3-way orientation selector (竖屏 | 横屏·右手 | 横屏·左手) + Left-Hand 180° confirm modal
        _, f_set = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(books), "--state-dir", str(state)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,settings,tap:1076:476,tap:468:422,back,window-close"},
            root / "f_set",
        )
        assert len(f_set) >= 4, len(f_set)
        save_shot(f_set[2], "06a_settings_3way_orient.png")
        save_shot(f_set[3], "06b_orient_land_l_modal.png")

        # Confirm switching to Left-Hand 180° persists display_orient.{a,b} (PNDO) cleanly
        state_orient = root / "state_orient"
        state_orient.mkdir()
        run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(books), "--state-dir", str(state_orient)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,settings,tap:1076:476,tap:748:422,window-close"},
            root / "f_orient_confirm",
        )
        orient_files = list(state_orient.glob("display_orient.*"))
        assert orient_files, list(state_orient.iterdir())
        assert any(b"PNDO" in p.read_bytes() for p in orient_files)

        # Launch simulator directly in Left-Hand 180° mode (--orientation landscape-l) and verify Settings & Lockscreen
        _, f_land_l = run_sim(
            sim,
            ["--orientation", "landscape-l", "--library", str(books), "--state-dir", str(state)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,settings,back,lock,window-close"},
            root / "f_land_l",
        )
        assert len(f_land_l) >= 5, len(f_land_l)
        save_shot(f_land_l[2], "06c_landscape_left_180.png")
        save_shot(f_land_l[4], "05b_sdl_landscape_lock.png")

        # Dedicated single-book dirs so `library,enter` opens TXT / EPUB deterministically
        txt_dir = root / "txt_only"
        txt_dir.mkdir()
        make_sample_txt(txt_dir / "01_shanhai.txt")
        epub_dir = root / "epub_only"
        epub_dir.mkdir()
        make_sample_epub(epub_dir / "02_guji.epub")

        # 2. Horizontal Dual-Column TXT (default in landscape) + Full-Width Chapter Opener + Toolbar + Typeset Panel
        # Use `tools` to open toolbar, then tap 排版 button on toolbar (slot 3 of 8 -> x=532, y=580) to open Typeset Panel!
        _, f_hdual = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(txt_dir), "--state-dir", str(root / "st_hd1")],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,tools,tap:532:580,style-cancel,window-close"},
            root / "f_hdual",
        )
        # Frames: 0=home, 1=library, 2=opener(hdual), 3=toolbar, 4=typeset, 5=opener, 6=return_shelf
        assert len(f_hdual) >= 6, len(f_hdual)
        px_hdual = save_shot(f_hdual[2], "02a_concept2_horiz_dual_opener.png")
        save_shot(f_hdual[3], "02c_landscape_toolbar.png")
        px_typeset = save_shot(f_hdual[4], "02d_landscape_typeset.png")
        assert px_typeset != px_hdual

        # Also capture Horizontal Dual-Column page 2 (body spread after turning) + verify previous restores p1
        _, f_hdual_p2 = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(txt_dir), "--state-dir", str(root / "st_hd2")],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,next,previous,next,window-close"},
            root / "f_hdual_p2",
        )
        assert len(f_hdual_p2) >= 6, len(f_hdual_p2)
        px_hdual_p2 = save_shot(f_hdual_p2[-2], "02b_concept2_horiz_dual_body.png")
        assert px_hdual_p2 != px_hdual
        assert verify_landscape_pgm(f_hdual_p2[-3]) == verify_landscape_pgm(f_hdual_p2[2])
        assert px_hdual_p2[608::1216][68:616] == bytes([119]) * 548

        # 全局隐藏、本书恢复。两次重开只允许中线像素变化。/ Hide globally and restore in-book across restarts.
        divider_state = root / "divider_state"
        divider_state.mkdir()
        divider_args = ["--orientation", "landscape-l", "--library", str(txt_dir), "--state-dir", str(divider_state)]
        _, hidden = run_sim(
            sim, divider_args,
            {"PN_SIM_LIBRARY_SCRIPT": "library,settings,tap:300:170,tap:130:250,tap:680:552,tap:130:400,window-close"},
            root / "divider_off",
        )
        assert verify_landscape_pgm(hidden[-1])[608::1216][200:480] == bytes([255]) * 280
        _, restored = run_sim(
            sim, divider_args,
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,styles,tap:130:250,tap:680:552,style-apply,window-close"},
            root / "divider_restore",
        )
        off = save_shot(restored[2], "02f_divider_off.png")
        on = verify_landscape_pgm(restored[-2])
        delta = [i for i, (a, b) in enumerate(zip(off, on)) if a != b]
        assert len(delta) > 350 and all(i % 1216 == 608 and on[i] == 119 for i in delta)
        _, reopened = run_sim(sim, divider_args, {"PN_SIM_LIBRARY_SCRIPT": "library,enter,window-close"}, root / "divider_reopen")
        assert verify_landscape_pgm(reopened[2]) == on

        # 3. Switch to Horizontal Single-Column (tap 单栏 x=930,y=206 -> style-apply)
        st_hs = root / "st_hs"
        _, f_hsingle = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(txt_dir), "--state-dir", str(st_hs)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,styles,tap:930:206,style-apply,window-close"},
            root / "f_hsingle",
        )
        px_hsingle = save_shot(f_hsingle[-2], "05_horiz_single.png")
        assert px_hsingle != px_hdual

        # 4. Switch to Vertical Single-Column (tap 竖排 x=624,y=206 + 单栏 x=930,y=206 -> style-apply)
        st_vs = root / "st_vs"
        _, f_vsingle = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(txt_dir), "--state-dir", str(st_vs)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,styles,tap:624:206,tap:930:206,style-apply,window-close"},
            root / "f_vsingle",
        )
        px_vsingle = save_shot(f_vsingle[-2], "07_vert_single.png")
        assert px_vsingle != px_hsingle

        # 5. 竖排双栏沿用同一中线。/ Vertical dual-column reading shares the same divider.
        # (tap 竖排 x=624,y=206 + 双栏 x=1100,y=206 -> style-apply -> next)
        st_vd = root / "st_vd"
        _, f_vdual = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(txt_dir), "--state-dir", str(st_vd)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,styles,tap:624:206,tap:1100:206,tap:130:250,style-apply,next,window-close"},
            root / "f_vdual",
        )
        assert len(f_vdual) >= 8, len(f_vdual)
        save_shot(f_vdual[-5], "02e_landscape_typeset_style_gutter.png")
        px_vdual_opener = save_shot(f_vdual[-3], "03a_vert_dual_form_a_opener.png")
        px_vdual_body = save_shot(f_vdual[-2], "03b_vert_dual_form_a_body.png")
        assert px_vdual_opener != px_vsingle
        assert px_vdual_body != px_vdual_opener
        assert px_vdual_body[608::1216][68:616] == bytes([119]) * 548

        # 5b. Adjust dual-column gutter (+8 px x 4 -> 80 px) via Style tab stepper (tap:1130:552) and verify visibly wider blank gap
        st_vd_wide = root / "st_vd_wide"
        _, f_vdual_wide = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(txt_dir), "--state-dir", str(st_vd_wide)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,styles,tap:624:206,tap:1100:206,tap:130:250,tap:1130:552,tap:1130:552,tap:1130:552,tap:1130:552,style-apply,window-close"},
            root / "f_vdual_wide",
        )
        px_vdual_wide = save_shot(f_vdual_wide[-2], "03c_vert_dual_wide_gutter.png")
        assert px_vdual_wide != px_vdual_opener

        # 6. EPUB Horizontal Dual-Column reading + page turn + back-turn
        # EPUB shows an opening splash frame before page 1:
        # 0=home, 1=library, 2=opening splash, 3=EPUB page 1, 4=EPUB page 2, 5=EPUB back to page 1, 6=return shelf
        st_epub = root / "st_epub"
        _, f_epub = run_sim(
            sim,
            ["--orientation", "landscape-r", "--library", str(epub_dir), "--state-dir", str(st_epub)],
            {"PN_SIM_LIBRARY_SCRIPT": "library,enter,next,previous,window-close"},
            root / "f_epub",
        )
        assert len(f_epub) >= 7, len(f_epub)
        px_epub_p1 = save_shot(f_epub[3], "09_epub_horiz_dual.png")
        px_epub_p2 = save_shot(f_epub[4], "09b_epub_horiz_dual_p2.png")
        assert px_epub_p2 != px_epub_p1
        assert px_epub_p2[608::1216][68:616] == bytes([119]) * 548
        assert verify_landscape_pgm(f_epub[5]) == px_epub_p1

    print("landscape_window: Phase 2 1216x684 2x2-home/5-6col-shelf/3-way-orient/left-180/Concept2-dual/FormA/EPUB ALL PASSED")


if __name__ == "__main__":
    main()
