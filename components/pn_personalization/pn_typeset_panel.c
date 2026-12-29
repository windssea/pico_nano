/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_typeset_panel.h"
#include "pn_layout_picker.h"
#include "pn_builtin_art.h"
#include "pn_landscape_prefs.h"
#include "pn_viewport.h"
#include "pn_orientation.h"
#include "pn_settings_ui.h"
#include "pn_widgets.h"
#include <stdio.h>
#include <string.h>

static void preview_column_guide(pn_frame_t *frame,const pn_style_t *style,int x,int left,int top,int bottom,int start,int end,int px,int pitch){
    if(!style || !style->reading_line || start>=end)return;
    bool follow=style->reading_line_follow!=0;
    int from=follow?start:top,to=follow?end:bottom;
    int pos=x-(follow?(px+11)/12:(pitch>px?(pitch-px)/2:0))-style->reading_line_offset;
    if(pos<left || pos>=x+px)return;
    pn_typeset_preview_guide_axis(frame,true,style->reading_line,style->reading_line_shade,from,to-from,pos,pn_style_guide_thickness(style),style->reading_line_dash,style->reading_line_gap,px,follow);
}
pn_status_t pn_typeset_preview_columns(pn_font_t *font,pn_frame_t *frame,const char *text,int left,int top,int right,int bottom,int pitch,int step,int indent,const pn_style_t *style){
    int px=font->pixels,x=right-px,y=top+indent;
    if(y+px>bottom)y=top;
    int start=y,end=y;
    while(*text && x>=left){
        if(*text=='\n' || y+px>bottom){
            preview_column_guide(frame,style,x,left,top,bottom,start,end,px,pitch);
            bool paragraph=*text=='\n';if(paragraph)text++;
            x-=pitch+(paragraph && style?px*style->gap_percent/100:0);y=top+(paragraph?indent:0);start=end=y;continue;
        }
        size_t n=1;while(n<4 && ((unsigned char)text[n]&0xc0)==0x80)n++;
        char glyph[5]={0};memcpy(glyph,text,n);text+=n;
        pn_status_t s=pn_w_text_ex(font,frame,glyph,x,y+px*7/8,px+2,PN_ALIGN_CENTER,0,false);
        if(s!=PN_OK)return s;
        end=y+px;y+=step;
    }
    if(x>=left)preview_column_guide(frame,style,x,left,top,bottom,start,end,px,pitch);
    return PN_OK;
}

int pn_margin_step_mult(uint8_t m){return (m==5u || m==10u)?(int)m:1;}
pn_status_t pn_margin_step_bar(pn_font_t *font,pn_frame_t *frame,int y,int base,uint8_t mult_raw){
    int mult=pn_margin_step_mult(mult_raw);
    char lbl[32];snprintf(lbl,sizeof lbl,"步进 %d px",base*mult);
    pn_status_t s=pn_font_size(font,23);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,lbl,32,y+38,240,PN_ALIGN_LEFT,mult>1?PN_UI_INK:5,mult>1);
    static const char *const ml[3]={"×1","×5","×10"};
    static const int mv[3]={1,5,10};
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(frame,292,y,360,58,8,false);
    else{
        pn_w_round_fill(frame,292,y,360,58,14,PN_UI_SURFACE);
        pn_w_round_stroke(frame,292,y,360,58,14,1.5f,10);
    }
    if(s==PN_OK)s=pn_font_size(font,24);
    for(int i=0;i<3 && s==PN_OK;i++){
        int cx=292+i*120;bool sel=(mult==mv[i]);
        if(sel)pn_w_round_fill(frame,cx+4,y+4,112,50,10,PN_UI_INK);
        s=pn_w_text_ex(font,frame,ml[i],cx+4,y+38,112,PN_ALIGN_CENTER,sel?PN_UI_PAPER:2,sel);
        if(i<2 && !sel && mult!=mv[i+1])pn_frame_rect(frame,cx+120,y+15,1,28,PN_UI_RULE);
    }
    return s;
}
uint8_t pn_margin_step_select(uint8_t current,unsigned choice){
    static const uint8_t scales[]={1,5,10};
    uint8_t next=scales[choice];
    return current==next?1:next;
}
void pn_typeset_preview_guide_axis(pn_frame_t *frame,bool vertical,unsigned style,unsigned shade,int x0,int width,int y,int thickness,uint8_t custom_dash,uint8_t custom_gap,int font_pixels,bool follow){
    if(!frame || !frame->pixels || style<1u || style>3u || width<=0 || y<0 || y>=(vertical?frame->width:frame->height))return;
    int h=thickness<1?1:(thickness>3?3:thickness);
    int limit=vertical?frame->width:frame->height;
    if(y+h>limit)h=limit-y;
    if(h<=0)return;
    static const uint8_t inks[4]={10,7,4,0};
    uint8_t ink=inks[shade<4?shade:0];
    if(style==3u){if(vertical)pn_frame_rect(frame,y,x0,h,width,ink);else pn_frame_rect(frame,x0,y,width,h,ink);return;}
    int dash=style==1?19:2,gap=style==1?12:11;
    if(follow){
        int px=(font_pixels>=20 && font_pixels<=PN_STYLE_BODY_MAX_PIXELS)?font_pixels:44;
        if(style==1){dash=px*19/44;if(dash<10)dash=10;if(dash>32)dash=32;gap=px*12/44;if(gap<6)gap=6;if(gap>20)gap=20;}
        else{dash=h+1;if(dash>4)dash=4;gap=px*11/44;if(gap<6)gap=6;if(gap>20)gap=20;}
    }
    if(custom_dash>=4u && custom_dash<=40u)dash=(int)custom_dash;
    if(custom_gap>=4u && custom_gap<=40u)gap=(int)custom_gap;
    int period=dash+gap;if(period<2)period=2;
    for(int x=0;x<width;x+=period){int w=width-x;if(w>dash)w=dash;if(vertical)pn_frame_rect(frame,y,x0+x,h,w,ink);else pn_frame_rect(frame,x0+x,y,w,h,ink);}
}
void pn_typeset_preview_guide(pn_frame_t *frame,unsigned style,unsigned shade,int x0,int width,int y,int thickness,uint8_t custom_dash,uint8_t custom_gap,int font_pixels,bool follow){
    pn_typeset_preview_guide_axis(frame,false,style,shade,x0,width,y,thickness,custom_dash,custom_gap,font_pixels,follow);
}
enum {
    /* 顶部预览卡片 / Top live preview card */
    PREVIEW_X = 32,
    PREVIEW_Y = 138,
    PREVIEW_W = 620,
    PREVIEW_H = 170,
    PREVIEW_HEADER_Y = 180,

    /* 快捷预设与命名方案 / Presets and named profiles bar */
    PRESET_Y = 322,
    PRESET_H = 56,

    /* 分类页签（基础排版 / 样式与显示，统一圆角雾面轨道风格）/ Category tab bar (unified rounded fog-track style) */
    TAB_Y = 388,
    TAB_H = 64,

    /* 分页 0：5×2 半宽卡片网格（10 张卡片：阅读方向+8 步进+独立边距详调入口）/ Tab 0: 5x2 half-width card grid (10 cards: direction + 8 steppers + margins detail) */
    STEP_GRID_X = 32,
    STEP_GRID_Y = 470,
    STEP_COL_PITCH = 320,
    STEP_ROW_PITCH = 126,
    STEP_CELL_W = 300,
    STEP_CELL_H = 112,
    STEP_BTN_Y_OFF = 42,
    STEP_BTN_W = 74,
    STEP_BTN_H = 58,
    STEP_HIT_TOP_OFF = 40,
    STEP_HIT_SIDE_W = 92,
    DIR_SEG_X_OFF = 12,
    DIR_SEG_Y_OFF = 42,
    DIR_SEG_W = 276,
    DIR_SEG_H = 58,
    DIR_HIT_LEFT_MIN = 10,
    DIR_HIT_LEFT_MAX = 148,
    DIR_HIT_RIGHT_MIN = 152,
    DIR_HIT_RIGHT_MAX = 290,

