/* SPDX-License-Identifier: Apache-2.0
 * 使用产品的页结构与实际回调。/ Use product page layouts and actual callbacks. */
#include "../../components/pn_reader/pn_epub_app.c"
#include <assert.h>
static size_t fragmented(void){return 4096;}
static void pressure_matrix(void){
    const size_t limits[]={3833u*1024,4096u*1024,5753u*1024,6144u*1024,5891448};
    for(unsigned i=0;i<sizeof limits/sizeof *limits;i++){
        pn_pool_t pool;assert(!pn_pool_init(&pool,limits[i],NULL,NULL,NULL));pn_pool_product_budget(&pool);
        app_t a={.pool=&pool};pn_page_bitmap_init(&a.bitmap,&pool);
        assert(back_room(&a,32000));
        pool.largest_free=fragmented;assert(!back_room(&a,32000));pool.largest_free=NULL;
        pool.reserved=pool.limit-100;assert(!back_room(&a,32000));pool.reserved=0;
        assert(!pn_page_bitmap_begin(&a.bitmap,2));
        pn_epub_app_t app={&a};pn_cache_pin(&a.bitmap.owner);
        assert(pn_epub_app_trim_bitmap(&app)==PN_BUSY && a.bitmap.frame.pixels);
        pn_cache_unpin(&a.bitmap.owner);
        assert(!pn_epub_app_trim_bitmap(&app) && a.bitmap.enabled && !a.bitmap.frame.pixels);
        pn_page_bitmap_close(&a.bitmap);assert(!pool.used && !pool.live);
    }
}
int main(void){
    pressure_matrix();
    app_t recent_app={.recent_recorded=true,.confirmed_basis=10};
    recent_schedule(&recent_app,1,false,10);assert(recent_app.recent_due==15010);
    recent_app.recent_section=1;recent_schedule(&recent_app,1,false,22);assert(recent_app.recent_due==15022);
    recent_schedule(&recent_app,2,true,42);assert(recent_app.recent_due==1542);
    recent_app.recent_reason=REC_RETRY;recent_schedule(&recent_app,3,false,55);assert(recent_app.recent_due==1542);
    recent_app.recent_pending=false;recent_schedule(&recent_app,3,false,UINT64_MAX-1);assert(recent_app.recent_due==UINT64_MAX);
    pn_pool_t p;assert(!pn_pool_init(&p,3833u*1024u,NULL,NULL,NULL));pn_pool_product_budget(&p);
    gray_cache_t g={0};gray_register(&g,&p);
    for(unsigned i=0;i<GRAY_SLOTS;i++){
        g.page[i].strips[0]=pn_alloc(&p,1024+i);assert(g.page[i].strips[0]);
        g.page[i].strip_count=1;g.page[i].size=1024+i;g.page[i].charged=pn_alloc_size(g.page[i].strips[0]);g.page[i].age=3-i;
    }
    g.capture=&g.page[2];g.loading=&g.page[1];g.writing=&g.page[0];
    assert(!gray_victim(&g,true));g.loading=NULL;
    pn_cache_pin(&g.page[1].owner);assert(!gray_victim(&g,true));pn_cache_unpin(&g.page[1].owner);
    assert(gray_victim(&g,true)==&g.page[1]);g.writing=NULL;
    assert(pn_cache_reclaim(&p,pn_pool_available(&p)+1)==1025+pn_alloc_overhead());
    assert(!g.page[1].strip_count && g.page[0].strip_count && g.page[2].strip_count);
    // 验证 OOM 图片重试清理会解除 writing/loading 借用并彻底回收全部灰阶分条。
    // Verify image OOM retry cleanup unpins writing/loading slots and reclaims all striped gray buffers.
    g.capture=NULL;
    g.writing=&g.page[0];pn_cache_pin(&g.page[0].owner);
    g.loading=&g.page[2];pn_cache_pin(&g.page[2].owner);
    app_t retry_app={.pool=&p,.gray=&g,.font_source=pn_font_reading_source()};
    release_image_retry_caches(&retry_app);
    assert(!g.writing && !g.loading && !g.page[0].strip_count && !g.page[2].strip_count);
    // 重试暂停正文/界面字体后，热恢复源校对仍能核验原字体来源而非误报 PN_BUSY。
    // After image-retry suspends body/UI faces, warm-resume source verification still validates font sources instead of returning PN_BUSY.
    assert(verify_suspended_font_source(&p,&retry_app.font_source)==PN_OK);
    pn_text_source_t ui_src=pn_font_builtin_source();
    assert(verify_suspended_font_source(&p,&ui_src)==PN_OK);
    pn_text_source_t bad_src={.ctx=&p,.read_at=ui_src.read_at};
    assert(verify_suspended_font_source(&p,&bad_src)==PN_UNSUPPORTED);
    for(unsigned i=0;i<GRAY_SLOTS;i++){gray_drop(&g.page[i]);pn_cache_detach(&g.page[i].owner);}
    app_t a={.pool=&p};
    pn_cache_attach(&p,&a.back_owner,PN_CACHE_GRAY,&a,back_bytes,back_drop);
    a.back_owner.trim=back_trim;a.back_owner.policy=PN_CACHE_EVICT_PURE;
    for(unsigned i=1;i<=3;i++){
        back_page_t *b=pn_alloc(&p,sizeof *b+i);assert(b);b->next=a.back;b->width=(int)i;a.back=b;
    }
    pn_cache_scope_t scope=pn_cache_scope_enter(&p);
    assert(!back_trim(&a,1) && pn_cache_scope_leave(&p,scope));
    for(unsigned i=1;i<=3;i++){
        assert(pn_cache_reclaim(&p,pn_pool_available(&p)+1)==sizeof(back_page_t)+i+pn_alloc_overhead());
        assert(i==3?!a.back:a.back->width==3);
    }
    pn_cache_detach(&a.back_owner);assert(!p.used && !p.live && !p.caches);
}
