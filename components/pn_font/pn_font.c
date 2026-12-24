/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：受限TTF度量与4bpp字体绘制，包含常驻UI子集源。
 * English: bounded TTF metrics and 4bpp font drawing with a resident UI subset source.
 * 冻结：字体源保持有效；owner串行使用；不写设置或硬件。
 * Frozen: font source remains valid; serialized owner calls; no settings or hardware writes.
 */
#include "pn_dual_trace.h"
#include "pn_profile.h"
#include "pn_mem_attr.h"
#include "pn_font.h"
#include "pn_font_blob.h"
#include "pn_font_zbank.h"
#include "pn_font_composite.h"
#include "pn_cancel.h"
#include "pn_identity.h"
#include "pn_text_file.h"
#include "pn_font_asset.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include FT_TRUETYPE_TABLES_H
#include FT_SFNT_NAMES_H
#include FT_OUTLINE_H
#include <limits.h>
#include <string.h>
extern const pn_font_blob_t pn_ui_font_blob;
extern const size_t pn_ui_font_size;
extern const size_t pn_reading_font_size;
extern const size_t pn_harmony_font_size;
extern const uint8_t pn_harmony_font_sha256[32],pn_reading_font_sha256[32],pn_ui_font_sha256[32];
static pn_font_asset_t system_asset; ///< 产品owner唯一持有的外置系统字体 / External system face owned by the product owner
static pn_text_source_t system_source; ///< 消费者关闭前保持不变的借用源 / Borrowed source kept immutable until consumers close
static char system_path[PN_FONT_REFERENCE_PATH_MAX] PN_EXT_BSS_ATTR;
static pn_media_t *system_media;
pn_status_t pn_font_system_close(void){system_source=(pn_text_source_t){0};system_path[0]=0;system_media=NULL;return pn_font_asset_close(&system_asset);}
bool pn_font_system_available(void){return system_source.read_at && system_source.validate && system_source.validate(system_source.ctx)==PN_OK;}
bool pn_font_system_source(pn_text_source_t *out){
    if(!out || !pn_font_system_available())return false;
    *out=system_source;return true;
}
bool pn_font_system_retained(void){return system_asset.impl!=NULL;}
const char *pn_font_system_path(void){return system_path;}
pn_status_t pn_font_system_identity_reuse(const pn_text_source_t *target){
    if(!target)return PN_INVALID;
    return system_asset.impl?pn_text_file_identity_reuse(target,&system_source):PN_EMPTY;
}
pn_status_t pn_font_system_open(pn_pool_t *pool,pn_media_t *media,const char *path){
    if(!pool || !media || !path || !*path)return PN_INVALID;
    pn_status_t status=pn_cancel_checkpoint();if(status!=PN_OK)return status;
    if(system_asset.impl && system_media==media && !strcmp(system_path,path) && system_source.validate && system_source.validate(system_source.ctx)==PN_OK)return PN_OK;
    // 源验证中的取消也不能当作失效：保留旧句柄，交给下一前台请求复用。
    // Cancellation during source validation is not invalidation: retain the old handle for the next foreground request.
    status=pn_cancel_checkpoint();if(status!=PN_OK)return status;
    status=pn_font_system_close();if(status!=PN_OK)return status;
    pn_media_lease_t guard={0};status=pn_media_acquire(media,PN_MEDIA_READ,&guard);
    if(status==PN_OK)status=pn_font_asset_open(&system_asset,pool,media,&guard,path,0,24);
    if(status==PN_OK)status=pn_font_asset_source(&system_asset,&system_source);
    if(guard.ticket){pn_status_t released=pn_media_release(media,&guard);if(status==PN_OK)status=released;}
    if(status==PN_OK){strcpy(system_path,path);system_media=media;pn_font_asset_suspend(&system_asset);}else (void)pn_font_system_close();
    return status;
}
static pn_status_t harmony_read(void *,uint64_t,uint8_t *,size_t,size_t *);
static pn_status_t harmony_ui_read(void *,uint64_t,uint8_t *,size_t,size_t *);
static pn_status_t reading_read(void *,uint64_t,uint8_t *,size_t,size_t *);
static pn_status_t builtin_read(void *,uint64_t,uint8_t *,size_t,size_t *);
/* 字形缓存：同一字符在分页量宽和绘制各加载一次轮廓，而每次加载要经cmap二分和loca/glyf多次小读取，在SD/网络盘上很慢。
 * 缓存按（码点、像素高）记住字宽/缺字结果，再按（码点、像素高、亚像素偏移）记住渲染好的灰度位图。命中时仍先校验字体源，介质失效照常报错。
 * Glyph cache: layout measuring and drawing each loaded the same outline, and every load costs a cmap binary search plus several small loca/glyf reads, which is slow on SD or network drives.
 * It remembers advances/missing results by (code point, pixel height) and rendered gray bitmaps by (code point, pixel height, subpixel offset). Hits still validate the font source first, so lost media is reported as before. */
