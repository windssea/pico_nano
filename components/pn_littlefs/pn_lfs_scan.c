/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_lfs_scan.h"
#include "littlefs/lfs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
typedef struct {
    TaskHandle_t owner; ///< 调用者 / Calling task
    struct lfs_info info; ///< 最后一次底层结果 / Last underlying result
    bool valid; ///< 成功读取 / Successful read
} capture_t;
static _Thread_local capture_t *armed;
int __real_lfs_dir_read(lfs_t *,lfs_dir_t *,struct lfs_info *);
int __wrap_lfs_dir_read(lfs_t *fs,lfs_dir_t *dir,struct lfs_info *info){
    int res=__real_lfs_dir_read(fs,dir,info);
    capture_t *slot=armed;
    if(slot && slot->owner==xTaskGetCurrentTaskHandle()){
        slot->valid=res>0;
        if(slot->valid)slot->info=*info;
    }
    return res;
}
struct dirent *pn_lfs_scan(DIR *dir,uint64_t *size){
    capture_t slot={.owner=xTaskGetCurrentTaskHandle()};
    *size=UINT64_MAX;
    armed=&slot;
    struct dirent *entry=readdir(dir);
    armed=NULL;
    *size=pn_lfs_verified_size(entry,entry && entry->d_type==DT_REG,slot.valid,slot.info.name,
                               slot.info.type==LFS_TYPE_REG,slot.info.size);
    return entry;
}
