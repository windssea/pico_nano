/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_vertical.h"
#include <string.h>
#include <stdio.h>

static uint32_t punctuation(uint32_t c){
    switch(c){
        case 0x201c:return 0xfe41;case 0x201d:return 0xfe42;
        case 0x2018:return 0xfe43;case 0x2019:return 0xfe44;
        case 0x300c:return 0xfe41;case 0x300d:return 0xfe42;
        case 0x300e:return 0xfe43;case 0x300f:return 0xfe44;
        case 0x2026:return 0xfe19;case 0x2014:return 0xfe31;
        case 0xff0c:return 0xfe10;case 0x3001:return 0xfe11;case 0x3002:return 0xfe12;
        case 0xff1a:return 0xfe13;case 0xff1b:return 0xfe14;
        default:return c;
    }
}
static int bracket_direction(uint32_t cp){
    switch(cp){
        case 0x300a: case 0x3008: case 0x00ab: case 0x2039: case 0xff08: case '(':return 1;
        case 0x300b: case 0x3009: case 0x00bb: case 0x203a: case 0xff09: case ')':return -1;
        default:return 0;
    }
}

static void blend_pixel(pn_frame_t *dst,int x,int y,unsigned shade,unsigned target){
    if(shade==15)return;
    unsigned old=pn_frame_get(dst,x,y);
    pn_frame_pixel(dst,x,y,(uint8_t)((old*shade+target*(15-shade)+7)/15));
}

typedef struct {int left,right,top,bottom;} ink_bounds_t;

static ink_bounds_t ink_bounds(const pn_frame_t *tile){
    ink_bounds_t b={tile->width,-1,tile->height,-1};
    for(int y=0;y<tile->height;y++)for(int x=0;x<tile->width;x++){
        if(pn_frame_get(tile,x,y)==15)continue;
        if(x<b.left)b.left=x;
        if(x>b.right)b.right=x;
        if(y<b.top)b.top=y;
        b.bottom=y;
    }
    return b;
}

