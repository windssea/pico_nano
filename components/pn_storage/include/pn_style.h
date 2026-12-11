/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：逐书排版配置载荷，字体文件选择另由字体管理负责。
 * English: per-book typesetting payload; font-file selection belongs to font management.
 * 冻结：不存页码、不改位置；无效/未知配置不猜默认。
 * Frozen: no page numbers or position changes; never guess defaults for invalid or unknown configuration.
 */
#pragma once
#include "pn_chapter_style.h"
#include "pn_progress.h"
#include "pn_reading_background.h"
#include "pn_input_prefs.h"
#include <stddef.h>
#include <string.h>

#define PN_STYLE_BODY_MAX_PIXELS 128 ///< 最大正文字号，与字体引擎上限一致 / Maximum body size supported by the font engine
#define PN_STYLE_BG_VERTICAL_MIN (-200) ///< 背景上下边距下限 / Minimum vertical paper margin
#define PN_STYLE_BG_HORIZONTAL_MIN (-160) ///< 背景左右边距下限 / Minimum horizontal paper margin
#define PN_STYLE_VERTICAL_MARGIN_MAX 400 ///< 正文和背景上下边距上限 / Maximum vertical text and paper margins
#define PN_WEIGHT_MIN (-4) ///< 最细字重 / Lightest weight
#define PN_WEIGHT_MAX 12 ///< 最粗字重 / Heaviest weight
#define PN_WEIGHT_COARSE_STEP 4 ///< 每个旧档位的微调步数 / Fine steps in one legacy level
/// 标题或强调字沿用旧粗体相对正文的增量。/ Preserve the legacy bold increment for chapters and emphasis.
static inline int pn_style_bold_weight(int base){
    if(base<0)return PN_WEIGHT_COARSE_STEP;
    return base+PN_WEIGHT_COARSE_STEP>PN_WEIGHT_MAX?PN_WEIGHT_MAX:base+PN_WEIGHT_COARSE_STEP;
}
#define PN_STYLE_MIN_BODY_HEIGHT 200 ///< 阅读区最小高度 / Minimum reading viewport height
typedef struct {
    uint16_t pixels; ///< 正文28..128px / Body 28..128 px
    uint16_t line_percent; ///< 行距100..220百分比 / Line spacing 100..220 percent
    uint16_t gap_percent; ///< 段距0..100字号百分比 / Paragraph gap 0..100 percent of size
    uint16_t indent_em; ///< 首行0..2个em / First-line zero through two em
    uint16_t margin; ///< 左边距（旧记录同时作为右边距），0..160偶数像素 / Left margin (also right margin in legacy records), even 0..160 px
    uint16_t gl_before_clear; ///< 历史字段仅兼容读写，不控制刷新 / Legacy field retained for record compatibility, never controls refresh
    int16_t tracking_percent; ///< 字间距-20..50字号百分比 / Tracking -20 through 50 percent of body size
    uint16_t reading_line; ///< 阅读线：0关闭、1虚线、2点线、3实线 / Reading guide: off, dashed, dotted or solid
    int16_t reading_line_offset; ///< 阅读线上下位置-8..8px，2px一步 / Guide vertical offset -8..8 px in 2 px steps
    uint16_t reading_line_shade; ///< 阅读线深浅：0浅、1中、2深、3黑；旧记录为0 / Guide darkness: light, medium, dark or black; legacy records load as light
    int16_t weight; ///< 数值字重 -4..12，0 为字体原笔画 / Numeric weight -4..12, zero for the original outline
    uint16_t clarity; ///< 清晰度0标准、1清晰、2锐利、3黑白；只改字形边缘灰阶，不改分页，旧记录为0 / Sharpness: standard, clear, sharp or black-and-white; changes glyph edge grays only, never pagination; legacy records load as 0
    bool vertical; ///< 从右向左直排 / Vertical right-to-left flow
    uint16_t background; ///< 持久背景ID：0无、4竹影、7纯色中；旧1..8读取时仅移除款回退无，不改变分页 / Persistent paper ID: None 0, bamboo 4, texture 7; retired legacy IDs 1..8 load as None without changing pagination
    char background_name[PN_BACKGROUND_NAME_MAX]; ///< 外部背景单文件名，内置时全零 / External paper basename, all zero for built-ins
    pn_book_id_t background_identity; ///< 外部背景完整源摘要，内置时全零 / Full external-source digest, all zero for built-ins
    uint16_t hide_images; ///< 0默认显示书内图片，1仅保留占位，不解码图片 / Zero shows book images by default; one keeps placeholders without image decoding
    uint16_t hide_bars; ///< 0默认显示上下栏，1隐藏状态栏与页脚 / Zero shows top/bottom bars by default; one hides status bar and footer
    uint16_t margin_top; ///< 正文上边距0..400偶数像素 / Even body top margin 0..400 px
    uint16_t margin_bottom; ///< 正文下边距0..400偶数像素 / Even body bottom margin 0..400 px
    int16_t margin_right_delta; ///< 正文右边距相对左边距偏移（偶数，0表示与左边距相同）/ Even right-margin delta relative to left margin (zero means symmetric)
    int16_t bg_margin_top; ///< 阅读背景上边距（偶数像素） / Even reading-background top margin in pixels
    int16_t bg_margin_bottom; ///< 阅读背景下边距（偶数像素） / Even reading-background bottom margin in pixels
    int16_t bg_margin_left; ///< 阅读背景左边距（偶数像素） / Even reading-background left margin in pixels
    int16_t bg_margin_right; ///< 阅读背景右边距（偶数像素） / Even reading-background right margin in pixels
    uint8_t reading_line_thickness_extra; ///< 阅读线额外粗细0..2（有效粗细1..3px）/ Extra guide thickness 0..2 (effective 1..3 px)
    uint8_t reading_line_follow; ///< 阅读线跟随字体：0通栏固定、1随文字起止与字底/字号自适应 / Guide font-follow: 0 full-width, 1 follow ink span and font metrics
    uint8_t chapter_scale_percent; ///< 正文章节标题相对字号：0默认（EPUB 125%/TXT同正文），或100..180（步进5）/ Chapter heading relative scale: 0 default, or 100..180 in 5% steps
    uint8_t chapter_align; ///< 正文章节标题对齐：0默认、1左对齐、2居中、3右对齐 / Chapter heading alignment: 0 default, 1 left, 2 center, 3 right
    uint8_t chapter_bold; ///< 正文章节标题加粗：0默认、1加粗 / Chapter heading bold: 0 default, 1 bold
    uint8_t chapter_gap; ///< 正文章节标题段后间距：0默认、1紧凑、2宽松、3宽敞 / Chapter heading trailing gap: 0 default, 1 compact, 2 loose, 3 wide
    uint8_t footer_title_mode; ///< 页脚左侧名称：0默认、1章节名、2书名、3隐藏名称 / Footer left title: 0 default, 1 chapter name, 2 book title, 3 hidden
    uint8_t footer_font_pixels; ///< 页脚字号：0默认26px，或20..30偶数像素 / Footer font size: 0 default (26 px), or even 20..30 px
    uint8_t reading_line_dash; ///< 虚线自定义长度：0自动，或4..40偶数像素 / Custom dash length: 0 auto, or even 4..40 px
    uint8_t reading_line_gap; ///< 虚线/点线自定义间隔：0自动，或4..40偶数像素 / Custom dash/dot gap: 0 auto, or even 4..40 px
    uint8_t chapter_style; ///< 章节装饰的持久编号 / Persistent chapter design ID
    uint8_t chapter_italic; ///< 章节标题斜体 / Slanted chapter heading
    uint8_t chapter_face; ///< 章节字体：0正文、1备用优先、2内置中文优先 / Heading font: 0 body, 1 fallback first, 2 resident CJK first
    uint8_t quote_flags; ///< 引号与引用的启用、加粗、斜体标志 / Enable, bold and slant flags for quotations
    uint8_t quote_face; ///< 引号字体，取值同章节字体 / Quote font, using the heading font choices
    uint8_t quote_scale_percent; ///< 引号相对字号，0跟随正文或80..140步进5 / Quote scale: 0 uses body size, or 80..140 in steps of 5
    pn_book_id_t chapter_font; ///< 已选标题字体引用，全零使用内置优先级 / Selected heading font reference; all zero uses built-in priority
    pn_book_id_t quote_font; ///< 已选引号字体引用，全零使用内置优先级 / Selected quote font reference; all zero uses built-in priority
} pn_style_t;
/// 判断是否选择了字体文件。/ Whether a font file was selected.
static inline bool pn_style_font_selected(const pn_book_id_t *id){const pn_book_id_t zero={0};return memcmp(id,&zero,sizeof zero)!=0;}
enum {
    PN_STYLE_QUOTE_ENABLED=1, ///< 启用引号格式 / Enable quote formatting
    PN_STYLE_QUOTE_BOLD=2, ///< 引号文字加粗 / Bold quote text
    PN_STYLE_QUOTE_ITALIC=4 ///< 引号文字斜体 / Slant quote text
};
/// 打包新增排版字段供存储和布局键使用。/ Pack new typography fields for storage and layout identity.
static inline unsigned pn_style_type_options(const pn_style_t *s){
    unsigned quote_scale=s->quote_scale_percent?1u+(s->quote_scale_percent-80u)/5u:0;
    return (s->chapter_style?1u:0u) | (s->chapter_style>1?(unsigned)s->chapter_style<<13:0u) | ((unsigned)s->chapter_italic<<1) | ((unsigned)s->chapter_face<<2) |
        ((unsigned)s->quote_flags<<4) | ((unsigned)s->quote_face<<7) | (quote_scale<<9);
}
/// 引号文字字号，按正文比例取整。/ Quote text size, rounded from the body-size ratio.
static inline int pn_style_quote_pixels(const pn_style_t *s){int px=s->quote_scale_percent?(s->pixels*s->quote_scale_percent+50)/100:s->pixels;return px>PN_STYLE_BODY_MAX_PIXELS?PN_STYLE_BODY_MAX_PIXELS:px;}
/// 调整全局或单书标题与引号字段，控件顺序共用。/ Adjust a shared chapter or quote control in a global or per-book draft.
pn_status_t pn_style_adjust_type(pn_style_t *style,unsigned field,bool increase);
/// 字体优先级的界面标签。/ Display label for a font preference.
const char *pn_style_face_label(unsigned face);
/// 有效阅读线粗细、章节字号与页脚字号辅助。/ Helpers for effective guide thickness, chapter heading scale and footer size.
static inline int pn_style_guide_thickness(const pn_style_t *s){return 1+(s && s->reading_line_thickness_extra<=2u?(int)s->reading_line_thickness_extra:0);}
static inline int pn_style_chapter_scale(const pn_style_t *s){return (s && s->chapter_scale_percent)?(int)s->chapter_scale_percent:125;}
static inline int pn_style_footer_pixels(const pn_style_t *s){return (s && s->footer_font_pixels)?(int)s->footer_font_pixels:26;}
static inline bool pn_style_has_chapter_body(const pn_style_t *s){return s && (s->chapter_scale_percent || s->chapter_align || s->chapter_bold || s->chapter_gap || s->chapter_style || s->chapter_italic || s->chapter_face || pn_style_font_selected(&s->chapter_font));}
static inline bool pn_style_has_extended_v2(const pn_style_t *s){return s && (s->tracking_percent<0 || s->reading_line_thickness_extra || s->reading_line_follow || s->chapter_scale_percent || s->chapter_align || s->chapter_bold || s->chapter_gap || s->footer_title_mode || s->footer_font_pixels);}
static inline bool pn_style_has_extended_v3(const pn_style_t *s){return s && (s->reading_line==3u || s->reading_line_dash || s->reading_line_gap);}
/// 有效四周边距与正文区域几何辅助。/ Helpers for effective four-side margins and body viewport geometry.
static inline int pn_style_margin_left(const pn_style_t *s){return s?(int)s->margin:32;}
static inline int pn_style_margin_right(const pn_style_t *s){return s?(int)s->margin+(int)s->margin_right_delta:32;}
static inline int pn_style_margin_top(const pn_style_t *s){return s && s->vertical && !s->margin_top?64:s?(int)s->margin_top:0;}
static inline int pn_style_margin_bottom(const pn_style_t *s){if(!s)return 0;
    if(s->vertical && !s->margin_bottom)return 64;
    return s->vertical && s->margin_bottom<40?40:(int)s->margin_bottom;}
