/* SPDX-License-Identifier: Apache-2.0
 * 中文：S3内部PHY切换和独占SDMMC，退出先封住回调再排空；不修改复用驱动。
 * English: S3 internal PHY handoff and exclusive SDMMC, fencing/draining callbacks before teardown without modifying reused drivers. */
#include "device_usb.h"
#if defined(ESP_PLATFORM) || defined(PN_USB_BOARD_STUB)
#ifdef PN_USB_BOARD_STUB
#include "usb_board_stubs.h"
#else
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "read_pico_sd.h"
#include "device_card_presence.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_private/usb_phy.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "tusb.h"
#include "esp_mac.h"
#endif
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define PN_USB_TASK_STACK_SIZE 8192u ///< 给 TinyUSB 枚举、SCSI 警告日志与 SDMMC 读写留足片内栈余量 / Adequate internal stack headroom for TinyUSB enumeration, SCSI logs and SDMMC I/O
#define PN_USB_DIAG_MAGIC 0x504E5542u ///< "PNUB" RTC_NOINIT 魔数 / "PNUB" RTC_NOINIT magic
typedef struct {
    uint32_t magic;
    uint8_t stage;
    uint8_t ble_active;
    uint8_t prio_before;
    uint8_t reserved;
    int32_t last_err;
    uint32_t elapsed_ms;
    uint32_t notify_slot0;
    uint32_t internal_free;
    uint32_t dma_largest;
    uint32_t product_stack_hwm;
    uint32_t tusb_stack_hwm;
    uint32_t checksum;
} pn_usb_rtc_record_t;
#if defined(ESP_PLATFORM) && !defined(PN_USB_BOARD_STUB)
static RTC_NOINIT_ATTR pn_usb_rtc_record_t usb_rtc;
#else
static pn_usb_rtc_record_t usb_rtc;
#endif
static pn_device_usb_diag_t usb_diag_prev;
static int usb_boot_reset_reason;
static uint64_t usb_diag_start_ms;
static uint32_t usb_rtc_checksum(const pn_usb_rtc_record_t *r){
    const uint8_t *p=(const uint8_t *)r;
    uint32_t h=2166136261u;
    for(size_t i=0;i<offsetof(pn_usb_rtc_record_t,checksum);i++){h^=p[i];h*=16777619u;}
    return h;
}
static uint64_t usb_now_ms(void){
#if defined(ESP_PLATFORM) && !defined(PN_USB_BOARD_STUB)
    return (uint64_t)(esp_timer_get_time()/1000);
#else
    return 0;
#endif
}
static void usb_rtc_to_diag(const pn_usb_rtc_record_t *r,pn_device_usb_diag_t *out){
    if(!out)return;
    memset(out,0,sizeof *out);
    if(!r || r->magic!=PN_USB_DIAG_MAGIC || r->checksum!=usb_rtc_checksum(r))return;
    out->valid=true;out->stage=r->stage;out->ble_active=r->ble_active;out->prio_before=r->prio_before;
    out->last_err=r->last_err;out->elapsed_ms=r->elapsed_ms;out->notify_slot0=r->notify_slot0;
    out->internal_free=r->internal_free;out->dma_largest=r->dma_largest;
    out->product_stack_hwm=r->product_stack_hwm;out->tusb_stack_hwm=r->tusb_stack_hwm;
}
static void usb_rtc_commit(void){
    usb_rtc.magic=PN_USB_DIAG_MAGIC;
    usb_rtc.checksum=usb_rtc_checksum(&usb_rtc);
}
void pn_device_usb_diag_boot(void){
#if defined(ESP_PLATFORM) && !defined(PN_USB_BOARD_STUB)
    usb_boot_reset_reason=(int)esp_reset_reason();
#else
    usb_boot_reset_reason=0;
#endif
    usb_rtc_to_diag(&usb_rtc,&usb_diag_prev);
    memset(&usb_rtc,0,sizeof usb_rtc);
    usb_diag_start_ms=0;
    usb_rtc_commit();
}
void pn_device_usb_diag_mark(pn_usb_diag_stage_t stage,int32_t err,bool ble_active){
    uint64_t now=usb_now_ms();
    if(stage==PN_USB_DIAG_BEGIN_USB){
        memset(&usb_rtc,0,sizeof usb_rtc);
        usb_diag_start_ms=now;
        usb_rtc.ble_active=ble_active?1u:0u;
    }else if(ble_active){
        usb_rtc.ble_active=1u;
    }
    usb_rtc.stage=(uint8_t)stage;
    usb_rtc.last_err=err;
    usb_rtc.elapsed_ms=usb_diag_start_ms && now>=usb_diag_start_ms?(uint32_t)(now-usb_diag_start_ms):0u;
    usb_rtc_commit();
}
void pn_device_usb_diag_snapshot(int *reset_reason,pn_device_usb_diag_t *prev,pn_device_usb_diag_t *curr){
    if(reset_reason)*reset_reason=usb_boot_reset_reason;
    if(prev)*prev=usb_diag_prev;
    if(curr)usb_rtc_to_diag(&usb_rtc,curr);
}
static struct {
    sdmmc_card_t *card;
    usb_phy_handle_t serial;
    tinyusb_msc_storage_handle_t storage;
    bool host,msc,usb,remount_started,phy_changed;
    uint64_t disconnected_at;
} board;
// 模块常驻配置结构，避免 tinyusb_task_start 借用栈上 &config.descriptor 形成悬空指针。
// Module-resident configuration prevents tinyusb_task_start from borrowing a stack-local &config.descriptor pointer.
static tinyusb_config_t usb_config;
#ifndef PN_USB_BOARD_STUB
static char serial_number[13];
static const char *usb_strings[]={"\x09\x04","PicoNano","PicoNano TF Card",serial_number,"PicoNano TF Card"};
// 显式提供 MSC-only 设备与全速配置描述符，消除 tinyusb_descriptors_set 在子任务栈上输出两条 ESP_LOGW。
// Provide explicit MSC-only device and full-speed config descriptors so tinyusb_descriptors_set emits no ESP_LOGW on the task stack.
static const tusb_desc_device_t usb_dev_desc={
    .bLength=sizeof(tusb_desc_device_t),
    .bDescriptorType=TUSB_DESC_DEVICE,
    .bcdUSB=0x0200,
    .bDeviceClass=0x00,
    .bDeviceSubClass=0x00,
    .bDeviceProtocol=0x00,
    .bMaxPacketSize0=CFG_TUD_ENDPOINT0_SIZE,
    .idVendor=TINYUSB_ESPRESSIF_VID,
    .idProduct=0x4002,
    .bcdDevice=CONFIG_TINYUSB_DESC_BCD_DEVICE,
    .iManufacturer=0x01,
    .iProduct=0x02,
    .iSerialNumber=0x03,
    .bNumConfigurations=0x01
};
static const uint8_t usb_fs_cfg_desc[]={
    TUD_CONFIG_DESCRIPTOR(1,1,0,TUD_CONFIG_DESC_LEN+TUD_MSC_DESC_LEN,TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP,100),
    TUD_MSC_DESCRIPTOR(0,4,0x01,0x81,64)
};
#endif
static portMUX_TYPE gate_lock=portMUX_INITIALIZER_UNLOCKED;
static bool accepting;
static unsigned callbacks;
static bool enter_callback(void){bool yes;portENTER_CRITICAL(&gate_lock);yes=accepting;if(yes)callbacks++;portEXIT_CRITICAL(&gate_lock);return yes;}
static void leave_callback(void){portENTER_CRITICAL(&gate_lock);callbacks--;portEXIT_CRITICAL(&gate_lock);}
static bool fence_callbacks(void){portENTER_CRITICAL(&gate_lock);accepting=false;bool idle=callbacks==0;portEXIT_CRITICAL(&gate_lock);return idle;}
// 链接包装保留库的块读写实现；在停止时拒绝新回调，保护仍被读/写/容量查询借用的存储。
// Link wrappers retain library block I/O, rejecting new callbacks during stop and protecting storage borrowed by reads/writes/capacity queries.
extern int32_t __real_tud_msc_read10_cb(uint8_t,uint32_t,uint32_t,void *,uint32_t);
extern int32_t __real_tud_msc_write10_cb(uint8_t,uint32_t,uint32_t,uint8_t *,uint32_t);
extern bool __real_tud_msc_test_unit_ready_cb(uint8_t);
extern void __real_tud_msc_capacity_cb(uint8_t,uint32_t *,uint16_t *);
extern bool pn_usb_library_start_stop_cb(uint8_t,uint8_t,bool,bool);
int32_t __wrap_tud_msc_read10_cb(uint8_t l,uint32_t b,uint32_t o,void *p,uint32_t n){if(!enter_callback())return -1;int32_t r=__real_tud_msc_read10_cb(l,b,o,p,n);leave_callback();return r;}
int32_t __wrap_tud_msc_write10_cb(uint8_t l,uint32_t b,uint32_t o,uint8_t *p,uint32_t n){if(!enter_callback())return -1;int32_t r=__real_tud_msc_write10_cb(l,b,o,p,n);leave_callback();return r;}
bool __wrap_tud_msc_test_unit_ready_cb(uint8_t l){if(!enter_callback())return false;bool r=__real_tud_msc_test_unit_ready_cb(l);leave_callback();return r;}
void __wrap_tud_msc_capacity_cb(uint8_t l,uint32_t *b,uint16_t *n){if(!enter_callback()){*b=0;*n=512;return;}__real_tud_msc_capacity_cb(l,b,n);leave_callback();}
bool tud_msc_start_stop_cb(uint8_t l,uint8_t p,bool s,bool e){if(!enter_callback())return false;bool r=pn_usb_library_start_stop_cb(l,p,s,e);leave_callback();return r;}
void tud_msc_inquiry_cb(uint8_t l,uint8_t v[8],uint8_t p[16],uint8_t r[4]){(void)l;memset(v,' ',8);memset(p,' ',16);memset(r,' ',4);memcpy(v,"PicoNano",8);memcpy(p,"TF Card",7);memcpy(r,"066",3);}
static pn_status_t status(esp_err_t r){return r==ESP_OK?PN_OK:r==ESP_ERR_NO_MEM?PN_NO_MEMORY:r==ESP_ERR_NOT_FINISHED?PN_BUSY:PN_IO;}
// 启动阶段不得把 tinyusb_task_start 建任务失败的 ESP_ERR_NOT_FINISHED 映射为 PN_BUSY，否则会被外层反复重试并卡死在 board.host 守卫。
// Never map tinyusb_task_start's task-creation ESP_ERR_NOT_FINISHED to PN_BUSY during startup, or retries stick on the board.host guard.
static pn_status_t start_status(esp_err_t r){return r==ESP_OK?PN_OK:r==ESP_ERR_NO_MEM?PN_NO_MEMORY:PN_IO;}
static pn_status_t unmount_local(void *ctx){
    (void)ctx;board.remount_started=false;
    pn_device_usb_diag_mark(PN_USB_DIAG_UNMOUNT_START,0,false);
    pn_status_t presence=pn_device_card_presence();if(presence!=PN_OK){pn_device_usb_diag_mark(PN_USB_DIAG_UNMOUNT_START,(int32_t)presence,false);return presence;}
    read_pico_sd_info_t card={0};if(read_pico_sd_get_info(&card)!=ESP_OK || !card.mounted){pn_device_usb_diag_mark(PN_USB_DIAG_UNMOUNT_START,-1,false);return PN_IO;}
    esp_err_t r=read_pico_sd_sync();if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_UNMOUNT_START,(int32_t)r,false);return status(r);}
    // BSP同步后必须确认VFS路径已注销；旧挂载仍存在时绝不启动另一SD owner。
    // Confirm VFS removal after BSP sync; never start another SD owner while the old mount remains.
    uint64_t total,free_bytes;r=esp_vfs_fat_info("/sdcard",&total,&free_bytes);
    if(r==ESP_ERR_INVALID_STATE){pn_device_usb_diag_mark(PN_USB_DIAG_UNMOUNT_DONE,0,false);return PN_OK;}
    pn_device_usb_diag_mark(PN_USB_DIAG_UNMOUNT_START,(int32_t)r,false);
    return PN_IO;
}
static pn_status_t start_msc(void *ctx){
    (void)ctx;if(board.host || board.msc || board.usb || board.storage)return PN_BUSY;
    pn_status_t presence=pn_device_card_presence();if(presence!=PN_OK)return presence;
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();host.max_freq_khz=SDMMC_FREQ_DEFAULT;
    sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();slot.width=1;slot.clk=GPIO_NUM_38;slot.cmd=GPIO_NUM_42;slot.d0=GPIO_NUM_44;
    slot.d1=slot.d2=slot.d3=slot.cd=slot.wp=GPIO_NUM_NC;slot.flags|=SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_err_t r=sdmmc_host_init();if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_SD_HOST_INIT,(int32_t)r,false);return start_status(r);}board.host=true;
    r=sdmmc_host_init_slot(host.slot,&slot);if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_SD_HOST_INIT,(int32_t)r,false);return start_status(r);}
    pn_device_usb_diag_mark(PN_USB_DIAG_SD_HOST_INIT,0,false);
    board.card=calloc(1,sizeof *board.card);if(!board.card){pn_device_usb_diag_mark(PN_USB_DIAG_SD_CARD_INIT,(int32_t)ESP_ERR_NO_MEM,false);return PN_NO_MEMORY;}
    r=sdmmc_card_init(&host,board.card);
