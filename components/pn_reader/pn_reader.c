/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：共享TXT阅读会话，区分准备页和实际显示位置。
 * English: shared TXT reading session separating prepared pages from visible positions.
 * 冻结：owner串行调用；仅成功显示提交进度；源和glyph缓冲保持有效。
 * Frozen: serialized owner calls; commit progress only after successful presentation; source and glyph buffers remain valid.
 */
#include "pn_profile.h"
#include "pn_reader.h"
#include "pn_cancel.h"
#include <string.h>
static bool token_equal(pn_job_token_t a,pn_job_token_t b){return a.session==b.session && a.generation==b.generation;}
static bool copy_page(pn_reader_t *r,pn_text_page_t *to,const pn_text_page_t *from){
    // 翻页命中已先保护。在缺口内只退让即将被覆盖的旧邻页，不从分配器取消预读。
    // Hits are already pinned. Under pressure release only the outgoing slot before replacing it.
    pn_pool_t *p=r->neighbor_pool;
    size_t available=pn_pool_available(p);
    if(to->glyphs && from->count && !p->speculative && !p->reclaiming && !pn_cache_owner_protected(p,&r->cache) &&
       p->attempts!=SIZE_MAX && p->fail_at!=p->attempts+1 && from->count<=(SIZE_MAX-pn_alloc_overhead())/sizeof *to->glyphs &&
       (available<p->cache_reserve || available-p->cache_reserve<from->count*sizeof *to->glyphs+pn_alloc_overhead())){
        size_t bytes=pn_alloc_size(to->glyphs);
        pn_free(to->glyphs);*to=(pn_text_page_t){0};
        if(to==&r->ahead)r->ahead_warm=0;
        p->cache_stats[PN_CACHE_NEIGHBOR].evictions++;
        p->cache_stats[PN_CACHE_NEIGHBOR].reclaimed+=bytes;
    }
    pn_page_glyph_t *nodes=from->count?pn_cache_alloc(r->neighbor_pool,PN_CACHE_NEIGHBOR,PN_MEM_LAYOUT,from->count*sizeof *nodes):NULL;
    if(from->count && !nodes)return false;
    if(from->count)memcpy(nodes,from->glyphs,from->count*sizeof *nodes);
    pn_free(to->glyphs);*to=*from;to->glyphs=nodes;to->capacity=from->count;if(to==&r->ahead)r->ahead_warm=0;return true;
}
static size_t neighbor_bytes(void *ctx){pn_reader_t *r=ctx;return pn_alloc_size(r->ahead.glyphs)+pn_alloc_size(r->behind.glyphs);}
static void neighbor_drop(void *ctx){pn_reader_t *r=ctx;pn_free(r->ahead.glyphs);pn_free(r->behind.glyphs);r->ahead=(pn_text_page_t){0};r->behind=(pn_text_page_t){0};r->ahead_warm=0;}
/// 邻页基准：待确认页（面板扫描期间）优先，否则已显示页。/ Neighbor base: the pending page (during a panel scan) first, else the visible page.
static const pn_reader_anchor_t *neighbor_base(const pn_reader_t *r){return r->preparing?&r->pending.anchor:r->has_visible?&r->visible:NULL;}
bool pn_reader_next_ready(const pn_reader_t *r){const pn_reader_anchor_t *base=r?neighbor_base(r):NULL;return base && r->ahead.valid && r->ahead_anchor.begin==base->end && token_equal(r->token,r->neighbor_token);}
pn_status_t pn_reader_visit_next(pn_reader_t *r,pn_reader_next_fn visit,void *ctx){
    if(!r || !visit)return PN_INVALID;
    const pn_reader_anchor_t *base=neighbor_base(r);
    if(!base || !r->ahead.valid || r->ahead_anchor.begin!=base->end || !token_equal(r->token,r->neighbor_token))return PN_EMPTY;
    pn_status_t s=pn_cancel_checkpoint();if(s==PN_OK && r->decoder.source.validate)s=r->decoder.source.validate(r->decoder.source.ctx);if(s!=PN_OK)return s;
    pn_cache_pin(&r->cache);s=visit(ctx,&r->ahead,r->ahead_anchor,r->token);pn_cache_unpin(&r->cache);return s;
}
bool pn_reader_warm_pending(const pn_reader_t *r){
    const pn_reader_anchor_t *base=r?neighbor_base(r):NULL;
    return base && r->ahead.valid && r->ahead_anchor.begin==base->end && token_equal(r->token,r->neighbor_token) && r->ahead_warm<r->ahead.count;
}
pn_status_t pn_reader_warm_next(pn_reader_t *r,pn_reader_warm_fn warm,void *ctx,size_t budget){
    if(!r || !warm || !budget || budget>64)return PN_INVALID;
    const pn_reader_anchor_t *base=neighbor_base(r);
    if(!base || !r->ahead.valid || r->ahead_anchor.begin!=base->end || !token_equal(r->token,r->neighbor_token) || r->ahead_warm>=r->ahead.count)return PN_EMPTY;
    pn_cache_pin(&r->cache);pn_status_t s=PN_OK;
    for(size_t i=0;i<budget && r->ahead_warm<r->ahead.count;i++){
        s=pn_cancel_checkpoint();if(s!=PN_OK)break;
        if(r->decoder.source.validate){s=r->decoder.source.validate(r->decoder.source.ctx);if(s!=PN_OK)break;}
        s=warm(ctx,&r->ahead.glyphs[r->ahead_warm]);
        if(s==PN_NO_MEMORY){r->ahead_warm=r->ahead.count;s=PN_EMPTY;break;}if(s!=PN_OK && s!=PN_EMPTY)break;r->ahead_warm++;
    }
    pn_cache_unpin(&r->cache);return s;
}
void pn_reader_neighbors(pn_reader_t *r,pn_pool_t *pool){if(!r)return;if(r->neighbor_pool==pool){neighbor_drop(r);r->neighbor_token=r->token;return;}pn_cache_detach(&r->cache);neighbor_drop(r);r->neighbor_pool=pool;r->neighbor_token=r->token;if(pool)pn_cache_attach(pool,&r->cache,PN_CACHE_NEIGHBOR,r,neighbor_bytes,neighbor_drop);r->cache.policy=PN_CACHE_CONTROL_ONLY;}
static pn_status_t pn_reader_prefetch_impl(pn_reader_t *r){
    const pn_reader_anchor_t *base=r?neighbor_base(r):NULL;
    if(!r || !r->neighbor_pool || !base || base->end>=r->decoder.source.size)return PN_EMPTY;
    if(r->ahead.valid && r->ahead_anchor.begin==base->end && token_equal(r->token,r->neighbor_token))return PN_EMPTY;
    pn_page_glyph_t *nodes=pn_alloc_tagged(r->neighbor_pool,PN_MEM_LAYOUT,r->page.capacity*sizeof *nodes);if(!nodes)return PN_NO_MEMORY;
    pn_reader_t copy=*r;copy.neighbor_pool=NULL;copy.cache=(pn_cache_owner_t){0};copy.page=(pn_text_page_t){.glyphs=nodes,.capacity=r->page.capacity};copy.preparing=false;copy.save=NULL;copy.visible=*base;copy.has_visible=true;
    pn_reader_receipt_t result;pn_status_t status=pn_reader_prepare(&copy,PN_READ_NEXT,0,&result);
    if(status==PN_OK)status=pn_cancel_checkpoint();
    if(status==PN_OK){if(copy_page(r,&r->ahead,&copy.page)){r->ahead_anchor=result.anchor;r->neighbor_token=r->token;}else status=PN_NO_MEMORY;}
    pn_free(nodes);return status;
}
pn_status_t pn_reader_prefetch(pn_reader_t *r){
    pn_profile_span_t span;pn_profile_begin(&span,r?r->neighbor_pool:NULL,"txt.prefetch");
    if(r)pn_cache_pin(&r->cache);
    pn_cache_speculate(r?r->neighbor_pool:NULL,true);
    pn_status_t status=pn_reader_prefetch_impl(r);pn_cache_speculate(r?r->neighbor_pool:NULL,false);if(r)pn_cache_unpin(&r->cache);pn_profile_end(&span,status);return status;
}
static bool valid_layout(const pn_layout_t *l){return l && l->width>0 && l->width<=4096 && l->height>0 && l->height<=4096 && l->line_height>0 && l->line_height<=l->height && l->ascent>=0 && l->ascent<=l->line_height && l->indent>=0 && l->indent<l->width && l->paragraph_gap>=0 && l->paragraph_gap<=4096 && l->letter_spacing_64>=-2048 && l->letter_spacing_64<=4096;}
static bool same_anchor(pn_reader_anchor_t a,pn_reader_anchor_t b){return a.begin==b.begin && a.end==b.end && a.paragraph==b.paragraph && a.next_paragraph==b.next_paragraph;}
static bool checkpoint(const pn_reader_t *r,uint64_t offset,bool strict,pn_page_index_entry_t *out){
    bool found=pn_page_index_near(r->index,0,offset,strict,out);
    if(r->checkpoints && r->checkpoint_count<=512)for(size_t j=0;j<r->checkpoint_count;j++){pn_reader_anchor_t p=r->checkpoints[j];if((strict?p.begin<offset:p.begin<=offset) && (!found || p.begin>out->begin)){*out=(pn_page_index_entry_t){.section=UINT32_MAX,.begin=p.begin,.end=p.begin+1,.flags=p.paragraph?1u:0u};found=true;}}
    return found;
}
pn_status_t pn_reader_init(pn_reader_t *r,const pn_text_source_t *source,pn_text_encoding_t encoding,
    const pn_book_id_t *book,const pn_layout_t *layout,const pn_font_metrics_t *metrics,
    pn_page_glyph_t *glyphs,size_t capacity,pn_job_token_t token,pn_save_policy_t *save){
    if(!r || !book || !valid_layout(layout) || !metrics || !metrics->advance || !glyphs || !capacity || capacity>PN_PAGE_GLYPHS_MAX || !token.session || !token.generation)return PN_INVALID;
    if(save && (!save->io.read || !save->io.write_sync || memcmp(save->expected.sha256,book->sha256,32)!=0))return PN_INVALID;
    pn_reader_t result={.book=*book,.layout=*layout,.metrics=*metrics,.token=token,.next_ticket=1,.save=save,.page={.glyphs=glyphs,.capacity=capacity}};
    pn_status_t status=pn_text_open(&result.decoder,source,encoding);if(status!=PN_OK)return status;
    *r=result;return PN_OK;
}
static pn_status_t seek(const pn_reader_t *r,pn_text_reader_t *d,uint64_t offset,bool *paragraph){
    if(offset<d->content_begin || offset>d->source.size)return PN_INVALID;
    d->cursor=d->content_begin;*paragraph=true;
    pn_page_index_entry_t entry;if(checkpoint(r,offset,false,&entry) && entry.begin>=d->content_begin && entry.end<=d->source.size){d->cursor=entry.begin;*paragraph=(entry.flags&1)!=0;}
    while(d->cursor<offset){pn_text_char_t c;pn_status_t s=pn_text_next(d,&c);if(s!=PN_OK)return s;if(d->cursor>offset)return PN_INVALID;*paragraph=c.codepoint==10;}
    return PN_OK;
}
pn_status_t pn_reader_align(const pn_reader_t *r,uint64_t offset,uint64_t *aligned){
    if(!r || !aligned || !r->decoder.source.read_at)return PN_INVALID;
    pn_text_reader_t work=r->decoder;work.cursor=work.content_begin;
    pn_page_index_entry_t entry;if(checkpoint(r,offset,false,&entry) && entry.begin>=work.content_begin && entry.end<=work.source.size)work.cursor=entry.begin;
    uint64_t previous=work.cursor;
    while(work.cursor<offset && work.cursor<work.source.size){pn_text_char_t c;previous=work.cursor;pn_status_t s=pn_text_next(&work,&c);if(s!=PN_OK)return s;}
    // 越过末尾时退回最后一个字符，避免落在空页。/ Past the end, fall back to the last character so the jump never lands on an empty page.
    *aligned=work.cursor>=work.source.size && work.source.size>work.content_begin && offset>=work.source.size?previous:work.cursor;
    return PN_OK;
}
static bool visible_scalar(uint32_t cp){
    return cp>32 && cp!=0xa0 && cp!=0x3000 && !(cp>=0x2000 && cp<=0x200b);
}
/// 从可信字符边界找末个正文字符，再沿当前版式的连续页链定位。/ Find the last body character from decoder boundaries, then follow contiguous layout pages.
static pn_status_t last_body_page(pn_reader_t *r,pn_text_reader_t *work,uint64_t *begin,bool *paragraph){
    uint64_t limit=work->source.size,target=work->content_begin;
    bool found=false;
    while(limit>work->content_begin && !found){
        pn_page_index_entry_t near;
        work->cursor=checkpoint(r,limit,true,&near)?near.begin:work->content_begin;
        uint64_t start=work->cursor;
        while(work->cursor<limit){
            pn_text_char_t ch;pn_status_t s=pn_text_next(work,&ch);if(s!=PN_OK)return s;
            if(visible_scalar(ch.codepoint)){target=ch.begin;found=true;}
        }
        limit=start;
    }
    *begin=work->content_begin;*paragraph=true;
    pn_book_index_state_t build;
    if(pn_page_index_build_state(r->index,&build)==PN_OK && build.pages && build.offset<=target){
        *begin=build.offset;*paragraph=build.paragraph;
    }
    // 普通跳点也能写入零号分区，末页只采信连续排版记录。/ Arbitrary jumps populate section zero; only contiguous layout establishes the final page.
    pn_page_index_entry_t last;
    if(pn_page_index_near(r->index,1,target,false,&last) && last.begin<=target && target<last.end){
        *begin=last.begin;*paragraph=(last.flags&1)!=0;return PN_OK;
    }
    while(*begin<target){
        pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
        work->cursor=*begin;s=pn_text_paginate(work,&r->layout,&r->metrics,*paragraph,&r->page);
        if(s!=PN_OK)return s;
        if(work->cursor<=*begin)return PN_CORRUPT;
        if(work->cursor>target){
            last=(pn_page_index_entry_t){.section=1,.begin=*begin,.end=work->cursor,.flags=*paragraph?1u:0u};
            pn_page_index_add(r->index,&last);break;
        }
        *begin=work->cursor;*paragraph=r->page.next_paragraph_start;
    }
    return PN_OK;
}
pn_status_t pn_reader_prepare_impl(pn_reader_t *r,pn_read_intent_t intent,uint64_t offset,pn_reader_receipt_t *receipt){
    if(!r || !receipt || !r->decoder.source.read_at || intent<PN_READ_FIRST || intent>PN_READ_JUMP)return PN_INVALID;
    if(r->preparing)return PN_BUSY;
    if(!r->next_ticket)return PN_LIMIT;
    if(intent!=PN_READ_FIRST && intent!=PN_READ_JUMP && !r->has_visible)return PN_EMPTY;
    pn_text_page_t *cached=NULL;pn_reader_anchor_t cached_anchor={0};
    if(r->neighbor_pool && token_equal(r->token,r->neighbor_token)){
        if(intent==PN_READ_NEXT && r->ahead.valid && r->ahead_anchor.begin==r->visible.end){cached=&r->ahead;cached_anchor=r->ahead_anchor;}
        if(intent==PN_READ_PREVIOUS && r->behind.valid && r->history_count && same_anchor(r->behind_anchor,r->history[r->history_count-1])){cached=&r->behind;cached_anchor=r->behind_anchor;}
        if((intent==PN_READ_NEXT || intent==PN_READ_PREVIOUS) && r->page.valid && r->has_visible && r->page.begin==r->visible.begin && r->page.end==r->visible.end){
            pn_text_page_t *slot=intent==PN_READ_PREVIOUS?&r->ahead:&r->behind;
            if(slot!=cached && copy_page(r,slot,&r->page)){if(slot==&r->ahead)r->ahead_anchor=r->visible;else r->behind_anchor=r->visible;}
        }
    }
    if(intent!=PN_READ_NEXT && intent!=PN_READ_PREVIOUS && r->neighbor_pool)pn_reader_neighbors(r,r->neighbor_pool);
    pn_cache_observe(r->neighbor_pool,PN_CACHE_NEIGHBOR,cached && cached->count<=r->page.capacity);
    if(cached && cached->count<=r->page.capacity){
        pn_status_t checked=r->decoder.source.validate?r->decoder.source.validate(r->decoder.source.ctx):PN_OK;
        if(checked!=PN_OK)return checked;
        pn_page_glyph_t *nodes=r->page.glyphs;size_t capacity=r->page.capacity;
        if(cached->count)memcpy(nodes,cached->glyphs,cached->count*sizeof *nodes);
        r->page=*cached;r->page.glyphs=nodes;r->page.capacity=capacity;
        r->pending=(pn_reader_receipt_t){r,r->token,r->next_ticket++,intent,cached_anchor};r->preparing=true;*receipt=r->pending;return PN_OK;
    }
    pn_text_reader_t work=r->decoder;bool paragraph=true;uint64_t begin=work.content_begin;
    pn_status_t status=PN_OK;
    if(intent==PN_READ_NEXT){begin=r->visible.end;paragraph=r->visible.next_paragraph;}
    else if(intent==PN_READ_CURRENT){begin=r->visible.begin;paragraph=r->visible.paragraph;}
    else if(intent==PN_READ_JUMP){
        bool tail=offset==work.source.size;
        if(!tail && !r->has_visible && offset<work.source.size && work.source.size-offset<=4){
            work.cursor=offset;pn_text_char_t ch;
            tail=pn_text_next(&work,&ch)==PN_OK && ch.end==work.source.size && !visible_scalar(ch.codepoint);
        }
        if(tail)status=last_body_page(r,&work,&begin,&paragraph);
        else{begin=offset;status=seek(r,&work,begin,&paragraph);}
    }
    else if(intent==PN_READ_PREVIOUS){
        if(r->visible.begin==work.content_begin)return PN_EMPTY;
        if(r->history_count){pn_reader_anchor_t a=r->history[r->history_count-1];begin=a.begin;paragraph=a.paragraph;}
        else {
            bool aligned=r->reflow_origin>work.content_begin && r->visible.begin>r->reflow_origin;
            work.cursor=aligned?r->reflow_origin:work.content_begin;
            // 引号/标题必须看到真实段尾，冷回翻不以临时文件尾截断语义。/ The quote and heading scanners need the real paragraph end during cold reverse.
            if(!aligned && !r->metrics.quote_advance && !r->layout.chapter_style)work.source.size=r->visible.begin;
            pn_page_index_entry_t entry;bool indexed=pn_page_index_near(r->index,0,r->visible.begin,true,&entry) && entry.begin>=work.content_begin && entry.end<=r->decoder.source.size;
            // 解码检查点只证明字符对齐，不能作为同布局页首；缺页表时从可信正文起点重排。/ Decoder checkpoints prove character alignment, never a page start for this layout; reflow from the known content start when page boundaries are absent.
            if(aligned && indexed && (entry.begin<work.cursor || entry.end!=r->visible.begin))indexed=false;
            if(indexed)work.cursor=entry.begin;
            pn_reader_anchor_t previous={0};bool first=aligned?r->reflow_paragraph:true;
            if(indexed)first=(entry.flags&1)!=0;
            while(work.cursor<r->visible.begin){previous.begin=work.cursor;previous.paragraph=first;status=pn_text_paginate(&work,&r->layout,&r->metrics,first,&r->page);if(status!=PN_OK)return status;previous.end=r->page.end;previous.next_paragraph=r->page.next_paragraph_start;first=previous.next_paragraph;
                pn_page_index_entry_t recorded={.begin=previous.begin,.end=previous.end,.flags=(previous.paragraph?1u:0u)|(previous.next_paragraph?2u:0u)};pn_page_index_add(r->index,&recorded);}
            // 冷回翻末行若非段落结尾，按完整文件重排最后一页，保证与正翻两端对齐逐像素一致。
            // When cold reverse ends mid-paragraph, re-paginate that final page against the full file so right justification matches forward turns pixel-for-pixel.
            if(r->visible.begin<r->decoder.source.size && (!previous.next_paragraph || previous.end!=r->visible.begin)){
                work=r->decoder;work.cursor=previous.begin;
                status=pn_text_paginate(&work,&r->layout,&r->metrics,previous.paragraph,&r->page);
                if(status!=PN_OK)return status;
                if(r->page.end!=r->visible.begin){
                    work=r->decoder;work.cursor=previous.begin;
                    status=pn_text_paginate_ending_at(&work,&r->layout,&r->metrics,previous.paragraph,r->visible.begin,&r->page);
                    if(status!=PN_OK)return status;
                    previous.end=r->page.end;previous.next_paragraph=r->page.next_paragraph_start;
                }
            }
            r->pending=(pn_reader_receipt_t){r,r->token,r->next_ticket++,intent,previous};r->preparing=true;*receipt=r->pending;return PN_OK;
        }
    }
    if(status!=PN_OK)return status;
    work.cursor=begin;status=pn_text_paginate(&work,&r->layout,&r->metrics,paragraph,&r->page);if(status!=PN_OK)return status;
    pn_reader_anchor_t anchor={begin,r->page.end,paragraph,r->page.next_paragraph_start};
    pn_page_index_entry_t recorded={.begin=anchor.begin,.end=anchor.end,.flags=(paragraph?1u:0u)|(anchor.next_paragraph?2u:0u)};pn_page_index_add(r->index,&recorded);
    r->pending=(pn_reader_receipt_t){r,r->token,r->next_ticket++,intent,anchor};r->preparing=true;*receipt=r->pending;return PN_OK;
}
pn_status_t pn_reader_prepare(pn_reader_t *r,pn_read_intent_t intent,uint64_t offset,pn_reader_receipt_t *receipt){
    pn_profile_span_t span;pn_profile_begin(&span,r?r->neighbor_pool:NULL,intent==PN_READ_NEXT?"txt.next":intent==PN_READ_PREVIOUS?"txt.previous":intent==PN_READ_JUMP?"txt.jump":"txt.prepare");
    bool borrowing=r && ((intent==PN_READ_NEXT && r->ahead.valid) || (intent==PN_READ_PREVIOUS && r->behind.valid));
    if(borrowing)pn_cache_pin(&r->cache);
    pn_pool_t *pool=r?r->neighbor_pool:NULL;
    if(pool && !borrowing && pn_pool_available(pool)<pool->cache_reserve)
        pn_cache_reclaim(pool,pool->cache_reserve);
    pn_status_t status=pn_reader_prepare_impl(r,intent,offset,receipt);if(borrowing)pn_cache_unpin(&r->cache);pn_profile_end(&span,status);return status;
}
pn_status_t pn_reader_prepared(const pn_reader_t *r,pn_reader_receipt_t *out){
    if(!r || !out)return PN_INVALID;
    if(!r->preparing || !r->page.valid || r->pending.token.session!=r->token.session || r->pending.token.generation!=r->token.generation)return PN_EMPTY;
    *out=r->pending;return PN_OK;
}
pn_status_t pn_reader_progress(const pn_reader_t *r,pn_txt_progress_t *progress){
    if(!r || !progress || !r->decoder.source.read_at)return PN_INVALID;
    if(!r->has_visible)return PN_EMPTY;
    *progress=(pn_txt_progress_t){r->book,r->decoder.source.size,r->visible.begin,r->decoder.encoding,1};return PN_OK;
}
pn_status_t pn_reader_prepare_resume(pn_reader_t *r,pn_read_intent_t intent,pn_reader_anchor_t a,pn_reader_receipt_t *out){
    if(!r || !out || !r->next_ticket || a.begin>=a.end || a.end>r->decoder.source.size || (intent!=PN_READ_JUMP && intent!=PN_READ_NEXT))return PN_INVALID;
    if(r->preparing || (intent==PN_READ_JUMP && r->has_visible) || (intent==PN_READ_NEXT && (!r->has_visible || a.begin!=r->visible.end)))return PN_EMPTY;
    pn_status_t s=pn_cancel_checkpoint();if(s==PN_OK && r->decoder.source.validate)s=r->decoder.source.validate(r->decoder.source.ctx);if(s!=PN_OK)return s;
    r->page.valid=false;r->page.count=0;r->pending=(pn_reader_receipt_t){r,r->token,r->next_ticket++,intent,a};r->preparing=true;*out=r->pending;return PN_OK;
}
static pn_status_t complete_impl(pn_reader_t *r,const pn_reader_receipt_t *receipt,bool success,uint64_t now){
    if(!r || !receipt || receipt->owner!=r)return PN_INVALID;
    if(receipt->token.session!=r->token.session || receipt->token.generation!=r->token.generation)return PN_STALE_JOB;
    if(!r->preparing || receipt->ticket!=r->pending.ticket || receipt->intent!=r->pending.intent || !same_anchor(receipt->anchor,r->pending.anchor))return PN_INVALID;
    r->preparing=false;
    if(!success){r->page.valid=false;return PN_IO;}
    if(r->decoder.source.validate){pn_status_t s=r->decoder.source.validate(r->decoder.source.ctx);if(s!=PN_OK){r->page.valid=false;return s;}}
    if(receipt->intent==PN_READ_NEXT && r->has_visible){
        if(r->history_count==PN_READER_HISTORY){memmove(r->history,r->history+1,(PN_READER_HISTORY-1)*sizeof r->history[0]);r->history_count--;}
        r->history[r->history_count++]=r->visible;
    }else if(receipt->intent==PN_READ_PREVIOUS){if(r->history_count)r->history_count--;}
    else if(receipt->intent==PN_READ_FIRST || receipt->intent==PN_READ_JUMP){r->history_count=0;r->reflow_origin=0;}
    r->visible=receipt->anchor;r->has_visible=true;
    if(r->save){pn_txt_progress_t progress;pn_status_t s=pn_reader_progress(r,&progress);if(s!=PN_OK)return s;return pn_save_policy_presented(r->save,&progress,receipt->intent==PN_READ_NEXT || receipt->intent==PN_READ_PREVIOUS,now);}
    return PN_OK;
}
pn_status_t pn_reader_reflow(pn_reader_t *r,const pn_layout_t *layout){
    if(!r || !r->decoder.source.read_at || !valid_layout(layout))return PN_INVALID;
    if(r->token.generation==UINT32_MAX)return PN_LIMIT;
    r->layout=*layout;r->token.generation++;r->reflow_origin=0;r->index=NULL;r->preparing=false;r->page.valid=false;r->history_count=0;pn_reader_neighbors(r,r->neighbor_pool);return PN_OK;
}
pn_status_t pn_reader_complete(pn_reader_t *r,const pn_reader_receipt_t *receipt,bool success,uint64_t now){
    // 已显示的物理回执不能被后到输入撤销，介质验证仍执行。/ Later input cannot undo a physical display receipt; media validation still runs.
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);
    pn_status_t status=complete_impl(r,receipt,success,now);pn_cancel_leave(&shield);return status;
}

