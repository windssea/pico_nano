/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：PicoNano 蓝牙翻页器（务实 V1）纯 C11 同源核心：单射频仲裁、生命周期、协议解码与 16 字节整帧学习。
 * English: PicoNano BLE page-turner (Pragmatic V1) pure C11 shared core: single-RF arbitration, lifecycle, protocol decoding and 16-byte whole-frame learning.
 * 冻结：零 IDF/NVS/SDL/全局时钟依赖；仅由产品 owner 串行调用；所有异步事件均按代次核验。
 * Frozen: zero IDF/NVS/SDL/global-clock dependencies; serialized product-owner calls only; every asynchronous event is epoch-checked.
 */
#pragma once

#include "pn_ble_prefs.h"
#include "pn_reader_app.h"
#include "pn_types.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PN_BT_MAX_SCAN 24u             ///< 扫描表有界条目上限 / Bounded discovery scan table capacity
#define PN_BT_INPUT_MAX 64u            ///< 单条 GATT 通知负载接收上限（64 B）/ Maximum accepted single GATT notify payload (64 B)
#define PN_BT_MAX_CHANNELS 8u          ///< 单台已连设备最多登记的输入通道数 / Maximum registered input channels per active connection
#define PN_BT_EFFECTS_MAX 12u          ///< 单步状态转移最多输出的副作用意图数 / Maximum side-effect intents emitted by one step
#define PN_BT_RELEASE_MS 150u          ///< 无松开包合成 release 阈值（elapsed >= 150 ms）/ Synthetic release threshold (elapsed >= 150 ms)
#define PN_BT_BASELINE_MS 400u         ///< 学习向导静默基线采样时长（毫秒）/ Learning wizard quiet baseline duration (ms)
#define PN_BT_PAIR_TIMEOUT_MS 30000u   ///< 配对确认/只读展示超时（30 秒）/ Pairing prompt timeout (30 s)
#define PN_BT_LEARN_TIMEOUT_MS 15000u  ///< 学习向导单步等待按键超时（15 秒）/ Learning wizard per-step key wait timeout (15 s)
#define PN_BT_SCAN_DEFAULT_MS 15000u   ///< 限时主动扫描默认时长（15 秒）/ Default limited active scan duration (15 s)
#define PN_BT_RECONNECT_MAX 3u         ///< 有限回连最大尝试次数（1/4/12 秒）/ Maximum finite reconnect attempts (1/4/12 s)
#define PN_BT_REPORT_TYPE_INPUT 1u     ///< HID Report Reference 类型：Input / HID Report Reference type: Input

/// 生命周期主状态（12 态）。/ Primary lifecycle state (12 states).
typedef enum {
    PN_BT_OFF = 0,           ///< 已关闭 / Off
    PN_BT_STARTING,          ///< 正在启动协议栈 / Starting stack
    PN_BT_IDLE,              ///< 栈已就绪但未连接/未扫描 / Stack ready, idle
    PN_BT_SCANNING,          ///< 正在限时扫描附近翻页器 / Active limited scan
    PN_BT_CONNECTING,        ///< 正在建立 GAP 链路 / Establishing GAP link
    PN_BT_SECURING,          ///< 正在加密/配对验证 / Encrypting or pairing
    PN_BT_DISCOVERING,       ///< 正在枚举 HIDS 服务与特征 / Discovering HIDS services and characteristics
    PN_BT_SUBSCRIBING,       ///< 正在写 CCCD 订阅输入通道 / Writing CCCD to subscribe input channels
    PN_BT_READY,             ///< 已加密且已订阅，可放行正文输入 / Encrypted and subscribed, ready for body input
    PN_BT_STOPPING,          ///< 正在停止并等待拆栈回执 / Stopping stack, awaiting receipt
    PN_BT_SUSPENDED,         ///< 因 WiFi/睡眠/低电/低内存暂停（保留用户 wanted 意图）/ Suspended by policy while retaining wanted intent
    PN_BT_ERROR              ///< 启动或协议栈故障 / Startup or stack error
} pn_bt_state_t;

/// 会话级阻塞/暂停原因，与持久 wanted 分离。/ Session-scoped block reason, separate from persistent wanted intent.
typedef enum {
    PN_BT_BLOCK_NONE = 0,          ///< 无阻塞 / No block
    PN_BT_BLOCK_WIFI,              ///< 被 WiFi（传书/联网/校时/OTA）占用暂停 / Paused for WiFi activity
    PN_BT_BLOCK_SLEEP,             ///< 锁屏浅睡拆栈中 / Torn down for lock-screen sleep
    PN_BT_BLOCK_LOW_BATTERY,       ///< 低电量抑制 / Suppressed due to low battery
    PN_BT_BLOCK_LOW_MEMORY,        ///< 内部/DMA 内存不足拒绝启动或暂停 / Paused or refused due to low memory
    PN_BT_BLOCK_ERROR,             ///< 协议栈错误或启动失败 / Stack or startup error
    PN_BT_BLOCK_USER_DISCONNECTED  ///< 用户主动断开，不自动回连 / Explicitly disconnected by user
} pn_bt_block_reason_t;

