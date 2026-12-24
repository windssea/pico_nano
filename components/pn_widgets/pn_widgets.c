#define _POSIX_C_SOURCE 200809L
/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：共用绘制控件，见pn_widgets.h。
 * English: shared drawing widgets, see pn_widgets.h.
 */
#include "pn_brand.h"
#include "pn_widgets.h"
#include <string.h>
#include <stdio.h>
void pn_w_book_percent(char *out,size_t capacity,unsigned basis){
    if(basis<=10000u)snprintf(out,capacity,"%u.%u%%",basis/100u,(basis%100u)/10u);
    else snprintf(out,capacity,"—");
}
#define MAX_CHARS 256
/* 文字来源：主字体、方框占位、备用字体、系统补字。/ Glyph source: primary font, box placeholder, external fallback and system fallback. */
enum {SRC_PRIMARY=0,SRC_BOX=1,SRC_FALLBACK=2,SRC_SYSTEM=3,SRC_HANDOFF=4,SRC_READING=5};
static pn_font_t *fallback_font;
static pn_font_t *system_font,*reading_fallback;
pn_font_t *pn_w_reading_fallback(pn_font_t *font){pn_font_t *prior=reading_fallback;reading_fallback=font;return prior;}
/* 文字样式：墨色灰阶与是否加粗（加粗=右移1px整像素再画一遍，命中同一零相位字形缓存）。只在_ex调用期间生效。
 * Text style: ink gray and bold (bold draws again 1 integer px to the right, reusing the same zero-phase glyph cache); active only during an _ex call. */
static uint8_t deepen_edges;
static uint8_t text_ink;static bool text_bold;
#define BOLD_SHIFT 64
void pn_w_set_fallback(pn_font_t *font){fallback_font=font;}
static unsigned font_depth;
bool pn_w_font_scope_top(const pn_w_font_scope_t *scope){
    return scope && (scope->active?scope->depth==font_depth:!font_depth);
}
pn_status_t pn_w_font_scope_begin(pn_w_font_scope_t *scope,pn_pool_t *pool,pn_font_t *external){
    if(!scope || !pool || scope->active || scope->resident.impl || (external && !external->impl))return PN_INVALID;
    pn_status_t s=PN_OK;
    if(!system_font){pn_text_source_t source=pn_font_fallback_source();s=pn_font_open(&scope->resident,pool,&source,24);}
    if(s!=PN_OK)return s;
    scope->depth=++font_depth;scope->previous_system=system_font;scope->previous_external=fallback_font;scope->active=true;
    if(scope->resident.impl)system_font=&scope->resident;
    if(external)fallback_font=external;
    return PN_OK;
}
void pn_w_font_scope_end(pn_w_font_scope_t *scope){
    if(!scope || !scope->active || !pn_w_font_scope_top(scope))return;
    font_depth--;
    system_font=scope->previous_system;fallback_font=scope->previous_external;
    pn_font_close(&scope->resident);memset(scope,0,sizeof *scope);
}
static pn_status_t string_read(void *ctx,uint64_t off,uint8_t *out,size_t cap,size_t *n){
    const char *s=ctx;size_t size=strlen(s);if(off>size)return PN_INVALID;
    size_t take=size-(size_t)off;if(take>cap)take=cap;memcpy(out,s+off,take);*n=take;return PN_OK;
}
// TF 独占前在内存保留这些页面的界面字形。/ Keep interface glyphs in RAM while the card belongs to the transfer or management service.
enum { TILE_EM=32, TILE_WIDTH=40, TILE_HEIGHT=42, TILE_BASE=33 };
typedef struct {
    uint32_t cp;
    int32_t advance;
    uint8_t pixels[TILE_WIDTH*TILE_HEIGHT/2];
} ui_tile_t;
static ui_tile_t *tiles;
static size_t tile_count;
static const char handoff_chars[]=
    "°·×–“”…→、。「」一上下不与中为主书交享仍仓令以件任会传位体作使保候做停储先入全公共关典内"
    "再写准出击分切删别到制刷前加务动勿区单卡即原发取叠口可同名后启回固图在地址域壁处备复大失子字存它"
    "安完定对封将尚局屏已幅并库应底开弹归当录往径待忙性恢意感成或手打扫把拔择持按换据排接推播操支收改"
    "放效数整文新旋无时明是显景暂更有服期未本机材束架查标校检横次款止正每没法浏消添清源满点热片版独理"
    "生用电界留略的盖盘目直省码磁示称移稍第等签管籍类系素纸纹线经结络统继续缓缩网罩置翻背能脑自至获菜"
    "蒙裁装西覆览认记设词试请读败资足路转轮载输过返还这进连退送选透遮部都里重铺锁长闭间阅除随需面页顶"
    "项预饰首验高鸿默（），：；？";
