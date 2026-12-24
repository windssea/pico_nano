/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：同源TXT应用控制器，连接文件、字体、显示确认与保存。
 * English: shared TXT application controller connecting files, fonts, presentation confirmation and saving.
 * 冻结：一个owner；不格式化，不执行硬件电源操作；关闭失败保留会话。
 * Frozen: one owner; no formatting or hardware power operations; retain session on close failure.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_dual_trace.h"
#include "pn_body_render.h"
#include "pn_chapter_pages.h"
#include "pn_chapter_art.h"
#include "pn_profile.h"
#include "pn_resume.h"
#include "pn_reader_app.h"
#include "pn_layout_profiles.h"
#include "pn_refresh_policy.h"
#include "pn_paper.h"
#include "pn_sd_layout.h"
#include "pn_widgets.h"
#include "pn_font_chain.h"
#include "pn_style_fonts.h"
#include "pn_font_preferences.h"
#include "pn_font_set.h"
#include "pn_font_preview.h"
#include "pn_reader_chrome.h"
#include "pn_vertical.h"
#include "pn_first_paint.h"
#include "pn_builtin_art.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__GNUC__) || defined(__clang__)
#define PN_NOINLINE __attribute__((noinline))
#else
#define PN_NOINLINE
#endif
typedef struct {
    pn_resume_t resume; ///< 空闲借帧落盘，下一页由pin保护 / Idle frame borrow, with next-page pin protection
    pn_book_id_t resume_key;pn_style_t resume_style; ///< 布局与完整绘制身份 / Layout and complete visual identity
    bool resume_key_valid,resume_bound,resume_dirty,resume_next_dirty; ///< 绑定与待写槽 / Binding and pending slots
    bool resume_pixels_ready,resume_good; ///< 本次恢复候选及完整绘制资格 / Restored candidate and complete-render eligibility
    unsigned resume_missing,resume_pixels; ///< 页脚复画所需字形状态 / Glyph state needed to repaint chrome
    pn_w_status_snapshot_t status; ///< 当前帧的状态带，热恢复未变时不重画 / Status band in the current frame; unchanged warm restores never redraw it
    pn_pool_t *pool;
    pn_media_t local_media,state_media;
    pn_media_t *book_media;
    pn_media_lease_t book_lease,font_lease,fallback_lease,state_lease;
    pn_text_file_t book_file,font_file,fallback_file;
    pn_font_t body,ui,metadata;
    pn_font_chain_t chain;
    pn_style_fonts_t special_fonts; ///< 标题和引号字体 / Title and quote fonts
    pn_font_set_t font_live,font_draft;pn_font_t *managed_body;pn_font_chain_t *managed_chain;
    bool font_use_draft,font_preview,font_pending,font_render,global_pending;
    char boot_primary[PN_FONT_REFERENCE_PATH_MAX],boot_fallback[PN_FONT_REFERENCE_PATH_MAX];pn_font_preferences_t live_fonts;bool fonts_known,font_inherited;
    pn_font_preferences_t draft_fonts,pending_fonts,pending_record,before_fonts,global_fonts;uint64_t font_origin;
    pn_text_source_t font_source;
    bool external_font,metadata_tried,font_unavailable;
    pn_frame_t frame;
    pn_page_bitmap_t bitmap; ///< 独立邻页帧，由产品owner小步绘制 / Independent neighbor frame painted incrementally by the product owner
    pn_reader_anchor_t bitmap_anchor; ///< 像素对应的完整页边界 / Complete page boundaries represented by the pixels
    pn_job_token_t bitmap_token; ///< 像素的会话/排版代次 / Pixel session/layout generation
    int bitmap_guide; ///< 分片间保留阅读线基线 / Guide baseline retained between chunks
    uint8_t *pixels;
    pn_page_glyph_t *glyphs;
    pn_page_glyph_t *pane2_glyphs; ///< 横屏双栏第二栏字形池（按需分配，2048上限）/ Lazy glyph pool for landscape dual-column pane 2 (cap 2048)
    pn_text_page_t pane2;          ///< 横屏双栏后读栏（横排=右栏，竖排=左栏）/ Second logical pane in dual-column spread
    pn_reader_anchor_t spread_prev[64]; ///< 双栏翻页历史栈（冷回翻退回双页逆推）/ Spread turn history stack (cold back-turn walks back 2 panes)
    size_t spread_prev_count;
    uint64_t spread_end;           ///< 当前双栏整屏末字节偏移 / End byte offset of visible spread
    bool spread_full_opener;       ///< 横排双栏章首通栏标题激活 / Full-width chapter opener active in horizontal dual spread
    int spread_opener_h;           ///< 通栏章头预留高度（像素）/ Reserved height for full-width chapter opener (px)
    char spread_opener_title[128]; ///< 通栏章头标题文案 / Title text of full-width chapter opener
    pn_display_t display;
    pn_reader_t reader;
    pn_page_index_t page_index;uint32_t index_generation;uint32_t build_flushed;bool build_flushing,build_failed,build_complete,build_metrics; ///< 分批编译收口及本代失败退避 / Batched compiler draining and per-layout failure backoff
    pn_reader_anchor_t checkpoints[512];size_t checkpoint_count;
    /// 快开后的后台完整复核：先字体后正文，完成前身份暂用最近记录 / Background full verification after fast opening: font first, then body text, using the recent-record identity meanwhile
    pn_text_file_verify_t verify;bool verify_font,verify_book;void *verify_font_handle;pn_book_id_t font_expected;
    pn_text_source_t book_source;pn_text_encoding_t opened_encoding;
    pn_reader_anchor_t verify_points[512];size_t verify_count;
    pn_save_policy_t save;
    pn_journal_files_t journal;
    pn_journal_io_t io;
    pn_journal_files_t style_files;
    pn_journal_io_t style_io;
    pn_journal_files_t sbar_files; ///< 单书独立状态栏日志文件 / Per-book status bar journal files
    pn_journal_io_t sbar_io; ///< 单书独立状态栏日志 IO / Per-book status bar journal I/O
    pn_status_bar_prefs_t book_status_bar; ///< 本书独立状态栏配置 / Per-book status bar configuration
    pn_status_bar_prefs_t applied_status_bar; ///< 当前视口排版时生效的状态栏快照 / Effective status bar snapshot used for current layout
    pn_style_t style,saved_style;
    int chrome_top; ///< 当前已排版视口对应的顶边偏移 / Body top inset matching the active layout
    bool style_preview,style_pending,draft_render,style_inherited,status_bar_inherited;
    uint64_t style_origin;
    pn_txt_progress_t restored;
    pn_book_id_t book;
    char state_directory[301];
    char book_path[PN_RECENT_PATH_MAX];
    char footer_chapter[128]; ///< 最近识别到的TXT章节名，供页脚显示 / Latest detected TXT chapter heading for footer display
    pn_layout_bank_t book_bank,global_bank; ///< 开书时选定的配置组 / Layout selectors for this open
    pn_chapter_pages_t numbering;
    unsigned chapter_page;
    int chapter_basis; ///< 当前页的单章进度 / Prepared chapter progress for this page
    uint64_t section_begin,section_end; ///< 当前 TXT 章的字节范围 / Byte range of the current TXT chapter
    uint64_t footer_chapter_end; ///< 已扫描过的TXT页尾位置 / End offset of the last TXT page scanned for chapter headings
    pn_status_t recent_status;
    pn_recent_observer_fn recent_observer;void *recent_observer_ctx; ///< 借用已保存快照的同步接收者 / Synchronous receiver of a borrowed saved snapshot
    bool recent_recorded;
    uint16_t recent_basis; ///< 最后确认的正常阅读页，摘录预览保留原值 / Last confirmed reading page, preserved during excerpt previews
    bool recent_pending;uint64_t recent_due; ///< 首屏只标记近期记录，空闲或安全出口写入 / First display only marks recents dirty; write when idle or at safe exits
    pn_txt_progress_t bookmark_origin;
    bool has_bookmark_origin,highlight_preview,last_confirmed;
    pn_reader_overlay_fn font_view;void *font_view_ctx; ///< 仅本次字体事务借用的目标页 / Destination page borrowed only during this font transaction
    pn_reader_overlay_fn sheet_paint;void *sheet_ctx; ///< 仅本次半屏实时微调借用的叠层绘制 / Bottom half-sheet callback borrowed only during live preview
    pn_reader_body_layer_t body_layer; ///< 控制层借用的常驻正文叠层 / Persistent body decoration borrowed from the controller
    uint64_t last_now;
    bool suspended; ///< 保留已确认正文的热挂起 / Warm suspension retaining confirmed text
    bool unshown_layout; ///< 本应用拥有尚未显示的首屏候选，不代表已阅读 / This app owns an unshown first-page candidate, never a reading confirmation
    pn_first_paint_t first_paint; ///< 借原帧准备首屏正文，不持有额外像素 / First body preparation borrowing the original frame without extra pixels
    bool persistent,has_restore,media_lost,force_full;
    pn_refresh_policy_t refresh;pn_paper_t paper;
    pn_highlight_t *highlights;size_t highlight_count; ///< 按需缓存的本书有效高亮，无摘录时不占内存 / Lazy-loaded live highlights (NULL when none)
    pn_font_reference_t probed;bool probed_valid;uint64_t probed_ticket; ///< 本会话同一READ租约下刚由探查完整校验的字体引用，应用时免重复整文件SHA / Font reference fully verified by this session's probe under the same READ lease, letting apply skip a second whole-file SHA
    /* 串行单owner紧凑暂存区：把大型字体/日志结构体移出任务栈同时复用互斥槽位，保持低池内存峰值。
     * Serialized single-owner compact scratch: moves large font/journal structs off the task stack while aliasing mutually exclusive slots to keep pool peak low. */
    union { pn_journal_files_t files; char folder[PN_FONT_REFERENCE_PATH_MAX]; } font_io_scratch;
    pn_font_preferences_t font_scratch;
    pn_font_set_t font_tx_prev;
    const pn_font_preferences_t *font_tx_prefs;
    uint64_t font_tx_origin,font_tx_target;
    int8_t font_tx_inherit;
    bool font_tx_old_use;
} app_t;
static const pn_font_preferences_t FONT_INHERIT_RECORD={.inherit=true};
/// 输入/挂起放弃未提交包后，原页有效时只重试对应槽。/ After input/suspend cancels an uncommitted package, retry only its slot while the page remains valid.
static void resume_retry_slot(app_t *a,int slot){if(slot==0)a->resume_dirty=true;else if(slot==1)a->resume_next_dirty=true;}
static void resume_abort_retry(app_t *a){resume_retry_slot(a,pn_resume_pending_slot(&a->resume));pn_resume_abort(&a->resume);}
static pn_font_set_t *font_set(app_t *a){return a->font_use_draft?&a->font_draft:a->font_live.impl?&a->font_live:NULL;}
static pn_font_t *body(app_t *a){return font_set(a)?a->managed_body:&a->body;}
static pn_font_chain_t *chain(app_t *a){return font_set(a)?a->managed_chain:&a->chain;}
static pn_status_t ensure_size(app_t *a,int pixels){
    pn_font_set_t *set=font_set(a);if(set)return pn_font_set_ensure(set,pixels,&a->managed_body,&a->managed_chain);
    if(!a->body.impl){pn_text_source_t source=a->external_font?a->font_source:pn_font_reading_source();return pn_font_open(&a->body,a->pool,&source,pixels);}return pn_font_size(&a->body,pixels);
}
/// 字号之外同步排版的合成字重；字重不参与分页。/ Besides size, apply the style's synthetic weight, which never affects pagination.
static pn_status_t ensure_body(app_t *a,int pixels){pn_status_t s=ensure_size(a,pixels);if(s==PN_OK)s=pn_font_weight(body(a),a->style.weight);if(s==PN_OK)s=pn_font_clarity(body(a),a->style.clarity);return s==PN_OK?pn_style_fonts_prepare(&a->special_fonts,&a->style,a->pool,a->book_media,&a->book_lease,&a->state_media,&a->state_lease,a->state_directory):s;}
static pn_status_t body_source(app_t *a,pn_text_source_t *out){pn_font_set_t *set=font_set(a);if(set)return pn_font_set_source(set,out);*out=a->external_font?a->font_source:pn_font_reading_source();return PN_OK;}
static void suspend_fonts(app_t *a){pn_style_fonts_suspend(&a->special_fonts);pn_font_chain_suspend(&a->chain);pn_font_close(&a->body);pn_font_set_suspend(&a->font_live);pn_font_set_suspend(&a->font_draft);}
static pn_status_t font_write(app_t *,const pn_font_preferences_t *);
static pn_status_t global_write(app_t *,const pn_font_preferences_t *);
/// prepared借用同一app内已完整校验的稳定文件，不重新打开或猜身份。/ prepared borrows the same app's fully verified stable file, without reopening or inferring identity.
static pn_status_t configure_fallback(app_t *,const char *,const pn_text_source_t *prepared);
static int txt_heading_pixels(const pn_style_t *s){
    if(!s || !s->chapter_scale_percent)return s?pn_style_press_pixels(s,s->pixels):PN_STYLE_DEFAULT_PIXELS;
    int px=((int)s->pixels*(int)s->chapter_scale_percent+50)/100;
    if(px>96)px=96;
    if(px<20)px=20;
    return px;
}
static pn_status_t advance(void *ctx,uint32_t cp,int32_t *width){app_t *a=ctx;if(a->style.vertical && pn_vertical_full_cell(cp)){*width=body(a)->pixels*64;return PN_OK;}pn_status_t s=pn_font_chain_advance(chain(a),cp,width);if(s==PN_EMPTY){*width=body(a)->pixels*64;return PN_OK;}return s;}
static pn_status_t special_advance(app_t *a,int pixels,unsigned role,unsigned face,uint32_t cp,int32_t *width){
    if(a->style.vertical && (pn_vertical_full_cell(cp) || (role==0 && cp>32 && cp<127))){*width=pixels*64;return PN_OK;}
    if(pixels==a->style.pixels && !face && !a->special_fonts.assets[role].impl)return advance(a,cp,width);
    pn_status_t s=pixels==a->style.pixels?PN_OK:ensure_size(a,pixels);
    pn_font_choice_t choice;
    if(s==PN_OK)s=pn_style_fonts_choose(&a->special_fonts,role,chain(a),face,cp,&choice);
    if(s==PN_OK)*width=choice.advance_64;
    if(s==PN_EMPTY){*width=pixels*64;s=PN_OK;}
    pn_status_t restored=pixels==a->style.pixels?PN_OK:ensure_size(a,a->style.pixels);
    return s==PN_OK?restored:s;
}
static pn_status_t heading_advance(void *ctx,uint32_t cp,int32_t *width){
    app_t *a=ctx;
    return special_advance(a,txt_heading_pixels(&a->style),0,a->style.chapter_face,cp,width);
}
static pn_status_t quote_advance(void *ctx,uint32_t cp,int32_t *width){
    app_t *a=ctx;
    return special_advance(a,pn_style_quote_pixels(&a->style),1,a->style.quote_face,cp,width);
}
static pn_status_t special_vertical(app_t *a,int pixels,unsigned role,int *ascent,int *descent){
    pn_status_t s=ensure_size(a,pixels);
    if(s==PN_OK)s=pn_font_chain_vertical(chain(a),ascent,descent);
    if(s==PN_OK)s=pn_style_fonts_vertical(&a->special_fonts,role,chain(a),ascent,descent);
    pn_status_t restored=ensure_size(a,a->style.pixels);
    return s==PN_OK?restored:s;
}
static bool styled_heading(const app_t *a){
    pn_style_t effective=a->style;pn_style_fonts_effective(&a->special_fonts,&effective);
    return pn_style_has_chapter_body(&effective);
}
static pn_status_t build_metrics(app_t *a,pn_font_metrics_t *out){
    *out=(pn_font_metrics_t){.ctx=a,.advance=advance};
    if(styled_heading(a)){
        int hpx=txt_heading_pixels(&a->style);
        out->heading_advance=heading_advance;
        pn_chapter_insets_t inset=pn_chapter_insets(a->style.chapter_style,pn_flow_inline(&a->style));
        if(hpx!=a->style.pixels || a->special_fonts.assets[0].impl || inset.top || inset.bottom){
            int ascent,descent;
            pn_status_t s=special_vertical(a,hpx,0,&ascent,&descent);if(s!=PN_OK)return s;
            int height=(hpx*a->style.line_percent+99)/100;
            out->heading_line_height=(height>ascent+descent?height:ascent+descent)+inset.bottom;out->heading_ascent=ascent;
        }
    }
    if(a->style.quote_flags&PN_STYLE_QUOTE_ENABLED){
        int qpx=pn_style_quote_pixels(&a->style),body_ascent,body_descent,ascent,descent;
        pn_status_t s=pn_font_chain_vertical(chain(a),&body_ascent,&body_descent);
        if(s==PN_OK)s=special_vertical(a,qpx,1,&ascent,&descent);
        if(s!=PN_OK)return s;
        ascent=ascent>body_ascent?ascent:body_ascent;
        descent=descent>body_descent?descent:body_descent;
        int max_px=qpx>a->style.pixels?qpx:a->style.pixels;
        int height=(max_px*a->style.line_percent+99)/100;
        out->quote_advance=quote_advance;
        out->quote_ascent=ascent;
        out->quote_line_height=height>ascent+descent?height:ascent+descent;
    }
    return PN_OK;
}
static pn_status_t layout(app_t *a,pn_layout_t *out){int ascent,descent;pn_status_t s=pn_font_chain_vertical(chain(a),&ascent,&descent);if(s!=PN_OK)return s;int line=(body(a)->pixels*a->style.line_percent+99)/100;if(line<ascent+descent)line=ascent+descent;*out=(pn_layout_t){pn_flow_inline(&a->style),pn_flow_block(&a->style),line,ascent,body(a)->pixels*a->style.indent_em,body(a)->pixels*a->style.gap_percent/100,body(a)->pixels*64*a->style.tracking_percent/100,true,a->style.chapter_align,a->style.chapter_gap,styled_heading(a),a->style.chapter_style,false,false};a->chrome_top=pn_style_body_top(&a->style);return PN_OK;}
/// 百分比取可见页末，重新开书仍定位到页首。/ Measure through the visible page end and resume at its beginning.
static unsigned offset_basis(uint64_t offset,uint64_t size){
    if(!size)return 0;
    return (unsigned)reading_fraction(offset,size,10000);
}
static void encode_utf8_cp(uint32_t cp,char *out,size_t cap,size_t *len){
    if(cp<0x80u){if(*len+1<cap)out[(*len)++]=(char)cp;}
    else if(cp<0x800u){if(*len+2<cap){out[(*len)++]=(char)(0xc0u|(cp>>6));out[(*len)++]=(char)(0x80u|(cp&0x3fu));}}
    else if(cp<0x10000u){if(*len+3<cap){out[(*len)++]=(char)(0xe0u|(cp>>12));out[(*len)++]=(char)(0x80u|((cp>>6)&0x3fu));out[(*len)++]=(char)(0x80u|(cp&0x3fu));}}
    else if(cp<=0x10ffffu){if(*len+4<cap){out[(*len)++]=(char)(0xf0u|(cp>>18));out[(*len)++]=(char)(0x80u|((cp>>12)&0x3fu));out[(*len)++]=(char)(0x80u|((cp>>6)&0x3fu));out[(*len)++]=(char)(0x80u|(cp&0x3fu));}}
}
/// 只取与标题识别器相同长度的行首，继续消费到下一行。/ Keep the same heading prefix as pagination and advance to the next line.
static pn_status_t txt_heading_line(pn_text_reader_t *probe,bool *heading,char *title,size_t capacity){
    uint32_t line[PN_CHAPTER_PREFIX_LIMIT];size_t count=0;
    unsigned scanned=0;
    while(probe->cursor<probe->source.size){
        if((scanned++%1024)==0 && pn_cancel_checkpoint()!=PN_OK)return PN_CANCELLED;
        pn_text_char_t ch;pn_status_t s=pn_text_next(probe,&ch);
        if(s!=PN_OK)return s;
        if(ch.codepoint==10)break;
        if(count<PN_CHAPTER_PREFIX_LIMIT)line[count++]=ch.codepoint;
    }
    *heading=pn_text_is_chapter_line(line,count);
    if(title){
        size_t len=0;
        if(*heading)for(size_t i=0;i<count;i++){
            if(line[i]!=13)encode_utf8_cp(line[i],title,capacity,&len);
        }
        title[len]=0;
    }
    return PN_OK;
}
static pn_status_t txt_section_range(app_t *a,uint64_t position){
    if(position>=a->section_begin && position<a->section_end)return PN_OK;
    pn_text_reader_t probe=a->reader.decoder;
    uint64_t start=position,end=probe.source.size;
    if(position<probe.content_begin || position>end)return PN_INVALID;
    bool heading=false;
    pn_status_t s;
    if(position!=a->section_end || !a->section_end){
        size_t unit=(probe.encoding==PN_TEXT_UTF16_LE || probe.encoding==PN_TEXT_UTF16_BE)?2:1;
        probe.cursor=position;
        for(;;){
            s=pn_text_line_begin(&probe,SIZE_MAX,&start);
            if(s!=PN_OK)return s;
            probe.cursor=start;s=txt_heading_line(&probe,&heading,NULL,0);
            if(s!=PN_OK)return s;
            if(heading || start==probe.content_begin)break;
            probe.cursor=start-unit;
        }
    }
    probe.cursor=start;
    char title[sizeof a->footer_chapter];
    s=txt_heading_line(&probe,&heading,title,sizeof title);
    if(s!=PN_OK)return s;
    while(probe.cursor<end){
        uint64_t offset=probe.cursor;
        s=txt_heading_line(&probe,&heading,NULL,0);
        if(s!=PN_OK)return s;
        if(heading){end=offset;break;}
    }
    strcpy(a->footer_chapter,title);
    a->section_begin=start;a->section_end=end;
    return PN_OK;
}
static int txt_section_progress(app_t *a,pn_reader_anchor_t page,bool forward){
    pn_status_bar_prefs_t bar=pn_status_bar_active();
    a->chapter_page=0;a->numbering.pending=false;a->numbering.refresh=false;
    bool pages=chapter_slot(bar,PN_SBAR_SLOT_CHAPTER_PAGES);
    if(!bar.enabled || a->draft_render || a->style.hide_bars ||
       (bar.progress_bar!=PN_SBAR_PROG_CHAPTER && !chapter_slot(bar,PN_SBAR_SLOT_CHAPTER_PERCENT) && !pages))return -1;
    if(txt_section_range(a,page.begin)!=PN_OK)return -1;
    if(pages && a->section_end>a->section_begin){
        pn_chapter_pages_t *c=&a->numbering;
        chapter_pages_observe(c,a->reader.token.generation,0,a->section_begin,a->section_end,page.begin,page.end,forward);
        if(c->first==page.begin)c->first_paragraph=page.paragraph;
        c->visible_paragraph=page.paragraph;c->after_visible_paragraph=page.next_paragraph;
        if(chapter_cursor(c)==c->visible)(void)chapter_append_visible(c,a->pool);
        a->chapter_page=chapter_page_at(c,page.begin);
    }
    if(page.end>=a->section_end)return 10000;
    return (int)reading_fraction(page.end-a->section_begin,a->section_end-a->section_begin,10000);
}
/// 从当前TXT页扫描独立章节标题行，更新页脚章节名缓存（不触发额外文件IO）。
/// Scan standalone chapter heading lines on the current TXT page to update the footer chapter label without extra file I/O.
static void update_txt_chapter_label(app_t *a){
    const pn_text_page_t *page=&a->reader.page;
    if(!page->valid || !page->count)return;
    if(a->footer_chapter_end && page->begin<a->footer_chapter_end && a->footer_chapter_end-page->begin>4096u && page->begin!=a->footer_chapter_end){
        // 向前跳转或重定位时清除旧章节缓存，避免错配。/ Clear stale chapter label on backward jumps so footers stay truthful.
        a->footer_chapter[0]=0;
    }
    a->footer_chapter_end=page->end;
    size_t i=0;bool at_para=a->reader.visible.paragraph;
    while(i<page->count){
        size_t start=i;
        while(i<page->count && page->glyphs[i].source.codepoint!=10)i++;
        bool ended_nl=(i<page->count && page->glyphs[i].source.codepoint==10);
        if(at_para && (ended_nl || i==page->count) && i>start && i-start<=48){
            uint32_t cps[48];size_t n=0;
            for(size_t k=start;k<i;k++)cps[n++]=page->glyphs[k].source.codepoint;
            if(pn_text_is_chapter_line(cps,n)){
                size_t s0=0,s1=n;
                while(s0<s1 && (cps[s0]==' ' || cps[s0]==9 || cps[s0]==13 || cps[s0]==0x3000))s0++;
                while(s1>s0 && (cps[s1-1]==' ' || cps[s1-1]==9 || cps[s1-1]==13 || cps[s1-1]==0x3000))s1--;
                size_t len=0;
                for(size_t k=s0;k<s1;k++)encode_utf8_cp(cps[k],a->footer_chapter,sizeof a->footer_chapter,&len);
                a->footer_chapter[len]=0;
            }
        }
        at_para=ended_nl;
        if(ended_nl)i++;
    }
}
static bool txt_offset_highlighted(const app_t *a,uint64_t off){
    for(size_t i=0;i<a->highlight_count;i++){
        if(!a->highlights[i].is_epub && off>=a->highlights[i].start && off<a->highlights[i].end)return true;
    }
    return false;
}
static void txt_highlights_reload(app_t *a){
    pn_free(a->highlights);a->highlights=NULL;a->highlight_count=0;
    if(!a->persistent || !a->state_directory[0])return;
    pn_highlights_t hl;
    if(pn_highlights_init(&hl,&a->state_media,&a->state_lease,a->state_directory,&a->book)!=PN_OK)return;
    pn_highlight_t *buf=pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,PN_HIGHLIGHTS_MAX*sizeof *buf);
    if(!buf)return;
    size_t count=0;
    if(pn_highlights_load_all(&hl,buf,PN_HIGHLIGHTS_MAX,&count)==PN_OK && count>0){
        a->highlights=buf;a->highlight_count=count;
    }else pn_free(buf);
}
static void txt_row_highlights(const app_t *a,pn_frame_t *viewport,const pn_page_glyph_t *glyphs,size_t first,size_t end,int hpx,int qpx,pn_reader_excerpt_mask_t *mask){
    bool in_span=false;int sp_bl=0,sp_px=0,sp_x0=0,sp_x1=0;
    for(size_t i=first;i<end;i++){
        const pn_page_glyph_t *g=&glyphs[i];
        if(g->source.codepoint==10 || g->source.codepoint==9 || pn_chapter_hidden(g->chapter_mark))continue;
        bool is_sp=(g->source.codepoint==' ' || g->source.codepoint==0x3000);
        bool hl=!is_sp && txt_offset_highlighted(a,g->source.begin);
        if(hl){
            int want_px=g->heading?hpx:g->quote?qpx:a->style.pixels;
            int hx0=g->x_64/64,hw=(g->advance_64+63)/64+2;if(hw<want_px/2)hw=want_px/2;
            // 仅扩视觉包围盒，选择命中仍用排版坐标。/ Expand paint bounds only, keeping layout hit testing.
            bool slanted=g->heading?a->style.chapter_italic:g->quote && (a->style.quote_flags&PN_STYLE_QUOTE_ITALIC);
            if(!a->style.vertical && slanted)hw+=want_px/5;
            int hx1=hx0+hw;
            if(in_span && g->baseline==sp_bl && hx0<=sp_x1+want_px){
                if(hx0<sp_x0)sp_x0=hx0;
                if(hx1>sp_x1)sp_x1=hx1;
                if(want_px>sp_px)sp_px=want_px;
            }else{
                if(in_span)pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);
                in_span=true;sp_bl=g->baseline;sp_px=want_px;sp_x0=hx0;sp_x1=hx1;
            }
        }else if(in_span && (!is_sp || g->baseline!=sp_bl)){
            pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);
            in_span=false;
        }
    }
    if(in_span)pn_reader_flow_highlight(viewport,a->style.vertical,sp_x0,sp_x1,sp_bl,sp_px,a->style.background!=0,mask);
}
static pn_status_t paint_text_rect(app_t *a,pn_frame_t *frame,pn_pane_rect_t pane,int inline_px,const pn_page_glyph_t *glyphs,size_t first,size_t count,size_t total,int *guide_baseline,unsigned *missing,bool prepared){
    // 偶数边距保持4bpp半字节对齐，仅裁切目标分栏正文区域。/ Even alignment preserves 4bpp nibble alignment and clips to the target pane.
    pn_frame_t viewport=pn_flow_view_rect(frame,pane);
    int guide_below=0,body_descent=0;
    bool follow=a->style.reading_line_follow!=0;
    int thickness=pn_style_guide_thickness(&a->style);
    if(a->style.reading_line){int ascent,descent;pn_status_t s=pn_font_chain_vertical(chain(a),&ascent,&descent);if(s!=PN_OK)return s;
        body_descent=descent;int gap=a->reader.layout.line_height-ascent-descent;if(gap<0)gap=0;guide_below=descent+gap/2+a->style.reading_line_offset;}
    int hpx=txt_heading_pixels(&a->style);
    int qpx=pn_style_quote_pixels(&a->style);
    int cur_px=a->style.pixels,cur_w=a->style.weight;
    pn_status_t s=PN_OK;
    for(size_t i=first;i<first+count;i++){
        const pn_page_glyph_t *g=&glyphs[i];
        // 首次遇到基线时处理整行，分批绘制跨过摘录时也只上色一次。/ Decorate each complete row once even when a paint batch ends inside an excerpt.
        if((a->style.reading_line || a->highlight_count) && *guide_baseline!=g->baseline){
            *guide_baseline=g->baseline;
            size_t r=i+1;while(r<total && glyphs[r].baseline==g->baseline)r++;
            pn_reader_excerpt_mask_t excluded={0};
            pn_reader_excerpt_mask_t *mask=a->highlight_count && a->style.reading_line?&excluded:NULL;
            if(a->highlight_count)txt_row_highlights(a,&viewport,glyphs,i,r,hpx,qpx,mask);
            size_t l=i;
            while(l<r && (glyphs[l].source.codepoint<=32 || glyphs[l].source.codepoint==0x3000 || glyphs[l].advance_64<=0 || pn_chapter_hidden(glyphs[l].chapter_mark)))l++;
            if(a->style.reading_line && l<r && !(glyphs[l].heading && a->style.chapter_style)){
                int gx0=0,gx1=inline_px,gy=g->baseline+guide_below,row_px=glyphs[l].heading?hpx:glyphs[l].quote?qpx:a->style.pixels;
                if(follow){
                    int min_x=INT_MAX,max_x=0;
                    for(size_t k=l;k<r;k++){
                        uint32_t cp=glyphs[k].source.codepoint;
                        if(cp==10 || cp==9 || cp==' ' || cp==0x3000 || glyphs[k].advance_64<=0)continue;
                        int x0=glyphs[k].x_64/64,x1=(glyphs[k].x_64+glyphs[k].advance_64+63)/64;
                        if(x0<min_x)min_x=x0;
                        if(x1>max_x)max_x=x1;
                    }
                    if(min_x<max_x){gx0=min_x;gx1=max_x;}
                    int desc=body_descent*row_px/a->style.pixels;
                    gy=g->baseline+desc+(row_px>=36?row_px/12:3)+a->style.reading_line_offset;
                }
                pn_reader_flow_guide(&viewport,a->style.vertical,a->style.reading_line,a->style.reading_line_shade,gx0,gx1,gy,thickness,a->style.reading_line_dash,a->style.reading_line_gap,row_px,follow,mask);
            }
        }
        if(g->heading && a->style.chapter_style && (!i || !glyphs[i-1].heading || glyphs[i-1].source.codepoint==10 || glyphs[i-1].baseline!=g->baseline)){
            int ascent=a->reader.metrics.heading_ascent?a->reader.metrics.heading_ascent:a->reader.layout.ascent;
            int height=a->reader.metrics.heading_line_height?a->reader.metrics.heading_line_height:a->reader.layout.line_height;
            bool head=a->style.chapter_style>PN_CHAPTER_RAIL?g->chapter_mark>=2:
                !i || !glyphs[i-1].heading || glyphs[i-1].source.codepoint==10;
            if(g->chapter_mark>=2){
                const pn_press_geometry_t *plate=pn_press_geometry(a->style.chapter_style);
                pn_press_geometry_t broad=pn_chapter_wide_plate(a->style.chapter_style);
                if(g->heading==PN_TXT_WIDE_HEADING)plate=&broad;
                pn_chapter_insets_t opening=plate?pn_press_opening(plate,inline_px,ascent,height):
                    pn_chapter_insets(a->style.chapter_style,inline_px);
                ascent+=opening.top;height+=opening.top+(plate?opening.bottom:0);
            }
            pn_chapter_span_t title={.wide=g->heading==PN_TXT_WIDE_HEADING,.first_baseline=ascent,.first_pixels=hpx};
            char label[PN_CHAPTER_LABEL_BYTES];
            if(head && pn_chapter_uses_source_label(a->style.chapter_style) && pn_chapter_hidden(glyphs[i].chapter_mark)){
                uint32_t prefix[PN_CHAPTER_PREFIX_LIMIT];size_t count=0;
                for(size_t j=i;j<total && count<PN_CHAPTER_PREFIX_LIMIT;j++){
                    if(j!=i && glyphs[j].chapter_mark!=PN_CHAPTER_PREFIX)break;
                    prefix[count++]=glyphs[j].source.codepoint;
                }
                pn_chapter_label(prefix,count,label);title.label=label;
            }
            if(head && pn_press_geometry(a->style.chapter_style)){
                int last=g->baseline;
                for(size_t j=i;j<total && glyphs[j].heading;j++){
                    const pn_page_glyph_t *item=&glyphs[j];
                    if(j!=i && item->chapter_mark>=2)break;
                    if(item->source.codepoint==10)break;
                    last=item->baseline;
                    if(item->source.codepoint>32 && item->source.codepoint!=0x3000 && !pn_chapter_hidden(item->chapter_mark))
                        pn_chapter_span_add(&title,item->x_64,item->advance_64);
                }
                height+=last-g->baseline;
            }
            s=pn_chapter_flow_draw(a->pool,&a->ui,&viewport,a->style.vertical,a->style.chapter_style,g->baseline-ascent,inline_px,height,title,head,g->chapter_mark);
            if(s!=PN_OK)break;
        }
        if(g->source.codepoint==10 || g->source.codepoint==9 || pn_chapter_hidden(g->chapter_mark))continue;
        int want_px=g->heading?hpx:g->quote?qpx:a->style.pixels;
        bool bold=g->heading?a->style.chapter_bold:g->quote && (a->style.quote_flags&PN_STYLE_QUOTE_BOLD);
        bool italic=g->heading?a->style.chapter_italic:g->quote && (a->style.quote_flags&PN_STYLE_QUOTE_ITALIC);
        unsigned face=g->heading?a->style.chapter_face:g->quote?a->style.quote_face:PN_FONT_FACE_BODY;
        int want_w=bold?(pn_style_bold_weight(a->style.weight)):a->style.weight;
        if(want_px!=cur_px){s=ensure_size(a,want_px);if(s!=PN_OK)break;cur_px=want_px;}
        if(want_w!=cur_w){s=pn_font_weight(body(a),want_w);if(s!=PN_OK)break;cur_w=want_w;}
        uint8_t ink=0;int reverse=0;
        if(g->heading)reverse=pn_chapter_reverse_width(a->style.chapter_style,inline_px);
        if(reverse==inline_px){ink=15;reverse=0;}
    PN_ORIGIN(pn_landscape_dual_active()?"pane":prepared?(a->bitmap.working?"bitmap_prerender":"first_paint"):"foreground",glyphs[0].source.begin);
        s=a->style.vertical?pn_vertical_glyph(a->pool,&a->special_fonts,g->heading?0:g->quote?1:2,chain(a),face,&viewport,g->source.codepoint,
            i?glyphs[i-1].source.codepoint:0,i+1<total?glyphs[i+1].source.codepoint:0,g->x_64/64,g->baseline,(g->advance_64+63)/64,want_px,italic,prepared,ink,reverse):pn_style_fonts_draw(&a->special_fonts,g->heading?0:g->quote?1:2,chain(a),face,&viewport,g->source.codepoint,pn_body_x(g->x_64),g->baseline,italic,prepared,ink,reverse);
    PN_ORIGIN(NULL,0);
        if(s==PN_EMPTY){pn_flow_missing_box(&viewport,a->style.vertical,(a->style.vertical?g->x_64:pn_body_x(g->x_64))/64,g->baseline,want_px,ink);(*missing)++;s=PN_OK;}
        else if(s!=PN_OK)break;
    }
    if(cur_px!=a->style.pixels){pn_status_t r=ensure_size(a,a->style.pixels);if(s==PN_OK)s=r;}
    if(cur_w!=a->style.weight){pn_status_t r=pn_font_weight(body(a),a->style.weight);if(s==PN_OK)s=r;}
    return s;
}
static pn_status_t paint_text(app_t *a,pn_frame_t *frame,const pn_page_glyph_t *glyphs,size_t first,size_t count,size_t total,int *guide_baseline,unsigned *missing,bool prepared){
    pn_viewport_plan_t plan;pn_viewport_plan_build(&a->style,&plan);
    return paint_text_rect(a,frame,plan.panes[0],pn_flow_inline(&a->style),glyphs,first,count,total,guide_baseline,missing,prepared);
}
#define PN_TXT_PANE2_CAP 2048u
/// 检查指定偏移是否以独立章节标题行开头（横排通栏章头与新章独占首栏复用）。
/// Inspect whether an offset begins with a standalone chapter heading line (shared by full-width openers and chapter-on-slot[0]).
static bool txt_peek_chapter_heading(const app_t *a,uint64_t offset,bool at_para,char *title_out,size_t title_cap,uint64_t *after_heading){
    if(title_out && title_cap)title_out[0]=0;
    if(after_heading)*after_heading=offset;
    if(!at_para || offset>=a->reader.decoder.source.size)return false;
    pn_text_reader_t probe=a->reader.decoder;probe.cursor=offset;
    // 跳过段首空行 / Skip leading blank lines
    uint64_t line_start=offset;
    while(probe.cursor<probe.source.size){
        uint64_t before=probe.cursor;pn_text_char_t ch;
        if(pn_text_next(&probe,&ch)!=PN_OK)return false;
        if(ch.codepoint==10 || ch.codepoint==13){line_start=probe.cursor;continue;}
        probe.cursor=before;break;
    }
    if(probe.cursor>=probe.source.size)return false;
    bool heading=false;char tmp[128]="";
    if(txt_heading_line(&probe,&heading,tmp,sizeof tmp)!=PN_OK || !heading)return false;
    // 去除首尾空白 / Trim surrounding whitespace
    const char *p=tmp;while(*p==' ' || *p=='\t')p++;
    size_t len=strlen(p);while(len && (p[len-1]==' ' || p[len-1]=='\t' || p[len-1]=='\r'))len--;
    if(!len)return false;
    if(title_out && title_cap){size_t cp=len<title_cap-1?len:title_cap-1;memcpy(title_out,p,cp);title_out[cp]=0;}
    // 跳过标题后的至多一个空行，使双栏正文从下一行对齐起排 / Consume optional blank line after heading so dual panes start aligned
    while(probe.cursor<probe.source.size){
        uint64_t before=probe.cursor;pn_text_char_t ch;
        if(pn_text_next(&probe,&ch)!=PN_OK)break;
        if(ch.codepoint==10 || ch.codepoint==13)continue;
        probe.cursor=before;break;
    }
    if(after_heading)*after_heading=probe.cursor;
    (void)line_start;
    return true;
}
/// 为横屏双栏准备第二栏（以及横排章首时的通栏章头与双栏齐头重排）。
/// Prepare pane 2 for landscape dual-column spreads (plus full-width horizontal chapter opener when slot[0] hits a chapter heading).
static pn_status_t txt_prepare_spread(app_t *a,const pn_viewport_plan_t *plan,const pn_reader_receipt_t *receipt){
    a->pane2.valid=false;a->pane2.count=0;
    a->spread_full_opener=false;a->spread_opener_h=0;a->spread_opener_title[0]=0;
    a->spread_end=receipt->anchor.end;
    if(!plan->dual)return PN_OK;
    if(!a->pane2_glyphs){
        a->pane2_glyphs=pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,PN_TXT_PANE2_CAP*sizeof *a->pane2_glyphs);
        if(!a->pane2_glyphs)return PN_NO_MEMORY;
    }
    pn_layout_t lay=a->reader.layout;
    // 横排双栏章首通栏标题：居中章名 + 通栏横线，下方双栏按剩余高度对齐起排。
    // Horizontal dual-column full-width chapter opener: centered title + full-width rule, both panes below start aligned.
    if(!a->style.vertical){
        uint64_t body_start=receipt->anchor.begin;
        char title[sizeof a->spread_opener_title]="";
        if(txt_peek_chapter_heading(a,receipt->anchor.begin,receipt->anchor.paragraph,title,sizeof title,&body_start) && body_start<a->reader.decoder.source.size){
            int hpx=txt_heading_pixels(&a->style);
            int oh=hpx+68;if(oh<96)oh=96;if(oh>120)oh=120;oh=(oh+1)&~1;
            if(plan->body.h-oh>=lay.line_height*3){
                pn_layout_t sub=lay;sub.height=plan->body.h-oh;
                pn_text_reader_t work=a->reader.decoder;work.cursor=body_start;
                pn_status_t ps=pn_text_paginate(&work,&sub,&a->reader.metrics,true,&a->reader.page);
                if(ps==PN_OK && a->reader.page.valid){
                    a->spread_full_opener=true;a->spread_opener_h=oh;
                    strcpy(a->spread_opener_title,title);
                    strcpy(a->footer_chapter,title);
                    lay=sub;
                    a->spread_end=a->reader.page.end;
                }
            }
        }
    }
    // 准备第二栏（若下一段本身是新章标题，则留空让新章起于下一屏 slot[0]）。
    // Prepare pane 2 (leave empty if the next paragraph starts a new chapter so chapters always open on slot[0]).
    uint64_t p2_begin=a->reader.page.end;
    bool p2_para=a->reader.page.next_paragraph_start;
    if(p2_begin>=a->reader.decoder.source.size)return PN_OK;
    if(txt_peek_chapter_heading(a,p2_begin,p2_para,NULL,0,NULL))return PN_OK;
    a->pane2=(pn_text_page_t){.glyphs=a->pane2_glyphs,.capacity=PN_TXT_PANE2_CAP};
    pn_text_reader_t work2=a->reader.decoder;work2.cursor=p2_begin;
    pn_status_t s2=pn_text_paginate(&work2,&lay,&a->reader.metrics,p2_para,&a->pane2);
    if(s2==PN_OK && a->pane2.valid){
        // 若第二栏中段跨入新章，截断至新章标题之前，保证新章由下一屏首栏起排。
        // If pane 2 runs into a new chapter heading partway through, stop pane 2 before that heading.
        if(a->pane2.count>0){
            bool at_p=p2_para;
            for(size_t i=0;i<a->pane2.count;i++){
                if(at_p && a->pane2.glyphs[i].heading && i>0){
                    a->pane2.end=a->pane2.glyphs[i].source.begin;
                    a->pane2.next_paragraph_start=true;
                    a->pane2.count=i;
                    break;
                }
                at_p=(a->pane2.glyphs[i].source.codepoint==10);
            }
        }
        a->spread_end=a->pane2.end;
    }
    return s2==PN_EMPTY?PN_OK:s2;
}
/// 绘制横排双栏通栏章头（复用共享概念图2精修通栏章头）。
/// Paint full-width horizontal dual-column chapter opener via the shared Concept 2 opener renderer.
static pn_status_t paint_full_opener(app_t *a,pn_frame_t *frame,const pn_viewport_plan_t *plan){
    if(!a->spread_full_opener || !a->spread_opener_title[0])return PN_OK;
    return pn_reader_draw_dual_opener(&a->ui,frame,plan->body.x,plan->body.y,plan->body.w,a->spread_opener_h,a->spread_opener_title,txt_heading_pixels(&a->style),NULL);
}
/// 双栏冷回翻：连续逆推至多2个单栏虚拟页（遇到卷首或章首提前停）。
/// Dual-column cold back-turn: step back up to 2 single-column virtual pages (stopping early at start of book or chapter).
static pn_status_t txt_cold_back_two(app_t *a,uint64_t *target_out){
    pn_page_glyph_t *tmp=pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,PN_TXT_PANE2_CAP*sizeof *tmp);
    if(!tmp)return PN_NO_MEMORY;
    pn_reader_t probe=a->reader;
    probe.neighbor_pool=NULL;probe.cache=(pn_cache_owner_t){0};probe.save=NULL;
    probe.page=(pn_text_page_t){.glyphs=tmp,.capacity=PN_TXT_PANE2_CAP};
    probe.preparing=false;probe.history_count=0;
    uint64_t best=a->reader.visible.begin;
    pn_status_t s=PN_OK;
    for(int step=0;step<2;step++){
        pn_reader_receipt_t r;
        s=pn_reader_prepare(&probe,PN_READ_PREVIOUS,0,&r);
        if(s!=PN_OK){if(step>0 && s==PN_EMPTY)s=PN_OK;break;}
        best=r.anchor.begin;
        (void)pn_reader_complete(&probe,&r,true,a->last_now);
        if(best<=probe.decoder.content_begin)break;
        if(txt_peek_chapter_heading(a,best,r.anchor.paragraph,NULL,0,NULL))break;
    }
    pn_free(tmp);
    if(s==PN_OK)*target_out=best;
    return s;
}
static pn_status_t paint_footer(app_t *a,pn_frame_t *frame,const pn_reader_receipt_t *receipt,bool show_return,unsigned missing,bool restore_sidebar){
    if(a->style.hide_bars){
        if(show_return && !a->draft_render){
            unsigned long long basis=offset_basis(receipt->anchor.end,a->reader.decoder.source.size);
            pn_reader_bar_info_t info={.book_basis=(int)basis,.show_return=true};
            pn_status_t status=pn_reader_return_bar_paper(&a->ui,body(a),frame,&info,&a->paper,&a->style);
            if(status!=PN_OK)return status;
        }
        a->status=pn_w_status_snapshot();return PN_OK;
    }
    if(a->chapter_basis<0)update_txt_chapter_label(a);

    unsigned long long basis=offset_basis(receipt->anchor.end,a->reader.decoder.source.size);
    bool use_rails=pn_style_uses_side_rails(&a->style);
    if(use_rails || pn_status_bar_active().enabled){
        char book[PN_RECENT_PATH_MAX]="";
        const char *slash=strrchr(a->book_path,'/');snprintf(book,sizeof book,"%s",slash?slash+1:a->book_path);char *dot=strrchr(book,'.');if(dot && dot!=book)*dot=0;
        pn_reader_bar_info_t info={
            .chapter=a->footer_chapter[0]?a->footer_chapter:book,.book=book,.section=NULL,
            .book_basis=a->draft_render?-1:(int)basis,
            .chapter_basis=a->chapter_basis,.chapter_page=a->chapter_page,.chapter_pages=a->numbering.count,
            .show_return=show_return,
            .draft_hint=a->draft_render?(a->font_render?"字体预览，设置尚未保存":"排版预览，设置尚未保存"):NULL
        };
        if(use_rails){
            pn_w_status_snapshot_t live=pn_w_status_snapshot();
            pn_status_t rv=pn_reading_rails_draw(a->pool,&a->ui,body(a),frame,&a->style,pn_status_bar_active(),&info,&live,&a->paper,restore_sidebar);
            if(rv==PN_OK && (info.show_return || info.draft_hint))rv=pn_reader_return_bar_paper(&a->ui,body(a),frame,&info,&a->paper,&a->style);
            if(rv==PN_OK)a->status=live;
            return rv;
        }
        pn_status_t status=pn_reader_custom_bar_render(&a->ui,body(a),frame,&info,
            pn_style_has_bg_margins(&a->style)?PN_READING_BACKGROUND_EXTERNAL:a->style.background);
        if(status==PN_OK)a->status=pn_w_status_snapshot();
        return status;
    }
    // 页脚：支持默认（书名）、章节名、书名或隐藏名称及字号调节；预览态改为提示。
    // Footer: supports default (book title), chapter title, book title, hidden label and font size; previews show a hint.
    char left[PN_RECENT_PATH_MAX]="",right[48]="";
    if(a->draft_render)snprintf(left,sizeof left,"%s",a->font_render?"字体预览，设置尚未保存":"排版预览，设置尚未保存");
    else if(show_return)snprintf(left,sizeof left,"< 返回跳转前位置");
    else if(a->style.footer_title_mode==3)left[0]=0;
    else if(a->style.footer_title_mode==1 && a->footer_chapter[0])snprintf(left,sizeof left,"%s",a->footer_chapter);
    else{const char *slash=strrchr(a->book_path,'/');snprintf(left,sizeof left,"%s",slash?slash+1:a->book_path);char *dot=strrchr(left,'.');if(dot && dot!=left)*dot=0;}
    if(a->draft_render)snprintf(right,sizeof right,"点击返回设置");
    if(!a->draft_render){unsigned long long percent=basis/100;
        if(missing)snprintf(right,sizeof right,"%u 缺字 · %llu%%",missing,percent);else snprintf(right,sizeof right,"%llu%%",percent);}
    pn_status_t status=pn_reader_footer_progress_ex(&a->ui,body(a),frame,left,right,a->draft_render?-1:(int)basis,a->style.background,pn_style_footer_pixels(&a->style));if(status==PN_OK)a->status=pn_w_status_snapshot();return status;
}
static bool bitmap_key(app_t *a,pn_job_token_t token,pn_reader_anchor_t anchor){
    pn_reader_anchor_t old=a->bitmap_anchor;return a->bitmap_token.session==token.session && a->bitmap_token.generation==token.generation && old.begin==anchor.begin && old.end==anchor.end && old.paragraph==anchor.paragraph && old.next_paragraph==anchor.next_paragraph;
}
static bool bitmap_allowed(const app_t *a){return !pn_landscape_dual_active() && !a->suspended && !a->media_lost && !a->style_preview && !a->style_pending && !a->font_preview && !a->font_pending && !a->font_view && !a->draft_render;}
static pn_status_t bitmap_copy(app_t *a,pn_frame_t *frame,const pn_reader_receipt_t *receipt,unsigned *missing){
    if(!bitmap_allowed(a) || receipt->intent!=PN_READ_NEXT || !a->bitmap.ready || !bitmap_key(a,receipt->token,receipt->anchor))return PN_EMPTY;
    pn_cache_pin(&a->bitmap.owner);pn_status_t s=ensure_body(a,a->style.pixels);if(s==PN_OK)s=pn_font_chain_validate(chain(a));if(s==PN_OK)s=pn_style_fonts_validate(&a->special_fonts);if(s==PN_OK)s=pn_page_bitmap_copy(&a->bitmap,frame,missing);pn_cache_unpin(&a->bitmap.owner);
    if(s==PN_NO_MEMORY){pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,true);return PN_EMPTY;}return s;
}
static pn_status_t render_impl(app_t *a,pn_frame_t *frame,const pn_reader_receipt_t *receipt,bool show_return){
    unsigned missing=0;pn_status_t s;
    pn_viewport_plan_t plan;pn_viewport_plan_build(&a->style,&plan);
    bool restore_sidebar=a->resume_pixels_ready && pn_style_uses_side_rails(&a->style);
    if(a->resume_pixels_ready){
        a->resume_pixels_ready=false;missing=a->resume_missing;s=ensure_body(a,a->style.pixels);
        if(s==PN_OK)s=pn_reader_bar_restore_paper(&a->paper,&a->style,frame);
    }else if(!plan.dual && a->first_paint.ready && frame->pixels==a->frame.pixels && pn_first_paint_matches(&a->first_paint,receipt->token,receipt->ticket)){
        pn_profile_span_t span;pn_profile_begin(&span,a->pool,"txt.first.use");
        s=pn_font_chain_validate(chain(a));if(s==PN_OK)s=pn_style_fonts_validate(&a->special_fonts);missing=a->first_paint.missing;a->first_paint.ready=false;pn_profile_end(&span,s);
    }else s=bitmap_copy(a,frame,receipt,&missing);
    if(s==PN_EMPTY){
        s=pn_paper_draw_style(&a->paper,&a->style,frame);if(s!=PN_OK)return s;
        pn_pane_rect_t p0=plan.panes[0],p1=plan.panes[1];
        if(plan.dual && a->spread_full_opener){
            s=paint_full_opener(a,frame,&plan);
            p0.y+=a->spread_opener_h;p0.h-=a->spread_opener_h;
            p1.y+=a->spread_opener_h;p1.h-=a->spread_opener_h;
        }
        int guide=INT_MIN;
        if(s==PN_OK)s=paint_text_rect(a,frame,p0,pn_flow_inline(&a->style),a->reader.page.glyphs,0,a->reader.page.count,a->reader.page.count,&guide,&missing,false);
        if(s==PN_OK && plan.dual && a->pane2.valid && a->pane2.count){
            int guide2=INT_MIN;
            s=paint_text_rect(a,frame,p1,pn_flow_inline(&a->style),a->pane2.glyphs,0,a->pane2.count,a->pane2.count,&guide2,&missing,false);
        }
        if(s==PN_OK && plan.dual)pn_viewport_draw_divider(frame,&plan,plan.body.y+(a->spread_full_opener?a->spread_opener_h:0));
    }
    a->resume_missing=missing;a->resume_pixels=a->style.pixels;a->resume_good=s==PN_OK;
    pn_reader_receipt_t shown_r=*receipt;
    if(plan.dual && a->spread_end>shown_r.anchor.end)shown_r.anchor.end=a->spread_end;
    return s==PN_OK?paint_footer(a,frame,&shown_r,show_return,missing,restore_sidebar):s;
}
static pn_status_t render(app_t *a,pn_frame_t *frame,const pn_reader_receipt_t *receipt,bool show_return){
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"txt.raster");
    pn_status_t status=render_impl(a,frame,receipt,show_return);pn_profile_end(&span,status);return status;
}
static void sync_book_status_bar(const app_t *a){
    pn_status_bar_set_book_override(a->status_bar_inherited?NULL:&a->book_status_bar);
}
static pn_status_t release_app(app_t *a){
    pn_status_bar_set_return_bar(false);
    if(!a->suspended)pn_status_bar_set_book_override(NULL);
    pn_resume_close(&a->resume);
    pn_text_file_verify_close(&a->verify);
    pn_page_bitmap_close(&a->bitmap);pn_paper_close(&a->paper);
    if(!pn_page_index_is_tf(&a->page_index))(void)pn_page_index_flush(&a->page_index,true);
    pn_page_index_close(&a->page_index);
    pn_reader_neighbors(&a->reader,NULL);
    pn_style_fonts_close(&a->special_fonts);pn_font_close(&a->metadata);pn_font_set_close(&a->font_draft);pn_font_set_close(&a->font_live);pn_font_chain_clear(&a->chain);pn_font_close(&a->body);pn_font_close(&a->ui);pn_status_t status=pn_text_file_close(&a->book_file);
    pn_status_t s=pn_text_file_close(&a->font_file);if(status==PN_OK)status=s;s=pn_text_file_close(&a->fallback_file);if(status==PN_OK)status=s;
    if(a->book_lease.ticket)(void)pn_media_release(a->book_media,&a->book_lease);
    if(a->font_lease.ticket)(void)pn_media_release(a->book_media,&a->font_lease);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->book_media,&a->fallback_lease);
    if(a->state_lease.ticket)(void)pn_media_release(&a->state_media,&a->state_lease);
    pn_free(a->numbering.ends);pn_free(a->highlights);pn_free(a->pane2_glyphs);pn_free(a->glyphs);pn_free(a->pixels);pn_free(a);return status;
}
static pn_status_t open_state(app_t *a,const char *directory,uint64_t now){
    if(strlen(directory)>300)return PN_LIMIT;
    if(mkdir(directory,0700)!=0 && errno!=EEXIST)return PN_IO;
    struct stat info;if(stat(directory,&info)!=0 || !S_ISDIR(info.st_mode))return PN_IO;
    pn_media_init(&a->state_media);pn_status_t s=pn_media_attach(&a->state_media,1);if(s==PN_OK)s=pn_media_acquire(&a->state_media,PN_MEDIA_WRITE,&a->state_lease);if(s!=PN_OK)return s;
    char hash[65];for(size_t i=0;i<32;i++)snprintf(hash+i*2,3,"%02x",a->book.sha256[i]);
    char path_a[384],path_b[384];snprintf(path_a,sizeof path_a,"%s/%s.a",directory,hash);snprintf(path_b,sizeof path_b,"%s/%s.b",directory,hash);
    s=pn_journal_files_init(&a->journal,&a->state_media,&a->state_lease,path_a,path_b,&a->io);if(s!=PN_OK)return s;
    s=pn_txt_progress_load(&a->io,&a->book,&a->restored);if(s!=PN_OK && s!=PN_EMPTY)return s;
    a->has_restore=s==PN_OK;
    if(a->has_restore && a->restored.source_size!=a->book_file.size)return PN_CORRUPT;
    s=pn_save_policy_init(&a->save,&a->io,&a->book,a->has_restore?&a->restored:NULL,now);
    if(s!=PN_OK)return s;
    s=pn_layout_open_part(&a->book_bank,&a->style_files,&a->state_media,&a->state_lease,directory,&a->book,PN_LAYOUT_STYLE,&a->style_io);if(s!=PN_OK)return s;
    pn_style_t saved;s=pn_style_load(&a->style_io,&a->book,&saved);if(s!=PN_OK && s!=PN_EMPTY)return s;
    a->style_inherited=(s==PN_EMPTY);
    if(s==PN_EMPTY){
        // 本书无独立排版记录时，自动继承全局默认排版。/ Inherit global default typesetting when this book has no per-book record.
        pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
        if(pn_layout_open_part(&a->global_bank,&gf,&a->state_media,&a->state_lease,directory,NULL,PN_LAYOUT_STYLE,&gio)==PN_OK && pn_style_load(&gio,&gid,&saved)==PN_OK)s=PN_OK;
    }
    if(s==PN_OK)a->style=saved;
    a->saved_style=a->style;a->persistent=true;
    s=pn_layout_open_part(&a->book_bank,&a->sbar_files,&a->state_media,&a->state_lease,directory,&a->book,PN_LAYOUT_BARS,&a->sbar_io);if(s!=PN_OK)return s;
    pn_status_bar_prefs_t sb;s=pn_status_bar_prefs_load(&a->sbar_io,&sb);if(s!=PN_OK && s!=PN_EMPTY)return s;
    a->status_bar_inherited=(s==PN_EMPTY);
    a->book_status_bar=(s==PN_OK)?sb:pn_status_bar_prefs_default();
    sync_book_status_bar(a);
    a->applied_status_bar=pn_status_bar_active();
    if(a->style.background==PN_READING_BACKGROUND_EXTERNAL){pn_status_t paper=pn_paper_open(&a->paper,a->pool,a->book_media,&a->book_lease,&a->style);if(paper==PN_CANCELLED || paper==PN_STALE_MEDIA)return paper;if(paper!=PN_OK)pn_paper_fallback(&a->paper,&a->style);}strcpy(a->state_directory,directory);txt_highlights_reload(a);return PN_OK;
}
static void decoder_checkpoint(void *ctx,uint64_t offset,bool paragraph){app_t *a=ctx;if(offset<=4)a->checkpoint_count=0;if(a->checkpoint_count<512)a->checkpoints[a->checkpoint_count++]=(pn_reader_anchor_t){.begin=offset,.paragraph=paragraph};}
/// 复核期间检查点写入独立数组，完成后一次换入，阅读中借用的数组不缩短。/ Verification checkpoints go to a separate array swapped in on completion, so the borrowed array never shrinks mid-reading.
static void verify_checkpoint(void *ctx,uint64_t offset,bool paragraph){app_t *a=ctx;if(offset<=4)a->verify_count=0;if(a->verify_count<512)a->verify_points[a->verify_count++]=(pn_reader_anchor_t){.begin=offset,.paragraph=paragraph};}
// 最近一次通过完整解码和摘要的深页书保留至多64个锚点，固定两槽复用内部存储。/ Keep at most 64 anchors from the last fully decoded and hashed deep restore in two fixed internal slots.
typedef struct {
    pn_journal_files_t files;
    pn_record_t record;
} decoder_cache_t;
#define DECODER_HEADER 37u
#define DECODER_STRIDE 8u
static bool decoder_cache_read(app_t *a,const pn_record_t *record,pn_text_encoding_t *encoding){
    const uint8_t *data=record->payload;
    if(record->size<DECODER_HEADER+4 || record->size>DECODER_HEADER+64*4 ||
        (record->size-DECODER_HEADER)%4 || memcmp(data,"PND1",4) ||
        memcmp(data+4,a->book.sha256,32) || data[36]<PN_TEXT_UTF8 || data[36]>PN_TEXT_GBK)return false;
    size_t count=(record->size-DECODER_HEADER)/4;
    for(size_t i=0;i<count;i++){
        const uint8_t *q=data+DECODER_HEADER+i*4;
        uint32_t packed=q[0]|((uint32_t)q[1]<<8)|((uint32_t)q[2]<<16)|((uint32_t)q[3]<<24);
        uint32_t offset=packed>>1;
        if(offset>=a->book_file.size || (i && offset<=a->checkpoints[i-1].begin) || (!i && offset>3))return false;
        a->checkpoints[i]=(pn_reader_anchor_t){.begin=offset,.paragraph=(packed&1)!=0};
    }
    a->checkpoint_count=count;*encoding=(pn_text_encoding_t)data[36];return true;
}
static void decoder_cache_save(const app_t *a,pn_journal_io_t *io,pn_record_t *record,pn_text_encoding_t encoding){
    uint8_t *data=record->payload;
    memcpy(data,"PND1",4);memcpy(data+4,a->book.sha256,32);data[36]=(uint8_t)encoding;
    size_t n=DECODER_HEADER;
    for(size_t i=0;i<a->checkpoint_count;i+=DECODER_STRIDE){
        uint32_t packed=(uint32_t)a->checkpoints[i].begin*2u+a->checkpoints[i].paragraph;
        for(unsigned j=0;j<4;j++)data[n++]=(uint8_t)(packed>>(8*j));
    }
    (void)pn_journal_save(io,data,n);
}
static pn_status_t inspect_deep_restore(app_t *a,const pn_text_source_t *source,pn_text_encoding_t *encoding){
    decoder_cache_t *cache=pn_alloc_tagged(a->pool,PN_MEM_INDEX,sizeof *cache);
    pn_journal_io_t io={0};
    if(cache){
        char path_a[PN_JOURNAL_PATH_MAX],path_b[PN_JOURNAL_PATH_MAX];
        snprintf(path_a,sizeof path_a,"%s/txt-decoder.a",a->state_directory);
        snprintf(path_b,sizeof path_b,"%s/txt-decoder.b",a->state_directory);
        (void)pn_journal_files_init(&cache->files,&a->state_media,&a->state_lease,path_a,path_b,&io);
    }
    bool hit=io.read && pn_journal_load(&io,&cache->record)==PN_OK && decoder_cache_read(a,&cache->record,encoding);
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,hit?"txt.restore.verify":"txt.restore.inspect");
    pn_book_id_t actual;
    pn_status_t s;
    if(hit){
        // 缓存只证明这份摘要的解码结果；本次必须再证明实际文件是该内容。/ The record certifies decoding only for its digest; authenticate the current file independently.
        s=pn_text_file_identity_pooled(a->pool,source,&actual);
    }else{
        s=pn_text_file_identity_cached(source,&actual);
        if(s==PN_OK && memcmp(actual.sha256,a->book.sha256,32))s=PN_STALE_JOB;
        if(s==PN_OK || s==PN_EMPTY)s=pn_text_file_inspect(a->pool,source,&actual,encoding,decoder_checkpoint,a);
    }
    if(s==PN_OK && memcmp(actual.sha256,a->book.sha256,32))s=PN_STALE_JOB;
    if(!hit && s==PN_OK && io.write_sync)decoder_cache_save(a,&io,&cache->record,*encoding);
    pn_profile_end(&span,s);
    pn_profile_io_t counts={.bytes=a->book_file.io_bytes,.reads=a->book_file.io_reads,.seeks=a->book_file.io_seeks};
    pn_profile_observe(a->pool,"txt.restore.source-io",s,0,&counts);
    pn_free(cache);return s;
}
static pn_status_t pn_reader_app_open_on_media_impl(pn_reader_app_t *app,pn_pool_t *pool,pn_media_t *media,const char *book_path,
    const char *font_path,const char *state_dir,int pixels,uint64_t now,const pn_book_id_t *trusted,uint64_t trusted_size){
    if(!app || !pool || !book_path || !*book_path || pixels<28 || pixels>PN_STYLE_BODY_MAX_PIXELS || (state_dir && !*state_dir))return PN_INVALID;
    if(app->impl)return PN_BUSY;
    if(strlen(book_path)>=PN_RECENT_PATH_MAX)return PN_LIMIT;
    app_t *a=pn_alloc_tagged(pool,PN_MEM_LAYOUT,sizeof *a);if(!a)return PN_NO_MEMORY;memset(a,0,sizeof *a);a->recent_basis=PN_RECENT_UNKNOWN_PROGRESS;a->pool=pool;a->last_now=now;pn_page_bitmap_init(&a->bitmap,pool);
    strcpy(a->book_path,book_path);a->recent_status=PN_EMPTY;
    a->style=a->saved_style=pn_style_default(pixels);
    a->style_inherited=true;a->status_bar_inherited=true;a->book_status_bar=pn_status_bar_prefs_default();
    if(!state_dir){pn_status_bar_set_book_override(NULL);a->applied_status_bar=pn_status_bar_active();}
    a->book_media=media?media:&a->local_media;pn_status_t status=PN_OK;
    if(!media){pn_media_init(a->book_media);status=pn_media_attach(a->book_media,1);}
    pn_text_source_t source={0},font_source=pn_font_reading_source(),fallback_source={0};pn_text_encoding_t encoding;
    if(status==PN_OK)status=pn_media_acquire(a->book_media,PN_MEDIA_READ,&a->book_lease);
    if(status==PN_OK)status=pn_text_file_open(&a->book_file,a->book_media,&a->book_lease,book_path,&source);
    bool fast=status==PN_OK && trusted && state_dir && source.size==trusted_size;
    if(fast){
        a->book=*trusted;
        status=open_state(a,state_dir,now);
        if(status==PN_OK && a->has_restore && a->restored.source_offset>PN_TXT_OPEN_PREFIX_BYTES){
            status=inspect_deep_restore(a,&source,&encoding);
        }else if(status==PN_OK){
            status=pn_text_file_inspect_prefix(&source,PN_TXT_OPEN_PREFIX_BYTES,&encoding,decoder_checkpoint,a);
            if(status==PN_OK){a->verify_book=true;a->opened_encoding=encoding;a->book_source=source;}
        }
    }else if(status==PN_OK){
        status=pn_text_file_inspect(pool,&source,&a->book,&encoding,decoder_checkpoint,a);
        if(status==PN_OK && state_dir)status=open_state(a,state_dir,now);
    }
    pn_font_preferences_t selected_fonts={0};bool has_selected_fonts=false,fonts_from_book=false;
    if(status==PN_OK && a->persistent){pn_journal_files_t global_files,book_files;pn_journal_io_t global_io,book_io;
        status=pn_layout_open_part(&a->global_bank,&global_files,&a->state_media,&a->state_lease,a->state_directory,NULL,PN_LAYOUT_FONTS,&global_io);
        if(status==PN_OK)status=pn_layout_open_part(&a->book_bank,&book_files,&a->state_media,&a->state_lease,a->state_directory,&a->book,PN_LAYOUT_FONTS,&book_io);
        if(status==PN_OK)status=pn_font_preferences_resolve(&global_io,&book_io,pool,&a->book,&selected_fonts,&fonts_from_book);
        if(status==PN_EMPTY)status=PN_OK;else if(status==PN_OK){
            // 所选字体缺失/被替换：本次用启动默认字体运行，保留记录不改。/ Missing or replaced selection: run with the startup default this time and keep the record unchanged.
            pn_status_t primary;
            // 快开时外置正文字体也只核对大小，完整SHA随后台复核。/ When fast opening, an external body font also checks size only, with the full SHA in background verification.
            pn_status_t (*open_font)(pn_pool_t *,const pn_font_reference_t *,pn_media_t *,const pn_media_lease_t *,pn_text_file_t *,pn_text_source_t *)=fast?pn_font_reference_open_file_fast:pn_font_reference_open_file;
#ifdef ESP_PLATFORM
            primary=selected_fonts.primary.kind==PN_FONT_FILE && !pn_sd_resource_path(selected_fonts.primary.path,PN_SD_FONTS) && !pn_scan_dirs_path_allowed(PN_SCAN_CAT_FONTS,selected_fonts.primary.path)?PN_EMPTY:selected_fonts.primary.kind==PN_FONT_FILE?open_font(pool,&selected_fonts.primary,a->book_media,&a->book_lease,&a->font_file,&font_source):pn_font_reference_verify_pooled(pool,&selected_fonts.primary,a->book_media,&a->book_lease);
#else
            primary=selected_fonts.primary.kind==PN_FONT_FILE?open_font(pool,&selected_fonts.primary,a->book_media,&a->book_lease,&a->font_file,&font_source):pn_font_reference_verify_pooled(pool,&selected_fonts.primary,a->book_media,&a->book_lease);
#endif
            if(primary==PN_OK && fast && selected_fonts.primary.kind==PN_FONT_FILE){a->verify_font=true;a->font_expected=selected_fonts.primary.identity;a->verify_font_handle=a->font_file.handle;}
            if(primary==PN_STALE_MEDIA)status=primary;
            else if(primary!=PN_OK)a->font_unavailable=true;
            else{has_selected_fonts=true;font_path=selected_fonts.primary.kind==PN_FONT_FILE?selected_fonts.primary.path:NULL;
                pn_status_t backup;
#ifdef ESP_PLATFORM
                backup=selected_fonts.fallback.kind==PN_FONT_FILE && !pn_sd_resource_path(selected_fonts.fallback.path,PN_SD_FONTS) && !pn_scan_dirs_path_allowed(PN_SCAN_CAT_FONTS,selected_fonts.fallback.path)?PN_EMPTY:selected_fonts.fallback.kind==PN_FONT_FILE?pn_font_reference_open_file(pool,&selected_fonts.fallback,a->book_media,&a->book_lease,&a->fallback_file,&fallback_source):pn_font_reference_verify_pooled(pool,&selected_fonts.fallback,a->book_media,&a->book_lease);
#else
                backup=selected_fonts.fallback.kind==PN_FONT_FILE?pn_font_reference_open_file(pool,&selected_fonts.fallback,a->book_media,&a->book_lease,&a->fallback_file,&fallback_source):pn_font_reference_verify_pooled(pool,&selected_fonts.fallback,a->book_media,&a->book_lease);
#endif
                if(backup==PN_STALE_MEDIA)status=backup;
                else if(backup!=PN_OK){a->font_unavailable=true;selected_fonts.fallback=(pn_font_reference_t){.kind=PN_FONT_RESIDENT};}}}
    }
    a->font_inherited=!fonts_from_book;
    if(status==PN_OK && has_selected_fonts && !a->font_unavailable){a->live_fonts=selected_fonts;a->fonts_known=true;}
    if(status==PN_OK && font_path){if(strlen(font_path)>=sizeof a->boot_primary)status=PN_LIMIT;else strcpy(a->boot_primary,font_path);}
    if(status==PN_OK){
        if(font_path && !a->font_file.handle){status=pn_media_acquire(a->book_media,PN_MEDIA_READ,&a->font_lease);if(status==PN_OK)status=pn_text_file_open(&a->font_file,a->book_media,&a->font_lease,font_path,&font_source);}
        if(status==PN_OK && font_path){a->font_source=font_source;a->external_font=true;}
        if(status==PN_OK)status=pn_font_open(&a->body,pool,&font_source,a->style.pixels);
        // 可选启动字体不可用时只替换运行字体；不吞介质失效/取消/占用，不覆盖原偏好。
        // An unavailable optional startup face only changes the runtime face; preserve media-loss/cancel/busy errors and saved preferences.
        if(status!=PN_OK && font_path && status!=PN_STALE_MEDIA && status!=PN_CANCELLED && status!=PN_BUSY){
            pn_font_close(&a->body);(void)pn_text_file_close(&a->font_file);if(a->font_lease.ticket)(void)pn_media_release(a->book_media,&a->font_lease);
            font_source=pn_font_reading_source();a->font_source=font_source;a->external_font=false;a->font_unavailable=true;a->fonts_known=false;a->boot_primary[0]=0;has_selected_fonts=false;
            status=pn_font_open(&a->body,pool,&font_source,a->style.pixels);
        }
    }
    pn_text_source_t builtin=pn_font_builtin_source();if(status==PN_OK)status=pn_font_open(&a->ui,pool,&builtin,24);
    if(status==PN_OK){a->pixels=pn_alloc_tagged(pool,PN_MEM_FRAME,684u*1216u/2u);a->glyphs=pn_alloc_tagged(pool,PN_MEM_LAYOUT,PN_PAGE_GLYPHS_MAX*sizeof *a->glyphs);if(!a->pixels || !a->glyphs)status=PN_NO_MEMORY;}
    if(status==PN_OK)status=pn_font_chain_init(&a->chain,pool,&a->body,NULL);
    pn_layout_t current;
    if(status==PN_OK && !pn_frame_bind(&a->frame,a->pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height()))status=PN_INVALID;
    // 首次排版/预绘前应用已保存字重与清晰度；OPEN接管已绘像素后再设置会留下旧灰阶。/ Apply saved weight/sharpness before initial layout and prepaint; setting them at OPEN leaves already painted pixels on the old appearance.
    if(status==PN_OK)status=ensure_body(a,a->style.pixels);
    if(status==PN_OK)status=layout(a,&current);
    pn_job_token_t token={1,1};pn_font_metrics_t metrics={0};
    if(status==PN_OK)status=build_metrics(a,&metrics);
    if(status==PN_OK)status=pn_reader_init(&a->reader,&source,encoding,&a->book,&current,&metrics,a->glyphs,PN_PAGE_GLYPHS_MAX,token,a->persistent?&a->save:NULL);
    if(status==PN_OK){a->reader.checkpoints=a->checkpoints;a->reader.checkpoint_count=a->checkpoint_count;}
    if(status==PN_OK)pn_reader_neighbors(&a->reader,pool);
    if(status==PN_OK)status=pn_display_init(&a->display,&a->frame,1,token);
    if(status==PN_OK && has_selected_fonts && selected_fonts.fallback.kind==PN_FONT_FILE)status=configure_fallback(a,selected_fonts.fallback.path,&fallback_source);
    else if(a->fallback_file.handle){pn_status_t closed=pn_text_file_close(&a->fallback_file);if(status==PN_OK)status=closed;}
    if(status!=PN_OK){(void)release_app(a);return status;}
    app->impl=a;return PN_OK;
}
pn_status_t pn_reader_app_open_on_media(pn_reader_app_t *app,pn_pool_t *pool,pn_media_t *media,const char *book_path,
    const char *font_path,const char *state_dir,int pixels,uint64_t now){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"txt.open");
    pn_status_t status=pn_reader_app_open_on_media_impl(app,pool,media,book_path,font_path,state_dir,pixels,now,NULL,0);pn_profile_end(&span,status);return status;
}
pn_status_t pn_reader_app_open_trusted(pn_reader_app_t *app,pn_pool_t *pool,pn_media_t *media,const char *book_path,
    const char *font_path,const char *state_dir,int pixels,uint64_t now,const pn_book_id_t *expected,uint64_t expected_size){
    if(!expected)return PN_INVALID;
    pn_profile_span_t span;pn_profile_begin(&span,pool,"txt.open-fast");
    pn_status_t status=pn_reader_app_open_on_media_impl(app,pool,media,book_path,font_path,state_dir,pixels,now,expected,expected_size);pn_profile_end(&span,status);return status;
}
bool pn_reader_app_verify_pending(const pn_reader_app_t *app){const app_t *a=app && app->impl?app->impl:NULL;return a && (a->verify_font || a->verify_book);}
pn_status_t pn_reader_app_verify_step(pn_reader_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;
    if(!a->verify_font && !a->verify_book)return PN_EMPTY;
    if(a->media_lost || a->suspended)return PN_BUSY;
    // 用户换了正文字体时旧字体文件已关闭，新字体走完整打开，不再复核旧引用。/ If the user switched body fonts the old file is closed and the new one opened fully, so drop the old reference check.
    if(a->verify_font && (a->font_file.handle!=a->verify_font_handle || !a->font_file.handle || a->font_preview || a->font_pending || a->font_view)){pn_text_file_verify_close(&a->verify);a->verify_font=false;}
    if(!a->verify_font && !a->verify_book)return PN_OK;
    if(!a->verify.impl){
        pn_status_t s=a->verify_font?pn_text_file_verify_begin(&a->verify,a->pool,&a->font_source,&a->font_expected,false,NULL,NULL)
            :pn_text_file_verify_begin(&a->verify,a->pool,&a->book_source,&a->book,true,verify_checkpoint,a);
        if(s!=PN_OK)return s;
    }
    pn_text_encoding_t encoding=a->opened_encoding;pn_status_t s=pn_text_file_verify_step(&a->verify,&encoding);
    if(s==PN_BUSY || s==PN_CANCELLED)return s;
    pn_text_file_verify_close(&a->verify);
    if(s!=PN_OK)return s;
    if(a->verify_font){a->verify_font=false;return a->verify_book?PN_BUSY:PN_OK;}
    a->verify_book=false;
    // 前段与完整探测得到的编码必须一致，否则调用方按完整路径重开。/ The prefix and full probes must agree on encoding; otherwise callers reopen through the complete path.
    if(encoding!=a->opened_encoding)return PN_CORRUPT;
    memcpy(a->checkpoints,a->verify_points,a->verify_count*sizeof *a->checkpoints);a->checkpoint_count=a->verify_count;a->reader.checkpoint_count=a->checkpoint_count;
    return PN_OK;
}
static pn_status_t record_recent(app_t *a){
    if(!a->persistent || !a->reader.has_visible)return PN_OK;
    pn_recent_item_t item;pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t status=pn_reader_app_recent_item(&(pn_reader_app_t){a},&item);
    if(status==PN_OK)status=pn_recent_files(&files,&a->state_media,&a->state_lease,a->state_directory,&io);
    if(status==PN_OK)status=pn_recent_touch_notify(&io,a->pool,&item,a->recent_observer,a->recent_observer_ctx);
    a->recent_status=status;if(status==PN_OK){a->recent_recorded=true;a->recent_pending=false;}return status;
}
pn_status_t pn_reader_app_recent_item(const pn_reader_app_t *app,pn_recent_item_t *out){
    const app_t *a=app?app->impl:NULL;if(!a || !out)return PN_INVALID;
    if(!a->reader.has_visible || (a->highlight_preview && a->recent_basis==PN_RECENT_UNKNOWN_PROGRESS))return PN_EMPTY;
    *out=(pn_recent_item_t){.book=a->book,.source_size=a->book_file.size,.format=1,.progress=a->recent_basis};
    strcpy(out->path,a->book_path);return PN_OK;
}
/// 复用前台选择和精确亚像素偏移，只生成可回收字形，不画正文或页脚。 / Reuse foreground face selection and exact subpixel offsets, generating only reclaimable glyphs without painting body/footer.
static pn_status_t warm_glyph(void *ctx,const pn_page_glyph_t *g){
    app_t *a=ctx;if(pn_chapter_hidden(g->chapter_mark) || !pn_warmable(a->style.vertical,g->source.codepoint))return PN_EMPTY;
    int want_px=g->heading?txt_heading_pixels(&a->style):g->quote?pn_style_quote_pixels(&a->style):a->style.pixels;
    bool changed=want_px!=a->style.pixels;
    pn_status_t s=changed?ensure_size(a,want_px):PN_OK;
    bool boost=s==PN_OK && (g->heading?a->style.chapter_bold:g->quote && (a->style.quote_flags&PN_STYLE_QUOTE_BOLD));
    if(boost)s=pn_font_weight(body(a),pn_style_bold_weight(a->style.weight));
    pn_font_choice_t choice;
    if(s==PN_OK)s=pn_style_fonts_choose(&a->special_fonts,g->heading?0:g->quote?1:2,chain(a),g->heading?a->style.chapter_face:g->quote?a->style.quote_face:PN_FONT_FACE_BODY,g->source.codepoint,&choice);
    PN_ORIGIN("explicit_warm",g->source.begin);
    if(s==PN_OK)s=choice.ignored?PN_EMPTY:pn_font_warm(choice.font,choice.codepoint,a->style.vertical?0:pn_body_x(g->x_64));
    PN_ORIGIN(NULL,0);
    if(boost){pn_status_t r=pn_font_weight(body(a),a->style.weight);if(s==PN_OK)s=r;}
    if(changed){pn_status_t r=ensure_size(a,a->style.pixels);if(s==PN_OK)s=r;}
    return s;
}
typedef struct {app_t *app;const pn_text_page_t *page;size_t budget;} bitmap_work_t; ///< 回调期借用，不保存邻页指针 / Callback-only borrowing, never retaining neighbor pointers
static pn_status_t bitmap_paint(void *ctx,pn_frame_t *frame,size_t first,size_t count,unsigned *missing){bitmap_work_t *work=ctx;return paint_text(work->app,frame,work->page->glyphs,first,count,work->page->count,&work->app->bitmap_guide,missing,true);}
static pn_status_t bitmap_visit(void *ctx,const pn_text_page_t *page,pn_reader_anchor_t anchor,pn_job_token_t token){
    bitmap_work_t *work=ctx;app_t *a=work->app;if(!a->bitmap.enabled)return PN_EMPTY;
    if(!bitmap_key(a,token,anchor) || (!a->bitmap.working && !a->bitmap.ready)){
        pn_status_t s=pn_page_bitmap_begin(&a->bitmap,page->count);if(s!=PN_OK)return s;
        if(a->style.background){pn_cache_pin(&a->bitmap.owner);s=pn_paper_draw_style(&a->paper,&a->style,&a->bitmap.frame);pn_cache_unpin(&a->bitmap.owner);if(s!=PN_OK){pn_page_bitmap_invalidate(&a->bitmap);return s;}}
        a->bitmap_token=token;a->bitmap_anchor=anchor;a->bitmap_guide=INT_MIN;
    }
    if(a->bitmap.ready)return PN_EMPTY;
    work->page=page;pn_cache_class_t kind=a->pool->speculative_kind;pn_cache_speculate(a->pool,true);a->pool->speculative_kind=PN_CACHE_NEIGHBOR;
    pn_status_t s=pn_page_bitmap_step(&a->bitmap,bitmap_paint,work,work->budget);a->pool->speculative_kind=kind;pn_cache_speculate(a->pool,false);return s;
}
static pn_status_t bitmap_prepare(app_t *a,size_t budget){
    bitmap_work_t work={.app=a,.budget=budget};pn_profile_span_t span;pn_profile_begin(&span,a->pool,"txt.bitmap.step");
    pn_status_t s=pn_reader_visit_next(&a->reader,bitmap_visit,&work);pn_profile_end(&span,s);
    if(s==PN_EMPTY && a->bitmap.working)pn_page_bitmap_invalidate(&a->bitmap);
    if(s==PN_NO_MEMORY){pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,true);return PN_EMPTY;}return s;
}
pn_status_t pn_reader_app_font_room(pn_reader_app_t *app,bool retry){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;
    for(size_t i=0;i<a->display.count;i++)if(a->display.slots[i].state!=PN_BUFFER_FREE)return PN_BUSY;
    pn_dual_memory(a->pool,"font");
    pn_status_t s=pn_reader_app_trim_bitmap(app);if(s!=PN_OK)return s;
    if(retry || pn_pool_available(a->pool)<1024u*1024 || pn_pool_largest(a->pool)<128u*1024){
        if(!pn_cache_owner_protected(a->pool,&a->reader.cache))pn_reader_neighbors(&a->reader,a->reader.neighbor_pool);
        (void)pn_cache_reclaim_pure(a->pool,retry?SIZE_MAX:1024u*1024);
    }
    if(retry){
        for(pn_cache_owner_t *o=a->pool->caches;o;o=o->next)
            if(o->kind==PN_CACHE_GLYPH && pn_cache_owner_protected(a->pool,o))return PN_BUSY;
        suspend_fonts(a);
    }
    return PN_OK;
}
pn_status_t pn_reader_app_trim_bitmap(pn_reader_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;
    if(a->pool->protect_depth || a->pool->speculative)return PN_BUSY;
    resume_abort_retry(a);
    if(pn_cache_owner_protected(a->pool,&a->bitmap.owner))return PN_BUSY;
    bool enabled=a->bitmap.enabled;pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,enabled);
    return PN_OK;
}
pn_status_t pn_reader_app_prerender(pn_reader_app_t *app,bool enable){if(!app || !app->impl)return PN_INVALID;resume_abort_retry(app->impl);pn_page_bitmap_enable(&((app_t *)app->impl)->bitmap,enable);return PN_OK;}
pn_page_bitmap_stats_t pn_reader_app_prerender_stats(const pn_reader_app_t *app){return pn_page_bitmap_stats(app && app->impl?&((app_t *)app->impl)->bitmap:NULL);}
bool pn_reader_app_warm_pending(const pn_reader_app_t *app){
    const app_t *a=app?app->impl:NULL;return a && bitmap_allowed(a) && (a->bitmap.working || (!a->bitmap.ready && pn_reader_warm_pending(&a->reader)));
}
/// 面板扫描期间的一小步：先为待确认页排下一页，再每次预热8个字形；不呈现、不改提交状态。
/// One small step during a panel scan: lay out the page after the pending one, then warm 8 glyphs per call; never presents or changes committed state.
pn_status_t pn_reader_app_overlap(pn_reader_app_t *app){
    app_t *a=app?app->impl:NULL;
    if(a && pn_resume_pending(&a->resume))return PN_EMPTY;
    if(!a || a->suspended || a->media_lost || a->style_preview || a->style_pending || a->font_preview || a->font_pending || a->font_view)return PN_EMPTY;
    if(a->bitmap.frame.pixels && !pn_reader_next_ready(&a->reader)){bool enabled=a->bitmap.enabled;pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,enabled);}
    pn_status_t status=pn_reader_prefetch(&a->reader);if(status!=PN_OK && status!=PN_EMPTY)return PN_EMPTY;
    pn_status_t painted=bitmap_prepare(a,8);if(painted==PN_OK)return PN_OK;if(painted!=PN_EMPTY || a->bitmap.ready || !pn_reader_warm_pending(&a->reader))return status==PN_OK?PN_OK:PN_EMPTY;
    pn_cache_class_t kind=a->pool->speculative_kind;pn_cache_speculate(a->pool,true);a->pool->speculative_kind=PN_CACHE_GLYPH;
    pn_status_t warmed=pn_reader_warm_next(&a->reader,warm_glyph,a,8);a->pool->speculative_kind=kind;pn_cache_speculate(a->pool,false);return warmed==PN_OK?PN_OK:PN_EMPTY;
}
/// 邻页/字形就绪后才推进可选落盘；BUSY让空闲调度继续，扫描重叠入口不调用。/ Persist only after neighbor/glyph work; BUSY requests another idle tick, never a scan-overlap call.
static pn_status_t index_idle(app_t *a,pn_status_t status){
    if(status!=PN_EMPTY)return status;
    pn_status_t stored=pn_page_index_flush(&a->page_index,false);
    return stored==PN_CANCELLED?stored:(stored==PN_BUSY || stored==PN_OK)?PN_OK:PN_EMPTY;
}
pn_status_t pn_reader_app_prefetch(pn_reader_app_t *app){
    if(app && app->impl && pn_resume_pending(&((app_t *)app->impl)->resume))return PN_EMPTY;
    if(!app || !app->impl)return PN_EMPTY;
    app_t *a=app->impl;
    if(a->suspended || a->media_lost || a->style_preview || a->style_pending || a->font_preview || a->font_pending || a->font_view)return PN_BUSY;
    if(a->bitmap.frame.pixels && !pn_reader_next_ready(&a->reader)){bool enabled=a->bitmap.enabled;pn_page_bitmap_enable(&a->bitmap,false);pn_page_bitmap_enable(&a->bitmap,enabled);}
    pn_status_t status=pn_reader_prefetch(&a->reader);
    if(status==PN_OK || status==PN_EMPTY){pn_status_t painted=bitmap_prepare(a,8);if(painted==PN_OK)return PN_OK;if(painted!=PN_EMPTY)return painted;if(a->bitmap.ready)return index_idle(a,status);}
    if(status==PN_OK || status==PN_EMPTY){pn_profile_span_t span;pn_profile_begin(&span,a->pool,"txt.glyph-warm");pn_cache_class_t kind=a->pool->speculative_kind;pn_cache_speculate(a->pool,true);a->pool->speculative_kind=PN_CACHE_GLYPH;
        pn_status_t warmed=pn_reader_warm_next(&a->reader,warm_glyph,a,24);a->pool->speculative_kind=kind;pn_cache_speculate(a->pool,false);pn_profile_end(&span,warmed);
        if(warmed!=PN_OK && warmed!=PN_EMPTY && warmed!=PN_NO_MEMORY)return warmed;}
    return pn_reader_warm_pending(&a->reader)?status:index_idle(a,status);
}
// 布局改变后换key，缓存故障不阻止阅读；取消可重试。/ Switch keys after reflow; cache failures never block reading, cancellation can retry.
#include "pn_resume_txt.inc"
static pn_status_t index_layout(app_t *a){
    if(!a->persistent || a->index_generation==a->reader.token.generation)return PN_OK;
    // 新键失败时不得继续使用上一字体/布局的身份。/ A failed new key must never retain the previous font/layout identity.
    pn_resume_close(&a->resume);a->resume_bound=false;a->resume_key_valid=false;
    a->reader.index=NULL;pn_page_index_close(&a->page_index);a->build_flushed=0;a->build_flushing=a->build_failed=a->build_complete=a->build_metrics=false;
    pn_text_source_t source;pn_book_id_t key;pn_status_t s=body_source(a,&source);
    // TXT冷回翻修正独立换键，旧解码检查点产生的短页不能导入新表；EPUB键不变。/ Version the TXT cold-reverse correction so old decoder-checkpoint fragments cannot enter new tables; EPUB keys stay unchanged.
    pn_style_t effective=a->style;pn_style_fonts_effective(&a->special_fonts,&effective);
    if(s==PN_OK)s=pn_page_index_key(&a->book,&effective,&source,chain(a),(unsigned)a->reader.decoder.encoding|0x200u,&key);
    if(s==PN_OK){a->resume_key=key;a->resume_key_valid=true;}
    if(s==PN_OK)s=pn_page_index_open(&a->page_index,a->pool,&a->state_media,&a->state_lease,a->state_directory,&a->book,&key);
    if(s==PN_OK && pn_page_index_tf_directory())s=pn_page_index_use_tf(&a->page_index,a->book_media,&a->book_lease,pn_page_index_tf_directory());
    if(s==PN_CANCELLED || s==PN_STALE_MEDIA)return s;
    a->index_generation=a->reader.token.generation;if(s==PN_OK)a->reader.index=&a->page_index;return PN_OK;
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
/// 同步底部「返回跳转前位置」独立保留高度；仅当正文可用高度变化时才重排，避免无底栏模式下返回条遮挡正文。
/// Sync reserved bottom height for the return-to-origin strip; reflows only when body height actually changes so prose is never covered.
static bool sync_return_bar(app_t *a,bool want){
    if(!a)return false;
    int before_h=a->reader.layout.height,before_w=a->reader.layout.width;
    pn_status_bar_set_return_bar(want);
    pn_layout_t next;
    if(layout(a,&next)!=PN_OK || (next.height==before_h && next.width==before_w))return false;
    if(pn_reader_reflow(&a->reader,&next)==PN_OK){
        (void)pn_display_set_token(&a->display,a->reader.token);
    }
    pn_page_bitmap_invalidate(&a->bitmap);
    a->first_paint.ready=false;a->resume_good=false;a->resume_pixels_ready=false;a->force_full=true;
    return true;
}
static pn_status_t step_location(pn_reader_app_t *app,pn_reader_action_t action,bool jump,uint64_t jump_offset,uint64_t now,
    pn_reader_present_fn present,void *ctx,bool *committed,int return_hint){
    if(committed)*committed=false;
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present || action<PN_APP_OPEN || action>PN_APP_BEGINNING)return PN_INVALID;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;a->last_now=now;a->resume_pixels_ready=false;
    resume_abort_retry(a);pn_page_index_abort(&a->page_index);
    if(a->media_lost)return PN_STALE_MEDIA;
    if(a->suspended)return PN_BUSY;
    pn_read_intent_t intent=PN_READ_CURRENT;uint64_t offset=0;
    if(jump){intent=PN_READ_JUMP;offset=jump_offset;}
    else if(action==PN_APP_OPEN && !a->reader.has_visible){intent=a->has_restore?PN_READ_JUMP:PN_READ_FIRST;offset=a->restored.source_offset;}
    else if(action==PN_APP_NEXT)intent=PN_READ_NEXT;
    else if(action==PN_APP_PREVIOUS)intent=PN_READ_PREVIOUS;
    else if(action==PN_APP_BEGINNING)intent=PN_READ_FIRST;
    // 确认继续阅读后丢弃跳转返回点；摘录预览态保留返回点并禁止覆写进度与近期记录。
    // Discard the jump origin after confirmed continued reading; highlight preview locks the return anchor and suppresses progress/recent writes.
    bool dismiss_return=!jump && (action==PN_APP_BEGINNING || (!a->highlight_preview && (action==PN_APP_NEXT || action==PN_APP_PREVIOUS)));
    bool show_return=dismiss_return?false:return_hint<0?a->has_bookmark_origin:return_hint!=0;
    bool prev_return_bar=pn_status_bar_return_bar();
    bool return_resized=sync_return_bar(a,!a->draft_render && !a->font_view && show_return);
    pn_reader_receipt_t receipt;bool prepared=false;
    if(a->unshown_layout){
        prepared=pn_reader_prepared(&a->reader,&receipt)==PN_OK;
        if(prepared && (return_resized || action!=PN_APP_OPEN || jump || a->font_view || receipt.intent!=intent)){
            (void)pn_reader_complete(&a->reader,&receipt,false,now);prepared=false;
        }
        a->unshown_layout=false;
    }
    pn_status_t s=index_layout(a);
    if(s!=PN_OK){if(prepared)(void)pn_reader_complete(&a->reader,&receipt,false,now);if(return_resized)(void)sync_return_bar(a,prev_return_bar);return s;}
    pn_viewport_plan_t plan;pn_viewport_plan_build(&a->style,&plan);
    bool dual_next=false,dual_prev=false;pn_reader_anchor_t saved_prev={0};
    if(plan.dual && !jump){
        if(action==PN_APP_NEXT && a->reader.has_visible){
            uint64_t next_off=a->spread_end>a->reader.visible.begin?a->spread_end:a->reader.visible.end;
            if(next_off>=a->reader.decoder.source.size)return PN_EMPTY;
            intent=PN_READ_JUMP;offset=next_off;dual_next=true;saved_prev=a->reader.visible;
        }else if(action==PN_APP_PREVIOUS && a->reader.has_visible){
            if(a->spread_prev_count>0){
                intent=PN_READ_JUMP;offset=a->spread_prev[a->spread_prev_count-1].begin;dual_prev=true;
            }else{
                if(a->reader.visible.begin<=a->reader.decoder.content_begin)return PN_EMPTY;
                uint64_t back_off=0;pn_status_t bs=txt_cold_back_two(a,&back_off);
                if(bs!=PN_OK)return bs;
                intent=PN_READ_JUMP;offset=back_off;dual_prev=true;
            }
        }
    }
    if(prepared){
        s=a->reader.decoder.source.validate?a->reader.decoder.source.validate(a->reader.decoder.source.ctx):PN_OK;
        if(s!=PN_OK)(void)pn_reader_complete(&a->reader,&receipt,false,now);
    }else{
        s=(!return_resized && !jump && !dual_next && !dual_prev && action!=PN_APP_BEGINNING)?resume_prepare(a,intent,&receipt):PN_EMPTY;
        if(s==PN_EMPTY)s=pn_reader_prepare(&a->reader,intent,offset,&receipt);
    }
    if(s==PN_OK && !a->resume_pixels_ready){
        s=txt_prepare_spread(a,&plan,&receipt);
        if(s!=PN_OK)(void)pn_reader_complete(&a->reader,&receipt,false,now);
    }
    if(s!=PN_OK){if(return_resized)(void)sync_return_bar(a,prev_return_bar);return s;}
    a->chapter_basis=txt_section_progress(a,receipt.anchor,receipt.intent==PN_READ_NEXT);
    pn_draw_lease_t lease={0};pn_frame_t *frame=NULL;s=pn_display_begin_draw(&a->display,a->reader.token,&lease,&frame);
    if(s==PN_OK)s=a->font_view?paint_font_view(a,frame):render(a,frame,&receipt,show_return);
    if(s==PN_OK && !a->font_view && a->body_layer.paint)s=a->body_layer.paint(a->body_layer.ctx,frame);
    if(s==PN_OK && !a->font_view && a->sheet_paint)s=paint_sheet(a,frame);
    bool turn=intent==PN_READ_NEXT || intent==PN_READ_PREVIOUS;
    pn_refresh_t profile=a->sheet_paint?PN_REFRESH_GL16:pn_refresh_policy_next(&a->refresh,!a->reader.has_visible || a->force_full,turn);
    if(s==PN_OK)s=pn_display_publish(&a->display,&lease,receipt.ticket,profile);
    if(s!=PN_OK){if(lease.ticket)(void)pn_display_discard(&a->display,&lease);(void)pn_reader_complete(&a->reader,&receipt,false,now);if(return_resized)(void)sync_return_bar(a,prev_return_bar);return s;}
    pn_display_job_t job;s=pn_display_start(&a->display,&job);if(s!=PN_OK){(void)pn_reader_complete(&a->reader,&receipt,false,now);if(return_resized)(void)sync_return_bar(a,prev_return_bar);return s;}
    pn_status_t shown=present(ctx,job.frame,job.profile);pn_status_t completed=pn_display_complete(&a->display,&job,shown==PN_OK);
    if(!a->font_view && !a->sheet_paint && a->body_layer.complete)a->body_layer.complete(a->body_layer.ctx,job.frame,shown==PN_OK && completed==PN_OK);
    if(shown!=PN_OK || completed!=PN_OK || a->sheet_paint){if((shown!=PN_OK || completed!=PN_OK) && return_resized)(void)sync_return_bar(a,prev_return_bar);a->force_full=true;}
    else {a->force_full=false;pn_refresh_policy_commit(&a->refresh,profile,turn);}
    pn_save_policy_t *saved_policy=a->reader.save;
    if(a->highlight_preview)a->reader.save=NULL;
    pn_status_t confirmed=pn_reader_complete(&a->reader,&receipt,shown==PN_OK && completed==PN_OK,now);
    a->reader.save=saved_policy;
    if(shown!=PN_OK)return shown;
    if(completed!=PN_OK)return completed;
    if(confirmed!=PN_OK)return confirmed;
    if(a->chapter_basis>=0 && chapter_slot(pn_status_bar_active(),PN_SBAR_SLOT_CHAPTER_PAGES)){
        a->reader.reflow_origin=a->numbering.first;a->reader.reflow_paragraph=a->numbering.first_paragraph;
    }
    a->last_confirmed=true;a->resume_dirty=a->resume_next_dirty=true;
    if(dual_next){
        if(a->spread_prev_count<64u)a->spread_prev[a->spread_prev_count++]=saved_prev;
        else{memmove(a->spread_prev,a->spread_prev+1,63u*sizeof *a->spread_prev);a->spread_prev[63]=saved_prev;}
    }else if(dual_prev && a->spread_prev_count>0){
        a->spread_prev_count--;
    }else if(jump || action==PN_APP_BEGINNING){
        a->spread_prev_count=0;
    }
    if(dismiss_return)a->has_bookmark_origin=false;
    if(committed)*committed=true;
    if(!a->highlight_preview){
        uint64_t end_off=(plan.dual && a->spread_end>a->reader.visible.end)?a->spread_end:a->reader.visible.end;
        a->recent_basis=(uint16_t)offset_basis(end_off,a->reader.decoder.source.size);
        if(a->persistent && (!a->recent_recorded || a->recent_basis==10000))a->recent_pending=true;
        if(a->recent_pending)a->recent_due=now>UINT64_MAX-1500?UINT64_MAX:now+1500;
    }
    return a->persistent?pn_save_policy_tick(&a->save,now):PN_OK;
}
pn_status_t pn_reader_app_step(pn_reader_app_t *app,pn_reader_action_t action,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(action==PN_APP_PREV_CHAPTER || action==PN_APP_NEXT_CHAPTER){
        if(!app || !app->impl)return PN_INVALID;
        app_t *a=app->impl;
        a->last_confirmed=false;
        if(!present || now<a->last_now)return PN_INVALID;
        if(a->media_lost)return PN_STALE_MEDIA;
        if(a->suspended)return PN_BUSY;
        // TXT 只识别章标题供显示，尚无章节导航。/ TXT detects headings for display and has no chapter navigation.
        return PN_EMPTY;
    }
    if(app && app->impl && (action==PN_APP_SMALLER || action==PN_APP_LARGER)){
        pn_style_t candidate=((app_t *)app->impl)->style;int size=candidate.pixels+(action==PN_APP_SMALLER?-2:2);if(size<28 || size>PN_STYLE_BODY_MAX_PIXELS)return PN_EMPTY;candidate.pixels=(uint16_t)size;
        return pn_reader_app_style_apply(app,&candidate,now,present,ctx);
    }
    return step_location(app,action,false,0,now,present,ctx,NULL,-1);
}
pn_status_t pn_reader_app_tick(pn_reader_app_t *app,uint64_t now){if(!app || !app->impl)return PN_INVALID;app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;a->last_now=now;return a->persistent?pn_save_policy_tick(&a->save,now):PN_OK;}
pn_status_t pn_reader_app_recent_idle(pn_reader_app_t *app,uint64_t now){
    if(!app || !app->impl)return PN_EMPTY;
    app_t *a=app->impl;if(!a->recent_pending || a->suspended || a->media_lost || !a->reader.has_visible || a->force_full || a->font_preview || a->style_preview || now<a->last_now || now<a->recent_due)return PN_EMPTY;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"storage.recent");s=record_recent(a);pn_profile_end(&span,s);
    if(s!=PN_OK)a->recent_due=now>UINT64_MAX-1000?UINT64_MAX:now+1000;
    return s;
}
pn_status_t pn_reader_app_progress(const pn_reader_app_t *app,pn_txt_progress_t *progress){if(!app || !app->impl)return PN_INVALID;return pn_reader_progress(&((app_t *)app->impl)->reader,progress);}
pn_status_t pn_reader_app_percent(const pn_reader_app_t *app,unsigned *basis){
    if(!app || !app->impl || !basis)return PN_INVALID;
    const app_t *a=app->impl;if(!a->reader.has_visible)return PN_EMPTY;
    uint64_t end_off=(pn_landscape_dual_active() && a->spread_end>a->reader.visible.end)?a->spread_end:a->reader.visible.end;
    *basis=offset_basis(end_off,a->reader.decoder.source.size);return PN_OK;
}
pn_status_t pn_reader_app_recent_percent(const pn_reader_app_t *app,unsigned *basis){
    const app_t *a=app?app->impl:NULL;if(!a || !basis)return PN_INVALID;
    if(a->recent_basis==PN_RECENT_UNKNOWN_PROGRESS)return PN_EMPTY;
    *basis=a->recent_basis;return PN_OK;
}
pn_status_t pn_reader_app_suspend(pn_reader_app_t *app,uint64_t now){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;
    resume_abort_retry(a);pn_page_index_abort(&a->page_index);
    if(a->media_lost)return PN_STALE_MEDIA;
    if(!a->reader.has_visible || a->force_full || a->style_preview || a->font_preview || a->font_pending || a->global_pending || a->style_pending)return PN_BUSY;
    pn_status_t status=pn_media_validate(a->book_media,&a->book_lease);if(status!=PN_OK)return status;
    // 首页可直接合并已确认条目；近期日志在首显后提交，释放/关闭仍强制保存；摘录预览态保留原进度。
    // Home can merge the confirmed item directly; commit recents after first display, with mandatory saving before release/close; highlight preview preserves original recents.
    if(a->persistent && (!a->highlight_preview || a->recent_basis!=PN_RECENT_UNKNOWN_PROGRESS))a->recent_pending=true;
    // 页码索引只是可重建缓存，不再挡在离开阅读后的首显之前；由调用者空闲写出，关闭仍强制写出。
    // The page index is a rebuildable cache and no longer precedes the first display after leaving the reader; callers write it when idle and close still forces it.
    if(status==PN_OK){(void)pn_reader_app_trim_bitmap(app);pn_status_bar_set_return_bar(false);pn_status_bar_set_book_override(NULL);a->last_now=now;a->suspended=true;}return status;
}
bool pn_reader_app_deferred_pending(const pn_reader_app_t *app){if(!app || !app->impl)return false;const app_t *a=app->impl;return (a->persistent && (a->save.dirty || a->recent_pending)) || pn_page_index_pending(&a->page_index);}
pn_status_t pn_reader_app_deferred_flush(pn_reader_app_t *app){
    if(!pn_reader_app_deferred_pending(app))return PN_EMPTY;
    app_t *a=app->impl;
    pn_status_t cancelled=pn_cancel_checkpoint();if(cancelled!=PN_OK)return cancelled;
    // 先进度后索引：进度是用户数据，索引可重建。/ Progress first, then the index: progress is user data, the index is rebuildable.
    if(a->persistent && a->save.dirty){pn_status_t saved=pn_save_policy_flush(&a->save,a->last_now);if(saved!=PN_OK)return saved;}
    if(a->persistent && a->recent_pending){cancelled=pn_cancel_checkpoint();if(cancelled!=PN_OK)return cancelled;return record_recent(a);}
    if(!pn_page_index_pending(&a->page_index))return PN_OK;
    // 索引可重建；其失败/分步未完不冒充用户进度保存失败。/ Indexes are rebuildable; failed/incomplete persistence never masquerades as failed user-progress saving.
    pn_status_t cached=pn_page_index_flush(&a->page_index,true);return cached==PN_CANCELLED?cached:PN_OK;
}
/// 只更新已确认正文的顶部状态，不翻页、不提交位置或刷新策略计数。/ Update only the confirmed page's status, without navigation, position commits or refresh-policy counts.
pn_status_t pn_reader_app_chapter_tick(pn_reader_app_t *app,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;
    pn_chapter_pages_t *c=&a->numbering;
    if(a->suspended || a->force_full || (!c->pending && !c->refresh))return PN_EMPTY;
    if(c->refresh)return pn_reader_app_status_refresh(app,present,ctx);
    if(c->generation!=a->reader.token.generation || a->media_lost){c->pending=false;return PN_EMPTY;}
    if(pn_cancel_checkpoint()!=PN_OK)return PN_CANCELLED;
    uint64_t end=0;
    pn_status_t s=PN_OK;
    pn_text_reader_t probe=a->reader.decoder;
    probe.cursor=chapter_cursor(c);
    bool next_paragraph=c->paragraph;
    pn_page_index_entry_t cached;
    if(probe.cursor==c->visible){end=c->visible_end;next_paragraph=c->after_visible_paragraph;}
    else if(pn_page_index_near(&a->page_index,0,probe.cursor,false,&cached) && cached.begin==probe.cursor && (bool)(cached.flags&1)==c->paragraph){
        end=cached.end;next_paragraph=(cached.flags&2)!=0;
    }else{
        pn_text_page_t p={.capacity=a->reader.page.capacity};
        p.glyphs=pn_alloc_optional(a->pool,PN_MEM_LAYOUT,p.capacity*sizeof *p.glyphs);
        if(!p.glyphs)s=PN_NO_MEMORY;
        else s=pn_text_paginate(&probe,&a->reader.layout,&a->reader.metrics,c->paragraph,&p);
        if(s==PN_OK){end=p.end;next_paragraph=p.next_paragraph_start;}
        pn_free(p.glyphs);
    }
    if(chapter_cursor(c)<c->visible && end>c->visible && end!=c->visible_end){
        end=c->visible;next_paragraph=c->visible_paragraph;
    }
    if(s==PN_CANCELLED)return s;
    if(s!=PN_OK || !chapter_pages_append(c,a->pool,end)){c->pending=false;return s==PN_OK?PN_NO_MEMORY:s;}
    c->paragraph=next_paragraph;
    if(end<c->end)return PN_BUSY;
    c->pending=false;
    a->chapter_page=chapter_page_at(c,a->reader.visible.begin);
    c->refresh=true;
    return pn_reader_app_status_refresh(app,present,ctx);
}
pn_status_t pn_reader_app_status_refresh(pn_reader_app_t *app,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->suspended || !a->reader.has_visible || !a->ui.impl || a->style.hide_bars)return PN_EMPTY;
    if(a->reader.preparing || a->display.active>=0 || a->display.queued>=0)return PN_BUSY;
    if(a->media_lost)return PN_STALE_MEDIA;
    pn_status_t status=pn_media_validate(a->book_media,&a->book_lease);if(status!=PN_OK)return status;
    pn_w_status_snapshot_t current=pn_w_status_snapshot();
    if(!a->numbering.refresh && current.battery==a->status.battery && current.charging==a->status.charging && !strcmp(current.clock,a->status.clock))return PN_EMPTY;
    // 可选续读包可能借用正文帧，重绘前先撤回；不写进度。/ Revoke a disposable resume writer's frame borrow before repainting; no progress writes.
    resume_abort_retry(a);
    bool use_rails=pn_style_uses_side_rails(&a->style);
    if(use_rails || pn_status_bar_active().enabled){
        if(!use_rails && pn_status_bar_active().position==PN_SBAR_POS_OFF){a->status=current;return PN_EMPTY;}
        if(!use_rails && (a->style.background==PN_READING_BACKGROUND_EXTERNAL || pn_style_has_bg_margins(&a->style)))
            status=pn_reader_bar_restore_paper(&a->paper,&a->style,&a->frame);
        pn_reader_receipt_t fake={.anchor=a->reader.visible};
        if(status==PN_OK)status=paint_footer(a,&a->frame,&fake,a->has_bookmark_origin,0,true);
    }else{
        status=pn_paper_region_style(&a->paper,&a->style,&a->frame,0,PN_READER_TOP);
        if(status==PN_OK)status=pn_reader_status_text(&a->ui,&a->frame);
    }
    if(status==PN_OK)status=present(ctx,&a->frame,PN_REFRESH_GL16);
    if(status==PN_OK){a->status=current;a->numbering.refresh=false;}
    return status;
}
pn_status_t pn_reader_app_resume(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(now<a->last_now)return PN_INVALID;
    resume_abort_retry(a);pn_page_index_abort(&a->page_index);
    if(!a->suspended)return PN_BUSY;
    pn_status_t status=a->media_lost?PN_STALE_MEDIA:pn_media_validate(a->book_media,&a->book_lease);if(status!=PN_OK)return status;
    sync_book_status_bar(a);
    pn_status_bar_prefs_t eff=pn_status_bar_active();
    if(memcmp(&a->applied_status_bar,&eff,sizeof eff)!=0){
        a->suspended=false;
        status=pn_reader_app_relayout_chrome(app,now,present,ctx);
        if(status==PN_OK){a->applied_status_bar=eff;pn_status_bar_set_return_bar(a->has_bookmark_origin);a->force_full=false;a->refresh.turns=0;}
        else{a->suspended=true;pn_status_bar_set_book_override(NULL);}
        return status;
    }
    pn_w_status_snapshot_t current=pn_w_status_snapshot();
    if(!a->style.hide_bars && a->ui.impl && (current.battery!=a->status.battery || current.charging!=a->status.charging || strcmp(current.clock,a->status.clock))){
        bool use_rails=pn_style_uses_side_rails(&a->style);
        if(use_rails || pn_status_bar_active().enabled){
            pn_status_t restored=PN_OK;
            if(!use_rails && (a->style.background==PN_READING_BACKGROUND_EXTERNAL || pn_style_has_bg_margins(&a->style)))
                restored=pn_reader_bar_restore_paper(&a->paper,&a->style,&a->frame);
            pn_reader_receipt_t fake={.anchor=a->reader.visible};
            if(restored==PN_OK && paint_footer(a,&a->frame,&fake,a->has_bookmark_origin,0,true)==PN_OK)a->status=current;
        }
        else if(pn_paper_region_style(&a->paper,&a->style,&a->frame,0,PN_READER_TOP)==PN_OK && pn_reader_status_text(&a->ui,&a->frame)==PN_OK)a->status=current;
    }
    status=present(ctx,&a->frame,PN_REFRESH_GC16);a->last_now=now;
    if(status==PN_OK){pn_status_bar_set_return_bar(a->has_bookmark_origin);a->suspended=false;a->force_full=false;a->refresh.turns=0;}
    else pn_status_bar_set_book_override(NULL);
    return status;
}
pn_status_t pn_reader_app_retained_source(const pn_reader_app_t *app,pn_media_t *media,const char *path){
    if(!app || !app->impl || !media || !path)return PN_INVALID;
    const app_t *a=app->impl;if(a->book_media!=media || strcmp(a->book_path,path))return PN_STALE_JOB;
    return pn_media_validate(media,&a->book_lease);
}
static pn_status_t verify_sources(app_t *a){
    if(a->media_lost)return PN_STALE_MEDIA;
    pn_status_t s=pn_text_file_verify_handle(a->pool,&a->book_file);
    if(s==PN_OK && a->font_live.impl)s=pn_font_set_verify_retained(&a->font_live);
    else if(s==PN_OK)s=pn_font_verify_retained(&a->body);
    if(s==PN_OK)s=pn_font_verify_retained(&a->ui);
    if(s==PN_OK && a->fallback_file.handle)s=pn_text_file_verify_handle(a->pool,&a->fallback_file);
    return s;
}
static bool unshown(const app_t *a){return !a->reader.has_visible && (!a->reader.preparing || a->unshown_layout) && !a->suspended && !a->style_preview && !a->font_preview && !a->font_pending && !a->global_pending && !a->style_pending && !a->body_layer.paint && a->display.active<0 && a->display.queued<0;}
pn_status_t pn_reader_app_prepare_unshown_sources(pn_reader_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!unshown(a))return PN_BUSY;
    pn_book_id_t id;pn_status_t s=a->external_font?pn_font_source_identity(&a->font_source,&id):pn_font_verify_retained(&a->body);
    if(s==PN_OK)s=pn_font_chain_validate(&a->chain);
    if(s==PN_OK)s=pn_style_fonts_validate(&a->special_fonts);
    if(s==PN_OK)s=pn_media_validate(a->book_media,&a->book_lease);
    return s;
}
pn_status_t pn_reader_app_prepare_unshown(pn_reader_app_t *app){
    pn_status_t s=pn_reader_app_prepare_unshown_sources(app);if(s!=PN_OK)return s;
    app_t *a=app->impl;
    if(s==PN_OK && !a->unshown_layout){
        // 不打开可写页索引，也不调用显示；候选由正常OPEN接管或直接析构。
        // Open no writable page index and never present; normal OPEN takes the candidate, or destruction releases it.
        pn_reader_receipt_t receipt;s=pn_reader_prepare(&a->reader,a->has_restore?PN_READ_JUMP:PN_READ_FIRST,a->restored.source_offset,&receipt);
        if(s==PN_OK)a->unshown_layout=true;
    }
    return s;
}
pn_status_t pn_reader_app_verify_unshown(pn_reader_app_t *app){if(!app || !app->impl)return PN_INVALID;app_t *a=app->impl;return unshown(a)?verify_sources(a):PN_BUSY;}
bool pn_reader_app_unshown_paint_pending(const pn_reader_app_t *app){
    const app_t *a=app?app->impl:NULL;return a && unshown(a) && a->unshown_layout && a->reader.page.valid && !a->first_paint.ready && !a->first_paint.stopped;
}
pn_status_t pn_reader_app_paint_unshown(pn_reader_app_t *app,size_t budget,size_t reserve){
    if(!app || !app->impl || !budget)return PN_INVALID;
    if(!pn_reader_app_unshown_paint_pending(app))return PN_EMPTY;
    app_t *a=app->impl;if(a->pool->speculative)return PN_BUSY;
    pn_reader_receipt_t receipt;pn_status_t s=pn_reader_prepared(&a->reader,&receipt);if(s!=PN_OK)return s;
    pn_profile_span_t span;pn_profile_begin(&span,a->pool,"txt.first.body");
    if(a->reader.decoder.source.validate)s=a->reader.decoder.source.validate(a->reader.decoder.source.ctx);
    pn_draw_lease_t lease={0};pn_frame_t *frame=NULL;if(s==PN_OK)s=pn_display_begin_draw(&a->display,a->reader.token,&lease,&frame);
    pn_first_scope_t scope=pn_first_scope_enter(a->pool,reserve);
    if(!scope.held.pool && s==PN_OK)s=PN_LIMIT;
    if(s==PN_OK && !pn_first_paint_matches(&a->first_paint,receipt.token,receipt.ticket)){
        a->first_paint=(pn_first_paint_t){.token=receipt.token,.ticket=receipt.ticket,.guide=INT_MIN};s=pn_paper_draw_style(&a->paper,&a->style,frame);
    }
    size_t count=s==PN_OK?a->reader.page.count-a->first_paint.cursor:0;if(count>budget)count=budget;if(count>8)count=8;
    if(s==PN_OK)s=paint_text(a,frame,a->reader.page.glyphs,a->first_paint.cursor,count,a->reader.page.count,&a->first_paint.guide,&a->first_paint.missing,true);
    if(s==PN_OK)s=pn_cancel_checkpoint();
    if(lease.ticket){pn_status_t discarded=pn_display_discard(&a->display,&lease);if(s==PN_OK)s=discarded;}
    if(s==PN_OK){a->first_paint.cursor+=count;a->first_paint.ready=a->first_paint.cursor==a->reader.page.count;}
    else{a->first_paint.ready=false;a->first_paint.stopped=true;}
    pn_first_scope_leave(a->pool,scope);pn_profile_end(&span,s);return s;
}
pn_status_t pn_reader_app_discard_unshown(pn_reader_app_t *app){
    if(!app)return PN_INVALID;
    if(!app->impl)return PN_OK;
    app_t *a=app->impl;if(!unshown(a))return PN_BUSY;
    pn_status_t s=release_app(a);app->impl=NULL;return s;
}
pn_status_t pn_reader_app_retained_ready(pn_reader_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->suspended || a->force_full || a->style_preview || a->font_preview || a->font_pending || a->global_pending || a->style_pending || a->body_layer.paint)return PN_BUSY;
    return verify_sources(a);
}
pn_status_t pn_reader_app_release_retained(pn_reader_app_t *app){
    if(!app)return PN_INVALID;
    if(!app->impl)return PN_OK;
    app_t *a=app->impl;if(!a->suspended || a->style_pending || a->font_pending || a->global_pending)return PN_BUSY;
    // 延后的进度在释放前必须落盘；失败保留会话，不丢阅读位置。/ Deferred progress must be durable before release; failures keep the session so no position is lost.
    if(a->persistent && a->save.dirty){pn_status_t saved=pn_save_policy_flush(&a->save,a->last_now);if(saved!=PN_OK)return saved;}
    if(a->persistent && a->recent_pending){pn_status_t saved=record_recent(a);if(saved!=PN_OK)return saved;}
    pn_status_t s=release_app(a);app->impl=NULL;return s;
}
pn_status_t pn_reader_app_close(pn_reader_app_t *app,uint64_t now){
    if(!app)return PN_INVALID;
    if(!app->impl)return PN_OK;
    app_t *a=app->impl;
    if(now<a->last_now)return PN_INVALID;
    a->last_now=now;
    if(a->persistent){pn_status_t s=pn_save_policy_flush(&a->save,now);if(s!=PN_OK)return s;}
    if(a->global_pending){pn_status_t saved=global_write(a,&a->global_fonts);if(saved!=PN_OK)return saved;a->global_pending=false;}
    if(a->font_pending){pn_status_t saved=font_write(a,&a->pending_record);if(saved!=PN_OK)return saved;a->font_pending=false;}
    if(a->persistent && a->style_pending){pn_status_t s=pn_style_save(&a->style_io,&a->book,&a->style);if(s!=PN_OK)return s;a->saved_style=a->style;a->style_pending=false;}
    if(a->persistent && a->reader.has_visible && (!a->highlight_preview || a->recent_basis!=PN_RECENT_UNKNOWN_PROGRESS)){pn_status_t history=record_recent(a);if(history!=PN_OK)return history;}
    pn_status_t s=release_app(a);app->impl=NULL;return s;
}

