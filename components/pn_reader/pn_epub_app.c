/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：EPUB应用资源、实际页绘制、显示回执及保存屏障装配。
 * English: EPUB resources, actual page rendering, display receipts and save-barrier wiring.
 * 冻结：一个串行owner，不写电源/标定，不自动挂载或格式化。
 * Frozen: one serialized owner; no power/calibration writes, automatic mounts or formatting.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_chapter_pages.h"
#include "pn_chapter_art.h"
#include "pn_profile.h"
#include "pn_crc32.h"
#include "pn_resume.h"
#include "pn_bootstrap.h"
#include "pn_source_blocks.h"
#include "pn_brand.h"
#include "pn_sd_layout.h"
#include "pn_epub_app.h"
#include "pn_layout_profiles.h"
#include "pn_semantic_file.h"
#include "pn_refresh_policy.h"
#include "pn_paper.h"
#include "pn_widgets.h"
#include "pn_font_chain.h"
#include "pn_style_fonts.h"
#include "pn_font_preferences.h"
#include "pn_font_set.h"
#include "pn_font_preview.h"
#include "pn_reader_chrome.h"
#include "pn_vertical.h"
#include "pn_first_paint.h"
#include "pn_epub_image_cache.h"
#include "pn_builtin_art.h"
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#ifdef ESP_PLATFORM
#include "esp_random.h"
#endif
typedef struct {
    pn_bootstrap_t bootstrap;bool bootstrap_dirty; ///< 原验证模型的可选启动包与取消重试 / Optional bootstrap of original verified models, retried after cancellation
    pn_source_blocks_t blocks;pn_text_source_t raw_book_source; ///< 分块版本证明独立于整书身份备忘 / Block-version proof is separate from whole-source identity memo
    size_t source_resume_section;bool source_resume_checked; ///< 同代只读资源闭包已核对的最近章 / Latest chapter whose dependency closure was checked under the same immutable lease
    bool source_reimported; ///< 旧版本变化后按完整SHA重新导入 / Reimported with a complete SHA after the previous version changed
    pn_xhtml_dependencies_t dependencies[2]; ///< 与同代样式依赖配对的图片标记 / Image markup paired with the validated same-generation style dependencies
    size_t source_styles[2];unsigned source_style_count,source_style_slot; ///< 同代当前/相邻章实际样式依赖 / Same-generation actual style dependencies for current/adjacent chapters
    pn_resume_t resume; ///< 空闲借帧落盘，下一页由pin保护 / Idle frame borrow, with next-page pin protection
    pn_book_id_t resume_key;pn_style_t resume_style; ///< 布局与完整绘制身份 / Layout and complete visual identity
    bool resume_key_valid,resume_bound,resume_dirty,resume_next_dirty; ///< 绑定与待写槽 / Binding and pending slots
    bool resume_pixels_ready,resume_good; ///< 本次恢复候选及完整绘制资格 / Restored candidate and complete-render eligibility
    bool next_continuing; ///< 同一次NEXT已开始分步排版，不逐步重读续读包 / This NEXT has started stepped layout; do not reread resume files on each step
    bool bitmap_image_failed; ///< 本目标图片预绘失败后退回前台，避免空闲反复重解码 / Fall back to foreground after image prerender failure instead of repeated idle decoding
    bool index_attempted; ///< 本布局是否已尝试绑定可选页表；续读命中不提前载入 / Whether optional page-index binding was attempted for this layout; resume hits do not load it eagerly
    bool unshown_resume,resume_open_probed; ///< 未显示的完整续读候选与本次查包资格 / Complete unshown resume candidate and one-shot opening probe
    unsigned resume_missing,resume_pixels; ///< 页脚复画所需字形状态 / Glyph state needed to repaint chrome
    pn_w_status_snapshot_t status; ///< 当前帧的状态带，热恢复未变时不重画 / Status band in the current frame; unchanged warm restores never redraw it
    pn_page_index_t page_index;uint32_t index_generation;uint32_t build_flushed;bool build_flushing,build_failed,build_complete,build_metrics; ///< 分批编译收口及本代失败退避 / Batched compiler draining and per-layout failure backoff
    pn_pool_t *pool;pn_media_t local,state;pn_media_t *media;pn_media_lease_t book_lease,font_lease,fallback_lease,state_lease;
    pn_text_file_t book_file,font_file,fallback_file;pn_text_source_t font_source,fallback_source;pn_book_id_t book;pn_zip_t zip;pn_epub_t epub;pn_toc_t toc;pn_epub_info_t info;
    pn_text_file_verify_t verify;bool verify_book;pn_text_source_t book_source; ///< 快开后的整书SHA后台复核 / Background whole-book SHA verification after fast opening
    bool verify_font;void *verify_font_handle;pn_book_id_t font_expected; ///< 外置正文字体只核对大小，完整SHA在首屏后复核 / External body font checks size only; full SHA is verified after the first frame
    bool verify_fallback;void *verify_fallback_handle;pn_book_id_t fallback_expected; ///< 补字字体同样延迟复核 / The fallback face is deferred and verified the same way
    bool font_recovery_pending; ///< 字体已降级，原位置正文等待成功重画 / Font degraded; body at the original position awaits a successful repaint
    pn_font_t body,ui;pn_font_chain_t chain;
    pn_style_fonts_t special_fonts; ///< 标题和引号字体 / Title and quote fonts
    pn_font_set_t font_live,font_draft;pn_font_t *managed_body;pn_font_chain_t *managed_chain;
    bool font_use_draft,font_preview,font_pending,font_render,global_pending;
    char boot_primary[PN_FONT_REFERENCE_PATH_MAX],boot_fallback[PN_FONT_REFERENCE_PATH_MAX];pn_font_preferences_t live_fonts;bool fonts_known,font_inherited;
    pn_font_preferences_t draft_fonts,pending_fonts,pending_record,before_fonts,global_fonts;pn_epub_location_t font_origin;pn_epub_reader_t reader;pn_epub_page_t page;pn_layout_t layout;pn_job_token_t token;pn_display_t display;pn_frame_t frame;uint8_t *pixels;
    pn_journal_files_t progress_files,style_files,sbar_files;pn_journal_io_t progress_io,style_io,sbar_io;pn_epub_save_t save;pn_epub_progress_t restored,visible;
    pn_status_bar_prefs_t book_status_bar,applied_status_bar; ///< 本书独立状态栏与已排视口状态栏快照 / Per-book status bar and active-layout snapshot
    char book_path[PN_RECENT_PATH_MAX],state_directory[PN_JOURNAL_PATH_MAX];bool recent_recorded,recent_at_end;size_t recent_section; ///< 最近确认的正常阅读章节与末页态 / Section and end-of-book state of the last confirmed reading page
    pn_recent_observer_fn recent_observer;void *recent_observer_ctx; ///< 借用已保存快照的同步接收者 / Synchronous receiver of a borrowed saved snapshot
    bool recent_pending;uint64_t recent_due; ///< 首屏与换章只置待写标记，空闲或安全出口写近期记录 / First display and section changes only mark pending recents, written at idle or safe exits
    
    pn_epub_progress_t bookmark_origin;bool has_bookmark_origin,footnote_origin,highlight_preview,bookmark_navigation,bookmark_returning;
    char footer_path[PN_ZIP_PATH_MAX]; ///< 当前页所属章节资源，供页脚显示 / Chapter resource of the displayed page, for the footer
    char footer_chapter_path[PN_ZIP_PATH_MAX]; ///< 已解析章节名的资源路径缓存 / Cached chapter path for footer chapter title
    char footer_chapter_title[PN_EPUB_META_MAX]; ///< 已解析的当前章节名 / Cached current chapter label for footer
    pn_style_t style,saved_style,pending_style;
    int chrome_top; ///< 当前已排版视口对应的顶边偏移 / Body top inset matching the active layout
    bool style_preview,draft_render,style_inherited,status_bar_inherited;pn_epub_location_t style_origin;uint8_t salt[16];uint64_t last_now;pn_refresh_policy_t refresh;pn_paper_t paper;
    bool persistent,has_restore,has_visible,lost,force_full,last_confirmed,style_pending,font_unavailable,toc_probed;
    uint64_t resume_end_order,resume_events,bitmap_end_order,bitmap_events,confirmed_end_order,confirmed_events; ///< 恢复及邻页的已排版范围 / Layout extent of restored and prefetched pages
    int confirmed_basis; ///< 已确认显示页的全书进度 / Book progress of the confirmed page
    uint16_t recent_basis; ///< 最后确认的正常阅读页，摘录预览保留原值 / Last confirmed reading page, preserved during excerpt previews
    pn_layout_bank_t book_bank,global_bank; ///< 开书时选定的配置组 / Layout selectors for this open
    pn_chapter_pages_t numbering;
    unsigned chapter_page;
    int chapter_basis; ///< 已按当前目录范围计算的进度 / Progress prepared for the current navigation interval
    uint64_t *chapter_starts; ///< 会话章节累计长度索引 / Session cumulative chapter-length index
    bool suspended; ///< 已保存的热挂起 / Saved warm suspension
    bool unshown_layout; ///< 本应用拥有未确认的首屏候选，不是可见位置 / This app owns an unconfirmed first page, never a visible position
    pn_first_paint_t first_paint; ///< 首屏正文借原帧分步准备 / First body prepared incrementally in the original frame
    pn_reader_overlay_fn font_view;void *font_view_ctx; ///< 仅本次字体事务借用的目标页 / Destination page borrowed only during this font transaction
    pn_reader_overlay_fn sheet_paint;void *sheet_ctx; ///< 仅本次半屏实时微调借用的叠层绘制 / Bottom half-sheet callback borrowed only during live preview
    pn_reader_body_layer_t body_layer; ///< 控制层借用的常驻正文叠层 / Persistent body decoration borrowed from the controller
    pn_page_bitmap_t bitmap; ///< 独立可回收正文帧，扫描期间只修改此帧 / Independent reclaimable body frame, the only pixels modified during overlapping
    pn_epub_image_job_t bitmap_decoder; ///< 仅借用当前预绘节点的画布 / Borrows the canvas only for the current prerender node
    pn_image_rect_t bitmap_image_rect; ///< 活动解码实际写入的区域 / Rectangle written by the active decoder
    unsigned bitmap_missing_images; ///< 本页已画占位图数量 / Number of missing-image placeholders on this private page
    pn_status_t bitmap_image_error; ///< 随页面一起提交的最后一个图片错误 / Last image error to publish with this page
    pn_epub_image_cache_t image_cache; ///< 原封面分项内单张图片区域/独页缓存 / One image-region or standalone-page cache within the original cover class
    pn_semantic_file_t semantic_file;uint64_t semantic_due; ///< 内部可重建缓存与安静截止，不持有额外文件 / Internal rebuildable cache and quiet deadline, with no additional open file
    pn_epub_reader_anchor_t bitmap_anchor; ///< 像素对应的语义页边界 / Semantic page boundaries represented by the pixels
    pn_job_token_t bitmap_token; ///< 像素的会话/排版代次 / Pixel session/layout generation
    int bitmap_last_pixels; ///< 缓存末字字号，保持前台页脚回退语义 / Cached final glyph size, preserving foreground footer fallback semantics
    pn_highlight_t *highlights;size_t highlight_count; ///< 按需缓存的本书有效高亮，无摘录时不占内存 / Lazy-loaded live highlights (NULL when none)
    pn_font_reference_t probed;bool probed_valid;uint64_t probed_ticket; ///< 本会话同一READ租约下刚由探查完整校验的字体引用，应用时免重复整文件SHA / Font reference fully verified by this session's probe under the same READ lease, letting apply skip a second whole-file SHA
} app_t;
static pn_status_t source_guard(void *,const char *);
/// 取消只重试原槽，真实IO/校验失败沿原退避，不重写已完成的另一槽。/ Retry only the cancelled slot; retain I/O/validation backoff without rewriting the other completed slot.
static void resume_retry_slot(app_t *a,int slot){if(slot==0)a->resume_dirty=true;else if(slot==1)a->resume_next_dirty=true;}
static void resume_abort_retry(app_t *a){resume_retry_slot(a,pn_resume_pending_slot(&a->resume));pn_resume_abort(&a->resume);}
/// 前台腾出可选包，当前已验证模型允许下一次安静时重试。/ Free optional staging for foreground work, allowing the verified model to retry when quiet.
static void cache_abort(app_t *a){pn_source_blocks_abort(&a->blocks);if(pn_bootstrap_pending(&a->bootstrap)){pn_bootstrap_abort(&a->bootstrap);a->bootstrap_dirty=true;}resume_abort_retry(a);pn_epub_reader_index_abort(&a->reader);pn_page_index_abort(&a->page_index);bool file=pn_semantic_file_pending(&a->semantic_file);pn_semantic_file_abort(&a->semantic_file);pn_xhtml_cache_abort(&a->epub);if(file)pn_xhtml_cache_retry(&a->epub);}
static pn_font_set_t *font_set(app_t *a){return a->font_use_draft?&a->font_draft:a->font_live.impl?&a->font_live:NULL;}
static pn_font_t *body(app_t *a){return font_set(a)?a->managed_body:&a->body;}
static pn_font_chain_t *chain(app_t *a){return font_set(a)?a->managed_chain:&a->chain;}
static pn_status_t ensure_size(app_t *a,int pixels){
    pn_font_set_t *set=font_set(a);if(set)return pn_font_set_ensure(set,pixels,&a->managed_body,&a->managed_chain);
    if(!a->body.impl){pn_text_source_t source=a->font_source;return pn_font_open(&a->body,a->pool,&source,pixels);}return pn_font_size(&a->body,pixels);
}
/// 字号之外同步排版的合成字重；字重不参与分页。/ Besides size, apply the style's synthetic weight, which never affects pagination.
static pn_status_t ensure_body(app_t *a,int pixels){pn_status_t s=ensure_size(a,pixels);if(s==PN_OK)s=pn_font_weight(body(a),a->style.weight);if(s==PN_OK)s=pn_font_clarity(body(a),a->style.clarity);return s==PN_OK?pn_style_fonts_prepare(&a->special_fonts,&a->style,a->pool,a->media,&a->book_lease,&a->state,&a->state_lease,a->state_directory):s;}
static void suspend_fonts(app_t *a){pn_style_fonts_suspend(&a->special_fonts);pn_font_chain_suspend(&a->chain);pn_font_close(&a->body);pn_font_set_suspend(&a->font_live);pn_font_set_suspend(&a->font_draft);}
static pn_status_t font_write(app_t *,const pn_font_preferences_t *);
static pn_status_t global_write(app_t *,const pn_font_preferences_t *);
static uint64_t next_session=1;
static pn_status_t font_size(app_t *a,int pixels){return ensure_body(a,pixels);}
static pn_status_t toc_open(app_t *a);
/// 启用章节标题样式或排版时提前加载目录，供无 <h1> 标签的段落标题在纯内存核对，不阻塞默认开书。
/// Preload the TOC when chapter heading styling is active so non-<h1> paragraphs match in RAM without affecting default open latency.
static void toc_prepare_for_headings(app_t *a){
    if(!a || a->lost || a->toc.impl || a->toc_probed || !pn_style_has_chapter_body(&a->style))return;
    pn_status_t s=toc_open(a);
    if(s==PN_OK || s==PN_EMPTY || s==PN_CORRUPT || s==PN_UNSUPPORTED)a->toc_probed=true;
}
static bool heading_match(void *ctx,const char *path,const uint32_t *cps,size_t count){
    const app_t *a=ctx;
    return a && a->toc.impl && pn_toc_matches_heading(&a->toc,path,cps,count);
}
static bool styled_quote(const app_t *a,const pn_xhtml_style_t *style){return !style->heading && style->quote && (a->style.quote_flags&PN_STYLE_QUOTE_ENABLED);}
static unsigned text_role(const app_t *a,const pn_xhtml_style_t *style){return style->heading?0:styled_quote(a,style)?1:2;}
static unsigned text_face(const app_t *a,const pn_xhtml_style_t *style){return style->heading?a->style.chapter_face:styled_quote(a,style)?a->style.quote_face:PN_FONT_FACE_BODY;}
static pn_status_t glyph(void *ctx,uint32_t cp,const pn_xhtml_style_t *style,pn_epub_metrics_t *out){
    app_t *a=ctx;
    int pixels=a->style.pixels;
    if(style->heading){
        int scale=pn_style_chapter_scale(&a->style);
        pixels=pn_style_press_pixels(&a->style,(a->style.pixels*scale+50)/100);
        if(pixels>96)pixels=96;
        if(pixels<20)pixels=20;
    }else if(style->sup){
        // 上标按正文 68% 缩字号（下限 18px），行高不因上标被撑大。/ Superscripts scale to 68% of body size (min 18 px) without inflating line height.
        pixels=(a->style.pixels*68+50)/100;
        if(pixels<18)pixels=18;
        if(pixels>a->style.pixels)pixels=a->style.pixels;
    }else if(styled_quote(a,style))pixels=pn_style_quote_pixels(&a->style);
    pn_status_t status=font_size(a,pixels);
    pn_epub_metrics_t m={.pixels=pixels};
    pn_font_choice_t choice;
    if(status==PN_OK)status=pn_style_fonts_choose(&a->special_fonts,text_role(a,style),chain(a),text_face(a,style),cp,&choice);
    if(status==PN_OK){m.advance_64=choice.advance_64;m.ascent=choice.ascent;m.descent=choice.descent;}
    if(status==PN_EMPTY){m.advance_64=pixels*64;status=pn_font_vertical(body(a),&m.ascent,&m.descent);}
    if(a->style.vertical && (pn_vertical_full_cell(cp) || (style->heading && cp>32 && cp<127)))m.advance_64=pixels*64;
    m.line_height=(pixels*a->style.line_percent+99)/100;
    if(status==PN_OK)*out=m;
    return status;
}
/// 可选图片允许占位；介质失效、I/O、取消和无效路径仍上报。/ Optional images may use placeholders; media loss, I/O, cancellation and invalid paths still propagate.
static bool optional_image_error(pn_status_t s){return s==PN_EMPTY || s==PN_LIMIT || s==PN_NO_MEMORY || s==PN_UNSUPPORTED || s==PN_CORRUPT;}
/// 最近一次插图失败原因，页脚附上数字便于定位（4超限/5内存/9格式/10损坏）。/ Latest illustration failure, appended to the footer as a number for diagnosis (4 limit, 5 memory, 9 format, 10 corrupt).
static pn_status_t last_image_error;
static pn_status_t image_size(void *ctx,const char *path,int maxw,int maxh,int *outw,int *outh){
    app_t *a=ctx;
    if(a->style.hide_images){*outw=maxw<256?maxw:256;*outh=maxh<160?maxh:160;return PN_OK;}
    pn_image_info_t info;pn_status_t status=pn_epub_svg_spine(&a->epub,path)?
        pn_epub_svg_page(a->pool,&a->epub,path,a->salt,NULL,(pn_image_rect_t){0},&info):pn_epub_image_probe(a->pool,&a->epub,path,&info);
    if(status!=PN_OK){if(!optional_image_error(status))return status;*outw=maxw<256?maxw:256;*outh=maxh<160?maxh:160;return PN_OK;}
    uint64_t w=a->style.vertical?info.height:info.width,h=a->style.vertical?info.width:info.height;if(w>(unsigned)maxw){h=h*maxw/w;w=maxw;}if(h>(unsigned)maxh){w=w*maxh/h;h=maxh;}
    *outw=w?(int)w:1;*outh=h?(int)h:1;return PN_OK;
}
static pn_layout_t layout(const pn_style_t *s){return (pn_layout_t){.width=pn_flow_inline(s),.height=pn_flow_block(s),.line_height=(s->pixels*s->line_percent+99)/100,.indent=s->pixels*s->indent_em,.paragraph_gap=s->pixels*s->gap_percent/100,.letter_spacing_64=s->pixels*64*s->tracking_percent/100,.chapter_align=s->chapter_align,.chapter_gap=s->chapter_gap,.chapter_style_txt=pn_style_has_chapter_body(s),.chapter_style=s->chapter_style};}
static bool visible_at_end(const app_t *a){
    pn_epub_reader_anchor_t anchor;
    return a && a->has_visible && pn_epub_reader_visible(&a->reader,&anchor)==PN_OK && !anchor.has_next;
}
/* 章节进度：按各章XHTML原长占全书XHTML总长的比例；抵达全书末页（无后续页/章）时计为 10000（100%）。
 * Section progress: share of XHTML bytes before the chapter over total XHTML bytes; reaching the final page of the book (no next page/section) reports 10000 (100%). */
static bool section_progress(app_t *a,const char *path,bool at_end,size_t *index,unsigned *basis){
    if(!path || !*path || !a->info.spine_count || pn_epub_spine_find(&a->epub,path,index)!=PN_OK)return false;
    if(at_end){*basis=10000u;return true;}
    if(!a->chapter_starts)return false;
    uint64_t before=a->chapter_starts[*index],total=a->chapter_starts[a->info.spine_count];
    // 没有可量的章节长度时按章节数均分。/ With no measurable chapter sizes, split evenly by chapter count.
    if(!total){*basis=(unsigned)(*index*10000u/a->info.spine_count);return true;}
    *basis=(unsigned)(reading_fraction(before,total,10000));if(*basis>10000u)*basis=10000u;return true;
}
/* 百分比对应的章节：各章起点按XHTML原长累计，取起点不超过目标的最后一章。/ The section for a percentage: chapter starts accumulate XHTML sizes; pick the last chapter starting at or before the target. */
static bool basis_section(app_t *a,unsigned basis,size_t *index){
    if(!a->info.spine_count)return false;
    if(!a->chapter_starts || pn_zip_validate(&a->zip)!=PN_OK)return false;
    uint64_t total=a->chapter_starts[a->info.spine_count];
    if(!total){*index=(size_t)basis*a->info.spine_count/10001u;return true;}
    uint64_t target=reading_fraction(basis,10000,total),start=0;*index=0;
    for(size_t i=0;i<a->info.spine_count;i++){
        pn_epub_item_t item;
        if(pn_epub_spine(&a->epub,i,&item)!=PN_OK || !pn_epub_content_media(item.media))continue;
        if(start>target)break;
        *index=i;start=a->chapter_starts[i+1];
    }
    return true;
}
static bool displayed_book_progress(app_t *,bool,size_t *,unsigned *);
pn_status_t pn_epub_app_recent_item(const pn_epub_app_t *app,pn_recent_item_t *out){
    const app_t *a=app?app->impl:NULL;if(!a || !out)return PN_INVALID;
    if(!a->has_visible || (a->highlight_preview && a->recent_basis==PN_RECENT_UNKNOWN_PROGRESS))return PN_EMPTY;
    *out=(pn_recent_item_t){.book=a->book,.source_size=a->book_file.size,.format=2,.progress=a->recent_basis};
    strcpy(out->path,a->book_path);return PN_OK;
}
static pn_status_t recent(app_t *a){
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"storage.recent");
    pn_recent_item_t item;pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t status=pn_epub_app_recent_item(&(pn_epub_app_t){a},&item);
    if(status==PN_OK)status=pn_recent_files(&files,&a->state,&a->state_lease,a->state_directory,&io);
    if(status==PN_OK)status=pn_recent_touch_notify(&io,a->pool,&item,a->recent_observer,a->recent_observer_ctx);
    if(status==PN_OK){a->recent_recorded=true;a->recent_pending=false;}
    pn_profile_end(&span,status);return status;
}
static pn_status_t confirmed(void *ctx,const pn_epub_progress_t *p,bool turn,uint64_t now){
    app_t *a=ctx;a->visible=*p;a->has_visible=true;a->last_confirmed=true;a->semantic_due=now>UINT64_MAX-1500?UINT64_MAX:now+1500;
    size_t spine;
    unsigned basis;
    a->confirmed_events=a->page.valid?a->page.chapter_events:a->resume_events;
    a->confirmed_end_order=a->page.valid?(a->page.has_next?a->page.next_order:a->confirmed_events):a->resume_end_order;
    bool at_end=visible_at_end(a);
    a->confirmed_basis=displayed_book_progress(a,at_end,&spine,&basis)?(int)basis:-1;
    // 摘录预览态不覆盖磁盘阅读进度或近期记录，防止查看摘录丢失原阅读位置。
    // Highlight-preview mode never overwrites persisted progress or recents, keeping the true reading position intact.
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_TEST_CONSOLE) && CONFIG_PN_TEST_CONSOLE
    // 诊断串口只在显示回执后记录书籍和章节，用于真机核对跳转。/ Trace book and chapter only after display confirmation on diagnostic hardware.
    printf("EPUB confirmed book=%s chapter=%s element=%llu offset=%llu\n",a->book_path,p->location.path,
        (unsigned long long)p->location.position.element,(unsigned long long)p->location.position.offset);
