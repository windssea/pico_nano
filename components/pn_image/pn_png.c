/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：受限PNG逐扫描线解码与直接灰阶缩放，不持有整图RGBA。
 * English: bounded PNG scanline decoding and direct grayscale scaling without whole-image RGBA storage.
 * 冻结：错误帧不得推屏；不写源、不调用默认无界分配。
 * Frozen: never present failed frames, write sources or use default unbounded allocation.
 */
#include "pn_png.h"
#include "pn_cancel.h"
#include <spng.h>
#include <zlib.h>
#include <string.h>
#define PNG_MAX_SOURCE_BYTES (32u * 1024u * 1024u)
#define PNG_MAX_CHUNK_BYTES (2u * 1024u * 1024u)
#define PNG_MAX_SIDE 8192u
#define PNG_MAX_PIXELS (16u * 1024u * 1024u)
#define PNG_MAX_OTHER_CHUNKS 128u
#define PNG_MAX_IDAT_CHUNKS 4096u
typedef union {max_align_t align;struct {size_t bytes;pn_pool_t *pool;} record;} memory_t;
static _Thread_local pn_pool_t *current_pool;
static void *allocate(size_t size){
    if(!size || size>SIZE_MAX-sizeof(memory_t))return NULL;
    memory_t *m=pn_alloc_tagged(current_pool,PN_MEM_IMAGE,sizeof *m+size);if(!m)return NULL;m->record.bytes=size;m->record.pool=current_pool;return m+1;
}
static void release(void *p){if(p)pn_free((memory_t *)p-1);}
static void *zero_allocate(size_t count,size_t size){
    if(!count || !size || count>SIZE_MAX/size)return NULL;
    void *p=allocate(count*size);if(p)memset(p,0,count*size);return p;
}
static void *resize(void *ptr,size_t size){
    if(!ptr)return allocate(size);
    if(!size){release(ptr);return NULL;}
    memory_t *old=(memory_t *)ptr-1;if(old->record.pool!=current_pool)return NULL;
    void *next=allocate(size);if(!next)return NULL;memcpy(next,ptr,size<old->record.bytes?size:old->record.bytes);release(ptr);return next;
}
typedef struct {
    const pn_image_input_t *input;
    pn_status_t status;
    uint64_t bytes, chunk_left;
    uint8_t chunk_header[8];
    unsigned signature_left, header_used, idat_chunks, other_chunks;
    bool scan_chunks;
} reader_t;
static uint32_t be32(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static pn_status_t count_chunks(reader_t *r,const uint8_t *bytes,size_t n){
    if(!r->scan_chunks)return PN_OK;
    size_t pos=0;
    while(pos<n){
        if(r->signature_left){size_t take=r->signature_left;if(take>n-pos)take=n-pos;r->signature_left-=(unsigned)take;pos+=take;continue;}
        if(r->chunk_left){size_t take=n-pos;if(take>r->chunk_left)take=(size_t)r->chunk_left;r->chunk_left-=take;pos+=take;continue;}
        size_t take=8-r->header_used;if(take>n-pos)take=n-pos;memcpy(r->chunk_header+r->header_used,bytes+pos,take);r->header_used+=(unsigned)take;pos+=take;
        if(r->header_used==sizeof r->chunk_header){
            uint32_t size=be32(r->chunk_header);
            if(size>PNG_MAX_CHUNK_BYTES)return PN_LIMIT;
            // IDAT 是同一压缩流的分片。 / IDAT chunks are fragments of one compressed stream.
            if(memcmp(r->chunk_header+4,"IDAT",4)==0){
                if(++r->idat_chunks>PNG_MAX_IDAT_CHUNKS)return PN_LIMIT;
            }else if(++r->other_chunks>PNG_MAX_OTHER_CHUNKS)return PN_LIMIT;
            r->header_used=0;
            r->chunk_left=(uint64_t)size+4;
        }
    }
    return PN_OK;
}
static pn_status_t exact(reader_t *r,uint8_t *out,size_t count){
    if(count>PNG_MAX_SOURCE_BYTES-r->bytes)return r->status=PN_LIMIT;
    size_t done=0;
    while(done<count){size_t n=0;pn_status_t status=r->input->read(r->input->ctx,out+done,count-done,&n);
        if(n>count-done || (status==PN_OK && !n) || (status==PN_EMPTY && n))return r->status=PN_IO;
        r->bytes+=n;if(status!=PN_OK)return r->status=status==PN_EMPTY?PN_CORRUPT:status;
        status=count_chunks(r,out+done,n);if(status!=PN_OK)return r->status=status;done+=n;
    }
    return PN_OK;
}
static pn_status_t dimensions(uint32_t w,uint32_t h){
    if(!w || !h)return PN_CORRUPT;
    return w>PNG_MAX_SIDE || h>PNG_MAX_SIDE || (uint64_t)w*h>PNG_MAX_PIXELS?PN_LIMIT:PN_OK;
}
pn_status_t pn_png_probe(const pn_image_input_t *input,pn_png_info_t *info){
    if(!input || !input->read || !info)return PN_INVALID;
    uint8_t header[33];reader_t reader={.input=input};pn_status_t status=exact(&reader,header,sizeof header);if(status!=PN_OK)return status;
    const uint8_t signature[]={137,80,78,71,13,10,26,10};if(memcmp(header,signature,8))return PN_UNSUPPORTED;
    if(be32(header+8)!=13 || memcmp(header+12,"IHDR",4) || (uint32_t)crc32(0,header+12,17)!=be32(header+29))return PN_CORRUPT;
    pn_png_info_t candidate={.width=be32(header+16),.height=be32(header+20),.depth=header[24],.color_type=header[25],.interlace=header[28]};
    status=dimensions(candidate.width,candidate.height);if(status!=PN_OK)return status;
    bool legal=(candidate.color_type==0 && (candidate.depth==1 || candidate.depth==2 || candidate.depth==4 || candidate.depth==8 || candidate.depth==16)) || (candidate.color_type==3 && (candidate.depth==1 || candidate.depth==2 || candidate.depth==4 || candidate.depth==8)) || ((candidate.color_type==2 || candidate.color_type==4 || candidate.color_type==6) && (candidate.depth==8 || candidate.depth==16));
    if(!legal || header[26] || header[27] || candidate.interlace>1)return PN_CORRUPT;
    *info=candidate;return PN_OK;
}
static int stream_read(spng_ctx *ctx,void *user,void *out,size_t n){(void)ctx;return exact(user,out,n)==PN_OK?0:SPNG_IO_ERROR;}
static pn_status_t error(reader_t *reader,int value){
    if(reader->status!=PN_OK)return reader->status;
    if(!value)return PN_OK;
    if(value==SPNG_EMEM)return PN_NO_MEMORY;
    if(value==SPNG_EUSER_WIDTH || value==SPNG_EUSER_HEIGHT)return PN_LIMIT;
    return PN_CORRUPT;
}
/// 一次裁切一段目标行，整数余数推进与逐像素 floor(x * width / target) 相同。
/// Clip a destination span once and step the exact nearest-neighbor coordinates by integer remainder.
static void paint_span(pn_frame_t *frame,pn_frame_t *alpha,pn_image_rect_t rect,const struct spng_ihdr *header,const struct spng_row_info *row,const uint8_t *rgba,unsigned y,unsigned begin,unsigned end){
    int64_t ty=(int64_t)rect.y+y,left=-(int64_t)rect.x,right=(int64_t)frame->width-rect.x;
    if(ty<0 || ty>=frame->height || left>=(int64_t)end || right<=(int64_t)begin)return;
    if(left>(int64_t)begin)begin=(unsigned)left;
    if(right<(int64_t)end)end=(unsigned)right;
    static const uint8_t first[7]={0,4,0,2,0,1,0},power[7]={3,3,2,2,1,1,0};
    unsigned x0=header->interlace_method?first[row->pass]:0;
    unsigned log_step=header->interlace_method?power[row->pass]:0,pass_mask=(1u<<log_step)-1u;
    unsigned target=(unsigned)rect.width,step=header->width/target,frac=header->width%target;
    unsigned sx=begin*header->width/target,rem=begin*header->width%target;
    unsigned tx=(unsigned)((int64_t)rect.x+begin);
    uint8_t *gray_row=frame->pixels+(size_t)ty*frame->stride;
    uint8_t *alpha_row=alpha?alpha->pixels+(size_t)ty*alpha->stride:NULL;
    for(unsigned x=begin;x<end;x++,tx++){
        if(sx>=x0 && !((sx-x0)&pass_mask)){
            const uint8_t *p=rgba+4u*((sx-x0)>>log_step);
            if(alpha_row || p[3]){
                unsigned shift=(tx&1u)*4u,mask=15u<<shift;
                uint8_t old=gray_row[tx/2u];
                unsigned gray=(77u*p[0]+150u*p[1]+29u*p[2]+128u)/256u;
                if(!alpha_row && p[3]!=255u){
                    unsigned background=((old>>shift)&15u)*17u;
                    gray=(gray*p[3]+background*(255u-p[3])+127u)/255u;
                }
                uint8_t next=(uint8_t)((old&~mask)|(((gray+8u)/17u)<<shift));
                if(old!=next)gray_row[tx/2u]=next;
                if(alpha_row)alpha_row[tx/2u]=(uint8_t)((alpha_row[tx/2u]&~mask)|(((p[3]+8u)/17u)<<shift));
            }
        }
        sx+=step;rem+=frac;
        if(rem>=target){rem-=target;sx++;}
    }
}
static void write_row(pn_frame_t *frame,pn_frame_t *alpha,pn_image_rect_t rect,const struct spng_ihdr *header,const struct spng_row_info *row,const uint8_t *rgba){
    unsigned y0=(row->row_num*(unsigned)rect.height+header->height-1u)/header->height;
    unsigned y1=((row->row_num+1u)*(unsigned)rect.height+header->height-1u)/header->height;
    for(unsigned y=y0;y<y1;y++)paint_span(frame,alpha,rect,header,row,rgba,y,0,(unsigned)rect.width);
}
static pn_status_t draw(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_frame_t *alpha,pn_image_rect_t rect,pn_png_info_t *info){
    if(!pool || !input || !input->read || !frame || !frame->pixels || frame->width<1 || frame->height<1 || frame->width>4096 || frame->height>4096 || frame->stride<(size_t)(frame->width+1)/2 || frame->stride>SIZE_MAX/(size_t)frame->height || rect.width<1 || rect.height<1 || rect.width>4096 || rect.height>4096 || !info)return PN_INVALID;
    pn_pool_t *previous=current_pool;current_pool=pool;struct spng_alloc alloc={allocate,resize,zero_allocate,release};spng_ctx *ctx=spng_ctx_new2(&alloc,0);if(!ctx){current_pool=previous;return PN_NO_MEMORY;}
    reader_t reader={.input=input,.scan_chunks=true,.signature_left=8};pn_status_t status=PN_OK;uint8_t *rgba=NULL;struct spng_ihdr header={0};
    int rc=spng_set_image_limits(ctx,PNG_MAX_SIDE,PNG_MAX_SIDE);if(!rc)rc=spng_set_chunk_limits(ctx,PNG_MAX_CHUNK_BYTES,PNG_MAX_CHUNK_BYTES);
    if(!rc)rc=spng_set_crc_action(ctx,SPNG_CRC_ERROR,SPNG_CRC_ERROR);
    if(!rc)rc=spng_set_png_stream(ctx,stream_read,&reader);
    if(!rc)rc=spng_get_ihdr(ctx,&header);
    status=error(&reader,rc);
    if(status==PN_OK)status=dimensions(header.width,header.height);
    if(status==PN_OK){rgba=pn_alloc_tagged(pool,PN_MEM_IMAGE,(size_t)header.width*4);if(!rgba)status=PN_NO_MEMORY;}
    if(status==PN_OK){size_t size=0;rc=spng_decoded_image_size(ctx,SPNG_FMT_RGBA8,&size);status=error(&reader,rc);if(status==PN_OK && size!=(uint64_t)header.width*header.height*4)status=PN_CORRUPT;}
    if(status==PN_OK){rc=spng_decode_image(ctx,NULL,0,SPNG_FMT_RGBA8,SPNG_DECODE_PROGRESSIVE|SPNG_DECODE_TRNS);status=error(&reader,rc);}
    while(status==PN_OK){status=pn_cancel_checkpoint();if(status!=PN_OK)break;struct spng_row_info row;rc=spng_get_row_info(ctx,&row);if(rc){status=error(&reader,rc);break;}
        if(row.row_num>=header.height || row.pass<0 || row.pass>6){status=PN_CORRUPT;break;}
        rc=spng_decode_scanline(ctx,rgba,(size_t)header.width*4);
        if(rc && rc!=SPNG_EOI){status=error(&reader,rc);break;}
        write_row(frame,alpha,rect,&header,&row,rgba);if(rc==SPNG_EOI)break;
    }
    if(status==PN_OK){rc=spng_decode_chunks(ctx);status=error(&reader,rc);}
    if(status==PN_OK){uint8_t tail;size_t n=0;pn_status_t eof=input->read(input->ctx,&tail,1,&n);if(eof!=PN_EMPTY || n)status=eof==PN_OK || eof==PN_EMPTY?PN_CORRUPT:eof;}
    if(status==PN_OK)*info=(pn_png_info_t){.width=header.width,.height=header.height,.depth=header.bit_depth,.color_type=header.color_type,.interlace=header.interlace_method};
    pn_free(rgba);spng_ctx_free(ctx);current_pool=previous;return status;
}
pn_status_t pn_png_draw(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *frame,pn_image_rect_t rect,pn_png_info_t *info){return draw(pool,input,frame,NULL,rect,info);}
pn_status_t pn_png_draw_planes(pn_pool_t *pool,const pn_image_input_t *input,pn_frame_t *gray,pn_frame_t *alpha,pn_image_rect_t rect,pn_png_info_t *info){
    if(!gray || !alpha || !alpha->pixels || alpha->pixels==gray->pixels || alpha->width!=gray->width || alpha->height!=gray->height || alpha->stride<(size_t)(alpha->width+1)/2)return PN_INVALID;
    return draw(pool,input,gray,alpha,rect,info);
}
#include "pn_png_job.inc"
