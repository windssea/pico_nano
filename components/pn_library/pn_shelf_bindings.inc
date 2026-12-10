/* SPDX-License-Identifier: Apache-2.0
 * 书架原型原生像素与书目共享布局。 / Native prototype pixels and catalog-driven shelf placement. */
#include "pn_font_zbank.h"
extern const uint8_t pn_shelf_art_zbytes[],pn_shelf_heads_bytes[];
extern const uint32_t pn_shelf_art_zoffsets[];
enum { BINDING_ROWS=PN_SPINE_ROWS, ART_W=684, ART_H=778, ART_Y=264, PLATE_H=62, PLATE_HEAD=14, ART_STRIDE=ART_W/2 };
enum { ART_BYTES=(ART_H+BINDING_ROWS*PLATE_H)*ART_STRIDE, ART_BLOCK=32768 };
static const pn_font_zbank_t shelf_bank={
    pn_shelf_art_zbytes,pn_shelf_art_zoffsets,(ART_BYTES+ART_BLOCK-1)/ART_BLOCK,ART_BLOCK,ART_BYTES
};

// 绘制线程按原始行读取，失败时以纸白填满片段。/ The render owner reads original scanlines; fill a failed slice with paper white.
static void binding_read(int row,int byte_x,uint8_t *out,size_t bytes){
    size_t n=0;
    if(pn_font_zbank_read(&shelf_bank,(size_t)row*ART_STRIDE+byte_x,out,bytes,&n)!=PN_OK || n!=bytes)
        memset(out,0xff,bytes);
}

// 沿用封面盒滤波的采样边界和整数取整，每次至多累加64列。/ Preserve cover box sampling and rounding, accumulating at most 64 columns at a time.
static void binding_blit(pn_frame_t *frame,grid_box_t source,grid_box_t dest){
    if(dest.w<=0 || dest.h<=0)return;
    uint8_t line[ART_STRIDE];
    for(int dy=0;dy<dest.h;dy++){
        int y0=dy*source.h/dest.h,y1=(dy+1)*source.h/dest.h;
        if(y1<=y0)y1=y0+1;
        for(int left=0;left<dest.w;left+=64){
            int cols=dest.w-left<64?dest.w-left:64;
            unsigned sums[64]={0};
            for(int sy=y0;sy<y1;sy++){
                binding_read(source.y+sy,source.x/2,line,(size_t)source.w/2);
                for(int col=0;col<cols;col++){
                    int dx=left+col,x0=dx*source.w/dest.w,x1=(dx+1)*source.w/dest.w;
                    if(x1<=x0)x1=x0+1;
                    for(int sx=x0;sx<x1;sx++)sums[col]+=(line[sx/2]>>((sx&1)*4))&15u;
                }
            }
            for(int col=0;col<cols;col++){
                int dx=left+col,nx=(dx+1)*source.w/dest.w-dx*source.w/dest.w;
                unsigned n=(unsigned)(nx>0?nx:1)*(unsigned)(y1-y0);
                pn_frame_pixel(frame,dest.x+dx,dest.y+dy,(uint8_t)((sums[col]+n/2)/n));
            }
        }
    }
}

static unsigned binding_first(size_t count,unsigned row){
    unsigned first=row*PN_SPINES_PER_ROW;
    return first<count?first:(unsigned)count;
}

void pn_shelf_prepare_home_spines(pn_catalog_page_t *page){
    page->face_count=page->count?1:0;
    if(page->count){
        page->face_indices[0]=0;
        page->items[0].prefer_embedded=page->items[0].format==PN_BOOK_EPUB;
    }
}