pn_status_t pn_reader_app_open(pn_reader_app_t *a,pn_pool_t *p,const char *b,const char *f,const char *s,int n,uint64_t t){return pn_reader_app_open_on_media(a,p,NULL,b,f,s,n,t);}
pn_status_t pn_reader_app_media_lost(pn_reader_app_t *app){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_OK;a->media_lost=true;resume_abort_retry(a);pn_page_bitmap_enable(&a->bitmap,false);pn_text_file_verify_close(&a->verify);
    pn_status_t status=pn_media_detach(a->book_media);
    suspend_fonts(a);
    pn_font_close(&a->metadata);
    pn_status_t closed=pn_text_file_close(&a->book_file);if(status==PN_OK)status=closed;
    closed=pn_text_file_close(&a->font_file);if(status==PN_OK)status=closed;
    closed=pn_text_file_close(&a->fallback_file);if(status==PN_OK)status=closed;
    if(a->book_lease.ticket)(void)pn_media_release(a->book_media,&a->book_lease);
    if(a->font_lease.ticket)(void)pn_media_release(a->book_media,&a->font_lease);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->book_media,&a->fallback_lease);
    pn_status_t invalidated=pn_reader_reflow(&a->reader,&a->reader.layout);
    if(invalidated==PN_OK)invalidated=pn_display_set_token(&a->display,a->reader.token);
    return status!=PN_OK?status:invalidated;
}

