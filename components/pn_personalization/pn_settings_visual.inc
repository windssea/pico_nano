/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：可视化设置二级页：状态栏格子定制，以及四页签「翻页与按键」（屏下三键 / 屏幕手势 / 触控区域 / 摘录自翻）。
 * English: Visual settings sub-pages: slot-based status bar editor and the 4-tab "Page Turn & Keys" screen (Bottom Keys / Screen Gestures / Tap Zones / Highlight & Auto-Turn).
 */

enum {
    KEYS_TAB_KEYS = 0,      ///< 屏下三键 / Bottom three keys
    KEYS_TAB_GESTURES = 1,  ///< 屏幕手势 / Screen gestures & swipe direction
    KEYS_TAB_TAP_ZONES = 2, ///< 触控区域 / Reading tap-zone schemes
    KEYS_TAB_HIGHLIGHT = 3, ///< 摘录自翻 / Highlighting, auto-turn & shake-to-turn
    KEYS_TAB_COUNT = 4      ///< 翻页与按键页签总数 / Total tabs in Page Turn & Keys
};

static const char *const keys_tab_labels[KEYS_TAB_COUNT]={"屏下三键","屏幕手势","触控区域","摘录自翻"};
static const char *const gact_names[PN_GACT_COUNT]={"关闭","上一页","下一页","阅读菜单","阅读目录","阅读进度","添加书签","离线查词","立即全刷","自动翻页","锁屏","上一章","下一章"};
static const char *const gslot_titles[PN_GSLOT_COUNT]={
    "屏幕内 ↑","屏幕内 ↓","顶部下拉 ↓","左边缘 →","右边缘 ←","左边缘 ↕","右边缘 ↕","左下边缘 ↑","右下边缘 ↑"
};
static const char *const tap_zone_names[PN_TAP_ZONE_COUNT]={"左右两分","上下两分","左中右三区","单手右手","全屏下页","单手左手","关闭点按"};
static const char *const tap_zone_descs[PN_TAP_ZONE_COUNT]={
    "左上页 · 右下页","上半上页 · 下半下页","左上 · 中菜单 · 右下","左与右上上 · 右下下","轻点任意处翻下页","右与左上上 · 左下下","仅用滑动或按键翻页"
};
static const char *const swipe_turn_names[PN_SWIPE_TURN_COUNT]={"左右滑动","上下滑动","关闭滑动"};
static const char *const key_map_names[PN_KEY_MAP_COUNT]={"默认","反手","双下页","关闭"};
static const char *const key_map_notes[PN_KEY_MAP_COUNT]={"1上/3下","1下/3上","1与3皆下","禁1/3翻"};
static const char *const key2_short_names[5]={"首页","菜单","全刷","书签","自翻"};
static const char *const key2_short_notes[5]={"默认","阅读栏","清残影","加书签","自动翻"};
static const char *const key2_long_names[PN_KEY2_LONG_COUNT]={"锁屏","菜单","排版","首页","关闭"};
static const char *const key2_long_notes[PN_KEY2_LONG_COUNT]={"默认","阅读栏","调排版","回主页","防误触"};
static const char *const lp_mode_names[PN_LP_COUNT]={"查词","摘录","关闭","双选条"};
static const uint8_t lp_mode_order[PN_LP_COUNT]={PN_LP_MENU,PN_LP_DICT,PN_LP_HIGHLIGHT,PN_LP_OFF};
static const char *const lp_disp_names[PN_LP_COUNT]={"双选条","查词","摘录","关闭"};
static const char *const lp_disp_notes[PN_LP_COUNT]={"摘录/查词","弹窗摘录","直接按句","防误触"};
static const char *const shake_sens_names[PN_SHAKE_SENS_COUNT]={"低","中","高","极高"};
static const char *const shake_sens_notes[PN_SHAKE_SENS_COUNT]={"防误触","均衡","轻晃","轻甩"};
static int lp_disp_index(uint8_t mode){
    for(int i=0;i<(int)PN_LP_COUNT;i++)if(lp_mode_order[i]==mode)return i;
    return 0;
}

