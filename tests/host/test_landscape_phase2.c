/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：横屏模式 Phase 2 综合单元测试（2×2 专属主页命中与分页、左手 180° 帧翻转/触控/三键/缓存键/设置开关、16 槽 PNLP 方向标记与跨向钳位、横屏 5/6 列与双层木书脊书架、明信片书签锁屏、横屏水波纹与统计页）。
 * English: Landscape Phase 2 comprehensive unit tests (2x2 Home hit & paging, Left-hand 180° frame/touch/keys/resume/settings, 16-slot PNLP orientation tags & cross-orientation clamping, landscape 5/6-col & 2-tier wood-spine shelf, postcard bookmark lockscreen, landscape ripple & stats view).
 */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "device_frame.h"
#include "pn_alloc.h"
#include "pn_bookmark_lock.h"
#include "pn_builtin_art.h"
#include "pn_font.h"
#include "pn_feedback.h"
#include "pn_focus.h"
#include "pn_frame.h"
#include "pn_key.h"
#include "pn_landscape_prefs.h"
#include "pn_layout_picker.h"
#include "pn_layout_profiles.h"
#include "pn_orientation.h"
#include "pn_paper.h"
#include "pn_reader_chrome.h"
#include "pn_reader_input.h"
#include "pn_resume.h"
#include "pn_ripple.h"
#include "pn_settings_ui.h"
#include "pn_shelf_prefs.h"
#include "pn_shelf_view.h"
#include "pn_stats_view.h"
#include "pn_style.h"
#include "pn_transfer_hub.h"
#include "pn_typeset_panel.h"
#include "../../components/pn_reader/pn_vertical.h"
#include "pn_viewport.h"
#include "pn_wallpaper.h"
#include "pn_chapter_art.h"
#include "pn_book_actions.h"
#include "pn_dict_ui.h"
#include "pn_excerpts_ui.h"
#include "pn_file_manager.h"
#include "pn_highlights.h"
#include "pn_online_ui.h"
#include "pn_reading_rails.h"
#include "pn_status_bar_ui.h"
#include "pn_style_fonts.h"
#include "pn_transfer_view.h"
#include "pn_widgets.h"

static void dump_pgm_if_requested(const char *name, const pn_frame_t *frame) {
    const char *dir = getenv("PN_PHASE2_PGM_DIR");
    if (!dir || !*dir || !frame || !frame->pixels) return;
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P5\n%d %d\n255\n", frame->width, frame->height);
    for (int y = 0; y < frame->height; y++) {
        for (int x = 0; x < frame->width; x++) {
            uint8_t px = (uint8_t)(pn_frame_get(frame, x, y) * 17u);
            fputc(px, f);
        }
    }
    fclose(f);
}

static size_t count_non_white(const pn_frame_t *f) {
    size_t n = 0;
    for (int y = 0; y < f->height; y++) {
        for (int x = 0; x < f->width; x++) {
            if (pn_frame_get(f, x, y) < 15u) n++;
        }
    }
    return n;
}

static pn_status_t noop_present(void *ctx, const pn_frame_t *frame, pn_refresh_t profile) {
    (void)ctx; (void)frame; (void)profile;
    return PN_OK;
}

static void make_catalog_page(pn_catalog_page_t *page, size_t count, size_t index, size_t total) {
    memset(page, 0, sizeof *page);
    page->count = count;
    page->index = index;
    page->total = total;
    page->per_page = count > 8 ? PN_CATALOG_PAGE_MAX : PN_SPINES_PER_ROW;
    page->more = (index + count) < total;
    static const char *const titles[] = {
        "都市逍遥邪医.epub", "军神出狱.txt", "我靠打爆学霸.epub", "被废修为后.txt",
        "超能我有一剑.epub", "山海游记.txt", "古籍风物志.epub", "长安十二时辰.epub",
        "世说新语.txt", "红楼梦.epub", "三国演义.txt", "水浒传.txt",
        "西游记.txt", "聊斋志异.epub", "陶庵梦忆.txt", "浮生六记.epub",
        "围城.epub", "平凡的世界.txt", "明朝那些事儿.epub", "三体.epub",
        "史记选读.txt", "唐诗三百首.epub", "宋词三百首.txt", "古文观止.epub"
    };
    for (size_t i = 0; i < count && i < PN_CATALOG_PAGE_MAX; i++) {
        const char *nm = titles[(index + i) % (sizeof titles / sizeof *titles)];
        snprintf(page->items[i].name, sizeof page->items[i].name, "%s", nm);
        snprintf(page->items[i].path, sizeof page->items[i].path, "/books/%02zu_%s", index + i + 1u, nm);
        page->items[i].format = strstr(nm, ".epub") ? PN_BOOK_EPUB : PN_BOOK_TXT;
        page->items[i].size = 128000u + (uint64_t)i * 4096u;
        page->items[i].has_progress = true;
        page->items[i].progress = (uint16_t)(620u + i * 350u);
    }
}

/// 在读书独立于所有横屏分页，书库和竖屏仍取完整历史。/ Only landscape Home pages exclude the current book.
static void test_home_recent_pages(void) {
    pn_recent_snapshot_t *recent = calloc(1, sizeof *recent);
    pn_catalog_page_t *page = calloc(1, sizeof *page);
    assert(recent && page);
    for (size_t i = 0; i < PN_RECENT_MAX; ++i) {
        snprintf(recent->items[i].path, sizeof recent->items[i].path, "/books/%zu.txt", i);
        recent->items[i].format = PN_BOOK_TXT;
    }
    pn_shelf_options_t opt = {.home = true};
    const pn_orientation_t directions[] = {PN_ORIENT_LANDSCAPE_R, PN_ORIENT_LANDSCAPE_L};
    for (size_t d = 0; d < 2; ++d) {
        pn_ui_set_orientation(directions[d]);
        for (unsigned style = 0; style < PN_HOME_RECENT_COUNT; ++style) {
            opt.home_recent_style = style;
            size_t per = pn_shelf_capacity(&opt);
            for (size_t n = 0; n <= PN_RECENT_MAX; ++n) {
                recent->count = n;
                size_t total = n ? n - 1 : 0, start = 0;
                do {
                    assert(pn_shelf_recent_page(recent, true, start, per, page) == PN_OK);
                    assert(page->index == start && page->total == total && page->per_page == per);
                    assert(page->count == (total - start < per ? total - start : per));
                    assert(page->more == (start + per < total));
                    assert(pn_shelf_hit_ex(page, 250, 260, &opt) == (n ? PN_SHELF_CONTINUE : PN_SHELF_HOME));
                    if (n) assert(!strcmp(pn_shelf_current(page)->path, recent->items[0].path));
                    if (!total) assert(pn_shelf_hit_ex(page, 900, 520, &opt) == (n ? -1 : PN_SHELF_TRANSFER));
                    for (size_t i = 0; i < page->count; ++i)
                        assert(!strcmp(page->items[i].path, recent->items[start + i + 1].path));
                    start += per;
                } while (page->more);
                assert(pn_shelf_recent_page(recent, true, start, per, page) == PN_EMPTY);
            }
        }
        assert(pn_shelf_recent_page(recent, false, 0, 6, page) == PN_OK);
        assert(!pn_shelf_current(page) && page->total == PN_RECENT_MAX && !strcmp(page->items[0].path, "/books/0.txt"));
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_shelf_recent_page(recent, true, 0, 4, page) == PN_OK);
    assert(!pn_shelf_current(page) && page->total == PN_RECENT_MAX && !strcmp(page->items[0].path, "/books/0.txt"));
    free(page);
    free(recent);
}

static void test_landscape_home_2x2(pn_pool_t *pool, pn_font_t *font) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    pn_w_set_clock("13:55");
    pn_w_set_battery(100);

    pn_catalog_page_t *page = calloc(1, sizeof *page);
    pn_shelf_covers_t *covers = calloc(1, sizeof *covers);
    assert(page && covers);
    make_catalog_page(page, 1, 0, 1);
    covers->last = page->items[0];
    make_catalog_page(page, 8, 1, 17);
    page->index = 0;
    page->total = 16;
    page->has_current = true;
    page->items[page->count] = covers->last;
    pn_shelf_prepare_home_spines(page);
    covers->has_last = true;
    snprintf(covers->display[PN_COVER_SLOT_LAST].title, sizeof covers->display[PN_COVER_SLOT_LAST].title, "都市逍遥邪医");
    snprintf(covers->display[PN_COVER_SLOT_LAST].author, sizeof covers->display[PN_COVER_SLOT_LAST].author, "四叔");

    pn_shelf_options_t opt = {
        .home = true,
        .home_header = "静以修身，俭以养德",
        .home_date = "12月11日 · 周五",
        .home_banner_depth = PN_HOME_BANNER_DEPTH_STANDARD,
        .home_banner_hide_text = false,
        .home_recent_style = PN_HOME_RECENT_SPINES,
        .home_rhythm = PN_HOME_RHYTHM_MONTH,
        .battery_percent = 100,
        .ble_enabled = true,
        .ble_connected = false,
    };
    opt.reading.known = true;
    opt.reading.dated = true;
    opt.reading.weekday = 4;
    opt.reading.total_ms = (20ull * 60ull + 56ull) * 60000ull;
    opt.reading_month.month = 12;
    opt.reading_month.days = 31;
    opt.reading_month.today = 11;
    opt.reading_month.first_weekday = 1; // Tue
    opt.reading_month.day_ms[3] = 2400000u;
    opt.reading_month.day_ms[4] = 4200000u;
    opt.reading_month.day_ms[6] = 1800000u;
    opt.reading_month.day_ms[7] = 3900000u;
    opt.reading_month.day_ms[8] = 4500000u;
    opt.reading_month.day_ms[9] = 3700000u;
    opt.reading_month.day_ms[10] = 5200000u;

    assert(pn_shelf_capacity(&opt) == PN_SPINES_PER_ROW);

    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(px != NULL);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));

    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, covers, &opt) == PN_OK);
    assert(count_non_white(&frame) > 15000u);
    dump_pgm_if_requested("01_home_2x2_concept1.pgm", &frame);

    // Banner hide-text toggle and 4 shade depths render cleanly without error and visibly differ
    opt.home_banner_hide_text = true;
    opt.home_banner_depth = PN_HOME_BANNER_DEPTH_DARK;
    uint8_t *px2 = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(px2 != NULL);
    pn_frame_t frame2;
    assert(pn_frame_bind(&frame2, px2, 608u * 684u, 1216, 684));
    assert(pn_shelf_render_ex(page, font, &frame2, -1, false, true, covers, &opt) == PN_OK);
    assert(memcmp(px, px2, 608u * 684u) != 0);
    pn_free(px2);

    // 空书库也能用按键进入，两种输入都遵循保存的排序。/ Empty libraries support keys and both inputs use the saved order.
    size_t saved_count=page->count;page->count=0;
    assert(pn_home_focus_move(page,-1,false,true)==PN_HOME_QUICK_BASE);
    assert(pn_home_focus_move(page,-1,true,true)==PN_HOME_QUICK_BASE+3);
    opt.shortcuts=0x0213;
    assert(pn_shelf_hit_ex(page,110,520,&opt)==PN_SHELF_QUICK_FILES);
    assert(pn_shelf_hit_ex(page,515,520,&opt)==PN_SHELF_QUICK_TYPESET);
    opt.shortcuts=0;page->count=saved_count;
    // Verify 2x2 Home hit targets
    opt.home_banner_hide_text = false;
    assert(pn_shelf_hit_ex(page, 250, 260, &opt) == PN_SHELF_CONTINUE);       // Top-left Currently Reading
    assert(pn_shelf_hit_ex(page, 110, 520, &opt) == PN_SHELF_QUICK_TYPESET);     // 全局排版 / Global typesetting
    assert(pn_shelf_hit_ex(page, 245, 520, &opt) == PN_SHELF_QUICK_BLE);      // Quick Settings: Bluetooth (replaces Brightness)
    assert(pn_shelf_hit_ex(page, 380, 520, &opt) == PN_SHELF_QUICK_THEME);    // Quick Settings: Theme
    assert(pn_shelf_hit_ex(page, 515, 520, &opt) == PN_SHELF_QUICK_FILES);      // 文件管理 / File manager
    assert(pn_shelf_hit_ex(page, 900, 220, &opt) == PN_SHELF_READING_STATS);  // Top-right Reading Rhythm
    // Bottom-right single-tier spine shelf hits: face-out cover & spines + next page arrow
    int first_hit = pn_shelf_hit_ex(page, 700, 460, &opt);
    assert(first_hit == 0);
    assert(pn_shelf_hit_ex(page, 980, 564, &opt) == PN_SHELF_NEXT);
    assert(pn_shelf_hit_ex(page, 824, 564, &opt) == -1); // page 1 has no previous
    page->index = 8;
    page->more = false;
    assert(pn_shelf_hit_ex(page, 824, 564, &opt) == PN_SHELF_PREVIOUS);
    assert(pn_shelf_hit_ex(page, 980, 564, &opt) == -1);
    // Bottom 4-item navigation bar
    assert(pn_shelf_hit_ex(page, 152, 640, &opt) == PN_SHELF_READING_HOME);
    assert(pn_shelf_hit_ex(page, 456, 640, &opt) == PN_SHELF_HOME);
    assert(pn_shelf_hit_ex(page, 760, 640, &opt) == PN_SHELF_TRANSFER);
    assert(pn_shelf_hit_ex(page, 1064, 640, &opt) == PN_SHELF_MENU);

    // Reading stats view in landscape
    pn_stats_view_t sv = {.summary = opt.reading, .date_label = "2026年12月11日", .current_title = "都市逍遥邪医"};
    assert(pn_stats_view_render(&sv, font, &frame) == PN_OK);
    assert(pn_stats_view_hit(60, 46) == PN_STATS_BACK);
    assert(pn_stats_view_hit(60, 80) == -1);

    pn_free(px);
    free(covers);
    free(page);
    printf("  [OK] 2x2 Landscape Home render, banner modes, quick settings (Font/BLE/Theme/TOC), spines & paging\n");
}