#define ADV_SLOTS 1024u
#define ADV_SLOTS_LARGE 2048u
#define INDEX_ADV_SLOTS 8192u
// 菜单多字号使用八路组相联，减少空槽仍多时的互相覆盖；大内存池（>=4MiB PSRAM）扩到2048槽/1MiB减少跨页驱逐。
// Eight-way sets reduce mixed-size menu collisions; large pools (>=4 MiB PSRAM) expand to 2048 slots / 1 MiB to avoid cross-screen eviction.
#define ADV_WAYS 8u
#define BMP_SLOTS 1024u
#define BMP_SLOTS_LARGE 2048u
#define BMP_WAYS 8u
#define BMP_BUDGET (704u*1024u)
#define BMP_ENTRY_MAX (64u*1024u)
typedef struct {uint32_t cp;uint16_t pixels;uint8_t state;int32_t advance;} adv_t; ///< state 0空槽 1有字 2缺字 / 0 empty slot, 1 present, 2 missing
typedef struct {uint32_t cp;uint8_t pixels,clarity;int8_t delta,weight;int left,top;uint16_t width:14,format:2;uint16_t rows;uint32_t age;uint16_t older,newer;uint8_t data[];} bmp_t;
typedef struct {
    pn_pool_t *pool;
#if PN_DUAL_DIAG
    unsigned face_id; ///< 会话匿名引擎号 / Anonymous session engine number
#endif
    pn_cache_owner_t cache; ///< 字形借用保护 / Glyph borrowing protection
    struct FT_MemoryRec_ memory;
    FT_Library library;
    FT_Face face;
    struct FT_StreamRec_ stream;
    pn_text_source_t source;
    pn_status_t source_error;
    pn_font_t ui_fallback; ///< HarmonyOS界面的独立中文回退引擎 / Separate CJK fallback engine for the HarmonyOS UI
    bool resident_ui; ///< 仅常驻界面源启用中文回退，外置字体仍报告真实缺字 / Only the resident UI source uses CJK fallback; external faces report real missing glyphs
    bool allocation_failed;
    adv_t *adv; ///< 按需分配的字宽表 / Advance table, allocated on demand
    unsigned adv_slots; ///< 实际字宽槽数，普通1024/大池2048或整书可选8192 / Actual metric slots, 1024/2048 normally or 8192 for indexing
    bmp_t **bmp; ///< 按需分配的位图指针表 / Bitmap pointer table, allocated on demand
    unsigned bmp_slots; ///< 实际位图槽数 / Actual bitmap slot count
    size_t bmp_budget; ///< 位图总预算 / Bitmap cache byte budget
    size_t cache_bytes; ///< 含头字形计费快照，查询无需扫描槽 / Charged glyph snapshot including headers, queried without scanning slots
    size_t bmp_bytes;
    uint16_t oldest,newest; ///< 字形槽下标加一，零表示空 / One-based LRU slot links, zero for empty
    uint32_t bmp_clock; ///< 组内LRU时钟，回绕时清零年龄 / Per-set LRU clock, clearing ages on wrap
    bool warming; ///< 可选光栅预热，禁止触碰呈现帧 / Optional raster warming without touching presentation frames
    int8_t weight; ///< 合成字重-4..12 / Synthetic weight -4..12
    bool deep; ///< CFF轮廓：字形载入须走深栈runner / CFF outlines: glyph loading must go through the deep-stack runner
    int8_t clarity; ///< 清晰度0..3，选择覆盖率曲线 / Sharpness 0..3 selecting the coverage curve
} engine_t;
static pn_font_deep_runner_t deep_runner;
void pn_font_set_deep_runner(pn_font_deep_runner_t runner){deep_runner=runner;}
/// 一次字形载入（可选合成字重与光栅），在调用方栈或深栈上执行。/ One glyph load (with optional synthetic weight and rasterizing), run on the caller's stack or the deep stack.
typedef struct {FT_Face face;FT_UInt glyph;FT_Int32 flags;FT_Pos strength;bool embolden;FT_Error error;} glyph_job_t;
static void glyph_job(void *ctx){
    glyph_job_t *j=ctx;j->error=FT_Load_Glyph(j->face,j->glyph,j->flags);
    // 合成字重：轮廓双向外扩/内缩约每级字号的1/192，再光栅；字宽沿用原值。/ Synthetic weight: grow or shrink the outline by about 1/192 of the size per level before rasterizing; advances keep their original values.
    if(!j->error && j->embolden){FT_GlyphSlot slot=j->face->glyph;
        if(slot->format==FT_GLYPH_FORMAT_OUTLINE)j->error=FT_Outline_EmboldenXY(&slot->outline,j->strength,j->strength);
        if(!j->error)j->error=FT_Render_Glyph(slot,FT_RENDER_MODE_NORMAL);}
}
/// CFF字形没有深栈时报内存不足，绝不在小栈上冒险。/ CFF glyphs without a deep stack report out-of-memory and never risk the small stack.
static FT_Error run_glyph(const engine_t *e,glyph_job_t *job){
    if(e->deep && deep_runner){if(!deep_runner(glyph_job,job))return FT_Err_Out_Of_Memory;}else glyph_job(job);
    return job->error;
}
static bool cache_allowed(const engine_t *e,size_t need){return (!e->pool->speculative || e->warming) && pn_cache_allow(e->pool,PN_CACHE_GLYPH,need); }
static unsigned hash_key(uint32_t cp,int pixels,int delta){uint32_t h=cp*2654435761u;h^=(uint32_t)pixels*40503u;h^=(uint32_t)(delta+64)*2246822519u;h^=h>>15;return h;}
static void *allocate(FT_Memory memory,long bytes) {
    engine_t *e=memory->user;if(bytes<=0)return NULL;
    void *result=pn_alloc_tagged(e->pool,PN_MEM_FONT,(size_t)bytes);if(!result)e->allocation_failed=true;return result;
}
static void release(FT_Memory memory,void *block){(void)memory;pn_free(block);}
static void *resize(FT_Memory memory,long old_size,long new_size,void *block) {
    if(new_size<=0){pn_free(block);return NULL;}
    void *result=allocate(memory,new_size);if(!result)return NULL;
    if(block && old_size>0)memcpy(result,block,(size_t)(old_size<new_size?old_size:new_size));
    pn_free(block);return result;
}
static pn_status_t ready(engine_t *e) {
    e->source_error=PN_OK;e->allocation_failed=false;
    if(e->source.validate){pn_status_t s=e->source.validate(e->source.ctx);if(s!=PN_OK){e->source_error=s;return s;}}
    return PN_OK;
}
pn_status_t pn_font_source_ready(const pn_font_t *font){pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;return font && font->impl?ready(font->impl):PN_INVALID;}
pn_status_t pn_font_source(const pn_font_t *font,pn_text_source_t *out){
    if(!font || !font->impl || !out)return PN_INVALID;
    *out=((const engine_t *)font->impl)->source;return PN_OK;
}
bool pn_font_source_same(const pn_text_source_t *a,const pn_text_source_t *b){
    if(!a || !b || !a->read_at || !b->read_at)return false;
    if(a->read_at==b->read_at && a->ctx==b->ctx && a->size==b->size)return true;
    if(!a->ctx && !b->ctx && a->size==b->size){
        bool ah=(a->read_at==harmony_read || a->read_at==harmony_ui_read) && a->size==pn_harmony_font_size;
        bool bh=(b->read_at==harmony_read || b->read_at==harmony_ui_read) && b->size==pn_harmony_font_size;
        if(ah && bh)return true;
        if(a->read_at==reading_read && b->read_at==reading_read && a->size==pn_reading_font_size)return true;
        if(a->read_at==builtin_read && b->read_at==builtin_read && a->size==pn_ui_font_size)return true;
    }
    return pn_text_file_same(a,b);
}
static unsigned long stream_read(FT_Stream stream,unsigned long offset,unsigned char *buffer,unsigned long count) {
    engine_t *e=stream->descriptor.pointer;
    if((uint64_t)offset>e->source.size){e->source_error=PN_IO;return count?0:1;}
    if(e->source.validate){pn_status_t s=e->source.validate(e->source.ctx);if(s!=PN_OK){e->source_error=s;return count?0:1;}}
    if(!count)return 0;
    if((uint64_t)count>e->source.size-offset){e->source_error=PN_IO;return 0;}
    size_t total=0;
    while(total<count){size_t n=0;pn_status_t s=e->source.read_at(e->source.ctx,(uint64_t)offset+total,buffer+total,count-total,&n);
        if(s!=PN_OK || !n || n>count-total){e->source_error=s!=PN_OK?s:PN_IO;break;}total+=n;}
    return (unsigned long)total;
}
static pn_status_t result(engine_t *e,FT_Error error) {
    if(e->source_error!=PN_OK)return e->source_error;
    if(e->allocation_failed || error==FT_Err_Out_Of_Memory)return PN_NO_MEMORY;
    return error?PN_CORRUPT:PN_OK;
}
/// 仅回收本face的可重建字形；回退引擎独立注册。/ Reclaim only this face's rebuildable glyphs; fallback engines register independently.
static size_t glyph_bytes(void *ctx){return ((engine_t *)ctx)->cache_bytes;}
static void *glyph_alloc(engine_t *e,size_t bytes){void *p=pn_cache_alloc(e->pool,PN_CACHE_GLYPH,PN_MEM_FONT,bytes);e->cache_bytes+=pn_alloc_size(p);return p;}
static void glyph_drop(void *ctx){engine_t *e=ctx;
    PN_TRACE("PNDROP %u reclaimed\n",e->face_id);
    if(e->bmp){for(unsigned i=0;i<e->bmp_slots;i++)pn_free(e->bmp[i]);pn_free(e->bmp);e->bmp=NULL;e->bmp_slots=0;}pn_free(e->adv);e->adv=NULL;e->adv_slots=0;e->bmp_bytes=0;e->cache_bytes=0;e->oldest=e->newest=0;}