static pn_status_t bookmarks(pn_reader_app_t *app,pn_bookmarks_t *marks){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_txt_progress_t expected={a->book,a->reader.decoder.source.size,0,a->reader.decoder.encoding,1};
    return pn_bookmarks_init(marks,&a->state_media,&a->state_lease,a->state_directory,&expected);
}
pn_status_t pn_reader_app_bookmark_add(pn_reader_app_t *app,const char *label,uint64_t *id){
    pn_txt_progress_t position;pn_status_t status=pn_reader_app_progress(app,&position);if(status!=PN_OK)return status;
    pn_bookmarks_t marks;status=bookmarks(app,&marks);return status==PN_OK?pn_bookmarks_add(&marks,&position,label,id):status;
}
pn_status_t pn_reader_app_bookmark_list(pn_reader_app_t *app,uint64_t after,pn_txt_bookmark_t *items,size_t capacity,size_t *count,bool *more){
    if(!count || !more)return PN_INVALID;
    *count=0;*more=false;pn_bookmarks_t marks;pn_status_t status=bookmarks(app,&marks);
    return status==PN_OK?pn_bookmarks_list(&marks,after,items,capacity,count,more):status;
}
pn_status_t pn_reader_app_bookmark_rename(pn_reader_app_t *app,uint64_t id,const char *label){
    pn_bookmarks_t marks;pn_status_t status=bookmarks(app,&marks);return status==PN_OK?pn_bookmarks_rename(&marks,id,label):status;
}
pn_status_t pn_reader_app_bookmark_delete(pn_reader_app_t *app,uint64_t id){
    pn_bookmarks_t marks;pn_status_t status=bookmarks(app,&marks);return status==PN_OK?pn_bookmarks_delete(&marks,id):status;
}
pn_status_t pn_reader_app_bookmark_jump(pn_reader_app_t *app,uint64_t id,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    pn_bookmarks_t marks;pn_status_t status=bookmarks(app,&marks);if(status!=PN_OK)return status;
    pn_txt_progress_t position,before;status=pn_bookmarks_position(&marks,id,&position);if(status!=PN_OK)return status;
    status=pn_reader_app_progress(app,&before);if(status!=PN_OK)return status;
    app_t *a=app->impl;bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    bool committed=false;status=step_location(app,PN_APP_OPEN,true,position.source_offset,now,present,ctx,&committed,1);
    // 保存可能失败而画面已确认，以本次显示确认决定返回点。/ Saving may fail after confirmation; this presentation confirmation controls the return anchor.
    if(committed){a->bookmark_origin=before;a->has_bookmark_origin=true;}
    else a->highlight_preview=prev_preview;
    return status;
}
pn_status_t pn_reader_app_jump_percent(pn_reader_app_t *app,unsigned basis_points,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || basis_points>10000)return PN_INVALID;
    pn_txt_progress_t before;pn_status_t status=pn_reader_app_progress(app,&before);if(status!=PN_OK)return status;
    uint64_t offset=before.source_size/10000u*basis_points+before.source_size%10000u*basis_points/10000u; // 分步算以免溢出 / Split to avoid overflow
    if(basis_points!=10000){app_t *a=app->impl;uint64_t aligned=0;status=pn_reader_align(&a->reader,offset,&aligned);if(status!=PN_OK)return status;offset=aligned;}
    app_t *a=app->impl;bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    bool committed=false;status=step_location(app,PN_APP_OPEN,true,offset,now,present,ctx,&committed,1);
    if(committed){a->bookmark_origin=before;a->has_bookmark_origin=true;}
    else a->highlight_preview=prev_preview;
    return status;
}
pn_status_t pn_reader_app_bookmark_return(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->has_bookmark_origin)return PN_EMPTY;
    bool prev_preview=a->highlight_preview;a->highlight_preview=false;
    bool committed=false;pn_status_t status=step_location(app,PN_APP_OPEN,true,a->bookmark_origin.source_offset,now,present,ctx,&committed,0);
    if(committed)a->has_bookmark_origin=false;
    else a->highlight_preview=prev_preview;
    return status;
}

