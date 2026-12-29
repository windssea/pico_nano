/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：横屏模式 Phase 1 综合单元测试（压缩资源、三向触控/三键、device_frame 0°/180°/270°、配置持久化、四组合排版与冷回翻、缓存键隔离）。
 * English: Landscape Phase 1 comprehensive unit tests (compressed resources, 3-way touch/key mapping, device_frame 0°/180°/270°, hybrid config persistence, 4-combo pagination & cold back-turn, cache key isolation).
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
#include "pn_font.h"
#include "pn_font_chain.h"
#include "pn_frame.h"
#include "pn_journal.h"
#include "pn_key.h"
#include "pn_klotski.h"
#include "pn_landscape_prefs.h"
#include "pn_storage.h"
#include "pn_nonogram.h"
#include "pn_orientation.h"
#include "pn_page_index.h"
#include "pn_reader_app.h"
#include "pn_reader_input.h"
#include "pn_resume.h"
#include "pn_sokoban.h"
#include "pn_style.h"
#include "pn_sudoku.h"
#include "pn_tsumego.h"
#include "pn_viewport.h"
#include "pn_wallpaper.h"
#include "pn_xiangqi.h"

_Static_assert(PN_JOURNAL_PAYLOAD_MAX == 320u, "PN_JOURNAL_PAYLOAD_MAX must stay 320 B");

static int present_count = 0;
static pn_frame_t last_frame = {0};
static pn_status_t stub_present(void *ctx, const pn_frame_t *frame, pn_refresh_t profile) {
    (void)ctx;
    (void)profile;
    assert(frame && frame->pixels);
    assert(frame->width == pn_ui_width() && frame->height == pn_ui_height());
    present_count++;
    last_frame = *frame;
    return PN_OK;
}

static void test_compressed_banks_and_font(const char *tmp) {
    pn_pool_t pool;
    assert(pn_pool_init(&pool, 6u * 1024u * 1024u, NULL, NULL, NULL) == 0);
    // 1. HarmonyOS_Sans_Regular.ttf block-deflate font
    pn_text_source_t src = pn_font_builtin_source();
    pn_font_t font = {0};
    assert(pn_font_open(&font, &pool, &src, 28) == PN_OK);
    int32_t adv = 0;
    assert(pn_font_advance(&font, 0x4E2Du /* 中 */, &adv) == PN_OK && adv > 0);
    assert(pn_font_advance(&font, 'A', &adv) == PN_OK && adv > 0);
    pn_font_close(&font);

    // 2. Deflate-9 game banks (Sudoku 400 + Sokoban + Nonogram + Xiangqi + Klotski + Tsumego)
    pn_media_t media;
    pn_media_init(&media);
    assert(pn_media_attach(&media, 1) == PN_OK);
    pn_sudoku_t sk = {0};
    assert(pn_sudoku_open(&sk, &pool, &media, tmp, NULL, 0, 100) == PN_OK);
    assert(pn_sudoku_event(&sk, PN_SU_START, 200) == PN_OK);
    for (int step = 0; step < 500 && pn_sudoku_pending(&sk); step++) {
        (void)pn_sudoku_tick(&sk, 210u + (uint64_t)step * 10u);
    }
    assert(pn_sudoku_screen(&sk) == PN_SU_PLAY && pn_sudoku_state(&sk) != NULL);
    pn_sudoku_close(&sk);

    pn_so_level_t sb = {0};
    assert(pn_sokoban_level(0, &sb) == PN_OK && sb.width > 0);
    pn_no_puzzle_t ng = {0};
    assert(pn_nonogram_puzzle(0, &ng) == PN_OK && ng.width > 0);
    pn_xq_level_t xq = {0};
    assert(pn_xiangqi_level(0, &xq) == PN_OK && xq.piece_count > 0);
    pn_kl_level_t kl = {0};
    assert(pn_klotski_level(0, &kl) == PN_OK && kl.piece_count > 0);
    pn_tg_level_t ts = {0};
    assert(pn_tsumego_level(0, &ts) == PN_OK && ts.node_count > 0);

    assert(pool.live == 0);
}

