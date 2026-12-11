/* SPDX-License-Identifier: Apache-2.0
 * 中文：内容滑动/长按的所有权、取消与释放检查。
 * English: ownership, cancellation and release checks for content swipes and holds. */
#include "pn_shelf_view.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static bool feed(pn_shelf_gesture_t *g,unsigned n,int x,int y,bool valid,int book,uint64_t t,int *out){return pn_shelf_gesture_feed(g,true,true,n,x,y,valid,book,t,out);}
static bool feed_home(pn_shelf_gesture_t *g,bool active,bool swipe,uint32_t id,unsigned n,int x,int y,bool valid,int book,uint64_t t,int *out){
    return pn_shelf_gesture_feed_ex(g,active,swipe,true,id,n,x,y,valid,book,t,out);
}
int main(void){
    pn_shelf_gesture_t g={0};int out=-1;
    assert(!feed(&g,1,500,500,true,2,0,&out));assert(feed(&g,1,180,510,true,0,150,&out) && out==-1);
    assert(feed(&g,0,180,510,true,-1,200,&out) && out==-1);assert(feed(&g,0,180,510,true,-1,210,&out) && out==PN_SHELF_NEXT && !g.down);
    out=-1;assert(!feed(&g,1,150,880,true,8,300,&out));assert(feed(&g,1,480,890,true,11,440,&out));assert(feed(&g,0,0,0,true,-1,450,&out));assert(feed(&g,0,0,0,true,-1,460,&out) && out==PN_SHELF_PREVIOUS);
    out=-1;assert(!feed(&g,1,200,500,true,4,1000,&out));assert(!feed(&g,1,200,500,true,4,1599,&out));assert(feed(&g,1,205,502,true,4,1600,&out) && out==PN_SHELF_MORE+4);
    out=-1;assert(feed(&g,1,205,502,true,4,3000,&out) && out==-1);assert(feed(&g,0,0,0,true,-1,3010,&out));assert(feed(&g,0,0,0,true,-1,3020,&out) && out==-1);
    for(unsigned mode=0;mode<6;mode++){
        g=(pn_shelf_gesture_t){0};out=-1;assert(!feed(&g,1,400,500,true,1,0,&out));
        if(mode==0)assert(feed(&g,1,390,700,true,4,100,&out));
        if(mode==1)assert(feed(&g,1,350,505,true,1,100,&out));
        if(mode==2)(void)feed(&g,2,400,500,true,1,100,&out);
        if(mode==3)(void)feed(&g,1,400,500,false,1,100,&out);
        if(mode==4)(void)pn_shelf_gesture_feed(&g,false,true,1,400,500,true,1,100,&out);
        if(mode==5){g=(pn_shelf_gesture_t){0};assert(!feed(&g,1,400,150,true,-1,0,&out));}
        (void)feed(&g,1,mode==1?350:100,500,true,0,1000,&out);(void)feed(&g,0,0,0,true,-1,1010,&out);(void)feed(&g,0,0,0,true,-1,1020,&out);assert(out==-1 && !g.down);
    }
    for(int book=0;book<PN_CATALOG_PAGE_MAX;book++){g=(pn_shelf_gesture_t){0};out=-1;assert(!feed(&g,1,200,500,true,book,0,&out));assert(feed(&g,1,200,500,true,book,600,&out) && out==PN_SHELF_MORE+book);}
    g=(pn_shelf_gesture_t){0};out=-1;(void)feed(&g,1,500,500,true,0,0,&out);assert(feed(&g,1,100,500,true,0,100,&out));assert(pn_shelf_gesture_feed(&g,false,true,0,0,0,true,-1,200,&out));assert(pn_shelf_gesture_feed(&g,false,true,0,0,0,true,-1,210,&out) && out==-1);
    assert(PN_SHELF_TOGGLE>=PN_CATALOG_PAGE_MAX && PN_SHELF_CONTINUE>=PN_CATALOG_PAGE_MAX);
    g=(pn_shelf_gesture_t){0};out=-1;assert(!feed(&g,1,550,500,true,2,0,&out));
    assert(feed(&g,1,150,610,true,0,100,&out));assert(feed(&g,0,0,0,true,-1,110,&out));
    assert(feed(&g,0,0,0,true,-1,120,&out) && out==PN_SHELF_NEXT);

    // 首页书脊精确阈值与镜像检查：dx=±100,dy=49 通过；dx=±99,dy=0 与 dx=±100,dy=50 均不翻页且消费释放防误开书。
    // Exact Home-spines thresholds & mirrors: dx=+-100,dy=49 pass; dx=+-99,dy=0 and dx=+-100,dy=50 never page and consume release to prevent accidental opens.
    static const struct {int sx,sy,dx,dy,expect;} cases[]={
        {400,920,-100,49,PN_SHELF_NEXT},{400,920,-100,-49,PN_SHELF_NEXT},
        {400,920,-99,0,-1},{400,920,-100,50,-1},
        {200,920,100,49,PN_SHELF_PREVIOUS},{200,920,100,-49,PN_SHELF_PREVIOUS},
        {200,920,99,0,-1},{200,920,100,50,-1},
    };
    for(size_t i=0;i<sizeof cases/sizeof cases[0];i++){
        g=(pn_shelf_gesture_t){0};out=-1;
        assert(!feed_home(&g,true,true,7,1,cases[i].sx,cases[i].sy,true,1,0,&out));
        assert(feed_home(&g,true,true,7,1,cases[i].sx+cases[i].dx,cases[i].sy+cases[i].dy,true,2,80,&out) && out==-1);
        assert(feed_home(&g,true,true,7,0,0,0,true,-1,90,&out) && out==-1);
        assert(feed_home(&g,true,true,7,0,0,0,true,-1,100,&out) && out==cases[i].expect && !g.down);
    }
    // 过阈值再退回起点：不翻页且消费释放，不恢复轻点。/ Drag past threshold then return: no page turn and release stays consumed without restoring tap.
    g=(pn_shelf_gesture_t){0};out=-1;
    assert(!feed_home(&g,true,true,7,1,420,940,true,1,0,&out));
    assert(feed_home(&g,true,true,7,1,280,940,true,0,50,&out));
    assert(feed_home(&g,true,true,7,1,420,940,true,1,100,&out));
    assert(feed_home(&g,true,true,7,0,0,0,true,-1,110,&out) && feed_home(&g,true,true,7,0,0,0,true,-1,120,&out) && out==-1);
    // 竖滑取消、区外起手、拖动越出内容区、长按后拖动、单页、多指、读错、快照换代均不翻页且不串入轻点。
    // Vertical cancel, outside origin, leaving zone mid-drag, drag after hold, single page, multitouch, invalid read and snapshot change never page or leak taps.
    const int outside_y[]={300,600,796,813,1085,1150};
    for(size_t i=0;i<sizeof outside_y/sizeof outside_y[0];i++){
        g=(pn_shelf_gesture_t){0};out=-1;
        assert(!feed_home(&g,true,true,7,1,500,outside_y[i],true,-1,0,&out));
        assert(!feed_home(&g,true,true,7,1,200,940,true,1,60,&out));
        assert(!feed_home(&g,true,true,7,0,0,0,true,-1,70,&out) && !feed_home(&g,true,true,7,0,0,0,true,-1,80,&out) && out==-1);
    }
    // 拖动越出书脊内容区（y<814或y>=1085）立即取消并消费到释放。/ Leaving the spine zone (y<814 or y>=1085) cancels immediately and consumes through release.
    for(int bad_y=800;bad_y<=1090;bad_y+=290){
        g=(pn_shelf_gesture_t){0};out=-1;
        assert(!feed_home(&g,true,true,7,1,500,940,true,1,0,&out));
        assert(feed_home(&g,true,true,7,1,420,bad_y,true,-1,40,&out));
        assert(feed_home(&g,true,true,7,1,200,940,true,0,80,&out));
        assert(feed_home(&g,true,true,7,0,0,0,true,-1,90,&out) && feed_home(&g,true,true,7,0,0,0,true,-1,100,&out) && out==-1);
    }
    // 长按触发后即使再水平拖动也不得再翻页。/ Dragging after long-press activation must never also turn pages.
    g=(pn_shelf_gesture_t){0};out=-1;
    assert(!feed_home(&g,true,true,7,1,500,940,true,2,0,&out));
    assert(feed_home(&g,true,true,7,1,500,940,true,2,600,&out) && out==PN_SHELF_MORE+2);
    out=-1;assert(feed_home(&g,true,true,7,1,200,940,true,0,700,&out));
    assert(feed_home(&g,true,true,7,0,0,0,true,-1,710,&out) && feed_home(&g,true,true,7,0,0,0,true,-1,720,&out) && out==-1);
    // 单页（swipe=false）允许轻点/长按，拖动不翻页且防误开书。/ Single page (swipe=false) keeps tap/hold while drags neither page nor open books.
    g=(pn_shelf_gesture_t){0};out=-1;
    assert(!feed_home(&g,true,false,7,1,500,940,true,0,0,&out));
    assert(feed_home(&g,true,false,7,1,200,940,true,0,60,&out));
    assert(feed_home(&g,true,false,7,0,0,0,true,-1,70,&out) && feed_home(&g,true,false,7,0,0,0,true,-1,80,&out) && out==-1);
    // 过程中多指、读错或快照身份换代均取消候选并消费释放。/ Multitouch, read error or snapshot identity change mid-gesture cancels and consumes release.
    for(unsigned cancel=0;cancel<3;cancel++){
        g=(pn_shelf_gesture_t){0};out=-1;
        assert(!feed_home(&g,true,true,7,1,500,940,true,1,0,&out));
        if(cancel==0)assert(feed_home(&g,true,true,7,2,480,940,true,1,30,&out));
        if(cancel==1)assert(feed_home(&g,true,true,7,1,480,940,false,1,30,&out));
        if(cancel==2)assert(feed_home(&g,true,true,8,1,300,940,true,1,30,&out));
        assert(feed_home(&g,true,true,cancel==2?8:7,1,200,940,true,0,60,&out));
        assert(feed_home(&g,true,true,cancel==2?8:7,0,0,0,true,-1,70,&out) && feed_home(&g,true,true,cancel==2?8:7,0,0,0,true,-1,80,&out) && out==-1);
    }
    // 快照身份对等价重绘稳定，对页索引、模式和书目变化敏感。/ Snapshot identity stays stable on repaints and changes on page index, mode or book updates.
    pn_catalog_page_t page={.count=2,.index=0,.total=16,.more=true};
    strcpy(page.items[0].path,"/books/a.epub");strcpy(page.items[1].path,"/books/b.epub");
    pn_shelf_options_t opt={.home=true,.home_recent_style=PN_HOME_RECENT_SPINES};
    uint32_t id0=pn_shelf_gesture_identity(&page,&opt);
    assert(id0==pn_shelf_gesture_identity(&page,&opt));
    page.index=8;assert(pn_shelf_gesture_identity(&page,&opt)!=id0);page.index=0;
    opt.home_recent_style=PN_HOME_RECENT_LIST;assert(pn_shelf_gesture_identity(&page,&opt)!=id0);opt.home_recent_style=PN_HOME_RECENT_SPINES;
    strcpy(page.items[1].path,"/books/c.epub");assert(pn_shelf_gesture_identity(&page,&opt)!=id0);

    puts("shelf gestures: library and Home-spines thresholds, mirrors, zone bounds, hold isolation, single-page, multitouch/invalid/snapshot cancellation passed");return 0;
}
