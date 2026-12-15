/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：有界A/B记录与文件适配；调用方提供稳定路径和有效租约。
 * English: bounded A/B records and file adapter; caller provides stable paths and valid leases.
 * 冻结：不格式化、不创建目录；owner串行使用，路径不可指向同一文件。
 * Frozen: no formatting or directory creation; serialized owner calls, distinct backing files.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_journal.h"
#include "pn_profile.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static uint32_t crc32(const uint8_t *data, size_t size) {
    uint32_t crc=UINT32_MAX;
    for (size_t i=0;i<size;i++) {
        crc^=data[i];
        for (unsigned bit=0;bit<8;bit++) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}
static uint64_t get_le(const uint8_t *p, unsigned n) {
    uint64_t v=0;
    for (unsigned i=0;i<n;i++) v|=(uint64_t)p[i]<<(8*i);
    return v;
}
static void put_le(uint8_t *p, uint64_t v, unsigned n) {
    for (unsigned i=0;i<n;i++) p[i]=(uint8_t)(v>>(8*i));
}
static pn_status_t decode(const uint8_t *data, size_t n, pn_record_t *r) {
    if (n<20 || n>PN_JOURNAL_RECORD_MAX || memcmp(data,"PNJR",4)!=0) return PN_CORRUPT;
    if (get_le(data+4,2)!=1) return PN_UNSUPPORTED;
    size_t size=(size_t)get_le(data+6,2);
    if (size>PN_JOURNAL_PAYLOAD_MAX || n!=20+size || get_le(data+8,8)==0 ||
        get_le(data+16+size,4)!=crc32(data,16+size)) return PN_CORRUPT;
    memset(r,0,sizeof *r); r->size=size; r->sequence=get_le(data+8,8);
    memcpy(r->payload,data+16,size); return PN_OK;
}
static pn_status_t latest(const pn_journal_io_t *io, pn_record_t *out, unsigned *slot) {
    if (!io || !io->read || !out || !slot) return PN_INVALID;
    pn_record_t records[2]; pn_status_t state[2];
    uint8_t bytes[PN_JOURNAL_RECORD_MAX];
    for (unsigned i=0;i<2;i++) {
        size_t n=0; state[i]=io->read(io->ctx,i,bytes,sizeof bytes,&n);
        if (state[i]==PN_OK) state[i]=decode(bytes,n,&records[i]);
        if (state[i]!=PN_OK && state[i]!=PN_EMPTY && state[i]!=PN_CORRUPT) return state[i];
    }
    if (state[0]!=PN_OK && state[1]!=PN_OK)
        return state[0]==PN_EMPTY && state[1]==PN_EMPTY ? PN_EMPTY : PN_CORRUPT;
    unsigned pick=state[0]==PN_OK ? 0:1;
    if (state[0]==PN_OK && state[1]==PN_OK) {
        if (records[0].sequence==records[1].sequence &&
            (records[0].size!=records[1].size || memcmp(records[0].payload,records[1].payload,records[0].size)!=0)) return PN_CORRUPT;
        if (records[1].sequence>records[0].sequence) pick=1;
    }
    *out=records[pick]; *slot=pick; return PN_OK;
}
pn_status_t pn_journal_load(const pn_journal_io_t *io, pn_record_t *record) {
    unsigned slot=0; return latest(io,record,&slot);
}
pn_status_t pn_journal_save(const pn_journal_io_t *io, const uint8_t *payload, size_t size) {
    return pn_journal_save_tagged(io,payload,size,0);
}
pn_status_t pn_journal_save_tagged(const pn_journal_io_t *io, const uint8_t *payload, size_t size, uint32_t tag) {
    if (!io || !io->read || !io->write_sync || (!payload && size)) return PN_INVALID;
    if (size>PN_JOURNAL_PAYLOAD_MAX) return PN_LIMIT;
    pn_record_t old; unsigned active=1; pn_status_t status=latest(io,&old,&active);
    if (status!=PN_OK && status!=PN_EMPTY) return status;
    if (status==PN_OK && old.sequence==UINT64_MAX) return PN_LIMIT;
    uint64_t sequence=status==PN_OK ? old.sequence+1:1;
    // 同一 A/B 事务内保存标记，越界时不得覆盖旧槽。 / Keep tags in the same A/B transaction and reject overflow before writing.
    if (tag) {
        if (sequence<UINT64_C(0x4000000000000000)) sequence=UINT64_C(0x4000000000000000);
        uint64_t next=(sequence & ~UINT64_C(0xffffffff)) | tag;
        if (next<sequence) {
            if (next>UINT64_MAX-(UINT64_C(1)<<32)) return PN_LIMIT;
            next+=UINT64_C(1)<<32;
        }
        sequence=next;
    }
    uint8_t bytes[PN_JOURNAL_RECORD_MAX]={0};
    memcpy(bytes,"PNJR",4); put_le(bytes+4,1,2); put_le(bytes+6,size,2); put_le(bytes+8,sequence,8);
    if (size) memcpy(bytes+16,payload,size);
    put_le(bytes+16+size,crc32(bytes,16+size),4);
    unsigned target=1-active; status=io->write_sync(io->ctx,target,bytes,size+20);
    if (status!=PN_OK) return status;
    uint8_t check[PN_JOURNAL_RECORD_MAX]; size_t n=0;
    status=io->read(io->ctx,target,check,sizeof check,&n);
    if (status!=PN_OK) return status;
    if (n!=size+20 || memcmp(bytes,check,n)!=0) return PN_CORRUPT;
    return PN_OK;
}
static pn_status_t allowed(pn_journal_files_t *files, bool writing) {
    pn_status_t s=pn_media_validate(files->media,&files->lease);
    if (s!=PN_OK) return s;
    if (files->lease.access==PN_MEDIA_USB || (writing && files->lease.access!=PN_MEDIA_WRITE)) return PN_INVALID;
    return PN_OK;
}
static pn_status_t file_read_impl(void *ctx, unsigned slot, uint8_t *out, size_t cap, size_t *size) {
    pn_journal_files_t *files=ctx; pn_status_t s=allowed(files,false);
    if (s!=PN_OK) return s;
    FILE *f=fopen(files->paths[slot],"rb");
    if (!f) return errno==ENOENT ? PN_EMPTY:PN_IO;
    size_t n=fread(out,1,cap,f); int extra=fgetc(f);
    bool error=ferror(f)!=0; if (fclose(f)!=0) error=true;
    s=allowed(files,false); if (s!=PN_OK) return s;
    if (error) return PN_IO;
    if (extra!=EOF) return PN_CORRUPT;
    *size=n; return PN_OK;
}
static pn_status_t file_write_impl(void *ctx, unsigned slot, const uint8_t *data, size_t n) {
    pn_journal_files_t *files=ctx; pn_status_t s=allowed(files,true);
    if (s!=PN_OK) return s;
    FILE *f=fopen(files->paths[slot],"wb"); if (!f) return PN_IO;
    bool error=fwrite(data,1,n,f)!=n;
    if (fflush(f)!=0) error=true;
    if (!error && fsync(fileno(f))!=0) error=true;
    if (fclose(f)!=0) error=true;
    s=allowed(files,true); if (s!=PN_OK) return s;
    return error ? PN_IO:PN_OK;
}
// 单书统计保留原始 PNJR 字节。A、B 不共用文件，桶内最多 21 条。/ Keep raw PNJR book counters, separating A/B into buckets of at most 21 records.
#define COUNTER_ROW 188u
#define COUNTER_LIMIT 21u
#define COUNTER_HEADER 16u
#define COUNTER_BYTES (COUNTER_HEADER+COUNTER_ROW*COUNTER_LIMIT)
static pn_status_t counter_key(const pn_journal_files_t *files,unsigned slot,char *path,uint8_t *id){
    const char *src=files->paths[slot],*name=strrchr(src,'/');
    if(!name || strlen(++name)!=74 || memcmp(name,"reading-",8) || name[72]!='.' || name[73]!="ab"[slot])return PN_INVALID;
    static const char hex[]="0123456789abcdef";
    for(unsigned i=0;i<32;i++){
        const char *a=strchr(hex,name[8+2*i]),*b=strchr(hex,name[9+2*i]);
        if(!a || !b)return PN_INVALID;
        id[i]=(uint8_t)((a-hex)*16+(b-hex));
    }
    int n=snprintf(path,PN_JOURNAL_PATH_MAX,"%.*srs%u.%c",(int)(name-src),src,id[0]%8,"ab"[slot]);
    return n>0 && n<PN_JOURNAL_PATH_MAX?PN_OK:PN_LIMIT;
}
static bool counter_valid(const uint8_t *row){
    return !memcmp(row,"PNJR",4) && get_le(row+4,2)==1 && get_le(row+6,2)==168 && get_le(row+8,8) &&
           !memcmp(row+16,"PNRB",4) && get_le(row+20,4)==1 && get_le(row+184,4)==crc32(row,184);
}
static pn_status_t counter_load(const char *path,const uint8_t *id,uint8_t *buf,size_t *n,size_t *at){
    FILE *f=fopen(path,"rb");*n=*at=COUNTER_HEADER;
    if(!f)return errno==ENOENT?PN_EMPTY:PN_IO;
    size_t len=fread(buf,1,COUNTER_BYTES,f);int extra=fgetc(f);bool error=ferror(f);
    if(fclose(f) || error)return PN_IO;
    if(extra!=EOF || len<=COUNTER_HEADER || (len-COUNTER_HEADER)%COUNTER_ROW || memcmp(buf,"PNC1",4) ||
       get_le(buf+4,4)!=len || get_le(buf+8,4)!=crc32(buf+COUNTER_HEADER,len-COUNTER_HEADER) || get_le(buf+12,4)!=crc32(buf,12))return PN_CORRUPT;
    *n=*at=len;
    for(size_t i=COUNTER_HEADER;i<len;i+=COUNTER_ROW){
        if(!counter_valid(buf+i) || buf[i+24]%8!=id[0]%8)return PN_CORRUPT;
        if(!memcmp(buf+i+24,id,32)){if(*at!=len)return PN_CORRUPT;*at=i;}
    }
    return *at==len?PN_EMPTY:PN_OK;
}
static pn_status_t counter_read(void *ctx,unsigned slot,uint8_t *out,size_t cap,size_t *size){
    pn_journal_files_t *files=ctx;char path[PN_JOURNAL_PATH_MAX];uint8_t id[32],buf[COUNTER_BYTES];size_t n,at;
    pn_status_t legacy=file_read_impl(ctx,slot,out,cap,size);
    if(legacy!=PN_OK && legacy!=PN_EMPTY && legacy!=PN_CORRUPT)return legacy;
    pn_status_t s=counter_key(files,slot,path,id);if(s!=PN_OK)return s;
    s=counter_load(path,id,buf,&n,&at);
    if(s==PN_EMPTY)return legacy;
    if(s!=PN_OK)return s==PN_CORRUPT && legacy==PN_OK?legacy:s;
    if(cap<COUNTER_ROW)return PN_LIMIT;
    if(legacy==PN_OK){
        if(*size!=COUNTER_ROW || !counter_valid(out) || memcmp(out+24,id,32))return PN_CORRUPT;
        uint64_t old=get_le(out+8,8),packed=get_le(buf+at+8,8);
        if(old==packed && memcmp(out,buf+at,COUNTER_ROW))return PN_CORRUPT;
        if(old>=packed)return PN_OK;
    }
    memcpy(out,buf+at,COUNTER_ROW);*size=COUNTER_ROW;return allowed(files,false);
}
static pn_status_t counter_write(void *ctx,unsigned slot,const uint8_t *data,size_t size){
    pn_journal_files_t *files=ctx;char path[PN_JOURNAL_PATH_MAX],tmp[PN_JOURNAL_PATH_MAX+5];
    uint8_t id[32],buf[COUNTER_BYTES];size_t n,at;
    pn_status_t s=allowed(files,true);if(s!=PN_OK)return s;
    s=counter_key(files,slot,path,id);if(s!=PN_OK)return s;
    if(size!=COUNTER_ROW || !counter_valid(data) || memcmp(id,data+24,32))return PN_CORRUPT;
    s=counter_load(path,id,buf,&n,&at);
    if(s!=PN_OK && s!=PN_EMPTY)return s;
    if(at==COUNTER_BYTES)return file_write_impl(ctx,slot,data,size);
    if(at==n)n+=COUNTER_ROW;
    memcpy(buf+at,data,size);memcpy(buf,"PNC1",4);put_le(buf+4,n,4);
    put_le(buf+8,crc32(buf+COUNTER_HEADER,n-COUNTER_HEADER),4);put_le(buf+12,crc32(buf,12),4);
    snprintf(tmp,sizeof tmp,"%s.tmp",path);
    FILE *f=fopen(tmp,"wb");if(!f)return PN_IO;
    bool bad=fwrite(buf,1,n,f)!=n || fflush(f) || fsync(fileno(f));
    if(fclose(f) || bad)return PN_IO;
    f=fopen(tmp,"rb");if(!f)return PN_IO;
    uint8_t check[256];
    for(size_t i=0;i<n && !bad;i+=sizeof check){
        size_t count=n-i<sizeof check?n-i:sizeof check;
        bad=fread(check,1,count,f)!=count || memcmp(buf+i,check,count);
    }
    if(fgetc(f)!=EOF || ferror(f))bad=true;
    if(fclose(f) || bad)return PN_IO;
    s=allowed(files,true);if(s!=PN_OK)return s;
    if(rename(tmp,path))return PN_IO;
    return allowed(files,true);
}
pn_status_t pn_journal_counter_move(pn_journal_files_t *files,unsigned slot,bool restore){
    if(!files || slot>1)return PN_INVALID;
    pn_status_t s=allowed(files,true);if(s!=PN_OK)return s;
    char path[PN_JOURNAL_PATH_MAX];uint8_t id[32],buf[COUNTER_BYTES],old[COUNTER_ROW];size_t n,at,len;
    s=counter_key(files,slot,path,id);if(s!=PN_OK)return s;
    pn_status_t legacy=file_read_impl(files,slot,old,sizeof old,&len);
    if(legacy!=PN_EMPTY && legacy!=PN_OK)return legacy;
    if(legacy==PN_OK && (len!=sizeof old || !counter_valid(old) || memcmp(old+24,id,32)))return PN_CORRUPT;
    s=counter_load(path,id,buf,&n,&at);
    if(s!=PN_OK && s!=PN_EMPTY)return s;
    if(s==PN_OK && legacy==PN_OK && memcmp(old,buf+at,sizeof old))return PN_STALE_JOB;
    if(restore){
        if(s!=PN_OK || legacy==PN_OK)return s;
        s=file_write_impl(files,slot,buf+at,sizeof old);
        if(s==PN_OK)s=file_read_impl(files,slot,old,sizeof old,&len);
    }else{
        if(legacy!=PN_OK)return legacy;
        if(s==PN_EMPTY){
            if(at==COUNTER_BYTES)return PN_LIMIT;
            s=counter_write(files,slot,old,sizeof old);
            if(s==PN_OK)s=counter_load(path,id,buf,&n,&at);
        }
    }
    if(s!=PN_OK)return s;
    if(len!=sizeof old || memcmp(old,buf+at,sizeof old))return PN_CORRUPT;
    s=allowed(files,true);if(s!=PN_OK || restore)return s;
    return remove(files->paths[slot])?PN_IO:PN_OK;
}
void pn_journal_counter_io(pn_journal_io_t *io){
    io->read=counter_read;io->write_sync=counter_write;
}
static pn_status_t file_read(void *ctx,unsigned slot,uint8_t *out,size_t cap,size_t *size){
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"storage.read");
    pn_status_t status=file_read_impl(ctx,slot,out,cap,size);pn_profile_end(&span,status);return status;
}
static pn_status_t file_write(void *ctx,unsigned slot,const uint8_t *data,size_t n){
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"storage.sync");
    pn_status_t status=file_write_impl(ctx,slot,data,n);pn_profile_end(&span,status);return status;
}
pn_status_t pn_journal_files_init(pn_journal_files_t *files, pn_media_t *media,
    const pn_media_lease_t *lease, const char *a, const char *b, pn_journal_io_t *io) {
    if (!files || !media || !lease || !a || !b || !io || !*a || !*b || strcmp(a,b)==0) return PN_INVALID;
    if (strlen(a)>=PN_JOURNAL_PATH_MAX || strlen(b)>=PN_JOURNAL_PATH_MAX) return PN_LIMIT;
    pn_status_t s=pn_media_validate(media,lease); if (s!=PN_OK) return s;
    if (lease->access==PN_MEDIA_USB) return PN_INVALID;
    files->media=media; files->lease=*lease; strcpy(files->paths[0],a); strcpy(files->paths[1],b);
    *io=(pn_journal_io_t){files,file_read,file_write}; return PN_OK;
}
