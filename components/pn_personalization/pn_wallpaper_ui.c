/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：锁屏壁纸设置页状态机与绘制，原图READ预处理，应用时WRITE内部记录。
 * English: lock-wallpaper settings state machine and drawing; READ preprocessing of sources, WRITE of internal records on apply.
 * 冻结：预览草稿与已保存选择分开；应用失败重新读取已保存选择，不假定未提交。
 * Frozen: the preview draft is separate from the saved selection; failed applies reload the saved selection instead of assuming nothing committed.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_wallpaper_ui.h"
#include "pn_orientation.h"
#include "pn_widgets.h"
#include "pn_image.h"
#include "pn_text_file.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#define W pn_ui_width()
#define H pn_ui_height()
#define PW (W/2)
#define PH (H/2)
#define PX ((W-PW)/2)
#define PY 140
#define RESERVE (256u*1024u)
#define IMAGE_ROWS 6
#define TW 144
#define TH 256
#define THUMB_BYTES (TW*TH/2)
typedef struct {
    pn_pool_t *pool;pn_media_t *images;char directory[PN_CATALOG_PATH_MAX],cache_dir[PN_WALLPAPER_PATH_MAX];
    char mask_dir[PN_CATALOG_PATH_MAX],mask_cache_dir[PN_WALLPAPER_PATH_MAX];
    pn_wallpaper_store_t store,mask_store;bool has_store,has_mask_store,busy,tabbed;
    pn_font_t font;uint8_t *canvas_px,*bitmap_px,*small_px,*alpha_px;pn_frame_t canvas,bitmap,small,alpha;
    pn_catalog_page_t page;pn_lock_selection_t saved,saved_mask,draft;pn_bookmark_lock_t bookmark;bool saved_known,saved_mask_known,bitmap_valid;
    pn_wallpaper_transform_t prepared;char prepared_path[PN_WALLPAPER_PATH_MAX];
    uint64_t prepared_size;int64_t prepared_mtime;
    pn_book_id_t prepared_mask_identity;
    pn_lock_mode_t chosen;
    bool sample; ///< 只读全屏轮播预览 / Read-only fullscreen shuffle sample
    pn_wallpaper_rotation_t rotation; ///< 已保存的壁纸及遮罩轮播开关 / Persisted wallpaper and mask rotation flags
    uint8_t thumbs[IMAGE_ROWS][THUMB_BYTES];bool thumb_valid[IMAGE_ROWS];size_t thumb_next;
    pn_image_job_t thumb_job;pn_text_file_t thumb_file;pn_text_source_t thumb_source;pn_pool_t thumb_pool;
    pn_media_lease_t thumb_lease;bool thumb_held;uint64_t thumb_offset;
    struct stat thumb_stat;pn_frame_t thumb_frame;
    char message[96];
} ui_t;
static const char *mode_name(const pn_lock_selection_t *s){return s->mode==PN_LOCK_BOOKMARK?"书签锁屏":s->mode==PN_LOCK_MASK?"透明遮罩":s->mode==PN_LOCK_CUSTOM?"全屏壁纸":"系统默认";}
static uint8_t rotation_flag(const ui_t *u){return u->chosen==PN_LOCK_MASK?PN_WALLPAPER_ROTATE_MASK:PN_WALLPAPER_ROTATE_WALL;}
// 分步任务独占源租约；任何导航先关闭，避免占用后续应用/传输。/ Incremental jobs own their source lease; navigation closes it before apply/transfer.
static void thumbnail_close(ui_t *u){
    pn_image_job_close(&u->thumb_job);(void)pn_text_file_close(&u->thumb_file);
    if(u->thumb_held)(void)pn_media_release(u->images,&u->thumb_lease);
    u->thumb_held=false;
}
static void thumbnail_reset(ui_t *u){thumbnail_close(u);u->thumb_next=0;memset(u->thumb_valid,0,sizeof u->thumb_valid);}
static const char *active_dir(const ui_t *u){
    return (u->chosen==PN_LOCK_MASK && *u->mask_dir)?u->mask_dir:u->directory;
}
static const char *active_cache(const ui_t *u){
    return (u->chosen==PN_LOCK_MASK && *u->mask_dir)?u->mask_cache_dir:u->cache_dir;
}
static void strip_image_ext(const char *name,char *out,size_t cap){
    if(!out || !cap)return;
    out[0]=0;if(!name || !*name)return;
    const char *slash=strrchr(name,'/');if(slash)name=slash+1;
    size_t n=strlen(name);
    const char *dot=strrchr(name,'.');
    if(dot && dot>name){
        const char *ext=dot+1;
        if(!strcasecmp(ext,"png") || !strcasecmp(ext,"jpg") || !strcasecmp(ext,"jpeg"))n=(size_t)(dot-name);
    }
    if(n>=cap){n=cap-1;while(n>0 && ((unsigned char)name[n]&0xc0u)==0x80u)n--;}
    memcpy(out,name,n);out[n]=0;
}
// 命中整CRC的缩略图在首帧前装入，未命中留给原分步任务。/ Load CRC-verified thumbnails before the first frame; leave misses to the incremental decoder.
static void thumbnails_cached(ui_t *u){
    const char *cache=active_cache(u);
    if(!*cache)return;
    pn_media_lease_t lease;if(pn_media_acquire(u->images,PN_MEDIA_READ,&lease)!=PN_OK)return;
    for(size_t i=0;i<u->page.count && i<IMAGE_ROWS;i++){
        pn_frame_t thumb;(void)pn_frame_bind(&thumb,u->thumbs[i],THUMB_BYTES,TW,TH);
        u->thumb_valid[i]=pn_wallpaper_thumbnail_load(u->images,&lease,cache,u->page.items[i].path,&thumb)==PN_OK;
    }
    (void)pn_media_release(u->images,&lease);
    while(u->thumb_next<u->page.count && u->thumb_next<IMAGE_ROWS && u->thumb_valid[u->thumb_next])u->thumb_next++;
}
static pn_status_t thumbnail_read(void *ctx,uint8_t *out,size_t cap,size_t *n){
    ui_t *u=ctx;if(u->thumb_offset>=u->thumb_source.size){*n=0;return PN_EMPTY;}
    pn_status_t s=u->thumb_source.read_at(u->thumb_source.ctx,u->thumb_offset,out,cap,n);
    if(s==PN_OK)u->thumb_offset+=*n;
    return s;
}
static void *thumbnail_alloc(void *ctx,size_t bytes){return pn_alloc_tagged(ctx,PN_MEM_UI,bytes);}
static void thumbnail_free(void *ctx,void *ptr){(void)ctx;pn_free(ptr);}
static pn_status_t load_page(ui_t *u,const char *cursor,bool previous){
    const char *dir=active_dir(u);
    pn_catalog_page_t *next=pn_alloc_tagged(u->pool,PN_MEM_UI,sizeof *next);if(!next)return PN_NO_MEMORY;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(u->images,PN_MEDIA_READ,&lease);
    if(status==PN_OK){status=previous?pn_catalog_image_page_before(u->images,&lease,dir,cursor,next):pn_catalog_image_page(u->images,&lease,dir,cursor,next);(void)pn_media_release(u->images,&lease);}
    if(status==PN_OK && (next->count || !*cursor)){thumbnail_reset(u);u->page=*next;thumbnails_cached(u);}
    else if(status==PN_EMPTY || (status==PN_IO && !*cursor)){thumbnail_reset(u);memset(&u->page,0,sizeof u->page);status=PN_OK;}
    pn_free(next);return status;
}
static void reload_saved(ui_t *u){
    // 读不到时保留已知值；壁纸（lock.a/b）与阅读遮罩（mask.a/b）独立读取并兼容旧版单槽遮罩记录。
    // Keep known values when unreadable; load wallpaper (lock.a/b) and reading mask (mask.a/b) independently while staying compatible with legacy single-slot mask records.
    if(!u->has_store)return;
    pn_media_lease_t lease;
    if(pn_media_acquire(u->store.media,PN_MEDIA_READ,&lease)!=PN_OK)return;
    pn_lock_selection_t s={0},ms={0};
    pn_status_t status=pn_wallpaper_load(&u->store,&lease,&s,NULL);
    pn_status_t mstatus=pn_wallpaper_mask_load(&u->store,&lease,pn_ui_landscape(),&ms);
    (void)pn_wallpaper_rotation_load(&u->store,&lease,&u->rotation);
    (void)pn_media_release(u->store.media,&lease);
    if(status==PN_OK){
        if(s.mode==PN_LOCK_SIMPLE || s.mode==PN_LOCK_BOOK)s.mode=PN_LOCK_DEFAULT;
        if(s.mode==PN_LOCK_MASK)s=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT};
        s.hint=false;u->saved=s;u->saved_known=true;
    }else if(status==PN_EMPTY){u->saved=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};u->saved_known=true;}
    else if(status==PN_CORRUPT)u->saved_known=false;
    if(mstatus==PN_OK){ms.hint=false;if(ms.mode!=PN_LOCK_MASK)ms=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};u->saved_mask=ms;u->saved_mask_known=true;}
    else if(mstatus==PN_EMPTY){u->saved_mask=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};u->saved_mask_known=true;}
    else if(mstatus==PN_CORRUPT)u->saved_mask_known=false;
}
/* 按草稿生成预览：自定义时仅在路径/参数变化后重新预处理。/ Build the draft preview; custom sources are re-preprocessed only when path/parameters change. */
static pn_status_t build_preview(ui_t *u){
    pn_status_t status=PN_OK;
    if((u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK) && (!u->bitmap_valid || strcmp(u->prepared_path,u->draft.source) || memcmp(&u->prepared,&u->draft.transform,sizeof u->prepared))){
        u->bitmap_valid=false;pn_media_lease_t lease;status=pn_media_acquire(u->images,PN_MEDIA_READ,&lease);
        size_t free_bytes=u->pool->limit>u->pool->used?u->pool->limit-u->pool->used:0;
        if(status==PN_OK){
            struct stat before,after;
            if(stat(u->draft.source,&before) || !S_ISREG(before.st_mode))status=PN_IO;
            if(status==PN_OK && u->draft.mode==PN_LOCK_MASK){
                if(!u->alpha_px)u->alpha_px=pn_alloc_tagged(u->pool,PN_MEM_UI,PN_WALLPAPER_BYTES);
                if(!u->alpha_px)status=PN_NO_MEMORY;
                else{(void)pn_frame_bind(&u->alpha,u->alpha_px,PN_WALLPAPER_BYTES,W,H);free_bytes=u->pool->limit>u->pool->used?u->pool->limit-u->pool->used:0;
                    const char *cache=active_cache(u);
                    status=u->sample?pn_wallpaper_rotation_image(u->pool,u->images,&lease,u->draft.source,u->rotation,&u->bitmap,&u->alpha):
                        pn_wallpaper_mask_prepare_identified(u->pool,u->images,&lease,u->draft.source,u->draft.transform,free_bytes>RESERVE?free_bytes-RESERVE:1,&u->bitmap,&u->alpha,*cache?cache:NULL,&u->prepared_mask_identity);}
            }else if(status==PN_OK){const char *cache=active_cache(u);status=u->sample?pn_wallpaper_rotation_image(u->pool,u->images,&lease,u->draft.source,u->rotation,&u->bitmap,NULL):
                pn_wallpaper_prepare_cached(u->pool,u->images,&lease,u->draft.source,u->draft.transform,free_bytes>RESERVE?free_bytes-RESERVE:1,&u->bitmap,*cache?cache:NULL);}
            if(status==PN_OK && (stat(u->draft.source,&after) || before.st_size!=after.st_size || before.st_mtime!=after.st_mtime))status=PN_STALE_MEDIA;
            if(status==PN_OK){u->prepared_size=(uint64_t)after.st_size;u->prepared_mtime=(int64_t)after.st_mtime;u->draft.source_size=u->prepared_size;u->draft.source_mtime=u->prepared_mtime;}
            (void)pn_media_release(u->images,&lease);}
        if(status==PN_OK){u->bitmap_valid=true;u->prepared=u->draft.transform;strcpy(u->prepared_path,u->draft.source);}
    }
    if(status!=PN_OK)return status;
    if(u->draft.mode==PN_LOCK_CUSTOM || u->draft.cached_book)memcpy(u->canvas_px,u->bitmap_px,PN_WALLPAPER_BYTES);
    if(u->draft.mode==PN_LOCK_MASK){
        pn_frame_clear(&u->canvas,15);
        static const char *const lines[]={
            "晨光越过窗沿，在翻开的书页上缓缓移动。远处的树影落进院子，风吹动了没有写完的信。",
            "沿着河边的小路走了一段，才想起把夹在书中的那片叶子留给秋天。",
            "过了桥便是老街。旧报纸贴着玻璃，抬头还能看见屋檐下昨夜落下的雨。"
        };
        int original=u->font.pixels;
        status=pn_font_size(&u->font,28);
        for(int y=104,i=0;y<H-72 && status==PN_OK;y+=54,i++)
            status=pn_w_text(&u->font,&u->canvas,lines[i%3],48,y,W-96,PN_ALIGN_LEFT);
        pn_status_t restored=pn_font_size(&u->font,original);
        if(status!=PN_OK || restored!=PN_OK)return status==PN_OK?restored:status;
        status=pn_wallpaper_mask_render(&u->bitmap,&u->alpha,&u->canvas);if(status!=PN_OK)return status;
    }
    if(u->sample)return PN_OK;
    // 有效书封与自定义使用相同预览/持久路径；无候选保留系统默认占位。/ Valid book covers share the custom preview/persistence path; no candidate retains default artwork.
    pn_lock_selection_t shown=u->draft;if(shown.mode==PN_LOCK_BOOK && !shown.cached_book)shown.mode=PN_LOCK_DEFAULT;
    status=shown.mode==PN_LOCK_BOOKMARK?pn_bookmark_lock_render(&u->bookmark,NULL,&u->font,"",&u->canvas):pn_lock_render(&shown,&u->font,"",&u->canvas);
    if(status==PN_OK){for(int y=0;y<PH;y++)for(int x=0;x<PW;x++){unsigned sum=pn_frame_get(&u->canvas,2*x,2*y)+pn_frame_get(&u->canvas,2*x+1,2*y)+pn_frame_get(&u->canvas,2*x,2*y+1)+pn_frame_get(&u->canvas,2*x+1,2*y+1);pn_frame_pixel(&u->small,x,y,(uint8_t)((sum+2)/4));}}
    return status;
}
/* 版式：列表页=顶栏、三个模式按钮、图片行、翻页；预览页=顶栏（取消/应用）、半尺寸预览、调整按钮。
 * Layout: list page = header, three mode buttons, image rows, paging; preview page = header (cancel/apply), half-size preview and adjustment buttons. */
