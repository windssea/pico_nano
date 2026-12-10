/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_widgets.h"
#include "pn_paper.h"
/// 自定义单条阅读状态栏数据快照（纯绘制只读）。/ Read-only snapshot for custom single-bar reading status rendering.
typedef struct {
    const char *chapter; ///< 当前章节名（可空）/ Current chapter title (nullable)
    const char *book; ///< 当前书名（可空）/ Current book title (nullable)
    const char *section; ///< 节号文案，如 "3/20"（可空）/ Section label such as "3/20" (nullable)
    int book_basis; ///< 全书进度 0..10000（<0 未知）/ Whole-book progress 0..10000 (<0 unknown)
    unsigned chapter_page,chapter_pages; ///< 本章实际页号及总数 / Current and total layout pages in the chapter
    int chapter_basis; ///< 本章进度 0..10000（<0 未知，留空）/ Chapter progress 0..10000 (negative means unknown)
    bool show_return; ///< 显示“< 返回跳转前位置” / Show "< 返回跳转前位置" return button
    const char *draft_hint; ///< 预览提示（非空时覆盖左侧显示）/ Preview hint when non-NULL
} pn_reader_bar_info_t;
typedef struct {
    int left, right; ///< 正文两侧预留空间 / Width reserved beside the text on each side.
    int left_x, right_x; ///< 两条栏带的物理起点 / Physical origin of each rail.
    int left_w, right_w; ///< 两条栏带的宽度 / Painted width of each rail.
} pn_reading_rails_t;
/// 计算竖排栏和正文的边界。/ Determine rail and text bounds in portrait pixels.
pn_reading_rails_t pn_reading_rails(const pn_style_t *,pn_status_bar_prefs_t);
/// 按快照叠画横排自定义状态栏，背景由调用方准备。/ Composite custom horizontal bars from a snapshot over caller-provided paper.
pn_status_t pn_sbar_horizontal(pn_font_t *,pn_frame_t *,const pn_status_bar_prefs_t *,const pn_reader_bar_info_t *,const pn_w_status_snapshot_t *);
/// 叠印竖排栏，更新时只还原原有栏带。/ Composite the vertical rails and restore just their strips on update.
pn_status_t pn_reading_rails_draw(pn_pool_t *,pn_font_t *,pn_font_t *,pn_frame_t *,const pn_style_t *,pn_status_bar_prefs_t,const pn_reader_bar_info_t *,const pn_w_status_snapshot_t *,const pn_paper_t *,bool);
