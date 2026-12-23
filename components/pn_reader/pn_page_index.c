/* SPDX-License-Identifier: Apache-2.0
 * 中文：版本与CRC校验的有界分页缓存；仅操作专用目录。/ English: bounded versioned, CRC-checked pagination caches confined to their own folder. */
#define _POSIX_C_SOURCE 200809L
#include "pn_profile.h"
#include "pn_page_index.h"
#include "pn_cancel.h"
#include "pn_crc32.h"
#include "pn_cache_file.h"
#include "pn_sd_layout.h"
#include "pn_reader_chrome.h"
#include "pn_vertical.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <stdlib.h>
#define HEADER 80u
#define RECORD 80u
#define QUOTA (128u*1024u)
static pn_page_index_space_fn capacity_port;static void *capacity_ctx;
void pn_page_index_space_port(pn_page_index_space_fn fn,void *ctx){capacity_port=fn;capacity_ctx=ctx;}
typedef struct page_index index_t;
typedef struct {
    uint32_t records,count;uint64_t first,last;uint32_t first_section,last_section; ///< 已验证块的范围与偏移，不含正文 / Verified block range and offset, without body content
} index_range_t;
struct page_index {
    pn_pool_t *pool;pn_media_t *media;pn_media_lease_t lease;pn_book_id_t book,key;
    char directory[PN_JOURNAL_PATH_MAX],path[PN_JOURNAL_PATH_MAX];
    size_t count,dirty;pn_page_index_entry_t entries[PN_PAGE_INDEX_MAX];
    uint8_t changed[PN_PAGE_INDEX_MAX]; ///< 每槽未提交标记，随窗口移动，不重复写已保存页 / Per-slot dirty flags follow the window, avoiding rewrites of saved pages
    size_t build_slot;bool build_slot_known; ///< 游标槽位缓存，避免每个排版小步骤扫描PSRAM窗口 / Cached cursor slot avoids scanning the PSRAM window on every layout step
    pn_page_index_entry_t build_saved;bool build_saved_valid; ///< 最后已提交编译游标，窗口压力时保守回退 / Last committed build cursor for conservative pressure recovery
    char legacy[PN_JOURNAL_PATH_MAX]; ///< 仅在 TF 完整回读后退役可再生索引 / Retire a regenerable index only after verified TF publication
    bool blocked,backup_loaded; ///< 可选写失败本会话退避，以及完整验证的备份来源 / Session backoff after optional write failure and fully validated backup provenance
    bool tf,disk_valid,disk_backup,trust_known,trust_backup; ///< 后端、整表验证和可信根来源 / Backend, whole-table validation and trusted-root provenance
    uint32_t disk_count;uint64_t blocked_writes;void *writer;index_t *tf_next; ///< 磁盘页数、有界写任务与活动pin链 / Disk pages, bounded writer and active pin chain
    uint64_t log_end,log_base_end;uint32_t log_blocks;bool log_mode; ///< 追加链的已确认前缀，尾部不属于有效索引 / Committed append-chain prefix; trailing bytes are not valid index data
    index_range_t *ranges;size_t range_count,range_capacity; ///< 原池内可选块目录，申请失败走有界磁盘回扫 / Optional block directory in the original pool; allocation failure falls back to bounded disk scanning
    pn_media_t *trust_media;pn_media_lease_t trust_lease; ///< 内部可信根沿用原状态WRITE资格 / Internal trusted roots reuse the original state WRITE permission
    char trust_path[PN_JOURNAL_PATH_MAX];pn_book_id_t trust_hash[2],selected_hash; ///< 有界内部身份及当前实际读代 / Bounded internal identities and the actually consumed generation
    uint32_t floor_section;uint64_t floor_begin;bool floor_exclusive,have_floor; ///< RAM仍完整覆盖的磁盘后缀 / Disk suffix still completely covered by RAM
};
/// 固定宽度小端解码，不要求记录对齐；避免热循环逐字段做64位移位。/ Fixed-width little-endian decoding requires no record alignment and avoids per-field 64-bit shift loops.
static uint32_t get32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static uint64_t get(const uint8_t *p,unsigned n){return n==8?get32(p)|((uint64_t)get32(p+4)<<32):get32(p);}
static void put(uint8_t *p,uint64_t v,unsigned n){for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(v>>(8*i));}
static uint32_t crc(const uint8_t *p,size_t n){return pn_crc32_update(0,p,n);}
static void position_put(uint8_t *p,pn_xhtml_position_t v){put(p,v.element,8);put(p+8,v.offset,8);put(p+16,v.run,4);put(p+20,v.kind,4);}
static pn_xhtml_position_t position_get(const uint8_t *p){return (pn_xhtml_position_t){get(p,8),get(p+8,8),(uint32_t)get(p+16,4),(pn_xhtml_position_kind_t)get(p+20,4)};}
static void encode(uint8_t *p,const pn_page_index_entry_t *e){memset(p,0,RECORD);put(p,e->section,4);put(p+4,e->flags,4);put(p+8,e->begin,8);put(p+16,e->end,8);position_put(p+24,e->first);position_put(p+48,e->next);put(p+76,crc(p,76),4);}
static bool decode(const uint8_t *p,pn_page_index_entry_t *e){
    if(get(p+76,4)!=crc(p,76))return false;
    *e=(pn_page_index_entry_t){.section=(uint32_t)get(p,4),.flags=(unsigned)get(p+4,4),.begin=get(p+8,8),.end=get(p+16,8),.first=position_get(p+24),.next=position_get(p+48)};
    return e->begin<e->end && e->flags<=3 && (e->first.kind==PN_XHTML_ELEMENT || e->first.kind==PN_XHTML_TEXT_POSITION) && (e->next.kind==PN_XHTML_ELEMENT || e->next.kind==PN_XHTML_TEXT_POSITION);
}
#define BUILD_SECTION UINT32_MAX
static pn_page_index_entry_t *build_entry(index_t *i){
    if(!i->build_slot_known){i->build_slot=SIZE_MAX;for(size_t n=0;n<i->count;n++)if(i->entries[n].section==BUILD_SECTION && !i->entries[n].begin){i->build_slot=n;break;}i->build_slot_known=true;}
    return i->build_slot<i->count?&i->entries[i->build_slot]:NULL;
}
/// 合并会保留磁盘游标；RAM窗口没有该条不能清掉最后持久前缀。/ Merging retains the disk cursor; its absence from the RAM window must not erase the durable prefix.
static void build_remember(index_t *i){pn_page_index_entry_t *e=build_entry(i);if(e){i->build_saved_valid=true;i->build_saved=*e;}}
/// 未提交窗口可能被淘汰时撤回编译声明，不能把已丢页边界的前缀宣称完成。/ Rewind build claims when an uncommitted window may be evicted; dropped boundaries cannot count as a completed prefix.
static void build_rewind(index_t *i){
    pn_page_index_entry_t *e=build_entry(i);if(!e)return;
    if(i->build_saved_valid){*e=i->build_saved;i->changed[e-i->entries]=1;}
    else{size_t at=(size_t)(e-i->entries);memmove(e,e+1,(i->count-at-1)*sizeof *e);memmove(i->changed+at,i->changed+at+1,i->count-at-1);i->count--;i->build_slot=SIZE_MAX;i->build_slot_known=true;}
}
static pn_status_t checked(index_t *i){pn_status_t s=pn_cancel_checkpoint();return s==PN_OK?pn_media_validate(i->media,&i->lease):s;}
static pn_status_t pn_page_index_key_impl(const pn_book_id_t *book,const pn_style_t *style,const pn_text_source_t *primary,const pn_font_chain_t *chain,unsigned format,const pn_book_id_t *known_primary,pn_book_id_t *out){
    if(!book || !style || !primary || !chain || !out || chain->count>PN_FONT_CHAIN_MAX)return PN_INVALID;
    uint8_t bytes[274u+32u*(PN_FONT_CHAIN_MAX-2u)]={0};const char version[]="PN-layout-4/xhtml-2/freetype-2.14.3";memcpy(bytes,version,sizeof version);memcpy(bytes+40,book->sha256,32);
    const uint16_t values[]={style->pixels,style->line_percent,style->gap_percent,style->indent_em,style->margin,(uint16_t)style->tracking_percent};
    for(unsigned j=0;j<6;j++)put(bytes+72+2*j,values[j],2);
    put(bytes+84,format,4);put(bytes+88,684,2);put(bytes+90,1216,2);put(bytes+92,chain->count,4);
    // 6种布局严格隔离建键；竖屏横排与竖屏竖排保持历史键逐字节不变。
    // Strict 6-layout key isolation; portrait horizontal and portrait vertical keys remain byte-exact with legacy caches.
    if(pn_ui_landscape()){
        pn_landscape_prefs_t lp=pn_landscape_prefs_active();
        bool dual=pn_landscape_dual_active();
        uint32_t layout_flag=style->vertical?(dual?0xE0020000u:0xC0020000u):(dual?0x60020000u:0x40020000u);
        put(bytes+84,format|layout_flag,4);
        put(bytes+88,pn_flow_inline(style),2);
        put(bytes+90,pn_flow_block(style),2);
        // 双栏间距显式写入横屏布局键，防止不同间距间错页。/ Mix dual-column gutter explicitly into the landscape layout key to prevent stale page offsets.
        bytes[36]=dual?(uint8_t)lp.gutter_px:0u;
    }else if(style->vertical){
        put(bytes+84,format|0x80010000u,4);
        put(bytes+88,pn_flow_inline(style),2);
        put(bytes+90,pn_flow_block(style),2);
    }
    put(bytes+192,(uint32_t)pn_style_body_top(style),4);put(bytes+196,(uint32_t)pn_style_body_height(style),4);
    put(bytes+200,1u|((uint32_t)(uint16_t)style->margin_right_delta<<16),4);
    uint32_t chapter_key=((style->comic&PN_COMIC_ON)?32u:0u)|((uint32_t)style->chapter_scale_percent<<8)|((uint32_t)style->chapter_align<<16)|((uint32_t)style->chapter_gap<<20)|((uint32_t)style->chapter_bold<<24);
    if(pn_style_has_chapter_body(style))bytes[37]=(style->chapter_style==PN_CHAPTER_OPEN_FRAME || style->chapter_style==PN_CHAPTER_ROUND_BADGE)?3:2;
    if(style->chapter_style>PN_CHAPTER_RAIL){
        // 样式编号独占一字节，避免新版高位与原版布局键相撞。/ A dedicated byte distinguishes the full design ID from legacy layout keys.
        if(pn_chapter_split_numeral(style->chapter_style))bytes[37]=4;
        bytes[39]=style->chapter_style;chapter_key|=8u;
        if(pn_chapter_uses_source_label(style->chapter_style))chapter_key|=16u;
        // 八款图形章首收紧了行高，旧页图和分页锚点需重新生成。/ Rebuild page images and anchors for the tighter graphic openers.
        chapter_key|=style->chapter_style>=PN_CHAPTER_OPEN_FRAME?128u:64u;
        // 分别更新艺术章首和其余已调整款式的缓存身份。/ Distinguish the art plates and the other revised openers from their earlier caches.
        switch(style->chapter_style){
            case PN_CHAPTER_DRYBRUSH:case PN_CHAPTER_ENGRAVED_WAVE:chapter_key|=128u;break;
            case PN_CHAPTER_RAIN:case PN_CHAPTER_FAULT:case PN_CHAPTER_TICKET:chapter_key|=32u;break;
            default:break;
        }
    }
    // 全书无<h1>段落标题识别与TXT章名扩展仅影响启用章节排版的配置，旧样式缓存按需换代。
    // Book-wide non-<h1> EPUB heading promotion and expanded TXT heading rules affect styled chapter layouts only; refresh those caches.
    if(pn_style_has_chapter_body(style))bytes[37]=(uint8_t)(bytes[37]+8u);
    put(bytes+204,(style->hide_images?2u:1u)|(style->hide_bars?4u:0u)|chapter_key,4); // 正文几何、去上下栏、图片与章节排版键；默认键不变 / Body geometry, bar/image policy and chapter heading keys; default keys stay unchanged
    pn_book_id_t digest;pn_status_t s=PN_OK;if(known_primary)digest=*known_primary;else s=pn_font_source_identity(primary,&digest);if(s!=PN_OK)return s;memcpy(bytes+96,digest.sha256,32);
    for(unsigned j=0;j<chain->count;j++){const pn_text_source_t *source=&chain->sources[j];s=pn_font_source_identity(source,&digest);if(s!=PN_OK)return s;size_t off=j<2u?(128u+32u*j):(274u+32u*(j-2u));memcpy(bytes+off,digest.sha256,32);}
    // 新引号配对改变可能的分页和字体度量；只换代引号格式已启用的缓存。/ New quote pairing can change pagination and metrics; invalidate caches only when quote formatting is enabled.
    if(style->quote_flags&PN_STYLE_QUOTE_ENABLED)bytes[38]=1;
    unsigned typography=pn_style_type_options(style);put(bytes+208,typography,2);
    size_t len=typography?210u:208u;
    if(pn_style_font_selected(&style->chapter_font) || pn_style_font_selected(&style->quote_font)){
        memcpy(bytes+210,style->chapter_font.sha256,32);memcpy(bytes+242,style->quote_font.sha256,32);
        len=274u;
    }
    if(chain->count>2u)len=274u+32u*(chain->count-2u);
    return pn_identity_bytes(bytes,len,out);
}
pn_status_t pn_page_index_key(const pn_book_id_t *book,const pn_style_t *style,const pn_text_source_t *primary,const pn_font_chain_t *chain,unsigned format,pn_book_id_t *out){
    return pn_page_index_key_known(book,style,primary,chain,format,NULL,out);
}
pn_status_t pn_page_index_key_known(const pn_book_id_t *book,const pn_style_t *style,const pn_text_source_t *primary,const pn_font_chain_t *chain,unsigned format,const pn_book_id_t *known_primary,pn_book_id_t *out){
    pn_profile_span_t span;pn_profile_begin(&span,chain?chain->pool:NULL,"font.layout-key");
    pn_status_t status=pn_page_index_key_impl(book,style,primary,chain,format,known_primary,out);pn_profile_end(&span,status);return status;
}
static pn_status_t index_read(index_t *i,const char *path,bool publish){
    if(publish)i->build_slot_known=false;
    FILE *f=fopen(path,"rb");if(!f)return PN_EMPTY;uint8_t data[HEADER];pn_status_t s=PN_OK;size_t count=0;
    bool valid=fread(data,1,HEADER,f)==HEADER && !memcmp(data,"PNPI",4) && get(data+4,4)==1 && !memcmp(data+8,i->book.sha256,32) && !memcmp(data+40,i->key.sha256,32) && get(data+76,4)==crc(data,76) && get(data+72,4)<=PN_PAGE_INDEX_MAX;
    if(valid)count=(size_t)get(data+72,4);
    for(size_t j=0;valid && j<count;j++){s=checked(i);if(s!=PN_OK)break;pn_page_index_entry_t e;valid=fread(data,1,RECORD,f)==RECORD && decode(data,&e);if(valid && publish)i->entries[j]=e;}
    if(valid && s==PN_OK)valid=fgetc(f)==EOF && !ferror(f);
    if(fclose(f))valid=false;
    if(s==PN_OK)s=checked(i);
    if(s==PN_OK && !valid)s=PN_CORRUPT;
    if(publish){i->count=s==PN_OK?count:0;i->backup_loaded=s==PN_OK && strlen(path)>4 && !strcmp(path+strlen(path)-4,".bak");}
    return s;
}
static pn_status_t index_load(void *ctx,const char *path){return index_read(ctx,path,true);}
pn_status_t pn_page_index_open(pn_page_index_t *h,pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *root,const pn_book_id_t *book,const pn_book_id_t *key){
    if(!h || h->impl || !pool || !media || !lease || !root || !book || !key)return PN_INVALID;
    if(lease->access!=PN_MEDIA_WRITE)return PN_INVALID;
    pn_status_t s=pn_media_validate(media,lease);if(s!=PN_OK)return s;
    index_t *i=pn_alloc_tagged(pool,PN_MEM_INDEX,sizeof *i);if(!i)return PN_NO_MEMORY;*i=(index_t){.pool=pool,.media=media,.lease=*lease,.book=*book,.key=*key};
    char hash[65];for(unsigned j=0;j<32;j++)snprintf(hash+2*j,3,"%02x",book->sha256[j]);
    int a=snprintf(i->directory,sizeof i->directory,"%s/indexes",root),b=snprintf(i->path,sizeof i->path,"%s/%s.pni",i->directory,hash);
    if(a<0 || b<0 || (size_t)a>=sizeof i->directory || (size_t)b>=sizeof i->path){pn_free(i);return PN_LIMIT;}
    s=pn_cache_file_load(media,lease,i->path,index_load,i);if(pn_cache_file_miss(s))s=PN_OK;
    if(s==PN_OK)s=checked(i);
    if(s!=PN_OK){pn_free(i);return s;}
    h->impl=i;return PN_OK;
}
#include "pn_page_index_tf.inc"
// 用现有页表编码保存一个可丢弃的自然末页；不在翻页路径强制提交整张 TF 页表。
// Persist one disposable natural tail using the index codec without forcing a full TF commit on page turns.
typedef struct {
    pn_journal_files_t files; ///< 内部状态双槽 / Internal state slots
    pn_record_t record; ///< 已校验的日志记录 / Verified journal record
    char paths[2][PN_JOURNAL_PATH_MAX]; ///< 固定路径 / Fixed paths
    uint8_t payload[68+RECORD]; ///< 版本、书籍、排版和页表项 / Version, book, layout and index entry
} tail_io_t;
static bool valid_tail(const pn_page_index_entry_t *e){
    return e->section!=BUILD_SECTION && e->begin<UINT64_MAX && e->end==UINT64_MAX && !e->flags &&
        e->first.element && (e->first.kind==PN_XHTML_TEXT_POSITION ||
        (e->first.kind==PN_XHTML_ELEMENT && !e->first.offset && !e->first.run));
}
pn_status_t pn_page_index_tail(pn_page_index_t *h,const char *root,pn_page_index_entry_t *entry,bool save){
    if(!h || !h->impl || !root || !*root || !entry || (save && !valid_tail(entry)))return PN_INVALID;
    index_t *i=h->impl;
    if(!i->tf)return PN_EMPTY;
    pn_status_t s=checked(i);if(s!=PN_OK)return s;
    tail_io_t *t=pn_alloc_tagged(i->pool,PN_MEM_INDEX,sizeof *t);if(!t)return PN_NO_MEMORY;
    for(unsigned j=0;j<2;j++){
        int n=snprintf(t->paths[j],sizeof t->paths[j],"%s/epub-tail.%c",root,'a'+j);
        if(n<0 || (size_t)n>=sizeof t->paths[j]){pn_free(t);return PN_LIMIT;}
    }
    pn_journal_io_t io;
    s=pn_journal_files_init(&t->files,i->trust_media,&i->trust_lease,t->paths[0],t->paths[1],&io);
    if(s!=PN_OK){pn_free(t);return s;}
    memcpy(t->payload,"PNT1",4);memcpy(t->payload+4,i->book.sha256,32);memcpy(t->payload+36,i->key.sha256,32);
    s=pn_journal_load(&io,&t->record);
    bool match=s==PN_OK && t->record.size==sizeof t->payload && !memcmp(t->record.payload,t->payload,68);
    if(!save && s==PN_OK){
        pn_page_index_entry_t found;
        if(!match || !decode(t->record.payload+68,&found) || !valid_tail(&found))s=PN_EMPTY;
        else *entry=found;
    }else if(save && (s==PN_OK || s==PN_EMPTY)){
        encode(t->payload+68,entry);
        if(!match || memcmp(t->record.payload+68,t->payload+68,RECORD)){
            uint64_t available=0;s=PN_OK;
            if(capacity_port)s=capacity_port(capacity_ctx,&available);
            else{struct statvfs fs;if(statvfs(root,&fs))s=PN_IO;else available=(uint64_t)fs.f_bavail*fs.f_frsize;}
            if(s==PN_OK && available<65536u+PN_JOURNAL_RECORD_MAX)s=PN_NO_MEMORY;
            if(s==PN_OK)s=pn_journal_save(&io,t->payload,sizeof t->payload);
        }
    }
    pn_free(t);return s;
}
bool pn_page_index_near(pn_page_index_t *h,uint32_t section,uint64_t before,bool strict,pn_page_index_entry_t *out){
    if(!h || !h->impl || !out)return false;
    index_t *i=h->impl;bool found=false;
    for(size_t j=0;j<i->count;j++){pn_page_index_entry_t *e=&i->entries[j];if(e->section==section && (strict?e->begin<before:e->begin<=before) && (!found || e->begin>=out->begin)){*out=*e;found=true;}}
    if(i->tf && !(found && ((!strict && out->begin==before) || tf_window_covers(i,out)))){
        pn_page_index_entry_t disk;if(tf_near(i,section,before,strict,&disk) && (!found || disk.begin>out->begin)){*out=disk;found=true;}
    }
    return found;
}
void pn_page_index_add(pn_page_index_t *h,const pn_page_index_entry_t *e){
    if(!h || !h->impl || !e || e->begin>=e->end)return;
    index_t *i=h->impl;
    for(size_t j=0;j<i->count;j++)if(i->entries[j].section==e->section && i->entries[j].begin==e->begin){uint8_t old[RECORD],next[RECORD];encode(old,&i->entries[j]);encode(next,e);if(memcmp(old,next,RECORD)){if(i->tf)tf_abort(i);i->entries[j]=*e;i->changed[j]=1;i->dirty++;}return;}
    if(i->tf)tf_abort(i);
    if(i->tf && i->count==PN_PAGE_INDEX_MAX && i->dirty>=PN_PAGE_INDEX_MAX)build_rewind(i);
    if(i->count==PN_PAGE_INDEX_MAX){if(i->tf)tf_window_drop(i,&i->entries[0]);memmove(i->entries,i->entries+1,(PN_PAGE_INDEX_MAX-1)*sizeof *e);memmove(i->changed,i->changed+1,PN_PAGE_INDEX_MAX-1);i->count--;if(i->build_slot_known && i->build_slot!=SIZE_MAX)i->build_slot=i->build_slot?i->build_slot-1:SIZE_MAX;}
    if(e->section==BUILD_SECTION && !e->begin){i->build_slot=i->count;i->build_slot_known=true;}
    i->changed[i->count]=1;i->entries[i->count++]=*e;i->dirty++;
}
// 仅清理固定扩展名缓存，预留64KiB给独立状态。/ Evict only owned cache extensions, reserving 64 KiB for independent state.
static pn_status_t quota(index_t *i,size_t incoming){
    uint64_t available=0;
    if(capacity_port){pn_status_t s=capacity_port(capacity_ctx,&available);if(s!=PN_OK)return s;}
    else{struct statvfs fs;if(statvfs(i->directory,&fs))return PN_IO;available=(uint64_t)fs.f_bavail*fs.f_frsize;}
    if(available<incoming+65536u)return PN_NO_MEMORY;
    for(;;){DIR *dir=opendir(i->directory);if(!dir)return PN_IO;size_t total=0;time_t oldest=0;char victim[PN_JOURNAL_PATH_MAX]={0};
        struct dirent *entry;while((entry=readdir(dir))){pn_status_t s=checked(i);if(s!=PN_OK){closedir(dir);return s;}size_t n=strlen(entry->d_name);bool temporary=n==72 && !strcmp(entry->d_name+64,".pni.tmp"),backup=n==72 && !strcmp(entry->d_name+64,".pni.bak");if((n!=68 || strcmp(entry->d_name+64,".pni")) && !temporary && !backup)continue;
            bool owned=true;for(unsigned j=0;j<64;j++)if(!strchr("0123456789abcdef",entry->d_name[j]))owned=false;if(!owned)continue;
            char p[PN_JOURNAL_PATH_MAX];int k=snprintf(p,sizeof p,"%s/%s",i->directory,entry->d_name);if(k<0 || (size_t)k>=sizeof p || !strcmp(p,i->path))continue;
            struct stat st;
#ifdef ESP_PLATFORM
            int ok=stat(p,&st);
#else
            int ok=lstat(p,&st);
#endif
            if(ok || !S_ISREG(st.st_mode) || st.st_size<0)continue;
            if(temporary){(void)remove(p);continue;}
            if(backup && i->backup_loaded && !strncmp(p,i->path,strlen(i->path)))continue;
            total+=(size_t)st.st_size;if(!*victim || st.st_mtime<oldest){oldest=st.st_mtime;strcpy(victim,p);}}
        closedir(dir);if(total+incoming<=QUOTA)return PN_OK;if(!*victim || remove(victim))return PN_IO;
    }
}
static pn_status_t index_flush(pn_page_index_t *h,bool force){
    if(!h || !h->impl)return PN_EMPTY;
    if(((index_t *)h->impl)->tf){
        index_t *index=h->impl;
        pn_status_t result=tf_flush(index,force);
        if(result==PN_OK && *index->legacy && !index->dirty && !index->writer && index->disk_valid &&
           pn_media_validate(index->trust_media,&index->trust_lease)==PN_OK &&
           checked(index)==PN_OK && index_read(index,index->legacy,false)==PN_OK){
            (void)remove(index->legacy);index->legacy[0]=0;
        }
        return result;
    }
    index_t *i=h->impl;if(i->blocked || !i->dirty || (!force && i->dirty<16))return PN_EMPTY;
    pn_status_t s=checked(i);if(s!=PN_OK)return s;if(mkdir(i->directory,0700) && errno!=EEXIST)return PN_IO;
    s=quota(i,HEADER+RECORD*i->count);if(s!=PN_OK)return s;
    char temporary[PN_JOURNAL_PATH_MAX];int n=snprintf(temporary,sizeof temporary,"%s.tmp",i->path);if(n<0 || (size_t)n>=sizeof temporary)return PN_LIMIT;
    FILE *f=fopen(temporary,"wb");if(!f)return PN_IO;uint8_t data[HEADER]={0};memcpy(data,"PNPI",4);put(data+4,1,4);memcpy(data+8,i->book.sha256,32);memcpy(data+40,i->key.sha256,32);put(data+72,i->count,4);put(data+76,crc(data,76),4);
    if(fwrite(data,1,HEADER,f)!=HEADER)s=PN_IO;
    for(size_t j=0;s==PN_OK && j<i->count;j++){s=checked(i);if(s!=PN_OK)break;encode(data,&i->entries[j]);if(fwrite(data,1,RECORD,f)!=RECORD)s=PN_IO;}
    if(s==PN_OK && (fflush(f) || fsync(fileno(f))))s=PN_IO;
    if(fclose(f) && s==PN_OK)s=PN_IO;
    if(s==PN_OK)s=checked(i);
    if(s==PN_OK)s=index_read(i,temporary,false);
    char backup[PN_JOURNAL_PATH_MAX+4];snprintf(backup,sizeof backup,"%s.bak",i->path);pn_cache_commit_t commit={0};
    if(s==PN_OK){s=pn_cache_commit_begin(&commit,i->media,&i->lease,i->path,temporary,backup);commit.preserve_backup=i->backup_loaded;}
    if(s==PN_OK){do{s=pn_cache_commit_step(&commit);}while(s==PN_BUSY);}
    if(s!=PN_OK){pn_cache_commit_abort(&commit);if(pn_media_validate(i->media,&i->lease)==PN_OK)(void)remove(temporary);}else{i->dirty=0;i->backup_loaded=false;}return s;
}
pn_status_t pn_page_index_flush(pn_page_index_t *h,bool force){
    pn_profile_span_t span;pn_profile_begin(&span,h && h->impl?((index_t *)h->impl)->pool:NULL,"storage.page-index");
    pn_status_t status=index_flush(h,force);if(h && h->impl && !((index_t *)h->impl)->tf && status!=PN_EMPTY && pn_cache_file_miss(status))((index_t *)h->impl)->blocked=true;pn_profile_end(&span,status);return status;
}
bool pn_page_index_pending(const pn_page_index_t *h){if(!h || !h->impl)return false;index_t *i=h->impl;return !i->blocked && (i->dirty || i->writer || (i->tf && tf_compact_due(i)));}
void pn_page_index_close(pn_page_index_t *h){if(h){if(h->impl){index_t *i=h->impl;if(i->tf){tf_abort(i);tf_unlink(i);}pn_free(i->ranges);}pn_free(h->impl);h->impl=NULL;}}
void pn_page_index_abort(pn_page_index_t *h){if(h && h->impl && ((index_t *)h->impl)->tf)tf_abort(h->impl);}
bool pn_page_index_is_tf(const pn_page_index_t *h){return h && h->impl && ((const index_t *)h->impl)->tf;}

