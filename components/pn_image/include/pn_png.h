/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：有界PNG扫描线到灰阶帧，输入源与显示由调用方拥有。
 * English: bounded PNG scanlines to grayscale frames, with caller-owned input and display.
 * 冻结：无整图RGBA；像素在全部PNG/资源校验前暂定，不推屏。
 * Frozen: no whole-image RGBA buffer; pixels are provisional before complete PNG/resource checks; no presentation.
 */
#pragma once
#include "pn_alloc.h"
#include "pn_types.h"
#include "pn_frame.h"
/// 量化到16灰阶，漫画增强使用4×4有序抖动 / Quantize to 16 levels with optional 4x4 ordered dithering
static inline unsigned pn_image_shade(unsigned gray,unsigned x,unsigned y,bool comic){
    if(!comic)return (gray+8u)/17u;
    static const uint8_t matrix[16]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
    if(gray<=12)return 0;
    if(gray>=243)return 15;
    return ((gray-12u)*255u/231u+matrix[(y%4)*4+x%4])/17u;
}
/// 漫画灰阶映射和可选预览采样 / Comic tone map and optional preview tap
typedef struct {
    uint8_t lut[256]; ///< 量化前映射 / Pre-quantization map
    uint8_t *raw; ///< 原灰度预览缓冲 / Untouched gray preview
    uint8_t *const *raw_strips; ///< 分条原灰度采样，降低大块连续内存碎片压力 / Striped raw-gray tap reducing contiguous-block fragmentation
    unsigned strip_shift; ///< 每条行数的2次幂指数，零表示未启用分条 / Log2 rows per strip; zero disables striped capture
    unsigned width,height; ///< 采样范围 / Capture bounds
    bool capture_only; ///< 正文版面不变，旁路采集漫画灰度 / Collect comic gray alongside normal layout
    bool *opaque_area; ///< 解码器确认无透明面积缩放 / Decoder confirmed opaque area resampling
    bool original; ///< 原图不增强 / Unenhanced original
} pn_tone_t;
/// 写入原灰度采样像素（支持连续缓冲或2次幂分条缓冲）。/ Store one raw-gray sample pixel (contiguous or power-of-two striped).
static inline void pn_tone_raw_put(const pn_tone_t *t,unsigned x,unsigned y,uint8_t v){
    if(!t || x>=t->width || y>=t->height)return;
    if(t->raw){t->raw[y*t->width+x]=v;return;}
    if(t->raw_strips && t->strip_shift){
        unsigned mask=(1u<<t->strip_shift)-1u;
        uint8_t *strip=t->raw_strips[y>>t->strip_shift];
        if(strip)strip[(y&mask)*t->width+x]=v;
    }
}
/// 量化前保存原灰度，可反复预览 / Capture original gray before mapping for repeatable previews
static inline unsigned pn_tone_shade(const pn_tone_t *t,unsigned v,unsigned x,unsigned y,bool comic){
    if(!t)return pn_image_shade(v,x,y,comic);
    pn_tone_raw_put(t,x,y,(uint8_t)v);
    if(t->original)return (v+8u)/17u;
    static const uint8_t matrix[16]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
    return (t->lut[v]+matrix[(y%4)*4+x%4])/17u;
}
typedef struct {
    void *ctx; ///< 流owner / Stream owner
    pn_status_t (*read)(void *,uint8_t *,size_t,size_t *); ///< EOF须完成源完整性校验后返回EMPTY / Return EMPTY at EOF only after source integrity verification
} pn_image_input_t;
typedef struct {
    uint32_t width,height; ///< 原始尺寸，最多8192且总像素最多16Mi / Native dimensions up to 8192 and at most 16 Mi pixels total
    unsigned depth,color_type,interlace; ///< PNG头参数 / PNG header parameters
} pn_png_info_t;
typedef struct {int x,y,width,height;} pn_image_rect_t; ///< 目标框，最多4096宽高，可裁切 / Destination rectangle up to 4096 dimensions, permitting clipping
/// 读取并验证PNG签名/IHDR CRC；仅尺寸探测，不验证整图；失败info不变，消耗输入。
/// Verify PNG signature/IHDR CRC and probe dimensions only, not the whole image; errors preserve info and consume input.
pn_status_t pn_png_probe(const pn_image_input_t *input,pn_png_info_t *info);
/// 任意PNG色型/深度含Adam7，逐扫描线解码、透明合成到原灰阶背景和最近邻缩放。
/// Decode PNG color types/depths including Adam7 scanline by scanline, compositing on existing grayscale and scaling by nearest neighbor.
/// 校验到IEND及源EOF，拒绝尾随数据；错误可能改部分fb，调用方必须丢弃暂定帧。
/// Verify through IEND and source EOF, rejecting trailing data; errors may change partial framebuffer data, requiring discard of the provisional frame.
pn_status_t pn_png_draw(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_image_rect_t rect,pn_png_info_t *info);
/// 漫画灰阶增强与有序抖动 / Comic contrast and ordered dithering
pn_status_t pn_png_draw_comic(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_image_rect_t rect,pn_png_info_t *info);
/// 分别写4bpp原灰度与透明度（0透明、15不透明），不与背景合成；两帧尺寸必须相同。
/// Write separate 4bpp raw gray and alpha (0 transparent, 15 opaque) planes without compositing; frame dimensions must match.
pn_status_t pn_png_draw_planes(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *gray,pn_frame_t *alpha,pn_image_rect_t rect,pn_png_info_t *info);

typedef struct {void *impl;} pn_png_job_t; ///< 零初始化的扫描线任务，输入/目标须保活 / Zero-initialized scanline job; retain input and target lifetimes
/// 创建可恢复解码；alpha可为NULL，像素直到OK都暂定；不提交显示。/ Create resumable decoding with optional alpha; pixels remain provisional until OK; no presentation.
pn_status_t pn_png_job_begin(pn_png_job_t *,pn_pool_t *,const pn_image_input_t *,pn_frame_t *,pn_frame_t *alpha,pn_image_rect_t);
/// 推进一个头/扫描线/最多4096目标像素/尾校验阶段；BUSY继续，info仅成功更新。
/// Advance one header/scanline/up-to-4096-target-pixels/tail-validation stage; continue on BUSY, updating info only on success.
pn_status_t pn_png_job_step(pn_png_job_t *,pn_png_info_t *);
/// 在首步前启用漫画增强 / Enable comic enhancement before the first step
/// 首步前绑定灰阶表，表须存活到任务结束 / Bind a tone map retained by the caller until completion
void pn_png_job_tone(pn_png_job_t *,const pn_tone_t *);
void pn_png_job_comic(pn_png_job_t *,bool enhance);
/// 释放所有解码分配，不关闭借用源；幂等。/ Free all decoding allocations without closing the borrowed source, idempotently.
void pn_png_job_close(pn_png_job_t *);