static void test_left_hand_180_full_pipeline(pn_pool_t *pool, const char *tmp) {
    // 1. Touch & 3-key symmetric mapping for Left-Hand 180 deg
    int lx = 0, ly = 0;
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_L, 0, 0, &lx, &ly);
    assert(lx == 1215 && ly == 0);
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_L, 683, 1215, &lx, &ly);
    assert(lx == 0 && ly == 683);
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_L, 200, 300, &lx, &ly);
    assert(lx == 915 && ly == 200);

    // Left-side 3 keys: KEY_1 (top)=Prev(0), KEY_2 (mid)=Custom(1), KEY_3 (bottom)=Next(2)
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_L, PN_KEY_1) == PN_KEY_1);
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_L, PN_KEY_2) == PN_KEY_2);
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_L, PN_KEY_3) == PN_KEY_3);

    // 2. device_frame 180 deg row-reverse + byte-reverse + nibble-swap roundtrip + extract/patch/dirty
    uint8_t *src_px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    uint8_t *board = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    uint8_t *restored = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(src_px && board && restored);
    pn_frame_t src, dst;
    assert(pn_frame_bind(&src, src_px, 608u * 684u, 1216, 684));
    assert(pn_frame_bind(&dst, restored, 608u * 684u, 1216, 684));
    for (int y = 0; y < 684; y++) {
        for (int x = 0; x < 1216; x++) {
            pn_frame_pixel(&src, x, y, (uint8_t)((x * 7 + y * 13) & 15));
        }
    }
    assert(pn_device_frame_copy_orient(PN_ORIENT_LANDSCAPE_L, &src, board, 608u * 684u) == PN_OK);
    // Check physical pixel (1215-x, 683-y) equals logical pixel (x, y)
    for (int y = 0; y < 684; y += 37) {
        for (int x = 0; x < 1216; x += 53) {
            int px_i = 1215 - x, py_i = 683 - y;
            uint8_t phys = (uint8_t)((board[(size_t)py_i * 608u + (size_t)px_i / 2u] >> (((unsigned)px_i & 1u) * 4u)) & 15u);
            assert(phys == pn_frame_get(&src, x, y));
        }
    }
    assert(pn_device_frame_restore_orient(PN_ORIENT_LANDSCAPE_L, board, 608u * 684u, &dst) == PN_OK);
    assert(memcmp(src_px, restored, 608u * 684u) == 0);

    // Dirty box under LANDSCAPE_L
    uint8_t *board2 = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(board2 != NULL);
    memcpy(board2, board, 608u * 684u);
    pn_frame_pixel(&src, 100, 50, (uint8_t)(pn_frame_get(&src, 100, 50) ^ 0xFu));
    assert(pn_device_frame_copy_orient(PN_ORIENT_LANDSCAPE_L, &src, board2, 608u * 684u) == PN_OK);
    pn_device_box_t box = {0};
    assert(pn_device_frame_dirty_mask_orient(PN_ORIENT_LANDSCAPE_L, board2, board, 608u * 684u, 0, &box, NULL, 0) == PN_OK);
    assert(box.x <= 100 && box.x + box.width > 100 && box.y <= 50 && box.y + box.height > 50);
    pn_free(board2);
    pn_free(restored);
    pn_free(board);
    pn_free(src_px);

    // 3. Settings UI 3-way orientation selector (Portrait | Landscape-R | Landscape-L) + PNDO persistence
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    pn_media_t state;
    pn_media_init(&state);
    assert(pn_media_attach(&state, 1) == PN_OK);
    char sdir[256];
    snprintf(sdir, sizeof sdir, "%s/orient_l", tmp);
    assert(mkdir(sdir, 0755) == 0);

    pn_settings_ui_t sui = {0};
    assert(pn_settings_ui_open(&sui, pool, &state, sdir, noop_present, NULL) == PN_OK);
    // Tap bottom-right quick card 3rd segment (Landscape-L): x in right third of [640..1164] -> x=1100, y=476
    assert(pn_settings_ui_hit(&sui, 1100, 476) == PN_SETUI_ORIENT_LAND_L);
    assert(pn_settings_ui_event(&sui, PN_SETUI_ORIENT_LAND_L, noop_present, NULL) == PN_OK);
    // Confirm modal
    assert(pn_settings_ui_event(&sui, PN_SETUI_ORIENT_CONFIRM, noop_present, NULL) == PN_OK);
    assert(sui.request == PN_SETUI_ORIENT_CONFIRM);
    assert(sui.pending_orientation == PN_ORIENT_LANDSCAPE_L);
    pn_settings_ui_close(&sui);

    pn_orientation_t loaded_o = PN_ORIENT_PORTRAIT;
    assert(pn_display_orient_load_dir(&state, sdir, &loaded_o) == PN_OK);
    assert(loaded_o == PN_ORIENT_LANDSCAPE_L);

    // 4. pn_resume cache key isolation between LANDSCAPE_R (0 deg) and LANDSCAPE_L (180 deg)
    char tfdir[256], rdir[256];
    snprintf(tfdir, sizeof tfdir, "%s/tf_res", tmp);
    snprintf(rdir, sizeof rdir, "%s/st_res", tmp);
    assert(mkdir(tfdir, 0755) == 0 && mkdir(rdir, 0755) == 0);
    pn_media_t tf;
    pn_media_init(&tf);
    assert(pn_media_attach(&tf, 1) == PN_OK);
    pn_media_lease_t tl = {0}, sl = {0};
    assert(pn_media_acquire(&tf, PN_MEDIA_READ, &tl) == PN_OK);
    assert(pn_media_acquire(&state, PN_MEDIA_WRITE, &sl) == PN_OK);
    pn_book_id_t book = {.sha256 = {1, 2, 3, 4}}, layout = {.sha256 = {5, 6, 7, 8}};
    pn_style_t st = pn_style_default(32);
    uint8_t *rf_px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(rf_px != NULL);
    memset(rf_px, 0xA5, 608u * 684u);
    pn_frame_t rf;
    assert(pn_frame_bind(&rf, rf_px, 608u * 684u, 1216, 684));
    pn_resume_page_t page_meta = {.format = 1, .pixels = 36, .text = {.begin = 0, .end = 512, .paragraph = true, .next_paragraph = true}};

    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    pn_resume_t res = {0};
    assert(pn_resume_bind(&res, pool, &tf, &tl, &state, &sl, tfdir, rdir, &book, &layout, &st) == PN_OK);
    assert(pn_resume_begin(&res, 0, &page_meta, &rf, NULL) == PN_OK);
    pn_status_t ws;
    do { ws = pn_resume_step(&res); } while (ws == PN_BUSY);
    assert(ws == PN_OK);
    pn_resume_close(&res);

    // Loading same slot under LANDSCAPE_L must MISS (PN_EMPTY) because key encodes orientation!
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_L);
    pn_resume_t res_l = {0};
    pn_resume_page_t out_meta = {0};
    assert(pn_resume_bind(&res_l, pool, &tf, &tl, &state, &sl, tfdir, rdir, &book, &layout, &st) == PN_OK);
    assert(pn_resume_load(&res_l, 0, &page_meta, &rf, &out_meta, NULL, NULL) == PN_EMPTY);
    pn_resume_close(&res_l);

    // Under LANDSCAPE_R it HITS cleanly!
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    assert(pn_resume_bind(&res, pool, &tf, &tl, &state, &sl, tfdir, rdir, &book, &layout, &st) == PN_OK);
    assert(pn_resume_load(&res, 0, &page_meta, &rf, &out_meta, NULL, NULL) == PN_OK);
    pn_resume_close(&res);

    // Changing gutter_px under LANDSCAPE_R must MISS (PN_EMPTY) because key encodes gutter_px!
    pn_landscape_prefs_t lp_g = pn_landscape_prefs_active();
    lp_g.gutter_px = 80u;
    pn_landscape_prefs_set_active(&lp_g);
    assert(pn_resume_bind(&res, pool, &tf, &tl, &state, &sl, tfdir, rdir, &book, &layout, &st) == PN_OK);
    assert(pn_resume_load(&res, 0, &page_meta, &rf, &out_meta, NULL, NULL) == PN_EMPTY);
    pn_resume_close(&res);
    lp_g.gutter_px = PN_LAND_GUTTER_DEFAULT;
    pn_landscape_prefs_set_active(&lp_g);

    pn_free(rf_px);
    assert(pn_media_release(&state, &sl) == PN_OK);
    assert(pn_media_release(&tf, &tl) == PN_OK);
    printf("  [OK] Left-hand 180 deg touch/keys, device_frame roundtrip, 3-way Settings PNDO & pn_resume key isolation\n");
}

static void test_pnlp_16_slot_orientation_and_clamp(pn_pool_t *pool, pn_font_t *font, const char *tmp) {
    pn_media_t state;
    pn_media_init(&state);
    assert(pn_media_attach(&state, 1) == PN_OK);
    char pdir[256];
    snprintf(pdir, sizeof pdir, "%s/pnlp", tmp);
    assert(mkdir(pdir, 0755) == 0);

    pn_layout_profile_t prof = {
        .style = pn_style_default(32),
        .bars = pn_status_bar_prefs_default(),
        .orient_tag = PN_LAYOUT_TAG_PORTRAIT,
    };
    prof.style.pixels = 42;
    prof.style.margin_top = 300;
    prof.style.margin_bottom = 280;
    prof.bars.margin_px = 240;
    prof.bars.bottom_margin_px = 220;

    // Save portrait profile (v1 backward compatible) in slot 0
    assert(pn_layout_save(&state, pdir, pool, 0, "竖屏古韵", &prof) == PN_OK);

    // Save landscape dual-column profile (v2) in slot 1
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    pn_landscape_prefs_t lp = pn_landscape_prefs_default();
    lp.columns = PN_LAND_COL_DUAL;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_layout_current_tag() == PN_LAYOUT_TAG_LAND_DUAL);
    prof.orient_tag = PN_LAYOUT_TAG_LAND_DUAL;
    prof.style.margin_top = 48;
    prof.style.margin_bottom = 48;
    assert(pn_layout_save(&state, pdir, pool, 1, "横屏双栏", &prof) == PN_OK);

    char name[PN_LAYOUT_NAME] = {0};
    uint8_t tag = 99;
    assert(pn_layout_slot_info(&state, pdir, 0, name, &tag) == PN_OK);
    assert(strcmp(name, "竖屏古韵") == 0 && tag == PN_LAYOUT_TAG_PORTRAIT);
    assert(pn_layout_slot_info(&state, pdir, 1, name, &tag) == PN_OK);
    assert(strcmp(name, "横屏双栏") == 0 && tag == PN_LAYOUT_TAG_LAND_DUAL);

    // Cross-orientation load: load portrait profile (300/280 vertical margins) and clamp for landscape
    pn_layout_profile_t loaded = {0};
    assert(pn_layout_load(&state, pdir, pool, 0, &loaded) == PN_OK);
    assert(loaded.style.pixels == 42);
    assert(loaded.style.margin_top == 300 && loaded.bars.margin_px == 240);
    pn_layout_clamp_for_orientation(&loaded, PN_ORIENT_LANDSCAPE_R);
    assert(loaded.style.pixels == 42); // typography preserved
    assert(loaded.style.margin_top == PN_LAND_MARGIN_MAX);
    assert(loaded.style.margin_bottom == PN_LAND_MARGIN_MAX);
    assert(loaded.bars.margin_px == PN_LAND_MARGIN_MAX);
    assert(loaded.bars.bottom_margin_px == PN_LAND_MARGIN_MAX);

    // Layout picker draws & hits cleanly in landscape 4x4 grid
    pn_layout_picker_t picker = {0};
    bool installed = false;
    assert(pn_layout_picker_event(&picker, PN_LPICK_OPEN, pool, &state, pdir, NULL, NULL, NULL, NULL, &installed) == PN_OK);
    assert(picker.tags[0] == PN_LAYOUT_TAG_PORTRAIT && picker.tags[1] == PN_LAYOUT_TAG_LAND_DUAL);
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));
    pn_frame_clear(&frame, 15);
    assert(pn_layout_picker_draw(&picker, font, &frame, false) == PN_OK);
    dump_pgm_if_requested("07_layout_picker_4x4.pgm", &frame);
    assert(pn_layout_picker_hit(&picker, 400, 200) == PN_LPICK_SLOT + 1);
    pn_free(px);
    printf("  [OK] 16-slot PNLP orientation tags, v1/v2 compatibility, cross-orientation clamping & 4x4 landscape picker\n");
}

