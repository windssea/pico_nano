/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：各页面共用的绘制控件与设计令牌（对应docs/UI_UX.md第1节）；只绘制，不读写存储或硬件。
 * English: drawing widgets and design tokens shared by all pages (docs/UI_UX.md section 1); drawing only, never touching storage or hardware.
 * 冻结：坐标为684×1216逻辑像素；界面字体固定，动态名称可使用控制层准备的系统补字；仍缺则画方框。
 * Frozen: coordinates are 684×1216 logical pixels; UI font stays fixed, dynamic labels can use system fallback prepared by controllers; remaining missing glyphs draw a box.
 */
#pragma once
#include "pn_font.h"
#include "pn_frame.h"
#include "pn_orientation.h"

/// 全书进度显示一位小数；超出万分比范围代表未知。/ Format book progress to tenths of a percent; out-of-range basis points mean unknown.
void pn_w_book_percent(char *out,size_t capacity,unsigned basis);

#define PN_UI_WIDTH 684 ///< 逻辑宽度 / Logical width
#define PN_UI_HEIGHT 1216 ///< 逻辑高度 / Logical height
#define PN_UI_MARGIN 32 ///< 基本边距 / Basic margin
#define PN_UI_HIT_MIN 88 ///< 最小命中尺寸（297ppi下约7.5mm，规范要求不小于7mm）/ Minimum touch target (about 7.5 mm at 297 ppi; the spec requires at least 7 mm)
#define PN_UI_RADIUS 16 ///< 控件圆角（9u）/ Control radius (9u)
#define PN_UI_CARD_RADIUS 22 ///< 卡片圆角（12u）/ Card radius (12u)
#define PN_UI_CHIP_RADIUS 28 ///< 分段与抽屉圆角（16u）/ Segment and sheet radius (16u)
#define PN_UI_INK 0 ///< 前景黑 / Foreground black
#define PN_UI_RULE 11 ///< 分隔线灰阶（G11）/ Rule shade (G11)
#define PN_UI_STROKE 5 ///< 普通描边（G05 #555555）/ General stroke (G05)
#define PN_UI_CARD_STROKE 4 ///< 分组卡片边框（G04）/ Group card border (G04)
#define PN_UI_SELECT 13 ///< 浅灰阴影与细分隔（G13 #DDDDDD）/ Light shade and fine dividers (G13)
#define PN_UI_ACTIVE 10 ///< 选中状态底色（G10 #AAAAAA）/ Active-state background (G10)
#define PN_UI_SURFACE 14 ///< 雾面卡片（G14 #EEEEEE）/ Fog card surface (G14)
#define PN_UI_MUTED 2 ///< 次要文字（G02 #222222）/ Secondary text (G02)
#define PN_UI_DISABLED 9 ///< 禁用文字与图标 / Disabled text and icons
#define PN_UI_PAPER 15 ///< 背景白 / Background white

typedef enum {
    PN_THEME_DEFAULT, ///< 当前原样 / Original interface
    PN_THEME_PLAIN, ///< 素纸 / Plain paper
    PN_THEME_BOOK, ///< 藏书票 / Bookplate
    PN_THEME_SHEEP, ///< 羊年 / Year of the Sheep
    PN_THEME_COUNT ///< 主题数 / Theme count
} pn_theme_t;
/// 切换管理界面主题，不更改正文字体。/ Apply a UI theme without changing reader fonts.
void pn_w_set_theme(pn_theme_t theme);
/// 当前界面主题 / Active interface theme
pn_theme_t pn_w_theme(void);
/// 绘制非默认主题的控件底板。/ Draw a non-default themed control surface.
void pn_w_theme_box(pn_frame_t *frame,int x,int y,int width,int height,uint8_t edge,bool solid);
/// 在给定中心绘制主题标记。/ Draw a theme ornament at the supplied center.
void pn_w_theme_mark(pn_frame_t *frame,int cx,int cy,int size);
/// 文字水平对齐。/ Horizontal text alignment.
typedef enum {PN_ALIGN_LEFT=0,PN_ALIGN_CENTER,PN_ALIGN_RIGHT} pn_align_t;
/// 按钮样式位。/ Button style bits.
#define PN_W_SELECTED 1u ///< 加粗外框表示当前项或焦点 / Thick outline marks the current item or focus
#define PN_W_DISABLED 2u ///< 灰化文字、图标与描边 / Gray text, icons and borders
#define PN_W_PLAIN 4u ///< 只有文字，不画外框 / Text only, no outline