/// 单射频所有者。/ Single RF hardware owner.
typedef enum {
    PN_BT_RF_NONE = 0, ///< 射频空闲 / RF idle
    PN_BT_RF_BLE,      ///< BLE 持有射频 / BLE owns RF
    PN_BT_RF_WIFI      ///< WiFi 持有射频 / WiFi owns RF
} pn_bt_rf_owner_t;

/// 务实 V1 配对提示类型（仅 Just Works 与只读 DISPLAY，不含 INPUT/NUMCMP）。/ Pragmatic V1 pairing prompt kind (Just Works and read-only DISPLAY only).
typedef enum {
    PN_BT_PAIR_NONE = 0,    ///< 无配对弹窗 / No active prompt
    PN_BT_PAIR_JUST_WORKS,  ///< 无验证码显式确认弹窗 / Explicit Just Works confirmation prompt
    PN_BT_PAIR_DISPLAY      ///< 6 位纯数字只读展示（保留前导零）/ Read-only 6-digit passkey display (leading zeros preserved)
} pn_bt_pair_kind_t;

/// 逻辑输入通道类型。/ Logical GATT input channel kind.
typedef enum {
    PN_BT_CH_UNKNOWN_INPUT = 0, ///< 通用/未分类 Input 通道 / Generic/unclassified Input channel
    PN_BT_CH_BOOT_KEYBOARD,     ///< HID Boot Keyboard Input (0x2A22) / HID Boot Keyboard Input (0x2A22)
    PN_BT_CH_REPORT_KEYBOARD,   ///< HID Report Keyboard (0x07) / HID Report Keyboard (0x07)
    PN_BT_CH_CONSUMER,          ///< HID Consumer Control (0x0C) / HID Consumer Control (0x0C)
    PN_BT_CH_VENDOR_INPUT       ///< 厂商自定义 Input 报告 / Vendor-defined Input report
} pn_bt_channel_kind_t;

/// 已验证输入通道描述。/ Verified GATT input channel descriptor.
typedef struct {
    uint16_t handle;           ///< 特征值句柄（仅当前连接有效，不持久化）/ Characteristic value handle (ephemeral, never persisted)
    uint8_t report_id;         ///< Report Reference ID（无 2908 时为 0）/ Report Reference ID (0 if absent)
    uint8_t report_type;       ///< Report Reference Type（必须为 1=Input）/ Report Reference Type (must be 1=Input)
    pn_bt_channel_kind_t kind; ///< 通道分类 / Channel classification
    bool subscribed;           ///< CCCD 是否已确认开启 / Whether CCCD notification is confirmed
} pn_bt_channel_t;

/// 单条扫描结果。/ Single discovery scan entry.
typedef struct {
    pn_bt_addr_t addr;            ///< 设备地址 / Peer address
    int8_t rssi;                  ///< 信号强度 dBm / Signal strength in dBm
    bool has_hid;                 ///< 是否广播 0x1812 HID UUID / Advertises 0x1812 HID UUID
    bool connectable;             ///< 是否可连接 / Connectable advertisement
    bool paired;                  ///< 是否在已配对表中 / Already in paired registry
    pn_bt_model_t model;          ///< 名称匹配的型号提示 / Name-matched model hint
    char name[PN_BT_NAME_MAX];    ///< 广播/扫描响应合并名称 / Merged ADV/SCAN_RSP name
} pn_bt_scan_item_t;

/// 学习向导阶段。/ Key-learning wizard phase.
typedef enum {
    PN_BT_LEARN_OFF = 0,      ///< 未在学习 / Not learning
    PN_BT_LEARN_BASELINE,     ///< 步骤 1：400 ms 静默基线采集 / Step 1: 400 ms quiet baseline capture
    PN_BT_LEARN_WAIT_PRESS,   ///< 等待第 1 次按下 / Waiting for first press
    PN_BT_LEARN_WAIT_RELEASE, ///< 等待松开或 150 ms 合成 release / Waiting for release or 150 ms synthetic release
    PN_BT_LEARN_VERIFY,       ///< 等待第 2 次复按验证一致性 / Waiting for second press to verify stability
    PN_BT_LEARN_REVIEW,       ///< 步骤 5：试按核对与保存 / Step 5: test-press review and save
    PN_BT_LEARN_WRITING,      ///< 持久化待确认 / Persistence awaiting confirmation
    PN_BT_LEARN_SAVE          ///< 已完成保存提交 / Saved and committed
} pn_bt_learn_phase_t;

