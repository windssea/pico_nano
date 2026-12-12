#define _POSIX_C_SOURCE 200809L
#include "pn_brand.h"
#include <strings.h>
/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：书目列表绘制，已就绪封面缩略图优先，否则格式占位卡；完整路径仅在控制器保留。
 * English: catalog-list drawing preferring ready cover thumbnails over format placeholder cards, with complete paths retained by the controller.
 */
#include "pn_shelf_view.h"
#include "pn_home_prefs.h"
#include "pn_workbench.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pn_widgets.h"
#include "pn_builtin_art.h"
#include "pn_profile.h"
#include "pn_game_entry_icons.inc"
_Static_assert(sizeof pn_game_entry_icon_data<=8u*1024u,"Game entry icons exceed 8 KiB");
/* 首页共享几何常量（684×1216，方案 A 定稿）：供绘制、焦点补绘、命中与书脊手势共用。
 * Shared Home geometry constants (684x1216, finalized Plan A): used by painting, focus patches, hit testing and spine gestures. */
#define HOME_CARD_Y 190
#define HOME_CARD_H 260
#define HOME_RHYTHM_TOP 458
#define HOME_RHYTHM_SEP 756
#define HOME_RECENT_BASE 796
#define HOME_BOOKS_Y 812
#define HOME_ROW_PITCH 94
#define HOME_COVER_W 140
#define HOME_COVER_H 194
#define HOME_SPINE_OFFSET 540
#define HOME_SPINE_TOP 814
#define HOME_SPINE_BOTTOM 1085

static uint32_t gesture_hash(uint32_t h,uint32_t v){return (h^v)*16777619u;}
uint32_t pn_shelf_gesture_identity(const pn_catalog_page_t *page,const pn_shelf_options_t *options){
    uint32_t h=2166136261u;
    if(options){
        h=gesture_hash(h,(uint32_t)options->home);
        h=gesture_hash(h,options->home_recent_style);
        h=gesture_hash(h,options->home_rhythm);
    }
    if(page){
        h=gesture_hash(h,(uint32_t)page->index);
        h=gesture_hash(h,(uint32_t)page->count);
        h=gesture_hash(h,(uint32_t)page->total);
        h=gesture_hash(h,(uint32_t)page->more);
        for(size_t i=0;i<page->count && i<PN_CATALOG_PAGE_MAX;i++){
            for(const unsigned char *p=(const unsigned char *)page->items[i].path;*p;p++)h=gesture_hash(h,*p);
            h=gesture_hash(h,0xffu);
        }
    }
    return h;
}
bool pn_shelf_gesture_feed_ex(pn_shelf_gesture_t *g,bool active,bool swipe,bool home_spines,uint32_t identity,unsigned count,int x,int y,bool valid,int book,uint64_t now,int *command){
    if(!g || !command)return false;
    bool owned=g->claimed;
    if(g->down && (!active || (g->home_spines && (!home_spines || g->identity!=identity)))){
        g->blocked=true;g->swipe=false;
        if(g->home_spines)g->claimed=true;
        owned=g->claimed;
    }
    if(count && (x<0 || x>=684 || y<0 || y>=1216))valid=false;
    if(!valid || count>1){
        if(g->down && g->home_spines)g->claimed=true;
        g->blocked=true;g->swipe=false;g->empty=0;return g->claimed || owned;
    }
    if(!count){
        if(g->empty<2)g->empty++;
        if(g->empty<2)return owned;
        if(g->down && !g->blocked && g->moved && g->swipe){
            int dx=g->last_x-g->x,dy=g->last_y-g->y;
            if(abs(dx)>=100 && abs(dx)>abs(dy)*2)*command=dx<0?PN_SHELF_NEXT:PN_SHELF_PREVIOUS;
        }
        *g=(pn_shelf_gesture_t){0};return owned;
    }
    g->empty=0;if(g->blocked)return owned;
    if(!g->down){
        bool in_spine_zone=!home_spines || (y>=HOME_SPINE_TOP && y<HOME_SPINE_BOTTOM);
        g->down=true;g->x=g->last_x=x;g->y=g->last_y=y;g->began=now;g->hit=book;
        g->home_spines=home_spines && in_spine_zone;g->identity=identity;
        g->swipe=swipe && in_spine_zone;
        if(!active || (home_spines?!in_spine_zone:((y<266 && book!=PN_SHELF_FOLDER) || y>=1104))){
            g->blocked=true;return false;
        }
    }
    if(!active){g->blocked=true;g->swipe=false;return owned;}
    if(g->home_spines && (y<HOME_SPINE_TOP || y>=HOME_SPINE_BOTTOM)){
        g->blocked=true;g->swipe=false;g->claimed=true;return true;
    }
    g->last_x=x;g->last_y=y;
    if(abs(y-g->y)>80 && abs(y-g->y)>=abs(x-g->x))g->swipe=false;
    if(abs(x-g->x)>20 || abs(y-g->y)>20){g->moved=true;g->claimed=true;}
    if(!g->moved && !g->claimed && (g->hit==PN_SHELF_FOLDER || (g->hit>=0 && g->hit<PN_CATALOG_PAGE_MAX)) && now>=g->began && now-g->began>=600){
        g->claimed=true;g->swipe=false;*command=g->hit==PN_SHELF_FOLDER?PN_SHELF_DELETE_FOLDER:PN_SHELF_MORE+g->hit;
    }
    return g->claimed;
}
bool pn_shelf_gesture_feed(pn_shelf_gesture_t *g,bool active,bool swipe,unsigned count,int x,int y,bool valid,int book,uint64_t now,int *command){
    return pn_shelf_gesture_feed_ex(g,active,swipe,false,0,count,x,y,valid,book,now,command);
}
static pn_status_t rd(void *ctx,uint64_t off,uint8_t *out,size_t cap,size_t *n){const char *s=ctx;size_t size=strlen(s);if(off>size)return PN_INVALID;size_t take=size-(size_t)off;if(take>cap)take=cap;memcpy(out,s+off,take);*n=take;return PN_OK;}
static const char *kind(pn_book_format_t f){switch(f){case PN_BOOK_TXT:return "TXT";case PN_BOOK_EPUB:return "EPUB";case PN_BOOK_FB2:return "FB2";case PN_BOOK_CBZ:return "CBZ";default:return "?";}}

/* 版式常量（Mono Glass V2，1u≈1.9px）：状态带、标题行、继续阅读卡、分类、排序行、3/4列封面网格、分页、固定底栏。
 * Layout constants (Mono Glass V2, 1u≈1.9 px): status band, title row, continue card, categories, sort row, a three/four-column cover grid, paging and the fixed bottom bar. */
#define CELL_X0 32
#define COVER_W 152
#define COVER_H 210
#define CELL_PITCH 222
#define CELL_W 176
#define GRID_Y 266
#define LIST_Y 268
#define ROW_PITCH 262
#define LIST_ROW_PITCH 150
#define PROGRESS_H 8
#define LIST_ROWS 5
#define TAB_Y 1104
#define TAB_H 112
#define INFO_Y 1060
#define SEARCH_X 500
#define LAYOUT_X 560
#define CONT_Y 180
#define CONT_H 350
#define CHIP_Y 158
#define CHIP_H 58
#define CHIP_W 124
#define SORT_BASE 252
#define HOME_RECENT_MAX 4u
static const pn_shelf_options_t default_options={.battery_percent=-1};
static unsigned columns_of(const pn_shelf_options_t *o){return o && o->columns==4?4u:3u;}
static bool home_spines(const pn_shelf_options_t *o){return o->home && o->home_recent_style==PN_HOME_RECENT_SPINES;}
size_t pn_shelf_capacity(const pn_shelf_options_t *o){if(o && o->home)return home_spines(o)?PN_SPINES_PER_ROW:HOME_RECENT_MAX;
    if(o && o->list_mode)return LIST_ROWS;
    if(o && o->style==PN_SHELF_SPINES)return PN_CATALOG_PAGE_MAX;
    return columns_of(o)*3u;}
typedef struct {int x,y,w,h;} grid_box_t;
static pn_status_t shelf_pager(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,unsigned per,int y){
    unsigned current=(unsigned)(page->index/per)+1,pages=(unsigned)((page->total+per-1)/per);
    if(pages<current)pages=current;
    if(pages>1){
        for(int side=0;side<2;side++){
            bool enabled=side?page->more:page->index>0;
            int x=side?428:192;
            pn_w_round_fill(frame,x,y+2,64,34,12,enabled?PN_UI_SURFACE:PN_UI_PAPER);
            if(enabled)pn_w_round_stroke(frame,x,y+2,64,34,12,1.0f,11);
            pn_w_icon(frame,side?PN_ICON_CHEVRON:PN_ICON_BACK,x+22,y+9,20,enabled?PN_UI_INK:PN_UI_RULE);
        }
    }
    char info[48];snprintf(info,sizeof info,"%u / %u",current,pages);
    pn_status_t s=pn_font_size(font,22);
    return s==PN_OK?pn_w_text_ex(font,frame,info,262,y+26,160,PN_ALIGN_CENTER,5,false):s;
}
static int shelf_pager_hit(const pn_catalog_page_t *page,int x){
    if(!page->count || !page->total)return -1;
    if(page->index>0 && x>=180 && x<264)return PN_SHELF_PREVIOUS;
    if(page->more && x>=420 && x<504)return PN_SHELF_NEXT;
    return -1;
}
static void binding_preview(pn_frame_t *frame,unsigned columns,int x,int y,int w,int h);
/* 两种密度共用几何，绘制与命中不分叉。/ Both densities share geometry for drawing and hit testing. */
static grid_box_t grid_box(size_t i,const pn_shelf_options_t *o){
    unsigned cols=columns_of(o);int pitch=cols==4?162:CELL_PITCH,w=cols==4?134:COVER_W,h=cols==4?186:COVER_H;
    int inset=o && o->style==PN_SHELF_WOOD?4:0;
    if(inset){w-=8;h-=12;}
    return (grid_box_t){CELL_X0+(int)(i%cols)*pitch+(cols==3?12:0)+inset,GRID_Y+(int)(i/cols)*ROW_PITCH+(cols==4?12:0),w,h};
}
/* 拟物只画书挡、搁板与书脊，不贴纹理或分配额外画布。/ Skeuomorphism uses ledges and spines without textures or extra canvases. */
static void ledge(pn_frame_t *f,int x,int y,int w){
    pn_frame_rect(f,x,y,w,2,4);pn_frame_rect(f,x+2,y+2,w-4,6,8);pn_frame_rect(f,x+8,y+8,w-16,2,5);
}
static void style_cover(pn_frame_t *f,unsigned style,int x,int y,int w,int h){
    if(style==PN_SHELF_PAPER){pn_frame_rect(f,x+w,y+8,5,h-8,13);pn_frame_rect(f,x+8,y+h,w,5,13);pn_frame_rect(f,x+w+2,y+12,1,h-12,9);}
    if(style==PN_SHELF_WOOD){pn_frame_rect(f,x+4,y+8,2,h-16,10);pn_frame_rect(f,x+7,y+8,1,h-16,13);pn_frame_rect(f,x+w-5,y+8,1,h-16,13);}
}
void pn_shelf_style_preview(pn_frame_t *f,unsigned style,unsigned columns,int x,int y,int w,int h){
    if(!f || !f->pixels || w<64 || h<40)return;
    if(style==PN_SHELF_SPINES){binding_preview(f,columns,x,y,w,h);return;}
    unsigned cols=columns==4?4u:3u;int pitch=w/(int)cols,bw=pitch-14,bh=h-28;
    for(unsigned i=0;i<cols;i++){int bx=x+6+(int)i*pitch;pn_w_round_fill(f,bx,y,bw,bh,style==PN_SHELF_DEFAULT?8:2,PN_UI_PAPER);
        pn_w_round_stroke(f,bx,y,bw,bh,style==PN_SHELF_DEFAULT?8:2,2,PN_UI_MUTED);
        if(style!=PN_SHELF_MINIMAL){pn_frame_rect(f,bx+8,y+12,bw-16,4,8);pn_frame_rect(f,bx+8,y+22,bw-24,3,11);}
        style_cover(f,style,bx,y,bw,bh);
    }
    if(style==PN_SHELF_WOOD)ledge(f,x,y+bh+2,w);
    else if(style==PN_SHELF_PAPER)pn_frame_rect(f,x,y+h-6,w,2,PN_UI_INK);
}
/* 书名：去掉已识别的扩展名。/ Title: strip a recognised extension. */
static void title_of(const pn_catalog_item_t *item,const pn_shelf_covers_t *covers,size_t slot,char *out,size_t cap){
    if(covers && slot<=PN_COVER_SLOT_LAST && *covers->display[slot].title){snprintf(out,cap,"%s",covers->display[slot].title);return;}
    snprintf(out,cap,"%s",item->name);
    char *dot=strrchr(out,'.');
    if(dot && (!strcasecmp(dot,".txt") || !strcasecmp(dot,".epub") || !strcasecmp(dot,".fb2") || !strcasecmp(dot,".cbz")))*dot=0;
}
/* 条目的第二行：“27% · EPUB”“已开始 · EPUB”或“未读 · TXT”。/ Second line of an entry: "27% · EPUB", "started · EPUB" or "unread · TXT". */
static void meta_of(const pn_catalog_item_t *item,char *out,size_t cap){
    if(item->identified || item->has_progress){
        if(item->progress<=10000){char pct[16];pn_w_book_percent(pct,sizeof pct,item->progress);snprintf(out,cap,"%s · %s",pct,kind(item->format));}
        else snprintf(out,cap,"已开始 · %s",kind(item->format));
    }else snprintf(out,cap,"未读 · %s",kind(item->format));
}
/* 指向frame内矩形的子画布，图元在其边界处自动裁切；x须为偶数（4bpp两像素一字节）。
 * A sub-canvas over a rectangle inside frame so primitives clip at its edges; x must be even (two 4 bpp pixels per byte). */
