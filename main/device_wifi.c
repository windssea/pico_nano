/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：会话级WiFi驱动与事件生命周期，不读取或写入持久凭据。
 * English: session-level WiFi driver/event lifecycle without persistent credential access.
 * 冻结：单owner调用控制API；事件只更新状态，不自动切AP/STA或操作TF。
 * Frozen: one owner calls control APIs; events only update state, never switch modes or access TF.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_brand.h"
#include "device_wifi.h"
#include "device_ble.h"
#include "device_usb_radio.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_defaults.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "bootloader_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>
#include <stdio.h>
#include <limits.h>
#ifdef ESP_PLATFORM
#include "esp_log.h"
#endif
typedef struct {
 SemaphoreHandle_t mutex;
 esp_netif_t *netif;
 esp_event_handler_instance_t wifi_events,ip_events;
 pn_device_wifi_state_t state;
 bool loop_owned,initialized,started,start_attempted,closing,ap_ready,pending_connect;
 bool usb_enabled; ///< 兼容生命周期令牌；SDK共存不切换USB / Compatibility lifecycle token; SDK coexistence never switches USB
 uint64_t window,next_retry;
 uint64_t signal_at;bool ever_ready; ///< 有界信号采样与首次连接区分 / Bounded signal sampling and first-connection distinction
} wifi_t;
static wifi_t *active;
static uint64_t now_ms(void){return (uint64_t)(esp_timer_get_time()/1000);}
static void lock(wifi_t *s){xSemaphoreTake(s->mutex,portMAX_DELAY);}
static void unlock(wifi_t *s){xSemaphoreGive(s->mutex);}
static void clear_secret(void *value,size_t n){volatile uint8_t *p=value;while(n--)*p++=0;}
static bool changed(wifi_t *s){if(s->state.generation==UINT64_MAX){s->state.phase=PN_WIFI_FAILED;s->state.error=ESP_FAIL;return false;}s->state.generation++;return true;}
static void address(char out[16],uint32_t ip){const uint8_t *bytes=(const uint8_t *)&ip;snprintf(out,16,"%u.%u.%u.%u",bytes[0],bytes[1],bytes[2],bytes[3]);}
/// STA重连退避：首次连网固定1秒、有界5次/25秒；已就绪后断线放宽到8次/45秒并渐进退避。
/// STA reconnect backoff: initial join uses 1 s spacing with a 5-attempt/25 s bound; post-ready drops allow 8 attempts/45 s with stepped backoff.
static uint64_t retry_delay_ms(const wifi_t *s){
 if(!s->ever_ready || s->state.attempts<2)return 1000;
 return s->state.attempts<4?2000:3000;
}
static void disconnected(wifi_t *s){
 if(s->state.phase==PN_WIFI_READY){s->window=now_ms();s->state.attempts=0;}
 s->state.phase=PN_WIFI_CONNECTING;s->state.address[0]=0;s->state.rssi_known=false;s->pending_connect=true;s->next_retry=now_ms()+retry_delay_ms(s);(void)changed(s);
}
static void event(void *ctx,esp_event_base_t base,int32_t id,void *data){
 wifi_t *s=ctx;lock(s);if(s->closing || s->state.phase==PN_WIFI_FAILED){unlock(s);return;}
 if(base==WIFI_EVENT){
  if(s->state.mode==PN_WIFI_SCAN){
   if(id==WIFI_EVENT_SCAN_DONE){
    const wifi_event_sta_scan_done_t *done=data;
    s->state.phase=done && !done->status?PN_WIFI_READY:PN_WIFI_FAILED;
   }
  }else if(s->state.mode==PN_WIFI_AP){
   if(id==WIFI_EVENT_AP_START)s->ap_ready=true;
   else if(id==WIFI_EVENT_AP_STOP){s->state.phase=PN_WIFI_FAILED;s->state.address[0]=0;s->state.clients=0;s->state.error=ESP_FAIL;(void)changed(s);}
   else if(id==WIFI_EVENT_AP_STACONNECTED && s->state.clients<2)s->state.clients++;
   else if(id==WIFI_EVENT_AP_STADISCONNECTED && s->state.clients)s->state.clients--;
  }else{
   if(id==WIFI_EVENT_STA_START){s->state.phase=PN_WIFI_CONNECTING;s->pending_connect=true;}
   else if(id==WIFI_EVENT_STA_DISCONNECTED){const wifi_event_sta_disconnected_t *lost=data;s->state.last_disconnect_reason=lost?lost->reason:0;if(s->state.disconnects<UINT_MAX)s->state.disconnects++;disconnected(s);}
  }
 }else if(base==IP_EVENT && s->state.mode==PN_WIFI_STA){
  if(id==IP_EVENT_STA_GOT_IP && data){const ip_event_got_ip_t *got=data;if(got->ip_info.ip.addr){if(s->ever_ready && s->state.phase!=PN_WIFI_READY && s->state.reconnects<UINT_MAX)s->state.reconnects++;s->ever_ready=true;s->signal_at=0;address(s->state.address,got->ip_info.ip.addr);s->state.phase=PN_WIFI_READY;s->state.error=ESP_OK;s->pending_connect=false;(void)changed(s);}}
  else if(id==IP_EVENT_STA_LOST_IP)disconnected(s);
 }
 unlock(s);
#ifdef ESP_PLATFORM
 if(base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED){const wifi_event_sta_disconnected_t *lost=data;ESP_LOGW("pn_wifi","STA disconnected reason=%u",lost?(unsigned)lost->reason:0u);}
#endif
}
pn_status_t pn_device_wifi_close(pn_device_wifi_t *out){
 if(!out)return PN_INVALID;
 if(!out->impl)return PN_OK;
 wifi_t *s=out->impl;lock(s);s->closing=true;s->state.phase=PN_WIFI_STOPPING;s->state.address[0]=0;unlock(s);
 if(s->start_attempted){esp_err_t result=esp_wifi_stop();if(result!=ESP_OK && !(result==ESP_ERR_WIFI_NOT_STARTED && !s->started))return PN_IO;s->started=false;s->start_attempted=false;}
 if(s->ip_events){if(esp_event_handler_instance_unregister(IP_EVENT,ESP_EVENT_ANY_ID,s->ip_events)!=ESP_OK)return PN_IO;s->ip_events=NULL;}
 if(s->wifi_events){if(esp_event_handler_instance_unregister(WIFI_EVENT,ESP_EVENT_ANY_ID,s->wifi_events)!=ESP_OK)return PN_IO;s->wifi_events=NULL;}
 if(s->initialized){if(esp_wifi_deinit()!=ESP_OK)return PN_IO;s->initialized=false;}
 if(s->netif){if(esp_wifi_clear_default_wifi_driver_and_handlers(s->netif)!=ESP_OK)return PN_IO;esp_netif_destroy(s->netif);s->netif=NULL;}
 if(s->loop_owned){if(esp_event_loop_delete_default()!=ESP_OK)return PN_IO;s->loop_owned=false;}
 pn_device_usb_radio_restore(s->usb_enabled);
 vSemaphoreDelete(s->mutex);clear_secret(s,sizeof *s);heap_caps_free(s);active=NULL;out->impl=NULL;
 // WiFi 驱动与事件循环完全销毁后再归还单射频令牌，避免与 BLE 并发占用射频。
 // Return single-RF ownership only after Wi-Fi driver and event loop are fully torn down.
 pn_device_ble_wifi_release();
 return PN_OK;
}
pn_status_t pn_device_wifi_open_detailed(pn_device_wifi_t *out,const pn_device_wifi_config_t *config,int *error){
 if(error)*error=0;
 if(!out || !config || (config->mode!=PN_WIFI_AP && config->mode!=PN_WIFI_STA && config->mode!=PN_WIFI_SCAN))return PN_INVALID;
 if(out->impl || active)return PN_BUSY;
 if(config->mode==PN_WIFI_STA){
  if(!memchr(config->ssid,0,sizeof config->ssid) || !memchr(config->password,0,sizeof config->password))return PN_INVALID;
  size_t n=strlen(config->ssid),p=strlen(config->password);if(!n || n>32 || (p && p<8))return PN_INVALID;
  for(size_t i=0;i<n;i++)if((unsigned char)config->ssid[i]<32 || config->ssid[i]==127)return PN_INVALID;
  for(size_t i=0;i<p;i++)if((unsigned char)config->password[i]<32 || (unsigned char)config->password[i]>126)return PN_INVALID;
 }
 wifi_mode_t previous;if(esp_wifi_get_mode(&previous)!=ESP_ERR_WIFI_NOT_INIT)return PN_BUSY;
 if(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF") || esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"))return PN_BUSY;
 // 单射频互斥红线：在 bootloader_random_enable 与 esp_wifi_init 之前先拆停 BLE，确保 live_bt + live_wifi <= 1。
 // Single-RF mutual exclusion: tear down BLE before bootloader_random_enable and esp_wifi_init so live_bt + live_wifi <= 1.
 if(!pn_device_ble_wifi_acquire(3000u))return PN_BUSY;
 wifi_t *s=heap_caps_malloc(sizeof *s,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);if(!s){pn_device_ble_wifi_release();return PN_NO_MEMORY;}memset(s,0,sizeof *s);
 s->mutex=xSemaphoreCreateMutex();if(!s->mutex){heap_caps_free(s);pn_device_ble_wifi_release();return PN_NO_MEMORY;}
 s->state.mode=config->mode;s->state.phase=PN_WIFI_STARTING;s->state.generation=1;s->window=now_ms();out->impl=s;active=s;
 // USB PHY共存由SDK管理，失败清理仍经过同一生命周期边界。 / The SDK manages USB PHY coexistence; failure cleanup retains the same lifecycle boundary.
 s->usb_enabled=pn_device_usb_radio_suspend();
 wifi_config_t settings={0};esp_err_t result=ESP_OK;
 if(config->mode==PN_WIFI_AP){
  uint8_t random[12],mac[6];bootloader_random_enable();esp_fill_random(random,sizeof random);bootloader_random_disable();
  static const char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for(unsigned i=0;i<12;i++)s->state.ap_password[i]=alphabet[random[i]&31];
  clear_secret(random,sizeof random);
  result=esp_read_mac(mac,ESP_MAC_WIFI_SOFTAP);
  if(result==ESP_OK){snprintf(s->state.ssid,sizeof s->state.ssid,PN_BRAND_NAME "-%02X%02X",mac[4],mac[5]);memcpy(settings.ap.ssid,s->state.ssid,strlen(s->state.ssid));memcpy(settings.ap.password,s->state.ap_password,12);settings.ap.ssid_len=(uint8_t)strlen(s->state.ssid);settings.ap.channel=6;settings.ap.beacon_interval=100;settings.ap.max_connection=2;settings.ap.authmode=WIFI_AUTH_WPA2_PSK;settings.ap.pairwise_cipher=WIFI_CIPHER_TYPE_CCMP;settings.ap.pmf_cfg.capable=true;settings.ap.pmf_cfg.required=false;}
 }else if(config->mode==PN_WIFI_STA){
  strcpy(s->state.ssid,config->ssid);memcpy(settings.sta.ssid,config->ssid,strlen(config->ssid));memcpy(settings.sta.password,config->password,strlen(config->password));settings.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;settings.sta.sort_method=WIFI_CONNECT_AP_BY_SIGNAL;settings.sta.threshold.authmode=config->password[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;settings.sta.pmf_cfg.capable=true;settings.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
 }
 if(result==ESP_OK)result=esp_netif_init();
 if(result==ESP_OK){result=esp_event_loop_create_default();if(result==ESP_OK)s->loop_owned=true;else if(result==ESP_ERR_INVALID_STATE)result=ESP_OK;}
 if(result==ESP_OK){
  esp_netif_config_t net=ESP_NETIF_DEFAULT_WIFI_AP();
  if(config->mode!=PN_WIFI_AP){esp_netif_config_t station=ESP_NETIF_DEFAULT_WIFI_STA();net=station;}
  s->netif=esp_netif_new(&net);if(!s->netif)result=ESP_FAIL;
  if(result==ESP_OK)result=config->mode==PN_WIFI_AP?esp_netif_attach_wifi_ap(s->netif):esp_netif_attach_wifi_station(s->netif);
  if(result==ESP_OK)result=config->mode==PN_WIFI_AP?esp_wifi_set_default_wifi_ap_handlers():esp_wifi_set_default_wifi_sta_handlers();
 }
 if(result==ESP_OK){wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();init.nvs_enable=0;
  // 静态收发缓冲设为6个恰好覆盖6包BA窗且不挤爆传书期片内连续DMA堆；动态RX(PSRAM)保持24、管理帧缓冲12。
  // Keep static RX/TX buffers at 6 to cover the 6-packet BA window without exhausting internal contiguous DMA heap during transfer; keep dynamic RX (PSRAM) at 24 and mgmt buffers at 12.
  init.static_rx_buf_num=6;init.dynamic_rx_buf_num=24;init.static_tx_buf_num=6;init.dynamic_tx_buf_num=16;init.rx_ba_win=6;init.mgmt_sbuf_num=12;
  result=esp_wifi_init(&init);if(result==ESP_OK)s->initialized=true;}
 if(result==ESP_OK)result=esp_wifi_set_storage(WIFI_STORAGE_RAM);
 if(result==ESP_OK)result=esp_wifi_set_mode(config->mode==PN_WIFI_AP?WIFI_MODE_AP:WIFI_MODE_STA);
 if(result==ESP_OK && config->mode!=PN_WIFI_SCAN)result=esp_wifi_set_config(config->mode==PN_WIFI_AP?WIFI_IF_AP:WIFI_IF_STA,&settings);
 // 2.4GHz下强制20MHz窄带，降低拥挤信道同频干扰与SoftAP断流。/ Force 20 MHz bandwidth on 2.4 GHz to reduce co-channel interference and SoftAP drops.
 if(result==ESP_OK)result=esp_wifi_set_bandwidth(config->mode==PN_WIFI_AP?WIFI_IF_AP:WIFI_IF_STA,WIFI_BW20);
 clear_secret(&settings,sizeof settings);
 if(result==ESP_OK)result=esp_event_handler_instance_register(WIFI_EVENT,ESP_EVENT_ANY_ID,event,s,&s->wifi_events);
 if(result==ESP_OK && config->mode==PN_WIFI_STA)result=esp_event_handler_instance_register(IP_EVENT,ESP_EVENT_ANY_ID,event,s,&s->ip_events);
 if(result==ESP_OK){s->start_attempted=true;result=esp_wifi_start();if(result==ESP_OK)s->started=true;}
 // 仅联网会话关闭STA modem sleep，停止后驱动销毁，不改变离线阅读功耗。 / Disable STA modem sleep only for network sessions; driver teardown leaves offline reading power unchanged.
 if(result==ESP_OK && config->mode==PN_WIFI_SCAN)result=esp_wifi_scan_start(NULL,false);
 if(result==ESP_OK && config->mode==PN_WIFI_STA)result=esp_wifi_set_ps(WIFI_PS_NONE);
 if(result!=ESP_OK){if(error)*error=result;lock(s);s->state.phase=PN_WIFI_FAILED;s->state.error=result;unlock(s);(void)pn_device_wifi_close(out);return PN_IO;}
 return PN_OK;
}
pn_status_t pn_device_wifi_open(pn_device_wifi_t *out,const pn_device_wifi_config_t *config){return pn_device_wifi_open_detailed(out,config,NULL);}
pn_status_t pn_device_wifi_poll(pn_device_wifi_t *out){
 if(!out || !out->impl)return PN_INVALID;
 wifi_t *s=out->impl;uint64_t now=now_ms();lock(s);
 if(s->closing){unlock(s);return PN_CANCELLED;}
 if(s->state.phase==PN_WIFI_FAILED){unlock(s);return PN_IO;}
 if(s->state.phase==PN_WIFI_READY){bool sample=s->state.mode==PN_WIFI_STA && (!s->signal_at || now<s->signal_at || now-s->signal_at>=1000);uint64_t generation=s->state.generation;if(sample)s->signal_at=now;unlock(s);
  if(sample){wifi_ap_record_t ap={0};esp_err_t result=esp_wifi_sta_get_ap_info(&ap);lock(s);if(s->state.phase==PN_WIFI_READY && s->state.generation==generation){s->state.rssi_known=result==ESP_OK;if(result==ESP_OK)s->state.rssi=ap.rssi;}unlock(s);}return PN_OK;}
 uint64_t limit=s->ever_ready?45000:25000;
 if(now<s->window || now-s->window>=limit){s->state.phase=PN_WIFI_FAILED;s->state.error=ESP_FAIL;unlock(s);return PN_IO;}
 bool ap=s->state.mode==PN_WIFI_AP && s->ap_ready;
 bool connect=s->state.mode==PN_WIFI_STA && s->pending_connect && now>=s->next_retry;
 unsigned max_attempts=s->ever_ready?8:5;
 if(connect){if(s->state.attempts>=max_attempts){s->state.phase=PN_WIFI_FAILED;s->state.error=ESP_FAIL;unlock(s);return PN_IO;}s->state.attempts++;s->pending_connect=false;s->next_retry=now+retry_delay_ms(s);}
 unlock(s);esp_err_t result=ESP_OK;
 if(ap){esp_netif_ip_info_t info={0};result=esp_netif_get_ip_info(s->netif,&info);lock(s);if(result==ESP_OK && info.ip.addr && !s->closing && s->state.phase==PN_WIFI_STARTING){address(s->state.address,info.ip.addr);s->state.phase=PN_WIFI_READY;(void)changed(s);}unlock(s);}
 if(connect)result=esp_wifi_connect();
 if(result!=ESP_OK){lock(s);if(!s->closing && (s->state.phase==PN_WIFI_STARTING || s->state.phase==PN_WIFI_CONNECTING)){s->state.error=result;if(connect)s->pending_connect=true;}unlock(s);}
 return PN_OK;
}
pn_status_t pn_device_wifi_state(pn_device_wifi_t *out,pn_device_wifi_state_t *state){if(!out || !out->impl || !state)return PN_INVALID;wifi_t *s=out->impl;lock(s);*state=s->state;unlock(s);return PN_OK;}

