/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_reading_rails.h"
#include <stdio.h>
#include <string.h>

static void slot_text(char *buf,size_t cap,uint8_t slot_kind,const pn_reader_bar_info_t *info,const pn_w_status_snapshot_t *st){
    buf[0]=0;
    switch(slot_kind){
        case PN_SBAR_SLOT_TIME:snprintf(buf,cap,"%s",*st->clock?st->clock:"--:--");break;
        case PN_SBAR_SLOT_CHAPTER:snprintf(buf,cap,"%s",(info->chapter && *info->chapter)?info->chapter:(info->book && *info->book)?info->book:"");break;
        case PN_SBAR_SLOT_BOOK:snprintf(buf,cap,"%s",(info->book && *info->book)?info->book:"");break;
        case PN_SBAR_SLOT_PROGRESS:if(info->book_basis>=0 && info->book_basis<=10000)snprintf(buf,cap,"书%d%%",info->book_basis/100);break;
        case PN_SBAR_SLOT_CHAPTER_PERCENT:if(info->chapter_basis>=0)snprintf(buf,cap,"章%d%%",info->chapter_basis/100);break;
        case PN_SBAR_SLOT_CHAPTER_PAGES:
            if(info->chapter_page && info->chapter_pages)snprintf(buf,cap,"%u/%u",info->chapter_page,info->chapter_pages);
            else snprintf(buf,cap,"…");
            break;
        case PN_SBAR_SLOT_SECTION:if(info->section && *info->section)snprintf(buf,cap,"%s",info->section);break;
        default:break;
    }
}
static pn_status_t horizontal_value(pn_font_t *font,pn_frame_t *frame,const char *text,int x,int baseline,int w,pn_align_t align){
    int width=0,original=font->pixels;
    pn_status_t status=pn_w_text_width(font,text,&width);
    if(status!=PN_OK)return status;
    // 窄槽缩小整个数值，避免显示有歧义的截断百分比或页码。/ Fit the whole value in narrow slots so percentages and page numbers stay unambiguous.
    if(width>=w){
        int pixels=original*(w-1)/width;
        if(pixels<(int)PN_SBAR_FONT_MIN)return PN_OK;
        status=pn_font_size(font,pixels);
        if(status==PN_OK)status=pn_w_text_width(font,text,&width);
    }
    if(status==PN_OK && width<w)status=pn_w_text_ex(font,frame,text,x,baseline,w,align,PN_UI_MUTED,false);
    pn_status_t restored=pn_font_size(font,original);
    return status==PN_OK?restored:status;
}
static pn_status_t horizontal_slot(pn_font_t *ui,pn_frame_t *frame,uint8_t kind,
    const pn_reader_bar_info_t *info,const pn_w_status_snapshot_t *st,int x,int w,int baseline,int y,int h,pn_align_t align){
    if(kind==PN_SBAR_SLOT_NONE || w<=4)return PN_OK;
    // 4bpp 子视图裁掉字形侧承和加深像素，保持文字与相邻槽分离。/ The packed subview clips glyph overhang and darkening at the slot boundary.
    pn_frame_t cell={frame->pixels+(size_t)y*frame->stride+x/2,w,h,frame->stride};
    baseline-=y;
    if(kind==PN_SBAR_SLOT_BATTERY){
        int bw=32,bh=18,by=(h-bh)/2;
        if(w<bw)return PN_OK;
        int bx=align==PN_ALIGN_RIGHT?w-bw:align==PN_ALIGN_CENTER?(w-bw)/2:0;
        pn_w_battery_status(&cell,bx,by,bw,bh,st->battery,st->charging,PN_UI_MUTED);
        if(w<bw+44 || align==PN_ALIGN_CENTER)return PN_OK;
        char pct[12];
        if(st->battery>=0)snprintf(pct,sizeof pct,"%d%%",st->battery);
        else snprintf(pct,sizeof pct,"--%%");
        return horizontal_value(ui,&cell,pct,align==PN_ALIGN_RIGHT?0:bw+6,baseline,w-bw-6,align);
    }
    // 标题直接用来源字符串，由现有文本组件按像素省略。/ Send titles directly to the existing pixel-based elision.
    char buf[96];
    const char *text=buf;
    if(kind==PN_SBAR_SLOT_BOOK)text=info->book;
    else if(kind==PN_SBAR_SLOT_CHAPTER)text=info->chapter && *info->chapter?info->chapter:info->book;
    else{
        slot_text(buf,sizeof buf,kind,info,st);
        return *buf?horizontal_value(ui,&cell,buf,0,baseline,w,align):PN_OK;
    }
    if(!text || !*text)return PN_OK;
    return pn_w_text_ex(ui,&cell,text,0,baseline,w,align,PN_UI_MUTED,false);
}
static void slot_bounds(const uint8_t *slots,int *sx,int *sw){
    // 5格宽：相邻槽位为空时，中间章节/书名槽自动向两侧扩展，左右槽也可向内侧空槽扩展，避免不必要截断。
    // 5-slot spans: adjacent empty slots let middle/edge text expand cleanly without unnecessary truncation.
    static const int x[5]={24,134,234,450,540},w[5]={104,96,216,86,120};
    memcpy(sx,x,sizeof x);memcpy(sw,w,sizeof w);
    if(slots[0]!=PN_SBAR_SLOT_NONE && slots[1]==PN_SBAR_SLOT_NONE && slots[2]==PN_SBAR_SLOT_NONE){sw[0]=360;}
    else if(slots[0]!=PN_SBAR_SLOT_NONE && slots[1]==PN_SBAR_SLOT_NONE){sw[0]=200;}
    if(slots[1]==PN_SBAR_SLOT_NONE && slots[3]==PN_SBAR_SLOT_NONE){sx[2]=140;sw[2]=392;}
    else if(slots[1]==PN_SBAR_SLOT_NONE){sx[2]=140;sw[2]=304;}
    else if(slots[3]==PN_SBAR_SLOT_NONE){sw[2]=304;}
}
static const pn_align_t aligns[5]={PN_ALIGN_LEFT,PN_ALIGN_LEFT,PN_ALIGN_CENTER,PN_ALIGN_RIGHT,PN_ALIGN_RIGHT};
// 将旧栏宽坐标映射到新留白内区，按半字节对齐子视图。/ Map legacy coordinates into the new inset span on packed-byte boundaries.
static int row_x(int width,int x){
    return ((x-PN_SBAR_SIDE_BASE)*width/(PN_UI_WIDTH-2*PN_SBAR_SIDE_BASE))&~1;
}
static pn_status_t horizontal_row(pn_font_t *ui,pn_frame_t *frame,const uint8_t *slots,const pn_reader_bar_info_t *info,
    const pn_w_status_snapshot_t *st,int baseline,int y,int h){
    int sx[5],sw[5];slot_bounds(slots,sx,sw);
    // 左槽和中槽同时使用空白第二槽时，各取一半借位。/ Share the empty second slot when both adjacent cells borrow it.
    if(slots[0] && !slots[1] && slots[2]){
        sw[2]-=182-sx[2];sx[2]=182;sw[0]=174-sx[0];
    }
    pn_status_t s=PN_OK;
    for(unsigned i=0;i<5 && s==PN_OK;i++){
        int x=row_x(frame->width,sx[i]),end=row_x(frame->width,sx[i]+sw[i]);
        s=horizontal_slot(ui,frame,slots[i],info,st,x,end-x,baseline,y,h,aligns[i]);
    }
    return s;
}

