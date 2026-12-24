/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）ESP32-S3 板级 NimBLE Central/Observer/GATT 客户端适配与单射频仲裁实现。
 * English: ESP32-S3 board-level NimBLE Central/Observer/GATT client adapter and single-RF arbiter implementation for Pragmatic V1 BLE page turner.
 * 冻结：核心决策严格托管给 pn_ble_turner；NimBLE 回调不绘制、不写 LittleFS、不阻塞；严禁调用 esp_bt_controller_mem_release。
 * Frozen: core decisions stay in shared pn_ble_turner; NimBLE callbacks never draw, write LittleFS or block; never call esp_bt_controller_mem_release.
 */
#include "device_ble.h"

#if defined(ESP_PLATFORM) && defined(CONFIG_PN_BLE_TURNER) && CONFIG_PN_BLE_TURNER

#include "esp_heap_caps.h"
#include "pn_mem_attr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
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

#include <stdio.h>
#include <string.h>

extern void ble_store_config_init(void);

static const char *BLE_TAG = "pn_ble";

/* 启动内存门禁阈值（字节）：保护显示行 DMA 与片内堆安全余量。
 * Startup capability heap gate thresholds (bytes): preserve display line-DMA and internal SRAM headroom. */
#define PN_BLE_MIN_INTERNAL_FREE    (56u * 1024u)
#define PN_BLE_MIN_INTERNAL_LARGEST (20u * 1024u)
#define PN_BLE_MIN_DMA_FREE         (48u * 1024u)
#define PN_BLE_MIN_DMA_LARGEST      (20u * 1024u)
#define PN_BLE_MIN_PSRAM_FREE       (256u * 1024u)
#define PN_BLE_MIN_PSRAM_LARGEST    (64u * 1024u)

#define PN_BLE_CTRL_RING_CAP 32u
#define PN_BLE_ADV_RING_CAP  24u
#define PN_BLE_RX_RING_CAP   16u
#define PN_BLE_MAP_BUF_MAX   1024u
#define PN_BLE_MAP_KINDS_MAX 16u
#define PN_BLE_SCAN_UI_MIN_MS 2000u ///< 扫描期间有实质变化时的最短刷新间隔（<= 0.5 Hz），避免打断用户点选 / Min repaint interval on meaningful scan changes so e-ink refreshes never cancel user taps

typedef struct {
    uint32_t conn_epoch;
    uint16_t attr_handle;
    uint8_t len;
    uint8_t data[PN_BT_INPUT_MAX];
} ble_rx_item_t;

typedef struct {
    uint16_t def_handle;
    uint16_t val_handle;
    uint16_t end_handle;
    uint16_t cccd_handle;
    uint16_t ref_handle;
    bool is_boot_kbd;
    bool ref_read;
    uint8_t report_id;
    uint8_t report_type;
    pn_bt_channel_kind_t kind;
    bool subscribed;
} ble_disc_cand_t;

typedef struct {
    uint8_t report_id;
    pn_bt_channel_kind_t kind;
} ble_map_kind_t;

/* 仅供 nimble_host 回调链串行使用的 GATT 发现上下文。/ GATT discovery state owned strictly by nimble_host callbacks. */
typedef struct {
    bool active;
    bool started; ///< 当前连接代次是否已启动过 HID 发现，防重复 ENC_CHANGE 重置 / Guards duplicate ENC_CHANGE from wiping discovery
    uint16_t conn_handle;
    uint32_t radio_epoch;
    uint32_t conn_epoch;
    uint16_t hid_start;
    uint16_t hid_end;
    uint16_t report_map_handle;
    uint16_t proto_mode_handle;
    uint8_t proto_mode_props;
    size_t cand_count;
    ble_disc_cand_t cands[PN_BT_MAX_CHANNELS];
    int last_chr_idx; ///< 最近一次匹配到的候选下标，用于收紧其 end_handle / Last candidate index for bounding end_handle
    size_t cur_idx;
    uint16_t map_len;
    uint8_t map_buf[PN_BLE_MAP_BUF_MAX];
    size_t map_kind_count;
    ble_map_kind_t map_kinds[PN_BLE_MAP_KINDS_MAX];
} ble_disc_ctx_t;

typedef struct {
    bool inited;
    SemaphoreHandle_t mutex;
    SemaphoreHandle_t host_done_sem;
    portMUX_TYPE q_mux;

    pn_device_ble_wake_fn wake_fn;
    void *wake_ctx;

    pn_bt_sm_t sm;
    bool storage_loaded;

    bool stack_initialized;
    bool stop_sent; ///< 主机已接受停止 / Host accepted stop
    bool host_joined; ///< 已收到退出确认 / Host exit confirmed
    bool deferred_start;
    bool synced;
    uint8_t own_addr_type;
    TaskHandle_t host_task;

    /* 跨线程由 q_mux 保护的活动代次与链路元数据。/ Active epoch & link metadata guarded by q_mux. */
    uint32_t active_radio_epoch;
    uint32_t active_conn_epoch;
    uint16_t conn_handle;
    bool pair_confirmed;
    bool explicit_pairing; ///< 仅用户接受的新设备可重建配对 / Only an explicitly accepted new peer may replace stale pairing data
    bool enc_deferred;
    pn_bt_addr_t enc_deferred_addr;

    /* 三条有界无锁外溢隔离环：控制事件永不被广播包挤占。/ Separate bounded rings so ADV never drops control events. */
    uint8_t ctrl_head, ctrl_tail, ctrl_count;
    uint8_t adv_head, adv_tail, adv_count;
    ble_rx_item_t rx_ring[PN_BLE_RX_RING_CAP];
    uint8_t rx_head, rx_tail, rx_count;

    ble_disc_ctx_t disc;

    /* 设置 UI 节流刷新追踪。/ Settings UI throttled-repaint tracking. */
    bool ui_urgent_dirty;
    bool ui_scan_dirty;
    uint64_t last_ui_sync_ms;
    pn_bt_state_t last_ui_state;
    pn_bt_block_reason_t last_ui_block;
    pn_bt_pair_kind_t last_ui_pair;
    size_t last_ui_scan_count;
    bool last_settings_visible;
    bool last_body_visible;
    int last_battery_pct;
    bool last_charging;
    char toolbar_buf[64];

    /* 诊断计数与水位。/ Diagnostic counters and watermarks. */
    uint32_t start_count;
    uint32_t stop_count;
    uint32_t mem_refusals;
    uint32_t host_stack_hwm;
    uint32_t gate_internal_free;
    uint32_t gate_internal_largest;
    uint32_t gate_dma_free;
    uint32_t gate_dma_largest;
    uint32_t gate_psram_free;
    uint32_t gate_psram_largest;
} pn_device_ble_t;

static pn_device_ble_t s_ble;
// 两个环只由产品任务和 NimBLE 主机任务访问，锁与控制器数据留在片内。
// Only product and NimBLE host tasks access these rings. Keep the lock and controller data internal.
static pn_bt_event_t ctrl_ring[PN_BLE_CTRL_RING_CAP] PN_EXT_BSS_ATTR;
static pn_bt_event_t adv_ring[PN_BLE_ADV_RING_CAP] PN_EXT_BSS_ATTR;
static struct ble_npl_callout security_check;
static uint32_t checking_epoch;
static uint16_t checking_handle;
static ble_addr_t bonded_identity;

static uint64_t ble_now_ms(void) {
    return (uint64_t)(esp_timer_get_time() / 1000);
}

static void ble_wake_product(void) {
    if (s_ble.wake_fn) {
        s_ble.wake_fn(s_ble.wake_ctx);
    }
}

static void ble_push_ctrl(const pn_bt_event_t *ev) {
    if (!ev) return;
    portENTER_CRITICAL(&s_ble.q_mux);
    if (s_ble.ctrl_count < PN_BLE_CTRL_RING_CAP) {
        ctrl_ring[s_ble.ctrl_head] = *ev;
        s_ble.ctrl_head = (uint8_t)((s_ble.ctrl_head + 1u) % PN_BLE_CTRL_RING_CAP);
        s_ble.ctrl_count++;
    }
    portEXIT_CRITICAL(&s_ble.q_mux);
    ble_wake_product();
}

static void ble_push_adv(const pn_bt_event_t *ev) {
    if (!ev) return;
    portENTER_CRITICAL(&s_ble.q_mux);
    if (s_ble.adv_count >= PN_BLE_ADV_RING_CAP) {
        /* 满队列时仅覆盖最旧的非 HID 广播或丢弃低优先级新包。/ Drop oldest when full; keep HID prioritized. */
        if (!ev->has_hid) {
            portEXIT_CRITICAL(&s_ble.q_mux);
            return;
        }
        s_ble.adv_tail = (uint8_t)((s_ble.adv_tail + 1u) % PN_BLE_ADV_RING_CAP);
        s_ble.adv_count--;
    }
    adv_ring[s_ble.adv_head] = *ev;
    s_ble.adv_head = (uint8_t)((s_ble.adv_head + 1u) % PN_BLE_ADV_RING_CAP);
    s_ble.adv_count++;
    portEXIT_CRITICAL(&s_ble.q_mux);
    ble_wake_product();
}

static void ble_push_rx(uint32_t conn_epoch, uint16_t attr_handle, const uint8_t *data, uint8_t len) {
    portENTER_CRITICAL(&s_ble.q_mux);
    if (s_ble.rx_count < PN_BLE_RX_RING_CAP) {
        ble_rx_item_t *slot = &s_ble.rx_ring[s_ble.rx_head];
        slot->conn_epoch = conn_epoch;
        slot->attr_handle = attr_handle;
        slot->len = len;
        memcpy(slot->data, data, len);
        s_ble.rx_head = (uint8_t)((s_ble.rx_head + 1u) % PN_BLE_RX_RING_CAP);
        s_ble.rx_count++;
    }
    portEXIT_CRITICAL(&s_ble.q_mux);
    ble_wake_product();
}

static bool ble_pop_ctrl(pn_bt_event_t *out) {
    bool ok = false;
    portENTER_CRITICAL(&s_ble.q_mux);
    if (s_ble.ctrl_count > 0u) {
        *out = ctrl_ring[s_ble.ctrl_tail];
        s_ble.ctrl_tail = (uint8_t)((s_ble.ctrl_tail + 1u) % PN_BLE_CTRL_RING_CAP);
        s_ble.ctrl_count--;
        ok = true;
    }
    portEXIT_CRITICAL(&s_ble.q_mux);
    return ok;
}

static bool ble_pop_adv(pn_bt_event_t *out) {
    bool ok = false;
    portENTER_CRITICAL(&s_ble.q_mux);
    if (s_ble.adv_count > 0u) {
        *out = adv_ring[s_ble.adv_tail];
        s_ble.adv_tail = (uint8_t)((s_ble.adv_tail + 1u) % PN_BLE_ADV_RING_CAP);
        s_ble.adv_count--;
        ok = true;
    }
    portEXIT_CRITICAL(&s_ble.q_mux);
    return ok;
}

