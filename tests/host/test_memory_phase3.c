/* SPDX-License-Identifier: Apache-2.0
 * 产品准入、释放、源块与帧租约。/ Product admission, eviction, source blocks and frame leases. */
#define _POSIX_C_SOURCE 200809L
#include "pn_focus.h"
#include "pn_hot_session.h"
#include "pn_identity.h"
#include "pn_menu_cache.h"
#include "pn_page_bitmap.h"
#include "pn_text_file.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    pn_cache_owner_t owner; ///< 注册节点 / Registration
    void *data; ///< 单个测试块 / Test block
    int calls; ///< 裁剪次数 / Trim count
    bool stalled; ///< 假报告释放 / Simulated false progress
} sample_t;
static size_t bytes(void *ctx){return pn_alloc_size(((sample_t *)ctx)->data);}
static void drop(void *ctx){sample_t *s=ctx;pn_free(s->data);s->data=NULL;}
static size_t trim(void *ctx,size_t n){
    sample_t *s=ctx;size_t old=bytes(ctx);
    if(n){
        s->calls++;
        pn_pool_t *p=s->owner.pool;pn_cache_owner_t fake={0};
        assert(!pn_cache_ensure_foreground(p,PN_CACHE_MENU,1) && !pn_cache_reclaim(p,SIZE_MAX));
        pn_cache_detach(&s->owner);pn_cache_attach(p,&fake,PN_CACHE_SOURCE,s,bytes,drop);
        assert(s->owner.pool==p && !fake.pool);
        if(!s->stalled)drop(s);
    }
    return old;
}
static void attach(pn_pool_t *p,sample_t *s,pn_cache_class_t k,size_t n){
    s->data=pn_alloc(p,n);assert(s->data);
    pn_cache_attach(p,&s->owner,k,s,bytes,drop);
    s->owner.policy=PN_CACHE_EVICT_PURE;s->owner.trim=trim;
}
static void discard(void *ctx){++*(int *)ctx;}
static void cancel_next(void *ctx){
    sample_t *s=ctx;
    pn_cache_owner_t *next=s->owner.next;assert(next);
    drop(next->ctx);pn_cache_detach(next);drop(s);
}
static void control(void){
    pn_pool_t p;assert(!pn_pool_init(&p,8192,NULL,NULL,NULL));
    sample_t first={0},middle={0},last={0};
    attach(&p,&first,PN_CACHE_SOURCE,512);attach(&p,&middle,PN_CACHE_SOURCE,512);
    attach(&p,&last,PN_CACHE_SOURCE,512);
    first.owner.drop=cancel_next;first.owner.policy=PN_CACHE_CONTROL_ONLY;
    size_t before=p.used;
    assert(pn_cache_reclaim(&p,SIZE_MAX)==before && !p.used && !p.live);
    assert(!middle.owner.pool && first.owner.next==&last.owner && !last.data);
    pn_cache_detach(&last.owner);pn_cache_detach(&first.owner);
}
static void admission(void){
    pn_pool_t p;assert(!pn_pool_init(&p,6144u*1024u,NULL,NULL,NULL));pn_pool_product_budget(&p);
    sample_t gray={0},src={0},ordinary={0};
    attach(&p,&gray,PN_CACHE_GRAY,1000);attach(&p,&src,PN_CACHE_SOURCE,4096);
    attach(&p,&ordinary,PN_CACHE_MENU,4096);ordinary.owner.policy=PN_CACHE_NORMAL;
    p.cache_limit=2048u*1024u+bytes(&src)+bytes(&ordinary);
    size_t attempts=p.attempts,used=p.used;
    assert(!pn_cache_allow(&p,PN_CACHE_GLYPH,1) && !pn_cache_alloc(&p,PN_CACHE_GLYPH,PN_MEM_FONT,1));
    assert(!pn_cache_ensure_foreground(&p,PN_CACHE_COUNT,1) && !pn_cache_ensure_foreground(&p,PN_CACHE_MENU,0));
    assert(!pn_cache_ensure_foreground(&p,PN_CACHE_MENU,SIZE_MAX));
    assert(!pn_cache_ensure_foreground(&p,PN_CACHE_MENU,p.cache_caps[PN_CACHE_MENU]-pn_alloc_overhead()));
    p.fail_at=attempts+1;assert(!pn_cache_ensure_foreground(&p,PN_CACHE_GLYPH,1));p.fail_at=0;
    p.foreground_disabled=true;assert(!pn_cache_ensure_foreground(&p,PN_CACHE_GLYPH,1));p.foreground_disabled=false;
    pn_cache_speculate(&p,true);assert(!pn_cache_ensure_foreground(&p,PN_CACHE_GLYPH,1));pn_cache_speculate(&p,false);
    pn_cache_scope_t scope=pn_cache_scope_enter(&p);
    assert(!pn_cache_ensure_foreground(&p,PN_CACHE_GLYPH,1) && pn_cache_scope_leave(&p,scope));
    assert(p.used==used && !src.calls && !gray.calls && p.attempts==attempts);
    src.stalled=true;assert(!pn_cache_ensure_foreground(&p,PN_CACHE_GLYPH,1) && src.calls==1);
    src.stalled=false;assert(pn_cache_ensure_foreground(&p,PN_CACHE_GLYPH,1) && src.calls==2);
    assert(!gray.calls && gray.data && ordinary.data && !src.data && pn_cache_allow(&p,PN_CACHE_GLYPH,1));
    // 验证纯缓存回收只裁剪 PN_CACHE_EVICT_PURE，绝不触碰普通或仅控制层回调。
    // Verify pure-cache reclaim touches only PN_CACHE_EVICT_PURE and never invokes ordinary or controller-only owners.
    sample_t ctrl={0};attach(&p,&ctrl,PN_CACHE_BITMAP,2048);ctrl.owner.policy=PN_CACHE_CONTROL_ONLY;
    size_t freed_pure=pn_cache_reclaim_pure(&p,SIZE_MAX);
    assert(freed_pure==1000+pn_alloc_overhead() && !gray.data && ordinary.data && ctrl.data);
    pn_cache_detach(&ctrl.owner);drop(&ctrl);
    pn_cache_detach(&gray.owner);pn_cache_detach(&src.owner);pn_cache_detach(&ordinary.owner);drop(&gray);drop(&ordinary);
    pn_page_bitmap_t b={0};pn_page_bitmap_init(&b,&p);int calls=0;
    b.frame.pixels=pn_alloc(&p,PN_LEASE_BYTES);b.pending=&calls;b.discard_pending=discard;
    p.limit=p.used+32;assert(!pn_alloc(&p,1000) && !calls && b.pending);
    assert(!pn_cache_ensure_foreground(&p,PN_CACHE_MENU,1000) && !calls);
    assert(pn_cache_reclaim(&p,SIZE_MAX) && calls==1);pn_cache_detach(&b.owner);
    assert(!p.used && !p.caches && !p.live);
}
static void sources(unsigned block){
    char path[]="/tmp/pn-phase3-XXXXXX";int fd=mkstemp(path);assert(fd>=0);
    assert(!ftruncate(fd,32768) && !close(fd));
    pn_pool_t p;assert(!pn_pool_init(&p,6144u*1024u,NULL,NULL,NULL));
    pn_media_t media;pn_media_init(&media);assert(!pn_media_attach(&media,1));pn_media_lease_t lease;
    assert(!pn_media_acquire(&media,PN_MEDIA_READ,&lease));
    pn_text_file_t file={0};pn_text_source_t s={0};assert(!pn_text_file_open(&file,&media,&lease,path,&s));
    assert(!(block==1024?pn_text_file_cache_font(&s,&p):pn_text_file_cache_bind(&s,&p)));
    uint8_t out;size_t n;
    for(unsigned i=0;i<4;i++)assert(!s.read_at(s.ctx,(i%3)*8192,&out,1,&n) && n==1);
    size_t used=p.used,reads=file.io_reads;
    assert(pn_cache_reclaim(&p,pn_pool_available(&p)+1)==block+pn_alloc_overhead());
    assert(p.cache_stats[PN_CACHE_SOURCE].bytes==p.used && p.used==used-block-pn_alloc_overhead());
    assert(!s.read_at(s.ctx,0,&out,1,&n) && file.io_reads==reads);
    assert(!s.read_at(s.ctx,8192,&out,1,&n) && file.io_reads==reads+1);
    assert(!pn_text_file_close(&file) && !p.live && !p.used && !pn_media_release(&media,&lease) && !unlink(path));
}
static void frames(unsigned count){
    pn_pool_t p;assert(!pn_pool_init(&p,3833u*1024u,NULL,NULL,NULL));pn_pool_product_budget(&p);
    pn_frame_bank_t b={.count=count};
    pn_frame_lease_t a={0},other={0};pn_frame_t f,g;
    for(int i=0;i<20;i++){
        assert(pn_frame_acquire(&b,&p,342,&a) && pn_frame_write(&a,&f) && a.borrowed==(count>0));
        pn_frame_clear(&f,15);const uint8_t *frozen=pn_frame_seal(&a);
        assert(frozen && !pn_frame_write(&a,&g));
        if(!i)assert(!pn_frame_drain(&b));
        a.generation--;assert(!pn_frame_release(&a));a.generation++;
        pn_frame_lease_t copy=a;assert(!pn_frame_release(&copy));
        pn_focus_item_t item={1,50,50,100,100};
        assert(pn_focus_compose(&b,&p,&f,&item,&other,&g) && other.borrowed==(count>1));
        assert(frozen!=g.pixels && memcmp(frozen,g.pixels,PN_LEASE_BYTES));
        for(size_t j=0;j<PN_LEASE_BYTES;j++)assert(frozen[j]==255);
        assert(pn_frame_release(&other) && pn_frame_release(&a) && !pn_frame_release(&a));
    }
    assert(!b.corrupt && pn_frame_drain(&b) && !p.used);
    printf("slots=%u success=%zu/%zu reused=%zu peak=%zu corrupt=%zu clear=%zu\n",count,b.success,b.requests,b.reused,p.peak,b.corrupt,p.used);
    for(unsigned i=0;i<2;i++){
        assert(pn_frame_acquire(&b,&p,608,&a) && pn_frame_write(&a,&f) && f.width==1216 && f.height==684);
        if(i)f.pixels[-1]^=1;else f.pixels[PN_LEASE_BYTES]^=1;
        assert(!pn_frame_release(&a) && b.corrupt==i+1);
    }
    // 首次合成分配失败也不能写源帧。/ A failed initial composition must not write the source.
    uint8_t *pixels=pn_alloc(&p,PN_LEASE_BYTES);assert(pixels);memset(pixels,0xab,PN_LEASE_BYTES);
    assert(pn_frame_bind(&f,pixels,PN_LEASE_BYTES,684,1216));
    pn_focus_item_t item={1,40,40,100,100};p.fail_at=p.attempts+1;
    assert(!pn_focus_compose(&b,&p,&f,&item,&a,&g) && !a.bank);
    for(size_t i=0;i<PN_LEASE_BYTES;i++)assert(pixels[i]==0xab);
    pn_free(pixels);p.fail_at=0;
    b.serial=UINT64_MAX;assert(!pn_frame_acquire(&b,&p,342,&a));
    void *planes[5];for(unsigned i=0;i<5;i++){planes[i]=pn_alloc_tagged(&p,PN_MEM_FRAME,PN_LEASE_BYTES);assert(planes[i]);}
    for(unsigned i=0;i<5;i++)pn_free(planes[i]);
    assert(!p.live && !p.used);
}
static void hot_prepare(pn_pool_t *p){
    char state[]="/tmp/pn-trip-XXXXXX";assert(mkdtemp(state));
    pn_catalog_item_t item={.format=PN_BOOK_TXT,.identified=true};
    assert(snprintf(item.path,sizeof item.path,"%s/a.txt",state)>0);
    FILE *out=fopen(item.path,"wb");assert(out);
    for(unsigned i=0;i<200;i++)assert(fprintf(out,"PicoNano reading sample %u.\n",i)>0);
    assert(!fclose(out));
    pn_media_t media;pn_media_init(&media);assert(!pn_media_attach(&media,1));
    pn_media_lease_t lease;assert(!pn_media_acquire(&media,PN_MEDIA_READ,&lease));
    assert(!pn_identity_file(&media,&lease,item.path,PN_TEXT_FILE_MAX_BYTES,&item.expected));
    assert(!pn_media_release(&media,&lease));
    pn_hot_session_t h={0};pn_quota_t q={0};
    assert(pn_pool_grant(p,pn_pool_available(p)-PN_HOT_PREPARE_HEADROOM+1,&q));
    assert(pn_hot_session_prepare(&h,p,&media,&item,NULL,state,32,1,0,1)==PN_EMPTY);
    assert(pn_pool_return(p,&q));
    assert(!pn_hot_session_prepare(&h,p,&media,&item,NULL,state,32,1,1,2) && h.prepared);
    assert(pn_pool_available(p)>=PN_HOT_HEADROOM && !pn_hot_session_drop(&h));
    assert(!p->used && !p->live && !pn_media_active(&media));
    assert(!unlink(item.path) && !rmdir(state));
}
static void matrix(void){
    const size_t budgets[]={3833*1024,4095*1024,4096*1024-1,4096*1024,4096*1024+1,4097*1024,4128*1024,4608*1024,5753*1024,6144*1024};
    for(size_t i=0;i<sizeof budgets/sizeof *budgets;i++){
        pn_pool_t p;assert(!pn_pool_init(&p,budgets[i],NULL,NULL,NULL));pn_pool_product_budget(&p);
        assert(p.limit==budgets[i] && pn_pool_ui_room(&p) && pn_pool_available(&p)>=PN_HOT_PREPARE_HEADROOM);
        assert(pn_cache_allow(&p,PN_CACHE_GRAY,684*1216) && pn_cache_allow(&p,PN_CACHE_BITMAP,PN_LEASE_BYTES));
        printf("budget=%zu shared=%zu gray=%zu menu=%zu\n",p.limit,p.cache_limit,p.cache_caps[PN_CACHE_GRAY],p.cache_caps[PN_CACHE_MENU]);
        hot_prepare(&p);
        pn_menu_cache_t menu={0};assert(!pn_menu_cache_init(&menu,&p));
        for(unsigned j=1;j<=3;j++){
            assert(pn_menu_cache_begin(&menu,j,0,NULL,NULL));pn_menu_cache_commit(&menu,j,0);
        }
        size_t one=PN_LEASE_BYTES+pn_alloc_overhead();assert(pn_menu_cache_bytes(&menu)==2*one);
        assert(pn_cache_reclaim(&p,pn_pool_available(&p)+1)==one && pn_menu_cache_bytes(&menu)==one);
        bool hit=false;assert(pn_menu_cache_begin(&menu,3,0,&hit,NULL) && hit);pn_menu_cache_abort(&menu);
        p.cache_caps[PN_CACHE_MENU]=one;
        assert(pn_menu_cache_begin(&menu,4,0,&hit,NULL) && !hit);
        pn_menu_cache_commit(&menu,4,0);assert(pn_menu_cache_bytes(&menu)==one);
        pn_menu_cache_drop(&menu);p.cache_caps[PN_CACHE_MENU]=0;
        assert(!pn_menu_cache_begin(&menu,5,0,NULL,NULL));
        pn_menu_cache_close(&menu);assert(!p.live && !p.used && !p.caches);
    }
}
int main(void){
    control();admission();sources(4096);sources(1024);matrix();
    for(unsigned i=0;i<=2;i++)frames(i);
}