static void test_touch_and_key_mapping(void) {
    int lx = 0, ly = 0;
    // Portrait passthrough
    pn_orient_map_touch(PN_ORIENT_PORTRAIT, 123, 456, &lx, &ly);
    assert(lx == 123 && ly == 456);

    // Right-hand landscape (1216x684): lx = ty, ly = 683 - tx
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_R, 0, 0, &lx, &ly);
    assert(lx == 0 && ly == 683);
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_R, 683, 1215, &lx, &ly);
    assert(lx == 1215 && ly == 0);
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_R, 100, 500, &lx, &ly);
    assert(lx == 500 && ly == 583);

    // Left-hand landscape (1216x684, 180 deg): lx = 1215 - ty, ly = tx
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_L, 0, 0, &lx, &ly);
    assert(lx == 1215 && ly == 0);
    pn_orient_map_touch(PN_ORIENT_LANDSCAPE_L, 683, 1215, &lx, &ly);
    assert(lx == 0 && ly == 683);

    // 3-key mapping: Right-hand landscape default -> KEY_3 (top) = PREV (KEY_1 logical), KEY_2 = KEY_2, KEY_1 (bottom) = NEXT (KEY_3 logical)
    assert(pn_orient_map_key(PN_ORIENT_PORTRAIT, PN_KEY_1) == PN_KEY_1);
    assert(pn_orient_map_key(PN_ORIENT_PORTRAIT, PN_KEY_2) == PN_KEY_2);
    assert(pn_orient_map_key(PN_ORIENT_PORTRAIT, PN_KEY_3) == PN_KEY_3);

    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_R, PN_KEY_3) == PN_KEY_1);
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_R, PN_KEY_2) == PN_KEY_2);
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_R, PN_KEY_1) == PN_KEY_3);

    // Left-hand landscape symmetric: KEY_1 (top) = PREV (KEY_1), KEY_3 (bottom) = NEXT (KEY_3)
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_L, PN_KEY_1) == PN_KEY_1);
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_L, PN_KEY_2) == PN_KEY_2);
    assert(pn_orient_map_key(PN_ORIENT_LANDSCAPE_L, PN_KEY_3) == PN_KEY_3);
}

static void test_device_frame_three_orientations(void) {
    const size_t bytes = 684u * 1216u / 2u;
    uint8_t *src_px = malloc(bytes);
    uint8_t *board = malloc(bytes);
    uint8_t *back = malloc(bytes);
    uint8_t *out_px = malloc(bytes);
    assert(src_px && board && back && out_px);

    const pn_orientation_t orients[3] = {PN_ORIENT_PORTRAIT, PN_ORIENT_LANDSCAPE_R, PN_ORIENT_LANDSCAPE_L};
    for (unsigned oi = 0; oi < 3u; oi++) {
        pn_orientation_t o = orients[oi];
        int w = (o == PN_ORIENT_PORTRAIT) ? 684 : 1216;
        int h = (o == PN_ORIENT_PORTRAIT) ? 1216 : 684;
        pn_frame_t src = {0}, restored = {0};
        assert(pn_frame_bind(&src, src_px, bytes, w, h));
        assert(pn_frame_bind(&restored, out_px, bytes, w, h));
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                uint8_t v = (uint8_t)((x * 5 + y * 11 + (int)oi * 3) & 15);
                pn_frame_pixel(&src, x, y, v);
            }
        }
        memset(board, 0xAA, bytes);
        assert(pn_device_frame_copy_orient(o, &src, board, bytes) == PN_OK);
        if (o == PN_ORIENT_LANDSCAPE_R) {
            // 0° fast path must be exact memcpy
            assert(memcmp(board, src_px, bytes) == 0);
        }
        memset(out_px, 0x55, bytes);
        assert(pn_device_frame_restore_orient(o, board, bytes, &restored) == PN_OK);
        assert(memcmp(src_px, out_px, bytes) == 0);

        // Dirty mask + extract + patch round-trip
        memcpy(back, board, bytes);
        pn_feedback_box_t box = {64, 64, 96, 64};
        uint8_t patch_px[96 * 64 / 2];
        pn_frame_t patch = {0}, extracted = {0};
        uint8_t ext_px[96 * 64 / 2];
        assert(pn_frame_bind(&patch, patch_px, sizeof patch_px, box.width, box.height));
        assert(pn_frame_bind(&extracted, ext_px, sizeof ext_px, box.width, box.height));
        pn_frame_clear(&patch, 3);
        assert(pn_device_frame_patch_orient(o, &patch, box, board, bytes) == PN_OK);
        assert(pn_device_frame_extract_orient(o, board, bytes, box, &extracted) == PN_OK);
        assert(memcmp(patch_px, ext_px, sizeof patch_px) == 0);

        pn_device_box_t dirty = {0};
        uint8_t mask[PN_DEVICE_ROW_MASK_BYTES] = {0};
        assert(pn_device_frame_dirty_mask_orient(o, board, back, bytes, 0, &dirty, mask, sizeof mask) == PN_OK);
        assert(dirty.width > 0 && dirty.height > 0);
        assert(dirty.x <= box.x && dirty.y <= box.y);
        assert(dirty.x + dirty.width >= box.x + box.width);
        assert(dirty.y + dirty.height >= box.y + box.height);
    }

    free(src_px);
    free(board);
    free(back);
    free(out_px);
}