static void test_landscape_bookshelf_modes(pn_pool_t *pool, pn_font_t *font) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    pn_catalog_page_t *page = calloc(1, sizeof *page);
    assert(page != NULL);
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));

    // 1. 5-col x 2-row (10/page)
    pn_landscape_prefs_t lp = pn_landscape_prefs_default();
    lp.shelf_columns = 5;
    pn_landscape_prefs_set_active(&lp);
    pn_shelf_options_t opt = {.home = false, .style = PN_SHELF_DEFAULT, .folder_label = "全部", .layout_toggle = true, .favorites_tab = true, .entertainment_tab = true, .search = true};
    assert(pn_shelf_capacity(&opt) == 10u);
    make_catalog_page(page, 10, 0, 24);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &opt) == PN_OK);
    assert(pn_shelf_hit_ex(page, 900, 82, &opt) == PN_SHELF_FOLDER);
    assert(pn_shelf_hit_ex(page, 1150, 82, &opt) == PN_SHELF_LAYOUT);
    assert(pn_shelf_hit_ex(page, 90, 82, &opt) == PN_SHELF_FOLDER_TOGGLE);
    dump_pgm_if_requested("04a_shelf_5col.pgm", &frame);

    // 收起目录时所有工具仍在视图菜单中。/ Hiding the folder picker leaves all view menu tools available.
    pn_shelf_options_t collapsed = opt;
    collapsed.folder_hidden = true;
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &collapsed) == PN_OK);
    assert(pn_shelf_hit_ex(page, 90, 82, &collapsed) == PN_SHELF_FOLDER_TOGGLE);
    assert(pn_shelf_hit_ex(page, 1076, 82, &collapsed) == -1);
    assert(pn_shelf_hit_ex(page, 1150, 82, &collapsed) == PN_SHELF_LAYOUT);
    collapsed.view_menu = true;
    collapsed.view_menu_focus = -1;
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &collapsed) == PN_OK);
    assert(pn_shelf_hit_ex(page, 200, 300, &collapsed) == PN_SHELF_VIEW_CANCEL);
    assert(pn_shelf_hit_ex(page, 1150, 82, &collapsed) == PN_SHELF_VIEW_CANCEL);
    assert(pn_shelf_hit_ex(page, 1028, 158, &collapsed) == PN_SHELF_VIEW_GRID);
    assert(pn_shelf_hit_ex(page, 1028, 228, &collapsed) == PN_SHELF_VIEW_LIST);
    assert(pn_shelf_hit_ex(page, 1028, 258, &collapsed) == -1);
    assert(pn_shelf_hit_ex(page, 1028, 296, &collapsed) == PN_SHELF_COL_TOGGLE);
    assert(pn_shelf_hit_ex(page, 1028, 360, &collapsed) == PN_SHELF_INDEX);
    assert(pn_shelf_hit_ex(page, 1028, 424, &collapsed) == PN_SHELF_SORT);
    assert(pn_shelf_hit_ex(page, 1028, 488, &collapsed) == PN_SHELF_EXCERPTS);
    assert(pn_shelf_hit_ex(page, 1028, 552, &collapsed) == PN_SHELF_SEARCH);
    assert(pn_shelf_view_move(&collapsed,true)==6);
    collapsed.view_menu_focus=2;
    assert(pn_shelf_view_select(&collapsed)==PN_SHELF_COL_TOGGLE);
    collapsed.query = true;
    collapsed.list_mode = true;
    assert(pn_shelf_hit_ex(page, 1028, 158, &collapsed) == -1 && pn_shelf_hit_ex(page, 1028, 228, &collapsed) == PN_SHELF_VIEW_LIST && pn_shelf_hit_ex(page, 1028, 308, &collapsed) == PN_SHELF_EXCERPTS);

    // 2. 6-col x 2-row (12/page)
    lp.shelf_columns = 6;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_shelf_capacity(&opt) == 12u);
    make_catalog_page(page, 12, 0, 24);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &opt) == PN_OK);
    dump_pgm_if_requested("04b_shelf_6col.pgm", &frame);

    // 每个分类共用封面行和命中；无书名时搁板与页脚留白不可开书。
    // All three categories share cover rows and hit geometry; ledges and pager gaps never open books.
    static const unsigned styles[]={PN_SHELF_DEFAULT,PN_SHELF_MINIMAL,PN_SHELF_WOOD,PN_SHELF_PAPER};
    for(unsigned cols=5;cols<=6;cols++){
        lp.shelf_columns=(uint8_t)cols;pn_landscape_prefs_set_active(&lp);
        make_catalog_page(page,cols*2,0,24);
        opt.landscape_appearance=0;
        int w=cols==5?128:114,h=cols==5?166:154;
        int left=(32+(1152/(int)cols-w)/2)&~1;
        for(unsigned tab=0;tab<3;tab++){
            opt.recent=tab==1;opt.favorites=tab==2;
            for(unsigned i=0;i<sizeof styles/sizeof *styles;i++){
                opt.style=styles[i];
                bool title=opt.style==PN_SHELF_DEFAULT || opt.style==PN_SHELF_PAPER;
                assert(pn_shelf_render_ex(page,font,&frame,-1,opt.recent,true,NULL,&opt)==PN_OK);
                assert(pn_shelf_hit_ex(page,left-16,130+h+24,&opt)==(title?0:-1));
                assert(pn_shelf_hit_ex(page,left,130+h+22,&opt)==(title?0:-1));
                assert(pn_shelf_hit_ex(page,left+w/2,130+h+16,&opt)==0);
                assert(pn_shelf_hit_ex(page,left+w/2,340+h+16,&opt)==(int)cols);
                assert(pn_shelf_hit_ex(page,left+w/2,548,&opt)==-1);
                assert(pn_shelf_hit_ex(page,32,235,&opt)==-1);
                if(opt.style==PN_SHELF_WOOD)assert(pn_frame_get(&frame,left+w/2,130+h+22)==4);
                if(opt.style==PN_SHELF_PAPER)assert(pn_frame_get(&frame,left+w+5,200)==9);
            }
        }
        opt.style=PN_SHELF_DEFAULT;opt.landscape_appearance=4;
        assert(pn_shelf_hit_ex(page,left-16,130+h+24,&opt)==-1);
        opt.style=PN_SHELF_MINIMAL;opt.landscape_appearance=8;
        assert(pn_shelf_hit_ex(page,left-16,130+h+24,&opt)==0);
    }
    opt.recent=false;opt.favorites=false;opt.landscape_appearance=0;

    // 以真实卡片尺寸检查两个方向、每列两行及有无标题。/ Check both orientations and every row/column at production tile size.
    for(unsigned cols=5;cols<=6;cols++){
        lp.shelf_columns=(uint8_t)cols;pn_landscape_prefs_set_active(&lp);
        for(unsigned i=0;i<sizeof styles/sizeof *styles;i++)for(unsigned corners=1;corners<=2;corners++)for(unsigned title=1;title<=2;title++){
            pn_frame_clear(&frame,15);
            pn_shelf_land_style_preview(&frame,styles[i],cols,(uint8_t)(corners+4*title),306,266,140,96);
            for(int row=0;row<2;row++)for(int col=0;col<(int)cols;col++){
                int x=306+col*(140/(int)cols)+2,y=266+row*48;
                assert(pn_frame_get(&frame,x+6,y+9)<15);
            }
        }
        pn_favorites_t fav={.count=1};
        strcpy(fav.paths[0],page->items[0].path);
        page->items[0].progress=10000;
        opt.style=PN_SHELF_PAPER;opt.landscape_appearance=9;
        int w=cols==5?128:114,left=(32+(1152/(int)cols-w)/2)&~1;
        const size_t bytes=608u*684u;
        uint8_t *board=malloc(bytes),*full=malloc(bytes),patch[288];
        pn_frame_t region;assert(board && full && pn_frame_bind(&region,patch,sizeof patch,24,24));
        pn_feedback_box_t box={.x=left+8,.y=138,.width=24,.height=24};
        for(unsigned hand=0;hand<2;hand++){
            pn_orientation_t orientation=hand?PN_ORIENT_LANDSCAPE_L:PN_ORIENT_LANDSCAPE_R;
            pn_ui_set_orientation(orientation);
            opt.favorite_items=NULL;
            assert(pn_shelf_render_ex(page,font,&frame,-1,false,true,NULL,&opt)==PN_OK);
            assert(pn_device_frame_copy_orient(orientation,&frame,board,bytes)==PN_OK);
            opt.favorite_items=&fav;
            assert(pn_shelf_render_ex(page,font,&frame,-1,false,true,NULL,&opt)==PN_OK);
            int ink=0;
            for(int y=142;y<158;y++)for(int x=left+12;x<left+28;x++)ink+=pn_frame_get(&frame,x,y)<8;
            assert(ink>32 && pn_frame_get(&frame,left+w-48,149)<8);
            // 仅补左上角标应与整帧转换逐字节一致，右上已读不受影响。/ Patching only the top-left badge must match a full frame including the read badge.
            assert(pn_device_frame_copy_orient(orientation,&frame,full,bytes)==PN_OK);
            assert(pn_device_frame_extract_orient(orientation,full,bytes,box,&region)==PN_OK);
            assert(pn_device_frame_patch_orient(orientation,&region,box,board,bytes)==PN_OK);
            assert(!memcmp(full,board,bytes));
        }
        free(full);free(board);opt.favorite_items=NULL;
    }
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);opt.landscape_appearance=0;

    // 3. 2-col list mode (6/page)
    opt.list_mode = true;
    assert(pn_shelf_capacity(&opt) == 6u);
    make_catalog_page(page, 6, 0, 24);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &opt) == PN_OK);

    // 4. 2-tier x 12-book wood spine shelf (24/page, reusing bindings.pn4)
    opt.list_mode = false;
    opt.style = PN_SHELF_SPINES;
    assert(pn_shelf_capacity(&opt) == 24u);
    make_catalog_page(page, 24, 0, 24);
    pn_shelf_prepare_spines(page, NULL, 42u);
    assert(page->face_count == 2u);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &opt) == PN_OK);
    assert(count_non_white(&frame) > 40000u);
    // Hit test tier 0 and tier 1 books
    assert(pn_shelf_hit_ex(page, 150, 220, &opt) >= 0);
    assert(pn_shelf_hit_ex(page, 150, 430, &opt) >= 12);
    dump_pgm_if_requested("04c_shelf_wood_spines_2x12.pgm", &frame);

    pn_free(px);
    free(page);
    printf("  [OK] Landscape bookshelf 5-col(10), 6-col(12), 2-col list(6) & 2-tier x 12-book wood spines(24)\n");
}

