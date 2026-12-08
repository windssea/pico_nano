/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读缺字多层固件降级链、零宽/格式控制符静默跳过、空格与易缺标点安全降级、可选 TF 系统字库与横竖排度量绘制同源单测。
 * English: host tests for multi-layer reading fallback chain, zero-width control skipping, safe space/punctuation degradation, optional TF system font, and horizontal/vertical measure-draw parity.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_font_chain.h"
#include "pn_font_set.h"
#include "pn_layout.h"
#include "pn_storage.h"
#include "pn_page_index.h"
#include "pn_style.h"
#include "pn_style_fonts.h"
#include "pn_vertical.h"
#include "pn_widgets.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FILE *file;
    bool live;
} raw_file_t;

static pn_status_t raw_valid(void *ctx) {
    return ((raw_file_t *)ctx)->live ? PN_OK : PN_STALE_MEDIA;
}

static pn_status_t raw_read_at(void *ctx, uint64_t off, uint8_t *out, size_t cap, size_t *n) {
    raw_file_t *f = ctx;
    if (fseek(f->file, (long)off, SEEK_SET)) return PN_IO;
    *n = fread(out, 1, cap, f->file);
    return ferror(f->file) ? PN_IO : PN_OK;
}

typedef struct {
    const char *text;
    size_t len;
} str_source_t;

static pn_status_t str_read_at(void *ctx, uint64_t off, uint8_t *out, size_t cap, size_t *n) {
    str_source_t *s = ctx;
    if (off > s->len) return PN_INVALID;
    size_t take = s->len - (size_t)off;
    if (take > cap) take = cap;
    memcpy(out, s->text + off, take);
    *n = take;
    return PN_OK;
}

static bool frame_has_ink(const pn_frame_t *frame) {
    for (int y = 0; y < frame->height; y++) {
        for (int x = 0; x < frame->width; x++) {
            if (pn_frame_get(frame, x, y) != 15u) return true;
        }
    }
    return false;
}

static void save_pgm(const char *dir, const char *name, const pn_frame_t *frame) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    fprintf(fp, "P5\n%d %d\n255\n", frame->width, frame->height);
    for (int y = 0; y < frame->height; y++) {
        for (int x = 0; x < frame->width; x++) {
            uint8_t px = (uint8_t)(pn_frame_get(frame, x, y) * 17u);
            fputc(px, fp);
        }
    }
    assert(fclose(fp) == 0);
}

typedef struct {
    pn_font_chain_t *chain;
    pn_style_fonts_t *sf;
    unsigned face;
    bool vertical;
} metric_ctx_t;

static pn_status_t measure_adv(void *ctx, uint32_t cp, int32_t *out) {
    metric_ctx_t *m = ctx;
    if (pn_font_codepoint_ignored(cp)) {
        *out = 0;
        return PN_OK;
    }
    if (m->vertical && pn_vertical_full_cell(cp)) {
        *out = m->chain->primary->pixels * 64;
        return PN_OK;
    }
    pn_font_choice_t choice = {0};
    pn_status_t s = pn_style_fonts_choose(m->sf, 2u, m->chain, m->face, cp, &choice);
    if (s == PN_EMPTY) {
        // 真缺字使用主字体方框宽度（与阅读器主路径一致）。/ True missing glyph box width matches reader body path.
        *out = m->chain->primary->pixels * 64;
        return PN_OK;
    }
    if (s != PN_OK) return s;
    *out = choice.advance_64;
    return PN_OK;
}

