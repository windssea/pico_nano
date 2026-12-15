/* SPDX-License-Identifier: Apache-2.0
 * 中文：正文门控、日期边界、跨会话归档和坏档保留。/ English: body gating, date boundaries, cross-session archiving and corrupt-record preservation.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_reading_stats.h"
#include "pn_recent.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#define MONDAY UINT64_C(1792339200000)
static pn_reading_stats_t fresh(pn_media_t *media,const char *root){pn_reading_stats_t s;assert(pn_reading_stats_init(&s,media,root)==PN_OK);return s;}
static void cleanup(const char *root){DIR *d=opendir(root);assert(d);struct dirent *e;char p[512];while((e=readdir(d)))if(strcmp(e->d_name,".") && strcmp(e->d_name,"..")){snprintf(p,sizeof p,"%s/%s",root,e->d_name);assert(!unlink(p));}assert(!closedir(d) && !rmdir(root));}
static void put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static void monthly(pn_media_t *media){
    char root[]="/tmp/pn-monthly-XXXXXX";assert(mkdtemp(root));
    char a[128],b[128];snprintf(a,sizeof a,"%s/reading.a",root);snprintf(b,sizeof b,"%s/reading.b",root);
    // 旧版夹具保存跨年的 UTC+8 日期槽。/ Write a legacy fixture with UTC+8 buckets spanning New Year.
    const uint64_t day_ms=86400000u,jan1=UINT64_C(1798732800000);
    uint32_t jan1_day=(uint32_t)((jan1+28800000u)/day_ms)+1;
    uint8_t legacy[252]={0};memcpy(legacy,"PNRS",4);legacy[4]=1;legacy[8]=1;
    for(unsigned i=0;i<3;i++){
        uint32_t day=jan1_day-1+i;
        uint8_t *slot=legacy+168+12*(day%7);
        put32(slot,day);put32(slot+4,60000u*(i+1));
    }
    pn_media_lease_t lease;pn_journal_files_t files;pn_journal_io_t io;
    assert(pn_media_acquire(media,PN_MEDIA_WRITE,&lease)==PN_OK);
    assert(pn_journal_files_init(&files,media,&lease,a,b,&io)==PN_OK);
    assert(pn_journal_save(&io,legacy,sizeof legacy)==PN_OK && pn_media_release(media,&lease)==PN_OK);
    pn_reading_stats_t s=fresh(media,root);assert(pn_reading_stats_load(&s)==PN_OK);
    pn_reading_summary_t week=pn_reading_stats_summary(&s,true,jan1);
    assert(week.weekday==4 && week.week_ms[3]==60000 && week.week_ms[4]==120000 && week.week_ms[5]==0);
    pn_reading_month_t month=pn_reading_stats_month(&s,jan1,1,1,31);
    assert(month.first_weekday==4 && month.day_ms[0]==120000 && !month.day_ms[1]);
    for(unsigned i=2;i<31;i++){
        uint64_t utc=jan1+i*day_ms;
        pn_reading_stats_gate(&s,1000u+i*2000u,true,true,utc);
        pn_reading_stats_gate(&s,2000u+i*2000u,false,true,utc+1000u);
    }
    assert(pn_reading_stats_save(&s,100000,true)==PN_OK);
    s=fresh(media,root);assert(pn_reading_stats_load(&s)==PN_OK);
    month=pn_reading_stats_month(&s,jan1+30*day_ms,1,31,31);
    assert(month.day_ms[0]==120000 && month.day_ms[1]==180000);
    for(unsigned i=2;i<31;i++)assert(month.day_ms[i]==1000);
    // 下个月没有累计；回拨到已淘汰的日序也不能清除较新的时长。/ A new month has no dwell; rollback to an expired ordinal cannot clear newer dwell.
    month=pn_reading_stats_month(&s,jan1+31*day_ms,2,1,28);
    assert(month.days==28 && month.first_weekday==0 && month.day_ms[0]==0);
    pn_reading_stats_gate(&s,101000,true,true,jan1-day_ms);
    pn_reading_stats_gate(&s,102000,false,true,jan1-day_ms+1000);
    month=pn_reading_stats_month(&s,jan1+30*day_ms,1,31,31);
    assert(month.day_ms[30]==1000);
    cleanup(root);
}
static pn_status_t deny_restore(bool publishing){return publishing?PN_LIMIT:PN_OK;}
int main(void){
    char path[]="/tmp/pn-reading-XXXXXX";assert(mkdtemp(path));pn_media_t media;pn_media_init(&media);assert(pn_media_attach(&media,1)==PN_OK);
    pn_book_id_t a={{1}},b={{2}};pn_reading_stats_t s=fresh(&media,path);assert(!s.loaded && !s.has_book && !s.dirty);
    assert(pn_reading_stats_select(&s,&a)==PN_OK);
    pn_reading_stats_gate(&s,1000,true,true,MONDAY);pn_reading_stats_gate(&s,62000,false,true,MONDAY+61000);
    pn_reading_stats_turn(&s,true,MONDAY+61000);
    // 菜单、锁屏、加载的门控为false，任意长等待不能计入。/ Menus, locking and loading gate false; even long waits must not count.
    pn_reading_stats_gate(&s,662000,false,true,MONDAY+661000);pn_reading_stats_gate(&s,762000,true,true,MONDAY+761000);pn_reading_stats_gate(&s,763000,false,true,MONDAY+762000);
    pn_reading_summary_t v=pn_reading_stats_summary(&s,true,MONDAY+762000);assert(v.known && v.dated && v.weekday==0 && v.today_ms==62000 && v.total_ms==62000 && v.total_turns==1 && v.today_turns==1 && v.week_ms[0]==62000);
    pn_media_lease_t held;assert(pn_media_acquire(&media,PN_MEDIA_READ,&held)==PN_OK);assert(pn_reading_stats_save(&s,763000,true)==PN_BUSY && s.dirty);assert(pn_media_release(&media,&held)==PN_OK);
    assert(pn_reading_stats_save(&s,763001,false)==PN_BUSY);assert(pn_reading_stats_save(&s,766001,false)==PN_OK && !s.dirty);
    pn_reading_stats_t r=fresh(&media,path);assert(pn_reading_stats_select(&r,&a)==PN_OK);v=pn_reading_stats_summary(&r,true,MONDAY);assert(v.total_ms==62000 && v.total_turns==1);
    // 换书先归档，重启即使未写新全局事务也不能丢旧书或重复周时长。/ Archive before switching; restarting before the new global transaction must neither lose the old book nor duplicate weekly time.
    assert(pn_reading_stats_select(&r,&b)==PN_OK);pn_reading_stats_t crash=fresh(&media,path);assert(pn_reading_stats_select(&crash,&b)==PN_OK);assert(crash.book.ms==0);
    pn_reading_stats_gate(&crash,10,true,true,MONDAY+1000000);pn_reading_stats_gate(&crash,5010,false,true,MONDAY+1005000);pn_reading_stats_turn(&crash,true,MONDAY+1005000);assert(pn_reading_stats_save(&crash,5010,true)==PN_OK);
    r=fresh(&media,path);assert(pn_reading_stats_select(&r,&a)==PN_OK);v=pn_reading_stats_summary(&r,true,MONDAY);assert(v.total_ms==62000 && v.total_turns==1 && v.week_ms[0]==67000);
    assert(pn_reading_stats_select(&r,&b)==PN_OK);v=pn_reading_stats_summary(&r,true,MONDAY);assert(v.total_ms==5000 && v.total_turns==1 && v.week_ms[0]==67000);
    // 午夜分桶，校时跳变不增加时长，未知日期只加累计，不追补今天。/ Split midnight; clock correction adds no duration; unknown dates affect lifetime only, without backfilling today.
    pn_reading_stats_gate(&r,100,true,true,MONDAY+86400000-500);pn_reading_stats_gate(&r,1100,false,true,MONDAY+86400000+500);
    v=pn_reading_stats_summary(&r,true,MONDAY+86400000+500);assert(v.weekday==1 && v.today_ms==500 && v.week_ms[0]==67500 && v.week_ms[1]==500);
    pn_reading_stats_gate(&r,1200,true,false,0);pn_reading_stats_gate(&r,2200,false,true,MONDAY+2*86400000);v=pn_reading_stats_summary(&r,true,MONDAY+2*86400000);assert(v.today_ms==0 && v.total_ms==7000);
    pn_reading_stats_gate(&r,2300,true,true,MONDAY+2*86400000);pn_reading_stats_gate(&r,3300,true,true,MONDAY+5*86400000);pn_reading_stats_gate(&r,4300,false,true,MONDAY+5*86400000+1000);
    v=pn_reading_stats_summary(&r,true,MONDAY+5*86400000+1000);assert(v.total_ms==9000 && v.week_ms[2]==1000 && v.week_ms[5]==1000);
    pn_reading_stats_gate(&r,4400,true,true,MONDAY);pn_reading_stats_gate(&r,100,false,true,MONDAY);assert(r.book.ms==9000);
    // 新周不展示旧周，重复绝对快照存档不重复累加。/ A new week hides old bars; repeated absolute checkpoints never double count.
    v=pn_reading_stats_summary(&r,true,MONDAY+7*86400000);for(unsigned i=0;i<7;i++)assert(v.week_ms[i]==0);
    assert(pn_reading_stats_save(&r,4500,true)==PN_OK);r.dirty=true;assert(pn_reading_stats_save(&r,4501,true)==PN_OK);s=fresh(&media,path);assert(pn_reading_stats_select(&s,&b)==PN_OK && s.book.ms==9000);
    // 删除一册后重开，另一册的最近记录和本册书签文件仍可用。/ Reopen after a reset and verify the other recent book and the selected book's bookmark file.
    pn_pool_t pool;assert(!pn_pool_init(&pool,1024*1024,NULL,NULL,NULL));
    pn_recent_item_t item={.book=a,.source_size=100,.format=1,.progress=7000,.path="/books/a.txt"};
    pn_journal_files_t files;pn_journal_io_t io;
    assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&held)==PN_OK);
    assert(pn_recent_files(&files,&media,&held,path,&io)==PN_OK && pn_recent_touch(&io,&pool,&item)==PN_OK);
    item.book=b;strcpy(item.path,"/books/b.txt");assert(pn_recent_touch(&io,&pool,&item)==PN_OK);
    assert(pn_media_release(&media,&held)==PN_OK);
    char anchor[512],mark[512];snprintf(anchor,sizeof anchor,"%s/02%062u.a",path,0u);
    snprintf(mark,sizeof mark,"%s/02%062u.bookmark.a",path,0u);
    FILE *saved=fopen(anchor,"wb");assert(saved && !fclose(saved));saved=fopen(mark,"wb");assert(saved && !fclose(saved));
    assert(pn_reading_history_clear(&s,&pool,&b,item.path,false,4502)==PN_OK);
    assert(pn_reading_history_clear(&s,&pool,&b,item.path,false,4503)==PN_OK && access(anchor,F_OK)!=0 && access(mark,F_OK)==0);
    s=fresh(&media,path);assert(pn_reading_stats_select(&s,&b)==PN_OK && !s.book.ms && !s.book.turns);
    assert(pn_media_acquire(&media,PN_MEDIA_READ,&held)==PN_OK);
    pn_recent_snapshot_t recent;assert(pn_recent_files(&files,&media,&held,path,&io)==PN_OK && pn_recent_load(&io,&pool,&recent)==PN_OK);
    assert(recent.count==1 && !memcmp(&recent.items[0].book,&a,sizeof a));assert(pn_media_release(&media,&held)==PN_OK && !pool.used);
    // 单条桶，原格式应在换书后直接可读。/ One-row historical bucket, legacy slots readable after switching.
    char legacy[384],bucket_path[384],stage[384];
    snprintf(legacy,sizeof legacy,"%s/reading-07%062u.a",path,0u);
    snprintf(bucket_path,sizeof bucket_path,"%s/rs7.a",path);
    snprintf(stage,sizeof stage,"%s/rs.restore",path);
    uint8_t blob[204]={0};memcpy(blob,"PNC1",4);blob[4]=204;
    memcpy(blob+16,"PNJR",4);blob[20]=1;blob[22]=168;blob[24]=1;
    memcpy(blob+32,"PNRB",4);blob[36]=1;blob[40]=7;
    put32(blob+200,0x3419f3a3u);put32(blob+8,0x2144df1cu);put32(blob+12,0xe63894b5u);
    FILE *fp=fopen(bucket_path,"wb");assert(fp && fwrite(blob,1,sizeof blob,fp)==sizeof blob && !fclose(fp));
    assert(pn_journal_restore_counters(&media,path,deny_restore)==PN_LIMIT && !access(bucket_path,F_OK) && access(legacy,F_OK));
    assert(!mkdir(stage,0700));
    assert(pn_journal_restore_counters(&media,path,NULL)==PN_IO && !access(bucket_path,F_OK) && access(legacy,F_OK));
    assert(!rmdir(stage));
    fp=fopen(legacy,"wb");assert(fp && fwrite(blob+16,1,188,fp)==188 && !fclose(fp));
    assert(!pn_journal_restore_counters(&media,path,NULL) && access(bucket_path,F_OK));
    fp=fopen(bucket_path,"wb");assert(fp && fwrite(blob,1,sizeof blob,fp)==sizeof blob && !fclose(fp));
    fp=fopen(legacy,"r+b");assert(fp && !fseek(fp,56,SEEK_SET) && fputc(1,fp)==1 && !fclose(fp));
    s=fresh(&media,path);assert(pn_reading_stats_load(&s)==PN_STALE_JOB && !s.loaded && !access(bucket_path,F_OK));
    fp=fopen(legacy,"ab");assert(fp && fputc(1,fp)==1 && !fclose(fp));
    assert(pn_journal_restore_counters(&media,path,NULL)==PN_CORRUPT && !access(bucket_path,F_OK));
    assert(!unlink(legacy) && !pn_journal_restore_counters(&media,path,NULL));
    uint8_t restored[188];fp=fopen(legacy,"rb");
    assert(fp && fread(restored,1,188,fp)==188 && !memcmp(restored,blob+16,188) && !fclose(fp));
    char fpath[512];for(unsigned i=0;i<2;i++){snprintf(fpath,sizeof fpath,"%s/reading.%c",path,'a'+i);FILE *f=fopen(fpath,"wb");assert(f && fwrite("bad",1,3,f)==3 && !fclose(f));}
    s=fresh(&media,path);assert(pn_reading_stats_select(&s,&a)==PN_CORRUPT && !s.loaded && !s.has_book);assert(pn_reading_stats_save(&s,10000,true)==PN_OK && !s.dirty);
    assert(!pn_media_active(&media));cleanup(path);monthly(&media);
    puts("reading_stats: gating, date split, correction, persistence, switching, retry, corrupt preservation and monthly migration passed");return 0;
}
