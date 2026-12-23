/* SPDX-License-Identifier: Apache-2.0
 * 中文：逐iMCU/扫描线解码；不改libjpeg，不把渐进预装载留在start_decompress循环里。
 * English: iMCU/scanline decoding without modifying libjpeg or retaining progressive preload loops in start_decompress. */
#include "pn_comic_filter.h"
typedef enum {JPEG_JOB_HEADER,JPEG_JOB_START,JPEG_JOB_INPUT,JPEG_JOB_OUTPUT,JPEG_JOB_ROW,JPEG_JOB_PAINT,JPEG_JOB_OUTPUT_END,JPEG_JOB_END,JPEG_JOB_PADDING} jpeg_job_phase_t;
typedef struct {
    decoder_t d;pn_pool_t *pool;pn_image_input_t input;pn_frame_t frame;pn_image_rect_t rect;
    pn_jpeg_info_t info;jpeg_job_phase_t phase;bool buffered;size_t padding;
    uint64_t y,end_y;unsigned x;
    uint32_t *sums; ///< 面积缩放行 / Area resampling row
    pn_profile_jpeg_t stats; ///< 本任务跨步计数 / Per-job counters across slices
    bool complete; ///< 已读到真实尾部 / Reached actual EOF
    bool batch; ///< 外层批次已开始 / Outer batch active
    uint64_t started; ///< 批次起时 / Batch start
    bool fast_gray,exact; ///< 漫画单通道与完整等尺寸路径 / Comic single channel and unclipped exact fit
    bool filter; ///< 漫画缩放 / Comic filtering
    const pn_tone_t *tone; ///< 调用方持有 / Borrowed tone map
    bool comic; ///< 漫画增强 / Comic enhancement
} jpeg_job_t;
void pn_jpeg_job_fast_gray(pn_jpeg_job_t *job,bool enable){
    jpeg_job_t *j=job?job->impl:NULL;
    if(j && j->phase==JPEG_JOB_HEADER){
        j->fast_gray=enable;
        j->stats.extra_budget=enable?pn_pool_available(j->pool)/64u:0;
    }
}
void pn_jpeg_job_tone(pn_jpeg_job_t *job,const pn_tone_t *tone){
    if(!job || !job->impl)return;
    jpeg_job_t *j=job->impl;
    j->tone=tone;j->filter=true;
}
void pn_jpeg_job_comic(pn_jpeg_job_t *job,bool enhance){
    if(!job || !job->impl)return;
    jpeg_job_t *j=job->impl;
    j->comic=enhance;
    j->filter=true;
}
static void jpeg_batch_end(jpeg_job_t *j){
    if(!j->batch)return;
    uint64_t elapsed=pn_profile_time()-j->started;
    j->batch=false;j->stats.steps++;j->stats.total_us+=elapsed;
    if(elapsed>j->stats.max_us)j->stats.max_us=elapsed;
}
void pn_jpeg_job_batch(pn_jpeg_job_t *job,bool begin){
    jpeg_job_t *j=job?job->impl:NULL;
    if(!j)return;
    if(begin){j->started=pn_profile_time();j->batch=true;}
    else jpeg_batch_end(j);
}
void pn_jpeg_job_close(pn_jpeg_job_t *job){
    if(!job || !job->impl)return;
    jpeg_job_t *j=job->impl;job->impl=NULL;jpeg_destroy_decompress(&j->d.jpeg);pn_free(j->d.row);pn_free(j->sums);
    if(j->batch)jpeg_batch_end(j);
    pn_profile_jpeg(j->pool,j->d.status!=PN_OK?j->d.status:j->complete?PN_OK:PN_CANCELLED,&j->stats);
    pn_free(j);
}
pn_status_t pn_jpeg_job_begin(pn_jpeg_job_t *job,pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_image_rect_t rect){
    if(!job || job->impl || !pool || !input || !input->read || !frame || !frame->pixels || frame->width<1 || frame->height<1 || frame->width>4096 || frame->height>4096 || frame->stride<(size_t)(frame->width+1)/2 || frame->stride>SIZE_MAX/(size_t)frame->height || rect.width<1 || rect.height<1 || rect.width>4096 || rect.height>4096)return PN_INVALID;
    jpeg_job_t *j=pn_alloc_tagged(pool,PN_MEM_IMAGE,sizeof *j);if(!j)return PN_NO_MEMORY;
    *j=(jpeg_job_t){.pool=pool,.input=*input,.frame=*frame,.rect=rect};decoder_t *d=&j->d;d->input=&j->input;d->jpeg.err=jpeg_std_error(&d->error);d->error.error_exit=fatal;d->error.emit_message=message;d->jpeg.client_data=d;
    pn_pool_t *previous=pn_jpeg_memory_scope(pool);
    if(!setjmp(d->jump)){
        jpeg_create_decompress(&d->jpeg);
        d->source=(struct jpeg_source_mgr){.init_source=init_source,.fill_input_buffer=fill,.skip_input_data=skip,.resync_to_restart=jpeg_resync_to_restart,.term_source=term_source};d->jpeg.src=&d->source;
        d->progress.progress_monitor=progress;d->jpeg.progress=&d->progress;
    }
    pn_jpeg_memory_scope(previous);
    if(d->status!=PN_OK){pn_status_t s=d->status;job->impl=j;pn_jpeg_job_close(job);return s;}job->impl=j;return PN_OK;
}
static void jpeg_job_paint(jpeg_job_t *j){
    unsigned count=0;uint32_t width=j->d.jpeg.output_width;
    while(j->y<j->end_y && count<4096){
        int64_t tx=(int64_t)j->rect.x+j->x,ty=(int64_t)j->rect.y+(int64_t)j->y;
        if(tx>=0 && ty>=0 && tx<j->frame.width && ty<j->frame.height){
            size_t sx=j->x*width/(unsigned)j->rect.width;
            unsigned gray;
            if(j->d.jpeg.output_components==1)gray=j->d.row[sx];
            else{
                const uint8_t *rgb=j->d.row+sx*3;
                gray=(77u*rgb[0]+150u*rgb[1]+29u*rgb[2]+128u)/256u;
            }
            unsigned x=j->exact?j->x:(unsigned)tx,y=j->exact?(unsigned)j->y:(unsigned)ty;
            if(j->exact && j->tone && j->tone->capture_only)pn_tone_raw_put(j->tone,x,y,(uint8_t)gray);
            else{
                unsigned shade=pn_tone_shade(j->tone,gray,x,y,j->comic);
                pn_frame_pixel(&j->frame,(int)tx,(int)ty,(uint8_t)(shade>15?15:shade));
            }
        }
        count++;if(++j->x==(unsigned)j->rect.width){j->x=0;j->y++;}
    }
    if(j->y==j->end_y)j->phase=JPEG_JOB_ROW;
}
pn_status_t pn_jpeg_job_step(pn_jpeg_job_t *job,pn_jpeg_info_t *info){
    if(!job || !job->impl || !info)return PN_INVALID;
    pn_status_t cancel=pn_cancel_checkpoint();if(cancel!=PN_OK)return cancel;
    jpeg_job_t *j=job->impl;decoder_t *d=&j->d;pn_pool_t *previous=pn_jpeg_memory_scope(j->pool);bool done=false;
    static const unsigned phases[]={0,0,1,2,3,4,5,5,5};
    unsigned phase=phases[j->phase];
    uint64_t start=pn_profile_time();
    pn_profile_jpeg_t *prior=pn_jpeg_stats_scope(&j->stats);
    if(!setjmp(d->jump))switch(j->phase){
    case JPEG_JOB_HEADER:{
        if(jpeg_read_header(&d->jpeg,TRUE)!=JPEG_HEADER_OK)stop(d,PN_CORRUPT);
        uint32_t w=d->jpeg.image_width,h=d->jpeg.image_height;
        if(!w || !h || w>8192 || h>8192 || (uint64_t)w*h>16u*1024u*1024u)stop(d,PN_LIMIT);
        if(d->jpeg.data_precision!=8 || d->jpeg.master->lossless || d->jpeg.arith_code || (d->jpeg.jpeg_color_space!=JCS_GRAYSCALE && d->jpeg.jpeg_color_space!=JCS_RGB && d->jpeg.jpeg_color_space!=JCS_YCbCr))stop(d,PN_UNSUPPORTED);
        j->info=(pn_jpeg_info_t){w,h,d->jpeg.progressive_mode!=FALSE};j->buffered=d->jpeg.inputctl->has_multiple_scans;
        d->jpeg.out_color_space=JCS_RGB;d->jpeg.dct_method=JDCT_ISLOW;d->jpeg.do_fancy_upsampling=TRUE;d->jpeg.buffered_image=j->buffered;
        unsigned denominator=1;while(denominator<8 && (w+denominator*2-1)/(denominator*2)>=(unsigned)j->rect.width && (h+denominator*2-1)/(denominator*2)>=(unsigned)j->rect.height)denominator*=2;
        d->jpeg.scale_num=1;d->jpeg.scale_denom=denominator;
        if(j->fast_gray){
            d->jpeg.out_color_space=JCS_GRAYSCALE;d->jpeg.do_fancy_upsampling=FALSE;
            unsigned dw=(unsigned)j->rect.width,dh=(unsigned)j->rect.height;
            unsigned n=8;
            if(w>=dw && h>=dh)for(n=1;n<8;n++)
                if(((uint64_t)w*n+7)/8>=dw && ((uint64_t)h*n+7)/8>=dh)break;
            d->jpeg.scale_num=n;d->jpeg.scale_denom=8;
        }
        j->phase=JPEG_JOB_START;break;
    }
    case JPEG_JOB_START:
        if(!jpeg_start_decompress(&d->jpeg) || !d->jpeg.output_width || !d->jpeg.output_height || d->jpeg.output_components!=(j->fast_gray?1:3))stop(d,PN_CORRUPT);
        d->row=pn_alloc_tagged(j->pool,PN_MEM_IMAGE,(size_t)d->jpeg.output_width*d->jpeg.output_components);if(!d->row)stop(d,PN_NO_MEMORY);
        j->exact=j->fast_gray && d->jpeg.output_width==(unsigned)j->rect.width && d->jpeg.output_height==(unsigned)j->rect.height &&
            j->rect.x>=0 && j->rect.y>=0 && j->rect.x<=j->frame.width-j->rect.width && j->rect.y<=j->frame.height-j->rect.height;
        if(j->filter || j->fast_gray)j->sums=comic_sums(j->pool,&j->frame,j->rect,d->jpeg.output_width,d->jpeg.output_height);
        if(j->tone && j->tone->opaque_area)*j->tone->opaque_area=j->exact || j->sums!=NULL;
        j->phase=j->buffered?JPEG_JOB_INPUT:JPEG_JOB_ROW;break;
    case JPEG_JOB_INPUT:{
        progress((j_common_ptr)&d->jpeg);int r=jpeg_consume_input(&d->jpeg);progress((j_common_ptr)&d->jpeg);
        if(r==JPEG_SUSPENDED)stop(d,PN_CORRUPT);
        if(r==JPEG_REACHED_EOI)j->phase=JPEG_JOB_OUTPUT;
        break;
    }
    case JPEG_JOB_OUTPUT:if(!jpeg_start_output(&d->jpeg,d->jpeg.input_scan_number))stop(d,PN_CORRUPT);j->phase=JPEG_JOB_ROW;break;
    case JPEG_JOB_ROW:
        if(d->jpeg.output_scanline==d->jpeg.output_height){j->phase=j->buffered?JPEG_JOB_OUTPUT_END:JPEG_JOB_END;break;}
        {uint32_t y=d->jpeg.output_scanline,h=d->jpeg.output_height;JSAMPROW row=d->row;if(jpeg_read_scanlines(&d->jpeg,&row,1)!=1)stop(d,PN_CORRUPT);
         j->x=0;j->y=((uint64_t)y*j->rect.height+h-1)/h;j->end_y=((uint64_t)(y+1)*j->rect.height+h-1)/h;j->phase=JPEG_JOB_PAINT;}break;
    case JPEG_JOB_PAINT:
        if(j->sums){
            comic_row(j->tone,j->sums,&j->frame,j->rect,d->row,d->jpeg.output_components,d->jpeg.output_width,d->jpeg.output_height,d->jpeg.output_scanline-1,j->comic);
            j->phase=JPEG_JOB_ROW;
        }else jpeg_job_paint(j);
        break;
    case JPEG_JOB_OUTPUT_END:if(!jpeg_finish_output(&d->jpeg))stop(d,PN_CORRUPT);j->phase=JPEG_JOB_END;break;
    case JPEG_JOB_END:if(!jpeg_finish_decompress(&d->jpeg))stop(d,PN_CORRUPT);j->phase=JPEG_JOB_PADDING;break;
    case JPEG_JOB_PADDING:{
        size_t n=d->source.bytes_in_buffer;if(n>1024u*1024u-j->padding)stop(d,PN_LIMIT);
        for(size_t i=0;i<n;i++)if(d->source.next_input_byte[i])stop(d,PN_CORRUPT);
        j->padding+=n;d->source.bytes_in_buffer=0;n=0;pn_status_t s=d->input->read(d->input->ctx,d->buffer,sizeof d->buffer,&n);
        if(s==PN_EMPTY){if(n)stop(d,PN_CORRUPT);done=true;break;}
        if(s!=PN_OK)stop(d,s);
        if(!n || n>sizeof d->buffer)stop(d,PN_CORRUPT);
        if(n>32u*1024u*1024u-d->bytes)stop(d,PN_LIMIT);
        d->bytes+=n;d->source.next_input_byte=d->buffer;d->source.bytes_in_buffer=n;break;
    }
    }
    pn_jpeg_memory_scope(previous);pn_status_t s=d->status;
    pn_jpeg_stats_scope(prior);
    j->stats.phase_us[phase]+=pn_profile_time()-start;
    if(done){*info=j->info;j->complete=true;}
    if(!j->batch){j->started=start;j->batch=true;jpeg_batch_end(j);}
    if(done || s!=PN_OK){pn_jpeg_job_close(job);return s;}return PN_BUSY;
}
