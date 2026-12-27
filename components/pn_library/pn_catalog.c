/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：固定内存的文件书目分页，借用已挂载介质租约。
 * English: fixed-memory file catalog pagination borrowing mounted-media leases.
 * 冻结：不写文件、不追随符号链接、不用路径充当内容身份。
 * Frozen: no file writes or symlink following; paths are not content identity.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_catalog.h"
#include "pn_orientation.h"
#include "pn_sd_layout.h"
#include "pn_cancel.h"
#include "pn_text.h"
#include "pn_pinyin.generated.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
static pn_status_t string_read(void *ctx,uint64_t off,uint8_t *out,size_t cap,size_t *n){const char *s=ctx;size_t length=strlen(s);if(off>length)return PN_INVALID;size_t count=length-(size_t)off;if(count>cap)count=cap;memcpy(out,s+off,count);*n=count;return PN_OK;}
/// 目录扫描需要区分无效名称与取消，以免提交缺项的页面。/ Distinguish invalid names from cancellation to avoid publishing partial pages.
static pn_status_t check_name(const char *name){
    for(const unsigned char *p=(const unsigned char *)name;*p;p++)
        if(*p<32 || *p==127 || strchr("\\/:*?<>\"|",*p))return PN_INVALID;
    pn_text_source_t source={(void *)name,strlen(name),string_read,NULL};
    pn_text_reader_t reader;pn_text_char_t c;
    pn_status_t s=pn_text_open(&reader,&source,PN_TEXT_UTF8);
    if(s!=PN_OK)return s;
    while((s=pn_text_next(&reader,&c))==PN_OK){}
    return s==PN_EMPTY?PN_OK:s;
}
static bool safe_name(const char *name){return check_name(name)==PN_OK;}
static pn_book_format_t format(const char *name){const char *ext=strrchr(name,'.');if(!ext)return 0;if(!strcasecmp(ext,".txt"))return PN_BOOK_TXT;if(!strcasecmp(ext,".epub"))return PN_BOOK_EPUB;if(!strcasecmp(ext,".fb2"))return PN_BOOK_FB2;if(!strcasecmp(ext,".cbz"))return PN_BOOK_CBZ;return 0;}
/* 解一个UTF-8码点；名称已由safe_name校验。/ Decode one UTF-8 code point; names were validated by safe_name. */
static uint32_t next_point(const unsigned char **p){
    const unsigned char *s=*p;uint32_t c=*s;size_t n=c<0x80?1:(c>>5)==6?2:(c>>4)==14?3:4;
    if(n==1){*p=s+1;return c;}
    c&=n==2?0x1f:n==3?0x0f:0x07;
    for(size_t i=1;i<n && s[i];i++)c=(c<<6)|(s[i]&0x3f);
    *p=s+n;return c;
}
/* 排序键：拉丁字母小写，GB2312一级汉字取拼音首字母，其他ASCII保留，其余排在字母后。/ Sort key: Latin letters lowercased, GB2312 level-1 hanzi map to pinyin initials, other ASCII kept, everything else after letters. */
static uint32_t sort_key(uint32_t c){
    if(c>='A' && c<='Z')return c-'A'+'a';
    if(c<0x80)return c;
    if(c<=0xffff){size_t lo=0,hi=PN_PINYIN_COUNT;while(lo<hi){size_t mid=(lo+hi)/2;if(pn_pinyin_code[mid]<c)lo=mid+1;else hi=mid;}
        if(lo<PN_PINYIN_COUNT && pn_pinyin_code[lo]==c)return (uint32_t)(unsigned char)pn_pinyin_letter[lo];}
    return 0x10000u+c;
}
int pn_catalog_compare(const char *a,const char *b){
    const unsigned char *p=(const unsigned char *)a,*q=(const unsigned char *)b;
    while(*p && *q){uint32_t x=sort_key(next_point(&p)),y=sort_key(next_point(&q));if(x!=y)return x<y?-1:1;}
    if(*p || *q)return *p?1:-1;
    int bytes=strcmp(a,b);return bytes<0?-1:bytes>0;
}
char pn_catalog_initial(const char *name){
    if(!name || !*name)return '#';
    const unsigned char *p=(const unsigned char *)name;uint32_t key=sort_key(next_point(&p));
    return key>='a' && key<='z'?(char)key:key<'a'?'#':'~';
}
/* 搜索匹配：query为小写a–z/0–9，命中书名里的同样字符（不区分大小写）或汉字拼音首字母序列的任意连续片段。
 * Search matching: query is lowercase a–z/0–9 and hits the same characters in the name (case-insensitive) or any run of the hanzi pinyin-initial sequence. */