static inline void pn_style_set_margin_left(pn_style_t *s,int left){if(!s)return;int right=pn_style_margin_right(s);s->margin=(uint16_t)left;s->margin_right_delta=(int16_t)(right-left);}
static inline void pn_style_set_margin_right(pn_style_t *s,int right){if(!s)return;s->margin_right_delta=(int16_t)(right-(int)s->margin);}
static inline void pn_style_set_margins_lr(pn_style_t *s,int lr){if(!s)return;s->margin=(uint16_t)lr;s->margin_right_delta=0;}
/// 返回结合生效状态栏后的正文起点与高度。/ Resolve the body origin and height with the effective status bar.
static inline void pn_style_body_vertical(const pn_style_t *s,int *top,int *height){
    int header,footer;pn_status_bar_insets(s && (s->hide_bars || s->vertical),&header,&footer);
    int first=pn_style_margin_top(s),last=pn_style_margin_bottom(s);
    int sum=first+last;
    int available=1216-header-footer,limit=available-PN_STYLE_MIN_BODY_HEIGHT;
    // 栏距和正文边距可分别设置，组合过大时按比例缩小实际留白。/ Independently saved margins share the remaining space proportionally on crowded pages.
    if(sum>limit){first=first*limit/sum;sum=limit;}
    *top=header+first;*height=available-sum;
}
static inline int pn_style_body_top(const pn_style_t *s){int top,height;pn_style_body_vertical(s,&top,&height);return top;}
static inline int pn_style_body_height(const pn_style_t *s){int top,height;pn_style_body_vertical(s,&top,&height);return height;}
static inline int pn_style_body_width(const pn_style_t *s){return 684-pn_style_margin_left(s)-pn_style_margin_right(s);}
static inline bool pn_style_has_bg_margins(const pn_style_t *s){return s && (s->bg_margin_top || s->bg_margin_bottom || s->bg_margin_left || s->bg_margin_right);}
static inline bool pn_style_has_extended_layout(const pn_style_t *s){return s && (s->hide_bars || s->margin_top || s->margin_bottom || s->margin_right_delta || s->margin<16 || s->margin>80 || pn_style_has_bg_margins(s));}
/// 比较排版字段、去上下栏、四周边距、阅读线扩展、章节标题与图片策略；仅改背景或背景边距不丢语义邻页。
/// Compare typesetting, bar visibility, body margins, guide/chapter extensions and image policy; changing paper or paper margins preserves semantic neighbors.
static inline bool pn_style_same_typesetting(const pn_style_t *a,const pn_style_t *b){return a && b && a->vertical==b->vertical && a->hide_images==b->hide_images && a->hide_bars==b->hide_bars && a->margin_top==b->margin_top && a->margin_bottom==b->margin_bottom && a->margin_right_delta==b->margin_right_delta && a->reading_line_thickness_extra==b->reading_line_thickness_extra && a->reading_line_follow==b->reading_line_follow && a->chapter_scale_percent==b->chapter_scale_percent && a->chapter_align==b->chapter_align && a->chapter_bold==b->chapter_bold && a->chapter_gap==b->chapter_gap && a->footer_title_mode==b->footer_title_mode && a->footer_font_pixels==b->footer_font_pixels && a->reading_line_dash==b->reading_line_dash && a->reading_line_gap==b->reading_line_gap && pn_style_type_options(a)==pn_style_type_options(b) && !memcmp(&a->chapter_font,&b->chapter_font,sizeof a->chapter_font) && !memcmp(&a->quote_font,&b->quote_font,sizeof a->quote_font) && !memcmp(a,b,offsetof(pn_style_t,background));}
/// 产品默认舒适模式字号。/ Product default comfortable-mode body size.
enum { PN_STYLE_DEFAULT_PIXELS = 44 };
/// 舒适模式间距：145%行距、40%段距、缩进2字、32px边距；调用方可指定字号。
/// Comfortable spacing: 145% line height, 40% paragraph gap, two-em indent, 32px margins; callers may specify body size.
pn_style_t pn_style_default(int pixels);
/// 校验所有范围。/ Validate every range.
/// 阅读线自定义线段长度（px），未设返回默认 12。/ Custom reading-line dash length in px (default 12).
static inline int pn_style_guide_dash(const pn_style_t *s){return (s && s->reading_line_dash>=4 && s->reading_line_dash<=40)?(int)s->reading_line_dash:12;}
/// 阅读线自定义线段间隔（px），未设返回默认 10。/ Custom reading-line dash gap in px (default 10).
static inline int pn_style_guide_gap(const pn_style_t *s){return (s && s->reading_line_gap>=4 && s->reading_line_gap<=40)?(int)s->reading_line_gap:10;}
pn_status_t pn_style_validate(const pn_style_t *style);
/// 按内容身份保存64byte配置：标准字重写schema4（58..59为阅读线深浅），非标准字重写schema5（60..61为字重），非标准清晰度写schema6（62..63为清晰度），背景非0写schema7（6..7为背景编号）；旧固件不能解析schema7，回退前需选“无”并应用以写回旧schema。
/// Save a 64-byte configuration by content identity: regular weight writes schema4 (bytes 58..59 guide darkness), other weights schema5 (bytes 60..61 weight), non-standard sharpness schema6 (bytes 62..63), nonzero backgrounds use schema7 (bytes 6..7); older firmware cannot parse schema7; select None and apply before downgrading to restore a legacy schema.
/// 隐藏图片使用schema9（内置背景64byte）或10（外部背景完整载荷）；重新显示时写回原schema4..8，其他字段保持。
/// Hidden images use schema 9 (64-byte built-in paper) or 10 (full external-paper payload); showing images writes the original schema 4..8 again, retaining other fields.
pn_status_t pn_style_save(const pn_journal_io_t *io,const pn_book_id_t *book,const pn_style_t *style);
/// 错误不改输出；EMPTY由调用方选择默认。
/// Preserve output on errors; caller chooses defaults for EMPTY only.
/// 旧schema7保留ID4/7；其他合法旧ID仅背景回退0，原日志不重写，其他字段不变。 / Legacy schema7 keeps IDs 4/7; other valid old IDs resolve to paper 0 without rewriting the journal or changing other fields.
pn_status_t pn_style_load(const pn_journal_io_t *io,const pn_book_id_t *book,pn_style_t *style);
/// 绑定root下global_style.a/b作为全局默认排版日志（不建目录）。/ Bind global_style.a/b under root as the global default typesetting journal (no mkdir).
pn_status_t pn_style_global_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io);
/// 全局默认排版的固定虚拟内容身份。/ Fixed sentinel book identity for global default typesetting.
pn_book_id_t pn_style_global_id(void);
/// 从状态目录读取全局默认排版；无记录返回PN_EMPTY，错误保留输出。/ Load global default style from state_dir; EMPTY if unset, preserving output on error.
pn_status_t pn_style_global_load(pn_media_t *state_media,const char *state_dir,pn_style_t *style);
/// 保存全局默认排版到状态目录。/ Save global default style into state_dir.
pn_status_t pn_style_global_save(pn_media_t *state_media,const char *state_dir,const pn_style_t *style);
/// 删除单书排版覆盖文件（style.a/b），使该书恢复继承全局默认排版。/ Remove per-book style override files (style.a/b) so the book inherits global defaults again.
pn_status_t pn_style_clear_files(const pn_journal_files_t *files);

/// 未单设字号的题名按设计字面与正文字号缩放。/ Size a default press title by its master lettering and the chosen body size.
static inline int pn_style_press_pixels(const pn_style_t *style,int normal){
    const pn_press_geometry_t *p=pn_press_geometry(style->chapter_style);
    if(!p || style->chapter_scale_percent)return normal;
    int w=pn_style_body_width(style);
    int px=(pn_press_scale(p->title_width,w<420?620:w)*style->pixels+2*PN_STYLE_DEFAULT_PIXELS)/(4*PN_STYLE_DEFAULT_PIXELS);
    return px<20?20:px>96?96:px;
}
