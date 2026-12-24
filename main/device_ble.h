/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）ESP32-S3 板级 NimBLE Central/GATT 客户端适配与单射频仲裁接口。
 * English: ESP32-S3 board-level NimBLE Central/GATT client adapter and single-RF arbiter interface for the Pragmatic V1 BLE page turner.
 * 冻结：仅由 pn_ble_turner 同源状态机驱动决策；NimBLE 回调绝不绘制、不写存储、不阻塞；严禁调用 esp_bt_controller_mem_release。
 * Frozen: decisions live exclusively in shared pn_ble_turner; NimBLE callbacks never draw, write storage, or block; never call esp_bt_controller_mem_release.
 */
#pragma once

#include "pn_ble_turner.h"
#include "pn_storage.h"
#include "pn_reader_app.h"
#include "pn_settings_ui.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// 前置声明设备异步端口，避免头文件环依赖。/ Forward declaration of device async port to avoid header cycles.
typedef struct pn_device_ble_wake_ctx pn_device_ble_wake_ctx_t;

/// 诊断查询用的板级蓝牙只读快照（供 PNT 串口控制台读取）。/ Read-only board BLE diagnostic snapshot for the PNT serial console.
typedef struct {
    bool compiled;                    ///< 当前固件是否编入 NimBLE 翻页器 / Whether BLE turner is compiled in
    bool stack_running;               ///< NimBLE 协议栈与控制器是否正运行 / Whether NimBLE stack/controller is running
    bool wanted;                      ///< 用户持久总开关 / Persistent user enable intent
    pn_bt_state_t state;              ///< 当前生命周期状态 / Current lifecycle state
    pn_bt_block_reason_t block_reason;///< 当前暂停/阻塞原因 / Current suspend/block reason
    pn_bt_rf_owner_t rf_owner;        ///< 当前单射频所有者 / Current single-RF owner
    uint8_t active_slot;              ///< 当前目标设备槽（0..3，0xFF 无）/ Active target peer slot (0xFF none)
    uint8_t peer_count;               ///< 已登记非空设备槽数 / Non-empty paired slot count
    uint8_t scan_count;               ///< 当前扫描表条目数 / Discovery scan entry count
    pn_bt_pair_kind_t pair_kind;      ///< 当前配对弹窗类型 / Active pairing prompt kind
    bool encrypted;                   ///< 链路是否已加密 / Whether link is encrypted
    bool hid_verified;                ///< 是否已验证 HIDS 0x1812 / Whether HIDS 0x1812 is verified
    bool input_subscribed;            ///< 是否已订阅至少一条 Input CCCD / Whether at least one Input CCCD is subscribed
    uint8_t channel_count;            ///< 已验证 Input 通道数 / Verified Input channel count
    uint32_t radio_epoch;             ///< 当前射频代次 / Current radio epoch
    uint32_t conn_epoch;              ///< 当前连接代次 / Current connection epoch
    uint32_t emitted_actions;         ///< 累计派发阅读动作数 / Total emitted reading actions
    uint32_t dropped_stale;           ///< 丢弃过期代次事件数 / Dropped stale-epoch events
    uint32_t dropped_unready;         ///< 门禁未齐丢弃帧数 / Dropped frames while gate closed
    uint32_t start_count;             ///< 协议栈累计启动次数 / Total stack starts
    uint32_t stop_count;              ///< 协议栈累计停止次数 / Total stack stops
    uint32_t mem_refusals;            ///< 启动内存门禁拒绝次数 / Startup memory-gate refusal count
    uint32_t host_stack_hwm;          ///< nimble_host 最小剩余栈字节数（0 未知）/ nimble_host stack high-water mark (bytes, 0 unknown)
    uint32_t gate_internal_free;      ///< 最近门禁采样：INTERNAL|8BIT 可用字节 / Latest gate sample: INTERNAL|8BIT free bytes
    uint32_t gate_internal_largest;   ///< 最近门禁采样：INTERNAL|8BIT 最大连续块 / Latest gate sample: INTERNAL|8BIT largest block
    uint32_t gate_dma_free;           ///< 最近门禁采样：DMA|8BIT 可用字节 / Latest gate sample: DMA|8BIT free bytes
    uint32_t gate_dma_largest;        ///< 最近门禁采样：DMA|8BIT 最大连续块 / Latest gate sample: DMA|8BIT largest block
    uint32_t gate_psram_free;         ///< 最近门禁采样：SPIRAM|8BIT 可用字节 / Latest gate sample: SPIRAM|8BIT free bytes
    uint32_t gate_psram_largest;      ///< 最近门禁采样：SPIRAM|8BIT 最大连续块 / Latest gate sample: SPIRAM|8BIT largest block
    char notice[96];                  ///< 当前用户提示文案 / Latest user-facing notice
} pn_device_ble_diag_t;

