/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：主机/固件共用的外部静态 BSS 属性宏；仅可用于非 DMA、非 ISR、非 Flash 临界的静态未初始化对象。
 * English: Shared host/firmware external static BSS attribute macro; use only for non-DMA, non-ISR, non-flash-critical zero-initialized statics.
 */
#pragma once

#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#endif

#if defined(ESP_PLATFORM) && defined(CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY) && CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY
#include "esp_attr.h"
/// 将大型非 DMA/非 ISR 静态 BSS 对象放入 PSRAM，留出片内 DIRAM 给射频、DMA 与任务栈。
/// Place large non-DMA/non-ISR static BSS objects in PSRAM, keeping internal DIRAM for radio, DMA and task stacks.
#define PN_EXT_BSS_ATTR EXT_RAM_BSS_ATTR
#else
/// 主机端或未启用外部 BSS 时展开为空，保证核心与固件同源编译。
/// Expands to empty on hosts or when external BSS is disabled, keeping core and firmware single-source.
#define PN_EXT_BSS_ATTR
#endif
