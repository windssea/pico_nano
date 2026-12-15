/* SPDX-License-Identifier: Apache-2.0
 * 单线 SD 存储卡命令白名单，拒绝所有输出数据。/ One-bit SD memory allowlist, no outbound data phase.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

static inline bool ro_allow(uint32_t op,uint32_t arg,bool read,bool data,size_t bytes,size_t block,bool app){
    if(data || bytes || read){
        if(!data || !bytes || !read)return false;
        if(app)return !arg && ((op==51 && bytes==8 && block==8) || (op==13 && bytes==64 && block==64));
        return block==512 && ((op==17 && bytes==512) || (op==18 && bytes>512 && bytes<=32768 && bytes%512==0));
    }
    if(app)return op==41 || (op==6 && !arg);
    switch(op){
        case 0:case 2:case 3:return !arg;
        case 7:case 9:case 13:case 55:return !(arg&65535u);
        case 8:return arg==0x1aa;
        case 16:return arg==512;
        default:return false;
    }
}
