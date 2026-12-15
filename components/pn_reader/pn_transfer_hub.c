/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：传书一级页，见pn_transfer_hub.h。
 * English: the Transfer root tab, see pn_transfer_hub.h.
 */
#include "pn_transfer_hub.h"
#include <stdio.h>
#include "pn_widgets.h"
#define ONLINE_ROW 2 ///< 在线下载行序 / Online download row index
#define USB_ROW 3 ///< USB行序 / USB row index
#define CHANNEL_Y PN_W_ROOT_CARD_Y
#define ROW_H PN_W_CARD_ROW_H
#define NOTE_Y 620 ///< 传输方式说明文字基线（位于 USB 传输卡下方）/ Transfer description baseline below the USB card
#define STORAGE_Y 696
#define FORMAT_Y 852
#define TAB_Y 1104
#define TAB_H 112
#define L_LEFT_X 32
#define L_RIGHT_X 620
#define L_COL_W 564
#define L_CARD_Y 164
#define L_ROW_H 94
#define L_STORAGE_H 100
#define L_FORMAT_Y 312
#define L_FORMAT_H 228
static pn_status_t render_landscape(pn_font_t *font,pn_frame_t *frame,const pn_transfer_hub_info_t *info){
    int original=font->pixels;pn_frame_clear(frame,PN_UI_PAPER);
    pn_status_t s=pn_w_header(font,frame,"","传书",NULL);
    // 左栏：传输方式（4 行卡片）+ 简短说明 / Left column: Transfer channels (4-row card) + note
    pn_w_round_fill(frame,L_LEFT_X,L_CARD_Y-32,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"传输方式",L_LEFT_X+12,L_CARD_Y-14,260,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    pn_w_card_rect(frame,L_LEFT_X,L_CARD_Y,L_COL_W,4*L_ROW_H);
    const char *wireless_off=info->unavailable?info->unavailable:"当前设备暂不支持无线传书";
    if(s==PN_OK)s=pn_w_card_row_rect(font,frame,"热点传书",info->hotspot?"手机连设备热点，扫码打开传书网页":wireless_off,NULL,PN_ICON_WIFI,PN_ROW_ROOT_TEXT | (info->hotspot?PN_ROW_CHEVRON:0u),L_LEFT_X,L_CARD_Y,L_COL_W,L_ROW_H,false);
    char lan[96];
    if(info->lan)snprintf(lan,sizeof lan,"通过家里的网络「%s」",info->lan_name && *info->lan_name?info->lan_name:"已保存网络");
    else snprintf(lan,sizeof lan,"%s",info->hotspot?"先在热点传书网页里保存家庭网络":wireless_off);
    if(s==PN_OK)s=pn_w_card_row_rect(font,frame,"局域网传书",lan,NULL,PN_ICON_TRANSFER,PN_ROW_ROOT_TEXT | (info->lan?PN_ROW_CHEVRON:0u),L_LEFT_X,L_CARD_Y+L_ROW_H,L_COL_W,L_ROW_H,false);
    char online[96];
    if(info->online)snprintf(online,sizeof online,"连网下载锁屏壁纸、遮罩、补字字体与素材");
    else snprintf(online,sizeof online,"%s",info->hotspot?"先在设置或热点传书里保存家庭网络":wireless_off);
    if(s==PN_OK)s=pn_w_card_row_rect(font,frame,"在线下载",online,NULL,PN_ICON_IMAGE,PN_ROW_ROOT_TEXT | (info->online?PN_ROW_CHEVRON:0u),L_LEFT_X,L_CARD_Y+ONLINE_ROW*L_ROW_H,L_COL_W,L_ROW_H,false);
    if(s==PN_OK)s=pn_w_card_row_rect(font,frame,"USB 传输",info->usb?"连接电脑直接复制，期间暂停阅读":"此运行环境未接入 USB 读卡",NULL,PN_ICON_IMPORT,PN_ROW_ROOT_TEXT | (info->usb?PN_ROW_CHEVRON:0u),L_LEFT_X,L_CARD_Y+USB_ROW*L_ROW_H,L_COL_W,L_ROW_H,true);
    if(s==PN_OK){s=pn_font_size(font,21);if(s==PN_OK)s=pn_w_text_ex(font,frame,"把手机或电脑上的书、字体与图片传到设备。",L_LEFT_X+8,L_CARD_Y+4*L_ROW_H+34,L_COL_W-16,PN_ALIGN_LEFT,PN_UI_MUTED,false);}
    // 右栏：存储卡 + 支持的文件 / Right column: Storage card + Supported file formats
    pn_w_round_fill(frame,L_RIGHT_X,L_CARD_Y-32,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"存储",L_RIGHT_X+12,L_CARD_Y-14,260,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    pn_w_card_rect(frame,L_RIGHT_X,L_CARD_Y,L_COL_W,L_STORAGE_H);
    if(s==PN_OK)s=pn_w_card_row_rect(font,frame,"存储卡",info->storage && *info->storage?info->storage:"未读取到存储卡",info->storage_manage?"文件管理":NULL,info->storage_manage?PN_ICON_SHELF:-1,PN_ROW_ROOT_TEXT | (info->storage_manage?PN_ROW_CHEVRON:0u),L_RIGHT_X,L_CARD_Y,L_COL_W,L_STORAGE_H,true);
    pn_w_round_fill(frame,L_RIGHT_X,L_FORMAT_Y-32,4,18,2,PN_UI_INK);
    if(s==PN_OK){s=pn_font_size(font,22);if(s==PN_OK)s=pn_w_text_ex(font,frame,"支持的文件",L_RIGHT_X+12,L_FORMAT_Y-14,260,PN_ALIGN_LEFT,PN_UI_MUTED,true);}
    pn_w_card_rect(frame,L_RIGHT_X,L_FORMAT_Y,L_COL_W,L_FORMAT_H);
    if(s==PN_OK){s=pn_font_size(font,23);if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,"图书：EPUB / TXT\n字体：TTF / OTF\n图片：封面、锁屏、首页横幅、阅读背景与遮罩（JPG / PNG）\n词典：StarDict 离线词典",L_RIGHT_X+24,L_FORMAT_Y+46,L_COL_W-48,5u,40,PN_UI_MUTED,false);}
    if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_navigation(font,frame,PN_NAV_TRANSFER);}
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
pn_status_t pn_transfer_hub_render(pn_font_t *font,pn_frame_t *frame,const pn_transfer_hub_info_t *info){
    if(!font || !font->impl || !frame || !frame->pixels || !info)return PN_INVALID;
    if(frame->width==1216 && frame->height==684)return render_landscape(font,frame,info);
    if(frame->width!=PN_UI_WIDTH || frame->height!=PN_UI_HEIGHT)return PN_INVALID;
    int original=font->pixels;pn_frame_clear(frame,PN_UI_PAPER);
    pn_status_t s=pn_w_status(font,frame);
    if(s==PN_OK)s=pn_w_root_title(font,frame,"传书");
    if(s==PN_OK)s=pn_w_group(font,frame,"传输方式",CHANNEL_Y-14);
    pn_w_card(frame,CHANNEL_Y,4);
    // 可用通道带箭头；不可用的只写原因（规范T01：不展示虚假地址或入口）。/ Available channels get a chevron; unavailable ones only state the reason (spec T01: no fake addresses or entries).
    const char *wireless_off=info->unavailable?info->unavailable:"当前设备暂不支持无线传书";
    if(s==PN_OK)s=pn_w_card_row(font,frame,"热点传书",info->hotspot?"手机连设备热点，扫码打开传书网页":wireless_off,NULL,PN_ICON_WIFI,PN_ROW_ROOT_TEXT | (info->hotspot?PN_ROW_CHEVRON:0u),CHANNEL_Y,false);
    char lan[96];
    if(info->lan)snprintf(lan,sizeof lan,"通过家里的网络「%s」",info->lan_name && *info->lan_name?info->lan_name:"已保存网络");
    else snprintf(lan,sizeof lan,"%s",info->hotspot?"先在热点传书网页里保存家庭网络":wireless_off);
    if(s==PN_OK)s=pn_w_card_row(font,frame,"局域网传书",lan,NULL,PN_ICON_TRANSFER,PN_ROW_ROOT_TEXT | (info->lan?PN_ROW_CHEVRON:0u),CHANNEL_Y+ROW_H,false);
    char online[96];
    if(info->online)snprintf(online,sizeof online,"连网下载锁屏壁纸、遮罩、补字字体与素材");
    else snprintf(online,sizeof online,"%s",info->hotspot?"先在设置或热点传书里保存家庭网络":wireless_off);
    if(s==PN_OK)s=pn_w_card_row(font,frame,"在线下载",online,NULL,PN_ICON_IMAGE,PN_ROW_ROOT_TEXT | (info->online?PN_ROW_CHEVRON:0u),CHANNEL_Y+ONLINE_ROW*ROW_H,false);
    if(s==PN_OK)s=pn_w_card_row(font,frame,"USB 传输",info->usb?"连接电脑直接复制，期间暂停阅读":"此运行环境未接入 USB 读卡",NULL,PN_ICON_IMPORT,PN_ROW_ROOT_TEXT | (info->usb?PN_ROW_CHEVRON:0u),CHANNEL_Y+USB_ROW*ROW_H,true);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,"把手机或电脑上的书、字体与图片传到设备。",PN_UI_MARGIN+8,NOTE_Y,604,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_w_group(font,frame,"存储",STORAGE_Y-14);
    pn_w_card(frame,STORAGE_Y,1);
    if(s==PN_OK)s=pn_w_card_row(font,frame,"存储卡",info->storage && *info->storage?info->storage:"未读取到存储卡",info->storage_manage?"文件管理":NULL,info->storage_manage?PN_ICON_SHELF:-1,PN_ROW_ROOT_TEXT | (info->storage_manage?PN_ROW_CHEVRON:0u),STORAGE_Y,true);
    if(s==PN_OK)s=pn_w_group(font,frame,"支持的文件",FORMAT_Y-14);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_lines_ex(font,frame,"图书 EPUB / TXT · 字体 TTF / OTF · 封面、锁屏、首页横幅、阅读背景与遮罩 JPG / PNG · StarDict 词典。",PN_UI_MARGIN+8,FORMAT_Y+22,604,3,34,PN_UI_MUTED,false);
    if(s==PN_OK){s=pn_font_size(font,24);if(s==PN_OK)s=pn_w_navigation(font,frame,PN_NAV_TRANSFER);}
    pn_status_t restored=pn_font_size(font,original);return s==PN_OK?restored:s;
}
int pn_transfer_hub_hit(const pn_transfer_hub_info_t *info,int x,int y){
    int lw=pn_ui_width(),lh=pn_ui_height();
    if(!info || x<0 || x>=lw || y<0 || y>=lh)return -1;
    if(y>=pn_w_nav_y()){int tab=pn_w_navigation_hit(x,y);return tab==PN_NAV_HOME?PN_HUB_HOME:tab==PN_NAV_LIBRARY?PN_HUB_SHELF:tab==PN_NAV_SETTINGS?PN_HUB_SETTINGS:-1;}
    if(pn_ui_landscape()){
        if(x>=L_LEFT_X && x<L_LEFT_X+L_COL_W){
            if(y>=L_CARD_Y && y<L_CARD_Y+L_ROW_H)return info->hotspot?PN_HUB_HOTSPOT:-1;
            if(y>=L_CARD_Y+L_ROW_H && y<L_CARD_Y+2*L_ROW_H)return info->lan?PN_HUB_LAN:-1;
            if(y>=L_CARD_Y+ONLINE_ROW*L_ROW_H && y<L_CARD_Y+(ONLINE_ROW+1)*L_ROW_H)return info->online?PN_HUB_ONLINE:-1;
            if(y>=L_CARD_Y+USB_ROW*L_ROW_H && y<L_CARD_Y+(USB_ROW+1)*L_ROW_H)return info->usb?PN_HUB_USB:-1;
        }
        if(x>=L_RIGHT_X && x<L_RIGHT_X+L_COL_W && y>=L_CARD_Y && y<L_CARD_Y+L_STORAGE_H)
            return info->storage_manage?PN_HUB_STORAGE:-1;
        return -1;
    }
    if(x<PN_UI_MARGIN || x>=PN_UI_WIDTH-PN_UI_MARGIN)return -1;
    if(y>=CHANNEL_Y && y<CHANNEL_Y+ROW_H)return info->hotspot?PN_HUB_HOTSPOT:-1;
    if(y>=CHANNEL_Y+ROW_H && y<CHANNEL_Y+2*ROW_H)return info->lan?PN_HUB_LAN:-1;
    if(y>=CHANNEL_Y+ONLINE_ROW*ROW_H && y<CHANNEL_Y+(ONLINE_ROW+1)*ROW_H)return info->online?PN_HUB_ONLINE:-1;
    if(y>=CHANNEL_Y+USB_ROW*ROW_H && y<CHANNEL_Y+(USB_ROW+1)*ROW_H)return info->usb?PN_HUB_USB:-1;
    if(y>=STORAGE_Y && y<STORAGE_Y+ROW_H)return info->storage_manage?PN_HUB_STORAGE:-1;
    return -1;
}
