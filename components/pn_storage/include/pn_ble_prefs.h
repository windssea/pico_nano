/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）紧凑 LittleFS A/B 持久化编解码（复用 pn_journal，不触碰 NVS、TF 或 PNGS）。
 * English: Compact LittleFS A/B journal persistence for the Pragmatic V1 BLE page turner (reuses pn_journal; never touches NVS, TF or PNGS).
 * 冻结：载荷严格 <= PN_JOURNAL_PAYLOAD_MAX (320 B)；PENDING 永不授权；未知 schema 拒绝覆盖。
 * Frozen: payloads strictly <= PN_JOURNAL_PAYLOAD_MAX (320 B); PENDING is never authorized; unknown schemas are never overwritten.
 */
#pragma once

#include "pn_journal.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PN_BT_ADDR_LEN 6u          ///< 蓝牙设备身份地址字节数 / BLE identity address byte length
#define PN_BT_NAME_MAX 32u         ///< 有界 UTF-8 设备名称字节上限 / Bounded UTF-8 device name max bytes
#define PN_BT_MAX_PEERS 4u         ///< 最多持久记录的翻页器设备槽数 / Maximum persisted page-turner peer slots
#define PN_BT_LEARN_SLOTS 4u       ///< 单台设备最多 4 个 16 B 学习映射 / Up to 4 learned 16 B mappings per peer
#define PN_BT_FRAME_MAX 16u        ///< 务实 V1 整帧学习与比对有界长度（16 B）/ Pragmatic V1 bounded frame length (16 B)

#define PN_BT_PEER_FLAG_HID     0x01u ///< 已确认 HIDS 0x1812 / Verified HIDS 0x1812
#define PN_BT_PEER_FLAG_STANDBY 0x02u ///< 允许厂商待机键触发锁屏 / Allow vendor standby key to trigger lock

/// 蓝牙设备稳定身份地址（地址类型 + 6 字节地址）。/ Stable BLE peer identity (address type + 6-byte address).
typedef struct {
    uint8_t type;                ///< 0=Public, 1=Random / 0=Public, 1=Random
    uint8_t val[PN_BT_ADDR_LEN]; ///< 6 字节身份地址 / 6-byte identity address
} pn_bt_addr_t;

/// 持久配对槽状态，严禁 PENDING 或 FORGET_PENDING 注入阅读动作。/ Persisted peer slot state; PENDING and FORGET_PENDING never inject actions.
typedef enum {
    PN_BT_PEER_EMPTY = 0,      ///< 空槽 / Empty slot
    PN_BT_PEER_PENDING,        ///< 用户刚选中待完成加密与 HID 订阅 / Selected by user, awaiting encryption and HID subscription
    PN_BT_PEER_ACTIVE,         ///< 已完成安全绑定与 HID 验证的授权设备 / Authorized peer with verified bond and HID
    PN_BT_PEER_FORGET_PENDING  ///< 已落盘忘记意图，等待删除密钥与清理映射 / Forget intent persisted, awaiting bond deletion and map cleanup
} pn_bt_peer_state_t;

/// 已知主流翻页器型号提示。/ Known mainstream page-turner model hints.
typedef enum {
    PN_BT_MODEL_NONE = 0,    ///< 未匹配已知型号，走标准 HID/学习 / Unrecognized model, use standard HID/learning
    PN_BT_MODEL_FREE2,       ///< Free 2 / Free 2
    PN_BT_MODEL_FREE3_R,     ///< Free3-R / Free3-R
    PN_BT_MODEL_SMART1_E,    ///< Smart 1-E / Smart 1-E
    PN_BT_MODEL_HBTR002_X,   ///< HBTR002-X / HBTR002-X
    PN_BT_MODEL_HBTR003_X,   ///< HBTR003-X / HBTR003-X
    PN_BT_MODEL_YUEXINGTONG  ///< 阅星瞳 / Yuexingtong
} pn_bt_model_t;

/// 翻页器归一化语义动作；不伪造触摸或物理 KEY2。/ Normalized page-turner semantic action; never fabricates touch or KEY2.
typedef enum {
    PN_BT_ACT_NONE = 0,      ///< 无动作 / No action
    PN_BT_ACT_PREVIOUS,      ///< 上一页（PN_APP_PREVIOUS）/ Previous page
    PN_BT_ACT_NEXT,          ///< 下一页（PN_APP_NEXT）/ Next page
    PN_BT_ACT_TOOLS,         ///< 打开阅读菜单（PN_APP_TOOLS）/ Open reading toolbar
    PN_BT_ACT_REFRESH,       ///< 立即全刷（PN_APP_REFRESH）/ Full refresh
    PN_BT_ACT_BOOKMARK,      ///< 添加/切换书签（PN_APP_BOOKMARK）/ Quick bookmark
    PN_BT_ACT_LOCK,          ///< 快捷锁屏（PN_APP_LOCK，需显式映射确认）/ Lock screen (requires explicit mapping)
    PN_BT_ACT_DISABLED,      ///< 显式禁用该帧，阻止回退内置解码 / Explicitly disabled learned frame, blocking built-in fallback
    PN_BT_ACT_PREV_CHAPTER = 8, ///< 上一章 / Previous chapter
    PN_BT_ACT_NEXT_CHAPTER = 9 ///< 下一章 / Next chapter
} pn_bt_action_t;

