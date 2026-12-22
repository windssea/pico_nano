/* SPDX-License-Identifier: Apache-2.0
 * 中文：每拍为8个弧形等级各构一张原GC16相位LUT，查表时按输入行指针确定物理行、按段选表；未起步/已完成的等级输出保持。
 * English: each tick builds one original GC16 phase LUT per arc level; lookup derives the physical row from the input pointer and picks a table per run, with not-yet-started or finished levels holding. */
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include "device_ripple.h"
#include <string.h>
#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif
#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define PN_EXT_BSS EXT_RAM_BSS_ATTR ///< 大静态表放PSRAM，片内留给无线与任务栈 / Large static tables live in PSRAM, leaving internal RAM for radio and task stacks
#else
#define PN_EXT_BSS
#endif

static struct {
    int bands,step; ///< 本次级数和相位间隔 / Levels and phase stride for this scan
    bool armed,selected,invalid,changed_only,flat,white_push;int mode;
    bool lab,split_rows,descending; ///< 物理坐标递增时档位递减 / Levels decrease along the physical axis
    const EpdWaveformPhases *source;
    const pn_ripple_row_t *rows;
    uint32_t (*tables)[256];
    const uint8_t *difference;
    pn_ripple_build_fn build;
    pn_ripple_lookup_fn lookup;
} active;
static uint8_t carrier_luts[PN_DEVICE_RIPPLE_MAX_PHASES+(PN_SWEEP_BANDS-1)*2][16][4] PN_EXT_BSS;
static EpdWaveformPhases carrier;
static const EpdWaveformPhases *carrier_ranges[1];
static EpdWaveformMode carrier_mode;
static const EpdWaveformMode *carrier_modes[1];
static EpdWaveform carrier_wave;
/// 残影账本：每像素1bit，按差分缓冲物理布局（行×列）。/ Ghost ledger: one bit per pixel in the difference buffer's physical layout (rows × columns).
static uint8_t ghost[PN_RIPPLE_ROWS*PN_RIPPLE_COLUMNS/8] PN_EXT_BSS;
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
/// 仅诊断版保留下一次扫描的补白候选，独立于维护账本。/ Diagnostic-only next-scan candidates, separate from maintenance history.
static uint8_t lab_pending[sizeof ghost] PN_EXT_BSS;
static bool lab_pending_valid;
static unsigned body_policy; ///< 0 实验室，1 推荐，2 全白，3 自适应 / Lab, recommended, full or adaptive
static unsigned pending_body; ///< 隔离正文和实验室候选 / Separate reading and lab candidates

#endif
static bool ghost_all=true; ///< 账本不完整：下一次清理驱动整页 / Ledger incomplete: the next clean drives the whole page

enum { GC16_TYPE=2, GL16_TYPE=5, PACKING_1PPB_DIFFERENCE=0x100 };