void pn_shelf_prepare_spines(pn_catalog_page_t *page,const pn_recent_snapshot_t *recent,uint32_t seed){
    if(!page)return;
    for(size_t i=0;i<page->count && i<PN_CATALOG_PAGE_MAX;i++)page->items[i].prefer_embedded=false;
    page->face_count=0;
    if(page->per_page!=PN_CATALOG_PAGE_MAX || page->count>PN_CATALOG_PAGE_MAX)return;
    // 每次进入页面只选一次；最近记录从新到旧，按路径、格式和大小对应原书。/ Choose once per page; newest-first records match the exact path, format and source size.
    unsigned used=0;
    for(unsigned row=0;row<BINDING_ROWS;row++){
        unsigned first=binding_first(page->count,row),end=binding_first(page->count,row+1);
        if(first==end)break;
        seed=seed*1664525u+1013904223u;
        unsigned pick=first+(unsigned)(((uint64_t)seed*(end-first))>>32);
        bool found=false;
        for(size_t j=0;recent && j<recent->count && j<PN_RECENT_MAX && !found;j++){
            const pn_recent_item_t *r=&recent->items[j];
            for(unsigned i=first;i<end;i++){
                const pn_catalog_item_t *item=&page->items[i];
                if(item->format==r->format && item->size==r->source_size && !strcmp(item->path,r->path) &&
                   (!item->identified || !memcmp(&item->expected,&r->book,sizeof r->book))){
                    pick=i;found=true;break;
                }
            }
        }
        if(!found){
            unsigned choices[PN_SPINES_PER_ROW],n=0;
            for(unsigned i=first;i<end;i++)if(!(used&(1u<<(i-first))))choices[n++]=i;
            if(n)pick=choices[((uint64_t)seed*n)>>32];
        }
        page->items[pick].prefer_embedded=page->items[pick].format==PN_BOOK_EPUB;
        used|=1u<<(pick-first);
        page->face_indices[page->face_count++]=(uint8_t)pick;
    }
}


// 坐标标在 1176×1337 原型上，打包时等比采样到面板。/ Landmarks in the 1176×1337 prototype, sampled at panel resolution.
typedef struct {
    int start,end,foot,display; ///< 行范围、书底和原型正面书位置 / Tier band, foot and reference face-out index
    int cuts[11],top[10]; ///< 十本书的裁片边界和各自书顶 / Sprite seams and book heads
    unsigned dark; ///< 使用浅色书名的深色书脊 / Dark bindings using pale lettering
    grid_box_t print; ///< 可替换封面画幅 / Replaceable print on the front board
} tier_t;
static const tier_t tiers[BINDING_ROWS]={
    {0,474,400,3,{60,158,247,335,576,672,764,848,931,1026,1116},{63,61,50,79,63,51,63,62,57,62},
     (1u<<1)|(1u<<4)|(1u<<8),{350,89,215,304}},
    {474,903,831,6,{55,152,243,336,418,506,595,842,938,1022,1117},{500,507,500,506,512,502,518,502,510,502},
     (1u<<0)|(1u<<3)|(1u<<9),{610,531,218,291}},
    {903,1337,1252,4,{64,155,244,333,422,657,750,834,921,1012,1112},{928,930,925,923,941,925,932,930,927,928},
     (1u<<2)|(1u<<6)|(1u<<8),{436,953,210,289}}
};
static int native_y(int value){return (value*ART_H+668)/1337;}
static int native_x(int value){return 2*((value*ART_W+1176)/(2*1176));}
typedef struct {
    grid_box_t face,print,label; ///< 书脊触区、封面和题签 / Book hit area, front print and title panel
    int source_x,width,row; ///< 原型裁片、所占宽度与层 / Prototype slice, occupied width and tier
    int sine,cosine; ///< 绕下方支点的定点旋转，1024 表示 1 / Fixed-point rotation around the lower corner, one equals 1024
    bool front,light_ink; ///< 正面书和浅色字 / Front-facing book and light lettering
} binding_t;

// 和纸与花纸的题签是原型中的真实纸片，文字对准纸片而非整册的中心。/ Align text with the paper labels on washi and marbled bindings.
static const struct {unsigned row,source;grid_box_t area;} paper_labels[]={
    {0,2,{269,102,36,239}},{0,5,{699,121,53,186}},{0,9,{1049,109,36,239}},
    {1,4,{445,559,36,217}},{1,5,{534,595,51,153}},
    {2,1,{183,1019,49,148}},{2,5,{683,976,38,220}}
};
static grid_box_t print_area(grid_box_t area,int shift){
    return (grid_box_t){shift+native_x(area.x),ART_Y+native_y(area.y),native_x(area.x+area.w)-native_x(area.x),
                        native_y(area.y+area.h)-native_y(area.y)};
}

