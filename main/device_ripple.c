/* SPDX-License-Identifier: Apache-2.0
 * 中文：每拍按实际带数构建原相位表，查表时按输入行指针确定物理行、按段选表；未起步/已完成的等级输出保持。
 * English: each tick builds one factory LUT per active band; lookup derives the physical row from the input pointer and picks a table per run, with not-yet-started or finished levels holding. */
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include "device_ripple.h"
#include "e0470_epaper_waveform.h"
#include <string.h>
#include <stdatomic.h>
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
    bool armed,selected,changed_only,flat,white_push;int mode;
    atomic_bool invalid; ///< 两个供数任务共用 / Shared by both producers
    unsigned rotation; ///< 栏位轮换 / Column rotation
    bool full,tick; ///< 全覆盖与原厂白拍 / Full coverage and factory white tick
    bool follow; ///< 本次首擦暂借候选位图 / Borrow the candidate bitmap for this first erase
    bool follow_any; ///< 本次首擦实际捕获到深墨转白像素 / Deep-ink erasures actually captured on this first erase
    bool follow_direct; ///< 已由单遍掩码直填差分，选表时跳过整屏 follow_prepare / Diff already populated directly from push_pending; skip full follow_prepare on select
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
/// 只读借用原厂 FOLLOW 前 4 相（3W+1H）的轻量包装，不改写原厂表。/ Read-only 4-phase (3W+1H) wrapper borrowing vendor FOLLOW LUTs without mutation.
static EpdWaveformPhases follow_phases;
static const EpdWaveformPhases *follow_ranges[1];
static EpdWaveformMode follow_mode;
static const EpdWaveformMode *follow_modes[1];
static EpdWaveform follow_wave;
/// 残影账本：每像素1bit，按差分缓冲物理布局（行×列）。/ Ghost ledger: one bit per pixel in the difference buffer's physical layout (rows × columns).
static uint8_t ghost[PN_RIPPLE_ROWS*PN_RIPPLE_COLUMNS/8] PN_EXT_BSS;
/// 保留下一次扫描的补白候选，独立于维护账本。/ Next-scan candidates, separate from maintenance history.
static uint8_t push_pending[sizeof ghost] PN_EXT_BSS;
static bool push_pending_valid;
static unsigned body_policy; ///< 0 实验室，1 推荐，2 全白，3 自适应 / Lab, recommended, full or adaptive
static unsigned pending_body; ///< 隔离正文和实验室候选 / Separate reading and lab candidates

static bool ghost_all=true; ///< 账本不完整：下一次清理驱动整页 / Ledger incomplete: the next clean drives the whole page

enum { DU_TYPE=1, GC16_TYPE=2, GL16_TYPE=5, PACKING_1PPB_DIFFERENCE=0x100 };

