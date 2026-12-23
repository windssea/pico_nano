/* SPDX-License-Identifier: Apache-2.0
 * 中文：运行真实产品主循环，硬件和等待port为替身；覆盖接管、退出与锁屏恢复。
 * English: run the real product loop with hardware/wait substitutes, covering takeover, exit and lock recovery. */
static void loop_delay(unsigned);
#define main boot_fixture_main
#define vTaskDelay boot_fixture_delay
#define read_pico_sd_get_info boot_fixture_sd_info
#define pn_device_online_poll boot_online_poll
#define pn_device_online_close boot_online_close
#include "test_device_boot.c"
#undef pn_device_online_poll
#undef pn_device_online_close
static unsigned online_step;
pn_status_t pn_device_online_poll(pn_device_online_t *session,pn_device_online_poll_t *out){
    assert(session->impl && session->budget);
    *out=(pn_device_online_poll_t){.stopping=true,.exited=online_step++>0};return PN_OK;
}
pn_status_t pn_device_online_close(pn_device_online_t *session){
    assert(session->impl && session->budget);
    if(online_step<3)return PN_BUSY;
    session->impl=NULL;return PN_OK;
}
#undef read_pico_sd_get_info
#undef vTaskDelay
#undef main
void vTaskDelay(unsigned n){loop_delay(n);}
esp_err_t read_pico_sd_get_info(read_pico_sd_info_t *info){*info=(read_pico_sd_info_t){.mounted=true,.present=true};return ESP_OK;}
#include "../../main/app_main.c"
#include "pn_identity.h"

static pn_status_t usb_ok(void *ctx){(void)ctx;return PN_OK;}
static bool usb_connected(void *ctx){(void)ctx;return true;}
static pn_status_t usb_stop_once(void *ctx,uint64_t now){
    (void)now;unsigned *tries=ctx;return (*tries)++?PN_OK:PN_IO;
}
/// 在线端口延迟 join，USB 使用真实介质票据与故障注入。/ Delay the online join and exercise real USB leases with injected port faults.
static void exclusive_cycles(void){
    assert(stop_reader() && system_font_release());
    for(unsigned i=0;i<20;i++){
        assert(grant_install(&online_assets.budget));
        online_assets.impl=&online_step;online_step=0;online_poll_at=0;
        size_t held=pool.reserved;
        tick_online(1000);assert(observe_scene() && scene.kind==PN_SCENE_ONLINE && scene.stopping);
        tick_online(1200);assert(online_assets.impl && pool.reserved==held && observe_scene() && scene.tf_exclusive);
        tick_online(1400);assert(!online_assets.impl && !pool.reserved && observe_scene() && scene.hub && scene.released);
        unsigned tries=0;
        pn_device_usb_port_t port={.ctx=&tries,.unmount=usb_ok,.start=usb_ok,.stop=usb_stop_once,.remount=usb_ok,.connected=usb_connected};
        assert(system_font_release());uint64_t epoch=sd_media.epoch;
        assert(pn_device_usb_open(&usb,&sd_media,port)==PN_OK && observe_scene() && scene.starting);
        assert(pn_device_usb_poll(&usb,1)==PN_BUSY && pn_device_usb_poll(&usb,2)==PN_OK);
        usb_return=true;pn_device_usb_request_stop(&usb);tick_usb(3);
        assert(observe_scene() && scene.retry && scene.tf_exclusive && usb.open && sd_media.usb_pending);
        pn_device_usb_request_stop(&usb);tick_usb(4);
        assert(observe_scene() && scene.released && !usb.open && sd_media.epoch>epoch && scene.hub);
        assert(system_font_release());
    }
}
static void seed_covers(void){
    covers_inactive=false;
    if(!shelf_covers)shelf_covers=pn_cache_alloc(&pool,PN_CACHE_COVER,PN_MEM_UI,sizeof *shelf_covers);
    assert(shelf_covers);pn_shelf_covers_reset(shelf_covers,NULL);
    assert(!pn_cache_allow(&pool,PN_CACHE_COVER,96u*1024u));
}

