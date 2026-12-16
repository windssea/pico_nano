/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：壁纸contain/cover/旋转预处理、PNWP A/B记录与锁屏绘制。
 * English: wallpaper contain/cover/rotation preprocessing, PNWP A/B records and lock-screen drawing.
 * 冻结：原图只读；临时分配走受限子池；记录CRC覆盖全部字节；不格式化、不擦除。
 * Frozen: sources are read-only; temporary allocations use a bounded sub-pool; record CRCs cover every byte; no formatting or erasing.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_brand.h"
#include "pn_mem_attr.h"
#include "pn_brand_image.h"
#include "pn_wallpaper.h"
#include "pn_bookmark_lock.h"
#include "pn_image.h"
#include "pn_profile.h"
#include "pn_text_file.h"
#include "pn_cache_file.h"
#include "pn_catalog.h"
#include "pn_journal.h"
#include "pn_widgets.h"
#include "pn_orientation.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include "pn_home_prefs.h"
#define SCRATCH_MAX (2u*1024u*1024u)
#define HEADER 38
#define VERSION_PORTRAIT 3u
#define VERSION_LANDSCAPE 4u ///< v4：1216×684横屏位图记录 / v4: 1216x684 landscape bitmap record
#define VERSION VERSION_LANDSCAPE
/// 只有自定义和已缓存书封包含位图；旧BOOK记录继续兼容。/ Only custom/cached-book records contain a bitmap; legacy BOOK records remain compatible.
static bool bitmap_record(const pn_lock_selection_t *s){return s->mode==PN_LOCK_CUSTOM || (s->mode==PN_LOCK_BOOK && s->cached_book);}
static bool book_identity_valid(const pn_lock_selection_t *s){uint8_t zero[32]={0};return s->mode==PN_LOCK_BOOK && memcmp(s->book.sha256,zero,sizeof zero)!=0;}
typedef struct {const pn_text_source_t *source;uint64_t offset;} file_input_t;
static void *sub_alloc(void *ctx,size_t bytes){return pn_alloc_tagged(ctx,PN_MEM_UI,bytes);}
static void sub_free(void *ctx,void *ptr){(void)ctx;pn_free(ptr);}
static pn_status_t file_read(void *ctx,uint8_t *out,size_t cap,size_t *n){
    file_input_t *f=ctx;*n=0;if(f->offset>=f->source->size)return PN_EMPTY;
    size_t got=0;pn_status_t status=f->source->read_at(f->source->ctx,f->offset,out,cap,&got);if(status!=PN_OK)return status;if(!got)return PN_IO;
    f->offset+=got;*n=got;return PN_OK;
}
static bool full_frame(const pn_frame_t *f){
    return f && f->pixels && ((f->width==684 && f->height==1216 && f->stride==342) || (f->width==1216 && f->height==684 && f->stride==608));
}
/* 旋转后坐标(x,y)对应未旋转窗口坐标；uw/uh为未旋转窗口尺寸。/ Map rotated coordinates to the unrotated window of size uw×uh. */
static void unrotate(unsigned r,int x,int y,int uw,int uh,int *ux,int *uy){
    switch(r){case 1:*ux=y;*uy=uh-1-x;break;case 2:*ux=uw-1-x;*uy=uh-1-y;break;case 3:*ux=uw-1-y;*uy=x;break;default:*ux=x;*uy=y;break;}
}
static pn_status_t prepare(pn_pool_t *pool,const pn_text_source_t *source,pn_wallpaper_transform_t t,pn_frame_t *out,pn_frame_t *alpha,bool temporary){
    const int fw=out->width,fh=out->height;
    file_input_t at={source,0};pn_image_input_t input={&at,file_read};pn_image_info_t info;
    pn_status_t status=pn_image_probe(pool,&input,&info);if(status!=PN_OK)return status;
    if(!info.width || !info.height)return PN_CORRUPT;
    if(alpha && info.kind!=PN_IMAGE_PNG)return PN_UNSUPPORTED;
    unsigned r=t.rotation&3u;uint64_t rw=r&1u?info.height:info.width,rh=r&1u?info.width:info.height;
    bool wider=rw*(uint64_t)fh>rh*(uint64_t)fw;uint64_t dw,dh;
    if(wider==(t.fit==PN_WALLPAPER_CONTAIN)){dw=(uint64_t)fw;dh=rh*(uint64_t)fw/rw;}else{dh=(uint64_t)fh;dw=rw*(uint64_t)fh/rh;}
    if(!dw)dw=1;
    if(!dh)dh=1;
    if(dw>4096 || dh>4096)return PN_LIMIT;
    int64_t ox=((int64_t)fw-(int64_t)dw)/2,oy=((int64_t)fh-(int64_t)dh)/2;
    if(dw>(uint64_t)fw){int64_t over=(int64_t)dw-fw;ox=-((t.shift+PN_WALLPAPER_SHIFT_MAX)*over/(2*PN_WALLPAPER_SHIFT_MAX));}
    if(dh>(uint64_t)fh){int64_t over=(int64_t)dh-fh;oy=-((t.shift+PN_WALLPAPER_SHIFT_MAX)*over/(2*PN_WALLPAPER_SHIFT_MAX));}
    // 私有临时帧可直接解码，失败时由调用方丢弃。/ Decode directly into private temporary frames that the caller discards on failure.
    if(temporary && !r){
        pn_image_rect_t rect={(int)ox,(int)oy,(int)dw,(int)dh};
        pn_frame_clear(out,15);at.offset=0;
        if(!alpha)return pn_image_draw(pool,&input,out,rect,&info);
        pn_frame_clear(alpha,0);
        pn_png_info_t png;
        return pn_png_draw_planes(pool,&input,out,alpha,rect,&png);
    }
    /* 旋转后矩形映射回未旋转窗口。/ Map the rotated rectangle back to the unrotated window. */
    int uw=r&1u?fh:fw,uh=r&1u?fw:fh;int64_t ux,uy,iw=r&1u?(int64_t)dh:(int64_t)dw,ih=r&1u?(int64_t)dw:(int64_t)dh;
    switch(r){case 1:ux=oy;uy=uh-ox-(int64_t)dw;break;case 2:ux=fw-ox-(int64_t)dw;uy=fh-oy-(int64_t)dh;break;case 3:ux=uw-oy-(int64_t)dh;uy=ox;break;default:ux=ox;uy=oy;break;}
    unsigned k=alpha?1:2;
    while(k>1 && ((uint64_t)iw*k>(r&1u?rh:rw) || (uint64_t)ih*k>(r&1u?rw:rh) || iw*k>4096 || ih*k>4096 || (size_t)uw*k/2*(size_t)uh*k>SCRATCH_MAX))k--;
    int sw=uw*(int)k,sh=uh*(int)k;size_t bytes=((size_t)sw+1)/2*(size_t)sh;
    uint8_t *pixels=pn_alloc_tagged(pool,PN_MEM_UI,bytes);if(!pixels)return PN_NO_MEMORY;
    pn_frame_t scratch;(void)pn_frame_bind(&scratch,pixels,bytes,sw,sh);pn_frame_clear(&scratch,15);
    uint8_t *opacity=alpha?pn_alloc_tagged(pool,PN_MEM_UI,bytes):NULL;pn_frame_t scratch_alpha;
    if(alpha && !opacity){pn_free(pixels);return PN_NO_MEMORY;}
    if(alpha){(void)pn_frame_bind(&scratch_alpha,opacity,bytes,sw,sh);pn_frame_clear(&scratch_alpha,0);}
    at.offset=0;pn_image_rect_t rect={(int)(ux*k),(int)(uy*k),(int)(iw*k),(int)(ih*k)};
    if(alpha){pn_png_info_t png;status=pn_png_draw_planes(pool,&input,&scratch,&scratch_alpha,rect,&png);}
    else status=pn_image_draw(pool,&input,&scratch,rect,&info);
    if(status==PN_OK){unsigned area=k*k;
        for(int y=0;y<fh;y++)for(int x=0;x<fw;x++){int sx,sy;unrotate(r,x,y,uw,uh,&sx,&sy);unsigned sum=0;
            for(unsigned dy=0;dy<k;dy++)for(unsigned dx=0;dx<k;dx++)sum+=pn_frame_get(&scratch,sx*(int)k+(int)dx,sy*(int)k+(int)dy);
            pn_frame_pixel(out,x,y,(uint8_t)((sum+area/2)/area));
            if(alpha)pn_frame_pixel(alpha,x,y,pn_frame_get(&scratch_alpha,sx,sy));}
    }
    pn_free(opacity);pn_free(pixels);return status;
}
static pn_status_t prepare_file_ex(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,
    pn_wallpaper_transform_t transform,size_t budget,pn_frame_t *out,pn_frame_t *alpha,bool temporary){
    if(!pool || !media || !lease || !path || !*path || !budget || !full_frame(out) || transform.rotation>3 || (transform.fit!=PN_WALLPAPER_CONTAIN && transform.fit!=PN_WALLPAPER_COVER) ||
       transform.shift<-PN_WALLPAPER_SHIFT_MAX || transform.shift>PN_WALLPAPER_SHIFT_MAX)return PN_INVALID;
    pn_status_t status=pn_media_validate(media,lease);if(status!=PN_OK)return status;
    if(lease->access==PN_MEDIA_USB)return PN_INVALID;
    pn_pool_t sub;if(pn_pool_init(&sub,budget,sub_alloc,sub_free,pool)!=0)return PN_INVALID;
    pn_text_file_t file={0};pn_text_source_t source;status=pn_text_file_open(&file,media,lease,path,&source);if(status!=PN_OK)return status;
    status=prepare(&sub,&source,transform,out,alpha,temporary);pn_status_t closed=pn_text_file_close(&file);
    return status==PN_OK?closed:status;
}
static pn_status_t prepare_file(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,
    pn_wallpaper_transform_t transform,size_t budget,pn_frame_t *out,pn_frame_t *alpha){
    return prepare_file_ex(pool,media,lease,path,transform,budget,out,alpha,false);
}
pn_status_t pn_wallpaper_prepare(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,pn_wallpaper_transform_t transform,size_t budget,pn_frame_t *out){return prepare_file(pool,media,lease,path,transform,budget,out,NULL);}
pn_status_t pn_wallpaper_prepare_banner(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,size_t budget,pn_frame_t *out){
    if(!pool || !media || !lease || !path || !*path || !budget || !out || !out->pixels || !((out->width==PN_HOME_BANNER_WIDTH && out->height==PN_HOME_BANNER_HEIGHT) || (out->width==PN_HOME_BANNER_LAND_WIDTH && out->height==PN_HOME_BANNER_LAND_HEIGHT)) || out->stride<(size_t)out->width/2u)return PN_INVALID;
    pn_status_t status=pn_media_validate(media,lease);if(status!=PN_OK)return status;
    if(lease->access==PN_MEDIA_USB)return PN_INVALID;
    pn_pool_t sub;if(pn_pool_init(&sub,budget,sub_alloc,sub_free,pool)!=0)return PN_INVALID;
    pn_text_file_t file={0};pn_text_source_t source;status=pn_text_file_open(&file,media,lease,path,&source);if(status!=PN_OK)return status;
    file_input_t at={&source,0};pn_image_input_t input={&at,file_read};pn_image_info_t info;
    status=pn_image_probe(&sub,&input,&info);
    if(status==PN_OK && (!info.width || !info.height))status=PN_CORRUPT;
    if(status==PN_OK){
        uint64_t bw=(uint64_t)out->width,bh=(uint64_t)out->height,dw=bw,dh=bh;
        if(bw==PN_HOME_BANNER_LAND_WIDTH){
            dw=info.width<bw?info.width:bw;
            dh=((uint64_t)info.height*dw+info.width/2)/info.width;
            if(dh>4096)status=PN_LIMIT;
        }else if((uint64_t)info.width*bh>(uint64_t)info.height*bw){dh=bh;dw=(uint64_t)info.width*bh/info.height;}
        else{dw=bw;dh=(uint64_t)info.height*bw/info.width;}
        if(dw>4096){dh=dh*4096/dw;dw=4096;}
        if(dh>4096){dw=dw*4096/dh;dh=4096;}
        if(!dw)dw=1;
        if(!dh)dh=1;
        int64_t ox=((int64_t)bw-(int64_t)dw)/2,oy=((int64_t)bh-(int64_t)dh)/2;
        pn_frame_clear(out,15);at.offset=0;
        pn_image_rect_t rect={(int)ox,(int)oy,(int)dw,(int)dh};
        // 输出原始 4bpp 灰阶供缓存，渲染时按用户选择的横幅深浅档位统一混白。
        // Output raw 4bpp grayscale for caching; rendering applies the chosen banner shade uniformly.
        if(status==PN_OK)status=pn_image_draw(&sub,&input,out,rect,&info);
    }
    pn_status_t closed=pn_text_file_close(&file);
    return status==PN_OK?closed:status;
}
pn_status_t pn_wallpaper_banner_cached(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,pn_frame_t *out,pn_media_t *state,const char *dir){
    if(!out || !path || !out->pixels || !out->stride || out->height<=0)return PN_INVALID;
    pn_status_t st=pn_media_validate(media,lease);if(st!=PN_OK)return st;
    // 同一缓存槽由文件与目标尺寸共同标识。/ Key the single cache slot by file and target size.
    struct stat info;char key[112];size_t bytes=out->stride*(size_t)out->height;
    bool cache=state && dir && stat(path,&info)==0;
    if(cache){
        unsigned hash=2166136261u;
        for(const unsigned char *p=(const unsigned char *)path;*p;p++)hash=(hash^*p)*16777619u;
        snprintf(key,sizeof key,"v3-%dx%d-%08x-%lld-%lld",out->width,out->height,hash,(long long)info.st_size,(long long)info.st_mtime);
        if(pn_home_banner_cache_load(state,dir,key,out->pixels,bytes)==PN_OK)return PN_OK;
    }
    st=pn_wallpaper_prepare_banner(pool,media,lease,path,1024u*1024u,out);
    if(st==PN_OK && cache)(void)pn_home_banner_cache_save(state,dir,key,out->pixels,bytes);
    return st;
}
pn_status_t pn_wallpaper_mask_prepare(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,pn_wallpaper_transform_t transform,size_t budget,pn_frame_t *gray,pn_frame_t *alpha){
    if(!full_frame(alpha) || !full_frame(gray) || alpha->width!=gray->width || alpha->height!=gray->height || alpha->pixels==gray->pixels)return PN_INVALID;
    return prepare_file(pool,media,lease,path,transform,budget,gray,alpha);
}
pn_status_t pn_wallpaper_mask_render(const pn_frame_t *gray,const pn_frame_t *alpha,pn_frame_t *underlay){
    if(!full_frame(gray) || !full_frame(alpha) || !full_frame(underlay) || gray->width!=underlay->width || gray->height!=underlay->height || alpha->width!=underlay->width || alpha->height!=underlay->height || gray->pixels==underlay->pixels || alpha->pixels==underlay->pixels)return PN_INVALID;
    // 按字节处理两像素：全透明跳过、全不透明整字节拷贝，其余与逐像素公式相同。/ Two pixels per byte: skip fully clear, copy fully opaque, otherwise the same per-pixel formula.
    int fw=underlay->width,fh=underlay->height;
    for(int y=0;y<fh;y++){const uint8_t *g=gray->pixels+(size_t)y*gray->stride,*a=alpha->pixels+(size_t)y*alpha->stride;uint8_t *u=underlay->pixels+(size_t)y*underlay->stride;
        for(int b=0;b<fw/2;b++){uint8_t mask=a[b];if(!mask)continue;if(mask==0xff){u[b]=g[b];continue;}
            unsigned out=0;for(unsigned shift=0;shift<8;shift+=4){unsigned k=(mask>>shift)&15u,under=(u[b]>>shift)&15u;
                out|=(k?(((g[b]>>shift)&15u)*k+under*(15u-k)+7u)/15u:under)<<shift;}
            u[b]=(uint8_t)out;}
    }
    return PN_OK;
}
// 遮罩预处理缓存：原图路径/大小/mtime/变换/算法版本为键，与书封缓存相同，只是可重建显示缓存，不当内容身份。
// Mask preprocessing cache keyed by source path/size/mtime/transform/algorithm version like the cover cache; a rebuildable display cache, never a content identity.
#define MASK_MAGIC "PNMK"
#define MASK_VERSION 4u ///< v4：键包含原图 SHA-256 / v4: include source SHA-256 in cache key
#define MASK_HEADER (4+2+2+2+8+8+1+1+1+2+32)
#define MASK_CHUNK 4096u
static void mput(uint8_t *p,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint64_t mget(const uint8_t *p,unsigned n){uint64_t v=0;for(unsigned i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static uint32_t mcrc(uint32_t crc,const uint8_t *p,size_t n){
    static uint32_t table[256] PN_EXT_BSS_ATTR;static bool ready;
    if(!ready){for(uint32_t i=0;i<256;i++){uint32_t v=i;for(unsigned b=0;b<8;b++)v=(v>>1)^(0xedb88320u&(0u-(v&1u)));table[i]=v;}ready=true;}
    crc=~crc;for(size_t i=0;i<n;i++)crc=table[(crc^p[i])&255u]^(crc>>8);return ~crc;
}
// 只保留当前一张遮罩的缓存，换图即覆盖，避免内部小分区堆积旧文件。/ Keep the cache for the current mask only, overwritten on change, so small internal partitions never accumulate stale files.
static bool mask_cache_path(const char *dir,char *out,size_t cap,const char *suffix){
    int n=snprintf(out,cap,"%s/" PN_WALLPAPER_MASK_CACHE "%s",dir,suffix);return n>=0 && (size_t)n<cap;
}
static void mask_header(uint8_t *p,int fw,int fh,const struct stat *info,const pn_wallpaper_transform_t *t,const pn_book_id_t *id,size_t length){
    memcpy(p,MASK_MAGIC,4);mput(p+4,MASK_VERSION,2);mput(p+6,(unsigned)fw,2);mput(p+8,(unsigned)fh,2);mput(p+10,(uint64_t)info->st_size,8);mput(p+18,(uint64_t)(int64_t)info->st_mtime,8);
    p[26]=t->rotation;p[27]=(uint8_t)t->fit;p[28]=(uint8_t)t->shift;mput(p+29,length,2);
    memcpy(p+31,id->sha256,32);
}
/// PackBits流式编码到输出块，满块回调写出；返回编码字节数或0表示写失败。/ Stream PackBits into an output block, flushing full blocks; returns the encoded size, or 0 on a write failure.
typedef struct {FILE *file;uint8_t block[MASK_CHUNK];size_t used,total;uint32_t crc;bool failed;} packer_t;
// 三种壁纸缓存只由同一owner串行编码，共用4KiB块。/ All three wallpaper cache paths encode serially on one owner, sharing a 4 KiB block.
static packer_t packer PN_EXT_BSS_ATTR;
static void pack_put(packer_t *k,const uint8_t *data,size_t n){
    while(n && !k->failed){size_t take=MASK_CHUNK-k->used<n?MASK_CHUNK-k->used:n;memcpy(k->block+k->used,data,take);k->used+=take;data+=take;n-=take;
        if(k->used==MASK_CHUNK){k->crc=mcrc(k->crc,k->block,k->used);k->failed=k->file && fwrite(k->block,1,k->used,k->file)!=k->used;k->total+=k->used;k->used=0;}}
}
static void pack(packer_t *k,const uint8_t *in,size_t n){
    size_t i=0;
    while(i<n){size_t run=1;while(i+run<n && run<128 && in[i+run]==in[i])run++;
        if(run>=2){uint8_t head[2]={(uint8_t)(257u-run),in[i]};pack_put(k,head,2);i+=run;continue;}
        size_t lit=1;while(i+lit<n && lit<128 && !(i+lit+1<n && in[i+lit]==in[i+lit+1]))lit++;
        uint8_t head=(uint8_t)(lit-1u);pack_put(k,&head,1);pack_put(k,in+i,lit);i+=lit;}
}
/// 按原生行差分编码，最多使用一行临时内存。 / Encode native row differences with at most one temporary row.
static void pack_plane(packer_t *k,const pn_frame_t *frame){
    uint8_t row[608];size_t stride=frame->stride;
    for(size_t y=0;y<(size_t)frame->height;y++){
        const uint8_t *cur=frame->pixels+y*stride;
        const uint8_t *prev=y?cur-stride:NULL;
        for(size_t x=0;x<stride;x++)row[x]=cur[x]^(prev?prev[x]:0);
        pack(k,row,stride);
    }
}
static bool pack_finish(packer_t *k){
    if(k->used){k->crc=mcrc(k->crc,k->block,k->used);if(k->file && fwrite(k->block,1,k->used,k->file)!=k->used)k->failed=true;k->total+=k->used;k->used=0;}
    return !k->failed;
}
/// 完整验证编码边界；NULL输出用于提交读回，尾部留给调用方校验。 / Fully validate encoding bounds; NULL output verifies commits, leaving the trailer for the caller.
static pn_status_t unpack(FILE *file,uint8_t *pixels,size_t bytes,size_t stride,bool delta,uint32_t *crc,size_t *encoded){
    uint8_t block[512];size_t at=0,used=0,out=0,consumed=0;unsigned remaining=0;bool repeat=false,value_pending=false;uint8_t value=0;
    while(out<bytes){
        if(!remaining || !repeat || value_pending){
            if(at==used){used=fread(block,1,sizeof block,file);at=0;if(!used)return ferror(file)?PN_IO:PN_CORRUPT;}
            uint8_t c=block[at++];*crc=mcrc(*crc,&c,1);consumed++;
            if(consumed>bytes*2u)return PN_CORRUPT;
            if(!remaining){if(c==128)return PN_CORRUPT;remaining=c<128?c+1u:257u-c;if(remaining>bytes-out)return PN_CORRUPT;repeat=c>128;value_pending=repeat;continue;}
            value=c;value_pending=false;
        }
        uint8_t v=value;if(delta && out%(size_t)PN_WALLPAPER_BYTES>=stride && pixels)v^=pixels[out-stride];
        if(pixels)pixels[out]=v;
        out++;remaining--;
    }
    if(remaining || value_pending)return PN_CORRUPT;
    if(used>at && fseek(file,-(long)(used-at),SEEK_CUR))return PN_IO;
    if(encoded)*encoded=consumed;
    return PN_OK;
}
/// 命中OK并写入两平面；缺失或键不符EMPTY；损坏CORRUPT。只用4KiB读缓冲。/ Hit OK filling both planes; missing or key mismatch EMPTY; damage CORRUPT. Uses only a 4 KiB read buffer.
static pn_status_t mask_cache_load(pn_media_t *media,const pn_media_lease_t *lease,const char *dir,const pn_lock_selection_t *s,const pn_book_id_t *id,pn_frame_t *gray,pn_frame_t *alpha){
    struct stat info;char path[PN_WALLPAPER_PATH_MAX+64];size_t length=strlen(s->source);
    if(!mask_cache_path(dir,path,sizeof path,"") || length>=PN_WALLPAPER_PATH_MAX)return PN_LIMIT;
    if(stat(s->source,&info) || !S_ISREG(info.st_mode))return PN_EMPTY;
    uint8_t expected[MASK_HEADER+PN_WALLPAPER_PATH_MAX],stored[MASK_HEADER+PN_WALLPAPER_PATH_MAX];mask_header(expected,gray->width,gray->height,&info,&s->transform,id,length);memcpy(expected+MASK_HEADER,s->source,length);
    pn_status_t status=pn_media_validate(media,lease);FILE *file=status==PN_OK?fopen(path,"rb"):NULL;
    if(status==PN_OK && !file)return errno==ENOENT?PN_EMPTY:PN_IO;
    if(status!=PN_OK)return status;
    size_t head=MASK_HEADER+length;
    if(fread(stored,1,head,file)!=head)status=PN_CORRUPT;
    else if(memcmp(stored,expected,head))status=memcmp(stored,MASK_MAGIC,4)?PN_CORRUPT:PN_EMPTY;
    else{
        uint32_t crc=mcrc(0,stored,head);size_t consumed=0;
        status=unpack(file,gray->pixels,PN_WALLPAPER_BYTES,gray->stride,true,&crc,&consumed);
        size_t alpha_bytes=0;
        if(status==PN_OK)status=unpack(file,alpha->pixels,PN_WALLPAPER_BYTES,alpha->stride,true,&crc,&alpha_bytes);
        consumed+=alpha_bytes;
        uint8_t tail[9];
        if(status==PN_OK && fread(tail,1,sizeof tail,file)!=8)status=PN_CORRUPT;
        if(status==PN_OK && (mget(tail,4)!=consumed || mget(tail+4,4)!=crc))status=PN_CORRUPT;}
    if(ferror(file) && status==PN_OK)status=PN_IO;
    if(fclose(file) && status==PN_OK)status=PN_IO;
    if(status==PN_OK)status=pn_media_validate(media,lease);
    return status;
}
/// 先写临时文件并同步再替换；失败最多丢缓存，空间不足只删临时文件。/ Write and sync a temporary file, then replace; failures lose at most the cache, and a full volume only removes the temporary file.
static pn_status_t mask_cache_store(pn_media_t *media,const pn_media_lease_t *lease,const char *dir,const pn_lock_selection_t *s,const pn_book_id_t *id,const pn_frame_t *gray,const pn_frame_t *alpha){
    struct stat info;char path[PN_WALLPAPER_PATH_MAX+64],temporary[PN_WALLPAPER_PATH_MAX+64],parent[PN_WALLPAPER_PATH_MAX+64];size_t length=strlen(s->source);
    if(!mask_cache_path(dir,path,sizeof path,"") || !mask_cache_path(dir,temporary,sizeof temporary,".tmp") || length>=PN_WALLPAPER_PATH_MAX || strlen(dir)>=sizeof parent)return PN_LIMIT;
    if(stat(s->source,&info) || !S_ISREG(info.st_mode))return PN_EMPTY;
    uint8_t header[MASK_HEADER+PN_WALLPAPER_PATH_MAX];mask_header(header,gray->width,gray->height,&info,&s->transform,id,length);memcpy(header+MASK_HEADER,s->source,length);
    size_t head=MASK_HEADER+length;
    pn_status_t status=pn_media_validate(media,lease);
    strcpy(parent,dir);char *slash=strrchr(parent,'/');
    if(status==PN_OK && slash && slash!=parent){*slash=0;if(mkdir(parent,0775) && errno!=EEXIST)status=PN_IO;}
    if(status==PN_OK && mkdir(dir,0775) && errno!=EEXIST)status=PN_IO;
    // 旧缓存先删除，内部分区需要它的空间写新文件。/ Remove the old cache first; internal partitions need its space for the new file.
    if(status==PN_OK && remove(path) && errno!=ENOENT)status=PN_IO;
    FILE *file=status==PN_OK?fopen(temporary,"wb"):NULL;if(status==PN_OK && !file)status=PN_IO;
    if(file){packer=(packer_t){.file=file,.crc=mcrc(0,header,head)};
        if(fwrite(header,1,head,file)!=head)status=PN_IO;
        if(status==PN_OK){pack_plane(&packer,gray);pack_plane(&packer,alpha);
            (void)pack_finish(&packer);
            uint8_t tail[8];mput(tail,packer.total,4);mput(tail+4,packer.crc,4);
            if(packer.failed || fwrite(tail,1,8,file)!=8 || fflush(file) || fsync(fileno(file)))status=PN_IO;}
        if(fclose(file))status=PN_IO;}
    if(status==PN_OK)status=pn_media_validate(media,lease);
    if(status==PN_OK && rename(temporary,path))status=PN_IO;
    if(status!=PN_OK && file)(void)remove(temporary);
    return status;
}
pn_status_t pn_wallpaper_mask_cache_save(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,const pn_lock_selection_t *selection,const pn_book_id_t *id,const pn_frame_t *gray,const pn_frame_t *alpha){
    if(!store || !store->media || !lease || lease->access!=PN_MEDIA_WRITE || !selection || selection->mode!=PN_LOCK_MASK || !id || !full_frame(gray) || !full_frame(alpha))return PN_INVALID;
    char dir[PN_WALLPAPER_PATH_MAX];strcpy(dir,store->slots[0]);char *slash=strrchr(dir,'/');if(!slash || slash==dir)return PN_INVALID;*slash=0;
    return mask_cache_store(store->media,lease,dir,selection,id,gray,alpha);
}

// 解码子池可以借用未固定的阅读缓存；真正分配时仍由父池决定是否回收。/ The decoder may borrow evictable reading caches; the parent pool still controls actual reclamation.
static size_t lock_decode_budget(pn_pool_t *pool){
    size_t available=pool->limit-pool->used+pn_cache_reclaimable(pool,(1u<<PN_CACHE_COUNT)-1u);
    return available>262144u?available-262144u:1u;
}
typedef struct {pn_frame_t gray,alpha,shown;bool confirmed;} mask_t;
pn_status_t pn_wallpaper_mask_open(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection){
    return pn_wallpaper_mask_open_cached(mask,pool,media,selection,NULL);
}
pn_status_t pn_wallpaper_mask_open_cached(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,const char *cache_dir){
    return pn_wallpaper_mask_open_stored(mask,pool,media,selection,cache_dir?media:NULL,cache_dir);
}
static pn_status_t open_mask(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,pn_media_t *cache_media,const char *cache_dir,bool snapshot){
    if(!mask || !pool || !media || !selection || selection->mode!=PN_LOCK_MASK || (cache_dir && (!*cache_dir || !cache_media)))return PN_INVALID;
    if(mask->impl)return PN_BUSY;
    mask_t *m=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *m);if(!m)return PN_NO_MEMORY;memset(m,0,sizeof *m);
    // 每个平面独立分配，避免长时间阅读后必须找到一块双帧连续内存。/ Allocate each plane separately so a fragmented heap need only fit one frame at a time.
    pn_frame_t *planes[]={&m->gray,&m->alpha,&m->shown};
    mask->impl=m;
    for(unsigned i=0;i<(snapshot?3u:2u);i++){
        uint8_t *pixels=pn_alloc_tagged(pool,PN_MEM_UI,PN_WALLPAPER_BYTES);
        if(!pixels){pn_wallpaper_mask_close(mask);return PN_NO_MEMORY;}
        (void)pn_frame_bind(planes[i],pixels,PN_WALLPAPER_BYTES,pn_ui_width(),pn_ui_height());
    }
    bool hit=false,identified=false;pn_book_id_t id;pn_media_lease_t lease;
    pn_status_t s=pn_media_acquire(media,PN_MEDIA_READ,&lease);
    if(s==PN_OK){
        // 同尺寸同时间戳的替换也必须使缓存失效。/ A replacement with the same size and timestamp must still invalidate the cache.
        if(cache_dir)identified=pn_identity_file_pooled(pool,media,&lease,selection->source,UINT64_MAX,&id)==PN_OK;
        if(identified){
            pn_media_lease_t cache_lease;
            if(cache_media==media)hit=mask_cache_load(media,&lease,cache_dir,selection,&id,&m->gray,&m->alpha)==PN_OK;
            else if(pn_media_acquire(cache_media,PN_MEDIA_READ,&cache_lease)==PN_OK){
                hit=mask_cache_load(cache_media,&cache_lease,cache_dir,selection,&id,&m->gray,&m->alpha)==PN_OK;
                (void)pn_media_release(cache_media,&cache_lease);
            }
        }
        if(!hit)s=prepare_file_ex(pool,media,&lease,selection->source,selection->transform,lock_decode_budget(pool),&m->gray,&m->alpha,true);
        pn_status_t released=pn_media_release(media,&lease);if(s==PN_OK)s=released;
    }
    // 写缓存失败不影响本次锁屏。/ Cache-write failures never affect this lock screen.
    if(s==PN_OK && !hit && identified && pn_media_acquire(cache_media,PN_MEDIA_WRITE,&lease)==PN_OK){
        (void)mask_cache_store(cache_media,&lease,cache_dir,selection,&id,&m->gray,&m->alpha);
        (void)pn_media_release(cache_media,&lease);
    }
    if(s!=PN_OK)pn_wallpaper_mask_close(mask);
    return s;
}
pn_status_t pn_wallpaper_mask_open_stored(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,pn_media_t *cache_media,const char *cache_dir){
    return open_mask(mask,pool,media,selection,cache_media,cache_dir,true);
}
pn_status_t pn_wallpaper_mask_open_for_lock(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,pn_media_t *cache_media,const char *cache_dir){
    return open_mask(mask,pool,media,selection,cache_media,cache_dir,false);
}
pn_status_t pn_wallpaper_mask_paint(void *ctx,pn_frame_t *frame){
    pn_wallpaper_mask_t *mask=ctx;if(!mask || !mask->impl)return PN_INVALID;
    mask_t *m=mask->impl;return pn_wallpaper_mask_render(&m->gray,&m->alpha,frame);
}
void pn_wallpaper_mask_complete(void *ctx,const pn_frame_t *frame,bool shown){
    pn_wallpaper_mask_t *mask=ctx;if(!mask || !mask->impl || !shown || !full_frame(frame))return;
    mask_t *m=mask->impl;
    if(!m->shown.pixels)return;
    memcpy(m->shown.pixels,frame->pixels,PN_WALLPAPER_BYTES);m->confirmed=true;
}
bool pn_wallpaper_mask_snapshot(const pn_wallpaper_mask_t *mask,pn_frame_t *frame){
    if(!mask || !mask->impl || !full_frame(frame))return false;
    mask_t *m=mask->impl;
    if(!m->confirmed)return false;
    memcpy(frame->pixels,m->shown.pixels,PN_WALLPAPER_BYTES);return true;
}
void pn_wallpaper_mask_close(pn_wallpaper_mask_t *mask){
    if(!mask || !mask->impl)return;
    mask_t *m=mask->impl;pn_free(m->shown.pixels);pn_free(m->alpha.pixels);pn_free(m->gray.pixels);pn_free(m);mask->impl=NULL;
}

static void put(uint8_t *p,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint64_t get(const uint8_t *p,unsigned n){uint64_t v=0;for(unsigned i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static uint32_t crc_update(uint32_t v,const uint8_t *p,size_t n){for(size_t i=0;i<n;i++){v^=p[i];for(unsigned b=0;b<8;b++)v=(v>>1)^(0xedb88320u&(0u-(v&1u)));}return v;}
pn_status_t pn_wallpaper_store_init(pn_wallpaper_store_t *store,pn_media_t *media,const char *a,const char *b){
    if(!store || !media || !a || !b || !*a || !*b || !strcmp(a,b))return PN_INVALID;
    if(strlen(a)>=PN_WALLPAPER_PATH_MAX || strlen(b)>=PN_WALLPAPER_PATH_MAX)return PN_LIMIT;
    store->media=media;strcpy(store->slots[0],a);strcpy(store->slots[1],b);return PN_OK;
}
static pn_status_t mask_store_named(const pn_wallpaper_store_t *lock_store,const char *name,pn_wallpaper_store_t *mask_store){
    if(!lock_store || !lock_store->media || !mask_store || !lock_store->slots[0][0])return PN_INVALID;
    const char *slash=strrchr(lock_store->slots[0],'/');if(!slash || slash==lock_store->slots[0])return PN_INVALID;
    char a[PN_WALLPAPER_PATH_MAX],b[PN_WALLPAPER_PATH_MAX];
    int dir_len=(int)(slash-lock_store->slots[0]);
    int na=snprintf(a,sizeof a,"%.*s/%s.a",dir_len,lock_store->slots[0],name);
    int nb=snprintf(b,sizeof b,"%.*s/%s.b",dir_len,lock_store->slots[0],name);
    if(na<=0 || (size_t)na>=sizeof a || nb<=0 || (size_t)nb>=sizeof b)return PN_LIMIT;
    return pn_wallpaper_store_init(mask_store,lock_store->media,a,b);
}
pn_status_t pn_wallpaper_mask_store_init(const pn_wallpaper_store_t *store,pn_wallpaper_store_t *target){
    return mask_store_named(store,"mask",target);
}
pn_status_t pn_wallpaper_mask_direction_store(const pn_wallpaper_store_t *store,bool landscape,pn_wallpaper_store_t *target){
    return mask_store_named(store,landscape?"mask_land":"mask_port",target);
}
pn_status_t pn_wallpaper_mask_load(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,bool landscape,pn_lock_selection_t *out){
    pn_wallpaper_store_t target;
    pn_status_t status=pn_wallpaper_mask_direction_store(store,landscape,&target);
    if(status==PN_OK)status=pn_wallpaper_load(&target,lease,out,NULL);
    if(status!=PN_EMPTY)return status;
    status=pn_wallpaper_mask_store_init(store,&target);
    if(status==PN_OK)status=pn_wallpaper_load(&target,lease,out,NULL);
    if(status!=PN_EMPTY)return status;
    pn_lock_selection_t legacy;
    status=pn_wallpaper_load(store,lease,&legacy,NULL);
    if(status!=PN_OK)return status;
    if(legacy.mode!=PN_LOCK_MASK)return PN_EMPTY;
    *out=legacy;return PN_OK;
}
pn_status_t pn_wallpaper_preserve_legacy_mask(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease){
    pn_lock_selection_t legacy;
    pn_status_t status=pn_wallpaper_load(store,lease,&legacy,NULL);
    if(status!=PN_OK || legacy.mode!=PN_LOCK_MASK)return PN_OK;
    pn_wallpaper_store_t target;
    status=pn_wallpaper_mask_store_init(store,&target);
    if(status==PN_OK){
        pn_lock_selection_t current;
        status=pn_wallpaper_load(&target,lease,&current,NULL);
        if(status==PN_EMPTY || status==PN_CORRUPT)status=pn_wallpaper_save(&target,lease,&legacy,NULL);
    }
    return status;
}
pn_status_t pn_wallpaper_mask_relocate(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,const char *old_path,const char *new_path){
    if(!old_path || (new_path && strlen(new_path)>=PN_WALLPAPER_PATH_MAX))return PN_INVALID;
    pn_status_t result=PN_OK;
    for(unsigned land=0;land<2;land++){
        pn_lock_selection_t selection;
        pn_status_t status=pn_wallpaper_mask_load(store,lease,land!=0,&selection);
        if(status==PN_OK && selection.mode==PN_LOCK_MASK && !strcmp(selection.source,old_path)){
            pn_wallpaper_store_t target;
            status=pn_wallpaper_mask_direction_store(store,land!=0,&target);
            if(new_path)strcpy(selection.source,new_path);
            else selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT};
            if(status==PN_OK)status=pn_wallpaper_save(&target,lease,&selection,NULL);
        }
        if(status!=PN_OK && status!=PN_EMPTY)result=status;
    }
    return result;
}

static pn_status_t rotation_files(const pn_wallpaper_store_t *store,bool angles,const pn_media_lease_t *lease,pn_journal_files_t *files,pn_journal_io_t *io){
    if(!store || !store->media || !lease)return PN_INVALID;
    const char *slash=strrchr(store->slots[0],'/');
    if(!slash)return PN_INVALID;
    int prefix=(int)(slash-store->slots[0]);
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];
    int na=snprintf(a,sizeof a,"%.*s/%s.a",prefix,store->slots[0],angles?"angles":"rotation");
    int nb=snprintf(b,sizeof b,"%.*s/%s.b",prefix,store->slots[0],angles?"angles":"rotation");
    if(na<0 || nb<0 || (size_t)na>=sizeof a || (size_t)nb>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(files,store->media,lease,a,b,io);
}

static unsigned angle_shift(bool landscape,bool mask){return (landscape?4u:0u)+(mask?2u:0u);}
uint8_t pn_wallpaper_rotation_angle(pn_wallpaper_rotation_t rotation,bool landscape,bool mask){
    return (uint8_t)((rotation.angles>>angle_shift(landscape,mask))&3u);
}
static pn_status_t rotation_read(const pn_journal_io_t *io,pn_wallpaper_rotation_t *out,bool *legacy){
    *legacy=false;
    pn_record_t record;
    pn_status_t status=pn_journal_load(io,&record);
    if(status==PN_EMPTY){*out=(pn_wallpaper_rotation_t){0};return PN_OK;}
    if(status!=PN_OK)return status;
    if(record.size<6 || memcmp(record.payload,"PNWR",4))return PN_CORRUPT;
    unsigned v=record.payload[4];
    if(v!=1 && v!=2)return PN_UNSUPPORTED;
    if(record.size!=5+v || record.payload[5]>(PN_WALLPAPER_ROTATE_WALL|PN_WALLPAPER_ROTATE_MASK))return PN_CORRUPT;
    *legacy=v==2;
    *out=(pn_wallpaper_rotation_t){record.payload[5],v==2?record.payload[6]:0};
    return PN_OK;
}
// 开关保持 1.4.5 可读，角度独立提交。/ Keep flags readable by 1.4.5 and commit angles separately.
static pn_status_t read_angles(const pn_journal_io_t *io,pn_wallpaper_rotation_t *out){
    pn_record_t record;
    pn_status_t status=pn_journal_load(io,&record);
    if(status==PN_EMPTY)return PN_OK;
    if(status!=PN_OK)return status;
    if(record.size!=6 || memcmp(record.payload,"PNWA",4))return PN_CORRUPT;
    if(record.payload[4]!=1)return PN_UNSUPPORTED;
    out->angles=record.payload[5];
    return PN_OK;
}
static pn_status_t load_rotation(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_wallpaper_rotation_t *out,bool *legacy){
    if(!out)return PN_INVALID;
    pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t status=rotation_files(store,false,lease,&files,&io);
    if(status==PN_OK)status=rotation_read(&io,out,legacy);
    if(status==PN_OK)status=rotation_files(store,true,lease,&files,&io);
    return status==PN_OK?read_angles(&io,out):status;
}
pn_status_t pn_wallpaper_rotation_load(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_wallpaper_rotation_t *out){
    bool legacy;
    return load_rotation(store,lease,out,&legacy);
}
static pn_status_t save_rotation_part(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,bool angles,uint8_t value){
    pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t status=rotation_files(store,angles,lease,&files,&io);
    if(status!=PN_OK)return status;
    const uint8_t payload[]={'P','N','W',angles?'A':'R',1,value};
    return pn_journal_save(&io,payload,sizeof payload);
}
pn_status_t pn_wallpaper_rotation_change(const pn_wallpaper_store_t *store,uint8_t flag,bool landscape,int angle,pn_wallpaper_rotation_t *out){
    if(!store || !store->media || !out || angle < -1 || angle>3 || (flag!=PN_WALLPAPER_ROTATE_WALL && flag!=PN_WALLPAPER_ROTATE_MASK))return PN_INVALID;
    pn_media_lease_t lease;
    pn_status_t status=pn_media_acquire(store->media,PN_MEDIA_WRITE,&lease);
    if(status!=PN_OK)return status;
    pn_wallpaper_rotation_t next;
    bool legacy;
    status=load_rotation(store,&lease,&next,&legacy);
    if(status==PN_OK){
        uint8_t old=next.angles;
        if(angle<0)next.flags^=flag;
        else{
            unsigned shift=angle_shift(landscape,flag==PN_WALLPAPER_ROTATE_MASK);
            next.angles=(uint8_t)((old&~(3u<<shift))|((unsigned)angle<<shift));
        }
        if(angle<0 || old!=next.angles){
            // 旧候选 v2 的角度须先落盘，再改写开关。/ Preserve candidate v2 angles before replacing its flags.
            if(angle>=0 || legacy)status=save_rotation_part(store,&lease,true,next.angles);
            if(status==PN_OK && (angle<0 || legacy))status=save_rotation_part(store,&lease,false,next.flags);
            pn_wallpaper_rotation_t check;
            if(status!=PN_OK && load_rotation(store,&lease,&check,&legacy)==PN_OK && !legacy &&
               check.flags==next.flags && check.angles==next.angles)status=PN_OK;
        }
        if(status==PN_OK)*out=next;
    }
    (void)pn_media_release(store->media,&lease);
    return status;
}

#define ROTATION_TRIES 3u
typedef struct {
    char path[PN_CATALOG_PATH_MAX]; ///< 供单次锁屏尝试的路径 / Path to try during one lock
    uint64_t key; ///< 避开上一张用的路径标识 / Path identifier used to avoid an immediate repeat
    uint32_t rank; ///< 本次随机排序值 / Random rank for this lock
} rotation_candidate_t;
typedef struct {
    rotation_candidate_t next[ROTATION_TRIES],last; ///< 随机候选及无替代时的上一张 / Random candidates and the previous image as a fallback
    uint64_t previous; ///< 上次成功呈现图的路径标识 / Path identifier of the last presented image
    uint32_t random; ///< 本次枚举使用的随机状态 / Random state for this traversal
    bool mask; ///< 只采集 PNG / Select PNG sources only
} rotation_scan_t;

static void rotation_visit(void *ctx,const char *path){
    rotation_scan_t *scan=ctx;
    const char *ext=strrchr(path,'.');
    if(scan->mask && (!ext || strcasecmp(ext,".png")))return;
    uint64_t key=UINT64_C(14695981039346656037);
    for(const unsigned char *p=(const unsigned char *)path;*p;p++)key=(key^*p)*UINT64_C(1099511628211);
    if(!key)key=1;
    if(key==scan->previous){
        strcpy(scan->last.path,path);
        scan->last.key=key;
        return;
    }
    // 单次扫描保留随机排名最高的少数候选，跳过坏图时不必重复扫描。/ Keep a few ranked candidates in one pass so a bad image never forces a second scan.
    uint32_t rank=scan->random;
    rank^=rank<<13;rank^=rank>>17;rank^=rank<<5;
    scan->random=rank;
    unsigned index=0;
    while(index<ROTATION_TRIES && scan->next[index].key && rank<=scan->next[index].rank)index++;
    if(index==ROTATION_TRIES)return;
    for(unsigned i=ROTATION_TRIES-1;i>index;i--)scan->next[i]=scan->next[i-1];
    scan->next[index].key=key;
    scan->next[index].rank=rank;
    strcpy(scan->next[index].path,path);
}

pn_status_t pn_wallpaper_rotation_image(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,
    pn_wallpaper_rotation_t rotation,pn_frame_t *gray,pn_frame_t *alpha){
    if(!pool || !gray)return PN_INVALID;
    const pn_wallpaper_transform_t transform={.fit=PN_WALLPAPER_CONTAIN,
        .rotation=pn_wallpaper_rotation_angle(rotation,gray->width>gray->height,alpha!=NULL)};
    return prepare_file_ex(pool,media,lease,path,transform,lock_decode_budget(pool),gray,alpha,true);
}
pn_status_t pn_wallpaper_rotation_prepare(pn_pool_t *pool,pn_media_t *media,const char *dir,uint32_t seed,
    pn_wallpaper_rotation_t rotation,uint64_t previous,const uint8_t *underlay,pn_frame_t *frame,uint64_t *chosen){
    if(!pool || !media || !full_frame(frame) || !chosen)return PN_INVALID;
    if(!dir || !*dir)return PN_EMPTY;
    pn_media_lease_t lease;
    pn_status_t status=pn_media_acquire(media,PN_MEDIA_READ,&lease);
    if(status!=PN_OK)return status;
    rotation_scan_t *scan=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *scan);
    if(!scan){(void)pn_media_release(media,&lease);return PN_NO_MEMORY;}
    memset(scan,0,sizeof *scan);
    scan->previous=previous;scan->random=seed?seed:1;scan->mask=underlay!=NULL;
    status=pn_catalog_visit_images(media,&lease,dir,rotation_visit,scan);
    if(status==PN_OK && !scan->next[0].key && !scan->last.key)status=PN_EMPTY;
    uint8_t *pixels=NULL,*opacity=NULL;
    if(status==PN_OK){
        pixels=pn_alloc_tagged(pool,PN_MEM_UI,PN_WALLPAPER_BYTES);
        if(pixels && underlay)opacity=pn_alloc_tagged(pool,PN_MEM_UI,PN_WALLPAPER_BYTES);
        if(!pixels || (underlay && !opacity))status=PN_NO_MEMORY;
    }
    pn_frame_t gray,alpha;
    uint64_t selected=0;
    if(status==PN_OK){
        (void)pn_frame_bind(&gray,pixels,PN_WALLPAPER_BYTES,frame->width,frame->height);
        if(underlay)(void)pn_frame_bind(&alpha,opacity,PN_WALLPAPER_BYTES,frame->width,frame->height);
        for(unsigned i=0;i<=ROTATION_TRIES;i++){
            const rotation_candidate_t *pick=i==ROTATION_TRIES?&scan->last:&scan->next[i];
            if(!pick->key)continue;
            status=pn_wallpaper_rotation_image(pool,media,&lease,pick->path,rotation,&gray,underlay?&alpha:NULL);
            if(status==PN_OK){selected=pick->key;break;}
            if(status==PN_CANCELLED || status==PN_STALE_MEDIA)break;
        }
    }
    pn_status_t released=pn_media_release(media,&lease);
    if(status==PN_OK)status=released;
    if(status==PN_OK){
        memmove(frame->pixels,underlay?underlay:gray.pixels,PN_WALLPAPER_BYTES);
        if(underlay)status=pn_wallpaper_mask_render(&gray,&alpha,frame);
        if(status==PN_OK)*chosen=selected;
    }
    pn_free(opacity);pn_free(pixels);
    pn_free(scan);
    return status;
}
/* 解析头部；路径另读。/ Parse the fixed header; the path is read separately. */
static bool decode_header(const uint8_t *h,pn_lock_selection_t *s,size_t *path_length){
    unsigned version=(unsigned)get(h+4,2);
    if(memcmp(h,"PNWP",4) || (version<1 || version>VERSION) || h[6]>PN_LOCK_BOOKMARK || h[7]>PN_WALLPAPER_COVER || h[8]>3 || (int8_t)h[9]<-PN_WALLPAPER_SHIFT_MAX || (int8_t)h[9]>PN_WALLPAPER_SHIFT_MAX || h[10]>1 || h[11]>1 || (version==1 && h[11]) || (h[11] && h[6]!=PN_LOCK_BOOK))return false;
    *s=(pn_lock_selection_t){.mode=(pn_lock_mode_t)h[6],.transform={(pn_wallpaper_fit_t)h[7],h[8],(int8_t)h[9]},.hint=h[10]!=0,.sequence=get(h+12,8),.source_size=get(h+20,8),.source_mtime=(int64_t)get(h+28,8)};
    s->cached_book=h[11]!=0;*path_length=(size_t)get(h+36,2);return s->sequence && *path_length<PN_WALLPAPER_PATH_MAX;
}
/* 完整校验一个槽；frame非空且为自定义时写入位图。EMPTY不存在，CORRUPT内容无效。/ Fully verify one slot, writing the bitmap into frame for custom records; EMPTY if absent, CORRUPT if invalid. */
static pn_status_t read_slot(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,unsigned slot,pn_lock_selection_t *out,pn_frame_t *frame){
    pn_status_t status=pn_media_validate(store->media,lease);if(status!=PN_OK)return status;
    FILE *file=fopen(store->slots[slot],"rb");if(!file)return errno==ENOENT?PN_EMPTY:PN_IO;
    uint8_t header[HEADER];pn_lock_selection_t s;size_t path_length=0;uint32_t crc=UINT32_MAX;
    if(fread(header,1,HEADER,file)!=HEADER)status=ferror(file)?PN_IO:PN_CORRUPT;
    else if(!decode_header(header,&s,&path_length))status=PN_CORRUPT;
    if(status==PN_OK){crc=crc_update(crc,header,HEADER);
        if(get(header+4,2)>=2){if(fread(s.book.sha256,1,32,file)!=32)status=ferror(file)?PN_IO:PN_CORRUPT;else crc=crc_update(crc,s.book.sha256,32);}
        if(status==PN_OK && s.cached_book && !book_identity_valid(&s))status=PN_CORRUPT;}
    if(status==PN_OK){if(fread(s.source,1,path_length,file)!=path_length)status=ferror(file)?PN_IO:PN_CORRUPT;else{s.source[path_length]=0;crc=crc_update(crc,(uint8_t *)s.source,path_length);if(strlen(s.source)!=path_length)status=PN_CORRUPT;}}
    bool geom_mismatch=false;
    if(status==PN_OK && bitmap_record(&s)){
        unsigned ver=(unsigned)get(header+4,2);
        bool rec_land=(ver==VERSION_LANDSCAPE);
        size_t rec_stride=rec_land?608u:342u;
        int rec_h=rec_land?684:1216;
        if(frame && (frame->width!=(rec_land?1216:684) || frame->height!=rec_h))geom_mismatch=true;
        unsigned codec=0;
        if(ver>=3){uint8_t c;if(fread(&c,1,1,file)!=1)status=PN_CORRUPT;else{codec=c;crc=crc_update(crc,&c,1);if(codec>1)status=PN_CORRUPT;}}
        uint8_t *dst_pixels=(frame && !geom_mismatch)?frame->pixels:NULL;
        if(status==PN_OK && codec){uint32_t normalized=~crc;status=unpack(file,dst_pixels,PN_WALLPAPER_BYTES,rec_stride,true,&normalized,NULL);crc=~normalized;}
        else if(status==PN_OK)for(int y=0;y<rec_h && status==PN_OK;y++){
            uint8_t row_buf[608];
            uint8_t *row=dst_pixels?dst_pixels+(size_t)y*frame->stride:row_buf;
            if(fread(row,1,rec_stride,file)!=rec_stride)status=ferror(file)?PN_IO:PN_CORRUPT;else crc=crc_update(crc,row,rec_stride);}
    }
    uint8_t tail[5];size_t n=status==PN_OK?fread(tail,1,sizeof tail,file):0;
    if(status==PN_OK && ferror(file))status=PN_IO;
    if(status==PN_OK && (n!=4 || get(tail,4)!=(~crc&UINT32_MAX)))status=PN_CORRUPT;
    if(fclose(file) && status==PN_OK)status=PN_IO;
    if(status==PN_OK)status=pn_media_validate(store->media,lease);
    if(status==PN_OK){*out=s;if(geom_mismatch)return PN_STALE_JOB;}
    return status;
}
static pn_status_t peek(const pn_wallpaper_store_t *store,unsigned slot,uint64_t *sequence){
    FILE *file=fopen(store->slots[slot],"rb");if(!file)return errno==ENOENT?PN_EMPTY:PN_IO;
    uint8_t header[HEADER];pn_lock_selection_t s;size_t length;pn_status_t status=fread(header,1,HEADER,file)==HEADER?PN_OK:ferror(file)?PN_IO:PN_CORRUPT;
    if(status==PN_OK && !decode_header(header,&s,&length))status=PN_CORRUPT;
    if(fclose(file) && status==PN_OK)status=PN_IO;
    if(status==PN_OK)*sequence=s.sequence;
    return status;
}
/* 按序号从高到低完整校验，返回首个有效槽。/ Verify slots by descending sequence and return the first valid one. */
static pn_status_t best(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_lock_selection_t *out,pn_frame_t *frame,int *which){
    uint64_t seq[2]={0,0};pn_status_t peeked[2];
    for(unsigned i=0;i<2;i++){peeked[i]=peek(store,i,&seq[i]);if(peeked[i]==PN_IO)return PN_IO;}
    if(peeked[0]==PN_EMPTY && peeked[1]==PN_EMPTY)return PN_EMPTY;
    unsigned order[2]={seq[1]>seq[0]?1u:0u,seq[1]>seq[0]?0u:1u};pn_status_t status=PN_CORRUPT;
    for(unsigned j=0;j<2;j++){unsigned i=order[j];if(peeked[i]!=PN_OK)continue;
        status=read_slot(store,lease,i,out,frame);if(status==PN_OK || status==PN_STALE_JOB){*which=(int)i;return status;}
        if(status!=PN_CORRUPT)return status;}
    return PN_CORRUPT;
}
pn_status_t pn_wallpaper_load(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_lock_selection_t *selection,pn_frame_t *frame){
    if(!store || !store->media || !lease || !selection || (frame && !full_frame(frame)))return PN_INVALID;
    pn_status_t status=pn_media_validate(store->media,lease);if(status!=PN_OK)return status;
    if(lease->access==PN_MEDIA_USB)return PN_INVALID;
    pn_lock_selection_t s;int which;status=best(store,lease,&s,frame,&which);if(status==PN_OK || status==PN_STALE_JOB)*selection=s;return status;
}
pn_status_t pn_wallpaper_save(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_lock_selection_t *selection,const pn_frame_t *bitmap){
    if(!store || !store->media || !lease || lease->access!=PN_MEDIA_WRITE || !selection || selection->mode>PN_LOCK_BOOKMARK || (bitmap_record(selection) && !full_frame(bitmap)) || (selection->cached_book && !book_identity_valid(selection)) ||
       selection->transform.rotation>3 || selection->transform.fit>PN_WALLPAPER_COVER || selection->transform.shift<-PN_WALLPAPER_SHIFT_MAX || selection->transform.shift>PN_WALLPAPER_SHIFT_MAX)return PN_INVALID;
    size_t path_length=strnlen(selection->source,PN_WALLPAPER_PATH_MAX);if(path_length>=PN_WALLPAPER_PATH_MAX)return PN_LIMIT;
    pn_status_t status=pn_media_validate(store->media,lease);if(status!=PN_OK)return status;
    // 位图记录需要内部分区空间：先删同目录的遮罩缓存（可重建）。/ Bitmap records need internal partition space: remove the rebuildable mask cache in the same directory first.
    if(bitmap_record(selection)){char cache[PN_WALLPAPER_PATH_MAX+64];const char *slash=strrchr(store->slots[0],'/');
        if(slash){int n=snprintf(cache,sizeof cache,"%.*s/" PN_WALLPAPER_MASK_CACHE,(int)(slash-store->slots[0]),store->slots[0]);if(n>0 && (size_t)n<sizeof cache)(void)remove(cache);}}
    pn_lock_selection_t current;int which=-1;status=best(store,lease,&current,NULL,&which);
    if(status!=PN_OK && status!=PN_EMPTY && status!=PN_CORRUPT)return status;
    uint64_t sequence=status==PN_OK?current.sequence+1:1;if(!sequence)return PN_LIMIT;
    if(status==PN_CORRUPT){uint64_t seq;for(unsigned i=0;i<2;i++)if(peek(store,i,&seq)==PN_OK && seq>=sequence)sequence=seq+1;}
    unsigned target=which==0?1u:0u;
    bool land_bitmap=bitmap_record(selection) && bitmap && bitmap->width==1216 && bitmap->height==684;
    unsigned save_ver=land_bitmap?VERSION_LANDSCAPE:VERSION_PORTRAIT;
    uint8_t header[HEADER];memcpy(header,"PNWP",4);put(header+4,save_ver,2);header[6]=(uint8_t)selection->mode;header[7]=(uint8_t)selection->transform.fit;header[8]=selection->transform.rotation;
    header[9]=(uint8_t)selection->transform.shift;header[10]=selection->hint?1:0;header[11]=selection->cached_book?1:0;put(header+12,sequence,8);put(header+20,selection->source_size,8);put(header+28,(uint64_t)selection->source_mtime,8);put(header+36,path_length,2);
    FILE *file=fopen(store->slots[target],"wb");if(!file)return PN_IO;
    uint32_t crc=crc_update(UINT32_MAX,header,HEADER);bool error=fwrite(header,1,HEADER,file)!=HEADER;
    crc=crc_update(crc,selection->book.sha256,32);if(!error && fwrite(selection->book.sha256,1,32,file)!=32)error=true;
    crc=crc_update(crc,(const uint8_t *)selection->source,path_length);if(!error && fwrite(selection->source,1,path_length,file)!=path_length)error=true;
    if(bitmap_record(selection) && !error){
        // 先计数再选较小编码；高熵图回退原生4bpp，绝不增加像素存储。 / Count first and select the smaller encoding; high-entropy images retain native 4bpp without expanding pixel storage.
        packer=(packer_t){0};pack_plane(&packer,bitmap);(void)pack_finish(&packer);
        uint8_t codec=packer.total<PN_WALLPAPER_BYTES?1:0;crc=crc_update(crc,&codec,1);if(fwrite(&codec,1,1,file)!=1)error=true;
        if(codec && !error){packer=(packer_t){.file=file,.crc=~crc};pack_plane(&packer,bitmap);error=!pack_finish(&packer);crc=~packer.crc;}
        else for(int y=0;y<bitmap->height && !error;y++){const uint8_t *row=bitmap->pixels+(size_t)y*bitmap->stride;crc=crc_update(crc,row,bitmap->stride);if(fwrite(row,1,bitmap->stride,file)!=bitmap->stride)error=true;}
    }
    uint8_t tail[4];put(tail,~crc&UINT32_MAX,4);if(!error && fwrite(tail,1,4,file)!=4)error=true;
    if(!error && (fflush(file) || fsync(fileno(file))))error=true;
    if(fclose(file))error=true;
    if(error)return PN_IO;
    status=pn_media_validate(store->media,lease);if(status!=PN_OK)return status;
    /* 读回新槽确认CRC。/ Read the new slot back to confirm its CRC. */
    pn_lock_selection_t check;status=read_slot(store,lease,target,&check,NULL);
    if(status==PN_OK && check.sequence!=sequence)status=PN_CORRUPT;
    if(status==PN_OK)selection->sequence=sequence;
    return status;
}

static pn_status_t string_read(void *ctx,uint64_t off,uint8_t *out,size_t cap,size_t *n){const char *s=ctx;size_t size=strlen(s);if(off>size)return PN_INVALID;size_t take=size-(size_t)off;if(take>cap)take=cap;memcpy(out,s+off,take);*n=take;return PN_OK;}
#include "pn_wallpaper_preview.inc"

/* 测量或绘制一行；缺字用方框占位。/ Measure or draw one line; missing glyphs become boxes. */
static pn_status_t line(pn_font_t *font,pn_frame_t *frame,int max_w,const char *s,int x_64,int baseline,int32_t *width){
    pn_text_source_t source={(void *)s,strlen(s),string_read,NULL};pn_text_reader_t reader;pn_status_t status=pn_text_open(&reader,&source,PN_TEXT_UTF8);if(status!=PN_OK)return status;
    pn_text_char_t c;int32_t cursor=0;
    while((status=pn_text_next(&reader,&c))==PN_OK){int32_t advance;pn_status_t measured=pn_font_advance(font,c.codepoint,&advance);if(measured==PN_EMPTY)advance=font->pixels*64;else if(measured!=PN_OK)return measured;
        if(advance<0 || advance>max_w*64 || cursor>max_w*64)return PN_LIMIT;
        if(frame){int left=(x_64+cursor)/64;
            if(measured==PN_EMPTY){pn_frame_rect(frame,left+2,baseline-font->pixels+4,font->pixels-6,1,0);pn_frame_rect(frame,left+2,baseline-2,font->pixels-6,1,0);pn_frame_rect(frame,left+2,baseline-font->pixels+4,1,font->pixels-6,0);pn_frame_rect(frame,left+font->pixels-5,baseline-font->pixels+4,1,font->pixels-6,0);}
            else{status=pn_font_draw(font,frame,c.codepoint,x_64+cursor,baseline,PN_FONT_GRAY);if(status!=PN_OK)return status;}}
        cursor+=advance;
    }
    if(status!=PN_EMPTY)return status;
    if(width)*width=cursor;
    return PN_OK;
}
static pn_status_t centered(pn_font_t *font,pn_frame_t *frame,const char *s,int pixels,int baseline){
    pn_status_t status=pn_font_size(font,pixels);if(status!=PN_OK)return status;
    int32_t width;status=line(font,NULL,frame->width,s,0,baseline,&width);if(status!=PN_OK)return status;
    int32_t x=(frame->width*64-width)/2;if(x<0)x=0;return line(font,frame,frame->width,s,x,baseline,NULL);
}
pn_status_t pn_lock_render(const pn_lock_selection_t *selection,pn_font_t *font,const char *hint,pn_frame_t *frame){
    if(!selection || selection->mode>PN_LOCK_BOOKMARK || !font || !font->impl || !hint || !full_frame(frame))return PN_INVALID;
    if(selection->mode==PN_LOCK_BOOKMARK){pn_bookmark_lock_t empty={.battery=-1};return pn_bookmark_lock_render(&empty,NULL,font,"",frame);}
    int original=font->pixels;pn_status_t status=PN_OK;
    if(selection->mode==PN_LOCK_DEFAULT){
        status=pn_brand_image_render(frame);
    }else if(selection->mode==PN_LOCK_SIMPLE){
        pn_frame_clear(frame,15);status=centered(font,frame,PN_BRAND_NAME,56,frame->height/2);
    }
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