#define MODE_BUTTON_Y 196
#define IMAGE_SECTION_Y 400
#define IMAGE_ROW_Y 432
#define IMAGE_PITCH 324
#define PAGER_Y 1084
#define CONTROL_Y0 770
#define CONTROL_PITCH 90
#define MOVE_BTN_Y 1032
#define MOVE_BTN_H 74
/// 判断当前预览图是否位于标准壁纸/遮罩目录且可直接移到另一目录。/ Check whether the previewed image lives in the standard wallpaper/mask folder and can be moved to the counterpart folder.
static bool can_move_other(const ui_t *u,const char **src_dir_out,const char **dst_dir_out,const char **leaf_out){
    if(!u || !*u->mask_dir || !*u->directory || strcmp(u->directory,u->mask_dir)==0)return false;
    if(u->draft.mode!=PN_LOCK_CUSTOM && u->draft.mode!=PN_LOCK_MASK)return false;
    const char *src_dir=u->draft.mode==PN_LOCK_MASK?u->mask_dir:u->directory;
    const char *dst_dir=u->draft.mode==PN_LOCK_MASK?u->directory:u->mask_dir;
    size_t dlen=strlen(src_dir);
    if(!dlen || strncmp(u->draft.source,src_dir,dlen)!=0 || u->draft.source[dlen]!='/')return false;
    const char *leaf=u->draft.source+dlen+1u;
    if(!*leaf || strchr(leaf,'/') || strchr(leaf,'\\'))return false;
    if(src_dir_out)*src_dir_out=src_dir;
    if(dst_dir_out)*dst_dir_out=dst_dir;
    if(leaf_out)*leaf_out=leaf;
    return true;
}
static pn_status_t line_text(ui_t *u,const char *value,int size,int baseline,pn_align_t align){
    int original=u->font.pixels;pn_status_t s=pn_font_size(&u->font,size);
    if(s==PN_OK)s=pn_w_text(&u->font,&u->canvas,value,PN_UI_MARGIN,baseline,u->canvas.width-64,align);
    pn_status_t restored=pn_font_size(&u->font,original);return s==PN_OK?restored:s;
}
static pn_status_t sized_button_px(ui_t *u,const char *label,int px,int x,int y,int w,int h,unsigned style){
    int original=u->font.pixels;pn_status_t s=pn_font_size(&u->font,px);
    if(s==PN_OK)s=pn_w_button(&u->font,&u->canvas,label,x,y,w,h,style);
    pn_status_t restored=pn_font_size(&u->font,original);return s==PN_OK?restored:s;
}
static pn_status_t sized_button(ui_t *u,const char *label,int x,int y,int w,int h,unsigned style){
    return sized_button_px(u,label,30,x,y,w,h,style);
}
typedef struct {int summary_y,summary_px,mode_y,mode_h,mode_px,action_y,action_h,action_px,sec_y,grid_y,grid_pitch,card_h,pager_y,pager_h,msg_y;} wui_layout_t;
static wui_layout_t wui_layout(bool tabbed){
    if(tabbed)return (wui_layout_t){1052,20,224,60,26,298,56,25,398,414,310,294,1074,74,1190};
    return (wui_layout_t){168,28,MODE_BUTTON_Y,80,30,294,56,30,IMAGE_SECTION_Y,IMAGE_ROW_Y,IMAGE_PITCH,300,PAGER_Y,80,1196};
}
/* 横屏锁屏壁纸设置页常量（1216×684：列表页顶栏控制+1×6缩略图+底栏翻页；预览页左608×342半尺寸预览+右控制按钮）。
 * Landscape wallpaper-UI constants (1216x684: top controls + 1x6 thumbnails + bottom pager; preview puts 608x342 preview left and controls right). */