static pn_frame_t view_of(pn_frame_t *frame,int x,int y,int w,int h){
    x&=~1;if(x<0)x=0;if(y<0)y=0;if(x+w>frame->width)w=frame->width-x;if(y+h>frame->height)h=frame->height-y;
    return (pn_frame_t){frame->pixels+(size_t)y*frame->stride+(size_t)x/2,w,h,frame->stride};
}
/* 把已就绪封面逐行拷入；x为偶数时按字节拷贝。/ Copy a ready cover row by row; byte copies when x is even. */
static void blit(pn_frame_t *frame,const pn_frame_t *cover,int x,int y){
    for(int cy=0;cy<cover->height;cy++){
        if(!(x&1) && y+cy>=0 && y+cy<frame->height && x>=0 && x+cover->width<=frame->width)memcpy(frame->pixels+(size_t)(y+cy)*frame->stride+(size_t)x/2,cover->pixels+(size_t)cy*cover->stride,(size_t)cover->width/2);
        else{for(int cx=0;cx<cover->width;cx++)pn_frame_pixel(frame,x+cx,y+cy,pn_frame_get(cover,cx,cy));}
    }
}
/* 按深浅档位实时混白绘制原始灰阶首页横幅；原图档位直接走快速拷贝。/ Render a raw grayscale Home banner with live shade lookup; raw depth uses fast copy. */
static void blit_banner(pn_frame_t *frame,const pn_frame_t *banner,int x,int y,uint8_t depth){
    if(depth==PN_HOME_BANNER_DEPTH_RAW){blit(frame,banner,x,y);return;}
    uint8_t lut[16];
    for(unsigned i=0;i<16u;i++)lut[i]=pn_home_banner_shade((uint8_t)i,depth);
    for(int cy=0;cy<banner->height;cy++){
        if(!(x&1) && y+cy>=0 && y+cy<frame->height && x>=0 && x+banner->width<=frame->width){
            const uint8_t *src=banner->pixels+(size_t)cy*banner->stride;
            uint8_t *dst=frame->pixels+(size_t)(y+cy)*frame->stride+(size_t)x/2;
            size_t pairs=(size_t)banner->width/2;
            for(size_t i=0;i<pairs;i++){uint8_t b=src[i];dst[i]=(uint8_t)(lut[b&15u]|(lut[b>>4]<<4));}
        }else{
            for(int cx=0;cx<banner->width;cx++)pn_frame_pixel(frame,x+cx,y+cy,lut[pn_frame_get(banner,cx,cy)&15u]);
        }
    }
}
/* 面积平均缩放到w×h。/ Area-averaged scaling to w by h. */
static void blit_scaled(pn_frame_t *frame,const pn_frame_t *cover,int x,int y,int w,int h){
    if(w==cover->width && h==cover->height){blit(frame,cover,x,y);return;}
    if(w>0 && w<=256 && h>0 && !(x&1) && !(w&1) && x>=0 && y>=0 && x+w<=frame->width && y+h<=frame->height){
        // 横向采样边界只算一次，保留原盒滤波取整，成对写4bpp。/ Compute horizontal sample bounds once, preserving box-filter rounding with paired 4bpp writes.
        uint16_t first[256],last[256];
        for(int dx=0;dx<w;dx++){first[dx]=(uint16_t)(dx*cover->width/w);last[dx]=(uint16_t)((dx+1)*cover->width/w);if(last[dx]<=first[dx])last[dx]=first[dx]+1;}
        for(int dy=0;dy<h;dy++){int y0=dy*cover->height/h,y1=(dy+1)*cover->height/h;if(y1<=y0)y1=y0+1;uint8_t *dst=frame->pixels+(size_t)(y+dy)*frame->stride+x/2;uint8_t pair=0;
            const uint8_t *top=cover->pixels+(size_t)y0*cover->stride;bool single_row=y1-y0==1;
            for(int dx=0;dx<w;dx++){uint8_t pixel;
                // 近1:1缩放时多数采样框只有一个源像素，直接取值，结果与盒滤波相同。/ Near 1:1 scaling most boxes hold one source pixel; take it directly, identical to the box filter.
                if(single_row && last[dx]-first[dx]==1){unsigned sx=first[dx];pixel=(uint8_t)((top[sx/2]>>((sx&1)*4))&15u);}
                else{unsigned sum=0,n=(unsigned)(last[dx]-first[dx])*(unsigned)(y1-y0);
                    for(int sy=y0;sy<y1;sy++){const uint8_t *row=cover->pixels+(size_t)sy*cover->stride;for(int sx=first[dx];sx<last[dx];sx++)sum+=(row[sx/2]>>((sx&1)*4))&15u;}
                    pixel=(uint8_t)((sum+n/2)/n);}
                if(!(dx&1))pair=pixel;else dst[dx/2]=(uint8_t)(pair|(pixel<<4));}
        }
        return;
    }
    for(int dy=0;dy<h;dy++){
        int y0=dy*cover->height/h,y1=(dy+1)*cover->height/h;if(y1<=y0)y1=y0+1;
        for(int dx=0;dx<w;dx++){
            int x0=dx*cover->width/w,x1=(dx+1)*cover->width/w;if(x1<=x0)x1=x0+1;
            unsigned sum=0,n=0;
            for(int sy=y0;sy<y1;sy++){for(int sx=x0;sx<x1;sx++){sum+=pn_frame_get(cover,sx,sy);n++;}}
            pn_frame_pixel(frame,x+dx,y+dy,(uint8_t)((sum+n/2)/n));
        }
    }
}
/* 进度条：圆头浅灰轨加深色进度。/ Progress bar: a rounded light rail with a dark fill. */
static void progress_bar(pn_frame_t *frame,int x,int y,int w,unsigned basis,uint8_t rail){
    int fill=(int)((unsigned long)w*basis/10000u);pn_w_round_fill(frame,x,y,w,PROGRESS_H,PROGRESS_H/2,rail);
    if(fill>0)pn_w_round_fill(frame,x,y,fill<PROGRESS_H?PROGRESS_H:fill,PROGRESS_H,PROGRESS_H/2,PN_UI_INK);
}
/* 封面加圆角、细边与下沿浅影。/ Give a cover rounded corners, a hairline and a light under-edge shade. */
static void frame_cover(pn_frame_t *frame,int x,int y,int w,int h,int radius){
    pn_w_mask_corners(frame,x,y,w,h,radius,PN_UI_PAPER);pn_w_round_stroke(frame,x,y,w,h,radius,2.0f,PN_UI_STROKE);
}
static pn_status_t monogram_cover(pn_font_t *font,pn_frame_t *frame,int x,int y,int w,int h,const char *title,unsigned style);
static pn_status_t cover_or_placeholder(pn_font_t *font,pn_frame_t *frame,const pn_shelf_covers_t *covers,size_t slot,const pn_catalog_item_t *item,int x,int y,int w,int h,bool large,int radius){
    pn_frame_t cover;pn_status_t s=PN_OK;char title[PN_CATALOG_NAME_MAX];title_of(item,covers,slot,title,sizeof title);
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.cover.shade");
    pn_w_round_fill(frame,x+2,y+5,w-4,h,radius,PN_UI_SELECT); // 下沿浅影，先画以免盖住封面 / Under-edge shade, drawn first so it never covers the cover
    pn_profile_end(&span,PN_OK);pn_profile_begin(&span,NULL,"ui.cover.blit");
    if(pn_shelf_cover_frame(covers,slot,&cover) || pn_builtin_cover_frame(title,&cover)==PN_OK)blit_scaled(frame,&cover,x,y,w,h);
    else s=monogram_cover(font,frame,x,y,w,h,title,PN_SHELF_MINIMAL);
    (void)large;
    pn_profile_end(&span,s);pn_profile_begin(&span,NULL,"ui.cover.frame");
    if(s==PN_OK)frame_cover(frame,x,y,w,h,radius);
    pn_profile_end(&span,s);
    return s;
}
// 白底黑书签在深浅封面上均清晰；不增加点击入口。/ A black bookmark on white stays visible on any cover; no extra tap target.
static void favorite_badge(pn_frame_t *frame,int x,int y,int size){
    pn_w_round_fill(frame,x,y,size,size,8,PN_UI_PAPER);
    pn_w_round_stroke(frame,x,y,size,size,8,1.5f,PN_UI_INK);
    pn_w_icon(frame,PN_ICON_BOOKMARK,x+5,y+5,size-10,PN_UI_INK);
}
/// 封面右上角“已读”徽章：黑底白字加白边，深浅封面均清晰可读。/ Top-right "Read" cover badge: white text on ink with a paper halo for contrast on any cover.
static pn_status_t read_badge(pn_font_t *font,pn_frame_t *frame,int x,int y,int w){
    int original=font->pixels;pn_status_t s=pn_font_size(font,18);
    int bw=48,bh=24,bx=x+w-bw-6,by=y+8;
    pn_w_round_fill(frame,bx-1,by-1,bw+2,bh+2,7,PN_UI_PAPER);
    pn_w_round_fill(frame,bx,by,bw,bh,6,PN_UI_INK);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"已读",bx,by+18,bw,PN_ALIGN_CENTER,PN_UI_PAPER,true);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