int pn_device_ripple_ticks(void){return carrier.phases;}
void pn_device_ripple_ghost_forget(void){
    ghost_all=true;
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
    lab_pending_valid=false;
#endif
}
void pn_device_ripple_ghost_clear(void){pn_device_ripple_ghost_forget();memset(ghost,0,sizeof ghost);ghost_all=false;}
bool pn_device_ripple_ghost_selective(void){return !ghost_all;}
void pn_device_ripple_ghost_note(const uint8_t *target,const uint8_t *shown){
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
    lab_pending_valid=false;
#endif
    if(ghost_all || !target || !shown)return;
    // 4bpp帧每字节两像素且行宽恰为1216/2，故像素序号=2×字节偏移；每32位字8像素正好对应账本1字节。
    // 4bpp frames hold two pixels per byte with rows exactly 1216/2 bytes, so pixel index = 2 x byte offset; each 32-bit word's 8 pixels map to exactly one ledger byte.
    for(size_t k=0;k<sizeof ghost;k++){
        uint32_t a,b;memcpy(&a,target+4*k,4);memcpy(&b,shown+4*k,4);uint32_t x=a^b;if(!x)continue;
        x|=x>>1;x|=x>>2;x&=0x11111111u;uint8_t bits=0;for(unsigned i=0;i<8;i++)bits|=(uint8_t)(((x>>(4*i))&1u)<<i);ghost[k]|=bits;
    }
}
/// 四字节内各像素(to<<4|from)是否同色：同色字节结果为0。/ Same-color test for four (to<<4|from) bytes: a same-color byte yields zero.
static inline uint32_t changed_bytes(uint32_t w){return ((w>>4)^w)&0x0F0F0F0Fu;}
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
/// 原图每个 8×8 块的墨量决定自适应档位，末块按实际行数归一。/ Select by old ink in each 8x8 tile, normalizing the short last tile.
static void lab_prepare(uint8_t *diff){
    if(pending_body!=body_policy)lab_pending_valid=false;
    pending_body=body_policy;
    static const uint8_t masks[][4]={
        {0,0,0,0}, {7,10,13,10}, {15,10,15,10}, {15,11,15,14}, {15,15,15,15}
    };
    for(unsigned y=0;y<PN_RIPPLE_ROWS;y+=8){
        unsigned rows=PN_RIPPLE_ROWS-y<8?PN_RIPPLE_ROWS-y:8;
        for(unsigned x=0;x<PN_RIPPLE_COLUMNS;x+=8){
            unsigned ink=0,full=rows*8u*15u;
            if(!body_policy || body_policy==3)for(unsigned j=0;j<rows;j++){
                const uint8_t *p=diff+(y+j)*PN_RIPPLE_COLUMNS+x;
                for(unsigned i=0;i<8;i++)ink+=15u-(p[i]&15u);
            }
            unsigned adaptive=ink*4>=full*3?1:ink*2>=full?2:3;
            for(unsigned j=0;j<rows;j++){
                unsigned r=y+j,offset=r*PN_RIPPLE_COLUMNS+x;
                unsigned zone=active.split_rows?r/(PN_RIPPLE_ROWS/4u):x/(PN_RIPPLE_COLUMNS/4u);
                if(active.descending)zone=3-zone;
                unsigned index=body_policy==1?3:body_policy==2?4:body_policy==3?adaptive:zone==0?0:zone==1?3:zone==2?adaptive:4;
                unsigned mask=masks[index][r&3u]*17u;
                uint8_t pending=lab_pending_valid?lab_pending[offset/8]:0,next=0,history=ghost[offset/8];
                for(unsigned i=0;i<8;i++){
                    uint8_t v=diff[offset+i],bit=(uint8_t)(1u<<i);
                    if((v>>4)!=(v&15u)){
                        history|=bit;
                        if((v>>4)==15 && (mask&bit)){
                            // 入选的灰字立即走原纯白迁移；实验室保留真实迁移作对照。
                            // Erase selected gray edges using the original white-only transition. Keep lab controls intact.
                            if(body_policy)diff[offset+i]=0xf0;
                            next|=bit;
                        }
                    }else if(v==0xff && (pending&bit)){
                        diff[offset+i]=0xf0;
                        history&=(uint8_t)~bit;
                    }
                }
                ghost[offset/8]=history;
                lab_pending[offset/8]=next;
            }
        }
    }
    lab_pending_valid=true;
}
void pn_device_ripple_body_push(unsigned policy){
    body_policy=active.armed && active.white_push && !active.lab && policy<=2?policy+1:0;
}
#endif
/// 差分就绪后、首拍前执行一次：柔和波纹把变化像素记入账本；选择性清理把账上同色像素改成from相差一级的迁移，
/// 使其仍按原GC16完整清理并落到同一目标灰度，而账外同色像素命中清零的同色项保持不动。
/// Run once after the difference is ready and before the first tick: gentle ripples record changed pixels; a selective clean rewrites ledger same-color pixels into a transition whose from differs by one level,
/// so they still run the complete original GC16 and land on the same target gray, while off-ledger same-color pixels hit the zeroed same-color entries and hold.
static void ghost_prepare(uint8_t *difference){
    if(ghost_all)return;
    uint32_t *words=(uint32_t *)difference;
    for(size_t i=0;i<(size_t)PN_RIPPLE_ROWS*PN_RIPPLE_COLUMNS/4u;i++){
        uint32_t w=words[i],changed=changed_bytes(w);uint8_t *bits=&ghost[i/2u];unsigned shift=(unsigned)(i&1u)*4u;
        if(active.mode==GL16_TYPE){
            // 白推：账上且保持纯白(0xFF)的像素改为0→15迁移——原GL16该项只有约18个白相、没有黑相，推掉浅灰残影而不闪黑；推后出账。
            // White push: ledger pixels staying pure white (0xFF) become the 0->15 transition, whose original GL16 entry is about 18 white phases with no black phase, removing light-gray ghosts without a dark flash; pushed pixels leave the ledger.
            if(active.white_push){
                unsigned marks=(*bits>>shift)&15u;
                if(marks){
                    for(unsigned j=0;j<4;j++)if((marks&(1u<<j)) && ((w>>(8*j))&0xFFu)==0xFFu){
                        w&=~(0x0Fu<<(8*j));
                        *bits&=(uint8_t)~(1u<<(shift+j));
                    }
                    words[i]=w;
                }
            }
            if(!changed)continue;
            for(unsigned j=0;j<4;j++)if(changed&(0xFFu<<(8*j)))*bits|=(uint8_t)(1u<<(shift+j));
        }else{
            unsigned marks=(*bits>>shift)&15u;if(!marks)continue;
            for(unsigned j=0;j<4;j++)if((marks&(1u<<j)) && !(changed&(0xFFu<<(8*j))))w^=1u<<(8*j);
            words[i]=w;
        }
    }
}