pn_status_t pn_reader_app_body_layer(pn_reader_app_t *app,const pn_reader_body_layer_t *layer){
    if(!app || !app->impl || (layer && !layer->paint))return PN_INVALID;
    resume_abort_retry(app->impl);((app_t *)app->impl)->body_layer=layer?*layer:(pn_reader_body_layer_t){0};return PN_OK;
}
static pn_status_t overlay_draw(pn_reader_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx,pn_refresh_t profile,bool patch){
    if(!app || !app->impl || !paint || !present)return PN_INVALID;
    if(profile!=PN_REFRESH_GC16 && profile!=PN_REFRESH_GL16)return PN_UNSUPPORTED;
    app_t *a=app->impl;if(a->reader.preparing)return PN_BUSY;
    if(!patch){resume_abort_retry(a);a->force_full=true;}
    if(!patch && (a->external_font || font_set(a)) && !a->metadata_tried && !a->media_lost){
        a->metadata_tried=true;pn_text_source_t source;if(body_source(a,&source)==PN_OK)(void)pn_font_open(&a->metadata,a->pool,&source,36);
    }
    int previous=a->ui.pixels;pn_status_t status=pn_font_size(&a->ui,36);
    pn_w_font_scope_t scope={0};if(status==PN_OK)status=pn_w_font_scope_begin(&scope,a->pool,a->metadata.impl?&a->metadata:NULL);
    if(status==PN_OK)status=paint(paint_ctx,&a->ui,a->metadata.impl?&a->metadata:NULL,&a->frame);
    pn_w_font_scope_end(&scope);
    pn_status_t restored=pn_font_size(&a->ui,previous);if(status==PN_OK)status=restored;
    return status==PN_OK?present(ctx,&a->frame,profile):status;
}
pn_status_t pn_reader_app_overlay(pn_reader_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx,pn_refresh_t profile){
    return overlay_draw(app,paint,paint_ctx,present,ctx,profile,false);
}
pn_status_t pn_reader_app_overlay_patch(pn_reader_app_t *app,pn_reader_overlay_fn paint,void *paint_ctx,pn_reader_present_fn present,void *ctx){
    return overlay_draw(app,paint,paint_ctx,present,ctx,PN_REFRESH_GL16,true);
}
bool pn_reader_app_last_confirmed(const pn_reader_app_t *app){return app && app->impl && ((app_t *)app->impl)->last_confirmed;}
bool pn_reader_app_bookmark_can_return(const pn_reader_app_t *app){return app && app->impl && ((app_t *)app->impl)->has_bookmark_origin;}
bool pn_reader_app_font_unavailable(const pn_reader_app_t *app){return app && app->impl && ((app_t *)app->impl)->font_unavailable;}
pn_status_t pn_reader_app_identity(const pn_reader_app_t *app,pn_book_id_t *book){if(!app || !app->impl || !book)return PN_INVALID;*book=((app_t *)app->impl)->book;return PN_OK;}
pn_status_t pn_reader_app_recent_status(const pn_reader_app_t *app){return app && app->impl?((app_t *)app->impl)->recent_status:PN_INVALID;}
pn_status_t pn_reader_app_style_get(const pn_reader_app_t *app,pn_style_t *style){if(!app || !app->impl || !style)return PN_INVALID;*style=((app_t *)app->impl)->style;return PN_OK;}
bool pn_reader_app_style_is_inherited(const pn_reader_app_t *app){return !app || !app->impl || ((const app_t *)app->impl)->style_inherited;}
pn_status_t pn_reader_app_style_global_get(const pn_reader_app_t *app,pn_style_t *style){
    if(!app || !app->impl || !style)return PN_INVALID;
    const app_t *a=app->impl;
    pn_style_t global=pn_style_default(PN_STYLE_DEFAULT_PIXELS);
    if(a->persistent && *a->state_directory){
        pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
        if(pn_style_global_files(&gf,(pn_media_t *)&a->state_media,&a->state_lease,a->state_directory,&gio)==PN_OK){
            pn_style_t loaded;if(pn_style_load(&gio,&gid,&loaded)==PN_OK)global=loaded;
        }
    }
    *style=global;return PN_OK;
}
bool pn_reader_app_bars_hidden(const pn_reader_app_t *app){return app && app->impl && ((const app_t *)app->impl)->style.hide_bars!=0;}
static pn_status_t change_layout(app_t *a,const pn_style_t *style){
    // 先换入新样式再同步正文字体：字重/清晰度取自a->style，顺序颠倒会让字形沿用上一次的设置。
    // Swap in the new style before syncing the body font: weight/sharpness come from a->style, and the reverse order leaves glyphs on the previous settings.
    pn_style_t previous=a->style;a->style=*style;pn_status_t status=ensure_body(a,style->pixels);if(status!=PN_OK){a->style=previous;(void)ensure_body(a,previous.pixels);return status;}
    bool same_viewport=(a->reader.layout.width==pn_flow_inline(style) && a->reader.layout.height==pn_flow_block(style) && a->chrome_top==pn_style_body_top(style));
    if(same_viewport && pn_style_same_typesetting(&previous,style)){pn_page_bitmap_invalidate(&a->bitmap);a->first_paint.ready=false;a->force_full=true;return PN_OK;}
    pn_layout_t next;pn_font_metrics_t metrics={0};status=layout(a,&next);if(status==PN_OK)status=build_metrics(a,&metrics);if(status==PN_OK){a->reader.metrics=metrics;status=pn_reader_reflow(&a->reader,&next);}
    if(status==PN_OK){pn_page_bitmap_invalidate(&a->bitmap);a->first_paint.ready=false;a->pane2.valid=false;a->spread_prev_count=0;status=pn_display_set_token(&a->display,a->reader.token);}
    if(status!=PN_OK){a->style=previous;(void)ensure_body(a,previous.pixels);(void)build_metrics(a,&a->reader.metrics);}else a->force_full=true;
    return status;
}
/// 在新字号的章分页中找到包含原首字的页，保留原始锚点供取消预览。
/// Locate the new page containing the old first character, keeping the original anchor for cancellation.
/* 独立解析重排后的页首字节偏移并弹栈，避免与 step_location()/paint_font_view() 叠栈。
 * Resolve the repaginated TXT page offset in its own noinline frame so locals pop before step_location()/paint_font_view(). */
