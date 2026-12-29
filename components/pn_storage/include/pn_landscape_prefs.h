/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：独立屏幕方向（display_orient.{a,b} / PNDO）与横屏偏好（landscape_prefs.{a,b} / PNLS）A/B 持久化；不改动任何既有日志文件。
 * English: independent display orientation (display_orient.{a,b} / PNDO) and landscape prefs (landscape_prefs.{a,b} / PNLS) A/B journals; zero changes to existing journals.
 */
#pragma once
#include "pn_journal.h"
#include "pn_orientation.h"
#include <stdbool.h>
#include <stdint.h>

#define PN_LAND_COL_SINGLE 0u        ///< 横屏单栏模式 / Landscape single-column mode
#define PN_LAND_COL_DUAL   1u        ///< 横屏双栏模式（默认）/ Landscape dual-column mode (default)
#define PN_LAND_MARGIN_MAX 160u      ///< 横屏上下正文/状态栏边距上限（防压爆 684px 高度）/ Landscape top/bottom margin cap (protects 684 px height)
#define PN_LAND_MARGIN_INHERIT 0xFFFFu ///< 沿用夹紧后的全局/单书边距 / Inherit clamped portrait margin
#define PN_LAND_GUTTER_MIN 16u       ///< 双栏间距最小宽度（偶数）/ Minimum dual-column gutter width
#define PN_LAND_GUTTER_MAX 120u      ///< 双栏间距最大宽度（偶数）/ Maximum dual-column gutter width
#define PN_LAND_GUTTER_DEFAULT 48u   ///< 双栏间距默认宽度 / Default dual-column gutter width
#define PN_LAND_GUTTER_STEP 8u       ///< 双栏间距步进（像素）/ Dual-column gutter step (px)

/// 双栏中缝线样式 / Dual-column center divider style
typedef enum {
    PN_LAND_DIVIDER_THIN = 0,    ///< 细线 / Single thin hairline
    PN_LAND_DIVIDER_CLASSIC = 1, ///< 旧版样式，按细线显示 / Legacy style rendered as a hairline
    PN_LAND_DIVIDER_NONE = 2,    ///< 隐藏 / Hidden
    PN_LAND_DIVIDER_COUNT = 3
} pn_landscape_divider_t;

/// 横屏专属偏好配置（独立 A/B 日志 landscape_prefs.{a,b}，魔数 PNLS，载荷 24 B）。
/// Landscape-specific preferences (separate A/B journal landscape_prefs.{a,b}, magic PNLS, 24 B payload).
typedef struct {
    uint8_t columns;            ///< 分栏布局：0=单栏, 1=双栏（横屏默认 1）/ Column layout: 0=single, 1=dual (default 1)
    uint8_t divider_style;      ///< 双栏分隔线，默认细线，可隐藏 / Dual-column divider, visible by default
    uint8_t vertical_flip_turn; ///< 竖排顺向翻页（1=开启左点/右滑下一页，默认 1；0=关闭）/ Vertical natural flip turn (default 1)
    uint8_t shelf_columns;      ///< 横屏书架列数：5（默认）或 6 / Landscape shelf columns: 5 (default) or 6
    uint16_t margin_top;        ///< 横屏正文上边距覆写 0..160 偶数，或 PN_LAND_MARGIN_INHERIT / Landscape body top margin override
    uint16_t margin_bottom;     ///< 横屏正文下边距覆写 0..160 偶数，或 PN_LAND_MARGIN_INHERIT / Landscape body bottom margin override
    uint16_t sbar_margin_top;   ///< 横屏状态栏上屏边距覆写 0..160 偶数，或 PN_LAND_MARGIN_INHERIT / Landscape status-bar top margin override
    uint16_t sbar_margin_bot;   ///< 横屏状态栏下屏边距覆写 0..160 偶数，或 PN_LAND_MARGIN_INHERIT / Landscape status-bar bottom margin override
    uint16_t gutter_px;         ///< 双栏间距 16..120 偶数（默认 48，步进 8）/ Dual-column gutter width 16..120 even (default 48, step 8)
} pn_landscape_prefs_t;

/// 绑定 root 下 display_orient.{a,b}。/ Bind display_orient.{a,b} under root.
pn_status_t pn_display_orient_files(pn_journal_files_t *files, pn_media_t *media, const pn_media_lease_t *lease, const char *root, pn_journal_io_t *io);
/// 读取屏幕方向；无记录返回 PN_EMPTY，错误不改输出。/ Load orientation; EMPTY if absent, output preserved on error.
pn_status_t pn_display_orient_load(const pn_journal_io_t *io, pn_orientation_t *orient);
/// 同步保存屏幕方向；拒绝覆盖未知或损坏旧记录。/ Save orientation synchronously, refusing to overwrite corrupt/unknown records.
pn_status_t pn_display_orient_save(const pn_journal_io_t *io, pn_orientation_t orient);
/// 按目录便捷读写屏幕方向（自动申请并归还租约）。/ Directory convenience helpers for loading/saving display orientation.
pn_status_t pn_display_orient_load_dir(pn_media_t *media, const char *root, pn_orientation_t *orient);
pn_status_t pn_display_orient_save_dir(pn_media_t *media, const char *root, pn_orientation_t orient);
#define pn_orientation_load_dir pn_display_orient_load_dir
#define pn_orientation_save_dir pn_display_orient_save_dir

/// 默认横屏偏好（双栏、无分隔栏、竖排顺向翻页开、书架 5 列、间距 48 px）。/ Default landscape preferences.
pn_landscape_prefs_t pn_landscape_prefs_default(void);
/// 校验横屏偏好字段合法性。/ Validate landscape preferences.
pn_status_t pn_landscape_prefs_validate(const pn_landscape_prefs_t *prefs);
/// 绑定 root 下 landscape_prefs.{a,b}。/ Bind landscape_prefs.{a,b} under root.
pn_status_t pn_landscape_prefs_files(pn_journal_files_t *files, pn_media_t *media, const pn_media_lease_t *lease, const char *root, pn_journal_io_t *io);
/// 读取横屏偏好；无记录返回 PN_EMPTY，错误不改输出。/ Load landscape prefs; EMPTY if absent, output preserved on error.
pn_status_t pn_landscape_prefs_load(const pn_journal_io_t *io, pn_landscape_prefs_t *prefs);
/// 同步保存横屏偏好；拒绝覆盖未知或损坏旧记录。/ Save landscape prefs synchronously.
pn_status_t pn_landscape_prefs_save(const pn_journal_io_t *io, const pn_landscape_prefs_t *prefs);
/// 按目录便捷读写横屏偏好（自动申请并归还租约）。/ Directory convenience helpers for loading/saving landscape preferences.
pn_status_t pn_landscape_prefs_load_dir(pn_media_t *media, const char *root, pn_landscape_prefs_t *prefs);
pn_status_t pn_landscape_prefs_save_dir(pn_media_t *media, const char *root, const pn_landscape_prefs_t *prefs);

/// 设置/读取当前运行时生效的横屏偏好（单 owner 线程访问）。/ Set/get active runtime landscape preferences.
void pn_landscape_prefs_set_active(const pn_landscape_prefs_t *prefs);
pn_landscape_prefs_t pn_landscape_prefs_active(void);

/// 当前是否处于横屏双栏阅读模式。/ Whether landscape dual-column mode is currently active.
static inline bool pn_landscape_dual_active(void) {
    return pn_ui_landscape() && pn_landscape_prefs_active().columns == 1u;
}
