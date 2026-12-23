// SPDX-License-Identifier: Apache-2.0
// 单书、可丢弃的灰度页，原图和进度永远不在缓存目录内。/ Disposable per-book grays, separate from originals and progress.
#include "pn_reading_store.h"
#include <zlib.h>
#define GRAY_SLOTS 3
#define GRAY_MAX (684u*1216u)
#define GRAY_CHUNK 16384u
#define GRAY_STRIP_SHIFT 6u ///< 每条64行，竖屏<=43KiB、横屏<=76KiB / 64 rows per strip: <=43 KiB portrait, <=76 KiB landscape
#define GRAY_STRIP_ROWS (1u<<GRAY_STRIP_SHIFT)
#define GRAY_MAX_STRIPS ((1216u+GRAY_STRIP_ROWS-1u)/GRAY_STRIP_ROWS) ///< 最多19条 / At most 19 strips
typedef enum {GRAY_FMT_NONE,GRAY_FMT_8BIT,GRAY_FMT_4BPP} gray_format_t;
static unsigned gray_row_bytes(unsigned w,gray_format_t fmt){
    return fmt==GRAY_FMT_8BIT?w:fmt==GRAY_FMT_4BPP?(w+1u)/2u:0;
}
static pn_image_rect_t comic_fit_rect(const pn_frame_t *v,unsigned iw,unsigned ih){
    if(!iw || !ih || v->width<1 || v->height<1)return (pn_image_rect_t){0};
    uint64_t w=(unsigned)v->width,h=(uint64_t)ih*w/iw;
    if(h>(unsigned)v->height){h=(unsigned)v->height;w=(uint64_t)iw*h/ih;}
    int width=w?(int)w:1,height=h?(int)h:1;
    return (pn_image_rect_t){(v->width-width)/2,(v->height-height)/2,width,height};
}
typedef enum {
    GRAY_CAPTURE_RAW, ///< 已探测过磁盘，直接采集 / Capture after the disk lookup has already missed
    GRAY_CAPTURE_PACKED, ///< 已确认解码的私有采集 / Private capture after successful decoding
    GRAY_FIND_ONLY, ///< 仅查已驻留内存槽，不新分配 / Inspect resident RAM slots only without allocating
    GRAY_LOAD_TF_ONLY, ///< 先查内存，再仅在匹配TF缓存头时分配加载 / Check RAM, then allocate only when a valid TF .pgy matches
    GRAY_LOAD_OR_CAPTURE ///< 允许分配加载TF缓存或作为解码旁路采集槽 / Allow allocating for TF load or decoder capture
} gray_mode_t;
typedef struct {
    uint8_t magic[8]; ///< 版本和格式 / Version and format
    pn_book_id_t key; ///< 书、资源、方向和视口 / Book, resource, orientation and viewport
    uint32_t w,h,crc,check; ///< 缩图大小、内容和头校验 / Scaled dimensions, body and header checks
} gray_header_t;
typedef struct {
    gray_cache_t *group; ///< 活动任务和页龄所属组 / Active jobs and recency group
    pn_cache_owner_t owner; ///< 内存回收接口 / Reclamation hook
    gray_format_t fmt; ///< 像素格式 / Pixel format
    unsigned row_bytes; ///< 每行实际字节 / Physical row length
    pn_book_id_t raw_key; ///< 同页原灰优先 / Prefer the same page in raw gray
    gray_header_t head; ///< 持久头 / Serialized header
    uint8_t *strips[GRAY_MAX_STRIPS]; ///< 分条未调色亮度，避免750KiB连续PSRAM碎片失败 / Striped untoned luminance avoiding 750 KiB contiguous PSRAM fragmentation
    unsigned strip_count; ///< 已分配条数 / Allocated strip count
    size_t size,charged; ///< 像素总字节与含分条分配头的计费字节 / Pixel bytes and charged bytes including strip headers
    unsigned write_retries; ///< 软中止重试次数 / Soft-abort retries
    unsigned age,slot; ///< 最近使用和磁盘槽 / Recency and disk slot
    bool from_tf; ///< 初次贴帧来自磁盘 / First paint from disk
    bool ready,opaque,dirty; ///< 已核验、不透明、待保存 / Verified, opaque and write pending
} gray_page_t;
_Static_assert(sizeof(gray_header_t)==56,"gray cache header");
typedef struct {
    char path[PN_ZIP_PATH_MAX]; ///< 完整资源路径 / Full resource path
    pn_job_token_t token; ///< 阅读代次 / Reader generation
    pn_image_rect_t rect; ///< 有效图区 / Active image area
    int width,height; ///< 视口，不保留画布指针 / Viewport without a frame pointer
    bool opaque,decoded; ///< 完整采样和解码 / Valid sampling and decoding
} gray_candidate_t;
struct gray_cache {
    gray_candidate_t candidate; ///< 大 JPEG 预绘候选 / Large JPEG prerender candidate
    gray_page_t *prerender; ///< 已解码但尚未核源接管，可回收 / Decoded and reclaimable pending source-checked takeover
    gray_page_t *staged; ///< 待显示确认，未公开 / Private until presentation succeeds
    unsigned turns; ///< 已有写者公平轮转 / Fairness counter for existing writers
    gray_page_t page[GRAY_SLOTS]; ///< 内存自适应页 / Memory-adaptive pages
    uint8_t quant[16][256]; ///< 四行四列的量化相位 / Four-by-four quantization phases
    pn_book_id_t verified[64]; ///< 仅同一只读会话复用的条目证明 / Entry proofs within this read-only session only
    unsigned clock; ///< 本会话使用顺序 / Session order
    gray_page_t *capture,*writing,*loading; ///< 任务期间锁定 / Pinned during work
    FILE *out,*in; ///< 临时文件和读缓存 / Staging file and cache input
    size_t written,read; ///< 分步位置 / Incremental positions
    uint32_t write_crc,read_crc; ///< 内容校验 / Body checks
    pn_media_lease_t lease; ///< 写租约 / Write lease
    pn_zip_stream_t stream; ///< 采样书首次命中核对 ZIP / ZIP verification for sampled sources
    uint8_t *buf; ///< 验证工作区 / Verification scratch
    char temp[384],target[384]; ///< 专属槽 / Private slots
    char hint[PN_ZIP_PATH_MAX]; ///< 连号图片的第二张候选，不用于导航 / Second numbered image hint, never used for navigation
    pn_epub_image_job_t extra; ///< 可取消的第二张 / Cancellable second lookahead
    pn_tone_t extra_tone; ///< 任务专用灰度采集 / Private grayscale tap
    uint8_t *scratch; ///< 只在余量足够时分配 / Allocated only with headroom
    uint64_t read_us,zip_us,write_us; ///< 分片累计，不计空闲 / Slice totals excluding idle time
    bool owns_temp; ///< 当前任务已创建 / Created by this writer
};
static inline const uint8_t *gray_row_const(const gray_page_t *p,unsigned y){
    return p->strips[y>>GRAY_STRIP_SHIFT]+(size_t)(y&(GRAY_STRIP_ROWS-1u))*p->row_bytes;
}
static size_t gray_strip_bytes(const gray_page_t *p,unsigned si){
    unsigned rows=p->head.h-si*GRAY_STRIP_ROWS;
    if(rows>GRAY_STRIP_ROWS)rows=GRAY_STRIP_ROWS;
    return (size_t)p->row_bytes*rows;
}
static size_t gray_bytes(void *ctx){
    gray_page_t *p=ctx;return p->charged;
}
static void gray_drop(void *ctx){
    gray_page_t *p=ctx;
    if(p->group && p->group->prerender==p)p->group->prerender=NULL;
    for(unsigned i=0;i<p->strip_count;i++){pn_free(p->strips[i]);p->strips[i]=NULL;}
    p->from_tf=false;p->fmt=GRAY_FMT_NONE;p->row_bytes=0;p->write_retries=0;p->strip_count=0;p->size=0;p->charged=0;p->ready=p->dirty=p->opaque=false;
}
static gray_page_t *gray_victim(gray_cache_t *g,bool filled){
    gray_page_t *old=NULL;
    for(unsigned i=0;i<GRAY_SLOTS;i++){
        gray_page_t *v=&g->page[i];
        if(!v->owner.pool || v==g->writing || v==g->loading || v==g->capture ||
           pn_cache_owner_protected(v->owner.pool,&v->owner))continue;
        if(!v->strip_count){if(!filled)return v;continue;}
        if(!old || v->age<old->age)old=v;
    }
    return old;
}
static size_t gray_trim(void *ctx,size_t target){
    gray_page_t *v=ctx;
    if(gray_victim(v->group,true)!=v)return 0;
    size_t n=gray_bytes(v);
    if(target)gray_drop(v);
    return n;
}
static void gray_register(gray_cache_t *g,pn_pool_t *pool){
    for(unsigned i=0;i<GRAY_SLOTS;i++){
        gray_page_t *v=&g->page[i];v->group=g;
        pn_cache_attach(pool,&v->owner,PN_CACHE_GRAY,v,gray_bytes,gray_drop);
        v->owner.trim=gray_trim;v->owner.policy=PN_CACHE_EVICT_PURE;
    }
}
static bool gray_medium(app_t *a){
    if(a->lost || pn_media_validate(a->media,&a->book_lease)!=PN_OK)return false;
#ifdef PN_ARCHIVE_WATCH
    if(a->watch.active)return archive_watch_check(&a->watch,&a->book_file)==PN_OK;
#endif
    return pn_text_file_immutable(&a->raw_book_source);
}
static pn_book_id_t gray_key(app_t *a,const char *path,const pn_frame_t *view,pn_image_kind_t kind){
    pn_identity_accumulator_t sha;pn_book_id_t id;
    pn_identity_accumulator_init(&sha);
    pn_identity_accumulator_update(&sha,a->book.sha256,32);
    pn_identity_accumulator_update(&sha,&view->width,sizeof view->width);
    pn_identity_accumulator_update(&sha,&view->height,sizeof view->height);
    if(PN_COMIC_FAST_GRAY && kind==PN_IMAGE_JPEG){
        const uint8_t version=1;pn_identity_accumulator_update(&sha,&version,sizeof version);
    }
    pn_identity_accumulator_update(&sha,path,strlen(path));
    pn_identity_accumulator_finish(&sha,&id);return id;
}
static pn_book_id_t gray_packed_key(app_t *a,const char *path,const pn_frame_t *view,pn_image_rect_t r){
    pn_identity_accumulator_t sha;pn_book_id_t key;
    pn_identity_accumulator_init(&sha);
    pn_identity_accumulator_update(&sha,"PN4B1",5);
    pn_identity_accumulator_update(&sha,a->book.sha256,32);
    uint32_t geometry[]={(uint32_t)view->width,(uint32_t)view->height,(uint32_t)r.x,(uint32_t)r.y,(uint32_t)r.width,(uint32_t)r.height};
    uint8_t flags=a->style.comic&(PN_COMIC_ORIGINAL|PN_COMIC_BLACK),version=PN_COMIC_FAST_GRAY?1:0;
    uint16_t tone=a->style.comic_tone;
    uint32_t length=(uint32_t)strlen(path);
    pn_identity_accumulator_update(&sha,geometry,sizeof geometry);
    pn_identity_accumulator_update(&sha,&flags,sizeof flags);
    pn_identity_accumulator_update(&sha,&tone,sizeof tone);
    pn_identity_accumulator_update(&sha,&version,sizeof version);
    pn_identity_accumulator_update(&sha,&length,sizeof length);
    pn_identity_accumulator_update(&sha,path,length);
    pn_identity_accumulator_finish(&sha,&key);return key;
}
static bool gray_name(char *name,size_t n,unsigned slot,bool temp){
    const char *root=pn_page_index_tf_directory();
    if(!root)return false;
    int len=snprintf(name,n,"%s/" PN_SD_COMIC_LEAF "/g%03u.%s",root,slot,temp?"tmp":"pgy");
    return len>0 && (size_t)len<n;
}
static gray_format_t gray_format(const gray_header_t *h){
    if(!memcmp(h->magic,"PNGRAY01",8))return GRAY_FMT_8BIT;
    if(!memcmp(h->magic,"PNGRAY4B",8))return GRAY_FMT_4BPP;
    return GRAY_FMT_NONE;
}
static bool gray_header_ok(const gray_header_t *h){
    return gray_format(h)!=GRAY_FMT_NONE && h->w && h->h && h->w<=1216 && h->h<=1216 &&
        h->w*h->h<=GRAY_MAX && h->check==pn_crc32_update(0,(const uint8_t *)h,offsetof(gray_header_t,check));
}
#ifdef ESP_PLATFORM
#define gray_stat stat
#else
#define gray_stat lstat
#endif
static bool gray_owned_or_absent(const char *name,const gray_page_t *replacement){
    struct stat st;
    if(gray_stat(name,&st))return errno==ENOENT;
    if(!S_ISREG(st.st_mode))return false;
    gray_header_t h;FILE *f=fopen(name,"rb");if(!f)return false;
    bool ok=fread(&h,1,sizeof h,f)==sizeof h && gray_header_ok(&h);
    if(ok && replacement && replacement->fmt==GRAY_FMT_4BPP && gray_format(&h)==GRAY_FMT_8BIT &&
       h.w==replacement->head.w && h.h==replacement->head.h && (uint64_t)st.st_size==sizeof h+(size_t)h.w*h.h &&
       !memcmp(h.key.sha256,replacement->raw_key.sha256,32))ok=false;
    return !fclose(f) && ok;
}
static void gray_end_write(app_t *a,bool soft_abort){
    gray_cache_t *g=a->gray;if(!g || !g->writing)return;
    gray_page_t *p=g->writing;
    bool clean=!g->out || !fclose(g->out);
    g->out=NULL;
    bool valid=pn_media_validate(a->media,&g->lease)==PN_OK;
    if(g->owns_temp && valid && remove(g->temp))clean=false;
    g->owns_temp=false;
    if(g->lease.ticket)(void)pn_media_release(a->media,&g->lease);
    if(soft_abort && valid && clean && gray_medium(a) && p->ready && p->strip_count && p->size && p->write_retries<2){
        p->dirty=true;p->write_retries++;
    }
    pn_cache_unpin(&p->owner);g->writing=NULL;
    if(soft_abort || !clean)pn_profile_observe(a->pool,p->dirty?"epub.gray.retry":"epub.gray.abort",clean?PN_CANCELLED:PN_IO,g->write_us,NULL);
}
static bool gray_write_slice(app_t *a){
    gray_cache_t *g=a->gray;if(!g)return false;
    if(!gray_medium(a)){gray_end_write(a,false);return false;}
    if(pn_cancel_checkpoint()!=PN_OK)return false;
    gray_page_t *p=g->writing;
    if(!p){
        for(unsigned i=0;i<GRAY_SLOTS;i++)if(g->page[i].dirty && (!p || g->page[i].age<p->age))p=&g->page[i];
        if(!p)return false;
        const char *root=pn_page_index_tf_directory();char dir[384];uint64_t avail;
        if(!root || !gray_name(g->temp,sizeof g->temp,p->slot,true) || !gray_name(g->target,sizeof g->target,p->slot,false))return false;
        if(pn_media_acquire(a->media,PN_MEDIA_CACHE_WRITE,&g->lease)!=PN_OK)return false;
        g->writing=p;pn_cache_pin(&p->owner);p->dirty=false;
        snprintf(dir,sizeof dir,"%s/" PN_SD_COMIC_LEAF,root);
        struct stat st;
        if((mkdir(root,0700) && errno!=EEXIST) || gray_stat(root,&st) || !S_ISDIR(st.st_mode) ||
           (mkdir(dir,0700) && errno!=EEXIST) || gray_stat(dir,&st) || !S_ISDIR(st.st_mode) ||
           pn_reading_tf_space(root,&avail)!=PN_OK || avail<p->size+4u*1024u*1024u ||
           !gray_owned_or_absent(g->temp,NULL) || !gray_owned_or_absent(g->target,p))goto fail;
        g->out=fopen(g->temp,"wb");if(!g->out)goto fail;
        g->owns_temp=true;g->written=0;g->write_crc=0;
        gray_header_t h=p->head;h.crc=0;h.check=pn_crc32_update(0,(const uint8_t *)&h,offsetof(gray_header_t,check));
        if(fwrite(&h,1,sizeof h,g->out)!=sizeof h)goto fail;
        return true;
    }
    if(pn_media_validate(a->media,&g->lease)!=PN_OK)goto fail;
    if(g->written<p->size){
        size_t strip_cap=(size_t)p->row_bytes*GRAY_STRIP_ROWS;
        unsigned si=(unsigned)(g->written/strip_cap);
        size_t soff=g->written%strip_cap;
        size_t srem=gray_strip_bytes(p,si)-soff;
        size_t n=p->size-g->written;if(n>GRAY_CHUNK)n=GRAY_CHUNK;
        if(n>srem)n=srem;
        const uint8_t *src=p->strips[si]+soff;
        if(fwrite(src,1,n,g->out)!=n)goto fail;
        g->write_crc=(uint32_t)crc32(g->write_crc,src,(uInt)n);g->written+=n;return true;
    }
    p->head.crc=g->write_crc;
    p->head.check=pn_crc32_update(0,(const uint8_t *)&p->head,offsetof(gray_header_t,check));
    if(fseek(g->out,0,SEEK_SET) || fwrite(&p->head,1,sizeof p->head,g->out)!=sizeof p->head || fflush(g->out) || fsync(fileno(g->out)))goto fail;
    int rc=fclose(g->out);g->out=NULL;
    if(rc || !gray_owned_or_absent(g->target,p) || pn_media_validate(a->media,&g->lease)!=PN_OK)goto fail;
    if(remove(g->target) && errno!=ENOENT)goto fail;
    if(rename(g->temp,g->target))goto fail;
    g->owns_temp=false;pn_profile_observe(a->pool,"epub.gray.stored",PN_OK,0,NULL);
    gray_end_write(a,false);return true;
fail:
    pn_profile_observe(a->pool,"epub.gray.write-fallback",PN_IO,0,NULL);
    gray_end_write(a,false);return false;
}
static bool gray_write_step(app_t *a){
    gray_cache_t *g=a->gray;
    if(!g)return false;
    if(!g->writing)g->write_us=0;
    uint64_t start=pn_profile_time();
    bool active=gray_write_slice(a);
    g->write_us+=pn_profile_time()-start;
    if(!g->writing && active)pn_profile_observe(a->pool,"epub.gray.write",PN_OK,g->write_us,NULL);
    return active;
}
static void gray_end_load(gray_cache_t *g,bool ok){
    if(!g || !g->loading)return;
    gray_page_t *p=g->loading;g->loading=NULL;
    if(g->in)fclose(g->in);
    g->in=NULL;pn_zip_stream_close(&g->stream);pn_free(g->buf);g->buf=NULL;
    if(ok)g->verified[p->slot%64u]=p->head.key;
    p->from_tf=p->ready=ok;pn_cache_unpin(&p->owner);
    if(!ok)gray_drop(p);
}
static pn_status_t gray_read_step(app_t *a){
    gray_cache_t *g=a->gray;gray_page_t *p=g->loading;
    if(!gray_medium(a))goto fail;
    if(g->stream.impl){
        // 同一次 ZIP 小读不可半途取消，否则流会永久标错。下一片前响应输入。/ Yield between reads, never poison a ZIP stream midway through a bounded slice.
        pn_cancel_scope_t scope;pn_cancel_enter(&scope,NULL,NULL);
        uint64_t start=pn_profile_time();
        size_t n=0;pn_status_t s=pn_zip_stream_read(&g->stream,g->buf,8192,&n);
        g->zip_us+=pn_profile_time()-start;
        pn_cancel_leave(&scope);
        if(s==PN_OK && n)return PN_BUSY;
        if(s!=PN_EMPTY || !pn_zip_stream_verified(&g->stream))goto fail;
        pn_zip_stream_close(&g->stream);
    }
    if(g->read<p->size){
        size_t strip_cap=(size_t)p->row_bytes*GRAY_STRIP_ROWS;
        unsigned si=(unsigned)(g->read/strip_cap);
        size_t soff=g->read%strip_cap;
        size_t srem=gray_strip_bytes(p,si)-soff;
        size_t n=p->size-g->read;if(n>GRAY_CHUNK)n=GRAY_CHUNK;
        if(n>srem)n=srem;
        uint8_t *dst=p->strips[si]+soff;
        uint64_t start=pn_profile_time();
        size_t got=fread(dst,1,n,g->in);
        g->read_us+=pn_profile_time()-start;
        if(got!=n)goto fail;
        g->read_crc=(uint32_t)crc32(g->read_crc,dst,(uInt)n);
        g->read+=n;return PN_BUSY;
    }
    if(g->read_crc!=p->head.crc || fgetc(g->in)!=EOF || ferror(g->in))goto fail;
    if(g->zip_us)pn_profile_observe(a->pool,"epub.gray.zip-crc",PN_OK,g->zip_us,NULL);
    gray_end_load(g,true);pn_profile_observe(a->pool,"epub.gray.tf",PN_OK,g->read_us,NULL);return PN_OK;
fail:
    gray_end_load(g,false);pn_profile_observe(a->pool,"epub.gray.read-fallback",PN_CORRUPT,0,NULL);return PN_EMPTY;
}
static void gray_capture_end(app_t *a,pn_status_t s){
    gray_cache_t *g=a->gray;if(!g || !g->capture)return;
    gray_page_t *p=g->capture;g->capture=NULL;
    p->ready=s==PN_OK && p->opaque;
    p->dirty=p->ready && pn_page_index_tf_directory()!=NULL;
    if(p->ready)g->verified[p->slot%64u]=p->head.key;
    if(p->ready)pn_profile_observe(a->pool,"epub.gray.captured",PN_OK,0,NULL);
    pn_cache_unpin(&p->owner);
    if(!p->ready)gray_drop(p);
}
// 预绘仅保留可被回收的私有候选，前台仍要核源、拷贝和确认。/ Prerender candidates remain private and reclaimable until checked copy and presentation.
static void gray_defer_raw(app_t *a,pn_status_t status,bool bitmap){
    gray_cache_t *g=a->gray;
    if(!g || !g->capture)return;
    gray_page_t *p=g->capture;
    if(status!=PN_OK || !p->opaque || !gray_medium(a)){gray_capture_end(a,PN_CANCELLED);return;}
    g->capture=NULL;
    if(bitmap){g->prerender=p;pn_cache_unpin(&p->owner);}
    else g->staged=p;
}
static void gray_cancel_extra(app_t *a){
    gray_cache_t *g=a->gray;if(!g)return;
    if(g->scratch){
        pn_epub_image_job_close(&g->extra);
        gray_capture_end(a,PN_CANCELLED);pn_free(g->scratch);g->scratch=NULL;
    }
    g->hint[0]=0;
}
static void gray_close(app_t *a){
    gray_cancel_extra(a);
    gray_cache_t *g=a->gray;if(!g)return;
    if(g->staged){pn_cache_unpin(&g->staged->owner);g->staged=NULL;}
    gray_capture_end(a,PN_CANCELLED);gray_end_load(g,false);gray_end_write(a,false);
    for(unsigned i=0;i<GRAY_SLOTS;i++){gray_drop(&g->page[i]);pn_cache_detach(&g->page[i].owner);}
    pn_free(g);a->gray=NULL;
}
static gray_page_t *gray_find(app_t *a,const pn_book_id_t *key){
    gray_cache_t *g=a->gray;
    if(g)for(unsigned i=0;i<GRAY_SLOTS;i++){
        gray_page_t *p=&g->page[i];
        if(p!=g->staged && p!=g->prerender && p->strip_count && !memcmp(p->head.key.sha256,key->sha256,32))return p;
    }
    return NULL;
}
static gray_cache_t *gray_group(app_t *a){
    if(!a->gray && !a->pool->speculative && a->pool->cache_caps[PN_CACHE_GRAY]){
        gray_cache_t *g=pn_alloc_optional(a->pool,PN_MEM_IMAGE,sizeof *g);
        if(g){memset(g,0,sizeof *g);a->gray=g;gray_register(g,a->pool);}
    }
    return a->gray;
}
static gray_page_t *gray_refuse(app_t *a,const char *why){
    pn_profile_observe(a->pool,why,PN_NO_MEMORY,0,NULL);return NULL;
}
static gray_page_t *gray_begin(app_t *a,const char *path,const pn_frame_t *view,unsigned w,unsigned h,pn_image_kind_t kind,gray_mode_t mode){
    if(!w || !h || w>1216 || h>1216 || w*h>GRAY_MAX)return NULL;
    if(!a->pool->cache_caps[PN_CACHE_GRAY])return gray_refuse(a,"epub.gray.disabled");
    if(!gray_medium(a))return NULL;
    bool packed=mode==GRAY_CAPTURE_PACKED;
    pn_book_id_t raw=gray_key(a,path,view,kind),key=raw,final={0};
    if(kind==PN_IMAGE_JPEG){
        pn_image_rect_t r={(view->width-(int)w)/2,(view->height-(int)h)/2,(int)w,(int)h};
        final=gray_packed_key(a,path,view,r);
    }
    gray_cache_t *g=a->gray;
    gray_page_t *p=gray_find(a,&raw);
    if(!p && kind==PN_IMAGE_JPEG)p=gray_find(a,&final);
    if(packed && (p || (g && g->loading))){
        pn_profile_observe(a->pool,"epub.gray.occupied",PN_BUSY,0,NULL);return NULL;
    }
    // 同页接管分段读取，跳转才丢弃无关的推测读。/ Resume a matching partial read, discard unrelated lookahead on jumps.
    if(g && g->loading && g->loading!=p){
        gray_end_load(g,false);
    }
    if(p){
        if(p->head.w!=w || p->head.h!=h)return NULL;
        if(p->ready)p->age=++g->clock;
        return p;
    }
    if(mode==GRAY_FIND_ONLY || a->pool->speculative)return NULL;
    uint32_t index;
    if(pn_zip_find(&a->zip,path,&index)!=PN_OK)return NULL;
    // 编号图片按连续槽放置；槽冲突仍须匹配完整键。/ Numbered images occupy sequential slots, collisions still require an exact key.
    const char *end=strrchr(path,'.');
    if(end){
        const char *first=end;while(first>path && first[-1]>='0' && first[-1]<='9')first--;
        if(first!=end){index=0;while(first<end)index=(index*10u+(unsigned)(*first++-'0'))%64u;}
    }
    unsigned slot=(a->info.cbz?64u:0u)+index%64u;
    gray_format_t fmt=packed?GRAY_FMT_4BPP:GRAY_FMT_8BIT;
    if(packed)key=final;
    FILE *tf_in=NULL;gray_header_t tf_hd={0};
    // 先校验 TF 缓存头再决定是否分配，避免 TF-only 探测白分配或顶掉有效槽。
    // Validate any TF cache header before allocating so TF-only probes never allocate or evict on a miss.
    if(!packed && mode!=GRAY_CAPTURE_RAW && pn_page_index_tf_directory()){
        char name[384];struct stat st;
        if(gray_name(name,sizeof name,slot,false) && !gray_stat(name,&st) && S_ISREG(st.st_mode) &&
           st.st_size>=(off_t)sizeof tf_hd){
            FILE *f=fopen(name,"rb");
            if(f){
                if(fread(&tf_hd,1,sizeof tf_hd,f)==sizeof tf_hd && gray_header_ok(&tf_hd) &&
                   tf_hd.w==w && tf_hd.h==h){
                    gray_format_t disk=gray_format(&tf_hd);
                    pn_book_id_t expected=disk==GRAY_FMT_8BIT?raw:final;
                    if((disk==GRAY_FMT_8BIT || kind==PN_IMAGE_JPEG) &&
                       !memcmp(tf_hd.key.sha256,expected.sha256,32) &&
                       (uint64_t)st.st_size==sizeof tf_hd+(size_t)gray_row_bytes(w,disk)*h){
                        tf_in=f;fmt=disk;key=expected;
                    }
                }
                if(!tf_in)fclose(f);
            }
        }
    }
    if(mode==GRAY_LOAD_TF_ONLY && !tf_in){
        pn_profile_observe(a->pool,"epub.gray.disk-miss",PN_EMPTY,0,NULL);return NULL;
    }
    unsigned row_bytes=gray_row_bytes(w,fmt);
    size_t bytes=(size_t)row_bytes*h;
    if(!g && !(g=gray_group(a))){if(tf_in)fclose(tf_in);return gray_refuse(a,"epub.gray.group");}
    p=gray_victim(g,false);
    if(!p){if(tf_in)fclose(tf_in);return gray_refuse(a,"epub.gray.protected");}
    unsigned strips=(h+GRAY_STRIP_ROWS-1u)/GRAY_STRIP_ROWS;
    size_t overhead=(size_t)strips*pn_alloc_overhead();
    size_t headroom=tf_in?256u*1024u:768u*1024u;
    // 预留解码和布局空间，不为缓存驱逐前台工作集。/ Preserve decoder and layout headroom without reclaiming for a cache.
    if(pn_pool_available(a->pool)+p->charged<bytes+overhead+headroom){if(tf_in)fclose(tf_in);return gray_refuse(a,"epub.gray.headroom");}
    gray_drop(p);
    if(!pn_cache_allow(a->pool,PN_CACHE_GRAY,bytes+(size_t)(strips-1u)*pn_alloc_overhead())){if(tf_in)fclose(tf_in);return gray_refuse(a,"epub.gray.quota");}
    for(unsigned i=0;i<strips;i++){
        unsigned rows=h-i*GRAY_STRIP_ROWS;if(rows>GRAY_STRIP_ROWS)rows=GRAY_STRIP_ROWS;
        uint8_t *buf=pn_cache_alloc(a->pool,PN_CACHE_GRAY,PN_MEM_IMAGE,(size_t)row_bytes*rows);
        if(!buf){gray_drop(p);if(tf_in)fclose(tf_in);return gray_refuse(a,"epub.gray.strip");}
        p->strips[i]=buf;p->strip_count=i+1;p->charged+=pn_alloc_size(buf);
    }
    p->size=bytes;p->head=(gray_header_t){.magic={'P','N','G','R','A','Y','0','1'},.key=key,.w=w,.h=h};
    p->fmt=fmt;p->row_bytes=row_bytes;p->raw_key=raw;
    if(fmt==GRAY_FMT_4BPP)memcpy(p->head.magic,"PNGRAY4B",8);
    p->age=++g->clock;p->slot=slot;
    pn_profile_observe(a->pool,"epub.gray.admitted",PN_OK,0,NULL);
    if(!tf_in || g->loading){if(tf_in)fclose(tf_in);return p;}
    g->in=tf_in;g->read_us=g->zip_us=0;
    pn_cache_pin(&p->owner);g->loading=p;p->head=tf_hd;g->read=0;g->read_crc=0;
    // 采样标识不能证明图片正文。跨会话命中仍复核 ZIP 条目 CRC。/ Sample identity is not image proof. Check entry CRC across sessions.
    if(a->sampled && memcmp(g->verified[p->slot%64u].sha256,key.sha256,32)){
        g->buf=pn_alloc_optional(a->pool,PN_MEM_IMAGE,8192);
        if(!g->buf || pn_epub_resource_open(&a->epub,path,&g->stream)!=PN_OK)gray_end_load(g,false);
    }else if(source_guard(a,path)!=PN_OK)gray_end_load(g,false);
    return p->strip_count?p:NULL;
}
static void gray_bind(app_t *a,gray_page_t *p,pn_tone_t *tone){
    if(!p || !a->gray || p==a->gray->loading || p==a->gray->staged || p==a->gray->prerender || p->fmt!=GRAY_FMT_8BIT || !p->strip_count || p->ready || pn_cache_owner_protected(a->pool,&p->owner) || a->gray->capture)return;
    pn_cache_pin(&p->owner);a->gray->capture=p;p->opaque=false;
    tone->raw=NULL;tone->raw_strips=p->strips;tone->strip_shift=GRAY_STRIP_SHIFT;
    tone->width=p->head.w;tone->height=p->head.h;tone->opaque_area=&p->opaque;
}
static bool gray_rect_valid(const pn_frame_t *v,pn_image_rect_t r){
    return v->pixels && v->width>0 && v->height>0 && v->stride>=((size_t)v->width+1)/2 &&
        r.x>=0 && r.y>=0 && r.width>0 && r.height>0 && r.x<=v->width-r.width && r.y<=v->height-r.height;
}
static void gray_pack(gray_page_t *p,const pn_frame_t *view,pn_image_rect_t r){
    for(int y=0;y<r.height;y++){
        uint8_t *dst=p->strips[y>>GRAY_STRIP_SHIFT]+(size_t)(y&(GRAY_STRIP_ROWS-1))*p->row_bytes;
        if(!(r.x&1))memcpy(dst,view->pixels+(size_t)(r.y+y)*view->stride+r.x/2,r.width/2);
        else for(int x=0;x+1<r.width;x+=2)
            dst[x/2]=(uint8_t)(pn_frame_get(view,r.x+x,r.y+y)|(pn_frame_get(view,r.x+x+1,r.y+y)<<4));
        if(r.width&1)dst[r.width/2]=pn_frame_get(view,r.x+r.width-1,r.y+y);
    }
}
static void gray_paint_4bpp(pn_frame_t *view,pn_image_rect_t r,const gray_page_t *p){
    for(int y=0;y<r.height;y++){
        const uint8_t *src=gray_row_const(p,y);
        if(!(r.x&1)){
            memcpy(view->pixels+(size_t)(r.y+y)*view->stride+r.x/2,src,r.width/2);
            if(r.width&1)pn_frame_pixel(view,r.x+r.width-1,r.y+y,src[r.width/2]&15);
        }else for(int x=0;x<r.width;x++)pn_frame_pixel(view,r.x+x,r.y+y,(src[x/2]>>((x&1)*4))&15);
    }
}
// 图区在页脚前复制，显示成功前不允许命中或落盘。/ Copy before chrome, keep private until display acknowledgement.
static void gray_capture_4bpp_from_frame(app_t *a,const char *path,const pn_frame_t *view,pn_image_rect_t r){
    if(a->pool->speculative || a->lost || a->verify_book || a->isolated || !gray_rect_valid(view,r) ||
       r.x!=(view->width-r.width)/2 || r.y!=(view->height-r.height)/2 ||
       !gray_medium(a) || pn_cancel_checkpoint()!=PN_OK || pn_zip_validate(&a->zip)!=PN_OK ||
       (a->gray && a->gray->staged))return;
    if(source_guard(a,path)!=PN_OK)return;
    gray_page_t *p=gray_begin(a,path,view,r.width,r.height,PN_IMAGE_JPEG,GRAY_CAPTURE_PACKED);
    if(!p)return;
    pn_cache_pin(&p->owner);a->gray->staged=p;
    gray_pack(p,view,r);
}
static void gray_presented(app_t *a,bool ok){
    gray_cache_t *g=a->gray;if(!g || !g->staged)return;
    gray_page_t *p=g->staged;g->staged=NULL;
    if(ok && !a->verify_book && !a->isolated && !a->pool->speculative && gray_medium(a) && pn_cancel_checkpoint()==PN_OK && pn_zip_validate(&a->zip)==PN_OK){
        p->ready=true;p->dirty=pn_page_index_tf_directory()!=NULL;
        g->verified[p->slot%64u]=p->head.key;
        pn_profile_observe(a->pool,"epub.gray.captured",PN_OK,0,NULL);
    }else gray_drop(p);
    pn_cache_unpin(&p->owner);
}
static void gray_paint(app_t *a,gray_page_t *p,pn_frame_t *view,pn_image_rect_t r){
    if(!gray_rect_valid(view,r) || r.width!=(int)p->head.w || r.height!=(int)p->head.h)return;
    const char *source=p->fmt==GRAY_FMT_4BPP?(p->from_tf?"epub.gray.tf_4bpp":"epub.gray.ram_4bpp"):
        (p->from_tf?"epub.gray.tf_8bit":"epub.gray.ram_8bit");
    pn_profile_observe(a->pool,source,PN_OK,0,NULL);p->from_tf=false;
    if(p->fmt==GRAY_FMT_4BPP){
        pn_cache_pin(&p->owner);gray_paint_4bpp(view,r,p);pn_cache_unpin(&p->owner);
        pn_profile_observe(a->pool,"epub.gray.paint",PN_OK,0,NULL);return;
    }
    pn_tone_t t;comic_map(&a->style,&t);
    pn_cache_pin(&p->owner);
    // 同一相位先算好量化值，成对写入，边缘维持相邻半字节。/ Quantize once per phase, then pack pairs while preserving edge nibbles.
    for(unsigned k=0;k<16;k++)for(unsigned v=0;v<256;v++)
        a->gray->quant[k][v]=(uint8_t)pn_tone_shade(&t,v,k&3u,k>>2,true);
    for(int y=0;y<r.height;y++){
        const uint8_t *row=gray_row_const(p,(unsigned)y);
        uint8_t (*q)[256]=a->gray->quant+4*(y&3);
        uint8_t *dst=view->pixels+(size_t)(r.y+y)*view->stride;
        int x=0;
        if(r.x&1){pn_frame_pixel(view,r.x,r.y+y,q[0][row[0]]);x++;}
        for(;x+1<r.width;x+=2)
            dst[(r.x+x)/2]=(uint8_t)(q[x&3][row[x]]|(q[(x+1)&3][row[x+1]]<<4));
        if(x<r.width)pn_frame_pixel(view,r.x+x,r.y+y,q[x&3][row[x]]);
    }
    pn_cache_unpin(&p->owner);
    pn_profile_observe(a->pool,"epub.gray.paint",PN_OK,0,NULL);
}