// 每层从原型选七种书脊和一个封面，支点与留隙确保书顶有相邻依靠。/ Seven spine cuts and one cover per tier; foot gaps let leaning heads meet their neighbors.
static const uint8_t spine_sources[BINDING_ROWS][PN_SPINES_PER_ROW-1]={
    {0,1,2,4,5,6,8},{0,1,3,4,5,8,9},{0,1,2,3,5,7,8}
};
static int binding_lean(unsigned row,unsigned column,unsigned n,unsigned front){
    if(n<2 || column==front)return 0;
    // 各排交替从外缘向内靠；若该处展开封面，改用另一端。/ Alternate inward-leaning outer edges, using the other end if the preferred one is face-out.
    unsigned edge=(row%2)?0:n-1;
    if(edge==front)edge=edge?0:n-1;
    if(column!=edge)return 0;
    return edge==0?54:-54;
}
static int head_shift(const binding_t *book){return book->sine*book->face.h/1024;}
static const uint8_t *binding_heads(const binding_t *b){
    return pn_shelf_heads_bytes+b->row*ART_W+b->source_x;
}
static int binding_padding(const binding_t *book,bool right){
    const uint8_t *heads=binding_heads(book);
    int blank=0;
    while(blank<book->width && heads[right?book->width-1-blank:blank]==255)blank++;
    return blank;
}
static void binding_layout(const uint8_t *faces,size_t face_count,binding_t *books,size_t count,bool upright){
    for(unsigned row=0;row<BINDING_ROWS;row++){
        const tier_t *t=&tiers[row];unsigned first=binding_first(count,row),end=binding_first(count,row+1);
        if(first==end)break;
        unsigned front=row<face_count?faces[row]:first+(unsigned)t->display;
        if(front<first || front>=end)front=end-1;
        unsigned n=end-first,next=0;
        int occupied=0;
        for(unsigned i=first;i<end;i++){
            bool open=i==front;
            int source=open?t->display:spine_sources[row][next++];
            binding_t *b=&books[i];b->row=(int)row;b->front=open;b->light_ink=!open && (t->dark&(1u<<source));
            b->source_x=native_x(t->cuts[source]);b->width=native_x(t->cuts[source+1])-b->source_x;
            int top=native_y(t->top[source]),bottom=native_y(t->foot);
            b->face=(grid_box_t){0,ART_Y+top,b->width,bottom-top};
            b->sine=upright?0:binding_lean(row,i-first,n,front-first);
            b->cosine=b->sine?1023:1024;
            if(i>first){
                const binding_t *left=&books[i-1];
                int approach=head_shift(left)-head_shift(b);
                // 裁片自带的空白也算书距；外侧斜书另留支点空间。/ Count transparent margins toward the gap, allowing foot clearance for a leaning book.
                int gap=approach>0?approach-1:4;
                if(left->front || b->front)gap=9+(approach>0?approach:0);
                int extra=gap-binding_padding(left,true)-binding_padding(b,false);
                if(extra>0)occupied+=extra;
            }
            b->face.x=occupied;
            int shift=occupied-b->source_x;
            b->print=print_area(t->print,shift);
            b->label=open?b->print:(grid_box_t){occupied+3,b->face.y+23,b->width-6,b->face.h-48};
            for(unsigned k=0;k<sizeof paper_labels/sizeof paper_labels[0];k++)
                if(paper_labels[k].row==row && paper_labels[k].source==(unsigned)source)
                    b->label=print_area(paper_labels[k].area,shift);
            occupied+=b->width;
        }
        int inset=n<PN_SPINES_PER_ROW?((const int[]){36,56,40})[row]:(ART_W-occupied)/2+((const int[]){-12,9,-3})[row];
        if(inset<14)inset=14;
        for(unsigned i=first;i<end;i++){
            books[i].face.x+=inset;books[i].label.x+=inset;books[i].print.x+=inset;
        }
    }
}