static pn_status_t draw_picker_modal(pn_font_t *font,pn_frame_t *f,const char *title,const char *subtitle,const char *const *items,unsigned count,int current){
    return pn_status_bar_ui_picker_modal(font,f,title,subtitle,items,count,current);
}
static int hit_picker_modal(unsigned count,int x,int y,int base_cmd,int close_cmd){
    return pn_status_bar_ui_picker_hit(count,x,y,base_cmd,close_cmd);
}
static pn_status_t draw_status_bar(pn_settings_ui_t *ui,su_t *u){
    return pn_status_bar_ui_render(&u->font,&u->canvas,&ui->status_bar,u->sbar_pick_slot,u->sbar_step_mult,PN_SBAR_SCOPE_GLOBAL,
        u->status_bar_return_screen==SCREEN_MAIN?"< 设置":"< 返回",u->message);
}

/* 翻页与按键共用顶栏 + 4 页签栏。/ Shared header + 4-tab bar for "Page Turn & Keys". */
static pn_status_t draw_keys_header(pn_font_t *font,pn_frame_t *f,unsigned tab){
    pn_status_t s=pn_w_header(font,f,"< 设置","翻页与按键",NULL);
    if(s==PN_OK)s=pn_w_tabs(font,f,keys_tab_labels,KEYS_TAB_COUNT,tab<KEYS_TAB_COUNT?tab:0u,PN_W_TABS_Y,PN_W_TABS_H);
    return s;
}

/* ---------------- Tab 0: 屏下三键 (KEYS_TAB_KEYS) ---------------- */
#define KT_KEY_MAP_TITLE_Y 248
#define KT_KEY_MAP_Y 262
#define KT_KEY_MAP_H 86
#define KT_KEY2_SHORT_TITLE_Y 394
#define KT_KEY2_SHORT_Y 408
#define KT_KEY2_SHORT_H 86
#define KT_KEY2_LONG_TITLE_Y 540
#define KT_KEY2_LONG_Y 554
#define KT_KEY2_LONG_H 86
#define KT_TIP_CARD_Y 676
#define KT_TIP_CARD_H 248
#define KT_MSG_Y 968

