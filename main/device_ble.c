/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）M1 最小 NimBLE Central 链接骨架。
 * English: Pragmatic V1 M1 minimal NimBLE Central link skeleton for the BLE page turner.
 * 冻结：默认启动不打开蓝牙射频；仅在显式命令下访问 NimBLE API，禁止在回调内做 UI 或存储写入。
 * Frozen: boot never activates BLE radio; NimBLE APIs run only on explicit commands, and callbacks never touch UI or storage.
 */
#include "device_ble.h"

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#if defined(ESP_PLATFORM) && defined(CONFIG_PN_BLE_TURNER) && CONFIG_PN_BLE_TURNER

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_hs_id.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"

#include <string.h>

static const char *BLE_TAG = "pn_ble";

typedef struct {
    bool initialized; ///< 协议栈是否已完成 nimble_port_init / Whether nimble_port_init succeeded
    bool synced; ///< Host 与 Controller 是否已同步 / Whether host-controller sync completed
    uint8_t own_addr_type; ///< 推断出的本机地址类型 / Inferred own BLE address type
    uint16_t conn_handle; ///< 当前活动连接句柄 / Active connection handle
    uint16_t hid_start_handle; ///< 发现到的 HID 主服务起始句柄 / Discovered HID primary service start handle
    uint16_t hid_end_handle; ///< 发现到的 HID 主服务结束句柄 / Discovered HID primary service end handle
    uint16_t chr_val_handle; ///< 候选特征值句柄 / Candidate characteristic value handle
    uint16_t cccd_handle; ///< 候选 CCCD 句柄 / Candidate CCCD handle
    uint16_t last_rx_len; ///< 最近通知或读取的字节数 / Byte count of latest notify or read
    uint8_t last_rx_buf[16]; ///< 有界最近接收帧缓冲 / Bounded latest RX frame buffer
    int last_reset_reason; ///< 最近 Host 复位原因 / Latest host reset reason
    TaskHandle_t host_task; ///< NimBLE Host 任务句柄 / NimBLE host task handle
} pn_ble_state_t;

static pn_ble_state_t s_ble;

static void ble_host_task(void *param) {
    (void)param;
    nimble_port_run();
    s_ble.host_task = NULL;
    vTaskDelete(NULL);
}

static void ble_on_reset(int reason) {
    s_ble.synced = false;
    s_ble.last_reset_reason = reason;
    ESP_LOGW(BLE_TAG, "NimBLE reset reason=%d", reason);
}

static void ble_on_sync(void) {
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGW(BLE_TAG, "ensure_addr rc=%d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_ble.own_addr_type);
    if (rc != 0) {
        ESP_LOGW(BLE_TAG, "id_infer_auto rc=%d", rc);
        return;
    }
    s_ble.synced = true;
}

static int ble_gatt_attr_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                            struct ble_gatt_attr *attr, void *arg) {
    (void)conn_handle;
    (void)arg;
    if (error && error->status == 0 && attr && attr->om) {
        uint16_t len = OS_MBUF_PKTLEN(attr->om);
        if (len > sizeof(s_ble.last_rx_buf)) {
            len = sizeof(s_ble.last_rx_buf);
        }
        if (len > 0 && os_mbuf_copydata(attr->om, 0, len, s_ble.last_rx_buf) == 0) {
            s_ble.last_rx_len = len;
        }
    }
    return 0;
}

static int ble_disc_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc,
                           void *arg) {
    (void)conn_handle;
    (void)chr_val_handle;
    (void)arg;
    if (error && error->status == 0 && dsc) {
        if (ble_uuid_u16(&dsc->uuid.u) == 0x2902u) {
            s_ble.cccd_handle = dsc->handle;
        }
    }
    return 0;
}