static void test_postcard_bookmark_lock_and_ripple(pn_pool_t *pool, pn_font_t *font) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));

    // 1. Landscape Postcard Bookmark Lockscreen (left monthly calendar + right cover/progress/quote)
    pn_bookmark_lock_t snap = {
        .basis = 6240,
        .section = 105,
        .count = 320,
        .progress_known = true,
        .date_known = true,
        .utc = 1797120000u, // 2026-12-13 UTC+8
        .battery = 92,
    };
    snprintf(snap.book.title, sizeof snap.book.title, "都市逍遥邪医");
    snprintf(snap.book.author, sizeof snap.book.author, "四叔");
    snap.reading.known = true;
    snap.reading.dated = true;
    snap.reading.weekday = 6;
    snap.reading.today_ms = 45ull * 60000ull;
    snap.reading.today_turns = 86;
    snap.reading.total_ms = (20ull * 60ull + 56ull) * 60000ull;
    snap.reading.total_turns = 1420;
    snap.reading.week_ms[0] = 30ull * 60000ull;
    snap.reading.week_ms[2] = 65ull * 60000ull;
    snap.reading.week_ms[4] = 90ull * 60000ull;
    snap.reading.week_ms[6] = 45ull * 60000ull;
    snprintf(snap.quote, sizeof snap.quote, "静以修身，俭以养德。非淡泊无以明志，非宁静无以致远。");

    assert(pn_bookmark_lock_render(&snap, NULL, font, "", &frame) == PN_OK);
    assert(count_non_white(&frame) > 12000u);
    // Verify bottom-right quadrant (x=640..1158, y=532..628) is richly populated (no empty void)
    size_t br_ink = 0;
    for (int y = 532; y < 628; y++) for (int x = 640; x < 1158; x++) if (pn_frame_get(&frame, x, y) < 15u) br_ink++;
    assert(br_ink > 3000u);
    dump_pgm_if_requested("05_postcard_bookmark_lock.pgm", &frame);

    // 1b. Also test redesigned landscape lockscreen WITH a synthetic book cover bitmap & undated fallback
    uint8_t *cov_px = pn_alloc_tagged(pool, PN_MEM_FRAME, (size_t)PN_COVER_WIDTH / 2u * PN_COVER_HEIGHT);
    assert(cov_px != NULL);
    pn_frame_t cov;
    assert(pn_frame_bind(&cov, cov_px, (size_t)PN_COVER_WIDTH / 2u * PN_COVER_HEIGHT, PN_COVER_WIDTH, PN_COVER_HEIGHT));
    pn_frame_clear(&cov, 3);
    pn_w_round_fill(&cov, 14, 22, PN_COVER_WIDTH - 28, PN_COVER_HEIGHT - 44, 8, 13);
    pn_w_round_fill(&cov, 28, 48, PN_COVER_WIDTH - 56, 36, 4, 2);
    pn_w_round_fill(&cov, 28, 102, PN_COVER_WIDTH - 56, 10, 3, 6);
    pn_w_round_fill(&cov, 28, 122, PN_COVER_WIDTH - 84, 10, 3, 8);
    assert(pn_bookmark_lock_render(&snap, &cov, font, "", &frame) == PN_OK);
    assert(count_non_white(&frame) > 25000u);
    dump_pgm_if_requested("05b_lockscreen_with_cover.pgm", &frame);
    pn_bookmark_lock_t undated = snap;
    undated.date_known = false;
    assert(pn_bookmark_lock_render(&undated, &cov, font, "", &frame) == PN_OK);
    pn_free(cov_px);

    // 2. Landscape dual-column opener: pure clean typography, ZERO extraneous mountain/banner strip on top-left
    pn_frame_clear(&frame, 15);
    assert(pn_reader_draw_dual_opener(font, &frame, 48, 28, 1120, 112, "第106章 你们根本就不配", 38, NULL) == PN_OK);
    assert(count_non_white(&frame) > 1200u);
    size_t opener_tl_ink = 0;
    for (int y = 28; y < 90; y++) for (int x = 48; x < 320; x++) if (pn_frame_get(&frame, x, y) < 15u) opener_tl_ink++;
    assert(opener_tl_ink == 0u);

    // 3. Landscape Ripple (1216x684) for both LANDSCAPE_R and LANDSCAPE_L — exact consistency & zero static RAM growth
    pn_ripple_row_t *rows = calloc(PN_RIPPLE_ROWS, sizeof *rows);
    assert(rows != NULL);
    const pn_orientation_t orients[2] = {PN_ORIENT_LANDSCAPE_R, PN_ORIENT_LANDSCAPE_L};
    for (int oi = 0; oi < 2; oi++) {
        pn_ui_set_orientation(orients[oi]);
        for (int rev = 0; rev < 2; rev++) {
            assert(pn_ripple_rows(rev != 0, rows, PN_RIPPLE_ROWS) == PN_OK);
            for (int r = 0; r < PN_RIPPLE_ROWS; r += 19) {
                assert(rows[r].count >= 1u && rows[r].count <= PN_RIPPLE_SEGMENTS);
                assert(rows[r].end[rows[r].count - 1u] == 1216u);
                int ly = (orients[oi] == PN_ORIENT_LANDSCAPE_L) ? (683 - r) : r;
                int start = 0;
                for (unsigned seg = 0; seg < rows[r].count; seg++) {
                    int end = rows[r].end[seg];
                    assert(end > start);
                    int mid = (start + end - 1) / 2;
                    int lx = (orients[oi] == PN_ORIENT_LANDSCAPE_L) ? (1215 - mid) : mid;
                    assert(pn_ripple_band_at(rev != 0, lx, ly) == rows[r].band[seg]);
                    start = end;
                }
            }
        }
    }
    // 4. 双栏分隔线与间距独立，竖排拉丁字母保持正向。/ Independent divider and gutter controls, upright Latin.
    {
        pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
        pn_landscape_prefs_t lp = pn_landscape_prefs_default();
        lp.columns = PN_LAND_COL_DUAL;
        lp.gutter_px = 64u;
        pn_landscape_prefs_set_active(&lp);

        pn_style_t sv = pn_style_default(32);
        sv.vertical = 1u;
        pn_viewport_plan_t plan;
        pn_viewport_plan_build(&sv, &plan);
        assert(plan.dual && plan.gutter_w == 64 && plan.divider_style == PN_LAND_DIVIDER_THIN);
        int center=plan.gutter_x+plan.gutter_w/2;
        pn_frame_clear(&frame, 15);
        pn_viewport_draw_divider(&frame, &plan, plan.body.y);
        int first=plan.body.y>68?plan.body.y:68;
        int end=plan.body.y+plan.body.h<616?plan.body.y+plan.body.h:616;
        assert(count_non_white(&frame)==(size_t)(end-first));
        for(int y=0;y<684;y++)assert(pn_frame_get(&frame,center,y)==(y>=first && y<end?7:15));
        pn_frame_clear(&frame, 15);
        pn_viewport_draw_divider(&frame, &plan, 208);
        assert(pn_frame_get(&frame,center,207)==15 && pn_frame_get(&frame,center,208)==7);
        assert(pn_typeset_panel_hit(PN_TYPESET_TAB_STYLE, 680, 552) == PN_SETUI_DIVIDER+PN_LAND_DIVIDER_NONE);
        assert(pn_typeset_panel_hit(PN_TYPESET_TAB_STYLE, 738, 552) == -1);
        lp.divider_style=PN_LAND_DIVIDER_NONE;
        pn_landscape_prefs_set_active(&lp);
        pn_viewport_plan_build(&sv,&plan);
        assert(plan.dual && plan.gutter_w==64 && plan.gutter_x+plan.gutter_w/2==center);
        pn_frame_clear(&frame, 15);
        pn_viewport_draw_divider(&frame, &plan, plan.body.y);
        assert(count_non_white(&frame) == 0u);

        assert(pn_typeset_panel_hit(PN_TYPESET_TAB_STYLE, 320, 552) == PN_SETUI_DIVIDER+PN_LAND_DIVIDER_THIN);
        assert(pn_typeset_panel_hit(PN_TYPESET_TAB_STYLE, 922, 552) == PN_SETUI_GUTTER_DEC);
        assert(pn_typeset_panel_hit(PN_TYPESET_TAB_STYLE, 1130, 552) == PN_SETUI_GUTTER_INC);
        lp.columns=PN_LAND_COL_SINGLE;
        lp.divider_style=PN_LAND_DIVIDER_THIN;
        pn_landscape_prefs_set_active(&lp);
        assert(pn_typeset_panel_hit(PN_TYPESET_TAB_STYLE,680,552)==-1);
        pn_viewport_plan_build(&sv,&plan);
        pn_viewport_draw_divider(&frame,&plan,plan.body.y);
        assert(count_non_white(&frame)==0u);
        lp.columns=PN_LAND_COL_DUAL;

        assert(pn_vertical_upright_ascii('A') && pn_vertical_upright_ascii('z') && pn_vertical_upright_ascii('5'));
        assert(pn_vertical_full_cell('A') && pn_vertical_full_cell('z'));
        assert(!pn_vertical_upright_ascii('(') && !pn_vertical_upright_ascii(0xff08));

        uint8_t tile_v_buf[96 * 96 / 2], tile_h_buf[96 * 96 / 2];
        pn_frame_t tile_v, tile_h;
        assert(pn_frame_bind(&tile_v, tile_v_buf, sizeof tile_v_buf, 96, 96));
        assert(pn_frame_bind(&tile_h, tile_h_buf, sizeof tile_h_buf, 96, 96));
        pn_frame_clear(&tile_v, 15);
        pn_frame_clear(&tile_h, 15);
        pn_font_t rf = {0};
        pn_text_source_t rsrc = pn_font_reading_source();
        assert(pn_font_open(&rf, pool, &rsrc, 36) == PN_OK);
        pn_font_chain_t chain = {0};
        assert(pn_font_chain_init(&chain, pool, &rf, NULL) == PN_OK);
        pn_style_fonts_t sf = {0};
        assert(pn_vertical_glyph(pool, &sf, 2u, &chain, PN_FONT_FACE_BODY, &tile_v, 'A', 0, 0, 20, 48, 36, 36, false, false, 0, 0) == PN_OK);
        assert(pn_style_fonts_draw(&sf, 2u, &chain, PN_FONT_FACE_BODY, &tile_h, 'A', 20 * 64, 52, false, false, 0, 0) == PN_OK);
        int vw0 = 96, vw1 = -1, vh0 = 96, vh1 = -1, hw0 = 96, hw1 = -1, hh0 = 96, hh1 = -1;
        for (int y = 0; y < 96; y++) for (int x = 0; x < 96; x++) {
            if (pn_frame_get(&tile_v, x, y) < 15u) { if (x < vw0) vw0 = x; if (x > vw1) vw1 = x; if (y < vh0) vh0 = y; if (y > vh1) vh1 = y; }
            if (pn_frame_get(&tile_h, x, y) < 15u) { if (x < hw0) hw0 = x; if (x > hw1) hw1 = x; if (y < hh0) hh0 = y; if (y > hh1) hh1 = y; }
        }
        assert(vw1 >= vw0 && vh1 >= vh0 && hw1 >= hw0 && hh1 >= hh0);
        assert((vw1 - vw0) == (hw1 - hw0) && (vh1 - vh0) == (hh1 - hh0));
        pn_font_chain_clear(&chain);
        pn_font_close(&rf);
        lp.gutter_px = PN_LAND_GUTTER_DEFAULT;
        pn_landscape_prefs_set_active(&lp);
    }

    free(rows);
    pn_free(px);
    printf("  [OK] Landscape postcard bookmark lockscreen, clean opener, frameless/gutter/upright-A & 1216x684 ripple (R/L)\n");
}

