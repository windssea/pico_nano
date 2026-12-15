/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：书籍操作面板，见pn_book_actions.h。
 * English: book actions sheet, see pn_book_actions.h.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_brand.h"
#include "pn_book_actions.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "pn_widgets.h"
#define SHEET_Y 640
#define BUTTON_X 32
#define BUTTON_W 620
#define BUTTON_H 88
#define OPEN_Y 846
#define FAVORITE_Y 944
#define DELETE_Y 1042
#define CONFIRM_Y 900
static const char *kind(pn_book_format_t f){switch(f){case PN_BOOK_TXT:return "TXT";case PN_BOOK_EPUB:return "EPUB";case PN_BOOK_FB2:return "FB2";case PN_BOOK_CBZ:return "CBZ";default:return "文件";}}
static void title_of(const pn_catalog_item_t *item,char *out,size_t cap){
    snprintf(out,cap,"%s",item->name);char *dot=strrchr(out,'.');
    if(dot && (!strcasecmp(dot,".txt") || !strcasecmp(dot,".epub") || !strcasecmp(dot,".fb2") || !strcasecmp(dot,".cbz")))*dot=0;
}
static void info_of(const pn_book_actions_t *a,char *out,size_t cap){
    const pn_catalog_item_t *item=&a->item;
    char size[32];if(item->size>=1024u*1024u)snprintf(size,sizeof size,"%llu.%llu MB",(unsigned long long)(item->size>>20),(unsigned long long)((item->size%(1u<<20))*10>>20));else snprintf(size,sizeof size,"%llu KB",(unsigned long long)((item->size+1023)/1024));
    if(a->read_done)snprintf(out,cap,"%s · %s · 已读",kind(item->format),size);
    else if((item->identified || item->has_progress) && item->progress<=10000)snprintf(out,cap,"%s · %s · 已读 %u%%",kind(item->format),size,(unsigned)(item->progress/100));
    else if(item->identified || item->has_progress)snprintf(out,cap,"%s · %s · 已开始",kind(item->format),size);
    else snprintf(out,cap,"%s · %s · 未读",kind(item->format),size);
}
pn_status_t pn_book_actions_render(const pn_book_actions_t *a,pn_font_t *font,pn_frame_t *frame){
    if(!a || !font || !font->impl || !frame || !frame->pixels)return PN_INVALID;
    bool land=(frame->width==1216 && frame->height==684);
    if(!land && (frame->width!=PN_UI_WIDTH || frame->height!=PN_UI_HEIGHT))return PN_INVALID;
    int original=font->pixels;char title[PN_CATALOG_NAME_MAX],info[96];title_of(&a->item,title,sizeof title);if(*a->title)snprintf(title,sizeof title,"%s",a->title);info_of(a,info,sizeof info);
    pn_status_t s=PN_OK;
    if(land){
        if(a->confirming){
            // 横屏删除确认整页：居中说明后果，取消在左、删除在右（描边非黑底，规范11.2）。
            // Landscape full-page delete confirmation: centered consequence copy, Cancel left and stroked Delete right (spec 11.2).
            pn_frame_clear(frame,PN_UI_PAPER);
            s=pn_w_header(font,frame,"< 返回",a->history?"删除阅读记录":"删除图书",NULL);
            pn_w_icon(frame,PN_ICON_TRASH,(1216-72)/2,158,72,PN_UI_INK);
            if(s==PN_OK)s=pn_font_size(font,32);
            if(s==PN_OK)s=pn_w_text_lines_centered_ex(font,frame,title,228,268,760,2,42,PN_UI_INK,true,NULL);
            if(s==PN_OK)s=pn_font_size(font,24);
            if(s==PN_OK)s=pn_w_text_lines_centered_ex(font,frame,a->history?"清除本书的阅读位置、最近阅读、已读标记和阅读统计。下次从头打开，书签和摘录保留。":"文件将从存储卡删除，无法撤销。阅读记录与书签会保留，重新导入同一本书后可以继续。",208,358,800,3,36,PN_UI_MUTED,false,NULL);
            if(s==PN_OK)s=pn_font_size(font,30);
            if(s==PN_OK)s=pn_w_button(font,frame,"取消",268,524,320,80,0u);
            if(s==PN_OK){pn_w_round_stroke(frame,628,524,320,80,PN_UI_RADIUS,3.0f,PN_UI_INK);s=pn_w_text_ex(font,frame,"删除",628,524+40+11,320,PN_ALIGN_CENTER,PN_UI_INK,true);}
            if(s==PN_OK && a->notice){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,frame,a->notice,208,496,800,PN_ALIGN_CENTER,PN_UI_INK,true);}
            if(s==PN_OK && a->deleting){
                for(int y=0;y<frame->height;y+=2)for(int x=0;x<frame->width;x+=2){uint8_t px=pn_frame_get(frame,x,y);pn_frame_pixel(frame,x,y,px>11u?11u:px);}
                int ly=(frame->height-PN_UI_LOADING_HEIGHT)/2;
                s=pn_w_loading(font,frame,"正在删除图书","正在移除文件，请稍候",-1,ly);
                pn_w_round_stroke(frame,PN_UI_MARGIN,ly,frame->width-2*PN_UI_MARGIN,PN_UI_LOADING_HEIGHT,PN_UI_CARD_RADIUS,2.5f,PN_UI_INK);
            }
        }else{
            // 横屏居中模态卡片（720x500）：顶部书籍信息 + 下方 2 列操作按钮，点卡外空白处关闭。
            // Landscape centered modal card (720x500): book metadata above a 2-column action grid; tap outside to dismiss.
            enum { CX=248, CY=92, CW=720, CH=500, PX=280, PW=656, BW=320, BR=616, BH=72 };
            pn_w_round_fill(frame,CX+4,CY+4,CW,CH,PN_UI_CARD_RADIUS,PN_UI_SELECT);
            pn_w_round_fill(frame,CX,CY,CW,CH,PN_UI_CARD_RADIUS,PN_UI_PAPER);
            pn_w_round_stroke(frame,CX,CY,CW,CH,PN_UI_CARD_RADIUS,2.0f,PN_UI_STROKE);
            s=pn_font_size(font,32);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,title,PX,CY+54,PW,PN_ALIGN_LEFT,PN_UI_INK,true);
            if(s==PN_OK)s=pn_font_size(font,22);
            if(s==PN_OK && *a->author)s=pn_w_text_ex(font,frame,pn_brand_label(a->author),PX,CY+88,PW,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,info,PX,CY+(*a->author?118:92),PW,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            if(s==PN_OK)s=pn_font_size(font,19);
            if(s==PN_OK)s=pn_w_text_ex(font,frame,a->item.path,PX,CY+(*a->author?146:122),PW,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            if(s==PN_OK && a->notice){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,a->notice,PX,CY+178,PW,PN_ALIGN_CENTER,PN_UI_INK,true);}
            if(s==PN_OK)s=pn_font_size(font,28);
            if(s==PN_OK)s=pn_w_button(font,frame,"打开",PX,CY+196,PW,BH,PN_W_SELECTED);
            if(s==PN_OK)s=pn_font_size(font,26);
            if(s==PN_OK)s=pn_w_button(font,frame,!a->favorites_known?"收藏不可用":a->favorite?"取消收藏":"加入收藏",PX,CY+282,BW,BH,a->favorites_known?0u:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,frame,!a->read_marks_known?"标记不可用":a->read_done?"标记未读":"标记已读",BR,CY+282,BW,BH,a->read_marks_known?0u:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,frame,"删除文件",PX,CY+368,BW,BH,0u);
            if(s==PN_OK)s=pn_w_button(font,frame,"删除阅读记录",BR,CY+368,BW,BH,0u);
            if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,frame,"点卡外空白处关闭",PX,CY+474,PW,PN_ALIGN_CENTER,PN_UI_MUTED,false);}
        }
        pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
    }
    if(a->confirming){
        // 删除确认整页：说明后果，取消在左、删除在右，删除不用黑底（规范11.2）。/ Full-page delete confirmation: state the consequence, Cancel on the left and Delete on the right, Delete not in black (spec 11.2).
        pn_frame_clear(frame,PN_UI_PAPER);
        s=pn_w_header(font,frame,"",a->history?"删除阅读记录":"删除图书",NULL);
        pn_w_icon(frame,PN_ICON_TRASH,(PN_UI_WIDTH-88)/2,260,88,PN_UI_INK);
        if(s==PN_OK)s=pn_font_size(font,34);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,title,PN_UI_MARGIN,440,620,2,46,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,a->history?"清除本书的阅读位置、最近阅读、已读标记和阅读统计。下次从头打开，书签和摘录保留。":"文件将从存储卡删除，无法撤销。阅读记录与书签会保留，重新导入同一本书后可以继续。",PN_UI_MARGIN,560,620,3,38,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,32);
        if(s==PN_OK)s=pn_w_button(font,frame,"取消",BUTTON_X,CONFIRM_Y,300,BUTTON_H,0u);
        if(s==PN_OK){pn_w_round_stroke(frame,352,CONFIRM_Y,300,BUTTON_H,PN_UI_RADIUS,3.0f,PN_UI_INK);s=pn_w_text_ex(font,frame,"删除",352,CONFIRM_Y+BUTTON_H/2+12,300,PN_ALIGN_CENTER,PN_UI_INK,true);}
        if(s==PN_OK && a->deleting){
            // 删除进行中：柔化底层确认页并叠加居中loading卡片遮罩，防止重复点击。
            // Deleting in progress: softly dim the confirmation backdrop and overlay a centered loading card to prevent duplicate taps.
            for(int y=0;y<frame->height;y+=2)for(int x=0;x<frame->width;x+=2){uint8_t px=pn_frame_get(frame,x,y);pn_frame_pixel(frame,x,y,px>11u?11u:px);}
            s=pn_w_loading(font,frame,"正在删除图书","正在移除文件，请稍候",-1,450);
            pn_w_round_stroke(frame,PN_UI_MARGIN,450,frame->width-2*PN_UI_MARGIN,300,PN_UI_CARD_RADIUS,2.5f,PN_UI_INK);
        }
    }else{
        // 底部面板：不加遮罩，书名、信息、路径与三个操作。/ Bottom sheet without a mask: title, information, path and three actions.
        pn_w_round_fill(frame,-2,SHEET_Y-4,PN_UI_WIDTH+4,PN_UI_HEIGHT-SHEET_Y+44,PN_UI_CHIP_RADIUS,PN_UI_SELECT);
        pn_w_round_fill(frame,0,SHEET_Y,PN_UI_WIDTH,PN_UI_HEIGHT-SHEET_Y+40,PN_UI_CHIP_RADIUS,PN_UI_PAPER);
        pn_w_round_stroke(frame,-2,SHEET_Y,PN_UI_WIDTH+4,PN_UI_HEIGHT-SHEET_Y+40,PN_UI_CHIP_RADIUS,2.0f,PN_UI_STROKE);
        pn_w_round_fill(frame,(PN_UI_WIDTH-64)/2,SHEET_Y+12,64,6,3,PN_UI_STROKE);
        s=pn_font_size(font,34);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,title,PN_UI_MARGIN,SHEET_Y+74,620,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK && *a->author)s=pn_w_text_ex(font,frame,pn_brand_label(a->author),PN_UI_MARGIN,SHEET_Y+108,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,info,PN_UI_MARGIN,SHEET_Y+140,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,frame,a->item.path,PN_UI_MARGIN,SHEET_Y+172,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,32);
        if(s==PN_OK)s=pn_w_button(font,frame,"打开",BUTTON_X,OPEN_Y,BUTTON_W,BUTTON_H,PN_W_SELECTED);
        if(s==PN_OK)s=pn_font_size(font,28);
        if(s==PN_OK)s=pn_w_button(font,frame,!a->favorites_known?"收藏不可用":a->favorite?"取消收藏":"加入收藏",BUTTON_X,FAVORITE_Y,302,BUTTON_H,a->favorites_known?0u:PN_W_DISABLED);
        if(s==PN_OK)s=pn_w_button(font,frame,!a->read_marks_known?"标记不可用":a->read_done?"标记未读":"标记已读",350,FAVORITE_Y,302,BUTTON_H,a->read_marks_known?0u:PN_W_DISABLED);
        if(s==PN_OK)s=pn_font_size(font,32);
        if(s==PN_OK)s=pn_w_button(font,frame,"删除文件",BUTTON_X,DELETE_Y,302,BUTTON_H,0u);
        if(s==PN_OK)s=pn_w_button(font,frame,"删除阅读记录",350,DELETE_Y,302,BUTTON_H,0u);
        if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"点上方空白处关闭",PN_UI_MARGIN,PN_UI_HEIGHT-14,620,PN_ALIGN_CENTER,PN_UI_MUTED,false);}
    }
    if(s==PN_OK && a->notice){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_text_ex(font,frame,a->notice,PN_UI_MARGIN,a->confirming?CONFIRM_Y-30:OPEN_Y-16,620,PN_ALIGN_CENTER,PN_UI_INK,true);}
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
int pn_book_actions_hit(const pn_book_actions_t *a,int x,int y){
    int uw=pn_ui_width(),uh=pn_ui_height();
    if(!a || a->deleting || x<0 || x>=uw || y<0 || y>=uh)return -1;
    if(pn_ui_landscape()){
        if(a->confirming){
            if(pn_w_header_hit(x,y,false)==1)return PN_BA_CANCEL;
            if(y>=524 && y<604){if(x>=268 && x<588)return PN_BA_CANCEL;if(x>=628 && x<948)return PN_BA_CONFIRM;}
            return -1;
        }
        enum { CX=248, CY=92, CW=720, CH=500, PX=280, PW=656, BW=320, BR=616, BH=72 };
        if(x<CX || x>=CX+CW || y<CY || y>=CY+CH)return PN_BA_CANCEL;
        if(y>=CY+196 && y<CY+196+BH && x>=PX && x<PX+PW)return PN_BA_OPEN;
        if(y>=CY+282 && y<CY+282+BH){
            if(x>=PX && x<PX+BW)return a->favorites_known?PN_BA_FAVORITE:-1;
            if(x>=BR && x<BR+BW)return a->read_marks_known?PN_BA_MARK_READ:-1;
            return -1;
        }
        if(y>=CY+368 && y<CY+368+BH){
            if(x>=PX && x<PX+BW)return PN_BA_DELETE;
            if(x>=BR && x<BR+BW)return PN_BA_HISTORY;
            return -1;
        }
        return -1;
    }
    if(a->confirming){
        if(pn_w_header_hit(x,y,false)==1)return PN_BA_CANCEL;
        if(y>=CONFIRM_Y && y<CONFIRM_Y+BUTTON_H){if(x>=BUTTON_X && x<BUTTON_X+300)return PN_BA_CANCEL;if(x>=352 && x<652)return PN_BA_CONFIRM;}
        return -1;
    }
    if(y<SHEET_Y)return PN_BA_CANCEL;
    if(x<BUTTON_X || x>=BUTTON_X+BUTTON_W)return -1;
    if(y>=OPEN_Y && y<OPEN_Y+BUTTON_H)return PN_BA_OPEN;
    if(y>=FAVORITE_Y && y<FAVORITE_Y+BUTTON_H){if(x<342)return a->favorites_known?PN_BA_FAVORITE:-1;return a->read_marks_known?PN_BA_MARK_READ:-1;}
    if(y>=DELETE_Y && y<DELETE_Y+BUTTON_H)return x<342?PN_BA_DELETE:PN_BA_HISTORY;
    return -1;
}
