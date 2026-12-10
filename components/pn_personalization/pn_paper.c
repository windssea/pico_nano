/* SPDX-License-Identifier: Apache-2.0
 * 中文：选中图片只加载一次，缓存压缩落卡，翻页无文件操作。 / English: load selected artwork once, compress persistent caches, and perform no file IO on turns. */
#include "pn_paper.h"
#include "pn_builtin_art.h"
#include "pn_catalog.h"
#include "pn_scan_dirs.h"
#include "pn_sd_layout.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
const char *pn_paper_directory(void){
#ifndef ESP_PLATFORM
    const char *path=getenv("PN_BACKGROUND_DIR");if(path && *path)return path;
#endif
    return PN_SD_MOUNT "/" PN_SD_BACKGROUNDS;
}
const char *pn_paper_cache_directory(void){
#ifndef ESP_PLATFORM
    const char *path=getenv("PN_BACKGROUND_CACHE");if(path && *path)return path;
#endif
    return PN_SD_MOUNT "/" PN_SD_BACKGROUND_CACHE;
}
bool pn_paper_matches(const pn_paper_t *p,const pn_style_t *s){return p && s && (s->background==PN_READING_BACKGROUND_EXTERNAL?(!strcmp(p->name,s->background_name) && !memcmp(p->identity.sha256,s->background_identity.sha256,32)):!p->name[0]);}
void pn_paper_fallback(pn_paper_t *p,const pn_style_t *s){if(p && !p->frame.pixels && s && s->background==PN_READING_BACKGROUND_EXTERNAL){memcpy(p->name,s->background_name,sizeof p->name);p->identity=s->background_identity;}}
void pn_paper_close(pn_paper_t *p){if(p){pn_free(p->frame.pixels);memset(p,0,sizeof *p);}}

typedef struct {
    pn_pool_t *pool;
    pn_media_t *media;
    const pn_media_lease_t *lease;
    const pn_style_t *style;
    const char *first;
    char *match;
    pn_status_t status;
} paper_lookup_t;

static void find_same_name(void *ctx,const char *path){
    paper_lookup_t *lookup=ctx;
    if(lookup->status!=PN_STALE_JOB || !strcmp(path,lookup->first) ||
        strcmp(strrchr(path,'/')+1,lookup->style->background_name))return;
    pn_book_id_t id;
    pn_status_t status=pn_identity_file_pooled(lookup->pool,lookup->media,lookup->lease,path,8u*1024u*1024u,&id);
    if(status==PN_LIMIT)return;
    if(status!=PN_OK){lookup->status=status;return;}
    if(memcmp(id.sha256,lookup->style->background_identity.sha256,sizeof id.sha256))return;
    strcpy(lookup->match,path);
    lookup->status=PN_OK;
}

