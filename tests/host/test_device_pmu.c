/* SPDX-License-Identifier: Apache-2.0
 * 直接编译原驱动，仅注入已就绪总线。/ Compile the original driver with an already-ready bus.
 */
#include <assert.h>
#include "device_pmu.h"
#include "read_pico_pmu.c"

static int64_t now;
static unsigned reads,bytes,acks,resets;
static int corrupt=-1,timeout=-1;
static uint16_t generation=1,soc=295,quick=950;
static uint8_t boot=7,count,type,charge=PMU_CHARGE_CHARGING;
static uint32_t flags=PMU_STATUS_BATTERY_VALID;
static bool fail_ack;

int64_t esp_timer_get_time(void){return now;}
void vTaskDelay(unsigned ms){now+=ms*1000;}
esp_err_t i2c_master_bus_reset(void *bus){assert(bus==s_bus);resets++;return ESP_OK;}
esp_err_t i2c_master_bus_add_device(void *bus,const i2c_device_config_t *cfg,void **dev){
    (void)bus;(void)cfg;(void)dev;return ESP_FAIL;
}
esp_err_t i2c_master_bus_rm_device(void *dev){(void)dev;return ESP_OK;}
esp_err_t i2c_master_receive(void *dev,uint8_t *p,size_t n,int wait){
    (void)dev;(void)p;(void)n;(void)wait;return ESP_ERR_TIMEOUT;
}
esp_err_t i2c_master_transmit(void *dev,const uint8_t *p,size_t n,int wait){
    assert(dev==s_dev && wait==100);
    if(n==1){assert(*p==timeout);return ESP_ERR_TIMEOUT;}
    assert(*p==PMU_REG_EVENT_ACK && n==5 && count && rd16(p+1)==count);
    assert(rd16(p+3)==pmu_crc16_ccitt_false(p+1,2));
    if(fail_ack)return ESP_FAIL;
    count--;acks++;return ESP_OK;
}
esp_err_t i2c_master_transmit_receive(void *dev,const uint8_t *reg,size_t len,uint8_t *p,size_t n,int wait){
    assert(dev==s_dev && len==1 && wait==100);
    if(*reg==timeout)return ESP_ERR_TIMEOUT;
    reads++;bytes+=n;memset(p,0,n);
    switch(*reg){
    case PMU_REG_IDENTITY:assert(n==32);memcpy(p,"PMU1",4);p[12]=boot;break;
    case PMU_REG_STATUS:
        assert(n==64);wr16(p,generation);p[2]=PMU_PWR_RUNNING;wr32(p+4,flags);
        wr16(p+12,soc);p[16]=charge;p[24]=count;break;
    case PMU_REG_QUICK_BATTERY:assert(n==8);wr16(p+2,quick);p[5]=2;break;
    case PMU_REG_EVENT_COUNT:assert(n==1);*p=count;return ESP_OK;
    case PMU_REG_EVENT_PEEK:assert(n==16 && count);wr16(p,count);p[2]=type;break;
    default:assert(false);
    }
    wr16(p+n-2,pmu_crc16_ccitt_false(p,n-2));
    if(*reg==corrupt)p[n-1]^=1;
    return ESP_OK;
}
static bool quiet(void){
    pmu_snapshot_t s;
    return pn_device_pmu_poll_copy(&s)==ESP_OK && pn_device_pmu_quiet(&s,7);
}
int main(void){
    s_bus=s_dev=&count;s_ready=true;assert(pn_device_pmu_init() && pn_device_pmu_ready());
    assert(quiet() && reads==4 && bytes==105);
    pn_device_battery_t b=pn_device_battery_sample();
    assert(b.valid && b.charging && b.percent==30 && b.soc_permille==295 && !pn_device_battery_allows_ota(b));
    soc=300;generation++;charge=1;quick=1;
    for(int mode=0;mode<2;mode++){
        int *fault=mode?&timeout:&corrupt;
        quick=950;assert(quiet());quick=1;
        *fault=PMU_REG_QUICK_BATTERY;
        // QUICK 失败不可见，旧值滞留，电量仍取同帧 STATUS。/ Hidden QUICK failure leaves old SOC, use STATUS.
        assert(quiet() && s_snap.qb_soc==950);
        b=pn_device_battery_sample();
        assert(b.valid && !b.charging && b.soc_permille==300 && pn_device_battery_allows_ota(b));
        *fault=PMU_REG_IDENTITY;assert(!quiet() && !pn_device_battery_sample().valid);
        *fault=PMU_REG_STATUS;assert(!quiet() && !pn_device_battery_sample().valid);
        *fault=PMU_REG_EVENT_PEEK;type=PMU_EVT_KEY_DOWN;count=1;
        assert(!quiet() && !s_snap.event_ok && !pn_device_pmu_take_key_wakeup() && count==1);
        *fault=-1;assert(pn_device_pmu_take_key_wakeup() && !count);
    }
    // COUNT 无 CRC，超时时保留 STATUS 的数量。/ COUNT has no CRC. Timeout preserves the STATUS count.
    timeout=PMU_REG_EVENT_COUNT;assert(quiet());count=1;
    assert(!quiet() && s_snap.pending_events==1 && !s_snap.event_ok && resets);
    timeout=-1;fail_ack=true;assert(pn_device_pmu_take_key_wakeup() && count==1);
    fail_ack=false;assert(pn_device_pmu_take_key_wakeup() && !count);
    type=PMU_EVT_KEY_UP;count=1;assert(!pn_device_pmu_take_key_wakeup() && !count);
    type=PMU_EVT_KEY_SHORT;count=8;acks=0;assert(pn_device_pmu_take_key_wakeup() && !count && acks==8);
    count=1;assert(pn_device_pmu_take_key_short() && !count);
    flags|=PMU_STATUS_EVENT_PENDING;assert(!quiet());
    flags=PMU_STATUS_CW_INT_ASSERTED;assert(!quiet() && !pn_device_battery_sample().valid);
    flags=PMU_STATUS_BATTERY_VALID;soc=1001;assert(!pn_device_battery_sample().valid);
    soc=301;generation--;assert(!pn_device_battery_sample().valid);
    generation++;now+=90000001;assert(!pn_device_battery_sample().valid);
    generation++;assert(pn_device_battery_sample().valid);
    boot++;assert(!quiet() && !pn_device_battery_sample().valid);
    generation++;assert(pn_device_battery_sample().valid);
    return 0;
}