static void binding_local(const binding_t *b,int x,int y,int *fx,int *fy){
    int pivot=b->sine>0?b->width-1:0;
    int dx=x-b->face.x-pivot,dy=y-(b->face.y+b->face.h-1);
    *fx=b->cosine*dx+b->sine*dy+pivot*1024;
    *fy=b->cosine*dy-b->sine*dx+(b->face.h-1)*1024;
}
static int binding_hit(const binding_t *books,size_t count,int x,int y){
    int nearest=-1,best=4*1024;
    for(size_t i=0;i<count;i++){
        const binding_t *b=&books[i];int fx,fy;binding_local(b,x,y,&fx,&fy);
        if(fy<0 || fy>=b->face.h*1024)continue;
        if(fx>=0 && fx<b->width*1024)return (int)i;
        int gap=fx<0?-fx:fx-(b->width-1)*1024;
        if(gap<best){best=gap;nearest=(int)i;}else if(gap==best)nearest=-1;
    }
    return nearest;
}
static void binding_sparse_book(pn_frame_t *frame,const binding_t *b){
    const uint8_t *heads=binding_heads(b);
    int foot=native_y(tiers[b->row].foot),start=native_y(tiers[b->row].start);
    uint8_t line[ART_STRIDE];
    int first=foot;
    for(int dx=0;dx<b->width;dx++)if(heads[dx]!=255 && start+heads[dx]<first)first=start+heads[dx];
    for(int y=first;y<foot;y++){
        binding_read(y,b->source_x/2,line,(size_t)b->width/2);
        for(int dx=0;dx<b->width;dx++){
            int top=start+heads[dx];
            if(heads[dx]==255 || y<top)continue;
            uint8_t g=(uint8_t)((line[dx/2]>>((dx&1)*4))&15u);
            if(y==top)g=(uint8_t)((g+15)/2);
            pn_frame_pixel(frame,b->face.x+dx,ART_Y+y,g);
        }
    }
    for(int dx=0;dx<b->width;dx++)if(heads[dx]!=255){
        int x=b->face.x+dx;
        uint8_t grain=pn_frame_get(frame,x,ART_Y+foot);
        pn_frame_pixel(frame,x,ART_Y+foot,grain>1?grain-2:0);
    }
}
static void binding_plate_rows(pn_frame_t *frame,unsigned row,int first,int count){
    int foot=native_y(tiers[row].foot);
    for(int y=first;y<first+count;y++)
        binding_read(ART_H+(int)row*PLATE_H+y,0,frame->pixels+(size_t)(ART_Y+foot-PLATE_HEAD+y)*frame->stride,ART_STRIDE);
}
static void binding_background(pn_frame_t *frame,unsigned row){binding_plate_rows(frame,row,0,PLATE_H);}
static void binding_clear_focus(pn_frame_t *frame,unsigned row){binding_plate_rows(frame,row,PLATE_HEAD+6,3);}

static void binding_preview(pn_frame_t *frame,unsigned columns,int x,int y,int w,int h){
    (void)columns;
    uint8_t line[ART_STRIDE];int line_y=-1;
    const uint8_t faces[]={3};binding_t books[PN_SPINES_PER_ROW];
    binding_layout(faces,1,books,PN_SPINES_PER_ROW,false);
    int foot=native_y(tiers[0].foot),height=w*(foot+48)/ART_W;
    if(height>h){
        int fitted=w*h/height;
        x+=(w-fitted)/2;w=fitted;height=h;
    }
    y+=(h-height)/2;
    binding_blit(frame,(grid_box_t){0,ART_H,ART_W,PLATE_H},(grid_box_t){x,y+(foot-PLATE_HEAD)*w/ART_W,w,PLATE_H*w/ART_W});
    for(unsigned i=0;i<PN_SPINES_PER_ROW;i++){
        const binding_t *b=&books[i];const uint8_t *heads=binding_heads(b);
        int reach=abs(head_shift(b))+3;
        int left=(b->face.x-reach)*w/ART_W,right=(b->face.x+b->width+reach)*w/ART_W;
        for(int dy=(b->face.y-ART_Y-6)*w/ART_W;dy<height && dy<=foot*w/ART_W;dy++)for(int dx=left;dx<=right;dx++){
            int fx,fy;binding_local(b,dx*ART_W/w,ART_Y+dy*ART_W/w,&fx,&fy);
            if(fx<0 || fy<0 || fx>=b->width*1024 || fy>=b->face.h*1024)continue;
            int sx=fx/1024,sy=b->face.y-ART_Y+fy/1024;
            if(heads[sx]!=255 && sy>=heads[sx]){
                if(line_y!=sy){binding_read(sy,0,line,sizeof line);line_y=sy;}
                int ax=b->source_x+sx;
                pn_frame_pixel(frame,x+dx,y+dy,(uint8_t)((line[ax/2]>>((ax&1)*4))&15u));
            }
        }
    }
}

