/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：共享可视化状态栏设置页实现（纯绘制、坐标命中与状态流转）。
 * English: Shared visual status-bar settings UI implementation (pure drawing, hit testing, and state transitions).
 */
#include "pn_status_bar_ui.h"
#include "pn_widgets.h"
#include "pn_typeset_panel.h"
#include <stdio.h>

#define SBAR_W PN_UI_WIDTH
#define SBAR_H PN_UI_HEIGHT

enum {
    PREVIEW_Y=162, PREVIEW_H=224,
    CARD_X=32, CARD_W=620, CARD_INSET=16, CARD_RIGHT=CARD_X+CARD_W-CARD_INSET,
    BASIC_Y=437, BASIC_H=218, BASIC_LAYOUT_Y=449, BASIC_PROGRESS_Y=517, BASIC_FONT_Y=585,
    BASIC_X=200, BASIC_W=CARD_RIGHT-BASIC_X, BASIC_ROW_H=56, BASIC_BUTTON_W=104,
    MARGIN_Y=BASIC_Y+BASIC_H+16, STEP_Y=MARGIN_Y+14, STEP_H=50, STEP_W=288, STEP_X=CARD_RIGHT-STEP_W,
    COLUMN_Y=746, COLUMN_H=30, MATRIX_X=140, MATRIX_W=244, MATRIX_GAP=8,
    MATRIX_Y=786, MATRIX_H=62, MATRIX_PITCH=68, MATRIX_ROWS=3, MATRIX_BUTTON_W=64,
    MARGIN_OFF_H=118, FOOTER_H=64
};

static const char *const sbar_slot_names[PN_SBAR_SLOT_COUNT]={"空","时间","章节","书名","全书百分比","节号","电量","本章百分比","本章页码"};
static const char *const sbar_slot_samples[PN_SBAR_SLOT_COUNT]={"+","12:00","章节","书名","书42%","3/20","76%","章68%","3/8"};
static const char *const layout_labels[]={"双栏","上方","下方","关闭"};
static const uint8_t layout_positions[]={PN_SBAR_POS_DUAL,PN_SBAR_POS_TOP,PN_SBAR_POS_BOTTOM,PN_SBAR_POS_OFF};
static const int layout_actions[]={PN_SBAR_UI_POS_DUAL,PN_SBAR_UI_POS_TOP,PN_SBAR_UI_POS_BOTTOM,PN_SBAR_UI_POS_OFF};
static const char *const progress_labels[]={"全书","本章","关闭"};
static const char *const step_labels[]={"×1","×5","×10"};
static const char *const matrix_labels[MATRIX_ROWS]={"距屏边","左留白","右留白"};
static const int matrix_actions[MATRIX_ROWS][2]={
    {PN_SBAR_UI_MARGIN_DEC,PN_SBAR_UI_BOTTOM_MARGIN_DEC},
    {PN_SBAR_UI_TOP_LEFT_DEC,PN_SBAR_UI_BOTTOM_LEFT_DEC},
    {PN_SBAR_UI_TOP_LEFT_DEC+2,PN_SBAR_UI_BOTTOM_LEFT_DEC+2}
};


static void draw_dashed_box(pn_frame_t *f,int x,int y,int w,int h,uint8_t ink){
    for(int px=x;px<x+w;px+=8){int sw=(x+w-px>4)?4:(x+w-px);pn_frame_rect(f,px,y,sw,1,ink);pn_frame_rect(f,px,y+h-1,sw,1,ink);}
    for(int py=y;py<y+h;py+=8){int sh=(y+h-py>4)?4:(y+h-py);pn_frame_rect(f,x,py,1,sh,ink);pn_frame_rect(f,x+w-1,py,1,sh,ink);}
}

const char *pn_status_bar_ui_summary(const pn_status_bar_prefs_t *sb,bool book_hide_bars){
    if(book_hide_bars)return "本书隐藏";
    if(!sb || !sb->enabled)return "默认双栏";
    switch(sb->position){
        case PN_SBAR_POS_DUAL:return "自定义双栏";
        case PN_SBAR_POS_TOP:return "顶部单栏";
        case PN_SBAR_POS_BOTTOM:return "底部单栏";
        case PN_SBAR_POS_OFF:return "已关闭";
        default:return "默认双栏";
    }
}

pn_status_t pn_status_bar_ui_picker_modal(pn_font_t *font,pn_frame_t *f,const char *title,const char *subtitle,
    const char *const *items,unsigned count,int current){
    if(!font || !font->impl || !f || !f->pixels || !title || !items || !count)return PN_INVALID;
    int orig=font->pixels;
    if(f->width==1216 && f->height==684){
        const int row_h=54,rows=(int)((count+1u)/2u);
        const int mw=780,mh=92+rows*row_h+16;
        const int mx=(1216-mw)/2,my=(684-mh)/2;
        const int col_w=(mw-48)/2;
        pn_w_round_fill(f,mx+5,my+6,mw,mh,14,12);
        pn_w_round_fill(f,mx,my,mw,mh,14,PN_UI_PAPER);
        pn_w_round_stroke(f,mx,my,mw,mh,14,2.0f,PN_UI_INK);
        pn_status_t s=pn_font_size(font,28);
        if(s==PN_OK)s=pn_w_text_ex(font,f,title,mx+24,my+42,mw-48,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK && subtitle && *subtitle){
            s=pn_font_size(font,20);
            if(s==PN_OK)s=pn_w_text_ex(font,f,subtitle,mx+24,my+74,mw-48,PN_ALIGN_LEFT,5,false);
        }
        pn_frame_rect(f,mx+20,my+86,mw-40,2,8);
        pn_frame_rect(f,mx+mw/2,my+94,1,rows*row_h-8,12);
        if(s==PN_OK)s=pn_font_size(font,24);
        for(unsigned i=0;i<count && s==PN_OK;i++){
            int col=(int)(i%2u),row=(int)(i/2u);
            int rx=mx+24+col*col_w+(col?12:0),rw=col_w-12;
            int ry=my+92+row*row_h;
            if((int)i==current)pn_w_round_fill(f,rx-4,ry+4,rw,row_h-8,8,PN_UI_INK);
            s=pn_w_text_ex(font,f,items[i],rx+8,ry+35,rw-48,PN_ALIGN_LEFT,(int)i==current?PN_UI_PAPER:PN_UI_INK,(int)i==current);
            if((int)i==current)pn_w_icon(f,PN_ICON_CHECK,rx+rw-34,ry+15,24,PN_UI_PAPER);
            if(row+1<rows)pn_frame_rect(f,rx,ry+row_h-1,rw-8,1,13);
        }
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    const int row_h=64;
    const int mh=108+(int)count*row_h+12;
    const int mx=64,mw=556,my=(SBAR_H-mh)/2;
    pn_w_round_fill(f,mx+5,my+6,mw,mh,14,12);
    pn_w_round_fill(f,mx,my,mw,mh,14,PN_UI_PAPER);
    pn_w_round_stroke(f,mx,my,mw,mh,14,2.0f,PN_UI_INK);
    pn_status_t s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_text_ex(font,f,title,mx+28,my+46,mw-56,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK && subtitle && *subtitle){
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,subtitle,mx+28,my+82,mw-56,PN_ALIGN_LEFT,5,false);
    }
    pn_frame_rect(f,mx+20,my+98,mw-40,2,8);
    if(s==PN_OK)s=pn_font_size(font,28);
    for(unsigned i=0;i<count && s==PN_OK;i++){
        int ry=my+102+(int)i*row_h;
        bool selected=(int)i==current;
        if(selected)pn_w_round_fill(f,mx+16,ry+4,mw-32,row_h-8,12,PN_UI_INK);
        s=pn_w_text_ex(font,f,items[i],mx+28,ry+42,mw-96,PN_ALIGN_LEFT,selected?PN_UI_PAPER:PN_UI_INK,selected);
        if(selected)pn_w_icon(f,PN_ICON_CHECK,mx+mw-54,ry+18,28,PN_UI_PAPER);
        if(i+1<count)pn_frame_rect(f,mx+24,ry+row_h-1,mw-48,1,12);
    }
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}