#endif
    if(a->highlight_preview)return PN_OK;
    a->recent_basis=a->confirmed_basis>=0?(uint16_t)basis:PN_RECENT_UNKNOWN_PROGRESS;
    pn_status_t status=a->persistent?pn_epub_save_confirm(&a->save,p,turn,now):PN_OK;
    // 首屏回执只标记近期记录；换章或抵达末页均刷新近期进度。 / Only mark recents at confirmation; refresh on section changes or reaching the final page.
    if(a->persistent){
        if(!a->recent_recorded || (a->confirmed_basis>=0 && (spine!=a->recent_section || at_end!=a->recent_at_end)))a->recent_pending=true;
        if(a->recent_pending)a->recent_due=now>UINT64_MAX-1500?UINT64_MAX:now+1500;
    }
    if(a->confirmed_basis>=0){a->recent_section=spine;a->recent_at_end=at_end;}
    return status;
}
static pn_status_t scratch(app_t *a){
    cache_abort(a);
    return pn_epub_page_reserve(&a->page,a->pool,64,0);
}
static pn_status_t compact(app_t *a){
    if(a->page.count<a->page.capacity){pn_epub_page_node_t *nodes=a->page.count?pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,a->page.count*sizeof *nodes):NULL;if(a->page.count && !nodes)return PN_NO_MEMORY;
        if(a->page.count)memcpy(nodes,a->page.nodes,a->page.count*sizeof *nodes);
        pn_free(a->page.nodes);a->page.nodes=nodes;a->page.capacity=a->page.count;}
    if(a->page.image_count<a->page.image_capacity){pn_epub_page_image_t *images=a->page.image_count?pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,a->page.image_count*sizeof *images):NULL;if(a->page.image_count && !images)return PN_NO_MEMORY;
        if(a->page.image_count)memcpy(images,a->page.images,a->page.image_count*sizeof *images);
        pn_free(a->page.images);a->page.images=images;a->page.image_capacity=a->page.image_count;}
    if(a->page.link_count<a->page.link_capacity){pn_epub_page_link_t *links=a->page.link_count?pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,a->page.link_count*sizeof *links):NULL;if(a->page.link_count && !links)return PN_NO_MEMORY;
        if(a->page.link_count)memcpy(links,a->page.links,a->page.link_count*sizeof *links);
        pn_free(a->page.links);a->page.links=links;a->page.link_capacity=a->page.link_count;}
    return PN_OK;
}
static bool footnote_ci_sub(const char *hay,const char *needle){
    if(!hay || !needle || !*needle)return false;
    size_t nlen=strlen(needle);
    for(const char *p=hay;*p;p++){
        size_t i=0;
        while(i<nlen && p[i]){char a=p[i],b=needle[i];if(a>='A' && a<='Z')a=(char)(a+32);if(b>='A' && b<='Z')b=(char)(b+32);if(a!=b)break;i++;}
        if(i==nlen)return true;
    }
    return false;
}
static bool footnote_is_space(uint32_t cp){return !cp || cp==' ' || cp=='\t' || cp=='\n' || cp==0x3000;}
static bool footnote_link_span(const pn_epub_page_t *page,const pn_epub_page_link_t *lk,size_t *out_s,size_t *out_e){
    if(!page || !lk || lk->start_node>=lk->end_node || lk->end_node>page->count)return false;
    size_t s=lk->start_node,e=lk->end_node;
    while(s<e && page->nodes[s].image_index==UINT_MAX && footnote_is_space(page->nodes[s].codepoint))s++;
    while(e>s && page->nodes[e-1].image_index==UINT_MAX && footnote_is_space(page->nodes[e-1].codepoint))e--;
    if(s>=e)return false;
    *out_s=s;*out_e=e;return true;
}
/// 判断页内链接是否为注释/脚注标记，避免普通HTML目录整行链接劫持单点翻页。
/// Decide whether an in-page link is a footnote/annotation marker so long HTML-TOC links never hijack single-tap turns.
static bool footnote_link_qualifies(const pn_epub_page_t *page,const pn_epub_page_link_t *lk,size_t *out_s,size_t *out_e){
    size_t s=0,e=0;
    if(!footnote_link_span(page,lk,&s,&e))return false;
    size_t n=e-s;
    if(lk->is_note){if(out_s)*out_s=s;if(out_e)*out_e=e;return true;}
    if(!lk->fragment[0])return false;
    bool has_sup=false,has_small_img=false,has_circled=false,only_marker=true;
    for(size_t i=s;i<e;i++){
        const pn_epub_page_node_t *nd=&page->nodes[i];
        if(nd->style.sup)has_sup=true;
        if(nd->image_index!=UINT_MAX){
            if(nd->image_index<page->image_count && page->images[nd->image_index].width<=72 && page->images[nd->image_index].height<=72)has_small_img=true;
            only_marker=false;continue;
        }
        uint32_t cp=nd->codepoint;
        if((cp>=0x2460u && cp<=0x2473u) || (cp>=0x3251u && cp<=0x325fu) || (cp>=0x32b1u && cp<=0x32bfu) || (cp>=0x2474u && cp<=0x249bu) || (cp>=0x2776u && cp<=0x2793u))has_circled=true;
        bool mc=(cp>='0' && cp<='9') || cp=='[' || cp==']' || cp=='(' || cp==')' || cp=='*' || cp==0x2020u || cp==0x2021u || cp==0xff08u || cp==0xff09u || cp==0x3010u || cp==0x3011u || cp==0x3014u || cp==0x3015u || cp==0x6ce8u /*注*/ || cp==0x8a3bu /*註*/ || cp=='#' || cp=='.' || cp=='-' || cp==' ' || has_circled;
        if(!mc)only_marker=false;
    }
    if(has_sup || (n==1 && has_small_img) || (n<=12 && (has_circled || only_marker))){
        if(out_s)*out_s=s;
        if(out_e)*out_e=e;
        return true;
    }
    if(n<=16 && (footnote_ci_sub(lk->fragment,"note") || footnote_ci_sub(lk->fragment,"fn") || footnote_ci_sub(lk->fragment,"ftn") || footnote_ci_sub(lk->fragment,"end") || footnote_ci_sub(lk->fragment,"zhu") || footnote_ci_sub(lk->fragment,"zs") || footnote_ci_sub(lk->fragment,"zy") || footnote_ci_sub(lk->fragment,"comment") || footnote_ci_sub(lk->fragment,"duokan") || footnote_ci_sub(lk->path,"note") || footnote_ci_sub(lk->path,"footnote") || footnote_ci_sub(lk->path,"endnote"))){
        if(out_s)*out_s=s;
        if(out_e)*out_e=e;
        return true;
    }
    return false;
}
static void paint_footnote_cues(pn_frame_t *viewport,bool vertical,const pn_epub_page_t *page,size_t begin,size_t end){
    if(!page || !page->link_count)return;
    // 为非上标、非纯图标的文字注释链接绘制轻柔点状下划线，提示可点击弹窗；上标本身已缩号抬升，保持清爽。
    // Draw a subtle dotted underline under non-superscript text footnote links; superscripts are already visually distinct.
    for(size_t i=0;i<page->link_count;i++){
        if(page->links[i].end_node<=begin || page->links[i].start_node>=end)continue;
        size_t s=0,e=0;
        if(!footnote_link_qualifies(page,&page->links[i],&s,&e))continue;
        bool all_sup=true,has_text=false;
        for(size_t k=s;k<e;k++){
            if(page->nodes[k].image_index==UINT_MAX){has_text=true;if(!page->nodes[k].style.sup)all_sup=false;}
        }
        if(!has_text || all_sup)continue;
        size_t run_s=s<begin?begin:s;
        if(e>end)e=end;
        while(run_s<e){
            int bl=page->nodes[run_s].baseline,x0=page->nodes[run_s].x_64/64,x1=x0,desc=page->nodes[run_s].metrics.descent;
            size_t k=run_s;
            while(k<e && page->nodes[k].baseline==bl){
                if(page->nodes[k].image_index==UINT_MAX){
                    int rx0=page->nodes[k].x_64/64,rx1=(page->nodes[k].x_64+page->nodes[k].metrics.advance_64+63)/64;
                    if(rx0<x0)x0=rx0;
                    if(rx1>x1)x1=rx1;
                    if(page->nodes[k].metrics.descent>desc)desc=page->nodes[k].metrics.descent;
                }
                k++;
            }
            int uy=bl+desc+2;
            if(uy>=0 && uy<(vertical?viewport->width:viewport->height) && x1>x0){
                for(int x=x0;x<x1;x+=4)pn_flow_rect(viewport,vertical,x,uy,(x+2<=x1)?2:(x1-x),1,7);
            }
            run_s=k;
        }
    }
}
static int epub_pos_cmp(uint32_t e0,uint32_t r0,uint32_t o0,uint32_t e1,uint32_t r1,uint32_t o1){
    if(e0!=e1)return e0<e1?-1:1;
    if(r0!=r1)return r0<r1?-1:1;
    return o0<o1?-1:(o0>o1?1:0);
}
static bool epub_node_highlighted(const app_t *a,const char *path,const pn_epub_page_node_t *nd){
    if(!a->highlight_count || !path || !*path || !nd || nd->image_index!=UINT_MAX)return false;
    uint32_t ne=nd->position.element,nr=nd->position.run,no=nd->position.offset;
    for(size_t i=0;i<a->highlight_count;i++){
        const pn_highlight_t *h=&a->highlights[i];
        if(!h->is_epub || strcmp(h->path,path)!=0)continue;
        uint32_t se=pn_highlight_epub_element(h->start),so=pn_highlight_epub_offset(h->start);
        uint32_t ee=pn_highlight_epub_element(h->end),eo=pn_highlight_epub_offset(h->end);
        if(epub_pos_cmp(ne,nr,no,se,h->start_run,so)>=0 && epub_pos_cmp(ne,nr,no,ee,h->end_run,eo)<=0)return true;
    }
    return false;
}
static void epub_highlights_reload(app_t *a){
    pn_free(a->highlights);a->highlights=NULL;a->highlight_count=0;
    if(!a->persistent || !a->state_directory[0])return;
    pn_highlights_t hl;
    if(pn_highlights_init(&hl,&a->state,&a->state_lease,a->state_directory,&a->book)!=PN_OK)return;
    pn_highlight_t *buf=pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,PN_HIGHLIGHTS_MAX*sizeof *buf);
    if(!buf)return;
    size_t count=0;
    if(pn_highlights_load_all(&hl,buf,PN_HIGHLIGHTS_MAX,&count)==PN_OK && count>0){
        a->highlights=buf;a->highlight_count=count;
    }else pn_free(buf);
}
static void paint_highlights_epub(const app_t *a,pn_frame_t *viewport,const pn_epub_page_t *page,size_t begin,size_t end,pn_reader_excerpt_mask_t *mask){
    if(!a->highlight_count || !page || !page->count)return;
    const char *path=a->footer_path[0]?a->footer_path:a->visible.location.path;
    if(!path || !*path)return;
    // 合并同行连续高亮节点再统一上色，消除重叠接缝并兼容背景图压暗。
    // Merge contiguous highlighted nodes per line before painting to prevent overlap seams and support background tinting.
    bool in_span=false;int sp_bl=0,sp_px=0,sp_x0=0,sp_x1=0;
    for(size_t i=begin;i<end;i++){
        const pn_epub_page_node_t *nd=&page->nodes[i];
        if(nd->image_index!=UINT_MAX || !nd->codepoint || nd->codepoint==10 || nd->codepoint==9){
            if(in_span){pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);in_span=false;}
            continue;
        }
        bool is_sp=(nd->codepoint==' ' || nd->codepoint==0x3000);
        bool hl=!is_sp && epub_node_highlighted(a,path,nd);
        if(hl){
            int px=nd->metrics.pixels>0?nd->metrics.pixels:a->style.pixels;
            int hx0=nd->x_64/64,hw=(nd->metrics.advance_64+63)/64+2;if(hw<px/2)hw=px/2;
            int hx1=hx0+hw;
            if(in_span && nd->baseline==sp_bl && hx0<=sp_x1+px){
                if(hx0<sp_x0)sp_x0=hx0;
                if(hx1>sp_x1)sp_x1=hx1;
                if(px>sp_px)sp_px=px;
            }else{
                if(in_span)pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);
                in_span=true;sp_bl=nd->baseline;sp_px=px;sp_x0=hx0;sp_x1=hx1;
            }
        }else if(in_span && (!is_sp || nd->baseline!=sp_bl)){
            pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);
            in_span=false;
        }
    }
    if(in_span)pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);
}
static void paint_guides(app_t *a,pn_frame_t *frame,const pn_epub_page_t *page){
    pn_frame_t viewport=pn_flow_view(frame,&a->style);

    if(!a->style.reading_line){
        paint_highlights_epub(a,&viewport,page,0,page->count,NULL);
        paint_footnote_cues(&viewport,a->style.vertical,page,0,page->count);
        return;
    }
    if(!a->highlight_count)paint_footnote_cues(&viewport,a->style.vertical,page,0,page->count);
    // 合并同一基线的混合字号；有插图或已启用章节标题样式的标题行不画阅读线，支持粗细与随字体字宽/字底自适应。
    // Combine mixed sizes on each baseline; skip illustrated rows and styled chapter headings, supporting thickness and font-following span/baseline placement.
    size_t begin=0;
    int thickness=pn_style_guide_thickness(&a->style);
    bool follow=a->style.reading_line_follow!=0;
    int baseline=INT_MIN,descent=0,gap=INT_MAX,min_x=INT_MAX,max_x=0,row_px=a->style.pixels;
    bool text=false,illustrated=false,heading=false;
    for(size_t i=0;i<=page->count;i++){
        const pn_epub_page_node_t *n=i<page->count?&page->nodes[i]:NULL;
        if(!n || n->baseline!=baseline){
            pn_reader_excerpt_mask_t excluded={0};
            pn_reader_excerpt_mask_t *mask=a->highlight_count?&excluded:NULL;
            if(a->highlight_count && begin<i){
                paint_highlights_epub(a,&viewport,page,begin,i,mask);
                paint_footnote_cues(&viewport,a->style.vertical,page,begin,i);
            }
            begin=i;
            if(text && !illustrated && !(heading && a->style.chapter_style)){
                int gx0=follow?min_x:0,gx1=follow?max_x:pn_flow_inline(&a->style);
                int below=follow?(descent+(row_px>=36?row_px/12:3)):(descent+(gap==INT_MAX?0:gap/2));
                pn_reader_flow_guide(&viewport,a->style.vertical,a->style.reading_line,a->style.reading_line_shade,gx0,gx1,baseline+below+a->style.reading_line_offset,thickness,a->style.reading_line_dash,a->style.reading_line_gap,row_px,follow,mask);
            }
            baseline=n?n->baseline:INT_MIN;descent=0;gap=INT_MAX;min_x=INT_MAX;max_x=0;row_px=a->style.pixels;text=illustrated=heading=false;
        }
        if(!n)break;
        if(n->style.heading)heading=true;
        if(n->image_index!=UINT_MAX){illustrated=true;continue;}
        if(n->codepoint==9 || n->codepoint==10 || n->codepoint==' ' || n->codepoint==0x3000 || n->metrics.advance_64<=0)continue;
        text=true;
        if(n->metrics.descent>descent)descent=n->metrics.descent;
        if(n->metrics.pixels>row_px)row_px=n->metrics.pixels;
        int x0=n->x_64/64,x1=(n->x_64+n->metrics.advance_64+63)/64;
        if(x0<min_x)min_x=x0;
        if(x1>max_x)max_x=x1;
        int spacing=(n->metrics.line_height?n->metrics.line_height:a->layout.line_height)-n->metrics.ascent-n->metrics.descent;if(spacing<0)spacing=0;if(spacing<gap)gap=spacing;
    }
}
static int node_draw_baseline(const app_t *a,const pn_epub_page_node_t *n){
    if(!n->style.sup || n->style.heading)return n->baseline;
    int lift=(a->style.pixels*34+50)/100;
    int b=n->baseline-lift;
    return b<n->metrics.ascent?n->metrics.ascent:b;
}
static pn_status_t ui_font_ready(app_t *a){
    if(a->ui.impl)return PN_OK;
    pn_text_source_t built=pn_font_builtin_source();
    return pn_font_open(&a->ui,a->pool,&built,24);
}
static pn_status_t paint_text_node(app_t *a,pn_frame_t *viewport,const pn_epub_page_t *page,size_t index,unsigned *missing,bool prepared){
    const pn_epub_page_node_t *n=&page->nodes[index];
    if(a->style.chapter_style && n->style.heading && (!index || !page->nodes[index-1].style.heading || page->nodes[index-1].image_index!=UINT_MAX || page->nodes[index-1].baseline!=n->baseline)){
        int height=n->metrics.line_height,ink_height=n->metrics.ascent+n->metrics.descent;
        if(n->heading_start && a->style.chapter_style>PN_CHAPTER_RAIL){
            pn_status_t ready=ui_font_ready(a);if(ready!=PN_OK)return ready;
        }
        pn_chapter_span_t title={.wide=n->wide_heading,.first_baseline=n->metrics.ascent,.first_pixels=n->metrics.pixels};
        char label[PN_CHAPTER_LABEL_BYTES];
        if(n->heading_start && pn_chapter_uses_source_label(a->style.chapter_style) && pn_chapter_hidden(page->nodes[index].chapter_mark)){
            uint32_t prefix[PN_CHAPTER_PREFIX_LIMIT];size_t count=0;
            for(size_t j=index;j<page->count && count<PN_CHAPTER_PREFIX_LIMIT;j++){
                if(j!=index && page->nodes[j].chapter_mark!=PN_CHAPTER_PREFIX)break;
                prefix[count++]=page->nodes[j].codepoint;
            }
            pn_chapter_label(prefix,count,label);title.label=label;
        }
        if(height<ink_height)height=ink_height;
        if(n->heading_start && pn_press_geometry(a->style.chapter_style)){
            int last=n->baseline;
            for(size_t j=index;j<page->count && page->nodes[j].style.heading;j++){
                const pn_epub_page_node_t *item=&page->nodes[j];
                if(j!=index && item->heading_start)break;
                last=item->baseline;
                if(item->codepoint>32 && item->codepoint!=0x3000 && !pn_chapter_hidden(item->chapter_mark))
                    pn_chapter_span_add(&title,item->x_64,item->metrics.advance_64);
            }
            height+=n->press_bottom+last-n->baseline;
        }
        pn_status_t art=pn_chapter_flow_draw(a->pool,&a->ui,viewport,a->style.vertical,a->style.chapter_style,n->baseline-n->metrics.ascent,pn_flow_inline(&a->style),
            height,title,n->heading_start || (a->style.chapter_style==PN_CHAPTER_RAIL && !index),n->chapter_mark);
        if(art!=PN_OK)return art;
    }
    if(n->codepoint==9 || pn_chapter_hidden(n->chapter_mark))return PN_OK;
    pn_status_t status=font_size(a,n->metrics.pixels);
    bool quote=styled_quote(a,&n->style);
    bool italic=n->style.heading?a->style.chapter_italic:quote && (a->style.quote_flags&PN_STYLE_QUOTE_ITALIC);
    bool boost=status==PN_OK && (n->style.heading?a->style.chapter_bold:quote && (a->style.quote_flags&PN_STYLE_QUOTE_BOLD));
    if(boost){
        int w=pn_style_bold_weight(a->style.weight);
        status=pn_font_weight(body(a),w);
    }
    int bl=node_draw_baseline(a,n);
    uint8_t ink=0;int reverse=0;
    if(n->style.heading)reverse=pn_chapter_reverse_width(a->style.chapter_style,pn_flow_inline(&a->style));
    if(reverse==pn_flow_inline(&a->style)){ink=15;reverse=0;}
    if(status==PN_OK)status=a->style.vertical?pn_vertical_glyph(a->pool,&a->special_fonts,text_role(a,&n->style),chain(a),text_face(a,&n->style),viewport,n->codepoint,
        index?page->nodes[index-1].codepoint:0,index+1<page->count?page->nodes[index+1].codepoint:0,n->x_64/64,bl,(n->metrics.advance_64+63)/64,n->metrics.pixels,italic,prepared,ink,reverse):pn_style_fonts_draw(&a->special_fonts,text_role(a,&n->style),chain(a),text_face(a,&n->style),viewport,n->codepoint,n->x_64,bl,italic,prepared,ink,reverse);
    if(boost){pn_status_t restored=pn_font_weight(body(a),a->style.weight);if(status==PN_OK)status=restored;}
    if(status==PN_EMPTY){pn_flow_missing_box(viewport,a->style.vertical,n->x_64/64,bl,n->metrics.pixels,ink);(*missing)++;return PN_OK;}
    return status;
}
/// 前台和空闲预绘共用原图片采样；空闲不回收前台缓存，取消始终有效。/ Foreground and idle prerender share original image sampling; idle never reclaims foreground caches and cancellation stays active.
static void discard_bitmap_image(void *ctx){pn_epub_image_job_close(ctx);}
static pn_status_t continue_bitmap_image(app_t *a){
    // 输入在解码小步之间生效，原书验证仍由资源流执行。 / Yield to input between decoder slices; the resource stream still validates its source.
    pn_cancel_scope_t scope;pn_cancel_enter(&scope,NULL,NULL);
    pn_status_t s=pn_epub_image_job_step(&a->bitmap_decoder);
    pn_cancel_leave(&scope);
    if(s!=PN_BUSY)a->bitmap.pending=NULL;
    return s;
}
static void missing_image(pn_frame_t *viewport,pn_image_rect_t rect){
    int x=rect.x,y=rect.y,w=rect.width,h=rect.height;
    pn_frame_rect(viewport,x,y,w,h,15);pn_frame_rect(viewport,x,y,w,1,8);pn_frame_rect(viewport,x,y+h-1,w,1,8);
    pn_frame_rect(viewport,x,y,1,h,8);pn_frame_rect(viewport,x+w-1,y,1,h,8);
}
static pn_status_t paint_image_node(app_t *a,const pn_epub_page_t *page,const pn_epub_page_node_t *n,pn_frame_t *viewport,bool reclaim,pn_image_rect_t *rect){
    if(!reclaim && a->bitmap.pending){*rect=a->bitmap_image_rect;return continue_bitmap_image(a);}
    const pn_epub_page_image_t *image=&page->images[n->image_index];pn_image_info_t info;
    int x=n->x_64/64,y=n->baseline-image->height,w=image->width,h=image->height;
    if(a->style.vertical){int inline_pos=x;x=viewport->width-y-h;y=inline_pos;int t=h;h=w;w=t;}
    *rect=(pn_image_rect_t){x,y,w,h};
    if(a->style.hide_images){pn_frame_rect(viewport,x,y,w,1,8);pn_frame_rect(viewport,x,y+h-1,w,1,8);pn_frame_rect(viewport,x,y,1,h,8);pn_frame_rect(viewport,x+w-1,y,1,h,8);return PN_OK;}
    pn_status_t status=PN_OK;
            if(page->count==1 && page->image_count==1 && !strcmp(image->path,a->info.cover_path)){
                // 独页封面按原图比例居中适配正文区，不沿用段首缩进或源CSS的小尺寸；正文插图仍沿原排版。
                // Fit a standalone declared cover centrally in the body using its native aspect ratio, ignoring paragraph indent/small CSS sizes; inline illustrations retain layout geometry.
                status=pn_epub_svg_spine(&a->epub,image->path)?pn_epub_svg_page(a->pool,&a->epub,image->path,a->salt,NULL,(pn_image_rect_t){0},&info):pn_epub_image_probe(a->pool,&a->epub,image->path,&info);
                if(status==PN_OK){uint64_t width=(unsigned)viewport->width,height=(uint64_t)info.height*width/info.width;
                    if(height>(unsigned)viewport->height){height=(unsigned)viewport->height;width=(uint64_t)info.width*height/info.height;}
                    w=width?(int)width:1;h=height?(int)height:1;x=(viewport->width-w)/2;y=(viewport->height-h)/2;}
            }
    if(a->style.vertical){int inline_pos=x;x=viewport->width-y-h;y=inline_pos;int t=h;h=w;w=t;}
    *rect=(pn_image_rect_t){x,y,w,h};bool mixed=page->count!=1 || page->image_count!=1;pn_book_id_t underlay;bool cacheable=false;
    if(status==PN_OK && mixed){pn_profile_span_t keyed;pn_profile_begin(&keyed,a->pool,"epub.raster.underlay");pn_status_t key=pn_epub_image_cache_underlay(viewport,*rect,&underlay);pn_profile_end(&keyed,key);if(key!=PN_OK && key!=PN_EMPTY)return key;cacheable=key==PN_OK;}
    if(status==PN_OK && cacheable){
        pn_profile_span_t cached;pn_profile_begin(&cached,a->pool,"epub.raster.image-cache");
        status=pn_epub_image_cache_restore_region_guarded(&a->image_cache,&a->book_file,image->path,&a->style,viewport,*rect,&underlay,pn_source_blocks_partial(&a->blocks)?source_guard:NULL,a);
        pn_profile_end(&cached,status);if(status==PN_OK)return status;if(status!=PN_EMPTY && status!=PN_NO_MEMORY)return status;
        status=PN_OK;
    }
    if(status==PN_OK){
        bool svg=pn_epub_svg_spine(&a->epub,image->path);
        if(!reclaim && a->pool->speculative && !svg){
            status=pn_epub_image_job_begin(&a->bitmap_decoder,a->pool,&a->epub,image->path,viewport,*rect);
            if(status!=PN_OK)return status;
            a->bitmap.discard_pending=discard_bitmap_image;
            a->bitmap_image_rect=*rect;
            a->bitmap.pending=&a->bitmap_decoder;
            return PN_BUSY;
        }
        pn_profile_span_t decoded;pn_profile_begin(&decoded,a->pool,"epub.raster.image");
        status=svg?pn_epub_svg_page(a->pool,&a->epub,image->path,a->salt,viewport,*rect,&info):pn_epub_image_draw(a->pool,&a->epub,image->path,viewport,*rect,&info);
        pn_profile_end(&decoded,status);
    }
    if(status==PN_OK && cacheable && reclaim)pn_epub_image_cache_store_region(&a->image_cache,&a->book_file,image->path,&a->style,viewport,*rect,&underlay);
    return status;
}
static pn_status_t paint_body(app_t *a,pn_frame_t *frame,unsigned *missing,unsigned *missing_images){
    // 图片前压缩一次；普通文本页保留有界容量，失败时仍使用原缓冲。/ Compact once before images; text pages reuse bounded capacity and failures retain the original buffers.
    if(a->page.image_count)(void)compact(a);
    size_t retry_image=SIZE_MAX;
repaint:;
    pn_status_t paper=pn_paper_draw_style(&a->paper,&a->style,frame);if(paper!=PN_OK)return paper;paint_guides(a,frame,&a->page);
    pn_frame_t viewport=pn_flow_view(frame,&a->style);
    bool standalone=!a->style.vertical && !a->style.hide_images && a->page.count==1 && a->page.image_count==1;
    if(standalone){pn_profile_span_t image_timing;pn_profile_begin(&image_timing,a->pool,"epub.raster.image-cache");pn_status_t cached=pn_epub_image_cache_restore_guarded(&a->image_cache,&a->book_file,a->page.images[0].path,&a->style,&viewport,pn_source_blocks_partial(&a->blocks)?source_guard:NULL,a);pn_profile_end(&image_timing,cached);
        if(cached==PN_OK)return PN_OK;
        if(cached!=PN_EMPTY)return cached;}
    for(size_t i=0;i<a->page.count;i++){pn_epub_page_node_t *n=&a->page.nodes[i];pn_status_t status;
        if(n->image_index!=UINT_MAX){pn_epub_page_image_t *image=&a->page.images[n->image_index];
            int x=n->x_64/64,y=n->baseline-image->height,w=image->width,h=image->height;
            if(a->style.hide_images && !a->style.vertical){pn_frame_rect(&viewport,x,y,w,1,8);pn_frame_rect(&viewport,x,y+h-1,w,1,8);pn_frame_rect(&viewport,x,y,1,h,8);pn_frame_rect(&viewport,x+w-1,y,1,h,8);continue;}
            // 实际OOM才关闭字体；从纸面重画后完整重试，透明图不在失败的半成品上重复合成。
            // Close fonts only after an actual OOM; repaint from paper before a full retry so transparent images never blend over failed partial pixels.
            if(i==retry_image){pn_epub_reader_trim(&a->reader);suspend_fonts(a);pn_font_close(&a->ui);(void)pn_cache_reclaim(a->pool,SIZE_MAX);}
            pn_image_rect_t rect;pn_profile_span_t retry;if(i==retry_image)pn_profile_begin(&retry,a->pool,"epub.raster.image-retry");
            status=paint_image_node(a,&a->page,n,&viewport,true,&rect);if(i==retry_image)pn_profile_end(&retry,status);
            if(status==PN_NO_MEMORY && retry_image==SIZE_MAX){retry_image=i;*missing=0;*missing_images=0;goto repaint;}
            if(status!=PN_OK){if(!optional_image_error(status))return status;last_image_error=status;
                missing_image(&viewport,rect);(*missing_images)++;}
            continue;}
        status=paint_text_node(a,&viewport,&a->page,i,missing,false);if(status!=PN_OK)return status;
    }
    if(standalone && !*missing_images)pn_epub_image_cache_store(&a->image_cache,&a->book_file,a->page.images[0].path,&a->style,&viewport);
    return PN_OK;
}
static pn_status_t current_toc_range(app_t *a,size_t *index,uint64_t *begin,uint64_t *end){
    if(!a->page.valid || !a->footer_path[0])return PN_EMPTY;
    pn_status_t s=toc_open(a);
    return s==PN_OK?pn_toc_at(&a->toc,a->footer_path,a->salt,a->page.begin_order,a->page.chapter_events,index,begin,end):s;
}
pn_status_t pn_epub_app_toc_current(pn_epub_app_t *app,size_t *index){
    if(!app || !app->impl || !index)return PN_INVALID;
    app_t *a=app->impl;uint64_t begin,end;
    if(a->page.valid)return current_toc_range(a,index,&begin,&end);
    if(!a->has_visible)return PN_EMPTY;
    uint64_t order=0;pn_epub_location_t *loc=&a->visible.location;
    pn_status_t s=toc_open(a);
    if(s==PN_OK && !loc->chapter_start)s=pn_xhtml_order(a->pool,&a->epub,loc->path,&loc->position,a->salt,&order);
    return s==PN_OK?pn_toc_at(&a->toc,loc->path,a->salt,order,UINT64_MAX,index,&begin,&end):s;
}
static int epub_section_basis(app_t *a,bool forward){
    pn_status_bar_prefs_t bar=pn_status_bar_active();
    a->chapter_page=0;a->numbering.pending=false;a->numbering.refresh=false;
    bool pages=chapter_slot(bar,PN_SBAR_SLOT_CHAPTER_PAGES);
    if(a->draft_render || !a->page.valid || a->style.hide_bars || !bar.enabled ||
       (bar.progress_bar!=PN_SBAR_PROG_CHAPTER && !chapter_slot(bar,PN_SBAR_SLOT_CHAPTER_PERCENT) && !pages))return -1;
    size_t index=0;uint64_t begin=0,end=a->page.chapter_events;
    pn_status_t toc=current_toc_range(a,&index,&begin,&end);
    size_t spine;
    if(pages && end>begin && pn_epub_spine_find(&a->epub,a->footer_path,&spine)==PN_OK){
        pn_chapter_pages_t *c=&a->numbering;
        chapter_pages_observe(c,a->token.generation,(uint32_t)spine,begin,end,a->page.begin_order,
                              a->page.has_next?a->page.next_order:end,forward);
        c->at_visible=a->page.begin;c->after_visible=a->page.next;
        uint64_t cursor=chapter_cursor(c);
        if(!c->first_resolved){
            c->first_position=(pn_xhtml_position_t){0};
            if(c->first!=begin)c->first_position=a->page.begin;
            else if(toc==PN_OK && begin){
                pn_toc_entry_t entry;
                if(pn_toc_get(&a->toc,index,&entry)!=PN_OK || !*entry.fragment ||
                   pn_xhtml_anchor(a->pool,&a->epub,entry.path,entry.fragment,a->salt,&c->first_position)!=PN_OK)return -1;
            }
            c->first_resolved=true;
            c->next=c->first_position;
        }
        if(cursor==c->visible)(void)chapter_append_visible(c,a->pool);
        a->chapter_page=chapter_page_at(c,c->visible);
    }
    if(!a->page.has_next || (end && a->page.next_order>=end))return 10000;
    return end>begin && a->page.next_order>=begin?(int)reading_fraction(a->page.next_order-begin,end-begin,10000):-1;
}
static const char *epub_chapter_label(app_t *a,size_t spine_index){
    size_t index;uint64_t begin,end;
    if(current_toc_range(a,&index,&begin,&end)==PN_OK){
        pn_toc_entry_t entry;
        if(pn_toc_get(&a->toc,index,&entry)==PN_OK){
            snprintf(a->footer_chapter_title,sizeof a->footer_chapter_title,"%s",entry.label);
            snprintf(a->footer_chapter_path,sizeof a->footer_chapter_path,"%s",a->footer_path);
            return a->footer_chapter_title;
        }
    }
    if(!a->footer_path[0])return NULL;
    if(strcmp(a->footer_chapter_path,a->footer_path)!=0){
        snprintf(a->footer_chapter_path,sizeof a->footer_chapter_path,"%s",a->footer_path);
        a->footer_chapter_title[0]=0;
        if(toc_open(a)==PN_OK){
            size_t n=0;
            if(pn_toc_count(&a->toc,&n)==PN_OK){
                pn_toc_entry_t entry,best={0};bool has_exact=false,has_near=false;
                for(size_t i=0;i<n;i++){
                    if(pn_toc_get(&a->toc,i,&entry)!=PN_OK || !entry.target || !entry.label[0])continue;
                    if(!strcmp(entry.path,a->footer_path)){best=entry;has_exact=true;break;}
                    if(entry.spine_index<=spine_index){best=entry;has_near=true;}
                }
                if(has_exact || has_near)snprintf(a->footer_chapter_title,sizeof a->footer_chapter_title,"%s",best.label);
            }
        }
    }
    return a->footer_chapter_title[0]?a->footer_chapter_title:NULL;
}
static bool displayed_book_progress(app_t *a,bool at_end,size_t *index,unsigned *basis){
    if(!section_progress(a,a->footer_path,at_end,index,basis))return false;
    uint64_t events=a->page.valid?a->page.chapter_events:a->resume_events;
    uint64_t order=a->page.valid?(a->page.has_next?a->page.next_order:events):a->resume_end_order;
    if(!at_end && a->chapter_starts && events && order<=events){
        uint64_t total=a->chapter_starts[a->info.spine_count],before=a->chapter_starts[*index];
        uint64_t size=a->chapter_starts[*index+1]-before;
        if(total)*basis=(unsigned)reading_fraction(before+reading_fraction(order,events,size),total,10000);
    }
    if(!at_end && *basis==10000u)*basis=9999u;
    return true;
}
static pn_status_t paint_footer(app_t *a,pn_frame_t *frame,bool at_end,unsigned missing,unsigned missing_images,bool confirmed_page,bool restore_sidebar){
    bool show_return=(a->has_bookmark_origin || a->bookmark_navigation) && !a->bookmark_returning;
    if(a->style.hide_bars){
        if(show_return && !a->draft_render){
            pn_status_t ready=ui_font_ready(a);if(ready!=PN_OK)return ready;
            size_t index=0;unsigned basis=0;bool known=a->footer_path[0] && displayed_book_progress(a,at_end,&index,&basis);
            pn_reader_bar_info_t info={.book_basis=known?(int)basis:-1,.show_return=true};
            pn_status_t status=pn_reader_return_bar_render(&a->ui,body(a),frame,&info,a->style.background);
            if(status!=PN_OK)return status;
        }
        a->status=pn_w_status_snapshot();return PN_OK;
    }
    pn_status_t ready=ui_font_ready(a);if(ready!=PN_OK)return ready;

    size_t index=0;unsigned basis=0;bool known=a->footer_path[0] && displayed_book_progress(a,at_end,&index,&basis);
    if(confirmed_page && known && a->confirmed_basis>=0)basis=(unsigned)a->confirmed_basis;
    if(a->style.vertical || pn_status_bar_active().enabled){
        char sec[32]="";if(known)snprintf(sec,sizeof sec,"%zu/%zu",index+1,a->info.spine_count);
        const char *chap=known && a->footer_chapter_title[0]?a->footer_chapter_title:NULL;
        pn_reader_bar_info_t info={
            .chapter=chap,.book=a->info.title[0]?a->info.title:PN_BRAND_NAME,.section=sec,
            .book_basis=known && !a->draft_render?(int)basis:-1,
            .chapter_basis=a->chapter_basis,.chapter_page=a->chapter_page,.chapter_pages=a->numbering.count,
            .show_return=show_return,
            .draft_hint=a->draft_render?(a->font_render?"字体预览，设置尚未保存":"排版预览，设置尚未保存"):NULL
        };
        if(a->style.vertical){
            pn_w_status_snapshot_t live=pn_w_status_snapshot();
            pn_status_t rv=pn_reading_rails_draw(a->pool,&a->ui,body(a),frame,&a->style,pn_status_bar_active(),&info,&live,&a->paper,restore_sidebar);
            if(rv==PN_OK && (info.show_return || info.draft_hint))rv=pn_reader_return_bar_render(&a->ui,body(a),frame,&info,a->style.background);
            if(rv==PN_OK)a->status=live;
            return rv;
        }
        pn_status_t status=pn_reader_custom_bar_render(&a->ui,body(a),frame,&info,a->style.background);
        if(status==PN_OK)a->status=pn_w_status_snapshot();
        return status;
    }
    // 页脚：支持默认（节号）、章节名、书名或隐藏名称及字号调节；预览态显示提示。
    // Footer: supports default (section), chapter title, book title, hidden label and font size; previews show a hint.
    char left[PN_EPUB_META_MAX+16]="",right[128]="";
    if(a->draft_render)snprintf(left,sizeof left,"%s",a->font_render?"字体预览，设置尚未保存":"排版预览，设置尚未保存");
    else if((a->has_bookmark_origin || a->bookmark_navigation) && !a->bookmark_returning)snprintf(left,sizeof left,"< 返回跳转前位置");
    else if(a->style.footer_title_mode==3)left[0]=0;
    else if(a->style.footer_title_mode==2)snprintf(left,sizeof left,"%s",a->info.title[0]?a->info.title:PN_BRAND_NAME);
    else if(a->style.footer_title_mode==1){
        const char *chap=known && a->footer_chapter_title[0]?a->footer_chapter_title:NULL;
        if(chap)snprintf(left,sizeof left,"%s",chap);
        else if(known)snprintf(left,sizeof left,"第 %zu/%zu 节",index+1,a->info.spine_count);
        else snprintf(left,sizeof left,"%s",a->info.title[0]?a->info.title:PN_BRAND_NAME);
    }else if(known)snprintf(left,sizeof left,"第 %zu/%zu 节",index+1,a->info.spine_count);
    else snprintf(left,sizeof left,"%s",a->info.title[0]?a->info.title:PN_BRAND_NAME);
    if(a->draft_render)snprintf(right,sizeof right,"点击返回设置");
    else{
        char percent[16]="";if(known)snprintf(percent,sizeof percent,"%u%%",basis/100);
        if(missing_images)snprintf(right,sizeof right,"图片未显示·%d%s%s",(int)last_image_error,percent[0]?" · ":"",percent);
        else if(missing)snprintf(right,sizeof right,"%u 缺字%s%s",missing,percent[0]?" · ":"",percent);else snprintf(right,sizeof right,"%s",percent);
    }
    pn_status_t status=pn_reader_footer_progress_ex(&a->ui,body(a),frame,left,right,known && !a->draft_render?(int)basis:-1,a->style.background,pn_style_footer_pixels(&a->style));if(status==PN_OK)a->status=pn_w_status_snapshot();return status;
}
static bool bitmap_location(const pn_epub_location_t *a,const pn_epub_location_t *b){return !strcmp(a->path,b->path) && a->version==b->version && a->chapter_start==b->chapter_start && a->position.element==b->position.element && a->position.run==b->position.run && a->position.offset==b->position.offset && a->position.kind==b->position.kind;}
static bool bitmap_key(app_t *a,pn_job_token_t token,const pn_epub_reader_anchor_t *anchor){return a->bitmap_token.session==token.session && a->bitmap_token.generation==token.generation && a->bitmap_anchor.has_next==anchor->has_next && bitmap_location(&a->bitmap_anchor.begin,&anchor->begin) && (!anchor->has_next || bitmap_location(&a->bitmap_anchor.next,&anchor->next));}
static bool bitmap_allowed(const app_t *a){return !a->suspended && !a->lost && !a->style_preview && !a->style_pending && !a->font_preview && !a->font_pending && !a->font_view && !a->draft_render;}
static pn_status_t bitmap_finish(app_t *);
static pn_status_t bitmap_copy(app_t *a,pn_frame_t *frame,const pn_epub_reader_receipt_t *receipt,unsigned *missing,unsigned *missing_images){
    if(!bitmap_allowed(a) || receipt->intent!=PN_READ_NEXT || (!a->bitmap.ready && (!a->bitmap.working || (!a->bitmap.cursor && !a->bitmap.pending) || a->bitmap.total!=a->page.count)) || !bitmap_key(a,receipt->token,&receipt->anchor))return PN_EMPTY;
    // 命中计数同时包含接管半成品后的复制，单列就绪/待补绘，避免将命中误当成零光栅工作。
    // Hit counts also include copies after completing partial work; separate ready and partial use instead of interpreting every hit as zero raster work.
    pn_profile_observe(a->pool,a->bitmap.ready?"epub.bitmap.use-ready":"epub.bitmap.use-partial",PN_OK,0,NULL);
    pn_cache_pin(&a->bitmap.owner);pn_status_t s=PN_OK;
    // 图片缓存也先复核来源；不把完整像素当作来源证明。/ Revalidate image sources before cached pixels; complete pixels are never source proof.
    pn_profile_span_t checked;
    if(a->page.image_count && !a->style.hide_images){
        pn_profile_begin(&checked,a->pool,"epub.bitmap.source-check");
        if(!pn_source_blocks_partial(&a->blocks))s=pn_text_file_verify_handle(a->pool,&a->book_file);
        for(size_t i=0;s==PN_OK && i<a->page.image_count;i++)s=source_guard(a,a->page.images[i].path);
        pn_profile_end(&checked,s);
    }
    if(s==PN_OK && !a->bitmap.ready){
        s=bitmap_finish(a);
        // 回到正常图片重绘入口处理占位及内存回收。 / Let normal image painting handle placeholders and memory recovery after a failed partial draw.
        if(a->page.image_count && optional_image_error(s))s=PN_EMPTY;
    }
    if(s==PN_OK){pn_profile_begin(&checked,a->pool,"epub.bitmap.font-check");s=font_size(a,a->bitmap_last_pixels);
        if(s==PN_OK)s=pn_font_chain_validate(chain(a));
        if(s==PN_OK)s=pn_style_fonts_validate(&a->special_fonts);
        pn_profile_end(&checked,s);}
    if(s==PN_OK){pn_profile_begin(&checked,a->pool,"epub.bitmap.copy");s=pn_page_bitmap_copy(&a->bitmap,frame,missing);pn_profile_end(&checked,s);}
    if(s==PN_OK && a->bitmap_missing_images){*missing_images=a->bitmap_missing_images;last_image_error=a->bitmap_image_error;}
    pn_cache_unpin(&a->bitmap.owner);
    if(s==PN_NO_MEMORY){pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,true);return PN_EMPTY;}return s;
}
static pn_status_t paint_impl(app_t *a,pn_frame_t *frame,const pn_epub_reader_receipt_t *receipt){
    unsigned missing=0,missing_images=0;
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.raster.body");
    pn_status_t status;
    bool restore_sidebar=a->resume_pixels_ready && a->style.vertical;
    if(a->resume_pixels_ready){
        a->resume_pixels_ready=false;missing=a->resume_missing;status=font_size(a,a->resume_pixels);
        int top_in=0,bot_in=0;pn_status_bar_insets(a->style.hide_bars || a->style.vertical,&top_in,&bot_in);
        if(status==PN_OK && top_in>0)status=pn_paper_region_style(&a->paper,&a->style,frame,0,top_in);
        if(status==PN_OK && bot_in>0)status=pn_paper_region_style(&a->paper,&a->style,frame,1216-bot_in,bot_in);
    }else if(a->first_paint.ready && frame->pixels==a->frame.pixels && pn_first_paint_matches(&a->first_paint,receipt->token,receipt->ticket)){
        pn_profile_span_t first;pn_profile_begin(&first,a->pool,"epub.first.use");
        status=font_size(a,a->first_paint.pixels);if(status==PN_OK)status=pn_font_chain_validate(chain(a));if(status==PN_OK)status=pn_style_fonts_validate(&a->special_fonts);missing=a->first_paint.missing;a->first_paint.ready=false;pn_profile_end(&first,status);
    }else status=bitmap_copy(a,frame,receipt,&missing,&missing_images);
    if(status==PN_EMPTY)status=paint_body(a,frame,&missing,&missing_images);
    pn_profile_end(&span,status);
    if(status!=PN_OK)return status;
    a->resume_missing=missing;a->resume_pixels=body(a)->pixels;a->resume_good=missing_images==0;
    pn_profile_begin(&span,a->pool,"epub.raster.footer");status=paint_footer(a,frame,!receipt->anchor.has_next,missing,missing_images,false,restore_sidebar);pn_profile_end(&span,status);return status;
}
static pn_status_t paint(app_t *a,pn_frame_t *frame,const pn_epub_reader_receipt_t *receipt){
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.raster");
    pn_status_t status=paint_impl(a,frame,receipt);pn_profile_end(&span,status);return status;
}
static void sync_book_status_bar(const app_t *a){
    pn_status_bar_set_book_override(a->status_bar_inherited?NULL:&a->book_status_bar);
}
static pn_status_t state_open(app_t *a,const char *directory,uint64_t now){
    if(strlen(directory)>=sizeof a->state_directory)return PN_LIMIT;
    strcpy(a->state_directory,directory);
    struct stat st;if(mkdir(directory,0700) && errno!=EEXIST)return PN_IO;
#ifdef ESP_PLATFORM
    // 设备FAT/LittleFS无符号链接，VFS仅提供stat。/ Device FAT/LittleFS has no symbolic links; VFS provides stat only.
    if(stat(directory,&st) || !S_ISDIR(st.st_mode))return PN_IO;
#else
    if(lstat(directory,&st) || !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode))return PN_IO;