/// 学习向导完整状态。/ Complete key-learning wizard state.
typedef struct {
    pn_bt_learn_phase_t phase;             ///< 当前向导阶段 / Current wizard phase
    uint8_t step_index;                    ///< 当前步骤：0基线、1上页、2下页、3可选1、4可选2、5核对 / Step index 0..5
    pn_bt_action_t target_action;          ///< 当前步骤待录动作 / Target action for current step
    pn_bt_action_t optional_choice;        ///< 可选步骤当前选中的扩展动作（TOOLS/REFRESH/BOOKMARK/LOCK）/ Selected optional action
    uint32_t conn_epoch;                   ///< 绑定的连接代次 / Bound connection epoch
    uint8_t peer_slot;                     ///< 绑定的设备槽 / Bound peer slot
    uint64_t step_started_ms;              ///< 本步骤开始单调时刻 / Monotonic timestamp when step began
    uint64_t last_frame_ms;                ///< 最近收到帧的单调时刻 / Monotonic timestamp of latest frame
    bool has_baseline;                     ///< 是否采到非零静止基线 / Whether a non-zero quiet baseline was captured
    uint8_t baseline_len;                  ///< 基线帧长 / Baseline frame length
    uint8_t baseline_report_id;            ///< 基线 Report ID / Baseline report ID
    uint8_t baseline[PN_BT_FRAME_MAX];     ///< 基线帧字节 / Baseline frame bytes
    bool has_first_press;                  ///< 是否已记录第 1 次按下 / Whether first press was captured
    pn_bt_learn_entry_t candidate;         ///< 当前待验证的候选帧 / Current candidate frame awaiting verification
    pn_bt_peer_map_t draft;                ///< 正在构造的整套学习草稿 / Draft mapping set under construction
    bool has_last_frame;                   ///< 是否有可展示的最近 16 B 帧 / Whether latest 16 B frame summary is valid
    uint8_t last_report_id;                ///< 最近帧 Report ID / Latest frame report ID
    uint8_t last_frame_len;                ///< 最近帧字节长 / Latest frame length
    uint8_t last_frame[PN_BT_FRAME_MAX];   ///< 最近帧字节 / Latest frame bytes
    pn_bt_action_t last_test_action;       ///< REVIEW 试按区命中结果（不触发真实翻页/锁屏）/ Test-press matched action in REVIEW
    bool timed_out;                        ///< 当前等待按键已超 15 s / Step timed out after 15 s
    char notice[96];                       ///< 向导当前中文引导/错误文案 / Current Chinese guidance or error text
} pn_bt_learn_state_t;

/// 解码器运行态（仅当前连接有效，断线或切设备必清零）。/ Decoder runtime state (ephemeral per connection; cleared on disconnect/peer switch).
typedef struct {
    pn_bt_model_t model;                   ///< 当前连接设备型号 / Active connection model
    bool allow_standby;                    ///< 是否允许内置待机键触发锁屏 / Allow built-in standby lock action
    uint8_t prev_kbd_keys[6];              ///< 上一帧键盘 6KRO 键码集合 / Previous keyboard 6KRO key set
    uint16_t prev_consumer_usage;          ///< 上一帧 Consumer usage / Previous Consumer usage
    uint8_t free2_locked_report_id;        ///< Free 2 首个有效按钮通道锁定 / Free 2 locked primary button report ID
    uint8_t free2_last_code;               ///< Free 2 3B 上一态 / Free 2 3-byte previous code
    uint8_t free3_last_code;               ///< Free3-R 3B 上一态 / Free3-R 3-byte previous code
    bool hbtr_touch_active;                ///< HBTR 触摸起始点是否有效 / Whether HBTR touch origin is active
    int16_t hbtr_x0;                       ///< HBTR 起始 X / HBTR origin X
    int16_t hbtr_y0;                       ///< HBTR 起始 Y / HBTR origin Y
    bool hbtr_standby_held;                ///< HBTR 待机键防连发锁 / HBTR standby edge latch
    bool raw_held;                         ///< 无松开包帧（学习/阅星瞳）是否处于按住态 / Whether non-release raw frame is held
    uint64_t raw_last_ms;                  ///< 最近 raw 帧单调时间 / Monotonic time of latest raw frame
    uint8_t raw_last_report_id;            ///< 最近 raw 帧 Report ID / Latest raw frame report ID
    uint8_t raw_last_len;                  ///< 最近 raw 帧长度 / Latest raw frame length
    uint8_t raw_last_bytes[PN_BT_FRAME_MAX]; ///< 最近 raw 帧内容 / Latest raw frame bytes
} pn_bt_decoder_t;

