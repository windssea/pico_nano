/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：有界JPEG头与逐行灰阶绘制，源和显示由调用方拥有。
 * English: bounded JPEG headers and scanline grayscale drawing with caller-owned sources and display.
 * 冻结：全源EOF前像素暂定，错误不可呈现；不创建整图RGB或临时文件。
 * Frozen: provisional pixels before source EOF; errors cannot be presented; no whole-image RGB or temporary files.
 */
#pragma once
#include "pn_png.h"
typedef struct {
    uint32_t width,height; ///< 原始尺寸，最多8192及16Mi像素 / Native dimensions up to 8192 and 16 Mi pixels
    bool progressive; ///< 渐进式Huffman / Progressive Huffman coding
} pn_jpeg_info_t;
/// 借助受限解码器探测头；不验证整图，失败info不变。/ Probe headers with the bounded decoder, not the whole image; errors preserve info.
pn_status_t pn_jpeg_probe(pn_pool_t *pool,const pn_image_input_t *input,pn_jpeg_info_t *info);
/// 8位灰度/RGB/YCbCr，基线/渐进式；先IDCT降采样再最近邻到4bpp，渐进系数仍计入pool。
/// Eight-bit grayscale/RGB/YCbCr baseline/progressive; IDCT downsampling then nearest 4bpp scaling, with progressive coefficients charged to pool.
/// 需要EOI和验证EOF；错误可能改部分帧，调用方须丢弃。/ Require EOI and verified EOF; errors may change part of the frame, requiring caller discard.
pn_status_t pn_jpeg_draw(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_image_rect_t rect,pn_jpeg_info_t *info);
/// 漫画灰阶增强与有序抖动 / Comic contrast and ordered dithering
pn_status_t pn_jpeg_draw_comic(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_image_rect_t rect,pn_jpeg_info_t *info);

typedef struct {void *impl;} pn_jpeg_job_t; ///< 零初始化任务；不复制活动句柄 / Zero-initialized job; never copy a live handle
/// 创建可恢复JPEG解码；渐进式先逐iMCU行收集系数，再绘制最终扫描。/ Create resumable JPEG decoding; progressive images collect coefficients per iMCU row before rendering the final scan.
pn_status_t pn_jpeg_job_begin(pn_jpeg_job_t *,pn_pool_t *,const pn_image_input_t *,pn_frame_t *,pn_image_rect_t);
/// 推进一个库阶段、iMCU行、输出行、最多4096像素或4KiB尾填充；BUSY继续，info仅OK更新。
/// Advance one library stage, iMCU row, output row, up to 4096 pixels or 4 KiB trailing padding; continue on BUSY and update info only on OK.
pn_status_t pn_jpeg_job_step(pn_jpeg_job_t *,pn_jpeg_info_t *);
/// 在首步前启用漫画增强 / Enable comic enhancement before the first step
/// 首步前绑定灰阶表，表须存活到任务结束 / Bind a tone map retained by the caller until completion
void pn_jpeg_job_tone(pn_jpeg_job_t *,const pn_tone_t *);
void pn_jpeg_job_comic(pn_jpeg_job_t *,bool enhance);
/// 释放暂定解码，源由调用方关闭。/ Release provisional decoding; the caller closes the source.
void pn_jpeg_job_close(pn_jpeg_job_t *);
/// 标记图像调度批次边界。/ Mark an image scheduling batch boundary.
void pn_jpeg_job_batch(pn_jpeg_job_t *,bool begin);
/// 首步前显式启用独立漫画 JPEG 灰度解码。/ Explicit standalone comic JPEG grayscale opt-in before the first step.
void pn_jpeg_job_fast_gray(pn_jpeg_job_t *,bool enable);