/// 八路组相联LRU时间戳，回绕时清零年龄。/ Eight-way set-associative LRU stamp, clearing ages on wrap.
static uint32_t bitmap_stamp(engine_t *e){if(++e->bmp_clock)return e->bmp_clock;if(e->bmp)for(unsigned i=0;i<e->bmp_slots;i++)if(e->bmp[i])e->bmp[i]->age=0;return ++e->bmp_clock;}
// 八路查找不变，跨组按使用顺序回收，避免字节预算先于槽位耗尽后永久拒绝新字。
// Keep eight-way lookup and recycle across sets when the byte budget fills before the slots.
static void bitmap_unlink(engine_t *e,bmp_t *b){
    if(b->older)e->bmp[b->older-1]->newer=b->newer;else e->oldest=b->newer;
    if(b->newer)e->bmp[b->newer-1]->older=b->older;else e->newest=b->older;
}
static void bitmap_touch(engine_t *e,bmp_t **slot){
    bmp_t *b=*slot;
    uint16_t id=(uint16_t)(slot-e->bmp+1);
    if(e->newest==id)return;
    if(b->newer)bitmap_unlink(e,b);
    b->older=e->newest;b->newer=0;
    if(e->newest)e->bmp[e->newest-1]->newer=id;else e->oldest=id;
    e->newest=id;
}
static void bitmap_remove(engine_t *e,bmp_t **slot){
    bmp_t *b=*slot;if(!b)return;
    bitmap_unlink(e,b);
    e->bmp_bytes-=pn_alloc_size(b);
    e->cache_bytes-=pn_alloc_size(b);pn_free(b);*slot=NULL;
}
static size_t glyph_trim(void *ctx,size_t target){
    engine_t *e=ctx;
    if(pn_cache_owner_protected(e->pool,&e->cache))return 0;
    if(!target)return e->bmp_bytes;
    size_t before=e->bmp_bytes;
    while(e->oldest && before-e->bmp_bytes<target){
        PN_TRACE("PNEVICT %u %u reclaimed\n",e->face_id,(unsigned)e->oldest-1);
        bitmap_remove(e,&e->bmp[e->oldest-1]);
    }
    return before-e->bmp_bytes;
}
static void bitmap_room(engine_t *e,size_t bytes){
    pn_pool_t *p=e->pool;
    if(!e->bmp || (p->speculative && !e->warming) || bytes>e->bmp_budget)return;
    size_t cap=p->cache_caps[PN_CACHE_GLYPH];
    // 只在字形分类内留出轮廓加载空间，不改变总池或前台保留量。
    // Leave outline scratch within the glyph cap without changing the pool or foreground reserve.
    size_t need=bytes+(cap>=256u*1024u?64u*1024u:0);
    if(need>cap || (p->speculative && cap<256u*1024u))return;
    pn_cache_snapshot(p);
    size_t used=p->cache_stats[PN_CACHE_GLYPH].bytes;
    // 低余量时只用当前字形占用和剩余可选空间，避免挤掉邻页或前台工作区。
    // Under pressure, restrict growth to current glyphs plus room above the foreground reserve.
    if(pn_pool_available(p)<p->cache_reserve)return;
    size_t spare=pn_pool_available(p)-p->cache_reserve;
    if(used<cap && spare<cap-used)cap=used+spare;
    if(cap<need)return;
    for(unsigned n=0;n<32 && (used>cap-need || e->bmp_bytes+bytes>e->bmp_budget);n++){
        engine_t *victim=e;
        // 预热只轮换自身；前台可平衡同池中未借用的字体。/ Warming stays local. Foreground may balance unpinned faces.
        if(!p->speculative && e->bmp_bytes+bytes<=e->bmp_budget){
            for(pn_cache_owner_t *o=p->caches;o;o=o->next){
                if(pn_cache_owner_protected(p,o) || o->drop!=glyph_drop)continue;
                engine_t *other=o->ctx;
                if(other->bmp_bytes>victim->bmp_bytes)victim=other;
            }
        }
        if(!victim->oldest)break;
        bmp_t **slot=&victim->bmp[victim->oldest-1];
        used-=pn_alloc_size(*slot);
        PN_TRACE("PNEVICT %u %u %s\n",victim->face_id,(unsigned)(slot-victim->bmp),victim==e?"self_lru":"cross_face_lru");
        bitmap_remove(victim,slot);
    }
}
void pn_font_trim(pn_font_t *font){
    if(!font || !font->impl)return;
    engine_t *e=font->impl;
    pn_font_trim(&e->ui_fallback);
    glyph_drop(e);
}
pn_status_t pn_font_weight(pn_font_t *font,int level){
    if(!font || !font->impl || level< -4 || level>12)return PN_INVALID;
    engine_t *e=font->impl;if(e->weight==level)return PN_OK;
    e->weight=(int8_t)level;
    return e->ui_fallback.impl?pn_font_weight(&e->ui_fallback,level):PN_OK;
}
int pn_font_weight_level(const pn_font_t *font){return font && font->impl?((const engine_t *)font->impl)->weight:0;}
pn_status_t pn_font_clarity(pn_font_t *font,int level){
    if(!font || !font->impl || level<0 || level>3)return PN_INVALID;
    engine_t *e=font->impl;if(e->clarity==level)return PN_OK;
    e->clarity=(int8_t)level;
    return e->ui_fallback.impl?pn_font_clarity(&e->ui_fallback,level):PN_OK;
}
int pn_font_clarity_level(const pn_font_t *font){return font && font->impl?((const engine_t *)font->impl)->clarity:0;}
void pn_font_close(pn_font_t *font) {
    if(!font || !font->impl)return;
    engine_t *e=font->impl;
    PN_TRACE("PNFACE %u close\n",e->face_id);
    pn_cache_detach(&e->cache);pn_font_trim(font);pn_font_close(&e->ui_fallback);
    if(e->face)FT_Done_Face(e->face);
    if(e->library)FT_Done_Library(e->library);
    pn_free(e);font->impl=NULL;font->pixels=0;
}
pn_status_t pn_font_move(pn_font_t *destination,pn_font_t *source,pn_pool_t *pool){
    if(!destination || !source || destination==source || !pool)return PN_INVALID;
    if(destination->impl)return PN_BUSY;
    if(!source->impl)return PN_EMPTY;
    if(((engine_t *)source->impl)->pool!=pool)return PN_INVALID;
    *destination=*source;*source=(pn_font_t){0};return PN_OK;
}
static pn_status_t pn_font_open_impl(pn_font_t *font,pn_pool_t *pool,const pn_text_source_t *source,int pixels,bool direct) {
    if(!font || !pool || !source || !source->read_at || pixels<8 || pixels>128)return PN_INVALID;
    if(font->impl)return PN_BUSY;
    if(source->size<12)return PN_CORRUPT;
    if(source->size>32u*1024u*1024u)return PN_LIMIT;
    if(source->validate){pn_status_t s=source->validate(source->ctx);if(s!=PN_OK)return s;}
    // 所有文件字体共用源端缓存；未知/跨池源保留原读取路径。/ All file fonts share their source cache; unknown or cross-pool sources retain their existing read path.
    (void)pn_text_file_cache_font(source,pool);
    engine_t *e=pn_alloc_tagged(pool,PN_MEM_FONT,sizeof *e);if(!e)return PN_NO_MEMORY;memset(e,0,sizeof *e);e->pool=pool;e->source=*source;
#if PN_DUAL_DIAG
    static atomic_uint sequence;
    e->face_id=atomic_fetch_add(&sequence,1)+1;
    PN_TRACE("PNFACE %u open size=%llu direct=%d\n",e->face_id,(unsigned long long)source->size,direct);
#endif
    e->resident_ui=!direct && (source->read_at==harmony_ui_read || (system_source.ctx && source->ctx==system_source.ctx && source->read_at==system_source.read_at));
    e->bmp_budget=BMP_BUDGET;
    e->memory=(struct FT_MemoryRec_){e,allocate,release,resize};
    e->stream.size=(unsigned long)source->size;e->stream.descriptor.pointer=e;e->stream.read=stream_read;
    pn_font_t temporary={.impl=e};uint8_t prefix[4];
    if(stream_read(&e->stream,0,prefix,4)!=4){pn_status_t s=e->source_error;pn_font_close(&temporary);return s;}
    // TrueType轮廓(TTF/OTF)与CFF轮廓OTF(OTTO)；字体集合等仍拒绝。/ TrueType outlines (TTF/OTF) and CFF-outline OTF (OTTO); collections and others stay refused.
    bool cff=!memcmp(prefix,"OTTO",4);e->deep=cff;
    if(memcmp(prefix,"\0\1\0\0",4)!=0 && memcmp(prefix,"true",4)!=0 && !cff){pn_font_close(&temporary);return PN_UNSUPPORTED;}
    FT_Error error=FT_New_Library(&e->memory,&e->library);
    if(!error)FT_Add_Default_Modules(e->library);
    pn_status_t status=result(e,error);
    if(status==PN_OK){FT_Open_Args args={0};args.flags=FT_OPEN_STREAM;args.stream=&e->stream;error=FT_Open_Face(e->library,&args,0,&e->face);status=result(e,error);}
    if(status==PN_OK){FT_ULong length=0;error=FT_Load_Sfnt_Table(e->face,cff?FT_MAKE_TAG('C','F','F',' '):FT_MAKE_TAG('g','l','y','f'),0,NULL,&length);status=result(e,error);if(status==PN_OK && (!length || e->face->num_faces!=1 || !FT_IS_SCALABLE(e->face)))status=PN_UNSUPPORTED;}
    if(status==PN_OK)status=result(e,FT_Select_Charmap(e->face,FT_ENCODING_UNICODE));
    if(status==PN_OK)status=pn_font_size(&temporary,pixels);
    if(status!=PN_OK){pn_font_close(&temporary);return status;}
    pn_cache_attach(pool,&e->cache,PN_CACHE_GLYPH,e,glyph_bytes,glyph_drop);
    e->cache.trim=glyph_trim;e->cache.policy=PN_CACHE_EVICT_PURE;
    *font=temporary;return PN_OK;
}
pn_status_t pn_font_open(pn_font_t *font,pn_pool_t *pool,const pn_text_source_t *source,int pixels){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"font.open");
    pn_status_t status=pn_font_open_impl(font,pool,source,pixels,false);pn_profile_end(&span,status);return status;
}
pn_status_t pn_font_open_direct(pn_font_t *font,pn_pool_t *pool,const pn_text_source_t *source,int pixels){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"font.open");
    pn_status_t status=pn_font_open_impl(font,pool,source,pixels,true);pn_profile_end(&span,status);return status;
}
pn_status_t pn_font_size(pn_font_t *font,int pixels) {
    if(!font || !font->impl || pixels<8 || pixels>128)return PN_INVALID;
    engine_t *e=font->impl;pn_status_t status=ready(e);if(status!=PN_OK)return status;
    if(font->pixels==pixels)return PN_OK;
    status=result(e,FT_Set_Pixel_Sizes(e->face,0,(FT_UInt)pixels));if(status==PN_OK)font->pixels=pixels;return status;
}
/// 延迟打开界面中文回退，保持字号和失败状态一致。/ Lazily open the UI CJK fallback at the same size and preserve errors.
static pn_status_t ui_fallback(pn_font_t *font,pn_font_t **out){
    engine_t *e=font->impl;if(!e->resident_ui)return PN_EMPTY;
    pn_status_t s;
    if(e->ui_fallback.impl)s=pn_font_size(&e->ui_fallback,font->pixels);
    else{pn_text_source_t source={NULL,pn_ui_font_size,builtin_read,NULL};s=pn_font_open(&e->ui_fallback,e->pool,&source,font->pixels);}
    if(s==PN_OK)s=pn_font_weight(&e->ui_fallback,e->weight);
    if(s==PN_OK)s=pn_font_clarity(&e->ui_fallback,e->clarity);
    if(s==PN_OK)*out=&e->ui_fallback;
    return s;
}
static void advance_promote(adv_t *,unsigned,adv_t);
static pn_status_t load_impl(pn_font_t *font,uint32_t cp,bool render) {
    if(!font || !font->impl || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))return PN_INVALID;
    engine_t *e=font->impl;pn_status_t status=ready(e);if(status!=PN_OK)return status;
    FT_UInt glyph=FT_Get_Char_Index(e->face,cp);
    if(e->source_error!=PN_OK || e->allocation_failed)return result(e,0);
    if(!glyph)return PN_EMPTY;
    bool embolden=render && e->weight;
    glyph_job_t job={e->face,glyph,FT_LOAD_DEFAULT | (render && !embolden?FT_LOAD_RENDER:0),(FT_Pos)font->pixels*64*e->weight/192,embolden,0};
    return result(e,run_glyph(e,&job));
}
/// 轮廓度量/光栅分开累计，诊断端聚合输出，避免逐字串口和缓存遍历扰动。/ Measure outline metrics and rasters separately; diagnostics aggregate them without per-glyph serial output or cache walks.
static pn_status_t load(pn_font_t *font,uint32_t cp,bool render){
    uint64_t begin=pn_profile_time();pn_status_t s=load_impl(font,cp,render);uint64_t end=pn_profile_time();
    engine_t *e=font?font->impl:NULL;
    // 渲染沿用相同hinting与原advance，合成字重/位移不改字宽；复用已有表，不增加缓存。/ Rendering keeps the same hinting and original advance; weight/delta do not change width. Reuse the existing table without adding cache.
    if(s==PN_OK && render && e->adv){FT_Pos value=e->face->glyph->advance.x;if(value>=0 && value<=INT32_MAX){adv_t *set=e->adv+hash_key(cp,font->pixels,0)%(e->adv_slots/ADV_WAYS)*ADV_WAYS;unsigned i=0;for(;i<ADV_WAYS;i++)if(set[i].state && set[i].cp==cp && set[i].pixels==(uint16_t)font->pixels)break;advance_promote(set,i<ADV_WAYS?i:ADV_WAYS-1,(adv_t){cp,(uint16_t)font->pixels,1,(int32_t)value});}}
    pn_profile_observe(e?e->pool:NULL,render?"font.raster-load":"font.measure-load",s,end>=begin?end-begin:0,NULL);return s;
}
#ifndef PN_FONT_PACK
#define PN_FONT_PACK 1
#endif
#ifndef PN_FONT_QUANT4
#define PN_FONT_QUANT4 1
#endif
/// 墨水屏清晰度曲线：去掉覆盖率低于约6%的浅灰晕，部分覆盖的细笔画（楷体、宋体横画）按1-(1-t)²为主加深，满覆盖不变；只作用于新光栅，缓存保存曲线后的值。
/// E-ink clarity curve: drop faint halos below about 6% coverage and darken partially covered thin strokes (Kai/Song hairlines) mainly by 1-(1-t)²; full coverage is unchanged. Applied to fresh rasters only, and caches hold the curved values.
/// 0标准（上述）；1清晰：去晕门槛约9%，纯1-(1-t)²；2锐利：门槛约12%，1-(1-t)³；3黑白：覆盖约38%以上全黑，无灰边。
/// 0 standard (above); 1 clear: halo cut about 9%, pure 1-(1-t)^2; 2 sharp: cut about 12%, 1-(1-t)^3; 3 black-and-white: full black from about 38% coverage, no gray edges.
static uint8_t clarity_curve(unsigned level,unsigned c){
    if(level==3)return c>=96u?255u:0u;
    unsigned cut=level==0?16u:level==1?24u:32u;if(c<cut)return 0;
    unsigned t=(c-cut)*255u/(255u-cut),inverse=255u-t,curve=level==2?255u-inverse*inverse/255u*inverse/255u:255u-inverse*inverse/255u;
    unsigned v=level==0?(curve*3u+t)/4u:curve;
#if PN_FONT_PACK && PN_FONT_QUANT4
    // 16阶精确4bpp量化：白底黑字/黑底白字/二值模式与原8位逐像素等价，灰字或非白底至多±1阶，缓存容量翻倍。
    // Exact 16-level 4bpp quantization: bit-exact on black-on-white, white-on-black and binary modes; at most +-1 shade on gray ink or non-white backgrounds, doubling glyph cache capacity.
    return (uint8_t)(((v+8u)/17u)*17u);
#else
    return (uint8_t)v;
#endif
}
static void clarity(FT_Bitmap *b,unsigned level){
    static uint8_t tables[4][256] PN_EXT_BSS_ATTR;static bool ready_table;
    if(!ready_table){for(unsigned l=0;l<4u;l++)for(unsigned i=0;i<256u;i++)tables[l][i]=clarity_curve(l,i);ready_table=true;}
    const uint8_t *table=tables[level<4u?level:0u];
    if(b->pixel_mode!=FT_PIXEL_MODE_GRAY || !b->buffer)return;
    size_t pitch=(size_t)(b->pitch<0?-(int64_t)b->pitch:b->pitch);
    for(unsigned y=0;y<b->rows;y++){uint8_t *row=b->buffer+(size_t)y*pitch;for(unsigned x=0;x<b->width;x++)row[x]=table[row[x]];}
}
/// 同一组按最近使用排列，复用原1024项内存，不增加时间戳。/ Keep each set in recency order within the original 1024 entries, without timestamps.
static void advance_promote(adv_t *set,unsigned index,adv_t value){if(index)memmove(set+1,set,index*sizeof *set);set[0]=value;}
static pn_status_t advance_impl(void *ctx,uint32_t cp,int32_t *advance) {
    pn_status_t cancel=pn_cancel_checkpoint();if(cancel!=PN_OK)return cancel;
    pn_font_t *font=ctx;if(!advance)return PN_INVALID;
    if(!font || !font->impl || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))return PN_INVALID;
    engine_t *e=font->impl;
    if(!e->adv){
        // 像素续读后可能没有字宽表；预取也可在原字形额度内可选建表，失败不回收前台资源。
        // Pixel resume may leave metrics cold; prefetch may optionally create the original table within the glyph cap, without reclaiming foreground resources on failure.
        bool warming=e->warming;pn_cache_class_t kind=e->pool->speculative_kind;e->warming=true;
        if(e->pool->speculative)e->pool->speculative_kind=PN_CACHE_GLYPH;
        unsigned want_adv=pn_pool_ui_room(e->pool)?ADV_SLOTS_LARGE:ADV_SLOTS;
        if(!cache_allowed(e,sizeof(adv_t)*want_adv))want_adv=ADV_SLOTS;
        if(cache_allowed(e,sizeof(adv_t)*want_adv)){e->adv=glyph_alloc(e,sizeof(adv_t)*want_adv);if(e->adv){memset(e->adv,0,sizeof(adv_t)*want_adv);e->adv_slots=want_adv;}}
        e->pool->speculative_kind=kind;e->warming=warming;
    }
    adv_t *set=e->adv?&e->adv[hash_key(cp,font->pixels,0)%(e->adv_slots/ADV_WAYS)*ADV_WAYS]:NULL;
    unsigned hit=0;if(set)for(;hit<ADV_WAYS;hit++)if(set[hit].state && set[hit].cp==cp && set[hit].pixels==(uint16_t)font->pixels)break;
    if(set && hit<ADV_WAYS){
        pn_status_t checked=ready(e);if(checked!=PN_OK)return checked;
        adv_t value=set[hit];advance_promote(set,hit,value);
        pn_cache_observe(e->pool,PN_CACHE_GLYPH,true);
        if(value.state==2){pn_font_t *fallback;pn_status_t s=ui_fallback(font,&fallback);return s==PN_OK?pn_font_advance(fallback,cp,advance):s;}
        *advance=value.advance;return PN_OK;
    }
    pn_cache_observe(e->pool,PN_CACHE_GLYPH,false);
    bool tab=cp==9;
    // 预取阶段或外置 CFF 界面字体（pn_widgets 量宽后随即按 delta=0 绘制）：单次轮廓加载同时填满字宽与零相位位图缓存，避免同一字形从 TF 卡重复读两次。
    // During prefetch or external CFF UI faces (pn_widgets draws immediately at delta=0 after measuring): one outline load populates both advance and delta=0 bitmap caches, halving TF font I/O.
    if((e->pool->speculative || (e->resident_ui && e->deep)) && e->adv && !e->warming && !tab){
#if PN_DUAL_DIAG
        const char *previous=pn_origin;pn_origin="width_warm";
#endif
        pn_status_t warmed=pn_font_warm(font,cp,0);
#if PN_DUAL_DIAG
        pn_origin=previous;
#endif
        if(warmed==PN_CANCELLED || warmed==PN_STALE_MEDIA || warmed==PN_STALE_JOB || warmed==PN_IO)return warmed;
        if(warmed==PN_OK || warmed==PN_EMPTY)for(unsigned i=0;i<ADV_WAYS;i++)if(set[i].state==1 && set[i].cp==cp && set[i].pixels==(uint16_t)font->pixels){adv_t value=set[i];advance_promote(set,i,value);*advance=value.advance;return PN_OK;}
    }
    pn_status_t s=load(font,tab?32:cp,false);
    if(s==PN_EMPTY){if(set)advance_promote(set,ADV_WAYS-1,(adv_t){cp,(uint16_t)font->pixels,2,0});pn_font_t *fallback;s=ui_fallback(font,&fallback);return s==PN_OK?pn_font_advance(fallback,cp,advance):s;}
    if(s!=PN_OK)return s;
    FT_Pos value=e->face->glyph->advance.x;
    if(value<0 || value>(tab?INT32_MAX/4:INT32_MAX))return PN_LIMIT;
    if(tab)value*=4;
    if(set)advance_promote(set,ADV_WAYS-1,(adv_t){cp,(uint16_t)font->pixels,1,(int32_t)value});
    *advance=(int32_t)value;return PN_OK;
}
pn_status_t pn_font_center_offset(pn_font_t *font,uint32_t cp,int *offset){
    if(!offset)return PN_INVALID;
    pn_status_t s=load(font,cp,false);
    if(s!=PN_OK)return s;
    engine_t *e=font->impl;
    FT_Glyph_Metrics m=e->face->glyph->metrics;
    *offset=(int)((2*m.horiBearingY-m.height+64)/128);
    return PN_OK;
}
pn_status_t pn_font_vertical(pn_font_t *font,int *ascent,int *descent) {
    if(!font || !font->impl || !ascent || !descent)return PN_INVALID;
    engine_t *e=font->impl;pn_status_t s=ready(e);if(s!=PN_OK)return s;
    FT_Pos a=e->face->size->metrics.ascender,d=e->face->size->metrics.descender;
    if(a<0 || a>128*8*64 || d>0 || d< -128*8*64)return PN_LIMIT;
    int up=(int)((a+63)/64),down=(int)((-d+63)/64);
    if(e->resident_ui){pn_font_t *fallback;s=ui_fallback(font,&fallback);if(s!=PN_OK)return s;int fa,fd;s=pn_font_vertical(fallback,&fa,&fd);if(s!=PN_OK)return s;if(fa>up)up=fa;if(fd>down)down=fd;}
    *ascent=up;*descent=down;return PN_OK;
}
/* 把灰度位图（顶行在前，行距pitch）按覆盖率叠到帧上。/ Composite a gray bitmap (top row first, row stride pitch) onto the frame by coverage. */
static void composite(pn_frame_t *frame,int64_t left,int64_t top,unsigned width,unsigned rows,const uint8_t *data,size_t pitch,pn_font_render_t mode,unsigned ink,bool slant,int baseline) {
    if(!slant){pn_font_composite(frame,left,top,width,rows,data,pitch,mode==PN_FONT_BINARY,ink);return;}
    for(unsigned y=0;y<rows;y++){
        int64_t row=top+y;
        pn_font_composite(frame,left+(baseline-row)/5,row,width,1,data+(size_t)y*pitch,pitch,mode==PN_FONT_BINARY,ink);
    }
}
// 以实际位图为准，仅平移越界的竖排字形，缓存命中和首次渲染一致。
// Shift only overhanging vertical glyphs using actual bitmap bounds on both cache paths.
static int cell_baseline(const pn_font_t *font,int baseline,int bearing,int rows){
    if(!font->vertical_cell_end || rows>font->pixels)return baseline;
    int top=font->vertical_cell_end-font->pixels;
    int bottom=font->vertical_cell_end-rows;
    int y=baseline-bearing;
    return (y<top?top:y>bottom?bottom:y)+bearing;
}
enum { RAW8,DIRECT4,LUT4 };
/// 第十七种覆盖值立即回退；启用16阶量化时曲线已保证17的倍数，直接走DIRECT4。
/// Bail out on the seventeenth distinct coverage; when 16-level quantization is enabled, clarity() already emits multiples of 17 so take DIRECT4 directly.
static unsigned packing(const FT_Bitmap *b,size_t pitch,uint8_t lut[16],uint8_t map[256]){
    if(!PN_FONT_PACK)return RAW8;
#if PN_FONT_QUANT4
    (void)b;(void)pitch;(void)lut;(void)map;
    return DIRECT4;
#else
    memset(map,255,256);unsigned n=0;bool direct=true;
    for(unsigned y=0;y<b->rows;y++)for(unsigned x=0;x<b->width;x++){
        unsigned c=b->buffer[y*pitch+x];
        if(map[c]!=255)continue;
        if(n==16)return RAW8;
        if(c%17)direct=false;
        lut[n]=(uint8_t)c;map[c]=(uint8_t)n++;
    }
    return direct?DIRECT4:(b->width/2*b->rows>16?LUT4:RAW8);
#endif
}
static void cached_draw(pn_frame_t *frame,int64_t left,int64_t top,const bmp_t *b,pn_font_render_t mode,unsigned ink,bool slant,int baseline){
    if(!b->format){composite(frame,left,top,b->width,b->rows,b->data,b->width,mode,ink,slant,baseline);return;}
    size_t stride=(b->width+1u)/2;
    const uint8_t *lut=b->format==LUT4?b->data:NULL,*src=b->data+(lut?16:0);
    if(!slant)pn_font_composite_4bpp(frame,left,top,b->width,b->rows,src,stride,lut,mode==PN_FONT_BINARY,ink);
    else for(unsigned y=0;y<b->rows;y++)
        pn_font_composite_4bpp(frame,left+(baseline-top-y)/5,top+y,b->width,1,src+y*stride,stride,lut,mode==PN_FONT_BINARY,ink);
}
// 请求、实际槽号和计费可离线重放。/ Requests, physical slots and charges for offline replay.
#define TRACE_GLYPH(result,b,index) PN_TRACE("PNGLYPH %s %llu %u %u %d %d %d %d %s %u %u %u %u %zu %zu\n", \
    pn_origin?pn_origin:warm?"explicit_warm":"foreground",(unsigned long long)pn_anchor,e->face_id,(unsigned)cp, \
    (int)font->pixels,(int)e->weight,(int)e->clarity,offset,result,(unsigned)(index),(unsigned)(b)->width, \
    (unsigned)(b)->rows,(unsigned)(b)->format,pn_alloc_size(b),sizeof(bmp_t)+pn_alloc_overhead())