    /* 分页 1：两组 2×2 样式与显示卡片 / Tab 1: two grouped 2x2 sections */
    STYLE_GROUP0_Y = 490,
    STYLE_ROW0_Y = 504,
    STYLE_ROW1_Y = 636,
    STYLE_GROUP1_Y = 794,
    STYLE_ROW2_Y = 808,
    STYLE_ROW3_Y = 940,
    STYLE_CELL_W = 300,
    STYLE_CELL_H = 116,

    BASIC_CELL_COUNT = 10
};

typedef enum {
    BASIC_KIND_DIRECTION = 0, ///< 半宽阅读方向分段卡（横排/竖排）/ Half-width reading direction segmented card
    BASIC_KIND_STEPPER = 1,   ///< 半宽步进调节卡（-/+ 或 </>）/ Half-width stepper card
    BASIC_KIND_MARGINS = 2    ///< 独立边距详调入口卡 / Dedicated 4-side margin detail entry card
} basic_cell_kind_t;

/// 基础排版页的十张半宽卡片（5 行 × 2 列，绘制和命中共用）。/ Ten half-width cards on the basic tab (5x2 grid, shared by drawing and hit testing).
static const struct {
    const char *label;      ///< 卡片标题 / Card title
    int command;            ///< 主命令（步进项为减少命令，加一为增加）/ Primary command (decrement for steppers, +1 increments)
    basic_cell_kind_t kind; ///< 卡片形态 / Card kind
    bool choice;            ///< 档位切换用 </> 图标，数值调节用 -/+ / Choice steppers use </> icons, numeric use -/+
} basic_cells[BASIC_CELL_COUNT]={
    {"阅读方向", PN_SETUI_DIRECTION,      BASIC_KIND_DIRECTION, false},
    {"字号",     PN_SETUI_GSTYLE_ADJ,     BASIC_KIND_STEPPER,   false},
    {"行距",     PN_SETUI_GSTYLE_ADJ+2,   BASIC_KIND_STEPPER,   false},
    {"段距",     PN_SETUI_GSTYLE_ADJ+4,   BASIC_KIND_STEPPER,   false},
    {"边距",     PN_SETUI_GSTYLE_ADJ+6,   BASIC_KIND_STEPPER,   true},
    {"边距详调", PN_SETUI_GSTYLE_MARGINS, BASIC_KIND_MARGINS,   false},
    {"首行缩进", PN_SETUI_GSTYLE_ADJ+8,   BASIC_KIND_STEPPER,   false},
    {"字间距",   PN_SETUI_GSTYLE_ADJ+10,  BASIC_KIND_STEPPER,   false},
    {"字重",     PN_SETUI_GSTYLE_ADJ+12,  BASIC_KIND_STEPPER,   true},
    {"清晰度",   PN_SETUI_GSTYLE_ADJ+14,  BASIC_KIND_STEPPER,   true}
};

/// 样式与显示页的八张分组卡片（上组字体与装饰，下组阅读辅助与栏位）。/ Eight grouped cards on the style tab (top: fonts & styling, bottom: guides & chrome).
static const struct {
    const char *label; ///< 卡片标题 / Card title
    int command; ///< 触发命令 / Dispatched command
    bool toggle; ///< 右侧开关型卡片 / Trailing toggle-switch card
} style_cells[8]={
    {"正文字体",PN_SETUI_GSTYLE_FONTS,false},   {"背景",PN_SETUI_GSTYLE_BG,false},
    {"章节标题",PN_SETUI_GSTYLE_CHAPTER,false}, {"引号格式",PN_SETUI_GSTYLE_QUOTE,false},
    {"阅读线微调",PN_SETUI_GSTYLE_GUIDE,false}, {"状态栏设置",PN_SETUI_STATUS_BAR,false},
    {"上下栏",PN_SETUI_GSTYLE_BARS,true},       {"书内图片",PN_SETUI_GSTYLE_IMAGES,true}
};

/// 返回样式与显示页第 row（0..3）行的顶部坐标。/ Return the top Y coordinate for row 0..3 on the style tab.
static int style_row_top(unsigned row){
    static const int tops[4]={STYLE_ROW0_Y,STYLE_ROW1_Y,STYLE_ROW2_Y,STYLE_ROW3_Y};
    return tops[row<4u?row:3u];
}

/// 绘制分类页签栏（基础排版 / 样式与显示，复用共享雾面胶囊分页签语言）。/ Draw the category tab bar using the shared fog-track capsule style.
static pn_status_t draw_tab_bar(pn_font_t *font,pn_frame_t *f,unsigned tab){
    static const char *const titles[PN_TYPESET_TAB_COUNT]={"基础排版","样式与显示"};
    return pn_w_tabs(font,f,titles,PN_TYPESET_TAB_COUNT,tab,TAB_Y,TAB_H);
}

/// 绘制半宽阅读方向卡片（上方标题，下方横排/竖排二选一分段轨道）。/ Draw the half-width reading-direction card with top label and bottom horizontal/vertical segmented toggle.
static pn_status_t draw_direction_cell(pn_font_t *font,pn_frame_t *f,bool vertical,int x,int y,bool selected){
    if(pn_w_theme()!=PN_THEME_DEFAULT){
        pn_frame_rect(f,x,y+STEP_CELL_H-1,STEP_CELL_W,1,selected?0:10);
        if(selected)pn_frame_rect(f,x,y+6,3,24,0);
    }
    else{
        pn_w_round_fill(f,x+2,y+2,STEP_CELL_W-4,STEP_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,STEP_CELL_W,STEP_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,STEP_CELL_W,STEP_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"阅读方向",x+16,y+30,268,PN_ALIGN_LEFT,4,false);
    int tx=x+DIR_SEG_X_OFF,ty=y+DIR_SEG_Y_OFF;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,tx,ty,DIR_SEG_W,DIR_SEG_H,8,false);
    else{
        pn_w_round_fill(f,tx,ty,DIR_SEG_W,DIR_SEG_H,12,PN_UI_SURFACE);
        pn_w_round_stroke(f,tx,ty,DIR_SEG_W,DIR_SEG_H,12,1.5f,10);
    }
    static const char *const opts[2]={"横排","竖排"};
    if(s==PN_OK)s=pn_font_size(font,24);
    for(unsigned i=0;i<2 && s==PN_OK;i++){
        int sx=tx+4+(int)i*136,sw=132;
        bool active=(i==1)==vertical;
        if(active && pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,sx,ty+4,sw,DIR_SEG_H-8,0,true);
        else if(active)pn_w_round_fill(f,sx,ty+4,sw,DIR_SEG_H-8,9,PN_UI_INK);
        s=pn_w_text_ex(font,f,opts[i],sx+4,ty+37,sw-8,PN_ALIGN_CENTER,active?PN_UI_PAPER:4,active);
    }
    return s;
}

