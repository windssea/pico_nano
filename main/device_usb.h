/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_storage.h"
/// USB交接与恢复阶段。/ USB handoff and recovery phases.
typedef enum {
    PN_USB_STARTING, ///< 准备并移交 / Prepare and hand off
    PN_USB_READY, ///< 主机可访问 / Host access enabled
    PN_USB_STOPPING, ///< 停止回调和驱动 / Stop callbacks and drivers
    PN_USB_RESTORING, ///< 本地非破坏重挂 / Non-destructive local remount
    PN_USB_FAILED, ///< 保留状态供重试 / Retained state for retry
    PN_USB_DONE ///< 完整释放 / Fully released
} pn_device_usb_phase_t;
/// USB端口操作；仅产品owner调用，stop成功保证回调和卡访问已排空。/ USB port operations on product owner; successful stop guarantees drained callbacks/card access.
typedef struct {
    void *ctx; ///< 端口上下文 / Port context
    pn_status_t (*unmount)(void *ctx); ///< 同步卸载本地FAT / Sync and unmount local FAT
    pn_status_t (*start)(void *ctx); ///< 开始独占MSC / Start exclusive MSC
    pn_status_t (*stop)(void *ctx,uint64_t now); ///< 可重试停止屏障 / Retryable stop barrier
    pn_status_t (*remount)(void *ctx); ///< 非破坏重挂，BUSY表示尚在探测 / Non-destructive remount, BUSY while probing
    bool (*connected)(void *ctx); ///< 真实主机枚举状态 / Actual host enumeration state
} pn_device_usb_port_t;
/// 不可移动的USB交接状态；不向应用暴露块设备。/ Immovable USB handoff state; no block-device access for applications.
typedef struct {
    pn_device_usb_port_t port; ///< 板级或主机端口 / Board or host port
    pn_media_t *media; ///< 独占的TF服务 / Exclusive TF service
    pn_media_lease_t lease; ///< USB租约 / USB lease
    pn_device_usb_phase_t phase; ///< 对外状态 / Visible phase
    pn_status_t error; ///< 最后错误 / Last error
    uint64_t media_id; ///< 重挂的介质标识 / Identity for reattachment
    bool open,stop_requested,unmounted,backend,detached,released; ///< 所有权阶段 / Ownership stages
} pn_device_usb_t;
/// 已关闭全部TF消费者后进入；失败不启动端口。/ Enter after closing all TF consumers; failures never start the port.
pn_status_t pn_device_usb_open(pn_device_usb_t *usb,pn_media_t *media,pn_device_usb_port_t port);
/// 推进一个交接阶段；失败保留所有权供停止重试。/ Advance one handoff stage; failures retain ownership for stop retry.
pn_status_t pn_device_usb_poll(pn_device_usb_t *usb,uint64_t now);
/// 请求结束或重试停止，完成前不允许导航/睡眠。/ Request end or retry stop; no navigation/sleep before completion.
void pn_device_usb_request_stop(pn_device_usb_t *usb);
/// 仅完整停止后关闭状态。/ Close state only after the complete barrier.
pn_status_t pn_device_usb_close(pn_device_usb_t *usb);
/// 当前运行环境的端口；主机默认不可用。/ Port for this runtime, unavailable by default on host.
pn_device_usb_port_t pn_device_usb_board_port(void);
/// USB 启动与退出阶段诊断里程碑（保存在 RTC_NOINIT 供异常重启后复盘）。
/// USB startup and teardown diagnostic milestones persisted in RTC_NOINIT for post-reboot inspection.
typedef enum {
    PN_USB_DIAG_NONE = 0,          ///< 未进入 USB 传输 / USB transfer not started
    PN_USB_DIAG_BEGIN_USB,         ///< 点击进入 begin_usb / Entered begin_usb
    PN_USB_DIAG_BLE_STOPPED,       ///< 已请求暂停 BLE / BLE pause completed
    PN_USB_DIAG_FONT_HANDOFF,      ///< 已释放外置字体交接 / External fonts released for handoff
    PN_USB_DIAG_PAINT_PREP,        ///< 已完成准备页首刷 / Preparation page painted
    PN_USB_DIAG_RAILS_OFF,         ///< 已关断墨水屏高压轨 / Display boost rails powered off
    PN_USB_DIAG_UNMOUNT_START,     ///< 开始卸载本地 FAT / Starting local FAT unmount
    PN_USB_DIAG_UNMOUNT_DONE,      ///< 本地 FAT 卸载完成 / Local FAT unmount finished
    PN_USB_DIAG_SD_HOST_INIT,      ///< SDMMC 主机与槽初始化 / SDMMC host and slot initialized
    PN_USB_DIAG_SD_CARD_INIT,      ///< SD 卡重新初始化完成 / SD card re-initialized
    PN_USB_DIAG_MSC_DRIVER,        ///< TinyUSB MSC 驱动已安装 / TinyUSB MSC driver installed
    PN_USB_DIAG_MSC_STORAGE,       ///< MSC SDMMC 存储已绑定 / MSC SDMMC storage bound
    PN_USB_DIAG_PHY_SWITCH,        ///< 准备切换内部 USB PHY / Switching internal USB PHY
    PN_USB_DIAG_TUSB_INSTALL_ENTER,///< 即将调用 tinyusb_driver_install / Entering tinyusb_driver_install
    PN_USB_DIAG_TUSB_INSTALL_OK,   ///< tinyusb_driver_install 返回成功 / tinyusb_driver_install succeeded
    PN_USB_DIAG_USB_READY,         ///< 状态机进入 READY / State machine entered READY
    PN_USB_DIAG_PAINT_READY,       ///< 完成状态变化重绘 / Repainted USB status view
    PN_USB_DIAG_STOP_BEGIN,        ///< 开始停止 MSC 与恢复 PHY / Starting MSC teardown and PHY restore
    PN_USB_DIAG_STOP_DONE,         ///< MSC 与 PHY 恢复完成 / MSC teardown and PHY restore finished
    PN_USB_DIAG_REMOUNT_DONE,      ///< 本地 TF 重挂完成 / Local TF remount finished
    PN_USB_DIAG_USB_FAILED         ///< 进入失败保护态 / Entered failed state
} pn_usb_diag_stage_t;
/// 跨软复位/异常重启保留的 USB 阶段诊断快照（零动态分配，不写 NVS/TF）。
/// USB phase diagnostic snapshot preserved across soft/panic reboots without dynamic allocation or NVS/TF writes.
typedef struct {
    bool valid;                    ///< 魔数与校验通过 / Magic and checksum valid
    uint8_t stage;                 ///< 最近到达的 pn_usb_diag_stage_t / Latest reached pn_usb_diag_stage_t
    uint8_t ble_active;            ///< 进入 USB 前 BLE 协议栈是否处于运行态 / Whether BLE stack was running before USB
    uint8_t prio_before;           ///< 安装 TinyUSB 前产品任务优先级 / Product task priority before tinyusb_driver_install
    int32_t last_err;              ///< 最近一次原始错误码 / Latest raw error code
    uint32_t elapsed_ms;           ///< 自 begin_usb 起耗时（毫秒）/ Elapsed milliseconds since begin_usb
    uint32_t notify_slot0;         ///< 安装前无损读取的槽 0 通知计数 / Non-destructive task notification slot 0 value before install
    uint32_t internal_free;        ///< 安装前片内 8-bit 可用堆字节 / Internal 8-bit free heap bytes before install
    uint32_t dma_largest;          ///< 安装前 DMA 最大连续块字节 / Largest DMA-capable block bytes before install
    uint32_t product_stack_hwm;    ///< 安装后产品任务最小剩余栈字节 / Product task stack high-water mark after install
    uint32_t tusb_stack_hwm;       ///< 安装后 TinyUSB 任务最小剩余栈字节（0 未知）/ TinyUSB task stack high-water mark (0 if unavailable)
} pn_device_usb_diag_t;
/// 开机调用一次：捕获上次重启原因与 RTC_NOINIT 中的 USB 阶段快照，再清零本次运行记录。
/// Call once at boot: capture reset reason and previous RTC_NOINIT USB trace, then reset the live trace.
void pn_device_usb_diag_boot(void);
/// 记录当前 USB 阶段里程碑与错误码（不阻塞，不触碰串口或存储）。
/// Record the current USB stage milestone and error code without blocking or touching serial/storage.
void pn_device_usb_diag_mark(pn_usb_diag_stage_t stage,int32_t err,bool ble_active);
/// 读取开机捕获的复位原因、上次启动快照与本次启动快照。
/// Read boot reset reason, previous-boot snapshot, and current-boot snapshot.
void pn_device_usb_diag_snapshot(int *reset_reason,pn_device_usb_diag_t *prev,pn_device_usb_diag_t *curr);