#endif
    pn_media_init(&a->state);pn_status_t status=pn_media_attach(&a->state,1);if(status==PN_OK)status=pn_media_acquire(&a->state,PN_MEDIA_WRITE,&a->state_lease);
    char hash[65],first[384],second[384];for(unsigned i=0;i<32;i++)snprintf(hash+i*2,3,"%02x",a->book.sha256[i]);
    int n=snprintf(first,sizeof first,"%s/%s.epub.a",directory,hash),m=snprintf(second,sizeof second,"%s/%s.epub.b",directory,hash);if(n<0 || m<0 || (size_t)n>=sizeof first || (size_t)m>=sizeof second)return PN_LIMIT;
    if(status==PN_OK)status=pn_journal_files_init(&a->progress_files,&a->state,&a->state_lease,first,second,&a->progress_io);
    if(status==PN_OK){status=pn_epub_progress_load(&a->progress_io,a->pool,&a->book,&a->restored);a->has_restore=status==PN_OK;if(status==PN_EMPTY)status=PN_OK;}
    if(status==PN_OK)status=pn_epub_save_init(&a->save,a->pool,&a->progress_io,&a->book,a->has_restore?&a->restored:NULL,now);
    if(status==PN_OK)status=pn_layout_open_part(&a->book_bank,&a->style_files,&a->state,&a->state_lease,directory,&a->book,PN_LAYOUT_STYLE,&a->style_io);
    if(status==PN_OK){pn_style_t style;status=pn_style_load(&a->style_io,&a->book,&style);
        a->style_inherited=(status==PN_EMPTY);
        if(status==PN_EMPTY){
            // 本书无独立排版记录时，自动继承全局默认排版。/ Inherit global default typesetting when this book has no per-book record.
            pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
            if(pn_layout_open_part(&a->global_bank,&gf,&a->state,&a->state_lease,directory,NULL,PN_LAYOUT_STYLE,&gio)==PN_OK && pn_style_load(&gio,&gid,&style)==PN_OK)status=PN_OK;
        }
        if(status==PN_OK)a->style=style;else if(status==PN_EMPTY)status=PN_OK;}
    if(status==PN_OK){
        status=pn_layout_open_part(&a->book_bank,&a->sbar_files,&a->state,&a->state_lease,directory,&a->book,PN_LAYOUT_BARS,&a->sbar_io);
        if(status==PN_OK){
            pn_status_bar_prefs_t sb;status=pn_status_bar_prefs_load(&a->sbar_io,&sb);
            if(status==PN_OK){a->book_status_bar=sb;a->status_bar_inherited=false;}
            else if(status==PN_EMPTY){a->book_status_bar=pn_status_bar_prefs_default();a->status_bar_inherited=true;status=PN_OK;}
            if(status==PN_OK){sync_book_status_bar(a);a->applied_status_bar=pn_status_bar_active();}
        }
    }
    if(status==PN_OK){a->saved_style=a->style;a->persistent=true;epub_highlights_reload(a);}
    if(status==PN_OK && a->style.background==PN_READING_BACKGROUND_EXTERNAL){pn_status_t paper=pn_paper_open(&a->paper,a->pool,a->media,&a->book_lease,&a->style);if(paper==PN_CANCELLED || paper==PN_STALE_MEDIA)return paper;if(paper!=PN_OK)pn_paper_fallback(&a->paper,&a->style);}return status;
}
static pn_status_t release(app_t *a){
    pn_status_bar_set_return_bar(false);
    if(!a->suspended)pn_status_bar_set_book_override(NULL);
    pn_bootstrap_abort(&a->bootstrap);
    pn_resume_close(&a->resume);
    pn_text_file_verify_close(&a->verify);
    pn_xhtml_cache_abort(&a->epub);
    pn_semantic_file_abort(&a->semantic_file);
    pn_page_bitmap_close(&a->bitmap);pn_paper_close(&a->paper);
    pn_epub_image_cache_close(&a->image_cache);
    if(!pn_page_index_is_tf(&a->page_index))(void)pn_page_index_flush(&a->page_index,true);
    pn_page_index_close(&a->page_index);
    pn_style_fonts_close(&a->special_fonts);pn_epub_reader_close(&a->reader);pn_font_set_close(&a->font_draft);pn_font_set_close(&a->font_live);pn_font_chain_clear(&a->chain);pn_font_close(&a->body);pn_font_close(&a->ui);pn_toc_close(&a->toc);pn_epub_close(&a->epub);pn_status_t status=pn_zip_close(&a->zip);
    pn_source_blocks_close(&a->blocks);
    pn_status_t s=pn_text_file_close(&a->book_file);if(status==PN_OK)status=s;s=pn_text_file_close(&a->font_file);if(status==PN_OK)status=s;s=pn_text_file_close(&a->fallback_file);if(status==PN_OK)status=s;
    if(a->book_lease.ticket)(void)pn_media_release(a->media,&a->book_lease);
    if(a->font_lease.ticket)(void)pn_media_release(a->media,&a->font_lease);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->media,&a->fallback_lease);
    if(a->state_lease.ticket)(void)pn_media_release(&a->state,&a->state_lease);
    pn_free(a->numbering.ends);pn_free(a->highlights);pn_free(a->chapter_starts);pn_free(a->page.nodes);pn_free(a->page.images);pn_free(a->page.links);pn_free(a->pixels);pn_free(a);return status;
}
/// 摘要读取的转发器，把读到的字节交给ZIP分步打开。/ Forwarder for hash reads, handing the bytes to the staged ZIP open.
typedef struct {void *ctx;pn_status_t (*read_at)(void *,uint64_t,uint8_t *,size_t,size_t *);pn_zip_scan_t *scan;pn_source_blocks_t *blocks;} tap_t;
static pn_status_t tap_read(void *ctx,uint64_t offset,uint8_t *out,size_t cap,size_t *n){
    tap_t *t=ctx;pn_status_t status=t->read_at(t->ctx,offset,out,cap,n);if(status==PN_OK && t->scan)pn_zip_scan_feed(t->scan,offset,out,*n);if(status==PN_OK && t->blocks)pn_source_blocks_feed(t->blocks,offset,out,*n);return status;
}
/// prepared只借用本会话已校验的稳定文件源；不移动活动文件或重读完整摘要。/ prepared borrows only this session's verified stable source, without moving live files or rehashing complete content.
static pn_status_t configure_fallback(app_t *,const char *,const pn_text_source_t *prepared);
static pn_status_t open_start(app_t **result,pn_pool_t *pool,pn_media_t *media,const char *book,int pixels,uint64_t now,pn_text_source_t *source){
    app_t *a=pn_alloc_tagged(pool,PN_MEM_LAYOUT,sizeof *a);if(!a)return PN_NO_MEMORY;*result=a;*a=(app_t){.pool=pool,.recent_basis=PN_RECENT_UNKNOWN_PROGRESS,.style=pn_style_default(pixels),.style_inherited=true,.status_bar_inherited=true,.book_status_bar=pn_status_bar_prefs_default(),.last_now=now,.force_full=true};pn_page_bitmap_init(&a->bitmap,pool);pn_epub_image_cache_init(&a->image_cache,pool);a->media=media?media:&a->local;strcpy(a->book_path,book);
    pn_status_t status=PN_OK;if(!media){pn_media_init(a->media);status=pn_media_attach(a->media,1);}
    if(status==PN_OK)status=pn_media_acquire(a->media,PN_MEDIA_READ,&a->book_lease);
    if(status==PN_OK)status=pn_text_file_open(&a->book_file,a->media,&a->book_lease,book,source);
    // 出版物小读与字体共用既有可回收块预算；完整摘要的大读仍直通，不增加缓存上限。
    // Share the existing reclaimable block budget between publication small reads and fonts; full-hash large reads still bypass it without raising the cache limit.
    if(status==PN_OK)status=pn_text_file_cache_bind(source,pool);
    if(status==PN_OK)a->book_source=a->raw_book_source=*source;
    return status;
}
static pn_status_t open_entropy(app_t *a){
    pn_status_t status=PN_OK;
#ifdef ESP_PLATFORM
    if(status==PN_OK)esp_fill_random(a->salt,sizeof a->salt);
#else
    if(status==PN_OK){FILE *random=fopen("/dev/urandom","rb");if(!random)status=PN_IO;else{size_t n=fread(a->salt,1,16,random);if(fclose(random) || n!=16)status=PN_IO;}}
#endif
    return status;
}
/// 验证缓存实际依赖的原资源；不把分块证明登记成整书已验证。/ Verify original resources used by caches without publishing whole-source proof.
static pn_status_t source_resource(void *ctx,const char *path){
    app_t *a=ctx;if(!pn_source_blocks_partial(&a->blocks))return PN_OK;
    uint32_t index;pn_status_t s=pn_zip_find(&a->zip,path,&index);uint64_t offset=0,size=0;
    if(s==PN_OK)s=pn_zip_source_range(&a->zip,index,&offset,&size);
    return s==PN_OK?pn_source_blocks_check(&a->blocks,offset,size):s;
}
static pn_status_t source_styles(void *ctx,const char *path){pn_status_t s=source_resource(ctx,path);return s==PN_EMPTY?PN_CORRUPT:s;}
static pn_status_t source_guard(void *ctx,const char *path){
    app_t *a=ctx;pn_status_t s=source_resource(ctx,path);if(s!=PN_OK || !pn_source_blocks_partial(&a->blocks))return s;
    size_t section;if(pn_epub_spine_find(&a->epub,path,&section)!=PN_OK)return PN_OK;
    bool immutable=pn_text_file_immutable(&a->raw_book_source);
    if(immutable)for(unsigned i=0;i<a->source_style_count;i++)if(a->source_styles[i]==section)return PN_OK;
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"source.blocks.dependencies");
    pn_xhtml_dependencies_t observed;s=pn_xhtml_inspect_dependencies(a->pool,&a->epub,path,a->salt,source_styles,a,&observed);pn_profile_end(&span,s);
    if(s==PN_OK && immutable){
        unsigned slot=a->source_style_slot++%2;
        a->source_styles[slot]=section;a->dependencies[slot]=observed;
        if(a->source_style_count<2)a->source_style_count++;
    }
    return s;
}
/// 仅复用持有不可变读租约时完整核对的章节。/ Reuse scans only for the exact chapter under an immutable read lease.
static const pn_xhtml_dependencies_t *chapter_dependencies(app_t *a,const char *path){
    size_t section;
    if(!a->source_style_count || !pn_text_file_immutable(&a->raw_book_source) || pn_epub_spine_find(&a->epub,path,&section)!=PN_OK)return NULL;
    for(unsigned i=0;i<a->source_style_count;i++)if(a->source_styles[i]==section)return &a->dependencies[i];
    return NULL;
}
static bool verified_compat(void *ctx,const char *path){
    const pn_xhtml_dependencies_t *deps=chapter_dependencies(ctx,path);
    return deps && deps->repaired;
}
static pn_status_t source_structure(app_t *a){
    if(!pn_source_blocks_partial(&a->blocks))return PN_OK;
    uint64_t offset,size;pn_status_t s=pn_zip_source_range(&a->zip,UINT32_MAX,&offset,&size);
    if(s==PN_OK)s=pn_source_blocks_check(&a->blocks,offset,size);
    if(s==PN_OK)s=source_guard(a,"mimetype");
    if(s==PN_OK)s=source_guard(a,"META-INF/container.xml");
    if(s==PN_OK)s=source_guard(a,a->info.package_path);
    // 缓存的样式也属于当前版本；所有manifest CSS先验证，正文各章按需验证。/ Cached styles belong to this version too: verify all manifest CSS, then verify prose chapters on demand.
    for(size_t i=0;s==PN_OK && i<a->info.manifest_count;i++){
        pn_epub_item_t item;s=pn_epub_manifest(&a->epub,i,&item);
        if(s==PN_OK && item.media==PN_EPUB_CSS){s=source_guard(a,item.path);if(s==PN_EMPTY)s=PN_OK;}
    }
    if(s==PN_OK){a->epub.source_guard=source_guard;a->epub.source_guard_ctx=a;a->epub.source_compat=verified_compat;}return s;
}
static pn_status_t source_image(void *ctx,const pn_xhtml_event_t *event){
    if(event->kind!=PN_XHTML_IMAGE || !event->value)return PN_OK;
    pn_status_t s=source_guard(ctx,event->value);return s==PN_EMPTY?PN_OK:s;
}
/// 依赖核对没有绘制/位置副作用，可重放检查；仅完整成功后记住闭包。
/// Dependency checks have no drawing/location side effects and may replay; memoize the closure only after complete success.
static void source_resume_restart(void *ctx,uint64_t base,const pn_xhtml_event_t *context){(void)ctx;(void)base;(void)context;}
/// 续读像素仍验证正文/样式/图片来源；语义重放不量宽、不重画，不增加帧。/ Resume pixels still verify prose/styles/images; semantic replay neither measures nor redraws and adds no frame.
static pn_status_t source_resume(app_t *a,const pn_epub_reader_anchor_t *anchor){
    if(!pn_source_blocks_partial(&a->blocks))return PN_OK;
    size_t section;pn_status_t located=pn_epub_spine_find(&a->epub,anchor->begin.path,&section);if(located!=PN_OK)return located;
    bool immutable=pn_text_file_immutable(&a->raw_book_source);
    if(immutable && a->source_resume_checked && a->source_resume_section==section)return PN_OK;
    // 已核对的纯文字章节没有额外图片依赖，含图或可变来源仍重放。/ Verified text-only chapters have no image closure; replay for image markup or mutable sources.
    if(immutable){
        pn_status_t proof=source_guard(a,anchor->begin.path);
        if(proof!=PN_OK)return proof;
        for(unsigned i=0;i<a->source_style_count;i++)
            if(a->source_styles[i]==section && !a->dependencies[i].images){
                a->source_resume_section=section;a->source_resume_checked=true;
                return PN_OK;
            }
    }
    pn_xhtml_stats_t stats;pn_profile_span_t span;pn_profile_begin(&span,a->pool,"resume.blocks");
    pn_status_t s=pn_xhtml_parse_window(a->pool,&a->epub,anchor->begin.path,a->salt,NULL,source_image,NULL,source_resume_restart,a,&stats);
    if(s==PN_OK && immutable){a->source_resume_section=section;a->source_resume_checked=true;}
    pn_profile_end(&span,s);return s;
}
static pn_status_t open_metadata(app_t *a){
    pn_pool_t *pool=a->pool;pn_status_t status=pn_epub_info(&a->epub,&a->info);
    if(status==PN_OK)status=source_structure(a);
    if(status==PN_OK){
        a->chapter_starts=pn_alloc_tagged(pool,PN_MEM_LAYOUT,(a->info.spine_count+1)*sizeof *a->chapter_starts);
        if(!a->chapter_starts)status=PN_NO_MEMORY;
        else{a->chapter_starts[0]=0;for(size_t i=0;status==PN_OK && i<a->info.spine_count;i++){
            pn_epub_item_t item;status=pn_epub_spine(&a->epub,i,&item);if(status==PN_OK)a->chapter_starts[i+1]=a->chapter_starts[i]+item.unpacked;
        }}
    }
    return status;
}
static pn_status_t open_state(app_t *a,const char *state,uint64_t now){
    pn_status_t status=state?state_open(a,state,now):PN_OK;
    if(status==PN_OK && !state){pn_status_bar_set_book_override(NULL);a->applied_status_bar=pn_status_bar_active();}
    if(status==PN_OK && a->persistent && pn_semantic_file_bind(&a->semantic_file,&a->state,&a->state_lease,a->state_directory,&a->book)==PN_OK)a->epub.semantic_store=&a->semantic_file.store;
    a->saved_style=a->style;a->font_source=pn_font_reading_source();
    return status;
}
static pn_status_t open_fonts(app_t *a,const char *font){
    if(!next_session)return PN_LIMIT;
    pn_pool_t *pool=a->pool;pn_status_t status=PN_OK;pn_text_source_t fallback_source={0};
    pn_font_preferences_t selected_fonts={0};bool has_selected_fonts=false,fonts_from_book=false;
    if(status==PN_OK && a->persistent){pn_journal_files_t global_files,book_files;pn_journal_io_t global_io,book_io;
        status=pn_layout_open_part(&a->global_bank,&global_files,&a->state,&a->state_lease,a->state_directory,NULL,PN_LAYOUT_FONTS,&global_io);
        if(status==PN_OK)status=pn_layout_open_part(&a->book_bank,&book_files,&a->state,&a->state_lease,a->state_directory,&a->book,PN_LAYOUT_FONTS,&book_io);
        if(status==PN_OK)status=pn_font_preferences_resolve(&global_io,&book_io,pool,&a->book,&selected_fonts,&fonts_from_book);
        if(status==PN_EMPTY)status=PN_OK;else if(status==PN_OK){
            // 所选字体缺失/被替换：本次用启动默认字体运行，保留记录不改。/ Missing or replaced selection: run with the startup default this time and keep the record unchanged.
            pn_status_t primary;bool primary_verified=false,fallback_verified=false;
            // 冷开和快开的外置正文字体都只核对大小；完整SHA由后台在首屏后复核，避免大CJK字体整读数秒。
            // Both cold and fast opens size-check the external body font; the full SHA is verified after the first frame in the background, avoiding seconds of large-CJK whole-file reads.
            pn_status_t (*open_font)(pn_pool_t *,const pn_font_reference_t *,pn_media_t *,const pn_media_lease_t *,pn_text_file_t *,pn_text_source_t *,bool *)=pn_font_reference_open_file_deferred;
#ifdef ESP_PLATFORM
            primary=selected_fonts.primary.kind==PN_FONT_FILE && !pn_sd_resource_path(selected_fonts.primary.path,PN_SD_FONTS) && !pn_scan_dirs_path_allowed(PN_SCAN_CAT_FONTS,selected_fonts.primary.path)?PN_EMPTY:selected_fonts.primary.kind==PN_FONT_FILE?open_font(pool,&selected_fonts.primary,a->media,&a->book_lease,&a->font_file,&a->font_source,&primary_verified):pn_font_reference_verify_pooled(pool,&selected_fonts.primary,a->media,&a->book_lease);
#else
            primary=selected_fonts.primary.kind==PN_FONT_FILE?open_font(pool,&selected_fonts.primary,a->media,&a->book_lease,&a->font_file,&a->font_source,&primary_verified):pn_font_reference_verify_pooled(pool,&selected_fonts.primary,a->media,&a->book_lease);
#endif
            if(primary==PN_OK && selected_fonts.primary.kind==PN_FONT_FILE && !primary_verified){a->verify_font=true;a->font_expected=selected_fonts.primary.identity;a->verify_font_handle=a->font_file.handle;}
            if(primary==PN_STALE_MEDIA)status=primary;
            else if(primary!=PN_OK)a->font_unavailable=true;
            else{has_selected_fonts=true;font=selected_fonts.primary.kind==PN_FONT_FILE?selected_fonts.primary.path:NULL;
                pn_status_t backup;
#ifdef ESP_PLATFORM
                backup=selected_fonts.fallback.kind==PN_FONT_FILE && !pn_sd_resource_path(selected_fonts.fallback.path,PN_SD_FONTS) && !pn_scan_dirs_path_allowed(PN_SCAN_CAT_FONTS,selected_fonts.fallback.path)?PN_EMPTY:selected_fonts.fallback.kind==PN_FONT_FILE?open_font(pool,&selected_fonts.fallback,a->media,&a->book_lease,&a->fallback_file,&fallback_source,&fallback_verified):pn_font_reference_verify_pooled(pool,&selected_fonts.fallback,a->media,&a->book_lease);
#else
                backup=selected_fonts.fallback.kind==PN_FONT_FILE?open_font(pool,&selected_fonts.fallback,a->media,&a->book_lease,&a->fallback_file,&fallback_source,&fallback_verified):pn_font_reference_verify_pooled(pool,&selected_fonts.fallback,a->media,&a->book_lease);
#endif
                if(backup==PN_OK && selected_fonts.fallback.kind==PN_FONT_FILE){a->fallback_source=fallback_source;a->verify_fallback=!fallback_verified;a->fallback_expected=selected_fonts.fallback.identity;a->verify_fallback_handle=a->fallback_file.handle;}
                if(backup==PN_STALE_MEDIA)status=backup;
                else if(backup!=PN_OK){a->font_unavailable=true;selected_fonts.fallback=(pn_font_reference_t){.kind=PN_FONT_RESIDENT};}}}
    }
    a->font_inherited=!fonts_from_book;
    if(status==PN_OK && has_selected_fonts && !a->font_unavailable){a->live_fonts=selected_fonts;a->fonts_known=true;}
    if(status==PN_OK && font){if(strlen(font)>=sizeof a->boot_primary)status=PN_LIMIT;else strcpy(a->boot_primary,font);}
    if(status==PN_OK){
        if(font && !a->font_file.handle){status=pn_media_acquire(a->media,PN_MEDIA_READ,&a->font_lease);if(status==PN_OK)status=pn_text_file_open(&a->font_file,a->media,&a->font_lease,font,&a->font_source);}
        if(status==PN_OK)status=font_size(a,a->style.pixels);
        // 缺失/损坏的可选字体回退到常驻字体，保留原选择供文件恢复。/ Missing or broken optional faces fall back to the resident face, retaining preferences for restoration.
        if(status!=PN_OK && font && status!=PN_STALE_MEDIA && status!=PN_CANCELLED && status!=PN_BUSY){
            pn_font_close(&a->body);(void)pn_text_file_close(&a->font_file);if(a->font_lease.ticket)(void)pn_media_release(a->media,&a->font_lease);
            a->font_source=pn_font_reading_source();a->font_unavailable=true;a->fonts_known=false;a->boot_primary[0]=0;has_selected_fonts=false;
            status=font_size(a,a->style.pixels);
        }
    }
    if(status==PN_OK)status=pn_font_chain_init(&a->chain,pool,&a->body,NULL);
    if(status==PN_OK){a->pixels=pn_alloc_tagged(pool,PN_MEM_FRAME,684*1216/2);if(!a->pixels)status=PN_NO_MEMORY;}
    if(status==PN_OK && !pn_frame_bind(&a->frame,a->pixels,684*1216/2,684,1216))status=PN_INVALID;
    if(status==PN_OK)status=scratch(a);
    if(status==PN_OK)toc_prepare_for_headings(a);
    a->layout=layout(&a->style);a->chrome_top=pn_style_body_top(&a->style);a->token=(pn_job_token_t){next_session++,1};pn_epub_measure_t measure={a,glyph,image_size,heading_match};
    if(status==PN_OK)status=pn_epub_reader_init(&a->reader,pool,&a->epub,&a->book,a->salt,&a->layout,&measure,&a->page,a->token,confirmed,a);
    if(status==PN_OK)status=pn_display_init(&a->display,&a->frame,1,a->token);
    if(status==PN_OK && has_selected_fonts && selected_fonts.fallback.kind==PN_FONT_FILE)status=configure_fallback(a,selected_fonts.fallback.path,&fallback_source);
    else if(a->fallback_file.handle){pn_status_t closed=pn_text_file_close(&a->fallback_file);if(status==PN_OK)status=closed;}
    if(status==PN_OK)status=pn_style_fonts_prepare(&a->special_fonts,&a->style,a->pool,a->media,&a->book_lease,&a->state,&a->state_lease,a->state_directory);
    return status;
}
static pn_status_t open_complete(app_t *a,const char *font,const char *state,uint64_t now,pn_zip_scan_t *scan){
    pn_status_t status=open_entropy(a);
    bool loaded=false;
    if(status==PN_OK && state){pn_profile_span_t span;pn_profile_begin(&span,a->pool,"bootstrap.load");pn_status_t s=pn_bootstrap_load(a->pool,a->media,&a->book_lease,&a->book_source,&a->book,pn_page_index_tf_directory(),state,&a->zip,&a->epub);pn_profile_end(&span,s);loaded=s==PN_OK;if(s!=PN_OK && s!=PN_EMPTY)status=s;}
    if(status==PN_OK && !loaded)status=pn_zip_scan_finish(scan,&a->zip);
    pn_zip_scan_abort(scan);
    if(status==PN_OK && !loaded)status=pn_epub_open(&a->epub,a->pool,&a->zip,a->salt);
    a->bootstrap_dirty=!loaded;
    if(status==PN_OK)status=open_metadata(a);
    if(status==PN_OK)status=open_state(a,state,now);
    if(status==PN_OK)status=open_fonts(a,font);
    return status;
}
static pn_status_t pn_epub_app_open_on_media_impl(pn_epub_app_t *app,pn_pool_t *pool,pn_media_t *media,const char *book,const char *font,const char *state,int pixels,uint64_t now){
    if(!app || !pool || !book || !*book || pixels<28 || pixels>PN_STYLE_BODY_MAX_PIXELS || (state && !*state))return PN_INVALID;
    if(strlen(book)>=PN_RECENT_PATH_MAX)return PN_LIMIT;
    if(app->impl)return PN_BUSY;
    if(!next_session)return PN_LIMIT;
    app_t *a=NULL;pn_text_source_t source={0};pn_status_t status=open_start(&a,pool,media,book,pixels,now,&source);
    if(status==PN_OK && state && pn_page_index_tf_directory()){
        pn_text_source_t wrapped;pn_status_t optional=pn_source_blocks_capture(&a->blocks,pool,a->media,&a->book_lease,&source,&wrapped);
        if(optional==PN_OK)a->book_source=source=wrapped;
    }
    // 整书摘要的顺序读取顺带校验ZIP本地头，打开时不再逐条随机读卡；中央目录失败仍先完成摘要再报同一错误。
    // The whole-book hash's sequential read also checks ZIP local headers, so opening no longer reads each entry randomly; a directory failure still finishes hashing before reporting the same error.
    pn_zip_scan_t scan={0};pn_status_t scanned=status==PN_OK?pn_zip_scan_begin(&scan,pool,&source):status;
    tap_t tap={source.ctx,source.read_at,scanned==PN_OK?&scan:NULL,a?&a->blocks:NULL};
    if(status==PN_OK)status=pn_identity_stream_pooled(pool,&tap,source.size,tap_read,&a->book);
    // 摘要确实来自同一已打开源；保留该句柄的身份而不再扫描整书。
    // The digest came from this exact open source; bind its identity without scanning the book again.
    if(status==PN_OK){a->book_file.identity=a->book;a->book_file.identity_known=true;pn_source_blocks_finish(&a->blocks,&a->book);}
    if(status==PN_OK && scanned!=PN_OK)status=scanned;
    if(status==PN_OK)status=open_complete(a,font,state,now,&scan);
    pn_zip_scan_abort(&scan);
    if(status!=PN_OK){if(a)(void)release(a);return status;}app->impl=a;return PN_OK;
}
pn_status_t pn_epub_app_open_on_media(pn_epub_app_t *app,pn_pool_t *pool,pn_media_t *media,const char *book,const char *font,const char *state,int pixels,uint64_t now){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"epub.open");
    pn_status_t status=pn_epub_app_open_on_media_impl(app,pool,media,book,font,state,pixels,now);pn_profile_end(&span,status);return status;
}
pn_status_t pn_epub_app_open(pn_epub_app_t *app,pn_pool_t *pool,const char *book,const char *font,const char *state,int pixels,uint64_t now){return pn_epub_app_open_on_media(app,pool,NULL,book,font,state,pixels,now);}
typedef struct {
    app_t *app;pn_text_source_t source;pn_zip_scan_t scan;pn_zip_job_t directory;pn_epub_job_t publication;tap_t tap;pn_identity_job_t hash;
    char font[PN_FONT_REFERENCE_PATH_MAX],state[PN_JOURNAL_PATH_MAX];
    uint64_t now;pn_status_t status,scanned;unsigned stage;bool has_font,has_state;
    bool fast;pn_book_id_t expected; ///< 最近记录身份且大小一致：原可信打开意图 / Recent-record identity and size: original trusted-open intent
    bool bootstrap_probed; ///< 本次仅一次完整启动包探测 / One complete bootstrap probe per open
    bool bootstrap_prechecked,identity_ready,identity_only; ///< 可信命中先于中央目录，冷源仍先完整SHA / Trusted hits precede the directory, while cold sources still require full SHA
    uint64_t started,active_us,max_step_us; ///< 跨让出累计诊断，不保留栈scope / Diagnostics across yields without retained stack scopes
} open_job_t;
static pn_status_t bootstrap_probe(open_job_t *r){
    if(r->bootstrap_probed || !r->has_state || r->app->verify_book)return PN_EMPTY;
    pn_profile_span_t span;pn_profile_begin(&span,r->app->pool,"bootstrap.load");
    pn_status_t s=pn_bootstrap_load(r->app->pool,r->app->media,&r->app->book_lease,&r->source,&r->app->book,pn_page_index_tf_directory(),r->state,&r->app->zip,&r->app->epub);
    pn_profile_end(&span,s);if(s!=PN_CANCELLED)r->bootstrap_probed=true;return s;
}
static void open_job_report(open_job_t *r,pn_status_t status){
    if(!r->app)return;
    app_t *a=r->app;uint64_t now=pn_profile_time(),wall=now>=r->started?now-r->started:0;
    pn_profile_io_t io={a->book_file.io_bytes,a->book_file.io_reads,a->book_file.io_seeks,a->book_file.cache_hits};
    pn_profile_observe(a->pool,r->fast?"epub.open.trusted-wall":"epub.open.full-wall",status,wall,&io);
    pn_profile_observe(a->pool,"epub.open.wait",status,wall>=r->active_us?wall-r->active_us:0,NULL);
    pn_profile_observe(a->pool,"epub.open.max-step",status,r->max_step_us,NULL);
    io=(pn_profile_io_t){a->font_file.io_bytes+a->fallback_file.io_bytes,a->font_file.io_reads+a->fallback_file.io_reads,a->font_file.io_seeks+a->fallback_file.io_seeks,a->font_file.cache_hits+a->fallback_file.cache_hits};
    pn_profile_observe(a->pool,"epub.open.font-io",status,0,&io);
}
pn_status_t pn_epub_app_open_job_close(pn_epub_open_job_t *job){
    if(!job)return PN_INVALID;
    if(!job->impl)return PN_OK;
    open_job_t *r=job->impl;open_job_report(r,r->status==PN_BUSY?PN_CANCELLED:r->status);pn_identity_job_close(&r->hash);pn_epub_job_close(&r->publication);pn_zip_job_close(&r->directory);pn_zip_scan_abort(&r->scan);
    pn_status_t s=r->app?release(r->app):PN_OK;pn_free(r);job->impl=NULL;return s;
}
pn_status_t pn_epub_app_open_job_move(pn_epub_open_job_t *out,pn_epub_open_job_t *from){
    if(!out || !from || out==from)return PN_INVALID;
    if(out->impl)return PN_BUSY;
    if(!from->impl)return PN_EMPTY;
    out->impl=from->impl;from->impl=NULL;return PN_OK;
}
pn_status_t pn_epub_app_open_job_begin(pn_epub_open_job_t *job,pn_pool_t *pool,pn_media_t *media,const char *book,const char *font,const char *state,int pixels,uint64_t now){
    if(!job || !pool || !book || !*book || pixels<28 || pixels>PN_STYLE_BODY_MAX_PIXELS || (state && !*state))return PN_INVALID;
    if(job->impl)return PN_BUSY;
    if(!next_session || strlen(book)>=PN_RECENT_PATH_MAX || (font && strlen(font)>=PN_FONT_REFERENCE_PATH_MAX) || (state && strlen(state)>=PN_JOURNAL_PATH_MAX))return PN_LIMIT;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    open_job_t *r=pn_alloc_tagged(pool,PN_MEM_DOCUMENT,sizeof *r);if(!r)return PN_NO_MEMORY;
    *r=(open_job_t){.now=now,.status=PN_BUSY,.has_font=font!=NULL,.has_state=state!=NULL,.started=pn_profile_time()};
    if(font)strcpy(r->font,font);
    if(state)strcpy(r->state,state);
    s=open_start(&r->app,pool,media,book,pixels,now,&r->source);
    uint64_t finished=pn_profile_time();r->active_us=finished>=r->started?finished-r->started:0;r->max_step_us=r->active_us;
    pn_profile_observe(pool,"epub.open.begin",s,r->active_us,NULL);
    if(s!=PN_OK){if(r->app)(void)release(r->app);pn_free(r);return s;}job->impl=r;return PN_OK;
}
pn_status_t pn_epub_app_open_job_begin_trusted(pn_epub_open_job_t *job,pn_pool_t *pool,pn_media_t *media,const char *book,const char *font,const char *state,int pixels,uint64_t now,const pn_book_id_t *expected,uint64_t expected_size){
    if(!expected)return PN_INVALID;
    pn_status_t s=pn_epub_app_open_job_begin(job,pool,media,book,font,state,pixels,now);if(s!=PN_OK)return s;
    open_job_t *r=job->impl;
    if(state && r->source.size==expected_size){r->fast=true;r->expected=*expected;}
    else if(r->source.size!=expected_size)r->app->source_reimported=true;
    return PN_OK;
}
bool pn_epub_app_open_job_pending(const pn_epub_open_job_t *job){return job && job->impl && ((const open_job_t *)job->impl)->status==PN_BUSY;}
bool pn_epub_app_open_job_feedback_due(const pn_epub_open_job_t *job){
    if(!job || !job->impl)return false;
    const open_job_t *r=job->impl;uint64_t now=pn_profile_time();
    return !r->fast || !now || now<r->started || now-r->started>=500000u;
}
bool pn_epub_app_restore_pending(const pn_epub_app_t *app){const app_t *a=app?app->impl:NULL;return a && !a->has_visible && a->has_restore && !a->unshown_layout;}
pn_status_t pn_epub_app_open_job_progress(const pn_epub_open_job_t *job,uint64_t *bytes,uint64_t *size){
    if(!job || !bytes || !size)return PN_INVALID;
    if(!job->impl)return PN_EMPTY;
    const open_job_t *r=job->impl;
    if(r->hash.impl)return pn_identity_job_progress(&r->hash,bytes,size);
    *bytes=r->stage>=3?r->source.size:0;*size=r->source.size;return PN_OK;
}
bool pn_epub_app_verify_pending(const pn_epub_app_t *app){const app_t *a=app && app->impl?app->impl:NULL;return a && (a->verify_font || a->verify_fallback || a->verify_book);}
bool pn_epub_app_font_recovery_pending(const pn_epub_app_t *app){return app && app->impl && ((const app_t *)app->impl)->font_recovery_pending;}
/// 后台字体摘要失配时丢弃未经验证的外置字体，恢复常驻字体并强制重建分页键；保留用户偏好供下次修复。
/// On deferred font digest mismatch, drop the unverified external face, restore the resident face and force a new layout key; keep the preference for the next repair.
static pn_status_t font_verification_fallback(app_t *a){
    if(!a)return PN_INVALID;
    a->verify_font=false;a->verify_fallback=false;
    pn_font_chain_clear(&a->chain);
    pn_font_close(&a->body);
    if(a->font_file.handle)(void)pn_text_file_close(&a->font_file);
    if(a->font_lease.ticket)(void)pn_media_release(a->media,&a->font_lease);
    if(a->fallback_file.handle)(void)pn_text_file_close(&a->fallback_file);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->media,&a->fallback_lease);
    a->font_source=pn_font_reading_source();
    a->font_unavailable=true;a->fonts_known=false;a->boot_primary[0]=0;a->live_fonts=(pn_font_preferences_t){0};
    a->index_generation=0;a->token.generation++;
    pn_status_t s=pn_display_set_token(&a->display,a->token);
    a->force_full=true;
    if(s==PN_OK)s=font_size(a,a->style.pixels);
    if(s==PN_OK)s=pn_font_chain_init(&a->chain,a->pool,&a->body,NULL);
    if(s==PN_OK)s=pn_epub_reader_reflow(&a->reader,&a->layout);
    return s;
}
/// 补字字体复核失配时只丢弃fallback，保留正文字体并重建无补字chain。/ On fallback mismatch drop only the fallback, keep the body face and rebuild a chain without it.
static pn_status_t fallback_verification_fallback(app_t *a){
    if(!a)return PN_INVALID;
    a->verify_fallback=false;
    pn_font_chain_clear(&a->chain);
    pn_font_close(&a->body);
    if(a->fallback_file.handle)(void)pn_text_file_close(&a->fallback_file);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->media,&a->fallback_lease);
    a->font_unavailable=true;a->fonts_known=false;a->boot_fallback[0]=0;
    if(a->live_fonts.fallback.kind!=PN_FONT_RESIDENT)a->live_fonts.fallback=(pn_font_reference_t){.kind=PN_FONT_RESIDENT};
    a->index_generation=0;a->token.generation++;
    pn_status_t s=pn_display_set_token(&a->display,a->token);
    a->force_full=true;
    if(s==PN_OK)s=font_size(a,a->style.pixels);
    if(s==PN_OK)s=pn_font_chain_init(&a->chain,a->pool,&a->body,NULL);
    if(s==PN_OK)s=pn_epub_reader_reflow(&a->reader,&a->layout);
    return s;
}
pn_status_t pn_epub_app_verify_step(pn_epub_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->verify_font && !a->verify_fallback && !a->verify_book)return PN_EMPTY;
    if(a->lost)return PN_BUSY;
    // 用户已换字体时旧文件已关闭，不再复核旧引用。/ If fonts were switched the old files are closed; drop the stale references.
    if(a->verify_font && (a->font_file.handle!=a->verify_font_handle || !a->font_file.handle || a->font_preview || a->font_pending || a->font_view)){pn_text_file_verify_close(&a->verify);a->verify_font=false;}
    if(a->verify_fallback && (a->fallback_file.handle!=a->verify_fallback_handle || !a->fallback_file.handle || a->font_preview || a->font_pending || a->font_view)){pn_text_file_verify_close(&a->verify);a->verify_fallback=false;}
    if(!a->verify_font && !a->verify_fallback && !a->verify_book)return PN_OK;
    if(!a->verify.impl){
        pn_status_t s=PN_INVALID;
        if(a->verify_font)s=pn_text_file_verify_begin(&a->verify,a->pool,&a->font_source,&a->font_expected,false,NULL,NULL);
        else if(a->verify_fallback)s=pn_text_file_verify_begin(&a->verify,a->pool,&a->fallback_source,&a->fallback_expected,false,NULL,NULL);
        else s=pn_text_file_verify_begin(&a->verify,a->pool,&a->book_source,&a->book,false,NULL,NULL);
        if(s!=PN_OK)return s;
    }
    pn_status_t s=pn_text_file_verify_step(&a->verify,NULL);
    if(s==PN_BUSY || s==PN_CANCELLED)return s;
    pn_text_file_verify_close(&a->verify);
    if(s!=PN_OK){
        // 字体只在首屏后复核；失配/损坏时回退常驻字体/无补字chain，正文继续可用。
        // Fonts are verified only after the first frame; on mismatch/corruption fall back to resident/no-fallback faces so reading stays usable.
        if(s==PN_STALE_MEDIA)return s;
        if(a->verify_font){a->font_recovery_pending=true;pn_status_t fallback=font_verification_fallback(a);if(fallback!=PN_OK)return fallback;}
        else if(a->verify_fallback){a->font_recovery_pending=true;pn_status_t fallback=fallback_verification_fallback(a);if(fallback!=PN_OK)return fallback;}
        return s;
    }
    if(a->verify_font){a->verify_font=false;return (a->verify_fallback||a->verify_book)?PN_BUSY:PN_OK;}
    if(a->verify_fallback){a->verify_fallback=false;return a->verify_book?PN_BUSY:PN_OK;}
    a->verify_book=false;return PN_OK;
}
static pn_status_t open_job_step(pn_epub_open_job_t *job,pn_epub_app_t *out){
    if(!job || !job->impl || !out)return PN_INVALID;
    if(out->impl)return PN_BUSY;
    open_job_t *r=job->impl;if(r->status!=PN_BUSY)return r->status;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    s=pn_media_validate(r->app->media,&r->app->book_lease);if(s!=PN_OK){r->status=s;return s;}
    if(r->stage==0){
        if(!r->bootstrap_prechecked){
            r->bootstrap_prechecked=true;
            if(r->fast){
                pn_book_id_t actual;pn_status_t known=pn_text_file_identity_cached(&r->source,&actual);
                if(known==PN_CANCELLED){r->bootstrap_prechecked=false;return known;}
                if(known!=PN_OK && known!=PN_EMPTY){r->status=known;return known;}
                if(known==PN_OK){
                    if(memcmp(actual.sha256,r->expected.sha256,32))r->app->source_reimported=true;
                    r->app->book=actual;r->identity_ready=true;
                    pn_profile_io_t io={.hits=1};pn_profile_observe(r->app->pool,"epub.open.source-memo",PN_OK,0,&io);
                }else{
                    pn_text_source_t wrapped;pn_profile_span_t timing;pn_profile_begin(&timing,r->app->pool,"source.blocks.load");
                    s=pn_source_blocks_open(&r->app->blocks,r->app->pool,r->app->media,&r->app->book_lease,&r->source,&r->expected,pn_page_index_tf_directory(),r->state,&wrapped);
                    pn_profile_end(&timing,s);
                    if(s==PN_CANCELLED){r->bootstrap_prechecked=false;return s;}
                    if(s!=PN_OK && s!=PN_EMPTY){r->status=s;return s;}
                    if(s==PN_OK){r->app->book=r->expected;r->app->book_source=r->source=wrapped;r->identity_ready=true;}
                }
            }
            if(!r->identity_ready && r->has_state && pn_page_index_tf_directory()){
                pn_text_source_t wrapped;s=pn_source_blocks_capture(&r->app->blocks,r->app->pool,r->app->media,&r->app->book_lease,&r->source,&wrapped);
                if(s==PN_OK)r->app->book_source=r->source=wrapped;
            }
            if(!r->identity_ready && r->fast && r->has_state && pn_bootstrap_hint(r->state,&r->expected)){
                r->tap=(tap_t){r->source.ctx,r->source.read_at,NULL,&r->app->blocks};s=pn_identity_job_begin(&r->hash,r->app->pool,&r->tap,r->source.size,tap_read);
                if(s==PN_CANCELLED)return s;
                if(s!=PN_OK){r->status=s;return s;}r->identity_only=true;r->stage=2;return PN_BUSY;
            }
        }
        if(r->identity_ready && !r->bootstrap_probed){
            s=bootstrap_probe(r);if(s==PN_CANCELLED)return s;
            if(s==PN_OK){s=open_entropy(r->app);if(s==PN_OK){r->stage=5;return PN_BUSY;}r->status=s;return s;}
            if(s!=PN_EMPTY){r->status=s;return s;}
        }
        if(!r->directory.impl){s=pn_zip_scan_job_begin(&r->directory,r->app->pool,&r->source);if(s==PN_CANCELLED)return s;if(s!=PN_OK){r->scanned=s;r->stage=1;return PN_BUSY;}}
        s=pn_zip_scan_job_step(&r->directory,&r->scan);if(s==PN_BUSY || s==PN_CANCELLED)return s;
        r->scanned=s;r->stage=r->identity_ready?3:1;return PN_BUSY;
    }
    if(r->stage==1){
        r->tap=(tap_t){r->source.ctx,r->source.read_at,r->scanned==PN_OK?&r->scan:NULL,&r->app->blocks};
        s=pn_identity_job_begin(&r->hash,r->app->pool,&r->tap,r->source.size,tap_read);
        if(s==PN_CANCELLED)return s;
        if(s==PN_OK){r->stage=2;return PN_BUSY;}
    }else if(r->stage==2){
        s=pn_identity_job_step(&r->hash,&r->app->book);if(s==PN_BUSY || s==PN_CANCELLED)return s;
        if(s==PN_OK){
            if(r->fast && memcmp(r->app->book.sha256,r->expected.sha256,32))r->app->source_reimported=true;
            // 分步摘要也发布同代完整证明，重启后只在每书首次复核，不在随后换书时重算。/ Publish stepped full-source proof too, so only the first open per book re-hashes after reboot.
            s=pn_text_file_identity_complete(&r->app->raw_book_source,&r->app->book);if(s==PN_CANCELLED)return s;if(s!=PN_OK){r->status=s;return s;}
            pn_source_blocks_finish(&r->app->blocks,&r->app->book);
            pn_identity_job_close(&r->hash);r->identity_ready=true;r->stage=r->identity_only?0:3;return PN_BUSY;
        }
    }else if(r->stage==3){
        if(!r->bootstrap_probed && !r->app->verify_book && r->has_state){
            s=bootstrap_probe(r);
            if(s==PN_CANCELLED)return s;
            r->bootstrap_probed=true;
            if(s==PN_OK){pn_zip_scan_abort(&r->scan);s=open_entropy(r->app);if(s==PN_OK){r->stage=5;return PN_BUSY;}r->status=s;return s;}
            if(s!=PN_EMPTY){r->status=s;return s;}
        }
        s=r->scanned;
        // 本地ZIP头通常很短，避免每条随机定位都搬入4KiB；大扩展区仍完整读取，缓存总额度不变。/ Local ZIP headers are usually short: avoid a 4 KiB fill per random seek; large extras remain fully read under the same cache cap.
        if(s==PN_OK && !r->directory.impl)s=pn_text_file_cache_window(&r->app->raw_book_source,512);
        if(s==PN_OK && !r->directory.impl)s=pn_zip_scan_finish_job_begin(&r->directory,&r->scan);
        if(s==PN_OK)s=pn_zip_job_step(&r->directory,&r->app->zip);
        if(s==PN_BUSY || s==PN_CANCELLED)return s;
        if(s==PN_OK)s=pn_text_file_cache_window(&r->app->raw_book_source,4096);
        if(s==PN_OK)s=open_entropy(r->app);
        if(s==PN_OK){r->stage++;return PN_BUSY;}
    }else if(r->stage==4){
        if(!r->publication.impl)s=pn_epub_job_begin(&r->publication,r->app->pool,&r->app->zip,r->app->salt);
        if(s==PN_OK)s=pn_epub_job_step(&r->publication,&r->app->epub);
        if(s==PN_BUSY || s==PN_CANCELLED)return s;
        if(s==PN_OK){r->app->bootstrap_dirty=true;r->stage++;return PN_BUSY;}
    }else if(r->stage==5){
        s=open_metadata(r->app);if(s==PN_OK){r->stage++;return PN_BUSY;}
    }else if(r->stage==6){
        s=open_state(r->app,r->has_state?r->state:NULL,r->now);if(s==PN_OK){r->stage++;return PN_BUSY;}
    }else if(r->stage==7){
        s=open_fonts(r->app,r->has_font?r->font:NULL);if(s==PN_OK){r->stage++;return PN_BUSY;}
    }else{
        pn_epub_app_t candidate={r->app};s=pn_epub_app_prepare_unshown_sources(&candidate);
        if(s==PN_OK && r->app->has_restore && pn_source_blocks_partial(&r->app->blocks)){
            pn_epub_reader_anchor_t anchor={.begin=r->app->restored.location};s=source_resume(r->app,&anchor);
        }
        if(s==PN_CANCELLED)return s;
        if(s==PN_OK){out->impl=r->app;return PN_OK;}
    }
    r->status=s;return s;
}
/// 外部同路径替换触发一次新版本完整导入；关闭旧模型后重开，不叠加两个阅读对象。/ An external same-path replacement triggers one complete new-version import; close the old model before reopening without two live readers.
static pn_status_t reopen_source(pn_epub_open_job_t *job){
    open_job_t *r=job->impl;app_t *a=r->app;
    char book[PN_RECENT_PATH_MAX],font[PN_FONT_REFERENCE_PATH_MAX],state[PN_JOURNAL_PATH_MAX];
    strcpy(book,a->book_path);strcpy(font,r->font);strcpy(state,r->state);
    bool has_font=r->has_font,has_state=r->has_state;uint64_t now=r->now;int pixels=a->style.pixels;
    pn_pool_t *pool=a->pool;pn_media_t *media=a->media==&a->local?NULL:a->media;
    pn_status_t s=pn_epub_app_open_job_close(job);if(s!=PN_OK)return s;
    pn_profile_observe(pool,"source.blocks.rebuild",PN_OK,0,NULL);
    s=pn_epub_app_open_job_begin(job,pool,media,book,has_font?font:NULL,has_state?state:NULL,pixels,now);
    if(s==PN_OK)((open_job_t *)job->impl)->app->source_reimported=true;
    return s==PN_OK?PN_BUSY:s;
}
pn_status_t pn_epub_app_open_job_step(pn_epub_open_job_t *job,pn_epub_app_t *out){
    if(!job || !job->impl || !out)return PN_INVALID;
    if(out->impl)return PN_BUSY;
    open_job_t *r=job->impl;pn_pool_t *pool=r->app->pool;uint64_t begin=pn_profile_time();
    static const char *const phases[]={"epub.open.directory","epub.open.identity-begin","epub.open.identity","epub.open.zip-finish","epub.open.publication","epub.open.metadata","epub.open.state","epub.open.fonts","epub.open.sources"};
    pn_profile_span_t span;pn_profile_begin(&span,pool,phases[r->stage<9?r->stage:8]);
    pn_status_t s=open_job_step(job,out);uint64_t end=pn_profile_time(),elapsed=end>=begin?end-begin:0;
    r->active_us+=elapsed;if(elapsed>r->max_step_us)r->max_step_us=elapsed;
    pn_profile_end(&span,s);
    if(s==PN_STALE_JOB && pn_source_blocks_partial(&r->app->blocks))return reopen_source(job);
    if(s==PN_OK){open_job_report(r,s);r->app=NULL;return pn_epub_app_open_job_close(job);}
    return s;
}
pn_status_t pn_epub_app_open_job_source_step(pn_epub_open_job_t *job){
    if(!job || !job->impl)return PN_INVALID;
    open_job_t *r=job->impl;pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    s=pn_media_validate(r->app->media,&r->app->book_lease);if(s!=PN_OK)return s;
    if(r->status!=PN_BUSY)return r->status;
    if(r->stage>=5)return PN_EMPTY;
    pn_epub_app_t unpublished={0};return pn_epub_app_open_job_step(job,&unpublished);
}
pn_status_t pn_epub_app_open_job_advance(pn_epub_open_job_t *job,pn_epub_app_t *out){
    uint64_t began=pn_profile_time();pn_status_t s=PN_BUSY;
    for(unsigned step=0;step<32u;step++){
        s=pn_epub_app_open_job_step(job,out);if(s!=PN_BUSY)return s;
        uint64_t now=pn_profile_time();if(now>=began && now-began>=8000u)break;
    }
    return s;
}
/* 半屏实时微调叠层：在正文帧下半区叠画控制卡，不分配额外画布。/ Live half-sheet overlay: paint controls on the bottom half of the body frame without extra framebuffers. */
static pn_status_t paint_sheet(app_t *a,pn_frame_t *frame){
    if(!a->ui.impl){pn_text_source_t source=pn_font_builtin_source();pn_status_t s=pn_font_open(&a->ui,a->pool,&source,28);if(s!=PN_OK)return s;}
    int original=a->ui.pixels;pn_status_t status=pn_font_size(&a->ui,28);
    if(status==PN_OK)status=a->sheet_paint(a->sheet_ctx,&a->ui,body(a),frame);
    if(a->ui.impl){pn_status_t restored=pn_font_size(&a->ui,original);if(status==PN_OK)status=restored;}
    return status;
}
/* 字体事务直接画最终目标页，使用候选正文字体；不递归推屏。/ Font transactions paint their final destination with the candidate body font, without recursive presentation. */
static pn_status_t paint_font_view(app_t *a,pn_frame_t *frame){
    pn_status_t status=ensure_body(a,a->style.pixels);
    if(status==PN_OK && !a->ui.impl){pn_text_source_t source=pn_font_builtin_source();status=pn_font_open(&a->ui,a->pool,&source,36);}
    int original=a->ui.pixels;if(status==PN_OK)status=pn_font_size(&a->ui,36);
    pn_w_font_scope_t scope={0};if(status==PN_OK)status=pn_w_font_scope_begin(&scope,a->pool,body(a));
    if(status==PN_OK)status=a->font_view(a->font_view_ctx,&a->ui,body(a),frame);
    pn_w_font_scope_end(&scope);
    if(a->ui.impl){pn_status_t restored=pn_font_size(&a->ui,original);if(status==PN_OK)status=restored;}
    return status;
}
#include "pn_resume_epub.inc"
static pn_status_t resume_layout(app_t *a){
    if(!a->persistent || a->index_generation==a->token.generation)return PN_OK;
    // 新键失败时不得继续使用上一字体/布局的身份。/ A failed new key must never retain the previous font/layout identity.
    pn_resume_close(&a->resume);a->resume_bound=false;a->resume_key_valid=false;
    pn_epub_reader_index(&a->reader,NULL);pn_page_index_close(&a->page_index);a->index_attempted=false;a->build_flushed=0;a->build_flushing=a->build_failed=a->build_complete=a->build_metrics=false;
    pn_text_source_t source=a->font_source;pn_book_id_t key;pn_status_t s=PN_OK;
    if(font_set(a))s=pn_font_set_source(font_set(a),&source);
    // 0x101u 对应含脚注链接事件(PNSM v3/v4)与上标缩放的 EPUB 排版代次，避免复用旧版页表/续读包导致 source_order 错位。
    // 0x101u marks the EPUB layout generation with footnote link events (PNSM v3/v4) and superscript scaling so stale pre-footnote page indexes/resume packets cannot mismatch source_order.
    pn_style_t effective=a->style;pn_style_fonts_effective(&a->special_fonts,&effective);
    if(s==PN_OK)s=pn_page_index_key_known(&a->book,&effective,&source,chain(a),0x101u,a->verify_font?&a->font_expected:NULL,&key);
    if(s==PN_OK){a->resume_key=key;a->resume_key_valid=true;}
    if(s==PN_CANCELLED || s==PN_STALE_MEDIA)return s;
    a->index_generation=a->token.generation;return PN_OK;
}
/// 续读包未命中或显式索引工作才绑定页表；绑定时沿原完整读回与摘要校验。/ Bind page indexes only after a resume miss or explicit index work, retaining full readback/digest validation at binding.
static pn_status_t index_layout(app_t *a){
    pn_status_t s=resume_layout(a);if(s!=PN_OK || !a->persistent || !a->resume_key_valid || a->index_attempted)return s;
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.index-bind");
    s=pn_page_index_open(&a->page_index,a->pool,&a->state,&a->state_lease,a->state_directory,&a->book,&a->resume_key);
    if(s==PN_OK && pn_page_index_tf_directory())s=pn_page_index_use_tf(&a->page_index,a->media,&a->book_lease,pn_page_index_tf_directory());
    pn_profile_end(&span,s);
    if(s==PN_CANCELLED || s==PN_STALE_MEDIA){a->index_generation=0;return s;}
    a->index_attempted=true;if(s==PN_OK)pn_epub_reader_index(&a->reader,&a->page_index);return PN_OK;
}
pn_status_t pn_epub_app_prepare_resume_unshown(pn_epub_app_t *app){
    app_t *a=app?app->impl:NULL;if(!a)return PN_INVALID;
    if(a->has_visible || !a->has_restore || a->unshown_layout || a->resume_open_probed || a->suspended || a->style_preview || a->font_preview || a->font_pending || a->style_pending || a->global_pending || a->body_layer.paint || a->display.active>=0 || a->display.queued>=0 || a->pool->speculative)return PN_EMPTY;
    pn_status_t s=resume_layout(a);if(s!=PN_OK)return s;
    pn_epub_reader_receipt_t receipt;s=resume_prepare(a,PN_READ_JUMP,&receipt);
    if(s==PN_OK){a->unshown_layout=true;a->unshown_resume=true;}
    else if(s==PN_EMPTY)a->resume_open_probed=true;
    return s;
}
/// 同步底部「返回跳转前位置」独立保留高度；仅当正文可用高度变化时才重排，避免无底栏模式下返回条遮挡正文。
/// Sync reserved bottom height for the return-to-origin strip; reflows only when body height actually changes so prose is never covered.
static bool sync_return_bar(app_t *a,bool want){
    if(!a)return false;
    int before_h=a->layout.height,before_w=a->layout.width;
    pn_status_bar_set_return_bar(want);
    pn_layout_t next=layout(&a->style);
    if((next.height==before_h && next.width==before_w))return false;
    a->layout=next;a->chrome_top=pn_style_body_top(&a->style);
    if(pn_epub_reader_reflow(&a->reader,&a->layout)==PN_OK){
        a->token.generation++;
        (void)pn_display_set_token(&a->display,a->token);
    }
    pn_page_bitmap_invalidate(&a->bitmap);
    a->first_paint.ready=false;a->resume_good=false;a->resume_pixels_ready=false;a->force_full=true;
    return true;
}
static pn_status_t navigate(pn_epub_app_t *app,pn_reader_action_t action,const pn_epub_location_t *jump,uint64_t now,pn_reader_present_fn present,void *ctx,bool yielding){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present || action<PN_APP_OPEN || action>PN_APP_BEGINNING)return PN_INVALID;
    app_t *a=app->impl;a->last_confirmed=false;
    bool restored_candidate=a->unshown_layout && a->unshown_resume && action==PN_APP_OPEN && !jump;
    bool probed=a->resume_open_probed && action==PN_APP_OPEN && !jump;
    a->resume_pixels_ready=restored_candidate;a->unshown_resume=false;a->resume_open_probed=false;
    bool continuing=a->next_continuing && yielding && action==PN_APP_NEXT && !jump;
    a->next_continuing=false;
    if(a->lost)return PN_STALE_MEDIA;
    if(a->suspended)return PN_BUSY;
    if(now<a->last_now)return PN_INVALID;
    a->last_now=now;
    if(action==PN_APP_SMALLER || action==PN_APP_LARGER){pn_style_t style=a->style;int pixels=style.pixels+(action==PN_APP_SMALLER?-2:2);if(pixels<28 || pixels>PN_STYLE_BODY_MAX_PIXELS)return PN_EMPTY;style.pixels=(uint16_t)pixels;return pn_epub_app_style_apply(app,&style,now,present,ctx);}
    // 新页隐藏普通跳转返回提示；脚注或摘录预览期间保留最初正文返回点，允许前后翻页查看上下文而不覆盖原进度。
    // Hide normal jump return hints on page turns; during footnote/highlight preview, keep the locked original reading point across context page turns.
    bool dismiss_return=!jump && (action==PN_APP_BEGINNING || (!a->footnote_origin && !a->highlight_preview && (action==PN_APP_NEXT || action==PN_APP_PREVIOUS)));
    bool prev_return_bar=pn_status_bar_return_bar();
    bool want_return_bar=!a->draft_render && !a->font_view && (a->has_bookmark_origin || a->bookmark_navigation) && !a->bookmark_returning && !dismiss_return;
    bool return_resized=sync_return_bar(a,want_return_bar);
    // 普通翻页复用页脚face与有界字形，图片路径仍可主动释放。/ Reuse the footer face and bounded glyphs on text turns; images may still release it.
    pn_status_t status=scratch(a);if(status!=PN_OK){if(return_resized)(void)sync_return_bar(a,prev_return_bar);return status;}
    toc_prepare_for_headings(a);
    pn_read_intent_t intent=jump?PN_READ_JUMP:action==PN_APP_NEXT?PN_READ_NEXT:action==PN_APP_PREVIOUS?PN_READ_PREVIOUS:action==PN_APP_BEGINNING?PN_READ_FIRST:a->has_visible?PN_READ_CURRENT:a->has_restore?PN_READ_JUMP:PN_READ_FIRST;
    pn_epub_reader_receipt_t receipt;bool prepared=false;
    if(a->unshown_layout){
        prepared=pn_epub_reader_prepared(&a->reader,&receipt)==PN_OK;
        if(prepared && (return_resized || action!=PN_APP_OPEN || jump || a->font_view || receipt.intent!=intent)){
            (void)pn_epub_reader_complete(&a->reader,&receipt,false,now);prepared=false;
        }
        a->unshown_layout=false;
    }
    if(!prepared){restored_candidate=false;a->resume_pixels_ready=false;}
    status=resume_layout(a);
    if(status!=PN_OK){if(prepared)(void)pn_epub_reader_complete(&a->reader,&receipt,false,now);if(return_resized)(void)sync_return_bar(a,prev_return_bar);return status;}
    if(prepared){
        status=restored_candidate?PN_OK:index_layout(a);if(status==PN_OK)status=pn_zip_validate(&a->zip);
        if(status!=PN_OK)(void)pn_epub_reader_complete(&a->reader,&receipt,false,now);
    }else{
        // 首次查包失败后接续同一解析任务；新页、其他动作、取消或错误重新允许探测。/ After the first packet miss continue the same parser; a new page, another action, cancellation or error permits a fresh probe.
        status=(!return_resized && !probed && !continuing && !jump && action!=PN_APP_BEGINNING)?resume_prepare(a,intent,&receipt):PN_EMPTY;
        if(status==PN_EMPTY){
            // NEXT直接接续已确认锚点，尚在预排也无需读入整张可选页表；回翻仍保留定位索引。/ NEXT continues the confirmed anchor even while prefetch is unfinished, without loading an optional whole-page index; reverse navigation retains index lookup.
            bool neighbor=(intent==PN_READ_NEXT && a->has_visible) || (intent==PN_READ_PREVIOUS && pn_epub_reader_previous_ready(&a->reader));
            status=neighbor?PN_OK:index_layout(a);
            if(status==PN_OK)status=yielding?pn_epub_reader_prepare_step(&a->reader,intent,intent==PN_READ_JUMP?(jump?jump:&a->restored.location):NULL,&receipt):pn_epub_reader_prepare(&a->reader,intent,intent==PN_READ_JUMP?(jump?jump:&a->restored.location):NULL,&receipt);
            a->next_continuing=yielding && intent==PN_READ_NEXT && status==PN_BUSY;
        }
    }
    if(status!=PN_OK){if(return_resized && status!=PN_BUSY)(void)sync_return_bar(a,prev_return_bar);return status;}
    pn_draw_lease_t lease={0};pn_frame_t *frame=NULL;
    if(status==PN_OK)status=pn_display_begin_draw(&a->display,a->token,&lease,&frame);
    if(status==PN_OK){snprintf(a->footer_path,sizeof a->footer_path,"%s",receipt.anchor.begin.path);pn_status_bar_prefs_t bar=pn_status_bar_active();
        a->chapter_basis=epub_section_basis(a,receipt.intent==PN_READ_NEXT);
        if(!a->style.hide_bars && !a->draft_render && (bar.enabled || a->style.footer_title_mode==1)){
            size_t spine;if(pn_epub_spine_find(&a->epub,a->footer_path,&spine)==PN_OK)(void)epub_chapter_label(a,spine);
        }
        bool returning=a->bookmark_returning;a->bookmark_returning=returning || dismiss_return;status=a->font_view?paint_font_view(a,frame):paint(a,frame,&receipt);a->bookmark_returning=returning;}
    if(status==PN_OK && !a->font_view && a->body_layer.paint)status=a->body_layer.paint(a->body_layer.ctx,frame);
    if(status==PN_OK && !a->font_view && a->sheet_paint)status=paint_sheet(a,frame);
    bool turn=intent==PN_READ_NEXT || intent==PN_READ_PREVIOUS;
    pn_refresh_t profile=a->sheet_paint?PN_REFRESH_GL16:pn_refresh_policy_next(&a->refresh,!a->has_visible || a->force_full,turn);
    if(status==PN_OK)status=pn_display_publish(&a->display,&lease,receipt.ticket,profile);
    if(status!=PN_OK){if(lease.ticket)(void)pn_display_discard(&a->display,&lease);(void)pn_epub_reader_complete(&a->reader,&receipt,false,now);if(return_resized)(void)sync_return_bar(a,prev_return_bar);a->force_full=true;return status;}
    pn_display_job_t job;status=pn_display_start(&a->display,&job);if(status!=PN_OK){(void)pn_epub_reader_complete(&a->reader,&receipt,false,now);if(return_resized)(void)sync_return_bar(a,prev_return_bar);a->force_full=true;return status;}
    pn_status_t shown=present(ctx,job.frame,job.profile),displayed=pn_display_complete(&a->display,&job,shown==PN_OK);
    if(!a->font_view && !a->sheet_paint && a->body_layer.complete)a->body_layer.complete(a->body_layer.ctx,job.frame,shown==PN_OK && displayed==PN_OK);
    bool success=shown==PN_OK && displayed==PN_OK;pn_status_t committed=pn_epub_reader_complete(&a->reader,&receipt,success,now);
    if(success && a->last_confirmed && a->chapter_basis>=0 && a->numbering.first_resolved &&
       chapter_slot(pn_status_bar_active(),PN_SBAR_SLOT_CHAPTER_PAGES)){
        const pn_xhtml_position_t *first=&a->numbering.first_position;
        pn_epub_reader_set_reverse_origin(&a->reader,receipt.anchor.begin.path,first->element?first:NULL,a->numbering.first);
    }
    if(!success || !a->last_confirmed || a->sheet_paint){if(!success && return_resized)(void)sync_return_bar(a,prev_return_bar);a->force_full=true;}else{a->force_full=false;a->font_recovery_pending=false;a->has_restore=false;a->resume_dirty=a->resume_next_dirty=true;if(dismiss_return){a->has_bookmark_origin=false;a->footnote_origin=false;}pn_refresh_policy_commit(&a->refresh,profile,turn);}
    return shown!=PN_OK?shown:displayed!=PN_OK?displayed:committed;
}
static pn_status_t jump_section_start(pn_epub_app_t *,const pn_epub_location_t *,uint64_t,pn_reader_present_fn,void *);
static pn_status_t step_action(pn_epub_app_t *app,pn_reader_action_t action,uint64_t now,pn_reader_present_fn present,void *ctx,bool yielding){
    if(action!=PN_APP_PREV_CHAPTER && action!=PN_APP_NEXT_CHAPTER)
        return navigate(app,action,NULL,now,present,ctx,yielding);
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;
    a->last_confirmed=false;
    if(!present || now<a->last_now)return PN_INVALID;
    if(a->lost)return PN_STALE_MEDIA;
    if(a->suspended)return PN_BUSY;
    if(!a->has_visible)return PN_EMPTY;
    pn_epub_location_t at;
    pn_status_t status=pn_epub_reader_adjacent_chapter(&a->reader,action==PN_APP_NEXT_CHAPTER,&at);
    return status==PN_OK?jump_section_start(app,&at,now,present,ctx):status;
}
pn_status_t pn_epub_app_step(pn_epub_app_t *app,pn_reader_action_t action,uint64_t now,pn_reader_present_fn present,void *ctx){return step_action(app,action,now,present,ctx,false);}
pn_status_t pn_epub_app_step_yield(pn_epub_app_t *app,pn_reader_action_t action,uint64_t now,pn_reader_present_fn present,void *ctx){return step_action(app,action,now,present,ctx,true);}
/// 此字形入口跳过图片节点；图片在正常空闲的整页预绘中处理。/ This glyph entry skips image nodes, which normal-idle full-page prerender handles separately.
static pn_status_t warm_glyph(void *ctx,const pn_epub_page_node_t *n){app_t *a=ctx;if(n->image_index!=UINT_MAX || n->codepoint==9 || n->codepoint==10)return PN_EMPTY;pn_status_t s=font_size(a,n->metrics.pixels);pn_font_choice_t choice;if(s==PN_OK)s=pn_style_fonts_choose(&a->special_fonts,text_role(a,&n->style),chain(a),text_face(a,&n->style),n->codepoint,&choice);if(s!=PN_OK)return s;return choice.ignored?PN_EMPTY:pn_font_warm(choice.font,choice.codepoint,n->x_64);}
typedef struct {app_t *app;const pn_epub_page_t *page;size_t budget;bool prepared,images;} bitmap_work_t; ///< 仅回调期借用邻页 / Neighbor borrowing lasts only for a callback
/// 一个字形是可保留的最小绘制单元；仍在前后检查输入，介质/字体验证不屏蔽。
/// One glyph is the smallest retained painting unit; check input before/after it without suppressing media/font validation.
static pn_status_t bitmap_paint(void *ctx,pn_frame_t *frame,size_t first,size_t count,unsigned *missing){
    bitmap_work_t *work=ctx;app_t *a=work->app;if(count!=1)return PN_INVALID;
    if(!first && !a->bitmap.pending)paint_guides(a,frame,work->page);
    const pn_epub_page_node_t *node=&work->page->nodes[first];
    if(node->image_index!=UINT_MAX){
        pn_frame_t viewport=pn_flow_view(frame,&a->style);pn_image_rect_t rect;
        pn_profile_span_t timing;pn_profile_begin(&timing,a->pool,"epub.bitmap.image");
        pn_status_t s=paint_image_node(a,work->page,node,&viewport,false,&rect);pn_profile_end(&timing,s);
        // 保留原占位图和页脚，避免前台再次解码同一超限图片。 / Keep the normal placeholder and footer instead of decoding the same rejected image twice.
        if(s==PN_LIMIT || s==PN_UNSUPPORTED || s==PN_CORRUPT){
            missing_image(&viewport,rect);a->bitmap_missing_images++;a->bitmap_image_error=s;return PN_OK;
        }
        return s;
    }
    pn_cancel_scope_t atomic;pn_cancel_enter(&atomic,NULL,NULL);
    pn_status_t s=font_size(a,a->bitmap_last_pixels);
    pn_frame_t viewport=pn_flow_view(frame,&a->style);
    if(s==PN_OK)s=paint_text_node(a,&viewport,work->page,first,missing,work->prepared);
    if(s==PN_OK)a->bitmap_last_pixels=body(a)->pixels;
    pn_cancel_leave(&atomic);return s;
}
static pn_status_t bitmap_advance(app_t *a,const pn_epub_page_t *page,size_t budget,bool prepared){
    bitmap_work_t work={.app=a,.page=page,.prepared=prepared};pn_status_t s=PN_EMPTY;
    for(size_t n=0;n<budget && a->bitmap.working;n++){
        s=pn_page_bitmap_step(&a->bitmap,bitmap_paint,&work,1);
        if(s==PN_BUSY && a->bitmap.pending)return PN_OK;
        if(s!=PN_OK)break;
    }
    return s;
}
/// NEXT已接管同一完整排版页后，只补齐缓存后缀；整页完成前不复制，不新增画布。
/// Once NEXT owns the same complete layout, finish only its cached suffix; copy only a complete page without another canvas.
static pn_status_t bitmap_finish(app_t *a){
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.bitmap.finish");pn_status_t s=PN_OK;
    while(a->bitmap.working && s==PN_OK)s=bitmap_advance(a,&a->page,64,false);
    if(s==PN_OK && !a->bitmap.ready)s=PN_EMPTY;
    pn_profile_end(&span,s);return s;
}
static pn_status_t bitmap_visit(void *ctx,const pn_epub_page_t *page,const pn_epub_reader_anchor_t *anchor,pn_job_token_t token){
    bitmap_work_t *work=ctx;app_t *a=work->app;if(!a->bitmap.enabled)return PN_EMPTY;
    // 扫描期只画混排页中连续的文字，遇图留下游标给普通空闲或 NEXT。 / During scanning, paint text up to the next image and leave the cursor for idle or NEXT.
    if(page->image_count && !work->images){
        if(!bitmap_key(a,token,anchor))pn_page_bitmap_invalidate(&a->bitmap);
        if(a->bitmap.ready)return PN_EMPTY;
        size_t cursor=a->bitmap.cursor,count=0;
        while(count<work->budget && cursor+count<page->count && page->nodes[cursor+count].image_index==UINT_MAX)count++;
        if(!count)return PN_BUSY;
        work->budget=count;
    }
    if(page->image_count && a->bitmap_image_failed && bitmap_key(a,token,anchor))return PN_EMPTY;
    if(!bitmap_key(a,token,anchor) || (!a->bitmap.working && !a->bitmap.ready)){
        pn_status_t s=pn_page_bitmap_begin(&a->bitmap,page->count);if(s!=PN_OK)return s;
        if(a->style.background){pn_cache_pin(&a->bitmap.owner);s=pn_paper_draw_style(&a->paper,&a->style,&a->bitmap.frame);pn_cache_unpin(&a->bitmap.owner);if(s!=PN_OK){pn_page_bitmap_invalidate(&a->bitmap);return s;}}
        a->bitmap_events=page->chapter_events;a->bitmap_end_order=page->has_next?page->next_order:page->chapter_events;
        a->bitmap_token=token;a->bitmap_anchor=*anchor;a->bitmap_last_pixels=a->style.pixels;a->bitmap_image_failed=false;a->bitmap_missing_images=0;
    }
    if(a->bitmap.ready)return PN_EMPTY;
    work->page=page;int pixels=body(a)->impl?body(a)->pixels:a->style.pixels;
    pn_cache_class_t kind=a->pool->speculative_kind;pn_cache_speculate(a->pool,true);a->pool->speculative_kind=PN_CACHE_NEIGHBOR;
    pn_status_t s=bitmap_advance(a,page,work->budget,true);
    if(page->image_count && s!=PN_OK && s!=PN_CANCELLED)a->bitmap_image_failed=true;
    if(body(a)->impl && body(a)->pixels!=pixels){pn_status_t restored=font_size(a,pixels);if(s==PN_OK && restored!=PN_OK){pn_page_bitmap_invalidate(&a->bitmap);s=restored;}}
    a->pool->speculative_kind=kind;pn_cache_speculate(a->pool,false);return s;
}
static pn_status_t bitmap_prepare(app_t *a,size_t budget,bool images){
    bitmap_work_t work={.app=a,.budget=budget,.images=images};pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.bitmap.step");pn_status_t s=pn_epub_reader_visit_next(&a->reader,bitmap_visit,&work);pn_profile_end(&span,s);
    if(s==PN_EMPTY && a->bitmap.working)pn_page_bitmap_invalidate(&a->bitmap);
    if(s==PN_NO_MEMORY){pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,true);return PN_EMPTY;}return s;
}
pn_status_t pn_epub_app_prerender(pn_epub_app_t *app,bool enable){if(!app || !app->impl)return PN_INVALID;resume_abort_retry(app->impl);pn_page_bitmap_enable(&((app_t *)app->impl)->bitmap,enable);return PN_OK;}
pn_status_t pn_epub_app_trim_bitmap(pn_epub_app_t *app){if(!app || !app->impl)return PN_INVALID;app_t *a=app->impl;resume_abort_retry(a);bool enabled=a->bitmap.enabled;pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,enabled);return PN_OK;}
pn_page_bitmap_stats_t pn_epub_app_prerender_stats(const pn_epub_app_t *app){return pn_page_bitmap_stats(app && app->impl?&((app_t *)app->impl)->bitmap:NULL);}
bool pn_epub_app_prefetch_pending(const pn_epub_app_t *app){const app_t *a=app?app->impl:NULL;return a && bitmap_allowed(a) && (pn_epub_reader_next_pending(&a->reader) || pn_epub_app_warm_pending(app));}
bool pn_epub_app_warm_pending(const pn_epub_app_t *app){
    const app_t *a=app?app->impl:NULL;return a && bitmap_allowed(a) && (a->bitmap.working || (!a->bitmap.ready && (pn_epub_reader_warm_pending(&a->reader) || (a->bitmap.enabled && !a->bitmap_image_failed && pn_epub_reader_next_has_images(&a->reader)))));
}
/// 面板扫描期间的一小步：先为待确认页排下一页，再每次预热8个字形；不呈现、不改提交状态，失败只停止重叠。
/// One small step during a panel scan: lay out the page after the pending one, then warm 8 glyphs per call; never presents or changes committed state, and failures only stop overlapping.
pn_status_t pn_epub_app_overlap(pn_epub_app_t *app){
    app_t *a=app?app->impl:NULL;
    if(a && pn_resume_pending(&a->resume))return PN_EMPTY;
    if(!a || a->suspended || a->lost || a->style_preview || a->style_pending || a->font_preview || a->font_pending || a->font_view)return PN_EMPTY;
    if(a->bitmap.frame.pixels && !pn_epub_reader_next_ready(&a->reader)){bool enabled=a->bitmap.enabled;pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,enabled);}
    pn_status_t status=pn_epub_reader_prefetch(&a->reader);if(status==PN_BUSY)return PN_OK;if(status!=PN_OK && status!=PN_EMPTY)return PN_EMPTY;
    pn_status_t painted=bitmap_prepare(a,8,false);if(painted==PN_OK)return PN_OK;if(painted!=PN_EMPTY || a->bitmap.ready || !pn_epub_reader_warm_pending(&a->reader))return status==PN_OK?PN_OK:PN_EMPTY;
    int pixels=body(a)->pixels;pn_cache_class_t kind=a->pool->speculative_kind;pn_cache_speculate(a->pool,true);a->pool->speculative_kind=PN_CACHE_GLYPH;
    pn_status_t warmed=pn_epub_reader_warm_next(&a->reader,warm_glyph,a,8);if(body(a)->impl && body(a)->pixels!=pixels)(void)font_size(a,pixels);
    a->pool->speculative_kind=kind;pn_cache_speculate(a->pool,false);return warmed==PN_OK?PN_OK:PN_EMPTY;
}
/// 邻页/字形就绪后才推进可选落盘；BUSY让空闲调度继续，扫描重叠入口不调用。/ Persist only after neighbor/glyph work; BUSY requests another idle tick, never a scan-overlap call.
static pn_status_t index_idle(app_t *a,pn_status_t status){
    if(status!=PN_EMPTY)return status;
    pn_status_t stored=pn_page_index_flush(&a->page_index,false);
    return stored==PN_CANCELLED?stored:(stored==PN_BUSY || stored==PN_OK)?PN_OK:PN_EMPTY;
}
pn_status_t pn_epub_app_prefetch(pn_epub_app_t *app){
    if(!app || !app->impl)return PN_EMPTY;
    app_t *a=app->impl;if(pn_resume_pending(&a->resume))return PN_EMPTY;if(a->suspended || a->lost || a->style_preview || a->style_pending || a->font_preview || a->font_pending || a->font_view || pn_xhtml_cache_pending(&a->epub))return PN_BUSY;
    if(a->bitmap.frame.pixels && !pn_epub_reader_next_ready(&a->reader)){bool enabled=a->bitmap.enabled;pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,enabled);}
    pn_status_t status=pn_epub_reader_prefetch(&a->reader);if(status==PN_BUSY)return PN_OK;
    // 空闲每步16节点，缩短位图就绪所需轮数；扫描期仍为8，不增加扫描争用。/ Process 16 nodes per idle step to finish sooner; scan-time steps remain 8 to preserve scan contention limits.
    if(status==PN_OK || status==PN_EMPTY){pn_status_t painted=bitmap_prepare(a,16,true);if(painted==PN_OK)return PN_OK;if(painted!=PN_EMPTY)return painted;if(a->bitmap.ready)return index_idle(a,status);}
    if(status==PN_OK || status==PN_EMPTY){pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.glyph-warm");int pixels=body(a)->pixels;pn_cache_class_t kind=a->pool->speculative_kind;pn_cache_speculate(a->pool,true);a->pool->speculative_kind=PN_CACHE_GLYPH;
        pn_status_t warmed=pn_epub_reader_warm_next(&a->reader,warm_glyph,a,24);if(body(a)->impl && body(a)->pixels!=pixels)(void)font_size(a,pixels);
        a->pool->speculative_kind=kind;pn_cache_speculate(a->pool,false);pn_profile_end(&span,warmed);if(warmed!=PN_OK && warmed!=PN_EMPTY && warmed!=PN_NO_MEMORY)return warmed;}
    return pn_epub_reader_warm_pending(&a->reader)?status:index_idle(a,status);
}
pn_status_t pn_epub_app_jump(pn_epub_app_t *app,const pn_epub_location_t *jump,uint64_t now,pn_reader_present_fn present,void *ctx){if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;if(!jump)return PN_INVALID;return navigate(app,PN_APP_OPEN,jump,now,present,ctx,false);}
pn_status_t pn_epub_app_tick(pn_epub_app_t *app,uint64_t now){if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;
    a->last_now=now;return a->persistent?pn_epub_save_tick(&a->save,now):PN_OK;}