/// 使用同源排版与绘制渲染一页 684x1216 样张，统计真缺字数并验证度量/绘制一致。
/// Paginate and render a 684x1216 sample page via the shared pipeline, counting true missing glyphs and verifying measure/draw parity.
static unsigned render_sample_page(pn_pool_t *pool, pn_font_chain_t *chain, bool vertical,
                                   const char *title, const char *utf8_body, pn_frame_t *frame) {
    pn_frame_clear(frame, 15u);
    pn_style_fonts_t sf = {0};
    int ascent = 0, descent = 0;
    assert(pn_font_chain_vertical(chain, &ascent, &descent) == PN_OK);

    // 顶部标题栏 / Top banner title
    pn_font_t ui = {0};
    pn_text_source_t ui_src = pn_font_builtin_source();
    assert(pn_font_open(&ui, pool, &ui_src, 24) == PN_OK);
    pn_w_font_scope_t scope = {0};
    assert(pn_w_font_scope_begin(&scope, pool, NULL) == PN_OK);
    assert(pn_w_text_ex(&ui, frame, title, 32, 54, 620, PN_ALIGN_LEFT, 0, true) == PN_OK);
    pn_frame_rect(frame, 32, 72, 620, 2, 10);
    pn_w_font_scope_end(&scope);
    pn_font_close(&ui);

    pn_frame_t view = {
        .pixels = frame->pixels + 96 * frame->stride + 32 / 2,
        .width = 620,
        .height = 1080,
        .stride = frame->stride,
    };

    str_source_t str = {utf8_body, strlen(utf8_body)};
    pn_text_source_t tsrc = {&str, str.len, str_read_at, NULL};
    pn_text_reader_t reader;
    assert(pn_text_open(&reader, &tsrc, PN_TEXT_UTF8) == PN_OK);

    int lh = ascent + descent + 16;
    pn_layout_t layout = {
        .width = vertical ? view.height : view.width,
        .height = vertical ? view.width : view.height,
        .line_height = lh,
        .ascent = ascent,
        .indent = 0,
        .paragraph_gap = 18,
        .compact_paragraphs = false,
    };
    metric_ctx_t mctx = {chain, &sf, PN_FONT_FACE_BODY, vertical};
    pn_font_metrics_t metrics = {.ctx = &mctx, .advance = measure_adv};
    pn_page_glyph_t glyphs[1024];
    pn_text_page_t page = {.glyphs = glyphs, .capacity = 1024};
    assert(pn_text_paginate(&reader, &layout, &metrics, true, &page) == PN_OK);

    unsigned missing = 0;
    for (size_t i = 0; i < page.count; i++) {
        uint32_t cp = page.glyphs[i].source.codepoint;
        if (cp == 10 || cp == 9) continue;
        pn_font_choice_t ch = {0};
        pn_status_t cs = pn_style_fonts_choose(&sf, 2u, chain, PN_FONT_FACE_BODY, cp, &ch);
        if (cs == PN_OK) {
            // 度量与绘制必须完全同源：零宽控制符的 advance_64 必为 0。/ Measure & draw parity: ignored controls always have 0 advance.
            if (ch.ignored) assert(page.glyphs[i].advance_64 == 0);
            else if (!vertical || !pn_vertical_full_cell(cp)) assert(ch.advance_64 == page.glyphs[i].advance_64 || cp == ' ');
        }
        pn_status_t ds;
        if (vertical) {
            uint32_t prev = i ? page.glyphs[i - 1].source.codepoint : 0;
            uint32_t next = i + 1 < page.count ? page.glyphs[i + 1].source.codepoint : 0;
            ds = pn_vertical_glyph(pool, &sf, 2u, chain, PN_FONT_FACE_BODY, &view,
                                   cp, prev, next, page.glyphs[i].x_64 / 64,
                                   page.glyphs[i].baseline, lh, chain->primary->pixels,
                                   false, false, 0, 0);
        } else {
            ds = pn_style_fonts_draw(&sf, 2u, chain, PN_FONT_FACE_BODY, &view, cp,
                                     page.glyphs[i].x_64, page.glyphs[i].baseline,
                                     false, false, 0, 0);
        }
        if (ds == PN_EMPTY) {
            missing++;
            pn_flow_missing_box(&view, vertical, page.glyphs[i].x_64 / 64, page.glyphs[i].baseline, chain->primary->pixels, 0);
        } else {
            assert(ds == PN_OK);
        }
    }
    return missing;
}