static PN_NOINLINE pn_status_t resolve_reflow_offset(app_t *a,uint64_t *target_io){
    uint64_t target=*target_io;
    if(!a->style.hide_bars && chapter_slot(pn_status_bar_active(),PN_SBAR_SLOT_CHAPTER_PAGES)){
        pn_status_t s=txt_section_range(a,target);
        if(s!=PN_OK)return s;
        pn_text_reader_t probe=a->reader.decoder;
        probe.cursor=a->section_begin;
        pn_text_page_t page={.capacity=a->reader.page.capacity};
        bool paragraph=true;
        s=index_layout(a);
        while(s==PN_OK && probe.cursor<target){
            uint64_t start=probe.cursor;
            s=pn_cancel_checkpoint();
            if(s!=PN_OK)break;
            pn_page_index_entry_t entry;
            if(pn_page_index_near(a->reader.index,0,start,false,&entry) && entry.begin==start &&
               entry.end<=probe.source.size && (bool)(entry.flags&1)==paragraph){
                probe.cursor=entry.end;
                paragraph=(entry.flags&2)!=0;
            }else{
                if(!page.glyphs)page.glyphs=pn_alloc_tagged(a->pool,PN_MEM_LAYOUT,page.capacity*sizeof *page.glyphs);
                if(!page.glyphs){s=PN_NO_MEMORY;break;}
                s=pn_text_paginate(&probe,&a->reader.layout,&a->reader.metrics,paragraph,&page);
                if(s!=PN_OK)break;
                entry=(pn_page_index_entry_t){.begin=start,.end=page.end,.flags=(paragraph?1u:0u)|(page.next_paragraph_start?2u:0u)};
                pn_page_index_add(a->reader.index,&entry);
                paragraph=page.next_paragraph_start;
            }
            if(probe.cursor<=start){s=PN_CORRUPT;break;}
            if(probe.cursor>target){target=start;break;}
        }
        pn_free(page.glyphs);
        if(s!=PN_OK)return s;
    }
    *target_io=target;return PN_OK;
}
static pn_status_t jump_reflowed(pn_reader_app_t *app,uint64_t target,uint64_t now,pn_reader_present_fn present,void *ctx){
    app_t *a=app->impl;
    pn_status_t s=resolve_reflow_offset(a,&target);
    return s==PN_OK?step_location(app,PN_APP_OPEN,true,target,now,present,ctx,NULL,-1):s;
}
static pn_status_t preview_style(pn_reader_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx,bool hint,bool restore_origin){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present || pn_style_validate(style)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;a->last_confirmed=false;if(a->font_preview || a->font_pending)return PN_BUSY;if(!a->reader.has_visible)return PN_EMPTY;if(a->media_lost)return PN_STALE_MEDIA;if(now<a->last_now)return PN_INVALID;
    uint32_t generation=a->reader.token.generation;
    if(memcmp(&style->chapter_font,&a->style.chapter_font,sizeof style->chapter_font) ||
       memcmp(&style->quote_font,&a->style.quote_font,sizeof style->quote_font)){
        pn_status_t room=pn_reader_app_font_room(app,false);if(room!=PN_OK)return room;
    }
    pn_style_t previous=a->style;uint64_t origin=a->style_preview?a->style_origin:a->reader.visible.begin;
    pn_paper_t candidate={0},previous_paper=a->paper;bool changed=!pn_paper_matches(&a->paper,style);
    pn_status_t status=changed?pn_paper_open(&candidate,a->pool,a->book_media,&a->book_lease,style):PN_OK;if(status!=PN_OK)return status;
    status=change_layout(a,style);if(status!=PN_OK){pn_paper_close(&candidate);return status;}if(changed)a->paper=candidate;
    a->draft_render=hint;
    if(restore_origin)status=step_location(app,PN_APP_OPEN,true,origin,now,present,ctx,NULL,-1);
    else if(generation!=a->reader.token.generation)status=jump_reflowed(app,origin,now,present,ctx);
    else status=step_location(app,PN_APP_OPEN,false,0,now,present,ctx,NULL,-1);
    a->draft_render=false;
    if(a->last_confirmed){a->style_origin=origin;a->style_preview=true;a->applied_status_bar=pn_status_bar_active();}
    else{pn_status_t rollback=change_layout(a,&previous);if(changed){pn_paper_close(&a->paper);a->paper=previous_paper;}if(rollback!=PN_OK)return rollback;}
    if(changed && a->last_confirmed)pn_paper_close(&previous_paper);
    return status;
}
pn_status_t pn_reader_app_style_preview(pn_reader_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx){
    return preview_style(app,style,now,present,ctx,true,false);
}
pn_status_t pn_reader_app_style_preview_sheet(pn_reader_app_t *app,const pn_style_t *style,pn_reader_overlay_fn sheet,void *sheet_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !sheet)return PN_INVALID;
    app_t *a=app->impl;if(a->sheet_paint)return PN_BUSY;
    a->sheet_paint=sheet;a->sheet_ctx=sheet_ctx;
    pn_status_t s=preview_style(app,style,now,present,ctx,false,false);
    a->sheet_paint=NULL;a->sheet_ctx=NULL;return s;
}
pn_status_t pn_reader_app_relayout_chrome(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(!a->reader.has_visible)return PN_EMPTY;if(a->media_lost)return PN_STALE_MEDIA;
    sync_book_status_bar(a);
    pn_status_t s=ensure_body(a,a->style.pixels);
    pn_layout_t next;pn_font_metrics_t metrics={0};
    if(s==PN_OK)s=layout(a,&next);
    if(s==PN_OK)s=build_metrics(a,&metrics);
    if(s==PN_OK){a->reader.metrics=metrics;s=pn_reader_reflow(&a->reader,&next);}
    if(s==PN_OK){pn_page_bitmap_invalidate(&a->bitmap);a->first_paint.ready=false;s=pn_display_set_token(&a->display,a->reader.token);}
    if(s!=PN_OK)return s;
    a->force_full=true;
    s=jump_reflowed(app,a->reader.visible.begin,now,present,ctx);
    if(s==PN_OK)a->applied_status_bar=pn_status_bar_active();
    return s;
}
bool pn_reader_app_status_bar_is_inherited(const pn_reader_app_t *app){return !app || !app->impl || ((const app_t *)app->impl)->status_bar_inherited;}
pn_status_t pn_reader_app_status_bar_save(pn_reader_app_t *app,const pn_status_bar_prefs_t *prefs){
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
pn_status_t pn_reader_app_status_bar_use_global(pn_reader_app_t *app){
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
pn_status_t pn_reader_app_style_apply(pn_reader_app_t *app,const pn_style_t *style,uint64_t now,pn_reader_present_fn present,void *ctx){
    pn_status_t status=preview_style(app,style,now,present,ctx,false,false);if(!pn_reader_app_last_confirmed(app))return status;
    app_t *a=app->impl;a->style_pending=a->persistent;
    if(a->persistent){status=pn_style_save(&a->style_io,&a->book,style);
        if(status!=PN_OK){pn_style_t loaded;if(pn_style_load(&a->style_io,&a->book,&loaded)==PN_OK && !memcmp(&loaded,style,sizeof loaded))status=PN_OK;}
        if(status!=PN_OK)return status;
    }
    a->saved_style=*style;a->style_inherited=false;a->style_preview=false;a->style_pending=false;return PN_OK;
}
pn_status_t pn_reader_app_style_save_global(pn_reader_app_t *app,const pn_style_t *style){
    if(!app || !app->impl || !style)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent || !*a->state_directory)return PN_UNSUPPORTED;
    pn_status_t valid=pn_style_validate(style);if(valid!=PN_OK)return valid;
    pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
    pn_status_t status=pn_style_global_files(&gf,&a->state_media,&a->state_lease,a->state_directory,&gio);
    return status==PN_OK?pn_style_save(&gio,&gid,style):status;
}
pn_status_t pn_reader_app_style_use_global(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;
    pn_style_t global=pn_style_default(PN_STYLE_DEFAULT_PIXELS);
    if(a->persistent && *a->state_directory){
        pn_journal_files_t gf;pn_journal_io_t gio;pn_book_id_t gid=pn_style_global_id();
        if(pn_style_global_files(&gf,&a->state_media,&a->state_lease,a->state_directory,&gio)==PN_OK){
            pn_style_t loaded;if(pn_style_load(&gio,&gid,&loaded)==PN_OK)global=loaded;
        }
    }
    pn_status_t status=preview_style(app,&global,now,present,ctx,false,false);
    if(!pn_reader_app_last_confirmed(app))return status;
    if(a->persistent){
        pn_status_t cleared=pn_style_clear_files(&a->style_files);
        if(cleared!=PN_OK)return cleared;
    }
    a->saved_style=global;a->style_inherited=true;a->style_preview=false;a->style_pending=false;return PN_OK;
}
pn_status_t pn_reader_app_style_cancel(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->style_preview)return pn_reader_app_step(app,PN_APP_OPEN,now,present,ctx);
    if(a->style_pending && a->persistent){pn_style_t loaded;pn_status_t status=pn_style_load(&a->style_io,&a->book,&loaded);
        if(status!=PN_OK && status!=PN_EMPTY)return status;
        if(status==PN_OK && memcmp(&loaded,&a->saved_style,sizeof loaded)){status=pn_style_save(&a->style_io,&a->book,&a->saved_style);if(status!=PN_OK)return status;}
    }
    pn_style_t saved=a->saved_style;pn_status_t status=preview_style(app,&saved,now,present,ctx,false,true);
    if(a->last_confirmed){a->style_preview=false;a->style_pending=false;}return status;
}