pn_status_t pn_epub_app_recent_idle(pn_epub_app_t *app,uint64_t now){
    if(!app || !app->impl)return PN_EMPTY;
    app_t *a=app->impl;if(!a->recent_pending || a->suspended || a->lost || !a->has_visible || a->force_full || a->font_preview || a->style_preview || now<a->last_now || now<a->recent_due)return PN_EMPTY;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    s=recent(a);if(s!=PN_OK)a->recent_due=now>UINT64_MAX-1000?UINT64_MAX:now+1000;return s;
}
static pn_status_t bootstrap_step(app_t *a,bool parked){
    if(!pn_page_index_tf_directory())return PN_EMPTY;
    if(pn_bootstrap_pending(&a->bootstrap)){
        uint64_t began=pn_profile_time();unsigned steps=0;pn_status_t s;
        do{s=pn_bootstrap_step(&a->bootstrap);}while(s==PN_BUSY && ++steps<32u && pn_profile_time()-began<8000u);
        // 已开始事务的EMPTY是配额/容量拒绝，停止本轮，避免安静期反复遍历/写入。/ EMPTY from an active transaction is quota/capacity refusal: stop this round rather than repeatedly scanning/writing at idle.
        if(s==PN_CANCELLED || s==PN_NO_MEMORY)a->bootstrap_dirty=true;
        return s;
    }
    // 冻结会话不预排未来页，先保存低成本已验证结构；已开始的帧事务仍先收口。/ Frozen sessions prioritize cheap verified structures over new page writes, while finishing already-started frame transactions first.
    if(a->bootstrap_dirty && !a->verify_book && !pn_resume_pending(&a->resume) && (parked || (!a->resume_dirty && !pn_epub_app_prefetch_pending(&(pn_epub_app_t){a})))){
        pn_status_t s=pn_bootstrap_begin(&a->bootstrap,a->pool,a->media,&a->book_lease,&a->state,&a->state_lease,&a->book_source,&a->book,pn_page_index_tf_directory(),a->state_directory,&a->zip,&a->epub);
        pn_profile_observe(a->pool,"bootstrap.begin",s,0,NULL);
        // EMPTY/BUSY/OOM仅是临时准入拒绝，不能永久丢掉待生成标记。/ EMPTY/BUSY/OOM are temporary admission refusals, never grounds to lose generation intent permanently.
        if(s==PN_OK || s==PN_LIMIT || s==PN_UNSUPPORTED || s==PN_INVALID || s==PN_CORRUPT)a->bootstrap_dirty=false;
        return s==PN_OK?PN_BUSY:s;
    }
    return PN_EMPTY;
}
bool pn_epub_app_bootstrap_checkpoint_pending(const pn_epub_app_t *app){
    const app_t *a=app?app->impl:NULL;
    return a && pn_page_index_tf_directory() && a->suspended && a->persistent && a->has_visible && !a->lost && !a->force_full && !a->style_preview && !a->font_preview && !a->pool->speculative && (pn_bootstrap_pending(&a->bootstrap) || (a->bootstrap_dirty && !a->verify_book && !pn_resume_pending(&a->resume)));
}
void pn_epub_app_bootstrap_checkpoint_cancel(pn_epub_app_t *app){
    app_t *a=app?app->impl:NULL;if(a && pn_bootstrap_pending(&a->bootstrap)){pn_bootstrap_abort(&a->bootstrap);a->bootstrap_dirty=true;}
}
pn_status_t pn_epub_app_bootstrap_checkpoint_step(pn_epub_app_t *app){
    if(!pn_epub_app_bootstrap_checkpoint_pending(app))return PN_EMPTY;
    return bootstrap_step(app->impl,true);
}
pn_status_t pn_epub_app_cache_idle(pn_epub_app_t *app,uint64_t now){
    if(!app || !app->impl)return PN_EMPTY;
    app_t *a=app->impl;if(a->lost || a->suspended || a->pool->speculative || !a->has_visible || a->force_full || a->style_preview || a->font_preview || !a->persistent || now<a->last_now)return PN_EMPTY;
    if(pn_source_blocks_dirty(&a->blocks)){
        pn_status_t stored=pn_source_blocks_store(&a->blocks,&a->state,&a->state_lease,pn_page_index_tf_directory(),a->state_directory);
        if(stored==PN_OK || stored==PN_BUSY || stored==PN_CANCELLED || stored==PN_STALE_MEDIA)return stored;
    }
    if(pn_semantic_file_pending(&a->semantic_file))return pn_semantic_file_step(&a->semantic_file);
    pn_status_t boot=bootstrap_step(a,false);
    if(boot!=PN_EMPTY)return boot;
    if(!a->epub.semantic_store)return PN_EMPTY;
    // 扫描期间可能仍在借用备用模型，空闲时重试已显示章的无IO提升。/ A scan may still borrow the alternate model; retry the displayed chapter's IO-free promotion when idle.
    (void)pn_xhtml_cache_select(&a->epub,a->visible.location.path,a->salt);
    if(!pn_xhtml_cache_pending(&a->epub)){if(now<a->semantic_due)return PN_EMPTY;a->semantic_due=now>UINT64_MAX-5000?UINT64_MAX:now+5000;}
    pn_status_t s=pn_xhtml_cache_flush_step(&a->epub,a->visible.location.path,NULL);
    if(s==PN_EMPTY)s=pn_xhtml_cache_flush_neighbor_step(&a->epub,a->visible.location.path,NULL);
    return s==PN_OK && pn_semantic_file_pending(&a->semantic_file)?PN_BUSY:s;
}
void pn_epub_app_cache_activity(pn_epub_app_t *app,uint64_t now){
    if(!app || !app->impl)return;
    app_t *a=app->impl;if(now<a->last_now)return;cache_abort(a);a->semantic_due=now>UINT64_MAX-1500?UINT64_MAX:now+1500;
}
bool pn_epub_app_cache_pending(const pn_epub_app_t *app){if(!app || !app->impl)return false;const app_t *a=app->impl;return pn_source_blocks_pending(&a->blocks) || pn_bootstrap_pending(&a->bootstrap) || pn_semantic_file_pending(&a->semantic_file) || pn_xhtml_cache_pending(&a->epub);}
bool pn_epub_app_bootstrap_pending(const pn_epub_app_t *app){
    const app_t *a=app?app->impl:NULL;
    return a && pn_page_index_tf_directory() && (pn_bootstrap_pending(&a->bootstrap) || (a->persistent && a->has_visible && !a->lost && !a->suspended && !a->force_full && !a->style_preview && !a->font_preview && !a->pool->speculative && a->bootstrap_dirty && !a->verify_book && !a->resume_dirty && !pn_resume_pending(&a->resume) && !pn_epub_app_prefetch_pending(app)));
}
pn_status_t pn_epub_app_progress(const pn_epub_app_t *app,pn_epub_progress_t *out){if(!app || !app->impl || !out)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;*out=a->visible;return PN_OK;}
bool pn_epub_app_last_confirmed(const pn_epub_app_t *app){return app && app->impl && ((app_t *)app->impl)->last_confirmed;}
pn_status_t pn_epub_app_suspend(pn_epub_app_t *app,uint64_t now){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;pn_epub_reader_prefetch_abort(&a->reader);
    if(a->lost)return PN_STALE_MEDIA;
    if(!a->has_visible || a->force_full || a->style_preview || a->font_preview || a->font_pending || a->global_pending || a->style_pending)return PN_BUSY;
    pn_status_t status=pn_zip_validate(&a->zip);if(status!=PN_OK)return status;
    cache_abort(a);
    // 首页可直接合并已确认条目；近期日志在首显后提交，释放/关闭仍强制保存；摘录预览态不覆盖原进度记录。
    // Home can merge the confirmed item directly; commit recents after first display, with mandatory saving before release/close; highlight preview preserves original recents.
    if(a->persistent && (!a->highlight_preview || a->recent_basis!=PN_RECENT_UNKNOWN_PROGRESS))a->recent_pending=true;
    // 页码索引只是可重建缓存，不再挡在离开阅读后的首显之前；由调用者空闲写出，关闭仍强制写出。
    // The page index is a rebuildable cache and no longer precedes the first display after leaving the reader; callers write it when idle and close still forces it.
    if(status==PN_OK){pn_status_bar_set_return_bar(false);pn_status_bar_set_book_override(NULL);a->last_now=now;a->suspended=true;}return status;
}
bool pn_epub_app_deferred_pending(const pn_epub_app_t *app){if(!app || !app->impl)return false;const app_t *a=app->impl;return (a->persistent && (a->save.dirty || a->recent_pending || pn_source_blocks_dirty(&a->blocks))) || pn_page_index_pending(&a->page_index);}
pn_status_t pn_epub_app_deferred_flush(pn_epub_app_t *app){
    if(!pn_epub_app_deferred_pending(app))return PN_EMPTY;
    app_t *a=app->impl;
    pn_status_t cancelled=pn_cancel_checkpoint();if(cancelled!=PN_OK)return cancelled;
    // 先进度后索引：进度是用户数据，索引可重建。/ Progress first, then the index: progress is user data, the index is rebuildable.
    if(a->persistent && a->save.dirty){pn_status_t saved=pn_epub_save_flush(&a->save,a->last_now);if(saved!=PN_OK)return saved;}
    if(a->persistent && a->recent_pending){cancelled=pn_cancel_checkpoint();if(cancelled!=PN_OK)return cancelled;return recent(a);}
    if(pn_source_blocks_dirty(&a->blocks) && !pn_epub_app_resume_checkpoint_pending(app)){
        pn_status_t cached=pn_source_blocks_store(&a->blocks,&a->state,&a->state_lease,pn_page_index_tf_directory(),a->state_directory);
        return cached==PN_CANCELLED?cached:PN_OK;
    }
    if(!pn_page_index_pending(&a->page_index))return PN_OK;
    // 索引可重建；其失败/分步未完不冒充用户进度保存失败。/ Indexes are rebuildable; failed/incomplete persistence never masquerades as failed user-progress saving.
    pn_status_t cached=pn_page_index_flush(&a->page_index,true);return cached==PN_CANCELLED?cached:PN_OK;
}
/// 只更新已确认正文的顶部状态，不翻页、不提交位置或刷新策略计数。/ Update only the confirmed page's status, without navigation, position commits or refresh-policy counts.
pn_status_t pn_epub_app_chapter_tick(pn_epub_app_t *app,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;
    pn_chapter_pages_t *c=&a->numbering;
    if(a->suspended || a->force_full || (!c->pending && !c->refresh))return PN_EMPTY;
    if(c->refresh)return pn_epub_app_status_refresh(app,present,ctx);
    if(c->generation!=a->token.generation || a->lost){c->pending=false;return PN_EMPTY;}
    if(pn_cancel_checkpoint()!=PN_OK)return PN_CANCELLED;
    uint64_t end=0;
    pn_status_t s=PN_OK;
    pn_epub_page_t p={0};
    pn_epub_measure_t measure={a,glyph,image_size,heading_match};
    uint64_t cursor=chapter_cursor(c);
    pn_xhtml_position_t next=c->next;
    pn_page_index_entry_t cached;
    if(cursor==c->visible){end=c->visible_end;next=c->after_visible;}
    else if(pn_page_index_near(&a->page_index,c->section,cursor,false,&cached) && cached.begin==cursor){
        end=cached.flags&1?cached.end:c->end;next=cached.next;
    }else{
        s=pn_epub_page_reserve(&p,a->pool,64,0);
        if(s==PN_OK)s=pn_epub_page_prepare(a->pool,&a->epub,a->footer_path,a->salt,c->next.element?&c->next:NULL,&a->layout,&measure,&p);
        if(s==PN_OK){end=p.has_next?p.next_order:c->end;next=p.next;}
        pn_epub_page_release(&p);
    }
    if(cursor<c->visible && end>c->visible && end!=c->visible_end){
        end=c->visible;next=c->at_visible;
    }
    if(s==PN_CANCELLED)return s;
    if(s!=PN_OK || !chapter_pages_append(c,a->pool,end)){c->pending=false;return s==PN_OK?PN_NO_MEMORY:s;}
    c->next=next;
    if(end<c->end)return PN_BUSY;
    c->pending=false;
    a->chapter_page=chapter_page_at(c,c->visible);
    c->refresh=true;
    return pn_epub_app_status_refresh(app,present,ctx);
}
pn_status_t pn_epub_app_status_refresh(pn_epub_app_t *app,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->suspended || !a->has_visible || !a->ui.impl || a->style.hide_bars)return PN_EMPTY;
    if(a->display.active>=0 || a->display.queued>=0)return PN_BUSY;
    if(a->lost)return PN_STALE_MEDIA;
    pn_status_t status=pn_zip_validate(&a->zip);if(status!=PN_OK)return status;
    pn_w_status_snapshot_t current=pn_w_status_snapshot();
    if(!a->numbering.refresh && current.battery==a->status.battery && current.charging==a->status.charging && !strcmp(current.clock,a->status.clock))return PN_EMPTY;
    // 可选续读包可能借用正文帧，重绘前先撤回；不写进度。/ Revoke a disposable resume writer's frame borrow before repainting; no progress writes.
    resume_abort_retry(a);
    if(a->style.vertical || pn_status_bar_active().enabled){
        if(!a->style.vertical && pn_status_bar_active().position==PN_SBAR_POS_OFF){a->status=current;return PN_EMPTY;}
        int top_in=0,bot_in=0;pn_status_bar_insets(false,&top_in,&bot_in);
        if(!a->style.vertical && a->style.background==PN_READING_BACKGROUND_EXTERNAL){
            if(top_in>0)status=pn_paper_region_style(&a->paper,&a->style,&a->frame,0,top_in);
            if(status==PN_OK && bot_in>0)status=pn_paper_region_style(&a->paper,&a->style,&a->frame,1216-bot_in,bot_in);
        }
        if(status==PN_OK)status=paint_footer(a,&a->frame,visible_at_end(a),0,0,true,true);
    }else{
        status=pn_paper_region_style(&a->paper,&a->style,&a->frame,0,PN_READER_TOP);
        if(status==PN_OK)status=pn_reader_status_text(&a->ui,&a->frame);
    }
    if(status==PN_OK)status=present(ctx,&a->frame,PN_REFRESH_GL16);
    if(status==PN_OK){a->status=current;a->numbering.refresh=false;}
    return status;
}
pn_status_t pn_epub_app_resume(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;
    if(!a->suspended)return PN_BUSY;
    // 退出后的缓存可能借帧或持写租约；恢复前全部让出，保留可重试状态。/ Deferred caches may borrow pixels or hold write leases; yield all of them before resuming, retaining retry state.
    cache_abort(a);
    pn_status_t status=a->lost?PN_STALE_MEDIA:pn_zip_validate(&a->zip);if(status!=PN_OK)return status;
    sync_book_status_bar(a);
    pn_status_bar_prefs_t eff=pn_status_bar_active();
    if(memcmp(&a->applied_status_bar,&eff,sizeof eff)!=0){
        a->suspended=false;
        status=pn_epub_app_relayout_chrome(app,now,present,ctx);
        if(status==PN_OK){a->applied_status_bar=eff;pn_status_bar_set_return_bar(a->has_bookmark_origin);a->force_full=false;a->refresh.turns=0;a->semantic_due=now>UINT64_MAX-1500?UINT64_MAX:now+1500;}
        else{a->suspended=true;pn_status_bar_set_book_override(NULL);}
        return status;
    }
    pn_w_status_snapshot_t current=pn_w_status_snapshot();
    if(!a->style.hide_bars && a->ui.impl && (current.battery!=a->status.battery || current.charging!=a->status.charging || strcmp(current.clock,a->status.clock))){
        if(a->style.vertical || pn_status_bar_active().enabled){if(paint_footer(a,&a->frame,visible_at_end(a),0,0,true,true)==PN_OK)a->status=current;}
        else if(pn_paper_region_style(&a->paper,&a->style,&a->frame,0,PN_READER_TOP)==PN_OK && pn_reader_status_text(&a->ui,&a->frame)==PN_OK)a->status=current;
    }
    status=present(ctx,&a->frame,PN_REFRESH_GC16);a->last_now=now;
    if(status==PN_OK){pn_status_bar_set_return_bar(a->has_bookmark_origin);a->suspended=false;a->force_full=false;a->refresh.turns=0;a->semantic_due=now>UINT64_MAX-1500?UINT64_MAX:now+1500;}
    else pn_status_bar_set_book_override(NULL);
    return status;
}
pn_status_t pn_epub_app_retained_source(const pn_epub_app_t *app,pn_media_t *media,const char *path){
    if(!app || !app->impl || !media || !path)return PN_INVALID;
    const app_t *a=app->impl;if(a->media!=media || strcmp(a->book_path,path))return PN_STALE_JOB;
    return pn_media_validate(media,&a->book_lease);
}
static pn_status_t verify_sources(app_t *a,bool require_ui){
    if(a->lost)return PN_STALE_MEDIA;
    pn_status_t s=pn_source_blocks_partial(&a->blocks)?a->book_source.validate(a->book_source.ctx):pn_text_file_verify_handle(a->pool,&a->book_file);
    if(s==PN_OK && a->has_visible && pn_source_blocks_partial(&a->blocks) && !pn_text_file_immutable(&a->raw_book_source)){
        // 主机不能把设备租约当作外部写排他；热恢复也重核当前页依赖。/ Host leases cannot exclude external writers; retained pages recheck their dependencies too.
        pn_epub_reader_anchor_t anchor;s=source_structure(a);
        if(s==PN_OK)s=pn_epub_reader_visible(&a->reader,&anchor);
        if(s==PN_OK)s=source_resume(a,&anchor);
    }
    if(s==PN_OK && a->font_live.impl)s=pn_font_set_verify_retained(&a->font_live);
    else if(s==PN_OK)s=pn_font_verify_retained(&a->body);
    if(s==PN_OK && (require_ui || a->ui.impl))s=pn_font_verify_retained(&a->ui);
    if(s==PN_OK && a->fallback_file.handle)s=pn_text_file_verify_handle(a->pool,&a->fallback_file);
    return s;
}
static bool unshown(const app_t *a){return !a->has_visible && (!a->page.valid || a->unshown_layout) && !a->suspended && !a->style_preview && !a->font_preview && !a->font_pending && !a->global_pending && !a->style_pending && !a->body_layer.paint && a->display.active<0 && a->display.queued<0;}
pn_status_t pn_epub_app_prepare_unshown_sources(pn_epub_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!unshown(a))return PN_BUSY;
    pn_book_id_t id;pn_status_t s=pn_font_source_identity(&a->font_source,&id);
    if(s==PN_OK)s=pn_font_chain_validate(&a->chain);
    if(s==PN_OK)s=pn_style_fonts_validate(&a->special_fonts);
    if(s==PN_OK)s=pn_media_validate(a->media,&a->book_lease);
    return s;
}
pn_status_t pn_epub_app_prepare_unshown(pn_epub_app_t *app){
    pn_status_t s=pn_epub_app_prepare_unshown_sources(app);if(s!=PN_OK)return s;
    app_t *a=app->impl;
    if(s==PN_OK && !a->unshown_layout){
        // 保留真实reader的首屏候选，不伪造呈现或创建持久索引。
        // Retain the real reader's first-page candidate without fake presentation or persistent-index creation.
        pn_epub_reader_receipt_t receipt;s=pn_epub_reader_prepare(&a->reader,a->has_restore?PN_READ_JUMP:PN_READ_FIRST,a->has_restore?&a->restored.location:NULL,&receipt);
        if(s==PN_OK)a->unshown_layout=true;
    }
    return s;
}
pn_status_t pn_epub_app_verify_unshown(pn_epub_app_t *app){if(!app || !app->impl)return PN_INVALID;app_t *a=app->impl;return unshown(a)?verify_sources(a,false):PN_BUSY;}
bool pn_epub_app_unshown_paint_pending(const pn_epub_app_t *app){
    const app_t *a=app?app->impl:NULL;return a && unshown(a) && a->unshown_layout && a->page.valid && !a->page.image_count && !a->first_paint.ready && !a->first_paint.stopped;
}
pn_status_t pn_epub_app_paint_unshown(pn_epub_app_t *app,size_t budget,size_t reserve){
    if(!app || !app->impl || !budget)return PN_INVALID;
    if(!pn_epub_app_unshown_paint_pending(app))return PN_EMPTY;
    app_t *a=app->impl;if(a->pool->speculative)return PN_BUSY;
    pn_epub_reader_receipt_t receipt;pn_status_t s=pn_epub_reader_prepared(&a->reader,&receipt);if(s!=PN_OK)return s;
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.first.body");s=pn_zip_validate(&a->zip);
    pn_draw_lease_t lease={0};pn_frame_t *frame=NULL;if(s==PN_OK)s=pn_display_begin_draw(&a->display,a->token,&lease,&frame);
    pn_first_scope_t scope=pn_first_scope_enter(a->pool,reserve);
    if(s==PN_OK && !pn_first_paint_matches(&a->first_paint,receipt.token,receipt.ticket)){
        a->first_paint=(pn_first_paint_t){.token=receipt.token,.ticket=receipt.ticket};s=pn_paper_draw_style(&a->paper,&a->style,frame);if(s==PN_OK)paint_guides(a,frame,&a->page);
    }
    size_t count=s==PN_OK?a->page.count-a->first_paint.cursor:0;if(count>budget)count=budget;if(count>8)count=8;
    pn_frame_t viewport=pn_flow_view(&a->frame,&a->style);
    for(size_t i=0;s==PN_OK && i<count;i++)s=paint_text_node(a,&viewport,&a->page,a->first_paint.cursor+i,&a->first_paint.missing,true);
    if(s==PN_OK)s=pn_cancel_checkpoint();
    if(lease.ticket){pn_status_t discarded=pn_display_discard(&a->display,&lease);if(s==PN_OK)s=discarded;}
    if(s==PN_OK){a->first_paint.cursor+=count;a->first_paint.pixels=body(a)->pixels;a->first_paint.ready=a->first_paint.cursor==a->page.count;}
    else{a->first_paint.ready=false;a->first_paint.stopped=true;}
    pn_first_scope_leave(a->pool,scope);pn_profile_end(&span,s);return s;
}
pn_status_t pn_epub_app_discard_unshown(pn_epub_app_t *app){
    if(!app)return PN_INVALID;
    if(!app->impl)return PN_OK;
    app_t *a=app->impl;if(!unshown(a))return PN_BUSY;
    pn_status_t s=release(a);app->impl=NULL;return s;
}
pn_status_t pn_epub_app_retained_ready(pn_epub_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->suspended || a->force_full || a->style_preview || a->font_preview || a->font_pending || a->global_pending || a->style_pending || a->body_layer.paint)return PN_BUSY;
    return verify_sources(a,true);
}
pn_status_t pn_epub_app_release_retained(pn_epub_app_t *app){
    if(!app)return PN_INVALID;
    if(!app->impl)return PN_OK;
    app_t *a=app->impl;if(!a->suspended || a->style_pending || a->font_pending || a->global_pending)return PN_BUSY;
    // 延后的进度在释放前必须落盘；失败保留会话，不丢阅读位置。/ Deferred progress must be durable before release; failures keep the session so no position is lost.
    if(a->persistent && a->save.dirty){pn_status_t saved=pn_epub_save_flush(&a->save,a->last_now);if(saved!=PN_OK)return saved;}
    if(a->persistent && a->recent_pending){pn_status_t saved=recent(a);if(saved!=PN_OK)return saved;}
    pn_status_t s=release(a);app->impl=NULL;return s;
}
pn_status_t pn_epub_app_close(pn_epub_app_t *app,uint64_t now){
    if(!app)return PN_INVALID;
    if(!app->impl)return PN_OK;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;
    a->last_now=now;cache_abort(a);
    if(a->persistent){pn_status_t status=pn_epub_save_flush(&a->save,now);if(status!=PN_OK)return status;if(a->style_pending){status=pn_style_save(&a->style_io,&a->book,&a->pending_style);if(status!=PN_OK)return status;}}
    if(a->global_pending){pn_status_t saved=global_write(a,&a->global_fonts);if(saved!=PN_OK)return saved;a->global_pending=false;}
    if(a->font_pending){pn_status_t saved=font_write(a,&a->pending_record);if(saved!=PN_OK)return saved;a->font_pending=false;}
    if(a->persistent && a->has_visible && (!a->highlight_preview || a->recent_basis!=PN_RECENT_UNKNOWN_PROGRESS)){pn_status_t status=recent(a);if(status!=PN_OK)return status;}
    pn_status_t status=release(a);app->impl=NULL;return status;
}
pn_status_t pn_epub_app_media_lost(pn_epub_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_OK;pn_epub_reader_prefetch_abort(&a->reader);cache_abort(a);a->lost=true;a->last_confirmed=false;pn_page_bitmap_enable(&a->bitmap,false);pn_text_file_verify_close(&a->verify);
    pn_status_t status=pn_media_detach(a->media);suspend_fonts(a);pn_font_close(&a->ui);
    if(pn_epub_reader_reflow(&a->reader,&a->layout)==PN_OK){a->token.generation++;(void)pn_display_set_token(&a->display,a->token);}
    return status;
}
pn_status_t pn_epub_app_style_get(const pn_epub_app_t *app,pn_style_t *out){if(!app || !app->impl || !out)return PN_INVALID;*out=((app_t *)app->impl)->style;return PN_OK;}
bool pn_epub_app_style_is_inherited(const pn_epub_app_t *app){return !app || !app->impl || ((const app_t *)app->impl)->style_inherited;}
pn_status_t pn_epub_app_style_global_get(const pn_epub_app_t *app,pn_style_t *out){
    if(!app || !app->impl || !out)return PN_INVALID;
    const app_t *a=app->impl;
    pn_style_t global=pn_style_default(PN_STYLE_DEFAULT_PIXELS);
    if(a->persistent && *a->state_directory){
        pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
        if(pn_style_global_files(&gf,(pn_media_t *)&a->state,&a->state_lease,a->state_directory,&gio)==PN_OK){
            pn_style_t loaded;if(pn_style_load(&gio,&gid,&loaded)==PN_OK)global=loaded;
        }
    }
    *out=global;return PN_OK;
}
bool pn_epub_app_bars_hidden(const pn_epub_app_t *app){return app && app->impl && ((const app_t *)app->impl)->style.hide_bars!=0;}
static pn_status_t page_containing_order(app_t *a,pn_epub_location_t *location,uint64_t begin,uint64_t target){
    pn_epub_location_t at=*location;pn_status_t s;
    pn_epub_page_t page={0};
    pn_epub_measure_t measure={a,glyph,image_size,heading_match};
    size_t spine;
    s=pn_epub_spine_find(&a->epub,at.path,&spine);
    if(s==PN_OK)s=index_layout(a);
    while(s==PN_OK && begin<target){
        s=pn_cancel_checkpoint();
        if(s!=PN_OK)break;
        pn_page_index_entry_t entry;
        if(!pn_page_index_near(&a->page_index,(uint32_t)spine,begin,false,&entry) || entry.begin!=begin){
            if(!page.nodes)s=pn_epub_page_reserve(&page,a->pool,64,0);
            if(s==PN_OK)s=pn_epub_page_prepare(a->pool,&a->epub,at.path,a->salt,at.chapter_start?NULL:&at.position,&a->layout,&measure,&page);
            if(s!=PN_OK)break;
            entry=(pn_page_index_entry_t){.section=(uint32_t)spine,.begin=page.begin_order,.first=page.begin,
                .end=page.has_next?page.next_order:UINT64_MAX,.next=page.next,.flags=page.has_next?1u:0u};
            pn_page_index_add(&a->page_index,&entry);
        }
        if(!(entry.flags&1) || entry.end>target)break;
        if(entry.end<=begin){s=PN_CORRUPT;break;}
        begin=entry.end;at.position=entry.next;at.chapter_start=false;
    }
    pn_epub_page_release(&page);
    if(s!=PN_OK)return s;
    *location=at;return PN_OK;
}
/// 使用真实 XHTML 锚点重排到包含原位置的页；同一资源内的目录锚点也可作为章首。
/// Repaginate from the actual XHTML chapter anchor to the page containing the former position.
static pn_status_t jump_reflowed(pn_epub_app_t *app,const pn_epub_location_t *origin,uint64_t now,pn_reader_present_fn present,void *ctx){
    app_t *a=app->impl;
    if(origin->chapter_start || a->style.hide_bars || !chapter_slot(pn_status_bar_active(),PN_SBAR_SLOT_CHAPTER_PAGES))
        return pn_epub_app_jump(app,origin,now,present,ctx);
    uint64_t target,begin=0,end;
    size_t index;
    pn_status_t s=pn_xhtml_order(a->pool,&a->epub,origin->path,&origin->position,a->salt,&target);
    if(s!=PN_OK)return s;
    pn_epub_location_t at=*origin;
    at.chapter_start=true;at.position=(pn_xhtml_position_t){0};
    s=toc_open(a);
    if(s==PN_OK)s=pn_toc_at(&a->toc,at.path,a->salt,target,UINT64_MAX,&index,&begin,&end);
    if(s!=PN_OK && s!=PN_EMPTY)return s;
    if(s==PN_OK && begin){
        pn_toc_entry_t entry;s=pn_toc_get(&a->toc,index,&entry);
        if(s==PN_OK)s=pn_xhtml_anchor(a->pool,&a->epub,at.path,entry.fragment,a->salt,&at.position);
        if(s!=PN_OK)return s;
        at.chapter_start=false;
    }
    s=page_containing_order(a,&at,begin,target);
    return s==PN_OK?pn_epub_app_jump(app,&at,now,present,ctx):s;
}
static pn_status_t preview_style(pn_epub_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx,bool hint,bool restore_origin){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present || pn_style_validate(style)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->font_preview || a->font_pending)return PN_BUSY;if(a->lost)return PN_STALE_MEDIA;if(!a->has_visible)return PN_EMPTY;if(now<a->last_now)return PN_INVALID;
    pn_epub_location_t origin=a->style_preview?a->style_origin:a->visible.location;pn_style_t previous=a->style;
    pn_paper_t paper_candidate={0},previous_paper=a->paper;bool changed=!pn_paper_matches(&a->paper,style);
    pn_status_t status=changed?pn_paper_open(&paper_candidate,a->pool,a->media,&a->book_lease,style):PN_OK;if(status!=PN_OK)return status;
    pn_layout_t candidate=layout(style);
    int next_top=pn_style_body_top(style);
    bool paper_only=pn_style_same_typesetting(&previous,style) && a->layout.width==candidate.width && a->layout.height==candidate.height && a->chrome_top==next_top;
    if(!paper_only)status=pn_epub_reader_reflow(&a->reader,&candidate);
    if(status!=PN_OK){pn_paper_close(&paper_candidate);return status;}if(changed)a->paper=paper_candidate;
    a->style=*style;a->layout=candidate;a->chrome_top=next_top;toc_prepare_for_headings(a);if(!paper_only)a->token.generation++;pn_page_bitmap_invalidate(&a->bitmap);a->first_paint.ready=false;status=pn_display_set_token(&a->display,a->token);a->force_full=true;
    a->draft_render=hint;
    if(status==PN_OK)status=ensure_body(a,style->pixels);
    if(status==PN_OK){
        if(restore_origin)status=pn_epub_app_jump(app,&origin,now,present,ctx);
        else if(paper_only)status=pn_epub_app_step(app,PN_APP_OPEN,now,present,ctx);
        else status=jump_reflowed(app,&origin,now,present,ctx);
    }
    a->draft_render=false;
    if(!a->last_confirmed){if(changed){pn_paper_close(&a->paper);a->paper=previous_paper;}a->style=previous;a->layout=layout(&previous);a->chrome_top=pn_style_body_top(&previous);if(pn_epub_reader_reflow(&a->reader,&a->layout)==PN_OK){a->token.generation++;(void)pn_display_set_token(&a->display,a->token);}return status;}
    if(changed)pn_paper_close(&previous_paper);
    a->style_origin=origin;a->style_preview=true;a->applied_status_bar=pn_status_bar_active();return status;
}
pn_status_t pn_epub_app_style_preview(pn_epub_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx){return preview_style(app,style,now,present,ctx,true,false);}
pn_status_t pn_epub_app_style_preview_sheet(pn_epub_app_t *app,const pn_style_t *style,pn_reader_overlay_fn sheet,void *sheet_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !sheet)return PN_INVALID;
    app_t *a=app->impl;if(a->sheet_paint)return PN_BUSY;
    a->sheet_paint=sheet;a->sheet_ctx=sheet_ctx;
    pn_status_t s=preview_style(app,style,now,present,ctx,false,false);
    a->sheet_paint=NULL;a->sheet_ctx=NULL;return s;
}
pn_status_t pn_epub_app_relayout_chrome(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;if(!a->has_visible)return PN_EMPTY;
    sync_book_status_bar(a);
    pn_layout_t candidate=layout(&a->style);
    pn_status_t s=pn_epub_reader_reflow(&a->reader,&candidate);if(s!=PN_OK)return s;
    a->layout=candidate;a->chrome_top=pn_style_body_top(&a->style);a->token.generation++;pn_page_bitmap_invalidate(&a->bitmap);a->first_paint.ready=false;
    s=pn_display_set_token(&a->display,a->token);a->force_full=true;
    if(s==PN_OK)s=jump_reflowed(app,&a->visible.location,now,present,ctx);
    if(s==PN_OK)a->applied_status_bar=pn_status_bar_active();
    return s;
}
bool pn_epub_app_status_bar_is_inherited(const pn_epub_app_t *app){return !app || !app->impl || ((const app_t *)app->impl)->status_bar_inherited;}
pn_status_t pn_epub_app_status_bar_save(pn_epub_app_t *app,const pn_status_bar_prefs_t *prefs){
    if(!app || !app->impl || pn_status_bar_prefs_validate(prefs)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;
    if(a->persistent && *a->state_directory){
        pn_status_t status=pn_status_bar_prefs_save(&a->sbar_io,prefs);
        if(status!=PN_OK)return status;
    }
    a->book_status_bar=*prefs;a->status_bar_inherited=false;
    sync_book_status_bar(a);
    return PN_OK;
}
pn_status_t pn_epub_app_status_bar_use_global(pn_epub_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;
    if(a->persistent && *a->state_directory){
        pn_status_t status=pn_status_bar_clear_files(&a->sbar_files);
        if(status!=PN_OK)return status;
    }
    a->book_status_bar=pn_status_bar_prefs_default();a->status_bar_inherited=true;
    sync_book_status_bar(a);
    return PN_OK;
}
pn_status_t pn_epub_app_style_apply(pn_epub_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx){
    pn_status_t navigation=preview_style(app,style,now,present,ctx,false,false);if(!pn_epub_app_last_confirmed(app))return navigation;
    app_t *a=app->impl;a->pending_style=*style;a->style_pending=a->persistent;
    if(a->persistent){pn_status_t status=pn_style_save(&a->style_io,&a->book,style);if(status!=PN_OK){pn_style_t loaded;if(pn_style_load(&a->style_io,&a->book,&loaded)==PN_OK && !memcmp(&loaded,style,sizeof loaded))status=PN_OK;}if(status!=PN_OK)return status;}
    a->saved_style=*style;a->style_inherited=false;a->style_pending=false;a->style_preview=false;return navigation;
}
pn_status_t pn_epub_app_style_save_global(pn_epub_app_t *app,const pn_style_t *style){
    if(!app || !app->impl || !style)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent || !*a->state_directory)return PN_UNSUPPORTED;
    pn_status_t valid=pn_style_validate(style);if(valid!=PN_OK)return valid;
    pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
    pn_status_t status=pn_style_global_files(&gf,&a->state,&a->state_lease,a->state_directory,&gio);
    return status==PN_OK?pn_style_save(&gio,&gid,style):status;
}
pn_status_t pn_epub_app_style_use_global(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;
    pn_style_t global=pn_style_default(PN_STYLE_DEFAULT_PIXELS);
    if(a->persistent && *a->state_directory){
        pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
        if(pn_style_global_files(&gf,&a->state,&a->state_lease,a->state_directory,&gio)==PN_OK){
            pn_style_t loaded;if(pn_style_load(&gio,&gid,&loaded)==PN_OK)global=loaded;
        }
    }
    pn_status_t navigation=preview_style(app,&global,now,present,ctx,false,false);
    if(!pn_epub_app_last_confirmed(app))return navigation;
    if(a->persistent){
        pn_status_t cleared=pn_style_clear_files(&a->style_files);
        if(cleared!=PN_OK)return cleared;
    }
    a->saved_style=global;a->style_inherited=true;a->style_pending=false;a->style_preview=false;return navigation;
}
pn_status_t pn_epub_app_style_cancel(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->style_preview)return pn_epub_app_step(app,PN_APP_OPEN,now,present,ctx);
    if(a->style_pending && a->persistent){pn_style_t loaded;pn_status_t status=pn_style_load(&a->style_io,&a->book,&loaded);if(status!=PN_OK && status!=PN_EMPTY)return status;
        if(status==PN_OK && memcmp(&loaded,&a->saved_style,sizeof loaded)){status=pn_style_save(&a->style_io,&a->book,&a->saved_style);if(status!=PN_OK)return status;}}
    pn_style_t saved=a->saved_style;pn_status_t status=preview_style(app,&saved,now,present,ctx,false,true);
    if(a->last_confirmed){a->style_preview=false;a->style_pending=false;}return status;
}

