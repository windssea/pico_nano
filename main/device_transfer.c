/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：后台监督传输生命周期，按HTTP、文件任务、无线顺序归还资源。
 * English: supervise transfer lifecycle in the background, returning HTTP, file-task and wireless resources in order.
 * 冻结：不绘制/挂载/访问阅读设置，停止未完成不能归还media。
 * Frozen: no painting, mounting or reading-settings access; never return media before stopping finishes.
 */
#define _POSIX_C_SOURCE 200809L
#include "device_transfer.h"
#include "device_card_presence.h"
#include "device_transfer_http.h"
#include "device_upload_storage.h"
#include "read_pico_sd.h"
#include <string.h>
#include <stdio.h>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#else
#include <pthread.h>
#include <stdlib.h>
#include <time.h>
#endif
typedef struct {
 size_t budget; ///< 文件线程净额度 / File worker grant
 pn_media_t *media;
 char root[PN_UPLOAD_FILES_ROOT_MAX];
 pn_device_wifi_config_t config;
 pn_device_upload_storage_t storage;
 pn_transfer_worker_t worker;
 pn_device_wifi_t wifi;
 pn_device_transfer_http_t http;
 pn_device_transfer_state_t state;
 bool stop,retry;
 pn_network_credentials_t inbox; ///< 待保存的配网请求 / Pending provisioning request
 bool inbox_full,inbox_forget,saving; ///< 已排队/忘记/主任务处理中 / Queued/forget/being handled by the main task
 char saved_ssid[PN_NETWORK_SSID_MAX+1]; ///< 已保存名称 / Saved name
 pn_status_t network_last; ///< 最近保存结果 / Latest save result
 pn_device_network_sink_t sink; ///< 交给HTTP的出口 / Outlet handed to HTTP
 pn_device_transfer_install_sink_t install_sink; ///< HTTP任务只复制已提交书籍身份 / HTTP task copies committed book identities only
 struct {pn_upload_kind_t kind;char name[PN_UPLOAD_NAME_MAX];pn_book_id_t digest;} installed[8]; ///< 待主任务写入身份缓存的最近安装 / Recent installs for the main task to cache
 unsigned image_changes,image_overflow; ///< 类别标志不因环溢出丢失 / Purpose flags survive ring overflow
 unsigned install_first,install_count; ///< 环形队首与长度 / Ring head and length
#ifdef ESP_PLATFORM
 SemaphoreHandle_t mutex;
 TaskHandle_t task;
#else
 pthread_mutex_t mutex;
 pthread_t task;
#endif
} transfer_t;
#ifdef ESP_PLATFORM
static void lock(transfer_t *s){xSemaphoreTake(s->mutex,portMAX_DELAY);}
static void unlock(transfer_t *s){xSemaphoreGive(s->mutex);}
static uint64_t now_ms(void){return (uint64_t)(esp_timer_get_time()/1000);}
static void pause_task(void){vTaskDelay(pdMS_TO_TICKS(20));}
static void *allocate(size_t n){return heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);}
static void release(void *p){heap_caps_free(p);}
static void destroy(transfer_t *s){vSemaphoreDelete(s->mutex);}
#else
static void lock(transfer_t *s){pthread_mutex_lock(&s->mutex);}
static void unlock(transfer_t *s){pthread_mutex_unlock(&s->mutex);}
static uint64_t now_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u;}
static void pause_task(void){struct timespec t={.tv_nsec=20000000};nanosleep(&t,NULL);}
static void *allocate(size_t n){return malloc(n);}
static void release(void *p){free(p);}
static void destroy(transfer_t *s){pthread_mutex_destroy(&s->mutex);}
#endif
static pn_status_t sink_submit(void *ctx,const pn_network_credentials_t *c,bool forget){
 transfer_t *s=ctx;lock(s);pn_status_t status=PN_OK;
 if(s->inbox_full || s->saving)status=PN_BUSY;
 else{if(forget)pn_network_wipe(&s->inbox);else s->inbox=*c;s->inbox_forget=forget;s->inbox_full=true;}
 unlock(s);return status;
}
/// HTTP任务只把已提交书籍身份复制进有界环；主任务在停止屏障后写内部缓存，避免跨任务持租约。
/// The HTTP task only copies committed book identities into a bounded ring; the main task writes the internal cache after the stop barrier, so no lease crosses tasks.
static unsigned image_change_bit(pn_upload_kind_t kind){
 return kind==PN_UPLOAD_WALLPAPER?1u:kind==PN_UPLOAD_BACKGROUND?2u:kind==PN_UPLOAD_MASK?4u:kind==PN_UPLOAD_BANNER?8u:0u;
}
static void install_note(void *ctx,pn_upload_kind_t kind,const char *name,const pn_book_id_t *digest){
 transfer_t *s=ctx;if(!s || !name || !digest)return;
 lock(s);
 s->image_changes|=image_change_bit(kind);
 if(s->install_count==sizeof s->installed/sizeof s->installed[0]){
  pn_upload_kind_t dropped=s->installed[s->install_first].kind;s->image_overflow|=image_change_bit(dropped);
  s->install_first=(s->install_first+1u)%(unsigned)(sizeof s->installed/sizeof s->installed[0]);s->install_count--;
 }
 unsigned at=(s->install_first+s->install_count)%(unsigned)(sizeof s->installed/sizeof s->installed[0]);
 s->installed[at].kind=kind;snprintf(s->installed[at].name,sizeof s->installed[at].name,"%s",name);s->installed[at].digest=*digest;s->install_count++;
 unlock(s);
}
static pn_status_t sink_status(void *ctx,char ssid[PN_NETWORK_SSID_MAX+1],bool *pending,pn_status_t *last){
 transfer_t *s=ctx;lock(s);memcpy(ssid,s->saved_ssid,PN_NETWORK_SSID_MAX+1);*pending=s->inbox_full || s->saving;*last=s->network_last;unlock(s);return PN_OK;
}
static bool stopping(transfer_t *s){lock(s);bool value=s->stop;unlock(s);return value;}
static void stage(transfer_t *s,unsigned value){lock(s);s->state.stage=value;unlock(s);}
void pn_transfer_memory_stage(const char *phase){
 (void)phase;
#ifdef ESP_PLATFORM
#if CONFIG_PN_TEST_CONSOLE
 // 只在阶段边界查最大块，禁止每包遍历堆。/ Inspect largest blocks at phase boundaries only, never per packet.
 const uint32_t caps[]={MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT,MALLOC_CAP_DMA|MALLOC_CAP_8BIT};
 for(unsigned i=0;i<2;i++){
  multi_heap_info_t info;heap_caps_get_info(&info,caps[i]);
  ESP_LOGI("pn_transfer","phase=%s region=%s free=%zu largest=%zu min=%zu stack=%u",phase,i?"dma":"internal",
           info.total_free_bytes,info.largest_free_block,info.minimum_free_bytes,(unsigned)uxTaskGetStackHighWaterMark(NULL));
 }
#endif
#else
 (void)phase;
#endif
}
static pn_status_t cleanup(transfer_t *s){
 pn_status_t status=PN_OK;
 if(s->http.impl){status=pn_device_transfer_http_close(&s->http);if(status!=PN_OK)return status;pn_transfer_memory_stage("http-closed");}
 if(s->worker.impl){status=pn_transfer_worker_close(&s->worker);if(status!=PN_OK)return status;pn_transfer_memory_stage("worker-closed");}
 if(s->wifi.impl){status=pn_device_wifi_close(&s->wifi);if(status!=PN_OK)return status;pn_transfer_memory_stage("wifi-closed");}
 return pn_media_active(s->media)?PN_BUSY:PN_OK;
}
static void run(transfer_t *s){
 pn_transfer_memory_stage("starting");
 pn_upload_files_options_t options;
 pn_status_t cause=pn_device_upload_storage_options(&s->storage,s->media,s->root,&options);
 if(cause==PN_OK && !stopping(s)){stage(s,1);cause=pn_transfer_worker_open(&s->worker,s->media,&options,s->budget,NULL,NULL,NULL);}
 pn_transfer_memory_stage("worker-open");
 if(cause==PN_OK && !stopping(s)){stage(s,2);int error=0;cause=pn_device_wifi_open_detailed(&s->wifi,&s->config,&error);lock(s);s->state.network.error=error;unlock(s);}
 if(cause==PN_OK)stage(s,3);
 pn_transfer_memory_stage("wifi-open");
 volatile uint8_t *secret=(volatile uint8_t *)s->config.password;for(size_t i=0;i<sizeof s->config.password;i++)secret[i]=0;
 uint64_t network_generation=0,card_error_since=0;
 char network_address[16]={0};
 while(cause==PN_OK && !stopping(s)){
  pn_status_t card=pn_device_card_presence();
  if(card==PN_STALE_MEDIA){cause=card;break;}
  if(card!=PN_OK){
   uint64_t now=now_ms();
   if(!card_error_since)card_error_since=now;
   if(now>=card_error_since && now-card_error_since>=1000){cause=PN_IO;break;}
   pause_task();continue;
  }
  card_error_since=0;
  cause=pn_device_wifi_poll(&s->wifi);if(cause!=PN_OK)break;
  pn_device_wifi_state_t network;cause=pn_device_wifi_state(&s->wifi,&network);if(cause!=PN_OK)break;
  // 短暂断连保留事务与监听服务；只有重连后地址改变才终止旧地址会话。 / Keep transactions/listeners through brief disconnects; terminate only when the reconnected address changes.
  if(s->http.impl && network.phase==PN_WIFI_READY && network.generation!=network_generation){
   if(strcmp(network.address,network_address)){cause=PN_STALE_JOB;break;}
   network_generation=network.generation;
  }
  if(!s->http.impl && network.phase==PN_WIFI_READY && !stopping(s)){
   stage(s,4);
   cause=pn_device_transfer_http_open(&s->http,&s->worker,network.address,80);
   pn_transfer_memory_stage("http-open");
   if(cause!=PN_OK)break;
   cause=pn_device_transfer_http_network(&s->http,&s->sink);
   if(cause!=PN_OK)break;
   cause=pn_device_transfer_http_install(&s->http,&s->install_sink);
   if(cause!=PN_OK)break;
   network_generation=network.generation;
   strcpy(network_address,network.address);
  }
  pn_transfer_worker_state_t work={0};if(s->worker.impl)(void)pn_transfer_worker_state(&s->worker,&work);
  if(s->http.impl)(void)pn_device_transfer_http_diagnostics(&s->http,&network);
  lock(s);s->state.network=network;s->state.work=work;
  if(!s->stop){s->state.phase=s->http.impl && network.phase==PN_WIFI_READY?PN_DTRANSFER_READY:PN_DTRANSFER_STARTING;}
  unlock(s);pause_task();
 }
 pn_device_wifi_state_t failed_network;if(s->wifi.impl && pn_device_wifi_state(&s->wifi,&failed_network)==PN_OK){lock(s);s->state.network=failed_network;unlock(s);}
 lock(s);s->stop=true;s->state.phase=PN_DTRANSFER_STOPPING;unlock(s);
#ifdef ESP_PLATFORM
 ESP_LOGI("pn_transfer","stopping cause=%d",(int)cause);
#endif
 if(s->http.impl)(void)pn_device_transfer_http_request_stop(&s->http);
 else if(s->worker.impl)(void)pn_transfer_worker_request_stop(&s->worker);
 for(;;){
  pn_status_t status=cleanup(s);
  lock(s);s->state.error=status==PN_OK?cause:status;
  if(status==PN_OK){s->state.released=true;s->state.phase=cause==PN_OK?PN_DTRANSFER_STOPPED:PN_DTRANSFER_FAILED;unlock(s);break;}
  s->state.phase=PN_DTRANSFER_FAILED;s->retry=false;unlock(s);
  for(;;){pause_task();lock(s);bool retry=s->retry;unlock(s);if(retry)break;}
 }
 // 此后不再访问上下文，调用方在released后join/释放。/ No further context access; caller joins/releases after released.
}
#ifdef ESP_PLATFORM
static void entry(void *ctx){run(ctx);for(;;)vTaskSuspend(NULL);}
#else
static void *entry(void *ctx){run(ctx);return NULL;}
#endif
pn_status_t pn_device_transfer_open(pn_device_transfer_t *out,pn_media_t *media,const char *root,const pn_device_wifi_config_t *config){
 if(!out || !media || !root || !config || strlen(root)>=PN_UPLOAD_FILES_ROOT_MAX)return PN_INVALID;
 if(out->impl || pn_media_active(media))return PN_BUSY;
 if(!media->available)return PN_STALE_MEDIA;
 size_t fixed=sizeof(transfer_t)+PN_HTTP_CONTEXT_BYTES+PN_WIFI_CONTEXT_BYTES;
 if(out->budget<=fixed)return PN_NO_MEMORY;
 transfer_t *s=allocate(sizeof *s);if(!s)return PN_NO_MEMORY;memset(s,0,sizeof *s);s->budget=out->budget-fixed;s->media=media;s->config=*config;strcpy(s->root,root);s->state.phase=PN_DTRANSFER_STARTING;s->state.network.mode=config->mode;s->network_last=PN_EMPTY;s->sink=(pn_device_network_sink_t){s,sink_submit,sink_status};s->install_sink=(pn_device_transfer_install_sink_t){s,install_note};
#ifdef ESP_PLATFORM
 s->mutex=xSemaphoreCreateMutex();if(!s->mutex){release(s);return PN_NO_MEMORY;}
 // 监督任务只做状态轮询与接口启停，6 KiB片内栈足以覆盖phy_init且为Wi-Fi静态DMA缓冲留足片内连续堆。
 // The supervisor only polls state and opens/closes subsystems; a 6 KiB internal stack covers phy_init while leaving contiguous internal heap for Wi-Fi static DMA buffers.
 bool created=xTaskCreatePinnedToCore(entry,"pn_transfer_ctl",6144,s,4,&s->task,0)==pdPASS;
#else
 if(pthread_mutex_init(&s->mutex,NULL)){release(s);return PN_NO_MEMORY;}
 bool created=pthread_create(&s->task,NULL,entry,s)==0;
#endif
 if(!created){destroy(s);release(s);return PN_NO_MEMORY;}
 out->impl=s;return PN_OK;
}
pn_status_t pn_device_transfer_request_stop(pn_device_transfer_t *out){if(!out || !out->impl)return PN_INVALID;transfer_t *s=out->impl;lock(s);s->stop=true;s->retry=true;if(!s->state.released)s->state.phase=PN_DTRANSFER_STOPPING;unlock(s);return PN_OK;}
pn_status_t pn_device_transfer_state(pn_device_transfer_t *out,pn_device_transfer_state_t *state){if(!out || !out->impl || !state)return PN_INVALID;transfer_t *s=out->impl;lock(s);*state=s->state;unlock(s);return PN_OK;}
pn_status_t pn_device_transfer_close(pn_device_transfer_t *out){
 if(!out)return PN_INVALID;
 if(!out->impl)return PN_OK;
 transfer_t *s=out->impl;lock(s);bool ready=s->state.released;unlock(s);if(!ready)return PN_BUSY;
#ifdef ESP_PLATFORM
 if(eTaskGetState(s->task)!=eSuspended)return PN_BUSY;
 vTaskDelete(s->task);
#else
 if(pthread_join(s->task,NULL))return PN_BUSY;
#endif
 destroy(s);volatile uint8_t *bytes=(volatile uint8_t *)s;for(size_t i=0;i<sizeof *s;i++)bytes[i]=0;release(s);out->impl=NULL;return PN_OK;
}
pn_status_t pn_device_transfer_take_network(pn_device_transfer_t *t,pn_network_credentials_t *out,bool *forget){
 if(!t || !t->impl || !out || !forget)return PN_INVALID;
 transfer_t *s=t->impl;lock(s);pn_status_t status=PN_EMPTY;
 if(s->inbox_full){*out=s->inbox;*forget=s->inbox_forget;pn_network_wipe(&s->inbox);s->inbox_full=false;s->saving=true;status=PN_OK;}
 unlock(s);return status;
}
pn_status_t pn_device_transfer_take_install(pn_device_transfer_t *t,pn_upload_kind_t *kind,char *name,size_t capacity,pn_book_id_t *digest){
 if(!t || !t->impl || !kind || !name || !capacity || !digest)return PN_INVALID;
 transfer_t *s=t->impl;lock(s);
 if(!s->install_count){unlock(s);return PN_EMPTY;}
 const size_t ring=sizeof s->installed/sizeof s->installed[0];size_t n=strlen(s->installed[s->install_first].name);
 if(n>=capacity){unlock(s);return PN_LIMIT;}
 *kind=s->installed[s->install_first].kind;memcpy(name,s->installed[s->install_first].name,n+1);*digest=s->installed[s->install_first].digest;
 s->install_first=(s->install_first+1u)%(unsigned)ring;s->install_count--;unlock(s);return PN_OK;
}
pn_status_t pn_device_transfer_network_result(pn_device_transfer_t *t,pn_status_t result,const char *saved_ssid){
 if(!t || !t->impl || !saved_ssid || strlen(saved_ssid)>PN_NETWORK_SSID_MAX)return PN_INVALID;
 transfer_t *s=t->impl;lock(s);strcpy(s->saved_ssid,saved_ssid);s->network_last=result;s->saving=false;unlock(s);return PN_OK;
}

unsigned pn_device_transfer_take_image_changes(pn_device_transfer_t *t,unsigned *overflow){if(overflow)*overflow=0;if(!t || !t->impl)return 0;transfer_t *s=t->impl;lock(s);unsigned bits=s->image_changes;if(overflow)*overflow=s->image_overflow;s->image_changes=s->image_overflow=0;unlock(s);return bits;}
