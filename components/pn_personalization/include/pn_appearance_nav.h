/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
#include "pn_widgets.h"

/// 横屏「字体与界面」的四个一级分类。/ Four peer categories in landscape Fonts & Interface.
typedef enum {
    PN_APPEARANCE_FONTS=0, PN_APPEARANCE_DISPLAY, PN_APPEARANCE_HOME,
    PN_APPEARANCE_SHELF, PN_APPEARANCE_COUNT
} pn_appearance_category_t;
enum { PN_APPEARANCE_NAV=1080, PN_APPEARANCE_BACK=1084, PN_APPEARANCE_CONTENT_X=PN_W_SETTINGS_X };
/// 共享侧栏，选中项沿用表单实黑选中态。/ Shared sidebar with the same ink selection as form controls.
pn_status_t pn_appearance_sidebar(pn_font_t *,pn_frame_t *,pn_appearance_category_t);
/// 返回导航命令，空白为 -1。/ Return a navigation command or -1 for blank space.
int pn_appearance_sidebar_hit(int x,int y);
