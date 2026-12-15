/* 书籍身份预计算缓存：分步摘要等于完整检查身份，命中条件、淘汰、保存读回、损坏与改写。
 * Precomputed book-identity cache: stepped digests equal full inspection identities, hit conditions, eviction, save/load, damage and rewrites. */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include "pn_identity_cache.h"
#include "pn_text_file.h"
#include "pn_source_blocks.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static void write_file(const char *path,size_t bytes,unsigned seed){FILE *f=fopen(path,"wb");assert(f);for(size_t i=0;i<bytes;i++)fputc((int)((i*seed+7u)%251u+1u),f);assert(!fclose(f));}
int main(int argc,char **argv){
    assert(argc==2);const char *dir=argv[1];
    pn_pool_t pool;assert(!pn_pool_init(&pool,1024*1024,NULL,NULL,NULL));pn_media_t media;pn_media_init(&media);assert(pn_media_attach(&media,1)==PN_OK);
    // 去重只消耗固定调度槽，不打开文件；类别、介质、输入及写代次相互隔离。/ Deduplication consumes fixed scheduling slots without opening files, separating lanes/media/input/write generations.
    pn_identity_idle_probe_t probe={0};size_t used=pool.used;
    assert(pn_identity_idle_probe(&probe,&media,"/not-opened",1,false));
    assert(!pn_identity_idle_probe(&probe,&media,"/not-opened",1,false));
    assert(pn_identity_idle_probe(&probe,&media,"/not-opened",1,true));
    pn_identity_idle_probe_retry(&probe,"/not-opened",false);assert(probe.count==1);
    assert(pn_identity_idle_probe(&probe,&media,"/not-opened",1,false));
    for(unsigned i=2;i<PN_IDENTITY_IDLE_PROBE_MAX;i++){char path[40];snprintf(path,sizeof path,"/not-opened/%u",i);assert(pn_identity_idle_probe(&probe,&media,path,1,false));}
    assert(!pn_identity_idle_probe(&probe,&media,"/over-capacity",1,false) && probe.count==PN_IDENTITY_IDLE_PROBE_MAX && pool.used==used);
    assert(pn_identity_idle_probe(&probe,&media,"/not-opened",2,false) && probe.count==1);
    media.usb_pending=true;assert(!pn_identity_idle_probe(&probe,&media,"/no-usb-access",2,false));media.usb_pending=false;
    pn_media_lease_t change={0};assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&change)==PN_OK && pn_media_release(&media,&change)==PN_OK);
    assert(pn_identity_idle_probe(&probe,&media,"/not-opened",2,false));
    assert(pn_media_detach(&media)==PN_OK && !pn_identity_idle_probe(&probe,&media,"/detached",2,false) && pn_media_attach(&media,2)==PN_OK);
    assert(pn_identity_idle_probe(&probe,&media,"/not-opened",2,false) && probe.count==1);
    char book[512],cache_file[512];snprintf(book,sizeof book,"%s/book.txt",dir);snprintf(cache_file,sizeof cache_file,"%s/identities.bin",dir);
    write_file(book,200000,13u);
    // 期望身份：常规完整检查。/ Expected identity: the ordinary complete inspection.
    pn_book_id_t expected;{pn_media_lease_t lease;assert(pn_media_acquire(&media,PN_MEDIA_READ,&lease)==PN_OK);pn_text_file_t file={0};pn_text_source_t source;pn_text_encoding_t encoding;
     assert(pn_text_file_open(&file,&media,&lease,book,&source)==PN_OK && pn_text_file_identity_pooled(&pool,&source,&expected)==PN_OK);(void)encoding;assert(pn_text_file_close(&file)==PN_OK && pn_media_release(&media,&lease)==PN_OK);}
    static pn_identity_cache_t cache;assert(pn_identity_cache_load(&cache,cache_file)==PN_EMPTY && !cache.count);
    pn_identity_cache_job_t job={0};assert(pn_identity_cache_job_begin(&job,&pool,&media,book)==PN_OK && pn_media_active(&media)==1);
    assert(pn_identity_cache_job_path(&job) && !strcmp(pn_identity_cache_job_path(&job),book));
    pn_status_t s;unsigned steps=0;while((s=pn_identity_cache_job_step(&job,&cache))==PN_BUSY)steps++;
    assert(s==PN_OK && steps>=2);pn_identity_cache_job_close(&job);pn_identity_cache_job_close(&job);assert(!pn_identity_cache_job_path(&job) && pn_media_active(&media)==0 && !pool.used);
    uint64_t size;int64_t mtime;assert(pn_identity_cache_stat(book,&size,&mtime) && size==200000);
    pn_book_id_t found;assert(pn_identity_cache_find(&cache,book,size,mtime,&found) && !memcmp(found.sha256,expected.sha256,32));
    assert(!pn_identity_cache_find(&cache,book,size+1,mtime,&found) && !pn_identity_cache_find(&cache,book,size,mtime+2,&found));
    // 保存读回一致；损坏整份丢弃。/ Save/load round trip; damage discards everything.
    assert(cache.dirty && pn_identity_cache_save(&cache,cache_file)==PN_OK && !cache.dirty);
    static pn_identity_cache_t loaded;assert(pn_identity_cache_load(&loaded,cache_file)==PN_OK && loaded.count==1 && pn_identity_cache_find(&loaded,book,size,mtime,&found));
    {FILE *f=fopen(cache_file,"r+b");assert(f);assert(!fseek(f,30,SEEK_SET));fputc(0x5a,f);assert(!fclose(f));}
    assert(pn_identity_cache_load(&loaded,cache_file)==PN_CORRUPT && !loaded.count);
    char isolated[512];snprintf(isolated,sizeof isolated,"%s/proof-XXXXXX",dir);assert(mkdtemp(isolated));
    pn_media_t state;pn_media_init(&state);assert(!pn_media_attach(&state,5));
    for(unsigned attempt=0;attempt<2;attempt++){
        assert(!pn_identity_cache_job_begin(&job,&pool,&media,book));
        assert(!pn_identity_cache_job_proof(&job,&state,isolated,isolated));
        assert(pn_identity_cache_job_step(&job,&cache)==PN_BUSY);
        if(!attempt){
            media.usb_pending=true;assert(pn_identity_cache_job_step(&job,&cache)==PN_CANCELLED);media.usb_pending=false;
        }else{
            while((s=pn_identity_cache_job_step(&job,&cache))==PN_BUSY){}
            assert(s==PN_OK);
        }
        pn_identity_cache_job_close(&job);
        assert(!pn_media_active(&state) && !pn_media_active(&media) && !pool.used);
        assert(pn_source_blocks_hint(isolated,isolated,&expected)==(attempt==1));
    }
    // 满时淘汰最旧；同路径更新不重复。/ Evict the oldest when full; updating a path never duplicates it.
    pn_book_id_t fake={{0}};for(unsigned i=0;i<PN_IDENTITY_CACHE_MAX+3;i++){char p[64];snprintf(p,sizeof p,"/x/%u",i);fake.sha256[0]=(uint8_t)i;pn_identity_cache_put(&cache,p,i,i,&fake);}
    assert(cache.count==PN_IDENTITY_CACHE_MAX && !pn_identity_cache_find(&cache,book,size,mtime,&found));
    pn_identity_cache_put(&cache,"/x/70",70,70,&fake);assert(cache.count==PN_IDENTITY_CACHE_MAX);pn_identity_cache_forget(&cache,"/x/70");assert(cache.count==PN_IDENTITY_CACHE_MAX-1);
    // 计算期间改写文件：不记。/ A rewrite during computation is not recorded.
    memset(&cache,0,sizeof cache);assert(pn_identity_cache_job_begin(&job,&pool,&media,book)==PN_OK);assert(pn_identity_cache_job_step(&job,&cache)==PN_BUSY);
    write_file(book,200001,17u);while((s=pn_identity_cache_job_step(&job,&cache))==PN_BUSY){}
    assert(s!=PN_OK && !cache.count);pn_identity_cache_job_close(&job);assert(!pool.used && pn_media_active(&media)==0);
    unlink(book);unlink(cache_file);printf("identity cache ok steps=%u\n",steps);return 0;
}
