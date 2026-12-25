/* SPDX-License-Identifier: Apache-2.0
 * 中文：IDF输入与唯一显示任务；不并发调用产品模型/池。/ English: IDF input and sole display tasks without concurrent model/pool calls. */
#include "device_async.h"
#include "pn_orientation.h"
#include "pn_reader_input.h"
#include "pn_input_prefs.h"
#include "pn_shake_turn.h"
#include "pn_profile.h"
#include "pn_widgets.h"
#include "device_pmu.h"
#include "device_power.h"
#include "device_touch_wake.h"
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
_Static_assert(sizeof(pn_device_input_event_t)<=PN_ASYNC_PAYLOAD,"Device input payload must stay bounded");
pn_status_t pn_device_touch_normalize(cst836u_touch_t *touch,bool *ending){
    if(!touch || !ending)return PN_INVALID;
    *ending=false;if(touch->count>CST836U_MAX_POINTS)return PN_INVALID;
    unsigned active=0;int x=touch->x,y=touch->y,up_x=x,up_y=y;bool up=false;
    for(unsigned i=0;i<CST836U_MAX_POINTS;i++){
        const cst836u_point_t *point=&touch->points[i];
        // 驱动已判为未激活的无效槽可出现在松手报告；不能把它误当一次读错取消横滑。
        // Invalid slots already marked inactive by the driver may appear on release; they must not cancel a swipe as a read error.
        if(i<touch->count && (point->id>1 || point->event>2)){if(point->active)return PN_INVALID;continue;}
        if((i<touch->count || (!touch->count && !i)) && point->id<=1 && point->event==1){if(!up){up_x=point->x;up_y=point->y;}up=true;}
        if(i<touch->count && point->active && point->event!=1){if(!active){x=point->x;y=point->y;}active++;}
    }
    // 报告数不是按住数：UP记录可能仍占一个槽；保留快速滑动最后的有效坐标。
    // Reported records are not held contacts: an UP record may still occupy a slot; retain the final coordinates of a quick swipe.
    touch->count=active;touch->touched=active!=0;*ending=!active && up;
    touch->x=*ending?up_x:x;touch->y=*ending?up_y:y;return PN_OK;
}
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "device_sleep_peripherals.h"
typedef struct {const pn_frame_t *frame;pn_refresh_t profile;bool off;const pn_feedback_patch_t *patch;pn_status_t (*native)(void *);void *native_ctx;} display_t;
static uint64_t now_ms(void){return (uint64_t)(esp_timer_get_time()/1000);}
// 等显示回执期间保留借帧，调试版记录触控计数用于区分卡屏和输入停报。/ Retain borrowed frames until acknowledged; diagnostic input counters distinguish a stalled scan from silent touch input.
static bool wait_display_receipt(pn_device_async_t *p){
#if PN_DEVICE_TEST_CONSOLE
    uint64_t start=now_ms();
    while(xSemaphoreTake(p->display_done,pdMS_TO_TICKS(10000))!=pdTRUE){
        ESP_LOGW("pn-display","Awaiting display receipt ms=%llu view=%u touch=%u errors=%u events=%u",
                 (unsigned long long)(now_ms()-start),(unsigned)atomic_load(&p->input.view),(unsigned)atomic_load(&p->touch_reads),
                 (unsigned)atomic_load(&p->touch_errors),(unsigned)atomic_load(&p->events_sent));
    }
    return true;
#else
    return xSemaphoreTake(p->display_done,portMAX_DELAY)==pdTRUE;
#endif
}
// 空闲只需检查断轨期限（秒级），100ms足够且减少唤醒。/ Idle only checks the rail deadline (seconds), so 100 ms suffices with fewer wakeups.
static void display_task(void *ctx){pn_device_async_t *p=ctx;for(;;){display_t job;if(xQueueReceive(p->display_queue,&job,pdMS_TO_TICKS(100))==pdTRUE){// 扫描期间行供数依赖CPU，持最高频锁防欠载。/ Line feeding during a scan is CPU-bound, so hold the max lock to avoid underruns.
#if PN_DEVICE_TEST_CONSOLE
            uint64_t started=now_ms();
#endif
            pn_device_power_busy(PN_POWER_DISPLAY,true);if(job.off){p->off();p->display_result=PN_OK;}else if(job.native)p->display_result=job.native(job.native_ctx);else if(job.patch)p->display_result=p->feedback?p->feedback(p->panel_ctx,job.patch):PN_UNSUPPORTED;else p->display_result=p->panel(NULL,job.frame,job.profile);pn_device_power_busy(PN_POWER_DISPLAY,false);
#if PN_DEVICE_TEST_CONSOLE
            // 回执前只记入诊断环，不打印，避免串口阻塞产品等待。/ Only record into the diagnostic ring before the receipt, never print, so the serial port cannot stall the product wait.
            const pn_device_async_diag_t *diag=atomic_load(&p->diag);if(diag && diag->display_job)diag->display_job(diag->ctx,job.off?3u:job.native?2u:job.patch?1u:0u,started,now_ms(),p->display_result);
#endif
            xSemaphoreGive(p->display_done);}p->idle(now_ms());
#if PN_DEVICE_TEST_CONSOLE
        // 截屏只在两job之间读取已显示参考，显示任务独占该缓冲。/ Screenshots read the shown reference only between jobs, where the display task owns that buffer.
        const pn_device_async_diag_t *idle_diag=atomic_load(&p->diag);if(idle_diag && idle_diag->display_idle)idle_diag->display_idle(idle_diag->ctx);
#endif
    }}