bool pn_catalog_match(const char *name,const char *query){
    if(!name || !query)return false;
    if(!*query)return true;
    char initials[PN_CATALOG_NAME_MAX],plain[PN_CATALOG_NAME_MAX];size_t n=0,m=0;
    const unsigned char *p=(const unsigned char *)name;
    while(*p && n<sizeof initials-1){
        uint32_t c=next_point(&p),key=sort_key(c);
        if(c<0x80)plain[m++]=(char)(c>='A' && c<='Z'?c-'A'+'a':c);
        if((key>='a' && key<='z') || (key>='0' && key<='9'))initials[n++]=(char)key;
    }
    initials[n]=0;plain[m]=0;
    return strstr(name,query) || strstr(plain,query) || strstr(initials,query);
}
static int ascii_lower_ch(int c){return (c>='A' && c<='Z')?(c-'A'+'a'):c;}
static bool is_ignored_subdir(const char *name){
    if(!name || !*name || name[0]=='.')return true;
    const char *svi="system volume information";
    size_t i=0;
    for(;name[i] && svi[i];i++)if(ascii_lower_ch((unsigned char)name[i])!=svi[i])return false;
    return !name[i] && !svi[i];
}
typedef struct {
    const char *name;
    const char *path;
    pn_book_format_t kind;
    uint64_t size;
    int64_t mtime;
} walked_file_t;
typedef void (*walk_cb_t)(const walked_file_t *f,void *ctx);

/// 迭代深度受限遍历（最多 PN_SCAN_MAX_DEPTH 层子目录，自动聚合默认目录对应的已登记外部目录）。
/// Iterative bounded-depth directory walker (up to PN_SCAN_MAX_DEPTH subfolders, automatically merging registered external dirs for default roots).
static pn_status_t walk_catalog(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,
    int filter,size_t *skipped_out,walk_cb_t cb,void *ctx){
    char roots[1u+PN_SCAN_DIR_MAX][PN_SCAN_PATH_MAX];
    size_t nroots=0;
    pn_scan_cat_t matched_cat=PN_SCAN_CAT_BOOKS;
    if(pn_scan_dirs_match_default(directory,&matched_cat)){
        bool cat_ok=(filter==0 && matched_cat==PN_SCAN_CAT_BOOKS) || (filter==1 && matched_cat==PN_SCAN_CAT_FONTS) || (filter==2 && (matched_cat==PN_SCAN_CAT_WALLPAPERS || matched_cat==PN_SCAN_CAT_BACKGROUNDS || matched_cat==PN_SCAN_CAT_BANNERS || matched_cat==PN_SCAN_CAT_MASKS));
        if(cat_ok)nroots=pn_scan_dirs_collect_roots(matched_cat,directory,roots,1u+PN_SCAN_DIR_MAX);
    }
    if(!nroots){
        if(strlen(directory)>=PN_SCAN_PATH_MAX)return PN_LIMIT;
        strcpy(roots[0],directory);nroots=1u;
    }
    pn_status_t status=PN_OK;
    for(size_t r=0;r<nroots && status==PN_OK;r++){
        DIR *stack[PN_SCAN_MAX_DEPTH+1u];
        size_t len_stack[PN_SCAN_MAX_DEPTH+1u];
        char cur[PN_CATALOG_PATH_MAX];
        if(strlen(roots[r])>=sizeof cur)continue;
        strcpy(cur,roots[r]);
        DIR *d0=opendir(cur);
        if(!d0){
            if(errno!=ENOENT){status=PN_IO;break;}
            status=pn_media_validate(media,lease);
            continue;
        }
        int depth=0;
        stack[0]=d0;len_stack[0]=strlen(cur);
        while(depth>=0 && status==PN_OK){
            status=pn_cancel_checkpoint();if(status==PN_OK)status=pn_media_validate(media,lease);if(status!=PN_OK)break;
            errno=0;struct dirent *entry=readdir(stack[depth]);
            if(!entry){
                if(errno){status=PN_IO;break;}
                if(closedir(stack[depth])!=0 && status==PN_OK)status=PN_IO;
                depth--;
                if(depth>=0)cur[len_stack[depth]]=0;
                continue;
            }
            const char *name=entry->d_name;
            if(name[0]=='.')continue;
            size_t base_len=len_stack[depth],nlen=strlen(name);
            if(base_len+1u+nlen>=sizeof cur){if(skipped_out)(*skipped_out)++;continue;}
            cur[base_len]='/';memcpy(cur+base_len+1u,name,nlen+1u);
            struct stat info;
#ifdef ESP_PLATFORM
            int sr=stat(cur,&info);
#else
            int sr=lstat(cur,&info);
#endif
            if(sr!=0){if(skipped_out)(*skipped_out)++;cur[base_len]=0;continue;}
            if(S_ISDIR(info.st_mode)){
                // 旧根目录继续共享，方向子目录仅在对应屏幕列出。/ Share legacy roots and filter orientation folders.
                bool other=filter==2 && depth==0 && matched_cat!=PN_SCAN_CAT_BANNERS &&
                    !strcasecmp(name,pn_ui_landscape()?PN_SD_PORTRAIT:PN_SD_LANDSCAPE);
                if(!other && !is_ignored_subdir(name) && depth<(int)PN_SCAN_MAX_DEPTH){
                    DIR *sub=opendir(cur);
                    if(sub){
                        depth++;
                        stack[depth]=sub;
                        len_stack[depth]=base_len+1u+nlen;
                        continue;
                    }
                }
                cur[base_len]=0;continue;
            }
            if(!S_ISREG(info.st_mode) || info.st_size<0){cur[base_len]=0;continue;}
            const char *ext=strrchr(name,'.');
            pn_book_format_t kind=filter==1?(ext && (!strcasecmp(ext,".ttf") || !strcasecmp(ext,".otf"))?PN_FILE_TTF:0)
                :filter==2?(ext && (!strcasecmp(ext,".jpg") || !strcasecmp(ext,".jpeg") || !strcasecmp(ext,".png"))?PN_FILE_IMAGE:0)
                :format(name);
            if(!kind){cur[base_len]=0;continue;}
            if(nlen>=PN_CATALOG_NAME_MAX || !safe_name(name)){if(skipped_out)(*skipped_out)++;cur[base_len]=0;continue;}
            walked_file_t wf={.name=name,.path=cur,.kind=kind,.size=(uint64_t)info.st_size,.mtime=(int64_t)info.st_mtime};
            cb(&wf,ctx);
            cur[base_len]=0;
        }
        while(depth>=0){(void)closedir(stack[depth]);depth--;}
    }
    pn_status_t current=pn_media_validate(media,lease);
    if(current!=PN_OK)status=current;
    return status;
}