/// 线条图标编号，绘制见pn_w_icon。/ Line-icon identifiers, drawn by pn_w_icon.
typedef enum {
    PN_ICON_SEARCH=0,PN_ICON_GRID,PN_ICON_LIST,PN_ICON_BACK,PN_ICON_CHEVRON,PN_ICON_SHELF,PN_ICON_TRANSFER,PN_ICON_SETTINGS,
    PN_ICON_TOC,PN_ICON_BOOKMARK,PN_ICON_TYPESET,PN_ICON_REFRESH,PN_ICON_CLOSE,PN_ICON_PLUS,PN_ICON_MINUS,PN_ICON_ARROW,
    PN_ICON_FONT,PN_ICON_IMAGE,PN_ICON_LOCK,PN_ICON_TRASH,PN_ICON_CHECK,PN_ICON_WIFI,PN_ICON_MORE,PN_ICON_IMPORT,PN_ICON_PROGRESS,PN_ICON_HOME,PN_ICON_LOADING,PN_ICON_INFO,PN_ICON_BLUETOOTH,PN_ICON_THEME,PN_ICON_FOLDER,PN_ICON_COUNT
} pn_icon_t;

/// 四个一级页使用同源导航。/ Four root pages share navigation.
typedef enum {PN_NAV_HOME=0,PN_NAV_LIBRARY,PN_NAV_TRANSFER,PN_NAV_SETTINGS} pn_navigation_t;
/// 动态底栏顶边与高度：竖屏1104/112，横屏608/76（纯图标极简底栏）。/ Dynamic bottom-nav top Y and height: 1104/112 in portrait, 608/76 (icon-only minimalist bar) in landscape.
static inline int pn_w_nav_y(void){return pn_ui_landscape()?608:1104;}
static inline int pn_w_nav_h(void){return pn_ui_landscape()?76:112;}
/// 只绘制；字号恢复；命中返回0..3或-1。/ Drawing only; restores font size; hits return 0..3 or -1.
pn_status_t pn_w_navigation(pn_font_t *font,pn_frame_t *frame,pn_navigation_t active);
int pn_w_navigation_hit(int x,int y);