static void test_landscape_phase2_polish_and_bg(pn_pool_t *pool, pn_font_t *font) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    uint8_t *px2 = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(px && px2);
    pn_frame_t frame, frame2;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));
    assert(pn_frame_bind(&frame2, px2, 608u * 684u, 1216, 684));

    // 1. Icon-only minimalist landscape bottom navigation bar & landscape Transfer Hub
    assert(pn_w_nav_y() == 608 && pn_w_nav_h() == 76);
    assert(pn_w_navigation_hit(152, 607) == -1);
    assert(pn_w_navigation_hit(152, 608) == PN_NAV_HOME);
    assert(pn_w_navigation_hit(456, 646) == PN_NAV_LIBRARY);
    assert(pn_w_navigation_hit(760, 646) == PN_NAV_TRANSFER);
    assert(pn_w_navigation_hit(1064, 683) == PN_NAV_SETTINGS);
    pn_transfer_hub_info_t tinfo = {.hotspot = true, .lan = true, .online = true, .usb = true, .storage_manage = true, .lan_name = "HomeWiFi", .storage = "32 GB 可用"};
    assert(pn_transfer_hub_render(font, &frame, &tinfo) == PN_OK);
    assert(count_non_white(&frame) > 10000u);
    assert(pn_transfer_hub_hit(&tinfo, 200, 200) == PN_HUB_HOTSPOT);
    assert(pn_transfer_hub_hit(&tinfo, 200, 300) == PN_HUB_LAN);
    assert(pn_transfer_hub_hit(&tinfo, 200, 400) == PN_HUB_ONLINE);
    assert(pn_transfer_hub_hit(&tinfo, 200, 480) == PN_HUB_USB);
    assert(pn_transfer_hub_hit(&tinfo, 800, 210) == PN_HUB_STORAGE);
    assert(pn_transfer_hub_hit(&tinfo, 152, 646) == PN_HUB_HOME);
    assert(pn_transfer_hub_hit(&tinfo, 456, 646) == PN_HUB_SHELF);
    assert(pn_transfer_hub_hit(&tinfo, 1064, 646) == PN_HUB_SETTINGS);
    dump_pgm_if_requested("08_landscape_transfer_hub.pgm", &frame);

    // 2. Landscape vertical safe-zone & zero-clipping across 36/44/64 px and status bar modes (single & dual column)
    pn_status_bar_prefs_t saved_sb = pn_status_bar_active();
    const int sizes[] = {36, 44, 64};
    for (int col_mode = 0; col_mode <= 1; col_mode++) {
        pn_landscape_prefs_t lp = pn_landscape_prefs_default();
        lp.columns = (uint8_t)col_mode;
        pn_landscape_prefs_set_active(&lp);
        for (int sb_mode = 0; sb_mode < 3; sb_mode++) {
            pn_status_bar_prefs_t sb = pn_status_bar_prefs_default();
            if (sb_mode == 0) { sb.enabled = 0; } // Classic dual
            else if (sb_mode == 1) { sb.enabled = 1; sb.position = PN_SBAR_POS_DUAL; sb.font_px = 22; sb.margin_px = 8; sb.bottom_margin_px = 8; }
            else { sb.enabled = 1; sb.position = PN_SBAR_POS_DUAL; sb.font_px = 30; sb.margin_px = 24; sb.bottom_margin_px = 24; }
            pn_status_bar_set_active(&sb);
            int top_safe = 0, bot_safe = 0;
            if (!sb.enabled) { top_safe = 28; bot_safe = 684 - 46; }
            else {
                int th = pn_status_bar_text_height(sb.font_px);
                int prog = sb.progress_bar != PN_SBAR_PROG_OFF ? 6 : 0;
                top_safe = (int)sb.margin_px + th;
                bot_safe = 684 - (int)sb.bottom_margin_px - th - prog;
            }
            for (size_t si = 0; si < sizeof sizes / sizeof *sizes; si++) {
                pn_style_t sv = pn_style_default(sizes[si]);
                sv.vertical = 1u;
                pn_viewport_plan_t plan;
                pn_viewport_plan_build(&sv, &plan);
                for (unsigned k = 0; k < plan.pane_count; k++) {
                    // Strictly inside status bar safe zone with breathing room
                    assert(plan.panes[k].y >= top_safe + 6);
                    assert(plan.panes[k].y + plan.panes[k].h <= bot_safe - 6);
                }
                // Render actual vertical CJK glyphs at u=0, middle, and column bottom; assert zero top/bottom clipping!
                pn_font_t rf = {0};
                pn_text_source_t rsrc = pn_font_reading_source();
                assert(pn_font_open(&rf, pool, &rsrc, sizes[si]) == PN_OK);
                pn_font_chain_t chain = {0};
                assert(pn_font_chain_init(&chain, pool, &rf, NULL) == PN_OK);
                pn_style_fonts_t sf = {0};
                pn_frame_clear(&frame, 15);
                pn_frame_t vp = pn_flow_view_rect(&frame, plan.panes[0]);
                int inline_h = pn_flow_inline(&sv);
                assert(inline_h == vp.height);
                int last_u = inline_h - sizes[si];
                assert(last_u >= sizes[si] * 2);
                int mid_u = sizes[si] * 2;
                // Measure 第 (0x7b2c) at u=0, mid_u, last_u in three separate columns
                int col_bl[3] = {sizes[si], sizes[si] * 3, sizes[si] * 5};
                int us[3] = {0, mid_u, last_u};
                int heights[3] = {0, 0, 0};
                for (int c = 0; c < 3; c++) {
                    pn_frame_clear(&frame, 15);
                    assert(pn_vertical_glyph(pool, &sf, 2u, &chain, PN_FONT_FACE_BODY, &vp, 0x7b2c, 0, 0, us[c], col_bl[c], sizes[si], sizes[si], false, false, 0, 0) == PN_OK);
                    int y0 = 684, y1 = -1;
                    for (int y = 0; y < 684; y++) {
                        for (int x = 0; x < 1216; x++) {
                            if (pn_frame_get(&frame, x, y) < 15u) {
                                // Strictly outside status bar zones!
                                assert(y >= top_safe + 6 && y < bot_safe - 6);
                                if (y < y0) y0 = y;
                                if (y > y1) y1 = y;
                            }
                        }
                    }
                    assert(y1 >= y0);
                    heights[c] = y1 - y0 + 1;
                }
                assert(heights[0] == heights[1]); // Zero top clipping at u=0!
                assert(heights[2] == heights[1]); // Zero bottom clipping at last_u!
                pn_font_chain_clear(&chain);
                pn_font_close(&rf);
            }
        }
    }
    pn_status_bar_set_active(&saved_sb);
    pn_landscape_prefs_t lp_def = pn_landscape_prefs_default();
    pn_landscape_prefs_set_active(&lp_def);

    // 3. Landscape 1216x684 built-in reading backgrounds (rotated 90 deg, zero stretch, bit-exact clip/region, +/- margins)
    const unsigned bg_ids[2] = {PN_READING_BACKGROUND_BAMBOO, PN_READING_BACKGROUND_PAPER};
    for (int bi = 0; bi < 2; bi++) {
        pn_frame_clear(&frame, 15);
        assert(pn_reading_background_draw(bg_ids[bi], &frame) == PN_OK);
        assert(count_non_white(&frame) > 5000u);
        if (bg_ids[bi] == PN_READING_BACKGROUND_BAMBOO) dump_pgm_if_requested("09_landscape_bg_bamboo.pgm", &frame);
        // Partial region restore must match full draw bit-for-bit
        pn_frame_clear(&frame2, 15);
        assert(pn_reading_background_region(bg_ids[bi], &frame2, 0, 60) == PN_OK);
        assert(pn_reading_background_region(bg_ids[bi], &frame2, 624, 60) == PN_OK);
        assert(memcmp(px, px2, 608u * 60u) == 0);
        assert(memcmp(px + 608u * 624u, px2 + 608u * 624u, 608u * 60u) == 0);
        // Positive margins & negative margins render cleanly without OOB or PN_INVALID
        assert(pn_reading_background_draw_margins(bg_ids[bi], &frame2, 24, 24, 40, 40) == PN_OK);
        assert(pn_reading_background_draw_margins(bg_ids[bi], &frame2, -40, -40, -60, -60) == PN_OK);
        // Legacy portrait-saved huge vertical margins (e.g. 380+380 > 684) safely scale/clamp without PN_INVALID
        assert(pn_reading_background_draw_margins(bg_ids[bi], &frame2, 380, 380, 0, 0) == PN_OK);
    }

    pn_free(px2);
    pn_free(px);
    printf("  [OK] Icon-only bottom nav, landscape Transfer Hub, vertical 36/44/64px zero-clip safe-zone & landscape reading backgrounds\n");
}

static bool feed_swipe(pn_reader_input_t *in, int x0, int y0, int x1, int y1, pn_reader_action_t *out) {
    *out = PN_APP_OPEN;
    (void)pn_reader_input_feed_timed_ex(in, 1, x0, y0, true, false, 100, out);
    (void)pn_reader_input_feed_timed_ex(in, 1, (x0 + x1) / 2, (y0 + y1) / 2, true, false, 140, out);
    (void)pn_reader_input_feed_timed_ex(in, 1, x1, y1, true, false, 180, out);
    (void)pn_reader_input_feed_timed_ex(in, 0, x1, y1, true, true, 200, out);
    return pn_reader_input_feed_timed_ex(in, 0, x1, y1, true, false, 220, out);
}

static bool feed_tap(pn_reader_input_t *in, int x, int y, pn_reader_action_t *out) {
    *out = PN_APP_OPEN;
    (void)pn_reader_input_feed_timed_ex(in, 1, x, y, true, false, 100, out);
    (void)pn_reader_input_feed_timed_ex(in, 0, x, y, true, true, 140, out);
    return pn_reader_input_feed_timed_ex(in, 0, x, y, true, false, 160, out);
}