static void build_decode(const pn_page_index_entry_t *e,pn_book_index_state_t *out){
    *out=(pn_book_index_state_t){0};if(!e || !e->first.element)return;
    out->section=(uint32_t)(e->first.element-1);out->pages=e->first.run;out->offset=e->first.offset;out->position=e->next;out->complete=(e->flags&1u)!=0;out->paragraph=(e->flags&2u)!=0;
}
static bool build_same(const pn_book_index_state_t *a,const pn_book_index_state_t *b){return a->section==b->section && a->pages==b->pages && a->offset==b->offset && a->paragraph==b->paragraph && a->complete==b->complete && a->position.element==b->position.element && a->position.run==b->position.run && a->position.offset==b->position.offset && a->position.kind==b->position.kind;}
pn_status_t pn_page_index_build_state(pn_page_index_t *h,pn_book_index_state_t *out){
    if(!h || !h->impl || !out)return PN_INVALID;
    index_t *i=h->impl;if(!i->tf)return PN_EMPTY;pn_status_t s=checked(i);if(s!=PN_OK)return s;
    pn_page_index_entry_t *e=build_entry(i);build_decode(e?e:i->build_saved_valid?&i->build_saved:NULL,out);return PN_OK;
}
pn_status_t pn_page_index_build_advance(pn_page_index_t *h,const pn_book_index_state_t *before,const pn_book_index_state_t *next){
    if(!before || !next || next->pages>65535 || next->section>65535)return PN_LIMIT;
    pn_book_index_state_t current;pn_status_t s=pn_page_index_build_state(h,&current);if(s!=PN_OK)return s;if(!build_same(before,&current))return PN_STALE_JOB;
    pn_page_index_entry_t e={.section=BUILD_SECTION,.begin=0,.end=1,.first={.element=(uint64_t)next->section+1,.offset=next->offset,.run=next->pages,.kind=PN_XHTML_ELEMENT},.next=next->position,.flags=(next->complete?1u:0u)|(next->paragraph?2u:0u)};
    pn_page_index_add(h,&e);return PN_OK;
}
bool pn_page_index_build_saved(pn_page_index_t *h){
    if(!h || !h->impl)return false;
    index_t *i=h->impl;if(!i->build_saved_valid)return false;
    pn_page_index_entry_t *e=build_entry(i);pn_book_index_state_t now,saved;build_decode(e?e:&i->build_saved,&now);build_decode(&i->build_saved,&saved);return build_same(&now,&saved);
}

