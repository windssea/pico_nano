/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读进度跳转面板，见pn_jump_ui.h；绘制只读草稿，写阅读位置只发生在确认。
 * English: reading progress jump panel, see pn_jump_ui.h; painting only reads the draft and the reading position moves only on confirmation.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_jump_ui.h"
#include <stdio.h>
#include <string.h>
#include "pn_widgets.h"
#include "pn_reader_chrome.h"

/* 版式：顶栏0–127；当前位置、目标值、进度条、预览、四个步进键、跳转与取消。
 * Layout: header 0–127; current position, target value, progress bar, preview, four step keys, Jump and Cancel. */
#define BAR_Y 520
#define STEP_Y 650
#define STEP_W 143
#define STEP_GAP 16
#define CONFIRM_Y 820
#define CANCEL_Y 940
#define BUTTON_H 96
static bool live(const pn_jump_ui_t *u){return u && ((u->reader && u->reader->impl) || (u->epub && u->epub->impl));}
static pn_status_t overlay(pn_jump_ui_t *u,pn_reader_overlay_fn paint,pn_reader_present_fn present,void *ctx){
    return u->epub?pn_epub_app_overlay(u->epub,paint,u,present,ctx,PN_REFRESH_GL16):pn_reader_app_overlay(u->reader,paint,u,present,ctx,PN_REFRESH_GL16);
}
/* 两种格式都显示百分比。/ Both formats display percentages. */
static void value_text(const pn_jump_ui_t *u,unsigned value,char *out,size_t cap){
    (void)u;snprintf(out,cap,"%u%%",value);
}
static pn_status_t paint(void *ctx,pn_font_t *font,pn_font_t *metadata,pn_frame_t *frame){
    (void)metadata;pn_jump_ui_t *u=ctx;pn_frame_clear(frame,PN_UI_PAPER);
    int original=font->pixels;char text[96],now[48];
    pn_status_t s=pn_w_header(font,frame,"< 取消","跳到位置",NULL);
    // 当前位置与目标。/ Current position and target.
    value_text(u,u->current,now,sizeof now);
    if(s==PN_OK)s=pn_font_size(font,30);
    snprintf(text,sizeof text,"现在在 %s",now);
    if(s==PN_OK)s=pn_w_text(font,frame,text,PN_UI_MARGIN,200,620,PN_ALIGN_LEFT);
    value_text(u,u->draft,text,sizeof text);
    if(s==PN_OK)s=pn_font_size(font,88);
    if(s==PN_OK)s=pn_w_text(font,frame,text,PN_UI_MARGIN,400,620,PN_ALIGN_CENTER);
    // 进度条：圆角粗轨＋目标圆钮＋刻度点，支持直接点按定位；竖线标出当前位置。
    // Progress bar: rounded track + draft thumb + quarter ticks supporting direct tap; vertical tick marks current position.
    unsigned span=u->maximum?u->maximum:1;int fill=(int)(620u*u->draft/span),mark=(int)(620u*u->current/span);
    pn_w_round_fill(frame,PN_UI_MARGIN,BAR_Y,620,16,8,13);
    pn_w_round_stroke(frame,PN_UI_MARGIN,BAR_Y,620,16,8,1.0f,10);
    if(fill>0)pn_w_round_fill(frame,PN_UI_MARGIN,BAR_Y,fill<12?12:fill,16,8,PN_UI_INK);
    for(int q=1;q<=3;q++)pn_frame_rect(frame,PN_UI_MARGIN+620*q/4,BAR_Y+22,1,8,10);
    pn_frame_rect(frame,PN_UI_MARGIN+(mark>=620?618:mark),BAR_Y-14,2,44,5);
    pn_w_dot(frame,(float)(PN_UI_MARGIN+fill),(float)(BAR_Y+8),15.0f,PN_UI_INK);
    pn_w_dot(frame,(float)(PN_UI_MARGIN+fill),(float)(BAR_Y+8),7.0f,PN_UI_PAPER);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,"轻点进度条可快速定位，或用下方按键微调",PN_UI_MARGIN,BAR_Y-26,620,PN_ALIGN_CENTER,5,false);}
    // 预览行：说明跳转后的相对位置。/ Preview line describing the relative position after the jump.
    if(s==PN_OK)s=pn_font_size(font,28);
    if((u->draft==u->current && !u->endpoint_selected))snprintf(text,sizeof text,"与现在相同，不会移动");
    else if(u->epub && u->sections==1)snprintf(text,sizeof text,"按章内正文位置定位到所在页");
    else if(u->epub){size_t section=0;if(pn_epub_app_percent_section(u->epub,u->draft*100u,&section)!=PN_OK)section=0;snprintf(text,sizeof text,"约在第 %zu/%u 节开头（按章节定位）",section+1,u->sections);}
    else if(u->reader && u->draft==100)snprintf(text,sizeof text,"跳到最后一页正文");
    else snprintf(text,sizeof text,"%s %u%%，翻页前可返回原位置",u->draft>u->current?"向后":"向前",u->draft>u->current?u->draft-u->current:u->current-u->draft);
    if(s==PN_OK)s=pn_w_text(font,frame,text,PN_UI_MARGIN,BAR_Y+80,620,PN_ALIGN_LEFT);
    // 四个步进键。/ Four step keys.
    char big[4][8];snprintf(big[0],sizeof big[0],"-%u",u->large);strcpy(big[1],"-1");strcpy(big[2],"+1");snprintf(big[3],sizeof big[3],"+%u",u->large);
    if(s==PN_OK)s=pn_font_size(font,36);
    for(int i=0;i<4 && s==PN_OK;i++){
        bool blocked=(i<2 && u->draft==0) || (i>=2 && u->draft>=u->maximum);
        s=pn_w_button(font,frame,big[i],PN_UI_MARGIN+i*(STEP_W+STEP_GAP),STEP_Y,STEP_W,BUTTON_H,blocked?PN_W_DISABLED:0u);
    }
    if(s==PN_OK)s=pn_font_size(font,36);
    if(s==PN_OK)s=pn_w_button(font,frame,"跳转",PN_UI_MARGIN,CONFIRM_Y,620,BUTTON_H,(u->draft==u->current && !u->endpoint_selected)?PN_W_DISABLED:PN_W_SELECTED);
    if(s==PN_OK)s=pn_w_button(font,frame,"取消",PN_UI_MARGIN,CANCEL_Y,620,BUTTON_H,0u);
    if(s==PN_OK && u->notice){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_text(font,frame,u->notice,PN_UI_MARGIN,1100,620,PN_ALIGN_CENTER);}
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
pn_status_t pn_jump_ui_present(pn_jump_ui_t *u,pn_reader_present_fn present,void *ctx){
    if(!u || !u->active || !live(u))return PN_INVALID;
    u->presented=false;pn_status_t status=overlay(u,paint,present,ctx);u->presented=status==PN_OK;return status;
}
pn_status_t pn_jump_ui_open(pn_jump_ui_t *u,pn_reader_app_t *reader,pn_reader_present_fn present,void *ctx){
    if(!u || !reader || !reader->impl)return PN_INVALID;
    pn_txt_progress_t progress;pn_status_t status=pn_reader_app_progress(reader,&progress);if(status!=PN_OK)return status;
    memset(u,0,sizeof *u);u->reader=reader;
    unsigned basis=0;status=pn_reader_app_percent(reader,&basis);if(status!=PN_OK)return status;
    unsigned percent=basis/100u;
    u->current=u->draft=percent;u->maximum=100;u->large=10;u->active=true;
    status=pn_jump_ui_present(u,present,ctx);if(status!=PN_OK)u->active=false;return status;
}
pn_status_t pn_jump_ui_open_epub(pn_jump_ui_t *u,pn_epub_app_t *epub,pn_reader_present_fn present,void *ctx){
    if(!u || !epub || !epub->impl)return PN_INVALID;
    size_t count=0,current=0;pn_status_t status=pn_epub_app_section_info(epub,&count,&current);if(status!=PN_OK)return status;
    if(!count)return PN_EMPTY;
    unsigned basis=0;size_t at=0,total=0;if(pn_epub_app_percent(epub,&basis,&at,&total)!=PN_OK)return PN_EMPTY;
    memset(u,0,sizeof *u);u->epub=epub;u->sections=(unsigned)total;
    (void)current;(void)at;u->current=u->draft=basis/100u;u->maximum=100;u->large=10;u->active=true;
    status=pn_jump_ui_present(u,present,ctx);if(status!=PN_OK)u->active=false;return status;
}
pn_status_t pn_jump_ui_event(pn_jump_ui_t *u,int command,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!u || !u->active || !live(u))return PN_INVALID;
    if(!u->presented && command!=PN_JUI_RETRY)return PN_BUSY;
    u->notice=NULL;
    if(command==PN_JUI_RETRY)return pn_jump_ui_present(u,present,ctx);
    if(command==PN_JUI_CANCEL){
        // 重画当前页并关闭；重画失败时面板保留，可重试。/ Redraw the current page and close; a failed redraw keeps the panel so it can be retried.
        pn_status_t status=u->epub?pn_epub_app_step(u->epub,PN_APP_OPEN,now,present,ctx):pn_reader_app_step(u->reader,PN_APP_OPEN,now,present,ctx);
        if(status==PN_OK)u->active=false;else{u->notice="没有关闭成功，请重试";(void)pn_jump_ui_present(u,present,ctx);}
        return status;
    }
    if(command==PN_JUI_CONFIRM){
        if((u->draft==u->current && !u->endpoint_selected)){u->notice="与现在相同，不会移动";return pn_jump_ui_present(u,present,ctx);}
        u->presented=false;pn_status_t loading=overlay(u,pn_reader_jump_loading_render,present,ctx);
        if(loading!=PN_OK){(void)pn_jump_ui_present(u,present,ctx);return loading;}
        pn_status_t status=u->epub?pn_epub_app_jump_percent(u->epub,u->draft*100u,now,present,ctx):pn_reader_app_jump_percent(u->reader,u->draft*100u,now,present,ctx);
        bool confirmed=u->epub?pn_epub_app_last_confirmed(u->epub):pn_reader_app_last_confirmed(u->reader);
        // 已确认显示即关闭；保存失败由阅读层另行提示。/ A confirmed display closes the panel; save failures surface through the reading layer.
        if(confirmed){u->active=false;return status;}
        u->notice="跳转没有完成，请重试";(void)pn_jump_ui_present(u,present,ctx);return status!=PN_OK?status:PN_BUSY;
    }
    if(command>=PN_JUI_PERCENT && command<=PN_JUI_PERCENT+(int)u->maximum){
        u->draft=(unsigned)(command-PN_JUI_PERCENT);
        u->endpoint_selected=(u->reader || u->sections==1) && (u->draft==0 || u->draft==100);
        return pn_jump_ui_present(u,present,ctx);
    }
    if(command>=PN_JUI_STEP && command<PN_JUI_STEP+4){
        u->endpoint_selected=false;
        unsigned step=(command==PN_JUI_STEP || command==PN_JUI_STEP+3)?u->large:1u;
        if(command<PN_JUI_STEP+2)u->draft=u->draft>=step?u->draft-step:0u;
        else u->draft=u->draft+step>u->maximum?u->maximum:u->draft+step;
        return pn_jump_ui_present(u,present,ctx);
    }
    return PN_INVALID;
}
int pn_jump_ui_hit(const pn_jump_ui_t *u,int x,int y){
    if(!u || !u->active || x<0 || x>=684 || y<0 || y>=1216)return -1;
    if(y<PN_W_HEADER_H)return pn_w_header_hit(x,y,false)==1?PN_JUI_CANCEL:-1;
    if(y>=BAR_Y-36 && y<BAR_Y+52 && x>=PN_UI_MARGIN-16 && x<PN_UI_WIDTH-PN_UI_MARGIN+16){
        int pos=x<PN_UI_MARGIN?0:x>652?620:x-PN_UI_MARGIN;
        unsigned pct=(unsigned)((pos*(int)u->maximum+310)/620);
        if(pct>u->maximum)pct=u->maximum;
        return PN_JUI_PERCENT+(int)pct;
    }
    if(y>=STEP_Y && y<STEP_Y+BUTTON_H){
        int slot=(x-PN_UI_MARGIN)/(STEP_W+STEP_GAP);
        if(x>=PN_UI_MARGIN && slot<4 && (x-PN_UI_MARGIN)%(STEP_W+STEP_GAP)<STEP_W)return PN_JUI_STEP+slot;
        return -1;
    }
    if(x<PN_UI_MARGIN || x>=652)return -1;
    if(y>=CONFIRM_Y && y<CONFIRM_Y+BUTTON_H)return PN_JUI_CONFIRM;
    if(y>=CANCEL_Y && y<CANCEL_Y+BUTTON_H)return PN_JUI_CANCEL;
    return -1;
}
void pn_jump_ui_close(pn_jump_ui_t *u){if(u)memset(u,0,sizeof *u);}
