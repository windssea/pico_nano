/* SPDX-License-Identifier: Apache-2.0
 * 中文：裁切一次后直接混合4bpp半字节，不改变灰阶取整。
 * English: clip once, then blend 4bpp nibbles directly without changing shade rounding. */
#pragma once
#include "pn_frame.h"
// 精确实现四位灰阶的除 255 四舍五入。/ Exact rounded division by 255 over the 4-bit blend range.
static inline unsigned pn_glyph_blend(unsigned old,unsigned ink,unsigned coverage){
    unsigned value=old*(255-coverage)+ink*coverage+128u;
    return (value+(value>>8))>>8;
}
static inline void pn_font_composite(pn_frame_t *frame,int64_t left,int64_t top,unsigned width,unsigned rows,const uint8_t *data,size_t pitch,bool binary,unsigned ink){
    if(left>=frame->width || top>=frame->height || left<=-(int64_t)width || top<=-(int64_t)rows)return;
    unsigned x0=left<0?(unsigned)-left:0,y0=top<0?(unsigned)-top:0;
    unsigned x1=left+(int64_t)width>frame->width?(unsigned)(frame->width-left):width;
    unsigned y1=top+(int64_t)rows>frame->height?(unsigned)(frame->height-top):rows;
    unsigned begin=(unsigned)((int64_t)x0+left);
    for(unsigned y=y0;y<y1;y++){
        const uint8_t *src=data+(size_t)y*pitch+x0;
        uint8_t *dst=frame->pixels+(size_t)(top+y)*frame->stride+begin/2;
        unsigned n=x1-x0;
        if((begin&1u) && n){
            unsigned c=*src++;
            if(binary)c=c>=128?255:0;
            if(c)*dst=(uint8_t)((*dst&15u)|(pn_glyph_blend(*dst>>4,ink,c)<<4));
            dst++;n--;
        }
        // 相邻两像素共用一次帧读写，透明处不访问 PSRAM。/ Blend a pixel pair in one frame access; transparent pairs need no PSRAM access.
        while(n>=2){
            unsigned lo=src[0],hi=src[1];
            if(binary){lo=lo>=128?255:0;hi=hi>=128?255:0;}
            if((lo&hi)==255)*dst=(uint8_t)(ink*17);
            else if(lo|hi){
                uint8_t old=*dst;
                *dst=(uint8_t)(pn_glyph_blend(old&15u,ink,lo)|(pn_glyph_blend(old>>4,ink,hi)<<4));
            }
            src+=2;dst++;n-=2;
        }
        if(n){
            unsigned c=*src;
            if(binary)c=c>=128?255:0;
            if(c)*dst=(uint8_t)((*dst&240u)|pn_glyph_blend(*dst&15u,ink,c));
        }
    }
}

/// 源和目的半字节独立裁切。/ Clip source and destination nibbles independently.
static inline void pn_font_composite_4bpp(pn_frame_t *frame,int64_t left,int64_t top,unsigned width,unsigned rows,const uint8_t *data,size_t pitch,const uint8_t *lut,bool binary,unsigned ink){
    if(!width || !rows || !data || pitch<width/2u+width%2u || pitch>SIZE_MAX/rows ||
       left>=frame->width || top>=frame->height || left<=-(int64_t)width || top<=-(int64_t)rows)return;
    unsigned x0=left<0?(unsigned)-left:0,y0=top<0?(unsigned)-top:0;
    unsigned x1=left+width>frame->width?(unsigned)(frame->width-left):width;
    unsigned y1=top+rows>frame->height?(unsigned)(frame->height-top):rows;
    for(unsigned y=y0;y<y1;y++){
        const uint8_t *src=data+y*pitch;
        uint8_t *dst=frame->pixels+(size_t)(top+y)*frame->stride;
        for(unsigned x=x0;x<x1;x++){
            unsigned index=(src[x/2]>>(4*(x&1)))&15u,c=lut?lut[index]:index*17u;
            if(binary)c=c>=128?255:0;
            if(!c)continue;
            unsigned px=(unsigned)(left+x),shift=4*(px&1),old=dst[px/2];
            dst[px/2]=(uint8_t)((old&~(15u<<shift))|(pn_glyph_blend((old>>shift)&15u,ink,c)<<shift));
        }
    }
}
