/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：同源TXT应用控制器，连接文件、字体、显示确认与保存。
 * English: shared TXT application controller connecting files, fonts, presentation confirmation and saving.
 * 冻结：一个owner；不格式化，不执行硬件电源操作；关闭失败保留会话。
 * Frozen: one owner; no formatting or hardware power operations; retain session on close failure.
 */
#pragma once
/// 已知 TXT 的首段探测范围，超过此位置的续读使用整书检查点。/ Prefix probe extent; deeper TXT restores use whole-source checkpoints.
#define PN_TXT_OPEN_PREFIX_BYTES (256u*1024u)
#include "pn_font_preferences.h"
#include "pn_catalog.h"
#include "pn_reader.h"
#include "pn_display.h"
#include "pn_font.h"
#include "pn_text_file.h"
#include "pn_bookmarks.h"
#include "pn_highlights.h"
#include "pn_recent.h"
#include "pn_style.h"
#include "pn_page_bitmap.h"
#include "pn_stardict.h"
typedef struct {void *impl;} pn_reader_app_t; ///< 初始impl=NULL / Initially impl=NULL
/// 补齐未显示对象的字体身份/介质检查，不排版、不显示或写记录。/ Complete font identity/media checks on an unshown object, without layout, presentation or record writes.
pn_status_t pn_reader_app_prepare_unshown_sources(pn_reader_app_t *);
/// 仅未显示对象，补齐字体身份并保留首屏排版候选；不绘制、显示或写记录。/ For a never-displayed object, finish font identity and retain first-page layout without rasterization, presentation or record writes.
pn_status_t pn_reader_app_prepare_unshown(pn_reader_app_t *);
/// 未显示首屏正文仍可绘制；不读取源或分配。/ Whether the unshown first body can still be painted, without source reads or allocation.
bool pn_reader_app_unshown_paint_pending(const pn_reader_app_t *);
/// 每步至多8节点，借原帧绘正文，保留reserve余量；失败停止可选绘制，前台仍可正常OPEN。/ Paint at most eight body nodes per step into the original frame, preserving reserve headroom; failure stops optional painting while normal OPEN remains available.
pn_status_t pn_reader_app_paint_unshown(pn_reader_app_t *,size_t budget,size_t reserve);
/// 接管前验证未显示对象的原书/字体源，PC额外重查外部变化。/ Verify a never-displayed object's book/font sources before handoff, including external host changes.
pn_status_t pn_reader_app_verify_unshown(pn_reader_app_t *);
/// 丢弃未显示对象及其自有首屏候选；其他设置事务仍拒绝，不保存阅读记录。/ Discard an unshown object and its owned first-page candidate; reject other settings transactions and save no reading records.
pn_status_t pn_reader_app_discard_unshown(pn_reader_app_t *);
/// 只接受已保存挂起会话，校验原书/字体源，不绘制或推进位置。/ Accept only a saved suspended session and verify original book/font sources without drawing or advancing position.
pn_status_t pn_reader_app_retained_ready(pn_reader_app_t *);
/// 挂起后有延后的进度、近期记录或可重建缓存待写 / Deferred progress, recents or rebuildable caches await writing after suspend
bool pn_reader_app_deferred_pending(const pn_reader_app_t *);
/// 导出已确认页的近期展示条目，不读写文件，不替代逐书位置。/ Export the confirmed page's recent display item without I/O or replacing per-book progress.
pn_status_t pn_reader_app_recent_item(const pn_reader_app_t *,pn_recent_item_t *);
/// 先提交必要的进度及近期日志，再推进缓存；挂起后可调用。失败保留待写，释放/关闭强制写出。
/// Commit mandatory progress and recents before advancing caches, also while suspended; failures stay pending and release/close force saving.
pn_status_t pn_reader_app_deferred_flush(pn_reader_app_t *);
/// 验证选择的路径/介质就是当前会话的源，不读文件内容。/ Verify the selected path/media are this session's source, without content reads.
pn_status_t pn_reader_app_retained_source(const pn_reader_app_t *,pn_media_t *,const char *);
/// 释放前提交未完成的进度/近期记录；失败保留对象，未确认候选返回BUSY。/ Commit pending progress/recents before release; failures retain the object and unconfirmed candidates return BUSY.
pn_status_t pn_reader_app_release_retained(pn_reader_app_t *);
/// 空闲预排下一页，不呈现/写进度；候选设置和睡眠时跳过。/ Idle next-page preparation without display/progress writes; skip draft settings and sleep.
pn_status_t pn_reader_app_prefetch(pn_reader_app_t *app);
/// 下一页仍有字形待预热，调用方可缩短空闲间隔。/ Next-page glyphs remain to warm, so callers may shorten idle gaps.
bool pn_reader_app_warm_pending(const pn_reader_app_t *app);
/// 面板扫描期间的一小步，为待确认页准备下一页；OK表示做了工作，EMPTY表示无事可做或应停止。
/// A small step during a panel scan preparing the page after the pending one; OK when work was done, EMPTY when idle or overlap should stop.
pn_status_t pn_reader_app_overlap(pn_reader_app_t *app);
/// 可选整页正文预绘制开关，诊断/欠载退路；不改变位置。/ Optional full-body prerender switch for diagnostics/underrun fallback, preserving location.
pn_status_t pn_reader_app_prerender(pn_reader_app_t *,bool);
/// 当前会话的预绘制统计，不读硬件。/ Current-session prerender stats without hardware reads.
pn_page_bitmap_stats_t pn_reader_app_prerender_stats(const pn_reader_app_t *);

