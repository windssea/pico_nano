/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：流式正文有界分页，动态行基线和语义翻页锚点。
 * English: bounded streaming body pagination with dynamic line baselines and semantic page anchors.
 * 冻结：全资源校验前节点暂定；不提交显示/位置，不隐藏未接入图片能力。
 * Frozen: nodes are provisional before full-resource verification; no display/location commits or hidden image-capability omissions.
 */
#include "pn_profile.h"
#include "pn_epub_page.h"
#include <limits.h>
#include <string.h>
// 仅限制候选的自有缓冲，扩容时新旧块同时计费。/ Bound owned candidate buffers, charging both blocks during growth.
static bool candidate_room(const pn_epub_page_t *page,size_t bytes){
    if(!page->candidate_limit)return true;
    size_t used=pn_alloc_size(page->nodes)+pn_alloc_size(page->images)+pn_alloc_size(page->links);
    return used<=page->candidate_limit && bytes+pn_alloc_overhead()<=page->candidate_limit-used;
}
pn_status_t pn_epub_page_reserve(pn_epub_page_t *page,pn_pool_t *pool,size_t nodes,size_t images){
    if(!page || !pool || (page->owner && page->owner!=pool) || (!page->owner && (page->nodes || page->images)))return PN_INVALID;
    if(nodes>PN_PAGE_GLYPHS_MAX || images>PN_EPUB_PAGE_IMAGES_MAX)return PN_LIMIT;
    if(nodes>page->capacity){
        if(!candidate_room(page,nodes*sizeof(pn_epub_page_node_t)))return PN_NO_MEMORY;
        pn_epub_page_node_t *next=pn_alloc_tagged(pool,PN_MEM_LAYOUT,nodes*sizeof *next);if(!next)return PN_NO_MEMORY;
        if(page->count)memcpy(next,page->nodes,page->count*sizeof *next);
        pn_free(page->nodes);page->nodes=next;page->capacity=nodes;}
    page->owner=pool;
    if(images>page->image_capacity){
        if(!candidate_room(page,images*sizeof(pn_epub_page_image_t)))return PN_NO_MEMORY;
        pn_epub_page_image_t *next=pn_alloc_tagged(pool,PN_MEM_LAYOUT,images*sizeof *next);if(!next)return PN_NO_MEMORY;
        if(page->image_count)memcpy(next,page->images,page->image_count*sizeof *next);
        pn_free(page->images);page->images=next;page->image_capacity=images;}
    return PN_OK;
}
void pn_epub_page_release(pn_epub_page_t *page){if(page && page->owner){pn_free(page->nodes);pn_free(page->images);pn_free(page->links);*page=(pn_epub_page_t){0};}}
static pn_status_t reserve_links(pn_epub_page_t *page,size_t need){
    if(need<=page->link_capacity)return PN_OK;
    if(!page->owner || need>PN_EPUB_PAGE_LINKS_MAX)return PN_LIMIT;
    size_t cap=page->link_capacity?page->link_capacity*2u:4u;
    if(cap<need)cap=need;
    if(cap>PN_EPUB_PAGE_LINKS_MAX)cap=PN_EPUB_PAGE_LINKS_MAX;
    if(!candidate_room(page,cap*sizeof(pn_epub_page_link_t)))return PN_NO_MEMORY;
    pn_epub_page_link_t *next=pn_alloc_tagged(page->owner,PN_MEM_LAYOUT,cap*sizeof *next);
    if(!next)return PN_NO_MEMORY;
    if(page->link_count)memcpy(next,page->links,page->link_count*sizeof *next);
    pn_free(page->links);page->links=next;page->link_capacity=cap;
    return PN_OK;
}
#define PN_CAND_MAX 64u ///< 短段候选标题缓冲上限 / Maximum buffered events for a candidate heading block
typedef struct {
    pn_xhtml_event_t event;
    uint64_t order;
} cand_event_t;
typedef struct {
    bool open; ///< 正在缓冲无标题标签段落以判断是否为章节标题 / Buffering a non-<h*> block to test for a chapter heading
    bool promoted; ///< 超长候选段已确认以章号开头，余下事件直接按标题处理 / Long numbered candidate confirmed; stream remaining events as heading
    uint64_t element; ///< 候选块的打开元素ID，0表示由窗口跳过open后接续 / Opening element ID, or 0 when resumed after skipped open
    uint16_t count,text; ///< 已缓冲事件数与非换行标量数 / Buffered event and non-newline scalar counts
    cand_event_t events[PN_CAND_MAX];
} cand_state_t;
typedef struct {
    pn_epub_page_t *page;const pn_layout_t *layout;const pn_epub_measure_t *measure;const pn_xhtml_position_t *start,*stop;const char *path;cand_state_t *cand;uint64_t order;bool stop_seen;
    bool wide_heading;pn_epub_metrics_t opening_metrics;
    int band_y,press_lead,press_line;
    int press_bottom; ///< 末行下方预留的章饰空间 / Ornament space reserved below the last title row
    size_t row;int y,row_ascent,row_height;int32_t x;
    bool active,matched,full,paragraph,has_begin;
    bool in_link,link_note;
    char link_path[PN_ZIP_PATH_MAX],link_fragment[PN_RESOURCE_FRAGMENT_MAX];
    size_t active_link;
} layout_t;
static bool same(const pn_xhtml_position_t *a,const pn_xhtml_position_t *b){
    return a->kind==b->kind && a->element==b->element && a->run==b->run && a->offset==b->offset;
}
static bool wide_glyph(uint32_t c){return (c>=0x2e80 && c<=0x9fff) || (c>=0xf900 && c<=0xfaff) || (c>=0xfe30 && c<=0xfe6f) || (c>=0xff00 && c<=0xffef) || (c>=0x20000 && c<=0x2fa1f) || (c>=0x2010 && c<=0x203f);}
static int height(layout_t *l,const pn_epub_metrics_t *m){
    int h=m->line_height?m->line_height:l->layout->line_height;
    if(h<m->ascent+m->descent)h=m->ascent+m->descent;
    return h;
}
static pn_chapter_insets_t node_insets(layout_t *l,const pn_epub_page_node_t *n){
    if(n->style.component){
        int spare=n->style.component<=PN_BC_BUBBLE_R?l->layout->width/4:0;
        return (pn_chapter_insets_t){.left=24,.right=24+spare};
    }
    if(n->wide_heading){
        int top=l->y-l->band_y+(n->heading_start?l->press_lead:0);
        return pn_chapter_flow_row(l->layout->chapter_style,l->layout->width,top,l->press_line);
    }
    return pn_chapter_row_insets(n->style.heading?l->layout->chapter_style:0,l->layout->width,false);
}
static void recompute(layout_t *l,size_t end,bool reposition){
    l->row_ascent=0;l->row_height=0;
    if(reposition)l->x=l->row<end && (l->page->nodes[l->row].style.heading || l->page->nodes[l->row].style.component)?node_insets(l,&l->page->nodes[l->row]).left*64:0;
    int descent=0;
    for(size_t i=l->row;i<end;i++){
        pn_epub_page_node_t *n=&l->page->nodes[i];if(reposition){n->x_64=l->x;l->x+=(n->image_index==UINT_MAX)?pn_layout_tracked_advance(n->metrics.advance_64,l->layout->letter_spacing_64):n->metrics.advance_64;}
        if(n->metrics.ascent>l->row_ascent)l->row_ascent=n->metrics.ascent;
        if(n->metrics.descent>descent)descent=n->metrics.descent;
        int h=height(l,&n->metrics);if(h>l->row_height)l->row_height=h;
    }
    if(l->row_height<l->row_ascent+descent)l->row_height=l->row_ascent+descent;
}
/// 自动折行的普通正文行两端对齐，排除居中/右对齐/预格式化/标题与含图行。
/// Full-justify automatically wrapped body lines, excluding centered/right/preformatted/heading/illustrated rows.
static void justify_row(layout_t *l,size_t end){
    pn_epub_page_node_t *nodes=l->page->nodes;
    if(end<=l->row+1)return;
    pn_xhtml_align_t align=nodes[l->row].style.align;
    if(align==PN_XHTML_ALIGN_CENTER || align==PN_XHTML_ALIGN_RIGHT || nodes[l->row].style.pre || nodes[l->row].style.heading)return;
    for(size_t i=l->row;i<end;i++)if(nodes[i].image_index!=UINT_MAX || nodes[i].style.pre)return;
    size_t vis_end=end;
    while(vis_end>l->row && (nodes[vis_end-1].codepoint==' ' || nodes[vis_end-1].codepoint==9 || nodes[vis_end-1].codepoint==10 || nodes[vis_end-1].metrics.advance_64<=0))vis_end--;
    if(vis_end<=l->row+1)return;
    size_t first=l->row,last=vis_end-1;
    while(first<last && (nodes[first].codepoint==' ' || nodes[first].codepoint==9 || nodes[first].codepoint==0x3000 || nodes[first].metrics.advance_64<=0))first++;
    if(first>=last)return;
    int32_t line_right=nodes[last].x_64+nodes[last].metrics.advance_64;
    int32_t extra=l->layout->width*64-line_right;
    if(extra<=0 || extra>l->layout->width*32)return;
    bool has_wide=false;
    for(size_t i=first;i<=last;i++)if(nodes[i].metrics.advance_64>0 && wide_glyph(nodes[i].codepoint)){has_wide=true;break;}
    size_t gaps=0,prev_idx=first;
    for(size_t i=first+1;i<=last;i++){
        if(nodes[i].metrics.advance_64<=0)continue;
        uint32_t prev=nodes[prev_idx].codepoint,curr=nodes[i].codepoint;
        if(has_wide?!(pn_layout_word_char(prev) && pn_layout_word_char(curr)):(prev==' ' || prev==9))gaps++;
        prev_idx=i;
    }
    if(!gaps)return;
    size_t seen=0;
    prev_idx=first;
    for(size_t i=first+1;i<=last;i++){
        if(nodes[i].metrics.advance_64>0){
            uint32_t prev=nodes[prev_idx].codepoint,curr=nodes[i].codepoint;
            if(has_wide?!(pn_layout_word_char(prev) && pn_layout_word_char(curr)):(prev==' ' || prev==9))seen++;
            prev_idx=i;
        }
        if(seen)nodes[i].x_64+=(int32_t)(((int64_t)extra*(int64_t)seen+(int64_t)gaps/2)/(int64_t)gaps);
    }
}
static void baselines(layout_t *l,size_t end,bool wrapped){
    if(end==l->row)return;
    if(wrapped && !l->page->nodes[l->row].style.component)justify_row(l,end);
    pn_epub_page_node_t *nodes=l->page->nodes;int32_t edge=0;
    for(size_t i=l->row;i<end;i++){int32_t right=nodes[i].x_64+nodes[i].metrics.advance_64;if(right>edge)edge=right;}
    int right=nodes[l->row].style.heading?node_insets(l,&nodes[l->row]).right:0;
    int32_t shift=(l->layout->width-right)*64-edge;
    pn_xhtml_align_t align=nodes[l->row].style.align;
    unsigned role=nodes[l->row].style.component;
    if(role){
        align=(role==PN_BC_NAME_R || role==PN_BC_BUBBLE_R)?PN_XHTML_ALIGN_RIGHT:PN_XHTML_ALIGN_LEFT;
        shift-=24*64;
    }
    uint8_t heading_align=pn_chapter_alignment(l->layout->chapter_style,l->layout->chapter_align);
    if(nodes[l->row].style.heading && heading_align){
        align=heading_align==2?PN_XHTML_ALIGN_CENTER:heading_align==3?PN_XHTML_ALIGN_RIGHT:PN_XHTML_ALIGN_LEFT;
    }
    if(align==PN_XHTML_ALIGN_CENTER)shift/=2;
    else if(align!=PN_XHTML_ALIGN_RIGHT)shift=0;
    for(size_t i=l->row;i<end;i++){nodes[i].baseline=l->y+l->row_ascent;nodes[i].x_64+=shift;}
}
static void next(layout_t *l,const pn_xhtml_position_t *position,size_t keep,uint64_t order){
    l->full=true;l->page->has_next=true;l->page->next=*position;l->page->next_order=order;l->page->count=keep;
    size_t images=0;for(size_t i=0;i<keep;i++)if(l->page->nodes[i].image_index!=UINT_MAX && images<=l->page->nodes[i].image_index)images=l->page->nodes[i].image_index+1;
    l->page->image_count=images;
    size_t links=0;
    for(size_t i=0;i<l->page->link_count;i++){
        pn_epub_page_link_t *lk=&l->page->links[i];
        if(lk->start_node>=keep)continue;
        if(lk->end_node>keep)lk->end_node=(uint16_t)keep;
        if(lk->end_node>lk->start_node)l->page->links[links++]=*lk;
    }
    l->page->link_count=links;l->active_link=SIZE_MAX;
}
static uint32_t epub_wrap_char(const void *nodes,size_t i){
    const pn_epub_page_node_t *row=nodes;
    return row[i].image_index==UINT_MAX?row[i].codepoint:0;
}
static pn_status_t wrap(layout_t *l,const pn_epub_page_node_t *incoming){
    size_t count=l->page->count,cut=count;
    if(count==l->row)return PN_LIMIT;
    // 从短题切换时，已有字形可能进入新侧饰区域；把整个越界后缀带到下一行。/ A mode change can move buffered glyphs into side art; carry the whole overflowing suffix forward.
    if(l->page->nodes[l->row].wide_heading){
        pn_chapter_insets_t box=node_insets(l,&l->page->nodes[l->row]);
        int32_t limit=(l->layout->width-box.right)*64;
        for(size_t i=l->row;i<count;i++)if(l->page->nodes[i].x_64+l->page->nodes[i].metrics.advance_64>limit){cut=i;break;}
        if(cut==l->row)return PN_LIMIT;
    }
    uint32_t following=cut<count?epub_wrap_char(l->page->nodes,cut):epub_wrap_char(incoming,0);
    cut=pn_layout_wrap_cut(l->page->nodes,l->row,cut,following,epub_wrap_char);
    if(l->page->nodes[l->row].wide_heading){
        size_t limit=cut;
        for(size_t i=l->row;i<limit;i++){
            pn_epub_page_node_t *n=&l->page->nodes[i];
            if(n->x_64>=l->layout->width*20 && pn_chapter_phrase_break(l->layout->chapter_style,n->codepoint))cut=i+1;
        }
    }
    recompute(l,cut,false);baselines(l,cut,true);l->y+=l->row_height;l->row=cut;
    recompute(l,count,true);
    if(l->row_height && l->y+l->row_height+l->press_bottom>l->layout->height){pn_xhtml_position_t at=l->page->nodes[cut].position;next(l,&at,cut,l->page->nodes[cut].source_order);}
    return PN_OK;
}
static void line_end_ex(layout_t *l,bool blank,int gap,bool wrapped){
    if(l->page->count>l->row){recompute(l,l->page->count,false);baselines(l,l->page->count,wrapped);l->y+=l->row_height+gap+(blank?0:l->press_bottom);}
    else if(blank)l->y+=l->layout->line_height;
    if(!blank)l->press_bottom=0;
    l->row=l->page->count;l->x=0;l->row_height=0;l->row_ascent=0;
}
static void line_end(layout_t *l,bool blank,int gap){line_end_ex(l,blank,gap,false);}
static pn_status_t metric_valid(layout_t *l,const pn_epub_metrics_t *m){
    if(m->advance_64<0 || m->ascent<0 || m->descent<0 || m->ascent>4096 || m->descent>4096 || m->line_height<0 || m->line_height>4096 || m->pixels<0 || m->pixels>128)return PN_INVALID;
    if(m->advance_64>l->layout->width*64 || height(l,m)>l->layout->height)return PN_LIMIT;
    return PN_OK;
}
static int dimension(pn_xhtml_length_t length,int available){
    if(!length.value)return 0;
    uint64_t v=length.percent?(uint64_t)length.value*(unsigned)available/100000:length.value/1000;
    return v<1?1:v>4096?4096:(int)v;
}
static void image_geometry(const pn_xhtml_style_t *style,int available_w,int available_h,int *w,int *h){
    int width=dimension(style->width,available_w),height=dimension(style->height,available_h);
    int maxw=dimension(style->max_width,available_w),maxh=dimension(style->max_height,available_h);
    int bound_w=width?width:(height?4096:*w),bound_h=height?height:(width?4096:*h);
    if(bound_w>available_w)bound_w=available_w;
    if(bound_h>available_h)bound_h=available_h;
    if(maxw && bound_w>maxw)bound_w=maxw;
    if(maxh && bound_h>maxh)bound_h=maxh;
    // 保留纵横比，尺寸均受页边界约束。/ Preserve aspect ratio with both dimensions bounded by the page.
    int original_w=*w,original_h=*h;
    if((int64_t)bound_w*original_h<=(int64_t)bound_h*original_w){*w=bound_w;*h=(int)((int64_t)original_h*bound_w/original_w);}
    else{*h=bound_h;*w=(int)((int64_t)original_w*bound_h/original_h);}
    if(*w<1)*w=1;
    if(*h<1)*h=1;
}
// 在题名首字到来时收起源前缀；保留所有语义节点和链接锚点。/ Fold the prefix when the first subtitle glyph arrives, retaining all semantic and link anchors.
static void press_metrics(layout_t *l,pn_epub_page_node_t *n){
    int base=height(l,&n->metrics);
    pn_press_geometry_t broad=pn_chapter_wide_plate(l->layout->chapter_style);
    pn_chapter_insets_t box=pn_press_opening(n->wide_heading?&broad:pn_press_geometry(l->layout->chapter_style),l->layout->width,n->metrics.ascent,base);
    l->band_y=l->y;l->press_lead=box.top;l->press_line=base;
    n->metrics.ascent+=box.top;
    n->metrics.line_height=base+box.top;
    n->press_bottom=box.bottom;
    l->press_bottom=box.bottom;
}
static void fold_chapter_prefix(layout_t *l,uint32_t incoming,int left){
    pn_epub_page_t *page=l->page;
    size_t start=page->count;
    uint32_t chars[32];
    while(start && page->count-start+1<sizeof chars/sizeof *chars){
        pn_epub_page_node_t *n=&page->nodes[start-1];
        if(!n->style.heading || n->image_index!=UINT_MAX)return;
        start--;
        if(n->heading_start)break;
    }
    size_t count=page->count-start;
    if(!count)return;
    pn_epub_page_node_t *first=&page->nodes[start];
    if(!first->heading_start || pn_chapter_hidden(first->chapter_mark))return;
    if(first->codepoint!=0x7b2c && first->codepoint!='C' && first->codepoint!='c' && first->codepoint!=' ' && first->codepoint!=0x3000)return;
    for(size_t i=0;i<count;i++)chars[i]=first[i].codepoint;
    chars[count]=incoming;
    uint16_t mark=0;
    if(pn_chapter_prefix(chars,count+1,&mark)!=count){
        if(l->layout->chapter_style>PN_CHAPTER_RAIL)first->chapter_mark=mark;
        return;
    }
    if(l->layout->chapter_style<=PN_CHAPTER_RAIL){
        // 显示原文的款式在题名前换行，保留章号字形与锚点。/ Break before the subtitle while retaining every visible ordinal glyph and anchor.
        line_end(l,false,0);return;
    }
    if(start<l->row){
        l->y=first->baseline-first->metrics.ascent;l->row=start;
    }
    if(first->wide_heading && first->heading_start){
        // 超长原文章号本身不应让短题名误选整栏。/ Measure the subtitle independently of a long printed ordinal.
        l->wide_heading=false;first->wide_heading=false;
        first->metrics=l->opening_metrics;press_metrics(l,first);
        left=pn_chapter_row_insets(l->layout->chapter_style,l->layout->width,false).left;
    }
    for(size_t i=0;i<count;i++){
        first[i].wide_heading=l->wide_heading;
        first[i].chapter_mark=i?PN_CHAPTER_PREFIX:mark;
        first[i].metrics.advance_64=0;first[i].x_64=left*64;
    }
    recompute(l,page->count,false);
    l->x=left*64;
}
static pn_chapter_insets_t row_insets(layout_t *l,const pn_epub_page_node_t *incoming){
    const pn_epub_page_node_t *first=l->row<l->page->count?&l->page->nodes[l->row]:incoming;
    return node_insets(l,first);
}
static pn_status_t item(layout_t *l,const pn_xhtml_event_t *event,bool paragraph,uint64_t order){
    pn_epub_page_t *p=l->page;if(l->full)return PN_OK;
    if(l->y>=l->layout->height){next(l,&event->position,p->count,order);return PN_OK;}
    pn_epub_page_node_t node={.source_order=order,.heading_start=(event->kind!=PN_XHTML_IMAGE) && (paragraph || (!p->count && pn_press_geometry(l->layout->chapter_style))) && event->style.heading,.position=event->position,.style=event->style,.codepoint=event->codepoint,.image_index=UINT_MAX};
    // 组件只收窄横排文字行，图片、标题和窄栏保留原路径。/ Only narrow horizontal text rows, leaving images, headings and narrow panes alone.
    if(!l->layout->components || event->kind!=PN_XHTML_TEXT || node.style.pre || node.style.heading ||
       node.style.component<PN_BC_NAME || l->layout->width<200)node.style.component=0;
    if(p->count>l->row && node.style.component!=p->nodes[l->row].style.component)
        line_end(l,false,0);
    bool plate_heading=node.style.heading && pn_press_geometry(l->layout->chapter_style);
    if(plate_heading && node.heading_start)l->wide_heading=!paragraph;
    node.wide_heading=plate_heading && l->wide_heading;
    pn_epub_page_image_t image={0};pn_status_t status;
    pn_chapter_insets_t inset=row_insets(l,&node);
    int content_width=l->layout->width-inset.left-inset.right;
    if(content_width<1)return PN_LIMIT;
    if(event->kind==PN_XHTML_IMAGE){
        if(!l->measure->image)return PN_UNSUPPORTED;
        if(p->image_count==PN_EPUB_PAGE_IMAGES_MAX){
            // 当前页收束，下一页从同一图片事件开始。/ Finish the current page and resume at this image.
            line_end(l,false,0);
            next(l,&event->position,p->count,order);
            return PN_OK;
        }
        if(p->image_count>=p->image_capacity && p->owner){size_t cap=p->image_capacity?p->image_capacity*2:2;if(cap>PN_EPUB_PAGE_IMAGES_MAX)cap=PN_EPUB_PAGE_IMAGES_MAX;status=pn_epub_page_reserve(p,p->owner,p->capacity,cap);if(status!=PN_OK)return status;}
        if(!p->images || p->image_count>=p->image_capacity)return PN_LIMIT;
        // 段首图片与文字同样占用缩进，测量前扣除该空间，不能对空行反复wrap。/ Paragraph-leading images consume indent like text; reserve it before measurement instead of wrapping an empty row forever.
        int available_w=content_width;
        if(p->count==l->row && paragraph && !node.style.pre && !node.style.heading)available_w-=l->layout->indent;
        status=l->measure->image(l->measure->ctx,event->value,available_w,l->layout->height,&image.width,&image.height);if(status!=PN_OK)return status;
        if(image.width<1 || image.height<1 || image.width>l->layout->width || image.height>l->layout->height)return PN_LIMIT;
        image_geometry(&event->style,available_w,l->layout->height,&image.width,&image.height);
        // 脚注标记内的小图标（如多看/微信读书 80x80 注释图标）缩至与行高协调的内联角标尺寸，避免撑开行距。
        // Clamp small footnote-marker icon images inside noteref/sup links to a proportional inline icon size.
        if(((l->in_link && l->link_note) || event->style.sup) && image.width<=128 && image.height<=128){
            int max_icon=l->layout->line_height*2/3;
            if(max_icon<20)max_icon=20;
            if(max_icon>36)max_icon=36;
            if(image.width>max_icon || image.height>max_icon){
                if(image.width>=image.height){image.height=image.height*max_icon/image.width;image.width=max_icon;}
                else{image.width=image.width*max_icon/image.height;image.height=max_icon;}
                if(image.width<1)image.width=1;
                if(image.height<1)image.height=1;
            }
        }
        if(strlen(event->value)>=sizeof image.path)return PN_LIMIT;
        strcpy(image.path,event->value);
        // 商业 EPUB 脚注图标的 alt 常放完整注释文本；按 UTF-8 边界安全截断，避免整章报 PN_LIMIT。
        // Commercial EPUB footnote icons often put the full footnote in alt; truncate cleanly on a UTF-8 boundary instead of failing the chapter.
        size_t alt_len=strlen(event->alt);
        if(alt_len>=sizeof image.alt){
            alt_len=sizeof image.alt-1;
            while(alt_len>0 && (((unsigned char)event->alt[alt_len]&0xC0u)==0x80u))alt_len--;
        }
        memcpy(image.alt,event->alt,alt_len);image.alt[alt_len]=0;
        node.image_index=(unsigned)p->image_count;
        node.metrics=(pn_epub_metrics_t){.advance_64=image.width*64,.ascent=image.height,.line_height=image.height};
    }else{
        status=l->measure->glyph(l->measure->ctx,node.codepoint,&node.style,&node.metrics);if(status!=PN_OK)return status;
    }
    if(node.style.heading && !node.heading_start && event->kind==PN_XHTML_TEXT &&
       l->layout->chapter_style<=PN_CHAPTER_RAIL && (l->layout->chapter_style==PN_CHAPTER_RAIL || l->layout->chapter_style_txt))
        fold_chapter_prefix(l,node.codepoint,inset.left);
    if(node.style.heading && l->layout->chapter_style>PN_CHAPTER_RAIL){
        const pn_press_geometry_t *plate=pn_press_geometry(l->layout->chapter_style);
        if(node.heading_start)node.chapter_mark=PN_CHAPTER_PLAIN_START;
        if(!node.heading_start && event->kind==PN_XHTML_TEXT){
            fold_chapter_prefix(l,node.codepoint,inset.left);node.wide_heading=l->wide_heading;inset=row_insets(l,&node);
        }
        if(plate && node.heading_start){
            l->opening_metrics=node.metrics;press_metrics(l,&node);inset=row_insets(l,&node);
        }else if(!plate){
            int top=node.heading_start?inset.top:0;
            node.metrics.line_height=height(l,&node.metrics)+top+inset.bottom;
            node.metrics.ascent+=top;node.metrics.descent+=inset.bottom;
        }
    }
    status=metric_valid(l,&node.metrics);if(status!=PN_OK)return status;
    if(node.style.component){
        int h=height(l,&node.metrics);
        if(h+12>l->layout->height || node.metrics.advance_64>content_width*64){
            if(p->count>l->row)line_end(l,false,0);
            node.style.component=0;inset=row_insets(l,&node);
        }else{
            node.metrics.ascent+=6;node.metrics.descent+=6;node.metrics.line_height=h+12;
            node.style.component_start=paragraph;
        }
    }
    if(p->count==l->row){
        if(node.style.heading || node.style.component)l->x=inset.left*64;
        else if(paragraph && !node.style.pre && !node.style.heading)l->x=l->layout->indent*64;
    }
    if(plate_heading && !node.wide_heading && l->x>(l->layout->width-inset.right)*64-node.metrics.advance_64){
        // 源流首次超出短题栏时重排尚未提交的首行，随后按整栏分页。/ Reflow the uncommitted opener once, then paginate every title row at full width.
        pn_epub_page_node_t *first=l->row<p->count?&p->nodes[l->row]:&node;
        if(first->heading_start){
            l->wide_heading=true;node.wide_heading=true;
            for(size_t i=l->row;i<p->count;i++)p->nodes[i].wide_heading=true;
            first->metrics=l->opening_metrics;
            if(pn_chapter_hidden(first->chapter_mark))first->metrics.advance_64=0;
            press_metrics(l,first);recompute(l,p->count,true);inset=row_insets(l,&node);
            if(l->row==p->count)l->x=inset.left*64;
        }
    }
    if(node.metrics.advance_64>(l->layout->width-inset.left-inset.right)*64)return PN_LIMIT;
    int32_t right=(l->layout->width-inset.right)*64;
    if(!node.style.pre && p->count>l->row && l->x>right-node.metrics.advance_64 &&
       pn_layout_hang_space(epub_wrap_char(p->nodes,p->count-1),epub_wrap_char(&node,0))){
        if(l->x>right)l->x=right;
        node.metrics.advance_64=right-l->x;
    }
    while(l->x>(l->layout->width-inset.right)*64-node.metrics.advance_64){
        status=wrap(l,&node);if(status!=PN_OK || l->full)return status;
        inset=row_insets(l,&node);
        if(p->count==l->row)l->x=inset.left*64;
    }
    int ascent=l->row_ascent>node.metrics.ascent?l->row_ascent:node.metrics.ascent;
    int h=l->row_height>height(l,&node.metrics)?l->row_height:height(l,&node.metrics);
    int descent=node.metrics.descent;for(size_t i=l->row;i<p->count;i++)if(p->nodes[i].metrics.descent>descent)descent=p->nodes[i].metrics.descent;
    if(h<ascent+descent)h=ascent+descent;
    if(l->y+h+l->press_bottom>l->layout->height){
        if(l->row==0 && l->y==0)return PN_LIMIT;
        if(p->count>l->row){pn_xhtml_position_t at=p->nodes[l->row].position;next(l,&at,l->row,p->nodes[l->row].source_order);}else next(l,&event->position,p->count,order);
        return PN_OK;
    }
    if(p->count==p->capacity && p->owner && p->capacity<PN_PAGE_GLYPHS_MAX){size_t cap=p->capacity*2;if(cap>PN_PAGE_GLYPHS_MAX)cap=PN_PAGE_GLYPHS_MAX;status=pn_epub_page_reserve(p,p->owner,cap,p->image_capacity);if(status!=PN_OK)return status;}
    if(p->count==p->capacity)return PN_LIMIT;
    if(node.image_index!=UINT_MAX)p->images[p->image_count++]=image;
    node.x_64=l->x;p->nodes[p->count++]=node;l->x+=(node.image_index==UINT_MAX)?pn_layout_tracked_advance(node.metrics.advance_64,l->layout->letter_spacing_64):node.metrics.advance_64;l->row_ascent=ascent;l->row_height=h;
    if(l->in_link && (p->owner || p->link_capacity)){
        if(l->active_link==SIZE_MAX){
            if(p->link_count<PN_EPUB_PAGE_LINKS_MAX && reserve_links(p,p->link_count+1)==PN_OK){
                pn_epub_page_link_t *lk=&p->links[p->link_count];
                strcpy(lk->path,l->link_path);strcpy(lk->fragment,l->link_fragment);
                lk->start_node=(uint16_t)(p->count-1);lk->end_node=(uint16_t)p->count;
                lk->is_note=l->link_note || node.style.sup;
                l->active_link=p->link_count++;
            }
        }else if(l->active_link<p->link_count){
            p->links[l->active_link].end_node=(uint16_t)p->count;
            if(node.style.sup)p->links[l->active_link].is_note=true;
        }
    }
    if(!l->has_begin){p->begin=node.position;p->begin_order=node.source_order;l->has_begin=true;}
    return PN_OK;
}
static pn_status_t process_event(layout_t *l,const pn_xhtml_event_t *event,uint64_t order){
    if(event->kind==PN_XHTML_LINK_OPEN){
        if(event->value && strlen(event->value)<sizeof l->link_path && (!event->alt || strlen(event->alt)<sizeof l->link_fragment)){
            l->in_link=true;l->link_note=event->block!=PN_XHTML_NO_BLOCK;
            strcpy(l->link_path,event->value);strcpy(l->link_fragment,event->alt?event->alt:"");
            l->active_link=SIZE_MAX;
        }
    }else if(event->kind==PN_XHTML_LINK_CLOSE){
        l->in_link=false;l->active_link=SIZE_MAX;
    }
    if(!l->active && ((l->start->kind==PN_XHTML_ELEMENT && event->position.element==l->start->element) || same(l->start,&event->position))){l->active=true;l->matched=true;}
    if(l->stop && !l->stop_seen && same(l->stop,&event->position)){
        if(!l->active)return PN_INVALID;
        l->stop_seen=true;
        if(l->active && !l->full){line_end_ex(l,false,0,event->kind==PN_XHTML_TEXT || event->kind==PN_XHTML_IMAGE);next(l,&event->position,l->page->count,order);}
        return PN_OK;
    }
    if(l->layout->comic){
        if(!l->active || l->full || event->kind!=PN_XHTML_IMAGE)return PN_OK;
        if(l->page->image_count){
            line_end(l,false,0);
            next(l,&event->position,l->page->count,order);
            return PN_OK;
        }
        return item(l,event,false,order);
    }
    bool paragraph=l->paragraph;
    if(event->kind==PN_XHTML_BLOCK_OPEN || event->kind==PN_XHTML_BREAK)l->paragraph=true;
    // 标题内的前导小图标不应吞掉后续标题首字的 heading_start。/ A leading icon inside a heading must not consume heading_start from the title text that follows.
    bool indent_space=paragraph && l->layout->indent && !event->style.pre && !event->style.heading &&
        event->kind==PN_XHTML_TEXT && (event->codepoint==' ' || event->codepoint==9 || event->codepoint==0xa0 || event->codepoint==0x3000);
    if((event->kind==PN_XHTML_TEXT && !indent_space) || (event->kind==PN_XHTML_IMAGE && !event->style.heading))l->paragraph=false;
    if(!l->active || l->full)return PN_OK;
    if(event->kind==PN_XHTML_BLOCK_OPEN){line_end(l,false,0);return PN_OK;}
    if(event->kind==PN_XHTML_BLOCK_CLOSE){
        int gap=event->block==PN_XHTML_CONTAINER?0:l->layout->paragraph_gap;
        if(l->page->count>l->row && l->page->nodes[l->row].style.component)
            gap=l->page->nodes[l->row].style.component>=PN_BC_HEADER?6:10;
        if(gap && l->page->count>l->row && l->page->nodes[l->row].style.heading && l->layout->chapter_gap){
            if(l->layout->chapter_gap==1)gap/=2;
            else if(l->layout->chapter_gap==2)gap=gap*3/2;
            else if(l->layout->chapter_gap==3)gap*=2;
        }
        line_end(l,false,gap);return PN_OK;
    }
    if(event->kind==PN_XHTML_BREAK || (event->kind==PN_XHTML_TEXT && event->codepoint==10)){
        if(l->y+l->layout->line_height>l->layout->height){next(l,&event->position,l->page->count,order);return PN_OK;}
        if(!l->has_begin){l->page->begin=event->position;l->page->begin_order=order;l->has_begin=true;}line_end(l,true,0);return PN_OK;
    }
    if(event->kind==PN_XHTML_TEXT || event->kind==PN_XHTML_IMAGE){
        if(indent_space)return PN_OK;
        return item(l,event,paragraph,order);
    }
    return PN_OK;
}
static bool cand_matches(const layout_t *l){
    const cand_state_t *c=l->cand;
    if(!c || !c->text)return false;
    uint32_t cps[PN_CAND_MAX];size_t n=0;
    for(uint16_t i=0;i<c->count && n<PN_CAND_MAX;i++){
        if(c->events[i].event.kind==PN_XHTML_TEXT && c->events[i].event.codepoint!=10)cps[n++]=c->events[i].event.codepoint;
    }
    if(!n)return false;
    if(pn_text_is_chapter_line(cps,n))return true;
    return l->measure->heading_match && l->path && *l->path && l->measure->heading_match(l->measure->ctx,l->path,cps,n);
}
static pn_status_t flush_cand(layout_t *l,bool promote){
    cand_state_t *c=l->cand;
    if(!c)return PN_OK;
    uint16_t n=c->count;
    c->open=false;c->count=0;c->text=0;
    for(uint16_t i=0;i<n;i++){
        pn_xhtml_event_t ev=c->events[i].event;
        if(promote){
            if(ev.kind==PN_XHTML_BLOCK_OPEN)ev.block=PN_XHTML_HEADING;
            ev.style.heading=1;ev.style.bold=true;
        }
        pn_status_t s=process_event(l,&ev,c->events[i].order);
        if(s!=PN_OK)return s;
    }
    return PN_OK;
}
static pn_status_t consume(void *ctx,const pn_xhtml_event_t *event){
    layout_t *l=ctx;if(l->order==UINT64_MAX)return PN_LIMIT;uint64_t order=++l->order;
    cand_state_t *c=l->cand;
    if(!c)return process_event(l,event,order);
    if(c->promoted){
        pn_xhtml_event_t promoted=*event;
        promoted.style.heading=1;promoted.style.bold=true;
        if(promoted.kind==PN_XHTML_BLOCK_CLOSE && (!c->element || promoted.position.element==c->element)){
            promoted.block=PN_XHTML_HEADING;c->promoted=false;c->element=0;
            return process_event(l,&promoted,order);
        }
        if(promoted.kind==PN_XHTML_BLOCK_OPEN || promoted.kind==PN_XHTML_IMAGE || promoted.kind==PN_XHTML_LINK_OPEN){
            c->promoted=false;c->element=0;
            return process_event(l,event,order);
        }
        return process_event(l,&promoted,order);
    }
    if(c->open){
        if(event->kind==PN_XHTML_TEXT && event->codepoint!=10){
            if(event->style.heading || event->style.pre || event->style.quote || l->in_link){
                pn_status_t s=flush_cand(l,false);c->element=0;if(s!=PN_OK)return s;
                return process_event(l,event,order);
            }
            if(c->count<PN_CAND_MAX){
                pn_xhtml_event_t staged=*event;staged.value=NULL;staged.alt=NULL;
                c->events[c->count++]=(cand_event_t){staged,order};c->text++;
                return PN_OK;
            }
            bool promote=cand_matches(l);
            pn_status_t s=flush_cand(l,promote);if(s!=PN_OK)return s;
            if(promote){
                c->promoted=true;
                pn_xhtml_event_t promoted=*event;promoted.style.heading=1;promoted.style.bold=true;
                return process_event(l,&promoted,order);
            }
            c->element=0;
            return process_event(l,event,order);
        }
        if(event->kind==PN_XHTML_ANCHOR){
            if(c->count<PN_CAND_MAX){
                pn_xhtml_event_t staged=*event;staged.value=NULL;staged.alt=NULL;
                c->events[c->count++]=(cand_event_t){staged,order};
                return PN_OK;
            }
            pn_status_t s=flush_cand(l,false);c->element=0;if(s!=PN_OK)return s;
            return process_event(l,event,order);
        }
        if(event->kind==PN_XHTML_BLOCK_CLOSE && (!c->element || event->position.element==c->element)){
            bool promote=c->text>0 && cand_matches(l);
            pn_status_t s=flush_cand(l,promote);c->element=0;if(s!=PN_OK)return s;
            pn_xhtml_event_t closing=*event;
            if(promote){closing.block=PN_XHTML_HEADING;closing.style.heading=1;closing.style.bold=true;}
            return process_event(l,&closing,order);
        }
        pn_status_t s=flush_cand(l,false);c->element=0;if(s!=PN_OK)return s;
    }
    if(!l->full && !l->in_link && event->kind==PN_XHTML_BLOCK_OPEN &&
       (event->block==PN_XHTML_PARAGRAPH || event->block==PN_XHTML_CONTAINER) &&
       !(l->layout->components && event->style.component) &&
       !event->style.heading && !event->style.pre && !event->style.quote){
        pn_xhtml_event_t staged=*event;staged.value=NULL;staged.alt=NULL;
        c->open=true;c->promoted=false;c->element=event->position.element;c->count=1;c->text=0;
        c->events[0]=(cand_event_t){staged,order};
        return PN_OK;
    }
    return process_event(l,event,order);
}
static pn_status_t init(pn_pool_t *pool,const char *path,const pn_xhtml_position_t *start,const pn_xhtml_position_t *stop,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page,layout_t **owner){
    if(!page)return PN_INVALID;
    page->valid=false;page->count=0;page->image_count=0;page->link_count=0;page->has_next=false;page->begin_order=page->next_order=0;
    if(!pool || !layout || !measure || !measure->glyph || !page->nodes || !page->capacity || page->capacity>PN_PAGE_GLYPHS_MAX || page->image_capacity>PN_EPUB_PAGE_IMAGES_MAX || (page->image_capacity && !page->images) || layout->width<1 || layout->width>4096 || layout->height<1 || layout->height>4096 || layout->line_height<1 || layout->line_height>layout->height || layout->indent<0 || layout->indent>=layout->width || layout->paragraph_gap<0 || layout->paragraph_gap>4096 || layout->letter_spacing_64<-2048 || layout->letter_spacing_64>4096)return PN_INVALID;
    if(start && (!start->element || (start->kind!=PN_XHTML_ELEMENT && start->kind!=PN_XHTML_TEXT_POSITION) || (start->kind==PN_XHTML_ELEMENT && (start->run || start->offset))))return PN_INVALID;
    if(stop && (!stop->element || (stop->kind!=PN_XHTML_ELEMENT && stop->kind!=PN_XHTML_TEXT_POSITION) || (stop->kind==PN_XHTML_ELEMENT && (stop->run || stop->offset))))return PN_INVALID;
    bool want_cand=layout->chapter_style || layout->chapter_style_txt;
    cand_state_t *cand=want_cand?pn_alloc_tagged(pool,PN_MEM_LAYOUT,sizeof *cand):NULL;
    if(want_cand && !cand)return PN_NO_MEMORY;
    layout_t *l=pn_alloc_tagged(pool,PN_MEM_LAYOUT,sizeof *l);if(!l){pn_free(cand);return PN_NO_MEMORY;}
    if(cand)*cand=(cand_state_t){0};
    *l=(layout_t){.page=page,.layout=layout,.measure=measure,.start=start,.stop=stop,.path=path,.cand=cand,.active=start==NULL,.matched=start==NULL,.paragraph=true,.active_link=SIZE_MAX};*owner=l;return PN_OK;
}
static uint64_t chapter_events(const pn_xhtml_stats_t *s){
    return s->text_codepoints+2*s->blocks+s->images+s->anchors+s->inline_events;
}
static pn_status_t finish_page(layout_t *l,pn_status_t status){
    pn_epub_page_t *page=l->page;
    if(status==PN_OK && l->cand && l->cand->open){bool promote=l->cand->text>0 && cand_matches(l);status=flush_cand(l,promote);l->cand->element=0;}
    if(status==PN_OK){if(!l->full)line_end(l,false,0);if(!l->matched || (l->stop && !l->stop_seen) || (!page->count && !page->has_next) || (l->stop && l->full && !l->has_begin))status=PN_EMPTY;}
    if(status==PN_OK && page->has_next && page->count){
        int first=-1,last=-1,baseline_bottom=0;
        for(size_t i=0;i<page->count;i++){
            pn_epub_page_node_t *n=&page->nodes[i];
            if(n->style.heading || n->image_index!=UINT_MAX || n->style.pre){first=last=-1;continue;}
            if(first<0)first=n->baseline;
            if(last!=n->baseline)baseline_bottom=0;
            last=n->baseline;
            int below=height(l,&n->metrics)-n->metrics.ascent;
            if(below>baseline_bottom)baseline_bottom=below;
        }
        int slack=l->layout->height-last-baseline_bottom-pn_layout_bottom_air(l->layout->line_height);
        if(last>first && slack>0 && slack<=2*l->layout->line_height){
            for(size_t i=0;i<page->count;i++){
                pn_epub_page_node_t *n=&page->nodes[i];
                if(n->baseline>first)n->baseline+=slack*(n->baseline-first)/(last-first);
            }
        }
    }
    if(status==PN_OK)page->valid=true;else{page->count=0;page->image_count=0;page->link_count=0;page->has_next=false;page->valid=false;}
    return status;
}
static pn_status_t finish(layout_t *l,pn_status_t status){status=finish_page(l,status);pn_free(l->cand);pn_free(l);return status;}
/// 冷章仍验证尾部；已验证章只复放到页面及必要stop锚点完成。 / Cold chapters still validate their tails; verified chapters replay only through the page and required stop anchor.
static bool page_done(void *ctx){const layout_t *l=ctx;return l->full && (!l->stop || l->stop_seen);}
/// 窗口复放前回到起点前状态：序号接续，段落标志按最后跳过的流事件推出。/ Before window replay, reset to the pre-start state: continue the order and derive the paragraph flag from the last skipped flow event.
static void page_restart(void *ctx,uint64_t order,const pn_xhtml_event_t *context){
    layout_t *l=ctx;pn_epub_page_t *page=l->page;cand_state_t *cand=l->cand;const char *path=l->path;
    page->count=0;page->image_count=0;page->link_count=0;page->has_next=false;page->begin_order=page->next_order=0;
    *l=(layout_t){.page=page,.layout=l->layout,.measure=l->measure,.start=l->start,.stop=l->stop,.path=path,.cand=cand,.order=order,.active=l->start==NULL,.matched=l->start==NULL,
        .paragraph=!context || context->kind==PN_XHTML_BLOCK_OPEN,.active_link=SIZE_MAX};
    if(cand)*cand=(cand_state_t){.open=context && context->kind==PN_XHTML_BLOCK_OPEN && context->block==PN_XHTML_PARAGRAPH};
}
typedef struct {layout_t *layout;pn_layout_t geometry;pn_epub_measure_t measure;pn_xhtml_position_t start;char path[PN_ZIP_PATH_MAX];pn_xhtml_job_t source;} page_job_t;
void pn_epub_page_job_close(pn_epub_page_job_t *job){
    if(!job || !job->impl)return;
    page_job_t *j=job->impl;job->impl=NULL;pn_xhtml_job_close(&j->source);
    if(j->layout){if(j->layout->page->valid){pn_free(j->layout->cand);pn_free(j->layout);}else (void)finish(j->layout,PN_CANCELLED);}
    pn_free(j);
}
pn_status_t pn_epub_page_job_begin(pn_epub_page_job_t *job,pn_pool_t *pool,pn_epub_t *epub,const char *path,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page){
    if(!job || !pool || !layout || !measure || !path || strlen(path)>=PN_ZIP_PATH_MAX)return PN_INVALID;
    if(job->impl)return PN_BUSY;
    page_job_t *j=pn_alloc_tagged(pool,PN_MEM_LAYOUT,sizeof *j);if(!j)return PN_NO_MEMORY;
    *j=(page_job_t){.geometry=*layout,.measure=*measure};strcpy(j->path,path);if(start)j->start=*start;job->impl=j;
    pn_status_t s=init(pool,j->path,start?&j->start:NULL,NULL,&j->geometry,&j->measure,page,&j->layout);
    if(s==PN_OK)s=pn_xhtml_job_begin(&j->source,pool,epub,path,salt,start,consume,page_done,page_restart,j->layout);
    if(s!=PN_OK)pn_epub_page_job_close(job);
    return s;
}
static pn_status_t page_job_step(pn_epub_page_job_t *job,bool compiler){
    if(!job || !job->impl)return PN_EMPTY;
    page_job_t *j=job->impl;pn_xhtml_stats_t stats;pn_status_t s=compiler?pn_xhtml_job_index_step(&j->source,&stats):pn_xhtml_job_step(&j->source,&stats);
    if(s!=PN_BUSY){
        if(s==PN_OK)j->layout->page->chapter_events=chapter_events(&stats);
        if(compiler && s==PN_OK){s=finish_page(j->layout,s);if(s==PN_OK)return s;}
        pn_xhtml_job_close(&j->source);s=finish(j->layout,s);j->layout=NULL;pn_epub_page_job_close(job);
    }
    return s;
}
pn_status_t pn_epub_page_job_step(pn_epub_page_job_t *job){return page_job_step(job,false);}
pn_status_t pn_epub_page_job_index_step(pn_epub_page_job_t *job){return page_job_step(job,true);}
pn_status_t pn_epub_page_job_index_continue(pn_epub_page_job_t *job){
    if(!job || !job->impl)return PN_EMPTY;
    page_job_t *j=job->impl;pn_epub_page_t *p=j->layout->page;
    if(!p->valid || !p->has_next)return PN_EMPTY;
    pn_status_t s=pn_xhtml_job_index_continue(&j->source,&p->next);if(s!=PN_OK)return s;
    j->start=p->next;j->layout->start=&j->start;p->valid=false;p->begin=p->next=(pn_xhtml_position_t){0};
    // 新页重置几何，语义层按保留的精确记录恢复段落上下文。/ Reset page geometry; semantic replay restores paragraph context from the retained exact record.
    page_restart(j->layout,0,NULL);return PN_OK;
}
pn_status_t pn_epub_page_input(pn_pool_t *pool,const pn_xml_input_t *input,const char *base,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page){
    layout_t *l;pn_status_t status=init(pool,base,start,NULL,layout,measure,page,&l);if(status!=PN_OK)return status;
    pn_xhtml_stats_t stats;status=pn_xhtml_parse_input(pool,input,base,salt,consume,l,&stats);if(status==PN_OK)page->chapter_events=chapter_events(&stats);return finish(l,status);
}
static pn_status_t pn_epub_page_prepare_impl(pn_pool_t *pool,pn_epub_t *epub,const char *path,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page){
    layout_t *l;pn_status_t status=init(pool,path,start,NULL,layout,measure,page,&l);if(status!=PN_OK)return status;
    pn_xhtml_stats_t stats;status=pn_xhtml_parse_window(pool,epub,path,salt,start,consume,page_done,page_restart,l,&stats);if(status==PN_OK)page->chapter_events=chapter_events(&stats);return finish(l,status);
}
pn_status_t pn_epub_page_prepare(pn_pool_t *pool,pn_epub_t *epub,const char *path,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"epub.layout");
    pn_status_t status=pn_epub_page_prepare_impl(pool,epub,path,salt,start,layout,measure,page);pn_profile_end(&span,status);return status;
}

static pn_status_t pn_epub_page_prepare_until_impl(pn_pool_t *pool,pn_epub_t *epub,const char *path,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_xhtml_position_t *stop,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page){
    layout_t *l;pn_status_t status=init(pool,path,start,stop,layout,measure,page,&l);if(status!=PN_OK)return status;
    pn_xhtml_stats_t stats;status=pn_xhtml_parse_window(pool,epub,path,salt,start,consume,page_done,page_restart,l,&stats);if(status==PN_OK)page->chapter_events=chapter_events(&stats);return finish(l,status);
}
pn_status_t pn_epub_page_prepare_until(pn_pool_t *pool,pn_epub_t *epub,const char *path,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_xhtml_position_t *stop,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"epub.layout-until");
    pn_status_t status=pn_epub_page_prepare_until_impl(pool,epub,path,salt,start,stop,layout,measure,page);pn_profile_end(&span,status);return status;
}