/// 绘制半宽步进调节卡片：上方标题，下方左右大按钮与居中数值。/ Draw a half-width stepper card: top label with centered large buttons and value below.
static pn_status_t draw_stepper_cell(pn_font_t *font,pn_frame_t *f,unsigned index,const char *value,int x,int y,bool selected){
    const char *label=basic_cells[index].label;
    bool choice=basic_cells[index].choice;
    if(pn_w_theme()!=PN_THEME_DEFAULT){
        pn_frame_rect(f,x,y+STEP_CELL_H-1,STEP_CELL_W,1,selected?0:10);
        if(selected)pn_frame_rect(f,x,y+6,3,24,0);
    }
    else{
        pn_w_round_fill(f,x+2,y+2,STEP_CELL_W-4,STEP_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,STEP_CELL_W,STEP_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,STEP_CELL_W,STEP_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+16,y+30,268,PN_ALIGN_LEFT,4,false);
    int by=y+STEP_BTN_Y_OFF,lx=x+10,rx=x+STEP_CELL_W-10-STEP_BTN_W;
    if(pn_w_theme()!=PN_THEME_DEFAULT){
        pn_w_theme_box(f,lx,by,rx+STEP_BTN_W-lx,STEP_BTN_H,6,false);
        pn_frame_rect(f,lx+STEP_BTN_W,by+10,1,STEP_BTN_H-20,9);
        pn_frame_rect(f,rx,by+10,1,STEP_BTN_H-20,9);
    }
    else{
        pn_w_round_fill(f,lx,by,STEP_BTN_W,STEP_BTN_H,10,PN_UI_SURFACE);
        pn_w_round_stroke(f,lx,by,STEP_BTN_W,STEP_BTN_H,10,1.5f,8);
    }
    if(pn_w_theme()==PN_THEME_DEFAULT){
        pn_w_round_fill(f,rx,by,STEP_BTN_W,STEP_BTN_H,10,PN_UI_SURFACE);
        pn_w_round_stroke(f,rx,by,STEP_BTN_W,STEP_BTN_H,10,1.5f,8);
    }
    pn_w_icon(f,choice?PN_ICON_BACK:PN_ICON_MINUS,lx+(STEP_BTN_W-24)/2,by+(STEP_BTN_H-24)/2,24,PN_UI_INK);
    pn_w_icon(f,choice?PN_ICON_CHEVRON:PN_ICON_PLUS,rx+(STEP_BTN_W-24)/2,by+(STEP_BTN_H-24)/2,24,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_text_ex(font,f,value,lx+STEP_BTN_W+2,by+STEP_BTN_H/2+10,rx-(lx+STEP_BTN_W)-4,PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}

/// 绘制半宽「边距详调」独立入口卡片：上方标题，下方四周边距实时摘要与右箭头。
/// Draw the dedicated half-width "Margin Details" entry card: top label, live 4-side margin summary and trailing chevron.
static pn_status_t draw_margins_detail_cell(pn_font_t *font,pn_frame_t *f,const pn_style_t *st,int x,int y,bool selected){
    char summary[48];
    snprintf(summary,sizeof summary,"上%d 下%d 左%d 右%d",
        pn_style_margin_top(st),pn_style_margin_bottom(st),
        pn_style_margin_left(st),pn_style_margin_right(st));
    if(pn_w_theme()!=PN_THEME_DEFAULT){
        pn_frame_rect(f,x,y+STEP_CELL_H-1,STEP_CELL_W,1,selected?0:10);
        if(selected)pn_frame_rect(f,x,y+6,3,24,0);
    }
    else{
        pn_w_round_fill(f,x+2,y+2,STEP_CELL_W-4,STEP_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,STEP_CELL_W,STEP_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,STEP_CELL_W,STEP_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"边距详调",x+16,y+30,236,PN_ALIGN_LEFT,4,false);
    if(s==PN_OK)s=pn_font_size(font,21);
    if(s==PN_OK)s=pn_w_text_ex(font,f,summary,x+16,y+81,242,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_w_icon(f,PN_ICON_CHEVRON,x+262,y+46,22,6);
    return s;
}

/// 绘制样式与显示页的统一导航卡或开关卡。/ Draw a unified navigation or toggle card on the style-and-display tab.
static pn_status_t draw_style_cell(pn_font_t *font,pn_frame_t *f,unsigned index,const char *value,const char *subtitle,bool on,int x,int y,bool selected){
    const char *label=style_cells[index].command==PN_SETUI_GSTYLE_IMAGES && value?value:style_cells[index].label;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,x,y,STYLE_CELL_W,STYLE_CELL_H,selected?0:9,false);
    else{
        pn_w_round_fill(f,x+2,y+2,STYLE_CELL_W-4,STYLE_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,STYLE_CELL_W,STYLE_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,STYLE_CELL_W,STYLE_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    if(style_cells[index].toggle){
        pn_status_t s=pn_font_size(font,25);
        if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+18,y+48,186,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK && subtitle && *subtitle){
            s=pn_font_size(font,19);
            if(s==PN_OK)s=pn_w_text_ex(font,f,subtitle,x+18,y+84,186,PN_ALIGN_LEFT,5,false);
        }
        pn_w_toggle(f,x+218,y+40,on);
        return s;
    }
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+18,y+36,236,PN_ALIGN_LEFT,5,false);
    if(s==PN_OK)s=pn_font_size(font,25);
    if(s==PN_OK)s=pn_w_text_ex(font,f,value,x+18,y+84,236,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_w_icon(f,PN_ICON_CHEVRON,x+264,y+47,22,6);
    return s;
}

/* 横屏排版面板常量（1216×684 左右分栏，左实时4组合预览+预设/分页，右3×3+2正交主控）。
 * Landscape typesetting panel constants (1216x684 split: left 4-combo live preview/presets/tabs, right orthogonal toggles + 3x3 grid). */
enum {
    LP_PREV_X=32, LP_PREV_Y=306, LP_PREV_W=220, LP_PREV_H=188, LP_PREV_HEAD_Y=350,
    LP_PRESET_Y=510, LP_PRESET_H=62, LP_PRESET_W=104, LP_PRESET_PITCH=76,
    LP_FOOT_Y=592,
    LP_RIGHT_X=PN_W_SETTINGS_X, LP_RIGHT_W=PN_W_SETTINGS_W,
    LP_TOG_W=438, LP_TOG_H=104, LP_TOG_GAP=16,
    LP_GRID_Y=248, LP_GRID_ROW_PITCH=114, LP_GRID_CELL_W=288, LP_GRID_COL_PITCH=302, LP_GRID_CELL_H=104,
    LP_ST_R0_Y=134, LP_ST_R1_Y=222,
    LP_ST_G1_Y=336, LP_ST_R2_Y=350, LP_ST_R3_Y=438,
    LP_ST_CELL_W=438, LP_ST_CELL_H=76,
    LP_DIV_Y=524, LP_DIV_H=56, LP_GUTTER_X=LP_RIGHT_X+LP_ST_CELL_W+LP_TOG_GAP,
    LP_MINUS_X=LP_GUTTER_X+148, LP_STEP_W=68, LP_PLUS_X=LP_GUTTER_X+LP_ST_CELL_W-16-LP_STEP_W
};

static pn_status_t draw_land_seg(pn_font_t *font,pn_frame_t *f,const char *const *labels,unsigned count,int selected,int x,int y,int w,int h,bool disabled){
    int orig=font->pixels;
    pn_w_round_fill(f,x,y,w,h,12,PN_UI_SURFACE);
    pn_w_round_stroke(f,x,y,w,h,12,1.5f,disabled?PN_UI_SELECT:10);
    int pad=4,iw=w-2*pad,ih=h-2*pad;
    pn_status_t s=pn_font_size(font,count>=4u?21:23);
    int base=y+h/2+font->pixels*3/8;
    for(unsigned i=0;i<count && s==PN_OK;i++){
        int x0=x+pad+(int)(iw*(int)i/(int)count);
        int x1=x+pad+(int)(iw*(int)(i+1)/(int)count);
        int cw=x1-x0;
        bool on=(int)i==selected;
        if(on && !disabled)pn_w_round_fill(f,x0+1,y+pad,cw-2,ih,9,PN_UI_INK);
        else if(on && disabled){pn_w_round_fill(f,x0+1,y+pad,cw-2,ih,9,PN_UI_SELECT);pn_w_round_stroke(f,x0+1,y+pad,cw-2,ih,9,1.0f,PN_UI_ACTIVE);}
        else if(i+1<count && (int)(i+1)!=selected)pn_frame_rect(f,x1,y+12,1,h-24,disabled?PN_UI_SELECT:PN_UI_RULE);
        uint8_t ink=disabled?(on?6u:8u):(on?PN_UI_PAPER:2u);
        s=pn_w_text_ex(font,f,labels[i],x0+2,base,cw-4,PN_ALIGN_CENTER,ink,on && !disabled);
    }
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}

static int preview_gutter_px(uint16_t gutter_px){
    int g=(int)gutter_px/2;
    if(g<8)g=8;
    if(g>56)g=56;
    return g&~1;
}

static pn_status_t draw_landscape_preview(pn_font_t *font,pn_frame_t *f,const pn_style_t *st,const pn_typeset_panel_t *panel){
    pn_landscape_prefs_t lp=pn_landscape_prefs_active();
    bool dual=lp.columns==PN_LAND_COL_DUAL;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,LP_PREV_X,LP_PREV_Y,LP_PREV_W,LP_PREV_H,6,false);
    else{
        pn_w_round_fill(f,LP_PREV_X+2,LP_PREV_Y+2,LP_PREV_W-4,LP_PREV_H,16,PN_UI_SELECT);
        pn_w_round_fill(f,LP_PREV_X,LP_PREV_Y,LP_PREV_W,LP_PREV_H,16,PN_UI_PAPER);
        pn_w_round_stroke(f,LP_PREV_X,LP_PREV_Y,LP_PREV_W,LP_PREV_H,16,1.5f,9);
    }
    pn_status_t s=pn_font_size(font,20);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"全屏预览",LP_PREV_X+14,LP_PREV_Y+30,168,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_w_icon(f,PN_ICON_CHEVRON,LP_PREV_X+184,LP_PREV_Y+12,20,PN_UI_INK);
    pn_frame_rect(f,LP_PREV_X+14,LP_PREV_HEAD_Y,LP_PREV_W-28,1,PN_UI_SELECT);
    if(s!=PN_OK)return s;
    if(panel->notice && *panel->notice){
        s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,panel->notice,LP_PREV_X+16,LP_PREV_HEAD_Y+36,LP_PREV_W-32,4,30,PN_UI_INK,true);
        return s;
    }
    pn_font_t *sample=panel->body?panel->body:font;
    bool ui_size=sample->interface_text;sample->interface_text=false;
    pn_font_t *prior=pn_w_reading_fallback(panel->sample_fallback);
    int saved_weight=pn_font_weight_level(sample),saved_clarity=pn_font_clarity_level(sample);
    int saved_px=sample->pixels;
    int px=(int)st->pixels*(dual?1:2)/3;
    if(px<(dual?18:22))px=dual?18:22;
    if(px>(dual?24:30))px=dual?24:30;
    int pitch=px*(int)st->line_percent/100;if(pitch<px+4)pitch=px+4;
    int bx=LP_PREV_X+16,by=LP_PREV_HEAD_Y+14,bw=LP_PREV_W-32,bh=LP_PREV_Y+LP_PREV_H-14-by;
    if(dual && lp.divider_style!=PN_LAND_DIVIDER_NONE)
        pn_viewport_draw_hairline(f,bx+bw/2,by,bh,by,by+bh);
    s=pn_font_size(sample,px);
    if(s==PN_OK)s=pn_font_weight(sample,st->weight);
    if(s==PN_OK)s=pn_font_clarity(sample,st->clarity);
    const char *txt_a=dual && !st->vertical?"字与字之间留一点距离\n让阅读回到舒适的节奏":"字与字之间，留出恰好的距离。让阅读回到舒适，把时间留给文字。";
    const char *txt_b=st->vertical?"山高月小，水落石出。开卷有益，静以修身，淡泊明志。":"山高月小 水落石出\n开卷有益 静以修身";
    if(s==PN_OK && st->vertical){
        if(dual){
            int g=preview_gutter_px(lp.gutter_px),pw=(bw-g)/2;
            s=pn_typeset_preview_columns(sample,f,txt_a,bx+pw+g,by,bx+bw,by+bh,pitch,px,0,st);
            if(s==PN_OK)s=pn_typeset_preview_columns(sample,f,txt_b,bx,by,bx+pw,by+bh,pitch,px,0,st);
        }else{
            s=pn_typeset_preview_columns(sample,f,txt_a,bx,by,bx+bw,by+bh,pitch,px,0,st);
        }
    }else if(s==PN_OK){
        int ascent=px*4/5,descent=px/5;(void)pn_font_vertical(sample,&ascent,&descent);
        int first_base=by+ascent+2;
        int avail=by+bh-first_base-descent;
        unsigned room=avail>=0?1u+(unsigned)(avail/pitch):1u;
        if(room>6u)room=6u;
        if(dual){
            int g=preview_gutter_px(lp.gutter_px),pw=(bw-g)/2;
            s=pn_w_text_flow(sample,f,txt_a,bx,first_base,pw,room,pitch,px*(int)st->indent_em/2,px*64*(int)st->tracking_percent/100,NULL);
            if(s==PN_OK)s=pn_w_text_flow(sample,f,txt_b,bx+pw+g,first_base,pw,room,pitch,px*(int)st->indent_em/2,px*64*(int)st->tracking_percent/100,NULL);
        }else{
            unsigned used=0;
            s=pn_w_text_flow(sample,f,txt_a,bx,first_base,bw,room,pitch,px*(int)st->indent_em,px*64*(int)st->tracking_percent/100,&used);
            if(s==PN_OK && st->reading_line){
                int gap=pitch-ascent-descent;if(gap<0)gap=0;
                bool follow=st->reading_line_follow!=0;int thick=pn_style_guide_thickness(st);
                for(unsigned li=0;li<used;li++){
                    int gx0=bx+((follow && li==0)?(px*(int)st->indent_em):0);
                    int gw=bw-((follow && li==0)?(px*(int)st->indent_em):0);
                    int gy=first_base+(int)li*pitch+descent+(follow?(px>=36?px/12:3):gap/2)+st->reading_line_offset;
                    if(gy>LP_PREV_HEAD_Y+4 && gy<LP_PREV_Y+LP_PREV_H-4 && gw>0)pn_typeset_preview_guide(f,st->reading_line,st->reading_line_shade,gx0,gw,gy,thick,st->reading_line_dash,st->reading_line_gap,px,follow);
                }
            }
        }
    }
    pn_w_reading_fallback(prior);sample->interface_text=ui_size;
    pn_status_t restored=pn_font_size(sample,saved_px);
    if(restored==PN_OK)restored=pn_font_weight(sample,saved_weight);
    if(restored==PN_OK)restored=pn_font_clarity(sample,saved_clarity);
    return s==PN_OK?restored:s;
}

static pn_status_t draw_land_stepper(pn_font_t *font,pn_frame_t *f,unsigned index,const char *value,int x,int y,bool selected){
    const char *label=basic_cells[index].label;
    bool choice=basic_cells[index].choice;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,x,y,LP_GRID_CELL_W,LP_GRID_CELL_H,selected?0:9,false);
    else{
        pn_w_round_fill(f,x+2,y+2,LP_GRID_CELL_W-4,LP_GRID_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,LP_GRID_CELL_W,LP_GRID_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,LP_GRID_CELL_W,LP_GRID_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    pn_status_t s=pn_font_size(font,20);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+12,y+26,LP_GRID_CELL_W-24,PN_ALIGN_LEFT,4,false);
    int bw=56,bh=52,by=y+40,lx=x+8,rx=x+LP_GRID_CELL_W-8-bw;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,lx,by,bw,bh,8,false);
    else{
        pn_w_round_fill(f,lx,by,bw,bh,10,PN_UI_SURFACE);pn_w_round_stroke(f,lx,by,bw,bh,10,1.5f,8);
    }
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,rx,by,bw,bh,8,false);
    else{
        pn_w_round_fill(f,rx,by,bw,bh,10,PN_UI_SURFACE);pn_w_round_stroke(f,rx,by,bw,bh,10,1.5f,8);
    }
    pn_w_icon(f,choice?PN_ICON_BACK:PN_ICON_MINUS,lx+(bw-22)/2,by+(bh-22)/2,22,PN_UI_INK);
    pn_w_icon(f,choice?PN_ICON_CHEVRON:PN_ICON_PLUS,rx+(bw-22)/2,by+(bh-22)/2,22,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,23);
    if(s==PN_OK)s=pn_w_text_ex(font,f,value,lx+bw+2,by+bh/2+8,rx-(lx+bw)-4,PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}

static pn_status_t draw_land_margins(pn_font_t *font,pn_frame_t *f,const pn_style_t *st,int x,int y,bool selected){
    char vertical[32],horizontal[32];
    snprintf(vertical,sizeof vertical,"上 %d  下 %d",pn_style_margin_top(st),pn_style_margin_bottom(st));
    snprintf(horizontal,sizeof horizontal,"左 %d  右 %d",pn_style_margin_left(st),pn_style_margin_right(st));
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,x,y,LP_GRID_CELL_W,LP_GRID_CELL_H,selected?0:9,false);
    else{
        pn_w_round_fill(f,x+2,y+2,LP_GRID_CELL_W-4,LP_GRID_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,LP_GRID_CELL_W,LP_GRID_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,LP_GRID_CELL_W,LP_GRID_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    pn_status_t s=pn_font_size(font,20);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"边距详调",x+12,y+28,LP_GRID_CELL_W-44,PN_ALIGN_LEFT,4,false);
    if(s==PN_OK)s=pn_w_text_ex(font,f,vertical,x+12,y+59,LP_GRID_CELL_W-44,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=pn_w_text_ex(font,f,horizontal,x+12,y+88,LP_GRID_CELL_W-44,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_w_icon(f,PN_ICON_CHEVRON,x+LP_GRID_CELL_W-32,y+41,20,6);
    return s;
}

static pn_status_t draw_land_style_cell(pn_font_t *font,pn_frame_t *f,unsigned index,const char *value,const char *subtitle,bool on,int x,int y,bool selected){
    const char *label=style_cells[index].command==PN_SETUI_GSTYLE_IMAGES && value?value:style_cells[index].label;
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,x,y,LP_ST_CELL_W,LP_ST_CELL_H,selected?0:9,false);
    else{
        pn_w_round_fill(f,x+2,y+2,LP_ST_CELL_W-4,LP_ST_CELL_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,x,y,LP_ST_CELL_W,LP_ST_CELL_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,x,y,LP_ST_CELL_W,LP_ST_CELL_H,14,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    }
    pn_status_t s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+16,y+46,152,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(style_cells[index].toggle){
        if(s==PN_OK)s=pn_font_size(font,19);
        if(s==PN_OK && subtitle)s=pn_w_text_ex(font,f,subtitle,x+156,y+45,190,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
        pn_w_toggle(f,x+LP_ST_CELL_W-80,y+20,on);
    }else{
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,value,x+168,y+46,222,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
        pn_w_icon(f,PN_ICON_CHEVRON,x+LP_ST_CELL_W-34,y+28,20,6);
    }
    return s;
}

static pn_status_t draw_landscape_panel(pn_font_t *font,pn_frame_t *f,const pn_style_t *st,const pn_typeset_panel_t *panel){
    static const char *const gpresets[4]={"舒适","紧凑","大字","方案"};
    static const char *const tab_titles[2]={"基础排版","样式与显示"};
    static const char *const dir_opts[2]={"横排","竖排"};
    static const char *const col_opts[2]={"单栏","双栏"};
    static const char *const clarities[4]={"标准","清晰","锐利","黑白"};
    static const char *const gstyles[4]={"关闭","虚线","点线","实线"};
    unsigned tab=panel && panel->tab<PN_TYPESET_TAB_COUNT?panel->tab:PN_TYPESET_TAB_BASIC;
    pn_landscape_prefs_t lp=pn_landscape_prefs_active();
    bool dual=lp.columns==PN_LAND_COL_DUAL;
    pn_status_t s=pn_w_status(font,f);
    if(s==PN_OK)s=pn_w_sidebar(font,f,panel->book_scope?"返回阅读":panel->from_home?"返回首页":"返回设置",tab_titles,2,tab,0);
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_text_ex(font,f,panel->book_scope?"本书排版":"全局排版",292,106,240,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=pn_font_size(font,22);
    if(s==PN_OK && panel->book_scope)s=pn_w_text_ex(font,f,panel->book_scope,536,104,440,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_w_button(font,f,"恢复默认",992,60,192,60,0);
    if(s==PN_OK)s=draw_landscape_preview(font,f,st,panel);
    int chosen=st->pixels==44 && st->line_percent==145 && st->gap_percent==40 && st->margin==32?0:st->pixels==36 && st->line_percent==125 && st->gap_percent==20 && st->margin==24?1:st->pixels==56 && st->line_percent==160 && st->gap_percent==40 && st->margin==32?2:-1;
    if(st->indent_em!=2)chosen=-1;
    if(s==PN_OK)s=pn_font_size(font,24);
    for(int i=0;i<4 && s==PN_OK;i++)
        s=pn_w_button(font,f,gpresets[i],LP_PREV_X+i%2*116,LP_PRESET_Y+i/2*LP_PRESET_PITCH,LP_PRESET_W,LP_PRESET_H,i==chosen?PN_W_SELECTED:0);
    if(s==PN_OK && !panel->book_scope){
        char summary[64];
        if(dual)snprintf(summary,sizeof summary,"当前：%s · 双栏 · 间距 %u px",st->vertical?"竖排":"横排",(unsigned)lp.gutter_px);
        else snprintf(summary,sizeof summary,"当前：%s · 单栏",st->vertical?"竖排":"横排");
        pn_frame_rect(f,LP_RIGHT_X,LP_FOOT_Y,LP_RIGHT_W,1,PN_UI_RULE);
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,summary,536,104,440,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    }
    if(tab==PN_TYPESET_TAB_BASIC){
        // 顶部并排两张正交主控卡：阅读方向（横排/竖排）与分栏布局（单栏/双栏）。
        // Top orthogonal toggle cards side-by-side: Reading Direction (Horizontal/Vertical) and Column Layout (Single/Dual).
        int lx=LP_RIGHT_X,rx=LP_RIGHT_X+LP_TOG_W+LP_TOG_GAP,ty=132;
        pn_w_round_fill(f,lx+2,ty+2,LP_TOG_W-4,LP_TOG_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,lx,ty,LP_TOG_W,LP_TOG_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,lx,ty,LP_TOG_W,LP_TOG_H,14,1.5f,9);
        pn_w_round_fill(f,rx+2,ty+2,LP_TOG_W-4,LP_TOG_H,14,PN_UI_SELECT);
        pn_w_round_fill(f,rx,ty,LP_TOG_W,LP_TOG_H,14,PN_UI_PAPER);
        pn_w_round_stroke(f,rx,ty,LP_TOG_W,LP_TOG_H,14,1.5f,9);
        if(s==PN_OK)s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"阅读方向",lx+14,ty+28,LP_TOG_W-28,PN_ALIGN_LEFT,4,false);
        if(s==PN_OK)s=draw_land_seg(font,f,dir_opts,2u,st->vertical?1:0,lx+10,ty+40,LP_TOG_W-20,54,false);
        if(s==PN_OK)s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"分栏布局",rx+14,ty+28,LP_TOG_W-28,PN_ALIGN_LEFT,4,false);
        if(s==PN_OK)s=draw_land_seg(font,f,col_opts,2u,dual?1:0,rx+10,ty+40,LP_TOG_W-20,54,false);
        // 其余 9 项按 3×3 网格排布。/ Remaining 9 controls in a 3x3 grid.
        char vals[BASIC_CELL_COUNT][32];memset(vals,0,sizeof vals);
        snprintf(vals[1],sizeof vals[1],"%u",(unsigned)st->pixels);
        snprintf(vals[2],sizeof vals[2],"%u.%02u",(unsigned)(st->line_percent/100u),(unsigned)(st->line_percent%100u));
        snprintf(vals[3],sizeof vals[3],"%u.%02u",(unsigned)(st->gap_percent/100u),(unsigned)(st->gap_percent%100u));
        if(st->margin_top || st->margin_bottom || st->margin_right_delta || st->margin<16 || st->margin>80)snprintf(vals[4],sizeof vals[4],"自定义");
        else snprintf(vals[4],sizeof vals[4],st->margin<=20?"窄":st->margin<=32?"中":"宽");
        snprintf(vals[6],sizeof vals[6],"%u 字",(unsigned)st->indent_em);
        snprintf(vals[7],sizeof vals[7],"%d%%",(int)st->tracking_percent);
        snprintf(vals[8],sizeof vals[8],"%d",(int)st->weight);
        snprintf(vals[9],sizeof vals[9],"%s",clarities[st->clarity<4?st->clarity:0]);
        for(unsigned k=0;k<9u && s==PN_OK;k++){
            unsigned idx=k+1u;
            int gx=LP_RIGHT_X+(int)(k%3u)*LP_GRID_COL_PITCH;
            int gy=LP_GRID_Y+(int)(k/3u)*LP_GRID_ROW_PITCH;
            bool selected=(basic_cells[idx].command==panel->selected_command);
            if(basic_cells[idx].kind==BASIC_KIND_MARGINS)s=draw_land_margins(font,f,st,gx,gy,selected);
            else s=draw_land_stepper(font,f,idx,vals[idx],gx,gy,selected);
        }
        return s;
    }
    // 分页 1：样式与显示 + 双栏中缝线选择。/ Tab 1: Style & Display + dual-column divider selector.
    char chapter[32];
    if(st->chapter_scale_percent)snprintf(chapter,sizeof chapter,"%u%%%s",(unsigned)st->chapter_scale_percent,st->chapter_bold?"·加粗":"");
    else snprintf(chapter,sizeof chapter,"%s",pn_style_has_chapter_body(st)?"自定义":"默认");
    pn_w_round_fill(f,LP_RIGHT_X,LP_ST_G1_Y-18,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"阅读辅助与栏位",LP_RIGHT_X+12,LP_ST_G1_Y,300,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    static const int lrows[4]={LP_ST_R0_Y,LP_ST_R1_Y,LP_ST_R2_Y,LP_ST_R3_Y};
    for(unsigned i=0;i<8u && s==PN_OK;i++){
        int gx=LP_RIGHT_X+(int)(i%2u)*(LP_ST_CELL_W+LP_TOG_GAP);
        int gy=lrows[i/2u];
        const char *value="",*subtitle=NULL;bool on=false;
        switch(style_cells[i].command){
            case PN_SETUI_GSTYLE_FONTS:value=panel->font_label;break;
            case PN_SETUI_GSTYLE_BG:value=st->background==PN_READING_BACKGROUND_EXTERNAL?"自定义":pn_reading_background_name(st->background);break;
            case PN_SETUI_GSTYLE_CHAPTER:value=chapter;break;
            case PN_SETUI_GSTYLE_QUOTE:value=st->quote_flags&PN_STYLE_QUOTE_ENABLED?"开启":"关闭";break;
            case PN_SETUI_GSTYLE_GUIDE:value=gstyles[st->reading_line<4?st->reading_line:0];break;
            case PN_SETUI_STATUS_BAR:value=st->hide_bars?"已隐藏":panel->bar_summary;break;
            case PN_SETUI_GSTYLE_BARS:subtitle="状态栏与页脚";on=!st->hide_bars;break;
            case PN_SETUI_GSTYLE_IMAGES:
                value=panel->epub?"漫画模式":NULL;
                subtitle=panel->epub?"留白 · 色阶 · 刷新 >":"关闭后保留占位";
                on=panel->epub?(st->comic&PN_COMIC_ON)!=0:!st->hide_images;break;
            default:break;
        }
        s=draw_land_style_cell(font,f,i,value,subtitle,on,gx,gy,style_cells[i].command==panel->selected_command);
    }
    if(s==PN_OK && dual){
        // 分隔线与栏距独立调节。/ Divider visibility and column spacing are independent.
        for(int col=0;col<2;col++){
            int x=col?LP_GUTTER_X:LP_RIGHT_X;
            if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,x,LP_DIV_Y,LP_ST_CELL_W,LP_DIV_H,9,false);
            else{
                pn_w_round_fill(f,x+2,LP_DIV_Y+2,LP_ST_CELL_W-4,LP_DIV_H,14,PN_UI_SELECT);
                pn_w_round_fill(f,x,LP_DIV_Y,LP_ST_CELL_W,LP_DIV_H,14,PN_UI_PAPER);
                pn_w_round_stroke(f,x,LP_DIV_Y,LP_ST_CELL_W,LP_DIV_H,14,1.5f,9);
            }
        }
        s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"双栏分隔线",LP_RIGHT_X+16,LP_DIV_Y+36,220,PN_ALIGN_LEFT,PN_UI_INK,true);
        pn_w_toggle(f,LP_RIGHT_X+LP_ST_CELL_W-80,LP_DIV_Y+10,lp.divider_style!=PN_LAND_DIVIDER_NONE);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"双栏间距",LP_GUTTER_X+16,LP_DIV_Y+36,128,PN_ALIGN_LEFT,PN_UI_INK,true);
        int bw=LP_STEP_W,bh=46,by=LP_DIV_Y+5,lx=LP_MINUS_X,rx=LP_PLUS_X;
        bool can_dec=lp.gutter_px>PN_LAND_GUTTER_MIN,can_inc=lp.gutter_px<PN_LAND_GUTTER_MAX;
        pn_w_round_fill(f,lx,by,bw,bh,10,PN_UI_SURFACE);pn_w_round_stroke(f,lx,by,bw,bh,10,1.5f,can_dec?8:12);
        pn_w_round_fill(f,rx,by,bw,bh,10,PN_UI_SURFACE);pn_w_round_stroke(f,rx,by,bw,bh,10,1.5f,can_inc?8:12);
        pn_w_icon(f,PN_ICON_MINUS,lx+(bw-22)/2,by+(bh-22)/2,22,can_dec?PN_UI_INK:PN_UI_DISABLED);
        pn_w_icon(f,PN_ICON_PLUS,rx+(bw-22)/2,by+(bh-22)/2,22,can_inc?PN_UI_INK:PN_UI_DISABLED);
        char gval[24];snprintf(gval,sizeof gval,"%u px",(unsigned)lp.gutter_px);
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,f,gval,lx+bw+8,LP_DIV_Y+36,rx-(lx+bw+16),PN_ALIGN_CENTER,PN_UI_INK,true);
    }
    return s;
}

pn_status_t pn_typeset_panel_draw(pn_font_t *font,pn_frame_t *f,const pn_style_t *st,const pn_typeset_panel_t *panel){
    if(f && f->width==1216 && f->height==684)return draw_landscape_panel(font,f,st,panel);
    static const char *const gpresets[4]={"舒适","紧凑","大字","我的方案"};
    static const char *const clarities[4]={"标准","清晰","锐利","黑白"};
    static const char *const gstyles[4]={"关闭","虚线","点线","实线"};
    unsigned tab=panel && panel->tab<PN_TYPESET_TAB_COUNT?panel->tab:PN_TYPESET_TAB_BASIC;
    pn_status_t s=pn_w_reset_header(font,f,panel->book_scope?"< 返回":panel->from_home?"< 首页":"< 设置",panel->book_scope?"本书排版":"全局排版","恢复默认");
    if(s==PN_OK)s=pn_font_size(font,24);
    // 顶部实时段落预览：标题完整显示，无内嵌遮挡按钮，轻点整卡进入 1:1 全屏预览。
    // Top live paragraph preview: full caption without embedded overlapping buttons; tap anywhere for 1:1 full-screen preview.
    if(pn_w_theme()!=PN_THEME_DEFAULT)pn_w_theme_box(f,PREVIEW_X,PREVIEW_Y,PREVIEW_W,PREVIEW_H,6,false);
    else{
        pn_w_round_fill(f,PREVIEW_X+2,PREVIEW_Y+2,PREVIEW_W-4,PREVIEW_H,16,PN_UI_SELECT);
        pn_w_round_fill(f,PREVIEW_X,PREVIEW_Y,PREVIEW_W,PREVIEW_H,16,PN_UI_PAPER);
        pn_w_round_stroke(f,PREVIEW_X,PREVIEW_Y,PREVIEW_W,PREVIEW_H,16,1.5f,9);
    }
    if(s==PN_OK){
        s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,f,panel->book_scope?panel->book_scope:"全局排版预览",PREVIEW_X+16,PREVIEW_Y+29,410,PN_ALIGN_LEFT,5,true);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"全屏预览 >",PREVIEW_X+436,PREVIEW_Y+29,168,PN_ALIGN_RIGHT,PN_UI_INK,true);
    }
    pn_frame_rect(f,PREVIEW_X+16,PREVIEW_HEADER_Y,PREVIEW_W-32,1,PN_UI_SELECT);
    if(s==PN_OK && panel->notice && *panel->notice){
        s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,panel->notice,PREVIEW_X+18,PREVIEW_HEADER_Y+48,PREVIEW_W-36,2,34,PN_UI_INK,true);
    }else if(s==PN_OK){
        pn_font_t *sample=panel->body?panel->body:font;
        bool ui_size=sample->interface_text;sample->interface_text=false;
        pn_font_t *prior=pn_w_reading_fallback(panel->sample_fallback);
        int saved_weight=pn_font_weight_level(sample),saved_clarity=pn_font_clarity_level(sample);
        int saved_px=sample->pixels,px=(int)st->pixels*2/3;if(px>34)px=34;if(px<22)px=22;
        int inset=pn_style_margin_left(st)/2;if(inset<14)inset=14;if(inset>52)inset=52;
        int pitch=px*(int)st->line_percent/100;if(pitch<px+4)pitch=px+4;
        int text_top=PREVIEW_HEADER_Y+12,text_bottom=PREVIEW_Y+PREVIEW_H-10;
        unsigned used=0;
        s=pn_font_size(sample,px);
        if(s==PN_OK)s=pn_font_weight(sample,st->weight);
        if(s==PN_OK)s=pn_font_clarity(sample,st->clarity);
        if(s==PN_OK && st->vertical){
            s=pn_typeset_preview_columns(sample,f,"字与字之间，留出恰好的距离。让阅读回到舒适，把时间留给文字。",PREVIEW_X+inset,text_top,PREVIEW_X+PREVIEW_W-inset,text_bottom,pitch,px,0,st);
        }else if(s==PN_OK){
            int ascent=px*4/5,descent=px/5;(void)pn_font_vertical(sample,&ascent,&descent);
            int first_base=text_top+ascent+2;
            int avail=text_bottom-first_base-descent;
            unsigned room=avail>=0?1u+(unsigned)(avail/pitch):1u;
            if(room>3u)room=3u;
            s=pn_w_text_flow(sample,f,"字与字之间，留出恰好的距离。让阅读回到舒适，把时间留给文字。",PREVIEW_X+inset,first_base,PREVIEW_W-2*inset,room,pitch,px*(int)st->indent_em,px*64*(int)st->tracking_percent/100,&used);
            if(s==PN_OK && st->reading_line){
                int gap=pitch-ascent-descent;if(gap<0)gap=0;
                bool follow=st->reading_line_follow!=0;int thick=pn_style_guide_thickness(st);
                int full_w=PREVIEW_W-2*inset;
                for(unsigned li=0;li<used;li++){
                    int gx0=PREVIEW_X+inset+((follow && li==0)?(px*(int)st->indent_em):0);
                    int gw=full_w-((follow && li==0)?(px*(int)st->indent_em):0);
                    if(follow && li+1==used && used>1)gw=gw*2/3;
                    int gy=first_base+(int)li*pitch+descent+(follow?(px>=36?px/12:3):gap/2)+st->reading_line_offset;
                    if(gy>PREVIEW_HEADER_Y+4 && gy<PREVIEW_Y+PREVIEW_H-4 && gw>0)pn_typeset_preview_guide(f,st->reading_line,st->reading_line_shade,gx0,gw,gy,thick,st->reading_line_dash,st->reading_line_gap,px,follow);
                }
            }
        }
        pn_w_reading_fallback(prior);sample->interface_text=ui_size;
        pn_status_t restored=pn_font_size(sample,saved_px);
        if(restored==PN_OK)restored=pn_font_weight(sample,saved_weight);
        if(restored==PN_OK)restored=pn_font_clarity(sample,saved_clarity);
        if(s==PN_OK)s=restored;
    }
    int chosen=st->pixels==44 && st->line_percent==145 && st->gap_percent==40 && st->margin==32?0:st->pixels==36 && st->line_percent==125 && st->gap_percent==20 && st->margin==24?1:st->pixels==56 && st->line_percent==160 && st->gap_percent==40 && st->margin==32?2:-1;
    if(st->indent_em!=2)chosen=-1;
    if(s==PN_OK)s=pn_w_segments(font,f,gpresets,NULL,4u,chosen,PRESET_Y,PRESET_H);
    if(s==PN_OK)s=draw_tab_bar(font,f,tab);

    if(tab==PN_TYPESET_TAB_BASIC){
        char vals[BASIC_CELL_COUNT][32];
        memset(vals,0,sizeof vals);
        snprintf(vals[1],sizeof vals[1],"%u",(unsigned)st->pixels);
        snprintf(vals[2],sizeof vals[2],"%u.%02u",(unsigned)(st->line_percent/100u),(unsigned)(st->line_percent%100u));
        snprintf(vals[3],sizeof vals[3],"%u.%02u",(unsigned)(st->gap_percent/100u),(unsigned)(st->gap_percent%100u));
        if(st->margin_top || st->margin_bottom || st->margin_right_delta || st->margin<16 || st->margin>80)snprintf(vals[4],sizeof vals[4],"自定义");
        else snprintf(vals[4],sizeof vals[4],st->margin<=20?"窄":st->margin<=32?"中":"宽");
        snprintf(vals[6],sizeof vals[6],"%u 字",(unsigned)st->indent_em);
        snprintf(vals[7],sizeof vals[7],"%d%%",(int)st->tracking_percent);
        snprintf(vals[8],sizeof vals[8],"%d",(int)st->weight);
        snprintf(vals[9],sizeof vals[9],"%s",clarities[st->clarity<4?st->clarity:0]);
        for(unsigned i=0;i<BASIC_CELL_COUNT && s==PN_OK;i++){
            int x=STEP_GRID_X+(int)(i%2)*STEP_COL_PITCH;
            int y=STEP_GRID_Y+(int)(i/2)*STEP_ROW_PITCH;
            bool selected=(basic_cells[i].command==panel->selected_command);
            if(basic_cells[i].kind==BASIC_KIND_DIRECTION)s=draw_direction_cell(font,f,st->vertical,x,y,selected);
            else if(basic_cells[i].kind==BASIC_KIND_MARGINS)s=draw_margins_detail_cell(font,f,st,x,y,selected);
            else s=draw_stepper_cell(font,f,i,vals[i],x,y,selected);
        }
        return s;
    }

    char chapter[32];
    if(st->chapter_scale_percent)snprintf(chapter,sizeof chapter,"%u%%%s",(unsigned)st->chapter_scale_percent,st->chapter_bold?"·加粗":"");
    else snprintf(chapter,sizeof chapter,"%s",pn_style_has_chapter_body(st)?"自定义":"默认");
    if(s==PN_OK)s=pn_w_group(font,f,"字体与装饰",STYLE_GROUP0_Y);
    if(s==PN_OK)s=pn_w_group(font,f,"阅读辅助与栏位",STYLE_GROUP1_Y);
    for(unsigned i=0;i<8u && s==PN_OK;i++){
        int x=STEP_GRID_X+(int)(i%2)*STEP_COL_PITCH;
        int y=style_row_top(i/2);
        const char *value="",*subtitle=NULL;bool on=false;
        switch(style_cells[i].command){
            case PN_SETUI_GSTYLE_FONTS:value=panel->font_label;break;
            case PN_SETUI_GSTYLE_BG:value=st->background==PN_READING_BACKGROUND_EXTERNAL?"自定义":pn_reading_background_name(st->background);break;
            case PN_SETUI_GSTYLE_CHAPTER:value=chapter;break;
            case PN_SETUI_GSTYLE_QUOTE:value=st->quote_flags&PN_STYLE_QUOTE_ENABLED?"开启":"关闭";break;
            case PN_SETUI_GSTYLE_GUIDE:value=gstyles[st->reading_line<4?st->reading_line:0];break;
            case PN_SETUI_STATUS_BAR:value=st->hide_bars?"已隐藏":panel->bar_summary;break;
            case PN_SETUI_GSTYLE_BARS:subtitle=st->vertical?"竖排左右侧栏":"状态栏与页脚";on=!st->hide_bars;break;
            case PN_SETUI_GSTYLE_IMAGES:
                value=panel->epub?"漫画模式":NULL;
                subtitle=panel->epub?"留白 · 色阶 · 刷新 >":"关闭后保留占位";
                on=panel->epub?(st->comic&PN_COMIC_ON)!=0:!st->hide_images;break;
            default:break;
        }
        s=draw_style_cell(font,f,i,value,subtitle,on,x,y,style_cells[i].command==panel->selected_command);
    }
    return s;
}