static pn_status_t toc_open(app_t *a){if(a->lost)return PN_STALE_MEDIA;return a->toc.impl?PN_OK:pn_toc_open(&a->toc,a->pool,&a->epub,a->salt);}
pn_status_t pn_epub_app_toc_count(pn_epub_app_t *app,size_t *out){if(!app || !app->impl || !out)return PN_INVALID;app_t *a=app->impl;pn_status_t status=toc_open(a);return status==PN_OK?pn_toc_count(&a->toc,out):status;}
pn_status_t pn_epub_app_toc_get(pn_epub_app_t *app,size_t index,pn_toc_entry_t *out){if(!app || !app->impl || !out)return PN_INVALID;app_t *a=app->impl;pn_status_t status=toc_open(a);return status==PN_OK?pn_toc_get(&a->toc,index,out):status;}
pn_status_t pn_epub_app_toc_jump(pn_epub_app_t *app,size_t index,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;pn_toc_entry_t entry;pn_status_t status=pn_epub_app_toc_get(app,index,&entry);if(status!=PN_OK)return status;if(!entry.target)return PN_EMPTY;
    pn_epub_location_t at={.version=PN_XHTML_LOCATOR_VERSION,.chapter_start=!*entry.fragment};strcpy(at.path,entry.path);
    if(*entry.fragment){status=pn_xhtml_anchor(a->pool,&a->epub,entry.path,entry.fragment,a->salt,&at.position);if(status!=PN_OK)return status;}
    bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    status=pn_epub_app_jump(app,&at,now,present,ctx);
    if(a->last_confirmed && (a->footnote_origin || prev_preview)){a->has_bookmark_origin=false;a->footnote_origin=false;}
    else if(!a->last_confirmed)a->highlight_preview=prev_preview;
    return status;
}