typedef struct {
    pn_catalog_page_t *page;
    const char *after;
    const char *cursor_path;
    const char *query;
    bool reverse;
    char from;
    size_t limit;
    char greatest[PN_CATALOG_NAME_MAX];
    size_t total,at_or_before,before,skipped_by_letter;
} scan_ctx_t;

static void scan_visit(const walked_file_t *wf,void *vctx){
    scan_ctx_t *c=vctx;
    if(c->query && !pn_catalog_match(wf->name,c->query))return;
    if(!*c->greatest || pn_catalog_compare(wf->name,c->greatest)>0)strcpy(c->greatest,wf->name);
    c->total++;
    int order=pn_catalog_compare(wf->name,c->after);
    if(order==0 && c->cursor_path)order=strcmp(wf->path,c->cursor_path);
    if(order<=0)c->at_or_before++;
    if(order<0)c->before++;
    if(c->reverse?order>=0:order<=0)return;
    if(c->from){char initial=pn_catalog_initial(wf->name);if(initial=='#' || (initial!='~' && initial<c->from)){c->skipped_by_letter++;return;}}
    pn_catalog_item_t item={.format=wf->kind,.size=wf->size,.mtime=wf->mtime};
    strcpy(item.name,wf->name);strcpy(item.path,wf->path);
    pn_catalog_page_t *page=c->page;
    if(c->reverse && page->count==c->limit){
        int ord=pn_catalog_compare(wf->name,page->items[0].name);
        if(ord<0 || (ord==0 && strcmp(wf->path,page->items[0].path)<=0))return;
        memmove(page->items,page->items+1,(c->limit-1)*sizeof page->items[0]);page->count--;
    }
    size_t index=0;
    while(index<page->count){
        int ord=pn_catalog_compare(page->items[index].name,wf->name);
        if(ord>0 || (ord==0 && strcmp(page->items[index].path,wf->path)>=0))break;
        index++;
    }
    if(index>=c->limit)return;
    size_t count=page->count<c->limit?page->count+1:c->limit;
    for(size_t i=count-1;i>index;i--)page->items[i]=page->items[i-1];
    page->items[index]=item;page->count=count;
}

static pn_status_t scan_cursor(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,
    const char *after,pn_catalog_page_t *page,bool reverse,int filter,char from,const char *query,size_t limit,const char *cursor_path){
    if(!media || !lease || !directory || !*directory || !after || !page)return PN_INVALID;
    if(strlen(directory)>=PN_CATALOG_PATH_MAX || strlen(after)>=PN_CATALOG_NAME_MAX)return PN_LIMIT;
    pn_status_t status=pn_media_validate(media,lease);if(status!=PN_OK)return status;
    if(lease->access==PN_MEDIA_USB)return PN_INVALID;
    if(!limit || limit>PN_CATALOG_PAGE_MAX)limit=PN_CATALOG_PAGE_DEFAULT; // 0表示旧默认6项 / Zero retains the legacy six-item default
    memset(page,0,sizeof *page);page->per_page=limit;
    scan_ctx_t sctx={.page=page,.after=after,.cursor_path=cursor_path,.query=query,.reverse=reverse,.from=from,.limit=limit};
    status=walk_catalog(media,lease,directory,filter,&page->skipped,scan_visit,&sctx);
    if(status!=PN_OK){page->count=0;page->more=false;return status;}
    page->total=sctx.total;
    page->index=reverse?(sctx.before>=page->count?sctx.before-page->count:0):sctx.at_or_before+sctx.skipped_by_letter;
    page->more=page->count && (cursor_path?page->total-page->index>page->count:
        pn_catalog_compare(sctx.greatest,page->items[page->count-1].name)>0);
    return PN_OK;
}