void pn_w_handoff_font_close(void){pn_free(tiles);tiles=NULL;tile_count=0;}
void pn_w_handoff_font_prepare(pn_pool_t *pool){
    pn_w_handoff_font_close();
    if(!pn_font_system_available())return;
    const size_t capacity=95+sizeof(handoff_chars)/2;
    tiles=pn_alloc_optional(pool,PN_MEM_UI,capacity*sizeof *tiles);
    if(!tiles)return;
    pn_text_source_t src=pn_font_builtin_source();
    pn_font_t font={0};
    pn_status_t s=pn_font_open(&font,pool,&src,TILE_EM);
    pn_text_source_t names={(void *)handoff_chars,sizeof(handoff_chars)-1,string_read,NULL};
    pn_text_reader_t reader;
    if(s==PN_OK)s=pn_text_open(&reader,&names,PN_TEXT_UTF8);
    for(unsigned i=0;s==PN_OK && tile_count<capacity;i++){
        uint32_t cp=32+i;
        if(i>=95){pn_text_char_t ch;s=pn_text_next(&reader,&ch);if(s!=PN_OK)break;cp=ch.codepoint;}
        ui_tile_t *tile=&tiles[tile_count];
        s=pn_font_advance(&font,cp,&tile->advance);
        if(s==PN_EMPTY){s=PN_OK;continue;}
        if(s!=PN_OK)break;
        pn_frame_t bitmap={tile->pixels,TILE_WIDTH,TILE_HEIGHT,TILE_WIDTH/2};
        pn_frame_clear(&bitmap,15);
        s=pn_font_draw(&font,&bitmap,cp,3*64,TILE_BASE,PN_FONT_GRAY);
        if(s==PN_OK){tile->cp=cp;tile_count++;}
    }
    pn_font_close(&font);
    if(s!=PN_OK && s!=PN_EMPTY)pn_w_handoff_font_close();
}
static const ui_tile_t *handoff_tile(uint32_t cp){
    size_t lo=0,hi=tile_count;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(tiles[mid].cp<cp)lo=mid+1;else hi=mid;}
    return lo<tile_count && tiles[lo].cp==cp?&tiles[lo]:NULL;
}
static void handoff_draw(const ui_tile_t *tile,pn_font_t *font,pn_frame_t *frame,int x,int base){
    int em=font->pixels,left=x-(3*em+16)/32,top=base-(TILE_BASE*em+16)/32;
    for(int y=0;y*TILE_EM<TILE_HEIGHT*em;y++)for(int dx=0;dx*TILE_EM<TILE_WIDTH*em;dx++){
        int sx=dx*TILE_EM/em,sy=y*TILE_EM/em;
        uint8_t v=tile->pixels[sy*TILE_WIDTH/2+sx/2];
        int cover=15-((sx&1)?v>>4:v&15);
        for(uint8_t d=0;d<deepen_edges;d++)cover=15-(15-cover)*(15-cover)/15;
        if(!cover)continue;
        for(int b=0;b<=(text_bold?1:0);b++){
            int px=left+dx+b,py=top+y;
            int bg=pn_frame_get(frame,px,py);
            pn_frame_pixel(frame,px,py,(uint8_t)((bg*(15-cover)+text_ink*cover+7)/15));
        }
    }
}
/* 把UTF-8解成码点与26.6字宽；超出MAX_CHARS的部分忽略。/ Decode UTF-8 into code points and 26.6 advances; anything past MAX_CHARS is ignored. */
static pn_status_t decode(pn_font_t *font,const char *s,uint32_t *cp,int32_t *adv,uint8_t *missing,size_t *count){
    pn_text_source_t source={(void *)s,strlen(s),string_read,NULL};pn_text_reader_t reader;
    pn_status_t status=pn_text_open(&reader,&source,PN_TEXT_UTF8);if(status!=PN_OK)return status;
    pn_text_char_t c;size_t n=0;
    while(n<MAX_CHARS && (status=pn_text_next(&reader,&c))==PN_OK){
        if(c.codepoint=='\r' || c.codepoint=='\n'){cp[n]=c.codepoint;adv[n]=0;missing[n]=SRC_PRIMARY;n++;continue;}
        int32_t advance;
        const ui_tile_t *tile=font->interface_text?handoff_tile(c.codepoint):NULL;
        pn_status_t measured=PN_OK;
        if(tile){advance=(int32_t)((int64_t)tile->advance*font->pixels/TILE_EM);missing[n]=SRC_HANDOFF;}
        else{measured=pn_font_advance(font,c.codepoint,&advance);missing[n]=SRC_PRIMARY;}
        if(measured==PN_EMPTY){
            // 主界面字库缺字先用系统中文补字，再问备用字体；都缺才画方框。/ Missing UI glyphs use system CJK first, then the external fallback; draw a box only if both lack the glyph.
            if(reading_fallback && pn_font_size(reading_fallback,font->pixels)==PN_OK && pn_font_advance(reading_fallback,c.codepoint,&advance)==PN_OK)missing[n]=SRC_READING;
            else if(system_font && system_font->impl && pn_font_size(system_font,font->pixels)==PN_OK && pn_font_advance(system_font,c.codepoint,&advance)==PN_OK)missing[n]=SRC_SYSTEM;
            else if(fallback_font && fallback_font->impl && pn_font_size(fallback_font,font->pixels)==PN_OK && pn_font_advance(fallback_font,c.codepoint,&advance)==PN_OK)missing[n]=SRC_FALLBACK;
            else{advance=font->pixels*64;missing[n]=SRC_BOX;}
        }
        else if(measured!=PN_OK)return measured;
        if(text_bold)advance+=BOLD_SHIFT;
        if(advance<0 || advance>1216*64)return PN_LIMIT;
        cp[n]=c.codepoint;adv[n]=advance;n++;
    }
    *count=n;return status==PN_EMPTY || n==MAX_CHARS?PN_OK:status;
}
static pn_theme_t theme=PN_THEME_DEFAULT;
void pn_w_set_theme(pn_theme_t value){theme=(unsigned)value<PN_THEME_COUNT?value:PN_THEME_DEFAULT;}
pn_theme_t pn_w_theme(void){return theme;}
void pn_w_theme_mark(pn_frame_t *f,int x,int y,int size){
    if(!f || size<12 || theme==PN_THEME_DEFAULT)return;
    float k=size/32.0f;
    if(theme==PN_THEME_PLAIN){
        pn_w_line(f,x-8*k,y,x+8*k,y,2*k,3);
    }else if(theme==PN_THEME_BOOK){
        for(int d=-6;d<=6;d++){
            int r=6-(d<0?-d:d);
            pn_frame_rect(f,x-r,y+d,2*r+1,1,0);
        }
    }else{
            for(int i=0;i<5;i++){
                static const int petals[][2]={{0,-9},{9,-3},{6,7},{-6,7},{-9,-3}};
                pn_w_dot(f,x+petals[i][0]*k,y+petals[i][1]*k,6.3f*k,0);
            }
            pn_w_dot(f,x,y,7*k,0);pn_w_dot(f,x,y,4*k,15);
    }
}
static uint8_t interface_depth;
void pn_w_set_system_depth(uint8_t depth){interface_depth=depth;}
static bool preview_slant;
static pn_status_t draw_styled(pn_font_t *font,pn_frame_t *frame,uint32_t cp,int32_t x_64,int baseline){
    // 管理界面文字对齐到整像素（delta=0），在墨水屏上笔画更利落且普通/加粗/居中全部命中同一份位图缓存。
    // Snap UI text to integer pixels (delta=0) for crisper e-ink edges and full bitmap-cache reuse across normal/bold/centered strings.
    int32_t snapped=(x_64>=0)?((x_64+32)&~63):(-(((-x_64)+32)&~63));
    uint8_t saved=font->ink;font->ink=text_ink;
    pn_status_t status=preview_slant?pn_font_draw_slanted(font,frame,cp,snapped,baseline,PN_FONT_GRAY,false):pn_font_draw(font,frame,cp,snapped,baseline,PN_FONT_GRAY);
    for(uint8_t d=0;status==PN_OK && d<deepen_edges;d++)status=preview_slant?pn_font_draw_slanted(font,frame,cp,snapped,baseline,PN_FONT_GRAY,false):pn_font_draw(font,frame,cp,snapped,baseline,PN_FONT_GRAY);
    if(status==PN_OK && text_bold)status=preview_slant?pn_font_draw_slanted(font,frame,cp,snapped+BOLD_SHIFT,baseline,PN_FONT_GRAY,false):pn_font_draw(font,frame,cp,snapped+BOLD_SHIFT,baseline,PN_FONT_GRAY);
    font->ink=saved;return status;
}
static pn_status_t glyph(pn_font_t *font,pn_frame_t *frame,uint32_t cp,uint8_t source,int32_t x_64,int baseline){
    if(cp=='\r' || cp=='\n')return PN_OK;
    if(source==SRC_HANDOFF){const ui_tile_t *tile=handoff_tile(cp);if(tile)handoff_draw(tile,font,frame,(x_64+32)/64,baseline);return PN_OK;}
    if(source==SRC_READING)return draw_styled(reading_fallback,frame,cp,x_64,baseline);
    if(source==SRC_PRIMARY)return draw_styled(font,frame,cp,x_64,baseline);
    if(source==SRC_FALLBACK)return draw_styled(fallback_font,frame,cp,x_64,baseline);
    if(source==SRC_SYSTEM)return draw_styled(system_font,frame,cp,x_64,baseline);
    int x=x_64/64,size=font->pixels;
    pn_frame_rect(frame,x+2,baseline-size+4,size-6,1,0);pn_frame_rect(frame,x+2,baseline-2,size-6,1,0);
    pn_frame_rect(frame,x+2,baseline-size+4,1,size-6,0);pn_frame_rect(frame,x+size-5,baseline-size+4,1,size-6,0);return PN_OK;
}
/* 省略号的一点：字体缺“.”时画一个小圆点，不让截断导致整页失败。/ One dot of an ellipsis: a small filled circle when the font lacks '.', so truncation never fails a page. */
static pn_status_t ellipsis_dot(pn_font_t *font,pn_frame_t *frame,int32_t x_64,int baseline,int32_t advance_64){
    pn_status_t status=pn_font_draw(font,frame,'.',x_64,baseline,PN_FONT_GRAY);
    if(status==PN_EMPTY){float r=(float)font->pixels/14.0f;if(r<1.5f)r=1.5f;pn_w_dot(frame,(float)x_64/64.0f+(float)advance_64/128.0f,(float)baseline-r,r,PN_UI_INK);status=PN_OK;}
    return status;
}
static bool is_word(uint32_t c){return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9');}
static int32_t total(const int32_t *adv,size_t n){int32_t sum=0;for(size_t i=0;i<n;i++)sum+=adv[i];return sum;}
static pn_status_t text_width_impl(pn_font_t *font,const char *utf8,int *width){
    if(!font || !font->impl || !utf8 || !width)return PN_INVALID;
    uint32_t cp[MAX_CHARS];int32_t adv[MAX_CHARS];uint8_t miss[MAX_CHARS];size_t n=0;
    pn_status_t status=decode(font,utf8,cp,adv,miss,&n);if(status!=PN_OK)return status;
    *width=(total(adv,n)+32)/64;return PN_OK;
}
static pn_status_t text_impl(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int max_width,pn_align_t align,bool editing){
    if(!font || !font->impl || !frame || !frame->pixels || !utf8)return PN_INVALID;
    uint32_t cp[MAX_CHARS];int32_t adv[MAX_CHARS];uint8_t miss[MAX_CHARS];size_t n=0;
    pn_status_t status=decode(font,utf8,cp,adv,miss,&n);if(status!=PN_OK)return status;
    int32_t width=total(adv,n),limit=max_width*64;size_t first=0,end=n;bool dots=false;int32_t dot=0;
    if(max_width>0 && width>limit){
        // 留出“...”的位置，逐字回退到放得下为止。/ Reserve room for "..." and back off one character at a time.
        int32_t period;if(pn_font_advance(font,'.',&period)!=PN_OK)period=font->pixels*16;
        dot=period;
        while(first<end && width+3*dot>limit){
            if(editing)width-=adv[first++];
            else width-=adv[--end];
        }
        dots=true;width+=3*dot;
    }
    int32_t start=(int32_t)x*64;
    if(max_width>0 && !dots){int32_t room=limit-width;if(align==PN_ALIGN_CENTER)start+=room/2;else if(align==PN_ALIGN_RIGHT)start+=room;}
    else if(max_width==0){if(align==PN_ALIGN_CENTER)start-=width/2;else if(align==PN_ALIGN_RIGHT)start-=width;}
    // 输入框在左侧省略，保留新输入的字和光标；普通标签在右侧省略。/ Elide the left edge for editing and the right edge for labels.
    int32_t dots_x=editing?start:start+width-3*dot;
    if(editing && dots)start+=3*dot;
    for(size_t i=first;i<end;i++){status=glyph(font,frame,cp[i],miss[i],start,baseline);if(status!=PN_OK)return status;start+=adv[i];}
    for(int i=0;dots && i<3;i++){status=ellipsis_dot(font,frame,dots_x+i*dot,baseline,dot);if(status!=PN_OK)return status;}
    if(editing)pn_frame_rect(frame,(start+32)/64+4,baseline-font->pixels+4,3,font->pixels,PN_UI_INK);
    return PN_OK;
}
static pn_status_t text_lines_impl(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,int first_indent,int tracking_64,bool centered,unsigned *used){
    if(!font || !font->impl || (frame && !frame->pixels) || !utf8 || width<=0 || !max_lines || pitch<=0)return PN_INVALID;
    uint32_t cp[MAX_CHARS];int32_t adv[MAX_CHARS];uint8_t miss[MAX_CHARS];size_t n=0;
    pn_status_t status=decode(font,utf8,cp,adv,miss,&n);if(status!=PN_OK)return status;
    for(size_t i=0;i<n;i++){
        if(tracking_64>=0)adv[i]+=tracking_64;
        else if(adv[i]>0){int32_t floor_step=adv[i]/2;if(floor_step<64)floor_step=adv[i]<64?adv[i]:64;adv[i]+=tracking_64;if(adv[i]<floor_step)adv[i]=floor_step;}
    }
    int32_t limit=width*64,period;if(pn_font_advance(font,'.',&period)!=PN_OK)period=font->pixels*16;
    size_t at=0;unsigned line=0;
    while(at<n && line<max_lines){
        while(line>0 && at<n && cp[at]==' ')at++; // 续行不以空格开头。/ Continuation lines do not start with a space.
        if(at>=n)break;
        if(cp[at]=='\r'){at++;continue;}
        if(cp[at]=='\n'){at++;line++;continue;} // 显式换行产生空行，不绘制方框。/ Explicit newline advances a line instead of drawing a missing-glyph box.
        // 本行能放下的字符数；遇显式换行提前折行；最后一行若还有剩余则预留省略号。
        // Characters that fit on this line; stop early at explicit newlines; the last line reserves room for an ellipsis when text remains.
        int32_t room=limit-(line==0?first_indent*64:0);
        int32_t sum=0;size_t end=at;bool last=line+1==max_lines;bool hard_break=false;
        while(end<n){
            if(cp[end]=='\r' || cp[end]=='\n'){hard_break=true;break;}
            if(sum+adv[end]>room)break;
            sum+=adv[end];end++;
        }
        if(end==at && !hard_break)end=at+1,sum=adv[at]; // 单字比整行还宽也至少画一个。/ Draw at least one character even if it is wider than the line.
        // 拉丁单词不在中间折断，中文/标点相邻时也找真实词首。/ Preserve Latin words by finding their actual start, including after CJK or punctuation.
        if(!hard_break && end<n && end>at+1 && is_word(cp[end]) && is_word(cp[end-1])){
            size_t back=end;
            while(back>at && is_word(cp[back-1]))back--;
            if(back>at)end=back;
        }
        size_t next=end;
        if(hard_break){
            if(next<n && cp[next]=='\r')next++;
            if(next<n && cp[next]=='\n')next++;
        }
        bool cut=last && next<n;
        if(cut){sum=0;end=at;while(end<n && cp[end]!='\r' && cp[end]!='\n' && sum+adv[end]+3*period<=room){sum+=adv[end];end++;}next=end;}
        int32_t pen=(int32_t)x*64+(line==0?first_indent*64:0);
        if(centered){int32_t actual=cut?3*period:0;for(size_t i=at;i<end;i++)actual+=adv[i];if(actual<room)pen+=(room-actual)/2;}
        if(frame){for(size_t i=at;i<end;i++){status=glyph(font,frame,cp[i],miss[i],pen,baseline+(int)line*pitch);if(status!=PN_OK)return status;pen+=adv[i];}
            for(int i=0;cut && i<3;i++){status=ellipsis_dot(font,frame,pen,baseline+(int)line*pitch,period);if(status!=PN_OK)return status;pen+=period;}}
        at=next;line++;
    }
    if(used)*used=line;
    return PN_OK;
}
/* 备用字体借用时会被改字号；调用方（例如阅读页的正文字体）依赖原字号，所以每次绘制后还原。
 * Borrowing the fallback font changes its size; callers (e.g. the reading page's body font) depend on the original size, so it is restored after every drawing call. */
static int interface_percent=100;
void pn_w_set_system_size(uint8_t preset){interface_percent=preset==1?90:preset==2?112:100;}
typedef struct {int external,system,original;uint8_t ink,deepen;pn_font_t *primary;} fallback_sizes_t;
static fallback_sizes_t fallback_saved(pn_font_t *font){
    fallback_sizes_t s={.external=fallback_font && fallback_font->impl?fallback_font->pixels:0,
        .system=system_font && system_font->impl?system_font->pixels:0,.ink=text_ink,.deepen=deepen_edges};
    if(font && font->interface_text && text_ink<10){
        if(interface_depth==1){text_ink+=2;deepen_edges=0;}
        else if(interface_depth==2){text_ink=text_ink>2?text_ink-2:0;deepen_edges=2;}
        else deepen_edges=1;
    }
    if(font && font->interface_text && interface_percent!=100){
        int px=(font->pixels*interface_percent+50)/100;
        if(px<8)px=8;
        if(px>128)px=128;
        s.original=font->pixels;s.primary=font;(void)pn_font_size(font,px);
    }
    return s;
}
static pn_status_t fallback_restore(fallback_sizes_t saved,pn_status_t status){
    text_ink=saved.ink;deepen_edges=saved.deepen;
    if(saved.primary){pn_status_t r=pn_font_size(saved.primary,saved.original);if(status==PN_OK)status=r;}
    if(saved.external>0 && fallback_font && fallback_font->pixels!=saved.external){pn_status_t restored=pn_font_size(fallback_font,saved.external);if(status==PN_OK)status=restored;}
    if(saved.system>0 && system_font && system_font->pixels!=saved.system){pn_status_t restored=pn_font_size(system_font,saved.system);if(status==PN_OK)status=restored;}
    return status;
}
pn_status_t pn_w_text_ex(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int max_width,pn_align_t align,uint8_t ink,bool bold){
    uint8_t ink_saved=text_ink;bool bold_saved=text_bold;text_ink=ink>15?15:ink;text_bold=bold;
    pn_status_t status=pn_w_text(font,frame,utf8,x,baseline,max_width,align);
    text_ink=ink_saved;text_bold=bold_saved;return status;
}
pn_status_t pn_w_text_slant_ex(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int max_width,pn_align_t align,uint8_t ink,bool bold,bool italic){
    bool saved=preview_slant;preview_slant=italic;
    pn_status_t status=pn_w_text_ex(font,frame,utf8,x,baseline,max_width,align,ink,bold);
    preview_slant=saved;return status;
}
pn_status_t pn_w_text_lines_ex(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,uint8_t ink,bool bold){
    uint8_t ink_saved=text_ink;bool bold_saved=text_bold;text_ink=ink>15?15:ink;text_bold=bold;
    pn_status_t status=pn_w_text_lines(font,frame,utf8,x,baseline,width,max_lines,pitch,NULL);
    text_ink=ink_saved;text_bold=bold_saved;return status;
}
pn_status_t pn_w_text_lines_centered_ex(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,uint8_t ink,bool bold,unsigned *used){
    if(!frame)return PN_INVALID;
    uint8_t ink_saved=text_ink;bool bold_saved=text_bold;text_ink=ink>15?15:ink;text_bold=bold;
    fallback_sizes_t saved=fallback_saved(font);pn_status_t status=fallback_restore(saved,text_lines_impl(font,frame,utf8,x,baseline,width,max_lines,pitch,0,0,true,used));
    text_ink=ink_saved;text_bold=bold_saved;return status;
}
pn_status_t pn_w_text_lines_measure_ex(pn_font_t *font,const char *utf8,int width,unsigned max_lines,bool bold,unsigned *used){
    if(!used)return PN_INVALID;
    bool bold_saved=text_bold;text_bold=bold;fallback_sizes_t saved=fallback_saved(font);
    pn_status_t status=fallback_restore(saved,text_lines_impl(font,NULL,utf8,0,0,width,max_lines,1,0,0,false,used));text_bold=bold_saved;return status;
}
pn_status_t pn_w_text_width_ex(pn_font_t *font,const char *utf8,bool bold,int *width){
    bool bold_saved=text_bold;text_bold=bold;pn_status_t status=pn_w_text_width(font,utf8,width);text_bold=bold_saved;return status;
}
pn_status_t pn_w_text_width(pn_font_t *font,const char *utf8,int *width){fallback_sizes_t saved=fallback_saved(font);return fallback_restore(saved,text_width_impl(font,utf8,width));}
pn_status_t pn_w_text(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int max_width,pn_align_t align){fallback_sizes_t saved=fallback_saved(font);return fallback_restore(saved,text_impl(font,frame,utf8,x,baseline,max_width,align,false));}
pn_status_t pn_w_input_text(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width){
    if(width<=7)return PN_INVALID;
    fallback_sizes_t saved=fallback_saved(font);return fallback_restore(saved,text_impl(font,frame,utf8,x,baseline,width-7,PN_ALIGN_LEFT,true));
}
pn_status_t pn_w_text_lines(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,unsigned *used){if(!frame)return PN_INVALID;fallback_sizes_t saved=fallback_saved(font);return fallback_restore(saved,text_lines_impl(font,frame,utf8,x,baseline,width,max_lines,pitch,0,0,false,used));}
pn_status_t pn_w_text_flow(pn_font_t *font,pn_frame_t *frame,const char *utf8,int x,int baseline,int width,unsigned max_lines,int pitch,int first_indent,int tracking_64,unsigned *used){if(!frame)return PN_INVALID;fallback_sizes_t saved=fallback_saved(font);return fallback_restore(saved,text_lines_impl(font,frame,utf8,x,baseline,width,max_lines,pitch,first_indent,tracking_64,false,used));}
void pn_w_outline(pn_frame_t *frame,int x,int y,int width,int height,int thickness,uint8_t shade){
    if(!frame || width<=0 || height<=0 || thickness<=0)return;
    if(thickness*2>width)thickness=width/2;
    if(thickness*2>height)thickness=height/2;
    if(thickness<=0)return;
    pn_frame_rect(frame,x,y,width,thickness,shade);pn_frame_rect(frame,x,y+height-thickness,width,thickness,shade);
    pn_frame_rect(frame,x,y+thickness,thickness,height-2*thickness,shade);pn_frame_rect(frame,x+width-thickness,y+thickness,thickness,height-2*thickness,shade);
}
void pn_w_round_outline(pn_frame_t *frame,int x,int y,int width,int height,int radius,int thickness,uint8_t shade){
    if(!frame || width<=0 || height<=0 || thickness<=0)return;
    pn_w_round_stroke(frame,x,y,width,height,radius,(float)thickness,shade);
}
/// 票角内凹，窗棂用阶梯角。/ Incurved tickets and stepped lattice corners.
void pn_w_theme_box(pn_frame_t *f,int x,int y,int w,int h,uint8_t edge,bool solid){
    if(!f || w<4 || h<4)return;
    uint8_t fill=solid?0:15;
    pn_frame_rect(f,x,y,w,h,15);
    if(theme==PN_THEME_PLAIN){
        pn_w_round_fill(f,x,y,w,h,10,fill);
        if(!solid)pn_w_round_stroke(f,x,y,w,h,10,1.5f,edge);
        return;
    }
    int r=w>=100 && h>=46?9:4;
    if(w<24 || h<24)r=1;
    int prev=r;
    for(int i=0;i<(h+1)/2;i++){
        int k=0;
        if(i<r){
            if(theme==PN_THEME_BOOK){while(k<r && k*k+i*i<r*r)k++;}
            else k=i<r/2?r:r/2;
        }
        int border=1+prev-k+(edge==0);
        for(int side=0;side<2;side++){
            int row=y+(side?h-1-i:i);
            pn_frame_rect(f,x+k,row,w-2*k,1,solid?0:edge);
            if(i>(edge==0) && w>2*(k+border))pn_frame_rect(f,x+k+border,row,w-2*(k+border),1,fill);
        }
        prev=k;
    }
}

/* Mono Glass 按钮：主按钮纯墨实心白字；次按钮浅灰雾面加1.5px柔描边；PLAIN只有文字。/ Mono Glass buttons: primary is solid ink with bold white text, secondary a light fog surface with a 1.5 px border, PLAIN is text only. */
pn_status_t pn_w_button(pn_font_t *font,pn_frame_t *frame,const char *label,int x,int y,int width,int height,unsigned style){
    if(!font || !font->impl || !frame || !label || width<=0 || height<=0)return PN_INVALID;
    bool primary=(style&PN_W_SELECTED) && !(style&(PN_W_PLAIN|PN_W_DISABLED));
    if(theme!=PN_THEME_DEFAULT && !(style&PN_W_PLAIN)){
        uint8_t edge=style&PN_W_DISABLED?PN_UI_DISABLED:PN_UI_INK;
        pn_w_theme_box(frame,x,y,width,height,edge,primary);
    }else if(primary){pn_w_round_fill(frame,x,y,width,height,PN_UI_RADIUS,PN_UI_INK);}
    else if(!(style&PN_W_PLAIN)){pn_w_round_fill(frame,x,y,width,height,PN_UI_RADIUS,PN_UI_SURFACE);pn_w_round_stroke(frame,x,y,width,height,PN_UI_RADIUS,1.5f,(style&PN_W_DISABLED)?PN_UI_SELECT:8);}
    int baseline=y+height/2+font->pixels*3/8;
    return pn_w_text_ex(font,frame,label,x+12,baseline,width-24,PN_ALIGN_CENTER,primary?PN_UI_PAPER:(style&PN_W_DISABLED)?PN_UI_DISABLED:PN_UI_INK,primary);
}
pn_status_t pn_w_loading(pn_font_t *font,pn_frame_t *frame,const char *title,const char *detail,int percent,int y){
    return pn_w_loading_phase(font,frame,title,detail,percent,y,0);
}
pn_status_t pn_w_loading_phase(pn_font_t *font,pn_frame_t *frame,const char *title,const char *detail,int percent,int y,unsigned phase){
    if(!font || !font->impl || !frame || !frame->pixels || !title || percent < -1 || percent>100)return PN_INVALID;
    int saved=font->pixels;bool centered=y<0;
    if(centered)y=(frame->height-PN_UI_LOADING_HEIGHT)/2;
    int width=frame->width-2*PN_UI_MARGIN,x=PN_UI_MARGIN,cx=frame->width/2;
    // 大面积灰底改为纸白；全屏只留插画，嵌入式等待保留细框与现有按钮区域。/ Replace the broad gray fill with paper white; full-screen waits keep just the illustration, while embedded waits retain a hairline and existing button regions.
    pn_w_round_fill(frame,x,y,width,PN_UI_LOADING_HEIGHT,PN_UI_CARD_RADIUS,PN_UI_PAPER);
    if(!centered)pn_w_round_stroke(frame,x,y,width,PN_UI_LOADING_HEIGHT,PN_UI_CARD_RADIUS,1,PN_UI_STROKE);
    pn_w_loading_pose(frame,y,phase);
    pn_status_t s=pn_font_size(font,34);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,title,x+24,y+204,width-48,PN_ALIGN_CENTER,PN_UI_INK,true);
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK && detail){
        fallback_sizes_t fallback=fallback_saved(font);uint8_t ink_saved=text_ink;bool bold_saved=text_bold;text_ink=PN_UI_MUTED;text_bold=false;
        s=text_lines_impl(font,frame,detail,x+32,y+240,width-64,2,32,0,0,true,NULL);
        text_ink=ink_saved;text_bold=bold_saved;s=fallback_restore(fallback,s);
    }
    if(percent>=0){int track=width-160;pn_w_round_fill(frame,x+40,y+288,track,6,3,PN_UI_SELECT);if(percent)pn_w_round_fill(frame,x+40,y+288,track*percent/100,6,3,PN_UI_INK);
        char value[8];snprintf(value,sizeof value,"%d%%",percent);if(s==PN_OK)s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text(font,frame,value,x+width-100,y+299,60,PN_ALIGN_RIGHT);
    }else{
        // 三个等重小点表示未知等待，不映射为完成比例。/ Three equally weighted dots denote an unknown wait, never a completion ratio.
        for(int i=0;i<3;i++)pn_frame_rect(frame,cx-18+i*14,y+292,8,4,PN_UI_STROKE);
    }
    pn_status_t restored=pn_font_size(font,saved);return s==PN_OK?restored:s;
}
pn_status_t pn_w_tabbar_icons(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const pn_icon_t *icons,unsigned count,unsigned active,unsigned disabled,int y,int height){
    if(!font || !font->impl || !frame || !labels || !count || count>4 || height<=0)return PN_INVALID;
    int fw=frame->width;
    pn_frame_rect(frame,0,y,fw,2,PN_UI_STROKE);
    pn_status_t status=PN_OK;
    for(unsigned i=0;i<count && status==PN_OK;i++){
        int x0=(int)((unsigned)fw*i/count),x1=(int)((unsigned)fw*(i+1)/count),cx=(x0+x1)/2;
        if(icons){
            // 当前项加深边框；标签可超出胶囊，仍保持黑字。/ Outline the active item; its label may extend beyond the pill and stays dark.
            bool off=(disabled&(1u<<i))!=0,on=i==active && !off;
            if(on){pn_w_round_fill(frame,x0+20,y+10,x1-x0-40,height-18,22,PN_UI_ACTIVE);pn_w_round_stroke(frame,x0+20,y+10,x1-x0-40,height-18,22,2.0f,PN_UI_INK);}
            pn_w_icon(frame,icons[i],cx-18,y+18,36,off?PN_UI_DISABLED:PN_UI_INK);
            status=pn_w_text_ex(font,frame,labels[i],x0,y+92,x1-x0,PN_ALIGN_CENTER,off?PN_UI_DISABLED:on?PN_UI_INK:PN_UI_MUTED,on);
        }else{
            bool off=(disabled&(1u<<i))!=0;
            if(i==active && !off)pn_frame_rect(frame,x0+24,y+2,x1-x0-48,6,PN_UI_INK);
            status=pn_w_text_ex(font,frame,labels[i],x0,y+height/2+font->pixels*3/8+4,x1-x0,PN_ALIGN_CENTER,off?PN_UI_DISABLED:PN_UI_INK,false);
        }
    }
    return status;
}
pn_status_t pn_w_tabbar(pn_font_t *font,pn_frame_t *frame,const char *const *labels,unsigned count,unsigned active,unsigned disabled,int y,int height){
    return pn_w_tabbar_icons(font,frame,labels,NULL,count,active,disabled,y,height);
}
int pn_w_tabbar_hit(unsigned count,int y,int height,int x,int hit_y){
    int fw=pn_ui_width();
    if(!count || count>4 || x<0 || x>=fw || hit_y<y || hit_y>=y+height)return -1;
    return (int)((unsigned)x*count/(unsigned)fw);
}
/* 状态带共享的电量、时间与无线状态：由设备/模拟器写入，绘制只读取。/ Battery, clock and wireless state shared by every status band: written by the device or simulator, only read while drawing. */
static int status_battery=-1;static char status_clock[8];static bool status_wifi,status_charging;
void pn_w_set_battery(int percent){status_battery=percent<0?-1:percent>100?100:percent;}
int pn_w_battery_level(void){return status_battery;}
void pn_w_set_charging(bool charging){status_charging=charging;}
static char status_brand[PN_W_BRAND_MAX]; ///< 全局状态带左上角自定义文案，空则显示PicoNano / Global custom top-left status label; empty shows PicoNano
void pn_w_set_clock(const char *hhmm){size_t n=0;if(hhmm)while(hhmm[n] && n<sizeof status_clock-1){status_clock[n]=hhmm[n];n++;}status_clock[n]=0;}
void pn_w_set_wifi(bool connected){status_wifi=connected;}
void pn_w_set_brand(const char *text){size_t n=0;if(text)while(text[n] && n<sizeof status_brand-1){status_brand[n]=text[n];n++;}status_brand[n]=0;}
const char *pn_w_brand(void){return status_brand;}
pn_w_status_snapshot_t pn_w_status_snapshot(void){pn_w_status_snapshot_t view={.battery=status_battery,.wifi=status_wifi,.charging=status_charging};strcpy(view.clock,status_clock);return view;}
static pn_status_t draw_status_right(pn_font_t *font,pn_frame_t *frame,int center,int baseline){
    int right=frame->width-PN_UI_MARGIN;
    pn_status_t status=PN_OK;
    if(status_battery>=0){
        char text[8];int n=status_battery;char *p=text;if(n>=100){*p++='1';*p++='0';*p++='0';}else{if(n>=10)*p++=(char)('0'+n/10);*p++=(char)('0'+n%10);}*p++='%';*p=0;
        pn_w_battery_status(frame,right-44,center-11,44,22,status_battery,status_charging,PN_UI_INK);right-=54;
        int w=0;if(pn_w_text_width(font,text,&w)!=PN_OK)w=60;
        status=pn_w_text(font,frame,text,right-w,baseline,w+2,PN_ALIGN_RIGHT);right-=w+16;
    }
    if(status_wifi){pn_w_icon(frame,PN_ICON_WIFI,right-30,center-15,30,PN_UI_INK);right-=42;}
    if(status==PN_OK && status_clock[0])status=pn_w_text(font,frame,status_clock,right-100,baseline,100,PN_ALIGN_RIGHT);
    return status;
}
pn_status_t pn_w_status_named(pn_font_t *font,pn_frame_t *frame,const char *left_text){
    if(!font || !font->impl || !frame)return PN_INVALID;
    int original=font->pixels;pn_status_t status=pn_font_size(font,24);
    const char *brand=(left_text && *left_text)?left_text:(*status_brand?status_brand:PN_BRAND_NAME);
    // 左：全局自定义文案或产品名；右：时间（已知时）、无线（已连接时）、电量。都只显示真实读到的值。/ Left: global custom label or product name; right: clock (when known), wireless (when connected) and battery, all only when actually read.
    const int center=30;
    int em=font->interface_text?(24*interface_percent+50)/100:24;
    int digit=(em*3+4)/8,label=digit;
    if(pn_font_size(font,em)==PN_OK){
        (void)pn_font_center_offset(font,'0',&digit);
        label=digit;
        if((unsigned char)brand[0]>=128)(void)pn_font_center_offset(font,0x4e2d,&label);
        status=pn_font_size(font,24);
    }
    int baseline=center+digit;
    int fw=frame->width;
    if(status==PN_OK)status=pn_w_text_ex(font,frame,brand,PN_UI_MARGIN,center+label,fw>800?560:360,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(status==PN_OK)status=draw_status_right(font,frame,center,baseline);
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
pn_status_t pn_w_status(pn_font_t *font,pn_frame_t *frame){return pn_w_status_named(font,frame,NULL);}
enum { LAND_BACK_X=24,LAND_BACK_W=208,LAND_HEADER_Y=12,LAND_HEADER_CTL_H=54,LAND_ACTION_X=760,LAND_ACTION_W=176 };
static pn_status_t landscape_header(pn_font_t *font,pn_frame_t *frame,const char *back,const char *title,const char *action,unsigned style){
    int original=font->pixels;
    pn_status_t s=pn_font_size(font,24);
    if(s==PN_OK)s=draw_status_right(font,frame,39,48);
    if(s==PN_OK && back && *back){
        if(back[0]=='<' && back[1]==' '){
            pn_w_icon(frame,PN_ICON_BACK,LAND_BACK_X+4,26,26,PN_UI_MUTED);
            back+=2;
        }
        s=pn_w_text_ex(font,frame,back,LAND_BACK_X+34,49,LAND_BACK_W-42,PN_ALIGN_LEFT,PN_UI_INK,false);
    }
    if(s==PN_OK){
        int right=action?LAND_ACTION_X-16:960,left=LAND_BACK_X+LAND_BACK_W+12;
        int measured=0,center=frame->width/2;
        s=pn_font_size(font,30);
        if(s==PN_OK)s=pn_w_text_width_ex(font,title,true,&measured);
        if(measured<=2*(right-center))left=2*center-right;
        if(s==PN_OK)s=pn_w_text_ex(font,frame,title,left,50,right-left,PN_ALIGN_CENTER,PN_UI_INK,true);
    }
    if(s==PN_OK && action){
        s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_button(font,frame,action,LAND_ACTION_X,LAND_HEADER_Y,LAND_ACTION_W,LAND_HEADER_CTL_H,style);
    }
    pn_frame_rect(frame,PN_UI_MARGIN,PN_W_LAND_HEADER_H-2,frame->width-2*PN_UI_MARGIN,1,PN_UI_RULE);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
pn_status_t pn_w_header(pn_font_t *font,pn_frame_t *frame,const char *back,const char *title,const char *action){
    if(!font || !font->impl || !frame || !title)return PN_INVALID;
    if(frame->width==1216)return landscape_header(font,frame,back,title,action,PN_W_SELECTED);
    if(!back)back="";
    int original=font->pixels,fw=frame->width;
    // 顶部：状态带，其下导航行：25px清晰炭黑返回、32px居中加粗标题、右侧可选主按钮；左右留32px边距的1px细底线。
    // Top: status band, then navigation row with 25 px charcoal Back, 32 px centered bold title, optional right button, and an inset 1 px divider.
    pn_status_t status=pn_w_status(font,frame);
    if(status==PN_OK)status=pn_font_size(font,25);
    if(status==PN_OK && back[0]=='<' && back[1]==' '){pn_w_icon(frame,PN_ICON_BACK,PN_UI_MARGIN-4,76,26,PN_UI_MUTED);status=pn_w_text_ex(font,frame,back+2,PN_UI_MARGIN+24,99,172,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    else if(status==PN_OK)status=pn_w_text_ex(font,frame,back,PN_UI_MARGIN,99,200,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(status==PN_OK)status=pn_font_size(font,32);
    if(status==PN_OK){int tx=action?176:156,tw=fw-2*tx;status=pn_w_text_ex(font,frame,title,tx,100,tw,PN_ALIGN_CENTER,PN_UI_INK,true);}
    if(status==PN_OK)status=pn_font_size(font,26);
    if(status==PN_OK && action)status=pn_w_button(font,frame,action,fw-PN_UI_MARGIN-128,64,128,52,PN_W_SELECTED);
    int rule=PN_W_HEADER_H-2;
    pn_frame_rect(frame,PN_UI_MARGIN,rule,fw-2*PN_UI_MARGIN,1,theme==PN_THEME_DEFAULT?12:7);
    if(theme==PN_THEME_PLAIN)pn_w_round_fill(frame,fw/2-28,rule-5,56,3,1,0);
    if(theme==PN_THEME_BOOK || theme==PN_THEME_SHEEP){
        if(theme==PN_THEME_BOOK)pn_frame_rect(frame,PN_UI_MARGIN,rule-4,fw-2*PN_UI_MARGIN,1,3);
        pn_frame_rect(frame,fw/2-17,rule-6,34,7,15);
        pn_w_theme_mark(frame,fw/2,rule-3,18);
    }
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
int pn_w_settings_header_hit(int x,int y,bool has_action){
    if(pn_ui_landscape())return pn_w_header_hit(x,y,has_action);
    if(y<52 || y>=124)return 0;
    if(x>=16 && x<160)return 1;
    return has_action && x>=500 && x<652?2:0;
}
int pn_w_header_hit(int x,int y,bool has_action){
    int fw=pn_ui_width();
    if(pn_ui_landscape()){
        if(y<LAND_HEADER_Y || y>=LAND_HEADER_Y+LAND_HEADER_CTL_H)return 0;
        if(x>=LAND_BACK_X && x<LAND_BACK_X+LAND_BACK_W)return 1;
        return has_action && x>=LAND_ACTION_X && x<LAND_ACTION_X+LAND_ACTION_W?2:0;
    }
    if(y<0 || y>=PN_W_HEADER_H || x<0 || x>=fw)return 0;
    if(x<240)return 1;
    return has_action && x>=fw-184 && x<fw-12 && y>=44?2:0;
}
/* 分段控件：与卡片/顶栏同宽的雾面圆角轨道（16px圆角+1.5px柔描边），选中态为纯墨实心胶囊配加粗白字，相邻未选格间绘细竖线；disabled为真时整组置灰弱化。
 * Segmented control: full-width fog rounded track (16 px radius + 1.5 px border), solid ink active capsule with bold white text and fine vertical dividers between inactive cells; dimmed when disabled. */
pn_status_t pn_w_segments_in(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const char *const *notes,unsigned count,int selected,int track_x,int y,int track_w,int height,bool disabled){
    if(!font || !font->impl || !frame || !labels || !count || count>6 || height<=0 || track_w<=16)return PN_INVALID;
    int original=font->pixels;pn_status_t status=PN_OK;
    int pad=4,inner_w=track_w-2*pad,inner_h=height-2*pad;
    if(inner_h<16)inner_h=height;
    bool ruled=!disabled && (theme==PN_THEME_PLAIN);
    if(ruled){
        pn_frame_rect(frame,track_x,y,track_w,height,15);
        pn_frame_rect(frame,track_x,y+height-1,track_w,1,10);
    }else if(theme!=PN_THEME_DEFAULT){
        pn_w_theme_box(frame,track_x,y,track_w,height,disabled?10:3,false);
    }else{
        int radius=16;
        pn_w_round_fill(frame,track_x,y,track_w,height,radius,PN_UI_SURFACE);
        pn_w_round_stroke(frame,track_x,y,track_w,height,radius,1.5f,disabled?PN_UI_SELECT:10);
    }
    int label_px=count>=5u?24:26;
    int note_px=18;
    int div_h=height>40?height-32:12;
    int div_y=y+(height-div_h)/2;
    for(unsigned i=0;i<count && status==PN_OK;i++){
        int x0=track_x+pad+(int)(inner_w*(int)i/(int)count);
        int x1=track_x+pad+(int)(inner_w*(int)(i+1)/(int)count);
        int cw=x1-x0;
        bool on=(int)i==selected;
        bool two=notes && notes[i] && *notes[i];
        if(on && !disabled){
            if(ruled){
                pn_frame_rect(frame,x0+cw/6,y+height-4,cw*2/3,4,0);
            }else if(theme!=PN_THEME_DEFAULT)pn_w_theme_box(frame,x0+1,y+pad,cw-2,inner_h,0,true);
            else pn_w_round_fill(frame,x0+1,y+pad,cw-2,inner_h,12,PN_UI_INK);
        }else if(on && disabled){
            pn_w_round_fill(frame,x0+1,y+pad,cw-2,inner_h,12,PN_UI_SELECT);
            pn_w_round_stroke(frame,x0+1,y+pad,cw-2,inner_h,12,1.5f,PN_UI_ACTIVE);
        }else if(!ruled && i+1<count && (int)(i+1)!=selected){
            pn_frame_rect(frame,x1,div_y,1,div_h,disabled?PN_UI_SELECT:PN_UI_RULE);
        }
        uint8_t label_ink=disabled?(on?6u:8u):(on && !ruled?PN_UI_PAPER:1u);
        uint8_t note_ink=disabled?(on?7u:9u):(on && !ruled?13u:5u);
        status=pn_font_size(font,label_px);
        int label_y=two?(y+height/2-3):(y+height/2+label_px*3/8);
        if(status==PN_OK)status=pn_w_text_ex(font,frame,labels[i],x0+4,label_y,cw-8,PN_ALIGN_CENTER,label_ink,on && !disabled);
        if(status==PN_OK && two){
            status=pn_font_size(font,note_px);
            if(status==PN_OK)status=pn_w_text_ex(font,frame,notes[i],x0+4,y+height/2+24,cw-8,PN_ALIGN_CENTER,note_ink,false);
        }
    }
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
pn_status_t pn_w_segments_ex(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const char *const *notes,unsigned count,int selected,int y,int height,bool disabled){
    if(!frame)return PN_INVALID;
    return pn_w_segments_in(font,frame,labels,notes,count,selected,PN_UI_MARGIN,y,frame->width-2*PN_UI_MARGIN,height,disabled);
}
pn_status_t pn_w_segments(pn_font_t *font,pn_frame_t *frame,const char *const *labels,const char *const *notes,unsigned count,int selected,int y,int height){
    return pn_w_segments_ex(font,frame,labels,notes,count,selected,y,height,false);
}
int pn_w_segments_hit_in(unsigned count,int track_x,int y,int track_w,int height,int x,int hit_y){
    if(!count || count>6 || height<=0 || track_w<=16 || hit_y<y || hit_y>=y+height || x<track_x || x>=track_x+track_w)return -1;
    int rel=x-track_x-4,inner=track_w-8;
    for(unsigned i=1;i<count;i++)if(rel<inner*(int)i/(int)count)return (int)i-1;
    return (int)count-1;
}
int pn_w_segments_hit(unsigned count,int y,int height,int x,int hit_y){
    int fw=pn_ui_width();
    return pn_w_segments_hit_in(count,PN_UI_MARGIN,y,fw-2*PN_UI_MARGIN,height,x,hit_y);
}
pn_status_t pn_w_form_choice_ex(pn_font_t *font,pn_frame_t *frame,pn_w_form_row_t row,const char *label,
                               const char *const *choices,unsigned count,int selected,bool disabled){
    int original=font->pixels;
    pn_status_t s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,label,row.x,row.y+row.h/2+9,row.label_w-12,PN_ALIGN_LEFT,disabled?PN_UI_DISABLED:PN_UI_INK,!disabled);
    if(s==PN_OK)s=pn_w_segments_in(font,frame,choices,NULL,count,selected,row.x+row.label_w,row.y,row.w-row.label_w,row.h,disabled);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
pn_status_t pn_w_form_choice(pn_font_t *font,pn_frame_t *frame,pn_w_form_row_t row,const char *label,
                            const char *const *choices,unsigned count,int selected){
    return pn_w_form_choice_ex(font,frame,row,label,choices,count,selected,false);
}
int pn_w_form_choice_hit(pn_w_form_row_t row,unsigned count,int x,int y){
    return pn_w_segments_hit_in(count,row.x+row.label_w,row.y,row.w-row.label_w,row.h,x,y);
}
/* 共享顶部分页签：大尺寸易触控浅灰底槽（18px圆角+1.5px柔描边），选中态为纯墨实心胶囊配28/25px加粗白字，适配100%与112%系统字号。
 * Shared top tab bar: thumb-friendly rounded fog track (18 px radius + 1.5 px border), solid ink active capsule with 28/25 px bold white text for 100% and 112% UI text. */
pn_status_t pn_w_tabs_ex(pn_font_t *font,pn_frame_t *frame,const char *const *labels,unsigned count,unsigned active,unsigned disabled_mask,int y,int height){
    if(!font || !font->impl || !frame || !labels || !count || count>4 || height<44)return PN_INVALID;
    if(frame->width==1216 && y==PN_W_TABS_Y)y=98;
    int original=font->pixels,tabs_w=frame->width-2*PN_UI_MARGIN;
    bool ruled=theme==PN_THEME_PLAIN;
    if(ruled){
        pn_frame_rect(frame,PN_W_TABS_X,y,tabs_w,height,15);
        pn_frame_rect(frame,PN_W_TABS_X,y+height-1,tabs_w,1,9);
    }else if(theme!=PN_THEME_DEFAULT){
        pn_w_theme_box(frame,PN_W_TABS_X,y,tabs_w,height,3,false);
    }else{
        int radius=18;
        pn_w_round_fill(frame,PN_W_TABS_X,y,tabs_w,height,radius,PN_UI_SURFACE);
        pn_w_round_stroke(frame,PN_W_TABS_X,y,tabs_w,height,radius,1.5f,10);
    }
    int pad=5,inner_w=tabs_w-2*pad,inner_h=height-2*pad;
    int font_px=count<=2u?28:25;
    pn_status_t status=pn_font_size(font,font_px);
    int baseline=y+height/2+font_px*3/8;
    int div_h=26,div_y=y+(height-div_h)/2;
    for(unsigned i=0;i<count && status==PN_OK;i++){
        int x0=PN_W_TABS_X+pad+(int)(inner_w*(int)i/(int)count);
        int x1=PN_W_TABS_X+pad+(int)(inner_w*(int)(i+1)/(int)count);
        int cw=x1-x0;
        bool disabled=(disabled_mask&(1u<<i))!=0;
        bool on=(i==active) && !disabled;
        if(on && ruled){
            pn_frame_rect(frame,x0+cw/4,y+height-4,cw/2,4,0);
        }else if(on && theme!=PN_THEME_DEFAULT)pn_w_theme_box(frame,x0+1,y+pad,cw-2,inner_h,0,true);
        else if(on)pn_w_round_fill(frame,x0+1,y+pad,cw-2,inner_h,14,PN_UI_INK);
        else if(!ruled && i+1<count && i+1!=active && !disabled && !(disabled_mask&(1u<<(i+1))))pn_frame_rect(frame,x1,div_y,1,div_h,PN_UI_RULE);
        uint8_t ink=on?(ruled?PN_UI_INK:PN_UI_PAPER):disabled?PN_UI_DISABLED:3u;
        status=pn_w_text_ex(font,frame,labels[i],x0+4,baseline,cw-8,PN_ALIGN_CENTER,ink,on);
    }
    pn_status_t restored=pn_font_size(font,original);
    return status==PN_OK?restored:status;
}
pn_status_t pn_w_tabs(pn_font_t *font,pn_frame_t *frame,const char *const *labels,unsigned count,unsigned active,int y,int height){
    return pn_w_tabs_ex(font,frame,labels,count,active,0u,y,height);
}
int pn_w_tabs_hit_ex(unsigned count,unsigned disabled_mask,int y,int height,int x,int hit_y){
    int tabs_w=pn_ui_width()-2*PN_UI_MARGIN;
    if(!count || count>4 || height<=0 || x<PN_W_TABS_X || x>=PN_W_TABS_X+tabs_w)return -1;
    if(pn_ui_landscape() && y==PN_W_TABS_Y)y=98;
    int top=y-PN_W_TABS_HIT_PAD;
    if(y>=PN_W_HEADER_H && top<PN_W_HEADER_H)top=PN_W_HEADER_H;
    int bottom=y+height+PN_W_TABS_HIT_PAD;
    if(hit_y<top || hit_y>=bottom)return -1;
    int slot=(int)((unsigned)(x-PN_W_TABS_X)*count/(unsigned)tabs_w);
    if(!pn_ui_landscape()){
        // 与绘制端的五像素内衬共用分界。/ Match the five-pixel inset of the painted tabs.
        slot=0;
        while(slot+1<(int)count && x>=PN_W_TABS_X+5+(tabs_w-10)*(slot+1)/(int)count)slot++;
    }
    if(slot<0 || (unsigned)slot>=count || (disabled_mask&(1u<<(unsigned)slot)))return -1;
    return slot;
}
int pn_w_tabs_hit(unsigned count,int y,int height,int x,int hit_y){
    return pn_w_tabs_hit_ex(count,0u,y,height,x,hit_y);
}
/* 引导说明横条：圆角雾面底、1px浅灰描边、左侧4px深灰竖条、22px信息图标与自动居中折行说明。
 * Guidance callout banner: rounded fog surface, 1 px light border, left 4 px vertical bar, 22 px info icon and vertically centered wrapped text. */
pn_status_t pn_w_callout(pn_font_t *font,pn_frame_t *frame,const char *text,int y,int height,unsigned max_lines){
    if(!font || !font->impl || !frame || !frame->pixels || !text || height<48 || !max_lines)return PN_INVALID;
    int original=font->pixels;
    int x=PN_UI_MARGIN,w=frame->width-2*PN_UI_MARGIN;
    pn_w_round_fill(frame,x,y,w,height,14,PN_UI_SURFACE);
    pn_w_round_stroke(frame,x,y,w,height,14,1.0f,12);
    pn_w_round_fill(frame,x+12,y+14,4,height-28,2,4);
    pn_w_icon(frame,PN_ICON_INFO,x+28,y+(height-22)/2,22,4);
    pn_status_t status=pn_font_size(font,21);
    unsigned used=1;
    if(status==PN_OK)status=pn_w_text_lines_measure_ex(font,text,w-76,max_lines,false,&used);
    if(used==0)used=1;
    const int pitch=30;
    int block_h=(int)(used-1u)*pitch+20;
    int top=y+(height-block_h)/2;
    if(top<y+12)top=y+12;
    int baseline=top+17;
    if(status==PN_OK)status=pn_w_text_lines_ex(font,frame,text,x+60,baseline,w-76,max_lines,pitch,4,false);
    pn_status_t restored=pn_font_size(font,original);
    return status==PN_OK?restored:status;
}
pn_status_t pn_w_section(pn_font_t *font,pn_frame_t *frame,const char *title,int baseline){
    if(!font || !font->impl || !frame || !title)return PN_INVALID;
    int original=font->pixels,fw=frame->width;pn_status_t status=pn_font_size(font,28);
    if(status==PN_OK)status=pn_w_text(font,frame,title,PN_UI_MARGIN,baseline,fw-2*PN_UI_MARGIN,PN_ALIGN_LEFT);
    pn_frame_rect(frame,PN_UI_MARGIN,baseline+10,fw-2*PN_UI_MARGIN,2,PN_UI_INK);
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
/* 开关：开为深色轨道白钮靠右；关为浅灰轨道带描边、白钮靠左（规范C09）。/ Toggle: on is a dark track with a white knob on the right; off a light outlined track with a white outlined knob on the left (spec C09). */
void pn_w_toggle(pn_frame_t *frame,int x,int y,bool on){
    if(!frame)return;
    if(theme!=PN_THEME_DEFAULT){
        pn_w_round_fill(frame,x,y,64,36,18,on?0:15);
        pn_w_round_stroke(frame,x,y,64,36,18,2,on?0:7);
        pn_w_dot(frame,x+(on?46:18),y+18,13,on?15:6);
        return;
    }
    if(on){pn_w_round_fill(frame,x,y,64,36,18,PN_UI_INK);pn_w_dot(frame,(float)(x+46),(float)(y+18),12.0f,PN_UI_PAPER);}
    else{pn_w_round_fill(frame,x,y,64,36,18,PN_UI_SELECT);pn_w_round_stroke(frame,x,y,64,36,18,2.0f,PN_UI_STROKE);pn_w_dot(frame,(float)(x+18),(float)(y+18),13.0f,PN_UI_INK);pn_w_dot(frame,(float)(x+18),(float)(y+18),10.0f,PN_UI_PAPER);}
}
pn_status_t pn_w_row_icon(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,int icon,unsigned flags,int y){
    if(!font || !font->impl || !frame || !label)return PN_INVALID;
    int original=font->pixels,fw=frame->width;pn_status_t status=pn_font_size(font,34);
    int lead=icon>=0?52:0,tail=(flags&PN_ROW_CHEVRON)?36:(flags&(PN_ROW_ON|PN_ROW_OFF))?80:0,value_width=0;
    if(status==PN_OK && value && *value){status=pn_font_size(font,30);if(status==PN_OK)status=pn_w_text_width(font,value,&value_width);if(status==PN_OK)status=pn_font_size(font,34);}
    int label_room=fw-2*PN_UI_MARGIN-lead-tail-(value_width?value_width+24:0);
    if(icon>=0)pn_w_icon(frame,(pn_icon_t)icon,PN_UI_MARGIN,y+22,36,PN_UI_INK);
    if(status==PN_OK)status=pn_w_text(font,frame,label,PN_UI_MARGIN+lead,y+56,label_room,PN_ALIGN_LEFT);
    if(status==PN_OK && value && *value){status=pn_font_size(font,30);if(status==PN_OK)status=pn_w_text(font,frame,value,fw-PN_UI_MARGIN-tail-value_width,y+56,value_width,PN_ALIGN_RIGHT);}
    if(status==PN_OK && (flags&PN_ROW_CHEVRON))pn_w_icon(frame,PN_ICON_CHEVRON,fw-PN_UI_MARGIN-30,y+30,30,PN_UI_INK);
    if(status==PN_OK && (flags&(PN_ROW_ON|PN_ROW_OFF)))pn_w_toggle(frame,fw-PN_UI_MARGIN-64,y+26,(flags&PN_ROW_ON)!=0);
    pn_frame_rect(frame,PN_UI_MARGIN,y+PN_W_ROW_H-2,fw-2*PN_UI_MARGIN,1,PN_UI_SELECT);
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
pn_status_t pn_w_row(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,bool chevron,int y){
    return pn_w_row_icon(font,frame,label,value,-1,chevron?PN_ROW_CHEVRON:0u,y);
}
void pn_w_icon_search(pn_frame_t *frame,int x,int y,int size){pn_w_icon(frame,PN_ICON_SEARCH,x,y,size,PN_UI_INK);}
void pn_w_icon_grid(pn_frame_t *frame,int x,int y,int size){pn_w_icon(frame,PN_ICON_GRID,x,y,size,PN_UI_INK);}
void pn_w_icon_list(pn_frame_t *frame,int x,int y,int size){pn_w_icon(frame,PN_ICON_LIST,x,y,size,PN_UI_INK);}
/* 分组标题：柔和次要灰阶、加粗，置于卡片上方。/ Group title: calm muted gray and bold, above a card. */
#include "pn_font_zbank.h"
#include "pn_theme_marks.inc"
static const pn_font_zbank_t mark_bank={
    pn_theme_marks_zbytes,pn_theme_marks_zoffsets,
    sizeof(pn_theme_marks_zoffsets)/sizeof(uint32_t)-1,32768,PN_THEME_MARKS_BYTES
};

/// 按控件位置直接读取四位灰阶，不分配帧缓存。/ Read packed artwork without allocating a surface.
static void stamp(pn_frame_t *f,size_t offset,int x,int y,int width,int height,bool mirror,int tint){
    uint8_t line[72];
    size_t stride=(size_t)width/2,n;
    if(stride>sizeof line)return;
    for(int j=0;j<height;j++){
        if(pn_font_zbank_read(&mark_bank,offset+j*stride,line,stride,&n)!=PN_OK || n!=stride)return;
        for(int i=0;i<width;i++){
            int u=mirror?width-1-i:i;
            unsigned b=line[u/2],g=u&1?b&15:b>>4;
            if(g<15)pn_frame_pixel(f,x+i,y+j,g+(15-g)*tint/15);
        }
    }
}

void pn_w_settings_glyph(pn_frame_t *f,pn_icon_t icon,int x,int y){
    static const uint16_t glyphs[][6]={
        {paper_0,paper_1,paper_2,paper_3,paper_4,paper_5},
        {exlibris_0,exlibris_1,exlibris_2,exlibris_3,exlibris_4,exlibris_5},
        {ram_0,ram_1,ram_2,ram_3,ram_4,ram_5}
    };
    int k=icon==PN_ICON_TYPESET?0:icon==PN_ICON_FONT?1:icon==PN_ICON_REFRESH?2:
          icon==PN_ICON_WIFI?3:icon==PN_ICON_SETTINGS?4:icon==PN_ICON_INFO?5:-1;
    if(k<0 || theme==PN_THEME_DEFAULT)pn_w_icon(f,icon,x+6,y+6,44,0);
    else stamp(f,glyphs[theme-1][k],x,y,56,56,false,0);
}

pn_status_t pn_w_root_title(pn_font_t *font,pn_frame_t *frame,const char *title){
    if(!font || !frame || !title)return PN_INVALID;
    int original=font->pixels;pn_status_t s=pn_font_size(font,42);
    if(theme==PN_THEME_BOOK || theme==PN_THEME_SHEEP){
        bool shelf=strcmp(title,"书库")==0,transfer=strcmp(title,"传书")==0;
        if(theme==PN_THEME_BOOK){
            if(shelf || transfer){
                int width=shelf?144:134;
                stamp(frame,shelf?stack:books,38,59,width,shelf?76:78,false,0);
                stamp(frame,shelf?stack:books,646-width,59,width,shelf?76:78,true,0);
            }else{
                stamp(frame,globe,54,50,108,92,false,0);
                stamp(frame,quill,530,50,100,92,false,0);
            }
            for(int i=0;i<2;i++)pn_frame_rect(frame,32,140+4*i,620,1,1);
            pn_frame_rect(frame,328,140,28,5,15);
            pn_w_theme_mark(frame,342,142,16);
        }else{
            stamp(frame,blossom,32,46,104,100,false,0);
            stamp(frame,blossom,548,46,104,100,true,0);
        }
        pn_w_theme_box(frame,222,62,240,68,0,false);
        if(theme==PN_THEME_SHEEP){
            pn_w_theme_mark(frame,222,96,28);
            pn_w_theme_mark(frame,462,96,28);
        }
        if(s==PN_OK)s=pn_w_text_ex(font,frame,title,236,111,212,PN_ALIGN_CENTER,0,true);
    }else{
        if(s==PN_OK)s=pn_w_text_ex(font,frame,title,PN_UI_MARGIN,124,400,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(theme==PN_THEME_PLAIN)pn_w_round_fill(frame,32,136,68,4,2,0);
    }
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
pn_status_t pn_w_group_in(pn_font_t *font,pn_frame_t *frame,const char *title,int x,int width,int baseline){
    if(!font || !font->impl || !frame || !title || width<=14)return PN_INVALID;
    // L2 节标题：左侧 4×20px 圆角墨黑竖条 + 10px 间距 + 23px 深灰加粗标题，建立清晰阅读锚点。
    // L2 section header: 4x20 px rounded ink vertical accent bar + 10 px gap + 23 px charcoal bold title.
    int inset=14;
    if(theme==PN_THEME_DEFAULT)pn_w_round_fill(frame,x,baseline-19,4,20,2,PN_UI_INK);
    else if(theme==PN_THEME_PLAIN)inset=0;
    else if(width>=80){pn_w_theme_mark(frame,x+14,baseline-9,28);inset=38;}
    int original=font->pixels;pn_status_t status=pn_font_size(font,23);
    if(status==PN_OK)status=pn_w_text_ex(font,frame,title,x+inset,baseline,width-inset,PN_ALIGN_LEFT,PN_UI_MUTED,true);
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
pn_status_t pn_w_group(pn_font_t *font,pn_frame_t *frame,const char *title,int baseline){
    return frame?pn_w_group_in(font,frame,title,PN_UI_MARGIN,frame->width-2*PN_UI_MARGIN,baseline):PN_INVALID;
}
void pn_w_glass(pn_frame_t *frame,int x,int y,int width,int height,int radius){
    if(!frame || width<=0 || height<=0)return;
    // 拟玻璃：下沿一道静态浅灰“影”（一级灰差）＋雾面＋细描边，不做模糊。/ Faux glass: a static one-step gray shade under the bottom edge, a fog surface and a hairline, no blur.
    pn_w_round_fill(frame,x+2,y+4,width-4,height,radius,PN_UI_SELECT);
    pn_w_round_fill(frame,x,y,width,height,radius,PN_UI_SURFACE);
    pn_w_round_stroke(frame,x,y,width,height,radius,2.0f,PN_UI_STROKE);
}
void pn_w_card_rect(pn_frame_t *frame,int x,int y,int w,int h){
    if(!frame || w<=0 || h<=0)return;
    if(theme!=PN_THEME_DEFAULT){
        pn_w_theme_box(frame,x,y,w,h,theme==PN_THEME_PLAIN?9:4,false);
        return;
    }
    pn_w_round_fill(frame,x+2,y+2,w-4,h,18,PN_UI_SELECT);
    pn_w_round_fill(frame,x,y,w,h,18,PN_UI_PAPER);
    pn_w_round_stroke(frame,x,y,w,h,18,1.5f,9);
}
void pn_w_card(pn_frame_t *frame,int y,int rows){
    if(!frame || rows<=0)return;
    pn_w_card_rect(frame,PN_UI_MARGIN,y,frame->width-2*PN_UI_MARGIN,rows*PN_W_CARD_ROW_H);
}
pn_status_t pn_w_card_row_rect(pn_font_t *font,pn_frame_t *frame,const char *label,const char *subtitle,const char *value,int icon,unsigned flags,int x,int y,int w,int row_h,bool last){
    if(!font || !font->impl || !frame || !label || w<=0 || row_h<=0)return PN_INVALID;
    int original=font->pixels,text_x=x+(icon>=0?80:24);
    int icon_top=y+(row_h-48)/2;
    // 柔和浅雾圆角图标底块，去除双重黑框压迫感。/ Soft fog rounded icon badge without harsh double dark outlines.
    if(icon>=0){
        if(theme==PN_THEME_DEFAULT){
            pn_w_round_fill(frame,x+18,icon_top,48,48,14,PN_UI_SURFACE);
            pn_w_icon(frame,(pn_icon_t)icon,x+28,icon_top+10,28,PN_UI_INK);
        }else pn_w_icon(frame,(pn_icon_t)icon,x+23,icon_top+5,38,PN_UI_INK);
    }
    int tail=(flags&PN_ROW_CHEVRON)?44:(flags&(PN_ROW_ON|PN_ROW_OFF))?92:16,value_width=0;
    bool badge=(flags&PN_ROW_BADGE)!=0;
    pn_status_t status=PN_OK;
    if(value && *value){
        status=pn_font_size(font,badge?20:24);
        if(status==PN_OK)status=pn_w_text_width(font,value,&value_width);
        if(badge)value_width+=20;
        if(badge && value_width>w/3)value_width=w/3;
    }
    int room=x+w-tail-text_x-(value_width?value_width+16:0);
    int mid_y=y+row_h/2;
    if(status==PN_OK)status=pn_font_size(font,PN_W_ROOT_LABEL_PX);
    if(status==PN_OK)status=pn_w_text_ex(font,frame,label,text_x,(subtitle && *subtitle)?(mid_y-6):(mid_y+10),room,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(status==PN_OK && subtitle && *subtitle){status=pn_font_size(font,PN_W_ROOT_NOTE_PX);if(status==PN_OK)status=pn_w_text_ex(font,frame,subtitle,text_x,mid_y+26,room,PN_ALIGN_LEFT,5,false);}
    if(status==PN_OK && value && *value){
        int vx=x+w-tail-value_width;
        if(badge)pn_w_round_fill(frame,vx,mid_y-18,value_width,36,10,PN_UI_INK);
        status=pn_font_size(font,badge?20:24);
        if(status==PN_OK)status=pn_w_text_ex(font,frame,value,vx+(badge?6:0),mid_y+8,value_width-(badge?12:0),
            badge?PN_ALIGN_CENTER:PN_ALIGN_RIGHT,badge?PN_UI_PAPER:4,badge);
    }
    if(flags&PN_ROW_CHEVRON)pn_w_icon(frame,PN_ICON_CHEVRON,x+w-18-24,mid_y-12,24,6);
    if(flags&(PN_ROW_ON|PN_ROW_OFF))pn_w_toggle(frame,x+w-16-64,mid_y-18,(flags&PN_ROW_ON)!=0);
    if(!last)pn_frame_rect(frame,text_x,y+row_h-1,x+w-24-text_x,1,PN_UI_SELECT);
    pn_status_t restored=pn_font_size(font,original);return status==PN_OK?restored:status;
}
pn_status_t pn_w_card_row(pn_font_t *font,pn_frame_t *frame,const char *label,const char *subtitle,const char *value,int icon,unsigned flags,int y,bool last){
    if(!frame)return PN_INVALID;
    return pn_w_card_row_rect(font,frame,label,subtitle,value,icon,flags,PN_UI_MARGIN,y,frame->width-2*PN_UI_MARGIN,PN_W_CARD_ROW_H,last);
}

/* 四栏绘制与命中共用像素契约。/ Four tabs share a drawing and hit-testing pixel contract. */
pn_status_t pn_w_navigation(pn_font_t *font,pn_frame_t *frame,pn_navigation_t active){
    static const pn_icon_t icons[]={PN_ICON_HOME,PN_ICON_SHELF,PN_ICON_TRANSFER,PN_ICON_SETTINGS};
    if(!font || !font->impl || !frame || !frame->pixels || active<PN_NAV_HOME || active>PN_NAV_SETTINGS)return PN_INVALID;
    // 轻量柔和卡片风格纯图标底栏（横竖屏统一极简无文字）：细浅灰顶线，选中项为浅雾圆角胶囊配纯黑图标，未选中为柔和中灰图标。
    // Lightweight soft-card icon-only bottom bar (unified across portrait and landscape): fine top rule, fog rounded pill with ink icon for active tab, muted icons for inactive tabs.
    int fw=frame->width,ny=pn_w_nav_y(),nh=pn_w_nav_h();
    pn_frame_rect(frame,0,ny,fw,nh,PN_UI_PAPER);
    pn_frame_rect(frame,0,ny,fw,1,PN_UI_RULE);
    bool land=pn_ui_landscape();
    static const uint16_t nav[][4]={
        {paper_nav0,paper_nav1,paper_nav2,paper_nav3},
        {exlibris_nav0,exlibris_nav1,exlibris_nav2,exlibris_nav3},
        {ram_nav0,ram_nav1,ram_nav2,ram_nav3}
    };
    int pill_w=land?132:116,pill_h=land?56:72,pill_r=land?18:22;
    int icon_sz=land?36:42;
    int pill_y=ny+(nh-pill_h)/2,icon_y=ny+(nh-icon_sz)/2;
    for(unsigned i=0;i<4;i++){
        int cx=(int)((unsigned)fw*(2*i+1)/8);
        bool on=i==(unsigned)active;
        if(on){
            pn_w_round_fill(frame,cx-pill_w/2,pill_y,pill_w,pill_h,pill_r,PN_UI_SURFACE);
            pn_w_round_stroke(frame,cx-pill_w/2,pill_y,pill_w,pill_h,pill_r,1.5f,PN_UI_STROKE);
        }
        if(theme==PN_THEME_DEFAULT)pn_w_icon(frame,icons[i],cx-icon_sz/2,icon_y,icon_sz,on?PN_UI_INK:4);
        else stamp(frame,nav[theme-1][i],cx-23,ny+(nh-38)/2,46,38,false,on?0:4);
    }
    return PN_OK;
}
int pn_w_navigation_hit(int x,int y){return pn_w_tabbar_hit(4,pn_w_nav_y(),pn_w_nav_h(),x,y);}

enum { SIDE_X=32, SIDE_BACK_Y=60, SIDE_Y=146, SIDE_W=220, SIDE_H=62, SIDE_PITCH=76 };

pn_status_t pn_w_sidebar(pn_font_t *font,pn_frame_t *f,const char *back,const char *const *labels,unsigned count,unsigned active,unsigned disabled){
    int original=font->pixels;
    pn_status_t s=pn_font_size(font,26);
    pn_frame_rect(f,272,60,1,584,PN_UI_RULE);
    pn_frame_rect(f,SIDE_X,129,SIDE_W,1,PN_UI_RULE);
    if(s==PN_OK)s=pn_w_button(font,f,back,SIDE_X,SIDE_BACK_Y,SIDE_W,SIDE_H,0);
    for(unsigned i=0;i<count && s==PN_OK;i++)
        s=pn_w_button(font,f,labels[i],SIDE_X,SIDE_Y+(int)i*SIDE_PITCH,SIDE_W,SIDE_H,
                      disabled&(1u<<i)?PN_W_DISABLED:i==active?PN_W_SELECTED:0);
    pn_status_t restored=pn_font_size(font,original);
    return s==PN_OK?restored:s;
}
int pn_w_sidebar_hit(unsigned count,unsigned disabled,int x,int y){
    if(x<SIDE_X || x>=SIDE_X+SIDE_W)return -1;
    if(y>=SIDE_BACK_Y && y<SIDE_BACK_Y+SIDE_H)return PN_W_SIDE_BACK;
    if(y<SIDE_Y)return -1;
    int rel=y-SIDE_Y,slot=rel/SIDE_PITCH;
    return (unsigned)slot<count && rel%SIDE_PITCH<SIDE_H && !(disabled&(1u<<slot))?slot:-1;
}
pn_status_t pn_w_settings_group(pn_font_t *font,pn_frame_t *f,const char *title,const char *const *labels,unsigned count,unsigned active,unsigned disabled){
    if(!pn_ui_landscape()){
        pn_status_t s=pn_w_header(font,f,"< 设置",title,NULL);
        return s==PN_OK?pn_w_tabs_ex(font,f,labels,count,active,disabled,PN_W_TABS_Y,PN_W_TABS_H):s;
    }
    int original=font->pixels;
    pn_status_t s=pn_w_status(font,f);
    if(s==PN_OK)s=pn_w_sidebar(font,f,"返回设置",labels,count,active,disabled);
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_text_ex(font,f,labels[active],PN_W_SETTINGS_X,109,PN_W_SETTINGS_W,PN_ALIGN_LEFT,PN_UI_INK,true);
    pn_status_t restored=pn_font_size(font,original);
    return s==PN_OK?restored:s;
}
int pn_w_settings_group_hit(unsigned count,unsigned disabled,int x,int y){
    return pn_ui_landscape()?pn_w_sidebar_hit(count,disabled,x,y):pn_w_tabs_hit_ex(count,disabled,PN_W_TABS_Y,PN_W_TABS_H,x,y);
}

pn_status_t pn_w_reset_header(pn_font_t *font,pn_frame_t *f,const char *back,const char *title,const char *reset){
    if(!font || !font->impl || !f->pixels || !title)return PN_INVALID;
    if(f->width==1216)return landscape_header(font,f,back,title,reset,0);
    int original=font->pixels;
    pn_status_t status=pn_w_header(font,f,back,title,NULL);
    if(status==PN_OK && reset){
        status=pn_font_size(font,24);
        if(status==PN_OK)status=pn_w_button(font,f,reset,500,60,152,56,0);
    }
    pn_status_t restored=pn_font_size(font,original);
    return status==PN_OK?restored:status;
}
