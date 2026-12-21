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
        for(size_t i=0;i<page->count && i<PN_SPINES_PER_ROW;i++)
            page->items[i].prefer_embedded=pn_book_is_archive(page->items[i].format);
    }
}

void pn_shelf_prepare_spines(pn_catalog_page_t *page,const pn_recent_snapshot_t *recent,uint32_t seed){
    if(!page)return;
    for(size_t i=0;i<page->count && i<PN_CATALOG_PAGE_MAX;i++)page->items[i].prefer_embedded=false;
    page->face_count=0;
    if(page->per_page!=PN_CATALOG_PAGE_MAX || page->count>PN_CATALOG_PAGE_MAX)return;
    // 每次进入页面只选一次；最近记录从新到旧，按路径、格式和大小对应原书。/ Choose once per page; newest-first records match the exact path, format and source size.
    for(size_t i=0;i<page->count;i++)page->items[i].prefer_embedded=pn_book_is_archive(page->items[i].format);
    unsigned rows=pn_ui_landscape()?2u:BINDING_ROWS;
    unsigned per_row=pn_ui_landscape()?12u:PN_SPINES_PER_ROW;
    unsigned used=0;
    for(unsigned row=0;row<rows;row++){
        unsigned first=row*per_row;
        if(first>=(unsigned)page->count)break;
        unsigned end=first+per_row;
        if(end>(unsigned)page->count)end=(unsigned)page->count;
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
            unsigned choices[12],n=0;
            for(unsigned i=first;i<end;i++)if(!(used&(1u<<(i-first))))choices[n++]=i;
            if(n)pick=choices[((uint64_t)seed*n)>>32];
        }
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
    int source_x,source_w,source_y,source_h,width,row; ///< 原型裁片、源纵区、所占宽度与层 / Prototype slice, source vertical span, occupied width and tier
    int sine,cosine; ///< 绕下方支点的定点旋转，1024 表示 1 / Fixed-point rotation around the lower corner, one equals 1024
    bool front,light_ink,plain; ///< 正面书、浅色字与无描边 / Face-out, light ink and plain text
    bool library,paper; ///< 书库专用装帧和原型纸签 / Library-only binding and original paper label
    bool panel; ///< 书名背景已铺纸 / Optional title paper is present
} binding_t;

// 竖屏书库书脊：每排 8 本（1 封面 + 7 书脊），三排整体下移并设定高低错落阈值。
// Portrait library spines: 8 per row (1 cover + 7 spines), lowered 3 tiers with bounded height variation.
enum { LIB_SPINE_MIN_H=168, LIB_SPINE_MAX_H=212 };
static int binding_foot_y(unsigned row,bool library){
    static const int lib_foot[BINDING_ROWS]={498,750,1002};
    return library?lib_foot[row]:ART_Y+native_y(tiers[row].foot);
}
static int library_spine_height(unsigned row,unsigned slot){
    static const uint8_t heights[BINDING_ROWS][PN_SPINES_PER_ROW-1]={
        {206,174,212,182,198,208,186},
        {182,210,172,200,168,208,190},
        {204,170,212,186,176,206,184}
    };
    int h=heights[row%BINDING_ROWS][slot%(PN_SPINES_PER_ROW-1)];
    if(h<LIB_SPINE_MIN_H)h=LIB_SPINE_MIN_H;
    if(h>LIB_SPINE_MAX_H)h=LIB_SPINE_MAX_H;
    return h;
}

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