bool pn_epub_app_font_unavailable(const pn_epub_app_t *app){return app && app->impl && ((app_t *)app->impl)->font_unavailable;}
pn_status_t pn_epub_app_identity(const pn_epub_app_t *app,pn_book_id_t *out){if(!app || !app->impl || !out)return PN_INVALID;app_t *a=app->impl;pn_status_t status=pn_media_validate(a->media,&a->book_lease);if(status==PN_OK)*out=a->book;return status;}
bool pn_epub_app_source_reimported(const pn_epub_app_t *app){const app_t *a=app?app->impl:NULL;return a && a->source_reimported && a->book_file.identity_known;}

pn_status_t pn_epub_app_body_layer(pn_epub_app_t *app,const pn_reader_body_layer_t *layer){
    if(!app || !app->impl || (layer && !layer->paint))return PN_INVALID;
    resume_abort_retry(app->impl);((app_t *)app->impl)->body_layer=layer?*layer:(pn_reader_body_layer_t){0};return PN_OK;
}
static pn_status_t overlay_draw(pn_epub_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx,pn_refresh_t profile,bool patch){
    if(!app || !app->impl || !paint || !present)return PN_INVALID;
    if(profile!=PN_REFRESH_GC16 && profile!=PN_REFRESH_GL16)return PN_UNSUPPORTED;
    app_t *a=app->impl;
    if(!patch){resume_abort_retry(a);a->last_confirmed=false;a->force_full=true;}
    if(a->lost)return PN_STALE_MEDIA;
    pn_status_t status=pn_media_validate(a->media,&a->book_lease);if(status!=PN_OK)return status;
    if(!a->ui.impl){pn_text_source_t source=pn_font_builtin_source();status=pn_font_open(&a->ui,a->pool,&source,36);}else status=pn_font_size(&a->ui,36);
    pn_font_t *metadata=NULL;if(status==PN_OK && font_size(a,36)==PN_OK)metadata=body(a);
    pn_draw_lease_t lease={0};pn_frame_t *frame=NULL;if(status==PN_OK)status=pn_display_begin_draw(&a->display,a->token,&lease,&frame);
    pn_w_font_scope_t scope={0};if(status==PN_OK)status=pn_w_font_scope_begin(&scope,a->pool,metadata);
    if(status==PN_OK)status=paint(paint_ctx,&a->ui,metadata,frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=pn_display_publish(&a->display,&lease,0,profile);
    (void)pn_font_size(&a->ui,24);
    if(status!=PN_OK){if(lease.ticket)(void)pn_display_discard(&a->display,&lease);return status;}
    pn_display_job_t job;status=pn_display_start(&a->display,&job);if(status!=PN_OK)return status;
    pn_status_t shown=present(ctx,job.frame,job.profile),done=pn_display_complete(&a->display,&job,shown==PN_OK);
    return shown!=PN_OK?shown:done;
}
pn_status_t pn_epub_app_overlay(pn_epub_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx,pn_refresh_t profile){
    return overlay_draw(app,paint,paint_ctx,present,ctx,profile,false);
}
pn_status_t pn_epub_app_overlay_patch(pn_epub_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx){
    return overlay_draw(app,paint,paint_ctx,present,ctx,PN_REFRESH_GL16,true);
}

static pn_status_t marks_open(pn_epub_app_t *app,pn_epub_bookmarks_t *marks){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;
    pn_status_t status=pn_media_validate(a->media,&a->book_lease);if(status!=PN_OK)return status;
    if(!a->persistent)return PN_UNSUPPORTED;
    return pn_epub_bookmarks_init(marks,a->pool,&a->state,&a->state_lease,a->state_directory,&a->book);
}
pn_status_t pn_epub_app_bookmark_add(pn_epub_app_t *app,const char *label,uint64_t *id){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;
    pn_epub_bookmarks_t marks;pn_status_t status=marks_open(app,&marks);
    return status==PN_OK?pn_epub_bookmarks_add(&marks,&a->visible,label,id):status;
}
pn_status_t pn_epub_app_bookmark_list(pn_epub_app_t *app,uint64_t after,pn_epub_bookmark_t *items,size_t capacity,size_t *count,bool *more){
    if(!count || !more)return PN_INVALID;
    *count=0;*more=false;pn_epub_bookmarks_t marks;pn_status_t status=marks_open(app,&marks);
    return status==PN_OK?pn_epub_bookmarks_list(&marks,after,items,capacity,count,more):status;
}
pn_status_t pn_epub_app_bookmark_rename(pn_epub_app_t *app,uint64_t id,const char *label){pn_epub_bookmarks_t marks;pn_status_t status=marks_open(app,&marks);return status==PN_OK?pn_epub_bookmarks_rename(&marks,id,label):status;}
pn_status_t pn_epub_app_bookmark_delete(pn_epub_app_t *app,uint64_t id){pn_epub_bookmarks_t marks;pn_status_t status=marks_open(app,&marks);return status==PN_OK?pn_epub_bookmarks_delete(&marks,id):status;}
pn_status_t pn_epub_app_bookmark_jump(pn_epub_app_t *app,uint64_t id,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    pn_epub_bookmarks_t marks;pn_status_t status=marks_open(app,&marks);if(status!=PN_OK)return status;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;pn_epub_progress_t target,before=a->visible;
    status=pn_epub_bookmarks_position(&marks,id,&target);if(status!=PN_OK)return status;
    bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    a->bookmark_navigation=true;status=pn_epub_app_jump(app,&target.location,now,present,ctx);a->bookmark_navigation=false;
    if(a->last_confirmed){a->bookmark_origin=before;a->has_bookmark_origin=true;a->footnote_origin=false;}
    else a->highlight_preview=prev_preview;
    return status;
}
pn_status_t pn_epub_app_section_of(pn_epub_app_t *app,const char *path,size_t *index,size_t *count){
    if(!app || !app->impl || !path || !index || !count)return PN_INVALID;
    app_t *a=app->impl;pn_status_t status=pn_epub_spine_find(&a->epub,path,index);if(status!=PN_OK)return status;
    *count=a->info.spine_count;return PN_OK;
}
pn_status_t pn_epub_app_section_info(pn_epub_app_t *app,size_t *count,size_t *current){
    if(!app || !app->impl || !count || !current)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;
    size_t index=0;pn_status_t status=pn_epub_spine_find(&a->epub,a->visible.location.path,&index);if(status!=PN_OK)return status;
    *count=a->info.spine_count;*current=index;return PN_OK;
}
pn_status_t pn_epub_app_percent(pn_epub_app_t *app,unsigned *basis,size_t *section,size_t *count){
    if(!app || !app->impl || !basis || !section || !count)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;
    pn_status_t s=pn_epub_spine_find(&a->epub,a->visible.location.path,section);
    if(s!=PN_OK)return s;
    if(a->confirmed_basis<0)return PN_EMPTY;
    *basis=(unsigned)a->confirmed_basis;
    *count=a->info.spine_count;return PN_OK;
}
pn_status_t pn_epub_app_recent_percent(const pn_epub_app_t *app,unsigned *basis,size_t *section,size_t *count){
    const app_t *a=app?app->impl:NULL;if(!a || !basis || !section || !count)return PN_INVALID;
    if(a->recent_basis==PN_RECENT_UNKNOWN_PROGRESS)return PN_EMPTY;
    *basis=a->recent_basis;*section=a->recent_section;*count=a->info.spine_count;return PN_OK;
}
pn_status_t pn_epub_app_percent_section(pn_epub_app_t *app,unsigned basis,size_t *section){
    if(!app || !app->impl || !section || basis>10000)return PN_INVALID;
    return basis_section(app->impl,basis,section)?PN_OK:PN_EMPTY;
}
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_TEST_CONSOLE) && CONFIG_PN_TEST_CONSOLE
void pn_epub_app_jump_audit(const pn_epub_app_t *app,const char *stage){
    const app_t *a=app?app->impl:NULL;
    if(!a || !a->has_visible || !a->persistent)return;
    // 只读审计双槽和可见锚，不输出路径或正文。/ Inspect both slots and the visible anchor without printing paths or text.
    uint8_t bytes[1152];uint32_t crc[2]={0};size_t length[2]={0};pn_status_t status[2];
    for(unsigned slot=0;slot<2;slot++){
        status[slot]=a->progress_io.read(a->progress_io.ctx,slot,bytes,sizeof bytes,&length[slot]);
        if(status[slot]==PN_OK){
            // PNBL的尾部CRC使整条有效记录得到固定余数；只对校验前的字节取摘要。
            // The PNBL trailer makes the CRC of any valid complete record constant; digest the bytes before it.
            size_t digest_bytes=length[slot]>=24 && !memcmp(bytes,"PNBL",4)?length[slot]-4:length[slot];
            crc[slot]=pn_crc32_update(0,bytes,digest_bytes);
        }
    }
    const pn_epub_location_t *loc=&a->visible.location;
    printf("Jump audit %s source_bytes=%llu book_crc=%08x path_crc=%08x element=%llu run=%u offset=%llu chapter_start=%d slots=%d/%zu/%08x,%d/%zu/%08x\n",
           stage,(unsigned long long)a->book_file.size,(unsigned)pn_crc32_update(0,a->book.sha256,sizeof a->book.sha256),
           (unsigned)pn_crc32_update(0,(const uint8_t *)loc->path,strlen(loc->path)),
           (unsigned long long)loc->position.element,(unsigned)loc->position.run,(unsigned long long)loc->position.offset,
           loc->chapter_start,status[0],length[0],(unsigned)crc[0],status[1],length[1],(unsigned)crc[1]);
}
#endif
pn_status_t pn_epub_app_jump_percent(pn_epub_app_t *app,unsigned basis,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    pn_profile_span_t lookup;pn_profile_begin(&lookup,NULL,"epub.jump.section-lookup");
    size_t index=0;pn_status_t status=pn_epub_app_percent_section(app,basis,&index);
    pn_profile_end(&lookup,status);if(status!=PN_OK)return status;
    app_t *a=app->impl;
    if(a->info.spine_count!=1 || !basis)return pn_epub_app_section_jump(app,index,now,present,ctx);
    pn_epub_progress_t before=a->visible;
    pn_epub_location_t at=before.location;
    at.chapter_start=true;at.position=(pn_xhtml_position_t){0};
    bool old_bar=pn_status_bar_return_bar(),prev_preview=a->highlight_preview;
    (void)sync_return_bar(a,true);
    uint64_t target=basis==10000?UINT64_MAX:reading_fraction(basis,10000,a->confirmed_events);
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"epub.jump-in-section");
    status=page_containing_order(a,&at,0,target);
    pn_profile_end(&span,status);
    if(status==PN_OK){
        a->highlight_preview=false;a->bookmark_navigation=true;
        status=pn_epub_app_jump(app,&at,now,present,ctx);a->bookmark_navigation=false;
    }
    if(a->last_confirmed){a->bookmark_origin=before;a->has_bookmark_origin=true;a->footnote_origin=false;}
    else{a->highlight_preview=prev_preview;(void)sync_return_bar(a,old_bar);}
    return status;
}
pn_status_t pn_epub_app_section_jump(pn_epub_app_t *app,size_t index,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;
    pn_epub_item_t item;pn_status_t status=pn_epub_spine(&a->epub,index,&item);if(status!=PN_OK)return status;
    pn_epub_location_t at={.version=PN_XHTML_LOCATOR_VERSION,.chapter_start=true};
    if(strlen(item.path)>=sizeof at.path)return PN_LIMIT;
    strcpy(at.path,item.path);
    return jump_section_start(app,&at,now,present,ctx);
}
static pn_status_t jump_section_start(pn_epub_app_t *app,const pn_epub_location_t *at,uint64_t now,pn_reader_present_fn present,void *ctx){
    app_t *a=app->impl;pn_epub_progress_t before=a->visible;
    bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    a->bookmark_navigation=true;pn_status_t status=pn_epub_app_jump(app,at,now,present,ctx);a->bookmark_navigation=false;
    if(a->last_confirmed){a->bookmark_origin=before;a->has_bookmark_origin=true;a->footnote_origin=false;}
    else a->highlight_preview=prev_preview;
    return status;
}
pn_status_t pn_epub_app_bookmark_return(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;a->last_confirmed=false;if(!a->has_bookmark_origin)return PN_EMPTY;
    bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    a->bookmark_returning=true;pn_status_t status=pn_epub_app_jump(app,&a->bookmark_origin.location,now,present,ctx);a->bookmark_returning=false;
    if(a->last_confirmed){a->has_bookmark_origin=false;a->footnote_origin=false;}
    else a->highlight_preview=prev_preview;
    return status;
}
bool pn_epub_app_bookmark_can_return(const pn_epub_app_t *app){return app && app->impl && ((app_t *)app->impl)->has_bookmark_origin;}

