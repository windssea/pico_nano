/* SPDX-License-Identifier: Apache-2.0
 * 固定槽和临时块都在同一应用池中。/ Fixed and temporary frames share the application pool. */
#include "pn_frame_lease.h"
#include <string.h>
#define GUARD sizeof(uint64_t)
static bool intact(const pn_frame_slot_t *s){
    uint64_t end=~s->generation;
    return !memcmp(s->base,&s->generation,GUARD) && !memcmp(s->base+GUARD+PN_LEASE_BYTES,&end,GUARD);
}
static pn_frame_slot_t *lookup(pn_frame_lease_t *l){
    if(!l || !l->bank || l->index>=4 || l->bytes!=PN_LEASE_BYTES ||
       l->borrowed!=(l->index<l->bank->count))return NULL;
    pn_frame_slot_t *s=&l->bank->slots[l->index];
    return s->holder==l && s->generation==l->generation && s->stride==l->stride?s:NULL;
}
bool pn_frame_acquire(pn_frame_bank_t *b,pn_pool_t *p,size_t stride,pn_frame_lease_t *l){
    if(!b || !p || b->count>2 || !l || l->bank || (stride!=342 && stride!=608) || b->serial==UINT64_MAX)return false;
    if(b->pool && b->pool!=p)return false;
    b->pool=p;b->requests++;
    unsigned i=0;
    while(i<4 && b->slots[i].holder)i++;
    if(i==4)return false;
    pn_frame_slot_t *s=&b->slots[i];
    if(s->base && !intact(s)){
        b->corrupt++;pn_free(s->base);*s=(pn_frame_slot_t){0};return false;
    }
    if(s->base)b->reused++;
    else s->base=pn_alloc_tagged(p,PN_MEM_FRAME,PN_LEASE_BYTES+2*GUARD);
    if(!s->base)return false;
    s->holder=l;s->generation=++b->serial;s->stride=stride;s->sealed=false;
    uint64_t end=~s->generation;
    memcpy(s->base,&s->generation,GUARD);memcpy(s->base+GUARD+PN_LEASE_BYTES,&end,GUARD);
    *l=(pn_frame_lease_t){b,s->generation,i,PN_LEASE_BYTES,stride,i<b->count};
    b->success++;return true;
}
bool pn_frame_write(pn_frame_lease_t *l,pn_frame_t *frame){
    pn_frame_slot_t *s=lookup(l);
    return s && !s->sealed && intact(s) && pn_frame_bind(frame,s->base+GUARD,l->bytes,(int)l->stride*2,(int)(l->bytes/l->stride));
}
const uint8_t *pn_frame_seal(pn_frame_lease_t *l){
    pn_frame_slot_t *s=lookup(l);
    if(!s || !intact(s))return NULL;
    s->sealed=true;return s->base+GUARD;
}
bool pn_frame_release(pn_frame_lease_t *l){
    pn_frame_slot_t *s=lookup(l);
    if(!s)return false;
    bool ok=intact(s);
    if(!ok)l->bank->corrupt++;
    s->holder=NULL;
    if(!l->borrowed || !ok){pn_free(s->base);*s=(pn_frame_slot_t){0};}
    *l=(pn_frame_lease_t){0};return ok;
}
bool pn_frame_drain(pn_frame_bank_t *b){
    if(!b)return false;
    bool ok=true;
    for(unsigned i=0;i<4;i++){
        pn_frame_slot_t *s=&b->slots[i];
        if(s->holder){ok=false;continue;}
        if(s->base && !intact(s)){ok=false;b->corrupt++;}
        pn_free(s->base);*s=(pn_frame_slot_t){0};
    }
    return ok;
}