static pn_status_t configure_fallback(app_t *a,const char *path,const pn_text_source_t *prepared){
    pn_status_t status=PN_OK;pn_text_source_t source={0};
    if(prepared)source=*prepared;
    else{status=pn_media_acquire(a->book_media,PN_MEDIA_READ,&a->fallback_lease);
        if(status==PN_OK)status=pn_text_file_open(&a->fallback_file,a->book_media,&a->fallback_lease,path,&source);}
    pn_font_t probe={0};if(status==PN_OK)status=pn_font_open(&probe,a->pool,&source,a->style.pixels);pn_font_close(&probe);
    if(status==PN_OK){pn_font_chain_clear(&a->chain);status=pn_font_chain_init(&a->chain,a->pool,&a->body,&source);pn_layout_t next;if(status==PN_OK)status=layout(a,&next);if(status==PN_OK)status=build_metrics(a,&a->reader.metrics);if(status==PN_OK)status=pn_reader_reflow(&a->reader,&next);if(status==PN_OK)status=pn_display_set_token(&a->display,a->reader.token);}
    if(status!=PN_OK){pn_font_chain_clear(&a->chain);(void)pn_font_chain_init(&a->chain,a->pool,&a->body,NULL);(void)pn_text_file_close(&a->fallback_file);if(a->fallback_lease.ticket)(void)pn_media_release(a->book_media,&a->fallback_lease);}
    if(status==PN_OK && strlen(path)<sizeof a->boot_fallback)strcpy(a->boot_fallback,path);
    return status;
}
pn_status_t pn_reader_app_fallback_font(pn_reader_app_t *app,const char *path){
    if(!app || !app->impl || !path || !*path)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;
    if(a->reader.has_visible || a->fallback_lease.ticket || a->fallback_file.handle)return PN_BUSY;
    pn_status_t status=configure_fallback(a,path,NULL);if(status==PN_OK)a->fonts_known=false;return status;
}