int pn_epub_app_header_hit(const pn_epub_app_t *app,int x,int y){
    if(!app || !app->impl || x<0 || x>=684 || y<0 || y>=80)return -1;
    if(x<190)return 8;
    if(x>=304 && x<396)return 10;
    if(x>=396 && x<484 && pn_epub_app_bookmark_can_return(app))return 11;
    if(x>=484 && x<568)return 12;
    if(x>=568 && x<652)return 13;
    return -1;
}

static pn_status_t configure_fallback(app_t *a,const char *path,const pn_text_source_t *prepared){
    if(!a->body.impl){pn_status_t ready=font_size(a,a->style.pixels);if(ready!=PN_OK)return ready;}
    pn_status_t status=PN_OK;pn_text_source_t source={0};
    if(prepared)source=*prepared;
    else{status=pn_media_acquire(a->media,PN_MEDIA_READ,&a->fallback_lease);
        if(status==PN_OK)status=pn_text_file_open(&a->fallback_file,a->media,&a->fallback_lease,path,&source);}
    pn_font_t probe={0};if(status==PN_OK)status=pn_font_open(&probe,a->pool,&source,a->style.pixels);pn_font_close(&probe);
    if(status==PN_OK){pn_font_chain_clear(&a->chain);status=pn_font_chain_init(&a->chain,a->pool,&a->body,&source);if(status==PN_OK)status=pn_epub_reader_reflow(&a->reader,&a->layout);if(status==PN_OK){a->token.generation++;status=pn_display_set_token(&a->display,a->token);}}
    if(status!=PN_OK){pn_font_chain_clear(&a->chain);(void)pn_font_chain_init(&a->chain,a->pool,&a->body,NULL);(void)pn_text_file_close(&a->fallback_file);if(a->fallback_lease.ticket)(void)pn_media_release(a->media,&a->fallback_lease);}
    if(status==PN_OK && strlen(path)<sizeof a->boot_fallback)strcpy(a->boot_fallback,path);
    return status;
}
pn_status_t pn_epub_app_fallback_font(pn_epub_app_t *app,const char *path){
    if(!app || !app->impl || !path || !*path)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;
    if(a->has_visible || a->fallback_lease.ticket || a->fallback_file.handle)return PN_BUSY;
    pn_status_t status=configure_fallback(a,path,NULL);if(status==PN_OK)a->fonts_known=false;return status;
}

/* ---- 字体预览事务 / Font preview transactions ---- */
static bool font_equal(const pn_font_preferences_t *a,const pn_font_preferences_t *b){
    if(a->inherit!=b->inherit)return false;
    const pn_font_reference_t *x[]={&a->primary,&a->fallback},*y[]={&b->primary,&b->fallback};
    for(unsigned i=0;i<2;i++)if(x[i]->kind!=y[i]->kind || x[i]->size!=y[i]->size || strcmp(x[i]->path,y[i]->path) || memcmp(x[i]->identity.sha256,y[i]->identity.sha256,32))return false;
    return true;
}
static pn_status_t font_io(app_t *a,pn_journal_files_t *files,pn_journal_io_t *io){if(!a->persistent)return PN_UNSUPPORTED;return pn_font_preferences_files(files,&a->state,&a->state_lease,a->state_directory,&a->book,io);}
static pn_status_t scoped_font_write(app_t *a,const pn_font_preferences_t *prefs,const pn_book_id_t *book){
    if(!a->persistent)return PN_UNSUPPORTED;
    pn_journal_files_t files;pn_journal_io_t io;pn_status_t status=pn_font_preferences_files(&files,&a->state,&a->state_lease,a->state_directory,book,&io);if(status!=PN_OK)return status;pn_font_preferences_t loaded;
    status=pn_font_preferences_load(&io,a->pool,book,&loaded);if(status==PN_OK && font_equal(&loaded,prefs))return PN_OK;if(status==PN_EMPTY && book && prefs->inherit)return PN_OK;if(status!=PN_OK && status!=PN_EMPTY)return status;
    status=pn_font_preferences_save(&io,a->pool,book,prefs);
    if(status!=PN_OK && pn_font_preferences_load(&io,a->pool,book,&loaded)==PN_OK && font_equal(&loaded,prefs))status=PN_OK;
    return status;
}
static pn_status_t font_write(app_t *a,const pn_font_preferences_t *prefs){return a->persistent?scoped_font_write(a,prefs,&a->book):PN_OK;}
static pn_status_t global_write(app_t *a,const pn_font_preferences_t *prefs){return scoped_font_write(a,prefs,NULL);}
static pn_status_t font_relayout(app_t *a){pn_status_t status=ensure_body(a,a->style.pixels);if(status==PN_OK)status=pn_epub_reader_reflow(&a->reader,&a->layout);if(status==PN_OK){a->token.generation++;status=pn_display_set_token(&a->display,a->token);}if(status==PN_OK)a->force_full=true;return status;}
static void font_metadata_reset(app_t *a){(void)a;}
static pn_status_t font_stage(pn_epub_app_t *app,const pn_font_preferences_t *prefs,uint64_t now,pn_reader_present_fn present,void *ctx,bool hint){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present || pn_font_preferences_validate(prefs,true)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;if(!a->has_visible)return PN_EMPTY;if(now<a->last_now)return PN_INVALID;if(a->style_preview || a->style_pending)return PN_BUSY;
    pn_epub_location_t origin=a->font_preview?a->font_origin:a->visible.location;pn_font_set_t candidate={0},previous={0};bool old_use=a->font_use_draft;pn_font_preferences_t old_draft=a->draft_fonts;
    pn_status_t status=pn_font_set_open_verified(&candidate,a->pool,a->media,&a->book_lease,prefs,a->style.pixels,a->probed_valid && a->probed_ticket==a->book_lease.ticket?&a->probed:NULL);if(status!=PN_OK)return status;
    (void)pn_font_set_move(&previous,&a->font_draft);(void)pn_font_set_move(&a->font_draft,&candidate);a->font_use_draft=true;a->draft_fonts=*prefs;font_metadata_reset(a);status=font_relayout(a);
    a->font_render=hint;a->draft_render=hint;if(status==PN_OK)status=jump_reflowed(app,&origin,now,present,ctx);a->draft_render=false;a->font_render=false;
    if(a->last_confirmed){pn_font_set_close(&previous);a->font_origin=origin;a->font_preview=true;a->draft_fonts=*prefs;return status;}
    pn_font_set_close(&a->font_draft);(void)pn_font_set_move(&a->font_draft,&previous);a->font_use_draft=old_use;a->draft_fonts=old_draft;font_metadata_reset(a);pn_status_t restored=font_relayout(a);return restored!=PN_OK?restored:status;
}
static void font_accept(app_t *a){
    font_metadata_reset(a);pn_font_set_close(&a->font_live);(void)pn_font_set_move(&a->font_live,&a->font_draft);a->font_use_draft=false;a->font_preview=false;a->font_pending=false;a->live_fonts=a->pending_fonts;a->fonts_known=true;a->font_inherited=a->pending_record.inherit;
    pn_font_chain_clear(&a->chain);pn_font_close(&a->body);(void)pn_text_file_close(&a->font_file);(void)pn_text_file_close(&a->fallback_file);
    if(a->font_lease.ticket)(void)pn_media_release(a->media,&a->font_lease);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->media,&a->fallback_lease);
}
pn_status_t pn_epub_app_font_preview(pn_epub_app_t *app,const pn_font_preferences_t *prefs,uint64_t now,pn_reader_present_fn present,void *ctx){return font_stage(app,prefs,now,present,ctx,true);}
static pn_status_t font_apply_record(pn_epub_app_t *app,const pn_font_preferences_t *prefs,const pn_font_preferences_t *record,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || pn_font_preferences_validate(prefs,true)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->global_pending || (a->font_pending && (!font_equal(prefs,&a->pending_fonts) || !font_equal(record,&a->pending_record))))return PN_BUSY;pn_font_preferences_t before={.inherit=true};
    if(!a->font_pending && a->persistent){pn_journal_files_t files;pn_journal_io_t io;pn_status_t status=font_io(a,&files,&io);if(status==PN_OK)status=pn_font_preferences_load(&io,a->pool,&a->book,&before);if(status!=PN_OK && status!=PN_EMPTY)return status;}
    pn_status_t status=font_stage(app,prefs,now,present,ctx,false);if(!a->last_confirmed)return status;
    if(!a->font_pending)a->before_fonts=before;
    a->pending_fonts=*prefs;a->pending_record=*record;a->font_pending=a->persistent;pn_status_t saved=font_write(a,record);if(saved!=PN_OK)return saved;font_accept(a);return status;
}
pn_status_t pn_epub_app_font_apply(pn_epub_app_t *app,const pn_font_preferences_t *prefs,uint64_t now,pn_reader_present_fn present,void *ctx){return font_apply_record(app,prefs,prefs,now,present,ctx);}
/* 目标页回调仅在同步事务中有效，返回时无论成功失败都解除借用。/ The destination callback lives only during the synchronous transaction and is cleared on every return. */
pn_status_t pn_epub_app_font_apply_view(pn_epub_app_t *app,const pn_font_preferences_t *prefs,pn_reader_overlay_fn paint,void *view_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !paint)return PN_INVALID;
    app_t *a=app->impl;if(a->font_view)return PN_BUSY;a->font_view=paint;a->font_view_ctx=view_ctx;
    pn_status_t status=pn_epub_app_font_apply(app,prefs,now,present,ctx);a->font_view=NULL;a->font_view_ctx=NULL;return status;
}
pn_status_t pn_epub_app_font_cancel_view(pn_epub_app_t *app,pn_reader_overlay_fn paint,void *view_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !paint)return PN_INVALID;
    app_t *a=app->impl;if(a->font_view)return PN_BUSY;a->font_view=paint;a->font_view_ctx=view_ctx;
    pn_status_t status=pn_epub_app_font_cancel(app,now,present,ctx);a->font_view=NULL;a->font_view_ctx=NULL;return status;
}
pn_status_t pn_epub_app_font_inherit(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;if(!a->persistent)return PN_UNSUPPORTED;if(a->global_pending)return PN_BUSY;
    pn_font_preferences_t concrete={0},record={.inherit=true};
    if(a->font_pending){if(!a->pending_record.inherit)return PN_BUSY;concrete=a->pending_fonts;}
    else{pn_journal_files_t files;pn_journal_io_t io;pn_status_t status=pn_font_preferences_files(&files,&a->state,&a->state_lease,a->state_directory,NULL,&io);if(status==PN_OK)status=pn_font_preferences_load(&io,a->pool,NULL,&concrete);if(status!=PN_OK && status!=PN_EMPTY)return status;}
    return font_apply_record(app,&concrete,&record,now,present,ctx);
}
/// 继承事务只呈现目标页，失败不提交覆盖记录。/ Inheritance presents only the destination and preserves records on failure.
pn_status_t pn_epub_app_font_inherit_view(pn_epub_app_t *app,pn_reader_overlay_fn paint,void *view_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !paint)return PN_INVALID;
    app_t *a=app->impl;if(a->font_view)return PN_BUSY;a->font_view=paint;a->font_view_ctx=view_ctx;
    pn_status_t status=pn_epub_app_font_inherit(app,now,present,ctx);a->font_view=NULL;a->font_view_ctx=NULL;return status;
}
bool pn_epub_app_font_is_inherited(const pn_epub_app_t *app){return app && app->impl && ((app_t *)app->impl)->font_inherited;}
pn_status_t pn_epub_app_font_default(pn_epub_app_t *app,const pn_font_preferences_t *prefs){
    if(!app || !app->impl || pn_font_preferences_validate(prefs,true)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;if(!a->persistent)return PN_UNSUPPORTED;if(a->font_pending || a->style_pending)return PN_BUSY;
    if(a->global_pending){if(!font_equal(prefs,&a->global_fonts))return PN_BUSY;pn_status_t status=global_write(a,&a->global_fonts);if(status==PN_OK)a->global_pending=false;return status;}
    pn_journal_files_t files;pn_journal_io_t io;pn_font_preferences_t old;pn_status_t status=pn_font_preferences_files(&files,&a->state,&a->state_lease,a->state_directory,NULL,&io);if(status==PN_OK)status=pn_font_preferences_load(&io,a->pool,NULL,&old);if(status!=PN_OK && status!=PN_EMPTY)return status;
    pn_font_set_t candidate={0};status=pn_font_set_open_verified(&candidate,a->pool,a->media,&a->book_lease,prefs,a->style.pixels,a->probed_valid && a->probed_ticket==a->book_lease.ticket?&a->probed:NULL);if(status!=PN_OK)return status;pn_font_set_close(&candidate);
    a->global_fonts=*prefs;a->global_pending=true;status=global_write(a,prefs);if(status==PN_OK)a->global_pending=false;return status;
}
pn_status_t pn_epub_app_font_cancel(pn_epub_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;if(now<a->last_now)return PN_INVALID;
    if(!a->font_preview)return pn_epub_app_step(app,PN_APP_OPEN,now,present,ctx);
    if(a->font_pending){pn_status_t status=font_write(a,&a->before_fonts);if(status!=PN_OK)return status;}
    pn_epub_location_t origin=a->font_origin;bool previous=a->font_use_draft;a->font_use_draft=false;font_metadata_reset(a);pn_status_t status=font_relayout(a);if(status==PN_OK)status=pn_epub_app_jump(app,&origin,now,present,ctx);
    if(a->last_confirmed){pn_font_set_close(&a->font_draft);a->font_preview=false;a->font_pending=false;return status;}
    a->font_use_draft=previous;font_metadata_reset(a);pn_status_t restored=font_relayout(a);return restored!=PN_OK?restored:status;
}

static pn_status_t sample_read(void *ctx,uint64_t at,uint8_t *out,size_t cap,size_t *n){const char *s=ctx;size_t length=strlen(s);if(at>length)return PN_INVALID;size_t count=length-(size_t)at;if(count>cap)count=cap;memcpy(out,s+at,count);*n=count;return PN_OK;}
pn_status_t pn_epub_app_fonts_get(pn_epub_app_t *app,pn_font_preferences_t *out,char *directory,size_t capacity){
    if(!app || !app->impl || !out || !directory || !capacity)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;
    if(!a->fonts_known){pn_font_preferences_t p={0};pn_status_t status=PN_OK;if(*a->boot_primary)status=pn_font_reference_capture(a->pool,a->media,&a->book_lease,a->boot_primary,&p.primary);if(status==PN_OK && *a->boot_fallback)status=pn_font_reference_capture(a->pool,a->media,&a->book_lease,a->boot_fallback,&p.fallback);if(status!=PN_OK)return status;a->live_fonts=p;a->fonts_known=true;}
    const pn_font_preferences_t *p=a->font_use_draft?&a->draft_fonts:&a->live_fonts;const char *path=p->primary.kind==PN_FONT_FILE?p->primary.path:p->fallback.kind==PN_FONT_FILE?p->fallback.path:NULL;
    char folder[PN_FONT_REFERENCE_PATH_MAX];if(path){strcpy(folder,path);char *slash=strrchr(folder,'/');if(!slash)return PN_INVALID;if(slash==folder)slash[1]=0;else *slash=0;}else{
#ifdef ESP_PLATFORM
        strcpy(folder,PN_SD_MOUNT "/" PN_SD_FONTS);
#else
        if(!getcwd(folder,sizeof folder))return PN_IO;
        size_t n=strlen(folder);if(n+11>=sizeof folder)return PN_LIMIT;strcat(folder,"/sim-fonts");
#endif
    }
    if(strlen(folder)>=capacity)return PN_LIMIT;
    strcpy(directory,folder);*out=*p;return PN_OK;
}
pn_status_t pn_epub_app_fonts_page(pn_epub_app_t *app,const char *directory,const char *cursor,bool reverse,pn_catalog_page_t *out){if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;return reverse?pn_catalog_font_page_before(a->media,&a->book_lease,directory,cursor,out):pn_catalog_font_page(a->media,&a->book_lease,directory,cursor,out);}
pn_status_t pn_epub_app_fonts_probe(pn_epub_app_t *app,const pn_catalog_item_t *item,pn_font_reference_t *ref,pn_font_info_t *info,unsigned *checked,unsigned *missing){
    if(!app || !app->impl || !item || !ref || !info || !checked || !missing || item->format!=PN_FILE_TTF)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;
    a->probed_valid=false;pn_font_asset_t asset={0};pn_status_t status=pn_font_asset_open(&asset,a->pool,a->media,&a->book_lease,item->path,item->size,a->style.pixels);pn_font_reference_t reference;pn_font_info_t metadata;unsigned absent=0;uint32_t points[128];size_t count=0;
    const char *text=pn_font_preview_text();pn_text_source_t source={(void *)text,strlen(text),sample_read,NULL};pn_text_reader_t reader;pn_text_char_t c;pn_status_t decoded=pn_text_open(&reader,&source,PN_TEXT_UTF8);if(decoded==PN_OK)while((decoded=pn_text_next(&reader,&c))==PN_OK){if(c.codepoint==10 || c.codepoint==32)continue;if(count>=128){decoded=PN_LIMIT;break;}points[count++]=c.codepoint;}
    if(status==PN_OK && decoded!=PN_EMPTY)status=decoded;
    if(status==PN_OK)status=pn_font_asset_sample(&asset,points,count,&absent);
    if(status==PN_OK)status=pn_font_asset_details(&asset,&reference,&metadata);
    (void)pn_font_asset_close(&asset);
    if(status==PN_OK){*ref=reference;*info=metadata;*checked=(unsigned)count;*missing=absent;a->probed=reference;a->probed_valid=true;a->probed_ticket=a->book_lease.ticket;}return status;
}
pn_font_t *pn_epub_app_body_font(const pn_epub_app_t *app){return app && app->impl?body((app_t *)app->impl):NULL;}

void pn_epub_app_refresh_period(pn_epub_app_t *app,unsigned pages){if(app && app->impl)((app_t *)app->impl)->refresh.period=pages>=1 && pages<=30?pages:14;}
void pn_epub_app_refresh_reset(pn_epub_app_t *app){if(app && app->impl)((app_t *)app->impl)->refresh.turns=0;}

pn_status_t pn_epub_app_book_display(pn_epub_app_t *app,pn_book_display_t *display){
    if(!app || !app->impl || !display)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_visible)return PN_EMPTY;
    pn_epub_info_t info;pn_status_t status=pn_epub_info(&a->epub,&info);if(status!=PN_OK)return status;
    _Static_assert(sizeof info.title==sizeof display->title && sizeof info.creator==sizeof display->author,"metadata size");
    memcpy(display->title,info.title,sizeof display->title);memcpy(display->author,info.creator,sizeof display->author);return PN_OK;
}