/// 每拍为各等级构表；前导保持判断仍读载体中原样复制的前P相。/ Build one table per level per tick; leading-hold detection still reads the first P phases copied verbatim into the carrier.
static void ripple_build(uint8_t *lut,const EpdWaveformPhases *phases,int frame){
    (void)lut;(void)phases;
    for(int b=0;b<active.bands;b++){
        int phase=frame-b*active.step;
        if(phase>=0 && phase<active.source->phases)active.build((uint8_t *)active.tables[b],active.source,phase);
        else memset(active.tables[b],0,sizeof active.tables[b]);
        // 柔和波纹不驱动颜色未变的像素（差分索引to==from），只有变化的文字随波前替换。/ Gentle ripples never drive unchanged pixels (difference index to==from); only changed text follows the wavefront.
        if(active.changed_only)for(unsigned v=0;v<16;v++)active.tables[b][v<<4|v]=0;
    }
}
/// 四像素一组跨段时逐像素选表，组内像素顺序同原查表（低位在左）。/ A four-pixel group crossing runs selects per pixel, in the original order (low bits first).
static inline uint8_t IRAM_ATTR mixed_group(const pn_ripple_row_t *row,unsigned segment,const uint8_t *bytes,unsigned x){
    uint8_t packed=0;
    for(unsigned j=0;j<4;j++){while(row->end[segment]<=x+j)segment++;packed|=(uint8_t)(active.tables[row->band[segment]][bytes[x+j]]<<(2*j));}
    return packed;
}
static void IRAM_ATTR ripple_lookup(const uint32_t *line,uint8_t *out,const uint8_t *lut,uint32_t width){
    (void)lut;
    uintptr_t at=(uintptr_t)line,base=(uintptr_t)active.difference;
    // 只接受冻结的完整差分布局；行号来自指针，禁止用调用次数推测。/ Accept only the frozen full difference layout; the row comes from the pointer, never a call count.
    if(width!=PN_RIPPLE_COLUMNS || at<base || at-base>=(uintptr_t)PN_RIPPLE_ROWS*PN_RIPPLE_COLUMNS || (at-base)%PN_RIPPLE_COLUMNS){active.invalid=true;memset(out,0,width/4);return;}
    // 平铺（菜单维护）不错峰：整行一张表，交给原查表。/ Flat (menu maintenance) has no stagger: one table per line through the original lookup.
    if(active.flat){active.lookup(line,out,(const uint8_t *)active.tables[0],width);return;}
    const pn_ripple_row_t *row=&active.rows[(at-base)/PN_RIPPLE_COLUMNS];const uint8_t *bytes=(const uint8_t *)line;
    unsigned x=0,segment=0;
    while(x<PN_RIPPLE_COLUMNS){
        while(row->end[segment]<=x)segment++;
        unsigned stop=row->end[segment]&~3u;
        if(stop>x){
            const uint32_t *table=active.tables[row->band[segment]];unsigned n=stop-x;
            // 足够长的段交给原查表（含S3向量路径），短段逐组查同一张表。/ Long runs go to the original lookup (including the S3 vector path); short runs look up the same table group by group.
            if(n>=32)active.lookup((const uint32_t *)(bytes+x),out+x/4,(const uint8_t *)table,n);
            else for(unsigned g=x;g<stop;g+=4)out[g/4]=(uint8_t)(table[bytes[g]]|(table[bytes[g+1]]<<2)|(table[bytes[g+2]]<<4)|(table[bytes[g+3]]<<6));
            x=stop;continue;
        }
        out[x/4]=mixed_group(row,segment,bytes,x);x+=4;
    }
}
void pn_device_ripple_lab_columns(pn_orientation_t orientation,bool reversed){
    if(!active.armed || !active.flat || !active.white_push)return;
    active.lab=true;
    active.split_rows=orientation==PN_ORIENT_PORTRAIT;
    active.descending=orientation==PN_ORIENT_LANDSCAPE_R?reversed:!reversed;
}
bool pn_device_ripple_begin(pn_device_ripple_memory_t *memory,const EpdWaveform *original,int mode,bool reverse,const uint8_t *difference,const EpdWaveform **waveform){
    return pn_device_ripple_begin_ex(memory,original,mode,reverse,false,false,difference,waveform);
}
bool pn_device_ripple_begin_ex(pn_device_ripple_memory_t *memory,const EpdWaveform *original,int mode,bool reverse,bool flat,bool white_push,const uint8_t *difference,const EpdWaveform **waveform){
    return pn_device_ripple_begin_motion(0,memory,original,mode,reverse,flat,white_push,difference,waveform);
}
bool pn_device_ripple_begin_motion(unsigned motion,pn_device_ripple_memory_t *memory,const EpdWaveform *original,int mode,bool reverse,bool flat,bool white_push,const uint8_t *difference,const EpdWaveform **waveform){
    if(motion>2 || (flat && motion))return false;
    if((white_push && (mode!=GL16_TYPE || ghost_all)))return false;
    if(active.armed || !memory || !memory->tables || !original || !difference || !waveform || ((uintptr_t)difference&15u) || original->num_temp_ranges!=1 || !original->mode_data || (mode!=GC16_TYPE && mode!=GL16_TYPE))return false;
    const EpdWaveformPhases *source=NULL;
    for(int i=0;i<original->num_modes;i++)if(original->mode_data[i] && original->mode_data[i]->type==mode && original->mode_data[i]->temp_ranges==1)source=original->mode_data[i]->range_data[0];
    // 逐相变时会让同拍不同等级要求不同时长，拒绝。/ Per-phase timing would demand different durations for levels sharing a tick, so refuse.
    if(!source || !source->luts || source->phase_times || source->phases<1 || source->phases>PN_DEVICE_RIPPLE_MAX_PHASES)return false;
    int direction=reverse?1:0;
    if(!flat){
        if(!memory->rows[direction])return false;
        unsigned shape=motion<2?0:motion;
        unsigned key=shape*4u+(unsigned)pn_ui_orientation();
        if(!memory->rows_ready[direction] || memory->geometry[direction]!=key){
            memory->rows_ready[direction]=false;
            pn_ripple_row_t *runs=memory->rows[direction];
            if((shape?pn_sweep_rows(reverse,runs,PN_RIPPLE_ROWS):pn_ripple_rows(reverse,runs,PN_RIPPLE_ROWS))!=PN_OK)return false;
            memory->geometry[direction]=key;
            memory->rows_ready[direction]=true;
        }
    }
    active.bands=flat?1:motion>=2?PN_SWEEP_BANDS:PN_RIPPLE_BANDS;
    active.step=motion==2?2:motion==1?3:PN_DEVICE_RIPPLE_STEP;
    int ticks=source->phases+(active.bands-1)*active.step;
    if((size_t)ticks>sizeof carrier_luts/sizeof carrier_luts[0])return false;
    memset(carrier_luts,0,sizeof carrier_luts);memcpy(carrier_luts,source->luts,(size_t)source->phases*16u*4u);
    carrier=(EpdWaveformPhases){.phases=ticks,.luts=&carrier_luts[0][0][0],.phase_times=NULL};
    carrier_ranges[0]=&carrier;carrier_mode=(EpdWaveformMode){.type=(uint8_t)mode,.temp_ranges=1,.range_data=carrier_ranges};carrier_modes[0]=&carrier_mode;
    // 前导跳过只看载体：柔和波纹的同色迁移不驱动，载体里也清零，免得因其早起步少跳。/ Leading skip reads only the carrier: gentle ripples zero same-color transitions there too so their early start never shortens the skip.
    bool changed_only=mode==GL16_TYPE || !ghost_all;
    if(changed_only)for(int f=0;f<source->phases;f++)for(int v=0;v<16;v++)carrier_luts[f][v][v/4]&=(uint8_t)~(3u<<(6-2*(v%4)));
    carrier_wave=(EpdWaveform){.num_modes=1,.num_temp_ranges=1,.mode_data=carrier_modes,.temp_intervals=original->temp_intervals};
    active.lab=false;active.flat=flat;active.white_push=white_push;
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
    body_policy=0;
#endif
    active.source=source;active.rows=flat?NULL:memory->rows[direction];active.tables=memory->tables;active.difference=difference;
    active.selected=false;active.invalid=false;active.build=NULL;active.lookup=NULL;active.mode=mode;active.changed_only=changed_only;active.armed=true;
    *waveform=&carrier_wave;return true;
}
bool pn_device_ripple_select(int mode,pn_ripple_build_fn *build,pn_ripple_lookup_fn *lookup){
    if(!active.armed || !build || !lookup || !*build || !*lookup || !(mode&PACKING_1PPB_DIFFERENCE) || (mode&0x3f)!=active.mode)return false;
    active.build=*build;active.lookup=*lookup;active.selected=true;
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
    if(active.lab || body_policy)lab_prepare((uint8_t *)active.difference);
    else {lab_pending_valid=false;ghost_prepare((uint8_t *)active.difference);}
#else
    ghost_prepare((uint8_t *)active.difference);
#endif
    *build=ripple_build;*lookup=ripple_lookup;return true;
}
bool pn_device_ripple_end(void){
    bool ok=active.armed && active.selected && !active.invalid;
    // 清残影成功清空账本；失败的扫描状态未知，下一次清整页。/ A successful clean empties the ledger; a failed scan leaves unknown state, so the next clean covers the page.
    if(ok && active.mode==GC16_TYPE)pn_device_ripple_ghost_clear();else if(!ok)pn_device_ripple_ghost_forget();
    active.flat=false;active.white_push=false;
    active.armed=false;active.selected=false;active.build=NULL;active.lookup=NULL;active.rows=NULL;active.difference=NULL;
    return ok;
}

