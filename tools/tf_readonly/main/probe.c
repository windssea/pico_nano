/* SPDX-License-Identifier: Apache-2.0
 * RAM 只读探针。不挂载文件系统，不进入应用逻辑。/ RAM-only reader. No filesystem mount or product startup.
 */
#include "allow.h"
#include "sdkconfig.h"
#include "driver/sdmmc_host.h"
#include "driver/sd_host.h"
#include "driver/usb_serial_jtag.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"
#include "pn_identity.h"
#include <string.h>
#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_APP_BUILD_TYPE_PURE_RAM_APP || CONFIG_SD_ENABLE_SDIO_SUPPORT || !CONFIG_ESP_SYSTEM_PANIC_PRINT_HALT
#error "Unexpected target, storage protocol or panic policy"
#endif

static bool app,ready,attempted;
static unsigned denied,last;
static sdmmc_card_t card;
static uint8_t buf[32768] __attribute__((aligned(64)));
extern esp_err_t __real_sd_host_slot_do_transaction(sd_host_slot_handle_t,sdmmc_command_t *);
esp_err_t __wrap_sd_host_slot_do_transaction(sd_host_slot_handle_t slot,sdmmc_command_t *cmd){
    bool prefix=app;app=false;
    if(!cmd || !ro_allow(cmd->opcode,cmd->arg,cmd->flags&SCF_CMD_READ,cmd->data!=NULL,
                         cmd->datalen,cmd->blklen,prefix) || (cmd->data && cmd->buflen<cmd->datalen)){
        denied++;last=cmd?cmd->opcode:UINT32_MAX;return ESP_ERR_NOT_SUPPORTED;
    }
    esp_err_t s=__real_sd_host_slot_do_transaction(slot,cmd);
    app=s==ESP_OK && !cmd->error && cmd->opcode==55;
    return s;
}
static esp_err_t begin(void){
    if(attempted)return ESP_ERR_INVALID_STATE;
    attempted=true;
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    host.flags=SDMMC_HOST_FLAG_1BIT|SDMMC_HOST_FLAG_DEINIT_ARG;
    host.max_freq_khz=SDMMC_FREQ_DEFAULT;
    sdmmc_slot_config_t cfg=SDMMC_SLOT_CONFIG_DEFAULT();
    cfg.width=1;cfg.clk=38;cfg.cmd=42;cfg.d0=44;
    cfg.d1=cfg.d2=cfg.d3=cfg.cd=cfg.wp=GPIO_NUM_NC;
    cfg.flags|=SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_err_t s=sdmmc_host_init();
    if(!s)s=sdmmc_host_init_slot(host.slot,&cfg);
    if(!s)s=sdmmc_card_init(&host,&card);
    if(!s && (!card.is_mem || card.is_mmc || card.csd.sector_size!=512 || denied))s=ESP_ERR_NOT_SUPPORTED;
    ready=!s;return s;
}
static uint32_t crc(const void *p,size_t n){return esp_rom_crc32_le(0,p,n);}
static bool send_bytes(const void *p,size_t n){
    return usb_serial_jtag_write_bytes(p,n,pdMS_TO_TICKS(5000))==(int)n;
}
static void serve(const uint32_t q[6]){
    uint32_t op=q[2],lba=q[3],count=q[4],len=0;
    esp_err_t s=ESP_ERR_INVALID_ARG;
    if(!op && !lba && !count)s=ESP_OK;
    if(op==1 && !lba && !count)s=ready?ESP_OK:begin();
    if(ready && !denied && (op==2 || op==3) && count && count<=(op==2?64u:2048u) &&
       lba<card.csd.capacity && count<=card.csd.capacity-lba){
        pn_identity_accumulator_t hash;pn_identity_accumulator_init(&hash);
        while(count){
            uint32_t n=count>64?64:count;
            s=sdmmc_read_sectors(&card,buf,lba,n);
            if(s || denied)break;
            if(op==3)pn_identity_accumulator_update(&hash,buf,n*512);
            lba+=n;count-=n;
        }
        if(!s && !denied){
            if(op==3){
                pn_book_id_t id;pn_identity_accumulator_finish(&hash,&id);
                memcpy(buf,id.sha256,32);len=32;
            }else len=q[4]*512;
        }
    }
    uint32_t reply[]={0x31524e50u,q[1],s,ready?card.csd.capacity:0,denied,last,len,crc(buf,len),0};
    reply[8]=crc(reply,32);
    if(send_bytes(reply,sizeof reply) && len)send_bytes(buf,len);
}
void app_main(void){
    usb_serial_jtag_driver_config_t cfg={.rx_buffer_size=512,.tx_buffer_size=4096};
    if(usb_serial_jtag_driver_install(&cfg)!=ESP_OK)return;
    uint32_t q[6];size_t used=0;
    for(;;){
        int n=usb_serial_jtag_read_bytes((uint8_t *)q+used,sizeof q-used,pdMS_TO_TICKS(250));
        if(n<=0){used=0;continue;}
        used+=n;
        if(used==sizeof q){
            if(q[0]==0x314f5250u && q[5]==crc(q,20))serve(q);
            used=0;
        }
    }
}