static pn_status_t draw_keys_tip_summary(pn_font_t *font,pn_frame_t *f,const pn_gesture_prefs_t *g){
    int orig=font->pixels;
    const char *k2s=g->key2_short_action<5u?key2_short_names[g->key2_short_action]:"首页";
    const char *k2l=g->key2_long_action<PN_KEY2_LONG_COUNT?key2_long_names[g->key2_long_action]:"锁屏";
    char summary[64];snprintf(summary,sizeof summary,"当前中键：短按%s · 长按%s",k2s,k2l);
    pn_frame_rect(f,180,KT_TIP_CARD_Y+196,454,36,PN_UI_SURFACE);
    pn_status_t s=pn_font_size(font,21);
    if(s==PN_OK)s=pn_w_text_ex(font,f,summary,182,KT_TIP_CARD_Y+222,450,PN_ALIGN_LEFT,PN_UI_MUTED,true);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static pn_status_t draw_keys_tab_keys(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    const pn_gesture_prefs_t *g=&ui->gestures;
    pn_status_t s=draw_keys_header(font,f,KEYS_TAB_KEYS);
    int orig=font->pixels;
    if(s==PN_OK)s=pn_w_group(font,f,"KEY1 / KEY3（阅读翻页）",KT_KEY_MAP_TITLE_Y);
    if(s==PN_OK)s=pn_w_segments(font,f,key_map_names,key_map_notes,PN_KEY_MAP_COUNT,(int)(g->key_map<PN_KEY_MAP_COUNT?g->key_map:0u),KT_KEY_MAP_Y,KT_KEY_MAP_H);
    if(s==PN_OK)s=pn_w_group(font,f,"KEY2 中键短按（阅读正文时）",KT_KEY2_SHORT_TITLE_Y);
    if(s==PN_OK)s=pn_w_segments(font,f,key2_short_names,key2_short_notes,5,(int)(g->key2_short_action<5u?g->key2_short_action:0u),KT_KEY2_SHORT_Y,KT_KEY2_SHORT_H);
    if(s==PN_OK)s=pn_w_group(font,f,"KEY2 中键长按（阅读正文时）",KT_KEY2_LONG_TITLE_Y);
    if(s==PN_OK)s=pn_w_segments(font,f,key2_long_names,key2_long_notes,PN_KEY2_LONG_COUNT,(int)(g->key2_long_action<PN_KEY2_LONG_COUNT?g->key2_long_action:0u),KT_KEY2_LONG_Y,KT_KEY2_LONG_H);

    // 底部紧凑机身三键示意 + 统一引导横条样式的作用范围提示卡。/ Compact device 3-key schematic + unified callout-style scope card.
    pn_w_round_fill(f,PN_UI_MARGIN,KT_TIP_CARD_Y,620,KT_TIP_CARD_H,16,PN_UI_SURFACE);
    pn_w_round_stroke(f,PN_UI_MARGIN,KT_TIP_CARD_Y,620,KT_TIP_CARD_H,16,1.0f,12);
    pn_w_round_fill(f,PN_UI_MARGIN+12,KT_TIP_CARD_Y+18,4,KT_TIP_CARD_H-36,2,4);
    int dx=62,dy=KT_TIP_CARD_Y+34,dw=100,dh=178;
    pn_w_round_fill(f,dx,dy,dw,dh,14,PN_UI_PAPER);
    pn_w_round_stroke(f,dx,dy,dw,dh,14,1.5f,6);
    pn_w_round_fill(f,dx+10,dy+12,dw-20,dh-54,6,PN_UI_PAPER);
    pn_w_round_stroke(f,dx+10,dy+12,dw-20,dh-54,6,1.0f,9);
    // 顶部电源键与底部三键。/ Top power button and bottom three keys.
    pn_w_round_fill(f,dx+dw-32,dy-5,20,6,3,PN_UI_INK);
    for(int i=0;i<3;i++)pn_w_round_fill(f,dx+13+i*27,dy+dh-28,20,10,4,i==1?PN_UI_INK:6);
    if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,"按键作用范围说明",182,KT_TIP_CARD_Y+46,450,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(s==PN_OK){
        s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,"• 以上映射仅对阅读正文生效\n• 设置、目录与弹窗中长按中键固定返回\n• 电源键随时锁屏（自动保存）或唤醒",182,KT_TIP_CARD_Y+82,452,4,32,4,false);
    }
    pn_frame_rect(f,182,KT_TIP_CARD_Y+188,446,1,12);
    if(s==PN_OK)s=draw_keys_tip_summary(font,f,g);
    if(s==PN_OK && *u->message)s=note(u,u->message,KT_MSG_Y);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}

/* ---------------- Tab 1: 屏幕手势 (KEYS_TAB_GESTURES) ---------------- */
#define GS_SWIPE_Y 222
#define GS_SWIPE_H 56

