/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_install_proof.h"
#include <string.h>
#include "pn_source_blocks.h"

typedef struct {
    pn_source_blocks_t blocks; ///< 待写入表 / Table awaiting publication
    pn_book_id_t id; ///< 本地回读摘要 / Local readback digest
    char path[PN_JOURNAL_PATH_MAX]; ///< 已验证的目标路径 / Verified target path
    uint64_t size; ///< 目标长度 / Target length
} pending_t;
static pn_pool_t proof_pool;
static pending_t pending[4],building;
static unsigned queued;
void pn_device_install_init(pn_malloc_fn alloc,pn_free_fn release){
    (void)pn_pool_init(&proof_pool,PN_INSTALL_PROOF_BYTES,alloc,release,NULL);
}
static void capture(void *ctx,const pn_media_lease_t *lease,const char *path,uint64_t size){
    (void)ctx;
    if(strlen(path)>=sizeof building.path || queued>=4)return;
    pn_text_source_t raw={.size=size},ignored;
    if(pn_source_blocks_capture(&building.blocks,&proof_pool,(pn_media_t *)lease->owner,lease,&raw,&ignored)==PN_OK){
        strcpy(building.path,path);building.size=size;
    }
}
static void feed(void *ctx,uint64_t at,const uint8_t *data,size_t n){
    (void)ctx;pn_source_blocks_feed(&building.blocks,at,data,n);
}
static void finish(void *ctx,const pn_book_id_t *id){
    (void)ctx;
    if(!building.blocks.impl)return;
    if(id)pn_source_blocks_finish(&building.blocks,id);
    if(id && pn_source_blocks_dirty(&building.blocks)){
        building.id=*id;pending[queued++]=building;
    }else pn_source_blocks_close(&building.blocks);
    building=(pending_t){0};
}
void pn_device_install_publish(pn_media_t *media,pn_media_t *state,pn_identity_cache_t *cache,const char *tf,const char *root){
    pn_media_lease_t lease={0},trust={0};
    // 回调已停，未提交捕获只能丢弃。/ Callbacks stopped, an incomplete capture can only be discarded.
    finish(NULL,NULL);
    if(!queued)return;
    pn_status_t s=pn_media_acquire(media,PN_MEDIA_READ,&lease);
    if(s==PN_OK)s=pn_media_acquire(state,PN_MEDIA_WRITE,&trust);
    for(unsigned i=0;i<queued;i++){
        pending_t *p=&pending[i];uint64_t size;int64_t mtime;
        if(s==PN_OK && cache && pn_source_blocks_rebind(&p->blocks,media,&lease)==PN_OK &&
           pn_identity_cache_stat(p->path,&size,&mtime) && size==p->size){
            pn_status_t result;
            do{result=pn_source_blocks_store(&p->blocks,state,&trust,tf,root);}
            while(result==PN_BUSY && pn_source_blocks_pending(&p->blocks));
            if(result==PN_OK)pn_identity_cache_put(cache,p->path,size,mtime,&p->id);
        }
        pn_source_blocks_close(&p->blocks);
    }
    queued=0;
    if(trust.ticket)(void)pn_media_release(state,&trust);
    if(lease.ticket)(void)pn_media_release(media,&lease);
}
void pn_install_proof_bind(pn_upload_files_options_t *options){
    if(proof_pool.limit){options->capture=capture;options->feed=feed;options->finish=finish;}
}

bool pn_install_proof_idle(void){
    return !building.blocks.impl && !queued && !proof_pool.used && !proof_pool.live;
}
bool pn_install_proof_return(pn_pool_t *p,pn_quota_t *q){
    return pn_install_proof_idle() && pn_pool_return(p,q);
}