/// 诊断查询用的扫描表副本。/ Bounded scan-table copy for diagnostic console queries.
typedef struct {
    size_t count;                            ///< 实际扫描条目数 / Number of scan entries
    pn_bt_scan_item_t items[PN_BT_MAX_SCAN]; ///< 扫描条目数组 / Scan entry array
} pn_device_ble_scan_copy_t;

/// 唤醒产品任务的回调签名（由 app_main 绑定 pn_device_async_wake）。/ Product-task wakeup callback bound by app_main.
typedef void (*pn_device_ble_wake_fn)(void *ctx);

#if defined(ESP_PLATFORM) && defined(CONFIG_PN_BLE_TURNER) && CONFIG_PN_BLE_TURNER

/// 初始化板级 BLE 适配器本地状态与同步对象；绝不在开机阶段打开射频。
/// Initialize board BLE adapter state and synchronization primitives without enabling RF at boot.
void pn_device_ble_init(pn_device_ble_wake_fn wake_fn, void *wake_ctx);

/// 查询当前固件是否编译入 NimBLE 翻页器适配层。/ Report whether the NimBLE page-turner adapter is compiled in.
bool pn_device_ble_is_compiled(void);

/// 在内部存储就绪后载入 ble_peers 与各槽 16 B 学习映射；不主动打开射频。
/// Load persisted ble_peers and per-slot 16 B learned maps once internal storage is ready; never opens RF eagerly.
void pn_device_ble_load_storage(pn_media_t *media, const char *dir);

/// 主循环周期推进（仅产品 owner 调用）：消费 NimBLE 事件/通知环、推进状态机与定时、落盘持久项、节流刷新设置 UI 并输出正文阅读动作。
/// Main-loop poll (product owner only): drains NimBLE queues, ticks state machine, persists changes, throttles Settings UI repaints, and emits reading actions.
void pn_device_ble_poll(pn_media_t *media, const char *dir, bool body_visible,
                        bool settings_ble_visible, int battery_pct, bool charging,
                        pn_settings_ui_t *settings_ui, uint64_t now_ms,
                        pn_reader_action_t *action_out, bool *ui_needs_present);

/// 处理设置页发出的 PN_SETUI_BLE_* 请求并立即同步视图快照；返回 true 表示已消费请求。
/// Handle a PN_SETUI_BLE_* request from Settings and sync the view snapshot; returns true if consumed.
/// 工具栏开关可传 NULL 设置页。/ The toolbar may pass NULL for Settings when toggling.
bool pn_device_ble_handle_settings_req(pn_media_t *media, const char *dir,
                                       pn_settings_ui_t *settings_ui, int req, uint64_t now_ms);

/// 将最新蓝牙视图快照推送到已打开的设置会话（仅刷新内存快照，不直接刷屏）。
/// Push the latest BLE view-model snapshot into an open Settings session without painting directly.
void pn_device_ble_sync_settings(pn_settings_ui_t *settings_ui, uint64_t now_ms);

/// 返回阅读工具栏短状态文案（关闭时为空串）。/ Return short Chinese toolbar status text (empty when disabled).
const char *pn_device_ble_toolbar_status(void);

/// 单射频仲裁入口（在任意 Wi-Fi/bootloader_random_enable 之前调用）：若 BLE 活动则同步拆栈并等待退出，严守 live_bt + live_wifi <= 1。
/// Single-RF acquire for Wi-Fi (called before bootloader_random_enable/esp_wifi_init): synchronously tears down BLE if active, enforcing live_bt + live_wifi <= 1.
bool pn_device_ble_wifi_acquire(uint32_t timeout_ms);