static pn_status_t binding_title(pn_font_t *font,pn_frame_t *frame,const binding_t *b,const char *title){
    grid_box_t f=b->label;

    // 隐去文件名的排序前缀，保留《1984》这样的原作书名。/ Omit filename sort prefixes while preserving numeric titles such as 1984.
    size_t prefix=strspn(title,"0123456789");
    if(prefix && (title[prefix]=='-' || title[prefix]=='_') && title[prefix+1])title+=prefix+1;
    // 可写像素限于题字区，即使用外部字体也不会盖住搁板或纸口。/ Clip glyph pixels to the title panel even for fonts with oversized ink bounds.
    unsigned length=0;
    for(const unsigned char *p=(const unsigned char *)title;*p;p++)if((*p&0xc0)!=0x80)length++;
    int size=b->front?24:length>6?18:21;
    if(size>f.w-2)size=f.w-2;
    int step=size+2,top=3,limit=f.h-3,lines=(limit-top)/step;
    int visible=length<(unsigned)lines?(int)length:lines;
    int first=size+(limit-top-visible*step)/2;
    pn_frame_t label=*frame;
    label.pixels+=(size_t)(f.y+top)*frame->stride;
    label.height=limit-top;
    uint8_t ink=b->light_ink?14:PN_UI_INK;
    pn_text_source_t source={(void *)title,strlen(title),rd,NULL};pn_text_reader_t r;
    pn_status_t st=pn_text_open(&r,&source,PN_TEXT_UTF8);
    if(st==PN_OK)st=pn_font_size(font,size);
    for(int k=0;k<visible && st==PN_OK;k++){
        int base=first+k*step;
        pn_text_char_t c;st=pn_text_next(&r,&c);if(st==PN_EMPTY)return PN_OK;if(st!=PN_OK)return st;
        size_t bytes=(size_t)(c.end-c.begin);char glyph[5]={0};if(bytes>4)return PN_INVALID;
        memcpy(glyph,title+c.begin,bytes);
        st=pn_w_text_ex(font,&label,k+1==visible && c.end<source.size?"…":glyph,
                        f.x,base,f.w,PN_ALIGN_CENTER,ink,false);
    }
    return st;
}


static void binding_focus(pn_frame_t *frame,const binding_t *b){
    int width=b->front?62:24;
    pn_frame_rect(frame,b->face.x+(b->width-width)/2,ART_Y+native_y(tiers[b->row].foot)+6,width,3,PN_UI_INK);
}
// 从现有书架插画和内置封面中稳定抽取，无需读卡或分配像素。/ Pick reproducibly from existing shelf illustrations and built-in covers without I/O or allocation.
static pn_status_t binding_fallback(const char *path,pn_frame_t *cover,grid_box_t *source){
    uint32_t hash=2166136261u;
    for(const unsigned char *p=(const unsigned char *)path;*p;p++)hash=(hash^*p)*16777619u;
    unsigned pick=(hash^(hash>>16))%(BINDING_ROWS+2);
    if(pick>=BINDING_ROWS)return pn_builtin_cover_frame(path,cover);
    *source=print_area(tiers[pick].print,0);
    source->y-=ART_Y;
    cover->width=source->w;cover->height=source->h;
    return PN_OK;
}
static pn_status_t binding_print(const pn_catalog_item_t *item,const pn_shelf_covers_t *covers,const binding_t *b,size_t slot,pn_font_t *font,pn_frame_t *frame,bool favorite,const pn_shelf_options_t *o){
    grid_box_t f=b->face;pn_frame_t cover;
    char title[PN_CATALOG_NAME_MAX];title_of(item,b->front?covers:NULL,slot,title,sizeof title);
    pn_status_t st=PN_OK;
    if(b->front){
        grid_box_t p=b->print;
        pn_frame_rect(frame,p.x,p.y,p.w,p.h,14);
        bool fallback=!pn_shelf_cover_frame(covers,slot,&cover);
        grid_box_t source={0};
        if(fallback)st=binding_fallback(item->path,&cover,&source);
        if(st==PN_OK){
            int width=p.w,height=width*cover.height/cover.width;
            if(height>p.h){height=p.h;width=height*cover.width/cover.height;}
            grid_box_t dest={p.x+(p.w-width)/2,p.y+(p.h-height)/2,width,height};
            if(source.w)binding_blit(frame,source,dest);
            else blit_scaled(frame,&cover,dest.x,dest.y,width,height);
            if(fallback){
                int strip=23;pn_frame_rect(frame,p.x,p.y+p.h-strip,p.w,strip,14);
                st=pn_font_size(font,17);
                size_t prefix=strspn(title,"0123456789");
                const char *name=prefix && (title[prefix]=='-' || title[prefix]=='_') && title[prefix+1]?title+prefix+1:title;
                if(st==PN_OK)st=pn_w_text_ex(font,frame,name,p.x+3,p.y+p.h-5,p.w-6,PN_ALIGN_CENTER,PN_UI_INK,false);
            }
        }
    }else st=binding_title(font,frame,b,title);
    int center=f.x+f.w/2,mark=b->front?62:22;
    if(favorite)favorite_badge(frame,f.x+4,f.y+5,16);
    if(pn_read_marks_is_read(o->read_marks,item->path,item->identified || item->has_progress,item->progress))
        pn_w_icon(frame,PN_ICON_CHECK,center+mark/2-13,f.y+f.h-24,13,PN_UI_INK);
    if((item->identified || item->has_progress) && item->progress<=10000){
        pn_frame_rect(frame,center-mark/2,f.y+f.h-7,mark,2,12);
        pn_frame_rect(frame,center-mark/2,f.y+f.h-7,mark*item->progress/10000,2,2);
    }
    return st;
}