static bool ble_pop_rx(ble_rx_item_t *out) {
    bool ok = false;
    portENTER_CRITICAL(&s_ble.q_mux);
    if (s_ble.rx_count > 0u) {
        *out = s_ble.rx_ring[s_ble.rx_tail];
        s_ble.rx_tail = (uint8_t)((s_ble.rx_tail + 1u) % PN_BLE_RX_RING_CAP);
        s_ble.rx_count--;
        ok = true;
    }
    portEXIT_CRITICAL(&s_ble.q_mux);
    return ok;
}

static void ble_clear_queues(void) {
    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.ctrl_head = s_ble.ctrl_tail = s_ble.ctrl_count = 0u;
    s_ble.adv_head = s_ble.adv_tail = s_ble.adv_count = 0u;
    s_ble.rx_head = s_ble.rx_tail = s_ble.rx_count = 0u;
    portEXIT_CRITICAL(&s_ble.q_mux);
}

static pn_bt_addr_t ble_addr_from_nimble(const ble_addr_t *a) {
    pn_bt_addr_t out;
    memset(&out, 0, sizeof(out));
    if (a) {
        out.type = (uint8_t)(a->type & 1u);
        memcpy(out.val, a->val, PN_BT_ADDR_LEN);
    }
    return out;
}

/* =========================================================================
 * Report Map (0x2A4B) 有界解析与 GATT 发现链（运行于 nimble_host 任务）
 * Bounded Report Map (0x2A4B) parser & GATT discovery chain (nimble_host task)
 * ========================================================================= */

static void ble_record_map_kind(ble_disc_ctx_t *d, uint8_t report_id, pn_bt_channel_kind_t kind) {
    for (size_t i = 0; i < d->map_kind_count; i++) {
        if (d->map_kinds[i].report_id == report_id) {
            if (d->map_kinds[i].kind == PN_BT_CH_UNKNOWN_INPUT || kind == PN_BT_CH_REPORT_KEYBOARD ||
                kind == PN_BT_CH_CONSUMER) {
                d->map_kinds[i].kind = kind;
            }
            return;
        }
    }
    if (d->map_kind_count < PN_BLE_MAP_KINDS_MAX) {
        d->map_kinds[d->map_kind_count].report_id = report_id;
        d->map_kinds[d->map_kind_count].kind = kind;
        d->map_kind_count++;
    }
}

static void ble_parse_report_map(ble_disc_ctx_t *d) {
    d->map_kind_count = 0u;
    uint16_t usage_page = 0u;
    uint16_t app_usage_page = 0u;
    uint8_t report_id = 0u;
    size_t i = 0u;
    while (i < d->map_len) {
        uint8_t b = d->map_buf[i++];
        if (b == 0xFEu) {
            if (i + 1u >= d->map_len) break;
            uint8_t sz = d->map_buf[i];
            i += 2u + (size_t)sz;
            continue;
        }
        uint8_t sz_code = b & 0x03u;
        size_t sz = sz_code == 3u ? 4u : (size_t)sz_code;
        uint8_t type = (b >> 2) & 0x03u;
        uint8_t tag = (b >> 4) & 0x0Fu;
        if (i + sz > d->map_len) break;
        uint32_t val = 0u;
        for (size_t k = 0; k < sz; k++) {
            val |= ((uint32_t)d->map_buf[i + k]) << (8u * k);
        }
        i += sz;
        if (type == 1u && tag == 0u) {
            usage_page = (uint16_t)val;
        } else if (type == 1u && tag == 8u) {
            report_id = (uint8_t)(val & 0xFFu);
        } else if (type == 0u && tag == 0x0Au) {
            /* Collection start: preserve top-level usage page as hint */
            if ((val & 0xFFu) == 0x01u) {
                app_usage_page = usage_page;
            }
        } else if (type == 0u && tag == 0x08u) {
            /* Main Input item */
            uint16_t eff_up = usage_page ? usage_page : app_usage_page;
            pn_bt_channel_kind_t kind = PN_BT_CH_UNKNOWN_INPUT;
            if (eff_up == 0x0007u) {
                kind = PN_BT_CH_REPORT_KEYBOARD;
            } else if (eff_up == 0x000Cu) {
                kind = PN_BT_CH_CONSUMER;
            } else if (eff_up >= 0xFF00u) {
                kind = PN_BT_CH_VENDOR_INPUT;
            }
            ble_record_map_kind(d, report_id, kind);
        }
    }
}

static pn_bt_channel_kind_t ble_lookup_map_kind(const ble_disc_ctx_t *d, uint8_t report_id) {
    for (size_t i = 0; i < d->map_kind_count; i++) {
        if (d->map_kinds[i].report_id == report_id) {
            return d->map_kinds[i].kind;
        }
    }
    /* 若无 Report ID 匹配但仅有一种已知页面，做温和回退。/ Gentle fallback if descriptor uses a single page. */
    if (d->map_kind_count == 1u && d->map_kinds[0].report_id == 0u) {
        return d->map_kinds[0].kind;
    }
    return PN_BT_CH_UNKNOWN_INPUT;
}

static void ble_disc_emit_discovered_and_subscribe(ble_disc_ctx_t *d);
static void ble_disc_subscribe_next(ble_disc_ctx_t *d);
static void ble_disc_read_ref_next(ble_disc_ctx_t *d);
static void ble_disc_start_proto_mode(ble_disc_ctx_t *d);
static void ble_disc_start_report_map(ble_disc_ctx_t *d);
static void ble_disc_dsc_next(ble_disc_ctx_t *d);

static bool ble_disc_current(const ble_disc_ctx_t *d, uint16_t handle, const void *arg) {
    return d->active && d->conn_handle == handle && d->conn_epoch == (uint32_t)(uintptr_t)arg;
}

static void ble_disc_emit_subscribed(ble_disc_ctx_t *d) {
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_SUBSCRIBED;
    ev.radio_epoch = d->radio_epoch;
    ev.conn_epoch = d->conn_epoch;
    for (size_t i = 0; i < d->cand_count && ev.channel_count < PN_BT_MAX_CHANNELS; i++) {
        if (d->cands[i].report_type == PN_BT_REPORT_TYPE_INPUT && d->cands[i].cccd_handle != 0u) {
            pn_bt_channel_t *ch = &ev.channels[ev.channel_count++];
            ch->handle = d->cands[i].val_handle;
            ch->report_id = d->cands[i].report_id;
            ch->report_type = d->cands[i].report_type;
            ch->kind = d->cands[i].kind;
            ch->subscribed = d->cands[i].subscribed;
        }
    }
    d->active = false;
    ble_push_ctrl(&ev);
}

static int ble_write_cccd_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                             struct ble_gatt_attr *attr, void *arg) {
    (void)attr;
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg)) return 0;
    if (d->cur_idx < d->cand_count) {
        bool ok = (error && error->status == 0);
        d->cands[d->cur_idx].subscribed = ok;
        ESP_LOGI(BLE_TAG, "CCCD write handle=0x%04x val=0x%04x rid=%u kind=%d status=%d",
                 (unsigned)d->cands[d->cur_idx].cccd_handle,
                 (unsigned)d->cands[d->cur_idx].val_handle,
                 (unsigned)d->cands[d->cur_idx].report_id,
                 (int)d->cands[d->cur_idx].kind,
                 error ? error->status : -1);
    }
    d->cur_idx++;
    ble_disc_subscribe_next(d);
    return 0;
}

static void ble_disc_subscribe_next(ble_disc_ctx_t *d) {
    while (d->cur_idx < d->cand_count) {
        ble_disc_cand_t *c = &d->cands[d->cur_idx];
        if (c->report_type == PN_BT_REPORT_TYPE_INPUT && c->cccd_handle != 0u) {
            static const uint8_t notify_on[2] = {0x01u, 0x00u};
            int rc = ble_gattc_write_flat(d->conn_handle, c->cccd_handle, notify_on, sizeof(notify_on),
                                          ble_write_cccd_cb, (void *)(uintptr_t)d->conn_epoch);
            if (rc == 0) return;
            ESP_LOGW(BLE_TAG, "ble_gattc_write_flat CCCD 0x%04x rc=%d", (unsigned)c->cccd_handle, rc);
        }
        d->cur_idx++;
    }
    ble_disc_emit_subscribed(d);
}

static void ble_disc_emit_discovered_and_subscribe(ble_disc_ctx_t *d) {
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_HID_DISCOVERED;
    ev.radio_epoch = d->radio_epoch;
    ev.conn_epoch = d->conn_epoch;
    ev.has_hid = (d->hid_start != 0u);
    for (size_t i = 0; i < d->cand_count && ev.channel_count < PN_BT_MAX_CHANNELS; i++) {
        ble_disc_cand_t *c = &d->cands[i];
        if (c->is_boot_kbd) {
            c->report_id = 0u;
            c->report_type = PN_BT_REPORT_TYPE_INPUT;
            c->kind = PN_BT_CH_BOOT_KEYBOARD;
        } else {
            if (!c->ref_read) {
                c->report_id = 0u;
                c->report_type = PN_BT_REPORT_TYPE_INPUT;
            }
            c->kind = ble_lookup_map_kind(d, c->report_id);
        }
        if (c->report_type == PN_BT_REPORT_TYPE_INPUT && c->cccd_handle != 0u) {
            pn_bt_channel_t *ch = &ev.channels[ev.channel_count++];
            ch->handle = c->val_handle;
            ch->report_id = c->report_id;
            ch->report_type = c->report_type;
            ch->kind = c->kind;
            ch->subscribed = false;
        }
    }
    ESP_LOGI(BLE_TAG, "HID discovered: has_hid=%d input_channels=%u map_len=%u",
             (int)ev.has_hid, (unsigned)ev.channel_count, (unsigned)d->map_len);
    ble_push_ctrl(&ev);
    if (!ev.has_hid || ev.channel_count == 0u) {
        d->active = false;
        return;
    }
    d->cur_idx = 0u;
    ble_disc_subscribe_next(d);
}

static int ble_read_ref_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           struct ble_gatt_attr *attr, void *arg) {
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg)) return 0;
    if (d->cur_idx < d->cand_count && error && error->status == 0 && attr && attr->om) {
        uint8_t buf[2] = {0, 0};
        if (OS_MBUF_PKTLEN(attr->om) >= 2u && os_mbuf_copydata(attr->om, 0, 2, buf) == 0) {
            d->cands[d->cur_idx].report_id = buf[0];
            d->cands[d->cur_idx].report_type = buf[1];
            d->cands[d->cur_idx].ref_read = true;
            ESP_LOGI(BLE_TAG, "Report Ref handle=0x%04x rid=%u type=%u",
                     (unsigned)d->cands[d->cur_idx].val_handle, (unsigned)buf[0], (unsigned)buf[1]);
        }
    }
    d->cur_idx++;
    ble_disc_read_ref_next(d);
    return 0;
}

static void ble_disc_read_ref_next(ble_disc_ctx_t *d) {
    while (d->cur_idx < d->cand_count) {
        ble_disc_cand_t *c = &d->cands[d->cur_idx];
        if (!c->is_boot_kbd && c->ref_handle != 0u) {
            int rc = ble_gattc_read(d->conn_handle, c->ref_handle, ble_read_ref_cb, (void *)(uintptr_t)d->conn_epoch);
            if (rc == 0) return;
            ESP_LOGW(BLE_TAG, "ble_gattc_read 2908 0x%04x rc=%d", (unsigned)c->ref_handle, rc);
        }
        d->cur_idx++;
    }
    ble_disc_emit_discovered_and_subscribe(d);
}

