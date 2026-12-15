/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：受限流式NCX/nav解析和章节身份关联，不绘制、不保存阅读位置。
 * English: bounded streaming NCX/nav parsing and chapter identity resolution without drawing or saving reading positions.
 * 冻结：完整XML/CRC后才发布；不读取外链，不假定锚点已经存在。
 * Frozen: publish after complete XML/CRC only; no external links or assumptions that anchors exist.
 */
#include "pn_toc.h"
#include "pn_xhtml.h"
#include <string.h>
#define NCX "http://www.daisy.org/z3986/2005/ncx/|"
#define HTML "http://www.w3.org/1999/xhtml|"
#define EPUB "http://www.idpf.org/2007/ops|"
typedef struct {
    char *label,*path,*fragment;size_t label_size,label_capacity,spine_index;
    unsigned level;bool target,label_seen,pending_space,located,clipped;uint64_t order;
} entry_t;
typedef struct {pn_pool_t *pool;pn_epub_t *epub;char base[PN_ZIP_PATH_MAX];entry_t *entries;size_t count,capacity;
    size_t range_index; ///< 上次命中的目录条目 / Last matched table of contents entry
    uint64_t range_begin,range_end,range_total; ///< 上次查询的半开区间 / Previous half-open range and resource extent
} toc_t;
enum {OTHER,NCX_ROOT,MAP,POINT,LABEL,TEXT,HTML_ROOT,BODY,NAV,OL,LI,LINK,GROUP};
typedef struct {unsigned tag;size_t index;bool body;} frame_t;
typedef struct {toc_t *toc;frame_t frames[PN_XML_DEPTH_MAX+1];unsigned depth,maps,label_depth;size_t label_index,label_bytes;bool nav,root;} parse_t;
static const char *attr(const char *const *attrs,const char *name){
    for(size_t i=0;attrs[i];i+=2)if(!strcmp(attrs[i],name))return attrs[i+1];
    return NULL;
}
static bool token(const char *text,const char *wanted){
    if(!text)return false;
    size_t n=strlen(wanted);
    while(*text){text+=strspn(text," \t\r\n");size_t size=strcspn(text," \t\r\n");if(size==n && !memcmp(text,wanted,n))return true;text+=size;}
    return false;
}
static pn_status_t add(parse_t *p,unsigned level,size_t *index){
    toc_t *t=p->toc;if(t->count>=PN_EPUB_ITEMS_MAX)return PN_LIMIT;
    if(t->count==t->capacity){
        size_t next=t->capacity?t->capacity*2:16;if(next>PN_EPUB_ITEMS_MAX)next=PN_EPUB_ITEMS_MAX;
        entry_t *items=pn_alloc_tagged(t->pool,PN_MEM_DOCUMENT,next*sizeof *items);if(!items)return PN_NO_MEMORY;
        if(t->count)memcpy(items,t->entries,t->count*sizeof *items);
        pn_free(t->entries);t->entries=items;t->capacity=next;
    }
    *index=t->count;t->entries[t->count++]=(entry_t){.level=level,.spine_index=SIZE_MAX};return PN_OK;
}
static pn_status_t label_byte(toc_t *t,entry_t *e,char c){
    if(e->clipped)return PN_OK;
    if(e->label_size>=PN_EPUB_META_MAX-1){
        // 仅截短显示名，保留完整UTF-8字符；目标和整个XML流仍须通过验证。
        // Clip display text at a UTF-8 boundary; still validate targets and the entire XML stream.
        size_t n=PN_EPUB_META_MAX-sizeof "…";
        while(n && ((unsigned char)e->label[n]&0xc0)==0x80)n--;
        memcpy(e->label+n,"…",sizeof "…");
        e->label_size=n+sizeof "…"-1;e->clipped=true;return PN_OK;
    }
    if(e->label_size+1>=e->label_capacity){
        size_t next=e->label_capacity?e->label_capacity*2:64;if(next>PN_EPUB_META_MAX)next=PN_EPUB_META_MAX;
        char *value=pn_alloc_tagged(t->pool,PN_MEM_DOCUMENT,next);if(!value)return PN_NO_MEMORY;
        if(e->label_size)memcpy(value,e->label,e->label_size);
        pn_free(e->label);e->label=value;e->label_capacity=next;
    }
    e->label[e->label_size++]=c;e->label[e->label_size]=0;return PN_OK;
}
static pn_status_t text(void *ctx,const char *value,size_t n){
    parse_t *p=ctx;if(!p->label_depth)return PN_OK;
    // 单项输入上限独立于显示缓冲。/ Bound input per label independently of display capacity.
    if(n>4096-p->label_bytes)return PN_LIMIT;
    p->label_bytes+=n;
    toc_t *t=p->toc;entry_t *e=&t->entries[p->label_index];
    for(size_t i=0;i<n;i++){
        char c=value[i];if(c==' ' || c=='\t' || c=='\r' || c=='\n'){if(e->label_size)e->pending_space=true;continue;}
        if(e->pending_space){pn_status_t status=label_byte(t,e,' ');if(status!=PN_OK)return status;e->pending_space=false;}
        pn_status_t status=label_byte(t,e,c);if(status!=PN_OK)return status;
    }
    return PN_OK;
}
static pn_status_t target(parse_t *p,size_t index,const char *href){
    if(!href || !*href)return PN_CORRUPT;
    toc_t *t=p->toc;entry_t *e=&t->entries[index];if(e->target)return PN_CORRUPT;
    char path[PN_ZIP_PATH_MAX],fragment[PN_RESOURCE_FRAGMENT_MAX];pn_status_t status=pn_resource_resolve(t->base,href,path,fragment);if(status!=PN_OK)return status;
    size_t spine;status=pn_epub_spine_find(t->epub,path,&spine);if(status!=PN_OK)return status==PN_EMPTY?PN_UNSUPPORTED:status;
    size_t length=strlen(path)+1,anchor=strlen(fragment)+1;char *saved=pn_alloc_tagged(t->pool,PN_MEM_DOCUMENT,length+anchor);if(!saved)return PN_NO_MEMORY;
    memcpy(saved,path,length);memcpy(saved+length,fragment,anchor);e->path=saved;e->fragment=saved+length;e->spine_index=spine;e->target=true;return PN_OK;
}
static pn_status_t label(parse_t *p,size_t index){
    entry_t *e=&p->toc->entries[index];if(e->label_seen || p->label_depth)return PN_CORRUPT;
    e->label_seen=true;p->label_depth=p->depth;p->label_bytes=0;p->label_index=index;return PN_OK;
}
static pn_status_t start(void *ctx,const char *name,const char *const *attrs){
    parse_t *p=ctx;if(++p->depth>PN_XML_DEPTH_MAX)return PN_LIMIT;
    frame_t parent=p->frames[p->depth-1],*f=&p->frames[p->depth];*f=(frame_t){.index=parent.index,.body=parent.body};
    if(attr(attrs,"http://www.w3.org/XML/1998/namespace|base"))return PN_UNSUPPORTED;
    if(p->depth==1){
        if(strcmp(name,p->nav?HTML "html":NCX "ncx"))return PN_CORRUPT;
        f->tag=p->nav?HTML_ROOT:NCX_ROOT;p->root=true;return PN_OK;
    }
    if(!p->nav){
        if(parent.tag==NCX_ROOT && !strcmp(name,NCX "navMap")){if(++p->maps>1)return PN_CORRUPT;f->tag=MAP;}
        else if((parent.tag==MAP || parent.tag==POINT) && !strcmp(name,NCX "navPoint")){
            unsigned level=parent.tag==MAP?0:p->toc->entries[parent.index].level+1;
            pn_status_t status=add(p,level,&f->index);if(status!=PN_OK)return status;f->tag=POINT;
        }else if(parent.tag==POINT && !strcmp(name,NCX "navLabel"))f->tag=LABEL;
        else if(parent.tag==LABEL && !strcmp(name,NCX "text")){f->tag=TEXT;return label(p,f->index);}
        else if(parent.tag==POINT && !strcmp(name,NCX "content"))return target(p,f->index,attr(attrs,"src"));
        return PN_OK;
    }
    if(parent.tag==HTML_ROOT && !strcmp(name,HTML "body")){f->tag=BODY;f->body=true;}
    else if(f->body && !strcmp(name,HTML "nav") && token(attr(attrs,EPUB "type"),"toc")){
        if(++p->maps>1)return PN_CORRUPT;
        f->tag=NAV;
    }else if((parent.tag==NAV || parent.tag==LI) && (!strcmp(name,HTML "ol") || !strcmp(name,HTML "ul")))f->tag=OL;
    else if((parent.tag==NAV || parent.tag==LI) && (!strcmp(name,HTML "div") || !strcmp(name,HTML "section") || !strcmp(name,HTML "p")))f->tag=parent.tag;
    else if(parent.tag==OL && !strcmp(name,HTML "li")){
        // OL的父节点确定层级，帧只保存稳定数组索引。/ The OL parent determines hierarchy; frames retain stable array indices only.
        frame_t ancestor=p->frames[p->depth-2];unsigned level=ancestor.tag==NAV?0:p->toc->entries[ancestor.index].level+1;
        pn_status_t status=add(p,level,&f->index);if(status!=PN_OK)return status;f->tag=LI;
    }else if(parent.tag==LI && (!strcmp(name,HTML "a") || !strcmp(name,HTML "span"))){
        bool link=!strcmp(name,HTML "a");f->tag=link?LINK:GROUP;
        pn_status_t status=label(p,f->index);if(status!=PN_OK)return status;
        if(link)return target(p,f->index,attr(attrs,"href"));
    }else if(p->label_depth && !strcmp(name,HTML "br"))p->toc->entries[p->label_index].pending_space=true;
    return PN_OK;
}
static pn_status_t end(void *ctx,const char *name){
    (void)name;parse_t *p=ctx;frame_t *f=&p->frames[p->depth];
    if(p->label_depth==p->depth)p->label_depth=0;
    if(f->tag==POINT || (f->tag==LI && !strcmp(name,HTML "li"))){
        entry_t *e=&p->toc->entries[f->index];if(!e->label_size || (!p->nav && !e->target))return PN_CORRUPT;
    }
    if(p->depth)p->depth--;
    return PN_OK;
}
static pn_status_t read_stream(void *ctx,uint8_t *out,size_t cap,size_t *n){
    pn_zip_stream_t *s=ctx;pn_status_t status=pn_zip_stream_read(s,out,cap,n);
    return status==PN_EMPTY && !pn_zip_stream_verified(s)?PN_CORRUPT:status;
}
void pn_toc_close(pn_toc_t *toc){
    if(!toc || !toc->impl)return;
    toc_t *t=toc->impl;for(size_t i=0;i<t->count;i++){pn_free(t->entries[i].label);pn_free(t->entries[i].path);}
    pn_free(t->entries);pn_free(t);toc->impl=NULL;
}
static pn_status_t read_map(pn_toc_t *toc,pn_pool_t *pool,pn_epub_t *epub,const uint8_t salt[16],bool nav){
    if(!toc || toc->impl || !pool || !epub || !salt)return PN_INVALID;
    pn_epub_info_t info;pn_status_t status=pn_epub_info(epub,&info);if(status!=PN_OK)return status;
    const char *path=nav?info.nav_path:info.ncx_path;if(!*path)return PN_EMPTY;
    toc_t *t=pn_alloc_tagged(pool,PN_MEM_DOCUMENT,sizeof *t);if(!t)return PN_NO_MEMORY;*t=(toc_t){.pool=pool,.epub=epub};strcpy(t->base,path);
    parse_t *p=pn_alloc_tagged(pool,PN_MEM_DOCUMENT,sizeof *p);if(!p){pn_free(t);return PN_NO_MEMORY;}*p=(parse_t){.toc=t,.nav=nav};
    pn_zip_stream_t stream={0};status=pn_epub_resource_open(epub,path,&stream);
    if(status==PN_OK){pn_xml_input_t input={&stream,read_stream};pn_xml_hooks_t hooks={start,end,text};status=pn_xml_parse(pool,&input,&hooks,p,32u*1024u*1024u,salt);}
    pn_zip_stream_close(&stream);
    if(status==PN_OK && (!p->root || p->maps!=1 || !t->count))status=PN_CORRUPT;
    if(status==PN_OK)status=pn_epub_info(epub,&info);
    pn_free(p);
    if(status!=PN_OK){pn_toc_t partial={t};pn_toc_close(&partial);return status;}
    toc->impl=t;return PN_OK;
}
pn_status_t pn_toc_open(pn_toc_t *toc,pn_pool_t *pool,pn_epub_t *epub,const uint8_t salt[16]){
    if(!toc || toc->impl || !pool || !epub || !salt)return PN_INVALID;
    pn_epub_info_t info;pn_status_t s=pn_epub_info(epub,&info);
    if(s!=PN_OK)return s;
    if(!*info.nav_path)return read_map(toc,pool,epub,salt,false);
    s=read_map(toc,pool,epub,salt,true);
    if(!*info.ncx_path || (s!=PN_OK && s!=PN_EMPTY && s!=PN_CORRUPT && s!=PN_UNSUPPORTED))return s;
    toc_t *nav=toc->impl;
    if(nav)for(size_t i=0;i<nav->count;i++)if(nav->entries[i].level)return PN_OK;
    // 有些书的导航页只有卷名，完整章目在 NCX。/ Some navigation pages list volumes while the NCX includes the chapters.
    pn_toc_t other={0};pn_status_t fallback=read_map(&other,pool,epub,salt,false);
    toc_t *ncx=other.impl;
    if(fallback==PN_OK && (!nav || ncx->count>nav->count)){
        pn_toc_close(toc);*toc=other;return PN_OK;
    }
    pn_toc_close(&other);
    if(fallback==PN_CANCELLED || fallback==PN_STALE_MEDIA){pn_toc_close(toc);return fallback;}
    return s;
}
static pn_status_t valid(pn_toc_t *toc,toc_t **owner){
    if(!toc || !toc->impl)return PN_INVALID;
    toc_t *t=toc->impl;pn_epub_info_t info;pn_status_t status=pn_epub_info(t->epub,&info);
    if(status==PN_OK)*owner=t;
    return status;
}
pn_status_t pn_toc_count(pn_toc_t *toc,size_t *count){
    if(!count)return PN_INVALID;
    toc_t *t;pn_status_t status=valid(toc,&t);if(status==PN_OK)*count=t->count;return status;
}
pn_status_t pn_toc_get(pn_toc_t *toc,size_t index,pn_toc_entry_t *entry){
    if(!entry)return PN_INVALID;
    toc_t *t;pn_status_t status=valid(toc,&t);if(status!=PN_OK)return status;if(index>=t->count)return PN_EMPTY;
    entry_t *e=&t->entries[index];pn_toc_entry_t result={.spine_index=e->spine_index,.level=e->level,.target=e->target};
    strcpy(result.label,e->label);if(e->target){strcpy(result.path,e->path);strcpy(result.fragment,e->fragment);}*entry=result;return PN_OK;
}
typedef struct {toc_t *toc;const char *path;uint64_t order;} anchor_scan_t;
static pn_status_t locate_anchor(void *ctx,const pn_xhtml_event_t *event){
    anchor_scan_t *scan=ctx;scan->order++;
    if(event->kind!=PN_XHTML_ANCHOR || !event->value)return PN_OK;
    for(size_t i=0;i<scan->toc->count;i++){
        entry_t *e=&scan->toc->entries[i];
        if(e->target && !strcmp(e->path,scan->path) && !strcmp(e->fragment,event->value))e->order=scan->order;
    }
    return PN_OK;
}
static void restart_anchors(void *ctx,uint64_t order,const pn_xhtml_event_t *context){
    (void)context;anchor_scan_t *scan=ctx;scan->order=order;
    for(size_t i=0;i<scan->toc->count;i++){
        entry_t *e=&scan->toc->entries[i];if(e->target && !strcmp(e->path,scan->path))e->order=0;
    }
}
pn_status_t pn_toc_at(pn_toc_t *toc,const char *path,const uint8_t salt[16],uint64_t position,uint64_t total,size_t *index,uint64_t *begin,uint64_t *end){
    if(!path || !salt || !index || !begin || !end)return PN_INVALID;
    toc_t *t;pn_status_t s=valid(toc,&t);if(s!=PN_OK)return s;
    if(t->range_total==total && position>=t->range_begin && position<t->range_end && !strcmp(t->entries[t->range_index].path,path)){
        *index=t->range_index;*begin=t->range_begin;*end=t->range_end;
        return PN_OK;
    }
    size_t first=SIZE_MAX,matches=0;bool scan=false;
    for(size_t i=0;i<t->count;i++){
        entry_t *e=&t->entries[i];if(!e->target || strcmp(e->path,path))continue;
        if(first==SIZE_MAX)first=i;
        matches++;if(*e->fragment && !e->located)scan=true;
    }
    if(first==SIZE_MAX)return PN_EMPTY;
    if(matches>1 && scan){
        anchor_scan_t data={t,path,0};pn_xhtml_stats_t stats;
        restart_anchors(&data,0,NULL);
        s=pn_xhtml_parse_window(t->pool,t->epub,path,salt,NULL,locate_anchor,NULL,restart_anchors,&data,&stats);
        if(s!=PN_OK)return s;
        for(size_t i=0;i<t->count;i++)if(t->entries[i].target && !strcmp(t->entries[i].path,path))t->entries[i].located=true;
    }
    *begin=0;*end=total;*index=first;
    for(size_t i=first;matches>1 && i<t->count;i++){
        entry_t *e=&t->entries[i];if(!e->target || strcmp(e->path,path) || (*e->fragment && !e->order))continue;
        if(e->order<=position && (e->order>*begin || (e->order==*begin && e->level>=t->entries[*index].level))){*begin=e->order;*index=i;}
        if(e->order>position && e->order<*end)*end=e->order;
    }
    t->range_index=*index;t->range_begin=*begin;t->range_end=*end;t->range_total=total;
    return PN_OK;
}
static bool heading_space(uint32_t cp){
    return cp==' ' || cp=='\t' || cp=='\r' || cp=='\n' || cp==0x00a0u || cp==0x3000u || cp==0xfeffu;
}
static uint32_t next_utf8_scalar(const char **cursor){
    const unsigned char *p=(const unsigned char *)*cursor;
    if(!*p)return 0;
    unsigned char a=p[0];
    if(a<0x80u){*cursor=(const char *)(p+1);return a;}
    if((a&0xe0u)==0xc0u && (p[1]&0xc0u)==0x80u){*cursor=(const char *)(p+2);return ((uint32_t)(a&0x1fu)<<6)|(p[1]&0x3fu);}
    if((a&0xf0u)==0xe0u && (p[1]&0xc0u)==0x80u && (p[2]&0xc0u)==0x80u){*cursor=(const char *)(p+3);return ((uint32_t)(a&0x0fu)<<12)|((uint32_t)(p[1]&0x3fu)<<6)|(p[2]&0x3fu);}
    if((a&0xf8u)==0xf0u && (p[1]&0xc0u)==0x80u && (p[2]&0xc0u)==0x80u && (p[3]&0xc0u)==0x80u){*cursor=(const char *)(p+4);return ((uint32_t)(a&0x07u)<<18)|((uint32_t)(p[1]&0x3fu)<<12)|((uint32_t)(p[2]&0x3fu)<<6)|(p[3]&0x3fu);}
    *cursor=(const char *)(p+1);return a;
}
bool pn_toc_matches_heading(const pn_toc_t *toc,const char *path,const uint32_t *cps,size_t count){
    if(!toc || !toc->impl || !path || !*path || !cps || !count)return false;
    const toc_t *t=toc->impl;
    for(size_t i=0;i<t->count;i++){
        const entry_t *e=&t->entries[i];
        if(!e->target || !e->path || !e->label || strcmp(e->path,path)!=0)continue;
        const char *p=e->label;
        size_t j=0;
        bool matched_any=false,mismatch=false;
        for(;;){
            uint32_t a=0;
            while(*p){a=next_utf8_scalar(&p);if(!heading_space(a))break;a=0;}
            while(j<count && heading_space(cps[j]))j++;
            uint32_t b=j<count?cps[j++]:0;
            if(!a && !b)break;
            if(a!=b){mismatch=true;break;}
            matched_any=true;
        }
        if(matched_any && !mismatch)return true;
    }
    return false;
}
