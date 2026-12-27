/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 书架设置与翻页设置分开保存，旧记录不迁移。/ Store shelf and page-turn preferences separately without migrating old records.
 */
#include "pn_shelf_prefs.h"
#include <stdio.h>
#include <string.h>
pn_shelf_prefs_t pn_shelf_prefs_default(void){return (pn_shelf_prefs_t){.columns=3,.style=PN_SHELF_DEFAULT,.tools_hidden=1};}
pn_shelf_appearance_t pn_shelf_appearance(unsigned style,uint8_t overrides){
    unsigned corners=overrides&3u,title=(overrides>>2)&3u;
    return (pn_shelf_appearance_t){
        .rounded=corners?corners==2:style==PN_SHELF_DEFAULT,
        .title=style!=PN_SHELF_WOOD && style!=PN_SHELF_SPINES &&
               (title?title==2:style==PN_SHELF_DEFAULT || style==PN_SHELF_PAPER)
    };
}
static bool valid(const pn_shelf_prefs_t *p){
    if(!p || (p->columns!=3 && p->columns!=4) || p->style>=PN_SHELF_STYLE_COUNT || p->tools_hidden>1)return false;
    for(unsigned i=0;i<PN_SHELF_STYLE_COUNT;i++){
        uint8_t a=p->landscape_appearance[i];
        if(i==PN_SHELF_SPINES)a&=~PN_SPINE_SLOT_NO_COVER;
        if((a&3u)>2u || (a>>2)>2u)return false;
    }
    return true;
}
pn_status_t pn_shelf_prefs_files(pn_journal_files_t *f,pn_media_t *m,const pn_media_lease_t *l,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/shelf.a",root);
    if(n<0 || (size_t)n>=sizeof a)return PN_LIMIT;
    n=snprintf(b,sizeof b,"%s/shelf.b",root);if(n<0 || (size_t)n>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(f,m,l,a,b,io);
}
pn_status_t pn_shelf_prefs_load(const pn_journal_io_t *io,pn_shelf_prefs_t *out){
    if(!io || !out)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size<8 || memcmp(r.payload,"PNSH",4))return PN_CORRUPT;
    if(r.payload[4]<1 || r.payload[4]>4)return PN_UNSUPPORTED;
    if(r.size!=(r.payload[4]>=3?8u+PN_SHELF_STYLE_COUNT:8u))return PN_CORRUPT;
    if(r.payload[4]==1 && r.payload[7])return PN_UNSUPPORTED;
    pn_shelf_prefs_t p={.columns=r.payload[5],.style=r.payload[6],.tools_hidden=r.payload[7]};if(r.payload[4]==1){
        // 第 1 版的编号 3 属于纸页，第 2 版的编号 3 属于书脊。/ Style 3 means paper in v1 and spines in v2.
        if(p.style>3)return PN_CORRUPT;
        if(p.style==3)p.style=PN_SHELF_PAPER;
    }
    if(r.payload[4]>=3)memcpy(p.landscape_appearance,r.payload+8,sizeof p.landscape_appearance);
    if(r.payload[4]<4 && (p.landscape_appearance[PN_SHELF_SPINES]&PN_SPINE_SLOT_NO_COVER))return PN_CORRUPT;
    if(!valid(&p))return PN_CORRUPT;
    *out=p;return PN_OK;
}
pn_status_t pn_shelf_prefs_save(const pn_journal_io_t *io,const pn_shelf_prefs_t *p){
    if(!io || !valid(p))return PN_INVALID;
    uint8_t data[8+PN_SHELF_STYLE_COUNT]={'P','N','S','H',3,p->columns,p->style,p->tools_hidden};
    if(p->landscape_appearance[PN_SHELF_SPINES]&PN_SPINE_SLOT_NO_COVER)data[4]=4;
    memcpy(data+8,p->landscape_appearance,sizeof p->landscape_appearance);
    return pn_journal_save(io,data,sizeof data);
}
/// 目录显隐独立保存，保留旧固件可读的书架格式。/ Keep the shelf format readable by older firmware.
static pn_status_t folder_files(pn_journal_files_t *f,pn_media_t *m,const pn_media_lease_t *l,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/shelf_folder.a",root);
    if(n<0 || (size_t)n>=sizeof a)return PN_LIMIT;
    n=snprintf(b,sizeof b,"%s/shelf_folder.b",root);if(n<0 || (size_t)n>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(f,m,l,a,b,io);
}
static pn_status_t folder_read(const pn_journal_io_t *io,uint8_t *hidden){
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);
    if(s==PN_EMPTY){*hidden=0;return PN_OK;}
    if(s!=PN_OK)return s;
    if(r.size!=6 || memcmp(r.payload,"PNSF",4) || r.payload[5]>1)return PN_CORRUPT;
    if(r.payload[4]!=1)return PN_UNSUPPORTED;
    *hidden=r.payload[5];return PN_OK;
}
pn_status_t pn_shelf_folder_load(pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_shelf_prefs_t *prefs){
    if(!prefs)return PN_INVALID;
    pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t s=folder_files(&files,media,lease,root,&io);
    return s==PN_OK?folder_read(&io,&prefs->folder_hidden):s;
}
pn_status_t pn_shelf_toggle_folder(pn_media_t *media,const char *root,pn_shelf_prefs_t *prefs){
    if(!media || !root || !prefs)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(media,PN_MEDIA_WRITE,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;uint8_t hidden=0;
    status=folder_files(&files,media,&lease,root,&io);
    if(status==PN_OK)status=folder_read(&io,&hidden);
    if(status==PN_OK){
        uint8_t data[6]={'P','N','S','F',1,!prefs->folder_hidden};
        status=pn_journal_save(&io,data,sizeof data);
        if(status==PN_OK)prefs->folder_hidden=data[5];
    }
    (void)pn_media_release(media,&lease);
    return status;
}
pn_status_t pn_shelf_sort_files(pn_journal_files_t *f,pn_media_t *m,const pn_media_lease_t *l,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/shelf_sort.a",root);
    if(n<0 || (size_t)n>=sizeof a)return PN_LIMIT;
    n=snprintf(b,sizeof b,"%s/shelf_sort.b",root);if(n<0 || (size_t)n>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(f,m,l,a,b,io);
}
pn_status_t pn_shelf_sort_load(const pn_journal_io_t *io,pn_shelf_sort_t *out){
    if(!io || !out)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size!=8 || memcmp(r.payload,"PNSS",4))return PN_CORRUPT;
    if(r.payload[4]!=1 || r.payload[6] || r.payload[7])return PN_UNSUPPORTED;
    if(r.payload[5]>=PN_SHELF_SORT_COUNT)return PN_CORRUPT;
    *out=(pn_shelf_sort_t)r.payload[5];return PN_OK;
}
pn_status_t pn_shelf_sort_save(const pn_journal_io_t *io,pn_shelf_sort_t sort){
    if(!io || (unsigned)sort>=PN_SHELF_SORT_COUNT)return PN_INVALID;
    uint8_t data[8]={'P','N','S','S',1,(uint8_t)sort,0,0};return pn_journal_save(io,data,sizeof data);
}