/// 设置备用字体（例如用户的阅读字体）：主UI字体缺字时用同字号画它的字形；NULL取消。字体对象须在取消前保持有效。
/// Set a fallback font (e.g. the user's reading font) used at the same size when the UI font lacks a glyph; NULL clears it. The font must outlive its use.
void pn_w_set_fallback(pn_font_t *font);
/// 系统文字深浅 / Interface text darkness.
void pn_w_set_system_depth(uint8_t depth);
/// 更新管理界面的字号档位。/ Set the text-size preset for management screens.
void pn_w_set_system_size(uint8_t preset);
/// 临时优先采用阅读备用字形，返回之前的字源。/ Prefer the reading fallback for a sample and return the previous face.
pn_font_t *pn_w_reading_fallback(pn_font_t *);
/// 释放 TF 读租约前准备离线菜单字形。/ Prepare offline menu glyphs before relinquishing the card read lease.
void pn_w_handoff_font_prepare(pn_pool_t *pool);
/// 归还菜单字形内存。/ Release offline menu glyphs when returning to normal card access.
void pn_w_handoff_font_close(void);
/// 控制层持有的界面补字作用域；初始全零，禁止复制活动对象。/ Controller-owned UI glyph scope; initially zero, never copy a live object.
typedef struct {
    pn_font_t resident; ///< 内置中文引擎，必要时初始化 / Resident Chinese engine, initialized when needed
    pn_font_t *previous_system,*previous_external; ///< 嵌套前的借用字体 / Borrowed fonts before nesting
    unsigned depth; ///< 配对嵌套深度 / Paired nesting depth
    bool active; ///< 已建立作用域 / Scope established
} pn_w_font_scope_t;
/// 绘制前由控制层准备：固定内置中文先于外置补字，不读取外置文件。/ Prepare in the controller before drawing: resident Chinese precedes external fallback; no external files are opened.
pn_status_t pn_w_font_scope_begin(pn_w_font_scope_t *scope,pn_pool_t *pool,pn_font_t *external);
/// 恢复外层借用并释放本次引擎，幂等。/ Restore outer borrowing and release this engine idempotently.
void pn_w_font_scope_end(pn_w_font_scope_t *scope);
/// 以当前字号量一行文字的像素宽度；缺字按一个字号宽计。
/// Measure one line in pixels at the current size; missing glyphs count as one em.
pn_status_t pn_w_text_width(pn_font_t *font,const char *utf8,int *width);
/// 绘制输入末尾与光标，宽度含光标。/ Draw the input suffix and caret within the given width.
pn_status_t pn_w_input_text(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width);
/// 画一行文字。baseline为基线y；max_width>0且放不下时以“...”截断；对齐相对[x,x+max_width]（max_width为0时相对x）。
/// Draw one line. baseline is the y of the baseline; with max_width>0 overflowing text is cut with "..."; alignment is within [x,x+max_width] (relative to x when max_width is 0).
pn_status_t pn_w_text(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int max_width,pn_align_t align);
/// 带样式的单行文字：ink为墨色灰阶（0黑，2为次要说明），bold为加粗。/ Styled single line: ink is the gray level (0 black, 2 for secondary notes) and bold thickens strokes.
pn_status_t pn_w_text_ex(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int max_width,pn_align_t align,uint8_t ink,bool bold);
/// 带显式斜体的预览文本。/ Preview text with explicit synthetic italic styling.
pn_status_t pn_w_text_slant_ex(pn_font_t *,pn_frame_t *,const char *,int,int,int,pn_align_t,uint8_t,bool bold,bool italic);
/// 带样式的折行文字。/ Styled wrapped text.
pn_status_t pn_w_text_lines_ex(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,uint8_t ink,bool bold);
/// 带样式的逐行居中折行，used可为NULL；复用同一UTF8断行与省略规则。/ Styled wrapping centered per line, with optional used count; shares UTF-8 wrapping and ellipsis rules.
pn_status_t pn_w_text_lines_centered_ex(pn_font_t *,pn_frame_t *,const char *,int,int,int,unsigned,int,uint8_t,bool,unsigned *used);
/// 按同一断行规则量实际行数，不生成字形像素或分配画布。/ Measure actual wrapped lines with identical rules, without rasterizing glyphs or allocating a canvas.
pn_status_t pn_w_text_lines_measure_ex(pn_font_t *,const char *,int width,unsigned max_lines,bool bold,unsigned *used);
/// 按是否加粗量宽度。/ Measure width for regular or bold text.
pn_status_t pn_w_text_width_ex(pn_font_t *font,const char *utf8,bool bold,int *width);
/// 按字符折行最多max_lines行，行距pitch；放不下时末行以“...”截断。used可为NULL，返回实际行数。
/// Wrap by character into at most max_lines lines spaced by pitch; the last line is cut with "..." on overflow. used may be NULL and returns the line count.
pn_status_t pn_w_text_lines(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,unsigned *used);
/// 同pn_w_text_lines，另给首行缩进（像素）与每字额外字距（26.6）；用于按草稿排版参数预览段落。
/// Like pn_w_text_lines, plus a first-line indent (pixels) and extra per-character tracking (26.6); used to preview a paragraph with draft typesetting values.
pn_status_t pn_w_text_flow(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,int first_indent,int tracking_64,unsigned *used);
/// 矩形外框，thickness向内。/ Rectangle outline growing inward.
void pn_w_outline(pn_frame_t *frame,int x,int y,int width,int height,int thickness,uint8_t shade);
/// 圆角矩形外框，radius会被限制到短边一半。/ Rounded outline, radius clamped to half the short side.
void pn_w_round_outline(pn_frame_t *frame,int x,int y,int width,int height,int radius,int thickness,uint8_t shade);
/// 画带文字的圆角按钮，文字居中；字号由调用者先设定。
/// Draw a rounded button with centered text; the caller sets the font size first.
pn_status_t pn_w_button(pn_font_t *font,pn_frame_t *frame,const char *label,int x,int y,int width,int height,unsigned style);
#define PN_UI_LOADING_HEIGHT 320 ///< 含上下留白的等待框高度 / Waiting panel height including vertical padding
/// 熊猫等待画面，y<0时居中，percent仅表示真实进度，恢复字号。/ Panda waiting view; y<0 centers it; percent is measured progress only; restores font size.
pn_status_t pn_w_loading(pn_font_t *font,pn_frame_t *frame,const char *title,const char *detail,int percent,int y);
/// 同一画面的四个吃竹子姿态；只绘制，刷新时机由控制层决定。/ Four bamboo-eating poses of the same view; drawing only, controllers schedule presentation.
pn_status_t pn_w_loading_phase(pn_font_t *font,pn_frame_t *frame,const char *title,const char *detail,int percent,int y,unsigned phase);
/// 原创64×36像素熊猫竹林，整数4倍绘制为256×144；无解码或堆分配。/ Original 64x36 pixel panda grove drawn at integer 4x scale, 256x144; no decoding or allocation.
void pn_w_loading_panda(pn_frame_t *frame,int x,int y,unsigned phase);
/// 仅替换等待插画区域，y 为框顶，负值时整框居中。/ Replace only the artwork; y is the panel top, negative to center the panel.
void pn_w_loading_pose(pn_frame_t *frame,int y,unsigned phase);
/// 低频动画时钟，控制层持有；不触碰画布或硬件。/ Slow animation clock owned by controllers; touches neither canvas nor hardware.
typedef struct {
    uint64_t last_ms; ///< 上一次获准刷新时刻 / Last admitted presentation time
    unsigned phase; ///< 当前姿态0..3 / Current pose 0..3
    bool active; ///< 本次等待允许动画 / Animation is enabled for this wait
    bool advanced; ///< 已呈现首次低头 / Has admitted the initial bite
} pn_loading_motion_t;
/// 新等待从静止姿态开始，100ms后可尝试首次低头；任务完成不等待动画。/ Start at rest; admit the initial bite after 100ms, without holding completed work for animation.
void pn_loading_motion_begin(pn_loading_motion_t *motion,uint64_t now_ms);
/// 首次后以750ms间隔推进一个姿态，不追赶漏帧；失败由控制层关闭active。/ After the initial bite, advance one pose at 750ms intervals without catch-up; controllers disable active on failure.
bool pn_loading_motion_poll(pn_loading_motion_t *motion,uint64_t now_ms);
/// 底栏：count个等宽入口，active高亮上沿；disabled位图中为1的入口灰化。
/// Bottom bar: equal entries with an active top edge; disabled entries are gray.
pn_status_t pn_w_tabbar(pn_font_t *font,pn_frame_t *frame,const char *const *labels,unsigned count,unsigned active,unsigned disabled,int y,int height);
/// 带图标的底栏：每项图标在上、文字在下，当前项图标后有浅灰胶囊；icons为NULL时退回纯文字样式。
/// Bottom bar with icons: icon above label, a light-gray pill behind the current icon; plain text style when icons is NULL.
pn_status_t pn_w_tabbar_icons(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const pn_icon_t *icons,unsigned count,unsigned active,unsigned disabled,int y,int height);
/// 底栏命中：返回入口序号，空白-1。/ Bottom-bar hit test: entry index or -1.
int pn_w_tabbar_hit(unsigned count,int y,int height,int x,int hit_y);