/// 固定远山轮廓按列填充，不加载图片或分配画布。/ Fill fixed mountain silhouettes by column without image I/O or canvas allocation.
static void mountain(pn_frame_t *frame,const int (*points)[2],size_t count,int bottom,uint8_t gray){
    for(size_t i=1;i<count;i++)for(int x=points[i-1][0];x<points[i][0];x++){
        int y=points[i-1][1]+(points[i][1]-points[i-1][1])*(x-points[i-1][0])/(points[i][0]-points[i-1][0]);
        pn_frame_rect(frame,x,y,1,bottom-y,gray);
    }
}
/// 山形与纸页线只落在边角，文字区域保持白纸；颜色随深浅档位实时映射。
/// Keep mountains and paper lines at the edges, leaving the text area white; shade follows the banner depth preset.
static void home_ornament(pn_frame_t *frame,uint8_t depth){
    static const int far[][2]={{318,176},{385,120},{420,140},{468,80},{508,122},{543,108},{620,160},{684,128}};
    static const int near[][2]={{394,178},{470,140},{516,158},{559,136},{613,172},{656,158},{684,174}};
    uint8_t far_g=pn_home_banner_shade(9,depth),near_g=pn_home_banner_shade(5,depth),line_g=pn_home_banner_shade(10,depth);
    mountain(frame,far,sizeof far/sizeof *far,180,far_g);mountain(frame,near,sizeof near/sizeof *near,180,near_g);
    for(int i=0;i<5;i++)pn_w_line(frame,(float)(574+i*11),214.0f,632.0f,(float)(236+i*4),1.0f,line_g);
}
/// 时长友好格式：不满1小时显示“X 分钟”，满1小时显示“X 小时 Y 分”。/ Friendly duration: "X 分钟" under 1 hour, "X 小时 Y 分" at or above 1 hour.
static void format_duration_zh(uint64_t mins,char *out,size_t cap){
    if(mins>=60u){
        uint64_t h=mins/60u,m=mins%60u;
        if(m)snprintf(out,cap,"%llu 小时 %llu 分",(unsigned long long)h,(unsigned long long)m);
        else snprintf(out,cap,"%llu 小时",(unsigned long long)h);
    }else snprintf(out,cap,"%llu 分钟",(unsigned long long)mins);
}
/// 续读主卡保持完整点击区域（260 px 高、146×204 封面）；时长仅使用与该书匹配的统计。
/// Keep the full Continue card tappable (260 px tall, 146x204 cover); book time uses matching statistics only.
static pn_status_t continue_card(const pn_shelf_covers_t *covers,const pn_shelf_options_t *options,pn_font_t *font,pn_frame_t *frame){
    pn_status_t s=pn_font_size(font,23);char meta[80];
    pn_w_round_fill(frame,34,HOME_CARD_Y+2,616,HOME_CARD_H,18,PN_UI_SELECT);
    pn_w_round_fill(frame,32,HOME_CARD_Y,620,HOME_CARD_H,18,PN_UI_PAPER);
    pn_w_round_stroke(frame,32,HOME_CARD_Y,620,HOME_CARD_H,18,1.5f,9);
    pn_w_icon(frame,PN_ICON_CHEVRON,608,218,22,6);
    if(covers && covers->has_last){
        const pn_catalog_item_t *last=&covers->last;char title[PN_CATALOG_NAME_MAX];title_of(last,covers,PN_COVER_SLOT_LAST,title,sizeof title);
        if(s==PN_OK)s=cover_or_placeholder(font,frame,covers,PN_COVER_SLOT_LAST,last,54,216,146,204,false,4);
        if(s==PN_OK)s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"正在阅读",226,238,360,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,35);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,title,226,284,400,2,44,PN_UI_INK,true);
        if(s==PN_OK && *covers->display[PN_COVER_SLOT_LAST].author){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,pn_brand_label(covers->display[PN_COVER_SLOT_LAST].author),226,366,400,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
        unsigned basis=last->has_progress || last->identified?last->progress:PN_RECENT_UNKNOWN_PROGRESS;
        progress_bar(frame,226,389,292,basis<=10000u?basis:0,PN_UI_STROKE);pn_w_book_percent(meta,sizeof meta,basis);
        if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,frame,meta,528,400,98,PN_ALIGN_RIGHT,PN_UI_INK,false);}
        char dur[40];format_duration_zh(options->reading.known?options->reading.total_ms/60000u:0u,dur,sizeof dur);
        snprintf(meta,sizeof meta,"本书已读 %s",dur);
        if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,meta,226,430,400,PN_ALIGN_LEFT,5,false);}
    }else{
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"正在阅读",56,236,500,PN_ALIGN_LEFT,PN_UI_INK,true);
        pn_w_icon(frame,PN_ICON_SHELF,60,286,64,PN_UI_MUTED);
        if(s==PN_OK)s=pn_font_size(font,34);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"从一本书开始",156,316,464,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,"在书库挑选一本书，下次从这里继续。",156,366,464,2,34,PN_UI_MUTED,false);
    }
    return s;
}
/// 今日取全局周槽而非本书today_ms；分钟分桶与菜单缓存键一致，左右分栏含柱顶分钟数。
/// Today uses the global weekly bucket, not book today_ms; minute buckets match the menu cache key with left summary and right labeled bars.
static pn_status_t home_reading_week(const pn_shelf_options_t *o,pn_font_t *font,pn_frame_t *frame){
    static const char *const days[]={"一","二","三","四","五","六","日"};
    uint64_t minutes[7]={0},total=0,remainder=0,maximum=1,today=0;bool dated=o->reading.dated && o->reading.weekday<7;char text[64],dur[40];
    for(unsigned i=0;i<7;i++){minutes[i]=dated?o->reading.week_ms[i]/60000u:0;total+=minutes[i];remainder+=dated?o->reading.week_ms[i]%60000u:0;if(minutes[i]>maximum)maximum=minutes[i];}
    total+=remainder/60000u;if(dated)today=minutes[o->reading.weekday];
    pn_status_t s=pn_font_size(font,27);if(s==PN_OK)s=pn_w_text_ex(font,frame,"阅读节奏",32,492,300,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_w_icon(frame,PN_ICON_CHEVRON,628,469,24,6);
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,"今日阅读",32,535,170,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    snprintf(text,sizeof text,"%llu",(unsigned long long)today);
    if(s==PN_OK){s=pn_font_size(font,54);if(s==PN_OK)s=pn_w_text_ex(font,frame,text,32,598,171,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,"分钟",32,632,170,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,"本周合计",32,694,170,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    format_duration_zh(total,dur,sizeof dur);
    if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,frame,dur,32,732,178,PN_ALIGN_LEFT,PN_UI_INK,true);}
    for(unsigned i=0;i<7 && s==PN_OK;i++){
        int center=246+(int)i*63,x=center-14,h=(int)(minutes[i]*154u/maximum);bool active=dated && i==o->reading.weekday;
        if(minutes[i] && h<3)h=3;
        if(h)pn_w_round_fill(frame,x,702-h,28,h,3,active?PN_UI_INK:9);else pn_frame_rect(frame,x,702,28,1,12);
        snprintf(text,sizeof text,"%llu",(unsigned long long)minutes[i]);
        s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,frame,text,center-28,702-h-10,56,PN_ALIGN_CENTER,active?PN_UI_INK:PN_UI_MUTED,active);
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,days[i],center-28,734,56,PN_ALIGN_CENTER,active?PN_UI_INK:PN_UI_MUTED,active);}
    }
    pn_frame_rect(frame,32,HOME_RHYTHM_SEP,620,1,12);return s;
}
static pn_status_t home_reading_month(const pn_reading_month_t *month,pn_font_t *font,pn_frame_t *frame){
    static const char *const days[]={"一","二","三","四","五","六","日"};
    static const uint8_t shades[]={14,10,7,4,1};
    enum {GRID_X=218,GRID_TOP=544,COL_PITCH=63,DAY_PITCH=34,DAY_W=56,DAY_H=29};
    pn_status_t s=pn_font_size(font,27);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"阅读节奏",32,492,180,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_w_icon(frame,PN_ICON_CHEVRON,628,469,24,6);
    pn_frame_rect(frame,32,HOME_RHYTHM_SEP,620,1,12);
    if(s!=PN_OK)return s;
    if(!month->days){
        s=pn_font_size(font,24);
        return s==PN_OK?pn_w_text_ex(font,frame,"校时后显示月度热力图",32,612,590,PN_ALIGN_LEFT,PN_UI_MUTED,false):s;
    }
    uint64_t total=0;
    for(unsigned i=0;i<month->today;i++)total+=month->day_ms[i];
    char text[48],duration[40];
    snprintf(text,sizeof text,"%u月 · 本月阅读",month->month);
    s=pn_font_size(font,21);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,text,32,590,178,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    uint64_t total_mins=total/60000u,hours=total_mins/60u,mins=total_mins%60u;
    if(hours)snprintf(duration,sizeof duration,"%llu 小时",(unsigned long long)hours);
    else snprintf(duration,sizeof duration,"%llu 分钟",(unsigned long long)mins);
    if(s==PN_OK)s=pn_font_size(font,34);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,duration,32,646,175,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK && hours && mins){
        snprintf(duration,sizeof duration,"%llu 分钟",(unsigned long long)mins);
        s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,duration,32,682,175,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    }
    // 累计不足一分钟仍着色，未来日期只显示灰色日期数字，不画灰阶图例。/ Color sub-minute readings too; future cells show only gray date numbers without a shade legend.
    if(s==PN_OK)s=pn_font_size(font,19);
    for(unsigned i=0;i<7 && s==PN_OK;i++)
        s=pn_w_text_ex(font,frame,days[i],GRID_X+(int)i*COL_PITCH,532,DAY_W,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    for(unsigned i=0;i<month->days && s==PN_OK;i++){
        unsigned slot=month->first_weekday+i;
        int x=GRID_X+(int)(slot%7)*COL_PITCH,y=GRID_TOP+(int)(slot/7)*DAY_PITCH;
        uint32_t ms=month->day_ms[i];
        unsigned level=ms>=3600000u?4:ms>=1200000u?3:ms>=300000u?2:ms>0?1:0;
        bool today=i+1==month->today,future=i+1>month->today;
        if(!future)pn_w_round_fill(frame,x,y,DAY_W,DAY_H,4,shades[level]);
        if(today)pn_w_round_stroke(frame,x,y,DAY_W,DAY_H,4,2,PN_UI_INK);
        snprintf(text,sizeof text,"%u",i+1);
        s=pn_w_text_ex(font,frame,text,x,y+22,DAY_W,PN_ALIGN_CENTER,future?9:level>=3?PN_UI_PAPER:PN_UI_INK,today);
    }
    return s;
}
/// 首页只消费最近、封面及统计快照，不读取文件。/ Home consumes recent, cover and reading snapshots without file I/O.
static pn_status_t home_row(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,const pn_shelf_covers_t *covers,size_t i,int selected){
    int y=HOME_BOOKS_Y+(int)(i-1)*HOME_ROW_PITCH;char title[PN_CATALOG_NAME_MAX],meta[64];const pn_catalog_item_t *item=&page->items[i];title_of(item,covers,i,title,sizeof title);meta_of(item,meta,sizeof meta);
    bool has_author=covers && *covers->display[i].author;
    if(selected==(int)i)pn_w_round_fill(frame,18,y+6,6,74,3,PN_UI_INK);
    pn_status_t s=cover_or_placeholder(font,frame,covers,i,item,32,y+4,56,78,false,3);
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,title,108,y+(has_author?28:35),498,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK && has_author){s=pn_font_size(font,18);if(s==PN_OK)s=pn_w_text_ex(font,frame,pn_brand_label(covers->display[i].author),108,y+55,498,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK)s=pn_font_size(font,18);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,meta,108,y+(has_author?80:68),498,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    pn_w_icon(frame,PN_ICON_CHEVRON,630,y+31,24,PN_UI_MUTED);
    if(i+1<page->count && i+1<HOME_RECENT_MAX)pn_frame_rect(frame,108,y+89,544,1,13);
    return s;
}
static pn_status_t home_recent(const pn_catalog_page_t *,pn_font_t *,pn_frame_t *,const pn_shelf_covers_t *,unsigned,int);
static pn_status_t home_spine_row(const pn_catalog_page_t *,pn_font_t *,pn_frame_t *,const pn_shelf_covers_t *,const pn_shelf_options_t *,int);
static pn_status_t home_render(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,const pn_shelf_covers_t *covers,const pn_shelf_options_t *options,int selected){
    int original=font->pixels;pn_frame_clear(frame,PN_UI_PAPER);if(options->home_banner && options->home_banner->pixels && options->home_banner->width==684 && options->home_banner->height==146)blit_banner(frame,options->home_banner,0,50,options->home_banner_depth);else home_ornament(frame,options->home_banner_depth);pn_status_t s=pn_w_status_named(font,frame,options->home_header);
    if(s==PN_OK && !options->home_banner_hide_text){
        s=pn_font_size(font,46);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"读书",32,122,300,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"拾起上次的阅读",32,162,300,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
        if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,frame,*options->home_date?options->home_date:"日期待校时",370,130,282,PN_ALIGN_RIGHT,PN_UI_MUTED,false);}
    }
    if(s==PN_OK)s=continue_card(covers,options,font,frame);
    if(s==PN_OK)s=options->home_rhythm==PN_HOME_RHYTHM_MONTH?
        home_reading_month(&options->reading_month,font,frame):home_reading_week(options,font,frame);
    if(s==PN_OK)s=pn_font_size(font,27);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"最近阅读",32,HOME_RECENT_BASE,380,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=home_spines(options)?home_spine_row(page,font,frame,covers,options,selected):
        home_recent(page,font,frame,covers,options->home_recent_style,selected);
    if(s==PN_OK && (!page->count || (page->count==1 && !home_spines(options)))){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_text_ex(font,frame,"下一本，从书库里挑选。",32,HOME_BOOKS_Y+48,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK && !page->count){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_button(font,frame,"传入图书",32,HOME_BOOKS_Y+82,620,88,0);}
    if(s==PN_OK)s=pn_w_navigation(font,frame,PN_NAV_HOME);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
/* 缺封面时用两个完整字符作排版标记，避免重复的窄栏书名折行。/ Two complete characters form a typographic monogram instead of repeating narrow wrapped titles. */
static pn_status_t monogram_cover(pn_font_t *font,pn_frame_t *frame,int x,int y,int w,int h,const char *title,unsigned style){
    const char *start=title;while((*start>='0' && *start<='9') || *start=='-' || *start=='_' || *start==' ')start++;
    if(!*start)start=title;
    pn_text_source_t source={(void *)start,strlen(start),rd,NULL};pn_text_reader_t reader;pn_status_t s=pn_text_open(&reader,&source,PN_TEXT_UTF8);
    char mark[9]={0};size_t n=0;
    for(unsigned i=0;i<2 && s==PN_OK;i++){pn_text_char_t c;s=pn_text_next(&reader,&c);if(s==PN_EMPTY){s=PN_OK;break;}
        if(s==PN_OK){size_t bytes=(size_t)(c.end-c.begin);if(bytes>sizeof mark-1-n)return PN_INVALID;memcpy(mark+n,start+c.begin,bytes);n+=bytes;}}
    if(s!=PN_OK)return s;
    pn_frame_t v=view_of(frame,x,y,w,h);pn_frame_rect(&v,0,0,w,h,style==PN_SHELF_DEFAULT || style==PN_SHELF_WOOD?PN_UI_SURFACE:PN_UI_PAPER);
    if(style==PN_SHELF_DEFAULT){for(int i=0;i<4;i++)pn_w_line(&v,12.0f+(float)i*24.0f,(float)h-62.0f,44.0f+(float)i*24.0f,(float)h-88.0f,2.0f,12);}
    if(style==PN_SHELF_PAPER){pn_frame_rect(&v,14,24,w-64,2,PN_UI_MUTED);pn_frame_rect(&v,14,h-60,w-28,1,PN_UI_RULE);}
    s=pn_font_size(font,w>=160?52:w>=120?40:24);
    if(s==PN_OK)s=pn_w_text_ex(font,&v,*mark?mark:"书",12,h/2+12,w-24,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    return s;
}
/* 网格书名使用完整列宽和单行省略，操作入口不挤占书名。/ Grid titles use the full column width and one-line elision; actions never squeeze titles. */
#include "pn_shelf_bindings.inc"
/// 首页只平移书库首层的绘制坐标，画布仍是同一页。/ Translate the first library tier into Home on the same canvas.
static pn_frame_t home_spine_frame(pn_frame_t *frame){
    pn_frame_t tier=*frame;
    tier.pixels+=(size_t)HOME_SPINE_OFFSET*frame->stride;
    tier.height-=HOME_SPINE_OFFSET;
    return tier;
}
static size_t home_spine_layout(const pn_catalog_page_t *page,binding_t *books){
    size_t count=page->count<PN_SPINES_PER_ROW?page->count:PN_SPINES_PER_ROW;
    const uint8_t face[]={0};
    binding_layout(face,1,books,count,true);
    return count;
}
static pn_status_t home_spine_row(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,const pn_shelf_covers_t *covers,const pn_shelf_options_t *o,int selected){
    if(!page->count)return PN_OK;
    binding_t books[PN_SPINES_PER_ROW];size_t count=home_spine_layout(page,books);
    pn_frame_t tier=home_spine_frame(frame);
    binding_background(&tier,0);
    pn_status_t s=PN_OK;
    for(size_t i=0;i<count && s==PN_OK;i++){
        const pn_catalog_item_t *item=&page->items[i];
        s=binding_item(item,covers,&books[i],pn_shelf_item_cover_slot(page,i),font,&tier,
            (int)i==selected,pn_favorites_contains(o->favorite_items,item->path),o);
    }
    // 多页仅在标题同行右侧显示轻量页码，单页隐藏；底部取消独立翻页按钮行。/ Multi-page shows a lightweight page indicator on the heading baseline (hidden on a single page); no bottom pager row.
    if(s==PN_OK && (page->more || page->index)){
        unsigned current=(unsigned)(page->index/PN_SPINES_PER_ROW)+1u;
        unsigned pages=(unsigned)((page->total+PN_SPINES_PER_ROW-1u)/PN_SPINES_PER_ROW);
        if(pages<current)pages=current;
        if(pages>1u){
            char info[32];snprintf(info,sizeof info,"%u / %u",current,pages);
            s=pn_font_size(font,21);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,info,532,HOME_RECENT_BASE,120,PN_ALIGN_RIGHT,5,false);
        }
    }
    return s;
}
static grid_box_t home_recent_box(unsigned style,size_t i){
    if(style==PN_HOME_RECENT_COVERS)
        return (grid_box_t){32+(int)(i-1)*210,HOME_BOOKS_Y,200,282};
    return (grid_box_t){32,HOME_BOOKS_Y+(int)(i-1)*HOME_ROW_PITCH,620,HOME_ROW_PITCH};
}
static void home_recent_mark(pn_frame_t *frame,unsigned style,grid_box_t b,bool selected){
    bool minimal=style==PN_HOME_RECENT_MINIMAL;
    int x=minimal?18:b.x+b.w/2-20,y=b.y+(minimal?6:274);
    int w=minimal?6:40,h=minimal?74:5;
    if(selected)pn_w_round_fill(frame,x,y,w,h,minimal?3:2,PN_UI_INK);
    else pn_frame_rect(frame,x,y,w,h,PN_UI_PAPER);
}
static pn_status_t home_recent(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,const pn_shelf_covers_t *covers,unsigned style,int selected){
    size_t end=page->count<HOME_RECENT_MAX?page->count:HOME_RECENT_MAX;
    pn_status_t s=PN_OK;
    for(size_t i=1;i<end && s==PN_OK;i++){
        if(style==PN_HOME_RECENT_LIST){s=home_row(page,font,frame,covers,i,selected);continue;}
        grid_box_t b=home_recent_box(style,i);
        const pn_catalog_item_t *item=&page->items[i];
        char title[PN_CATALOG_NAME_MAX],meta[64];
        title_of(item,covers,i,title,sizeof title);meta_of(item,meta,sizeof meta);
        if((int)i==selected)home_recent_mark(frame,style,b,true);
        if(style==PN_HOME_RECENT_MINIMAL){
            s=pn_font_size(font,29);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,title,32,b.y+36,564,PN_ALIGN_LEFT,PN_UI_INK,true);
            if(s==PN_OK)s=pn_font_size(font,20);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,meta,32,b.y+70,564,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            pn_w_icon(frame,PN_ICON_CHEVRON,630,b.y+31,24,PN_UI_MUTED);
            if(i+1<end)pn_frame_rect(frame,32,b.y+89,620,1,13);
            continue;
        }
        int center=b.x+b.w/2;
        s=cover_or_placeholder(font,frame,covers,i,item,center-HOME_COVER_W/2,b.y+4,HOME_COVER_W,HOME_COVER_H,false,8);
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,title,b.x+4,b.y+234,b.w-8,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,18);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,meta,b.x+4,b.y+262,b.w-8,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    }
    return s;
}
static pn_status_t grid_item(const pn_catalog_item_t *item,const pn_shelf_covers_t *covers,size_t i,pn_font_t *font,pn_frame_t *frame,bool selected,bool favorite,const pn_shelf_options_t *o){
    grid_box_t b=grid_box(i,o);int x=b.x,y=b.y,w=b.w,h=b.h;char title[PN_CATALOG_NAME_MAX];title_of(item,covers,i,title,sizeof title);
    unsigned style=o->style<PN_SHELF_STYLE_COUNT?o->style:PN_SHELF_DEFAULT;
    int radius=style==PN_SHELF_DEFAULT?10:3;
    pn_frame_t cover;pn_status_t s=PN_OK;
    if(style==PN_SHELF_DEFAULT)pn_w_round_fill(frame,x+2,y+5,w-4,h,radius,PN_UI_SELECT);
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.grid.blit");
    if(pn_shelf_cover_frame(covers,i,&cover) || pn_builtin_cover_frame(title,&cover)==PN_OK)blit_scaled(frame,&cover,x,y,w,h);
    else s=monogram_cover(font,frame,x,y,w,h,title,style);
    pn_profile_end(&span,s);pn_profile_begin(&span,NULL,"ui.grid.frame");
    frame_cover(frame,x,y,w,h,radius);style_cover(frame,style,x,y,w,h);pn_profile_end(&span,PN_OK);
    if(s==PN_OK && favorite)favorite_badge(frame,x+10,y+10,28);
    if(s==PN_OK && pn_read_marks_is_read(o->read_marks,item->path,item->identified || item->has_progress,item->progress))s=read_badge(font,frame,x,y,w);
    bool started=item->identified || item->has_progress;
    if(started && item->progress<=10000){pn_frame_rect(frame,x+8,y+h-9,w-16,4,PN_UI_PAPER);pn_frame_rect(frame,x+8,y+h-9,(int)((unsigned)(w-16)*item->progress/10000u),4,PN_UI_INK);}
    int inset=style==PN_SHELF_WOOD?4:0,cx=x-inset,cw=w+inset*2,baseline=y+h+(inset?46:34);
    bool show_title=(style!=PN_SHELF_MINIMAL && style!=PN_SHELF_WOOD);
    if(s==PN_OK && show_title)s=pn_font_size(font,columns_of(o)==4?22:24);
    if(s==PN_OK && show_title)s=pn_w_text_ex(font,frame,title,cx,baseline,cw,PN_ALIGN_CENTER,PN_UI_INK,true);
    if(selected)pn_frame_rect(frame,cx+24,show_title?baseline+5:y+h+(inset?20:10),cw-48,show_title?2:3,show_title?PN_UI_MUTED:PN_UI_INK);
    return s;
}
/* 列表：80×112封面、书名单行省略、“进度 · 格式 · 大小”，整行可点。/ List: 80×112 cover, single-line ellipsized title, "progress · format · size"; the whole row is tappable. */
static pn_status_t list_item(const pn_catalog_item_t *item,const pn_shelf_covers_t *covers,size_t i,pn_font_t *font,pn_frame_t *frame,bool selected,bool favorite,bool read_done){
    int y=LIST_Y+(int)i*LIST_ROW_PITCH;char title[PN_CATALOG_NAME_MAX],meta[128],base[64];title_of(item,covers,i,title,sizeof title);meta_of(item,base,sizeof base);
    snprintf(meta,sizeof meta,"%s%s%s · %llu KB",read_done?"已读 · ":"",favorite?"已收藏 · ":"",base,(unsigned long long)(item->size/1024+(item->size%1024!=0)));
    const int cover_top=y+5,cover_height=112;
    const int bar_y=cover_top+cover_height-PROGRESS_H;
    pn_status_t s=cover_or_placeholder(font,frame,covers,i,item,32,cover_top,80,cover_height,false,10);
    if(s==PN_OK && favorite)favorite_badge(frame,76,y+11,30);
    if(s==PN_OK)s=pn_font_size(font,28);
    if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,title,132,y+28,520,1,30,PN_UI_INK,true);
    if(s==PN_OK && covers && *covers->display[i].author){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,pn_brand_label(covers->display[i].author),132,bar_y-28,520,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK)s=pn_font_size(font,20);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,meta,132,bar_y-6,520,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(selected)pn_w_round_fill(frame,20,y+12,6,98,3,PN_UI_INK);
    if(s==PN_OK){
        unsigned basis=(item->identified || item->has_progress) && item->progress<=10000?item->progress:0;
        progress_bar(frame,132,bar_y,520,basis,PN_UI_SELECT);
    }
    return s;
}
/* “导入图书”卡所在格；没有则-1。/ The grid slot of the import tile, or -1. */
static int import_slot(const pn_catalog_page_t *page,const pn_shelf_options_t *options,bool transfer){
    if(!transfer || !options->import_tile || options->list_mode || options->query || options->favorites || !page->count || page->more || page->count>=pn_shelf_capacity(options))return -1;
    return (int)page->count;
}
/* 虚线圆角框：先画整圈，再在直边上按段擦成纸色。/ Dashed rounded frame: draw the whole outline, then erase gaps along the straight edges with paper. */
static void dashed_frame(pn_frame_t *frame,int x,int y,int w,int h,int radius){
    pn_w_round_stroke(frame,x,y,w,h,radius,2.0f,PN_UI_INK);
    for(int px=x+radius+8;px<x+w-radius-8;px+=20){pn_frame_rect(frame,px,y-1,8,4,PN_UI_PAPER);pn_frame_rect(frame,px,y+h-3,8,4,PN_UI_PAPER);}
    for(int py=y+radius+8;py<y+h-radius-8;py+=20){pn_frame_rect(frame,x-1,py,4,8,PN_UI_PAPER);pn_frame_rect(frame,x+w-3,py,4,8,PN_UI_PAPER);}
}
/// 三列三行网格按行放置已安装游戏，空位不生成入口。/ Place installed games by row in a three-column, three-row grid; empty slots have no entry.
static grid_box_t game_entry_box(unsigned i){
    return (grid_box_t){36+(int)(i%3)*214,304+(int)(i/3)*240,184,208};
}
static const int game_entry_commands[]={PN_SHELF_SUDOKU,PN_SHELF_SOKOBAN,PN_SHELF_MINESWEEPER,PN_SHELF_NONOGRAM,PN_SHELF_XIANGQI,PN_SHELF_KLOTSKI,PN_SHELF_TSUMEGO,PN_SHELF_SCOUNDREL,PN_SHELF_WORKBENCH};
/// 阶梯切角由矩形构成，不需要额外画布。/ Rectangle bands form stepped corners without another canvas.
static void game_entry_step_fill(pn_frame_t *p,int x,int y,int w,int h,int cut,uint8_t color){
    pn_frame_rect(p,x+cut,y,w-cut*2,h,color);
    pn_frame_rect(p,x+cut/2,y+cut/2,w-cut,h-cut,color);
    pn_frame_rect(p,x,y+cut,w,h-cut*2,color);
}
/// 四灰阶2bpp源逐行合并同色段，以整数两倍绘入原画布。/ Merge equal-color runs from four-gray 2bpp sources and paint at integer 2x into the original canvas.
static void game_entry_icon(pn_frame_t *p,unsigned icon,int x,int y){
    static const uint8_t palette[]={0,5,10,15};
    const uint8_t *data=pn_game_entry_icon_data[icon];
    for(unsigned row=0;row<64;row++){
        unsigned begin=0;
        while(begin<64){
            unsigned pos=row*64+begin;
            uint8_t shade=(uint8_t)((data[pos/4]>>(6-(pos%4)*2))&3u);
            unsigned end=begin+1;
            while(end<64){
                pos=row*64+end;
                if(((data[pos/4]>>(6-(pos%4)*2))&3u)!=shade)break;
                end++;
            }
            pn_frame_rect(p,x+(int)begin*2,y+(int)row*2,(int)(end-begin)*2,2,palette[shade]);
            begin=end;
        }
    }
}
/// 卡片白面、薄黑边和短灰底沿保持相同层级。/ Cards share white faces, thin ink edges and short gray base edges.
static void game_entry_card(pn_frame_t *p,grid_box_t b){
    game_entry_step_fill(p,b.x+2,b.y+3,b.w-2,b.h-3,8,11);
    game_entry_step_fill(p,b.x,b.y,b.w,b.h-4,8,0);
    game_entry_step_fill(p,b.x+2,b.y+2,b.w-4,b.h-8,6,15);
}
/// 娱乐只消费UI状态与内置小图，不打开书籍、题库或图片文件。/ Entertainment consumes only UI state and small built-in art, without opening books, banks or image files.
static pn_status_t entertainment_body(pn_font_t *font,pn_frame_t *frame,bool detail,int selected){
    pn_status_t s=pn_font_size(font,24);
    if(!detail){
        static const char *const titles[]={"数独","推箱子","扫雷","数织","象棋残局","华容道","围棋死活","地牢纸牌",PN_WB_TITLE};
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"阅读之外，换一种思考。",32,266,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        for(unsigned i=0;i<sizeof titles/sizeof titles[0];i++){
            grid_box_t b=game_entry_box(i);
            game_entry_card(frame,b);
            if((int)i==selected)pn_w_round_stroke(frame,b.x-4,b.y-4,b.w+8,b.h+8,12,4.0f,PN_UI_INK);
            if(game_entry_commands[i]==PN_SHELF_WORKBENCH)pn_wb_icon(frame,b.x+28,b.y+16);
            else game_entry_icon(frame,i,b.x+28,b.y+16);
            if(s==PN_OK)s=pn_font_size(font,28);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,titles[i],b.x+8,b.y+184,b.w-16,PN_ALIGN_CENTER,PN_UI_INK,true);
        }
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"选择项目以打开",32,1048,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    }else{
        game_entry_icon(frame,0,278,320);
        if(s==PN_OK)s=pn_font_size(font,40);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"数独",32,550,620,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"每行、每列、每宫，填入 1–9。",32,612,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"简单 · 中等 · 困难 · 极难",32,662,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        pn_w_loading_panda(frame,214,716,0);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"随时续玩",32,914,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_w_button(font,frame,"返回娱乐",182,966,320,88,0);
    }
    if(s==PN_OK)s=pn_w_navigation(font,frame,PN_NAV_LIBRARY);
    return s;
}


