/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_font.h"
#include "pn_style.h"

/// 关闭时禁用全部微调，实线禁用线段与间隔。/ Disable all rows when off and dash controls for solid lines.
static inline bool pn_typeset_guide_enabled(const pn_style_t *style,unsigned row){
    unsigned mode=style->reading_line;
    return mode!=0 && (row!=1 || mode==1 || mode==2);
}

enum {
    PN_TYPESET_TAB_BASIC = 0, ///< 基础排版分页（方向与核心参数）/ Basic typesetting tab (direction and core steppers)
    PN_TYPESET_TAB_STYLE = 1, ///< 样式与显示分页（字体、背景、辅助与栏位）/ Style and display tab (fonts, paper, guides and chrome)
    PN_TYPESET_TAB_COUNT = 2  ///< 排版主面板分页数量 / Number of typesetting panel tabs
};

typedef struct {
    bool from_home; ///< 首页快捷入口需原路返回。/ Return to Home when opened by its shortcut.
    bool epub; ///< 本书图片模式 / Book image mode
    const char *book_scope; ///< 单书预览标题，全局传空 / Book preview caption, NULL for global
    pn_font_t *body; ///< 预览借用的正文字体 / Borrowed body face for sample text
    pn_font_t *sample_fallback; ///< 样页的指定备用字体 / Selected fallback for the reading sample
    const char *bar_summary; ///< 当前状态栏摘要 / Active status bar summary
    const char *font_label; ///< 正文字体说明 / Body font description
    const char *notice; ///< 草稿操作反馈 / Draft action feedback
    int selected_command; ///< 当前键盘焦点命令，-1 为无 / Focused command or -1
    uint8_t tab; ///< 当前排版分页（0基础排版，1样式与显示）/ Active typesetting tab (0 basic, 1 style & display)
} pn_typeset_panel_t;
/// 共用排版主面板，绘制预览、预设、分页标签与当前页控件。/ Draw preview, presets, tab bar and active-tab controls.
pn_status_t pn_typeset_panel_draw(pn_font_t *,pn_frame_t *,const pn_style_t *,const pn_typeset_panel_t *);
/// 返回当前分页对应的 PN_SETUI 命令或 -1。/ Return the matching PN_SETUI command for the active tab, or -1.
int pn_typeset_panel_hit(unsigned tab,int x,int y);
/// 绘制排版预览中的阅读线。/ Draw a guide line in a typesetting preview.
void pn_typeset_preview_guide(pn_frame_t *,unsigned,unsigned,int,int,int,int,uint8_t,uint8_t,int,bool);

/// 取当前步进倍率，未指定时使用 ×1。/ Resolve the active multiplier, defaulting to x1.
int pn_margin_step_mult(uint8_t);
/// 选择 ×1/×5/×10（索引 0..2），再点已选项恢复 ×1。/ Select multiplier by index 0..2, tapping again restores x1.
uint8_t pn_margin_step_select(uint8_t current,unsigned choice);
/// 在示意框内标记可见背景范围。/ Mark the visible paper area inside the diagram.
void pn_typeset_paper_diagram(pn_frame_t *frame,const pn_style_t *style,int x,int y,int w,int h);
/// 绘制带实际像素步长的倍率控件。/ Draw the multiplier selector and actual step in pixels.
pn_status_t pn_margin_step_bar(pn_font_t *,pn_frame_t *,int y,int base,uint8_t multiplier);

/// 以当前字体绘制竖排示例 / Draw sample columns in the active font.
pn_status_t pn_typeset_preview_columns(pn_font_t *,pn_frame_t *,const char *,int left,int top,int right,int bottom,int pitch,int step,int indent,const pn_style_t *style);

/// 根据预览排向绘制横线或竖线。/ Paint the guide along the preview writing axis.
void pn_typeset_preview_guide_axis(pn_frame_t *frame,bool vertical,unsigned style,unsigned shade,int x0,int width,int y,int thickness,uint8_t custom_dash,uint8_t custom_gap,int font_pixels,bool follow);
