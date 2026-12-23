/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_receive.h"
#include <string.h>

pn_status_t pn_receive(pn_pool_t *p,int64_t cl,size_t max,pn_receive_fn read,void *ctx,uint8_t **out,size_t *len){
    if(!out || !len || !read || !p || !max || max==SIZE_MAX)return PN_INVALID;
    *out=NULL;*len=0;
    if(cl>=0 && (uint64_t)cl>max)return PN_LIMIT;
    if(!cl)return PN_CORRUPT;
    size_t cap=cl>0?(size_t)cl:(max<32768?max:32768),used=0;
    uint8_t *buf=pn_alloc_tagged(p,PN_MEM_TRANSFER,cap+1);
    if(!buf)return PN_NO_MEMORY;
    pn_status_t status=PN_OK;
    while(cl<0 || used<cap){
        // 满缓冲先探测，确有数据才同时持有新旧两块。/ Probe first, overlapping both allocations only for real growth.
        uint8_t probe;
        size_t want=cap-used,n=0;
        if(want>16384)want=16384;
        status=read(ctx,want?buf+used:&probe,want?want:1,&n);
        if(status!=PN_OK)break;
        if(n>(want?want:1)){status=PN_IO;break;}
        if(!n){if(cl>=0)status=PN_IO;break;}
        if(!want){
            if(cap==max){status=PN_LIMIT;break;}
            cap=cap>max-cap?max:cap*2;
            uint8_t *next=pn_alloc_tagged(p,PN_MEM_TRANSFER,cap+1);
            if(!next){status=PN_NO_MEMORY;break;}
            memcpy(next,buf,used);pn_free(buf);buf=next;buf[used]=probe;
        }
        used+=n;
    }
    if(status!=PN_OK || !used){pn_free(buf);return status==PN_OK?PN_CORRUPT:status;}
    buf[used]=0;*out=buf;*len=used;return PN_OK;
}
void pn_raw_clear(pn_raw_t *slot){pn_free(slot->data);*slot=(pn_raw_t){0};}
uint8_t *pn_raw_take(pn_raw_t *slot,uint32_t gen,uint32_t index,uint64_t length){
    if(slot->generation!=gen || slot->index!=index || slot->length!=length)return NULL;
    uint8_t *data=slot->data;*slot=(pn_raw_t){0};return data;
}
bool pn_raw_store(pn_raw_t *page,size_t count,size_t budget,pn_raw_t item){
    if(item.index>=count || !item.data)return false;
    for(size_t i=0;i<count;i++){
        if(i==item.index)continue;
        size_t charge=pn_alloc_size(page[i].data);
        if(charge>budget)return false;
        budget-=charge;
    }
    if(pn_alloc_size(item.data)>budget)return false;
    pn_raw_clear(&page[item.index]);page[item.index]=item;return true;
}