/// 状态机输出的纯副作用意图类型。/ Pure side-effect intent emitted by the state machine.
typedef enum {
    PN_BT_EFF_NONE = 0,
    PN_BT_EFF_START_STACK,      ///< 请求底层启动 NimBLE 协议栈 / Request transport to start NimBLE stack
    PN_BT_EFF_STOP_STACK,       ///< 请求底层停止并反初始化协议栈 / Request transport to stop and deinit stack
    PN_BT_EFF_START_SCAN,       ///< 请求限时主动扫描（duration_ms）/ Request limited active scan
    PN_BT_EFF_STOP_SCAN,        ///< 请求停止扫描 / Request scan stop
    PN_BT_EFF_CONNECT,          ///< 请求连接指定地址 / Request GAP connect to addr
    PN_BT_EFF_DISCONNECT,       ///< 请求断开当前连接 / Request GAP disconnect
    PN_BT_EFF_PAIR_ACCEPT,      ///< 接受当前 Just Works 配对 / Accept current Just Works pairing
    PN_BT_EFF_PAIR_REJECT,      ///< 拒绝/取消当前配对 / Reject or cancel current pairing
    PN_BT_EFF_DELETE_BOND,      ///< 从安全密钥库删除指定 peer / Delete peer bond from security store
    PN_BT_EFF_PERSIST_PEERS,    ///< 持久化 ble_peers 注册表 / Persist ble_peers registry
    PN_BT_EFF_PERSIST_MAP,      ///< 持久化指定槽的 16 B 学习映射 / Persist learned map for peer_slot
    PN_BT_EFF_CLEAR_MAP,        ///< 清除指定槽的 16 B 学习映射 / Clear learned map for peer_slot
    PN_BT_EFF_WIFI_GRANTED,     ///< 确认 BLE 已退出并授予 WiFi 射频令牌 / Confirm BLE exit and grant WiFi RF token
    PN_BT_EFF_SLEEP_READY,      ///< 确认 BLE 已拆栈可进入浅睡 / Confirm BLE teardown ready for light sleep
    PN_BT_EFF_READER_ACTION     ///< 向阅读正文派发归一化语义动作 / Dispatch normalized reading action to body
} pn_bt_effect_kind_t;

/// 单条副作用意图载体。/ Single side-effect intent payload.
typedef struct {
    pn_bt_effect_kind_t kind;        ///< 意图类型 / Effect kind
    uint32_t radio_epoch;            ///< 关联射频代次 / Associated radio epoch
    uint32_t conn_epoch;             ///< 关联连接代次 / Associated connection epoch
    uint32_t view_epoch;             ///< 关联视图代次 / Associated view epoch
    pn_bt_addr_t addr;               ///< 目标设备地址（CONNECT/DELETE_BOND）/ Target peer address
    uint8_t peer_slot;               ///< 目标槽号（PERSIST_MAP/CLEAR_MAP）/ Target peer slot
    int32_t duration_ms;             ///< 扫描时长（START_SCAN）/ Scan duration in ms
    pn_bt_action_t bt_action;        ///< BLE 语义动作 / BLE semantic action
    pn_reader_action_t reader_action;///< 对应阅读器语义动作 / Corresponding reader action
} pn_bt_effect_t;

/// 单步输出副作用列表。/ Bounded list of side effects emitted by one step.
typedef struct {
    size_t count;                              ///< 实际条数 / Number of emitted effects
    pn_bt_effect_t items[PN_BT_EFFECTS_MAX];   ///< 副作用条目 / Effect entries
} pn_bt_effects_t;

/// 输入到核心状态机的事件类型。/ Events fed into the core state machine.
typedef enum {
    PN_BT_EV_NONE = 0,
    PN_BT_EV_USER_SET_WANTED,    ///< 用户切总开关（wanted）/ User toggles master enable switch
    PN_BT_EV_USER_SCAN_START,    ///< 用户启动 15 s 扫描 / User starts 15 s scan
    PN_BT_EV_USER_SCAN_STOP,     ///< 用户停止扫描 / User stops scan
    PN_BT_EV_USER_CONNECT_SCAN,  ///< 用户点选扫描项配对连接（addr/name/model/has_hid）/ User selects scan item to pair
    PN_BT_EV_USER_CONNECT_PEER,  ///< 用户点选已配对槽连接（peer_slot）/ User connects selected paired slot
    PN_BT_EV_USER_DISCONNECT,    ///< 用户主动断开当前连接 / User explicitly disconnects
    PN_BT_EV_USER_PAIR_ACCEPT,   ///< 用户确认 Just Works 配对 / User accepts Just Works pairing
    PN_BT_EV_USER_PAIR_REJECT,   ///< 用户拒绝/取消配对 / User rejects/cancels pairing
    PN_BT_EV_USER_FORGET_PEER,   ///< 用户二次确认忘记指定槽（peer_slot）/ User confirms forgetting peer_slot
    PN_BT_EV_STACK_STARTED,      ///< 底层回执：Host 同步成功 / Transport receipt: stack started & synced
    PN_BT_EV_STACK_START_FAILED, ///< 底层回执：启动失败 / Transport receipt: stack start failed
    PN_BT_EV_STACK_STOPPED,      ///< 底层回执：协议栈已完整退出 / Transport receipt: stack fully stopped
    PN_BT_EV_ADV_REPORT,         ///< 扫描广告事件 / Discovery advertisement report
    PN_BT_EV_SCAN_DONE,          ///< 扫描自然结束或已取消 / Scan completed or cancelled
    PN_BT_EV_LINK_UP,            ///< GAP 建链成功（尚未加密）/ GAP link established (not yet encrypted)
    PN_BT_EV_LINK_DOWN,          ///< GAP 断连或建链失败 / GAP disconnected or connect failed
    PN_BT_EV_PAIR_REQUEST,       ///< 底层请求配对交互（JUST_WORKS / DISPLAY；其他类型 V1 拒绝）/ Transport pairing prompt
    PN_BT_EV_ENCRYPTED,          ///< 链路已加密且解析出稳定身份 / Link encrypted with resolved identity
    PN_BT_EV_SEC_FAILED,         ///< 加密/认证失败 / Security or authentication failed
    PN_BT_EV_HID_DISCOVERED,     ///< HIDS 与通道列表发现完成 / HIDS and input channels discovered
    PN_BT_EV_SUBSCRIBED,         ///< 输入通道 CCCD 订阅完成 / Input channel CCCD subscribed
    PN_BT_EV_BOND_DELETED,       ///< 安全库已完成删除指定 peer / Security store deleted peer bond
    PN_BT_EV_MEMORY_LOW,         ///< 堆能力门禁不足 / Capability heap gate refused
    PN_BT_EV_BATTERY_STATE       ///< 电量与充电状态更新 / Battery percent and charging update
} pn_bt_event_kind_t;

