/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：libjpeg系统内存端口，所有分配计入当前受限pool，不创建临时文件。系数整图放不下时（大渐进JPEG），
 *       由内存管理器的“后备存储”把换出的系数行稀疏存回同一pool：每块64位非零掩码加非零值，无损。
 * English: libjpeg system memory port charging all allocations to the scoped pool, without temporary files. When whole-image
 *       coefficients do not fit (large progressive JPEG), the manager's backing store keeps swapped-out coefficient rows sparsely
 *       in the same pool: a 64-bit nonzero mask plus the nonzero values per block, losslessly.
 * 冻结：无当前pool则拒绝分配，不回退malloc。
 * Frozen: reject allocations without a scoped pool; never fall back to malloc.
 */
#define JPEG_INTERNALS
#include "jinclude.h"
#include "jpeglib.h"
#include "jmemsys.h"
#include "pn_jpeg_memory.h"
static _Thread_local pn_profile_jpeg_t *active_stats;
pn_profile_jpeg_t *pn_jpeg_stats_scope(pn_profile_jpeg_t *p){pn_profile_jpeg_t *old=active_stats;active_stats=p;return old;}
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
static _Thread_local pn_pool_t *active_pool;
pn_pool_t *pn_jpeg_memory_scope(pn_pool_t *pool){pn_pool_t *old=active_pool;active_pool=pool;return old;}
void *jpeg_get_small(j_common_ptr cinfo,size_t size){(void)cinfo;return pn_alloc(active_pool,size);}
void *jpeg_get_large(j_common_ptr cinfo,size_t size){return jpeg_get_small(cinfo,size);}
void jpeg_free_small(j_common_ptr cinfo,void *ptr,size_t size){(void)cinfo;(void)size;pn_free(ptr);}
void jpeg_free_large(j_common_ptr cinfo,void *ptr,size_t size){jpeg_free_small(cinfo,ptr,size);}
/// 全部系数能放下时照旧报告全部余量；放不下时只给条带缓冲很小的份额，其余留给稀疏后备存储。
/// Report the full headroom when all coefficients fit; otherwise grant only a small share to strip buffers, leaving the rest for the sparse backing store.
#define STRIP_RESERVE (192u*1024u) ///< 放得下判断之外，为扫描行/颜色转换等留的余量 / Headroom kept for scanline/color buffers beyond the fit check
size_t jpeg_mem_available(j_common_ptr cinfo,size_t minimum,size_t maximum,size_t allocated){
    (void)cinfo;(void)allocated;
    size_t free_bytes=pn_pool_available(active_pool);
    if(maximum<=free_bytes && free_bytes-maximum>=STRIP_RESERVE)return free_bytes;
    size_t strip=free_bytes/8u;return strip>minimum?strip:minimum;
}

/* 稀疏后备存储：按64块分组，每组独立分配；组内每块=8字节非零掩码(自然序)+非零系数int16。未写过的组读回为零。
 * Sparse backing store: groups of 64 blocks, each allocated separately; each block = 8-byte nonzero mask (natural order) + nonzero int16 coefficients. Never-written groups read back as zero. */
