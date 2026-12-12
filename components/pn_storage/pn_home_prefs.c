/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：主页个性化偏好A/B存储，版本5追加样式字节，版本6启用隐藏横幅文字位。
 * English: Home personalization A/B journal; v5 appends a style byte and v6 enables the banner text hiding bit.
 */
#include "pn_home_prefs.h"
#include "pn_crc32.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#define BANNER_HIDE_TEXT_FLAG 0x40u
#define PAYLOAD_SIZE (8+PN_HOME_HEADER_MAX+PN_HOME_BANNER_MAX)
_Static_assert(PAYLOAD_SIZE+1<=PN_JOURNAL_PAYLOAD_MAX,"pn_home_prefs exceeds journal payload");
static bool valid_header(const char *s,size_t len){
    if(len>=PN_HOME_HEADER_MAX)return false;
    for(size_t i=0;i<len;i++){unsigned char c=(unsigned char)s[i];if(c<32 || c==127)return false;}
    return true;
}
static bool valid_banner(const char *s,size_t len){
    if(len>=PN_HOME_BANNER_MAX)return false;
    if(!len)return true;
    if(s[0]=='.')return false;
    for(size_t i=0;i<len;i++){unsigned char c=(unsigned char)s[i];if(c<32 || c==127 || c=='/' || c=='\\')return false;}
    return true;
}
pn_home_prefs_t pn_home_prefs_default(void){return (pn_home_prefs_t){0};}
uint8_t pn_home_banner_shade(uint8_t pixel,uint8_t depth){
    unsigned px=pixel&15u;
    unsigned wash=depth==PN_HOME_BANNER_DEPTH_LIGHT?12u:depth==PN_HOME_BANNER_DEPTH_DARK?4u:depth==PN_HOME_BANNER_DEPTH_RAW?0u:8u;
    if(!wash)return (uint8_t)px;
    unsigned blended=(px*(16u-wash)+15u*wash+8u)/16u;
    return (uint8_t)(blended>15u?15u:blended);
}
const char *pn_home_banner_depth_label(uint8_t depth){
    switch(depth){
        case PN_HOME_BANNER_DEPTH_LIGHT:return "浅";
        case PN_HOME_BANNER_DEPTH_DARK:return "深";
        case PN_HOME_BANNER_DEPTH_RAW:return "原图";
        default:return "标准";
    }
}
pn_status_t pn_home_prefs_files(pn_journal_files_t *f,pn_media_t *m,const pn_media_lease_t *l,const char *root,pn_journal_io_t *io){
    if(!f || !m || !l || !root || !*root || !io)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];
    int n=snprintf(a,sizeof a,"%s/home_prefs.a",root);if(n<0 || (size_t)n>=sizeof a)return PN_LIMIT;
    n=snprintf(b,sizeof b,"%s/home_prefs.b",root);if(n<0 || (size_t)n>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(f,m,l,a,b,io);
}
pn_status_t pn_home_prefs_load(const pn_journal_io_t *io,pn_home_prefs_t *out){
    if(!io || !out)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size<8 || memcmp(r.payload,"PNHM",4))return PN_CORRUPT;
    uint8_t version=r.payload[4],flags=r.payload[7],size=flags,depth=0,banner_depth=0;
    if(version<1 || version>6)return PN_UNSUPPORTED;
    if(r.size!=PAYLOAD_SIZE+(version>=5))return PN_CORRUPT;
    if(version==3){depth=flags>>4;size=flags&15u;}
    else if(version>=4){
        if(flags&(version==6?0x80u:0xc0u))return PN_UNSUPPORTED;
        size=flags&3u;banner_depth=(flags>>2)&3u;depth=(flags>>4)&3u;
    }
    if((version==1 && flags) || size>2 || depth>2)return PN_UNSUPPORTED;
    uint8_t styles=version>=5?r.payload[PAYLOAD_SIZE]:0;
    if((styles>>2)>=PN_HOME_RHYTHM_COUNT)return PN_UNSUPPORTED;
    size_t hlen=r.payload[5],blen=r.payload[6];
    if(!valid_header((const char *)r.payload+8,hlen) || !valid_banner((const char *)r.payload+8+PN_HOME_HEADER_MAX,blen))return PN_CORRUPT;
    pn_home_prefs_t v={.ui_size=size,.ui_depth=depth,.banner_depth=banner_depth,.banner_hide_text=version==6 && (flags&BANNER_HIDE_TEXT_FLAG),.recent_style=styles&3u,.rhythm=styles>>2};
    if(hlen)memcpy(v.header,r.payload+8,hlen);
    if(blen)memcpy(v.banner,r.payload+8+PN_HOME_HEADER_MAX,blen);
    *out=v;return PN_OK;
}
static size_t bounded_len(const char *s,size_t limit){size_t n=0;while(n<limit && s[n])n++;return n;}
pn_status_t pn_home_prefs_save(const pn_journal_io_t *io,const pn_home_prefs_t *prefs){
    if(!io || !prefs || prefs->ui_size>2 || prefs->ui_depth>2 || prefs->banner_depth>PN_HOME_BANNER_DEPTH_RAW ||
       prefs->recent_style>=PN_HOME_RECENT_COUNT || prefs->rhythm>=PN_HOME_RHYTHM_COUNT)return PN_INVALID;
    size_t hlen=bounded_len(prefs->header,PN_HOME_HEADER_MAX),blen=bounded_len(prefs->banner,PN_HOME_BANNER_MAX);
    if(!valid_header(prefs->header,hlen) || !valid_banner(prefs->banner,blen))return PN_INVALID;
    uint8_t data[PAYLOAD_SIZE+1]={0};
    bool extended=prefs->banner_hide_text || prefs->recent_style || prefs->rhythm;
    memcpy(data,"PNHM",4);data[4]=prefs->banner_hide_text?6:extended?5:prefs->banner_depth?4:prefs->ui_depth?3:prefs->ui_size?2:1;
    data[7]=(uint8_t)((prefs->ui_depth<<4)|(prefs->banner_depth<<2)|prefs->ui_size);
    if(prefs->banner_hide_text)data[7]|=BANNER_HIDE_TEXT_FLAG;
    data[5]=(uint8_t)hlen;data[6]=(uint8_t)blen;
    if(hlen)memcpy(data+8,prefs->header,hlen);
    if(blen)memcpy(data+8+PN_HOME_HEADER_MAX,prefs->banner,blen);
    data[PAYLOAD_SIZE]=(uint8_t)(prefs->recent_style|(prefs->rhythm<<2));
    return pn_journal_save(io,data,PAYLOAD_SIZE+extended);
}
pn_status_t pn_home_prefs_load_dir(pn_media_t *state_media,const char *state_dir,pn_home_prefs_t *out){
    if(!state_media || !state_dir || !*state_dir || !out)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(state_media,PN_MEDIA_READ,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;pn_home_prefs_t value=pn_home_prefs_default();
    status=pn_home_prefs_files(&files,state_media,&lease,state_dir,&io);
    if(status==PN_OK)status=pn_home_prefs_load(&io,&value);
    (void)pn_media_release(state_media,&lease);
    if(status==PN_EMPTY){value=pn_home_prefs_default();status=PN_OK;}
    if(status==PN_OK)*out=value;
    return status;
}
pn_status_t pn_home_prefs_save_dir(pn_media_t *state_media,const char *state_dir,const pn_home_prefs_t *prefs){
    if(!state_media || !state_dir || !*state_dir || !prefs)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(state_media,PN_MEDIA_WRITE,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;
    status=pn_home_prefs_files(&files,state_media,&lease,state_dir,&io);
    if(status==PN_OK)status=pn_home_prefs_save(&io,prefs);
    (void)pn_media_release(state_media,&lease);
    return status;
}
#define BANNER_CACHE_HDR 168u
#define BANNER_CACHE_VER 2u ///< v2 缓存未浅化的原始 4bpp 灰阶，由绘制阶段按深浅档位实时混白 / v2 caches raw 4bpp grayscale for live render-time shading
static void put_u32(uint8_t *p,uint32_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);}
static uint32_t get_u32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
pn_status_t pn_home_banner_cache_save(pn_media_t *state_media,const char *state_dir,const char *banner_name,const uint8_t *pixels,size_t bytes){
    if(!state_media || !state_dir || !*state_dir || !banner_name || !*banner_name || !pixels || !bytes)return PN_INVALID;
    size_t nlen=bounded_len(banner_name,PN_HOME_BANNER_MAX);
    if(!nlen || nlen>=PN_HOME_BANNER_MAX)return PN_INVALID;
    char path[PN_JOURNAL_PATH_MAX],tmp[PN_JOURNAL_PATH_MAX];
    if((size_t)snprintf(path,sizeof path,"%s/home_banner.raw",state_dir)>=sizeof path || (size_t)snprintf(tmp,sizeof tmp,"%s/home_banner.tmp",state_dir)>=sizeof tmp)return PN_LIMIT;
    pn_media_lease_t lease={0};pn_status_t st=pn_media_acquire(state_media,PN_MEDIA_WRITE,&lease);
    if(st!=PN_OK)return st;
    uint8_t hdr[BANNER_CACHE_HDR]={0};
    memcpy(hdr,"PNHB",4);put_u32(hdr+4,BANNER_CACHE_VER);put_u32(hdr+8,(uint32_t)bytes);
    memcpy(hdr+16,banner_name,nlen);
    uint32_t crc=pn_crc32_update(0u,hdr+16,PN_HOME_BANNER_MAX);
    crc=pn_crc32_update(crc,pixels,bytes);
    put_u32(hdr+12,crc);
    FILE *f=fopen(tmp,"wb");
    if(!f)st=PN_IO;
    else{
        bool ok=fwrite(hdr,1,sizeof hdr,f)==sizeof hdr && fwrite(pixels,1,bytes,f)==bytes && fflush(f)==0;
        if(fclose(f)!=0)ok=false;
        if(!ok){(void)remove(tmp);st=PN_IO;}
        else{
            (void)remove(path);
            if(rename(tmp,path)!=0){(void)remove(tmp);st=PN_IO;}
        }
    }
    (void)pn_media_release(state_media,&lease);
    return st;
}
pn_status_t pn_home_banner_cache_load(pn_media_t *state_media,const char *state_dir,const char *banner_name,uint8_t *pixels,size_t bytes){
    if(!state_media || !state_dir || !*state_dir || !banner_name || !*banner_name || !pixels || !bytes)return PN_INVALID;
    size_t nlen=bounded_len(banner_name,PN_HOME_BANNER_MAX);
    if(!nlen || nlen>=PN_HOME_BANNER_MAX)return PN_INVALID;
    char path[PN_JOURNAL_PATH_MAX];
    if((size_t)snprintf(path,sizeof path,"%s/home_banner.raw",state_dir)>=sizeof path)return PN_LIMIT;
    pn_media_lease_t lease={0};pn_status_t st=pn_media_acquire(state_media,PN_MEDIA_READ,&lease);
    if(st!=PN_OK)return st;
    FILE *f=fopen(path,"rb");
    if(!f){(void)pn_media_release(state_media,&lease);return PN_EMPTY;}
    uint8_t hdr[BANNER_CACHE_HDR];
    bool ok=fread(hdr,1,sizeof hdr,f)==sizeof hdr && !memcmp(hdr,"PNHB",4) && get_u32(hdr+4)==BANNER_CACHE_VER && get_u32(hdr+8)==(uint32_t)bytes && !strncmp((const char *)hdr+16,banner_name,PN_HOME_BANNER_MAX) && fread(pixels,1,bytes,f)==bytes;
    (void)fclose(f);
    (void)pn_media_release(state_media,&lease);
    if(!ok)return PN_EMPTY;
    uint32_t crc=pn_crc32_update(0u,hdr+16,PN_HOME_BANNER_MAX);
    crc=pn_crc32_update(crc,pixels,bytes);
    return crc==get_u32(hdr+12)?PN_OK:PN_EMPTY;
}
void pn_home_banner_cache_clear(pn_media_t *state_media,const char *state_dir){
    if(!state_media || !state_dir || !*state_dir)return;
    char path[PN_JOURNAL_PATH_MAX];
    if((size_t)snprintf(path,sizeof path,"%s/home_banner.raw",state_dir)>=sizeof path)return;
    pn_media_lease_t lease={0};
    if(pn_media_acquire(state_media,PN_MEDIA_WRITE,&lease)==PN_OK){(void)remove(path);(void)pn_media_release(state_media,&lease);}
}
