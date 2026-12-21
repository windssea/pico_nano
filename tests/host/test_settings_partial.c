/* SPDX-License-Identifier: Apache-2.0
 * 中文：设置控件增量与整页重画逐字节一致；保存/呈现失败与外部更新保留完整恢复。
 * English: byte-exact incremental controls versus complete settings painting, with full recovery after persistence/presentation failures or external updates. */
#define _POSIX_C_SOURCE 200809L
#include "pn_settings_ui.h"
#include "pn_widgets.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum {BYTES=342*1216};
static uint8_t captured[BYTES],incremental[BYTES];
static unsigned draws,presents,full_draws;static bool reject,fail_draw;
extern pn_status_t __real_pn_font_draw(pn_font_t *,pn_frame_t *,uint32_t,int32_t,int,pn_font_render_t);
pn_status_t __wrap_pn_font_draw(pn_font_t *font,pn_frame_t *frame,uint32_t cp,int32_t x,int base,pn_font_render_t mode){draws++;if(fail_draw){fail_draw=false;return PN_IO;}return __real_pn_font_draw(font,frame,cp,x,base,mode);}
static pn_status_t present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)ctx;assert(profile==PN_REFRESH_GL16 || profile==PN_REFRESH_GC16);assert(frame->width==684 && frame->height==1216);
    for(int y=0;y<1216;y++)memcpy(captured+(size_t)y*342,frame->pixels+(size_t)y*frame->stride,342);
    presents++;return reject?PN_IO:PN_OK;
}
static unsigned check(pn_settings_ui_t *ui,int command,pn_status_t expected){
    draws=0;pn_status_t status=pn_settings_ui_event(ui,command,present,NULL);if(status!=expected)fprintf(stderr,"command=%d status=%d expected=%d flags=%u\n",command,(int)status,(int)expected,(unsigned)ui->flags);assert(status==expected);unsigned local=draws;assert(ui->presented);
    memcpy(incremental,captured,BYTES);draws=0;assert(pn_settings_ui_present(ui,present,NULL)==PN_OK);unsigned full=draws;full_draws=full;
    if(memcmp(captured,incremental,BYTES)){for(size_t i=0;i<BYTES;i++)if(captured[i]!=incremental[i]){fprintf(stderr,"command=%d first byte=%zu local=%02x full=%02x\n",command,i,incremental[i],captured[i]);break;}abort();}
    printf("settings command=%d local_draws=%u full_draws=%u\n",command,local,full);fflush(stdout);return local;
}
// 完整重画按当前页的实绘次数核对。/ Compare against the actual glyph count of the current full page.
static bool complete(pn_settings_ui_t *ui,int command,pn_status_t status){
    unsigned local=check(ui,command,status);
    return local==full_draws;
}
int main(void){
    char root[]="/tmp/pn-settings-partial-XXXXXX";assert(mkdtemp(root));pn_media_t media;pn_media_init(&media);assert(pn_media_attach(&media,1)==PN_OK);
    pn_pool_t pool;assert(!pn_pool_init(&pool,2u*1024u*1024u,NULL,NULL,NULL));pn_w_font_scope_t scope={0};assert(pn_w_font_scope_begin(&scope,&pool,NULL)==PN_OK);
    pn_settings_ui_t ui={0};assert(pn_settings_ui_open(&ui,&pool,&media,root,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS,present,NULL)==PN_OK);
    unsigned mask=PN_INPUT_NO_SWIPE|PN_INPUT_NO_EDGE_TAP|PN_INPUT_NO_KEYS;
    for(unsigned round=0;round<2;round++)for(int i=0;i<4;i++){if(((ui.flags^(1u<<i))&mask)==mask)continue;(void)check(&ui,PN_SETUI_TOGGLE+i,PN_OK);}
    // 未改变的选择不重画、不再提交显示；错误提示必须完整擦除。/ An unchanged selection neither paints nor resubmits; error notices must be fully erased.
    assert(pn_settings_ui_event(&ui,PN_SETUI_REFRESH,present,NULL)==PN_OK);
    for(int i=0;i<3;i++){unsigned n=check(&ui,PN_SETUI_LEVEL+i,PN_OK);if(i)assert(n>0 && n<100);}
    unsigned before=presents;draws=0;assert(pn_settings_ui_event(&ui,PN_SETUI_LEVEL+2,present,NULL)==PN_OK && presents==before && !draws);
    // 翻页动画4段位增量与整页逐字节一致。/ Page-turn animation 4 presets match full repaint byte-for-byte.
    static const int turn_cmds[4]={PN_SETUI_TURN,PN_SETUI_TURN_CRISP,PN_SETUI_TURN+1,PN_SETUI_TURN_FAST};
    // 界面加深会重复描画字形。局部更新仍须少于当前整页绘制量的一半。/ Darker text repeats glyph draws. Keep partial work below half the full page.
    for(int i=0;i<4;i++){unsigned n=check(&ui,turn_cmds[i],PN_OK);assert(n<full_draws/2);}
    // 锁屏与唤醒：自动锁屏5段位增量与整页逐字节一致，重复点当前项零绘制零提交。/ Lock & Wake: auto-lock 5 presets match full repaint byte-for-byte; repeating current option draws/submits nothing.
    assert(pn_settings_ui_event(&ui,PN_SETUI_LOCK,present,NULL)==PN_OK);
    for(int i=0;i<5;i++){unsigned n=check(&ui,PN_SETUI_AUTO_LOCK+i,PN_OK);assert(n>0 && n<full_draws/2);}
    before=presents;draws=0;assert(pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+4,present,NULL)==PN_OK && presents==before && !draws);
    // 翻页与按键 4 页签：屏下三键 / 触控区（7卡）/ 摘录自翻与体感翻页局部重画逐字节一致。
    // Page Turn & Keys 4 tabs: bottom keys, 7-card tap-zone, highlight/auto-turn & shake partial repaints match full repaint byte-for-byte.
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS,present,NULL)==PN_OK);
    for(int i=1;i<5;i++)assert(check(&ui,PN_SETUI_KEY2_SHORT+i,PN_OK)<96);
    assert(check(&ui,PN_SETUI_KEY2_SHORT+0,PN_OK)<96);
    for(int i=1;i<(int)PN_KEY2_LONG_COUNT;i++)assert(check(&ui,PN_SETUI_KEY2_LONG+i,PN_OK)<96);
    assert(check(&ui,PN_SETUI_KEY2_LONG+0,PN_OK)<96);
    before=presents;draws=0;assert(pn_settings_ui_event(&ui,PN_SETUI_KEY2_LONG+0,present,NULL)==PN_OK && presents==before && !draws);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS_TAB+2,present,NULL)==PN_OK);
    for(int i=0;i<PN_TAP_ZONE_COUNT;i++)assert(check(&ui,PN_SETUI_TAP_ZONE_PICK+i,PN_OK)<120);
    assert(check(&ui,PN_SETUI_TAP_ZONE_PICK+PN_TAP_ZONE_LR,PN_OK)<120);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS_TAB+3,present,NULL)==PN_OK);
    for(int i=0;i<PN_LP_COUNT;i++)assert(check(&ui,PN_SETUI_LP_MODE+i,PN_OK)<80);
    assert(check(&ui,PN_SETUI_AUTO_TURN_INC,PN_OK)<80);
    assert(check(&ui,PN_SETUI_AUTO_TURN_DEC,PN_OK)<80);
    (void)check(&ui,PN_SETUI_SHAKE_TOGGLE,PN_OK);
    (void)check(&ui,PN_SETUI_SHAKE_SENS+PN_SHAKE_SENS_HIGH,PN_OK);
    (void)check(&ui,PN_SETUI_SHAKE_TOGGLE,PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_APPEARANCE,present,NULL)==PN_OK);
    assert(check(&ui,PN_SETUI_COLUMNS+1,PN_OK)<100);
    for(unsigned round=0;round<3;round++)for(int i=0;i<PN_SHELF_STYLE_COUNT;i++){
        // 切换书脊时密度栏也会在固定八本与两个密度按钮之间切换。/ Switching spines also repaints the density row between a fixed count and two choices.
        bool density_changes=(ui.shelf.style==PN_SHELF_SPINES)!=(i==PN_SHELF_SPINES);
        unsigned local=check(&ui,i==PN_SHELF_PAPER?PN_SETUI_STYLE_PAPER:PN_SETUI_STYLE+i,PN_OK);
        assert(density_changes?local==full_draws:local<30u);
    }
    assert(check(&ui,PN_SETUI_COLUMNS,PN_OK)<100);
    pn_media_lease_t writer;assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&writer)==PN_OK);
    assert(complete(&ui,PN_SETUI_COLUMNS+1,PN_BUSY) && ui.shelf.columns==3);assert(pn_media_release(&media,&writer)==PN_OK);
    assert(complete(&ui,PN_SETUI_COLUMNS+1,PN_OK) && ui.shelf.columns==4);
    // 保存成功但面板失败：保留已保存值，下次选择或显式重画恢复整页。/ Persistence success with display failure retains saved values; the next selection or explicit repaint restores a complete page.
    reject=true;assert(pn_settings_ui_event(&ui,PN_SETUI_STYLE,present,NULL)==PN_IO && !ui.presented && ui.shelf.style==0);reject=false;
    assert(pn_settings_ui_hit(&ui,100,500)<0);
    assert(complete(&ui,PN_SETUI_STYLE+1,PN_OK));
    pn_settings_about_t about={0};strcpy(about.version,"test version");pn_settings_ui_set_about(&ui,&about);
    assert(complete(&ui,PN_SETUI_STYLE+2,PN_OK));
    pn_settings_time_t time={0};strcpy(time.datetime,"2026-10-15 02:30");pn_settings_ui_set_time(&ui,&time);
    assert(complete(&ui,PN_SETUI_STYLE+3,PN_OK));
    // 局部文字绘制失败不提交残缺帧，已保存值仍由下一次全页恢复显示。
    // Failed local text painting never submits an incomplete frame; the next full repaint shows the persisted value.
    before=presents;fail_draw=true;assert(pn_settings_ui_event(&ui,PN_SETUI_STYLE,present,NULL)==PN_IO && !ui.presented && ui.shelf.style==0 && presents==before);
    assert(complete(&ui,PN_SETUI_STYLE,PN_OK));
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS,present,NULL)==PN_OK);
    pn_w_set_battery(85);pn_w_set_clock("02:30");pn_w_set_wifi(true);(void)check(&ui,PN_SETUI_TOGGLE,PN_OK);
    pn_w_set_battery(10);pn_w_set_clock("1");pn_w_set_wifi(false);(void)check(&ui,PN_SETUI_TOGGLE,PN_OK);
    pn_w_set_battery(-1);pn_w_set_clock(NULL);(void)check(&ui,PN_SETUI_TOGGLE,PN_OK);
    (void)check(&ui,PN_SETUI_TOGGLE,PN_OK);
    for(int i=1;i<4;i++)if(!(ui.flags&(1u<<i)))(void)check(&ui,PN_SETUI_TOGGLE+i,((ui.flags^(1u<<i))&mask)==mask?PN_LIMIT:PN_OK);
    // 强刷与失败重画沿原全页路径，完整帧不可被部分更新掩盖。/ Deep refresh and failed repaint keep the full-page path rather than masking an incomplete frame.
    before=presents;assert(pn_settings_ui_event(&ui,PN_SETUI_FULL_REFRESH,present,NULL)==PN_OK && presents==before+1);
    pn_settings_ui_close(&ui);pn_w_font_scope_end(&scope);assert(!pool.used && !pool.live);puts("Settings partial: complete pixels, zero-glyph toggles, limited segments/previews, no-op and failure/external-update full recovery passed");return 0;
}