static pn_status_t draw_sideways(pn_pool_t *pool,pn_style_fonts_t *styles,unsigned role,pn_font_chain_t *chain,unsigned face,pn_frame_t *view,uint32_t cp,int center,int u,int advance,int px,uint32_t reference,bool italic,bool prepared,uint8_t ink,int reverse){
    // 两侧预留左/右字形外伸与斜体缓冲，避免重音字母（如 é）或斜体字形被截断。
    // Reserve leading/trailing overhang padding so accented Latin (e.g. é) and italics never clip.
    int pad=px/4;
    int draw_pad=reference?0:pad;
    int h=px+px/2,w=advance+2*pad+2;if(w<2)w=2;
    if(reference && w<px+2*pad+2)w=px+2*pad+2;
    size_t bytes=(size_t)((w+1)/2)*h;
    uint8_t *data=pn_alloc_tagged(pool,PN_MEM_LAYOUT,bytes);if(!data)return PN_NO_MEMORY;
    pn_frame_t tile={data,w,h,(size_t)(w+1)/2};
    int left=center-px/2,width=px;
    pn_status_t s=PN_OK;
    if(reference){
        pn_frame_clear(&tile,15);
        s=pn_style_fonts_draw(styles,role,chain,face,&tile,reference,pad*64,px,italic,prepared,0,0);
        if(s==PN_OK){
            ink_bounds_t b=ink_bounds(&tile);
            if(b.right>=b.left){left+=b.left-pad;width=b.right-b.left+1;}
        }else if(s==PN_EMPTY)s=PN_OK;
    }
    pn_frame_clear(&tile,15);
    if(s==PN_OK)s=pn_style_fonts_draw(styles,role,chain,face,&tile,cp,draw_pad*64,px,italic,prepared,0,0);
    if(s==PN_OK && reference){
        ink_bounds_t b=ink_bounds(&tile);
        // 只缩放列宽，固定两端并插值灰阶；前后留白和沿列位置沿用原字形。/ Fit only across the column, interpolating gray with fixed endpoints and retaining inline bearings.
        int span=width>1?width-1:1;
        for(int x=0;x<width && b.bottom>=b.top;x++){
            int pos=x*(b.bottom-b.top),row=b.bottom-pos/span,frac=pos%span;
            for(int i=b.left;i<=b.right;i++){
                unsigned shade=pn_frame_get(&tile,i,row);
                if(frac)shade=(shade*(span-frac)+pn_frame_get(&tile,i,row-1)*frac+span/2)/span;
                blend_pixel(view,left+x,u+i,shade,u+i<reverse?15:ink);
            }
        }
    }else if(s==PN_OK){
        for(int j=0;j<h;j++)for(int i=0;i<w;i++){
            int dy=u+i-draw_pad;
            blend_pixel(view,center-h/2+h-1-j,dy,pn_frame_get(&tile,i,j),dy<reverse?15:ink);
        }
    }
    pn_free(data);return s;
}
pn_status_t pn_vertical_glyph(pn_pool_t *pool,pn_style_fonts_t *styles,unsigned role,pn_font_chain_t *chain,unsigned face,pn_frame_t *view,uint32_t cp,uint32_t previous,uint32_t next,int u,int baseline,int advance,int px,bool italic,bool prepared,uint8_t ink,int reverse){
    int center=view->width-baseline+px*3/8;
    if(cp==32 || cp==0x00a0 || cp==0x3000 || (cp>=0x2000 && cp<=0x200a) || cp==0x202f || cp==0x205f || pn_font_codepoint_ignored(cp))return PN_OK;
    int direction=bracket_direction(cp);
    // 竖排正文/引文中的非全格拉丁及扩展欧洲字符（含 é / ± 等，0x21..0x1FFF 非数字）统一顺时针侧转，与 ASCII 同基线排布避免重叠。
    // Rotate non-full-cell Latin/European glyphs (0x21..0x1FFF, excl. digits) sideways in body/quote text so accented letters like é share the ASCII baseline without overlap.
    if(direction || (role!=0 && cp>=33 && cp<0x2000 && !(cp>='0' && cp<='9'))){
        uint32_t reference=0;
        if(direction){
            reference=direction>0?next:previous;
            // 页界、嵌套标点和西文旁使用同字体的「正」作字面参照。/ Use a representative Han face at page boundaries and beside non-Han text.
            if(!((reference>=0x3400 && reference<=0x4dbf) || (reference>=0x4e00 && reference<=0x9fff) ||
                 (reference>=0x20000 && reference<=0x323af)))reference=0x6b63;
        }
        return draw_sideways(pool,styles,role,chain,face,view,cp,center,u,advance,px,reference,italic,prepared,ink,reverse);
    }
    uint32_t mapped=punctuation(cp);int x=center-px/2,y=u+px*7/8;
    if((cp>='0' && cp<='9') || (role==0 && cp<0x2000)){
        pn_font_choice_t digit;
        if(pn_style_fonts_choose(styles,role,chain,face,cp,&digit)==PN_OK)x+=(px-(digit.advance_64+32)/64)/2;
    }
    pn_status_t s=pn_style_fonts_draw(styles,role,chain,face,view,mapped,x*64,y,italic,prepared,ink,0);
    if(s==PN_EMPTY && mapped!=cp){mapped=cp;s=pn_style_fonts_draw(styles,role,chain,face,view,cp,x*64,y,italic,prepared,ink,0);}
    if(s==PN_OK && reverse>u-px){
        pn_frame_t knockout=*view;if(knockout.height>reverse)knockout.height=reverse;
        if(knockout.height>0)s=pn_style_fonts_draw(styles,role,chain,face,&knockout,mapped,x*64,y,italic,prepared,15,0);
    }
    return s;
}