// 每层从原型选七种书脊和一个封面，支点与留隙确保书顶有相邻依靠；书库贴封面只选浅/中性底图避免深黑反差。
// Seven spine cuts and one cover per tier; library cover-backed spines use light/neutral cuts only to avoid harsh black borders.
static const uint8_t spine_sources[BINDING_ROWS][PN_SPINES_PER_ROW-1]={
    {0,1,2,4,5,6,8},{0,1,3,4,5,8,9},{0,1,2,3,5,7,8}
};
static const uint8_t library_spine_sources[BINDING_ROWS][PN_SPINES_PER_ROW-1]={
    {0,2,5,6,7,9,2},{1,2,4,5,7,8,4},{0,1,3,5,7,9,1}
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
static int binding_column(const binding_t *b,int x){return (2*x+1)*b->source_w/(2*b->width);}
static int binding_padding(const binding_t *book,bool right){
    const uint8_t *heads=binding_heads(book);
    int blank=0;
    while(blank<book->width && heads[binding_column(book,right?book->width-1-blank:blank)]==255)blank++;
    return blank;
}
static void binding_layout(const uint8_t *faces,size_t face_count,binding_t *books,size_t count,bool upright,bool library){
    for(unsigned row=0;row<BINDING_ROWS;row++){
        const tier_t *t=&tiers[row];unsigned first=binding_first(count,row),end=binding_first(count,row+1);
        if(first==end)break;
        unsigned front=row<face_count?faces[row]:first+(unsigned)t->display;
        if(front<first || front>=end)front=end-1;
        unsigned n=end-first,next=0;
        int occupied=0,foot_y=binding_foot_y(row,library);
        for(unsigned i=first;i<end;i++){
            bool open=i==front;
            unsigned spine_slot=next;
            int source=open?t->display:(library?library_spine_sources[row][next++]:spine_sources[row][next++]);
            binding_t *b=&books[i];b->row=(int)row;b->front=open;b->light_ink=!open && (t->dark&(1u<<source));
            b->source_x=native_x(t->cuts[source]);b->source_w=native_x(t->cuts[source+1])-b->source_x;
            b->library=library;b->paper=false;
            b->width=b->source_w+(library && !open?6:0);
            int top=native_y(t->top[source]),bottom=native_y(t->foot),orig_h=bottom-top;
            int h=(library && !open)?library_spine_height(row,spine_slot):orig_h;
            b->source_y=top;b->source_h=orig_h;
            b->face=(grid_box_t){0,foot_y-h,b->width,h};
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
            b->print.y+=foot_y-(ART_Y+bottom);
            b->label=open?b->print:(grid_box_t){occupied+3,b->face.y+23,b->width-6,b->face.h-48};
            for(unsigned k=0;k<sizeof paper_labels/sizeof paper_labels[0];k++)
                if(paper_labels[k].row==row && paper_labels[k].source==(unsigned)source)
                {
                    b->paper=true;b->label=print_area(paper_labels[k].area,shift);
                    b->label.x=occupied+(b->label.x-occupied)*b->width/b->source_w;
                    b->label.w=b->label.w*b->width/b->source_w;
                    b->label.y=b->face.y+(b->label.y-(ART_Y+top))*h/orig_h;
                    b->label.h=b->label.h*h/orig_h;
                }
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
    int start=native_y(tiers[b->row].start),foot_y=b->face.y+b->face.h;
    uint8_t line[ART_STRIDE];
    int last_sy=-1;
    for(int dy=0;dy<b->face.h;dy++){
        int sy=b->source_y+dy*b->source_h/b->face.h;
        if(sy!=last_sy){binding_read(sy,b->source_x/2,line,(size_t)b->source_w/2);last_sy=sy;}
        for(int dx=0;dx<b->width;dx++){
            int sx=binding_column(b,dx);
            if(heads[sx]==255)continue;
            int top=start+heads[sx];
            if(sy<top)continue;
            uint8_t g=(uint8_t)((line[sx/2]>>((sx&1)*4))&15u);
            if(sy==top)g=(uint8_t)((g+15)/2);
            pn_frame_pixel(frame,b->face.x+dx,b->face.y+dy,g);
        }
    }
    for(int dx=0;dx<b->width;dx++)if(heads[binding_column(b,dx)]!=255){
        int x=b->face.x+dx;
        uint8_t grain=pn_frame_get(frame,x,foot_y);
        pn_frame_pixel(frame,x,foot_y,grain>1?grain-2:0);
    }
}
static void binding_plate_rows(pn_frame_t *frame,unsigned row,int first,int count,bool library){
    int foot_y=binding_foot_y(row,library);
    for(int y=first;y<first+count;y++)
        binding_read(ART_H+(int)row*PLATE_H+y,0,frame->pixels+(size_t)(foot_y-PLATE_HEAD+y)*frame->stride,ART_STRIDE);
}
static void binding_background(pn_frame_t *frame,unsigned row,bool library){binding_plate_rows(frame,row,0,PLATE_H,library);}
static void binding_clear_focus(pn_frame_t *frame,unsigned row,bool library){binding_plate_rows(frame,row,PLATE_HEAD+6,3,library);}

static void binding_preview(pn_frame_t *frame,unsigned columns,int x,int y,int w,int h){
    (void)columns;
    uint8_t line[ART_STRIDE];int line_y=-1;
    const uint8_t faces[]={3};binding_t books[PN_SPINES_PER_ROW];
    binding_layout(faces,1,books,PN_SPINES_PER_ROW,false,false);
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

// 书架封面 4bpp S 曲线：压实中暗部细节、提纯浅灰白底，提升实体墨水屏对比度。
// 4bpp S-curve for shelf covers: deepen mid/dark tones and clean highlights for crisper e-ink contrast.
static const uint8_t binding_cover_lut[16]={
    0, 0, 1, 1, 2, 3, 4, 5, 6, 8, 9, 11, 13, 14, 15, 15
};
static void binding_apply_contrast(pn_frame_t *frame,grid_box_t box){
    for(int y=box.y;y<box.y+box.h;y++)
        for(int x=box.x;x<box.x+box.w;x++)
            pn_frame_pixel(frame,x,y,binding_cover_lut[pn_frame_get(frame,x,y)&15u]);
}

// 先从相邻布面补齐原题签，再叠加封面。/ Restore cloth from the margins before printing the cover.
static void binding_cloth(pn_frame_t *frame,binding_t *b,const pn_shelf_covers_t *covers,size_t index){
    grid_box_t f=b->face,l=b->label;
    if(b->paper){
        // 在题签下方取同列原纹理，镜像重复以延续弧面和花纸。/ Mirror the cloth below the label along each column to retain curvature and marbling.
        int bottom=l.y+l.h+4,span=f.y+f.h-6-bottom;
        if(span>0)for(int y=bottom-1;y>=l.y-4;y--){
            int d=(bottom-1-y)%(2*span);
            int source=bottom+(d<span?d:2*span-1-d);
            for(int x=l.x-3;x<l.x+l.w+3;x++)pn_frame_pixel(frame,x,y,pn_frame_get(frame,x,source));
        }
    }
    l=b->label=(grid_box_t){f.x+4,f.y+22,f.w-8,f.h-46};
    pn_frame_t src;
    if(pn_shelf_spine_frame(covers,index,&src)){
        int h=f.h-22,w=f.w-8;
        int sw=src.height*w/h,sh=src.height;
        if(sw>src.width){sw=src.width;sh=sw*h/w;}
        int ox=(src.width-sw)/2,oy=(src.height-sh)/2;
        int max_fx=(src.width-1)<<4,max_fy=(src.height-1)<<4;
        for(int y=0;y<h;y++){
            int fy=(oy<<4)+((2*y+1)*sh*8)/h-8;
            if(fy<0)fy=0;
            if(fy>max_fy)fy=max_fy;
            int v=fy>>4,wy=fy&15,v1=v+(v+1<src.height?1:0);
            for(int x=0;x<w;x++){
                int px=f.x+4+x,py=f.y+16+y;
                int edge=x<w-1-x?x:w-1-x;
                if(y<edge)edge=y;
                if(h-1-y<edge)edge=h-1-y;
                int fx=(ox<<4)+((2*x+1)*sw*8)/w-8;
                if(fx<0)fx=0;
                if(fx>max_fx)fx=max_fx;
                int u=fx>>4,wx=fx&15,u1=u+(u+1<src.width?1:0);
                int top=pn_frame_get(&src,u,v)*(16-wx)+pn_frame_get(&src,u1,v)*wx;
                int bot=pn_frame_get(&src,u,v1)*(16-wx)+pn_frame_get(&src,u1,v1)*wx;
                int tone=binding_cover_lut[(top*(16-wy)+bot*wy+128)>>8];
                if(edge>=3){
                    pn_frame_pixel(frame,px,py,(uint8_t)tone);
                    continue;
                }
                // 仅在最外 3 像素与原书脊柔边融合，内部保持 100% 不透明封面。/ Feather only the outer 3 pixels into the binding; keep the interior 100% opaque.
                int g=pn_frame_get(frame,px,py),weight=edge+1;
                pn_frame_pixel(frame,px,py,(uint8_t)((g*(4-weight)+tone*weight+2)/4));
            }
        }
    }
    int sum=0,n=0;
    for(int y=4;y<l.h-4;y+=4)for(int x=-8;x<=8;x+=4){sum+=pn_frame_get(frame,l.x+l.w/2+x,l.y+y);n++;}
    b->light_ink=n && sum<6*n;
}

typedef struct {
    int first,last; ///< 含描边的首末着墨行 / Inclusive ink rows including the outline
} binding_ink_t;

// 测量与绘制复用同一掩模和裁切规则。/ Measure and paint with identical glyph masks and clipping.
static pn_status_t binding_glyph(pn_font_t *font,pn_frame_t *label,const char *text,int cx,int base,const binding_t *b,binding_ink_t *bounds){
    uint8_t pixels[32*32/2]={0};pn_frame_t mask;
    pn_frame_bind(&mask,pixels,sizeof pixels,32,32);
    pn_status_t st=pn_w_text_ex(font,&mask,text,1,24,30,PN_ALIGN_CENTER,15,false);
    if(st!=PN_OK)return st;
    for(int y=1;y<31;y++)for(int x=1;x<31;x++){
        int a=pn_frame_get(&mask,x,y),nearby=a;
        if(!b->plain || b->panel)for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
            int v=pn_frame_get(&mask,x+dx,y+dy);if(v>nearby)nearby=v;
        }
        int outer=b->plain?a:nearby;
        int px=cx+x-16,py=base+y-24;
        if(py<0 || py>=label->height)continue;
        if(bounds){
            if(!outer)continue;
            if(py<bounds->first)bounds->first=py;
            if(py>bounds->last)bounds->last=py;
            continue;
        }
        // 仅在笔画邻域淡化纸下图案，不改变字重或一像素描边。/ Quiet the print near strokes without changing ink weight or outline width.
        if(b->panel && nearby<15 && x>=2 && x<30 && y>=2 && y<30){
            for(int d=-2;d<=2;d+=4){
                int u=pn_frame_get(&mask,x+d,y),v=pn_frame_get(&mask,x,y+d);
                if(u>nearby)nearby=u;
                if(v>nearby)nearby=v;
            }
        }
        if(!nearby)continue;
        int bg=pn_frame_get(label,px,py),ink=b->light_ink?15:0;
        if(b->panel && bg<14)bg+=((14-bg)*nearby+15)/30;
        int g=(bg*(15-outer)+(15-ink)*(outer-a)+ink*a+7)/15;
        pn_frame_pixel(label,px,py,(uint8_t)g);
    }
    return PN_OK;
}

static pn_status_t binding_title(pn_font_t *font,pn_frame_t *frame,const binding_t *b,const char *title,binding_ink_t *bounds){
    grid_box_t f=b->label;

    // 隐去文件名的排序前缀，保留《1984》这样的原作书名。/ Omit filename sort prefixes while preserving numeric titles such as 1984.
    size_t prefix=strspn(title,"0123456789");
    if(prefix && (title[prefix]=='-' || title[prefix]=='_') && title[prefix+1])title+=prefix+1;
    // 可写像素限于题字区，即使用外部字体也不会盖住搁板或纸口。/ Clip glyph pixels to the title panel even for fonts with oversized ink bounds.
    unsigned length=0;
    // 连续数字两位合排，计数与实际绘字共用同一规则。/ Count and draw adjacent decimal digits in pairs.
    for(const unsigned char *p=(const unsigned char *)title;*p;p++){
        if((*p&0xc0)!=0x80)length++;
        if(b->library && *p>='0' && *p<='9' && p[1]>='0' && p[1]<='9')p++;
    }
    int size=b->front?24:length>6?18:21;
    if(size>f.w-2)size=f.w-2;
    if(b->library)while(size>16 && (size+2)*(int)length>f.h-6)size--;
    int step=size+2,top=3,limit=f.h-3,lines=(limit-top)/step;
    int visible=length<(unsigned)lines?(int)length:lines;
    int first=size+(limit-top-visible*step)/2;
    pn_frame_t label=*frame;
    label.pixels+=(size_t)(f.y+top)*frame->stride;
    label.height=limit-top;
    if(bounds)*bounds=(binding_ink_t){label.height,-1};
    uint8_t ink=b->light_ink?14:PN_UI_INK;
    pn_text_source_t source={(void *)title,strlen(title),rd,NULL};pn_text_reader_t r;
    pn_status_t st=pn_text_open(&r,&source,PN_TEXT_UTF8);
    if(st==PN_OK)st=pn_font_size(font,size);
    for(int k=0;k<visible && st==PN_OK;k++){
        int base=first+k*step;
        pn_text_char_t c;st=pn_text_next(&r,&c);if(st==PN_EMPTY){st=PN_OK;break;}if(st!=PN_OK)return st;
        size_t bytes=(size_t)(c.end-c.begin);char glyph[5]={0};if(bytes>4)return PN_INVALID;
        memcpy(glyph,title+c.begin,bytes);
        if(b->library && glyph[0]>='0' && glyph[0]<='9' && title[c.end]>='0' && title[c.end]<='9'){
            glyph[1]=title[c.end];st=pn_text_next(&r,&c);if(st!=PN_OK)return st;
        }
        const char *text=k+1==visible && c.end<source.size?"…":glyph;
        if(b->library)st=binding_glyph(font,&label,text,f.x+f.w/2,base,b,bounds);
        else st=pn_w_text_ex(font,&label,text,
                        f.x,base,f.w,PN_ALIGN_CENTER,ink,false);
    }
    if(bounds){
        bounds->first+=top;
        bounds->last+=top;
    }
    return st;
}

// 纸签保留约一半的布面明暗。边缘逐渐透底，纤维按书内坐标取样，不随重画变化。
// Keep about half of the cloth contrast. Feather the edges and anchor fine fibers to the book.
static void binding_paper(pn_frame_t *frame,grid_box_t l){
    const int width=34;
    int x0=l.x+(l.w-width)/2;
    for(int y=0;y<l.h;y++){
        int end=y<l.h-1-y?y:l.h-1-y;
        for(int x=0;x<width;x++){
            int side=x<width-1-x?x:width-1-x;
            int fade=side<end?side:end;
            int alpha=fade>=4?10:2+fade*2;
            unsigned grain=(unsigned)(y*193+(x+y%5)/5*83)*2654435761u;
            int fiber=(int)(grain>>29)-3;
            int base=pn_frame_get(frame,x0+x,l.y+y);
            int paper=(57+4*base+fiber+4)/8;
            pn_frame_pixel(frame,x0+x,l.y+y,(uint8_t)((base*(10-alpha)+paper*alpha+5)/10));
        }
    }
}
// 仅书库收起书应用题字选项。/ Only folded library books use the title options.
static pn_status_t binding_letter(pn_font_t *font,pn_frame_t *frame,binding_t *b,const char *title,
                                  const pn_shelf_covers_t *covers,size_t slot,uint8_t settings){
    if(b->library){
        uint8_t flags=pn_spine_flags(settings);
        binding_cloth(frame,b,(flags&PN_SPINE_NO_COVER)?NULL:covers,slot);
        if((flags&PN_SPINE_HIDE) || !*title)return PN_OK;
        b->plain=flags&PN_SPINE_PLAIN;
        b->panel=false;
        if(flags&PN_SPINE_PANEL){
            binding_ink_t ink;
            pn_status_t st=binding_title(font,frame,b,title,&ink);
            if(st!=PN_OK || ink.first>ink.last)return st;
            // 每端留两行纸芯与四行柔边，长标题限于原题字区。/ Keep two solid and four feathered rows per end within the title area.
            grid_box_t paper=b->label;
            int start=ink.first>6?ink.first-6:0;
            int stop=ink.last+7<paper.h?ink.last+7:paper.h;
            paper.y+=start;
            paper.h=stop-start;
            binding_paper(frame,paper);
            b->panel=true;
            b->light_ink=false;
        }
    }
    return binding_title(font,frame,b,title,NULL);
}
static void binding_focus(pn_frame_t *frame,const binding_t *b){
    int width=b->front?62:24;
    pn_frame_rect(frame,b->face.x+(b->width-width)/2,binding_foot_y((unsigned)b->row,b->library)+6,width,3,PN_UI_INK);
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
// 书库的角标使用图标最小尺寸，深色布面保留白托。/ Meet the minimum icon size and back read marks with white on dark cloth.
static void binding_badges(pn_frame_t *frame,grid_box_t f,bool favorite,bool read){
    if(favorite)favorite_badge(frame,f.x+3,f.y+2,24);
    if(read){
        int x=f.x+f.w-22,y=f.y+f.h-25;
        pn_w_round_fill(frame,x,y,18,18,6,PN_UI_PAPER);
        pn_w_icon(frame,PN_ICON_CHECK,x+1,y+1,16,PN_UI_INK);
    }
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
            else{blit_scaled(frame,&cover,dest.x,dest.y,width,height);if(!fallback)binding_apply_contrast(frame,dest);}
            if(fallback){
                int strip=23;pn_frame_rect(frame,p.x,p.y+p.h-strip,p.w,strip,14);
                st=pn_font_size(font,17);
                size_t prefix=strspn(title,"0123456789");
                const char *name=prefix && (title[prefix]=='-' || title[prefix]=='_') && title[prefix+1]?title+prefix+1:title;
                if(st==PN_OK)st=pn_w_text_ex(font,frame,name,p.x+3,p.y+p.h-5,p.w-6,PN_ALIGN_CENTER,PN_UI_INK,false);
            }
        }
    }else{
        binding_t printed=*b;
        st=binding_letter(font,frame,&printed,title,covers,slot,o->landscape_appearance);
    }
    int center=f.x+f.w/2,mark=b->front?62:22;
    if(b->library)binding_badges(frame,f,favorite,pn_read_marks_is_read(o->read_marks,item->path,item->identified || item->has_progress,item->progress));
    else if(favorite)favorite_badge(frame,f.x+4,f.y+5,16);
    if((item->identified || item->has_progress) && item->progress<=10000){
        pn_frame_rect(frame,center-mark/2,f.y+f.h-7,mark,2,12);
        pn_frame_rect(frame,center-mark/2,f.y+f.h-7,mark*item->progress/10000,2,2);
    }
    return st;
}

static uint8_t binding_sample(const pn_frame_t *tile,const binding_t *b,int start,int x,int y,uint8_t paper){
    if(x<0 || x>=tile->width || y<0 || y>=tile->height)return paper;
    uint8_t head=binding_heads(b)[binding_column(b,x)];
    if(head==255 || b->source_y+y*b->source_h/tile->height<start+head)return paper;
    return pn_frame_get(tile,x,y);
}
static void binding_rotate(const pn_frame_t *tile,const binding_t *b,pn_frame_t *frame){
    int reach=abs(head_shift(b))+3,foot=b->face.y+b->face.h;
    int start=native_y(tiers[b->row].start);
    // 逆映射同时旋转题字、纸口和装帧，双线性采样保持斜线平滑。/ Inverse-map the entire printed book using bilinear sampling to keep diagonal edges smooth.
    for(int y=b->face.y-6;y<foot;y++){
        int left=b->face.x-reach,fx,fy;binding_local(b,left,y,&fx,&fy);
        for(int x=left;x<b->face.x+b->width+reach;x++,fx+=b->cosine,fy-=b->sine){
            if(fx<0 || fy<0 || fx>=tile->width*1024 || fy>=tile->height*1024)continue;
            int sx=fx/1024,sy=fy/1024,wx=(fx%1024)/64,wy=(fy%1024)/64;
            uint8_t bg=pn_frame_get(frame,x,y);
            int upper=(16-wx)*binding_sample(tile,b,start,sx,sy,bg)+wx*binding_sample(tile,b,start,sx+1,sy,bg);
            int lower=(16-wx)*binding_sample(tile,b,start,sx,sy+1,bg)+wx*binding_sample(tile,b,start,sx+1,sy+1,bg);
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
        binding_blit(&tile,(grid_box_t){b->source_x,b->source_y,b->source_w,b->source_h},(grid_box_t){0,0,tile.width,tile.height});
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

/* 横屏木搁板书脊共享渲染（直接复用 bindings.pn4，零额外 Flash 字节）：
 * 1) 2×2 首页右下角「最近阅读」单层木搁板（1 展开封面 + 7 竖立书脊，每页 8 本）；
 * 2) 横屏书库 2 层 × 12 本木书脊搁板（每层 1 展开封面 + 11 竖立书脊，满页 24 本）。
 * Shared landscape wooden spine shelf rendering reusing bindings.pn4 with zero extra Flash bytes:
 * 1) 2x2 Home bottom-right single-tier shelf (1 face-out cover + 7 upright spines, 8/page);
 * 2) Landscape Library 2-tier x 12-book spine shelf (1 face-out + 11 spines per tier, 24/page). */
enum {
    LAND_HOME_SHELF_X = 644,
    LAND_HOME_SHELF_Y = 380,
    LAND_HOME_SHELF_W = 516,
    LAND_HOME_SHELF_BOOK_H = 148,
    LAND_HOME_SHELF_LEDGE_H = 22,
    LAND_SPINES_ROWS = 2,
    LAND_SPINES_PER_ROW = 12,
    LAND_SPINE_X = 32,
    LAND_SPINE_W = 1152,
    LAND_SPINE_Y0 = 126,
    LAND_SPINE_PITCH = 212,
    LAND_SPINE_BOOK_H = 176,
    LAND_SPINE_LEDGE_H = 26
};

/// 横屏竖向书脊/展开封面的单册缩放绘制与题字。/ Draw one scaled spine or face-out cover in landscape using bindings.pn4 slices.
static pn_status_t land_binding_draw_one(const pn_catalog_item_t *item,const pn_shelf_covers_t *covers,size_t slot,
    unsigned tier_row,int source_idx,bool front,grid_box_t dest,pn_font_t *font,pn_frame_t *frame,
    bool selected,bool favorite,const pn_shelf_options_t *o){
    const tier_t *t=&tiers[tier_row<BINDING_ROWS?tier_row:0u];
    int sx=native_x(t->cuts[source_idx]),sw=native_x(t->cuts[source_idx+1])-sx;
    int sy=native_y(t->top[source_idx]),foot=native_y(t->foot),sh=foot-sy;
    if(sw<4 || sh<8 || dest.w<8 || dest.h<16)return PN_OK;
    binding_blit(frame,(grid_box_t){sx,sy,sw,sh},dest);
    // 书底微影增强站立质感 / Subtle bottom shadow on the wooden shelf
    pn_frame_rect(frame,dest.x,dest.y+dest.h,dest.w,2,6);
    char title[PN_CATALOG_NAME_MAX];title_of(item,front?covers:NULL,slot,title,sizeof title);
    pn_status_t st=PN_OK;
    if(front){
        // 按原型封面区比例定位封面贴图 / Position cover print proportionally to the prototype front board
        int px=dest.x+(native_x(t->print.x)-sx)*dest.w/sw;
        int py=dest.y+(native_y(t->print.y)-sy)*dest.h/sh;
        int pw=(native_x(t->print.x+t->print.w)-native_x(t->print.x))*dest.w/sw;
        int ph=(native_y(t->print.y+t->print.h)-native_y(t->print.y))*dest.h/sh;
        if(pw<16)pw=dest.w-8;
        if(ph<16)ph=dest.h-8;
        pn_frame_rect(frame,px,py,pw,ph,14);
        pn_frame_t cover;grid_box_t src={0};
        bool fallback=!pn_shelf_cover_frame(covers,slot,&cover);
        if(fallback)st=binding_fallback(item->path,&cover,&src);
        if(st==PN_OK){
            int cw=pw,ch=cw*cover.height/cover.width;
            if(ch>ph){ch=ph;cw=ch*cover.width/cover.height;}
            grid_box_t cd={px+(pw-cw)/2,py+(ph-ch)/2,cw,ch};
            if(src.w)binding_blit(frame,src,cd);
            else{blit_scaled(frame,&cover,cd.x,cd.y,cw,ch);if(!fallback)binding_apply_contrast(frame,cd);}
            if(fallback){
                int strip=20;pn_frame_rect(frame,px,py+ph-strip,pw,strip,14);
                st=pn_font_size(font,15);
                size_t pfx=strspn(title,"0123456789");
                const char *nm=pfx && (title[pfx]=='-' || title[pfx]=='_') && title[pfx+1]?title+pfx+1:title;
                if(st==PN_OK)st=pn_w_text_ex(font,frame,nm,px+2,py+ph-4,pw-4,PN_ALIGN_CENTER,PN_UI_INK,false);
            }
        }
    }else{
        binding_t tb={0};
        tb.front=false;tb.library=true;
        tb.light_ink=(t->dark&(1u<<source_idx))!=0;
        tb.face=dest;
        tb.label=(grid_box_t){dest.x+3,dest.y+12,dest.w-6,dest.h-24};
        for(unsigned k=0;k<sizeof paper_labels/sizeof paper_labels[0];k++){
            if(paper_labels[k].row==tier_row && paper_labels[k].source==(unsigned)source_idx){
                int lx=native_x(paper_labels[k].area.x)-sx;
                int lw=native_x(paper_labels[k].area.x+paper_labels[k].area.w)-native_x(paper_labels[k].area.x);
                int ly=native_y(paper_labels[k].area.y)-sy;
                int lh=native_y(paper_labels[k].area.y+paper_labels[k].area.h)-native_y(paper_labels[k].area.y);
                tb.paper=true;tb.label=(grid_box_t){dest.x+lx*dest.w/sw,dest.y+ly*dest.h/sh,lw*dest.w/sw,lh*dest.h/sh};
                break;
            }
        }
        if(tb.label.w>=12 && tb.label.h>=24)st=binding_letter(font,frame,&tb,title,covers,slot,o->landscape_appearance);
    }
    int cx=dest.x+dest.w/2,mark=front?52:20;
    if(!o->home)binding_badges(frame,dest,favorite,pn_read_marks_is_read(o->read_marks,item->path,item->identified || item->has_progress,item->progress));
    else if(favorite)favorite_badge(frame,dest.x+3,dest.y+4,15);
    if((item->identified || item->has_progress) && item->progress<=10000){
        pn_frame_rect(frame,cx-mark/2,dest.y+dest.h-6,mark,2,12);
        pn_frame_rect(frame,cx-mark/2,dest.y+dest.h-6,mark*item->progress/10000,2,2);
    }
    if(selected){
        int fw=front?56:22;
        pn_frame_rect(frame,cx-fw/2,dest.y+dest.h+5,fw,3,PN_UI_INK);
    }
    return st;
}

pn_status_t pn_shelf_spine_preview(pn_font_t *font,pn_frame_t *frame,int x,int y,uint8_t slot){
    static const char *const names[]={"山海之间","月落","群星来信"};
    for(int i=0;i<3;i++){
        int k=i==2?6:i,sx=native_x(tiers[0].cuts[k]),sy=native_y(tiers[0].top[k]);
        binding_t b={.library=true,.face={x+i*58,y,58,162}};
        binding_blit(frame,(grid_box_t){sx,sy,native_x(tiers[0].cuts[k+1])-sx,native_y(tiers[0].foot)-sy},b.face);
        pn_status_t s=binding_letter(font,frame,&b,names[i],NULL,0,slot);
        if(s!=PN_OK)return s;
    }
    return PN_OK;
}

/// 计算 2×2 首页单层木搁板上每本书的精确矩形（1 展开封面 + 7 书脊，绘制与命中共用）。
/// Compute exact rectangles for the 2x2 Home single-tier shelf (1 face-out cover + 7 spines; shared by paint and hit test).
static size_t land_home_spine_boxes(const pn_catalog_page_t *page,grid_box_t boxes[PN_SPINES_PER_ROW],int sources[PN_SPINES_PER_ROW]){
    size_t count=page->count<PN_SPINES_PER_ROW?page->count:PN_SPINES_PER_ROW;
    if(!count)return 0;
    const tier_t *t=&tiers[0];
    int total_w=0;
    for(size_t i=0;i<count;i++){
        bool front=(i==0);
        int src=front?t->display:library_spine_sources[0][i-1];
        sources[i]=src;
        int w=front?104:46+(int)((i*7u)%9u);
        int h=front?LAND_HOME_SHELF_BOOK_H*188/212:LAND_HOME_SHELF_BOOK_H*library_spine_height(0u,(unsigned)(i-1))/LIB_SPINE_MAX_H;
        if(h>LAND_HOME_SHELF_BOOK_H)h=LAND_HOME_SHELF_BOOK_H;
        if(h<118)h=118;
        boxes[i]=(grid_box_t){total_w,LAND_HOME_SHELF_Y+(LAND_HOME_SHELF_BOOK_H-h),w,h};
        total_w+=w+(front?12:5);
    }
    total_w-=count==1?12:5;
    int x0=LAND_HOME_SHELF_X+(LAND_HOME_SHELF_W-total_w)/2;
    if(x0<LAND_HOME_SHELF_X+6)x0=LAND_HOME_SHELF_X+6;
    for(size_t i=0;i<count;i++)boxes[i].x+=x0;
    return count;
}

static pn_status_t land_home_spine_render(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,
    const pn_shelf_covers_t *covers,const pn_shelf_options_t *o,int selected){
    // 绘出 bindings.pn4 的柔影木搁板 / Blit the soft-shadow wooden shelf plate from bindings.pn4
    binding_blit(frame,(grid_box_t){0,ART_H+PLATE_HEAD-4,ART_W,PLATE_H-PLATE_HEAD+4},
        (grid_box_t){LAND_HOME_SHELF_X,LAND_HOME_SHELF_Y+LAND_HOME_SHELF_BOOK_H-2,LAND_HOME_SHELF_W,LAND_HOME_SHELF_LEDGE_H});
    grid_box_t boxes[PN_SPINES_PER_ROW];int sources[PN_SPINES_PER_ROW];
    size_t count=land_home_spine_boxes(page,boxes,sources);
    pn_status_t s=PN_OK;
    for(size_t i=0;i<count && s==PN_OK;i++){
        const pn_catalog_item_t *item=&page->items[i];
        s=land_binding_draw_one(item,covers,i==0?pn_shelf_item_cover_slot(page,i):i,0u,sources[i],i==0,boxes[i],font,frame,
            (int)i==selected,pn_favorites_contains(o->favorite_items,item->path),o);
    }
    return s;
}

static int land_home_spine_hit(const pn_catalog_page_t *page,int x,int y){
    grid_box_t boxes[PN_SPINES_PER_ROW];int sources[PN_SPINES_PER_ROW];
    size_t count=land_home_spine_boxes(page,boxes,sources);
    for(size_t i=0;i<count;i++){
        grid_box_t b=boxes[i];
        if(x>=b.x-2 && x<b.x+b.w+2 && y>=b.y && y<b.y+b.h+6)return (int)i;
    }
    return -1;
}

/// 计算横屏书库 2 层 × 12 本木书脊搁板的精确矩形（每层 1 展开封面 + 11 书脊，绘制与命中共用）。
/// Compute exact rectangles for landscape Library 2-tier x 12-book wood spine shelves (shared by paint and hit test).
static size_t land_shelf_spine_boxes(const pn_catalog_page_t *page,grid_box_t boxes[PN_CATALOG_PAGE_MAX],int sources[PN_CATALOG_PAGE_MAX],bool fronts[PN_CATALOG_PAGE_MAX]){
    static const uint8_t row_spines[2][11]={
        {0,2,5,6,7,9,0,5,6,2,7},
        {1,2,4,5,7,8,1,4,5,2,8}
    };
    size_t count=page->count<PN_CATALOG_PAGE_MAX?page->count:PN_CATALOG_PAGE_MAX;
    for(unsigned row=0;row<LAND_SPINES_ROWS;row++){
        unsigned first=row*LAND_SPINES_PER_ROW;
        if(first>=count)break;
        unsigned end=first+LAND_SPINES_PER_ROW;
        if(end>count)end=(unsigned)count;
        unsigned front=(row<page->face_count && page->face_indices[row]>=first && page->face_indices[row]<end)
            ?page->face_indices[row]:first+(row?7u:3u);
        if(front>=end)front=end-1u;
        const tier_t *t=&tiers[row];
        int ref_h=native_y(t->foot)-native_y(t->top[0]);
        if(ref_h<1)ref_h=200;
        int tier_y=LAND_SPINE_Y0+(int)row*LAND_SPINE_PITCH;
        int cur_x=0;unsigned sp=0;
        for(unsigned i=first;i<end;i++){
            bool is_front=(i==front);
            fronts[i]=is_front;
            int src=is_front?t->display:row_spines[row][sp++%11u];
            sources[i]=src;
            int w=is_front?134:76+(int)(((i+row)*5u)%10u);
            int orig_h=native_y(t->foot)-native_y(t->top[src]);
            int h=LAND_SPINE_BOOK_H*orig_h/ref_h;
            if(h>LAND_SPINE_BOOK_H)h=LAND_SPINE_BOOK_H;
            if(h<150)h=150;
            boxes[i]=(grid_box_t){cur_x,tier_y+(LAND_SPINE_BOOK_H-h),w,h};
            cur_x+=w+(is_front?14:8);
        }
        cur_x-=(end-1u==front)?14:8;
        int x0=LAND_SPINE_X+(LAND_SPINE_W-cur_x)/2;
        if(x0<LAND_SPINE_X+8)x0=LAND_SPINE_X+8;
        for(unsigned i=first;i<end;i++)boxes[i].x+=x0;
    }
    return count;
}

static pn_status_t land_shelf_spines_render(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,
    const pn_shelf_covers_t *covers,const pn_shelf_options_t *o,int selected){
    grid_box_t boxes[PN_CATALOG_PAGE_MAX];int sources[PN_CATALOG_PAGE_MAX];bool fronts[PN_CATALOG_PAGE_MAX];
    size_t count=land_shelf_spine_boxes(page,boxes,sources,fronts);
    for(unsigned row=0;row<LAND_SPINES_ROWS;row++){
        if(row*LAND_SPINES_PER_ROW>=count)break;
        int ty=LAND_SPINE_Y0+(int)row*LAND_SPINE_PITCH;
        binding_blit(frame,(grid_box_t){0,ART_H+(int)row*PLATE_H+PLATE_HEAD-4,ART_W,PLATE_H-PLATE_HEAD+4},
            (grid_box_t){LAND_SPINE_X,ty+LAND_SPINE_BOOK_H-2,LAND_SPINE_W,LAND_SPINE_LEDGE_H});
    }
    pn_status_t s=PN_OK;
    for(size_t i=0;i<count && s==PN_OK;i++){
        const pn_catalog_item_t *item=&page->items[i];
        s=land_binding_draw_one(item,covers,fronts[i]?pn_shelf_item_cover_slot(page,i):i,(unsigned)(i/LAND_SPINES_PER_ROW),sources[i],fronts[i],
            boxes[i],font,frame,(int)i==selected,pn_favorites_contains(o->favorite_items,item->path),o);
    }
    return s;
}

static int land_shelf_spines_hit(const pn_catalog_page_t *page,int x,int y){
    grid_box_t boxes[PN_CATALOG_PAGE_MAX];int sources[PN_CATALOG_PAGE_MAX];bool fronts[PN_CATALOG_PAGE_MAX];
    size_t count=land_shelf_spine_boxes(page,boxes,sources,fronts);
    for(size_t i=0;i<count;i++){
        grid_box_t b=boxes[i];
        if(x>=b.x-3 && x<b.x+b.w+3 && y>=b.y && y<b.y+b.h+8)return (int)i;
    }
    return -1;
}
