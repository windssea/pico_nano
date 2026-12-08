/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：受限TTF度量与4bpp字体绘制，包含常驻UI子集源。
 * English: bounded TTF metrics and 4bpp font drawing with a resident UI subset source.
 * 冻结：字体源保持有效；owner串行使用；不写设置或硬件。
 * Frozen: font source remains valid; serialized owner calls; no settings or hardware writes.
 */
#pragma once
#include "pn_alloc.h"
#include "pn_frame.h"
#include "pn_layout.h"
typedef enum {PN_FONT_GRAY=0,PN_FONT_BINARY=1} pn_font_render_t;
typedef struct {
    void *impl; ///< 初始化为NULL，内部引擎 / Initialize to NULL, private engine
    int pixels; ///< 当前像素高度 / Current pixel height
    uint8_t ink; ///< 字形混合到的灰阶，0为黑（默认）/ Gray the glyphs blend towards, 0 is black (default)
    bool interface_text; ///< 管理界面文字应用系统字号 / Apply system sizing to management text
} pn_font_t;
/// 仅接受单字体TrueType(glyf)或CFF(OTTO)源，最大32MiB；全部引擎分配走pool。
/// Accept single-face TrueType (glyf) or CFF (OTTO) sources only, at most 32 MiB; all engine allocations use pool.
pn_status_t pn_font_open(pn_font_t *font,pn_pool_t *pool,const pn_text_source_t *source,int pixels);
/// 同 pn_font_open，但禁用内部界面回退引擎（供回退链各槽直接查字，避免重复加载应急UI子集）。
/// Like pn_font_open, but disables the internal UI fallback engine so chain slots probe only their own face.
pn_status_t pn_font_open_direct(pn_font_t *font,pn_pool_t *pool,const pn_text_source_t *source,int pixels);
/// 深栈执行函数：同步执行fn(ctx)后返回true；不能提供深栈时返回false且不得执行。/ Deep-stack runner: run fn(ctx) synchronously and return true; return false without running when no deep stack is available.
typedef bool (*pn_font_deep_runner_t)(void (*fn)(void *),void *ctx);
/// 板级端口注册：CFF轮廓（OTTO）的FreeType解释器单帧约16KiB栈，载入/光栅这类字形交给runner在大栈上执行；未注册时直接调用（主机）。
/// Board port registration: FreeType's CFF (OTTO) interpreter needs about 16 KiB in one frame, so loading/rasterizing such glyphs runs through the runner on a large stack; without registration the call is direct (host).
void pn_font_set_deep_runner(pn_font_deep_runner_t runner);
/// 释放引擎，不关闭调用方源，幂等。
/// Release engine without closing caller source, idempotently.
void pn_font_close(pn_font_t *font);
/// 将同池引擎和缓存移交到空目标，源置空；不分配、不访问源，调用方串行管理源寿命。/ Move a same-pool engine and caches into an empty destination, clearing the source; no allocation or source access, with serialized source lifetime managed by the caller.
pn_status_t pn_font_move(pn_font_t *destination,pn_font_t *source,pn_pool_t *pool);
/// 仅验证活动字体源/取消，不加载或绘制字形。/ Validate the active font source/cancellation without loading or drawing glyphs.
pn_status_t pn_font_source_ready(const pn_font_t *);
/// 读取引擎当前绑定的字体源快照（不执行IO，不转移所有权）。/ Read the font source snapshot bound to an open engine without I/O or ownership transfer.
pn_status_t pn_font_source(const pn_font_t *,pn_text_source_t *);
/// 判断两个字体源是否同源（避免回退链重复打开同一内置或外置字库）。/ Check whether two font sources denote the same face so fallback chains avoid duplicate opens.
bool pn_font_source_same(const pn_text_source_t *,const pn_text_source_t *);
/// 释放可重建的字形/度量缓存，保留字体源、字号和引擎；不访问文件或硬件。/ Free rebuildable glyph/metric caches while retaining the source, size and engine; no file or hardware I/O.
void pn_font_trim(pn_font_t *font);
/// 合成字重-4细..12特粗，0原字形；按字号比例加/减描边，字宽不变以保持分页；改变时丢弃本引擎字形缓存。
/// Synthetic weight from -4 light to 12 heaviest, 0 original; strokes grow/shrink in proportion to size while advances stay to keep pagination; changes drop this engine's glyph cache.
pn_status_t pn_font_weight(pn_font_t *font,int level);
/// 当前合成字重，未打开为0。/ Current synthetic weight, zero when closed.
int pn_font_weight_level(const pn_font_t *font);
/// 清晰度0标准、1清晰、2锐利、3黑白：选择字形边缘的覆盖率曲线，不改字宽与分页；改变时丢弃该引擎字形缓存。
/// Sharpness 0 standard, 1 clear, 2 sharp, 3 black-and-white: selects the glyph-edge coverage curve without changing advances or pagination; changes drop this engine's glyph cache.
pn_status_t pn_font_clarity(pn_font_t *font,int level);
/// 当前清晰度。/ Current sharpness level.
int pn_font_clarity_level(const pn_font_t *font);
/// 设置8至128像素，不保存全局或逐书设置。
/// Set 8 through 128 pixels without saving global or per-book settings.
pn_status_t pn_font_size(pn_font_t *font,int pixels);
/// 字符度量26.6；缺字返回EMPTY以便上层fallback。
/// Character 26.6 advance; missing glyph returns EMPTY for higher-level fallback.
pn_status_t pn_font_advance(void *font,uint32_t codepoint,int32_t *advance);
/// 当前ascender/descender，错误不更改输出。
/// Current ascender/descender; errors preserve output.
pn_status_t pn_font_vertical(pn_font_t *font,int *ascent,int *descent);
/// 将指定字形的墨迹垂直居中时所需基线偏移 / Baseline offset for vertically centering a glyph's ink.
pn_status_t pn_font_center_offset(pn_font_t *font,uint32_t cp,int *offset);
/// x使用26.6，baseline为像素；裁切写入，灰阶覆盖或DU二值阈值。
/// x uses 26.6 and baseline uses pixels; clipped coverage drawing or binary DU threshold.
pn_status_t pn_font_draw(pn_font_t *font,pn_frame_t *frame,uint32_t codepoint,int32_t x_64,int baseline,pn_font_render_t mode);
/// 用常规字形缓存合成斜体，字宽保持不变；支持前台和预绘。/ Synthesize a slant from the regular glyph cache without changing advances, in foreground or prepared frames.
pn_status_t pn_font_draw_slanted(pn_font_t *,pn_frame_t *,uint32_t,int32_t,int,pn_font_render_t,bool prepared);
/// 仅预热相同26.6偏移的可回收字形，不画帧；不触发全局缓存回收或抢前台余量，预算不足EMPTY，可协作取消。 / Warm a reclaimable glyph at the same 26.6 offset without painting, global cache reclamation or consuming foreground headroom; EMPTY on limited budget, cooperatively cancellable.
pn_status_t pn_font_warm(pn_font_t *,uint32_t codepoint,int32_t x_64);
/// 可选绘制到独立预备帧，同时复用/补充同一字形缓存；调用方提供speculative范围，不抢占其他缓存。
/// Paint an independent prepared frame while reusing/populating the same glyph cache; callers provide a speculative scope without evicting other caches.
pn_status_t pn_font_prerender(pn_font_t *,pn_frame_t *,uint32_t,int32_t,int,pn_font_render_t);
/// 常驻子集源，不分配、不访问卡；没有完整中文fallback承诺。
/// Resident HarmonyOS UI primary with a separate resident CJK subset fallback; no card access.
pn_text_source_t pn_font_builtin_source(void);
/// 固定Flash界面主字体，忽略已配置的外置系统字体；应急反馈不等待TF。/ Fixed Flash UI primary, ignoring configured external system fonts so emergency feedback never waits for TF.
pn_text_source_t pn_font_resident_ui_source(void);
/// 内置HarmonyOS默认主字体；汉字由独立回退链绘制，不访问存储卡。/ Resident HarmonyOS primary; CJK uses a separate fallback chain, without card access.
pn_text_source_t pn_font_reading_source(void);
/// 校验引擎实际捕获的保留源；仅接受已验证文件或固件内置源，不画字形。/ Verify the engine's captured retained source; accept only verified files or firmware-resident sources, without drawing glyphs.
pn_status_t pn_font_verify_retained(const pn_font_t *);
/// 与HarmonyOS主字体分离的常驻中文回退，不访问TF。/ Resident CJK fallback separate from HarmonyOS, without TF access.
pn_text_source_t pn_font_fallback_source(void);
/// 内置源使用构建时SHA，文件源仅当前有效句柄复用，其他源实际扫描；不改错误输出。/ Use build-time SHA for builtins, cache file digests only on valid live handles, scan other sources and preserve output on errors.
pn_status_t pn_font_source_identity(const pn_text_source_t *,pn_book_id_t *);
/// 产品owner加载完整外置系统字体；关闭所有消费者后才能替换/关闭，失败使用内置应急源。/ The product owner loads a complete external UI font; close consumers before replacing/closing it; failures keep the resident emergency source.
/// 开始替换前的协作取消保留当前源与租约，不能把取消当作来源失效。
/// Cooperative cancellation before replacement preserves the current source and lease; cancellation is not source invalidation.
pn_status_t pn_font_system_open(pn_pool_t *,pn_media_t *,const char *);
/// USB交接/换卡/传输前关闭外置系统源，后续UI使用应急字库。/ Close the external UI source before USB handoff/media changes/transfers; subsequent UI uses resident emergency fonts.
pn_status_t pn_font_system_close(void);