static void migration_release(pn_page_migration_t *m){
    pn_page_index_close(&m->index);
    if(m->read.ticket)(void)pn_media_release(m->read.owner,&m->read);
    if(m->write.ticket)(void)pn_media_release(m->write.owner,&m->write);
}
void pn_page_migrate_abort(pn_page_migration_t *m){
    if(!m)return;
    migration_release(m);
    if(m->dir)closedir(m->dir);
    *m=(pn_page_migration_t){0};
}
pn_status_t pn_page_migrate_step(pn_page_migration_t *m,pn_pool_t *pool,pn_media_t *state,pn_media_t *sd,const char *root,const char *tf){
    if(!m || !pool || !state || !sd || !root || !tf || strlen(root)>270)return PN_INVALID;
    pn_status_t s=pn_cancel_checkpoint();
    if(s==PN_OK && (!sd->available || sd->usb_pending || !state->available))s=PN_CANCELLED;
    if(s!=PN_OK){pn_page_migrate_abort(m);return s;}
    if(m->index.impl){
        s=pn_page_index_flush(&m->index,true);
        if(s==PN_BUSY)return s;
        migration_release(m);
        return s==PN_CANCELLED || s==PN_STALE_MEDIA?s:PN_BUSY;
    }
    char path[PN_JOURNAL_PATH_MAX];
    if(!m->dir){
        snprintf(path,sizeof path,"%s/indexes",root);
        m->dir=opendir(path);if(!m->dir)return errno==ENOENT?PN_EMPTY:PN_IO;
    }
    errno=0;struct dirent *e=readdir(m->dir);
    if(!e){s=errno?PN_IO:PN_EMPTY;pn_page_migrate_abort(m);return s;}
    if(strlen(e->d_name)!=68 || strcmp(e->d_name+64,".pni") || strspn(e->d_name,"0123456789abcdef")!=64)return PN_BUSY;
    snprintf(path,sizeof path,"%s/indexes/%.68s",root,e->d_name);
    s=pn_media_acquire(state,PN_MEDIA_WRITE,&m->write);
    if(s==PN_OK)s=pn_media_acquire(sd,PN_MEDIA_READ,&m->read);
    if(s!=PN_OK){migration_release(m);return s;}
    // 仅从当前文件提取候选键，仍须逐条 CRC 和完整 TF 回读。/ Read tentative keys only. Require per-record CRC and verified TF readback.
    FILE *f=fopen(path,"rb");uint8_t header[HEADER];s=PN_EMPTY;
    if(f){
        if(fread(header,1,HEADER,f)==HEADER && !memcmp(header,"PNPI",4) && get32(header+4)==1 &&
           get32(header+76)==crc(header,76))s=PN_OK;
        if(fclose(f))s=PN_IO;
    }
    if(s==PN_OK){
        pn_book_id_t book,key;memcpy(book.sha256,header+8,32);memcpy(key.sha256,header+40,32);
        s=pn_page_index_open(&m->index,pool,state,&m->write,root,&book,&key);
        if(s==PN_OK){
            index_t *i=m->index.impl;
            if(!i->count || i->backup_loaded || strcmp(path,i->path))s=PN_EMPTY;
            else s=pn_page_index_use_tf(&m->index,sd,&m->read,tf);
        }
    }
    if(s!=PN_OK || !pn_page_index_pending(&m->index))migration_release(m);
    return s==PN_CANCELLED || s==PN_STALE_MEDIA?s:PN_BUSY;
}