static pn_status_t scan(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,
    const char *after,pn_catalog_page_t *page,bool reverse,int filter,char from,const char *query,size_t limit){
    return scan_cursor(media,lease,directory,after,page,reverse,filter,from,query,limit,NULL);
}
pn_status_t pn_catalog_page(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,pn_catalog_page_t *p){return scan(m,l,d,a,p,false,0,0,NULL,0);}
pn_status_t pn_catalog_page_before(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,pn_catalog_page_t *p){return scan(m,l,d,a,p,true,0,0,NULL,0);}
pn_status_t pn_catalog_recent_item(const pn_recent_item_t *r,pn_catalog_item_t *item){
    if(!r || !item)return PN_INVALID;
    memset(item,0,sizeof *item);
    size_t length=strnlen(r->path,sizeof r->path);if(!length || length>=sizeof r->path)return PN_CORRUPT;
    memcpy(item->path,r->path,length+1);const char *name=r->path;for(const char *p=r->path;*p;p++)if(*p=='/' || *p=='\\')name=p+1;
    size_t n=strlen(name);if(n<sizeof item->name)memcpy(item->name,name,n+1);
    else{n=sizeof item->name-4;while(n && ((unsigned char)name[n]&0xc0)==0x80)n--;memcpy(item->name,name,n);strcpy(item->name+n,"...");}
    item->size=r->source_size;item->format=format(name)==PN_BOOK_CBZ?PN_BOOK_CBZ:(pn_book_format_t)r->format;item->expected=r->book;item->progress=r->progress;item->identified=true;item->has_progress=true;
    return PN_OK;
}
pn_status_t pn_catalog_recent_page_n(const pn_recent_snapshot_t *snapshot,size_t start,size_t limit,pn_catalog_page_t *page){
    if(!snapshot || !page || snapshot->count>PN_RECENT_MAX || start>snapshot->count)return PN_INVALID;
    if(!limit || limit>PN_CATALOG_PAGE_MAX)limit=PN_CATALOG_PAGE_DEFAULT;
    memset(page,0,sizeof *page);page->per_page=limit;size_t count=snapshot->count-start;if(count>limit)count=limit;
    for(size_t i=0;i<count;i++){
        const pn_recent_item_t *r=&snapshot->items[start+i];pn_catalog_item_t *item=&page->items[i];
        pn_status_t status=pn_catalog_recent_item(r,item);if(status!=PN_OK)return status;
    }
    page->count=count;page->more=start+count<snapshot->count;page->index=start;page->total=snapshot->count;return PN_OK;
}

pn_status_t pn_catalog_font_page(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,pn_catalog_page_t *p){return scan(m,l,d,a,p,false,1,0,NULL,0);}
pn_status_t pn_catalog_font_page_before(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,pn_catalog_page_t *p){return scan(m,l,d,a,p,true,1,0,NULL,0);}
pn_status_t pn_catalog_image_page(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,pn_catalog_page_t *p){return scan(m,l,d,a,p,false,2,0,NULL,0);}
pn_status_t pn_catalog_image_page_before(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,pn_catalog_page_t *p){return scan(m,l,d,a,p,true,2,0,NULL,0);}
pn_status_t pn_catalog_image_page_n(pn_media_t *m,const pn_media_lease_t *l,const char *d,
    const char *cursor,bool previous,size_t limit,pn_catalog_page_t *p){
    return scan(m,l,d,cursor,p,previous,2,0,NULL,limit);
}
pn_status_t pn_catalog_image_page_from_item(pn_media_t *m,const pn_media_lease_t *l,const char *d,
    const pn_catalog_item_t *cursor,bool previous,pn_catalog_page_t *p){
    return scan_cursor(m,l,d,cursor?cursor->name:"",p,previous,2,0,NULL,0,cursor?cursor->path:"");
}

