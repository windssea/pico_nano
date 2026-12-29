/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：设置（一级页）与“按键与手势”“刷新与屏幕”“存储与关于”三个子页；开关与刷新策略立即保存，保存走内部状态介质WRITE租约。
 * English: Settings (a root tab) with the "keys and gestures", "refresh and screen" and "storage and about" sub-pages; switches and the refresh policy save at once through a WRITE lease on the internal state media.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_cancel.h"
#include "pn_chapter_art.h"
#include "pn_brand.h"
#include "pn_settings_ui.h"
#include "pn_appearance_nav.h"
#include "pn_style_fonts.h"
#include "pn_typeset_panel.h"
#include "pn_reading_rails.h"
#include "pn_viewport.h"
#include "pn_layout_picker.h"
#include "pn_status_bar_ui.h"
#include "pn_widgets.h"
#include "pn_keyboard.h"
#include "pn_network_store.h"
#include "pn_shelf_view.h"
#include "pn_profile.h"
#include "pn_builtin_art.h"
#include "pn_wallpaper.h"
#include "pn_background_gallery.h"
#include "pn_paper.h"
#include "pn_highlights.h"
#include "pn_layout.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
/// 低两位选扫描，位 2..3 选次翻补白比例，位 4 选当页补白开关，沿用旧版 DREF 格式。
/// Keep DREF layout: bits 0..1 scan, bits 2..3 next-turn push ratio, bit 4 same-page push toggle.
static atomic_uchar refresh_options;
static inline unsigned pack_refresh_options(unsigned scan,unsigned push,bool same_page){
    return (scan&3u)|((push&3u)<<2)|(same_page?16u:0u);
}
unsigned pn_settings_scan_enabled(void){return atomic_load(&refresh_options)&3u;}
unsigned pn_settings_white_push(void){return (atomic_load(&refresh_options)>>2)&3u;}
bool pn_settings_same_page_push(void){return (atomic_load(&refresh_options)&16u)!=0u;}
/// 主题与刷新选项使用独立的双槽记录。/ Keep theme and refresh options in separate two-slot journals.
static pn_status_t option_record(pn_media_t *state,const char *dir,bool save,unsigned value,bool theme){
    if(!state || !dir)return PN_UNSUPPORTED;
    const char *name=theme?"theme":"drefresh";
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];
    int na=snprintf(a,sizeof a,"%s/%s.a",dir,name),nb=snprintf(b,sizeof b,"%s/%s.b",dir,name);
    if(na<0 || nb<0 || (size_t)na>=sizeof a || (size_t)nb>=sizeof b)return PN_LIMIT;
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(state,save?PN_MEDIA_WRITE:PN_MEDIA_READ,&lease);
    if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;
    s=pn_journal_files_init(&files,state,&lease,a,b,&io);
    if(s==PN_OK){
        uint8_t data[]={0,0,0,0,1,(uint8_t)value};
        memcpy(data,theme?"PNTH":"DREF",4);
        if(save)s=pn_journal_save(&io,data,sizeof data);
        else{
            pn_record_t rec;s=pn_journal_load(&io,&rec);
            if(s==PN_EMPTY){s=PN_OK;value=0;}
            else if(s==PN_OK){
                if(rec.size!=sizeof data || memcmp(rec.payload,data,5))s=PN_CORRUPT;
                else value=rec.payload[5];
            }
        }
    }
    (void)pn_media_release(state,&lease);
    if(theme){
        if(s==PN_OK && value>=PN_THEME_COUNT)s=PN_CORRUPT;
        if(s==PN_OK)pn_w_set_theme((pn_theme_t)value);
        return s;
    }
    if(s==PN_OK && ((value&3u)>2u || ((value>>2)&3u)>2u || (value&~0x1Fu)!=0u))s=PN_CORRUPT;
    // 旧诊断档 2 回退到扫描，保留补白偏好与当页补白开关，读取不写盘。
    // Map retired diagnostic mode 2 to scan while preserving push ratio and same-page toggle without writing on read.
    if(s==PN_OK && (value&3u)==2u)value=(value&~3u)|1u;
    if(s==PN_OK)atomic_store(&refresh_options,(unsigned char)value);
    return s;
}
static pn_status_t refresh_record(pn_media_t *state,const char *dir,bool save,unsigned value){
    return option_record(state,dir,save,value,false);
}
#define W pn_ui_width()
#define H pn_ui_height()
enum {SCREEN_MAIN=0,SCREEN_KEYS,SCREEN_REFRESH,SCREEN_ABOUT,SCREEN_APPEARANCE,SCREEN_LOCK,SCREEN_WIFI,SCREEN_WIFI_EDIT,SCREEN_WIFI_SCAN,SCREEN_GLOBAL_STYLE,SCREEN_GLOBAL_MARGINS,SCREEN_GLOBAL_BG,SCREEN_GLOBAL_CHAPTER,SCREEN_GLOBAL_GUIDE,SCREEN_GLOBAL_PREVIEW,SCREEN_GLOBAL_QUOTE,SCREEN_QUICK,SCREEN_HOME_MOTTO,SCREEN_HOME_MOTTO_EDIT,SCREEN_HOME_MOTTO_EXCERPTS,SCREEN_HOME_BANNER,SCREEN_STATUS_BAR,SCREEN_BLE_SCAN,SCREEN_BLE_LEARN,SCREEN_LAB};
typedef struct {pn_pool_t *pool;pn_media_t *state;char dir[PN_JOURNAL_PATH_MAX];pn_font_t font;uint8_t *pixels;pn_frame_t canvas;char message[96];char lan[40];int screen;pn_settings_about_t about;pn_settings_time_t time;
    pn_settings_update_t update; ///< 控制层升级快照 / Controller update snapshot
    pn_font_t *return_font; ///< 单owner移交的空槽，close归还或正常释放 / Empty slot transferred by the single owner, returned on close or normally released
    pn_appearance_category_t appearance; ///< 当前横屏外观分类 / Active landscape appearance category
    uint8_t keys_tab; ///< 「翻页与按键」当前页签（0..3）/ Active tab in "Page Turn & Keys" (0..3)
    uint8_t about_tab; ///< 「时间、更新与关于」当前页签（0时间与更新，1设备与存储）/ Active tab in "Time, Update & About" (0..1)
    bool index_known; ///< 索引偏好可读才允许修改 / Permit changes only when the index preference is readable
    bool vertical_known; ///< 翻页方向偏好可读才允许修改 / Permit changes only when the turn-direction preference is readable
    bool auto_lock_known; ///< 自动锁屏偏好可读才允许修改 / Permit changes only when the auto-lock preference is readable
    bool status_bar_known; ///< 状态栏偏好可读才允许修改 / Permit changes only when status-bar prefs are readable
    bool gestures_known; ///< 手势与交互偏好可读才允许修改 / Permit changes only when gesture prefs are readable
    uint8_t sbar_step_mult; ///< 本次状态栏编辑的间距倍率 / Edge step multiplier for this editing session
    int sbar_pick_slot; ///< 状态栏正在编辑的插槽 0..4，-1表示无弹窗 / Active status-bar slot modal (0..4) or -1
    int gesture_pick_slot; ///< 屏幕手势正在编辑的方位 0..8，-1表示无弹窗 / Active gesture slot modal (0..8) or -1
    unsigned lab_page; ///< 自底图起完成的翻页数 / Turns since seeding
    unsigned lab_mode,lab_stage; ///< 模式与试验阶段 / Pattern and experiment phase
    unsigned lab_rotation,lab_group; ///< 栏位轮换与实验组 / Column rotation and group
    int status_bar_return_screen; ///< 状态栏页返回目标（SCREEN_REFRESH 或 SCREEN_GLOBAL_STYLE）/ Return screen for Status Bar sub-page
    int global_preview_return_screen; ///< 全局全屏预览返回目标 / Return screen for global full-screen preview
    bool snapshot_dirty; ///< 外部快照更新后先完整重画 / Repaint completely after external snapshot changes
    pn_w_status_snapshot_t status; ///< 最近成功画布的实时状态带 / Live status band of the last successful canvas
    pn_keyboard_t kb; ///< WiFi与主页文案共用输入键盘 / Shared on-screen keyboard for WiFi and Home motto
    pn_network_scan_t nearby;
    bool scanning;
    char ssid[PN_NETWORK_SSID_MAX+1]; ///< 编辑中的网络名 / Network name being edited
    char password[PN_NETWORK_PASSWORD_MAX+1]; ///< 编辑中的密码，离开即清零 / Password being edited, wiped on leaving
    pn_network_names_t networks; ///< 只缓存名称 / Cache only profile names
    char edited_network[PN_NETWORK_SSID_MAX+1]; ///< 空为添加，否则替换进入编辑时的网络 / Empty for adding, otherwise the profile originally edited
    bool password_step,reveal,forget_armed; ///< 第二步/明文显示/忘记待确认 / Second step, plain display, forget awaiting confirmation
    bool testing,test_failed; ///< 连接测试中/上次测试失败可仍然保存 / Connection test running; last test failed and saving anyway is offered
    pn_style_font_picker_t style_font_picker; ///< 已安装字体选择器 / Installed font picker
    pn_font_asset_t sample_body,sample_fallback; ///< 全局正文主字体 / Selected global body face
    pn_style_fonts_t sample_faces; ///< 全屏样页临时借用的标题和引号字体 / Temporary title and quote faces for the full-page sample
    uint8_t chapter_gallery_page; ///< 标题图选的当前页 / Current page of chapter designs
    bool chapter_gallery; ///< 章节样式图览 / Chapter design gallery
    bool style_font_picking; ///< 显示全局排版字体选择页 / Showing the global typesetting font picker
    pn_background_gallery_t paper_gallery; ///< 设置页可见的阅读背景图库 / Reading background gallery visible in Settings
    pn_paper_t sample_paper; ///< 全屏预览期间借用的已解码底图 / Decoded underlay borrowed by the full-page preview
    pn_layout_picker_t profiles; ///< 命名排版方案 / Named layouts
    pn_style_t global_style; ///< 全局默认排版配置 / Global default typesetting configuration
    bool global_style_known; ///< 全局排版存储可读 / Global style storage readable
    uint8_t global_style_tab; ///< 全局排版当前分页（0基础排版，1样式与显示）/ Active global typesetting tab (0 basic, 1 style & display)
    uint8_t margin_step_mult; ///< 全局边距步进倍率（0/1=×1即2px，5=×5即10px，10=×10即20px）/ Global margin step multiplier (1=2px, 5=10px, 10=20px)
    unsigned quick_slot; ///< 当前快捷位置 / Active shortcut slot
    char motto_draft[PN_HOME_HEADER_MAX]; ///< 编辑中的主页左上角文案 / Draft custom Home top-left text
    pn_media_t *wallpaper_media; ///< 可选壁纸介质，不持长期租约 / Optional wallpaper media without long-lived leases
    char wallpaper_dir[PN_JOURNAL_PATH_MAX]; ///< 壁纸目录路径 / Wallpaper directory path
    char banner_dir[PN_JOURNAL_PATH_MAX]; ///< 独立首页横幅目录路径 / Dedicated Home banner directory path
    char banner_names[5][PN_HOME_BANNER_MAX]; ///< 当前页最多5张可选背景文件名 / Up to 5 banner image basenames on current page
    size_t banner_count; ///< 当前页图片数 / Banner image count on current page
    bool banner_more,banner_has_prev; ///< 是否有下一页/上一页 / Whether next/previous banner pages exist
    uint8_t *banner_preview_px; ///< 正在阅读上方背景页的实时预览缓冲（684×146 / 1216×72）/ Live banner preview buffer for Home banner picker
    pn_frame_t banner_preview; ///< 预览画布视图 / Preview frame view
    char banner_preview_name[PN_HOME_BANNER_MAX]; ///< 当前预览缓冲对应的文件名 / Filename currently loaded in preview buffer
    pn_highlight_t *motto_excerpts; ///< 按需加载的摘录候选数组（离开子页即释放）/ On-demand excerpt candidates for top-left motto
    size_t motto_excerpt_count; ///< 摘录候选条数 / Number of loaded excerpt candidates
    unsigned motto_excerpt_page; ///< 摘录文案列表当前页 / Current page of excerpt motto picker
    pn_settings_frame_cache_t frame_cache; ///< 可选主屏整页帧缓存适配器 / Optional Settings-root frame cache adapter
    uint8_t net_tab; ///< 「网络与蓝牙」当前页签（0 WiFi 网络，1 蓝牙翻页器）/ Active tab in Network & Bluetooth (0 WiFi, 1 BLE)
    pn_bt_view_model_t ble; ///< 冻结的蓝牙翻页器视图快照（只读绘制）/ Frozen BLE page-turner view model (paint-only)
    uint8_t ble_selected_slot; ///< 蓝牙已配对列表当前选中槽位（0..3 或 0xFF）/ Selected paired BLE slot (0..3 or 0xFF)
    uint8_t ble_scan_filter; ///< 扫描过滤（0 翻页器优先，1 所有设备）/ Scan filter (0 turners first, 1 all devices)
    uint8_t ble_scan_page; ///< 扫描结果分页索引 / Scan result page index
    bool ble_forget_modal; ///< 忘记已配对设备二次确认弹窗 / Confirm modal for forgetting paired BLE peer
    bool ble_default_modal; ///< 恢复默认解码二次确认弹窗 / Confirm modal for restoring default BLE decoding
    bool ble_discard_modal; ///< 放弃未保存学习草稿确认弹窗 / Confirm modal for discarding unsaved BLE learning draft
    pn_settings_ble_req_t ble_req; ///< 最近一次蓝牙控制请求附带参数 / Payload attached to the latest BLE control request
    bool landscape_known; ///< 横屏偏好日志可读才允许保存 / Landscape prefs journal readable
    bool orient_modal; ///< 切换屏幕方向二次确认弹窗 / Confirmation modal for switching screen orientation
    pn_orientation_t orient_pending; ///< 弹窗待确认的目标方向 / Target orientation awaiting confirmation
} su_t;
static const uint8_t bits[]={PN_INPUT_LEFT_HAND,PN_INPUT_NO_SWIPE,PN_INPUT_NO_EDGE_TAP,PN_INPUT_NO_KEYS};
/* 刷新策略：标志位4–5，0均衡、1清晰、2省电。/ Refresh policy in flag bits 4–5: 0 balanced, 1 crisp, 2 saver. */
static unsigned level_of(uint8_t flags){unsigned level=(flags&PN_INPUT_REFRESH_MASK)>>4;return level>2?0u:level;}
static const char *const level_names[3]={"均衡","清晰","省电"};
static const char *const style_names[PN_SHELF_STYLE_COUNT]={"默认","极简","拟物书架","书脊","纸页"};
static const uint16_t auto_lock_presets[5]={1u,5u,10u,30u,PN_AUTO_LOCK_NEVER};
unsigned pn_settings_refresh_pages(uint8_t flags){static const unsigned pages[3]={14,6,24};return pages[level_of(flags)];}
uint64_t pn_settings_auto_lock_ms(uint16_t minutes){
    if(minutes==PN_AUTO_LOCK_NEVER)return 0u;
    if(minutes>PN_AUTO_LOCK_MAX_MIN)minutes=PN_AUTO_LOCK_DEFAULT_MIN;
    return (uint64_t)minutes*60u*1000u;
}
/* 版式：V2 扁平化 2 层设置一级页（3 组 · 8 行）与各统一页签二级页。
 * Layout: V2 flattened 2-layer Settings root (3 groups, 8 rows) and unified tabbed sub-pages. */
#define ROW_H PN_W_CARD_ROW_H
#define MAIN_ROW_H 92
#define READ_GROUP_Y 174
#define READ_CARD_Y 188
#define LOOK_GROUP_Y 506
#define LOOK_CARD_Y 520
#define SYS_GROUP_Y 838
#define SYS_CARD_Y 852
#define TAB_Y 1104
#define TAB_H 112
/* 屏幕刷新与方向页坐标。/ Screen Refresh & Orientation page coordinates. */
#define FULL_X 456
#define FULL_Y 144
#define FULL_W (PN_UI_WIDTH-PN_UI_MARGIN-FULL_X)
#define FULL_H 52
#define LEVEL_Y 208
#define LEVEL_H 84
#define TURN_Y 346
#define TURN_H 76
#define SAME_PUSH_GROUP_Y 458
#define SAME_PUSH_Y 470
#define SAME_PUSH_H 64
#define SAME_PUSH_NOTE_Y 560
#define PUSH_GROUP_Y 612
#define PUSH_Y 624
#define PUSH_H 68
#define EFFECT_Y 746
#define EFFECT_H 68
#define ORIENT_GROUP_Y 856
#define ORIENT_SEG_Y 870
#define ORIENT_SEG_H 68
/* 横屏设置一级页与屏幕刷新与方向页双栏坐标。/ Landscape Settings root and Screen Refresh & Orientation two-column coordinates. */
#define LM_LEFT_X 32
#define LM_RIGHT_X 620
#define LM_COL_W 564
#define LM_ROW_H 80
#define LM_TOP_GROUP_Y 116
#define LM_TOP_CARD_Y 130
#define LM_BOT_GROUP_Y 410
#define LM_BOT_CARD_Y 426
#define LM_BOT_ROW_H 76
enum { LR_FULL_X=900, LR_FULL_Y=104, LR_FULL_W=284, LR_FULL_H=56, LR_SAME_SEG_W=260, LR_PUSH_SEG_W=572 };
static pn_w_form_row_t refresh_row(int i){
    return (pn_w_form_row_t){32,104+i*74,i==0?844:1152,56,216};
}
/* 锁屏与唤醒页坐标（Tab 0：自动锁屏 + 唤醒开关 + 统一引导条）。/ Lock & Wake page coordinates (Tab 0). */
#define LOCK_Y 266
#define LOCK_H 94
#define LOCK_WAKE_Y 422
#define LOCK_TIP_Y 666
#define LOCK_TIP_H 128
/* 时间、更新与关于页坐标（Tab 0 时间与更新，Tab 1 设备与存储）。/ Time, Update & About page coordinates. */
#define TU_TIME_CARD_Y 236
#define TU_TIME_CARD_H 264
#define TU_TIME_BTN_X 54
#define TU_TIME_BTN_Y 408
#define TU_TIME_BTN_W 576
#define TU_TIME_BTN_H 64
#define TU_UPD_CARD_Y 526
#define TU_UPD_CARD_H 530
#define TU_UPD_BTN_X 54
#define TU_UPD_BTN_Y 858
#define TU_UPD_BTN_W 576
#define TU_UPD_BTN_H 68
#define TU_UPD_CANCEL_Y 942
#define TU_UPD_CANCEL_H 64
#define ABOUT_Y 264
#define ABOUT_INFO_Y 696
#define ABOUT_INFO_H 120
static bool ota_locked(const su_t *u){return u->update.running || u->update.install || u->update.reboot;}
static const char *const key2_long_names[PN_KEY2_LONG_COUNT];
static const char *const tap_zone_names[PN_TAP_ZONE_COUNT];
static unsigned turn_style_of(uint8_t flags);
static void short_version_token(const char *src,char *out,size_t cap){
    if(!out || !cap)return;
    out[0]=0;if(!src || !*src)return;
    const char *p=src;
    while(*p==' ')p++;
    if(!strncmp(p,"版本",6)){p+=6;while(*p==' ')p++;}
    if(*p=='v' || *p=='V')p++;
    size_t n=0;
    while(*p && n+2<cap){
        unsigned char c=(unsigned char)*p;
        if((c>='0' && c<='9') || c=='.' || c=='-' || (c>='a' && c<='z') || (c>='A' && c<='Z')){
            if(n==0){out[n++]='v';}
            out[n++]=(char)c;p++;
        }else break;
    }
    out[n]=0;
}
#define WIFI_CARD_Y 266
#define WIFI_ADD_Y 592
#define WIFI_EDIT_Y 692
#define WIFI_FORGET_Y 792
#define WIFI_BTN_H 80
#define FIELD_Y 152
#define FIELD_H 96
#define EDIT_BTN_Y 588
#define FORCE_Y 500
#define KB_Y (pn_ui_height()-pn_keyboard_height()-(pn_ui_landscape()?12:24))
static pn_status_t show(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx);
static void ble_root_subtitle(const su_t *u,char *out,size_t cap);
static pn_status_t draw_ble_tab(su_t *u);
static pn_status_t note(su_t *u,const char *text,int baseline){
    int original=u->font.pixels;pn_status_t s=pn_font_size(&u->font,24);
    if(s==PN_OK)s=pn_w_text_lines_ex(&u->font,&u->canvas,text,PN_UI_MARGIN+8,baseline,W-2*PN_UI_MARGIN-16,3,34,PN_UI_MUTED,false);
    pn_status_t restored=pn_font_size(&u->font,original);return s==PN_OK?restored:s;
}
/* 卡片绘制和触控命中共用行高。/ Card painting and touch hit testing share the row height. */
static void draw_main_card(pn_frame_t *f,int y,int rows){
    if(!f || rows<=0)return;
    int h=rows*MAIN_ROW_H,w=PN_UI_WIDTH-2*PN_UI_MARGIN;
    if(pn_w_theme()!=PN_THEME_DEFAULT){
        pn_frame_rect(f,PN_UI_MARGIN,y,w,1,7);
        pn_frame_rect(f,PN_UI_MARGIN,y+h-1,w,1,7);
    }else pn_w_card_rect(f,PN_UI_MARGIN,y,w,h);
}
static pn_status_t draw_main_row(pn_font_t *font,pn_frame_t *f,const char *label,const char *subtitle,pn_icon_t icon,int y,bool last){
    int original=font->pixels,text_x=110,room=PN_UI_WIDTH-PN_UI_MARGIN-48-text_x;
    if(pn_w_theme()==PN_THEME_DEFAULT){
        pn_w_round_fill(f,50,y+24,44,44,13,PN_UI_SURFACE);
        pn_w_icon(f,icon,60,y+34,24,PN_UI_INK);
    }else{
        pn_w_settings_glyph(f,icon,38,y+18);
        if(!last)pn_frame_rect(f,32,y+MAIN_ROW_H-1,620,1,10);
    }
    pn_status_t s=pn_font_size(font,PN_W_ROOT_LABEL_PX);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,text_x,y+40,room,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK && subtitle && *subtitle){s=pn_font_size(font,PN_W_ROOT_NOTE_PX);if(s==PN_OK)s=pn_w_text_ex(font,f,subtitle,text_x,y+74,room,PN_ALIGN_LEFT,5,false);}
    pn_w_icon(f,PN_ICON_CHEVRON,PN_UI_WIDTH-PN_UI_MARGIN-18-24,y+34,24,6);
    if(!last && pn_w_theme()==PN_THEME_DEFAULT)pn_frame_rect(f,text_x,y+MAIN_ROW_H-1,PN_UI_WIDTH-PN_UI_MARGIN-24-text_x,1,PN_UI_SELECT);
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
static pn_status_t draw_inline_seg(pn_font_t *font,pn_frame_t *f,const char *const *labels,unsigned count,int selected,int x,int y,int w,int h);
static pn_status_t draw_orient_modal(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    int mw=pn_ui_landscape()?600:560,mh=268,mx=(f->width-mw)/2,my=(f->height-mh)/2;
    pn_w_round_fill(f,mx+4,my+6,mw-8,mh,20,PN_UI_SELECT);
    pn_w_round_fill(f,mx,my,mw,mh,20,PN_UI_PAPER);
    pn_w_round_stroke(f,mx,my,mw,mh,20,2.5f,PN_UI_INK);
    int orig=font->pixels;
    pn_status_t s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"切换屏幕方向",mx+28,my+54,mw-56,PN_ALIGN_CENTER,PN_UI_INK,true);
    pn_frame_rect(f,mx+28,my+72,mw-56,1,PN_UI_SELECT);
    char body[160];
    const char *orient_label=u->orient_pending==PN_ORIENT_LANDSCAPE_R?"横屏·右手":u->orient_pending==PN_ORIENT_LANDSCAPE_L?"横屏·左手":"竖屏";
    snprintf(body,sizeof body,"将切换到「%s」。切换屏幕方向将自动重启设备以应用新布局。",orient_label);
    if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_lines_centered_ex(font,f,body,mx+28,my+116,mw-56,2u,34,PN_UI_MUTED,false,NULL);}
    int bw=(mw-72)/2,by=my+mh-84;
    if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_button(font,f,"取消",mx+28,by,bw,60,0u);}
    if(s==PN_OK)s=pn_w_button(font,f,"确认并重启",mx+44+bw,by,bw,60,PN_W_SELECTED);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static int hit_orient_modal(const su_t *u,int x,int y){
    int mw=pn_ui_landscape()?600:560,mh=268,mx=(W-mw)/2,my=(H-mh)/2;
    int bw=(mw-72)/2,by=my+mh-84;
    if(y>=by && y<by+60){
        if(x>=mx+28 && x<mx+28+bw)return PN_SETUI_ORIENT_CANCEL;
        if(x>=mx+44+bw && x<mx+44+bw+bw)return PN_SETUI_ORIENT_CONFIRM;
    }
    (void)u;
    return -1;
}
static pn_status_t draw_main_landscape_row(pn_font_t *font,pn_frame_t *f,const char *label,const char *subtitle,pn_icon_t icon,int x,int y,int w,int rh,bool last){
    return pn_w_card_row_rect(font,f,label,subtitle,NULL,(int)icon,PN_ROW_CHEVRON,x,y,w,rh,last);
}
static pn_status_t draw_main_landscape(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_header(font,f,"","设置",NULL);
    // 左上分组：阅读（3行）/ Top-left group: Reading (3 rows)
    pn_w_round_fill(f,LM_LEFT_X,LM_TOP_GROUP_Y-18,4,18,2,PN_UI_INK);
    if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"阅读",LM_LEFT_X+12,LM_TOP_GROUP_Y,200,PN_ALIGN_LEFT,PN_UI_MUTED,true);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
    pn_w_card_rect(f,LM_LEFT_X,LM_TOP_CARD_Y,LM_COL_W,3*LM_ROW_H);
    char gstyle[96];
    snprintf(gstyle,sizeof gstyle,"%s · %s · 字号 %u · 行距 %u%%",
        u->global_style.vertical?"竖排":"横排",
        ui->landscape.columns==PN_LAND_COL_DUAL?"双栏":"单栏",
        (unsigned)u->global_style.pixels,(unsigned)u->global_style.line_percent);
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"全局排版",gstyle,PN_ICON_TYPESET,LM_LEFT_X,LM_TOP_CARD_Y,LM_COL_W,LM_ROW_H,false);
    char keys_sub[96];
    const char *k2l=ui->gestures.key2_long_action<PN_KEY2_LONG_COUNT?key2_long_names[ui->gestures.key2_long_action]:"锁屏";
    const char *tz=ui->gestures.tap_zone<PN_TAP_ZONE_COUNT?tap_zone_names[ui->gestures.tap_zone]:"左右两分";
    snprintf(keys_sub,sizeof keys_sub,"三键(长按%s) · 手势 · %s",k2l,tz);
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"翻页与按键",keys_sub,PN_ICON_SETTINGS,LM_LEFT_X,LM_TOP_CARD_Y+LM_ROW_H,LM_COL_W,LM_ROW_H,false);
    char sbar_sub[80];
    snprintf(sbar_sub,sizeof sbar_sub,"%s",!ui->status_bar.enabled?"经典双栏":ui->status_bar.position==PN_SBAR_POS_OFF?"已关闭阅读状态栏":"自定义阅读状态栏");
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"阅读状态栏",sbar_sub,PN_ICON_LIST,LM_LEFT_X,LM_TOP_CARD_Y+2*LM_ROW_H,LM_COL_W,LM_ROW_H,true);

    // 左下分组：设备与系统（2行）/ Bottom-left group: Device & System (2 rows)
    pn_w_round_fill(f,LM_LEFT_X,LM_BOT_GROUP_Y-18,4,18,2,PN_UI_INK);
    if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"设备与系统",LM_LEFT_X+12,LM_BOT_GROUP_Y,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
    pn_w_card_rect(f,LM_LEFT_X,LM_BOT_CARD_Y,LM_COL_W,2*LM_BOT_ROW_H);
    char wifi[88];ble_root_subtitle(u,wifi,sizeof wifi);
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"网络与蓝牙",wifi,PN_ICON_WIFI,LM_LEFT_X,LM_BOT_CARD_Y,LM_COL_W,LM_BOT_ROW_H,false);
    char ver[24],about_sub[88];short_version_token(u->about.version,ver,sizeof ver);
    if(*ver)snprintf(about_sub,sizeof about_sub,"%s · 校时 · 更新 · 设备与存储",ver);
    else snprintf(about_sub,sizeof about_sub,"联网校时 · 系统更新 · 设备与存储");
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"时间、更新与关于",about_sub,PN_ICON_INFO,LM_LEFT_X,LM_BOT_CARD_Y+LM_BOT_ROW_H,LM_COL_W,LM_BOT_ROW_H,true);

    // 右上分组：外观与屏幕（3行）/ Top-right group: Appearance & Screen (3 rows)
    pn_w_round_fill(f,LM_RIGHT_X,LM_TOP_GROUP_Y-18,4,18,2,PN_UI_INK);
    if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"外观与屏幕",LM_RIGHT_X+12,LM_TOP_GROUP_Y,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
    pn_w_card_rect(f,LM_RIGHT_X,LM_TOP_CARD_Y,LM_COL_W,3*LM_ROW_H);
    static const char *const ui_sz_names[3]={"标准字号","小字号","大字号"};
    char font_sub[80];
    snprintf(font_sub,sizeof font_sub,"系统/阅读字体 · %s · %s书架",
        ui_sz_names[ui->home.ui_size<3?ui->home.ui_size:0],
        style_names[ui->shelf.style<PN_SHELF_STYLE_COUNT?ui->shelf.style:0]);
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"字体与界面",font_sub,PN_ICON_FONT,LM_RIGHT_X,LM_TOP_CARD_Y,LM_COL_W,LM_ROW_H,false);
    char lock_sub[88];
    if(ui->auto_lock_minutes==PN_AUTO_LOCK_NEVER)snprintf(lock_sub,sizeof lock_sub,"壁纸遮罩 · 不自动锁屏");
    else snprintf(lock_sub,sizeof lock_sub,"壁纸遮罩 · %u 分钟锁屏",(unsigned)ui->auto_lock_minutes);
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"锁屏与唤醒",lock_sub,PN_ICON_LOCK,LM_RIGHT_X,LM_TOP_CARD_Y+LM_ROW_H,LM_COL_W,LM_ROW_H,false);
    static const char *const turn_short[4]={"直接翻页","高清翻页","极速翻页","水波纹翻页"};
    unsigned ts=turn_style_of(ui->flags);
    char ref_sub[96];
    snprintf(ref_sub,sizeof ref_sub,"%s(每 %u 页全刷) · %s",level_names[level_of(ui->flags)],pn_settings_refresh_pages(ui->flags),pn_settings_scan_enabled()==1?"扫描翻页":turn_short[ts<4u?ts:0u]);
    if(s==PN_OK)s=draw_main_landscape_row(font,f,"屏幕刷新与方向",ref_sub,PN_ICON_REFRESH,LM_RIGHT_X,LM_TOP_CARD_Y+2*LM_ROW_H,LM_COL_W,LM_ROW_H,true);

    // 右下直达卡：屏幕方向（竖屏 / 横屏·右手 / 横屏·左手）。/ Bottom-right quick card: Screen Orientation (Portrait / Landscape Right / Landscape Left).
    pn_w_round_fill(f,LM_RIGHT_X,LM_BOT_GROUP_Y-18,4,18,2,PN_UI_INK);
    if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"屏幕方向",LM_RIGHT_X+12,LM_BOT_GROUP_Y,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
    pn_w_card_rect(f,LM_RIGHT_X,LM_BOT_CARD_Y,LM_COL_W,2*LM_BOT_ROW_H);
    static const char *const orient_opts[3]={"竖屏","横屏·右手","横屏·左手"};
    int cur_orient=(int)pn_ui_orientation();
    if(s==PN_OK)s=draw_inline_seg(font,f,orient_opts,3u,cur_orient,LM_RIGHT_X+20,LM_BOT_CARD_Y+22,LM_COL_W-40,64);
    if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,f,*u->message?u->message:"切换方向将自动重启设备以应用新布局",LM_RIGHT_X+20,LM_BOT_CARD_Y+124,LM_COL_W-40,PN_ALIGN_CENTER,5,false);
        pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
    if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_navigation(font,f,PN_NAV_SETTINGS);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
    if(s==PN_OK && u->orient_modal)s=draw_orient_modal(u);
    return s;
}
static pn_status_t draw_main(pn_settings_ui_t *ui,su_t *u){
    if(pn_ui_landscape())return draw_main_landscape(ui,u);
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;pn_profile_span_t span;
    pn_profile_begin(&span,NULL,"ui.settings.status");pn_status_t s=pn_w_status(font,f);pn_profile_end(&span,s);
    pn_profile_begin(&span,NULL,"ui.settings.title");
    if(s==PN_OK)s=pn_w_root_title(font,f,"设置");
    pn_profile_end(&span,s);pn_profile_begin(&span,NULL,"ui.settings.card");
    /* 分组 1：阅读（全局排版 / 翻页与按键 / 阅读状态栏）。/ Group 1: Reading. */
    if(s==PN_OK)s=pn_w_group(font,f,"阅读",READ_GROUP_Y);
    draw_main_card(f,READ_CARD_Y,3);pn_profile_end(&span,s);pn_profile_begin(&span,NULL,"ui.settings.rows");
    char gstyle[96];
    snprintf(gstyle,sizeof gstyle,"%s · 字号 %u · 行距 %u%%%s",
        u->global_style.vertical?"竖排":"横排",
        (unsigned)u->global_style.pixels,
        (unsigned)u->global_style.line_percent,
        u->global_style.hide_bars?" · 无栏":" · 背景/阅读线");
    if(s==PN_OK)s=draw_main_row(font,f,"全局排版",gstyle,PN_ICON_TYPESET,READ_CARD_Y,false);
    char keys_sub[96];
    const char *k2l=ui->gestures.key2_long_action<PN_KEY2_LONG_COUNT?key2_long_names[ui->gestures.key2_long_action]:"锁屏";
    const char *tz=ui->gestures.tap_zone<PN_TAP_ZONE_COUNT?tap_zone_names[ui->gestures.tap_zone]:"左右两分";
    snprintf(keys_sub,sizeof keys_sub,"中键长按%s · %s · 手势与摘录",k2l,tz);
    if(s==PN_OK)s=draw_main_row(font,f,"翻页与按键",keys_sub,PN_ICON_SETTINGS,READ_CARD_Y+MAIN_ROW_H,false);
    char sbar_sub[80];
    if(!ui->status_bar.enabled){
        snprintf(sbar_sub,sizeof sbar_sub,"经典双栏 · 可调横排左右边距");
    }else if(ui->status_bar.position==PN_SBAR_POS_OFF){
        snprintf(sbar_sub,sizeof sbar_sub,"自定义 · 已关闭阅读状态栏");
    }else{
        static const char *const prog_s[3]={"全书进度条","本章进度条","无进度条"};
        const char *pos_lbl=ui->status_bar.position==PN_SBAR_POS_DUAL?"自定义双栏":ui->status_bar.position==PN_SBAR_POS_BOTTOM?"自定义底栏":"自定义顶栏";
        if(ui->status_bar.position==PN_SBAR_POS_DUAL && ui->status_bar.margin_px!=ui->status_bar.bottom_margin_px)
            snprintf(sbar_sub,sizeof sbar_sub,"双栏 · 上 %u px / 下 %u px",
                (unsigned)ui->status_bar.margin_px,(unsigned)ui->status_bar.bottom_margin_px);
        else snprintf(sbar_sub,sizeof sbar_sub,"%s · %s · 间距 %d px",
            pos_lbl,
            prog_s[ui->status_bar.progress_bar<3?ui->status_bar.progress_bar:0],
            pn_status_bar_edge_margin(&ui->status_bar,ui->status_bar.position==PN_SBAR_POS_BOTTOM));
    }
    if(s==PN_OK)s=draw_main_row(font,f,"阅读状态栏",sbar_sub,PN_ICON_LIST,READ_CARD_Y+2*MAIN_ROW_H,true);

    /* 分组 2：外观与屏幕（字体与界面 / 锁屏与唤醒 / 屏幕刷新与方向）。/ Group 2: Look & Screen. */
    if(s==PN_OK)s=pn_w_group(font,f,"外观与屏幕",LOOK_GROUP_Y);
    draw_main_card(f,LOOK_CARD_Y,3);
    static const char *const ui_sz_names[3]={"标准字号","小字号","大字号"};
    char font_sub[80];
    snprintf(font_sub,sizeof font_sub,"系统/阅读字体 · %s · %s书架",
        ui_sz_names[ui->home.ui_size<3?ui->home.ui_size:0],
        style_names[ui->shelf.style<PN_SHELF_STYLE_COUNT?ui->shelf.style:0]);
    if(s==PN_OK)s=draw_main_row(font,f,"字体与界面",font_sub,PN_ICON_FONT,LOOK_CARD_Y,false);
    char lock_lbl[24];
    if(ui->auto_lock_minutes==PN_AUTO_LOCK_NEVER)snprintf(lock_lbl,sizeof lock_lbl,"不自动锁屏");
    else snprintf(lock_lbl,sizeof lock_lbl,"%u 分钟锁屏",(unsigned)ui->auto_lock_minutes);
    const char *wake_lbl=(ui->gestures.double_tap_wake && ui->gestures.middle_hold_wake)?"双击/中键唤醒"
        :ui->gestures.double_tap_wake?"双击唤醒"
        :ui->gestures.middle_hold_wake?"长按中键唤醒":"电源键唤醒";
    char lock_sub[88];
    snprintf(lock_sub,sizeof lock_sub,"壁纸遮罩 · %s · %s",lock_lbl,wake_lbl);
    if(s==PN_OK)s=draw_main_row(font,f,"锁屏与唤醒",lock_sub,PN_ICON_LOCK,LOOK_CARD_Y+MAIN_ROW_H,false);
    static const char *const turn_short[4]={"直接翻页","高清翻页","极速翻页","水波纹翻页"};
    unsigned ts=turn_style_of(ui->flags);
    char ref_sub[96];
    snprintf(ref_sub,sizeof ref_sub,"%s(每 %u 页全刷) · %s · %s",
        level_names[level_of(ui->flags)],
        pn_settings_refresh_pages(ui->flags),
        pn_settings_scan_enabled()==1?"扫描翻页":turn_short[ts<4u?ts:0u],
        ui->gestures.root_ripple?"波纹切页":"直接切页");
    if(s==PN_OK)s=draw_main_row(font,f,"屏幕刷新与方向",ref_sub,PN_ICON_REFRESH,LOOK_CARD_Y+2*MAIN_ROW_H,true);

    /* 分组 3：设备与系统（网络与蓝牙 / 时间、更新与关于）。/ Group 3: Device & System. */
    if(s==PN_OK)s=pn_w_group(font,f,"设备与系统",SYS_GROUP_Y);
    draw_main_card(f,SYS_CARD_Y,2);
    char wifi[88];
    ble_root_subtitle(u,wifi,sizeof wifi);
    if(s==PN_OK)s=draw_main_row(font,f,"网络与蓝牙",wifi,PN_ICON_WIFI,SYS_CARD_Y,false);
    char ver[24],about_sub[88];
    short_version_token(u->about.version,ver,sizeof ver);
    if(*ver)snprintf(about_sub,sizeof about_sub,"%s · 联网校时 · 系统更新 · 存储",ver);
    else snprintf(about_sub,sizeof about_sub,"联网校时 · 系统更新 · 设备与存储");
    if(s==PN_OK)s=draw_main_row(font,f,"时间、更新与关于",about_sub,PN_ICON_INFO,SYS_CARD_Y+MAIN_ROW_H,true);

    // 正常时不显示内部说明，只在有问题时提示。/ No internal note when all is well; only problems are shown.
    const char *problem=*u->message?u->message:u->state?"":"内部存储不可用，设置不能保存";
    if(s==PN_OK && *problem)s=note(u,problem,SYS_CARD_Y+2*MAIN_ROW_H+42);
    pn_profile_end(&span,s);pn_profile_begin(&span,NULL,"ui.settings.nav");
    if(s==PN_OK){
        int original=font->pixels;s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_navigation(font,f,PN_NAV_SETTINGS);pn_status_t restored=pn_font_size(font,original);if(s==PN_OK)s=restored;}
    pn_profile_end(&span,s);
    return s;
}
/* 锁屏与唤醒（Tab 0：自动锁屏时间 + 锁屏唤醒方式 + 统一引导条；Tab 1 由 pn_wallpaper_ui 承接）。
 * Lock & Wake (Tab 0: auto-lock timeout + wake toggles + unified guidance callout; Tab 1 is served by pn_wallpaper_ui). */
static int auto_lock_slot_of(uint16_t minutes);
static pn_status_t draw_auto_lock(pn_settings_ui_t *ui,su_t *u);
static pn_status_t draw_lock_callout(pn_settings_ui_t *ui,su_t *u){
    char text[224];
    if(ui->auto_lock_minutes==PN_AUTO_LOCK_NEVER)
        snprintf(text,sizeof text,"已关闭自动锁屏，随时可按电源键手动锁屏。阅读中长按中键动作可在「翻页与按键 → 屏下三键」调整。");
    else
        snprintf(text,sizeof text,"无操作 %u 分钟后自动锁屏，按电源键随时唤醒。阅读中长按中键动作可在「翻页与按键 → 屏下三键」调整。",(unsigned)ui->auto_lock_minutes);
    return pn_w_callout(&u->font,&u->canvas,text,LOCK_TIP_Y,LOCK_TIP_H,3u);
}
static pn_status_t draw_lock(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    static const char *const tabs[2]={"锁屏与唤醒","壁纸与遮罩"};
    pn_status_t s=pn_w_settings_group(font,f,"锁屏与唤醒",tabs,2u,0u,0);
    if(pn_ui_landscape()){
        static const char *const times[]={"1 分钟","5 分钟","10 分钟","30 分钟","从不"};
        if(s==PN_OK)s=draw_inline_seg(font,f,times,5,auto_lock_slot_of(ui->auto_lock_minutes),292,182,892,62);
        if(s==PN_OK)s=pn_w_group_in(font,f,"自动锁屏时间",292,892,162);
        if(s==PN_OK)s=pn_w_group_in(font,f,"锁屏唤醒方式",292,892,310);
        pn_w_card_rect(f,292,330,892,2*ROW_H);
        if(s==PN_OK)s=pn_w_card_row_rect(font,f,"双击屏幕唤醒","双击屏幕解锁，开启后更耗电",NULL,-1,
            ui->gestures.double_tap_wake?PN_ROW_ON:PN_ROW_OFF,292,330,892,ROW_H,false);
        if(s==PN_OK)s=pn_w_card_row_rect(font,f,"长按中键唤醒","长按中键并松手解锁，开启后更耗电",NULL,-1,
            ui->gestures.middle_hold_wake?PN_ROW_ON:PN_ROW_OFF,292,330+ROW_H,892,ROW_H,true);
        int orig=font->pixels;
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,*u->message?u->message:"电源键可随时锁屏或唤醒。阅读时的中键长按动作可在「翻页与按键」中设置。",292,568,892,3,32,PN_UI_MUTED,false);
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    if(s==PN_OK)s=pn_w_group(font,f,"自动锁屏时间",LOCK_Y-14);
    if(s==PN_OK)s=draw_auto_lock(ui,u);
    if(s==PN_OK)s=pn_w_group(font,f,"锁屏唤醒方式",LOCK_WAKE_Y-14);
    pn_w_card(f,LOCK_WAKE_Y,2);
    if(s==PN_OK)s=pn_w_card_row(font,f,"双击屏幕唤醒","锁屏时双击屏幕解锁，开启后更耗电",NULL,-1,
        ui->gestures.double_tap_wake?PN_ROW_ON:PN_ROW_OFF,LOCK_WAKE_Y,false);
    if(s==PN_OK)s=pn_w_card_row(font,f,"长按中键唤醒","锁屏时长按中键并松手解锁，开启后更耗电",NULL,-1,
        ui->gestures.middle_hold_wake?PN_ROW_ON:PN_ROW_OFF,LOCK_WAKE_Y+ROW_H,true);
    if(s==PN_OK)s=draw_lock_callout(ui,u);
    if(s==PN_OK && *u->message)s=note(u,u->message,LOCK_TIP_Y+LOCK_TIP_H+42);
    return s;
}
static pn_status_t draw_levels(pn_settings_ui_t *ui,su_t *u){
    static const char *const labels[3]={"清晰","均衡","省电"},*const notes[3]={"每 6 页全刷","每 14 页全刷","每 24 页全刷"};
    static const int order[3]={1,0,2}; // 显示顺序：清晰、均衡、省电 / Display order: crisp, balanced, saver
    int chosen=0;for(int i=0;i<3;i++)if(order[i]==(int)level_of(ui->flags))chosen=i;
    return pn_w_segments(&u->font,&u->canvas,labels,notes,3,chosen,LEVEL_Y,LEVEL_H);
}
/// 四档翻页刷新方式：0直接（优化消残影）、1高清无闪（48相GL16）、2极速（DU二值）、3水波纹；段位顺序：直接/高清/水波纹/极速。
/// Four turn refresh modes: 0 direct (anti-ghost), 1 crisp (48-phase GL16), 2 fast (DU binary), 3 ripple; segment order: direct/crisp/ripple/fast.
static unsigned turn_style_of(uint8_t flags){return (unsigned)((flags&PN_INPUT_TURN_MASK)>>6);}
static const char *const push_labels[]={"推荐 87.5%","全白 100%","自适应"};
static const char *const same_push_labels[]={"关闭","开启"};
static int turn_segment_of(uint8_t flags){if(pn_settings_scan_enabled())return 4;unsigned s=turn_style_of(flags);return s==1u?1:s==3u?2:s==2u?3:0;}
/// 仅直接、水波纹、扫描允许切换「当页补白」；高清固定内置，极速不支持。
/// Only direct, ripple and scan allow toggling same-page white-push; crisp has it built-in and fast disables it.
static bool refresh_mode_allows_same_page(uint8_t flags){
    if(pn_settings_scan_enabled())return true;
    unsigned s=turn_style_of(flags);
    return s==0u || s==3u;
}
static bool refresh_mode_is_crisp(uint8_t flags){return !pn_settings_scan_enabled() && turn_style_of(flags)==1u;}
static int refresh_push_mode_class(uint8_t flags){return refresh_mode_allows_same_page(flags)?0:refresh_mode_is_crisp(flags)?1:2;}
/// 次翻补白比例仅在直接/水波纹/扫描且关闭当页补白时生效。
/// Next-turn white-push ratio applies only to direct/ripple/scan with same-page push off.
static bool refresh_next_push_active(uint8_t flags){return refresh_mode_allows_same_page(flags) && !pn_settings_same_page_push();}
static int same_page_selected_of(uint8_t flags){
    if(refresh_mode_allows_same_page(flags))return pn_settings_same_page_push()?1:0;
    return refresh_mode_is_crisp(flags)?1:0;
}
static const char *same_page_hint_of(uint8_t flags){
    if(refresh_mode_allows_same_page(flags))return "开启后每页立即补白，底色更净，但会增加翻页耗时";
    if(refresh_mode_is_crisp(flags))return "高清模式已自带当页补白，无需单独开启";
    return "极速模式以速度优先，不支持当页补白";
}
static const char *const turn_modes[]={"直接","高清","水波纹","极速","扫描"};
static pn_status_t draw_turns(pn_settings_ui_t *ui,su_t *u){
    return pn_w_segments(&u->font,&u->canvas,turn_modes,NULL,5,turn_segment_of(ui->flags),TURN_Y,TURN_H);
}
static int auto_lock_slot_of(uint16_t minutes){for(int i=0;i<5;i++)if(auto_lock_presets[i]==minutes)return i;return -1;}
static pn_status_t draw_auto_lock(pn_settings_ui_t *ui,su_t *u){
    static const char *const labels[5]={"1","5","10","30","从不"},*const notes[5]={"分钟","分钟","分钟","分钟","不锁屏"};
    return pn_w_segments(&u->font,&u->canvas,labels,notes,5,auto_lock_slot_of(ui->auto_lock_minutes),LOCK_Y,LOCK_H);
}
static pn_status_t draw_same_page_push_ctrl(pn_settings_ui_t *ui,su_t *u){
    bool disabled=!refresh_mode_allows_same_page(ui->flags);
    pn_status_t s=pn_w_segments_ex(&u->font,&u->canvas,same_push_labels,NULL,2,same_page_selected_of(ui->flags),SAME_PUSH_Y,SAME_PUSH_H,disabled);
    if(s==PN_OK){
        int orig=u->font.pixels;
        s=pn_font_size(&u->font,20);
        if(s==PN_OK)s=pn_w_text_ex(&u->font,&u->canvas,same_page_hint_of(ui->flags),PN_UI_MARGIN+4,SAME_PUSH_NOTE_Y,W-2*PN_UI_MARGIN-8,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        pn_status_t restored=pn_font_size(&u->font,orig);if(s==PN_OK)s=restored;
    }
    return s;
}
static pn_status_t draw_white_push_ctrl(pn_settings_ui_t *ui,su_t *u){
    return pn_w_segments_ex(&u->font,&u->canvas,push_labels,NULL,3,(int)pn_settings_white_push(),PUSH_Y,PUSH_H,!refresh_next_push_active(ui->flags));
}
static pn_status_t draw_white_push(pn_settings_ui_t *ui,su_t *u){
    pn_status_t s=pn_w_group(&u->font,&u->canvas,"正文补白比例（关闭当页补白时生效）",PUSH_GROUP_Y);
    return s==PN_OK?draw_white_push_ctrl(ui,u):s;
}
static pn_status_t draw_root_effect(pn_settings_ui_t *ui,su_t *u){
    static const char *const options[]={"直接","柔和水波纹"};
    pn_status_t s=pn_w_group(&u->font,&u->canvas,"主界面切换效果",EFFECT_Y-14);
    if(s==PN_OK)s=pn_w_segments(&u->font,&u->canvas,options,NULL,2,ui->gestures.root_ripple,EFFECT_Y,EFFECT_H);
    return s;
}
#include "pn_refresh_lab.inc"
static pn_status_t draw_refresh(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    static const char *const orient_opts[3]={"竖屏","横屏·右手","横屏·左手"};
    int cur_orient=(int)pn_ui_orientation();
    if(pn_ui_landscape()){
        pn_status_t s=pn_w_header(font,f,"< 设置","屏幕刷新与方向",NULL);
        static const char *const levels[]={"清晰 · 6 页","均衡 · 14 页","省电 · 24 页"};
        static const char *const effects[]={"直接","柔和水波纹"};
        static const int order[]={1,0,2};
        if(s==PN_OK)s=pn_w_form_choice(font,f,refresh_row(0),"自动清残影",levels,3,order[level_of(ui->flags)]);
        int orig=font->pixels;
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_button(font,f,"立即整屏刷新",LR_FULL_X,LR_FULL_Y,LR_FULL_W,LR_FULL_H,0);
        if(s==PN_OK)s=pn_w_form_choice(font,f,refresh_row(1),"阅读翻页刷新",turn_modes,5,turn_segment_of(ui->flags));
        pn_w_form_row_t r_same=refresh_row(2);
        bool same_dis=!refresh_mode_allows_same_page(ui->flags);
        pn_w_form_row_t same_ctrl={r_same.x,r_same.y,r_same.label_w+LR_SAME_SEG_W,r_same.h,r_same.label_w};
        if(s==PN_OK)s=pn_w_form_choice_ex(font,f,same_ctrl,"翻页当页补白",same_push_labels,2,same_page_selected_of(ui->flags),same_dis);
        if(s==PN_OK)s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,f,same_page_hint_of(ui->flags),same_ctrl.x+same_ctrl.w+20,r_same.y+r_same.h/2+8,r_same.w-same_ctrl.w-20,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        pn_w_form_row_t r_push=refresh_row(3);
        bool push_dis=!refresh_next_push_active(ui->flags);
        pn_w_form_row_t push_ctrl={r_push.x,r_push.y,r_push.label_w+LR_PUSH_SEG_W,r_push.h,r_push.label_w};
        if(s==PN_OK)s=pn_w_form_choice_ex(font,f,push_ctrl,"正文补白比例",push_labels,3,(int)pn_settings_white_push(),push_dis);
        if(s==PN_OK)s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"关闭当页补白时生效",push_ctrl.x+push_ctrl.w+20,r_push.y+r_push.h/2+8,r_push.w-push_ctrl.w-20,PN_ALIGN_LEFT,push_dis?PN_UI_DISABLED:PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_w_form_choice(font,f,refresh_row(4),"主界面切换",effects,2,ui->gestures.root_ripple);
        if(s==PN_OK)s=pn_w_form_choice(font,f,refresh_row(5),"屏幕方向",orient_opts,3,cur_orient);
        pn_frame_rect(f,32,556,1152,1,PN_UI_RULE);
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,*u->message?u->message:"确认切换方向后，设备会自动重启。",32,632,850,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=lab_entry(u);
        pn_status_t restored=pn_font_size(font,orig);if(s==PN_OK)s=restored;
        if(s==PN_OK && u->orient_modal)s=draw_orient_modal(u);
        return s;
    }
    pn_status_t s=pn_w_header(font,f,"< 设置","屏幕刷新与方向",NULL);
    if(s==PN_OK)s=pn_w_group(font,f,"自动清残影",FULL_Y+FULL_H/2+8);
    if(s==PN_OK){
        int original=font->pixels;s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_button(font,f,"立即整屏刷新",FULL_X,FULL_Y,FULL_W,FULL_H,0);
        pn_status_t restored=pn_font_size(font,original);if(s==PN_OK)s=restored;
    }
    if(s==PN_OK)s=draw_levels(ui,u);
    if(s==PN_OK)s=pn_w_group(font,f,"阅读翻页刷新方式",TURN_Y-14);
    if(s==PN_OK)s=draw_turns(ui,u);
    if(s==PN_OK)s=pn_w_group(font,f,"翻页当页补白",SAME_PUSH_GROUP_Y);
    if(s==PN_OK)s=draw_same_page_push_ctrl(ui,u);
    if(s==PN_OK)s=draw_white_push(ui,u);
    if(s==PN_OK)s=draw_root_effect(ui,u);
    if(s==PN_OK)s=pn_w_group(font,f,"屏幕方向（切换将自动重启）",ORIENT_GROUP_Y);
    if(s==PN_OK)s=pn_w_segments(font,f,orient_opts,NULL,3u,cur_orient,ORIENT_SEG_Y,ORIENT_SEG_H);
    if(s==PN_OK)s=lab_entry(u);
    if(s==PN_OK && *u->message)s=note(u,u->message,PN_LAB_AVAILABLE?1102:ORIENT_SEG_Y+ORIENT_SEG_H+42);
    if(s==PN_OK && u->orient_modal)s=draw_orient_modal(u);
    return s;
}
/* 时间、更新与关于（2 页签直达：Tab 0 时间与更新，Tab 1 设备与存储；OTA 激活期锁定页签与退出）。
 * Time, Update & About (2 direct tabs: Tab 0 Time & Update, Tab 1 Device & Storage; OTA locks tabs & back). */
static pn_status_t draw_about_time_update(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    int orig=font->pixels;
    bool locked=ota_locked(u);
    const char *time_msg=u->time.running
        ?(*u->time.message?u->time.message:"正在连接已保存的 WiFi 获取北京时间…")
        :(*u->time.message?u->time.message:(u->time.available?"使用已保存的家庭 WiFi 校准设备时钟。":"未保存家庭 WiFi，请先在「网络与蓝牙」设置后再校时。"));
    bool time_btn_on=!locked && (u->time.running || u->time.available);
    char ver_badge[36];short_version_token(u->about.version,ver_badge,sizeof ver_badge);
    char cur_lbl[48];snprintf(cur_lbl,sizeof cur_lbl,"当前 %s",*ver_badge?ver_badge:"PicoNano");
    const char *upd_title=*u->update.version?u->update.version:(u->update.running?"正在处理固件更新":"PicoNano 固件更新");
    const char *upd_msg=*u->update.message?u->update.message:(u->update.running?"正在连接 Gitee 检查或写入签名固件…":"连接已保存的家庭 WiFi，检查 Gitee 签名正式更新。");
    const char *primary_lbl=u->update.running?"正在处理…":u->update.reboot?"重启并完成升级":u->update.install?"安装这个版本":"检查更新";
    bool primary_on=!u->update.running && (u->update.available || u->update.install || u->update.reboot);
    const char *foot=locked?"更新流程进行中，需先点击「取消更新」才可切换或离开。":"对时期间可操作其他设置；更新前请先联网校时。";
    if(pn_ui_landscape()){
        pn_status_t s=pn_w_group_in(font,f,"日期与时间 · 北京时间 UTC+8",292,892,160);
        if(s==PN_OK)s=pn_font_size(font,30);
        if(s==PN_OK)s=pn_w_text_ex(font,f,*u->time.datetime?u->time.datetime:"时间尚未校准",292,212,584,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_button(font,f,u->time.running?"结束对时":"立即联网校时",900,174,284,62,time_btn_on?0:PN_W_DISABLED);
        if(s==PN_OK)s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,time_msg,292,264,892,2,28,PN_UI_MUTED,false);
        pn_frame_rect(f,292,310,892,1,PN_UI_RULE);
        if(s==PN_OK)s=pn_w_group_in(font,f,"系统更新",292,540,352);
        if(s==PN_OK)s=pn_w_text_ex(font,f,cur_lbl,840,352,344,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,f,upd_title,292,396,892,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,upd_msg,292,434,892,3,28,PN_UI_MUTED,false);
        if(s==PN_OK && u->update.running){
            int bar_x=292,bar_y=508,bar_w=892,bar_h=12;
            pn_w_round_fill(f,bar_x,bar_y,bar_w,bar_h,6,PN_UI_SELECT);
            if(u->update.determinate){
                unsigned pct=u->update.percent>100u?100u:u->update.percent;
                int fill=(int)((uint64_t)bar_w*pct/100u);
                if(fill>0)pn_w_round_fill(f,bar_x,bar_y,fill,bar_h,6,PN_UI_INK);
                char pct_txt[24];snprintf(pct_txt,sizeof pct_txt,"写入进度 %u%%",pct);
                s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,pct_txt,bar_x,bar_y+36,bar_w,PN_ALIGN_RIGHT,PN_UI_INK,true);
            }else{
                pn_w_round_fill(f,bar_x+160,bar_y,204,bar_h,6,PN_UI_STROKE);
                s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,"正在处理中，请保持供电…",bar_x,bar_y+36,bar_w,PN_ALIGN_CENTER,5,false);
            }
        }
        if(s==PN_OK && !u->update.running)s=pn_w_text_ex(font,f,foot,292,546,892,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_button(font,f,primary_lbl,748,580,436,70,primary_on?PN_W_SELECTED:PN_W_DISABLED);
        if(s==PN_OK && locked)s=pn_w_button(font,f,"取消更新",292,580,436,70,0);
        else if(s==PN_OK){
            s=pn_font_size(font,20);
            if(s==PN_OK)s=pn_w_text_lines_ex(font,f,"更新会保留阅读记录与设置，请保持供电。",292,610,436,2,28,PN_UI_MUTED,false);
        }
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    /* 卡片 1：日期与时间。/ Card 1: Date & Time. */
    pn_w_round_fill(f,PN_UI_MARGIN+2,TU_TIME_CARD_Y+2,616,TU_TIME_CARD_H,18,PN_UI_SELECT);
    pn_w_round_fill(f,PN_UI_MARGIN,TU_TIME_CARD_Y,620,TU_TIME_CARD_H,18,PN_UI_PAPER);
    pn_w_round_stroke(f,PN_UI_MARGIN,TU_TIME_CARD_Y,620,TU_TIME_CARD_H,18,1.5f,9);
    pn_w_round_fill(f,54,TU_TIME_CARD_Y+20,4,18,2,PN_UI_INK);
    pn_status_t s=pn_font_size(font,23);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"日期与时间",68,TU_TIME_CARD_Y+37,270,PN_ALIGN_LEFT,PN_UI_MUTED,true);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,"北京时间 · UTC+8",340,TU_TIME_CARD_Y+37,290,PN_ALIGN_RIGHT,5,false);}
    pn_frame_rect(f,54,TU_TIME_CARD_Y+52,576,1,PN_UI_SELECT);
    if(s==PN_OK){s=pn_font_size(font,34);if(s==PN_OK)s=pn_w_text_ex(font,f,*u->time.datetime?u->time.datetime:"时间尚未校准",54,TU_TIME_CARD_Y+104,576,PN_ALIGN_CENTER,PN_UI_INK,true);}
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_lines_centered_ex(font,f,time_msg,54,TU_TIME_CARD_Y+142,576,2,28,u->time.running?PN_UI_INK:5,u->time.running,NULL);}
    if(s==PN_OK){
        s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_button(font,f,u->time.running?"结束对时":"立即联网校时",TU_TIME_BTN_X,TU_TIME_BTN_Y,TU_TIME_BTN_W,TU_TIME_BTN_H,time_btn_on?PN_W_SELECTED:PN_W_DISABLED);
    }

    /* 卡片 2：系统更新。/ Card 2: System Update. */
    pn_w_round_fill(f,PN_UI_MARGIN+2,TU_UPD_CARD_Y+2,616,TU_UPD_CARD_H,18,PN_UI_SELECT);
    pn_w_round_fill(f,PN_UI_MARGIN,TU_UPD_CARD_Y,620,TU_UPD_CARD_H,18,PN_UI_PAPER);
    pn_w_round_stroke(f,PN_UI_MARGIN,TU_UPD_CARD_Y,620,TU_UPD_CARD_H,18,1.5f,9);
    pn_w_round_fill(f,54,TU_UPD_CARD_Y+20,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,"系统更新",68,TU_UPD_CARD_Y+37,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,cur_lbl,310,TU_UPD_CARD_Y+37,320,PN_ALIGN_RIGHT,5,false);}
    pn_frame_rect(f,54,TU_UPD_CARD_Y+52,576,1,PN_UI_SELECT);
    if(s==PN_OK){s=pn_font_size(font,27);if(s==PN_OK)s=pn_w_text_ex(font,f,upd_title,54,TU_UPD_CARD_Y+96,576,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(s==PN_OK){
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,upd_msg,54,TU_UPD_CARD_Y+144,576,u->update.running?3u:4u,32,u->update.running?PN_UI_INK:4,false);
    }
    if(s==PN_OK && u->update.running){
        int bar_x=54,bar_y=776,bar_w=576,bar_h=14;
        pn_w_round_fill(f,bar_x,bar_y,bar_w,bar_h,7,PN_UI_SELECT);
        if(u->update.determinate){
            unsigned pct=u->update.percent>100u?100u:u->update.percent;
            int fill=(int)((uint64_t)bar_w*pct/100u);
            if(fill>0)pn_w_round_fill(f,bar_x,bar_y,fill,bar_h,7,PN_UI_INK);
            char pct_txt[24];snprintf(pct_txt,sizeof pct_txt,"写入进度 %u%%",pct);
            s=pn_font_size(font,22);
            if(s==PN_OK)s=pn_w_text_ex(font,f,pct_txt,bar_x,bar_y+40,bar_w,PN_ALIGN_RIGHT,PN_UI_INK,true);
        }else{
            pn_w_round_fill(f,bar_x+180,bar_y,216,bar_h,7,PN_UI_STROKE);
            s=pn_font_size(font,22);
            if(s==PN_OK)s=pn_w_text_ex(font,f,"正在处理中，请保持供电…",bar_x,bar_y+40,bar_w,PN_ALIGN_CENTER,5,false);
        }
    }
    if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_button(font,f,primary_lbl,TU_UPD_BTN_X,TU_UPD_BTN_Y,TU_UPD_BTN_W,TU_UPD_BTN_H,primary_on?PN_W_SELECTED:PN_W_DISABLED);}
    if(s==PN_OK && locked){s=pn_font_size(font,25);if(s==PN_OK)s=pn_w_button(font,f,"取消更新",TU_UPD_BTN_X,TU_UPD_CANCEL_Y,TU_UPD_BTN_W,TU_UPD_CANCEL_H,0u);}
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,"更新会保留阅读记录与设置，请保持供电。",54,TU_UPD_CARD_Y+TU_UPD_CARD_H-18,576,PN_ALIGN_CENTER,5,false);}
    if(s==PN_OK)s=pn_w_callout(font,f,foot,1074,96,2u);
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static pn_status_t draw_about_device(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    const char *rows[4][2]={
        {PN_BRAND_NAME,*u->about.version?u->about.version:"版本未知"},
        {"屏幕规格",*u->about.screen?u->about.screen:(pn_ui_landscape()?"4.7 英寸 · 1216×684（横屏）· 16 级灰阶":"4.7 英寸 · 684×1216 · 16 级灰阶")},
        {"TF 存储卡",*u->about.storage?u->about.storage:"未读取到存储卡"},
        {"内部存储",*u->about.internal?u->about.internal:(u->state?"可用":"不可用")}
    };
    if(pn_ui_landscape()){
        int orig=font->pixels;
        pn_status_t s=pn_font_size(font,24);
        for(int i=0;i<4 && s==PN_OK;i++){
            int y=146+i*82;
            s=pn_w_text_ex(font,f,rows[i][0],292,y+40,184,PN_ALIGN_LEFT,PN_UI_INK,true);
            if(s==PN_OK)s=pn_w_text_lines_ex(font,f,rows[i][1],476,y+36,708,2,30,PN_UI_INK,false);
            pn_frame_rect(f,292,y+76,892,1,PN_UI_RULE);
        }
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,pn_ui_orientation()==PN_ORIENT_LANDSCAPE_L?"横屏 · 左手（180°）":"横屏 · 右手（0°）",292,516,892,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_w_text_lines_ex(font,f,"可在「屏幕刷新与方向」切换方向。PicoNano 采用 HarmonyOS Sans 字体，阅读记录、排版方案与偏好仅保存在本机。",292,562,892,3,32,PN_UI_MUTED,false);
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    pn_status_t s=pn_w_group(font,f,"设备与存储信息",ABOUT_Y-14);
    pn_w_card(f,ABOUT_Y,4);
    for(int i=0;i<4 && s==PN_OK;i++)s=pn_w_card_row(font,f,rows[i][0],rows[i][1],NULL,-1,0u,ABOUT_Y+i*ROW_H,i==3);
    if(s==PN_OK)s=pn_w_callout(font,f,"PicoNano 独立墨水屏阅读器 · HarmonyOS Sans 字体。阅读记录与设置仅保存在本机，不上传云端。",ABOUT_INFO_Y,ABOUT_INFO_H,3u);
    return s;
}
static pn_status_t draw_about(pn_settings_ui_t *ui,su_t *u){
    (void)ui;
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    static const char *const tabs[2]={"时间与更新","设备与存储"};
    unsigned tab=ota_locked(u)?0u:(u->about_tab<2u?u->about_tab:0u);
    pn_status_t s=pn_w_settings_group(font,f,"时间、更新与关于",tabs,2u,tab,ota_locked(u)?2u:0u);
    if(s==PN_OK)s=(tab==0u)?draw_about_time_update(u):draw_about_device(u);
    return s;
}
static pn_status_t draw_wifi(su_t *u){
    if(u->net_tab==1u)return draw_ble_tab(u);
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    static const char *const net_tabs[2]={"WiFi 网络","蓝牙翻页器"};
    pn_status_t s=pn_w_settings_group(font,f,"网络与蓝牙",net_tabs,2u,0u,0);
    unsigned rows=u->networks.count;
    if(pn_ui_landscape()){
        // 横屏双栏：左列已保存网络+提示，右列扫描/手动/编辑/忘记操作。/ Landscape 2-column WiFi page.
        if(s==PN_OK)s=pn_w_group_in(font,f,"已保存的网络",292,560,162);
        int rh=92,list_y=182;
        pn_w_round_fill(f,294,list_y+2,556,(int)(rows?rows:1u)*rh,18,PN_UI_SELECT);
        pn_w_round_fill(f,292,list_y,560,(int)(rows?rows:1u)*rh,18,PN_UI_PAPER);
        pn_w_round_stroke(f,292,list_y,560,(int)(rows?rows:1u)*rh,18,1.5f,9);
        if(!rows && s==PN_OK)s=pn_w_card_row_rect(font,f,"尚未保存",NULL,NULL,PN_ICON_WIFI,0u,292,list_y,560,rh,true);
        for(unsigned i=0;i<rows && s==PN_OK;i++){
            bool active=i==u->networks.active;
            int ry=list_y+(int)i*rh;
            s=pn_w_card_row_rect(font,f,u->networks.names[i],active?"传书、对时、更新使用此网络":"点按切换到此网络",
                active?"当前":NULL,PN_ICON_WIFI,PN_ROW_BADGE,292,ry,560,rh,i+1==rows);
        }
        pn_w_round_fill(f,292,510,560,96,16,PN_UI_SURFACE);
        pn_w_round_stroke(f,292,510,560,96,16,1.0f,12);
        int orig=font->pixels;
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,*u->message?u->message:"最多保存 3 个网络。密码仅保存在本机内部存储。",312,550,520,2u,30,4,false);}
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_button(font,f,"扫描附近网络",876,182,308,76,rows==PN_NETWORK_MAX?PN_W_DISABLED:PN_W_SELECTED);
        if(s==PN_OK)s=pn_w_button(font,f,"手动输入",876,276,308,76,rows==PN_NETWORK_MAX?PN_W_DISABLED:0);
        if(s==PN_OK && rows)s=pn_w_button(font,f,"编辑当前网络",876,370,308,76,0u);
        if(s==PN_OK && rows)s=pn_w_button(font,f,u->forget_armed?"再点一次确认忘记":"忘记当前网络",876,464,308,76,0u);
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    if(s==PN_OK)s=pn_w_group(font,f,"已保存的网络",WIFI_CARD_Y-14);
    pn_w_card(f,WIFI_CARD_Y,rows?(int)rows:1);
    if(!rows && s==PN_OK)s=pn_w_card_row(font,f,"尚未保存",NULL,NULL,PN_ICON_WIFI,0u,WIFI_CARD_Y,true);
    for(unsigned i=0;i<rows && s==PN_OK;i++){
        bool active=i==u->networks.active;
        int ry=WIFI_CARD_Y+(int)i*ROW_H;
        s=pn_w_card_row(font,f,u->networks.names[i],active?"传书、对时、更新使用此网络":"点按切换到此网络",
            active?"当前":NULL,PN_ICON_WIFI,PN_ROW_BADGE,ry,i+1==rows);
    }
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_button(font,f,"扫描附近网络",PN_UI_MARGIN,WIFI_ADD_Y,302,WIFI_BTN_H,rows==PN_NETWORK_MAX?PN_W_DISABLED:PN_W_SELECTED);
    if(s==PN_OK)s=pn_w_button(font,f,"手动输入",350,WIFI_ADD_Y,302,WIFI_BTN_H,rows==PN_NETWORK_MAX?PN_W_DISABLED:0);
    if(s==PN_OK && rows)s=pn_w_button(font,f,"编辑当前网络",PN_UI_MARGIN,WIFI_EDIT_Y,620,WIFI_BTN_H,0u);
    if(s==PN_OK && rows)s=pn_w_button(font,f,u->forget_armed?"再点一次确认忘记":"忘记当前网络",PN_UI_MARGIN,WIFI_FORGET_Y,620,WIFI_BTN_H,0u);
    if(s==PN_OK)s=pn_w_callout(font,f,*u->message?u->message:"最多保存 3 个网络。密码仅保存在本机内部存储。",904,96,2u);
    return s;
}
static pn_status_t draw_scan(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_header(font,f,"< 返回","附近的 Wi-Fi",NULL);
    if(u->scanning)return s==PN_OK?note(u,"正在扫描 2.4 GHz 网络…",230):s;
    if(pn_ui_landscape()){
        for(unsigned i=0;i<u->nearby.count && i<8u && s==PN_OK;i++){
            int col=(int)(i/4u),row=(int)(i%4u);
            int rx=col?620:32,ry=148+row*98;
            pn_w_round_fill(f,rx,ry,564,86,14,PN_UI_PAPER);
            pn_w_round_stroke(f,rx,ry,564,86,14,1.5f,9);
            s=pn_w_card_row_rect(font,f,u->nearby.names[i],NULL,NULL,PN_ICON_WIFI,PN_ROW_CHEVRON,rx,ry,564,86,true);
        }
        if(s==PN_OK && !u->nearby.count)s=note(u,*u->message?u->message:"未发现可用网络",230);
        if(s==PN_OK)s=pn_w_button(font,f,"重新扫描",32,580,564,72,0);
        if(s==PN_OK)s=pn_w_button(font,f,"手动输入",620,580,564,72,0);
        return s;
    }
    for(unsigned i=0;i<u->nearby.count && s==PN_OK;i++)
        s=pn_w_card_row(font,f,u->nearby.names[i],NULL,NULL,PN_ICON_WIFI,PN_ROW_CHEVRON,166+(int)i*96,i!=0);
    if(s==PN_OK && !u->nearby.count)s=note(u,*u->message?u->message:"未发现可用网络",230);
    if(s==PN_OK)s=pn_w_button(font,f,"重新扫描",32,1000,302,80,0);
    if(s==PN_OK)s=pn_w_button(font,f,"手动输入",350,1000,302,80,0);
    return s;
}
static pn_status_t draw_wifi_edit(su_t *u,const pn_keyboard_t *before){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;bool pw=u->password_step;const char *value=pw?u->password:u->ssid;
    pn_status_t s=pn_w_header(font,f,"< 返回",pw?"WiFi 密码":"网络名称",NULL);
    if(pn_ui_landscape()){
        pn_w_round_fill(f,32,130,1152,74,PN_UI_RADIUS,14);pn_w_round_stroke(f,32,130,1152,74,PN_UI_RADIUS,2.0f,PN_UI_INK);
        if(s==PN_OK)s=pn_font_size(font,32);
        if(s==PN_OK){
            if(!*value)s=pn_w_text_ex(font,f,pw?"输入密码，开放网络留空":"输入网络名称",52,180,1112,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            else if(pw && !u->reveal){char stars[PN_NETWORK_PASSWORD_MAX+1];size_t n=strlen(value);memset(stars,'*',n);stars[n]=0;s=pn_w_input_text(font,f,stars,52,180,1112);}
            else s=pn_w_input_text(font,f,value,52,180,1112);
        }
        char info[128],count[16];
        if(*u->message)snprintf(info,sizeof info,"%s",u->message);
        else if(pw)snprintf(info,sizeof info,"第 2/2 步 · 网络：%s · 密码 8–63 位，区分大小写",u->ssid);
        else snprintf(info,sizeof info,"第 1/2 步 · 名称需与路由器显示一致，最多 32 字节");
        snprintf(count,sizeof count,"%u/%u",(unsigned)strlen(value),pw?PN_NETWORK_PASSWORD_MAX:PN_NETWORK_SSID_MAX);
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,f,info,36,236,960,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
        if(s==PN_OK)s=pn_w_text_ex(font,f,count,1020,236,160,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_font_size(font,25);
        if(s==PN_OK)s=pn_w_button(font,f,"清空",32,258,248,68,(*value || *u->kb.pinyin) && !u->testing?0u:PN_W_DISABLED);
        if(s==PN_OK && pw)s=pn_w_button(font,f,u->testing?"取消测试":u->reveal?"隐藏密码":"显示密码",296,258,264,68,0u);
        if(s==PN_OK && pw && u->test_failed)s=pn_w_button(font,f,"仍然保存（不验证）",576,258,284,68,0u);
        if(s==PN_OK)s=pn_w_button(font,f,u->testing?"连接中…":pw?"测试并保存":"下一步",876,258,308,68,u->testing?PN_W_DISABLED:PN_W_SELECTED);
        if(s==PN_OK && u->testing)s=pn_w_loading(font,f,"正在连接网络",u->message,-1,-1);
        if(s==PN_OK && !u->testing)s=pn_keyboard_render_changed(&u->kb,before,font,f,KB_Y);
        return s;
    }
    pn_w_round_fill(f,PN_UI_MARGIN,FIELD_Y,620,FIELD_H,PN_UI_RADIUS,14);pn_w_round_stroke(f,PN_UI_MARGIN,FIELD_Y,620,FIELD_H,PN_UI_RADIUS,2.0f,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,38);
    if(s==PN_OK){
        if(!*value)s=pn_w_text_ex(font,f,pw?"输入密码，开放网络留空":"输入网络名称",56,FIELD_Y+62,560,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        else if(pw && !u->reveal){char stars[PN_NETWORK_PASSWORD_MAX+1];size_t n=strlen(value);memset(stars,'*',n);stars[n]=0;s=pn_w_input_text(font,f,stars,56,FIELD_Y+62,560);}
        else s=pn_w_input_text(font,f,value,56,FIELD_Y+62,560);
    }
    char step[48],count[16];snprintf(step,sizeof step,"第 %d 步，共 2 步 · 区分大小写",pw?2:1);snprintf(count,sizeof count,"%u/%u",(unsigned)strlen(value),pw?PN_NETWORK_PASSWORD_MAX:PN_NETWORK_SSID_MAX);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,f,step,PN_UI_MARGIN+8,FIELD_Y+FIELD_H+40,460,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_w_text_ex(font,f,count,PN_UI_MARGIN+460,FIELD_Y+FIELD_H+40,152,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
    char info[96];
    if(pw)snprintf(info,sizeof info,"网络：%s。密码 8–63 位。",u->ssid);else snprintf(info,sizeof info,"名称需与路由器显示的一致，最多 32 字节。");
    if(s==PN_OK)s=note(u,info,FIELD_Y+FIELD_H+96);
    if(s==PN_OK && *u->message)s=note(u,u->message,FIELD_Y+FIELD_H+170);
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK && pw && u->test_failed)s=pn_w_button(font,f,"仍然保存（不验证）",PN_UI_MARGIN,FORCE_Y,620,72,0u);
    if(s==PN_OK)s=pn_w_button(font,f,"清空",PN_UI_MARGIN,EDIT_BTN_Y,196,88,(*value || *u->kb.pinyin) && !u->testing?0u:PN_W_DISABLED);
    if(s==PN_OK && pw)s=pn_w_button(font,f,u->testing?"取消测试":u->reveal?"隐藏密码":"显示密码",240,EDIT_BTN_Y,196,88,0u);
    if(s==PN_OK)s=pn_w_button(font,f,u->testing?"连接中…":pw?"测试并保存":"下一步",448,EDIT_BTN_Y,204,88,u->testing?PN_W_DISABLED:PN_W_SELECTED);
    if(s==PN_OK && u->testing)s=pn_w_loading(font,f,"正在连接网络",u->message,-1,720);
    if(s==PN_OK && !u->testing)s=pn_keyboard_render_changed(&u->kb,before,font,f,KB_Y);
    return s;
}
/* 设置中直接预览静态样式；无贴图、无动画或额外封面解码。/ Preview static styles in settings without textures, animation or extra cover decoding. */
static const char *const theme_names[PN_THEME_COUNT]={"默认","素纸","藏书票","羊年"};
enum { AP_THEME_Y=1064, APL_THEME_Y=306, AP_SIZE_Y=292, AP_DEPTH_Y=392, AP_DENSITY_Y=282, AP_CONTROL_H=72, AP_STYLE_H=156, AP_HOME_Y=570,
       AP_RECENT_Y=824, AP_RHYTHM_Y=928, AP_SEG_X=206, AP_SEG_W=446, AP_SEG_PAD=4 };
typedef struct { int x,y,w; } style_tile_t;
static const style_tile_t style_tiles[PN_SHELF_STYLE_COUNT]={
    [PN_SHELF_DEFAULT]={32,386,196},[PN_SHELF_MINIMAL]={244,386,196},[PN_SHELF_WOOD]={456,386,196},
    [PN_SHELF_SPINES]={32,562,302},[PN_SHELF_PAPER]={350,562,302}
};
enum { APL_X=PN_APPEARANCE_CONTENT_X, APL_W=1184-APL_X, APL_LABEL_W=184, APL_CTL_H=60,
       APL_SIZE_Y=146, APL_DEPTH_Y=226, APL_HOME_Y=140, APL_HOME_ROW_H=86,
       APL_RECENT_Y=432, APL_RHYTHM_Y=512, APL_DENS_Y=166, APL_TILE_Y=256, APL_STYLE_H=146,
       APL_CORNERS_Y=424, APL_TITLES_Y=500,
       APL_RESET_X=942, APL_RESET_Y=584, APL_RESET_W=242, APL_RESET_H=54 };
pn_status_t pn_appearance_sidebar(pn_font_t *font,pn_frame_t *f,pn_appearance_category_t selected){
    static const char *const labels[]={"字体管理","界面显示","首页配置","书库外观"};
    return pn_w_sidebar(font,f,"返回设置",labels,PN_APPEARANCE_COUNT,selected,0);
}
int pn_appearance_sidebar_hit(int x,int y){
    int slot=pn_w_sidebar_hit(PN_APPEARANCE_COUNT,0,x,y);
    return slot==PN_W_SIDE_BACK?PN_APPEARANCE_BACK:slot<0?-1:PN_APPEARANCE_NAV+slot;
}
static const style_tile_t land_style_tiles[PN_SHELF_STYLE_COUNT]={
    [PN_SHELF_DEFAULT]={APL_X,APL_TILE_Y,168},[PN_SHELF_MINIMAL]={APL_X+181,APL_TILE_Y,168},
    [PN_SHELF_WOOD]={APL_X+362,APL_TILE_Y,168},[PN_SHELF_SPINES]={APL_X+543,APL_TILE_Y,168},
    [PN_SHELF_PAPER]={APL_X+724,APL_TILE_Y,168}
};
static pn_w_form_row_t appearance_row(int y){
    return (pn_w_form_row_t){APL_X,y,APL_W,APL_CTL_H,APL_LABEL_W};
}
static bool shelf_control(int command){
    return (command>=PN_SETUI_COLUMNS && command<=PN_SETUI_STYLE+PN_SHELF_SPINES) || command==PN_SETUI_STYLE_PAPER;
}
/* 行内精致分段胶囊（与共享分页签/分段控件保持完全一致的纸墨语言）。/ Compact inline segmented pill matching the shared tab/segment paper-ink language. */
static pn_status_t draw_inline_seg(pn_font_t *font,pn_frame_t *f,const char *const *labels,unsigned count,int selected,int x,int y,int w,int h){
    return pn_w_segments_in(font,f,labels,NULL,count,selected,x,y,w,h,false);
}
#include "pn_settings_ble.inc"
static pn_status_t draw_columns(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"每行本数",32,AP_DENSITY_Y+46,164,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(ui->shelf.style==PN_SHELF_SPINES){
        pn_w_round_fill(f,206,AP_DENSITY_Y,446,AP_CONTROL_H,14,PN_UI_SURFACE);
        pn_w_round_stroke(f,206,AP_DENSITY_Y,446,AP_CONTROL_H,14,1.0f,12);
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,pn_ui_landscape()?"横屏书脊固定 12 本/层":"书脊模式固定 8 本",214,AP_DENSITY_Y+43,430,PN_ALIGN_CENTER,5,false);
        return s;
    }
    if(pn_ui_landscape()){
        static const char *const lcols[2]={"5 本","6 本"};
        return s==PN_OK?draw_inline_seg(font,f,lcols,2u,ui->landscape.shelf_columns==6u?1:0,206,AP_DENSITY_Y,446,AP_CONTROL_H):s;
    }
    static const char *const cols[2]={"3 本","4 本"};
    return s==PN_OK?draw_inline_seg(font,f,cols,2u,ui->shelf.columns==4?1:0,206,AP_DENSITY_Y,446,AP_CONTROL_H):s;
}
static pn_status_t draw_style_at(pn_settings_ui_t *ui,su_t *u,unsigned i,style_tile_t tile,int tile_h){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    bool selected=ui->shelf.style==i;
    pn_w_round_fill(f,tile.x+2,tile.y+2,tile.w-4,tile_h,16,PN_UI_SELECT);
    pn_w_round_fill(f,tile.x,tile.y,tile.w,tile_h,16,PN_UI_PAPER);
    pn_w_round_stroke(f,tile.x,tile.y,tile.w,tile_h,16,selected?2.5f:1.5f,selected?PN_UI_INK:9);
    int preview_w=i==PN_SHELF_SPINES?tile.w-32:(tile.w-28<156?tile.w-28:156);
    int x=tile.x+(tile.w-preview_w)/2;
    if(pn_ui_landscape())pn_shelf_land_style_preview(f,i,ui->landscape.shelf_columns,ui->shelf.landscape_appearance[i],x,tile.y+10,preview_w,tile_h-50);
    else pn_shelf_style_preview(f,i,ui->shelf.columns,x,tile.y+10,preview_w,tile_h-54);
    if(selected){
        pn_w_dot(f,(float)(tile.x+tile.w-22),(float)(tile.y+tile_h-22),12.5f,PN_UI_INK);
        pn_w_icon(f,PN_ICON_CHECK,tile.x+tile.w-30,tile.y+tile_h-30,16,PN_UI_PAPER);
    }
    pn_status_t s=pn_font_size(font,23);
    if(s==PN_OK)s=pn_w_text_ex(font,f,style_names[i],tile.x+12,tile.y+tile_h-14,tile.w-24,PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}
static pn_status_t draw_style(pn_settings_ui_t *ui,su_t *u,unsigned i){
    return draw_style_at(ui,u,i,style_tiles[i],AP_STYLE_H);
}
static const char *const motto_presets[6]={"腹有诗书气自华","开卷有益","行万里路，读万卷书","静以修身，俭以养德","且将新火试新茶","山高月小，水落石出"};
static pn_status_t draw_home_choices(pn_settings_ui_t *ui,su_t *u){
    static const char *const styles[PN_HOME_RECENT_COUNT]={"列表","书脊","封面","极简"};
    static const char *const rhythms[PN_HOME_RHYTHM_COUNT]={"周统计","月度热力图"};
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"最近阅读",32,AP_RECENT_Y+46,164,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=draw_inline_seg(font,f,styles,PN_HOME_RECENT_COUNT,ui->home.recent_style,AP_SEG_X,AP_RECENT_Y,AP_SEG_W,AP_CONTROL_H);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"阅读节奏",32,AP_RHYTHM_Y+46,164,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=draw_inline_seg(font,f,rhythms,PN_HOME_RHYTHM_COUNT,ui->home.rhythm,AP_SEG_X,AP_RHYTHM_Y,AP_SEG_W,AP_CONTROL_H);
    return s;
}
static int home_choice_hit(int x,unsigned count){
    int rel=x-AP_SEG_X-AP_SEG_PAD,inner_w=AP_SEG_W-2*AP_SEG_PAD;
    // 与绘制共用向下取整的分隔线，边缘留白仍可点。/ Match the drawn floor-rounded boundaries and keep the end padding tappable.
    for(unsigned i=1;i<count;i++)if(rel<inner_w*(int)i/(int)count)return (int)i-1;
    return (int)count-1;
}
// 四字操作在大字号下也留足边距。/ Reserve room for four glyphs at the largest UI scale.
enum { QUICK_OPEN=PN_SETUI_QUICK_OPEN, QUICK_RESET, QUICK_SLOT, QUICK_PICK=QUICK_SLOT+4 };
static pn_status_t draw_quick(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;
    pn_frame_t *f=&u->canvas;
    int pitch=(f->width-64)/4;
    pn_status_t s=pn_w_reset_header(font,f,"< 返回","首页快捷菜单","恢复默认");
    if(s==PN_OK)s=pn_font_size(font,f->width==684?20:23);
    if(s==PN_OK)s=pn_w_text(font,f,"先选位置，再选功能。选择已有功能可交换位置。",32,182,f->width-64,PN_ALIGN_CENTER);
    for(unsigned i=0;i<4 && s==PN_OK;i++)
        s=pn_w_button(font,f,pn_home_quick_label(pn_home_quick(ui->home.shortcuts,i)),
                      32+(int)i*pitch,206,pitch-8,74,i==u->quick_slot?PN_W_SELECTED:0);
    for(unsigned i=0;i<PN_QUICK_COUNT && s==PN_OK;i++)
        s=pn_w_button(font,f,pn_home_quick_label(i),32+(int)(i%4)*pitch,332+92*(int)(i/4),pitch-8,76,
                      i==pn_home_quick(ui->home.shortcuts,u->quick_slot)?PN_W_SELECTED:0);
    return s;
}
static pn_status_t appearance_heading(su_t *u,const char *title){
    pn_status_t s=pn_font_size(&u->font,30);
    return s==PN_OK?pn_w_text_ex(&u->font,&u->canvas,title,APL_X,109,APL_W,PN_ALIGN_LEFT,PN_UI_INK,true):s;
}
// 开关、预览和复位按钮共用一套绘制与命中坐标。/ Use the same geometry for painting and input.
typedef struct {int x,y,w,h,reset_x,reset_y;} spine_controls_t;
static spine_controls_t spine_controls(void){
    return pn_ui_landscape()?(spine_controls_t){APL_X,420,574,60,942,594}:
                             (spine_controls_t){32,808,350,84,410,1024};
}
static int spine_hit(uint8_t slot,int x,int y){
    spine_controls_t c=spine_controls();
    if(x>=c.x && x<c.x+c.w && y>=c.y && y<c.y+4*c.h){
        int i=(y-c.y)/c.h;
        if(i==0 || i==3 || !(pn_spine_flags(slot)&PN_SPINE_HIDE))return PN_SETUI_SPINE+i;
    }
    return slot && x>=c.reset_x && x<c.reset_x+242 && y>=c.reset_y && y<c.reset_y+60?PN_SETUI_SHELF_RESET:-1;
}
static pn_status_t draw_spine_controls(su_t *u,uint8_t slot){
    static const char *const labels[]={"显示书名","书名描边","书名背景","封面书脊"};
    spine_controls_t c=spine_controls();
    pn_frame_t *f=&u->canvas;
    uint8_t flags=pn_spine_flags(slot);
    pn_w_card_rect(f,c.x,c.y,c.w,c.h*4);
    pn_status_t s=pn_font_size(&u->font,28);
    for(int i=0;i<4 && s==PN_OK;i++){
        bool disabled=(i==1 || i==2) && (flags&PN_SPINE_HIDE);
        int mid=c.y+i*c.h+c.h/2;
        s=pn_w_text_ex(&u->font,f,labels[i],c.x+24,mid+10,c.w-128,PN_ALIGN_LEFT,disabled?PN_UI_DISABLED:PN_UI_INK,true);
        bool on=((flags^(PN_SPINE_HIDE|PN_SPINE_PLAIN|PN_SPINE_NO_COVER))>>i)&1;
        if(disabled){
            pn_w_round_stroke(f,c.x+c.w-84,mid-18,64,36,18,2,PN_UI_DISABLED);
            pn_w_dot(f,c.x+c.w-(on?38:66),mid,12,PN_UI_DISABLED);
        }else pn_w_toggle(f,c.x+c.w-84,mid-18,on);
        if(i<3)pn_frame_rect(f,c.x+24,mid+c.h/2,c.w-48,1,PN_UI_SELECT);
    }
    if(s==PN_OK)s=pn_shelf_spine_preview(&u->font,f,c.reset_x+34,c.y+(pn_ui_landscape()?0:22),slot);
    if(s==PN_OK)s=pn_font_size(&u->font,24);
    if(s==PN_OK)s=pn_w_button(&u->font,f,"恢复样式默认",c.reset_x,c.reset_y,242,60,slot?0:PN_W_DISABLED);
    return s;
}
static pn_status_t draw_land_shelf_choices(pn_settings_ui_t *ui,su_t *u){
    unsigned style=ui->shelf.style;
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    static const char *const columns[]={"5 本","6 本"},*const corners[]={"直角","圆角"},*const titles[]={"隐藏","显示"};
    pn_status_t s=appearance_heading(u,"书库外观");
    if(s==PN_OK && style==PN_SHELF_SPINES){
        s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"横屏书脊固定 12 本/层",APL_X,203,APL_W,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    }else if(s==PN_OK){
        s=pn_w_form_choice(font,f,appearance_row(APL_DENS_Y),"每行本数",columns,2,ui->landscape.shelf_columns==6);
    }
    for(unsigned i=0;i<PN_SHELF_STYLE_COUNT && s==PN_OK;i++)s=draw_style_at(ui,u,i,land_style_tiles[i],APL_STYLE_H);
    if(s!=PN_OK)return s;
    if(style==PN_SHELF_SPINES)return draw_spine_controls(u,ui->shelf.landscape_appearance[style]);
    uint8_t overrides=ui->shelf.landscape_appearance[style];
    pn_shelf_appearance_t appearance=pn_shelf_appearance(style,overrides);
    s=pn_w_form_choice(font,f,appearance_row(APL_CORNERS_Y),"封面角形",corners,2,appearance.rounded);
    if(s==PN_OK && style!=PN_SHELF_WOOD)s=pn_w_form_choice(font,f,appearance_row(APL_TITLES_Y),"书名",titles,2,appearance.title);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_button(font,f,"恢复样式默认",APL_RESET_X,APL_RESET_Y,APL_RESET_W,APL_RESET_H,overrides?0:PN_W_DISABLED);
    return s;
}
static pn_status_t draw_land_display_choices(pn_settings_ui_t *ui,su_t *u){
    static const char *const sizes[]={"小","标准","大"},*const depths[]={"浅","标准","深"};
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=appearance_heading(u,"界面显示");
    if(s==PN_OK)s=pn_w_form_choice(font,f,appearance_row(APL_SIZE_Y),"字号",sizes,3,ui->home.ui_size==1?0:ui->home.ui_size==2?2:1);
    if(s==PN_OK)s=pn_w_form_choice(font,f,appearance_row(APL_DEPTH_Y),"文字深浅",depths,3,ui->home.ui_depth==1?0:ui->home.ui_depth==2?2:1);
    if(s==PN_OK)s=pn_w_form_choice(font,f,appearance_row(APL_THEME_Y),"界面主题",theme_names,PN_THEME_COUNT,pn_w_theme());
    pn_w_card_rect(f,APL_X,396,APL_W,224);
    pn_w_theme_mark(f,APL_X+APL_W-64,460,72);
    if(s==PN_OK)s=pn_font_size(font,27);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"界面预览",APL_X+24,447,APL_W-48,PN_ALIGN_LEFT,PN_UI_INK,true);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"这段文字随字号与深浅设置即时变化。",APL_X+24,505,APL_W-132,PN_ALIGN_LEFT,5,false);
    if(s==PN_OK)s=pn_w_button(font,f,"选中",APL_X+24,537,136,54,PN_W_SELECTED);
    return s;
}
static pn_status_t draw_land_home_choices(pn_settings_ui_t *ui,su_t *u){
    static const char *const titles[]={"左上角文案","首页横幅","首页快捷菜单"};
    static const pn_icon_t icons[]={PN_ICON_FONT,PN_ICON_IMAGE,PN_ICON_SETTINGS};
    static const char *const recent[]={"列表","书脊","封面","极简"};
    static const char *const rhythm[]={"周统计","月度热力图"};
    char banner[PN_HOME_BANNER_MAX+48];
    snprintf(banner,sizeof banner,"%s · %s · %s",ui->home.banner_hide_text?"隐藏文字":"显示文字",
             pn_home_banner_depth_label(ui->home.banner_depth),*ui->home.banner?ui->home.banner:pn_w_theme()==PN_THEME_DEFAULT?"默认山水":"主题插画");
    const char *notes[]={*ui->home.header?ui->home.header:"PicoNano",banner,"设置首页四个快捷入口"};
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=appearance_heading(u,"首页配置");
    pn_w_card_rect(f,APL_X,APL_HOME_Y,APL_W,3*APL_HOME_ROW_H);
    for(int i=0;i<3 && s==PN_OK;i++){
        int y=APL_HOME_Y+i*APL_HOME_ROW_H;
        if(i)pn_frame_rect(f,APL_X+16,y,APL_W-32,1,PN_UI_RULE);
        pn_w_round_fill(f,APL_X+18,y+20,42,42,10,PN_UI_SELECT);
        pn_w_icon(f,icons[i],APL_X+27,y+29,24,PN_UI_INK);
        pn_w_icon(f,PN_ICON_CHEVRON,APL_X+APL_W-38,y+29,24,PN_UI_MUTED);
        s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,f,titles[i],APL_X+78,y+36,APL_W-130,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,21);
        if(s==PN_OK)s=pn_w_text_ex(font,f,notes[i],APL_X+78,y+65,APL_W-130,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    }
    if(s==PN_OK)s=pn_w_form_choice(font,f,appearance_row(APL_RECENT_Y),"最近阅读",recent,PN_HOME_RECENT_COUNT,ui->home.recent_style);
    if(s==PN_OK)s=pn_w_form_choice(font,f,appearance_row(APL_RHYTHM_Y),"阅读节奏",rhythm,PN_HOME_RHYTHM_COUNT,ui->home.rhythm);
    return s;
}
static pn_status_t draw_appearance_landscape(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_status(font,f);
    if(s==PN_OK)s=pn_appearance_sidebar(font,f,u->appearance);
    if(s==PN_OK){
        switch(u->appearance){
            case PN_APPEARANCE_DISPLAY:s=draw_land_display_choices(ui,u);break;
            case PN_APPEARANCE_HOME:s=draw_land_home_choices(ui,u);break;
            default:s=draw_land_shelf_choices(ui,u);break;
        }
    }
    if(s==PN_OK && *u->message){
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,u->message,APL_X,664,APL_W,PN_ALIGN_LEFT,4,false);
    }
    return s;
}
static pn_status_t draw_appearance(pn_settings_ui_t *ui,su_t *u){
    if(pn_ui_landscape())return draw_appearance_landscape(ui,u);
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    static const char *const tabs[3]={"字体","界面","书架"};
    bool shelf=u->appearance==PN_APPEARANCE_SHELF;
    static const char *const sizes[3]={"小","标准","大"},*const depths[3]={"浅","标准","深"};
    pn_status_t s=pn_w_reset_header(font,f,"< 设置","字体与界面","快捷菜单");
    if(s==PN_OK)s=pn_w_tabs(font,f,tabs,3u,shelf?2u:1u,PN_W_TABS_Y,PN_W_TABS_H);
    if(shelf){
        if(s==PN_OK)s=pn_w_group(font,f,"书架外观",AP_DENSITY_Y-14);
        if(s==PN_OK)s=draw_columns(ui,u);
        for(unsigned i=0;i<PN_SHELF_STYLE_COUNT && s==PN_OK;i++)s=draw_style(ui,u,i);
        if(s==PN_OK && ui->shelf.style==PN_SHELF_SPINES){
            s=pn_w_group(font,f,"书脊样式",790);
            if(s==PN_OK)s=draw_spine_controls(u,ui->shelf.landscape_appearance[PN_SHELF_SPINES]);
        }
        if(s==PN_OK && *u->message)s=note(u,u->message,1170);
        return s;
    }
    if(s==PN_OK)s=pn_w_group(font,f,"系统界面文字",AP_SIZE_Y-14);
    for(int row=0;row<2 && s==PN_OK;row++){
        int y=row?AP_DEPTH_Y:AP_SIZE_Y;
        uint8_t value=row?ui->home.ui_depth:ui->home.ui_size;
        int sel=value==1?0:value==2?2:1;
        s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,f,row?"文字深浅":"字号",32,y+46,164,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=draw_inline_seg(font,f,row?depths:sizes,3u,sel,206,y,446,AP_CONTROL_H);
    }
    if(s==PN_OK)s=pn_w_group(font,f,"首页外观",AP_HOME_Y-14);
    pn_w_card(f,AP_HOME_Y,2);
    if(s==PN_OK)s=pn_w_card_row(font,f,"左上角文案",*ui->home.header?ui->home.header:"默认：PicoNano",NULL,PN_ICON_FONT,PN_ROW_CHEVRON,AP_HOME_Y,false);
    char banner_sub[PN_HOME_BANNER_MAX+32];
    snprintf(banner_sub,sizeof banner_sub,"%s · %s · %s",ui->home.banner_hide_text?"隐藏文字":"显示文字",
        pn_home_banner_depth_label(ui->home.banner_depth),*ui->home.banner?ui->home.banner:pn_w_theme()==PN_THEME_DEFAULT?"默认山水":"主题插画");
    if(s==PN_OK)s=pn_w_card_row(font,f,"首页横幅",banner_sub,NULL,PN_ICON_IMAGE,PN_ROW_CHEVRON,AP_HOME_Y+ROW_H,true);
    if(s==PN_OK)s=draw_home_choices(ui,u);
    if(s==PN_OK)s=pn_w_group(font,f,"界面主题",AP_THEME_Y-14);
    if(s==PN_OK)s=pn_w_segments(font,f,theme_names,NULL,PN_THEME_COUNT,pn_w_theme(),AP_THEME_Y,88);
    if(s==PN_OK && *u->message)s=note(u,u->message,1204);
    return s;
}
static pn_status_t draw_global_style(pn_settings_ui_t *ui,su_t *u){
    pn_typeset_panel_t panel={.from_home=ui->global_from_home,.body=pn_font_asset_font(&u->sample_body),.sample_fallback=pn_font_asset_font(&u->sample_fallback),.bar_summary=pn_status_bar_ui_summary(&ui->status_bar,false),.font_label="管理全局字体",.selected_command=-1,.tab=u->global_style_tab};
    pn_status_t status=pn_typeset_panel_draw(&u->font,&u->canvas,&u->global_style,&panel);
    if(status==PN_OK){
        const char *msg=*u->message?u->message:"全局排版自动保存，对未单独设置的书籍生效。";
        if(pn_ui_landscape()){
            pn_frame_t *f=&u->canvas;
            int orig=u->font.pixels;
            status=pn_font_size(&u->font,22);
            if(status==PN_OK)status=pn_w_text_lines_ex(&u->font,f,msg,292,622,892,2,30,PN_UI_MUTED,false);
            pn_status_t r=pn_font_size(&u->font,orig);if(status==PN_OK)status=r;
        }else status=pn_w_callout(&u->font,&u->canvas,msg,1118,70,2u);
    }
    return status;
}
static pn_status_t draw_global_margin_box(pn_font_t *font,pn_frame_t *f,const char *label,int px,int x,int y,int cw,int ch){
    char val[24];snprintf(val,sizeof val,"%d px",px);
    pn_w_round_stroke(f,x,y,cw,ch,12,1.5f,9);
    pn_status_t s=pn_font_size(font,cw<240?20:22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+10,y+28,cw-20,PN_ALIGN_CENTER,5,false);
    int bw=cw<240?58:96,bh=ch-44,by=y+36,lx=x+8,rx=x+cw-8-bw;
    pn_w_round_fill(f,lx,by,bw,bh,10,PN_UI_SURFACE);pn_w_round_stroke(f,lx,by,bw,bh,10,1.5f,9);
    pn_w_icon(f,PN_ICON_MINUS,lx+(bw-24)/2,by+(bh-24)/2,24,PN_UI_INK);
    pn_w_round_fill(f,rx,by,bw,bh,10,PN_UI_SURFACE);pn_w_round_stroke(f,rx,by,bw,bh,10,1.5f,9);
    pn_w_icon(f,PN_ICON_PLUS,rx+(bw-24)/2,by+(bh-24)/2,24,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,cw<240?21:26);
    if(s==PN_OK)s=pn_w_text_ex(font,f,val,lx+bw,by+bh/2+9,rx-(lx+bw),PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}
static pn_status_t draw_global_margin_cell(pn_font_t *font,pn_frame_t *f,const char *label,int px,int x,int y){
    return draw_global_margin_box(font,f,label,px,x,y,300,108);
}
static pn_status_t draw_global_margins_landscape(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    pn_status_t s=pn_w_reset_header(font,f,"< 返回","全局边距与栏位","重置边距");
    const int px=58,py=144,pw=224,ph=126;
    pn_w_round_fill(f,px,py,pw,ph,8,PN_UI_PAPER);pn_w_round_stroke(f,px,py,pw,ph,8,2.0f,PN_UI_INK);
    if(st->background)pn_typeset_paper_diagram(f,st,px,py,pw,ph);
    int tx=px+pn_style_margin_left(st)*pw/1216,ty=py+pn_style_body_top(st)*ph/684;
    int tw=pn_style_body_width(st)*pw/1216,th=pn_style_body_height(st)*ph/684;
    if(tw>4 && th>4)pn_w_outline(f,tx,ty,tw,th,1,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,f,"正文与背景四周边距",32,304,276,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(s==PN_OK){s=pn_font_size(font,19);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,"分别精调正文与阅读背景四向边距，自动保存为全局默认。",32,338,276,3u,28,5,false);}
    int mult=pn_margin_step_mult(u->margin_step_mult);
    char lbl[32];snprintf(lbl,sizeof lbl,"步进 %d px",2*mult);
    if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_ex(font,f,lbl,32,456,276,PN_ALIGN_LEFT,mult>1?PN_UI_INK:5,mult>1);}
    pn_w_round_fill(f,32,468,276,56,12,PN_UI_SURFACE);pn_w_round_stroke(f,32,468,276,56,12,1.5f,10);
    static const char *const ml[3]={"×1","×5","×10"};
    static const int mv[3]={1,5,10};
    if(s==PN_OK)s=pn_font_size(font,22);
    for(int i=0;i<3 && s==PN_OK;i++){
        int cx=32+i*92;bool sel=(mult==mv[i]);
        if(sel)pn_w_round_fill(f,cx+4,472,84,48,9,PN_UI_INK);
        s=pn_w_text_ex(font,f,ml[i],cx+4,504,84,PN_ALIGN_CENTER,sel?PN_UI_PAPER:2,sel);
    }
    pn_w_round_fill(f,332,146,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"正文边距",344,163,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    if(s==PN_OK)s=draw_global_margin_box(font,f,"上边距",pn_style_margin_top(st),332,182,198,122);
    if(s==PN_OK)s=draw_global_margin_box(font,f,"下边距",pn_style_margin_bottom(st),546,182,198,122);
    if(s==PN_OK)s=draw_global_margin_box(font,f,"左边距",pn_style_margin_left(st),332,322,198,122);
    if(s==PN_OK)s=draw_global_margin_box(font,f,"右边距",pn_style_margin_right(st),546,322,198,122);
    pn_w_round_fill(f,768,146,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"背景边距",780,163,240,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    if(s==PN_OK)s=draw_global_margin_box(font,f,"背景上",st->bg_margin_top,768,182,200,122);
    if(s==PN_OK)s=draw_global_margin_box(font,f,"背景下",st->bg_margin_bottom,984,182,200,122);
    if(s==PN_OK)s=draw_global_margin_box(font,f,"背景左",st->bg_margin_left,768,322,200,122);
    if(s==PN_OK)s=draw_global_margin_box(font,f,"背景右",st->bg_margin_right,984,322,200,122);
    if(s==PN_OK && *u->message)s=note(u,u->message,566);
    if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_button(font,f,"整页预览",332,596,852,72,PN_W_SELECTED);}
    return s;
}
static pn_status_t draw_global_margins(su_t *u){
    if(pn_ui_landscape())return draw_global_margins_landscape(u);
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    pn_status_t s=pn_w_reset_header(font,f,"< 返回","全局边距与栏位","重置边距");
    if(s==PN_OK)s=pn_font_size(font,24);
    const int px=44,py=138,pw=132,ph=222;
    pn_w_round_fill(f,px,py,pw,ph,8,PN_UI_PAPER);pn_w_round_stroke(f,px,py,pw,ph,8,2.0f,PN_UI_INK);
    if(st->background){
        pn_typeset_paper_diagram(f,st,px,py,pw,ph);
    }
    int tx=px+pn_style_margin_left(st)*pw/684,ty=py+pn_style_body_top(st)*ph/1216;
    int tw=pn_style_body_width(st)*pw/684,th=pn_style_body_height(st)*ph/1216;
    if(tw>4 && th>4){pn_w_outline(f,tx,ty,tw,th,1,PN_UI_INK);for(int ly=ty+12;ly<ty+th-8;ly+=14)pn_frame_rect(f,tx+6,ly,tw-12,2,8);}
    if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,f,"正文与阅读背景四周边距",204,196,448,PN_ALIGN_LEFT,PN_UI_INK,true);}
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,"支持分别精调正文与背景四向边距，自动保存为全局默认。",204,238,448,3,32,5,false);}
    if(s==PN_OK)s=pn_w_group(font,f,"正文边距",432);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"上边距",pn_style_margin_top(st),32,450);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"下边距",pn_style_margin_bottom(st),352,450);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"左边距",pn_style_margin_left(st),32,568);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"右边距",pn_style_margin_right(st),352,568);
    if(s==PN_OK)s=pn_w_group(font,f,"背景边距",714);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"背景上",st->bg_margin_top,32,732);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"背景下",st->bg_margin_bottom,352,732);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"背景左",st->bg_margin_left,32,850);
    if(s==PN_OK)s=draw_global_margin_cell(font,f,"背景右",st->bg_margin_right,352,850);
    if(s==PN_OK)s=pn_margin_step_bar(font,f,992,2,u->margin_step_mult);
    if(s==PN_OK){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_button(font,f,"整页预览",32,1086,620,80,PN_W_SELECTED);}
    if(s==PN_OK && *u->message)s=note(u,u->message,1194);
    return s;
}
static pn_status_t draw_global_chapter_cell(pn_font_t *font,pn_frame_t *f,const char *label,const char *val,bool choice,int x,int y){
    pn_w_round_stroke(f,x,y,300,108,12,1.5f,9);
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+14,y+28,272,PN_ALIGN_CENTER,5,false);
    pn_w_round_fill(f,x+8,y+36,82,64,10,PN_UI_SURFACE);pn_w_round_stroke(f,x+8,y+36,82,64,10,1.5f,9);
    pn_w_icon(f,choice?PN_ICON_BACK:PN_ICON_MINUS,x+36,y+55,26,PN_UI_INK);
    pn_w_round_fill(f,x+210,y+36,82,64,10,PN_UI_SURFACE);pn_w_round_stroke(f,x+210,y+36,82,64,10,1.5f,9);
    pn_w_icon(f,choice?PN_ICON_CHEVRON:PN_ICON_PLUS,x+238,y+55,26,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,f,val,x+90,y+77,120,PN_ALIGN_CENTER,PN_UI_INK,true);
    return s;
}
static pn_status_t draw_global_quote(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    pn_status_t s=pn_w_reset_header(font,f,"< 返回","全局引号格式","恢复默认");
    if(s==PN_OK)s=pn_font_size(font,24);
    bool enabled=(st->quote_flags&PN_STYLE_QUOTE_ENABLED)!=0;
    int px=enabled && st->quote_scale_percent?(26*st->quote_scale_percent+50)/100:26;
    char value[24];
    if(st->quote_scale_percent)snprintf(value,sizeof value,"%u%%",(unsigned)st->quote_scale_percent);
    else snprintf(value,sizeof value,"跟随正文");
    if(pn_ui_landscape()){
        // 横屏双栏：左预览与说明+整页预览，右 2×2 步进格+引号字体。/ Landscape 2-column quote style editor.
        pn_w_round_fill(f,32,152,516,196,14,PN_UI_PAPER);pn_w_round_stroke(f,32,152,516,196,14,1.5f,9);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"窗边传来一句轻声问候。",54,216,472,PN_ALIGN_LEFT,PN_UI_INK,false);
        if(s==PN_OK)s=pn_font_size(font,px);
        if(s==PN_OK)s=pn_w_text_slant_ex(font,f,"“今天也读几页吧。”",54,284,472,PN_ALIGN_LEFT,PN_UI_INK,
            enabled && (st->quote_flags&PN_STYLE_QUOTE_BOLD),enabled && (st->quote_flags&PN_STYLE_QUOTE_ITALIC));
        pn_w_round_fill(f,32,370,516,120,14,PN_UI_SURFACE);pn_w_round_stroke(f,32,370,516,120,14,1.0f,12);
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,*u->message?u->message:"支持跨段的中英文双引号，以及 EPUB 标注的引用。",52,416,476,3u,32,4,false);}
        if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_button(font,f,"整页预览",32,576,516,76,PN_W_SELECTED);}
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"引号格式",enabled?"开启":"关闭",true,572,152);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"相对字号",value,false,884,152);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"加粗",st->quote_flags&PN_STYLE_QUOTE_BOLD?"开启":"关闭",true,572,276);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"斜体",st->quote_flags&PN_STYLE_QUOTE_ITALIC?"开启":"关闭",true,884,276);
        if(s==PN_OK)s=pn_style_font_entry(font,f,"引号字体",u->style_font_picker.labels[1],572,400);
        return s;
    }
    pn_w_round_stroke(f,32,138,620,168,14,1.5f,9);
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_text_ex(font,f,"窗边传来一句轻声问候。",56,194,568,PN_ALIGN_LEFT,PN_UI_INK,false);
    if(s==PN_OK)s=pn_font_size(font,px);
    if(s==PN_OK)s=pn_w_text_slant_ex(font,f,"“今天也读几页吧。”",56,260,568,PN_ALIGN_LEFT,PN_UI_INK,
        enabled && (st->quote_flags&PN_STYLE_QUOTE_BOLD),enabled && (st->quote_flags&PN_STYLE_QUOTE_ITALIC));
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"引号格式",enabled?"开启":"关闭",true,32,356);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"相对字号",value,false,352,356);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"加粗",st->quote_flags&PN_STYLE_QUOTE_BOLD?"开启":"关闭",true,32,482);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"斜体",st->quote_flags&PN_STYLE_QUOTE_ITALIC?"开启":"关闭",true,352,482);
    if(s==PN_OK)s=pn_style_font_entry(font,f,"引号字体",u->style_font_picker.labels[1],32,608);
    if(s==PN_OK)s=note(u,"适用于中英文跨段双引号及 EPUB 引用。",792);
    if(s==PN_OK && *u->message)s=note(u,u->message,1040);
    if(s==PN_OK){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_button(font,f,"整页预览",32,1086,620,80,PN_W_SELECTED);}
    return s;
}
static pn_status_t draw_global_chapter(su_t *u){
    static const char *const aligns[4]={"跟随原文","左对齐","居中","右对齐"};
    static const char *const gaps[4]={"默认","紧凑","宽松","宽敞"};
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    if(u->chapter_gallery){
        pn_status_t shown=pn_chapter_gallery(font,f,st,u->chapter_gallery_page);
        if(shown==PN_OK && *u->message)shown=note(u,u->message,pn_ui_landscape()?582:1068);
        return shown;
    }
    pn_status_t s=pn_w_reset_header(font,f,"< 返回","全局章节标题","恢复默认");
    if(s==PN_OK)s=pn_font_size(font,24);
    int bpx=24,cscale=pn_style_chapter_scale(st);
    int cpx=(bpx*cscale+50)/100;if(cpx<22)cpx=22;if(cpx>40)cpx=40;
    char val[32];
    if(st->chapter_scale_percent)snprintf(val,sizeof val,"%u%%",(unsigned)st->chapter_scale_percent);
    else snprintf(val,sizeof val,"默认");
    if(pn_ui_landscape()){
        // 横屏双栏：左实时章节预览与说明，右 7 项调节格+整页预览。/ Landscape 2-column chapter heading editor.
        const int px=32,py=152,pw=516,ph=240;
        pn_w_round_fill(f,px,py,pw,ph,14,PN_UI_PAPER);pn_w_round_stroke(f,px,py,pw,ph,14,1.5f,9);
        int sample_height=0;
        if(s==PN_OK)s=pn_chapter_sample(font,f,st,px+20,py+18,pw-40,cpx,ph-28,false,&sample_height);
        int body_y=py+18+sample_height+bpx+(st->chapter_gap==1?4:st->chapter_gap==2?16:st->chapter_gap==3?24:10);
        if(s==PN_OK)s=pn_font_size(font,bpx);
        if(s==PN_OK && body_y<=py+ph-14)s=pn_w_text_ex(font,f,"    字与字之间，留出恰好的距离。",px+20,body_y,pw-40,PN_ALIGN_LEFT,PN_UI_INK,false);
        if(s==PN_OK && body_y<=py+ph-14 && st->reading_line){
            bool follow=st->reading_line_follow!=0;int thick=pn_style_guide_thickness(st);
            int text_w=0,ind_w=0;(void)pn_w_text_width(font,"字与字之间，留出恰好的距离。",&text_w);(void)pn_w_text_width(font,"    ",&ind_w);
            int gx0=px+20+(follow?ind_w:0),gw=follow?text_w:(pw-40);
            int gy=body_y+(follow?6:10)+st->reading_line_offset/2;
            if(gy>py+20 && gy<py+ph-14)pn_typeset_preview_guide(f,st->reading_line,st->reading_line_shade,gx0,gw,gy,thick,st->reading_line_dash,st->reading_line_gap,st->pixels,follow);
        }
        pn_w_round_fill(f,32,414,516,134,14,PN_UI_SURFACE);pn_w_round_stroke(f,32,414,516,134,14,1.0f,12);
        if(s==PN_OK){s=pn_font_size(font,20);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,*u->message?u->message:"点按右侧「标题样式 · 图选」中间标签可打开 20 款章节艺术图览，点两侧箭头逐款切换。",52,456,476,3u,30,4,false);}
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节字号",val,false,572,152);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节对齐",aligns[st->chapter_align<4?st->chapter_align:0],true,884,152);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节加粗",st->chapter_bold?"加粗":"跟随正文",true,572,276);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节段距",gaps[st->chapter_gap<4?st->chapter_gap:0],true,884,276);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"标题样式 · 图选",pn_chapter_name(st->chapter_style),true,572,400);
        if(s==PN_OK)s=pn_style_font_entry(font,f,"标题字体",u->style_font_picker.labels[0],884,400);
        if(s==PN_OK)s=draw_global_chapter_cell(font,f,"标题斜体",st->chapter_italic?"开启":"关闭",true,572,524);
        if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_button(font,f,"整页预览",884,540,300,80,PN_W_SELECTED);}
        return s;
    }
    const int px=32,py=138,pw=620,ph=168;
    pn_w_round_fill(f,px,py,pw,ph,14,PN_UI_PAPER);pn_w_round_stroke(f,px,py,pw,ph,14,1.5f,9);
    int sample_height=0;
    if(s==PN_OK)s=pn_chapter_sample(font,f,st,px+20,py+14,pw-40,cpx,ph-20,false,&sample_height);
    int body_y=py+14+sample_height+bpx+(st->chapter_gap==1?4:st->chapter_gap==2?16:st->chapter_gap==3?24:10);
    if(s==PN_OK)s=pn_font_size(font,bpx);
    if(s==PN_OK && body_y<=py+ph-12)s=pn_w_text_ex(font,f,"    字与字之间，留出恰好的距离。",px+20,body_y,pw-40,PN_ALIGN_LEFT,PN_UI_INK,false);
    if(s==PN_OK && body_y<=py+ph-12 && st->reading_line){
        bool follow=st->reading_line_follow!=0;int thick=pn_style_guide_thickness(st);
        int text_w=0,ind_w=0;(void)pn_w_text_width(font,"字与字之间，留出恰好的距离。",&text_w);(void)pn_w_text_width(font,"    ",&ind_w);
        int gx0=px+20+(follow?ind_w:0),gw=follow?text_w:(pw-40);
        int gy=body_y+(follow?6:10)+st->reading_line_offset/2;
        if(gy>py+20 && gy<py+ph-38)pn_typeset_preview_guide(f,st->reading_line,st->reading_line_shade,gx0,gw,gy,thick,st->reading_line_dash,st->reading_line_gap,st->pixels,follow);
    }
    if(s==PN_OK)s=pn_w_group(font,f,"章节标题",340);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节字号",val,false,32,356);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节对齐",aligns[st->chapter_align<4?st->chapter_align:0],true,352,356);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节加粗",st->chapter_bold?"加粗":"跟随正文",true,32,482);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"章节段距",gaps[st->chapter_gap<4?st->chapter_gap:0],true,352,482);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"标题样式 · 图选",pn_chapter_name(st->chapter_style),true,32,608);
    if(s==PN_OK)s=pn_style_font_entry(font,f,"标题字体",u->style_font_picker.labels[0],352,608);
    if(s==PN_OK)s=draw_global_chapter_cell(font,f,"标题斜体",st->chapter_italic?"开启":"关闭",true,32,728);
    if(s==PN_OK){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_button(font,f,"整页预览",32,1086,620,80,PN_W_SELECTED);}
    if(s==PN_OK && *u->message)s=note(u,u->message,980);
    return s;
}
/* 全局排版 1:1 样页绘制（供「整页预览」与半屏「全局阅读线微调」共用，纯绘制零额外内存）。
 * 1:1 global typesetting sample page renderer shared by Full-Screen Preview and Half-Screen Guide Micro-Editor (pure draw, zero extra RAM). */
static void close_sample_body(su_t *u){
    (void)pn_font_asset_close(&u->sample_body);
    (void)pn_font_asset_close(&u->sample_fallback);
}
static pn_status_t sample_asset(su_t *u,pn_font_asset_t *asset,const pn_font_reference_t *ref,const pn_media_lease_t *lease){
    if(ref->kind!=PN_FONT_FILE)return PN_OK;
    pn_font_reference_t actual;
    pn_status_t s=pn_font_asset_open(asset,u->pool,u->style_font_picker.images,lease,ref->path,ref->size,u->global_style.pixels);
    if(s==PN_OK)s=pn_font_asset_details(asset,&actual,NULL);
    if(s==PN_OK && memcmp(&actual.identity,&ref->identity,sizeof actual.identity))s=PN_STALE_JOB;
    if(s==PN_IO || s==PN_STALE_JOB || s==PN_CORRUPT || s==PN_UNSUPPORTED){
        (void)pn_font_asset_close(asset);snprintf(u->message,sizeof u->message,"所选字体不可用，样页使用备用字体");return PN_OK;
    }
    return s;
}
static pn_status_t prepare_global_sample_faces(su_t *u,bool body){
    pn_style_font_picker_t *picker=&u->style_font_picker;
    if(!picker->images || !u->state)return PN_OK;
    pn_media_lease_t state_lease,media_lease;
    pn_status_t s=pn_media_acquire(u->state,PN_MEDIA_READ,&state_lease);
    if(s!=PN_OK)return s;
    s=pn_media_acquire(picker->images,PN_MEDIA_READ,&media_lease);
    if(s==PN_OK){
        if(body){
            close_sample_body(u);
            pn_font_preferences_t prefs={0};
            pn_journal_files_t files;pn_journal_io_t io;
            s=pn_font_preferences_files(&files,u->state,&state_lease,u->dir,NULL,&io);
            if(s==PN_OK)s=pn_font_preferences_load(&io,u->pool,NULL,&prefs);
            if(s==PN_EMPTY)s=PN_OK;
            if(s==PN_OK)s=sample_asset(u,&u->sample_body,&prefs.primary,&media_lease);
            if(s==PN_OK)s=sample_asset(u,&u->sample_fallback,&prefs.fallback,&media_lease);
            if(s!=PN_OK)close_sample_body(u);
        }else{
            s=pn_style_fonts_prepare(&u->sample_faces,&u->global_style,u->pool,picker->images,&media_lease,u->state,&state_lease,u->dir);
            if(s!=PN_OK)pn_style_fonts_close(&u->sample_faces);
        }
        (void)pn_media_release(picker->images,&media_lease);
    }
    (void)pn_media_release(u->state,&state_lease);
    return s;
}
/// 在控制路径完整校验并准备底图，绘制仅使用内存。/ Validate and prepare paper on the control path, keeping rendering memory-only.
static pn_status_t prepare_global_paper(su_t *u,const pn_style_t *style,pn_paper_t *paper){
    if(style->background!=PN_READING_BACKGROUND_EXTERNAL)return PN_OK;
    if(!u->wallpaper_media || !u->wallpaper_media->available)return PN_STALE_MEDIA;
    pn_media_lease_t lease;
    pn_status_t status=pn_media_acquire(u->wallpaper_media,PN_MEDIA_READ,&lease);
    if(status==PN_OK){
        status=pn_paper_open(paper,u->pool,u->wallpaper_media,&lease,style);
        (void)pn_media_release(u->wallpaper_media,&lease);
    }
    return status;
}
static pn_status_t draw_global_sample_page(pn_settings_ui_t *ui,su_t *u,int clip_y_max,bool full_preview){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    pn_font_t *body=pn_font_asset_font(&u->sample_body);
    if(!body)body=font;
    bool ui_sizes=font->interface_text;font->interface_text=false;
    pn_font_t *prior_fallback=pn_w_reading_fallback(pn_font_asset_font(&u->sample_fallback));
    int orig_px=font->pixels,orig_w=pn_font_weight_level(font),orig_c=pn_font_clarity_level(font);
    pn_status_t s=PN_OK;
    if((st->vertical && !st->background) || (st->background && (full_preview || st->background!=PN_READING_BACKGROUND_EXTERNAL))){
        int height=clip_y_max<H?clip_y_max:H;
        if(height>0)s=pn_paper_region_style(&u->sample_paper,st,f,0,height);
    }
    int left=pn_style_margin_left(st),bw=pn_style_body_width(st);
    if(!full_preview && pn_ui_landscape() && bw>520)bw=520;
    int top=pn_style_body_top(st),bottom=top+pn_style_body_height(st);
    if(bottom>clip_y_max-8)bottom=clip_y_max-8;
    int pill_y=H-78;
    pn_viewport_plan_t plan={0};
    if(full_preview){
        if(pn_landscape_dual_active())pn_viewport_plan_build(st,&plan);
        const pn_status_bar_prefs_t *sb=&ui->status_bar;
        bool has_bottom=!st->hide_bars && (!sb->enabled || sb->position==PN_SBAR_POS_DUAL || sb->position==PN_SBAR_POS_BOTTOM);
        if(has_bottom && !sb->enabled)pill_y=H-152;
        else if(has_bottom && sb->bottom_margin_px<78){
            int progress_h=sb->progress_bar==PN_SBAR_PROG_OFF?0:6;
            pill_y=H-sb->bottom_margin_px-pn_status_bar_text_height(sb->font_px)-progress_h-64;
            if(pill_y>H-152)pill_y=H-152;
        }
        if(bottom>pill_y-16)bottom=pill_y-16;
    }
    if(!full_preview && !st->vertical && top<12)top=12;
    int y=top;
    // 1:1 章节标题 / 1:1 chapter heading.
    int bpx=(int)st->pixels;if(bpx<28)bpx=28;if(bpx>PN_STYLE_BODY_MAX_PIXELS)bpx=PN_STYLE_BODY_MAX_PIXELS;
    int cpx=(bpx*pn_style_chapter_scale(st)+50)/100;if(cpx<24)cpx=24;if(cpx>84)cpx=84;
    if(st->vertical){
        bool use_rails=pn_style_uses_side_rails(st);
        pn_reading_rails_t rails=use_rails?pn_reading_rails(st,ui->status_bar):(pn_reading_rails_t){0};
        if(full_preview && s==PN_OK && use_rails){
            pn_reader_bar_info_t sample={.chapter="第三章 山中来信",.book="全局排版示例",.section="3/12",.book_basis=4200,.chapter_basis=2500,.chapter_page=2,.chapter_pages=8};
            pn_w_status_snapshot_t status={.clock="12:00",.battery=76};
            s=pn_reading_rails_draw(u->pool,font,body,f,st,ui->status_bar,&sample,&status,&u->sample_paper,false);
        }
        int right=left+bw-rails.right;left+=rails.left;
        if(plan.dual)left=plan.panes[0].x;
        if(st->chapter_style && s==PN_OK && bottom-top>cpx*5 && right-left>2*cpx){
            int length=bottom-top,span=right-left;
            pn_frame_t v={f->pixels+top*f->stride+left/2,span,length,f->stride};
            pn_chapter_insets_t in=pn_chapter_insets(st->chapter_style,length);
            int band=cpx+12+in.top+in.bottom;
            if(band<span){
                int start=in.left,room=length-in.left-in.right;
                int text_len=4*cpx;
                if(st->chapter_align==2)start+=(room-text_len)/2;
                if(st->chapter_align==3)start+=room-text_len;
                pn_chapter_span_t title={.left=start,.right=start+text_len,.first_baseline=in.top+cpx,.first_pixels=cpx,.label="三"};
                s=pn_chapter_flow_draw(u->pool,font,&v,true,st->chapter_style,0,length,band,title,true,5);
                if(s==PN_OK)s=pn_font_size(body,cpx);
                const char *glyphs[]={"山","中","来","信"};
                int reverse=pn_chapter_reverse_width(st->chapter_style,length);
                for(int i=0;i<4 && s==PN_OK;i++)s=pn_w_text_slant_ex(body,&v,glyphs[i],span-in.top-cpx,start+i*cpx+cpx*7/8,cpx,PN_ALIGN_CENTER,start+i*cpx<reverse?15:0,st->chapter_bold,st->chapter_italic);
                right-=band+cpx/4;
            }
        }
        if(s==PN_OK)s=pn_font_size(body,bpx);
        if(s==PN_OK)s=pn_font_weight(body,st->weight);
        if(s==PN_OK)s=pn_font_clarity(body,st->clarity);
        if(s==PN_OK)s=pn_typeset_preview_columns(body,f,"字与字之间，留出恰好的距离。让阅读回到舒适，把时间留给文字。\n清风拂过窗棂，书页轻翻。",left,top,right,bottom,bpx*st->line_percent/100,bpx+bpx*st->tracking_percent/100,bpx*st->indent_em,st);
        if(s==PN_OK && plan.dual)s=pn_typeset_preview_columns(body,f,"山高月小，水落石出。\n开卷有益，静以修身，淡泊明志。",plan.panes[1].x,top,plan.gutter_x,bottom,bpx*st->line_percent/100,bpx+bpx*st->tracking_percent/100,bpx*st->indent_em,st);
    }else{
    int title_height=0;
    if(s==PN_OK && y+cpx<bottom){
        int cw=(st->chapter_bold)?(pn_style_bold_weight(st->weight)):st->weight;
        pn_font_t *heading=pn_font_asset_font(&u->sample_faces.assets[0]);
        pn_w_font_scope_t scope={0};
        if(heading)s=pn_w_font_scope_begin(&scope,u->pool,font);
        else heading=body;
        if(s==PN_OK)s=pn_font_size(heading,cpx);
        if(s==PN_OK)s=pn_font_weight(heading,cw);
        if(s==PN_OK)s=pn_font_clarity(heading,st->clarity);
        if(s==PN_OK)s=pn_chapter_sample(heading,f,st,left,y,bw,cpx,bottom-y,false,&title_height);
        pn_w_font_scope_end(&scope);
        int cgap=st->chapter_gap==1?(cpx/4):st->chapter_gap==2?(cpx*3/4):st->chapter_gap==3?cpx:(cpx/2);
        if(title_height)y+=title_height+cgap+bpx/4;
    }
    if(s==PN_OK && full_preview && (st->quote_flags&PN_STYLE_QUOTE_ENABLED)){
        int qpx=pn_style_quote_pixels(st);
        if(y+qpx<bottom){
            pn_font_t *quote=pn_font_asset_font(&u->sample_faces.assets[1]);
            pn_w_font_scope_t scope={0};
            if(quote)s=pn_w_font_scope_begin(&scope,u->pool,font);
            else quote=body;
            if(s==PN_OK)s=pn_font_size(quote,qpx);
            if(s==PN_OK)s=pn_font_weight(quote,st->weight);
            if(s==PN_OK)s=pn_font_clarity(quote,st->clarity);
            if(s==PN_OK)s=pn_w_text_slant_ex(quote,f,"“今天也读几页吧。”",left,y+qpx,bw,PN_ALIGN_LEFT,PN_UI_INK,
                (st->quote_flags&PN_STYLE_QUOTE_BOLD)!=0,(st->quote_flags&PN_STYLE_QUOTE_ITALIC)!=0);
            pn_w_font_scope_end(&scope);
            y+=qpx+bpx/2;
        }
    }
    // 1:1 多段正文与全参数阅读线 / 1:1 multi-paragraph sample prose and full-parameter reading lines.
    static const char *const paras[4]={
        "字与字之间，留出恰好的距离。让阅读回到舒适，把时间留给文字。在柔和的墨水屏上，每一行文字都像印在纸页上一样安静沉稳。",
        "调整行距、段距与四周边距时，页面留白会随之舒展。若开启阅读线，你可以微调虚线与点线的长度、间隔、粗细与深浅，让视线自然过渡到下一行。",
        "清风拂过窗棂，书页轻翻。无论是长篇小说还是随笔散文，合适的字号与字重总能减轻久读的疲惫，让思绪随文字自由远行。",
        "此处展示的是全局默认排版的真实比例效果，保存后对所有未单独定制的书籍自动生效。"
    };
    if(s==PN_OK){
        s=pn_font_size(body,bpx);
        if(s==PN_OK)(void)pn_font_weight(body,st->weight);
        if(s==PN_OK)(void)pn_font_clarity(body,st->clarity);
        int ascent=bpx*4/5,descent=bpx/5;(void)pn_font_vertical(body,&ascent,&descent);
        int pitch=(bpx*(int)st->line_percent+99)/100;if(pitch<ascent+descent)pitch=ascent+descent;
        int gap=pitch-ascent-descent;if(gap<0)gap=0;
        int para_gap=bpx*(int)st->gap_percent/100;
        int indent=bpx*(int)st->indent_em;
        int tracking=bpx*64*(int)st->tracking_percent/100;
        bool follow=st->reading_line_follow!=0;
        int thick=pn_style_guide_thickness(st);
        int body_y=y;
        for(unsigned pi=0;pi<4 && s==PN_OK;pi++){
            if(plan.dual && pi%2==0){
                left=plan.panes[pi/2].x;bw=plan.panes[pi/2].w;y=body_y;
            }
            if(y+ascent>=bottom)continue;
            int avail=bottom-(y+ascent);
            unsigned max_lines=(unsigned)(avail/pitch)+1u;
            if(max_lines<1u)break;
            unsigned used=0;
            s=pn_w_text_flow(body,f,paras[pi],left,y+ascent,bw,max_lines,pitch,indent,tracking,&used);
            if(s==PN_OK && st->reading_line && used){
                for(unsigned li=0;li<used;li++){
                    int gx0=left+((follow && li==0)?indent:0);
                    int gw=bw-((follow && li==0)?indent:0);
                    if(follow && li+1==used && used>1)gw=gw*2/3;
                    int gy=y+ascent+(int)li*pitch+descent+(follow?(bpx>=36?bpx/12:3):gap/2)+st->reading_line_offset;
                    if(gy>=top && gy<clip_y_max-2 && gw>0)pn_typeset_preview_guide(f,st->reading_line,st->reading_line_shade,gx0,gw,gy,thick,st->reading_line_dash,st->reading_line_gap,bpx,follow);
                }
            }
            if(!used)break;
            y+=(int)used*pitch+para_gap;
        }
        y=body_y;
    }
    }
    if(s==PN_OK && plan.dual){
        plan.body.h=bottom-plan.body.y;
        pn_viewport_draw_divider(f,&plan,y);
    }
    (void)pn_font_weight(font,orig_w);(void)pn_font_clarity(font,orig_c);
    pn_w_reading_fallback(prior_fallback);
    // 全屏预览叠画状态栏/经典页脚与退出提示胶囊 / Full-screen preview paints status bar / classic footer and tap-to-return pill.
    if(s==PN_OK && full_preview){
        const pn_status_bar_prefs_t *sb=&ui->status_bar;
        if(!st->hide_bars && !st->vertical){
            if(sb->enabled){
                pn_reader_bar_info_t sample={.chapter="第一章 拾起阅读",.book="全局排版示例",.section="1/12",
                    .book_basis=4200,.chapter_basis=6800,.chapter_page=3,.chapter_pages=8};
                pn_w_status_snapshot_t live={.clock="12:00",.battery=76};
                s=pn_sbar_horizontal(font,f,sb,&sample,&live);
            }else{
                int left=PN_UI_MARGIN+sb->bottom_left_px,right=W-PN_UI_MARGIN-sb->bottom_right_px;
                int top_right=W-PN_UI_MARGIN-sb->top_right_px;
                int top_x=top_right-242,top_left=PN_UI_MARGIN+sb->top_left_px;
                if(top_x<top_left)top_x=top_left;
                pn_w_battery_status(f,top_right-32,6,32,18,76,false,PN_UI_MUTED);
                s=pn_font_size(font,20);
                if(s==PN_OK)s=pn_w_text_ex(font,f,"12:00   76%",top_x,24,top_right-40-top_x,PN_ALIGN_RIGHT,PN_UI_MUTED,false);
                int track=right-left,fill=track*42/100;
                int bar_y=H-78;
                pn_w_round_fill(f,left,bar_y,track,4,2,10);
                pn_w_round_fill(f,left,bar_y,fill,4,2,PN_UI_INK);
                pn_w_dot(f,(float)(left+fill),(float)(bar_y+2),7.0f,PN_UI_INK);
                int fpx=pn_style_footer_pixels(st);
                if(s==PN_OK)s=pn_font_size(font,fpx);
                const char *fl=st->footer_title_mode==1?"第一章 拾起阅读":st->footer_title_mode==2?"全局排版示例":st->footer_title_mode==3?"":"第 1/12 节";
                int base=H-24+(fpx-26)/3;
                if(s==PN_OK && *fl)s=pn_w_text(font,f,fl,left,base,track-140,PN_ALIGN_LEFT);
                if(s==PN_OK)s=pn_w_text(font,f,"42%",right-140,base,140,PN_ALIGN_RIGHT);
            }
        }
        int pill_x=(W-440)/2;
        pn_w_round_fill(f,pill_x,pill_y,440,52,26,PN_UI_PAPER);
        pn_w_round_stroke(f,pill_x,pill_y,440,52,26,2.0f,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"全局排版全屏预览 · 轻点任意处返回",pill_x+12,pill_y+34,416,PN_ALIGN_CENTER,PN_UI_INK,true);}
    }
    pn_status_t r=pn_font_size(font,orig_px);font->interface_text=ui_sizes;return s==PN_OK?r:s;
}
#define GG_SHEET_Y 616
#define GG_STYLE_Y 698
#define GG_STYLE_H 82
#define GG_ROW0_Y 796
#define GG_ROW_H 106
#define GG_ROW_PITCH 120
static pn_status_t draw_global_guide_stepper(pn_font_t *font,pn_frame_t *f,const char *label,const char *value,bool choice,bool dimmed,int x,int y){
    pn_w_round_fill(f,x,y,300,GG_ROW_H,12,PN_UI_PAPER);
    pn_w_round_stroke(f,x,y,300,GG_ROW_H,12,1.5f,dimmed?11:8);
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,f,label,x+12,y+28,276,PN_ALIGN_CENTER,dimmed?9:PN_UI_MUTED,false);
    int by=y+36,lx=x+8,rx=x+300-8-82;
    pn_w_round_fill(f,lx,by,82,62,10,dimmed?14:PN_UI_SELECT);
    pn_w_round_stroke(f,lx,by,82,62,10,1.0f,dimmed?11:PN_UI_INK);
    pn_w_icon(f,choice?PN_ICON_BACK:PN_ICON_MINUS,lx+28,by+18,26,dimmed?9:PN_UI_INK);
    pn_w_round_fill(f,rx,by,82,62,10,dimmed?14:PN_UI_SELECT);
    pn_w_round_stroke(f,rx,by,82,62,10,1.0f,dimmed?11:PN_UI_INK);
    pn_w_icon(f,choice?PN_ICON_CHEVRON:PN_ICON_PLUS,rx+28,by+18,26,dimmed?9:PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,f,value,lx+82,by+41,rx-(lx+82),PN_ALIGN_CENTER,dimmed?9:PN_UI_INK,!dimmed);
    return s;
}
static pn_status_t draw_global_guide(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    static const unsigned style_vals[4]={0,3,1,2};
    static const char *const style_labels[4]={"关闭","实线","虚线","点线"};
    static const char *const shades[4]={"浅","中","深","黑"};
    char val[32];
    bool off=!pn_typeset_guide_enabled(st,0);
    bool dash_active=pn_typeset_guide_enabled(st,1);
    if(pn_ui_landscape()){
        // 横屏分栏：左半 1:1 实时样页，右半 648px 完整控制面板。/ Landscape split: left live 1:1 sample, right control panel.
        pn_status_t s=draw_global_sample_page(ui,u,H,false);
        int orig=font->pixels;
        const int px=568;
        pn_frame_rect(f,px,0,W-px,H,PN_UI_PAPER);
        pn_frame_rect(f,px,0,2,H,PN_UI_INK);
        pn_w_icon(f,PN_ICON_BACK,px+20,24,28,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,25);if(s==PN_OK)s=pn_w_text_ex(font,f,"返回",px+52,48,88,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
        if(s==PN_OK){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_text_ex(font,f,"全局阅读线微调",px+144,49,360,PN_ALIGN_CENTER,PN_UI_INK,true);}
        pn_w_round_stroke(f,1092,16,104,48,12,1.5f,PN_UI_INK);
        if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,f,"重置",1092,48,104,PN_ALIGN_CENTER,PN_UI_INK,true);}
        pn_frame_rect(f,px+20,76,W-px-40,1,12);
        for(unsigned i=0;i<4 && s==PN_OK;i++){
            int sx=588+(int)i*156,sw=144,sy=94,sh=78;
            bool active=st->reading_line==style_vals[i];
            pn_w_round_fill(f,sx,sy,sw,sh,12,active?PN_UI_INK:PN_UI_PAPER);
            pn_w_round_stroke(f,sx,sy,sw,sh,12,active?2.0f:1.5f,active?PN_UI_INK:8);
            uint8_t lc=active?PN_UI_PAPER:PN_UI_INK;
            int ly=sy+22;
            if(style_vals[i]==3)pn_frame_rect(f,sx+22,ly,sw-44,2,lc);
            else if(style_vals[i]==1){for(int dx=sx+20;dx<sx+sw-20;dx+=18){int seg=10;if(dx+seg>sx+sw-20)seg=sx+sw-20-dx;pn_frame_rect(f,dx,ly,seg,2,lc);}}
            else if(style_vals[i]==2){for(int dx=sx+22;dx<sx+sw-22;dx+=10)pn_frame_rect(f,dx,ly,3,2,lc);}
            else pn_frame_rect(f,sx+50,ly,sw-100,2,active?12:10);
            s=pn_font_size(font,23);
            if(s==PN_OK)s=pn_w_text_ex(font,f,style_labels[i],sx+6,sy+60,sw-12,PN_ALIGN_CENTER,active?PN_UI_PAPER:PN_UI_INK,active);
        }
        snprintf(val,sizeof val,"%d px",pn_style_guide_thickness(st));
        if(s==PN_OK)s=draw_global_guide_stepper(font,f,"粗细",val,false,off,588,188);
        if(s==PN_OK)s=draw_global_guide_stepper(font,f,"深浅",shades[st->reading_line_shade<4?st->reading_line_shade:0],true,off,900,188);
        snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_dash(st));
        if(s==PN_OK)s=draw_global_guide_stepper(font,f,"线段长度",val,false,!dash_active,588,308);
        snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_gap(st));
        if(s==PN_OK)s=draw_global_guide_stepper(font,f,"线段间隔",val,false,!dash_active,900,308);
        snprintf(val,sizeof val,"%+d px",(int)st->reading_line_offset);
        if(s==PN_OK)s=draw_global_guide_stepper(font,f,"上下偏移",val,false,off,588,428);
        if(s==PN_OK)s=draw_global_guide_stepper(font,f,"对齐范围",st->reading_line_follow?"跟随字体":"通栏固定",true,off,900,428);
        if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,f,*u->message?u->message:"点左侧样页全屏预览 · 所有微调自动保存",588,588,612,PN_ALIGN_CENTER,*u->message?PN_UI_INK:PN_UI_MUTED,*u->message!=0);}
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    pn_status_t s=draw_global_sample_page(ui,u,GG_SHEET_Y,false);
    int orig=font->pixels;
    pn_frame_rect(f,0,GG_SHEET_Y,W,H-GG_SHEET_Y,PN_UI_PAPER);
    pn_frame_rect(f,0,GG_SHEET_Y,W,2,PN_UI_INK);
    pn_w_icon(f,PN_ICON_BACK,32,GG_SHEET_Y+24,28,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,26);if(s==PN_OK)s=pn_w_text_ex(font,f,"返回",64,GG_SHEET_Y+48,96,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    if(s==PN_OK){s=pn_font_size(font,30);if(s==PN_OK)s=pn_w_text_ex(font,f,"全局阅读线微调",170,GG_SHEET_Y+50,344,PN_ALIGN_CENTER,PN_UI_INK,true);}
    pn_w_round_stroke(f,548,GG_SHEET_Y+16,104,48,12,1.5f,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,f,"重置",548,GG_SHEET_Y+48,104,PN_ALIGN_CENTER,PN_UI_INK,true);}
    pn_frame_rect(f,32,GG_SHEET_Y+76,620,1,12);
    for(unsigned i=0;i<4 && s==PN_OK;i++){
        int sx=32+(int)i*158,sw=146;
        bool active=st->reading_line==style_vals[i];
        pn_w_round_fill(f,sx,GG_STYLE_Y,sw,GG_STYLE_H,12,active?PN_UI_INK:PN_UI_PAPER);
        pn_w_round_stroke(f,sx,GG_STYLE_Y,sw,GG_STYLE_H,12,active?2.0f:1.5f,active?PN_UI_INK:8);
        uint8_t lc=active?PN_UI_PAPER:PN_UI_INK;
        int ly=GG_STYLE_Y+24;
        if(style_vals[i]==3)pn_frame_rect(f,sx+24,ly,sw-48,2,lc);
        else if(style_vals[i]==1){for(int dx=sx+22;dx<sx+sw-22;dx+=18){int seg=10;if(dx+seg>sx+sw-22)seg=sx+sw-22-dx;pn_frame_rect(f,dx,ly,seg,2,lc);}}
        else if(style_vals[i]==2){for(int dx=sx+24;dx<sx+sw-24;dx+=10)pn_frame_rect(f,dx,ly,3,2,lc);}
        else pn_frame_rect(f,sx+54,ly,sw-108,2,active?12:10);
        s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_text_ex(font,f,style_labels[i],sx+6,GG_STYLE_Y+64,sw-12,PN_ALIGN_CENTER,active?PN_UI_PAPER:PN_UI_INK,active);
    }
    snprintf(val,sizeof val,"%d px",pn_style_guide_thickness(st));
    if(s==PN_OK)s=draw_global_guide_stepper(font,f,"粗细",val,false,off,32,GG_ROW0_Y);
    if(s==PN_OK)s=draw_global_guide_stepper(font,f,"深浅",shades[st->reading_line_shade<4?st->reading_line_shade:0],true,off,352,GG_ROW0_Y);
    snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_dash(st));
    if(s==PN_OK)s=draw_global_guide_stepper(font,f,"线段长度",val,false,!dash_active,32,GG_ROW0_Y+GG_ROW_PITCH);
    snprintf(val,sizeof val,"%u px",(unsigned)pn_style_guide_gap(st));
    if(s==PN_OK)s=draw_global_guide_stepper(font,f,"线段间隔",val,false,!dash_active,352,GG_ROW0_Y+GG_ROW_PITCH);
    snprintf(val,sizeof val,"%+d px",(int)st->reading_line_offset);
    if(s==PN_OK)s=draw_global_guide_stepper(font,f,"上下偏移",val,false,off,32,GG_ROW0_Y+GG_ROW_PITCH*2);
    if(s==PN_OK)s=draw_global_guide_stepper(font,f,"对齐范围",st->reading_line_follow?"跟随字体":"通栏固定",true,off,352,GG_ROW0_Y+GG_ROW_PITCH*2);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,*u->message?u->message:"点上方样页全屏预览 · 所有微调自动保存",32,1190,620,PN_ALIGN_CENTER,*u->message?PN_UI_INK:PN_UI_MUTED,*u->message!=0);}
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static pn_status_t draw_global_preview(pn_settings_ui_t *ui,su_t *u){
    return draw_global_sample_page(ui,u,H,true);
}
static pn_status_t draw_global_bg(su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;const pn_style_t *st=&u->global_style;
    pn_status_t s=pn_w_header(font,f,"< 返回","全局阅读背景",NULL);
    if(pn_ui_landscape()){
        if(s==PN_OK)s=pn_w_group(font,f,"选图后应用到跟随全局排版的书籍",166);
        for(unsigned i=0;i<=PN_READING_BACKGROUND_COUNT && s==PN_OK;i++){
            unsigned id=pn_reading_background_id(i);
            bool chosen=st->background==id;
            int x=32,y=182+(int)i*138;
            pn_w_round_fill(f,x,y,348,126,12,PN_UI_SURFACE);
            pn_w_round_stroke(f,x,y,348,126,12,chosen?3.0f:1.5f,chosen?PN_UI_INK:9);
            s=pn_reading_background_rect(id,f,x+14,y+18,160,90);
            pn_w_outline(f,x+13,y+17,162,92,1,11);
            if(s==PN_OK)s=pn_font_size(font,23);
            if(s==PN_OK)s=pn_w_text_ex(font,f,pn_reading_background_name(id),x+188,y+64,148,PN_ALIGN_LEFT,PN_UI_INK,chosen);
            if(s==PN_OK && chosen){s=pn_font_size(font,18);if(s==PN_OK)s=pn_w_text_ex(font,f,"当前选用",x+188,y+96,148,PN_ALIGN_LEFT,5,false);}
        }
        pn_frame_rect(f,396,186,1,394,12);
        pn_background_gallery_paint_labeled(&u->paper_gallery,font,st,f);
        if(s==PN_OK && !pn_background_gallery_count(&u->paper_gallery)){
            s=pn_font_size(font,23);
            if(s==PN_OK)s=pn_w_text_ex(font,f,"TF 卡 /piconano/backgrounds/ 中的阅读背景会显示在这里",412,380,772,PN_ALIGN_CENTER,PN_UI_MUTED,false);
        }
        if(s==PN_OK && *u->message)s=note(u,u->message,588);
        if(s==PN_OK)s=pn_font_size(font,24);
        if(s==PN_OK)s=pn_w_button(font,f,"上一页",32,596,220,72,pn_background_gallery_can_page(&u->paper_gallery,true)?0:PN_W_DISABLED);
        if(s==PN_OK)s=pn_w_button(font,f,"下一页",964,596,220,72,pn_background_gallery_can_page(&u->paper_gallery,false)?0:PN_W_DISABLED);
        return s;
    }
    if(s==PN_OK)s=pn_w_group(font,f,"选图后应用到跟随全局排版的书籍",174);
    for(unsigned i=0;i<=PN_READING_BACKGROUND_COUNT && s==PN_OK;i++){
        unsigned id=pn_reading_background_id(i);
        bool chosen=st->background==id;
        int x=32+(int)(i%3)*212,y=194+(int)(i/3)*284;
        pn_w_round_fill(f,x,y,196,264,14,PN_UI_SURFACE);
        pn_w_round_stroke(f,x,y,196,264,14,chosen?3.0f:1.5f,chosen?PN_UI_INK:9);
        s=pn_reading_background_rect(id,f,x+36,y+12,124,220);
        if(s==PN_OK)s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,pn_reading_background_name(id),x+8,y+244,180,PN_ALIGN_CENTER,PN_UI_INK,chosen);
    }
    pn_background_gallery_paint_labeled(&u->paper_gallery,font,st,f);
    if(s==PN_OK && !pn_background_gallery_count(&u->paper_gallery))
        s=note(u,"TF 卡中的阅读背景会显示在这里",556);
    if(s==PN_OK && *u->message)s=note(u,u->message,1060);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_button(font,f,"上一页",32,1104,196,80,pn_background_gallery_can_page(&u->paper_gallery,true)?0:PN_W_DISABLED);
    if(s==PN_OK)s=pn_w_button(font,f,"下一页",456,1104,196,80,pn_background_gallery_can_page(&u->paper_gallery,false)?0:PN_W_DISABLED);
    return s;
}
static pn_status_t draw_home_motto(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_header(font,f,"< 返回","左上角文案",NULL);
    if(pn_ui_landscape()){
        // 横屏双栏：左当前显示+三个操作按钮，右 2×3 精选名言。/ Landscape 2-column motto screen.
        if(s==PN_OK)s=pn_w_group(font,f,"当前显示",172);
        pn_w_round_fill(f,32,186,540,92,16,PN_UI_SURFACE);pn_w_round_stroke(f,32,186,540,92,16,2.0f,PN_UI_INK);
        if(s==PN_OK)s=pn_font_size(font,28);
        if(s==PN_OK)s=pn_w_text_ex(font,f,*ui->home.header?ui->home.header:PN_BRAND_NAME,48,242,508,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_button(font,f,"自定义键盘输入",32,300,540,74,PN_W_SELECTED);
        if(s==PN_OK)s=pn_w_button(font,f,"恢复默认（PicoNano）",32,388,540,74,0u);
        if(s==PN_OK)s=pn_w_button(font,f,"从我的摘录中选择",32,476,540,74,0u);
        if(s==PN_OK){
            int orig=font->pixels;s=pn_font_size(font,20);
            if(s==PN_OK)s=pn_w_text_lines_ex(font,f,*u->message?u->message:"所有页面状态栏左上角同步显示此文案，支持选用阅读摘录或键盘输入。",36,590,532,2u,28,PN_UI_MUTED,false);
            pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;
        }
        pn_w_round_fill(f,600,153,4,20,2,PN_UI_INK);
        if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,"精选名言（轻点即生效）",614,172,560,PN_ALIGN_LEFT,PN_UI_MUTED,true);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
        for(unsigned i=0;i<6 && s==PN_OK;i++){
            int x=600+(int)(i%2)*298,y=186+(int)(i/2)*114;bool active=!strcmp(ui->home.header,motto_presets[i]);
            pn_w_round_fill(f,x,y,286,98,14,active?PN_UI_INK:PN_UI_SURFACE);
            pn_w_round_stroke(f,x,y,286,98,14,active?2.0f:1.0f,active?PN_UI_INK:PN_UI_STROKE);
            s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,motto_presets[i],x+12,y+58,262,PN_ALIGN_CENTER,active?PN_UI_PAPER:PN_UI_INK,active);
        }
        return s;
    }
    if(s==PN_OK)s=pn_w_group(font,f,"当前显示",176);
    pn_w_round_fill(f,32,190,620,96,16,PN_UI_SURFACE);pn_w_round_stroke(f,32,190,620,96,16,2.0f,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_text_ex(font,f,*ui->home.header?ui->home.header:PN_BRAND_NAME,52,250,580,PN_ALIGN_CENTER,PN_UI_INK,true);
    if(s==PN_OK)s=pn_w_group(font,f,"精选名言（轻点即生效）",328);
    for(unsigned i=0;i<6 && s==PN_OK;i++){
        int x=32+(int)(i%2)*318,y=344+(int)(i/2)*108;bool active=!strcmp(ui->home.header,motto_presets[i]);
        pn_w_round_fill(f,x,y,302,92,14,active?PN_UI_INK:PN_UI_SURFACE);
        pn_w_round_stroke(f,x,y,302,92,14,active?2.0f:1.0f,active?PN_UI_INK:PN_UI_STROKE);
        s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,f,motto_presets[i],x+12,y+55,278,PN_ALIGN_CENTER,active?PN_UI_PAPER:PN_UI_INK,active);
    }
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_button(font,f,"自定义键盘输入",PN_UI_MARGIN,712,620,88,PN_W_SELECTED);
    if(s==PN_OK)s=pn_w_button(font,f,"恢复默认（PicoNano）",PN_UI_MARGIN,822,620,88,0u);
    if(s==PN_OK)s=pn_w_button(font,f,"从我的摘录中选择",PN_UI_MARGIN,932,620,88,0u);
    if(s==PN_OK)s=note(u,"所有页面状态栏左上角同步显示此文案，支持选用阅读摘录或键盘输入。",1054);
    if(s==PN_OK && *u->message)s=note(u,u->message,1138);
    return s;
}
static void motto_excerpts_release(su_t *u){
    if(u->motto_excerpts){pn_free(u->motto_excerpts);u->motto_excerpts=NULL;}
    u->motto_excerpt_count=0;u->motto_excerpt_page=0;
}
static void motto_excerpts_load(su_t *u){
    motto_excerpts_release(u);
    if(!u->state || !*u->dir)return;
    u->motto_excerpts=pn_alloc_tagged(u->pool,PN_MEM_UI,64u*sizeof *u->motto_excerpts);
    if(!u->motto_excerpts)return;
    size_t got=0;
    if(pn_highlights_scan_all(u->state,u->dir,u->motto_excerpts,64u,&got)==PN_OK){
        u->motto_excerpt_count=got;
    }
}
static pn_status_t draw_home_motto_excerpts(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_header(font,f,"< 返回","选用摘录文案",NULL);
    int orig=font->pixels;
    unsigned pages=u->motto_excerpt_count?(unsigned)((u->motto_excerpt_count+5u)/6u):1u;
    if(s==PN_OK){
        char sub[80];snprintf(sub,sizeof sub,"共 %zu 条高亮摘录 · 点按即设为左上角文案",u->motto_excerpt_count);
        s=pn_font_size(font,22);
        if(s==PN_OK)s=pn_w_text_ex(font,f,sub,PN_UI_MARGIN,158,W-2*PN_UI_MARGIN,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    }
    if(pn_ui_landscape()){
        if(s==PN_OK && u->motto_excerpt_count==0u){
            pn_w_icon(f,PN_ICON_LIST,(W-64)/2,248,64,PN_UI_INK);
            s=pn_font_size(font,30);
            if(s==PN_OK)s=pn_w_text_ex(font,f,"还没有高亮摘录",32,356,W-64,PN_ALIGN_CENTER,PN_UI_INK,true);
            if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_lines_centered_ex(font,f,"阅读时长按正文，或在词典弹窗点「摘录」即可保存整句。",180,400,W-360,2,34,PN_UI_MUTED,false,NULL);}
        }else if(s==PN_OK){
            size_t start=(size_t)u->motto_excerpt_page*6u;
            for(unsigned i=0;i<6u && start+i<u->motto_excerpt_count && s==PN_OK;i++){
                const char *txt=u->motto_excerpts[start+i].text;
                char clipped[PN_HOME_HEADER_MAX];
                size_t tlen=strlen(txt);if(tlen>=sizeof clipped){tlen=sizeof clipped-1u;while(tlen>0u && (((unsigned char)txt[tlen]&0xc0u)==0x80u))tlen--;}
                memcpy(clipped,txt,tlen);clipped[tlen]=0;
                bool active=(*ui->home.header && strcmp(ui->home.header,clipped)==0);
                int x=32+(int)(i%2)*588,y=176+(int)(i/2)*130;
                pn_w_round_fill(f,x,y,564,118,14,active?PN_UI_SURFACE:PN_UI_PAPER);
                pn_w_round_stroke(f,x,y,564,118,14,active?2.5f:1.5f,active?PN_UI_INK:9);
                s=pn_font_size(font,23);
                if(s==PN_OK)s=pn_w_text_lines_ex(font,f,txt[0]?txt:"(无摘要)",x+18,y+42,active?492:528,2,36,PN_UI_INK,active);
                if(active)pn_w_icon(f,PN_ICON_CHECK,x+522,y+46,24,PN_UI_INK);
            }
        }
        if(s==PN_OK){
            s=pn_font_size(font,25);
            if(s==PN_OK)s=pn_w_button(font,f,"上一页",32,584,220,72,u->motto_excerpt_page?0u:PN_W_DISABLED);
            char pg[24];snprintf(pg,sizeof pg,"%u / %u",u->motto_excerpt_page+1u,pages);
            if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_ex(font,f,pg,252,630,712,PN_ALIGN_CENTER,PN_UI_MUTED,false);}
            if(s==PN_OK){s=pn_font_size(font,25);if(s==PN_OK)s=pn_w_button(font,f,"下一页",964,584,220,72,u->motto_excerpt_page+1u<pages?0u:PN_W_DISABLED);}
        }
        pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
    }
    if(s==PN_OK && u->motto_excerpt_count==0u){
        pn_w_icon(f,PN_ICON_LIST,(W-72)/2,410,72,PN_UI_INK);
        s=pn_font_size(font,32);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"还没有高亮摘录",PN_UI_MARGIN,530,620,PN_ALIGN_CENTER,PN_UI_INK,true);
        if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_lines_centered_ex(font,f,"阅读时长按正文，或在词典弹窗点「摘录」即可保存整句。",64,580,556,2,36,PN_UI_MUTED,false,NULL);}
    }else if(s==PN_OK){
        size_t start=(size_t)u->motto_excerpt_page*6u;
        for(unsigned row=0;row<6u && start+row<u->motto_excerpt_count && s==PN_OK;row++){
            const char *txt=u->motto_excerpts[start+row].text;
            char clipped[PN_HOME_HEADER_MAX];
            size_t tlen=strlen(txt);if(tlen>=sizeof clipped){tlen=sizeof clipped-1u;while(tlen>0u && (((unsigned char)txt[tlen]&0xc0u)==0x80u))tlen--;}
            memcpy(clipped,txt,tlen);clipped[tlen]=0;
            bool active=(*ui->home.header && strcmp(ui->home.header,clipped)==0);
            int y=184+(int)row*144;
            pn_w_round_fill(f,PN_UI_MARGIN,y,620,132,14,active?PN_UI_SURFACE:PN_UI_PAPER);
            pn_w_round_stroke(f,PN_UI_MARGIN,y,620,132,14,active?2.5f:1.5f,active?PN_UI_INK:9);
            s=pn_font_size(font,24);
            if(s==PN_OK)s=pn_w_text_lines_ex(font,f,txt[0]?txt:"(无摘要)",PN_UI_MARGIN+20,y+44,active?536:580,2,40,PN_UI_INK,active);
            if(active)pn_w_icon(f,PN_ICON_CHECK,W-PN_UI_MARGIN-42,y+52,26,PN_UI_INK);
        }
    }
    if(s==PN_OK){
        s=pn_font_size(font,28);
        if(s==PN_OK)s=pn_w_button(font,f,"上一页",32,1084,196,80,u->motto_excerpt_page?0u:PN_W_DISABLED);
        char pg[24];snprintf(pg,sizeof pg,"%u / %u",u->motto_excerpt_page+1u,pages);
        if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_text_ex(font,f,pg,228,1134,228,PN_ALIGN_CENTER,PN_UI_MUTED,false);}
        if(s==PN_OK){s=pn_font_size(font,28);if(s==PN_OK)s=pn_w_button(font,f,"下一页",456,1084,196,80,u->motto_excerpt_page+1u<pages?0u:PN_W_DISABLED);}
    }
    pn_status_t r=pn_font_size(font,orig);return s==PN_OK?r:s;
}
static pn_status_t draw_home_motto_edit(su_t *u,const pn_keyboard_t *before){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_header(font,f,"< 返回","自定义文案",NULL);
    if(pn_ui_landscape()){
        pn_w_round_fill(f,32,130,1152,74,PN_UI_RADIUS,14);pn_w_round_stroke(f,32,130,1152,74,PN_UI_RADIUS,2.0f,PN_UI_INK);
        if(s==PN_OK)s=pn_font_size(font,32);
        if(s==PN_OK){
            if(!*u->motto_draft)s=pn_w_text_ex(font,f,"输入自定义座右铭或签名",52,180,1112,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            else s=pn_w_input_text(font,f,u->motto_draft,52,180,1112);
        }
        if(s==PN_OK){
            int orig=font->pixels;s=pn_font_size(font,21);
            if(s==PN_OK)s=pn_w_text_ex(font,f,*u->message?u->message:"支持中文全拼、英文、数字与标点，留空保存将恢复默认 PicoNano。",36,236,1144,PN_ALIGN_LEFT,PN_UI_MUTED,false);
            pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;
        }
        if(s==PN_OK)s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_button(font,f,"清空",32,258,564,68,(*u->motto_draft || *u->kb.pinyin)?0u:PN_W_DISABLED);
        if(s==PN_OK)s=pn_w_button(font,f,"保存",620,258,564,68,PN_W_SELECTED);
        if(s==PN_OK)s=pn_keyboard_render_changed(&u->kb,before,font,f,KB_Y);
        return s;
    }
    pn_w_round_fill(f,PN_UI_MARGIN,FIELD_Y,620,FIELD_H,PN_UI_RADIUS,14);pn_w_round_stroke(f,PN_UI_MARGIN,FIELD_Y,620,FIELD_H,PN_UI_RADIUS,2.0f,PN_UI_INK);
    if(s==PN_OK)s=pn_font_size(font,34);
    if(s==PN_OK){
        if(!*u->motto_draft)s=pn_w_text_ex(font,f,"输入自定义座右铭或签名",56,FIELD_Y+60,560,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        else s=pn_w_input_text(font,f,u->motto_draft,56,FIELD_Y+60,560);
    }
    if(s==PN_OK)s=note(u,"支持中文全拼、英文、数字与标点，留空保存将恢复默认 PicoNano。",FIELD_Y+FIELD_H+64);
    if(s==PN_OK && *u->message)s=note(u,u->message,FIELD_Y+FIELD_H+140);
    if(s==PN_OK)s=pn_font_size(font,30);
    if(s==PN_OK)s=pn_w_button(font,f,"清空",PN_UI_MARGIN,EDIT_BTN_Y,296,88,(*u->motto_draft || *u->kb.pinyin)?0u:PN_W_DISABLED);
    if(s==PN_OK)s=pn_w_button(font,f,"保存",356,EDIT_BTN_Y,296,88,PN_W_SELECTED);
    if(s==PN_OK)s=pn_keyboard_render_changed(&u->kb,before,font,f,KB_Y);
    return s;
}
static void banner_preview_release(su_t *u){
    pn_free(u->banner_preview_px);u->banner_preview_px=NULL;u->banner_preview=(pn_frame_t){0};u->banner_preview_name[0]=0;
}
/// 为“正在阅读上方背景”准备实时横幅预览，并同步写入内部缓存加速主页加载。
/// Prepare live top-banner preview and persist the decoded 4bpp cache for lag-free Home visits.
static const char *banner_active_dir(const su_t *u){
    return *u->banner_dir?u->banner_dir:u->wallpaper_dir;
}
static void banner_preview_load(su_t *u,const char *name){
    if(!name || !*name){banner_preview_release(u);return;}
    int width=pn_ui_landscape()?PN_HOME_BANNER_LAND_WIDTH:PN_HOME_BANNER_WIDTH;
    int height=pn_ui_landscape()?PN_HOME_BANNER_LAND_HEIGHT:PN_HOME_BANNER_HEIGHT;
    size_t bytes=(size_t)width/2u*(size_t)height;
    if(u->banner_preview.width!=width)banner_preview_release(u);
    if(u->banner_preview_px && !strcmp(u->banner_preview_name,name))return;
    if(!u->banner_preview_px){
        u->banner_preview_px=pn_alloc_optional(u->pool,PN_MEM_UI,bytes);
        if(!u->banner_preview_px)return;
        if(!pn_frame_bind(&u->banner_preview,u->banner_preview_px,bytes,width,height)){banner_preview_release(u);return;}
    }
    u->banner_preview_name[0]=0;
    const char *bdir=banner_active_dir(u);
    if(!u->wallpaper_media || !u->wallpaper_media->available || !*bdir){banner_preview_release(u);return;}
    char path[PN_WALLPAPER_PATH_MAX];
    bool found=pn_scan_dirs_find_file(PN_SCAN_CAT_BANNERS,bdir,name,path,sizeof path);
    if(!found){
        struct stat st_info;
        found=(size_t)snprintf(path,sizeof path,"%s/%s",bdir,name)<sizeof path && stat(path,&st_info)==0;
    }
    if(!found && *u->wallpaper_dir && strcmp(bdir,u->wallpaper_dir)!=0){
        if(!pn_scan_dirs_find_file(PN_SCAN_CAT_WALLPAPERS,u->wallpaper_dir,name,path,sizeof path)){
            found=(size_t)snprintf(path,sizeof path,"%s/%s",u->wallpaper_dir,name)<sizeof path;
        }else found=true;
    }
    if(!found){banner_preview_release(u);return;}
    pn_media_lease_t lease={0};pn_status_t st=pn_media_acquire(u->wallpaper_media,PN_MEDIA_READ,&lease);
    if(st==PN_OK){st=pn_wallpaper_banner_cached(u->pool,u->wallpaper_media,&lease,path,&u->banner_preview,u->state,u->dir);(void)pn_media_release(u->wallpaper_media,&lease);}
    if(st==PN_OK){
        strcpy(u->banner_preview_name,name);
    }else banner_preview_release(u);
}
enum {
    HB_PREVIEW_Y=140, HB_PREVIEW_H=132,
    HB_DEFAULT_Y=286, HB_DEFAULT_H=62,
    HB_DEPTH_Y=364,   HB_DEPTH_H=52,
    HB_HIDE_Y=432,
    HB_GROUP_Y=570,   HB_LIST_Y=584,
    HB_PAGER_Y=1098,  HB_PAGER_H=64
};
static int banner_depth_slot(uint8_t depth){
    if(depth==PN_HOME_BANNER_DEPTH_LIGHT)return 0;
    if(depth==PN_HOME_BANNER_DEPTH_DARK)return 2;
    if(depth==PN_HOME_BANNER_DEPTH_RAW)return 3;
    return 1;
}
static pn_status_t draw_home_banner(pn_settings_ui_t *ui,su_t *u){
    pn_font_t *font=&u->font;pn_frame_t *f=&u->canvas;
    pn_status_t s=pn_w_header(font,f,"< 返回","首页横幅",NULL);
    static const char *const depth_labels[4]={"浅","标准","深","原图"};
    uint8_t depth=ui->home.banner_depth;
    bool land=pn_ui_landscape();
    const int px=32,py=land?144:HB_PREVIEW_Y,pw=land?580:620,ph=HB_PREVIEW_H;
    pn_w_round_fill(f,px+2,py+2,pw-4,ph,16,PN_UI_SELECT);
    pn_w_round_fill(f,px,py,pw,ph,16,PN_UI_PAPER);
    if(*ui->home.banner && u->banner_preview_px && !strcmp(u->banner_preview_name,ui->home.banner)){
        uint8_t lut[16];
        for(unsigned i=0;i<16u;i++)lut[i]=pn_home_banner_shade((uint8_t)i,depth);
        int h=land?pw*u->banner_preview.height/u->banner_preview.width:ph;
        for(int y=0;y<h;y++){
            int sy=y*u->banner_preview.height/h;
            for(int x=0;x<pw;x++){int sx=x*u->banner_preview.width/pw;pn_frame_pixel(f,px+x,py+(ph-h)/2+y,lut[pn_frame_get(&u->banner_preview,sx,sy)&15u]);}
        }
        pn_w_mask_corners(f,px,py,pw,ph,16,PN_UI_PAPER);
    }else{
        // 默认远近山预览剪影，与首页使用同一套深浅映射。/ Default far/near mountain preview matching Home shading.
        static const int far_pts[][2]={{280,130},{360,64},{410,92},{468,36},{530,84},{580,62},{620,104}};
        static const int near_pts[][2]={{352,132},{428,94},{474,112},{516,88},{568,124},{606,110},{620,126}};
        uint8_t far_g=pn_home_banner_shade(9,depth),near_g=pn_home_banner_shade(5,depth);
        for(size_t i=1;i<sizeof far_pts/sizeof *far_pts;i++){
            int x0=far_pts[i-1][0]*pw/620,x1=far_pts[i][0]*pw/620;
            for(int x=x0;x<x1;x++){
                int y=far_pts[i-1][1]+(far_pts[i][1]-far_pts[i-1][1])*(x-x0)/(x1-x0?x1-x0:1);
                pn_frame_rect(f,px+x,py+y,1,ph-y,far_g);
            }
        }
        for(size_t i=1;i<sizeof near_pts/sizeof *near_pts;i++){
            int x0=near_pts[i-1][0]*pw/620,x1=near_pts[i][0]*pw/620;
            for(int x=x0;x<x1;x++){
                int y=near_pts[i-1][1]+(near_pts[i][1]-near_pts[i-1][1])*(x-x0)/(x1-x0?x1-x0:1);
                pn_frame_rect(f,px+x,py+y,1,ph-y,near_g);
            }
        }
        pn_w_mask_corners(f,px,py,pw,ph,16,PN_UI_PAPER);
    }
    pn_w_round_stroke(f,px,py,pw,ph,16,1.5f,9);
    if(s==PN_OK && !ui->home.banner_hide_text){
        s=pn_font_size(font,34);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"读书",px+24,py+74,240,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=pn_font_size(font,20);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"拾起上次的阅读",px+24,py+108,240,PN_ALIGN_LEFT,5,false);
        char badge[PN_HOME_BANNER_MAX+24];
        snprintf(badge,sizeof badge,"%s · %s",*ui->home.banner?ui->home.banner:pn_w_theme()==PN_THEME_DEFAULT?"默认山水":"主题插画",pn_home_banner_depth_label(depth));
        if(s==PN_OK)s=pn_w_text_ex(font,f,badge,px+256,py+34,pw-280,PN_ALIGN_RIGHT,4,true);
    }
    if(land){
        // 横屏双栏：左列预览/深浅/开关，右列横幅目录列表与翻页。/ Landscape 2-column Home banner settings.
        if(s==PN_OK)s=pn_font_size(font,25);
        if(s==PN_OK)s=pn_w_button(font,f,pn_w_theme()==PN_THEME_DEFAULT?(*ui->home.banner?"恢复默认山水背景":"当前已使用默认山水背景"):(*ui->home.banner?"恢复主题插画":"当前已使用主题插画"),32,292,580,62,*ui->home.banner?0u:PN_W_SELECTED);
        if(s==PN_OK){
            s=pn_font_size(font,24);
            if(s==PN_OK)s=pn_w_text_ex(font,f,"横幅深浅",32,404,132,PN_ALIGN_LEFT,PN_UI_INK,true);
            if(s==PN_OK)s=draw_inline_seg(font,f,depth_labels,4u,banner_depth_slot(depth),176,370,436,52);
        }
        if(s==PN_OK){
            pn_w_card_rect(f,32,438,580,88);
            s=pn_w_card_row_rect(font,f,"隐藏横幅文字",NULL,NULL,-1,ui->home.banner_hide_text?PN_ROW_ON:PN_ROW_OFF,32,438,580,88,true);
        }
        if(s==PN_OK && *u->message){
            int orig=font->pixels;s=pn_font_size(font,20);
            if(s==PN_OK)s=pn_w_text_lines_ex(font,f,u->message,36,568,572,2u,28,4,false);
            pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;
        }
        pn_w_round_fill(f,636,141,4,20,2,PN_UI_INK);
        if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,f,"从横幅目录选择图片（点击即预览并应用）",650,160,534,PN_ALIGN_LEFT,PN_UI_MUTED,true);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
        if(!u->banner_count){
            pn_w_round_fill(f,636,174,548,148,16,PN_UI_SURFACE);pn_w_round_stroke(f,636,174,548,148,16,1.0f,12);
            if(s==PN_OK){int orig=font->pixels;s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_lines_ex(font,f,"横幅目录（piconano/banners）暂无可用图片（支持 PNG/JPG）。通过传书选择「首页横幅」上传即可在此选用。",656,222,508,3u,32,PN_UI_MUTED,false);pn_status_t r=pn_font_size(font,orig);if(s==PN_OK)s=r;}
        }else{
            int rh=78;
            pn_w_card_rect(f,636,174,548,(int)u->banner_count*rh);
            for(size_t i=0;i<u->banner_count && s==PN_OK;i++){
                bool active=!strcmp(ui->home.banner,u->banner_names[i]);
                s=pn_w_card_row_rect(font,f,u->banner_names[i],active?"当前已选用 · 左侧已预览":"轻点预览并设为主页顶部背景",NULL,PN_ICON_IMAGE,active?PN_ROW_ON:0u,636,174+(int)i*rh,548,rh,i+1==u->banner_count);
            }
        }
        if(s==PN_OK && (u->banner_has_prev || u->banner_more)){
            s=pn_font_size(font,25);
            if(s==PN_OK)s=pn_w_button(font,f,"上一页",636,584,264,68,u->banner_has_prev?0u:PN_W_DISABLED);
            if(s==PN_OK)s=pn_w_button(font,f,"下一页",920,584,264,68,u->banner_more?0u:PN_W_DISABLED);
        }
        return s;
    }
    if(s==PN_OK)s=pn_font_size(font,26);
    if(s==PN_OK)s=pn_w_button(font,f,pn_w_theme()==PN_THEME_DEFAULT?(*ui->home.banner?"恢复默认山水背景":"当前已使用默认山水背景"):(*ui->home.banner?"恢复主题插画":"当前已使用主题插画"),PN_UI_MARGIN,HB_DEFAULT_Y,620,HB_DEFAULT_H,*ui->home.banner?0u:PN_W_SELECTED);
    if(s==PN_OK){
        s=pn_font_size(font,26);
        if(s==PN_OK)s=pn_w_text_ex(font,f,"横幅深浅",32,HB_DEPTH_Y+35,164,PN_ALIGN_LEFT,PN_UI_INK,true);
        if(s==PN_OK)s=draw_inline_seg(font,f,depth_labels,4u,banner_depth_slot(depth),206,HB_DEPTH_Y,446,HB_DEPTH_H);
    }
    if(s==PN_OK){
        pn_w_card(f,HB_HIDE_Y,1);
        s=pn_w_card_row(font,f,"隐藏横幅文字",NULL,NULL,-1,ui->home.banner_hide_text?PN_ROW_ON:PN_ROW_OFF,HB_HIDE_Y,true);
    }
    if(s==PN_OK)s=pn_w_group(font,f,"从横幅目录选择图片（点击即预览并应用）",HB_GROUP_Y);
    if(!u->banner_count){
        if(s==PN_OK)s=note(u,"横幅目录（piconano/banners）暂无可用图片（支持 PNG/JPG）。通过传书选择「首页横幅」上传即可在此选用。",HB_LIST_Y+34);
    }else{
        pn_w_card(f,HB_LIST_Y,(int)u->banner_count);
        for(size_t i=0;i<u->banner_count && s==PN_OK;i++){
            bool active=!strcmp(ui->home.banner,u->banner_names[i]);
            s=pn_w_card_row(font,f,u->banner_names[i],active?"当前已选用 · 顶部已预览":"轻点预览并设为主页顶部背景",NULL,PN_ICON_IMAGE,active?PN_ROW_ON:0u,HB_LIST_Y+(int)i*ROW_H,i+1==u->banner_count);
        }
    }
    if(s==PN_OK && (u->banner_has_prev || u->banner_more)){
        s=pn_font_size(font,28);
        if(s==PN_OK)s=pn_w_button(font,f,"上一页",32,HB_PAGER_Y,296,HB_PAGER_H,u->banner_has_prev?0u:PN_W_DISABLED);
        if(s==PN_OK)s=pn_w_button(font,f,"下一页",356,HB_PAGER_Y,296,HB_PAGER_H,u->banner_more?0u:PN_W_DISABLED);
    }
    if(s==PN_OK && *u->message)s=note(u,u->message,1198);
    return s;
}
// 将全局设置的命令映射到共用状态栏控件。/ Map global settings commands to the shared status bar controls.
static const int sbar_commands[PN_SBAR_UI_LAST+1]={
    [PN_SBAR_UI_BACK]=PN_SETUI_BACK,
    [PN_SBAR_UI_SLOT_BASE]=PN_SETUI_SBAR_SLOT,PN_SETUI_SBAR_SLOT+1,PN_SETUI_SBAR_SLOT+2,PN_SETUI_SBAR_SLOT+3,PN_SETUI_SBAR_SLOT+4,
    [PN_SBAR_UI_BSLOT_BASE]=PN_SETUI_SBAR_BSLOT,PN_SETUI_SBAR_BSLOT+1,PN_SETUI_SBAR_BSLOT+2,PN_SETUI_SBAR_BSLOT+3,PN_SETUI_SBAR_BSLOT+4,
    [PN_SBAR_UI_PICK_BASE]=PN_SETUI_SBAR_PICK,PN_SETUI_SBAR_PICK+1,PN_SETUI_SBAR_PICK+2,PN_SETUI_SBAR_PICK+3,
        PN_SETUI_SBAR_PICK+4,PN_SETUI_SBAR_PICK+5,PN_SETUI_SBAR_PICK+6,PN_SETUI_CHAPTER_PERCENT,PN_SETUI_CHAPTER_PAGES,
    [PN_SBAR_UI_POS_TOP]=PN_SETUI_SBAR_POS+PN_SBAR_POS_TOP,
    [PN_SBAR_UI_POS_BOTTOM]=PN_SETUI_SBAR_POS+PN_SBAR_POS_BOTTOM,
    [PN_SBAR_UI_POS_OFF]=PN_SETUI_SBAR_POS+PN_SBAR_POS_OFF,
    [PN_SBAR_UI_POS_DUAL]=PN_SETUI_SBAR_POS_DUAL,
    [PN_SBAR_UI_FONT_DEC]=PN_SETUI_SBAR_FONT_DEC,
    [PN_SBAR_UI_FONT_INC]=PN_SETUI_SBAR_FONT_INC,
    [PN_SBAR_UI_PROG_BASE]=PN_SETUI_SBAR_PROG,PN_SETUI_SBAR_PROG+1,PN_SETUI_SBAR_PROG+2,
    [PN_SBAR_UI_MARGIN_DEC]=PN_SETUI_SBAR_MARGIN_DEC,
    [PN_SBAR_UI_MARGIN_INC]=PN_SETUI_SBAR_MARGIN_INC,
    [PN_SBAR_UI_RESET]=PN_SETUI_SBAR_RESET,
    [PN_SBAR_UI_MODAL_CLOSE]=PN_SETUI_SBAR_MODAL_CLOSE,
    [PN_SBAR_UI_USE_GLOBAL]=-1,
    [PN_SBAR_UI_STEP_BASE]=PN_SETUI_SBAR_STEP,PN_SETUI_SBAR_STEP+1,PN_SETUI_SBAR_STEP+2,
    [PN_SBAR_UI_TOP_LEFT_DEC]=PN_SETUI_SBAR_SIDE,PN_SETUI_SBAR_SIDE+1,PN_SETUI_SBAR_SIDE+2,PN_SETUI_SBAR_SIDE+3,
    PN_SETUI_SBAR_SIDE+4,PN_SETUI_SBAR_SIDE+5,PN_SETUI_SBAR_SIDE+6,PN_SETUI_SBAR_SIDE+7,
    [PN_SBAR_UI_BOTTOM_MARGIN_DEC]=PN_SETUI_SBAR_BOTTOM_MARGIN_DEC,
    [PN_SBAR_UI_BOTTOM_MARGIN_INC]=PN_SETUI_SBAR_BOTTOM_MARGIN_INC
};

#include "pn_settings_visual.inc"
static uint64_t set_hash(uint64_t h,uint64_t v){h^=v+0x9e3779b97f4a7c15ull+(h<<6)+(h>>2);return h;}
static uint64_t set_hash_str(uint64_t h,const char *s){if(!s)return set_hash(h,0);while(*s){h^=(unsigned char)*s++;h*=1099511628211ull;}return h;}
static uint64_t settings_root_key(const pn_settings_ui_t *ui,const su_t *u){
    uint64_t h=0x504e53455432ull; // "PNSET2"
    h=set_hash(h,(uint64_t)pn_ui_orientation());
    h=set_hash(h,(uint64_t)ui->landscape.columns);
    h=set_hash(h,(uint64_t)u->orient_modal);
    h=set_hash(h,u->frame_cache.font_epoch);
    h=set_hash(h,pn_w_theme());h=set_hash(h,ui->home.ui_depth);h=set_hash(h,ui->home.ui_size);h=set_hash(h,ui->flags);h=set_hash(h,ui->auto_lock_minutes);
    h=set_hash(h,ui->shelf.style);h=set_hash(h,ui->shelf.columns);
    h=set_hash(h,ui->gestures.key2_long_action);h=set_hash(h,ui->gestures.tap_zone);
    h=set_hash(h,ui->gestures.double_tap_wake);h=set_hash(h,ui->gestures.middle_hold_wake);
    h=set_hash(h,ui->gestures.root_ripple);
    h=set_hash(h,ui->status_bar.enabled);h=set_hash(h,ui->status_bar.position);
    h=set_hash(h,ui->status_bar.font_px);h=set_hash(h,ui->status_bar.progress_bar);h=set_hash(h,ui->status_bar.margin_px);h=set_hash(h,ui->status_bar.bottom_margin_px);
    h=set_hash(h,u->global_style.vertical);h=set_hash(h,u->global_style.pixels);h=set_hash(h,u->global_style.line_percent);
    h=set_hash(h,u->global_style.margin);h=set_hash(h,u->global_style.hide_bars);
    h=set_hash(h,u->state!=NULL);
    h=set_hash(h,u->ble.wanted);h=set_hash(h,(uint64_t)u->ble.state);
    h=set_hash(h,(uint64_t)u->ble.block_reason);h=set_hash(h,(uint64_t)u->ble.rf_owner);
    h=set_hash_str(h,u->lan);h=set_hash_str(h,u->about.version);h=set_hash_str(h,pn_w_brand());h=set_hash_str(h,u->message);
    return h?h:1u;
}
static uint64_t settings_status_key(const pn_w_status_snapshot_t *st){
    uint64_t h=set_hash(0,(uint64_t)(st->battery+1));
    h=set_hash(h,st->wifi);h=set_hash(h,st->charging);
    return set_hash_str(h,st->clock);
}
static pn_status_t show_profile(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx,pn_refresh_t profile){
    su_t *u=ui->impl;pn_w_status_snapshot_t snapshot=pn_w_status_snapshot();ui->presented=false;
    // 设置一级页复用外部整页菜单缓存：从书库/首页切换或子页返回时零重绘，只按需补顶部状态带。
    // Settings root reuses the external whole-frame menu cache: zero redraw when switching tabs or returning from sub-pages, patching only the status band on clock/battery change.
    if(u->screen==SCREEN_MAIN && !u->orient_modal && profile==PN_REFRESH_GL16 && u->frame_cache.begin && u->frame_cache.commit && u->frame_cache.abort){
        uint64_t key=settings_root_key(ui,u),aux=settings_status_key(&snapshot);
        bool hit=false,same_aux=false;
        uint8_t *cached=u->frame_cache.begin(u->frame_cache.ctx,key,aux,&hit,&same_aux);
        if(cached){
            pn_frame_t cf;
            pn_status_t s=pn_frame_bind(&cf,cached,(size_t)W/2*H,W,H)?PN_OK:PN_NO_MEMORY;
            if(s==PN_OK && hit){
                if(!same_aux){
                    pn_frame_rect(&cf,0,0,W,pn_ui_landscape()?PN_W_LAND_HEADER_H:50,PN_UI_PAPER);
                    int orig=u->font.pixels;
                    bool need_scope=*pn_w_brand()!=0;
                    pn_w_font_scope_t scope={0};if(need_scope)(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
                    s=pn_ui_landscape()?pn_w_header(&u->font,&cf,"","设置",NULL):pn_w_status(&u->font,&cf);
                    if(need_scope)pn_w_font_scope_end(&scope);
                    if(u->font.pixels!=orig)(void)pn_font_size(&u->font,orig);
                }
            }else if(s==PN_OK){
                pn_frame_t saved_canvas=u->canvas;u->canvas=cf;
                pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.settings.clear");pn_frame_clear(&u->canvas,15);pn_profile_end(&span,PN_OK);
                pn_profile_begin(&span,NULL,"ui.settings.draw");
                bool need_scope=*pn_w_brand()!=0;
                pn_w_font_scope_t scope={0};if(need_scope)(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
                s=draw_main(ui,u);
                if(need_scope)pn_w_font_scope_end(&scope);
                pn_profile_end(&span,s);
                u->canvas=saved_canvas;
            }
            if(s==PN_OK)s=present(ctx,&cf,profile);
            if(s==PN_OK){
                memcpy(u->pixels,cached,(size_t)W/2*H);
                u->frame_cache.commit(u->frame_cache.ctx,key,aux);
                ui->presented=true;u->snapshot_dirty=false;u->status=snapshot;
                return PN_OK;
            }
            u->frame_cache.abort(u->frame_cache.ctx);
            if(s==PN_CANCELLED)return s;
        }
    }
    // 只计时清屏与绘制，供真机拆分菜单准备耗时。/ Time clearing and drawing only, to split menu preparation on hardware.
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.settings.clear");pn_frame_clear(&u->canvas,15);pn_profile_end(&span,PN_OK);
    pn_profile_begin(&span,NULL,"ui.settings.draw");
    // 仅在需要显示任意中文文案/全拼候选/用户文件名时借用常驻中文字体，避免默认设置主页每次重绘重复开闭字库。
    // Borrow the resident Chinese face only when rendering custom CJK text, Pinyin candidates or user filenames, avoiding redundant font opens on default Settings root.
    bool need_scope=(PN_LAB_AVAILABLE && u->screen==SCREEN_LAB) || *pn_w_brand()!=0 || u->screen==SCREEN_HOME_MOTTO || u->screen==SCREEN_HOME_MOTTO_EDIT || u->screen==SCREEN_HOME_MOTTO_EXCERPTS
        || u->screen==SCREEN_GLOBAL_STYLE || u->screen==SCREEN_GLOBAL_BG || u->screen==SCREEN_GLOBAL_CHAPTER || u->screen==SCREEN_GLOBAL_QUOTE || u->screen==SCREEN_GLOBAL_GUIDE || u->screen==SCREEN_GLOBAL_PREVIEW || u->screen==SCREEN_HOME_BANNER
        || u->screen==SCREEN_STATUS_BAR || u->screen==SCREEN_KEYS || u->screen==SCREEN_WIFI || u->screen==SCREEN_BLE_SCAN || u->screen==SCREEN_BLE_LEARN;
    pn_w_font_scope_t scope={0};if(need_scope)(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
    pn_status_t s=u->profiles.active?pn_layout_picker_draw(&u->profiles,&u->font,&u->canvas,false):u->style_font_picking?
        pn_style_font_picker_render(&u->style_font_picker,&u->global_style,u->screen==SCREEN_GLOBAL_QUOTE,&u->font,&u->canvas,*u->message?u->message:NULL):
        PN_LAB_AVAILABLE && u->screen==SCREEN_LAB?draw_lab(u):u->screen==SCREEN_KEYS?draw_keys(ui,u):u->screen==SCREEN_REFRESH?draw_refresh(ui,u):u->screen==SCREEN_ABOUT?draw_about(ui,u):u->screen==SCREEN_LOCK?draw_lock(ui,u):u->screen==SCREEN_WIFI_SCAN?draw_scan(u):u->screen==SCREEN_WIFI?draw_wifi(u):u->screen==SCREEN_BLE_SCAN?draw_ble_scan(u):u->screen==SCREEN_BLE_LEARN?draw_ble_learn(u):u->screen==SCREEN_WIFI_EDIT?draw_wifi_edit(u,NULL):u->screen==SCREEN_QUICK?draw_quick(ui,u):u->screen==SCREEN_APPEARANCE?draw_appearance(ui,u):u->screen==SCREEN_GLOBAL_STYLE?draw_global_style(ui,u):u->screen==SCREEN_GLOBAL_MARGINS?draw_global_margins(u):u->screen==SCREEN_GLOBAL_BG?draw_global_bg(u):u->screen==SCREEN_GLOBAL_CHAPTER?draw_global_chapter(u):u->screen==SCREEN_GLOBAL_QUOTE?draw_global_quote(u):u->screen==SCREEN_GLOBAL_GUIDE?draw_global_guide(ui,u):u->screen==SCREEN_GLOBAL_PREVIEW?draw_global_preview(ui,u):u->screen==SCREEN_HOME_MOTTO?draw_home_motto(ui,u):u->screen==SCREEN_HOME_MOTTO_EDIT?draw_home_motto_edit(u,NULL):u->screen==SCREEN_HOME_MOTTO_EXCERPTS?draw_home_motto_excerpts(ui,u):u->screen==SCREEN_HOME_BANNER?draw_home_banner(ui,u):u->screen==SCREEN_STATUS_BAR?draw_status_bar(ui,u):draw_main(ui,u);
    if(need_scope)pn_w_font_scope_end(&scope);
    pn_profile_end(&span,s);
    if(s==PN_OK)s=present(ctx,&u->canvas,profile);
    if(s==PN_OK){ui->presented=true;u->snapshot_dirty=false;u->status=snapshot;}
    return s;
}
/// 失败后终止累计并显示无效提示。/ End the sequence on failure and mark it invalid.
static pn_status_t lab_submit(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx,bool seed){
    su_t *u=ui->impl;
    pn_lab_stage_t step=seed?PN_LAB_SEED:u->lab_stage==LAB_REFERENCE?PN_LAB_REFERENCE:
        u->lab_stage==LAB_ERASE || u->lab_page==1?PN_LAB_FIRST:PN_LAB_NEXT;
    pn_refresh_t profile=pn_lab_profile(u->lab_group,u->lab_rotation,step);
    pn_status_t result=PN_OK;
    if(seed && pn_lab_writes_seed(u->lab_group)){
        memset(u->canvas.pixels,0xff,u->canvas.stride*u->canvas.height);
        result=present(ctx,&u->canvas,pn_lab_profile(u->lab_group,u->lab_rotation,PN_LAB_BLANK));
    }
    if(result==PN_OK)result=step==PN_LAB_REFERENCE?present(ctx,&u->canvas,profile):show_profile(ui,present,ctx,profile);
    if(result!=PN_OK){
        u->lab_stage=LAB_FAILED;
        (void)show_profile(ui,present,ctx,PN_REFRESH_GC16);
    }
    return result;
}
static pn_status_t show(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx){return show_profile(ui,present,ctx,PN_REFRESH_GL16);}
/* 只重画改变的控件；旧提示、外部快照变化或失败回执走完整路径。
 * Repaint only changed controls; old notices, changed external snapshots or failed receipts use the complete path. */
static pn_status_t show_controls(pn_settings_ui_t *ui,su_t *u,uint8_t old_flags,pn_shelf_prefs_t old_shelf,uint16_t old_auto_lock,int command,bool local,pn_settings_present_fn present,void *ctx){
    if(pn_ui_landscape() || !local || !ui->presented || u->snapshot_dirty || *u->message)return show(ui,present,ctx);
    pn_status_t s=PN_OK;bool changed=false;
    if(u->screen==SCREEN_KEYS && ((command>=PN_SETUI_TOGGLE && command<PN_SETUI_TOGGLE+4) || command==PN_SETUI_VERTICAL_TURN)){
        return show(ui,present,ctx);
    }else if(u->screen==SCREEN_REFRESH && (command==PN_SETUI_TURN || command==PN_SETUI_TURN+1 || command==PN_SETUI_TURN_CRISP || command==PN_SETUI_TURN_FAST)){
        changed=old_flags!=ui->flags;
        if(changed){
            pn_frame_rect(&u->canvas,30,TURN_Y-2,624,TURN_H+4,PN_UI_PAPER);
            s=draw_turns(ui,u);
            if(s==PN_OK && refresh_push_mode_class(old_flags)!=refresh_push_mode_class(ui->flags)){
                pn_frame_rect(&u->canvas,30,SAME_PUSH_Y-2,624,SAME_PUSH_NOTE_Y+14-(SAME_PUSH_Y-2),PN_UI_PAPER);
                s=draw_same_page_push_ctrl(ui,u);
                if(s==PN_OK){
                    pn_frame_rect(&u->canvas,30,PUSH_Y-2,624,PUSH_H+4,PN_UI_PAPER);
                    s=draw_white_push_ctrl(ui,u);
                }
            }
        }
    }else if(u->screen==SCREEN_REFRESH && command>=PN_SETUI_LEVEL && command<PN_SETUI_LEVEL+3){
        changed=old_flags!=ui->flags;if(changed){pn_frame_rect(&u->canvas,30,LEVEL_Y-2,624,LEVEL_H+4,PN_UI_PAPER);s=draw_levels(ui,u);}
    }else if(u->screen==SCREEN_LOCK && command>=PN_SETUI_AUTO_LOCK && command<PN_SETUI_AUTO_LOCK+5){
        changed=old_auto_lock!=ui->auto_lock_minutes;
        if(changed){
            pn_frame_rect(&u->canvas,30,LOCK_Y-2,624,LOCK_H+4,PN_UI_PAPER);
            s=draw_auto_lock(ui,u);
            if(s==PN_OK){pn_frame_rect(&u->canvas,30,LOCK_TIP_Y-2,624,LOCK_TIP_H+4,PN_UI_PAPER);s=draw_lock_callout(ui,u);}
        }
    }else if(u->screen==SCREEN_APPEARANCE && shelf_control(command)){
        bool columns=old_shelf.columns!=ui->shelf.columns;changed=columns || old_shelf.style!=ui->shelf.style;
        if((old_shelf.style==PN_SHELF_SPINES)!=(ui->shelf.style==PN_SHELF_SPINES))return show(ui,present,ctx);
        if(columns){pn_frame_rect(&u->canvas,32,AP_DENSITY_Y,620,AP_CONTROL_H,PN_UI_PAPER);s=draw_columns(ui,u);}
        for(unsigned i=0;i<PN_SHELF_STYLE_COUNT && s==PN_OK && changed;i++)if(columns || old_shelf.style==i || ui->shelf.style==i){
            style_tile_t tile=style_tiles[i];pn_frame_rect(&u->canvas,tile.x,tile.y,tile.w,AP_STYLE_H+3,PN_UI_PAPER);s=draw_style(ui,u,i);}
    }else return show(ui,present,ctx);
    pn_w_status_snapshot_t snapshot=pn_w_status_snapshot();
    // 状态带变化不迫使其他静态内容重画，失败仍废弃本次画布的有效标记。
    // Status changes do not force static content to repaint; failures still invalidate the canvas receipt.
    if(s==PN_OK && (snapshot.battery!=u->status.battery || snapshot.wifi!=u->status.wifi || snapshot.charging!=u->status.charging || strcmp(snapshot.clock,u->status.clock))){
        changed=true;pn_frame_rect(&u->canvas,0,0,W,50,PN_UI_PAPER);s=pn_w_status(&u->font,&u->canvas);}
    if(!changed)return PN_OK;
    ui->presented=false;if(s==PN_OK)s=present(ctx,&u->canvas,PN_REFRESH_GL16);if(s==PN_OK){ui->presented=true;u->status=snapshot;}return s;
}
pn_status_t pn_settings_load_flags(pn_media_t *state,const char *dir,uint8_t *flags){
    if(!state || !dir || !*dir || !flags)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(state,PN_MEDIA_READ,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;uint8_t value=0;
    status=pn_input_prefs_files(&files,state,&lease,dir,&io);
    if(status==PN_OK)status=pn_input_prefs_load(&io,&value);
    (void)pn_media_release(state,&lease);
    if(status==PN_EMPTY){value=PN_INPUT_FLAGS_DEFAULT;status=PN_OK;}
    if(option_record(state,dir,false,0,true)!=PN_OK)pn_w_set_theme(PN_THEME_DEFAULT);
    if(status==PN_OK){
        *flags=value;
        if(refresh_record(state,dir,false,0)!=PN_OK)atomic_store(&refresh_options,0);
    }
    return status;
}
pn_status_t pn_settings_load_shelf(pn_media_t *state,const char *dir,pn_shelf_prefs_t *out){
    if(!state || !dir || !*dir || !out)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(state,PN_MEDIA_READ,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;pn_shelf_prefs_t value=pn_shelf_prefs_default();
    s=pn_shelf_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_shelf_prefs_load(&io,&value);
    // 可选目录偏好不可读时仍加载书架外观。/ Unreadable folder preferences must not block shelf startup.
    if(s==PN_OK || s==PN_EMPTY)(void)pn_shelf_folder_load(state,&lease,dir,&value);
    (void)pn_media_release(state,&lease);if(s==PN_EMPTY)s=PN_OK;if(s==PN_OK)*out=value;return s;
}
/// 编辑缓冲含明文密码，离开输入页、保存或关闭时清零。/ Edit buffers hold a plaintext password; wipe them on leaving the entry page, saving or closing.
static void wipe_edit(su_t *u){
    volatile char *p=u->password;
    for(size_t i=0;i<sizeof u->password;i++)p[i]=0;
    memset(u->ssid,0,sizeof u->ssid);
    u->edited_network[0]=0;
    u->password_step=false;
}
static void set_lan_text(su_t *u,const char *ssid){size_t n=strnlen(ssid,PN_NETWORK_SSID_MAX);memcpy(u->lan,ssid,n);u->lan[n]=0;}
/// 只读已保存网络名；口令读出后立即清零。/ Read only the saved network name, wiping the password immediately.
static void reload_lan(su_t *u){
    if(!u->state)return;
    pn_media_lease_t lease;if(pn_media_acquire(u->state,PN_MEDIA_READ,&lease)!=PN_OK)return;
    pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t s=pn_network_files(&files,u->state,&lease,u->dir,&io);
    if(s==PN_OK)s=pn_network_names(&io,&u->networks);
    (void)pn_media_release(u->state,&lease);
    if(s==PN_EMPTY)u->networks=(pn_network_names_t){0};
    if(s==PN_OK || s==PN_EMPTY)set_lan_text(u,u->networks.count?u->networks.names[u->networks.active]:"");
}
/// 保存（空名表示忘记）；失败可能已提交，调用方重读。/ Save (an empty name forgets); failures may have committed, so callers reload.
static pn_status_t save_network(su_t *u,const char *ssid,const char *password){
    if(!u->state)return PN_UNSUPPORTED;
    pn_network_credentials_t c={0};snprintf(c.ssid,sizeof c.ssid,"%s",ssid);snprintf(c.password,sizeof c.password,"%s",password);
    pn_status_t s=pn_network_validate(&c,true);pn_media_lease_t lease;
    if(s==PN_OK)s=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);
    if(s==PN_OK){pn_journal_files_t files;pn_journal_io_t io;s=pn_network_files(&files,u->state,&lease,u->dir,&io);if(s==PN_OK)s=pn_network_replace(&io,*u->edited_network?u->edited_network:NULL,&c);(void)pn_media_release(u->state,&lease);}
    pn_network_wipe(&c);return s;
}
/// 写入当前编辑的名称/密码；成功回网络页并清零输入，失败重读并停留。/ Save the edited name and password; success returns to the network page wiping input, failure reloads and stays.
static pn_status_t commit_wifi(pn_settings_ui_t *ui,su_t *u,pn_settings_present_fn present,void *ctx){
    pn_status_t s=save_network(u,u->ssid,u->password);
    if(s!=PN_OK){reload_lan(u);ui->network_changed=true;snprintf(u->message,sizeof u->message,"%s",s==PN_UNSUPPORTED?"内部存储不可用，不能保存网络":s==PN_LIMIT?"网络列表已满":s==PN_BUSY?"同名网络已存在":s==PN_INVALID?"网络名称或密码格式不受支持":"保存失败，请重试");pn_status_t shown=show(ui,present,ctx);return shown==PN_OK?s:shown;}
    reload_lan(u);ui->network_changed=true;wipe_edit(u);u->test_failed=false;u->screen=SCREEN_WIFI;
    snprintf(u->message,sizeof u->message,"已保存为当前网络。");
    return show(ui,present,ctx);
}
static int settings_keyboard_code(int command){
    int kb_code=PN_KB_NONE;
    if(command>=PN_SETUI_CHAR+32 && command<=PN_SETUI_CHAR+126)kb_code=command-PN_SETUI_CHAR;
    else if(command==PN_SETUI_KB_DELETE)kb_code=PN_KB_DELETE;
    else if(command==PN_SETUI_KB_SHIFT)kb_code=PN_KB_SHIFT;
    else if(command==PN_SETUI_KB_LAYER)kb_code=PN_KB_LAYER;
    else if(command>PN_SETUI_KB_IME_BASE && command<=PN_SETUI_KB_IME_BASE+60)kb_code=-(command-PN_SETUI_KB_IME_BASE);
    return kb_code;
}
static int settings_keyboard_command(int key){
    if(key>=32)return PN_SETUI_CHAR+key;
    if(key==PN_KB_SHIFT)return PN_SETUI_KB_SHIFT;
    if(key==PN_KB_LAYER)return PN_SETUI_KB_LAYER;
    if(key==PN_KB_DELETE)return PN_SETUI_KB_DELETE;
    if(key<=PN_KB_IME_TOGGLE && key>=PN_KB_PUNCT_BASE-PN_KB_PUNCT_COUNT)return PN_SETUI_KB_IME_BASE+(-key);
    return -1;
}
/// 先完成本次组字再检查 SSID 字节上限，超长时保留未提交的拼音。/ Check the byte limit after composing the edit, keeping the pending syllable on overflow.
static bool wifi_name_key(su_t *u,int code){
    pn_keyboard_t next=u->kb;
    char name[sizeof u->ssid+PN_KB_PINYIN_MAX+8];
    strcpy(name,u->ssid);
    bool changed=pn_keyboard_apply(&next,code,name,sizeof name,sizeof name-1);
    if(strlen(name)>PN_NETWORK_SSID_MAX){
        snprintf(u->message,sizeof u->message,"网络名称最多 32 字节");
        return true;
    }
    u->kb=next;strcpy(u->ssid,name);
    return changed;
}
static pn_status_t show_typing(pn_settings_ui_t *ui,su_t *u,const pn_keyboard_t *before,pn_settings_present_fn present,void *ctx){
    if(!ui->presented || u->snapshot_dirty || !before)return show(ui,present,ctx);
    ui->presented=false;
    pn_frame_rect(&u->canvas,0,0,W,KB_Y,PN_UI_PAPER);
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
    pn_status_t s=u->screen==SCREEN_WIFI_EDIT?draw_wifi_edit(u,before):draw_home_motto_edit(u,before);
    pn_w_font_scope_end(&scope);
    if(s==PN_OK)s=present(ctx,&u->canvas,PN_REFRESH_GL16);
    if(s==PN_OK){ui->presented=true;u->status=pn_w_status_snapshot();}
    return s;
}
static pn_status_t wifi_event(pn_settings_ui_t *ui,su_t *u,int command,pn_settings_present_fn present,void *ctx){
    if(u->screen==SCREEN_WIFI){
        if(command>=PN_SETUI_WIFI_SELECT && command<PN_SETUI_WIFI_SELECT+(int)u->networks.count && u->state){
            unsigned index=(unsigned)(command-PN_SETUI_WIFI_SELECT);
            u->forget_armed=false;
            pn_media_lease_t lease;pn_status_t s=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);
            if(s==PN_OK){
                pn_journal_files_t files;pn_journal_io_t io;s=pn_network_files(&files,u->state,&lease,u->dir,&io);
                if(s==PN_OK)s=pn_network_select(&io,u->networks.names[index]);
                (void)pn_media_release(u->state,&lease);
            }
            reload_lan(u);ui->network_changed=true;
            if(s!=PN_OK)snprintf(u->message,sizeof u->message,"网络选择未保存，请重试");
            pn_status_t drawn=show(ui,present,ctx);return s==PN_OK?drawn:s;
        }
        if(command==PN_SETUI_WIFI_EDIT || (command==PN_SETUI_WIFI_ADD && u->networks.count<PN_NETWORK_MAX)){
            u->forget_armed=false;wipe_edit(u);u->reveal=true;pn_keyboard_set_ime(&u->kb,true,false);
            // 预填已保存的名称，便于只改密码。/ Prefill the saved name so only the password needs changing.
            snprintf(u->edited_network,sizeof u->edited_network,"%.*s",PN_NETWORK_SSID_MAX,command==PN_SETUI_WIFI_EDIT?u->lan:"");
            strcpy(u->ssid,u->edited_network);
            u->screen=SCREEN_WIFI_EDIT;return show(ui,present,ctx);
        }
        if(command==PN_SETUI_WIFI_FORGET && *u->lan){
            if(!u->forget_armed){u->forget_armed=true;snprintf(u->message,sizeof u->message,"再点一次确认。忘记后需重新设置才能联网。");return show(ui,present,ctx);}
            u->forget_armed=false;snprintf(u->edited_network,sizeof u->edited_network,"%.*s",PN_NETWORK_SSID_MAX,u->lan);pn_status_t s=save_network(u,"","");reload_lan(u);ui->network_changed=true;
            snprintf(u->message,sizeof u->message,"%s",s==PN_OK?"已忘记网络。":s==PN_UNSUPPORTED?"内部存储不可用，不能修改网络":"操作失败，请重试");
            pn_status_t shown=show(ui,present,ctx);return s==PN_OK?shown:s;
        }
        return PN_EMPTY;
    }
    // 测试中只接受取消；结果由控制层交回。/ While testing only cancellation is accepted; the controller reports the result.
    if(u->testing){if(command!=PN_SETUI_WIFI_TEST_CANCEL)return PN_BUSY;ui->request=PN_SETUI_WIFI_TEST_CANCEL;snprintf(u->message,sizeof u->message,"正在取消测试…");return show(ui,present,ctx);}
    if(command==PN_SETUI_WIFI_FORCE && u->password_step && u->test_failed)return commit_wifi(ui,u,present,ctx);
    char *field=u->password_step?u->password:u->ssid;size_t cap=u->password_step?sizeof u->password:sizeof u->ssid,max=u->password_step?PN_NETWORK_PASSWORD_MAX:PN_NETWORK_SSID_MAX;
    bool changed=false;
    if(command>=PN_SETUI_CHAR+32 || command==PN_SETUI_KB_DELETE || command==PN_SETUI_WIFI_CLEAR)u->test_failed=false;
    pn_keyboard_t before=u->kb;
    int kb_code=settings_keyboard_code(command);
    if(!u->password_step && kb_code!=PN_KB_NONE)changed=wifi_name_key(u,kb_code);
    else if(command>=PN_SETUI_CHAR+32 && command<=PN_SETUI_CHAR+126){
        changed=pn_text_field_append(field,cap,max,command-PN_SETUI_CHAR);
        if(!changed){snprintf(u->message,sizeof u->message,u->password_step?"密码最多 63 位":"网络名称最多 32 字节");changed=true;}
    }
    else if(command==PN_SETUI_KB_DELETE)changed=pn_text_field_delete(field);
    else if(command==PN_SETUI_KB_SHIFT)changed=pn_keyboard_toggle(&u->kb,PN_KB_SHIFT);
    else if(command==PN_SETUI_KB_LAYER)changed=pn_keyboard_toggle(&u->kb,PN_KB_LAYER);
    else if(command==PN_SETUI_WIFI_CLEAR){changed=*field!=0;if(u->password_step){volatile char *p=u->password;for(size_t i=0;i<sizeof u->password;i++)p[i]=0;}else{changed=changed || *u->kb.pinyin;u->ssid[0]=0;u->kb.pinyin[0]=0;u->kb.cand_page=0;}}
    else if(command==PN_SETUI_WIFI_REVEAL && u->password_step){u->reveal=!u->reveal;changed=true;}
    else if(command==PN_SETUI_WIFI_NEXT && !u->password_step){
        if(*u->kb.pinyin){(void)wifi_name_key(u,' ');if(*u->kb.pinyin)return show(ui,present,ctx);}
        if(!*u->ssid){snprintf(u->message,sizeof u->message,"请先输入网络名称");}
        else{u->password_step=true;pn_keyboard_reset(&u->kb);}
        changed=true;
    }
    else if(command==PN_SETUI_WIFI_NEXT){
        size_t n=strlen(u->password);
        if(n && n<8){snprintf(u->message,sizeof u->message,"密码需 8–63 位；开放网络请留空");return show(ui,present,ctx);}
        // 先连接测试，成功才保存；旧记录在此之前保持不变。/ Test the connection first and save only on success; the old record stays untouched until then.
        if(!u->state){snprintf(u->message,sizeof u->message,"内部存储不可用，不能保存网络");pn_status_t shown=show(ui,present,ctx);return shown==PN_OK?PN_UNSUPPORTED:shown;}
        u->testing=true;u->test_failed=false;ui->request=PN_SETUI_WIFI_TEST;
        snprintf(u->message,sizeof u->message,"正在连接“%.32s”验证，最长约 30 秒…",u->ssid);
        return show(ui,present,ctx);
    }
    else return PN_EMPTY;
    return changed?show_typing(ui,u,kb_code==PN_KB_NONE?NULL:&before,present,ctx):PN_OK;
}
pn_status_t pn_settings_ui_open_fast(pn_settings_ui_t *ui,pn_pool_t *pool,pn_media_t *state,const char *dir,pn_font_t *return_slot,
    const pn_settings_snapshot_t *snapshot,const pn_settings_frame_cache_t *frame_cache,pn_settings_present_fn present,void *ctx){
    if(!ui || !pool || !present || (state && (!dir || !*dir)))return PN_INVALID;
    if(ui->impl)return PN_BUSY;
    if(dir && strlen(dir)>=PN_JOURNAL_PATH_MAX)return PN_LIMIT;
    su_t *u=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *u);
    if(!u)return PN_NO_MEMORY;
    memset(u,0,sizeof *u);u->pool=pool;u->state=state;
    if(state)strcpy(u->dir,dir);
    if(frame_cache)u->frame_cache=*frame_cache;
    u->pixels=pn_alloc_tagged(pool,PN_MEM_UI,(size_t)W/2*H);
    pn_status_t status=u->pixels?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK){
        (void)pn_frame_bind(&u->canvas,u->pixels,(size_t)W/2*H,W,H);
        if(return_slot && return_slot->impl){status=pn_font_source_ready(return_slot);if(status==PN_OK)status=pn_font_move(&u->font,return_slot,pool);if(status==PN_OK)status=pn_font_size(&u->font,30);}
        else{pn_text_source_t builtin=pn_font_builtin_source();status=pn_font_open(&u->font,pool,&builtin,30);}
    }
    if(status!=PN_OK){if(u->font.impl && (!return_slot || pn_font_move(return_slot,&u->font,pool)!=PN_OK))pn_font_close(&u->font);pn_free(u->pixels);pn_free(u);return status;}
    u->return_font=return_slot;
    uint8_t flags=0;
    if(snapshot && snapshot->has_flags)flags=snapshot->flags;
    else if(state && pn_settings_load_flags(state,dir,&flags)!=PN_OK){flags=0;snprintf(u->message,sizeof u->message,"设置记录不可读，显示默认值");}
    pn_shelf_prefs_t shelf=pn_shelf_prefs_default();
    if(snapshot && snapshot->has_shelf)shelf=snapshot->shelf;
    else if(state && pn_settings_load_shelf(state,dir,&shelf)!=PN_OK)snprintf(u->message,sizeof u->message,"书架设置不可读，显示默认值");
    if(snapshot && snapshot->has_lan)set_lan_text(u,snapshot->lan);
    else reload_lan(u);
    bool index_wait=false;
    if(snapshot && snapshot->has_index){index_wait=snapshot->index_wait;u->index_known=true;}
    else u->index_known=!state || pn_settings_load_index(state,dir,&index_wait)==PN_OK;
    bool vertical_turn=false;
    if(snapshot && snapshot->has_vertical){vertical_turn=snapshot->vertical_turn;u->vertical_known=true;}
    else u->vertical_known=!state || pn_settings_load_vertical_turn(state,dir,&vertical_turn)==PN_OK;
    uint16_t auto_lock_minutes=PN_AUTO_LOCK_DEFAULT_MIN;
    if(snapshot && snapshot->has_auto_lock){auto_lock_minutes=snapshot->auto_lock_minutes;u->auto_lock_known=true;}
    else u->auto_lock_known=!state || pn_settings_load_auto_lock(state,dir,&auto_lock_minutes)==PN_OK;
    pn_status_bar_prefs_t status_bar=pn_status_bar_prefs_default();
    if(snapshot && snapshot->has_status_bar){status_bar=snapshot->status_bar;u->status_bar_known=true;}
    else u->status_bar_known=!state || pn_settings_load_status_bar(state,dir,&status_bar)==PN_OK;
    pn_gesture_prefs_t gestures=pn_gesture_prefs_default();
    if(snapshot && snapshot->has_gestures){gestures=snapshot->gestures;u->gestures_known=true;}
    else u->gestures_known=!state || pn_settings_load_gestures(state,dir,&gestures)==PN_OK;
    u->appearance=PN_APPEARANCE_SHELF;
    u->sbar_pick_slot=-1;u->gesture_pick_slot=-1;u->status_bar_return_screen=SCREEN_MAIN;u->global_preview_return_screen=SCREEN_GLOBAL_STYLE;u->ble_selected_slot=0xFFu;u->ble.active_slot=0xFFu;u->ble.recent_slot=0xFFu;u->ble.learn.peer_slot=0xFFu;
    pn_home_prefs_t home=pn_home_prefs_default();
    if(snapshot && snapshot->has_home)home=snapshot->home;
    else if(state)(void)pn_home_prefs_load_dir(state,dir,&home);
    u->font.interface_text=true;pn_w_set_brand(home.header);pn_w_set_system_size(home.ui_size);pn_w_set_system_depth(home.ui_depth);
    u->global_style=pn_style_default(PN_STYLE_DEFAULT_PIXELS);
    if(snapshot && snapshot->has_global_style){u->global_style=snapshot->global_style;u->global_style_known=true;}
    else if(state){pn_style_t gs;pn_status_t gstatus=pn_style_global_load(state,dir,&gs);if(gstatus==PN_OK)u->global_style=gs;u->global_style_known=gstatus==PN_OK || gstatus==PN_EMPTY;}
    else u->global_style_known=false;
    pn_landscape_prefs_t landscape=pn_landscape_prefs_active();
    if(state){pn_landscape_prefs_t loaded=pn_landscape_prefs_default();pn_status_t ls=pn_landscape_prefs_load_dir(state,dir,&loaded);if(ls==PN_OK){landscape=loaded;pn_landscape_prefs_set_active(&landscape);}u->landscape_known=ls==PN_OK;}
    else u->landscape_known=false;
    if(snapshot && snapshot->has_about){
        u->about=snapshot->about;
        u->about.version[sizeof u->about.version-1]=0;u->about.storage[sizeof u->about.storage-1]=0;
        u->about.internal[sizeof u->about.internal-1]=0;u->about.screen[sizeof u->about.screen-1]=0;
    }
    if(snapshot && snapshot->has_initial_screen){
        switch(snapshot->initial_screen){
            case PN_SETUI_APPEARANCE:
                u->screen=SCREEN_APPEARANCE;
                if(snapshot->initial_tab>PN_APPEARANCE_FONTS && snapshot->initial_tab<PN_APPEARANCE_COUNT)
                    u->appearance=(pn_appearance_category_t)snapshot->initial_tab;
                break;
            case PN_SETUI_LOCK:u->screen=SCREEN_LOCK;break;
            case PN_SETUI_KEYS:u->screen=SCREEN_KEYS;u->keys_tab=snapshot->initial_tab<KEYS_TAB_COUNT?snapshot->initial_tab:0u;break;
            case PN_SETUI_REFRESH:u->screen=SCREEN_REFRESH;break;
            case PN_SETUI_ABOUT:u->screen=SCREEN_ABOUT;u->about_tab=snapshot->initial_tab<2u?snapshot->initial_tab:0u;break;
            case PN_SETUI_STATUS_BAR:u->screen=SCREEN_STATUS_BAR;u->status_bar_return_screen=SCREEN_MAIN;break;
            case PN_SETUI_WIFI:u->screen=SCREEN_WIFI;u->net_tab=snapshot->initial_tab<2u?snapshot->initial_tab:0u;break;
            case PN_SETUI_GLOBAL_STYLE:u->screen=SCREEN_GLOBAL_STYLE;u->global_style_tab=snapshot->initial_tab<PN_TYPESET_TAB_COUNT?snapshot->initial_tab:0u;break;
            default:break;
        }
    }
    *ui=(pn_settings_ui_t){.impl=u,.active=true,.flags=flags,.shelf=shelf,.home=home,.landscape=landscape,.pending_orientation=pn_ui_orientation(),.index_wait=index_wait,.vertical_turn=vertical_turn,.auto_lock_minutes=auto_lock_minutes,.status_bar=status_bar,.gestures=gestures};
    if(snapshot && snapshot->font_media)
        pn_settings_ui_set_font_catalog(ui,snapshot->font_media,snapshot->font_directory);
    if(u->screen==SCREEN_GLOBAL_STYLE){
        // 直达与字体管理返回都在首次绘制前读取最新正文偏好。/ Reload the body face before the first direct or returning frame.
        ui->global_from_home=snapshot && snapshot->global_from_home;
        pn_status_t prepared=prepare_global_sample_faces(u,true);
        if(prepared==PN_CANCELLED){pn_settings_ui_close(ui);return prepared;}
        if(prepared!=PN_OK)snprintf(u->message,sizeof u->message,"样张字体暂不可用");
    }
    (void)show(ui,present,ctx);return PN_OK;
}
pn_status_t pn_settings_ui_open_cached(pn_settings_ui_t *ui,pn_pool_t *pool,pn_media_t *state,const char *dir,pn_font_t *return_slot,pn_settings_present_fn present,void *ctx){
    return pn_settings_ui_open_fast(ui,pool,state,dir,return_slot,NULL,NULL,present,ctx);
}
pn_status_t pn_settings_ui_open(pn_settings_ui_t *ui,pn_pool_t *pool,pn_media_t *state,const char *dir,pn_settings_present_fn present,void *ctx){return pn_settings_ui_open_fast(ui,pool,state,dir,NULL,NULL,NULL,present,ctx);}
bool pn_settings_ui_global_style(const pn_settings_ui_t *ui,pn_style_t *out){
    if(!ui || !ui->impl || !out)return false;
    const su_t *u=ui->impl;if(!u->global_style_known)return false;
    *out=u->global_style;return true;
}
pn_status_t pn_settings_load_index(pn_media_t *state,const char *dir,bool *wait){
    if(!state || !dir || !wait)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(state,PN_MEDIA_READ,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;bool value=false;s=pn_index_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_index_prefs_load(&io,&value);(void)pn_media_release(state,&lease);
    if(s==PN_EMPTY)s=PN_OK;
    if(s==PN_OK)*wait=value;
    return s;
}
pn_status_t pn_settings_load_vertical_turn(pn_media_t *state,const char *dir,bool *vertical){
    if(!state || !dir || !vertical)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(state,PN_MEDIA_READ,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;bool value=false;s=pn_turn_dir_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_turn_dir_prefs_load(&io,&value);(void)pn_media_release(state,&lease);
    if(s==PN_EMPTY)s=PN_OK;
    if(s==PN_OK)*vertical=value;
    return s;
}
pn_status_t pn_settings_load_auto_lock(pn_media_t *state,const char *dir,uint16_t *minutes){
    if(!state || !dir || !*dir || !minutes)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(state,PN_MEDIA_READ,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;uint16_t value=PN_AUTO_LOCK_DEFAULT_MIN;
    s=pn_auto_lock_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_auto_lock_prefs_load(&io,&value);
    (void)pn_media_release(state,&lease);
    if(s==PN_EMPTY)s=PN_OK;
    if(s==PN_OK)*minutes=value;
    return s;
}
static pn_status_t commit_auto_lock(pn_settings_ui_t *ui,su_t *u,uint16_t next){
    pn_status_t s=PN_UNSUPPORTED;
    if(u->state && u->auto_lock_known){
        pn_media_lease_t lease={0};s=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);
        if(s==PN_OK){pn_journal_files_t files;pn_journal_io_t io;s=pn_auto_lock_prefs_files(&files,u->state,&lease,u->dir,&io);
            if(s==PN_OK)s=pn_auto_lock_prefs_save(&io,next);
            (void)pn_media_release(u->state,&lease);}
    }
    if(s==PN_OK){ui->auto_lock_minutes=next;u->message[0]=0;}
    else{uint16_t reread;if(u->state && pn_settings_load_auto_lock(u->state,u->dir,&reread)==PN_OK)ui->auto_lock_minutes=reread;
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
pn_status_t pn_settings_load_status_bar(pn_media_t *state,const char *dir,pn_status_bar_prefs_t *prefs){
    if(!state || !dir || !*dir || !prefs)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t s=pn_media_acquire(state,PN_MEDIA_READ,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;pn_status_bar_prefs_t v=pn_status_bar_prefs_default();
    s=pn_status_bar_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_status_bar_prefs_load(&io,&v);
    (void)pn_media_release(state,&lease);
    if(s==PN_EMPTY)s=PN_OK;
    if(s==PN_OK)*prefs=v;
    return s;
}
pn_status_t pn_settings_save_status_bar(pn_media_t *state,const char *dir,const pn_status_bar_prefs_t *prefs){
    if(!state || !dir || !*dir || pn_status_bar_prefs_validate(prefs)!=PN_OK)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t s=pn_media_acquire(state,PN_MEDIA_WRITE,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;
    s=pn_status_bar_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_status_bar_prefs_save(&io,prefs);
    (void)pn_media_release(state,&lease);
    return s;
}
pn_status_t pn_settings_load_gestures(pn_media_t *state,const char *dir,pn_gesture_prefs_t *prefs){
    if(!state || !dir || !*dir || !prefs)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t s=pn_media_acquire(state,PN_MEDIA_READ,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;pn_gesture_prefs_t v=pn_gesture_prefs_default();
    s=pn_gesture_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_gesture_prefs_load(&io,&v);
    (void)pn_media_release(state,&lease);
    if(s==PN_EMPTY)s=PN_OK;
    if(s==PN_OK)*prefs=v;
    return s;
}
pn_status_t pn_settings_save_gestures(pn_media_t *state,const char *dir,const pn_gesture_prefs_t *prefs){
    if(!state || !dir || !*dir || pn_gesture_prefs_validate(prefs)!=PN_OK)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t s=pn_media_acquire(state,PN_MEDIA_WRITE,&lease);if(s!=PN_OK)return s;
    pn_journal_files_t files;pn_journal_io_t io;
    s=pn_gesture_prefs_files(&files,state,&lease,dir,&io);if(s==PN_OK)s=pn_gesture_prefs_save(&io,prefs);
    (void)pn_media_release(state,&lease);
    return s;
}
pn_status_t pn_settings_toggle_shake(pn_media_t *state,const char *dir,pn_gesture_prefs_t *prefs){
    if(!prefs)return PN_INVALID;
    pn_gesture_prefs_t next=*prefs;
    next.shake_turn=!next.shake_turn;
    pn_status_t status=pn_settings_save_gestures(state,dir,&next);
    if(status==PN_OK)*prefs=next;
    return status;
}
static pn_status_t commit_status_bar(pn_settings_ui_t *ui,su_t *u,const pn_status_bar_prefs_t *next){
    pn_status_t s=PN_UNSUPPORTED;
    if(u->state && u->status_bar_known){
        pn_media_lease_t lease={0};s=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);
        if(s==PN_OK){pn_journal_files_t files;pn_journal_io_t io;s=pn_status_bar_prefs_files(&files,u->state,&lease,u->dir,&io);
            if(s==PN_OK)s=pn_status_bar_prefs_save(&io,next);
            (void)pn_media_release(u->state,&lease);}
    }
    if(s==PN_OK){ui->status_bar=*next;pn_status_bar_set_active(&ui->status_bar);u->message[0]=0;}
    else{pn_status_bar_prefs_t reread;if(u->state && pn_settings_load_status_bar(u->state,u->dir,&reread)==PN_OK){ui->status_bar=reread;pn_status_bar_set_active(&ui->status_bar);}
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
static pn_status_t commit_gestures(pn_settings_ui_t *ui,su_t *u,const pn_gesture_prefs_t *next){
    if(next->tap_zone==PN_TAP_ZONE_OFF && next->swipe_turn==PN_SWIPE_TURN_OFF && next->key_map==PN_KEY_MAP_OFF){
        snprintf(u->message,sizeof u->message,"至少保留一种翻页方式");
        return PN_LIMIT;
    }
    pn_status_t s=PN_UNSUPPORTED;
    if(u->state && u->gestures_known)s=pn_settings_save_gestures(u->state,u->dir,next);
    if(s==PN_OK){ui->gestures=*next;u->message[0]=0;}
    else{pn_gesture_prefs_t reread;if(u->state && pn_settings_load_gestures(u->state,u->dir,&reread)==PN_OK)ui->gestures=reread;
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
static pn_status_t save(su_t *u,uint8_t flags){
    if(!u->state)return PN_UNSUPPORTED;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;
    status=pn_input_prefs_files(&files,u->state,&lease,u->dir,&io);
    if(status==PN_OK)status=pn_input_prefs_save(&io,flags);
    (void)pn_media_release(u->state,&lease);return status;
}
/* 保存新标志；失败时重读并以已保存值为准。/ Save new flags; on failure re-read and keep the saved value. */
static pn_status_t commit(pn_settings_ui_t *ui,su_t *u,uint8_t next){
    pn_status_t status=save(u,next);
    if(status==PN_OK)ui->flags=next;
    else{uint8_t reread;if(u->state && pn_settings_load_flags(u->state,u->dir,&reread)==PN_OK)ui->flags=reread;snprintf(u->message,sizeof u->message,status==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return status;
}
static pn_status_t commit_shelf(pn_settings_ui_t *ui,su_t *u,pn_shelf_prefs_t next){
    pn_status_t s=PN_UNSUPPORTED;
    if(u->state){pn_media_lease_t lease;s=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);
        if(s==PN_OK){pn_journal_files_t files;pn_journal_io_t io;s=pn_shelf_prefs_files(&files,u->state,&lease,u->dir,&io);
            if(s==PN_OK){
                // 未知版本或读取失败时不写回默认值。/ Never overwrite an unknown or unreadable record with defaults.
                pn_shelf_prefs_t stored;
                s=pn_shelf_prefs_load(&io,&stored);
                if(s==PN_EMPTY || s==PN_OK)s=pn_shelf_prefs_save(&io,&next);
            }
            (void)pn_media_release(u->state,&lease);}}
    if(s==PN_OK)ui->shelf=next;
    else {pn_shelf_prefs_t reread;if(u->state && pn_settings_load_shelf(u->state,u->dir,&reread)==PN_OK)ui->shelf=reread;
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
static pn_status_t commit_home(pn_settings_ui_t *ui,su_t *u,const pn_home_prefs_t *next){
    pn_status_t s=u->state?pn_home_prefs_save_dir(u->state,u->dir,next):PN_UNSUPPORTED;
    if(s==PN_OK){ui->home=*next;pn_w_set_brand(ui->home.header);pn_w_set_system_size(ui->home.ui_size);pn_w_set_system_depth(ui->home.ui_depth);}
    else{pn_home_prefs_t reread;if(u->state && pn_home_prefs_load_dir(u->state,u->dir,&reread)==PN_OK){ui->home=reread;pn_w_set_brand(ui->home.header);pn_w_set_system_size(ui->home.ui_size);pn_w_set_system_depth(ui->home.ui_depth);}
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
static pn_status_t commit_global_style(su_t *u,const pn_style_t *next){
    if(pn_style_validate(next)!=PN_OK)return PN_EMPTY;
    pn_status_t s=u->state?pn_style_global_save(u->state,u->dir,next):PN_UNSUPPORTED;
    if(s==PN_OK){u->global_style=*next;u->global_style_known=true;}
    else{pn_style_t reread;if(u->state && pn_style_global_load(u->state,u->dir,&reread)==PN_OK)u->global_style=reread;
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
static pn_status_t commit_landscape(pn_settings_ui_t *ui,su_t *u,const pn_landscape_prefs_t *next){
    if(pn_landscape_prefs_validate(next)!=PN_OK)return PN_INVALID;
    pn_status_t s=u->state?pn_landscape_prefs_save_dir(u->state,u->dir,next):PN_UNSUPPORTED;
    if(s==PN_OK){ui->landscape=*next;pn_landscape_prefs_set_active(&ui->landscape);u->landscape_known=true;u->message[0]=0;}
    else{pn_landscape_prefs_t reread=pn_landscape_prefs_default();if(u->state && pn_landscape_prefs_load_dir(u->state,u->dir,&reread)==PN_OK){ui->landscape=reread;pn_landscape_prefs_set_active(&ui->landscape);}
        snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
    return s;
}
static void banner_load_page(su_t *u,const char *cursor,bool previous){
    u->banner_count=0;u->banner_more=false;u->banner_has_prev=false;
    const char *bdir=banner_active_dir(u);
    if(!u->wallpaper_media || !u->wallpaper_media->available || !*bdir)return;
    pn_catalog_page_t *page=pn_alloc_tagged(u->pool,PN_MEM_UI,sizeof *page);if(!page)return;
    pn_media_lease_t lease={0};
    if(pn_media_acquire(u->wallpaper_media,PN_MEDIA_READ,&lease)==PN_OK){
        size_t limit=sizeof u->banner_names/sizeof u->banner_names[0];
        pn_status_t s=pn_catalog_image_page_n(u->wallpaper_media,&lease,bdir,cursor,previous,limit,page);
        (void)pn_media_release(u->wallpaper_media,&lease);
        if(s==PN_OK){
            for(size_t i=0;i<page->count;i++){
                if(strlen(page->items[i].name)<PN_HOME_BANNER_MAX){strcpy(u->banner_names[u->banner_count++],page->items[i].name);}
            }
            u->banner_more=page->more;u->banner_has_prev=page->index>0;
        }
    }
    pn_free(page);
}
static pn_status_t capture_global_layout(void *ctx,pn_layout_profile_t *v){
    pn_settings_ui_t *ui=ctx;su_t *u=ui->impl;
    v->style=u->global_style;v->bars=ui->status_bar;
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(u->state,PN_MEDIA_READ,&lease);
    if(s!=PN_OK)return s;
    pn_journal_files_t f;pn_journal_io_t io;
    s=pn_font_preferences_files(&f,u->state,&lease,u->dir,NULL,&io);
    if(s==PN_OK)s=pn_font_preferences_load(&io,u->pool,NULL,&v->fonts);
    (void)pn_media_release(u->state,&lease);
    return s==PN_EMPTY?PN_OK:s;
}
pn_status_t pn_settings_ui_event(pn_settings_ui_t *ui,int command,pn_settings_present_fn present,void *ctx){
    if(!ui || !ui->impl || !ui->active || !present)return PN_INVALID;
    su_t *u=ui->impl;
    if(PN_LAB_AVAILABLE && u->screen==SCREEN_REFRESH && command==PN_SETUI_LAB && !u->orient_modal){
        u->screen=SCREEN_LAB;u->lab_page=0;u->lab_stage=LAB_PREVIEW;
        return show_profile(ui,present,ctx,PN_REFRESH_GC16);
    }
    if(PN_LAB_AVAILABLE && u->screen==SCREEN_LAB){
        if(command==PN_SETUI_BACK){u->screen=SCREEN_REFRESH;return show_profile(ui,present,ctx,PN_REFRESH_GC16);}
        if(command==PN_SETUI_LAB_RUN){
            if(u->lab_stage==LAB_RUNNING)return PN_OK;
            if(u->lab_stage==LAB_ERASE){
                u->lab_stage=LAB_PHOTO;
                return lab_submit(ui,present,ctx,false);
            }
            if(u->lab_mode==LAB_PAGES && u->lab_stage==LAB_PHOTO && u->lab_page<20){
                u->lab_stage=LAB_RUNNING;
                return PN_OK;
            }
            u->lab_page=0;
            u->lab_stage=LAB_SEED;
            pn_status_t result=lab_submit(ui,present,ctx,true);
            if(result!=PN_OK)return result;
            if(u->lab_mode==LAB_PAGES){u->lab_stage=LAB_RUNNING;return PN_OK;}
            u->lab_stage=LAB_ERASE;
            return lab_submit(ui,present,ctx,false);
        }
        if(command==PN_SETUI_LAB_REF){
            if(u->lab_stage!=LAB_PHOTO && u->lab_stage!=LAB_ERASE && u->lab_stage!=LAB_RUNNING)return PN_EMPTY;
            u->lab_stage=LAB_REFERENCE;
            return lab_submit(ui,present,ctx,false);
        }
        if(command==PN_SETUI_LAB_SWAP)u->lab_rotation=(u->lab_rotation+1)%4;
        else if(command==PN_SETUI_LAB_GROUP)u->lab_group=(u->lab_group+1)%PN_LAB_GROUP_COUNT;
        else if(command==PN_SETUI_LAB_PAGES)u->lab_mode=LAB_PAGES;
        else if(command>=PN_SETUI_LAB_MODE && command<PN_SETUI_LAB_MODE+3)u->lab_mode=(unsigned)(command-PN_SETUI_LAB_MODE);
        else return PN_EMPTY;
        u->lab_page=0;u->lab_stage=LAB_PREVIEW;
        return show_profile(ui,present,ctx,PN_REFRESH_GC16);
    }
    if(u->screen==SCREEN_GLOBAL_STYLE && (u->profiles.active || command==PN_LPICK_OPEN)){
        if(!ui->presented)return PN_BUSY;
        bool installed=false;
        pn_status_t s=pn_layout_picker_event(&u->profiles,command==PN_SETUI_BACK?PN_LPICK_BACK:command,u->pool,u->state,u->dir,
            u->style_font_picker.images,NULL,capture_global_layout,ui,&installed);
        if(installed){
            s=pn_style_global_load(u->state,u->dir,&u->global_style);
            if(s==PN_OK)s=pn_settings_load_status_bar(u->state,u->dir,&ui->status_bar);
            if(s==PN_OK){pn_status_bar_set_active(&ui->status_bar);s=prepare_global_sample_faces(u,true);}
            pn_style_font_picker_labels(&u->style_font_picker,&u->global_style);
            snprintf(u->message,sizeof u->message,"%s",s==PN_OK?"已载入全局排版":"已保存，请重新打开排版设置");
        }
        pn_status_t shown=show(ui,present,ctx);return shown!=PN_OK?shown:s;
    }
    // 测试中忽略的输入不清掉“正在连接”提示。/ Inputs ignored during a test keep the connecting notice.
    if(((u->screen==SCREEN_WIFI && u->net_tab==0u) || u->screen==SCREEN_WIFI_SCAN) && command==PN_SETUI_WIFI_SCAN && u->networks.count<PN_NETWORK_MAX && !u->scanning){
        u->scanning=true;u->nearby.count=0;u->message[0]=0;u->screen=SCREEN_WIFI_SCAN;
        ui->request=PN_SETUI_WIFI_SCAN;return show(ui,present,ctx);
    }
    if(u->screen==SCREEN_WIFI_SCAN){
        if(command==PN_SETUI_BACK){
            if(u->scanning)ui->request=PN_SETUI_WIFI_TEST_CANCEL;
            u->scanning=false;u->screen=SCREEN_WIFI;u->message[0]=0;return show(ui,present,ctx);
        }
        if(!u->scanning && command==PN_SETUI_WIFI_ADD){u->screen=SCREEN_WIFI;return wifi_event(ui,u,command,present,ctx);}
        if(!u->scanning && command>=PN_SETUI_WIFI_SCAN_PICK && command<PN_SETUI_WIFI_SCAN_PICK+(int)u->nearby.count){
            wipe_edit(u);strcpy(u->ssid,u->nearby.names[command-PN_SETUI_WIFI_SCAN_PICK]);
            u->password_step=true;u->reveal=false;pn_keyboard_reset(&u->kb);
            u->screen=SCREEN_WIFI_EDIT;return show(ui,present,ctx);
        }
        return PN_EMPTY;
    }
    if(u->testing && command!=PN_SETUI_WIFI_TEST_CANCEL && command!=PN_SETUI_BACK)return PN_BUSY;
    bool local=!*u->message;uint8_t old_flags=ui->flags;pn_shelf_prefs_t old_shelf=ui->shelf;uint16_t old_auto_lock=ui->auto_lock_minutes;u->message[0]=0;pn_status_t status=PN_OK;
    if(u->update.running && command!=PN_SETUI_UPDATE_CANCEL){if(command==PN_SETUI_BACK)ui->request=PN_SETUI_UPDATE_CANCEL;return PN_BUSY;}
    if((u->update.install || u->update.reboot) && u->screen==SCREEN_ABOUT){
        if(command==PN_SETUI_ABOUT_TAB+1)return PN_BUSY;
        if(command==PN_SETUI_BACK){ui->request=PN_SETUI_UPDATE_CANCEL;return PN_BUSY;}
    }
    if(u->testing && command!=PN_SETUI_WIFI_TEST_CANCEL){if(command==PN_SETUI_BACK){ui->request=PN_SETUI_WIFI_TEST_CANCEL;snprintf(u->message,sizeof u->message,"正在取消测试…");pn_status_t shown=show(ui,present,ctx);return shown==PN_OK?PN_BUSY:shown;}return PN_BUSY;}
    // 输入页返回先回到名称步，再回网络页；离开即清零输入。/ Back on the entry page returns to the name step, then the network page, wiping input on leaving.
    if(command==PN_SETUI_BACK && u->screen==SCREEN_WIFI_EDIT){u->test_failed=false;if(u->password_step){volatile char *p=u->password;for(size_t i=0;i<sizeof u->password;i++)p[i]=0;u->password_step=false;pn_keyboard_set_ime(&u->kb,true,false);}else{wipe_edit(u);u->screen=SCREEN_WIFI;}return show(ui,present,ctx);}
    if(command==PN_SETUI_INDEX_WAIT && u->screen==SCREEN_ABOUT){
        pn_status_t status=PN_UNSUPPORTED;pn_media_lease_t lease={0};bool next=!ui->index_wait;
        if(u->state && u->index_known){status=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);if(status==PN_OK){pn_journal_files_t files;pn_journal_io_t io;status=pn_index_prefs_files(&files,u->state,&lease,u->dir,&io);if(status==PN_OK)status=pn_index_prefs_save(&io,next);(void)pn_media_release(u->state,&lease);}}
        if(status==PN_OK){ui->index_wait=next;u->message[0]=0;}else{bool saved;if(u->state && pn_settings_load_index(u->state,u->dir,&saved)==PN_OK)ui->index_wait=saved;snprintf(u->message,sizeof u->message,"设置未保存，请重试");}
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->chapter_gallery){
        int page=command-PN_SETUI_GSTYLE_DESIGN_PICK-PN_CHAPTER_STYLE_COUNT;
        if(page>=0 && page<PN_CHAPTER_PAGES)u->chapter_gallery_page=(uint8_t)page;
        else if(command==PN_SETUI_BACK)u->chapter_gallery=false;
        else if(command>=PN_SETUI_GSTYLE_DESIGN_PICK && pn_chapter_style_available((unsigned)(command-PN_SETUI_GSTYLE_DESIGN_PICK))){
            pn_style_t next=u->global_style;
            next.chapter_style=(uint8_t)(command-PN_SETUI_GSTYLE_DESIGN_PICK);
            status=commit_global_style(u,&next);
            if(status==PN_OK)u->chapter_gallery=false;
            else snprintf(u->message,sizeof u->message,"样式未保存，请重试");
        }else return PN_EMPTY;
        pn_status_t shown=show(ui,present,ctx);
        return status==PN_OK?shown:status;
    }
    if(u->style_font_picking){
        int pick=command-PN_SETUI_GSTYLE_FONT_PICK;
        if(command==PN_SETUI_BACK || pick==PN_STYLE_FONT_BACK){
            pn_style_font_picker_close(&u->style_font_picker);u->style_font_picking=false;u->message[0]=0;
        }else if(pick==PN_STYLE_FONT_PREVIOUS || pick==PN_STYLE_FONT_NEXT){
            status=pn_style_font_picker_page(&u->style_font_picker,pick);
        }else if(pick>=PN_STYLE_FONT_BODY && pick<PN_STYLE_FONT_ROW+6){
            pn_style_t next=u->global_style;
            status=pn_style_font_picker_select(&u->style_font_picker,&next,u->screen==SCREEN_GLOBAL_QUOTE,pick);
            if(status==PN_NO_MEMORY && pick>=PN_STYLE_FONT_ROW && !u->pool->protect_depth && !u->pool->speculative){
                pn_style_fonts_suspend(&u->sample_faces);
                (void)pn_cache_reclaim_pure(u->pool,SIZE_MAX);
                status=pn_style_font_picker_select(&u->style_font_picker,&next,u->screen==SCREEN_GLOBAL_QUOTE,pick);
            }
            if(status==PN_OK)status=commit_global_style(u,&next);
            if(status==PN_OK){
                pn_style_font_picker_labels(&u->style_font_picker,&u->global_style);
                pn_style_font_picker_close(&u->style_font_picker);u->style_font_picking=false;
            }
        }else return PN_EMPTY;
        if(status!=PN_OK)snprintf(u->message,sizeof u->message,"字体未保存，请重试");
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_BLE_SCAN || u->screen==SCREEN_BLE_LEARN ||
       (u->screen==SCREEN_WIFI && (command==PN_SETUI_NET_TAB || command==PN_SETUI_NET_TAB+1 || u->net_tab==1u))){
        pn_status_t bs=ble_handle_event(ui,u,command,present,ctx);
        if(bs!=PN_EMPTY || u->screen==SCREEN_BLE_SCAN || u->screen==SCREEN_BLE_LEARN)return bs;
    }
    if(u->orient_modal){
        if(command==PN_SETUI_ORIENT_CANCEL || command==PN_SETUI_BACK){u->orient_modal=false;return show(ui,present,ctx);}
        if(command==PN_SETUI_ORIENT_CONFIRM){
            pn_status_t s=u->state?pn_orientation_save_dir(u->state,u->dir,u->orient_pending):PN_UNSUPPORTED;
            u->orient_modal=false;
            if(s==PN_OK){ui->pending_orientation=u->orient_pending;ui->request=PN_SETUI_ORIENT_CONFIRM;return PN_OK;}
            snprintf(u->message,sizeof u->message,s==PN_UNSUPPORTED?"内部存储不可用，无法保存屏幕方向":"保存屏幕方向失败，请重试");
            pn_status_t shown=show(ui,present,ctx);return shown==PN_OK?s:shown;
        }
        return PN_EMPTY;
    }
    if(command==PN_SETUI_ORIENT_PORTRAIT || command==PN_SETUI_ORIENT_LAND_R || command==PN_SETUI_ORIENT_LAND_L){
        pn_orientation_t target=command==PN_SETUI_ORIENT_LAND_R?PN_ORIENT_LANDSCAPE_R:command==PN_SETUI_ORIENT_LAND_L?PN_ORIENT_LANDSCAPE_L:PN_ORIENT_PORTRAIT;
        if(target==pn_ui_orientation())return PN_OK;
        u->orient_pending=target;u->orient_modal=true;return show(ui,present,ctx);
    }
    if(command==PN_SETUI_LAND_COLUMNS || command==PN_SETUI_LAND_COLUMNS+1){
        pn_landscape_prefs_t next=ui->landscape;
        next.shelf_columns=(command==PN_SETUI_LAND_COLUMNS+1)?6u:5u;
        if(next.shelf_columns==ui->landscape.shelf_columns)return PN_OK;
        status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(command==PN_SETUI_VERT_FLIP_TURN){
        pn_landscape_prefs_t next=ui->landscape;next.vertical_flip_turn=next.vertical_flip_turn?0u:1u;
        status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(command==PN_SETUI_BACK){
        if(u->screen==SCREEN_GLOBAL_GUIDE || (u->screen==SCREEN_GLOBAL_PREVIEW && u->global_preview_return_screen!=SCREEN_GLOBAL_GUIDE)){pn_style_fonts_close(&u->sample_faces);}
        if(u->screen==SCREEN_GLOBAL_STYLE){close_sample_body(u);if(ui->global_from_home){ui->request=PN_SETUI_HOME;return PN_OK;}}
        if(u->screen==SCREEN_GLOBAL_PREVIEW)pn_paper_close(&u->sample_paper);
        if(u->screen==SCREEN_GLOBAL_BG)pn_background_gallery_close(&u->paper_gallery);
        if(u->screen==SCREEN_STATUS_BAR && u->sbar_pick_slot>=0){u->sbar_pick_slot=-1;return show(ui,present,ctx);}
        if(u->screen==SCREEN_KEYS && u->keys_tab==KEYS_TAB_GESTURES && u->gesture_pick_slot>=0){u->gesture_pick_slot=-1;return show(ui,present,ctx);}
        if(u->screen!=SCREEN_MAIN){
            u->forget_armed=false;u->sbar_pick_slot=-1;u->gesture_pick_slot=-1;
            u->screen=(u->screen==SCREEN_GLOBAL_MARGINS || u->screen==SCREEN_GLOBAL_BG || u->screen==SCREEN_GLOBAL_CHAPTER || u->screen==SCREEN_GLOBAL_GUIDE || u->screen==SCREEN_GLOBAL_QUOTE)?SCREEN_GLOBAL_STYLE
                :u->screen==SCREEN_GLOBAL_PREVIEW?u->global_preview_return_screen
                :u->screen==SCREEN_STATUS_BAR?u->status_bar_return_screen
                :(u->screen==SCREEN_HOME_MOTTO_EDIT || u->screen==SCREEN_HOME_MOTTO_EXCERPTS)?(motto_excerpts_release(u),SCREEN_HOME_MOTTO)
                :(u->screen==SCREEN_HOME_MOTTO || u->screen==SCREEN_HOME_BANNER || u->screen==SCREEN_QUICK)?SCREEN_APPEARANCE
                :SCREEN_MAIN;
            return show(ui,present,ctx);
        }
        ui->active=false;return PN_OK;
    }
    if(command==PN_SETUI_STATUS_BAR){u->status_bar_return_screen=(u->screen==SCREEN_GLOBAL_STYLE)?SCREEN_GLOBAL_STYLE:SCREEN_MAIN;u->sbar_pick_slot=-1;u->sbar_step_mult=1;u->screen=SCREEN_STATUS_BAR;return show(ui,present,ctx);}
    /* 兼容旧命令直达「翻页与按键」对应页签。/ Map legacy sub-screen commands directly to the matching "Page Turn & Keys" tabs. */
    if(command==PN_SETUI_GESTURES){u->gesture_pick_slot=-1;u->keys_tab=KEYS_TAB_GESTURES;u->screen=SCREEN_KEYS;return show(ui,present,ctx);}
    if(command==PN_SETUI_TAP_ZONES){u->gesture_pick_slot=-1;u->keys_tab=KEYS_TAB_TAP_ZONES;u->screen=SCREEN_KEYS;return show(ui,present,ctx);}
    if(command==PN_SETUI_KEY_HIGHLIGHT){u->gesture_pick_slot=-1;u->keys_tab=KEYS_TAB_KEYS;u->screen=SCREEN_KEYS;return show(ui,present,ctx);}
    if(u->screen==SCREEN_STATUS_BAR){
        int action=PN_SBAR_UI_SLOT_BASE;
        while(action<=PN_SBAR_UI_LAST && sbar_commands[action]!=command)action++;
        pn_status_bar_prefs_t next=ui->status_bar;
        bool changed=false;
        if(action>PN_SBAR_UI_LAST || !pn_status_bar_ui_apply(&next,&u->sbar_pick_slot,&u->sbar_step_mult,action,&changed))return PN_EMPTY;
        if(changed)status=commit_status_bar(ui,u,&next);
        pn_status_t shown=show(ui,present,ctx);
        return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_KEYS){
        if(command>=PN_SETUI_KEYS_TAB && command<PN_SETUI_KEYS_TAB+KEYS_TAB_COUNT){
            uint8_t tab=(uint8_t)(command-PN_SETUI_KEYS_TAB);
            u->gesture_pick_slot=-1;
            if(u->keys_tab==tab)return PN_OK;
            u->keys_tab=tab;return show(ui,present,ctx);
        }
        if(command==PN_SETUI_GMODAL_CLOSE){u->gesture_pick_slot=-1;return show(ui,present,ctx);}
        if(command>=PN_SETUI_SWIPE_TURN && command<PN_SETUI_SWIPE_TURN+(int)PN_SWIPE_TURN_COUNT){
            pn_gesture_prefs_t next=ui->gestures;next.swipe_turn=(uint8_t)(command-PN_SETUI_SWIPE_TURN);
            if(next.swipe_turn==ui->gestures.swipe_turn)return PN_OK;
            status=commit_gestures(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command>=PN_SETUI_GSLOT && command<PN_SETUI_GSLOT+(int)PN_GSLOT_COUNT){
            int slot=command-PN_SETUI_GSLOT;
            if(gesture_reserved(&ui->gestures,slot))return PN_EMPTY;
            u->gesture_pick_slot=slot;return show(ui,present,ctx);
        }
        if(command>=PN_SETUI_GACT_PICK && command<PN_SETUI_GACT_PICK+(int)PN_GACT_COUNT && u->gesture_pick_slot>=0 && u->gesture_pick_slot<(int)PN_GSLOT_COUNT){
            pn_gesture_prefs_t next=ui->gestures;next.slots[u->gesture_pick_slot]=(uint8_t)(command-PN_SETUI_GACT_PICK);u->gesture_pick_slot=-1;
            status=commit_gestures(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command>=PN_SETUI_TAP_ZONE_PICK && command<PN_SETUI_TAP_ZONE_PICK+(int)PN_TAP_ZONE_COUNT){
            uint8_t prev_zone=ui->gestures.tap_zone;
            pn_gesture_prefs_t next=ui->gestures;next.tap_zone=(uint8_t)(command-PN_SETUI_TAP_ZONE_PICK);
            if(next.tap_zone==prev_zone)return PN_OK;
            status=commit_gestures(ui,u,&next);
            if(status==PN_OK && u->keys_tab==KEYS_TAB_TAP_ZONES && local && ui->presented && !u->snapshot_dirty && !*u->message){
                pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
                pn_status_t ps=draw_tap_zone_card(&u->font,&u->canvas,ui,prev_zone);
                if(ps==PN_OK)ps=draw_tap_zone_card(&u->font,&u->canvas,ui,ui->gestures.tap_zone);
                pn_w_font_scope_end(&scope);
                if(ps==PN_OK){ui->presented=false;ps=present(ctx,&u->canvas,PN_REFRESH_GL16);if(ps==PN_OK)ui->presented=true;}
                return ps;
            }
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command==PN_SETUI_SHAKE_TOGGLE || (command>=PN_SETUI_SHAKE_SENS && command<PN_SETUI_SHAKE_SENS+(int)PN_SHAKE_SENS_COUNT)){
            pn_gesture_prefs_t prev_g=ui->gestures,next=ui->gestures;
            if(command!=PN_SETUI_SHAKE_TOGGLE && !next.shake_turn)return PN_EMPTY;
            if(command==PN_SETUI_SHAKE_TOGGLE)next.shake_turn=next.shake_turn?0u:1u;
            else next.shake_sensitivity=(uint8_t)(command-PN_SETUI_SHAKE_SENS);
            if(!memcmp(&prev_g,&next,sizeof next))return PN_OK;
            status=commit_gestures(ui,u,&next);
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        pn_gesture_prefs_t prev_g=ui->gestures,next=ui->gestures;bool handled=true;
        static const uint8_t speed_steps[]={PN_AUTO_TURN_MIN_SEC,5,10,15,20,30,45,60,90,PN_AUTO_TURN_MAX_SEC};
        if(command>=PN_SETUI_KEY_MAP && command<PN_SETUI_KEY_MAP+(int)PN_KEY_MAP_COUNT)next.key_map=(uint8_t)(command-PN_SETUI_KEY_MAP);
        else if(command>=PN_SETUI_KEY2_SHORT && command<PN_SETUI_KEY2_SHORT+5)next.key2_short_action=(uint8_t)(command-PN_SETUI_KEY2_SHORT);
        else if(command>=PN_SETUI_KEY2_LONG && command<PN_SETUI_KEY2_LONG+(int)PN_KEY2_LONG_COUNT)next.key2_long_action=(uint8_t)(command-PN_SETUI_KEY2_LONG);
        else if(command>=PN_SETUI_LP_MODE && command<PN_SETUI_LP_MODE+(int)PN_LP_COUNT)next.long_press_mode=(uint8_t)(command-PN_SETUI_LP_MODE);
        else if(command==PN_SETUI_AUTO_TURN_DEC){
            uint8_t cur=next.auto_turn_sec,prev=speed_steps[0];
            for(unsigned i=0;i<sizeof speed_steps;i++)if(speed_steps[i]<cur)prev=speed_steps[i];
            next.auto_turn_sec=prev;
        }else if(command==PN_SETUI_AUTO_TURN_INC){
            uint8_t cur=next.auto_turn_sec,nxt=PN_AUTO_TURN_MAX_SEC;
            for(int i=(int)sizeof speed_steps-1;i>=0;i--)if(speed_steps[i]>cur)nxt=speed_steps[i];
            next.auto_turn_sec=nxt;
        }else handled=false;
        if(handled){
            if(!memcmp(&prev_g,&next,sizeof next))return PN_OK;
            status=commit_gestures(ui,u,&next);
            if(status==PN_OK && local && ui->presented && !u->snapshot_dirty && !*u->message && !pn_ui_landscape()){
                bool partial_ok=false;
                pn_status_t ps=PN_OK;
                pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,u->pool,NULL);
                if(u->keys_tab==KEYS_TAB_KEYS && prev_g.key_map!=ui->gestures.key_map){
                    partial_ok=true;pn_frame_rect(&u->canvas,30,KT_KEY_MAP_Y-2,624,KT_KEY_MAP_H+4,PN_UI_PAPER);
                    ps=pn_w_segments(&u->font,&u->canvas,key_map_names,key_map_notes,PN_KEY_MAP_COUNT,(int)ui->gestures.key_map,KT_KEY_MAP_Y,KT_KEY_MAP_H);
                }else if(u->keys_tab==KEYS_TAB_KEYS && prev_g.key2_short_action!=ui->gestures.key2_short_action){
                    partial_ok=true;pn_frame_rect(&u->canvas,30,KT_KEY2_SHORT_Y-2,624,KT_KEY2_SHORT_H+4,PN_UI_PAPER);
                    ps=pn_w_segments(&u->font,&u->canvas,key2_short_names,key2_short_notes,5,(int)ui->gestures.key2_short_action,KT_KEY2_SHORT_Y,KT_KEY2_SHORT_H);
                    if(ps==PN_OK)ps=draw_keys_tip_summary(&u->font,&u->canvas,&ui->gestures);
                }else if(u->keys_tab==KEYS_TAB_KEYS && prev_g.key2_long_action!=ui->gestures.key2_long_action){
                    partial_ok=true;pn_frame_rect(&u->canvas,30,KT_KEY2_LONG_Y-2,624,KT_KEY2_LONG_H+4,PN_UI_PAPER);
                    ps=pn_w_segments(&u->font,&u->canvas,key2_long_names,key2_long_notes,PN_KEY2_LONG_COUNT,(int)ui->gestures.key2_long_action,KT_KEY2_LONG_Y,KT_KEY2_LONG_H);
                    if(ps==PN_OK)ps=draw_keys_tip_summary(&u->font,&u->canvas,&ui->gestures);
                }else if(u->keys_tab==KEYS_TAB_HIGHLIGHT && prev_g.long_press_mode!=ui->gestures.long_press_mode){
                    partial_ok=true;pn_frame_rect(&u->canvas,30,HL_LP_Y-2,624,HL_LP_H+4,PN_UI_PAPER);
                    ps=pn_w_segments(&u->font,&u->canvas,lp_disp_names,lp_disp_notes,PN_LP_COUNT,lp_disp_index(ui->gestures.long_press_mode),HL_LP_Y,HL_LP_H);
                }else if(u->keys_tab==KEYS_TAB_HIGHLIGHT && prev_g.auto_turn_sec!=ui->gestures.auto_turn_sec){
                    partial_ok=true;ps=draw_auto_turn_box(&u->font,&u->canvas,&ui->gestures);
                }
                pn_w_font_scope_end(&scope);
                if(partial_ok){
                    if(ps==PN_OK){ui->presented=false;ps=present(ctx,&u->canvas,PN_REFRESH_GL16);if(ps==PN_OK)ui->presented=true;}
                    return ps;
                }
            }
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
    }
    if(command==PN_SETUI_GLOBAL_STYLE){status=prepare_global_sample_faces(u,true);if(status!=PN_OK)return status;u->global_style_tab=PN_TYPESET_TAB_BASIC;u->screen=SCREEN_GLOBAL_STYLE;return show(ui,present,ctx);}
    if(command==PN_SETUI_GSTYLE_PREVIEW && (u->screen==SCREEN_GLOBAL_STYLE || u->screen==SCREEN_GLOBAL_MARGINS || u->screen==SCREEN_GLOBAL_CHAPTER || u->screen==SCREEN_GLOBAL_QUOTE || u->screen==SCREEN_GLOBAL_GUIDE)){
        status=prepare_global_sample_faces(u,false);if(status!=PN_OK)return status;
        status=prepare_global_paper(u,&u->global_style,&u->sample_paper);
        if(status==PN_CANCELLED){pn_style_fonts_close(&u->sample_faces);return status;}
        u->global_preview_return_screen=u->screen;u->screen=SCREEN_GLOBAL_PREVIEW;return show(ui,present,ctx);
    }
    if(u->screen==SCREEN_GLOBAL_STYLE){
        if(command>=PN_SETUI_GSTYLE_TAB && command<PN_SETUI_GSTYLE_TAB+PN_TYPESET_TAB_COUNT){
            uint8_t tab=(uint8_t)(command-PN_SETUI_GSTYLE_TAB);
            if(u->global_style_tab==tab)return PN_OK;
            u->global_style_tab=tab;return show(ui,present,ctx);
        }
        if(command==PN_SETUI_GSTYLE_MARGINS){u->screen=SCREEN_GLOBAL_MARGINS;return show(ui,present,ctx);}
        if(command==PN_SETUI_GSTYLE_BG){
            if(u->wallpaper_media && u->wallpaper_media->available)
                status=pn_background_gallery_open(&u->paper_gallery,u->pool,u->wallpaper_media);
            if(status==PN_CANCELLED)return status;
            if(status!=PN_OK)snprintf(u->message,sizeof u->message,"读取背景图库失败，请重试");
            u->screen=SCREEN_GLOBAL_BG;return show(ui,present,ctx);
        }
        if(command==PN_SETUI_GSTYLE_FONTS){
            if(!u->style_font_picker.directory || !u->style_font_picker.images || !u->style_font_picker.images->available){
                snprintf(u->message,sizeof u->message,"字体目录暂不可用");
                return show(ui,present,ctx);
            }
            ui->request=command;return PN_OK;
        }
        if(command==PN_SETUI_GSTYLE_CHAPTER || command==PN_SETUI_GSTYLE_QUOTE){
            u->screen=command==PN_SETUI_GSTYLE_CHAPTER?SCREEN_GLOBAL_CHAPTER:SCREEN_GLOBAL_QUOTE;
            pn_style_font_picker_labels(&u->style_font_picker,&u->global_style);return show(ui,present,ctx);
        }
        if(command==PN_SETUI_GSTYLE_GUIDE){status=prepare_global_sample_faces(u,false);if(status!=PN_OK)return status;u->screen=SCREEN_GLOBAL_GUIDE;return show(ui,present,ctx);}
        if(command==PN_SETUI_COLUMN_SINGLE || command==PN_SETUI_COLUMN_DUAL){
            pn_landscape_prefs_t next=ui->landscape;
            next.columns=command==PN_SETUI_COLUMN_DUAL?PN_LAND_COL_DUAL:PN_LAND_COL_SINGLE;
            if(next.columns==ui->landscape.columns)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command==PN_SETUI_GUTTER_DEC || command==PN_SETUI_GUTTER_INC){
            pn_landscape_prefs_t next=ui->landscape;
            int g=(int)next.gutter_px+(command==PN_SETUI_GUTTER_INC?(int)PN_LAND_GUTTER_STEP:-(int)PN_LAND_GUTTER_STEP);
            if(g<(int)PN_LAND_GUTTER_MIN)g=(int)PN_LAND_GUTTER_MIN;
            if(g>(int)PN_LAND_GUTTER_MAX)g=(int)PN_LAND_GUTTER_MAX;
            g&=~1;
            if((uint16_t)g==ui->landscape.gutter_px)return PN_OK;
            next.gutter_px=(uint16_t)g;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command>=PN_SETUI_DIVIDER && command<=PN_SETUI_DIVIDER+2){
            pn_landscape_prefs_t next=ui->landscape;
            next.divider_style=(uint8_t)(command-PN_SETUI_DIVIDER);
            if(next.divider_style==ui->landscape.divider_style)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        pn_style_t next=u->global_style;bool handled=true;
        if(command==PN_SETUI_GSTYLE_RESET){next=pn_style_default(PN_STYLE_DEFAULT_PIXELS);}
        else if(command==PN_SETUI_DIRECTION){next.vertical=!next.vertical;}
        else if(command==PN_SETUI_DIRECTION_H || command==PN_SETUI_DIRECTION_V){
            bool vertical=(command==PN_SETUI_DIRECTION_V);
            if(next.vertical==vertical)return PN_OK;
            next.vertical=vertical;
        }
        else if(command==PN_SETUI_GSTYLE_BARS){next.hide_bars=next.hide_bars?0:1;}
        else if(command==PN_SETUI_GSTYLE_IMAGES){next.hide_images=next.hide_images?0:1;}
        else if(command>=PN_SETUI_GSTYLE_PRESET && command<PN_SETUI_GSTYLE_PRESET+3){
            static const uint16_t p_px[3]={44,36,56},p_ln[3]={145,125,160},p_gp[3]={40,20,40},p_mg[3]={32,24,32};
            unsigned idx=(unsigned)(command-PN_SETUI_GSTYLE_PRESET);
            next.pixels=p_px[idx];next.line_percent=p_ln[idx];next.gap_percent=p_gp[idx];next.indent_em=2;pn_style_set_margins_lr(&next,(int)p_mg[idx]);next.tracking_percent=0;
        }else if(command>=PN_SETUI_GSTYLE_ADJ && command<PN_SETUI_GSTYLE_ADJ+16){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_ADJ)/2;bool up=((command-PN_SETUI_GSTYLE_ADJ)&1)!=0;
            if(item==0){int v=(int)next.pixels+(up?2:-2);if(v>=28 && v<=PN_STYLE_BODY_MAX_PIXELS)next.pixels=(uint16_t)v;}
            else if(item==1){int v=(int)next.line_percent+(up?5:-5);if(v>=100 && v<=220)next.line_percent=(uint16_t)v;}
            else if(item==2){int v=(int)next.gap_percent+(up?5:-5);if(v>=0 && v<=100)next.gap_percent=(uint16_t)v;}
            else if(item==3){unsigned level=next.margin<=20?0u:next.margin<=32?1u:2u;static const int ms[3]={20,32,48};level=up?(level+1u)%3u:(level+2u)%3u;pn_style_set_margins_lr(&next,ms[level]);}
            else if(item==4){int v=(int)next.indent_em+(up?1:-1);if(v>=0 && v<=2)next.indent_em=(uint16_t)v;}
            else if(item==5){int v=(int)next.tracking_percent+(up?5:-5);if(v>=-20 && v<=50)next.tracking_percent=(int16_t)v;}
            else if(item==6){int v=(int)next.weight+(up?1:-1);if(v<PN_WEIGHT_MIN)v=PN_WEIGHT_MIN;if(v>PN_WEIGHT_MAX)v=PN_WEIGHT_MAX;next.weight=(int16_t)v;}
            else if(item==7){next.clarity=(uint16_t)((next.clarity+(up?1u:3u))%4u);}
        }else if(command>=PN_SETUI_GSTYLE_EXT && command<PN_SETUI_GSTYLE_EXT+6){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_EXT)/2;bool up=((command-PN_SETUI_GSTYLE_EXT)&1)!=0;
            if(item==0)next.reading_line=(uint16_t)((next.reading_line+(up?1u:3u))%4u);
            else if(item==1)next.reading_line_shade=(uint16_t)((next.reading_line_shade+(up?1u:3u))%4u);
            else{int v=(int)next.reading_line_offset+(up?2:-2);if(v>=-8 && v<=8)next.reading_line_offset=(int16_t)v;}
        }else handled=false;
        if(handled){status=commit_global_style(u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
    }
    if((u->screen==SCREEN_GLOBAL_CHAPTER || u->screen==SCREEN_GLOBAL_QUOTE) && command==PN_SETUI_GSTYLE_FONT){
        u->style_font_picking=true;u->message[0]=0;
        status=pn_style_font_picker_page(&u->style_font_picker,0);
        if(status!=PN_OK)snprintf(u->message,sizeof u->message,"无法读取字体列表");
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_GLOBAL_CHAPTER){
        if(command==PN_SETUI_GSTYLE_DESIGNS){u->chapter_gallery_page=pn_chapter_gallery_page(u->global_style.chapter_style);u->chapter_gallery=true;return show(ui,present,ctx);}
        if(command==PN_SETUI_COLUMN_SINGLE || command==PN_SETUI_COLUMN_DUAL){
            pn_landscape_prefs_t next=ui->landscape;
            next.columns=command==PN_SETUI_COLUMN_DUAL?PN_LAND_COL_DUAL:PN_LAND_COL_SINGLE;
            if(next.columns==ui->landscape.columns)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command==PN_SETUI_GUTTER_DEC || command==PN_SETUI_GUTTER_INC){
            pn_landscape_prefs_t next=ui->landscape;
            int g=(int)next.gutter_px+(command==PN_SETUI_GUTTER_INC?(int)PN_LAND_GUTTER_STEP:-(int)PN_LAND_GUTTER_STEP);
            if(g<(int)PN_LAND_GUTTER_MIN)g=(int)PN_LAND_GUTTER_MIN;
            if(g>(int)PN_LAND_GUTTER_MAX)g=(int)PN_LAND_GUTTER_MAX;
            g&=~1;
            if((uint16_t)g==ui->landscape.gutter_px)return PN_OK;
            next.gutter_px=(uint16_t)g;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command>=PN_SETUI_DIVIDER && command<=PN_SETUI_DIVIDER+2){
            pn_landscape_prefs_t next=ui->landscape;
            next.divider_style=(uint8_t)(command-PN_SETUI_DIVIDER);
            if(next.divider_style==ui->landscape.divider_style)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        pn_style_t next=u->global_style;bool handled=true;
        if(command==PN_SETUI_GSTYLE_CHAPTER_RESET){
            next.chapter_scale_percent=0;next.chapter_align=0;next.chapter_bold=0;next.chapter_gap=0;
            next.chapter_style=0;next.chapter_face=0;next.chapter_italic=0;
            next.chapter_font=(pn_book_id_t){0};
        }else if(command>=PN_SETUI_GSTYLE_TYPE_ADJ && command<PN_SETUI_GSTYLE_TYPE_ADJ+6){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_TYPE_ADJ);
            status=pn_style_adjust_type(&next,item/2u,(item&1u)!=0);
        }else if(command>=PN_SETUI_GSTYLE_CADJ+4 && command<PN_SETUI_GSTYLE_CADJ+12){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_CADJ)/2;bool up=((command-PN_SETUI_GSTYLE_CADJ)&1)!=0;
            switch(item){
                case 2:{int cur=next.chapter_scale_percent?(int)next.chapter_scale_percent:125;int v=cur+(up?5:-5);if(v>=100 && v<=180)next.chapter_scale_percent=(uint8_t)v;break;}
                case 3:next.chapter_align=(uint8_t)((next.chapter_align+(up?1u:3u))%4u);break;
                case 4:next.chapter_bold=next.chapter_bold?0u:1u;break;
                case 5:next.chapter_gap=(uint8_t)((next.chapter_gap+(up?1u:3u))%4u);break;
                default:return PN_EMPTY;
            }
        }else handled=false;
        if(handled){
            if(status==PN_OK && pn_style_validate(&next)==PN_OK)status=commit_global_style(u,&next);
            if(command==PN_SETUI_GSTYLE_CHAPTER_RESET)pn_style_font_picker_labels(&u->style_font_picker,&u->global_style);
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
    }
    if(u->screen==SCREEN_GLOBAL_QUOTE){
        pn_style_t next=u->global_style;
        if(command==PN_SETUI_GSTYLE_QUOTE_RESET){next.quote_flags=0;next.quote_face=0;next.quote_scale_percent=0;next.quote_font=(pn_book_id_t){0};}
        else if(command>=PN_SETUI_GSTYLE_TYPE_ADJ+6 && command<PN_SETUI_GSTYLE_TYPE_ADJ+16){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_TYPE_ADJ);
            status=pn_style_adjust_type(&next,item/2u,(item&1u)!=0);
        }else return PN_EMPTY;
        if(status==PN_OK)status=commit_global_style(u,&next);
        if(command==PN_SETUI_GSTYLE_QUOTE_RESET)pn_style_font_picker_labels(&u->style_font_picker,&u->global_style);
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_GLOBAL_GUIDE){
        if(command==PN_SETUI_COLUMN_SINGLE || command==PN_SETUI_COLUMN_DUAL){
            pn_landscape_prefs_t next=ui->landscape;
            next.columns=command==PN_SETUI_COLUMN_DUAL?PN_LAND_COL_DUAL:PN_LAND_COL_SINGLE;
            if(next.columns==ui->landscape.columns)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command==PN_SETUI_GUTTER_DEC || command==PN_SETUI_GUTTER_INC){
            pn_landscape_prefs_t next=ui->landscape;
            int g=(int)next.gutter_px+(command==PN_SETUI_GUTTER_INC?(int)PN_LAND_GUTTER_STEP:-(int)PN_LAND_GUTTER_STEP);
            if(g<(int)PN_LAND_GUTTER_MIN)g=(int)PN_LAND_GUTTER_MIN;
            if(g>(int)PN_LAND_GUTTER_MAX)g=(int)PN_LAND_GUTTER_MAX;
            g&=~1;
            if((uint16_t)g==ui->landscape.gutter_px)return PN_OK;
            next.gutter_px=(uint16_t)g;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command>=PN_SETUI_DIVIDER && command<=PN_SETUI_DIVIDER+2){
            pn_landscape_prefs_t next=ui->landscape;
            next.divider_style=(uint8_t)(command-PN_SETUI_DIVIDER);
            if(next.divider_style==ui->landscape.divider_style)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        pn_style_t next=u->global_style;bool handled=true;
        if(command==PN_SETUI_GSTYLE_GUIDE_RESET){
            next.reading_line=0;next.reading_line_offset=0;next.reading_line_shade=0;
            next.reading_line_thickness_extra=0;next.reading_line_follow=0;
            next.reading_line_dash=0;next.reading_line_gap=0;
        }else if(command>=PN_SETUI_GSTYLE_GUIDE_STYLE && command<PN_SETUI_GSTYLE_GUIDE_STYLE+4){
            next.reading_line=(uint16_t)(command-PN_SETUI_GSTYLE_GUIDE_STYLE);
        }else if(command>=PN_SETUI_GSTYLE_GUIDE_ADJ && command<PN_SETUI_GSTYLE_GUIDE_ADJ+12){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_GUIDE_ADJ)/2;bool up=((command-PN_SETUI_GSTYLE_GUIDE_ADJ)&1)!=0;
            if(!pn_typeset_guide_enabled(&next,item/2u))return PN_EMPTY;
            switch(item){
                case 0:{int v=(int)next.reading_line_thickness_extra+(up?1:-1);if(v>=0 && v<=2)next.reading_line_thickness_extra=(uint8_t)v;else status=PN_EMPTY;break;}
                case 1:next.reading_line_shade=(uint16_t)((next.reading_line_shade+(up?1u:3u))%4u);break;
                case 2:{int cur=pn_style_guide_dash(&next);int v=cur+(up?2:-2);if(v>=4 && v<=40)next.reading_line_dash=(uint8_t)v;else status=PN_EMPTY;break;}
                case 3:{int cur=pn_style_guide_gap(&next);int v=cur+(up?2:-2);if(v>=4 && v<=40)next.reading_line_gap=(uint8_t)v;else status=PN_EMPTY;break;}
                case 4:{int v=(int)next.reading_line_offset+(up?2:-2);if(v>=-8 && v<=8)next.reading_line_offset=(int16_t)v;else status=PN_EMPTY;break;}
                default:next.reading_line_follow=next.reading_line_follow?0u:1u;break;
            }
        }else handled=false;
        if(handled){
            if(status==PN_OK && pn_style_validate(&next)==PN_OK)status=commit_global_style(u,&next);
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        return PN_EMPTY;
    }
    if(u->screen==SCREEN_GLOBAL_MARGINS){
        if(command>=PN_SETUI_GSTYLE_MSTEP && command<PN_SETUI_GSTYLE_MSTEP+3){
            u->margin_step_mult=pn_margin_step_select(u->margin_step_mult,(unsigned)(command-PN_SETUI_GSTYLE_MSTEP));
            return show(ui,present,ctx);
        }
        if(command==PN_SETUI_COLUMN_SINGLE || command==PN_SETUI_COLUMN_DUAL){
            pn_landscape_prefs_t next=ui->landscape;
            next.columns=command==PN_SETUI_COLUMN_DUAL?PN_LAND_COL_DUAL:PN_LAND_COL_SINGLE;
            if(next.columns==ui->landscape.columns)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command==PN_SETUI_GUTTER_DEC || command==PN_SETUI_GUTTER_INC){
            pn_landscape_prefs_t next=ui->landscape;
            int g=(int)next.gutter_px+(command==PN_SETUI_GUTTER_INC?(int)PN_LAND_GUTTER_STEP:-(int)PN_LAND_GUTTER_STEP);
            if(g<(int)PN_LAND_GUTTER_MIN)g=(int)PN_LAND_GUTTER_MIN;
            if(g>(int)PN_LAND_GUTTER_MAX)g=(int)PN_LAND_GUTTER_MAX;
            g&=~1;
            if((uint16_t)g==ui->landscape.gutter_px)return PN_OK;
            next.gutter_px=(uint16_t)g;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command>=PN_SETUI_DIVIDER && command<=PN_SETUI_DIVIDER+2){
            pn_landscape_prefs_t next=ui->landscape;
            next.divider_style=(uint8_t)(command-PN_SETUI_DIVIDER);
            if(next.divider_style==ui->landscape.divider_style)return PN_OK;
            status=commit_landscape(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        pn_style_t next=u->global_style;bool handled=true;
        if(command==PN_SETUI_GSTYLE_MARGINS_RESET){
            next.explicit_edges=0;next.margin_top=0;next.margin_bottom=0;pn_style_set_margins_lr(&next,32);
            next.bg_margin_top=0;next.bg_margin_bottom=0;next.bg_margin_left=0;next.bg_margin_right=0;
        }else if(command>=PN_SETUI_GSTYLE_MADJ && command<PN_SETUI_GSTYLE_MADJ+16){
            unsigned item=(unsigned)(command-PN_SETUI_GSTYLE_MADJ)/2;bool up=((command-PN_SETUI_GSTYLE_MADJ)&1)!=0;
            int step=2*pn_margin_step_mult(u->margin_step_mult),delta=up?step:-step;
            if(!pn_style_adjust_margin(&next,item,delta))return PN_OK;
        }else handled=false;
        if(handled){if(pn_style_validate(&next)==PN_OK)status=commit_global_style(u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
    }
    if(u->screen==SCREEN_GLOBAL_BG){
        if(command==PN_SETUI_GSTYLE_BG_PREV || command==PN_SETUI_GSTYLE_BG_NEXT){
            bool previous=command==PN_SETUI_GSTYLE_BG_PREV;
            if(!pn_background_gallery_can_page(&u->paper_gallery,previous))return PN_EMPTY;
            status=pn_background_gallery_page(&u->paper_gallery,previous);
            return status==PN_OK?show(ui,present,ctx):status;
        }
        pn_style_t next=u->global_style;
        if(command>=PN_SETUI_GSTYLE_BG_ITEM && command<=PN_SETUI_GSTYLE_BG_ITEM+(int)PN_READING_BACKGROUND_COUNT){
            next.background=(uint16_t)pn_reading_background_id((unsigned)(command-PN_SETUI_GSTYLE_BG_ITEM));
            memset(next.background_name,0,sizeof next.background_name);memset(&next.background_identity,0,sizeof next.background_identity);
        }else if(command>=PN_SETUI_GSTYLE_BG_EXTERNAL && command<PN_SETUI_GSTYLE_BG_EXTERNAL+6){
            status=pn_background_gallery_choose(&u->paper_gallery,(unsigned)(command-PN_SETUI_GSTYLE_BG_EXTERNAL),&next);
            pn_paper_t candidate={0};
            if(status==PN_OK)status=prepare_global_paper(u,&next,&candidate);
            pn_paper_close(&candidate);
            if(status==PN_CANCELLED)return status;
            if(status!=PN_OK){
                snprintf(u->message,sizeof u->message,"这张背景无法应用，请重新选择");
                (void)show(ui,present,ctx);
                return status;
            }
        }else return PN_EMPTY;
        status=commit_global_style(u,&next);
        if(status==PN_OK){pn_background_gallery_close(&u->paper_gallery);u->screen=SCREEN_GLOBAL_STYLE;}
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(pn_ui_landscape() && u->screen==SCREEN_APPEARANCE && command>=PN_APPEARANCE_NAV && command<PN_APPEARANCE_NAV+PN_APPEARANCE_COUNT){
        pn_appearance_category_t category=(pn_appearance_category_t)(command-PN_APPEARANCE_NAV);
        if(category==PN_APPEARANCE_FONTS){ui->request=PN_SETUI_FONTS;return PN_OK;}
        if(category==u->appearance)return PN_OK;
        u->appearance=category;u->message[0]=0;return show(ui,present,ctx);
    }
    if(u->screen==SCREEN_APPEARANCE && command==QUICK_OPEN){
        u->screen=SCREEN_QUICK;u->quick_slot=0;return show(ui,present,ctx);
    }
    if(u->screen==SCREEN_QUICK){
        if(command>=QUICK_SLOT && command<QUICK_PICK){u->quick_slot=command-QUICK_SLOT;return show(ui,present,ctx);}
        if(command==QUICK_RESET || (command>=QUICK_PICK && command<QUICK_PICK+PN_QUICK_COUNT)){
            pn_home_prefs_t next=ui->home;
            next.shortcuts=command==QUICK_RESET?0:pn_home_assign(next.shortcuts,u->quick_slot,command-QUICK_PICK);
            status=commit_home(ui,u,&next);
            pn_status_t shown=show(ui,present,ctx);
            return status==PN_OK?shown:status;
        }
        return PN_OK;
    }
    if(command==PN_SETUI_HOME_MOTTO){u->screen=SCREEN_HOME_MOTTO;return show(ui,present,ctx);}
    if(u->screen==SCREEN_HOME_MOTTO){
        if(command==PN_SETUI_MOTTO_RESET){pn_home_prefs_t next=ui->home;next.header[0]=0;status=commit_home(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
        if(command>=PN_SETUI_MOTTO_PRESET && command<PN_SETUI_MOTTO_PRESET+6){pn_home_prefs_t next=ui->home;snprintf(next.header,sizeof next.header,"%s",motto_presets[command-PN_SETUI_MOTTO_PRESET]);status=commit_home(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
        if(command==PN_SETUI_MOTTO_EDIT){snprintf(u->motto_draft,sizeof u->motto_draft,"%s",ui->home.header);pn_keyboard_set_ime(&u->kb,true,true);u->screen=SCREEN_HOME_MOTTO_EDIT;return show(ui,present,ctx);}
        if(command==PN_SETUI_MOTTO_EXCERPTS){motto_excerpts_load(u);u->screen=SCREEN_HOME_MOTTO_EXCERPTS;return show(ui,present,ctx);}
    }
    if(u->screen==SCREEN_HOME_MOTTO_EXCERPTS){
        unsigned pages=u->motto_excerpt_count?(unsigned)((u->motto_excerpt_count+5u)/6u):1u;
        if(command==PN_SETUI_MOTTO_EXCERPT_PREV){if(u->motto_excerpt_page==0u)return PN_EMPTY;u->motto_excerpt_page--;return show(ui,present,ctx);}
        if(command==PN_SETUI_MOTTO_EXCERPT_NEXT){if(u->motto_excerpt_page+1u>=pages)return PN_EMPTY;u->motto_excerpt_page++;return show(ui,present,ctx);}
        if(command>=PN_SETUI_MOTTO_EXCERPT_ITEM && command<PN_SETUI_MOTTO_EXCERPT_ITEM+6){
            size_t idx=(size_t)u->motto_excerpt_page*6u+(size_t)(command-PN_SETUI_MOTTO_EXCERPT_ITEM);
            if(idx>=u->motto_excerpt_count)return PN_EMPTY;
            pn_home_prefs_t next=ui->home;
            const char *src=u->motto_excerpts[idx].text;
            size_t tlen=strlen(src);if(tlen>=sizeof next.header){tlen=sizeof next.header-1u;while(tlen>0u && (((unsigned char)src[tlen]&0xc0u)==0x80u))tlen--;}
            memcpy(next.header,src,tlen);next.header[tlen]=0;
            status=commit_home(ui,u,&next);
            if(status==PN_OK){motto_excerpts_release(u);u->screen=SCREEN_HOME_MOTTO;}
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        return PN_EMPTY;
    }
    if(u->screen==SCREEN_HOME_MOTTO_EDIT){
        bool changed=false;
        pn_keyboard_t before=u->kb;
        int kb_code=settings_keyboard_code(command);
        if(kb_code!=PN_KB_NONE)changed=pn_keyboard_apply(&u->kb,kb_code,u->motto_draft,sizeof u->motto_draft,PN_HOME_HEADER_MAX-1);
        else if(command==PN_SETUI_MOTTO_CLEAR){changed=*u->motto_draft!=0 || *u->kb.pinyin!=0;u->motto_draft[0]=0;u->kb.pinyin[0]=0;u->kb.cand_page=0;}
        else if(command==PN_SETUI_MOTTO_SAVE){(void)pn_keyboard_flush(&u->kb,u->motto_draft,sizeof u->motto_draft,PN_HOME_HEADER_MAX-1);pn_home_prefs_t next=ui->home;snprintf(next.header,sizeof next.header,"%s",u->motto_draft);status=commit_home(ui,u,&next);if(status==PN_OK)u->screen=SCREEN_HOME_MOTTO;pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
        else return PN_EMPTY;
        return changed?show_typing(ui,u,&before,present,ctx):PN_OK;
    }
    if(command==PN_SETUI_HOME_BANNER){banner_load_page(u,"",false);banner_preview_load(u,ui->home.banner);u->screen=SCREEN_HOME_BANNER;return show(ui,present,ctx);}
    if(u->screen==SCREEN_HOME_BANNER){
        if(command==PN_SETUI_BANNER_DEFAULT){pn_home_prefs_t next=ui->home;next.banner[0]=0;status=commit_home(ui,u,&next);if(status==PN_OK){banner_preview_release(u);if(u->state)pn_home_banner_cache_clear(u->state,u->dir);}pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
        if(command>=PN_SETUI_BANNER_DEPTH && command<=PN_SETUI_BANNER_HIDE_TEXT){
            static const uint8_t presets[4]={PN_HOME_BANNER_DEPTH_LIGHT,PN_HOME_BANNER_DEPTH_STANDARD,PN_HOME_BANNER_DEPTH_DARK,PN_HOME_BANNER_DEPTH_RAW};
            pn_home_prefs_t next=ui->home;
            if(command==PN_SETUI_BANNER_HIDE_TEXT)next.banner_hide_text=!next.banner_hide_text;
            else next.banner_depth=presets[command-PN_SETUI_BANNER_DEPTH];
            status=commit_home(ui,u,&next);
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        if(command==PN_SETUI_BANNER_PREV && u->banner_has_prev && u->banner_count){char cur[PN_HOME_BANNER_MAX];strcpy(cur,u->banner_names[0]);banner_load_page(u,cur,true);return show(ui,present,ctx);}
        if(command==PN_SETUI_BANNER_NEXT && u->banner_more && u->banner_count){char cur[PN_HOME_BANNER_MAX];strcpy(cur,u->banner_names[u->banner_count-1]);banner_load_page(u,cur,false);return show(ui,present,ctx);}
        if(command>=PN_SETUI_BANNER_ITEM && command<PN_SETUI_BANNER_ITEM+(int)u->banner_count){pn_home_prefs_t next=ui->home;snprintf(next.banner,sizeof next.banner,"%s",u->banner_names[command-PN_SETUI_BANNER_ITEM]);status=commit_home(ui,u,&next);if(status==PN_OK)banner_preview_load(u,next.banner);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;}
    }
    if(command==PN_SETUI_WIFI){reload_lan(u);u->forget_armed=false;u->ble_forget_modal=false;u->net_tab=0u;u->screen=SCREEN_WIFI;return show(ui,present,ctx);}
    if((u->screen==SCREEN_WIFI && u->net_tab==0u) || u->screen==SCREEN_WIFI_EDIT){pn_status_t s=wifi_event(ui,u,command,present,ctx);if(s!=PN_EMPTY || u->screen==SCREEN_WIFI_EDIT)return s;}
    if(command==PN_SETUI_UPDATE || command==PN_SETUI_TIME){u->about_tab=0u;u->screen=SCREEN_ABOUT;return show(ui,present,ctx);}
    if(u->screen==SCREEN_ABOUT && command>=PN_SETUI_ABOUT_TAB && command<PN_SETUI_ABOUT_TAB+2){
        uint8_t tab=(uint8_t)(command-PN_SETUI_ABOUT_TAB);
        if(ota_locked(u) && tab!=0u)return PN_BUSY;
        if(u->about_tab==tab)return PN_OK;
        u->about_tab=tab;return show(ui,present,ctx);
    }
    if(command>=PN_SETUI_UPDATE_CHECK && command<=PN_SETUI_UPDATE_CANCEL){
        if(u->screen!=SCREEN_ABOUT || u->about_tab!=0u || !ui->presented)return PN_BUSY;
        bool valid=command==PN_SETUI_UPDATE_CHECK?u->update.available && !u->update.running && !u->update.install && !u->update.reboot:command==PN_SETUI_UPDATE_INSTALL?u->update.install:command==PN_SETUI_UPDATE_REBOOT?u->update.reboot:ota_locked(u);
        if(!valid)return PN_EMPTY;
        ui->request=command;return PN_OK;
    }
    if(command==PN_SETUI_TIME_SYNC || command==PN_SETUI_TIME_CANCEL){
        if(!ui->presented)return PN_BUSY;
        if(u->screen!=SCREEN_ABOUT || u->about_tab!=0u || ota_locked(u) || (command==PN_SETUI_TIME_SYNC?(!u->time.available || u->time.running):!u->time.running))return PN_EMPTY;
        ui->request=command;return PN_OK;
    }
    if(!pn_ui_landscape() && u->screen==SCREEN_APPEARANCE && (command==PN_SETUI_FONTS_TAB || command==PN_SETUI_SHELF_TAB)){
        u->appearance=command==PN_SETUI_SHELF_TAB?PN_APPEARANCE_SHELF:PN_APPEARANCE_DISPLAY;
        return show(ui,present,ctx);
    }
    if(command==PN_SETUI_LOCK_TAB && u->screen==SCREEN_LOCK)return PN_OK;
    if(command==PN_SETUI_WALLPAPER || command==PN_SETUI_FONTS || command==PN_SETUI_SHELF || command==PN_SETUI_TRANSFER || command==PN_SETUI_HOME){ui->request=command;return PN_OK;}
    if(u->screen==SCREEN_APPEARANCE && command>=PN_SETUI_HOME_RECENT_STYLE && command<PN_SETUI_HOME_RHYTHM+PN_HOME_RHYTHM_COUNT){
        pn_home_prefs_t next=ui->home;
        if(command<PN_SETUI_HOME_RHYTHM)next.recent_style=(uint8_t)(command-PN_SETUI_HOME_RECENT_STYLE);
        else next.rhythm=(uint8_t)(command-PN_SETUI_HOME_RHYTHM);
        if(next.recent_style==ui->home.recent_style && next.rhythm==ui->home.rhythm)return PN_OK;
        status=commit_home(ui,u,&next);
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_APPEARANCE && command>=PN_SETUI_THEME && command<PN_SETUI_THEME+PN_THEME_COUNT){
        status=option_record(u->state,u->dir,true,(unsigned)(command-PN_SETUI_THEME),true);
        snprintf(u->message,sizeof u->message,"%s",status==PN_OK?"":"主题保存失败，请重试");
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_APPEARANCE && command>=PN_SETUI_SYSTEM_SIZE && command<PN_SETUI_SYSTEM_DEPTH+3){
        const uint8_t presets[]={1,0,2};
        pn_home_prefs_t next=ui->home;
        if(command>=PN_SETUI_SYSTEM_DEPTH)next.ui_depth=presets[command-PN_SETUI_SYSTEM_DEPTH];
        else next.ui_size=presets[command-PN_SETUI_SYSTEM_SIZE];
        status=commit_home(ui,u,&next);
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(command==PN_SETUI_APPEARANCE){u->screen=SCREEN_APPEARANCE;return show(ui,present,ctx);}
    if(command==PN_SETUI_LOCK){u->screen=SCREEN_LOCK;return show(ui,present,ctx);}
    if(command==PN_SETUI_KEYS){u->gesture_pick_slot=-1;u->keys_tab=KEYS_TAB_KEYS;u->screen=SCREEN_KEYS;return show(ui,present,ctx);}
    if(command==PN_SETUI_REFRESH){u->screen=SCREEN_REFRESH;return show(ui,present,ctx);}
    if(command==PN_SETUI_ABOUT){u->about_tab=0u;u->screen=SCREEN_ABOUT;return show(ui,present,ctx);}
    if(u->screen==SCREEN_APPEARANCE && u->appearance==PN_APPEARANCE_SHELF && ui->shelf.style==PN_SHELF_SPINES &&
       (command==PN_SETUI_SHELF_RESET || (command>=PN_SETUI_SPINE && command<PN_SETUI_SPINE+4))){
        pn_shelf_prefs_t next=ui->shelf;
        uint8_t *slot=&next.landscape_appearance[PN_SHELF_SPINES],flags=pn_spine_flags(*slot);
        if(command>PN_SETUI_SPINE && command<PN_SETUI_SPINE+3 && (flags&PN_SPINE_HIDE))return PN_EMPTY;
        *slot=command==PN_SETUI_SHELF_RESET?0:pn_spine_slot(flags^(1u<<(command-PN_SETUI_SPINE)));
        status=commit_shelf(ui,u,next);
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_APPEARANCE && pn_ui_landscape() &&
       command>=PN_SETUI_SHELF_CORNERS && command<=PN_SETUI_SHELF_RESET){
        pn_shelf_prefs_t next=ui->shelf;
        if(next.style==PN_SHELF_SPINES)return PN_EMPTY;
        uint8_t *overrides=&next.landscape_appearance[next.style],before=*overrides;
        if(command==PN_SETUI_SHELF_RESET)*overrides=0;
        else if(command<PN_SETUI_SHELF_TITLE)*overrides=(uint8_t)((before&12u)+(command-PN_SETUI_SHELF_CORNERS+1));
        else if(next.style==PN_SHELF_WOOD)return PN_EMPTY;
        else *overrides=(uint8_t)((before&3u)+4*(command-PN_SETUI_SHELF_TITLE+1));
        if(*overrides==before)return PN_OK;
        status=commit_shelf(ui,u,next);
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(shelf_control(command)){
        pn_shelf_prefs_t next=ui->shelf;if(command<PN_SETUI_STYLE)next.columns=(uint8_t)(3+command-PN_SETUI_COLUMNS);else next.style=(command==PN_SETUI_STYLE_PAPER?PN_SHELF_PAPER:(uint8_t)(command-PN_SETUI_STYLE));
        if(next.columns!=ui->shelf.columns || next.style!=ui->shelf.style)status=commit_shelf(ui,u,next);
        pn_status_t shown=show_controls(ui,u,old_flags,old_shelf,old_auto_lock,command,local,present,ctx);return status==PN_OK?shown:status;
    }
    if(command==PN_SETUI_FULL_REFRESH)return show_profile(ui,present,ctx,PN_REFRESH_GC16);
    if(u->screen==SCREEN_LOCK && command>=PN_SETUI_AUTO_LOCK && command<PN_SETUI_AUTO_LOCK+5){
        uint16_t next=auto_lock_presets[command-PN_SETUI_AUTO_LOCK];
        if(next!=ui->auto_lock_minutes)status=commit_auto_lock(ui,u,next);
        pn_status_t shown=show_controls(ui,u,old_flags,old_shelf,old_auto_lock,command,local,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_LOCK && (command==PN_SETUI_DOUBLE_TAP_WAKE || command==PN_SETUI_MIDDLE_HOLD_WAKE)){
        pn_gesture_prefs_t prev_g=ui->gestures,next=ui->gestures;
        if(command==PN_SETUI_DOUBLE_TAP_WAKE)next.double_tap_wake^=1u;
        else next.middle_hold_wake^=1u;
        if(!memcmp(&prev_g,&next,sizeof next))return PN_OK;
        status=commit_gestures(ui,u,&next);
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_REFRESH && (command==PN_SETUI_SCAN || (command>=PN_SETUI_PUSH && command<=PN_SETUI_PUSH+2) || command==PN_SETUI_SAME_PAGE_PUSH || command==PN_SETUI_SAME_PAGE_PUSH+1)){
        if(command>=PN_SETUI_PUSH && command<=PN_SETUI_PUSH+2 && !refresh_next_push_active(ui->flags))return PN_EMPTY;
        if((command==PN_SETUI_SAME_PAGE_PUSH || command==PN_SETUI_SAME_PAGE_PUSH+1) && !refresh_mode_allows_same_page(ui->flags))return PN_EMPTY;
        unsigned scan=command==PN_SETUI_SCAN?1u:pn_settings_scan_enabled();
        unsigned push=(command>=PN_SETUI_PUSH && command<=PN_SETUI_PUSH+2)?(unsigned)(command-PN_SETUI_PUSH):pn_settings_white_push();
        bool same_page=(command==PN_SETUI_SAME_PAGE_PUSH || command==PN_SETUI_SAME_PAGE_PUSH+1)?(command==PN_SETUI_SAME_PAGE_PUSH+1):pn_settings_same_page_push();
        unsigned value=pack_refresh_options(scan,push,same_page);
        status=refresh_record(u->state,u->dir,true,value);
        snprintf(u->message,sizeof u->message,"%s",status==PN_OK?"":"保存失败，请重试");
        pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(command==PN_SETUI_TURN || command==PN_SETUI_TURN+1 || command==PN_SETUI_TURN_CRISP || command==PN_SETUI_TURN_FAST){
        uint8_t bits=command==PN_SETUI_TURN?0u:command==PN_SETUI_TURN_CRISP?(1u<<6):command==PN_SETUI_TURN_FAST?(2u<<6):PN_INPUT_TURN_MASK;
        uint8_t next=(uint8_t)((ui->flags&~PN_INPUT_TURN_MASK)|bits);
        if(next==ui->flags && !pn_settings_scan_enabled())return PN_EMPTY;
        status=next==ui->flags?PN_OK:commit(ui,u,next);
        if(status==PN_OK && pn_settings_scan_enabled()){
            status=refresh_record(u->state,u->dir,true,pack_refresh_options(0u,pn_settings_white_push(),pn_settings_same_page_push()));
            snprintf(u->message,sizeof u->message,"%s",status==PN_OK?"":"保存失败，请重试");
            pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
        }
        pn_status_t shown=show_controls(ui,u,old_flags,old_shelf,old_auto_lock,command,local,present,ctx);return status==PN_OK?shown:status;
    }
    if(command>=PN_SETUI_LEVEL && command<PN_SETUI_LEVEL+3){
        uint8_t next=(uint8_t)((ui->flags&~PN_INPUT_REFRESH_MASK)|((unsigned)(command-PN_SETUI_LEVEL)<<4));
        if(next!=ui->flags)status=commit(ui,u,next);
        pn_status_t shown=show_controls(ui,u,old_flags,old_shelf,old_auto_lock,command,local,present,ctx);return status==PN_OK?shown:status;
    }
    if(u->screen==SCREEN_REFRESH && (command==PN_SETUI_ROOT_EFFECT || command==PN_SETUI_ROOT_EFFECT+1)){
        pn_gesture_prefs_t next=ui->gestures;next.root_ripple=(uint8_t)(command-PN_SETUI_ROOT_EFFECT);
        if(next.root_ripple==ui->gestures.root_ripple)return PN_OK;
        status=commit_gestures(ui,u,&next);pn_status_t shown=show(ui,present,ctx);return status==PN_OK?shown:status;
    }
    if(command==PN_SETUI_VERTICAL_TURN && u->screen==SCREEN_KEYS){
        pn_status_t saved_status=PN_UNSUPPORTED;pn_media_lease_t lease={0};bool next=!ui->vertical_turn;
        if(u->state && u->vertical_known){saved_status=pn_media_acquire(u->state,PN_MEDIA_WRITE,&lease);if(saved_status==PN_OK){pn_journal_files_t files;pn_journal_io_t io;saved_status=pn_turn_dir_prefs_files(&files,u->state,&lease,u->dir,&io);if(saved_status==PN_OK)saved_status=pn_turn_dir_prefs_save(&io,next);(void)pn_media_release(u->state,&lease);}}
        if(saved_status==PN_OK){ui->vertical_turn=next;u->message[0]=0;}
        else{bool reread;if(u->state && pn_settings_load_vertical_turn(u->state,u->dir,&reread)==PN_OK)ui->vertical_turn=reread;snprintf(u->message,sizeof u->message,saved_status==PN_UNSUPPORTED?"内部存储不可用，设置不能保存":"保存失败，请重试");}
        pn_status_t shown=show_controls(ui,u,old_flags,old_shelf,old_auto_lock,command,local,present,ctx);return saved_status==PN_OK?shown:saved_status;
    }
    if(command<PN_SETUI_TOGGLE || command>PN_SETUI_TOGGLE+3)return PN_EMPTY;
    uint8_t next=(uint8_t)(ui->flags^bits[command-PN_SETUI_TOGGLE]);
    // 关闭全部翻页方式会让正文无法翻页，拒绝。/ Turning every page-turn method off would leave no way to turn pages, so refuse it.
    if((next&(PN_INPUT_NO_SWIPE|PN_INPUT_NO_EDGE_TAP|PN_INPUT_NO_KEYS))==(PN_INPUT_NO_SWIPE|PN_INPUT_NO_EDGE_TAP|PN_INPUT_NO_KEYS)){snprintf(u->message,sizeof u->message,"至少保留一种翻页方式");status=PN_LIMIT;}
    else status=commit(ui,u,next);
    pn_status_t shown=show_controls(ui,u,old_flags,old_shelf,old_auto_lock,command,local,present,ctx);return status==PN_OK?shown:status;
}
pn_status_t pn_settings_ui_present(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx){
    if(!ui || !ui->impl || !present)return PN_INVALID;
    su_t *u=ui->impl;
    // 外部重绘打断了受控扫描，禁止从旧停点续测。/ An external redraw breaks the controlled sequence. Do not resume it.
    if(PN_LAB_AVAILABLE && u->screen==SCREEN_LAB && (u->lab_stage==LAB_RUNNING || u->lab_stage==LAB_ERASE || u->lab_stage==LAB_PHOTO)){
        u->lab_stage=LAB_FAILED;
        return show_profile(ui,present,ctx,PN_REFRESH_GC16);
    }
    return show(ui,present,ctx);
}
int pn_settings_ui_hit(const pn_settings_ui_t *ui,int x,int y){
    if(!ui || !ui->impl || x<0 || x>=W || y<0 || y>=H)return -1;
    const su_t *u=ui->impl;
    int nav_y=pn_w_nav_y();
    // 首帧待重试时只接受持续可见的一级底栏，避免在旧画面上点到新控件。/ While a frame awaits retry, only the persistent root tabs can accept a touch.
    if(!ui->presented && !(u->screen==SCREEN_MAIN && y>=nav_y))return -1;
    if(PN_LAB_AVAILABLE && u->screen==SCREEN_LAB)return lab_hit(x,y);
    if(u->screen==SCREEN_REFRESH && !u->orient_modal && lab_entry_hit(x,y))return PN_SETUI_LAB;
    if(u->orient_modal)return hit_orient_modal(u,x,y);
    if(u->profiles.active)return pn_layout_picker_hit(&u->profiles,x,y);
    if(u->screen==SCREEN_MAIN){
        if(y>=nav_y){int tab=pn_w_navigation_hit(x,y);return tab==PN_NAV_HOME?PN_SETUI_HOME:tab==PN_NAV_LIBRARY?PN_SETUI_SHELF:tab==PN_NAV_TRANSFER?PN_SETUI_TRANSFER:-1;}
        if(pn_ui_landscape()){
            if(x>=LM_LEFT_X && x<LM_LEFT_X+LM_COL_W){
                if(y>=LM_TOP_CARD_Y && y<LM_TOP_CARD_Y+LM_ROW_H)return PN_SETUI_GLOBAL_STYLE;
                if(y>=LM_TOP_CARD_Y+LM_ROW_H && y<LM_TOP_CARD_Y+2*LM_ROW_H)return PN_SETUI_KEYS;
                if(y>=LM_TOP_CARD_Y+2*LM_ROW_H && y<LM_TOP_CARD_Y+3*LM_ROW_H)return PN_SETUI_STATUS_BAR;
                if(y>=LM_BOT_CARD_Y && y<LM_BOT_CARD_Y+LM_BOT_ROW_H)return PN_SETUI_WIFI;
                if(y>=LM_BOT_CARD_Y+LM_BOT_ROW_H && y<LM_BOT_CARD_Y+2*LM_BOT_ROW_H)return PN_SETUI_ABOUT;
            }else if(x>=LM_RIGHT_X && x<LM_RIGHT_X+LM_COL_W){
                if(y>=LM_TOP_CARD_Y && y<LM_TOP_CARD_Y+LM_ROW_H)return PN_SETUI_FONTS;
                if(y>=LM_TOP_CARD_Y+LM_ROW_H && y<LM_TOP_CARD_Y+2*LM_ROW_H)return PN_SETUI_WALLPAPER;
                if(y>=LM_TOP_CARD_Y+2*LM_ROW_H && y<LM_TOP_CARD_Y+3*LM_ROW_H)return PN_SETUI_REFRESH;
                if(y>=LM_BOT_CARD_Y+18 && y<LM_BOT_CARD_Y+90 && x>=LM_RIGHT_X+20 && x<LM_RIGHT_X+LM_COL_W-20){
                    int idx=(int)((unsigned)(x-(LM_RIGHT_X+20))*3u/(unsigned)(LM_COL_W-40));
                    return idx==0?PN_SETUI_ORIENT_PORTRAIT:idx==1?PN_SETUI_ORIENT_LAND_R:PN_SETUI_ORIENT_LAND_L;
                }
            }
            return -1;
        }
        if(x<32 || x>=652)return -1;
        /* 分组 1：阅读（全局排版 / 翻页与按键 / 阅读状态栏）。/ Group 1: Reading. */
        if(y>=READ_CARD_Y && y<READ_CARD_Y+MAIN_ROW_H)return PN_SETUI_GLOBAL_STYLE;
        if(y>=READ_CARD_Y+MAIN_ROW_H && y<READ_CARD_Y+2*MAIN_ROW_H)return PN_SETUI_KEYS;
        if(y>=READ_CARD_Y+2*MAIN_ROW_H && y<READ_CARD_Y+3*MAIN_ROW_H)return PN_SETUI_STATUS_BAR;
        /* 分组 2：外观与屏幕（字体与界面 / 锁屏与唤醒 / 屏幕刷新与方向）。/ Group 2: Look & Screen. */
        if(y>=LOOK_CARD_Y && y<LOOK_CARD_Y+MAIN_ROW_H)return PN_SETUI_FONTS;
        /* 「锁屏与唤醒」默认直达右侧「壁纸与遮罩」页签，顶部左页签仍可无缝切换至时间/唤醒设置。
         * "Lock & Wake" opens the right "Wallpaper & Mask" tab by default; the left tab switches seamlessly to timeout/wake settings. */
        if(y>=LOOK_CARD_Y+MAIN_ROW_H && y<LOOK_CARD_Y+2*MAIN_ROW_H)return PN_SETUI_WALLPAPER;
        if(y>=LOOK_CARD_Y+2*MAIN_ROW_H && y<LOOK_CARD_Y+3*MAIN_ROW_H)return PN_SETUI_REFRESH;
        /* 分组 3：设备与系统（WiFi 网络 / 时间、更新与关于）。/ Group 3: Device & System. */
        if(y>=SYS_CARD_Y && y<SYS_CARD_Y+MAIN_ROW_H)return PN_SETUI_WIFI;
        if(y>=SYS_CARD_Y+MAIN_ROW_H && y<SYS_CARD_Y+2*MAIN_ROW_H)return PN_SETUI_ABOUT;
        return -1;
    }
    if(u->screen==SCREEN_GLOBAL_PREVIEW)return PN_SETUI_BACK;
    if(u->screen==SCREEN_GLOBAL_GUIDE){
        if(pn_ui_landscape()){
            if(x<568)return PN_SETUI_GSTYLE_PREVIEW;
            if(y<76){
                if(x<716)return PN_SETUI_BACK;
                if(x>=1080)return PN_SETUI_GSTYLE_GUIDE_RESET;
                return -1;
            }
            if(y>=94 && y<172 && x>=588 && x<1200){
                static const int style_cmds[4]={PN_SETUI_GSTYLE_GUIDE_STYLE+0,PN_SETUI_GSTYLE_GUIDE_STYLE+3,PN_SETUI_GSTYLE_GUIDE_STYLE+1,PN_SETUI_GSTYLE_GUIDE_STYLE+2};
                int idx=(x-588)/156;
                if(idx>=0 && idx<4 && (x-588)%156<144)return style_cmds[idx];
                return -1;
            }
            for(unsigned row=0;row<3;row++){
                int top=188+(int)row*120;
                if(y>=top && y<top+GG_ROW_H && pn_typeset_guide_enabled(&u->global_style,row)){
                    for(unsigned col=0;col<2;col++){
                        int left=588+(int)col*312;unsigned item=row*2+col;
                        if(x>=left && x<left+108)return PN_SETUI_GSTYLE_GUIDE_ADJ+(int)item*2;
                        if(x>=left+192 && x<left+300)return PN_SETUI_GSTYLE_GUIDE_ADJ+(int)item*2+1;
                    }
                }
            }
            return -1;
        }
        if(y<GG_SHEET_Y)return PN_SETUI_GSTYLE_PREVIEW;
        if(y<GG_SHEET_Y+76){
            if(x<176)return PN_SETUI_BACK;
            if(x>=528)return PN_SETUI_GSTYLE_GUIDE_RESET;
            return -1;
        }
        if(y>=GG_STYLE_Y && y<GG_STYLE_Y+GG_STYLE_H && x>=32 && x<652){
            static const int style_cmds[4]={PN_SETUI_GSTYLE_GUIDE_STYLE+0,PN_SETUI_GSTYLE_GUIDE_STYLE+3,PN_SETUI_GSTYLE_GUIDE_STYLE+1,PN_SETUI_GSTYLE_GUIDE_STYLE+2};
            int idx=(x-32)/158;
            if(idx>=0 && idx<4 && (x-32)%158<146)return style_cmds[idx];
            return -1;
        }
        for(unsigned row=0;row<3;row++){
            int top=GG_ROW0_Y+(int)row*GG_ROW_PITCH;
            if(y>=top && y<top+GG_ROW_H && pn_typeset_guide_enabled(&u->global_style,row)){
                for(unsigned col=0;col<2;col++){
                    int left=32+(int)col*320;unsigned item=row*2+col;
                    if(x>=left && x<left+108)return PN_SETUI_GSTYLE_GUIDE_ADJ+(int)item*2;
                    if(x>=left+192 && x<left+300)return PN_SETUI_GSTYLE_GUIDE_ADJ+(int)item*2+1;
                }
            }
        }
        return -1;
    }
    if((u->screen==SCREEN_STATUS_BAR && u->sbar_pick_slot>=0) || (u->screen==SCREEN_KEYS && u->keys_tab==KEYS_TAB_GESTURES && u->gesture_pick_slot>=0))return visual_settings_hit(u,ui,x,y);
    if(u->screen==SCREEN_WIFI && u->net_tab==1u && u->ble_forget_modal)return ble_tab_hit(u,x,y);
    if(u->screen==SCREEN_BLE_SCAN && u->ble.pair_kind!=PN_BT_PAIR_NONE)return ble_scan_hit(u,x,y);
    if(u->screen==SCREEN_BLE_LEARN && (u->ble_default_modal || u->ble_discard_modal))return ble_learn_hit(u,x,y);
    if(u->chapter_gallery){
        if(pn_w_settings_header_hit(x,y,false)==1)return PN_SETUI_BACK;
        int item=pn_chapter_gallery_hit(x,y,u->chapter_gallery_page);
        return item<0?-1:PN_SETUI_GSTYLE_DESIGN_PICK+item;
    }
    if(u->style_font_picking){
        int pick=pn_style_font_picker_hit(&u->style_font_picker,x,y);
        return pick<0?-1:PN_SETUI_GSTYLE_FONT_PICK+pick;
    }
    bool sidebar=pn_ui_landscape() && (u->screen==SCREEN_KEYS || u->screen==SCREEN_LOCK ||
        u->screen==SCREEN_WIFI || u->screen==SCREEN_ABOUT || u->screen==SCREEN_APPEARANCE || u->screen==SCREEN_GLOBAL_STYLE);
    if(sidebar?pn_w_sidebar_hit(0,0,x,y)==PN_W_SIDE_BACK:pn_w_settings_header_hit(x,y,false)==1)return PN_SETUI_BACK;
    if(u->screen==SCREEN_APPEARANCE && !pn_ui_landscape() && pn_w_settings_header_hit(x,y,true)==2)return QUICK_OPEN;
    if(u->screen==SCREEN_QUICK){
        if(pn_w_settings_header_hit(x,y,true)==2)return QUICK_RESET;
        int pitch=(pn_ui_width()-64)/4;
        if(x<32 || x>=32+4*pitch || (x-32)%pitch>=pitch-8)return -1;
        int col=(x-32)/pitch;
        if(y>=206 && y<280)return QUICK_SLOT+col;
        if(y>=332 && y<608 && (y-332)%92<76)return QUICK_PICK+4*((y-332)/92)+col;
        return -1;
    }
    if(u->screen==SCREEN_BLE_SCAN)return ble_scan_hit(u,x,y);
    if(u->screen==SCREEN_BLE_LEARN)return ble_learn_hit(u,x,y);
    if(u->screen==SCREEN_STATUS_BAR || u->screen==SCREEN_KEYS)return visual_settings_hit(u,ui,x,y);
    bool reset_hit=pn_w_settings_header_hit(x,y,true)==2;
    if(reset_hit){
        if(u->screen==SCREEN_GLOBAL_STYLE && !pn_ui_landscape())return PN_SETUI_GSTYLE_RESET;
        if(u->screen==SCREEN_GLOBAL_MARGINS)return PN_SETUI_GSTYLE_MARGINS_RESET;
        if(u->screen==SCREEN_GLOBAL_CHAPTER)return PN_SETUI_GSTYLE_CHAPTER_RESET;
        if(u->screen==SCREEN_GLOBAL_QUOTE)return PN_SETUI_GSTYLE_QUOTE_RESET;
    }
    if(u->screen==SCREEN_WIFI_SCAN && !u->scanning){
        if(pn_ui_landscape()){
            for(unsigned i=0;i<u->nearby.count && i<8u;i++){
                int col=(int)(i/4u),row=(int)(i%4u);
                int rx=col?620:32,ry=148+row*98;
                if(x>=rx && x<rx+564 && y>=ry && y<ry+86)return PN_SETUI_WIFI_SCAN_PICK+(int)i;
            }
            if(y>=580 && y<652 && x>=32 && x<596)return PN_SETUI_WIFI_SCAN;
            if(y>=580 && y<652 && x>=620 && x<1184)return PN_SETUI_WIFI_ADD;
            return -1;
        }
        if(y>=166 && y<166+(int)u->nearby.count*96 && x>=32 && x<652)return PN_SETUI_WIFI_SCAN_PICK+(y-166)/96;
        if(y>=1000 && y<1080 && x>=32 && x<334)return PN_SETUI_WIFI_SCAN;
        if(y>=1000 && y<1080 && x>=350 && x<652)return PN_SETUI_WIFI_ADD;
    }
    if(u->screen==SCREEN_WIFI_EDIT){
        if(pn_ui_landscape()){
            if(u->testing)return y>=258 && y<326 && x>=296 && x<560?PN_SETUI_WIFI_TEST_CANCEL:-1;
            int key=pn_keyboard_hit(&u->kb,KB_Y,x,y);
            if(key!=PN_KB_NONE)return settings_keyboard_command(key);
            if(y>=258 && y<326){
                if(x>=32 && x<280 && (*(u->password_step?u->password:u->ssid) || *u->kb.pinyin))return PN_SETUI_WIFI_CLEAR;
                if(x>=296 && x<560 && u->password_step)return PN_SETUI_WIFI_REVEAL;
                if(x>=576 && x<860 && u->password_step && u->test_failed)return PN_SETUI_WIFI_FORCE;
                if(x>=876 && x<1184)return PN_SETUI_WIFI_NEXT;
            }
            return -1;
        }
        if(u->testing)return y>=EDIT_BTN_Y && y<EDIT_BTN_Y+88 && x>=240 && x<436?PN_SETUI_WIFI_TEST_CANCEL:-1;
        int key=pn_keyboard_hit(&u->kb,KB_Y,x,y);
        if(key!=PN_KB_NONE)return settings_keyboard_command(key);
        if(u->password_step && u->test_failed && y>=FORCE_Y && y<FORCE_Y+72 && x>=PN_UI_MARGIN && x<652)return PN_SETUI_WIFI_FORCE;
        if(y>=EDIT_BTN_Y && y<EDIT_BTN_Y+88){if(x>=PN_UI_MARGIN && x<228 && (*(u->password_step?u->password:u->ssid) || *u->kb.pinyin))return PN_SETUI_WIFI_CLEAR;if(x>=240 && x<436 && u->password_step)return PN_SETUI_WIFI_REVEAL;if(x>=448 && x<652)return PN_SETUI_WIFI_NEXT;}
        return -1;
    }
    if(u->screen==SCREEN_HOME_MOTTO_EDIT){
        int key=pn_keyboard_hit(&u->kb,KB_Y,x,y);
        if(key!=PN_KB_NONE)return settings_keyboard_command(key);
        if(pn_ui_landscape()){
            if(y>=258 && y<326){if(x>=32 && x<596 && (*u->motto_draft || *u->kb.pinyin))return PN_SETUI_MOTTO_CLEAR;if(x>=620 && x<1184)return PN_SETUI_MOTTO_SAVE;}
            return -1;
        }
        if(y>=EDIT_BTN_Y && y<EDIT_BTN_Y+88){if(x>=PN_UI_MARGIN && x<328 && (*u->motto_draft || *u->kb.pinyin))return PN_SETUI_MOTTO_CLEAR;if(x>=356 && x<652)return PN_SETUI_MOTTO_SAVE;}
        return -1;
    }
    if(x<32 || x>=W-32)return -1;
    if(u->screen==SCREEN_GLOBAL_STYLE)return pn_typeset_panel_hit(u->global_style_tab,x,y);
    if(u->screen==SCREEN_GLOBAL_CHAPTER || u->screen==SCREEN_GLOBAL_QUOTE){
        bool quote=u->screen==SCREEN_GLOBAL_QUOTE;
        static const int chapter[][2]={
            {PN_SETUI_GSTYLE_CADJ+4,PN_SETUI_GSTYLE_CADJ+6},
            {PN_SETUI_GSTYLE_CADJ+8,PN_SETUI_GSTYLE_CADJ+10},
            {PN_SETUI_GSTYLE_TYPE_ADJ,-1},
            {PN_SETUI_GSTYLE_TYPE_ADJ+4,-1}
        };
        if(pn_ui_landscape()){
            if(quote){
                if(x>=32 && x<548 && y>=576 && y<652)return PN_SETUI_GSTYLE_PREVIEW;
                if(x>=572 && x<872 && y>=400 && y<508)return PN_SETUI_GSTYLE_FONT;
                static const int ltops[2]={152,276};
                for(unsigned row=0;row<2u;row++)if(y>=ltops[row] && y<ltops[row]+108){
                    for(unsigned col=0;col<2;col++){
                        int cx=572+(int)col*312;
                        int base=PN_SETUI_GSTYLE_TYPE_ADJ+6+(int)(row*4u+col*2u);
                        if(x>=cx && x<cx+108)return base;
                        if(x>=cx+192 && x<cx+300)return base+1;
                    }
                }
                return -1;
            }
            if(x>=884 && x<1184 && y>=540 && y<620)return PN_SETUI_GSTYLE_PREVIEW;
            if(x>=572 && x<872 && y>=400 && y<508 && (y<436 || (x>=680 && x<764)))return PN_SETUI_GSTYLE_DESIGNS;
            if(x>=884 && x<1184 && y>=400 && y<508)return PN_SETUI_GSTYLE_FONT;
            static const int ltops[4]={152,276,400,524};
            for(unsigned row=0;row<4u;row++)if(y>=ltops[row] && y<ltops[row]+108){
                for(unsigned col=0;col<2;col++){
                    int cx=572+(int)col*312;
                    int base=chapter[row][col];
                    if(base<0)continue;
                    if(x>=cx && x<cx+108)return base;
                    if(x>=cx+192 && x<cx+300)return base+1;
                }
            }
            return -1;
        }
        if(y>=1086 && y<1166)return PN_SETUI_GSTYLE_PREVIEW;
        if(!quote && x>=32 && x<332 && y>=608 && y<716 && (y<644 || (x>=140 && x<224)))return PN_SETUI_GSTYLE_DESIGNS;
        if(y>=608 && y<716 && (quote?x<332:x>=352))return PN_SETUI_GSTYLE_FONT;
        static const int tops[]={356,482,608,728};
        for(unsigned row=0;row<(quote?2u:4u);row++)if(y>=tops[row] && y<tops[row]+108){
            for(unsigned col=0;col<2;col++){
                int cx=32+(int)col*320;
                int base=quote?PN_SETUI_GSTYLE_TYPE_ADJ+6+(int)(row*4u+col*2u):chapter[row][col];
                if(base<0)continue;
                if(x>=cx && x<cx+108)return base;
                if(x>=cx+192 && x<cx+300)return base+1;
            }
        }
        return -1;
    }
    if(u->screen==SCREEN_GLOBAL_MARGINS){
        if(pn_ui_landscape()){
            if(x>=32 && x<308 && y>=468 && y<524)return PN_SETUI_GSTYLE_MSTEP+(x-32)/92;
            if(x>=332 && x<1184 && y>=596 && y<668)return PN_SETUI_GSTYLE_PREVIEW;
            static const int ltops[2]={182,322};
            for(unsigned row=0;row<2;row++){
                if(y>=ltops[row] && y<ltops[row]+122){
                    for(unsigned col=0;col<2;col++){
                        int lx=332+(int)col*214;unsigned item=row*2u+col;
                        if(x>=lx && x<lx+74)return PN_SETUI_GSTYLE_MADJ+(int)item*2;
                        if(x>=lx+124 && x<lx+198)return PN_SETUI_GSTYLE_MADJ+(int)item*2+1;
                    }
                    for(unsigned col=0;col<2;col++){
                        int rx=768+(int)col*216;unsigned item=4u+row*2u+col;
                        if(x>=rx && x<rx+74)return PN_SETUI_GSTYLE_MADJ+(int)item*2;
                        if(x>=rx+126 && x<rx+200)return PN_SETUI_GSTYLE_MADJ+(int)item*2+1;
                    }
                }
            }
            return -1;
        }
        if(y>=992 && y<1050 && x>=292 && x<652)return PN_SETUI_GSTYLE_MSTEP+(x-292)/120;
        if(y>=1086 && y<1166)return PN_SETUI_GSTYLE_PREVIEW;
        static const int tops[4]={450,568,732,850};
        for(unsigned row=0;row<4;row++){
            if(y>=tops[row] && y<tops[row]+108){
                for(unsigned col=0;col<2;col++){
                    int cx=32+(int)col*320;unsigned item=row*2+col;
                    if(x>=cx && x<cx+108)return PN_SETUI_GSTYLE_MADJ+(int)item*2;
                    if(x>=cx+192 && x<cx+300)return PN_SETUI_GSTYLE_MADJ+(int)item*2+1;
                }
            }
        }
        return -1;
    }
    if(u->screen==SCREEN_GLOBAL_BG){
        if(pn_ui_landscape()){
            if(y>=596 && y<668){
                if(x>=32 && x<252 && pn_background_gallery_can_page(&u->paper_gallery,true))return PN_SETUI_GSTYLE_BG_PREV;
                if(x>=964 && x<1184 && pn_background_gallery_can_page(&u->paper_gallery,false))return PN_SETUI_GSTYLE_BG_NEXT;
                return -1;
            }
            if(x>=32 && x<380 && y>=182 && y<182+3*138 && (y-182)%138<126){
                int slot=(y-182)/138;
                if(slot>=0 && slot<=(int)PN_READING_BACKGROUND_COUNT)return PN_SETUI_GSTYLE_BG_ITEM+slot;
            }
            if(x>=412 && x<1184 && y>=182 && y<182+2*206 && (x-412)%262<248 && (y-182)%206<192){
                unsigned col=(unsigned)((x-412)/262),row=(unsigned)((y-182)/206);
                unsigned slot=row*3u+col;
                if(slot<pn_background_gallery_count(&u->paper_gallery))return PN_SETUI_GSTYLE_BG_EXTERNAL+(int)slot;
            }
            return -1;
        }
        if(x<32 || x>=652 || (x-32)%212>=196)return -1;
        int col=(x-32)/212;
        if(y>=194 && y<458 && col<=(int)PN_READING_BACKGROUND_COUNT)return PN_SETUI_GSTYLE_BG_ITEM+col;
        if(y>=476 && y<476+2*286 && (y-476)%286<266){
            unsigned slot=(unsigned)(((y-476)/286)*3+col);
            if(slot<pn_background_gallery_count(&u->paper_gallery))return PN_SETUI_GSTYLE_BG_EXTERNAL+(int)slot;
        }
        if(y>=1104 && y<1184){
            if(col==0 && pn_background_gallery_can_page(&u->paper_gallery,true))return PN_SETUI_GSTYLE_BG_PREV;
            if(col==2 && pn_background_gallery_can_page(&u->paper_gallery,false))return PN_SETUI_GSTYLE_BG_NEXT;
        }
        return -1;
    }
    if(u->screen==SCREEN_HOME_MOTTO){
        if(pn_ui_landscape()){
            for(unsigned i=0;i<6;i++){int px=600+(int)(i%2)*298,py=186+(int)(i/2)*114;
                if(x>=px && x<px+286 && y>=py && y<py+98)return PN_SETUI_MOTTO_PRESET+(int)i;}
            if(x>=32 && x<572){
                if(y>=300 && y<374)return PN_SETUI_MOTTO_EDIT;
                if(y>=388 && y<462)return PN_SETUI_MOTTO_RESET;
                if(y>=476 && y<550)return PN_SETUI_MOTTO_EXCERPTS;
            }
            return -1;
        }
        for(unsigned i=0;i<6;i++){int px=32+(int)(i%2)*318,py=344+(int)(i/2)*108;
            if(x>=px && x<px+302 && y>=py && y<py+92)return PN_SETUI_MOTTO_PRESET+(int)i;}
        if(y>=712 && y<800)return PN_SETUI_MOTTO_EDIT;
        if(y>=822 && y<910)return PN_SETUI_MOTTO_RESET;
        if(y>=932 && y<1020)return PN_SETUI_MOTTO_EXCERPTS;
        return -1;
    }
    if(u->screen==SCREEN_HOME_MOTTO_EXCERPTS){
        size_t start=(size_t)u->motto_excerpt_page*6u;
        unsigned pages=u->motto_excerpt_count?(unsigned)((u->motto_excerpt_count+5u)/6u):1u;
        if(pn_ui_landscape()){
            for(unsigned i=0;i<6u && start+i<u->motto_excerpt_count;i++){
                int rx=32+(int)(i%2)*588,ry=176+(int)(i/2)*130;
                if(x>=rx && x<rx+564 && y>=ry && y<ry+118)return PN_SETUI_MOTTO_EXCERPT_ITEM+(int)i;
            }
            if(y>=584 && y<656){
                if(x>=32 && x<252 && u->motto_excerpt_page>0u)return PN_SETUI_MOTTO_EXCERPT_PREV;
                if(x>=964 && x<1184 && u->motto_excerpt_page+1u<pages)return PN_SETUI_MOTTO_EXCERPT_NEXT;
            }
            return -1;
        }
        for(unsigned row=0;row<6u && start+row<u->motto_excerpt_count;row++){
            int ry=184+(int)row*144;
            if(y>=ry && y<ry+132)return PN_SETUI_MOTTO_EXCERPT_ITEM+(int)row;
        }
        if(y>=1084 && y<1164){
            if(x<228 && u->motto_excerpt_page>0u)return PN_SETUI_MOTTO_EXCERPT_PREV;
            if(x>=456 && u->motto_excerpt_page+1u<pages)return PN_SETUI_MOTTO_EXCERPT_NEXT;
        }
        return -1;
    }
    if(u->screen==SCREEN_HOME_BANNER){
        if(pn_ui_landscape()){
            if(x>=32 && x<612 && y>=292 && y<354)return PN_SETUI_BANNER_DEFAULT;
            if(x>=176 && x<612 && y>=370 && y<422){
                int idx=(int)((unsigned)(x-176)*4u/436u);if(idx>3)idx=3;
                return PN_SETUI_BANNER_DEPTH+idx;
            }
            if(x>=32 && x<612 && y>=438 && y<526)return PN_SETUI_BANNER_HIDE_TEXT;
            if(x>=636 && x<1184 && y>=174 && y<174+(int)u->banner_count*78)return PN_SETUI_BANNER_ITEM+(y-174)/78;
            if(y>=584 && y<652){
                if(x>=636 && x<900 && u->banner_has_prev)return PN_SETUI_BANNER_PREV;
                if(x>=920 && x<1184 && u->banner_more)return PN_SETUI_BANNER_NEXT;
            }
            return -1;
        }
        if(x>=32 && x<652 && y>=HB_DEFAULT_Y && y<HB_DEFAULT_Y+HB_DEFAULT_H)return PN_SETUI_BANNER_DEFAULT;
        if(x>=206 && x<652 && y>=HB_DEPTH_Y && y<HB_DEPTH_Y+HB_DEPTH_H){
            int idx=(int)((unsigned)(x-206)*4u/446u);if(idx>3)idx=3;
            return PN_SETUI_BANNER_DEPTH+idx;
        }
        if(x>=32 && x<652 && y>=HB_HIDE_Y && y<HB_HIDE_Y+ROW_H)return PN_SETUI_BANNER_HIDE_TEXT;
        if(x>=32 && x<652 && y>=HB_LIST_Y && y<HB_LIST_Y+(int)u->banner_count*ROW_H)return PN_SETUI_BANNER_ITEM+(y-HB_LIST_Y)/ROW_H;
        if(y>=HB_PAGER_Y && y<HB_PAGER_Y+HB_PAGER_H){if(x>=32 && x<328 && u->banner_has_prev)return PN_SETUI_BANNER_PREV;if(x>=356 && x<652 && u->banner_more)return PN_SETUI_BANNER_NEXT;}
        return -1;
    }
    if(u->screen==SCREEN_WIFI){
        if(u->net_tab==1u)return ble_tab_hit(u,x,y);
        int tab=pn_w_settings_group_hit(2u,0,x,y);
        if(tab>=0)return PN_SETUI_NET_TAB+tab;
        if(pn_ui_landscape()){
            if(x>=292 && x<852 && y>=182 && y<182+(int)u->networks.count*92)return PN_SETUI_WIFI_SELECT+(y-182)/92;
            if(x<876 || x>=1184)return -1;
            if(u->networks.count<PN_NETWORK_MAX){
                if(y>=182 && y<258)return PN_SETUI_WIFI_SCAN;
                if(y>=276 && y<352)return u->networks.count?PN_SETUI_WIFI_ADD:PN_SETUI_WIFI_EDIT;
            }
            if(*u->lan && y>=370 && y<446)return PN_SETUI_WIFI_EDIT;
            if(*u->lan && y>=464 && y<540)return PN_SETUI_WIFI_FORGET;
            return -1;
        }
        if(x<32 || x>=652)return -1;
        if(y>=WIFI_CARD_Y && y<WIFI_CARD_Y+(int)u->networks.count*ROW_H)return PN_SETUI_WIFI_SELECT+(y-WIFI_CARD_Y)/ROW_H;
        if(y>=WIFI_ADD_Y && y<WIFI_ADD_Y+WIFI_BTN_H && u->networks.count<PN_NETWORK_MAX){
            if(x>=32 && x<334)return PN_SETUI_WIFI_SCAN;
            if(x>=350 && x<652)return u->networks.count?PN_SETUI_WIFI_ADD:PN_SETUI_WIFI_EDIT;
        }
        if(*u->lan && y>=WIFI_EDIT_Y && y<WIFI_EDIT_Y+WIFI_BTN_H)return PN_SETUI_WIFI_EDIT;
        if(*u->lan && y>=WIFI_FORGET_Y && y<WIFI_FORGET_Y+WIFI_BTN_H)return PN_SETUI_WIFI_FORGET;
        return -1;
    }
    if(u->screen==SCREEN_ABOUT){
        bool locked=ota_locked(u);
        int tab=pn_w_settings_group_hit(2u,locked?2u:0u,x,y);
        if(tab>=0)return PN_SETUI_ABOUT_TAB+tab;
        if(pn_ui_landscape()){
            if(locked || u->about_tab==0u){
                if(!locked && x>=900 && x<1184 && y>=174 && y<236)return u->time.running?PN_SETUI_TIME_CANCEL:u->time.available?PN_SETUI_TIME_SYNC:-1;
                if(locked && x>=292 && x<728 && y>=580 && y<650)return PN_SETUI_UPDATE_CANCEL;
                if(x>=748 && x<1184 && y>=580 && y<650 && !u->update.running)return u->update.reboot?PN_SETUI_UPDATE_REBOOT:u->update.install?PN_SETUI_UPDATE_INSTALL:u->update.available?PN_SETUI_UPDATE_CHECK:-1;
            }
            return -1;
        }
        if((locked || u->about_tab==0u) && x>=TU_TIME_BTN_X && x<TU_TIME_BTN_X+TU_TIME_BTN_W){
            if(!locked && y>=TU_TIME_BTN_Y && y<TU_TIME_BTN_Y+TU_TIME_BTN_H)return u->time.running?PN_SETUI_TIME_CANCEL:u->time.available?PN_SETUI_TIME_SYNC:-1;
            if(locked && y>=TU_UPD_CANCEL_Y && y<TU_UPD_CANCEL_Y+TU_UPD_CANCEL_H)return PN_SETUI_UPDATE_CANCEL;
            if(y>=TU_UPD_BTN_Y && y<TU_UPD_BTN_Y+TU_UPD_BTN_H && !u->update.running)return u->update.reboot?PN_SETUI_UPDATE_REBOOT:u->update.install?PN_SETUI_UPDATE_INSTALL:u->update.available?PN_SETUI_UPDATE_CHECK:-1;
        }
        return -1;
    }
    if(u->screen==SCREEN_APPEARANCE){
        if(pn_ui_landscape()){
            int side=pn_appearance_sidebar_hit(x,y);
            if(side>=0)return side==PN_APPEARANCE_BACK?PN_SETUI_BACK:side;
            int pick;
            if(u->appearance==PN_APPEARANCE_DISPLAY){
                pick=pn_w_form_choice_hit(appearance_row(APL_THEME_Y),PN_THEME_COUNT,x,y);
                if(pick>=0)return PN_SETUI_THEME+pick;
                pick=pn_w_form_choice_hit(appearance_row(APL_SIZE_Y),3,x,y);
                if(pick>=0)return PN_SETUI_SYSTEM_SIZE+pick;
                pick=pn_w_form_choice_hit(appearance_row(APL_DEPTH_Y),3,x,y);
                return pick<0?-1:PN_SETUI_SYSTEM_DEPTH+pick;
            }
            if(u->appearance==PN_APPEARANCE_HOME){
                if(x>=APL_X && x<APL_X+APL_W && y>=APL_HOME_Y && y<APL_HOME_Y+3*APL_HOME_ROW_H){
                    const int routes[]={PN_SETUI_HOME_MOTTO,PN_SETUI_HOME_BANNER,QUICK_OPEN};
                    return routes[(y-APL_HOME_Y)/APL_HOME_ROW_H];
                }
                pick=pn_w_form_choice_hit(appearance_row(APL_RECENT_Y),PN_HOME_RECENT_COUNT,x,y);
                if(pick>=0)return PN_SETUI_HOME_RECENT_STYLE+pick;
                pick=pn_w_form_choice_hit(appearance_row(APL_RHYTHM_Y),PN_HOME_RHYTHM_COUNT,x,y);
                return pick<0?-1:PN_SETUI_HOME_RHYTHM+pick;
            }
            if(ui->shelf.style==PN_SHELF_SPINES){
                int hit=spine_hit(ui->shelf.landscape_appearance[PN_SHELF_SPINES],x,y);
                if(hit>=0)return hit;
            }else{
                pick=pn_w_form_choice_hit(appearance_row(APL_DENS_Y),2,x,y);
                if(pick>=0)return PN_SETUI_LAND_COLUMNS+pick;
                pick=pn_w_form_choice_hit(appearance_row(APL_CORNERS_Y),2,x,y);
                if(pick>=0)return PN_SETUI_SHELF_CORNERS+pick;
                pick=pn_w_form_choice_hit(appearance_row(APL_TITLES_Y),2,x,y);
                if(pick>=0 && ui->shelf.style!=PN_SHELF_WOOD)return PN_SETUI_SHELF_TITLE+pick;
                if(ui->shelf.landscape_appearance[ui->shelf.style] && x>=APL_RESET_X && x<APL_RESET_X+APL_RESET_W && y>=APL_RESET_Y && y<APL_RESET_Y+APL_RESET_H)
                    return PN_SETUI_SHELF_RESET;
            }
            for(int i=0;i<PN_SHELF_STYLE_COUNT;i++){
                style_tile_t t=land_style_tiles[i];
                if(x>=t.x && x<t.x+t.w && y>=t.y && y<t.y+APL_STYLE_H)
                    return i==PN_SHELF_PAPER?PN_SETUI_STYLE_PAPER:PN_SETUI_STYLE+i;
            }
            return -1;
        }
        int tab=pn_w_tabs_hit(3u,PN_W_TABS_Y,PN_W_TABS_H,x,y);
        if(tab==0)return PN_SETUI_FONTS;
        if(tab==1)return PN_SETUI_FONTS_TAB;
        if(tab==2)return PN_SETUI_SHELF_TAB;
        if(u->appearance==PN_APPEARANCE_SHELF){
            if(ui->shelf.style!=PN_SHELF_SPINES && y>=AP_DENSITY_Y && y<AP_DENSITY_Y+AP_CONTROL_H && x>=206 && x<652){
                return PN_SETUI_COLUMNS+(x<429?0:1);
            }
            for(int i=0;i<PN_SHELF_STYLE_COUNT;i++){
                style_tile_t t=style_tiles[i];
                if(x>=t.x && x<t.x+t.w && y>=t.y && y<t.y+AP_STYLE_H)
                    return i==PN_SHELF_PAPER?PN_SETUI_STYLE_PAPER:PN_SETUI_STYLE+i;
            }
            return ui->shelf.style==PN_SHELF_SPINES?spine_hit(ui->shelf.landscape_appearance[PN_SHELF_SPINES],x,y):-1;
        }
        int theme_hit=pn_w_segments_hit(PN_THEME_COUNT,AP_THEME_Y,88,x,y);
        if(theme_hit>=0)return PN_SETUI_THEME+theme_hit;
        if(x>=206 && x<652){
            int idx=home_choice_hit(x,3u);
            if(y>=AP_SIZE_Y && y<AP_SIZE_Y+AP_CONTROL_H)return PN_SETUI_SYSTEM_SIZE+idx;
            if(y>=AP_DEPTH_Y && y<AP_DEPTH_Y+AP_CONTROL_H)return PN_SETUI_SYSTEM_DEPTH+idx;
        }
        if(x>=32 && x<652 && y>=AP_HOME_Y && y<AP_HOME_Y+2*ROW_H)
            return y<AP_HOME_Y+ROW_H?PN_SETUI_HOME_MOTTO:PN_SETUI_HOME_BANNER;
        if(x>=AP_SEG_X && x<AP_SEG_X+AP_SEG_W){
            if(y>=AP_RECENT_Y && y<AP_RECENT_Y+AP_CONTROL_H)return PN_SETUI_HOME_RECENT_STYLE+home_choice_hit(x,PN_HOME_RECENT_COUNT);
            if(y>=AP_RHYTHM_Y && y<AP_RHYTHM_Y+AP_CONTROL_H)return PN_SETUI_HOME_RHYTHM+home_choice_hit(x,PN_HOME_RHYTHM_COUNT);
        }
        return -1;
    }
    if(u->screen==SCREEN_LOCK){
        int tab=pn_w_settings_group_hit(2u,0,x,y);
        if(tab==0)return PN_SETUI_LOCK_TAB;
        if(tab==1)return PN_SETUI_WALLPAPER;
        if(pn_ui_landscape()){
            int cell=pn_w_segments_hit_in(5,292,182,892,62,x,y);if(cell>=0)return PN_SETUI_AUTO_LOCK+cell;
            if(x>=292 && x<1184 && y>=330 && y<330+ROW_H)return PN_SETUI_DOUBLE_TAP_WAKE;
            if(x>=292 && x<1184 && y>=330+ROW_H && y<330+2*ROW_H)return PN_SETUI_MIDDLE_HOLD_WAKE;
            return -1;
        }
        int cell=pn_w_segments_hit(5,LOCK_Y,LOCK_H,x,y);if(cell>=0)return PN_SETUI_AUTO_LOCK+cell;
        if(y>=LOCK_WAKE_Y && y<LOCK_WAKE_Y+ROW_H && x>=32 && x<652)return PN_SETUI_DOUBLE_TAP_WAKE;
        if(y>=LOCK_WAKE_Y+ROW_H && y<LOCK_WAKE_Y+2*ROW_H && x>=32 && x<652)return PN_SETUI_MIDDLE_HOLD_WAKE;
        return -1;
    }
    if(u->screen==SCREEN_REFRESH){
        static const int order[3]={1,0,2};
        static const int turn_cmds[]={PN_SETUI_TURN,PN_SETUI_TURN_CRISP,PN_SETUI_TURN+1,PN_SETUI_TURN_FAST,PN_SETUI_SCAN};
        if(pn_ui_landscape()){
            if(x>=LR_FULL_X && x<LR_FULL_X+LR_FULL_W && y>=LR_FULL_Y && y<LR_FULL_Y+LR_FULL_H)return PN_SETUI_FULL_REFRESH;
            int cell=pn_w_form_choice_hit(refresh_row(0),3,x,y);
            if(cell>=0)return PN_SETUI_LEVEL+order[cell];
            cell=pn_w_form_choice_hit(refresh_row(1),5,x,y);
            if(cell>=0)return turn_cmds[cell];
            if(refresh_mode_allows_same_page(ui->flags)){
                pn_w_form_row_t r_same=refresh_row(2);
                pn_w_form_row_t same_ctrl={r_same.x,r_same.y,r_same.label_w+LR_SAME_SEG_W,r_same.h,r_same.label_w};
                cell=pn_w_form_choice_hit(same_ctrl,2,x,y);
                if(cell>=0)return PN_SETUI_SAME_PAGE_PUSH+cell;
            }
            if(refresh_next_push_active(ui->flags)){
                pn_w_form_row_t r_push=refresh_row(3);
                pn_w_form_row_t push_ctrl={r_push.x,r_push.y,r_push.label_w+LR_PUSH_SEG_W,r_push.h,r_push.label_w};
                cell=pn_w_form_choice_hit(push_ctrl,3,x,y);
                if(cell>=0)return PN_SETUI_PUSH+cell;
            }
            cell=pn_w_form_choice_hit(refresh_row(4),2,x,y);
            if(cell>=0)return PN_SETUI_ROOT_EFFECT+cell;
            cell=pn_w_form_choice_hit(refresh_row(5),3,x,y);
            if(cell>=0)return cell==0?PN_SETUI_ORIENT_PORTRAIT:cell==1?PN_SETUI_ORIENT_LAND_R:PN_SETUI_ORIENT_LAND_L;
            return -1;
        }
        int cell=pn_w_segments_hit(3,LEVEL_Y,LEVEL_H,x,y);if(cell>=0)return PN_SETUI_LEVEL+order[cell];
        if(x>=FULL_X && x<FULL_X+FULL_W && y>=FULL_Y && y<FULL_Y+FULL_H)return PN_SETUI_FULL_REFRESH;
        cell=pn_w_segments_hit(5,TURN_Y,TURN_H,x,y);if(cell>=0)return turn_cmds[cell];
        if(refresh_mode_allows_same_page(ui->flags)){
            cell=pn_w_segments_hit(2,SAME_PUSH_Y,SAME_PUSH_H,x,y);
            if(cell>=0)return PN_SETUI_SAME_PAGE_PUSH+cell;
        }
        if(refresh_next_push_active(ui->flags)){
            cell=pn_w_segments_hit(3,PUSH_Y,PUSH_H,x,y);
            if(cell>=0)return PN_SETUI_PUSH+cell;
        }
        cell=pn_w_segments_hit(2,EFFECT_Y,EFFECT_H,x,y);if(cell>=0)return PN_SETUI_ROOT_EFFECT+cell;
        cell=pn_w_segments_hit(3,ORIENT_SEG_Y,ORIENT_SEG_H,x,y);if(cell>=0)return cell==0?PN_SETUI_ORIENT_PORTRAIT:cell==1?PN_SETUI_ORIENT_LAND_R:PN_SETUI_ORIENT_LAND_L;
        return -1;
    }
    return -1;
}
void pn_settings_ui_close(pn_settings_ui_t *ui){
    if(!ui || !ui->impl)return;
    su_t *u=ui->impl;
    // 引擎保持地址与缓存owner，归还不读文件、不分配，也不受取消状态阻挡。
    // Keep the engine address and cache owner; returning it neither reads nor allocates and is not blocked by cancellation.
    if(!u->return_font || pn_font_move(u->return_font,&u->font,u->pool)!=PN_OK)pn_font_close(&u->font);
    pn_background_gallery_close(&u->paper_gallery);pn_paper_close(&u->sample_paper);
    close_sample_body(u);pn_style_fonts_close(&u->sample_faces);pn_style_font_picker_close(&u->style_font_picker);banner_preview_release(u);motto_excerpts_release(u);wipe_edit(u);pn_free(u->pixels);pn_free(u);*ui=(pn_settings_ui_t){0};
}
pn_status_t pn_settings_ui_set_lan(pn_settings_ui_t *ui,const char *ssid,pn_settings_present_fn present,void *ctx){
    if(!ui || !ui->impl || !present)return PN_INVALID;
    su_t *u=ui->impl;
    // 网络名按UTF-8字符边界截短到缓冲区。/ Clip the network name to the buffer at a UTF-8 character boundary.
    size_t n=ssid?strlen(ssid):0;if(n>=sizeof u->lan){n=sizeof u->lan-1;while(n>0 && ((unsigned char)ssid[n]&0xc0)==0x80)n--;}
    // 设备卡WiFi行显示网络名：只有名称变化才标记下次完整重画，相同快照不重复绘制/转换整帧。
    // The device card's WiFi row shows the name: only a changed name marks the next show for a full repaint; identical snapshots never repaint/convert a frame.
    if(strlen(u->lan)!=n || memcmp(u->lan,ssid?ssid:"",n))u->snapshot_dirty=true;
    if(n)memcpy(u->lan,ssid,n);
    u->lan[n]=0;
    (void)ctx;return PN_OK;
}
void pn_settings_ui_set_about(pn_settings_ui_t *ui,const pn_settings_about_t *about){
    if(!ui || !ui->impl || !about)return;
    su_t *u=ui->impl;u->about=*about;u->snapshot_dirty=true;
    // 外部字符串保证结尾。/ Make sure caller strings are terminated.
    u->about.version[sizeof u->about.version-1]=0;u->about.storage[sizeof u->about.storage-1]=0;u->about.internal[sizeof u->about.internal-1]=0;u->about.screen[sizeof u->about.screen-1]=0;
}
int pn_settings_ui_screen(const pn_settings_ui_t *ui){return ui && ui->impl?((const su_t *)ui->impl)->screen:0;}
int pn_settings_ui_tab(const pn_settings_ui_t *ui){
    if(!ui || !ui->impl)return 0;
    const su_t *u=ui->impl;
    if(u->screen==SCREEN_KEYS)return (int)u->keys_tab;
    if(u->screen==SCREEN_ABOUT)return (int)u->about_tab;
    if(u->screen==SCREEN_WIFI)return (int)u->net_tab;
    if(u->screen==SCREEN_GLOBAL_STYLE)return (int)u->global_style_tab;
    if(u->screen==SCREEN_APPEARANCE)return pn_ui_landscape()?u->appearance:u->appearance==PN_APPEARANCE_SHELF?2:1;
    return 0;
}
bool pn_settings_ui_showing_time(const pn_settings_ui_t *ui){
    if(!ui || !ui->impl)return false;
    const su_t *u=ui->impl;
    return u->screen==SCREEN_ABOUT && u->about_tab==0u;
}
bool pn_settings_ui_showing_update(const pn_settings_ui_t *ui){
    if(!ui || !ui->impl)return false;
    const su_t *u=ui->impl;
    return u->screen==SCREEN_ABOUT && (u->about_tab==0u || ota_locked(u));
}
void pn_settings_ui_set_time(pn_settings_ui_t *ui,const pn_settings_time_t *time){if(!ui || !ui->impl || !time)return;su_t *u=ui->impl;u->time=*time;u->snapshot_dirty=true;u->time.datetime[sizeof u->time.datetime-1]=0;u->time.message[sizeof u->time.message-1]=0;}
pn_status_t pn_settings_ui_wifi_candidate(const pn_settings_ui_t *ui,pn_network_credentials_t *out){
    if(!ui || !ui->impl || !out)return PN_INVALID;
    const su_t *u=ui->impl;if(!u->testing)return PN_EMPTY;
    memset(out,0,sizeof *out);memcpy(out->ssid,u->ssid,sizeof out->ssid);memcpy(out->password,u->password,sizeof out->password);return PN_OK;
}
pn_status_t pn_settings_ui_scan_result(pn_settings_ui_t *ui,pn_status_t result,const pn_network_scan_t *list,pn_settings_present_fn present,void *ctx){
    if(!ui || !ui->impl || !present)return PN_INVALID;
    su_t *u=ui->impl;
    if(u->screen!=SCREEN_WIFI_SCAN || !u->scanning)return PN_EMPTY;
    u->scanning=false;u->nearby.count=0;
    if(result==PN_OK && list && list->count<=PN_NETWORK_SCAN_MAX)u->nearby=*list;
    else snprintf(u->message,sizeof u->message,"扫描未完成，可重试或手动输入");
    return show(ui,present,ctx);
}
pn_status_t pn_settings_ui_wifi_result(pn_settings_ui_t *ui,pn_status_t result,pn_settings_present_fn present,void *ctx){
    if(!ui || !ui->impl || !present)return PN_INVALID;
    su_t *u=ui->impl;if(!u->testing)return PN_EMPTY;
    u->testing=false;u->message[0]=0;
    if(result==PN_OK)return commit_wifi(ui,u,present,ctx);
    u->test_failed=result!=PN_CANCELLED;
    const char *why=result==PN_CANCELLED?"已取消测试，未保存，原网络记录不变。":result==PN_EMPTY?"找不到这个网络：请核对名称（区分大小写）或靠近路由器。":result==PN_INVALID?"连接被拒绝：密码错误，或路由器加密方式不受支持。":result==PN_BUSY?"无线正被传书、对时或更新使用，请结束后再试。":result==PN_UNSUPPORTED?"此环境不能测试连接。":"连接超时：信号弱或路由器没有分配地址。";
    snprintf(u->message,sizeof u->message,"%s%s",why,u->test_failed?"未保存。":"");
    return show(ui,present,ctx);
}
void pn_settings_ui_set_update(pn_settings_ui_t *ui,const pn_settings_update_t *value){if(!ui || !ui->impl || !value)return;su_t *u=ui->impl;u->update=*value;u->update.message[sizeof u->update.message-1]=0;u->update.version[sizeof u->update.version-1]=0;if(ota_locked(u))u->about_tab=0u;u->snapshot_dirty=true;}
void pn_settings_ui_set_ble(pn_settings_ui_t *ui,const pn_bt_view_model_t *ble){
    if(!ui || !ui->impl || !ble)return;
    su_t *u=ui->impl;
    pn_bt_state_t prev_state=u->ble.state;
    pn_bt_learn_phase_t prev_learn=u->ble.learn.phase;
    u->ble=*ble;
    u->ble.notice[sizeof u->ble.notice-1]=0;
    u->ble.pair_name[sizeof u->ble.pair_name-1]=0;
    u->ble.pair_passkey[sizeof u->ble.pair_passkey-1]=0;
    u->ble.learn.notice[sizeof u->ble.learn.notice-1]=0;
    if(u->screen==SCREEN_BLE_SCAN && prev_state!=PN_BT_READY && u->ble.state==PN_BT_READY && u->ble.pair_kind==PN_BT_PAIR_NONE){
        u->screen=SCREEN_WIFI;u->net_tab=1u;
        if(u->ble.active_slot<PN_BT_MAX_PEERS)u->ble_selected_slot=u->ble.active_slot;
    }else if(u->screen==SCREEN_BLE_LEARN &&
             ((prev_learn!=PN_BT_LEARN_SAVE && u->ble.learn.phase==PN_BT_LEARN_SAVE) ||
              (prev_state==PN_BT_READY && u->ble.state!=PN_BT_READY))){
        u->screen=SCREEN_WIFI;u->net_tab=1u;u->ble_default_modal=false;u->ble_discard_modal=false;
    }
    ble_normalize_selection(u);
    u->snapshot_dirty=true;
}
bool pn_settings_ui_ble_request(const pn_settings_ui_t *ui,pn_settings_ble_req_t *out){
    if(!ui || !ui->impl || !out)return false;
    const su_t *u=ui->impl;
    *out=u->ble_req;
    return true;
}
bool pn_settings_ui_showing_ble(const pn_settings_ui_t *ui){
    if(!ui || !ui->impl)return false;
    const su_t *u=ui->impl;
    return (u->screen==SCREEN_WIFI && u->net_tab==1u) || u->screen==SCREEN_BLE_SCAN || u->screen==SCREEN_BLE_LEARN;
}

pn_status_t pn_settings_time_format(pn_settings_time_t *view,uint32_t utc){
    if(!view || utc<1704067200u || utc>4102444799u)return PN_INVALID;
    time_t local=(time_t)((uint64_t)utc+8u*3600u);struct tm date;char text[32];
    if(!gmtime_r(&local,&date) || !strftime(text,sizeof text,"%Y-%m-%d %H:%M",&date))return PN_IO;
    memset(view->datetime,0,sizeof view->datetime);memcpy(view->datetime,text,strlen(text)+1);return PN_OK;
}
pn_status_t pn_settings_ui_tick(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx){
    if(!ui || !ui->impl || !ui->active || !ui->presented)return PN_EMPTY;
    su_t *u=ui->impl;
    if(PN_LAB_AVAILABLE && u->screen==SCREEN_LAB && u->lab_stage==LAB_RUNNING){
        if(!present)return PN_INVALID;
        // 每次空闲仅推进一页，拍照停点不追加扫描。/ One page per idle tick, without a separate checkpoint scan.
        u->lab_page++;
        if(u->lab_page==5 || u->lab_page==10 || u->lab_page==20)u->lab_stage=LAB_PHOTO;
        // 诊断翻页是用户启动的前台帧。只保护这一页，下一轮先处理排队输入。
        // Treat one requested diagnostic turn as foreground work. Process queued input before the next page.
        pn_cancel_scope_t page;
        pn_cancel_enter(&page,NULL,NULL);
        pn_status_t result=lab_submit(ui,present,ctx,false);
        pn_cancel_leave(&page);
        return result;
    }
    if(u->screen!=SCREEN_GLOBAL_BG || !u->paper_gallery.impl)return PN_EMPTY;
    pn_status_t status=pn_background_gallery_tick(&u->paper_gallery);
    return status==PN_OK?show(ui,present,ctx):status;
}
void pn_settings_ui_set_wallpaper_dir(pn_settings_ui_t *ui,pn_media_t *media,const char *directory){
    if(!ui || !ui->impl)return;
    su_t *u=ui->impl;u->wallpaper_media=media;u->wallpaper_dir[0]=0;
    if(directory && *directory && strlen(directory)<sizeof u->wallpaper_dir)strcpy(u->wallpaper_dir,directory);
}
void pn_settings_ui_set_banner_dir(pn_settings_ui_t *ui,pn_media_t *media,const char *directory){
    if(!ui || !ui->impl)return;
    su_t *u=ui->impl;if(media)u->wallpaper_media=media;
    u->banner_dir[0]=0;
    if(directory && *directory && strlen(directory)<sizeof u->banner_dir)strcpy(u->banner_dir,directory);
}

void pn_settings_ui_set_font_catalog(pn_settings_ui_t *ui,pn_media_t *media,const char *directory){
    if(!ui || !ui->impl)return;
    su_t *u=ui->impl;pn_style_font_picker_t *p=&u->style_font_picker;
    p->pool=u->pool;p->images=media;p->directory=directory;p->state=u->state;p->root=u->dir;
}

bool pn_settings_ui_showing_lab(const pn_settings_ui_t *ui){
    return PN_LAB_AVAILABLE && ui && ui->impl && ((const su_t *)ui->impl)->screen==SCREEN_LAB;
}