static int ble_write_pmode_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                              struct ble_gatt_attr *attr, void *arg) {
    (void)attr;
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg)) return 0;
    ESP_LOGI(BLE_TAG, "Protocol Mode 2A4E write status=%d", error ? error->status : -1);
    d->cur_idx = 0u;
    ble_disc_read_ref_next(d);
    return 0;
}

static void ble_disc_start_proto_mode(ble_disc_ctx_t *d) {
    if (d->proto_mode_handle != 0u) {
        static const uint8_t report_mode = 0x01u;
        if ((d->proto_mode_props & BLE_GATT_CHR_PROP_WRITE_NO_RSP) != 0u) {
            int rc = ble_gattc_write_no_rsp_flat(d->conn_handle, d->proto_mode_handle, &report_mode, 1u);
            ESP_LOGI(BLE_TAG, "Protocol Mode 2A4E write_no_rsp rc=%d", rc);
        } else if ((d->proto_mode_props & BLE_GATT_CHR_PROP_WRITE) != 0u) {
            int rc = ble_gattc_write_flat(d->conn_handle, d->proto_mode_handle, &report_mode, 1u,
                                          ble_write_pmode_cb, (void *)(uintptr_t)d->conn_epoch);
            if (rc == 0) return;
            ESP_LOGW(BLE_TAG, "Protocol Mode 2A4E write rc=%d", rc);
        }
    }
    d->cur_idx = 0u;
    ble_disc_read_ref_next(d);
}

static int ble_read_map_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           struct ble_gatt_attr *attr, void *arg) {
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg)) return 0;
    if (error && error->status == 0 && attr && attr->om) {
        uint16_t chunk = OS_MBUF_PKTLEN(attr->om);
        if (chunk > 0u && d->map_len < PN_BLE_MAP_BUF_MAX) {
            uint16_t space = (uint16_t)(PN_BLE_MAP_BUF_MAX - d->map_len);
            uint16_t copy_n = chunk < space ? chunk : space;
            if (os_mbuf_copydata(attr->om, 0, copy_n, d->map_buf + d->map_len) == 0) {
                d->map_len = (uint16_t)(d->map_len + copy_n);
            }
            if (d->map_len >= PN_BLE_MAP_BUF_MAX) {
                /* 达到有界 1024 B 上限即停止续读。/ Stop long read once bounded 1024 B cap is reached. */
                ble_parse_report_map(d);
                ble_disc_start_proto_mode(d);
                return BLE_HS_EDONE;
            }
        }
        return 0;
    }
    ble_parse_report_map(d);
    ble_disc_start_proto_mode(d);
    return 0;
}

static void ble_disc_start_report_map(ble_disc_ctx_t *d) {
    if (d->report_map_handle != 0u) {
        d->map_len = 0u;
        int rc = ble_gattc_read_long(d->conn_handle, d->report_map_handle, 0u, ble_read_map_cb,
                                    (void *)(uintptr_t)d->conn_epoch);
        if (rc == 0) return;
        ESP_LOGW(BLE_TAG, "ble_gattc_read_long 2A4B rc=%d", rc);
    }
    ble_disc_start_proto_mode(d);
}

static int ble_disc_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg) {
    (void)chr_val_handle;
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg)) return 0;
    if (error && error->status == 0 && dsc && d->cur_idx < d->cand_count) {
        uint16_t uuid16 = ble_uuid_u16(&dsc->uuid.u);
        if (uuid16 == 0x2902u && d->cands[d->cur_idx].cccd_handle == 0u) {
            d->cands[d->cur_idx].cccd_handle = dsc->handle;
        } else if (uuid16 == 0x2908u && d->cands[d->cur_idx].ref_handle == 0u) {
            d->cands[d->cur_idx].ref_handle = dsc->handle;
        }
        return 0;
    }
    d->cur_idx++;
    ble_disc_dsc_next(d);
    return 0;
}

static void ble_disc_dsc_next(ble_disc_ctx_t *d) {
    while (d->cur_idx < d->cand_count) {
        ble_disc_cand_t *c = &d->cands[d->cur_idx];
        if (c->val_handle < c->end_handle) {
            int rc = ble_gattc_disc_all_dscs(d->conn_handle, c->val_handle, c->end_handle,
                                             ble_disc_dsc_cb, (void *)(uintptr_t)d->conn_epoch);
            if (rc == 0) return;
            ESP_LOGW(BLE_TAG, "ble_gattc_disc_all_dscs 0x%04x..0x%04x rc=%d",
                     (unsigned)c->val_handle, (unsigned)c->end_handle, rc);
        }
        d->cur_idx++;
    }
    ble_disc_start_report_map(d);
}

static int ble_disc_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           const struct ble_gatt_chr *chr, void *arg) {
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg) || !error) return 0;
    if (error->status == 0 && chr) {
        /* 任何后续特征的 def_handle 都会收紧上一候选特征的描述符结束句柄。/ Any next chr bounds the prior candidate's descriptor range. */
        if (d->last_chr_idx >= 0 && (size_t)d->last_chr_idx < d->cand_count &&
            chr->def_handle > d->cands[d->last_chr_idx].val_handle) {
            d->cands[d->last_chr_idx].end_handle = (uint16_t)(chr->def_handle - 1u);
            d->last_chr_idx = -1;
        }
        uint16_t uuid16 = ble_uuid_u16(&chr->uuid.u);
        if (uuid16 == 0x2A4Bu) {
            d->report_map_handle = chr->val_handle;
        } else if (uuid16 == 0x2A4Eu) {
            d->proto_mode_handle = chr->val_handle;
            d->proto_mode_props = chr->properties;
        } else if ((uuid16 == 0x2A4Du || uuid16 == 0x2A22u) &&
                   (chr->properties & BLE_GATT_CHR_PROP_NOTIFY) != 0u &&
                   d->cand_count < PN_BT_MAX_CHANNELS) {
            ble_disc_cand_t *c = &d->cands[d->cand_count];
            memset(c, 0, sizeof(*c));
            c->def_handle = chr->def_handle;
            c->val_handle = chr->val_handle;
            c->end_handle = d->hid_end;
            c->is_boot_kbd = (uuid16 == 0x2A22u);
            d->last_chr_idx = (int)d->cand_count;
            d->cand_count++;
        }
        return 0;
    }
    d->cur_idx = 0u;
    ble_disc_dsc_next(d);
    return 0;
}

static int ble_disc_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error,
                           const struct ble_gatt_svc *service, void *arg) {
    ble_disc_ctx_t *d = &s_ble.disc;
    if (!ble_disc_current(d, conn_handle, arg) || !error) return 0;
    if (error->status == 0 && service) {
        if (ble_uuid_u16(&service->uuid.u) == 0x1812u && d->hid_start == 0u) {
            d->hid_start = service->start_handle;
            d->hid_end = service->end_handle;
        }
        return 0;
    }
    if (d->hid_start != 0u && d->hid_start <= d->hid_end) {
        int rc = ble_gattc_disc_all_chrs(conn_handle, d->hid_start, d->hid_end, ble_disc_chr_cb,
                                        (void *)(uintptr_t)d->conn_epoch);
        if (rc == 0) return 0;
        ESP_LOGW(BLE_TAG, "ble_gattc_disc_all_chrs rc=%d", rc);
    }
    ble_disc_emit_discovered_and_subscribe(d);
    return 0;
}

static void ble_begin_hid_discovery(uint16_t conn_handle, uint32_t radio_epoch, uint32_t conn_epoch) {
    ble_disc_ctx_t *d = &s_ble.disc;
    memset(d, 0, sizeof(*d));
    d->active = true;
    d->started = true;
    d->conn_handle = conn_handle;
    d->radio_epoch = radio_epoch;
    d->conn_epoch = conn_epoch;
    d->last_chr_idx = -1;
    int rc = ble_gattc_disc_all_svcs(conn_handle, ble_disc_svc_cb, (void *)(uintptr_t)conn_epoch);
    if (rc != 0) {
        ESP_LOGW(BLE_TAG, "ble_gattc_disc_all_svcs rc=%d", rc);
        ble_disc_emit_discovered_and_subscribe(d);
    }
}

/* =========================================================================
 * NimBLE GAP / Host 回调（严禁阻塞、绘制或访问 LittleFS）
 * NimBLE GAP / Host callbacks (never block, draw, or touch LittleFS)
 * ========================================================================= */

static void ble_on_reset(int reason) {
    uint32_t r_epoch;
    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.synced = false;
    r_epoch = s_ble.active_radio_epoch;
    portEXIT_CRITICAL(&s_ble.q_mux);
    ESP_LOGW(BLE_TAG, "NimBLE host reset reason=%d", reason);
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_STACK_START_FAILED;
    ev.radio_epoch = r_epoch;
    ev.error_code = reason;
    ble_push_ctrl(&ev);
}

static void ble_on_sync(void) {
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &s_ble.own_addr_type);
    }
    uint32_t r_epoch;
    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.synced = (rc == 0);
    r_epoch = s_ble.active_radio_epoch;
    portEXIT_CRITICAL(&s_ble.q_mux);
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = (rc == 0) ? PN_BT_EV_STACK_STARTED : PN_BT_EV_STACK_START_FAILED;
    ev.radio_epoch = r_epoch;
    ev.error_code = rc;
    ble_push_ctrl(&ev);
}

