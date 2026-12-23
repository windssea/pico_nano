/* SPDX-License-Identifier: Apache-2.0
 * 中文：固定阅读画布的分片预绘制缓存，池和回收契约与前台共用。
 * English: incremental prerender cache for the fixed reader canvas, sharing foreground pool/reclamation contracts. */
#include "pn_page_bitmap.h"
#include "pn_cancel.h"
#include "pn_orientation.h"
#include <string.h>
#define PAGE_BYTES (684u*1216u/2u)
static size_t bytes(void *ctx){return pn_alloc_size(((pn_page_bitmap_t *)ctx)->frame.pixels);}
void pn_page_bitmap_invalidate(pn_page_bitmap_t *b){
    if(!b)return;
    if(b->pending){b->discard_pending(b->pending);b->pending=NULL;}
    b->cursor=b->total=0;b->missing=0;b->working=b->ready=false;
}
static void drop(void *ctx){pn_page_bitmap_t *b=ctx;pn_page_bitmap_invalidate(b);pn_free(b->frame.pixels);b->frame=(pn_frame_t){0};}
void pn_page_bitmap_init(pn_page_bitmap_t *b,pn_pool_t *pool){if(b && pool && !b->owner.pool){b->enabled=true;pn_cache_attach(pool,&b->owner,PN_CACHE_BITMAP,b,bytes,drop);b->owner.policy=PN_CACHE_CONTROL_ONLY;}}
void pn_page_bitmap_enable(pn_page_bitmap_t *b,bool enabled){if(b){b->enabled=enabled;if(!enabled)drop(b);}}
pn_status_t pn_page_bitmap_begin(pn_page_bitmap_t *b,size_t total){
    if(!b || !b->owner.pool || total>4096)return PN_INVALID;
    pn_page_bitmap_invalidate(b);if(!b->enabled || !total)return PN_EMPTY;
    int lw=pn_ui_width(),lh=pn_ui_height();
    if(!b->frame.pixels){uint8_t *pixels=pn_cache_alloc(b->owner.pool,PN_CACHE_BITMAP,PN_MEM_FRAME,PAGE_BYTES);if(!pixels){b->stats.denied++;return PN_EMPTY;}(void)pn_frame_bind(&b->frame,pixels,PAGE_BYTES,lw,lh);}
    else if(b->frame.width!=lw || b->frame.height!=lh){(void)pn_frame_bind(&b->frame,b->frame.pixels,PAGE_BYTES,lw,lh);}
    pn_frame_clear(&b->frame,15);b->total=total;b->working=true;return PN_OK;
}
pn_status_t pn_page_bitmap_step(pn_page_bitmap_t *b,pn_page_bitmap_paint_fn paint,void *ctx,size_t budget){
    if(!b || !paint || !budget || budget>64)return PN_INVALID;
    if(!b->enabled || !b->working || !b->frame.pixels || b->ready)return PN_EMPTY;
    pn_cache_pin(&b->owner);pn_status_t s=pn_cancel_checkpoint();size_t count=b->total-b->cursor;if(count>budget)count=budget;
    // 绘制前取消没有改变像素；成功小步先提交游标，再响应到来的输入。回调内失败仍废弃未知部分。
    // Cancellation before painting changes no pixels; commit successful steps before yielding to input. Callback failures still discard uncertain pixels.
    if(s==PN_OK){
        s=paint(ctx,&b->frame,b->cursor,count,&b->missing);
        if(s==PN_OK){b->cursor+=count;b->stats.steps++;if(b->cursor==b->total){b->ready=true;b->working=false;b->stats.completed++;}s=pn_cancel_checkpoint();}
        else if(s!=PN_BUSY || !b->pending)pn_page_bitmap_invalidate(b);
    }
    pn_cache_unpin(&b->owner);return s;
}
pn_status_t pn_page_bitmap_copy(pn_page_bitmap_t *b,pn_frame_t *to,unsigned *missing){
    if(!b || !to || !missing || !to->pixels || !((to->width==684 && to->height==1216 && to->stride>=342) || (to->width==1216 && to->height==684 && to->stride>=608)))return PN_INVALID;
    if(!b->ready || !b->frame.pixels || b->frame.width!=to->width || b->frame.height!=to->height)return PN_EMPTY;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    pn_cache_pin(&b->owner);
    size_t row_bytes=(size_t)to->width/2u;
    // 原生画布连续拷贝，带行尾填充的端口保持逐行复制。/ Copy native canvases contiguously; preserve row-wise copying for padded ports.
    if(to->stride==row_bytes)memcpy(to->pixels,b->frame.pixels,PAGE_BYTES);
    else for(int y=0;y<to->height;y++)memcpy(to->pixels+(size_t)y*to->stride,b->frame.pixels+(size_t)y*b->frame.stride,row_bytes);
    *missing=b->missing;b->stats.hits++;pn_cache_unpin(&b->owner);return PN_OK;
}
void pn_page_bitmap_close(pn_page_bitmap_t *b){if(b){pn_cache_detach(&b->owner);drop(b);}}
pn_page_bitmap_stats_t pn_page_bitmap_stats(const pn_page_bitmap_t *b){pn_page_bitmap_stats_t s=b?b->stats:(pn_page_bitmap_stats_t){0};if(b)s.bytes=bytes((void *)b);return s;}
