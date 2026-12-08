/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：有界缺字回退选择，度量和绘制不分离来源。
 * English: bounded missing-glyph selection sharing metric and rendering sources.
 * 冻结：不吞IO/媒体/分配错误，不关闭借用主字体。
 * Frozen: preserve I/O/media/allocation errors; never close the borrowed primary.
 */
#include "pn_font_chain.h"
#include "pn_text_file.h"
#include <string.h>

bool pn_font_codepoint_ignored(uint32_t cp){
    if(cp==0x00ADu || cp==0x2060u || cp==0xFEFFu)return true;
    if(cp>=0x200Bu && cp<=0x200Fu)return true;
    if(cp>=0x202Au && cp<=0x202Eu)return true;
    if(cp>=0x2066u && cp<=0x2069u)return true;
    if(cp==0xFE0Eu || cp==0xFE0Fu)return true;
    return false;
}

unsigned pn_font_codepoint_fallbacks(uint32_t cp,uint32_t out[2]){
    if(!out)return 0;
    // 排版空格统一在全链缺字时退回普通空格 U+0020，避免画出空心方框。
    // Degrade missing typographic spaces to ASCII space U+0020 only after the entire chain misses.
    if(cp==0x00A0u || (cp>=0x2000u && cp<=0x200Au) || cp==0x202Fu || cp==0x205Fu || cp==0x3000u){
        out[0]=0x0020u;return 1u;
    }
    // 全角 ASCII（U+FF01..U+FF5E）降级回对应半角 ASCII（U+0021..U+007E）。
    // Degrade missing fullwidth ASCII (U+FF01..U+FF5E) to halfwidth ASCII (U+0021..U+007E).
    if(cp>=0xFF01u && cp<=0xFF5Eu){
        out[0]=cp-0xFEE0u;return 1u;
    }
    switch(cp){
        case 0x2010u:case 0x2011u:case 0x2012u:case 0x2013u:case 0x2014u:case 0x2212u:
            out[0]='-';return 1u;
        case 0x2015u:
            out[0]=0x2014u;out[1]='-';return 2u;
        case 0x2018u:case 0x2019u:case 0x201Au:case 0x201Bu:
            out[0]='\'';return 1u;
        case 0x201Cu:case 0x201Du:case 0x201Eu:case 0x201Fu:
            out[0]='"';return 1u;
        case 0x00B7u:
            out[0]='.';return 1u;
        case 0x2022u:case 0x30FBu:case 0x2027u:case 0xFF65u:
            out[0]=0x00B7u;out[1]='.';return 2u;
        case 0x2026u:
            out[0]='.';return 1u;
        case 0x2039u:case 0x3008u:case 0x00ABu:
            out[0]='<';return 1u;
        case 0x203Au:case 0x3009u:case 0x00BBu:
            out[0]='>';return 1u;
        case 0x300Au:
            out[0]=0x00ABu;out[1]='<';return 2u;
        case 0x300Bu:
            out[0]=0x00BBu;out[1]='>';return 2u;
        case 0x300Cu:case 0x300Eu:
            out[0]=0x201Cu;out[1]='"';return 2u;
        case 0x300Du:case 0x300Fu:
            out[0]=0x201Du;out[1]='"';return 2u;
        case 0x3010u:case 0x3014u:case 0x3016u:
            out[0]='[';return 1u;
        case 0x3011u:case 0x3015u:case 0x3017u:
            out[0]=']';return 1u;
        case 0x3001u:case 0xFF64u:
            out[0]=',';return 1u;
        case 0x3002u:case 0xFF61u:
            out[0]='.';return 1u;
        default:
            return 0u;
    }
}

/// 仅当候选源与主字体及已登记槽位均不同源时追加，避免重复打开同一字库。
/// Append a candidate source only when distinct from the primary and existing slots to avoid duplicate opens.
static bool append_unique(pn_font_chain_t *c,const pn_text_source_t *primary_src,const pn_text_source_t *candidate,unsigned *index_out){
    if(!candidate || !candidate->read_at || c->count>=PN_FONT_CHAIN_MAX)return false;
    if(primary_src && pn_font_source_same(primary_src,candidate))return false;
    for(unsigned i=0;i<c->count;i++)if(pn_font_source_same(&c->sources[i],candidate))return false;
    unsigned idx=c->count++;
    c->sources[idx]=*candidate;
    if(index_out)*index_out=idx;
    return true;
}