static void test_landscape_gestures_topbar_and_all_settings(pn_pool_t *pool, pn_font_t *font, const char *tmp) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);

    // 1. Landscape top-bar margin sync + clean dual-opener (no gray/white split, opener never invades top bar)
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(px != NULL);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));

    pn_status_bar_prefs_t saved_sb = pn_status_bar_active();
    pn_landscape_prefs_t saved_lp = pn_landscape_prefs_active();
    pn_status_bar_prefs_t sb = pn_status_bar_prefs_default();
    sb.enabled = 1;
    sb.position = PN_SBAR_POS_DUAL;
    sb.font_px = 22;
    sb.margin_px = 40;
    sb.bottom_margin_px = 40;
    pn_status_bar_set_active(&sb);
    pn_landscape_prefs_t lp = pn_landscape_prefs_default();
    lp.columns = PN_LAND_COL_DUAL;
    lp.sbar_margin_top = 12;
    lp.sbar_margin_bot = 12;
    pn_landscape_prefs_set_active(&lp);

    int top_in = 0, bot_in = 0;
    pn_status_bar_insets(false, &top_in, &bot_in);
    assert(top_in == 12 + pn_status_bar_text_height(22) + 10);
    assert(bot_in == 12 + pn_status_bar_text_height(22) + 10 + 6);

    pn_style_t st_clean = pn_style_default(32);
    st_clean.background = PN_READING_BACKGROUND_PAPER;
    pn_viewport_plan_t plan;
    pn_viewport_plan_build(&st_clean, &plan);
    assert(plan.body.y >= top_in);
    pn_frame_clear(&frame, 15);
    assert(pn_reading_background_draw(PN_READING_BACKGROUND_PAPER, &frame) == PN_OK);
    pn_reader_bar_info_t bar_info = {.chapter = "第二章 远山", .book = "测试书", .section = "2/10", .book_basis = 1000, .chapter_basis = 1000, .chapter_page = 1, .chapter_pages = 5};
    pn_w_status_snapshot_t snap = {.clock = "15:38", .battery = 100};
    assert(pn_sbar_horizontal(font, &frame, &sb, &bar_info, &snap) == PN_OK);
    // Snapshot top bar pixels before drawing dual-opener; opener must NEVER modify top bar band y=0..top_in-1!
    uint8_t *top_before = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * (size_t)top_in);
    assert(top_before != NULL);
    memcpy(top_before, px, 608u * (size_t)top_in);
    assert(pn_reader_draw_dual_opener(font, &frame, plan.body.x, plan.body.y, plan.body.w, 96, "第二章 远山", 36, NULL) == PN_OK);
    assert(memcmp(top_before, px, 608u * (size_t)top_in) == 0);
    // Center of top bar (y=0..8, x=560..660) must stay uniform paper shade, ZERO cut-out pure white rectangle
    for (int x = 560; x < 660; x++) {
        assert(pn_frame_get(&frame, x, 4) == pn_frame_get(&frame, 80, 4));
    }
    pn_free(top_before);
    pn_status_bar_set_active(&saved_sb);
    pn_landscape_prefs_set_active(&saved_lp);

    // 2. Full 9-slot landscape gestures + 7 tap zones + LR/TB swipe turns + long-press + PNGS config inheritance
    pn_reader_input_t in = {0};
    in.config.use_gestures = true;
    in.config.gestures = pn_gesture_prefs_default();
    in.config.gestures.slots[PN_GSLOT_TOP_DOWN] = PN_GACT_TOOLBAR;
    in.config.gestures.slots[PN_GSLOT_BOT_LEFT_UP] = PN_GACT_TOC;
    in.config.gestures.slots[PN_GSLOT_BOT_RIGHT_UP] = PN_GACT_JUMP;
    in.config.gestures.slots[PN_GSLOT_LEFT_EDGE_IN] = PN_GACT_PREV_CHAPTER;
    in.config.gestures.slots[PN_GSLOT_RIGHT_EDGE_IN] = PN_GACT_NEXT_CHAPTER;
    in.config.gestures.slots[PN_GSLOT_LEFT_EDGE_VERT] = PN_GACT_BOOKMARK;
    in.config.gestures.slots[PN_GSLOT_RIGHT_EDGE_VERT] = PN_GACT_REFRESH;
    in.config.gestures.slots[PN_GSLOT_SWIPE_UP] = PN_GACT_DICT;
    in.config.gestures.slots[PN_GSLOT_SWIPE_DOWN] = PN_GACT_AUTO_TURN;

    pn_reader_action_t act = PN_APP_OPEN;
    assert(feed_swipe(&in, 600, 30, 600, 260, &act) && act == PN_APP_TOOLS);             // TOP_DOWN
    assert(feed_swipe(&in, 240, 640, 240, 400, &act) && act == PN_APP_TOC);              // BOT_LEFT_UP
    assert(feed_swipe(&in, 960, 640, 960, 400, &act) && act == PN_APP_JUMP);             // BOT_RIGHT_UP
    assert(feed_swipe(&in, 24, 340, 260, 340, &act) && act == PN_APP_PREV_CHAPTER);      // LEFT_EDGE_IN
    assert(feed_swipe(&in, 1190, 340, 940, 340, &act) && act == PN_APP_NEXT_CHAPTER);    // RIGHT_EDGE_IN
    assert(feed_swipe(&in, 24, 240, 24, 420, &act) && act == PN_APP_BOOKMARK);           // LEFT_EDGE_VERT
    assert(feed_swipe(&in, 1190, 240, 1190, 420, &act) && act == PN_APP_REFRESH);        // RIGHT_EDGE_VERT
    assert(feed_swipe(&in, 608, 420, 608, 220, &act) && act == PN_APP_DICT_SEARCH);      // SWIPE_UP
    assert(feed_swipe(&in, 608, 220, 608, 420, &act) && act == PN_APP_AUTO_TURN);        // SWIPE_DOWN

    // Normal LR swipe turn (mid screen, outside 112px edge bands)
    assert(feed_swipe(&in, 760, 340, 500, 340, &act) && act == PN_APP_NEXT);
    assert(feed_swipe(&in, 500, 340, 760, 340, &act) && act == PN_APP_PREVIOUS);
    // Normal TB swipe turn
    in.config.gestures.swipe_turn = PN_SWIPE_TURN_TB;
    assert(feed_swipe(&in, 608, 420, 608, 220, &act) && act == PN_APP_NEXT);
    assert(feed_swipe(&in, 608, 220, 608, 420, &act) && act == PN_APP_PREVIOUS);
    in.config.gestures.swipe_turn = PN_SWIPE_TURN_LR;

    // All 7 tap zones in landscape 1216x684
    in.config.gestures.tap_zone = PN_TAP_ZONE_LR;
    assert(feed_tap(&in, 250, 340, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 950, 340, &act) && act == PN_APP_NEXT);
    in.config.gestures.tap_zone = PN_TAP_ZONE_TB;
    assert(feed_tap(&in, 608, 160, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 608, 520, &act) && act == PN_APP_NEXT);
    in.config.gestures.tap_zone = PN_TAP_ZONE_THREE_COL;
    assert(feed_tap(&in, 200, 340, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 608, 340, &act) && act == PN_APP_TOOLS);
    assert(feed_tap(&in, 1020, 340, &act) && act == PN_APP_NEXT);
    in.config.gestures.tap_zone = PN_TAP_ZONE_ONE_HAND_R;
    assert(feed_tap(&in, 200, 520, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 900, 160, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 900, 520, &act) && act == PN_APP_NEXT);
    in.config.gestures.tap_zone = PN_TAP_ZONE_ONE_HAND_L;
    assert(feed_tap(&in, 1020, 520, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 300, 160, &act) && act == PN_APP_PREVIOUS);
    assert(feed_tap(&in, 300, 520, &act) && act == PN_APP_NEXT);
    in.config.gestures.tap_zone = PN_TAP_ZONE_ALL_NEXT;
    assert(feed_tap(&in, 120, 340, &act) && act == PN_APP_NEXT);
    in.config.gestures.tap_zone = PN_TAP_ZONE_OFF;
    assert(!feed_tap(&in, 900, 340, &act));

    // Long-press body action in landscape
    in.config.gestures.long_press_mode = PN_LP_MENU;
    assert(!pn_reader_input_feed_timed_ex(&in, 1, 608, 340, true, false, 1000, &act));
    assert(pn_reader_input_feed_timed_ex(&in, 1, 608, 340, true, false, 1500, &act) && act == PN_APP_LONG_PRESS_MENU);
    (void)pn_reader_input_feed_timed_ex(&in, 0, 608, 340, true, true, 1600, &act);
    (void)pn_reader_input_feed_timed_ex(&in, 0, 608, 340, true, false, 1620, &act);

    // 3. Verify 100% PNGS inheritance across Portrait <-> Landscape + ALL landscape settings screens render & hit cleanly
    pn_media_t state;
    pn_media_init(&state);
    assert(pn_media_attach(&state, 1) == PN_OK);
    char sdir[256];
    snprintf(sdir, sizeof sdir, "%s/settings_land", tmp);
    assert(mkdir(sdir, 0755) == 0);

    pn_settings_ui_t sui = {0};
    assert(pn_settings_ui_open(&sui, pool, &state, sdir, noop_present, NULL) == PN_OK);

    // Keys Tab 0..3 + Gesture wireframe hit & 2-column modal hit
    assert(pn_settings_ui_event(&sui, PN_SETUI_KEYS, noop_present, NULL) == PN_OK);
    // 分类间隔、旧顶栏和禁用项不可触发。/ Gaps, the old header and disabled choices must be inert.
    assert(pn_settings_ui_hit(&sui,32,60)==PN_SETUI_BACK);
    assert(pn_settings_ui_hit(&sui,251,121)==PN_SETUI_BACK);
    assert(pn_settings_ui_hit(&sui,252,121)==-1 && pn_settings_ui_hit(&sui,32,122)==-1);
    assert(pn_settings_ui_hit(&sui,120,40)==-1 && pn_settings_ui_hit(&sui,120,218)==-1);
    assert(pn_settings_ui_hit(&sui,120,222)==PN_SETUI_KEYS_TAB+1);
    assert(pn_settings_ui_hit(&sui,120,435)==PN_SETUI_KEYS_TAB+3);
    assert(pn_settings_ui_hit(&sui,120,436)==-1);
    assert(pn_settings_ui_event(&sui, PN_SETUI_KEYS_TAB + 1, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui,848,177)==PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_TB);
    assert(pn_settings_ui_event(&sui,PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_TB,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&sui,738,380)==-1 && pn_settings_ui_hit(&sui,738,496)==-1);
    assert(pn_settings_ui_hit(&sui,430,482)==PN_SETUI_GSLOT+PN_GSLOT_LEFT_EDGE_VERT);
    assert(pn_settings_ui_event(&sui,PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_LR,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&sui, 430, 364) == PN_SETUI_GSLOT + PN_GSLOT_LEFT_EDGE_IN);
    assert(pn_settings_ui_hit(&sui, 1046, 364) == PN_SETUI_GSLOT + PN_GSLOT_RIGHT_EDGE_IN);
    assert(pn_settings_ui_event(&sui, PN_SETUI_GSLOT + PN_GSLOT_RIGHT_EDGE_IN, noop_present, NULL) == PN_OK);
    // Pick PN_GACT_LOCK (action index 10 -> row 5, col 0 in 2-col modal: mx=218, my=99, y=99+92+5*54+27=488)
    assert(pn_settings_ui_hit(&sui, 318, 488) == PN_SETUI_GACT_PICK + PN_GACT_LOCK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_GACT_PICK + PN_GACT_LOCK, noop_present, NULL) == PN_OK);
    assert(sui.gestures.slots[PN_GSLOT_RIGHT_EDGE_IN] == PN_GACT_LOCK);

    // Tap zone 4+3 grid hit in Tab 2
    assert(pn_settings_ui_event(&sui, PN_SETUI_KEYS_TAB + 2, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 848, 320) == PN_SETUI_TAP_ZONE_PICK + 2); // THREE_COL
    assert(pn_settings_ui_event(&sui, PN_SETUI_TAP_ZONE_PICK + 2, noop_present, NULL) == PN_OK);
    // Tab 3 (Excerpts & Auto-turn)
    assert(pn_settings_ui_event(&sui, PN_SETUI_KEYS_TAB + 3, noop_present, NULL) == PN_OK);
    if(!sui.gestures.shake_turn)assert(pn_settings_ui_hit(&sui,610,498)==-1);
    assert(pn_settings_ui_hit(&sui, 900, 390) == PN_SETUI_SHAKE_TOGGLE);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);

    // Status Bar 2-column matrix + 2-col slot modal
    assert(pn_settings_ui_event(&sui, PN_SETUI_STATUS_BAR, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 100, 200) == PN_SETUI_SBAR_SLOT + 0);
    assert(pn_settings_ui_event(&sui, PN_SETUI_SBAR_SLOT + 0, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 100, 650) == PN_SETUI_SBAR_MODAL_CLOSE);
    assert(pn_settings_ui_event(&sui, PN_SETUI_SBAR_MODAL_CLOSE, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);

    // Lock, Refresh, Appearance, Home Banner, Home Motto, WiFi, BLE, About, Global Style subpages
    assert(pn_settings_ui_event(&sui,PN_SETUI_REFRESH,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&sui,100,140)==-1 && pn_settings_ui_hit(&sui,888,140)==-1);
    assert(pn_settings_ui_hit(&sui,910,140)==PN_SETUI_FULL_REFRESH);
    assert(pn_settings_ui_hit(&sui,300,140)==PN_SETUI_LEVEL+1);
    assert(pn_settings_ui_hit(&sui,310,280)==PN_SETUI_SAME_PAGE_PUSH && pn_settings_ui_hit(&sui,440,280)==PN_SETUI_SAME_PAGE_PUSH+1);
    assert(pn_settings_ui_hit(&sui,340,354)==PN_SETUI_PUSH && pn_settings_ui_hit(&sui,720,354)==PN_SETUI_PUSH+2);
    assert(pn_settings_ui_event(&sui,PN_SETUI_SAME_PAGE_PUSH+1,noop_present,NULL)==PN_OK && pn_settings_same_page_push());
    assert(pn_settings_ui_hit(&sui,340,354)==-1);
    assert(pn_settings_ui_event(&sui,PN_SETUI_SAME_PAGE_PUSH,noop_present,NULL)==PN_OK && !pn_settings_same_page_push());
    assert(pn_settings_ui_hit(&sui,340,354)==PN_SETUI_PUSH);
    assert(pn_settings_ui_hit(&sui,1120,502)==PN_SETUI_ORIENT_LAND_L);
    assert(pn_settings_ui_event(&sui,PN_SETUI_BACK,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_LOCK, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 800, 370) == PN_SETUI_DOUBLE_TAP_WAKE);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);

    assert(pn_settings_ui_event(&sui, PN_SETUI_APPEARANCE, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_HOME_BANNER, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 300, 480) == PN_SETUI_BANNER_HIDE_TEXT);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_HOME_MOTTO, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 700, 220) == PN_SETUI_MOTTO_PRESET);
    assert(pn_settings_ui_event(&sui, PN_SETUI_MOTTO_EDIT, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 800, 290) == PN_SETUI_MOTTO_SAVE);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);

    assert(pn_settings_ui_event(&sui, PN_SETUI_WIFI, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui,120,260)==PN_SETUI_NET_TAB+1);
    assert(pn_settings_ui_hit(&sui,1000,266)==-1);
    assert(pn_settings_ui_hit(&sui, 1000, 210) == PN_SETUI_WIFI_SCAN);
    assert(pn_settings_ui_event(&sui, PN_SETUI_NET_TAB + 1, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);

    assert(pn_settings_ui_event(&sui, PN_SETUI_ABOUT, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_ABOUT_TAB + 1, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);

    assert(pn_settings_ui_event(&sui, PN_SETUI_GLOBAL_STYLE, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui,130,250)==PN_SETUI_GSTYLE_TAB+1);
    assert(pn_settings_ui_hit(&sui,130,390)==PN_SETUI_GSTYLE_PREVIEW);
    assert(pn_settings_ui_hit(&sui,130,580)==-1);
    assert(pn_settings_ui_hit(&sui,846,44)==-1);
    assert(pn_settings_ui_hit(&sui,1080,86)==PN_SETUI_GSTYLE_RESET);
    // 模拟全局竖排详调，跨方向读回显式零值。/ Tap global vertical steppers and reload explicit zeros in portrait.
    assert(pn_settings_ui_event(&sui, PN_SETUI_DIRECTION_V, noop_present, NULL)==PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_GSTYLE_MARGINS, noop_present, NULL)==PN_OK);
    const int taps[][2]={{260,490},{495,260},{710,260},{710,260},{580,260},{580,260},
                         {580,260},{364,260},{364,400},{364,400},{580,400},{580,400}};
    for(unsigned i=0;i<sizeof taps/sizeof *taps;i++){
        int command=pn_settings_ui_hit(&sui,taps[i][0],taps[i][1]);
        assert(command>=0 && pn_settings_ui_event(&sui,command,noop_present,NULL)==PN_OK);
    }
    pn_style_t zero;
    assert(pn_style_global_load(&state,sdir,&zero)==PN_OK && zero.vertical && zero.explicit_edges==3);
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(!pn_style_margin_top(&zero) && !pn_style_margin_bottom(&zero));
    assert(!pn_style_margin_left(&zero) && !pn_style_margin_right(&zero));
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    assert(pn_settings_ui_event(&sui,PN_SETUI_GSTYLE_MARGINS_RESET,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&sui,PN_SETUI_BACK,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&sui,PN_SETUI_DIRECTION_H,noop_present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_GSTYLE_CHAPTER, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 1000, 580) == PN_SETUI_GSTYLE_PREVIEW);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_GSTYLE_QUOTE, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 200, 610) == PN_SETUI_GSTYLE_PREVIEW);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_GSTYLE_GUIDE, noop_present, NULL) == PN_OK);
    assert(pn_settings_ui_hit(&sui, 200, 300) == PN_SETUI_GSTYLE_PREVIEW);
    assert(pn_settings_ui_hit(&sui, 640, 40) == PN_SETUI_BACK);
    assert(pn_settings_ui_event(&sui, PN_SETUI_BACK, noop_present, NULL) == PN_OK);
    pn_settings_ui_close(&sui);

    // Switch to Portrait and reload: modified gesture & tap zone MUST be 100% inherited!
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    pn_gesture_prefs_t reloaded = pn_gesture_prefs_default();
    assert(pn_settings_load_gestures(&state, sdir, &reloaded) == PN_OK);
    assert(reloaded.slots[PN_GSLOT_RIGHT_EDGE_IN] == PN_GACT_LOCK);
    assert(reloaded.tap_zone == PN_TAP_ZONE_THREE_COL);

    // Also verify pn_transfer_view, pn_online_ui, pn_chapter_gallery & pn_style_font_picker in landscape
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    pn_transfer_view_t tv = {.phase = PN_TVIEW_READY, .station = true, .ssid = "HomeWiFi", .address = "http://192.168.1.9/"};
    assert(pn_transfer_view_render(&tv, font, &frame) == PN_OK);
    assert(pn_transfer_view_hit(&tv, 800, 590) == PN_TRANSFER_VIEW_STOP);
    pn_online_catalog_t ocat = {.cat_count = 7, .source_label = "测试库"};
    for (unsigned i = 0; i < 7; i++) {
        snprintf(ocat.categories[i].title, sizeof ocat.categories[i].title, "分类%u", i);
        ocat.categories[i].kind = (pn_upload_kind_t)i;
    }
    pn_online_view_t ov = {.screen = PN_ONLINE_SCREEN_CATEGORIES, .catalog = &ocat};
    assert(pn_online_ui_render(font, &frame, &ov) == PN_OK);
    assert(pn_online_ui_hit(&ov, 200, 220) == PN_ONLINE_CMD_CAT_BASE + 0);
    assert(pn_online_ui_hit(&ov, 800, 220) == PN_ONLINE_CMD_CAT_BASE + 4);
    assert(pn_chapter_gallery(font, &frame, &st_clean, 0) == PN_OK);
    assert(pn_chapter_gallery_hit(100, 200, 0) >= 0);

    pn_free(px);
    printf("  [OK] Landscape top-bar margin sync, 9 gestures + 7 tap zones + PNGS inheritance, and all settings/transfer/online views\n");
}

