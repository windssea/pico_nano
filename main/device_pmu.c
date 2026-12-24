/* SPDX-License-Identifier: Apache-2.0 */
#include "device_pmu.h"
#include "esp_timer.h"
#include <stddef.h>
#include <stdlib.h>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static StaticSemaphore_t storage;
static SemaphoreHandle_t mutex;
bool pn_device_pmu_init(void){
    if(!mutex)mutex=xSemaphoreCreateMutexStatic(&storage);
    return mutex!=NULL;
}
static void enter(void){if(xSemaphoreTake(mutex,portMAX_DELAY)!=pdTRUE)abort();}
static void leave(void){xSemaphoreGive(mutex);}
#else
bool pn_device_pmu_init(void){return true;}
static void enter(void){}
static void leave(void){}
#endif

static esp_err_t copy_result(esp_err_t err,pmu_snapshot_t *out){
    if(out){
        const pmu_snapshot_t *s=read_pico_pmu_get();
        *out=err==ESP_OK && s?*s:(pmu_snapshot_t){0};
        if(!s && err==ESP_OK)return ESP_FAIL;
    }
    return err;
}
esp_err_t pn_device_pmu_poll_copy(pmu_snapshot_t *out){
    enter();
    esp_err_t err=copy_result(read_pico_pmu_poll(),out);
    leave();
    return err;
}
esp_err_t pn_device_pmu_cmd_copy(uint16_t code,const uint8_t *data,uint8_t size,pmu_snapshot_t *out){
    enter();
    esp_err_t err=copy_result(read_pico_pmu_cmd(code,data,size),out);
    leave();
    return err;
}
bool pn_device_pmu_quiet(const pmu_snapshot_t *s,uint32_t boot_id){
    return s->present && s->identity_ok && s->status_ok && s->last_err==ESP_OK &&
        s->power_state==PMU_PWR_RUNNING && s->boot_id==boot_id && !s->pending_events &&
        !s->event_ok && !(s->flags&(PMU_STATUS_EVENT_PENDING|PMU_STATUS_CW_INT_ASSERTED));
}

pn_device_battery_t pn_device_battery_sample(void){
    // 重复读取不能刷新代次年龄。跨启动先丢弃一帧，代次允许自然回绕。
    // Repeated reads do not refresh age. Discard the boot boundary frame and allow generation wrap.
    static bool known;
    static uint32_t boot;
    static uint16_t generation;
    static int64_t since;
    pn_device_battery_t b={.percent=-1};
    pmu_snapshot_t s;
    enter();
    int64_t start=esp_timer_get_time();
    if(read_pico_pmu_ready() && copy_result(read_pico_pmu_poll(),&s)==ESP_OK &&
       s.present && s.identity_ok && s.status_ok && s.last_err==ESP_OK){
        int64_t now=esp_timer_get_time();
        bool changed=known && boot!=s.boot_id;
        uint16_t delta=(uint16_t)(s.generation-generation);
        bool stale=known && (now<since || now-since>90000000);
        bool backward=known && !changed && delta>=0x8000u;
        if(!known || changed || (delta && (!backward || stale))){
            since=start;generation=s.generation;boot=s.boot_id;known=true;
        }
        if(!changed && !backward && now>=since && now-since<=90000000 &&
           (s.flags&PMU_STATUS_BATTERY_VALID) && s.soc_permille<=1000u){
            b=(pn_device_battery_t){.valid=true,.charging=s.charge_state==PMU_CHARGE_CHARGING,
                .percent=(s.soc_permille+5u)/10u,.soc_permille=s.soc_permille,
                .generation=s.generation,.boot_id=s.boot_id};
        }
    }
    leave();
    return b;
}
bool pn_device_pmu_ready(void){
    enter();
    bool result=read_pico_pmu_ready();
    leave();
    return result;
}
void pn_device_pmu_drain_events(void){
    enter();
    read_pico_pmu_drain_events();
    leave();
}
bool pn_device_pmu_take_key_short(void){
    enter();
    bool result=read_pico_pmu_take_key_short();
    leave();
    return result;
}
bool pn_device_pmu_take_key_wakeup(void){
    enter();
    bool result=read_pico_pmu_take_key_wakeup();
    leave();
    return result;
}
esp_err_t pn_device_pmu_report_ready(void){
    enter();
    esp_err_t result=read_pico_pmu_report_ready();
    leave();
    return result;
}
esp_err_t pn_device_pmu_vcom_get(int *mv){
    enter();
    esp_err_t result=read_pico_pmu_vcom_get(mv);
    leave();
    return result;
}
