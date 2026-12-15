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
#include "pn_identity.h"
#include <errno.h>
#ifdef PN_DIAG_VOLATILE
#include <dirent.h>
#endif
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
static bool counter_valid(const uint8_t *row){
    return !memcmp(row,"PNJR",4) && get_le(row+4,2)==1 && get_le(row+6,2)==168 && get_le(row+8,8) &&
           !memcmp(row+16,"PNRB",4) && get_le(row+20,4)==1 && get_le(row+184,4)==crc32(row,184);
}
// 目标和历史副本均先同步、读回，再原子改名并重新读回。/ Sync and verify staging, then rename and reread both live and archive files.
#define PAIR_BYTES (8u+2u*COUNTER_ROW)
static pn_status_t publish_counter(pn_journal_files_t *files,const char *root,const uint8_t *bytes,size_t size,pn_counter_admit_fn admit){
    uint8_t check[PAIR_BYTES];size_t n;
    pn_status_t s=admit?admit(true):PN_OK;
    if(s!=PN_OK)return s;
    snprintf(files->paths[1],sizeof files->paths[1],"%s/rs.restore",root);
    s=file_write_impl(files,1,bytes,size);
    for(int stage=1;stage>=0;stage--){
        if(s==PN_OK)s=file_read_impl(files,(unsigned)stage,check,sizeof check,&n);
        if(s!=PN_OK)return s;
        if(n!=size || memcmp(check,bytes,n))return PN_CORRUPT;
        if(stage && rename(files->paths[1],files->paths[0]))return PN_IO;
    }
    return PN_OK;
}
#ifdef PN_COUNTER_EVIDENCE
// 私有诊断构建只接受逐条取证的精确记录对。/ Private diagnostic builds accept only exact pairs verified against local history.
static pn_status_t archive_counter(pn_journal_files_t *files,const char *root,const uint8_t *old,const uint8_t *row,
                                   unsigned slot,bool apply,pn_counter_admit_fn admit){
    static const char evidence[]=PN_COUNTER_EVIDENCE;
    if(!counter_valid(old) || memcmp(old+24,row+24,32) || get_le(old+8,8)>=get_le(row+8,8))return PN_STALE_JOB;
    uint8_t pair[PAIR_BYTES]={'P','N','C','R',1,(uint8_t)slot,0,0},check[PAIR_BYTES];
    memcpy(pair+8,old,COUNTER_ROW);memcpy(pair+8+COUNTER_ROW,row,COUNTER_ROW);
    pn_book_id_t hash;char hex[65];
    pn_status_t s=pn_identity_bytes(pair,sizeof pair,&hash);if(s!=PN_OK)return s;
    for(unsigned k=0;k<32;k++)snprintf(hex+2*k,3,"%02x",hash.sha256[k]);
    size_t i=0;
    while(i+64<sizeof evidence && memcmp(evidence+i,hex,64))i+=64;
    if(i+64>=sizeof evidence)return PN_STALE_JOB;
    // 归档文件永不替换，发现分歧停止。/ Never overwrite an archive, stop on divergence.
    size_t n,len=strlen(files->paths[0]);
    if(len+5>sizeof files->paths[0])return PN_LIMIT;
    memcpy(files->paths[0]+len,".old",5);
    s=file_read_impl(files,0,check,sizeof check,&n);
    if(s==PN_EMPTY)s=apply?publish_counter(files,root,pair,sizeof pair,admit):PN_OK;
    else if(s==PN_OK && (n!=sizeof pair || memcmp(pair,check,n)))s=PN_STALE_JOB;
    files->paths[0][len]=0;
    return s;
}
#endif
// 先核对所有桶，再逐桶恢复。旧版可能已写入独立分支，序号无法证明继承关系。
// Preflight all buckets. Independent legacy writes mean sequence numbers cannot prove ancestry.
static pn_status_t restore_bucket(pn_journal_files_t *files,const char *root,unsigned index,bool apply,pn_counter_admit_fn admit){
    char path[PN_JOURNAL_PATH_MAX],target[PN_JOURNAL_PATH_MAX];
    unsigned slot=index%2;
    snprintf(path,sizeof path,"%s/rs%u.%c",root,index/2,"ab"[slot]);
    uint8_t buf[COUNTER_BYTES],old[COUNTER_ROW];size_t len,n;
    strcpy(files->paths[0],path);
    pn_status_t s=file_read_impl(files,0,buf,sizeof buf,&len);
    if(s==PN_EMPTY)return PN_OK;
    if(s!=PN_OK)return s;
    if(len<=COUNTER_HEADER || (len-COUNTER_HEADER)%COUNTER_ROW || memcmp(buf,"PNC1",4) ||
       get_le(buf+4,4)!=len || get_le(buf+8,4)!=crc32(buf+COUNTER_HEADER,len-COUNTER_HEADER) ||
       get_le(buf+12,4)!=crc32(buf,12))return PN_CORRUPT;
    for(size_t i=COUNTER_HEADER;i<len;i+=COUNTER_ROW){
        if(admit && (s=admit(false))!=PN_OK)return s;
        const uint8_t *row=buf+i,*id=row+24;
        if(!counter_valid(row) || id[0]%8!=index/2)return PN_CORRUPT;
        for(size_t j=COUNTER_HEADER;j<i;j+=COUNTER_ROW)
            if(!memcmp(buf+j+24,id,32))return PN_CORRUPT;
        char hex[65];
        for(unsigned k=0;k<32;k++)snprintf(hex+2*k,3,"%02x",id[k]);
        snprintf(target,sizeof target,"%s/reading-%s.%c",root,hex,"ab"[slot]);
        strcpy(files->paths[0],target);
        s=file_read_impl(files,0,old,sizeof old,&n);
        if(s==PN_OK){
            if(n!=COUNTER_ROW)return PN_CORRUPT;
            if(!memcmp(row,old,n))continue;
#ifdef PN_COUNTER_EVIDENCE
            s=archive_counter(files,root,old,row,slot,apply,admit);
            if(s!=PN_OK)return s;
#else
            return PN_STALE_JOB;
#endif
        }else if(s!=PN_EMPTY)return s;
        if(apply){
            s=publish_counter(files,root,row,COUNTER_ROW,admit);
            if(s!=PN_OK)return s;
        }
    }
    if(apply){
        s=allowed(files,true);if(s!=PN_OK)return s;
        if(remove(path))return PN_IO;
    }
    return PN_OK;
}
pn_status_t pn_journal_restore_counters(pn_media_t *media,const char *root,pn_counter_admit_fn admit){
    if(!media || !root || !*root)return PN_INVALID;
    if(strlen(root)>PN_JOURNAL_PATH_MAX-80)return PN_LIMIT;
    pn_journal_files_t files={.media=media};
    pn_status_t s=pn_media_acquire(media,PN_MEDIA_WRITE,&files.lease);
    if(s!=PN_OK)return s;
    for(unsigned pass=0;pass<2 && s==PN_OK;pass++)
        for(unsigned i=0;i<16 && s==PN_OK;i++)s=restore_bucket(&files,root,i,pass!=0,admit);
    pn_status_t released=pn_media_release(media,&files.lease);
    return s==PN_OK?released:s;
}
#ifdef PN_DIAG_VOLATILE
// 在原文件系统上只读施压，不构造或回写历史桶。/ Read-only load on the live volume without recreating any buckets.
pn_status_t pn_journal_diag_check(pn_media_t *media,const char *root,pn_counter_admit_fn admit,unsigned *reads){
    if(!media || !root || !admit || !reads || strlen(root)>PN_JOURNAL_PATH_MAX-80)return PN_INVALID;
    *reads=0;
    pn_journal_files_t files={.media=media};
    pn_status_t s=pn_media_acquire(media,PN_MEDIA_READ,&files.lease);
    if(s!=PN_OK)return s;
    DIR *dir=opendir(root);
    if(!dir)s=PN_IO;
    for(unsigned pass=0;pass<5 && s==PN_OK;pass++){
        if(pass)rewinddir(dir);
        while(s==PN_OK){
            errno=0;
            struct dirent *e=readdir(dir);
            if(!e){if(errno)s=PN_IO;break;}
            if(strlen(e->d_name)!=74 || memcmp(e->d_name,"reading-",8) ||
               e->d_name[72]!='.' || (e->d_name[73]!='a' && e->d_name[73]!='b'))continue;
            snprintf(files.paths[0],sizeof files.paths[0],"%s/%.74s",root,e->d_name);
            uint8_t row[COUNTER_ROW];size_t n;
            s=admit(false);
            if(s==PN_OK)s=file_read_impl(&files,0,row,sizeof row,&n);
            if(s==PN_OK && (n!=sizeof row || !counter_valid(row)))s=PN_CORRUPT;
            if(s==PN_OK)(*reads)++;
        }
    }
    if(dir && closedir(dir))s=PN_IO;
    pn_status_t released=pn_media_release(media,&files.lease);
    return s==PN_OK?released:s;
}
// 私有验收镜像的单 owner 日志副本，重启即丢弃。/ Single-owner journal overlay for private test images, discarded on reboot.
typedef struct overlay_entry {
    struct overlay_entry *next; ///< 下一条 / Next entry
    size_t size; ///< 记录长度 / Record bytes
    char path[PN_JOURNAL_PATH_MAX]; ///< 完整槽路径 / Exact slot path
    uint8_t data[]; ///< 仅保留最后一次写入 / Latest write only
} overlay_entry_t;
static struct {
    uint8_t *arena;
    size_t used,capacity;
    overlay_entry_t *head;
} overlay;