int pn_status_bar_ui_picker_hit(unsigned count,int x,int y,int base_cmd,int close_cmd){
    if(pn_ui_landscape()){
        const int row_h=54,rows=(int)((count+1u)/2u);
        const int mw=780,mh=92+rows*row_h+16;
        const int mx=(1216-mw)/2,my=(684-mh)/2;
        if(x<mx || x>=mx+mw || y<my || y>=my+mh)return close_cmd;
        if(y>=my+92 && y<my+92+rows*row_h){
            int row=(y-(my+92))/row_h;
            if(x<mx+20 || x>=mx+mw-20 || (x>=mx+mw/2-8 && x<mx+mw/2+8))return -1;
            int col=(x>=mx+mw/2)?1:0;
            unsigned idx=(unsigned)(row*2+col);
            if(idx<count)return base_cmd+(int)idx;
        }
        return -1;
    }
    const int row_h=64;
    const int mh=108+(int)count*row_h+12;
    const int mx=64,mw=556,my=(SBAR_H-mh)/2;
    if(x<mx || x>=mx+mw || y<my || y>=my+mh)return close_cmd;
    if(x<mx+16 || x>=mx+mw-16)return -1;
    if(y>=my+102 && y<my+102+(int)count*row_h)return base_cmd+(y-(my+102))/row_h;
    return -1;
}

static int preview_bar_y(const pn_status_bar_prefs_t *sb,bool top,bool dual){
    // 预览压缩屏幕边距，保留用于点按的完整格子。/ Scale down screen-edge spacing while keeping the preview cells full size.
    int offset=(pn_status_bar_edge_margin(sb,!top)-8)/8;
    return top?PREVIEW_Y+(dual?12:22)+offset:PREVIEW_Y+PREVIEW_H-(dual?56:58)-offset;
}

// 等宽编辑格共用边界，左右偏移按预览宽度缩放。/ Draw and hit-test the same equal editing cells, with offsets scaled to the preview.
static int preview_side_inset(int offset){return 18+offset*3/5;}
static int preview_width(const pn_status_bar_prefs_t *sb,bool bottom){
    return 620-preview_side_inset(bottom?sb->bottom_left_px:sb->top_left_px)
        -preview_side_inset(bottom?sb->bottom_right_px:sb->top_right_px);
}
static int preview_left(const pn_status_bar_prefs_t *sb,bool bottom){
    return 32+preview_side_inset(bottom?sb->bottom_left_px:sb->top_left_px);
}
static bool side_visible(uint8_t pos,bool bottom){
    return pos==PN_SBAR_POS_DUAL || pos==(bottom?PN_SBAR_POS_BOTTOM:PN_SBAR_POS_TOP);
}
static int matrix_column_x(uint8_t pos,bool bottom){
    return MATRIX_X+(pos==PN_SBAR_POS_DUAL && bottom?MATRIX_W+MATRIX_GAP:0);
}
static int matrix_column_w(uint8_t pos){return pos==PN_SBAR_POS_DUAL?MATRIX_W:CARD_RIGHT-MATRIX_X;}
static int matrix_button_w(uint8_t pos){return pos==PN_SBAR_POS_DUAL?MATRIX_BUTTON_W:BASIC_BUTTON_W;}
static int margin_card_bottom(uint8_t pos){
    return pos==PN_SBAR_POS_OFF?MARGIN_Y+MARGIN_OFF_H:MATRIX_Y+(MATRIX_ROWS-1)*MATRIX_PITCH+MATRIX_H+16;
}
static int footer_y(uint8_t pos){return margin_card_bottom(pos)+18;}
static bool has_side_offsets(const pn_status_bar_prefs_t *sb){
    return sb->top_left_px || sb->top_right_px || sb->bottom_left_px || sb->bottom_right_px;
}
static pn_status_t draw_sbar_preview_row(pn_font_t *font,pn_frame_t *f,const pn_status_bar_prefs_t *sb,const uint8_t *slots,int bar_y,int bar_h,bool bottom,int pick_offset,int active_pick){
    const int sx0=preview_left(sb,bottom),sw=(preview_width(sb,bottom)-4*6)/5,sgap=6;
    int font_px=sb->font_px;
    pn_status_t s=pn_font_size(font,font_px);
    for(unsigned i=0;i<PN_SBAR_SLOTS && s==PN_OK;i++){
        int bx=sx0+(int)i*(sw+sgap);
        bool picked=(active_pick==pick_offset+(int)i);
        if(picked)pn_frame_rect(f,bx,bar_y,sw,bar_h,PN_UI_SURFACE);
        draw_dashed_box(f,bx,bar_y,sw,bar_h,picked?PN_UI_INK:6);
        uint8_t kind=slots[i]<PN_SBAR_SLOT_COUNT?slots[i]:0;
        if(kind==PN_SBAR_SLOT_BATTERY){
            pn_w_battery_status(f,bx+(sw-34)/2,bar_y+(bar_h-18)/2,34,18,76,false,PN_UI_INK);
        }else{
            s=pn_w_text_ex(font,f,sbar_slot_samples[kind],bx+4,bar_y+(bar_h+font_px)/2-2,sw-8,PN_ALIGN_CENTER,kind?PN_UI_INK:6,kind!=0);
        }
    }
    return s;
}

static pn_status_t draw_px_stepper(pn_font_t *font,pn_frame_t *f,int x,int y,int w,int h,int button,int value,int min,int max){
    const int left=x+button,right=x+w-button;
    pn_w_round_fill(f,x,y,w,h,14,PN_UI_PAPER);
    pn_w_round_stroke(f,x,y,w,h,14,1.5f,9);
    pn_w_round_fill(f,x+5,y+5,button-10,h-10,10,PN_UI_SURFACE);
    pn_w_round_stroke(f,x+5,y+5,button-10,h-10,10,1.0f,11);
    pn_w_round_fill(f,right+5,y+5,button-10,h-10,10,PN_UI_SURFACE);
    pn_w_round_stroke(f,right+5,y+5,button-10,h-10,10,1.0f,11);
    pn_w_icon(f,PN_ICON_MINUS,x+(button-24)/2,y+(h-24)/2,24,value>min?PN_UI_INK:PN_UI_DISABLED);
    pn_w_icon(f,PN_ICON_PLUS,right+(button-24)/2,y+(h-24)/2,24,value<max?PN_UI_INK:PN_UI_DISABLED);
    char label[16];
    snprintf(label,sizeof label,min<0 && value>0?"+%d px":"%d px",value);
    pn_status_t s=pn_font_size(font,w<=220?20:w==MATRIX_W?22:25);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,left+4,y+h/2+9,right-left-8,PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}

static int stepper_hit(int x,int left,int w,int button,int decrease){
    if(x>=left && x<left+button)return decrease;
    if(x>=left+w-button && x<left+w)return decrease+1;
    return -1;
}

