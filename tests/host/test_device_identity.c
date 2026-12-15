/* SPDX-License-Identifier: Apache-2.0
 * 中文：真实硬件端口控制流，PSA/DMA判定显式替身；不当作物理SHA速度证明。
 * English: real hardware-port control flow with explicit PSA/DMA doubles, never evidence of physical SHA speed. */
#define _POSIX_C_SOURCE 200809L
#include "device_identity.h"
#include "pn_identity.h"
#include "pn_cancel.h"
#include "esp_memory_utils.h"
#include "esp_heap_caps.h"
#include "psa/crypto.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
static uintptr_t blocked_begin,blocked_end;static bool fail_hash,external_stack,fail_internal;static unsigned operations,calls;static size_t maximum;static uintptr_t internal_begin,internal_end;
static int64_t elapsed_us,read_us;
static unsigned failed_read;
int64_t esp_timer_get_time(void){return elapsed_us;}
bool esp_ptr_dma_capable(const void *p){uintptr_t at=(uintptr_t)p;if(at>=internal_begin && at<internal_end)return true;return !external_stack && (at<blocked_begin || at>=blocked_end);}
static void *allocate(void *ctx,size_t n){(void)ctx;void *p=malloc(n);blocked_begin=(uintptr_t)p;blocked_end=blocked_begin+n;return p;}
static void release(void *ctx,void *p){(void)ctx;free(p);blocked_begin=blocked_end=0;}
// 内部DMA余量与临时块替身；SPIRAM分配视为不可DMA。/ Doubles for internal DMA headroom and transient blocks; SPIRAM allocations are non-DMA.
static size_t largest;static unsigned borrowed,spiram;
static bool watching;static size_t file_reads,file_bytes,file_max;
size_t __real_fread(void *,size_t,size_t,FILE *);
size_t __wrap_fread(void *p,size_t size,size_t count,FILE *f){size_t n=__real_fread(p,size,count,f);if(watching){assert(esp_ptr_dma_capable(p));file_reads++;file_bytes+=n*size;if(size*count>file_max)file_max=size*count;}return n;}
static size_t free_bytes=200u*1024u;
static void *probe;static unsigned probes,refusals;
size_t heap_caps_get_free_size(uint32_t caps){assert(caps&MALLOC_CAP_INTERNAL);return free_bytes-(internal_end-internal_begin);}
static size_t contiguous=SIZE_MAX;
void *heap_caps_aligned_alloc(size_t alignment,size_t size,uint32_t caps){
    assert(alignment==16 && (caps&MALLOC_CAP_DMA) && (size==48u*1024u || size==32u*1024u || size==16u*1024u || size==8u*1024u || size==4096 || size==2048 || size==1024 || size==512));
    if(fail_internal || size>contiguous)return NULL;
    void *p=aligned_alloc(alignment,size);assert(p);borrowed++;internal_begin=(uintptr_t)p;internal_end=internal_begin+size;return p;
}
void *heap_caps_malloc(size_t size,uint32_t caps){
    if(caps&MALLOC_CAP_INTERNAL){
        assert((caps&MALLOC_CAP_DMA) && size==(internal_end-internal_begin<=16384u?8192u:32768u) && borrowed==1 && !probe);
        probes++;
        if(largest<size+internal_end-internal_begin){refusals++;return NULL;}
        probe=malloc(size);assert(probe);return probe;
    }
    assert(caps&MALLOC_CAP_SPIRAM);void *p=malloc(size);blocked_begin=(uintptr_t)p;blocked_end=blocked_begin+size;spiram++;return p;}