pn_status_t pn_paper_open(pn_paper_t *p,pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const pn_style_t *s){
    if(!p || p->frame.pixels || !pool || !media || !lease || pn_style_validate(s)!=PN_OK)return PN_INVALID;
    if(s->background!=PN_READING_BACKGROUND_EXTERNAL)return PN_OK;
    char path[PN_JOURNAL_PATH_MAX];
    if(!pn_scan_dirs_find_file(PN_SCAN_CAT_BACKGROUNDS,pn_paper_directory(),s->background_name,path,sizeof path)){
        int n=snprintf(path,sizeof path,"%s/%s",pn_paper_directory(),s->background_name);if(n<1 || (size_t)n>=sizeof path)return PN_LIMIT;
    }
    uint8_t *pixels=pn_alloc_tagged(pool,PN_MEM_FRAME,PN_WALLPAPER_BYTES);if(!pixels)return PN_NO_MEMORY;
    pn_frame_t f;(void)pn_frame_bind(&f,pixels,PN_WALLPAPER_BYTES,684,1216);
    size_t free=pool->limit>pool->used?pool->limit-pool->used:0,budget=free>256u*1024u?free-256u*1024u:1;
    if(budget>2u*1024u*1024u)budget=2u*1024u*1024u;
    pn_wallpaper_transform_t transform={.fit=PN_WALLPAPER_COVER};
    const char *cache=pn_paper_cache_directory();
    pn_status_t status=pn_wallpaper_prepare_identified(pool,media,lease,path,transform,budget,&f,cache,&s->background_identity,NULL);
    if(status==PN_STALE_JOB){
        // 旧记录已有文件名和摘要，同名时按图库实际来源匹配；目录句柄关闭后再解码。/ Existing records carry name and digest; resolve aliases in the gallery and decode after closing the directories.
        char match[PN_CATALOG_PATH_MAX];
        paper_lookup_t lookup={.pool=pool,.media=media,.lease=lease,.style=s,.first=path,
            .match=match,.status=PN_STALE_JOB};
        status=pn_catalog_visit_images(media,lease,pn_paper_directory(),find_same_name,&lookup);
        if(status==PN_OK)status=lookup.status;
        if(status==PN_OK)status=pn_wallpaper_prepare_identified(pool,media,lease,match,transform,budget,&f,cache,&s->background_identity,NULL);
    }
    if(status!=PN_OK){pn_free(pixels);return status;}
    p->frame=f;p->identity=s->background_identity;memcpy(p->name,s->background_name,sizeof p->name);return PN_OK;
}
pn_status_t pn_paper_region(const pn_paper_t *p,unsigned id,pn_frame_t *f,int y,int height){
    if(id!=PN_READING_BACKGROUND_EXTERNAL)return pn_reading_background_region(id,f,y,height);
    if(!f || !f->pixels || f->width!=684 || f->height!=1216 || f->stride<342 || y<0 || height<1 || y>1216-height)return PN_INVALID;
    if(!p || !p->frame.pixels){pn_frame_rect(f,0,y,684,height,15);return PN_OK;}
    for(int row=y;row<y+height;row++)memcpy(f->pixels+(size_t)row*f->stride,p->frame.pixels+(size_t)row*342,342);
    return PN_OK;
}
pn_status_t pn_paper_draw(const pn_paper_t *p,unsigned id,pn_frame_t *f){return id==PN_READING_BACKGROUND_EXTERNAL?pn_paper_region(p,id,f,0,1216):pn_reading_background_draw(id,f);}
pn_status_t pn_paper_region_style(const pn_paper_t *p,const pn_style_t *s,pn_frame_t *f,int y,int height){
    if(!s)return PN_INVALID;
    if(!pn_style_has_bg_margins(s))return pn_paper_region(p,s->background,f,y,height);
    if(s->background!=PN_READING_BACKGROUND_EXTERNAL)return pn_reading_background_region_margins(s->background,f,y,height,s->bg_margin_top,s->bg_margin_bottom,s->bg_margin_left,s->bg_margin_right);
    return pn_paper_clip_style(p,s,f,0,y,684,height);
}
pn_status_t pn_paper_clip_style(const pn_paper_t *p,const pn_style_t *s,pn_frame_t *f,int x,int y,int w,int h){
    if(!s || !f || !f->pixels || f->width!=684 || f->height!=1216 || f->stride<342 ||
        x<0 || y<0 || w<1 || h<1 || w>684-x || h>1216-y)return PN_INVALID;
    if(s->background!=PN_READING_BACKGROUND_EXTERNAL)
        return pn_reading_background_clip(s->background,f,x,y,w,h,s->bg_margin_top,s->bg_margin_bottom,s->bg_margin_left,s->bg_margin_right);
    pn_frame_rect(f,x,y,w,h,15);
    if(!p || !p->frame.pixels)return PN_OK;
    int bx=s->bg_margin_left,by=s->bg_margin_top,bw=684-bx-s->bg_margin_right,bh=1216-by-s->bg_margin_bottom;
    if(bw<1 || bh<1)return PN_INVALID;
    int x0=x>bx?x:bx,x1=x+w<bx+bw?x+w:bx+bw;
    int y0=y>by?y:by,y1=y+h<by+bh?y+h:by+bh;
    for(int dy=y0;dy<y1;dy++){
        int sy=(dy-by)*1216/bh;
        for(int dx=x0;dx<x1;dx++)pn_frame_pixel(f,dx,dy,pn_frame_get(&p->frame,(dx-bx)*684/bw,sy));
    }
    return PN_OK;
}
pn_status_t pn_paper_draw_style(const pn_paper_t *p,const pn_style_t *s,pn_frame_t *f){
    if(!s)return PN_INVALID;
    if(!pn_style_has_bg_margins(s))return pn_paper_draw(p,s->background,f);
    return pn_paper_region_style(p,s,f,0,1216);
}