#if defined(ESP_PLATFORM) && !defined(PN_USB_BOARD_STUB)
    // 与 BSP 挂载策略一致：卸载后首次时钟协商偶发超时时等待 200 ms 重试一次。
    // Match BSP mount policy: retry once after 200 ms if post-unmount clock negotiation times out.
    if(r==ESP_ERR_TIMEOUT){vTaskDelay(pdMS_TO_TICKS(200));memset(board.card,0,sizeof *board.card);r=sdmmc_card_init(&host,board.card);}
#endif
    if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_SD_CARD_INIT,(int32_t)r,false);return start_status(r);}
    pn_device_usb_diag_mark(PN_USB_DIAG_SD_CARD_INIT,0,false);
    tinyusb_msc_driver_config_t msc={.user_flags.auto_mount_off=1};r=tinyusb_msc_install_driver(&msc);if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_MSC_DRIVER,(int32_t)r,false);return start_status(r);}board.msc=true;
    pn_device_usb_diag_mark(PN_USB_DIAG_MSC_DRIVER,0,false);
    tinyusb_msc_storage_config_t storage={.medium.card=board.card,.mount_point=TINYUSB_MSC_STORAGE_MOUNT_USB,.fat_fs={.do_not_format=true,.config.max_files=4}};
    r=tinyusb_msc_new_storage_sdmmc(&storage,&board.storage);if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_MSC_STORAGE,(int32_t)r,false);return start_status(r);}
    pn_device_usb_diag_mark(PN_USB_DIAG_MSC_STORAGE,0,false);
    usb_config=TINYUSB_DEFAULT_CONFIG();
    usb_config.task.size=PN_USB_TASK_STACK_SIZE;