static pn_status_t draw_impl(pn_font_t *font,pn_frame_t *frame,uint32_t cp,int32_t x_64,int baseline,pn_font_render_t mode,bool warm,bool slant) {
    pn_status_t cancel=pn_cancel_checkpoint();if(cancel!=PN_OK)return cancel;
    if(!font || !font->impl || (!warm && (!frame || !frame->pixels)) || (mode!=PN_FONT_GRAY && mode!=PN_FONT_BINARY))return PN_INVALID;
    engine_t *e=font->impl;int offset=(int)(x_64%64);
    if(!e->bmp){
        unsigned want_bmp=pn_pool_ui_room(e->pool)?BMP_SLOTS_LARGE:BMP_SLOTS;
        if(!cache_allowed(e,sizeof(bmp_t *)*want_bmp))want_bmp=BMP_SLOTS;
        if(cache_allowed(e,sizeof(bmp_t *)*want_bmp)){e->bmp=glyph_alloc(e,sizeof(bmp_t *)*want_bmp);if(e->bmp){memset(e->bmp,0,sizeof(bmp_t *)*want_bmp);e->bmp_slots=want_bmp;}}
    }
    // 字宽沿用原轮廓；灰阶位图区分字重与清晰度，标题或引文切换不驱逐整套字形。
    // Advances use the original outline. Keep distinct raster variants so styled text does not flush the whole face.
    bmp_t **slot=NULL;
    if(e->bmp && e->bmp_slots){unsigned base=hash_key(cp,font->pixels,offset)%(e->bmp_slots/BMP_WAYS)*BMP_WAYS;
        for(unsigned i=0;i<BMP_WAYS;i++){bmp_t **candidate=&e->bmp[base+i];bmp_t *entry=*candidate;
            if(entry && entry->cp==cp && entry->pixels==font->pixels && entry->delta==offset && entry->weight==e->weight && entry->clarity==e->clarity){
                pn_status_t checked=ready(e);if(checked!=PN_OK)return checked;
                pn_cache_observe(e->pool,PN_CACHE_GLYPH,true);entry->age=bitmap_stamp(e);bitmap_touch(e,candidate);
                TRACE_GLYPH("hit",entry,candidate-e->bmp);
                baseline=cell_baseline(font,baseline,entry->top,entry->rows);
                if(!warm)cached_draw(frame,(int64_t)x_64/64+entry->left,(int64_t)baseline-entry->top,entry,mode,font->ink>15?15u:font->ink,slant,baseline);
                return PN_OK;
            }
            if(!slot || (!entry && *slot) || (entry && *slot && entry->age<(*slot)->age))slot=candidate;
        }}
    pn_cache_observe(e->pool,PN_CACHE_GLYPH,false);
    // 连最小缓存头也容纳不了时不加载轮廓，避免低预算下反复做无用光栅。 / Avoid loading outlines when even a minimal cache header cannot fit, preventing futile low-budget rasterization.
    if(warm && (!slot || !cache_allowed(e,sizeof(bmp_t)))){
        PN_TRACE("PNGLYPH %s %llu %u %u %d %d %d %d not_inserted 0 0 0 0 0 %zu\n",
            pn_origin?pn_origin:"explicit_warm",(unsigned long long)pn_anchor,e->face_id,(unsigned)cp,
            (int)font->pixels,(int)e->weight,(int)e->clarity,offset,sizeof(bmp_t)+pn_alloc_overhead());
        return PN_EMPTY;
    }
    FT_Vector delta={offset,0};FT_Set_Transform(e->face,NULL,&delta);
    pn_status_t s=load(font,cp,true);FT_Set_Transform(e->face,NULL,NULL);
    if(s==PN_EMPTY){pn_font_t *fallback;s=ui_fallback(font,&fallback);if(s!=PN_OK)return s;fallback->ink=font->ink;return warm?pn_font_warm(fallback,cp,x_64):slant?pn_font_draw_slanted(fallback,frame,cp,x_64,baseline,mode,e->warming):pn_font_draw(fallback,frame,cp,x_64,baseline,mode);}
    if(s!=PN_OK)return s;
    FT_GlyphSlot glyph=e->face->glyph;FT_Bitmap *b=&glyph->bitmap;
    if(!b->width || !b->rows){
        // 空白字形也记住，免得再加载一遍。/ Remember blank glyphs too so they are not loaded again.
        bmp_t *blank=slot && cache_allowed(e,sizeof *blank)?glyph_alloc(e,sizeof *blank):NULL;
        if(blank){*blank=(bmp_t){.cp=cp,.pixels=font->pixels,.clarity=e->clarity,.delta=offset,.weight=e->weight,.age=bitmap_stamp(e)};TRACE_GLYPH(*slot?"set_conflict":"insert",blank,slot-e->bmp);bitmap_remove(e,slot);*slot=blank;e->bmp_bytes+=pn_alloc_size(blank);bitmap_touch(e,slot);}
        return PN_OK;
    }
    if(b->pixel_mode!=FT_PIXEL_MODE_GRAY || b->num_grays!=256 || b->width>512 || b->rows>512 || !b->buffer)return PN_LIMIT;
    int64_t pitch=b->pitch;if(pitch<0)pitch=-pitch;
    if(pitch<b->width || (uint64_t)pitch>SIZE_MAX/b->rows)return PN_CORRUPT;
    clarity(b,(unsigned)e->clarity);
    baseline=cell_baseline(font,baseline,glyph->bitmap_top,(int)b->rows);
    int64_t left=(int64_t)x_64/64+glyph->bitmap_left,top=(int64_t)baseline-glyph->bitmap_top;
    // 先画再缓存；缓存失败（预算或内存）只是下次重新渲染，不影响本次结果。/ Draw first, then cache; a failed insert only means re-rendering next time and never changes this result.
    uint8_t lut[16]={0},map[256];
    unsigned format=slot?packing(b,(size_t)pitch,lut,map):RAW8;
    size_t stride=format?(b->width+1u)/2:b->width,palette=format==LUT4?16:0;
    size_t bytes=stride*b->rows+palette;
    bmp_t *entry=NULL;
    if(slot && bytes<=BMP_ENTRY_MAX){
        size_t charge=bytes+sizeof *entry+pn_alloc_overhead();
        bitmap_room(e,charge);
        size_t freed=pn_alloc_size(*slot);
        if(e->bmp_bytes-freed+charge<=e->bmp_budget && cache_allowed(e,sizeof *entry+bytes))entry=glyph_alloc(e,sizeof *entry+bytes);
    }
    if(entry){
        *entry=(bmp_t){.cp=cp,.pixels=font->pixels,.clarity=e->clarity,.delta=offset,.weight=e->weight,.left=glyph->bitmap_left,.top=glyph->bitmap_top,.width=b->width,.rows=b->rows,.age=bitmap_stamp(e)};
        entry->format=format;
        if(palette)memcpy(entry->data,lut,palette);
        for(unsigned y=0;y<b->rows;y++){
            const uint8_t *src=b->buffer+(b->pitch>=0?y:b->rows-1-y)*(size_t)pitch;
            uint8_t *dst=entry->data+palette+y*stride;
            if(!format){memcpy(dst,src,stride);continue;}
            for(unsigned x=0;x<b->width;x+=2){
                unsigned lo=format==DIRECT4?src[x]/17:map[src[x]];
                unsigned hi=x+1==b->width?0:format==DIRECT4?src[x+1]/17:map[src[x+1]];
                dst[x/2]=(uint8_t)(lo|(hi<<4));
            }
        }
        TRACE_GLYPH(*slot?"set_conflict":"insert",entry,slot-e->bmp);
        bitmap_remove(e,slot);
        *slot=entry;e->bmp_bytes+=pn_alloc_size(entry);bitmap_touch(e,slot);
        if(!warm)cached_draw(frame,left,top,entry,mode,font->ink>15?15u:font->ink,slant,baseline);
    }else{
        PN_TRACE("PNGLYPH %s %llu %u %u %d %d %d %d not_inserted 0 %u %u %u 0 %zu\n",
            pn_origin?pn_origin:warm?"explicit_warm":"foreground",(unsigned long long)pn_anchor,e->face_id,(unsigned)cp,
            (int)font->pixels,(int)e->weight,(int)e->clarity,offset,b->width,b->rows,format,sizeof(bmp_t)+pn_alloc_overhead());
        if(warm)return PN_EMPTY;
        // 不入缓存：按FreeType位图直接叠加（行序按pitch符号处理）。/ Not cached: composite straight from the FreeType bitmap, honoring the sign of the pitch.
        for(unsigned y=0;y<b->rows;y++){size_t row=b->pitch>=0?y:b->rows-1-y;composite(frame,left,top+y,b->width,1,b->buffer+row*(size_t)pitch,(size_t)pitch,mode,font->ink>15?15u:font->ink,slant,baseline);}
    }
    return PN_OK;
}
bool pn_font_index_metrics(pn_font_t *font){
    if(!font || !font->impl)return false;
    engine_t *e=font->impl;if(e->adv && e->adv_slots>=INDEX_ADV_SLOTS)return true;
    if(!cache_allowed(e,sizeof(adv_t)*INDEX_ADV_SLOTS))return false;
    pn_cache_pin(&e->cache);adv_t *next=glyph_alloc(e,sizeof(adv_t)*INDEX_ADV_SLOTS);
    if(next){
        memset(next,0,sizeof(adv_t)*INDEX_ADV_SLOTS);
        for(unsigned i=0;e->adv && i<e->adv_slots;i++){adv_t value=e->adv[i];if(value.state){adv_t *set=next+hash_key(value.cp,value.pixels,0)%(INDEX_ADV_SLOTS/ADV_WAYS)*ADV_WAYS;advance_promote(set,ADV_WAYS-1,value);}}
        size_t old=pn_alloc_size(e->adv);pn_free(e->adv);e->cache_bytes-=old;e->adv=next;e->adv_slots=INDEX_ADV_SLOTS;
    }
    pn_cache_unpin(&e->cache);return next!=NULL;
}
pn_status_t pn_font_advance(void *ctx,uint32_t cp,int32_t *advance){
    pn_font_t *font=ctx;engine_t *e=font?font->impl:NULL;if(e)pn_cache_pin(&e->cache);
    pn_status_t status=advance_impl(ctx,cp,advance);if(e)pn_cache_unpin(&e->cache);return status;
}
pn_status_t pn_font_draw(pn_font_t *font,pn_frame_t *frame,uint32_t cp,int32_t x_64,int baseline,pn_font_render_t mode){
    engine_t *e=font?font->impl:NULL;if(e)pn_cache_pin(&e->cache);
    pn_status_t status=draw_impl(font,frame,cp,x_64,baseline,mode,false,false);if(e)pn_cache_unpin(&e->cache);return status;
}
pn_status_t pn_font_draw_slanted(pn_font_t *font,pn_frame_t *frame,uint32_t cp,int32_t x_64,int baseline,pn_font_render_t mode,bool prepared){
    if(!font || !font->impl)return PN_INVALID;
    engine_t *e=font->impl;bool warming=e->warming;
    if(prepared)e->warming=true;
    pn_cache_pin(&e->cache);
    pn_status_t status=draw_impl(font,frame,cp,x_64,baseline,mode,false,true);
    e->warming=warming;pn_cache_unpin(&e->cache);return status;
}
pn_status_t pn_font_prerender(pn_font_t *font,pn_frame_t *frame,uint32_t cp,int32_t x_64,int baseline,pn_font_render_t mode){
    if(!font || !font->impl)return PN_INVALID;
    engine_t *e=font->impl;if(!e->pool->speculative)return PN_INVALID;pn_cache_pin(&e->cache);bool warming=e->warming;e->warming=true;
    pn_status_t s=draw_impl(font,frame,cp,x_64,baseline,mode,false,false);e->warming=warming;pn_cache_unpin(&e->cache);return s;
}
pn_status_t pn_font_warm(pn_font_t *font,uint32_t cp,int32_t x_64){
    if(!font || !font->impl || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))return PN_INVALID;
    engine_t *e=font->impl;pn_status_t checked=ready(e);if(checked!=PN_OK)return checked;
    pn_cache_pin(&e->cache);pn_cache_class_t kind=e->pool->speculative_kind;
    pn_cache_speculate(e->pool,true);e->pool->speculative_kind=PN_CACHE_GLYPH;e->warming=true;
    pn_status_t status=draw_impl(font,NULL,cp,x_64,0,PN_FONT_GRAY,true,false);
    e->warming=false;e->pool->speculative_kind=kind;pn_cache_speculate(e->pool,false);pn_cache_unpin(&e->cache);return status;
}
static pn_status_t builtin_read(void *ctx,uint64_t offset,uint8_t *out,size_t cap,size_t *n) {
    (void)ctx;return pn_font_blob_read(&pn_ui_font_blob,offset,out,cap,n);
}
static pn_status_t harmony_read(void *ctx,uint64_t offset,uint8_t *out,size_t cap,size_t *n){
    (void)ctx;return pn_harmony_font_read(offset,out,cap,n);
}
static pn_status_t harmony_ui_read(void *ctx,uint64_t off,uint8_t *out,size_t cap,size_t *n){return harmony_read(ctx,off,out,cap,n);}
pn_text_source_t pn_font_resident_ui_source(void){return (pn_text_source_t){NULL,pn_harmony_font_size,harmony_ui_read,NULL};}
pn_text_source_t pn_font_builtin_source(void){
    if(system_source.read_at && system_source.validate && system_source.validate(system_source.ctx)==PN_OK)return system_source;
    return pn_font_resident_ui_source();
}