#define PN_W_HEADER_H 128 ///< 页面顶栏高度（含分隔线）/ Page header height including its rule
#define PN_W_LAND_HEADER_H 80 ///< 横屏状态与标题共行高度 / Shared landscape status and title row height
#define PN_W_ROW_H 88 ///< 列表行高度 / List row height
/// 页面顶栏：左侧“< 返回”文字，居中标题，右侧可选的圆角主按钮；底部细线。字号由本函数设定并在返回前还原。
/// Page header: "< back" text on the left, a centered title and an optional rounded primary button on the right; a thin rule below. The font size is set here and restored on return.
pn_status_t pn_w_header(pn_font_t *font,pn_frame_t *frame,const char *back,const char *title,const char *action);
/// 状态带时间（"HH:MM"，NULL或空则不显示）与无线连接状态。/ Status-band clock ("HH:MM"; hidden when NULL or empty) and wireless connection state.
void pn_w_set_clock(const char *hhmm);
void pn_w_set_wifi(bool connected);
/// 只读状态带快照，供保留画布的页面识别实时变化。/ Read-only status-band snapshot for retained canvases to detect live changes.
typedef struct {
    int battery; ///< 实际显示的百分比，负数未知 / Displayed percentage, negative when unknown
    char clock[8]; ///< 实际显示的短时间字符串 / Displayed short clock string
    bool wifi; ///< 当前连接图标 / Current connection icon
    bool charging; ///< PMU确认正在充电，充满/未知为false / PMU-confirmed active charging; false for full or unknown
} pn_w_status_snapshot_t;
/// 不读硬件、不修改状态，返回控制层已提供的显示值。/ Return controller-supplied display values without hardware reads or state changes.
pn_w_status_snapshot_t pn_w_status_snapshot(void);
/// 拟玻璃面板：静态下沿灰影＋雾面＋细描边。/ Faux-glass panel: a static under-edge shade, fog surface and hairline.
void pn_w_glass(pn_frame_t *frame,int x,int y,int width,int height,int radius);
#define PN_W_BRAND_MAX 64 ///< 状态带左上角自定义文案上限（含NUL）/ Max length of custom top-left status label (including NUL)
/// 设置/读取全局状态带左上角文案（NULL或空串回退产品名PicoNano）；所有使用状态带的页面同步生效。
/// Set or read global top-left status-band label (NULL or empty falls back to PicoNano); applies across every page using the status band.
void pn_w_set_brand(const char *text);
const char *pn_w_brand(void);
/// 状态带（y=0..49）：左侧全局自定义文案或产品名，右侧时间/无线/电量。/ Status band (y=0..49): global custom label or product name on the left, clock/wifi/battery on the right.
pn_status_t pn_w_status(pn_font_t *font,pn_frame_t *frame);
/// 带显式左侧文案的状态带（空或NULL时使用全局自定义文案或回退PicoNano）。/ Status band with explicit left text (empty/NULL uses global custom label or falls back to PicoNano).
pn_status_t pn_w_status_named(pn_font_t *font,pn_frame_t *frame,const char *left_text);
/// 设置/读取状态带电量（0–100，<0表示未知不显示）。/ Set or read the status-band battery (0–100, negative means unknown and hidden).
void pn_w_set_battery(int percent);
int pn_w_battery_level(void);
/// 设置已确认的充电状态；只更新绘制快照，不读硬件。/ Set confirmed charging state in the draw snapshot without hardware reads.
void pn_w_set_charging(bool charging);
/// 分段控件：count个等宽格，selected为黑底白字，notes可为NULL（每格第二行说明）。/ Segmented control with count equal cells, selected drawn white on black; notes may be NULL (a second line per cell).
pn_status_t pn_w_segments(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const char *const *notes,unsigned count,int selected,int y,int height);
/// 指定横向区域内绘制分段控件。/ Paint a segmented control inside explicit horizontal bounds `(track_x, track_w)`.
pn_status_t pn_w_segments_in(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const char *const *notes,unsigned count,int selected,int track_x,int y,int track_w,int height,bool disabled);
/// 带禁用弱化态的分段控件：disabled为真时整组置灰弱化且仍清晰可读。/ Segmented control with dimmed disabled visual state that stays readable on e-ink.
pn_status_t pn_w_segments_ex(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const char *const *notes,unsigned count,int selected,int y,int height,bool disabled);
/// 分段命中：格序号，空白-1。/ Segment hit: cell index, or -1.
int pn_w_segments_hit(unsigned count,int y,int height,int x,int hit_y);
/// 指定横向区域的分段命中：格序号，空白-1。/ Segment hit inside explicit `(track_x, track_w)`: cell index, or -1.
int pn_w_segments_hit_in(unsigned count,int track_x,int y,int track_w,int height,int x,int hit_y);
typedef struct {
    int x,y,w,h; ///< 表单行矩形 / Form row rectangle
    int label_w; ///< 左侧标签列宽 / Left label column width
} pn_w_form_row_t;
/// 绘制单行标签和分段选项，文字基线居中；disabled 为真时标签与选项统一置灰弱化。
/// Draw a form label and segmented choice on one centered baseline; dims label and segments when disabled.
pn_status_t pn_w_form_choice_ex(pn_font_t *,pn_frame_t *,pn_w_form_row_t,const char *,const char *const *,unsigned,int,bool disabled);
/// 绘制单行标签和分段选项，文字基线居中。/ Draw a form label and segmented choice on one centered baseline.
pn_status_t pn_w_form_choice(pn_font_t *,pn_frame_t *,pn_w_form_row_t,const char *,const char *const *,unsigned,int);
/// 仅控制区接受点按，按绘制边界分段。/ Accept taps inside the control using the drawn segment boundaries.
int pn_w_form_choice_hit(pn_w_form_row_t,unsigned,int x,int y);
#define PN_W_TABS_X PN_UI_MARGIN ///< 共享顶部分页签左边界 / Shared top tab bar left edge
#define PN_W_TABS_W (PN_UI_WIDTH-2*PN_UI_MARGIN) ///< 共享顶部分页签总宽（620px）/ Shared top tab bar width (620 px)
#define PN_W_TABS_Y 138 ///< 共享顶部分页签默认顶边（紧随顶栏细线下方）/ Default top Y of shared top tab bar below header rule
#define PN_W_TABS_H 74 ///< 共享顶部分页签视觉高度（74px，配合上下触控容差达82px）/ Shared top tab bar visual height (74 px; 82 px with vertical hit forgiveness)
#define PN_W_TABS_HIT_PAD 4 ///< 共享顶部分页签上下触控容差（像素，上沿不越过顶栏）/ Vertical touch forgiveness for shared top tab bar (px, clamped below header)
/// 共享顶部分页签（2或4页签）：圆角浅灰底槽、墨黑选中胶囊配加粗白字，disabled_mask按位灰化禁用项。
/// Shared top tab bar (2 or 4 tabs): rounded light-gray track, solid ink active capsule with bold white text, and bitmask-dimmed disabled tabs.
pn_status_t pn_w_tabs_ex(pn_font_t *font,pn_frame_t *frame,const char *const *labels,unsigned count,unsigned active,unsigned disabled_mask,int y,int height);
/// 共享顶部分页签（全部可用）。/ Shared top tab bar with all tabs enabled.
pn_status_t pn_w_tabs(pn_font_t *font,pn_frame_t *frame,const char *const *labels,unsigned count,unsigned active,int y,int height);
/// 共享顶部分页签命中：返回0..count-1或-1；disabled_mask置位的页签返回-1。/ Shared top tab bar hit test: returns 0..count-1 or -1; disabled tabs return -1.
int pn_w_tabs_hit_ex(unsigned count,unsigned disabled_mask,int y,int height,int x,int hit_y);
int pn_w_tabs_hit(unsigned count,int y,int height,int x,int hit_y);
/// 引导说明横条：圆角雾面底、左侧细竖条、信息图标与自动居中折行说明（只绘制）。
/// Guidance callout banner: rounded fog surface, left vertical accent bar, info icon and vertically centered wrapped copy (drawing only).
pn_status_t pn_w_callout(pn_font_t *font,pn_frame_t *frame,const char *text,int y,int height,unsigned max_lines);
/// 顶栏命中：1返回，2右侧按钮，0空白。has_action为假时右侧不命中。/ Header hit test: 1 back, 2 the right button, 0 blank; no right-side hit when has_action is false.
int pn_w_header_hit(int x,int y,bool has_action);
/// 设置页头避开品牌带和标题，横屏沿用合并页头。/ Exclude status and title on portrait settings, preserve merged landscape headers.
int pn_w_settings_header_hit(int x,int y,bool has_action);
/// 小节标题（28px，下方细线）。baseline是文字基线。/ Section title (28 px with a rule below); baseline is the text baseline.
pn_status_t pn_w_section(pn_font_t *font,pn_frame_t *frame,const char *title,int baseline);
#define PN_ROW_CHEVRON 1u ///< 行尾画箭头 / Chevron at the end of the row
#define PN_ROW_ON 2u ///< 行尾画“开”的开关 / A toggle in the on position
#define PN_ROW_OFF 4u ///< 行尾画“关”的开关 / A toggle in the off position
#define PN_ROW_ROOT_TEXT 8u ///< 一级设置与传书行使用同一字号 / Shared label and subtitle sizes on Settings and Transfer
#define PN_ROW_BADGE 16u ///< 将行末值绘成状态徽章并为其留宽 / Draw the trailing value as a badge and reserve its width
#define PN_W_ROOT_LABEL_PX 27 ///< 一级菜单主文字 / Root menu label size
#define PN_W_ROOT_NOTE_PX 21 ///< 一级菜单副文字 / Root menu subtitle size
#define PN_W_ROOT_CARD_Y 182 ///< 首个菜单卡片顶边 / Top of the first root menu card
/// 绘制设置或传书一级页的大标题。/ Draw the title of the Settings or Transfer root tab.
pn_status_t pn_w_root_title(pn_font_t *font,pn_frame_t *frame,const char *title);
/// 带前置图标（icon<0则无）与行尾开关/箭头的列表行；value为空则不画值。/ List row with an optional leading icon (none when icon<0) and a trailing toggle or chevron; no value is drawn when value is empty.
pn_status_t pn_w_row_icon(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,int icon,unsigned flags,int y);
/// 开关控件，64×36，(x,y)为左上角。/ Toggle control, 64×36 with (x,y) its top-left corner.
void pn_w_toggle(pn_frame_t *frame,int x,int y,bool on);
/// 列表行：左侧名称，右侧值；chevron为真时右端画“>”，行底有细线。y为行顶。字号由本函数设定并还原。
/// List row: name on the left and a value on the right; chevron draws ">" at the far right; a thin rule closes the row. y is the row top. The font size is set here and restored.
pn_status_t pn_w_row(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,bool chevron,int y);