static uint8_t binding_sample(const pn_frame_t *tile,const uint8_t *heads,int head_origin,int x,int y,uint8_t paper){
    if(x<0 || x>=tile->width || y<0 || y>=tile->height || heads[x]==255 || y+head_origin<heads[x])return paper;
    return pn_frame_get(tile,x,y);
}
static void binding_rotate(const pn_frame_t *tile,const binding_t *b,pn_frame_t *frame){
    int reach=abs(head_shift(b))+3,foot=b->face.y+b->face.h;
    const uint8_t *heads=binding_heads(b);
    int head_origin=b->face.y-ART_Y-native_y(tiers[b->row].start);
    // 逆映射同时旋转题字、纸口和装帧，双线性采样保持斜线平滑。/ Inverse-map the entire printed book using bilinear sampling to keep diagonal edges smooth.
    for(int y=b->face.y-6;y<foot;y++){
        int left=b->face.x-reach,fx,fy;binding_local(b,left,y,&fx,&fy);
        for(int x=left;x<b->face.x+b->width+reach;x++,fx+=b->cosine,fy-=b->sine){
            if(fx<0 || fy<0 || fx>=tile->width*1024 || fy>=tile->height*1024)continue;
            int sx=fx/1024,sy=fy/1024,wx=(fx%1024)/64,wy=(fy%1024)/64;
            uint8_t bg=pn_frame_get(frame,x,y);
            int upper=(16-wx)*binding_sample(tile,heads,head_origin,sx,sy,bg)+wx*binding_sample(tile,heads,head_origin,sx+1,sy,bg);
            int lower=(16-wx)*binding_sample(tile,heads,head_origin,sx,sy+1,bg)+wx*binding_sample(tile,heads,head_origin,sx+1,sy+1,bg);
            pn_frame_pixel(frame,x,y,(uint8_t)(((16-wy)*upper+wy*lower+128)/256));
        }
    }
}
static pn_status_t binding_item(const pn_catalog_item_t *item,const pn_shelf_covers_t *covers,const binding_t *b,size_t slot,pn_font_t *font,pn_frame_t *frame,bool selected,bool favorite,const pn_shelf_options_t *o){
    pn_status_t st;
    if(!b->sine){
        binding_sparse_book(frame,b);
        st=binding_print(item,covers,b,slot,font,frame,favorite,o);
    }else{
        // 整页绘制期间复用稍后才画的空白底栏做临时画布，避免增加固件栈或堆峰值。/ Stage one spine in the still-blank navigation band, painted later, without growing stack or heap usage.
        pn_frame_t tile;uint8_t *scratch=frame->pixels+(size_t)TAB_Y*frame->stride;
        if(!pn_frame_bind(&tile,scratch,(size_t)(frame->height-TAB_Y)*frame->stride,b->width,b->face.h))return PN_INVALID;
        for(int y=0;y<tile.height;y++)
            binding_read(b->face.y-ART_Y+y,b->source_x/2,tile.pixels+(size_t)y*tile.stride,tile.stride);
        binding_t local=*b;
        local.label.x-=b->face.x;local.label.y-=b->face.y;local.face.x=0;local.face.y=0;
        st=binding_print(item,covers,&local,slot,font,&tile,favorite,o);
        if(st==PN_OK){
            binding_rotate(&tile,b,frame);
            int corner=b->sine>0?b->face.x+b->width-2:b->face.x+1,foot=b->face.y+b->face.h;
            for(int i=0;i<12;i++){
                int x=corner+(b->sine>0?-i:i);
                uint8_t g=pn_frame_get(frame,x,foot);
                if(g>1)pn_frame_pixel(frame,x,foot,(uint8_t)(g-(i<6?2:1)));
            }
        }
        memset(scratch,0xff,(size_t)tile.stride*tile.height);
    }
    if(selected && st==PN_OK)binding_focus(frame,b);
    return st;
}
