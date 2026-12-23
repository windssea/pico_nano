// SPDX-License-Identifier: Apache-2.0
// 直接核对内部比例和稀疏存储，不增加产品测试接口。/ Inspect scale and storage without product test hooks.
#include "../../components/pn_image/pn_jpeg.c"
#include "jmemsys.h"
#include <assert.h>
#include <stdlib.h>

static bool deny,reject_sums;
void *__real_pn_alloc_tagged(pn_pool_t *,pn_memory_tag_t,size_t);
void *__wrap_pn_alloc_tagged(pn_pool_t *pool,pn_memory_tag_t tag,size_t size){
    if(reject_sums && tag==PN_MEM_IMAGE && size==64*sizeof(uint32_t)){reject_sums=false;return NULL;}
    return __real_pn_alloc_tagged(pool,tag,size);
}
static void *allocate_test(void *ctx,size_t n){(void)ctx;return deny?NULL:malloc(n);}
static void release_test(void *ctx,void *p){(void)ctx;free(p);}
static void sparse_test(void){
    static pn_pool_t pool;
    pn_pool_init(&pool,4096u*1024u,allocate_test,release_test,NULL);
    static decoder_t d;
    d.jpeg.err=jpeg_std_error(&d.error);d.error.error_exit=fatal;d.jpeg.client_data=&d;
    j_common_ptr c=(j_common_ptr)&d.jpeg;
    static struct backing_store_struct b;
    static pn_profile_jpeg_t stats;
    stats.extra_budget=96*1024;
    assert(!pn_jpeg_memory_scope(&pool) && !pn_jpeg_stats_scope(&stats));
    static JBLOCK in[64],out[64];
    jpeg_open_backing_store(c,&b,sizeof in);
    in[0][63]=-11;in[63][0]=123;
    b.write_backing_store(c,&b,in,0,sizeof in);
    size_t attempts=pool.attempts;
    b.write_backing_store(c,&b,in+1,sizeof(JBLOCK),62*sizeof(JBLOCK));
    assert(attempts==pool.attempts && stats.reuse);
    b.read_backing_store(c,&b,out,0,sizeof out);assert(!memcmp(in,out,sizeof in));
    in[0][63]=0;b.write_backing_store(c,&b,in,0,sizeof(JBLOCK));
    b.read_backing_store(c,&b,out,0,sizeof out);assert(!memcmp(in,out,sizeof in));
    in[0][4]=20;in[0][5]=15;pool.fail_at=pool.attempts+1;
    b.write_backing_store(c,&b,in,0,sizeof in);
    assert(stats.cap==stats.len && stats.len==518);
    in[1][1]=-1;
    if(!setjmp(d.jump)){
        deny=true;b.write_backing_store(c,&b,in,0,sizeof in);assert(0);
    }
    deny=false;assert(d.status==PN_NO_MEMORY && stats.len==518);
    in[1][1]=0;b.read_backing_store(c,&b,out,0,sizeof out);assert(!memcmp(in,out,sizeof in));
    in[1][1]=1;b.write_backing_store(c,&b,in,0,sizeof in);assert(stats.cap>stats.len);
    memset(in,0,sizeof in);b.write_backing_store(c,&b,in,0,sizeof in);
    assert(!stats.cap && !stats.len && stats.zero);
    b.read_backing_store(c,&b,out,0,sizeof out);assert(!memcmp(in,out,sizeof in));
    b.close_backing_store(c,&b);
    // 两个后备数组共享全图上限。/ Two backing arrays share one image-wide ceiling.
    struct backing_store_struct more[2];
    for(int i=0;i<2;i++){
        jpeg_open_backing_store(c,&more[i],600*sizeof in);
        for(int k=0;k<600;k++){
            memset(in,0,sizeof in);in[0][0]=1;
            more[i].write_backing_store(c,&more[i],in,k*sizeof in,sizeof in);
            in[0][1]=1;more[i].write_backing_store(c,&more[i],in,k*sizeof in,sizeof in);
            assert(stats.cap-stats.len<=96*1024);
        }
    }
    assert(stats.cap-stats.len>95*1024);
    for(int i=0;i<2;i++)more[i].close_backing_store(c,&more[i]);
    assert(!stats.cap && !stats.len);
    pn_jpeg_stats_scope(NULL);pn_jpeg_memory_scope(NULL);
    assert(!pool.used && !pool.live);
}
static pn_status_t feed(void *ctx,uint8_t *out,size_t cap,size_t *n){
    *n=fread(out,1,cap,ctx);return *n?PN_OK:PN_EMPTY;
}
static uint8_t pixels[192*256],raw[192*256],reference[192*256];
static void decode_gray(const char *path,unsigned n,int mode,size_t budget,bool product){
    pn_pool_t pool;pn_pool_init(&pool,budget,NULL,NULL,NULL);if(product)pn_pool_product_budget(&pool);
    FILE *f=fopen(path,"rb");assert(f);
    pn_frame_t frame;assert(pn_frame_bind(&frame,pixels,sizeof pixels,192,256));pn_frame_clear(&frame,15);
    int w=(65*n+7)/8,h=(49*n+7)/8;
    if(mode==1){w++;h++;}
    if(mode==3 || mode==4){w--;h--;}
    if(mode==5){w=184;h=250;}
    pn_image_rect_t r={mode==2?-1:3,5,w,h};
    pn_image_input_t input={f,feed};pn_jpeg_job_t job={0};
    assert(pn_jpeg_job_begin(&job,&pool,&input,&frame,r)==PN_OK);
    bool opaque=false;
    pn_tone_t tone={.raw=raw,.width=w,.height=h,.opaque_area=&opaque};
    for(unsigned i=0;i<256;i++)tone.lut[i]=i;
    memset(raw,0,sizeof raw);
    pn_jpeg_job_tone(&job,&tone);pn_jpeg_job_fast_gray(&job,true);
    pn_jpeg_info_t info;pn_status_t s;
    assert(pn_jpeg_job_step(&job,&info)==PN_BUSY);
    jpeg_job_t *j=job.impl;
    if(mode!=5)assert(j->d.jpeg.scale_num==n && j->d.jpeg.scale_denom==8);
    // 仅拒绝面积累加行。/ Reject just the accumulation row.
    reject_sums=mode==3;
    do{s=pn_jpeg_job_step(&job,&info);}while(s==PN_BUSY);
    assert(s==PN_OK && !job.impl && !pool.live && !pool.used);
    assert(!fclose(f) && !reject_sums);
    if(mode==0 || mode==4 || mode==5){
        assert(opaque);
        for(int y=0;y<h;y++)for(int x=0;x<w;x++)
            assert(pn_frame_get(&frame,x+3,y+5)==pn_tone_shade(&tone,raw[y*w+x],x,y,false));
    }else assert(!opaque);
}
int main(int argc,char **argv){
    assert(argc==12);sparse_test();
    for(int i=1;i<=10;i++){
        for(unsigned n=1;n<=8;n++)decode_gray(argv[i],n,0,3u<<20,false);
        for(int mode=1;mode<=4;mode++)decode_gray(argv[i],8,mode,3u<<20,false);
    }
    decode_gray(argv[11],0,5,12u<<20,false);memcpy(reference,pixels,sizeof pixels);
    const size_t sizes[]={3u<<20,4u<<20,5891448u};
    for(unsigned i=0;i<3;i++)for(int product=0;product<2;product++){
        decode_gray(argv[11],0,5,sizes[i],product);assert(!memcmp(reference,pixels,sizeof pixels));
    }
    return 0;
}