/// 抗锯齿图元（浮点像素坐标，覆盖率混合进4bpp灰阶）。/ Anti-aliased primitives (float pixel coordinates, coverage-blended into 4 bpp grays).
void pn_w_line(pn_frame_t *frame,float x0,float y0,float x1,float y1,float width,uint8_t shade); ///< 圆头线段 / Line segment with round caps
void pn_w_dot(pn_frame_t *frame,float cx,float cy,float radius,uint8_t shade); ///< 实心圆 / Filled circle
void pn_w_ring(pn_frame_t *frame,float cx,float cy,float radius,float width,uint8_t shade); ///< 圆环 / Circle outline
void pn_w_round_fill(pn_frame_t *frame,int x,int y,int width,int height,int radius,uint8_t shade); ///< 圆角实心矩形 / Filled rounded rectangle
void pn_w_round_stroke(pn_frame_t *frame,int x,int y,int width,int height,int radius,float thickness,uint8_t shade); ///< 圆角描边（向内）/ Rounded outline growing inward
/// 把圆角矩形内的像素反相（黑白互换，边缘抗锯齿）：先按白底画文字再反相，得到实心黑按钮上的白字。
/// Invert the pixels inside a rounded rectangle (black and white swap, edges anti-aliased): draw text on white first, then invert to get white text on a solid black button.
void pn_w_invert_round(pn_frame_t *frame,int x,int y,int width,int height,int radius);
/// 把矩形四角圆角以外的部分涂成paper，使位图（封面）显出圆角。/ Paint the area outside the rounded corners with paper so a bitmap (a cover) shows rounded corners.
void pn_w_mask_corners(pn_frame_t *frame,int x,int y,int width,int height,int radius,uint8_t paper);

