/* 翻页记录与设置页：默认、开关保存、不能全关、子页请求、占用失败、无存储。/ Page-turn record and settings page: defaults, saved toggles, not all off, sub-page requests, busy failures, no storage. */
#define _POSIX_C_SOURCE 200809L
#include "pn_settings_ui.h"
#include "pn_cancel.h"
#include "pn_orientation.h"
#include "pn_layout_picker.h"
#include "pn_style_fonts.h"
#include "pn_wallpaper.h"
#include "pn_widgets.h"
#include "pn_reader_input.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *capture;
static unsigned presents;
static pn_status_t present(void *,const pn_frame_t *,pn_refresh_t);
static bool lab_cancel_idle(void *ctx){(void)ctx;return true;}
static pn_refresh_t lab_profiles[21];
static unsigned lab_count;
static int lab_fail=-1;
static uint8_t lab_snapshot[684*1216/2];
static pn_status_t lab_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    assert(pn_cancel_checkpoint()==PN_OK);
    if(pn_lab_profile_valid(profile)){
        if(pn_lab_stage(profile)==PN_LAB_REFERENCE)assert(!memcmp(lab_snapshot,frame->pixels,sizeof lab_snapshot));
        if(pn_lab_stage(profile)==PN_LAB_NEXT)assert(memcmp(lab_snapshot,frame->pixels,sizeof lab_snapshot));
        memcpy(lab_snapshot,frame->pixels,sizeof lab_snapshot);
    }
    assert(lab_count<21);lab_profiles[lab_count++]=profile;
    if(pn_lab_profile_valid(profile) && (int)pn_lab_stage(profile)==lab_fail)return PN_IO;
    if(ctx && pn_lab_profile_valid(profile) && pn_lab_stage(profile)!=PN_LAB_SEED)return PN_IO;
    return present(NULL,frame,profile);
}
static unsigned last_sens_ink;
static uint8_t last_banner_px;
static pn_status_t present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)ctx;(void)profile;presents++;
    last_sens_ink=0;
    last_banner_px=pn_frame_get(frame,548,260);
    for(int y=710;y<796;y+=2)for(int x=32;x<652;x+=2)if(pn_frame_get(frame,x,y)<=3)last_sens_ink++;
    if(capture){FILE *f=fopen(capture,"wb");assert(f);fprintf(f,"P5 684 1216 15 ");for(int y=0;y<1216;y++)for(int x=0;x<684;x++)fputc(pn_frame_get(frame,x,y),f);fclose(f);}
    return PN_OK;
}
/* 全屏热区扫描器：验证所有预期控件均在屏内命中、尺寸 ≥ 36×36、互不重叠且无越界/未知命中。
 * Full-screen hit-box scanner: verify every expected control is in-bounds, >= 36x36, pairwise disjoint, with no unexpected hits. */