// 分段与矩阵的绘制及命中使用同一边界。/ Share segment and matrix bounds between drawing and hit testing.
static int segment_edge(int x,int w,int count,int i){return x+i*w/count;}

static int segment_hit(int x,int y,int left,int top,int w,int h,int count){
    if(y<top || y>=top+h || x<left || x>=left+w)return -1;
    for(int i=0;i<count;i++)if(x<segment_edge(left,w,count,i+1))return i;
    return -1;
}

static pn_status_t draw_segments(pn_font_t *font,pn_frame_t *f,const char *const *labels,int count,
    int selected,int x,int y,int w,int h,int font_px){
    pn_w_round_fill(f,x,y,w,h,14,PN_UI_SURFACE);
    pn_w_round_stroke(f,x,y,w,h,14,1.5f,10);
    pn_status_t s=pn_font_size(font,font_px);
    for(int i=0;i<count && s==PN_OK;i++){
        int start=segment_edge(x,w,count,i),end=segment_edge(x,w,count,i+1);
        bool sel=i==selected;
        if(sel)pn_w_round_fill(f,start+4,y+4,end-start-8,h-8,10,PN_UI_INK);
        s=pn_w_text_ex(font,f,labels[i],start+4,y+h/2+8,end-start-8,PN_ALIGN_CENTER,sel?PN_UI_PAPER:PN_UI_INK,sel);
        if(i+1<count && !sel && i+1!=selected)pn_frame_rect(f,end,y+12,1,h-24,PN_UI_RULE);
    }
    return s;
}

static void draw_card(pn_frame_t *f,int y,int h){
    pn_w_round_fill(f,CARD_X,y,CARD_W,h,16,PN_UI_PAPER);
    pn_w_round_stroke(f,CARD_X,y,CARD_W,h,16,1.5f,9);
}

