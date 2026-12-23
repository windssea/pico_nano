/* SPDX-License-Identifier: Apache-2.0
 * 中文：保留PNG上下文的扫描线任务；TLS只在单次库调用期间绑定。
 * English: PNG scanline jobs retaining decoder context, with TLS scoped to each library call. */
#include "pn_comic_filter.h"
typedef enum {PNG_JOB_HEADER,PNG_JOB_INIT,PNG_JOB_ROW,PNG_JOB_PAINT,PNG_JOB_TAIL,PNG_JOB_EOF} png_job_phase_t;
typedef struct {
    pn_pool_t *pool;spng_ctx *decoder;pn_image_input_t input;reader_t reader;
    pn_frame_t frame,alpha;bool has_alpha,last_row;pn_image_rect_t rect;
    struct spng_ihdr header;struct spng_row_info row;uint8_t *rgba;
    uint64_t y,end_y;unsigned x;png_job_phase_t phase;
    uint32_t *sums; ///< 面积缩放行 / Area resampling row
    unsigned channels; ///< 解码通道数 / Decoded channel count
    bool filter; ///< 漫画缩放 / Comic filtering
    const pn_tone_t *tone; ///< 调用方持有 / Borrowed tone map
    bool comic; ///< 漫画增强 / Comic enhancement
} png_job_t;
void pn_png_job_tone(pn_png_job_t *job,const pn_tone_t *tone){
    if(!job || !job->impl)return;
    png_job_t *j=job->impl;
    j->tone=tone;j->filter=!(tone && tone->capture_only);
}
void pn_png_job_comic(pn_png_job_t *job,bool enhance){
    if(!job || !job->impl)return;
    png_job_t *j=job->impl;
    j->comic=enhance;
    j->filter=true;
}
void pn_png_job_close(pn_png_job_t *job){
    if(!job || !job->impl)return;
    png_job_t *j=job->impl;job->impl=NULL;spng_ctx_free(j->decoder);pn_free(j->rgba);pn_free(j->sums);pn_free(j);
}
pn_status_t pn_png_job_begin(pn_png_job_t *job,pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_frame_t *alpha,pn_image_rect_t rect){
    if(!job || job->impl || !pool || !input || !input->read || !frame || !frame->pixels || frame->width<1 || frame->height<1 || frame->width>4096 || frame->height>4096 || frame->stride<(size_t)(frame->width+1)/2 || frame->stride>SIZE_MAX/(size_t)frame->height || rect.width<1 || rect.height<1 || rect.width>4096 || rect.height>4096)return PN_INVALID;
    if(alpha && (!alpha->pixels || alpha->pixels==frame->pixels || alpha->width!=frame->width || alpha->height!=frame->height || alpha->stride<(size_t)(frame->width+1)/2 || alpha->stride>SIZE_MAX/(size_t)alpha->height))return PN_INVALID;
    png_job_t *j=pn_alloc_tagged(pool,PN_MEM_IMAGE,sizeof *j);if(!j)return PN_NO_MEMORY;
    *j=(png_job_t){.pool=pool,.input=*input,.frame=*frame,.rect=rect,.has_alpha=alpha!=NULL};if(alpha)j->alpha=*alpha;
    j->reader=(reader_t){.input=&j->input,.scan_chunks=true,.signature_left=8};
    pn_pool_t *previous=current_pool;current_pool=pool;struct spng_alloc alloc={allocate,resize,zero_allocate,release};j->decoder=spng_ctx_new2(&alloc,0);current_pool=previous;
    if(!j->decoder){pn_free(j);return PN_NO_MEMORY;}job->impl=j;return PN_OK;
}
static void png_job_paint(png_job_t *j){
    unsigned budget=4096;
    while(j->y<j->end_y && budget){
        unsigned count=(unsigned)j->rect.width-j->x;
        if(count>budget)count=budget;
        paint_span(j->tone && !j->tone->capture_only?j->tone:NULL,j->comic,&j->frame,j->has_alpha?&j->alpha:NULL,j->rect,&j->header,&j->row,j->rgba,(unsigned)j->y,j->x,j->x+count);
        budget-=count;j->x+=count;
        if(j->x==(unsigned)j->rect.width){j->x=0;j->y++;}
    }
    if(j->y==j->end_y)j->phase=j->last_row?PNG_JOB_TAIL:PNG_JOB_ROW;
}
pn_status_t pn_png_job_step(pn_png_job_t *job,pn_png_info_t *info){
    if(!job || !job->impl || !info)return PN_INVALID;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    png_job_t *j=job->impl;pn_pool_t *previous=current_pool;current_pool=j->pool;int rc=0;bool done=false;
    switch(j->phase){
    case PNG_JOB_HEADER:
        rc=spng_set_image_limits(j->decoder,PNG_MAX_SIDE,PNG_MAX_SIDE);if(!rc)rc=spng_set_chunk_limits(j->decoder,PNG_MAX_SOURCE_BYTES,PNG_MAX_SOURCE_BYTES);
        if(!rc)rc=spng_set_crc_action(j->decoder,SPNG_CRC_ERROR,SPNG_CRC_ERROR);
        if(!rc)rc=spng_set_png_stream(j->decoder,stream_read,&j->reader);
        if(!rc)rc=spng_get_ihdr(j->decoder,&j->header);
        s=error(&j->reader,rc);if(s==PN_OK)s=dimensions(j->header.width,j->header.height);
        if(s==PN_OK){j->rgba=pn_alloc_tagged(j->pool,PN_MEM_IMAGE,(size_t)j->header.width*4);if(!j->rgba)s=PN_NO_MEMORY;else j->phase=PNG_JOB_INIT;}break;
    case PNG_JOB_INIT:{
        if(j->filter && !j->header.interlace_method && !j->has_alpha)
            j->sums=comic_sums(j->pool,&j->frame,j->rect,j->header.width,j->header.height);
        // 面积缩小且无透明色时沿用原通道，透明色仍由库展开。/ Preserve native opaque channels on downsampling, retaining library transparency expansion.
        struct spng_trns trns;
        j->channels=4;
        if(j->sums && j->header.bit_depth==8 && spng_get_trns(j->decoder,&trns)==SPNG_ECHUNKAVAIL){
            if(j->header.color_type==SPNG_COLOR_TYPE_GRAYSCALE)j->channels=1;
            if(j->header.color_type==SPNG_COLOR_TYPE_TRUECOLOR)j->channels=3;
        }
        if(j->tone && j->tone->opaque_area){
            if(j->tone->capture_only && (j->tone->raw || j->tone->raw_strips) && !j->header.interlace_method && j->header.bit_depth==8 &&
               (j->header.color_type==SPNG_COLOR_TYPE_GRAYSCALE || j->header.color_type==SPNG_COLOR_TYPE_TRUECOLOR) &&
               spng_get_trns(j->decoder,&trns)==SPNG_ECHUNKAVAIL){
                pn_frame_t size={.width=(int)j->tone->width,.height=(int)j->tone->height};
                j->sums=comic_sums(j->pool,&size,(pn_image_rect_t){0,0,size.width,size.height},j->header.width,j->header.height);
            }
            *j->tone->opaque_area=j->sums && (j->channels!=4 || j->tone->capture_only);
        }
        int fmt=j->channels==4?SPNG_FMT_RGBA8:SPNG_FMT_PNG;
        size_t n=0;rc=spng_decoded_image_size(j->decoder,fmt,&n);s=error(&j->reader,rc);
        if(s==PN_OK && n!=(uint64_t)j->header.width*j->header.height*j->channels)s=PN_CORRUPT;
        if(s==PN_OK){rc=spng_decode_image(j->decoder,NULL,0,fmt,SPNG_DECODE_PROGRESSIVE|(j->channels==4?SPNG_DECODE_TRNS:0));s=error(&j->reader,rc);if(s==PN_OK)j->phase=PNG_JOB_ROW;}break;
    }
    case PNG_JOB_ROW:
        rc=spng_get_row_info(j->decoder,&j->row);s=error(&j->reader,rc);
        if(s==PN_OK && (j->row.row_num>=j->header.height || j->row.pass<0 || j->row.pass>6))s=PN_CORRUPT;
        if(s==PN_OK){rc=spng_decode_scanline(j->decoder,j->rgba,(size_t)j->header.width*4);s=rc==SPNG_EOI?PN_OK:error(&j->reader,rc);
            if(s==PN_OK){j->last_row=rc==SPNG_EOI;j->x=0;j->y=((uint64_t)j->row.row_num*j->rect.height+j->header.height-1)/j->header.height;j->end_y=((uint64_t)(j->row.row_num+1)*j->rect.height+j->header.height-1)/j->header.height;j->phase=PNG_JOB_PAINT;}}
        break;
    case PNG_JOB_PAINT:
        if(j->sums){
            // 每个 RGB 样本只换算一次亮度，多列共享边缘。/ Convert each RGB sample once, sharing edge pixels across columns.
            unsigned channels=j->channels;
            pn_image_rect_t rect=j->rect;
            bool side=j->tone && j->tone->capture_only;
            if(side)rect=(pn_image_rect_t){0,0,(int)j->tone->width,(int)j->tone->height};
            if(channels==3 || side){
                uint8_t *gray=j->rgba;
                if(side){
                    png_job_paint(j);
                    if(j->phase==PNG_JOB_PAINT)break;
                }
                for(unsigned i=0;i<j->header.width;i++){
                    const uint8_t *px=j->rgba+i*channels;
                    gray[i]=(uint8_t)((77u*px[0]+150u*px[1]+29u*px[2]+128u)>>8);
                }
                channels=1;
            }
            comic_row(j->tone,j->sums,&j->frame,rect,j->rgba,channels,j->header.width,j->header.height,j->row.row_num,j->comic);
            j->phase=j->last_row?PNG_JOB_TAIL:PNG_JOB_ROW;
        }else png_job_paint(j);
        break;
    case PNG_JOB_TAIL:rc=spng_decode_chunks(j->decoder);s=error(&j->reader,rc);if(s==PN_OK)j->phase=PNG_JOB_EOF;break;
    case PNG_JOB_EOF:{uint8_t byte;size_t n=0;s=j->input.read(j->input.ctx,&byte,1,&n);if(s==PN_EMPTY && !n){s=PN_OK;done=true;}else if(s==PN_OK || s==PN_EMPTY)s=PN_CORRUPT;break;}
    }
    current_pool=previous;
    if(done)*info=(pn_png_info_t){.width=j->header.width,.height=j->header.height,.depth=j->header.bit_depth,.color_type=j->header.color_type,.interlace=j->header.interlace_method};
    if(done || s!=PN_OK){pn_png_job_close(job);return s;}return PN_BUSY;
}
