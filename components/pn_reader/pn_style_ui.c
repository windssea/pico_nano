/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：排版与阅读线草稿、正文预览与应用/取消；绘制不写配置。
 * English: typesetting and reading-guide drafts, body preview and apply/cancel; painting never writes configuration.
 * 冻结：变化先进入草稿；写入失败不关闭界面。
 * Frozen: changes enter drafts first; write failures never dismiss the UI.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_chapter_art.h"
#include "pn_brand.h"
#include "pn_style_ui.h"
#include "pn_viewport.h"
#include "pn_comic_tone.h"
#include "pn_typeset_panel.h"
#include "pn_settings_ui.h"
#include "pn_builtin_art.h"
#include "pn_reader_chrome.h"
#include "pn_status_bar_ui.h"
#include <stdio.h>
#include <string.h>
static bool live(const pn_style_ui_t *u){return u && ((u->reader && u->reader->impl) || (u->epub && u->epub->impl));}
static bool confirmed(const pn_style_ui_t *u){return u->epub?pn_epub_app_last_confirmed(u->epub):pn_reader_app_last_confirmed(u->reader);}
static pn_status_t overlay(pn_style_ui_t *u,pn_reader_overlay_fn paint,pn_reader_present_fn present,void *ctx){return u->epub?pn_epub_app_overlay(u->epub,paint,u,present,ctx,PN_REFRESH_GL16):pn_reader_app_overlay(u->reader,paint,u,present,ctx,PN_REFRESH_GL16);}
static pn_status_t preview(pn_style_ui_t *u,uint64_t now,pn_reader_present_fn present,void *ctx){return u->epub?pn_epub_app_style_preview(u->epub,&u->draft,now,present,ctx):pn_reader_app_style_preview(u->reader,&u->draft,now,present,ctx);}
static pn_status_t preview_sheet(pn_style_ui_t *u,pn_reader_overlay_fn sheet,uint64_t now,pn_reader_present_fn present,void *ctx){return u->epub?pn_epub_app_style_preview_sheet(u->epub,&u->draft,sheet,u,now,present,ctx):pn_reader_app_style_preview_sheet(u->reader,&u->draft,sheet,u,now,present,ctx);}
static pn_status_t apply(pn_style_ui_t *u,uint64_t now,pn_reader_present_fn present,void *ctx){return u->epub?pn_epub_app_style_apply(u->epub,&u->draft,now,present,ctx):pn_reader_app_style_apply(u->reader,&u->draft,now,present,ctx);}
static pn_status_t cancel(pn_style_ui_t *u,uint64_t now,pn_reader_present_fn present,void *ctx){return u->epub?pn_epub_app_style_cancel(u->epub,now,present,ctx):pn_reader_app_style_cancel(u->reader,now,present,ctx);}
static bool style_is_inherited(const pn_style_ui_t *u){return u->epub?pn_epub_app_style_is_inherited(u->epub):pn_reader_app_style_is_inherited(u->reader);}
static bool status_bar_is_inherited(const pn_style_ui_t *u){return u->epub?pn_epub_app_status_bar_is_inherited(u->epub):pn_reader_app_status_bar_is_inherited(u->reader);}
static pn_status_t load_global_style(const pn_style_ui_t *u,pn_style_t *out){return u->epub?pn_epub_app_style_global_get(u->epub,out):pn_reader_app_style_global_get(u->reader,out);}
#include "pn_widgets.h"
static pn_status_t draw_scope_pill(pn_font_t *font,pn_frame_t *frame,int x,int y,int w,int h,bool independent){
    pn_w_round_fill(frame,x,y,w,h,8,independent?PN_UI_INK:PN_UI_SURFACE);
    pn_w_round_stroke(frame,x,y,w,h,8,1.5f,independent?PN_UI_INK:7);
    int orig=font->pixels;pn_status_t s=pn_font_size(font,19);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,independent?"本书独立":"跟随全局",x,y+h-8,w,PN_ALIGN_CENTER,independent?PN_UI_PAPER:PN_UI_INK,true);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
#define CELL_W 300
#define CELL_PITCH 320
#define APPLY_Y 1112
#define APPLY_H 88
/// 共享面板的八个步进项对应的单书字段。/ Book field IDs for the eight shared steppers.
static const unsigned panel_fields[]={0,1,2,5,3,4,9,10};
typedef struct {unsigned pixels,line,gap,indent,margin;} preset_t;
static const preset_t presets[3]={{PN_STYLE_DEFAULT_PIXELS,145,40,2,32},{36,125,20,2,24},{56,160,40,2,32}};
static unsigned field_value(const pn_style_t *s,unsigned i){switch(i){case 0:return s->pixels;case 1:return s->line_percent;case 2:return s->gap_percent;case 3:return s->indent_em;case 4:return (unsigned)((int)s->tracking_percent+20);case 5:return s->margin;case 6:return s->reading_line;case 8:return s->reading_line_shade;case 9:return (unsigned)(s->weight-PN_WEIGHT_MIN);case 10:return s->clarity;case 11:return s->background;case 12:return s->hide_images;default:return (unsigned)(s->reading_line_offset+8);}}
static void field_set(pn_style_t *s,unsigned i,unsigned v){switch(i){case 0:s->pixels=(uint16_t)v;break;case 1:s->line_percent=(uint16_t)v;break;case 2:s->gap_percent=(uint16_t)v;break;case 3:s->indent_em=(uint16_t)v;break;case 4:s->tracking_percent=(int16_t)((int)v-20);break;case 5:s->margin=(uint16_t)v;break;case 6:s->reading_line=(uint16_t)v;break;case 8:s->reading_line_shade=(uint16_t)v;break;case 9:s->weight=(int16_t)((int)v+PN_WEIGHT_MIN);break;case 10:s->clarity=(uint16_t)v;break;case 11:s->background=(uint16_t)v;memset(s->background_name,0,sizeof s->background_name);memset(&s->background_identity,0,sizeof s->background_identity);break;case 12:s->hide_images=(uint16_t)v;break;default:s->reading_line_offset=(int16_t)((int)v-8);break;}}
static pn_font_t *body_font(const pn_style_ui_t *u){
    pn_font_t *font=u->epub?pn_epub_app_body_font(u->epub):u->reader?pn_reader_app_body_font(u->reader):NULL;
    return font && font->impl?font:NULL;
}
/* 当前字体名：文件取不含扩展名的文件名，否则“默认字体”。/ Current font name: a file's base name without extension, otherwise "default font". */
static void font_name(pn_style_ui_t *u,char *out,size_t cap){
    snprintf(out,cap,"系统字体");
    pn_font_preferences_t prefs;char directory[300];
    pn_status_t status=u->epub?pn_epub_app_fonts_get(u->epub,&prefs,directory,sizeof directory):u->reader?pn_reader_app_fonts_get(u->reader,&prefs,directory,sizeof directory):PN_INVALID;
    if(status==PN_OK && prefs.primary.kind==PN_FONT_FILE && cap>1){
        const char *slash=strrchr(prefs.primary.path,'/'),*base=slash?slash+1:prefs.primary.path;
        // 按UTF-8字符边界截短到缓冲区，再去掉扩展名。/ Clip to the buffer at a UTF-8 character boundary, then drop the extension.
        size_t n=strnlen(base,cap-1);
        if(n==cap-1)while(n>0 && ((unsigned char)base[n]&0xc0)==0x80)n--;
        memcpy(out,base,n);out[n]=0;
        char *dot=strrchr(out,'.');if(dot && dot!=out)*dot=0;
    }
    bool inherited=u->epub?pn_epub_app_font_is_inherited(u->epub):pn_reader_app_font_is_inherited(u->reader);
    if(cap){
        const char *prefix=inherited?"全局 · ":"独立 · ";size_t lead=strlen(prefix);
        if(cap<=lead){out[0]=0;return;}
        size_t n=strlen(out),room=cap-lead-1;
        if(n>room){n=room;while(n && ((unsigned char)out[n]&0xc0)==0x80)n--;}
        memmove(out+lead,out,n);memcpy(out,prefix,lead);out[lead+n]=0;
    }
}
static pn_status_t paint_main(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    char name[PN_FONT_NAME_MAX+8];font_name(u,name,sizeof name);
    pn_status_bar_prefs_t bars=pn_status_bar_active();
    const char *position=!bars.enabled || bars.position==PN_SBAR_POS_DUAL?"双栏":
        bars.position==PN_SBAR_POS_TOP?"顶栏":bars.position==PN_SBAR_POS_BOTTOM?"底栏":"关闭";
    char bar_summary[32];
    snprintf(bar_summary,sizeof bar_summary,"%s·%s",status_bar_is_inherited(u)?"全局":"独立",position);
    int focus=-1;
    for(unsigned i=0;i<sizeof panel_fields/sizeof panel_fields[0];i++){
        if(panel_fields[i]==u->selected)focus=PN_SETUI_GSTYLE_ADJ+(int)i*2;
    }
    if(u->selected==11)focus=PN_SETUI_GSTYLE_BG;
    if(u->selected==12)focus=PN_SETUI_GSTYLE_IMAGES;
    if(u->selected>=6 && u->selected<=8)focus=PN_SETUI_GSTYLE_GUIDE;
    pn_typeset_panel_t panel={
        .epub=u->epub!=NULL,.book_scope=style_is_inherited(u)?"本书预览 · 跟随全局":"本书预览 · 本书独立",
        .body=body_font(u),.font_label=pn_brand_label(name),.bar_summary=bar_summary,
        .notice=u->notice,.selected_command=focus,.tab=u->tab
    };
    pn_status_t result=pn_typeset_panel_draw(font,frame,&u->draft,&panel);
    if(result==PN_OK && u->tab==PN_TYPESET_TAB_STYLE && u->epub && !pn_epub_app_is_cbz(u->epub)){
        int x=frame->width-288,y=frame->width==1216?306:759;
        result=pn_font_size(font,23);
        if(result==PN_OK)result=pn_w_text_ex(font,frame,"还原书籍排版",x,y+28,168,PN_ALIGN_RIGHT,PN_UI_INK,true);
        pn_w_toggle(frame,x+184,y,!u->draft.simple_epub);
    }
    return result;
}
#define MCELL_H 108
#define MBTN_W 96
#define MBTN_H 64
#define MHIT_W 108
/* 边距详调步进格：放大左右减/加实体按键与触控热区，便于单手点准。
 * Enlarged margin stepper cell: bigger visible minus/plus buttons and touch hit zones for reliable tapping. */
static pn_status_t margin_stepper_box(pn_font_t *font,pn_frame_t *frame,const char *label,int px,int x,int y,int cw,int ch){
    char value[24];snprintf(value,sizeof value,"%d px",px);
    pn_w_round_stroke(frame,x,y,cw,ch,12,1,8);
    pn_status_t s=pn_font_size(font,cw<240?20:22);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,label,x+10,y+28,cw-20,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    int bw=cw<240?58:MBTN_W,bh=ch-44,by=y+36,lx=x+8,rx=x+cw-8-bw;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(frame,lx,by,bw,bh,8,false);
    else{
        pn_w_round_fill(frame,lx,by,bw,bh,10,PN_UI_SELECT);
        pn_w_round_stroke(frame,lx,by,bw,bh,10,1.5f,PN_UI_INK);
    }
    pn_w_icon(frame,PN_ICON_MINUS,lx+(bw-24)/2,by+(bh-24)/2,24,PN_UI_INK);
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(frame,rx,by,bw,bh,8,false);
    else{
        pn_w_round_fill(frame,rx,by,bw,bh,10,PN_UI_SELECT);
        pn_w_round_stroke(frame,rx,by,bw,bh,10,1.5f,PN_UI_INK);
    }
    pn_w_icon(frame,PN_ICON_PLUS,rx+(bw-24)/2,by+(bh-24)/2,24,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,cw<240?21:26);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,value,lx+bw,by+bh/2+9,rx-(lx+bw),PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}
