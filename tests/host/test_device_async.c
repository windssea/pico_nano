/* SPDX-License-Identifier: Apache-2.0
 * 中文：运行实际IDF端口分支，用线程替身验证显示借用、独立输入与停止屏障。/ English: run the actual IDF port branch with thread stand-ins to verify frame borrowing, independent input and stop barriers. */
#include "device_power.h"
#include "device_pmu.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "device_sleep_peripherals.h"
#include "device_async.h"
#include "freertos/task.h"
#include "pn_input_prefs.h"
#include "pn_cancel.h"
#include "pn_shelf_view.h"
#include "pn_orientation.h"
#include "pn_tap.h"
#include "pn_widgets.h"
#include <assert.h>
#include <threads.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
typedef struct {mtx_t mutex;bool ready;size_t bytes;unsigned char data[64];} channel_t;
typedef struct {void (*run)(void *);void *ctx;thrd_t thread;} task_t;
static task_t tasks[2];static unsigned task_count,objects;
static atomic_bool stop,reject,entered,release_panel;
static atomic_uint count,x,y,touch_reads,off_calls;
static atomic_bool touch_ending;
static unsigned sleep_direction[49],sleep_pull[49],sleep_select[49];
static int sleep_pin_failure=-1;
static int touch_device;
static atomic_bool touch_parked;
static atomic_uint peripheral_parks,peripheral_restores;
esp_err_t gpio_sleep_set_direction(gpio_num_t pin,int mode){assert(pin>=0 && pin<49 && mode==GPIO_MODE_INPUT);sleep_direction[pin]++;return pin==sleep_pin_failure?ESP_FAIL:ESP_OK;}
esp_err_t gpio_sleep_set_pull_mode(gpio_num_t pin,gpio_pull_mode_t mode){assert(pin>=0 && pin<49);sleep_pull[pin]=mode;return ESP_OK;}
esp_err_t gpio_sleep_sel_en(gpio_num_t pin){assert(pin>=0 && pin<49);sleep_select[pin]++;return ESP_OK;}
pn_status_t pn_device_sleep_peripherals_suspend(void *touch){atomic_store(&touch_parked,touch==&touch_device);assert(pn_device_power_held(PN_POWER_DISPLAY));atomic_fetch_add(&peripheral_parks,1);return PN_OK;}
pn_status_t pn_device_sleep_peripherals_resume(void){assert(pn_device_power_held(PN_POWER_DISPLAY));atomic_fetch_add(&peripheral_restores,1);return PN_OK;}
int64_t esp_timer_get_time(void){struct timespec t;timespec_get(&t,TIME_UTC);return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;}
static uint64_t ms(void){return (uint64_t)esp_timer_get_time()/1000;}
void vTaskDelay(unsigned ticks){if(atomic_load(&stop))thrd_exit(0);struct timespec t={.tv_sec=ticks/1000,.tv_nsec=(long)(ticks%1000)*1000000};thrd_sleep(&t,NULL);}
static int task_entry(void *ctx){task_t *t=ctx;t->run(t->ctx);return 0;}
int xTaskCreatePinnedToCore(void (*run)(void *),const char *name,unsigned stack,void *ctx,unsigned priority,void *handle,int core){
 (void)handle;assert(core==0);assert((!strcmp(name,"pn-input") && priority==6 && stack==4096) || (!strcmp(name,"pn-display") && priority==5 && stack==8192));if(atomic_load(&reject))return 0;
 assert(task_count<2);task_t *t=&tasks[task_count++];*t=(task_t){.run=run,.ctx=ctx};assert(thrd_create(&t->thread,task_entry,t)==thrd_success);return 1;
}
static channel_t *channel(size_t bytes){channel_t *c=calloc(1,sizeof *c);assert(c && bytes<=sizeof c->data);assert(mtx_init(&c->mutex,mtx_plain)==thrd_success);c->bytes=bytes;objects++;return c;}
void *xQueueCreate(unsigned length,size_t bytes){assert(length==1);return channel(bytes);}
void *xSemaphoreCreateBinary(void){return channel(0);}
int xQueueSend(void *ctx,const void *value,unsigned timeout){channel_t *c=ctx;uint64_t end=ms()+timeout;do{mtx_lock(&c->mutex);bool room=!c->ready;if(room){if(c->bytes)memcpy(c->data,value,c->bytes);c->ready=true;}mtx_unlock(&c->mutex);if(room)return 1;vTaskDelay(1);}while(ms()<end);return 0;}
int xQueueReceive(void *ctx,void *out,unsigned timeout){channel_t *c=ctx;uint64_t end=ms()+timeout;do{mtx_lock(&c->mutex);bool have=c->ready;if(have){if(c->bytes)memcpy(out,c->data,c->bytes);c->ready=false;}mtx_unlock(&c->mutex);if(have)return 1;vTaskDelay(1);}while(ms()<end);return 0;}
static mtx_t *pmu_mutex;
static StaticSemaphore_t *wake_sem;
static atomic_uint wake_gives;
static atomic_bool wake_pending;
void *xSemaphoreCreateMutexStatic(mtx_t *m){
    assert(!pmu_mutex && mtx_init(m,mtx_plain)==thrd_success);
    return pmu_mutex=m;
}
void *xSemaphoreCreateBinaryStatic(StaticSemaphore_t *s){
    assert(!wake_sem && mtx_init(s,mtx_plain)==thrd_success);
    atomic_store(&wake_pending,false);
    return wake_sem=s;
}
int xSemaphoreTake(void *ctx,unsigned timeout){
    if(ctx==pmu_mutex)return mtx_lock(pmu_mutex)==thrd_success;
    if(ctx==wake_sem){
        uint64_t end=ms()+timeout;
        do{if(atomic_exchange(&wake_pending,false))return 1;vTaskDelay(1);}while(ms()<end);
        return 0;
    }
    return xQueueReceive(ctx,NULL,timeout);
}
int xSemaphoreGive(void *ctx){
    if(ctx==pmu_mutex)return mtx_unlock(pmu_mutex)==thrd_success;
    if(ctx==wake_sem){atomic_store(&wake_pending,true);atomic_fetch_add(&wake_gives,1);return 1;}
    return xQueueSend(ctx,NULL,100);
}
void vQueueDelete(void *ctx){channel_t *c=ctx;mtx_destroy(&c->mutex);free(c);objects--;}
void vSemaphoreDelete(void *ctx){vQueueDelete(ctx);}
// 取键可改写共享快照，在轮询与复制之间主动让出 CPU。/ Yield between poll and copy while key reads overwrite the snapshot.
static pmu_snapshot_t shared;
bool read_pico_pmu_take_key_short(void){shared.generation=0;return false;}
esp_err_t read_pico_pmu_poll(void){shared.generation=123;thrd_yield();return ESP_OK;}
const pmu_snapshot_t *read_pico_pmu_get(void){return &shared;}
static int key_loop(void *unused){
    (void)unused;
    for(int i=0;i<5000;i++)assert(!pn_device_pmu_take_key_short());
    return 0;
}
esp_err_t cst836u_read(void *ctx,cst836u_touch_t *touch){(void)ctx;atomic_fetch_add(&touch_reads,1);bool up=atomic_load(&touch_ending);*touch=(cst836u_touch_t){.count=atomic_load(&count),.x=atomic_load(&x),.y=atomic_load(&y)};
 for(unsigned i=0;i<touch->count && i<CST836U_MAX_POINTS;i++){touch->points[i]=(cst836u_point_t){.id=i,.event=up?1:2,.active=!up,.x=touch->x,.y=touch->y};}
 touch->touched=touch->count && !up;return ESP_OK;}
