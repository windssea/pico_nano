// SPDX-License-Identifier: Apache-2.0
// 同源白盒测试：直接注入旧包和受控内存压力。/ White-box tests inject historical packets and controlled memory pressure.
#include "../../components/pn_reader/pn_epub_app.c"
#include <assert.h>
#include <stdlib.h>

static bool fail_display;
static uint8_t screen[684*1216/2],expected[sizeof screen];
static unsigned hits,stored,fallback,loads,preview;
static uint64_t tick(void *ctx){(void)ctx;static uint64_t t;return ++t;}
static void event(void *ctx,const pn_profile_event_t *e){
    (void)ctx;
    if(!strcmp(e->phase,"epub.gray.tf_4bpp"))hits++;
    if(!strcmp(e->phase,"epub.gray.stored"))stored++;
    if(!strcmp(e->phase,"epub.gray.read-fallback"))fallback++;
    if(!strcmp(e->phase,"epub.model-load"))loads++;
    if(!strcmp(e->phase,"epub.gray.preview"))preview++;
}
static pn_status_t show(void *ctx,const pn_frame_t *f,pn_refresh_t profile){
    (void)ctx;(void)profile;
    if(fail_display)return PN_IO;
    memcpy(screen,f->pixels,sizeof screen);return PN_OK;
}
static void nibble_test(void){
    static app_t a;
    int widths[]={1,3,683,684,1215};
    for(unsigned i=0;i<5;i++)for(int h=63;h<=65;h++)for(int x=1;x<=2;x++){
        int w=widths[i];
        pn_image_rect_t r={x,1,w,h};
        pn_frame_t f,v;
        assert(pn_frame_bind(&f,screen,sizeof screen,w+5,h+2));
        assert(pn_frame_bind(&v,expected,sizeof expected,w+5,h+2));
        memset(screen,0xcd,sizeof screen);memset(expected,0xaa,sizeof expected);
        gray_page_t p={.fmt=GRAY_FMT_4BPP,.row_bytes=gray_row_bytes(w,GRAY_FMT_4BPP),.head={.w=w,.h=h}};
        for(unsigned k=0;k*64<(unsigned)h;k++)p.strips[k]=malloc(gray_strip_bytes(&p,k));
        for(int yy=0;yy<h;yy++)for(int xx=0;xx<w;xx++)pn_frame_pixel(&f,x+xx,1+yy,(xx+3*yy)%16);
        gray_pack(&p,&f,r);gray_paint_4bpp(&v,r,&p);
        for(int yy=0;yy<h+2;yy++)for(int xx=0;xx<w+5;xx++)
            assert(pn_frame_get(&v,xx,yy)==(xx>=x && xx<x+w && yy>=1 && yy<=h?pn_frame_get(&f,xx,yy):10));
        if(w&1)for(int yy=0;yy<h;yy++)assert(!(gray_row_const(&p,yy)[w/2]&0xf0));
        for(unsigned k=0;k*64<(unsigned)h;k++)free(p.strips[k]);
        for(unsigned flag=2;flag<=4;flag+=2){
            a.style.comic=flag;a.style.comic_tone=0;
            pn_book_id_t b=gray_packed_key(&a,"a",&v,r);
            a.style.comic=0;a.style.comic_tone=flag;
            pn_book_id_t c=gray_packed_key(&a,"a",&v,r);assert(memcmp(&b,&c,sizeof b));
            v.width++;pn_book_id_t d=gray_packed_key(&a,"a",&v,r);assert(memcmp(&d,&c,sizeof c));v.width--;
        }
    }
}
static void failed_slot(void){
    static app_t a;
    pn_pool_t pool;pn_pool_init(&pool,5891448,NULL,NULL,NULL);pn_pool_product_budget(&pool);a.pool=&pool;
    gray_cache_t *g=gray_group(&a);assert(g);
    gray_page_t *p=&g->page[0];p->fmt=GRAY_FMT_4BPP;p->row_bytes=342;p->head.w=684;p->head.h=64;
    p->strips[0]=pn_cache_alloc(&pool,PN_CACHE_GRAY,PN_MEM_IMAGE,342*64);assert(p->strips[0]);
    p->strip_count=1;p->charged=pn_alloc_size(p->strips[0]);p->size=342*64;
    pn_tone_t tone={0};gray_bind(&a,p,&tone);assert(!tone.raw_strips && !g->capture);
    g->loading=p;pn_cache_pin(&p->owner);
    gray_end_load(g,false);gray_bind(&a,p,&tone);
    assert(!tone.raw_strips && !g->capture && !p->owner.pins && !p->strip_count && p->fmt==GRAY_FMT_NONE);
    gray_close(&a);assert(!pool.used && !pool.caches);
}
static void old_packet(app_t *a,unsigned slot,bool finish){
    cache_abort(a);gray_end_write(a,false);
    assert(resume_layout(a)==PN_OK && a->resume_key_valid);
    assert(pn_resume_bind(&a->resume,a->pool,a->media,&a->book_lease,&a->state,&a->state_lease,
        pn_page_index_tf_directory(),a->state_directory,&a->book,&a->resume_key,&a->style)==PN_OK);
    pn_resume_page_t p={.format=2,.pixels=44,.epub_events=a->confirmed_events,.epub_end_order=a->confirmed_end_order};
    assert(pn_epub_reader_visible(&a->reader,&p.epub)==PN_OK);
    pn_frame_t blank=a->frame;blank.pixels=screen;memset(screen,0x55,sizeof screen);
    assert(pn_resume_begin(&a->resume,slot,&p,&blank,slot?&a->bitmap.owner:NULL)==PN_OK);
    if(!finish)return;
    pn_status_t s;
    do{s=pn_resume_step(&a->resume);}while(s==PN_BUSY);
    assert(s==PN_OK && !pn_resume_pending(&a->resume));
    pn_resume_page_t loaded;
    memset(screen,0,sizeof screen);
    assert(pn_resume_load(&a->resume,slot,&p,&blank,&loaded,resume_verify,a)==PN_OK && screen[100]==0x55);
}
static void check_resume(const char *path,const char *font,const char *state,unsigned slot){
    pn_pool_t pool;pn_pool_init(&pool,5891448,NULL,NULL,NULL);pn_pool_product_budget(&pool);
    pn_epub_app_t app={0};assert(pn_epub_app_open(&app,&pool,path,font,state,44,0)==PN_OK);
    app_t *a=app.impl;
    assert(pn_epub_app_step(&app,PN_APP_OPEN,1,show,NULL)==PN_OK);
    if(!a->info.cbz){
        assert(a->epub.semantic_store);
        old_packet(a,slot,false);
        assert(pn_resume_pending(&a->resume) && a->bitmap.owner.pins==slot);
        fail_display=true;
        assert(pn_epub_app_toggle_comic(&app,2,show,NULL)==PN_IO);
        fail_display=false;
        assert(!pn_resume_pending(&a->resume) && !a->bitmap.owner.pins && !a->resume_good && !(a->style.comic&PN_COMIC_ON));
        assert(pn_epub_app_step(&app,PN_APP_OPEN,3,show,NULL)==PN_OK);
        old_packet(a,slot,false);
        assert(pn_epub_app_toggle_comic(&app,4,show,NULL)==PN_OK);
        assert(!pn_resume_pending(&a->resume) && !a->bitmap.owner.pins);
    }else assert(!a->epub.semantic_store && !loads);
    assert(pn_epub_app_step(&app,PN_APP_NEXT,5,show,NULL)==PN_OK);
    assert(!a->resume_dirty && !a->resume_next_dirty && !a->resume_good && !pn_epub_app_resume_checkpoint_pending(&app));
    assert(pn_epub_app_resume_cache_idle(&app)==PN_EMPTY);
    pn_epub_progress_t at;assert(pn_epub_app_progress(&app,&at)==PN_OK);
    memcpy(expected,screen,sizeof screen);
    old_packet(a,slot,true);
    assert(pn_epub_app_close(&app,6)==PN_OK && !pool.live);
    assert(pn_epub_app_open(&app,&pool,path,font,state,44,7)==PN_OK);
    assert(pn_epub_app_prepare_resume_unshown(&app)==PN_EMPTY);
    assert(pn_epub_app_step(&app,PN_APP_OPEN,8,show,NULL)==PN_OK);
    a=app.impl;
    assert(a->page.valid && a->page.image_count==1 && !a->resume_good && !a->resume_dirty);
    assert(!strcmp(at.location.path,a->visible.location.path) && at.location.position.element==a->visible.location.position.element);
    assert(!memcmp(expected+342*100,screen+342*100,342*1000));
    assert(pn_epub_app_suspend(&app,9)==PN_OK);
    assert(!pn_epub_app_resume_checkpoint_pending(&app) && pn_epub_app_resume_checkpoint_step(&app)==PN_EMPTY);
    for(unsigned i=0;i<1000 && pn_epub_app_bootstrap_checkpoint_pending(&app);i++)
        (void)pn_epub_app_bootstrap_checkpoint_step(&app);
    assert(!pn_epub_app_bootstrap_checkpoint_pending(&app));
    assert(pn_epub_app_close(&app,10)==PN_OK && !pool.live);
}
static void neighbor(const char *path,const char *font,bool complete){
    pn_pool_t pool;pn_pool_init(&pool,5891448,NULL,NULL,NULL);pn_pool_product_budget(&pool);
    pn_epub_app_t app={0};assert(pn_epub_app_open(&app,&pool,path,font,NULL,44,0)==PN_OK);
    assert(pn_epub_app_step(&app,PN_APP_OPEN,1,show,NULL)==PN_OK);
    app_t *a=app.impl;gray_cache_t *g=a->gray;
    assert(g && g->page[0].ready && g->page[0].fmt==GRAY_FMT_8BIT && g->page[0].dirty);
    for(unsigned i=0;i<1000 && !a->bitmap.pending;i++){
        assert(pn_epub_app_prefetch(&app)==PN_OK);
        assert(!g->writing && !g->extra.decoder.impl);
    }
    assert(a->bitmap.pending && g->candidate.path[0]);
    assert(gray_write_step(a) && g->writing);
    for(unsigned i=0;i<8;i++)assert(pn_epub_app_overlap(&app)==PN_OK);
    assert(g->written>0);
    if(complete){
        for(unsigned i=0;i<2000 && !a->bitmap.ready;i++)assert(pn_epub_app_prefetch(&app)==PN_OK);
        assert(a->bitmap.ready && g->candidate.opaque && g->candidate.decoded);
    }
    assert(pn_epub_app_step(&app,PN_APP_NEXT,2,show,NULL)==PN_OK);
    assert(g->page[1].ready && g->page[1].fmt==GRAY_FMT_4BPP && g->page[1].dirty);
    assert(!g->staged && !g->candidate.decoded);
    memcpy(expected,screen,sizeof screen);
    assert(pn_epub_app_step(&app,PN_APP_PREVIOUS,3,show,NULL)==PN_OK);
    assert(pn_epub_app_step(&app,PN_APP_NEXT,4,show,NULL)==PN_OK);
    assert(!memcmp(expected+342*100,screen+342*100,342*1000));
    assert(pn_epub_app_close(&app,5)==PN_OK && !pool.live && !pool.caches);
}
static void packed(const char *book,const char *font,int mode,size_t budget){
    pn_pool_t pool;pn_pool_init(&pool,budget,NULL,NULL,NULL);pn_pool_product_budget(&pool);
    assert(pool.cache_caps[PN_CACHE_GRAY]>=1024*1024);
    // 4 MiB 下另留一份活动工作集，确保覆盖错峰路径。/ Keep an active working set at 4 MiB to exercise deferred capture.
    void *working=budget==(4u<<20)?pn_alloc(&pool,1u<<20):NULL;
    pn_epub_app_t app={0};assert(pn_epub_app_open(&app,&pool,book,font,NULL,44,0)==PN_OK);
    app_t *a=app.impl;
    if(mode==0){
        fail_display=true;
        assert(pn_epub_app_step(&app,PN_APP_OPEN,1,show,NULL)==PN_IO);
        fail_display=false;
        assert(a->gray && !a->gray->staged);
        for(int i=0;i<3;i++)assert(!a->gray->page[i].dirty && !a->gray->page[i].ready);
    }
    assert(pn_epub_app_step(&app,PN_APP_OPEN,2,show,NULL)==PN_OK);
    gray_cache_t *g=a->gray;assert(g);
    gray_page_t *p=&g->page[0];
    assert(p->ready && p->fmt==GRAY_FMT_4BPP && p->row_bytes==(p->head.w+1)/2);
    printf("center=%u crc=%u\n",pn_frame_get(&a->frame,342,600),pn_crc32_update(0,screen+342*100,342*1000));
    if(mode==1)assert(hits==1 && !p->dirty);
    if(mode==2)assert(fallback==1 && !hits);
    if(mode==7)assert(!hits && !fallback);
    if(mode==0){
        for(unsigned i=0;i<3;i++){
            assert(gray_write_step(a) && g->writing==p && p->owner.pins);
            for(unsigned j=0;j<i;j++)assert(gray_write_step(a));
            gray_end_write(a,true);
            assert(!g->writing && !p->owner.pins && p->dirty==(i<2));
        }
        p->dirty=true;assert(gray_write_step(a));gray_end_write(a,false);assert(!p->dirty && !p->owner.pins);
        p->dirty=true;
        while(gray_write_step(a)){}
        assert(stored==1 && !p->owner.pins);
        uint8_t *raw=NULL;unsigned w,h;
        assert(pn_epub_app_comic_preview(&app,&raw,&w,&h)==PN_OK && raw && !preview);pn_free(raw);
        p->dirty=true;assert(gray_write_step(a));
        assert(pn_epub_app_media_lost(&app)==PN_OK && !p->owner.pins && !p->dirty && !g->writing);
    }
    pn_free(working);assert(pn_epub_app_close(&app,3)==PN_OK && !pool.live && !pool.caches);
}
int main(int argc,char **argv){
    assert(argc==6);pn_profile_port(tick,event,NULL);
    nibble_test();failed_slot();
    int mode=atoi(argv[4]);
    if(mode==7)packed(argv[1],argv[2],mode,strtoul(argv[5],NULL,10));
    else if(mode>=5)neighbor(argv[1],argv[2],mode==6);
    else if(mode>=3)check_resume(argv[1],argv[2],argv[3],mode-3);
    else packed(argv[1],argv[2],mode,strtoul(argv[5],NULL,10));
    return 0;
}