int pn_device_ripple_ticks(void){return carrier.phases;}
void pn_device_ripple_ghost_forget(void){
    ghost_all=true;
    push_pending_valid=false;
}
void pn_device_ripple_ghost_clear(void){pn_device_ripple_ghost_forget();memset(ghost,0,sizeof ghost);ghost_all=false;}
bool pn_device_ripple_ghost_selective(void){return !ghost_all;}
void pn_device_ripple_scope(unsigned key){
    static unsigned scope;
    if(!key || key!=scope)push_pending_valid=false;
    scope=key;
}
void pn_device_ripple_finish(bool success,bool clean){
    if(!success)pn_device_ripple_ghost_forget();
    else if(clean)pn_device_ripple_ghost_clear();
}
void pn_device_ripple_note_area(const uint8_t *target,const uint8_t *shown,unsigned x,unsigned y,unsigned w,unsigned h){
    if(ghost_all || !target || !shown || x>=PN_RIPPLE_COLUMNS || y>=PN_RIPPLE_ROWS ||
       w>PN_RIPPLE_COLUMNS-x || h>PN_RIPPLE_ROWS-y)return;
    for(unsigned r=y;r<y+h;r++)for(unsigned c=x;c<x+w;c++){
        unsigned i=r*PN_RIPPLE_COLUMNS+c,shift=(i&1u)*4u,bit=1u<<(i&7u);
        if(((target[i/2]^shown[i/2])>>shift)&15u)ghost[i/8]|=bit;
        if(push_pending_valid && ((target[i/2]>>shift)&15u)!=15u)push_pending[i/8]&=(uint8_t)~bit;
    }
}
void pn_device_ripple_note_follow(const uint8_t *difference){
    pn_device_ripple_scope(0);
    if(ghost_all || !difference)return;
    for(unsigned i=0;i<PN_RIPPLE_ROWS*PN_RIPPLE_COLUMNS;i++)
        if(difference[i]!=0x88)ghost[i/8]|=1u<<(i&7u);
}
void pn_device_ripple_ghost_note(const uint8_t *target,const uint8_t *shown){
    pn_device_ripple_note_area(target,shown,0,0,PN_RIPPLE_COLUMNS,PN_RIPPLE_ROWS);
}
bool pn_device_ripple_allocate(pn_device_ripple_memory_t *m,unsigned *motion,bool *flat,bool reverse,void *(*allocate)(size_t)){
    if(!m || !motion || !flat || !allocate || m->tables || active.armed || *motion>2)return false;
    unsigned count=*flat || !m->rows[reverse]?1:*motion==2?PN_SWEEP_BANDS:PN_RIPPLE_BANDS;
    m->table_capacity=0;
    for(;;){
        m->tables=allocate(count*1024u);
        if(m->tables)break;
        if(count==1)return false;
        count=count==PN_SWEEP_BANDS?PN_RIPPLE_BANDS:1;
    }
    m->table_capacity=count;
    *flat=count==1;
    if(*flat)*motion=0;
    else if(count==PN_RIPPLE_BANDS && *motion==2)*motion=1;
    return true;
}
static inline uint32_t changed_bytes(uint32_t w){return ((w>>4)^w)&0x0F0F0F0Fu;}
/// 原图每个 8×8 块的墨量决定自适应档位，末块按实际行数归一。/ Select by old ink in each 8x8 tile, normalizing the short last tile.
static void push_prepare(uint8_t *diff){
    if(active.follow || pending_body!=body_policy)push_pending_valid=false;
    active.follow_any=false;
    pending_body=body_policy;
    static const uint8_t masks[][4]={
        {0,0,0,0}, {7,10,13,10}, {15,10,15,10}, {15,11,15,14}, {15,15,15,15}
    };
    for(unsigned y=0;y<PN_RIPPLE_ROWS;y+=8){
        unsigned rows=PN_RIPPLE_ROWS-y<8?PN_RIPPLE_ROWS-y:8;
        for(unsigned x=0;x<PN_RIPPLE_COLUMNS;x+=8){
            unsigned ink=0,full=rows*8u*15u;
            if(body_policy==3)for(unsigned j=0;j<rows;j++){
                const uint8_t *p=diff+(y+j)*PN_RIPPLE_COLUMNS+x;
                for(unsigned i=0;i<8;i++)ink+=15u-(p[i]&15u);
            }
            unsigned adaptive=ink*4>=full*3?1:ink*2>=full?2:3;
            for(unsigned j=0;j<rows;j++){
                unsigned r=y+j,offset=r*PN_RIPPLE_COLUMNS+x;
                unsigned zone=active.split_rows?r/(PN_RIPPLE_ROWS/4u):x/(PN_RIPPLE_COLUMNS/4u);
                if(active.descending)zone=3-zone;
                zone=(zone+active.rotation)%4u;
                unsigned index=body_policy==1?3:body_policy==2?4:body_policy==3?adaptive:active.full?4:3;
                unsigned mask=masks[index][r&3u]*17u;
                uint8_t pending=push_pending_valid?push_pending[offset/8]:0,next=0,history=ghost[offset/8];
                for(unsigned i=0;i<8;i++){
                    uint8_t v=diff[offset+i],bit=(uint8_t)(1u<<i);
                    if((v>>4)!=(v&15u)){
                        history|=bit;
                        if(active.follow){
                            // 只记本页深黑核心(0..2)刚擦成白色的点，原厂首擦不改写；实验室 B/C/D 比较 2W/3W/4W，产品全屏统一 +3W。
                            // Capture only fresh deep-black core erasures (0..2 -> 15), leaving the factory erase intact; lab B/C/D compare 2W/3W/4W and production applies +3W full-screen.
                            if((v>>4)==15 && (v&15u)<3u && (!active.lab || zone>0u)){next|=bit;active.follow_any=true;}
                        }else if((v>>4)==15 && (mask&bit)){
                            // 只有实验室 A/C 栏替换首擦。/ Only lab columns A/C substitute the first erase.
                            if(!body_policy && !(zone&1u))diff[offset+i]=0xf0;
                            if(body_policy || zone<2)next|=bit;
                        }
                    }else if(v==0xff && (pending&bit)){
                        diff[offset+i]=0xf0;
                    }
                }
                ghost[offset/8]=history;
                push_pending[offset/8]=next;
            }
        }
    }
    push_pending_valid=!active.follow;
}
void pn_device_ripple_body_push(unsigned policy){
    body_policy=active.armed && active.white_push && !active.lab && policy<=2?policy+1:0;
}
void pn_device_ripple_body_follow(void){
    if(active.armed && active.white_push && !active.lab && body_policy && active.mode==GL16_TYPE && !active.selected)
        active.follow=true;
}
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
            if(push_pending_valid)for(unsigned j=0;j<4;j++)if(((w>>(8*j+4))&15u)!=15u)push_pending[i/2u]&=(uint8_t)~(1u<<(shift+j));
            if(!changed)continue;
            for(unsigned j=0;j<4;j++)if(changed&(0xFFu<<(8*j)))*bits|=(uint8_t)(1u<<(shift+j));
        }else{
            unsigned marks=(*bits>>shift)&15u;if(!marks)continue;
            for(unsigned j=0;j<4;j++)if((marks&(1u<<j)) && !(changed&(0xFFu<<(8*j))))w^=1u<<(8*j);
            words[i]=w;
        }
    }
}