// 触摸INT不可用：输入任务回到10ms轮询；通知替身记录投递。/ Touch INT unavailable: the input task falls back to 10 ms polling; the notification double counts submissions.
static atomic_uint notified;
bool pn_device_touch_lock_low(void){return false;}
bool pn_device_touch_lock_irq(bool armed){(void)armed;return true;}
bool pn_device_touch_wake_init(void){return false;}
bool pn_device_touch_wake_wait(unsigned timeout_ms){vTaskDelay(timeout_ms);return false;}
void xTaskNotifyGive(TaskHandle_t task){(void)task;atomic_fetch_add(&notified,1);}
unsigned ulTaskNotifyTake(int clear,unsigned ticks){(void)clear;vTaskDelay(ticks);return 0;}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return (TaskHandle_t)&notified;}
static atomic_uint overlap_calls;
static atomic_bool release_feedback,fail_feedback;
static pn_feedback_patch_t feedback_patch;
static pn_status_t feedback_panel(void *ctx,const pn_feedback_patch_t *p){
 (void)ctx;assert(p==&feedback_patch && pn_device_power_held(PN_POWER_DISPLAY));if(p->settle)assert(!p->frame.pixels && p->box.y==128 && p->box.height==192);else assert(pn_frame_get(&p->frame,0,0)==5);atomic_store(&entered,true);
 while(!atomic_load(&release_feedback))vTaskDelay(1);
 if(p->settle)assert(!p->frame.pixels);else assert(pn_frame_get(&p->frame,0,0)==5);return atomic_load(&fail_feedback)?PN_IO:PN_OK;
}
static int present_feedback(void *ctx){assert(pn_device_async_feedback(ctx,&feedback_patch)==PN_OK);return 0;}
// 扫描等待期间被调用：前3次报告有工作，之后空闲。/ Called while awaiting the scan: report work three times, then idle.
static pn_status_t count_overlap(void *ctx){(void)ctx;return atomic_fetch_add(&overlap_calls,1)<3u?PN_OK:PN_EMPTY;}
static void idle(uint64_t now){(void)now;}
static void off(void){atomic_fetch_add(&off_calls,1);}
static pn_status_t panel(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){(void)ctx;(void)profile;assert(pn_frame_get(frame,0,0)==7);assert(pn_device_power_held(PN_POWER_DISPLAY));atomic_store(&entered,true);while(!atomic_load(&release_panel))vTaskDelay(1);assert(pn_frame_get(frame,0,0)==7);return PN_OK;}
static int present(void *ctx){pn_device_async_t *p=ctx;uint8_t pixels[2]={0x77,0x77};pn_frame_t frame;assert(pn_frame_bind(&frame,pixels,sizeof pixels,2,2));assert(pn_device_async_present(p,&frame,PN_REFRESH_GL16)==PN_OK);return 0;}
static void wait_entered(void){uint64_t end=ms()+1000;while(!atomic_load(&entered) && ms()<end)vTaskDelay(1);assert(atomic_load(&entered));}
typedef struct {pn_device_async_t *port;thrd_t owner;uint64_t token;pn_status_t result;} native_job_t; ///< 借用的不可变队列参数 / Borrowed immutable queue arguments
static atomic_uint native_calls;
static atomic_bool release_native,fail_native;
static pn_status_t native_scan(void *ctx){native_job_t *job=ctx;assert(job->token==UINT64_C(0x1122334455667788) && !thrd_equal(thrd_current(),job->owner) && pn_device_power_held(PN_POWER_DISPLAY));atomic_fetch_add(&native_calls,1);atomic_store(&entered,true);while(!atomic_load(&release_native))vTaskDelay(1);assert(job->token==UINT64_C(0x1122334455667788));return atomic_load(&fail_native)?PN_IO:PN_OK;}
static int native_present(void *ctx){native_job_t *job=ctx;job->owner=thrd_current();job->result=pn_device_async_native(job->port,native_scan,job);return 0;}
static bool cancelled(void *ctx){(void)ctx;return true;}
static pn_device_input_event_t take_jump(pn_device_async_t *port,pn_jui_pointer_t phase){
    pn_device_input_event_t event={0};uint64_t deadline=ms()+1000;
    do{
        if(pn_device_async_take(port,&event)==PN_OK && event.pointer){
            assert(event.pointer==phase);return event;
        }
        vTaskDelay(1);
    }while(ms()<deadline);
    assert(false);return event;
}
static void test_jump_input(pn_device_async_t *port){
    pn_device_async_view(port,PN_JUI_VIEW,false,0);
    uint32_t panel=(uint32_t)atomic_load(&port->input.view);
    vTaskDelay(35);pn_device_input_event_t event;
    while(pn_device_async_take(port,&event)!=PN_EMPTY){}
    // 独立控制队列已满且显示在途时仍保留边沿。/ Preserve contact edges while ordinary controls are full and a display is in flight.
    pn_async_event_t filler={.bytes=sizeof event,.view=panel};
    for(unsigned i=0;i<PN_ASYNC_CONTROLS;i++)assert(pn_async_send(&port->input,&filler)==PN_OK);
    atomic_store(&entered,false);atomic_store(&release_panel,false);thrd_t foreground;
    assert(thrd_create(&foreground,present,port)==thrd_success);wait_entered();
    atomic_store(&x,44);atomic_store(&y,528);atomic_store(&count,1);vTaskDelay(35);
    for(unsigned i=0;i<28;i++){atomic_store(&x,60+18*i);vTaskDelay(11);}
    atomic_store(&x,600);atomic_store(&touch_ending,true);vTaskDelay(35);
    atomic_store(&count,0);atomic_store(&touch_ending,false);vTaskDelay(20);
    atomic_store(&x,440);atomic_store(&y,690);atomic_store(&count,1);vTaskDelay(25);atomic_store(&count,0);vTaskDelay(25);
    atomic_store(&release_panel,true);thrd_join(foreground,NULL);
    pn_device_async_view(port,PN_JUI_VIEW,false,0);assert(atomic_load(&port->input.view)==panel);
    pn_jump_ui_t ui={.active=true,.maximum=100,.sections=781};
    event=take_jump(port,PN_JUI_POINTER_START);
    assert(pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,false)<0 && ui.dragging && ui.draft==0 && ui.preview==2);
    event=take_jump(port,PN_JUI_POINTER_MOVE);
    assert(event.x>=528 && pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,false)<0 && ui.draft==0);
    event=take_jump(port,PN_JUI_POINTER_END);
    assert(event.ending && event.x==600 && pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,true)==PN_JUI_PERCENT+92 && ui.draft==92);
    event=take_jump(port,PN_JUI_POINTER_START);assert(pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,false)<0);
    event=take_jump(port,PN_JUI_POINTER_END);assert(!event.ending && pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,true)==PN_JUI_STEP+2);
    unsigned ordinary=0;
    while(pn_device_async_take(port,&event)==PN_OK){assert(!event.pointer);ordinary++;}
    assert(ordinary==PN_ASYNC_CONTROLS);
    for(unsigned multi=0;multi<2;multi++){
        atomic_store(&x,320);atomic_store(&y,528);atomic_store(&count,1);
        event=take_jump(port,PN_JUI_POINTER_START);(void)pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,false);assert(ui.dragging);
        if(multi)atomic_store(&count,2);else atomic_store(&y,573);
        event=take_jump(port,PN_JUI_POINTER_CANCEL);(void)pn_jump_ui_pointer(&ui,event.pointer,0,0,false);
        atomic_store(&count,1);atomic_store(&y,528);vTaskDelay(24);atomic_store(&count,0);vTaskDelay(24);
        assert(!ui.dragging && ui.draft==92 && pn_device_async_take(port,&event)==PN_EMPTY);
    }
    atomic_store(&x,466);atomic_store(&count,1);event=take_jump(port,PN_JUI_POINTER_START);
    (void)pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,false);
    atomic_store(&x,470);vTaskDelay(25);atomic_store(&count,0);
    event=take_jump(port,PN_JUI_POINTER_END);
    assert(!event.ending && event.x==470 && pn_jump_ui_pointer(&ui,event.pointer,event.x,event.y,true)==PN_JUI_PERCENT+71);
    atomic_store(&count,1);vTaskDelay(25);pn_device_async_view(port,17,false,0);
    atomic_store(&count,0);vTaskDelay(25);
    while(pn_device_async_take(port,&event)!=PN_EMPTY)assert(!event.pointer);
    puts("Jump input: full mailbox, merged motion, two contacts in flight, explicit/zero endpoints, exit, multitouch and stale cleanup");
}
// 两次显示回执之间采到返回，处理时仍属于同一预览。/ Back sampled between receipts still belongs to the same preview.
static void preview_back(void){
    for(int orientation=0;orientation<PN_ORIENT_COUNT;orientation++){
        pn_ui_set_orientation(orientation);
        int x=70,y=orientation==PN_ORIENT_PORTRAIT?90:40;
        if(orientation==PN_ORIENT_LANDSCAPE_R)pn_orient_map_touch(orientation,643,70,&x,&y);
        if(orientation==PN_ORIENT_LANDSCAPE_L)pn_orient_map_touch(orientation,40,1145,&x,&y);
        assert(x==70 && y==(orientation==PN_ORIENT_PORTRAIT?90:40) && pn_w_settings_header_hit(x,y,false)==1);
        pn_device_async_t port={0};pn_async_init(&port.input);
        port.revision=26;pn_device_async_view(&port,PN_DASYNC_PREVIEW,false,0);
        pn_async_event_t e={.view=atomic_load(&port.input.view),.bytes=sizeof(pn_device_input_event_t)};
        for(int i=0;i<4;i++){
            pn_device_input_event_t sample={.kind=PN_DASYNC_TOUCH,.valid=true,.count=i<2,.x=x,.y=y};
            memcpy(e.payload,&sample,sizeof sample);assert(pn_async_send(&port.input,&e)==PN_OK);
        }
        port.revision+=2;pn_device_async_view(&port,PN_DASYNC_PREVIEW,false,0);
        pn_tap_t tap={0};int selected=-1;
        for(int i=0;i<4;i++){
            pn_device_input_event_t sample;
            assert(pn_device_async_take(&port,&sample)==PN_OK);
            assert(pn_tap_feed(&tap,sample.count,pn_w_settings_header_hit(sample.x,sample.y,false),sample.valid,&selected)==(i==3));
        }
        assert(selected==1);
        // 旧应用、多指和短按无效；长按返回仅在本预览有效。/ Reject old Apply, multitouch and short presses. Long Back belongs to this preview only.
        pn_device_input_event_t sample={.kind=PN_DASYNC_TOUCH,.valid=true,.count=1,.x=500,.y=560};
        for(int i=0;i<6;i++){
            if(i==1){sample.x=x;sample.y=y;sample.count=2;}
            if(i==2)sample=(pn_device_input_event_t){.kind=PN_DASYNC_KEY,.key=PN_KEY_2,.key_event=PN_KEY_SHORT};
            if(i==3)sample.key_event=PN_KEY_LONG;
            if(i==4)pn_device_async_view(&port,PN_DASYNC_WALLPAPER,false,0);
            if(i==5){port.revision++;pn_device_async_view(&port,PN_DASYNC_PREVIEW,false,0);}
            memcpy(e.payload,&sample,sizeof sample);assert(pn_async_send(&port.input,&e)==PN_OK);
            assert(pn_device_async_take(&port,&sample)==(i==3?PN_OK:PN_CANCELLED));
        }
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
}
int main(void){
    assert(pn_device_pmu_init());
    thrd_t concurrent;assert(thrd_create(&concurrent,key_loop,NULL)==thrd_success);
    for(int i=0;i<5000;i++){
        pmu_snapshot_t snap;
        assert(pn_device_pmu_poll_copy(&snap)==ESP_OK && snap.generation==123);
    }
    assert(thrd_join(concurrent,NULL)==thrd_success);
 preview_back();
 bool ending=false;cst836u_touch_t raw={.count=1,.x=550,.y=650,.points={{.id=0,.event=1,.x=150,.y=650}}};
 assert(pn_device_touch_normalize(&raw,&ending)==PN_OK && !raw.count && ending && raw.x==150 && raw.y==650 && !raw.touched);
 raw=(cst836u_touch_t){.count=2,.points={{.id=0,.event=1,.x=100,.y=200},{.id=1,.event=2,.active=true,.x=400,.y=600}}};
 assert(pn_device_touch_normalize(&raw,&ending)==PN_OK && raw.count==1 && !ending && raw.x==400 && raw.y==600 && raw.touched);
 raw=(cst836u_touch_t){.count=0,.points={{.id=0,.event=1,.x=150,.y=650}}};assert(pn_device_touch_normalize(&raw,&ending)==PN_OK && ending && !raw.count);
 raw=(cst836u_touch_t){.count=0,.points={{0},{.id=1,.event=1,.x=550,.y=650}}};assert(pn_device_touch_normalize(&raw,&ending)==PN_OK && !ending && !raw.count);
 raw.count=3;assert(pn_device_touch_normalize(&raw,&ending)==PN_INVALID && !ending);
 raw=(cst836u_touch_t){.count=1,.points={{.id=15,.event=3}}};assert(pn_device_touch_normalize(&raw,&ending)==PN_OK && !raw.count && !ending);
 raw=(cst836u_touch_t){.count=2,.points={{.id=15,.event=3},{.id=1,.event=2,.active=true,.x=400,.y=600}}};assert(pn_device_touch_normalize(&raw,&ending)==PN_OK && raw.count==1 && raw.x==400 && raw.y==600);
 raw=(cst836u_touch_t){.count=1,.points={{.id=15,.event=3,.active=true}}};assert(pn_device_touch_normalize(&raw,&ending)==PN_INVALID);
 read_pico_handle_t hw={.touch_ready=true,.touch=&touch_device};pn_device_async_t p;atomic_store(&reject,true);pn_device_async_start(&p,&hw,panel,idle,off);assert(!p.input_active && !p.display_active && !objects && !task_count);
 atomic_store(&reject,false);pn_device_async_start(&p,&hw,panel,idle,off);assert(p.input_active && p.display_active && objects==2 && task_count==2 && !p.touch_wake);pn_device_async_bind_product(&p);assert(p.product_task);pn_device_async_view(&p,15,true,0);vTaskDelay(35);
 p.overlap=count_overlap;thrd_t foreground;assert(thrd_create(&foreground,present,&p)==thrd_success);wait_entered();atomic_store(&x,342);atomic_store(&y,500);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);
 pn_device_input_event_t e;bool action=false;uint64_t end=ms()+1000;while(ms()<end && !action){if(pn_device_async_take(&p,&e)==PN_OK && e.kind==PN_DASYNC_ACTION){assert(e.action==PN_APP_NEXT);action=true;}else vTaskDelay(1);}assert(action && atomic_load(&entered) && !atomic_load(&release_panel) && atomic_load(&wake_gives)>0 && atomic_load(&notified)==0); // 输入投递走独立二值信号量，绝不占用任务通知槽 0 / Input wakes via dedicated binary semaphore without touching task notification slot 0
 atomic_store(&release_panel,true);thrd_join(foreground,NULL);assert(atomic_load(&overlap_calls)>=1 && atomic_load(&overlap_calls)<=4); // 有工作时继续，空闲后转为阻塞等待 / Continue while work remains, then block
 assert(!pn_device_power_held(PN_POWER_DISPLAY)); // 扫描期间持最高频锁，结束释放。/ The max lock is held during the scan and released afterwards.
 assert(pn_device_async_off(&p) && atomic_load(&off_calls)==1);
 // 中键按住跨越裁切回执，仅发出一次长按返回。/ A middle-key hold crossing the crop receipt emits one long Back.
 pn_device_async_view(&p,PN_DASYNC_PREVIEW,false,0);
 atomic_store(&x,240);atomic_store(&y,1300);atomic_store(&count,1);
 unsigned sampled=atomic_load(&touch_reads);end=ms()+1000;
 while(atomic_load(&touch_reads)<sampled+3 && ms()<end)vTaskDelay(1);
 assert(atomic_load(&touch_reads)>=sampled+3);
 p.revision+=2;pn_device_async_view(&p,PN_DASYNC_PREVIEW,false,0);
 bool back=false;end=ms()+1000;
 while(ms()<end && !back){
     if(pn_device_async_take(&p,&e)==PN_OK && e.kind==PN_DASYNC_KEY){
         assert(e.key==PN_KEY_2 && e.key_event==PN_KEY_LONG);back=true;
     }else vTaskDelay(1);
 }
 assert(back);atomic_store(&count,0);
 // 真正输入线程必须把占槽的UP发成两次空样本，并带最后坐标；不依赖SDL人为补释放。
 // The real input thread must emit two empty samples for a slotted UP, carrying its endpoint without SDL-synthesized releases.
 pn_device_async_view(&p,17,false,0);vTaskDelay(30);while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 atomic_store(&x,550);atomic_store(&y,650);atomic_store(&count,1);vTaskDelay(35);
 pn_shelf_gesture_t gesture={0};int command=-1;bool pressed=false;
 while(pn_device_async_take(&p,&e)!=PN_EMPTY)if(e.kind==PN_DASYNC_TOUCH && e.count==1){(void)pn_shelf_gesture_feed(&gesture,true,true,e.count,e.x,e.y,e.valid,0,e.at,&command);pressed=true;}
 assert(pressed && gesture.down);atomic_store(&x,150);atomic_store(&touch_ending,true);vTaskDelay(35);
 unsigned up_samples=0;while(pn_device_async_take(&p,&e)!=PN_EMPTY)if(e.kind==PN_DASYNC_TOUCH){
     assert(!e.count && e.ending && e.x==150 && e.valid);up_samples++;
     if(gesture.down && !gesture.empty)(void)pn_shelf_gesture_feed(&gesture,true,true,1,e.x,e.y,true,0,e.at,&command);
     (void)pn_shelf_gesture_feed(&gesture,true,true,e.count,e.x,e.y,e.valid,-1,e.at,&command);
 }
 assert(up_samples==2 && command==PN_SHELF_NEXT && !gesture.down);atomic_store(&count,0);atomic_store(&touch_ending,false);vTaskDelay(30);
 pn_device_async_view(&p,15,true,0);vTaskDelay(30);while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 // 阅读正文快速左边缘内滑：硬件占槽 UP 携带终点坐标，输入线程必须保留位移并只触发一次绑定动作。
 // Reading-body quick left-edge inward swipe: slotted hardware UP carries the endpoint; the input task preserves displacement and fires the bound action once.
 {
     pn_gesture_prefs_t eg=pn_gesture_prefs_default();
     eg.slots[PN_GSLOT_LEFT_EDGE_IN]=PN_GACT_BOOKMARK;
     pn_device_async_gestures(&p,&eg);
     atomic_store(&x,20);atomic_store(&y,700);atomic_store(&count,1);vTaskDelay(35);
     atomic_store(&x,160);atomic_store(&touch_ending,true);vTaskDelay(45);
     atomic_store(&count,0);atomic_store(&touch_ending,false);vTaskDelay(30);
     unsigned hits=0;
     while(pn_device_async_take(&p,&e)!=PN_EMPTY){
         if(e.kind==PN_DASYNC_ACTION){assert(e.action==PN_APP_BOOKMARK);hits++;}
     }
     assert(hits==1);
     pn_gesture_prefs_t def_g=pn_gesture_prefs_default();
     pn_device_async_gestures(&p,&def_g);
 }
 // 关闭三键翻页仍保留中键工具，左右键不发阅读动作。/ Disabling key turns retains middle-key tools and suppresses left/right reader keys.
 {pn_gesture_prefs_t off_k=pn_gesture_prefs_default();off_k.key_map=PN_KEY_MAP_OFF;pn_device_async_gestures(&p,&off_k);}
 pn_device_async_view(&p,15,true,0);atomic_store(&x,240);atomic_store(&y,1300);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);bool middle=false;end=ms()+1000;
 while(ms()<end && !middle){if(pn_device_async_take(&p,&e)==PN_OK && e.kind==PN_DASYNC_KEY){assert(e.key==PN_KEY_2 && e.key_event==PN_KEY_SHORT);middle=true;}else vTaskDelay(1);}assert(middle);
 atomic_store(&x,80);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(40);while(pn_device_async_take(&p,&e)!=PN_EMPTY)assert(e.kind!=PN_DASYNC_KEY || e.key!=PN_KEY_1);
 {pn_gesture_prefs_t def_k=pn_gesture_prefs_default();pn_device_async_gestures(&p,&def_k);}
 assert(pn_device_async_peripherals(&p,true)==PN_BUSY);
 assert(pn_device_async_pause(&p,true));unsigned reads=atomic_load(&touch_reads);vTaskDelay(25);assert(atomic_load(&touch_reads)==reads);
 pn_device_sleep_touch_t wake_touch;
 assert(!pn_device_async_lock_touch(&p,&wake_touch));
 assert(pn_device_async_peripherals(&p,true)==PN_OK && atomic_load(&peripheral_parks)==1 && atomic_load(&touch_parked));
 assert(pn_device_async_peripherals(&p,false)==PN_OK && atomic_load(&peripheral_restores)==1 && atomic_load(&touch_reads)==reads);
 const unsigned down[]={2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,21,38,45,46,47,48},up[]={39,40,41,42,43,44};
 for(unsigned i=0;i<sizeof down/sizeof *down;i++)assert(sleep_direction[down[i]] && sleep_select[down[i]] && sleep_pull[down[i]]==GPIO_PULLDOWN_ONLY);
 for(unsigned i=0;i<sizeof up/sizeof *up;i++)assert(sleep_direction[up[i]] && sleep_select[up[i]] && sleep_pull[up[i]]==GPIO_PULLUP_ONLY);
 for(unsigned pin=0;pin<49;pin++)if(!sleep_pull[pin])assert(!sleep_direction[pin] && !sleep_select[pin]);
 sleep_pin_failure=38;assert(pn_device_async_peripherals(&p,true)==PN_IO && atomic_load(&peripheral_parks)==1);sleep_pin_failure=-1;
 // 开关仅决定是否停车触控。硬件采样须在输入任务交接后进行。/ The switch controls touch parking; only sample hardware after the input handoff.
 pn_gesture_prefs_t opted=pn_gesture_prefs_default();opted.double_tap_wake=1;
 pn_device_async_gestures(&p,&opted);
 assert(pn_device_async_lock_touch(&p,&wake_touch) && wake_touch.ctx==hw.touch);
 assert(pn_device_async_peripherals(&p,true)==PN_OK && !atomic_load(&touch_parked));
 assert(pn_device_async_peripherals(&p,false)==PN_OK);
 assert(pn_device_async_pause(&p,false));vTaskDelay(25);assert(atomic_load(&touch_reads)>reads);
 assert(!pn_device_async_lock_touch(&p,&wake_touch));
 // 不留恢复间隔地反复交接，旧代次确认不能充当新暂停成功。/ Repeat handoffs without a resume gap; old acknowledgements cannot satisfy a new pause.
 for(unsigned i=0;i<64;i++){assert(pn_device_async_pause(&p,true));assert(atomic_load(&p.pause_ack)==atomic_load(&p.pause_request));reads=atomic_load(&touch_reads);vTaskDelay(2);assert(atomic_load(&touch_reads)==reads);assert(pn_device_async_pause(&p,false));assert(atomic_load(&p.pause_ack)==atomic_load(&p.pause_request));}
 pn_device_async_t stale_port={.input_active=true};atomic_init(&stale_port.pause_ack,1);assert(!pn_device_async_pause(&stale_port,true));
 // 开书中的返回键必须保留取消语义，不能在正文/书架恢复后变成翻页或确认。/ Back during opening must retain cancellation semantics after the body/shelf context changes.
 while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 pn_device_async_view(&p,18,false,0);pn_async_block_controls(&p.input,true);
 atomic_store(&x,80);atomic_store(&y,1300);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);
 bool opening_back=false;end=ms()+1000;
 while(ms()<end && !opening_back){if(pn_device_async_take(&p,&e)==PN_OK && e.key_event==PN_KEY_SHORT && e.key==PN_KEY_1){assert(e.kind==PN_DASYNC_OPEN_CANCEL);opening_back=true;}else vTaskDelay(1);}assert(opening_back);
 pn_async_block_controls(&p.input,false);
 // 首屏前的旧按压不能变成翻页；新点按只保留一个，确认不换view或重复交付。 / A pre-first-page press cannot turn; hold only one fresh tap and confirm without a view change or duplicate delivery.
 atomic_store(&x,600);atomic_store(&y,500);atomic_store(&count,1);vTaskDelay(35);pn_async_block_controls(&p.input,true);pn_device_async_view(&p,18,false,0);
 assert(pn_device_async_first_begin(&p,0)==PN_OK);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);
 atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);
 atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);
 assert(pn_device_async_take(&p,&e)==PN_EMPTY);uint32_t first_view=(uint32_t)atomic_load(&p.input.view);pn_device_async_first_complete(&p,true);pn_device_async_view(&p,15,true,0);assert(atomic_load(&p.input.view)==first_view);
 assert(pn_device_async_take(&p,&e)==PN_OK && e.kind==PN_DASYNC_ACTION && e.action==PN_APP_NEXT);assert(pn_device_async_take(&p,&e)==PN_EMPTY);
 // 新手势跨确认时保留识别状态，抬起只提交一次；首屏显示失败不交付暂存翻页。 / A fresh gesture spanning confirmation retains its state and commits once on release; failed first display never releases the hold.
 pn_async_block_controls(&p.input,true);pn_device_async_view(&p,18,false,0);assert(pn_device_async_first_begin(&p,0)==PN_OK);vTaskDelay(35);atomic_store(&count,1);vTaskDelay(35);pn_device_async_first_complete(&p,true);pn_device_async_view(&p,15,true,0);atomic_store(&count,0);vTaskDelay(35);
 unsigned first_turns=0;while(pn_device_async_take(&p,&e)!=PN_EMPTY)if(e.kind==PN_DASYNC_ACTION){assert(e.action==PN_APP_NEXT);first_turns++;}assert(first_turns==1);
 // 右键在确认前或跨确认释放均只翻一页；跨确认的左键仍返回而非上一页。 / Right released before or across confirmation turns once; Left spanning confirmation stays Back instead of Previous.
 for(unsigned crossing=0;crossing<3;crossing++){
  pn_async_block_controls(&p.input,true);pn_device_async_view(&p,18,false,0);assert(pn_device_async_first_begin(&p,0)==PN_OK);vTaskDelay(35);
  atomic_store(&x,crossing==2?80:400);atomic_store(&y,1300);atomic_store(&count,1);vTaskDelay(35);
  if(crossing){pn_device_async_first_complete(&p,true);}
  atomic_store(&count,0);vTaskDelay(35);if(!crossing){pn_device_async_first_complete(&p,true);}
  unsigned actions=0;while(pn_device_async_take(&p,&e)!=PN_EMPTY){if(e.kind==PN_DASYNC_ACTION){assert(crossing<2 && e.action==PN_APP_NEXT);actions++;}if(e.kind==PN_DASYNC_OPEN_CANCEL){assert(crossing==2 && e.key==PN_KEY_1);actions++;}}assert(actions==1);
 }
 atomic_store(&x,600);atomic_store(&y,500);
 pn_async_block_controls(&p.input,true);pn_device_async_view(&p,18,false,0);assert(pn_device_async_first_begin(&p,0)==PN_OK);vTaskDelay(35);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);pn_device_async_first_complete(&p,false);assert(pn_device_async_take(&p,&e)==PN_EMPTY);
 // 反馈等待期间真实输入继续投递；反馈回执不让这次按压的释放过期，不运行阅读预热。
 // Real input continues during feedback; its receipt preserves this press's release and never runs reader warming.
 while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 pn_device_async_view(&p,8,false,0);vTaskDelay(35);while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 unsigned revision=p.revision,overlaps=atomic_load(&overlap_calls);uint8_t local[128];memset(local,0x55,sizeof local);
 feedback_patch=(pn_feedback_patch_t){.box={32,190,16,16},.view=atomic_load(&p.input.view),.hit=42,.pressed=true};assert(pn_frame_bind(&feedback_patch.frame,local,sizeof local,16,16));
 assert(pn_device_async_feedback(&p,&feedback_patch)==PN_UNSUPPORTED);p.feedback=feedback_panel;atomic_store(&entered,false);
 assert(thrd_create(&foreground,present_feedback,&p)==thrd_success);wait_entered();atomic_store(&x,100);atomic_store(&y,220);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);
 atomic_store(&release_feedback,true);thrd_join(foreground,NULL);assert(p.revision==revision && atomic_load(&overlap_calls)==overlaps);pn_device_async_view(&p,8,false,0);
 unsigned releases=0;while(pn_device_async_take(&p,&e)!=PN_EMPTY){assert(e.valid);if(e.kind==PN_DASYNC_TOUCH && !e.count)releases++;}assert(releases==2);
 atomic_store(&fail_feedback,true);assert(pn_device_async_feedback(&p,&feedback_patch)==PN_IO && p.revision==revision);atomic_store(&fail_feedback,false);
 feedback_patch=(pn_feedback_patch_t){.box={0,128,684,192},.settle=true};atomic_store(&release_feedback,false);atomic_store(&entered,false);
 assert(thrd_create(&foreground,present_feedback,&p)==thrd_success);wait_entered();atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);atomic_store(&release_feedback,true);thrd_join(foreground,NULL);
 assert(p.revision==revision && atomic_load(&overlap_calls)==overlaps);pn_device_async_view(&p,8,false,0);releases=0;
 while(pn_device_async_take(&p,&e)!=PN_EMPTY){assert(e.valid);if(e.kind==PN_DASYNC_TOUCH && !e.count)releases++;}assert(releases==2);
 feedback_patch.pressed=true;assert(pn_device_async_feedback(&p,&feedback_patch)==PN_INVALID);feedback_patch.pressed=false;
 // 原生逐相队列借用直到真实回执；等待中输入继续，代次和阅读重叠都不变化。
 // Native phase jobs retain their borrow until the real receipt; input continues without changing revisions or running reader overlap.
 native_job_t job={.port=&p,.token=UINT64_C(0x1122334455667788)};atomic_store(&entered,false);pn_device_async_view(&p,8,false,0);vTaskDelay(35);while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 assert(thrd_create(&foreground,native_present,&job)==thrd_success);wait_entered();atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);assert(!atomic_load(&release_native) && pn_device_power_held(PN_POWER_DISPLAY));atomic_store(&release_native,true);thrd_join(foreground,NULL);
 assert(job.result==PN_OK && p.revision==revision && atomic_load(&overlap_calls)==overlaps && atomic_load(&native_calls)==1 && task_count==2);pn_device_async_view(&p,8,false,0);releases=0;while(pn_device_async_take(&p,&e)!=PN_EMPTY){assert(e.valid);if(e.kind==PN_DASYNC_TOUCH && !e.count)releases++;}assert(releases==2);
 atomic_store(&fail_native,true);assert(thrd_create(&foreground,native_present,&job)==thrd_success);thrd_join(foreground,NULL);assert(job.result==PN_IO && p.revision==revision && atomic_load(&overlap_calls)==overlaps);atomic_store(&fail_native,false);
 pn_cancel_scope_t cancel_scope;pn_cancel_enter(&cancel_scope,cancelled,NULL);unsigned calls=atomic_load(&native_calls);assert(pn_device_async_native(&p,native_scan,&job)==PN_CANCELLED && atomic_load(&native_calls)==calls && p.revision==revision);pn_cancel_leave(&cancel_scope);assert(pn_device_async_native(&p,NULL,&job)==PN_INVALID);
 assert(thrd_create(&foreground,present,&p)==thrd_success);thrd_join(foreground,NULL);assert(p.revision==revision+1);
 // 旧管理帧的点击被丢弃，成功内容回执推进代次。/ Discard clicks from old management frames; successful content receipts advance their revision.
 while(pn_device_async_take(&p,&e)!=PN_EMPTY){}
 pn_device_async_view(&p,8,false,0);pn_async_event_t stale={.bytes=sizeof e,.view=atomic_load(&p.input.view)};memcpy(stale.payload,&e,sizeof e);pn_async_send(&p.input,&stale);p.revision++;pn_device_async_view(&p,8,false,0);assert(pn_device_async_take(&p,&e)==PN_CANCELLED);
 // 实际输入线程只为有效单点底栏盖章；资格由产品owner发布，内容区不能借用。
 // The actual input task stamps only valid single-point navigation hits; eligibility comes from the product owner and never covers content.
 pn_device_async_root_view(&p,16,false,0,true);atomic_store(&x,80);atomic_store(&y,1150);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);
 bool stamped=false;pn_async_event_t captured;while(pn_async_take(&p.input,&captured)!=PN_EMPTY){pn_device_input_event_t input;memcpy(&input,captured.payload,sizeof input);if(input.kind==PN_DASYNC_TOUCH && input.count==1){assert(captured.root_epoch && pn_async_root_current(&p.input,&captured));stamped=true;}}assert(stamped);
 atomic_store(&y,300);atomic_store(&count,1);vTaskDelay(35);atomic_store(&count,0);vTaskDelay(35);while(pn_async_take(&p.input,&captured)!=PN_EMPTY)assert(!captured.root_epoch);
 test_jump_input(&p);
 atomic_store(&stop,true);for(unsigned i=0;i<task_count;i++)thrd_join(tasks[i].thread,NULL);vQueueDelete(p.display_queue);vSemaphoreDelete(p.display_done);assert(!objects);
 // 四个一级页两两切换可保留固定底栏；失效view、子页、读书/开书、暂停与坏触点仍拒绝。
 // Every root pair preserves fixed navigation; stale captures, subpages, reading/opening, pause and invalid contacts remain rejected.
 pn_device_async_t unit={0};pn_async_init(&unit.input);const unsigned roots[]={8,11,16,17};
 for(unsigned a=0;a<4;a++)for(unsigned b=0;b<4;b++){
     pn_device_async_root_view(&unit,roots[a],false,0,true);e=(pn_device_input_event_t){.kind=PN_DASYNC_TOUCH,.count=1,.x=80,.y=1150,.valid=true};
     captured=(pn_async_event_t){.bytes=sizeof e,.view=atomic_load(&unit.input.view)};memcpy(captured.payload,&e,sizeof e);assert(pn_async_send_root(&unit.input,&captured)==PN_OK);
     unit.revision++;pn_device_async_root_view(&unit,roots[b],false,0,true);assert(pn_device_async_take(&unit,&e)==PN_OK && e.x==80 && e.y==1150);
 }
 for(unsigned fault=0;fault<8;fault++){
     pn_device_async_root_view(&unit,16,false,0,true);e=(pn_device_input_event_t){.kind=PN_DASYNC_TOUCH,.count=1,.x=80,.y=1150,.valid=true};
     if(fault==0)e.y=300;
     if(fault==1)e.count=2;
     if(fault==2)e.valid=false;
     if(fault==3)e.kind=PN_DASYNC_KEY;
     captured=(pn_async_event_t){.bytes=sizeof e,.view=atomic_load(&unit.input.view)};memcpy(captured.payload,&e,sizeof e);assert(pn_async_send_root(&unit.input,&captured)==PN_OK);
     if(fault==4)pn_async_set_root(&unit.input,false);
     if(fault==5)pn_device_async_view(&unit,15,true,0);
     if(fault==6)assert(pn_device_async_pause(&unit,true));
     if(fault==7){pn_async_set_root(&unit.input,false);pn_async_set_root(&unit.input,true);}
     unit.revision++;pn_device_async_root_view(&unit,17,false,0,true);assert(pn_device_async_take(&unit,&e)==PN_CANCELLED);
 }
 puts("Device async port: failed startup cleanup, immutable borrow, input during blocked display, off/pause barriers and stale controls passed");return 0;
}