static StaticSemaphore_t product_wake_storage;
// 独立唤醒信号量避免与 esp_tinyusb 等库共用 FreeRTOS 通知槽 0。/ Dedicated wakeup semaphore avoids sharing FreeRTOS task notification slot 0 with esp_tinyusb and other SDK drivers.
static void wake_product(pn_device_async_t *p){
    if(!p || !p->product_wake)return;
#ifdef portYIELD_FROM_ISR
    if(xPortInIsrContext()){
        BaseType_t woken=pdFALSE;
        (void)xSemaphoreGiveFromISR((SemaphoreHandle_t)p->product_wake,&woken);
        if(woken)portYIELD_FROM_ISR();
        return;
    }
#endif
    (void)xSemaphoreGive((SemaphoreHandle_t)p->product_wake);
}
static void send_at(pn_device_async_t *p,const pn_device_input_event_t *input,bool navigation,bool urgent,uint32_t view){atomic_fetch_add(&p->events_sent,1);pn_async_event_t e={.bytes=sizeof *input,.navigation=navigation,.urgent=urgent,.view=view};memcpy(e.payload,input,sizeof *input);
    bool root=input->kind==PN_DASYNC_TOUCH && input->valid && input->count==1 && pn_w_navigation_hit(input->x,input->y)>=0;
    bool first=input->kind==PN_DASYNC_ACTION && (input->action==PN_APP_NEXT || input->action==PN_APP_PREVIOUS) && atomic_load(&p->first_reader);
    (void)(first?pn_async_first_navigation(&p->input,&e):root?pn_async_send_root(&p->input,&e):pn_async_send(&p->input,&e));
    wake_product(p);}
