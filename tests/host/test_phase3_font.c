/* SPDX-License-Identifier: Apache-2.0
 * 直接核对私有固定槽与双向链。/ Inspect the actual private fixed slots and links. */
#include "../../components/pn_font/pn_font.c"
#include <assert.h>
#include <stdlib.h>
int main(void){
    pn_pool_t p;assert(!pn_pool_init(&p,3833u*1024u,NULL,NULL,NULL));pn_pool_product_budget(&p);
    pn_font_t f={0};pn_text_source_t src=pn_font_builtin_source();assert(!pn_font_open(&f,&p,&src,44));
    uint8_t px[5000]={0};pn_frame_t frame;assert(pn_frame_bind(&frame,px,sizeof px,100,100));
    int32_t adv;assert(!pn_font_advance(&f,'A',&adv));
    assert(pn_font_advance(&f,0x10ffff,&adv)==PN_EMPTY);
    engine_t *e=f.impl;adv_t *table=e->adv;size_t width_bytes=e->adv_slots*sizeof *table;
    adv_t *copy=malloc(width_bytes);assert(copy);
    const char letters[]=" ABCA";
    for(unsigned i=0;letters[i];i++)assert(!pn_font_draw(&f,&frame,letters[i],0,60,PN_FONT_GRAY));
    memcpy(copy,table,width_bytes);
    assert(e->cache.policy==PN_CACHE_EVICT_PURE && e->oldest && e->bmp[e->oldest-1]->cp==' ');
    unsigned newest=e->newest;bmp_t *saved=e->bmp[newest-1];
    pn_cache_scope_t scope=pn_cache_scope_enter(&p);
    assert(!e->cache.trim(e,1) && pn_cache_scope_leave(&p,scope));
    for(unsigned i=0;i<3;i++){
        unsigned index=e->oldest-1;bmp_t *old=e->bmp[index];
        assert(old->cp==(uint32_t)" BC"[i]);
        size_t bytes=pn_alloc_size(old),used=p.used,bmp=e->bmp_bytes,cache=e->cache_bytes;
        assert(pn_cache_reclaim(&p,pn_pool_available(&p)+1)==bytes);
        assert(!e->bmp[index] && e->bmp[newest-1]==saved && e->newest==newest);
        assert(p.used==used-bytes && e->bmp_bytes==bmp-bytes && e->cache_bytes==cache-bytes);
        assert(e->adv==table && !memcmp(table,copy,width_bytes));
    }
    free(copy);pn_font_close(&f);assert(!p.used && !p.live && !p.caches);
}