pn_status_t pn_reader_index_step(pn_reader_t *r,pn_book_index_state_t *state){
    if(!r || !r->neighbor_pool || !state)return PN_INVALID;
    if(state->complete)return PN_OK;
    if(state->pages && state->offset>=r->decoder.source.size){state->complete=true;return PN_OK;}
    pn_page_glyph_t *nodes=pn_alloc_optional(r->neighbor_pool,PN_MEM_LAYOUT,r->page.capacity*sizeof *nodes);if(!nodes)return PN_NO_MEMORY;
    pn_reader_t copy=*r;copy.neighbor_pool=NULL;copy.cache=(pn_cache_owner_t){0};copy.page=(pn_text_page_t){.glyphs=nodes,.capacity=r->page.capacity};copy.preparing=false;copy.save=NULL;copy.ahead.valid=copy.behind.valid=false;copy.history_count=0;
    copy.has_visible=state->pages!=0;copy.visible=(pn_reader_anchor_t){.end=state->offset,.next_paragraph=state->paragraph};
    pn_reader_receipt_t receipt;pn_status_t s=pn_reader_prepare_impl(&copy,state->pages?PN_READ_NEXT:PN_READ_FIRST,0,&receipt);
    if(s==PN_OK){if(receipt.anchor.end<=receipt.anchor.begin)s=PN_CORRUPT;else{state->offset=receipt.anchor.end;state->paragraph=receipt.anchor.next_paragraph;state->pages++;state->complete=state->offset>=r->decoder.source.size;}}
    else if(s==PN_EMPTY){state->complete=true;s=PN_OK;}
    pn_free(nodes);return s;
}