/// 状态机事件载体。/ State-machine input event payload.
typedef struct {
    pn_bt_event_kind_t kind;                  ///< 事件类型 / Event kind
    uint32_t radio_epoch;                     ///< 底层回执携带的射频代次（0 表示用户命令）/ Radio epoch from transport (0 for user cmd)
    uint32_t conn_epoch;                      ///< 底层回执携带的连接代次 / Connection epoch from transport
    bool wanted;                              ///< USER_SET_WANTED 开关值 / Master enable toggle value
    uint8_t peer_slot;                        ///< 目标设备槽（0..3）/ Peer slot index (0..3)
    pn_bt_addr_t addr;                        ///< 设备地址 / Peer address
    char name[PN_BT_NAME_MAX];                ///< 设备名称 / Peer name
    int8_t rssi;                              ///< 广播 RSSI / Advertisement RSSI
    bool has_hid;                             ///< 是否含 HID 服务 / Whether HID service is present
    bool connectable;                         ///< 是否可连接 / Whether connectable
    pn_bt_pair_kind_t pair_kind;              ///< 配对方式（V1 仅接受 JUST_WORKS/DISPLAY）/ Pairing kind
    bool pair_unsupported;                    ///< 底层收到 V1 不支持的 INPUT/NUMCMP 请求 / Unsupported INPUT/NUMCMP request
    uint32_t passkey;                         ///< DISPLAY 6 位数字码 / 6-digit passkey for DISPLAY
    size_t channel_count;                     ///< HID_DISCOVERED 通道数 / Discovered channel count
    pn_bt_channel_t channels[PN_BT_MAX_CHANNELS]; ///< 发现到的输入通道 / Discovered input channels
    int battery_percent;                      ///< 电量百分比（0..100，负值未知）/ Battery percentage (negative unknown)
    bool charging;                            ///< 是否正在充电 / Active charging state
    int error_code;                           ///< 可选错误码 / Optional error code
} pn_bt_event_t;

/// UI 冻结视图快照（供 pn_settings_ui 只读渲染，不访问射频或存储）。/ Frozen UI view model for paint-only rendering.
typedef struct {
    bool available;                              ///< 是否接入蓝牙控制层（false 时按未开启显示）/ Whether BLE controller is attached
    bool wanted;                                 ///< 用户持久总开关 / Persistent user enable intent
    pn_bt_state_t state;                         ///< 当前生命周期状态 / Current lifecycle state
    pn_bt_block_reason_t block_reason;           ///< 当前暂停/阻塞原因 / Current block reason
    pn_bt_rf_owner_t rf_owner;                   ///< 当前射频所有者 / Current RF owner
    uint8_t active_slot;                         ///< 当前连接或连接中的设备槽（0xFF 无）/ Active peer slot (0xFF none)
    uint8_t recent_slot;                         ///< 最近可用设备槽（0xFF 无）/ Recent slot (0xFF none)
    pn_bt_peer_t peers[PN_BT_MAX_PEERS];         ///< 4 槽已配对设备快照 / Snapshot of 4 paired peer slots
    bool has_learned_map[PN_BT_MAX_PEERS];       ///< 各槽是否已有 16 B 自定义学习映射 / Whether each slot has custom learned map
    size_t scan_count;                           ///< 扫描列表条目数 / Discovery scan entry count
    pn_bt_scan_item_t scan[PN_BT_MAX_SCAN];      ///< 扫描列表快照 / Discovery scan items
    uint32_t scan_remain_sec;                    ///< 扫描剩余秒数 / Remaining scan seconds
    pn_bt_pair_kind_t pair_kind;                 ///< 当前配对弹窗类型 / Active pairing prompt kind
    pn_bt_addr_t pair_addr;                      ///< 配对目标地址 / Pairing peer address
    char pair_name[PN_BT_NAME_MAX];              ///< 配对目标名称 / Pairing peer name
    char pair_passkey[7];                        ///< 零补齐 6 位配对码（仅 DISPLAY）/ Zero-padded 6-digit passkey (DISPLAY only)
    uint32_t pair_remain_sec;                    ///< 配对弹窗剩余秒数 / Remaining pairing prompt seconds
    pn_bt_learn_state_t learn;                   ///< 当前按键配置向导快照 / Active key-config wizard snapshot
    char notice[96];                             ///< 最新状态/错误反馈文案 / Latest status or error notice
} pn_bt_view_model_t;

