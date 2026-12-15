/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：书籍身份预计算缓存；文件格式＝8字节魔数＋条数＋CRC32＋定长记录，任何不符整份丢弃。
 * English: precomputed book-identity cache; file format = 8-byte magic + count + CRC32 + fixed records, discarded whole on any mismatch.
 */
#define _POSIX_C_SOURCE 200809L
#include <unistd.h>
#include "pn_identity_cache.h"
#include "pn_crc32.h"
#include "pn_source_blocks.h"
#include "pn_text_file.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char MAGIC[8]={'P','N','I','D','C','1',0,0};
/// FNV-1a 64位路径哈希。/ FNV-1a 64-bit path hash.
static uint64_t key_of(const char *path){uint64_t h=1469598103934665603ull;for(const unsigned char *p=(const unsigned char *)path;*p;p++){h^=*p;h*=1099511628211ull;}return h;}
/// 类别仅分隔可选预热和身份建表；冲突至多少做一次后台任务，不会放行书源。/ Separate optional warm/identity lanes; collisions can only skip background work, never authorize a source.
static uint64_t probe_key(const char *path,bool warm){return key_of(path)^(warm?0x5741524d50524f42ull:0);}
bool pn_identity_idle_probe(pn_identity_idle_probe_t *probe,const pn_media_t *media,const char *path,uint64_t activity,bool warm){
    if(!probe || !media || !path || !*path || !media->available || media->usb_pending || media->exhausted)return false;
    if(probe->media!=media || probe->instance!=media->media_id || probe->epoch!=media->epoch || probe->writes!=media->writes || probe->activity!=activity)
        *probe=(pn_identity_idle_probe_t){.media=media,.instance=media->media_id,.epoch=media->epoch,.writes=media->writes,.activity=activity};
    uint64_t key=probe_key(path,warm);for(unsigned i=0;i<probe->count;i++)if(probe->paths[i]==key)return false;
    if(probe->count>=PN_IDENTITY_IDLE_PROBE_MAX)return false;
    probe->paths[probe->count++]=key;return true;
}
void pn_identity_idle_probe_retry(pn_identity_idle_probe_t *probe,const char *path,bool warm){
    if(!probe || !path)return;
    uint64_t key=probe_key(path,warm);for(unsigned i=0;i<probe->count;i++)if(probe->paths[i]==key){
        memmove(probe->paths+i,probe->paths+i+1,(probe->count-i-1)*sizeof *probe->paths);probe->count--;return;}
}
pn_status_t pn_identity_cache_load(pn_identity_cache_t *cache,const char *file){
    if(!cache || !file)return PN_INVALID;
    memset(cache,0,sizeof *cache);
    FILE *f=fopen(file,"rb");if(!f)return PN_EMPTY;
    uint8_t head[16];uint32_t count=0,crc=0;bool ok=fread(head,1,16,f)==16 && !memcmp(head,MAGIC,8);
    if(ok){memcpy(&count,head+8,4);memcpy(&crc,head+12,4);ok=count<=PN_IDENTITY_CACHE_MAX;}
    if(ok)ok=fread(cache->entries,sizeof *cache->entries,count,f)==count && fgetc(f)==EOF;
    fclose(f);
    if(ok)ok=pn_crc32_update(0,(const uint8_t *)cache->entries,count*sizeof *cache->entries)==crc;
    if(!ok){memset(cache,0,sizeof *cache);return PN_CORRUPT;}
    cache->count=count;return PN_OK;
}
pn_status_t pn_identity_cache_save(pn_identity_cache_t *cache,const char *file){
    if(!cache || !file || strlen(file)>400)return PN_INVALID;
    char temporary[420];snprintf(temporary,sizeof temporary,"%s.tmp",file);
    FILE *f=fopen(temporary,"wb");if(!f)return PN_IO;
    uint8_t head[16];uint32_t count=cache->count,crc=pn_crc32_update(0,(const uint8_t *)cache->entries,count*sizeof *cache->entries);
    memcpy(head,MAGIC,8);memcpy(head+8,&count,4);memcpy(head+12,&crc,4);
    bool ok=fwrite(head,1,16,f)==16 && fwrite(cache->entries,sizeof *cache->entries,count,f)==count;
    ok&=fflush(f)==0;if(ok)ok=fsync(fileno(f))==0;ok&=fclose(f)==0;
    // 不先删旧表。逐项回读临时文件再由片内卷原子替换。/ Verify each entry before atomic internal replacement, never unlink the old map first.
    if(ok){
        f=fopen(temporary,"rb");if(!f)return PN_IO;
        uint8_t check[16];pn_identity_cache_entry_t row;
        ok=fread(check,1,sizeof check,f)==sizeof check && !memcmp(head,check,sizeof head);
        for(unsigned i=0;ok && i<count;i++)ok=fread(&row,1,sizeof row,f)==sizeof row && !memcmp(&row,cache->entries+i,sizeof row);
        if(fgetc(f)!=EOF || ferror(f))ok=false;
        if(fclose(f))ok=false;
    }
    if(ok)ok=rename(temporary,file)==0;
    if(!ok){(void)remove(temporary);return PN_IO;}
    cache->dirty=false;return PN_OK;
}
bool pn_identity_cache_find(const pn_identity_cache_t *cache,const char *path,uint64_t size,int64_t mtime,pn_book_id_t *id){
    if(!cache || !path || !id)return false;
    uint64_t key=key_of(path);
    for(unsigned i=0;i<cache->count;i++){const pn_identity_cache_entry_t *e=&cache->entries[i];if(e->key==key && e->size==size && e->mtime==mtime){*id=e->id;return true;}}
    return false;
}
void pn_identity_cache_forget(pn_identity_cache_t *cache,const char *path){
    if(!cache || !path)return;
    uint64_t key=key_of(path);
    for(unsigned i=0;i<cache->count;){if(cache->entries[i].key==key){memmove(&cache->entries[i],&cache->entries[i+1],(cache->count-i-1)*sizeof *cache->entries);cache->count--;cache->dirty=true;}else i++;}
}
void pn_identity_cache_put(pn_identity_cache_t *cache,const char *path,uint64_t size,int64_t mtime,const pn_book_id_t *id){
    if(!cache || !path || !id)return;
    pn_identity_cache_forget(cache,path);
    if(cache->count==PN_IDENTITY_CACHE_MAX)cache->count--;
    memmove(&cache->entries[1],&cache->entries[0],cache->count*sizeof *cache->entries);
    cache->entries[0]=(pn_identity_cache_entry_t){key_of(path),size,mtime,*id};cache->count++;cache->dirty=true;
}
bool pn_identity_cache_stat(const char *path,uint64_t *size,int64_t *mtime){
    struct stat info;if(!path || !size || !mtime || stat(path,&info)!=0 || !S_ISREG(info.st_mode) || info.st_size<0)return false;
    *size=(uint64_t)info.st_size;*mtime=(int64_t)info.st_mtime;return true;
}

