/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_style_fonts.h"
#include "pn_widgets.h"
#include "pn_reading_rails.h"
#include "pn_chapter_art.h"

/// 排版坐标沿列向下，次轴向左 / Inline coordinates advance down, block coordinates left.
static inline int pn_flow_left(const pn_style_t *s){return pn_style_margin_left(s)+(s->vertical?pn_reading_rails(s,pn_status_bar_active()).left:0);}
static inline int pn_flow_top(const pn_style_t *s){return pn_style_body_top(s);}
static inline int pn_flow_physical_width(const pn_style_t *s){
    int width=pn_style_body_width(s);
    if(!s->vertical)return width;
    pn_reading_rails_t rails=pn_reading_rails(s,pn_status_bar_active());
    return width-rails.left-rails.right;
}
static inline int pn_flow_physical_height(const pn_style_t *s){return pn_style_body_height(s);}
static inline int pn_flow_inline(const pn_style_t *s){return s->vertical?pn_flow_physical_height(s):pn_style_body_width(s);}
static inline int pn_flow_block(const pn_style_t *s){return s->vertical?pn_flow_physical_width(s):pn_style_body_height(s);}
static inline pn_frame_t pn_flow_view(pn_frame_t *f,const pn_style_t *s){
    return (pn_frame_t){f->pixels+pn_flow_top(s)*f->stride+pn_flow_left(s)/2,pn_flow_physical_width(s),pn_flow_physical_height(s),f->stride};
}
static inline void pn_flow_hit(const pn_style_t *s,int x,int y,int *u,int *v){
    x-=pn_flow_left(s);y-=pn_flow_top(s);*u=s->vertical?y:x;*v=s->vertical?pn_flow_physical_width(s)-1-x:y;
}
static inline void pn_flow_rect(pn_frame_t *f,bool vertical,int x,int y,int w,int h,uint8_t ink){
    if(vertical)pn_frame_rect(f,f->width-y-h,x,h,w,ink);else pn_frame_rect(f,x,y,w,h,ink);
}
static inline bool pn_vertical_full_cell(uint32_t cp){return !pn_font_codepoint_ignored(cp) && (cp>=0x2000 || (cp>='0' && cp<='9'));}
/// 绘制横排或竖排真缺字的空心方框，确保 TXT、EPUB 与测试视觉一致。
/// Draw the hollow missing-glyph box in horizontal or vertical flow so TXT, EPUB and tests match exactly.
static inline void pn_flow_missing_box(pn_frame_t *viewport,bool vertical,int inline_px,int baseline,int px,uint8_t ink){
    int size=px-4;if(size<6)size=6;
    int x=inline_px,y=baseline-px;
    if(vertical){
        y=inline_px+2;
        x=viewport->width-baseline-px/8+2;
    }
    pn_frame_rect(viewport,x,y,size,1,ink);
    pn_frame_rect(viewport,x,y+size,size,1,ink);
    pn_frame_rect(viewport,x,y,1,size,ink);
    pn_frame_rect(viewport,x+size,y,1,size,ink);
}
/// 绘制直排字格；相邻码点用于匹配括号字面宽度，页界传零。/ Paint a vertical cell using the adjacent codepoints to fit brackets. Pass zero at a page edge.
pn_status_t pn_vertical_glyph(pn_pool_t *,pn_style_fonts_t *,unsigned,pn_font_chain_t *,unsigned,pn_frame_t *,uint32_t,uint32_t,uint32_t,int,int,int,int,bool,bool,uint8_t ink,int reverse);
