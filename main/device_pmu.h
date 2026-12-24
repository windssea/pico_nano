/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "read_pico_pmu.h"
#include <stdbool.h>
#include <stdint.h>

/// 同一帧电量和充电状态 / Charge and capacity from one STATUS frame
typedef struct {
    bool valid; ///< 同帧有效 / Valid frame
    bool charging; ///< 正在充电 / Actively charging
    int percent; ///< 显示百分比，未知为 -1 / Display percent or -1 if unknown
    uint16_t soc_permille; ///< 原始千分比 / Raw permille
    uint16_t generation; ///< 状态代次 / STATUS generation
    uint32_t boot_id; ///< PMU 启动标识 / PMU boot identifier
} pn_device_battery_t;

/// 在启动输入任务前初始化 / Initialize before starting the input task
bool pn_device_pmu_init(void);
/// 轮询并在锁内复制 / Poll and copy under lock
esp_err_t pn_device_pmu_poll_copy(pmu_snapshot_t *out);
/// 命令及可选回读 / Command with optional readback
esp_err_t pn_device_pmu_cmd_copy(uint16_t code,const uint8_t *data,uint8_t size,pmu_snapshot_t *out);
/// 读电量，不修改界面 / Sample without publishing to UI
pn_device_battery_t pn_device_battery_sample(void);
/// 升级门槛使用原始值 / Check raw capacity for installation
static inline bool pn_device_battery_allows_ota(pn_device_battery_t b){return b.valid && b.soc_permille>=300u;}
/// 检查可见的稳态证据 / Check observable steady-state evidence
bool pn_device_pmu_quiet(const pmu_snapshot_t *s,uint32_t boot_id);
/// 就绪 / Ready
bool pn_device_pmu_ready(void);
/// 排空事件 / Drain events
void pn_device_pmu_drain_events(void);
/// 消费短按 / Consume short press
bool pn_device_pmu_take_key_short(void);
/// 消费唤醒 / Consume wake events
bool pn_device_pmu_take_key_wakeup(void);
/// 报告运行 / Report ready
esp_err_t pn_device_pmu_report_ready(void);
/// 读取标定 / Read calibration
esp_err_t pn_device_pmu_vcom_get(int *mv);
