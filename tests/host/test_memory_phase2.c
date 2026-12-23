/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_receive.h"
#include "pn_scene.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#define K 1024u
typedef struct {
    size_t left,read,probes; ///< 剩余、已读、单字节探测 / Remaining, bytes read and probes
    bool cancel; ///< 模拟取消 / Inject cancellation
} source_t;
static pn_status_t source(void *ctx,uint8_t *data,size_t cap,size_t *n){
    source_t *s=ctx;
    if(s->cancel)return PN_CANCELLED;
    if(cap==1)s->probes++;
    *n=s->left<cap?s->left:cap;
    for(size_t i=0;i<*n;i++)data[i]=(uint8_t)(s->read++);
    s->left-=*n;
    return PN_OK;
}
static void receive_case(int64_t cl,size_t length,size_t max,pn_status_t expected){
    pn_pool_t p;assert(!pn_pool_init(&p,2*K*K,NULL,NULL,NULL));
    source_t src={.left=length};uint8_t *buf=NULL;size_t n=0;
    assert(pn_receive(&p,cl,max,source,&src,&buf,&n)==expected);
    if(expected==PN_OK){
        assert(n==length && !buf[n]);
        for(size_t i=0;i<n;i++)assert(buf[i]==(uint8_t)i);
        if(cl>=0)assert(p.peak==n+1+pn_alloc_overhead() && p.attempts==1);
        if(cl<0 && length==max)assert(src.probes && p.peak==max+max/2+2*(1+pn_alloc_overhead()));
    }else assert(!buf && !n);
    if(cl<0 && length>max)assert(src.read==max+1);
    pn_free(buf);assert(!p.used && !p.live);
}
static void images(void){
    pn_pool_t pool;pn_pool_init(&pool,1024*K,NULL,NULL,NULL);
    pn_raw_t page[2]={0},detail={pn_alloc(&pool,700*K),700*K,1,2};
    assert(detail.data && !pn_alloc(&pool,400*K));
    pn_raw_clear(&detail);
    uint8_t *raw=pn_alloc(&pool,512*K+1);
    assert(raw && pn_raw_store(page,2,1024*K,(pn_raw_t){raw,512*K,5,0}));
    assert(!pn_raw_take(page,4,0,512*K) && !pn_raw_take(page,5,1,512*K));
    uint8_t *second=pn_alloc(&pool,400*K);
    assert(second && !pn_raw_store(page,2,912*K,(pn_raw_t){second,400*K,5,1}));
    pn_free(second);
    detail=(pn_raw_t){pn_raw_take(page,5,0,512*K),512*K,9,3};
    uint8_t *install=pn_raw_take(&detail,9,3,512*K);
    assert(install==raw);install[0]=47;
    pn_raw_clear(page);pn_raw_clear(&detail);assert(install[0]==47 && pool.live==1);
    pn_free(install);assert(!pool.used && !pool.live);
    source_t cancel={.cancel=true};size_t n;
    assert(pn_receive(&pool,-1,1024*K,source,&cancel,&raw,&n)==PN_CANCELLED && !pool.used);
    source_t grow={.left=1024*K};assert(pn_receive(&pool,-1,1024*K,source,&grow,&raw,&n)==PN_NO_MEMORY && !pool.live);
}
static void lifecycle(void){
    pn_pool_t p,wrong;pn_pool_init(&p,5753*K,NULL,NULL,NULL);pn_pool_init(&wrong,5753*K,NULL,NULL,NULL);
    void *tiles=pn_alloc(&p,464*K),*ui=pn_alloc(&p,124*K);
    size_t base=pn_pool_available(&p);pn_scene_t scene={0};
    for(unsigned i=0;i<20;i++){
        pn_quota_t q={0},other={0};
        assert(pn_scene_grant(&p,&q,896*K,1024*K,4480*K));
        assert(q.bytes>=384*K+3*K*K+700*K);
        size_t left=pn_pool_available(&p);assert(left+q.bytes==base);
        assert(!pn_pool_grant(&p,1,&other) && !pn_alloc(&p,left));
        assert(!pn_alloc_optional(&p,PN_MEM_UI,left) && !pn_cache_allow(&p,PN_CACHE_GLYPH,left));
        pn_quota_t copy=q;assert(!pn_pool_return(&wrong,&q) && !pn_pool_return(&p,&copy));
        q.bytes--;assert(!pn_pool_return(&p,&q));q.bytes++;
        pn_scene_t b={.kind=PN_SCENE_MANAGEMENT,.settings=true,.quota=q.bytes,.face=true,.scope=true};
        for(unsigned rf=PN_RF_TIME;rf<=PN_RF_PROBE;rf++){
            b.radio=(pn_scene_rf_t)rf;b.probe=rf>=PN_RF_SCAN;b.frozen=rf==PN_RF_OTA;
            assert(pn_scene_commit(&scene,b,&p) && !pn_scene_font_idle(&scene));
        }
        for(unsigned kind=PN_SCENE_TRANSFER;kind<=PN_SCENE_USB_MSC;kind++){
            b=(pn_scene_t){.kind=(pn_scene_kind_t)kind,.quota=q.bytes,.tf_exclusive=true,.starting=true};
            assert(pn_scene_commit(&scene,b,&p));b.starting=false;b.stopping=b.retry=true;
            assert(pn_scene_commit(&scene,b,&p));b.hot=true;
            assert(!pn_scene_commit(&scene,b,&p) && !scene.hot);
            b=(pn_scene_t){.hub=true,.quota=q.bytes};
            assert(!pn_scene_commit(&scene,b,&p) && scene.retry);
            b.released=true;assert(pn_scene_commit(&scene,b,&p));
        }
        assert(pn_pool_return(&p,&q) && !pn_pool_return(&p,&q) && pn_pool_available(&p)==base);
        b=(pn_scene_t){.kind=PN_SCENE_READER,.opening=true,.preview=true};
        assert(pn_scene_commit(&scene,b,&p));b.index_gate=b.reader=true;
        assert(pn_scene_commit(&scene,b,&p));b.opening=b.index_gate=false;b.first_confirmed=true;
        b.locked=b.suspended=true;assert(pn_scene_commit(&scene,b,&p));
        b.reader=false;assert(!pn_scene_commit(&scene,b,&p) && scene.reader);
    }
    pn_free(tiles);pn_free(ui);assert(!p.used && !p.live && !p.reserved);
}
int main(void){
    size_t max=512*K;
    for(size_t n=max-1;n<=max+1;n++){
        receive_case((int64_t)n,n,max,n>max?PN_LIMIT:PN_OK);
        receive_case(-1,n,max,n>max?PN_LIMIT:PN_OK);
    }
    receive_case((int64_t)max,max-1,max,PN_IO);receive_case((int64_t)max,max,2*max,PN_OK);
    images();lifecycle();
    printf("known peak=%zu unknown peak=%zu quota cycles=20\n",max+1+pn_alloc_overhead(),max+max/2+2*(1+pn_alloc_overhead()));
}