typedef enum {
    PN_APP_OPEN=0, ///< 首次呈现/恢复 / First presentation or restore
    PN_APP_NEXT, ///< 下一页 / Next page
    PN_APP_PREVIOUS, ///< 上一页 / Previous page
    PN_APP_SMALLER, ///< 字号减2 / Reduce size by two
    PN_APP_LARGER, ///< 字号加2 / Increase size by two
    PN_APP_BEGINNING, ///< 书首 / Beginning
    PN_APP_TOOLS, ///< 点正文中央打开工具栏；只由输入识别器产生，应用不处理 / Center tap opens the toolbar; produced only by the input recognizer and never handled by the apps
    PN_APP_LOOKUP, ///< 长按正文查词；只由定时输入识别器产生，应用不处理 / Long-press body dictionary lookup; produced only by timed input recognizer and never handled by the apps
    PN_APP_TAP, ///< 正文轻点（关闭点按翻页时仍用于触发 EPUB 脚注弹窗，不触发翻页）/ Plain body tap (still triggers EPUB footnote popups even when tap-to-turn is disabled, without turning pages)
    PN_APP_TOC, ///< 快捷手势打开目录 / Gesture action: open TOC
    PN_APP_JUMP, ///< 快捷手势打开进度跳转 / Gesture action: open progress jump
    PN_APP_BOOKMARK, ///< 快捷手势一键加书签 / Gesture action: quick bookmark
    PN_APP_DICT_SEARCH, ///< 快捷手势打开手动查词 / Gesture action: open manual dictionary
    PN_APP_REFRESH, ///< 快捷手势立即整屏刷新 / Gesture action: full GC16 refresh
    PN_APP_AUTO_TURN, ///< 快捷手势开关自动翻页 / Gesture action: toggle auto page-turn
    PN_APP_HIGHLIGHT, ///< 长按正文按句高亮摘录（或取消摘录）/ Long-press sentence highlight toggle
    PN_APP_LONG_PRESS_MENU, ///< 长按正文呼出双选浮条（摘录 | 查词）/ Long-press dual action pill (Excerpt | Dictionary)
    PN_APP_LOCK, ///< 快捷锁屏 / Lock from reading
    PN_APP_PREV_CHAPTER, ///< 跳到上一节开头 / Jump to the start of the previous section
    PN_APP_NEXT_CHAPTER ///< 跳到下一节开头 / Jump to the start of the next section
} pn_reader_action_t;
typedef pn_status_t (*pn_reader_present_fn)(void *,const pn_frame_t *,pn_refresh_t);
/// state_dir可空禁用持久化；非空只创建此目录、按内容SHA独立A/B文件。
/// Null state_dir disables persistence; otherwise create only this directory and per-content-SHA A/B files.
pn_status_t pn_reader_app_open(pn_reader_app_t *app,pn_pool_t *pool,const char *book_path,
    const char *font_path,const char *state_dir,int pixels,uint64_t now_ms);