static bool ble_adv_has_hid(const struct ble_hs_adv_fields *fields) {
    if (!fields) return false;
    for (uint8_t i = 0; i < fields->num_uuids16; i++) {
        if (ble_uuid_u16(&fields->uuids16[i].u) == 0x1812u) {
            return true;
        }
    }
    if (fields->appearance_is_present && fields->appearance >= 0x03C0u && fields->appearance <= 0x03C9u) {
        return true;
    }
    return false;
}

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg) {
    if (!event) return 0;

    uint32_t r_epoch, c_epoch;
    bool pair_confirmed;
    portENTER_CRITICAL(&s_ble.q_mux);
    r_epoch = s_ble.active_radio_epoch;
    c_epoch = s_ble.active_conn_epoch;
    pair_confirmed = s_ble.pair_confirmed;
    ble_addr_t expected_identity = bonded_identity;
    portEXIT_CRITICAL(&s_ble.q_mux);
    if (arg && (uint32_t)(uintptr_t)arg != c_epoch) return 0;

    switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
        struct ble_hs_adv_fields fields;
        memset(&fields, 0, sizeof(fields));
        (void)ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data);
        pn_bt_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.kind = PN_BT_EV_ADV_REPORT;
        ev.radio_epoch = r_epoch;
        ev.addr = ble_addr_from_nimble(&event->disc.addr);
        ev.rssi = event->disc.rssi;
        ev.has_hid = ble_adv_has_hid(&fields);
        ev.connectable = (event->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                          event->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND);
        if (fields.name && fields.name_len > 0u) {
            size_t n = fields.name_len < (PN_BT_NAME_MAX - 1u) ? fields.name_len : (PN_BT_NAME_MAX - 1u);
            memcpy(ev.name, fields.name, n);
            ev.name[n] = '\0';
        }
        ble_push_adv(&ev);
        return 0;
    }

    case BLE_GAP_EVENT_DISC_COMPLETE: {
        pn_bt_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.kind = PN_BT_EV_SCAN_DONE;
        ev.radio_epoch = r_epoch;
        ev.error_code = event->disc_complete.reason;
        ble_push_ctrl(&ev);
        return 0;
    }

    case BLE_GAP_EVENT_CONNECT: {
        if (event->connect.status != 0) {
            portENTER_CRITICAL(&s_ble.q_mux);
            s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
            portEXIT_CRITICAL(&s_ble.q_mux);
            pn_bt_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.kind = PN_BT_EV_LINK_DOWN;
            ev.radio_epoch = r_epoch;
            ev.conn_epoch = c_epoch;
            ev.error_code = event->connect.status;
            ble_push_ctrl(&ev);
            return 0;
        }
        uint16_t ch = event->connect.conn_handle;
        portENTER_CRITICAL(&s_ble.q_mux);
        s_ble.conn_handle = ch;
        s_ble.enc_deferred = false;
        portEXIT_CRITICAL(&s_ble.q_mux);
        memset(&s_ble.disc, 0, sizeof(s_ble.disc));

        pn_bt_event_t up;
        memset(&up, 0, sizeof(up));
        up.kind = PN_BT_EV_LINK_UP;
        up.radio_epoch = r_epoch;
        up.conn_epoch = c_epoch;
        ble_push_ctrl(&up);

        struct ble_gap_conn_desc desc;
        memset(&desc, 0, sizeof(desc));
        bool have_desc = (ble_gap_conn_find(ch, &desc) == 0);
        if (pair_confirmed) {
            struct ble_store_key_sec key = {0};
            struct ble_store_value_sec record = {0};
            if (have_desc) key.peer_addr = desc.peer_id_addr;
            bool known = have_desc && ble_addr_cmp(&key.peer_addr, &expected_identity) == 0 &&
                         ble_store_read_peer_sec(&key, &record) == 0 && record.ltk_present;
            ESP_LOGI(BLE_TAG, "Bond lookup epoch=%lu handle=%u known=%d key_size=%u",
                     (unsigned long)c_epoch, (unsigned)ch, (int)known, (unsigned)record.key_size);
            if (!known) {
                portENTER_CRITICAL(&s_ble.q_mux);
                s_ble.pair_confirmed = false;
                portEXIT_CRITICAL(&s_ble.q_mux);
                (void)ble_gap_terminate(ch, BLE_ERR_REM_USER_CONN_TERM);
                return 0;
            }
            if (have_desc && desc.sec_state.encrypted) {
                ESP_LOGI(BLE_TAG, "Connected bonded/active handle=%u already encrypted", (unsigned)ch);
                pn_bt_event_t enc;
                memset(&enc, 0, sizeof(enc));
                enc.kind = PN_BT_EV_ENCRYPTED;
                enc.radio_epoch = r_epoch;
                enc.conn_epoch = c_epoch;
                enc.addr = ble_addr_from_nimble(&desc.peer_id_addr);
                ble_push_ctrl(&enc);
                ble_begin_hid_discovery(ch, r_epoch, c_epoch);
            } else {
                int rc = ble_gap_security_initiate(ch);
                ESP_LOGI(BLE_TAG, "Connected bonded/active handle=%u sec_init rc=%d", (unsigned)ch, rc);
                if (rc == 0 || rc == BLE_HS_EALREADY) {
                    checking_epoch = c_epoch;
                    checking_handle = ch;
                    ble_npl_callout_reset(&security_check, ble_npl_time_ms_to_ticks32(500));
                } else {
                    (void)ble_gap_terminate(ch, BLE_ERR_REM_USER_CONN_TERM);
                }
            }
        } else {
            /* 务实 V1：新设备绝不自动发起或放行配对，先弹窗等待用户显式确认。
             * Pragmatic V1: never auto-initiate pairing for unconfirmed peers; show Just Works modal first. */
            pn_bt_event_t pr;
            memset(&pr, 0, sizeof(pr));
            pr.kind = PN_BT_EV_PAIR_REQUEST;
            pr.radio_epoch = r_epoch;
            pr.conn_epoch = c_epoch;
            pr.pair_kind = PN_BT_PAIR_JUST_WORKS;
            if (have_desc) {
                pr.addr = ble_addr_from_nimble(&desc.peer_id_addr);
            }
            ble_push_ctrl(&pr);
            ESP_LOGI(BLE_TAG, "Connected new peer handle=%u; awaiting explicit user pair confirm", (unsigned)ch);
        }
        return 0;
    }

    case BLE_GAP_EVENT_DISCONNECT: {
        ble_npl_callout_stop(&security_check);
        portENTER_CRITICAL(&s_ble.q_mux);
        s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_ble.enc_deferred = false;
        portEXIT_CRITICAL(&s_ble.q_mux);
        s_ble.disc.active = false;
        s_ble.disc.started = false;
        pn_bt_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.kind = PN_BT_EV_LINK_DOWN;
        ev.radio_epoch = r_epoch;
        ev.conn_epoch = c_epoch;
        ev.error_code = event->disconnect.reason;
        ble_push_ctrl(&ev);
        ESP_LOGI(BLE_TAG, "Disconnected reason=%d", event->disconnect.reason);
        return 0;
    }

    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        uint8_t act = event->passkey.params.action;
        if (act == BLE_SM_IOACT_DISP) {
            uint32_t passkey = esp_random() % 1000000u;
            struct ble_sm_io pkey;
            memset(&pkey, 0, sizeof(pkey));
            pkey.action = BLE_SM_IOACT_DISP;
            pkey.passkey = passkey;
            (void)ble_sm_inject_io(event->passkey.conn_handle, &pkey);
            pn_bt_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.kind = PN_BT_EV_PAIR_REQUEST;
            ev.radio_epoch = r_epoch;
            ev.conn_epoch = c_epoch;
            ev.pair_kind = PN_BT_PAIR_DISPLAY;
            ev.passkey = passkey;
            ble_push_ctrl(&ev);
            ESP_LOGI(BLE_TAG, "SM DISPLAY passkey generated");
            return 0;
        }
        /* V1 严格拒绝 INPUT / NUMCMP / OOB。/ Pragmatic V1 rejects INPUT/NUMCMP/OOB. */
        ESP_LOGW(BLE_TAG, "Unsupported SM IO action=%u; rejecting", (unsigned)act);
        (void)ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        pn_bt_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.kind = PN_BT_EV_PAIR_REQUEST;
        ev.radio_epoch = r_epoch;
        ev.conn_epoch = c_epoch;
        ev.pair_unsupported = true;
        ble_push_ctrl(&ev);
        return 0;
    }

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc;
        portENTER_CRITICAL(&s_ble.q_mux);
        bool replace = s_ble.explicit_pairing;
        portEXIT_CRITICAL(&s_ble.q_mux);
        if (replace && ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            (void)ble_store_util_delete_peer(&desc.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }

    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (event->enc_change.status != 0) {
            ESP_LOGW(BLE_TAG, "ENC_CHANGE failed status=%d", event->enc_change.status);
            pn_bt_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.kind = PN_BT_EV_SEC_FAILED;
            ev.radio_epoch = r_epoch;
            ev.conn_epoch = c_epoch;
            ev.error_code = event->enc_change.status;
            ble_push_ctrl(&ev);
            return 0;
        }
        struct ble_gap_conn_desc desc;
        memset(&desc, 0, sizeof(desc));
        if (ble_gap_conn_find(event->enc_change.conn_handle, &desc) != 0 || !desc.sec_state.encrypted) {
            ESP_LOGW(BLE_TAG, "ENC_CHANGE unencrypted handle=%u", (unsigned)event->enc_change.conn_handle);
            pn_bt_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.kind = PN_BT_EV_SEC_FAILED;
            ev.radio_epoch = r_epoch;
            ev.conn_epoch = c_epoch;
            ble_push_ctrl(&ev);
            return 0;
        }
        ESP_LOGI(BLE_TAG, "ENC_CHANGE ok handle=%u enc=%u auth=%u bonded=%u key_sz=%u id_type=%u",
                 (unsigned)event->enc_change.conn_handle,
                 (unsigned)desc.sec_state.encrypted, (unsigned)desc.sec_state.authenticated,
                 (unsigned)desc.sec_state.bonded, (unsigned)desc.sec_state.key_size,
                 (unsigned)desc.peer_id_addr.type);
        pn_bt_addr_t id_addr = ble_addr_from_nimble(&desc.peer_id_addr);
        bool confirmed_now = false;
        portENTER_CRITICAL(&s_ble.q_mux);
        confirmed_now = s_ble.pair_confirmed;
        if (!confirmed_now) {
            s_ble.enc_deferred = true;
            s_ble.enc_deferred_addr = id_addr;
        }
        portEXIT_CRITICAL(&s_ble.q_mux);
        if (!confirmed_now) {
            /* 对端提前发起加密时暂缓放行，直至用户点确认。/ Hold early peer-initiated encryption until user confirms. */
            ESP_LOGI(BLE_TAG, "ENC_CHANGE deferred awaiting user Just Works confirmation");
            return 0;
        }
        uint16_t cur_ch;
        portENTER_CRITICAL(&s_ble.q_mux);
        cur_ch = s_ble.conn_handle;
        portEXIT_CRITICAL(&s_ble.q_mux);
        if (cur_ch != event->enc_change.conn_handle) {
            /* 某些重连路径下 ENC_CHANGE 略早于 CONNECT 到达，交由 CONNECT 按序发出 LINK_UP -> ENCRYPTED -> 发现链。
             * On some bonded reconnects ENC_CHANGE arrives before CONNECT; let CONNECT emit LINK_UP -> ENCRYPTED -> discovery in order. */
            ESP_LOGI(BLE_TAG, "ENC_CHANGE before CONNECT handle=%u; deferring to CONNECT",
                     (unsigned)event->enc_change.conn_handle);
            return 0;
        }
        if (s_ble.disc.started && s_ble.disc.conn_handle == event->enc_change.conn_handle &&
            s_ble.disc.conn_epoch == c_epoch) {
            /* 同一连接代次的重复加密通知绝不重置正在进行或已完成的 HID 发现。
             * Duplicate ENC_CHANGE on the same conn epoch must never reset in-flight/completed HID discovery. */
            ESP_LOGI(BLE_TAG, "ENC_CHANGE duplicate ignored handle=%u",
                     (unsigned)event->enc_change.conn_handle);
            return 0;
        }
        pn_bt_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.kind = PN_BT_EV_ENCRYPTED;
        ev.radio_epoch = r_epoch;
        ev.conn_epoch = c_epoch;
        ev.addr = id_addr;
        ble_push_ctrl(&ev);
        ble_begin_hid_discovery(event->enc_change.conn_handle, r_epoch, c_epoch);
        return 0;
    }

    case BLE_GAP_EVENT_NOTIFY_RX: {
        if (event->notify_rx.om) {
            uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);
            if (len >= 1u && len <= PN_BT_INPUT_MAX) {
                uint8_t buf[PN_BT_INPUT_MAX];
                if (os_mbuf_copydata(event->notify_rx.om, 0, len, buf) == 0) {
                    ESP_LOGI(BLE_TAG, "NOTIFY_RX handle=0x%04x len=%u",
                             (unsigned)event->notify_rx.attr_handle, (unsigned)len);
                    ble_push_rx(c_epoch, event->notify_rx.attr_handle, buf, (uint8_t)len);
                }
            }
        }
        return 0;
    }

    default:
        return 0;
    }
}