static void gesture_pill_rect(int slot,int *rx,int *ry,int *rw,int *rh){
    *rh=48;
    switch(slot){
        case PN_GSLOT_TOP_DOWN:       *rx=244;*ry=330;*rw=196;break;
        case PN_GSLOT_LEFT_EDGE_IN:   *rx=136;*ry=408;*rw=160;break;
        case PN_GSLOT_RIGHT_EDGE_IN:  *rx=388;*ry=408;*rw=160;break;
        case PN_GSLOT_SWIPE_UP:       *rx=232;*ry=516;*rw=220;break;
        case PN_GSLOT_SWIPE_DOWN:     *rx=232;*ry=688;*rw=220;break;
        case PN_GSLOT_LEFT_EDGE_VERT: *rx=136;*ry=822;*rw=160;break;
        case PN_GSLOT_RIGHT_EDGE_VERT:*rx=388;*ry=822;*rw=160;break;
        case PN_GSLOT_BOT_LEFT_UP:    *rx=136;*ry=978;*rw=160;break;
        case PN_GSLOT_BOT_RIGHT_UP:   *rx=388;*ry=978;*rw=160;break;
        default:*rx=0;*ry=0;*rw=0;*rh=0;break;
    }
}
static pn_status_t draw_gesture_pill(pn_font_t *font,pn_frame_t *f,int slot,uint8_t act){
    int x,y,w,h;gesture_pill_rect(slot,&x,&y,&w,&h);
    bool on_act=(act!=PN_GACT_NONE && act<PN_GACT_COUNT);
    char lbl[32];snprintf(lbl,sizeof lbl,"%s >",act<PN_GACT_COUNT?gact_names[act]:"关闭");
    pn_w_round_fill(f,x,y,w,h,12,on_act?PN_UI_INK:PN_UI_SURFACE);
    pn_w_round_stroke(f,x,y,w,h,12,1.5f,on_act?PN_UI_INK:9);
    return pn_w_text_ex(font,f,lbl,x+6,y+32,w-12,PN_ALIGN_CENTER,on_act?PN_UI_PAPER:3,on_act);
}
static pn_status_t draw_keys_tab_gestures(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    const pn_gesture_prefs_t *g=&ui->gestures;
    pn_status_t s=draw_keys_header(font,f,KEYS_TAB_GESTURES);
    int orig=font->pixels;
    // 顶部翻页滑动方向 3 段。/ Top swipe-turn 3-segment selector.
    if(s==PN_OK)s=pn_w_segments(font,f,swipe_turn_names,NULL,PN_SWIPE_TURN_COUNT,(int)(g->swipe_turn<PN_SWIPE_TURN_COUNT?g->swipe_turn:0u),GS_SWIPE_Y,GS_SWIPE_H);
    // 机身屏幕线框（x=88..596, y=292..1084）。/ Device screen wireframe box.
    const int fx=88,fy=292,fw=508,fh=792;
    pn_w_round_fill(f,fx+2,fy+2,fw-4,fh,20,PN_UI_SELECT);
    pn_w_round_fill(f,fx,fy,fw,fh,20,PN_UI_PAPER);
    pn_w_round_stroke(f,fx,fy,fw,fh,20,1.5f,7);
    // 顶部下拉把手示意。/ Top pull-down handle indicator.
    pn_w_round_fill(f,292,fy+2,100,24,8,6);
    for(int d=0;d<6;d++){pn_frame_rect(f,336+d,fy+10+d,2,2,PN_UI_PAPER);pn_frame_rect(f,347-d,fy+10+d,2,2,PN_UI_PAPER);}
    // 左右整边内滑触发带与向内箭头示意。/ Left & right full-edge inward swipe rails and arrows.
    pn_w_round_stroke(f,fx-2,360,22,556,10,1.5f,8);
    pn_w_round_stroke(f,fx+fw-20,360,22,556,10,1.5f,8);
    pn_frame_rect(f,fx+12,431,14,2,6);
    pn_frame_rect(f,fx+fw-26,431,14,2,6);
    for(int d=0;d<6;d++){
        pn_frame_rect(f,fx+21+d,426+d,2,2,6);pn_frame_rect(f,fx+21+d,436-d,2,2,6);
        pn_frame_rect(f,fx+fw-23-d,426+d,2,2,6);pn_frame_rect(f,fx+fw-23-d,436-d,2,2,6);
    }
    // 左右垂直滑动长箭头。/ Left & right vertical edge drag arrows.
    pn_frame_rect(f,118,504,2,394,8);pn_frame_rect(f,564,504,2,394,8);
    pn_w_dot(f,119.0f,504.0f,4.0f,6);pn_w_dot(f,119.0f,898.0f,4.0f,6);
    pn_w_dot(f,565.0f,504.0f,4.0f,6);pn_w_dot(f,565.0f,898.0f,4.0f,6);
    // 中心圆点与上下双向实心箭头。/ Center dot with up/down arrowheads.
    pn_frame_rect(f,341,576,2,100,PN_UI_INK);
    pn_w_dot(f,342.0f,626.0f,7.0f,PN_UI_INK);
    for(int d=0;d<7;d++){
        pn_frame_rect(f,341-d,574+d,2*d+2,1,PN_UI_INK);
        pn_frame_rect(f,341-d,678-d,2*d+2,1,PN_UI_INK);
    }
    // 底部左右上滑耳朵。/ Bottom-left & bottom-right swipe-up tabs.
    pn_w_round_stroke(f,160,fy+fh-28,112,28,12,1.5f,8);
    pn_w_round_stroke(f,412,fy+fh-28,112,28,12,1.5f,8);

    if(s==PN_OK)s=pn_font_size(font,22);
    for(int slot=0;slot<PN_GSLOT_COUNT && s==PN_OK;slot++){
        s=draw_gesture_pill(font,f,slot,g->slots[slot]);
    }
    if(s==PN_OK){
        const char *tip=*u->message?u->message:
            (g->swipe_turn==PN_SWIPE_TURN_TB?"已选上下滑动翻页，屏幕内上下滑优先翻页。":"轻点任意方位胶囊自定义手势；锁屏与全刷跨主页生效。");
        s=pn_w_callout(font,f,tip,1102,84,2u);
    }
    if(s==PN_OK && u->gesture_pick_slot>=0 && u->gesture_pick_slot<(int)PN_GSLOT_COUNT){
        s=draw_picker_modal(font,f,gslot_titles[u->gesture_pick_slot],"锁屏与立即全刷也适用于四个主页",gact_names,PN_GACT_COUNT,(int)g->slots[u->gesture_pick_slot]);
    }
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}