static pn_status_t draw_basic(pn_font_t *font,pn_frame_t *f,const pn_status_bar_prefs_t *sb,uint8_t pos){
    static const char *const labels[]={"布局","进度条","字号"};
    draw_card(f,BASIC_Y,BASIC_H);
    pn_status_t s=pn_font_size(font,25);
    for(int i=0;i<3 && s==PN_OK;i++){
        int y=BASIC_LAYOUT_Y+i*(BASIC_PROGRESS_Y-BASIC_LAYOUT_Y);
        s=pn_w_text_ex(font,f,labels[i],CARD_X+CARD_INSET,y+BASIC_ROW_H/2+9,144,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(i<2)pn_frame_rect(f,CARD_X+CARD_INSET,y+BASIC_ROW_H+6,CARD_W-2*CARD_INSET,1,PN_UI_SELECT);
    }
    int selected=0;
    for(int i=0;i<4;i++)if(layout_positions[i]==pos)selected=i;
    if(s==PN_OK)s=draw_segments(font,f,layout_labels,4,selected,BASIC_X,BASIC_LAYOUT_Y,BASIC_W,BASIC_ROW_H,24);
    if(s==PN_OK)s=draw_segments(font,f,progress_labels,3,sb->progress_bar,BASIC_X,BASIC_PROGRESS_Y,BASIC_W,BASIC_ROW_H,24);
    if(s==PN_OK)s=draw_px_stepper(font,f,BASIC_X,BASIC_FONT_Y,BASIC_W,BASIC_ROW_H,BASIC_BUTTON_W,sb->font_px,PN_SBAR_FONT_MIN,PN_SBAR_FONT_MAX);
    return s;
}

static pn_status_t draw_margin_matrix(pn_font_t *font,pn_frame_t *f,const pn_status_bar_prefs_t *sb,uint8_t pos,uint8_t mult){
    const int heading_y=STEP_Y+33;
    draw_card(f,MARGIN_Y,margin_card_bottom(pos)-MARGIN_Y);
    pn_status_t s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"边距微调",CARD_X+CARD_INSET,heading_y,118,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(pos==PN_SBAR_POS_OFF){
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"状态栏已关闭 · 切换上方「布局」可恢复调节",48,MARGIN_Y+88,588,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        return s;
    }
    int step=pn_margin_step_mult(mult);
    char step_text[24];
    snprintf(step_text,sizeof step_text,"步进 %d px",2*step);
    if(s==PN_OK)s=pn_font_size(font,21);
    if(s==PN_OK)s=pn_w_text_ex(font,f,step_text,170,heading_y,160,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(s==PN_OK)s=draw_segments(font,f,step_labels,3,step==10?2:step==5?1:0,STEP_X,STEP_Y,STEP_W,STEP_H,23);

    const int w=matrix_column_w(pos),button=matrix_button_w(pos);
    for(int bottom=0;bottom<2 && s==PN_OK;bottom++){
        if(!side_visible(pos,bottom))continue;
        int x=matrix_column_x(pos,bottom);
        pn_w_round_fill(f,x,COLUMN_Y,w,COLUMN_H,8,PN_UI_SURFACE);
        s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_ex(font,f,bottom?"下栏":"上栏",x,COLUMN_Y+22,w,PN_ALIGN_CENTER,PN_UI_MUTED,true);
    }
    const int values[MATRIX_ROWS][2]={
        {sb->margin_px,sb->bottom_margin_px},
        {sb->top_left_px,sb->bottom_left_px},
        {sb->top_right_px,sb->bottom_right_px}
    };
    for(int row=0;row<MATRIX_ROWS && s==PN_OK;row++){
        int y=MATRIX_Y+row*MATRIX_PITCH;
        s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_ex(font,f,matrix_labels[row],48,y+MATRIX_H/2+8,88,PN_ALIGN_LEFT,PN_UI_INK,true);
        for(int bottom=0;bottom<2 && s==PN_OK;bottom++){
            if(!side_visible(pos,bottom))continue;
            s=draw_px_stepper(font,f,matrix_column_x(pos,bottom),y,w,MATRIX_H,button,values[row][bottom],
                row?PN_SBAR_SIDE_MIN:0,row?PN_SBAR_SIDE_MAX:(int)PN_SBAR_MARGIN_MAX);
        }
    }
    return s;
}

/* 横屏状态栏设置双栏布局常量（1216×684：左实时预览+基本配置+恢复操作，右上下栏统一边距矩阵+提示）。
 * Landscape Status Bar Settings two-column constants (1216x684: preview/basic/footer left, unified margin matrix/note right). */
enum {
    SL_LX=32, SL_LW=564, SL_RX=620, SL_RW=564,
    SL_PREV_Y=158, SL_PREV_H=194, SL_HINT_Y=376,
    SL_BASIC_Y=392, SL_BASIC_H=192, SL_BROW_H=50, SL_BX=156, SL_BW=424, SL_BBTN=88,
    SL_FOOT_Y=598, SL_FOOT_H=58,
    SL_MAT_CARD_Y=158, SL_MAT_CARD_H=342, SL_MAT_OFF_H=124,
    SL_STEP_X=922, SL_STEP_Y=170, SL_STEP_W=246, SL_STEP_H=44,
    SL_COL_Y=228, SL_COL_H=28, SL_MX=724, SL_MW_DUAL=216, SL_MGAP=12,
    SL_MY=268, SL_MH=62, SL_MPITCH=72, SL_MBTN_DUAL=54,
    SL_NOTE_Y=514, SL_NOTE_H=142
};
static int land_preview_bar_y(const pn_status_bar_prefs_t *sb,bool top,bool dual){
    int offset=(pn_status_bar_edge_margin(sb,!top)-8)/10;
    if(offset>14)offset=14;
    if(offset<0)offset=0;
    return top?SL_PREV_Y+(dual?10:18)+offset:SL_PREV_Y+SL_PREV_H-(dual?52:54)-offset;
}
static int land_preview_side_inset(int offset){int v=14+offset/2;if(v<4)v=4;if(v>90)v=90;return v;}
static int land_preview_left(const pn_status_bar_prefs_t *sb,bool bottom){
    return SL_LX+land_preview_side_inset(bottom?sb->bottom_left_px:sb->top_left_px);
}
static int land_preview_width(const pn_status_bar_prefs_t *sb,bool bottom){
    return SL_LW-land_preview_side_inset(bottom?sb->bottom_left_px:sb->top_left_px)
        -land_preview_side_inset(bottom?sb->bottom_right_px:sb->top_right_px);
}
static pn_status_t draw_sbar_preview_row_in(pn_font_t *font,pn_frame_t *f,const pn_status_bar_prefs_t *sb,const uint8_t *slots,
    int sx0,int total_w,int bar_y,int bar_h,int pick_offset,int active_pick){
    const int sgap=6,sw=(total_w-4*sgap)/5;
    int font_px=sb->font_px;if(font_px>22 && sw<96)font_px=22;
    pn_status_t s=pn_font_size(font,font_px);
    for(unsigned i=0;i<PN_SBAR_SLOTS && s==PN_OK;i++){
        int bx=sx0+(int)i*(sw+sgap);
        bool picked=(active_pick==pick_offset+(int)i);
        if(picked)pn_frame_rect(f,bx,bar_y,sw,bar_h,PN_UI_SURFACE);
        draw_dashed_box(f,bx,bar_y,sw,bar_h,picked?PN_UI_INK:6);
        uint8_t kind=slots[i]<PN_SBAR_SLOT_COUNT?slots[i]:0;
        if(kind==PN_SBAR_SLOT_BATTERY){
            pn_w_battery_status(f,bx+(sw-34)/2,bar_y+(bar_h-18)/2,34,18,76,false,PN_UI_INK);
        }else{
            s=pn_w_text_ex(font,f,sbar_slot_samples[kind],bx+4,bar_y+(bar_h+font_px)/2-2,sw-8,PN_ALIGN_CENTER,kind?PN_UI_INK:6,kind!=0);
        }
    }
    return s;
}
static pn_status_t render_landscape_sbar(pn_font_t *font,pn_frame_t *f,const pn_status_bar_prefs_t *sb,
    int pick_slot,uint8_t step_mult,pn_sbar_ui_scope_t scope,const char *back_label,const char *notice){
    uint8_t eff_pos=sb->enabled?sb->position:(uint8_t)PN_SBAR_POS_DUAL;
    pn_status_t s=pn_w_header(font,f,(back_label && *back_label)?back_label:"< 返回","状态栏设置",NULL);
    int orig=font->pixels;
    if(scope==PN_SBAR_SCOPE_GLOBAL){
        const char *mode_sub=!sb->enabled?"全局默认 · 默认双栏（未独立设置的书籍自动生效）"
            :eff_pos==PN_SBAR_POS_DUAL?"全局默认 · 自定义上下双栏（未独立设置的书籍生效）"
            :eff_pos==PN_SBAR_POS_TOP?"全局默认 · 顶部单栏（未独立设置的书籍生效）"
            :eff_pos==PN_SBAR_POS_BOTTOM?"全局默认 · 底部单栏（未独立设置的书籍生效）"
            :"全局默认 · 关闭状态栏（未独立设置的书籍生效）";
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,mode_sub,32,146,1152,PN_ALIGN_LEFT,sb->enabled?PN_UI_INK:5,sb->enabled!=0);}
    }else{
        bool indep=(scope==PN_SBAR_SCOPE_BOOK_CUSTOM);
        pn_w_round_fill(f,32,122,118,30,8,indep?PN_UI_INK:PN_UI_SURFACE);
        pn_w_round_stroke(f,32,122,118,30,8,1.5f,indep?PN_UI_INK:7);
        if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,f,indep?"本书独立":"跟随全局",32,144,118,PN_ALIGN_CENTER,indep?PN_UI_PAPER:PN_UI_INK,true);}
        const char *scope_note=indep?"仅对本书生效 · 不影响全局与其他书籍":"使用全局设置 · 修改任一项转为本书独立";
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,scope_note,162,145,1022,PN_ALIGN_LEFT,indep?PN_UI_INK:5,indep);}
    }
    // 左栏：实时预览卡 / Left column: live reading bar preview card
    pn_w_round_fill(f,SL_LX+2,SL_PREV_Y+2,SL_LW-4,SL_PREV_H,16,PN_UI_SELECT);
    pn_w_round_fill(f,SL_LX,SL_PREV_Y,SL_LW,SL_PREV_H,16,PN_UI_PAPER);
    pn_w_round_stroke(f,SL_LX,SL_PREV_Y,SL_LW,SL_PREV_H,16,1.5f,8);
    bool bar_dual=(eff_pos==PN_SBAR_POS_DUAL),bar_top=(eff_pos==PN_SBAR_POS_TOP),bar_bot=(eff_pos==PN_SBAR_POS_BOTTOM),bar_off=(eff_pos==PN_SBAR_POS_OFF);
    int top_y=land_preview_bar_y(sb,true,bar_dual),bottom_y=land_preview_bar_y(sb,false,bar_dual);
    int bar_h=bar_dual?42:44;
    int text_y0=(bar_dual || bar_top)?top_y+bar_h+14:SL_PREV_Y+20;
    int text_end=(bar_dual || bar_bot)?bottom_y-12:SL_PREV_Y+SL_PREV_H-(bar_off?42:14);
    for(int y=text_y0;y+8<=text_end;y+=24){
        pn_frame_rect(f,SL_LX+24,y,246,8,12);
        pn_frame_rect(f,SL_LX+294,y,y+32>text_end?152:246,8,12);
    }
    if(!bar_off && sb->progress_bar!=PN_SBAR_PROG_OFF){
        int line_y=(bar_top?top_y:bottom_y)-7;
        int left=land_preview_left(sb,!bar_top),width=land_preview_width(sb,!bar_top);
        pn_frame_rect(f,left,line_y,width,3,12);
        pn_frame_rect(f,left,line_y,width*(sb->progress_bar==PN_SBAR_PROG_BOOK?55:33)/100,4,4);
    }
    if(s==PN_OK && (bar_dual || bar_top))s=draw_sbar_preview_row_in(font,f,sb,sb->slots,land_preview_left(sb,false),land_preview_width(sb,false),top_y,bar_h,0,pick_slot);
    if(s==PN_OK && (bar_dual || bar_bot))s=draw_sbar_preview_row_in(font,f,sb,bar_dual?sb->bottom_slots:sb->slots,land_preview_left(sb,true),land_preview_width(sb,true),bottom_y,bar_h,bar_dual?(int)PN_SBAR_SLOTS:0,pick_slot);
    if(s==PN_OK && bar_off){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,f,"状态栏已关闭（纯全屏正文）",SL_LX+16,SL_PREV_Y+SL_PREV_H-18,SL_LW-32,PN_ALIGN_CENTER,5,false);}
    const char *hint=bar_dual?"点上方或下方虚线格子，分别配置上下栏内容":bar_off?"可点下方「布局」重新开启双栏或单栏":"点状态栏上的虚线格子，换显示内容";
    if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,f,hint,SL_LX,SL_HINT_Y,SL_LW,PN_ALIGN_CENTER,5,false);}
    // 左中：布局 / 进度条 / 字号卡 / Left-middle: layout, progress bar, font size card
    pn_w_round_fill(f,SL_LX,SL_BASIC_Y,SL_LW,SL_BASIC_H,16,PN_UI_PAPER);
    pn_w_round_stroke(f,SL_LX,SL_BASIC_Y,SL_LW,SL_BASIC_H,16,1.5f,9);
    static const char *const blabels[]={"布局","进度条","字号"};
    for(int i=0;i<3 && s==PN_OK;i++){
        int ry=SL_BASIC_Y+10+i*60;
        s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_ex(font,f,blabels[i],SL_LX+16,ry+SL_BROW_H/2+8,108,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(i<2)pn_frame_rect(f,SL_LX+16,ry+SL_BROW_H+5,SL_LW-32,1,PN_UI_SELECT);
    }
    int selected=0;for(int i=0;i<4;i++)if(layout_positions[i]==eff_pos)selected=i;
    if(s==PN_OK)s=draw_segments(font,f,layout_labels,4,selected,SL_BX,SL_BASIC_Y+10,SL_BW,SL_BROW_H,22);
    if(s==PN_OK)s=draw_segments(font,f,progress_labels,3,sb->progress_bar,SL_BX,SL_BASIC_Y+70,SL_BW,SL_BROW_H,22);
    if(s==PN_OK)s=draw_px_stepper(font,f,SL_BX,SL_BASIC_Y+130,SL_BW,SL_BROW_H,SL_BBTN,sb->font_px,PN_SBAR_FONT_MIN,PN_SBAR_FONT_MAX);
    // 左底：作用域操作 / Left-bottom: scope actions
    if(scope==PN_SBAR_SCOPE_BOOK_CUSTOM){
        pn_w_round_fill(f,SL_LX,SL_FOOT_Y,312,SL_FOOT_H,14,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,"恢复全局状态栏",SL_LX,SL_FOOT_Y+37,312,PN_ALIGN_CENTER,PN_UI_PAPER,true);}
        pn_w_round_fill(f,SL_LX+324,SL_FOOT_Y,240,SL_FOOT_H,14,PN_UI_SURFACE);
        pn_w_round_stroke(f,SL_LX+324,SL_FOOT_Y,240,SL_FOOT_H,14,1.5f,8);
        if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"本书恢复默认",SL_LX+324,SL_FOOT_Y+37,240,PN_ALIGN_CENTER,PN_UI_INK,false);}
    }else if(scope==PN_SBAR_SCOPE_BOOK_GLOBAL){
        pn_w_round_fill(f,SL_LX,SL_FOOT_Y,SL_LW,SL_FOOT_H,14,PN_UI_SURFACE);
        pn_w_round_stroke(f,SL_LX,SL_FOOT_Y,SL_LW,SL_FOOT_H,14,1.0f,12);
        if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,f,"当前跟随全局状态栏 · 调整任一项即转为本书独立",SL_LX+14,SL_FOOT_Y+36,SL_LW-28,PN_ALIGN_CENTER,5,false);}
    }else if(sb->enabled || has_side_offsets(sb)){
        pn_w_round_fill(f,SL_LX,SL_FOOT_Y,SL_LW,SL_FOOT_H,14,PN_UI_SURFACE);
        pn_w_round_stroke(f,SL_LX,SL_FOOT_Y,SL_LW,SL_FOOT_H,14,1.5f,8);
        if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,"恢复默认（经典双栏）",SL_LX+20,SL_FOOT_Y+37,SL_LW-64,PN_ALIGN_LEFT,PN_UI_INK,true);}
        pn_w_icon(f,PN_ICON_CHEVRON,SL_LX+SL_LW-40,SL_FOOT_Y+17,24,6);
    }else{
        pn_w_round_fill(f,SL_LX,SL_FOOT_Y,SL_LW,SL_FOOT_H,14,PN_UI_SURFACE);
        pn_w_round_stroke(f,SL_LX,SL_FOOT_Y,SL_LW,SL_FOOT_H,14,1.0f,12);
        if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,f,"经典双栏 · 右侧可直接微调上下栏独立边距",SL_LX+14,SL_FOOT_Y+36,SL_LW-28,PN_ALIGN_CENTER,5,false);}
    }
    // 右栏：上下栏独立边距矩阵 / Right column: top/bottom independent margin matrix
    int mat_h=eff_pos==PN_SBAR_POS_OFF?SL_MAT_OFF_H:SL_MAT_CARD_H;
    pn_w_round_fill(f,SL_RX,SL_MAT_CARD_Y,SL_RW,mat_h,16,PN_UI_PAPER);
    pn_w_round_stroke(f,SL_RX,SL_MAT_CARD_Y,SL_RW,mat_h,16,1.5f,9);
    if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,"边距微调",SL_RX+16,SL_STEP_Y+30,108,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(eff_pos==PN_SBAR_POS_OFF){
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,"状态栏已关闭 · 切换左侧「布局」可恢复调节",SL_RX+16,SL_MAT_CARD_Y+88,SL_RW-32,PN_ALIGN_CENTER,PN_UI_MUTED,false);}
    }else{
        int step=pn_margin_step_mult(step_mult);
        char step_text[24];snprintf(step_text,sizeof step_text,"步进 %d px",2*step);
        if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,f,step_text,SL_RX+132,SL_STEP_Y+30,152,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
        if(s==PN_OK)s=draw_segments(font,f,step_labels,3,step==10?2:step==5?1:0,SL_STEP_X,SL_STEP_Y,SL_STEP_W,SL_STEP_H,21);
        int cw=eff_pos==PN_SBAR_POS_DUAL?SL_MW_DUAL:(SL_RX+SL_RW-16-SL_MX);
        int btn=eff_pos==PN_SBAR_POS_DUAL?SL_MBTN_DUAL:SL_BBTN;
        for(int bottom=0;bottom<2 && s==PN_OK;bottom++){
            if(!side_visible(eff_pos,bottom))continue;
            int cx=SL_MX+(eff_pos==PN_SBAR_POS_DUAL && bottom?SL_MW_DUAL+SL_MGAP:0);
            pn_w_round_fill(f,cx,SL_COL_Y,cw,SL_COL_H,8,PN_UI_SURFACE);
            s=pn_font_size(font,19);
            if(s==PN_OK)s=pn_w_text_ex(font,f,bottom?"下栏":"上栏",cx,SL_COL_Y+20,cw,PN_ALIGN_CENTER,PN_UI_MUTED,true);
        }
        const int values[MATRIX_ROWS][2]={{sb->margin_px,sb->bottom_margin_px},{sb->top_left_px,sb->bottom_left_px},{sb->top_right_px,sb->bottom_right_px}};
        for(int row=0;row<MATRIX_ROWS && s==PN_OK;row++){
            int ry=SL_MY+row*SL_MPITCH;
            s=pn_font_size(font,21);
            if(s==PN_OK)s=pn_w_text_ex(font,f,matrix_labels[row],SL_RX+16,ry+SL_MH/2+7,84,PN_ALIGN_LEFT,PN_UI_INK,true);
            for(int bottom=0;bottom<2 && s==PN_OK;bottom++){
                if(!side_visible(eff_pos,bottom))continue;
                int cx=SL_MX+(eff_pos==PN_SBAR_POS_DUAL && bottom?SL_MW_DUAL+SL_MGAP:0);
                s=draw_px_stepper(font,f,cx,ry,cw,SL_MH,btn,values[row][bottom],row?PN_SBAR_SIDE_MIN:0,row?PN_SBAR_SIDE_MAX:(int)PN_SBAR_MARGIN_MAX);
            }
        }
    }
    // 右底说明卡 / Right-bottom guidance & status card
    pn_w_round_fill(f,SL_RX,SL_NOTE_Y,SL_RW,SL_NOTE_H,16,PN_UI_SURFACE);
    pn_w_round_stroke(f,SL_RX,SL_NOTE_Y,SL_RW,SL_NOTE_H,16,1.0f,12);
    pn_w_round_fill(f,SL_RX+12,SL_NOTE_Y+18,4,SL_NOTE_H-36,2,4);
    const char *note_txt=(notice && *notice)?notice:"横屏下横排与竖排统一使用上下状态栏，支持独立设置上下栏距屏边与左右留白；点击左侧虚线格即可切换 10 格显示内容。";
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,note_txt,SL_RX+28,SL_NOTE_Y+46,SL_RW-44,3u,32,4,false);}
    if(s==PN_OK && pick_slot>=0 && pick_slot<(int)(PN_SBAR_SLOTS*2u)){
        bool is_bot=(pick_slot>=(int)PN_SBAR_SLOTS);
        int idx=is_bot?(pick_slot-(int)PN_SBAR_SLOTS):pick_slot;
        char stitle[48];
        if(bar_dual)snprintf(stitle,sizeof stitle,"%s第 %d 格显示内容",is_bot?"底栏":"顶栏",idx+1);
        else snprintf(stitle,sizeof stitle,"第 %d 格显示内容",idx+1);
        int cur=(int)(is_bot?sb->bottom_slots[idx]:sb->slots[idx]);
        const char *modal_sub=(scope==PN_SBAR_SCOPE_GLOBAL)?"点按选项立即保存为全局默认":"点按选项立即保存为本书独立设置";
        s=pn_status_bar_ui_picker_modal(font,f,stitle,modal_sub,sbar_slot_names,PN_SBAR_SLOT_COUNT,cur);
    }
    pn_status_t r=pn_font_size(font,orig);
    return s==PN_OK?r:s;
}