static int ble_disc_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           const struct ble_gatt_chr *chr, void *arg) {
    (void)arg;
    if (!error) {
        return 0;
    }
    if (error->status == 0 && chr) {
        if ((chr->properties & BLE_GATT_CHR_PROP_NOTIFY) != 0 && s_ble.chr_val_handle == 0) {
            s_ble.chr_val_handle = chr->val_handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE && s_ble.chr_val_handle != 0 &&
        s_ble.chr_val_handle < s_ble.hid_end_handle) {
        (void)ble_gattc_disc_all_dscs(conn_handle, s_ble.chr_val_handle,
                                      s_ble.hid_end_handle, ble_disc_dsc_cb, NULL);
    }
    return 0;
}

static int ble_disc_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           const struct ble_gatt_svc *service, void *arg) {
    (void)arg;
    if (!error) {
        return 0;
    }
    if (error->status == 0 && service) {
        if (ble_uuid_u16(&service->uuid.u) == 0x1812u) {
            s_ble.hid_start_handle = service->start_handle;
            s_ble.hid_end_handle = service->end_handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE && s_ble.hid_start_handle != 0 &&
        s_ble.hid_start_handle <= s_ble.hid_end_handle) {
        (void)ble_gattc_disc_all_chrs(conn_handle, s_ble.hid_start_handle,
                                      s_ble.hid_end_handle, ble_disc_chr_cb, NULL);
    }
    return 0;
}

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg) {
    (void)arg;
    if (!event) {
        return 0;
    }
    switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
        struct ble_hs_adv_fields fields;
        memset(&fields, 0, sizeof(fields));
        (void)ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data);
        break;
    }
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            struct ble_gap_conn_desc desc;
            s_ble.conn_handle = event->connect.conn_handle;
            if (ble_gap_conn_find(s_ble.conn_handle, &desc) == 0) {
                (void)ble_gap_security_initiate(s_ble.conn_handle);
            }
        } else {
            s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_ble.hid_start_handle = 0;
        s_ble.hid_end_handle = 0;
        s_ble.chr_val_handle = 0;
        s_ble.cccd_handle = 0;
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status == 0) {
            (void)ble_gattc_disc_all_svcs(event->enc_change.conn_handle, ble_disc_svc_cb, NULL);
        }
        break;
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (event->notify_rx.om) {
            uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);
            if (len > 0 && len <= sizeof(s_ble.last_rx_buf)) {
                if (os_mbuf_copydata(event->notify_rx.om, 0, len, s_ble.last_rx_buf) == 0) {
                    s_ble.last_rx_len = len;
                }
            }
        }
        break;
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        struct ble_sm_io pkey;
        memset(&pkey, 0, sizeof(pkey));
        pkey.action = event->passkey.params.action;
        if (pkey.action == BLE_SM_IOACT_NUMCMP) {
            pkey.numcmp_accept = 1;
        }
        (void)ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        break;
    }
    default:
        break;
    }
    return 0;
}

static int ble_start_stack(void) {
    if (s_ble.initialized) {
        return 0;
    }
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        return (int)err;
    }
    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_YES_NO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC;
    BaseType_t ok = xTaskCreatePinnedToCore(
        ble_host_task,
        "nimble_host",
        CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE,
        NULL,
        configMAX_PRIORITIES - 4,
        &s_ble.host_task,
        0);
    if (ok != pdPASS) {
        (void)nimble_port_deinit();
        return -1;
    }
    s_ble.initialized = true;
    return 0;
}

static int ble_stop_stack(void) {
    if (!s_ble.initialized) {
        return 0;
    }
    (void)ble_gap_disc_cancel();
    if (s_ble.conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(s_ble.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    int rc = nimble_port_stop();
    if (rc == 0) {
        (void)nimble_port_deinit();
    }
    s_ble.initialized = false;
    s_ble.synced = false;
    s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    return rc;
}

void pn_device_ble_init(void) {
    memset(&s_ble, 0, sizeof(s_ble));
    s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
}

int pn_device_ble_exec(const pn_device_ble_req_t *req) {
    if (!req || req->cmd == PN_DEVICE_BLE_CMD_NONE) {
        return 0;
    }
    switch (req->cmd) {
    case PN_DEVICE_BLE_CMD_START:
        return ble_start_stack();
    case PN_DEVICE_BLE_CMD_STOP:
        return ble_stop_stack();
    case PN_DEVICE_BLE_CMD_SCAN_START: {
        struct ble_gap_disc_params params;
        memset(&params, 0, sizeof(params));
        params.passive = 0;
        params.filter_duplicates = 0;
        return ble_gap_disc(s_ble.own_addr_type, req->duration_ms, &params, ble_gap_event_cb, NULL);
    }
    case PN_DEVICE_BLE_CMD_SCAN_STOP:
        return ble_gap_disc_cancel();
    case PN_DEVICE_BLE_CMD_CONNECT: {
        ble_addr_t peer;
        peer.type = req->addr_type;
        memcpy(peer.val, req->addr, sizeof(peer.val));
        return ble_gap_connect(s_ble.own_addr_type, &peer, req->duration_ms, NULL, ble_gap_event_cb, NULL);
    }
    case PN_DEVICE_BLE_CMD_DISCONNECT:
        return ble_gap_terminate(s_ble.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    case PN_DEVICE_BLE_CMD_DISCOVER:
        return ble_gattc_disc_all_svcs(s_ble.conn_handle, ble_disc_svc_cb, NULL);
    case PN_DEVICE_BLE_CMD_READ_ATTR:
        return ble_gattc_read(s_ble.conn_handle, req->attr_handle, ble_gatt_attr_cb, NULL);
    case PN_DEVICE_BLE_CMD_WRITE_ATTR:
        return ble_gattc_write_flat(s_ble.conn_handle, req->attr_handle,
                                    req->data, req->data_len, ble_gatt_attr_cb, NULL);
    case PN_DEVICE_BLE_CMD_FORGET_PEER: {
        ble_addr_t peer;
        peer.type = req->addr_type;
        memcpy(peer.val, req->addr, sizeof(peer.val));
        return ble_store_util_delete_peer(&peer);
    }
    case PN_DEVICE_BLE_CMD_NONE:
    default:
        return 0;
    }
}

bool pn_device_ble_is_compiled(void) {
    return true;
}

#else

void pn_device_ble_init(void) {}

int pn_device_ble_exec(const pn_device_ble_req_t *req) {
    (void)req;
    return 0;
}

bool pn_device_ble_is_compiled(void) {
    return false;
}

#endif