static int right_half_focus_hit(void *ctx, int x, int y) {
    (void)ctx;
    if (x >= 40 && x < 240 && y >= 140 && y < 220) return 101;
    if (x >= 800 && x < 1120 && y >= 140 && y < 220) return 202;
    if (x >= 900 && x < 1160 && y >= 480 && y < 560) return 303;
    return -1;
}

static void test_v141_batch1_fixes(pn_pool_t *pool, pn_font_t *font) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));
    pn_catalog_page_t *page = calloc(1, sizeof *page);
    assert(page != NULL);

    // P1-1: Landscape 2x2 Home respects BOTH home_rhythm modes and ALL 4 home_recent_style modes
    pn_shelf_options_t opt = {
        .home = true,
        .home_rhythm = PN_HOME_RHYTHM_WEEK,
        .home_recent_style = PN_HOME_RECENT_LIST,
        .reading = {.dated = true, .weekday = 3, .week_ms = {1800000u, 900000u, 3600000u, 1200000u, 0, 0, 0}},
        .reading_month = {.month = 12, .days = 31, .today = 14, .first_weekday = 1, .day_ms = {600000u, 1800000u, 3600000u}},
    };
    assert(pn_shelf_capacity(&opt) == 3u);
    make_catalog_page(page, 3, 0, 9);
    assert(pn_shelf_render_ex(page, font, &frame, 1, false, true, NULL, &opt) == PN_OK);
    // Capture top-right rhythm card pixel hash for WEEK vs MONTH
    uint32_t week_sig = 0;
    for (int y = 166; y < 322; y++) for (int x = 636; x < 1170; x++) week_sig = week_sig * 31u + pn_frame_get(&frame, x, y);
    assert(pn_shelf_hit_ex(page, 900, 220, &opt) == PN_SHELF_READING_STATS);
    assert(pn_shelf_hit_ex(page, 800, 410, &opt) == 0);
    assert(pn_shelf_hit_ex(page, 800, 474, &opt) == 1);
    assert(pn_shelf_hit_ex(page, 800, 538, &opt) == 2);
    assert(pn_shelf_hit_ex(page, 1146, 364, &opt) == PN_SHELF_NEXT);
    assert(pn_shelf_hit_ex(page, 1022, 364, &opt) == -1);
    page->index = 3; page->more = false;
    assert(pn_shelf_hit_ex(page, 1022, 364, &opt) == PN_SHELF_PREVIOUS);
    assert(pn_shelf_hit_ex(page, 1146, 364, &opt) == -1);

    // Switch rhythm to MONTH and verify distinct top-right rendering
    opt.home_rhythm = PN_HOME_RHYTHM_MONTH;
    make_catalog_page(page, 3, 0, 9);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &opt) == PN_OK);
    uint32_t month_sig = 0;
    for (int y = 166; y < 322; y++) for (int x = 636; x < 1170; x++) month_sig = month_sig * 31u + pn_frame_get(&frame, x, y);
    assert(month_sig != week_sig);

    // COVERS (4/page)
    opt.home_recent_style = PN_HOME_RECENT_COVERS;
    assert(pn_shelf_capacity(&opt) == 4u);
    make_catalog_page(page, 4, 0, 10);
    assert(pn_shelf_render_ex(page, font, &frame, 2, false, true, NULL, &opt) == PN_OK);
    for (int i = 0; i < 4; i++) assert(pn_shelf_hit_ex(page, 640 + i * 134 + 60, 460, &opt) == i);
    assert(pn_shelf_hit_ex(page, 1146, 364, &opt) == PN_SHELF_NEXT);

    // MINIMAL (4/page)
    opt.home_recent_style = PN_HOME_RECENT_MINIMAL;
    assert(pn_shelf_capacity(&opt) == 4u);
    make_catalog_page(page, 4, 0, 10);
    assert(pn_shelf_render_ex(page, font, &frame, 0, false, true, NULL, &opt) == PN_OK);
    for (int i = 0; i < 4; i++) assert(pn_shelf_hit_ex(page, 760, 392 + i * 48 + 20, &opt) == i);

    // SPINES (8/page)
    opt.home_recent_style = PN_HOME_RECENT_SPINES;
    assert(pn_shelf_capacity(&opt) == PN_SPINES_PER_ROW);

    // P1-4: Three-key focus scanner reaches right half (x >= 684) in landscape
    pn_focus_t focus = {0};
    pn_focus_scan(&focus, right_half_focus_hit, NULL, NULL, 0);
    assert(focus.count == 3u);
    assert(focus.items[0].code == 101);
    assert(focus.items[1].code == 202 && focus.items[1].x >= 798);
    assert(focus.items[2].code == 303 && focus.items[2].x >= 898);

    // P1-5: Touch feedback idle settle handles landscape right-half and bottom clamping to 684
    pn_feedback_idle_t idle = {0};
    pn_feedback_idle_note(&idle, (pn_feedback_box_t){900, 644, 240, 36}, 1000u);
    assert(idle.pending);
    pn_feedback_idle_plan_t fplan = {0};
    assert(pn_feedback_idle_plan(&idle, 1000u + PN_FEEDBACK_IDLE_MS, false, &fplan) == PN_OK);
    assert(fplan.area.x == 0 && fplan.area.width == 1216 && fplan.area.y == 640 && fplan.area.y + fplan.area.height == 684);
    pn_feedback_idle_receipt(&idle, fplan, PN_OK, 2000u);
    assert(!idle.pending && idle.completed == 1u);

    // P1-7: Landscape library Recent tab has NO ghost hotzone at A-Z / Sort / Folder
    pn_shelf_options_t rec = {.home = false, .recent = true, .folder_label = "全部", .favorites_tab = true, .entertainment_tab = true, .search = true, .layout_toggle = true};
    make_catalog_page(page, 4, 0, 4);
    assert(pn_shelf_hit_ex(page, 418, 82, &rec) == PN_SHELF_TAB_FAVORITES);
    assert(pn_shelf_hit_ex(page, 524, 82, &rec) == -1);
    assert(pn_shelf_hit_ex(page, 620, 82, &rec) == -1);
    assert(pn_shelf_hit_ex(page, 710, 82, &rec) == -1);
    assert(pn_shelf_hit_ex(page, 820, 82, &rec) == -1);
    assert(pn_shelf_hit_ex(page, 910, 82, &rec) == -1);

    // P1-8: List empty state Import button & wooden-spine last-page Import pill are both tappable
    pn_shelf_options_t list_empty = {.home = false, .list_mode = true, .import_tile = true};
    make_catalog_page(page, 0, 0, 0);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &list_empty) == PN_OK);
    assert(pn_shelf_hit_ex(page, 608, 420, &list_empty) == PN_SHELF_IMPORT);

    pn_shelf_options_t spine_last = {.home = false, .style = PN_SHELF_SPINES, .import_tile = true};
    make_catalog_page(page, 6, 0, 6);
    pn_shelf_prepare_spines(page, NULL, 7u);
    assert(pn_shelf_render_ex(page, font, &frame, -1, false, true, NULL, &spine_last) == PN_OK);
    assert(pn_shelf_hit_ex(page, 96, 576, &spine_last) == PN_SHELF_IMPORT);

    pn_free(px);
    free(page);
    printf("  [OK] v1.4.1 Batch 1 fixes (2x2 Home 2+4 styles, focus right-half, idle settle clamp, Recent ghost hit, Import buttons)\n");
}

