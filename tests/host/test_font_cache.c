/* SPDX-License-Identifier: Apache-2.0
 * 中文：字形回收不关闭face、不改变输出，低预算与失败后仍可重绘。/ English: glyph eviction preserves faces and output, including redraw after low-budget failures. */
#include "pn_font.h"
#include "pn_text_file.h"
#include "pn_dual_trace.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <ft2build.h>
#include FT_FREETYPE_H
static size_t outline_loads;
static size_t index_outline_loads;static FT_Face index_face;static bool index_track;
FT_Error __real_FT_Load_Glyph(FT_Face,FT_UInt,FT_Int32);
FT_Error __wrap_FT_Load_Glyph(FT_Face face,FT_UInt index,FT_Int32 flags){outline_loads++;if(index_track){if(!index_face)index_face=face;if(index_face==face)index_outline_loads++;}return __real_FT_Load_Glyph(face,index,flags);}
/// 不同字号的菜单字符反复交替，不应互相驱逐字宽。/ Alternating menu characters at different sizes must not evict each other's advances.
static void mixed_sizes(pn_font_t *font){
    const uint32_t characters[]={'3','I','Z','H','>'};const int sizes[]={24,26,30,36,52};int32_t advances[5];
    for(unsigned i=0;i<5;i++){assert(pn_font_size(font,sizes[i])==PN_OK);assert(pn_font_advance(font,characters[i],&advances[i])==PN_OK);}
    size_t loaded=outline_loads;
    for(unsigned pass=0;pass<12;pass++)for(unsigned i=0;i<5;i++){int32_t actual;assert(pn_font_size(font,sizes[i])==PN_OK);assert(pn_font_advance(font,characters[i],&actual)==PN_OK && actual==advances[i]);}
    assert(outline_loads==loaded);assert(pn_font_size(font,44)==PN_OK);
}
/// 可选量宽/预热只加载一次轮廓，原字宽、字重/清晰度和零/非零相位像素保持。/ Optional metric/warm work loads one outline, retaining original advance, weight/clarity and zero/nonzero-phase pixels.
static void measured_warm(pn_pool_t *pool,pn_font_t *font){
    uint8_t pixels[5000],expected[5000];pn_frame_t frame;assert(pn_frame_bind(&frame,pixels,sizeof pixels,100,100));
    for(int weight=-1;weight<=3;weight++)for(int clarity=0;clarity<4;clarity++)for(int delta=0;delta<=13;delta+=13){
        assert(pn_font_weight(font,weight)==PN_OK && pn_font_clarity(font,clarity)==PN_OK);pn_font_trim(font);int32_t before,after,space;
        assert(pn_font_advance(font,'A',&before)==PN_OK);pn_frame_clear(&frame,15);assert(pn_font_draw(font,&frame,'A',10*64+delta,60,PN_FONT_GRAY)==PN_OK);memcpy(expected,pixels,sizeof pixels);
        pn_font_trim(font);assert(pn_font_advance(font,' ',&space)==PN_OK);size_t loaded=outline_loads;
        pn_cache_speculate(pool,true);assert(pn_font_advance(font,'A',&after)==PN_OK && after==before);pn_cache_speculate(pool,false);
        assert(outline_loads==loaded+1);pn_frame_clear(&frame,15);assert(pn_font_draw(font,&frame,'A',10*64+delta,60,PN_FONT_GRAY)==PN_OK && !memcmp(expected,pixels,sizeof pixels));
        if(!delta)assert(outline_loads==loaded+1);
    }
    // 预热的单次分配失败不能破坏原量宽退路或随后原质量绘制。/ A one-shot warm allocation failure must preserve original metric fallback and subsequent full-quality drawing.
    pn_font_trim(font);int32_t expected_width,actual_width,space;assert(pn_font_advance(font,'A',&expected_width)==PN_OK);pn_frame_clear(&frame,15);assert(pn_font_draw(font,&frame,'A',10*64,60,PN_FONT_GRAY)==PN_OK);memcpy(expected,pixels,sizeof pixels);
    for(unsigned fail=1;fail<=16;fail++){
        pn_font_trim(font);assert(pn_font_advance(font,' ',&space)==PN_OK);pool->fail_at=pool->attempts+fail;pn_cache_speculate(pool,true);
        pn_status_t s=pn_font_advance(font,'A',&actual_width);pn_cache_speculate(pool,false);pool->fail_at=0;
        assert(s==PN_OK && actual_width==expected_width);pn_frame_clear(&frame,15);assert(pn_font_draw(font,&frame,'A',10*64,60,PN_FONT_GRAY)==PN_OK && !memcmp(expected,pixels,sizeof pixels));
    }
}
/// 整书字宽工作集超过普通窗口，扩大后应避免重复轮廓加载且保持度量。/ Whole-book metrics exceed the ordinary window; reservation avoids repeat outline loads without changing advances.
static void index_metrics(pn_pool_t *pool,pn_font_t *font){
    int32_t widths[1700]={0};pn_status_t statuses[1700];pn_font_trim(font);
    index_track=true;index_face=NULL;assert(pn_font_size(font,44)==PN_OK);int32_t known;assert(pn_font_advance(font,'W',&known)==PN_OK);
    pool->fail_at=pool->attempts+1;assert(!pn_font_index_metrics(font));pool->fail_at=0;int32_t again;assert(pn_font_advance(font,'W',&again)==PN_OK && again==known);
    assert(pn_font_index_metrics(font));
    size_t before=index_outline_loads;
    for(unsigned i=0;i<1700;i++){statuses[i]=pn_font_advance(font,0x4e00+i,&widths[i]);assert(statuses[i]==PN_OK || statuses[i]==PN_EMPTY);}
    size_t first=index_outline_loads-before;before=index_outline_loads;
    for(unsigned i=0;i<1700;i++){int32_t got=0;assert(pn_font_advance(font,0x4e00+i,&got)==statuses[i]);if(statuses[i]==PN_OK)assert(got==widths[i]);}
    assert(index_outline_loads-before<first/20+1);index_track=false;pn_cache_snapshot(pool);assert(pool->cache_stats[PN_CACHE_GLYPH].bytes<=pool->cache_caps[PN_CACHE_GLYPH]);
}
// 大字号填满字节预算后，刚画过的字仍能命中，字宽表和输出保持一致。
// After large glyphs fill the byte budget, recent rasters still hit without dropping advances or changing pixels.
static void saturated_bitmap_cache(pn_pool_t *pool,pn_font_t *font){
    uint8_t pixels[128*64],expected[128*64];pn_frame_t frame;
    assert(pn_frame_bind(&frame,pixels,sizeof pixels,128,128));
    pn_font_trim(font);assert(pn_font_size(font,128)==PN_OK);
    pn_frame_clear(&frame,15);assert(!pn_font_draw(font,&frame,'W',0,102,PN_FONT_GRAY));
    memcpy(expected,pixels,sizeof pixels);
    int32_t advance;assert(!pn_font_advance(font,'W',&advance));
    pn_cache_snapshot(pool);
    size_t initial=pool->cache_stats[PN_CACHE_GLYPH].bytes,charged=0;
    for(int i=0;i<512 && charged<=pool->cache_caps[PN_CACHE_GLYPH];i++){
        uint32_t cp="WMXZABDH"[i%8];int x=i/8;
        pn_frame_clear(&frame,15);assert(!pn_font_draw(font,&frame,cp,x,102,PN_FONT_GRAY));
        size_t loads=outline_loads;
        assert(!pn_font_draw(font,&frame,cp,x,102,PN_FONT_GRAY) && outline_loads==loads);
        pn_cache_snapshot(pool);
        size_t current=pool->cache_stats[PN_CACHE_GLYPH].bytes;
        assert(current<=pool->cache_caps[PN_CACHE_GLYPH]);
        if(current>initial)charged+=current-initial;
        initial=current;
    }
    int32_t again;size_t loads=outline_loads;
    assert(!pn_font_advance(font,'W',&again) && again==advance && outline_loads==loads);
    pn_frame_clear(&frame,15);assert(!pn_font_draw(font,&frame,'W',0,102,PN_FONT_GRAY));
    assert(outline_loads==loads+1 && !memcmp(expected,pixels,sizeof pixels));
    // 新 face 不能为自己腾空作用域内的旧字形。/ A new face cannot balance away a protected face’s glyphs.
    pn_cache_scope_t scope=pn_cache_scope_enter(pool);
    pn_font_t other={0};pn_text_source_t source=pn_font_builtin_source();
    assert(!pn_font_open(&other,pool,&source,128));
    assert(!pn_font_draw(&other,&frame,'A',0,102,PN_FONT_GRAY));
    pn_cache_snapshot(pool);size_t cap=pool->cache_caps[PN_CACHE_GLYPH];
    pool->cache_caps[PN_CACHE_GLYPH]=pool->cache_stats[PN_CACHE_GLYPH].bytes;
    pn_cache_owner_t *owner=pool->caches;while(owner && owner->ctx!=font->impl)owner=owner->next;
    assert(owner);size_t old=owner->bytes(owner->ctx);
    assert(!pn_font_draw(&other,&frame,'M',0,102,PN_FONT_GRAY) && owner->bytes(owner->ctx)==old);
    assert(pn_cache_scope_leave(pool,scope));
    assert(!pn_font_draw(&other,&frame,'X',0,102,PN_FONT_GRAY) && owner->bytes(owner->ctx)<old);
    pool->cache_caps[PN_CACHE_GLYPH]=cap;pn_font_close(&other);
    pn_font_trim(font);assert(pn_font_size(font,44)==PN_OK);
}
/// 可选本地真字形测量，不打包字体文件。/ Optional local real-raster measurement, no font redistribution.
static int measure_file(const char *path){
    pn_pool_t pool;assert(!pn_pool_init(&pool,6144u*1024,NULL,NULL,NULL));
    pn_media_t media;pn_media_init(&media);pn_media_lease_t lease;
    assert(!pn_media_attach(&media,1) && !pn_media_acquire(&media,PN_MEDIA_READ,&lease));
    pn_text_file_t file={0};pn_text_source_t src;pn_font_t font={0};
    assert(!pn_text_file_open(&file,&media,&lease,path,&src) && !pn_font_open(&font,&pool,&src,44));
    uint8_t pixels[64*32];pn_frame_t frame;assert(pn_frame_bind(&frame,pixels,sizeof pixels,64,64));
    pn_dual_enabled=true;
    for(unsigned level=0;level<4;level++){
        assert(!pn_font_clarity(&font,level));
        for(unsigned i=0;i<1024;i++){
            pn_frame_clear(&frame,15);
            pn_status_t s=pn_font_draw(&font,&frame,0x4e00+i,0,50,PN_FONT_GRAY);
            assert(s==PN_OK || s==PN_EMPTY);
        }
    }
    pn_dual_enabled=false;pn_font_close(&font);assert(!pn_text_file_close(&file) && !pn_media_release(&media,&lease) && !pool.used);
    return 0;
}
int main(int argc,char **argv){
    if(argc==2)return measure_file(argv[1]);
    pn_pool_t pool;assert(!pn_pool_init(&pool,4u*1024u*1024u,NULL,NULL,NULL));
    pn_font_t font={0};pn_text_source_t source=pn_font_builtin_source();assert(!pn_font_open(&font,&pool,&source,44));
    saturated_bitmap_cache(&pool,&font);mixed_sizes(&font);
    // 引文加粗后切回正文，复用原位图且两种字重的像素不会混用。 / Switching back from a bold quote reuses the original raster without mixing weights.
    uint8_t variants[2][5000],restored[5000];pn_frame_t sample;
    for(unsigned pass=0;pass<3;pass++){
        assert(pn_font_weight(&font,pass==1?5:0)==PN_OK);
        uint8_t *pixels=pass==2?restored:variants[pass];assert(pn_frame_bind(&sample,pixels,5000,100,100));pn_frame_clear(&sample,15);
        size_t before=outline_loads;assert(pn_font_draw(&font,&sample,'W',640,60,PN_FONT_GRAY)==PN_OK);
        if(pass==2)assert(outline_loads==before);
    }
    assert(memcmp(variants[0],variants[1],sizeof restored) && !memcmp(variants[0],restored,sizeof restored));
    uint8_t pixels[5000],expected[5000];pn_frame_t frame;assert(pn_frame_bind(&frame,pixels,sizeof pixels,100,100));
    int32_t width,again;assert(!pn_font_advance(&font,'W',&width));pn_frame_clear(&frame,15);assert(!pn_font_draw(&font,&frame,'W',10*64,60,PN_FONT_GRAY));memcpy(expected,pixels,sizeof pixels);
    assert(!pn_font_draw(&font,&frame,'W',10*64,60,PN_FONT_GRAY));pn_cache_snapshot(&pool);
    assert(pool.cache_stats[PN_CACHE_GLYPH].bytes && pool.cache_stats[PN_CACHE_GLYPH].hits);
    size_t bytes=pool.cache_stats[PN_CACHE_GLYPH].bytes,used=pool.used;void *engine=font.impl;
    assert(pn_cache_reclaim(&pool,SIZE_MAX)==bytes && pool.used==used-bytes && font.impl==engine);
    assert(!pool.cache_stats[PN_CACHE_GLYPH].bytes && pool.cache_stats[PN_CACHE_GLYPH].evictions);
    // 保留较小前台余量，直接绘制不能依赖缓存成功。/ Keep small foreground headroom; direct drawing cannot depend on successful caching.
    pool.limit=pool.used+256u*1024u;
    assert(!pn_font_advance(&font,'W',&again) && width==again);pn_frame_clear(&frame,15);assert(!pn_font_draw(&font,&frame,'W',10*64,60,PN_FONT_GRAY) && !memcmp(expected,pixels,sizeof pixels));
    pool.limit=4u*1024u*1024u;assert(!pn_font_advance(&font,'W',&again));pn_frame_clear(&frame,15);assert(!pn_font_draw(&font,&frame,'W',10*64,60,PN_FONT_GRAY));
    // 在已有缓存时逐项注入绘制分配失败，借用槽不得被重试回收。/ Inject rendering allocation failures with warm caches; retry must never reclaim borrowed slots.
    for(unsigned i=1;i<=12;i++){pool.fail_at=pool.attempts+i;pn_status_t s=pn_font_draw(&font,&frame,0x4e2d,10*64,60,PN_FONT_GRAY);assert(s==PN_OK || s==PN_NO_MEMORY);pool.fail_at=0;assert(!pn_font_draw(&font,&frame,'W',10*64,60,PN_FONT_GRAY));}
    measured_warm(&pool,&font);index_metrics(&pool,&font);pn_font_close(&font);pn_cache_snapshot(&pool);assert(!pool.used && !pool.live && !pool.caches && !pool.cache_stats[PN_CACHE_GLYPH].bytes);
    puts("glyph cache: eviction preserves face/metrics/pixels, low-budget direct rendering, warm-cache faults and release passed");return 0;
}
