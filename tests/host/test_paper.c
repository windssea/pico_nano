/* SPDX-License-Identifier: Apache-2.0
 * 中文：真实图片/缓存/逐书设置与TXT/EPUB显示确认回归。 / English: real artwork, caches, per-book settings and TXT/EPUB presentation-receipt regression. */
#define _POSIX_C_SOURCE 200809L
#include "pn_background_gallery.h"
#include "pn_reader_app.h"
#include "pn_settings_ui.h"
#include "pn_epub_app.h"
#include "pn_widgets.h"
#include "pn_reading_rails.h"
#include "pn_typeset_panel.h"
#include "pn_chapter_art.h"
#include "pn_page_index.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
static uint8_t saved[PN_WALLPAPER_BYTES],shown[PN_WALLPAPER_BYTES];
static const char *font_path;
static void same_name_backgrounds(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease){
    pn_background_gallery_t gallery={0};
    assert(pn_background_gallery_open(&gallery,pool,media)==PN_OK);
    assert(pn_background_gallery_count(&gallery)==6 && pn_background_gallery_can_page(&gallery,false));
    pn_style_t root=pn_style_default(44),nested=root;
    assert(pn_background_gallery_choose(&gallery,5,&root)==PN_OK);
    assert(pn_background_gallery_page(&gallery,false)==PN_OK);
    assert(pn_background_gallery_count(&gallery)==2 && !pn_background_gallery_can_page(&gallery,false));
    assert(pn_background_gallery_choose(&gallery,0,&nested)==PN_OK);
    assert(!strcmp(root.background_name,nested.background_name));
    assert(memcmp(&root.background_identity,&nested.background_identity,sizeof root.background_identity));
    assert(pn_background_gallery_page(&gallery,true)==PN_OK && !pn_background_gallery_can_page(&gallery,true));
    pn_background_gallery_close(&gallery);
    pn_paper_t paper={0};
    assert(pn_paper_open(&paper,pool,media,lease,&nested)==PN_OK);
    assert(pn_frame_get(&paper.frame,0,0)==12);
    pn_paper_close(&paper);
}
typedef struct {bool fail;unsigned calls;} screen_t;
static pn_status_t present(void *ctx,const pn_frame_t *f,pn_refresh_t refresh){screen_t *s=ctx;assert(refresh==PN_REFRESH_GC16 || refresh==PN_REFRESH_GL16);s->calls++;if(s->fail)return PN_IO;memcpy(shown,f->pixels,sizeof shown);return PN_OK;}
static void reading(pn_pool_t *pool,const char *book,const char *state,const pn_style_t *paper,bool epub){
    pn_reader_app_t txt={0};pn_epub_app_t zip={0};screen_t screen={0};
    assert((epub?pn_epub_app_open(&zip,pool,book,font_path,state,44,1):pn_reader_app_open(&txt,pool,book,font_path,state,44,1))==PN_OK);
    assert((epub?pn_epub_app_step(&zip,PN_APP_OPEN,2,present,&screen):pn_reader_app_step(&txt,PN_APP_OPEN,2,present,&screen))==PN_OK);
    pn_style_t original,draft,got;assert((epub?pn_epub_app_style_get(&zip,&original):pn_reader_app_style_get(&txt,&original))==PN_OK);draft=original;
    assert(original.background==PN_READING_BACKGROUND_EXTERNAL && !strcmp(original.background_name,"06-paper.png"));
    draft.background=paper->background;strcpy(draft.background_name,paper->background_name);draft.background_identity=paper->background_identity;
    // 失败的面板回执不能保存选择，也不能留下新底图。/ Failed panel receipts must neither save a selection nor retain the candidate underlay.
    screen.fail=true;assert((epub?pn_epub_app_style_apply(&zip,&draft,3,present,&screen):pn_reader_app_style_apply(&txt,&draft,3,present,&screen))==PN_IO);screen.fail=false;
    assert((epub?pn_epub_app_style_get(&zip,&got):pn_reader_app_style_get(&txt,&got))==PN_OK && !memcmp(&got,&original,sizeof got));
    assert((epub?pn_epub_app_style_apply(&zip,&draft,4,present,&screen):pn_reader_app_style_apply(&txt,&draft,4,present,&screen))==PN_OK);
    assert((epub?pn_epub_app_style_get(&zip,&got):pn_reader_app_style_get(&txt,&got))==PN_OK && !memcmp(&got,&draft,sizeof got));
    memcpy(saved,shown,sizeof saved);
    assert((epub?pn_epub_app_step(&zip,PN_APP_NEXT,5,present,&screen):pn_reader_app_step(&txt,PN_APP_NEXT,5,present,&screen))==PN_OK);
    assert((epub?pn_epub_app_step(&zip,PN_APP_PREVIOUS,6,present,&screen):pn_reader_app_step(&txt,PN_APP_PREVIOUS,6,present,&screen))==PN_OK && !memcmp(saved,shown,sizeof saved));
    assert((epub?pn_epub_app_suspend(&zip,7):pn_reader_app_suspend(&txt,7))==PN_OK);
    assert((epub?pn_epub_app_resume(&zip,8,present,&screen):pn_reader_app_resume(&txt,8,present,&screen))==PN_OK && !memcmp(saved,shown,sizeof saved));
    assert((epub?pn_epub_app_close(&zip,9):pn_reader_app_close(&txt,9))==PN_OK);
    assert((epub?pn_epub_app_open(&zip,pool,book,font_path,state,44,10):pn_reader_app_open(&txt,pool,book,font_path,state,44,10))==PN_OK);
    assert((epub?pn_epub_app_style_get(&zip,&got):pn_reader_app_style_get(&txt,&got))==PN_OK && !memcmp(&got,&draft,sizeof got));
    assert((epub?pn_epub_app_step(&zip,PN_APP_OPEN,11,present,&screen):pn_reader_app_step(&txt,PN_APP_OPEN,11,present,&screen))==PN_OK && !memcmp(saved,shown,sizeof saved));
    // 外部底图穿过侧栏，状态往返更新应与首次绘制逐像素一致。/ The rail overlays the external paper and survives repeated status changes without stale ink.
    pn_w_status_snapshot_t original_status=pn_w_status_snapshot();
    pn_w_set_clock("08:58");pn_w_set_battery(88);
    pn_style_t vertical=draft;vertical.vertical=true;vertical.margin_top=80;
    pn_style_set_margin_left(&vertical,144);
    assert((epub?pn_epub_app_style_apply(&zip,&vertical,12,present,&screen):pn_reader_app_style_apply(&txt,&vertical,12,present,&screen))==PN_OK);
    pn_frame_t view={shown,684,1216,342};
    assert(pn_frame_get(&view,150,600)==3);
    memcpy(saved,shown,sizeof saved);
    pn_w_set_clock("11:11");pn_w_set_battery(10);
    assert((epub?pn_epub_app_status_refresh(&zip,present,&screen):pn_reader_app_status_refresh(&txt,present,&screen))==PN_OK && memcmp(saved,shown,sizeof saved));
    pn_w_set_clock("08:58");pn_w_set_battery(88);
    assert((epub?pn_epub_app_status_refresh(&zip,present,&screen):pn_reader_app_status_refresh(&txt,present,&screen))==PN_OK && !memcmp(saved,shown,sizeof saved));
    pn_w_set_clock(original_status.clock);pn_w_set_battery(original_status.battery);
    assert((epub?pn_epub_app_style_apply(&zip,&draft,13,present,&screen):pn_reader_app_style_apply(&txt,&draft,13,present,&screen))==PN_OK);
    assert((epub?pn_epub_app_close(&zip,14):pn_reader_app_close(&txt,14))==PN_OK);
    printf("paper reading %s: first NEXT/PREV, failed receipt, suspend/resume and cold reopen exact pixels passed\n",epub?"EPUB":"TXT");
}
// 与独立绘制的水平字串逐像素比较，包含标点、电池轮廓和透明底色。/ Compare against a horizontal reference, including punctuation, battery outline and transparent paper.
static void check_rail_values(pn_pool_t *pool,pn_font_t *font,pn_frame_t *frame,const pn_style_t *style){
    pn_reader_bar_info_t info={.book_basis=4800,.chapter_basis=9100,.chapter_page=91,.chapter_pages=128,.section="15/24"};
    pn_w_status_snapshot_t live={.clock="23:00",.battery=85};
    const struct {uint8_t kind;const char *text;} cases[]={
        {PN_SBAR_SLOT_TIME,"23:00"},{PN_SBAR_SLOT_BATTERY,"85%"},{PN_SBAR_SLOT_PROGRESS,"书48%"},
        {PN_SBAR_SLOT_CHAPTER_PAGES,"91/128"},{PN_SBAR_SLOT_CHAPTER_PERCENT,"章91%"},{PN_SBAR_SLOT_SECTION,"15/24"}};
    int original=font->pixels;
    pn_status_bar_prefs_t cfg=pn_status_bar_prefs_default();
    cfg.enabled=1;cfg.position=PN_SBAR_POS_DUAL;cfg.progress_bar=PN_SBAR_PROG_OFF;
    for(unsigned i=0;i<sizeof cases/sizeof cases[0];i++){
        memset(cfg.slots,0,sizeof cfg.slots);memset(cfg.bottom_slots,0,sizeof cfg.bottom_slots);
        cfg.slots[0]=cfg.bottom_slots[4]=cases[i].kind;
        pn_frame_clear(frame,11);
        assert(pn_reading_rails_draw(pool,font,NULL,frame,style,cfg,&info,&live,NULL,false)==PN_OK);
        assert(font->pixels==original);
        assert(pn_font_size(font,cfg.font_px)==PN_OK);
        int measured=0;assert(pn_w_text_width(font,cases[i].text,&measured)==PN_OK);
        bool battery=cases[i].kind==PN_SBAR_SLOT_BATTERY;
        int w=measured+2+(battery?32:0),h=pn_status_bar_text_height(cfg.font_px);
        uint8_t pixels[4096];
        pn_frame_t ref={pixels,w,h,(size_t)(w+1)/2};
        assert(ref.stride*h<=sizeof pixels);
        pn_frame_clear(&ref,15);
        assert(pn_w_text_ex(font,&ref,cases[i].text,1,h/2+cfg.font_px*3/8,0,PN_ALIGN_LEFT,PN_UI_INK,false)==PN_OK);
        if(battery)pn_w_battery_status(&ref,w-28,(h-16)/2,28,16,85,false,PN_UI_INK);
        pn_reading_rails_t rails=pn_reading_rails(style,cfg);
        int len=pn_style_body_height(style),top=pn_style_body_top(style);
        int first=top+24*len/684,last=top+660*len/684-w;
        for(int u=0;u<w;u++)for(int v=0;v<h;v++){
            int shade=pn_frame_get(&ref,u,v);
            int ink=(11*shade+PN_UI_MUTED*(15-shade)+7)/15;
            assert(pn_frame_get(frame,rails.right_x+h-1-v,first+u)==ink);
            assert(pn_frame_get(frame,rails.left_x+h-1-v,last+u)==ink);
        }
        assert(pn_font_size(font,original)==PN_OK);
    }
}
int main(int argc,char **argv){
    pn_pool_t pool;assert(!pn_pool_init(&pool,6u*1024u*1024u,NULL,NULL,NULL));
    pn_media_t media;pn_media_init(&media);assert(pn_media_attach(&media,1)==PN_OK);pn_media_lease_t lease;assert(pn_media_acquire(&media,PN_MEDIA_READ,&lease)==PN_OK);
    if(argc==2 && !strcmp(argv[1],"same-name")){
        same_name_backgrounds(&pool,&media,&lease);
        assert(pn_media_release(&media,&lease)==PN_OK && !pool.used);
        return 0;
    }
    assert(argc==6);font_path=getenv("PN_PAPER_FONT");
    pn_background_gallery_t gallery={0};assert(pn_background_gallery_open(&gallery,&pool,&media)==PN_OK && pn_background_gallery_count(&gallery)==6);
    unsigned steps=0;pn_status_t s;while((s=pn_background_gallery_tick(&gallery))!=PN_EMPTY){assert(s==PN_OK || s==PN_BUSY);assert(++steps<20000);}
    assert(pn_background_gallery_can_page(&gallery,false));assert(pn_background_gallery_page(&gallery,false)==PN_OK && pn_background_gallery_count(&gallery)==1);assert(pn_background_gallery_can_page(&gallery,true));assert(pn_background_gallery_page(&gallery,true)==PN_OK);
    pn_style_t style=pn_style_default(44);assert(pn_background_gallery_choose(&gallery,0,&style)==PN_OK && pn_style_validate(&style)==PN_OK);pn_background_gallery_close(&gallery);
    pn_paper_t paper={0};assert(pn_paper_open(&paper,&pool,&media,&lease,&style)==PN_OK && pn_paper_matches(&paper,&style));
    pn_frame_t frame={shown,684,1216,342};assert(pn_paper_draw(&paper,style.background,&frame)==PN_OK);memcpy(saved,shown,sizeof saved);
    // 竖排与横排共用整张纸，正文留白独立于背景。/ Both directions share the full paper; body insets only move text.
    pn_style_t vertical=style;vertical.vertical=true;vertical.margin_top=96;vertical.margin_bottom=64;
    assert(pn_style_body_top(&vertical)==96 && pn_style_body_height(&vertical)==1216-96-64);
    assert(pn_paper_draw_style(&paper,&vertical,&frame)==PN_OK && !memcmp(shown,saved,sizeof saved));
    // 单栏和双栏使用相同位置映射，最大栏距也要留出正文。/ Single and dual rails share their sides and leave text room even at maximum inset.
    pn_status_bar_prefs_t dual=pn_status_bar_prefs_default();dual.enabled=1;
    pn_status_bar_prefs_t prior_bar=pn_status_bar_global();
    pn_status_bar_set_active(&dual);
    pn_text_source_t key_source=pn_font_builtin_source();pn_font_chain_t key_chain={.pool=&pool};
    pn_book_id_t book={{1}},identity={{2}},dual_key,single_key,horizontal_key;
    assert(pn_page_index_key_known(&book,&vertical,&key_source,&key_chain,1,&identity,&dual_key)==PN_OK);
    dual.bottom_margin_px=20;pn_status_bar_set_active(&dual);
    pn_reading_rails_t split=pn_reading_rails(&vertical,dual);
    assert(split.left_x==pn_style_margin_left(&vertical)+20);
    assert(split.right_x+split.right_w==684-pn_style_margin_right(&vertical)-8);
    assert(pn_page_index_key_known(&book,&vertical,&key_source,&key_chain,1,&identity,&single_key)==PN_OK);
    assert(memcmp(&dual_key,&single_key,sizeof dual_key));
    dual.position=PN_SBAR_POS_TOP;pn_status_bar_set_active(&dual);
    assert(pn_page_index_key_known(&book,&vertical,&key_source,&key_chain,1,&identity,&single_key)==PN_OK);
    assert(memcmp(&dual_key,&single_key,sizeof dual_key));
    pn_style_t horizontal=vertical;horizontal.vertical=false;
    assert(pn_page_index_key_known(&book,&horizontal,&key_source,&key_chain,1,&identity,&horizontal_key)==PN_OK);
    assert(memcmp(&single_key,&horizontal_key,sizeof single_key));
    pn_status_bar_set_active(&prior_bar);
    for(int position=0;position<=PN_SBAR_POS_DUAL;position++){
        dual.position=position;dual.margin_px=400;dual.bottom_margin_px=398;
        pn_reading_rails_t r=pn_reading_rails(&vertical,dual);
        assert((r.left_w>0)==(position==PN_SBAR_POS_BOTTOM || position==PN_SBAR_POS_DUAL));
        assert((r.right_w>0)==(position==PN_SBAR_POS_TOP || position==PN_SBAR_POS_DUAL));
        assert(pn_style_body_width(&vertical)-r.left-r.right>=128);
    }
    vertical.margin_top=vertical.margin_bottom=0;
    assert(pn_style_body_top(&vertical)==64 && pn_style_body_height(&vertical)==1088);
    vertical.margin_top=84;vertical.margin_bottom=96;
    assert(pn_style_body_top(&vertical)==84 && pn_style_body_height(&vertical)==1036);
    vertical.margin_top=8;vertical.margin_bottom=8;
    assert(pn_style_body_top(&vertical)==8 && pn_style_body_height(&vertical)==1168);
    // 点线仅出现在实际文字旁，实线可以按整列铺满。/ A following dotted guide hugs the text; a full-column solid guide spans the sample.
    pn_font_t sample={0};pn_text_source_t built=pn_font_builtin_source();assert(pn_font_open(&sample,&pool,&built,28)==PN_OK);
    check_rail_values(&pool,&sample,&frame,&vertical);
    vertical.reading_line=3;vertical.reading_line_follow=0;vertical.reading_line_shade=2;
    pn_frame_clear(&frame,15);
    assert(pn_typeset_preview_columns(&sample,&frame,"山",32,80,600,500,42,28,56,&vertical)==PN_OK);
    assert(pn_frame_get(&frame,565,450)==4);
    vertical.reading_line=2;vertical.reading_line_follow=1;pn_frame_clear(&frame,15);
    assert(pn_typeset_preview_columns(&sample,&frame,"山",32,80,600,500,42,28,56,&vertical)==PN_OK);
    assert(pn_frame_get(&frame,569,136)==4 && pn_frame_get(&frame,569,450)==15);
    // 对照印版在两个方向的逐像素输出，检查标牌、章号和周围底色。/ Compare rotated plates pixel by pixel, including labels and the surrounding paper.
    static uint8_t across_pixels[480*160/2],down_pixels[480*160/2];
    pn_frame_t across={across_pixels,480,160,240},down={down_pixels,160,480,80};
    pn_chapter_span_t title={.left=100,.right=300,.first_baseline=58,.first_pixels=36};
    for(unsigned id=1;id<PN_CHAPTER_STYLE_COUNT;id++){
        if(!pn_chapter_style_available(id))continue;
        pn_frame_clear(&across,12);pn_frame_clear(&down,12);
        assert(pn_chapter_draw(&sample,&across,id,0,8,480,130,title,true,PN_CHAPTER_PLAIN_START)==PN_OK);
        assert(pn_chapter_flow_draw(&pool,&sample,&down,true,id,8,480,130,title,true,PN_CHAPTER_PLAIN_START)==PN_OK);
        for(int y=0;y<160;y++)for(int x=0;x<480;x++)
            assert(pn_frame_get(&across,x,y)==pn_frame_get(&down,159-y,x));
    }
    // 鱼尾内部的章号应呈现正立字模。/ Check the upright ordinal mask inside the fishtail ornament.
    pn_frame_clear(&down,15);title.label="上";
    assert(pn_chapter_flow_draw(&pool,&sample,&down,true,PN_CHAPTER_FISHTAIL,8,480,130,title,true,5)==PN_OK);
    int em=pn_press_scale(37,480),base=pn_press_scale(80,480);
    int label_y=pn_press_scale(32,480)+(pn_press_scale(960,480)-em)/2;
    int label_x=160-8-base+em*7/8-em;
    uint8_t tile_pixels[512];pn_frame_t expected={tile_pixels,em,em,(size_t)(em+1)/2};
    assert(expected.stride*em<=sizeof tile_pixels);
    pn_frame_clear(&expected,15);assert(pn_font_size(&sample,em)==PN_OK);
    assert(pn_w_text_slant_ex(&sample,&expected,"上",0,em*7/8,em,PN_ALIGN_CENTER,0,false,false)==PN_OK);
    unsigned strokes=0;
    for(int y=0;y<em;y++)for(int x=0;x<em;x++){
        unsigned shade=pn_frame_get(&expected,x,y);
        if(shade<8)strokes++;
        unsigned ink=(15*shade+3*(15-shade)+7)/15;
        assert(pn_frame_get(&down,label_x+x,label_y+y)==ink);
    }
    assert(strokes>3);
    // 用未限宽的加粗字形核对反白方印，不能将“壹”替换成三个点。/ Match the complete bold knockout glyph, not an ellipsis.
    pn_frame_t seal={across_pixels,160,480,80};
    pn_frame_clear(&down,15);title.label=NULL;
    assert(pn_chapter_flow_draw(&pool,&sample,&down,true,PN_CHAPTER_SEAL,8,480,130,title,true,PN_CHAPTER_PLAIN_START)==PN_OK);
    pn_frame_clear(&seal,15);
    assert(pn_chapter_flow_draw(&pool,&sample,&seal,true,PN_CHAPTER_SEAL,8,480,130,title,true,3)==PN_OK);
    int seal_px=pn_press_scale(93,480),width=0;
    int extra=130-pn_press_scale(pn_press_geometry(PN_CHAPTER_SEAL)->height,480);
    if(extra<0)extra=0;
    int seal_x=160-8-extra/2-pn_press_scale(135,480)+seal_px*7/8-seal_px;
    int seal_y=pn_press_scale(48,480)+(pn_press_scale(119,480)-seal_px)/2;
    uint8_t seal_mask[2048];pn_frame_t mask={seal_mask,seal_px,seal_px,(size_t)(seal_px+1)/2};
    assert(mask.stride*seal_px<=sizeof seal_mask);pn_frame_clear(&mask,15);
    assert(pn_font_size(&sample,seal_px)==PN_OK && pn_w_text_width(&sample,"壹",&width)==PN_OK);
    assert(pn_w_text_slant_ex(&sample,&mask,"壹",(seal_px-width)/2,seal_px*7/8,0,PN_ALIGN_LEFT,0,true,false)==PN_OK);
    for(int y=0;y<seal_px;y++)for(int x=0;x<seal_px;x++){
        unsigned shade=pn_frame_get(&mask,x,y),under=pn_frame_get(&down,seal_x+x,seal_y+y);
        assert(pn_frame_get(&seal,seal_x+x,seal_y+y)==(under*shade+15*(15-shade)+7)/15);
    }
    pn_font_close(&sample);
    vertical.background=0;
    assert(pn_paper_draw_style(NULL,&vertical,&frame)==PN_OK);
    for(size_t i=0;i<sizeof shown;i++)assert(shown[i]==0xff);
    assert(pn_paper_draw(&paper,style.background,&frame)==PN_OK);
    // 独立源图为16条原生灰带；检查每个像素及左右边缘，防止缩放/留白。/ The independent source contains 16 native gray bands: verify every pixel and both edges against scaling/margin regressions.
    for(int y=0;y<1216;y++)for(int x=0;x<684;x++)assert(pn_frame_get(&frame,x,y)==(uint8_t)((x/43)%16));
    // 阅读背景四向留白：外部边缘保持纯白（15），中间缩放显示底图，局部刷新与整帧逐像素一致。
    // Four-side reading background margins: outer border stays pure white (15), inner rect scales artwork, partial region matches full draw pixel-for-pixel.
    {pn_style_t margined=style;margined.bg_margin_top=24;margined.bg_margin_bottom=32;margined.bg_margin_left=20;margined.bg_margin_right=28;
     assert(pn_paper_draw_style(&paper,&margined,&frame)==PN_OK);
     for(int x=0;x<684;x++){assert(pn_frame_get(&frame,x,0)==15 && pn_frame_get(&frame,x,23)==15 && pn_frame_get(&frame,x,1215)==15);}
     for(int y=0;y<1216;y++){assert(pn_frame_get(&frame,0,y)==15 && pn_frame_get(&frame,19,y)==15 && pn_frame_get(&frame,683,y)==15);}
     assert(pn_frame_get(&frame,20,24)==0 && pn_frame_get(&frame,400,600)==9);
     uint8_t full_copy[PN_WALLPAPER_BYTES];memcpy(full_copy,shown,sizeof full_copy);
     margined.vertical=true;margined.margin_top=96;
     assert(pn_paper_draw_style(&paper,&margined,&frame)==PN_OK && !memcmp(shown,full_copy,sizeof full_copy));
     memset(shown,0,sizeof shown);assert(pn_paper_region_style(&paper,&margined,&frame,20,40)==PN_OK);
     assert(!memcmp(shown+20*342,full_copy+20*342,40*342));}
    // 用独立坐标映射校验内置/TF四边裁切，重绘奇数边界区域时保留相邻像素。
    // Check built-in/TF clipping against independent coordinates, preserving neighbors on odd clip edges.
    for(unsigned builtin=0;builtin<2;builtin++){
        pn_style_t crop=builtin?pn_style_default(44):style;
        if(builtin)crop.background=PN_READING_BACKGROUND_BAMBOO;
        assert(pn_paper_draw_style(&paper,&crop,&frame)==PN_OK);
        uint8_t source_pixels[PN_WALLPAPER_BYTES];
        memcpy(source_pixels,frame.pixels,sizeof source_pixels);
        pn_frame_t source={source_pixels,684,1216,342};
        const int cases[][4]={{-200,0,0,0},{0,-198,0,0},{0,0,-160,0},{0,0,0,-158},{-80,36,32,-106},{-200,-200,-160,-160}};
        for(unsigned i=0;i<sizeof cases/sizeof cases[0];i++){
            int t=cases[i][0],b=cases[i][1],l=cases[i][2],r=cases[i][3];
            crop.bg_margin_top=t;crop.bg_margin_bottom=b;crop.bg_margin_left=l;crop.bg_margin_right=r;
            crop.vertical=i%2;
            size_t attempts=pool.attempts;
            assert(pn_paper_draw_style(&paper,&crop,&frame)==PN_OK && pool.attempts==attempts);
            for(int y=0;y<1216;y++)for(int x=0;x<684;x++){
                uint8_t shade=x<l || x>=684-r || y<t || y>=1216-b?15:
                    pn_frame_get(&source,(x-l)*684/(684-l-r),(y-t)*1216/(1216-t-b));
                assert(pn_frame_get(&frame,x,y)==shade);
            }
            pn_frame_t expected=frame;
            uint8_t row_pixels[342*32];
            memcpy(row_pixels,frame.pixels,sizeof row_pixels);
            pn_frame_clear(&frame,6);
            assert(pn_paper_clip_style(&paper,&crop,&frame,13,0,615,32)==PN_OK && pool.attempts==attempts);
            expected.pixels=row_pixels;
            for(int y=0;y<32;y++)for(int x=0;x<684;x++)
                assert(pn_frame_get(&frame,x,y)==(x>=13 && x<628?pn_frame_get(&expected,x,y):6));
            assert(pn_frame_get(&frame,20,32)==6);
        }
    }
    assert(pn_paper_draw(&paper,style.background,&frame)==PN_OK);
    char hidden[512];snprintf(hidden,sizeof hidden,"%s.hidden",argv[1]);assert(!rename(argv[1],hidden));size_t attempts=pool.attempts;
    memset(shown,0,sizeof shown);assert(pn_paper_draw(&paper,style.background,&frame)==PN_OK && !memcmp(shown,saved,sizeof saved));assert(pn_paper_region(&paper,style.background,&frame,0,32)==PN_OK && pool.attempts==attempts);assert(!rename(hidden,argv[1]));
    size_t used=pool.used;pool.fail_at=pool.attempts+1;pn_paper_t failed={0};assert(pn_paper_open(&failed,&pool,&media,&lease,&style)==PN_NO_MEMORY && !failed.frame.pixels && pool.used==used);pool.fail_at=0;
    pn_paper_close(&paper);assert(!pool.used);
    {struct stat st;assert(!stat(argv[1],&st));FILE *file=fopen(argv[1],"r+b");assert(file && !fseek(file,64,SEEK_SET));int original=fgetc(file);assert(original!=EOF && !fseek(file,64,SEEK_SET) && fputc(original^1,file)!=EOF && !fclose(file));struct utimbuf times={st.st_atime,st.st_mtime};assert(!utime(argv[1],&times));
     assert(pn_paper_open(&failed,&pool,&media,&lease,&style)==PN_STALE_JOB && !failed.frame.pixels && !pool.used);
     file=fopen(argv[1],"r+b");assert(file && !fseek(file,64,SEEK_SET) && fputc(original,file)!=EOF && !fclose(file) && !utime(argv[1],&times));}
    pn_style_t stale=style;stale.background_identity.sha256[0]^=1;assert(pn_paper_open(&failed,&pool,&media,&lease,&stale)==PN_STALE_JOB && !failed.frame.pixels && !pool.used);
    // 错误缓存必须重建；相同源预览仍逐像素一致。/ Corrupt caches must rebuild while preserving every source-preview pixel.
    FILE *cache=fopen(argv[2],"r+b");assert(cache && !fseek(cache,-1,SEEK_END));int c=fgetc(cache);assert(c!=EOF && !fseek(cache,-1,SEEK_END) && fputc(c^1,cache)!=EOF && !fclose(cache));
    assert(pn_paper_open(&paper,&pool,&media,&lease,&style)==PN_OK);pn_paper_close(&paper);assert(!pool.used);
    assert(pn_media_release(&media,&lease)==PN_OK);
    // 全局与单书使用同一目录及分页，选中应保存原图身份并在全屏预览绘制。/ Global and per-book pickers share the directory and paging, including persistent source identity and full-page preview.
    pn_media_t state;pn_media_init(&state);assert(pn_media_attach(&state,1)==PN_OK);
    screen_t global_screen={0};pn_settings_ui_t settings={0};pn_style_t global;
    assert(pn_settings_ui_open(&settings,&pool,&state,argv[5],present,&global_screen)==PN_OK);
    pn_settings_ui_set_wallpaper_dir(&settings,&media,NULL);
    assert(pn_settings_ui_event(&settings,PN_SETUI_GLOBAL_STYLE,present,&global_screen)==PN_OK);
    assert(pn_settings_ui_event(&settings,PN_SETUI_GSTYLE_BG,present,&global_screen)==PN_OK);
    bool paper_pixels=false;
    for(int y=210;y<418;y++)for(int x=498;x<610;x++)paper_pixels|=pn_frame_get(&frame,x,y)<15;
    assert(paper_pixels);
    assert(pn_settings_ui_hit(&settings,100,540)==PN_SETUI_GSTYLE_BG_EXTERNAL &&
           pn_settings_ui_hit(&settings,550,1140)==PN_SETUI_GSTYLE_BG_NEXT);
    assert(pn_settings_ui_event(&settings,PN_SETUI_GSTYLE_BG_NEXT,present,&global_screen)==PN_OK);
    assert(pn_settings_ui_hit(&settings,300,540)==-1 && pn_settings_ui_hit(&settings,100,1140)==PN_SETUI_GSTYLE_BG_PREV);
    assert(pn_settings_ui_event(&settings,PN_SETUI_GSTYLE_BG_EXTERNAL,present,&global_screen)==PN_OK);
    assert(pn_style_global_load(&state,argv[5],&global)==PN_OK && global.background==PN_READING_BACKGROUND_EXTERNAL &&
           !strcmp(global.background_name,"06-paper.png") && !memcmp(&global.background_identity,&style.background_identity,sizeof style.background_identity));
    assert(pn_settings_ui_event(&settings,PN_SETUI_GSTYLE_PREVIEW,present,&global_screen)==PN_OK && pn_frame_get(&frame,20,500)==0);
    pn_settings_ui_close(&settings);assert(!pool.used && !pn_media_active(&media) && !pn_media_active(&state));
    reading(&pool,argv[3],argv[5],&style,false);assert(!pool.used);
    reading(&pool,argv[4],argv[5],&style,true);assert(!pool.used && !pool.live);
    // 恢复缺图仍可预览/取消，不重写原排版引用。/ Restoring a missing source still allows preview/cancel without rewriting its typesetting reference.
    assert(!rename(argv[1],hidden));pn_reader_app_t absent={0};screen_t screen={0};pn_style_t kept;
    assert(pn_reader_app_open(&absent,&pool,argv[3],font_path,argv[5],44,20)==PN_OK && pn_reader_app_style_get(&absent,&kept)==PN_OK && kept.background==PN_READING_BACKGROUND_EXTERNAL);
    assert(pn_reader_app_step(&absent,PN_APP_OPEN,21,present,&screen)==PN_OK);
    assert(pn_reader_app_style_preview(&absent,&kept,22,present,&screen)==PN_OK && pn_reader_app_style_cancel(&absent,23,present,&screen)==PN_OK);
    assert(pn_reader_app_close(&absent,24)==PN_OK && !pool.used && !rename(hidden,argv[1]));
    printf("paper caches: %u bounded thumbnail steps; pool peak %zu of %zu bytes\n",steps,pool.peak,pool.limit);return 0;
}
