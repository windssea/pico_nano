/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：统一阅读视口规划器（单栏/横排双栏/竖排双栏形态A）、中缝线绘制与分栏坐标命中。
 * English: Unified reading viewport planner (single-column, horizontal dual-column, vertical dual-column Form A), center gutter divider painting, and pane-local hit testing.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "pn_frame.h"
#include "pn_orientation.h"
#include "pn_landscape_prefs.h"
#include "pn_reading_rails.h"
#include "pn_style.h"

/// 阅读分栏逻辑像素矩形 / Logical pixel rectangle of a reading pane
typedef struct {
    int x; ///< 左边界（像素）/ Left coordinate (px)
    int y; ///< 顶边界（像素）/ Top coordinate (px)
    int w; ///< 宽度（像素）/ Width (px)
    int h; ///< 高度（像素）/ Height (px)
} pn_pane_rect_t;

/// 统一阅读视口规划结果 / Unified reading viewport plan
typedef struct {
    pn_pane_rect_t body;     ///< 总正文区域（通栏章头 / 独占跨栏插图使用）/ Whole body box (full-width chapter opener / Spread-Solo images)
    pn_pane_rect_t panes[2]; ///< panes[0]永远是逻辑先读栏（横排=左，竖排=右），panes[1]为后读栏 / panes[0] is always logical first pane (left horiz / right vert)
    unsigned pane_count;     ///< 有效栏数（1或2）/ Active pane count (1 or 2)
    int gutter_x;            ///< 双栏中缝左边界 / Center gutter left X
    int gutter_w;            ///< 双栏中缝宽度 / Center gutter width
    uint8_t divider_style;   ///< 中缝线样式（PN_LAND_DIVIDER_*）/ Center divider style
    bool vertical;           ///< 是否竖排 / Vertical text flow
    bool dual;               ///< 是否横屏双栏 / Landscape dual-column active
} pn_viewport_plan_t;

/// 基于当前方向、横屏偏好与阅读样式生成视口规划。/ Build viewport plan from current orientation, landscape preferences, and reading style.
static inline void pn_viewport_plan_build(const pn_style_t *s, pn_viewport_plan_t *out) {
    if (!s || !out) return;
    bool use_rails = pn_style_uses_side_rails(s);
    pn_reading_rails_t rails = use_rails ? pn_reading_rails(s, pn_status_bar_active()) : (pn_reading_rails_t){0};
    int left = pn_style_margin_left(s) + (use_rails ? rails.left : 0);
    int top = pn_style_body_top(s);
    int width = pn_style_body_width(s) - (use_rails ? (rails.left + rails.right) : 0);
    int height = pn_style_body_height(s);
    if (width < 64) width = 64;
    if (height < 64) height = 64;

    *out = (pn_viewport_plan_t){
        .body = {left, top, width, height},
        .pane_count = 1u,
        .vertical = s->vertical != 0u,
        .dual = false,
        .divider_style = PN_LAND_DIVIDER_NONE,
    };
    out->panes[0] = out->body;
    out->panes[1] = (pn_pane_rect_t){0, 0, 0, 0};

    if ((s->comic&PN_COMIC_ON) || !pn_ui_landscape() || !pn_landscape_dual_active()) return;

    pn_landscape_prefs_t lp = pn_landscape_prefs_active();
    int gutter = (int)lp.gutter_px;
    if (gutter < (int)PN_LAND_GUTTER_MIN) gutter = (int)PN_LAND_GUTTER_MIN;
    if (gutter > (int)PN_LAND_GUTTER_MAX) gutter = (int)PN_LAND_GUTTER_MAX;
    gutter &= ~1;

    int bx = left & ~1;
    int bw = (width - (bx - left)) & ~1;
    int pane_w = ((bw - gutter) / 2) & ~1;
    if (pane_w < 180) return;

    int gx = bx + pane_w;
    int rx = (gx + gutter) & ~1;
    pn_pane_rect_t left_pane = {bx, top, pane_w, height};
    pn_pane_rect_t right_pane = {rx, top, pane_w, height};

    out->body = (pn_pane_rect_t){bx, top, (rx + pane_w) - bx, height};
    out->pane_count = 2u;
    out->dual = true;
    out->gutter_x = gx;
    out->gutter_w = rx - gx;
    out->divider_style = lp.divider_style;
    if (s->vertical) {
        // 竖排双栏形态 A（古籍摊开）：右栏为先读页 N，左栏为后读页 N+1。
        // Vertical dual-column Form A (open woodblock spread): right pane = page N, left pane = page N+1.
        out->panes[0] = right_pane;
        out->panes[1] = left_pane;
    } else {
        // 横排双栏：左栏为先读页 N，右栏为后读页 N+1。
        // Horizontal dual-column: left pane = page N, right pane = page N+1.
        out->panes[0] = left_pane;
        out->panes[1] = right_pane;
    }
}

/// 正文和预览均在上下各留一成后绘制中线。/ Inset the hairline by 10% at both ends in reading and preview.
static inline void pn_viewport_draw_hairline(pn_frame_t *frame, int x, int y, int height, int top, int bottom) {
    int pad = (height + 5) / 10;
    if (top < y + pad) top = y + pad;
    if (bottom > y + height - pad) bottom = y + height - pad;
    if (bottom > top) pn_frame_rect(frame, x, top, 1, bottom - top, 7);
}

/// 限定在双栏区域，避开跨栏章头和状态栏。/ Keep the rule clear of spread headings and status bars.
static inline void pn_viewport_draw_divider(pn_frame_t *frame, const pn_viewport_plan_t *plan, int top_y) {
    if (!frame || !plan || !plan->dual || plan->divider_style == PN_LAND_DIVIDER_NONE) return;
    pn_viewport_draw_hairline(frame, plan->gutter_x + plan->gutter_w / 2, 0, frame->height,
                              top_y, plan->body.y + plan->body.h);
}

/// 将屏幕逻辑坐标命中到分栏索引（0 或 1；未命中返回 -1），并输出栏内局部坐标。
/// Hit-test a logical screen point against panes, returning 0 or 1 (-1 if outside) and pane-local coordinates.
static inline int pn_viewport_hit_pane(const pn_viewport_plan_t *plan, int x, int y, int *local_x, int *local_y) {
    if (!plan) return -1;
    for (unsigned i = 0; i < plan->pane_count && i < 2u; i++) {
        pn_pane_rect_t r = plan->panes[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            if (local_x) *local_x = x - r.x;
            if (local_y) *local_y = y - r.y;
            return (int)i;
        }
    }
    return -1;
}