/* =========================================================================
 * NimBLE 协议栈启停（严格在 s_ble.mutex 下调用，严禁释放控制器内存）
 * NimBLE stack start/stop (called under s_ble.mutex; never calls esp_bt_controller_mem_release)
 * ========================================================================= */

static void ble_host_task(void *param) {
    (void)param;
    nimble_port_run();
    uint32_t hwm = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.host_stack_hwm = hwm;
    s_ble.host_task = NULL;
    portEXIT_CRITICAL(&s_ble.q_mux);
    if (s_ble.host_done_sem) {
        xSemaphoreGive(s_ble.host_done_sem);
    }
    vTaskDelete(NULL);
}

// 已绑定连接可能漏报加密完成。只在主机队列中复核同一连接的实时描述符。
// Reconcile a missing encryption event against the same live connection on the NimBLE host queue.
static void check_security(struct ble_npl_event *unused) {
    (void)unused;
    portENTER_CRITICAL(&s_ble.q_mux);
    bool current = s_ble.active_conn_epoch == checking_epoch && s_ble.conn_handle == checking_handle &&
                   s_ble.pair_confirmed;
    portEXIT_CRITICAL(&s_ble.q_mux);
    struct ble_gap_conn_desc desc;
    if (!current || s_ble.disc.started || ble_gap_conn_find(checking_handle, &desc) != 0) return;
    if (desc.sec_state.encrypted) {
        struct ble_gap_event event = {.type = BLE_GAP_EVENT_ENC_CHANGE};
        event.enc_change.conn_handle = checking_handle;
        ble_gap_event_cb(&event, (void *)(uintptr_t)checking_epoch);
    } else {
        ble_npl_callout_reset(&security_check, ble_npl_time_ms_to_ticks32(500));
    }
}

static bool ble_check_memory_gate_locked(void) {
    uint32_t int_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    uint32_t int_lrg = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    uint32_t dma_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    uint32_t dma_lrg = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    uint32_t ps_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint32_t ps_lrg = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    s_ble.gate_internal_free = int_free;
    s_ble.gate_internal_largest = int_lrg;
    s_ble.gate_dma_free = dma_free;
    s_ble.gate_dma_largest = dma_lrg;
    s_ble.gate_psram_free = ps_free;
    s_ble.gate_psram_largest = ps_lrg;

    bool pass = (int_free >= PN_BLE_MIN_INTERNAL_FREE && int_lrg >= PN_BLE_MIN_INTERNAL_LARGEST &&
                 dma_free >= PN_BLE_MIN_DMA_FREE && dma_lrg >= PN_BLE_MIN_DMA_LARGEST &&
                 ps_free >= PN_BLE_MIN_PSRAM_FREE && ps_lrg >= PN_BLE_MIN_PSRAM_LARGEST);
    ESP_LOGI(BLE_TAG, "Memory gate %s: int=%u/%u dma=%u/%u psram=%u/%u",
             pass ? "PASS" : "REFUSE",
             (unsigned)int_free, (unsigned)int_lrg,
             (unsigned)dma_free, (unsigned)dma_lrg,
             (unsigned)ps_free, (unsigned)ps_lrg);
    if (!pass) {
        s_ble.mem_refusals++;
    }
    return pass;
}

static int ble_start_stack_locked(uint32_t radio_epoch) {
    if (s_ble.stack_initialized) {
        return 0;
    }
    if (!s_ble.host_done_sem || !ble_check_memory_gate_locked()) {
        return -2; /* 内存门禁拒绝 / Memory gate refused */
    }
    ble_clear_queues();
    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.active_radio_epoch = radio_epoch;
    s_ble.active_conn_epoch = 0u;
    s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_ble.synced = false;
    s_ble.pair_confirmed = false;
    s_ble.enc_deferred = false;
    portEXIT_CRITICAL(&s_ble.q_mux);
    memset(&s_ble.disc, 0, sizeof(s_ble.disc));

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(BLE_TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return (int)err;
    }

    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    /* 注册并恢复 NVS 绑定存储（绝不擦除 NVS 或触碰 VCOM）。/ Register & restore NVS bond store. */
    ble_store_config_init();
    if (ble_npl_callout_init(&security_check, nimble_port_get_dflt_eventq(), check_security, NULL) != 0) {
        (void)nimble_port_deinit();
        return -1;
    }

    if (s_ble.host_done_sem) {
        (void)xSemaphoreTake(s_ble.host_done_sem, 0);
    }
    TaskHandle_t task = NULL;
    BaseType_t ok = xTaskCreatePinnedToCore(
        ble_host_task,
        "nimble_host",
        CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE,
        NULL,
        configMAX_PRIORITIES - 4,
        &task,
        0);
    if (ok != pdPASS) {
        ESP_LOGE(BLE_TAG, "Failed to create nimble_host task");
        ble_npl_callout_deinit(&security_check);
        (void)nimble_port_deinit();
        return -1;
    }
    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.host_task = task;
    portEXIT_CRITICAL(&s_ble.q_mux);
    s_ble.stack_initialized = true;
    s_ble.deferred_start = false;
    s_ble.start_count++;
    ESP_LOGI(BLE_TAG, "NimBLE stack started (epoch=%lu starts=%lu)",
             (unsigned long)radio_epoch, (unsigned long)s_ble.start_count);
    return 0;
}