pn_status_t pn_font_chain_init(pn_font_chain_t *c,pn_pool_t *pool,pn_font_t *primary,const pn_text_source_t *fallback){
    if(!c || !pool || !primary || !primary->impl || (fallback && !fallback->read_at))return PN_INVALID;
    if(c->primary)return PN_BUSY;
    for(unsigned i=0;i<PN_FONT_CHAIN_MAX;i++)if(c->fonts[i].impl)return PN_BUSY;
    pn_text_source_t primary_src={0};
    pn_status_t ps=pn_font_source(primary,&primary_src);
    if(ps!=PN_OK)return ps;
    *c=(pn_font_chain_t){
        .primary=primary,.pool=pool,.count=0,
        .cjk_index=PN_FONT_CHAIN_MAX,.fallback_index=PN_FONT_CHAIN_MAX,.system_index=PN_FONT_CHAIN_MAX
    };
    // 1) 用户手动配置的备用字体保持在 0 号槽（既有调用契约）。/ Keep user-configured fallback in slot 0.
    if(fallback){
        c->sources[c->count]=*fallback;
        c->fallback_index=c->count++;
    }
    // 2) 可选 TF 完整系统字库：仅当前有效且与前两级不同源时静默纳入，缺卡或未校验直接跳过。
    // Optional TF complete system font: silently include only when valid and distinct from primary/user fallback.
    pn_text_source_t sys_src={0};
    if(pn_font_system_source(&sys_src))(void)append_unique(c,&primary_src,&sys_src,&c->system_index);
    // 3) 固件内置中文阅读库（read-pico-reading.ttf）。/ Resident CJK reading library (read-pico-reading.ttf).
    pn_text_source_t cjk_src=pn_font_fallback_source();
    (void)append_unique(c,&primary_src,&cjk_src,&c->cjk_index);
    // 4) 固件内置西文/符号库（HarmonyOS_Sans_Regular.ttf），补齐外置字体常缺的西文重音、货币、数学符号与 U+00A0。
    // Resident Latin/symbol font (HarmonyOS_Sans_Regular.ttf) for accented Latin, currency, math symbols and U+00A0.
    pn_text_source_t latin_src=pn_font_resident_ui_source();
    (void)append_unique(c,&primary_src,&latin_src,NULL);
    return c->count?PN_OK:PN_INVALID;
}
void pn_font_chain_suspend(pn_font_chain_t *c){if(c)for(unsigned i=0;i<PN_FONT_CHAIN_MAX;i++)pn_font_close(&c->fonts[i]);}
void pn_font_chain_clear(pn_font_chain_t *c){if(c){pn_font_chain_suspend(c);memset(c,0,sizeof *c);}}
static pn_status_t slot(pn_font_chain_t *c,unsigned i,pn_font_t **font){
    if(!c || !c->primary || !c->primary->impl || !c->pool || !c->count || c->count>PN_FONT_CHAIN_MAX || i>=c->count)return PN_INVALID;
    pn_status_t status=c->fonts[i].impl?(c->fonts[i].pixels==c->primary->pixels?PN_OK:pn_font_size(&c->fonts[i],c->primary->pixels)):pn_font_open_direct(&c->fonts[i],c->pool,&c->sources[i],c->primary->pixels);
    // 补字字体与主字体同字重、同清晰度，避免缺字处笔画粗细与灰阶不一。/ Fallback faces share primary weight and sharpness so filled-in glyphs match strokes.
    if(status==PN_OK)status=pn_font_weight(&c->fonts[i],pn_font_weight_level(c->primary));
    if(status==PN_OK)status=pn_font_clarity(&c->fonts[i],pn_font_clarity_level(c->primary));
    if(status==PN_OK)*font=&c->fonts[i];
    return status;
}
pn_status_t pn_font_chain_choose_exact(pn_font_chain_t *c,unsigned face,uint32_t cp,pn_font_choice_t *out){
    if(!c || !c->primary || !c->primary->impl || !out || !c->count || c->count>PN_FONT_CHAIN_MAX || face>PN_FONT_FACE_CJK)return PN_INVALID;
    unsigned preferred=PN_FONT_CHAIN_MAX;
    if(face==PN_FONT_FACE_CJK)preferred=c->cjk_index<c->count?c->cjk_index:PN_FONT_CHAIN_MAX;
    else if(face==PN_FONT_FACE_FALLBACK)preferred=c->fallback_index<c->count?c->fallback_index:0u;
    pn_font_choice_t choice={0};pn_status_t status=PN_EMPTY;
    if(face!=PN_FONT_FACE_BODY && preferred<c->count){status=slot(c,preferred,&choice.font);if(status==PN_OK)status=pn_font_advance(choice.font,cp,&choice.advance_64);}
    if(status==PN_EMPTY){choice.font=c->primary;status=pn_font_advance(choice.font,cp,&choice.advance_64);}
    for(unsigned i=0;status==PN_EMPTY && i<c->count;i++){
        if(face!=PN_FONT_FACE_BODY && i==preferred)continue;
        status=slot(c,i,&choice.font);if(status==PN_OK)status=pn_font_advance(choice.font,cp,&choice.advance_64);
    }
    if(status==PN_OK)status=pn_font_vertical(choice.font,&choice.ascent,&choice.descent);
    if(status==PN_OK){choice.codepoint=cp;choice.ignored=false;*out=choice;}
    return status;
}
pn_status_t pn_font_chain_choose_face(pn_font_chain_t *c,unsigned face,uint32_t cp,pn_font_choice_t *out){
    if(!c || !c->primary || !c->primary->impl || !out || !c->count || c->count>PN_FONT_CHAIN_MAX || face>PN_FONT_FACE_CJK)return PN_INVALID;
    if(pn_font_codepoint_ignored(cp)){
        pn_status_t s=pn_font_source_ready(c->primary);
        pn_font_choice_t choice={.font=c->primary,.codepoint=0,.advance_64=0,.ignored=true};
        if(s==PN_OK)s=pn_font_vertical(c->primary,&choice.ascent,&choice.descent);
        if(s==PN_OK)*out=choice;
        return s;
    }
    pn_status_t status=pn_font_chain_choose_exact(c,face,cp,out);
    if(status!=PN_EMPTY)return status;
    uint32_t fallbacks[2];
    unsigned count=pn_font_codepoint_fallbacks(cp,fallbacks);
    for(unsigned i=0;i<count && status==PN_EMPTY;i++){
        status=pn_font_chain_choose_exact(c,face,fallbacks[i],out);
    }
    return status;
}
pn_status_t pn_font_chain_choose(pn_font_chain_t *c,uint32_t cp,pn_font_choice_t *out){return pn_font_chain_choose_face(c,PN_FONT_FACE_BODY,cp,out);}
pn_status_t pn_font_chain_draw_face(pn_font_chain_t *c,unsigned face,pn_frame_t *frame,uint32_t cp,int32_t x,int baseline,bool slant,bool prepared){
    pn_font_choice_t choice;pn_status_t status=pn_font_chain_choose_face(c,face,cp,&choice);
    if(status!=PN_OK || choice.ignored)return status;
    if(slant)return pn_font_draw_slanted(choice.font,frame,choice.codepoint,x,baseline,PN_FONT_GRAY,prepared);
    return prepared?pn_font_prerender(choice.font,frame,choice.codepoint,x,baseline,PN_FONT_GRAY):pn_font_draw(choice.font,frame,choice.codepoint,x,baseline,PN_FONT_GRAY);
}
pn_status_t pn_font_chain_advance(void *ctx,uint32_t cp,int32_t *out){if(!out)return PN_INVALID;pn_font_choice_t choice;pn_status_t status=pn_font_chain_choose(ctx,cp,&choice);if(status==PN_OK)*out=choice.advance_64;return status;}
pn_status_t pn_font_chain_vertical(pn_font_chain_t *c,int *ascent,int *descent){
    if(!c || !c->primary || !c->primary->impl || !ascent || !descent || !c->count || c->count>PN_FONT_CHAIN_MAX)return PN_INVALID;
    int a,d;pn_status_t status=pn_font_vertical(c->primary,&a,&d);if(status!=PN_OK)return status;
    // 垂直度量仅按主字体、用户备用与常驻中文回退计算，保持可选 TF 完整字库与内置西文兜底严格懒加载，避免冷启动多开引擎与额外 I/O。
    // Compute vertical metrics from primary, user fallback, and resident CJK only so optional TF system & resident Latin slots stay strictly lazy.
    for(unsigned i=0;i<c->count;i++){
        if(i!=c->fallback_index && i!=c->cjk_index)continue;
        pn_font_t *font;status=slot(c,i,&font);if(status!=PN_OK)return status;
        int x,y;status=pn_font_vertical(font,&x,&y);if(status!=PN_OK)return status;
        if(x>a)a=x;
        if(y>d)d=y;
    }
    *ascent=a;*descent=d;return PN_OK;
}
pn_status_t pn_font_chain_draw(pn_font_chain_t *c,pn_frame_t *frame,uint32_t cp,int32_t x,int baseline,pn_font_render_t mode){
    pn_font_choice_t choice;pn_status_t status=pn_font_chain_choose(c,cp,&choice);
    if(status!=PN_OK || choice.ignored)return status;
    return pn_font_draw(choice.font,frame,choice.codepoint,x,baseline,mode);
}
pn_status_t pn_font_chain_prerender(pn_font_chain_t *c,pn_frame_t *frame,uint32_t cp,int32_t x,int baseline,pn_font_render_t mode){
    pn_font_choice_t choice;pn_status_t status=pn_font_chain_choose(c,cp,&choice);
    if(status!=PN_OK || choice.ignored)return status;
    return pn_font_prerender(choice.font,frame,choice.codepoint,x,baseline,mode);
}
pn_status_t pn_font_chain_validate(const pn_font_chain_t *c){
    if(!c || !c->primary || !c->count || c->count>PN_FONT_CHAIN_MAX)return PN_INVALID;
    pn_status_t s=pn_font_source_ready(c->primary);
    for(unsigned i=0;s==PN_OK && i<c->count;i++)if(c->sources[i].validate)s=c->sources[i].validate(c->sources[i].ctx);
    return s;
}
pn_status_t pn_font_chain_verify_retained(const pn_font_chain_t *c){
    if(!c || !c->primary || !c->count || c->count>PN_FONT_CHAIN_MAX)return PN_INVALID;
    if(c->system_index>=c->count)return PN_OK;
    const pn_text_source_t *src=&c->sources[c->system_index];
    pn_status_t s=pn_text_file_verify_retained(c->pool,src);
    if(s==PN_UNSUPPORTED)s=src->validate?src->validate(src->ctx):PN_OK;
    return s;
}