static pn_status_t margin_stepper(pn_font_t *font,pn_frame_t *frame,const char *label,int px,int x,int y){
    return margin_stepper_box(font,frame,label,px,x,y,CELL_W,MCELL_H);
}
// 示意图只标示实际占用的栏带。/ Mark only the active bar regions in the diagram.
static void paint_margin_bars(pn_frame_t *frame,const pn_style_t *style,int x,int y,int w,int h){
    if(pn_style_uses_side_rails(style)){
        pn_reading_rails_t r=pn_reading_rails(style,pn_status_bar_active());
        if(r.left_w)pn_frame_rect(frame,x+r.left_x*w/684,y+4,r.left_w*w/684,h-8,9);
        if(r.right_w)pn_frame_rect(frame,x+r.right_x*w/684,y+4,r.right_w*w/684,h-8,9);
    }else{
        int top,bottom;pn_status_bar_insets(style->hide_bars,&top,&bottom);
        top=top*h/pn_ui_height();bottom=bottom*h/pn_ui_height();
        if(top>2)pn_frame_rect(frame,x+4,y+2,w-8,top-2,9);
        if(bottom>2)pn_frame_rect(frame,x+4,y+h-bottom,w-8,bottom-2,9);
    }
}
static pn_status_t paint_margins_landscape(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    pn_status_t s=pn_w_reset_header(font,frame,"< 返回","边距与栏位","重置边距");
    // 左栏（x=32..308）：16:9 实时示意框 + 尺寸 + 去上下栏 + 恢复全局 + 步进倍率 / Left col: 16:9 diagram + toggles + step mult
    const int px=58,py=144,pw=224,ph=126;
    pn_w_round_fill(frame,px,py,pw,ph,8,PN_UI_PAPER);
    pn_w_round_stroke(frame,px,py,pw,ph,8,2.0f,PN_UI_INK);
    if(u->draft.background)pn_typeset_paper_diagram(frame,&u->draft,px,py,pw,ph);
    pn_viewport_plan_t plan;
    pn_viewport_plan_build(&u->draft,&plan);
    int tx=px+plan.body.x*pw/pn_ui_width(),ty=py+plan.body.y*ph/pn_ui_height();
    int tw=plan.body.w*pw/pn_ui_width(),th=plan.body.h*ph/pn_ui_height();
    paint_margin_bars(frame,&u->draft,px,py,pw,ph);
    if(tw>4 && th>4)pn_w_outline(frame,tx,ty,tw,th,1,PN_UI_INK);
    char info[64];
    snprintf(info,sizeof info,"正文 %d × %d px",plan.body.w,plan.body.h);
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,info,32,298,276,PN_ALIGN_CENTER,PN_UI_INK,true);}
    if(s==PN_OK)s=draw_scope_pill(font,frame,32,312,116,30,!style_is_inherited(u));
    pn_w_round_stroke(frame,156,312,152,30,8,1.5f,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,18);if(s==PN_OK)s=pn_w_text_ex(font,frame,"恢复全局边距",156,334,152,PN_ALIGN_CENTER,PN_UI_INK,false);}
    pn_w_round_stroke(frame,32,356,276,62,10,1,8);
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,"去上下栏",46,395,140,PN_ALIGN_LEFT,PN_UI_INK,false);}
    if(s==PN_OK)s=pn_w_text_ex(font,frame,u->draft.hide_bars?"已开启":"已关闭",186,395,108,PN_ALIGN_RIGHT,PN_UI_INK,u->draft.hide_bars!=0);
    int mult=pn_margin_step_mult(u->margin_step_mult);
    snprintf(info,sizeof info,"步进 %d px",2*mult);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,info,32,456,276,PN_ALIGN_LEFT,mult>1?PN_UI_INK:5,mult>1);}
    pn_w_round_fill(frame,32,468,276,56,12,PN_UI_SURFACE);
    pn_w_round_stroke(frame,32,468,276,56,12,1.5f,10);
    static const char *const ml[3]={"×1","×5","×10"};
    static const int mv[3]={1,5,10};
    if(s==PN_OK)s=pn_font_size(font,22);
    for(int i=0;i<3 && s==PN_OK;i++){
        int cx=32+i*92;bool sel=(mult==mv[i]);
        if(sel)pn_w_round_fill(frame,cx+4,472,84,48,9,PN_UI_INK);
        s=pn_w_text_ex(font,frame,ml[i],cx+4,504,84,PN_ALIGN_CENTER,sel?PN_UI_PAPER:2,sel);
    }
    // 中栏（x=332..744）：正文四周边距 / Middle col: body 4-side margins
    pn_w_round_fill(frame,332,146,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"正文边距",344,163,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    if(s==PN_OK)s=margin_stepper_box(font,frame,"正文上边距",pn_style_margin_top(&u->draft),332,182,198,122);
    if(s==PN_OK)s=margin_stepper_box(font,frame,"正文下边距",pn_style_margin_bottom(&u->draft),546,182,198,122);
    if(s==PN_OK)s=margin_stepper_box(font,frame,"正文左边距",pn_style_margin_left(&u->draft),332,322,198,122);
    if(s==PN_OK)s=margin_stepper_box(font,frame,"正文右边距",pn_style_margin_right(&u->draft),546,322,198,122);
    // 右栏（x=768..1184）：阅读背景四周边距 / Right col: background 4-side margins
    pn_w_round_fill(frame,768,146,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"阅读背景边距",780,163,280,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    if(s==PN_OK)s=margin_stepper_box(font,frame,"背景上边距",u->draft.bg_margin_top,768,182,200,122);
    if(s==PN_OK)s=margin_stepper_box(font,frame,"背景下边距",u->draft.bg_margin_bottom,984,182,200,122);
    if(s==PN_OK)s=margin_stepper_box(font,frame,"背景左边距",u->draft.bg_margin_left,768,322,200,122);
    if(s==PN_OK)s=margin_stepper_box(font,frame,"背景右边距",u->draft.bg_margin_right,984,322,200,122);
    if(s==PN_OK && u->notice){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,u->notice,332,566,852,PN_ALIGN_CENTER,PN_UI_INK,true);}
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_button(font,frame,"整页预览",332,596,412,72,0u);
    if(s==PN_OK)s=pn_w_button(font,frame,"应用到本书",768,596,416,72,PN_W_SELECTED);
    return s;
}
static pn_status_t paint_margins(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    if(frame->width==1216 && frame->height==684)return paint_margins_landscape(u,font,frame);
    pn_status_t s=pn_w_reset_header(font,frame,"< 返回","边距与栏位","重置边距");
    if(s==PN_OK)s=pn_font_size(font,26);
    // 顶部示意框：紧凑高度给下方步进大按钮留足空间。/ Compact top diagram leaves generous space for larger stepper buttons below.
    const int px=44,py=134,pw=132,ph=226;
    pn_w_round_fill(frame,px,py,pw,ph,8,PN_UI_PAPER);
    pn_w_round_stroke(frame,px,py,pw,ph,8,2.0f,PN_UI_INK);
    if(u->draft.background){
        pn_typeset_paper_diagram(frame,&u->draft,px,py,pw,ph);
    }
    pn_viewport_plan_t plan;
    pn_viewport_plan_build(&u->draft,&plan);
    int tx=px+plan.body.x*pw/pn_ui_width(),ty=py+plan.body.y*ph/pn_ui_height();
    int tw=plan.body.w*pw/pn_ui_width(),th=plan.body.h*ph/pn_ui_height();
    paint_margin_bars(frame,&u->draft,px,py,pw,ph);
    if(tw>4 && th>4){
        pn_w_outline(frame,tx,ty,tw,th,1,PN_UI_INK);
        for(int r=0;r<6;r++){int ly=ty+8+r*(th-16)/6;if(ly<ty+th-5)pn_frame_rect(frame,tx+5,ly,tw>10?tw-10:2,2,4);}
    }
    char info[64];
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK){snprintf(info,sizeof info,"正文宽 %d × 高 %d px",plan.body.w,plan.body.h);s=pn_w_text_ex(font,frame,info,204,174,448,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(s==PN_OK)s=pn_font_size(font,22);
    if(s==PN_OK){snprintf(info,sizeof info,"上下栏：%s",u->draft.hide_bars?"已隐藏（全屏正文）":"显示状态栏与页脚");s=pn_w_text_ex(font,frame,info,204,216,448,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK){snprintf(info,sizeof info,"正文边距：上%d 下%d 左%d 右%d",pn_style_margin_top(&u->draft),pn_style_margin_bottom(&u->draft),pn_style_margin_left(&u->draft),pn_style_margin_right(&u->draft));s=pn_w_text_ex(font,frame,info,204,254,448,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK){snprintf(info,sizeof info,"阅读背景：%s",u->draft.background==PN_READING_BACKGROUND_EXTERNAL?"自定义":pn_reading_background_name(u->draft.background));s=pn_w_text_ex(font,frame,info,204,292,448,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK){snprintf(info,sizeof info,"背景边距：上%d 下%d 左%d 右%d",u->draft.bg_margin_top,u->draft.bg_margin_bottom,u->draft.bg_margin_left,u->draft.bg_margin_right);s=pn_w_text_ex(font,frame,info,204,330,448,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK)s=draw_scope_pill(font,frame,204,342,116,30,!style_is_inherited(u));
    pn_w_round_stroke(frame,484,340,168,34,8,1.5f,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,"恢复全局边距",484,364,168,PN_ALIGN_CENTER,PN_UI_INK,false);}
    if(s==PN_OK)s=pn_w_group(font,frame,"正文与上下栏",392);
    pn_w_round_stroke(frame,32,404,620,72,10,1,8);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text(font,frame,"去上下栏（隐藏状态栏与页脚）",48,449,430,PN_ALIGN_LEFT);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,u->draft.hide_bars?"已开启":"已关闭",48,449,580,PN_ALIGN_RIGHT,PN_UI_INK,u->draft.hide_bars!=0);
    if(s==PN_OK)s=margin_stepper(font,frame,"正文上边距",pn_style_margin_top(&u->draft),32,488);
    if(s==PN_OK)s=margin_stepper(font,frame,"正文下边距",pn_style_margin_bottom(&u->draft),352,488);
    if(s==PN_OK)s=margin_stepper(font,frame,"正文左边距",pn_style_margin_left(&u->draft),32,606);
    if(s==PN_OK)s=margin_stepper(font,frame,"正文右边距",pn_style_margin_right(&u->draft),352,606);
    if(s==PN_OK)s=pn_w_group(font,frame,"阅读背景边距",750);
    if(s==PN_OK)s=margin_stepper(font,frame,"背景上边距",u->draft.bg_margin_top,32,762);
    if(s==PN_OK)s=margin_stepper(font,frame,"背景下边距",u->draft.bg_margin_bottom,352,762);
    if(s==PN_OK)s=margin_stepper(font,frame,"背景左边距",u->draft.bg_margin_left,32,880);
    if(s==PN_OK)s=margin_stepper(font,frame,"背景右边距",u->draft.bg_margin_right,352,880);
    if(s==PN_OK)s=pn_margin_step_bar(font,frame,1004,2,u->margin_step_mult);
    if(s==PN_OK && u->notice){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,frame,u->notice,32,APPLY_Y-14,620,PN_ALIGN_CENTER,PN_UI_INK,true);}
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_button(font,frame,"整页预览",32,APPLY_Y,300,APPLY_H,0u);
    if(s==PN_OK)s=pn_w_button(font,frame,"应用到本书",352,APPLY_Y,300,APPLY_H,PN_W_SELECTED);
    return s;
}
static pn_status_t chapter_stepper(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,bool choice,int x,int y){
    pn_w_round_stroke(frame,x,y,CELL_W,MCELL_H,12,1,8);
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,label,x+14,y+28,CELL_W-28,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    int by=y+36,lx=x+8,rx=x+CELL_W-8-82;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(frame,lx,by,82,MBTN_H,8,false);
    else{
        pn_w_round_fill(frame,lx,by,82,MBTN_H,10,PN_UI_SELECT);
        pn_w_round_stroke(frame,lx,by,82,MBTN_H,10,1.5f,PN_UI_INK);
    }
    pn_w_icon(frame,choice?PN_ICON_BACK:PN_ICON_MINUS,lx+(82-26)/2,by+(MBTN_H-26)/2,26,PN_UI_INK);
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(frame,rx,by,82,MBTN_H,8,false);
    else{
        pn_w_round_fill(frame,rx,by,82,MBTN_H,10,PN_UI_SELECT);
        pn_w_round_stroke(frame,rx,by,82,MBTN_H,10,1.5f,PN_UI_INK);
    }
    pn_w_icon(frame,choice?PN_ICON_CHEVRON:PN_ICON_PLUS,rx+(82-26)/2,by+(MBTN_H-26)/2,26,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,value,lx+82,by+41,rx-(lx+82),PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}
static pn_status_t paint_quote(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    const pn_style_t *s=&u->draft;
    pn_status_t status=pn_w_reset_header(font,frame,"< 返回","引号格式","恢复默认");
    bool enabled=(s->quote_flags&PN_STYLE_QUOTE_ENABLED)!=0;
    int px=enabled && s->quote_scale_percent?(26*s->quote_scale_percent+50)/100:26;
    char value[24];
    if(s->quote_scale_percent)snprintf(value,sizeof value,"%u%%",(unsigned)s->quote_scale_percent);
    else snprintf(value,sizeof value,"跟随正文");
    if(status==PN_OK)status=pn_font_size(font,24);
    if(frame->width==1216 && frame->height==684){
        pn_w_round_fill(frame,32,152,516,196,14,PN_UI_PAPER);pn_w_round_stroke(frame,32,152,516,196,14,1.5f,9);
        if(status==PN_OK)status=pn_font_size(font,26);
        if(status==PN_OK)status=pn_w_text_ex(font,frame,"窗边传来一句轻声问候。",54,216,472,PN_ALIGN_LEFT,PN_UI_INK,false);
        if(status==PN_OK)status=pn_font_size(font,px);
        if(status==PN_OK)status=pn_w_text_slant_ex(font,frame,"“今天也读几页吧。”",54,284,472,PN_ALIGN_LEFT,PN_UI_INK,
            enabled && (s->quote_flags&PN_STYLE_QUOTE_BOLD),enabled && (s->quote_flags&PN_STYLE_QUOTE_ITALIC));
        pn_w_round_fill(frame,32,366,516,112,14,PN_UI_SURFACE);pn_w_round_stroke(frame,32,366,516,112,14,1.0f,12);
        if(status==PN_OK){status=pn_font_size(font,20);if(status==PN_OK)status=pn_w_text_lines_ex(font,frame,u->notice?u->notice:"支持跨段的中英文双引号及 EPUB 标注的引用。",52,410,476,2,32,u->notice?PN_UI_INK:5,u->notice!=NULL);}
        if(status==PN_OK){status=pn_font_size(font,24);if(status==PN_OK)status=pn_w_button(font,frame,"恢复全局引号格式",32,496,516,60,0u);}
        if(status==PN_OK){status=pn_font_size(font,26);if(status==PN_OK)status=pn_w_button(font,frame,"整页预览",32,576,250,76,0u);}
        if(status==PN_OK)status=pn_w_button(font,frame,"应用到本书",298,576,250,76,PN_W_SELECTED);
        if(status==PN_OK)status=chapter_stepper(font,frame,"引号格式",enabled?"开启":"关闭",true,572,152);
        if(status==PN_OK)status=chapter_stepper(font,frame,"相对字号",value,false,884,152);
        if(status==PN_OK)status=chapter_stepper(font,frame,"加粗",s->quote_flags&PN_STYLE_QUOTE_BOLD?"开启":"关闭",true,572,276);
        if(status==PN_OK)status=chapter_stepper(font,frame,"斜体",s->quote_flags&PN_STYLE_QUOTE_ITALIC?"开启":"关闭",true,884,276);
        if(status==PN_OK)status=pn_style_font_entry(font,frame,"引号字体",u->font_picker.labels[1],572,400);
        return status;
    }
    pn_w_round_stroke(frame,32,134,620,178,14,1.5f,9);
    if(status==PN_OK)status=pn_font_size(font,26);
    if(status==PN_OK)status=pn_w_text_ex(font,frame,"窗边传来一句轻声问候。",56,194,568,PN_ALIGN_LEFT,PN_UI_INK,false);
    if(status==PN_OK)status=pn_font_size(font,px);
    if(status==PN_OK)status=pn_w_text_slant_ex(font,frame,"“今天也读几页吧。”",56,260,568,PN_ALIGN_LEFT,PN_UI_INK,
        enabled && (s->quote_flags&PN_STYLE_QUOTE_BOLD),enabled && (s->quote_flags&PN_STYLE_QUOTE_ITALIC));
    if(status==PN_OK)status=chapter_stepper(font,frame,"引号格式",enabled?"开启":"关闭",true,32,356);
    if(status==PN_OK)status=chapter_stepper(font,frame,"相对字号",value,false,352,356);
    if(status==PN_OK)status=chapter_stepper(font,frame,"加粗",s->quote_flags&PN_STYLE_QUOTE_BOLD?"开启":"关闭",true,32,482);
    if(status==PN_OK)status=chapter_stepper(font,frame,"斜体",s->quote_flags&PN_STYLE_QUOTE_ITALIC?"开启":"关闭",true,352,482);
    if(status==PN_OK)status=pn_style_font_entry(font,frame,"引号字体",u->font_picker.labels[1],32,608);
    if(status==PN_OK){status=pn_font_size(font,24);if(status==PN_OK)status=pn_w_text_lines_ex(font,frame,"支持跨段的中英文双引号，以及 EPUB 标注的引用。",32,792,620,2,34,5,false);}
    if(status==PN_OK)status=pn_w_button(font,frame,"恢复全局引号格式",352,968,300,64,0);
    if(status==PN_OK && u->notice)status=pn_w_text_ex(font,frame,u->notice,32,1086,620,PN_ALIGN_CENTER,PN_UI_INK,false);
    if(status==PN_OK)status=pn_w_button(font,frame,"整页预览",32,APPLY_Y,300,APPLY_H,0);
    if(status==PN_OK)status=pn_w_button(font,frame,"应用到本书",352,APPLY_Y,300,APPLY_H,PN_W_SELECTED);
    return status;
}
static pn_status_t paint_chapter(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    static const char *const aligns[4]={"跟随原文","左对齐","居中","右对齐"};
    static const char *const gaps[4]={"默认","紧凑","宽松","宽敞"};
    if(u->chapter_gallery)return pn_chapter_gallery(font,frame,&u->draft,u->chapter_gallery_page);
    pn_status_t s=pn_w_reset_header(font,frame,"< 返回","章节标题","恢复默认");
    if(s==PN_OK)s=pn_font_size(font,26);
    int bpx=24,cscale=pn_style_chapter_scale(&u->draft);
    int cpx=(bpx*cscale+50)/100;if(cpx<22)cpx=22;if(cpx>40)cpx=40;
    char val[32];
    if(u->draft.chapter_scale_percent)snprintf(val,sizeof val,"%u%%",(unsigned)u->draft.chapter_scale_percent);
    else snprintf(val,sizeof val,"默认");
    if(frame->width==1216 && frame->height==684){
        const int px=32,py=152,pw=516,ph=220;
        pn_w_round_fill(frame,px,py,pw,ph,14,PN_UI_PAPER);pn_w_round_stroke(frame,px,py,pw,ph,14,1.5f,9);
        int sample_height=0;
        if(s==PN_OK)s=pn_chapter_sample(font,frame,&u->draft,px+20,py+16,pw-40,cpx,ph-26,false,&sample_height);
        int body_y=py+16+sample_height+bpx+(u->draft.chapter_gap==1?4:u->draft.chapter_gap==2?16:u->draft.chapter_gap==3?24:10);
        if(s==PN_OK)s=pn_font_size(font,bpx);
        if(s==PN_OK && body_y<=py+ph-14)s=pn_w_text_ex(font,frame,"    字与字之间，留出恰好的距离。",px+20,body_y,pw-40,PN_ALIGN_LEFT,PN_UI_INK,false);
        bool indep=!style_is_inherited(u);
        pn_w_round_fill(frame,32,390,516,74,12,PN_UI_SURFACE);
        pn_w_round_stroke(frame,32,390,516,74,12,1.5f,indep?PN_UI_INK:10);
        if(s==PN_OK)s=draw_scope_pill(font,frame,46,412,116,30,indep);
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,indep?"本书独立":"跟随全局",170,434,160,PN_ALIGN_LEFT,PN_UI_INK,false);}
        pn_w_round_fill(frame,346,403,190,48,10,PN_UI_PAPER);pn_w_round_stroke(frame,346,403,190,48,10,1.5f,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,"恢复全局章节",346,434,190,PN_ALIGN_CENTER,PN_UI_INK,true);}
        if(s==PN_OK && u->notice){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,u->notice,32,516,516,PN_ALIGN_CENTER,PN_UI_INK,true);}
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_button(font,frame,"整页预览",32,576,250,76,0u);
        if(s==PN_OK)s=pn_w_button(font,frame,"应用到本书",298,576,250,76,PN_W_SELECTED);
        if(s==PN_OK)s=chapter_stepper(font,frame,"章节字号",val,false,572,152);
        if(s==PN_OK)s=chapter_stepper(font,frame,"章节对齐",aligns[u->draft.chapter_align<4?u->draft.chapter_align:0],true,884,152);
        if(s==PN_OK)s=chapter_stepper(font,frame,"章节加粗",u->draft.chapter_bold?"加粗":"跟随正文",true,572,276);
        if(s==PN_OK)s=chapter_stepper(font,frame,"章节段距",gaps[u->draft.chapter_gap<4?u->draft.chapter_gap:0],true,884,276);
        if(s==PN_OK)s=chapter_stepper(font,frame,"标题样式 · 图选",pn_chapter_name(u->draft.chapter_style),true,572,400);
        if(s==PN_OK)s=pn_style_font_entry(font,frame,"标题字体",u->font_picker.labels[0],884,400);
        if(s==PN_OK)s=chapter_stepper(font,frame,"标题斜体",u->draft.chapter_italic?"开启":"关闭",true,572,524);
        return s;
    }
    // 顶部实时效果预览卡（章节标题和正文示例）。/ Live preview card for the chapter title and body sample.
    const int px=32,py=134,pw=620,ph=168;
    pn_w_round_fill(frame,px,py,pw,ph,14,PN_UI_PAPER);
    pn_w_round_stroke(frame,px,py,pw,ph,14,1.5f,9);
    int sample_height=0;
    if(s==PN_OK)s=pn_chapter_sample(font,frame,&u->draft,px+20,py+14,pw-40,cpx,ph-20,false,&sample_height);
    int body_y=py+14+sample_height+bpx+(u->draft.chapter_gap==1?4:u->draft.chapter_gap==2?16:u->draft.chapter_gap==3?24:10);
    if(s==PN_OK)s=pn_font_size(font,bpx);
    if(s==PN_OK && body_y<=py+ph-12)s=pn_w_text_ex(font,frame,"    字与字之间，留出恰好的距离。",px+20,body_y,pw-40,PN_ALIGN_LEFT,PN_UI_INK,false);
    if(s==PN_OK)s=pn_w_group(font,frame,"章节标题",340);
    if(s==PN_OK)s=chapter_stepper(font,frame,"章节字号",val,false,32,356);
    if(s==PN_OK)s=chapter_stepper(font,frame,"章节对齐",aligns[u->draft.chapter_align<4?u->draft.chapter_align:0],true,352,356);
    if(s==PN_OK)s=chapter_stepper(font,frame,"章节加粗",u->draft.chapter_bold?"加粗":"跟随正文",true,32,482);
    if(s==PN_OK)s=chapter_stepper(font,frame,"章节段距",gaps[u->draft.chapter_gap<4?u->draft.chapter_gap:0],true,352,482);
    if(s==PN_OK)s=chapter_stepper(font,frame,"标题样式 · 图选",pn_chapter_name(u->draft.chapter_style),true,32,608);
    if(s==PN_OK)s=pn_style_font_entry(font,frame,"标题字体",u->font_picker.labels[0],352,608);
    if(s==PN_OK)s=chapter_stepper(font,frame,"标题斜体",u->draft.chapter_italic?"开启":"关闭",true,32,728);
    {
        bool indep=!style_is_inherited(u);
        pn_w_round_fill(frame,32,968,620,72,12,PN_UI_SURFACE);
        pn_w_round_stroke(frame,32,968,620,72,12,1.5f,indep?PN_UI_INK:10);
        if(s==PN_OK)s=draw_scope_pill(font,frame,48,989,116,30,indep);
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,indep?"当前为本书独立排版":"当前跟随全局排版",176,1011,256,PN_ALIGN_LEFT,PN_UI_INK,false);}
        pn_w_round_fill(frame,446,980,190,48,10,PN_UI_PAPER);
        pn_w_round_stroke(frame,446,980,190,48,10,1.5f,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"恢复全局章节",446,1012,190,PN_ALIGN_CENTER,PN_UI_INK,true);}
    }
    if(s==PN_OK && u->notice){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,frame,u->notice,32,APPLY_Y-14,620,PN_ALIGN_CENTER,PN_UI_INK,true);}
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_button(font,frame,"整页预览",32,APPLY_Y,300,APPLY_H,0u);
    if(s==PN_OK)s=pn_w_button(font,frame,"应用到本书",352,APPLY_Y,300,APPLY_H,PN_W_SELECTED);
    return s;
}
static pn_status_t paint_backgrounds_landscape(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    pn_status_t s=pn_w_header(font,frame,"< 返回","阅读背景",NULL);
    bool indep=!style_is_inherited(u);
    if(s==PN_OK)s=draw_scope_pill(font,frame,32,140,116,30,indep);
    if(s==PN_OK)s=pn_font_size(font,21);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,indep?"选图仅改草稿，应用生效":"应用后转为本书独立排版",160,163,680,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    pn_w_round_stroke(frame,1020,138,164,36,8,1.5f,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,"用全局背景",1020,163,164,PN_ALIGN_CENTER,PN_UI_INK,false);}
    // 左侧 3 款内置背景（16:9 横屏缩略图，零拉伸）/ Left column: 3 built-in backgrounds (16:9 landscape thumbnails)
    for(unsigned i=0;i<=PN_READING_BACKGROUND_COUNT && s==PN_OK;i++){
        unsigned id=pn_reading_background_id(i);
        int x=32,y=182+(int)i*138;
        bool chosen=u->draft.background!=PN_READING_BACKGROUND_EXTERNAL && pn_reading_background_resolve(u->draft.background)==id;
        pn_w_round_fill(frame,x,y,348,126,12,PN_UI_SURFACE);
        pn_w_round_stroke(frame,x,y,348,126,12,chosen?3.0f:1.5f,chosen?PN_UI_INK:PN_UI_RULE);
        s=pn_reading_background_rect(id,frame,x+14,y+18,160,90);
        pn_w_outline(frame,x+13,y+17,162,92,1,11);
        if(s==PN_OK)s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,pn_reading_background_name(id),x+188,y+64,148,PN_ALIGN_LEFT,PN_UI_INK,chosen);
        if(s==PN_OK && chosen){s=pn_font_size(font,18);if(s==PN_OK)s=pn_w_text_ex(font,frame,"当前选用",x+188,y+96,148,PN_ALIGN_LEFT,5,false);}
    }
    pn_frame_rect(frame,396,186,1,394,12);
    // 右侧 TF 卡 /piconano/backgrounds/ 3×2 图库 / Right section: TF card 3x2 background gallery
    pn_w_set_fallback(body_font(u));
    pn_background_gallery_paint_labeled(&u->gallery,font,&u->draft,frame);
    pn_w_set_fallback(NULL);
    if(s==PN_OK)s=pn_font_size(font,23);
    if(s==PN_OK && !pn_background_gallery_count(&u->gallery))s=pn_w_text_ex(font,frame,"上传到 /piconano/backgrounds/ 的阅读背景会显示在这里",412,380,772,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_w_button(font,frame,"上一页",32,596,220,72,pn_background_gallery_can_page(&u->gallery,true)?0:PN_W_DISABLED);
    if(s==PN_OK)s=pn_w_button(font,frame,"背景边距",498,596,220,72,0u);
    if(s==PN_OK)s=pn_w_button(font,frame,"下一页",964,596,220,72,pn_background_gallery_can_page(&u->gallery,false)?0:PN_W_DISABLED);
    return s;
}
static pn_status_t paint_backgrounds(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *frame){
    if(frame->width==1216 && frame->height==684)return paint_backgrounds_landscape(u,font,frame);
    pn_status_t s=pn_w_header(font,frame,"< 返回","阅读背景",NULL);
    bool indep=!style_is_inherited(u);
    if(s==PN_OK)s=draw_scope_pill(font,frame,32,140,116,30,indep);
    if(s==PN_OK)s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,indep?"选图仅改草稿，应用生效":"应用后转为本书独立排版",160,163,324,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    pn_w_round_stroke(frame,496,138,156,36,8,1.5f,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,"用全局背景",496,163,156,PN_ALIGN_CENTER,PN_UI_INK,false);}
    for(unsigned i=0;i<=PN_READING_BACKGROUND_COUNT && s==PN_OK;i++){
        unsigned id=pn_reading_background_id(i);
        int x=32+(int)(i%3)*212,y=190+(int)(i/3)*286;bool chosen=u->draft.background!=PN_READING_BACKGROUND_EXTERNAL && pn_reading_background_resolve(u->draft.background)==id;
        s=pn_reading_background_rect(id,frame,x+36,y+12,124,220);
        pn_w_round_stroke(frame,x,y,196,266,10,chosen?3:1,chosen?PN_UI_INK:PN_UI_RULE);
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,pn_reading_background_name(id),x+6,y+252,184,PN_ALIGN_CENTER,PN_UI_INK,chosen);
    }
    pn_w_set_fallback(body_font(u));
    pn_background_gallery_paint_labeled(&u->gallery,font,&u->draft,frame);
    pn_w_set_fallback(NULL);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK && !pn_background_gallery_count(&u->gallery))s=pn_w_text_ex(font,frame,"上传的阅读背景会显示在这里",32,556,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_w_button(font,frame,"上一页",32,1104,196,80,pn_background_gallery_can_page(&u->gallery,true)?0:PN_W_DISABLED);
    if(s==PN_OK)s=pn_w_button(font,frame,"背景边距",244,1104,196,80,0u);
    if(s==PN_OK)s=pn_w_button(font,frame,"下一页",456,1104,196,80,pn_background_gallery_can_page(&u->gallery,false)?0:PN_W_DISABLED);
    return s;
}
// 漫画选项独立存在本书草稿中。/ Comic preferences remain independent in the per-book draft.
static void comic_change(pn_style_ui_t *u,int row){
    static const unsigned flags[]={PN_COMIC_ON,PN_COMIC_BLACK,PN_COMIC_ORIGINAL,PN_COMIC_QUALITY};
    bool cbz=pn_epub_app_is_cbz(u->epub);
    if(row==4){
        if(!cbz)u->draft.hide_images^=1;
    }else if(row>0 || !cbz)u->draft.comic^=flags[row];
    if(cbz)u->draft.comic|=PN_COMIC_ON;
    if(u->draft.comic&PN_COMIC_ON)u->draft.hide_images=0;
}
static void comic_release(pn_style_ui_t *u){
    pn_free(u->comic_gray);u->comic_gray=NULL;u->comic_dirty=false;u->comic_options=false;
}
enum { COMIC_LAND_X=552, COMIC_LAND_Y=136, COMIC_PORT_X=32, COMIC_PORT_Y=656, COMIC_PITCH=90 };
static pn_status_t comic_button(pn_font_t *font,pn_frame_t *f,int x,int y,int w,int h,const char *label,bool on){
    if(f->width==1216)return pn_w_button(font,f,label,x,y,w,h,on?PN_W_SELECTED:0);
    pn_w_round_fill(f,x,y,w,h,10,on?0:14);
    pn_w_round_stroke(f,x,y,w,h,10,1.5f,on?0:9);
    return pn_w_text_ex(font,f,label,x+3,y+h/2+8,w-6,PN_ALIGN_CENTER,on?15:0,on);
}
static pn_status_t comic_draw(pn_style_ui_t *u,pn_font_t *font,pn_frame_t *f){
    static const char *const modes[]={"原图","漫画清晰","黑白增强","扫描修复","自定义"};
    static const char *const names[]={"黑度","白度","对比度"};
    const pn_style_t *s=&u->draft;
    bool wide=f->height==684,on=(s->comic&PN_COMIC_ON)!=0;
    int width=wide?640:628;
    int x=wide?COMIC_LAND_X:COMIC_PORT_X,y=wide?COMIC_LAND_Y:COMIC_PORT_Y,step=COMIC_PITCH,cx=wide?276:342;
    int preview_y=140,preview_h=wide?510:500,preview_center=preview_y+preview_h/2;
    pn_status_t r=pn_w_header(font,f,"< 返回","漫画设置",NULL);
    if(r==PN_OK)r=pn_font_size(font,23);
    if(r!=PN_OK)return r;
    pn_frame_rect(f,cx-240,preview_y,480,preview_h,(s->comic&PN_COMIC_BLACK)?0:14);
    if(u->comic_gray){
        pn_tone_t tone;comic_map(s,&tone);
        int left=cx-(int)u->comic_w/2,top=preview_center-(int)u->comic_h/2;
        for(unsigned j=0;j<u->comic_h;j++)for(unsigned i=0;i<u->comic_w;i++)
            pn_frame_pixel(f,left+(int)i,top+(int)j,(uint8_t)pn_tone_shade(&tone,u->comic_gray[j*u->comic_w+i],i,j,true));
    }else r=pn_w_text_ex(font,f,"当前页暂无预览",cx-210,preview_center+8,420,PN_ALIGN_CENTER,7,false);
    for(int i=0;i<5 && r==PN_OK;i++)
        r=comic_button(font,f,x+i*(width/5),y,width/5-8,72,modes[i],comic_preset(s)==(unsigned)i);
    int v[3];comic_values(s,v);
    for(int i=0;i<3 && r==PN_OK;i++){
        int top=y+(i+1)*step;
        char label[32];snprintf(label,sizeof label,i==2?"%s  %+d":"%s  %d",names[i],v[i]);
        r=pn_w_text_ex(font,f,label,x+4,top+45,175,PN_ALIGN_LEFT,0,true);
        int n=v[i]+(i==2?5:0);
        for(int k=0;k<10;k++)pn_frame_rect(f,x+184+k*23,top+28,18,16,k<n?0:12);
        if(r==PN_OK)r=pn_w_button(font,f,"−",x+width-200,top,88,72,n==0?PN_W_DISABLED:0);
        if(r==PN_OK)r=pn_w_button(font,f,"+",x+width-96,top,88,72,n==10?PN_W_DISABLED:0);
    }
    y+=4*step;
    const char *option[]={pn_epub_app_is_cbz(u->epub)?"CBZ 开启":on?"漫画开启":"漫画关闭",
        (s->comic&PN_COMIC_BLACK)?"黑色留白":"白色留白",(s->comic&PN_COMIC_QUALITY)?"每页全刷":"流畅刷新",
        s->hide_images?"正文无图":"正文有图"};
    int cols=on?3:4;
    for(int i=0;i<cols && r==PN_OK;i++){
        bool selected=i==0?on:i==1?(s->comic&PN_COMIC_BLACK)!=0:i==2?(s->comic&PN_COMIC_QUALITY)!=0:s->hide_images;
        if(!i && pn_epub_app_is_cbz(u->epub))r=pn_w_button(font,f,option[i],x,y,width/cols-8,72,PN_W_DISABLED);
        else r=comic_button(font,f,x+i*(width/cols),y,width/cols-8,72,option[i],selected);
    }
    y+=step;
    if(r==PN_OK)r=comic_button(font,f,x,y,184,74,"恢复默认",false);
    if(r==PN_OK)r=comic_button(font,f,x+196,y,154,74,"取消",false);
    if(r==PN_OK)r=comic_button(font,f,x+362,y,width-370,74,"应用到本书",true);
    return r;
}
pn_status_t pn_style_ui_render(void *ctx,pn_font_t *font,pn_font_t *metadata,pn_frame_t *frame){
    (void)metadata;pn_style_ui_t *u=ctx;if(!live(u) || !u->active || !font || !font->impl || !frame || !frame->pixels)return PN_INVALID;pn_frame_clear(frame,PN_UI_PAPER);
    int original=font->pixels;
    if(u->comic_options){
        pn_status_t result=comic_draw(u,font,frame);
        (void)pn_font_size(font,original);
        return result;
    }
    if(u->profiles.active)return pn_layout_picker_draw(&u->profiles,font,frame,true);
    if(u->status_bar_page){
        pn_status_bar_prefs_t sb=pn_status_bar_active();
        pn_sbar_ui_scope_t scope=status_bar_is_inherited(u)?PN_SBAR_SCOPE_BOOK_GLOBAL:PN_SBAR_SCOPE_BOOK_CUSTOM;
        pn_status_t s=pn_status_bar_ui_render(font,frame,&sb,u->sbar_pick_slot,u->sbar_step_mult,scope,"< 返回",u->notice);
        pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
    }
    if(u->margins){pn_status_t s=paint_margins(u,font,frame);pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;}
    if(u->font_picking || u->chapter_page || u->quote_page){
        pn_status_t s=u->font_picking?pn_style_font_picker_render(&u->font_picker,&u->draft,u->quote_page,font,frame,u->notice):
            u->quote_page?paint_quote(u,font,frame):paint_chapter(u,font,frame);pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;}
    if(u->backgrounds){pn_status_t s=paint_backgrounds(u,font,frame);pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;}
    pn_status_t s=paint_main(u,font,frame);
    // 左侧恢复全局，右侧提交本书草稿。/ Restore global on the left, commit the book draft on the right.
    bool st_inh=style_is_inherited(u);
    if(pn_ui_landscape()){
        if(s==PN_OK)s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_button(font,frame,st_inh?"已跟随全局":"恢复全局",292,592,436,72,st_inh?PN_W_DISABLED:0u);
        if(s==PN_OK)s=pn_font_size(font,25);
        if(s==PN_OK)s=pn_w_button(font,frame,"应用到本书",748,592,436,72,PN_W_SELECTED);
    }else{
        if(s==PN_OK)s=pn_font_size(font,28);
        if(s==PN_OK)s=pn_w_button(font,frame,st_inh?"已跟随全局":"恢复全局排版",PN_UI_MARGIN,APPLY_Y,244,APPLY_H,st_inh?PN_W_DISABLED:0u);
        if(s==PN_OK)s=pn_font_size(font,30);
        if(s==PN_OK)s=pn_w_button(font,frame,"应用到本书",292,APPLY_Y,360,APPLY_H,PN_W_SELECTED);
    }
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
/* 半屏实时阅读线微调卡（参考图7）：上半屏实时渲染当前书页正文，下半屏 y=616..1216 叠画控制卡。
 * Live half-screen reading-line micro-editor: top half shows live prose, bottom half y=616..1216 paints controls. */
#define GSHEET_Y 616
#define GSHEET_STYLE_Y 698
#define GSHEET_STYLE_H 82
#define GSHEET_ROW0_Y 788
#define GSHEET_ROW_H 106
#define GSHEET_ROW_PITCH 110
// 操作与调整区域同栏，返回不提交。/ Keep actions below the adjustments and leave Back non-committing.
enum { GUIDE_ACTION_H=60, GUIDE_ACTION_W=292, GUIDE_ACTION_GAP=20 };
static int guide_action_x(void){return pn_ui_landscape()?588:40;}
static int guide_action_y(void){return pn_ui_landscape()?602:1148;}
static pn_status_t guide_actions(pn_font_t *font,pn_frame_t *frame,bool panel){
    int x=guide_action_x(),y=guide_action_y();
    pn_status_t s=pn_font_size(font,25);
    if(s==PN_OK)s=pn_w_button(font,frame,"用全局",x,y,GUIDE_ACTION_W,GUIDE_ACTION_H,0);
    if(s==PN_OK)s=pn_w_button(font,frame,panel?"完成":"保存",x+GUIDE_ACTION_W+GUIDE_ACTION_GAP,y,GUIDE_ACTION_W,GUIDE_ACTION_H,PN_W_SELECTED);
    return s;
}
// 关闭时禁用全部微调，实线禁用线段与间隔。/ Disable adjustments when off and dash controls for solid lines.
static bool guide_row_enabled(const pn_style_ui_t *u,unsigned row){
    return pn_typeset_guide_enabled(&u->draft,row);
}
static pn_status_t guide_stepper(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,bool choice,bool dimmed,int x,int y){
    pn_w_round_fill(frame,x,y,CELL_W,GSHEET_ROW_H,12,PN_UI_PAPER);
    pn_w_round_stroke(frame,x,y,CELL_W,GSHEET_ROW_H,12,1.5f,dimmed?11:8);
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,label,x+12,y+28,CELL_W-24,PN_ALIGN_CENTER,dimmed?9:PN_UI_MUTED,false);
    int by=y+36,lx=x+8,rx=x+CELL_W-8-82;
    pn_w_round_fill(frame,lx,by,82,62,10,dimmed?14:PN_UI_SELECT);
    pn_w_round_stroke(frame,lx,by,82,62,10,1.0f,dimmed?11:PN_UI_INK);
    pn_w_icon(frame,choice?PN_ICON_BACK:PN_ICON_MINUS,lx+28,by+18,26,dimmed?9:PN_UI_INK);
    pn_w_round_fill(frame,rx,by,82,62,10,dimmed?14:PN_UI_SELECT);
    pn_w_round_stroke(frame,rx,by,82,62,10,1.0f,dimmed?11:PN_UI_INK);
    pn_w_icon(frame,choice?PN_ICON_CHEVRON:PN_ICON_PLUS,rx+28,by+18,26,dimmed?9:PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,value,lx+82,by+41,rx-(lx+82),PN_ALIGN_CENTER,dimmed?9:PN_UI_INK,!dimmed);
    return s;
}
static pn_status_t paint_guide_sheet(void *ctx,pn_font_t *font,pn_font_t *metadata,pn_frame_t *frame){
    (void)metadata;pn_style_ui_t *u=ctx;if(!u || !font || !font->impl || !frame || !frame->pixels)return PN_INVALID;
    int original=font->pixels;
    bool indep=!style_is_inherited(u);
    static const unsigned style_vals[4]={0,3,1,2};
    static const char *const style_labels[4]={"关闭","实线","虚线","点线"};
    static const char *const shades[4]={"浅","中","深","黑"};
    char val[32];
    bool off=!guide_row_enabled(u,0),dash_active=guide_row_enabled(u,1);
    if(frame->width==1216 && frame->height==684){
        // 横屏右侧半屏实时控制面板（左侧保留当前书页实时正文）。/ Landscape right-side live reading-line control panel.
        const int px=568;
        pn_frame_rect(frame,px,0,1216-px,684,PN_UI_PAPER);
        pn_frame_rect(frame,px,0,2,684,PN_UI_INK);
        pn_w_icon(frame,PN_ICON_BACK,px+20,24,28,PN_UI_INK);
        pn_status_t s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,u->guide_from_panel?"返回":"取消",px+50,47,76,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,25);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,"阅读线微调",px+128,36,392,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,17);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,u->guide_from_panel?"本书排版草稿":indep?"当前：本书独立":"当前：跟随全局",px+128,63,392,PN_ALIGN_CENTER,indep?PN_UI_INK:PN_UI_MUTED,indep);
        if(s==PN_OK)s=guide_actions(font,frame,u->guide_from_panel);
        pn_frame_rect(frame,px+20,76,1216-px-40,1,12);
        for(unsigned i=0;i<4 && s==PN_OK;i++){
            int sx=588+(int)i*156,sw=144,sy=94,sh=78;
            bool active=u->draft.reading_line==style_vals[i];
            pn_w_round_fill(frame,sx,sy,sw,sh,12,active?PN_UI_INK:PN_UI_PAPER);
            pn_w_round_stroke(frame,sx,sy,sw,sh,12,active?2.0f:1.5f,active?PN_UI_INK:8);
            uint8_t lc=active?PN_UI_PAPER:PN_UI_INK;
            int ly=sy+22;
            if(style_vals[i]==3)pn_frame_rect(frame,sx+22,ly,sw-44,2,lc);
            else if(style_vals[i]==1){for(int dx=sx+20;dx<sx+sw-20;dx+=18){int seg=10;if(dx+seg>sx+sw-20)seg=sx+sw-20-dx;pn_frame_rect(frame,dx,ly,seg,2,lc);}}
            else if(style_vals[i]==2){for(int dx=sx+22;dx<sx+sw-22;dx+=10)pn_frame_rect(frame,dx,ly,3,2,lc);}
            else pn_frame_rect(frame,sx+50,ly,sw-100,2,active?12:10);
            s=pn_font_size(font,23);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,style_labels[i],sx+6,sy+60,sw-12,PN_ALIGN_CENTER,active?PN_UI_PAPER:PN_UI_INK,active);
        }
        snprintf(val,sizeof val,"%d px",pn_style_guide_thickness(&u->draft));
        if(s==PN_OK)s=guide_stepper(font,frame,"粗细",val,false,off,588,188);
        if(s==PN_OK)s=guide_stepper(font,frame,"深浅",shades[u->draft.reading_line_shade<4?u->draft.reading_line_shade:0],true,off,900,188);
        snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_dash(&u->draft));
        if(s==PN_OK)s=guide_stepper(font,frame,"线段长度",val,false,!dash_active,588,308);
        snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_gap(&u->draft));
        if(s==PN_OK)s=guide_stepper(font,frame,"线段间隔",val,false,!dash_active,900,308);
        snprintf(val,sizeof val,"%+d px",(int)u->draft.reading_line_offset);
        if(s==PN_OK)s=guide_stepper(font,frame,"上下偏移",val,false,off,588,428);
        if(s==PN_OK)s=guide_stepper(font,frame,"对齐范围",u->draft.reading_line_follow?"跟随字体":"通栏固定",true,off,900,428);
        if(s==PN_OK)s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,u->notice?u->notice:u->guide_from_panel?"完成后回到排版，点「应用到本书」保存":"实时预览左侧书页 · 点下方「保存」生效",588,588,612,PN_ALIGN_CENTER,u->notice?PN_UI_INK:PN_UI_MUTED,u->notice!=NULL);
        pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
    }
    pn_frame_rect(frame,0,GSHEET_Y,684,1216-GSHEET_Y,PN_UI_PAPER);
    pn_frame_rect(frame,0,GSHEET_Y,684,2,PN_UI_INK);
    // 顶栏只显示导航与范围。/ Header shows navigation and scope only.
    pn_w_icon(frame,PN_ICON_BACK,32,GSHEET_Y+24,28,PN_UI_INK);
    pn_status_t s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,u->guide_from_panel?"返回":"取消",62,GSHEET_Y+47,82,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"阅读线微调",148,GSHEET_Y+36,388,PN_ALIGN_CENTER,PN_UI_INK,true);
    if(s==PN_OK)s=pn_font_size(font,18);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,u->guide_from_panel?"本书排版草稿":indep?"当前：本书独立排版":"当前：跟随全局 · 保存转为本书独立",148,GSHEET_Y+64,388,PN_ALIGN_CENTER,indep?PN_UI_INK:PN_UI_MUTED,indep);
    if(s==PN_OK)s=guide_actions(font,frame,u->guide_from_panel);
    pn_frame_rect(frame,32,GSHEET_Y+76,620,1,12);
    // 第一行：四档样式卡（关闭/实线/虚线/点线），带实时线条图例。/ Row 1: 4 style pills (Off/Solid/Dashed/Dotted) with inline line previews.
    for(unsigned i=0;i<4 && s==PN_OK;i++){
        int sx=32+(int)i*158,sw=146;
        bool active=u->draft.reading_line==style_vals[i];
        pn_w_round_fill(frame,sx,GSHEET_STYLE_Y,sw,GSHEET_STYLE_H,12,active?PN_UI_INK:PN_UI_PAPER);
        pn_w_round_stroke(frame,sx,GSHEET_STYLE_Y,sw,GSHEET_STYLE_H,12,active?2.0f:1.5f,active?PN_UI_INK:8);
        uint8_t lc=active?PN_UI_PAPER:PN_UI_INK;
        int ly=GSHEET_STYLE_Y+24;
        if(style_vals[i]==3)pn_frame_rect(frame,sx+24,ly,sw-48,2,lc);
        else if(style_vals[i]==1){for(int dx=sx+22;dx<sx+sw-22;dx+=18){int seg=10;if(dx+seg>sx+sw-22)seg=sx+sw-22-dx;pn_frame_rect(frame,dx,ly,seg,2,lc);}}
        else if(style_vals[i]==2){for(int dx=sx+24;dx<sx+sw-24;dx+=10)pn_frame_rect(frame,dx,ly,3,2,lc);}
        else pn_frame_rect(frame,sx+54,ly,sw-108,2,active?12:10);
        s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,style_labels[i],sx+6,GSHEET_STYLE_Y+64,sw-12,PN_ALIGN_CENTER,active?PN_UI_PAPER:PN_UI_INK,active);
    }
    // 2×3 微调格：粗细/深浅、长度/间隔、偏移/对齐方式。/ 2x3 micro-editor grid: thickness/shade, dash/gap, offset/follow.
    snprintf(val,sizeof val,"%d px",pn_style_guide_thickness(&u->draft));
    if(s==PN_OK)s=guide_stepper(font,frame,"粗细",val,false,off,32,GSHEET_ROW0_Y);
    if(s==PN_OK)s=guide_stepper(font,frame,"深浅",shades[u->draft.reading_line_shade<4?u->draft.reading_line_shade:0],true,off,352,GSHEET_ROW0_Y);
    snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_dash(&u->draft));
    if(s==PN_OK)s=guide_stepper(font,frame,"线段长度",val,false,!dash_active,32,GSHEET_ROW0_Y+GSHEET_ROW_PITCH);
    snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_gap(&u->draft));
    if(s==PN_OK)s=guide_stepper(font,frame,"线段间隔",val,false,!dash_active,352,GSHEET_ROW0_Y+GSHEET_ROW_PITCH);
    snprintf(val,sizeof val,"%+d px",(int)u->draft.reading_line_offset);
    if(s==PN_OK)s=guide_stepper(font,frame,"上下偏移",val,false,off,32,GSHEET_ROW0_Y+GSHEET_ROW_PITCH*2);
    if(s==PN_OK)s=guide_stepper(font,frame,"对齐范围",u->draft.reading_line_follow?"跟随字体":"通栏固定",true,off,352,GSHEET_ROW0_Y+GSHEET_ROW_PITCH*2);
    if(s==PN_OK)s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,u->notice?u->notice:u->guide_from_panel?"完成后回到排版，点「应用到本书」保存":"实时预览上方书页 · 点下方「保存」生效",32,1138,620,PN_ALIGN_CENTER,u->notice?PN_UI_INK:PN_UI_MUTED,u->notice!=NULL);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