/// 归还 Wi-Fi 射频所有权（仅在 esp_wifi_deinit 成功后调用）：按最新 wanted 与页面上下文决定是否调度有限恢复。
/// Release Wi-Fi RF ownership (only after esp_wifi_deinit succeeds): schedules bounded BLE resume if wanted and context permits.
void pn_device_ble_wifi_release(void);

/// 锁屏前高优拆栈：屏蔽 BLE 输入、取消扫描/配对/学习并完成 NimBLE 完整停止与射频释放，蓝牙不作唤醒源。
/// Pre-lock priority teardown: blocks BLE input, cancels scan/pair/learn and finishes full NimBLE deinit before light sleep.
bool pn_device_ble_prepare_sleep(uint32_t timeout_ms);

/// 锁屏唤醒后调用：仅在回到无遮挡阅读正文、wanted=true 且存在已授权设备时启动有限回连。
/// Post-wake hook: starts bounded reconnect only when back on unoccluded reading body with wanted=true and an authorized peer.
void pn_device_ble_resume_from_sleep(bool in_reading_body, uint64_t now_ms);

/// 读取只读板级蓝牙诊断快照（线程安全，供 PNT 控制台调用）。/ Read thread-safe diagnostic snapshot for the PNT console.
void pn_device_ble_diag_snapshot(pn_device_ble_diag_t *out);

/// 读取当前扫描表副本（线程安全，供 PNT 控制台调用）。/ Read thread-safe discovery scan snapshot for the PNT console.
void pn_device_ble_diag_scan_copy(pn_device_ble_scan_copy_t *out);

#else

static inline void pn_device_ble_init(pn_device_ble_wake_fn wake_fn, void *wake_ctx) {
    (void)wake_fn;
    (void)wake_ctx;
}

static inline bool pn_device_ble_is_compiled(void) {
    return false;
}

static inline void pn_device_ble_load_storage(pn_media_t *media, const char *dir) {
    (void)media;
    (void)dir;
}

static inline void pn_device_ble_poll(pn_media_t *media, const char *dir, bool body_visible,
                                      bool settings_ble_visible, int battery_pct, bool charging,
                                      pn_settings_ui_t *settings_ui, uint64_t now_ms,
                                      pn_reader_action_t *action_out, bool *ui_needs_present) {
    (void)media;
    (void)dir;
    (void)body_visible;
    (void)settings_ble_visible;
    (void)battery_pct;
    (void)charging;
    (void)settings_ui;
    (void)now_ms;
    if (action_out) *action_out = PN_APP_OPEN;
    if (ui_needs_present) *ui_needs_present = false;
}

static inline bool pn_device_ble_handle_settings_req(pn_media_t *media, const char *dir,
                                                     pn_settings_ui_t *settings_ui, int req,
                                                     uint64_t now_ms) {
    (void)media;
    (void)dir;
    (void)settings_ui;
    (void)req;
    (void)now_ms;
    return false;
}

static inline void pn_device_ble_sync_settings(pn_settings_ui_t *settings_ui, uint64_t now_ms) {
    (void)settings_ui;
    (void)now_ms;
}

static inline const char *pn_device_ble_toolbar_status(void) {
    return "";
}

static inline bool pn_device_ble_wifi_acquire(uint32_t timeout_ms) {
    (void)timeout_ms;
    return true;
}

static inline void pn_device_ble_wifi_release(void) {}

static inline bool pn_device_ble_prepare_sleep(uint32_t timeout_ms) {
    (void)timeout_ms;return true;
}

static inline void pn_device_ble_resume_from_sleep(bool in_reading_body, uint64_t now_ms) {
    (void)in_reading_body;
    (void)now_ms;
}

static inline void pn_device_ble_diag_snapshot(pn_device_ble_diag_t *out) {
    if (out) {
        memset(out, 0, sizeof(*out));
        out->active_slot = 0xFFu;
    }
}

static inline void pn_device_ble_diag_scan_copy(pn_device_ble_scan_copy_t *out) {
    if (out) {
        memset(out, 0, sizeof(*out));
    }
}

#endif

#ifdef __cplusplus
}
#endif