static bool ble_stop_stack_locked(uint32_t timeout_ms) {
    s_ble.deferred_start = false;
    if (!s_ble.stack_initialized) {
        ble_clear_queues();
        return true;
    }
    if (!s_ble.stop_sent) {
        (void)ble_gap_disc_cancel();
        (void)ble_gap_conn_cancel();
        uint16_t ch;
        TaskHandle_t htask;
        portENTER_CRITICAL(&s_ble.q_mux);
        ch = s_ble.conn_handle;
        htask = s_ble.host_task;
        portEXIT_CRITICAL(&s_ble.q_mux);

        if (ch != BLE_HS_CONN_HANDLE_NONE) {
            (void)ble_gap_terminate(ch, BLE_ERR_REM_USER_CONN_TERM);
            vTaskDelay(pdMS_TO_TICKS(25));
        }
        if (htask) {
            s_ble.host_stack_hwm = (uint32_t)uxTaskGetStackHighWaterMark(htask);
        }

        int rc = nimble_port_stop();
        if (rc != 0) {
            ESP_LOGW(BLE_TAG, "nimble_port_stop rc=%d", rc);
            return false;
        }
        s_ble.stop_sent = true;
    }
    if (!s_ble.host_joined) {
        uint32_t wait_ms = timeout_ms ? timeout_ms : 2500u;
        if (!s_ble.host_done_sem || xSemaphoreTake(s_ble.host_done_sem, pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
            ESP_LOGW(BLE_TAG, "Missing nimble_host exit confirmation (%u ms)", (unsigned)wait_ms);
            return false;
        }
        s_ble.host_joined = true;
        ble_npl_callout_deinit(&security_check);
    }
    esp_err_t derr = nimble_port_deinit();
    if (derr != ESP_OK) {
        ESP_LOGW(BLE_TAG, "nimble_port_deinit err=%s", esp_err_to_name(derr));
        return false;
    }

    portENTER_CRITICAL(&s_ble.q_mux);
    s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_ble.synced = false;
    s_ble.pair_confirmed = false;
    s_ble.enc_deferred = false;
    portEXIT_CRITICAL(&s_ble.q_mux);
    s_ble.disc.active = false;
    s_ble.stack_initialized = false;
    s_ble.stop_sent = s_ble.host_joined = false;
    s_ble.stop_count++;
    ble_clear_queues();
    ESP_LOGI(BLE_TAG, "NimBLE stack stopped (stops=%lu host_hwm=%lu)",
             (unsigned long)s_ble.stop_count, (unsigned long)s_ble.host_stack_hwm);
    return true;
}

/* =========================================================================
 * 执行状态机副作用意图（仅在 s_ble.mutex 下调用）
 * Execute pure state-machine side-effect intents (under s_ble.mutex)
 * ========================================================================= */

static void ble_apply_effects_locked(pn_media_t *media, const char *dir,
                                     const pn_bt_effects_t *effects,
                                     bool allow_storage, bool defer_start,
                                     uint64_t now_ms, pn_reader_action_t *action_out);

static void ble_feed_internal_ev_locked(pn_media_t *media, const char *dir,
                                        const pn_bt_event_t *ev,
                                        bool allow_storage, bool defer_start,
                                        uint64_t now_ms, pn_reader_action_t *action_out) {
    pn_bt_effects_t eff;
    pn_bt_sm_step(&s_ble.sm, ev, now_ms, &eff);
    s_ble.ui_urgent_dirty = true;
    ble_apply_effects_locked(media, dir, &eff, allow_storage, defer_start, now_ms, action_out);
}

static void ble_apply_effects_locked(pn_media_t *media, const char *dir,
                                     const pn_bt_effects_t *effects,
                                     bool allow_storage, bool defer_start,
                                     uint64_t now_ms, pn_reader_action_t *action_out) {
    if (!effects) return;
    for (size_t i = 0; i < effects->count; i++) {
        const pn_bt_effect_t *e = &effects->items[i];
        switch (e->kind) {
        case PN_BT_EFF_START_STACK:
            if (defer_start) {
                s_ble.deferred_start = true;
                ble_wake_product();
            } else {
                int rc = ble_start_stack_locked(e->radio_epoch);
                if (rc == -2) {
                    pn_bt_event_t mev;
                    memset(&mev, 0, sizeof(mev));
                    mev.kind = PN_BT_EV_MEMORY_LOW;
                    ble_feed_internal_ev_locked(media, dir, &mev, allow_storage, false, now_ms, action_out);
                } else if (rc != 0) {
                    pn_bt_event_t fev;
                    memset(&fev, 0, sizeof(fev));
                    fev.kind = PN_BT_EV_STACK_START_FAILED;
                    fev.radio_epoch = e->radio_epoch;
                    fev.error_code = rc;
                    ble_feed_internal_ev_locked(media, dir, &fev, allow_storage, false, now_ms, action_out);
                }
            }
            break;

        case PN_BT_EFF_STOP_STACK: {
            uint32_t r_epoch = e->radio_epoch;
            if (!ble_stop_stack_locked(2500u)) break;
            pn_bt_event_t sev;
            memset(&sev, 0, sizeof(sev));
            sev.kind = PN_BT_EV_STACK_STOPPED;
            sev.radio_epoch = r_epoch;
            ble_feed_internal_ev_locked(media, dir, &sev, allow_storage, defer_start, now_ms, action_out);
            break;
        }

        case PN_BT_EFF_START_SCAN:
            if (s_ble.stack_initialized && s_ble.synced) {
                (void)ble_gap_disc_cancel();
                struct ble_gap_disc_params params;
                memset(&params, 0, sizeof(params));
                params.passive = 0;
                params.filter_duplicates = 0;
                params.itvl = BLE_GAP_SCAN_FAST_INTERVAL_MIN;
                params.window = BLE_GAP_SCAN_FAST_WINDOW;
                int32_t dur = e->duration_ms > 0 ? e->duration_ms : (int32_t)PN_BT_SCAN_DEFAULT_MS;
                int rc = ble_gap_disc(s_ble.own_addr_type, dur, &params, ble_gap_event_cb, NULL);
                if (rc != 0) {
                    ESP_LOGW(BLE_TAG, "ble_gap_disc rc=%d", rc);
                    pn_bt_event_t done;
                    memset(&done, 0, sizeof(done));
                    done.kind = PN_BT_EV_SCAN_DONE;
                    done.radio_epoch = e->radio_epoch;
                    done.error_code = rc;
                    ble_push_ctrl(&done);
                }
            }
            break;

        case PN_BT_EFF_STOP_SCAN:
            if (s_ble.stack_initialized) {
                (void)ble_gap_disc_cancel();
            }
            break;

        case PN_BT_EFF_CONNECT:
            if (s_ble.stack_initialized && s_ble.synced) {
                (void)ble_gap_disc_cancel();
                (void)ble_gap_conn_cancel();
                bool is_active_peer = (e->peer_slot < PN_BT_MAX_PEERS &&
                                       s_ble.sm.registry.peers[e->peer_slot].state == PN_BT_PEER_ACTIVE);
                ble_addr_t peer;
                peer.type = e->addr.type;
                memcpy(peer.val, e->addr.val, PN_BT_ADDR_LEN);
                portENTER_CRITICAL(&s_ble.q_mux);
                if (is_active_peer) bonded_identity = peer;
                s_ble.active_radio_epoch = e->radio_epoch;
                s_ble.active_conn_epoch = e->conn_epoch;
                s_ble.pair_confirmed = is_active_peer;
                s_ble.explicit_pairing = false;
                s_ble.enc_deferred = false;
                portEXIT_CRITICAL(&s_ble.q_mux);

                struct ble_gap_conn_params cp;
                memset(&cp, 0, sizeof(cp));
                cp.scan_itvl = 0x0010u;
                cp.scan_window = 0x0010u;
                cp.itvl_min = 0x0018u; /* 30 ms */
                cp.itvl_max = 0x0028u; /* 50 ms */
                cp.latency = 0u;
                cp.supervision_timeout = 0x0190u; /* 4 s */
                cp.min_ce_len = 0x0010u;
                cp.max_ce_len = 0x0300u;
                int rc = ble_gap_connect(s_ble.own_addr_type, &peer, 10000, &cp, ble_gap_event_cb,
                                         (void *)(uintptr_t)e->conn_epoch);
                ESP_LOGI(BLE_TAG, "ble_gap_connect slot=%u type=%u %02X:%02X:%02X:%02X:%02X:%02X rc=%d",
                         (unsigned)e->peer_slot, (unsigned)peer.type,
                         (unsigned)peer.val[5], (unsigned)peer.val[4], (unsigned)peer.val[3],
                         (unsigned)peer.val[2], (unsigned)peer.val[1], (unsigned)peer.val[0], rc);
                if (rc != 0) {
                    ESP_LOGW(BLE_TAG, "ble_gap_connect rc=%d", rc);
                    pn_bt_event_t down;
                    memset(&down, 0, sizeof(down));
                    down.kind = PN_BT_EV_LINK_DOWN;
                    down.radio_epoch = e->radio_epoch;
                    down.conn_epoch = e->conn_epoch;
                    down.error_code = rc;
                    ble_push_ctrl(&down);
                }
            }
            break;

        case PN_BT_EFF_DISCONNECT:
            if (s_ble.stack_initialized) {
                (void)ble_gap_conn_cancel();
                uint16_t ch;
                portENTER_CRITICAL(&s_ble.q_mux);
                ch = s_ble.conn_handle;
                portEXIT_CRITICAL(&s_ble.q_mux);
                if (ch != BLE_HS_CONN_HANDLE_NONE) {
                    (void)ble_gap_terminate(ch, BLE_ERR_REM_USER_CONN_TERM);
                }
            }
            break;

        case PN_BT_EFF_PAIR_ACCEPT:
            if (s_ble.stack_initialized) {
                uint16_t ch;
                bool deferred;
                pn_bt_addr_t def_addr;
                uint32_t r_ep, c_ep;
                portENTER_CRITICAL(&s_ble.q_mux);
                s_ble.pair_confirmed = true;
                s_ble.explicit_pairing = true;
                ch = s_ble.conn_handle;
                deferred = s_ble.enc_deferred;
                def_addr = s_ble.enc_deferred_addr;
                s_ble.enc_deferred = false;
                r_ep = s_ble.active_radio_epoch;
                c_ep = s_ble.active_conn_epoch;
                portEXIT_CRITICAL(&s_ble.q_mux);
                if (ch != BLE_HS_CONN_HANDLE_NONE) {
                    if (deferred) {
                        pn_bt_event_t enc;
                        memset(&enc, 0, sizeof(enc));
                        enc.kind = PN_BT_EV_ENCRYPTED;
                        enc.radio_epoch = r_ep;
                        enc.conn_epoch = c_ep;
                        enc.addr = def_addr;
                        ble_push_ctrl(&enc);
                        ble_begin_hid_discovery(ch, r_ep, c_ep);
                    } else {
                        int rc = ble_gap_security_initiate(ch);
                        ESP_LOGI(BLE_TAG, "PAIR_ACCEPT ble_gap_security_initiate handle=%u rc=%d", (unsigned)ch, rc);
                        if (rc != 0 && rc != BLE_HS_EALREADY) {
                            ESP_LOGW(BLE_TAG, "ble_gap_security_initiate rc=%d", rc);
                            pn_bt_event_t sf;
                            memset(&sf, 0, sizeof(sf));
                            sf.kind = PN_BT_EV_SEC_FAILED;
                            sf.radio_epoch = r_ep;
                            sf.conn_epoch = c_ep;
                            sf.error_code = rc;
                            ble_push_ctrl(&sf);
                        }
                    }
                }
            }
            break;

        case PN_BT_EFF_PAIR_REJECT:
            if (s_ble.stack_initialized) {
                uint16_t ch;
                bool deferred;
                pn_bt_addr_t def_addr;
                portENTER_CRITICAL(&s_ble.q_mux);
                ch = s_ble.conn_handle;
                deferred = s_ble.enc_deferred;
                def_addr = s_ble.enc_deferred_addr;
                s_ble.enc_deferred = false;
                s_ble.pair_confirmed = false;
                portEXIT_CRITICAL(&s_ble.q_mux);
                if (deferred) {
                    ble_addr_t peer;
                    peer.type = def_addr.type;
                    memcpy(peer.val, def_addr.val, PN_BT_ADDR_LEN);
                    (void)ble_store_util_delete_peer(&peer);
                }
                if (ch != BLE_HS_CONN_HANDLE_NONE) {
                    (void)ble_gap_terminate(ch, BLE_ERR_REM_USER_CONN_TERM);
                }
            }
            break;

        case PN_BT_EFF_DELETE_BOND:
            if (s_ble.stack_initialized) {
                ble_addr_t peer;
                peer.type = e->addr.type;
                memcpy(peer.val, e->addr.val, PN_BT_ADDR_LEN);
                int rc = ble_store_util_delete_peer(&peer);
                ESP_LOGI(BLE_TAG, "ble_store_util_delete_peer slot=%u rc=%d", (unsigned)e->peer_slot, rc);
                pn_bt_event_t del;
                memset(&del, 0, sizeof(del));
                del.kind = PN_BT_EV_BOND_DELETED;
                del.radio_epoch = e->radio_epoch;
                del.peer_slot = e->peer_slot;
                del.addr = e->addr;
                ble_feed_internal_ev_locked(media, dir, &del, allow_storage, defer_start, now_ms, action_out);
            }
            break;

        case PN_BT_EFF_PERSIST_PEERS:
            if (allow_storage && media && dir) {
                pn_status_t st = pn_ble_peers_save_dir(media, dir, &s_ble.sm.registry);
                if (st != PN_OK) {
                    ESP_LOGW(BLE_TAG, "ble_peers save failed: %d", (int)st);
                }
            }
            break;

        case PN_BT_EFF_PERSIST_MAP: {
            pn_status_t st = PN_STALE_MEDIA;
            if (allow_storage && media && dir)
                st = pn_ble_peer_map_save_dir(media, dir, e->peer_slot, &s_ble.sm.learn.draft);
            pn_bt_learn_save_result(&s_ble.sm, e, st);
            ESP_LOGI(BLE_TAG, "ble_map[%u] save status=%d", (unsigned)e->peer_slot, (int)st);
            s_ble.ui_urgent_dirty = true;
            break;
        }

        case PN_BT_EFF_CLEAR_MAP:
            if (allow_storage && media && dir && e->peer_slot < PN_BT_MAX_PEERS) {
                pn_status_t st = pn_ble_peer_map_clear_dir(media, dir, e->peer_slot);
                if (st != PN_OK) {
                    ESP_LOGW(BLE_TAG, "ble_map[%u] clear failed: %d", (unsigned)e->peer_slot, (int)st);
                }
            }
            break;

        case PN_BT_EFF_READER_ACTION:
            if (action_out) {
                *action_out = e->reader_action;
            }
            break;

        case PN_BT_EFF_WIFI_GRANTED:
        case PN_BT_EFF_SLEEP_READY:
        case PN_BT_EFF_NONE:
        default:
            break;
        }
    }
}

static void ble_sync_toolbar_locked(void) {
    pn_bt_toolbar_label(&s_ble.sm, s_ble.toolbar_buf, sizeof(s_ble.toolbar_buf));
}

/* =========================================================================
 * 公开板级控制接口 / Public board-level control API
 * ========================================================================= */

void pn_device_ble_init(pn_device_ble_wake_fn wake_fn, void *wake_ctx) {
    if (s_ble.inited) {
        s_ble.wake_fn = wake_fn;
        s_ble.wake_ctx = wake_ctx;
        return;
    }
    memset(&s_ble, 0, sizeof(s_ble));
    s_ble.mutex = xSemaphoreCreateMutex();
    s_ble.host_done_sem = xSemaphoreCreateBinary();
    portMUX_INITIALIZE(&s_ble.q_mux);
    s_ble.wake_fn = wake_fn;
    s_ble.wake_ctx = wake_ctx;
    s_ble.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_ble.last_battery_pct = -1;
    pn_bt_sm_init(&s_ble.sm);
    s_ble.inited = true;
}

bool pn_device_ble_is_compiled(void) {
    return true;
}

void pn_device_ble_load_storage(pn_media_t *media, const char *dir) {
    if (!s_ble.inited || !media || !dir) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(500)) != pdTRUE) return;
    if (!s_ble.storage_loaded) {
        pn_bt_registry_t reg = pn_ble_registry_default();
        pn_status_t st = pn_ble_peers_load_dir(media, dir, &reg);
        if (st == PN_OK) {
            pn_bt_sm_load_registry(&s_ble.sm, &reg);
            for (uint8_t slot = 0u; slot < PN_BT_MAX_PEERS; slot++) {
                if (reg.peers[slot].state == PN_BT_PEER_ACTIVE) {
                    pn_bt_peer_map_t map;
                    memset(&map, 0, sizeof(map));
                    if (pn_ble_peer_map_load_dir(media, dir, slot, &reg.peers[slot].addr,
                                                 reg.peers[slot].slot_gen, &map) == PN_OK) {
                        (void)pn_bt_sm_apply_map(&s_ble.sm, slot, &map);
                    }
                }
            }
            s_ble.storage_loaded = true;
            s_ble.ui_urgent_dirty = true;
            ble_sync_toolbar_locked();
            ESP_LOGI(BLE_TAG, "Loaded ble_peers: wanted=%d recent=%u",
                     (int)reg.wanted, (unsigned)reg.recent_slot);
        } else {
            ESP_LOGW(BLE_TAG, "ble_peers load failed: %d (keeping safe OFF defaults)", (int)st);
        }
    }
    xSemaphoreGive(s_ble.mutex);
}