pn_status_t pn_sbar_horizontal(pn_font_t *font,pn_frame_t *frame,const pn_status_bar_prefs_t *cfg,
    const pn_reader_bar_info_t *info,const pn_w_status_snapshot_t *st){
    if(!font || !font->impl || !frame || !frame->pixels || frame->width!=PN_UI_WIDTH || frame->height!=PN_UI_HEIGHT ||
       !info || !st || pn_status_bar_prefs_validate(cfg)!=PN_OK)return PN_INVALID;
    if(cfg->position==PN_SBAR_POS_OFF)return PN_OK;
    int fpx=cfg->font_px,h=pn_status_bar_text_height(fpx),original=font->pixels;
    int track=cfg->progress_bar==PN_SBAR_PROG_OFF?0:6;
    bool draft=info->draft_hint && *info->draft_hint;
    pn_status_t s=pn_font_size(font,fpx);
    for(int bottom=0;bottom<=1 && s==PN_OK;bottom++){
        if(cfg->position==(bottom?PN_SBAR_POS_TOP:PN_SBAR_POS_BOTTOM))continue;
        int left=PN_SBAR_SIDE_BASE+(bottom?cfg->bottom_left_px:cfg->top_left_px);
        int right=PN_SBAR_SIDE_BASE+(bottom?cfg->bottom_right_px:cfg->top_right_px);
        pn_frame_t band={frame->pixels+left/2,frame->width-left-right,frame->height,frame->stride};
        int track_h=!bottom && cfg->position==PN_SBAR_POS_DUAL?0:track;
        int margin=pn_status_bar_edge_margin(cfg,bottom);
        int y=bottom?PN_UI_HEIGHT-margin-h:margin+track_h;
        int baseline=y+h-(h-fpx)/2-2;
        const uint8_t *slots=bottom && cfg->position==PN_SBAR_POS_DUAL?cfg->bottom_slots:cfg->slots;
        if(track_h && !draft){
            int basis=cfg->progress_bar==PN_SBAR_PROG_CHAPTER?info->chapter_basis:info->book_basis;
            int ty=y-track_h+1;
            pn_frame_rect(&band,0,ty,band.width,2,12);
            if(basis>=0 && basis<=10000)pn_frame_rect(&band,0,ty,band.width*basis/10000,3,PN_UI_INK);
        }
        if(draft && (bottom || cfg->position==PN_SBAR_POS_TOP)){
            int hint=row_x(band.width,456);
            s=pn_w_text_ex(font,&band,info->draft_hint,0,baseline,row_x(band.width,444),PN_ALIGN_LEFT,PN_UI_INK,false);
            if(s==PN_OK)s=pn_w_text_ex(font,&band,"点击返回设置",hint,baseline,band.width-hint,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
        }else if(bottom && info->show_return){
            s=pn_w_text_ex(font,&band,"< 返回跳转前位置",0,baseline,row_x(band.width,424),PN_ALIGN_LEFT,PN_UI_INK,true);
            uint8_t kind=slots[4]?slots[4]:cfg->position==PN_SBAR_POS_DUAL?PN_SBAR_SLOT_PROGRESS:PN_SBAR_SLOT_BATTERY;
            int x=row_x(band.width,480);
            if(s==PN_OK)s=horizontal_slot(font,&band,kind,info,st,x,band.width-x,baseline,y,h,PN_ALIGN_RIGHT);
        }else s=horizontal_row(font,&band,slots,info,st,baseline,y,h);
    }
    pn_status_t restored=pn_font_size(font,original);
    return s==PN_OK?restored:s;
}

pn_reading_rails_t pn_reading_rails(const pn_style_t *s,pn_status_bar_prefs_t cfg){
    pn_reading_rails_t r={0};
    if(!s->vertical || s->hide_bars)return r;
    if(!cfg.enabled)cfg=pn_status_bar_prefs_default();
    if(cfg.position==PN_SBAR_POS_OFF)return r;
    bool left=cfg.position!=PN_SBAR_POS_TOP,right=cfg.position!=PN_SBAR_POS_BOTTOM;
    int text=pn_status_bar_text_height(cfg.font_px),track=cfg.progress_bar==PN_SBAR_PROG_OFF?0:6;
    r.left_w=left?text+track:0;r.right_w=right?text+(left?0:track):0;
    int left_base=left?(r.left_w+5)&~1:0,right_base=right?(r.right_w+5)&~1:0;
    int available=pn_style_body_width(s)-left_base-right_base-128;
    int left_gap=left?cfg.bottom_margin_px:0,right_gap=right?cfg.margin_px:0;
    // 等距配置沿用原限幅和取整，保持旧档的侧栏位置。/ Apply the legacy cap and rounding to equal margins to preserve older rail positions.
    if(left_gap==right_gap || !left || !right){
        int gap=(pn_style_body_width(s)-r.left_w-r.right_w-128)/(left+right)-5;
        if(left_gap>gap)left_gap=gap;
        if(right_gap>gap)right_gap=gap;
    }else if(left_gap+right_gap>available){
        // 空间不足时按比例缩小请求间距。/ Scale the requested gaps proportionally when space is tight.
        int total=left_gap+right_gap;
        left_gap=(left_gap*available/total)&~1;
        right_gap=(right_gap*available/total)&~1;
    }
    r.left=left?(left_gap+r.left_w+5)&~1:0;
    r.right=right?(right_gap+r.right_w+5)&~1:0;
    r.left_x=pn_style_margin_left(s)+left_gap;
    r.right_x=PN_UI_WIDTH-pn_style_margin_right(s)-right_gap-r.right_w;
    return r;
}
static pn_status_t upright_label(pn_font_t *font,pn_frame_t *f,const char *text,int x,int y,int width,int length,pn_align_t align){
    if(!text || !*text)return PN_OK;
    int pitch=font->pixels+2,limit=length/pitch,count=0;const char *p=text;
    while(*p && count<limit){p++;while(((unsigned char)*p&0xc0)==0x80)p++;count++;}
    y+=align==PN_ALIGN_CENTER?(length-count*pitch)/2:align==PN_ALIGN_RIGHT?length-count*pitch:0;
    for(int i=0;i<count;i++){
        size_t n=1;while(n<4 && ((unsigned char)text[n]&0xc0)==0x80)n++;
        char cp[5]={0};memcpy(cp,text,n);text+=n;
        pn_status_t st=pn_w_text_ex(font,f,(i+1==count && *text)?"…":cp,x,y+font->pixels,width,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        if(st!=PN_OK)return st;
        y+=pitch;
    }
    return PN_OK;
}
// 数值和电池图标共用一行字模，整体顺时针转入槽位。/ Rotate the complete value and optional battery icon clockwise as one line.
static pn_status_t rail_value(pn_pool_t *pool,pn_font_t *font,pn_frame_t *f,const char *text,int x,int y,int width,int length,pn_align_t align,bool battery,const pn_w_status_snapshot_t *st){
    if(!*text || length<=0 || width<=0)return PN_OK;
    int measured=0;
    pn_status_t result=pn_w_text_width(font,text,&measured);
    if(result!=PN_OK)return result;
    const int icon_w=28,icon_h=16,gap=4;
    int run=measured+2+(battery?gap+icon_w:0);
    pn_frame_t mask={.width=run,.height=width,.stride=(size_t)(run+1)/2};
    mask.pixels=pn_alloc_tagged(pool,PN_MEM_LAYOUT,mask.stride*width);
    if(!mask.pixels)return PN_NO_MEMORY;
    pn_frame_clear(&mask,15);
    int baseline=width/2+font->pixels*3/8;
    result=pn_w_text_ex(font,&mask,text,1,baseline,0,PN_ALIGN_LEFT,PN_UI_INK,false);
    if(result==PN_OK){
        if(battery)pn_w_battery_status(&mask,run-icon_w,(width-icon_h)/2,icon_w,icon_h,st->battery,st->charging,PN_UI_INK);
        // 极长页码只在超出本槽时等比缩小；按字模覆盖率保留纸面。/ Fit oversized page counts to their slot and composite glyph coverage over the paper.
        int span=run<length?run:length;
        int thick=(width*span+run/2)/run;
        if(thick<1)thick=1;
        x+=(width-thick)/2;
        if(align==PN_ALIGN_CENTER)y+=(length-span)/2;
        if(align==PN_ALIGN_RIGHT)y+=length-span;
        for(int v=0;v<thick;v++){
            int row=thick==width?v:((2*v+1)*width)/(2*thick);
            int dx=x+thick-1-v;
            for(int u=0;u<span;u++){
                int col=span==run?u:((2*u+1)*run)/(2*span);
                int shade=pn_frame_get(&mask,col,row);
                if(shade==15)continue;
                int paper=pn_frame_get(f,dx,y+u);
                pn_frame_pixel(f,dx,y+u,(paper*shade+PN_UI_MUTED*(15-shade)+7)/15);
            }
        }
    }
    pn_free(mask.pixels);
    return result;
}
static pn_status_t paint_rail(pn_pool_t *pool,pn_font_t *font,pn_frame_t *f,const uint8_t *slots,const pn_reader_bar_info_t *info,const pn_w_status_snapshot_t *status,int x,int y,int width,int len,bool left,int progress,bool track){
    int h=pn_status_bar_text_height(font->pixels),tx=x+(left?0:width-h),sx[5],sw[5];
    slot_bounds(slots,sx,sw);pn_status_t result=PN_OK;
    for(int i=0;i<5 && result==PN_OK;i++){
        int at=sx[i]*len/684,w=(sx[i]+sw[i])*len/684-at;
        if(slots[i]==PN_SBAR_SLOT_BOOK || slots[i]==PN_SBAR_SLOT_CHAPTER){
            const char *label=slots[i]==PN_SBAR_SLOT_CHAPTER && info->chapter && *info->chapter?info->chapter:info->book;
            result=upright_label(font,f,label,tx,y+at,h,w,aligns[i]);
        }else if(slots[i]!=PN_SBAR_SLOT_NONE){
            char text[96];bool battery=slots[i]==PN_SBAR_SLOT_BATTERY;
            slot_text(text,sizeof text,slots[i],info,status);
            if(battery){if(status->battery>=0)snprintf(text,sizeof text,"%d%%",status->battery);else strcpy(text,"--%");}
            result=rail_value(pool,font,f,text,tx,y+at,h,w,aligns[i],battery,status);
        }
    }
    if(result==PN_OK && track){
        int px=left?x+width-4:x+1,at=24*len/684,size=len-2*at;
        pn_frame_rect(f,px,y+at,2,size,12);
        if(progress>=0 && progress<=10000)pn_frame_rect(f,px,y+at,3,size*progress/10000,PN_UI_INK);
    }
    return result;
}
pn_status_t pn_reading_rails_draw(pn_pool_t *pool,pn_font_t *font,pn_font_t *fallback,pn_frame_t *f,const pn_style_t *s,pn_status_bar_prefs_t cfg,const pn_reader_bar_info_t *info,const pn_w_status_snapshot_t *st,const pn_paper_t *paper,bool restore){
    if(!cfg.enabled)cfg=pn_status_bar_prefs_default();
    pn_reading_rails_t r=pn_reading_rails(s,cfg);if(!r.left_w && !r.right_w)return PN_OK;
    int top=pn_style_body_top(s),len=pn_style_body_height(s),orig=font->pixels;
    pn_status_t result=pn_font_size(font,cfg.font_px);pn_w_set_fallback(fallback);
    int progress=cfg.progress_bar==PN_SBAR_PROG_CHAPTER?info->chapter_basis:info->book_basis;
    for(int side=0;side<2 && result==PN_OK;side++){
        bool left=side==0;int x=left?r.left_x:r.right_x,w=left?r.left_w:r.right_w;
        if(!w)continue;
        if(restore)result=pn_paper_clip_style(paper,s,f,x,top,w,len);
        const uint8_t *slots=left && cfg.position==PN_SBAR_POS_DUAL?cfg.bottom_slots:cfg.slots;
        bool track=cfg.progress_bar!=PN_SBAR_PROG_OFF && (left || !r.left_w);
        if(result==PN_OK)result=paint_rail(pool,font,f,slots,info,st,x,top,w,len,left,progress,track);
    }
    pn_w_set_fallback(NULL);pn_status_t reset=pn_font_size(font,orig);return result==PN_OK?reset:result;
}