/// 线条图标集（等线宽、圆头、抗锯齿，docs/UI_UX.md第1节）。size为外框边长（≥16），(x,y)为左上角，线宽随尺寸。
/// Line-icon set (even stroke, round caps, anti-aliased, docs/UI_UX.md section 1). size is the outer side (≥16), (x,y) the top-left corner; stroke scales with size.
void pn_w_icon(pn_frame_t *frame,pn_icon_t icon,int x,int y,int size,uint8_t shade);
/// 设置列表使用设计稿的同尺寸图标。/ Use atlas icons for the settings list.
void pn_w_settings_glyph(pn_frame_t *frame,pn_icon_t icon,int x,int y);
/// 电池：圆角外框加电量条，percent为0–100。/ Battery: rounded body plus a level bar, percent 0–100.
void pn_w_battery(pn_frame_t *frame,int x,int y,int width,int height,int percent,uint8_t shade);
/// 充电时电池内部显示静态闪电，否则显示原电量条；百分比由调用方在外侧绘制。/ Show a static bolt inside the charging battery, otherwise its level bar; callers draw percentage outside.
void pn_w_battery_status(pn_frame_t *frame,int x,int y,int width,int height,int percent,bool charging,uint8_t shade);
void pn_w_icon_search(pn_frame_t *frame,int x,int y,int size); ///< 放大镜 / Magnifier
void pn_w_icon_grid(pn_frame_t *frame,int x,int y,int size); ///< 宫格 / Grid squares
void pn_w_icon_list(pn_frame_t *frame,int x,int y,int size); ///< 列表 / List lines

