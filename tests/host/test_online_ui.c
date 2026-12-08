/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：设备端在线素材库清单解析、路径安全校验、全字集补字字体集成、缩略图解码与四屏绘制/命中单测。
 * English: host unit tests for on-device online asset manifest parsing, path validation, curated fallback font integration, preview decoding, and 4-screen render/hit.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_storage.h"
#include "pn_online_ui.h"
#include "pn_sd_layout.h"
#include "pn_widgets.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *SAMPLE_MANIFEST =
    "{"
    "\"schema\":1,"
    "\"categories\":["
      "{\"id\":\"mask\",\"items\":["
        "{\"name\":\"徽标-PicoNano.png\",\"stem\":\"徽标-PicoNano\",\"path\":\"assets/share/image/mask/徽标-PicoNano.png\","
         "\"size\":12345,\"width\":684,\"height\":1216,"
         "\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"},"
        "{\"name\":\"../evil.png\",\"path\":\"assets/share/image/mask/evil.png\",\"size\":100},"
        "{\"name\":\"badpath.png\",\"path\":\"../secret.png\",\"size\":100},"
        "{\"name\":\"wrongprefix.png\",\"path\":\"assets/fonts/HarmonyOS_Sans_SC_Regular.png\",\"size\":100},"
        "{\"name\":\"badext.exe\",\"path\":\"assets/share/image/mask/badext.exe\",\"size\":100}"
      "]},"
      "{\"id\":\"wallpaper\",\"items\":[]},"
      "{\"id\":\"font\",\"items\":["
        "{\"name\":\"HarmonyOS_Sans_SC_Regular.ttf\",\"stem\":\"HarmonyOS Sans SC 完整中文字库\","
         "\"subtitle\":\"全字集系统与阅读补字 · 含简繁与完整标点符号\","
         "\"license\":\"HarmonyOS Sans 许可协议\",\"role\":\"system-fallback\","
         "\"giteeUrl\":\"https://gitee.com/windssea/pico_nano/releases/download/share-assets/HarmonyOS_Sans_SC_Regular.ttf\","
         "\"path\":\"assets/fonts/HarmonyOS_Sans_SC_Regular.ttf\",\"size\":8261128,"
         "\"sha256\":\"297b088424be212207df2ce8b98e335468b782aa6b96832af0b8b773d711e2b1\"},"
        "{\"name\":\"untrusted_url.ttf\",\"path\":\"assets/fonts/untrusted_url.ttf\","
         "\"giteeUrl\":\"https://evil.example.com/x.ttf\",\"size\":1024},"
        "{\"name\":\"evil.ttf\",\"path\":\"assets/fonts/../secret.ttf\",\"size\":100},"
        "{\"name\":\"evil.bin\",\"path\":\"assets/fonts/evil.bin\",\"size\":100}"
      "]},"
      "{\"id\":\"book\",\"items\":["
        "{\"name\":\"sample.epub\",\"stem\":\"示例书\",\"path\":\"assets/share/book/sample.epub\",\"size\":54321,"
         "\"sha256\":\"abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789\"}"
      "]}"
    "]"
    "}";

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

static char *read_entire_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    assert(fp != NULL);
    assert(fseek(fp, 0, SEEK_END) == 0);
    long sz = ftell(fp);
    assert(sz > 0);
    rewind(fp);
    char *buf = malloc((size_t)sz + 1u);
    assert(buf != NULL);
    assert(fread(buf, 1, (size_t)sz, fp) == (size_t)sz);
    buf[sz] = 0;
    assert(fclose(fp) == 0);
    *out_len = (size_t)sz;
    return buf;
}