static int landscape_panel_hit(unsigned tab,int x,int y){
    if(x<0 || x>=1216 || y<0 || y>=684)return -1;
    int side=pn_w_sidebar_hit(2,0,x,y);
    if(side==PN_W_SIDE_BACK)return PN_SETUI_BACK;
    if(side>=0)return PN_SETUI_GSTYLE_TAB+side;
    if(x>=992 && x<1184 && y>=60 && y<120)return PN_SETUI_GSTYLE_RESET;
    if(x>=LP_PREV_X && x<LP_PREV_X+LP_PREV_W){
        if(y>=LP_PREV_Y && y<LP_PREV_Y+LP_PREV_H)return PN_SETUI_GSTYLE_PREVIEW;
        int dx=x-LP_PREV_X,dy=y-LP_PRESET_Y;
        if(dy>=0 && dy<2*LP_PRESET_PITCH && dy%LP_PRESET_PITCH<LP_PRESET_H && dx%116<LP_PRESET_W){
            int slot=dy/LP_PRESET_PITCH*2+dx/116;
            return slot==3?PN_LPICK_OPEN:PN_SETUI_GSTYLE_PRESET+slot;
        }
        return -1;
    }
    if(x<LP_RIGHT_X || x>=LP_RIGHT_X+LP_RIGHT_W)return -1;
    if(tab==PN_TYPESET_TAB_BASIC){
        int lx=LP_RIGHT_X,rx=LP_RIGHT_X+LP_TOG_W+LP_TOG_GAP;
        if(y>=168 && y<236){
            if(x>=lx && x<lx+LP_TOG_W)return x<lx+LP_TOG_W/2?PN_SETUI_DIRECTION_H:PN_SETUI_DIRECTION_V;
            if(x>=rx && x<rx+LP_TOG_W)return x<rx+LP_TOG_W/2?PN_SETUI_COLUMN_SINGLE:PN_SETUI_COLUMN_DUAL;
            return -1;
        }
        if(y<LP_GRID_Y)return -1;
        unsigned row=(unsigned)(y-LP_GRID_Y)/LP_GRID_ROW_PITCH;
        unsigned col=(unsigned)(x-LP_RIGHT_X)/LP_GRID_COL_PITCH;
        int dx=(x-LP_RIGHT_X)%LP_GRID_COL_PITCH,dy=(y-LP_GRID_Y)%LP_GRID_ROW_PITCH;
        unsigned k=row*3u+col;
        if(row>=3u || col>=3u || k>=9u || dx>=LP_GRID_CELL_W || dy>=LP_GRID_CELL_H)return -1;
        unsigned idx=k+1u;
        if(basic_cells[idx].kind==BASIC_KIND_MARGINS)return PN_SETUI_GSTYLE_MARGINS;
        if(dy<36)return -1;
        if(dx<74)return basic_cells[idx].command;
        if(dx>=LP_GRID_CELL_W-74)return basic_cells[idx].command+1;
        return -1;
    }
    if(tab==PN_TYPESET_TAB_STYLE){
        static const int lrows[4]={LP_ST_R0_Y,LP_ST_R1_Y,LP_ST_R2_Y,LP_ST_R3_Y};
        int pitch=LP_ST_CELL_W+LP_TOG_GAP;
        int dx=(x-LP_RIGHT_X)%pitch;
        unsigned col=(unsigned)(x-LP_RIGHT_X)/(unsigned)pitch;
        if(col<2u && dx<LP_ST_CELL_W){
            for(unsigned row=0;row<4u;row++)if(y>=lrows[row] && y<lrows[row]+LP_ST_CELL_H)return style_cells[row*2u+col].command;
        }
        if(pn_landscape_dual_active() && y>=LP_DIV_Y && y<LP_DIV_Y+LP_DIV_H){
            pn_landscape_prefs_t lp=pn_landscape_prefs_active();
            if(x<LP_RIGHT_X+LP_ST_CELL_W)
                return PN_SETUI_DIVIDER+(lp.divider_style==PN_LAND_DIVIDER_NONE?PN_LAND_DIVIDER_THIN:PN_LAND_DIVIDER_NONE);
            if(x>=LP_MINUS_X && x<LP_MINUS_X+LP_STEP_W && lp.gutter_px>PN_LAND_GUTTER_MIN)return PN_SETUI_GUTTER_DEC;
            if(x>=LP_PLUS_X && x<LP_PLUS_X+LP_STEP_W && lp.gutter_px<PN_LAND_GUTTER_MAX)return PN_SETUI_GUTTER_INC;
        }
    }
    return -1;
}