static void test_hybrid_config_and_wallpaper_mismatch(const char *tmp) {
    pn_media_t media;
    pn_media_init(&media);
    assert(pn_media_attach(&media, 1) == PN_OK);

    // 1. display_orient.{a,b} (PNDO)
    pn_orientation_t o = PN_ORIENT_PORTRAIT;
    assert(pn_display_orient_load_dir(&media, tmp, &o) == PN_EMPTY);
    assert(pn_display_orient_save_dir(&media, tmp, PN_ORIENT_LANDSCAPE_R) == PN_OK);
    assert(pn_display_orient_load_dir(&media, tmp, &o) == PN_OK && o == PN_ORIENT_LANDSCAPE_R);

    // 2. landscape_prefs.{a,b} (PNLS)
    pn_landscape_prefs_t lp = pn_landscape_prefs_default();
    assert(lp.divider_style == PN_LAND_DIVIDER_THIN && lp.gutter_px == PN_LAND_GUTTER_DEFAULT);
    assert(pn_landscape_prefs_load_dir(&media, tmp, &lp) == PN_EMPTY);
    lp.columns = PN_LAND_COL_SINGLE;
    lp.divider_style = PN_LAND_DIVIDER_NONE;
    lp.vertical_flip_turn = 0u;
    lp.shelf_columns = 6u;
    lp.margin_top = 40u;
    lp.margin_bottom = 32u;
    lp.gutter_px = 16u;
    assert(pn_landscape_prefs_validate(&lp) == PN_OK);
    lp.gutter_px = 120u;
    assert(pn_landscape_prefs_validate(&lp) == PN_OK);
    lp.gutter_px = 56u;
    assert(pn_landscape_prefs_save_dir(&media, tmp, &lp) == PN_OK);
    pn_landscape_prefs_t loaded = pn_landscape_prefs_default();
    assert(pn_landscape_prefs_load_dir(&media, tmp, &loaded) == PN_OK);
    assert(memcmp(&lp, &loaded, sizeof lp) == 0);

    // Invalid landscape prefs must be rejected
    pn_landscape_prefs_t bad = lp;
    bad.margin_top = 200u; // > PN_LAND_MARGIN_MAX (160)
    assert(pn_landscape_prefs_validate(&bad) == PN_INVALID);
    bad = lp;
    bad.gutter_px = 14u; // < PN_LAND_GUTTER_MIN (16)
    assert(pn_landscape_prefs_validate(&bad) == PN_INVALID);
    bad.gutter_px = 122u; // > PN_LAND_GUTTER_MAX (120)
    assert(pn_landscape_prefs_validate(&bad) == PN_INVALID);

    // 3. /wallpaper mismatch returns PN_STALE_JOB when switching portrait <-> landscape
    pn_media_lease_t lease = {0};
    assert(pn_media_acquire(&media, PN_MEDIA_WRITE, &lease) == PN_OK);
    char wa[256], wb[256];
    snprintf(wa, sizeof wa, "%s/lock.a", tmp);
    snprintf(wb, sizeof wb, "%s/lock.b", tmp);
    pn_wallpaper_store_t store;
    assert(pn_wallpaper_store_init(&store, &media, wa, wb) == PN_OK);
    uint8_t *px = calloc(1, PN_WALLPAPER_BYTES);
    assert(px != NULL);
    pn_frame_t pframe = {0}, lframe = {0};
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_frame_bind(&pframe, px, PN_WALLPAPER_BYTES, 684, 1216));
    pn_lock_selection_t sel = {.mode = PN_LOCK_CUSTOM};
    strcpy(sel.source, "/sd/wallpapers/test.png");
    assert(pn_wallpaper_save(&store, &lease, &sel, &pframe) == PN_OK);

    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    assert(pn_frame_bind(&lframe, px, PN_WALLPAPER_BYTES, 1216, 684));
    pn_lock_selection_t out_sel = {0};
    // Must detect portrait->landscape geometry mismatch with PN_STALE_JOB while returning selection metadata!
    assert(pn_wallpaper_load(&store, &lease, &out_sel, &lframe) == PN_STALE_JOB);
    assert(out_sel.mode == PN_LOCK_CUSTOM && strcmp(out_sel.source, "/sd/wallpapers/test.png") == 0);

    // Saving landscape bitmap must round-trip cleanly in landscape and return PN_STALE_JOB in portrait
    assert(pn_wallpaper_save(&store, &lease, &sel, &lframe) == PN_OK);
    assert(pn_wallpaper_load(&store, &lease, &out_sel, &lframe) == PN_OK);
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_wallpaper_load(&store, &lease, &out_sel, &pframe) == PN_STALE_JOB);

    free(px);
    assert(pn_media_release(&media, &lease) == PN_OK);
}