pn_status_t pn_epub_app_paper_context(pn_epub_app_t *app,pn_pool_t **pool,pn_media_t **media){if(!app || !app->impl || !pool || !media)return PN_INVALID;app_t *a=app->impl;*pool=a->pool;*media=a->media;return PN_OK;}

void pn_epub_app_recent_observer(pn_epub_app_t *app,pn_recent_observer_fn observer,void *ctx){
    if(!app || !app->impl)return;
    app_t *a=app->impl;a->recent_observer=observer;a->recent_observer_ctx=ctx;
}

pn_status_t pn_epub_app_index_step(pn_epub_app_t *app,pn_book_index_state_t *out){
    if(!app || !app->impl || !out)return PN_INVALID;
    if(pn_resume_pending(&((app_t *)app->impl)->resume) || pn_bootstrap_pending(&((app_t *)app->impl)->bootstrap))return PN_BUSY;
    app_t *a=app->impl;if(a->suspended || a->lost || a->style_preview || a->font_preview || a->style_pending || a->font_pending || a->global_pending)return PN_EMPTY;
    if(pn_epub_app_verify_pending(app)){pn_status_t verified=pn_epub_app_verify_step(app);return verified==PN_OK?PN_BUSY:verified;}
    pn_status_t s=index_layout(a);if(s!=PN_OK)return s;if(!pn_page_index_is_tf(&a->page_index) || a->build_failed)return PN_EMPTY;
    pn_book_index_state_t before;s=pn_page_index_build_state(&a->page_index,&before);if(s!=PN_OK)return s;*out=before;
    if(pn_page_index_build_saved(&a->page_index)){a->build_flushed=before.pages;a->build_flushing=false;if(before.complete){a->build_complete=true;return PN_OK;}}
    if(before.complete || before.pages-a->build_flushed>=PN_BOOK_INDEX_BATCH_PAGES)a->build_flushing=true;
    if(a->build_flushing){
        pn_profile_span_t span;pn_profile_begin(&span,a->pool,"index.store");s=pn_page_index_flush(&a->page_index,true);pn_profile_end(&span,s);
        if(s==PN_OK){a->build_flushing=false;a->build_flushed=before.pages;a->build_complete=before.complete;return before.complete?PN_OK:PN_BUSY;}
        if(s==PN_BUSY || s==PN_CANCELLED)return s;
        a->build_failed=true;return s==PN_EMPTY?PN_IO:s;
    }
    if(!a->build_metrics){(void)pn_font_index_metrics(body(a));a->build_metrics=true;}
    pn_book_index_state_t next=before;
    s=pn_epub_reader_index_step(&a->reader,&next);
    if(s==PN_OK){s=pn_page_index_build_advance(&a->page_index,&before,&next);if(s==PN_STALE_JOB){a->build_flushed=0;s=PN_BUSY;}else if(s==PN_OK){*out=next;s=PN_BUSY;}}
    if(s!=PN_BUSY && s!=PN_CANCELLED)a->build_failed=true;
    return s;
}

bool pn_epub_app_index_pending(const pn_epub_app_t *app){
    if(!app || !app->impl)return false;
    const app_t *a=app->impl;
    return a->persistent && pn_page_index_tf_directory() && !a->suspended && !a->style_preview && !a->font_preview && !a->style_pending && !a->font_pending && (a->index_generation!=a->token.generation || (!a->build_complete && !a->build_failed));
}

pn_status_t pn_epub_app_word_at(pn_epub_app_t *app,int x,int y,char out[][PN_DICT_WORD_MAX],size_t max_out,size_t *count_out){
    if(count_out)*count_out=0;
    if(!app || !app->impl || !out || !max_out)return PN_INVALID;
    app_t *a=app->impl;
    if(a->lost || a->suspended || !a->has_visible || a->style_preview || a->font_preview)return PN_EMPTY;
    if(!a->page.valid || !a->page.count){
        pn_epub_measure_t measure={a,glyph,image_size,heading_match};
        const pn_xhtml_position_t *start=a->visible.location.position.element?&a->visible.location.position:NULL;
        pn_status_t ps=pn_epub_page_prepare(a->pool,&a->epub,a->visible.location.path,a->salt,start,&a->layout,&measure,&a->page);
        if(ps!=PN_OK || !a->page.valid || !a->page.count)return PN_EMPTY;
    }
    int vx,vy;pn_flow_hit(&a->style,x,y,&vx,&vy);
    if(vx<-24 || vx>a->layout.width+24 || vy<-24 || vy>a->layout.height+24)return PN_EMPTY;
    const pn_epub_page_node_t *nodes=a->page.nodes;size_t total=a->page.count;
    int best_bl=INT_MIN,best_dy=INT_MAX,best_px=a->style.pixels;
    for(size_t i=0;i<total;i++){
        if(nodes[i].image_index!=UINT_MAX)continue;
        uint32_t cp=nodes[i].codepoint;if(!cp || cp==10 || cp==9 || cp==' ' || cp==0x3000)continue;
        int px=nodes[i].metrics.pixels>0?nodes[i].metrics.pixels:a->style.pixels;
        int cy=nodes[i].baseline-px*3/8;
        int dy=vy-cy;if(dy<0)dy=-dy;
        if(dy<best_dy){best_dy=dy;best_bl=nodes[i].baseline;best_px=px;}
    }
    int row_tol=a->layout.line_height>best_px?a->layout.line_height:best_px;
    if(best_bl==INT_MIN || best_dy>row_tol)return PN_EMPTY;
    uint32_t line_cps[256];size_t line_len=0,tap_idx=0;int best_dx=INT_MAX;
    for(size_t i=0;i<total && line_len<256;i++){
        if(nodes[i].image_index!=UINT_MAX)continue;
        int db=nodes[i].baseline-best_bl;if(db<-4 || db>4)continue;
        uint32_t cp=nodes[i].codepoint;if(!cp || cp==10 || cp==9)continue;
        int x0=nodes[i].x_64/64,x1=(nodes[i].x_64+nodes[i].metrics.advance_64+63)/64;
        int dx=(vx<x0)?(x0-vx):(vx>x1)?(vx-x1):0;
        if(dx<best_dx){best_dx=dx;tap_idx=line_len;}
        line_cps[line_len++]=cp;
    }
    if(!line_len || best_dx>best_px*2)return PN_EMPTY;
    if((line_cps[tap_idx]==' ' || line_cps[tap_idx]==0x3000)){
        if(tap_idx+1<line_len && line_cps[tap_idx+1]!=' ' && line_cps[tap_idx+1]!=0x3000)tap_idx++;
        else if(tap_idx>0 && line_cps[tap_idx-1]!=' ' && line_cps[tap_idx-1]!=0x3000)tap_idx--;
    }
    size_t n=pn_stardict_extract_candidates(line_cps,line_len,tap_idx,out,max_out);
    if(count_out)*count_out=n;
    return n?PN_OK:PN_EMPTY;
}

static size_t encode_utf8_cp(uint32_t cp,char out[4]){
    if(cp<0x80u){out[0]=(char)cp;return 1;}
    if(cp<0x800u){out[0]=(char)(0xc0u|(cp>>6));out[1]=(char)(0x80u|(cp&0x3fu));return 2;}
    if(cp<0x10000u){out[0]=(char)(0xe0u|(cp>>12));out[1]=(char)(0x80u|((cp>>6)&0x3fu));out[2]=(char)(0x80u|(cp&0x3fu));return 3;}
    out[0]=(char)(0xf0u|(cp>>18));out[1]=(char)(0x80u|((cp>>12)&0x3fu));out[2]=(char)(0x80u|((cp>>6)&0x3fu));out[3]=(char)(0x80u|(cp&0x3fu));return 4;
}

pn_status_t pn_epub_app_footnote_at(pn_epub_app_t *app,int x,int y,pn_epub_footnote_t *meta,char *text,size_t text_cap,size_t *text_len){
    if(text_len)*text_len=0;
    if(!app || !app->impl || !meta || !text || text_cap<2)return PN_INVALID;
    app_t *a=app->impl;
    if(a->lost || a->suspended || !a->has_visible || a->style_preview || a->font_preview)return PN_EMPTY;
    if(!a->page.valid || !a->page.count){
        // 续读帧没有节点时，仅可能含链接的章节需要为点按恢复布局。/ Rehydrate a frozen page for a tap only if the chapter may contain links.
        const pn_xhtml_dependencies_t *deps=chapter_dependencies(a,a->visible.location.path);
        if(deps && !deps->links)return PN_EMPTY;
        pn_epub_measure_t measure={a,glyph,image_size,heading_match};
        const pn_xhtml_position_t *start=a->visible.location.position.element?&a->visible.location.position:NULL;
        pn_status_t ps=pn_epub_page_prepare(a->pool,&a->epub,a->visible.location.path,a->salt,start,&a->layout,&measure,&a->page);
        if(ps!=PN_OK || !a->page.valid || !a->page.count)return PN_EMPTY;
    }
    if(!a->page.link_count)return PN_EMPTY;
    int top_margin=pn_style_body_top(&a->style);
    int vx,vy;pn_flow_hit(&a->style,x,y,&vx,&vy);
    if(vx<-28 || vx>a->layout.width+28 || vy<-28 || vy>a->layout.height+28)return PN_EMPTY;
    size_t best_idx=SIZE_MAX,best_s=0,best_e=0;
    int best_dist=INT_MAX,best_cy=y;
    for(size_t i=0;i<a->page.link_count;i++){
        size_t s=0,e=0;
        if(!footnote_link_qualifies(&a->page,&a->page.links[i],&s,&e))continue;
        int x0=INT_MAX,y0=INT_MAX,x1=INT_MIN,y1=INT_MIN;
        for(size_t k=s;k<e;k++){
            const pn_epub_page_node_t *nd=&a->page.nodes[k];
            int nx0=nd->x_64/64,nx1=(nd->x_64+nd->metrics.advance_64+63)/64;
            int ny0,ny1;
            if(nd->image_index!=UINT_MAX && nd->image_index<a->page.image_count){
                int ih=a->page.images[nd->image_index].height;
                ny0=nd->baseline-ih;ny1=nd->baseline;
            }else{
                int bl=node_draw_baseline(a,nd);
                int asc=nd->metrics.ascent>0?nd->metrics.ascent:(nd->metrics.pixels>0?nd->metrics.pixels*4/5:a->style.pixels*4/5);
                int dsc=nd->metrics.descent>0?nd->metrics.descent:4;
                ny0=bl-asc;ny1=bl+dsc;
            }
            if(nx0<x0)x0=nx0;
            if(nx1>x1)x1=nx1;
            if(ny0<y0)y0=ny0;
            if(ny1>y1)y1=ny1;
        }
        if(x0>x1 || y0>y1)continue;
        // 扩展小上标热区至至少 56x56px（每侧至少留 16px 容差），提升墨水屏手指点按成功率。
        // Expand compact superscript hit boxes to at least 56x56 px (>=16 px margin per side) for reliable finger taps.
        int pad_x=16,pad_y=16;
        if((x1-x0)+2*pad_x<56)pad_x=(56-(x1-x0)+1)/2;
        if((y1-y0)+2*pad_y<56)pad_y=(56-(y1-y0)+1)/2;
        if(vx<x0-pad_x || vx>x1+pad_x || vy<y0-pad_y || vy>y1+pad_y)continue;
        int cx=(x0+x1)/2,cy=(y0+y1)/2;
        int dx=vx-cx,dy=vy-cy;
        int dist=dx*dx+dy*dy;
        if(dist<best_dist){best_dist=dist;best_idx=i;best_s=s;best_e=e;best_cy=a->style.vertical?pn_flow_top(&a->style)+cx:top_margin+cy;}
    }
    if(best_idx==SIZE_MAX)return PN_EMPTY;
    const pn_epub_page_link_t *lk=&a->page.links[best_idx];
    pn_xhtml_footnote_info_t info={0};size_t got=0;
    pn_status_t st=pn_xhtml_footnote(a->pool,&a->epub,lk->path,lk->fragment,a->salt,text,text_cap,&got,&info);
    if(st!=PN_OK && st!=PN_EMPTY)return st;
    size_t spine_idx=0;
    bool can_jump=st==PN_OK && info.found && !info.hidden && pn_epub_spine_find(&a->epub,lk->path,&spine_idx)==PN_OK;
    if(st==PN_EMPTY || got==0){
        if(!lk->is_note && !can_jump)return PN_EMPTY;
        const char *fallback="未找到对应注释内容";
        size_t flen=strlen(fallback);
        if(flen>=text_cap)flen=text_cap-1;
        memcpy(text,fallback,flen);text[flen]=0;got=flen;
    }
    memset(meta,0,sizeof *meta);
    size_t ll=0;
    for(size_t k=best_s;k<best_e && ll+5<sizeof meta->label;k++){
        const pn_epub_page_node_t *nd=&a->page.nodes[k];
        if(nd->image_index!=UINT_MAX)continue;
        if(!ll && (nd->codepoint==' ' || nd->codepoint=='\t'))continue;
        char u[4];size_t un=encode_utf8_cp(nd->codepoint,u);
        if(ll+un>=sizeof meta->label)break;
        memcpy(meta->label+ll,u,un);ll+=un;
    }
    while(ll>0 && (meta->label[ll-1]==' ' || meta->label[ll-1]=='\t'))ll--;
    meta->label[ll]=0;
    strcpy(meta->path,lk->path);
    strcpy(meta->fragment,lk->fragment);
    meta->anchor=info.anchor;
    meta->marker_y=best_cy;
    meta->can_jump=can_jump;
    meta->truncated=info.truncated;
    meta->explicit_note=lk->is_note;
    if(text_len)*text_len=got;
    return PN_OK;
}

pn_status_t pn_epub_app_footnote_jump(pn_epub_app_t *app,const pn_epub_footnote_t *note,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !note || !note->path[0] || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->lost)return PN_STALE_MEDIA;
    if(!a->has_visible)return PN_EMPTY;
    pn_epub_progress_t before=a->visible;
    pn_epub_location_t at={.version=PN_XHTML_LOCATOR_VERSION,.chapter_start=!note->fragment[0]};
    if(strlen(note->path)>=sizeof at.path)return PN_LIMIT;
    strcpy(at.path,note->path);
    if(note->fragment[0]){
        pn_status_t status=pn_xhtml_anchor(a->pool,&a->epub,note->path,note->fragment,a->salt,&at.position);
        if(status!=PN_OK)return status;
    }
    a->bookmark_navigation=true;
    pn_status_t status=pn_epub_app_jump(app,&at,now,present,ctx);
    a->bookmark_navigation=false;
    // 策略 A：仅在尚未记录返回点时锁定最初阅读正文页，避免多次前往脚注覆盖原页。
    // Strategy A: lock the earliest reading origin on the first jump so repeated footnote jumps never overwrite it.
    if(a->last_confirmed){
        if(!a->has_bookmark_origin){a->bookmark_origin=before;a->has_bookmark_origin=true;}
        a->footnote_origin=true;
    }
    return status;
}

static bool epub_hl_is_end(uint32_t cp){
    return cp==0x3002u || cp==0xff01u || cp==0xff1fu || cp==0xff1bu || cp=='.' || cp=='!' || cp=='?' || cp==';' || cp==10;
}
static bool epub_hl_is_close_quote(uint32_t cp){
    return cp==0x201du || cp==0x2019u || cp==0x300du || cp==0x300fu || cp==0xff09u || cp=='"' || cp=='\'' || cp==')';
}
static pn_status_t epub_glyph_at(app_t *a,int x,int y,size_t *index){
    if(a->lost || a->suspended || !a->has_visible || a->style_preview || a->font_preview)return PN_EMPTY;
    if(!a->page.valid || !a->page.count){
        pn_epub_measure_t measure={a,glyph,image_size,heading_match};
        const pn_xhtml_position_t *start=a->visible.location.position.element?&a->visible.location.position:NULL;
        pn_status_t ps=pn_epub_page_prepare(a->pool,&a->epub,a->visible.location.path,a->salt,start,&a->layout,&measure,&a->page);
        if(ps!=PN_OK || !a->page.valid || !a->page.count)return PN_EMPTY;
    }
    int vx,vy;pn_flow_hit(&a->style,x,y,&vx,&vy);
    if(vx<-24 || vx>a->layout.width+24 || vy<-24 || vy>a->layout.height+24)return PN_EMPTY;
    const pn_epub_page_node_t *nodes=a->page.nodes;size_t total=a->page.count;
    size_t best=SIZE_MAX;int best_dist=INT_MAX;
    for(size_t i=0;i<total;i++){
        if(nodes[i].image_index!=UINT_MAX)continue;
        uint32_t cp=nodes[i].codepoint;if(!cp || cp==10 || cp==9 || cp==' ' || cp==0x3000)continue;
        int px=nodes[i].metrics.pixels>0?nodes[i].metrics.pixels:a->style.pixels;
        int x0=nodes[i].x_64/64,x1=(nodes[i].x_64+nodes[i].metrics.advance_64+63)/64;
        int cy=nodes[i].baseline-px*3/8;
        int dx=(vx<x0)?(x0-vx):(vx>x1)?(vx-x1):0;
        int dy=vy-cy;if(dy<0)dy=-dy;
        int d=dx+dy*2;
        if(dy<=a->layout.line_height && dx<=px*2 && d<best_dist){best_dist=d;best=i;}
    }
    if(best==SIZE_MAX)return PN_EMPTY;
    *index=best;return PN_OK;
}
static pn_status_t epub_range(app_t *a,int x,int y,int ex,int ey,bool dragged,pn_highlight_t *cand,pn_frame_t *mark){
    size_t best,last;pn_status_t status=epub_glyph_at(a,x,y,&best);if(status!=PN_OK)return status;
    const pn_epub_page_node_t *nodes=a->page.nodes;size_t total=a->page.count;
    size_t s=best,e=best+1;
    if(dragged){
        status=epub_glyph_at(a,ex,ey,&last);if(status!=PN_OK)return status;
        s=best<last?best:last;e=(best>last?best:last)+1;
    }else{
        uint32_t elem=nodes[best].position.element;
        while(s>0 && nodes[s-1].image_index==UINT_MAX && nodes[s-1].position.element==elem && !epub_hl_is_end(nodes[s-1].codepoint))s--;
        while(s<e && (nodes[s].codepoint==' ' || nodes[s].codepoint==0x3000 || nodes[s].codepoint==10 || nodes[s].codepoint==9))s++;
        while(e<total && nodes[e].image_index==UINT_MAX && nodes[e].position.element==elem && !epub_hl_is_end(nodes[e-1].codepoint))e++;
        while(e<total && nodes[e].image_index==UINT_MAX && nodes[e].position.element==elem && epub_hl_is_close_quote(nodes[e].codepoint))e++;
        while(e>s && (nodes[e-1].codepoint==10 || nodes[e-1].codepoint==9 || nodes[e-1].codepoint==' '))e--;
    }
    if(s>=e)return PN_EMPTY;
    if(mark){
        pn_frame_t region=pn_flow_view(mark,&a->style);
        for(size_t i=s;i<e;i++){
            if(nodes[i].image_index!=UINT_MAX)continue;
            int w=(nodes[i].metrics.advance_64+63)/64;
            if(w>0)pn_flow_rect(&region,a->style.vertical,nodes[i].x_64/64,nodes[i].baseline+2,w,2,2);
        }
    }
    memset(cand,0,sizeof *cand);
    cand->book=a->book;cand->is_epub=true;
    cand->start=pn_highlight_epub_key(nodes[s].position.element,nodes[s].position.offset);
    cand->end=pn_highlight_epub_key(nodes[e-1].position.element,nodes[e-1].position.offset);
    cand->start_run=nodes[s].position.run;
    cand->end_run=nodes[e-1].position.run;
    {size_t plen=strnlen(a->visible.location.path,sizeof cand->path-1);memcpy(cand->path,a->visible.location.path,plen);cand->path[plen]=0;}
    size_t len=0;
    for(size_t i=s;i<e && len+5<sizeof cand->text;i++){
        uint32_t cp=nodes[i].codepoint;if(nodes[i].image_index!=UINT_MAX || !cp || cp==10 || cp==9)continue;
        char u[4];size_t un=encode_utf8_cp(cp,u);
        if(len+un>=sizeof cand->text)break;
        memcpy(cand->text+len,u,un);len+=un;
    }
    if(len>=sizeof cand->text)len=sizeof cand->text-1;
    cand->text[len]=0;
    cand->text_hash=dragged?0:pn_highlight_text_hash(cand->text);
    return len?PN_OK:PN_EMPTY;
}
static pn_status_t epub_sentence_at(app_t *a,int x,int y,pn_highlight_t *cand){return epub_range(a,x,y,x,y,false,cand,NULL);}
pn_status_t pn_epub_app_select_text(pn_epub_app_t *app,int x,int y,int ex,int ey,pn_highlight_t *out,pn_frame_t *overlay){
    return app && app->impl && out?epub_range(app->impl,x,y,ex,ey,true,out,overlay):PN_INVALID;
}
pn_status_t pn_epub_app_highlight_at(pn_epub_app_t *app,int x,int y,bool *highlighted){
    if(highlighted)*highlighted=false;
    if(!app || !app->impl || !highlighted)return PN_INVALID;
    app_t *a=app->impl;pn_highlight_t cand;
    pn_status_t s=epub_sentence_at(a,x,y,&cand);if(s!=PN_OK)return s;
    *highlighted=pn_epub_app_selection_highlighted(app,&cand);return PN_OK;
}
bool pn_epub_app_selection_highlighted(pn_epub_app_t *app,const pn_highlight_t *range){
    if(!app || !app->impl || !range)return false;
    app_t *a=app->impl;
    for(size_t i=0;i<a->highlight_count;i++)if(pn_highlight_matches(&a->highlights[i],range))return true;
    return false;
}
pn_status_t pn_epub_app_highlight_toggle(pn_epub_app_t *app,int x,int y,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap){
    if(added)*added=false;
    if(excerpt && excerpt_cap)excerpt[0]=0;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_highlight_t cand;pn_status_t s=epub_sentence_at(a,x,y,&cand);if(s!=PN_OK)return s;
    return pn_epub_app_toggle_selection(app,&cand,now,present,ctx,added,excerpt,excerpt_cap);
}
pn_status_t pn_epub_app_toggle_selection(pn_epub_app_t *app,const pn_highlight_t *selection,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap){
    if(added)*added=false;
    if(excerpt && excerpt_cap)excerpt[0]=0;
    if(!app || !app->impl)return PN_INVALID;
    if(!selection)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    if(memcmp(&selection->book,&a->book,sizeof a->book))return PN_STALE_JOB;
    pn_status_t s;
    pn_highlights_t hl;s=pn_highlights_init(&hl,&a->state,&a->state_lease,a->state_directory,&a->book);if(s!=PN_OK)return s;
    bool did_add=false;uint64_t hid=0;
    s=pn_highlights_toggle(&hl,selection,&did_add,&hid);if(s!=PN_OK)return s;
    epub_highlights_reload(a);
    pn_page_bitmap_invalidate(&a->bitmap);a->first_paint.ready=false;a->force_full=true;
    if(added)*added=did_add;
    if(excerpt && excerpt_cap)snprintf(excerpt,excerpt_cap,"%s",selection->text);
    if(present)s=pn_epub_app_step(app,PN_APP_OPEN,now,present,ctx);
    return s;
}
pn_status_t pn_epub_app_highlight_list(pn_epub_app_t *app,uint64_t after,pn_highlight_t *items,size_t capacity,size_t *count,bool *more){
    if(count)*count=0;
    if(more)*more=false;
    if(!app || !app->impl || !count || !more)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_highlights_t hl;pn_status_t s=pn_highlights_init(&hl,&a->state,&a->state_lease,a->state_directory,&a->book);
    return s==PN_OK?pn_highlights_list(&hl,after,items,capacity,count,more):s;
}
pn_status_t pn_epub_app_highlight_delete(pn_epub_app_t *app,uint64_t id){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_highlights_t hl;pn_status_t s=pn_highlights_init(&hl,&a->state,&a->state_lease,a->state_directory,&a->book);
    if(s==PN_OK)s=pn_highlights_delete(&hl,id);
    if(s==PN_OK){epub_highlights_reload(a);pn_page_bitmap_invalidate(&a->bitmap);a->force_full=true;}
    return s;
}
pn_status_t pn_epub_app_highlight_jump(pn_epub_app_t *app,uint64_t id,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;if(a->lost)return PN_STALE_MEDIA;
    pn_highlights_t hl;pn_status_t s=pn_highlights_init(&hl,&a->state,&a->state_lease,a->state_directory,&a->book);if(s!=PN_OK)return s;
    pn_highlight_t item;s=pn_highlights_get(&hl,id,&item);if(s!=PN_OK)return s;
    if(!item.path[0])return PN_INVALID;
    bool has_before=a->has_visible || a->has_restore;
    pn_epub_progress_t before=a->has_visible?a->visible:a->restored;
    uint32_t elem=pn_highlight_epub_element(item.start),off=pn_highlight_epub_offset(item.start);
    pn_epub_location_t at={
        .version=PN_XHTML_LOCATOR_VERSION,
        .chapter_start=elem==0,
        .position={.element=elem,.run=item.start_run,.offset=off,.kind=elem?PN_XHTML_TEXT_POSITION:PN_XHTML_ELEMENT}
    };
    snprintf(at.path,sizeof at.path,"%s",item.path);
    // 无损预览跳转：保留磁盘原阅读进度与最近记录，首次跳转锁定原进度返回点。
    // Lossless preview jump: preserve persisted reading progress/recents and lock the original reading anchor on first jump.
    bool prev_preview=a->highlight_preview;
    a->highlight_preview=true;
    a->bookmark_navigation=has_before || a->has_bookmark_origin;
    s=pn_epub_app_jump(app,&at,now,present,ctx);
    // 兼容旧版 v1 摘录（未保存 run）：精确文本定位失效时回退到所在段落元素首部。
    // Legacy v1 compatibility (missing run): fall back to the containing element start if exact text position fails.
    if(s==PN_INVALID && elem){
        at.position=(pn_xhtml_position_t){.element=elem,.run=0,.offset=0,.kind=PN_XHTML_ELEMENT};
        s=pn_epub_app_jump(app,&at,now,present,ctx);
    }
    a->bookmark_navigation=false;
    if(a->last_confirmed){
        if(!a->has_bookmark_origin && has_before){a->bookmark_origin=before;a->has_bookmark_origin=true;}
        a->footnote_origin=false;
    }else{
        a->highlight_preview=prev_preview;
    }
    return s;
}
