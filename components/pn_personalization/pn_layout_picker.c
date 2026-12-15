/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_layout_picker.h"
#include "pn_landscape_prefs.h"
#include "pn_orientation.h"
#include "pn_widgets.h"
#include "pn_style_fonts.h"
#include "pn_paper.h"
#include <stdio.h>
#include <string.h>

enum {
    LIST_X = 32,
    LIST_Y = 196,
    SLOT_COLS = 2,
    SLOT_ROWS = (PN_LAYOUT_SLOTS + SLOT_COLS - 1) / SLOT_COLS,
    SLOT_W = 302,
    SLOT_H = 84,
    SLOT_COL_PITCH = 318, ///< 302 + 16px 列距 / 302 px cell + 16 px column gap
    SLOT_ROW_PITCH = 96,  ///< 84 + 12px 行距 / 84 px cell + 12 px row gap
    NOTICE_Y = 1028,
    FOOT = 1076,
    KB = 716,
    EDIT_BUTTON = 578,
    /* 横屏 4×4 共享 16 槽布局 / Landscape 4x4 shared 16-slot grid */
    L_LIST_Y = 172,
    L_SLOT_COLS = 4,
    L_SLOT_ROWS = 4,
    L_SLOT_W = 276,
    L_SLOT_H = 78,
    L_SLOT_COL_PITCH = 292,
    L_SLOT_ROW_PITCH = 88,
    L_NOTICE_Y = 552,
    L_FOOT = 578
};
static const char *tag_prefix(uint8_t tag){
    return tag==PN_LAYOUT_TAG_LAND_DUAL?"[横双] ":tag==PN_LAYOUT_TAG_LAND_SINGLE?"[横单] ":"[竖] ";
}
/// 槽位格同源几何坐标（绘制与命中复用）。/ Shared slot-cell rectangle for drawing and hit testing.
static void slot_rect(unsigned index,int *x,int *y,int *w,int *h){
    if(pn_ui_landscape()){
        *x=LIST_X+(int)(index%L_SLOT_COLS)*L_SLOT_COL_PITCH;
        *y=L_LIST_Y+(int)(index/L_SLOT_COLS)*L_SLOT_ROW_PITCH;
        *w=L_SLOT_W;*h=L_SLOT_H;
        return;
    }
    *x=LIST_X+(int)(index%SLOT_COLS)*SLOT_COL_PITCH;
    *y=LIST_Y+(int)(index/SLOT_COLS)*SLOT_ROW_PITCH;
    *w=SLOT_W;*h=SLOT_H;
}
static pn_status_t verify_assets(const pn_layout_profile_t *v,pn_pool_t *pool,pn_media_t *assets,pn_media_t *state,const char *root){
    const pn_style_t *s=&v->style;
    bool special=pn_style_font_selected(&s->chapter_font) || ((s->quote_flags&PN_STYLE_QUOTE_ENABLED) && pn_style_font_selected(&s->quote_font));
    if(!special && s->background!=PN_READING_BACKGROUND_EXTERNAL && v->fonts.primary.kind==PN_FONT_RESIDENT && v->fonts.fallback.kind==PN_FONT_RESIDENT)return PN_OK;
    if(!assets)return PN_STALE_MEDIA;
    pn_media_lease_t lease;pn_status_t st=pn_media_acquire(assets,PN_MEDIA_READ,&lease);if(st!=PN_OK)return st;
    st=pn_font_reference_verify_pooled(pool,&v->fonts.primary,assets,&lease);
    if(st==PN_OK)st=pn_font_reference_verify_pooled(pool,&v->fonts.fallback,assets,&lease);
    if(st==PN_OK && special){
        pn_media_lease_t guard;st=pn_media_acquire(state,PN_MEDIA_READ,&guard);
        if(st==PN_OK){
            pn_style_fonts_t faces={0};st=pn_style_fonts_prepare(&faces,s,pool,assets,&lease,state,&guard,root);
            if(st==PN_OK && ((pn_style_font_selected(&s->chapter_font) && !faces.assets[0].impl) ||
               ((s->quote_flags&PN_STYLE_QUOTE_ENABLED) && pn_style_font_selected(&s->quote_font) && !faces.assets[1].impl)))st=PN_STALE_JOB;
            pn_style_fonts_close(&faces);(void)pn_media_release(state,&guard);
        }
    }
    if(st==PN_OK && s->background==PN_READING_BACKGROUND_EXTERNAL){
        pn_paper_t paper={0};st=pn_paper_open(&paper,pool,assets,&lease,s);pn_paper_close(&paper);
    }
    (void)pn_media_release(assets,&lease);return st;
}
pn_status_t pn_layout_picker_event(pn_layout_picker_t *p,int cmd,pn_pool_t *pool,pn_media_t *state,const char *root,pn_media_t *assets,const pn_book_id_t *book,pn_layout_capture_fn capture,void *ctx,bool *installed){
    *installed=false;
    if(cmd==PN_LPICK_OPEN){
        *p=(pn_layout_picker_t){.active=true};
        for(unsigned i=0;i<PN_LAYOUT_SLOTS;i++){
            uint8_t tag=PN_LAYOUT_TAG_PORTRAIT;
            pn_status_t s=pn_layout_slot_info(state,root,i,p->names[i],&tag);
            if(s!=PN_OK && s!=PN_EMPTY){p->notice="无法读取方案，请返回后重试";return s;}
            if(s==PN_OK)p->tags[i]=tag;
        }
        p->ready=true;return PN_OK;
    }
    if(!p->active)return PN_EMPTY;
    if(cmd==PN_LPICK_BACK){
        if(p->editing)p->editing=false;else p->active=false;
        p->notice=NULL;return PN_OK;
    }
    if(!p->ready)return PN_EMPTY;
    char *name=p->names[p->slot];p->notice=NULL;
    if(p->editing){
        if(cmd==PN_LPICK_CLEAR){p->edit[0]=0;pn_keyboard_apply(&p->kb,PN_KB_IME_CLEAR,p->edit,sizeof p->edit,sizeof p->edit-1);return PN_OK;}
        if(cmd>=PN_LPICK_KEY-64 && cmd<=PN_LPICK_KEY+126){
            (void)pn_keyboard_apply(&p->kb,cmd-PN_LPICK_KEY,p->edit,sizeof p->edit,sizeof p->edit-1);return PN_OK;
        }
        if(cmd!=PN_LPICK_CONFIRM)return PN_EMPTY;
        pn_keyboard_flush(&p->kb,p->edit,sizeof p->edit,sizeof p->edit-1);
        if(!*p->edit || strspn(p->edit," ")==strlen(p->edit)){p->notice="请输入方案名";return PN_OK;}
    }else{
        if(cmd>=PN_LPICK_SLOT && cmd<PN_LPICK_SLOT+PN_LAYOUT_SLOTS){p->slot=(unsigned)(cmd-PN_LPICK_SLOT);return PN_OK;}
        if(cmd==PN_LPICK_SAVE || (cmd==PN_LPICK_RENAME && *name)){
            p->editing=true;p->renaming=cmd==PN_LPICK_RENAME;
            if(*name)strcpy(p->edit,name);else snprintf(p->edit,sizeof p->edit,"排版%u",p->slot+1);
            pn_keyboard_reset(&p->kb);pn_keyboard_set_ime(&p->kb,true,true);return PN_OK;
        }
        if(cmd!=PN_LPICK_LOAD || !*name)return PN_EMPTY;
    }
    pn_status_t s;
    if(p->editing && p->renaming)s=pn_layout_rename(state,root,p->slot,p->edit);
    else{
        pn_layout_profile_t *v=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *v);
        if(!v){p->notice="内存不足，请重试";return PN_NO_MEMORY;}
        *v=(pn_layout_profile_t){0};
        if(p->editing){
            s=capture(ctx,v);
            if(s==PN_OK){
                v->orient_tag=(uint8_t)pn_layout_current_tag();
                s=pn_layout_save(state,root,pool,p->slot,p->edit,v);
                if(s==PN_OK)p->tags[p->slot]=v->orient_tag;
            }
        }else{
            s=pn_layout_load(state,root,pool,p->slot,v);
            if(s==PN_OK){
                s=verify_assets(v,pool,assets,state,root);
                if(s!=PN_OK)p->notice="请检查方案使用的字体或背景文件";
            }
            if(s==PN_OK){
                // 跨向载入保留字体与样式，并对上下边距做当前方向安全钳位 / Clamp vertical margins for current orientation while preserving fonts & typography
                pn_layout_clamp_for_orientation(v,pn_ui_orientation());
                s=pn_layout_install(state,root,pool,book,v);
                if(s==PN_OK && pn_ui_landscape() && v->orient_tag!=PN_LAYOUT_TAG_PORTRAIT){
                    pn_landscape_prefs_t lp=pn_landscape_prefs_active();
                    lp.columns=(v->orient_tag==PN_LAYOUT_TAG_LAND_DUAL)?PN_LAND_COL_DUAL:PN_LAND_COL_SINGLE;
                    pn_landscape_prefs_set_active(&lp);
                    (void)pn_landscape_prefs_save_dir(state,root,&lp);
                }
            }
        }
        pn_free(v);
    }
    if(s!=PN_OK){if(!p->notice)p->notice="操作失败，请检查存储后重试";return s;}
    if(p->editing){strcpy(name,p->edit);p->editing=false;p->notice="已保存";}
    else{p->active=false;*installed=true;}
    return PN_OK;
}
int pn_layout_picker_hit(const pn_layout_picker_t *p,int x,int y){
    if(pn_w_settings_header_hit(x,y,false)==1)return PN_LPICK_BACK;
    if(!p->ready)return -1;
    bool land=pn_ui_landscape();
    int lw=pn_ui_width(),lh=pn_ui_height();
    if(p->editing){
        int kby=land?(lh-pn_keyboard_height()-12):KB;
        int k=pn_keyboard_hit(&p->kb,kby,x,y);if(k!=PN_KB_NONE)return PN_LPICK_KEY+k;
        int eby=land?(kby-80):EDIT_BUTTON,ebh=land?68:88;
        if(y>=eby && y<eby+ebh && x>=32 && x<lw-32){
            int split=land?400:240;
            return x<split?PN_LPICK_CLEAR:x>=split+16?PN_LPICK_CONFIRM:-1;
        }
        return -1;
    }
    for(unsigned i=0;i<PN_LAYOUT_SLOTS;i++){
        int sx=0,sy=0,sw=0,sh=0;slot_rect(i,&sx,&sy,&sw,&sh);
        if(x>=sx && x<sx+sw && y>=sy && y<sy+sh)return PN_LPICK_SLOT+(int)i;
    }
    int fy=land?L_FOOT:FOOT,fh=land?76:88;
    if(y>=fy && y<fy+fh && x>=32 && x<lw-32){
        if(land){
            if(x<396)return p->names[p->slot][0]?PN_LPICK_RENAME:-1;
            if(x>=416 && x<796)return PN_LPICK_SAVE;
            if(x>=816 && p->names[p->slot][0])return PN_LPICK_LOAD;
        }else{
            if(x<220)return p->names[p->slot][0]?PN_LPICK_RENAME:-1;
            if(x>=232 && x<430)return PN_LPICK_SAVE;
            if(x>=442 && p->names[p->slot][0])return PN_LPICK_LOAD;
        }
    }
    return -1;
}
pn_status_t pn_layout_picker_draw(const pn_layout_picker_t *p,pn_font_t *font,pn_frame_t *f,bool book){
    bool land=(f->width==1216 && f->height==684);
    int old=font->pixels;pn_status_t s=pn_w_header(font,f,"< 返回",p->editing?"方案名称":"我的排版方案",NULL);
    if(s==PN_OK)s=pn_font_size(font,26);
    if(p->editing){
        int kby=land?(f->height-pn_keyboard_height()-12):KB;
        int eby=land?(kby-80):EDIT_BUTTON,ebh=land?68:88;
        int in_y=land?134:190,in_h=land?72:90;
        pn_w_round_stroke(f,32,in_y,f->width-64,in_h,14,2,PN_UI_STROKE);
        if(s==PN_OK)s=pn_w_input_text(font,f,p->edit,52,in_y+(land?48:58),f->width-104);
        if(s==PN_OK)s=pn_w_text(font,f,p->notice?p->notice:"可以输入中文或英文名称",40,land?(in_y+in_h+34):332,f->width-80,PN_ALIGN_LEFT);
        if(s==PN_OK)s=pn_w_button(font,f,"清空",32,eby,land?368:208,ebh,0);
        const char *label=p->renaming?"保存名称":p->names[p->slot][0]?"覆盖此方案":"保存方案";
        if(s==PN_OK)s=pn_w_button(font,f,label,land?416:256,eby,land?(f->width-448):396,ebh,PN_W_SELECTED);
        if(s==PN_OK)s=pn_keyboard_render(&p->kb,font,f,kby);
    }else{
        char heading[96];
        pn_layout_orient_tag_t cur_tag=pn_layout_current_tag();
        snprintf(heading,sizeof heading,"%s · 当前方向：%s",book?"载入到本书":"载入为全局默认",
            cur_tag==PN_LAYOUT_TAG_LAND_DUAL?"横屏双栏":cur_tag==PN_LAYOUT_TAG_LAND_SINGLE?"横屏单栏":"竖屏");
        if(s==PN_OK)s=pn_w_group(font,f,heading,land?154:172);
        if(s==PN_OK)s=pn_font_size(font,land?22:24);
        for(unsigned i=0;i<PN_LAYOUT_SLOTS && s==PN_OK;i++){
            int sx=0,sy=0,sw=0,sh=0;slot_rect(i,&sx,&sy,&sw,&sh);
            char label[PN_LAYOUT_NAME+16];
            if(*p->names[i])snprintf(label,sizeof label,"%s%s",tag_prefix(p->tags[i]),p->names[i]);
            else snprintf(label,sizeof label,"排版%u · 空",i+1);
            s=pn_w_button(font,f,label,sx,sy,sw,sh,p->slot==i?PN_W_SELECTED:0);
        }
        if(s==PN_OK)s=pn_font_size(font,land?22:24);
        if(s==PN_OK && p->notice)s=pn_w_text(font,f,p->notice,32,land?L_NOTICE_Y:NOTICE_Y,f->width-64,PN_ALIGN_CENTER);
        bool used=*p->names[p->slot]!=0;
        if(s==PN_OK)s=pn_font_size(font,26);
        int fy=land?L_FOOT:FOOT,fh=land?76:88;
        if(land){
            if(s==PN_OK)s=pn_w_button(font,f,"改名",32,fy,364,fh,used?0:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,f,"保存当前",416,fy,380,fh,p->ready?0:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,f,"载入",816,fy,368,fh,used?PN_W_SELECTED:PN_W_DISABLED);
        }else{
            if(s==PN_OK)s=pn_w_button(font,f,"改名",32,fy,188,fh,used?0:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,f,"保存当前",232,fy,198,fh,p->ready?0:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,f,"载入",442,fy,210,fh,used?PN_W_SELECTED:PN_W_DISABLED);
        }
    }
    pn_status_t restore=pn_font_size(font,old);return s==PN_OK?restore:s;
}