#ifndef PN_USB_BOARD_STUB
    uint8_t mac[6];r=esp_efuse_mac_get_default(mac);if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_PHY_SWITCH,(int32_t)r,false);return start_status(r);}
    snprintf(serial_number,sizeof serial_number,"%02X%02X%02X%02X%02X%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    usb_config.descriptor.device=&usb_dev_desc;
    usb_config.descriptor.full_speed_config=usb_fs_cfg_desc;
    usb_config.descriptor.string=usb_strings;
    usb_config.descriptor.string_count=5;
#endif
    pn_device_usb_diag_mark(PN_USB_DIAG_PHY_SWITCH,0,false);
    if(board.serial){r=usb_del_phy(board.serial);if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_PHY_SWITCH,(int32_t)r,false);return start_status(r);}board.serial=NULL;board.phy_changed=true;}
    board.phy_changed=true;
#if defined(ESP_PLATFORM) && !defined(PN_USB_BOARD_STUB)
    // 无损采样槽 0 通知值、当前优先级与片内/DMA 内存余量，便于复盘启动现场。
    // Non-destructively sample slot 0 notification count, priority and internal/DMA headroom before installing TinyUSB.
    usb_rtc.notify_slot0=ulTaskNotifyValueClear(NULL,0);
    usb_rtc.prio_before=(uint8_t)uxTaskPriorityGet(NULL);
    usb_rtc.internal_free=(uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    usb_rtc.dma_largest=(uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
#endif
    pn_device_usb_diag_mark(PN_USB_DIAG_TUSB_INSTALL_ENTER,0,false);
    portENTER_CRITICAL(&gate_lock);accepting=true;portEXIT_CRITICAL(&gate_lock);
    r=tinyusb_driver_install(&usb_config);if(r!=ESP_OK){(void)fence_callbacks();pn_device_usb_diag_mark(PN_USB_DIAG_TUSB_INSTALL_ENTER,(int32_t)r,false);return start_status(r);}
    board.usb=true;board.disconnected_at=0;
#if defined(ESP_PLATFORM) && !defined(PN_USB_BOARD_STUB)
    usb_rtc.product_stack_hwm=(uint32_t)uxTaskGetStackHighWaterMark(NULL);
#if defined(INCLUDE_xTaskGetHandle) && INCLUDE_xTaskGetHandle
    TaskHandle_t tusb_task=xTaskGetHandle("TinyUSB");
    if(tusb_task)usb_rtc.tusb_stack_hwm=(uint32_t)uxTaskGetStackHighWaterMark(tusb_task);
#endif
#endif
    pn_device_usb_diag_mark(PN_USB_DIAG_TUSB_INSTALL_OK,0,false);
    return PN_OK;
}
static pn_status_t stop_msc(void *ctx,uint64_t now){
    (void)ctx;bool idle=fence_callbacks();
    if(board.usb && !board.disconnected_at){pn_device_usb_diag_mark(PN_USB_DIAG_STOP_BEGIN,0,false);tud_disconnect();board.disconnected_at=now+1u;return PN_BUSY;}
    if(!idle || (board.usb && now+1u-board.disconnected_at<150u))return PN_BUSY;
    // 库只在异步写入计数为零时删除storage；BUSY保持卡/PHY所有权供下次poll。
    // The library deletes storage only with zero deferred writes; BUSY retains card/PHY ownership for the next poll.
    esp_err_t r;
    if(board.storage){r=tinyusb_msc_delete_storage(board.storage);if(r==ESP_ERR_INVALID_STATE)return PN_BUSY;if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_STOP_BEGIN,(int32_t)r,false);return status(r);}board.storage=NULL;}
    if(board.usb){r=tinyusb_driver_uninstall();if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_STOP_BEGIN,(int32_t)r,false);return status(r);}board.usb=false;}
    if(board.msc){r=tinyusb_msc_uninstall_driver();if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_STOP_BEGIN,(int32_t)r,false);return status(r);}board.msc=false;}
    if(board.phy_changed && !board.serial){const usb_phy_config_t p={.controller=USB_PHY_CTRL_SERIAL_JTAG,.target=USB_PHY_TARGET_INT};r=usb_new_phy(&p,&board.serial);if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_STOP_BEGIN,(int32_t)r,false);return status(r);}board.phy_changed=false;}
    if(board.host){r=sdmmc_host_deinit();if(r!=ESP_OK){pn_device_usb_diag_mark(PN_USB_DIAG_STOP_BEGIN,(int32_t)r,false);return status(r);}board.host=false;}
    free(board.card);board.card=NULL;board.disconnected_at=0;
    pn_device_usb_diag_mark(PN_USB_DIAG_STOP_DONE,0,false);
    return PN_OK;
}
static pn_status_t remount_local(void *ctx){
    (void)ctx;if(pn_device_card_presence()==PN_STALE_MEDIA)return PN_STALE_MEDIA;
    if(!board.remount_started){esp_err_t r=read_pico_sd_remount();if(r!=ESP_OK && r!=ESP_ERR_NOT_FINISHED)return status(r);board.remount_started=true;}
    read_pico_sd_info_t card={0};esp_err_t r=read_pico_sd_get_info(&card);
    if(r==ESP_OK && card.mounted){pn_device_usb_diag_mark(PN_USB_DIAG_REMOUNT_DONE,0,false);return PN_OK;}
    return r==ESP_ERR_NOT_FINISHED?PN_BUSY:PN_IO;
}
static bool connected(void *ctx){(void)ctx;return board.usb && !board.disconnected_at && tud_mounted();}
pn_device_usb_port_t pn_device_usb_board_port(void){return (pn_device_usb_port_t){.unmount=unmount_local,.start=start_msc,.stop=stop_msc,.remount=remount_local,.connected=connected};}
#else
#include <string.h>
void pn_device_usb_diag_boot(void){}
void pn_device_usb_diag_mark(pn_usb_diag_stage_t stage,int32_t err,bool ble_active){(void)stage;(void)err;(void)ble_active;}
void pn_device_usb_diag_snapshot(int *reset_reason,pn_device_usb_diag_t *prev,pn_device_usb_diag_t *curr){
    if(reset_reason)*reset_reason=0;
    if(prev)memset(prev,0,sizeof *prev);
    if(curr)memset(curr,0,sizeof *curr);
}
pn_device_usb_port_t pn_device_usb_board_port(void){return (pn_device_usb_port_t){0};}
#endif
