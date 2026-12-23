/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：同源资源流桥接，完整绘制要求已验证的ZIP EOF。
 * English: bridge owned resource streams, requiring verified ZIP EOF for complete drawing.
 * 冻结：不混用其他ZIP的索引，关闭流不关闭借用出版物。
 * Frozen: never mix indices from another ZIP; closing streams never closes the borrowed publication.
 */
#include "pn_epub_image.h"
#include "pn_profile.h"
static pn_status_t read_image(void *ctx,uint8_t *out,size_t cap,size_t *n){
    pn_zip_stream_t *s=ctx;pn_status_t status=pn_zip_stream_read(s,out,cap,n);
    return status==PN_EMPTY && !pn_zip_stream_verified(s)?PN_CORRUPT:status;
}
void pn_epub_image_job_close(pn_epub_image_job_t *job){
    if(!job)return;
    pn_image_job_close(&job->decoder);
    pn_zip_stream_close(&job->stream);
}
pn_status_t pn_epub_image_job_begin(pn_epub_image_job_t *job,pn_pool_t *pool,pn_epub_t *epub,const char *path,pn_frame_t *frame,pn_image_rect_t rect){
    if(!job || job->stream.impl || job->decoder.impl)return PN_INVALID;
    pn_status_t s=pn_epub_resource_open(epub,path,&job->stream);
    if(s==PN_EMPTY)s=PN_CORRUPT;
    if(s==PN_OK){
        pn_image_input_t input={&job->stream,read_image};
        s=pn_image_job_begin(&job->decoder,pool,&input,frame,rect);
    }
    if(s!=PN_OK)pn_epub_image_job_close(job);
    return s;
}
pn_status_t pn_epub_image_job_step(pn_epub_image_job_t *job){
    if(!job || !job->decoder.impl)return PN_INVALID;
    pn_image_info_t info;
    pn_status_t s=pn_image_job_step(&job->decoder,&info);
    if(s==PN_OK && !pn_zip_stream_verified(&job->stream))s=PN_CORRUPT;
    if(s!=PN_BUSY)pn_epub_image_job_close(job);
    return s;
}
static pn_status_t run(bool comic,pn_pool_t *pool,pn_epub_t *epub,const char *path,pn_frame_t *frame,pn_image_rect_t rect,pn_image_info_t *out){
    if(!pool || !epub || !path || !out)return PN_INVALID;
    pn_zip_stream_t stream={0};pn_status_t status=pn_epub_resource_open(epub,path,&stream);pn_image_info_t info;
    if(status==PN_EMPTY)status=PN_CORRUPT;
    if(status==PN_OK){pn_image_input_t input={&stream,read_image};status=frame?(comic?pn_image_draw_comic:pn_image_draw)(pool,&input,frame,rect,&info):pn_image_probe(pool,&input,&info);}
    if(status==PN_OK && frame && !pn_zip_stream_verified(&stream))status=PN_CORRUPT;
    pn_zip_stream_close(&stream);if(status==PN_OK)*out=info;return status;
}
pn_status_t pn_epub_image_probe(pn_pool_t *pool,pn_epub_t *epub,const char *path,pn_image_info_t *info){
    pn_profile_span_t span;pn_profile_begin(&span,pool,"epub.image-probe");
    pn_status_t s=run(false,pool,epub,path,NULL,(pn_image_rect_t){0},info);
    pn_profile_end(&span,s);return s;
}
pn_status_t pn_epub_image_draw(pn_pool_t *pool,pn_epub_t *epub,const char *path,pn_frame_t *frame,pn_image_rect_t rect,pn_image_info_t *info){if(!frame)return PN_INVALID;return run(false,pool,epub,path,frame,rect,info);}
pn_status_t pn_epub_image_draw_comic(pn_pool_t *pool,pn_epub_t *epub,const char *path,pn_frame_t *frame,pn_image_rect_t rect,pn_image_info_t *info){if(!frame)return PN_INVALID;return run(true,pool,epub,path,frame,rect,info);}