typedef struct {pn_catalog_image_visit_fn visit;void *ctx;} image_visit_t;
static void visit_image(const walked_file_t *file,void *ctx){
    image_visit_t *visitor=ctx;
    visitor->visit(visitor->ctx,file->path);
}
pn_status_t pn_catalog_visit_images(pn_media_t *media,const pn_media_lease_t *lease,const char *dir,pn_catalog_image_visit_fn visit,void *ctx){
    if(!media || !lease || lease->access==PN_MEDIA_USB || !dir || !*dir || !visit)return PN_INVALID;
    pn_status_t status=pn_media_validate(media,lease);
    if(status!=PN_OK)return status;
    image_visit_t visitor={.visit=visit,.ctx=ctx};
    return walk_catalog(media,lease,dir,2,NULL,visit_image,&visitor);
}
pn_status_t pn_catalog_page_from(pn_media_t *m,const pn_media_lease_t *l,const char *d,char letter,pn_catalog_page_t *p){
    if(letter=='#')return scan(m,l,d,"",p,false,0,0,NULL,0);
    if(letter<'a' || letter>'z')return PN_INVALID;
    pn_status_t status=scan(m,l,d,"",p,false,0,letter,NULL,0);
    // 该字母之后没有书：退到最后一页，避免空页无路可翻。/ No books from this letter on: fall back to the last page so the shelf never strands on an empty page.
    if(status==PN_OK && !p->count)status=scan(m,l,d,"\xf4\x8f\xbf\xbf",p,true,0,0,NULL,0);
    return status;
}
void pn_catalog_apply_recent(pn_catalog_page_t *page,const pn_recent_snapshot_t *snapshot){
    if(!page || !snapshot || snapshot->count>PN_RECENT_MAX)return;
    for(size_t i=0;i<page->count;i++){
        for(size_t j=0;j<snapshot->count;j++){
            if(!strcmp(page->items[i].path,snapshot->items[j].path)){page->items[i].progress=snapshot->items[j].progress;page->items[i].has_progress=true;break;}
        }
    }
}
pn_status_t pn_catalog_search_page(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *query,const char *after,pn_catalog_page_t *p){
    if(!query || strlen(query)>PN_CATALOG_QUERY_MAX)return PN_INVALID;
    return scan(m,l,d,after,p,false,0,0,query,0);
}
pn_status_t pn_catalog_search_page_before(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *query,const char *after,pn_catalog_page_t *p){
    if(!query || strlen(query)>PN_CATALOG_QUERY_MAX)return PN_INVALID;
    return scan(m,l,d,after,p,true,0,0,query,0);
}
pn_status_t pn_catalog_recent_page(const pn_recent_snapshot_t *snapshot,size_t start,pn_catalog_page_t *page){return pn_catalog_recent_page_n(snapshot,start,0,page);}
pn_status_t pn_catalog_page_n(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,size_t limit,pn_catalog_page_t *p){return scan(m,l,d,a,p,false,0,0,NULL,limit);}
pn_status_t pn_catalog_page_before_n(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *a,size_t limit,pn_catalog_page_t *p){return scan(m,l,d,a,p,true,0,0,NULL,limit);}
pn_status_t pn_catalog_page_from_n(pn_media_t *m,const pn_media_lease_t *l,const char *d,char letter,size_t limit,pn_catalog_page_t *p){
    if(letter=='#')return scan(m,l,d,"",p,false,0,0,NULL,limit);
    if(letter<'a' || letter>'z')return PN_INVALID;
    pn_status_t status=scan(m,l,d,"",p,false,0,letter,NULL,limit);
    if(status==PN_OK && !p->count)status=scan(m,l,d,"\xf4\x8f\xbf\xbf",p,true,0,0,NULL,limit);
    return status;
}
pn_status_t pn_catalog_search_page_n(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *query,const char *after,size_t limit,pn_catalog_page_t *p){
    if(!query || strlen(query)>PN_CATALOG_QUERY_MAX)return PN_INVALID;
    return scan(m,l,d,after,p,false,0,0,query,limit);
}
pn_status_t pn_catalog_search_page_before_n(pn_media_t *m,const pn_media_lease_t *l,const char *d,const char *query,const char *after,size_t limit,pn_catalog_page_t *p){
    if(!query || strlen(query)>PN_CATALOG_QUERY_MAX)return PN_INVALID;
    return scan(m,l,d,after,p,true,0,0,query,limit);
}
pn_status_t pn_catalog_favorites_page(const pn_favorites_t *favorites,size_t start,size_t limit,pn_catalog_page_t *page){
    if(!favorites || !page || favorites->count>PN_FAVORITES_MAX || start>favorites->count)return PN_INVALID;
    if(!limit || limit>PN_CATALOG_PAGE_MAX)limit=PN_CATALOG_PAGE_DEFAULT;
    memset(page,0,sizeof *page);page->per_page=limit;size_t count=favorites->count-start;if(count>limit)count=limit;
    for(size_t i=0;i<count;i++){
        const char *path=favorites->paths[start+i];pn_catalog_item_t *item=&page->items[i];
        size_t length=strnlen(path,PN_FAVORITES_PATH_MAX);if(!length || length>=sizeof item->path)return PN_CORRUPT;
        memcpy(item->path,path,length+1);const char *name=path;for(const char *p=path;*p;p++)if(*p=='/' || *p=='\\')name=p+1;
        size_t n=strlen(name);if(n>=sizeof item->name)n=sizeof item->name-1;memcpy(item->name,name,n);item->name[n]=0;
        item->format=format(item->name);
        // 文件不在时大小为0，仍列出，由打开时提示。/ A missing file lists with size 0 and is reported when opened.
        struct stat info;if(stat(path,&info)==0 && S_ISREG(info.st_mode) && info.st_size>=0)item->size=(uint64_t)info.st_size;
    }
    page->count=count;page->more=start+count<favorites->count;page->index=start;page->total=favorites->count;return PN_OK;
}
pn_status_t pn_catalog_item(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *name,pn_catalog_item_t *out){
    if(!media || !lease || !directory || !name || !out)return PN_INVALID;
    pn_status_t status=pn_cancel_checkpoint();if(status==PN_OK)status=pn_media_validate(media,lease);if(status!=PN_OK)return status;
    if(lease->access==PN_MEDIA_USB)return PN_INVALID;
    pn_book_format_t kind=format(name);if(!kind || name[0]=='.')return PN_EMPTY;
    if(strlen(name)>=PN_CATALOG_NAME_MAX || !safe_name(name))return pn_cancel_checkpoint()==PN_OK?PN_INVALID:PN_CANCELLED;
    pn_catalog_item_t item={.format=kind};int n=snprintf(item.path,sizeof item.path,"%s/%s",directory,name);if(n<0 || (size_t)n>=sizeof item.path)return PN_LIMIT;
    struct stat info;
#ifdef ESP_PLATFORM
    int result=stat(item.path,&info);
#else
    int result=lstat(item.path,&info);
#endif
    if(result)return errno==ENOENT?PN_EMPTY:PN_IO;
    if(!S_ISREG(info.st_mode) || info.st_size<0)return PN_EMPTY;
    strcpy(item.name,name);item.size=(uint64_t)info.st_size;item.mtime=(int64_t)info.st_mtime;status=pn_media_validate(media,lease);if(status==PN_OK)*out=item;return status;
}