// 旋转只影响上游帧转换。向量查表只处理对齐的前段，最后 16 个像素按字节写到行末。
// Rotation happens upstream. Vectorize the aligned prefix and finish the last 16 pixels with byte stores.
_Static_assert(PN_RIPPLE_COLUMNS/4==304 && PN_RIPPLE_COLUMNS%64==0,"aligned E0470 scan row");
#if defined(ESP_PLATFORM) || defined(PN_TEST_ROW_VECTOR)
extern void calc_epd_input_1ppB_1k_S3_VE_aligned(const uint32_t *,uint8_t *,const uint8_t *,uint32_t);
#endif
void IRAM_ATTR pn_device_pack_line(const uint32_t *line,uint8_t *out,const uint8_t *lut,uint32_t width){
    const uint8_t *src=(const uint8_t *)line;
    const uint32_t *actions=(const uint32_t *)lut;
    if(width!=PN_RIPPLE_COLUMNS)return;
#if defined(ESP_PLATFORM) || defined(PN_TEST_ROW_VECTOR)
    if(!(((uintptr_t)line|(uintptr_t)out)&15u)){
        const uint32_t prefix=PN_RIPPLE_COLUMNS-16u;
        calc_epd_input_1ppB_1k_S3_VE_aligned(line,out,lut,prefix);
        src+=prefix;out+=prefix/4u;width-=prefix;
    }
#endif
    for(uint32_t i=0;i<width/4u;i++,src+=4){
        out[i]=(uint8_t)(actions[src[0]]|(actions[src[1]]<<2)|(actions[src[2]]<<4)|(actions[src[3]]<<6));
    }
}