/// 调用真实推屏/窗口呈现回调；只有回调成功和显示确认成功才提交visible/save。
/// Call actual panel/window presentation callback; commit visible/save only after callback and display completion succeed.
pn_status_t pn_reader_app_step(pn_reader_app_t *app,pn_reader_action_t action,uint64_t now_ms,
    pn_reader_present_fn present,void *ctx);
/// 定期检查保存窗口；并非带deadline的异步存储服务。
/// Periodically check save windows; not an asynchronous storage service with deadlines.
pn_status_t pn_reader_app_tick(pn_reader_app_t *app,uint64_t now_ms);
/// 正文空闲且无按压时写待定近期记录，首屏后至少1.5秒；失败保留并限频重试，关闭/挂起仍保存。 / Write pending recents only during untouched body idle at least 1.5 seconds after display; retain and throttle failures, while close/suspend still save.
pn_status_t pn_reader_app_recent_idle(pn_reader_app_t *app,uint64_t now_ms);
/// 先保存屏障，保存失败不释放；成功后清理源，关闭I/O错误可在释放后报告。
/// Save barrier first, retain on save failure; clean sources on success, reporting close I/O errors after release.
pn_status_t pn_reader_app_close(pn_reader_app_t *app,uint64_t now_ms);
/// 保存后热挂起会话；预览/失败候选返回BUSY。/ Save then retain session; previews/failed candidates return BUSY.
pn_status_t pn_reader_app_suspend(pn_reader_app_t *,uint64_t);
/// 验证介质后呈现已确认正文，不解析、不推进位置。/ Validate media and redisplay confirmed body without parsing or advancing position.
pn_status_t pn_reader_app_resume(pn_reader_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 更新顶部时间/电量/充电状态；不翻页或保存位置，未变化返回EMPTY。/ Refresh time/battery/charging only; no navigation or position saves; EMPTY if unchanged.
pn_status_t pn_reader_app_status_refresh(pn_reader_app_t *,pn_reader_present_fn,void *);
/// 每次空闲推进一页，章页数就绪时重绘状态栏 / Advance one page while idle and repaint the status bar when ready.
pn_status_t pn_reader_app_chapter_tick(pn_reader_app_t *app,pn_reader_present_fn present,void *ctx);
/// 已显示位置或EMPTY；不返回待显示页。
/// Displayed location or EMPTY, never the prepared page.
pn_status_t pn_reader_app_progress(const pn_reader_app_t *app,pn_txt_progress_t *progress);
/// 返回已确认页的展示进度（0..10000），末页为10000；不改变用于续读的页首位置。
/// Get display progress for the confirmed page (0..10000), with 10000 on the last page; preserve the page-start resume location.
pn_status_t pn_reader_app_percent(const pn_reader_app_t *app,unsigned *basis_points);
/// 书签锁屏与最近阅读共用的正常阅读进度。/ Confirmed non-preview reading progress for bookmark lock and recents.
pn_status_t pn_reader_app_recent_percent(const pn_reader_app_t *app,unsigned *basis_points);

/// 设备路径借用已确认挂载的共享media，不初始化/重挂载它；源与传输共同仲裁。
/// Device path borrows a confirmed-mounted shared media without initializing/remounting it; arbitrate with transfers.
pn_status_t pn_reader_app_open_on_media(pn_reader_app_t *app,pn_pool_t *pool,pn_media_t *media,
    const char *book_path,const char *font_path,const char *state_dir,int pixels,uint64_t now_ms);
/// 快开：最近记录给出expected且文件大小等于expected_size时，只探测开头即排首屏，完整SHA/探测及外置正文字体SHA留给verify_step；否则同open_on_media。
/// Fast open: when a recent record supplies expected and the file size equals expected_size, probe only the start before the first screen, leaving the full SHA/probe and external body-font SHA to verify_step; otherwise identical to open_on_media.
pn_status_t pn_reader_app_open_trusted(pn_reader_app_t *app,pn_pool_t *pool,pn_media_t *media,const char *book_path,
    const char *font_path,const char *state_dir,int pixels,uint64_t now_ms,const pn_book_id_t *expected,uint64_t expected_size);
/// 是否仍有快开后的后台复核。/ Whether background verification after fast opening remains.
bool pn_reader_app_verify_pending(const pn_reader_app_t *app);
/// 空闲时推进一块复核（32KiB）：EMPTY无任务，BUSY/CANCELLED待续，OK完成；STALE_JOB内容已变、CORRUPT编码与快开不符或字体损坏，调用方关闭后按完整路径重开。
/// Advance one verification block (32 KiB) when idle: EMPTY without work, BUSY/CANCELLED continue, OK done; STALE_JOB for changed content, CORRUPT for an encoding mismatch with fast opening or a damaged font, after which callers close and reopen through the complete path.
pn_status_t pn_reader_app_verify_step(pn_reader_app_t *app);
/// owner检测拔卡后立即失效源和pending；不画屏、不挂载、不丢最后已显示位置。
/// Expire source and pending work after owner detects media loss; no paint/mount or loss of last displayed position.
pn_status_t pn_reader_app_media_lost(pn_reader_app_t *app);

/// 使用已显示页首添加持久书签；无state-dir返回UNSUPPORTED。
/// Add a persistent bookmark at the displayed page start; UNSUPPORTED without state-dir.
pn_status_t pn_reader_app_bookmark_add(pn_reader_app_t *app,const char *label,uint64_t *id);
/// 同源分页书签列表，错误count=0。/ Shared bookmark pages; errors set count=0.
pn_status_t pn_reader_app_bookmark_list(pn_reader_app_t *app,uint64_t after,pn_txt_bookmark_t *items,size_t capacity,size_t *count,bool *more);
/// 改名不改变当前位置。/ Rename without changing the reading location.
pn_status_t pn_reader_app_bookmark_rename(pn_reader_app_t *app,uint64_t id,const char *label);
/// caller确认后删除，进度不变。/ Delete after caller confirmation, preserving progress.
pn_status_t pn_reader_app_bookmark_delete(pn_reader_app_t *app,uint64_t id);
/// 跳转呈现成功才改当前位置，并保留返回锚点。
/// Change location only after successful jump presentation, keeping a return anchor.
pn_status_t pn_reader_app_bookmark_jump(pn_reader_app_t *app,uint64_t id,uint64_t now_ms,pn_reader_present_fn present,void *ctx);
/// 返回跳转前锚点，成功呈现才消费返回点。
/// Return to the pre-jump anchor, consuming it only after successful presentation.
pn_status_t pn_reader_app_bookmark_return(pn_reader_app_t *app,uint64_t now_ms,pn_reader_present_fn present,void *ctx);

typedef pn_status_t (*pn_reader_overlay_fn)(void *,pn_font_t *,pn_font_t *,pn_frame_t *);
/// 常驻正文叠层；paint只绘制，complete仅在正文推屏完成后通知，资源由控制层拥有。
/// Persistent body decoration; paint only draws, complete reports body presentation, and the controller owns resources.
typedef struct {
    void *ctx; ///< 叠层状态 / Decoration state
    pn_status_t (*paint)(void *,pn_frame_t *); ///< 正文绘制后调用 / Called after body drawing
    void (*complete)(void *,const pn_frame_t *,bool); ///< 成功呈现才保存锁屏底图 / Save the lock underlay only after successful presentation
} pn_reader_body_layer_t;
/// 绑定/清除正文叠层；不影响工具页，不取得资源所有权。/ Bind/clear a body decoration without affecting tool pages or taking ownership.
pn_status_t pn_reader_app_body_layer(pn_reader_app_t *app,const pn_reader_body_layer_t *layer);
/// paint借用常驻UI字体、可空36px正文回退字体和帧；纯绘制，不提交阅读位置。
/// paint borrows resident UI font, nullable 36px body fallback and frame; paint only, without location commits.
/// 仅GC16/GL16；之后正文强刷。/ GC16/GL16 only; force full reader refresh afterwards.
pn_status_t pn_reader_app_overlay(pn_reader_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx,pn_refresh_t profile);
/// 借用同一绘制帧补画局部UI，保留续读准备。/ Borrow the same drawing frame for local UI without changing resume preparation.
pn_status_t pn_reader_app_overlay_patch(pn_reader_app_t *,pn_reader_overlay_fn,void *,pn_reader_present_fn,void *);
/// 上一次导航是否确认（保存错误可能在确认之后），用于界面切换。
/// Whether the last navigation was confirmed (saving may fail afterwards), for UI transitions.
bool pn_reader_app_last_confirmed(const pn_reader_app_t *app);
/// 当前会话是否有书签跳转返回点。/ Whether this session has a bookmark return anchor.
bool pn_reader_app_bookmark_can_return(const pn_reader_app_t *app);
/// 未显示时也可核对内容身份；错误不改输出。
/// Check content identity before presentation too; errors preserve output.
pn_status_t pn_reader_app_identity(const pn_reader_app_t *app,pn_book_id_t *book);
/// 打开时所选字体缺失/被替换而暂用启动默认字体；记录未改。/ The saved font was missing or replaced at open, so the startup default is in use; the record is unchanged.
bool pn_reader_app_font_unavailable(const pn_reader_app_t *app);
/// 最近历史记录错误，不替代进度保存状态。
/// Recent-history recording error, distinct from progress-save status.
pn_status_t pn_reader_app_recent_status(const pn_reader_app_t *app);
/// 当前可见排版值；不写存储。/ Current visual style without storage writes.
pn_status_t pn_reader_app_style_get(const pn_reader_app_t *app,pn_style_t *style);
/// 当前排版是否跟随全局默认（无单书排版覆盖）；预览不改变它。/ Whether the accepted typesetting follows global defaults (no per-book override); previews do not change it.
bool pn_reader_app_style_is_inherited(const pn_reader_app_t *app);
/// 读取全局默认排版配置（未设全局时返回出厂舒适默认）；不改当前书状态。/ Read the global default typesetting (falling back to factory defaults if unset) without altering this book.
pn_status_t pn_reader_app_style_global_get(const pn_reader_app_t *app,pn_style_t *style);
/// 草稿重排并呈现，保留进入时的源锚点，不保存配置。
/// Reflow and present a draft at the entry source anchor without saving configuration.
pn_status_t pn_reader_app_style_preview(pn_reader_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 原锚点草稿重排并在同一帧上叠画底部半屏微调卡，零额外帧缓存。/ Reflow a draft at the entry anchor and paint a bottom half-sheet onto the same frame without extra framebuffers.
pn_status_t pn_reader_app_style_preview_sheet(pn_reader_app_t *app,const pn_style_t *style,pn_reader_overlay_fn sheet,void *sheet_ctx,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 状态栏高度变化后按当前样式重新计算正文区域并重绘。/ Recompute the body viewport and repaint after status-bar inset changes.
pn_status_t pn_reader_app_relayout_chrome(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 当前书籍状态栏是否跟随全局默认（无本书独立状态栏覆盖）。/ Whether this book's status bar follows global defaults (no per-book override).
bool pn_reader_app_status_bar_is_inherited(const pn_reader_app_t *app);
/// 保存本书独立阅读状态栏配置（不影响全局和其他书籍）并立即更新本书生效快照。/ Persist per-book reading status-bar prefs (without touching global or other books) and activate the book override.
pn_status_t pn_reader_app_status_bar_save(pn_reader_app_t *app,const pn_status_bar_prefs_t *prefs);
/// 清除本书独立状态栏覆盖并恢复跟随全局状态栏设置。/ Clear per-book status-bar override and restore following the global status bar.
pn_status_t pn_reader_app_status_bar_use_global(pn_reader_app_t *app);
/// 成功呈现后同步保存；失败保留应用意图供重试。
/// Save synchronously after successful presentation; retain apply intent on failure for retry.
pn_status_t pn_reader_app_style_apply(pn_reader_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 将指定排版配置保存为全局默认（写入状态目录global_style.a/b，不改当前书状态）。/ Save style as the global default into state_dir/global_style.a/b without altering current book state.
pn_status_t pn_reader_app_style_save_global(pn_reader_app_t *app,const pn_style_t *style);
/// 清除本书单独排版覆盖并立即应用全局默认排版（无全局记录时回落出厂默认）。/ Clear per-book style override and apply global default typesetting immediately.
pn_status_t pn_reader_app_style_use_global(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 取消未提交草稿，恢复原值和源锚点；不擦损坏配置。
/// Cancel uncommitted drafts and restore style/source anchor without erasing corrupt configuration.
pn_status_t pn_reader_app_style_cancel(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx);

/// 首次显示前绑定可选备用TTF，先校验；已有显示或备用返回BUSY。/ Bind optional fallback TTF before first display, validating first; BUSY after display or existing fallback.
pn_status_t pn_reader_app_fallback_font(pn_reader_app_t *,const char *);

/// 原文锚点预览完整字体选择，不写记录。/ Preview concrete font preferences at original anchor without writing records.
pn_status_t pn_reader_app_font_preview(pn_reader_app_t *,const pn_font_preferences_t *,uint64_t,pn_reader_present_fn,void *);
/// 原文确认显示后逐书保存，失败保留待提交意图。/ Save per-book after actual anchored presentation, retaining pending intent on failure.
pn_status_t pn_reader_app_font_apply(pn_reader_app_t *,const pn_font_preferences_t *,uint64_t,pn_reader_present_fn,void *);
/// 恢复旧字体及原锚点；失败不丢候选或待提交请求。/ Restore accepted fonts/original anchor, retaining candidate/pending request on failure.
pn_status_t pn_reader_app_font_cancel(pn_reader_app_t *,uint64_t,pn_reader_present_fn,void *);
/// 候选字体直接呈现在目标设置页，确认后保存；不呈现中间正文帧。/ Present candidate fonts directly in the destination settings page and save after confirmation, without an intermediate body frame.
pn_status_t pn_reader_app_font_apply_view(pn_reader_app_t *,const pn_font_preferences_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);
/// 恢复字体后直接呈现目标设置页，确认/失败屏障保持。/ Restore fonts directly into the destination settings page, retaining confirmation/failure barriers.
pn_status_t pn_reader_app_font_cancel_view(pn_reader_app_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);


/// 当前字体组及默认目录，错误不改输出。/ Current font set and default directory, preserving outputs on error.
pn_status_t pn_reader_app_fonts_get(pn_reader_app_t *,pn_font_preferences_t *,char *directory,size_t capacity);
/// 借用书源租约读取字体专用分页。/ Read font-only pages under the borrowed book-source lease.
pn_status_t pn_reader_app_fonts_page(pn_reader_app_t *,const char *,const char *,bool reverse,pn_catalog_page_t *);
/// 校验候选字体，返回实际引用、名称与默认样例缺字统计。/ Verify a candidate and return actual reference, names and default-sample missing counts.
pn_status_t pn_reader_app_fonts_probe(pn_reader_app_t *,const pn_catalog_item_t *,pn_font_reference_t *,pn_font_info_t *,unsigned *,unsigned *);

/// 设置全局默认，不改活动字体或逐书覆盖；写失败由重试/关闭屏障处理。
/// Set global defaults without changing active fonts or per-book overrides; retry/close handles write failures.
pn_status_t pn_reader_app_font_default(pn_reader_app_t *,const pn_font_preferences_t *);
/// 在原文锚点应用已有全局默认，显示成功后保存继承标记；未设全局使用内置字体。
/// Apply existing global defaults at the original anchor and save inheritance after presentation; absent global uses the resident font.
pn_status_t pn_reader_app_font_inherit(pn_reader_app_t *,uint64_t,pn_reader_present_fn,void *);

/// 当前正文字体（借用，不可关闭；字体已挂起时engine为空）。排版预览用它按草稿字号试排。
/// The current body font (borrowed, never close it; its engine is empty while fonts are suspended). The typesetting preview uses it to sample the draft size.
pn_font_t *pn_reader_app_body_font(const pn_reader_app_t *app);

/// 跳到全书basis_points/10000处（按原文件字节比例，落点由阅读层对齐到字符边界）；成功确认后可用“返回跳转前位置”。
/// Jump to basis_points/10000 of the book (by original-file byte share; the reading layer aligns to a character boundary); "return to the position before the jump" works after a confirmed jump.
pn_status_t pn_reader_app_jump_percent(pn_reader_app_t *app,unsigned basis_points,uint64_t now_ms,pn_reader_present_fn present,void *ctx);


/// 接入全局刷新周期，保留已计页数；不写逐书排版。/ Apply global refresh period, retaining counted turns without writing per-book style.
void pn_reader_app_refresh_period(pn_reader_app_t *app,unsigned pages);
/// 显示owner确认整屏清理后，由产品owner重置计数。/ Product owner resets the counter after display owner confirms full cleaning.
void pn_reader_app_refresh_reset(pn_reader_app_t *app);

/// 跟随全局并呈现目标设置页；无全局记录使用内置字体。/ Inherit global defaults and present the destination; absent defaults use the resident face.
pn_status_t pn_reader_app_font_inherit_view(pn_reader_app_t *,pn_reader_overlay_fn,void *,uint64_t,pn_reader_present_fn,void *);
/// 当前接受的字体是否跟随全局；预览不改变它。/ Whether the accepted font follows global defaults; previews do not change it.
bool pn_reader_app_font_is_inherited(const pn_reader_app_t *);

/// 借用当前资源owner，不取得所有权或访问文件。/ Borrow the current resource owner without taking ownership or accessing files.
pn_status_t pn_reader_app_paper_context(pn_reader_app_t *,pn_pool_t **,pn_media_t **);

/// 新输入归还可选TF写任务，不提交缓存或改变阅读位置。/ New input returns optional TF writer resources without committing caches or changing reading position.
void pn_reader_app_cache_activity(pn_reader_app_t *,uint64_t now);

/// owner同步接收成功最近记录快照，接收者须活过会话或显式解除；不转移所有权。/ Owner synchronously observes successful recents; receiver must outlive the session or be detached, without ownership transfer.
void pn_reader_app_recent_observer(pn_reader_app_t *,pn_recent_observer_fn,void *);

/// 同源整书索引步：BUSY接续、OK为已完整提交；EMPTY为当前不能构建，失败不改变阅读位置。/ Shared whole-book index step: BUSY continues, OK means fully committed; EMPTY means unavailable, and failures preserve reading position.
pn_status_t pn_reader_app_index_step(pn_reader_app_t *,pn_book_index_state_t *);

/// 只读调度资格，不读取文件或推进编译。/ Query scheduling eligibility without file I/O or compilation.
bool pn_reader_app_index_pending(const pn_reader_app_t *);

/// 邻页预热后分步保存当前页/下一页续读包，失败不影响阅读。/ After neighbor warming, incrementally persist current/next resume frames; failure leaves reading intact.
pn_status_t pn_reader_app_resume_cache_idle(pn_reader_app_t *);
/// 可选续读写入仍借用帧；不等于整书索引完成。/ Optional resume writing still borrows a frame, independently of whole-book completion.
bool pn_reader_app_resume_cache_pending(const pn_reader_app_t *);

/// 离开阅读后可用同一冻结帧分步收口当前页，不生成邻页；可选缓存失败不等于进度保存失败。
/// Incrementally checkpoint the frozen current page after leaving reading; never generate neighbors or confuse optional-cache failure with progress failure.
pn_status_t pn_reader_app_resume_checkpoint_step(pn_reader_app_t *);
/// 当前页可选收口待办，不读文件。/ Query optional current-page checkpoint work without file I/O.
bool pn_reader_app_resume_checkpoint_pending(const pn_reader_app_t *);
/// 当前排版是否隐藏上下栏（状态栏与页脚）。/ Whether the active style hides top/bottom bars (status bar and footer).
bool pn_reader_app_bars_hidden(const pn_reader_app_t *);
/// 提取当前可见页屏幕坐标 (x,y) 附近的查词候选词列表；未命中文字时返回 PN_EMPTY。
/// Extract dictionary lookup candidates near screen coordinate (x,y) on the current visible page; returns PN_EMPTY when no text is hit.
pn_status_t pn_reader_app_word_at(pn_reader_app_t *app,int x,int y,char out[][PN_DICT_WORD_MAX],size_t max_out,size_t *count_out);
/// 查询屏幕坐标 (x,y) 所在整句是否已高亮摘录。/ Query whether the sentence at screen (x,y) is currently highlighted.
/// 由可见页的摘录缓存判定选区状态。/ Test the range against highlights loaded for the visible page.
bool pn_reader_app_selection_highlighted(pn_reader_app_t *app,const pn_highlight_t *range);
/// 取当前页两触点间的文本和来源范围，可在临时帧标出所选字形。/ Resolve the visible text between two points and optionally mark its glyphs on an overlay.
pn_status_t pn_reader_app_select_text(pn_reader_app_t *app,int x,int y,int end_x,int end_y,pn_highlight_t *out,pn_frame_t *overlay);
/// 用已选范围切换摘录。/ Toggle an excerpt using the resolved selection.
pn_status_t pn_reader_app_toggle_selection(pn_reader_app_t *app,const pn_highlight_t *selection,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap);
pn_status_t pn_reader_app_highlight_at(pn_reader_app_t *app,int x,int y,bool *highlighted);
/// 切换屏幕坐标 (x,y) 所在整句的高亮摘录状态；present 非空时立即重绘当前页。
/// Toggle sentence highlight at screen (x,y); repaints immediately when present != NULL.
pn_status_t pn_reader_app_highlight_toggle(pn_reader_app_t *app,int x,int y,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap);
/// 分页列出本书有效摘录。/ Page live highlights for this book.
pn_status_t pn_reader_app_highlight_list(pn_reader_app_t *app,uint64_t after,pn_highlight_t *items,size_t capacity,size_t *count,bool *more);
/// 删除指定 ID 摘录并刷新缓存。/ Delete a highlight by ID and refresh render cache.
pn_status_t pn_reader_app_highlight_delete(pn_reader_app_t *app,uint64_t id);
/// 跳转到指定摘录位置并保留返回锚点。/ Jump to a highlight's position while preserving the return anchor.
pn_status_t pn_reader_app_highlight_jump(pn_reader_app_t *app,uint64_t id,uint64_t now,pn_reader_present_fn present,void *ctx);

/// 只读首屏回执与挂起状态，不发起 I/O。/ Query a confirmed frame and suspension without I/O.
bool pn_reader_app_visible(const pn_reader_app_t *,bool *suspended);

/// 释放空闲画布并保留开关。/ Release idle canvas preserving its setting.
pn_status_t pn_reader_app_trim_bitmap(pn_reader_app_t *);

/// 外置字体探测边界，重试前释放可恢复字体引擎。/ External font probe boundary, suspending recoverable engines before retry.
pn_status_t pn_reader_app_font_room(pn_reader_app_t *,bool retry);