#define PN_FONT_NAME_MAX 128
typedef struct {
    char family[PN_FONT_NAME_MAX]; ///< 原始UTF-8字体族名，优先中文 / Original UTF-8 family, preferring Chinese
    char style[PN_FONT_NAME_MAX]; ///< 原始样式名 / Original style name
    uint32_t glyphs; ///< 字形总数，不等于中文字覆盖数 / Total glyphs, not Chinese coverage
    uint16_t weight; ///< OS/2字重1..1000，0未知 / OS/2 weight 1..1000, zero unknown
    bool variable,names_limited; ///< 可变表存在与名称扫描受限 / Variable table present and limited name scan
} pn_font_info_t;
/// 有界只读元数据，错误保持输出，不宣称全字库覆盖。/ Bounded read-only metadata, preserving outputs on error; no full-coverage claim.
pn_status_t pn_font_info(pn_font_t *,pn_font_info_t *);

/// 逐字形加载所有轮廓，校验字体引擎/源错误；不证明全字库覆盖或全部字号光栅结果。
/// Load every glyph outline and validate engine/source errors; not full character coverage or all-size raster verification.
pn_status_t pn_font_validate(pn_font_t *);

/// 完整系统源是否仍有效；仅查询，不重新打开。/ Whether the complete system source remains valid; query without reopening.
bool pn_font_system_available(void);
/// 获取当前已核验且有效的TF完整系统字体源；缺卡或失效时静默返回false。/ Obtain the currently verified TF complete system font source; silently returns false when absent or invalid.
bool pn_font_system_source(pn_text_source_t *);
/// 整书编译可选预留8192项字宽表，受原字形预算约束；失败保留旧缓存，不进行IO或改变度量。/ Optionally reserve 8192 metric slots for whole-book compilation within the existing glyph budget; failure preserves the old cache, with no I/O or changed metrics.
bool pn_font_index_metrics(pn_font_t *);
/// 仅报告需先关闭消费者的保留外置源；不校验取消/介质，不是可读取证明。
/// Report only a retained external source whose consumers must close first; this does not validate cancellation/media or prove readability.
bool pn_font_system_retained(void);
/// 当前保留的外置系统字体路径，没有时为空串。/ Path of the retained external system font, or an empty string.
const char *pn_font_system_path(void);