enum {
    FOLDER_LEFT = 36,
    FOLDER_WIDTH = 612,
    FOLDER_PAD_X = 22,
    FOLDER_HEAD_H = 78,
    FOLDER_GRID_TOP = 98,
    FOLDER_COLS = 2,
    FOLDER_ROWS = 4,
    FOLDER_CELL_W = 276,
    FOLDER_CELL_H = 66,
    FOLDER_COL_PITCH = 292,
    FOLDER_ROW_PITCH = 80,
    FOLDER_PAGER_TOP = 426,
    FOLDER_PAGER_H = 64,
    FOLDER_HEIGHT = 512,
    FOLDER_TOP = (1216 - FOLDER_HEIGHT) / 2
};
/// 计算书库目录弹窗的总项数、当前页与总页数（绘制与命中共用）。/ Resolve folder-modal item count, clamped page index and page count (shared by drawing and hit testing).
static void folder_page_bounds(const pn_shelf_options_t *o,size_t *total_out,size_t *page_out,size_t *pages_out){
    size_t total=o->folder_count+1u;
    size_t pages=(total+PN_SHELF_FOLDER_PAGE_SIZE-1u)/PN_SHELF_FOLDER_PAGE_SIZE;
    if(!pages)pages=1u;
    size_t page=o->folder_page<pages?o->folder_page:pages-1u;
    *total_out=total;*page_out=page;*pages_out=pages;
}
static pn_status_t folder_dialog(const pn_shelf_options_t *o,pn_font_t *font,pn_frame_t *frame){
    size_t total=0,page=0,pages=0;folder_page_bounds(o,&total,&page,&pages);
    int top=FOLDER_TOP;
    pn_w_round_fill(frame,FOLDER_LEFT+2,top+4,FOLDER_WIDTH-4,FOLDER_HEIGHT,18,PN_UI_SELECT);
    pn_w_round_fill(frame,FOLDER_LEFT,top,FOLDER_WIDTH,FOLDER_HEIGHT,18,PN_UI_PAPER);
    pn_w_round_stroke(frame,FOLDER_LEFT,top,FOLDER_WIDTH,FOLDER_HEIGHT,18,2.0f,PN_UI_INK);
    pn_status_t s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"选择书库目录",FOLDER_LEFT+FOLDER_PAD_X,top+50,430,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"取消",FOLDER_LEFT+FOLDER_WIDTH-122,top+48,100,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
    pn_frame_rect(frame,FOLDER_LEFT+1,top+FOLDER_HEAD_H,FOLDER_WIDTH-2,1,PN_UI_RULE);
    size_t start=page*PN_SHELF_FOLDER_PAGE_SIZE;
    for(size_t k=0;k<PN_SHELF_FOLDER_PAGE_SIZE && start+k<total && s==PN_OK;k++){
        size_t idx=start+k;
        int cx=FOLDER_LEFT+FOLDER_PAD_X+(int)(k%FOLDER_COLS)*FOLDER_COL_PITCH;
        int cy=top+FOLDER_GRID_TOP+(int)(k/FOLDER_COLS)*FOLDER_ROW_PITCH;
        bool selected=(idx==o->folder_selected);
        bool focused=(idx==o->folder_focus);
        const char *label=idx?o->folder_choices[idx-1u].label:"全部目录";
        if(selected){
            pn_w_round_fill(frame,cx,cy,FOLDER_CELL_W,FOLDER_CELL_H,14,12);
            if(focused)pn_w_round_stroke(frame,cx,cy,FOLDER_CELL_W,FOLDER_CELL_H,14,1.5f,8);
            int tw=0;(void)pn_w_text_width_ex(font,label,true,&tw);
            const int icon_w=20,icon_gap=8,pad=16;
            int max_text=FOLDER_CELL_W-2*pad-icon_w-icon_gap;
            int shown_w=tw>max_text?max_text:tw;
            int start_x=cx+(FOLDER_CELL_W-(icon_w+icon_gap+shown_w))/2;
            pn_w_icon(frame,PN_ICON_CHECK,start_x,cy+(FOLDER_CELL_H-icon_w)/2,icon_w,PN_UI_INK);
            s=pn_w_text_ex(font,frame,label,start_x+icon_w+icon_gap,cy+FOLDER_CELL_H/2+9,max_text,PN_ALIGN_LEFT,PN_UI_INK,true);
        }else{
            pn_w_round_fill(frame,cx,cy,FOLDER_CELL_W,FOLDER_CELL_H,14,PN_UI_PAPER);
            pn_w_round_stroke(frame,cx,cy,FOLDER_CELL_W,FOLDER_CELL_H,14,focused?2.5f:1.5f,focused?PN_UI_INK:8);
            s=pn_w_text_ex(font,frame,label,cx+14,cy+FOLDER_CELL_H/2+9,FOLDER_CELL_W-28,PN_ALIGN_CENTER,PN_UI_INK,false);
        }
    }
    int py=top+FOLDER_PAGER_TOP;
    bool has_prev=page>0,has_next=page+1u<pages;
    for(int side=0;side<2 && s==PN_OK;side++){
        bool enabled=side==0?has_prev:has_next;
        int bx=FOLDER_LEFT+FOLDER_PAD_X+side*FOLDER_COL_PITCH;
        pn_w_round_fill(frame,bx,py,FOLDER_CELL_W,FOLDER_PAGER_H,14,PN_UI_SURFACE);
        pn_w_round_stroke(frame,bx,py,FOLDER_CELL_W,FOLDER_PAGER_H,14,1.5f,enabled?7:12);
        s=pn_w_text_ex(font,frame,side==0?"上一页":"下一页",bx+14,py+FOLDER_PAGER_H/2+9,FOLDER_CELL_W-28,PN_ALIGN_CENTER,enabled?PN_UI_INK:PN_UI_DISABLED,false);
    }
    return s;
}
pn_status_t pn_shelf_render_ex(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,const pn_shelf_options_t *options){
    if(!page || page->count>PN_CATALOG_PAGE_MAX || !font || !font->impl || !frame || !frame->pixels || frame->width!=684 || frame->height!=1216 || frame->stride<342)return PN_INVALID;
    if(!options)options=&default_options;
    if(options->home)return home_render(page,font,frame,covers,options,selected);
    bool list=options->list_mode;size_t visible=pn_shelf_capacity(options);
    int original=font->pixels;pn_frame_clear(frame,PN_UI_PAPER);
    if(options->entertainment)home_ornament(frame,PN_HOME_BANNER_DEPTH_LIGHT);
    pn_status_t s=pn_w_status(font,frame);
    // 标题行：书库标题 + 统一高度（44px）的「A–Z」「排序」「摘录」「搜索」四枚柔和胶囊。
    // Title row: Library heading + four uniform-height (44 px) soft fog pills: A–Z, Sort, Excerpts, Search.
    if(s==PN_OK)s=pn_font_size(font,40);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,options->query && !options->entertainment?"搜索结果":"书库",32,120,260,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK && !options->entertainment){
        int caret=options->query?203:115;
        for(int k=0;k<4;k++)pn_frame_rect(frame,caret+k,options->tools_hidden?101+k:104-k,8-2*k,1,6);
    }
    if(s==PN_OK && !options->tools_hidden && !options->entertainment && !recent && !options->favorites && !options->query){
        pn_w_round_fill(frame,130,80,84,44,14,PN_UI_SURFACE);
        pn_w_round_stroke(frame,130,80,84,44,14,1.25f,9);
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"A–Z",130,110,84,PN_ALIGN_CENTER,PN_UI_INK,true);
        const char *short_sort=options->sort==PN_SHELF_SORT_ADDED?"按添加":options->sort==PN_SHELF_SORT_RECENT?"按最近":"按书名";
        pn_w_round_fill(frame,224,80,140,44,14,PN_UI_SURFACE);
        pn_w_round_stroke(frame,224,80,140,44,14,1.25f,9);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,short_sort,232,110,100,PN_ALIGN_CENTER,PN_UI_INK,true);
        // 像素级下拉三角图标，避免字体缺失 ▾ 字符显示方框。/ Pixel-drawn downward caret so missing U+25BE glyphs never show tofu boxes.
        for(int d=0;d<5;d++)pn_frame_rect(frame,338+d,100+d,10-2*d,1,4);
    }
    // 标题行「摘录」与「搜索」入口按钮，与前两枚胶囊完全同高同字号。/ Library header "Excerpts" & "Search" pills matching height and font size with A–Z / Sort.
    if(s==PN_OK && !options->tools_hidden && !options->entertainment){
        pn_w_round_fill(frame,376,80,132,44,14,PN_UI_SURFACE);
        pn_w_round_stroke(frame,376,80,132,44,14,1.25f,9);
        pn_w_icon(frame,PN_ICON_LIST,392,91,22,PN_UI_INK);
        s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"摘录",420,110,76,PN_ALIGN_CENTER,PN_UI_INK,true);
    }
    if(s==PN_OK && !options->tools_hidden && !options->entertainment && options->search){
        pn_w_round_fill(frame,520,80,132,44,14,PN_UI_SURFACE);
        pn_w_round_stroke(frame,520,80,132,44,14,1.25f,9);
        pn_w_icon(frame,PN_ICON_SEARCH,536,90,24,PN_UI_INK);
        s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,options->query?"清除":"搜索",566,110,76,PN_ALIGN_CENTER,PN_UI_INK,true);
    }


    // 分类含可选娱乐，浅雾槽内白底细描边胶囊标示当前项（与整机 Mono Glass 风格统一且少残影）；书籍右侧保留布局切换。
    // Categories include optional entertainment; a paper capsule with crisp stroke inside a soft fog track marks the active tab (matching Mono Glass with minimal ghosting).
    {static const char *const chips[]={"全部","最近","收藏","娱乐"};unsigned books=options->favorites_tab?3u:2u;int active=options->entertainment?(int)books:options->favorites?2:recent?1:0;unsigned count=books+(options->entertainment_tab?1u:0u);
        pn_w_round_fill(frame,32,CHIP_Y,(int)count*CHIP_W+12,CHIP_H,CHIP_H/2,PN_UI_SURFACE);
        pn_w_round_stroke(frame,32,CHIP_Y,(int)count*CHIP_W+12,CHIP_H,CHIP_H/2,1.0f,12);
        for(unsigned i=0;i<count && s==PN_OK;i++){int x=38+(int)i*CHIP_W;bool on=(int)i==active;
            if(on){pn_w_round_fill(frame,x,CHIP_Y+5,CHIP_W,CHIP_H-10,(CHIP_H-10)/2,PN_UI_PAPER);pn_w_round_stroke(frame,x,CHIP_Y+5,CHIP_W,CHIP_H-10,(CHIP_H-10)/2,1.5f,4);}
            s=pn_font_size(font,28);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,chips[i==books?3u:i],x,CHIP_Y+39,CHIP_W,PN_ALIGN_CENTER,on?PN_UI_INK:5,on);}
    }
    if(options->entertainment){if(s==PN_OK)s=entertainment_body(font,frame,options->entertainment==2,selected);pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;}
    if(options->layout_toggle){pn_w_round_fill(frame,LAYOUT_X+28,CHIP_Y,64,CHIP_H,16,PN_UI_SURFACE);pn_w_round_stroke(frame,LAYOUT_X+28,CHIP_Y,64,CHIP_H,16,1.5f,9);if(list)pn_w_icon_grid(frame,LAYOUT_X+44,CHIP_Y+13,32);else pn_w_icon_list(frame,LAYOUT_X+44,CHIP_Y+13,32);}
    // 排序说明与总数（排序快捷切换已置于标题行 A–Z 之后）。/ Sort note and total count (quick sort toggle sits right after A–Z on the title row).
    if(s==PN_OK)s=pn_font_size(font,22);
    if(s==PN_OK){
        const char *sort_label=options->favorites?"按收藏时间":recent?"按最近打开":options->query?"按匹配书名":options->sort==PN_SHELF_SORT_ADDED?"当前：按添加时间":options->sort==PN_SHELF_SORT_RECENT?"当前：按最近阅读":"当前：按书名排序";
        s=pn_w_text_ex(font,frame,sort_label,32,SORT_BASE,220,PN_ALIGN_LEFT,5,false);
    }
    if(s==PN_OK && !options->tools_hidden && !options->favorites && !recent && !options->query && options->folder_label && *options->folder_label){
        int py=SORT_BASE-26;
        bool filtered=strcmp(options->folder_label,"全部")!=0;
        pn_w_round_fill(frame,256,py,240,34,12,filtered?PN_UI_INK:PN_UI_SURFACE);
        pn_w_round_stroke(frame,256,py,240,34,12,1.0f,filtered?PN_UI_INK:10);
        char flbl[sizeof(((pn_catalog_folder_t *)0)->label)+sizeof("目录：")];snprintf(flbl,sizeof flbl,"目录：%s",options->folder_label);
        s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,flbl,266,SORT_BASE-2,200,PN_ALIGN_CENTER,filtered?PN_UI_PAPER:PN_UI_INK,filtered);
        uint8_t caret_ink=filtered?PN_UI_PAPER:4;
        for(int d=0;d<5;d++)pn_frame_rect(frame,474+d,py+15+d,10-2*d,1,caret_ink);
        if(s==PN_OK)s=pn_font_size(font,22);
    }
    if(s==PN_OK && (page->total || !page->count)){char total[32];snprintf(total,sizeof total,"共 %zu 本",page->total);s=pn_w_text_ex(font,frame,total,504,SORT_BASE,148,PN_ALIGN_RIGHT,5,false);}
    size_t count=page->count<visible?page->count:visible;
    bool bindings=!list && options->style==PN_SHELF_SPINES && count;
    binding_t books[PN_CATALOG_PAGE_MAX];
    if(bindings){
        binding_layout(page->face_indices,page->face_count,books,count,false);
        for(unsigned row=0;row<BINDING_ROWS && binding_first(count,row)<count;row++)binding_background(frame,row);
    }else if(!list && options->style==PN_SHELF_WOOD){
        for(size_t first=0;first<count;first+=columns_of(options)){grid_box_t b=grid_box(first,options);ledge(frame,24,b.y+b.h+1,636);}
    }
    // 书目：网格或列表。/ Books: grid or list.
    for(size_t i=0;i<page->count && i<visible && s==PN_OK;i++){
        const pn_catalog_item_t *item=&page->items[i];if(strnlen(item->name,sizeof item->name)>=sizeof item->name)return PN_INVALID;
        bool favorite=pn_favorites_contains(options->favorite_items,item->path);
        if(bindings)s=binding_item(item,covers,&books[i],pn_shelf_item_cover_slot(page,i),font,frame,(int)i==selected,favorite,options);
        else if(list)s=list_item(item,covers,i,font,frame,(int)i==selected,favorite,pn_read_marks_is_read(options->read_marks,item->path,item->identified || item->has_progress,item->progress));
        else s=grid_item(item,covers,i,font,frame,(int)i==selected,favorite,options);
    }
    // 最后一页网格还有空位时放虚线“导入图书”卡（需要传书能力）。/ A dashed "import books" tile fills a free grid slot on the last page (needs transfer).
    if(s==PN_OK && bindings && import_slot(page,options,transfer)>=0){
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_button(font,frame,"导入图书",522,1052,132,46,0);
    }else if(s==PN_OK && import_slot(page,options,transfer)>=0){
        grid_box_t b=grid_box((size_t)import_slot(page,options,transfer),options);int x=b.x,y=b.y;
        dashed_frame(frame,x,y,b.w,b.h,PN_UI_RADIUS);
        pn_w_icon(frame,PN_ICON_PLUS,x+(b.w-48)/2,y+b.h/3,48,PN_UI_INK);
        s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,frame,"导入图书",x,y+b.h-42,b.w,PN_ALIGN_CENTER,PN_UI_INK,true);
    }
    // 空状态：图标、标题、一句说明与一个主操作（规范10.2文案）。/ Empty state: icon, title, one sentence and one primary action (spec 10.2 copy).
    if(s==PN_OK && !page->count){
        pn_w_icon(frame,options->query?PN_ICON_SEARCH:options->favorites?PN_ICON_BOOKMARK:PN_ICON_SHELF,(684-96)/2,520,96,PN_UI_INK);
        const char *head=options->query?"没有找到相关图书":options->favorites?"还没有收藏的图书":recent?"还没有阅读记录":"还没有图书";
        const char *line=options->query?"试试更短的关键词。":options->favorites?"在书籍操作里点“收藏”，常读的书会出现在这里。":recent?"打开一本书，读到哪里会记在这里。":"导入一本书，开始阅读。";
        s=pn_font_size(font,36);if(s==PN_OK)s=pn_w_text_ex(font,frame,head,32,680,620,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,line,32,728,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        if(s==PN_OK && options->query){s=pn_font_size(font,30);if(s==PN_OK)s=pn_w_button(font,frame,"修改搜索词",212,776,260,88,0u);}
        else if(s==PN_OK && !recent && !options->favorites && transfer && options->import_tile){s=pn_font_size(font,30);if(s==PN_OK)s=pn_w_button(font,frame,"导入图书",212,776,260,88,PN_W_SELECTED);}
    }
    // 底部页码与轻触翻页区（<  1 / N  >），不触碰左右边缘空白区。/ Centered page number flanked by compact tap paging arrows (<  1 / N  >), keeping outer margins inert.
    if(s==PN_OK && page->count && page->total)s=shelf_pager(page,font,frame,(unsigned)visible,INFO_Y);
    // 固定底栏：书架 / 传书 / 设置。/ Fixed bottom bar: shelf / transfer / settings.
    if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_navigation(font,frame,PN_NAV_LIBRARY);}
    if(s==PN_OK && options->folder_choices)s=folder_dialog(options,font,frame);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
