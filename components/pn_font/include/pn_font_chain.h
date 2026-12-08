/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：正文、可选备用和常驻字体的有界回退链。
 * English: bounded primary, optional fallback and resident-font chain.
 * 冻结：只有EMPTY触发回退，其他错误必须保留。
 * Frozen: fallback only on EMPTY; preserve every other error.
 */
#pragma once
#include "pn_font.h"
#define PN_FONT_CHAIN_MAX 4u ///< 最大回退槽数（用户备用/可选TF系统字库/内置阅读中文/内置西文符号）/ Maximum fallback slots (user fallback / optional TF system / resident CJK / resident Latin-symbol)
typedef struct {
    pn_font_t *primary; ///< 借用正文字体，owner保持对象有效 / Borrowed primary; owner keeps object valid
    pn_pool_t *pool; ///< 借用内存owner / Borrowed memory owner
    pn_text_source_t sources[PN_FONT_CHAIN_MAX]; ///< 按优先级排列的回退源 / Ordered fallback sources
    pn_font_t fonts[PN_FONT_CHAIN_MAX]; ///< 懒加载引擎 / Lazy engines
    unsigned count; ///< 有效回退槽数（1..PN_FONT_CHAIN_MAX）/ Valid fallback slot count (1..PN_FONT_CHAIN_MAX)
    unsigned cjk_index; ///< 内置中文阅读回退槽索引（未单独成槽时为 PN_FONT_CHAIN_MAX）/ Resident CJK reading fallback slot index (or PN_FONT_CHAIN_MAX)
    unsigned fallback_index; ///< 用户配置备用槽索引（无备用时为 PN_FONT_CHAIN_MAX）/ User fallback slot index (or PN_FONT_CHAIN_MAX)
    unsigned system_index; ///< 可选TF完整系统字库槽索引（未纳入时为 PN_FONT_CHAIN_MAX）/ Optional TF system font slot index (or PN_FONT_CHAIN_MAX)
} pn_font_chain_t;
typedef struct {
    pn_font_t *font; ///< 本次选中引擎；跳过不可见格式符时为 primary / Selected engine; primary when an invisible control is skipped
    uint32_t codepoint; ///< 实际命中并应绘制的码位（可为等价降级码位；跳过时为 0）/ Effective glyph codepoint to draw (may be degraded; 0 when skipped)
    int32_t advance_64; ///< 同引擎字宽（跳过时为 0）/ Same-engine advance (0 when skipped)
    int ascent,descent; ///< 同引擎垂直度量 / Same-engine vertical metrics
    bool ignored; ///< 是否为零宽或不可见格式控制符（静默跳过，不画方框不计缺字）/ True for zero-width or invisible format controls (skip drawing, never count missing)
} pn_font_choice_t;
/// 判断码位是否为零宽或不可见格式控制符（量宽为 0、不绘制、不计缺字）。
/// Check whether a codepoint is a zero-width or invisible format control (0 advance, not drawn, never counted missing).
bool pn_font_codepoint_ignored(uint32_t cp);
/// 返回整链缺字时的安全等价降级码位候选（最多 2 级，不含原码位）；返回候选数 0..2。
/// Return up to 2 safe equivalent fallback codepoints when the whole font chain lacks cp; returns candidate count 0..2.
unsigned pn_font_codepoint_fallbacks(uint32_t cp,uint32_t out[2]);
/// 初始化空对象，借用源直到clear；不拥有主字体。/ Initialize empty object, borrowing sources until clear; does not own primary.
pn_status_t pn_font_chain_init(pn_font_chain_t *,pn_pool_t *,pn_font_t *,const pn_text_source_t *);
/// 关闭备用引擎，保留源配置以便大图后重开。/ Close fallback engines while retaining source configuration for reopening after images.
void pn_font_chain_suspend(pn_font_chain_t *);
/// 释放备用并清配置，不关闭正文字体或源。/ Release fallbacks and clear configuration without closing primary or sources.
void pn_font_chain_clear(pn_font_chain_t *);
/// 与主字号同步，选择与度量同一字形；错误不改输出。/ Match primary size and select/measure the same glyph, preserving output on error.
pn_status_t pn_font_chain_choose(pn_font_chain_t *,uint32_t,pn_font_choice_t *);
enum {
    PN_FONT_FACE_BODY=0, ///< 优先正文字体 / Prefer the body face
    PN_FONT_FACE_FALLBACK=1, ///< 优先设置中的备用字体 / Prefer the configured fallback face
    PN_FONT_FACE_CJK=2 ///< 优先内置中文字体 / Prefer the resident CJK face
};
/// 按段落字体优先级精确查找原码位（不做等价码位降级），供标题/引号专用字体组合查链使用。
/// Search the exact codepoint across the chain with a face preference without codepoint degradation, for styled-font composition.
pn_status_t pn_font_chain_choose_exact(pn_font_chain_t *,unsigned face,uint32_t,pn_font_choice_t *);
/// 按段落字体优先级选择字形，保持原缺字和错误传播规则（含零宽跳过与安全等价码位降级）。/ Choose a glyph with a per-run face preference, preserving fallback, error propagation, zero-width skipping, and safe equivalent degradation.
pn_status_t pn_font_chain_choose_face(pn_font_chain_t *,unsigned face,uint32_t,pn_font_choice_t *);
/// 绘制同一优先级选出的字形。/ Paint the glyph selected by the same face preference.
pn_status_t pn_font_chain_draw_face(pn_font_chain_t *,unsigned face,pn_frame_t *,uint32_t,int32_t,int,bool slant,bool prepared);
/// 分页器字宽回调，全链及等价降级均缺字才返回EMPTY。/ Layout advance callback; EMPTY only when the entire chain and safe equivalents lack the glyph.
pn_status_t pn_font_chain_advance(void *,uint32_t,int32_t *);
/// 各有效字体最大垂直尺寸，供TXT行框使用。/ Maximum vertical metrics across valid fonts for TXT line boxes.
pn_status_t pn_font_chain_vertical(pn_font_chain_t *,int *,int *);
/// 验证主字体与所有回退源，不加载face或改变字号。/ Validate primary and all fallback sources without loading faces or changing sizes.
pn_status_t pn_font_chain_validate(const pn_font_chain_t *);
/// 校验回退链捕获的可选TF系统字库句柄，不绘制、不改配置。/ Verify any retained optional TF system font source captured by the chain without drawing or changing configuration.
pn_status_t pn_font_chain_verify_retained(const pn_font_chain_t *);
/// 同源字形绘制；不把错误伪装成缺字。/ Draw the selected glyph without disguising errors as missing glyphs.
pn_status_t pn_font_chain_draw(pn_font_chain_t *,pn_frame_t *,uint32_t,int32_t,int,pn_font_render_t);
/// 预备帧使用同一选择/绘制路径，并允许有界字形缓存填充。/ Prepared frames use the same selection/drawing path with bounded glyph-cache population.
pn_status_t pn_font_chain_prerender(pn_font_chain_t *,pn_frame_t *,uint32_t,int32_t,int,pn_font_render_t);