#define PN_W_CARD_ROW_H 100 ///< 卡片行高度 / Card row height
/// 分组标题（卡片上方的小字）。/ Group title, small text above a card.
pn_status_t pn_w_group(pn_font_t *font,pn_frame_t *frame,const char *title,int baseline);
/// 在指定栏内绘制同样的分组标题。/ Draw the same section heading inside a specific column.
pn_status_t pn_w_group_in(pn_font_t *,pn_frame_t *,const char *,int x,int width,int baseline);
/// 画rows行高的白底圆角卡片和清晰边框，y为卡片上沿；再逐行调用pn_w_card_row。
/// Draw a white rounded card with a clear border for rows rows; y is its top; follow with pn_w_card_row per row.
void pn_w_card(pn_frame_t *frame,int y,int rows);
/// 在指定矩形绘制白底圆角卡片，供横屏双栏布局复用。/ Draw a white rounded card in an explicit rectangle for landscape two-column layouts.
void pn_w_card_rect(pn_frame_t *frame,int x,int y,int w,int h);
/// 卡片内的一行：可选图标方块、标题、副标题、右值，行尾箭头或开关；last为真时不画分隔线。
/// One row inside a card: optional icon tile, title, subtitle, value and a trailing chevron or toggle; no divider when last.
pn_status_t pn_w_card_row(pn_font_t *font,pn_frame_t *frame,const char *label,const char *subtitle,const char *value,int icon,unsigned flags,int y,bool last);
/// 在指定矩形内绘制卡片行，供横屏双栏卡片复用。/ Draw one card row inside an explicit rectangle for landscape two-column cards.
pn_status_t pn_w_card_row_rect(pn_font_t *font,pn_frame_t *frame,const char *label,const char *subtitle,const char *value,int icon,unsigned flags,int x,int y,int w,int row_h,bool last);