/* ---- 字体预览事务 / Font preview transactions ---- */
static bool font_equal(const pn_font_preferences_t *a,const pn_font_preferences_t *b){
    if(a->inherit!=b->inherit)return false;
    const pn_font_reference_t *x[]={&a->primary,&a->fallback},*y[]={&b->primary,&b->fallback};
    for(unsigned i=0;i<2;i++)if(x[i]->kind!=y[i]->kind || x[i]->size!=y[i]->size || strcmp(x[i]->path,y[i]->path) || memcmp(x[i]->identity.sha256,y[i]->identity.sha256,32))return false;
    return true;
}
static pn_status_t font_io(app_t *a,pn_journal_files_t *files,pn_journal_io_t *io){if(!a->persistent)return PN_UNSUPPORTED;return pn_font_preferences_files(files,&a->state_media,&a->state_lease,a->state_directory,&a->book,io);}
static PN_NOINLINE pn_status_t scoped_font_write(app_t *a,const pn_font_preferences_t *prefs,const pn_book_id_t *book){
    if(!a->persistent)return PN_UNSUPPORTED;
    pn_journal_io_t io;pn_status_t status=pn_font_preferences_files(&a->font_io_scratch.files,&a->state_media,&a->state_lease,a->state_directory,book,&io);if(status!=PN_OK)return status;
    status=pn_font_preferences_load(&io,a->pool,book,&a->font_scratch);if(status==PN_OK && font_equal(&a->font_scratch,prefs))return PN_OK;if(status==PN_EMPTY && book && prefs->inherit)return PN_OK;if(status!=PN_OK && status!=PN_EMPTY)return status;
    status=pn_font_preferences_save(&io,a->pool,book,prefs);
    if(status!=PN_OK && pn_font_preferences_load(&io,a->pool,book,&a->font_scratch)==PN_OK && font_equal(&a->font_scratch,prefs))status=PN_OK;
    return status;
}
static pn_status_t font_write(app_t *a,const pn_font_preferences_t *prefs){return a->persistent?scoped_font_write(a,prefs,&a->book):PN_OK;}
static pn_status_t global_write(app_t *a,const pn_font_preferences_t *prefs){return scoped_font_write(a,prefs,NULL);}
static pn_status_t font_relayout(app_t *a){
    /* 换字体后统一清零双栏后栏、回翻历史栈、首屏预绘与邻页位图缓存，避免右栏残影或旧字形复用。
     * Clear dual-column second pane, spread back-turn stack, first-paint state, and neighbor bitmap cache on font change. */
    a->pane2.valid=false;a->pane2.count=0;a->spread_prev_count=0;a->spread_full_opener=false;
    a->first_paint.ready=false;pn_page_bitmap_invalidate(&a->bitmap);
    pn_status_t status=ensure_body(a,a->style.pixels);pn_layout_t next;
    if(status==PN_OK)status=layout(a,&next);
    if(status==PN_OK)status=build_metrics(a,&a->reader.metrics);
    if(status==PN_OK)status=pn_reader_reflow(&a->reader,&next);
    if(status==PN_OK)status=pn_display_set_token(&a->display,a->reader.token);
    if(status==PN_OK)a->force_full=true;
    return status;
}
static void font_metadata_reset(app_t *a){pn_font_close(&a->metadata);a->metadata_tried=false;}
/* 字体切换阶段1：校验候选字体、重排并解析新页偏移，结束后弹栈再进入绘制，切断深层同步叠栈。
 * Font switch phase 1: verify candidate, relayout, and resolve reflow offset, popping this frame before rendering. */
/// 大文件先检查可用量和连续块；最终以 FT 实际分配为准。/ Gate large sources on both budgets, with actual FT allocation authoritative.
static bool font_admit(app_t *a,uint64_t size){
    return size<8u*1024*1024 || (pn_pool_available(a->pool)>=128u*1024 && pn_pool_largest(a->pool)>=32u*1024);
}
static pn_status_t open_candidate(app_t *a,pn_font_set_t *candidate,const pn_font_preferences_t *prefs){
    pn_reader_app_t handle={a};
    pn_status_t s=pn_reader_app_font_room(&handle,false);
    uint64_t largest=prefs->primary.size>prefs->fallback.size?prefs->primary.size:prefs->fallback.size;
    if(s==PN_OK && !font_admit(a,largest))s=PN_NO_MEMORY;
    if(s==PN_OK)s=pn_font_set_open_verified(candidate,a->pool,a->book_media,&a->book_lease,prefs,a->style.pixels,a->probed_valid && a->probed_ticket==a->book_lease.ticket?&a->probed:NULL);
    if(s==PN_NO_MEMORY && pn_reader_app_font_room(&handle,true)==PN_OK && font_admit(a,largest))s=pn_font_set_open_verified(candidate,a->pool,a->book_media,&a->book_lease,prefs,a->style.pixels,a->probed_valid && a->probed_ticket==a->book_lease.ticket?&a->probed:NULL);
    return s;
}
static PN_NOINLINE pn_status_t font_stage_prepare(app_t *a,const pn_font_preferences_t *prefs,bool *swapped){
    *swapped=false;
    a->font_tx_origin=a->font_preview?a->font_origin:a->reader.visible.begin;
    a->font_tx_old_use=a->font_use_draft;
    a->font_tx_prev=(pn_font_set_t){0};
    pn_font_set_t candidate={0};
    pn_status_t status=open_candidate(a,&candidate,prefs);
    if(status!=PN_OK)return status;
    (void)pn_font_set_move(&a->font_tx_prev,&a->font_draft);
    (void)pn_font_set_move(&a->font_draft,&candidate);
    *swapped=true;
    a->font_use_draft=true;font_metadata_reset(a);
    status=font_relayout(a);
    a->font_tx_target=a->font_tx_origin;
    if(status==PN_OK)status=resolve_reflow_offset(a,&a->font_tx_target);
    return status;
}
/* 字体切换失败回滚：先将 managed_body / managed_chain 重新绑定回保留的旧字体集，再释放失败候选，消除 UAF。
 * Font switch rollback: rebind managed_body / managed_chain to the retained old font set before closing the failed draft to prevent UAF. */
static PN_NOINLINE pn_status_t font_stage_rollback(app_t *a,pn_status_t status){
    pn_font_set_t failed={0};
    (void)pn_font_set_move(&failed,&a->font_draft);
    (void)pn_font_set_move(&a->font_draft,&a->font_tx_prev);
    a->font_use_draft=a->font_tx_old_use;
    a->managed_body=NULL;a->managed_chain=NULL;
    font_metadata_reset(a);
    (void)ensure_size(a,a->style.pixels);
    pn_font_set_close(&failed);
    pn_status_t restored=font_relayout(a);
    return restored!=PN_OK?restored:status;
}
static pn_status_t font_stage(pn_reader_app_t *app,const pn_font_preferences_t *prefs,uint64_t now,pn_reader_present_fn present,void *ctx,bool hint){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present || pn_font_preferences_validate(prefs,true)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;if(!a->reader.has_visible)return PN_EMPTY;if(now<a->last_now)return PN_INVALID;if(a->style_preview || a->style_pending)return PN_BUSY;
    bool swapped=false;
    pn_status_t status=font_stage_prepare(a,prefs,&swapped);
    if(!swapped)return status;
    a->font_render=hint;a->draft_render=hint;a->font_tx_prefs=prefs;
    if(status==PN_OK)status=step_location(app,PN_APP_OPEN,true,a->font_tx_target,now,present,ctx,NULL,-1);
    a->font_tx_prefs=NULL;a->draft_render=false;a->font_render=false;
    if(a->last_confirmed){pn_font_set_close(&a->font_tx_prev);a->font_origin=a->font_tx_origin;a->font_preview=true;a->draft_fonts=*prefs;return status;}
    return font_stage_rollback(a,status);
}
static void font_accept(app_t *a){
    font_metadata_reset(a);pn_font_set_close(&a->font_live);(void)pn_font_set_move(&a->font_live,&a->font_draft);a->font_use_draft=false;a->font_preview=false;a->font_pending=false;a->live_fonts=a->pending_fonts;a->fonts_known=true;a->font_inherited=a->pending_record.inherit;
    pn_font_chain_clear(&a->chain);pn_font_close(&a->body);(void)pn_text_file_close(&a->font_file);(void)pn_text_file_close(&a->fallback_file);
    if(a->font_lease.ticket)(void)pn_media_release(a->book_media,&a->font_lease);
    if(a->fallback_lease.ticket)(void)pn_media_release(a->book_media,&a->fallback_lease);
    a->external_font=false;
}
pn_status_t pn_reader_app_font_preview(pn_reader_app_t *app,const pn_font_preferences_t *prefs,uint64_t now,pn_reader_present_fn present,void *ctx){return font_stage(app,prefs,now,present,ctx,true);}
static PN_NOINLINE pn_status_t font_load_before(app_t *a){
    if(a->font_pending)return PN_OK;
    a->before_fonts=(pn_font_preferences_t){.inherit=true};
    if(a->persistent){pn_journal_io_t io;pn_status_t status=font_io(a,&a->font_io_scratch.files,&io);if(status==PN_OK)status=pn_font_preferences_load(&io,a->pool,&a->book,&a->before_fonts);if(status!=PN_OK && status!=PN_EMPTY)return status;}
    return PN_OK;
}
static pn_status_t font_apply_record(pn_reader_app_t *app,const pn_font_preferences_t *prefs,const pn_font_preferences_t *record,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || pn_font_preferences_validate(prefs,true)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->global_pending || (a->font_pending && (!font_equal(prefs,&a->pending_fonts) || !font_equal(record,&a->pending_record))))return PN_BUSY;
    pn_status_t status=font_load_before(a);if(status!=PN_OK)return status;
    a->font_tx_inherit=record->inherit?2:1;
    status=font_stage(app,prefs,now,present,ctx,false);
    a->font_tx_inherit=0;
    if(!a->last_confirmed)return status;
    a->pending_fonts=*prefs;a->pending_record=*record;a->font_pending=a->persistent;pn_status_t saved=font_write(a,record);if(saved!=PN_OK)return saved;font_accept(a);return status;
}
pn_status_t pn_reader_app_font_apply(pn_reader_app_t *app,const pn_font_preferences_t *prefs,uint64_t now,pn_reader_present_fn present,void *ctx){return font_apply_record(app,prefs,prefs,now,present,ctx);}
/* 目标页回调仅在同步事务中有效，返回时无论成功失败都解除借用。/ The destination callback lives only during the synchronous transaction and is cleared on every return. */
pn_status_t pn_reader_app_font_apply_view(pn_reader_app_t *app,const pn_font_preferences_t *prefs,pn_reader_overlay_fn paint,void *view_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !paint)return PN_INVALID;
    app_t *a=app->impl;if(a->font_view)return PN_BUSY;a->font_view=paint;a->font_view_ctx=view_ctx;
    pn_status_t status=pn_reader_app_font_apply(app,prefs,now,present,ctx);a->font_view=NULL;a->font_view_ctx=NULL;return status;
}
pn_status_t pn_reader_app_font_cancel_view(pn_reader_app_t *app,pn_reader_overlay_fn paint,void *view_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !paint)return PN_INVALID;
    app_t *a=app->impl;if(a->font_view)return PN_BUSY;a->font_view=paint;a->font_view_ctx=view_ctx;
    pn_status_t status=pn_reader_app_font_cancel(app,now,present,ctx);a->font_view=NULL;a->font_view_ctx=NULL;return status;
}
static PN_NOINLINE pn_status_t font_inherit_load(app_t *a){
    memset(&a->font_scratch,0,sizeof a->font_scratch);
    if(a->font_pending){if(!a->pending_record.inherit)return PN_BUSY;a->font_scratch=a->pending_fonts;return PN_OK;}
    pn_journal_io_t io;pn_status_t status=pn_font_preferences_files(&a->font_io_scratch.files,&a->state_media,&a->state_lease,a->state_directory,NULL,&io);
    if(status==PN_OK)status=pn_font_preferences_load(&io,a->pool,NULL,&a->font_scratch);
    return status==PN_EMPTY?PN_OK:status;
}
pn_status_t pn_reader_app_font_inherit(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;if(!a->persistent)return PN_UNSUPPORTED;if(a->global_pending)return PN_BUSY;
    pn_status_t status=font_inherit_load(a);if(status!=PN_OK)return status;
    return font_apply_record(app,&a->font_scratch,&FONT_INHERIT_RECORD,now,present,ctx);
}
/// 继承事务只呈现目标页，失败不提交覆盖记录。/ Inheritance presents only the destination and preserves records on failure.
pn_status_t pn_reader_app_font_inherit_view(pn_reader_app_t *app,pn_reader_overlay_fn paint,void *view_ctx,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !paint)return PN_INVALID;
    app_t *a=app->impl;if(a->font_view)return PN_BUSY;a->font_view=paint;a->font_view_ctx=view_ctx;
    pn_status_t status=pn_reader_app_font_inherit(app,now,present,ctx);a->font_view=NULL;a->font_view_ctx=NULL;return status;
}
bool pn_reader_app_font_is_inherited(const pn_reader_app_t *app){if(!app || !app->impl)return false;const app_t *a=app->impl;return a->font_tx_inherit?a->font_tx_inherit==2:a->font_inherited;}
pn_status_t pn_reader_app_font_default(pn_reader_app_t *app,const pn_font_preferences_t *prefs){
    if(!app || !app->impl || pn_font_preferences_validate(prefs,true)!=PN_OK)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;if(!a->persistent)return PN_UNSUPPORTED;if(a->font_pending || a->style_pending)return PN_BUSY;
    if(a->global_pending){if(!font_equal(prefs,&a->global_fonts))return PN_BUSY;pn_status_t status=global_write(a,&a->global_fonts);if(status==PN_OK)a->global_pending=false;return status;}
    pn_journal_io_t io;pn_status_t status=pn_font_preferences_files(&a->font_io_scratch.files,&a->state_media,&a->state_lease,a->state_directory,NULL,&io);if(status==PN_OK)status=pn_font_preferences_load(&io,a->pool,NULL,&a->font_scratch);if(status!=PN_OK && status!=PN_EMPTY)return status;
    pn_font_set_t candidate={0};status=open_candidate(a,&candidate,prefs);if(status!=PN_OK)return status;pn_font_set_close(&candidate);
    a->global_fonts=*prefs;a->global_pending=true;status=global_write(a,prefs);if(status==PN_OK)a->global_pending=false;return status;
}
pn_status_t pn_reader_app_font_cancel(pn_reader_app_t *app,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;if(now<a->last_now)return PN_INVALID;
    if(!a->font_preview)return pn_reader_app_step(app,PN_APP_OPEN,now,present,ctx);
    if(a->font_pending){pn_status_t status=font_write(a,&a->before_fonts);if(status!=PN_OK)return status;}
    uint64_t origin=a->font_origin;bool previous=a->font_use_draft;a->font_use_draft=false;font_metadata_reset(a);pn_status_t status=font_relayout(a);if(status==PN_OK)status=step_location(app,PN_APP_OPEN,true,origin,now,present,ctx,NULL,-1);
    if(a->last_confirmed){pn_font_set_close(&a->font_draft);a->font_preview=false;a->font_pending=false;return status;}
    a->font_use_draft=previous;font_metadata_reset(a);pn_status_t restored=font_relayout(a);return restored!=PN_OK?restored:status;
}

