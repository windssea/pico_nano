/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：PC SDL 模拟器虚拟 BLE 传输适配层：挂载与固件完全同源的 pn_bt_sm_t 与 pn_ble_prefs 持久化，按 --ble-script 夹具馈入原始广播/配对/GATT 通知帧，绝不绕过解码器。
 * English: Virtual BLE transport adapter for the PC SDL simulator: wires the shared pn_bt_sm_t and pn_ble_prefs persistence, feeding raw ADV/pairing/GATT notify fixtures from --ble-script without bypassing the decoder.
 */
#pragma once

#include "pn_ble_turner.h"
#include "pn_settings_ui.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PN_SIM_BLE_MAX_DEVS 8u
#define PN_SIM_BLE_MAX_STEPS 64u
#define PN_SIM_BLE_MAX_BONDS 8u

/// 虚拟周边设备定义（从 --ble-script 的 device 行解析）。/ Virtual peripheral definition parsed from --ble-script.
typedef struct {
    char name[PN_BT_NAME_MAX];
    pn_bt_addr_t addr;
    bool has_hid;
    int8_t rssi;
    pn_bt_pair_kind_t pair_kind;
    bool pair_unsupported;
    uint32_t passkey;
    size_t channel_count;
    pn_bt_channel_t channels[PN_BT_MAX_CHANNELS];
} pn_sim_ble_dev_t;

/// 脚本步进指令类型。/ Fixture step kind.
typedef enum {
    PN_SIM_BLE_STEP_NONE = 0,
    PN_SIM_BLE_STEP_NOTIFY,
    PN_SIM_BLE_STEP_TICK,
    PN_SIM_BLE_STEP_WIFI_ACQUIRE,
    PN_SIM_BLE_STEP_WIFI_RELEASE,
    PN_SIM_BLE_STEP_DISCONNECT,
    PN_SIM_BLE_STEP_MEMORY_LOW,
    PN_SIM_BLE_STEP_BATTERY
} pn_sim_ble_step_kind_t;

/// 单条 --ble-script 步进指令。/ Single --ble-script fixture step.
typedef struct {
    pn_sim_ble_step_kind_t kind;
    uint16_t handle;
    uint8_t bytes[PN_BT_INPUT_MAX];
    size_t len;
    uint64_t delta_ms;
    int battery_percent;
    bool charging;
} pn_sim_ble_step_t;

/// 模拟器虚拟 BLE 控制上下文。/ Simulator virtual BLE controller context.
typedef struct {
    pn_bt_sm_t sm;
    pn_media_t *state_media;
    const char *state_dir;
    uint64_t virtual_offset_ms;
    pn_sim_ble_dev_t devs[PN_SIM_BLE_MAX_DEVS];
    size_t dev_count;
    pn_bt_addr_t bonds[PN_SIM_BLE_MAX_BONDS];
    size_t bond_count;
    pn_sim_ble_step_t steps[PN_SIM_BLE_MAX_STEPS];
    size_t step_count;
    size_t step_cursor;
    bool awaiting_pair;
    pn_bt_addr_t active_addr;
    bool has_pending_action;
    pn_reader_action_t pending_action;
    bool ui_dirty;
} pn_sim_ble_t;

/// 在启动窗口前登记 --ble-script 路径（为空则禁用虚拟脚本，仍保留核心状态机）。/ Register --ble-script path before launching the window.
void pn_sim_ble_set_script(const char *path);

/// 初始化虚拟 BLE 控制器，从 state_dir 载入 ble_peers 与学习映射，并解析 --ble-script 夹具。/ Initialize virtual BLE controller, loading persisted peers/maps and parsing fixture script.
void pn_sim_ble_init(pn_sim_ble_t *ble, pn_media_t *state_media, const char *state_dir, uint64_t now_ms);

/// 获取含虚拟时钟偏移的单调时间。/ Return monotonic clock including virtual tick offsets.
uint64_t pn_sim_ble_now(const pn_sim_ble_t *ble, uint64_t sdl_now_ms);

/// 执行 pn_settings_ui 发起的蓝牙请求并同步视图模型。/ Execute a BLE request emitted by pn_settings_ui and sync view model.
bool pn_sim_ble_handle_settings_req(pn_sim_ble_t *ble, pn_settings_ui_t *settings, int req, uint64_t sdl_now_ms);

/// 将最新冻结视图模型注入设置页。/ Push frozen BLE view model into Settings UI.
void pn_sim_ble_sync_settings(const pn_sim_ble_t *ble, pn_settings_ui_t *settings, uint64_t sdl_now_ms);

/// 推进核心状态机时钟。/ Advance core state machine timers.
void pn_sim_ble_tick(pn_sim_ble_t *ble, uint64_t sdl_now_ms);

/// 执行 --ble-script 中的下一条步进指令（供测试脚本 ble-step 触发）。/ Execute next step from --ble-script fixture.
bool pn_sim_ble_run_next_step(pn_sim_ble_t *ble, uint64_t sdl_now_ms);

/// 更新阅读正文可见性。/ Update reading body visibility.
void pn_sim_ble_set_reading_body(pn_sim_ble_t *ble, bool visible, uint64_t sdl_now_ms);

/// 更新设置页蓝牙可见性。/ Update BLE settings visibility.
void pn_sim_ble_set_settings_visible(pn_sim_ble_t *ble, bool visible, uint64_t sdl_now_ms);

/// 锁屏前拆栈（保证睡眠期间蓝牙绝不唤醒或翻页）。/ Tear down BLE before lock-screen sleep.
void pn_sim_ble_prepare_sleep(pn_sim_ble_t *ble, uint64_t sdl_now_ms);

/// 锁屏唤醒后按是否回到阅读正文决定有限回连。/ Resume after lock wake according to reading-body visibility.
void pn_sim_ble_resume_from_sleep(pn_sim_ble_t *ble, bool in_reading_body, uint64_t sdl_now_ms);

/// 消费一条经真实解码器与 5 条件门禁产出的阅读器动作。/ Consume one reader action produced by the real decoder and 5-condition gate.
bool pn_sim_ble_take_reader_action(pn_sim_ble_t *ble, pn_reader_action_t *out);

#ifdef __cplusplus
}
#endif