static void test_v141_batch2_popups(pn_pool_t *pool, pn_font_t *font, const char *tmp) {
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    uint8_t *px = pn_alloc_tagged(pool, PN_MEM_FRAME, 608u * 684u);
    assert(px != NULL);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, 608u * 684u, 1216, 684));

    // P0-2: pn_book_actions landscape 1216x684 sheet & delete confirmation
    pn_book_actions_t ba = {
        .item = {.name = "QingYuNian.epub", .path = "/sdcard/piconano/books/QingYuNian.epub", .size = 4u * 1024u * 1024u, .format = PN_BOOK_EPUB, .identified = true, .progress = 3400u},
        .title = "庆余年", .author = "猫腻",
        .favorites_known = true, .favorite = false,
        .read_marks_known = true, .read_done = false,
    };
    assert(pn_book_actions_render(&ba, font, &frame) == PN_OK);
    assert(pn_book_actions_hit(&ba, 50, 50) == PN_BA_CANCEL);
    assert(pn_book_actions_hit(&ba, 1150, 340) == PN_BA_CANCEL);
    assert(pn_book_actions_hit(&ba, 600, 320) == PN_BA_OPEN);
    assert(pn_book_actions_hit(&ba, 400, 410) == PN_BA_FAVORITE);
    assert(pn_book_actions_hit(&ba, 760, 410) == PN_BA_MARK_READ);
    assert(pn_book_actions_hit(&ba, 400, 496) == PN_BA_DELETE);
    assert(pn_book_actions_hit(&ba, 760, 496) == PN_BA_HISTORY);
    ba.confirming = true;
    assert(pn_book_actions_render(&ba, font, &frame) == PN_OK);
    assert(pn_book_actions_hit(&ba, 400, 560) == PN_BA_CANCEL);
    assert(pn_book_actions_hit(&ba, 760, 560) == PN_BA_CONFIRM);
    assert(pn_book_actions_hit(&ba, 80, 46) == PN_BA_CANCEL);
    ba.deleting = true;
    assert(pn_book_actions_render(&ba, font, &frame) == PN_OK);
    assert(pn_book_actions_hit(&ba, 400, 560) == -1);

    // P0-3: pn_excerpts_ui landscape 1216x684 (LIST, SEARCH, DETAIL, DELETE)
    char ex_state[320];
    snprintf(ex_state, sizeof ex_state, "%s/excerpts_state", tmp);
    assert(mkdir(ex_state, 0700) == 0);
    pn_media_t media;
    pn_media_init(&media);
    assert(pn_media_attach(&media, 1) == PN_OK);
    pn_media_lease_t wlease = {0};
    assert(pn_media_acquire(&media, PN_MEDIA_WRITE, &wlease) == PN_OK);
    pn_book_id_t book_id = {0};
    book_id.sha256[0] = 0xAB;
    pn_highlights_t store = {0};
    assert(pn_highlights_init(&store, &media, &wlease, ex_state, &book_id) == PN_OK);
    pn_highlight_t hl = {.book = book_id, .is_epub = true, .start = 1, .end = 20, .path = "Text/ch1.xhtml", .text = "世界很大，庆余年横屏摘录测试句子。"};
    hl.text_hash = pn_highlight_text_hash(hl.text);
    bool added = false;
    uint64_t hl_id = 0;
    assert(pn_highlights_toggle(&store, &hl, &added, &hl_id) == PN_OK && added);
    assert(pn_media_release(&media, &wlease) == PN_OK);

    pn_recent_snapshot_t *recent = calloc(1, sizeof *recent);
    assert(recent != NULL);
    recent->count = 1;
    recent->items[0].book = book_id;
    snprintf(recent->items[0].path, sizeof recent->items[0].path, "/sdcard/piconano/books/庆余年.epub");

    pn_excerpts_ui_t exui = {0};
    assert(pn_excerpts_ui_open(&exui, pool, &media, ex_state, recent) == PN_OK);
    assert(exui.mode == PN_EXUI_LIST && pn_excerpts_ui_total_count(&exui) == 1u);
    assert(pn_excerpts_ui_render(&exui, font, &frame) == PN_OK);
    assert(pn_excerpts_ui_hit(&exui, 846, 45) == PN_EXUI_OPEN_SEARCH);
    assert(pn_excerpts_ui_hit(&exui, 200, 220) == PN_EXUI_ROW_BASE);

    assert(pn_excerpts_ui_event(&exui, PN_EXUI_OPEN_SEARCH) == PN_OK && exui.mode == PN_EXUI_SEARCH);
    assert(pn_excerpts_ui_render(&exui, font, &frame) == PN_OK);
    assert(pn_excerpts_ui_hit(&exui, 860, 210) == PN_EXUI_SEARCH_CLEAR);
    assert(pn_excerpts_ui_hit(&exui, 1080, 210) == PN_EXUI_SEARCH_GO);
    assert(pn_excerpts_ui_hit(&exui, 100, 420) >= PN_EXUI_KB_BASE);
    assert(pn_excerpts_ui_event(&exui, PN_EXUI_BACK) == PN_OK && exui.mode == PN_EXUI_LIST);

    assert(pn_excerpts_ui_event(&exui, PN_EXUI_ROW_BASE) == PN_OK && exui.mode == PN_EXUI_DETAIL);
    assert(pn_excerpts_ui_render(&exui, font, &frame) == PN_OK);
    assert(pn_excerpts_ui_hit(&exui, 950, 220) == PN_EXUI_JUMP);
    assert(pn_excerpts_ui_hit(&exui, 950, 330) == PN_EXUI_SET_MOTTO);
    assert(pn_excerpts_ui_hit(&exui, 950, 430) == PN_EXUI_REMOVE);

    assert(pn_excerpts_ui_event(&exui, PN_EXUI_REMOVE) == PN_OK && exui.mode == PN_EXUI_DELETE);
    assert(pn_excerpts_ui_render(&exui, font, &frame) == PN_OK);
    assert(pn_excerpts_ui_hit(&exui, 400, 550) == PN_EXUI_CANCEL);
    assert(pn_excerpts_ui_hit(&exui, 800, 550) == PN_EXUI_CONFIRM);
    pn_excerpts_ui_close(&exui);
    free(recent);

    // P0-4: pn_file_manager landscape 1216x684 (all 8 views)
    pn_file_manager_t *fm = calloc(1, sizeof *fm);
    assert(fm != NULL);
    pn_file_manager_init(fm, tmp, "存储卡 32 GB");
    fm->root_counts[0] = 5;
    fm->view = PN_FM_VIEW_ROOT;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 200, 210) == PN_FM_CAT_BASE + 0);
    assert(pn_file_manager_hit(fm, 800, 210) == PN_FM_CAT_BASE + 4);
    assert(pn_file_manager_hit(fm, 800, 176 + 3 * 98 + 40) == PN_FM_EXT_OPEN);

    fm->category = PN_FM_CAT_BOOKS;
    fm->count = 7; fm->total = 12; fm->page = 0;
    for (size_t i = 0; i < fm->count; i++) {
        snprintf(fm->items[i].name, sizeof fm->items[i].name, "book_%zu.epub", i);
        fm->items[i].size = 2048u; fm->items[i].readable_book = true;
    }
    fm->view = PN_FM_VIEW_LIST;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 200, 200) == PN_FM_ITEM_BASE + 0);
    assert(pn_file_manager_hit(fm, 800, 200) == PN_FM_ITEM_BASE + 5);
    assert(pn_file_manager_hit(fm, 1080, 620) == PN_FM_NEXT);

    fm->selected = fm->items[0];
    fm->view = PN_FM_VIEW_ACTIONS;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 50, 50) == PN_FM_ACT_CANCEL);
    assert(pn_file_manager_hit(fm, 600, 280) == PN_FM_ACT_OPEN);
    assert(pn_file_manager_hit(fm, 400, 370) == PN_FM_ACT_MOVE);
    assert(pn_file_manager_hit(fm, 760, 370) == PN_FM_ACT_RENAME);
    assert(pn_file_manager_hit(fm, 400, 460) == PN_FM_ACT_DELETE);
    assert(pn_file_manager_hit(fm, 760, 460) == PN_FM_ACT_CANCEL);

    fm->move_count = 3; fm->move_total = 3;
    strcpy(fm->move_targets[0], ""); strcpy(fm->move_targets[1], "小说"); strcpy(fm->move_targets[2], "历史");
    fm->view = PN_FM_VIEW_MOVE;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 200, 174 + 78 + 30) == PN_FM_MOVE_BASE + 1);

    fm->view = PN_FM_VIEW_MKDIR;
    strcpy(fm->input, "科幻");
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 860, 180) == PN_FM_MKDIR_CLEAR);
    assert(pn_file_manager_hit(fm, 1080, 180) == PN_FM_MKDIR_COMMIT);
    assert(pn_file_manager_hit(fm, 100, 260) == PN_FM_PRESET_BASE + 0);
    assert(pn_file_manager_hit(fm, 100, 420) >= PN_FM_KB_BASE || pn_file_manager_hit(fm, 100, 420) == PN_FM_KB_SHIFT);

    fm->view = PN_FM_VIEW_CONFIRM;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 400, 560) == PN_FM_CONFIRM_CANCEL);
    assert(pn_file_manager_hit(fm, 760, 560) == PN_FM_CONFIRM_DELETE);

    fm->view = PN_FM_VIEW_EXT_LIST;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 100, 168) == PN_FM_EXT_CAT_BASE + 0);
    assert(pn_file_manager_hit(fm, 1080, 168) == PN_FM_EXT_CAT_BASE + 5);
    assert(pn_file_manager_hit(fm, 980, 400) == PN_FM_EXT_BROWSE);

    fm->browse_count = 2; fm->browse_total = 2;
    strcpy(fm->browse_items[0], "BooksExtra"); strcpy(fm->browse_items[1], "FontsExtra");
    strcpy(fm->browse_rel, "BooksExtra");
    fm->view = PN_FM_VIEW_EXT_BROWSE;
    assert(pn_file_manager_render(fm, font, &frame) == PN_OK);
    assert(pn_file_manager_hit(fm, 200, 200) == PN_FM_BROWSE_BASE + 0);
    assert(pn_file_manager_hit(fm, 600, 536) == PN_FM_EXT_PICK);
    free(fm);

    // P0-5: pn_dict_ui landscape 1216x684 (RESULT, SEARCH, PICKER)
    pn_dict_ui_t dui = {0};
    const char cands[2][PN_DICT_WORD_MAX] = {"world", "hello"};
    pn_dict_ui_options_t dopt = {.page_frame = &frame};
    assert(pn_dict_ui_open_ex(&dui, pool, NULL, NULL, NULL, cands, 2, false, &dopt, NULL, NULL) == PN_OK);
    assert(dui.mode == PN_DUI_RESULT);
    assert(pn_dict_ui_render(&dui, font, NULL, &frame) == PN_OK);
    assert(pn_dict_ui_hit(&dui, 40, 40) == PN_DUI_DISMISS);
    assert(pn_dict_ui_hit(&dui, 168 + 880 - 38, 72 + 34) == PN_DUI_BACK);
    assert(pn_dict_ui_hit(&dui, 168 + 880 - 92, 72 + 34) == PN_DUI_OPEN_SEARCH);
    assert(pn_dict_ui_hit(&dui, 168 + 100, 72 + 92) == PN_DUI_CAND_BASE + 0);
    assert(pn_dict_ui_hit(&dui, 168 + 600, 72 + 92) == PN_DUI_CAND_BASE + 1);

    assert(pn_dict_ui_event(&dui, PN_DUI_OPEN_SEARCH, 10, NULL, NULL) == PN_OK && dui.mode == PN_DUI_SEARCH);
    assert(pn_dict_ui_render(&dui, font, NULL, &frame) == PN_OK);
    assert(pn_dict_ui_hit(&dui, 860, 210) == PN_DUI_SEARCH_CLEAR);
    assert(pn_dict_ui_hit(&dui, 1080, 210) == PN_DUI_SEARCH_GO);
    assert(pn_dict_ui_hit(&dui, 100, 420) >= PN_DUI_KB_BASE);
    pn_dict_ui_close(&dui);

    assert(pn_media_detach(&media) == PN_OK);
    pn_free(px);
    printf("  [OK] v1.4.1 Batch 2 popups in 1216x684 (book_actions, excerpts_ui, file_manager, dict_ui)\n");
}

// 按真实正文区核对翻页尺寸，零边距不扣减字形缓冲或覆盖状态栏。
// Check pagination against the usable body without a glyph reserve or overlap with visible bars.
static void test_zero_body_edges(void) {
    const pn_orientation_t orientations[]={PN_ORIENT_PORTRAIT,PN_ORIENT_LANDSCAPE_R,PN_ORIENT_LANDSCAPE_L};
    pn_status_bar_prefs_t saved=pn_status_bar_active();
    pn_landscape_prefs_t previous=pn_landscape_prefs_active();
    for(unsigned oi=0;oi<3;oi++){
        pn_ui_set_orientation(orientations[oi]);
        for(unsigned columns=0;columns<=(oi!=0);columns++){
            pn_landscape_prefs_t lp=pn_landscape_prefs_default();
            lp.columns=columns;
            lp.margin_top=20;
            lp.margin_bottom=40;
            pn_landscape_prefs_set_active(&lp);
            for(unsigned vertical=0;vertical<2;vertical++){
                pn_style_t s=pn_style_default(44);
                s.vertical=vertical;
                s.margin_top=20;
                s.margin_bottom=40;
                s.bg_margin_top=-4;
                assert(pn_style_adjust_margin(&s,1,-2) && pn_style_margin_bottom(&s)==38);
                assert(pn_style_adjust_margin(&s,1,-10) && pn_style_margin_bottom(&s)==28);
                assert(pn_style_adjust_margin(&s,1,-20) && pn_style_margin_bottom(&s)==8);
                assert(pn_style_adjust_margin(&s,1,-20) && pn_style_margin_bottom(&s)==0);
                assert(pn_style_margin_top(&s)==20 && pn_style_adjust_margin(&s,0,-20));
                assert(pn_style_adjust_margin(&s,2,-20) && pn_style_adjust_margin(&s,2,-20));
                assert(pn_style_margin_right(&s)==32);
                assert(pn_style_adjust_margin(&s,3,-20) && pn_style_adjust_margin(&s,3,-20));
                for(unsigned edge=0;edge<4;edge++)assert(!pn_style_adjust_margin(&s,edge,-2));
                assert(pn_style_validate(&s)==PN_OK && s.bg_margin_top==-4);
                for(unsigned mode=0;mode<5;mode++){
                    pn_status_bar_prefs_t sb=pn_status_bar_prefs_default();
                    sb.enabled=1;
                    sb.position=mode<4?mode:PN_SBAR_POS_DUAL;
                    sb.margin_px=sb.bottom_margin_px=0;
                    pn_status_bar_set_active(&sb);
                    s.hide_bars=mode==4;
                    pn_viewport_plan_t p;
                    pn_viewport_plan_build(&s,&p);
                    int top,bottom;
                    pn_status_bar_insets(s.hide_bars || pn_style_uses_side_rails(&s),&top,&bottom);
                    pn_reading_rails_t rails=pn_reading_rails(&s,sb);
                    assert(p.pane_count==columns+1 && p.body.y==top && p.body.x==rails.left);
                    assert(p.body.h==pn_ui_height()-top-bottom && p.body.w==pn_ui_width()-rails.left-rails.right);
                    if(oi && mode==PN_SBAR_POS_BOTTOM)assert(p.body.h==632 && p.body.y==0);
                    assert(pn_flow_inline(&s)==(vertical?p.body.h:p.panes[0].w));
                    assert(pn_flow_block(&s)==(vertical?p.panes[0].w:p.body.h));
                }
            }
        }
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    pn_status_bar_set_active(&saved);
    pn_landscape_prefs_set_active(&previous);
}

int main(void) {
    test_zero_body_edges();
    char tmp[] = "/tmp/pn_land_p2_XXXXXX";
    assert(mkdtemp(tmp) != NULL);

    pn_pool_t pool;
    assert(pn_pool_init(&pool, 6u * 1024u * 1024u, NULL, NULL, NULL) == 0);
    pn_text_source_t fsrc = pn_font_builtin_source();
    pn_font_t font = {0};
    assert(pn_font_open(&font, &pool, &fsrc, 28) == PN_OK);
    pn_w_font_scope_t scope = {0};
    assert(pn_w_font_scope_begin(&scope, &pool, NULL) == PN_OK);

    test_home_recent_pages();
    test_landscape_home_2x2(&pool, &font);
    test_left_hand_180_full_pipeline(&pool, tmp);
    test_pnlp_16_slot_orientation_and_clamp(&pool, &font, tmp);
    test_landscape_bookshelf_modes(&pool, &font);
    test_postcard_bookmark_lock_and_ripple(&pool, &font);
    test_landscape_phase2_polish_and_bg(&pool, &font);
    test_landscape_gestures_topbar_and_all_settings(&pool, &font, tmp);
    test_v141_batch1_fixes(&pool, &font);
    test_v141_batch2_popups(&pool, &font, tmp);

    pn_w_font_scope_end(&scope);
    pn_font_close(&font);
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pool.live == 0);
    printf("test_landscape_phase2: ALL PASSED (live=%zu)\n", pool.live);
    return 0;
}