pn_status_t pn_shelf_render_covers(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers){
    return pn_shelf_render_ex(page,font,frame,selected,recent,transfer,covers,NULL);
}
pn_status_t pn_shelf_render_focus(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int before,int after,const pn_shelf_covers_t *covers,const pn_shelf_options_t *options){
    if(!page || page->count>PN_CATALOG_PAGE_MAX || !font || !font->impl || !frame || !frame->pixels || frame->width!=684 || frame->height!=1216 || frame->stride<342 || before< -1 || after< -1)return PN_INVALID;
    if(!options)options=&default_options;
    if(options->actions || options->entertainment)return PN_UNSUPPORTED;
    size_t visible=pn_shelf_capacity(options);if(visible>page->count)visible=page->count;
    bool home_rows=options->home && !home_spines(options);
    if(before>=(int)visible || (home_rows && before==0))before=-1;
    if(after>=(int)visible || (home_rows && after==0))after=-1;
    if(before==after)return PN_EMPTY;
    if(home_spines(options)){
        pn_frame_t tier=home_spine_frame(frame);
        if(before>=0)binding_clear_focus(&tier,0);
        if(after>=0){
            binding_t books[PN_SPINES_PER_ROW];home_spine_layout(page,books);
            binding_focus(&tier,&books[after]);
        }
        return PN_OK;
    }
    if(!options->home && !options->list_mode && options->style==PN_SHELF_SPINES){
        // 选中标记只占搁板表面三行像素。/ Focus occupies only three scanlines on the ledge.
        if(before>=0)binding_clear_focus(frame,(unsigned)before/PN_SPINES_PER_ROW);
        if(after>=0){
            binding_t books[PN_CATALOG_PAGE_MAX];binding_layout(page->face_indices,page->face_count,books,visible,false);
            binding_focus(frame,&books[after]);
        }
        return PN_OK;
    }
    if(!options->home && !options->list_mode){int slot=import_slot(page,options,true);unsigned cols=columns_of(options);if(slot>=0 && ((before>=0 && (unsigned)before/cols==(unsigned)slot/cols) || (after>=0 && (unsigned)after/cols==(unsigned)slot/cols)))return PN_UNSUPPORTED;}
    int original=font->pixels;pn_status_t s=PN_OK;
    if(options->home){
        if(options->home_recent_style==PN_HOME_RECENT_LIST){
            for(size_t i=1;i<visible && s==PN_OK;i++)if((int)i==before || (int)i==after){pn_frame_rect(frame,0,HOME_BOOKS_Y+(int)(i-1)*HOME_ROW_PITCH,684,HOME_ROW_PITCH,PN_UI_PAPER);s=home_row(page,font,frame,covers,i,after);}
        }else{
            unsigned style=options->home_recent_style;
            if(before>=0)home_recent_mark(frame,style,home_recent_box(style,(size_t)before),false);
            if(after>=0)home_recent_mark(frame,style,home_recent_box(style,(size_t)after),true);
        }
    }else if(options->list_mode){
        // 列表焦点只有左侧标记变化，封面和文字保持原像素。/ List focus changes only the left marker, preserving cover and text pixels.
        if(before>=0)pn_frame_rect(frame,18,LIST_Y+before*LIST_ROW_PITCH+10,10,102,PN_UI_PAPER);
        if(after>=0)pn_w_round_fill(frame,20,LIST_Y+after*LIST_ROW_PITCH+12,6,98,3,PN_UI_INK);
    }else{
        // 按整条网格行清理，覆盖字形边界和书架装饰，不碰另一行、题头或导航。
        // Restore whole grid bands including glyph edges and shelf decoration, preserving other rows, headings and navigation.
        unsigned cols=columns_of(options);int pitch=ROW_PITCH;for(unsigned row=0;row*cols<visible && s==PN_OK;row++)if((before>=0 && (unsigned)before/cols==row) || (after>=0 && (unsigned)after/cols==row)){
            pn_frame_rect(frame,0,GRID_Y+(int)row*pitch,684,pitch,PN_UI_PAPER);
            grid_box_t b=grid_box((size_t)row*cols,options);if(options->style==PN_SHELF_WOOD)ledge(frame,24,b.y+b.h+1,636);
            for(size_t i=(size_t)row*cols;i<visible && i<(size_t)(row+1)*cols && s==PN_OK;i++)s=grid_item(&page->items[i],covers,i,font,frame,(int)i==after,pn_favorites_contains(options->favorite_items,page->items[i].path),options);
        }
    }
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
int pn_shelf_hit_ex(const pn_catalog_page_t *page,int x,int y,const pn_shelf_options_t *options){
    if(!page || x<0 || x>=684 || y<0 || y>=1216)return -1;
    if(!options)options=&default_options;
    if(options->folder_choices){
        size_t total=0,page=0,pages=0;folder_page_bounds(options,&total,&page,&pages);
        if(x<FOLDER_LEFT || x>=FOLDER_LEFT+FOLDER_WIDTH || y<FOLDER_TOP || y>=FOLDER_TOP+FOLDER_HEIGHT)return PN_SHELF_FOLDER_CANCEL;
        if(y<FOLDER_TOP+FOLDER_HEAD_H)return x>=FOLDER_LEFT+FOLDER_WIDTH-124?PN_SHELF_FOLDER_CANCEL:-1;
        int rx=x-(FOLDER_LEFT+FOLDER_PAD_X);
        if(y>=FOLDER_TOP+FOLDER_GRID_TOP && y<FOLDER_TOP+FOLDER_GRID_TOP+FOLDER_ROWS*FOLDER_ROW_PITCH && rx>=0){
            int ry=y-(FOLDER_TOP+FOLDER_GRID_TOP);
            unsigned col=(unsigned)rx/FOLDER_COL_PITCH,row=(unsigned)ry/FOLDER_ROW_PITCH;
            if(col<FOLDER_COLS && row<FOLDER_ROWS && rx%FOLDER_COL_PITCH<FOLDER_CELL_W && ry%FOLDER_ROW_PITCH<FOLDER_CELL_H){
                size_t idx=page*PN_SHELF_FOLDER_PAGE_SIZE+row*FOLDER_COLS+col;
                return idx<total?PN_SHELF_FOLDER_PICK+(int)idx:-1;
            }
            return -1;
        }
        if(y>=FOLDER_TOP+FOLDER_PAGER_TOP && y<FOLDER_TOP+FOLDER_PAGER_TOP+FOLDER_PAGER_H && rx>=0){
            if(rx<FOLDER_CELL_W)return page>0?PN_SHELF_FOLDER_PREV:-1;
            if(rx>=FOLDER_COL_PITCH && rx<FOLDER_COL_PITCH+FOLDER_CELL_W)return page+1u<pages?PN_SHELF_FOLDER_NEXT:-1;
        }
        return -1;
    }
    if(y>=TAB_Y){int tab=pn_w_navigation_hit(x,y);return tab==PN_NAV_HOME?PN_SHELF_READING_HOME:tab==PN_NAV_LIBRARY?PN_SHELF_HOME:tab==PN_NAV_TRANSFER?PN_SHELF_TRANSFER:tab==PN_NAV_SETTINGS?PN_SHELF_MENU:-1;}
    if(options->home){
        if(x>=32 && x<652 && y>=HOME_CARD_Y && y<HOME_CARD_Y+HOME_CARD_H)return page->count?PN_SHELF_CONTINUE:PN_SHELF_HOME;
        if(y>=HOME_RHYTHM_TOP && y<HOME_RHYTHM_SEP && x>=32 && x<652)return PN_SHELF_READING_STATS;
        if(y>=HOME_BOOKS_Y+82 && y<HOME_BOOKS_Y+170 && x>=32 && x<652 && !page->count)return PN_SHELF_TRANSFER;
        if(home_spines(options)){
            if(y<HOME_SPINE_TOP || y>=HOME_SPINE_OFFSET+ART_Y+native_y(tiers[0].foot))return -1;
            binding_t books[PN_SPINES_PER_ROW];size_t count=home_spine_layout(page,books);
            return binding_hit(books,count,x,y-HOME_SPINE_OFFSET);
        }
        for(size_t i=1;i<page->count && i<HOME_RECENT_MAX;i++){
            grid_box_t b=home_recent_box(options->home_recent_style,i);
            if(x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h)return (int)i;
        }
        return -1;
    }
    if(y<56)return -1;
    if(y<CHIP_Y-10){
        if(options->entertainment)return -1;
        if(x>=24 && x<(options->query?220:128))return PN_SHELF_TOOLS;
        if(options->tools_hidden)return -1;
        if(options->search && x>=514 && x<664)return PN_SHELF_SEARCH;
        if(x>=370 && x<514)return PN_SHELF_EXCERPTS;
        if(!options->favorites && !options->query && x>=220 && x<366)return PN_SHELF_SORT;
        return !options->query && !options->favorites && x>=130 && x<214?PN_SHELF_INDEX:-1;
    }
    if(y<CHIP_Y+CHIP_H+6){
        if(y<CHIP_Y-10)return -1;
        if(!options->entertainment && options->layout_toggle && x>=LAYOUT_X && x<664)return PN_SHELF_LAYOUT;
        int chip=(x-38)/CHIP_W;unsigned books=options->favorites_tab?3u:2u,count=books+(options->entertainment_tab?1u:0u);
        if(x>=32 && x<38+(int)count*CHIP_W && chip>=0 && chip<(int)count)return chip==(int)books?PN_SHELF_TAB_ENTERTAINMENT:chip==0?PN_SHELF_TAB_ALL:chip==1?PN_SHELF_TAB_RECENT:PN_SHELF_TAB_FAVORITES;
        return -1;
    }
    if(y<LIST_Y && !options->entertainment && !options->favorites && !options->query){
        if(x>=24 && x<240)return PN_SHELF_SORT;
        if(!options->tools_hidden && options->folder_label && *options->folder_label && x>=250 && x<504)return PN_SHELF_FOLDER;
    }
    if(options->entertainment){
        if(options->entertainment==1)for(unsigned i=0;i<sizeof game_entry_commands/sizeof game_entry_commands[0];i++){grid_box_t b=game_entry_box(i);if(x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h)return game_entry_commands[i];}
        if(options->entertainment==2 && x>=182 && x<502 && y>=966 && y<1054)return PN_SHELF_ENTERTAINMENT_BACK;
        return -1;
    }
    if(!page->count && y>=776 && y<864 && x>=212 && x<472){if(options->query)return PN_SHELF_SEARCH;if(options->import_tile && !options->list_mode && !options->favorites)return PN_SHELF_IMPORT;}
    if(!options->list_mode && options->style==PN_SHELF_SPINES && import_slot(page,options,true)>=0 && x>=522 && x<654 && y>=1052 && y<1098)return PN_SHELF_IMPORT;
    if(y<INFO_Y){
        if(y<LIST_Y)return -1;
        if(!options->list_mode && options->style==PN_SHELF_SPINES){
            size_t cap=pn_shelf_capacity(options),count=page->count<cap?page->count:cap;
            binding_t books[PN_CATALOG_PAGE_MAX];binding_layout(page->face_indices,page->face_count,books,count,false);
            return binding_hit(books,count,x,y);
        }
        {int slot=import_slot(page,options,true);if(slot>=0){grid_box_t b=grid_box((size_t)slot,options);if(x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h)return PN_SHELF_IMPORT;}}
        if(options->list_mode){
            if(x<32 || x>=652)return -1;
            int row=(y-LIST_Y)/LIST_ROW_PITCH;if(row>=LIST_ROWS || row>=(int)page->count)return -1;
            return row;
        }
        for(size_t i=0;i<page->count && i<pn_shelf_capacity(options);i++){grid_box_t b=grid_box(i,options);
            int inset=options->style==PN_SHELF_WOOD?4:0;
            if(x>=b.x-inset && x<b.x+b.w+inset && y>=b.y && y<b.y+b.h+48){
                return (int)i;
            }
        }
        return -1;
    }
    if(y>=INFO_Y-4 && y<TAB_Y)return shelf_pager_hit(page,x);
    return -1;
}
int pn_shelf_hit(const pn_catalog_page_t *page,int x,int y){return pn_shelf_hit_ex(page,x,y,NULL);}

/* 4列7行：A–Z、#、返回。/ Four columns by seven rows: A–Z, #, Back. */
static const char cells[]="abcdefghijklmnopqrstuvwxyz#<";
pn_status_t pn_shelf_index_render(pn_font_t *font,pn_frame_t *frame){
    if(!font || !font->impl || !frame || !frame->pixels || frame->width!=684 || frame->height!=1216 || frame->stride<342)return PN_INVALID;
    int original=font->pixels;
    pn_frame_clear(frame,15);
    pn_status_t s=pn_w_status(font,frame);
    if(s==PN_OK)s=pn_font_size(font,34);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"按书名首字母跳转（中文按拼音）",32,126,620,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=pn_font_size(font,40);
    for(int i=0;i<28 && s==PN_OK;i++){int x=32+(i%4)*157,y=180+(i/4)*125;
        pn_w_round_fill(frame,x,y,150,115,14,cells[i]=='<'?PN_UI_SURFACE:PN_UI_PAPER);
        pn_w_round_stroke(frame,x,y,150,115,14,1.5f,cells[i]=='<'?PN_UI_INK:9);
        char label[8];if(cells[i]=='<')strcpy(label,"返回");else if(cells[i]=='#')strcpy(label,"#");else{label[0]=(char)(cells[i]-'a'+'A');label[1]=0;}
        s=pn_w_text_ex(font,frame,label,x,y+72,150,PN_ALIGN_CENTER,PN_UI_INK,cells[i]=='<');}
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
char pn_shelf_index_hit(int x,int y){
    if(x<32 || y<180)return 0;
    int column=(x-32)/157,row=(y-180)/125;
    if(column>3 || row>6 || (x-32)%157>=150 || (y-180)%125>=115)return 0;
    return cells[row*4+column];
}
pn_status_t pn_shelf_render(const pn_catalog_page_t *p,pn_font_t *f,pn_frame_t *b){return pn_shelf_render_selected(p,f,b,-1);}
pn_status_t pn_shelf_render_selected(const pn_catalog_page_t *p,pn_font_t *f,pn_frame_t *b,int selected){return pn_shelf_render_mode(p,f,b,selected,false);}

pn_status_t pn_shelf_render_mode(const pn_catalog_page_t *p,pn_font_t *f,pn_frame_t *b,int selected,bool recent){return pn_shelf_render_mode_with_transfer(p,f,b,selected,recent,false);}
pn_status_t pn_shelf_render_mode_with_transfer(const pn_catalog_page_t *p,pn_font_t *f,pn_frame_t *b,int selected,bool recent,bool transfer){return pn_shelf_render_covers(p,f,b,selected,recent,transfer,NULL);}
int pn_shelf_hit_with_transfer(const pn_catalog_page_t *p,int x,int y,bool enabled){if(enabled && p && pn_w_navigation_hit(x,y)==PN_NAV_TRANSFER)return PN_SHELF_TRANSFER;return pn_shelf_hit(p,x,y);}

#include "pn_text_file.h"
static pn_status_t with_font_file(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,
    pn_pool_t *pool,pn_media_t *media,const char *font_path,const pn_shelf_options_t *options,bool focus,int before){
    if(focus && options && options->list_mode && !options->home)return pn_shelf_render_focus(page,font,frame,before,selected,covers,options);
    pn_text_file_t file={0};pn_media_lease_t lease;pn_font_t extra={0};pn_text_source_t source={0};bool leased=false,file_open=false,font_open=false;
    // 动态书名先用系统中文补字；借阅读字体作为末级补字。只开字体、不做全量字形校验；外置字体失败仍可使用系统字库。
    // Dynamic titles use system CJK first and the borrowed reading font last. Only open the font without full glyph validation; an external-font failure still allows system glyphs.
    if(!(options && options->entertainment) && font_path && *font_path && pool && media && media->available){
        leased=pn_media_acquire(media,PN_MEDIA_READ,&lease)==PN_OK;
        file_open=leased && pn_text_file_open(&file,media,&lease,font_path,&source)==PN_OK;
        font_open=file_open && pn_font_open(&extra,pool,&source,28)==PN_OK;
        if(font_open)pn_w_set_fallback(&extra);
    }
    pn_w_font_scope_t scope={0};pn_status_t status=pool?pn_w_font_scope_begin(&scope,pool,font_open?&extra:NULL):PN_OK;
    if(status==PN_OK)status=focus?pn_shelf_render_focus(page,font,frame,before,selected,covers,options):pn_shelf_render_ex(page,font,frame,selected,recent,transfer,covers,options);
    if(status==PN_OK && options && options->actions)status=pn_book_actions_render(options->actions,font,frame);
    pn_w_font_scope_end(&scope);pn_w_set_fallback(NULL);
    if(font_open)pn_font_close(&extra);
    if(file_open)(void)pn_text_file_close(&file);
    if(leased)(void)pn_media_release(media,&lease);
    return status;
}
pn_status_t pn_shelf_render_with_font_file_ex(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,pn_pool_t *pool,pn_media_t *media,const char *font_path,const pn_shelf_options_t *options){return with_font_file(page,font,frame,selected,recent,transfer,covers,pool,media,font_path,options,false,-1);}
pn_status_t pn_shelf_focus_with_font_file(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int before,int after,const pn_shelf_covers_t *covers,pn_pool_t *pool,pn_media_t *media,const char *font_path,const pn_shelf_options_t *options){return with_font_file(page,font,frame,after,false,false,covers,pool,media,font_path,options,true,before);}
pn_status_t pn_shelf_render_with_font_file(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,
    pn_pool_t *pool,pn_media_t *media,const char *font_path){
    return pn_shelf_render_with_font_file_ex(page,font,frame,selected,recent,transfer,covers,pool,media,font_path,NULL);
}