static pn_status_t reading_read(void *ctx,uint64_t offset,uint8_t *out,size_t cap,size_t *n){
    (void)ctx;return pn_reading_font_read(offset,out,cap,n);
}
pn_text_source_t pn_font_reading_source(void){
    // 默认正文与系统UI共用已核验完整字库；显式用户字体仍由阅读偏好选择。/ Default body text shares the verified complete system face; explicit user faces remain controlled by reading preferences.
    if(system_source.read_at && system_source.validate && system_source.validate(system_source.ctx)==PN_OK)return system_source;
    return (pn_text_source_t){NULL,pn_harmony_font_size,harmony_read,NULL};
}
pn_text_source_t pn_font_fallback_source(void){return (pn_text_source_t){NULL,pn_reading_font_size,reading_read,NULL};}
pn_status_t pn_font_verify_retained(const pn_font_t *font){
    if(!font || !font->impl)return PN_BUSY;
    const engine_t *e=font->impl;pn_status_t s=pn_text_file_verify_retained(e->pool,&e->source);
    if(s!=PN_UNSUPPORTED)return s;
    // 仅这些常驻资源不受主机外部文件替换影响；未知port不作热命中。
    // Only these resident resources are unaffected by outside host file replacement; unknown ports cannot be warm hits.
    bool resident=((e->source.read_at==harmony_read || e->source.read_at==harmony_ui_read) && e->source.size==pn_harmony_font_size) || (e->source.read_at==reading_read && e->source.size==pn_reading_font_size) || (e->source.read_at==builtin_read && e->source.size==pn_ui_font_size);
    if(e->source.ctx || !resident)return PN_UNSUPPORTED;
    return e->source.validate?e->source.validate(e->source.ctx):PN_OK;
}
pn_status_t pn_font_source_identity(const pn_text_source_t *source,pn_book_id_t *out){
    if(!source || !source->read_at || !out)return PN_INVALID;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    if(source->validate){s=source->validate(source->ctx);if(s!=PN_OK)return s;}
    const uint8_t *digest=NULL;
    if(!source->ctx){
        if((source->read_at==harmony_read || source->read_at==harmony_ui_read) && source->size==pn_harmony_font_size)digest=pn_harmony_font_sha256;
        else if(source->read_at==reading_read && source->size==pn_reading_font_size)digest=pn_reading_font_sha256;
        else if(source->read_at==builtin_read && source->size==pn_ui_font_size)digest=pn_ui_font_sha256;
    }
    if(digest){memcpy(out->sha256,digest,32);return PN_OK;}
    s=pn_text_file_identity(source,out);if(s!=PN_UNSUPPORTED)return s;
    pn_book_id_t scanned;s=pn_identity_stream(source->ctx,source->size,source->read_at,&scanned);
    if(s==PN_OK && source->validate)s=source->validate(source->ctx);
    if(s==PN_OK)*out=scanned;
    return s;
}

