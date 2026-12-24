/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：原生EPUB语义导航与显示回执，借用出版物、度量和页缓冲。
 * English: native EPUB semantic navigation and display receipts borrowing publication, metrics and page buffers.
 * 冻结：未显示成功不提交位置；不使用TXT偏移或永久页号。
 * Frozen: no position commit before successful presentation; no TXT offsets or permanent page numbers.
 */
#pragma once
#include "pn_epub_page.h"
#include "pn_reader.h"
#include "pn_epub_progress.h"
typedef struct {void *impl;} pn_epub_reader_t; ///< 初始NULL，不复制活动会话 / Initially NULL; never copy a live session

typedef struct {
    pn_epub_location_t begin,next; ///< 准备页首与下一页请求 / Prepared page start and next-page request
    bool has_next; ///< 有后续页或候选线性资源；NEXT确定实际末尾 / Further page or candidate linear resource; NEXT determines actual end
} pn_epub_reader_anchor_t;
typedef struct {
    pn_epub_reader_t *owner; ///< 原会话对象 / Original session object
    pn_job_token_t token; ///< 会话及排版代次 / Session and layout generation
    uint64_t ticket; ///< 不重复准备号 / Nonrepeating preparation ID
    pn_read_intent_t intent; ///< 原导航意图 / Original navigation intent
    pn_epub_reader_anchor_t anchor; ///< 语义请求与后续位置 / Semantic request and following location
} pn_epub_reader_receipt_t;
/// 仅匹配显示成功后回调；payload仅回调期有效，owner串行不可重入；写失败外层须保留保存屏障。
/// Callback after matching display success; payload has callback lifetime and owner calls are serialized/nonreentrant; save failure requires the outer save barrier.
typedef pn_status_t (*pn_epub_confirm_fn)(void *,const pn_epub_progress_t *,bool,uint64_t);
/// 初始化；外层须验证book对应借用epub，字体/源/缓冲寿命覆盖会话，固定版式拒绝。
/// Initialize; outer owner verifies book matches borrowed epub and retains fonts/sources/buffers; fixed layout is rejected.
pn_status_t pn_epub_reader_init(pn_epub_reader_t *,pn_pool_t *,pn_epub_t *,const pn_book_id_t *,const uint8_t salt[16],const pn_layout_t *,const pn_epub_measure_t *,pn_epub_page_t *,pn_job_token_t,pn_epub_confirm_fn,void *);
/// 幂等释放导航状态，不关闭借用源；外层先处理保存屏障。/ Release navigation state idempotently without closing sources; outer owner handles save barriers first.
void pn_epub_reader_close(pn_epub_reader_t *);
/// FIRST/JUMP可首次请求；JUMP需location，其他可NULL；pending时BUSY，失败receipt不变。
/// FIRST/JUMP can start a session; JUMP requires location, others permit NULL; BUSY while pending, preserving receipt on errors.
pn_status_t pn_epub_reader_prepare(pn_epub_reader_t *,pn_read_intent_t,const pn_epub_location_t *,pn_epub_reader_receipt_t *);
/// NEXT每次只推进一个预排步骤，BUSY保留候选；其余意图沿原契约。/ Advance one NEXT prefetch step per call, retaining candidates on BUSY; other intents keep their existing contract.
pn_status_t pn_epub_reader_prepare_step(pn_epub_reader_t *,pn_read_intent_t,const pn_epub_location_t *,pn_epub_reader_receipt_t *);
/// 从已确认页定位相邻线性章节的章首，越界返回 PN_EMPTY。/ Locate the neighboring linear chapter start from the confirmed page, returning PN_EMPTY at the boundary.
pn_status_t pn_epub_reader_adjacent_chapter(const pn_epub_reader_t *,bool forward,pn_epub_location_t *);
/// 读取完整排版或完整验证续读锚点的候选回执，不解析或确认；续读不伪造页节点，EMPTY时输出保持。/ Copy a complete layout or fully verified resume-anchor receipt without parsing/confirmation; resume never fabricates nodes, and EMPTY preserves output.
pn_status_t pn_epub_reader_prepared(const pn_epub_reader_t *,pn_epub_reader_receipt_t *);
/// 仅供完整验证的续读位图：原锚点产生待显示回执，不伪造页节点，不提前提交位置。/ Fully verified resume bitmaps only: prepare a receipt from original anchors without fabricated nodes or early position commits.
pn_status_t pn_epub_reader_prepare_resume(pn_epub_reader_t *,pn_read_intent_t,const pn_epub_reader_anchor_t *,pn_epub_reader_receipt_t *);
/// 已确认页面的前后语义边界，查询不解析。/ Query confirmed page boundaries without parsing.
pn_status_t pn_epub_reader_visible(const pn_epub_reader_t *,pn_epub_reader_anchor_t *);
/// 查询已确认历史的上一页目标，不解析/分配；没有历史返回EMPTY且保持输出。/ Query the previous confirmed history target without parsing/allocation; EMPTY preserves output when history is absent.
pn_status_t pn_epub_reader_previous_target(const pn_epub_reader_t *,pn_epub_location_t *);
/// 仅查询与当前历史精确匹配的上一页模型，不访问文件。/ Query a previous-page model exactly matching current history without file I/O.
bool pn_epub_reader_previous_ready(const pn_epub_reader_t *);
/// 仅完整图片/正文/显示成功后success=true；匹配回执提交，不接受重复或过期确认。
/// Set success only after complete images/body/display; commit matching receipts, rejecting repeated or stale completion.
pn_status_t pn_epub_reader_complete(pn_epub_reader_t *,const pn_epub_reader_receipt_t *,bool,uint64_t);
/// 借用有效准备页，下一次prepare/reflow/close失效；不证明图片已解码。
/// Borrow a valid prepared page until next prepare/reflow/close; it does not prove images were decoded.
pn_status_t pn_epub_reader_page(pn_epub_reader_t *,const pn_epub_page_t **);
/// 更新布局、推进代次、丢pending/history并保留visible；随后CURRENT。/ Update layout/generation, discard pending/history and retain visible; then CURRENT.
void pn_epub_reader_set_reverse_origin(pn_epub_reader_t *,const char *,const pn_xhtml_position_t *,uint64_t); ///< 为新排版冷回翻指定同一章首页 / Use the same chapter origin for cold reverse after reflow
pn_status_t pn_epub_reader_reflow(pn_epub_reader_t *,const pn_layout_t *);
/// 仅已确认位置；无显示EMPTY、错误不改输出。/ Confirmed position only; EMPTY before presentation, preserving output on errors.
pn_status_t pn_epub_reader_progress(pn_epub_reader_t *,pn_epub_progress_t *);
/// 空闲NEXT预排，不修改visible/history/保存；占用原pool，取消不发布缓存。/ Idle NEXT preparation preserving visible/history/save; uses the existing pool and never publishes cancelled results.
pn_status_t pn_epub_reader_prefetch(pn_epub_reader_t *reader);
/// 放弃尚未完成的预排，不影响当前页或已确认位置。/ Abandon unfinished prefetch without changing the current page or confirmed location.
void pn_epub_reader_prefetch_abort(pn_epub_reader_t *);
typedef pn_status_t (*pn_epub_next_fn)(void *,const pn_epub_page_t *,const pn_epub_reader_anchor_t *,pn_job_token_t); ///< 只读邻页借用，不重入会话 / Read-only neighbor borrowing without reader reentry
/// 回调期pin保护并复查媒体；不提交位置，借用只在回调内有效。/ Pin and revalidate media for a callback without committing progress; borrowing lasts only for the callback.
pn_status_t pn_epub_reader_visit_next(pn_epub_reader_t *,pn_epub_next_fn,void *);
/// 仅查询键匹配的完整邻页，不读源；借用仍须visit_next验证。/ Query a complete key-matching neighbor without source IO; borrowing still requires visit_next validation.
bool pn_epub_reader_next_ready(const pn_epub_reader_t *);
/// 查询当前锚点是否仍需下一页预排，不读取源。/ Query whether the current anchor still needs next-page preparation without source IO.
bool pn_epub_reader_next_pending(const pn_epub_reader_t *);
typedef pn_status_t (*pn_epub_warm_fn)(void *,const pn_epub_page_node_t *); ///< 字形预热回调，不解码图片 / Glyph warming callback without image decoding
/// 有界预热已验证邻页，保护借用并复查介质；缺字跳过、内存不足停本页，不提交进度。 / Warm a bounded verified neighbor page under borrow/media protection; skip missing glyphs, stop on OOM, never commit progress.
pn_status_t pn_epub_reader_warm_next(pn_epub_reader_t *,pn_epub_warm_fn,void *,size_t budget);
/// 已排好的下一页还有未预热字形（含图页不预热）。/ The prepared next page still has unwarmed glyphs (pages with images are never warmed).
bool pn_epub_reader_warm_pending(const pn_epub_reader_t *);
/// 只查询已完整排好的下一页是否有图片，不读取/呈现/提交。/ Query images in the fully laid-out next page without reads, presentation or commits.
bool pn_epub_reader_next_has_images(const pn_epub_reader_t *);
/// 图片解码前释放可选邻页节点，不改变已确认位置。/ Release optional neighbor nodes before image decoding without changing confirmed progress.
void pn_epub_reader_trim(pn_epub_reader_t *reader);
/// 绑定同布局的可删除窗口；reflow自动解除，不拥有对象。/ Bind a disposable window for this layout; reflow unbinds it, without taking ownership.
void pn_epub_reader_index(pn_epub_reader_t *,pn_page_index_t *);

/// 推进一步整书排版，不绘制/确认或修改用户位置；游标由外层可信页表持久化。/ Advance whole-book layout without drawing, confirming or changing reading position; outer trusted tables persist the cursor.
pn_status_t pn_epub_reader_index_step(pn_epub_reader_t *,pn_book_index_state_t *);
/// 归还整书编译候选，保留已提交游标和正文。/ Release the compiler candidate, retaining committed cursors and body.
void pn_epub_reader_index_abort(pn_epub_reader_t *);

/// 包含仍未排好的后继页。/ Includes successors awaiting layout.
bool pn_epub_reader_has_successor(const pn_epub_reader_t *);
