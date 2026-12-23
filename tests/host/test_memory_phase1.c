/* SPDX-License-Identifier: Apache-2.0
 * 同步作用域与最终拒因。/ Synchronous scopes and final denial accounting. */
#include "../../components/pn_reader/pn_first_paint.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

static size_t charged(void *ctx){return pn_alloc_size(*(void **)ctx);}
static void evict(void *ctx){void **data=ctx;pn_free(*data);*data=NULL;}
static void attach(pn_pool_t *p,pn_cache_owner_t *o,void **data){
    *data=pn_alloc(p,100);assert(*data);
    pn_cache_attach(p,o,PN_CACHE_GLYPH,data,charged,evict);
}
static void scopes(void){
    pn_pool_t p,other;assert(!pn_pool_init(&p,65536,NULL,NULL,NULL) && !pn_pool_init(&other,1234,NULL,NULL,NULL));
    pn_cache_owner_t a={0},b={0},c={0},d={0};void *x,*y,*z,*w;
    pn_cache_scope_t empty=pn_cache_scope_enter(&p);
    assert(empty.pool==&p && p.protect_depth==1 && !p.caches);
    p.next_attach_gen=UINT32_MAX;
    attach(&p,&a,&x);attach(&p,&b,&y);attach(&p,&c,&z);
    assert(a.attach_gen>UINT32_MAX && !pn_cache_owner_protected(&p,&a) && a.next==&b && b.next==&c);
    pn_cache_scope_t all=pn_cache_scope_enter(&p);
    assert(!pn_cache_scope_leave(&p,empty) && !pn_cache_scope_leave(&other,all));
    assert(!pn_cache_reclaimable(&p,~0u) && !pn_cache_reclaim(&p,SIZE_MAX));
    pn_cache_detach(&b);evict(&y);pn_cache_detach(&a);evict(&x);
    attach(&p,&b,&y);assert(p.caches==&c && !pn_cache_owner_protected(&p,&b));
    size_t reserve=p.cache_reserve;
    pn_first_scope_t inner=pn_first_scope_enter(&p,16384);
    assert(pn_cache_owner_protected(&p,&b) && p.speculative && p.cache_reserve==16384);
    attach(&p,&d,&w);pn_cache_pin(&d);
    pn_first_scope_leave(&p,inner);
    assert(p.cache_reserve==reserve && !p.speculative && d.pins==1 && p.protect_depth==2);
    assert(pn_cache_reclaim(&p,SIZE_MAX)>0 && !y && w && z);
    assert(pn_cache_scope_leave(&p,all) && !pn_cache_scope_leave(&p,all));
    pn_cache_scope_t again=pn_cache_scope_enter(&p);
    assert(!pn_cache_scope_leave(&p,all) && pn_cache_scope_leave(&p,again));
    assert(pn_cache_scope_leave(&p,empty) && !p.protect_depth);
    assert(pn_cache_reclaim(&p,SIZE_MAX)>0 && !z && w);
    pn_cache_unpin(&d);assert(pn_cache_reclaim(&p,SIZE_MAX)>0 && !w);
    pn_cache_detach(&c);pn_cache_detach(&b);pn_cache_detach(&d);
    p.next_attach_gen=UINT64_MAX;
    pn_cache_attach(&p,&a,PN_CACHE_GLYPH,&x,charged,evict);
    assert(!a.pool && !p.caches && !p.live && !p.used && p.next_attach_gen==UINT64_MAX);
}
static void *fail(void *ctx,size_t bytes){(void)bytes;(*(unsigned *)ctx)++;return NULL;}
static void release(void *ctx,void *ptr){(void)ctx;free(ptr);}
static void denials(void){
    pn_pool_t p;unsigned calls=0;assert(!pn_pool_init(&p,8192,fail,release,&calls));
    pn_denials_t *d=&p.denials;
    assert(!pn_cache_allow(&p,PN_CACHE_GRAY,1) && d->denied_probe==1 && !d->denied_class_cap);
    assert(!pn_cache_alloc(&p,PN_CACHE_GRAY,PN_MEM_IMAGE,1));
    p.cache_limit=1;assert(!pn_cache_alloc(&p,PN_CACHE_GLYPH,PN_MEM_FONT,1));p.cache_limit=8192;
    assert(!pn_alloc_optional(&p,PN_MEM_UI,8192));
    assert(!pn_alloc(&p,SIZE_MAX));p.fail_at=p.attempts+1;
    assert(!pn_alloc(&p,1) && !calls);
    assert(!pn_alloc(&p,2) && calls==2 && p.denied_bytes==2);
    assert(d->denied_probe==1 && d->denied_injected==1 && d->denied_invalid==1 &&
           d->denied_class_cap==1 && d->denied_shared==1 && d->denied_pool==1 && d->denied_backing==1);
    pn_cache_speculate(&p,true);p.cache_caps[PN_CACHE_NEIGHBOR]=0;
    assert(!pn_cache_alloc(&p,PN_CACHE_GLYPH,PN_MEM_FONT,1) && d->denied_class_cap==2 && d->denied_probe==1);
    pn_cache_speculate(&p,false);assert(!p.used && !p.live && !p.speculative);
}
int main(void){scopes();denials();puts("Cache registration generations, LIFO, pin lifetime and final denials passed");return 0;}
