/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：EPUB应用装配，连接字体/图片/显示确认/语义保存。
 * English: EPUB application wiring for fonts/images/presentation/semantic saving.
 * 冻结：render只绘制，未呈现不保存，关闭失败保留会话，不格式化。
 * Frozen: paint only in rendering; no save before presentation; retain on close failure; never format.
 */
#pragma once
#include <stdbool.h>
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_TEST_CONSOLE) && CONFIG_PN_TEST_CONSOLE
/// 仅诊断主循环在无活动会话时调用，保留正常进度保存。/ Diagnostic owner only, between sessions; progress stays enabled.
void pn_epub_diag_pause_recents(bool pause);
#endif
#include "pn_font_preferences.h"
#include "pn_catalog.h"
#include "pn_cover.h"
#include "pn_epub_reader.h"
#include "pn_page_bitmap.h"
#include "pn_epub_save.h"
#include "pn_epub_bookmarks.h"
#include "pn_epub_image.h"
#include "pn_toc.h"
#include "pn_reader_app.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
typedef struct {void *impl;} pn_epub_app_t; ///< 初始NULL，不复制活动对象 / Initially NULL; never copy a live object
/// 补齐未显示对象的字体身份/介质检查，不排版、不显示或写记录。/ Complete font identity/media checks on an unshown object, without layout, presentation or record writes.
pn_status_t pn_epub_app_prepare_unshown_sources(pn_epub_app_t *);
/// 仅未显示对象，补齐字体身份并保留首屏排版候选；不绘制、显示或写记录。/ For a never-displayed object, finish font identity and retain first-page layout without rasterization, presentation or record writes.
pn_status_t pn_epub_app_prepare_unshown(pn_epub_app_t *);
/// 未显示纯文字首屏仍可绘制；含图页沿原前台路径。/ Whether an unshown text-only first body can still be painted; image pages keep the foreground path.
bool pn_epub_app_unshown_paint_pending(const pn_epub_app_t *);
/// 每步至多8节点，在原帧绘纯文字正文并保留reserve余量；不画页脚、不呈现或写记录。/ Paint at most eight text-body nodes per step into the original frame with reserve headroom; no footer, presentation or record writes.
pn_status_t pn_epub_app_paint_unshown(pn_epub_app_t *,size_t budget,size_t reserve);
/// 接管前验证未显示对象的原书/字体源，PC额外重查外部变化。/ Verify a never-displayed object's book/font sources before handoff, including external host changes.
pn_status_t pn_epub_app_verify_unshown(pn_epub_app_t *);
/// 丢弃未显示对象及其自有首屏候选；其他设置事务仍拒绝，不保存阅读记录。/ Discard an unshown object and its owned first-page candidate; reject other settings transactions and save no reading records.
pn_status_t pn_epub_app_discard_unshown(pn_epub_app_t *);
/// 验证已保存挂起会话的原书/字体源，不绘制或推进位置。/ Verify original book/font sources of a saved suspended session without drawing/position commits.
pn_status_t pn_epub_app_retained_ready(pn_epub_app_t *);
/// 挂起后有延后的进度、近期记录或可重建缓存待写 / Deferred progress, recents or rebuildable caches await writing after suspend
bool pn_epub_app_deferred_pending(const pn_epub_app_t *);
/// 导出已确认页的近期展示条目，不读写文件，不替代逐书位置。/ Export the confirmed page's recent display item without I/O or replacing per-book progress.
pn_status_t pn_epub_app_recent_item(const pn_epub_app_t *,pn_recent_item_t *);
/// 先提交必要的进度及近期日志，再推进缓存；挂起后可调用。失败保留待写，释放/关闭强制写出。
/// Commit mandatory progress and recents before advancing caches, also while suspended; failures stay pending and release/close force saving.
pn_status_t pn_epub_app_deferred_flush(pn_epub_app_t *);
/// 验证选择的路径/介质就是当前会话的源，不读文件内容。/ Verify the selected path/media are this session's source, without content reads.
pn_status_t pn_epub_app_retained_source(const pn_epub_app_t *,pn_media_t *,const char *);
/// 释放前提交未完成的进度/近期记录；失败保留对象，未确认候选返回BUSY。/ Commit pending progress/recents before release; failures retain the object and unconfirmed candidates return BUSY.
pn_status_t pn_epub_app_release_retained(pn_epub_app_t *);
/// 空闲预排下一页，不呈现或提交位置；候选设置/睡眠跳过。/ Idle next-page preparation without display/position commits; skip draft settings and sleep.
pn_status_t pn_epub_app_prefetch(pn_epub_app_t *app);
/// 正文安静1.5秒后接管已验证包，后续每次推进一个文件步骤；BUSY未提交、OK完成，错误不影响阅读/进度。菜单、按压或扫描期不得调用。
/// Take a verified packet after 1.5 quiet seconds, then advance one file step per call; BUSY is uncommitted, OK complete, errors leave reading/progress intact. Never call during menus, presses or scanning.
pn_status_t pn_epub_app_cache_idle(pn_epub_app_t *,uint64_t);
/// 新输入先归还可选写入包并重新等待1.5秒安静期，不提交缓存或改变阅读位置。/ New input frees optional staging and restarts the 1.5-second quiet delay, without committing or changing position.
void pn_epub_app_cache_activity(pn_epub_app_t *,uint64_t);
/// 只查询未提交包，用于空闲调度；菜单/按压期间仍不可推进。/ Query uncommitted staging for idle scheduling only; menus/presses must still pause it.
bool pn_epub_app_cache_pending(const pn_epub_app_t *);
/// 仅供空闲调度：启动包正写入或已可准入，后台整书编译应让出；不表示页表完成。/ Idle scheduling only: a startup packet is active or ready for admission, so whole-book compilation should yield; never means index completion.
bool pn_epub_app_bootstrap_pending(const pn_epub_app_t *);
/// 首页冻结会话的已验证结构待保存；不包含未来页预排，不读文件。/ Verified structures awaiting persistence in a frozen home session, without future-page preparation or file reads.
bool pn_epub_app_bootstrap_checkpoint_pending(const pn_epub_app_t *);
/// 空闲保存冻结结构，优先于新建帧包但不打断已开始的帧事务；不能由前台切书调用。/ At idle persist frozen structures before new page packets, without interrupting existing page transactions or running during foreground switches.
pn_status_t pn_epub_app_bootstrap_checkpoint_step(pn_epub_app_t *);
/// 放弃未提交结构事务并保留重试标记，不影响已提交包或正在写的帧。/ Abort uncommitted structure work and retain retry intent, preserving committed packets and active page writers.
void pn_epub_app_bootstrap_checkpoint_cancel(pn_epub_app_t *);
/// 下一页仍有字形待预热，调用方可缩短空闲间隔。/ Next-page glyphs remain to warm, so callers may shorten idle gaps.
bool pn_epub_app_warm_pending(const pn_epub_app_t *app);
/// 面板扫描（呈现回调阻塞）期间调用的一小步，为待确认页准备下一页；OK表示做了工作，EMPTY表示无事可做或应停止。
/// A small step called during a panel scan (while the present callback blocks) preparing the page after the pending one; OK when work was done, EMPTY when idle or overlap should stop.
pn_status_t pn_epub_app_overlap(pn_epub_app_t *app);
/// 可选整页正文预绘制开关，不改变位置或排版。/ Optional full-body prerender switch without changing location or layout.
pn_status_t pn_epub_app_prerender(pn_epub_app_t *,bool);
/// 管理覆盖页准入前释放可选下一页像素，保留原预绘制启用策略与阅读位置。/ Release optional next-page pixels for management-overlay admission, preserving prerender policy and reading position.
pn_status_t pn_epub_app_trim_bitmap(pn_epub_app_t *);
/// 当前会话预绘制统计，不读硬件。/ Current-session prerender stats without hardware reads.
pn_page_bitmap_stats_t pn_epub_app_prerender_stats(const pn_epub_app_t *);
/// 绑定/清除同源正文叠层，不影响工具页。/ Bind/clear the shared body decoration without affecting tool pages.
pn_status_t pn_epub_app_body_layer(pn_epub_app_t *app,const pn_reader_body_layer_t *layer);
/// state可NULL；本地media或借用已挂载media，不挂载/格式化。/ Optional state; local or borrowed mounted media, never mounted/formatted here.
pn_status_t pn_epub_app_open_on_media(pn_epub_app_t *,pn_pool_t *,pn_media_t *,const char *book,const char *font,const char *state,int pixels,uint64_t);
/// 本地/PC便捷打开，仍同源核心。/ Local/PC convenience open using the shared core.
pn_status_t pn_epub_app_open(pn_epub_app_t *,pn_pool_t *,const char *,const char *,const char *,int,uint64_t);
typedef struct {void *impl;} pn_epub_open_job_t; ///< 活动任务只能显式move移交，禁止复制；不是可阅读app / Transfer live ownership only through move, never copy; not a readable app
#if defined(ESP_PLATFORM) && CONFIG_PN_TEST_CONSOLE
/// 首步前模拟旧书无来源证明，保留整书 SHA 与进度。/ Before step one, simulate missing proofs while preserving full SHA and progress.
bool pn_epub_diag_cold_source(pn_epub_open_job_t *);
#endif
/// 转移唯一任务至空目标，清空原wrapper；源/内部地址保持，不显示/推进。/ Transfer sole ownership to an empty target and clear the original wrapper; preserve source/internal addresses without presenting/advancing.
pn_status_t pn_epub_app_open_job_move(pn_epub_open_job_t *,pn_epub_open_job_t *);
/// 建立私有原书句柄和只读租约；复制参数，不排版/显示/提交记录。/ Establish a private book handle/READ lease and copy arguments, without layout, presentation or record commits.
pn_status_t pn_epub_app_open_job_begin(pn_epub_open_job_t *,pn_pool_t *,pn_media_t *,const char *,const char *,const char *,int,uint64_t);
/// 快开：同代完整证明或内部可信根认证的分块表命中才跳过整书扫描；使用内容先完整校验所在块，缺失/损坏回退完整SHA，源变化按新书导入。
/// Fast open requires a same-generation complete proof or a block table authenticated by an internal root; fully verify each used block first, fall back to complete SHA on missing/corrupt proof, and import changed sources as new books.
pn_status_t pn_epub_app_open_job_begin_trusted(pn_epub_open_job_t *,pn_pool_t *,pn_media_t *,const char *,const char *,const char *,int,uint64_t,const pn_book_id_t *expected,uint64_t expected_size);
/// 是否仍有快开后的整书复核。/ Whether whole-book verification after fast opening remains.
bool pn_epub_app_verify_pending(const pn_epub_app_t *);
/// 字体复核后已降级，需原位置OPEN重画；成功呈现清除，不能按整书损坏关闭重开。/ Font verification degraded a face and needs an OPEN repaint at the current position; clear only on successful presentation, never close/reopen as a corrupt book.
bool pn_epub_app_font_recovery_pending(const pn_epub_app_t *);
/// 空闲推进一块（32KiB）：EMPTY无任务，BUSY/CANCELLED待续，OK完成；STALE_JOB内容已变，调用方关闭后按完整路径重开。
/// Advance one 32 KiB block when idle: EMPTY without work, BUSY/CANCELLED continue, OK done; STALE_JOB for changed content, after which callers close and reopen through the complete path.
pn_status_t pn_epub_app_verify_step(pn_epub_app_t *);
/// 目录/本地头逐步4096B/8读，SHA最多32KiB，出版物XML每步4KiB；状态/字体分阶段。全部成功才交出app；错误须close。/ Directory/local-header steps allow 4096 bytes/eight reads, SHA at most 32 KiB and publication XML 4 KiB; state/fonts are separate stages. Transfer only on full success; close after errors.
pn_status_t pn_epub_app_open_job_step(pn_epub_open_job_t *,pn_epub_app_t *);
/// 只推进原书验证和出版物结构，禁止绑定字体或移交正文；EMPTY表示可交回正常步骤，BUSY可继续。/ Advance only source verification/publication structures without binding fonts or handing off a body; EMPTY resumes normal steps, BUSY continues.
/// EMPTY仅为调度边界，不授予来源证明；原任务的完整验证与缓存准入规则仍须执行。/ EMPTY is only a scheduling boundary, never source proof; retain the original full-verification and cache-admission rules.
pn_status_t pn_epub_app_open_job_source_step(pn_epub_open_job_t *job);
/// 前台合并最多32步/8ms软预算，每步仍检查取消；不在面板扫描中调用。/ Batch at most 32 steps under an 8 ms foreground soft budget, retaining per-step cancellation; never call during panel scans.
pn_status_t pn_epub_app_open_job_advance(pn_epub_open_job_t *,pn_epub_app_t *);
/// 已识别重开有500ms机会窗口，快完成时省去加载页；冷开立即反馈；无时钟时立即反馈。/ Identified reopens get a 500 ms opportunity to finish without a loader; cold opens and unavailable clocks request immediate feedback.
bool pn_epub_app_open_job_feedback_due(const pn_epub_open_job_t *);
/// 仅查询待恢复位置，供控制层避免在加载扫描中抢先排版；不是缓存命中或来源资格。/ Query a pending restore position so controllers avoid eager layout during loading scans; never cache-hit/source authority.
bool pn_epub_app_restore_pending(const pn_epub_app_t *);
/// 前台先完整查当前续读包；OK保留唯一未显示候选，EMPTY让控制层显示加载页并走原排版；不推屏或提交进度，不在扫描中调用。/ Fully probe the current resume packet in the foreground; OK retains one unshown candidate, EMPTY lets controllers show feedback and use normal layout; no display/progress commit and never call during scans.
pn_status_t pn_epub_app_prepare_resume_unshown(pn_epub_app_t *);
/// 边界/目录/摘要/XML取消可继续；状态/字体构造内取消须close；纯查询。/ Boundary/directory/hash/XML cancellation is resumable; cancellation inside state/font construction requires close; pure query.
bool pn_epub_app_open_job_pending(const pn_epub_open_job_t *);
/// 只查询完整摘要进度，不表示出版物已验证或可以显示。/ Query full-hash progress, never publication validation or permission to display.
pn_status_t pn_epub_app_open_job_progress(const pn_epub_open_job_t *,uint64_t *,uint64_t *);
/// 丢弃私有任务、SHA/ZIP及文件资源，不保存阅读记录，幂等。/ Discard private job/hash/ZIP/file resources without reading-record saves; idempotent.
pn_status_t pn_epub_app_open_job_close(pn_epub_open_job_t *);
/// 真实完成字体/图片/显示回调才提交语义位置；保存错误可能在显示后。/ Commit only after fonts/images/presentation; saving may fail after display.
pn_status_t pn_epub_app_step(pn_epub_app_t *,pn_reader_action_t,uint64_t,pn_reader_present_fn,void *);
/// NEXT准备每次一步，BUSY时不绘制/提交；调用方处理输入后重试。/ Prepare NEXT one step per call, drawing/committing nothing on BUSY; callers handle input before retrying.
pn_status_t pn_epub_app_step_yield(pn_epub_app_t *,pn_reader_action_t,uint64_t,pn_reader_present_fn,void *);
/// 控制层优先下一页/字形，再安排可重建语义落盘，不读文件。/ Let controllers prioritize the next page/glyphs before rebuildable semantic writes without file IO.
bool pn_epub_app_prefetch_pending(const pn_epub_app_t *);
/// 定期保存检查，非异步deadline服务。/ Periodic saving, not an asynchronous deadline service.
pn_status_t pn_epub_app_tick(pn_epub_app_t *,uint64_t);
/// 正文空闲且无按压时写待定近期记录，首屏后至少1.5秒；失败保留并限频重试，关闭/挂起仍保存。 / Write pending recents only during untouched body idle at least 1.5 seconds after display; retain and throttle failures, while close/suspend still save.
pn_status_t pn_epub_app_recent_idle(pn_epub_app_t *,uint64_t);
/// 保存屏障成功后释放，失败不关闭会话。/ Release only after successful save barriers, retaining the session on failure.
pn_status_t pn_epub_app_close(pn_epub_app_t *,uint64_t);
/// 保存后热挂起会话；预览/失败候选返回BUSY。/ Save then retain session; previews/failed candidates return BUSY.
pn_status_t pn_epub_app_suspend(pn_epub_app_t *,uint64_t);
/// 验证介质后呈现已确认正文，不解析、不推进位置。/ Validate media and redisplay confirmed body without parsing or advancing position.
pn_status_t pn_epub_app_resume(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 更新顶部时间/电量/充电状态；不翻页或保存位置，未变化返回EMPTY。/ Refresh time/battery/charging only; no navigation or position saves; EMPTY if unchanged.
pn_status_t pn_epub_app_status_refresh(pn_epub_app_t *,pn_reader_present_fn,void *);
/// 每次空闲推进一页，章页数就绪时重绘状态栏 / Advance one page while idle and repaint the status bar when ready.
pn_status_t pn_epub_app_chapter_tick(pn_epub_app_t *app,pn_reader_present_fn present,void *ctx);
/// 返回最后真实显示的位置，拔卡后仍保留。/ Return the last displayed location, retained after media loss.
pn_status_t pn_epub_app_progress(const pn_epub_app_t *,pn_epub_progress_t *);
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_TEST_CONSOLE) && CONFIG_PN_TEST_CONSOLE
/// 只读输出跳转前后的可见锚及A/B摘要，不输出书籍路径。/ Report the visible anchor and A/B digests around a jump without printing book paths.
void pn_epub_app_jump_audit(const pn_epub_app_t *,const char *stage);
#endif
/// 失效源/pending而不画屏、重挂载或丢已显示位置。/ Expire source/pending without drawing, remounting or discarding displayed position.
pn_status_t pn_epub_app_media_lost(pn_epub_app_t *);
/// 是否本次导航实际确认，保存错误不回滚屏幕。/ Whether navigation actually confirmed; save errors never roll back the screen.
bool pn_epub_app_last_confirmed(const pn_epub_app_t *);
/// 仅未提交的正文翻页错误提示，其他情况返回NULL。/ Notice only for uncommitted content turn failures, otherwise NULL.
const char *pn_epub_app_turn_notice(const pn_epub_app_t *,pn_reader_action_t,pn_status_t);
/// 是否为原生漫画归档 / Native comic archive
bool pn_epub_app_is_cbz(const pn_epub_app_t *);
/// 查询给定身份是否已有旧进度，结果不能充当校验。/ Check for saved progress, never as proof of identity.
bool pn_epub_saved_identity(const char *directory,const pn_book_id_t *id);
/// 工具栏漫画开关，0 隐藏、1 关闭、2 开启。/ Comic switch, 0 hidden, 1 off, 2 on.
int pn_epub_app_comic_action(const pn_epub_app_t *);
/// 当前页灰度缩图，由调用方 pn_free 释放 / Current grayscale thumbnail, freed by caller with pn_free
pn_status_t pn_epub_app_comic_preview(pn_epub_app_t *,uint8_t **gray,unsigned *width,unsigned *height);
/// 在当前位置切换本书漫画模式 / Toggle comic mode at current book location
pn_status_t pn_epub_app_toggle_comic(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 获取当前样式 / Get current style
pn_status_t pn_epub_app_style_get(const pn_epub_app_t *,pn_style_t *);
/// 当前排版是否跟随全局默认（无单书排版覆盖）；预览不改变它。/ Whether the accepted typesetting follows global defaults (no per-book override); previews do not change it.
bool pn_epub_app_style_is_inherited(const pn_epub_app_t *);
/// 读取全局默认排版配置（未设全局时返回出厂舒适默认）；不改当前书状态。/ Read the global default typesetting (falling back to factory defaults if unset) without altering this book.
pn_status_t pn_epub_app_style_global_get(const pn_epub_app_t *,pn_style_t *);
/// 实际原锚点重排/显示后保存逐书配置；失败保留会话。/ Reflow/present at the original anchor then persist per-book style; retain on failure.
pn_status_t pn_epub_app_style_apply(pn_epub_app_t *,const pn_style_t *,uint64_t,pn_reader_present_fn,void *);
/// 将指定排版配置保存为全局默认（写入状态目录global_style.a/b，不改当前书状态）。/ Save style as the global default into state_dir/global_style.a/b without altering current book state.
pn_status_t pn_epub_app_style_save_global(pn_epub_app_t *,const pn_style_t *);
/// 清除本书单独排版覆盖并立即应用全局默认排版（无全局记录时回落出厂默认）。/ Clear per-book style override and apply global default typesetting immediately.
pn_status_t pn_epub_app_style_use_global(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);

/// 语义位置跳转，仍要求实际显示成功才确认。/ Semantic jump requiring actual presentation before confirmation.
pn_status_t pn_epub_app_jump(pn_epub_app_t *,const pn_epub_location_t *,uint64_t,pn_reader_present_fn,void *);
/// 懒加载已完整验证的目录，错误输出不变。/ Lazily load fully verified TOC, preserving output on errors.
pn_status_t pn_epub_app_toc_count(pn_epub_app_t *,size_t *);
/// 复制目录条目，不改变位置。/ Copy a TOC entry without changing location.
pn_status_t pn_epub_app_toc_get(pn_epub_app_t *,size_t,pn_toc_entry_t *);
/// 解析当前正文页所属目录项。/ Locate the TOC entry for the visible body page.
pn_status_t pn_epub_app_toc_current(pn_epub_app_t *,size_t *);
/// 解析目录id/章节，实际推屏确认后跳转；分组EMPTY。/ Resolve TOC ID/chapter and jump after presentation; groups return EMPTY.
pn_status_t pn_epub_app_toc_jump(pn_epub_app_t *,size_t,uint64_t,pn_reader_present_fn,void *);

/// 原字节内容身份；错误输出不变。/ Original-byte content identity, preserving output on errors.
pn_status_t pn_epub_app_identity(const pn_epub_app_t *,pn_book_id_t *);
/// 仅变化后完成整源SHA的新版本返回true，供控制层更新旧选择身份。/ True only after a changed version completes whole-source SHA, allowing the controller to update its old selection identity.
bool pn_epub_app_source_reimported(const pn_epub_app_t *);
/// 前台允许隔离阅读，须在首次推进前设置。/ Allow isolated foreground reading before the first step.
void pn_epub_app_defer_identity(pn_epub_open_job_t *);
/// 未核对完整来源时禁止身份交接。/ Withhold identity until source verification.
bool pn_epub_app_provisional(const pn_epub_app_t *);
/// 打开时所选字体缺失/被替换而暂用启动默认字体；记录未改。/ The saved font was missing or replaced at open, so the startup default is in use; the record is unchanged.
bool pn_epub_app_font_unavailable(const pn_epub_app_t *);

/// 纯绘制覆盖页，通过显示owner推屏，不提交原文位置，之后正文强刷。
/// Paint-only overlay presented through display owner without text-position commits; force full next body refresh.
pn_status_t pn_epub_app_overlay(pn_epub_app_t *,pn_reader_overlay_fn,void *,pn_reader_present_fn,void *,pn_refresh_t);
/// 借用同一绘制帧补画局部UI，保留阅读回执与续读准备。/ Borrow the same drawing frame for local UI without changing reader receipts or resume preparation.
pn_status_t pn_epub_app_overlay_patch(pn_epub_app_t *,pn_reader_overlay_fn,void *,pn_reader_present_fn,void *);

/// 原锚点草稿预览，不写PNTS；只有实际显示后进入预览。/ Preview drafts at original anchor without PNTS writes, entering preview only after actual display.
pn_status_t pn_epub_app_style_preview(pn_epub_app_t *,const pn_style_t *,uint64_t,pn_reader_present_fn,void *);
/// 原锚点草稿重排并在同一帧叠画底部半屏微调卡，零额外帧缓存。/ Reflow a draft at the entry anchor and paint a bottom half-sheet onto the same frame without extra framebuffers.
pn_status_t pn_epub_app_style_preview_sheet(pn_epub_app_t *,const pn_style_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);
/// 状态栏高度变化后按当前样式重新计算正文区域并重绘。/ Recompute the body viewport and repaint after status-bar inset changes.
pn_status_t pn_epub_app_relayout_chrome(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 当前书籍状态栏是否跟随全局默认（无本书独立状态栏覆盖）。/ Whether this book's status bar follows global defaults (no per-book override).
bool pn_epub_app_status_bar_is_inherited(const pn_epub_app_t *);
/// 保存本书独立阅读状态栏配置（不影响全局和其他书籍）并立即更新本书生效快照。/ Persist per-book reading status-bar prefs (without touching global or other books) and activate the book override.
pn_status_t pn_epub_app_status_bar_save(pn_epub_app_t *,const pn_status_bar_prefs_t *);
/// 清除本书独立状态栏覆盖并恢复跟随全局状态栏设置。/ Clear per-book status-bar override and restore following the global status bar.
pn_status_t pn_epub_app_status_bar_use_global(pn_epub_app_t *);
/// 恢复保存配置和原锚点，失败不关闭草稿。/ Restore saved style and original anchor, retaining draft on failure.
pn_status_t pn_epub_app_style_cancel(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);

/// 添加最后已确认原文位置，未显示返回EMPTY。/ Add last confirmed original location; EMPTY before display.
pn_status_t pn_epub_app_bookmark_add(pn_epub_app_t *,const char *,uint64_t *);
/// 六条或其他有界容量的ID分页，不改变位置。/ Bounded ID pages without changing location.
pn_status_t pn_epub_app_bookmark_list(pn_epub_app_t *,uint64_t,pn_epub_bookmark_t *,size_t,size_t *,bool *);
/// 修改名称，原位置不变。/ Rename without moving.
pn_status_t pn_epub_app_bookmark_rename(pn_epub_app_t *,uint64_t,const char *);
/// 删除留墓碑，不修改阅读位置。/ Delete with tombstone without changing reading position.
pn_status_t pn_epub_app_bookmark_delete(pn_epub_app_t *,uint64_t);
/// 实际显示成功后建立返回点，保存错误仍按实际显示判断。/ Establish return point after actual display, including post-display save errors.
pn_status_t pn_epub_app_bookmark_jump(pn_epub_app_t *,uint64_t,uint64_t,pn_reader_present_fn,void *);
/// 返回失败保留返回点供重试。/ Retain return point when returning fails, for retry.
pn_status_t pn_epub_app_bookmark_return(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 是否有本会话跳转前位置。/ Whether this session has a pre-jump location.
bool pn_epub_app_bookmark_can_return(const pn_epub_app_t *);

/// 正文顶部命中：8返架、10书签、11返回、12排版、13目录；空白-1。/ Body header hits: 8 shelf, 10 bookmarks, 11 return, 12 styles, 13 TOC; -1 blank.
int pn_epub_app_header_hit(const pn_epub_app_t *,int,int);

/// 首次显示前绑定可选备用TTF，先校验；已有显示或备用返回BUSY。/ Bind optional fallback TTF before first display, validating first; BUSY after display or existing fallback.
pn_status_t pn_epub_app_fallback_font(pn_epub_app_t *,const char *);

/// 原文锚点预览完整字体选择，不写记录。/ Preview concrete font preferences at original anchor without writing records.
pn_status_t pn_epub_app_font_preview(pn_epub_app_t *,const pn_font_preferences_t *,uint64_t,pn_reader_present_fn,void *);
/// 原文确认显示后逐书保存，失败保留待提交意图。/ Save per-book after actual anchored presentation, retaining pending intent on failure.
pn_status_t pn_epub_app_font_apply(pn_epub_app_t *,const pn_font_preferences_t *,uint64_t,pn_reader_present_fn,void *);
/// 恢复旧字体及原锚点；失败不丢候选或待提交请求。/ Restore accepted fonts/original anchor, retaining candidate/pending request on failure.
pn_status_t pn_epub_app_font_cancel(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 候选字体直接呈现在目标设置页，确认后保存；不呈现中间正文帧。/ Present candidate fonts directly in the destination settings page and save after confirmation, without an intermediate body frame.
pn_status_t pn_epub_app_font_apply_view(pn_epub_app_t *,const pn_font_preferences_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);
/// 恢复字体后直接呈现目标设置页，确认/失败屏障保持。/ Restore fonts directly into the destination settings page, retaining confirmation/failure barriers.
pn_status_t pn_epub_app_font_cancel_view(pn_epub_app_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);


/// 当前字体组及默认目录，错误不改输出。/ Current font set and default directory, preserving outputs on error.
pn_status_t pn_epub_app_fonts_get(pn_epub_app_t *,pn_font_preferences_t *,char *directory,size_t capacity);
/// 借用书源租约读取字体专用分页。/ Read font-only pages under the borrowed book-source lease.
pn_status_t pn_epub_app_fonts_page(pn_epub_app_t *,const char *,const char *,bool reverse,pn_catalog_page_t *);
/// 校验候选字体，返回实际引用、名称与默认样例缺字统计。/ Verify a candidate and return actual reference, names and default-sample missing counts.
pn_status_t pn_epub_app_fonts_probe(pn_epub_app_t *,const pn_catalog_item_t *,pn_font_reference_t *,pn_font_info_t *,unsigned *,unsigned *);

/// 设置全局默认，不改活动字体或逐书覆盖；写失败由重试/关闭屏障处理。
/// Set global defaults without changing active fonts or per-book overrides; retry/close handles write failures.
pn_status_t pn_epub_app_font_default(pn_epub_app_t *,const pn_font_preferences_t *);
/// 在原文锚点应用已有全局默认，显示成功后保存继承标记；未设全局使用内置字体。
/// Apply existing global defaults at the original anchor and save inheritance after presentation; absent global uses the resident font.
pn_status_t pn_epub_app_font_inherit(pn_epub_app_t *,uint64_t,pn_reader_present_fn,void *);

/// 当前正文字体（借用，不可关闭；字体已挂起时engine为空）。排版预览用它按草稿字号试排。
/// The current body font (borrowed, never close it; its engine is empty while fonts are suspended). The typesetting preview uses it to sample the draft size.
pn_font_t *pn_epub_app_body_font(const pn_epub_app_t *app);

/// 章节（spine）数量与当前显示所在章节序号（从0起）；尚无显示位置返回PN_EMPTY。
/// Section (spine) count and the zero-based section of the displayed page; PN_EMPTY before anything is displayed.
pn_status_t pn_epub_app_section_info(pn_epub_app_t *,size_t *count,size_t *current);
/// 跳到第index章开头（从0起）；成功确认后可用“返回跳转前位置”。/ Jump to the start of section index (zero-based); "return to the position before the jump" works after a confirmed jump.
pn_status_t pn_epub_app_section_jump(pn_epub_app_t *,size_t index,uint64_t,pn_reader_present_fn,void *);
/// 以元素为页首，元素零表示章首。/ Start at an element or at chapter start for zero.
pn_status_t pn_epub_app_element_jump(pn_epub_app_t *,size_t index,unsigned element,uint64_t,pn_reader_present_fn,void *);
/// 资源路径所在章节（从0起）与章节总数；不是章节资源返回PN_EMPTY。/ Zero-based section of a resource path and the section count; PN_EMPTY when the path is not a section.
pn_status_t pn_epub_app_section_of(pn_epub_app_t *,const char *path,size_t *index,size_t *count);
/// 最近确认页面的全书进度（万分比）、spine 下标和数量。/ Whole-book progress of the confirmed page in basis points, spine index and count.
pn_status_t pn_epub_app_percent(pn_epub_app_t *,unsigned *basis,size_t *section,size_t *count);
/// 书签锁屏与最近阅读共用的已确认位置，排除摘录预览。/ Confirmed reading position for bookmark lock and recents, excluding excerpt previews.
pn_status_t pn_epub_app_recent_percent(const pn_epub_app_t *,unsigned *basis,size_t *section,size_t *count);
/// 百分比落在哪一章（从0起）。/ The section (zero-based) a percentage falls into.
pn_status_t pn_epub_app_percent_section(pn_epub_app_t *,unsigned basis,size_t *section);
/// 按全书百分比定位到节内正文页，确认后可返回。/ Jump to the body page containing the book percentage. Confirmation retains the return location.
pn_status_t pn_epub_app_jump_percent(pn_epub_app_t *,unsigned basis,uint64_t,pn_reader_present_fn,void *);

/// 接入全局刷新周期，保留已计页数；不写逐书排版。/ Apply global refresh period, retaining counted turns without writing per-book style.
void pn_epub_app_refresh_period(pn_epub_app_t *app,unsigned pages);
/// 显示owner确认整屏清理后，由产品owner重置计数。/ Product owner resets the counter after display owner confirms full cleaning.
void pn_epub_app_refresh_reset(pn_epub_app_t *app);

/// 跟随全局并呈现目标设置页；无全局记录使用内置字体。/ Inherit global defaults and present the destination; absent defaults use the resident face.
pn_status_t pn_epub_app_font_inherit_view(pn_epub_app_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);
/// 当前接受的字体是否跟随全局；预览不改变它。/ Whether the accepted font follows global defaults; previews do not change it.
bool pn_epub_app_font_is_inherited(const pn_epub_app_t *);

/// 拷贝已校验OPF作品名/作者；要求已呈现正文并验证源，不重新解析或读正文。/ Copy validated OPF title/author after a body presentation and source validation, without reparsing or body reads.
pn_status_t pn_epub_app_book_display(pn_epub_app_t *app,pn_book_display_t *display);

/// 借用当前资源owner，不取得所有权或访问文件。/ Borrow the current resource owner without taking ownership or accessing files.
pn_status_t pn_epub_app_paper_context(pn_epub_app_t *,pn_pool_t **,pn_media_t **);

/// owner同步接收成功最近记录快照，接收者须活过会话或显式解除；不转移所有权。/ Owner synchronously observes successful recents; receiver must outlive the session or be detached, without ownership transfer.
void pn_epub_app_recent_observer(pn_epub_app_t *,pn_recent_observer_fn,void *);

/// 同源整书索引步：BUSY接续、OK为已完整提交；EMPTY为当前不能构建，失败不改变阅读位置。/ Shared whole-book index step: BUSY continues, OK means fully committed; EMPTY means unavailable, and failures preserve reading position.
pn_status_t pn_epub_app_index_step(pn_epub_app_t *,pn_book_index_state_t *);

/// 只读调度资格，不读取文件或推进编译。/ Query scheduling eligibility without file I/O or compilation.
bool pn_epub_app_index_pending(const pn_epub_app_t *);

/// 邻页预热后分步保存当前页/下一页续读包，失败不影响阅读。/ After neighbor warming, incrementally persist current/next resume frames; failure leaves reading intact.
pn_status_t pn_epub_app_resume_cache_idle(pn_epub_app_t *);
/// 可选续读写入仍借用帧；不等于整书索引完成。/ Optional resume writing still borrows a frame, independently of whole-book completion.
bool pn_epub_app_resume_cache_pending(const pn_epub_app_t *);

/// 离开阅读后可用同一冻结帧分步收口当前页，不生成邻页；可选缓存失败不等于进度保存失败。
/// 校验未完时逐步继续完整校验，通过后才借帧写包。/ Advance unfinished full verification before borrowing the frame for writing.
/// Incrementally checkpoint the frozen current page after leaving reading; never generate neighbors or confuse optional-cache failure with progress failure.
pn_status_t pn_epub_app_resume_checkpoint_step(pn_epub_app_t *);
/// 当前页可选收口待办，不读文件。/ Query optional current-page checkpoint work without file I/O.
bool pn_epub_app_resume_checkpoint_pending(const pn_epub_app_t *);
/// 当前排版是否隐藏上下栏（状态栏与页脚）。/ Whether the active style hides top/bottom bars (status bar and footer).
bool pn_epub_app_bars_hidden(const pn_epub_app_t *);
/// 提取当前可见 EPUB 页屏幕坐标 (x,y) 附近的查词候选词列表；未命中文字时返回 PN_EMPTY。
/// Extract dictionary lookup candidates near screen coordinate (x,y) on the current visible EPUB page; returns PN_EMPTY when no text is hit.
pn_status_t pn_epub_app_word_at(pn_epub_app_t *app,int x,int y,char out[][PN_DICT_WORD_MAX],size_t max_out,size_t *count_out);

#define PN_FOOTNOTE_TEXT_MAX 2048u ///< 弹窗脚注最大 UTF-8 字节数 / Maximum UTF-8 bytes extracted for a footnote popup
#define PN_FOOTNOTE_LABEL_MAX 48u ///< 脚注标题标记最大 UTF-8 字节数 / Maximum UTF-8 bytes for footnote marker label
/// 命中的 EPUB 脚注元数据与跳转目标。/ Resolved EPUB footnote metadata and jump target.
typedef struct {
    char label[PN_FOOTNOTE_LABEL_MAX]; ///< 正文标记文字（如“[103]”或“①”）/ Inline marker text (e.g. "[103]" or "①")
    char path[PN_ZIP_PATH_MAX]; ///< 脚注目标资源路径 / Footnote target resource path
    char fragment[PN_RESOURCE_FRAGMENT_MAX]; ///< 脚注目标锚点id（可空）/ Footnote target anchor ID (may be empty)
    pn_xhtml_position_t anchor; ///< 目标锚点语义位置（可跳转时有效）/ Target anchor semantic position when jumpable
    int marker_y; ///< 命中的正文标记屏幕纵坐标（用于决定弹窗居底或居顶避让）/ Hit marker screen Y coordinate for automatic bottom/top sheet placement
    bool can_jump; ///< 是否支持“前往脚注”跳转到正文位置 / Whether "Go to footnote" jump is supported
    bool truncated; ///< 脚注正文是否超过输出缓冲被安全截断 / Whether footnote body was truncated cleanly
    bool explicit_note; ///< 链接是否带明确脚注语义 / Whether the link carried explicit footnote semantics
} pn_epub_footnote_t;

/// 命中当前可见 EPUB 页屏幕坐标 (x,y) 处的脚注/注释链接并提取弹窗正文；未命中返回 PN_EMPTY。
/// Hit-test screen coordinate (x,y) on the current visible EPUB page for a footnote/annotation link and extract popup body text; returns PN_EMPTY on miss.
pn_status_t pn_epub_app_footnote_at(pn_epub_app_t *app,int x,int y,pn_epub_footnote_t *meta,char *text,size_t text_cap,size_t *text_len);

/// 跳转到脚注目标位置并记录原页为返回锚点（复用书签返回入口）。
/// Jump to a footnote target while saving the current page as a return anchor (reusing bookmark return).
pn_status_t pn_epub_app_footnote_jump(pn_epub_app_t *app,const pn_epub_footnote_t *note,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 查询 EPUB 当前页屏幕坐标 (x,y) 所在整句是否已高亮摘录。/ Query whether the sentence at screen (x,y) on the EPUB page is highlighted.
/// 由可见页的摘录缓存判定选区状态。/ Test the range against highlights loaded for the visible page.
bool pn_epub_app_selection_highlighted(pn_epub_app_t *app,const pn_highlight_t *range);
/// 取当前页两触点间的文本和来源范围，可在临时帧标出所选字形。/ Resolve the visible text between two points and optionally mark its glyphs on an overlay.
pn_status_t pn_epub_app_select_text(pn_epub_app_t *app,int x,int y,int end_x,int end_y,pn_highlight_t *out,pn_frame_t *overlay);
/// 用已选范围切换摘录。/ Toggle an excerpt using the resolved selection.
pn_status_t pn_epub_app_toggle_selection(pn_epub_app_t *app,const pn_highlight_t *selection,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap);
pn_status_t pn_epub_app_highlight_at(pn_epub_app_t *app,int x,int y,bool *highlighted);
/// 切换 EPUB 屏幕坐标 (x,y) 所在整句的高亮摘录状态；present 非空时立即重绘当前页。
/// Toggle sentence highlight at screen (x,y) on EPUB; repaints immediately when present != NULL.
pn_status_t pn_epub_app_highlight_toggle(pn_epub_app_t *app,int x,int y,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap);
/// 分页列出本书有效摘录。/ Page live highlights for this EPUB book.
pn_status_t pn_epub_app_highlight_list(pn_epub_app_t *app,uint64_t after,pn_highlight_t *items,size_t capacity,size_t *count,bool *more);
/// 删除指定 ID 摘录并刷新缓存。/ Delete a highlight by ID and refresh render cache.
pn_status_t pn_epub_app_highlight_delete(pn_epub_app_t *app,uint64_t id);
/// 跳转到指定摘录位置并保留返回锚点。/ Jump to an EPUB highlight's location while preserving the return anchor.
pn_status_t pn_epub_app_highlight_jump(pn_epub_app_t *app,uint64_t id,uint64_t now,pn_reader_present_fn present,void *ctx);

/// 只读首屏回执与挂起状态，不发起 I/O。/ Query a confirmed frame and suspension without I/O.
bool pn_epub_app_visible(const pn_epub_app_t *,bool *suspended);

/// 已到期且无活动写者，不等待仅脏的来源。/ Due with no active writer, ignoring merely dirty sources.
bool pn_epub_app_recent_due(const pn_epub_app_t *,uint64_t);

/// 外置字体探测边界，重试前释放可恢复字体引擎。/ External font probe boundary, suspending recoverable engines before retry.
pn_status_t pn_epub_app_font_room(pn_epub_app_t *,bool retry);
