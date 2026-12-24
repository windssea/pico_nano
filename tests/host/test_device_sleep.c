/* SPDX-License-Identifier: Apache-2.0
 * 中文：真实睡眠适配器：扩展器读清中断、无边沿按键、定时复核及退出清理。
 * English: real sleep adapter: read-cleared expander IRQs, missed edges, timer checks and exit cleanup.
 */
#include <assert.h>
#include <string.h>
#include "device_sleep.h"
#include "pn_key.h"
#include "device_card_presence.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include "read_pico.h"
#include "read_pico_pmu.h"
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
#include "esp_pm.h"
static bool guard_held;
static int guard_token;
esp_err_t esp_pm_lock_create(esp_pm_lock_type_t type,int arg,const char *name,esp_pm_lock_handle_t *out){assert(type==ESP_PM_NO_LIGHT_SLEEP && !arg && !strcmp(name,"pn-lock-wait"));*out=&guard_token;return ESP_OK;}
esp_err_t esp_pm_lock_acquire(esp_pm_lock_handle_t lock){assert(lock==&guard_token && !guard_held);guard_held=true;return ESP_OK;}
esp_err_t esp_pm_lock_release(esp_pm_lock_handle_t lock){assert(lock==&guard_token && guard_held);guard_held=false;return ESP_OK;}
#endif
static uint64_t armed_timer_us;
static int64_t clock_ms=1000,release_at;
static bool waking,short_pending,release_sent,key_pending,line_low,timer_armed,gpio_armed;
static unsigned polls;
static unsigned sleeps,clears,drains,timer_off,gpio_off;
static uint8_t inputs=1u<<2;
static unsigned pmu_edges;
static bool sample_failed;
static enum {NORMAL,NONKEY,BEFORE_SLEEP,MISSED_EDGE,TIMER_FAILURE,SLEEP_FAILURE,HELD_ENTRY,EARLY_KEY,LEVEL_ONLY,PMU_FAILURE,SHARED_IRQ,LONG_TIMER,PMU_PENDING,PMU_GPIO,PMU_LONG,CARD_SWAP,PMU_CARD,IOE_FAILURE,UNKNOWN_PENDING,PGOOD_CHANGE,KEY_CARD,STUCK_IRQ,IRQ_CLEARS,IRQ_STORM,AUTO_TIMER,TOUCH_PAIR,TOUCH_POWER,TOUCH_MIDDLE} scenario;
static bool touch_down,touch_armed;
static bool repeat_release,reject,pulse,empty,ioe_held,flaky,unknown_key,global_gpio,no_source;
static unsigned causes,irq_calls,samples,offset;