pn_status_t pn_status_bar_ui_render(pn_font_t *font,pn_frame_t *f,const pn_status_bar_prefs_t *sb,
    int pick_slot,uint8_t step_mult,pn_sbar_ui_scope_t scope,const char *back_label,const char *notice){
    if(!font || !font->impl || !f || !f->pixels || !sb)return PN_INVALID;
    bool interface_text=font->interface_text;
    font->interface_text=true;
    if(f->width==1216 && f->height==684){
        pn_status_t ls=render_landscape_sbar(font,f,sb,pick_slot,step_mult,scope,back_label,notice);
        font->interface_text=interface_text;
        return ls;
    }
    uint8_t eff_pos=sb->enabled?sb->position:(uint8_t)PN_SBAR_POS_DUAL;
    pn_status_t s=pn_w_header(font,f,(back_label && *back_label)?back_label:"< 返回","状态栏设置",NULL);
    int orig=font->pixels;
    if(scope==PN_SBAR_SCOPE_GLOBAL){
        const char *mode_sub=!sb->enabled?"全局默认 · 默认双栏（未独立设置的书籍自动生效）"
            :eff_pos==PN_SBAR_POS_DUAL?"全局默认 · 自定义上下双栏（未独立设置的书籍生效）"
            :eff_pos==PN_SBAR_POS_TOP?"全局默认 · 顶部单栏（未独立设置的书籍生效）"
            :eff_pos==PN_SBAR_POS_BOTTOM?"全局默认 · 底部单栏（未独立设置的书籍生效）"
            :"全局默认 · 关闭状态栏（未独立设置的书籍生效）";
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,f,mode_sub,32,148,620,PN_ALIGN_CENTER,sb->enabled?PN_UI_INK:5,sb->enabled!=0);}
    }else{
        bool indep=(scope==PN_SBAR_SCOPE_BOOK_CUSTOM);
        pn_w_round_fill(f,32,124,118,32,8,indep?PN_UI_INK:PN_UI_SURFACE);
        pn_w_round_stroke(f,32,124,118,32,8,1.5f,indep?PN_UI_INK:7);
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,indep?"本书独立":"跟随全局",32,147,118,PN_ALIGN_CENTER,indep?PN_UI_PAPER:PN_UI_INK,true);}
        const char *scope_note=indep?"仅对本书生效 · 不影响全局与其他书籍":"使用全局设置 · 修改任一项转为本书独立";
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,f,scope_note,162,148,490,PN_ALIGN_LEFT,indep?PN_UI_INK:5,indep);}
    }
    // 顶部可视化阅读页预览框（x=32..652, y=162..386）/ Top visual reading page preview card.
    const int px=32,py=PREVIEW_Y,pw=620,ph=PREVIEW_H;
    pn_w_round_fill(f,px+2,py+2,pw-4,ph,16,PN_UI_SELECT);
    pn_w_round_fill(f,px,py,pw,ph,16,PN_UI_PAPER);
    pn_w_round_stroke(f,px,py,pw,ph,16,1.5f,8);
    bool bar_dual=(eff_pos==PN_SBAR_POS_DUAL);
    bool bar_top=(eff_pos==PN_SBAR_POS_TOP);
    bool bar_bot=(eff_pos==PN_SBAR_POS_BOTTOM);
    bool bar_off=(eff_pos==PN_SBAR_POS_OFF);
    int top_y=preview_bar_y(sb,true,bar_dual),bottom_y=preview_bar_y(sb,false,bar_dual);
    int bar_h=bar_dual?44:46;
    int text_y0=(bar_dual || bar_top)?top_y+bar_h+18:py+24;
    int text_end=(bar_dual || bar_bot)?bottom_y-14:py+ph-(bar_off?48:16);
    for(int y=text_y0;y+10<=text_end;y+=28){
        pn_frame_rect(f,px+28,y,y+38>text_end?340:564,10,12);
    }
    if(!bar_off && sb->progress_bar!=PN_SBAR_PROG_OFF){
        int line_y=(bar_top?top_y:bottom_y)-8;
        int left=preview_left(sb,!bar_top),width=preview_width(sb,!bar_top);
        pn_frame_rect(f,left,line_y,width,3,12);
        pn_frame_rect(f,left,line_y,width*(sb->progress_bar==PN_SBAR_PROG_BOOK?55:33)/100,4,4);
    }
    if(s==PN_OK && (bar_dual || bar_top))s=draw_sbar_preview_row(font,f,sb,sb->slots,top_y,bar_h,false,0,pick_slot);
    if(s==PN_OK && (bar_dual || bar_bot))s=draw_sbar_preview_row(font,f,sb,bar_dual?sb->bottom_slots:sb->slots,
        bottom_y,bar_h,true,bar_dual?(int)PN_SBAR_SLOTS:0,pick_slot);
    if(s==PN_OK && bar_off){
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"状态栏已关闭（纯全屏正文）",px+20,py+ph-24,pw-40,PN_ALIGN_CENTER,5,false);
    }
    const char *hint=bar_dual?"点上方或下方虚线格子，分别配置上下栏内容":bar_off?"可点下方「布局」重新开启双栏或单栏":"点状态栏上的虚线格子，换显示内容";
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,hint,32,414,620,PN_ALIGN_CENTER,5,false);}

    if(s==PN_OK)s=draw_basic(font,f,sb,eff_pos);
    if(s==PN_OK)s=draw_margin_matrix(font,f,sb,eff_pos,step_mult);

    // 底部操作按作用域显示。/ Footer actions follow the settings scope.
    int ry=footer_y(eff_pos);
    if(scope==PN_SBAR_SCOPE_BOOK_CUSTOM){
        pn_w_round_fill(f,32,ry,344,FOOTER_H,16,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_text_ex(font,f,"恢复全局状态栏",32,ry+41,344,PN_ALIGN_CENTER,PN_UI_PAPER,true);}
        pn_w_round_fill(f,392,ry,260,FOOTER_H,16,PN_UI_SURFACE);
        pn_w_round_stroke(f,392,ry,260,FOOTER_H,16,1.5f,8);
        if(s==PN_OK){s=pn_font_size(font,25);if(s==PN_OK)s=pn_w_text_ex(font,f,"本书恢复默认",392,ry+41,260,PN_ALIGN_CENTER,PN_UI_INK,false);}
    }else if(scope==PN_SBAR_SCOPE_BOOK_GLOBAL){
        if(s==PN_OK)s=pn_w_callout(font,f,"当前已跟随全局状态栏；调整上方任意项将仅对本书生效。",ry,FOOTER_H,2u);
    }else if(sb->enabled || has_side_offsets(sb)){
        pn_w_round_fill(f,32,ry,620,FOOTER_H,16,PN_UI_SURFACE);
        pn_w_round_stroke(f,32,ry,620,FOOTER_H,16,1.5f,8);
        if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_text_ex(font,f,"恢复默认（经典双栏）",56,ry+41,500,PN_ALIGN_LEFT,PN_UI_INK,true);}
        pn_w_icon(f,PN_ICON_CHEVRON,606,ry+20,24,6);
    }else{
        if(s==PN_OK)s=pn_w_callout(font,f,"经典双栏 · 调整左右边距可保留当前布局",ry,FOOTER_H,2u);
    }
    if(s==PN_OK && notice && *notice){
        s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,notice,PN_UI_MARGIN+8,ry+88,604,1,24,PN_UI_MUTED,false);
    }

    // 格子内容选择浮层（支持双栏顶/底共 10 格）/ Floating slot content picker modal (10 slots in dual mode).
    if(s==PN_OK && pick_slot>=0 && pick_slot<(int)(PN_SBAR_SLOTS*2u)){
        bool is_bot=(pick_slot>=(int)PN_SBAR_SLOTS);
        int idx=is_bot?(pick_slot-(int)PN_SBAR_SLOTS):pick_slot;
        char stitle[48];
        if(bar_dual)snprintf(stitle,sizeof stitle,"%s第 %d 格显示内容",is_bot?"底栏":"顶栏",idx+1);
        else snprintf(stitle,sizeof stitle,"第 %d 格显示内容",idx+1);
        int cur=(int)(is_bot?sb->bottom_slots[idx]:sb->slots[idx]);
        const char *modal_sub=(scope==PN_SBAR_SCOPE_GLOBAL)?"点按选项立即保存为全局默认":"点按选项立即保存为本书独立设置";
        s=pn_status_bar_ui_picker_modal(font,f,stitle,modal_sub,sbar_slot_names,PN_SBAR_SLOT_COUNT,cur);
    }
    pn_status_t r=pn_font_size(font,orig);
    font->interface_text=interface_text;
    return s==PN_OK?r:s;
}