static const char *book_path,*scenario;
static unsigned rounds,phase,opening_frames;
static void *retained_reader;
static unsigned idle_warms,idle_checks,warms_since_check,max_warms_between_checks;
static pn_epub_progress_t turn_before;
static unsigned turn_phase;
static uint64_t rapid_start;
/// 通过真实异步邮箱投递，依次覆盖点击动作和右键，不直接调用翻页函数。/ Deliver through the real async mailbox, covering tap actions and Right without directly calling navigation.
static void queue_turn(bool key){
    pn_device_input_event_t input={.kind=key?PN_DASYNC_KEY:PN_DASYNC_ACTION,.at=now_ms(),.action=PN_APP_NEXT,.key=PN_KEY_3,.key_event=PN_KEY_SHORT};
    pn_async_event_t event={.navigation=true,.bytes=sizeof input,.view=atomic_load(&async_port.input.view)};
    memcpy(event.payload,&input,sizeof input);assert(pn_async_send(&async_port.input,&event)==PN_OK);
}
static uint64_t idle_clock(void *ctx){(void)ctx;return (uint64_t)clock_us;}
static void idle_observe(void *ctx,const pn_profile_event_t *e){
    (void)ctx;
    if(!strcmp(e->phase,"idle.verify")){idle_checks++;warms_since_check=0;}
    if(!strcmp(e->phase,"idle.prefetch") && e->status==PN_OK && now_ms()>=last_input && now_ms()-last_input>=300 && pn_epub_app_verify_pending(&epub)){
        idle_warms++;if(++warms_since_check>max_warms_between_checks)max_warms_between_checks=warms_since_check;
    }
}
void __wrap_pn_device_async_wait(pn_device_async_t *port,unsigned n){(void)port;loop_delay(n);}
static void loop_delay(unsigned n){
    clock_us+=(int64_t)n*1000;assert(++rounds<(!strcmp(scenario,"rapid")?20000u:2000u));
    if(!phase){
        assert(stop_reader());strcpy(selected_path,book_path);selected_format=PN_BOOK_EPUB;selected_identified=false;selected_size=0;
        if(!strcmp(scenario,"font")){
            pn_media_lease_t lease;pn_font_asset_t asset={0};pn_font_preferences_t prefs={0};
            assert(pn_media_acquire(&sd_media,PN_MEDIA_READ,&lease)==PN_OK);
            assert(pn_font_asset_open(&asset,&pool,&sd_media,&lease,"/sdcard/piconano/fonts/recovery.ttf",0,44)==PN_OK && pn_font_asset_details(&asset,&prefs.primary,NULL)==PN_OK);
            assert(pn_font_asset_close(&asset)==PN_OK && pn_media_release(&sd_media,&lease)==PN_OK);
            prefs.primary.identity.sha256[0]^=1;prefs.fallback.kind=PN_FONT_RESIDENT;
            assert(pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease)==PN_OK);pn_journal_files_t files;pn_journal_io_t io;
            assert(pn_font_preferences_files(&files,&data_media,&lease,"/data/progress",NULL,&io)==PN_OK && pn_font_preferences_save(&io,&pool,NULL,&prefs)==PN_OK);
            assert(pn_media_release(&data_media,&lease)==PN_OK);
        }
        if(!menu_cache.pool)assert(pn_menu_cache_init(&menu_cache,&pool)==PN_OK);
        bool hit,aux;assert(pn_menu_cache_begin(&menu_cache,123,1,&hit,&aux));pn_menu_cache_commit(&menu_cache,123,1);
        assert(pn_menu_cache_bytes(&menu_cache)>0);
        // 更早的空闲调度可能已经启动任务；明确重置本用例，并沿产品预计算入口先载入缓存。
        // Earlier idle scheduling may already have started a job; reset this scenario and load the cache as the product precompute entry does.
        identity_job_stop();identity_cache_ready();assert(pn_identity_cache_job_begin(&identity_job,&pool,&sd_media,book_path)==PN_OK);
        seed_covers();
        if(!strcmp(scenario,"partial") || !strcmp(scenario,"prepared") || !strcmp(scenario,"cycles")){
            identity_job_stop();pn_menu_cache_drop(&menu_cache);
            pn_catalog_item_t item={.format=PN_BOOK_EPUB,.identified=true};strcpy(item.path,book_path);
            pn_media_lease_t lease;assert(!pn_media_acquire(&sd_media,PN_MEDIA_READ,&lease));
            assert(!pn_identity_file(&sd_media,&lease,book_path,PN_TEXT_FILE_MAX_BYTES,&item.expected));
            assert(!pn_media_release(&sd_media,&lease));
            assert(pn_hot_session_prepare_step(&hot_session,&pool,&sd_media,&item,NULL,NULL,32,1,now_ms(),123)==PN_BUSY);
            if(!strcmp(scenario,"prepared") || !strcmp(scenario,"cycles")){
                while(pn_hot_session_source_pending(&hot_session)){
                    pn_status_t step=pn_hot_session_source_step(&hot_session,now_ms());assert(step==PN_OK || step==PN_BUSY);
                }
                assert(hot_session.prepared);
            }
            size_t takes=hot_session.takes;start_reader();assert(hot_session.takes==takes+1 && covers_inactive);
            phase=1;return;
        }
        opening_frames=presents;
        start_reader();assert(opening && !identity_takeover_active && !identity_job.impl && foreground_open.impl && !pn_menu_cache_bytes(&menu_cache));
        phase=1;return;
    }
    if(phase==1 && !strcmp(scenario,"cancel")){
        opening_cancel(PN_KEY_2);assert(!opening && !identity_takeover_active && !foreground_open.impl && !reader_active() && !async_port.input.controls_blocked && !*selected_path);
        assert(!covers_inactive && shelf_covers);
        assert(prepare_lock());wake_idle=true;unsigned before=presents;lock_and_sleep("loop cancel wake");
        assert(!locked && !opening && !reader_suspended && shelf_mode && presents>=before+2 && !atomic_load(&async_port.paused));
        phase=3;longjmp(end,1);
    }
    if(phase==1 && !strcmp(scenario,"lock")){
        assert(prepare_lock());assert(!opening && !identity_takeover_active && !foreground_open.impl);
        wake_idle=true;lock_and_sleep("loop opening wake");assert(!locked && !reader_suspended);phase=2;return;
    }
    if(phase==1 && !strcmp(scenario,"retry")){identity_job_stop();phase=2;return;}
    if(!opening){
        assert(reader_active() && !status_page && !identity_takeover_active && !foreground_open.impl && !async_port.input.controls_blocked);
        assert(!pn_menu_cache_bytes(&menu_cache));
        assert(!shelf_covers && covers_inactive && pn_cache_allow(&pool,PN_CACHE_COVER,96u*1024u));
        if(!strcmp(scenario,"prepared")){
            void *parked=epub.impl;assert(leave_reader() && hot_session.epub.impl==parked);
            seed_covers();panel_fault=true;start_reader();panel_fault=false;
            assert(!reader_active() && hot_session.epub.impl==parked && !covers_inactive);
            start_reader();assert(epub.impl==parked && !hot_session.epub.impl && !shelf_covers && covers_inactive);
            phase=3;longjmp(end,1);
        }
        if(!strcmp(scenario,"cycles")){
            size_t low=SIZE_MAX,high=0;pn_epub_progress_t before,after;
            assert(pn_epub_app_progress(&epub,&before)==PN_OK);
            for(unsigned i=0;i<20;i++){
                void *parked=epub.impl;assert(observe_scene() && scene.first_confirmed);
                assert(leave_reader() && hot_session.epub.impl==parked);
                assert(observe_scene() && scene.hot && !scene.reader);seed_covers();
                if(i%5==0){
                    panel_fault=true;start_reader();panel_fault=false;
                    assert(!reader_active() && hot_session.epub.impl==parked && observe_scene() && scene.hot);
                }
                start_reader();assert(epub.impl==parked && !hot_session.epub.impl && !shelf_covers);
                assert(pn_epub_app_progress(&epub,&after)==PN_OK && !memcmp(&before.location,&after.location,sizeof before.location));
                if(pool.used<low)low=pool.used;
                if(pool.used>high)high=pool.used;
            }
            assert(high-low<384u*1024u && !scene_errors);
            exclusive_cycles();
            printf("product warm cycles=20 low=%zu high=%zu\n",low,high);
            phase=3;longjmp(end,1);
        }
        if(!strcmp(scenario,"partial")){phase=3;longjmp(end,1);}
        if(!strcmp(scenario,"rapid")){
            pn_epub_progress_t at;assert(pn_epub_app_progress(&epub,&at)==PN_OK);
            if(!rapid_start){rapid_start=now_ms();clock_us+=2000000;return;}
            if(!turn_phase && now_ms()-rapid_start<4000)return;
            if(turn_phase && !memcmp(&at.location,&turn_before.location,sizeof at.location))return;
            if(turn_phase<15){async_port.input_active=true;turn_before=at;turn_phase++;queue_turn(turn_phase%2==0);return;}
            assert(!reader_turn_pending);printf("product rapid NEXT confirmed=%u\n",turn_phase);
        }
        if(!strcmp(scenario,"turn")){
            pn_epub_progress_t at;assert(pn_epub_app_progress(&epub,&at)==PN_OK);
            if(!turn_phase){async_port.input_active=true;turn_before=at;turn_phase=1;queue_turn(false);return;}
            if(!memcmp(&at.location,&turn_before.location,sizeof at.location))return;
            if(turn_phase==1){turn_before=at;turn_phase=2;queue_turn(true);return;}
            assert(turn_phase==2 && !reader_turn_pending);printf("product NEXT tap and key both confirmed\n");
        }
        if(!strcmp(scenario,"success"))assert(presents==opening_frames+2u);
        if(!strcmp(scenario,"font")){
            // 推进模拟安静时钟，让复核与未完预热同时具备资格。/ Advance the fake quiet clock so verification competes with unfinished warming.
            if(!retained_reader){retained_reader=epub.impl;clock_us+=300000;}
            assert(epub.impl==retained_reader && !*trust_failed_path);
            if(!pn_epub_app_font_unavailable(&epub) || pn_epub_app_font_recovery_pending(&epub) || pn_epub_app_verify_pending(&epub))return;
        }
        for(unsigned i=0;i<3;i++){assert(prepare_lock() && reader_suspended);wake_idle=true;lock_and_sleep("loop reading wake");assert(!locked && !opening && !reader_suspended && reader_active());}
        phase=3;longjmp(end,1);
    }
}
int main(int argc,char **argv){
    assert(argc==3);book_path=argv[1];scenario=argv[2];
    if(!strcmp(scenario,"font"))pn_profile_port(idle_clock,idle_observe,NULL);
    if(!setjmp(end))device_task(NULL);
    if(!strcmp(scenario,"font")){assert(idle_warms && idle_checks && max_warms_between_checks<=1);pn_profile_port(NULL,NULL,NULL);printf("idle fairness warms=%u checks=%u max_warms_between=%u\n",idle_warms,idle_checks,max_warms_between_checks);}
    assert(phase==3 && !scene_errors);printf("product_loop scenario=%s rounds=%u opening_clear=1 wake_restored=1\n",scenario,rounds);
    // longjmp结束模拟任务；清理不能再借用该任务栈上的取消scope。/ longjmp ended the simulated task; cleanup must not borrow its stack cancellation scope.
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);
    assert(stop_reader());system_font_release();pn_catalog_index_close(&catalog_index);
    home_banner_release();pn_free(shelf_page);pn_free(shelf_covers);pn_free(recent_snapshot);pn_free(favorites);pn_free(read_marks);pn_free(page_copy);
    assert(!pn_media_active(&sd_media) && !pn_media_active(&data_media) && !pool.used && !pool.live);return 0;
}
