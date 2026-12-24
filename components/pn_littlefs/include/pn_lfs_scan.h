/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <dirent.h>
/// 本次枚举验证成功才写回大小。/ Report size only for a verified entry in this call.
struct dirent *pn_lfs_scan(DIR *dir,uint64_t *size);

/// 两层都必须确认普通文件与同名。/ Both layers must agree on a regular file and the exact name.
static inline uint64_t pn_lfs_verified_size(const struct dirent *entry,bool regular,bool valid,const char *name,bool captured_regular,uint64_t size){
    return entry && regular && valid && captured_regular && name && !strcmp(name,entry->d_name)?size:UINT64_MAX;
}