/// 核心蓝牙状态机上下文（无动态堆分配，固定大小）。/ Core BLE state machine context (fixed size, zero heap allocations).
typedef struct {
    pn_bt_registry_t registry;                   ///< 持久设备注册表镜像 / Mirrored peer registry
    pn_bt_peer_map_t maps[PN_BT_MAX_PEERS];      ///< 各槽已加载的 16 B 学习映射 / Loaded 16 B learned maps per slot
    bool map_loaded[PN_BT_MAX_PEERS];            ///< 各槽是否已加载有效映射 / Whether each slot's learned map is valid

    pn_bt_state_t state;                         ///< 当前主状态 / Current lifecycle state
    pn_bt_block_reason_t block_reason;           ///< 当前阻塞原因 / Current block reason
    bool live_bt;                                ///< BLE 协议栈/控制器是否处于活动态 / Whether BLE stack/controller is live
    bool live_wifi;                              ///< WiFi 射频是否处于活动态 / Whether WiFi RF is live
    bool wifi_requested;                         ///< 是否存在待满足的 WiFi 射频请求 / Whether WiFi RF acquisition is pending
    bool sleep_requested;                        ///< 是否存在待满足的锁屏拆栈请求 / Whether sleep teardown is pending
    bool reading_body_visible;                   ///< 当前是否处于无模态遮挡的阅读正文 / Whether unoccluded reading body is active
    bool settings_visible;                       ///< 当前设置蓝牙页是否可见 / Whether BLE settings page is visible
    bool low_battery;                            ///< 低电门禁是否触发（<=10% 禁自动重连，>=15% 或充电解除）/ Low-battery suppression latch

    uint32_t radio_epoch;                        ///< 射频启停代次 / Radio start/stop epoch
    uint32_t conn_epoch;                         ///< 连接会话代次 / Connection session epoch
    uint32_t view_epoch;                         ///< 阅读视图/模态代次 / View/modal epoch

    uint8_t active_slot;                         ///< 当前目标设备槽（0..3，0xFF 无）/ Active target peer slot (0xFF none)
    bool link_up;                                ///< 1/5 门禁：物理链路已建立 / Gate 1/5: GAP link is up
    bool encrypted;                              ///< 2/5 门禁：链路已加密 / Gate 2/5: link is encrypted
    bool authorized_peer;                        ///< 3/5 门禁：对端是已授权 ACTIVE 身份 / Gate 3/5: peer is authorized ACTIVE identity
    bool hid_verified;                           ///< 4/5 门禁：已验证 HIDS 0x1812 与 Input 特征 / Gate 4/5: HIDS 0x1812 verified
    bool input_subscribed;                       ///< 5/5 门禁：至少一条预期 Input CCCD 订阅成功 / Gate 5/5: expected Input CCCD subscribed

    size_t channel_count;                        ///< 当前连接已登记通道数 / Registered channel count on active link
    pn_bt_channel_t channels[PN_BT_MAX_CHANNELS];///< 当前连接输入通道表 / Active link input channel table

    size_t scan_count;                           ///< 扫描表当前项数 / Current scan list count
    pn_bt_scan_item_t scan[PN_BT_MAX_SCAN];      ///< 扫描表 / Scan list
    uint64_t scan_deadline_ms;                   ///< 扫描截止时间 / Scan deadline
    uint64_t connection_deadline_ms;             ///< 当前连接阶段截止时间 / Deadline of the current connection phase

    pn_bt_pair_kind_t pair_kind;                 ///< 当前配对提示类型 / Active pairing prompt kind
    pn_bt_addr_t pair_addr;                      ///< 当前配对目标地址 / Active pairing target address
    char pair_name[PN_BT_NAME_MAX];              ///< 当前配对目标名称 / Active pairing target name
    char pair_passkey[7];                        ///< DISPLAY 零补齐 6 位码 / Zero-padded 6-digit passkey
    uint64_t pair_deadline_ms;                   ///< 配对 30 s 超时截止 / Pairing 30 s deadline

    bool reconnect_scheduled;                    ///< 是否排定了有限退避回连 / Whether finite backoff reconnect is scheduled
    uint8_t reconnect_attempts;                  ///< 当前轮已尝试回连次数（0..3）/ Reconnect attempts so far (0..3)
    uint64_t reconnect_at_ms;                    ///< 下次尝试回连单调时间 / Next reconnect attempt timestamp

    bool pending_scan_after_start;               ///< 协议栈就绪后立即开始扫描 / Start scan immediately once stack syncs
    uint8_t pending_connect_slot;                ///< 协议栈就绪后立即连接的槽（0xFF 无）/ Slot to connect once stack syncs
    bool pending_connect_from_scan;              ///< 是否为扫描新配对连接 / Whether pending connect is new scan pairing
    pn_bt_addr_t pending_connect_addr;           ///< 待连地址 / Pending connect address

    pn_bt_decoder_t decoder;                     ///< 协议解码器运行态 / Protocol decoder runtime
    pn_bt_learn_state_t learn;                   ///< 16 B 学习向导运行态 / 16 B learning wizard runtime

    uint32_t dropped_stale_events;               ///< 丢弃的过期代次事件计数 / Dropped stale-epoch event count
    uint32_t dropped_unready_frames;             ///< 门禁未齐时丢弃的通知帧计数 / Dropped frames while input gate closed
    uint32_t emitted_actions;                    ///< 累计派发的正文语义动作数 / Total dispatched reading actions
    char notice[96];                             ///< 当前状态/错误文案 / Latest user-facing notice
} pn_bt_sm_t;

