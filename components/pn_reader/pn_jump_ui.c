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
#include "pn_profile.h"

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
static bool endpoint_at(const pn_jump_ui_t *u,unsigned draft){
    return (u->reader || u->sections==1) && (draft==0 || draft==100);
}
static pn_status_t paint_band(pn_jump_ui_t *u,pn_font_t *font,pn_frame_t *frame,unsigned draft,bool endpoint){
    char text[96];
    pn_frame_rect(frame,0,PN_JUI_PREVIEW_Y,frame->width,PN_JUI_PREVIEW_HEIGHT,PN_UI_PAPER);
    value_text(u,draft,text,sizeof text);
    pn_status_t s=pn_font_size(font,88);
    if(s==PN_OK)s=pn_w_text(font,frame,text,PN_UI_MARGIN,400,620,PN_ALIGN_CENTER);
    // 进度条：圆角粗轨＋目标圆钮＋刻度点，支持直接点按定位；竖线标出当前位置。
    // Progress bar: rounded track + draft thumb + quarter ticks supporting direct tap; vertical tick marks current position.
    unsigned span=u->maximum?u->maximum:1;int fill=(int)(620u*draft/span),mark=(int)(620u*u->current/span);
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
    if((draft==u->current && !endpoint))snprintf(text,sizeof text,"与现在相同，不会移动");
    else if(u->epub && u->sections==1)snprintf(text,sizeof text,"按章内正文位置定位到所在页");
    else if(u->epub){size_t section=0;if(pn_epub_app_percent_section(u->epub,draft*100u,&section)!=PN_OK)section=0;snprintf(text,sizeof text,"约在第 %zu/%u 节开头（按章节定位）",section+1,u->sections);}
    else if(u->reader && draft==100)snprintf(text,sizeof text,"跳到最后一页正文");
    else snprintf(text,sizeof text,"%s %u%%，翻页前可返回原位置",draft>u->current?"向后":"向前",draft>u->current?draft-u->current:u->current-draft);
    if(s==PN_OK)s=pn_w_text(font,frame,text,PN_UI_MARGIN,BAR_Y+80,620,PN_ALIGN_LEFT);
    return s;
}
static pn_status_t paint_preview(void *ctx,pn_font_t *font,pn_font_t *metadata,pn_frame_t *frame){
    (void)metadata;pn_jump_ui_t *u=ctx;int original=font->pixels;
    unsigned draft=u->dragging?u->preview:u->draft;
    pn_status_t status=paint_band(u,font,frame,draft,u->dragging?endpoint_at(u,draft):u->endpoint_selected);
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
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
    if(s==PN_OK)s=paint_band(u,font,frame,u->draft,u->endpoint_selected);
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
    u->presented=false;pn_status_t status=overlay(u,paint,present,ctx);u->presented=status==PN_OK;
    if(status==PN_OK){u->shown=u->draft;u->shown_endpoint=u->endpoint_selected;u->paint_buttons=false;}
    return status;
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
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_TEST_CONSOLE) && CONFIG_PN_TEST_CONSOLE
    pn_epub_app_jump_audit(epub,"open");