/// 横屏设置侧栏的正文范围。/ Content bounds beside the landscape settings sidebar.
enum { PN_W_SETTINGS_X=292, PN_W_SETTINGS_W=892, PN_W_SIDE_BACK=-2 };
/// 绘制返回和同级分类，调用方提供状态带。/ Draw back and peer categories below the caller's status strip.
pn_status_t pn_w_sidebar(pn_font_t *,pn_frame_t *,const char *back,const char *const *labels,unsigned count,unsigned active,unsigned disabled);
/// 返回分类下标、PN_W_SIDE_BACK 或空白 -1。/ Return an index, PN_W_SIDE_BACK or -1 on gaps.
int pn_w_sidebar_hit(unsigned count,unsigned disabled,int x,int y);
/// 横屏使用侧栏和标题，竖屏保留页签。/ Landscape sidebar and heading, portrait tabs.
pn_status_t pn_w_settings_group(pn_font_t *,pn_frame_t *,const char *title,const char *const *labels,unsigned count,unsigned active,unsigned disabled);
/// 只匹配分类，返回由所在页面处理。/ Match only categories. The owning page handles back.
int pn_w_settings_group_hit(unsigned count,unsigned disabled,int x,int y);

/// 重置与其他次操作使用浅底。/ Use a subdued header button for secondary actions.
pn_status_t pn_w_reset_header(pn_font_t *,pn_frame_t *,const char *back,const char *title,const char *reset);

/// 核验作用域是否位于栈顶。/ Check whether the owner may retire its scope.
bool pn_w_font_scope_top(const pn_w_font_scope_t *);