static pn_status_t present_guide_sheet(pn_style_ui_t *u,uint64_t now,pn_reader_present_fn present,void *ctx){
    u->preview=false;u->presented=false;
    pn_status_t s=preview_sheet(u,paint_guide_sheet,now,present,ctx);
    if(confirmed(u)){u->did_preview=true;u->presented=true;}
    return s;
}
pn_status_t pn_style_ui_present(pn_style_ui_t *u,pn_reader_present_fn present,void *ctx){
    if(!u || !u->active || !live(u))return PN_INVALID;
    if(u->guide_sheet)return present_guide_sheet(u,0,present,ctx);
    u->preview=false;u->presented=false;pn_status_t status=overlay(u,pn_style_ui_render,present,ctx);u->presented=status==PN_OK;return status;
}
pn_status_t pn_style_ui_open(pn_style_ui_t *u,pn_reader_app_t *reader,pn_reader_present_fn present,void *ctx){
    if(!u || !reader || !reader->impl)return PN_INVALID;
    memset(u,0,sizeof *u);u->reader=reader;u->sbar_pick_slot=-1;pn_status_t status=pn_reader_app_style_get(reader,&u->draft);if(status!=PN_OK)return status;u->active=true;return pn_style_ui_present(u,present,ctx);
}
// 与字体和壁纸共用静态等待视觉；不修改阅读像素或校验流程。/ Share static busy visuals with fonts and wallpaper without changing reading pixels or validation.
static pn_status_t busy_paint(void *ctx,pn_font_t *font,pn_font_t *metadata,pn_frame_t *frame){
    (void)ctx;(void)metadata;pn_frame_clear(frame,PN_UI_PAPER);
    pn_status_t s=pn_w_header(font,frame,"","排版设置",NULL);
    return s==PN_OK?pn_w_loading(font,frame,"正在重新排版","正在准备阅读页面，请稍候",-1,-1):s;
}
static pn_status_t capture_book_layout(void *ctx,pn_layout_profile_t *v){
    pn_style_ui_t *u=ctx;
    v->style=u->draft;v->bars=pn_status_bar_active();
    char directory[PN_FONT_REFERENCE_PATH_MAX];
    return u->epub?pn_epub_app_fonts_get(u->epub,&v->fonts,directory,sizeof directory):
        pn_reader_app_fonts_get(u->reader,&v->fonts,directory,sizeof directory);
}
pn_status_t pn_style_ui_event(pn_style_ui_t *u,int command,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!u || !u->active || !live(u))return PN_INVALID;
    if(!u->presented && command!=PN_SUI_RETRY)return PN_BUSY;
    if(u->epub && (command==PN_SUI_COMIC_OPTIONS || u->comic_options)){
        if(command==PN_SUI_COMIC_OPTIONS){
            if(!u->comic_options){
                u->old_comic=u->draft.comic;u->old_tone=u->draft.comic_tone;u->old_hide=u->draft.hide_images;
                u->comic_options=true;
                (void)pn_epub_app_comic_preview(u->epub,&u->comic_gray,&u->comic_w,&u->comic_h);
            }
        }else if(command==PN_SUI_CANCEL || command==PN_SUI_BACK_MAIN || command==PN_SUI_APPLY){
            if(command==PN_SUI_CANCEL){
                u->draft.comic=u->old_comic;u->draft.comic_tone=u->old_tone;u->draft.hide_images=u->old_hide;
            }
            comic_release(u);
            if(command==PN_SUI_APPLY)return pn_style_ui_event(u,command,now,present,ctx);
        }else if(command>=PN_SUI_TONE_PRESET && command<PN_SUI_TONE_ADJUST+6){
            int v[3];comic_values(&u->draft,v);
            int k=command-PN_SUI_TONE_ADJUST;
            if(k< -1){
                int preset=command-PN_SUI_TONE_PRESET;
                u->draft.comic&=~PN_COMIC_ORIGINAL;
                if(!preset)u->draft.comic|=PN_COMIC_ORIGINAL;
                u->draft.comic_tone=preset?(uint16_t)(preset-1):0;
            }else{
                if(k>=0){
                    int i=k/2,low=i==2?-5:0;
                    v[i]+=(k&1)?1:-1;
                    if(v[i]<low || v[i]>low+10)return PN_OK;
                }
                comic_custom(&u->draft,v);
            }
            // 等输入队列排空再提交最新草稿 / Coalesce queued changes before presenting the latest draft.
            u->comic_dirty=true;return PN_OK;
        }else if(command==PN_SUI_RESET){
            u->draft.comic&=PN_COMIC_ON;u->draft.comic_tone=0;u->draft.hide_images=0;
        }else if(command>=PN_SUI_COMIC_ROW && command<PN_SUI_COMIC_ROW+5){
            comic_change(u,command-PN_SUI_COMIC_ROW);
            if(command==PN_SUI_COMIC_ROW+2)u->draft.comic_tone=0;
        }else if(command!=PN_SUI_RETRY)return PN_EMPTY;
        u->comic_dirty=false;
        return pn_style_ui_present(u,present,ctx);
    }
    if(u->profiles.active || command==PN_LPICK_OPEN){
        pn_book_id_t book;
        pn_status_t s=u->epub?pn_epub_app_identity(u->epub,&book):pn_reader_app_identity(u->reader,&book);
        if(s!=PN_OK)return s;
        pn_style_font_picker_t *p=&u->font_picker;
        s=pn_layout_picker_event(&u->profiles,command==PN_SUI_CANCEL?PN_LPICK_BACK:command,
            p->pool,p->state,p->root,p->images,&book,capture_book_layout,u,&u->profile_reload);
        if(u->profile_reload)return PN_OK;
        pn_status_t shown=pn_style_ui_present(u,present,ctx);return shown!=PN_OK?shown:s;
    }
    if(command==PN_SUI_FORM)u->more=false;
    if(command==PN_SUI_RETRY || command==PN_SUI_FORM)return u->guide_sheet?present_guide_sheet(u,now,present,ctx):pn_style_ui_present(u,present,ctx);
    pn_status_t status=PN_OK;u->notice=NULL;
    if(u->guide_sheet){
        if(u->guide_from_panel && (command==PN_SUI_CANCEL || command==PN_SUI_APPLY)){
            u->guide_sheet=false;u->guide_from_panel=false;u->guide_restored_global=false;
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_APPLY){
            pn_style_t global;
            bool clear_to_global=u->guide_restored_global && load_global_style(u,&global)==PN_OK && !memcmp(&u->draft,&global,sizeof global);
            status=clear_to_global?(u->epub?pn_epub_app_style_use_global(u->epub,now,present,ctx):pn_reader_app_style_use_global(u->reader,now,present,ctx)):apply(u,now,present,ctx);
            u->application_failed=status!=PN_OK && confirmed(u);
            if(status==PN_OK){u->guide_sheet=false;u->guide_restored_global=false;u->active=false;return status;}
            u->notice="保存失败，请重试";
            pn_status_t drawn=present_guide_sheet(u,now,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        if(command==PN_SUI_GUIDE_GLOBAL){
            pn_style_t global;
            if(load_global_style(u,&global)==PN_OK){
                u->draft.reading_line=global.reading_line;
                u->draft.reading_line_offset=global.reading_line_offset;
                u->draft.reading_line_shade=global.reading_line_shade;
                u->draft.reading_line_thickness_extra=global.reading_line_thickness_extra;
                u->draft.reading_line_follow=global.reading_line_follow;
                u->draft.reading_line_dash=global.reading_line_dash;
                u->draft.reading_line_gap=global.reading_line_gap;
                u->guide_restored_global=true;
                u->notice=u->guide_from_panel?"已载入全局阅读线":"已载入全局阅读线 · 点下方「保存」生效";
            }else u->notice="无法读取全局阅读线";
            return present_guide_sheet(u,now,present,ctx);
        }
        if(command==PN_SUI_CANCEL){
            status=cancel(u,now,present,ctx);
            if(status==PN_OK){u->guide_sheet=false;u->guide_restored_global=false;u->active=false;return status;}
            return status;
        }
        if(command>=PN_SUI_GUIDE_STYLE && command<PN_SUI_GUIDE_STYLE+4){
            u->draft.reading_line=(uint16_t)(command-PN_SUI_GUIDE_STYLE);
            u->guide_restored_global=false;
            return present_guide_sheet(u,now,present,ctx);
        }
        if(command>=PN_SUI_GUIDE_ADJ && command<PN_SUI_GUIDE_ADJ+12){
            unsigned item=(unsigned)(command-PN_SUI_GUIDE_ADJ)/2;bool up=((command-PN_SUI_GUIDE_ADJ)&1)!=0;
            if(!guide_row_enabled(u,item/2u))return PN_EMPTY;
            pn_style_t next=u->draft;
            switch(item){
                case 0:{int v=(int)next.reading_line_thickness_extra+(up?1:-1);if(v<0 || v>2)status=PN_EMPTY;else next.reading_line_thickness_extra=(uint8_t)v;break;}
                case 1:next.reading_line_shade=(uint16_t)((next.reading_line_shade+(up?1u:3u))%4u);break;
                case 2:{int cur=pn_style_guide_dash(&next);int v=cur+(up?2:-2);if(v<4 || v>40)status=PN_EMPTY;else next.reading_line_dash=(uint8_t)v;break;}
                case 3:{int cur=pn_style_guide_gap(&next);int v=cur+(up?2:-2);if(v<4 || v>40)status=PN_EMPTY;else next.reading_line_gap=(uint8_t)v;break;}
                case 4:{int v=(int)next.reading_line_offset+(up?2:-2);if(v<-8 || v>8)status=PN_EMPTY;else next.reading_line_offset=(int16_t)v;break;}
                default:next.reading_line_follow=next.reading_line_follow?0u:1u;break;
            }
            if(status==PN_OK && pn_style_validate(&next)==PN_OK){u->draft=next;u->guide_restored_global=false;}else status=PN_EMPTY;
            pn_status_t drawn=present_guide_sheet(u,now,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        return PN_EMPTY;
    }
    if(!u->backgrounds && !u->margins && !u->chapter_page && !u->quote_page && !u->status_bar_page && (command==PN_SUI_PREVIEW || command==PN_SUI_APPLY || command==PN_SUI_USE_GLOBAL || (command==PN_SUI_CANCEL && (u->did_preview || u->status_bar_changed)))){
        u->presented=false;status=overlay(u,busy_paint,present,ctx);
        if(status!=PN_OK){(void)pn_style_ui_present(u,present,ctx);return status;}
    }
    if(u->status_bar_page){
        if(command==PN_SUI_CANCEL || command==PN_SUI_SBAR_ACTION+PN_SBAR_UI_BACK){
            if(u->sbar_pick_slot>=0){u->sbar_pick_slot=-1;return pn_style_ui_present(u,present,ctx);}
            u->status_bar_page=false;return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_SBAR_ACTION+PN_SBAR_UI_USE_GLOBAL){
            u->sbar_pick_slot=-1;
            status=u->epub?pn_epub_app_status_bar_use_global(u->epub):pn_reader_app_status_bar_use_global(u->reader);
            if(status==PN_OK){
                u->status_bar_changed=true;
                u->notice="已清除本书独立设置，恢复跟随全局状态栏";
            }else u->notice="恢复全局失败，请重试";
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        if(command>=PN_SUI_SBAR_ACTION && command<=PN_SUI_SBAR_ACTION+PN_SBAR_UI_LAST){
            pn_status_bar_prefs_t next=pn_status_bar_active();
            bool changed=false;
            if(!pn_status_bar_ui_apply(&next,&u->sbar_pick_slot,&u->sbar_step_mult,command-PN_SUI_SBAR_ACTION,&changed))return PN_EMPTY;
            if(changed){
                status=u->epub?pn_epub_app_status_bar_save(u->epub,&next):pn_reader_app_status_bar_save(u->reader,&next);
                if(status==PN_OK){
                    u->status_bar_changed=true;
                    if(u->draft.hide_bars && (!next.enabled || next.position!=PN_SBAR_POS_OFF)){
                        u->draft.hide_bars=0;
                        u->notice="已保存为本书独立状态栏，返回点「应用到本书」恢复显示上下栏";
                    }else{
                        u->notice="已保存为本书独立状态栏（不影响全局与其他书籍）";
                    }
                }else u->notice="保存失败，请重试";
            }
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        return PN_EMPTY;
    }
    if(u->font_picking){
        int pick=command-PN_SUI_FONT_PICK;
        if(command==PN_SUI_CANCEL || pick==PN_STYLE_FONT_BACK){
            pn_style_font_picker_close(&u->font_picker);u->font_picking=false;u->notice=NULL;
        }else if(pick==PN_STYLE_FONT_PREVIOUS || pick==PN_STYLE_FONT_NEXT){
            status=pn_style_font_picker_page(&u->font_picker,pick);
        }else if(pick>=PN_STYLE_FONT_BODY && pick<PN_STYLE_FONT_ROW+6){
            status=PN_OK;
            for(unsigned attempt=0;attempt<2;attempt++){
                if(pick>=PN_STYLE_FONT_ROW)status=u->epub?pn_epub_app_font_room(u->epub,attempt!=0):pn_reader_app_font_room(u->reader,attempt!=0);
                if(status==PN_OK)status=pn_style_font_picker_select(&u->font_picker,&u->draft,u->quote_page,pick);
                if(status!=PN_NO_MEMORY || pick<PN_STYLE_FONT_ROW)break;
            }
            if(status==PN_OK){
                pn_style_font_picker_labels(&u->font_picker,&u->draft);
                pn_style_font_picker_close(&u->font_picker);u->font_picking=false;u->notice=NULL;
            }
        }else return PN_EMPTY;
        if(status!=PN_OK)u->notice="无法读取字体，请重试";
        pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
    }
    if(u->chapter_gallery){
        int page=command-PN_SUI_DESIGN_PICK-PN_CHAPTER_STYLE_COUNT;
        if(page>=0 && page<PN_CHAPTER_PAGES){
            u->chapter_gallery_page=(uint8_t)page;
            return pn_style_ui_present(u,present,ctx);
        }
        if(command>=PN_SUI_DESIGN_PICK && pn_chapter_style_available((unsigned)(command-PN_SUI_DESIGN_PICK)))
            u->draft.chapter_style=(uint8_t)(command-PN_SUI_DESIGN_PICK);
        else if(command!=PN_SUI_CHAPTER_BACK && command!=PN_SUI_CANCEL)return PN_EMPTY;
        u->chapter_gallery=false;
        return pn_style_ui_present(u,present,ctx);
    }
    if(u->chapter_page || u->quote_page){
        if(u->chapter_page && command==PN_SUI_DESIGNS){
            u->chapter_gallery_page=pn_chapter_gallery_page(u->draft.chapter_style);u->chapter_gallery=true;return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_CHAPTER_BACK || command==PN_SUI_CANCEL){
            u->quote_page=false;u->chapter_page=false;
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_STYLE_FONT){
            u->font_picking=true;u->notice=NULL;
            status=pn_style_font_picker_page(&u->font_picker,0);
            if(status!=PN_OK)u->notice="无法读取字体列表";
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        if(command==PN_SUI_CHAPTER_GLOBAL){
            pn_style_t global;
            if(load_global_style(u,&global)==PN_OK){
                if(u->quote_page){
                    u->draft.quote_flags=global.quote_flags;u->draft.quote_face=global.quote_face;u->draft.quote_scale_percent=global.quote_scale_percent;
                    u->draft.quote_font=global.quote_font;pn_style_font_picker_labels(&u->font_picker,&u->draft);
                    u->notice="已载入全局引号格式";
                    return pn_style_ui_present(u,present,ctx);
                }
                u->draft.chapter_scale_percent=global.chapter_scale_percent;
                u->draft.chapter_align=global.chapter_align;
                u->draft.chapter_bold=global.chapter_bold;
                u->draft.chapter_gap=global.chapter_gap;
                u->draft.chapter_style=global.chapter_style;u->draft.chapter_italic=global.chapter_italic;u->draft.chapter_face=global.chapter_face;
                u->draft.chapter_font=global.chapter_font;pn_style_font_picker_labels(&u->font_picker,&u->draft);
                u->notice="已载入全局章节设置 · 点「应用到本书」生效";
            }else u->notice="无法读取全局设置";
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_CHAPTER_RESET){
            if(u->quote_page){
                u->draft.quote_flags=0;u->draft.quote_scale_percent=0;u->draft.quote_face=0;u->draft.quote_font=(pn_book_id_t){0};
                pn_style_font_picker_labels(&u->font_picker,&u->draft);
                return pn_style_ui_present(u,present,ctx);
            }
            u->draft.chapter_scale_percent=0;u->draft.chapter_align=0;u->draft.chapter_bold=0;u->draft.chapter_gap=0;
            u->draft.chapter_style=0;u->draft.chapter_italic=0;u->draft.chapter_face=0;
            u->draft.chapter_font=(pn_book_id_t){0};pn_style_font_picker_labels(&u->font_picker,&u->draft);
            return pn_style_ui_present(u,present,ctx);
        }
        if(command>=PN_SUI_TYPE_ADJ && command<PN_SUI_TYPE_ADJ+16){
            unsigned item=(unsigned)(command-PN_SUI_TYPE_ADJ);
            status=pn_style_adjust_type(&u->draft,item/2,(item&1u)!=0);
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        if(command>=PN_SUI_CHAPTER_ADJ+4 && command<PN_SUI_CHAPTER_ADJ+12){
            unsigned item=(unsigned)(command-PN_SUI_CHAPTER_ADJ)/2;bool up=((command-PN_SUI_CHAPTER_ADJ)&1)!=0;
            pn_style_t next=u->draft;
            switch(item){
                case 2:{int cur=next.chapter_scale_percent?(int)next.chapter_scale_percent:125;int v=cur+(up?5:-5);if(v<100 || v>180)status=PN_EMPTY;else next.chapter_scale_percent=(uint8_t)v;break;}
                case 3:next.chapter_align=(uint8_t)((next.chapter_align+(up?1u:3u))%4u);break;
                case 4:next.chapter_bold=next.chapter_bold?0u:1u;break;
                case 5:next.chapter_gap=(uint8_t)((next.chapter_gap+(up?1u:3u))%4u);break;
                default:return PN_EMPTY;
            }
            if(status==PN_OK && pn_style_validate(&next)==PN_OK)u->draft=next;else status=PN_EMPTY;
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        if(command==PN_SUI_PREVIEW || command==PN_SUI_APPLY){
            u->presented=false;status=overlay(u,busy_paint,present,ctx);
            if(status!=PN_OK){(void)pn_style_ui_present(u,present,ctx);return status;}
            if(command==PN_SUI_PREVIEW){status=preview(u,now,present,ctx);if(confirmed(u)){u->preview=true;u->did_preview=true;u->presented=true;return status;}}
            else{status=apply(u,now,present,ctx);u->application_failed=status!=PN_OK && confirmed(u);if(status==PN_OK){pn_background_gallery_close(&u->gallery);u->active=false;return status;}}
            if(status!=PN_OK && status!=PN_EMPTY)u->notice="操作失败，草稿保留";
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        return PN_EMPTY;
    }
    if(u->margins){
        if(command==PN_SUI_MARGINS_BACK || command==PN_SUI_CANCEL){
            u->margins=false;
            if(!u->margins_from_bg){u->backgrounds=false;pn_background_gallery_close(&u->gallery);}
            u->margins_from_bg=false;
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_MARGINS_RESET){
            u->draft.hide_bars=0;u->draft.explicit_edges=0;u->draft.margin_top=0;u->draft.margin_bottom=0;pn_style_set_margins_lr(&u->draft,32);
            u->draft.bg_margin_top=0;u->draft.bg_margin_bottom=0;u->draft.bg_margin_left=0;u->draft.bg_margin_right=0;
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_MARGINS_GLOBAL){
            pn_style_t global;
            if(load_global_style(u,&global)==PN_OK){
                u->draft.hide_bars=global.hide_bars;
                u->draft.margin=global.margin;
                u->draft.margin_right_delta=global.margin_right_delta;
                u->draft.explicit_edges=global.explicit_edges;
                u->draft.margin_top=global.margin_top;
                u->draft.margin_bottom=global.margin_bottom;
                u->draft.bg_margin_top=global.bg_margin_top;
                u->draft.bg_margin_bottom=global.bg_margin_bottom;
                u->draft.bg_margin_left=global.bg_margin_left;
                u->draft.bg_margin_right=global.bg_margin_right;
                u->notice="已载入全局边距 · 点「应用到本书」生效";
            }else u->notice="无法读取全局设置";
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_TOGGLE_BARS){
            pn_style_t next=u->draft;next.hide_bars=next.hide_bars?0:1;
            if(pn_style_validate(&next)==PN_OK)u->draft=next;else status=PN_EMPTY;
            return pn_style_ui_present(u,present,ctx);
        }
        if(command>=PN_SUI_MARGIN_STEP && command<PN_SUI_MARGIN_STEP+3){
            u->margin_step_mult=pn_margin_step_select(u->margin_step_mult,(unsigned)(command-PN_SUI_MARGIN_STEP));
            return pn_style_ui_present(u,present,ctx);
        }
        if(command>=PN_SUI_MARGIN_ADJ && command<PN_SUI_MARGIN_ADJ+16){
            unsigned item=(unsigned)(command-PN_SUI_MARGIN_ADJ)/2;bool up=((command-PN_SUI_MARGIN_ADJ)&1)!=0;
            int step=2*pn_margin_step_mult(u->margin_step_mult),delta=up?step:-step;
            pn_style_t next=u->draft;
            if(!pn_style_adjust_margin(&next,item,delta))status=PN_EMPTY;
            if(status==PN_OK && pn_style_validate(&next)==PN_OK)u->draft=next;else status=PN_EMPTY;
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        if(command==PN_SUI_PREVIEW || command==PN_SUI_APPLY){
            u->presented=false;status=overlay(u,busy_paint,present,ctx);
            if(status!=PN_OK){(void)pn_style_ui_present(u,present,ctx);return status;}
            if(command==PN_SUI_PREVIEW){status=preview(u,now,present,ctx);if(confirmed(u)){u->preview=true;u->did_preview=true;u->presented=true;return status;}}
            else{status=apply(u,now,present,ctx);u->application_failed=status!=PN_OK && confirmed(u);if(status==PN_OK){pn_background_gallery_close(&u->gallery);u->active=false;return status;}}
            if(status!=PN_OK && status!=PN_EMPTY)u->notice="操作失败，草稿保留";
            pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
        }
        return PN_EMPTY;
    }
    if(u->backgrounds){
        if(command==PN_SUI_MARGINS){u->margins=true;u->margins_from_bg=true;return pn_style_ui_present(u,present,ctx);}
        if(command==PN_SUI_BG_GLOBAL){
            pn_style_t global;
            if(load_global_style(u,&global)==PN_OK){
                u->draft.background=global.background;
                memcpy(u->draft.background_name,global.background_name,sizeof u->draft.background_name);
                u->draft.background_identity=global.background_identity;
                u->backgrounds=false;u->selected=11;
                u->notice="已载入全局阅读背景 · 点「应用到本书」生效";
                pn_background_gallery_close(&u->gallery);
            }else u->notice="无法读取全局背景";
            return pn_style_ui_present(u,present,ctx);
        }
        if(command==PN_SUI_BACKGROUND_BACK || command==PN_SUI_CANCEL)u->backgrounds=false;
        else if(command>=PN_SUI_BACKGROUND_ITEM && command<=PN_SUI_BACKGROUND_ITEM+PN_READING_BACKGROUND_LEGACY_MAX && pn_reading_background_resolve((unsigned)(command-PN_SUI_BACKGROUND_ITEM))==(unsigned)(command-PN_SUI_BACKGROUND_ITEM)){field_set(&u->draft,11,(unsigned)(command-PN_SUI_BACKGROUND_ITEM));u->backgrounds=false;u->selected=11;}
        else if(command==PN_SUI_BACKGROUND_PREVIOUS || command==PN_SUI_BACKGROUND_NEXT){bool previous=command==PN_SUI_BACKGROUND_PREVIOUS;if(!pn_background_gallery_can_page(&u->gallery,previous))return PN_EMPTY;status=pn_background_gallery_page(&u->gallery,previous);}
        else if(command>=PN_SUI_BACKGROUND_EXTERNAL && command<PN_SUI_BACKGROUND_EXTERNAL+6){
            u->presented=false;status=overlay(u,busy_paint,present,ctx);
            if(status==PN_OK)status=pn_background_gallery_choose(&u->gallery,(unsigned)(command-PN_SUI_BACKGROUND_EXTERNAL),&u->draft);
            if(status==PN_OK){u->backgrounds=false;u->selected=11;}else u->notice="背景未能读取，请重试";
        }else return PN_EMPTY;
        if(!u->backgrounds)pn_background_gallery_close(&u->gallery);
        return pn_style_ui_present(u,present,ctx);
    }
    if(command==PN_SUI_MARGINS){u->margins=true;u->margins_from_bg=false;return pn_style_ui_present(u,present,ctx);}
    if(command==PN_SUI_GUIDE){
        u->guide_sheet=true;u->guide_from_panel=true;
        status=present_guide_sheet(u,now,present,ctx);
        if(!u->presented){
            u->guide_sheet=false;u->guide_from_panel=false;
            (void)pn_style_ui_present(u,present,ctx);
        }
        return status;
    }
    if(command==PN_SUI_CHAPTER || command==PN_SUI_QUOTE){
        u->chapter_page=command==PN_SUI_CHAPTER;u->quote_page=command==PN_SUI_QUOTE;
        pn_style_font_picker_labels(&u->font_picker,&u->draft);return pn_style_ui_present(u,present,ctx);
    }
    if(command==PN_SUI_STATUS_BAR){u->status_bar_page=true;u->sbar_pick_slot=-1;u->sbar_step_mult=1;return pn_style_ui_present(u,present,ctx);}
    if(command>=PN_SUI_TAB && command<PN_SUI_TAB+PN_TYPESET_TAB_COUNT){
        uint8_t next=(uint8_t)(command-PN_SUI_TAB);
        if(u->tab==next)return PN_OK;
        u->tab=next;return pn_style_ui_present(u,present,ctx);
    }
    if(command==PN_SETUI_COLUMN_SINGLE || command==PN_SETUI_COLUMN_DUAL || command==PN_SETUI_GUTTER_DEC || command==PN_SETUI_GUTTER_INC || (command>=PN_SETUI_DIVIDER && command<=PN_SETUI_DIVIDER+2)){
        pn_landscape_prefs_t lp=pn_landscape_prefs_active();
        if(command==PN_SETUI_COLUMN_SINGLE)lp.columns=PN_LAND_COL_SINGLE;
        else if(command==PN_SETUI_COLUMN_DUAL)lp.columns=PN_LAND_COL_DUAL;
        else if(command==PN_SETUI_GUTTER_DEC || command==PN_SETUI_GUTTER_INC){
            int g=(int)lp.gutter_px+(command==PN_SETUI_GUTTER_INC?(int)PN_LAND_GUTTER_STEP:-(int)PN_LAND_GUTTER_STEP);
            if(g<(int)PN_LAND_GUTTER_MIN)g=(int)PN_LAND_GUTTER_MIN;
            if(g>(int)PN_LAND_GUTTER_MAX)g=(int)PN_LAND_GUTTER_MAX;
            lp.gutter_px=(uint16_t)(g&~1);
        }else lp.divider_style=(uint8_t)(command-PN_SETUI_DIVIDER);
        pn_landscape_prefs_set_active(&lp);
        if(u->font_picker.state && u->font_picker.root)(void)pn_landscape_prefs_save_dir(u->font_picker.state,u->font_picker.root,&lp);
        u->status_bar_changed=true;
        return pn_style_ui_present(u,present,ctx);
    }
    if(command==PN_SUI_DIRECTION){u->draft.vertical=!u->draft.vertical;return pn_style_ui_present(u,present,ctx);}
    if(command==PN_SUI_DIRECTION_H || command==PN_SUI_DIRECTION_V){
        bool vertical=(command==PN_SUI_DIRECTION_V);
        if(u->draft.vertical==vertical)return PN_OK;
        u->draft.vertical=vertical;return pn_style_ui_present(u,present,ctx);
    }
    if(command==PN_SUI_TOGGLE_BARS){
        pn_style_t next=u->draft;next.hide_bars=next.hide_bars?0:1;
        if(pn_style_validate(&next)==PN_OK)u->draft=next;else status=PN_EMPTY;
        pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
    }
    if(command==PN_SUI_BACKGROUND){
        pn_pool_t *pool=NULL;pn_media_t *media=NULL;status=u->epub?pn_epub_app_paper_context(u->epub,&pool,&media):pn_reader_app_paper_context(u->reader,&pool,&media);
        if(status==PN_OK)status=pn_background_gallery_open(&u->gallery,pool,media);
        if(status!=PN_OK){u->notice="图库暂不可用，请重试";return pn_style_ui_present(u,present,ctx);}
        u->backgrounds=true;return pn_style_ui_present(u,present,ctx);
    }
    if(command==PN_SUI_FONTS){if(u->application_failed){u->notice="请先应用或取消排版";(void)pn_style_ui_present(u,present,ctx);return PN_BUSY;}if(u->did_preview){status=cancel(u,now,present,ctx);if(status!=PN_OK)return status;u->did_preview=false;}u->request_fonts=true;return PN_OK;}
    if(command>=PN_SUI_FIELD && command<PN_SUI_FIELD+PN_SUI_FIELDS*2){
        static const unsigned steps[]={2,5,5,1,5,2,1,2,1,1,1,1,1},minimum[]={28,100,0,0,0,16,0,0,0,0,0,0,0},maximum[]={PN_STYLE_BODY_MAX_PIXELS,220,100,2,70,80,3,16,3,PN_WEIGHT_MAX-PN_WEIGHT_MIN,3,8,1};
        unsigned field=(unsigned)(command-PN_SUI_FIELD)/2;bool up=(command-PN_SUI_FIELD)&1;unsigned v=field_value(&u->draft,field);u->selected=field;u->more=false;
        // 页边距只有窄/中/宽三档。/ Margins have just three levels: narrow, medium and wide.
        // 左右切换的档位项（边距、阅读线、深浅、字重、清晰度）首尾循环，不在两端卡住；数值项仍在上下限停住。
        // Option fields switched with left/right (margin, reading line, shade, weight, sharpness) wrap around instead of sticking at either end; numeric fields still stop at their limits.
        if(field==5){unsigned level=v<=20?0u:v<=32?1u:2u;static const unsigned margins[3]={20,32,48};level=up?(level+1u)%3u:(level+2u)%3u;pn_style_set_margins_lr(&u->draft,(int)margins[level]);}
        else if(field==11){unsigned slot=0;while(slot<PN_READING_BACKGROUND_COUNT && pn_reading_background_id(slot)!=pn_reading_background_resolve(v))slot++;slot=up?(slot+1u)%(PN_READING_BACKGROUND_COUNT+1u):(slot+PN_READING_BACKGROUND_COUNT)%(PN_READING_BACKGROUND_COUNT+1u);field_set(&u->draft,field,pn_reading_background_id(slot));}
        else if(field==12 && u->epub && (up || (u->draft.comic&PN_COMIC_ON))){
            comic_change(u,0);
        }
        else if(field==6 || field==8 || field==10 || field==12){unsigned span=maximum[field]-minimum[field]+1u,offset=v-minimum[field];offset=up?(offset+1u)%span:(offset+span-1u)%span;field_set(&u->draft,field,minimum[field]+offset);}
        else{
        if(up && v+steps[field]<=maximum[field])v+=steps[field];else if(!up && v>=minimum[field]+steps[field])v-=steps[field];else status=PN_EMPTY;
        field_set(&u->draft,field,v);}
    }else if(command==PN_SUI_SOURCE_LAYOUT && u->epub && !pn_epub_app_is_cbz(u->epub)){
        u->draft.simple_epub^=1;
    }else if(command==PN_SUI_INDENT){u->draft.indent_em=u->draft.indent_em?0:2;u->selected=3;
    }else if(command==PN_SUI_MORE){u->more=false;u->selected=4;
    }else if(command==PN_SUI_BACK_MAIN){u->more=false;u->selected=0;
    }else if(command==PN_SUI_RESET){u->draft=pn_style_default(PN_STYLE_DEFAULT_PIXELS);
    }else if(command==PN_SUI_USE_GLOBAL){
        if(u->font_picker.state && u->font_picker.root){
            pn_book_id_t book;status=u->epub?pn_epub_app_identity(u->epub,&book):pn_reader_app_identity(u->reader,&book);
            if(status==PN_OK)status=pn_layout_follow_global(u->font_picker.state,u->font_picker.root,&book);
            if(status==PN_OK){u->profile_reload=true;return PN_OK;}
            if(status!=PN_EMPTY){u->notice="恢复全局排版失败，请重试";(void)pn_style_ui_present(u,present,ctx);return status;}
        }
        status=u->epub?pn_epub_app_style_use_global(u->epub,now,present,ctx):pn_reader_app_style_use_global(u->reader,now,present,ctx);
        if(status==PN_OK){u->active=false;return status;}
        u->application_failed=confirmed(u);
    }else if(command==PN_SUI_SAVE_GLOBAL){
        status=u->epub?pn_epub_app_style_save_global(u->epub,&u->draft):pn_reader_app_style_save_global(u->reader,&u->draft);
        u->notice=status==PN_OK?"已设为全局默认（新书自动生效）":status==PN_UNSUPPORTED?"无状态目录，无法保存全局默认":"保存全局默认失败，请重试";
        pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
    }else if(command>=PN_SUI_PRESET && command<PN_SUI_PRESET+3){
        const preset_t *chosen=&presets[command-PN_SUI_PRESET];
        u->draft.pixels=(uint16_t)chosen->pixels;u->draft.line_percent=(uint16_t)chosen->line;u->draft.gap_percent=(uint16_t)chosen->gap;u->draft.indent_em=(uint16_t)chosen->indent;pn_style_set_margins_lr(&u->draft,(int)chosen->margin);u->draft.tracking_percent=0;
    }else if(command==PN_SUI_PREVIEW){status=preview(u,now,present,ctx);if(confirmed(u)){u->preview=true;u->did_preview=true;u->presented=true;return status;}}
    else if(command==PN_SUI_APPLY){status=apply(u,now,present,ctx);u->application_failed=status!=PN_OK && confirmed(u);if(status==PN_OK){u->active=false;return status;}}
    else if(command==PN_SUI_CANCEL){
        status=(!u->did_preview && u->status_bar_changed)
            ?(u->epub?pn_epub_app_relayout_chrome(u->epub,now,present,ctx):pn_reader_app_relayout_chrome(u->reader,now,present,ctx))
            :cancel(u,now,present,ctx);
        if(status==PN_OK){u->active=false;return status;}
    }
    else status=PN_INVALID;
    if(u->epub && (u->draft.comic&PN_COMIC_ON) && (command==PN_SUI_PREVIEW || command==PN_SUI_APPLY) && status==PN_EMPTY)
        u->notice="未找到可显示的图片";
    else if(status!=PN_OK && status!=PN_EMPTY)u->notice="操作失败，草稿保留";
    pn_status_t drawn=pn_style_ui_present(u,present,ctx);return drawn!=PN_OK?drawn:status;
}
int pn_style_ui_hit(const pn_style_ui_t *u,int x,int y){
    int lw=pn_ui_width(),lh=pn_ui_height();
    if(!u || !u->active || x<0 || x>=lw || y<0 || y>=lh)return -1;
    if(u->comic_options){
        if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_BACK_MAIN;
        x-=lh==684?COMIC_LAND_X:COMIC_PORT_X;y-=lh==684?COMIC_LAND_Y:COMIC_PORT_Y;
        int width=lh==684?640:628;
        if(x<0 || x>=width-8 || y<0 || y>=6*COMIC_PITCH)return -1;
        int row=y/COMIC_PITCH;
        if(y%COMIC_PITCH>=(row==5?74:72))return -1;
        if(!row)return x%(width/5)<width/5-8?PN_SUI_TONE_PRESET+x/(width/5):-1;
        if(row<4){
            x+=640-width;
            {
                int values[3];comic_values(&u->draft,values);
                int n=values[row-1]+(row==3?5:0);
                if((x<528 && n==0) || (x>=544 && n==10))return -1;
            }
            int command=PN_SUI_TONE_ADJUST+2*(row-1);
            return x>=440 && x<528?command:x>=544 && x<632?command+1:-1;
        }
        if(row==4){
            int cols=(u->draft.comic&PN_COMIC_ON)?3:4,pitch=width/cols,i=x/pitch;
            if(i==0 && pn_epub_app_is_cbz(u->epub))return -1;
            return i<cols && x%pitch<pitch-8?PN_SUI_COMIC_ROW+i+(i>=2):-1;
        }
        return x<184?PN_SUI_RESET:x>=196 && x<350?PN_SUI_CANCEL:x>=362 && x<width-8?PN_SUI_APPLY:-1;
    }
    if(u->profiles.active)return pn_layout_picker_hit(&u->profiles,x,y);
    if(u->preview)return PN_SUI_FORM;
    if(u->guide_sheet){
        int ax=guide_action_x(),ay=guide_action_y();
        if(y>=ay && y<ay+GUIDE_ACTION_H){
            if(x>=ax && x<ax+GUIDE_ACTION_W)return PN_SUI_GUIDE_GLOBAL;
            ax+=GUIDE_ACTION_W+GUIDE_ACTION_GAP;
            return x>=ax && x<ax+GUIDE_ACTION_W?PN_SUI_APPLY:-1;
        }
        if(pn_ui_landscape()){
            if(x<568)return -1;
            if(y<76){
                if(x<700)return PN_SUI_CANCEL;
                return -1;
            }
            if(y>=94 && y<172 && x>=588 && x<1200){
                static const int style_cmds[4]={PN_SUI_GUIDE_STYLE+0,PN_SUI_GUIDE_STYLE+3,PN_SUI_GUIDE_STYLE+1,PN_SUI_GUIDE_STYLE+2};
                int idx=(x-588)/156;
                if(idx>=0 && idx<4 && (x-588)%156<144)return style_cmds[idx];
                return -1;
            }
            for(unsigned row=0;row<3;row++){
                int top=188+(int)row*120;
                if(y>=top && y<top+GSHEET_ROW_H && guide_row_enabled(u,row)){
                    for(unsigned col=0;col<2;col++){
                        int left=588+(int)col*312;unsigned item=row*2+col;
                        if(x>=left && x<left+MHIT_W)return PN_SUI_GUIDE_ADJ+(int)item*2;
                        if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return PN_SUI_GUIDE_ADJ+(int)item*2+1;
                    }
                }
            }
            return -1;
        }
        if(y<GSHEET_Y)return -1;
        if(y<GSHEET_Y+76){
            if(x<148)return PN_SUI_CANCEL;
            return -1;
        }
        if(y>=GSHEET_STYLE_Y && y<GSHEET_STYLE_Y+GSHEET_STYLE_H && x>=32 && x<652){
            static const int style_cmds[4]={PN_SUI_GUIDE_STYLE+0,PN_SUI_GUIDE_STYLE+3,PN_SUI_GUIDE_STYLE+1,PN_SUI_GUIDE_STYLE+2};
            int idx=(x-32)/158;
            if(idx>=0 && idx<4 && (x-32)%158<146)return style_cmds[idx];
            return -1;
        }
        for(unsigned row=0;row<3;row++){
            int top=GSHEET_ROW0_Y+(int)row*GSHEET_ROW_PITCH;
            if(y>=top && y<top+GSHEET_ROW_H && guide_row_enabled(u,row)){
                for(unsigned col=0;col<2;col++){
                    int left=32+(int)col*CELL_PITCH;unsigned item=row*2+col;
                    if(x>=left && x<left+MHIT_W)return PN_SUI_GUIDE_ADJ+(int)item*2;
                    if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return PN_SUI_GUIDE_ADJ+(int)item*2+1;
                }
            }
        }
        return -1;
    }
    if(u->status_bar_page){
        pn_status_bar_prefs_t sb=pn_status_bar_active();
        pn_sbar_ui_scope_t scope=status_bar_is_inherited(u)?PN_SBAR_SCOPE_BOOK_GLOBAL:PN_SBAR_SCOPE_BOOK_CUSTOM;
        int act=pn_status_bar_ui_hit(&sb,u->sbar_pick_slot,scope,x,y);
        return act>=0?PN_SUI_SBAR_ACTION+act:-1;
    }
    if(u->margins){
        if(pn_ui_landscape()){
            if(y<PN_W_HEADER_H){if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_MARGINS_BACK;return pn_w_settings_header_hit(x,y,true)==2?PN_SUI_MARGINS_RESET:-1;}
            if(x>=152 && x<308 && y>=308 && y<346)return PN_SUI_MARGINS_GLOBAL;
            if(x>=32 && x<308 && y>=356 && y<418)return PN_SUI_TOGGLE_BARS;
            if(x>=32 && x<308 && y>=468 && y<524)return PN_SUI_MARGIN_STEP+(x-32)/92;
            if(y>=596 && y<668){if(x>=332 && x<744)return PN_SUI_PREVIEW;if(x>=768 && x<1184)return PN_SUI_APPLY;return -1;}
            static const int ltops[2]={182,322};
            for(unsigned row=0;row<2;row++){
                if(y>=ltops[row] && y<ltops[row]+122){
                    // 中栏：正文上/下/左/右 (item 0..3) / Middle col: body margins (0..3)
                    for(unsigned col=0;col<2;col++){
                        int lx=332+(int)col*214;unsigned item=row*2u+col;
                        if(x>=lx && x<lx+74)return PN_SUI_MARGIN_ADJ+(int)item*2;
                        if(x>=lx+124 && x<lx+198)return PN_SUI_MARGIN_ADJ+(int)item*2+1;
                    }
                    // 右栏：背景上/下/左/右 (item 4..7) / Right col: background margins (4..7)
                    for(unsigned col=0;col<2;col++){
                        int rx=768+(int)col*216;unsigned item=4u+row*2u+col;
                        if(x>=rx && x<rx+74)return PN_SUI_MARGIN_ADJ+(int)item*2;
                        if(x>=rx+126 && x<rx+200)return PN_SUI_MARGIN_ADJ+(int)item*2+1;
                    }
                }
            }
            return -1;
        }
        if(y<PN_W_HEADER_H){if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_MARGINS_BACK;return pn_w_settings_header_hit(x,y,true)==2?PN_SUI_MARGINS_RESET:-1;}
        if(y>=336 && y<380 && x>=480 && x<652)return PN_SUI_MARGINS_GLOBAL;
        if(y>=404 && y<476 && x>=32 && x<652)return PN_SUI_TOGGLE_BARS;
        if(y>=1004 && y<1062 && x>=292 && x<652)return PN_SUI_MARGIN_STEP+(x-292)/120;
        if(y>=APPLY_Y && y<APPLY_Y+APPLY_H){if(x>=32 && x<332)return PN_SUI_PREVIEW;if(x>=352 && x<652)return PN_SUI_APPLY;return -1;}
        static const int tops[4]={488,606,762,880};
        for(unsigned row=0;row<4;row++){
            int top=tops[row];
            if(y>=top && y<top+MCELL_H){
                for(unsigned col=0;col<2;col++){
                    int left=32+(int)col*CELL_PITCH;unsigned item=row*2+col;
                    if(x>=left && x<left+MHIT_W)return PN_SUI_MARGIN_ADJ+(int)item*2;
                    if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return PN_SUI_MARGIN_ADJ+(int)item*2+1;
                }
            }
        }
        return -1;
    }
    if(u->font_picking){
        int pick=pn_style_font_picker_hit(&u->font_picker,x,y);return pick<0?-1:PN_SUI_FONT_PICK+pick;
    }
    if(u->chapter_gallery){
        if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_CHAPTER_BACK;
        int item=pn_chapter_gallery_hit(x,y,u->chapter_gallery_page);
        return item<0?-1:PN_SUI_DESIGN_PICK+item;
    }
    if(u->chapter_page || u->quote_page){
        if(y<PN_W_HEADER_H){if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_CHAPTER_BACK;return pn_w_settings_header_hit(x,y,true)==2?PN_SUI_CHAPTER_RESET:-1;}
        static const int bases[][2]={
            {PN_SUI_CHAPTER_ADJ+4,PN_SUI_CHAPTER_ADJ+6},
            {PN_SUI_CHAPTER_ADJ+8,PN_SUI_CHAPTER_ADJ+10},
            {PN_SUI_TYPE_ADJ,-1},
            {PN_SUI_TYPE_ADJ+4,-1}
        };
        if(pn_ui_landscape()){
            if(y>=576 && y<652){if(x>=32 && x<282)return PN_SUI_PREVIEW;if(x>=298 && x<548)return PN_SUI_APPLY;}
            if(u->quote_page){
                if(x>=32 && x<548 && y>=496 && y<556)return PN_SUI_CHAPTER_GLOBAL;
                if(x>=572 && x<872 && y>=400 && y<400+MCELL_H)return PN_SUI_STYLE_FONT;
                static const int ltops[2]={152,276};
                for(unsigned row=0;row<2;row++)if(y>=ltops[row] && y<ltops[row]+MCELL_H){
                    for(unsigned col=0;col<2;col++){
                        int left=572+(int)col*312;unsigned item=3u+row*2u+col;
                        if(x>=left && x<left+MHIT_W)return PN_SUI_TYPE_ADJ+(int)item*2;
                        if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return PN_SUI_TYPE_ADJ+(int)item*2+1;
                    }
                }
                return -1;
            }
            if(x>=346 && x<536 && y>=400 && y<454)return PN_SUI_CHAPTER_GLOBAL;
            if(x>=572 && x<872 && y>=400 && y<400+MCELL_H && (y<436 || (x>=572+MHIT_W && x<872-MHIT_W)))return PN_SUI_DESIGNS;
            if(x>=884 && x<1184 && y>=400 && y<400+MCELL_H)return PN_SUI_STYLE_FONT;
            static const int ltops[4]={152,276,400,524};
            for(unsigned row=0;row<4;row++){
                int top=ltops[row];
                if(y>=top && y<top+MCELL_H){
                    for(unsigned col=0;col<(row==3?1u:2u);col++){
                        int left=572+(int)col*312;
                        int base=bases[row][col];if(base<0)continue;
                        if(x>=left && x<left+MHIT_W)return base;
                        if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return base+1;
                    }
                }
            }
            return -1;
        }
        if(u->chapter_page && x>=32 && x<332 && y>=608 && y<608+MCELL_H && (y<644 || (x>=32+MHIT_W && x<332-MHIT_W)))return PN_SUI_DESIGNS;
        if(y>=968 && y<1040 && x>=(u->quote_page?352:438) && x<652)return PN_SUI_CHAPTER_GLOBAL;
        if(y>=APPLY_Y && y<APPLY_Y+APPLY_H){if(x>=32 && x<332)return PN_SUI_PREVIEW;if(x>=352 && x<652)return PN_SUI_APPLY;return -1;}
        if(y>=608 && y<608+MCELL_H && (u->quote_page?x>=32 && x<332:x>=352 && x<652))return PN_SUI_STYLE_FONT;
        if(u->quote_page){
            static const int tops[2]={356,482};
            for(unsigned row=0;row<2;row++)if(y>=tops[row] && y<tops[row]+MCELL_H){
                for(unsigned col=0;col<2;col++){
                    int left=32+(int)col*CELL_PITCH;unsigned item=3u+row*2u+col;
                    if(x>=left && x<left+MHIT_W)return PN_SUI_TYPE_ADJ+(int)item*2;
                    if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return PN_SUI_TYPE_ADJ+(int)item*2+1;
                }
            }
            return -1;
        }
        static const int tops[]={356,482,608,728};
        for(unsigned row=0;row<4;row++){
            int top=tops[row];
            if(y>=top && y<top+MCELL_H){
                for(unsigned col=0;col<(row==3?1u:2u);col++){
                    int left=32+(int)col*CELL_PITCH;
                    int base=bases[row][col];if(base<0)continue;
                    if(x>=left && x<left+MHIT_W)return base;
                    if(x>=left+CELL_W-MHIT_W && x<left+CELL_W)return base+1;
                }
            }
        }
        return -1;
    }
    if(u->backgrounds){
        if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_BACKGROUND_BACK;
        if(pn_ui_landscape()){
            if(y>=132 && y<178 && x>=1012 && x<1184)return PN_SUI_BG_GLOBAL;
            if(y>=596 && y<668){
                if(x>=32 && x<252)return pn_background_gallery_can_page(&u->gallery,true)?PN_SUI_BACKGROUND_PREVIOUS:-1;
                if(x>=498 && x<718)return PN_SUI_MARGINS;
                if(x>=964 && x<1184)return pn_background_gallery_can_page(&u->gallery,false)?PN_SUI_BACKGROUND_NEXT:-1;
                return -1;
            }
            if(x>=32 && x<380 && y>=182 && y<182+3*138 && (y-182)%138<126){
                unsigned slot=(unsigned)((y-182)/138);
                if(slot<=PN_READING_BACKGROUND_COUNT)return PN_SUI_BACKGROUND_ITEM+(int)pn_reading_background_id(slot);
            }
            if(x>=412 && x<1184 && y>=182 && y<182+2*206 && (x-412)%262<248 && (y-182)%206<192){
                unsigned col=(unsigned)((x-412)/262),row=(unsigned)((y-182)/206);
                unsigned slot=row*3u+col;
                return slot<pn_background_gallery_count(&u->gallery)?PN_SUI_BACKGROUND_EXTERNAL+(int)slot:-1;
            }
            return -1;
        }
        if(y>=132 && y<178 && x>=490 && x<652)return PN_SUI_BG_GLOBAL;
        if(x>=32 && x<652 && y>=1104 && y<1184){
            if(x<228)return pn_background_gallery_can_page(&u->gallery,true)?PN_SUI_BACKGROUND_PREVIOUS:-1;
            if(x>=244 && x<440)return PN_SUI_MARGINS;
            if(x>=456)return pn_background_gallery_can_page(&u->gallery,false)?PN_SUI_BACKGROUND_NEXT:-1;
            return -1;
        }
        if(x<32 || x>=652 || y<190 || y>=190+3*286)return -1;
        int col=(x-32)/212,row=(y-190)/286;
        if((x-32)%212>=196 || (y-190)%286>=266)return -1;
        unsigned slot=(unsigned)(row*3+col);
        if(slot<=PN_READING_BACKGROUND_COUNT)return PN_SUI_BACKGROUND_ITEM+(int)pn_reading_background_id(slot);
        return slot-3<pn_background_gallery_count(&u->gallery)?PN_SUI_BACKGROUND_EXTERNAL+(int)slot-3:-1;
    }
    if(!pn_ui_landscape() && y<PN_W_HEADER_H){
        if(pn_w_settings_header_hit(x,y,false)==1)return PN_SUI_CANCEL;
        return pn_w_settings_header_hit(x,y,true)==2?PN_SUI_RESET:-1;
    }
    if(pn_ui_landscape()){
        if(y>=592 && y<664){
            if(x>=292 && x<728 && !style_is_inherited(u))return PN_SUI_USE_GLOBAL;
            if(x>=748 && x<1184)return PN_SUI_APPLY;
        }
    }else if(y>=APPLY_Y && y<APPLY_Y+APPLY_H){if(x>=32 && x<276 && !style_is_inherited(u))return PN_SUI_USE_GLOBAL;if(x>=292 && x<652)return PN_SUI_APPLY;return -1;}
    if(u->tab==PN_TYPESET_TAB_STYLE && u->epub && !pn_epub_app_is_cbz(u->epub) && x>=lw-288 &&
       (lw==1216?(y>=304 && y<348):(y>=754 && y<808)))return PN_SUI_SOURCE_LAYOUT;
    int hit=pn_typeset_panel_hit(u->tab,x,y);
    if(hit==PN_SETUI_BACK)return PN_SUI_CANCEL;
    if(hit==PN_SETUI_GSTYLE_RESET)return PN_SUI_RESET;
    if(hit==PN_SETUI_COLUMN_SINGLE || hit==PN_SETUI_COLUMN_DUAL || hit==PN_SETUI_GUTTER_DEC || hit==PN_SETUI_GUTTER_INC || (hit>=PN_SETUI_DIVIDER && hit<=PN_SETUI_DIVIDER+2))return hit;
    if(hit>=PN_SETUI_GSTYLE_ADJ && hit<PN_SETUI_GSTYLE_ADJ+16){
        unsigned step=(unsigned)(hit-PN_SETUI_GSTYLE_ADJ);
        return PN_SUI_FIELD+(int)panel_fields[step/2]*2+(int)(step%2);
    }
    if(hit>=PN_SETUI_GSTYLE_PRESET && hit<PN_SETUI_GSTYLE_PRESET+3)return PN_SUI_PRESET+(hit-PN_SETUI_GSTYLE_PRESET);
    if(hit>=PN_SETUI_GSTYLE_TAB && hit<PN_SETUI_GSTYLE_TAB+PN_TYPESET_TAB_COUNT)return PN_SUI_TAB+(hit-PN_SETUI_GSTYLE_TAB);
    switch(hit){
        case PN_LPICK_OPEN:return PN_LPICK_OPEN;
        case PN_SETUI_GSTYLE_PREVIEW:return PN_SUI_PREVIEW;
        case PN_SETUI_GSTYLE_MARGINS:return PN_SUI_MARGINS;
        case PN_SETUI_GSTYLE_GUIDE:return PN_SUI_GUIDE;
        case PN_SETUI_GSTYLE_CHAPTER:return PN_SUI_CHAPTER;
        case PN_SETUI_GSTYLE_QUOTE:return PN_SUI_QUOTE;
        case PN_SETUI_STATUS_BAR:return PN_SUI_STATUS_BAR;
        case PN_SETUI_GSTYLE_BG:return PN_SUI_BACKGROUND;
        case PN_SETUI_GSTYLE_IMAGES:
            if(!u->epub)return PN_SUI_FIELD+24;
            return x<(lw==1216?1086:558)?PN_SUI_COMIC_OPTIONS:PN_SUI_FIELD+25;
        case PN_SETUI_DIRECTION:return PN_SUI_DIRECTION;
        case PN_SETUI_DIRECTION_H:return PN_SUI_DIRECTION_H;
        case PN_SETUI_DIRECTION_V:return PN_SUI_DIRECTION_V;
        case PN_SETUI_GSTYLE_BARS:return PN_SUI_TOGGLE_BARS;
        case PN_SETUI_GSTYLE_FONTS:return PN_SUI_FONTS;
        default:return -1;
    }
}
void pn_style_ui_close(pn_style_ui_t *u){if(u){comic_release(u);pn_style_font_picker_close(&u->font_picker);pn_background_gallery_close(&u->gallery);memset(u,0,sizeof *u);}}
pn_status_t pn_style_ui_tick(pn_style_ui_t *u,pn_reader_present_fn present,void *ctx){
    if(u && u->active && u->comic_options && u->comic_dirty && u->presented){
        u->comic_dirty=false;return pn_style_ui_present(u,present,ctx);
    }
    if(!u || !u->active || !u->backgrounds || !u->presented)return PN_EMPTY;
    pn_status_t s=pn_background_gallery_tick(&u->gallery);return s==PN_OK?pn_style_ui_present(u,present,ctx):s;}

pn_status_t pn_style_ui_open_epub(pn_style_ui_t *u,pn_epub_app_t *reader,pn_reader_present_fn present,void *ctx){
    if(!u || !reader || !reader->impl)return PN_INVALID;
    memset(u,0,sizeof *u);u->epub=reader;u->sbar_pick_slot=-1;pn_status_t status=pn_epub_app_style_get(reader,&u->draft);if(status!=PN_OK)return status;u->active=true;return pn_style_ui_present(u,present,ctx);
}
pn_status_t pn_style_ui_open_guide(pn_style_ui_t *u,pn_reader_app_t *reader,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!u || !reader || !reader->impl)return PN_INVALID;
    memset(u,0,sizeof *u);u->reader=reader;u->sbar_pick_slot=-1;pn_status_t status=pn_reader_app_style_get(reader,&u->draft);if(status!=PN_OK)return status;
    u->active=true;u->guide_sheet=true;return present_guide_sheet(u,now,present,ctx);
}
pn_status_t pn_style_ui_open_guide_epub(pn_style_ui_t *u,pn_epub_app_t *reader,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!u || !reader || !reader->impl)return PN_INVALID;
    memset(u,0,sizeof *u);u->epub=reader;u->sbar_pick_slot=-1;pn_status_t status=pn_epub_app_style_get(reader,&u->draft);if(status!=PN_OK)return status;
    u->active=true;u->guide_sheet=true;return present_guide_sheet(u,now,present,ctx);
}

void pn_style_ui_set_font_catalog(pn_style_ui_t *u,pn_pool_t *pool,pn_media_t *media,const char *directory,pn_media_t *state,const char *root){
    if(!u)return;
    pn_style_font_picker_t *p=&u->font_picker;
    p->pool=pool;p->images=media;p->directory=directory;p->state=state;p->root=root;
}