pn_status_t pn_device_wifi_scan_results(pn_device_wifi_t *handle,pn_network_scan_t *out){
 if(!handle || !handle->impl || !out)return PN_INVALID;
 pn_device_wifi_state_t state;
 if(pn_device_wifi_state(handle,&state)!=PN_OK || state.mode!=PN_WIFI_SCAN || state.phase!=PN_WIFI_READY)return PN_BUSY;
 uint16_t count=0;
 out->count=0;
 esp_err_t result=esp_wifi_scan_get_ap_num(&count);
 for(unsigned i=0;result==ESP_OK && i<count && out->count<PN_NETWORK_SCAN_MAX;i++){
  wifi_ap_record_t ap;
  result=esp_wifi_scan_get_ap_record(&ap);
  if(result!=ESP_OK)break;
  pn_network_credentials_t candidate={0};
  memcpy(candidate.ssid,ap.ssid,PN_NETWORK_SSID_MAX);
  if(pn_network_validate(&candidate,false)!=PN_OK)continue;
  unsigned j=0;
  while(j<out->count && strcmp(candidate.ssid,out->names[j]))j++;
  if(j==out->count)strcpy(out->names[out->count++],candidate.ssid);
 }
 esp_wifi_clear_ap_list();
 return result==ESP_OK?PN_OK:PN_IO;
}