#define GROUP_BLOCKS 64u
#define BLOCK_BYTES ((long)sizeof(JBLOCK))
#define PACKED_MAX (GROUP_BLOCKS*(sizeof(JBLOCK)+8u))
typedef struct {
    uint8_t *ptr; ///< 组内容 / Group payload
    uint16_t len,cap; ///< 有效字节和容量 / Payload length and capacity
} packed_group_t;
typedef struct {
    size_t groups; ///< 分组数 / Group count
    packed_group_t *data; ///< 压缩组 / Packed groups
    uint8_t *scratch; ///< 完整合并工作区 / Whole-group merge buffer
    pn_profile_jpeg_t *stats; ///< 全分量共享容量与诊断 / Shared accounting across components
} sparse_t;
#define EXTRA_LIMIT (96u*1024u)
_Static_assert(DCTSIZE2==64 && sizeof(JCOEF)==2,"JPEG coefficient format");
// 按两段32位掩码一次编码，只写非零系数，避免在S3上逐位移动64位整数。
// Encode once using two 32-bit masks. Avoid variable-width 64-bit shifts on the S3.
static uint8_t *encode_block(const uint8_t *src,uint8_t *out){
    uint32_t masks[2]={0};uint8_t *at=out+8;
    for(unsigned k=0;k<DCTSIZE2;k+=2){
        uint32_t pair;memcpy(&pair,src+k*sizeof(JCOEF),sizeof pair);
        if(!pair)continue;
        for(unsigned i=k;i<k+2;i++){
            JCOEF v;memcpy(&v,src+i*sizeof v,sizeof v);
            if(!v)continue;
            masks[i/32]|=UINT32_C(1)<<(i%32);
            memcpy(at,&v,sizeof v);at+=sizeof v;
        }
    }
    memcpy(out,masks,8);return at;
}
// 跳过未请求的块，读取时只展开掩码中置位的位置。/ Skip untouched blocks and expand only set bits.
static const uint8_t *read_block(j_common_ptr cinfo,const uint8_t *src,const uint8_t *end,uint8_t *out){
    if(end-src<8)ERREXIT(cinfo,JERR_BAD_ALLOC_CHUNK);
    uint32_t masks[2];memcpy(masks,src,8);src+=8;
    size_t payload=sizeof(JCOEF)*(__builtin_popcount(masks[0])+__builtin_popcount(masks[1]));
    if(payload>(size_t)(end-src))ERREXIT(cinfo,JERR_BAD_ALLOC_CHUNK);
    if(!out)return src+payload;
    JBLOCK block={0};
    for(unsigned h=0;h<2;h++){
        for(uint32_t bits=masks[h];bits;bits&=bits-1){
            unsigned i=h*32+(unsigned)__builtin_ctz(bits);
            memcpy(&block[i],src,sizeof(JCOEF));src+=sizeof(JCOEF);
        }
    }
    memcpy(out,block,sizeof block);return src;
}
// 部分覆盖直接保留旧压缩前后缀，未写入过的块等价于全零掩码。
// Preserve encoded prefixes and suffixes on partial writes. Unwritten blocks have empty masks.
static void transfer(j_common_ptr cinfo,backing_store_ptr info,void *buffer,long offset,long count,bool write){
    sparse_t *s=(sparse_t *)info->temp_file;uint8_t *bytes=buffer;
    if(offset<0 || count<0 || offset%BLOCK_BYTES || count%BLOCK_BYTES)ERREXIT(cinfo,JERR_BAD_ALLOC_CHUNK);
    size_t first=(size_t)(offset/BLOCK_BYTES),blocks=(size_t)(count/BLOCK_BYTES);
    while(blocks){
        size_t group=first/GROUP_BLOCKS,within=first%GROUP_BLOCKS,take=GROUP_BLOCKS-within;if(take>blocks)take=blocks;
        if(group>=s->groups)ERREXIT(cinfo,JERR_BAD_ALLOC_CHUNK);
        pn_profile_jpeg_t *stats=s->stats;
        if(stats){if(write)stats->write_blocks+=take;else stats->read_blocks+=take;}
        packed_group_t *g=&s->data[group];
        uint8_t *old=g->ptr;const uint8_t *cursor=old,*end=old?old+g->len:NULL;
        if(old)for(size_t i=0;i<within;i++)cursor=read_block(cinfo,cursor,end,NULL);
        if(write){
            size_t prefix=old?(size_t)(cursor-old):within*8;
            if(old)memcpy(s->scratch,old,prefix);else memset(s->scratch,0,prefix);
            uint8_t *next=s->scratch+prefix;
            for(size_t i=0;i<take;i++)next=encode_block(bytes+i*sizeof(JBLOCK),next);
            if(within+take<GROUP_BLOCKS){
                size_t suffix=(GROUP_BLOCKS-within-take)*8;
                if(old){
                    for(size_t i=0;i<take;i++)cursor=read_block(cinfo,cursor,end,NULL);
                    suffix=(size_t)(end-cursor);
                    if(suffix>PACKED_MAX-(size_t)(next-s->scratch))ERREXIT(cinfo,JERR_BAD_ALLOC_CHUNK);
                    memcpy(next,cursor,suffix);
                }else memset(next,0,suffix);
                next+=suffix;
            }
            size_t need=(size_t)(next-s->scratch);
            // 仅完整合并后才判零，尾组空块也有掩码。/ Only test after merging, including padded masks in the last group.
            size_t cap=g->cap,len=g->len;
            // 先扣除其他组已用的冗余，缩小时也不可突破整图上限。/ Charge other groups first, including when a group shrinks.
            size_t other=stats?stats->cap-stats->len-(cap-len):0;
            size_t credit=stats && stats->extra_budget>other?stats->extra_budget-other:0;
            if(need==GROUP_BLOCKS*8u){
                if(stats){stats->zero++;if(old)stats->freed++;}
                pn_free(old);*g=(packed_group_t){0};need=0;
            }else if(need<=cap && cap-need<=credit){
                if(stats)stats->reuse++;
            }else{
                // 余量仅供漫画扩容，不逐出工作集，精确分配成功前保留旧组。
                // Optional growth is comic-only and non-evicting. Preserve the old group until allocation succeeds.
                size_t grow=(need+127u)&~(size_t)127u;
                uint8_t *fresh=NULL;
                if(old && need>cap && grow>need && grow-need<=credit && pn_pool_available(active_pool)>=1024u*1024u+grow)
                    fresh=pn_alloc_optional(active_pool,PN_MEM_IMAGE,grow);
                if(!fresh){grow=need;fresh=pn_alloc(active_pool,need);}
                if(!fresh)ERREXIT1(cinfo,JERR_OUT_OF_MEMORY,0);
                if(stats){if(old){stats->grow++;stats->freed++;}else stats->created++;}
                pn_free(old);g->ptr=fresh;g->cap=(uint16_t)grow;
            }
            if(need)memcpy(g->ptr,s->scratch,need);
            g->len=(uint16_t)need;
            if(stats){
                stats->len=stats->len-len+need;stats->cap=stats->cap-cap+g->cap;
                if(stats->len>stats->peak_len)stats->peak_len=stats->len;
                if(stats->cap>stats->peak_cap)stats->peak_cap=stats->cap;
            }
        }else if(old){
            for(size_t i=0;i<take;i++)cursor=read_block(cinfo,cursor,end,bytes+i*sizeof(JBLOCK));
        }else memset(bytes,0,take*sizeof(JBLOCK));
        bytes+=take*sizeof(JBLOCK);first+=take;blocks-=take;
    }
}
static void sparse_read(j_common_ptr cinfo,backing_store_ptr info,void *buffer,long offset,long count){transfer(cinfo,info,buffer,offset,count,false);}
static void sparse_write(j_common_ptr cinfo,backing_store_ptr info,void *buffer,long offset,long count){transfer(cinfo,info,buffer,offset,count,true);}
static void sparse_close(j_common_ptr cinfo,backing_store_ptr info){
    (void)cinfo;sparse_t *s=(sparse_t *)info->temp_file;if(!s)return;
    if(s->data)for(size_t i=0;i<s->groups;i++){
        packed_group_t *g=&s->data[i];
        if(s->stats && g->ptr){s->stats->freed++;s->stats->len-=g->len;s->stats->cap-=g->cap;}
        pn_free(g->ptr);
    }
    pn_free(s->data);pn_free(s->scratch);pn_free(s);info->temp_file=NULL;
}
void jpeg_open_backing_store(j_common_ptr cinfo,backing_store_ptr info,long size){
    if(size<=0 || size%BLOCK_BYTES)ERREXIT1(cinfo,JERR_OUT_OF_MEMORY,0);
    if(active_stats && active_stats->extra_budget>EXTRA_LIMIT)active_stats->extra_budget=EXTRA_LIMIT;
    size_t blocks=(size_t)(size/BLOCK_BYTES),groups=(blocks+GROUP_BLOCKS-1)/GROUP_BLOCKS;
    sparse_t *s=pn_alloc(active_pool,sizeof *s);if(!s)ERREXIT1(cinfo,JERR_OUT_OF_MEMORY,0);
    *s=(sparse_t){groups,pn_alloc(active_pool,groups*sizeof *s->data),pn_alloc(active_pool,PACKED_MAX),active_stats};
    info->temp_file=(FILE *)(void *)s;info->read_backing_store=sparse_read;info->write_backing_store=sparse_write;info->close_backing_store=sparse_close;
    if(s->data)memset(s->data,0,groups*sizeof *s->data);
    if(!s->data || !s->scratch){sparse_close(cinfo,info);ERREXIT1(cinfo,JERR_OUT_OF_MEMORY,0);}
}
long jpeg_mem_init(j_common_ptr cinfo){(void)cinfo;return 0;}
void jpeg_mem_term(j_common_ptr cinfo){(void)cinfo;}