static size_t recent_rank(const pn_recent_snapshot_t *recent,const char *path){
    if(!recent || !path || recent->count>PN_RECENT_MAX)return SIZE_MAX;
    for(size_t i=0;i<recent->count;i++)if(!strcmp(recent->items[i].path,path))return i;
    return SIZE_MAX;
}
static int compare_sorted(pn_shelf_sort_t sort,const pn_recent_snapshot_t *recent,const pn_catalog_item_t *a,const pn_catalog_item_t *b){
    if(sort==PN_SHELF_SORT_ADDED){
        if(a->mtime!=b->mtime)return a->mtime>b->mtime?-1:1;
    }else if(sort==PN_SHELF_SORT_RECENT){
        size_t ra=recent_rank(recent,a->path),rb=recent_rank(recent,b->path);
        if(ra!=rb)return ra<rb?-1:1;
    }
    int by_name=pn_catalog_compare(a->name,b->name);
    if(by_name!=0)return by_name;
    return strcmp(a->path,b->path);
}
typedef struct {
    pn_catalog_page_t *page;
    const char *query;
    pn_shelf_sort_t sort;
    const pn_recent_snapshot_t *recent;
    const pn_catalog_item_t *cursor;
    bool previous;
    size_t limit;
    pn_catalog_item_t greatest;
    bool has_greatest;
    size_t total,at_or_before,before;
} sorted_ctx_t;

static void sorted_visit(const walked_file_t *wf,void *vctx){
    sorted_ctx_t *c=vctx;
    if(c->query && *c->query && !pn_catalog_match(wf->name,c->query))return;
    pn_catalog_item_t item={.format=wf->kind,.size=wf->size,.mtime=wf->mtime};
    strcpy(item.name,wf->name);strcpy(item.path,wf->path);
    if(!c->has_greatest || compare_sorted(c->sort,c->recent,&item,&c->greatest)>0){c->greatest=item;c->has_greatest=true;}
    c->total++;
    if(c->cursor){
        int order=compare_sorted(c->sort,c->recent,&item,c->cursor);
        if(order<=0)c->at_or_before++;
        if(order<0)c->before++;
        if(c->previous?order>=0:order<=0)return;
    }
    pn_catalog_page_t *page=c->page;
    if(c->previous && page->count==c->limit){
        if(compare_sorted(c->sort,c->recent,&item,&page->items[0])<=0)return;
        memmove(page->items,page->items+1,(c->limit-1)*sizeof page->items[0]);page->count--;
    }
    size_t index=0;while(index<page->count && compare_sorted(c->sort,c->recent,&page->items[index],&item)<0)index++;
    if(index>=c->limit)return;
    size_t count=page->count<c->limit?page->count+1:c->limit;
    for(size_t i=count-1;i>index;i--)page->items[i]=page->items[i-1];
    page->items[index]=item;page->count=count;
}

pn_status_t pn_catalog_page_sorted_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *query,
    pn_shelf_sort_t sort,const pn_recent_snapshot_t *recent,const pn_catalog_item_t *cursor,bool previous,size_t limit,pn_catalog_page_t *page){
    if(!media || !lease || !directory || !*directory || !page || (unsigned)sort>=PN_SHELF_SORT_COUNT)return PN_INVALID;
    if(query && strlen(query)>PN_CATALOG_QUERY_MAX)return PN_INVALID;
    if(strlen(directory)>=PN_CATALOG_PATH_MAX)return PN_LIMIT;
    pn_status_t status=pn_media_validate(media,lease);if(status!=PN_OK)return status;
    if(lease->access==PN_MEDIA_USB)return PN_INVALID;
    if(!limit || limit>PN_CATALOG_PAGE_MAX)limit=PN_CATALOG_PAGE_DEFAULT;
    memset(page,0,sizeof *page);page->per_page=limit;
    sorted_ctx_t sctx={.page=page,.query=query,.sort=sort,.recent=recent,.cursor=cursor,.previous=previous,.limit=limit};
    status=walk_catalog(media,lease,directory,0,&page->skipped,sorted_visit,&sctx);
    if(status!=PN_OK){page->count=0;page->more=false;return status;}
    page->more=page->count && sctx.has_greatest && compare_sorted(sort,recent,&sctx.greatest,&page->items[page->count-1])>0;
    page->total=sctx.total;
    page->index=!cursor?0:previous?(sctx.before>=page->count?sctx.before-page->count:0):sctx.at_or_before;
    return PN_OK;
}