#define WUI_LAND_BAR_H 62
#define WUI_LAND_MODE_W 168
#define WUI_LAND_MODE_GAP 12
#define WUI_LAND_ACT_X 584
#define WUI_LAND_ACT_W 288
#define WUI_LAND_ACT_GAP 24
#define WUI_LAND_CARD_W 182
#define WUI_LAND_CARD_GAP 12
#define WUI_LAND_PAGER_Y 596
#define WUI_LAND_PAGER_H 64
#define WUI_LAND_PREV_X 32
#define WUI_LAND_PREV_Y 106
#define WUI_LAND_CTL_X 672
#define WUI_LAND_CTL_W 246
#define WUI_LAND_CTL_GAP 20
#define WUI_LAND_CTL_H 76
// 预览操作固定在表单末端，隐藏选项不改变热区。/ Pin preview actions below the form even when options disappear.
enum { LAND_MOVE_Y=398, LAND_APPLY_Y=548, PORT_APPLY_Y=1128, APPLY_H=76 };
static pn_status_t draw_apply(ui_t *u){
    bool land=pn_ui_landscape();
    return sized_button_px(u,"应用",28,land?WUI_LAND_CTL_X:32,land?LAND_APPLY_Y:PORT_APPLY_Y,land?512:620,APPLY_H,PN_W_SELECTED);
}
enum { MASK_FORM_H=50,MASK_FORM_PITCH=60,MASK_LABEL_W=126 };
typedef struct {int x,y,w,move_y;} mask_form_t;
static mask_form_t mask_form(void){
    return pn_ui_landscape()?(mask_form_t){672,188,512,LAND_MOVE_Y}:(mask_form_t){32,796,620,MOVE_BTN_Y};
}
static const char *mask_heading(const ui_t *u){
    bool backup=(u->rotation.flags&PN_WALLPAPER_ROTATE_MASK)!=0;
    if(pn_ui_landscape())return backup?"横屏备用遮罩":"横屏固定遮罩";
    return backup?"竖屏备用遮罩":"竖屏固定遮罩";
}
static pn_status_t draw_mask_form(ui_t *u){
    mask_form_t g=mask_form();
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    char centered[32]="居中";
    int shift=u->draft.transform.shift;
    if(shift)snprintf(centered,sizeof centered,"居中（%+d）",shift);
    static const char *const angle[]={"0°","90°","180°","270°"};
    static const char *const fit[]={"完整显示","铺满裁切"};
    const char *const crop[]={"−",centered,"+"};
    const char *const *labels[]={angle,fit,crop};
    const char *const names[]={"角度","适配","裁切偏移"};
    const unsigned counts[]={4,2,3};
    int values[]={u->draft.transform.rotation,u->draft.transform.fit,shift?-1:1};
    int old=font->pixels;
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,mask_heading(u),g.x,g.y-14,g.w,PN_ALIGN_LEFT,PN_UI_MUTED,true);
    unsigned rows=u->draft.transform.fit==PN_WALLPAPER_COVER?3u:2u;
    for(unsigned row=0;row<rows && s==PN_OK;row++){
        int y=g.y+(int)row*MASK_FORM_PITCH;
        pn_w_form_row_t form={g.x,y,g.w,MASK_FORM_H,MASK_LABEL_W};
        s=pn_w_form_choice(font,f,form,names[row],labels[row],counts[row],values[row]);
    }
    if(s==PN_OK && can_move_other(u,NULL,NULL,NULL))
        s=sized_button_px(u,"移至「锁屏壁纸」目录",24,g.x,g.move_y,g.w,MOVE_BTN_H,0u);
    pn_status_t restored=pn_font_size(font,old);return s==PN_OK?restored:s;
}
static int mask_form_hit(const ui_t *u,int x,int y){
    mask_form_t g=mask_form();
    pn_w_form_row_t form={g.x,g.y,g.w,MASK_FORM_H,MASK_LABEL_W};
    int i=pn_w_form_choice_hit(form,4,x,y);
    if(i>=0)return PN_WUI_ANGLE+i;
    form.y+=MASK_FORM_PITCH;
    i=pn_w_form_choice_hit(form,2,x,y);
    if(i>=0)return PN_WUI_CONTAIN+i;
    if(u->draft.transform.fit==PN_WALLPAPER_COVER){
        static const int commands[]={PN_WUI_LEFT,PN_WUI_CENTER,PN_WUI_RIGHT};
        form.y+=MASK_FORM_PITCH;
        i=pn_w_form_choice_hit(form,3,x,y);
        if(i>=0)return commands[i];
    }
    if(x>=g.x && x<g.x+g.w && y>=g.move_y && y<g.move_y+MOVE_BTN_H && can_move_other(u,NULL,NULL,NULL))
        return PN_WUI_MOVE_OTHER;
    return -1;
}
static int wui_land_bar_y(bool tabbed){return tabbed?146:138;}
static int wui_land_grid_y(bool tabbed){return tabbed?236:204;}
static int wui_land_card_h(bool tabbed){return tabbed?326:372;}
/// 设置入口留出侧栏，独立图库保持全宽。/ Reserve the sidebar only for the settings entry.
typedef struct {
    int x,mode,action,button,card; ///< 起点、模式宽、操作起点及按钮和缩略图宽。/ Origin, mode width, action origin, button and tile widths.
} wall_grid_t;
static wall_grid_t wall_grid(bool tabbed){
    return tabbed?(wall_grid_t){292,124,712,224,138}:
        (wall_grid_t){32,WUI_LAND_MODE_W,WUI_LAND_ACT_X,WUI_LAND_ACT_W,WUI_LAND_CARD_W};
}
static bool rotating_images(const ui_t *u){
    return u->chosen!=PN_LOCK_BOOKMARK && (u->rotation.flags&rotation_flag(u));
}
// 绘制和命中复用同一行尺寸，预览本页首图，不变更单张构图。
// Share row geometry for paint and hit testing. Preview the first image without changing its fixed transform.
typedef struct {int x,y,pitch,h;} angle_row_t;
static angle_row_t angle_row(const ui_t *u){
    if(W==1216){
        int x=wall_grid(u->tabbed).x;
        return (angle_row_t){x,wui_land_bar_y(u->tabbed)+72,(1184-x+10)/5,50};
    }
    return (angle_row_t){32,362,126,44};
}
static pn_status_t draw_angles(ui_t *u){
    static const char *const labels[]={"0°","90°","180°","270°","轮播预览"};
    angle_row_t row=angle_row(u);
    int selected=pn_wallpaper_rotation_angle(u->rotation,W==1216,u->chosen==PN_LOCK_MASK);
    for(int i=0;i<5;i++){
        unsigned style=i==4 && !u->page.count?PN_W_DISABLED:i==selected?PN_W_SELECTED:0u;
        pn_status_t s=sized_button_px(u,labels[i],22,row.x+i*row.pitch,row.y,row.pitch-10,row.h,style);
        if(s!=PN_OK)return s;
    }
    return PN_OK;
}
static pn_status_t draw_landscape(ui_t *u,pn_wallpaper_screen_t screen){
    pn_status_t s=PN_OK;char line[PN_WALLPAPER_PATH_MAX+64];
    if(screen==PN_WUI_LIST){
        int bar_y=wui_land_bar_y(u->tabbed),grid_y=wui_land_grid_y(u->tabbed),card_h=wui_land_card_h(u->tabbed);
        wall_grid_t grid=wall_grid(u->tabbed);
        static const char *const tabs[2]={"锁屏与唤醒","壁纸与遮罩"};
        s=u->tabbed?pn_w_settings_group(&u->font,&u->canvas,"锁屏与唤醒",tabs,2,1,0):
            pn_w_header(&u->font,&u->canvas,"< 返回","锁屏壁纸",NULL);
        const char *wall=u->rotation.flags&PN_WALLPAPER_ROTATE_WALL?"随机轮播":u->saved_known?mode_name(&u->saved):"系统默认";
        const char *mask=u->rotation.flags&PN_WALLPAPER_ROTATE_MASK?"随机轮播":u->saved_mask_known && u->saved_mask.mode==PN_LOCK_MASK?"已开启":"已关闭";
        snprintf(line,sizeof line,"壁纸：%s · 横屏遮罩：%s",wall,mask);
        static const char *const names[3]={"壁纸","遮罩","书签"};
        int mode_idx=u->chosen==PN_LOCK_MASK?1:u->chosen==PN_LOCK_BOOKMARK?2:0;
        for(int i=0;i<3 && s==PN_OK;i++){
            s=sized_button_px(u,names[i],24,grid.x+i*(grid.mode+WUI_LAND_MODE_GAP),bar_y,grid.mode,WUI_LAND_BAR_H,i==mode_idx?PN_W_SELECTED:0u);
        }
        bool images=u->chosen!=PN_LOCK_BOOKMARK;
        bool rotating=rotating_images(u);
        const char *reset=u->chosen==PN_LOCK_MASK?(rotating?"清除备用遮罩":"关闭阅读遮罩"):(rotating?"重置备用壁纸":"重置为系统默认");
        if(s==PN_OK)s=sized_button_px(u,reset,23,grid.action,bar_y,images?grid.button:1184-grid.action,WUI_LAND_BAR_H,0u);
        if(s==PN_OK && images)s=sized_button_px(u,rotating?"随机轮播：开":"随机轮播：关",23,grid.action+grid.button+WUI_LAND_ACT_GAP,bar_y,grid.button,WUI_LAND_BAR_H,rotating?PN_W_SELECTED:0u);
        if(rotating){
            int delta=bar_y+132-grid_y;grid_y+=delta;card_h-=delta;
            if(s==PN_OK)s=draw_angles(u);
        }
        if(s==PN_OK && !images){
            const char *bookmark_note=u->rotation.flags&PN_WALLPAPER_ROTATE_WALL?"壁纸轮播开启时，书签作为备用锁屏。":"书签自动使用本地阅读数据，无需选择图片。";
            char bnote[192];snprintf(bnote,sizeof bnote,"%s 当前壁纸：%s · 阅读遮罩：%s。",bookmark_note,wall,mask);
            s=pn_w_text_lines_ex(&u->font,&u->canvas,bnote,grid.x,grid_y+54,1184-grid.x,3,34,PN_UI_MUTED,false);
        }
        int saved_px=u->font.pixels;
        for(size_t i=0;images && i<u->page.count && i<IMAGE_ROWS && s==PN_OK;i++){
            int x=grid.x+(int)i*(grid.card+WUI_LAND_CARD_GAP),y=grid_y;
            bool selected=(u->chosen==PN_LOCK_MASK && u->saved_mask_known && u->saved_mask.mode==PN_LOCK_MASK && !strcmp(u->saved_mask.source,u->page.items[i].path))
                || (u->chosen==PN_LOCK_CUSTOM && u->saved_known && u->saved.mode==PN_LOCK_CUSTOM && !strcmp(u->saved.source,u->page.items[i].path));
            pn_w_round_fill(&u->canvas,x+2,y+2,grid.card-4,card_h,14,PN_UI_SELECT);
            pn_w_round_fill(&u->canvas,x,y,grid.card,card_h,14,PN_UI_PAPER);
            pn_w_round_stroke(&u->canvas,x,y,grid.card,card_h,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
            if(u->thumb_valid[i]){
                pn_frame_t thumb={u->thumbs[i],TW,TH,TW/2};
                const int dh=card_h<288?card_h-64:224,dw=dh*9/16,dx=x+(grid.card-dw)/2,dy=y+16;
                for(int row=0;row<dh;row++)for(int col=0;col<dw;col++)pn_frame_pixel(&u->canvas,dx+col,dy+row,pn_frame_get(&thumb,col*TW/dw,row*TH/dh));
            }
            else pn_w_icon(&u->canvas,i>=u->thumb_next?PN_ICON_LOADING:PN_ICON_IMAGE,x+(grid.card-52)/2,y+102,52,PN_UI_MUTED);
            if(selected){
                pn_w_dot(&u->canvas,(float)(x+grid.card-20),(float)(y+20),13.0f,PN_UI_INK);
                pn_w_icon(&u->canvas,PN_ICON_CHECK,x+grid.card-28,y+12,16,PN_UI_PAPER);
            }
            char label[PN_CATALOG_NAME_MAX];strip_image_ext(u->page.items[i].name,label,sizeof label);
            if(pn_font_size(&u->font,20)==PN_OK)s=pn_w_text_ex(&u->font,&u->canvas,label,x+8,y+card_h-18,grid.card-16,PN_ALIGN_CENTER,PN_UI_INK,selected);
        }
        if(s==PN_OK && images && !u->page.count){
            const char *empty_msg=u->chosen==PN_LOCK_MASK?"暂无遮罩图，请传至「阅读遮罩」目录":"暂无壁纸图，请传至「锁屏壁纸」目录";
            s=pn_w_text_lines_ex(&u->font,&u->canvas,empty_msg,grid.x,grid_y+54,1184-grid.x,2,34,PN_UI_MUTED,false);
        }
        (void)pn_font_size(&u->font,saved_px);
        if(s==PN_OK){
            int orig=u->font.pixels;
            s=pn_font_size(&u->font,22);
            if(s==PN_OK)s=pn_w_text_ex(&u->font,&u->canvas,*u->message?u->message:line,grid.x+212,WUI_LAND_PAGER_Y+40,760-grid.x,PN_ALIGN_CENTER,5,false);
            pn_status_t r=pn_font_size(&u->font,orig);if(s==PN_OK)s=r;
        }
        if(s==PN_OK && images)s=sized_button_px(u,"上一页",24,grid.x,WUI_LAND_PAGER_Y,196,WUI_LAND_PAGER_H,u->page.index?0:PN_W_DISABLED);
        if(s==PN_OK && images)s=sized_button_px(u,"下一页",24,988,WUI_LAND_PAGER_Y,196,WUI_LAND_PAGER_H,u->page.more?0:PN_W_DISABLED);
    }else{
        bool custom=u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK,cover=custom && u->draft.transform.fit==PN_WALLPAPER_COVER;
        s=pn_w_header(&u->font,&u->canvas,"< 返回","预览",NULL);
        for(int y=0;y<PH;y++)for(int x=0;x<PW;x++)pn_frame_pixel(&u->canvas,WUI_LAND_PREV_X+x,WUI_LAND_PREV_Y+y,pn_frame_get(&u->small,x,y));
        pn_w_outline(&u->canvas,WUI_LAND_PREV_X-2,WUI_LAND_PREV_Y-2,PW+4,PH+4,2,PN_UI_INK);
        if(s==PN_OK)s=draw_apply(u);
        if(s==PN_OK && u->draft.mode==PN_LOCK_MASK)s=draw_mask_form(u);
        else if(custom && s==PN_OK){
            s=sized_button_px(u,u->draft.transform.fit==PN_WALLPAPER_COVER?"铺满裁切":"完整显示",26,WUI_LAND_CTL_X,WUI_LAND_PREV_Y,WUI_LAND_CTL_W,WUI_LAND_CTL_H,0u);
            if(s==PN_OK)s=sized_button_px(u,"旋转 90°",26,WUI_LAND_CTL_X+WUI_LAND_CTL_W+WUI_LAND_CTL_GAP,WUI_LAND_PREV_Y,WUI_LAND_CTL_W,WUI_LAND_CTL_H,0u);
            if(s==PN_OK && cover){
                s=sized_button_px(u,"裁切位置 -",26,WUI_LAND_CTL_X,WUI_LAND_PREV_Y+96,WUI_LAND_CTL_W,WUI_LAND_CTL_H,0u);
                if(s==PN_OK)s=sized_button_px(u,"裁切位置 +",26,WUI_LAND_CTL_X+WUI_LAND_CTL_W+WUI_LAND_CTL_GAP,WUI_LAND_PREV_Y+96,WUI_LAND_CTL_W,WUI_LAND_CTL_H,0u);
            }
            if(s==PN_OK && can_move_other(u,NULL,NULL,NULL)){
                s=sized_button_px(u,u->draft.mode==PN_LOCK_MASK?"移至「锁屏壁纸」目录":"移至「阅读遮罩」目录",26,WUI_LAND_CTL_X,LAND_MOVE_Y,2*WUI_LAND_CTL_W+WUI_LAND_CTL_GAP,WUI_LAND_CTL_H,0u);
            }
        }
        if(s==PN_OK){
            if(custom){char name[PN_CATALOG_NAME_MAX];strip_image_ext(u->draft.source,name,sizeof name);snprintf(line,sizeof line,"%s · %s",u->draft.mode==PN_LOCK_MASK?"遮罩":"壁纸",name);}
            else snprintf(line,sizeof line,"书签 · 自动使用当前书籍与本地数据");
            int orig=u->font.pixels;s=pn_font_size(&u->font,24);
            if(s==PN_OK)s=pn_w_text(&u->font,&u->canvas,line,WUI_LAND_PREV_X,WUI_LAND_PREV_Y+PH+44,PW,PN_ALIGN_LEFT);
            if(s==PN_OK){snprintf(line,sizeof line,"预览未保存：%s",mode_name(&u->draft));s=pn_w_text(&u->font,&u->canvas,*u->message?u->message:line,WUI_LAND_PREV_X,WUI_LAND_PREV_Y+PH+84,PW,PN_ALIGN_LEFT);}
            pn_status_t r=pn_font_size(&u->font,orig);if(s==PN_OK)s=r;
        }
    }
    return s;
}
static pn_status_t draw(ui_t *u,pn_wallpaper_screen_t screen){
    pn_frame_clear(&u->canvas,15);pn_status_t s=PN_OK;char line[PN_WALLPAPER_PATH_MAX+64];
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
    if(u->canvas.width==1216 && u->canvas.height==684){s=draw_landscape(u,screen);pn_w_font_scope_end(&scope);return s;}
    if(screen==PN_WUI_LIST){
        wui_layout_t lo=wui_layout(u->tabbed);
        s=pn_w_header(&u->font,&u->canvas,u->tabbed?"< 设置":"< 返回",u->tabbed?"锁屏与唤醒":"锁屏壁纸",NULL);
        if(s==PN_OK && u->tabbed){
            static const char *const tabs[2]={"锁屏与唤醒","壁纸与遮罩"};
            s=pn_w_tabs(&u->font,&u->canvas,tabs,2u,1u,PN_W_TABS_Y,PN_W_TABS_H);
        }
        const char *wall=u->rotation.flags&PN_WALLPAPER_ROTATE_WALL?"随机轮播":u->saved_known?mode_name(&u->saved):"系统默认";
        const char *mask=u->rotation.flags&PN_WALLPAPER_ROTATE_MASK?"随机轮播":u->saved_mask_known && u->saved_mask.mode==PN_LOCK_MASK?"已开启":"已关闭";
        snprintf(line,sizeof line,"壁纸：%s · 竖屏遮罩：%s",wall,mask);
        if(s==PN_OK && !u->tabbed)s=line_text(u,line,lo.summary_px,lo.summary_y,PN_ALIGN_LEFT);
        static const char *const names[3]={"壁纸","遮罩","书签"};
        int mode_idx=u->chosen==PN_LOCK_MASK?1:u->chosen==PN_LOCK_BOOKMARK?2:0;
        if(s==PN_OK){
            if(u->tabbed)s=pn_w_segments(&u->font,&u->canvas,names,NULL,3u,mode_idx,lo.mode_y,lo.mode_h);
            else for(int i=0;i<3 && s==PN_OK;i++)s=sized_button_px(u,names[i],lo.mode_px,32+i*212,lo.mode_y,196,lo.mode_h,i==mode_idx?PN_W_SELECTED:0u);
        }
        bool images=u->chosen!=PN_LOCK_BOOKMARK;
        bool rotating=rotating_images(u);
        const char *reset=u->chosen==PN_LOCK_MASK?(rotating?"清除备用遮罩":"关闭阅读遮罩"):(rotating?"重置备用壁纸":"重置为系统默认");
        if(s==PN_OK)s=sized_button_px(u,reset,lo.action_px,32,lo.action_y,images?300:620,lo.action_h,0u);
        if(s==PN_OK && images)s=sized_button_px(u,rotating?"随机轮播：开":"随机轮播：关",lo.action_px,352,lo.action_y,300,lo.action_h,rotating?PN_W_SELECTED:0u);
        const char *sec_title=u->chosen==PN_LOCK_MASK?(u->page.count?(u->thumb_next<u->page.count && u->thumb_next<IMAGE_ROWS?"选择阅读遮罩 · 预览准备中":"选择阅读遮罩"):"暂无遮罩图，请传至「阅读遮罩」目录"):(u->page.count?(u->thumb_next<u->page.count && u->thumb_next<IMAGE_ROWS?"选择锁屏壁纸 · 预览准备中":"选择锁屏壁纸"):"暂无壁纸图，请传至「锁屏壁纸」目录");
        if(rotating && s==PN_OK)s=draw_angles(u);
        if(rotating && !u->page.count && s==PN_OK)s=pn_w_callout(&u->font,&u->canvas,sec_title,lo.grid_y+16,110,3u);
        const char *bookmark_note=u->rotation.flags&PN_WALLPAPER_ROTATE_WALL?"壁纸轮播开启时，书签作为备用锁屏。":"书签自动使用本地阅读数据，无需选择图片。";
        if(s==PN_OK && !rotating){
            if(u->tabbed)s=pn_w_group(&u->font,&u->canvas,images?sec_title:"书签锁屏说明",lo.sec_y);
            else s=pn_w_section(&u->font,&u->canvas,images?sec_title:bookmark_note,lo.sec_y);
        }
        if(s==PN_OK && u->tabbed && !images){
            char bnote[192];
            snprintf(bnote,sizeof bnote,"%s 当前壁纸：%s · 阅读遮罩：%s。",bookmark_note,wall,mask);
            s=pn_w_callout(&u->font,&u->canvas,bnote,lo.grid_y,110,3u);
        }
        int saved_px=u->font.pixels;
        for(size_t i=0;images && i<u->page.count && i<IMAGE_ROWS && s==PN_OK;i++){
            int x=32+(int)(i%3)*212,y=lo.grid_y+(int)(i/3)*lo.grid_pitch;
            bool selected=(u->chosen==PN_LOCK_MASK && u->saved_mask_known && u->saved_mask.mode==PN_LOCK_MASK && !strcmp(u->saved_mask.source,u->page.items[i].path))
                || (u->chosen==PN_LOCK_CUSTOM && u->saved_known && u->saved.mode==PN_LOCK_CUSTOM && !strcmp(u->saved.source,u->page.items[i].path));
            pn_w_round_fill(&u->canvas,x+2,y+2,192,lo.card_h,14,PN_UI_SELECT);
            pn_w_round_fill(&u->canvas,x,y,196,lo.card_h,14,PN_UI_PAPER);
            pn_w_round_stroke(&u->canvas,x,y,196,lo.card_h,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
            if(u->thumb_valid[i]){
                pn_frame_t thumb={u->thumbs[i],TW,TH,TW/2};
                const int dw=132,dh=230,dx=x+(196-dw)/2,dy=y+12;
                for(int row=0;row<dh;row++)for(int col=0;col<dw;col++)pn_frame_pixel(&u->canvas,dx+col,dy+row,pn_frame_get(&thumb,col*TW/dw,row*TH/dh));
            }
            else pn_w_icon(&u->canvas,i>=u->thumb_next?PN_ICON_LOADING:PN_ICON_IMAGE,x+72,y+102,52,PN_UI_MUTED);
            if(selected){
                pn_w_dot(&u->canvas,(float)(x+176),(float)(y+20),13.0f,PN_UI_INK);
                pn_w_icon(&u->canvas,PN_ICON_CHECK,x+168,y+12,16,PN_UI_PAPER);
            }
            char label[PN_CATALOG_NAME_MAX];strip_image_ext(u->page.items[i].name,label,sizeof label);
            if(pn_font_size(&u->font,20)==PN_OK)s=pn_w_text_ex(&u->font,&u->canvas,label,x+8,y+lo.card_h-18,180,PN_ALIGN_CENTER,PN_UI_INK,selected);
        }
        (void)pn_font_size(&u->font,saved_px);
        if(s==PN_OK && u->tabbed && images){
            int orig=u->font.pixels;
            s=pn_font_size(&u->font,lo.summary_px);
            if(s==PN_OK)s=pn_w_text_ex(&u->font,&u->canvas,line,PN_UI_MARGIN,lo.summary_y,620,PN_ALIGN_CENTER,5,false);
            pn_status_t r=pn_font_size(&u->font,orig);if(s==PN_OK)s=r;
        }
        if(s==PN_OK && *u->message)s=line_text(u,u->message,21,lo.msg_y,PN_ALIGN_LEFT);
        if(s==PN_OK && images)s=sized_button_px(u,"上一页",26,32,lo.pager_y,196,lo.pager_h,u->page.index?0:PN_W_DISABLED);
        if(s==PN_OK && images)s=sized_button_px(u,"下一页",26,456,lo.pager_y,196,lo.pager_h,u->page.more?0:PN_W_DISABLED);
    }else{
        bool custom=u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK,cover=custom && u->draft.transform.fit==PN_WALLPAPER_COVER;
        s=pn_w_header(&u->font,&u->canvas,"< 返回","预览",NULL);
        for(int y=0;y<PH;y++)for(int x=0;x<PW;x++)pn_frame_pixel(&u->canvas,PX+x,PY+y,pn_frame_get(&u->small,x,y));
        pn_w_outline(&u->canvas,PX-2,PY-2,PW+4,PH+4,2,PN_UI_INK);
        if(s==PN_OK)s=draw_apply(u);
        if(s==PN_OK && u->draft.mode==PN_LOCK_MASK)s=draw_mask_form(u);
        else if(custom && s==PN_OK){s=sized_button(u,u->draft.transform.fit==PN_WALLPAPER_COVER?"铺满裁切":"完整显示",32,CONTROL_Y0,300,80,0u);
            if(s==PN_OK)s=sized_button(u,"旋转 90°",352,CONTROL_Y0,300,80,0u);
            if(s==PN_OK && cover){s=sized_button(u,"裁切位置 -",32,CONTROL_Y0+CONTROL_PITCH,300,80,0u);if(s==PN_OK)s=sized_button(u,"裁切位置 +",352,CONTROL_Y0+CONTROL_PITCH,300,80,0u);}}
        if(s==PN_OK){
            if(custom){char name[PN_CATALOG_NAME_MAX];strip_image_ext(u->draft.source,name,sizeof name);snprintf(line,sizeof line,"%s · %s",u->draft.mode==PN_LOCK_MASK?"遮罩":"壁纸",name);}
            else snprintf(line,sizeof line,"书签 · 自动使用当前书籍与本地数据");
            char summary[sizeof line+32];
            snprintf(summary,sizeof summary,"预览未保存 · %s",line);
            s=line_text(u,*u->message?u->message:summary,24,1010,PN_ALIGN_CENTER);
        }
        if(s==PN_OK && u->draft.mode!=PN_LOCK_MASK && can_move_other(u,NULL,NULL,NULL)){
            s=sized_button(u,u->draft.mode==PN_LOCK_MASK?"移至「锁屏壁纸」目录":"移至「阅读遮罩」目录",32,MOVE_BTN_Y,620,MOVE_BTN_H,0u);
        }
    }
    pn_w_font_scope_end(&scope);
    return s;
}
static pn_status_t show(pn_wallpaper_ui_t *ui,pn_wallpaper_present_fn present,void *ctx){
    ui_t *u=ui->impl;ui->presented=false;pn_status_t s=u->sample && ui->screen==PN_WUI_PREVIEW?PN_OK:draw(u,ui->screen);
    if(s==PN_OK)s=present(ctx,&u->canvas,ui->screen==PN_WUI_PREVIEW?PN_REFRESH_GC16:PN_REFRESH_GL16);
    if(s==PN_OK)ui->presented=true;
    return s;
}
// 先确认等待画面，再开始解码或保存；复用画布，不占用额外整屏内存。/ Confirm the busy frame before decoding or saving; reuse the canvas without another full frame.
static pn_status_t show_busy(pn_wallpaper_ui_t *ui,pn_wallpaper_present_fn present,void *ctx,const char *title){
    ui_t *u=ui->impl;u->busy=true;ui->presented=false;pn_frame_clear(&u->canvas,PN_UI_PAPER);
    pn_status_t s=pn_w_header(&u->font,&u->canvas,"","锁屏设置",NULL);
    if(s==PN_OK)s=pn_w_loading(&u->font,&u->canvas,title,u->sample?"预览本页首图，点按画面返回":"请稍候，完成后将自动返回",-1,-1);
    if(s==PN_OK)s=present(ctx,&u->canvas,PN_REFRESH_GL16);
    return s;
}
pn_status_t pn_wallpaper_ui_open_tabbed(pn_wallpaper_ui_t *ui,pn_pool_t *pool,pn_media_t *images_media,const char *directory,
    const pn_wallpaper_store_t *store,bool tabbed,pn_wallpaper_present_fn present,void *ctx,const char *cache_dir){
    if(!ui || !pool || !images_media || !directory || !*directory || !present)return PN_INVALID;
    if(ui->impl)return PN_BUSY;
    if(strlen(directory)>=PN_CATALOG_PATH_MAX)return PN_LIMIT;
    if(cache_dir && strlen(cache_dir)>=PN_WALLPAPER_PATH_MAX)return PN_LIMIT;
    ui_t *u=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *u);if(!u)return PN_NO_MEMORY;memset(u,0,sizeof *u);u->pool=pool;u->bookmark.battery=-1;u->images=images_media;u->tabbed=tabbed;strcpy(u->directory,directory);
    if(store){u->store=*store;u->has_store=true;u->has_mask_store=pn_wallpaper_mask_direction_store(store,pn_ui_landscape(),&u->mask_store)==PN_OK;}
    if(cache_dir)strcpy(u->cache_dir,cache_dir);
    u->canvas_px=pn_alloc_tagged(pool,PN_MEM_UI,PN_WALLPAPER_BYTES);u->bitmap_px=pn_alloc_tagged(pool,PN_MEM_UI,PN_WALLPAPER_BYTES);u->small_px=pn_alloc_tagged(pool,PN_MEM_UI,(size_t)PW/2*PH);
    pn_status_t status=u->canvas_px && u->bitmap_px && u->small_px?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK){(void)pn_frame_bind(&u->canvas,u->canvas_px,PN_WALLPAPER_BYTES,W,H);(void)pn_frame_bind(&u->bitmap,u->bitmap_px,PN_WALLPAPER_BYTES,W,H);(void)pn_frame_bind(&u->small,u->small_px,(size_t)PW/2*PH,PW,PH);
        pn_text_source_t builtin=pn_font_builtin_source();status=pn_font_open(&u->font,pool,&builtin,28);u->font.interface_text=true;}
    if(status!=PN_OK){pn_free(u->canvas_px);pn_free(u->bitmap_px);pn_free(u->small_px);pn_free(u);return status;}
    reload_saved(u);u->chosen=u->saved.mode==PN_LOCK_BOOKMARK?PN_LOCK_BOOKMARK:PN_LOCK_CUSTOM;
    if(load_page(u,"",false)!=PN_OK){memset(&u->page,0,sizeof u->page);}
    *ui=(pn_wallpaper_ui_t){.impl=u,.active=true,.screen=PN_WUI_LIST,.last=PN_EMPTY,.request=0};
    (void)show(ui,present,ctx);return PN_OK;
}
pn_status_t pn_wallpaper_ui_open_cached(pn_wallpaper_ui_t *ui,pn_pool_t *pool,pn_media_t *images_media,const char *directory,
    const pn_wallpaper_store_t *store,pn_wallpaper_present_fn present,void *ctx,const char *cache_dir){
    return pn_wallpaper_ui_open_tabbed(ui,pool,images_media,directory,store,false,present,ctx,cache_dir);
}
pn_status_t pn_wallpaper_ui_open(pn_wallpaper_ui_t *ui,pn_pool_t *pool,pn_media_t *images_media,const char *directory,const pn_wallpaper_store_t *store,pn_wallpaper_present_fn present,void *ctx){
    return pn_wallpaper_ui_open_cached(ui,pool,images_media,directory,store,present,ctx,NULL);
}
pn_status_t pn_wallpaper_ui_set_mask_dir(pn_wallpaper_ui_t *ui,const char *mask_dir,const char *mask_cache_dir){
    if(!ui || !ui->impl)return PN_INVALID;
    ui_t *u=ui->impl;
    if(mask_dir && strlen(mask_dir)>=sizeof u->mask_dir)return PN_LIMIT;
    if(mask_cache_dir && strlen(mask_cache_dir)>=sizeof u->mask_cache_dir)return PN_LIMIT;
    u->mask_dir[0]=0;u->mask_cache_dir[0]=0;
    if(mask_dir && *mask_dir)strcpy(u->mask_dir,mask_dir);
    if(mask_cache_dir && *mask_cache_dir)strcpy(u->mask_cache_dir,mask_cache_dir);
    if(u->chosen==PN_LOCK_MASK)(void)load_page(u,"",false);
    return PN_OK;
}
static pn_status_t apply(pn_wallpaper_ui_t *ui,bool for_mask){
    ui_t *u=ui->impl;
    if(!u->has_store || (for_mask && !u->has_mask_store)){snprintf(u->message,sizeof u->message,"内部壁纸分区不可用，锁屏未更改");return PN_UNSUPPORTED;}
    if((u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK || u->draft.cached_book) && !u->bitmap_valid){snprintf(u->message,sizeof u->message,"预览尚未生成，锁屏未更改");return PN_INVALID;}
    // 保存预览与缓存使用同一源代；改图后须重新预览，不能将旧像素标为新缓存。 / Save previews/caches from one source generation; changed files require a new preview so stale pixels never get a new cache key.
    pn_media_lease_t source_lease;bool source_held=false;pn_status_t status=PN_OK;
    if(u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK){
        status=pn_media_acquire(u->images,PN_MEDIA_READ,&source_lease);source_held=status==PN_OK;struct stat info;
        if(status==PN_OK && (stat(u->draft.source,&info) || (uint64_t)info.st_size!=u->prepared_size || (int64_t)info.st_mtime!=u->prepared_mtime))status=PN_STALE_MEDIA;
        if(status==PN_OK && for_mask){
            pn_book_id_t current;
            status=pn_identity_file_pooled(u->pool,u->images,&source_lease,u->draft.source,UINT64_MAX,&current);
            if(status==PN_OK && memcmp(current.sha256,u->prepared_mask_identity.sha256,sizeof current.sha256))status=PN_STALE_MEDIA;
        }
    }
    pn_media_lease_t lease;pn_lock_selection_t record=u->draft;bool cache_failed=false;
    const pn_wallpaper_store_t *target=for_mask?&u->mask_store:&u->store;
    if(status==PN_OK)status=pn_media_acquire(target->media,PN_MEDIA_WRITE,&lease);
    if(status==PN_OK){
        if(!for_mask)status=pn_wallpaper_preserve_legacy_mask(&u->store,&lease);
        if(status==PN_OK)status=pn_wallpaper_save(target,&lease,&record,(!for_mask && (u->draft.mode==PN_LOCK_CUSTOM || u->draft.cached_book))?&u->bitmap:NULL);
        if(status==PN_OK && for_mask && record.mode==PN_LOCK_MASK)cache_failed=pn_wallpaper_mask_cache_save(&u->store,&lease,&record,&u->prepared_mask_identity,&u->bitmap,&u->alpha)!=PN_OK;
        (void)pn_media_release(target->media,&lease);
        reload_saved(u);}
    if(source_held)(void)pn_media_release(u->images,&source_lease);
    if(status==PN_OK){ui->screen=PN_WUI_LIST;
        bool rotating=(u->rotation.flags&(for_mask?PN_WALLPAPER_ROTATE_MASK:PN_WALLPAPER_ROTATE_WALL))!=0;
        if(for_mask && record.mode==PN_LOCK_DEFAULT)snprintf(u->message,sizeof u->message,rotating?"已清除备用遮罩":"已关闭阅读遮罩（壁纸保留）");
        else if(rotating)snprintf(u->message,sizeof u->message,"已设为备用：%s",mode_name(&record));
        else snprintf(u->message,sizeof u->message,cache_failed?"已应用：%s（缓存稍后重试）":"已应用：%s",mode_name(&record));}
    else snprintf(u->message,sizeof u->message,"应用失败（%d），保留原锁屏",(int)status);
    return status;
}
static void begin_preview(ui_t *u,pn_lock_selection_t draft){u->bitmap_valid=false;u->draft=draft;u->message[0]=0;}
pn_status_t pn_wallpaper_ui_event(pn_wallpaper_ui_t *ui,int command,pn_wallpaper_present_fn present,void *ctx){
    if(!ui || !ui->impl || !ui->active || !present)return PN_INVALID;
    ui_t *u=ui->impl;if(u->busy)return PN_BUSY;pn_status_t status=PN_OK;bool rebuild=false;
    if(ui->screen==PN_WUI_PREVIEW && u->sample){
        u->sample=false;u->bitmap_valid=false;ui->screen=PN_WUI_LIST;
        return show(ui,present,ctx);
    }
    pn_lock_selection_t old_draft=u->draft;bool old_bitmap_valid=u->bitmap_valid;pn_lock_mode_t old_chosen=u->chosen;
    if(ui->screen==PN_WUI_LIST){
        u->message[0]=0;
        u->sample=command==PN_WUI_SAMPLE && rotating_images(u) && u->page.count;
        if(u->sample)command=PN_WUI_ROW;
        if(command==PN_WUI_BACK){ui->request=0;ui->active=false;return PN_OK;}
        if(command==PN_WUI_TAB_WALLPAPER && u->tabbed)return PN_OK;
        if(command==PN_WUI_TAB_LOCK && u->tabbed){thumbnail_close(u);ui->request=PN_WUI_TAB_LOCK;ui->active=false;return PN_OK;}
        else if(command==PN_WUI_DEFAULT){bool clearing_mask=u->chosen==PN_LOCK_MASK;thumbnail_close(u);begin_preview(u,(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT});status=show_busy(ui,present,ctx,clearing_mask?"正在关闭阅读遮罩":"正在应用锁屏");if(status==PN_OK)status=apply(ui,clearing_mask);ui->last=status;if(status==PN_OK && !clearing_mask)u->chosen=PN_LOCK_CUSTOM;}
        else if((command==PN_WUI_ROTATION && u->chosen!=PN_LOCK_BOOKMARK) ||
                (rotating_images(u) && command>=PN_WUI_ANGLE && command<PN_WUI_ANGLE+4)){
            int angle=command==PN_WUI_ROTATION?-1:command-PN_WUI_ANGLE;
            thumbnail_close(u);
            status=u->has_store?pn_wallpaper_rotation_change(&u->store,rotation_flag(u),W==1216,angle,&u->rotation):PN_UNSUPPORTED;
            if(status!=PN_OK)snprintf(u->message,sizeof u->message,"轮播设置保存失败，请重试");
            ui->last=status;
        }
        else if(command==PN_WUI_WALLPAPER || command==PN_WUI_MASK){
            pn_lock_mode_t next_mode=command==PN_WUI_MASK?PN_LOCK_MASK:PN_LOCK_CUSTOM;
            bool switched=u->chosen!=next_mode && *u->mask_dir!=0;
            u->chosen=next_mode;
            if(switched)(void)load_page(u,"",false);
        }
        else if(command==PN_WUI_BOOKMARK){u->chosen=PN_LOCK_BOOKMARK;thumbnail_close(u);begin_preview(u,(pn_lock_selection_t){.mode=PN_LOCK_BOOKMARK,.hint=false});rebuild=true;}
        else if(u->chosen!=PN_LOCK_BOOKMARK && command>=PN_WUI_ROW && command<PN_WUI_ROW+(int)u->page.count && command<PN_WUI_ROW+IMAGE_ROWS){thumbnail_close(u);const pn_catalog_item_t *item=&u->page.items[command-PN_WUI_ROW];
            if(strlen(item->path)>=PN_WALLPAPER_PATH_MAX)return PN_LIMIT;
            pn_lock_selection_t d={.mode=u->chosen==PN_LOCK_MASK?PN_LOCK_MASK:PN_LOCK_CUSTOM,.hint=false,.transform={PN_WALLPAPER_CONTAIN,0,0},.source_size=item->size};strcpy(d.source,item->path);
            struct stat info;if(stat(item->path,&info)==0)d.source_mtime=(int64_t)info.st_mtime;
            if(u->sample)d.transform.rotation=pn_wallpaper_rotation_angle(u->rotation,W==1216,d.mode==PN_LOCK_MASK);
            else if(d.mode==PN_LOCK_MASK && u->saved_mask_known && u->saved_mask.mode==PN_LOCK_MASK && !strcmp(u->saved_mask.source,d.source)){d.transform=u->saved_mask.transform;}
            else if(d.mode==PN_LOCK_CUSTOM && u->saved_known && u->saved.mode==PN_LOCK_CUSTOM && !strcmp(u->saved.source,d.source)){d.transform=u->saved.transform;}
            begin_preview(u,d);rebuild=true;}
        else if((command==PN_WUI_NEXT || command==PN_WUI_PREVIOUS) && u->page.count){char cursor[PN_CATALOG_NAME_MAX];strcpy(cursor,u->page.items[command==PN_WUI_NEXT?u->page.count-1:0].name);
            if(command==PN_WUI_PREVIOUS || u->page.more)status=load_page(u,cursor,command==PN_WUI_PREVIOUS);}
        else return PN_EMPTY;
    }else{
        bool custom=u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK,cover=custom && u->draft.transform.fit==PN_WALLPAPER_COVER;
        if(command==PN_WUI_CANCEL){ui->screen=PN_WUI_LIST;u->message[0]=0;}
        else if(command==PN_WUI_APPLY){status=show_busy(ui,present,ctx,"正在应用锁屏");if(status==PN_OK)status=apply(ui,u->draft.mode==PN_LOCK_MASK);ui->last=status;}
        else if(command==PN_WUI_FIT && custom){u->draft.transform.fit=cover?PN_WALLPAPER_CONTAIN:PN_WALLPAPER_COVER;u->draft.transform.shift=0;rebuild=true;}
        else if(command==PN_WUI_ROTATE && u->draft.mode==PN_LOCK_CUSTOM){u->draft.transform.rotation=(uint8_t)((u->draft.transform.rotation+1)&3);rebuild=true;}
        else if(u->draft.mode==PN_LOCK_MASK && command>=PN_WUI_ANGLE && command<PN_WUI_ANGLE+4){
            uint8_t angle=(uint8_t)(command-PN_WUI_ANGLE);
            if(u->draft.transform.rotation==angle)return PN_OK;
            u->draft.transform.rotation=angle;u->draft.transform.shift=0;rebuild=true;
        }
        else if(u->draft.mode==PN_LOCK_MASK && (command==PN_WUI_CONTAIN || command==PN_WUI_COVER)){
            pn_wallpaper_fit_t fit=command==PN_WUI_COVER?PN_WALLPAPER_COVER:PN_WALLPAPER_CONTAIN;
            if(u->draft.transform.fit==fit)return PN_OK;
            u->draft.transform.fit=fit;u->draft.transform.shift=0;rebuild=true;
        }
        else if(u->draft.mode==PN_LOCK_MASK && command==PN_WUI_CENTER && cover){
            if(!u->draft.transform.shift)return PN_OK;
            u->draft.transform.shift=0;rebuild=true;
        }
        else if((command==PN_WUI_LEFT || command==PN_WUI_RIGHT) && cover){int shift=u->draft.transform.shift+(command==PN_WUI_LEFT?-1:1);
            if(shift<-PN_WALLPAPER_SHIFT_MAX || shift>PN_WALLPAPER_SHIFT_MAX)return PN_EMPTY;
            u->draft.transform.shift=(int8_t)shift;rebuild=true;}
        else if(command==PN_WUI_MOVE_OTHER){
            const char *src_dir=NULL,*dst_dir=NULL,*leaf=NULL;
            if(!can_move_other(u,&src_dir,&dst_dir,&leaf))return PN_EMPTY;
            bool to_mask=(u->draft.mode==PN_LOCK_CUSTOM);
            char dst[PN_WALLPAPER_PATH_MAX];
            int n=snprintf(dst,sizeof dst,"%s/%s",dst_dir,leaf);
            if(n<=0 || (size_t)n>=sizeof dst){snprintf(u->message,sizeof u->message,"目标路径过长，未移动");status=PN_LIMIT;}
            else{
                thumbnail_close(u);
                status=show_busy(ui,present,ctx,to_mask?"正在移至阅读遮罩目录":"正在移至锁屏壁纸目录");
                if(status==PN_OK){
                    pn_media_lease_t lease={0};bool exists=false;
                    status=pn_media_acquire(u->images,PN_MEDIA_WRITE,&lease);
                    if(status==PN_OK){
                        struct stat st;
                        if(stat(dst_dir,&st)!=0)(void)mkdir(dst_dir,0755);
                        if(stat(dst,&st)==0){exists=true;status=PN_BUSY;}
                        else if(rename(u->draft.source,dst)!=0)status=PN_IO;
                        (void)pn_media_release(u->images,&lease);
                    }
                    if(status==PN_OK){
                        pn_status_t update=PN_OK;
                        if(u->has_store){
                            pn_media_lease_t wl;
                            update=pn_media_acquire(u->store.media,PN_MEDIA_WRITE,&wl);
                            if(update==PN_OK){
                                update=pn_wallpaper_mask_relocate(&u->store,&wl,u->draft.source,dst);
                                (void)pn_media_release(u->store.media,&wl);
                            }
                        }
                        reload_saved(u);
                        u->bitmap_valid=false;ui->screen=PN_WUI_LIST;
                        if(load_page(u,"",false)!=PN_OK)memset(&u->page,0,sizeof u->page);
                        snprintf(u->message,sizeof u->message,update!=PN_OK?"图片已移动，请重新选择遮罩":to_mask?"已移至「阅读遮罩」目录":"已移至「锁屏壁纸」目录");
                    }else{
                        snprintf(u->message,sizeof u->message,exists?"目标目录已有同名图片，未移动":status==PN_BUSY?"存储卡正忙，请稍后重试":"移动失败，原图已保留");
                    }
                }
            }
        }
        else return PN_EMPTY;
    }
    if(rebuild){status=show_busy(ui,present,ctx,u->sample?"正在生成轮播预览":"正在生成预览");
        // 提示未确认时恢复草稿，不能把旧像素与新裁切参数提交。/ Restore drafts after an unconfirmed notice; never commit old pixels with new crop parameters.
        if(status!=PN_OK){u->draft=old_draft;u->bitmap_valid=old_bitmap_valid;u->chosen=old_chosen;u->busy=false;snprintf(u->message,sizeof u->message,"显示未完成，请重试");(void)show(ui,present,ctx);return status;}
        status=build_preview(u);
        if(status==PN_OK){ui->screen=PN_WUI_PREVIEW;}
        else{ui->screen=PN_WUI_LIST;snprintf(u->message,sizeof u->message,status==PN_NO_MEMORY?"图片过大，内存不足":status==PN_UNSUPPORTED?"不是可用的JPEG/PNG":"图片无法读取（%d）",(int)status);}}
    u->busy=false;pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
}
bool pn_wallpaper_ui_pending(const pn_wallpaper_ui_t *ui){
    const ui_t *u=ui?ui->impl:NULL;
    return u && ui->active && ui->screen==PN_WUI_LIST && u->chosen!=PN_LOCK_BOOKMARK && u->thumb_next<u->page.count && u->thumb_next<IMAGE_ROWS;
}
pn_status_t pn_wallpaper_ui_tick(pn_wallpaper_ui_t *ui,pn_wallpaper_present_fn present,void *ctx){
    if(!ui || !ui->impl || !present)return PN_INVALID;
    ui_t *u=ui->impl;size_t count=u->page.count<IMAGE_ROWS?u->page.count:IMAGE_ROWS;
    if(!pn_wallpaper_ui_pending(ui))return PN_EMPTY;
    pn_status_t status=PN_OK;
    if(!u->thumb_job.impl){
        // 解码工作区最多2MiB，保留前台余量；超限仅该缩略图退回图标。/ Cap decoder scratch at 2 MiB and retain foreground headroom; an oversized thumbnail falls back to an icon.
        size_t free_bytes=u->pool->limit>u->pool->used?u->pool->limit-u->pool->used:0;
        size_t budget=free_bytes>RESERVE?free_bytes-RESERVE:1;if(budget>2u*1024u*1024u)budget=2u*1024u*1024u;
        (void)pn_pool_init(&u->thumb_pool,budget,thumbnail_alloc,thumbnail_free,u->pool);
        status=pn_media_acquire(u->images,PN_MEDIA_READ,&u->thumb_lease);u->thumb_held=status==PN_OK;
        const char *path=u->page.items[u->thumb_next].path;
        if(status==PN_OK && stat(path,&u->thumb_stat))status=PN_IO;
        if(status==PN_OK)status=pn_text_file_open(&u->thumb_file,u->images,&u->thumb_lease,path,&u->thumb_source);
        pn_image_input_t input={u,thumbnail_read};pn_image_info_t info;u->thumb_offset=0;
        if(status==PN_OK)status=pn_image_probe(&u->thumb_pool,&input,&info);
        if(status==PN_OK){
            (void)pn_frame_bind(&u->thumb_frame,u->thumbs[u->thumb_next],THUMB_BYTES,TW,TH);pn_frame_clear(&u->thumb_frame,15);
            int w=TW,h=TH;if((uint64_t)info.width*TH>(uint64_t)info.height*TW)h=(int)((uint64_t)info.height*TW/info.width);else w=(int)((uint64_t)info.width*TH/info.height);
            if(w<1)w=1;
            if(h<1)h=1;
            u->thumb_offset=0;status=pn_image_job_begin(&u->thumb_job,&u->thumb_pool,&input,&u->thumb_frame,(pn_image_rect_t){(TW-w)/2,(TH-h)/2,w,h});
            if(status==PN_OK)return PN_BUSY;
        }
    }else{pn_image_info_t info;status=pn_image_job_step(&u->thumb_job,&info);if(status==PN_BUSY)return PN_BUSY;
        struct stat after;if(status==PN_OK && (stat(u->page.items[u->thumb_next].path,&after) || after.st_size!=u->thumb_stat.st_size || after.st_mtime!=u->thumb_stat.st_mtime))status=PN_STALE_MEDIA;}
    // 输入取消不是图片无效，关闭暂定解码并保留本槽，下一轮空闲重试。/ Input cancellation is not an invalid image: discard provisional decoding, retain this slot and retry while idle.
    if(status==PN_CANCELLED){thumbnail_close(u);return PN_BUSY;}
    u->thumb_valid[u->thumb_next]=status==PN_OK;thumbnail_close(u);
    const char *cache=active_cache(u);
    if(status==PN_OK && *cache)(void)pn_wallpaper_thumbnail_save(u->images,cache,u->page.items[u->thumb_next].path,&u->thumb_frame);
    u->thumb_next++;while(u->thumb_next<count && u->thumb_valid[u->thumb_next])u->thumb_next++;
    if(u->thumb_next==count)return show(ui,present,ctx);
    if(u->thumb_next==1 && status==PN_OK){pn_status_t shown=show(ui,present,ctx);if(shown!=PN_OK)return shown;}
    return PN_BUSY;
}
pn_status_t pn_wallpaper_ui_present(pn_wallpaper_ui_t *ui,pn_wallpaper_present_fn present,void *ctx){if(!ui || !ui->impl || !present)return PN_INVALID;return show(ui,present,ctx);}
int pn_wallpaper_ui_hit(const pn_wallpaper_ui_t *ui,int x,int y){
    int uw=W,uh=H;
    if(!ui || !ui->impl || ((const ui_t *)ui->impl)->busy || x<0 || x>=uw || y<0 || y>=uh)return -1;
    const ui_t *u=ui->impl;
    if(ui->screen==PN_WUI_PREVIEW && u->sample)return PN_WUI_CANCEL;
    if(ui->screen==PN_WUI_LIST && rotating_images(u)){
        angle_row_t row=angle_row(u);
        if(y>=row.y && y<row.y+row.h && x>=row.x){
            int col=(x-row.x)/row.pitch;
            if((x-row.x)%row.pitch>=row.pitch-10)return -1;
            return col<4?PN_WUI_ANGLE+col:col==4 && u->page.count?PN_WUI_SAMPLE:-1;
        }
    }
    int header=pn_w_settings_header_hit(x,y,false);
    if(ui->screen==PN_WUI_PREVIEW){
        int top=uw==1216?LAND_APPLY_Y:PORT_APPLY_Y;
        if(y>=top && y<top+APPLY_H && x>=(uw==1216?WUI_LAND_CTL_X:32) && x<uw-32)return PN_WUI_APPLY;
    }
    if(uw==1216 && uh==684){
        if(ui->screen==PN_WUI_LIST){
            wall_grid_t grid=wall_grid(u->tabbed);
            if(!u->tabbed && header==1)return PN_WUI_BACK;
            if(u->tabbed){
                int tab=pn_w_sidebar_hit(2,0,x,y);
                if(tab==PN_W_SIDE_BACK)return PN_WUI_BACK;
                if(tab==0)return PN_WUI_TAB_LOCK;
                if(tab==1)return PN_WUI_TAB_WALLPAPER;
            }
            int bar_y=wui_land_bar_y(u->tabbed),grid_y=wui_land_grid_y(u->tabbed),card_h=wui_land_card_h(u->tabbed);
            if(rotating_images(u)){card_h-=bar_y+132-grid_y;grid_y=bar_y+132;}
            if(y>=bar_y && y<bar_y+WUI_LAND_BAR_H){
                for(int i=0;i<3;i++){
                    int mx=grid.x+i*(grid.mode+WUI_LAND_MODE_GAP);
                    if(x>=mx && x<mx+grid.mode)return i==0?PN_WUI_WALLPAPER:i==1?PN_WUI_MASK:PN_WUI_BOOKMARK;
                }
                if(u->chosen==PN_LOCK_BOOKMARK){if(x>=grid.action && x<1184)return PN_WUI_DEFAULT;}
                else{
                    if(x>=grid.action && x<grid.action+grid.button)return PN_WUI_DEFAULT;
                    if(x>=grid.action+grid.button+WUI_LAND_ACT_GAP && x<1184)return PN_WUI_ROTATION;
                }
            }
            if(u->chosen!=PN_LOCK_BOOKMARK && y>=grid_y && y<grid_y+card_h && x>=grid.x && x<1184){
                int pitch=grid.card+WUI_LAND_CARD_GAP,col=(x-grid.x)/pitch;
                if(col>=0 && col<IMAGE_ROWS && (x-grid.x)%pitch<grid.card && col<(int)u->page.count)return PN_WUI_ROW+col;
            }
            if(u->chosen!=PN_LOCK_BOOKMARK && y>=WUI_LAND_PAGER_Y && y<WUI_LAND_PAGER_Y+WUI_LAND_PAGER_H){
                if(u->page.index && x>=grid.x && x<grid.x+196)return PN_WUI_PREVIOUS;
                if(u->page.more && x>=988 && x<1184)return PN_WUI_NEXT;
            }
            return -1;
        }
        if(header==1)return PN_WUI_CANCEL;
        if(u->draft.mode==PN_LOCK_MASK)return mask_form_hit(u,x,y);
        bool custom=u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK,cover=custom && u->draft.transform.fit==PN_WALLPAPER_COVER;
        if(custom && x>=WUI_LAND_CTL_X && x<1184){
            int x2=WUI_LAND_CTL_X+WUI_LAND_CTL_W+WUI_LAND_CTL_GAP;
            if(y>=WUI_LAND_PREV_Y && y<WUI_LAND_PREV_Y+WUI_LAND_CTL_H)return x<WUI_LAND_CTL_X+WUI_LAND_CTL_W?PN_WUI_FIT:x>=x2?PN_WUI_ROTATE:-1;
            if(cover && y>=WUI_LAND_PREV_Y+96 && y<WUI_LAND_PREV_Y+96+WUI_LAND_CTL_H)return x<WUI_LAND_CTL_X+WUI_LAND_CTL_W?PN_WUI_LEFT:x>=x2?PN_WUI_RIGHT:-1;
            if(can_move_other(u,NULL,NULL,NULL) && y>=LAND_MOVE_Y && y<LAND_MOVE_Y+WUI_LAND_CTL_H)return PN_WUI_MOVE_OTHER;
        }
        return -1;
    }
    if(ui->screen==PN_WUI_LIST){
        wui_layout_t lo=wui_layout(u->tabbed);
        if(header==1)return PN_WUI_BACK;
        if(u->tabbed){
            int tab=pn_w_tabs_hit(2u,PN_W_TABS_Y,PN_W_TABS_H,x,y);
            if(tab==0)return PN_WUI_TAB_LOCK;
            if(tab==1)return PN_WUI_TAB_WALLPAPER;
        }
        if(x<32 || x>=652)return -1;
        if(u->tabbed){
            int m=pn_w_segments_hit(3u,lo.mode_y,lo.mode_h,x,y);
            if(m>=0)return m==0?PN_WUI_WALLPAPER:m==1?PN_WUI_MASK:PN_WUI_BOOKMARK;
        }else if(y>=lo.mode_y && y<lo.mode_y+lo.mode_h){
            int column=(x-32)/212;if((x-32)%212>=196)return -1;
            return column==0?PN_WUI_WALLPAPER:column==1?PN_WUI_MASK:PN_WUI_BOOKMARK;
        }
        if(y>=lo.action_y && y<lo.action_y+lo.action_h){
            if(u->chosen==PN_LOCK_BOOKMARK || x<332)return PN_WUI_DEFAULT;
            if(x>=352)return PN_WUI_ROTATION;
        }
        if(u->chosen==PN_LOCK_BOOKMARK)return -1;
        if(y>=lo.grid_y && y<lo.grid_y+2*lo.grid_pitch){int column=(x-32)/212,row=(y-lo.grid_y)/lo.grid_pitch,index=row*3+column;
            if((x-32)%212>=196 || (y-lo.grid_y)%lo.grid_pitch>=lo.card_h)return -1;
            return index<(int)u->page.count?PN_WUI_ROW+index:-1;}
        if(y>=lo.pager_y && y<lo.pager_y+lo.pager_h)return x<228 && u->page.index?PN_WUI_PREVIOUS:x>=456 && u->page.more?PN_WUI_NEXT:-1;
        return -1;
    }
    if(header==1)return PN_WUI_CANCEL;
    if(u->draft.mode==PN_LOCK_MASK)return mask_form_hit(u,x,y);
    if(x<32 || x>=652)return -1;
    bool custom=u->draft.mode==PN_LOCK_CUSTOM || u->draft.mode==PN_LOCK_MASK,cover=custom && u->draft.transform.fit==PN_WALLPAPER_COVER;
    if(custom){
        if(y>=CONTROL_Y0 && y<CONTROL_Y0+80)return x<332?PN_WUI_FIT:x>=352?PN_WUI_ROTATE:-1;
        if(cover){if(y>=CONTROL_Y0+CONTROL_PITCH && y<CONTROL_Y0+CONTROL_PITCH+80)return x<332?PN_WUI_LEFT:x>=352?PN_WUI_RIGHT:-1;}
        if(can_move_other(u,NULL,NULL,NULL) && y>=MOVE_BTN_Y && y<MOVE_BTN_Y+MOVE_BTN_H)return PN_WUI_MOVE_OTHER;
    }
    return -1;
}
bool pn_wallpaper_ui_current(const pn_wallpaper_ui_t *ui,pn_lock_selection_t *out){if(!ui || !ui->impl || !out)return false;const ui_t *u=ui->impl;if(!u->saved_known)return false;*out=u->saved;return true;}
bool pn_wallpaper_ui_mask(const pn_wallpaper_ui_t *ui,pn_lock_selection_t *out){if(!ui || !ui->impl || !out)return false;const ui_t *u=ui->impl;if(!u->saved_mask_known)return false;*out=u->saved_mask;return true;}
void pn_wallpaper_ui_close(pn_wallpaper_ui_t *ui){
    if(!ui || !ui->impl)return;
    ui_t *u=ui->impl;thumbnail_close(u);pn_font_close(&u->font);pn_free(u->canvas_px);pn_free(u->bitmap_px);pn_free(u->small_px);pn_free(u->alpha_px);pn_free(u);
    *ui=(pn_wallpaper_ui_t){0};
}

void pn_wallpaper_ui_set_bookmark(pn_wallpaper_ui_t *ui,const pn_bookmark_lock_t *snapshot){if(ui && ui->impl && snapshot)((ui_t *)ui->impl)->bookmark=*snapshot;}