int pn_status_bar_ui_hit(const pn_status_bar_prefs_t *sb,int pick_slot,pn_sbar_ui_scope_t scope,int x,int y){
    int lw=pn_ui_width(),lh=pn_ui_height();
    if(!sb || x<0 || x>=lw || y<0 || y>=lh)return -1;
    if(pick_slot>=0)return pn_status_bar_ui_picker_hit(PN_SBAR_SLOT_COUNT,x,y,PN_SBAR_UI_PICK_BASE,PN_SBAR_UI_MODAL_CLOSE);
    if(pn_w_settings_header_hit(x,y,false)==1)return PN_SBAR_UI_BACK;
    uint8_t eff_pos=sb->enabled?sb->position:(uint8_t)PN_SBAR_POS_DUAL;
    if(pn_ui_landscape()){
        for(int bottom=0;bottom<2;bottom++){
            if(!side_visible(eff_pos,bottom))continue;
            bool dual=eff_pos==PN_SBAR_POS_DUAL;
            int y0=land_preview_bar_y(sb,!bottom,dual);
            if(y<y0 || y>=y0+(dual?42:44))continue;
            int sx0=land_preview_left(sb,bottom),sw=(land_preview_width(sb,bottom)-4*6)/5;
            for(int i=0;i<(int)PN_SBAR_SLOTS;i++){
                int bx=sx0+i*(sw+6);
                if(x>=bx && x<bx+sw)return (bottom && dual?PN_SBAR_UI_BSLOT_BASE:PN_SBAR_UI_SLOT_BASE)+i;
            }
        }
        int part=segment_hit(x,y,SL_BX,SL_BASIC_Y+10,SL_BW,SL_BROW_H,4);
        if(part>=0)return layout_actions[part];
        part=segment_hit(x,y,SL_BX,SL_BASIC_Y+70,SL_BW,SL_BROW_H,3);
        if(part>=0)return PN_SBAR_UI_PROG_BASE+part;
        if(y>=SL_BASIC_Y+130 && y<SL_BASIC_Y+130+SL_BROW_H)
            return stepper_hit(x,SL_BX,SL_BW,SL_BBTN,PN_SBAR_UI_FONT_DEC);
        if(eff_pos!=PN_SBAR_POS_OFF){
            part=segment_hit(x,y,SL_STEP_X,SL_STEP_Y,SL_STEP_W,SL_STEP_H,3);
            if(part>=0)return PN_SBAR_UI_STEP_BASE+part;
            int cw=eff_pos==PN_SBAR_POS_DUAL?SL_MW_DUAL:(SL_RX+SL_RW-16-SL_MX);
            int btn=eff_pos==PN_SBAR_POS_DUAL?SL_MBTN_DUAL:SL_BBTN;
            for(int row=0;row<MATRIX_ROWS;row++){
                int y0=SL_MY+row*SL_MPITCH;
                if(y<y0 || y>=y0+SL_MH)continue;
                for(int bottom=0;bottom<2;bottom++){
                    if(!side_visible(eff_pos,bottom))continue;
                    int cx=SL_MX+(eff_pos==PN_SBAR_POS_DUAL && bottom?SL_MW_DUAL+SL_MGAP:0);
                    int action=stepper_hit(x,cx,cw,btn,matrix_actions[row][bottom]);
                    if(action>=0)return action;
                }
            }
        }
        if(y>=SL_FOOT_Y && y<SL_FOOT_Y+SL_FOOT_H){
            if(scope==PN_SBAR_SCOPE_BOOK_CUSTOM){
                if(x>=SL_LX && x<SL_LX+312)return PN_SBAR_UI_USE_GLOBAL;
                if(x>=SL_LX+324 && x<SL_LX+SL_LW)return PN_SBAR_UI_RESET;
            }else if(scope==PN_SBAR_SCOPE_GLOBAL && (sb->enabled || has_side_offsets(sb)) && x>=SL_LX && x<SL_LX+SL_LW){
                return PN_SBAR_UI_RESET;
            }
        }
        return -1;
    }
    for(int bottom=0;bottom<2;bottom++){
        if(!side_visible(eff_pos,bottom))continue;
        bool dual=eff_pos==PN_SBAR_POS_DUAL;
        int y0=preview_bar_y(sb,!bottom,dual);
        if(y<y0 || y>=y0+(dual?44:46))continue;
        int sx0=preview_left(sb,bottom),sw=(preview_width(sb,bottom)-4*6)/5;
        for(int i=0;i<(int)PN_SBAR_SLOTS;i++){
            int bx=sx0+i*(sw+6);
            if(x>=bx && x<bx+sw)return (bottom && dual?PN_SBAR_UI_BSLOT_BASE:PN_SBAR_UI_SLOT_BASE)+i;
        }
    }
    int part=segment_hit(x,y,BASIC_X,BASIC_LAYOUT_Y,BASIC_W,BASIC_ROW_H,4);
    if(part>=0)return layout_actions[part];
    part=segment_hit(x,y,BASIC_X,BASIC_PROGRESS_Y,BASIC_W,BASIC_ROW_H,3);
    if(part>=0)return PN_SBAR_UI_PROG_BASE+part;
    if(y>=BASIC_FONT_Y && y<BASIC_FONT_Y+BASIC_ROW_H)
        return stepper_hit(x,BASIC_X,BASIC_W,BASIC_BUTTON_W,PN_SBAR_UI_FONT_DEC);
    if(eff_pos!=PN_SBAR_POS_OFF){
        part=segment_hit(x,y,STEP_X,STEP_Y,STEP_W,STEP_H,3);
        if(part>=0)return PN_SBAR_UI_STEP_BASE+part;
        for(int row=0;row<MATRIX_ROWS;row++){
            int y0=MATRIX_Y+row*MATRIX_PITCH;
            if(y<y0 || y>=y0+MATRIX_H)continue;
            for(int bottom=0;bottom<2;bottom++){
                if(!side_visible(eff_pos,bottom))continue;
                int action=stepper_hit(x,matrix_column_x(eff_pos,bottom),matrix_column_w(eff_pos),
                    matrix_button_w(eff_pos),matrix_actions[row][bottom]);
                if(action>=0)return action;
            }
        }
    }
    int footer=footer_y(eff_pos);
    if(y>=footer && y<footer+FOOTER_H){
        if(scope==PN_SBAR_SCOPE_BOOK_CUSTOM){
            if(x>=32 && x<376)return PN_SBAR_UI_USE_GLOBAL;
            if(x>=392 && x<652)return PN_SBAR_UI_RESET;
        }else if(scope==PN_SBAR_SCOPE_GLOBAL && (sb->enabled || has_side_offsets(sb)) && x>=32 && x<652){
            return PN_SBAR_UI_RESET;
        }
    }
    return -1;
}