int main(int argc, char **argv) {
    assert(argc >= 3);
    const char *slim_path = argv[1];
    const char *harmony_path = argv[2];
    const char *dump_dir = NULL;
    for (int i = 3; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--dump-dir")) dump_dir = argv[i + 1];
    }

    raw_file_t slim_f = {fopen(slim_path, "rb"), true};
    assert(slim_f.file != NULL);
    assert(fseek(slim_f.file, 0, SEEK_END) == 0);
    long slim_sz = ftell(slim_f.file);
    assert(slim_sz > 0);
    pn_text_source_t slim_src = {&slim_f, (uint64_t)slim_sz, raw_read_at, raw_valid};

    pn_pool_t pool;
    assert(pn_pool_init(&pool, 4 * 1024 * 1024, NULL, NULL, NULL) == 0);

    // 1. 无 TF 系统字库、无用户备用字体：精简外部字体自动补齐西文重音/货币/数学符号与中文。
    // 1. No TF system font, no user fallback: slim external font auto-falls back to resident CJK + resident Latin/symbols.
    assert(!pn_font_system_available());
    pn_font_t primary = {0};
    assert(pn_font_open(&primary, &pool, &slim_src, 34) == PN_OK);
    assert(pn_font_weight(&primary, 1) == PN_OK);
    assert(pn_font_clarity(&primary, 1) == PN_OK);
    pn_font_chain_t chain = {0};
    assert(pn_font_chain_init(&chain, &pool, &primary, NULL) == PN_OK);
    assert(chain.count == 2u); // resident CJK + resident Latin/symbols
    assert(chain.system_index == PN_FONT_CHAIN_MAX);

    uint8_t tile_px[96 * 96 / 2];
    pn_frame_t tile;
    assert(pn_frame_bind(&tile, tile_px, sizeof tile_px, 96, 96));

    // 西文重音/货币/数学符号/法文书名号/NBSP 由内置 HarmonyOS_Sans_Regular 补齐且字号/字重/清晰度一致。
    // Accented Latin, currency, math symbols, guillemets & NBSP resolve via resident HarmonyOS_Sans_Regular with matching size/weight/clarity.
    const uint32_t latin_syms[] = {0x00e9, 0x20ac, 0x00b1, 0x00ab, 0x00bb, 0x00a0};
    for (size_t i = 0; i < sizeof latin_syms / sizeof latin_syms[0]; i++) {
        uint32_t cp = latin_syms[i];
        pn_font_choice_t ch = {0};
        assert(pn_font_chain_choose(&chain, cp, &ch) == PN_OK);
        assert(!ch.ignored);
        assert(ch.codepoint == cp);
        assert(ch.font != &primary);
        assert(ch.font->pixels == 34);
        assert(pn_font_weight_level(ch.font) == 1);
        assert(pn_font_clarity_level(ch.font) == 1);
        int32_t adv = 0;
        assert(pn_font_advance(ch.font, ch.codepoint, &adv) == PN_OK && adv == ch.advance_64 && adv > 0);
        pn_frame_clear(&tile, 15u);
        assert(pn_font_chain_draw(&chain, &tile, cp, 8 * 64, 68, PN_FONT_GRAY) == PN_OK);
        if (cp != 0x00a0) assert(frame_has_ink(&tile));
    }

    // 2. 零宽/不可见格式控制符：全部静默跳过（0 宽、无墨迹、不计缺字、竖排不占格）。
    // 2. Zero-width & invisible format controls: silently skipped (0 advance, 0 ink, 0 missing, no vertical cell).
    const uint32_t ignored_cps[] = {
        0x00ad, 0x200b, 0x200c, 0x200d, 0x200e, 0x200f,
        0x202a, 0x202b, 0x202c, 0x202d, 0x202e,
        0x2060, 0x2066, 0x2067, 0x2068, 0x2069,
        0xfe0e, 0xfe0f, 0xfeff
    };
    pn_style_fonts_t empty_sf = {0};
    for (size_t i = 0; i < sizeof ignored_cps / sizeof ignored_cps[0]; i++) {
        uint32_t cp = ignored_cps[i];
        assert(pn_font_codepoint_ignored(cp));
        assert(!pn_vertical_full_cell(cp));
        pn_font_choice_t ch = {.advance_64 = 999};
        assert(pn_font_chain_choose(&chain, cp, &ch) == PN_OK);
        assert(ch.ignored && ch.advance_64 == 0 && ch.codepoint == 0u);
        pn_frame_clear(&tile, 15u);
        assert(pn_font_chain_draw(&chain, &tile, cp, 8 * 64, 68, PN_FONT_GRAY) == PN_OK);
        assert(!frame_has_ink(&tile));
        assert(pn_style_fonts_choose(&empty_sf, 2u, &chain, PN_FONT_FACE_BODY, cp, &ch) == PN_OK);
        assert(ch.ignored && ch.advance_64 == 0);
        assert(pn_style_fonts_draw(&empty_sf, 2u, &chain, PN_FONT_FACE_BODY, &tile, cp, 8 * 64, 68, false, false, 0, 0) == PN_OK);
        assert(!frame_has_ink(&tile));
        assert(pn_vertical_glyph(&pool, &empty_sf, 2u, &chain, PN_FONT_FACE_BODY, &tile, cp, 0, 0, 10, 40, 48, 34, false, false, 0, 0) == PN_OK);
        assert(!frame_has_ink(&tile));
    }

    // 3. 空格与易缺标点安全等价降级：仅整链缺失时触发，量宽与绘制严格一致。
    // 3. Typographic spaces & fragile punctuation degrade ONLY when the whole chain misses, with exact measure/draw parity.
    uint32_t fb[2] = {0};
    assert(pn_font_codepoint_fallbacks(0x200a, fb) == 1 && fb[0] == ' ');
    assert(pn_font_codepoint_fallbacks(0x2011, fb) == 1 && fb[0] == '-');
    assert(pn_font_codepoint_fallbacks(0x2015, fb) == 2 && fb[0] == 0x2014 && fb[1] == '-');
    assert(pn_font_codepoint_fallbacks(0x2027, fb) == 2 && fb[0] == 0x00b7 && fb[1] == '.');
    assert(pn_font_codepoint_fallbacks(0x3008, fb) == 1 && fb[0] == '<');
    assert(pn_font_codepoint_fallbacks(0x300a, fb) == 2 && fb[0] == 0x00ab && fb[1] == '<');
    assert(pn_font_codepoint_fallbacks(0xff21, fb) == 1 && fb[0] == 'A');

    // 链内已有《（U+300A）时必须保持原码位不误降级。/ Existing U+300A in chain must keep its exact glyph without degrading.
    pn_font_choice_t exact_book = {0};
    assert(pn_font_chain_choose(&chain, 0x300a, &exact_book) == PN_OK);
    assert(exact_book.codepoint == 0x300a);

    // 整链缺失的特殊连字符/空格/中点应安全降级，且无方框、度量与绘制同源。
    // Whole-chain-missing dashes/spaces/dots degrade cleanly with zero missing and exact advance parity.
    const uint32_t degrade_cps[] = {0x2006, 0x200a, 0x2010, 0x2011, 0x2015, 0x2027, 0x205f, 0xff21, 0xff22};
    for (size_t i = 0; i < sizeof degrade_cps / sizeof degrade_cps[0]; i++) {
        uint32_t cp = degrade_cps[i];
        pn_font_choice_t ch = {0};
        assert(pn_font_chain_choose(&chain, cp, &ch) == PN_OK);
        assert(!ch.ignored && ch.advance_64 > 0);
        int32_t adv = 0;
        assert(pn_font_advance(ch.font, ch.codepoint, &adv) == PN_OK && adv == ch.advance_64);
        pn_frame_clear(&tile, 15u);
        assert(pn_font_chain_draw(&chain, &tile, cp, 8 * 64, 68, PN_FONT_GRAY) == PN_OK);
    }

    // 4. 真缺字（如彩色 Emoji U+1F600、CJK Ext-B U+20000）仍返回 PN_EMPTY 并计入 missing。
    // 4. Truly missing glyphs (Emoji U+1F600, CJK Ext-B U+20000) still return PN_EMPTY and increment missing.
    pn_font_choice_t miss_ch = {.ascent = 777};
    assert(pn_font_chain_choose(&chain, 0x1f600, &miss_ch) == PN_EMPTY && miss_ch.ascent == 777);
    assert(pn_font_chain_choose(&chain, 0x20000, &miss_ch) == PN_EMPTY && miss_ch.ascent == 777);
    assert(pn_font_chain_draw(&chain, &tile, 0x1f600, 8 * 64, 68, PN_FONT_GRAY) == PN_EMPTY);

    // 5. 页索引键在有无 TF 系统字库时必须变化，且开启 TF 系统字库后可补齐内置子集缺失的繁体/生僻字。
    // 5. Page index key changes when TF system font is loaded, and rare/traditional CJK resolves through the TF slot.
    pn_style_t idx_style = pn_style_default(34);
    pn_book_id_t book_id = {.sha256 = {1, 2, 3, 4}};
    pn_book_id_t key_no_tf = {0}, key_with_tf = {0};
    assert(pn_page_index_key(&book_id, &idx_style, &slim_src, &chain, 1u, &key_no_tf) == PN_OK);

    // 端到端阅读页测试（无 TF 系统字库）：仅 1 个真缺字 Emoji。/ End-to-end sample page (no TF): only the 1 true-missing Emoji counts as missing.
    const char *sample_no_tf =
        "Café\xc2\xa0""2026 · €99 ± 5% «PicoNano»\n"
        "零宽测试：auto\xc2\xad""matic / 中\xe2\x80\x8b""文\xef\xb8\x8f""排版\xef\xbb\xbf""正常对齐。\n"
        "易缺标点与空格：a\xe2\x80\x86""b\xe2\x80\x8a""c ‐ ‑ ― • ‧ 〈书〉 《诗》 ＡＢＣ。\n"
        "正文流畅阅读：字与字之间，留出恰好的距离。\n"
        "真缺字对照（仅此处应有空心方框）：\xf0\x9f\x98\x80\n";
    uint8_t *page_px = pn_alloc(&pool, PN_UI_WIDTH * PN_UI_HEIGHT / 2u);
    assert(page_px != NULL);
    pn_frame_t page_frame;
    assert(pn_frame_bind(&page_frame, page_px, PN_UI_WIDTH * PN_UI_HEIGHT / 2u, PN_UI_WIDTH, PN_UI_HEIGHT));

    unsigned miss_no_tf = render_sample_page(&pool, &chain, false,
                                             "无 TF 字库 · 外置精简字体多层固件兜底", sample_no_tf, &page_frame);
    assert(miss_no_tf == 1u);
    if (dump_dir) save_pgm(dump_dir, "reading_fallback_no_tf.pgm", &page_frame);

    unsigned miss_vert = render_sample_page(&pool, &chain, true,
                                            "竖排 · 零宽跳过与多层兜底", sample_no_tf, &page_frame);
    assert(miss_vert == 1u);
    if (dump_dir) save_pgm(dump_dir, "reading_fallback_vertical.pgm", &page_frame);

    // 验证竖排侧转重音西文（Caf + é）同基线不重叠，且真缺字（Emoji）正确绘制空心方框。
    // Verify vertical rotated accented Latin (Caf + é) shares baseline without overlap and true missing glyphs paint a box.
    {
        uint8_t vbuf[160 * 240 / 2];
        pn_frame_t vframe;
        assert(pn_frame_bind(&vframe, vbuf, sizeof vbuf, 160, 240));
        pn_frame_clear(&vframe, 15u);
        int vpx = 34, vbase = 70;
        pn_font_choice_t cf = {0}, ce = {0};
        assert(pn_font_chain_choose(&chain, 'f', &cf) == PN_OK);
        assert(pn_font_chain_choose(&chain, 0x00e9, &ce) == PN_OK);
        int adv_f = (cf.advance_64 + 32) / 64, adv_e = (ce.advance_64 + 32) / 64;
        assert(pn_vertical_glyph(&pool, &empty_sf, 2u, &chain, PN_FONT_FACE_BODY, &vframe, 'f', 'a', 0x00e9, 20, vbase, adv_f, vpx, false, false, 0, 0) == PN_OK);
        int f_bot = -1;
        for (int y = 0; y < vframe.height; y++) for (int x = 0; x < vframe.width; x++) if (pn_frame_get(&vframe, x, y) < 15u && y > f_bot) f_bot = y;
        pn_frame_clear(&vframe, 15u);
        assert(pn_vertical_glyph(&pool, &empty_sf, 2u, &chain, PN_FONT_FACE_BODY, &vframe, 0x00e9, 'f', ' ', 20 + adv_f, vbase, adv_e, vpx, false, false, 0, 0) == PN_OK);
        int e_top = vframe.height, e_bot = -1;
        for (int y = 0; y < vframe.height; y++) for (int x = 0; x < vframe.width; x++) if (pn_frame_get(&vframe, x, y) < 15u) { if (y < e_top) e_top = y; if (y > e_bot) e_bot = y; }
        assert(f_bot >= 0 && e_bot >= e_top && e_top >= f_bot - 1);

        // 竖排真缺字方框必须实际绘出四条边框墨迹。/ Vertical missing-glyph box must paint visible border ink.
        pn_frame_clear(&vframe, 15u);
        assert(pn_vertical_glyph(&pool, &empty_sf, 2u, &chain, PN_FONT_FACE_BODY, &vframe, 0x1f600, 0, 0, 60, vbase, vpx, vpx, false, false, 0, 0) == PN_EMPTY);
        pn_flow_missing_box(&vframe, true, 60, vbase, vpx, 0);
        assert(frame_has_ink(&vframe));
    }

    // 确认生僻/繁体字在无 TF 时缺失、开启 TF 完整系统字库后自动补齐。
    // Verify a rare/traditional CJK glyph missing from built-in subset resolves automatically once TF system font opens.
    const uint32_t rare_cjk[] = {0x9f98, 0x9574, 0x9e3b, 0x570b, 0x7e41, 0x9f8d};
    uint32_t tf_only_cp = 0;
    for (size_t i = 0; i < sizeof rare_cjk / sizeof rare_cjk[0]; i++) {
        pn_font_choice_t probe = {0};
        if (pn_font_chain_choose(&chain, rare_cjk[i], &probe) == PN_EMPTY) {
            tf_only_cp = rare_cjk[i];
            break;
        }
    }
    assert(tf_only_cp != 0);

    pn_font_chain_clear(&chain);

    // 打开 TF 完整系统字库并测试自动纳入兜底链 + 租约校验 + 安全关闭。
    // Open TF complete system font and test automatic chain inclusion, retained verification, and clean close.
    pn_media_t tf_media = {0};
    pn_media_init(&tf_media);
    assert(pn_media_attach(&tf_media, 1u) == PN_OK);
    assert(pn_font_system_open(&pool, &tf_media, harmony_path) == PN_OK);
    assert(pn_font_system_available());

    assert(pn_font_chain_init(&chain, &pool, &primary, NULL) == PN_OK);
    assert(chain.count == 3u); // TF system + resident CJK + resident Latin
    assert(chain.system_index == 0u);
    assert(pn_font_chain_verify_retained(&chain) == PN_OK);

    pn_font_choice_t rare_ch = {0};
    assert(pn_font_chain_choose(&chain, tf_only_cp, &rare_ch) == PN_OK);
    assert(rare_ch.font == &chain.fonts[chain.system_index]);
    assert(rare_ch.codepoint == tf_only_cp && rare_ch.advance_64 > 0);
    assert(pn_font_chain_verify_retained(&chain) == PN_OK);

    assert(pn_page_index_key(&book_id, &idx_style, &slim_src, &chain, 1u, &key_with_tf) == PN_OK);
    assert(memcmp(key_no_tf.sha256, key_with_tf.sha256, 32u) != 0);

    const char *sample_with_tf =
        "Café\xc2\xa0""2026 · €99 ± 5% «PicoNano»\n"
        "零宽测试：auto\xc2\xad""matic / 中\xe2\x80\x8b""文\xef\xb8\x8f""排版\xef\xbb\xbf""正常对齐。\n"
        "易缺标点与空格：a\xe2\x80\x86""b\xe2\x80\x8a""c ‐ ‑ ― • ‧ 〈书〉 《诗》 ＡＢＣ。\n"
        "TF 完整字库补字：齘 镴 鸻 國 繁體 龍（无需手动配置备用字体）。\n"
        "真缺字对照（仅此处应有空心方框）：\xf0\x9f\x98\x80\n";
    unsigned miss_with_tf = render_sample_page(&pool, &chain, false,
                                               "已安装 TF 完整字库 · 自动补齐繁/生僻字", sample_with_tf, &page_frame);
    assert(miss_with_tf == 1u);
    if (dump_dir) save_pgm(dump_dir, "reading_fallback_with_tf.pgm", &page_frame);

    // 介质拔出时校验必须立即报错，不能留悬挂句柄。/ Detaching TF media must fail retained validation immediately.
    assert(pn_media_detach(&tf_media) == PN_OK);
    assert(pn_font_chain_verify_retained(&chain) == PN_STALE_MEDIA);

    // 先关闭消费者再关闭系统字库（遵守热切换不变量）。/ Close consumers before closing system font.
    pn_font_chain_clear(&chain);
    assert(pn_font_system_close() == PN_OK);
    assert(!pn_font_system_available());

    // 6. 零宽控制符不破坏两端对齐（中\u200B文与 auto\u00ADmatic 的行宽与位置完全匹配无零宽版本）。
    // 6. Zero-width controls never distort line justification or wrapping.
    assert(pn_font_chain_init(&chain, &pool, &primary, NULL) == PN_OK);
    const char *plain_just = "PicoNano automatic reading layout test line wrapping justification check.\n";
    const char *zw_just    = "PicoNano auto\xc2\xad""matic read\xe2\x80\x8b""ing layout test line wrapping justification check.\n";
    pn_layout_t jlay = {.width = 360, .height = 600, .line_height = 48, .ascent = 32};
    metric_ctx_t jmctx = {&chain, &empty_sf, PN_FONT_FACE_BODY, false};
    pn_font_metrics_t jmet = {.ctx = &jmctx, .advance = measure_adv};
    pn_page_glyph_t g1[256], g2[256];
    pn_text_page_t p1 = {.glyphs = g1, .capacity = 256}, p2 = {.glyphs = g2, .capacity = 256};
    str_source_t s1 = {plain_just, strlen(plain_just)}, s2 = {zw_just, strlen(zw_just)};
    pn_text_source_t ts1 = {&s1, s1.len, str_read_at, NULL}, ts2 = {&s2, s2.len, str_read_at, NULL};
    pn_text_reader_t r1, r2;
    assert(pn_text_open(&r1, &ts1, PN_TEXT_UTF8) == PN_OK && pn_text_open(&r2, &ts2, PN_TEXT_UTF8) == PN_OK);
    assert(pn_text_paginate(&r1, &jlay, &jmet, true, &p1) == PN_OK);
    assert(pn_text_paginate(&r2, &jlay, &jmet, true, &p2) == PN_OK);
    size_t i1 = 0, i2 = 0;
    while (i1 < p1.count && i2 < p2.count) {
        if (pn_font_codepoint_ignored(p2.glyphs[i2].source.codepoint)) {
            assert(p2.glyphs[i2].advance_64 == 0);
            i2++;
            continue;
        }
        assert(p1.glyphs[i1].source.codepoint == p2.glyphs[i2].source.codepoint);
        assert(p1.glyphs[i1].x_64 == p2.glyphs[i2].x_64);
        assert(p1.glyphs[i1].baseline == p2.glyphs[i2].baseline);
        i1++;
        i2++;
    }
    assert(i1 == p1.count && i2 == p2.count);

    pn_font_chain_clear(&chain);
    pn_font_close(&primary);
    pn_free(page_px);
    assert(!pool.used && !pool.live);
    assert(fclose(slim_f.file) == 0);
    return 0;
}
