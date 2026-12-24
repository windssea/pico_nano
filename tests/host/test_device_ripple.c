/* SPDX-License-Identifier: Apache-2.0
 * 中文：水波纹选表对照原GC16与独立几何：每拍每像素动作、乱序行、短/跨段、坏指针与透明非水波任务。
 * English: ripple selection against the original GC16 and independent geometry: per-tick per-pixel actions, reordered rows, short/crossing runs, bad pointers and transparent non-ripple jobs. */
#include "device_ripple.h"
#include "device_frame.h"
#include "e0470_epaper_waveform.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { W=PN_RIPPLE_COLUMNS, H=PN_RIPPLE_ROWS };
static unsigned original_lookups;
#include "device_wave.h"
typedef struct {int width,height;} EpdRect;
#include "ripple_driver.inc"
#define reference_build epd_build_1ppB_lut_1k
static unsigned attempts,fail_count;
static void *try_tables(size_t bytes){
    static const size_t sizes[]={15360,8192,1024};
    assert(attempts<3 && bytes==sizes[attempts]);
    return attempts++<fail_count?NULL:aligned_alloc(16,bytes);
}
/// 原查表替身，像素0在低位；任意4像素对齐起点。/ Original lookup double with pixel zero in the low bits, from any four-pixel-aligned start.
static void reference_lookup(const uint32_t *line,uint8_t *out,const uint8_t *lut,uint32_t width){
    const uint8_t *b=(const uint8_t *)line;const uint32_t *t=(const uint32_t *)lut;original_lookups++;
    assert(!((uintptr_t)line&3u) && !(width&3u));
    for(uint32_t x=0;x<width;x+=4)out[x/4]=(uint8_t)(t[b[x]]|(t[b[x+1]]<<2)|(t[b[x+2]]<<4)|(t[b[x+3]]<<6));
}
/// 独立几何：浮点半径分级，与产品整数实现不同源。/ Independent geometry: floating-point radius levels, not sharing the product integer code.
static unsigned oracle_band(bool reverse,int row,int column){
    double cx=reverse?-320.0:1003.0,x=683-row,y=column;double far=ceil(sqrt(1003.0*1003.0+608.0*608.0));
    double d2=(x-cx)*(x-cx)+(y-608.0)*(y-608.0);unsigned band=0;
    for(unsigned b=1;b<8;b++){double r=floor(320.0+(far-320.0)*b/8.0);if(d2>=r*r)band=b;}
    return band;
}
static unsigned vector_calls;
/// 主机替身仅核对向量前段，行尾仍由实际适配器写入。/ The host double checks the vector prefix, leaving the tail to the board adapter.
void calc_epd_input_1ppB_1k_S3_VE_aligned(const uint32_t *line,uint8_t *out,const uint8_t *lut,uint32_t width){
    assert(!(((uintptr_t)line|(uintptr_t)out)&15u) && width==1200);
    reference_lookup(line,out,lut,width);vector_calls++;
}
/// 从逻辑帧独立推导每个物理像素，检查整行、行尾和下一行的边界。
/// Derive each physical pixel from logical coordinates and check both scan-row boundaries.
static void check_scan_rows(pn_orientation_t orientation,const EpdWaveformPhases *wave){
    const int portrait=orientation==PN_ORIENT_PORTRAIT;
    const int width=portrait?H:W,height=portrait?W:H;
    const size_t stride=(size_t)width/2u+3u,bytes=(size_t)W*H/2u;
    uint8_t *src=malloc(stride*height),*panel=aligned_alloc(16,bytes);
    assert(src && panel);
    memset(src,0xa5,stride*height);
    pn_frame_t frame={src,width,height,stride};
    for(int y=0;y<height;y++)for(int x=0;x<width;x++)
        pn_frame_pixel(&frame,x,y,(uint8_t)((3*x+5*y+(x*y)%17)&15));
    assert(pn_device_frame_copy_orient(orientation,&frame,panel,bytes)==PN_OK);
    _Alignas(16) uint8_t diff[W],guarded[16+W/4+16];
    uint32_t actions[256];
    for(int r=0;r<H;r++){
        int phase=r%wave->phases;
        reference_build((uint8_t *)actions,wave,phase);
        for(int c=0;c<W;c++){
            unsigned gray=(panel[(size_t)r*(W/2)+c/2]>>(4*(c&1)))&15u;
            diff[c]=(uint8_t)((gray<<4)|((c+r)&15));
        }
        memset(guarded,0x6d,sizeof guarded);
        pn_device_pack_line((const uint32_t *)diff,guarded+16,(const uint8_t *)actions,W);
        _Alignas(16) uint8_t shifted[W/4+2];memset(shifted,0xa5,sizeof shifted);
        if(r==0){
            // 错把逻辑宽度或填充字节算入扫描宽度时不能触碰输出。/ Reject logical or padded widths without touching the destination.
            pn_device_pack_line((const uint32_t *)diff,shifted+1,(const uint8_t *)actions,H);
            pn_device_pack_line((const uint32_t *)diff,shifted+1,(const uint8_t *)actions,W+16);
            for(size_t k=0;k<sizeof shifted;k++)assert(shifted[k]==0xa5);
        }
        pn_device_pack_line((const uint32_t *)diff,shifted+1,(const uint8_t *)actions,W);
        assert(shifted[0]==0xa5 && shifted[W/4+1]==0xa5 && !memcmp(shifted+1,guarded+16,W/4));
        for(int k=0;k<16;k++)assert(guarded[k]==0x6d && guarded[16+W/4+k]==0x6d);
        for(int c=0;c<W;c++){
            int x=portrait?H-1-r:orientation==PN_ORIENT_LANDSCAPE_R?c:W-1-c;
            int y=portrait?c:orientation==PN_ORIENT_LANDSCAPE_R?r:H-1-r;
            int gray=pn_frame_get(&frame,x,y);
            int actual=(guarded[16+c/4]>>(2*(c&3)))&3;
            assert(actual==e0470_phase_action(wave,phase,gray,(c+r)&15));
        }
    }
    free(panel);free(src);
}
#include "output_common/line_queue.h"
static uint8_t **original_rows;
static uint8_t pixels[64][304];
static bool fail_rows;
LineQueue_t __wrap_lq_init(int count,int size);
LineQueue_t __real_lq_init(int count,int size){
    assert(count==64 && size==304);
    original_rows=calloc(64,sizeof(*original_rows));assert(original_rows);
    for(int i=0;i<count;i++)original_rows[i]=pixels[i];
    return (LineQueue_t){.size=count,.element_size=(size_t)size,.bufs=original_rows};
}
uint8_t **pn_test_row_alloc(int count){
    return fail_rows?NULL:calloc((size_t)count,sizeof(uint8_t *));
}
/// 强制片内表申请失败，原表仍可读写并由队列释放。/ Force allocation failure and verify original ownership and access.
static void test_row_tables(void){
    for(int attempt=0;attempt<2;attempt++){
        fail_rows=attempt==0;
        LineQueue_t q=__wrap_lq_init(64,304);
        assert(q.size==64 && q.element_size==304);
        if(fail_rows)assert(q.bufs==original_rows);
        for(int i=0;i<64;i++){assert(q.bufs[i]==pixels[i]);q.bufs[i][303]=(uint8_t)i;}
        free(q.bufs);
    }
}
// 只替换硬件边界，全屏差分、强制脏标记、回写与构表使用原代码。
// Stub the device boundary, retaining factory interlace, forced dirtiness, writeback and LUT build.
enum EpdDrawMode { MODE_DU=1,MODE_GL16=5,MODE_PACKING_1PPB_DIFFERENCE=256 };
enum EpdDrawError { EPD_DRAW_SUCCESS,EPD_DRAW_EMPTY_LINE_QUEUE };
typedef struct {
    uint8_t *front_fb,*back_fb,*difference_fb,*dirty_columns; ///< 原生布局 / Native buffers
    bool *dirty_lines; ///< 行标记 / Row flags
    const EpdWaveform *waveform; ///< 当前表 / Current waveform
} EpdiyHighlevelState;
#define epd_full_screen() ((EpdRect){W,H})
#define epd_height() H
#define epd_width() W
#define esp_timer_get_time() 0u
#define ESP_LOGI(...) ((void)0)
#define hl_record_timing(a,b,c) ((void)(a),(void)(b),(void)(c))
static void epd_difference_image_cropped(uint8_t *,uint8_t *,EpdRect,uint8_t *,bool *,uint8_t *);
static enum EpdDrawError epd_draw_base(EpdRect,uint8_t *,EpdRect,int,int,bool *,uint8_t *,const EpdWaveform *);
#include "ripple_full.inc"
static void epd_difference_image_cropped(uint8_t *to,uint8_t *from,EpdRect area,uint8_t *data,bool *rows,uint8_t *cols){
    memset(cols,0,W/2);
    for(int r=0;r<area.height;r++)
        rows[r]=_interlace_line_unaligned(to+r*W/2,from+r*W/2,data+r*W,cols,area.width);
}
static int orientation,rotation,fail_mode;
static bool body_follow_mode;
static const EpdWaveform *expected_gl_wave;
static enum EpdDrawError epd_draw_base(EpdRect area,uint8_t *data,EpdRect crop,int mode,int temperature,
                                       bool *rows,uint8_t *cols,const EpdWaveform *wave){
    assert(area.width==W && crop.height==H && temperature==25 && !s_leading_skip_enabled);
    for(int r=0;r<H;r++)assert(rows[r]);
    for(int c=0;c<W/2;c++)assert(cols[c]==255);
    bool du=mode==0x101;
    assert(du?wave==&E0470_FOLLOW_WAVEFORM:mode==0x105);
    pn_ripple_build_fn build=reference_build;
    pn_ripple_lookup_fn lookup=reference_lookup;
    assert(pn_device_ripple_select(mode,&build,&lookup));
    const EpdWaveformPhases *seq=e0470_waveform_phases(wave,mode&63);
    const EpdWaveformPhases *gl=e0470_waveform_phases(expected_gl_wave?expected_gl_wave:pn_device_wave_aligned(),5);
    assert(seq && gl && seq->phases==(du?8:pn_device_ripple_ticks()));
    if(du)assert(build==reference_build && lookup==pn_device_pack_line);
    // 每行覆盖全部 256 种迁移，核对所有像素差分与逐拍动作（产品全屏 0xFA +3W，实验室 A 0W / B 2W / C 3W / D 4W）。
    // Each row spans all 256 transitions; check every diff byte and per-tick action (production 0xFA +3W full-screen; lab A 0W / B 2W / C 3W / D 4W).
    static const uint8_t follow_codes[]={0xff,0xfc,0xfa,0xf8};
    for(int r=0;r<H;r++)for(int c=0;c<W;c++){
        int x=orientation==PN_ORIENT_PORTRAIT?H-1-r:orientation==PN_ORIENT_LANDSCAPE_R?c:W-1-c;
        int zone=(x*4/(orientation==PN_ORIENT_PORTRAIT?H:W)+rotation)%4;
        int old=c%16,to=c/16%16;
        bool push=to==15 && old<=2 && (body_follow_mode || zone>0);
        uint8_t want_code=body_follow_mode?0xfa:follow_codes[zone];
        assert(data[r*W+c]==(du?(push?want_code:to*17):c%256));
    }
    _Alignas(16) uint32_t lut[256];
    _Alignas(16) uint8_t out[W/4];
    if(du || seq->phases==gl->phases){
        for(int tick=0;tick<seq->phases;tick++){
            build((uint8_t *)lut,seq,tick);
            for(int r=0;r<H;r++)if(r%(H/4)==0 || r%(H/4)==H/4-1){
                lookup((const uint32_t *)(data+r*W),out,(uint8_t *)lut,W);
                for(int c=0;c<W;c++){
                    int d=data[r*W+c],to=d>>4,from=d&15;
                    int want=du?(d==0xfc?(tick<2?2:0):d==0xfa?(tick<3?2:0):d==0xf8?(tick<4?2:0):0):from==to?0:e0470_phase_action(gl,tick,to,from);
                    assert(((out[c/4]>>(2*(c%4)))&3)==want);
                }
            }
        }
    }
    return fail_mode==(mode&63)?EPD_DRAW_EMPTY_LINE_QUEUE:EPD_DRAW_SUCCESS;
}
static void test_lab_follow(pn_device_ripple_memory_t *memory,uint8_t *diff){
    // 验证两个写入深度和黑芯首擦基线。/ Verify both writing depths and the black-core erase baseline.
    assert(pn_device_wave_full_init(&E0470_FULL_WAVEFORM,E0470_TRIM_HOLD,NULL));
    const EpdWaveformPhases *short_gl=e0470_waveform_phases(pn_device_wave_aligned(),5);
    const EpdWaveformPhases *long_gl=e0470_waveform_phases(pn_device_wave_full_aligned(),5);
    assert(short_gl && short_gl->phases==37 && long_gl && long_gl->phases==48);
    int white=0,black37=0,black48=0;
    for(int t=0;t<37;t++){
        white+=e0470_phase_action(short_gl,t,15,0)==2;
        black37+=e0470_phase_action(short_gl,t,0,15)==1;
    }
    for(int t=0;t<48;t++)black48+=e0470_phase_action(long_gl,t,0,15)==1;
    assert(white==18 && black37==13 && black48==18);
    const size_t size=W*H/2;
    uint8_t *goal=malloc(size),*front=malloc(size),*back=malloc(size),cols[W/2];
    bool rows[H];
    assert(goal && front && back);
    EpdiyHighlevelState hl={front,back,diff,cols,rows,NULL};
    for(int c=0;c<W;c+=2)goal[c/2]=(uint8_t)((c/16%16)*17);
    for(int r=1;r<H;r++)memcpy(goal+r*W/2,goal,W/2);
    epd_set_leading_skip(false);
    for(int round=0;round<PN_ORIENT_COUNT*4+2;round++){
        orientation=round/4%PN_ORIENT_COUNT;rotation=round%4;
        fail_mode=round<PN_ORIENT_COUNT*4?0:rotation?MODE_DU:MODE_GL16;
        memcpy(front,goal,size);
        for(int i=0;i<W*H;i+=2)back[i/2]=(uint8_t)(i%16+(i%16+1)*16);
        pn_device_ripple_ghost_clear();
        assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
        pn_device_ripple_lab_columns((pn_orientation_t)orientation,rotation,false,false,true);
        assert(!pn_device_ripple_lab_follow_begin());
        enum EpdDrawError result=epd_hl_update_screen_full(&hl,MODE_GL16,25);
        assert(!memcmp(back,goal,size));
        if(result==EPD_DRAW_SUCCESS){
            assert(pn_device_ripple_follow_needed());
            assert(pn_device_ripple_lab_follow_begin() && !pn_device_ripple_lab_follow_begin());
            hl.waveform=&E0470_FOLLOW_WAVEFORM;
            result=epd_hl_update_screen_full(&hl,MODE_DU,25);
            assert(!memcmp(back,goal,size) && !memcmp(front,goal,size));
        }
        assert(pn_device_ripple_end()==(fail_mode!=MODE_GL16));
        pn_device_ripple_finish(result==EPD_DRAW_SUCCESS,false);
        assert(pn_device_ripple_ghost_selective()==!fail_mode && !pn_device_ripple_lab_follow_begin());
        if(fail_mode)pn_device_ripple_ghost_clear();
        // 同轮下一步不能再吃到当页掩码。/ A subsequent scan must not replay this mask.
        memset(diff,0xff,W*H);
        assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
        pn_device_ripple_lab_columns(PN_ORIENT_PORTRAIT,0,true,false,false);
        pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup) && pn_device_ripple_end());
        for(int i=0;i<W*H;i++)assert(diff[i]==0xff);
    }
    // 产品正文深墨首翻：直接/高清48/水波纹/扫描均全屏执行 0xFA(+3W)，且不遗留至下页；无 0..2->15 时自动跳过二次扫描。
    // Production post-deep-write follow: direct/crisp48/ripple/scan all apply 0xFA(+3W) full-screen without carryover; skip Pass 2 when no 0..2->15 pixels exist.
    body_follow_mode=true;
    for(int mode_case=0;mode_case<6;mode_case++){
        unsigned motion=mode_case==2?1u:mode_case==3?2u:0u;
        bool flat=motion==0u;
        expected_gl_wave=mode_case==1?pn_device_wave_full_aligned():pn_device_wave_aligned();
        fail_mode=mode_case==4?MODE_GL16:mode_case==5?MODE_DU:0;
        orientation=PN_ORIENT_PORTRAIT;rotation=0;
        memcpy(front,goal,size);
        for(int i=0;i<W*H;i+=2)back[i/2]=(uint8_t)(i%16+(i%16+1)*16);
        pn_device_ripple_ghost_clear();
        assert(pn_device_ripple_begin_motion(motion,memory,expected_gl_wave,5,false,flat,true,diff,&hl.waveform));
        pn_device_ripple_body_push(mode_case%3);
        pn_device_ripple_body_follow();
        assert(!pn_device_ripple_follow_needed() && !pn_device_ripple_follow_begin());
        enum EpdDrawError result=epd_hl_update_screen_full(&hl,MODE_GL16,25);
        assert(!memcmp(back,goal,size));
        if(result==EPD_DRAW_SUCCESS){
            assert(pn_device_ripple_follow_needed());
            assert(pn_device_ripple_follow_begin() && !pn_device_ripple_follow_begin());
            hl.waveform=&E0470_FOLLOW_WAVEFORM;
            result=epd_hl_update_screen_full(&hl,MODE_DU,25);
            assert(!memcmp(back,goal,size) && !memcmp(front,goal,size));
        }
        assert(pn_device_ripple_end()==(fail_mode!=MODE_GL16));
        pn_device_ripple_finish(result==EPD_DRAW_SUCCESS,false);
        assert(pn_device_ripple_ghost_selective()==!fail_mode);
        if(fail_mode)pn_device_ripple_ghost_clear();
        // 下一普通正文翻页不得重复追加 0xF0(+18W)。/ Next normal prose turn must not double-push 0xF0(+18W).
        memset(diff,0xff,W*H);
        assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
        pn_device_ripple_body_push(1);
        pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup) && pn_device_ripple_end());
        for(int i=0;i<W*H;i++)assert(diff[i]==0xff);
    }
    // 仅有中灰(3..14 -> 15)或空白页：跳过二次 DU 扫描，事务仍正常结束。/ Only mid-grays (3..14 -> 15) or blank: skip Pass 2 and end cleanly.
    pn_device_ripple_ghost_clear();
    memset(diff,0xff,W*H);
    for(int g=3;g<15;g++)diff[g]=(uint8_t)(0xf0|g);
    assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
    pn_device_ripple_body_push(0);
    pn_device_ripple_body_follow();
    {
        pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup));
        assert(!pn_device_ripple_follow_needed() && !pn_device_ripple_follow_begin());
        assert(pn_device_ripple_end());
    }
    // Pass 2 遇到意外非对角差分：保持该像素并拒绝本轮。/ Unexpected non-diagonal diff in Pass 2 holds the pixel and rejects the round.
    pn_device_ripple_ghost_clear();
    memset(diff,0xff,W*H);diff[0]=0xf0;
    assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
    pn_device_ripple_body_push(0);
    pn_device_ripple_body_follow();
    {
        pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup) && pn_device_ripple_follow_begin());
        memset(diff,0xff,W*H);diff[1]=0x52;
        build=reference_build;lookup=reference_lookup;
        assert(pn_device_ripple_select(0x101,&build,&lookup) && diff[0]==0xfa && diff[1]==0x55);
        assert(!pn_device_ripple_end());
    }
    // 正文快速直接当页轻补白：只读借用前 4 相(3W+1H)，单遍填写脏行差分，空白行跳过写入，原厂表逐字节不变。
    // Fast direct body follow: borrow 4 phases (3W+1H) read-only, single-pass dirty-row fill, skip blank rows, leave factory LUT untouched.
    {
        const EpdWaveformPhases *vendor_follow=e0470_waveform_phases(&E0470_FOLLOW_WAVEFORM,1);
        assert(vendor_follow && vendor_follow->phases==E0470_FOLLOW_FRAMES);
        uint8_t vendor_copy[E0470_FOLLOW_FRAMES*64];
        memcpy(vendor_copy,vendor_follow->luts,sizeof vendor_copy);
        // 仅在若干行制造深黑转白(0..2->15)，其余行仅含中灰或空白以核对脏行跳过。
        // Populate only selected rows with deep-black erasures (0..2->15) to verify blank-row skipping.
        for(int mode_case=0;mode_case<4;mode_case++){
            unsigned motion=mode_case==2?1u:mode_case==3?2u:0u;
            bool flat=motion==0u;
            const EpdWaveform *gl_src=mode_case==1?pn_device_wave_full_aligned():pn_device_wave_aligned();
            memset(diff,0xff,W*H);
            for(int r=0;r<H;r++){
                if(r%19==3){
                    for(int c=0;c<W;c+=17)diff[(size_t)r*W+c]=(uint8_t)(0xf0|(c%3));
                }else if(r%19==7){
                    for(int c=0;c<W;c+=11)diff[(size_t)r*W+c]=(uint8_t)(0xf0|(3+(c%12)));
                }
            }
            pn_device_ripple_ghost_clear();
            assert(pn_device_ripple_begin_motion(motion,memory,gl_src,5,false,flat,true,diff,&hl.waveform));
            pn_device_ripple_body_push(mode_case%3);
            pn_device_ripple_body_follow();
            pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
            assert(pn_device_ripple_select(0x105,&build,&lookup));
            assert(pn_device_ripple_follow_needed());
            // 预设哨兵字节核对空白行确实跳过写入。/ Seed sentinel bytes to verify blank rows are not written.
            memset(diff,0x5a,W*H);
            memset(rows,1,sizeof rows);
            memset(cols,0,sizeof cols);
            const EpdWaveform *fwave=NULL;
            // 错误差分指针或未对齐指针被拒绝且不消费事务。/ Reject wrong or misaligned diff buffer without consuming the transaction.
            assert(!pn_device_ripple_follow_prepare(&E0470_FOLLOW_WAVEFORM,diff+16,rows,cols,&fwave));
            assert(pn_device_ripple_follow_prepare(&E0470_FOLLOW_WAVEFORM,diff,rows,cols,&fwave) && fwave);
            assert(!pn_device_ripple_follow_prepare(&E0470_FOLLOW_WAVEFORM,diff,rows,cols,&fwave));
            const EpdWaveformPhases *fp=e0470_waveform_phases(fwave,1);
            assert(fp && fp->phases==(int)PN_DEVICE_FOLLOW_BODY_PHASES && fp->luts==vendor_follow->luts && !fp->phase_times);
            for(int c=0;c<W/2;c++)assert(cols[c]==0xff);
            for(int r=0;r<H;r++){
                bool want_row=(r%19==3);
                assert(rows[r]==want_row);
                if(!want_row){
                    assert(diff[(size_t)r*W]==0x5a && diff[(size_t)r*W+W-1]==0x5a);
                }else{
                    for(int c=0;c<W;c++)assert(diff[(size_t)r*W+c]==(c%17==0?0xfa:0xff));
                }
            }
            // 通过 select 选表不应触发 follow_prepare，直接返回 pn_device_pack_line。
            // Selection must skip follow_prepare when already direct-filled and bind pn_device_pack_line.
            build=reference_build;lookup=reference_lookup;
            assert(pn_device_ripple_select(0x101,&build,&lookup) && build==reference_build && lookup==pn_device_pack_line);
            _Alignas(16) uint32_t lut[256];
            _Alignas(16) uint8_t packed[W/4];
            for(int tick=0;tick<fp->phases;tick++){
                build((uint8_t *)lut,fp,tick);
                lookup((const uint32_t *)(diff+3*W),packed,(uint8_t *)lut,W);
                for(int c=0;c<W;c++){
                    int want=(c%17==0 && tick<3)?2:0;
                    assert(((packed[c/4]>>(2*(c&3)))&3)==want);
                }
            }
            assert(pn_device_ripple_end());
            // 下一普通页不重放当页掩码。/ Subsequent normal turn never replays this mask.
            memset(diff,0xff,W*H);
            assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
            pn_device_ripple_body_push(1);
            build=reference_build;lookup=reference_lookup;
            assert(pn_device_ripple_select(0x105,&build,&lookup) && pn_device_ripple_end());
            for(int i=0;i<W*H;i++)assert(diff[i]==0xff);
        }
        // 篡改的源表（相 3 非零）和实验室模式均被 follow_prepare 拒绝。
        // Tampered source LUT (non-zero phase 3) and lab mode are both rejected by follow_prepare.
        uint8_t bad_luts[E0470_FOLLOW_FRAMES*64];
        memcpy(bad_luts,vendor_copy,sizeof bad_luts);
        bad_luts[3*64+15*4+10/4]|=(uint8_t)(2u<<(6-2*(10%4)));
        EpdWaveformPhases bad_p={.phases=E0470_FOLLOW_FRAMES,.luts=bad_luts,.phase_times=NULL};
        const EpdWaveformPhases *bad_r[]={&bad_p};
        EpdWaveformMode bad_m={.type=1,.temp_ranges=1,.range_data=bad_r};
        const EpdWaveformMode *bad_ms[]={&bad_m};
        EpdWaveform bad_w={.num_modes=1,.num_temp_ranges=1,.mode_data=bad_ms,.temp_intervals=E0470_FOLLOW_WAVEFORM.temp_intervals};
        pn_device_ripple_ghost_clear();
        memset(diff,0xff,W*H);diff[0]=0xf0;
        assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
        pn_device_ripple_body_push(0);pn_device_ripple_body_follow();
        pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
        const EpdWaveform *fwave=NULL;
        assert(pn_device_ripple_select(0x105,&build,&lookup));
        assert(!pn_device_ripple_follow_prepare(&bad_w,diff,rows,cols,&fwave) && !fwave);
        assert(!pn_device_ripple_end());
        pn_device_ripple_ghost_clear();
        memset(diff,0xff,W*H);diff[0]=0xf0;
        assert(pn_device_ripple_begin_ex(memory,pn_device_wave_aligned(),5,false,true,true,diff,&hl.waveform));
        pn_device_ripple_lab_columns(PN_ORIENT_PORTRAIT,0,false,false,true);
        build=reference_build;lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup));
        assert(!pn_device_ripple_follow_prepare(&E0470_FOLLOW_WAVEFORM,diff,rows,cols,&fwave));
        assert(!pn_device_ripple_end());
        assert(!memcmp(vendor_follow->luts,vendor_copy,sizeof vendor_copy));
    }
    body_follow_mode=false;
    expected_gl_wave=NULL;
    fail_mode=0;
    epd_set_leading_skip(true);
    free(goal);free(front);free(back);
}
int main(void){
    test_row_tables();
    e0470_waveform_init();
    const EpdWaveformPhases *full=e0470_waveform_phases(&E0470_FULL_WAVEFORM,2);
    assert(full && full->phases==48);
    check_scan_rows(PN_ORIENT_PORTRAIT,full);
    check_scan_rows(PN_ORIENT_LANDSCAPE_R,full);
    check_scan_rows(PN_ORIENT_LANDSCAPE_L,full);
    assert(vector_calls==3*H);
    original_lookups=0;
    const EpdWaveformPhases *gc=e0470_waveform_phases(&E0470_WAVEFORM,2);assert(gc && !gc->phase_times);
    uint8_t *difference=aligned_alloc(16,(size_t)W*H),*out=malloc(W/4+2),*lut=malloc(1024);
    pn_device_ripple_memory_t memory={.table_capacity=15,.tables=aligned_alloc(16,PN_SWEEP_BANDS*1024),.rows={malloc(sizeof(pn_ripple_row_t)*H),malloc(sizeof(pn_ripple_row_t)*H)}};
    assert(difference && out && lut && memory.tables && memory.rows[0] && memory.rows[1]);
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)difference[(size_t)y*W+x]=(uint8_t)(x*7+y*17+(x>>5));
    const EpdWaveform *wave=NULL;
    // 未准备时选表透明。/ Selection is transparent while unarmed.
    pn_ripple_build_fn build=reference_build;pn_ripple_lookup_fn lookup=reference_lookup;
    assert(!pn_device_ripple_select(0x100|2,&build,&lookup) && build==reference_build && lookup==reference_lookup && !pn_device_ripple_end());
    assert(!pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,false,difference+4,&wave));
    // 仅分配真实可用容量，ASan 检查越界 / Allocate exact capacities under ASan
    for(fail_count=0;fail_count<=3;fail_count++){
        pn_device_ripple_memory_t m={.rows={memory.rows[0],NULL}};
        unsigned motion=2;bool flat=false;attempts=0;
        assert(pn_device_ripple_allocate(&m,&motion,&flat,false,try_tables)==(fail_count<3));
        assert(m.table_capacity==(fail_count==0?15:fail_count==1?8:fail_count==2?1:0));
        if(!m.tables)continue;
        assert(motion==2-fail_count && flat==(fail_count==2));
        if(fail_count)assert(!pn_device_ripple_begin_motion(2,&m,&E0470_WAVEFORM,2,false,false,false,difference,&wave));
        if(flat)assert(!pn_device_ripple_begin(&m,&E0470_WAVEFORM,2,false,difference,&wave));
        assert(pn_device_ripple_begin_motion(motion,&m,&E0470_WAVEFORM,2,false,flat,false,difference,&wave));
        build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x102,&build,&lookup));
        build(lut,e0470_waveform_phases(wave,2),0);
        assert(pn_device_ripple_end());free(m.tables);
    }
    {
        pn_device_ripple_memory_t m={0};
        unsigned motion=2;bool flat=false;attempts=2;fail_count=2;
        assert(pn_device_ripple_allocate(&m,&motion,&flat,true,try_tables));
        assert(attempts==3 && m.table_capacity==1 && flat && motion==0);
        free(m.tables);
    }
    // 同址载体交替，旧 FF/F0 的缓存跳过 FE 黑相 / A stale FF/F0 presence skips FE black phases
    pn_device_wave_info_t info;
    assert(pn_device_wave_init(&E0470_WAVEFORM,E0470_TRIM_HOLD,&info));
    test_lab_follow(&memory,difference);
    for(int cycle=0;cycle<2;cycle++){
        pn_device_ripple_ghost_clear();
        memset(difference,0xff,W*H);difference[0]=0xf6;
        assert(pn_device_ripple_begin_ex(&memory,pn_device_wave_aligned(),5,false,true,true,difference,&wave));
        pn_device_ripple_body_push(0);build=reference_build;lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup) && difference[0]==0xf6);
        assert(pn_device_ripple_end());
        if(cycle)pn_device_ripple_finish(true,true);
        memset(difference,0xff,W*H);
        assert(pn_device_ripple_begin_ex(&memory,pn_device_wave_aligned(),5,false,true,true,difference,&wave));
        pn_device_ripple_body_push(0);build=reference_build;lookup=reference_lookup;
        assert(pn_device_ripple_select(0x105,&build,&lookup) && difference[0]==(cycle?0xff:0xf0));
        assert(pn_device_ripple_end());
        difference[0]=0xff;difference[1]=0xf0;
        assert(pn_device_ripple_begin_ex(&memory,&E0470_FULL_WAVEFORM,2,false,true,false,difference,&wave));
        const EpdWaveformPhases *seq=e0470_waveform_phases(wave,2);
        uint32_t to=0xffffffffu,from=0xffffff0fu;
        memset(s_present,0,sizeof s_present);mark_present_line((uint8_t *)&to,(uint8_t *)&from,8);
        s_present_for=difference;s_first_active_phases=NULL;
        build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x102,&build,&lookup));
        assert(difference[0]==(cycle?0xff:0xfe));
        EpdRect area={W,H};
        assert(leading_skip_frames(seq,difference,area)==28);
        epd_leading_skip_discard();
        assert(leading_skip_frames(seq,difference,area)==(cycle?28:17));
        epd_set_leading_skip(false);
        int first=s_leading_skip_enabled?leading_skip_frames(seq,difference,area):0;
        int blacks=0;
        for(int tick=first;tick<seq->phases;tick++){
            build(lut,seq,tick);lookup((const uint32_t *)difference,out,lut,W);
            blacks+=(out[0]&3)==1;
        }
        assert(first==0 && blacks==(cycle?0:11) && pn_device_ripple_end());
        epd_set_leading_skip(true);
    }
    for(int tick_on=0;tick_on<2;tick_on++){
        memset(difference,0xff,W*H);
        for(unsigned i=0;i<256;i++)difference[i]=i;
        assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,false,difference,&wave));
        pn_device_ripple_lab_columns(PN_ORIENT_PORTRAIT,0,false,tick_on,false);
        build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x105,&build,&lookup));
        for(int t=0;t<37;t++){
            build(lut,e0470_waveform_phases(wave,5),t);lookup((const uint32_t *)difference,out,lut,W);
            for(unsigned i=0;i<256;i++){
                unsigned value=(out[i/4]>>(2*(i%4)))&3;
                if(i%17==0)assert(value==(unsigned)(tick_on && i==255 && t==33?2:0));
                else assert(value==(unsigned)e0470_phase_action(e0470_waveform_phases(&E0470_WAVEFORM,5),t,i>>4,i&15));
            }
        }
        assert(pn_device_ripple_end());
    }
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)difference[(size_t)y*W+x]=(uint8_t)(x*7+y*17+(x>>5));
    // 检查各方向的相位起点、保持及末拍。/ Check phase offsets, holds and final ticks in each orientation.
    for(int o=0;o<PN_ORIENT_COUNT;o++)for(int rev=0;rev<2;rev++)for(int m=1;m<=2;m++){
        pn_ui_set_orientation((pn_orientation_t)o);
        pn_device_ripple_ghost_forget();
        assert(pn_device_ripple_begin_motion(m,&memory,&E0470_WAVEFORM,2,rev,false,false,difference,&wave));
        const EpdWaveformPhases *seq=e0470_waveform_phases(wave,2);
        assert(seq && seq->phases==gc->phases+(m==1?21:28));
        build=reference_build;lookup=reference_lookup;
        assert(pn_device_ripple_select(0x102,&build,&lookup));
        for(int t=0;t<seq->phases;t++){
            build(lut,seq,t);
            for(int r=0;r<H;r+=113){
                lookup((const uint32_t *)(difference+r*W),out,lut,W);
                const pn_ripple_row_t *runs=&memory.rows[rev][r];
                assert(runs->count && runs->count<=PN_RIPPLE_SEGMENTS && runs->end[runs->count-1]==W);
                unsigned j=0;
                for(int c=0;c<W;c++){
                    if(c>=runs->end[j])j++;
                    int x=o==0?H-1-r:o==1?c:W-1-c;
                    int w=o==0?H:W;
                    if(m==2)assert(runs->band[j]==(rev?x:w-1-x)*1024/w*15/1024);
                    int phase=t-runs->band[j]*(m==2?2:3);
                    unsigned d=difference[r*W+c];
                    int expected=phase>=0 && phase<gc->phases?e0470_phase_action(gc,phase,d>>4,d&15):0;
                    assert(((out[c/4]>>((c&3)*2))&3)==expected);
                }
            }
        }
        assert(pn_device_ripple_end());
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    build=reference_build;lookup=reference_lookup;
    unsigned checked=0,max_runs=0;
    for(int reverse=0;reverse<2;reverse++){
        pn_device_ripple_ghost_forget(); // 账本不完整：整页清理 / Incomplete ledger: full-page clean
        assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,reverse,difference,&wave) && wave);
        assert(!pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,reverse,difference,&wave)); // 不可重入 / Not reentrant
        const EpdWaveformPhases *carrier=e0470_waveform_phases(wave,2);int ticks=gc->phases+7*PN_DEVICE_RIPPLE_STEP;
        assert(carrier && carrier->phases==ticks && pn_device_ripple_ticks()==ticks && !carrier->phase_times);
        // 载体前P相是原表逐字节副本，余下全保持，前导跳过不会越界或误判。/ The carrier's first P phases copy the original byte for byte and the rest hold, so leading skip stays in bounds and correct.
        assert(!memcmp(carrier->luts,gc->luts,(size_t)gc->phases*64u));
        for(int f=gc->phases;f<ticks;f++)for(int i=0;i<64;i++)assert(!carrier->luts[f*64+i]);
        build=reference_build;lookup=reference_lookup;
        pn_ripple_build_fn gl_build=reference_build;pn_ripple_lookup_fn gl_lookup=reference_lookup;
        assert(!pn_device_ripple_select(0x100|5,&gl_build,&gl_lookup) && gl_build==reference_build); // GL16不接管 / GL16 untouched
        assert(pn_device_ripple_select(0x100|2,&build,&lookup) && build!=reference_build && lookup!=reference_lookup);
        for(int r=0;r<H;r++)if(memory.rows[reverse][r].count>max_runs)max_runs=memory.rows[reverse][r].count;
        for(int tick=0;tick<ticks;tick+=reverse?3:1){
            build(lut,carrier,tick);original_lookups=0;
            for(unsigned i=0;i<H;i++){
                unsigned row=(i*137u)%H; // 置换行序，禁止按调用次数推行号 / Permuted rows; never infer the row from call counts
                out[0]=out[W/4+1]=0xa5;lookup((const uint32_t *)(difference+(size_t)row*W),out+1,lut,W);assert(out[0]==0xa5 && out[W/4+1]==0xa5);
                for(int c=0;c<W;c++){
                    uint8_t d=difference[(size_t)row*W+c];int phase=tick-(int)oracle_band(reverse,(int)row,c)*PN_DEVICE_RIPPLE_STEP;
                    int expected=phase>=0 && phase<gc->phases?e0470_phase_action(gc,phase,d>>4,d&15):0;
                    assert(((out[1+c/4]>>((c&3)*2))&3)==expected);checked++;
                }
            }
            assert(original_lookups>0); // 长段确实复用原查表 / Long runs really reuse the original lookup
        }
        assert(pn_device_ripple_end());
    }
    assert(max_runs>3 && max_runs<=PN_RIPPLE_SEGMENTS);
    // 错误行指针：输出保持并使本次失败，不越界写。/ Bad row pointers: hold output and fail this job without writing out of bounds.
    assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,false,difference,&wave));build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|2,&build,&lookup));
    build(lut,e0470_waveform_phases(wave,2),10);memset(out,0x5a,W/4+2);
    lookup((const uint32_t *)(difference+4),out+1,lut,W);assert(out[0]==0x5a && out[W/4+1]==0x5a);for(int i=1;i<=W/4;i++)assert(!out[i]);
    assert(!pn_device_ripple_end());
    // 未选表（例如驱动走了别的模式）不得算成功。/ No selection (e.g. the driver took another mode) is never success.
    assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,true,difference,&wave) && !pn_device_ripple_end());
    // 柔和GL16波纹：同色迁移(to==from)不驱动，其余逐像素等于原GL16相位；载体中同色项清零。
    // Gentle GL16 ripple: same-color transitions (to==from) are never driven, others equal the original GL16 phase per pixel; the carrier zeroes same-color entries.
    {const EpdWaveformPhases *gl=e0470_waveform_phases(&E0470_WAVEFORM,5);assert(gl);
     assert(!pn_device_ripple_begin(&memory,&E0470_WAVEFORM,3,false,difference,&wave));
     assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,5,false,difference,&wave));
     const EpdWaveformPhases *carrier=e0470_waveform_phases(wave,5);assert(carrier && carrier->phases==gl->phases+7);
     for(int f=0;f<gl->phases;f++)for(int v=0;v<16;v++)assert(!e0470_phase_action(carrier,f,v,v));
     build=reference_build;lookup=reference_lookup;assert(!pn_device_ripple_select(0x100|2,&build,&lookup));assert(pn_device_ripple_select(0x100|5,&build,&lookup));
     for(int tick=0;tick<carrier->phases;tick+=2){build(lut,carrier,tick);
      for(unsigned row=0;row<H;row+=7){lookup((const uint32_t *)(difference+(size_t)row*W),out+1,lut,W);
       for(int c=0;c<W;c++){uint8_t d=difference[(size_t)row*W+c];int phase=tick-(int)oracle_band(false,(int)row,c);
        int expected=(d>>4)==(d&15)?0:phase>=0 && phase<gl->phases?e0470_phase_action(gl,phase,d>>4,d&15):0;
        assert(((out[1+c/4]>>((c&3)*2))&3)==expected);checked++;}}}
     assert(pn_device_ripple_end());}
    // 选择性清残影：柔和波纹记下变化像素；随后的GC16波纹账上同色像素改为from差一级并完整清理，账外同色像素保持；成功后清账。
    // Selective cleaning: a gentle ripple records changed pixels; the following GC16 ripple turns ledger same-color pixels into a one-level-off transition and cleans them fully, holds off-ledger same-color pixels, and empties the ledger on success.
    {const EpdWaveformPhases *gl=e0470_waveform_phases(&E0470_WAVEFORM,5);uint8_t *second=aligned_alloc(16,(size_t)W*H);assert(second);
     pn_device_ripple_ghost_clear();assert(pn_device_ripple_ghost_selective());
     for(size_t i=0;i<(size_t)W*H;i++){unsigned v=(unsigned)(i%13u);difference[i]=(uint8_t)(i%5u==0?(v<<4)|((v+3u)&15u):(v<<4)|v);}
     assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,5,false,difference,&wave));build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|5,&build,&lookup));assert(pn_device_ripple_end());
     for(size_t i=0;i<(size_t)W*H;i++){unsigned v=(unsigned)((i/7u)%16u);second[i]=(uint8_t)(i%11u==0?(v<<4)|((v+1u)&15u):(v<<4)|v);}
     uint8_t *copy=malloc((size_t)W*H);assert(copy);memcpy(copy,second,(size_t)W*H);
     assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,false,second,&wave));const EpdWaveformPhases *carrier=e0470_waveform_phases(wave,2);
     for(int f=0;f<gc->phases;f++)for(int v=0;v<16;v++)assert(!e0470_phase_action(carrier,f,v,v));
     build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|2,&build,&lookup));
     size_t held=0,cleaned=0;
     for(size_t i=0;i<(size_t)W*H;i++){bool ledger=i%5u==0,same=(copy[i]>>4)==(copy[i]&15);
      assert(second[i]==(same && ledger?(uint8_t)(copy[i]^1u):copy[i]));if(same){if(ledger)cleaned++;else held++;}}
     assert(held && cleaned);
     for(int tick=0;tick<carrier->phases;tick+=5){build(lut,carrier,tick);
      for(unsigned row=0;row<H;row+=13){lookup((const uint32_t *)(second+(size_t)row*W),out+1,lut,W);
       for(int c=0;c<W;c++){uint8_t d=second[(size_t)row*W+c];int phase=tick-(int)oracle_band(false,(int)row,c);
        int expected=(d>>4)==(d&15)?0:phase>=0 && phase<gc->phases?e0470_phase_action(gc,phase,d>>4,d&15):0;
        assert(((out[1+c/4]>>((c&3)*2))&3)==expected);checked++;}}}
     assert(pn_device_ripple_end() && pn_device_ripple_ghost_selective());
     // 清账后再清理：同色像素全部保持；forget后退回整页（载体为原表副本）。/ After emptying, another clean holds every same-color pixel; after forget it reverts to a full page (verbatim carrier).
     memcpy(second,copy,(size_t)W*H);assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,false,second,&wave));build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|2,&build,&lookup));
     assert(!memcmp(second,copy,(size_t)W*H) && pn_device_ripple_end());
     pn_device_ripple_ghost_forget();assert(!pn_device_ripple_ghost_selective());
     assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,false,second,&wave));assert(!memcmp(e0470_waveform_phases(wave,2)->luts,gc->luts,(size_t)gc->phases*64u));
     build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|2,&build,&lookup) && !memcmp(second,copy,(size_t)W*H) && pn_device_ripple_end());
     // 失败的清理不信任账本。/ A failed clean distrusts the ledger.
     pn_device_ripple_ghost_clear();assert(pn_device_ripple_begin(&memory,&E0470_WAVEFORM,2,false,second,&wave) && !pn_device_ripple_end() && !pn_device_ripple_ghost_selective());
     (void)gl;free(copy);free(second);}
    // 白推必须显式选策略，补白不抹除清理风险 / Explicit push policy, independent cleanup risk
    {const EpdWaveformPhases *gl=e0470_waveform_phases(&E0470_WAVEFORM,5);size_t fb=(size_t)W*H/2;uint8_t *front=calloc(fb,1),*back=calloc(fb,1),*diff=aligned_alloc(16,(size_t)W*H);assert(front && back && diff);
     for(int f=0;f<gl->phases;f++)assert(e0470_phase_action(gl,f,15,0)!=1); // 0->15只有白相或保持 / 0->15 has only white or hold phases
     pn_device_ripple_ghost_forget();pn_device_ripple_ghost_note(front,back);
     assert(!pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,false,true,diff,&wave)); // 账本不完整不白推 / No white push without a complete ledger
     pn_device_ripple_ghost_clear();assert(!pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,2,false,false,true,diff,&wave)); // 白推只用GL16 / White push is GL16 only
     // 像素p=行*W+列；4bpp帧字节p/2，偶数像素在低半字节。/ Pixel p = row*W + column; 4bpp frame byte p/2 with even pixels in the low nibble.
     const size_t marked[]={0,1,7,W+5,(size_t)(H-1)*W+W-1};for(size_t i=0;i<5;i++){size_t q=marked[i];front[q/2]^=(uint8_t)((q&1u)?0x30:0x03);}
     pn_device_ripple_ghost_note(front,back);
     for(size_t i=0;i<(size_t)W*H;i++){diff[i]=0xFF;}diff[1]=0x0F; // 像素1本次变化(0->15之外的方向) / Pixel 1 changes this turn
     assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,false,true,diff,&wave));build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|5,&build,&lookup));
     assert(diff[0]==0xff && diff[1]==0x0f && pn_device_ripple_end());
     pn_device_ripple_ghost_clear();
     memset(diff,0xf6,W*H);
     assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,true,diff,&wave));
     pn_device_ripple_body_push(1);build=reference_build;lookup=reference_lookup;
     assert(pn_device_ripple_select(0x105,&build,&lookup) && pn_device_ripple_end());
     memset(front,0xff,fb);memset(back,0xff,fb);front[0]=0;
     pn_device_ripple_note_area(front,back,1,0,1,1);
     memset(diff,0xff,W*H);
     assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,true,diff,&wave));
     pn_device_ripple_body_push(1);build=reference_build;lookup=reference_lookup;
     assert(pn_device_ripple_select(0x105,&build,&lookup) && diff[0]==0xf0 && diff[1]==0xff && pn_device_ripple_end());
     pn_device_ripple_finish(false,false);
     assert(!pn_device_ripple_ghost_selective());
     // 正文保留原灰阶，下一页仅补一次。/ Preserve the gray transition and follow up just once.
     for(int flat=0;flat<=1;flat++){
         pn_device_ripple_ghost_clear();
         for(int pass=0;pass<3;pass++){
             memset(diff,pass?0xff:0xf6,W*H);
             if(pass==1)diff[0]=0x0f;
             assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,flat,true,diff,&wave));
             pn_device_ripple_body_push(0);
             build=reference_build;lookup=reference_lookup;
             assert(pn_device_ripple_select(0x105,&build,&lookup));
             for(int r=0;r<H;r++)for(int c=0;c<W;c++){
                 bool skip=(r%4==1 && c%4==2) || (r%4==3 && c%4==0);
                 assert(diff[r*W+c]==(pass==0?0xf6:pass==2?0xff:r*W+c==0?0x0f:skip?0xff:0xf0));
             }
             assert(pn_device_ripple_end());
         }
     }
     // 核对正文全白和自适应覆盖率。/ Verify full and adaptive body coverage.
     for(int policy=0;policy<=2;policy++)for(int from=1;from<=14;from++){
         pn_device_ripple_ghost_clear();
         memset(diff,0xf0+from,W*H);
         assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,true,diff,&wave));
         pn_device_ripple_body_push(policy);
         build=reference_build;lookup=reference_lookup;
         assert(pn_device_ripple_select(0x105,&build,&lookup));
         for(int i=0;i<W*H;i++)assert(diff[i]==0xf0+from);
         assert(pn_device_ripple_end());
         memset(diff,0xff,W*H);
         assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,true,diff,&wave));
         pn_device_ripple_body_push(policy);
         build=reference_build;lookup=reference_lookup;
         assert(pn_device_ripple_select(0x105,&build,&lookup));
         int count=0;
         for(int r=0;r<8;r++)for(int c=0;c<8;c++)count+=diff[r*W+c]==0xf0;
         assert(count==(policy==0?56:policy==1?64:from<=3?40:from<=7?48:56));
         assert(pn_device_ripple_end());
     }
     // 三种方向、四种顺序与三种墨量；候选只用一次，不能覆盖新字。/ Test rotations, order and ink density. Never replay a push or overwrite fresh ink.
     for(int o=0;o<PN_ORIENT_COUNT;o++)for(int rev=0;rev<4;rev++)for(int from=0;from<=12;from+=6){
         pn_device_ripple_ghost_clear();
         for(int pass=0;pass<3;pass++){
             memset(diff,pass?0xff:0xf0+from,W*H);
             if(pass==1)diff[123]=0x0f;
             assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,true,diff,&wave));
             pn_device_ripple_lab_columns((pn_orientation_t)o,rev,from==12,false,false);
             build=reference_build;lookup=reference_lookup;
             assert(pn_device_ripple_select(0x100|5,&build,&lookup));
             for(int r=0;r<H;r++)for(int c=0;c<W;c++){
                 int x=o==PN_ORIENT_PORTRAIT?H-1-r:o==PN_ORIENT_LANDSCAPE_R?c:W-1-c;
                 int level=x*4/(o==PN_ORIENT_PORTRAIT?H:W);
                 level=(level+rev)%4;
                 static const unsigned rank[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
                 bool chosen=from==12 || rank[r%4][c%4]<14;
                 unsigned expected=pass==0?(chosen && !(level&1)?0xf0:0xf0+from):pass==2?0xff:r*W+c==123?0x0f:chosen && level<2?0xf0:0xff;
                 assert(diff[r*W+c]==expected);
             }
             assert(pn_device_ripple_end());
         }
     }
     pn_device_ripple_ghost_clear();
     // 平铺：载体相数等于原表，查表与位置无关。/ Flat: carrier phases equal the original and lookup ignores position.
     for(size_t i=0;i<(size_t)W*H;i++)diff[i]=(uint8_t)((i%16u)<<4|((i/16u)%16u));
     assert(pn_device_ripple_begin_ex(&memory,&E0470_WAVEFORM,5,false,true,false,diff,&wave));const EpdWaveformPhases *flat=e0470_waveform_phases(wave,5);assert(flat && flat->phases==gl->phases);
     build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|5,&build,&lookup));
     for(int tick=0;tick<gl->phases;tick+=4){build(lut,flat,tick);for(unsigned row=0;row<H;row+=97){lookup((const uint32_t *)(diff+(size_t)row*W),out+1,lut,W);
      for(int c=0;c<W;c++){uint8_t d=diff[(size_t)row*W+c];int expected=(d>>4)==(d&15)?0:e0470_phase_action(gl,tick,d>>4,d&15);assert(((out[1+c/4]>>((c&3)*2))&3)==expected);checked++;}}}
     assert(pn_device_ripple_end());free(front);free(back);free(diff);}
    // 阅读清理的48相原表可原样交给波纹载体；不截断、改色或增加工作区。/ Pass the 48-phase reading clean table unchanged into the ripple carrier without truncation, recoloring or a larger workspace.
    {const EpdWaveformPhases *full=e0470_waveform_phases(&E0470_FULL_WAVEFORM,2);assert(full && full->phases==48);
     pn_device_ripple_ghost_forget();assert(pn_device_ripple_begin(&memory,&E0470_FULL_WAVEFORM,2,false,difference,&wave));
     const EpdWaveformPhases *carrier=e0470_waveform_phases(wave,2);assert(carrier && carrier->phases>=full->phases);
     assert(!memcmp(carrier->luts,full->luts,(size_t)full->phases*64u));build=reference_build;lookup=reference_lookup;
     assert(pn_device_ripple_select(0x100|2,&build,&lookup));build(lut,carrier,0);lookup((const uint32_t *)difference,out,lut,W);assert(pn_device_ripple_end());}
    // 平铺48相选择性GC16清理（direct-clean，用于直接/高清/极速的周期清理）：
    // 经 ghost_note 记账后（含极速 FOLLOW翻页），未变背景灰阶(13->13、12->12)全程输出0保持不闪，仅账上曾脏与本页变化像素走完整48相GC16。
    // Flat 48-phase selective GC16 clean (direct-clean for direct/crisp/fast periodic cleans):
    // after ghost_note recording (including fast FOLLOW turns), untouched gray background pixels (13->13, 12->12) output 0 (HOLD) across all 48 phases while ledger and changed pixels run full 48-phase GC16.
    {const EpdWaveformPhases *full=e0470_waveform_phases(&E0470_FULL_WAVEFORM,2);assert(full && full->phases==48);
     size_t fb=(size_t)W*H/2;uint8_t *front=malloc(fb),*back=malloc(fb),*diff=aligned_alloc(16,(size_t)W*H);assert(front && back && diff);
     pn_device_ripple_memory_t flat_mem={.table_capacity=15,.tables=memory.tables,.rows={NULL,NULL}}; // 平铺不需要行段表 / Flat needs no row-run buffers
     pn_device_ripple_ghost_clear();assert(pn_device_ripple_ghost_selective());
     // 模拟静态灰底(0xDD/0xCC)上某几处文字在极速 FOLLOW页变化后又擦回背景色 / Simulate text pixels changing on static gray paper (0xDD/0xCC) during a fast FOLLOW turn
     memset(back,0xDD,fb);memcpy(front,back,fb);
     const size_t dirty_px[]={0,1,13,W+7,(size_t)100*W+500};
     for(size_t i=0;i<5;i++){size_t q=dirty_px[i];front[q/2]=(uint8_t)((q&1u)?(front[q/2]&0x0Fu):(front[q/2]&0xF0u));}
     pn_device_ripple_ghost_note(front,back);
     // 清理页：大部分像素是静态未变背景(13->13 或 12->12)，dirty_px 恢复为同色13->13待清理，像素W+9本次新变化(13->0)
     // Clean turn: most pixels are untouched static background (13->13 or 12->12), dirty_px stayed 13->13 on ledger, pixel W+9 changes now (13->0).
     for(size_t i=0;i<(size_t)W*H;i++)diff[i]=(i&1u)?0xCC:0xDD;
     for(size_t i=0;i<5;i++)diff[dirty_px[i]]=0xDD;
     const size_t live_px=(size_t)W+9;diff[live_px]=0x0D;
     assert(pn_device_ripple_begin_ex(&flat_mem,&E0470_FULL_WAVEFORM,2,false,true,false,diff,&wave));
     const EpdWaveformPhases *carrier=e0470_waveform_phases(wave,2);assert(carrier && carrier->phases==48);
     for(int f=0;f<48;f++)for(int v=0;v<16;v++)assert(!e0470_phase_action(carrier,f,v,v));
     build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|2,&build,&lookup));
     // 验证仅账上同色像素被改写为差一级(0xDC)，账外未变背景保持原同色(0xDD/0xCC)，新变化像素保持(0x0D)
     // Verify only ledger same-color pixels were rewritten by one level (0xDC), untouched background stayed same-color, and newly changed pixel stayed 0x0D.
     for(size_t i=0;i<5;i++)assert(diff[dirty_px[i]]==0xDC);
     assert(diff[live_px]==0x0D && diff[2]==0xDD && diff[3]==0xCC && diff[(size_t)W+8]==0xDD);
     // 全部48相抽检：未变背景像素每相必输出0（零闪动），账上与变化像素逐相匹配48相原GC16
     // Check all 48 phases: untouched background pixels output 0 on every phase (zero flash), while ledger and changed pixels match 48-phase GC16 exactly.
     for(int tick=0;tick<48;tick++){
         build(lut,carrier,tick);
         const unsigned rows_to_check[]={0,1,100};
         for(size_t r=0;r<3;r++){
             unsigned row=rows_to_check[r];
             lookup((const uint32_t *)(diff+(size_t)row*W),out+1,lut,W);
             for(int c=0;c<W;c++){
                 uint8_t d=diff[(size_t)row*W+c];
                 int actual=(out[1+c/4]>>((c&3)*2))&3;
                 int expected=(d>>4)==(d&15)?0:e0470_phase_action(full,tick,d>>4,d&15);
                 assert(actual==expected);checked++;
             }
         }
     }
     assert(pn_device_ripple_end() && pn_device_ripple_ghost_selective());
     // 清理成功后账本已空：下一次平铺GC16不改写任何同色背景像素 / Ledger is empty after clean: next flat GC16 rewrites zero same-color pixels.
     for(size_t i=0;i<(size_t)W*H;i++)diff[i]=0xDD;
     assert(pn_device_ripple_begin_ex(&flat_mem,&E0470_FULL_WAVEFORM,2,false,true,false,diff,&wave));
     build=reference_build;lookup=reference_lookup;assert(pn_device_ripple_select(0x100|2,&build,&lookup));
     for(size_t i=0;i<5;i++)assert(diff[dirty_px[i]]==0xDD);
     assert(pn_device_ripple_end());
     free(front);free(back);free(diff);}
    printf("device_ripple checks=%u max_runs=%u ticks=%d\n",checked,max_runs,gc->phases+7*PN_DEVICE_RIPPLE_STEP);
    free(difference);free(out);free(lut);free(memory.tables);free(memory.rows[0]);free(memory.rows[1]);return 0;
}
