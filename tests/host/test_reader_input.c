/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读手势与按钮的一次提交识别器，设备和PC共用。
 * English: single-commit reader gesture/button recognizer shared by device and PC.
 * 冻结：多点/读错取消，滑出按钮不再触发；两次空采样确认释放。
 * Frozen: multitouch/read errors cancel; leaving a button prevents activation; two empty samples confirm release.
 */
#include "pn_reader_input.h"
#include <assert.h>
#include <stdio.h>
static bool release(pn_reader_input_t *i,pn_reader_action_t *a){assert(!pn_reader_input_feed(i,0,0,0,true,a));return pn_reader_input_feed(i,0,0,0,true,a);}
int main(void){
    pn_reader_input_t i={0};pn_reader_action_t a=PN_APP_OPEN;
    /* 点按：左右半屏翻页，中间不再打开工具栏；只提交一次。/ Taps: left/right halves turn pages, the middle no longer opens the toolbar; each commits once. */
    assert(!pn_reader_input_feed(&i,1,230,500,true,&a));assert(release(&i,&a) && a==PN_APP_PREVIOUS);
    assert(!pn_reader_input_feed(&i,0,0,0,true,&a));
    assert(!pn_reader_input_feed(&i,1,600,500,true,&a));assert(!pn_reader_input_feed(&i,1,350,510,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT); /* 从右边缘横向拖到中间是向左滑，翻下一页 / dragging from the right edge to the middle is a leftward swipe, next page */
    assert(!pn_reader_input_feed(&i,1,600,500,true,&a));assert(!pn_reader_input_feed(&i,1,610,510,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    assert(!pn_reader_input_feed(&i,1,100,500,true,&a));assert(release(&i,&a) && a==PN_APP_PREVIOUS);
    /* 页脚（y≥1144）与顶部留白（y<32）不接受点按和翻页。/ The footer (y>=1144) and the top margin (y<32) accept no taps or turns. */
    assert(!pn_reader_input_feed(&i,1,600,1160,true,&a));assert(!release(&i,&a));
    assert(!pn_reader_input_feed(&i,1,230,1160,true,&a));assert(!release(&i,&a));
    assert(!pn_reader_input_feed(&i,1,600,10,true,&a));assert(!release(&i,&a));
    assert(!pn_reader_input_feed(&i,1,600,1143,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    /* 滑动、多点、取消与读错。/ Swipes, multitouch, cancellation and read errors. */
    assert(!pn_reader_input_feed(&i,1,500,500,true,&a));assert(!pn_reader_input_feed(&i,1,400,505,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    assert(!pn_reader_input_feed(&i,1,600,500,true,&a));assert(!pn_reader_input_feed(&i,2,0,0,true,&a));assert(!release(&i,&a));
    assert(!pn_reader_input_feed(&i,1,600,500,true,&a));pn_reader_input_cancel(&i);assert(!release(&i,&a));
    assert(!pn_reader_input_feed(&i,1,600,500,true,&a));assert(!pn_reader_input_feed(&i,1,600,500,false,&a));assert(!release(&i,&a));
    assert(!pn_reader_input_feed(&i,1,-1,500,true,&a));assert(!release(&i,&a));
    /* 上下翻页模式：上滑/点下半屏下一页，下滑/点上半屏上一页，遵守禁用开关。
     * Vertical page-turn mode: swipe up / tap bottom half = next, swipe down / tap top half = previous, respecting disable switches. */
    i=(pn_reader_input_t){.config={.vertical_turn=true}};
    assert(!pn_reader_input_feed(&i,1,340,700,true,&a));assert(!pn_reader_input_feed(&i,1,345,580,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    assert(!pn_reader_input_feed(&i,1,340,500,true,&a));assert(!pn_reader_input_feed(&i,1,345,620,true,&a));assert(release(&i,&a) && a==PN_APP_PREVIOUS);
    assert(!pn_reader_input_feed(&i,1,500,300,true,&a));assert(release(&i,&a) && a==PN_APP_PREVIOUS);
    assert(!pn_reader_input_feed(&i,1,100,900,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    i.config.no_swipe=true;
    assert(!pn_reader_input_feed(&i,1,340,700,true,&a));assert(!pn_reader_input_feed(&i,1,345,580,true,&a));assert(!release(&i,&a));
    i.config.no_swipe=false;i.config.no_edge_tap=true;
    assert(!pn_reader_input_feed(&i,1,340,900,true,&a));assert(!release(&i,&a));
    /* 去上下栏全屏热区：顶部 y<32 与底部 y>=1144 都可翻页。/ Bar-less full-screen hit zones accept top y<32 and bottom y>=1144. */
    i=(pn_reader_input_t){.config={.full_screen=true}};
    assert(!pn_reader_input_feed(&i,1,600,10,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    assert(!pn_reader_input_feed(&i,1,100,1180,true,&a));assert(release(&i,&a) && a==PN_APP_PREVIOUS);
    i.config.vertical_turn=true;
    assert(!pn_reader_input_feed(&i,1,600,10,true,&a));assert(release(&i,&a) && a==PN_APP_PREVIOUS);
    assert(!pn_reader_input_feed(&i,1,100,1180,true,&a));assert(release(&i,&a) && a==PN_APP_NEXT);
    /* 长按正文查词：满 450 ms 立即触发 PN_APP_LOOKUP 且抬起不再翻页；短按正常翻页；大幅滑动不误触长按。
     * Long-press body lookup: fires PN_APP_LOOKUP at >=450 ms and suppresses release turn; short tap still turns; large drag never triggers lookup. */
    i=(pn_reader_input_t){0};
    assert(!pn_reader_input_feed_timed(&i,1,300,400,true,1000,&a));
    assert(!pn_reader_input_feed_timed(&i,1,304,405,true,1300,&a));
    assert(pn_reader_input_feed_timed(&i,1,305,406,true,1460,&a) && a==PN_APP_LOOKUP && i.start_x==300 && i.start_y==400);
    assert(!pn_reader_input_feed_timed(&i,1,305,406,true,1600,&a));
    assert(!pn_reader_input_feed_timed(&i,0,0,0,true,1650,&a));
    assert(!pn_reader_input_feed_timed(&i,0,0,0,true,1700,&a));
    assert(!pn_reader_input_feed_timed(&i,1,600,400,true,2000,&a));
    assert(!pn_reader_input_feed_timed(&i,0,0,0,true,2100,&a));
    assert(pn_reader_input_feed_timed(&i,0,0,0,true,2120,&a) && a==PN_APP_NEXT);
    /* 竖排布局输入排除：点左右状态栏带不误翻页/不触发长按，点原底部无返回条时正常翻页，有返回条时排除底部。
     * Vertical layout exclusion: side rail taps never turn or long-press; bottom taps turn unless the return strip is active. */
    i=(pn_reader_input_t){.config={.vertical_layout=true,.left_bar=82,.right_bar=76,.use_gestures=true,.gestures=pn_gesture_prefs_default()}};
    pn_status_bar_set_return_bar(false);
    assert(!pn_reader_input_feed_timed(&i,1,40,600,true,3000,&a));
    assert(!pn_reader_input_feed_timed(&i,1,40,600,true,3600,&a));
    assert(!release(&i,&a) && !i.last_tap);
    assert(!pn_reader_input_feed_timed(&i,1,640,600,true,4000,&a));
    assert(!release(&i,&a) && !i.last_tap);
    assert(!pn_reader_input_feed_timed(&i,1,500,1190,true,4500,&a));
    assert(release(&i,&a) && a==PN_APP_NEXT && i.last_tap);
    assert(!pn_reader_input_feed_timed(&i,1,200,20,true,4800,&a));
    assert(release(&i,&a) && a==PN_APP_PREVIOUS && i.last_tap);
    /* 竖排激活返回条时，底部 56px 不触发翻页；从左侧栏起手的滑动仍保留手势能力。/ Active return bar excludes bottom 56 px; swipes from a rail still work. */
    pn_status_bar_set_return_bar(true);
    assert(!pn_reader_input_feed_timed(&i,1,120,1190,true,5000,&a));
    assert(!release(&i,&a) && !i.last_tap);
    pn_status_bar_set_return_bar(false);
    assert(!pn_reader_input_feed_timed(&i,1,40,600,true,5500,&a));
    assert(!pn_reader_input_feed_timed(&i,1,220,605,true,5550,&a));
    assert(release(&i,&a) && a==PN_APP_PREVIOUS);

    /* 全部 9 个屏幕手势槽位：左/右全高 112 px 边带、垂直边滑互斥、居中翻页与点按不冲突。
     * All 9 screen gesture slots: full-height 112 px left/right inward bands, orthogonal vertical edge drags, center turns and taps unaffected. */
    {
        pn_gesture_prefs_t g=pn_gesture_prefs_default();
        g.slots[PN_GSLOT_SWIPE_UP]=PN_GACT_TOC;
        g.slots[PN_GSLOT_SWIPE_DOWN]=PN_GACT_TOOLBAR;
        g.slots[PN_GSLOT_TOP_DOWN]=PN_GACT_REFRESH;
        g.slots[PN_GSLOT_LEFT_EDGE_IN]=PN_GACT_BOOKMARK;
        g.slots[PN_GSLOT_RIGHT_EDGE_IN]=PN_GACT_DICT;
        g.slots[PN_GSLOT_LEFT_EDGE_VERT]=PN_GACT_PREV_CHAPTER;
        g.slots[PN_GSLOT_RIGHT_EDGE_VERT]=PN_GACT_NEXT_CHAPTER;
        g.slots[PN_GSLOT_BOT_LEFT_UP]=PN_GACT_JUMP;
        g.slots[PN_GSLOT_BOT_RIGHT_UP]=PN_GACT_LOCK;
        i=(pn_reader_input_t){.config={.use_gestures=true,.gestures=g}};

        // 顶部下拉全宽 / Top-edge swipe down across full width.
        assert(!pn_reader_input_feed(&i,1,580,40,true,&a));
        assert(!pn_reader_input_feed(&i,1,585,150,true,&a));
        assert(release(&i,&a) && a==PN_APP_REFRESH);
        // 左边缘内滑覆盖上/中/下全高及 112px 边带 / Left edge inward across upper/middle/lower height and 112 px band.
        const int left_ys[]={200,600,900,1140};
        for(unsigned k=0;k<4;k++){
            int sx=(k==1)?96:20;
            assert(!pn_reader_input_feed(&i,1,sx,left_ys[k],true,&a));
            assert(!pn_reader_input_feed(&i,1,sx+120,left_ys[k]+4,true,&a));
            assert(release(&i,&a) && a==PN_APP_BOOKMARK);
        }
        // 右边缘内滑覆盖上/中/下全高及 112px 边带 / Right edge inward across upper/middle/lower height and 112 px band.
        const int right_ys[]={200,600,900,1140};
        for(unsigned k=0;k<4;k++){
            int sx=(k==1)?588:664;
            assert(!pn_reader_input_feed(&i,1,sx,right_ys[k],true,&a));
            assert(!pn_reader_input_feed(&i,1,sx-120,right_ys[k]-4,true,&a));
            assert(release(&i,&a) && a==PN_APP_DICT_SEARCH);
        }
        // 边带外（x=112 / x=571）与居中横滑仍走普通左右翻页 / Outside 112 px band and center horizontal swipes still turn pages normally.
        assert(!pn_reader_input_feed(&i,1,112,600,true,&a));
        assert(!pn_reader_input_feed(&i,1,240,600,true,&a));
        assert(release(&i,&a) && a==PN_APP_PREVIOUS);
        assert(!pn_reader_input_feed(&i,1,571,600,true,&a));
        assert(!pn_reader_input_feed(&i,1,440,600,true,&a));
        assert(release(&i,&a) && a==PN_APP_NEXT);
        assert(!pn_reader_input_feed(&i,1,260,600,true,&a));
        assert(!pn_reader_input_feed(&i,1,420,600,true,&a));
        assert(release(&i,&a) && a==PN_APP_PREVIOUS);
        // 左右边缘垂直滑与内滑方向严格互斥 / Vertical edge drags stay orthogonal to inward horizontal swipes.
        assert(!pn_reader_input_feed(&i,1,40,600,true,&a));
        assert(!pn_reader_input_feed(&i,1,44,480,true,&a));
        assert(release(&i,&a) && a==PN_APP_PREV_CHAPTER);
        assert(!pn_reader_input_feed(&i,1,640,600,true,&a));
        assert(!pn_reader_input_feed(&i,1,636,740,true,&a));
        assert(release(&i,&a) && a==PN_APP_NEXT_CHAPTER);
        // 屏幕内上/下滑与左下/右下边缘上滑 / Center up/down and bottom-left/right upward edge swipes.
        assert(!pn_reader_input_feed(&i,1,340,700,true,&a));
        assert(!pn_reader_input_feed(&i,1,342,560,true,&a));
        assert(release(&i,&a) && a==PN_APP_TOC);
        assert(!pn_reader_input_feed(&i,1,340,500,true,&a));
        assert(!pn_reader_input_feed(&i,1,342,640,true,&a));
        assert(release(&i,&a) && a==PN_APP_TOOLS);
        assert(!pn_reader_input_feed(&i,1,180,1150,true,&a));
        assert(!pn_reader_input_feed(&i,1,182,1020,true,&a));
        assert(release(&i,&a) && a==PN_APP_JUMP);
        assert(!pn_reader_input_feed(&i,1,500,1150,true,&a));
        assert(!pn_reader_input_feed(&i,1,498,1020,true,&a));
        assert(release(&i,&a) && a==PN_APP_LOCK);
        // 边带内普通轻点仍按触控区翻页 / Plain taps inside edge bands still honor tap zones.
        assert(!pn_reader_input_feed(&i,1,60,600,true,&a));
        assert(release(&i,&a) && a==PN_APP_PREVIOUS && i.last_tap);
        assert(!pn_reader_input_feed(&i,1,620,600,true,&a));
        assert(release(&i,&a) && a==PN_APP_NEXT && i.last_tap);

        /* 底沿过渡带（y ∈ [1216, 1300)）：跨界上滑正常触发，原地轻点/长按/横拖不误触发，三键区（y>=1300）完全拒绝。
         * Bottom chin transition band (y in [1216, 1300)): upward swipe triggers, stationary tap/hold/horizontal drag never fire, key strip (y>=1300) rejected. */
        i.config.full_screen=true; // 即使无底栏全屏，过渡带点按与长按也绝不能误触发正文动作 / Even in bar-less full-screen, chin taps/holds never fire body actions.
        assert(!pn_reader_input_feed_timed(&i,1,180,1230,true,6000,&a));
        assert(!pn_reader_input_feed_timed(&i,1,180,1080,true,6050,&a));
        assert(release(&i,&a) && a==PN_APP_JUMP);
        assert(!pn_reader_input_feed_timed(&i,1,500,1290,true,6100,&a));
        assert(!pn_reader_input_feed_timed(&i,1,500,1120,true,6150,&a));
        assert(release(&i,&a) && a==PN_APP_LOCK);
        // 过渡带静止轻点与长按不误翻页、不弹菜单 / Stationary tap and long hold in chin never turn or open long-press menu.
        assert(!pn_reader_input_feed_timed(&i,1,180,1230,true,6200,&a));
        assert(!pn_reader_input_feed_timed(&i,1,180,1230,true,6800,&a));
        assert(!release(&i,&a) && !i.last_tap);
        // 过渡带横向拖动不触发边滑或翻页 / Horizontal drag in chin never triggers side swipe or page turn.
        assert(!pn_reader_input_feed_timed(&i,1,20,1230,true,7000,&a));
        assert(!pn_reader_input_feed_timed(&i,1,200,1230,true,7050,&a));
        assert(!release(&i,&a) && !i.last_tap);
        // 屏下三键区（y=1320）即使拖入屏内也必须被拒绝 / Touch-key zone (y=1320) stays rejected even when dragged onto the screen.
        assert(!pn_reader_input_feed_timed(&i,1,180,1320,true,7200,&a));
        assert(!pn_reader_input_feed_timed(&i,1,180,1080,true,7250,&a));
        assert(!release(&i,&a) && !i.last_tap);

        /* 硬件 UP 终点坐标（ending=true）：单帧快滑保留终点位移；重复 UP 报告不重置释放计数也不重复提交；抬手不误触长按。
         * Hardware UP endpoint (ending=true): single-frame fast swipes retain endpoint; repeated UP reports never reset settling or duplicate; release never fires long-press. */
        i.config.full_screen=false;
        assert(!pn_reader_input_feed_timed_ex(&i,1,20,700,true,false,8000,&a));
        assert(!pn_reader_input_feed_timed_ex(&i,0,150,704,true,true,8020,&a));
        assert(pn_reader_input_feed_timed_ex(&i,0,150,704,true,true,8030,&a) && a==PN_APP_BOOKMARK);
        assert(!pn_reader_input_feed_timed_ex(&i,0,150,704,true,true,8040,&a) && !i.last_tap);
        // 底沿过渡区单帧快滑 / Single-frame fast swipe from chin transition band.
        assert(!pn_reader_input_feed_timed_ex(&i,1,180,1230,true,false,8100,&a));
        assert(!pn_reader_input_feed_timed_ex(&i,0,180,1080,true,true,8120,&a));
        assert(pn_reader_input_feed_timed_ex(&i,0,180,1080,true,true,8130,&a) && a==PN_APP_JUMP);
        // 临近长按阈值的抬手终点不误触长按 / Release endpoint arriving past long-press threshold never triggers long-press.
        assert(!pn_reader_input_feed_timed_ex(&i,1,300,500,true,false,8200,&a));
        assert(!pn_reader_input_feed_timed_ex(&i,0,302,500,true,true,8700,&a));
        assert(pn_reader_input_feed_timed_ex(&i,0,302,500,true,true,8710,&a) && a==PN_APP_PREVIOUS && i.last_tap);

        /* 一级页 pn_root_swipe_feed：四边仅认锁屏/全刷，左右边避开 y>=1104 底栏且不延迟底栏导航，过渡区上滑可用，三键区拒绝。
         * Root pn_root_swipe_feed: four inward edges allow lock/refresh only, side edges exclude y>=1104 bottom nav without delaying nav, chin upward swipe works, key strip rejected. */
        pn_gesture_prefs_t rg=pn_gesture_prefs_default();
        rg.slots[PN_GSLOT_TOP_DOWN]=PN_GACT_REFRESH;
        rg.slots[PN_GSLOT_LEFT_EDGE_IN]=PN_GACT_LOCK;
        rg.slots[PN_GSLOT_RIGHT_EDGE_IN]=PN_GACT_REFRESH;
        rg.slots[PN_GSLOT_BOT_LEFT_UP]=PN_GACT_NONE;
        rg.slots[PN_GSLOT_BOT_RIGHT_UP]=PN_GACT_NONE;
        rg.slots[PN_GSLOT_SWIPE_UP]=PN_GACT_TOC; // 非全局动作 / Non-global action
        rg.slots[PN_GSLOT_SWIPE_DOWN]=PN_GACT_TOOLBAR; // 非全局动作 / Non-global action
        assert(!pn_root_swipe_delays_nav(&rg));
        pn_root_swipe_t rs={0};
        // 顶边全刷 / Top edge refresh.
        assert(!pn_root_swipe_feed(&rs,&rg,16,1,340,40,true,false,&a));
        assert(pn_root_swipe_feed(&rs,&rg,16,0,340,160,true,true,&a) && a==PN_APP_REFRESH);
        // 左边中部（x=96, y=600）锁屏 / Left middle (x=96, y=600) lock.
        assert(!pn_root_swipe_feed(&rs,&rg,17,1,96,600,true,false,&a));
        assert(pn_root_swipe_feed(&rs,&rg,17,0,220,602,true,true,&a) && a==PN_APP_LOCK);
        // 右边下部（x=588, y=900）全刷 / Right lower (x=588, y=900) refresh.
        assert(!pn_root_swipe_feed(&rs,&rg,8,1,588,900,true,false,&a));
        assert(pn_root_swipe_feed(&rs,&rg,8,0,460,900,true,true,&a) && a==PN_APP_REFRESH);
        // 一级页底栏（y=1150）内左右滑不触发侧边内滑，保护即时底栏切页 / Side swipes starting in y>=1104 bottom bar never trigger root side swipe.
        assert(!pn_root_swipe_feed(&rs,&rg,16,1,40,1150,true,false,&a));
        assert(!pn_root_swipe_feed(&rs,&rg,16,0,220,1150,true,true,&a));
        // 非全局动作在一级页不生效 / Non-global bindings never fire on root views.
        assert(!pn_root_swipe_feed(&rs,&rg,16,1,340,700,true,false,&a));
        assert(!pn_root_swipe_feed(&rs,&rg,16,0,340,500,true,true,&a));
        // 底部全局绑定支持底沿过渡区上滑且拒绝三键区 / Bottom global bindings accept chin upward swipe and reject key strip.
        rg.slots[PN_GSLOT_BOT_LEFT_UP]=PN_GACT_LOCK;
        rg.slots[PN_GSLOT_BOT_RIGHT_UP]=PN_GACT_REFRESH;
        assert(pn_root_swipe_delays_nav(&rg));
        assert(!pn_root_swipe_feed(&rs,&rg,16,1,180,1230,true,false,&a));
        assert(pn_root_swipe_feed(&rs,&rg,16,0,180,1080,true,true,&a) && a==PN_APP_LOCK);
        assert(!pn_root_swipe_feed(&rs,&rg,16,1,500,1230,true,false,&a));
        assert(pn_root_swipe_feed(&rs,&rg,16,0,500,1080,true,true,&a) && a==PN_APP_REFRESH);
        assert(!pn_root_swipe_feed(&rs,&rg,16,1,180,1320,true,false,&a));
        assert(!pn_root_swipe_feed(&rs,&rg,16,0,180,1080,true,true,&a));
    }
    puts("reader input: release once, long-press lookup, vertical turn, full screen, vertical rails, 9 gesture slots, chin transition, ending endpoint, root swipes, swipe, multitouch and cancellation passed");return 0;
}