// 连号仅作预测，实际显示必须由排版选中同一资源及尺寸。/ Predict only, rendering requires the exact resource and size chosen by layout.
static void gray_hint(app_t *a,const char *path){
    gray_cache_t *g=a->gray;if(!g || g->scratch || strlen(path)>=sizeof g->hint)return;
    strcpy(g->hint,path);char *dot=strrchr(g->hint,'.');
    if(dot)while(dot>g->hint && dot[-1]>='0' && dot[-1]<='9'){
        if(*--dot<'9'){(*dot)++;return;}
        *dot='0';
    }
    g->hint[0]=0;
}
static bool gray_extra_step(app_t *a,pn_frame_t view){
    gray_cache_t *g=a->gray;
    if(!g || !g->hint[0] || !a->bitmap.ready || !(a->style.comic&PN_COMIC_ON) || a->pool->speculative)return false;
    if(!gray_medium(a) || pn_cancel_checkpoint()!=PN_OK){gray_cancel_extra(a);return false;}
    pn_status_t s;
    if(!g->scratch){
        if(g->capture)return false;
        if(g->loading){
            if(gray_read_step(a)==PN_BUSY)return true;
            g->hint[0]=0;return true;
        }
        pn_image_info_t info;
        if(pn_epub_image_probe(a->pool,&a->epub,g->hint,&info)!=PN_OK || !info.width || !info.height)goto stop;
        pn_image_rect_t fit=comic_fit_rect(&view,info.width,info.height);
        unsigned w=fit.width,h=fit.height;
        // 复用最旧页槽的空间，避免按四张图估算三槽预算；大尺寸JPEG预抓另留稀疏系数余量。
        // Credit the replaceable oldest slot for three-page capacity; require extra sparse-DCT headroom for large-JPEG lookahead.
        gray_page_t *old=gray_victim(g,false);
        bool large_jpeg=info.kind==PN_IMAGE_JPEG && (uint64_t)info.width*info.height>=1500000u;
        size_t extra_headroom=large_jpeg?2800u*1024u:640u*1024u;
        gray_mode_t mode=GRAY_LOAD_OR_CAPTURE;
        if(!old || !w || !h || pn_pool_available(a->pool)+old->charged<(size_t)w*h*3/2+extra_headroom){
            if(!large_jpeg || !old || !w || !h || pn_pool_available(a->pool)+old->charged<(size_t)w*h+384u*1024u)goto stop;
            mode=GRAY_LOAD_TF_ONLY;
        }
        gray_page_t *p=gray_begin(a,g->hint,&view,w,h,info.kind,mode);
        if(!p || p->ready)goto stop;
        if(g->loading)return true;
        size_t size=(size_t)((w+1)/2)*h;
        g->scratch=pn_alloc_optional(a->pool,PN_MEM_IMAGE,size);
        if(!g->scratch)goto stop;
        pn_frame_t frame;
        if(!pn_frame_bind(&frame,g->scratch,size,w,h))goto stop;
        pn_frame_clear(&frame,15);
        s=pn_epub_image_job_begin(&g->extra,a->pool,&a->epub,g->hint,&frame,(pn_image_rect_t){0,0,(int)w,(int)h});
        if(s!=PN_OK)goto stop;
        g->extra_tone=(pn_tone_t){.original=true};
        gray_bind(a,p,&g->extra_tone);if(!g->extra_tone.raw && !g->extra_tone.raw_strips)goto stop;
        pn_image_job_fast_gray(&g->extra.decoder,PN_COMIC_FAST_GRAY);
        pn_image_job_tone(&g->extra.decoder,&g->extra_tone);
    }
    s=pn_epub_image_job_step(&g->extra);
    if(s==PN_BUSY)return true;
    if(s==PN_OK && g->extra_tone.opaque_area && *g->extra_tone.opaque_area)pn_profile_observe(a->pool,"epub.gray.ahead2",s,0,NULL);
    gray_capture_end(a,s);
stop:
    gray_cancel_extra(a);return false;
}