/// 初始化核心状态机为 OFF 零态。/ Initialize core state machine to clean OFF state.
void pn_bt_sm_init(pn_bt_sm_t *sm);

/// 载入已持久化的注册表（仅在启动或恢复时调用；PENDING 永不自动放行）。/ Load persisted peer registry (on startup/recovery; PENDING never injects actions).
void pn_bt_sm_load_registry(pn_bt_sm_t *sm, const pn_bt_registry_t *reg);

/// 载入或校验某槽的 16 B 学习映射（仅当 identity 与 slot_gen 完全匹配时生效）。/ Apply a slot's 16 B learned map only when identity and slot_gen match exactly.
bool pn_bt_sm_apply_map(pn_bt_sm_t *sm, uint8_t slot, const pn_bt_peer_map_t *map);

/// 核心事件步进：纯状态转移并输出副作用意图，不直接做 IO/无线/UI。/ Core event step: pure state transition emitting side-effect intents.
void pn_bt_sm_step(pn_bt_sm_t *sm, const pn_bt_event_t *ev, uint64_t now_ms, pn_bt_effects_t *effects);

/// 单调时钟推进：处理扫描到期、配对 30 s 超时、1/4/12 s 有限回连、150 ms 合成 release、400 ms 基线与 15 s 学习超时。/ Monotonic clock tick for scan, 30 s pairing, 1/4/12 s reconnect, 150 ms release, 400 ms baseline and 15 s learn timeouts.
void pn_bt_tick(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects);

/// 馈入一条已复制的 GATT 通知负载（1..64 B），经严格 5 条件门禁、学习或解码后输出最多 1 条动作。/ Feed a copied GATT notify payload (1..64 B) through the 5-condition gate, learning or decoder.
pn_bt_action_t pn_bt_feed(pn_bt_sm_t *sm, uint32_t conn_epoch, uint16_t attr_handle,
                          const uint8_t *bytes, size_t len, uint64_t now_ms, pn_bt_effects_t *effects);

/// 申请 WiFi 射频所有权；若 BLE 仍在运行先下发停栈指令，严禁 live_bt + live_wifi > 1。/ Acquire WiFi RF ownership; stops BLE first if live, enforcing live_bt + live_wifi <= 1.
bool pn_bt_rf_acquire_wifi(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects);

/// 归还 WiFi 射频所有权；按最新 wanted 与阅读正文上下文决定是否有限回连。/ Release WiFi RF ownership; resumes bounded reconnect only when wanted and context allows.
void pn_bt_rf_release_wifi(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects);

/// 锁屏前准备：清 held、取消配对/学习/扫描并拆栈；返回 true 表示已可立即浅睡。/ Prepare for lock-screen sleep: clear held/pairing/learning/scan and tear down stack; returns true when immediately sleep-ready.
bool pn_bt_prepare_sleep(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects);

/// 锁屏唤醒：仅在回到无遮挡阅读正文且有已授权目标时才触发有限重连；蓝牙绝不唤醒锁屏。/ Resume after wake: starts bounded reconnect only when back in reading body with an active peer.
void pn_bt_resume_from_sleep(pn_bt_sm_t *sm, bool in_reading_body, uint64_t now_ms, pn_bt_effects_t *effects);

/// 更新阅读正文可见性并递增 view_epoch（打开模态/切书/切页必须设为 false）。/ Update reading-body visibility and bump view_epoch (false when modals/other screens open).
void pn_bt_set_reading_body(pn_bt_sm_t *sm, bool visible, uint64_t now_ms, pn_bt_effects_t *effects);