/* ---- 有界字体信息 / Bounded font information ---- */
static bool name_append(char *out,size_t *used,uint32_t cp){
    if(cp<32 || cp==127 || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))return false;
    unsigned n=cp<128?1:cp<2048?2:cp<65536?3:4;if(*used+n>=PN_FONT_NAME_MAX)return false;
    if(n==1)out[(*used)++]=(char)cp;
    else{out[(*used)++]=(char)((n==2?0xc0:n==3?0xe0:0xf0)|(cp>>(6*(n-1))));for(unsigned j=n-1;j;j--)out[(*used)++]=(char)(0x80|((cp>>(6*(j-1)))&63));}
    out[*used]=0;return true;
}
static bool name_decode(const FT_SfntName *name,char *out){
    size_t used=0,n=name->string_len;if(!n || n>2048 || !name->string)return false;
    out[0]=0;bool unicode=name->platform_id==0 || (name->platform_id==3 && (name->encoding_id==0 || name->encoding_id==1 || name->encoding_id==10));
    if(unicode){if(n&1)return false;for(size_t i=0;i<n;i+=2){uint32_t cp=((uint32_t)name->string[i]<<8)|name->string[i+1];
        if(cp>=0xd800 && cp<=0xdbff){if(n-i<4)return false;uint32_t low=((uint32_t)name->string[i+2]<<8)|name->string[i+3];if(low<0xdc00 || low>0xdfff)return false;cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);i+=2;}
        if(!name_append(out,&used,cp))return false;
    }}else if(name->platform_id==1){for(size_t i=0;i<n;i++){if(name->string[i]>=128 || !name_append(out,&used,name->string[i]))return false;}}
    else return false;
    return used!=0;
}
static unsigned name_score(const FT_SfntName *name){
    unsigned score=name->platform_id==0?200:name->platform_id==3?(name->language_id==0x804?400:name->language_id==0x404?350:name->language_id==0xc04?300:name->language_id==0x409?100:50):name->platform_id==1?20:0;
    return score+(name->name_id==16 || name->name_id==17?10:0);
}
pn_status_t pn_font_info(pn_font_t *font,pn_font_info_t *out){
    if(!font || !font->impl || !out)return PN_INVALID;
    engine_t *e=font->impl;pn_status_t status=ready(e);if(status!=PN_OK)return status;
    if(e->face->num_glyphs<1 || (uint64_t)e->face->num_glyphs>UINT32_MAX)return PN_CORRUPT;
    pn_font_info_t info={.glyphs=(uint32_t)e->face->num_glyphs};unsigned family=0,style=0;
    FT_UInt count=FT_Get_Sfnt_Name_Count(e->face);if(count>256){info.names_limited=true;count=256;}
    for(FT_UInt i=0;i<count;i++){FT_SfntName name;FT_Error error=FT_Get_Sfnt_Name(e->face,i,&name);status=result(e,error);if(status!=PN_OK)return status;
        bool is_family=name.name_id==1 || name.name_id==16,is_style=name.name_id==2 || name.name_id==17;if(!is_family && !is_style)continue;
        unsigned score=name_score(&name),previous=is_family?family:style;if(score<=previous)continue;
        char decoded[PN_FONT_NAME_MAX];if(!name_decode(&name,decoded)){info.names_limited=true;continue;}
        if(is_family){strcpy(info.family,decoded);family=score;}else{strcpy(info.style,decoded);style=score;}
    }
    TT_OS2 *os2=FT_Get_Sfnt_Table(e->face,ft_sfnt_os2);if(os2 && os2->usWeightClass>=1 && os2->usWeightClass<=1000)info.weight=os2->usWeightClass;
    FT_ULong length=0;FT_Error error=FT_Load_Sfnt_Table(e->face,FT_MAKE_TAG('f','v','a','r'),0,NULL,&length);
    if(error!=FT_Err_Table_Missing){status=result(e,error);if(status!=PN_OK)return status;info.variable=length!=0;}
    status=result(e,0);if(status==PN_OK)*out=info;return status;
}

pn_status_t pn_font_validate(pn_font_t *font){
    if(!font || !font->impl)return PN_INVALID;
    engine_t *e=font->impl;if(e->face->num_glyphs<1 || e->face->num_glyphs>65535)return PN_CORRUPT;
    for(FT_UInt i=0;i<(FT_UInt)e->face->num_glyphs;i++){pn_status_t status=ready(e);if(status!=PN_OK)return status;glyph_job_t job={e->face,i,FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP,0,false,0};status=result(e,run_glyph(e,&job));if(status!=PN_OK)return status;}
    return PN_OK;
}