int main(int argc, char **argv) {
    const char *dump_dir = NULL;
    for (int i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--dump-dir")) dump_dir = argv[i + 1];
    }

    // 1. URL 百分号编码（保留 '/' 与 ASCII，编码中文 UTF-8）/ URL path encoding
    char enc[256];
    assert(pn_online_url_encode_path("assets/share/image/mask/徽标-PicoNano.png", enc, sizeof enc) == PN_OK);
    assert(strncmp(enc, "assets/share/image/mask/%", 25u) == 0);
    assert(strstr(enc, "-PicoNano.png") != NULL);

    // 2. 清单解析与恶意路径/非法扩展名拦截（assets/fonts/ 仅允许字体分类）/ Manifest parsing and security filtering
    pn_online_catalog_t *cat = calloc(1, sizeof *cat);
    assert(cat != NULL);
    assert(pn_online_parse_manifest(SAMPLE_MANIFEST, strlen(SAMPLE_MANIFEST), cat) == PN_OK);
    assert(cat->cat_count == PN_ONLINE_MAX_CATS);
    assert(strcmp(cat->categories[0].id, "wallpaper") == 0 && cat->categories[0].count == 0);
    assert(strcmp(cat->categories[1].id, "mask") == 0 && cat->categories[1].count == 1);
    assert(strcmp(cat->categories[5].id, "font") == 0 && cat->categories[5].count == 2);
    assert(strcmp(cat->categories[6].id, "book") == 0 && cat->categories[6].count == 1);
    assert(cat->item_count == 4);
    const pn_online_item_t *mask = &cat->items[cat->categories[1].first_item];
    assert(mask->kind == PN_UPLOAD_MASK);
    assert(mask->has_sha256 && mask->sha256[0] == 0x01u && mask->sha256[31] == 0xefu);
    assert(mask->width == 684 && mask->height == 1216);

    const pn_online_item_t *font_item = &cat->items[cat->categories[5].first_item];
    assert(font_item->kind == PN_UPLOAD_FONT);
    assert(strcmp(font_item->name, "HarmonyOS_Sans_SC_Regular.ttf") == 0);
    assert(strcmp(font_item->path, "assets/fonts/HarmonyOS_Sans_SC_Regular.ttf") == 0);
    assert(strcmp(font_item->gitee_url, "https://gitee.com/windssea/pico_nano/releases/download/share-assets/HarmonyOS_Sans_SC_Regular.ttf") == 0);
    assert(font_item->is_system_fallback);
    assert(font_item->has_sha256);
    assert(strstr(font_item->license, "HarmonyOS") != NULL);
    assert(strlen(font_item->subtitle) > 0u);
    // 非官方 Gitee 前缀的 giteeUrl 必须被清空拦截。/ Untrusted giteeUrl prefixes must be stripped.
    const pn_online_item_t *untrusted = &cat->items[cat->categories[5].first_item + 1u];
    assert(untrusted->gitee_url[0] == 0);

    // 3. 真实仓库 assets/share/manifest.json 解析与已安装状态检测 / Parse real repository manifest & test installed detection
    pn_online_catalog_t *real_cat = calloc(1, sizeof *real_cat);
    assert(real_cat != NULL);
#ifdef PN_REPO_ROOT
    {
        char mpath[512];
        snprintf(mpath, sizeof mpath, "%s/assets/share/manifest.json", PN_REPO_ROOT);
        size_t mlen = 0;
        char *mjson = read_entire_file(mpath, &mlen);
        assert(pn_online_parse_manifest(mjson, mlen, real_cat) == PN_OK);
        free(mjson);
        assert(strcmp(real_cat->categories[5].id, "font") == 0 && real_cat->categories[5].count >= 1u);
        const pn_online_item_t *real_font = &real_cat->items[real_cat->categories[5].first_item];
        assert(strcmp(real_font->name, "HarmonyOS_Sans_SC_Regular.ttf") == 0);
        assert(real_font->is_system_fallback && real_font->has_sha256 && real_font->size == 8261128u);

        // 模拟固定目录检测（未安装 -> 安装后已安装）/ Simulate fixed SD directory check (uninstalled -> installed)
        char tmpdir[] = "/tmp/pn_online_test_XXXXXX";
        assert(mkdtemp(tmpdir) != NULL);
        pn_online_mark_installed(real_cat, tmpdir);
        assert(!real_cat->items[real_cat->categories[5].first_item].installed);

        char dir1[320], dir2[320], ffile[384];
        snprintf(dir1, sizeof dir1, "%s/" PN_SD_APP, tmpdir);
        snprintf(dir2, sizeof dir2, "%s/" PN_SD_FONTS, tmpdir);
        snprintf(ffile, sizeof ffile, "%s/" PN_SD_FONTS "/HarmonyOS_Sans_SC_Regular.ttf", tmpdir);
        assert(mkdir(dir1, 0700) == 0 && mkdir(dir2, 0700) == 0);
        FILE *tf = fopen(ffile, "wb");
        assert(tf != NULL);
        fputc(0, tf);
        assert(fclose(tf) == 0);
        pn_online_mark_installed(real_cat, tmpdir);
        assert(real_cat->items[real_cat->categories[5].first_item].installed);
        assert(unlink(ffile) == 0 && rmdir(dir2) == 0 && rmdir(dir1) == 0 && rmdir(tmpdir) == 0);
        pn_online_mark_installed(real_cat, "/nonexistent_pn_sd");
        assert(!real_cat->items[real_cat->categories[5].first_item].installed);
    }
#else
    *real_cat = *cat;
#endif

    // 4. 四种界面渲染与命中测试（含 100% 与 112% 界面字号缩放）/ 4-screen render & hit testing at 100% and 112% UI scales
    pn_pool_t pool;
    assert(pn_pool_init(&pool, 4 * 1024 * 1024, NULL, NULL, NULL) == 0);
    pn_media_t tf_media = {0};
    bool has_sys_font = false;
#ifdef PN_REPO_ROOT
    {
        char hpath[512];
        snprintf(hpath, sizeof hpath, "%s/assets/fonts/HarmonyOS_Sans_SC_Regular.ttf", PN_REPO_ROOT);
        pn_media_init(&tf_media);
        assert(pn_media_attach(&tf_media, 1u) == PN_OK);
        if (pn_font_system_open(&pool, &tf_media, hpath) == PN_OK) has_sys_font = true;
    }
#endif
    pn_font_t font = {0};
    pn_text_source_t src = pn_font_builtin_source();
    assert(pn_font_open(&font, &pool, &src, 24) == PN_OK);
    font.interface_text = true;
    uint8_t *px = pn_alloc(&pool, PN_UI_WIDTH * PN_UI_HEIGHT / 2u);
    pn_frame_t frame;
    assert(pn_frame_bind(&frame, px, PN_UI_WIDTH * PN_UI_HEIGHT / 2u, PN_UI_WIDTH, PN_UI_HEIGHT));

    pn_w_font_scope_t scope = {0};
    assert(pn_w_font_scope_begin(&scope, &pool, NULL) == PN_OK);

    pn_online_view_t v = {0};
    v.screen = PN_ONLINE_SCREEN_CONNECTING;
    v.catalog = cat;
    v.network_name = "CD37";
    v.status_title = "正在连接网络";
    v.status_line = "连接中";
    v.can_retry = true;
    assert(pn_online_ui_render(&font, &frame, &v) == PN_OK && font.pixels == 24);
    assert(pn_online_ui_hit(&v, 80, 60) == PN_ONLINE_CMD_BACK);
    assert(pn_online_ui_hit(&v, 340, 800) == PN_ONLINE_CMD_RETRY);

    v.screen = PN_ONLINE_SCREEN_CATEGORIES;
    strcpy(cat->source_label, "国内 CDN 镜像");
    assert(pn_online_ui_render(&font, &frame, &v) == PN_OK);
    assert(pn_online_ui_hit(&v, 620, 60) == PN_ONLINE_CMD_REFRESH);
    assert(pn_online_ui_hit(&v, 300, 220) == PN_ONLINE_CMD_CAT_BASE + 0);
    assert(pn_online_ui_hit(&v, 300, 320) == PN_ONLINE_CMD_CAT_BASE + 1);
    assert(pn_online_ui_hit(&v, 300, 720) == PN_ONLINE_CMD_CAT_BASE + 5);

    v.screen = PN_ONLINE_SCREEN_GRID;
    v.cat_index = 1; // mask
    uint8_t *thumb_px = pn_alloc(&pool, PN_ONLINE_THUMB_BYTES);
    memset(thumb_px, 0xCC, PN_ONLINE_THUMB_BYTES);
    v.thumbs[0] = thumb_px;
    v.thumbs_loaded = 1;
    assert(pn_online_ui_render(&font, &frame, &v) == PN_OK);
    assert(pn_online_ui_hit(&v, 100, 300) == PN_ONLINE_CMD_ITEM_BASE + 0);
    assert(pn_online_ui_hit(&v, 340, 300) == -1);

    v.screen = PN_ONLINE_SCREEN_DETAIL;
    v.item_index = 0;
    v.downloading = false;
    assert(pn_online_ui_render(&font, &frame, &v) == PN_OK);
    assert(pn_online_ui_hit(&v, 340, 1090) == PN_ONLINE_CMD_DOWNLOAD);
    v.downloading = true;
    v.download_percent = 55;
    assert(pn_online_ui_render(&font, &frame, &v) == PN_OK);
    assert(pn_online_ui_hit(&v, 340, 1090) == PN_ONLINE_CMD_CANCEL_DL);

    // 5. 「在线下载 → 字体」列表与详情（未安装/已安装 × 100%/112% 字号缩放）/ Font list & detail (uninstalled/installed x 100%/112% scale)
    pn_online_view_t fv = {0};
    fv.catalog = real_cat;
    strcpy(real_cat->source_label, "国内 CDN 镜像");
    fv.network_name = "HomeWiFi";
    fv.cat_index = 5; // font
    fv.item_index = 0;

    const uint8_t scales[2] = {0u, 2u}; // 100%, 112%
    const char *scale_tags[2] = {"100", "112"};
    for (int si = 0; si < 2; si++) {
        pn_w_set_system_size(scales[si]);
        for (int inst = 0; inst < 2; inst++) {
            real_cat->items[real_cat->categories[5].first_item].installed = (inst == 1);

            fv.screen = PN_ONLINE_SCREEN_GRID;
            fv.status_line = NULL;
            fv.downloading = false;
            assert(pn_online_ui_render(&font, &frame, &fv) == PN_OK);
            assert(pn_online_ui_hit(&fv, 300, 230) == PN_ONLINE_CMD_ITEM_BASE + 0);
            if (dump_dir) {
                char fn[96];
                snprintf(fn, sizeof fn, "online_font_list_%s_%s.pgm", inst ? "installed" : "uninstalled", scale_tags[si]);
                save_pgm(dump_dir, fn, &frame);
            }

            fv.screen = PN_ONLINE_SCREEN_DETAIL;
            fv.downloading = false;
            fv.status_line = NULL;
            assert(pn_online_ui_render(&font, &frame, &fv) == PN_OK);
            assert(pn_online_ui_hit(&fv, 340, 1090) == PN_ONLINE_CMD_DOWNLOAD);
            if (dump_dir) {
                char fn[96];
                snprintf(fn, sizeof fn, "online_font_detail_%s_%s.pgm", inst ? "installed" : "uninstalled", scale_tags[si]);
                save_pgm(dump_dir, fn, &frame);
            }
        }
    }
    pn_w_set_system_size(0u);

    pn_w_font_scope_end(&scope);
    pn_free(thumb_px);
    pn_free(px);
    pn_font_close(&font);
    if (has_sys_font) assert(pn_font_system_close() == PN_OK);
    free(real_cat);
    free(cat);
    assert(!pool.live && !pool.used);
    return 0;
}
