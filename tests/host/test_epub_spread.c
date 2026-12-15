#include "pn_epub_app.h"
#include "pn_landscape_prefs.h"
#include "pn_orientation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static pn_epub_app_t app;
static uint64_t tick,body;
static pn_status_t present(void *ctx,const pn_frame_t *f,pn_refresh_t refresh){
    (void)ctx;(void)refresh;
    body=1;
    for(int y=50;y<f->height-60;y++)
        for(int x=0;x<f->width/2;x++)body=body*131+f->pixels[(size_t)y*f->stride+x];
    return PN_OK;
}
static pn_epub_location_t position(void){
    pn_epub_progress_t p;
    assert(pn_epub_app_progress(&app,&p)==PN_OK);
    return p.location;
}
static void turn(pn_reader_action_t action){
    assert(pn_epub_app_step(&app,action,++tick,present,NULL)==PN_OK);
}
static void check(pn_epub_location_t expected,uint64_t pixels){
    pn_epub_location_t at=position();
    fprintf(stderr,"%s %llu/%llu -> %s %llu/%llu pixels=%d\n",expected.path,
        (unsigned long long)expected.position.element,(unsigned long long)expected.position.offset,
        at.path,(unsigned long long)at.position.element,(unsigned long long)at.position.offset,body==pixels);
    assert(!strcmp(at.path,expected.path) && at.position.element==expected.position.element &&
           at.position.run==expected.position.run && at.position.offset==expected.position.offset && body==pixels);
}
static void roundtrip(void){
    pn_epub_location_t origin=position();
    uint64_t pixels=body;
    turn(PN_APP_NEXT);turn(PN_APP_PREVIOUS);check(origin,pixels);
    turn(PN_APP_PREVIOUS);
    pn_epub_location_t back=position();
    uint64_t prev=body;
    turn(PN_APP_PREVIOUS);turn(PN_APP_NEXT);check(back,prev);
    turn(PN_APP_NEXT);check(origin,pixels);
}
int main(int argc,char **argv){
    assert(argc==3);
    pn_pool_t pool;
    assert(!pn_pool_init(&pool,6u*1024u*1024u,NULL,NULL,NULL));
    pn_landscape_prefs_t prefs=pn_landscape_prefs_active();
    prefs.columns=PN_LAND_COL_DUAL;
    pn_landscape_prefs_set_active(&prefs);
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    assert(pn_epub_app_open(&app,&pool,argv[1],NULL,argv[2],44,++tick)==PN_OK);
    turn(PN_APP_OPEN);
    for(int i=0;i<5;i++)turn(PN_APP_NEXT);
    // 从自然边界向段中移动，模拟旧排版的续读点。 / Shift into a paragraph to simulate a saved anchor from another layout.
    pn_epub_location_t start=position();
    pn_epub_location_t natural=start;
    uint64_t natural_pixels=body;
    start.position.offset=7;
    assert(pn_epub_app_jump(&app,&start,++tick,present,NULL)==PN_OK);
    uint64_t pixels=body;
    assert(pn_epub_app_close(&app,++tick)==PN_OK);
    assert(pn_epub_app_open(&app,&pool,argv[1],NULL,argv[2],44,++tick)==PN_OK);
    turn(PN_APP_OPEN);check(start,pixels);roundtrip();
    assert(pn_epub_app_suspend(&app,++tick)==PN_OK);
    assert(pn_epub_app_resume(&app,++tick,present,NULL)==PN_OK);
    check(start,pixels);roundtrip();
    // 跳回自然页首后旧截点必须失效，再在第一栏内制造新截点。
    // A seek discards the old split. Place a new one inside the first pane.
    assert(pn_epub_app_jump(&app,&natural,++tick,present,NULL)==PN_OK);
    check(natural,natural_pixels);
    natural.position.offset+=3;
    assert(pn_epub_app_jump(&app,&natural,++tick,present,NULL)==PN_OK);
    roundtrip();
    pn_style_t style;
    assert(pn_epub_app_style_get(&app,&style)==PN_OK);
    style.pixels=36;
    assert(pn_epub_app_style_apply(&app,&style,++tick,present,NULL)==PN_OK);
    roundtrip();
    for(int i=0;i<100 && !strcmp(position().path,"a.xhtml");i++)turn(PN_APP_NEXT);
    assert(!strcmp(position().path,"b.xhtml"));
    pn_epub_location_t end=position();
    pixels=body;
    assert(pn_epub_app_jump(&app,&end,++tick,present,NULL)==PN_OK);
    turn(PN_APP_PREVIOUS);assert(!strcmp(position().path,"a.xhtml"));
    turn(PN_APP_NEXT);check(end,pixels);
    assert(pn_epub_app_close(&app,++tick)==PN_OK && !pool.used);
}