typedef struct {
    pn_pool_t *pool;pn_media_t *media;pn_media_lease_t lease;pn_text_file_t file;pn_text_source_t source;
    pn_source_blocks_t blocks; ///< 与完整 SHA 共享读取 / Share reads with complete SHA
    pn_media_t *state;pn_media_lease_t trust; ///< 仅保存时持有写租约 / Write lease only during persistence
    const char *tf,*root; ///< 借用目录 / Borrowed directories
    pn_identity_job_t hash;uint64_t size;int64_t mtime;char path[1024];
} job_t;
/// 身份任务按偏移读取，直接转给已打开的文件源。/ The identity job reads by offset, forwarded to the opened file source.
static pn_status_t read_book(void *ctx,uint64_t offset,uint8_t *out,size_t cap,size_t *n){job_t *j=ctx;
    pn_status_t s=j->source.read_at(j->source.ctx,offset,out,cap,n);
    if(s==PN_OK)pn_source_blocks_feed(&j->blocks,offset,out,*n);
    return s;
}
pn_status_t pn_identity_cache_job_proof(pn_identity_cache_job_t *job,pn_media_t *state,const char *tf,const char *root){
    job_t *j=job?job->impl:NULL;if(!j || !state || !tf || !root)return PN_INVALID;
    pn_text_source_t unused;
    pn_status_t s=pn_source_blocks_capture(&j->blocks,j->pool,j->media,&j->lease,&j->source,&unused);
    if(s==PN_OK){j->tf=tf;j->root=root;j->state=state;}
    return s;
}
static pn_status_t job_begin(pn_identity_cache_job_t *out,pn_pool_t *pool,pn_media_t *media,const char *path,bool cold_only){
    if(!out || !pool || !media || !path || strlen(path)>=1024)return PN_INVALID;
    if(out->impl)return PN_BUSY;
    job_t *j=pn_alloc_tagged(pool,PN_MEM_DOCUMENT,sizeof *j);if(!j)return PN_NO_MEMORY;memset(j,0,sizeof *j);
    j->pool=pool;j->media=media;strcpy(j->path,path);
    pn_status_t s=pn_identity_cache_stat(path,&j->size,&j->mtime)?PN_OK:PN_IO;
    if(s==PN_OK)s=pn_media_acquire(media,PN_MEDIA_READ,&j->lease);
    if(s==PN_OK)s=pn_text_file_open(&j->file,media,&j->lease,path,&j->source);
    if(s==PN_OK && j->source.size!=j->size)s=PN_STALE_JOB;
    if(s==PN_OK && cold_only){pn_book_id_t verified;pn_status_t memo=pn_text_file_identity_cached(&j->source,&verified);if(memo==PN_OK)s=PN_EMPTY;else if(memo!=PN_EMPTY)s=memo;}

    if(s==PN_OK)s=pn_identity_job_begin(&j->hash,pool,j,j->size,read_book);
    out->impl=j;if(s!=PN_OK)pn_identity_cache_job_close(out);
    return s;
}
pn_status_t pn_identity_cache_job_begin(pn_identity_cache_job_t *out,pn_pool_t *pool,pn_media_t *media,const char *path){return job_begin(out,pool,media,path,false);}
pn_status_t pn_identity_cache_warm_begin(pn_identity_warm_t *warm,pn_identity_cache_job_t *job,pn_pool_t *pool,pn_media_t *media,const char *path,uint64_t activity){
    if(!warm || !job || !pool || !media || !path || !*path)return PN_INVALID;
    if(job->impl)return PN_BUSY;
    if(warm->media!=media || warm->instance!=media->media_id || warm->epoch!=media->epoch || warm->writes!=media->writes || warm->activity!=activity)
        *warm=(pn_identity_warm_t){.media=media,.instance=media->media_id,.epoch=media->epoch,.writes=media->writes,.activity=activity};
    uint64_t key=key_of(path);for(unsigned i=0;i<warm->count;i++)if(warm->paths[i]==key)return PN_EMPTY;
    if(warm->count>=2)return PN_EMPTY;
    warm->paths[warm->count++]=key;
    pn_status_t status=job_begin(job,pool,media,path,true);
    // 暂时的租约冲突或取消不是已完成探测，不能耗尽本周期重试资格。/ A transient lease conflict or cancellation is not a completed probe and must not consume retry eligibility.
    if(status==PN_BUSY || status==PN_CANCELLED)warm->count--;
    return status;
}
pn_status_t pn_identity_cache_job_step(pn_identity_cache_job_t *job,pn_identity_cache_t *cache){
    if(!job || !job->impl || !cache)return PN_INVALID;
    job_t *j=job->impl;pn_status_t s=pn_media_validate(j->media,&j->lease);if(s!=PN_OK)return s;
    if(j->media->usb_pending)return PN_CANCELLED;
    if(j->trust.ticket)return pn_source_blocks_store(&j->blocks,j->state,&j->trust,j->tf,j->root);
    pn_book_id_t id;s=pn_identity_job_step(&j->hash,&id);if(s!=PN_OK)return s;
    // 计算期间文件被改写则不记：大小/修改时间须与开始时一致。/ Skip the record if the file changed meanwhile: size/mtime must equal those at the start.
    uint64_t size;int64_t mtime;if(!pn_identity_cache_stat(j->path,&size,&mtime) || size!=j->size || mtime!=j->mtime)return PN_STALE_JOB;
    // 已扫描整本源后发布同代证明，避免前台再次计算同一份摘要。/ Publish same-generation proof only after hashing the whole source, avoiding a duplicate foreground digest.
    s=pn_text_file_identity_complete(&j->source,&id);if(s!=PN_OK)return s;
    // 重启复核相同书不重写内部表；完整证明仍只在RAM中本代生效。/ Revalidating an unchanged book after boot does not rewrite the internal table; proof remains RAM-only for this generation.
    pn_book_id_t previous;
    if(!pn_identity_cache_find(cache,j->path,j->size,j->mtime,&previous) || memcmp(&previous,&id,sizeof id))pn_identity_cache_put(cache,j->path,j->size,j->mtime,&id);
    if(j->blocks.impl){
        pn_source_blocks_finish(&j->blocks,&id);
        if(!pn_source_blocks_dirty(&j->blocks))return PN_EMPTY;
        s=pn_media_acquire(j->state,PN_MEDIA_WRITE,&j->trust);
        return s==PN_OK?PN_BUSY:s;
    }
    return PN_OK;
}
const char *pn_identity_cache_job_path(const pn_identity_cache_job_t *job){
    return job && job->impl?((const job_t *)job->impl)->path:NULL;
}
void pn_identity_cache_job_close(pn_identity_cache_job_t *job){
    if(!job || !job->impl)return;
    job_t *j=job->impl;pn_source_blocks_close(&j->blocks);
    if(j->trust.ticket)(void)pn_media_release(j->state,&j->trust);
    pn_identity_job_close(&j->hash);(void)pn_text_file_close(&j->file);
    if(j->lease.ticket)(void)pn_media_release(j->media,&j->lease);
    pn_free(j);job->impl=NULL;
}