bool pn_catalog_name_valid(const char *name){return name && *name && strlen(name)<PN_CATALOG_NAME_MAX && safe_name(name);}

const char *pn_catalog_folder_name(const pn_catalog_folder_t *folder){
    if(!*folder->path)return "全部";
    const char *leaf=strrchr(folder->path,'/');
    return leaf?leaf+1:folder->path;
}
static int folder_compare(const pn_catalog_folder_t *a,const pn_catalog_folder_t *b){
    if(!*a->path || !*b->path)return (*a->path!=0)-(*b->path!=0);
    if(a->external!=b->external)return (int)a->external-(int)b->external;
    int cmp=pn_catalog_compare(pn_catalog_folder_name(a),pn_catalog_folder_name(b));
    return cmp?cmp:strcmp(a->path,b->path);
}
/// 保留游标前最大的几项或游标后最小的几项，始终升序。/ Keep the largest predecessors or smallest successors in ascending order.
static void folder_insert(pn_catalog_folder_t *out,size_t cap,size_t *used,bool before,const pn_catalog_folder_t *entry){
    if(!cap)return;
    size_t n=*used;
    if(n==cap){
        if(before){
            if(folder_compare(entry,out)<=0)return;
            memmove(out,out+1,(n-1)*sizeof *out);
        }else if(folder_compare(entry,out+n-1)>=0)return;
        n--;
    }
    while(n && folder_compare(entry,out+n-1)<0){out[n]=out[n-1];n--;}
    out[n]=*entry;
    if(*used<cap)(*used)++;
}
typedef struct {
    pn_catalog_folders_t *folders; ///< 长期状态和暂存页 / Persistent state and scratch page
    const pn_catalog_folder_t *anchor; ///< 分页游标，NULL 从末尾取 / Paging cursor, NULL for a tail page
    size_t left,right; ///< 游标两侧所需的项数 / Requested counts on either side
    size_t lower,upper; ///< 暂存的项数 / Buffered counts
    size_t count,rank,selected; ///< 含全部的总数、游标位置与已选位置 / Total including All, anchor rank and selected rank
    bool selected_found; ///< 已选目录仍在本次扫描中 / Active filter still present
    bool include_anchor,found; ///< 右段是否含游标、游标是否存在 / Include anchor on right, anchor found
} folder_scan_t;
static void folder_visit(folder_scan_t *scan,const pn_catalog_folder_t *entry){
    pn_catalog_folders_t *f=scan->folders;
    scan->count++;
    int selected=folder_compare(entry,&f->selected);
    if(selected<0)scan->selected++;
    if(!selected)scan->selected_found=true;
    if(!scan->left && !scan->right)return;
    int cmp=scan->anchor?folder_compare(entry,scan->anchor):-1;
    if(cmp<0){
        scan->rank++;
        folder_insert(f->pending,scan->left,&scan->lower,true,entry);
    }else{
        if(!cmp){scan->found=true;if(!scan->include_anchor)return;}
        folder_insert(f->pending+scan->left,scan->right,&scan->upper,false,entry);
    }
}
/// 默认一级子目录按完整名称排序，外部目录按登记顺序追加。/ Sort immediate children by full name, then append registered external roots.
static pn_status_t scan_folders(pn_media_t *media,const pn_media_lease_t *lease,const char *root,folder_scan_t *scan){
    if(!media || !lease || !root || !*root || lease->access==PN_MEDIA_USB)return PN_INVALID;
    pn_status_t status=pn_media_validate(media,lease);
    if(status!=PN_OK)return status;
    pn_catalog_folder_t item={0};
    folder_visit(scan,&item);
    DIR *dir=opendir(root);
    if(!dir && errno!=ENOENT)return PN_IO;
    if(dir){
        for(;;){
            status=pn_cancel_checkpoint();if(status!=PN_OK)break;
            status=pn_media_validate(media,lease);if(status!=PN_OK)break;
            errno=0;struct dirent *e=readdir(dir);
            if(!e){if(errno)status=PN_IO;break;}
            if(is_ignored_subdir(e->d_name))continue;
#ifdef ESP_PLATFORM
            // FatFS 的 readdir 已标记文件和目录，避免为每个书名再次遍历目录。/ FatFS readdir supplies types, avoiding a separate lookup for each book.
            if(e->d_type==DT_REG)continue;
#endif
            int n=snprintf(item.path,sizeof item.path,"%s/%s",root,e->d_name);
            if(n<=0 || (size_t)n>=sizeof item.path)continue;
            struct stat st;
#ifdef ESP_PLATFORM
            if(e->d_type!=DT_DIR && (stat(item.path,&st)!=0 || !S_ISDIR(st.st_mode)))continue;
#else
            if(lstat(item.path,&st)!=0 || !S_ISDIR(st.st_mode))continue;
#endif
            pn_status_t valid=check_name(e->d_name);
            if(valid==PN_CANCELLED){status=valid;break;}
            if(valid!=PN_OK)continue;
            folder_visit(scan,&item);
        }
        if(closedir(dir)!=0 && status==PN_OK)status=PN_IO;
        if(status!=PN_OK)return status;
    }
    const pn_scan_dirs_t *active=pn_scan_dirs_active();
    for(unsigned i=0;i<active->count[PN_SCAN_CAT_BOOKS];i++){
        int n=snprintf(item.path,sizeof item.path,"%s/%s",pn_scan_dirs_mount(),active->dirs[PN_SCAN_CAT_BOOKS][i]);
        if(n<=0 || (size_t)n>=sizeof item.path)continue;
        item.external=(uint8_t)(i+1u);
        folder_visit(scan,&item);
    }
    return pn_media_validate(media,lease);
}
pn_status_t pn_catalog_folders_refresh(pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_catalog_folders_t *f){
    if(!f)return PN_INVALID;
    folder_scan_t scan={.folders=f};
    pn_status_t s=scan_folders(media,lease,root,&scan);
    if(s!=PN_OK)return s;
    f->total=scan.count-1;
    if(scan.selected_found)f->index=scan.selected;
    else pn_catalog_folders_clear_filter(f);
    return PN_OK;
}
/// 重新打开时取已选项前后的邻项；翻页时以可见页的首项或末项为界。
/// Reopen around the selected path. Page backward or forward from the visible edges.
static pn_status_t folder_fetch(pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_catalog_folders_t *f,
                                pn_folder_move_t move,size_t target){
    const size_t per=PN_CATALOG_FOLDER_PAGE_SIZE;
    size_t start=target-target%per,old=f->focus-f->focus%per;
    size_t n=f->total-start+1;if(n>per)n=per;
    folder_scan_t scan={.folders=f};
    static const pn_catalog_folder_t all={0};
    size_t anchor_rank;
    if(!start){
        scan.anchor=&all;
        anchor_rank=0;scan.include_anchor=true;
    }else if(move==PN_FOLDER_OPEN){
        scan.anchor=&f->selected;anchor_rank=f->index;
        scan.left=target-start;scan.include_anchor=true;
    }else if(move==PN_FOLDER_PREV_ITEM && !f->focus){
        anchor_rank=f->total+1;scan.left=n;
    }else if(start<old){
        scan.anchor=&f->items[0];anchor_rank=old;scan.left=n;
    }else{
        scan.anchor=&f->items[per-1];anchor_rank=start-1;
    }
    scan.right=n-scan.left;
    pn_status_t s=scan_folders(media,lease,root,&scan);
    if(s!=PN_OK)return s;
    if(scan.count!=f->total+1 || scan.rank!=anchor_rank || (scan.anchor && !scan.found) ||
       scan.lower!=scan.left || scan.upper!=scan.right || !scan.selected_found || scan.selected!=f->index)return PN_STALE_JOB;
    memcpy(f->items,f->pending,n*sizeof f->items[0]);
    f->focus=target;
    return PN_OK;
}
pn_status_t pn_catalog_folders_move(pn_media_t *media,const char *root,pn_catalog_folders_t *f,pn_folder_move_t move){
    if(!media || !root || !*root || !f || f->index>f->total)return PN_INVALID;
    const size_t per=PN_CATALOG_FOLDER_PAGE_SIZE;
    size_t target=f->focus,start=target-target%per;
    if(move!=PN_FOLDER_OPEN && target>f->total)return PN_INVALID;
    switch(move){
        case PN_FOLDER_OPEN:target=f->index;break;
        case PN_FOLDER_PREV_PAGE:if(!start)return PN_EMPTY;target=start-per;break;
        case PN_FOLDER_NEXT_PAGE:if(f->total-start<per)return PN_EMPTY;target=start+per;break;
        case PN_FOLDER_PREV_ITEM:target=target?target-1:f->total;break;
        case PN_FOLDER_NEXT_ITEM:target=target==f->total?0:target+1;break;
        default:return PN_INVALID;
    }
    if(move!=PN_FOLDER_OPEN && target/per==start/per){f->focus=target;return PN_OK;}
    pn_media_lease_t lease={0};
    pn_status_t s=pn_media_acquire(media,PN_MEDIA_READ,&lease);
    if(s!=PN_OK)return s;
    s=folder_fetch(media,&lease,root,f,move,target);
    // 目录变化后重新定位到原路径，避免按旧序号选中邻项。/ Re-anchor to the saved path if directory ranks changed.
    if(s==PN_STALE_JOB && pn_media_validate(media,&lease)==PN_OK){
        s=pn_catalog_folders_refresh(media,&lease,root,f);
        if(s==PN_OK)s=folder_fetch(media,&lease,root,f,PN_FOLDER_OPEN,f->index);
    }
    (void)pn_media_release(media,&lease);
    return s;
}
bool pn_catalog_folders_pick(pn_catalog_folders_t *f,size_t slot){
    if(!f || slot>=PN_CATALOG_FOLDER_PAGE_SIZE)return false;
    size_t index=f->focus-f->focus%PN_CATALOG_FOLDER_PAGE_SIZE+slot;
    if(index>f->total)return false;
    f->selected=f->items[slot];f->index=index;
    return true;
}