static void test_four_combo_reading_and_cache_isolation(const char *tmp) {
    // Write a multi-chapter UTF-8 TXT book large enough for >= 6 dual-column spreads
    char book_path[256], state_dir[256];
    snprintf(book_path, sizeof book_path, "%s/sample_book.txt", tmp);
    snprintf(state_dir, sizeof state_dir, "%s/state", tmp);
    assert(mkdir(state_dir, 0700) == 0);
    FILE *bf = fopen(book_path, "wb");
    assert(bf != NULL);
    for (int ch = 1; ch <= 3; ch++) {
        fprintf(bf, "第%d章 山海游记\n\n", ch);
        for (int p = 0; p < 28; p++) {
            fprintf(bf, "天地玄黄，宇宙洪荒。日月盈昃，辰宿列张。寒来暑往，秋收冬藏。第%d章第%d段测试横屏四组合排版与冷回翻验证。\n", ch, p + 1);
        }
        fprintf(bf, "\n");
    }
    assert(fclose(bf) == 0);

    // 1. Verify 6-layout page_index key isolation & portrait byte-exact preservation
    pn_pool_t pool;
    assert(pn_pool_init(&pool, 8u * 1024u * 1024u, NULL, NULL, NULL) == 0);
    pn_text_source_t fsrc = pn_font_reading_source();
    pn_font_t body_f = {0};
    assert(pn_font_open(&body_f, &pool, &fsrc, 32) == PN_OK);
    pn_font_chain_t chain = {0};
    assert(pn_font_chain_init(&chain, &pool, &body_f, NULL) == PN_OK);
    pn_book_id_t bid = {{1, 2, 3, 4}};
    pn_style_t sh = pn_style_default(32);
    pn_style_t sv = sh;
    sv.vertical = 1u;

    pn_book_id_t keys[6];
    pn_landscape_prefs_t lp = pn_landscape_prefs_default();

    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_page_index_key(&bid, &sh, &fsrc, &chain, PN_TEXT_UTF8, &keys[0]) == PN_OK);
    assert(pn_page_index_key(&bid, &sv, &fsrc, &chain, PN_TEXT_UTF8, &keys[1]) == PN_OK);

    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    lp.columns = PN_LAND_COL_SINGLE;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_page_index_key(&bid, &sh, &fsrc, &chain, PN_TEXT_UTF8, &keys[2]) == PN_OK);
    assert(pn_page_index_key(&bid, &sv, &fsrc, &chain, PN_TEXT_UTF8, &keys[3]) == PN_OK);

    lp.columns = PN_LAND_COL_DUAL;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_page_index_key(&bid, &sh, &fsrc, &chain, PN_TEXT_UTF8, &keys[4]) == PN_OK);
    assert(pn_page_index_key(&bid, &sv, &fsrc, &chain, PN_TEXT_UTF8, &keys[5]) == PN_OK);

    for (int i = 0; i < 6; i++) {
        for (int j = i + 1; j < 6; j++) {
            assert(memcmp(keys[i].sha256, keys[j].sha256, 32) != 0);
        }
    }

    // Gutter width changes must produce distinct page_index keys (zero cross-gutter page bleed)
    pn_book_id_t key_g24, key_g88;
    lp.columns = PN_LAND_COL_DUAL;
    lp.gutter_px = 24u;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_page_index_key(&bid, &sv, &fsrc, &chain, PN_TEXT_UTF8, &key_g24) == PN_OK);
    lp.gutter_px = 88u;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_page_index_key(&bid, &sv, &fsrc, &chain, PN_TEXT_UTF8, &key_g88) == PN_OK);
    assert(memcmp(key_g24.sha256, key_g88.sha256, 32) != 0);
    assert(memcmp(key_g24.sha256, keys[5].sha256, 32) != 0);
    lp.gutter_px = PN_LAND_GUTTER_DEFAULT;
    pn_landscape_prefs_set_active(&lp);

    // Verify pn_viewport_plan_build geometry across all 4 landscape combos & unified horizontal/vertical frame
    pn_viewport_plan_t plan, plan_v;
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    lp.columns = PN_LAND_COL_DUAL;
    pn_landscape_prefs_set_active(&lp);
    pn_viewport_plan_build(&sh, &plan);
    assert(plan.dual && plan.pane_count == 2u && !plan.vertical && plan.divider_style == PN_LAND_DIVIDER_THIN);
    assert(plan.panes[0].x < plan.panes[1].x); // Horizontal: left = pane 0, right = pane 1
    assert(plan.panes[0].w == plan.panes[1].w && plan.panes[0].w > 400);

    pn_viewport_plan_build(&sv, &plan_v);
    assert(plan_v.dual && plan_v.pane_count == 2u && plan_v.vertical && plan_v.divider_style == PN_LAND_DIVIDER_THIN);
    assert(plan_v.panes[0].x > plan_v.panes[1].x); // Vertical Form A: right = pane 0, left = pane 1!
    // Core principle: vertical in landscape only changes text direction; outer body frame, margins & top/bottom status bar match horizontal exactly!
    assert(!pn_style_uses_side_rails(&sv));
    assert(plan_v.body.x == plan.body.x && plan_v.body.y == plan.body.y &&
           plan_v.body.w == plan.body.w && plan_v.body.h == plan.body.h);
    assert(plan_v.gutter_w == plan.gutter_w && plan_v.panes[0].w == plan.panes[0].w);

    // 2. Test TXT 4-combo rendering, dual-column 2-pane NEXT, PREV, cold back-turn, and pane-local hit testing!
    pn_reader_app_t app = {0};
    assert(pn_reader_app_open(&app, &pool, book_path, NULL, state_dir, 32, 100) == PN_OK);
    present_count = 0;
    assert(pn_reader_app_step(&app, PN_APP_OPEN, 200, stub_present, NULL) == PN_OK);
    assert(present_count == 1 && last_frame.width == 1216 && last_frame.height == 684);

    pn_txt_progress_t p0 = {0}, p1 = {0}, p2 = {0}, p_back = {0};
    assert(pn_reader_app_progress(&app, &p0) == PN_OK);
    assert(pn_reader_app_step(&app, PN_APP_NEXT, 300, stub_present, NULL) == PN_OK);
    assert(pn_reader_app_progress(&app, &p1) == PN_OK && p1.source_offset > p0.source_offset);
    assert(pn_reader_app_step(&app, PN_APP_NEXT, 400, stub_present, NULL) == PN_OK);
    assert(pn_reader_app_progress(&app, &p2) == PN_OK && p2.source_offset > p1.source_offset);

    // Hit test word on BOTH left pane (panes[0]) and right pane (panes[1])!
    pn_viewport_plan_build(&sh, &plan);
    char words[4][PN_DICT_WORD_MAX];
    size_t wcount = 0;
    assert(pn_reader_app_word_at(&app, plan.panes[0].x + 120, plan.panes[0].y + 80, words, 4, &wcount) == PN_OK && wcount > 0);
    assert(pn_reader_app_word_at(&app, plan.panes[1].x + 120, plan.panes[1].y + 80, words, 4, &wcount) == PN_OK && wcount > 0);

    // History back-turn returns to exact p1
    assert(pn_reader_app_step(&app, PN_APP_PREVIOUS, 500, stub_present, NULL) == PN_OK);
    assert(pn_reader_app_progress(&app, &p_back) == PN_OK && p_back.source_offset == p1.source_offset);

    // Switch through all remaining 3 combinations (horiz single, vert single, vert dual Form A)
    lp.columns = PN_LAND_COL_SINGLE;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_reader_app_style_apply(&app, &sh, 600, stub_present, NULL) == PN_OK);
    assert(pn_reader_app_style_apply(&app, &sv, 700, stub_present, NULL) == PN_OK);
    lp.columns = PN_LAND_COL_DUAL;
    lp.divider_style = PN_LAND_DIVIDER_CLASSIC;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_reader_app_style_apply(&app, &sv, 800, stub_present, NULL) == PN_OK);
    assert(pn_reader_app_step(&app, PN_APP_NEXT, 900, stub_present, NULL) == PN_OK);

    // Save at p2-area and reopen cold to exercise cold 2-pane back-turn!
    assert(pn_reader_app_close(&app, 1000) == PN_OK);
    assert(pn_reader_app_open(&app, &pool, book_path, NULL, state_dir, 32, 1100) == PN_OK);
    assert(pn_reader_app_step(&app, PN_APP_OPEN, 1200, stub_present, NULL) == PN_OK);
    pn_txt_progress_t reopened = {0}, cold_prev = {0};
    assert(pn_reader_app_progress(&app, &reopened) == PN_OK && reopened.source_offset > 0);
    assert(pn_reader_app_step(&app, PN_APP_PREVIOUS, 1300, stub_present, NULL) == PN_OK);
    assert(pn_reader_app_progress(&app, &cold_prev) == PN_OK && cold_prev.source_offset < reopened.source_offset);
    assert(pn_reader_app_close(&app, 1400) == PN_OK);

    // 3. Verify vertical natural-order turn in landscape vs portrait
    pn_reader_input_t inp = {0};
    pn_reader_action_t act = PN_APP_OPEN;
    inp.config.gestures = pn_gesture_prefs_default();
    inp.config.use_gestures = true;
    inp.config.vertical_layout = true;
    // Landscape vertical + vertical_flip_turn=1 -> left tap = NEXT!
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    lp.vertical_flip_turn = 1u;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_reader_input_feed_timed(&inp, 1, 150, 340, true, 100, &act) == false);
    assert(pn_reader_input_feed_timed(&inp, 0, 150, 340, true, 150, &act) == false);
    assert(pn_reader_input_feed_timed(&inp, 0, 150, 340, true, 180, &act) == true && act == PN_APP_NEXT);
    // Turning vertical_flip_turn=0 -> left tap = PREVIOUS
    lp.vertical_flip_turn = 0u;
    pn_landscape_prefs_set_active(&lp);
    assert(pn_reader_input_feed_timed(&inp, 1, 150, 340, true, 300, &act) == false);
    assert(pn_reader_input_feed_timed(&inp, 0, 150, 340, true, 350, &act) == false);
    assert(pn_reader_input_feed_timed(&inp, 0, 150, 340, true, 380, &act) == true && act == PN_APP_PREVIOUS);
    lp.vertical_flip_turn = 1u;
    pn_landscape_prefs_set_active(&lp);

    pn_font_chain_clear(&chain);
    pn_font_close(&body_f);
    assert(pool.live == 0);
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
}

int main(void) {
    char tmpl[] = "/tmp/pn_landscape_p1_XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir != NULL);

    test_compressed_banks_and_font(dir);
    test_touch_and_key_mapping();
    test_device_frame_three_orientations();
    test_hybrid_config_and_wallpaper_mismatch(dir);
    test_four_combo_reading_and_cache_isolation(dir);

    printf("test_landscape_phase1: ALL PASSED\n");
    return 0;
}
