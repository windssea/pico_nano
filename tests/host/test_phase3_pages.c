/* SPDX-License-Identifier: Apache-2.0
 * 使用产品的页结构与实际回调。/ Use product page layouts and actual callbacks. */
#include "../../components/pn_reader/pn_epub_app.c"
#include <assert.h>
int main(void){
    pn_pool_t p;assert(!pn_pool_init(&p,3833u*1024u,NULL,NULL,NULL));pn_pool_product_budget(&p);
    gray_cache_t g={0};gray_register(&g,&p);
    for(unsigned i=0;i<GRAY_SLOTS;i++){
        g.page[i].pixels=pn_alloc(&p,1024+i);g.page[i].size=1024+i;g.page[i].age=3-i;
    }
    g.capture=&g.page[2];g.loading=&g.page[1];g.writing=&g.page[0];
    assert(!gray_victim(&g,true));g.loading=NULL;
    pn_cache_pin(&g.page[1].owner);assert(!gray_victim(&g,true));pn_cache_unpin(&g.page[1].owner);
    assert(gray_victim(&g,true)==&g.page[1]);g.writing=NULL;
    assert(pn_cache_reclaim(&p,pn_pool_available(&p)+1)==1025+pn_alloc_overhead());
    assert(!g.page[1].pixels && g.page[0].pixels && g.page[2].pixels);
    g.capture=NULL;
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
