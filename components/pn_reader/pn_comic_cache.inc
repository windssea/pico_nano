// SPDX-License-Identifier: Apache-2.0
// 单书、可丢弃的灰度页，原图和进度永远不在缓存目录内。/ Disposable per-book grays, separate from originals and progress.
#include "pn_reading_store.h"
#include <zlib.h>
#define GRAY_SLOTS 3
#define GRAY_MAX (684u*1216u)
#define GRAY_CHUNK 16384u
typedef struct {
    uint8_t magic[8]; ///< 版本和格式 / Version and format
    pn_book_id_t key; ///< 书、资源、方向和视口 / Book, resource, orientation and viewport
    uint32_t w,h,crc,check; ///< 缩图大小、内容和头校验 / Scaled dimensions, body and header checks
} gray_header_t;
typedef struct {
    gray_cache_t *group; ///< 活动任务和页龄所属组 / Active jobs and recency group
    pn_cache_owner_t owner; ///< 内存回收接口 / Reclamation hook
    gray_header_t head; ///< 持久头 / Serialized header
    uint8_t *pixels; ///< 未调色亮度 / Untoned luminance
    size_t size; ///< 计费有效载荷 / Charged payload
    unsigned age,slot; ///< 最近使用和磁盘槽 / Recency and disk slot
    bool ready,opaque,dirty; ///< 已核验、不透明、待保存 / Verified, opaque and write pending
} gray_page_t;
struct gray_cache {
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
    bool owns_temp; ///< 当前任务已创建 / Created by this writer
};
static size_t gray_bytes(void *ctx){
    gray_page_t *p=ctx;return p->pixels?p->size+pn_alloc_overhead():0;
}
static void gray_drop(void *ctx){
    gray_page_t *p=ctx;pn_free(p->pixels);p->pixels=NULL;p->size=0;p->ready=p->dirty=p->opaque=false;
}
static gray_page_t *gray_victim(gray_cache_t *g,bool filled){
    gray_page_t *old=NULL;
    for(unsigned i=0;i<GRAY_SLOTS;i++){
        gray_page_t *v=&g->page[i];
        if(v==g->writing || v==g->loading || v==g->capture ||
           pn_cache_owner_protected(v->owner.pool,&v->owner))continue;
        if(!v->pixels){if(!filled)return v;continue;}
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
static pn_book_id_t gray_key(app_t *a,const char *path,const pn_frame_t *view){
    pn_identity_accumulator_t sha;pn_book_id_t id;
    pn_identity_accumulator_init(&sha);
    pn_identity_accumulator_update(&sha,a->book.sha256,32);
    pn_identity_accumulator_update(&sha,&view->width,sizeof view->width);
    pn_identity_accumulator_update(&sha,&view->height,sizeof view->height);
    pn_identity_accumulator_update(&sha,path,strlen(path));
    pn_identity_accumulator_finish(&sha,&id);return id;
}
static bool gray_name(char *name,size_t n,unsigned slot,bool temp){
    const char *root=pn_page_index_tf_directory();
    if(!root)return false;
    int len=snprintf(name,n,"%s/" PN_SD_COMIC_LEAF "/g%03u.%s",root,slot,temp?"tmp":"pgy");
    return len>0 && (size_t)len<n;
}
static bool gray_header_ok(const gray_header_t *h){
    return !memcmp(h->magic,"PNGRAY01",8) && h->w && h->h && h->w<=1216 && h->h<=1216 &&
        h->w*h->h<=GRAY_MAX && h->check==pn_crc32_update(0,(const uint8_t *)h,offsetof(gray_header_t,check));
}
#ifdef ESP_PLATFORM
#define gray_stat stat
#else
#define gray_stat lstat
#endif
static bool gray_owned_or_absent(const char *name){
    struct stat st;
    if(gray_stat(name,&st))return errno==ENOENT;
    if(!S_ISREG(st.st_mode))return false;
    gray_header_t h;FILE *f=fopen(name,"rb");if(!f)return false;
    bool ok=fread(&h,1,sizeof h,f)==sizeof h && gray_header_ok(&h);
    fclose(f);return ok;
}
static void gray_end_write(app_t *a){
    gray_cache_t *g=a->gray;if(!g || !g->writing)return;
    if(g->out)fclose(g->out);
    g->out=NULL;
    if(g->owns_temp && pn_media_validate(a->media,&g->lease)==PN_OK)(void)remove(g->temp);
    g->owns_temp=false;
    if(g->lease.ticket)(void)pn_media_release(a->media,&g->lease);
    pn_cache_unpin(&g->writing->owner);g->writing=NULL;
}
static bool gray_write_step(app_t *a){
    gray_cache_t *g=a->gray;if(!g || !gray_medium(a) || pn_cancel_checkpoint()!=PN_OK)return false;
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
           !gray_owned_or_absent(g->temp) || !gray_owned_or_absent(g->target))goto fail;
        g->out=fopen(g->temp,"wb");if(!g->out)goto fail;
        g->owns_temp=true;g->written=0;g->write_crc=0;
        gray_header_t h=p->head;h.crc=0;h.check=pn_crc32_update(0,(const uint8_t *)&h,offsetof(gray_header_t,check));
        if(fwrite(&h,1,sizeof h,g->out)!=sizeof h)goto fail;
        return true;
    }
    if(pn_media_validate(a->media,&g->lease)!=PN_OK)goto fail;
    if(g->written<p->size){
        size_t n=p->size-g->written;if(n>GRAY_CHUNK)n=GRAY_CHUNK;
        if(fwrite(p->pixels+g->written,1,n,g->out)!=n)goto fail;
        g->write_crc=(uint32_t)crc32(g->write_crc,p->pixels+g->written,(uInt)n);g->written+=n;return true;
    }
    p->head.crc=g->write_crc;
    p->head.check=pn_crc32_update(0,(const uint8_t *)&p->head,offsetof(gray_header_t,check));
    if(fseek(g->out,0,SEEK_SET) || fwrite(&p->head,1,sizeof p->head,g->out)!=sizeof p->head || fflush(g->out) || fsync(fileno(g->out)))goto fail;
    int rc=fclose(g->out);g->out=NULL;
    if(rc || !gray_owned_or_absent(g->target) || pn_media_validate(a->media,&g->lease)!=PN_OK)goto fail;
    if(remove(g->target) && errno!=ENOENT)goto fail;
    if(rename(g->temp,g->target))goto fail;
    g->owns_temp=false;pn_profile_observe(a->pool,"epub.gray.stored",PN_OK,0,NULL);
    gray_end_write(a);return true;
fail:
    pn_profile_observe(a->pool,"epub.gray.write-fallback",PN_IO,0,NULL);
    gray_end_write(a);return false;
}
static void gray_end_load(gray_cache_t *g,bool ok){
    if(!g || !g->loading)return;
    gray_page_t *p=g->loading;g->loading=NULL;
    if(g->in)fclose(g->in);
    g->in=NULL;pn_zip_stream_close(&g->stream);pn_free(g->buf);g->buf=NULL;
    if(ok)g->verified[p->slot%64u]=p->head.key;
    p->ready=ok;pn_cache_unpin(&p->owner);
}
static pn_status_t gray_read_step(app_t *a){
    gray_cache_t *g=a->gray;gray_page_t *p=g->loading;
    if(!gray_medium(a))goto fail;
    if(g->stream.impl){
        // 同一次 ZIP 小读不可半途取消，否则流会永久标错。下一片前响应输入。/ Yield between reads, never poison a ZIP stream midway through a bounded slice.
        pn_cancel_scope_t scope;pn_cancel_enter(&scope,NULL,NULL);
        size_t n=0;pn_status_t s=pn_zip_stream_read(&g->stream,g->buf,8192,&n);
        pn_cancel_leave(&scope);
        if(s==PN_OK && n)return PN_BUSY;
        if(s!=PN_EMPTY || !pn_zip_stream_verified(&g->stream))goto fail;
        pn_zip_stream_close(&g->stream);
    }
    if(g->read<p->size){
        size_t n=p->size-g->read;if(n>GRAY_CHUNK)n=GRAY_CHUNK;
        if(fread(p->pixels+g->read,1,n,g->in)!=n)goto fail;
        g->read_crc=(uint32_t)crc32(g->read_crc,p->pixels+g->read,(uInt)n);
        g->read+=n;return PN_BUSY;
    }
    if(g->read_crc!=p->head.crc || fgetc(g->in)!=EOF || ferror(g->in))goto fail;
    gray_end_load(g,true);pn_profile_observe(a->pool,"epub.gray.tf",PN_OK,0,NULL);return PN_OK;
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
    gray_capture_end(a,PN_CANCELLED);gray_end_load(g,false);gray_end_write(a);
    for(unsigned i=0;i<GRAY_SLOTS;i++){gray_drop(&g->page[i]);pn_cache_detach(&g->page[i].owner);}
    pn_free(g);a->gray=NULL;
}
static gray_page_t *gray_find(app_t *a,const pn_book_id_t *key){
    gray_cache_t *g=a->gray;
    if(g)for(unsigned i=0;i<GRAY_SLOTS;i++){
        gray_page_t *p=&g->page[i];
        if(p->pixels && !memcmp(p->head.key.sha256,key->sha256,32))return p;
    }
    return NULL;
}
static gray_page_t *gray_begin(app_t *a,const char *path,const pn_frame_t *view,unsigned w,unsigned h,bool allocate){
    if(!w || !h || w>1216 || h>1216 || w*h>GRAY_MAX || !a->pool->cache_caps[PN_CACHE_GRAY] || !gray_medium(a))return NULL;
    pn_book_id_t key=gray_key(a,path,view);
    gray_cache_t *g=a->gray;
    gray_page_t *p=gray_find(a,&key);
    // 同页接管分段读取，跳转才丢弃无关的推测读。/ Resume a matching partial read, discard unrelated lookahead on jumps.
    if(g && g->loading && g->loading!=p){
        gray_page_t *old=g->loading;gray_end_load(g,false);gray_drop(old);
    }
    if(p){
        if(p->head.w!=w || p->head.h!=h)return NULL;
        if(p->ready)p->age=++g->clock;
        return p;
    }
    if(!allocate || a->pool->speculative)return NULL;
    if(!g){
        g=pn_alloc_optional(a->pool,PN_MEM_IMAGE,sizeof *g);if(!g)return NULL;
        memset(g,0,sizeof *g);a->gray=g;
        gray_register(g,a->pool);
    }
    uint32_t index;
    if(pn_zip_find(&a->zip,path,&index)!=PN_OK)return NULL;
    p=gray_victim(g,false);
    if(!p)return NULL;
    gray_drop(p);
    // 预留解码和布局空间，不为缓存驱逐前台工作集。/ Preserve decoder and layout headroom without reclaiming for a cache.
    size_t bytes=(size_t)w*h;
    if(pn_pool_available(a->pool)<bytes+768*1024u)return NULL;
    p->pixels=pn_cache_alloc(a->pool,PN_CACHE_GRAY,PN_MEM_IMAGE,bytes);if(!p->pixels)return NULL;
    p->size=bytes;p->head=(gray_header_t){.magic={'P','N','G','R','A','Y','0','1'},.key=key,.w=w,.h=h};
    // 编号图片按连续槽放置；槽冲突仍须匹配完整键。/ Numbered images occupy sequential slots, collisions still require an exact key.
    const char *end=strrchr(path,'.');
    if(end){
        const char *first=end;while(first>path && first[-1]>='0' && first[-1]<='9')first--;
        if(first!=end){index=0;while(first<end)index=(index*10u+(unsigned)(*first++-'0'))%64u;}
    }
    p->age=++g->clock;p->slot=(a->info.cbz?64u:0u)+index%64u;
    if(g->loading || !pn_page_index_tf_directory())return p;
    char name[384];struct stat st;
    if(!gray_name(name,sizeof name,p->slot,false) || gray_stat(name,&st) || !S_ISREG(st.st_mode) ||
       (uint64_t)st.st_size!=sizeof p->head+p->size)return p;
    g->in=fopen(name,"rb");if(!g->in)return p;
    gray_header_t hd;
    if(fread(&hd,1,sizeof hd,g->in)!=sizeof hd || !gray_header_ok(&hd) || hd.w!=w || hd.h!=h || memcmp(hd.key.sha256,key.sha256,32)){
        fclose(g->in);g->in=NULL;return p;
    }
    pn_cache_pin(&p->owner);g->loading=p;p->head=hd;g->read=0;g->read_crc=0;
    // 采样标识不能证明图片正文。跨会话命中仍复核 ZIP 条目 CRC。/ Sample identity is not image proof. Check entry CRC across sessions.
    if(a->sampled && memcmp(g->verified[p->slot%64u].sha256,key.sha256,32)){
        g->buf=pn_alloc_optional(a->pool,PN_MEM_IMAGE,8192);
        if(!g->buf || pn_epub_resource_open(&a->epub,path,&g->stream)!=PN_OK)gray_end_load(g,false);
    }else if(source_guard(a,path)!=PN_OK)gray_end_load(g,false);
    return p;
}
static void gray_bind(app_t *a,gray_page_t *p,pn_tone_t *tone){
    if(!p || !p->pixels || p->ready || pn_cache_owner_protected(a->pool,&p->owner) || a->gray->capture)return;
    pn_cache_pin(&p->owner);a->gray->capture=p;p->opaque=false;
    tone->raw=p->pixels;tone->width=p->head.w;tone->height=p->head.h;tone->opaque_area=&p->opaque;
}
static void gray_paint(app_t *a,gray_page_t *p,pn_frame_t *view,pn_image_rect_t r){
    pn_tone_t t;comic_map(&a->style,&t);
    pn_cache_pin(&p->owner);
    // 同一相位先算好量化值，成对写入，边缘维持相邻半字节。/ Quantize once per phase, then pack pairs while preserving edge nibbles.
    for(unsigned k=0;k<16;k++)for(unsigned v=0;v<256;v++)
        a->gray->quant[k][v]=(uint8_t)pn_tone_shade(&t,v,k&3u,k>>2,true);
    for(int y=0;y<r.height;y++){
        const uint8_t *row=p->pixels+(size_t)y*r.width;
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
        unsigned w=view.width,h=info.height*w/info.width;
        if(h>(unsigned)view.height){h=view.height;w=info.width*h/info.height;}
        // 复用最旧页槽的空间，避免按四张图估算三槽预算。/ Credit the replaceable oldest slot when checking capacity for three pages.
        gray_page_t *old=gray_victim(g,false);
        if(!old || !w || !h || pn_pool_available(a->pool)+old->size<(size_t)w*h*3/2+640u*1024u)goto stop;
        gray_page_t *p=gray_begin(a,g->hint,&view,w,h,true);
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
        gray_bind(a,p,&g->extra_tone);if(!g->extra_tone.raw)goto stop;
        pn_image_job_tone(&g->extra.decoder,&g->extra_tone);
    }
    s=pn_epub_image_job_step(&g->extra);
    if(s==PN_BUSY)return true;
    if(s==PN_OK && g->extra_tone.opaque_area && *g->extra_tone.opaque_area)pn_profile_observe(a->pool,"epub.gray.ahead2",s,0,NULL);
    gray_capture_end(a,s);
stop:
    gray_cancel_extra(a);return false;
}