static unsigned touch_arms;
static int sample_touch(void *ctx,int *x,int *y,bool *ending){
    samples++;(void)ctx;*x=scenario==TOUCH_MIDDLE?PN_KEY_PITCH+PN_KEY_PITCH/2:200;*y=scenario==TOUCH_MIDDLE?1310:300;*ending=repeat_release && !touch_down;return touch_down?1:0;
}
static bool touch_irq(bool armed){if(armed && ++irq_calls==1 && flaky)return false;touch_armed=armed;if(armed)touch_arms++;return true;}
static bool touch_low(void){return touch_down && !pulse;}
static esp_sleep_wakeup_cause_t cause;
static pmu_snapshot_t snapshot={.present=true,.identity_ok=true,.boot_id=7,.power_state=PMU_PWR_RUNNING};
static void update(void){if(waking && clock_ms>=release_at && !release_sent){short_pending=true;release_sent=true;}snapshot.key_state=scenario==HELD_ENTRY || (waking && clock_ms<release_at);}
static void press(void){if(!unknown_key)inputs^=1u<<2;waking=key_pending=line_low=true;release_at=clock_ms+200;}
int64_t esp_timer_get_time(void){return clock_ms*1000;}
void vTaskDelay(unsigned ms){
#ifdef PN_SLEEP_POLL_TEST
    // 诊断轮询的500ms延时复用同一假时钟事件，不调用真实SDK睡眠。/ Feed identical fake-clock events into diagnostic polling's 500 ms delay, without real SDK sleep.
    if(ms==500 && timer_armed){assert(esp_light_sleep_start()==ESP_OK);update();return;}
#endif
    clock_ms+=ms;if(scenario==EARLY_KEY && !waking && clock_ms>=1040)press();update();assert(clock_ms<(scenario==PMU_LONG?40000000:scenario==LONG_TIMER?15000000:10000));
}
#ifdef PN_SLEEP_POLL_TEST
bool pn_device_test_console_take_power(void){return false;}
#endif
void read_pico_clear_ioe_int(void){clears++;line_low=ioe_held || no_source || (scenario==SHARED_IRQ && waking) || (!waking && sleeps>=1 && (scenario==STUCK_IRQ || (scenario==IRQ_CLEARS && sleeps<2)));}
pn_status_t pn_device_card_inputs(uint8_t *out){
    // 读原始输入同时清INT；在PMU应答前保留卡位与PMU位的独立变化。/ Reading raw inputs also clears INT; preserve independent card/PMU changes before PMU ACK.
    if(scenario==IOE_FAILURE && sleeps==1 && !sample_failed){sample_failed=true;return PN_IO;}
    *out=inputs;read_pico_clear_ioe_int();return PN_OK;
}
void read_pico_pmu_drain_events(void){drains++;update();short_pending=key_pending=false;}
// 正常场景在准备睡眠时插入一次读错；无效快照不能冒充新按键。/ Inject a transient entry read failure in the normal case; an invalid snapshot must never impersonate a new key.
esp_err_t read_pico_pmu_poll(void){update();polls++;snapshot.pending_events=short_pending || key_pending;snapshot.status_ok=!(scenario==PMU_FAILURE && gpio_armed) && !(scenario==NORMAL && polls==2);return snapshot.status_ok?ESP_OK:ESP_FAIL;}
const pmu_snapshot_t *read_pico_pmu_get(void){return &snapshot;}
bool read_pico_pmu_take_key_wakeup(void){
    // 读清扩展器后仍须读PMU队列；只消费事件，不伪造中断电平。/ Read the PMU queue even after clearing the expander; consume events without inventing an IRQ level.
    bool key=scenario!=LEVEL_ONLY && (key_pending || short_pending);key_pending=short_pending=false;return key;
}
esp_err_t gpio_config(const gpio_config_t *c){assert(c->mode==GPIO_MODE_INPUT);if(scenario==BEFORE_SLEEP)press();return ESP_OK;}
int gpio_get_level(gpio_num_t pin){(void)pin;return line_low?0:1;}
esp_err_t gpio_wakeup_enable(gpio_num_t pin,int level){(void)pin;assert(level==GPIO_INTR_LOW_LEVEL);gpio_armed=true;return ESP_OK;}
esp_err_t gpio_wakeup_disable(gpio_num_t pin){(void)pin;gpio_armed=false;gpio_off++;return ESP_OK;}
esp_err_t esp_sleep_enable_gpio_wakeup(void){global_gpio=true;return ESP_OK;}
esp_err_t esp_sleep_enable_timer_wakeup(uint64_t us){assert(us==500000 || (scenario>=TOUCH_PAIR && us==20000));if(scenario==TIMER_FAILURE)return ESP_FAIL;timer_armed=true;armed_timer_us=us;return ESP_OK;}
esp_err_t esp_sleep_disable_wakeup_source(esp_sleep_wakeup_cause_t source){assert(source==ESP_SLEEP_WAKEUP_TIMER || source==ESP_SLEEP_WAKEUP_GPIO);if(source==ESP_SLEEP_WAKEUP_GPIO)global_gpio=false;if(source==ESP_SLEEP_WAKEUP_TIMER){timer_armed=false;timer_off++;}return ESP_OK;}
uint32_t esp_sleep_get_wakeup_causes(void){causes++;return 1u<<cause;}
esp_err_t esp_light_sleep_start(void){
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    assert(guard_held);
#endif
    if(no_source){assert(!gpio_armed && !touch_armed);sleeps++;return ESP_ERR_SLEEP_REJECT;}
    if(empty){assert(touch_armed && ++sleeps<=4);return ESP_ERR_SLEEP_REJECT;}
    if(flaky && !touch_armed && !sleeps){
        assert(armed_timer_us==20000 && irq_calls==1 && ++offset<=25);cause=ESP_SLEEP_WAKEUP_TIMER;clock_ms+=20;return ESP_OK;
    }
    assert(++sleeps<=(scenario==PMU_LONG?70000u:scenario==LONG_TIMER?28800u:scenario==TOUCH_MIDDLE?40u:scenario==IRQ_STORM?7u:6u));assert(scenario!=BEFORE_SLEEP && scenario!=HELD_ENTRY && scenario!=TIMER_FAILURE);
    if(scenario==TOUCH_MIDDLE){
        clock_ms+=armed_timer_us/1000;touch_down=sleeps>=2 && sleeps<=34;
        if(reject && sleeps==2){assert(touch_armed);return ESP_ERR_SLEEP_REJECT;}
        cause=touch_armed && touch_down?ESP_SLEEP_WAKEUP_GPIO:ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;
    }
    if(scenario>=TOUCH_PAIR){
        if(sleeps==1){
            assert(touch_armed && armed_timer_us==500000 && global_gpio && gpio_armed!=ioe_held);
            clock_ms+=100;touch_down=true;if(reject)return ESP_ERR_SLEEP_REJECT;cause=ESP_SLEEP_WAKEUP_GPIO;
        }else{
            assert(!touch_armed && armed_timer_us==20000);
            clock_ms+=20;touch_down=sleeps==4;cause=ESP_SLEEP_WAKEUP_TIMER;
            if(scenario==TOUCH_POWER && sleeps==4)press();
        }
        return ESP_OK;
    }
    if(scenario==SLEEP_FAILURE)return ESP_FAIL;
    if(scenario==PMU_FAILURE){clock_ms+=500;cause=ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;}
    if(scenario==AUTO_TIMER){
        // 模拟其他睡眠路径留下9ms全局定时器；下一轮必须重新设为500ms。/ Model another sleep path leaving a 9 ms global timer; the next round must rearm 500 ms.
        assert(armed_timer_us==500000);clock_ms+=500;armed_timer_us=9000;
        if(sleeps==3){press();cause=ESP_SLEEP_WAKEUP_GPIO;}else cause=ESP_SLEEP_WAKEUP_TIMER;
        return ESP_OK;
    }
    if(scenario==IRQ_STORM){
        if(sleeps<=4){assert(gpio_armed);clock_ms++;cause=ESP_SLEEP_WAKEUP_GPIO;return ESP_OK;}
        if(sleeps<=6){assert(!gpio_armed && timer_armed);clock_ms+=500;cause=ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;}
        assert(gpio_armed);clock_ms+=500;press();cause=ESP_SLEEP_WAKEUP_GPIO;return ESP_OK;
    }
    clock_ms+=500;
    if(scenario==STUCK_IRQ || scenario==IRQ_CLEARS){
        if(sleeps==1){line_low=true;cause=ESP_SLEEP_WAKEUP_GPIO;return ESP_OK;}
        if(sleeps==2){assert(!gpio_armed && timer_armed);line_low=scenario==STUCK_IRQ;cause=ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;}
        assert(gpio_armed==(scenario==IRQ_CLEARS));press();cause=gpio_armed?ESP_SLEEP_WAKEUP_GPIO:ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;
    }
    // 四小时仅定时复核：时间本身不应使介质证明过期。/ Four hours of timer checks: elapsed time alone must not expire media continuity.
    if(scenario==LONG_TIMER && sleeps<28800){cause=ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;}
    if(scenario==PMU_LONG && sleeps<70000){
        cause=ESP_SLEEP_WAKEUP_TIMER;
        if(sleeps%2500==0){inputs^=1u<<2;line_low=true;pmu_edges++;}
        return ESP_OK;
    }
    if((scenario==PMU_PENDING || scenario==PMU_GPIO) && sleeps<=2){inputs^=1u<<2;line_low=true;pmu_edges++;cause=scenario==PMU_GPIO?ESP_SLEEP_WAKEUP_GPIO:ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;}
    if((scenario==CARD_SWAP || scenario==PMU_CARD || scenario==PGOOD_CHANGE || scenario==UNKNOWN_PENDING || scenario==IOE_FAILURE) && sleeps==1){
        if(scenario==CARD_SWAP || scenario==PMU_CARD)inputs|=1u<<6;
        if(scenario==PMU_CARD)inputs^=1u<<2;
        if(scenario==PGOOD_CHANGE)inputs^=1u<<5;
        line_low=true;cause=scenario==UNKNOWN_PENDING?ESP_SLEEP_WAKEUP_TIMER:ESP_SLEEP_WAKEUP_GPIO;return ESP_OK;
    }
    if(scenario==CARD_SWAP || scenario==PMU_CARD)inputs&=~(1u<<6);
    if(scenario==KEY_CARD)inputs|=1u<<6;
    if(scenario==NONKEY && sleeps==1){line_low=true;cause=ESP_SLEEP_WAKEUP_GPIO;return ESP_OK;}
    if(scenario==MISSED_EDGE){
        // 丢GPIO通知时，定时读取仍须找到已松开的短按。/ If the GPIO notification is lost, timer checks must still find a completed short press.
        assert(timer_armed);cause=ESP_SLEEP_WAKEUP_TIMER;
        if(sleeps==3){waking=true;release_sent=true;release_at=clock_ms-100;short_pending=true;}
        return ESP_OK;
    }
    press();cause=gpio_armed?ESP_SLEEP_WAKEUP_GPIO:ESP_SLEEP_WAKEUP_TIMER;return ESP_OK;
}
int main(int argc,char **argv){
    assert(argc==2);
    const char *names[]={"normal","nonkey","before_sleep","missed_edge","timer_failure","sleep_failure","held_entry","early_key","level_only","pmu_failure","shared_irq","long_timer","pmu_pending","pmu_gpio","pmu_long","card_swap","pmu_card","ioe_failure","unknown_pending","pgood_change","key_card","stuck_irq","irq_clears","irq_storm","auto_timer","touch_pair","touch_power","touch_middle"};
    repeat_release=!strcmp(argv[1],"touch_middle_up");
    reject=!strncmp(argv[1],"reject_",7);pulse=!strcmp(argv[1],"reject_pulse");empty=!strcmp(argv[1],"reject_empty");
    ioe_held=!strcmp(argv[1],"touch_ioe");flaky=!strcmp(argv[1],"touch_flaky");
    unknown_key=!strcmp(argv[1],"key_unknown");no_source=!strcmp(argv[1],"no_source");
    bool found=repeat_release || reject || ioe_held || flaky || unknown_key || no_source;
    if(reject || ioe_held || flaky)scenario=!strcmp(argv[1],"reject_middle")?TOUCH_MIDDLE:TOUCH_PAIR;
    if(repeat_release)scenario=TOUCH_MIDDLE;
    else for(unsigned i=0;i<sizeof names/sizeof *names;i++)if(!strcmp(argv[1],names[i])){scenario=i;found=true;}
    assert(found);
    const pn_device_sleep_touch_t touch={.double_tap=scenario!=TOUCH_MIDDLE,.middle_hold=scenario==TOUCH_MIDDLE,.sample=sample_touch,.irq=touch_irq,.low=touch_low};
    bool ok=pn_device_sleep_until_key(scenario>=TOUCH_PAIR?&touch:NULL);
    if(no_source){assert(!ok && sleeps==1 && !causes && !pn_device_sleep_stats().rejects && pn_device_sleep_stats().error==ESP_ERR_INVALID_STATE && !strcmp(pn_device_sleep_media_reason(),"pending-irq"));return 0;}
    if(unknown_key){assert(ok && !pn_device_sleep_media_unchanged() && !strcmp(pn_device_sleep_media_reason(),"nonkey-wake"));return 0;}
    if(empty){assert(!ok && sleeps==4 && !causes && samples==5 && !touch_armed && pn_device_sleep_stats().rejects==4 && !pn_device_sleep_stats().successes);return 0;}
    if(scenario>=TOUCH_PAIR){
        assert(samples==sleeps+offset+1 && causes==sleeps+offset-reject && causes==pn_device_sleep_stats().successes);
        assert(pn_device_sleep_stats().rejects==(unsigned)reject && !pn_device_sleep_stats().single_polls);
        if(flaky)assert(offset==25 && irq_calls==2 && pn_device_sleep_stats().touch_irq_failures==1);
        assert(ok && !touch_armed && !gpio_armed && !timer_armed && touch_arms==1);
        assert(pn_device_sleep_media_unchanged()!=ioe_held);
        assert(sleeps==(scenario==TOUCH_MIDDLE?36u:scenario==TOUCH_PAIR?5u:4u));
        assert(!strcmp(pn_device_sleep_stats().outcome,scenario==TOUCH_MIDDLE?"middle-hold":scenario==TOUCH_PAIR?"double-tap":"key-after-sleep"));
        return 0;
    }
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
    assert(!guard_held);
#endif
    pn_device_sleep_stats_t stats=pn_device_sleep_stats();
#ifdef PN_SLEEP_POLL_TEST
    assert(stats.attempts==0 && stats.successes==0 && stats.sleep_call_us==0);
#else
    assert(stats.attempts==sleeps && stats.successes==sleeps-(scenario==SLEEP_FAILURE));
    uint64_t call_us=scenario==IRQ_STORM?4u*1000u+3u*500000u:(uint64_t)stats.successes*500000u;
    assert(stats.sleep_call_us==call_us && stats.elapsed_us>=stats.sleep_call_us);
    if(scenario==STUCK_IRQ || scenario==IRQ_CLEARS)assert(stats.timer_only==(scenario==STUCK_IRQ?2u:1u));
#endif
    if(scenario==SLEEP_FAILURE || scenario==TIMER_FAILURE)assert(stats.error==ESP_FAIL && !strcmp(stats.outcome,scenario==SLEEP_FAILURE?"sleep-failed":"timer-setup"));
    if(scenario==STUCK_IRQ || scenario==IRQ_CLEARS){assert(ok && !timer_armed && !gpio_armed && sleeps==3 && !pn_device_sleep_media_unchanged());assert(stats.held==(scenario==STUCK_IRQ?2u:1u));return 0;}
    if(scenario==IRQ_STORM){assert(ok && sleeps==7 && stats.irq_cooldowns==1 && stats.timer_only==2 && !gpio_armed && !timer_armed && !pn_device_sleep_media_unchanged());return 0;}
    if(scenario==AUTO_TIMER){assert(ok && sleeps==3 && stats.timer==2 && stats.gpio==1 && !gpio_armed && !timer_armed && pn_device_sleep_media_unchanged());return 0;}
    if(scenario==HELD_ENTRY){assert(!ok && !sleeps && !gpio_armed && !timer_armed);return 0;}
    if(scenario==TIMER_FAILURE || scenario==SLEEP_FAILURE || scenario==PMU_FAILURE){assert(!ok && !timer_armed && !gpio_armed && gpio_off && !pn_device_sleep_media_unchanged());return 0;}
    assert(ok && release_sent && !short_pending && !key_pending && clock_ms>=release_at+150);
    assert(!timer_armed && !gpio_armed && gpio_off==(scenario==EARLY_KEY?0u:scenario==IOE_FAILURE?2u:1u) && timer_off==(scenario==EARLY_KEY?0u:1u) && clears);
    bool cold=scenario==NONKEY || scenario>=CARD_SWAP;
    assert(pn_device_sleep_media_unchanged()==!cold);
    const char *nonkey_reason="nonkey-wake";
#ifdef PN_SLEEP_POLL_TEST
    nonkey_reason="pending-irq";
#endif
    const char *reason=scenario==NONKEY?nonkey_reason:scenario==CARD_SWAP || scenario==PMU_CARD || scenario==KEY_CARD?"card-removed":scenario==IOE_FAILURE?"ioe-read":scenario==UNKNOWN_PENDING?"pending-irq":scenario==PGOOD_CHANGE?"ioe-change":"unchanged";
    assert(!strcmp(pn_device_sleep_media_reason(),reason));
    assert(sleeps==(scenario==BEFORE_SLEEP || scenario==EARLY_KEY?0:scenario==NONKEY || (scenario>=CARD_SWAP && scenario!=KEY_CARD)?2:scenario==MISSED_EDGE || scenario==PMU_PENDING || scenario==PMU_GPIO?3:scenario==LONG_TIMER?28800:scenario==PMU_LONG?70000:1));
    if(scenario==PMU_LONG)assert(pmu_edges==27);
    return 0;
}