/* ---------------- Tab 2: 触控区域 (KEYS_TAB_TAP_ZONES) ---------------- */
static void tap_zone_card_rect(unsigned i,int *cx,int *cy,int *cw,int *ch){
    if(i==6u){*cx=32;*cy=990;*cw=620;*ch=148;return;}
    int col=(int)(i%2u),row=(int)(i/2u);
    *cx=32+col*318;*cy=258+row*244;*cw=302;*ch=230;
}
static pn_status_t draw_tap_zone_card(pn_font_t *font,pn_frame_t *f,const pn_settings_ui_t *ui,unsigned i){
    int orig=font->pixels;
    int cx,cy,cw,ch;tap_zone_card_rect(i,&cx,&cy,&cw,&ch);
    bool sel=(ui->gestures.tap_zone==(uint8_t)i);
    pn_frame_rect(f,cx-2,cy-2,cw+4,ch+6,PN_UI_PAPER);
    pn_w_round_fill(f,cx+2,cy+2,cw-4,ch,16,PN_UI_SELECT);
    pn_w_round_fill(f,cx,cy,cw,ch,16,PN_UI_PAPER);
    pn_w_round_stroke(f,cx,cy,cw,ch,16,sel?2.5f:1.5f,sel?PN_UI_INK:9);
    // 缩略屏区域示意。/ Miniature screen zone schematic.
    int sx=cx+(i==6u?24:75),sy=cy+(i==6u?16:14),sw=152,sh=(i==6u?116:120);
    pn_w_round_fill(f,sx,sy,sw,sh,8,PN_UI_PAPER);
    pn_w_round_stroke(f,sx,sy,sw,sh,8,1.5f,5);
    pn_status_t s=pn_font_size(font,19);
    if(i==PN_TAP_ZONE_LR){
        pn_frame_rect(f,sx+sw/2,sy+2,1,sh-4,7);
        pn_frame_rect(f,sx+sw/2+2,sy+2,sw/2-4,sh-4,14);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上页",sx+2,sy+68,sw/2-4,PN_ALIGN_CENTER,5,false);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"下页",sx+sw/2+2,sy+68,sw/2-4,PN_ALIGN_CENTER,PN_UI_INK,true);
    }else if(i==PN_TAP_ZONE_TB){
        pn_frame_rect(f,sx+2,sy+sh/2,sw-4,1,7);
        pn_frame_rect(f,sx+2,sy+sh/2+2,sw-4,sh/2-4,14);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上页",sx+4,sy+38,sw-8,PN_ALIGN_CENTER,5,false);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"下页",sx+4,sy+96,sw-8,PN_ALIGN_CENTER,PN_UI_INK,true);
    }else if(i==PN_TAP_ZONE_THREE_COL){
        int w3=sw/3;
        pn_frame_rect(f,sx+w3,sy+2,1,sh-4,7);pn_frame_rect(f,sx+2*w3,sy+2,1,sh-4,7);
        pn_frame_rect(f,sx+w3+2,sy+2,w3-3,sh-4,13);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上",sx+2,sy+68,w3-4,PN_ALIGN_CENTER,5,false);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"菜单",sx+w3+2,sy+68,w3-4,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"下",sx+2*w3+2,sy+68,w3-4,PN_ALIGN_CENTER,PN_UI_INK,false);
    }else if(i==PN_TAP_ZONE_ONE_HAND_R){
        int w3=sw/3;
        pn_frame_rect(f,sx+w3,sy+2,1,sh-4,7);
        pn_frame_rect(f,sx+w3+1,sy+sh/2,sw-w3-3,1,7);
        pn_frame_rect(f,sx+w3+2,sy+sh/2+2,sw-w3-4,sh/2-4,14);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上",sx+2,sy+68,w3-4,PN_ALIGN_CENTER,5,false);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上页",sx+w3+2,sy+38,sw-w3-4,PN_ALIGN_CENTER,5,false);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"下页",sx+w3+2,sy+96,sw-w3-4,PN_ALIGN_CENTER,PN_UI_INK,true);
    }else if(i==PN_TAP_ZONE_ONE_HAND_L){
        int w23=sw*2/3;
        pn_frame_rect(f,sx+w23,sy+2,1,sh-4,7);
        pn_frame_rect(f,sx+2,sy+sh/2,w23-2,1,7);
        pn_frame_rect(f,sx+2,sy+sh/2+2,w23-2,sh/2-4,14);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上页",sx+2,sy+38,w23-4,PN_ALIGN_CENTER,5,false);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"下页",sx+2,sy+96,w23-4,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"上",sx+w23+2,sy+68,sw-w23-4,PN_ALIGN_CENTER,5,false);
    }else if(i==PN_TAP_ZONE_ALL_NEXT){
        pn_frame_rect(f,sx+2,sy+2,sw-4,sh-4,14);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"全屏下页",sx+4,sy+68,sw-8,PN_ALIGN_CENTER,PN_UI_INK,true);
    }else{
        pn_frame_rect(f,sx+2,sy+2,sw-4,sh-4,13);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"禁用点按",sx+4,sy+66,sw-8,PN_ALIGN_CENTER,5,false);
    }
    if(sel){
        pn_w_dot(f,(float)(cx+cw-24),(float)(cy+24),13.0f,PN_UI_INK);
        pn_w_icon(f,PN_ICON_CHECK,cx+cw-32,cy+16,16,PN_UI_PAPER);
    }
    if(s==PN_OK){
        int tx=(i==6u)?(sx+sw+24):(cx+12),tw=(i==6u)?(cw-sw-68):(cw-24),ty=(i==6u)?(cy+62):(cy+174);
        s=pn_font_size(font,25);
        if(s==PN_OK)s=pn_w_text_ex(font,f,tap_zone_names[i],tx,ty,tw,i==6u?PN_ALIGN_LEFT:PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_ex(font,f,tap_zone_descs[i],tx,ty+30,tw,i==6u?PN_ALIGN_LEFT:PN_ALIGN_CENTER,5,false);}
    }
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static pn_status_t draw_keys_tab_tap_zones(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=draw_keys_header(font,f,KEYS_TAB_TAP_ZONES);
    int orig=font->pixels;
    if(s==PN_OK)s=pn_w_group(font,f,"轻点阅读正文时的翻页与菜单热区",242);
    for(unsigned i=0;i<PN_TAP_ZONE_COUNT && s==PN_OK;i++)s=draw_tap_zone_card(font,f,ui,i);
    if(s==PN_OK && *u->message)s=note(u,u->message,1178);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}