pn_status_t pn_journal_diag_overlay(void *memory,size_t capacity){
    if(!memory || (uintptr_t)memory%_Alignof(overlay_entry_t) || !capacity || overlay.arena)return PN_INVALID;
    overlay.arena=memory;overlay.capacity=capacity;
    return PN_OK;
}
static bool shadow_path(const char *path){
    return overlay.arena && !strncmp(path,"/data/progress/",sizeof("/data/progress/")-1);
}
static overlay_entry_t *shadow_entry(const char *path){
    for(overlay_entry_t *e=overlay.head;e;e=e->next)if(!strcmp(path,e->path))return e;
    return NULL;
}
static pn_status_t shadow_write(pn_journal_files_t *files,unsigned slot,const uint8_t *data,size_t n){
    pn_status_t s=allowed(files,true);if(s!=PN_OK)return s;
    const char *path=files->paths[slot];
    overlay_entry_t *e=shadow_entry(path);
    if(!e || n>e->size){
        size_t align=_Alignof(overlay_entry_t),left=overlay.capacity-overlay.used;
        if(left<sizeof *e || n>left-sizeof *e)return PN_LIMIT;
        size_t size=(sizeof *e+n+align-1)/align*align;
        if(size>left)return PN_LIMIT;
        e=(overlay_entry_t *)(overlay.arena+overlay.used);overlay.used+=size;
        e->next=overlay.head;overlay.head=e;strcpy(e->path,path);
    }
    memcpy(e->data,data,n);e->size=n;
    return PN_OK;
}
#endif
static pn_status_t file_read(void *ctx,unsigned slot,uint8_t *out,size_t cap,size_t *size){
#ifdef PN_DIAG_VOLATILE
    pn_journal_files_t *files=ctx;
    if(shadow_path(files->paths[slot])){
        pn_status_t s=allowed(files,false);if(s!=PN_OK)return s;
        overlay_entry_t *e=shadow_entry(files->paths[slot]);
        if(e){
            if(e->size>cap)return PN_CORRUPT;
            memcpy(out,e->data,e->size);*size=e->size;return PN_OK;
        }
    }
#endif
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"storage.read");
    pn_status_t status=file_read_impl(ctx,slot,out,cap,size);pn_profile_end(&span,status);return status;
}
static pn_status_t file_write(void *ctx,unsigned slot,const uint8_t *data,size_t n){
#ifdef PN_DIAG_VOLATILE
    pn_journal_files_t *files=ctx;
    if(shadow_path(files->paths[slot]))return shadow_write(files,slot,data,n);
#endif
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
