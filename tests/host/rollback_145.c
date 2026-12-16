/* SPDX-License-Identifier: Apache-2.0
 * 每一步由独立版本进程执行，只接收空白测试目录。/ Each version runs one step in a disposable fixture.
 */
#include "pn_reading_stats.h"
#include "pn_wallpaper.h"
#include "pn_epub_bookmarks.h"
#include "pn_highlights.h"
#include "pn_recent.h"
#include "pn_favorites.h"
#include "pn_layout_profiles.h"
#include "pn_landscape_prefs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc,char **argv){
    FILE *marker=fopen(".rollback-fixture","rb");
    if(!marker || fclose(marker) || argc!=2)return 2;
    unsigned step=(unsigned)atoi(argv[1]);
    assert(step>=1 && step<=5);
    pn_media_t media;pn_media_init(&media);assert(!pn_media_attach(&media,1));
    pn_pool_t pool;assert(!pn_pool_init(&pool,1024*1024,NULL,NULL,NULL));
    pn_book_id_t a={{42}},b={{43}};
    pn_reading_stats_t stats;
    assert(!pn_reading_stats_init(&stats,&media,"."));
    assert(!pn_reading_stats_select(&stats,&a));
    if(step==5){
        // 上一槽仍含第 3 次的绝对计数和位置。/ The previous slots still hold step three's absolute totals and position.
        assert(stats.book.ms==3000 && stats.book.turns==3);
        pn_media_lease_t read;assert(!pn_media_acquire(&media,PN_MEDIA_READ,&read));
        pn_journal_files_t files;pn_journal_io_t io;
        assert(!pn_journal_files_init(&files,&media,&read,"position.a","position.b",&io));
        pn_epub_progress_t pos;
        assert(!pn_epub_progress_load(&io,&pool,&a,&pos) && pos.location.position.offset==3);
        assert(!pn_media_release(&media,&read) && !pool.used);
        puts("torn latest slots recovered");return 0;
    }
    // 新版保存角度，原版仍可修改开关。/ Stock can toggle flags without losing newer angles.
    pn_wallpaper_store_t wall;
    assert(!pn_wallpaper_store_init(&wall,&media,"./wall.a","./wall.b"));
    pn_media_lease_t wl;
    assert(!pn_media_acquire(&media,PN_MEDIA_READ,&wl));
#ifdef PN_CURRENT
    pn_wallpaper_rotation_t rot;
    assert(!pn_wallpaper_rotation_load(&wall,&wl,&rot) && rot.flags==1 && rot.angles==(step==2?0:192));
    assert(!pn_media_release(&media,&wl));
    assert(!pn_wallpaper_rotation_change(&wall,2,true,3,&rot) && rot.angles==192);
    assert(!pn_wallpaper_rotation_change(&wall,1,false,-1,&rot) && !rot.flags);
#else
    uint8_t flags;
    assert(!pn_wallpaper_rotation_load(&wall,&wl,&flags) && !flags);
    assert(!pn_media_release(&media,&wl));
    assert(!pn_wallpaper_rotation_toggle(&wall,1,&flags) && flags==1);
#endif
    assert(stats.book.ms==(step-1)*1000 && stats.book.turns==step-1);
    pn_reading_stats_gate(&stats,1,true,true,1792339200000ULL);
    pn_reading_stats_gate(&stats,1001,false,true,1792339201000ULL);
    pn_reading_stats_turn(&stats,true,1792339201000ULL);
    assert(!pn_reading_stats_select(&stats,&b));
    assert(!pn_reading_stats_save(&stats,1002,true));
    assert(pn_reading_stats_summary(&stats,true,1792339201000ULL).week_ms[0]==step*1000);
    pn_landscape_prefs_t land=pn_landscape_prefs_default();
    if(step>1)assert(!pn_landscape_prefs_load_dir(&media,".",&land) && land.margin_top==step*2);
    land.margin_top=(step+1)*2;assert(!pn_landscape_prefs_save_dir(&media,".",&land));
    pn_media_lease_t lease;assert(!pn_media_acquire(&media,PN_MEDIA_WRITE,&lease));
    pn_journal_files_t files;pn_journal_io_t io;
    assert(!pn_layout_part_files(&files,&media,&lease,".",&a,PN_LAYOUT_STYLE,&io));
    pn_style_t style=pn_style_default(40);
    if(step>1)assert(!pn_style_load(&io,&a,&style) && style.pixels==38+2*step);
    style.pixels=40+2*step;assert(!pn_style_save(&io,&a,&style));
    assert(!pn_journal_files_init(&files,&media,&lease,"position.a","position.b",&io));
    pn_epub_progress_t pos={.book=a,.location={.version=1,.position={.element=3,.run=1,.offset=step,.kind=PN_XHTML_TEXT_POSITION}}},old;
    strcpy(pos.location.path,"OPS/chapter.xhtml");
    if(step>1)assert(!pn_epub_progress_load(&io,&pool,&a,&old) && old.location.position.offset==step-1 &&
                     old.location.position.run==1 && old.location.position.element==3 && !strcmp(old.location.path,pos.location.path));
    assert(!pn_epub_progress_save(&io,&pool,&pos));
    pn_epub_bookmarks_t marks;uint64_t id;
    assert(!pn_epub_bookmarks_init(&marks,&pool,&media,&lease,".",&a));
    if(step>1)assert(!pn_epub_bookmarks_position(&marks,step-1,&old) && old.location.position.offset==step-1);
    assert(!pn_epub_bookmarks_add(&marks,&pos,"note",&id) && id==step);
    pn_highlights_t spans;assert(!pn_highlights_init(&spans,&media,&lease,".",&a));
    pn_highlight_t h={.book=a,.is_epub=true,.start=(3ULL<<32)+10*step,.end=(3ULL<<32)+10*step+1,.start_run=1,.end_run=1};
    strcpy(h.path,pos.location.path);snprintf(h.text,sizeof h.text,"excerpt%u",step);
    pn_highlight_t prev;bool added;
    if(step>1)assert(!pn_highlights_get(&spans,step-1,&prev) && prev.start==h.start-10 && prev.start_run==1);
    assert(!pn_highlights_toggle(&spans,&h,&added,&id) && added && id==step);
    pn_recent_item_t item={.book={{0}},.format=2,.source_size=1024,.progress=100};
    item.book.sha256[0]=(uint8_t)step;snprintf(item.path,sizeof item.path,"/books/%u.epub",step);
    assert(!pn_recent_files(&files,&media,&lease,".",&io));
    pn_recent_snapshot_t recent;
    if(step>1){
        assert(!pn_recent_load(&io,&pool,&recent) && recent.count==step-1);
        for(unsigned i=0;i<recent.count;i++)assert(recent.items[i].book.sha256[0]==step-1-i);
    }
    assert(!pn_recent_touch(&io,&pool,&item));
    assert(!pn_favorites_files(&files,&media,&lease,".",&io));
    pn_favorites_t fav;
    if(step>1)assert(!pn_favorites_load(&io,&pool,&fav) && fav.count==step-1);
    assert(!pn_favorites_toggle(&io,&pool,item.path,&added) && added);
    assert(!pn_media_release(&media,&lease) && !pool.used);
    printf("step %u passed\n",step);
}