/* ---------------- Tab 3: 摘录自翻 (KEYS_TAB_HIGHLIGHT) ---------------- */
#define HL_LP_TITLE_Y 246
#define HL_LP_Y 260
#define HL_LP_H 86
#define HL_AUTO_TITLE_Y 392
#define HL_AUTO_Y 406
#define HL_AUTO_H 88
#define HL_SHAKE_TITLE_Y 540
#define HL_SHAKE_Y 554
#define HL_SENS_TITLE_Y 696
#define HL_SENS_Y 710
#define HL_SENS_H 86
#define HL_CALLOUT_Y 828
#define HL_CALLOUT_H 122

static pn_status_t draw_auto_turn_box(pn_font_t *font,pn_frame_t *f,const pn_gesture_prefs_t *g){
    int ry=HL_AUTO_Y,orig=font->pixels;
    pn_frame_rect(f,28,ry-2,628,HL_AUTO_H+6,PN_UI_PAPER);
    pn_w_round_fill(f,34,ry+2,616,HL_AUTO_H,16,PN_UI_SELECT);
    pn_w_round_fill(f,32,ry,620,HL_AUTO_H,16,PN_UI_PAPER);
    pn_w_round_stroke(f,32,ry,620,HL_AUTO_H,16,1.5f,9);
    pn_w_round_fill(f,44,ry+12,112,64,12,PN_UI_SURFACE);pn_w_round_stroke(f,44,ry+12,112,64,12,1.0f,11);
    pn_w_round_fill(f,528,ry+12,112,64,12,PN_UI_SURFACE);pn_w_round_stroke(f,528,ry+12,112,64,12,1.0f,11);
    pn_w_icon(f,PN_ICON_MINUS,87,ry+31,26,g->auto_turn_sec>PN_AUTO_TURN_MIN_SEC?PN_UI_INK:PN_UI_DISABLED);
    pn_w_icon(f,PN_ICON_PLUS,571,ry+31,26,g->auto_turn_sec<PN_AUTO_TURN_MAX_SEC?PN_UI_INK:PN_UI_DISABLED);
    char tv[32];snprintf(tv,sizeof tv,"每 %u 秒翻页",(unsigned)g->auto_turn_sec);
    pn_status_t s=pn_font_size(font,28);
    if(s==PN_OK)s=pn_w_text_ex(font,f,tv,168,ry+55,348,PN_ALIGN_CENTER,PN_UI_INK,true);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static pn_status_t draw_keys_tab_highlight(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    const pn_gesture_prefs_t *g=&ui->gestures;
    bool shake_on=g->shake_turn!=0u;
    pn_status_t s=draw_keys_header(font,f,KEYS_TAB_HIGHLIGHT);
    int orig=font->pixels;
    if(s==PN_OK)s=pn_w_group(font,f,"高亮摘录与正文长按",HL_LP_TITLE_Y);
    if(s==PN_OK)s=pn_w_segments(font,f,lp_disp_names,lp_disp_notes,PN_LP_COUNT,lp_disp_index(g->long_press_mode),HL_LP_Y,HL_LP_H);
    if(s==PN_OK)s=pn_w_group(font,f,"自动翻页默认间隔",HL_AUTO_TITLE_Y);
    if(s==PN_OK)s=draw_auto_turn_box(font,f,g);
    if(s==PN_OK)s=pn_w_group(font,f,"体感翻页（实验功能）",HL_SHAKE_TITLE_Y);
    pn_w_card(f,HL_SHAKE_Y,1);
    if(s==PN_OK)s=pn_w_card_row(font,f,"晃动翻页",shake_on?"阅读时轻晃或轻甩手腕翻下一页":"默认关闭 · 开启后仅阅读正文时启用传感器",NULL,-1,shake_on?PN_ROW_ON:PN_ROW_OFF,HL_SHAKE_Y,true);
    if(s==PN_OK){
        pn_w_round_fill(f,PN_UI_MARGIN,HL_SENS_TITLE_Y-19,4,20,2,shake_on?PN_UI_INK:10);
        s=pn_font_size(font,23);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"体感灵敏度",PN_UI_MARGIN+14,HL_SENS_TITLE_Y,600,PN_ALIGN_LEFT,shake_on?PN_UI_MUTED:8u,true);
    }
    if(s==PN_OK)s=pn_w_segments_ex(font,f,shake_sens_names,shake_sens_notes,PN_SHAKE_SENS_COUNT,(int)(g->shake_sensitivity<PN_SHAKE_SENS_COUNT?g->shake_sensitivity:PN_SHAKE_SENS_MED),HL_SENS_Y,HL_SENS_H,!shake_on);
    if(s==PN_OK){
        const char *tip=*u->message?u->message:
            (shake_on?"长按拖选可摘录或查词；自动翻页可轻点暂停；乘车易误翻时可调低灵敏度。"
                     :"长按拖选可摘录或查词；自动翻页可轻点暂停；开启「晃动翻页」后以上灵敏度生效。");
        s=pn_w_callout(font,f,tip,HL_CALLOUT_Y,HL_CALLOUT_H,3u);
    }
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}

