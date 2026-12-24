/* SPDX-License-Identifier: Apache-2.0
 * 单栏正文回翻只缓存页脚绘制前的像素；语义、文件和显示回执仍走原路径。
 * Cache only single-pane body pixels before chrome. Keep the normal semantic, source and display receipts.
 */
#define BACK_BYTES (684u*1216u/2u)
#define BACK_LIMIT (1152u*1024u)
#define BACK_PAGES 8u
typedef struct back_page {
    struct back_page *next; ///< 从新到旧 / Newest first
    pn_epub_reader_anchor_t anchor; ///< 准确首尾位置 / Exact page boundaries
    pn_job_token_t token; ///< 书籍和排版代次 / Book and layout generation
    pn_style_t style; ///< 包括非重排项 / Includes paint-only settings
    int width,pixels; ///< 方向及最后字号 / Orientation and final face size
    unsigned missing; ///< 缺字数 / Missing glyphs
    uint64_t resume_events,resume_end; ///< 续读帧无节点，核对章事件总数与页尾 / Resume frames lack nodes. Match chapter and end orders.
    size_t nodes,images; ///< 实际节点及图片数量 / Laid-out nodes and images
    uint8_t data[]; ///< 每32个字用一张非白掩码 / One non-white mask per 32 words
} back_page_t;
static size_t back_bytes(void *ctx){
    size_t n=0;
    for(back_page_t *b=((app_t *)ctx)->back;b;b=b->next)n+=pn_alloc_size(b);
    return n;
}
static void back_drop(void *ctx){
    app_t *a=ctx;
    while(a->back){back_page_t *b=a->back;a->back=b->next;pn_free(b);}
}
static size_t back_trim(void *ctx,size_t target){
    app_t *a=ctx;
    if(pn_cache_owner_protected(a->pool,&a->back_owner))return 0;
    if(!target)return back_bytes(a);
    size_t freed=0;
    while(a->back && freed<target){
        back_page_t **link=&a->back;
        while((*link)->next)link=&(*link)->next;
        freed+=pn_alloc_size(*link);pn_free(*link);*link=NULL;
    }
    return freed;
}
static bool back_eligible(app_t *a,const pn_frame_t *f){
    return a->bitmap.enabled && bitmap_allowed(a) && !a->style.background && !a->style.background_name[0] &&
        !a->highlight_count && !a->highlight_preview && !a->sheet_paint && !a->bookmark_navigation && !a->has_bookmark_origin &&
        !a->pool->speculative && a->pool->cache_caps[PN_CACHE_GRAY] &&
        f->stride==(size_t)f->width/2 && f->stride*f->height==BACK_BYTES;
}
static bool back_match(const back_page_t *b,const app_t *a,const pn_frame_t *f,const pn_epub_reader_receipt_t *r){
    return b->width==f->width && b->token.session==r->token.session && b->token.generation==r->token.generation &&
        (b->resume_events ? (a->page.valid && b->resume_events==a->page.chapter_events &&
          b->resume_end==(a->page.has_next?a->page.next_order:a->page.chapter_events)) :
          (a->page.valid && b->nodes==a->page.count && b->images==a->page.image_count)) && !memcmp(&b->style,&a->style,sizeof b->style) &&
        b->anchor.has_next==r->anchor.has_next && bitmap_location(&b->anchor.begin,&r->anchor.begin) &&
        (!r->anchor.has_next || bitmap_location(&b->anchor.next,&r->anchor.next));
}
// 内部固定4bpp帧按字复制，白底留空；首遍仅计长。/ Copy native 4bpp words, omitting paper white. First pass sizes the payload.
static size_t back_pack(const uint8_t *src,uint8_t *dst){
    size_t n=0;
    for(unsigned off=0;off<BACK_BYTES;off+=128){
        size_t mark=n;n+=4;uint32_t mask=0;
        for(unsigned i=0;i<32;i++){
            uint32_t word;memcpy(&word,src+off+4*i,4);
            if(word==UINT32_MAX)continue;
            mask|=UINT32_C(1)<<i;
            if(dst)memcpy(dst+n,&word,4);
            n+=4;
        }
        if(dst)memcpy(dst+mark,&mask,4);
    }
    return n;
}
_Static_assert(BACK_BYTES%128==0,"complete back-page groups");
static void back_unpack(uint8_t *dst,const uint8_t *src){
    for(unsigned off=0;off<BACK_BYTES;off+=128){
        uint32_t mask;memcpy(&mask,src,4);src+=4;
        if(!mask){memset(dst+off,255,128);continue;}
        for(unsigned i=0;i<32;i++,mask>>=1){
            uint32_t word=UINT32_MAX;
            if(mask&1){memcpy(&word,src,4);src+=4;}
            memcpy(dst+off+4*i,&word,4);
        }
    }
}
/// 分开核算物理余量和灰阶独占额度。/ Account for physical headroom and gray-only capacity separately.
static bool back_room(app_t *a,size_t charge){
    pn_pool_t *p=a->pool;pn_cache_snapshot(p);
    size_t gray=p->cache_stats[PN_CACHE_GRAY].bytes,cap=p->cache_caps[PN_CACHE_GRAY];
    size_t spare=p->limit>4096u*1024?512u*1024:p->limit>=4096u*1024?128u*1024:64u*1024;
    size_t frame=a->bitmap.frame.pixels?0:BACK_BYTES+pn_alloc_overhead();
    size_t net=pn_pool_available(p),shared=p->cache_limit;
    if(gray>cap || charge>cap-gray || charge>net || p->cache_reserve>net-charge)return false;
    net-=charge+p->cache_reserve;
    if(frame>net || spare>net-frame)return false;
    for(unsigned k=0;k<PN_CACHE_COUNT;k++){
        size_t used=p->cache_stats[k].bytes;
        if(used>shared)return false;
        shared-=used;
    }
    size_t reserve=cap>512u*1024?cap-512u*1024:0;
    size_t virtual_gray=reserve>gray?reserve-gray:0;
    size_t cost=charge>virtual_gray?charge:virtual_gray;
    if(cost>shared || frame>shared-cost)return false;
    size_t block=pn_pool_largest(p);
    return block>=charge && block>=frame;
}
static void back_pressure(app_t *a){
    if(!a->pool->speculative)while(a->back && !back_room(a,0))if(!back_trim(a,1))break;
}
static void back_remember(app_t *a,pn_frame_t *frame,const pn_epub_reader_receipt_t *r,unsigned missing,bool resumed){
    if(resumed){
        if(!a->resume_events || !a->resume_end_order || pn_style_uses_side_rails(&a->style) || a->body_layer.paint)return;
    }else if(!a->page.valid)return;
    if(!back_eligible(a,frame) || !body(a)->impl || pn_cancel_checkpoint()!=PN_OK)return;
    unsigned count=0;
    for(back_page_t *b=a->back;b;b=b->next){
        if(back_match(b,a,frame,r))return;
        count++;
    }
    size_t minimum=sizeof(back_page_t)+BACK_BYTES/32+pn_alloc_overhead();
    if(!back_room(a,minimum) && !a->back)return;
    size_t need=sizeof(back_page_t)+back_pack(frame->pixels,NULL);
    while(a->back && (count>=BACK_PAGES || back_bytes(a)>BACK_LIMIT-need-pn_alloc_overhead() || !back_room(a,need+pn_alloc_overhead()))){
        if(!back_trim(a,1))return;
        count--;
    }
    if(!back_room(a,need+pn_alloc_overhead()))return;
    back_page_t *b=pn_cache_alloc(a->pool,PN_CACHE_GRAY,PN_MEM_FRAME,need);
    if(!b)return;
    b->anchor=r->anchor;b->token=r->token;b->style=a->style;b->width=frame->width;
    b->pixels=body(a)->pixels;b->missing=missing;b->nodes=a->page.count;b->images=a->page.image_count;
    b->resume_events=resumed?a->resume_events:0;b->resume_end=resumed?a->resume_end_order:0;
    back_pack(frame->pixels,b->data);
    b->next=a->back;a->back=b;pn_cache_snapshot(a->pool);
}
static pn_status_t back_restore(app_t *a,pn_frame_t *frame,const pn_epub_reader_receipt_t *r,unsigned *missing){
    if(!a->page.valid || (r->intent!=PN_READ_PREVIOUS && r->intent!=PN_READ_NEXT) || !back_eligible(a,frame))return PN_EMPTY;
    for(back_page_t *b=a->back;b;b=b->next){
        if(!back_match(b,a,frame,r))continue;
        pn_cache_pin(&a->back_owner);
        pn_status_t s=bitmap_sources(a);
        if(s==PN_OK)s=font_size(a,b->pixels);
        if(s==PN_OK)s=pn_font_chain_validate(chain(a));
        if(s==PN_OK)s=pn_style_fonts_validate(&a->special_fonts);
        if(s==PN_OK){pn_profile_observe(a->pool,"epub.back_ram",PN_OK,0,NULL);back_unpack(frame->pixels,b->data);*missing=b->missing;}
        pn_cache_unpin(&a->back_owner);
        pn_profile_observe(a->pool,r->intent==PN_READ_PREVIOUS?"epub.back.restore":"epub.forward.restore",s,0,NULL);
        return s==PN_NO_MEMORY?PN_EMPTY:s;
    }
    return PN_EMPTY;
}
