/* 排版交互的呈现屏障和草稿。/ Typesetting interaction presentation barriers and drafts. */
#define _POSIX_C_SOURCE 200809L
#include "test_remove_indexes.h"
#include "pn_style_ui.h"
#include "pn_orientation.h"
#include "pn_chapter_art.h"
#include "pn_status_bar_ui.h"
#include "pn_settings_ui.h"
#include "pn_focus.h"
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
typedef struct {bool fail;bool capture;} screen_t;
static pn_status_t present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)profile;screen_t *s=ctx;const char *path=getenv("PN_STYLE_CAPTURE");
    if(s->capture && !s->fail && path){FILE *f=fopen(path,"wb");assert(f && fprintf(f,"P5\n684 1216\n255\n")>0);for(int y=0;y<1216;y++){uint8_t row[684];for(int x=0;x<684;x++)row[x]=(uint8_t)(pn_frame_get(frame,x,y)*17);assert(fwrite(row,1,sizeof row,f)==sizeof row);}assert(fclose(f)==0);}
    return s->fail?PN_IO:PN_OK;
}
static int style_focus_hit(void *ctx,int x,int y){return pn_style_ui_hit(ctx,x,y);}
static void assert_focus_disjoint(pn_style_ui_t *ui,size_t min_items){
    pn_focus_t focus;pn_focus_scan(&focus,style_focus_hit,ui,NULL,0);
    assert(focus.count>=min_items && focus.count<=PN_FOCUS_MAX);
    for(size_t i=0;i<focus.count;i++){
        const pn_focus_item_t *a=&focus.items[i];
        assert(a->width>=36 && a->height>=36);
        for(size_t j=i+1;j<focus.count;j++){
            const pn_focus_item_t *b=&focus.items[j];
            bool apart=(a->x+a->width<=b->x) || (b->x+b->width<=a->x) || (a->y+a->height<=b->y) || (b->y+b->height<=a->y);
            assert(apart);
        }
    }
}
static void copy_font(const char *source,const char *dest){
    FILE *in=fopen(source,"rb"),*out=fopen(dest,"wb");assert(in && out);
    unsigned char buffer[4096];size_t n;
    while((n=fread(buffer,1,sizeof buffer,in)))assert(fwrite(buffer,1,n,out)==n);
    assert(!ferror(in) && fclose(in)==0 && fclose(out)==0);
}
int main(void){char root[]="/tmp/pn-style-ui-XXXXXX";assert(mkdtemp(root));char book[384],state[384];snprintf(book,sizeof book,"%s/book.txt",root);snprintf(state,sizeof state,"%s/state",root);FILE *f=fopen(book,"wb");assert(f);assert(fputs("第一章 拾起阅读\n“今天也读几页吧。”\n",f)>=0);for(unsigned i=0;i<200;i++)assert(fputs("文字沿着清晰的行列展开。调整字距和段落间距，找到舒服的阅读节奏。\n",f)>=0);assert(fclose(f)==0);
    pn_pool_t pool;assert(pn_pool_init(&pool,2*1024*1024,NULL,NULL,NULL)==0);pn_reader_app_t app={0};screen_t screen={0};pn_style_ui_t ui={0};
    assert(pn_reader_app_open(&app,&pool,book,NULL,state,44,0)==PN_OK && pn_reader_app_step(&app,PN_APP_OPEN,1,present,&screen)==PN_OK);
    screen.fail=true;assert(pn_style_ui_open(&ui,&app,present,&screen)==PN_IO && !ui.presented);
    assert(pn_style_ui_event(&ui,PN_SUI_APPLY,2,present,&screen)==PN_BUSY && ui.active);
    screen.fail=false;screen.capture=true;assert(pn_style_ui_event(&ui,PN_SUI_RETRY,2,present,&screen)==PN_OK && ui.presented);
    /* 验证两分页全部可交互热区均被焦点扫描识别且严格两两不重叠。/ Verify all interactive hit rects on both tabs are discovered and strictly pairwise disjoint. */
    assert_focus_disjoint(&ui,28);
    assert(pn_style_ui_event(&ui,PN_SUI_TAB+1,2,present,&screen)==PN_OK && ui.tab==1);
    assert_focus_disjoint(&ui,16);
    assert(pn_style_ui_event(&ui,PN_SUI_TAB,2,present,&screen)==PN_OK && ui.tab==0);
    /* 基础排版页（Tab 0）：5 行 × 2 列半宽卡片（阅读方向|字号、行距|段距、边距|边距详调、首行缩进|字间距、字重|清晰度）。
     * Basic tab (Tab 0): 5x2 half-width cards (Direction|Size, Line|Para, Margin|MarginDetails, Indent|Tracking, Weight|Clarity). */
    {static const struct {int row,col;unsigned field;} grid[8]={
         {0,1,0},{1,0,1},{1,1,2},{2,0,5},{3,0,3},{3,1,4},{4,0,9},{4,1,10}
     };
     for(unsigned i=0;i<8;i++){
         int left=32+grid[i].col*320,top=470+grid[i].row*126;
         /* 卡片上方标签区不误触发步进；中段数值区为防误触死区。/ Label band never triggers steppers; center value band is a dead zone. */
         assert(pn_style_ui_hit(&ui,left+40,top+20)==-1);
         assert(pn_style_ui_hit(&ui,left+150,top+72)==-1);
         assert(pn_style_ui_hit(&ui,left+40,top+72)==PN_SUI_FIELD+(int)grid[i].field*2);
         if(grid[i].field==3)continue;
         int hit=pn_style_ui_hit(&ui,left+260,top+72);
         assert(hit==PN_SUI_FIELD+(int)grid[i].field*2+1);
         assert(pn_style_ui_event(&ui,hit,2,present,&screen)==PN_OK && !ui.more);
     }}
    for(unsigned i=0;i<2;i++){int hit=pn_style_ui_hit(&ui,70,916);assert(hit==PN_SUI_FIELD+6);assert(pn_style_ui_event(&ui,hit,2,present,&screen)==PN_OK);}
    /* 列间隙、行间隙与卡片间隙不误触。/ Column gutters, row gaps and card gutters return -1. */
    assert(pn_style_ui_hit(&ui,340,620)==-1 && pn_style_ui_hit(&ui,100,586)==-1 && pn_style_ui_hit(&ui,100,486)==-1 && pn_style_ui_hit(&ui,182,535)==-1);
    /* 预览卡全区统一进入全屏预览；阅读方向与字号同行，边距与边距详调同行。
     * Entire preview card opens preview; direction pairs with size, and margin pairs with margin details. */
    assert(pn_style_ui_hit(&ui,300,200)==PN_SUI_PREVIEW && pn_style_ui_hit(&ui,330,160)==PN_SUI_PREVIEW);
    assert(pn_style_ui_hit(&ui,100,535)==PN_SUI_DIRECTION_H && pn_style_ui_hit(&ui,250,535)==PN_SUI_DIRECTION_V);
    assert(pn_style_ui_hit(&ui,500,775)==PN_SUI_MARGINS && pn_style_ui_hit(&ui,260,735)==-1 && pn_style_ui_hit(&ui,260,785)==PN_SUI_FIELD+11);
    assert(pn_style_ui_hit(&ui,180,420)==PN_SUI_TAB && pn_style_ui_hit(&ui,500,420)==PN_SUI_TAB+1);
    assert(pn_style_ui_hit(&ui,100,60)==PN_SUI_CANCEL && pn_style_ui_hit(&ui,600,90)==PN_SUI_RESET && pn_style_ui_hit(&ui,150,1150)==-1 && pn_style_ui_hit(&ui,291,1150)==-1 && pn_style_ui_hit(&ui,292,1150)==PN_SUI_APPLY && pn_style_ui_hit(&ui,300,1150)==PN_SUI_APPLY);
    assert(pn_style_ui_event(&ui,PN_SUI_MORE,2,present,&screen)==PN_OK && !ui.more && pn_style_ui_hit(&ui,100,60)==PN_SUI_CANCEL);
    assert(pn_style_ui_event(&ui,PN_SUI_BACK_MAIN,2,present,&screen)==PN_OK && !ui.more);
    assert(ui.draft.pixels==46 && ui.draft.line_percent==150 && ui.draft.gap_percent==45 && ui.draft.indent_em==0 && ui.draft.margin==48 && ui.draft.gl_before_clear==12 && ui.draft.tracking_percent==5 && ui.draft.weight==1 && ui.draft.clarity==1);
    /* 档位项首尾循环：清晰度从黑白再右切回到标准，再左切回黑白；字重从细左切到特粗；数值项字号到上限仍停住。
     * Option fields wrap: sharpness steps right from black-and-white back to standard and left again to black-and-white; weight steps left from light to heaviest; numeric size still stops at its limit. */
    {pn_style_t keep=ui.draft;ui.draft.clarity=3;assert(pn_style_ui_event(&ui,PN_SUI_FIELD+10*2+1,2,present,&screen)==PN_OK && ui.draft.clarity==0);
     assert(pn_style_ui_event(&ui,PN_SUI_FIELD+10*2,2,present,&screen)==PN_OK && ui.draft.clarity==3);
     ui.draft.weight=-1;assert(pn_style_ui_event(&ui,PN_SUI_FIELD+9*2,2,present,&screen)==PN_OK && ui.draft.weight==-2);
     ui.draft.reading_line=2;assert(pn_style_ui_event(&ui,PN_SUI_FIELD+6*2+1,2,present,&screen)==PN_OK && ui.draft.reading_line==3);
     assert(pn_style_ui_event(&ui,PN_SUI_FIELD+6*2+1,2,present,&screen)==PN_OK && ui.draft.reading_line==0);
     ui.draft.margin=20;assert(pn_style_ui_event(&ui,PN_SUI_FIELD+5*2,2,present,&screen)==PN_OK && ui.draft.margin==48);
     assert(pn_style_ui_event(&ui,PN_SUI_DIRECTION_V,2,present,&screen)==PN_OK && ui.draft.vertical);
     assert(pn_style_ui_event(&ui,PN_SUI_DIRECTION_V,2,present,&screen)==PN_OK && ui.draft.vertical);
     assert(pn_style_ui_event(&ui,PN_SUI_DIRECTION_H,2,present,&screen)==PN_OK && !ui.draft.vertical);
     assert(pn_style_ui_event(&ui,PN_SUI_DIRECTION,2,present,&screen)==PN_OK && ui.draft.vertical);
     assert(pn_style_ui_event(&ui,PN_SUI_DIRECTION,2,present,&screen)==PN_OK && !ui.draft.vertical);
     ui.draft.pixels=PN_STYLE_BODY_MAX_PIXELS-2;
     assert(pn_style_ui_event(&ui,PN_SUI_FIELD+1,2,present,&screen)==PN_OK && ui.draft.pixels==PN_STYLE_BODY_MAX_PIXELS);
     assert(pn_style_ui_event(&ui,PN_SUI_FIELD+1,2,present,&screen)==PN_EMPTY && ui.draft.pixels==PN_STYLE_BODY_MAX_PIXELS);ui.draft=keep;}
    // 图库顺序与持久ID分离，只展示无、4、7；返回/选图均不保存。/ Gallery order is separate from IDs and lists only None, 4 and 7; Back/select never save.
    assert(!ui.draft.background && pn_style_ui_event(&ui,PN_SUI_BACKGROUND,2,present,&screen)==PN_OK && ui.backgrounds);
    {const int ids[]={0,4,7};for(unsigned i=0;i<3;i++)assert(pn_style_ui_hit(&ui,100+(int)i*212,220)==PN_SUI_BACKGROUND_ITEM+ids[i]);}
    assert(pn_style_ui_hit(&ui,100,506)==-1 && pn_style_ui_hit(&ui,524,792)==-1);
    assert(pn_style_ui_event(&ui,PN_SUI_BACKGROUND_ITEM+1,2,present,&screen)==PN_EMPTY && ui.backgrounds && !ui.draft.background);
    assert(pn_style_ui_hit(&ui,235,300)==-1 && pn_style_ui_hit(&ui,100,60)==PN_SUI_BACKGROUND_BACK);
    assert(pn_style_ui_event(&ui,PN_SUI_BACKGROUND_ITEM+7,2,present,&screen)==PN_OK && !ui.backgrounds && ui.draft.background==7);
    assert(pn_style_ui_event(&ui,PN_SUI_BACKGROUND,2,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_CANCEL,2,present,&screen)==PN_OK && ui.active && !ui.backgrounds && ui.draft.background==7);
    {const unsigned ids[]={0,4,7,0};ui.draft.background=0;for(unsigned i=1;i<4;i++){assert(pn_style_ui_event(&ui,PN_SUI_FIELD+11*2+1,2,present,&screen)==PN_OK && ui.draft.background==ids[i]);}assert(pn_style_ui_event(&ui,PN_SUI_FIELD+11*2,2,present,&screen)==PN_OK && ui.draft.background==7);}
    /* 预设与恢复默认只改草稿；切换到「样式与显示」分页核对全部八张分组卡片及返回保持当前分页。
     * Presets and restore-defaults change only the draft; switch to the Style & Display tab to verify all 8 grouped cards and tab retention across sub-pages. */
    assert(pn_style_ui_hit(&ui,100,350)==PN_SUI_PRESET && pn_style_ui_hit(&ui,264,350)==PN_SUI_PRESET+1 && pn_style_ui_hit(&ui,420,350)==PN_SUI_PRESET+2 && pn_style_ui_hit(&ui,570,350)==PN_LPICK_OPEN);
    assert(pn_style_ui_event(&ui,PN_SUI_PRESET+1,2,present,&screen)==PN_OK && ui.draft.pixels==36 && ui.draft.line_percent==125 && ui.draft.margin==24 && ui.draft.tracking_percent==0 && ui.draft.background==7);
    assert(pn_style_ui_event(&ui,PN_SUI_PRESET+2,2,present,&screen)==PN_OK && ui.draft.pixels==56);
    assert(pn_style_ui_event(&ui,PN_SUI_RESET,2,present,&screen)==PN_OK && ui.draft.pixels==44 && ui.draft.line_percent==145 && ui.draft.gap_percent==40 && ui.draft.indent_em==2 && ui.draft.margin==32 && !ui.draft.background);
    {pn_style_t reset=ui.draft;assert(pn_style_ui_event(&ui,PN_SUI_PRESET,2,present,&screen)==PN_OK && !memcmp(&reset,&ui.draft,sizeof reset));}
    assert(pn_style_ui_hit(&ui,300,250)==PN_SUI_PREVIEW && pn_style_ui_hit(&ui,300,1100)==-1);
    assert(pn_style_ui_event(&ui,PN_SUI_TAB+1,2,present,&screen)==PN_OK && ui.tab==1);
    assert(pn_style_ui_hit(&ui,180,560)==PN_SUI_FONTS && pn_style_ui_hit(&ui,500,560)==PN_SUI_BACKGROUND);
    assert(pn_style_ui_hit(&ui,180,690)==PN_SUI_CHAPTER && pn_style_ui_hit(&ui,500,690)==PN_SUI_QUOTE);
    assert(pn_style_ui_hit(&ui,180,865)==PN_SUI_GUIDE && pn_style_ui_hit(&ui,500,865)==PN_SUI_STATUS_BAR);
    assert(pn_style_ui_hit(&ui,180,995)==PN_SUI_TOGGLE_BARS && pn_style_ui_hit(&ui,500,995)==PN_SUI_FIELD+24 && !ui.draft.hide_images);
    assert(pn_style_ui_hit(&ui,340,995)==-1 && pn_style_ui_hit(&ui,180,780)==-1 && pn_style_ui_hit(&ui,570,500)==-1);
    assert(pn_style_ui_event(&ui,PN_SUI_FIELD+24,2,present,&screen)==PN_OK && ui.draft.hide_images);
    {pn_style_t current;assert(pn_reader_app_style_get(&app,&current)==PN_OK && !current.hide_images);}
    assert(pn_style_ui_event(&ui,PN_SUI_FIELD+25,2,present,&screen)==PN_OK && !ui.draft.hide_images);
    /* 样式与显示页接入共享可视化「状态栏设置」子页（对本书独立，支持恢复全局），并在「边距与栏位」保留单书去上下栏开关。
     * Style tab opens shared visual Status Bar Settings (per-book independent with restore-global); bar-less toggle stays on Margins and via PN_SUI_TOGGLE_BARS. */
    pn_status_bar_prefs_t global_sb=pn_status_bar_prefs_default();
    global_sb.enabled=1;global_sb.position=PN_SBAR_POS_BOTTOM;
    {pn_media_t sm;pn_media_init(&sm);assert(pn_media_attach(&sm,1)==PN_OK);assert(pn_settings_save_status_bar(&sm,state,&global_sb)==PN_OK);}
    pn_status_bar_set_active(&global_sb);
    assert(pn_reader_app_style_is_inherited(&app) && pn_reader_app_status_bar_is_inherited(&app) && !pn_status_bar_has_book_override());
    assert(pn_style_ui_hit(&ui,500,865)==PN_SUI_STATUS_BAR && !ui.draft.hide_bars);
    assert(pn_style_ui_event(&ui,PN_SUI_TOGGLE_BARS,2,present,&screen)==PN_OK && ui.draft.hide_bars==1);
    assert(pn_style_ui_event(&ui,PN_SUI_STATUS_BAR,2,present,&screen)==PN_OK && ui.status_bar_page);
    /* 跟随全局态底部为提示条（不触发恢复全局按钮），修改任意项后转为本书独立并显示「恢复全局状态栏 / 本书恢复默认」。
     * While following global, footer is informational; editing any field creates a per-book override and shows Restore Global / Reset Book Default buttons. */
    assert(pn_style_ui_hit(&ui,180,1050)==-1);
    assert(pn_style_ui_hit(&ui,480,710)==PN_SUI_SBAR_ACTION+PN_SBAR_UI_STEP_BASE+1);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_STEP_BASE+1,2,present,&screen)==PN_OK);
    assert(ui.sbar_step_mult==5 && !ui.status_bar_changed && pn_reader_app_status_bar_is_inherited(&app));
    assert(pn_style_ui_hit(&ui,360,480)==PN_SUI_SBAR_ACTION+PN_SBAR_UI_POS_TOP);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_POS_TOP,2,present,&screen)==PN_OK && ui.status_bar_changed && !ui.draft.hide_bars);
    assert(!pn_reader_app_status_bar_is_inherited(&app) && pn_status_bar_has_book_override());
    assert(pn_status_bar_active().enabled==1 && pn_status_bar_active().position==PN_SBAR_POS_TOP);
    assert(pn_status_bar_global().enabled==1 && pn_status_bar_global().position==PN_SBAR_POS_BOTTOM);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_SLOT_BASE+1,2,present,&screen)==PN_OK && ui.sbar_pick_slot==1);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_PICK_BASE+PN_SBAR_SLOT_BOOK,2,present,&screen)==PN_OK && ui.sbar_pick_slot==-1 && pn_status_bar_active().slots[1]==PN_SBAR_SLOT_BOOK);
    /* 验证全局 status_bar.{a,b} 未被本书独立设置覆盖。/ Verify global status_bar.{a,b} was untouched by the per-book override. */
    {pn_media_t sm;pn_media_init(&sm);assert(pn_media_attach(&sm,1)==PN_OK);pn_status_bar_prefs_t loaded={0};assert(pn_settings_load_status_bar(&sm,state,&loaded)==PN_OK && loaded.enabled==1 && loaded.position==PN_SBAR_POS_BOTTOM);}
    assert(pn_style_ui_hit(&ui,160,882)==PN_SUI_SBAR_ACTION+PN_SBAR_UI_TOP_LEFT_DEC);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_TOP_LEFT_DEC,2,present,&screen)==PN_OK);
    assert(pn_status_bar_active().top_left_px==-10 && pn_status_bar_global().top_left_px==0);
    assert(pn_style_ui_hit(&ui,180,1050)==PN_SUI_SBAR_ACTION+PN_SBAR_UI_USE_GLOBAL && pn_style_ui_hit(&ui,520,1050)==PN_SUI_SBAR_ACTION+PN_SBAR_UI_RESET);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_RESET,2,present,&screen)==PN_OK && !pn_status_bar_active().enabled && !pn_reader_app_status_bar_is_inherited(&app));
    assert(pn_status_bar_active().top_left_px==0);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_USE_GLOBAL,2,present,&screen)==PN_OK && pn_reader_app_status_bar_is_inherited(&app) && !pn_status_bar_has_book_override() && pn_status_bar_active().position==PN_SBAR_POS_BOTTOM);
    assert(pn_style_ui_hit(&ui,180,1050)==-1);
    assert(pn_style_ui_event(&ui,PN_SUI_SBAR_ACTION+PN_SBAR_UI_BACK,2,present,&screen)==PN_OK && !ui.status_bar_page && ui.tab==1);
    assert(pn_style_ui_event(&ui,PN_SUI_TOGGLE_BARS,2,present,&screen)==PN_OK && ui.draft.hide_bars==1);
    assert(pn_style_ui_event(&ui,PN_SUI_TAB,2,present,&screen)==PN_OK && ui.tab==0);
    assert(pn_style_ui_hit(&ui,500,775)==PN_SUI_MARGINS);
    assert(pn_style_ui_event(&ui,PN_SUI_TAB+1,2,present,&screen)==PN_OK && ui.tab==1);
    pn_style_t guide_origin=ui.draft;
    assert(pn_style_ui_hit(&ui,180,865)==PN_SUI_GUIDE);
    assert(pn_style_ui_event(&ui,PN_SUI_GUIDE,2,present,&screen)==PN_OK && ui.guide_from_panel);
    assert(pn_style_ui_event(&ui,PN_SUI_GUIDE_STYLE+2,2,present,&screen)==PN_OK && ui.draft.reading_line==2);
    assert(pn_style_ui_event(&ui,PN_SUI_APPLY,2,present,&screen)==PN_OK && ui.active && !ui.guide_sheet && ui.tab==1);
    assert(pn_reader_app_style_is_inherited(&app));
    assert(ui.draft.hide_bars==guide_origin.hide_bars);

    /* 样式与显示页第二行左格直达「章节标题」子页，子页不再重复阅读线两行。/ Style tab row 1 left opens the Chapter Title sub-page directly, without duplicate reading-line rows. */
    assert(pn_style_ui_hit(&ui,180,690)==PN_SUI_CHAPTER && pn_style_ui_event(&ui,PN_SUI_CHAPTER,2,present,&screen)==PN_OK && ui.chapter_page);
    assert(pn_style_ui_hit(&ui,280,410)==PN_SUI_CHAPTER_ADJ+5 && pn_style_ui_event(&ui,PN_SUI_CHAPTER_ADJ+5,2,present,&screen)==PN_OK && ui.draft.chapter_scale_percent==130);
    assert(pn_style_ui_hit(&ui,275,650)==PN_SUI_TYPE_ADJ+1 && pn_style_ui_event(&ui,PN_SUI_TYPE_ADJ+1,2,present,&screen)==PN_OK && ui.draft.chapter_style);
    assert(pn_style_ui_hit(&ui,182,670)==PN_SUI_DESIGNS && pn_style_ui_event(&ui,PN_SUI_DESIGNS,2,present,&screen)==PN_OK);
    assert(pn_style_ui_hit(&ui,340,460)==-1 && pn_style_ui_hit(&ui,70,90)==PN_SUI_CHAPTER_BACK);
    assert(pn_style_ui_event(&ui,PN_SUI_CANCEL,2,present,&screen)==PN_OK && ui.chapter_page && !ui.chapter_gallery);
    assert(pn_style_ui_event(&ui,PN_SUI_DESIGNS,2,present,&screen)==PN_OK);
    assert(pn_style_ui_hit(&ui,100,250)==PN_SUI_DESIGN_PICK+PN_CHAPTER_ORIGINAL);
    assert(pn_style_ui_event(&ui,pn_style_ui_hit(&ui,550,1120),2,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_DESIGN_PICK+PN_CHAPTER_RETIRED_13,2,present,&screen)==PN_EMPTY && ui.chapter_gallery);
    assert(pn_style_ui_hit(&ui,510,918)==-1);
    int stepped=pn_style_ui_hit(&ui,160,690);
    assert(stepped==PN_SUI_DESIGN_PICK+PN_CHAPTER_TYPEBLOCK && pn_style_ui_event(&ui,stepped,2,present,&screen)==PN_OK);
    assert(ui.draft.chapter_style==PN_CHAPTER_TYPEBLOCK && !ui.chapter_gallery);
    assert(pn_style_ui_event(&ui,PN_SUI_DESIGNS,2,present,&screen)==PN_OK && ui.chapter_gallery_page==1);
    assert(pn_style_ui_event(&ui,pn_style_ui_hit(&ui,550,1120),2,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,pn_style_ui_hit(&ui,510,918),2,present,&screen)==PN_OK && ui.draft.chapter_style==PN_CHAPTER_DIAMOND_TAB);
    assert(pn_style_ui_event(&ui,PN_SUI_DESIGNS,2,present,&screen)==PN_OK && ui.chapter_gallery_page==2);
    assert(pn_style_ui_event(&ui,pn_style_ui_hit(&ui,100,1120),2,present,&screen)==PN_OK && ui.chapter_gallery_page==1);
    int design=pn_style_ui_hit(&ui,160,480);
    assert(design==PN_SUI_DESIGN_PICK+PN_CHAPTER_RIBBON && pn_style_ui_event(&ui,design,2,present,&screen)==PN_OK);
    pn_style_t before_apply;assert(pn_reader_app_style_get(&app,&before_apply)==PN_OK);
    assert(ui.draft.chapter_style==PN_CHAPTER_RIBBON && before_apply.chapter_style==PN_CHAPTER_ORIGINAL && !ui.chapter_gallery);
    assert(pn_style_ui_hit(&ui,620,650)==PN_SUI_STYLE_FONT && pn_style_ui_event(&ui,PN_SUI_STYLE_FONT,2,present,&screen)==PN_OK);
    assert(pn_style_ui_hit(&ui,300,185)==PN_SUI_FONT_PICK+PN_STYLE_FONT_FALLBACK);
    assert(pn_style_ui_event(&ui,PN_SUI_FONT_PICK+PN_STYLE_FONT_FALLBACK,2,present,&screen)==PN_OK && ui.draft.chapter_face==1);
    assert(pn_style_ui_hit(&ui,275,775)==PN_SUI_TYPE_ADJ+5 && pn_style_ui_event(&ui,PN_SUI_TYPE_ADJ+5,2,present,&screen)==PN_OK && ui.draft.chapter_italic);
    assert(pn_style_ui_hit(&ui,500,786)==-1 && pn_style_ui_hit(&ui,100,900)==-1);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_BACK,2,present,&screen)==PN_OK && ui.tab==1);
    assert(pn_style_ui_hit(&ui,500,690)==PN_SUI_QUOTE && pn_style_ui_event(&ui,PN_SUI_QUOTE,2,present,&screen)==PN_OK && ui.quote_page);
    assert(pn_style_ui_hit(&ui,275,410)==PN_SUI_TYPE_ADJ+7 && pn_style_ui_event(&ui,PN_SUI_TYPE_ADJ+7,2,present,&screen)==PN_OK && ui.draft.quote_flags==PN_STYLE_QUOTE_ENABLED);
    assert(pn_style_ui_hit(&ui,620,410)==PN_SUI_TYPE_ADJ+9 && pn_style_ui_event(&ui,PN_SUI_TYPE_ADJ+9,2,present,&screen)==PN_OK && ui.draft.quote_scale_percent==105);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_RESET,2,present,&screen)==PN_OK && !ui.draft.quote_flags && !ui.draft.quote_scale_percent && ui.draft.chapter_style);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_BACK,2,present,&screen)==PN_OK && !ui.quote_page && !ui.chapter_page);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER,2,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_RESET,2,present,&screen)==PN_OK && ui.draft.chapter_scale_percent==0);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_BACK,2,present,&screen)==PN_OK && !ui.chapter_page);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS,2,present,&screen)==PN_OK && ui.margins && !ui.margins_from_bg);
    assert(pn_style_ui_hit(&ui,100,60)==PN_SUI_MARGINS_BACK && pn_style_ui_hit(&ui,600,90)==PN_SUI_MARGINS_RESET && pn_style_ui_hit(&ui,300,440)==PN_SUI_TOGGLE_BARS);
    /* 放大后的 108x108 边距详调命中区覆盖卡片全高，便于手指点击。/ Enlarged 108x108 margin stepper hit targets cover the full stepper row height. */
    assert(pn_style_ui_hit(&ui,130,500)==PN_SUI_MARGIN_ADJ && pn_style_ui_hit(&ui,230,590)==PN_SUI_MARGIN_ADJ+1 && pn_style_ui_hit(&ui,450,890)==PN_SUI_MARGIN_ADJ+14 && pn_style_ui_hit(&ui,550,980)==PN_SUI_MARGIN_ADJ+15);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+1,2,present,&screen)==PN_OK && ui.draft.margin_top==2);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+3,2,present,&screen)==PN_OK && ui.draft.margin_bottom==2);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+5,2,present,&screen)==PN_OK && pn_style_margin_left(&ui.draft)==34 && pn_style_margin_right(&ui.draft)==32);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+7,2,present,&screen)==PN_OK && pn_style_margin_right(&ui.draft)==34);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+9,2,present,&screen)==PN_OK && ui.draft.bg_margin_top==2);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+11,2,present,&screen)==PN_OK && ui.draft.bg_margin_bottom==2);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+13,2,present,&screen)==PN_OK && ui.draft.bg_margin_left==2);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGIN_ADJ+15,2,present,&screen)==PN_OK && ui.draft.bg_margin_right==2);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS_RESET,2,present,&screen)==PN_OK && !ui.draft.hide_bars && !ui.draft.margin_top && !ui.draft.bg_margin_left && pn_style_margin_left(&ui.draft)==32 && pn_style_margin_right(&ui.draft)==32);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS_BACK,2,present,&screen)==PN_OK && !ui.margins && !ui.backgrounds);
    assert(pn_style_ui_event(&ui,PN_SUI_BACKGROUND,2,present,&screen)==PN_OK && ui.backgrounds && pn_style_ui_hit(&ui,340,1140)==PN_SUI_MARGINS);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS,2,present,&screen)==PN_OK && ui.margins && ui.margins_from_bg);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS_BACK,2,present,&screen)==PN_OK && !ui.margins && ui.backgrounds);
    assert(pn_style_ui_event(&ui,PN_SUI_BACKGROUND_BACK,2,present,&screen)==PN_OK && !ui.backgrounds);
    screen.capture=false;const char *preview_path=getenv("PN_STYLE_PREVIEW_CAPTURE");if(preview_path){assert(setenv("PN_STYLE_CAPTURE",preview_path,1)==0);screen.capture=true;}
    assert(pn_style_ui_event(&ui,PN_SUI_PREVIEW,3,present,&screen)==PN_OK && ui.preview);assert(pn_style_ui_hit(&ui,300,400)==PN_SUI_FORM);screen.capture=false;
    assert(pn_style_ui_event(&ui,PN_SUI_FORM,3,present,&screen)==PN_OK && !ui.preview);assert(pn_style_ui_event(&ui,PN_SUI_CANCEL,4,present,&screen)==PN_OK && !ui.active);
    pn_style_t style;assert(pn_reader_app_style_get(&app,&style)==PN_OK && style.pixels==44);
    /* 先应用单书特殊排版，再点击“使用全局”清除单书覆盖并立即采用全局排版；同时验证单书状态栏挂起/重开隔离与阅读线/边距/章节/背景子页的恢复全局动作。
     * Apply per-book override first, then tap "Use Global" to clear override and adopt global style; also verify per-book status-bar suspend/reopen isolation and sub-page restore-global actions. */
    {pn_media_t sm;pn_media_init(&sm);assert(pn_media_attach(&sm,1)==PN_OK);pn_style_t gs=pn_style_default(52);gs.reading_line=1;gs.reading_line_dash=16;gs.margin_top=12;gs.chapter_scale_percent=140;gs.background=4;assert(pn_style_global_save(&sm,state,&gs)==PN_OK);}
    assert(pn_style_ui_open(&ui,&app,present,&screen)==PN_OK && pn_style_ui_event(&ui,PN_SUI_FIELD+1,5,present,&screen)==PN_OK && pn_style_ui_event(&ui,PN_SUI_APPLY,5,present,&screen)==PN_OK && !ui.active);
    assert(pn_reader_app_style_get(&app,&style)==PN_OK && style.pixels==46 && !pn_reader_app_style_is_inherited(&app));
    /* 验证边距/章节/背景子页的「恢复全局」命中与草稿同步。/ Verify restore-global hit and draft sync in margins, chapter, and background sub-pages. */
    assert(pn_style_ui_open(&ui,&app,present,&screen)==PN_OK);
    // 草稿返回、应用和次操作间隔在左右横屏共用。/ Both hands share draft back, apply and the action gap.
    for(int hand=0;hand<2;hand++){
        pn_ui_set_orientation(hand?PN_ORIENT_LANDSCAPE_L:PN_ORIENT_LANDSCAPE_R);
        assert(pn_style_ui_hit(&ui,130,90)==PN_SUI_CANCEL);
        assert(pn_style_ui_hit(&ui,130,250)==PN_SUI_TAB+1);
        assert(pn_style_ui_hit(&ui,292,592)==PN_SUI_USE_GLOBAL);
        assert(pn_style_ui_hit(&ui,728,620)==-1 && pn_style_ui_hit(&ui,747,620)==-1);
        assert(pn_style_ui_hit(&ui,748,592)==PN_SUI_APPLY && pn_style_ui_hit(&ui,1183,663)==PN_SUI_APPLY);
        assert(pn_style_ui_hit(&ui,1184,663)==-1 && pn_style_ui_hit(&ui,748,664)==-1);
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS,6,present,&screen)==PN_OK && pn_style_ui_hit(&ui,560,356)==PN_SUI_MARGINS_GLOBAL);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS_GLOBAL,6,present,&screen)==PN_OK && ui.draft.margin_top==12);
    assert(pn_style_ui_event(&ui,PN_SUI_MARGINS_BACK,6,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER,6,present,&screen)==PN_OK && pn_style_ui_hit(&ui,540,1000)==PN_SUI_CHAPTER_GLOBAL);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_GLOBAL,6,present,&screen)==PN_OK && ui.draft.chapter_scale_percent==140);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_BACK,6,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_BACKGROUND,6,present,&screen)==PN_OK && pn_style_ui_hit(&ui,560,154)==PN_SUI_BG_GLOBAL);
    assert(pn_style_ui_event(&ui,PN_SUI_BG_GLOBAL,6,present,&screen)==PN_OK && !ui.backgrounds && ui.draft.background==4);
    assert(pn_style_ui_event(&ui,PN_SUI_USE_GLOBAL,6,present,&screen)==PN_OK && !ui.active);
    assert(pn_reader_app_style_get(&app,&style)==PN_OK && style.pixels==52 && pn_reader_app_style_is_inherited(&app));
    /* 验证半屏阅读线微调卡：修改保存转为本书独立 -> 再点「用全局」并保存，恢复为跟随全局。
     * Verify live reading-line half-sheet: edit+save creates per-book override, then Restore Global + Save returns to following global. */
    assert(pn_style_ui_open_guide(&ui,&app,7,present,&screen)==PN_OK && ui.guide_sheet);
    assert(pn_style_ui_event(&ui,PN_SUI_GUIDE_STYLE,7,present,&screen)==PN_OK);
    assert(pn_style_ui_hit(&ui,290,840)==-1 && pn_style_ui_event(&ui,PN_SUI_GUIDE_ADJ+1,7,present,&screen)==PN_EMPTY);
    // 两侧横屏使用同一逻辑热区，顶栏只返回。/ Both landscape modes share logical targets and Back is the only header action.
    for(int hand=0;hand<2;hand++){
        pn_ui_set_orientation(hand?PN_ORIENT_LANDSCAPE_L:PN_ORIENT_LANDSCAPE_R);
        assert(pn_style_ui_hit(&ui,840,250)==-1);
        assert(pn_style_ui_hit(&ui,1130,40)==-1 && pn_style_ui_hit(&ui,984,42)==-1);
        assert(pn_style_ui_hit(&ui,600,36)==PN_SUI_CANCEL && pn_style_ui_hit(&ui,610,610)==PN_SUI_GUIDE_GLOBAL);
        assert(pn_style_ui_hit(&ui,890,620)==-1 && pn_style_ui_hit(&ui,900,602)==PN_SUI_APPLY && pn_style_ui_hit(&ui,1192,620)==-1);
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_style_ui_hit(&ui,480,640)==-1 && pn_style_ui_hit(&ui,600,650)==-1 && pn_style_ui_hit(&ui,120,1170)==PN_SUI_GUIDE_GLOBAL && pn_style_ui_hit(&ui,500,1170)==PN_SUI_APPLY);
    assert(pn_style_ui_event(&ui,PN_SUI_GUIDE_STYLE+3,7,present,&screen)==PN_OK && ui.draft.reading_line==3);
    assert(pn_style_ui_hit(&ui,290,840)==PN_SUI_GUIDE_ADJ+1 && pn_style_ui_hit(&ui,290,950)==-1);
    assert(pn_style_ui_event(&ui,PN_SUI_APPLY,7,present,&screen)==PN_OK && !ui.active && !pn_reader_app_style_is_inherited(&app));
    assert(pn_style_ui_open_guide(&ui,&app,8,present,&screen)==PN_OK && ui.guide_sheet);
    assert(pn_style_ui_event(&ui,PN_SUI_GUIDE_GLOBAL,8,present,&screen)==PN_OK && ui.draft.reading_line==1 && ui.draft.reading_line_dash==16);
    assert(pn_style_ui_event(&ui,PN_SUI_APPLY,8,present,&screen)==PN_OK && !ui.active && pn_reader_app_style_is_inherited(&app));
    /* 验证单书独立状态栏在挂起/恢复/重开时的严格隔离。/ Verify strict per-book status-bar isolation across suspend, resume, and reopen. */
    pn_status_bar_prefs_t book_top=pn_status_bar_prefs_default();book_top.enabled=1;book_top.position=PN_SBAR_POS_TOP;
    book_top.font_px=27;book_top.margin_px=80;
    assert(pn_reader_app_status_bar_save(&app,&book_top)==PN_OK && !pn_reader_app_status_bar_is_inherited(&app) && pn_status_bar_active().position==PN_SBAR_POS_TOP);
    assert(pn_reader_app_suspend(&app,9)==PN_OK && !pn_status_bar_has_book_override() && pn_status_bar_active().position==PN_SBAR_POS_BOTTOM);
    assert(pn_reader_app_resume(&app,10,present,&screen)==PN_OK && pn_status_bar_has_book_override() && pn_status_bar_active().position==PN_SBAR_POS_TOP);
    assert(pn_reader_app_close(&app,11)==PN_OK && !pn_status_bar_has_book_override() && pn_status_bar_active().position==PN_SBAR_POS_BOTTOM);
    assert(pn_reader_app_open(&app,&pool,book,NULL,state,44,12)==PN_OK && !pn_reader_app_status_bar_is_inherited(&app) && pn_status_bar_active().position==PN_SBAR_POS_TOP);
    assert(pn_status_bar_active().font_px==27 && pn_status_bar_active().margin_px==80);
    assert(pn_reader_app_status_bar_use_global(&app)==PN_OK && pn_reader_app_status_bar_is_inherited(&app) && pn_status_bar_active().position==PN_SBAR_POS_BOTTOM);
    assert(pn_reader_app_step(&app,PN_APP_OPEN,13,present,&screen)==PN_OK);
    char title_font[384],quote_font[384];
    snprintf(title_font,sizeof title_font,"%s/01-reading.ttf",root);
    snprintf(quote_font,sizeof quote_font,"%s/02-ui.ttf",root);
    copy_font("../assets/fonts/read-pico-reading.ttf",title_font);
    copy_font("../assets/fonts/read-pico-ui.ttf",quote_font);
    pn_media_t *media;pn_pool_t *reader_pool;pn_media_t config;
    assert(pn_reader_app_paper_context(&app,&reader_pool,&media)==PN_OK && reader_pool==&pool);
    pn_media_init(&config);assert(pn_media_attach(&config,1)==PN_OK);
    assert(pn_style_ui_open(&ui,&app,present,&screen)==PN_OK);
    pn_style_ui_set_font_catalog(&ui,&pool,media,root,&config,state);
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER,14,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_STYLE_FONT,14,present,&screen)==PN_OK);
    assert(pn_style_ui_hit(&ui,120,345)==PN_SUI_FONT_PICK+PN_STYLE_FONT_ROW);
    assert(pn_style_ui_event(&ui,PN_SUI_FONT_PICK+PN_STYLE_FONT_ROW,14,present,&screen)==PN_OK);
    assert(!strcmp(ui.font_picker.labels[0],"01-reading.ttf") && pn_style_font_selected(&ui.draft.chapter_font));
    assert(pn_style_ui_event(&ui,PN_SUI_CHAPTER_BACK,14,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_QUOTE,14,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_TYPE_ADJ+7,14,present,&screen)==PN_OK);
    assert(pn_style_ui_event(&ui,PN_SUI_STYLE_FONT,14,present,&screen)==PN_OK);
    assert(pn_style_ui_hit(&ui,120,450)==PN_SUI_FONT_PICK+PN_STYLE_FONT_ROW+1);
    assert(pn_style_ui_event(&ui,PN_SUI_FONT_PICK+PN_STYLE_FONT_ROW+1,14,present,&screen)==PN_OK);
    assert(!strcmp(ui.font_picker.labels[1],"02-ui.ttf") && pn_style_font_selected(&ui.draft.quote_font));
    assert(memcmp(&ui.draft.chapter_font,&ui.draft.quote_font,sizeof ui.draft.chapter_font));
    assert(pn_style_ui_event(&ui,PN_SUI_APPLY,15,present,&screen)==PN_OK && !ui.active);
    pn_style_t applied=ui.draft;
    assert(pn_reader_app_close(&app,16)==PN_OK);
    assert(pn_reader_app_open(&app,&pool,book,NULL,state,44,17)==PN_OK);
    assert(pn_reader_app_style_get(&app,&style)==PN_OK && !memcmp(&style,&applied,sizeof style));
    assert(pn_reader_app_step(&app,PN_APP_OPEN,18,present,&screen)==PN_OK && pn_reader_app_close(&app,19)==PN_OK);
    assert(unlink(title_font)==0 && unlink(quote_font)==0);
    assert(pn_reader_app_open(&app,&pool,book,NULL,state,44,20)==PN_OK);
    assert(pn_reader_app_step(&app,PN_APP_OPEN,21,present,&screen)==PN_OK && pn_reader_app_close(&app,22)==PN_OK);
    pn_status_bar_set_active(NULL);pn_status_bar_set_book_override(NULL);
    pn_test_remove_indexes(state);DIR *dir=opendir(state);assert(dir);struct dirent *entry;while((entry=readdir(dir))){if(entry->d_name[0]=='.')continue;char p[1024];int n=snprintf(p,sizeof p,"%s/%s",state,entry->d_name);assert(n>0 && (size_t)n<sizeof p && unlink(p)==0);}assert(closedir(dir)==0 && rmdir(state)==0 && unlink(book)==0 && rmdir(root)==0 && !pool.used && !pool.live);puts("style UI: confirmed controls, typesetting/guide fields, preview return and discarded draft passed");return 0;
}