static pn_status_t draw_keys(pn_settings_ui_t *ui,su_t *u){
    switch(u->keys_tab){
        case KEYS_TAB_GESTURES:  return draw_keys_tab_gestures(ui,u);
        case KEYS_TAB_TAP_ZONES: return draw_keys_tab_tap_zones(ui,u);
        case KEYS_TAB_HIGHLIGHT: return draw_keys_tab_highlight(ui,u);
        default:                 return draw_keys_tab_keys(ui,u);
    }
}

static int visual_settings_hit(const su_t *u,const pn_settings_ui_t *ui,int x,int y){
    if(u->screen==SCREEN_STATUS_BAR){
        int act=pn_status_bar_ui_hit(&ui->status_bar,u->sbar_pick_slot,PN_SBAR_SCOPE_GLOBAL,x,y);
        return act>=0 && act<=PN_SBAR_UI_LAST?sbar_commands[act]:-1;
    }
    if(u->screen!=SCREEN_KEYS)return -1;
    if(u->keys_tab==KEYS_TAB_GESTURES && u->gesture_pick_slot>=0){
        return hit_picker_modal(PN_GACT_COUNT,x,y,PN_SETUI_GACT_PICK,PN_SETUI_GMODAL_CLOSE);
    }
    int tab=pn_w_tabs_hit(KEYS_TAB_COUNT,PN_W_TABS_Y,PN_W_TABS_H,x,y);
    if(tab>=0)return PN_SETUI_KEYS_TAB+tab;
    if(u->keys_tab==KEYS_TAB_KEYS){
        int c=pn_w_segments_hit(PN_KEY_MAP_COUNT,KT_KEY_MAP_Y,KT_KEY_MAP_H,x,y);if(c>=0)return PN_SETUI_KEY_MAP+c;
        c=pn_w_segments_hit(5,KT_KEY2_SHORT_Y,KT_KEY2_SHORT_H,x,y);if(c>=0)return PN_SETUI_KEY2_SHORT+c;
        c=pn_w_segments_hit(PN_KEY2_LONG_COUNT,KT_KEY2_LONG_Y,KT_KEY2_LONG_H,x,y);if(c>=0)return PN_SETUI_KEY2_LONG+c;
        return -1;
    }
    if(u->keys_tab==KEYS_TAB_GESTURES){
        int sc=pn_w_segments_hit(PN_SWIPE_TURN_COUNT,GS_SWIPE_Y,GS_SWIPE_H,x,y);
        if(sc>=0)return PN_SETUI_SWIPE_TURN+sc;
        for(int slot=0;slot<(int)PN_GSLOT_COUNT;slot++){
            int rx,ry,rw,rh;gesture_pill_rect(slot,&rx,&ry,&rw,&rh);
            if(x>=rx-6 && x<rx+rw+6 && y>=ry-6 && y<ry+rh+6)return PN_SETUI_GSLOT+slot;
        }
        return -1;
    }
    if(u->keys_tab==KEYS_TAB_TAP_ZONES){
        for(unsigned i=0;i<PN_TAP_ZONE_COUNT;i++){
            int cx,cy,cw,ch;tap_zone_card_rect(i,&cx,&cy,&cw,&ch);
            if(x>=cx && x<cx+cw && y>=cy && y<cy+ch)return PN_SETUI_TAP_ZONE_PICK+(int)i;
        }
        return -1;
    }
    if(u->keys_tab==KEYS_TAB_HIGHLIGHT){
        int c=pn_w_segments_hit(PN_LP_COUNT,HL_LP_Y,HL_LP_H,x,y);if(c>=0)return PN_SETUI_LP_MODE+(int)lp_mode_order[c];
        if(y>=HL_AUTO_Y && y<HL_AUTO_Y+HL_AUTO_H){if(x>=40 && x<176)return PN_SETUI_AUTO_TURN_DEC;if(x>=508 && x<644)return PN_SETUI_AUTO_TURN_INC;}
        if(y>=HL_SHAKE_Y && y<HL_SHAKE_Y+ROW_H && x>=32 && x<652)return PN_SETUI_SHAKE_TOGGLE;
        c=pn_w_segments_hit(PN_SHAKE_SENS_COUNT,HL_SENS_Y,HL_SENS_H,x,y);if(c>=0)return PN_SETUI_SHAKE_SENS+c;
        return -1;
    }
    return -1;
}