static void send(pn_device_async_t *p,const pn_device_input_event_t *input,bool navigation,bool urgent){
    send_at(p,input,navigation,urgent,atomic_load(&p->input.view));
}
typedef struct {
    uint32_t view; ///< 按下时的面板身份 / Panel identity at press
    int hit; ///< 按下时的控件或轨道命中 / Control or track hit at press
    int x,y; ///< 最近有效物理坐标 / Latest valid physical coordinates
    bool held,blocked; ///< 物理接触与不可恢复的取消 / Physical contact and latched cancellation
    unsigned moves; ///< 本次投递的移动数 / Motions submitted for this contact
} jump_capture_t;
static bool jump_sample(pn_device_async_t *p,jump_capture_t *capture,uint32_t view,pn_device_input_event_t input,bool post){
    bool panel=(view&0xffffu)==PN_JUI_VIEW;
    bool owned=capture->view!=0;
    bool was_held=capture->held;
    if(input.valid)capture->held=input.count!=0;
    if(!owned && !panel)return false;
    int hit=pn_jump_ui_target(input.x,input.y);
    if(!owned && panel && !was_held && input.valid && input.count){
        capture->view=view;capture->hit=hit;capture->moves=0;
        capture->x=input.x;capture->y=input.y;
        capture->blocked=input.count!=1 || input.y>=PN_KEY_AREA_TOP;
        if(!capture->blocked)input.pointer=PN_JUI_POINTER_START;
    }else if(owned && input.valid && !input.count){
        if(!capture->blocked){
            input.pointer=PN_JUI_POINTER_END;
            if(!input.ending){input.x=capture->x;input.y=capture->y;}
        }
    }else if(owned && !capture->blocked){
        if(!input.valid || input.count!=1 ||
           (capture->hit!=hit && !(pn_tap_track(capture->hit) && pn_tap_track(hit)))){
            capture->blocked=true;input.pointer=PN_JUI_POINTER_CANCEL;
        }else{
            capture->x=input.x;capture->y=input.y;
            if(post){input.pointer=PN_JUI_POINTER_MOVE;capture->moves++;}
        }
    }
    if(input.pointer){
        pn_async_event_t event={.bytes=sizeof input,.view=capture->view,
            .motion=input.pointer==PN_JUI_POINTER_MOVE?1:0};
        memcpy(event.payload,&input,sizeof input);
        atomic_fetch_add(&p->events_sent,1);
        pn_status_t status=pn_async_send_pointer(&p->input,&event);
#if PN_DEVICE_TEST_CONSOLE
        if(input.pointer!=PN_JUI_POINTER_MOVE)
            ESP_LOGI("pn-jump","sample=%d t=%llu view=%" PRIu32 " count=%u xy=%d,%d up=%d valid=%d moves=%u enqueue=%d",
                     input.pointer,(unsigned long long)input.at,capture->view,input.count,input.x,input.y,input.ending,input.valid,capture->moves,status);
#endif
        if(status==PN_OK)wake_product(p);
    }
    if(input.valid && !input.count){capture->view=0;capture->blocked=false;}
    return true;
}
static void input_task(void *ctx){
    pn_device_async_t *p=ctx;pn_key_t keys={0};pn_reader_input_t reader={0};unsigned empty=0,old_pause=0,last_count=0;uint64_t last_power=0,last_hold=0;uint32_t old_view=0;int last_x=-1,last_y=-1;bool key_opening=false,key_first=false,back_only=false;
    jump_capture_t jump={0};
#if defined(SC7A20H_AXIS_XYZ)
    pn_shake_turn_t shake={0};uint64_t last_accel=0;bool sensor_awake=false;
#endif
    for(;;){unsigned request=atomic_load(&p->pause_request);
        if(request!=old_pause){pn_key_cancel(&keys);pn_reader_input_cancel(&reader);empty=0;last_x=last_y=-1;old_pause=request;}
#if defined(SC7A20H_AXIS_XYZ)
        if((request&1u) && sensor_awake && p->hardware && p->hardware->sensor){read_pico_sensor_sleep(p->hardware->sensor);sensor_awake=false;}
#endif
        atomic_store(&p->pause_ack,request);if(request&1u){vTaskDelay(pdMS_TO_TICKS(10));continue;}
        uint64_t now=now_ms();uint32_t view=(uint32_t)atomic_load(&p->input.view);
        bool preview=view && view==atomic_load(&p->preview_view);
        if(view!=old_view){
            // 仅中键长按可跨同一预览的重绘。/ Only a middle-key hold may span a redraw of this preview.
            back_only=preview && old_view && old_view==atomic_load(&p->preview_previous) && keys.down && keys.key==PN_KEY_2;
            if(!back_only)pn_key_cancel(&keys);
            pn_reader_input_cancel(&reader);old_view=view;empty=0;
        }
        if(now-last_power>=100){last_power=now;bool power=pn_device_pmu_take_key_short();
#if PN_DEVICE_TEST_CONSOLE
            const pn_device_async_diag_t *power_diag=atomic_load(&p->diag);if(!power && power_diag && power_diag->power)power=power_diag->power(power_diag->ctx);
#endif
            if(power){pn_device_input_event_t e={.kind=PN_DASYNC_POWER,.at=now};send(p,&e,true,true);}}
        pn_gesture_prefs_t gcopy=pn_gesture_prefs_default();
        for(unsigned tries=0;tries<4;tries++){
            unsigned s0=atomic_load_explicit(&p->gesture_seq,memory_order_acquire);
            if(s0&1u)continue;
            gcopy=p->gestures;
            unsigned s1=atomic_load_explicit(&p->gesture_seq,memory_order_acquire);
            if(s0==s1)break;
        }
        bool body=atomic_load(&p->body);
        if(p->hardware->touch_ready && view){cst836u_touch_t touch={0};bool ending=false,valid;
#if PN_DEVICE_TEST_CONSOLE
            // 合成采样替代本次读数，下游三键/手势/导航仍走原逻辑。/ A synthetic sample replaces this read; keys, gestures and navigation downstream stay unchanged.
            const pn_device_async_diag_t *diag=atomic_load(&p->diag);unsigned synthetic=0;int sx=0,sy=0;
            if(diag && diag->touch && diag->touch(diag->ctx,now,&synthetic,&sx,&sy,&ending)){touch.count=(uint8_t)synthetic;touch.touched=synthetic!=0;touch.x=(uint16_t)sx;touch.y=(uint16_t)sy;valid=true;}else
#endif
            {valid=cst836u_read(p->hardware->touch,&touch)==ESP_OK;if(valid)valid=pn_device_touch_normalize(&touch,&ending)==PN_OK;}
            atomic_fetch_add(valid?&p->touch_reads:&p->touch_errors,1);
            // 键语义以按下时为准，跨首屏确认的返回不能变成上一页；新右键可暂存一次下一页。 / Latch key semantics at press: Back spanning confirmation never becomes Previous, while a fresh Right can hold one Next.
            if(!keys.down && valid && touch.count==1){key_first=atomic_load(&p->first_reader);key_opening=(view&0xffffu)==18u || key_first;}
            // 先用原始CST836U坐标判三键（ty>=1300），再按屏幕方向重映射逻辑键位与显示触控坐标。
            // Run 3-key hit detection on raw CST836U coords (ty>=1300) before remapping logical key and display touch coords.
            pn_orientation_t orient=pn_ui_orientation();
            int key=-1;pn_key_event_t ke=pn_key_feed(&keys,touch.count,touch.x,touch.y,valid,now,&key);
            if(key>=0)key=pn_orient_map_key(orient,key);
            bool in_key_strip=touch.count && touch.y>=PN_KEY_AREA_TOP;
            int lx=touch.x,ly=touch.y;
            if(!in_key_strip && (touch.count || ending))pn_orient_map_touch(orient,touch.x,touch.y,&lx,&ly);
            unsigned flags=atomic_load(&p->flags);
            bool keys_enabled=gcopy.key_map!=PN_KEY_MAP_OFF;
            if(key_opening){
                if(ke==PN_KEY_SHORT && (key==PN_KEY_1 || key==PN_KEY_2)){pn_device_input_event_t e={.kind=PN_DASYNC_OPEN_CANCEL,.at=now,.key=key,.key_event=ke};send(p,&e,true,true);}
                else if(ke==PN_KEY_SHORT && key==PN_KEY_3 && key_first && keys_enabled){pn_device_input_event_t e={.kind=PN_DASYNC_ACTION,.at=now,.action=PN_APP_NEXT};send(p,&e,true,false);}
            }else if(ke!=PN_KEY_NONE && (!back_only || ke==PN_KEY_LONG) && (!body || keys_enabled || key==PN_KEY_2)){
                pn_device_input_event_t e={.kind=PN_DASYNC_KEY,.at=now,.key=key,.key_event=ke};
                // 预览按键与触摸按序等回执，不能打断解码后再穿透到列表。/ Queue preview keys with taps so an interrupted decode cannot route Back to the list.
                if(preview)send_at(p,&e,false,false,view);
                else send(p,&e,body || key==PN_KEY_1 || key==PN_KEY_2,key==PN_KEY_2 || (!body && key==PN_KEY_1));
            }
            if(!keys.down){key_opening=false;key_first=false;back_only=false;}
            unsigned rails=atomic_load(&p->bar_rails);
            reader.config=(pn_reader_input_config_t){.left_hand=(flags&PN_INPUT_LEFT_HAND)!=0,.no_swipe=(flags&PN_INPUT_NO_SWIPE)!=0,.no_edge_tap=(flags&PN_INPUT_NO_EDGE_TAP)!=0,.no_keys=true,.vertical_turn=atomic_load(&p->vertical_turn),.full_screen=atomic_load(&p->full_screen),.vertical_layout=(rails&1u)!=0,.left_bar=(uint16_t)((rails>>1)&0x3ffu),.right_bar=(uint16_t)((rails>>11)&0x3ffu),.use_gestures=true,.gestures=gcopy};
            pn_reader_action_t action=PN_APP_OPEN;
            if(body && !jump.view){
                if(pn_reader_input_feed_timed_ex(&reader,touch.count,lx,ly,valid,ending,now,&action)){
                    pn_device_input_event_t e={.kind=PN_DASYNC_ACTION,.at=now,.x=reader.start_x,.y=reader.start_y,.tap=reader.last_tap,.action=action};
                    bool urgent=(action!=PN_APP_NEXT && action!=PN_APP_PREVIOUS && action!=PN_APP_TAP);
                    send(p,&e,true,urgent);
                }else if(reader.last_tap){
                    pn_device_input_event_t e={.kind=PN_DASYNC_ACTION,.at=now,.x=reader.start_x,.y=reader.start_y,.tap=true,.action=PN_APP_TAP};
                    send(p,&e,true,false);
                }
            }
            // 两个空边沿保证抬起识别；持有每100ms保留一次，避免邮箱被10ms采样淹没。/ Two empty edges detect release; held samples are capped at 100 ms to avoid flooding the mailbox.
            // 多指变化不能被持有采样限频吞掉。/ Never throttle a change in the number of contacts.
            bool post=!valid || (touch.count && (touch.count!=last_count || empty || last_x<0 || abs(lx-last_x)>=8 || abs(ly-last_y)>=8 || now-last_hold>=100)) || (!touch.count && empty<2);
            if(post){last_count=touch.count;last_x=touch.count?lx:-1;last_y=touch.count?ly:-1;}
            if(touch.count){if(post)last_hold=now;empty=0;}else empty++;
            pn_device_input_event_t e={.kind=PN_DASYNC_TOUCH,.at=now,.count=touch.count,.x=lx,.y=ly,.valid=valid,.ending=ending};
            if((view&0xffffu)==PN_JUI_VIEW && touch.count==1 &&
               ((touch.points[0].event==1 && touch.points[1].active) || (touch.points[1].event==1 && touch.points[0].active)))e.count=2;
            if(!jump_sample(p,&jump,view,e,post) && post && (!in_key_strip || !touch.count)){
                if((view&0xffffu)==PN_DASYNC_WALLPAPER)send_at(p,&e,false,false,view);
                else send(p,&e,false,false);
            }
        }
#if defined(SC7A20H_AXIS_XYZ)
        // 体感翻页（实验性，默认关闭）：仅在阅读正文且用户显式开启时唤醒 SC7A20H 并以 50 Hz 采样，其余任何时刻保持掉电（~0.5 uA）。
        // Shake-to-turn (experimental, off by default): wake SC7A20H at 50 Hz only on active reading body when enabled; keep powered down otherwise.
        bool want_shake=body && view && gcopy.shake_turn!=0 && p->hardware && p->hardware->sensor_ready && p->hardware->sensor!=NULL;
        if(want_shake){
            if(!sensor_awake){
                sc7a20h_sensor_config_t cfg={.odr=SC7A20H_ODR_50,.fs=SC7A20H_FS_4G,.mode=SC7A20H_MODE_NORMAL,.osr=SC7A20H_OSR_OFF,.dlpf=SC7A20H_DLPF_OFF,.hpf=SC7A20H_HPF_OFF,.axis_mask=SC7A20H_AXIS_XYZ};
                read_pico_sensor_wake(p->hardware->sensor);
                (void)sc7a20h_apply_config(p->hardware->sensor,&cfg);
                pn_shake_turn_reset(&shake,now);
                sensor_awake=true;last_accel=0;
            }
            if(!last_accel || now-last_accel>=20u){
                last_accel=now;
                sc7a20h_sample_t sample={0};
                if(read_pico_accel_read(p->hardware->sensor,&sample)==ESP_OK &&
                   pn_shake_turn_feed(&shake,sample.x_mg,sample.y_mg,sample.z_mg,gcopy.shake_sensitivity,now)){
                    pn_device_input_event_t e={.kind=PN_DASYNC_ACTION,.at=now,.action=PN_APP_NEXT};
                    send(p,&e,true,false);
                }
            }
        }else if(sensor_awake && p->hardware && p->hardware->sensor){
            read_pico_sensor_sleep(p->hardware->sensor);
            sensor_awake=false;
        }
#endif
        // 触摸中、释放确认中或读错时10ms采样；开启体感翻页时按20ms（50Hz）轮询；完全空闲时等触摸INT，最多50ms兜底轮询。
        // Sample every 10 ms while touching/settling; 20 ms (50 Hz) when shake-to-turn is awake; otherwise wait for touch INT with 50 ms fallback.
        bool settling=empty<2 || last_x>=0;
        // 浅睡时GPIO边沿不能唤醒，改为30ms定时采样（醒着时边沿中断仍立即唤醒）。/ Edges cannot wake light sleep, so sample on a 30 ms timer (edges still wake at once while awake).
#if defined(SC7A20H_AXIS_XYZ)
        if(sensor_awake)vTaskDelay(pdMS_TO_TICKS(settling?10u:20u));
        else
#endif
        if(!settling && p->hardware->touch_ready && view && (p->touch_wake || pn_device_power_light_sleep()))(void)pn_device_touch_wake_wait(pn_device_power_light_sleep()?30u:50u);
        else vTaskDelay(pdMS_TO_TICKS(10));
    }
}
#endif
void pn_device_async_start(pn_device_async_t *p,read_pico_handle_t *hardware,pn_reader_present_fn panel,void (*idle)(uint64_t),void (*off)(void)){
    memset(p,0,sizeof *p);pn_async_init(&p->input);atomic_init(&p->preview_view,0);atomic_init(&p->preview_previous,0);atomic_init(&p->paused,false);atomic_init(&p->pause_request,0);atomic_init(&p->pause_ack,0);atomic_init(&p->body,false);atomic_init(&p->vertical_turn,false);atomic_init(&p->full_screen,false);atomic_init(&p->flags,0);atomic_init(&p->bar_rails,0);atomic_init(&p->gesture_seq,0);p->gestures=pn_gesture_prefs_default();atomic_init(&p->first_reader,false);p->hardware=hardware;p->panel=panel;p->idle=idle;p->off=off;
#ifdef ESP_PLATFORM
    p->display_queue=xQueueCreate(1,sizeof(display_t));p->display_done=xSemaphoreCreateBinary();
    TaskHandle_t display_handle=NULL;
    if(p->display_queue && p->display_done && xTaskCreatePinnedToCore(display_task,"pn-display",8192,p,5,&display_handle,0)==pdPASS){p->display_active=true;p->display_task_handle=display_handle;}
    if(!p->display_active){if(p->display_queue)vQueueDelete(p->display_queue);if(p->display_done)vSemaphoreDelete(p->display_done);p->display_queue=NULL;p->display_done=NULL;}
    p->touch_wake=hardware && hardware->touch_ready && pn_device_touch_wake_init();
    TaskHandle_t input_handle=NULL;
    if(xTaskCreatePinnedToCore(input_task,"pn-input",4096,p,6,&input_handle,0)==pdPASS){p->input_active=true;p->input_task_handle=input_handle;}
#endif
}
static pn_status_t receipt(pn_device_async_t *p,pn_status_t status,bool feedback){if(status==PN_OK && !feedback && !atomic_load(&p->body))p->revision++;return status;}
static pn_status_t submit(pn_device_async_t *p,const pn_frame_t *frame,pn_refresh_t profile,const pn_feedback_patch_t *patch,pn_status_t (*native)(void *),void *native_ctx){
    if(!p || (!native && (patch?!p->feedback:!p->panel)))return PN_UNSUPPORTED;
    pn_status_t cancel=pn_cancel_checkpoint();if(cancel!=PN_OK)return cancel;
#ifdef ESP_PLATFORM
    if(p->display_active){display_t job={.frame=frame,.profile=profile,.patch=patch,.native=native,.native_ctx=native_ctx};pn_profile_span_t span;
        pn_profile_begin(&span,NULL,"display.queue");bool queued=xQueueSend(p->display_queue,&job,pdMS_TO_TICKS(100))==pdTRUE;pn_profile_end(&span,queued?PN_OK:PN_BUSY);
        if(!queued)return PN_BUSY; // 队列交接前允许取消，扫描开始后等回执。/ Cancellation is allowed before handoff; once scanning starts, wait for its receipt.
        pn_profile_begin(&span,NULL,"display.wait");bool completed=false;
        // 扫描期间产品任务本会空等：在回执到达前做有界小步（为待确认页排下一页/预热字形），不碰被扫描的帧。
        // The product task would idle during the scan: do bounded steps (lay out/warm the page after the pending one) before the receipt, never touching the scanned frame.
        if(!patch && !native && p->overlap)for(unsigned steps=0;steps<256u && !completed;steps++){completed=xSemaphoreTake(p->display_done,0)==pdTRUE;if(!completed && p->overlap(p->overlap_ctx)!=PN_OK)break;}
        if(!completed)completed=wait_display_receipt(p);
        pn_status_t status=completed?p->display_result:PN_IO;pn_profile_end(&span,status);return receipt(p,status,patch!=NULL || native!=NULL);}
#endif
    pn_device_power_busy(PN_POWER_DISPLAY,true);pn_status_t status=native?native(native_ctx):patch?p->feedback(p->panel_ctx,patch):p->panel(NULL,frame,profile);pn_device_power_busy(PN_POWER_DISPLAY,false);
    return receipt(p,status,patch!=NULL || native!=NULL);
}
pn_status_t pn_device_async_present(pn_device_async_t *p,const pn_frame_t *frame,pn_refresh_t profile){return submit(p,frame,profile,NULL,NULL,NULL);}
pn_status_t pn_device_async_feedback(pn_device_async_t *p,const pn_feedback_patch_t *patch){if(!patch || (patch->settle?(patch->pressed || patch->frame.pixels!=NULL):!patch->frame.pixels))return PN_INVALID;return submit(p,NULL,PN_REFRESH_GL16,patch,NULL,NULL);}
pn_status_t pn_device_async_native(pn_device_async_t *p,pn_status_t (*native)(void *),void *ctx){if(!native)return PN_INVALID;return submit(p,NULL,PN_REFRESH_GL16,NULL,native,ctx);}
void pn_device_async_root_view(pn_device_async_t *p,uint32_t view,bool body,uint8_t flags,bool root){
    atomic_store(&p->flags,flags);atomic_store(&p->body,body);
    uint32_t previous=(uint32_t)atomic_load(&p->input.view);
    uint32_t next=view==PN_JUI_VIEW && (previous&0xffffu)==PN_JUI_VIEW?previous:(view&0xffffu)|(p->revision<<16);
    // 仅连续预览保留前一代；列表、换图及其他页面切断关联。/ Only adjacent preview redraws share Back. A list or another page ends the chain.
    uint32_t preview=view==PN_DASYNC_PREVIEW?next:0;
    uint32_t prior=atomic_load(&p->preview_view);
    // 列表显示失败时也要隔离旧预览输入。/ Separate preview inputs even if the list frame failed.
    if(prior && !preview && previous==next)next=(view&0xffffu)|(++p->revision<<16);
    if(preview!=prior){
        atomic_store(&p->preview_previous,preview && prior==previous?prior:0);
        atomic_store(&p->preview_view,preview);
    }
    pn_async_set_view(&p->input,next,root);
}
void pn_device_async_view(pn_device_async_t *p,uint32_t view,bool body,uint8_t flags){pn_device_async_root_view(p,view,body,flags,false);}
void pn_device_async_reader_mode(pn_device_async_t *p,bool vertical_turn,bool full_screen){if(!p)return;atomic_store(&p->vertical_turn,vertical_turn);atomic_store(&p->full_screen,full_screen);}
void pn_device_async_bar_rails(pn_device_async_t *p,bool vertical_layout,uint16_t left_bar,uint16_t right_bar){
    if(!p)return;
    unsigned packed=(vertical_layout?1u:0u)|(((unsigned)left_bar&0x3ffu)<<1)|(((unsigned)right_bar&0x3ffu)<<11);
    atomic_store(&p->bar_rails,packed);
}
void pn_device_async_gestures(pn_device_async_t *p,const pn_gesture_prefs_t *gestures){
    if(!p || !gestures)return;
    unsigned seq=atomic_load_explicit(&p->gesture_seq,memory_order_relaxed);
    atomic_store_explicit(&p->gesture_seq,seq+1u,memory_order_release);
    p->gestures=*gestures;
    atomic_store_explicit(&p->gesture_seq,seq+2u,memory_order_release);
}
pn_status_t pn_device_async_first_begin(pn_device_async_t *p,uint8_t flags){
    if(!p)return PN_INVALID;
    if(atomic_exchange(&p->first_reader,true))return PN_BUSY;
    pn_status_t status=pn_async_first_view(&p->input,15u|(p->revision<<16));
    if(status==PN_OK){atomic_store(&p->flags,flags);atomic_store(&p->body,true);}
    else atomic_store(&p->first_reader,false);
    return status;
}
void pn_device_async_first_complete(pn_device_async_t *p,bool success){
    if(!p)return;
    bool armed=atomic_load(&p->first_reader);
    if(armed && !success)pn_device_async_view(p,18,false,(uint8_t)atomic_load(&p->flags));
    pn_async_first_complete(&p->input,success && armed);atomic_store(&p->first_reader,false);
}
pn_status_t pn_device_async_take(pn_device_async_t *p,pn_device_input_event_t *event){pn_async_event_t e;pn_status_t status=pn_async_take(&p->input,&e);if(status==PN_OK){memcpy(event,e.payload,sizeof *event);
    bool root=event->kind==PN_DASYNC_TOUCH && event->valid && event->count==1 && pn_w_navigation_hit(event->x,event->y)>=0 && pn_async_root_current(&p->input,&e);
    if(e.view!=atomic_load(&p->input.view) && !root){
        // 仍走正常按下/抬起判定；过期的调整、应用和无效触点不得重放。/ Keep normal tap validation. Never replay stale edits, Apply or invalid contacts.
        if(e.view && e.view==atomic_load(&p->preview_previous)){
            if(event->kind==PN_DASYNC_TOUCH && event->valid && (!event->count || (event->count==1 && pn_w_settings_header_hit(event->x,event->y,false)==1)))return PN_OK;
            if(event->kind==PN_DASYNC_KEY && event->key==PN_KEY_2 && event->key_event==PN_KEY_LONG)return PN_OK;
        }
        if(!e.navigation || !e.urgent || (event->kind==PN_DASYNC_KEY && (e.view&0xffffu)==PN_DASYNC_WALLPAPER))return PN_CANCELLED;
    }
    }else if(status==PN_CANCELLED && e.pointer){*event=(pn_device_input_event_t){.kind=PN_DASYNC_TOUCH,.pointer=PN_JUI_POINTER_CANCEL};}
    return status;
}
bool pn_device_async_pause(pn_device_async_t *p,bool paused){
    if(paused)pn_async_set_root(&p->input,false);
    unsigned request=((atomic_load(&p->pause_request)+2u)&~1u)|(paused?1u:0u);atomic_store(&p->paused,paused);atomic_store(&p->pause_request,request);
#ifdef ESP_PLATFORM
    // 旧的true确认不能跨锁屏周期复用；恢复也等输入线程确认，避免下一次暂停读到旧回执。
    // Never reuse an old true acknowledgement across lock cycles; also acknowledge resume before another pause can begin.
    if(p->input_active){uint64_t end=now_ms()+300;while(atomic_load(&p->pause_ack)!=request && now_ms()<end)vTaskDelay(pdMS_TO_TICKS(5));return atomic_load(&p->pause_ack)==request;}
#endif
    atomic_store(&p->pause_ack,request);
    return true;
}
bool pn_device_async_off(pn_device_async_t *p){
#ifdef ESP_PLATFORM
    if(p->display_active){display_t job={.off=true};if(xQueueSend(p->display_queue,&job,pdMS_TO_TICKS(100))!=pdTRUE)return false;return wait_display_receipt(p) && p->display_result==PN_OK;}
#endif
    if(p->off)p->off();
    return true;
}
#ifdef ESP_PLATFORM
static int lock_touch_sample(void *ctx,int *x,int *y,bool *ending){
    cst836u_touch_t raw={0};
    if(cst836u_read(ctx,&raw)!=ESP_OK || pn_device_touch_normalize(&raw,ending)!=PN_OK)return -1;
    // 电容三键保留原始坐标，显示区域坐标映射到当前方向。/ Keep raw coords for capacitive keys and map display coords to active orientation.
    if(raw.y>=PN_KEY_AREA_TOP){*x=raw.x;*y=raw.y;}
    else pn_orient_map_touch(pn_ui_orientation(),raw.x,raw.y,x,y);
    return (int)raw.count;
}
static pn_status_t peripherals_suspend(void *ctx){pn_device_async_t *p=ctx;if(!pn_device_power_sleep_pins())return PN_IO;return pn_device_sleep_peripherals_suspend(p->hardware->touch_ready && !p->gestures.double_tap_wake && !p->gestures.middle_hold_wake?p->hardware->touch:NULL);}
static pn_status_t peripherals_resume(void *ctx){(void)ctx;return pn_device_sleep_peripherals_resume();}
#endif
bool pn_device_async_lock_touch(pn_device_async_t *p,pn_device_sleep_touch_t *touch){
#ifdef ESP_PLATFORM
    if(p && touch && atomic_load(&p->paused) && atomic_load(&p->pause_ack)==atomic_load(&p->pause_request) &&
       (p->gestures.double_tap_wake || p->gestures.middle_hold_wake) && p->hardware->touch_ready && p->hardware->touch){
        *touch=(pn_device_sleep_touch_t){.ctx=p->hardware->touch,.sample=lock_touch_sample,
            .double_tap=p->gestures.double_tap_wake,.middle_hold=p->gestures.middle_hold_wake,
            .irq=pn_device_touch_lock_irq,.low=pn_device_touch_lock_low};
        return true;
    }
#else
    (void)p;(void)touch;
#endif
    return false;
}
pn_status_t pn_device_async_peripherals(pn_device_async_t *p,bool suspended){
    if(!p || !atomic_load(&p->paused) || atomic_load(&p->pause_ack)!=atomic_load(&p->pause_request))return PN_BUSY;
#ifdef ESP_PLATFORM
    return pn_device_async_native(p,suspended?peripherals_suspend:peripherals_resume,p);
#else
    (void)suspended;return PN_OK;
#endif
}
void pn_device_async_bind_product(pn_device_async_t *p){
#ifdef ESP_PLATFORM
    if(p){
        if(!p->product_wake)p->product_wake=xSemaphoreCreateBinaryStatic(&product_wake_storage);
        p->product_task=xTaskGetCurrentTaskHandle();
    }
#else
    (void)p;
#endif
}
void pn_device_async_wait(pn_device_async_t *p,unsigned timeout_ms){
#ifdef ESP_PLATFORM
    if(p && p->product_wake)(void)xSemaphoreTake((SemaphoreHandle_t)p->product_wake,pdMS_TO_TICKS(timeout_ms));else vTaskDelay(pdMS_TO_TICKS(timeout_ms));
#else
    (void)p;(void)timeout_ms;
#endif
}
void pn_device_async_wake(pn_device_async_t *p){
#ifdef ESP_PLATFORM
    wake_product(p);
#else
    (void)p;
#endif
}