void pn_device_ble_sync_settings(pn_settings_ui_t *settings_ui, uint64_t now_ms) {
    if (!s_ble.inited || !settings_ui || !settings_ui->impl) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(200)) != pdTRUE) return;
    pn_bt_view_model_t vm;
    pn_bt_sm_snapshot(&s_ble.sm, now_ms, &vm);
    pn_settings_ui_set_ble(settings_ui, &vm);
    s_ble.last_ui_sync_ms = now_ms;
    s_ble.last_ui_state = vm.state;
    s_ble.last_ui_block = vm.block_reason;
    s_ble.last_ui_pair = vm.pair_kind;
    s_ble.last_ui_scan_count = vm.scan_count;
    s_ble.ui_urgent_dirty = false;
    s_ble.ui_scan_dirty = false;
    xSemaphoreGive(s_ble.mutex);
}

bool pn_device_ble_handle_settings_req(pn_media_t *media, const char *dir,
                                       pn_settings_ui_t *settings_ui, int req, uint64_t now_ms) {
    if (req < PN_SETUI_BLE_TOGGLE || req > PN_SETUI_BLE_LEARN_OPT) {
        return false;
    }
    if (!s_ble.inited || (!settings_ui && req != PN_SETUI_BLE_TOGGLE)) return false;
    pn_settings_ble_req_t param;
    memset(&param, 0, sizeof(param));
    param.peer_slot = 0xFFu;
    if (settings_ui) (void)pn_settings_ui_ble_request(settings_ui, &param);

    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(1000)) != pdTRUE) return true;
    pn_bt_effects_t eff;
    memset(&eff, 0, sizeof(eff));
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));

    switch (req) {
    case PN_SETUI_BLE_TOGGLE:
        ev.kind = PN_BT_EV_USER_SET_WANTED;
        ev.wanted = !s_ble.sm.registry.wanted;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_SCAN:
        ev.kind = PN_BT_EV_USER_SCAN_START;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_SCAN_STOP:
        ev.kind = PN_BT_EV_USER_SCAN_STOP;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_SCAN_PICK:
        ev.kind = PN_BT_EV_USER_CONNECT_SCAN;
        ev.addr = param.addr;
        snprintf(ev.name, sizeof(ev.name), "%s", param.name);
        ev.has_hid = param.has_hid;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_CONNECT:
        if (s_ble.sm.active_slot == param.peer_slot &&
            (s_ble.sm.state == PN_BT_READY || s_ble.sm.state == PN_BT_CONNECTING ||
             s_ble.sm.state == PN_BT_SECURING || s_ble.sm.state == PN_BT_DISCOVERING ||
             s_ble.sm.state == PN_BT_SUBSCRIBING)) {
            ev.kind = PN_BT_EV_USER_DISCONNECT;
        } else {
            ev.kind = PN_BT_EV_USER_CONNECT_PEER;
            ev.peer_slot = param.peer_slot;
        }
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_FORGET_OK:
        ev.kind = PN_BT_EV_USER_FORGET_PEER;
        ev.peer_slot = param.peer_slot;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_PAIR_ACCEPT:
        ev.kind = PN_BT_EV_USER_PAIR_ACCEPT;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_PAIR_REJECT:
        ev.kind = PN_BT_EV_USER_PAIR_REJECT;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        break;
    case PN_SETUI_BLE_LEARN:
        (void)pn_bt_learn_begin(&s_ble.sm, now_ms);
        break;
    case PN_SETUI_BLE_LEARN_RETRY:
        (void)pn_bt_learn_retry(&s_ble.sm, now_ms);
        break;
    case PN_SETUI_BLE_LEARN_OPT:
        (void)pn_bt_learn_select_optional(&s_ble.sm, param.opt_action, now_ms);
        break;
    case PN_SETUI_BLE_LEARN_NEXT:
        (void)pn_bt_learn_next_or_save(&s_ble.sm, now_ms, &eff);
        break;
    case PN_SETUI_BLE_LEARN_DEFAULT_OK:
        (void)pn_bt_restore_default_map(&s_ble.sm, param.peer_slot, &eff);
        break;
    case PN_SETUI_BLE_LEARN_DISCARD_OK:
        pn_bt_learn_cancel(&s_ble.sm);
        break;
    default:
        break;
    }

    ble_apply_effects_locked(media, dir, &eff, true, false, now_ms, NULL);
    ble_sync_toolbar_locked();

    if (!settings_ui) {
        xSemaphoreGive(s_ble.mutex);
        return true;
    }
    pn_bt_view_model_t vm;
    pn_bt_sm_snapshot(&s_ble.sm, now_ms, &vm);
    pn_settings_ui_set_ble(settings_ui, &vm);
    s_ble.last_ui_sync_ms = now_ms;
    s_ble.last_ui_state = vm.state;
    s_ble.last_ui_block = vm.block_reason;
    s_ble.last_ui_pair = vm.pair_kind;
    s_ble.last_ui_scan_count = vm.scan_count;
    s_ble.ui_urgent_dirty = false;
    s_ble.ui_scan_dirty = false;
    xSemaphoreGive(s_ble.mutex);
    return true;
}

void pn_device_ble_poll(pn_media_t *media, const char *dir, bool body_visible,
                        bool settings_ble_visible, int battery_pct, bool charging,
                        pn_settings_ui_t *settings_ui, uint64_t now_ms,
                        pn_reader_action_t *action_out, bool *ui_needs_present) {
    if (action_out) *action_out = PN_APP_OPEN;
    if (ui_needs_present) *ui_needs_present = false;
    if (!s_ble.inited) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(50)) != pdTRUE) return;

    /* 1. 处理由 WiFi 归还或解锁延迟到产品任务执行的启栈请求（锁屏期间绝不启栈）。/ 1. Execute deferred stack start (never while sleep-locked). */
    if (s_ble.deferred_start && !s_ble.stack_initialized && s_ble.sm.live_bt && s_ble.sm.state == PN_BT_STARTING &&
        !s_ble.sm.sleep_requested && s_ble.sm.block_reason != PN_BT_BLOCK_SLEEP) {
        s_ble.deferred_start = false;
        uint32_t r_ep = s_ble.sm.radio_epoch;
        int rc = ble_start_stack_locked(r_ep);
        if (rc == -2) {
            pn_bt_event_t mev;
            memset(&mev, 0, sizeof(mev));
            mev.kind = PN_BT_EV_MEMORY_LOW;
            ble_feed_internal_ev_locked(media, dir, &mev, true, false, now_ms, action_out);
        } else if (rc != 0) {
            pn_bt_event_t fev;
            memset(&fev, 0, sizeof(fev));
            fev.kind = PN_BT_EV_STACK_START_FAILED;
            fev.radio_epoch = r_ep;
            fev.error_code = rc;
            ble_feed_internal_ev_locked(media, dir, &fev, true, false, now_ms, action_out);
        }
    }

    /* 2. 上下文同步（正文可见性、设置页可见性、电量）。/ 2. Sync body/settings visibility & battery. */
    if (body_visible != s_ble.last_body_visible) {
        s_ble.last_body_visible = body_visible;
        pn_bt_effects_t eff;
        pn_bt_set_reading_body(&s_ble.sm, body_visible, now_ms, &eff);
        ble_apply_effects_locked(media, dir, &eff, true, false, now_ms, action_out);
    }
    if (settings_ble_visible != s_ble.last_settings_visible) {
        s_ble.last_settings_visible = settings_ble_visible;
        pn_bt_effects_t eff;
        pn_bt_set_settings_visible(&s_ble.sm, settings_ble_visible, now_ms, &eff);
        ble_apply_effects_locked(media, dir, &eff, true, false, now_ms, action_out);
        if (settings_ble_visible) s_ble.ui_urgent_dirty = true;
    }
    if (battery_pct >= 0 && (battery_pct != s_ble.last_battery_pct || charging != s_ble.last_charging)) {
        s_ble.last_battery_pct = battery_pct;
        s_ble.last_charging = charging;
        pn_bt_event_t bev;
        memset(&bev, 0, sizeof(bev));
        bev.kind = PN_BT_EV_BATTERY_STATE;
        bev.battery_percent = battery_pct;
        bev.charging = charging;
        ble_feed_internal_ev_locked(media, dir, &bev, true, false, now_ms, action_out);
    }

    /* 3. 排空控制事件环与扫描广播环。/ 3. Drain control event & discovery ADV rings. */
    pn_bt_event_t ev;
    unsigned drained = 0u;
    while (drained < 16u && ble_pop_ctrl(&ev)) {
        drained++;
        ble_feed_internal_ev_locked(media, dir, &ev, true, false, now_ms, action_out);
    }
    unsigned adv_drained = 0u;
    while (adv_drained < 24u && ble_pop_adv(&ev)) {
        adv_drained++;
        /* 仅当新增设备、新增 HID 标记或补全 SCAN_RSP 名称时标记 UI 更新，纯 RSSI 抖动绝不反复刷屏打断点击。
         * Only mark scan UI dirty on new entries, newly seen HID flag or SCAN_RSP name completion; never churn e-ink on RSSI jitter. */
        bool meaningful = false;
        int ex = -1;
        for (size_t i = 0; i < s_ble.sm.scan_count; i++) {
            if (pn_bt_addr_eq(&s_ble.sm.scan[i].addr, &ev.addr)) {
                ex = (int)i;
                break;
            }
        }
        if (ex < 0) {
            meaningful = (ev.has_hid || ev.name[0] != '\0' || s_ble.sm.scan_count == 0u);
        } else {
            const pn_bt_scan_item_t *old_it = &s_ble.sm.scan[ex];
            if ((ev.has_hid && !old_it->has_hid) || (ev.name[0] != '\0' && old_it->name[0] == '\0')) {
                meaningful = true;
            }
        }
        pn_bt_effects_t eff;
        pn_bt_sm_step(&s_ble.sm, &ev, now_ms, &eff);
        if (meaningful) {
            s_ble.ui_scan_dirty = true;
        }
    }

    /* 4. 推进单调时钟定时。/ 4. Advance monotonic timers. */
    {
        pn_bt_state_t prev_st = s_ble.sm.state;
        pn_bt_learn_phase_t prev_lp = s_ble.sm.learn.phase;
        bool prev_to = s_ble.sm.learn.timed_out;
        pn_bt_effects_t eff;
        pn_bt_tick(&s_ble.sm, now_ms, &eff);
        ble_apply_effects_locked(media, dir, &eff, true, false, now_ms, action_out);
        if (s_ble.sm.state != prev_st || s_ble.sm.learn.phase != prev_lp || s_ble.sm.learn.timed_out != prev_to) {
            s_ble.ui_urgent_dirty = true;
        }
    }

    /* 5. 消费 HID 通知帧（每次最多产出一个正文动作，避免连跳丢帧）。/ 5. Drain HID notify frames. */
    ble_rx_item_t rx;
    unsigned rx_drained = 0u;
    while (rx_drained < 8u && (!action_out || *action_out == PN_APP_OPEN) && ble_pop_rx(&rx)) {
        rx_drained++;
        pn_bt_learn_phase_t lp_before = s_ble.sm.learn.phase;
        uint8_t lstep_before = s_ble.sm.learn.step_index;
        pn_bt_action_t ltest_before = s_ble.sm.learn.last_test_action;
        pn_bt_effects_t eff;
        (void)pn_bt_feed(&s_ble.sm, rx.conn_epoch, rx.attr_handle, rx.data, rx.len, now_ms, &eff);
        ble_apply_effects_locked(media, dir, &eff, true, false, now_ms, action_out);
        if (s_ble.sm.learn.phase != lp_before || s_ble.sm.learn.step_index != lstep_before ||
            s_ble.sm.learn.last_test_action != ltest_before || s_ble.sm.learn.phase != PN_BT_LEARN_OFF) {
            s_ble.ui_urgent_dirty = true;
        }
    }

    ble_sync_toolbar_locked();

    /* 6. 节流刷新设置 UI（扫描期仅在有实质变化时 <= 0.5 Hz 合并刷新，状态/配对/学习立即刷新）。
     * 6. Throttled Settings UI refresh (coalesce meaningful scan changes <= 0.5 Hz; immediate on state/pair/learn). */
    if (settings_ui && settings_ui->impl && settings_ble_visible) {
        bool state_changed = (s_ble.sm.state != s_ble.last_ui_state ||
                              s_ble.sm.block_reason != s_ble.last_ui_block ||
                              s_ble.sm.pair_kind != s_ble.last_ui_pair);
        bool scan_due = s_ble.ui_scan_dirty &&
                        (now_ms >= s_ble.last_ui_sync_ms && (now_ms - s_ble.last_ui_sync_ms) >= PN_BLE_SCAN_UI_MIN_MS);
        if (s_ble.ui_urgent_dirty || state_changed || scan_due) {
            pn_bt_view_model_t vm;
            pn_bt_sm_snapshot(&s_ble.sm, now_ms, &vm);
            pn_settings_ui_set_ble(settings_ui, &vm);
            s_ble.last_ui_sync_ms = now_ms;
            s_ble.last_ui_state = vm.state;
            s_ble.last_ui_block = vm.block_reason;
            s_ble.last_ui_pair = vm.pair_kind;
            s_ble.last_ui_scan_count = vm.scan_count;
            s_ble.ui_urgent_dirty = false;
            s_ble.ui_scan_dirty = false;
            if (ui_needs_present) *ui_needs_present = true;
        }
    }

    xSemaphoreGive(s_ble.mutex);
}