static pn_status_t sample_read(void *ctx,uint64_t at,uint8_t *out,size_t cap,size_t *n){const char *s=ctx;size_t length=strlen(s);if(at>length)return PN_INVALID;size_t count=length-(size_t)at;if(count>cap)count=cap;memcpy(out,s+at,count);*n=count;return PN_OK;}
pn_status_t pn_reader_app_fonts_get(pn_reader_app_t *app,pn_font_preferences_t *out,char *directory,size_t capacity){
    if(!app || !app->impl || !out || !directory || !capacity)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;
    if(!a->font_tx_prefs && !a->fonts_known){memset(&a->font_scratch,0,sizeof a->font_scratch);pn_status_t status=PN_OK;if(*a->boot_primary)status=pn_font_reference_capture(a->pool,a->book_media,&a->book_lease,a->boot_primary,&a->font_scratch.primary);if(status==PN_OK && *a->boot_fallback)status=pn_font_reference_capture(a->pool,a->book_media,&a->book_lease,a->boot_fallback,&a->font_scratch.fallback);if(status!=PN_OK)return status;a->live_fonts=a->font_scratch;a->fonts_known=true;}
    const pn_font_preferences_t *p=a->font_tx_prefs?a->font_tx_prefs:(a->font_use_draft?&a->draft_fonts:&a->live_fonts);const char *path=p->primary.kind==PN_FONT_FILE?p->primary.path:p->fallback.kind==PN_FONT_FILE?p->fallback.path:NULL;
    if(path){strcpy(a->font_io_scratch.folder,path);char *slash=strrchr(a->font_io_scratch.folder,'/');if(!slash)return PN_INVALID;if(slash==a->font_io_scratch.folder)slash[1]=0;else *slash=0;}else{
#ifdef ESP_PLATFORM
        strcpy(a->font_io_scratch.folder,PN_SD_MOUNT "/" PN_SD_FONTS);
#else
        if(!getcwd(a->font_io_scratch.folder,sizeof a->font_io_scratch.folder))return PN_IO;
        size_t n=strlen(a->font_io_scratch.folder);if(n+11>=sizeof a->font_io_scratch.folder)return PN_LIMIT;strcat(a->font_io_scratch.folder,"/sim-fonts");
#endif
    }
    if(strlen(a->font_io_scratch.folder)>=capacity)return PN_LIMIT;
    strcpy(directory,a->font_io_scratch.folder);*out=*p;return PN_OK;
}
pn_status_t pn_reader_app_fonts_page(pn_reader_app_t *app,const char *directory,const char *cursor,bool reverse,pn_catalog_page_t *out){if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;return reverse?pn_catalog_font_page_before(a->book_media,&a->book_lease,directory,cursor,out):pn_catalog_font_page(a->book_media,&a->book_lease,directory,cursor,out);}
pn_status_t pn_reader_app_fonts_probe(pn_reader_app_t *app,const pn_catalog_item_t *item,pn_font_reference_t *ref,pn_font_info_t *info,unsigned *checked,unsigned *missing){
    if(!app || !app->impl || !item || !ref || !info || !checked || !missing || item->format!=PN_FILE_TTF)return PN_INVALID;
    app_t *a=app->impl;if(a->media_lost)return PN_STALE_MEDIA;
    a->probed_valid=false;pn_font_asset_t asset={0};
    pn_status_t status=pn_reader_app_font_room(app,false);
    if(status==PN_OK && !font_admit(a,item->size))status=PN_NO_MEMORY;
    if(status==PN_OK)status=pn_font_asset_open(&asset,a->pool,a->book_media,&a->book_lease,item->path,item->size,a->style.pixels);
    if(status==PN_NO_MEMORY){
        pn_font_asset_close(&asset);
        if(pn_reader_app_font_room(app,true)==PN_OK && font_admit(a,item->size))status=pn_font_asset_open(&asset,a->pool,a->book_media,&a->book_lease,item->path,item->size,a->style.pixels);
    }
    pn_font_info_t metadata;unsigned absent=0;uint32_t points[128];size_t count=0;
    const char *text=pn_font_preview_text();pn_text_source_t source={(void *)text,strlen(text),sample_read,NULL};pn_text_reader_t reader;pn_text_char_t c;pn_status_t decoded=pn_text_open(&reader,&source,PN_TEXT_UTF8);if(decoded==PN_OK)while((decoded=pn_text_next(&reader,&c))==PN_OK){if(c.codepoint==10 || c.codepoint==32)continue;if(count>=128){decoded=PN_LIMIT;break;}points[count++]=c.codepoint;}
    if(status==PN_OK && decoded!=PN_EMPTY)status=decoded;
    if(status==PN_OK)status=pn_font_asset_sample(&asset,points,count,&absent);
    if(status==PN_OK)status=pn_font_asset_details(&asset,&a->font_scratch.primary,&metadata);
    (void)pn_font_asset_close(&asset);
    if(status==PN_OK){*ref=a->font_scratch.primary;*info=metadata;*checked=(unsigned)count;*missing=absent;a->probed=a->font_scratch.primary;a->probed_valid=true;a->probed_ticket=a->book_lease.ticket;}return status;
}
pn_font_t *pn_reader_app_body_font(const pn_reader_app_t *app){return app && app->impl?body((app_t *)app->impl):NULL;}

void pn_reader_app_refresh_period(pn_reader_app_t *app,unsigned pages){if(app && app->impl)((app_t *)app->impl)->refresh.period=pages>=1 && pages<=30?pages:14;}
void pn_reader_app_refresh_reset(pn_reader_app_t *app){if(app && app->impl)((app_t *)app->impl)->refresh.turns=0;}

pn_status_t pn_reader_app_paper_context(pn_reader_app_t *app,pn_pool_t **pool,pn_media_t **media){if(!app || !app->impl || !pool || !media)return PN_INVALID;app_t *a=app->impl;*pool=a->pool;*media=a->book_media;return PN_OK;}

void pn_reader_app_cache_activity(pn_reader_app_t *app,uint64_t now){if(app && app->impl){app_t *a=app->impl;if(now>=a->last_now){resume_abort_retry(a);pn_page_index_abort(&a->page_index);}}}

void pn_reader_app_recent_observer(pn_reader_app_t *app,pn_recent_observer_fn observer,void *ctx){
    if(!app || !app->impl)return;
    app_t *a=app->impl;a->recent_observer=observer;a->recent_observer_ctx=ctx;
}

pn_status_t pn_reader_app_index_step(pn_reader_app_t *app,pn_book_index_state_t *out){
    if(!app || !app->impl || !out)return PN_INVALID;
    if(pn_resume_pending(&((app_t *)app->impl)->resume))return PN_BUSY;
    app_t *a=app->impl;if(a->suspended || a->media_lost || a->style_preview || a->font_preview || a->style_pending || a->font_pending || a->global_pending)return PN_EMPTY;
    if(pn_reader_app_verify_pending(app)){pn_status_t verified=pn_reader_app_verify_step(app);return verified==PN_OK?PN_BUSY:verified;}
    pn_status_t s=index_layout(a);if(s!=PN_OK)return s;if(!pn_page_index_is_tf(&a->page_index) || a->build_failed)return PN_EMPTY;
    pn_book_index_state_t before;s=pn_page_index_build_state(&a->page_index,&before);if(s!=PN_OK)return s;*out=before;
    if(pn_page_index_build_saved(&a->page_index)){a->build_flushed=before.pages;a->build_flushing=false;if(before.complete){a->build_complete=true;return PN_OK;}}
    if(before.complete || before.pages-a->build_flushed>=PN_BOOK_INDEX_BATCH_PAGES)a->build_flushing=true;
    if(a->build_flushing){
        s=pn_page_index_flush(&a->page_index,true);
        if(s==PN_OK){a->build_flushing=false;a->build_flushed=before.pages;a->build_complete=before.complete;return before.complete?PN_OK:PN_BUSY;}
        if(s==PN_BUSY || s==PN_CANCELLED)return s;
        a->build_failed=true;return s==PN_EMPTY?PN_IO:s;
    }
    if(!a->build_metrics){(void)pn_font_index_metrics(body(a));a->build_metrics=true;}
    pn_book_index_state_t next=before;
    s=pn_reader_index_step(&a->reader,&next);
    if(s==PN_OK){s=pn_page_index_build_advance(&a->page_index,&before,&next);if(s==PN_STALE_JOB){a->build_flushed=0;s=PN_BUSY;}else if(s==PN_OK){*out=next;s=PN_BUSY;}}
    if(s!=PN_BUSY && s!=PN_CANCELLED)a->build_failed=true;
    return s;
}

bool pn_reader_app_index_pending(const pn_reader_app_t *app){
    if(!app || !app->impl)return false;
    const app_t *a=app->impl;return a->persistent && pn_page_index_tf_directory() && !a->suspended && !a->style_preview && !a->font_preview && !a->style_pending && !a->font_pending && (a->index_generation!=a->reader.token.generation || (!a->build_complete && !a->build_failed));
}

static const pn_text_page_t *txt_hit_pane(app_t *a,int x,int y,pn_pane_rect_t *pane_out,int *vx_out,int *vy_out){
    pn_viewport_plan_t plan;pn_viewport_plan_build(&a->style,&plan);
    int pi=pn_viewport_hit_pane(&plan,x,y,NULL,NULL);
    if(pi<0)pi=0;
    pn_pane_rect_t r=plan.panes[pi];
    if(plan.dual && a->spread_full_opener){r.y+=a->spread_opener_h;r.h-=a->spread_opener_h;}
    const pn_text_page_t *pg=(pi==1 && plan.dual && a->pane2.valid)?&a->pane2:&a->reader.page;
    pn_flow_hit_rect(a->style.vertical!=0u,r,x,y,vx_out,vy_out);
    if(pane_out)*pane_out=r;
    return pg;
}
pn_status_t pn_reader_app_word_at(pn_reader_app_t *app,int x,int y,char out[][PN_DICT_WORD_MAX],size_t max_out,size_t *count_out){
    if(count_out)*count_out=0;
    if(!app || !app->impl || !out || !max_out)return PN_INVALID;
    app_t *a=app->impl;
    if(a->media_lost || a->suspended || !a->reader.has_visible)return PN_EMPTY;
    if(!a->reader.page.valid || !a->reader.page.count){
        if(a->reader.preparing)return PN_BUSY;
        pn_text_reader_t work=a->reader.decoder;work.cursor=a->reader.visible.begin;
        pn_status_t ps=pn_text_paginate(&work,&a->reader.layout,&a->reader.metrics,a->reader.visible.paragraph,&a->reader.page);
        if(ps!=PN_OK || !a->reader.page.valid || !a->reader.page.count)return PN_EMPTY;
    }
    int vx=0,vy=0;pn_pane_rect_t pr={0};
    const pn_text_page_t *pg=txt_hit_pane(a,x,y,&pr,&vx,&vy);
    int inl=a->style.vertical?pr.h:pr.w,blk=a->style.vertical?pr.w:pr.h;
    if(vx<-24 || vx>inl+24 || vy<-24 || vy>blk+24 || !pg->valid || !pg->count)return PN_EMPTY;
    const pn_page_glyph_t *glyphs=pg->glyphs;size_t total=pg->count;
    int hpx=txt_heading_pixels(&a->style);
    int best_bl=INT_MIN,best_dy=INT_MAX,best_px=a->style.pixels;
    for(size_t i=0;i<total;i++){
        uint32_t cp=glyphs[i].source.codepoint;if(cp==10 || cp==9 || cp==' ' || cp==0x3000)continue;
        int px=glyphs[i].heading?hpx:glyphs[i].quote?pn_style_quote_pixels(&a->style):a->style.pixels;
        int cy=glyphs[i].baseline-px*3/8;
        int dy=vy-cy;if(dy<0)dy=-dy;
        if(dy<best_dy){best_dy=dy;best_bl=glyphs[i].baseline;best_px=px;}
    }
    int row_tol=a->reader.layout.line_height>best_px?a->reader.layout.line_height:best_px;
    if(best_bl==INT_MIN || best_dy>row_tol)return PN_EMPTY;
    uint32_t line_cps[256];size_t line_len=0,tap_idx=0;int best_dx=INT_MAX;
    for(size_t i=0;i<total && line_len<256;i++){
        int db=glyphs[i].baseline-best_bl;if(db<-4 || db>4)continue;
        uint32_t cp=glyphs[i].source.codepoint;if(cp==10 || cp==9)continue;
        int x0=glyphs[i].x_64/64,x1=(glyphs[i].x_64+glyphs[i].advance_64+63)/64;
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

static bool hl_is_sentence_end(uint32_t cp){
    return cp==0x3002u || cp==0xff01u || cp==0xff1fu || cp==0xff1bu || cp=='.' || cp=='!' || cp=='?' || cp==';' || cp==10;
}
static bool hl_is_closing_quote(uint32_t cp){
    return cp==0x201du || cp==0x2019u || cp==0x300du || cp==0x300fu || cp==0xff09u || cp=='"' || cp=='\'' || cp==')';
}
static size_t hl_encode_utf8(uint32_t cp,char out[4]){
    if(cp<0x80u){out[0]=(char)cp;return 1;}
    if(cp<0x800u){out[0]=(char)(0xc0u|(cp>>6));out[1]=(char)(0x80u|(cp&0x3fu));return 2;}
    if(cp<0x10000u){out[0]=(char)(0xe0u|(cp>>12));out[1]=(char)(0x80u|((cp>>6)&0x3fu));out[2]=(char)(0x80u|(cp&0x3fu));return 3;}
    out[0]=(char)(0xf0u|(cp>>18));out[1]=(char)(0x80u|((cp>>12)&0x3fu));out[2]=(char)(0x80u|((cp>>6)&0x3fu));out[3]=(char)(0x80u|(cp&0x3fu));return 4;
}
static pn_status_t txt_glyph_at(app_t *a,int x,int y,const pn_text_page_t **page_out,pn_pane_rect_t *pane_out,size_t *index){
    if(a->media_lost || a->suspended || !a->reader.has_visible)return PN_EMPTY;
    if(!a->reader.page.valid || !a->reader.page.count){
        if(a->reader.preparing)return PN_BUSY;
        pn_text_reader_t work=a->reader.decoder;work.cursor=a->reader.visible.begin;
        pn_status_t ps=pn_text_paginate(&work,&a->reader.layout,&a->reader.metrics,a->reader.visible.paragraph,&a->reader.page);
        if(ps!=PN_OK || !a->reader.page.valid || !a->reader.page.count)return PN_EMPTY;
    }
    int vx=0,vy=0;pn_pane_rect_t pr={0};
    const pn_text_page_t *pg=txt_hit_pane(a,x,y,&pr,&vx,&vy);
    int inl=a->style.vertical?pr.h:pr.w,blk=a->style.vertical?pr.w:pr.h;
    if(vx<-24 || vx>inl+24 || vy<-24 || vy>blk+24 || !pg->valid || !pg->count)return PN_EMPTY;
    const pn_page_glyph_t *glyphs=pg->glyphs;size_t total=pg->count;
    int hpx=txt_heading_pixels(&a->style);
    size_t best=SIZE_MAX;int best_dist=INT_MAX;
    for(size_t i=0;i<total;i++){
        uint32_t cp=glyphs[i].source.codepoint;if(cp==10 || cp==9 || cp==' ' || cp==0x3000)continue;
        int px=glyphs[i].heading?hpx:glyphs[i].quote?pn_style_quote_pixels(&a->style):a->style.pixels;
        int x0=glyphs[i].x_64/64,x1=(glyphs[i].x_64+glyphs[i].advance_64+63)/64;
        int cy=glyphs[i].baseline-px*3/8;
        int dx=(vx<x0)?(x0-vx):(vx>x1)?(vx-x1):0;
        int dy=vy-cy;if(dy<0)dy=-dy;
        int d=dx+dy*2;
        if(dy<=a->reader.layout.line_height && dx<=px*2 && d<best_dist){best_dist=d;best=i;}
    }
    if(best==SIZE_MAX)return PN_EMPTY;
    if(page_out)*page_out=pg;
    if(pane_out)*pane_out=pr;
    *index=best;return PN_OK;
}
static pn_status_t txt_range(app_t *a,int x,int y,int ex,int ey,bool dragged,pn_highlight_t *cand,pn_frame_t *mark){
    size_t best,last;const pn_text_page_t *pg=NULL,*pg2=NULL;pn_pane_rect_t pr={0};
    pn_status_t status=txt_glyph_at(a,x,y,&pg,&pr,&best);if(status!=PN_OK)return status;
    const pn_page_glyph_t *glyphs=pg->glyphs;size_t total=pg->count;
    size_t s=best,e=best+1;
    if(dragged){
        status=txt_glyph_at(a,ex,ey,&pg2,NULL,&last);if(status!=PN_OK || pg2!=pg)return status!=PN_OK?status:PN_EMPTY;
        s=best<last?best:last;e=(best>last?best:last)+1;
    }else{
        // 向前后扩展至整句起止。/ Expand backward and forward to full sentence boundaries.
        while(s>0 && !hl_is_sentence_end(glyphs[s-1].source.codepoint))s--;
        while(s<e && (glyphs[s].source.codepoint==' ' || glyphs[s].source.codepoint==0x3000 || glyphs[s].source.codepoint==10 || glyphs[s].source.codepoint==9))s++;
        while(e<total && !hl_is_sentence_end(glyphs[e-1].source.codepoint))e++;
        while(e<total && hl_is_closing_quote(glyphs[e].source.codepoint))e++;
        while(e>s && (glyphs[e-1].source.codepoint==10 || glyphs[e-1].source.codepoint==9 || glyphs[e-1].source.codepoint==' '))e--;
    }
    if(s>=e)return PN_EMPTY;
    if(mark){
        pn_frame_t region=pn_flow_view_rect(mark,pr);
        for(size_t i=s;i<e;i++){
            int w=(glyphs[i].advance_64+63)/64;
            if(w>0)pn_flow_rect(&region,a->style.vertical,(a->style.vertical?glyphs[i].x_64:pn_body_x(glyphs[i].x_64))/64,glyphs[i].baseline+2,w,2,2);
        }
    }
    memset(cand,0,sizeof *cand);
    cand->book=a->book;cand->is_epub=false;
    cand->start=glyphs[s].source.begin;cand->end=glyphs[e-1].source.end;
    size_t len=0;
    for(size_t i=s;i<e && len+5<sizeof cand->text;i++){
        uint32_t cp=glyphs[i].source.codepoint;if(cp==10 || cp==9)continue;
        char u[4];size_t un=hl_encode_utf8(cp,u);
        if(len+un>=sizeof cand->text)break;
        memcpy(cand->text+len,u,un);len+=un;
    }
    if(len>=sizeof cand->text)len=sizeof cand->text-1;
    cand->text[len]=0;
    cand->text_hash=dragged?0:pn_highlight_text_hash(cand->text);
    return len?PN_OK:PN_EMPTY;
}
static pn_status_t txt_sentence_at(app_t *a,int x,int y,pn_highlight_t *cand){return txt_range(a,x,y,x,y,false,cand,NULL);}
pn_status_t pn_reader_app_select_text(pn_reader_app_t *app,int x,int y,int ex,int ey,pn_highlight_t *out,pn_frame_t *overlay){
    return app && app->impl && out?txt_range(app->impl,x,y,ex,ey,true,out,overlay):PN_INVALID;
}
pn_status_t pn_reader_app_highlight_at(pn_reader_app_t *app,int x,int y,bool *highlighted){
    if(highlighted)*highlighted=false;
    if(!app || !app->impl || !highlighted)return PN_INVALID;
    app_t *a=app->impl;pn_highlight_t cand;
    pn_status_t s=txt_sentence_at(a,x,y,&cand);if(s!=PN_OK)return s;
    *highlighted=pn_reader_app_selection_highlighted(app,&cand);return PN_OK;
}
bool pn_reader_app_selection_highlighted(pn_reader_app_t *app,const pn_highlight_t *range){
    if(!app || !app->impl || !range)return false;
    app_t *a=app->impl;
    for(size_t i=0;i<a->highlight_count;i++)if(pn_highlight_matches(&a->highlights[i],range))return true;
    return false;
}
pn_status_t pn_reader_app_highlight_toggle(pn_reader_app_t *app,int x,int y,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap){
    if(added)*added=false;
    if(excerpt && excerpt_cap)excerpt[0]=0;
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_highlight_t cand;pn_status_t s=txt_sentence_at(a,x,y,&cand);if(s!=PN_OK)return s;
    return pn_reader_app_toggle_selection(app,&cand,now,present,ctx,added,excerpt,excerpt_cap);
}
pn_status_t pn_reader_app_toggle_selection(pn_reader_app_t *app,const pn_highlight_t *selection,uint64_t now,pn_reader_present_fn present,void *ctx,bool *added,char *excerpt,size_t excerpt_cap){
    if(added)*added=false;
    if(excerpt && excerpt_cap)excerpt[0]=0;
    if(!app || !app->impl)return PN_INVALID;
    if(!selection)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    if(memcmp(&selection->book,&a->book,sizeof a->book))return PN_STALE_JOB;
    pn_status_t s;
    pn_highlights_t hl;s=pn_highlights_init(&hl,&a->state_media,&a->state_lease,a->state_directory,&a->book);if(s!=PN_OK)return s;
    bool did_add=false;uint64_t hid=0;
    s=pn_highlights_toggle(&hl,selection,&did_add,&hid);if(s!=PN_OK)return s;
    txt_highlights_reload(a);
    pn_page_bitmap_invalidate(&a->bitmap);a->resume_good=false;a->first_paint.ready=false;a->force_full=true;
    if(added)*added=did_add;
    if(excerpt && excerpt_cap)snprintf(excerpt,excerpt_cap,"%s",selection->text);
    if(present)s=step_location(app,PN_APP_OPEN,false,0,now,present,ctx,NULL,-1);
    return s;
}
pn_status_t pn_reader_app_highlight_list(pn_reader_app_t *app,uint64_t after,pn_highlight_t *items,size_t capacity,size_t *count,bool *more){
    if(count)*count=0;
    if(more)*more=false;
    if(!app || !app->impl || !count || !more)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_highlights_t hl;pn_status_t s=pn_highlights_init(&hl,&a->state_media,&a->state_lease,a->state_directory,&a->book);
    return s==PN_OK?pn_highlights_list(&hl,after,items,capacity,count,more):s;
}
pn_status_t pn_reader_app_highlight_delete(pn_reader_app_t *app,uint64_t id){
    if(!app || !app->impl)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;
    pn_highlights_t hl;pn_status_t s=pn_highlights_init(&hl,&a->state_media,&a->state_lease,a->state_directory,&a->book);
    if(s==PN_OK)s=pn_highlights_delete(&hl,id);
    if(s==PN_OK){txt_highlights_reload(a);pn_page_bitmap_invalidate(&a->bitmap);a->resume_good=false;a->force_full=true;}
    return s;
}
pn_status_t pn_reader_app_highlight_jump(pn_reader_app_t *app,uint64_t id,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(app && app->impl)((app_t *)app->impl)->last_confirmed=false;
    if(!app || !app->impl || !present)return PN_INVALID;
    app_t *a=app->impl;if(!a->persistent)return PN_UNSUPPORTED;if(a->media_lost)return PN_STALE_MEDIA;
    pn_highlights_t hl;pn_status_t s=pn_highlights_init(&hl,&a->state_media,&a->state_lease,a->state_directory,&a->book);if(s!=PN_OK)return s;
    pn_highlight_t item;s=pn_highlights_get(&hl,id,&item);if(s!=PN_OK)return s;
    pn_txt_progress_t before={0};bool has_before=false;
    if(a->reader.has_visible && pn_reader_app_progress(app,&before)==PN_OK)has_before=true;
    else if(a->has_restore){before=a->restored;has_before=true;}
    uint64_t aligned=item.start;
    if(pn_reader_align(&a->reader,item.start,&aligned)!=PN_OK)aligned=item.start;
    bool prev_preview=a->highlight_preview;
    a->highlight_preview=true;
    bool committed=false;
    s=step_location(app,PN_APP_OPEN,true,aligned,now,present,ctx,&committed,(has_before || a->has_bookmark_origin)?1:0);
    if(committed){
        if(!a->has_bookmark_origin && has_before){a->bookmark_origin=before;a->has_bookmark_origin=true;}
    }else{
        a->highlight_preview=prev_preview;
    }
    return s;
}

bool pn_reader_app_visible(const pn_reader_app_t *app,bool *suspended){
    const app_t *a=app?app->impl:NULL;
    if(suspended)*suspended=a && a->suspended;
    return a && a->reader.has_visible;
}