/// 每拍为各等级构表；载体只计时，源表独立。/ Build one table per level per tick; the carrier times the scan and the source bounds local phases.
static void ripple_build(uint8_t *lut,const EpdWaveformPhases *phases,int frame){
    (void)lut;
    if(phases!=&carrier || frame<0 || frame>=carrier.phases){
        active.invalid=true;
        memset(active.tables,0,(size_t)active.bands*1024u);
        return;
    }
    for(int b=0;b<active.bands;b++){
        int phase=frame-b*active.step;
        if(phase>=0 && phase<active.source->phases)active.build((uint8_t *)active.tables[b],active.source,phase);
        else memset(active.tables[b],0,sizeof active.tables[b]);
        // 柔和波纹不驱动颜色未变的像素（差分索引to==from），只有变化的文字随波前替换。/ Gentle ripples never drive unchanged pixels (difference index to==from); only changed text follows the wavefront.
        if(active.changed_only)for(unsigned v=0;v<(active.tick?15u:16u);v++)active.tables[b][v<<4|v]=0;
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
    if(width!=PN_RIPPLE_COLUMNS || at<base || at-base>=(uintptr_t)PN_RIPPLE_ROWS*PN_RIPPLE_COLUMNS || (at-base)%PN_RIPPLE_COLUMNS){active.invalid=true;memset(out,0,(width>PN_RIPPLE_COLUMNS?PN_RIPPLE_COLUMNS:width)/4);return;}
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
bool pn_device_ripple_follow_needed(void){
    return active.armed && active.follow && active.follow_any && active.mode==GL16_TYPE && active.selected && !active.invalid;
}
bool pn_device_ripple_follow_begin(void){
    if(!pn_device_ripple_follow_needed())return false;
    active.mode=DU_TYPE;
    active.selected=false;
    active.follow_direct=false;
    return true;
}
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "follow_nibble assumes little-endian byte order"
#endif
/// 4 位掩码展开为 4 个差分字节：0 -> 0xFF（保持），1 -> 0xFA（+3W 白推）。
/// Expand 4 mask bits into 4 diff bytes: 0 -> 0xFF (hold), 1 -> 0xFA (+3W white push).
static const uint32_t follow_nibble[16]={
    0xFFFFFFFFu,0xFFFFFFFAu,0xFFFFFAFFu,0xFFFFFAFAu,
    0xFFFAFFFFu,0xFFFAFFFAu,0xFFFAFAFFu,0xFFFAFAFAu,
    0xFAFFFFFFu,0xFAFFFFFAu,0xFAFFFAFFu,0xFAFFFAFAu,
    0xFAFAFFFFu,0xFAFAFFFAu,0xFAFAFAFFu,0xFAFAFAFAu,
};
bool pn_device_ripple_follow_prepare(const EpdWaveform *original,uint8_t *difference,bool *dirty_lines,uint8_t *dirty_columns,const EpdWaveform **waveform){
    if(!pn_device_ripple_follow_needed() || active.lab || !original || !difference || !dirty_lines || !dirty_columns || !waveform)return false;
    if(difference!=active.difference || ((uintptr_t)difference&15u))return false;
    if(original->num_temp_ranges!=1 || !original->temp_intervals)return false;
    const EpdWaveformPhases *src=e0470_waveform_phases(original,DU_TYPE);
    if(!src || !src->luts || src->phase_times || src->phases<(int)PN_DEVICE_FOLLOW_BODY_PHASES)return false;
    // 只读核验原厂表：0xFA 前 3 相推白(2)、第 3 相起全保持(0)，0xFF 前 4 相全保持(0)。
    // Read-only verification of factory FOLLOW: 0xFA pushes white (2) on phases 0..2 and holds (0) thereafter; 0xFF holds (0) on phases 0..3.
    for(int f=0;f<src->phases;f++){
        int want=f<3?2:0;
        if(e0470_phase_action(src,f,15,10)!=want)return false;
    }
    for(int f=0;f<(int)PN_DEVICE_FOLLOW_BODY_PHASES;f++){
        if(e0470_phase_action(src,f,15,15)!=0)return false;
    }
    follow_phases=(EpdWaveformPhases){.phases=(int)PN_DEVICE_FOLLOW_BODY_PHASES,.luts=src->luts,.phase_times=src->phase_times};
    follow_ranges[0]=&follow_phases;
    follow_mode=(EpdWaveformMode){.type=DU_TYPE,.temp_ranges=1,.range_data=follow_ranges};
    follow_modes[0]=&follow_mode;
    follow_wave=(EpdWaveform){.num_modes=1,.num_temp_ranges=1,.mode_data=follow_modes,.temp_intervals=original->temp_intervals};
    active.mode=DU_TYPE;
    active.selected=false;
    active.follow_direct=true;
    enum { MASK_ROW_BYTES=PN_RIPPLE_COLUMNS/8u };
    _Static_assert(MASK_ROW_BYTES%4u==0u,"row mask must be 32-bit aligned");
    for(unsigned r=0;r<PN_RIPPLE_ROWS;r++){
        const uint8_t *mask_row=push_pending+(size_t)r*MASK_ROW_BYTES;
        uint32_t any=0;
        for(unsigned w=0;w<MASK_ROW_BYTES/4u;w++){
            uint32_t chunk;
            memcpy(&chunk,mask_row+w*4u,sizeof chunk);
            any|=chunk;
        }
        if(!any){dirty_lines[r]=false;continue;}
        dirty_lines[r]=true;
        uint32_t *dst=(uint32_t *)(difference+(size_t)r*PN_RIPPLE_COLUMNS);
        for(unsigned b=0;b<MASK_ROW_BYTES;b++){
            uint8_t m=mask_row[b];
            dst[b*2u]=follow_nibble[m&15u];
            dst[b*2u+1u]=follow_nibble[m>>4];
        }
    }
    memset(dirty_columns,0xFF,PN_RIPPLE_COLUMNS/2u);
    *waveform=&follow_wave;
    return true;
}
/// 同图重扫只改候选 FF，异常非对角项保持并判本轮无效；产品固定使用原厂 FOLLOW 0xFA(+3W)，实验室 B/C/D 分别使用 0xFC(2W)/0xFA(3W)/0xF8(4W)。
/// Change only masked FF. Hold unexpected changes and reject the round; production uses factory FOLLOW 0xFA(+3W) and lab B/C/D use 0xFC(2W)/0xFA(3W)/0xF8(4W).
static void follow_prepare(uint8_t *diff){
    static const uint8_t codes[]={0xff,0xfc,0xfa,0xf8};
    for(unsigned r=0;r<PN_RIPPLE_ROWS;r++){
        for(unsigned c=0;c<PN_RIPPLE_COLUMNS;c+=8){
            unsigned offset=r*PN_RIPPLE_COLUMNS+c;
            uint8_t code=0xfa;
            if(active.lab){
                unsigned zone=active.split_rows?r/(PN_RIPPLE_ROWS/4u):c/(PN_RIPPLE_COLUMNS/4u);
                if(active.descending)zone=3-zone;
                zone=(zone+active.rotation)%4u;
                code=codes[zone];
            }
            unsigned mask=push_pending[offset/8];
            for(unsigned j=0;j<8;j++){
                uint8_t v=diff[offset+j];
                if((v>>4)!=(v&15u)){
                    diff[offset+j]=(uint8_t)((v>>4)*17u);
                    active.invalid=true;
                }else if(v==0xff && (mask&(1u<<j)))diff[offset+j]=code;
            }
        }
    }
}
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
void pn_device_ripple_lab_columns(pn_orientation_t orientation,unsigned rotation,bool full,bool tick,bool follow){
    if(!active.armed || !active.flat || active.mode!=GL16_TYPE)return;
    active.lab=true;
    active.split_rows=orientation==PN_ORIENT_PORTRAIT;
    active.descending=orientation!=PN_ORIENT_LANDSCAPE_R;
    active.rotation=rotation%4u;active.full=full;active.tick=tick;
    active.follow=follow && active.white_push;
}
bool pn_device_ripple_lab_follow_begin(void){
    return pn_device_ripple_follow_begin();
}
#endif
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
    for(int i=0;i<original->num_modes;i++)if(original->mode_data[i] && original->mode_data[i]->type==mode && original->mode_data[i]->temp_ranges==1 && original->mode_data[i]->range_data)source=original->mode_data[i]->range_data[0];
    // 逐相变时会让同拍不同等级要求不同时长，拒绝。/ Per-phase timing would demand different durations for levels sharing a tick, so refuse.
    if(!source || !source->luts || source->phase_times || source->phases<1 || source->phases>PN_DEVICE_RIPPLE_MAX_PHASES)return false;
    if(source==&carrier || ((uintptr_t)memory->tables&15u) ||
       memory->table_capacity<(flat?1u:motion==2?PN_SWEEP_BANDS:PN_RIPPLE_BANDS))return false;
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
    // 载体仅描述总拍数，动态扫描禁用前导跳相。/ The carrier describes total ticks only. Dynamic scans disable leading skips.
    bool changed_only=mode==GL16_TYPE || !ghost_all;
    if(changed_only)for(int f=0;f<source->phases;f++)for(int v=0;v<16;v++)carrier_luts[f][v][v/4]&=(uint8_t)~(3u<<(6-2*(v%4)));
    carrier_wave=(EpdWaveform){.num_modes=1,.num_temp_ranges=1,.mode_data=carrier_modes,.temp_intervals=original->temp_intervals};
    active.lab=false;active.tick=false;active.follow=false;active.follow_any=false;active.follow_direct=false;active.rotation=0;active.full=false;active.flat=flat;active.white_push=white_push;
    body_policy=0;
    active.source=source;active.rows=flat?NULL:memory->rows[direction];active.tables=memory->tables;active.difference=difference;
    active.selected=false;active.invalid=false;active.build=NULL;active.lookup=NULL;active.mode=mode;active.changed_only=changed_only;active.armed=true;
    *waveform=&carrier_wave;return true;
}
bool pn_device_ripple_select(int mode,pn_ripple_build_fn *build,pn_ripple_lookup_fn *lookup){
    if(!active.armed || active.selected || !build || !lookup || !*build || !*lookup || !(mode&PACKING_1PPB_DIFFERENCE) || (mode&0x3f)!=active.mode)return false;
    active.build=*build;active.lookup=*lookup;active.selected=true;
    if(active.mode==DU_TYPE){
        if(!active.follow_direct)follow_prepare((uint8_t *)active.difference);
        *lookup=pn_device_pack_line;
        return true;
    }
    if((active.lab && active.white_push) || body_policy)push_prepare((uint8_t *)active.difference);
    else {ghost_prepare((uint8_t *)active.difference);}
    *build=ripple_build;*lookup=ripple_lookup;return true;
}
bool pn_device_ripple_end(void){
    bool ok=active.armed && active.selected && !active.invalid && (!active.follow || !active.follow_any || active.mode==DU_TYPE);
    // 清残影成功清空账本；失败的扫描状态未知，下一次清整页。/ A successful clean empties the ledger; a failed scan leaves unknown state, so the next clean covers the page.
    if(ok && active.mode==GC16_TYPE)pn_device_ripple_ghost_clear();else if(!ok)pn_device_ripple_ghost_forget();
    active.flat=false;active.white_push=false;active.follow=false;active.follow_any=false;active.follow_direct=false;active.tables=NULL;active.source=NULL;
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
_Static_assert((int)MODE_PACKING_1PPB_DIFFERENCE==(int)PACKING_1PPB_DIFFERENCE && (int)MODE_GC16==(int)GC16_TYPE && (int)MODE_GL16==(int)GL16_TYPE && (int)MODE_DU==(int)DU_TYPE,"epdiy mode values");
/// 仅普通 1K 差分表走定长打包，波纹与其他打包方式保留各自的查表函数。
/// Only ordinary 1K difference tables use bounded packing. Keep ripple and other packing modes separate.
extern void calc_epd_input_1ppB_1k_S3_VE(const uint32_t *,uint8_t *,const uint8_t *,uint32_t);
LutFunctionPair __real_find_lut_functions(enum EpdDrawMode mode,uint32_t size);
LutFunctionPair __wrap_find_lut_functions(enum EpdDrawMode mode,uint32_t size){
    LutFunctionPair pair=__real_find_lut_functions(mode,size);
    if(size<EPD_1PPB_LUT_1K_SIZE || pair.build_func!=epd_build_1ppB_lut_1k || pair.lookup_func!=calc_epd_input_1ppB_1k_S3_VE)return pair;
    pn_ripple_build_fn build=pair.build_func;pn_ripple_lookup_fn lookup=pair.lookup_func;
    if(pn_device_ripple_select((int)mode,&build,&lookup)){pair.build_func=build;pair.lookup_func=lookup;}
    else pair.lookup_func=pn_device_pack_line;
    return pair;
}
#endif