static void scan_settings_hitboxes(const pn_settings_ui_t *ui,const int *expected,size_t count){
    assert(count>0 && count<=32);
    int min_x[32],max_x[32],min_y[32],max_y[32];
    for(size_t i=0;i<count;i++){min_x[i]=9999;max_x[i]=-1;min_y[i]=9999;max_y[i]=-1;}
    for(int y=0;y<pn_ui_height();y+=2){
        for(int x=0;x<pn_ui_width();x+=2){
            int h=pn_settings_ui_hit(ui,x,y);
            if(h<0)continue;
            int found=-1;
            for(size_t i=0;i<count;i++)if(expected[i]==h){found=(int)i;break;}
            assert(found>=0);
            if(x<min_x[found])min_x[found]=x;
            if(x>max_x[found])max_x[found]=x;
            if(y<min_y[found])min_y[found]=y;
            if(y>max_y[found])max_y[found]=y;
        }
    }
    for(size_t i=0;i<count;i++){
        assert(min_x[i]>=0 && max_x[i]<pn_ui_width() && min_y[i]>=0 && max_y[i]<pn_ui_height());
        assert(max_x[i]-min_x[i]+2>=36 && max_y[i]-min_y[i]+2>=36);
        int cmd=expected[i];
        bool is_top_tab=(cmd>=PN_SETUI_KEYS_TAB && cmd<PN_SETUI_KEYS_TAB+4)
            || (cmd>=PN_SETUI_ABOUT_TAB && cmd<PN_SETUI_ABOUT_TAB+2)
            || (cmd>=PN_SETUI_NET_TAB && cmd<PN_SETUI_NET_TAB+2)
            || cmd==PN_SETUI_LOCK_TAB || cmd==PN_SETUI_FONTS_TAB || cmd==PN_SETUI_SHELF_TAB
            || (pn_settings_ui_screen(ui)==4 && cmd==PN_SETUI_FONTS)
            || (pn_settings_ui_screen(ui)==5 && cmd==PN_SETUI_WALLPAPER);
        if(is_top_tab)assert(max_y[i]-min_y[i]+2>=72);
    }
    for(size_t i=0;i<count;i++){
        for(size_t j=i+1;j<count;j++){
            bool disjoint=(max_x[i]<min_x[j])||(max_x[j]<min_x[i])||(max_y[i]<min_y[j])||(max_y[j]<min_y[i]);
            assert(disjoint);
        }
    }
}
static bool release(pn_reader_input_t *i,pn_reader_action_t *a){assert(!pn_reader_input_feed(i,0,0,0,true,a));return pn_reader_input_feed(i,0,0,0,true,a);}
static bool tap(pn_reader_input_t *i,int x,int y,pn_reader_action_t *a){assert(!pn_reader_input_feed(i,1,x,y,true,a));return release(i,a);}
static bool swipe(pn_reader_input_t *i,int x0,int y0,int x1,int y1,pn_reader_action_t *a){assert(!pn_reader_input_feed(i,1,x0,y0,true,a));assert(!pn_reader_input_feed(i,1,x1,y1,true,a));return release(i,a);}
static void ble_ui_regression_and_shots(pn_pool_t *pool,pn_media_t *media,const char *root,const char *shot_dir){
    pn_settings_ui_t ui={0};
    char shot_path[512];
    const char *saved_capture=capture;
    #define CAPTURE_SHOT(fname) do{ if(shot_dir){ snprintf(shot_path,sizeof shot_path,"%s/%s",shot_dir,(fname)); capture=shot_path; assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK); capture=NULL; } }while(0)

    pn_bt_view_model_t vm={0};
    vm.available=true;vm.active_slot=0xFFu;vm.recent_slot=0xFFu;vm.learn.peer_slot=0xFFu;
    vm.peers[0]=(pn_bt_peer_t){.state=PN_BT_PEER_ACTIVE,.addr={1u,{0x11,0x22,0x33,0x44,0x3A,0x7F}},.slot_gen=1u,.model=PN_BT_MODEL_FREE2,.flags=PN_BT_PEER_FLAG_HID,.name="Free 2"};
    vm.peers[1]=(pn_bt_peer_t){.state=PN_BT_PEER_ACTIVE,.addr={1u,{0x11,0x22,0x33,0x44,0x8B,0x12}},.slot_gen=2u,.model=PN_BT_MODEL_FREE2,.flags=PN_BT_PEER_FLAG_HID,.name="Free 2"};
    vm.has_learned_map[0]=true;
    vm.scan_count=3u;
    vm.scan[0]=(pn_bt_scan_item_t){.addr={1u,{0x11,0x22,0x33,0x44,0x3A,0x7F}},.rssi=-48,.has_hid=true,.connectable=true,.paired=true,.model=PN_BT_MODEL_FREE2,.name="Free 2"};
    vm.scan[1]=(pn_bt_scan_item_t){.addr={1u,{0x22,0x33,0x44,0x55,0x91,0x04}},.rssi=-61,.has_hid=true,.connectable=true,.paired=false,.model=PN_BT_MODEL_HBTR002_X,.name="HBTR002-X"};
    vm.scan[2]=(pn_bt_scan_item_t){.addr={1u,{0x66,0x77,0x88,0x99,0x01,0x02}},.rssi=-74,.has_hid=false,.connectable=true,.paired=false,.model=PN_BT_MODEL_NONE,.name="Desk Lamp"};
    vm.scan_remain_sec=12u;

    /* 分别在 100%（ui_size=0）和 112%（ui_size=2）验证全部网络与蓝牙页面热区与无碰撞。/ Verify hitboxes at 100% and 112%. */
    const uint8_t sizes[2]={0u,2u};
    for(unsigned si=0;si<2u;si++){
        pn_home_prefs_t hp=pn_home_prefs_default();
        hp.ui_size=sizes[si];
        assert(pn_home_prefs_save_dir(media,root,&hp)==PN_OK);
        assert(pn_settings_ui_open(&ui,pool,media,root,present,NULL)==PN_OK);
        assert(pn_settings_ui_set_lan(&ui,"Home-5G",present,NULL)==PN_OK);
        vm.wanted=false;vm.state=PN_BT_OFF;vm.block_reason=PN_BT_BLOCK_NONE;vm.rf_owner=PN_BT_RF_NONE;vm.active_slot=0xFFu;vm.pair_kind=PN_BT_PAIR_NONE;
        pn_settings_ui_set_ble(&ui,&vm);
        if(si==0u)CAPTURE_SHOT("01_settings_root.pgm");

        /* 进入网络与蓝牙左页签（WiFi 网络）。/ Enter Network & Bluetooth left tab (WiFi). */
        assert(pn_settings_ui_event(&ui,PN_SETUI_WIFI,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==0 && !pn_settings_ui_showing_ble(&ui));
        {
            static const int wifi_empty_cmds[]={PN_SETUI_BACK,PN_SETUI_NET_TAB,PN_SETUI_NET_TAB+1,PN_SETUI_WIFI_SCAN,PN_SETUI_WIFI_EDIT};
            scan_settings_hitboxes(&ui,wifi_empty_cmds,sizeof wifi_empty_cmds/sizeof wifi_empty_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("02_net_wifi_tab.pgm");

        /* 切到右页签（蓝牙翻页器）— 关闭态。/ Switch to right tab (BLE) — Off state. */
        assert(pn_settings_ui_event(&ui,PN_SETUI_NET_TAB+1,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==1 && pn_settings_ui_showing_ble(&ui));
        {
            static const int ble_off_cmds[]={PN_SETUI_BACK,PN_SETUI_NET_TAB,PN_SETUI_NET_TAB+1,PN_SETUI_BLE_TOGGLE,PN_SETUI_BLE_PEER,PN_SETUI_BLE_PEER+1,PN_SETUI_BLE_FORGET};
            scan_settings_hitboxes(&ui,ble_off_cmds,sizeof ble_off_cmds/sizeof ble_off_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("03_ble_tab_off.pgm");

        /* 已连接态。/ Connected state. */
        vm.wanted=true;vm.state=PN_BT_READY;vm.block_reason=PN_BT_BLOCK_NONE;vm.rf_owner=PN_BT_RF_BLE;vm.active_slot=0u;
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
        {
            static const int ble_conn_cmds[]={PN_SETUI_BACK,PN_SETUI_NET_TAB,PN_SETUI_NET_TAB+1,PN_SETUI_BLE_TOGGLE,PN_SETUI_BLE_PEER,PN_SETUI_BLE_PEER+1,PN_SETUI_BLE_CONNECT,PN_SETUI_BLE_LEARN,PN_SETUI_BLE_FORGET,PN_SETUI_BLE_SCAN};
            scan_settings_hitboxes(&ui,ble_conn_cmds,sizeof ble_conn_cmds/sizeof ble_conn_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("04_ble_tab_connected.pgm");
        if(si==1u)CAPTURE_SHOT("09_ble_tab_112pct.pgm");

        /* 忘记确认弹窗。/ Forget confirmation modal. */
        assert(pn_settings_ui_event(&ui,PN_SETUI_BLE_FORGET,present,NULL)==PN_OK);
        {
            static const int forget_cmds[]={PN_SETUI_BLE_FORGET_CANCEL,PN_SETUI_BLE_FORGET_OK};
            scan_settings_hitboxes(&ui,forget_cmds,sizeof forget_cmds/sizeof forget_cmds[0]);
        }
        assert(pn_settings_ui_event(&ui,PN_SETUI_BLE_FORGET_CANCEL,present,NULL)==PN_OK);

        /* WiFi 占用暂停态。/ WiFi-paused state. */
        vm.state=PN_BT_SUSPENDED;vm.block_reason=PN_BT_BLOCK_WIFI;vm.rf_owner=PN_BT_RF_WIFI;vm.active_slot=0xFFu;
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
        {
            static const int ble_wifi_cmds[]={PN_SETUI_BACK,PN_SETUI_NET_TAB,PN_SETUI_NET_TAB+1,PN_SETUI_BLE_TOGGLE,PN_SETUI_BLE_PEER,PN_SETUI_BLE_PEER+1,PN_SETUI_BLE_FORGET};
            scan_settings_hitboxes(&ui,ble_wifi_cmds,sizeof ble_wifi_cmds/sizeof ble_wifi_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("05_ble_tab_wifi_paused.pgm");

        /* 扫描模式 + Just Works & DISPLAY 配对弹窗。/ Scan mode + Just Works & DISPLAY pairing modals. */
        vm.state=PN_BT_SCANNING;vm.block_reason=PN_BT_BLOCK_NONE;vm.rf_owner=PN_BT_RF_BLE;
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BLE_SCAN,present,NULL)==PN_OK && ui.request==PN_SETUI_BLE_SCAN);ui.request=0;
        {
            static const int scan_cmds[]={PN_SETUI_BACK,PN_SETUI_BLE_SCAN_FILTER,PN_SETUI_BLE_SCAN_FILTER+1,PN_SETUI_BLE_SCAN_PICK,PN_SETUI_BLE_SCAN_PICK+1,PN_SETUI_BLE_SCAN_STOP};
            scan_settings_hitboxes(&ui,scan_cmds,sizeof scan_cmds/sizeof scan_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("06_ble_scan.pgm");

        vm.pair_kind=PN_BT_PAIR_JUST_WORKS;vm.pair_addr=vm.scan[1].addr;snprintf(vm.pair_name,sizeof vm.pair_name,"HBTR002-X");vm.pair_remain_sec=24u;
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
        {
            static const int jw_cmds[]={PN_SETUI_BLE_PAIR_REJECT,PN_SETUI_BLE_PAIR_ACCEPT};
            scan_settings_hitboxes(&ui,jw_cmds,sizeof jw_cmds/sizeof jw_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("07_ble_jw_modal.pgm");

        vm.pair_kind=PN_BT_PAIR_DISPLAY;snprintf(vm.pair_passkey,sizeof vm.pair_passkey,"004819");
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
        {
            static const int disp_cmds[]={PN_SETUI_BLE_PAIR_REJECT};
            scan_settings_hitboxes(&ui,disp_cmds,sizeof disp_cmds/sizeof disp_cmds[0]);
        }
        vm.pair_kind=PN_BT_PAIR_NONE;
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);ui.request=0;

        /* 16 B 按键配置模式（步骤 4/5 可选键 + 试按核对）。/ 16 B key-config wizard. */
        vm.state=PN_BT_READY;vm.active_slot=0u;
        vm.learn.phase=PN_BT_LEARN_WAIT_PRESS;vm.learn.step_index=3u;vm.learn.peer_slot=0u;
        vm.learn.optional_choice=PN_BT_ACT_TOOLS;
        vm.learn.has_last_frame=true;vm.learn.last_report_id=1u;vm.learn.last_frame_len=3u;
        vm.learn.last_frame[0]=0x00u;vm.learn.last_frame[1]=0x40u;vm.learn.last_frame[2]=0x00u;
        vm.learn.draft.count=2u;
        vm.learn.draft.entries[0]=(pn_bt_learn_entry_t){.action=PN_BT_ACT_PREVIOUS,.report_id=1u,.frame_len=3u,.frame={0x00,0x80,0x00}};
        vm.learn.draft.entries[1]=(pn_bt_learn_entry_t){.action=PN_BT_ACT_NEXT,.report_id=1u,.frame_len=3u,.frame={0x00,0x40,0x00}};
        snprintf(vm.learn.notice,sizeof vm.learn.notice,"已录上一页与下一页，可选绑扩展键或点跳过。");
        pn_settings_ui_set_ble(&ui,&vm);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BLE_LEARN,present,NULL)==PN_OK && ui.request==PN_SETUI_BLE_LEARN);ui.request=0;
        {
            static const int learn_cmds[]={
                PN_SETUI_BACK,PN_SETUI_BLE_LEARN_OPT,PN_SETUI_BLE_LEARN_OPT+1,PN_SETUI_BLE_LEARN_OPT+2,
                PN_SETUI_BLE_LEARN_OPT+3,PN_SETUI_BLE_LEARN_OPT+4,PN_SETUI_BLE_LEARN_OPT+5,
                PN_SETUI_BLE_LEARN_RETRY,PN_SETUI_BLE_LEARN_NEXT,PN_SETUI_BLE_LEARN_DEFAULT
            };
            scan_settings_hitboxes(&ui,learn_cmds,sizeof learn_cmds/sizeof learn_cmds[0]);
        }
        if(si==0u)CAPTURE_SHOT("08_ble_learn_wizard.pgm");
        if(si==1u)CAPTURE_SHOT("10_ble_learn_112pct.pgm");
        pn_settings_ui_close(&ui);
    }
    /* 恢复默认 100% 字号。/ Restore 100% UI size. */
    pn_home_prefs_t hp=pn_home_prefs_default();
    assert(pn_home_prefs_save_dir(media,root,&hp)==PN_OK);
    capture=saved_capture;
    #undef CAPTURE_SHOT
}
int main(int argc,char **argv){
    const char *ble_shot_dir=NULL;
    if(argc>=3 && strcmp(argv[1],"--ble-shots")==0)ble_shot_dir=argv[2];
    else capture=argc>1?argv[1]:NULL;
    /* 识别器阈值与偏好。/ Recognizer thresholds and preferences. */
    pn_reader_input_t in={0};pn_reader_action_t a;
    assert(tap(&in,171,500,&a) && a==PN_APP_PREVIOUS && tap(&in,513,500,&a) && a==PN_APP_NEXT && tap(&in,341,500,&a) && a==PN_APP_PREVIOUS && tap(&in,342,500,&a) && a==PN_APP_NEXT);
    assert(swipe(&in,400,500,336,500,&a) && a==PN_APP_NEXT && !swipe(&in,400,500,337,500,&a) && swipe(&in,300,500,400,560,&a) && a==PN_APP_PREVIOUS && !swipe(&in,300,500,400,580,&a));
    in.config.left_hand=true;assert(tap(&in,100,500,&a) && a==PN_APP_NEXT && tap(&in,600,500,&a) && a==PN_APP_PREVIOUS && swipe(&in,400,500,300,500,&a) && a==PN_APP_NEXT);
    in.config=(pn_reader_input_config_t){.no_swipe=true};assert(!swipe(&in,400,500,300,500,&a) && tap(&in,600,500,&a) && a==PN_APP_NEXT);
    in.config=(pn_reader_input_config_t){.no_edge_tap=true};assert(!tap(&in,600,500,&a) && swipe(&in,400,500,300,500,&a) && !tap(&in,342,500,&a));
    /* 记录：无记录EMPTY、往返、未知标志拒绝。/ Record: EMPTY without one, round trip, unknown flags rejected. */
    char root[]="/tmp/pn-settings-XXXXXX";assert(mkdtemp(root));
    pn_media_t media;pn_media_init(&media);assert(pn_media_attach(&media,1)==PN_OK);
    uint8_t flags=0xee;assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==PN_INPUT_FLAGS_DEFAULT);
    pn_media_lease_t lease;assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&lease)==PN_OK);pn_journal_files_t files;pn_journal_io_t io;assert(pn_input_prefs_files(&files,&media,&lease,root,&io)==PN_OK);
    assert(pn_input_prefs_save(&io,0xc0)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_OK && flags==0xc0 && pn_input_prefs_save(&io,0x20)==PN_OK && pn_input_prefs_save(&io,PN_INPUT_LEFT_HAND)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_OK && flags==PN_INPUT_LEFT_HAND);
    uint8_t future[6]={'P','N','I','P',4,0};assert(pn_journal_save(&io,future,6)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_UNSUPPORTED);
    // v3只承载水波纹；v2带样式3或v3不带都是损坏的混合。/ v3 carries only ripple; v2 with style 3 or v3 without it are inconsistent mixes.
    uint8_t mixed[6]={'P','N','I','P',3,0};assert(pn_journal_save(&io,mixed,6)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_UNSUPPORTED);mixed[4]=2;mixed[5]=0xc0;assert(pn_journal_save(&io,mixed,6)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_UNSUPPORTED);
    /* 外观记录：默认、非法密度、CRC回退、未来版本和错误不改输出。/ Appearance records: defaults, invalid density, CRC fallback, future versions and output preservation on errors. */
    {pn_journal_files_t sf;pn_journal_io_t sio;pn_shelf_prefs_t prefs=pn_shelf_prefs_default(),out={.columns=4,.style=PN_SHELF_SPINES};
     assert(pn_shelf_prefs_files(&sf,&media,&lease,root,&sio)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_EMPTY && out.columns==4);
     assert(pn_shelf_prefs_save(&sio,&prefs)==PN_OK);prefs.columns=2;assert(pn_shelf_prefs_save(&sio,&prefs)==PN_INVALID);
     prefs=(pn_shelf_prefs_t){.columns=4,.style=PN_SHELF_WOOD};assert(pn_shelf_prefs_save(&sio,&prefs)==PN_OK);
     FILE *bad=fopen(sf.paths[1],"r+b");assert(bad && !fseek(bad,-1,SEEK_END));int byte=fgetc(bad);assert(byte>=0 && !fseek(bad,-1,SEEK_END) && fputc(byte^1,bad)>=0 && !fclose(bad));
     assert(pn_shelf_prefs_load(&sio,&out)==PN_OK && out.columns==3 && out.style==PN_SHELF_DEFAULT);
     uint8_t unknown[8]={'P','N','S','H',5,4,0,0};assert(pn_journal_save(&sio,unknown,8)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_UNSUPPORTED && out.columns==3);
     unknown[4]=1;unknown[5]=7;assert(pn_journal_save(&sio,unknown,8)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_CORRUPT && out.columns==3);
     uint8_t legacy[8]={'P','N','S','H',1,4,3,0};
     assert(pn_journal_save(&sio,legacy,sizeof legacy)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_OK);
     assert(out.columns==4 && out.style==PN_SHELF_PAPER && !out.folder_hidden);
     legacy[4]=2;assert(pn_journal_save(&sio,legacy,sizeof legacy)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_OK && out.style==PN_SHELF_SPINES);
     assert(pn_shelf_appearance(PN_SHELF_DEFAULT,out.landscape_appearance[PN_SHELF_DEFAULT]).title);
     prefs=out;prefs.landscape_appearance[PN_SHELF_DEFAULT]=4;prefs.landscape_appearance[PN_SHELF_PAPER]=2;
     assert(pn_shelf_prefs_save(&sio,&prefs)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_OK);
     pn_shelf_appearance_t changed=pn_shelf_appearance(PN_SHELF_DEFAULT,out.landscape_appearance[PN_SHELF_DEFAULT]);
     assert(changed.rounded && !changed.title);
     changed=pn_shelf_appearance(PN_SHELF_PAPER,out.landscape_appearance[PN_SHELF_PAPER]);
     assert(changed.rounded && changed.title && !pn_shelf_appearance(PN_SHELF_WOOD,8).title);
     legacy[7]=1;
     assert(pn_journal_save(&sio,legacy,sizeof legacy)==PN_OK && pn_shelf_prefs_load(&sio,&out)==PN_OK && !out.folder_hidden);
     prefs=pn_shelf_prefs_default();assert(!prefs.folder_hidden && pn_shelf_prefs_save(&sio,&prefs)==PN_OK);
     assert(pn_shelf_folder_load(&media,&lease,root,&out)==PN_OK && !out.folder_hidden);
    }
    assert(pn_input_prefs_save(&io,0)==PN_OK);assert(pn_media_release(&media,&lease)==PN_OK);
    {pn_shelf_prefs_t current,restored;
     assert(pn_settings_load_shelf(&media,root,&current)==PN_OK && !current.folder_hidden);
     assert(pn_shelf_toggle_folder(&media,root,&current)==PN_OK && current.folder_hidden);
     assert(pn_settings_load_shelf(&media,root,&restored)==PN_OK && restored.folder_hidden && restored.tools_hidden);
     assert(pn_shelf_toggle_folder(&media,root,&restored)==PN_OK && !restored.folder_hidden);
     assert(pn_settings_load_shelf(&media,root,&current)==PN_OK && !current.folder_hidden && current.tools_hidden);
    }
    /* 样式与旧版本：新记录持久化，旧版无样式。/ Styles and legacy versions: persist new records, legacy has no effect. */
    assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&lease)==PN_OK);
    assert(pn_input_prefs_files(&files,&media,&lease,root,&io)==PN_OK);
    assert(pn_input_prefs_save(&io,0x80)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_OK && flags==0x80);
    uint8_t legacy[6]={'P','N','I','P',1,PN_INPUT_LEFT_HAND};assert(pn_journal_save(&io,legacy,6)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_OK && flags==PN_INPUT_LEFT_HAND);
    assert(pn_input_prefs_save(&io,0xc0)==PN_OK && pn_input_prefs_load(&io,&flags)==PN_OK && flags==0xc0);
    assert(pn_input_prefs_save(&io,0)==PN_OK && pn_media_release(&media,&lease)==PN_OK);
    /* 设置页。/ Settings page. */
    pn_pool_t pool;assert(!pn_pool_init(&pool,2u*1024u*1024u,NULL,NULL,NULL));pn_settings_ui_t ui={0};
    assert(pn_settings_ui_open(&ui,&pool,&media,root,present,NULL)==PN_OK && ui.active && ui.presented && ui.flags==0);
    assert(!ui.index_wait && pn_settings_ui_event(&ui,PN_SETUI_ABOUT,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==3 && pn_settings_ui_tab(&ui)==0);
    assert(pn_settings_ui_hit(&ui,186,162)==PN_SETUI_ABOUT_TAB && pn_settings_ui_hit(&ui,496,162)==PN_SETUI_ABOUT_TAB+1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_ABOUT_TAB+1,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==1);
    for(int y=0;y<1216;y++)assert(pn_settings_ui_hit(&ui,400,y)!=PN_SETUI_INDEX_WAIT);
    /* 隐藏入口后保留旧存档及内部命令兼容，不静默重写偏好。/ Preserve old preferences and internal commands after hiding the entry, without silently rewriting settings. */
    assert(pn_settings_ui_event(&ui,PN_SETUI_INDEX_WAIT,present,NULL)==PN_OK && ui.index_wait);
    bool wait=false;assert(pn_settings_load_index(&media,root,&wait)==PN_OK && wait);
    assert(pn_settings_ui_event(&ui,PN_SETUI_INDEX_WAIT,present,NULL)==PN_OK && !ui.index_wait);
    assert(pn_media_acquire(&media,PN_MEDIA_READ,&lease)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_INDEX_WAIT,present,NULL)==PN_BUSY && !ui.index_wait);
    assert(pn_media_release(&media,&lease)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);

    /* V2 一级页：阅读（全局排版、翻页与按键、阅读状态栏）、外观与屏幕（字体与界面、锁屏与唤醒默认进壁纸与遮罩、屏幕刷新与方向）、设备与系统（WiFi 网络、时间、更新与关于）；3 组 8 行、热区互不重叠。
     * V2 Root page: 3 groups, 8 rows (Reading / Appearance & Screen / Device & System), single page without scrolling; Lock & Wake defaults to Wallpaper & Mask tab. */
    assert(pn_settings_ui_hit(&ui,100,170)==-1 && pn_settings_ui_hit(&ui,100,230)==PN_SETUI_GLOBAL_STYLE && pn_settings_ui_hit(&ui,100,318)==PN_SETUI_KEYS && pn_settings_ui_hit(&ui,100,406)==PN_SETUI_STATUS_BAR && pn_settings_ui_hit(&ui,100,475)==-1 && pn_settings_ui_hit(&ui,100,550)==PN_SETUI_FONTS && pn_settings_ui_hit(&ui,100,638)==PN_SETUI_WALLPAPER && pn_settings_ui_hit(&ui,100,726)==PN_SETUI_REFRESH && pn_settings_ui_hit(&ui,100,796)==-1 && pn_settings_ui_hit(&ui,100,870)==PN_SETUI_WIFI && pn_settings_ui_hit(&ui,100,958)==PN_SETUI_ABOUT && pn_settings_ui_hit(&ui,100,1040)==-1 && pn_settings_ui_hit(&ui,100,60)==-1 && pn_settings_ui_hit(&ui,560,100)==-1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_WALLPAPER,present,NULL)==PN_OK && ui.request==PN_SETUI_WALLPAPER && ui.active);ui.request=0;
    {
        static const int root_cmds[]={
            PN_SETUI_GLOBAL_STYLE,PN_SETUI_KEYS,PN_SETUI_STATUS_BAR,
            PN_SETUI_FONTS,PN_SETUI_WALLPAPER,PN_SETUI_REFRESH,
            PN_SETUI_WIFI,PN_SETUI_ABOUT,
            PN_SETUI_HOME,PN_SETUI_SHELF,PN_SETUI_TRANSFER
        };
        scan_settings_hitboxes(&ui,root_cmds,sizeof root_cmds/sizeof root_cmds[0]);
    }
    /* 全局排版与单书排版对齐（含全部12项、边距详调、阅读背景、书内图片/上下栏与重置），以及主页个性化与顶部横幅快速缓存。/ Global typesetting parity with book style (all 12 fields, margins, backgrounds, images/bars & reset) plus Home personalization & fast banner cache. */
    assert(pn_settings_ui_event(&ui,PN_SETUI_GLOBAL_STYLE,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_ADJ+1,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_BARS,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_IMAGES,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_ADJ+15,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_EXT+1,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_MARGINS,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_MADJ+1,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_BG,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_BG_ITEM+2,present,NULL)==PN_OK);
    // 负字间距、全局半屏阅读线微调与全屏预览、以及章节标题子页立即持久化。/ Negative tracking, global guide micro-editor, full-screen preview and chapter sub-page save immediately.
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_ADJ+10,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,300,200)==PN_SETUI_GSTYLE_PREVIEW && pn_settings_ui_hit(&ui,330,161)==PN_SETUI_GSTYLE_PREVIEW);
    /* 基础排版 5×2 网格：阅读方向|字号、行距|段距、边距|边距详调、首行缩进|字间距、字重|清晰度。
     * Basic tab 5x2 grid: Direction|Size, Line|Para, Margin|MarginDetails, Indent|Tracking, Weight|Clarity. */
    assert(pn_settings_ui_hit(&ui,100,535)==PN_SETUI_DIRECTION_H && pn_settings_ui_hit(&ui,250,535)==PN_SETUI_DIRECTION_V);
    assert(pn_settings_ui_hit(&ui,100,485)==-1 && pn_settings_ui_hit(&ui,182,535)==-1);
    assert(pn_settings_ui_hit(&ui,500,775)==PN_SETUI_GSTYLE_MARGINS && pn_settings_ui_hit(&ui,360,725)==PN_SETUI_GSTYLE_MARGINS && pn_settings_ui_hit(&ui,640,825)==PN_SETUI_GSTYLE_MARGINS);
    assert(pn_settings_ui_hit(&ui,260,735)==-1 && pn_settings_ui_hit(&ui,260,785)==PN_SETUI_GSTYLE_ADJ+7);
    assert(pn_settings_ui_event(&ui,PN_SETUI_DIRECTION_V,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_PREVIEW,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_DIRECTION_H,present,NULL)==PN_OK);
    /* 基础排版页 5×2 半宽步进卡片热区与标签/中段隔离检查。/ Verify 5x2 basic-tab stepper hit regions are separated from labels and value bands. */
    {static const struct {int row,col,cmd;} step_map[8]={
        {0,1,PN_SETUI_GSTYLE_ADJ},    {1,0,PN_SETUI_GSTYLE_ADJ+2},
        {1,1,PN_SETUI_GSTYLE_ADJ+4},  {2,0,PN_SETUI_GSTYLE_ADJ+6},
        {3,0,PN_SETUI_GSTYLE_ADJ+8},  {3,1,PN_SETUI_GSTYLE_ADJ+10},
        {4,0,PN_SETUI_GSTYLE_ADJ+12}, {4,1,PN_SETUI_GSTYLE_ADJ+14}
     };
     for(int i=0;i<8;i++){
         int left=32+step_map[i].col*320,top=466+step_map[i].row*126,cmd=step_map[i].cmd;
         assert(pn_settings_ui_hit(&ui,left+40,top+20)==-1);
         assert(pn_settings_ui_hit(&ui,left+150,top+72)==-1);
         assert(pn_settings_ui_hit(&ui,left+40,top+72)==cmd);
         assert(pn_settings_ui_hit(&ui,left+260,top+72)==cmd+1);
     }
     for(int row=0;row<5;row++)assert(pn_settings_ui_hit(&ui,340,466+row*126+56)==-1);
    }
    /* 我的排版方案：16 槽位 2 列×8 行全显、空槽按需写盘且与底部按钮无重叠。
     * Named layout picker: 16 slots in a 2x8 grid, lazy empty slots on disk, disjoint from footer buttons. */
    {assert(pn_settings_ui_hit(&ui,580,350)==PN_LPICK_OPEN && pn_settings_ui_event(&ui,PN_LPICK_OPEN,present,NULL)==PN_OK);
     for(int i=0;i<PN_LAYOUT_SLOTS;i++){
         int sx=32+(i%2)*318,sy=196+(i/2)*96;
         assert(pn_settings_ui_hit(&ui,sx+20,sy+20)==PN_LPICK_SLOT+i);
         assert(pn_settings_ui_hit(&ui,sx+280,sy+64)==PN_LPICK_SLOT+i);
         assert(pn_settings_ui_hit(&ui,340,sy+42)==-1);
     }
     assert(pn_settings_ui_hit(&ui,150,956)==-1 && pn_settings_ui_hit(&ui,330,1110)==PN_LPICK_SAVE);
     /* 保存至第 16 号槽位并核对空槽 1..15 未落盘。/ Save into slot 16 and verify unused slots 1..15 remain empty on disk. */
     assert(pn_settings_ui_event(&ui,PN_LPICK_SLOT+15,present,NULL)==PN_OK);
     assert(pn_settings_ui_event(&ui,PN_LPICK_SAVE,present,NULL)==PN_OK);
     assert(pn_settings_ui_event(&ui,PN_LPICK_CONFIRM,present,NULL)==PN_OK);
     char sname[PN_LAYOUT_NAME]={0};
     assert(pn_layout_name(&media,root,15,sname)==PN_OK && !strcmp(sname,"排版16"));
     for(unsigned i=0;i<15;i++)assert(pn_layout_name(&media,root,i,sname)==PN_EMPTY);
     assert(pn_settings_ui_hit(&ui,120,1110)==PN_LPICK_RENAME && pn_settings_ui_hit(&ui,540,1110)==PN_LPICK_LOAD);
     assert(pn_settings_ui_event(&ui,PN_LPICK_BACK,present,NULL)==PN_OK);
    }
    /* 切换到「样式与显示」分页核对全部八张分组卡片及返回保持分页。/ Switch to Style & Display tab and verify all 8 grouped cards and tab retention. */
    assert(pn_settings_ui_hit(&ui,180,420)==PN_SETUI_GSTYLE_TAB && pn_settings_ui_hit(&ui,500,420)==PN_SETUI_GSTYLE_TAB+1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_TAB+1,present,NULL)==PN_OK);
    const int style_tops[4]={504,636,808,940};
    const int lower_cells[][2]={{PN_SETUI_GSTYLE_FONTS,PN_SETUI_GSTYLE_BG},
                                {PN_SETUI_GSTYLE_CHAPTER,PN_SETUI_GSTYLE_QUOTE},
                                {PN_SETUI_GSTYLE_GUIDE,PN_SETUI_STATUS_BAR},
                                {PN_SETUI_GSTYLE_BARS,PN_SETUI_GSTYLE_IMAGES}};
    for(int row=0;row<4;row++){
        int top=style_tops[row];
        for(int col=0;col<2;col++){
            int left=32+col*320;
            assert(pn_settings_ui_hit(&ui,left,top)==lower_cells[row][col]);
            assert(pn_settings_ui_hit(&ui,left+299,top+115)==lower_cells[row][col]);
            assert(pn_settings_ui_hit(&ui,left+150,top-1)==-1 && pn_settings_ui_hit(&ui,left+150,top+116)==-1);
        }
        assert(pn_settings_ui_hit(&ui,340,top+58)==-1);
    }
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_PREVIEW,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,340,600)==PN_SETUI_BACK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,300,300)==PN_SETUI_GSTYLE_PREVIEW && pn_settings_ui_hit(&ui,80,650)==PN_SETUI_BACK && pn_settings_ui_hit(&ui,600,650)==PN_SETUI_GSTYLE_GUIDE_RESET);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_STYLE,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,290,840)==-1 && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_ADJ+1,present,NULL)==PN_EMPTY);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_STYLE+3,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,290,950)==-1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_STYLE+1,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_ADJ+5,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_ADJ+7,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_ADJ+9,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_PREVIEW,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_CHAPTER,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,300,1120)==PN_SETUI_GSTYLE_PREVIEW && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_CADJ+5,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_CADJ+7,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_CHAPTER,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,275,650)==PN_SETUI_GSTYLE_TYPE_ADJ+1 && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_TYPE_ADJ+1,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,182,670)==PN_SETUI_GSTYLE_DESIGNS && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_DESIGNS,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,340,480)==-1 && pn_settings_ui_hit(&ui,70,90)==PN_SETUI_BACK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,182,670)==PN_SETUI_GSTYLE_DESIGNS);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_DESIGNS,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,120,250)==PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_ORIGINAL);
    int turn_gallery=pn_settings_ui_hit(&ui,540,1120);
    assert(turn_gallery==PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_STYLE_COUNT+1);
    assert(pn_settings_ui_event(&ui,turn_gallery,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_RETIRED_13,present,NULL)==PN_EMPTY);
    const unsigned middle[]={PN_CHAPTER_RAIN,PN_CHAPTER_FAULT,PN_CHAPTER_RIBBON,PN_CHAPTER_DIAGONAL,PN_CHAPTER_TYPEBLOCK,PN_CHAPTER_TICKET,PN_CHAPTER_AXIAL};
    for(unsigned i=0;i<sizeof middle/sizeof middle[0];i++)
        assert(pn_settings_ui_hit(&ui,120+(i%2)*320,250+(i/2)*230)==PN_SETUI_GSTYLE_DESIGN_PICK+(int)middle[i]);
    assert(pn_settings_ui_hit(&ui,440,940)==-1);
    assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,540,1120),present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,540,1120)==-1);
    for(int i=0;i<8;i++)assert(pn_settings_ui_hit(&ui,120+(i%2)*320,250+(i/2)*230)==PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_OPEN_FRAME+i);
    assert(pn_settings_ui_hit(&ui,450,150)==PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_RISING_SLASH);
    assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,450,690),present,NULL)==PN_OK);
    pn_style_t graphic;assert(pn_style_global_load(&media,root,&graphic)==PN_OK && graphic.chapter_style==PN_CHAPTER_SPLIT_REGISTER);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_DESIGNS,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,120,250)==PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_OPEN_FRAME);
    assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,100,1120),present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,100,1120),present,NULL)==PN_OK);
    int design=pn_settings_ui_hit(&ui,510,250);
    assert(design==PN_SETUI_GSTYLE_DESIGN_PICK+PN_CHAPTER_FOLIO && pn_settings_ui_event(&ui,design,present,NULL)==PN_OK);
    pn_style_t saved_design;assert(pn_style_global_load(&media,root,&saved_design)==PN_OK && saved_design.chapter_style==PN_CHAPTER_FOLIO);
    assert(pn_settings_ui_hit(&ui,500,786)==-1 && pn_settings_ui_hit(&ui,100,900)==-1);
    assert(pn_settings_ui_hit(&ui,500,650)==PN_SETUI_GSTYLE_FONT && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_FONT,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,300,185)==PN_SETUI_GSTYLE_FONT_PICK+PN_STYLE_FONT_FALLBACK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_FONT_PICK+PN_STYLE_FONT_FALLBACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,500,690)==PN_SETUI_GSTYLE_QUOTE && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_QUOTE,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,275,410)==PN_SETUI_GSTYLE_TYPE_ADJ+7 && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_TYPE_ADJ+7,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,620,410)==PN_SETUI_GSTYLE_TYPE_ADJ+9 && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_TYPE_ADJ+9,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_PREVIEW,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    assert(pn_settings_ui_hit(&ui,600,90)==PN_SETUI_GSTYLE_QUOTE_RESET && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_QUOTE_RESET,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,500,690)==PN_SETUI_GSTYLE_QUOTE);
    {pn_style_t gs={0};assert(pn_style_global_load(&media,root,&gs)==PN_OK && gs.pixels==46 && gs.tracking_percent==-5 && gs.reading_line_follow==0 && gs.reading_line_thickness_extra==0 && gs.reading_line_dash==14 && gs.reading_line_gap==12 && gs.reading_line_offset==2 && gs.chapter_scale_percent==130 && gs.chapter_align==1 && gs.footer_title_mode==0 && gs.chapter_face==1 && gs.hide_bars==1 && gs.hide_images==1 && gs.clarity==1 && gs.reading_line==1 && gs.margin_top==2 && gs.background==7);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_GUIDE_RESET,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    {pn_style_t gs={0};assert(pn_style_global_load(&media,root,&gs)==PN_OK && !gs.reading_line && !gs.reading_line_dash && !gs.reading_line_gap && !gs.reading_line_offset && !gs.reading_line_follow);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_GSTYLE_RESET,present,NULL)==PN_OK);
    {pn_style_t gs={0};assert(pn_style_global_load(&media,root,&gs)==PN_OK && gs.pixels==44 && !gs.hide_bars && !gs.hide_images && !gs.margin_top && !gs.background);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);
    {uint8_t *bpx=pn_alloc(&pool,PN_HOME_BANNER_BYTES),*bout=pn_alloc(&pool,PN_HOME_BANNER_BYTES);assert(bpx && bout);memset(bpx,0x5a,PN_HOME_BANNER_BYTES);
     assert(pn_home_banner_cache_save(&media,root,"demo.png",bpx,PN_HOME_BANNER_BYTES)==PN_OK);
     assert(pn_home_banner_cache_load(&media,root,"other.png",bout,PN_HOME_BANNER_BYTES)==PN_EMPTY);
     assert(pn_home_banner_cache_load(&media,root,"demo.png",bout,PN_HOME_BANNER_BYTES)==PN_OK && !memcmp(bpx,bout,PN_HOME_BANNER_BYTES));
     /* v1 旧版已浅化缓存必须自动失效，触发按原始灰阶重解。/ Legacy v1 pre-washed banner cache must auto-invalidate so raw grayscale is rebuilt. */
     {char cpath[512];snprintf(cpath,sizeof cpath,"%s/home_banner.raw",root);FILE *cf=fopen(cpath,"r+b");assert(cf);
      assert(fseek(cf,4,SEEK_SET)==0);uint8_t v1[4]={1,0,0,0};assert(fwrite(v1,1,4,cf)==4);assert(fclose(cf)==0);}
     assert(pn_home_banner_cache_load(&media,root,"demo.png",bout,PN_HOME_BANNER_BYTES)==PN_EMPTY);
     pn_home_banner_cache_clear(&media,root);
     assert(pn_home_banner_cache_load(&media,root,"demo.png",bout,PN_HOME_BANNER_BYTES)==PN_EMPTY);
     pn_free(bpx);pn_free(bout);}
    /* 首页横幅深浅档位（0标准/1浅/2深/3原图）与界面字号/深浅独立持久化并验证非法值拒绝。
     * Home banner shade presets (0 standard/1 light/2 dark/3 raw) persist alongside ui_size/ui_depth and reject invalid values. */
    {
        pn_media_lease_t lease;
        pn_journal_files_t files;
        pn_journal_io_t io;
        assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&lease)==PN_OK);
        assert(pn_home_prefs_files(&files,&media,&lease,root,&io)==PN_OK);
        enum { legacy_size=8+PN_HOME_HEADER_MAX+PN_HOME_BANNER_MAX };
        static const uint8_t legacy_flags[]={0,2,0x12,0x1e,0x1e};
        for(unsigned version=1;version<=5;version++){
            // 直接构造旧版负载，验证升级读取及关闭时写回原字节。/ Seed old payloads and verify migration and byte-for-byte writes with the switch off.
            uint8_t payload[legacy_size+1]={'P','N','H','M',(uint8_t)version,1,5,legacy_flags[version-1]};
            payload[8]='A';
            memcpy(payload+8+PN_HOME_HEADER_MAX,"a.png",5);
            payload[legacy_size]=5;
            size_t length=legacy_size+(version==5);
            assert(pn_journal_save(&io,payload,length)==PN_OK);
            pn_home_prefs_t old={.banner_hide_text=true};
            assert(pn_home_prefs_load(&io,&old)==PN_OK && !old.banner_hide_text);
            assert(!strcmp(old.header,"A") && !strcmp(old.banner,"a.png"));
            assert(old.ui_size==(version>=2?2:0) && old.ui_depth==(version>=3?1:0));
            assert(old.banner_depth==(version>=4?PN_HOME_BANNER_DEPTH_RAW:PN_HOME_BANNER_DEPTH_STANDARD));
            assert(old.recent_style==(version==5?PN_HOME_RECENT_SPINES:PN_HOME_RECENT_LIST));
            assert(old.rhythm==(version==5?PN_HOME_RHYTHM_MONTH:PN_HOME_RHYTHM_WEEK));
            pn_record_t record;
            assert(pn_home_prefs_save(&io,&old)==PN_OK && pn_journal_load(&io,&record)==PN_OK);
            assert(record.size==length && !memcmp(record.payload,payload,length));
            old.banner_hide_text=true;
            assert(pn_home_prefs_save(&io,&old)==PN_OK && pn_journal_load(&io,&record)==PN_OK);
            assert(record.size==legacy_size+1 && record.payload[4]==6 && (record.payload[7]&0x40u));
            pn_home_prefs_t current={0};
            assert(pn_home_prefs_load(&io,&current)==PN_OK && current.banner_hide_text);
            assert(!strcmp(current.header,old.header) && !strcmp(current.banner,old.banner));
            assert(current.ui_size==old.ui_size && current.ui_depth==old.ui_depth && current.banner_depth==old.banner_depth);
            assert(current.recent_style==old.recent_style && current.rhythm==old.rhythm);
            current.banner_hide_text=false;
            assert(pn_home_prefs_save(&io,&current)==PN_OK && pn_journal_load(&io,&record)==PN_OK);
            assert(record.size==length && !memcmp(record.payload,payload,length));
        }
        assert(pn_media_release(&media,&lease)==PN_OK);
    }
    {pn_home_prefs_t hp=pn_home_prefs_default(),reread={0};
     hp.ui_size=2;hp.ui_depth=1;hp.banner_depth=PN_HOME_BANNER_DEPTH_RAW;strcpy(hp.header,"测试横幅");
     assert(pn_home_prefs_save_dir(&media,root,&hp)==PN_OK && pn_home_prefs_load_dir(&media,root,&reread)==PN_OK);
     assert(reread.ui_size==2 && reread.ui_depth==1 && reread.banner_depth==PN_HOME_BANNER_DEPTH_RAW && !strcmp(reread.header,"测试横幅"));
     assert(reread.recent_style==PN_HOME_RECENT_LIST && reread.rhythm==PN_HOME_RHYTHM_WEEK);
     hp.banner_depth=4;assert(pn_home_prefs_save_dir(&media,root,&hp)==PN_INVALID);
     hp=pn_home_prefs_default();assert(pn_home_prefs_save_dir(&media,root,&hp)==PN_OK);
     assert(pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_LIGHT)>pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_STANDARD));
     assert(pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_STANDARD)>pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_DARK));
     assert(pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_DARK)>pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_RAW));
     assert(pn_home_banner_shade(4,PN_HOME_BANNER_DEPTH_RAW)==4);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_APPEARANCE,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_FONTS_TAB,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,200,630)==PN_SETUI_HOME_MOTTO && pn_settings_ui_hit(&ui,200,720)==PN_SETUI_HOME_BANNER);
    {
        int taps[][2]={{580,90},{75,450},{240,230},{75,450}};
        for(unsigned i=0;i<4;i++){
            int cmd=pn_settings_ui_hit(&ui,taps[i][0],taps[i][1]);
            assert(cmd>=0 && pn_settings_ui_event(&ui,cmd,present,NULL)==PN_OK);
        }
        pn_home_prefs_t saved;
        assert(pn_home_prefs_load_dir(&media,root,&saved)==PN_OK);
        assert(pn_home_quick(saved.shortcuts,0)==PN_QUICK_BLE && pn_home_quick(saved.shortcuts,1)==PN_QUICK_SEARCH);
        assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,580,90),present,NULL)==PN_OK);
        assert(pn_home_prefs_load_dir(&media,root,&saved)==PN_OK && !saved.shortcuts);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK);
    }
    {const int xs[]={260,370,480,590};
     for(unsigned i=0;i<PN_HOME_RECENT_COUNT;i++){
         int cmd=pn_settings_ui_hit(&ui,xs[i],856);
         assert(cmd==PN_SETUI_HOME_RECENT_STYLE+(int)i && pn_settings_ui_event(&ui,cmd,present,NULL)==PN_OK && ui.home.recent_style==i);
     }
     assert(pn_settings_ui_hit(&ui,540,962)==PN_SETUI_HOME_RHYTHM+1);
     assert(pn_settings_ui_event(&ui,PN_SETUI_HOME_RHYTHM+1,present,NULL)==PN_OK);
     pn_home_prefs_t hp={0};assert(pn_home_prefs_load_dir(&media,root,&hp)==PN_OK && hp.recent_style==PN_HOME_RECENT_MINIMAL && hp.rhythm==PN_HOME_RHYTHM_MONTH);
     assert(pn_settings_ui_event(&ui,PN_SETUI_HOME_RECENT_STYLE,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_HOME_RHYTHM,present,NULL)==PN_OK);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_HOME_MOTTO,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_MOTTO_PRESET+1,present,NULL)==PN_OK && !strcmp(ui.home.header,"开卷有益") && !strcmp(pn_w_brand(),"开卷有益"));
    {pn_home_prefs_t hp={0};assert(pn_home_prefs_load_dir(&media,root,&hp)==PN_OK && !strcmp(hp.header,"开卷有益"));}
    assert(pn_settings_ui_event(&ui,PN_SETUI_MOTTO_RESET,present,NULL)==PN_OK && !*ui.home.header && !*pn_w_brand());
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_HOME_BANNER,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BANNER_DEFAULT,present,NULL)==PN_OK);
    {
        static const int hb_cmds[]={
            PN_SETUI_BACK,PN_SETUI_BANNER_DEFAULT,PN_SETUI_BANNER_HIDE_TEXT,
            PN_SETUI_BANNER_DEPTH,PN_SETUI_BANNER_DEPTH+1,PN_SETUI_BANNER_DEPTH+2,PN_SETUI_BANNER_DEPTH+3
        };
        scan_settings_hitboxes(&ui,hb_cmds,sizeof hb_cmds/sizeof hb_cmds[0]);
        assert(pn_settings_ui_hit(&ui,260,390)==PN_SETUI_BANNER_DEPTH+0);
        assert(pn_settings_ui_hit(&ui,372,390)==PN_SETUI_BANNER_DEPTH+1);
        assert(pn_settings_ui_hit(&ui,484,390)==PN_SETUI_BANNER_DEPTH+2);
        assert(pn_settings_ui_hit(&ui,596,390)==PN_SETUI_BANNER_DEPTH+3);
        int hide=pn_settings_ui_hit(&ui,602,482);
        assert(hide==PN_SETUI_BANNER_HIDE_TEXT && !ui.home.banner_hide_text);
        assert(pn_settings_ui_event(&ui,hide,present,NULL)==PN_OK && ui.home.banner_hide_text);
        pn_home_prefs_t saved=pn_home_prefs_default();
        assert(pn_home_prefs_load_dir(&media,root,&saved)==PN_OK && saved.banner_hide_text);
        static const uint8_t want_depth[4]={PN_HOME_BANNER_DEPTH_LIGHT,PN_HOME_BANNER_DEPTH_STANDARD,PN_HOME_BANNER_DEPTH_DARK,PN_HOME_BANNER_DEPTH_RAW};
        uint8_t mountain_px[4]={0};
        for(int i=0;i<4;i++){
            assert(pn_settings_ui_event(&ui,PN_SETUI_BANNER_DEPTH+i,present,NULL)==PN_OK && ui.home.banner_depth==want_depth[i]);
            pn_home_prefs_t hp={0};assert(pn_home_prefs_load_dir(&media,root,&hp)==PN_OK && hp.banner_depth==want_depth[i] && hp.banner_hide_text);
            /* 预览卡近山区域 (px+516=548, py+120=260) 应随四档逐级加深。/ Preview card near-mountain pixel deepens across all four presets. */
            mountain_px[i]=last_banner_px;
        }
        assert(mountain_px[0]>mountain_px[1] && mountain_px[1]>mountain_px[2] && mountain_px[2]>mountain_px[3]);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BANNER_DEPTH+1,present,NULL)==PN_OK && ui.home.banner_depth==PN_HOME_BANNER_DEPTH_STANDARD);
        assert(pn_settings_ui_event(&ui,hide,present,NULL)==PN_OK && !ui.home.banner_hide_text);
        assert(pn_home_prefs_load_dir(&media,root,&saved)==PN_OK && !saved.banner_hide_text);
    }
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);
    assert(pn_settings_ui_hit(&ui,100,1150)==PN_SETUI_HOME && pn_settings_ui_hit(&ui,260,1150)==PN_SETUI_SHELF && pn_settings_ui_hit(&ui,430,1150)==PN_SETUI_TRANSFER && pn_settings_ui_hit(&ui,600,1150)==-1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TRANSFER,present,NULL)==PN_OK && ui.request==PN_SETUI_TRANSFER && ui.active);ui.request=0;
    /* 屏幕刷新与方向（刷新策略、翻页刷新、界面切换动效、屏幕方向 + 立即全刷）。
     * Screen Refresh (clean 3 sections: strategy, page-turn effect, UI transition effect + Full Refresh). */
    assert(pn_settings_ui_event(&ui,PN_SETUI_REFRESH,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==2 && pn_settings_ui_hit(&ui,100,60)==PN_SETUI_BACK);
    {
        static const int refresh_cmds[]={
            PN_SETUI_BACK,PN_SETUI_FULL_REFRESH,PN_SETUI_LAB,
            PN_SETUI_LEVEL+1,PN_SETUI_LEVEL,PN_SETUI_LEVEL+2,
            PN_SETUI_TURN,PN_SETUI_TURN_CRISP,PN_SETUI_TURN+1,PN_SETUI_TURN_FAST,PN_SETUI_SCAN,
            PN_SETUI_SAME_PAGE_PUSH,PN_SETUI_SAME_PAGE_PUSH+1,
            PN_SETUI_PUSH,PN_SETUI_PUSH+1,PN_SETUI_PUSH+2,
            PN_SETUI_ROOT_EFFECT,PN_SETUI_ROOT_EFFECT+1,
            PN_SETUI_ORIENT_PORTRAIT,PN_SETUI_ORIENT_LAND_R,PN_SETUI_ORIENT_LAND_L
        };
        scan_settings_hitboxes(&ui,refresh_cmds,sizeof refresh_cmds/sizeof refresh_cmds[0]);
    }
    assert(pn_settings_ui_hit(&ui,300,1012)==PN_SETUI_LAB);
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB,present,NULL));
    const int lab_commands[]={PN_SETUI_BACK,PN_SETUI_LAB_MODE,PN_SETUI_LAB_MODE+1,PN_SETUI_LAB_MODE+2,PN_SETUI_LAB_PAGES,PN_SETUI_LAB_SWAP,PN_SETUI_LAB_RUN,PN_SETUI_LAB_REF,PN_SETUI_LAB_GROUP};
    assert(pn_settings_ui_showing_lab(&ui));
    for(int o=0;o<PN_ORIENT_COUNT;o++){
        pn_ui_set_orientation((pn_orientation_t)o);
        scan_settings_hitboxes(&ui,lab_commands,sizeof lab_commands/sizeof *lab_commands);
        assert(pn_settings_ui_hit(&ui,40,pn_ui_height()-98)<0);
        assert(pn_settings_ui_hit(&ui,40,pn_ui_height()-99)==PN_SETUI_LAB_GROUP);
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(PN_LAB_GROUP_COUNT==10 && PN_LAB_FOLLOW_GC==2 && PN_LAB_FOLLOW_48==3);
    assert(pn_lab_profile_valid(pn_lab_profile(PN_LAB_GROUP_COUNT-1,3,PN_LAB_REFERENCE)));
    assert(!pn_lab_profile_valid(pn_lab_profile(PN_LAB_GROUP_COUNT,0,PN_LAB_BLANK)));
    for(int group=1;group<=PN_LAB_GROUP_COUNT;group++){
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_GROUP,present,NULL));
        lab_count=0;
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
        bool writing=group==PN_LAB_WRITE37 || group==PN_LAB_WRITE48 || group==PN_LAB_FOLLOW_48;
        if(writing)assert(lab_profiles[0]==pn_lab_profile(group,0,PN_LAB_BLANK));
        assert(lab_count==2u+writing);
        assert(lab_profiles[writing]==pn_lab_profile(group%PN_LAB_GROUP_COUNT,0,PN_LAB_SEED));
        assert(lab_profiles[writing+1]==pn_lab_profile(group%PN_LAB_GROUP_COUNT,0,PN_LAB_FIRST));
        if(group==PN_LAB_FOLLOW_GC || group==PN_LAB_FOLLOW_48){
            assert(pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
            assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
            assert(lab_count==3u+writing && lab_profiles[writing+2]==pn_lab_profile(group,0,PN_LAB_NEXT));
            assert(pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
            assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL));
            assert(lab_count==4u+writing && lab_profiles[writing+3]==pn_lab_profile(group,0,PN_LAB_REFERENCE));
        }
    }
    for(int i=0;i<3;i++){
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_MODE+i,present,NULL));
        lab_count=0;
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
        assert(lab_count==2 && lab_profiles[0]==pn_lab_profile(0,i,PN_LAB_SEED) && lab_profiles[1]==pn_lab_profile(0,i,PN_LAB_FIRST));
        assert(pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
        if(i!=1){
            assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
            assert(lab_count==3 && lab_profiles[2]==pn_lab_profile(0,i,PN_LAB_NEXT));
        }
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL));
        assert(lab_profiles[lab_count-1]==pn_lab_profile(0,i,PN_LAB_REFERENCE));
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_SWAP,present,NULL));
    }
    lab_count=0;
    assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,&ui)==PN_IO && lab_count==3 && lab_profiles[2]==PN_REFRESH_GC16);
    // 底图与同图参考失败都必须废弃本轮 / A failed seed or reference aborts the round
    lab_count=0;lab_fail=PN_LAB_SEED;
    assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL)==PN_IO && lab_count==2);
    assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL)==PN_EMPTY);
    lab_fail=PN_LAB_REFERENCE;
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
    assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL)==PN_IO);
    assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL)==PN_EMPTY);
    lab_fail=-1;
    // 只整刷一次底图，暂停和继续都不增加扫描。/ One seed only, with no scans for pausing or resuming.
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_PAGES,present,NULL));
    lab_count=0;
    for(int page=1;page<=20;page++){
        if(page==1 || page==6 || page==11)assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
        pn_cancel_scope_t idle;
        pn_cancel_enter(&idle,lab_cancel_idle,NULL);
        assert(!pn_settings_ui_tick(&ui,lab_present,NULL));
        assert(pn_cancel_checkpoint()==PN_CANCELLED);
        pn_cancel_leave(&idle);
        assert(lab_count==(unsigned)page+1 && lab_profiles[0]==pn_lab_profile(0,3,PN_LAB_SEED) && lab_profiles[page]==pn_lab_profile(0,3,page==1?PN_LAB_FIRST:PN_LAB_NEXT));
        if(page==5 || page==10 || page==20)assert(pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
    }
    lab_count=0;
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
    assert(pn_settings_ui_tick(&ui,lab_present,&ui)==PN_IO);
    assert(lab_count==3 && lab_profiles[2]==PN_REFRESH_GC16 && pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,present,NULL));
    assert(!pn_settings_ui_present(&ui,present,NULL));
    assert(pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,present,NULL));
    assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,present,NULL));
    assert(pn_settings_ui_tick(&ui,lab_present,NULL)==PN_EMPTY);
    assert(!pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL));
    assert(pn_settings_ui_hit(&ui,100,170)!=PN_SETUI_FULL_REFRESH && pn_settings_ui_hit(&ui,420,600)<0);
    assert(!ui.gestures.root_ripple && pn_settings_ui_hit(&ui,500,780)==PN_SETUI_ROOT_EFFECT+1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_ROOT_EFFECT+1,present,NULL)==PN_OK && ui.gestures.root_ripple);

    assert(pn_settings_ui_hit(&ui,100,256)==PN_SETUI_LEVEL+1 && pn_settings_ui_hit(&ui,340,256)==PN_SETUI_LEVEL && pn_settings_ui_hit(&ui,560,256)==PN_SETUI_LEVEL+2 && pn_settings_ui_hit(&ui,550,170)==PN_SETUI_FULL_REFRESH);
    assert(pn_settings_ui_event(&ui,PN_SETUI_LEVEL+1,present,NULL)==PN_OK && (ui.flags&PN_INPUT_REFRESH_MASK)==0x10 && pn_settings_refresh_pages(ui.flags)==6);
    assert(pn_settings_ui_event(&ui,PN_SETUI_FULL_REFRESH,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_LEVEL,present,NULL)==PN_OK && pn_settings_refresh_pages(ui.flags)==14);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN+2,present,NULL)==PN_EMPTY && !(ui.flags&PN_INPUT_TURN_MASK));
    // 五种翻页、当页补白开关与三档次翻补白独立保存并按模式联动禁用。
    // Five turn modes, same-page push toggle, and three next-turn push ratios persist independently and dim/disable per mode.
    assert(pn_settings_ui_hit(&ui,80,384)==PN_SETUI_TURN && pn_settings_ui_hit(&ui,215,384)==PN_SETUI_TURN_CRISP && pn_settings_ui_hit(&ui,340,384)==PN_SETUI_TURN+1 && pn_settings_ui_hit(&ui,465,384)==PN_SETUI_TURN_FAST);
    assert(pn_settings_ui_hit(&ui,590,384)==PN_SETUI_SCAN);
    assert(pn_settings_ui_hit(&ui,180,502)==PN_SETUI_SAME_PAGE_PUSH && pn_settings_ui_hit(&ui,500,502)==PN_SETUI_SAME_PAGE_PUSH+1);
    assert(!pn_settings_scan_enabled() && pn_settings_white_push()==0 && !pn_settings_same_page_push());
    // 旧诊断配置只迁移模式，保留自适应补白与当页补白位；非法位值回退默认。
    // Migrate retired mode 2 while preserving push ratio and bit 4; reject out-of-range DREF bytes.
    {
        pn_media_lease_t dl;pn_journal_files_t df;pn_journal_io_t dio;
        char da[128],db[128];
        snprintf(da,sizeof da,"%s/drefresh.a",root);snprintf(db,sizeof db,"%s/drefresh.b",root);
        assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&dl)==PN_OK);
        assert(pn_journal_files_init(&df,&media,&dl,da,db,&dio)==PN_OK);
        const uint8_t bad_diag[]={'D','R','E','F',1,32};
        assert(pn_journal_save(&dio,bad_diag,sizeof bad_diag)==PN_OK);
        (void)pn_media_release(&media,&dl);
        assert(pn_settings_load_flags(&media,root,&flags)==PN_OK);
        assert(!pn_settings_scan_enabled() && pn_settings_white_push()==0 && !pn_settings_same_page_push());
        assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&dl)==PN_OK);
        assert(pn_journal_files_init(&df,&media,&dl,da,db,&dio)==PN_OK);
        const uint8_t old_diag[]={'D','R','E','F',1,10};
        assert(pn_journal_save(&dio,old_diag,sizeof old_diag)==PN_OK);
        (void)pn_media_release(&media,&dl);
        assert(pn_settings_load_flags(&media,root,&flags)==PN_OK);
        assert(pn_settings_scan_enabled()==1 && pn_settings_white_push()==2 && !pn_settings_same_page_push());
        assert(pn_settings_ui_event(&ui,1311,present,NULL)==PN_EMPTY);
    }
    for(int i=0;i<3;i++){
        assert(pn_settings_ui_hit(&ui,120+i*210,658)==PN_SETUI_PUSH+i);
        assert(pn_settings_ui_event(&ui,PN_SETUI_PUSH+i,present,NULL)==PN_OK);
        assert(pn_settings_ui_event(&ui,PN_SETUI_SCAN,present,NULL)==PN_OK);
        assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==ui.flags);
        assert(pn_settings_scan_enabled()==1u && pn_settings_white_push()==(unsigned)i && !pn_settings_same_page_push());
    }
    // 开启当页补白：DREF bit 4 持久化，white_push 掩码不越界，次翻补白比例置灰且拒点。
    // Enabling same-page push persists DREF bit 4, keeps white_push masked, and disables next-turn push ratio.
    assert(pn_settings_ui_event(&ui,PN_SETUI_SAME_PAGE_PUSH+1,present,NULL)==PN_OK);
    assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && pn_settings_scan_enabled()==1u && pn_settings_white_push()==2u && pn_settings_same_page_push());
    assert(pn_settings_ui_hit(&ui,120,658)==-1 && pn_settings_ui_event(&ui,PN_SETUI_PUSH+1,present,NULL)==PN_EMPTY);
    // 切离扫描到直接，保留当页补白与比例；切到高清/极速时当页补白与次翻比例均禁用，回切水波纹后恢复。
    // Leaving scan preserves bit 4 and ratio; crisp/fast disable both controls; returning to ripple restores them.
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN,present,NULL)==PN_OK && !pn_settings_scan_enabled() && pn_settings_same_page_push() && pn_settings_white_push()==2u);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN_CRISP,present,NULL)==PN_OK && ((ui.flags&PN_INPUT_TURN_MASK)>>6)==1u && pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==ui.flags);
    assert(pn_settings_ui_hit(&ui,500,502)==-1 && pn_settings_ui_hit(&ui,120,658)==-1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SAME_PAGE_PUSH,present,NULL)==PN_EMPTY && pn_settings_ui_event(&ui,PN_SETUI_PUSH,present,NULL)==PN_EMPTY && pn_settings_same_page_push());
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN_FAST,present,NULL)==PN_OK && ((ui.flags&PN_INPUT_TURN_MASK)>>6)==2u && pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==ui.flags);
    assert(pn_settings_ui_hit(&ui,500,502)==-1 && pn_settings_ui_hit(&ui,120,658)==-1 && pn_settings_ui_event(&ui,PN_SETUI_SAME_PAGE_PUSH,present,NULL)==PN_EMPTY);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN+1,present,NULL)==PN_OK && (ui.flags&PN_INPUT_TURN_MASK)==PN_INPUT_TURN_MASK && pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==ui.flags);
    assert(pn_settings_same_page_push() && pn_settings_ui_hit(&ui,180,502)==PN_SETUI_SAME_PAGE_PUSH && pn_settings_ui_hit(&ui,120,658)==-1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SAME_PAGE_PUSH,present,NULL)==PN_OK && !pn_settings_same_page_push());
    assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && !pn_settings_same_page_push() && pn_settings_white_push()==2u);
    assert(pn_settings_ui_hit(&ui,120,658)==PN_SETUI_PUSH && pn_settings_ui_event(&ui,PN_SETUI_PUSH,present,NULL)==PN_OK && pn_settings_white_push()==0u);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN+1,present,NULL)==PN_EMPTY && pn_settings_ui_event(&ui,PN_SETUI_TURN,present,NULL)==PN_OK && !(ui.flags&PN_INPUT_TURN_MASK));
    assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==ui.flags);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TURN,present,NULL)==PN_EMPTY && !(ui.flags&PN_INPUT_TURN_MASK));
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && ui.active && pn_settings_ui_screen(&ui)==0);

    /* 锁屏与唤醒（Tab 0：自动锁屏 5 档 + 双击/长按中键唤醒开关；Tab 1 触发 PN_SETUI_WALLPAPER）。
     * Lock & Wake (Tab 0: 5-preset auto-lock + double-tap/middle-hold wake toggles; Tab 1 emits PN_SETUI_WALLPAPER). */
    assert(pn_settings_ui_event(&ui,PN_SETUI_LOCK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==5 && pn_settings_ui_tab(&ui)==0);
    {
        static const int lock_cmds[]={
            PN_SETUI_BACK,PN_SETUI_LOCK_TAB,PN_SETUI_WALLPAPER,
            PN_SETUI_AUTO_LOCK,PN_SETUI_AUTO_LOCK+1,PN_SETUI_AUTO_LOCK+2,PN_SETUI_AUTO_LOCK+3,PN_SETUI_AUTO_LOCK+4,
            PN_SETUI_DOUBLE_TAP_WAKE,PN_SETUI_MIDDLE_HOLD_WAKE
        };
        scan_settings_hitboxes(&ui,lock_cmds,sizeof lock_cmds/sizeof lock_cmds[0]);
    }
    assert(ui.auto_lock_minutes==PN_AUTO_LOCK_DEFAULT_MIN);
    assert(pn_settings_auto_lock_ms(0u)==0u && pn_settings_auto_lock_ms(1u)==60000u && pn_settings_auto_lock_ms(5u)==300000u && pn_settings_auto_lock_ms(30u)==1800000u && pn_settings_auto_lock_ms(999u)==300000u);
    assert(pn_settings_ui_hit(&ui,85,308)==PN_SETUI_AUTO_LOCK && pn_settings_ui_hit(&ui,210,308)==PN_SETUI_AUTO_LOCK+1 && pn_settings_ui_hit(&ui,340,308)==PN_SETUI_AUTO_LOCK+2 && pn_settings_ui_hit(&ui,468,308)==PN_SETUI_AUTO_LOCK+3 && pn_settings_ui_hit(&ui,595,308)==PN_SETUI_AUTO_LOCK+4);
    assert(!ui.gestures.double_tap_wake && pn_settings_ui_hit(&ui,200,472)==PN_SETUI_DOUBLE_TAP_WAKE);
    assert(pn_settings_ui_event(&ui,PN_SETUI_DOUBLE_TAP_WAKE,present,NULL)==PN_OK && ui.gestures.double_tap_wake);
    assert(!ui.gestures.middle_hold_wake && pn_settings_ui_hit(&ui,200,572)==PN_SETUI_MIDDLE_HOLD_WAKE);
    assert(pn_settings_ui_event(&ui,PN_SETUI_MIDDLE_HOLD_WAKE,present,NULL)==PN_OK && ui.gestures.middle_hold_wake && ui.gestures.double_tap_wake);
    assert(pn_settings_ui_hit(&ui,496,162)==PN_SETUI_WALLPAPER && pn_settings_ui_event(&ui,PN_SETUI_WALLPAPER,present,NULL)==PN_OK && ui.request==PN_SETUI_WALLPAPER);ui.request=0;
    {uint16_t al=99u;assert(pn_settings_load_auto_lock(&media,root,&al)==PN_OK && al==5u);
     assert(pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+0,present,NULL)==PN_OK && ui.auto_lock_minutes==1u && pn_settings_load_auto_lock(&media,root,&al)==PN_OK && al==1u);
     assert(pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+4,present,NULL)==PN_OK && ui.auto_lock_minutes==0u && pn_settings_load_auto_lock(&media,root,&al)==PN_OK && al==0u);
     assert(pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+3,present,NULL)==PN_OK && ui.auto_lock_minutes==30u && pn_settings_load_auto_lock(&media,root,&al)==PN_OK && al==30u);
     pn_media_lease_t al_busy;assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&al_busy)==PN_OK);
     assert(pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+2,present,NULL)==PN_BUSY && ui.auto_lock_minutes==30u);
     assert(pn_media_release(&media,&al_busy)==PN_OK);
     assert(pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+2,present,NULL)==PN_OK && ui.auto_lock_minutes==10u && pn_settings_load_auto_lock(&media,root,&al)==PN_OK && al==10u);
     // 验证底层 A/B 记录边界校验（超范围、未来版本与不覆盖未知记录）。/ Verify A/B record validation (bounds, future versions, no overwrite).
     pn_media_lease_t al_l;pn_journal_files_t al_f;pn_journal_io_t al_io;
     assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&al_l)==PN_OK && pn_auto_lock_prefs_files(&al_f,&media,&al_l,root,&al_io)==PN_OK);
     assert(pn_auto_lock_prefs_save(&al_io,PN_AUTO_LOCK_MAX_MIN+1u)==PN_INVALID);
     uint8_t bad_ver[8]={'P','N','A','L',2,0,15,0};assert(pn_journal_save(&al_io,bad_ver,8)==PN_OK && pn_auto_lock_prefs_load(&al_io,&al)==PN_UNSUPPORTED && al==10u && pn_auto_lock_prefs_save(&al_io,5u)==PN_UNSUPPORTED);
     uint8_t bad_val[8]={'P','N','A','L',1,0,250,0};assert(pn_journal_save(&al_io,bad_val,8)==PN_OK && pn_auto_lock_prefs_load(&al_io,&al)==PN_CORRUPT && al==10u);
     uint8_t restore[8]={'P','N','A','L',1,0,10,0};assert(pn_journal_save(&al_io,restore,8)==PN_OK && pn_auto_lock_prefs_load(&al_io,&al)==PN_OK && al==10u);
     assert(pn_media_release(&media,&al_l)==PN_OK);
    }
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);

    /* 时间、更新与关于（2 页签：Tab 0 时间与更新同屏两卡，Tab 1 设备与存储）。
     * Time, Update & About (2 tabs: Tab 0 Time & Update cards, Tab 1 Device & Storage). */
    {pn_settings_about_t about={0};strcpy(about.version,"0.0.57");strcpy(about.storage,"共 29.7 GB · 可用 12.1 GB");pn_settings_ui_set_about(&ui,&about);
     pn_settings_time_t clock={0};strcpy(clock.datetime,"unchanged");assert(pn_settings_time_format(&clock,123)==PN_INVALID && !strcmp(clock.datetime,"unchanged"));
     assert(pn_settings_time_format(&clock,1709222400u)==PN_OK && !strcmp(clock.datetime,"2024-03-01 00:00"));
     assert(pn_settings_time_format(&clock,4102444799u)==PN_OK && !strcmp(clock.datetime,"2100-01-01 07:59"));
     assert(pn_settings_ui_event(&ui,PN_SETUI_ABOUT,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==3 && pn_settings_ui_tab(&ui)==0);
     pn_settings_ui_set_time(&ui,&clock);assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
     assert(pn_settings_ui_hit(&ui,300,445)==-1 && pn_settings_ui_event(&ui,PN_SETUI_TIME_SYNC,present,NULL)==PN_EMPTY);
     clock.available=true;pn_settings_ui_set_time(&ui,&clock);
     pn_settings_update_t upd={.available=true};pn_settings_ui_set_update(&ui,&upd);
     assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
     {
         static const int about0_cmds[]={PN_SETUI_BACK,PN_SETUI_ABOUT_TAB,PN_SETUI_ABOUT_TAB+1,PN_SETUI_TIME_SYNC,PN_SETUI_UPDATE_CHECK};
         scan_settings_hitboxes(&ui,about0_cmds,sizeof about0_cmds/sizeof about0_cmds[0]);
     }
     assert(pn_settings_ui_hit(&ui,300,445)==PN_SETUI_TIME_SYNC);
     ui.presented=false;assert(pn_settings_ui_event(&ui,PN_SETUI_TIME_SYNC,present,NULL)==PN_BUSY);ui.presented=true;
     assert(pn_settings_ui_event(&ui,PN_SETUI_TIME_SYNC,present,NULL)==PN_OK && ui.request==PN_SETUI_TIME_SYNC);ui.request=0;
     clock.running=true;pn_settings_ui_set_time(&ui,&clock);assert(pn_settings_ui_hit(&ui,300,445)==PN_SETUI_TIME_CANCEL && pn_settings_ui_event(&ui,PN_SETUI_TIME_SYNC,present,NULL)==PN_EMPTY);
     assert(pn_settings_ui_event(&ui,PN_SETUI_TIME_CANCEL,present,NULL)==PN_OK && ui.request==PN_SETUI_TIME_CANCEL);ui.request=0;
     clock.running=false;pn_settings_ui_set_time(&ui,&clock);
     // OTA 激活期间扫描热区：Tab 1 与校时按钮禁用，取消更新可见。/ OTA-locked hit scan: Tab 1 & time sync disabled, cancel update active.
     upd.running=true;pn_settings_ui_set_update(&ui,&upd);assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
     {
         static const int about0_busy[]={PN_SETUI_BACK,PN_SETUI_ABOUT_TAB,PN_SETUI_UPDATE_CANCEL};
         scan_settings_hitboxes(&ui,about0_busy,sizeof about0_busy/sizeof about0_busy[0]);
     }
     upd.running=false;pn_settings_ui_set_update(&ui,&upd);assert(pn_settings_ui_present(&ui,present,NULL)==PN_OK);
     // Tab 1 设备与存储热区扫描。/ Tab 1 Device & Storage hit scan.
     assert(pn_settings_ui_event(&ui,PN_SETUI_ABOUT_TAB+1,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==1);
     {
         static const int about1_cmds[]={PN_SETUI_BACK,PN_SETUI_ABOUT_TAB,PN_SETUI_ABOUT_TAB+1};
         scan_settings_hitboxes(&ui,about1_cmds,sizeof about1_cmds/sizeof about1_cmds[0]);
     }
     assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);}

    /* 翻页与按键（V2 4 页签直达：屏下三键 / 屏幕手势 / 触控区域 / 摘录自翻，并验证全部 4 个页签的热区与体感置灰态）。
     * Page Turn & Keys (V2 4 direct tabs: Bottom 3-Key / Gestures / Tap Zones / Highlight & Auto-Turn, full hit-box scan & dimmed shake bar). */
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==1 && pn_settings_ui_tab(&ui)==0);
    {
        static const int ktab0[]={
            PN_SETUI_BACK,PN_SETUI_KEYS_TAB,PN_SETUI_KEYS_TAB+1,PN_SETUI_KEYS_TAB+2,PN_SETUI_KEYS_TAB+3,
            PN_SETUI_KEY_MAP,PN_SETUI_KEY_MAP+1,PN_SETUI_KEY_MAP+2,PN_SETUI_KEY_MAP+3,
            PN_SETUI_KEY2_SHORT,PN_SETUI_KEY2_SHORT+1,PN_SETUI_KEY2_SHORT+2,PN_SETUI_KEY2_SHORT+3,PN_SETUI_KEY2_SHORT+4,
            PN_SETUI_KEY2_LONG,PN_SETUI_KEY2_LONG+1,PN_SETUI_KEY2_LONG+2,PN_SETUI_KEY2_LONG+3,PN_SETUI_KEY2_LONG+4
        };
        scan_settings_hitboxes(&ui,ktab0,sizeof ktab0/sizeof ktab0[0]);
    }
    assert(pn_settings_ui_hit(&ui,80,20)==-1 && pn_settings_ui_hit(&ui,80,90)==PN_SETUI_BACK);
    assert(pn_settings_ui_hit(&ui,188,165)==PN_SETUI_KEYS_TAB && pn_settings_ui_hit(&ui,189,165)==PN_SETUI_KEYS_TAB+1);
    assert(pn_settings_ui_hit(&ui,100,376)==-1 && pn_settings_ui_hit(&ui,100,454)==PN_SETUI_KEY2_SHORT);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS_TAB+1,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==1);
    {
        static const int ktab1[]={
            PN_SETUI_BACK,PN_SETUI_KEYS_TAB,PN_SETUI_KEYS_TAB+1,PN_SETUI_KEYS_TAB+2,PN_SETUI_KEYS_TAB+3,
            PN_SETUI_SWIPE_TURN,PN_SETUI_SWIPE_TURN+1,PN_SETUI_SWIPE_TURN+2,
            PN_SETUI_GSLOT+0,PN_SETUI_GSLOT+1,PN_SETUI_GSLOT+2,PN_SETUI_GSLOT+3,PN_SETUI_GSLOT+4,
            PN_SETUI_GSLOT+5,PN_SETUI_GSLOT+6,PN_SETUI_GSLOT+7,PN_SETUI_GSLOT+8
        };
        scan_settings_hitboxes(&ui,ktab1,sizeof ktab1/sizeof ktab1[0]);
        pn_gesture_prefs_t before=ui.gestures;
        assert(pn_settings_ui_hit(&ui,342,294)==PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_TB);
        assert(pn_settings_ui_event(&ui,PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_TB,present,NULL)==PN_OK);
        assert(pn_settings_ui_hit(&ui,342,562)==-1 && pn_settings_ui_hit(&ui,342,712)==-1);
        assert(pn_settings_ui_event(&ui,PN_SETUI_GSLOT+PN_GSLOT_SWIPE_UP,present,NULL)==PN_EMPTY);
        assert(pn_settings_ui_hit(&ui,216,846)==PN_SETUI_GSLOT+PN_GSLOT_LEFT_EDGE_VERT);
        assert(pn_settings_ui_hit(&ui,468,846)==PN_SETUI_GSLOT+PN_GSLOT_RIGHT_EDGE_VERT);
        assert(pn_settings_ui_event(&ui,PN_SETUI_SWIPE_TURN+before.swipe_turn,present,NULL)==PN_OK);
        assert(!memcmp(ui.gestures.slots,before.slots,sizeof before.slots));
        assert(pn_settings_ui_hit(&ui,342,562)==PN_SETUI_GSLOT+PN_GSLOT_SWIPE_UP);
        assert(pn_settings_ui_hit(&ui,342,712)==PN_SETUI_GSLOT+PN_GSLOT_SWIPE_DOWN);
    }
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS_TAB+2,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==2);
    {
        static const int ktab2[]={
            PN_SETUI_BACK,PN_SETUI_KEYS_TAB,PN_SETUI_KEYS_TAB+1,PN_SETUI_KEYS_TAB+2,PN_SETUI_KEYS_TAB+3,
            PN_SETUI_TAP_ZONE_PICK+0,PN_SETUI_TAP_ZONE_PICK+1,PN_SETUI_TAP_ZONE_PICK+2,
            PN_SETUI_TAP_ZONE_PICK+3,PN_SETUI_TAP_ZONE_PICK+4,PN_SETUI_TAP_ZONE_PICK+5,PN_SETUI_TAP_ZONE_PICK+6
        };
        scan_settings_hitboxes(&ui,ktab2,sizeof ktab2/sizeof ktab2[0]);
    }
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS_TAB+3,present,NULL)==PN_OK && pn_settings_ui_tab(&ui)==3);
    {
        static const int ktab3[]={
            PN_SETUI_BACK,PN_SETUI_KEYS_TAB,PN_SETUI_KEYS_TAB+1,PN_SETUI_KEYS_TAB+2,PN_SETUI_KEYS_TAB+3,
            PN_SETUI_LP_MODE+0,PN_SETUI_LP_MODE+1,PN_SETUI_LP_MODE+2,PN_SETUI_LP_MODE+3,
            PN_SETUI_AUTO_TURN_DEC,PN_SETUI_AUTO_TURN_INC,
            PN_SETUI_SHAKE_TOGGLE,
        };
        scan_settings_hitboxes(&ui,ktab3,sizeof ktab3/sizeof ktab3[0]);
    }
    assert(!ui.gestures.shake_turn && ui.gestures.shake_sensitivity==PN_SHAKE_SENS_MED);
    uint8_t saved_interval=ui.gestures.auto_turn_sec;
    ui.gestures.auto_turn_sec=PN_AUTO_TURN_MIN_SEC;
    assert(pn_settings_ui_hit(&ui,90,450)==-1 && pn_settings_ui_hit(&ui,590,450)==PN_SETUI_AUTO_TURN_INC);
    ui.gestures.auto_turn_sec=PN_AUTO_TURN_MAX_SEC;
    assert(pn_settings_ui_hit(&ui,90,450)==PN_SETUI_AUTO_TURN_DEC && pn_settings_ui_hit(&ui,590,450)==-1);
    ui.gestures.auto_turn_sec=saved_interval;
    unsigned dimmed_sens_ink=last_sens_ink;
    assert(pn_settings_ui_hit(&ui,200,604)==PN_SETUI_SHAKE_TOGGLE && pn_settings_ui_hit(&ui,100,752)==-1 && pn_settings_ui_event(&ui,PN_SETUI_SHAKE_SENS,present,NULL)==PN_EMPTY);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SHAKE_TOGGLE,present,NULL)==PN_OK && ui.gestures.shake_turn==1u);
    assert(pn_settings_ui_hit(&ui,100,752)==PN_SETUI_SHAKE_SENS && pn_settings_ui_hit(&ui,270,752)==PN_SETUI_SHAKE_SENS+1 && pn_settings_ui_hit(&ui,420,752)==PN_SETUI_SHAKE_SENS+2);
    assert(last_sens_ink>dimmed_sens_ink+200u); // 开启体感翻页后灵敏度胶囊恢复墨黑高亮。/ Enabling shake-turn restores solid ink capsule on sensitivity bar.
    assert(pn_settings_ui_event(&ui,PN_SETUI_SHAKE_SENS+PN_SHAKE_SENS_HIGH,present,NULL)==PN_OK && ui.gestures.shake_sensitivity==PN_SHAKE_SENS_HIGH);
    {pn_gesture_prefs_t gr={0};assert(pn_settings_load_gestures(&media,root,&gr)==PN_OK && gr.double_tap_wake && gr.shake_turn==1u && gr.shake_sensitivity==PN_SHAKE_SENS_HIGH);}
    assert(pn_settings_ui_hit(&ui,579,752)==PN_SETUI_SHAKE_SENS+PN_SHAKE_SENS_VERY_HIGH);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SHAKE_SENS+PN_SHAKE_SENS_VERY_HIGH,present,NULL)==PN_OK);
    {pn_gesture_prefs_t saved={0};assert(pn_settings_load_gestures(&media,root,&saved)==PN_OK && saved.shake_sensitivity==PN_SHAKE_SENS_VERY_HIGH && saved.root_ripple);}
    // 禁止把点按/滑动/三键全部关闭（至少保留一种翻页方式）。/ Refuse disabling tap + swipe + keys all at once.
    assert(pn_settings_ui_event(&ui,PN_SETUI_TAP_ZONES,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_TAP_ZONE_PICK+PN_TAP_ZONE_OFF,present,NULL)==PN_OK && ui.gestures.tap_zone==PN_TAP_ZONE_OFF);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GESTURES,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_OFF,present,NULL)==PN_OK && ui.gestures.swipe_turn==PN_SWIPE_TURN_OFF);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEY_HIGHLIGHT,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEY_MAP+PN_KEY_MAP_OFF,present,NULL)==PN_LIMIT && ui.gestures.key_map!=PN_KEY_MAP_OFF);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TAP_ZONES,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_TAP_ZONE_PICK+PN_TAP_ZONE_LR,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_GESTURES,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_SWIPE_TURN+PN_SWIPE_TURN_LR,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_KEYS_TAB+3,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_SHAKE_TOGGLE,present,NULL)==PN_OK && ui.gestures.shake_turn==0u);
    assert(!ui.vertical_turn && pn_settings_ui_event(&ui,PN_SETUI_VERTICAL_TURN,present,NULL)==PN_OK && ui.vertical_turn);
    {bool v=false;assert(pn_settings_load_vertical_turn(&media,root,&v)==PN_OK && v);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_TOGGLE,present,NULL)==PN_OK && ui.flags==PN_INPUT_LEFT_HAND && pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==PN_INPUT_LEFT_HAND);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TOGGLE+1,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_TOGGLE+2,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_TOGGLE+3,present,NULL)==PN_LIMIT && !(ui.flags&PN_INPUT_NO_KEYS));
    pn_media_lease_t writer;assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&writer)==PN_OK);uint8_t before=ui.flags;
    assert(pn_settings_ui_event(&ui,PN_SETUI_TOGGLE+2,present,NULL)==PN_BUSY && ui.flags==before);
    assert(pn_settings_ui_event(&ui,PN_SETUI_VERTICAL_TURN,present,NULL)==PN_BUSY && ui.vertical_turn);
    assert(pn_media_release(&media,&writer)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_VERTICAL_TURN,present,NULL)==PN_OK && !ui.vertical_turn);
    {bool v=true;assert(pn_settings_load_vertical_turn(&media,root,&v)==PN_OK && !v);}
    assert(pn_settings_ui_event(&ui,PN_SETUI_VERTICAL_TURN,present,NULL)==PN_OK && ui.vertical_turn);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && ui.active && pn_settings_ui_screen(&ui)==0);
    assert(pn_settings_ui_event(&ui,PN_SETUI_FONTS,present,NULL)==PN_OK && ui.request==PN_SETUI_FONTS && ui.active);ui.request=0;
    /* 设置页不再有局域网传书行：保存网络后仍只有“时间、更新与关于”，传书只从底栏进入。/ No LAN transfer row: even with a saved network only "Time, Update & About" remains; transfer starts from the bottom bar. */
    assert(pn_settings_ui_hit(&ui,100,958)==PN_SETUI_ABOUT && pn_settings_ui_event(&ui,PN_SETUI_LAN,present,NULL)==PN_EMPTY && !ui.request);
    // SSID行已移出设置首页，更新后台快照不能再提交相同画面。
    // The SSID row moved out of Settings; updating its compatibility snapshot must not submit an identical frame.
    unsigned shown=presents;assert(pn_settings_ui_set_lan(&ui,"家里的WiFi",present,NULL)==PN_OK && presents==shown && ui.presented && pn_settings_ui_hit(&ui,100,870)==PN_SETUI_WIFI && pn_settings_ui_hit(&ui,100,958)==PN_SETUI_ABOUT && pn_settings_ui_hit(&ui,100,1040)==-1);
    assert(pn_settings_ui_event(&ui,PN_SETUI_LAN,present,NULL)==PN_EMPTY && !ui.request);
    /* 外观独立保存（V2「字体与界面」Tab 1）：密度、五种预览、占用失败与重开；不改翻页标志。/ Appearance saves separately (V2 Fonts & UI Tab 1): density, five previews, busy failure and reopen without changing page-turn flags. */
    assert(ui.shelf.columns==3 && ui.shelf.style==PN_SHELF_DEFAULT);
    assert(pn_settings_ui_event(&ui,PN_SETUI_APPEARANCE,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==4);
    {
        assert(pn_settings_ui_event(&ui,PN_SETUI_FONTS_TAB,present,NULL)==PN_OK);
        static const int app_cmds[]={
            PN_SETUI_BACK,PN_SETUI_FONTS,PN_SETUI_FONTS_TAB,PN_SETUI_SHELF_TAB,
            PN_SETUI_SYSTEM_SIZE,PN_SETUI_SYSTEM_SIZE+1,PN_SETUI_SYSTEM_SIZE+2,
            PN_SETUI_SYSTEM_DEPTH,PN_SETUI_SYSTEM_DEPTH+1,PN_SETUI_SYSTEM_DEPTH+2,
            PN_SETUI_THEME,PN_SETUI_THEME+1,PN_SETUI_THEME+2,PN_SETUI_THEME+3,
            PN_SETUI_HOME_MOTTO,PN_SETUI_HOME_BANNER,PN_SETUI_QUICK_OPEN,
            PN_SETUI_HOME_RECENT_STYLE,PN_SETUI_HOME_RECENT_STYLE+1,PN_SETUI_HOME_RECENT_STYLE+2,PN_SETUI_HOME_RECENT_STYLE+3,
            PN_SETUI_HOME_RHYTHM,PN_SETUI_HOME_RHYTHM+1
        };
        scan_settings_hitboxes(&ui,app_cmds,sizeof app_cmds/sizeof app_cmds[0]);
    }
    assert(pn_settings_ui_hit(&ui,186,169)==PN_SETUI_FONTS && pn_settings_ui_hit(&ui,496,169)==PN_SETUI_SHELF_TAB);
    assert(pn_w_theme()==PN_THEME_DEFAULT);
    for(int t=1;t<=PN_THEME_COUNT;t++){
        int which=t%PN_THEME_COUNT;
        int cmd=pn_settings_ui_hit(&ui,108+which*155,1108);
        assert(cmd==PN_SETUI_THEME+which && pn_settings_ui_event(&ui,cmd,present,NULL)==PN_OK);
        assert((int)pn_w_theme()==which);
        pn_w_set_theme(PN_THEME_DEFAULT);
        assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && (int)pn_w_theme()==which);
    }
    assert(pn_settings_ui_hit(&ui,590,324)==PN_SETUI_SYSTEM_SIZE+2);
    assert(pn_settings_ui_hit(&ui,590,422)==PN_SETUI_SYSTEM_DEPTH+2);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SYSTEM_DEPTH+2,present,NULL)==PN_OK);
    pn_home_prefs_t appearance;
    assert(pn_home_prefs_load_dir(&media,root,&appearance)==PN_OK && appearance.ui_depth==2 && appearance.ui_size==0);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SYSTEM_DEPTH+1,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SHELF_TAB,present,NULL)==PN_OK);
    const int shelf_cmds[]={PN_SETUI_BACK,PN_SETUI_FONTS,PN_SETUI_FONTS_TAB,PN_SETUI_SHELF_TAB,PN_SETUI_QUICK_OPEN,
        PN_SETUI_COLUMNS,PN_SETUI_COLUMNS+1,PN_SETUI_STYLE,PN_SETUI_STYLE+1,PN_SETUI_STYLE+2,PN_SETUI_STYLE+3,PN_SETUI_STYLE_PAPER};
    scan_settings_hitboxes(&ui,shelf_cmds,sizeof shelf_cmds/sizeof *shelf_cmds);
    assert(pn_settings_ui_hit(&ui,310,320)==PN_SETUI_COLUMNS && pn_settings_ui_hit(&ui,550,320)==PN_SETUI_COLUMNS+1);
    assert(pn_settings_ui_hit(&ui,100,470)==PN_SETUI_STYLE && pn_settings_ui_hit(&ui,330,470)==PN_SETUI_STYLE+1 && pn_settings_ui_hit(&ui,550,470)==PN_SETUI_STYLE+2 && pn_settings_ui_hit(&ui,100,640)==PN_SETUI_STYLE+3 && pn_settings_ui_hit(&ui,550,640)==PN_SETUI_STYLE_PAPER);
    assert(pn_settings_ui_hit(&ui,340,646)==-1 && pn_settings_ui_event(&ui,PN_SETUI_COLUMNS+1,present,NULL)==PN_OK && ui.shelf.columns==4);
    for(int i=0;i<PN_SHELF_STYLE_COUNT;i++)assert(pn_settings_ui_event(&ui,i==PN_SHELF_PAPER?PN_SETUI_STYLE_PAPER:PN_SETUI_STYLE+i,present,NULL)==PN_OK && ui.shelf.style==i);
    assert(pn_settings_ui_event(&ui,PN_SETUI_STYLE+PN_SHELF_SPINES,present,NULL)==PN_OK);
    // 封面独立于书名，持久化后由恢复默认重新开启。/ Cover visibility survives reload independently of titles and resets to on.
    for(unsigned bits=0;bits<16;bits++)assert(pn_spine_flags(pn_spine_slot(bits))==bits);
    assert(!pn_spine_flags(ui.shelf.landscape_appearance[PN_SHELF_SPINES]));
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    assert(pn_settings_ui_hit(&ui,420,630)==PN_SETUI_SPINE+3);
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_settings_ui_hit(&ui,110,1100)==PN_SETUI_SPINE+3);
    assert(pn_settings_ui_event(&ui,PN_SETUI_SPINE,present,NULL)==PN_OK);
    assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,110,1100),present,NULL)==PN_OK);
    pn_shelf_prefs_t no_cover;
    assert(pn_settings_load_shelf(&media,root,&no_cover)==PN_OK);
    assert(pn_spine_flags(no_cover.landscape_appearance[PN_SHELF_SPINES])==(PN_SPINE_HIDE|PN_SPINE_NO_COVER));
    assert(pn_settings_ui_event(&ui,PN_SETUI_SHELF_RESET,present,NULL)==PN_OK);
    assert(pn_settings_load_shelf(&media,root,&no_cover)==PN_OK && !no_cover.landscape_appearance[PN_SHELF_SPINES]);
    // 每种可见组合隐藏后再开启，禁用项不可命中或绕过。/ Hide and restore each combination, including direct command rejection.
    for(unsigned i=0;i<4;i++){
        unsigned flags=(i^(i>>1))*2;
        if(i)assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,110,i==2?1050:950),present,NULL)==PN_OK);
        for(unsigned hidden=0;hidden<2;hidden++){
            pn_shelf_prefs_t stored;
            assert(pn_settings_load_shelf(&media,root,&stored)==PN_OK && stored.columns==4);
            uint8_t slot=stored.landscape_appearance[PN_SHELF_SPINES];
            assert((slot&3)<=2 && (slot>>2)<=2 && pn_spine_flags(slot)==flags+hidden);
            if(hidden){
                assert(pn_settings_ui_hit(&ui,110,950)<0 && pn_settings_ui_hit(&ui,110,1050)<0);
                assert(pn_settings_ui_event(&ui,PN_SETUI_SPINE+2,present,NULL)==PN_EMPTY);
            }
            assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,110,856),present,NULL)==PN_OK);
        }
    }
    assert(pn_settings_ui_event(&ui,pn_settings_ui_hit(&ui,520,1050),present,NULL)==PN_OK && !ui.shelf.landscape_appearance[PN_SHELF_SPINES]);
    assert(pn_settings_ui_event(&ui,PN_SETUI_STYLE_PAPER,present,NULL)==PN_OK && pn_settings_ui_hit(&ui,110,950)<0);
    pn_shelf_prefs_t prefs;assert(pn_settings_load_shelf(&media,root,&prefs)==PN_OK && prefs.columns==4 && prefs.style==PN_SHELF_PAPER);
    assert(pn_media_acquire(&media,PN_MEDIA_WRITE,&writer)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_COLUMNS,present,NULL)==PN_BUSY && ui.shelf.columns==4);
    assert(pn_media_release(&media,&writer)==PN_OK);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && ui.active);
    assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && !ui.active);pn_settings_ui_close(&ui);pn_settings_ui_close(&ui);assert(!pool.used && !pool.live);
    /* 验证无闪烁直达打开（has_initial_screen）：直接打开 书架 / 锁屏与唤醒 / 全局排版样式页签，返回时回到设置首页。
     * Verify zero-flash direct open (has_initial_screen): Appearance / Lock / Global Style Tab 1, and Back returns to Settings root. */
    {
        pn_settings_snapshot_t snap={.has_initial_screen=true,.initial_screen=PN_SETUI_APPEARANCE};
        assert(pn_settings_ui_open_fast(&ui,&pool,&media,root,NULL,&snap,NULL,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==4);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);
        pn_settings_ui_close(&ui);
        snap=(pn_settings_snapshot_t){.has_initial_screen=true,.initial_screen=PN_SETUI_LOCK};
        assert(pn_settings_ui_open_fast(&ui,&pool,&media,root,NULL,&snap,NULL,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==5);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);
        pn_settings_ui_close(&ui);
        // 恢复时只提交样式页，保留首页与设置两种来源。/ Resume in one frame with either return origin.
        shown=presents;
        snap=(pn_settings_snapshot_t){.has_initial_screen=true,.initial_screen=PN_SETUI_GLOBAL_STYLE,.initial_tab=1u,.global_from_home=true};
        assert(pn_settings_ui_open_fast(&ui,&pool,&media,root,NULL,&snap,NULL,present,NULL)==PN_OK);
        assert(presents==shown+1 && pn_settings_ui_screen(&ui)==9 && pn_settings_ui_tab(&ui)==1);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && ui.request==PN_SETUI_HOME && presents==shown+1);
        pn_settings_ui_close(&ui);
        snap.global_from_home=false;
        assert(pn_settings_ui_open_fast(&ui,&pool,&media,root,NULL,&snap,NULL,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==9 && pn_settings_ui_tab(&ui)==1);
        assert(pn_settings_ui_event(&ui,PN_SETUI_BACK,present,NULL)==PN_OK && pn_settings_ui_screen(&ui)==0);
        pn_settings_ui_close(&ui);
    }
    assert(pn_settings_ui_open(&ui,&pool,&media,root,present,NULL)==PN_OK && ui.shelf.columns==4 && ui.shelf.style==PN_SHELF_PAPER && ui.vertical_turn && ui.auto_lock_minutes==10u);pn_settings_ui_close(&ui);
    assert(pn_settings_load_flags(&media,root,&flags)==PN_OK && flags==(PN_INPUT_LEFT_HAND|PN_INPUT_NO_SWIPE|PN_INPUT_NO_EDGE_TAP));
    /* 无存储：显示默认、不能保存。/ No storage: defaults shown, nothing saved. */
    assert(pn_settings_ui_open(&ui,&pool,NULL,NULL,present,NULL)==PN_OK && ui.flags==0 && ui.auto_lock_minutes==PN_AUTO_LOCK_DEFAULT_MIN && pn_settings_ui_event(&ui,PN_SETUI_TOGGLE,present,NULL)==PN_UNSUPPORTED && ui.flags==0);
    assert(pn_settings_ui_event(&ui,PN_SETUI_LOCK,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_AUTO_LOCK+0,present,NULL)==PN_UNSUPPORTED && ui.auto_lock_minutes==PN_AUTO_LOCK_DEFAULT_MIN);pn_settings_ui_close(&ui);
    assert(pn_settings_ui_open(&ui,&pool,NULL,NULL,present,NULL)==PN_OK && pn_settings_ui_event(&ui,PN_SETUI_COLUMNS+1,present,NULL)==PN_UNSUPPORTED && ui.shelf.columns==3);pn_settings_ui_close(&ui);
    // 按真实方向重开画布，检查标题留白、四区轮换和首擦直接整刷。/ Reopen at native size and check title gutters, rotation and a direct first-pass reference.
    for(int o=0;o<PN_ORIENT_COUNT;o++){
        pn_ui_set_orientation((pn_orientation_t)o);
        assert(!pn_settings_ui_open(&ui,&pool,NULL,NULL,present,NULL));
        assert(!pn_settings_ui_event(&ui,PN_SETUI_REFRESH,present,NULL));
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB,present,NULL));
        for(int i=0;i<2;i++)assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_GROUP,present,NULL));
        assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_MODE+2,present,NULL));
        unsigned ink[4]={0};
        for(unsigned rev=0;rev<4;rev++){
            if(rev)assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_SWAP,present,NULL));
            lab_count=0;
            assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL));
            assert(lab_count==2 && lab_profiles[1]==pn_lab_profile(PN_LAB_FOLLOW_GC,rev,PN_LAB_FIRST));
            pn_frame_t shot;
            assert(pn_frame_bind(&shot,lab_snapshot,sizeof lab_snapshot,pn_ui_width(),pn_ui_height()));
            int width=shot.width/4;
            for(int col=0;col<4;col++){
                unsigned count=0;
                for(int y=201;y<259;y++)for(int x=0;x<width;x++)if(pn_frame_get(&shot,col*width+x,y)<15){
                    assert(x>=8 && x<width-8 && y>205 && y<255);
                    count++;
                }
                assert(count);
                if(!rev)ink[col]=count;
                else assert(count==ink[(col+rev)%4]);
            }
            assert(!pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL));
            assert(lab_count==3 && lab_profiles[2]==pn_lab_profile(PN_LAB_FOLLOW_GC,rev,PN_LAB_REFERENCE));
        }
        lab_fail=PN_LAB_FIRST;lab_count=0;
        assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_RUN,lab_present,NULL)==PN_IO);
        assert(lab_count==3 && lab_profiles[2]==PN_REFRESH_GC16);
        assert(pn_settings_ui_event(&ui,PN_SETUI_LAB_REF,lab_present,NULL)==PN_EMPTY);
        lab_fail=-1;
        pn_settings_ui_close(&ui);
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    /* 打开时逐分配失败回收。/ Every allocation failure during open recovers. */
    pn_pool_t probe;assert(!pn_pool_init(&probe,2u*1024u*1024u,NULL,NULL,NULL));assert(pn_settings_ui_open(&ui,&probe,&media,root,present,NULL)==PN_OK);size_t attempts=probe.attempts;pn_settings_ui_close(&ui);
    for(size_t fail=1;fail<=attempts;fail++){assert(!pn_pool_init(&probe,2u*1024u*1024u,NULL,NULL,NULL));probe.fail_at=fail;pn_status_t s=pn_settings_ui_open(&ui,&probe,&media,root,present,NULL);if(s==PN_OK)pn_settings_ui_close(&ui);else assert(!ui.impl);assert(!probe.used && !probe.live);}
    /* 蓝牙翻页器设置 V2（网络与蓝牙双页签、扫描/配对弹窗、16B学习向导，100% 与 112% 双字号热区扫描）。/ BLE Settings V2 at 100% and 112%. */
    ble_ui_regression_and_shots(&pool,&media,root,ble_shot_dir);
    puts("settings: thresholds, left hand, swipe/tap switches, record, toggles, not-all-off, busy, requests, no storage, fault-injected open, BLE V2 passed");return 0;
}
