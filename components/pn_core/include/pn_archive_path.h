/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <string.h>

/// 仅允许下划线开头的容器文件名带冒号，排除协议、盘符和目录。/ Permit colons only in underscore-prefixed archive basenames, excluding schemes, drives and directories.
static inline bool pn_archive_colons_valid(const char *path){
    const char *colon=strchr(path,':');
    if(!colon)return true;
    const char *slash=strrchr(path,'/');
    const char *name=slash?slash+1:path;
    return colon>name && *name=='_';
}