/// 更新蓝牙设置页可见性；离开页面自动取消扫描与未保存学习草稿。/ Update BLE settings visibility; leaving cancels scan and unsaved learning drafts.
void pn_bt_set_settings_visible(pn_bt_sm_t *sm, bool visible, uint64_t now_ms, pn_bt_effects_t *effects);

/// 启动 16 字节整帧学习向导（仅 READY 且已授权设备可用）。/ Start the 16-byte whole-frame learning wizard (READY authorized peer only).
pn_status_t pn_bt_learn_begin(pn_bt_sm_t *sm, uint64_t now_ms);

/// 学习向导：重新录入当前步骤。/ Learning wizard: retry current step.
pn_status_t pn_bt_learn_retry(pn_bt_sm_t *sm, uint64_t now_ms);

/// 学习向导：选择第 4 步的可选扩展动作（TOOLS/REFRESH/BOOKMARK/LOCK）。/ Learning wizard: choose optional action for step 4.
pn_status_t pn_bt_learn_select_optional(pn_bt_sm_t *sm, pn_bt_action_t action);

/// 学习向导：进入下一步、跳过可选步骤或在核对页提交保存。/ Learning wizard: advance, skip optional step, or save from review.
pn_status_t pn_bt_learn_next_or_save(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects);
/// 用已校验的存储结果完成保存。/ Complete a key-map save with the verified storage result.
void pn_bt_learn_save_result(pn_bt_sm_t *sm, const pn_bt_effect_t *request, pn_status_t status);

/// 学习向导：取消并丢弃草稿（不影响旧已保存映射）。/ Learning wizard: cancel and discard draft without touching saved mappings.
void pn_bt_learn_cancel(pn_bt_sm_t *sm);

/// 恢复指定设备槽的默认解码（只清除学习映射，不删除绑定密钥）。/ Restore default decoding for a peer slot (clears learned map only, keeps bond).
pn_status_t pn_bt_restore_default_map(pn_bt_sm_t *sm, uint8_t slot, pn_bt_effects_t *effects);

/// 查询 5 条件输入放行门禁是否全部满足。/ Query whether all 5 input-admission gates are satisfied.
bool pn_bt_input_gate_open(const pn_bt_sm_t *sm);

/// 生成冻结 UI 视图快照（只读，无副作用）。/ Produce a frozen read-only UI view-model snapshot.
void pn_bt_sm_snapshot(const pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_view_model_t *out);

/// 返回工具栏简短中文状态文案（关闭时为空串）。/ Return short Chinese toolbar status text (empty when disabled).
const char *pn_bt_toolbar_status(const pn_bt_sm_t *sm);
/// 格式化工具栏短状态，已连接时带设备名。/ Format short toolbar status with the connected peer name.
void pn_bt_toolbar_label(const pn_bt_sm_t *sm, char *out, size_t capacity);

/// 将 BLE 语义动作转换为阅读器标准动作（PN_APP_*）；无对应或 DISABLED 返回 false。/ Convert BLE semantic action to reader action (PN_APP_*); false for NONE/DISABLED.
bool pn_bt_action_to_reader(pn_bt_action_t action, pn_reader_action_t *out);

/// 比较两个蓝牙身份地址是否相等。/ Compare two BLE peer identities for equality.
bool pn_bt_addr_eq(const pn_bt_addr_t *a, const pn_bt_addr_t *b);

/// 判断地址是否为非全零有效地址。/ Check whether a BLE address is non-zero and valid.
bool pn_bt_addr_valid(const pn_bt_addr_t *a);

/// 格式化地址后两字节 4 位十六进制尾码（如 "3A7F"）。/ Format the last two address bytes as 4 uppercase hex digits (e.g. "3A7F").
void pn_bt_addr_tail_hex(const pn_bt_addr_t *a, char out[5]);

/// 按设备广播名严格区分大小写识别已知型号。/ Identify known mainstream models by case-sensitive advertisement name.
pn_bt_model_t pn_bt_detect_model(const char *name);

/// 内部纯解码接口（公开供主机单测直接做协议矩阵回归）。/ Pure protocol decoder entry (exposed for direct host matrix unit tests).
void pn_bt_decoder_reset(pn_bt_decoder_t *dec, pn_bt_model_t model, bool allow_standby);

/// 馈入单条已校验通道的输入报告，按务实 V1 优先级产出最多一条语义动作。/ Decode one verified Input-channel report under Pragmatic V1 priority, emitting at most one action.
pn_bt_action_t pn_bt_decode_report(pn_bt_decoder_t *dec, const pn_bt_peer_map_t *learned_map,
                                   const pn_bt_channel_t *channel, const uint8_t *bytes,
                                   size_t len, uint64_t now_ms);

/// 解码器时钟推进（150 ms 无松开合成 release，严格边界 elapsed >= 150）。/ Advance decoder monotonic clock (150 ms synthetic release at exact elapsed >= 150).
void pn_bt_decoder_tick(pn_bt_decoder_t *dec, uint64_t now_ms);

#ifdef __cplusplus
}
#endif