#endif
    status=pn_jump_ui_present(u,present,ctx);if(status!=PN_OK)u->active=false;return status;
}
pn_status_t pn_jump_ui_event(pn_jump_ui_t *u,int command,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(!u || !u->active || !live(u))return PN_INVALID;
    if(!u->presented && command!=PN_JUI_RETRY)return PN_BUSY;
    (void)pn_jump_ui_pointer(u,PN_JUI_POINTER_CANCEL,0,0,false);
    u->notice=NULL;
    if(command==PN_JUI_RETRY)return pn_jump_ui_present(u,present,ctx);
    if(command==PN_JUI_CANCEL){
        // 重画当前页并关闭；重画失败时面板保留，可重试。/ Redraw the current page and close; a failed redraw keeps the panel so it can be retried.
        pn_status_t status=u->epub?pn_epub_app_step(u->epub,PN_APP_OPEN,now,present,ctx):pn_reader_app_step(u->reader,PN_APP_OPEN,now,present,ctx);
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_TEST_CONSOLE) && CONFIG_PN_TEST_CONSOLE
        if(u->epub)pn_epub_app_jump_audit(u->epub,"cancel");
#endif
        if(status==PN_OK)u->active=false;else{u->notice="没有关闭成功，请重试";(void)pn_jump_ui_present(u,present,ctx);}
        return status;
    }
    if(command==PN_JUI_CONFIRM){
        if((u->draft==u->current && !u->endpoint_selected)){u->notice="与现在相同，不会移动";return pn_jump_ui_present(u,present,ctx);}
        u->presented=false;pn_status_t loading=overlay(u,pn_reader_jump_loading_render,present,ctx);
        if(loading!=PN_OK){(void)pn_jump_ui_present(u,present,ctx);return loading;}
        pn_profile_observe(NULL,"jump.locate.begin",PN_OK,0,NULL);
        pn_profile_span_t span;pn_profile_begin(&span,NULL,"jump.locate-and-present");
        pn_status_t status=u->epub?pn_epub_app_jump_percent(u->epub,u->draft*100u,now,present,ctx):pn_reader_app_jump_percent(u->reader,u->draft*100u,now,present,ctx);
        pn_profile_end(&span,status);
        bool confirmed=u->epub?pn_epub_app_last_confirmed(u->epub):pn_reader_app_last_confirmed(u->reader);
        // 已确认显示即关闭；保存失败由阅读层另行提示。/ A confirmed display closes the panel; save failures surface through the reading layer.
        if(confirmed){u->active=false;return status;}
        u->notice="跳转没有完成，请重试";(void)pn_jump_ui_present(u,present,ctx);return status!=PN_OK?status:PN_BUSY;
    }
    if(command>=PN_JUI_PERCENT && command<=PN_JUI_PERCENT+(int)u->maximum){
        u->draft=(unsigned)(command-PN_JUI_PERCENT);
        u->endpoint_selected=endpoint_at(u,u->draft);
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
int pn_jump_ui_target(int x,int y){
    if(x<0 || x>=684 || y<0 || y>=1216)return -1;
    if(y<PN_W_HEADER_H)return pn_w_header_hit(x,y,false)==1?PN_JUI_CANCEL:-1;
    if(y>=BAR_Y-36 && y<BAR_Y+52 && x>=PN_UI_MARGIN-16 && x<PN_UI_WIDTH-PN_UI_MARGIN+16){
        int pos=x<PN_UI_MARGIN?0:x>652?620:x-PN_UI_MARGIN;
        unsigned pct=(unsigned)((pos*100+310)/620);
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
int pn_jump_ui_hit(const pn_jump_ui_t *u,int x,int y){return u && u->active?pn_jump_ui_target(x,y):-1;}
int pn_jump_ui_pointer(pn_jump_ui_t *u,pn_jui_pointer_t phase,int x,int y,bool endpoint){
    if(!u || !u->active)return -1;
    pn_tap_t *tap=&u->pointer;int selected=-1;
    if(phase==PN_JUI_POINTER_CANCEL){*tap=(pn_tap_t){0};u->dragging=false;return -1;}
    if(phase==PN_JUI_POINTER_START){*tap=(pn_tap_t){0};u->dragging=false;}
    else if(!tap->down)return -1;
    int hit=pn_jump_ui_hit(u,x,y);
    if(phase!=PN_JUI_POINTER_END || endpoint)(void)pn_tap_feed(tap,1,hit,true,&selected);
    if(phase!=PN_JUI_POINTER_END){
        u->dragging=!tap->cancelled && pn_tap_track(tap->held);
        if(u->dragging)u->preview=(unsigned)(tap->held-PN_JUI_PERCENT);
        return -1;
    }
    (void)pn_tap_feed(tap,0,-1,true,&selected);
    (void)pn_tap_feed(tap,0,-1,true,&selected);
    u->dragging=false;
    if(pn_tap_track(selected)){
        unsigned draft=(unsigned)(selected-PN_JUI_PERCENT);
        bool end=endpoint_at(u,draft);
        bool old_same=u->draft==u->current && !u->endpoint_selected;
        bool same=draft==u->current && !end;
        u->paint_buttons|=old_same!=same || (u->draft==0)!=(draft==0) ||
            (u->draft==u->maximum)!=(draft==u->maximum) || u->notice!=NULL;
        u->draft=draft;u->endpoint_selected=end;u->notice=NULL;
    }
    return selected;
}
pn_status_t pn_jump_ui_preview_tick(pn_jump_ui_t *u,uint64_t now,pn_reader_present_fn partial,pn_reader_present_fn normal,void *ctx){
    if(!u || !u->active || !u->presented)return PN_EMPTY;
    unsigned draft=u->dragging?u->preview:u->draft;
    bool endpoint=u->dragging?endpoint_at(u,draft):u->endpoint_selected;
    if(u->dragging && now<u->preview_due)return PN_BUSY;
    if(!u->dragging && u->paint_buttons)return pn_jump_ui_present(u,normal,ctx);
    if(draft==u->shown && endpoint==u->shown_endpoint)return PN_EMPTY;
    // 回执前不会再次提交，同一接触的后续样本留在输入队列。/ No second submission before the receipt; subsequent samples stay in the input queue.
    u->preview_due=now+180;
    pn_status_t status=u->epub?pn_epub_app_overlay_patch(u->epub,paint_preview,u,partial,ctx):
        pn_reader_app_overlay_patch(u->reader,paint_preview,u,partial,ctx);
    if(status==PN_OK){u->shown=draft;u->shown_endpoint=endpoint;}
    else if(status!=PN_CANCELLED && status!=PN_BUSY){u->presented=false;}
    return status;
}
void pn_jump_ui_close(pn_jump_ui_t *u){if(u)memset(u,0,sizeof *u);}