/// 单条 16 字节整帧学习映射。/ Single 16-byte whole-frame learned mapping.
typedef struct {
    pn_bt_action_t action;           ///< 绑定动作（含 PN_BT_ACT_DISABLED）/ Bound semantic action (including PN_BT_ACT_DISABLED)
    uint8_t report_id;               ///< 逻辑 Report ID / Logical report ID
    uint8_t channel_kind;            ///< 通道分类（pn_bt_channel_kind_t）/ Channel kind (pn_bt_channel_kind_t)
    uint8_t frame_len;               ///< 有效帧长（1..16 B）/ Exact frame byte length (1..16 B)
    uint8_t frame[PN_BT_FRAME_MAX];  ///< 完整原始帧字节 / Exact raw frame bytes
} pn_bt_learn_entry_t;

/// 单台设备的学习映射集合（含身份与槽代次防串槽）。/ Learned mapping set for one peer (bound to identity + slot_gen).
typedef struct {
    pn_bt_addr_t addr;                                ///< 目标设备稳定身份 / Target peer identity
    uint32_t slot_gen;                                ///< 所属设备槽代次 / Peer slot generation
    uint8_t count;                                    ///< 有效映射数（0..4）/ Valid entry count (0..4)
    pn_bt_learn_entry_t entries[PN_BT_LEARN_SLOTS];   ///< 学习映射槽 / Learned mapping entries
} pn_bt_peer_map_t;

/// 持久配对设备槽。/ Persisted paired peer slot.
typedef struct {
    pn_bt_peer_state_t state;         ///< 槽状态 / Slot state
    pn_bt_addr_t addr;                ///< 稳定身份地址 / Stable identity address
    uint32_t slot_gen;                ///< 单调递增槽代次，忘记/复用必递增 / Monotonic slot generation, incremented on forget/reuse
    pn_bt_model_t model;              ///< 型号提示 / Model hint
    uint8_t flags;                    ///< 标志位（PN_BT_PEER_FLAG_*）/ Peer flags (PN_BT_PEER_FLAG_*)
    char name[PN_BT_NAME_MAX];        ///< 有界 UTF-8 显示名 / Bounded UTF-8 display name
} pn_bt_peer_t;

/// 持久设备注册表快照。/ Persisted peer registry snapshot.
typedef struct {
    bool wanted;                            ///< 用户持久开关意图 / Persistent user enable intent
    uint8_t recent_slot;                    ///< 最近可用设备槽索引（0..3，0xFF 表示无）/ Most recently used active slot (0..3, 0xFF none)
    pn_bt_peer_t peers[PN_BT_MAX_PEERS];    ///< 固定 4 槽设备表 / Fixed 4-slot peer table
} pn_bt_registry_t;

/// 返回默认关闭且无配对设备的注册表。/ Return default disabled empty registry.
pn_bt_registry_t pn_ble_registry_default(void);

/// 绑定 ble_peers.a/.b 日志路径。/ Bind ble_peers.a/.b journal files.
pn_status_t pn_ble_peers_files(pn_journal_files_t *files, pn_media_t *media,
                               const pn_media_lease_t *lease, const char *dir, pn_journal_io_t *io);

/// 从日志加载 ble_peers；无记录返回 PN_EMPTY；未知版本返回 PN_UNSUPPORTED 且不改输出。/ Load ble_peers; EMPTY when absent, UNSUPPORTED on future schema without mutating output.
pn_status_t pn_ble_peers_load(const pn_journal_io_t *io, pn_bt_registry_t *out);

/// 校验并原子保存 ble_peers；若已有未知未来版本拒绝覆盖。/ Validate and atomically save ble_peers; refuses to overwrite unknown future schema.
pn_status_t pn_ble_peers_save(const pn_journal_io_t *io, const pn_bt_registry_t *reg);

/// 目录级读 ble_peers（无记录返回默认关闭态与 PN_OK）。/ Directory-level load of ble_peers (absent yields default disabled with PN_OK).
pn_status_t pn_ble_peers_load_dir(pn_media_t *media, const char *dir, pn_bt_registry_t *out);

/// 目录级写 ble_peers（自动申请并释放 WRITE 租约）。/ Directory-level save of ble_peers under a bounded WRITE lease.
pn_status_t pn_ble_peers_save_dir(pn_media_t *media, const char *dir, const pn_bt_registry_t *reg);

/// 绑定成对学习映射日志 ble_maps0.a/.b（槽 0–1）或 ble_maps1.a/.b（槽 2–3）。/ Bind paired learned-map journal ble_maps0 (slots 0-1) or ble_maps1 (slots 2-3).
pn_status_t pn_ble_maps_files(pn_journal_files_t *files, pn_media_t *media,
                              const pn_media_lease_t *lease, const char *dir,
                              unsigned pair_index, pn_journal_io_t *io);

/// 读取指定槽（0..3）的 16 B 学习映射，并严格核对 expected_addr 与 expected_slot_gen；不匹配或缺失返回 PN_EMPTY。
/// Load a slot's (0..3) 16 B learned map, strictly verifying expected_addr and expected_slot_gen; returns PN_EMPTY on mismatch or absence.
pn_status_t pn_ble_peer_map_load_dir(pn_media_t *media, const char *dir, uint8_t slot,
                                     const pn_bt_addr_t *expected_addr, uint32_t expected_slot_gen,
                                     pn_bt_peer_map_t *out);

/// 原子保存指定槽（0..3）的 16 B 学习映射（保留同对另一槽原记录）。/ Atomically save a slot's (0..3) 16 B learned map while preserving its paired sibling slot.
pn_status_t pn_ble_peer_map_save_dir(pn_media_t *media, const char *dir, uint8_t slot,
                                     const pn_bt_peer_map_t *map);

/// 清除指定槽（0..3）的 16 B 学习映射（保留同对另一槽原记录）。/ Clear a slot's (0..3) 16 B learned map while preserving its paired sibling slot.
pn_status_t pn_ble_peer_map_clear_dir(pn_media_t *media, const char *dir, uint8_t slot);

#ifdef __cplusplus
}
#endif