void heap_caps_free(void *ptr){if(ptr==probe){assert(probe);free(probe);probe=NULL;return;}if((uintptr_t)ptr==blocked_begin){blocked_begin=blocked_end=0;spiram--;}else{borrowed--;internal_begin=internal_end=0;}free(ptr);}
psa_status_t psa_crypto_init(void){return PSA_SUCCESS;}
psa_status_t psa_hash_setup(psa_hash_operation_t *op,int algorithm){assert(algorithm==PSA_ALG_SHA_256);*op=(psa_hash_operation_t){0};operations++;return PSA_SUCCESS;}
psa_status_t psa_hash_update(psa_hash_operation_t *op,const uint8_t *data,size_t n){if(fail_hash)return -1;uint8_t *p=realloc(op->data,op->size+n);assert(p);op->data=p;memcpy(p+op->size,data,n);op->size+=n;return PSA_SUCCESS;}
psa_status_t psa_hash_finish(psa_hash_operation_t *op,uint8_t *out,size_t cap,size_t *n){assert(cap>=32);pn_book_id_t id;assert(pn_identity_bytes(op->data,op->size,&id)==PN_OK);memcpy(out,id.sha256,32);*n=32;return PSA_SUCCESS;}
psa_status_t psa_hash_abort(psa_hash_operation_t *op){free(op->data);*op=(psa_hash_operation_t){0};operations--;return PSA_SUCCESS;}
static pn_status_t source(void *ctx,uint64_t at,uint8_t *out,size_t cap,size_t *n){
    (void)ctx;assert(esp_ptr_dma_capable(out));calls++;if(cap>maximum)maximum=cap;
    elapsed_us+=read_us;if(failed_read && calls==failed_read)return PN_IO;
    for(size_t i=0;i<cap;i++)out[i]=(uint8_t)((at+i)*37u);
    *n=cap;return PN_OK;
}
typedef struct {void *data;unsigned drops;} menu_t;
static size_t menu_bytes(void *ctx){return pn_alloc_size(((menu_t *)ctx)->data);}
static void menu_drop(void *ctx){menu_t *m=ctx;pn_free(m->data);m->data=NULL;m->drops++;}
static bool cancelled(void *ctx){return *(bool *)ctx;}
static bool cancelled_after_read(void *ctx){return calls>=*(unsigned *)ctx;}
typedef struct {FILE *file;pn_media_t *media;pn_media_lease_t *lease;uint64_t offset;} file_source_t;
static pn_status_t file_read(void *ctx,uint64_t at,uint8_t *out,size_t cap,size_t *got){file_source_t *f=ctx;pn_status_t s=pn_media_validate(f->media,f->lease);if(s!=PN_OK)return s;assert(at==f->offset);*got=fread(out,1,cap,f->file);f->offset+=*got;return ferror(f->file)?PN_IO:PN_OK;}
static void jobs(void){
    pn_pool_t pool;assert(!pn_pool_init(&pool,65536,allocate,release,NULL));uint8_t bytes[65549];for(size_t i=0;i<sizeof bytes;i++)bytes[i]=(uint8_t)(i*37u);
    pn_book_id_t expected,actual;assert(!pn_identity_bytes(bytes,sizeof bytes,&expected));
    for(unsigned slow=0;slow<3;slow++){
        read_us=slow==2?2000:0;
        largest=slow?0:80u*1024u;free_bytes=127u*1024u;pn_identity_job_t job={0};assert(!pn_identity_job_begin(&job,&pool,NULL,sizeof bytes,source) && operations==1);
        calls=0;maximum=0;assert(pn_identity_job_step(&job,&actual)==PN_BUSY);uint64_t offset,size;assert(!pn_identity_job_progress(&job,&offset,&size) && offset==(slow==2?8192u:32768u));
        bool cancel=true;pn_cancel_scope_t scope;pn_cancel_enter(&scope,cancelled,&cancel);unsigned count=calls;assert(pn_identity_job_step(&job,&actual)==PN_CANCELLED && calls==count && !borrowed);pn_cancel_leave(&scope);
        pn_status_t s;do{count=calls;s=pn_identity_job_step(&job,&actual);assert(calls-count<=(slow==2?2u:slow?8u:1u) && !borrowed);}while(s==PN_BUSY);
        assert(s==PN_OK && !operations && !memcmp(&actual,&expected,sizeof actual) && calls==(slow?17u:3u));pn_identity_job_close(&job);assert(!pool.used && !pool.live);
    }
    read_us=0;
    // 中等内部余量使用16/8KiB而非退到4KiB；单步后立即归还，完整摘要保持。/ Moderate headroom uses 16/8 KiB instead of 4 KiB; release after each step and preserve the complete digest.
    for(unsigned tier=0;tier<2;tier++){
        size_t block=tier?8192u:16384u;largest=block+8192u;free_bytes=block+48u*1024u;
        pn_identity_job_t middle={0};assert(!pn_identity_job_begin(&middle,&pool,NULL,sizeof bytes,source));calls=0;maximum=0;
        assert(pn_identity_job_step(&middle,&actual)==PN_BUSY && maximum==block && calls==1 && !borrowed);
        pn_status_t s;do{s=pn_identity_job_step(&middle,&actual);}while(s==PN_BUSY);
        assert(s==PN_OK && !memcmp(&actual,&expected,sizeof actual) && !borrowed && !operations);pn_identity_job_close(&middle);
    }
    // 连续余量差一字节时仍走有界退路。/ A one-byte shortfall still takes the bounded fallback.
    largest=16383u;free_bytes=70000u;maximum=0;pn_identity_job_t tight={0};
    assert(!pn_identity_job_begin(&tight,&pool,NULL,sizeof bytes,source));
    assert(pn_identity_job_step(&tight,&actual)==PN_BUSY && maximum==4096 && !borrowed && !probe);
    pn_identity_job_close(&tight);assert(!operations && !pool.used);
    free_bytes=200u*1024u;
    // 小块批次中途取消不得重复哈希前缀；外部栈仍只借4KiB，归还后可接续。/ Mid-batch cancellation must not hash a prefix twice; an external stack still borrows just 4 KiB and resumes after release.
    largest=0;external_stack=true;pn_identity_job_t partial={0};assert(!pn_identity_job_begin(&partial,&pool,NULL,sizeof bytes,source));
    calls=0;unsigned after=1;pn_cancel_scope_t batch_scope;pn_cancel_enter(&batch_scope,cancelled_after_read,&after);
    assert(pn_identity_job_step(&partial,&actual)==PN_BUSY && calls==1 && !borrowed);uint64_t offset,total;
    assert(!pn_identity_job_progress(&partial,&offset,&total) && offset==4096);
    assert(pn_identity_job_step(&partial,&actual)==PN_CANCELLED && calls==1 && !borrowed);pn_cancel_leave(&batch_scope);
    pn_status_t status;do{status=pn_identity_job_step(&partial,&actual);}while(status==PN_BUSY);
    assert(status==PN_OK && !memcmp(&actual,&expected,sizeof actual) && calls==17 && !borrowed && !operations);pn_identity_job_close(&partial);external_stack=false;
    // 批次已有前缀也不能掩盖真实读错误，输出保持原值并释放哈希上下文。/ A hashed prefix must not hide a real read error; preserve output and release the hash context.
    calls=0;failed_read=2;actual=expected;assert(!pn_identity_job_begin(&partial,&pool,NULL,sizeof bytes,source));
    assert(pn_identity_job_step(&partial,&actual)==PN_IO && !operations && !borrowed && !memcmp(&actual,&expected,sizeof actual));pn_identity_job_close(&partial);failed_read=0;
    largest=80u*1024u;pn_identity_job_t job={0};assert(!pn_identity_job_begin(&job,&pool,NULL,sizeof bytes,source));fail_hash=true;actual=expected;
    assert(pn_identity_job_step(&job,&actual)==PN_IO && !operations && !borrowed && !memcmp(&actual,&expected,sizeof actual));fail_hash=false;pn_identity_job_close(&job);
    largest=0;external_stack=true;assert(!pn_identity_job_begin(&job,&pool,NULL,sizeof bytes,source));fail_internal=true;
    assert(pn_identity_job_step(&job,&actual)==PN_NO_MEMORY && !operations && !borrowed);fail_internal=false;external_stack=false;pn_identity_job_close(&job);
    assert(!pool.used && !pool.live);
}
int main(int argc,char **argv){
    if(argc>1){
        assert(argc==3 || (argc==4 && !strcmp(argv[3],"job-cancel")));largest=80u*1024u;free_bytes=127u*1024u;assert(pn_device_identity_init()==PN_OK);
        if(getenv("PN_IDENTITY_BORROWED"))pn_identity_pooled_port(NULL);
        pn_pool_t pool;assert(!pn_pool_init(&pool,(size_t)strtoull(argv[2],NULL,10),allocate,release,NULL));
        pn_media_t media;pn_media_init(&media);pn_media_lease_t lease;assert(!pn_media_attach(&media,1) && !pn_media_acquire(&media,PN_MEDIA_READ,&lease));
        pn_book_id_t actual;watching=true;pn_status_t status;
        if(argc==4){
            FILE *file=fopen(argv[1],"rb");struct stat info;assert(file && !fstat(fileno(file),&info) && S_ISREG(info.st_mode) && info.st_size>=0);
            file_source_t input={file,&media,&lease,0};pn_identity_job_t job={0};assert(!pn_identity_job_begin(&job,&pool,&input,(uint64_t)info.st_size,file_read));
            bool injected=false;do{
                size_t reads=file_reads,bytes=file_bytes;status=pn_identity_job_step(&job,&actual);
                assert(file_reads-reads<=1 && file_bytes-bytes<=32768 && !borrowed);
                if(!injected && status==PN_BUSY && file_bytes){bool cancel=true;pn_cancel_scope_t scope;pn_cancel_enter(&scope,cancelled,&cancel);reads=file_reads;assert(pn_identity_job_step(&job,&actual)==PN_CANCELLED && reads==file_reads);pn_cancel_leave(&scope);injected=true;}
            }while(status==PN_BUSY);
            assert(status==PN_OK && fgetc(file)==EOF && !ferror(file) && !fclose(file));pn_identity_job_close(&job);
        }else status=pn_identity_file_pooled(&pool,&media,&lease,argv[1],UINT64_MAX,&actual);
        watching=false;
        assert(!status && !pool.used && !pool.live && !operations && !borrowed && !spiram && !pn_media_release(&media,&lease));
        printf("file reads=%zu bytes=%zu maximum=%zu attempts=%zu peak=%zu digest=",file_reads,file_bytes,file_max,pool.attempts,pool.peak);for(unsigned i=0;i<32;i++)printf("%02x",actual.sha256[i]);puts("");return 0;
    }
    largest=96u*1024u;assert(pn_device_identity_init()==PN_OK && !operations && !borrowed && !spiram);largest=0;uint8_t bytes[65549];for(size_t i=0;i<sizeof bytes;i++)bytes[i]=(uint8_t)(i*37u);
    pn_book_id_t expected,actual;assert(pn_identity_bytes(bytes,sizeof bytes,&expected)==PN_OK);
    pn_pool_t pool;assert(!pn_pool_init(&pool,65536,allocate,release,NULL));
    assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK && !memcmp(&actual,&expected,sizeof actual));
    assert(calls==17 && maximum==4096 && !pool.used && !pool.live && !operations);
    // 有内部余量时优先借48KiB块，读完归还；摘要逐字节一致。/ With internal headroom, borrow and return a 48 KiB block with an identical digest.
    largest=96u*1024u;calls=0;maximum=0;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK && !memcmp(&actual,&expected,sizeof actual));
    assert(calls==2 && maximum==48u*1024u && !borrowed && !spiram && !pool.used && !pool.live && !operations);
    // 真机内部状态（最大块80KiB、空闲127KiB）刚好满足48KiB块；最大块或空闲不足退回4KiB。/ Device-like internal state (80 KiB block, 127 KiB free) fits exactly the 48 KiB block; a short block or free total falls back to 4 KiB.
    largest=80u*1024u;free_bytes=127u*1024u;calls=0;maximum=0;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK && calls==2 && maximum==48u*1024u && !borrowed);
    unsigned rejected=refusals;largest=64u*1024u-1u;calls=0;maximum=0;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK && calls==17 && maximum==4096);
    assert(refusals>rejected && !probe && !borrowed);unsigned checked=probes;
    largest=80u*1024u;free_bytes=96u*1024u-1u;calls=0;maximum=0;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK && calls==17 && maximum==4096);free_bytes=200u*1024u;
    assert(checked==probes && !probe && !borrowed);
    largest=0;
    external_stack=true;calls=0;maximum=0;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK && calls==17 && maximum==4096 && !borrowed && !operations && !memcmp(&actual,&expected,sizeof actual));
    // 复现无线就绪时的剩余量和碎片，逐档核对实际读长与完整摘要。
    // Model measured post-Wi-Fi headroom and fragmentation. Check read sizes and full digests at every tier.
    free_bytes=3663;
    for(contiguous=2048;contiguous>=512;contiguous/=2){
        calls=0;maximum=0;
        assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_OK);
        assert(maximum==contiguous && !memcmp(&actual,&expected,sizeof actual) && !borrowed && !operations);
        pn_identity_job_t low={0};assert(pn_identity_job_begin(&low,&pool,NULL,sizeof bytes,source)==PN_OK);
        maximum=0;calls=0;pn_status_t result;
        do{result=pn_identity_job_step(&low,&actual);assert(!borrowed);}while(result==PN_BUSY);
        assert(result==PN_OK && maximum==contiguous && !memcmp(&actual,&expected,sizeof actual) && !operations);
        pn_identity_job_close(&low);
    }
    contiguous=SIZE_MAX;free_bytes=1535;calls=0;
    assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_NO_MEMORY && !calls && !borrowed);
    free_bytes=200u*1024u;
    fail_internal=true;actual=expected;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_NO_MEMORY && !memcmp(&actual,&expected,sizeof actual) && !pool.used && !pool.live);fail_internal=false;external_stack=false;
    fail_hash=true;actual=expected;assert(pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual)==PN_IO && !memcmp(&actual,&expected,sizeof actual));
    assert(!pool.used && !pool.live && !operations);
    // 文件入口也必须调用硬件端口并保持错误时的输出与池余额。 / File hashing must also call the hardware port and preserve output and pool balances on failure.
    char path[]="/tmp/pn-hardware-file-XXXXXX";int fd=mkstemp(path);assert(fd>=0);FILE *file=fdopen(fd,"wb");assert(file);
    assert(fwrite(bytes,1,sizeof bytes,file)==sizeof bytes && !fclose(file));
    pn_media_t media;pn_media_init(&media);assert(pn_media_attach(&media,1)==PN_OK);
    pn_media_lease_t lease;assert(pn_media_acquire(&media,PN_MEDIA_READ,&lease)==PN_OK);
    fail_hash=false;unsigned previous_calls=calls;
    assert(pn_identity_file_pooled(&pool,&media,&lease,path,sizeof bytes,&actual)==PN_OK && !memcmp(&actual,&expected,sizeof actual));
    assert(calls==previous_calls && !operations && !pool.used && !pool.live);
    fail_hash=true;assert(pn_identity_file_pooled(&pool,&media,&lease,path,sizeof bytes,&actual)==PN_IO && !memcmp(&actual,&expected,sizeof actual));
    assert(!operations && !pool.used && !pool.live);
    assert(pn_media_release(&media,&lease)==PN_OK && !unlink(path));
    // 自管端口不为无用缓冲驱逐菜单；显式关闭能力后对照原借用路径。
    // Owning scratch must not evict menus for an unused buffer; disabling the capability compares the original borrowed path.
    fail_hash=false;largest=80u*1024u;free_bytes=127u*1024u;assert(!pn_pool_init(&pool,192u*1024u,allocate,release,NULL));
    menu_t menu={0};menu.data=pn_cache_alloc(&pool,PN_CACHE_GLYPH,PN_MEM_UI,150u*1024u);assert(menu.data);memset(menu.data,0x5a,150u*1024u);
    pn_cache_owner_t owner={0};pn_cache_attach(&pool,&owner,PN_CACHE_GLYPH,&menu,menu_bytes,menu_drop);size_t used=pool.used,attempts=pool.attempts;
    assert(!pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual) && !memcmp(&actual,&expected,sizeof actual) && menu.data && !menu.drops && pool.used==used && pool.attempts==attempts && ((uint8_t *)menu.data)[0]==0x5a);
    pn_identity_pooled_port(NULL);
    assert(!pn_identity_stream_pooled(&pool,NULL,sizeof bytes,source,&actual) && !memcmp(&actual,&expected,sizeof actual) && menu.drops==1 && !menu.data && !pool.used && !pool.live);
    pn_cache_detach(&owner);jobs();
    // 可选块摘要上下文不能为自己驱逐前台缓存；拒绝后调用方仍可沿软件退路。/ Optional block-digest state must not evict foreground caches; callers may fall back to software on admission denial.
    {menu_t foreground={0};foreground.data=pn_cache_alloc(&pool,PN_CACHE_GLYPH,PN_MEM_UI,512);assert(foreground.data);pn_cache_owner_t guard={0};pn_cache_attach(&pool,&guard,PN_CACHE_GLYPH,&foreground,menu_bytes,menu_drop);
     size_t limit=pool.limit;pool.limit=pool.used;pn_identity_digest_t denied={0};assert(pn_identity_digest_begin(&denied,&pool)==PN_NO_MEMORY && !denied.impl && foreground.data && !foreground.drops && !operations);pool.limit=limit;pn_cache_detach(&guard);menu_drop(&foreground);}
    // 与整书任务交错的块SHA不串上下文，完成后复用状态；错误保留输出，关闭无残留。/ Interleaved block/whole-file hashes retain separate states, reuse completed storage, preserve outputs on error and leave no resources.
    {pn_identity_digest_t digest={0};pn_identity_job_t whole={0};assert(!pn_identity_digest_begin(&digest,&pool));assert(!pn_identity_job_begin(&whole,&pool,NULL,sizeof bytes,source));
     size_t at=0;pn_status_t status=PN_BUSY;while(at<sizeof bytes){size_t n=sizeof bytes-at;if(n>997)n=997;assert(!pn_identity_digest_update(&digest,bytes+at,n));at+=n;if(status==PN_BUSY)status=pn_identity_job_step(&whole,&actual);}
     while(status==PN_BUSY)status=pn_identity_job_step(&whole,&actual);
     assert(status==PN_OK && !memcmp(&actual,&expected,sizeof actual));pn_identity_job_close(&whole);
     assert(!pn_identity_digest_finish(&digest,&actual) && !memcmp(&actual,&expected,sizeof actual) && !operations);size_t count=pool.attempts;
     assert(!pn_identity_digest_begin(&digest,&pool) && pool.attempts==count);fail_hash=true;actual=expected;assert(pn_identity_digest_update(&digest,bytes,1)==PN_IO);fail_hash=false;
     assert(pn_identity_digest_finish(&digest,&actual)==PN_INVALID && !memcmp(&actual,&expected,sizeof actual));pn_identity_digest_close(&digest);pn_identity_digest_close(&digest);assert(!pool.used && !pool.live && !operations);}
    pn_identity_stream_port(NULL);return 0;
}
