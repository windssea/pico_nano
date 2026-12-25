/* SPDX-License-Identifier: Apache-2.0
 * 中文：真实板级代码的回调栅栏、异步写排空、PHY和失败重试。/ English: real board-code callback fences, deferred writes, PHY and failure retries. */
#include "usb_board_stubs.h"
#include <assert.h>
#include <string.h>
static bool mounted=true,host,msc,usb,storage,deferred,remount_busy,phy_fail,callback_stop;
static esp_err_t install_result=ESP_OK;
static const tinyusb_config_t *last_install_cfg;
static unsigned last_task_size;
static unsigned order,storage_at,usb_at,msc_at,phy_at,host_at;
static pn_device_usb_port_t port;
static pn_status_t presence_result=PN_OK;
pn_status_t pn_device_card_presence(void){return presence_result;}
esp_err_t read_pico_sd_get_info(read_pico_sd_info_t *i){i->mounted=mounted;return remount_busy?ESP_ERR_NOT_FINISHED:ESP_OK;}
esp_err_t read_pico_sd_sync(void){assert(mounted);mounted=false;return ESP_OK;}
esp_err_t read_pico_sd_remount(void){assert(!host && !usb && !storage);mounted=true;return ESP_OK;}
esp_err_t esp_vfs_fat_info(const char *p,uint64_t *a,uint64_t *b){(void)p;(void)a;(void)b;return mounted?ESP_OK:ESP_ERR_INVALID_STATE;}
esp_err_t sdmmc_host_init(void){assert(!mounted && !host);host=true;return ESP_OK;}
esp_err_t sdmmc_host_init_slot(int s,const sdmmc_slot_config_t *c){assert(s==1 && c->width==1 && c->clk==38 && c->cmd==42 && c->d0==44);return ESP_OK;}
esp_err_t sdmmc_card_init(const sdmmc_host_t *h,sdmmc_card_t *c){assert(h->max_freq_khz==20000);c->valid=1;return ESP_OK;}
esp_err_t sdmmc_host_deinit(void){assert(!msc && !storage && !usb);host=false;host_at=++order;return ESP_OK;}
esp_err_t tinyusb_msc_install_driver(const tinyusb_msc_driver_config_t *c){assert(c->user_flags.auto_mount_off);msc=true;return ESP_OK;}
esp_err_t tinyusb_msc_new_storage_sdmmc(const tinyusb_msc_storage_config_t *c,tinyusb_msc_storage_handle_t *h){assert(c->fat_fs.do_not_format && c->mount_point==0 && c->medium.card->valid);storage=true;*h=&storage;return ESP_OK;}
esp_err_t tinyusb_msc_delete_storage(tinyusb_msc_storage_handle_t h){assert(h && storage);if(deferred)return ESP_ERR_INVALID_STATE;storage=false;storage_at=++order;return ESP_OK;}
esp_err_t tinyusb_msc_uninstall_driver(void){assert(!storage && !usb);msc=false;msc_at=++order;return ESP_OK;}
esp_err_t tinyusb_driver_install(const tinyusb_config_t *c){assert(c);last_install_cfg=c;last_task_size=c->task.size;if(install_result!=ESP_OK)return install_result;usb=true;return ESP_OK;}
esp_err_t tinyusb_driver_uninstall(void){assert(!storage);usb=false;usb_at=++order;return ESP_OK;}
esp_err_t usb_new_phy(const usb_phy_config_t *c,usb_phy_handle_t *h){assert(c->controller==1 && !usb);if(phy_fail)return ESP_FAIL;*h=&order;phy_at=++order;return ESP_OK;}
esp_err_t usb_del_phy(usb_phy_handle_t h){assert(h && !usb);return ESP_OK;}
bool tud_mounted(void){return usb;}
bool tud_disconnect(void){assert(usb);return true;}
int32_t __real_tud_msc_read10_cb(uint8_t l,uint32_t b,uint32_t o,void *p,uint32_t n){(void)l;(void)b;(void)o;(void)p;assert(storage);if(callback_stop){assert(port.stop(NULL,200)==PN_BUSY);assert(storage);}return (int32_t)n;}
int32_t __real_tud_msc_write10_cb(uint8_t l,uint32_t b,uint32_t o,uint8_t *p,uint32_t n){(void)l;(void)b;(void)o;(void)p;assert(storage);return (int32_t)n;}
bool __real_tud_msc_test_unit_ready_cb(uint8_t l){(void)l;return storage;}
void __real_tud_msc_capacity_cb(uint8_t l,uint32_t *b,uint16_t *n){(void)l;assert(storage);*b=100;*n=512;}
bool pn_usb_library_start_stop_cb(uint8_t l,uint8_t p,bool s,bool e){(void)l;(void)p;(void)s;(void)e;return true;}
extern int32_t __wrap_tud_msc_read10_cb(uint8_t,uint32_t,uint32_t,void *,uint32_t);
extern int32_t __wrap_tud_msc_write10_cb(uint8_t,uint32_t,uint32_t,uint8_t *,uint32_t);
extern bool tud_msc_start_stop_cb(uint8_t,uint8_t,bool,bool);
extern void tud_msc_inquiry_cb(uint8_t,uint8_t *,uint8_t *,uint8_t *);
int main(void){
    port=pn_device_usb_board_port();
    uint8_t vendor[8],product[16],revision[4];tud_msc_inquiry_cb(0,vendor,product,revision);
    assert(!memcmp(vendor,"PicoNano",8) && !memcmp(product,"TF Card",7));
    presence_result=PN_IO;assert(port.unmount(NULL)==PN_IO && mounted && !host);
    presence_result=PN_STALE_MEDIA;assert(port.unmount(NULL)==PN_STALE_MEDIA && mounted && !host);
    presence_result=PN_OK;
    const tinyusb_config_t *first_cfg=NULL;
    for(unsigned i=0;i<3;i++){
        pn_device_usb_diag_mark(PN_USB_DIAG_BEGIN_USB,0,i==1);
        assert(port.unmount(NULL)==PN_OK && port.start(NULL)==PN_OK && port.connected(NULL));
        assert(last_task_size==8192u);
        if(!first_cfg)first_cfg=last_install_cfg;
        else assert(last_install_cfg==first_cfg);
        pn_device_usb_diag_t curr={0};pn_device_usb_diag_snapshot(NULL,NULL,&curr);
        assert(curr.valid && curr.stage==PN_USB_DIAG_TUSB_INSTALL_OK && curr.ble_active==(i==1?1u:0u));
        callback_stop=true;assert(__wrap_tud_msc_read10_cb(0,0,0,NULL,512)==512);callback_stop=false;
        assert(__wrap_tud_msc_write10_cb(0,0,0,NULL,512)==-1);
        assert(!tud_msc_start_stop_cb(0,0,false,true));
        deferred=true;assert(port.stop(NULL,351)==PN_BUSY && storage && host);
        deferred=false;phy_fail=true;assert(port.stop(NULL,400)==PN_IO && host && !storage && !usb && !msc);
        phy_fail=false;assert(port.stop(NULL,450)==PN_OK && !host);
        assert(storage_at<usb_at && usb_at<msc_at && msc_at<phy_at && phy_at<host_at);
        remount_busy=true;assert(port.remount(NULL)==PN_BUSY);remount_busy=false;assert(port.remount(NULL)==PN_OK);
    }
    // 开机快照应完整保留上次未完成的 USB 阶段记录，再清空本次记录。
    // Boot snapshot must preserve the previous boot's interrupted USB stage before clearing live state.
    pn_device_usb_diag_mark(PN_USB_DIAG_BEGIN_USB,0,true);
    pn_device_usb_diag_mark(PN_USB_DIAG_TUSB_INSTALL_ENTER,ESP_ERR_NOT_FINISHED,false);
    pn_device_usb_diag_boot();
    {pn_device_usb_diag_t prev={0},curr={0};pn_device_usb_diag_snapshot(NULL,&prev,&curr);
     assert(prev.valid && prev.stage==PN_USB_DIAG_TUSB_INSTALL_ENTER && prev.last_err==ESP_ERR_NOT_FINISHED && prev.ble_active==1u);
     assert(curr.valid && curr.stage==PN_USB_DIAG_NONE);}
    // tinyusb_driver_install 返回 ESP_ERR_NOT_FINISHED（如任务创建失败）必须转失败态而非 PN_BUSY，且停止屏障能完整回收资源。
    // tinyusb_driver_install returning ESP_ERR_NOT_FINISHED must fail (never PN_BUSY) and allow full teardown via the stop barrier.
    install_result=ESP_ERR_NOT_FINISHED;
    assert(port.unmount(NULL)==PN_OK && port.start(NULL)==PN_IO && !usb && storage && msc && host);
    assert(port.stop(NULL,500)==PN_OK && !storage && !msc && !host);
    assert(port.remount(NULL)==PN_OK && mounted);
    install_result=ESP_OK;
    return 0;
}