int pn_typeset_panel_hit(unsigned tab,int x,int y){
    if(pn_ui_landscape())return landscape_panel_hit(tab,x,y);
    if(x<PREVIEW_X || x>=PREVIEW_X+PREVIEW_W || y<0 || y>=1216)return -1;
    if(y>=PREVIEW_Y && y<PREVIEW_Y+PREVIEW_H)return PN_SETUI_GSTYLE_PREVIEW;
    int preset=pn_w_segments_hit(4,PRESET_Y,PRESET_H,x,y);
    if(preset==3)return PN_LPICK_OPEN;
    if(preset>=0)return PN_SETUI_GSTYLE_PRESET+preset;
    int page=pn_w_tabs_hit(PN_TYPESET_TAB_COUNT,TAB_Y,TAB_H,x,y);
    if(page>=0)return PN_SETUI_GSTYLE_TAB+page;
    if(tab==PN_TYPESET_TAB_BASIC){
        if(y<STEP_GRID_Y)return -1;
        unsigned row=(unsigned)(y-STEP_GRID_Y)/STEP_ROW_PITCH;
        unsigned col=(unsigned)(x-STEP_GRID_X)/STEP_COL_PITCH;
        unsigned index=row*2+col;
        int dx=(x-STEP_GRID_X)%STEP_COL_PITCH,dy=(y-STEP_GRID_Y)%STEP_ROW_PITCH;
        if(index>=BASIC_CELL_COUNT || dx>=STEP_CELL_W || dy>=STEP_CELL_H)return -1;
        if(basic_cells[index].kind==BASIC_KIND_DIRECTION){
            if(dy<STEP_HIT_TOP_OFF)return -1;
            if(dx>=DIR_HIT_LEFT_MIN && dx<DIR_HIT_LEFT_MAX)return PN_SETUI_DIRECTION_H;
            if(dx>=DIR_HIT_RIGHT_MIN && dx<DIR_HIT_RIGHT_MAX)return PN_SETUI_DIRECTION_V;
            return -1;
        }
        if(basic_cells[index].kind==BASIC_KIND_MARGINS)return PN_SETUI_GSTYLE_MARGINS;
        int cmd=basic_cells[index].command;
        if(dy<STEP_HIT_TOP_OFF)return -1;
        if(dx<STEP_HIT_SIDE_W)return cmd;
        if(dx>=STEP_CELL_W-STEP_HIT_SIDE_W)return cmd+1;
        return -1;
    }
    if(tab==PN_TYPESET_TAB_STYLE){
        int dx=(x-STEP_GRID_X)%STEP_COL_PITCH;
        if(dx>=STYLE_CELL_W)return -1;
        unsigned col=(unsigned)(x-STEP_GRID_X)/STEP_COL_PITCH;
        for(unsigned row=0;row<4u;row++){
            int top=style_row_top(row);
            if(y>=top && y<top+STYLE_CELL_H)return style_cells[row*2+col].command;
        }
    }
    return -1;
}

void pn_typeset_paper_diagram(pn_frame_t *frame,const pn_style_t *style,int x,int y,int w,int h){
    int fw=pn_ui_width(),fh=pn_ui_height();
    int left=style->bg_margin_left>0?style->bg_margin_left*w/fw:0;
    int right=style->bg_margin_right>0?style->bg_margin_right*w/fw:0;
    int top=style->bg_margin_top>0?style->bg_margin_top*h/fh:0;
    int bottom=style->bg_margin_bottom>0?style->bg_margin_bottom*h/fh:0;
    int dw=w-left-right,dh=h-top-bottom;
    if(dw<2){left=0;dw=w;}
    if(dh<2){top=0;dh=h;}
    pn_frame_rect(frame,x+left,y+top,dw,dh,13);
    pn_w_outline(frame,x+left,y+top,dw,dh,1,8);
}