const char *pn_device_ble_toolbar_status(void) {
    return s_ble.toolbar_buf;
}

bool pn_device_ble_wifi_acquire(uint32_t timeout_ms) {
    if (!s_ble.inited) return true;
    uint32_t wait = timeout_ms > 0u ? timeout_ms : 3000u;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(wait)) != pdTRUE) {
        return false;
    }
    uint64_t now = ble_now_ms();
    pn_bt_effects_t eff;
    bool granted = pn_bt_rf_acquire_wifi(&s_ble.sm, now, &eff);
    if (!granted) {
        /* 同步拆栈释放 BLE 控制器与射频，绝不违反 live_bt + live_wifi <= 1。/ Sync teardown before WiFi starts. */
        ble_apply_effects_locked(NULL, NULL, &eff, false, false, now, NULL);
        granted = (s_ble.sm.live_wifi && !s_ble.sm.live_bt && !s_ble.stack_initialized);
    }
    s_ble.ui_urgent_dirty = true;
    ble_sync_toolbar_locked();
    xSemaphoreGive(s_ble.mutex);
    ble_wake_product();
    return granted;
}

void pn_device_ble_wifi_release(void) {
    if (!s_ble.inited) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(1000)) != pdTRUE) return;
    uint64_t now = ble_now_ms();
    pn_bt_effects_t eff;
    pn_bt_rf_release_wifi(&s_ble.sm, now, &eff);
    /* 将实际启栈推迟到主产品任务执行，避免小栈 WiFi worker 栈溢出。/ Defer actual stack start to product task. */
    ble_apply_effects_locked(NULL, NULL, &eff, false, true, now, NULL);
    s_ble.ui_urgent_dirty = true;
    ble_sync_toolbar_locked();
    xSemaphoreGive(s_ble.mutex);
    ble_wake_product();
}

bool pn_device_ble_prepare_sleep(uint32_t timeout_ms) {
    if (!s_ble.inited) return true;
    uint32_t wait = timeout_ms > 0u ? timeout_ms : 2500u;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(wait)) != pdTRUE) {
        ESP_LOGW(BLE_TAG, "prepare_sleep mutex timeout (%u ms)", (unsigned)wait);
        return false;
    }
    uint64_t now = ble_now_ms();
    s_ble.deferred_start = false;
    pn_bt_effects_t eff;
    bool stopping = s_ble.sm.state == PN_BT_STOPPING;
    bool ready = pn_bt_prepare_sleep(&s_ble.sm, now, &eff);
    if (!ready) {
        ble_apply_effects_locked(NULL, NULL, &eff, false, false, now, NULL);
    }
    /* 兜底保障：即使进入时处于 STOPPING 或 deferred_start，也确保 NimBLE 与控制器彻底关闭且状态机归位。
     * Safeguard: guarantee full NimBLE/controller teardown and SM settlement even if entered from STOPPING or deferred_start. */
    s_ble.deferred_start = false;
    if (s_ble.stack_initialized && ((!ready && !stopping) || !ble_stop_stack_locked(wait))) {
        xSemaphoreGive(s_ble.mutex);
        return false;
    }
    if (s_ble.sm.live_bt) {
        pn_bt_event_t sev;
        memset(&sev, 0, sizeof(sev));
        sev.kind = PN_BT_EV_STACK_STOPPED;
        sev.radio_epoch = s_ble.sm.radio_epoch;
        ble_feed_internal_ev_locked(NULL, NULL, &sev, false, false, now, NULL);
    }
    ble_clear_queues();
    ble_sync_toolbar_locked();
    ESP_LOGI(BLE_TAG, "Lock BLE shutdown done: stack=%d live_bt=%d state=%d block=%d",
             (int)s_ble.stack_initialized, (int)s_ble.sm.live_bt,
             (int)s_ble.sm.state, (int)s_ble.sm.block_reason);
    bool stopped = !s_ble.stack_initialized && !s_ble.sm.live_bt;
    xSemaphoreGive(s_ble.mutex);
    return stopped;
}

void pn_device_ble_resume_from_sleep(bool in_reading_body, uint64_t now_ms) {
    if (!s_ble.inited) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(500)) != pdTRUE) return;
    s_ble.last_body_visible = in_reading_body;
    pn_bt_effects_t eff;
    pn_bt_resume_from_sleep(&s_ble.sm, in_reading_body, now_ms, &eff);
    ble_apply_effects_locked(NULL, NULL, &eff, false, true, now_ms, NULL);
    s_ble.ui_urgent_dirty = true;
    ble_sync_toolbar_locked();
    xSemaphoreGive(s_ble.mutex);
}

void pn_device_ble_diag_snapshot(pn_device_ble_diag_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->compiled = true;
    out->active_slot = 0xFFu;
    if (!s_ble.inited) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(100)) != pdTRUE) return;

    out->stack_running = s_ble.stack_initialized;
    out->wanted = s_ble.sm.registry.wanted;
    out->state = s_ble.sm.state;
    out->block_reason = s_ble.sm.block_reason;
    out->rf_owner = s_ble.sm.live_wifi ? PN_BT_RF_WIFI : (s_ble.sm.live_bt ? PN_BT_RF_BLE : PN_BT_RF_NONE);
    out->active_slot = s_ble.sm.active_slot;
    uint8_t pc = 0u;
    for (unsigned i = 0u; i < PN_BT_MAX_PEERS; i++) {
        if (s_ble.sm.registry.peers[i].state != PN_BT_PEER_EMPTY) pc++;
    }
    out->peer_count = pc;
    out->scan_count = (uint8_t)s_ble.sm.scan_count;
    out->pair_kind = s_ble.sm.pair_kind;
    out->encrypted = s_ble.sm.encrypted;
    out->hid_verified = s_ble.sm.hid_verified;
    out->input_subscribed = s_ble.sm.input_subscribed;
    out->channel_count = (uint8_t)s_ble.sm.channel_count;
    out->radio_epoch = s_ble.sm.radio_epoch;
    out->conn_epoch = s_ble.sm.conn_epoch;
    out->emitted_actions = s_ble.sm.emitted_actions;
    out->dropped_stale = s_ble.sm.dropped_stale_events;
    out->dropped_unready = s_ble.sm.dropped_unready_frames;
    out->start_count = s_ble.start_count;
    out->stop_count = s_ble.stop_count;
    out->mem_refusals = s_ble.mem_refusals;
    TaskHandle_t htask;
    portENTER_CRITICAL(&s_ble.q_mux);
    htask = s_ble.host_task;
    out->host_stack_hwm = s_ble.host_stack_hwm;
    portEXIT_CRITICAL(&s_ble.q_mux);
    if (htask) {
        out->host_stack_hwm = (uint32_t)uxTaskGetStackHighWaterMark(htask);
    }
    out->gate_internal_free = s_ble.gate_internal_free;
    out->gate_internal_largest = s_ble.gate_internal_largest;
    out->gate_dma_free = s_ble.gate_dma_free;
    out->gate_dma_largest = s_ble.gate_dma_largest;
    out->gate_psram_free = s_ble.gate_psram_free;
    out->gate_psram_largest = s_ble.gate_psram_largest;
    snprintf(out->notice, sizeof(out->notice), "%s", s_ble.sm.notice);
    xSemaphoreGive(s_ble.mutex);
}

void pn_device_ble_diag_scan_copy(pn_device_ble_scan_copy_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!s_ble.inited) return;
    if (xSemaphoreTake(s_ble.mutex, pdMS_TO_TICKS(100)) != pdTRUE) return;
    out->count = s_ble.sm.scan_count;
    if (out->count > PN_BT_MAX_SCAN) out->count = PN_BT_MAX_SCAN;
    if (out->count > 0u) {
        memcpy(out->items, s_ble.sm.scan, out->count * sizeof(out->items[0]));
    }
    xSemaphoreGive(s_ble.mutex);
}

#else

/* 非 BLE-ON 构建保持空编译单元占位，零 bt/nimble 符号。/ Empty translation-unit placeholder when BLE turner is disabled. */
typedef int pn_device_ble_disabled_tu_t;

#endif