#if defined(ESP_PLATFORM) || defined(PN_TEST_ROW_VECTOR)
#include "output_common/line_queue.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define PN_ROW_ALLOC(n) heap_caps_calloc((n),sizeof(uint8_t *),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)
#else
extern uint8_t **pn_test_row_alloc(int count);
#define PN_ROW_ALLOC(n) pn_test_row_alloc(n)
#endif
#include <stdlib.h>
/// 行指针表由供数任务和中断共享，按指针数放入片内，驱动仍负责原有行分配和队列销毁。
/// Keep the producer/ISR pointer array in internal RAM. The driver still owns row allocation and queue teardown.
LineQueue_t __real_lq_init(int count,int size);
LineQueue_t __wrap_lq_init(int count,int size){
    LineQueue_t queue=__real_lq_init(count,size);
    uint8_t **rows=PN_ROW_ALLOC(count);
    if(!rows)return queue;
    memcpy(rows,queue.bufs,count*sizeof(*rows));
    free(queue.bufs);
    queue.bufs=rows;
    return queue;
}
#endif
#ifdef ESP_PLATFORM
#include "output_common/lut.h"
_Static_assert((int)MODE_PACKING_1PPB_DIFFERENCE==(int)PACKING_1PPB_DIFFERENCE && (int)MODE_GC16==(int)GC16_TYPE && (int)MODE_GL16==(int)GL16_TYPE,"epdiy mode values");
/// 仅普通 1K 差分表走定长打包，波纹与其他打包方式保留各自的查表函数。
/// Only ordinary 1K difference tables use bounded packing. Keep ripple and other packing modes separate.
LutFunctionPair __real_find_lut_functions(enum EpdDrawMode mode,uint32_t size);
LutFunctionPair __wrap_find_lut_functions(enum EpdDrawMode mode,uint32_t size){
    LutFunctionPair pair=__real_find_lut_functions(mode,size);
    if(size<1024u)return pair;
    pn_ripple_build_fn build=pair.build_func;pn_ripple_lookup_fn lookup=pair.lookup_func;
    if(pn_device_ripple_select((int)mode,&build,&lookup)){pair.build_func=build;pair.lookup_func=lookup;}
    else if(pair.build_func==epd_build_1ppB_lut_1k && pair.lookup_func)pair.lookup_func=pn_device_pack_line;
    return pair;
}
#endif
