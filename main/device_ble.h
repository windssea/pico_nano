/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）板级 NimBLE 适配最小骨架接口。
 * English: Minimal board-level NimBLE adapter skeleton interface for the pragmatic V1 BLE page turner.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// M1 骨架控制命令，仅按需触发，默认启动不开启射频。/ M1 skeleton control commands; triggered on demand, radio stays off at boot.
typedef enum {
    PN_DEVICE_BLE_CMD_NONE = 0, ///< 无操作 / No-op
    PN_DEVICE_BLE_CMD_START, ///< 初始化协议栈并启动 Host 任务 / Initialize stack and start host task
    PN_DEVICE_BLE_CMD_STOP, ///< 停止扫描与连接并反初始化协议栈 / Stop scan/link and deinitialize stack
    PN_DEVICE_BLE_CMD_SCAN_START, ///< 启动有界被动/主动扫描 / Start bounded discovery scan
    PN_DEVICE_BLE_CMD_SCAN_STOP, ///< 取消进行中的扫描 / Cancel active discovery scan
    PN_DEVICE_BLE_CMD_CONNECT, ///< 按地址建立连接 / Initiate connection by address
    PN_DEVICE_BLE_CMD_DISCONNECT, ///< 断开当前连接 / Terminate active connection
    PN_DEVICE_BLE_CMD_DISCOVER, ///< 枚举远端主服务 / Discover primary GATT services
    PN_DEVICE_BLE_CMD_READ_ATTR, ///< 读取远端特征或描述符 / Read remote characteristic or descriptor
    PN_DEVICE_BLE_CMD_WRITE_ATTR, ///< 写入远端特征或 CCCD / Write remote characteristic or CCCD
    PN_DEVICE_BLE_CMD_FORGET_PEER, ///< 删除指定设备持久绑定密钥 / Delete persisted bond for peer
} pn_device_ble_cmd_t;

/// M1 骨架单次控制请求载体。/ Single control request payload for the M1 adapter skeleton.
typedef struct {
    pn_device_ble_cmd_t cmd; ///< 命令类型 / Command kind
    uint8_t addr_type; ///< 蓝牙地址类型 / BLE address type
    uint8_t addr[6]; ///< 6 字节设备地址 / 6-byte device address
    int32_t duration_ms; ///< 扫描或建链超时（毫秒）/ Scan or connect timeout in milliseconds
    uint16_t attr_handle; ///< GATT 属性句柄 / GATT attribute handle
    uint16_t data_len; ///< 写入负载长度 / Write payload length
    uint8_t data[16]; ///< 有界写入负载 / Bounded write payload
} pn_device_ble_req_t;

/// 初始化适配层本地状态，不启动 BLE 射频或控制器。/ Initialize local adapter state without starting BLE radio or controller.
void pn_device_ble_init(void);

/// 执行单条适配命令；未启用 CONFIG_PN_BLE_TURNER 或 CMD_NONE 返回 0。/ Execute one adapter command; returns 0 on CMD_NONE or when CONFIG_PN_BLE_TURNER is disabled.
int pn_device_ble_exec(const pn_device_ble_req_t *req);

/// 查询当前固件是否编译入 NimBLE 翻页器适配层。/ Report whether the NimBLE page-turner adapter is compiled into this image.
bool pn_device_ble_is_compiled(void);

#ifdef __cplusplus
}
#endif
