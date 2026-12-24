/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_alloc.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if !defined(ESP_PLATFORM) || defined(CONFIG_PN_TEST_CONSOLE)
#define PN_DUAL_DIAG 1
#include <stdio.h>
#include <stdatomic.h>
extern atomic_bool pn_dual_enabled; ///< 默认关闭，仅诊断命令开启 / Off until enabled by a diagnostic command
extern _Thread_local const char *pn_origin; ///< 绘制请求源 / Paint origin
extern _Thread_local uint64_t pn_anchor; ///< 页面源位置 / Source position
/// 线程内临时标记。/ Temporary thread-local attribution.
#define PN_ORIGIN(kind,at) do {pn_origin=(kind);pn_anchor=(at);}while(0)
/// 不记录路径或指针。/ Never log paths or pointers.
#define PN_TRACE(...) do {if(atomic_load_explicit(&pn_dual_enabled,memory_order_relaxed))printf(__VA_ARGS__);}while(0)
/// 控制层快照，绝不从分配器内部遍历。/ Controller snapshot, never traverse inside allocation.
void pn_dual_memory(pn_pool_t *,const char *);
#else
#define PN_DUAL_DIAG 0
#define PN_TRACE(...) ((void)0)
#define PN_ORIGIN(kind,at) ((void)0)
#define pn_dual_memory(pool,where) ((void)0)
#endif