bool pn_status_bar_ui_apply(pn_status_bar_prefs_t *prefs,int *pick_slot,uint8_t *step_mult,int action,bool *changed){
    if(changed)*changed=false;
    if(!prefs || !pick_slot || !step_mult)return false;
    if(action>=PN_SBAR_UI_STEP_BASE && action<PN_SBAR_UI_STEP_BASE+3){
        *step_mult=pn_margin_step_select(*step_mult,(unsigned)(action-PN_SBAR_UI_STEP_BASE));
        return true;
    }
    if(action==PN_SBAR_UI_MODAL_CLOSE){*pick_slot=-1;return true;}
    if(action>=PN_SBAR_UI_SLOT_BASE && action<PN_SBAR_UI_SLOT_BASE+(int)PN_SBAR_SLOTS){*pick_slot=action-PN_SBAR_UI_SLOT_BASE;return true;}
    if(action>=PN_SBAR_UI_BSLOT_BASE && action<PN_SBAR_UI_BSLOT_BASE+(int)PN_SBAR_SLOTS){*pick_slot=(int)PN_SBAR_SLOTS+(action-PN_SBAR_UI_BSLOT_BASE);return true;}
    pn_status_bar_prefs_t next=*prefs;
    if(!next.enabled)next.position=PN_SBAR_POS_DUAL;
    if(action>=PN_SBAR_UI_PICK_BASE && action<PN_SBAR_UI_PICK_BASE+(int)PN_SBAR_SLOT_COUNT && *pick_slot>=0 && *pick_slot<(int)(PN_SBAR_SLOTS*2u)){
        next.enabled=1;
        if(*pick_slot<(int)PN_SBAR_SLOTS)next.slots[*pick_slot]=(uint8_t)(action-PN_SBAR_UI_PICK_BASE);
        else next.bottom_slots[*pick_slot-(int)PN_SBAR_SLOTS]=(uint8_t)(action-PN_SBAR_UI_PICK_BASE);
        *pick_slot=-1;
    }else if(action==PN_SBAR_UI_POS_DUAL){next.enabled=1;next.position=PN_SBAR_POS_DUAL;}
    else if(action==PN_SBAR_UI_POS_TOP){next.enabled=1;next.position=PN_SBAR_POS_TOP;}
    else if(action==PN_SBAR_UI_POS_BOTTOM){next.enabled=1;next.position=PN_SBAR_POS_BOTTOM;}
    else if(action==PN_SBAR_UI_POS_OFF){next.enabled=1;next.position=PN_SBAR_POS_OFF;}
    else if(action==PN_SBAR_UI_FONT_DEC){if(next.font_px<=PN_SBAR_FONT_MIN)return true;next.enabled=1;next.font_px--;}
    else if(action==PN_SBAR_UI_FONT_INC){if(next.font_px>=PN_SBAR_FONT_MAX)return true;next.enabled=1;next.font_px++;}
    else if(action>=PN_SBAR_UI_PROG_BASE && action<PN_SBAR_UI_PROG_BASE+3){next.enabled=1;next.progress_bar=(uint8_t)(action-PN_SBAR_UI_PROG_BASE);}
    else if(action==PN_SBAR_UI_MARGIN_DEC || action==PN_SBAR_UI_MARGIN_INC ||
            action==PN_SBAR_UI_BOTTOM_MARGIN_DEC || action==PN_SBAR_UI_BOTTOM_MARGIN_INC){
        bool bottom=action>=PN_SBAR_UI_BOTTOM_MARGIN_DEC;
        if(!side_visible(next.position,bottom))return false;
        uint16_t *edge=bottom?&next.bottom_margin_px:&next.margin_px;
        bool increase=action==PN_SBAR_UI_MARGIN_INC || action==PN_SBAR_UI_BOTTOM_MARGIN_INC;
        int step=2*pn_margin_step_mult(*step_mult);
        int margin=*edge+(increase?step:-step);
        if(margin<0)margin=0;
        if(margin>(int)PN_SBAR_MARGIN_MAX)margin=PN_SBAR_MARGIN_MAX;
        if(margin==*edge)return true;
        next.enabled=1;*edge=(uint16_t)margin;
    }else if(action>=PN_SBAR_UI_TOP_LEFT_DEC && action<PN_SBAR_UI_BOTTOM_MARGIN_DEC){
        unsigned index=(unsigned)(action-PN_SBAR_UI_TOP_LEFT_DEC);
        if(!side_visible(next.position,index>=4))return false;
        int16_t *offsets[]={&next.top_left_px,&next.top_right_px,&next.bottom_left_px,&next.bottom_right_px};
        int16_t *offset=offsets[index/2];
        int step=2*pn_margin_step_mult(*step_mult);
        int value=*offset+(index%2?step:-step);
        if(value<PN_SBAR_SIDE_MIN)value=PN_SBAR_SIDE_MIN;
        if(value>PN_SBAR_SIDE_MAX)value=PN_SBAR_SIDE_MAX;
        if(value==*offset)return true;
        *offset=(int16_t)value;
    }
    else if(action==PN_SBAR_UI_RESET){next=pn_status_bar_prefs_default();}
    else return false;
    *prefs=next;
    if(changed)*changed=true;
    return true;
}
