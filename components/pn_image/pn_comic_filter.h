// SPDX-License-Identifier: Apache-2.0
// 漫画面积缩放只保留一行累加值。/ Area resampling retains one row of accumulators.
#pragma once
static uint32_t *comic_sums(pn_pool_t *pool,const pn_frame_t *f,pn_image_rect_t r,unsigned w,unsigned h){
    if(r.x<0 || r.y<0 || r.x>f->width-r.width || r.y>f->height-r.height ||
       w<(unsigned)r.width || h<(unsigned)r.height || (w==(unsigned)r.width && h==(unsigned)r.height))return NULL;
    size_t bytes=(size_t)r.width*sizeof(uint32_t);
    uint32_t *sums=pn_alloc_tagged(pool,PN_MEM_IMAGE,bytes);
    if(sums)memset(sums,0,bytes);
    return sums;
}
static void comic_row(const pn_tone_t *tone,uint32_t *sums,pn_frame_t *f,pn_image_rect_t r,const uint8_t *row,
                      unsigned channels,unsigned w,unsigned h,unsigned sy,bool enhance){
    unsigned dw=(unsigned)r.width,dh=(unsigned)r.height;
    unsigned dy=sy*dh/h,tail=(sy+1)*dh,edge=(dy+1)*h;
    unsigned overlap=tail>edge?tail-edge:0;
    // 灰度行顺序累加完整像素，仅在列边界拆分权重。/ Sum whole gray pixels sequentially, splitting weights only at column edges.
    unsigned sx_gray=0,remaining=dw;
    for(unsigned x=0;x<dw;x++){
        unsigned total=0;
        if(channels==1){
            total=row[sx_gray++]*remaining;
            unsigned rest=w-remaining,whole=0;
            while(rest>=dw){whole+=row[sx_gray++];rest-=dw;}
            total+=whole*dw;
            if(rest)total+=row[sx_gray]*rest;
            remaining=dw-rest;
        }else{
            unsigned left=x*w,right=left+w;
            for(unsigned sx=left/dw;left<right;sx++){
                const uint8_t *p=row+sx*channels;
                unsigned gray=(77u*p[0]+150u*p[1]+29u*p[2]+128u)/256u;
                if(channels==4 && p[3]!=255){
                    unsigned bg=pn_frame_get(f,r.x+(int)x,r.y+(int)dy)*17u;
                    gray=(gray*p[3]+bg*(255u-p[3])+127u)/255u;
                }
                unsigned end=(sx+1)*dw;
                if(end>right)end=right;
                total+=gray*(end-left);
                left=end;
            }
        }
        unsigned value=(total+w/2)/w;
        sums[x]+=value*(dh-overlap);
        if(tail>=edge){
            unsigned gray=(sums[x]+h/2)/h;
            if(tone && tone->capture_only)pn_tone_raw_put(tone,x,dy,(uint8_t)gray);
            else pn_frame_pixel(f,r.x+(int)x,r.y+(int)dy,(uint8_t)pn_tone_shade(tone,gray,x,dy,enhance));
            sums[x]=value*overlap;
        }
    }
}
