/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）同源核心单测：5 机型/Keyboard/Consumer/阅星瞳/16B学习与DISABLED、149/150/151ms 合成 release、单射频仲裁、代次隔离、Just Works/DISPLAY、1/4/12s 回连、锁屏拆栈。
 * English: Unit tests for Pragmatic V1 shared BLE core: 5 models/Keyboard/Consumer/Yuexingtong/16B learning & DISABLED, 149/150/151 ms release boundary, single-RF arbiter, epochs, Just Works/DISPLAY, 1/4/12 s reconnect, sleep teardown.
 */
#include "pn_ble_turner.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static pn_bt_addr_t addr_of(uint8_t last) {
    pn_bt_addr_t a = {1u, {0x10u, 0x20u, 0x30u, 0x40u, 0x50u, last}};
    return a;
}

static bool has_effect(const pn_bt_effects_t *eff, pn_bt_effect_kind_t kind) {
    for (size_t i = 0; i < eff->count; i++) {
        if (eff->items[i].kind == kind) {
            return true;
        }
    }
    return false;
}

static size_t count_effect(const pn_bt_effects_t *eff, pn_bt_effect_kind_t kind) {
    size_t n = 0u;
    for (size_t i = 0; i < eff->count; i++) {
        if (eff->items[i].kind == kind) {
            n++;
        }
    }
    return n;
}

static void assert_rf_invariant(const pn_bt_sm_t *sm) {
    assert(((int)sm->live_bt + (int)sm->live_wifi) <= 1);
}

static void drive_to_ready(pn_bt_sm_t *sm, const char *name, pn_bt_addr_t addr, uint64_t *t) {
    pn_bt_effects_t eff;
    pn_bt_event_t ev;

    /* 1. 启用总开关 -> START_STACK -> STACK_STARTED。/ Enable master switch -> start stack -> started. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_SET_WANTED;
    ev.wanted = true;
    pn_bt_sm_step(sm, &ev, *t, &eff);
    assert_rf_invariant(sm);
    assert(has_effect(&eff, PN_BT_EFF_START_STACK) && has_effect(&eff, PN_BT_EFF_PERSIST_PEERS));

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_STACK_STARTED;
    ev.radio_epoch = sm->radio_epoch;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_IDLE);

    /* 2. 扫描 -> 广告 -> 用户点选 -> CONNECT。/ Scan -> ADV -> connect scan item. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_SCAN_START;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_SCANNING && has_effect(&eff, PN_BT_EFF_START_SCAN));

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_ADV_REPORT;
    ev.radio_epoch = sm->radio_epoch;
    ev.addr = addr;
    snprintf(ev.name, sizeof(ev.name), "%s", name);
    ev.rssi = -52;
    ev.has_hid = true;
    ev.connectable = true;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->scan_count == 1u);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_CONNECT_SCAN;
    ev.addr = addr;
    snprintf(ev.name, sizeof(ev.name), "%s", name);
    ev.has_hid = true;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_CONNECTING && has_effect(&eff, PN_BT_EFF_CONNECT));
    assert(sm->registry.peers[sm->active_slot].state == PN_BT_PEER_PENDING);

    /* 3. LINK_UP -> PAIR_REQUEST (Just Works) -> USER_PAIR_ACCEPT -> ENCRYPTED -> HID_DISCOVERED -> SUBSCRIBED。 */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_LINK_UP;
    ev.radio_epoch = sm->radio_epoch;
    ev.conn_epoch = sm->conn_epoch;
    ev.addr = addr;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_SECURING && !pn_bt_input_gate_open(sm));

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_PAIR_REQUEST;
    ev.radio_epoch = sm->radio_epoch;
    ev.conn_epoch = sm->conn_epoch;
    ev.addr = addr;
    ev.pair_kind = PN_BT_PAIR_JUST_WORKS;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->pair_kind == PN_BT_PAIR_JUST_WORKS);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_PAIR_ACCEPT;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(has_effect(&eff, PN_BT_EFF_PAIR_ACCEPT) && sm->pair_kind == PN_BT_PAIR_NONE);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_ENCRYPTED;
    ev.radio_epoch = sm->radio_epoch;
    ev.conn_epoch = sm->conn_epoch;
    ev.addr = addr;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_DISCOVERING && !pn_bt_input_gate_open(sm));

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_HID_DISCOVERED;
    ev.radio_epoch = sm->radio_epoch;
    ev.conn_epoch = sm->conn_epoch;
    ev.has_hid = true;
    ev.channel_count = 3u;
    ev.channels[0] = (pn_bt_channel_t){.handle = 0x21u, .report_id = 1u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_VENDOR_INPUT, .subscribed = true};
    ev.channels[1] = (pn_bt_channel_t){.handle = 0x25u, .report_id = 2u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_REPORT_KEYBOARD, .subscribed = true};
    ev.channels[2] = (pn_bt_channel_t){.handle = 0x29u, .report_id = 3u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_CONSUMER, .subscribed = true};
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_SUBSCRIBING && !pn_bt_input_gate_open(sm));

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_SUBSCRIBED;
    ev.radio_epoch = sm->radio_epoch;
    ev.conn_epoch = sm->conn_epoch;
    pn_bt_sm_step(sm, &ev, *t += 10u, &eff);
    assert(sm->state == PN_BT_READY && pn_bt_input_gate_open(sm));
    assert(sm->registry.peers[sm->active_slot].state == PN_BT_PEER_ACTIVE);
    assert(has_effect(&eff, PN_BT_EFF_PERSIST_PEERS));
}

static void test_decoder_matrix(void) {
    pn_bt_decoder_t dec;
    pn_bt_channel_t ch_vendor = {.handle = 0x21u, .report_id = 1u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_VENDOR_INPUT, .subscribed = true};
    pn_bt_channel_t ch_rid2 = {.handle = 0x22u, .report_id = 2u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_VENDOR_INPUT, .subscribed = true};
    pn_bt_channel_t ch_rid3 = {.handle = 0x23u, .report_id = 3u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_VENDOR_INPUT, .subscribed = true};
    pn_bt_channel_t ch_rid4 = {.handle = 0x24u, .report_id = 4u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_VENDOR_INPUT, .subscribed = true};
    pn_bt_channel_t ch_kbd = {.handle = 0x25u, .report_id = 1u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_REPORT_KEYBOARD, .subscribed = true};
    pn_bt_channel_t ch_cons = {.handle = 0x29u, .report_id = 3u, .report_type = PN_BT_REPORT_TYPE_INPUT, .kind = PN_BT_CH_CONSUMER, .subscribed = true};

    /* 1. 名称严格区分大小写识别 5 个型号。/ Case-sensitive model detection. */
    assert(pn_bt_detect_model("Free 2") == PN_BT_MODEL_FREE2);
    assert(pn_bt_detect_model("free 2") == PN_BT_MODEL_NONE);
    assert(pn_bt_detect_model("Free3-R") == PN_BT_MODEL_FREE3_R);
    assert(pn_bt_detect_model("Smart 1-E") == PN_BT_MODEL_SMART1_E);
    assert(pn_bt_detect_model("HBTR002-X") == PN_BT_MODEL_HBTR002_X);
    assert(pn_bt_detect_model("HBTR003-X") == PN_BT_MODEL_HBTR003_X);

    /* 2. Free 2: 1B 0x01(PREV)/0x02(NEXT)、3B rid=3/4 01/02 00 00、首通道锁定防双翻。/ Free 2 1B, 3B and channel-lock dedup. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_FREE2, false);
    const uint8_t f2_1b_prev[1] = {0x01u};
    const uint8_t f2_1b_next[1] = {0x02u};
    const uint8_t f2_1b_zero[1] = {0x00u};
    const uint8_t f2_3b_prev[3] = {0x01u, 0x00u, 0x00u};
    const uint8_t f2_3b_next[3] = {0x02u, 0x00u, 0x00u};
    const uint8_t f2_3b_rel[3]  = {0x00u, 0x00u, 0x00u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, f2_1b_prev, 1u, 100u) == PN_BT_ACT_PREVIOUS);
    /* 首通道已锁 rid=1，rid=3 重复报告必须被忽略。/ Locked to rid=1; duplicate on rid=3 ignored. */
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_prev, 3u, 105u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, f2_1b_zero, 1u, 120u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, f2_1b_next, 1u, 140u) == PN_BT_ACT_NEXT);

    pn_bt_decoder_reset(&dec, PN_BT_MODEL_FREE2, false);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_next, 3u, 200u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid4, f2_3b_next, 3u, 205u) == PN_BT_ACT_NONE); /* rid=4 blocked by rid=3 lock */
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_next, 3u, 230u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_rel, 3u, 250u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_prev, 3u, 280u) == PN_BT_ACT_PREVIOUS);

    /* 3. Free3-R: rid=3 3B 上(02)/下(01)/待机(08 默认忽略，allow_standby=true 锁屏) + 去重。/ Free3-R up/down/standby + dedup. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_FREE3_R, false);
    const uint8_t f3_up[3]   = {0x02u, 0x00u, 0x00u};
    const uint8_t f3_down[3] = {0x01u, 0x00u, 0x00u};
    const uint8_t f3_stby[3] = {0x08u, 0x00u, 0x00u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f3_up, 3u, 100u) == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f3_up, 3u, 120u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_rel, 3u, 140u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f3_down, 3u, 160u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f2_3b_rel, 3u, 180u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f3_stby, 3u, 200u) == PN_BT_ACT_NONE);
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_FREE3_R, true);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid3, f3_stby, 3u, 220u) == PN_BT_ACT_LOCK);

    /* 4. Smart 1-E: rid=1 1B 短按与快连双击（无松开包连击均可立即触发）。/ Smart 1-E fast double click. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_SMART1_E, false);
    const uint8_t s1_prev[1] = {0x01u};
    const uint8_t s1_next[1] = {0x02u};
    const uint8_t s1_stby[1] = {0x06u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, s1_next, 1u, 100u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, s1_next, 1u, 130u) == PN_BT_ACT_NEXT); /* 快连双击不吞键 / Fast double click fires */
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, s1_prev, 1u, 160u) == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, s1_stby, 1u, 190u) == PN_BT_ACT_NONE);

    /* 5. HBTR002-X / HBTR003-X: rid=2 4B 12-bit 滑动，|dx|=99 忽略，|dx|=100 触发，竖滑忽略、斜滑、重复抬手与待机。
     * HBTR002-X / HBTR003-X 12-bit touch swipe: dx=99 ignored, dx=100 fires, vertical ignored, diagonal, repeat-lift & standby. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_HBTR002_X, false);
    /* flag=7(down), x=500 (0x1F4 -> b1=0xF4, b2_lo=0x01), y=500 (0x1F4 -> b2_hi=0x40, b3=0x1F) */
    uint8_t hb_down[4] = {0x07u, 0xF4u, 0x41u, 0x1Fu};
    /* flag=0(lift), dx=+99 (x=599=0x257), dy=0 (y=500=0x1F4) -> ignored */
    uint8_t hb_up99[4] = {0x00u, 0x57u, 0x42u, 0x1Fu};
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_down, 4u, 100u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_up99, 4u, 140u) == PN_BT_ACT_NONE);
    /* 抬手后重复 lift 不误触发。/ Repeated lift after touch end never triggers. */
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_up99, 4u, 160u) == PN_BT_ACT_NONE);

    /* dx=+100 (x=600=0x258), dy=0 -> PREVIOUS (right swipe = previous page) */
    uint8_t hb_up100[4] = {0x00u, 0x58u, 0x42u, 0x1Fu};
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_down, 4u, 200u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_up100, 4u, 240u) == PN_BT_ACT_PREVIOUS);

    /* dx=-100 (x=400=0x190), dy=0 -> NEXT (left swipe = next page) */
    uint8_t hb_left100[4] = {0x02u, 0x90u, 0x41u, 0x1Fu};
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_down, 4u, 300u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_left100, 4u, 340u) == PN_BT_ACT_NEXT);

    /* 竖滑 |dy|=120, dx=0 -> 忽略（|dy| > |dx|）；斜滑 |dx|=120, |dy|=100 -> 选水平主轴 PREVIOUS。 */
    uint8_t hb_vdown[4] = {0x00u, 0xF4u, 0xC1u, 0x26u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_down, 4u, 400u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_vdown, 4u, 440u) == PN_BT_ACT_NONE);
    uint8_t hb_diag[4] = {0x00u, 0x6Cu, 0x82u, 0x25u}; /* x=620 (+120), y=600 (+100) -> |dy|<=|dx| = PREVIOUS */
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_down, 4u, 500u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_rid2, hb_diag, 4u, 540u) == PN_BT_ACT_PREVIOUS);
    /* HBTR003-X 待机键边沿防连发。/ HBTR003-X standby edge latch. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_HBTR003_X, true);
    const uint8_t hb_stby[2] = {0x00u, 0x10u};
    const uint8_t hb_stby_rel[2] = {0x00u, 0x00u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, hb_stby, 2u, 600u) == PN_BT_ACT_LOCK);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, hb_stby, 2u, 620u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, hb_stby_rel, 2u, 640u) == PN_BT_ACT_NONE);

    /* 6. 标准 HID Keyboard (0x07): 8B & 9B、6KRO、修饰键组合、ErrorRollOver 0x01/0x02/0x03 丢弃且不误判阅星瞳。 */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_NONE, false);
    const uint8_t kbd_pgdn[8]   = {0, 0, 0x4Eu, 0, 0, 0, 0, 0};
    const uint8_t kbd_rel[8]    = {0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t kbd_9b_up[9]  = {1u, 0, 0, 0x52u, 0, 0, 0, 0, 0};
    const uint8_t kbd_9b_rel[9] = {1u, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t kbd_space[8]  = {0, 0, 0x2Cu, 0, 0, 0, 0, 0};
    const uint8_t kbd_sh_sp[8]  = {0x02u, 0, 0x2Cu, 0, 0, 0, 0, 0};
    const uint8_t kbd_ctrl_sp[8]= {0x01u, 0, 0x2Cu, 0, 0, 0, 0, 0};
    const uint8_t kbd_err[8]    = {0, 0, 0x01u, 0x01u, 0x01u, 0x01u, 0x01u, 0x01u};
    const uint8_t kbd_6kro[8]   = {0, 0, 0x4Eu, 0x4Bu, 0, 0, 0, 0}; /* PageDown held + new PageUp edge -> PREVIOUS */
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_pgdn, 8u, 100u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_pgdn, 8u, 120u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_6kro, 8u, 140u) == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_rel, 8u, 160u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_9b_up, 9u, 180u) == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_9b_rel, 9u, 200u) == PN_BT_ACT_NONE);
    const uint8_t kbd_enter[8]  = {0, 0, 0x28u, 0, 0, 0, 0, 0};
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_space, 8u, 220u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_rel, 8u, 240u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_enter, 8u, 250u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_rel, 8u, 255u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_sh_sp, 8u, 260u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_rel, 8u, 280u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_ctrl_sp, 8u, 300u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, kbd_err, 8u, 320u) == PN_BT_ACT_NONE);
    /* 1 B 0x01 on Keyboard channel must NOT be misclassified as Yuexingtong! */
    const uint8_t one_b_01[1] = {0x01u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_kbd, one_b_01, 1u, 340u) == PN_BT_ACT_NONE);

    /* 7. Consumer (0x0C): AC Back/Forward, Scan Prev/Next, Vol/Mute 忽略。/ Consumer mappings & mute/vol ignored. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_NONE, false);
    const uint8_t c_rel[2]   = {0x00u, 0x00u};
    const uint8_t c_prev[2]  = {0xB6u, 0x00u};
    const uint8_t c_next[2]  = {0xB5u, 0x00u};
    const uint8_t ac_back[2] = {0x24u, 0x02u};
    const uint8_t ac_fwd[2]  = {0x25u, 0x02u};
    const uint8_t vol_up[2]  = {0xE9u, 0x00u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, ac_back, 2u, 100u) == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, c_rel,   2u, 120u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, ac_fwd,  2u, 140u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, c_rel,   2u, 160u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, c_prev,  2u, 170u) == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, c_rel,   2u, 175u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, c_next,  2u, 180u) == PN_BT_ACT_NEXT);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, c_rel,   2u, 185u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, NULL, &ch_cons, vol_up,  2u, 190u) == PN_BT_ACT_NONE);

    /* 8. 阅星瞳 1 B 短码（0x01=PREV, 0x02=NEXT）与 149/150/151 ms 合成 release 严格边界。/ Yuexingtong 1 B & 149/150/151 ms synthetic release boundary. */
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_NONE, false);
    const uint8_t yx_prev[1] = {0x01u};
    const uint8_t yx_next[1] = {0x02u};
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, yx_next, 1u, 1000u) == PN_BT_ACT_NEXT);
    /* 149 ms 未到阈值仍按住（连发去抖）。/ At 149 ms still held. */
    pn_bt_decoder_tick(&dec, 1149u);
    assert(dec.raw_held == true);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, yx_next, 1u, 1149u) == PN_BT_ACT_NONE);
    /* 150 ms 整触发合成 release（elapsed >= 150）。/ Exact 150 ms releases. */
    pn_bt_decoder_tick(&dec, 1149u + 150u);
    assert(dec.raw_held == false);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, yx_next, 1u, 1299u) == PN_BT_ACT_NEXT);
    /* 151 ms 也释放。/ 151 ms also releases. */
    pn_bt_decoder_tick(&dec, 1299u + 151u);
    assert(dec.raw_held == false);
    assert(pn_bt_decode_report(&dec, NULL, &ch_vendor, yx_prev, 1u, 1450u) == PN_BT_ACT_PREVIOUS);

    /* 9. 显式 16 B 学习映射高于内置解码；PN_BT_ACT_DISABLED 阻止回退内置。/ Learned map overrides built-in; DISABLED blocks fallback. */
    pn_bt_peer_map_t map = {0};
    map.count = 2u;
    map.entries[0] = (pn_bt_learn_entry_t){
        .action = PN_BT_ACT_TOOLS, .report_id = 1u, .channel_kind = PN_BT_CH_REPORT_KEYBOARD,
        .frame_len = 8u, .frame = {0, 0, 0x4Eu, 0, 0, 0, 0, 0}
    };
    map.entries[1] = (pn_bt_learn_entry_t){
        .action = PN_BT_ACT_DISABLED, .report_id = 1u, .channel_kind = PN_BT_CH_REPORT_KEYBOARD,
        .frame_len = 8u, .frame = {0, 0, 0x2Cu, 0, 0, 0, 0, 0}
    };
    pn_bt_decoder_reset(&dec, PN_BT_MODEL_NONE, false);
    assert(pn_bt_decode_report(&dec, &map, &ch_kbd, kbd_pgdn, 8u, 100u) == PN_BT_ACT_TOOLS);
    assert(pn_bt_decode_report(&dec, &map, &ch_kbd, kbd_rel,  8u, 120u) == PN_BT_ACT_NONE);
    assert(pn_bt_decode_report(&dec, &map, &ch_kbd, kbd_space, 8u, 140u) == PN_BT_ACT_NONE);
}

static void test_lifecycle_rf_pairing_learning_sleep(void) {
    pn_bt_sm_t sm;
    pn_bt_effects_t eff;
    pn_bt_event_t ev;
    pn_bt_sm_init(&sm);
    uint64_t t = 1000u;

    /* 1. 完整建链至 READY，正文不可见时严格不发射阅读动作。/ Ready link never emits reading actions when body is hidden. */
    pn_bt_addr_t dev = addr_of(0x5Au);
    drive_to_ready(&sm, "Free 2", dev, &t);
    uint8_t f2_next[1] = {0x02u};
    uint8_t f2_zero[1] = {0x00u};
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, f2_next, 1u, t += 20u, &eff) == PN_BT_ACT_NONE);
    assert(eff.count == 0u);
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, f2_zero, 1u, t += 20u, &eff) == PN_BT_ACT_NONE);

    /* 打开阅读正文后正常派发 PN_APP_NEXT，过期 conn_epoch 丢弃。/ Reading body visible emits PN_APP_NEXT; stale conn_epoch dropped. */
    pn_bt_set_reading_body(&sm, true, t += 10u, &eff);
    assert(pn_bt_feed(&sm, sm.conn_epoch - 1u, 0x21u, f2_next, 1u, t += 10u, &eff) == PN_BT_ACT_NONE);
    assert(sm.dropped_stale_events >= 1u);
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, f2_next, 1u, t += 10u, &eff) == PN_BT_ACT_NEXT);
    assert(has_effect(&eff, PN_BT_EFF_READER_ACTION) && eff.items[0].reader_action == PN_APP_NEXT);
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, f2_zero, 1u, t += 10u, &eff) == PN_BT_ACT_NONE);

    /* 2. 16 B 学习向导：400 ms 基线 -> 上一页 2 次验证 -> 下一页（150 ms 无松开合成 release）-> 可选跳过 -> 核对试按隔离 -> 保存。
     * 16 B learning wizard: 400 ms baseline -> prev x2 -> next (150 ms synthetic release) -> skip opt -> review test-press isolation -> save. */
    pn_bt_set_reading_body(&sm, false, t += 10u, &eff);
    pn_bt_set_settings_visible(&sm, true, t += 10u, &eff);
    assert(pn_bt_learn_begin(&sm, t) == PN_OK);
    assert(sm.learn.phase == PN_BT_LEARN_BASELINE);
    uint8_t base_frame[4] = {0xAAu, 0x00u, 0x00u, 0x00u};
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, base_frame, 4u, t + 100u, &eff);
    assert(sm.learn.has_baseline);
    pn_bt_tick(&sm, t + PN_BT_BASELINE_MS, &eff);
    assert(sm.learn.step_index == 1u && sm.learn.phase == PN_BT_LEARN_WAIT_PRESS);

    /* 全零帧与基线帧均被拒绝，不推进学习。/ All-zero and baseline frames are rejected. */
    uint8_t zero4[4] = {0, 0, 0, 0};
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, zero4, 4u, t += 500u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_PRESS);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, base_frame, 4u, t += 20u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_PRESS);

    /* 上一页：第 1 次按 -> 漂移验证失败 -> 再按两次一致通过。/ Prev: first press -> mismatch rejected -> 2 matching presses pass. */
    uint8_t key_prev[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    uint8_t key_drift[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 99};
    uint8_t key_next[6] = {0x55u, 0x66u, 0x77u, 0x88u, 0x99u, 0xAAu};
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 20u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_RELEASE);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, zero4, 4u, t += 20u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_VERIFY);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_drift, 16u, t += 20u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_PRESS); /* 不一致退回重录 / Mismatch resets step */

    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 20u, &eff);
    pn_bt_tick(&sm, t + 149u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_RELEASE); /* 149 ms 未释放 / Still waiting at 149 ms */
    pn_bt_tick(&sm, t + 150u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_VERIFY); /* 150 ms 整合成 release / Exact 150 ms releases */
    t += 160u;
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t, &eff);
    assert(sm.learn.step_index == 2u && sm.learn.draft.count == 1u);

    /* 下一页（无松开包，依赖 150 ms 合成 release）。/ Next key via 150 ms synthetic release. */
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_next, 6u, t += 200u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_RELEASE);
    pn_bt_tick(&sm, t + 150u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_VERIFY);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_next, 6u, t += 160u, &eff);
    assert(sm.learn.step_index == 3u && sm.learn.draft.count == 2u);

    // 重用翻页键不会覆盖已有映射；中途改选需要重新采集。/ A page-key conflict preserves its binding, and changing action restarts the capture.
    assert(pn_bt_learn_select_optional(&sm, PN_BT_ACT_PREV_CHAPTER, t += 20u) == PN_OK);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 20u, &eff);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, zero4, 4u, t += 20u, &eff);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 20u, &eff);
    assert(sm.learn.step_index == 3u && sm.learn.phase == PN_BT_LEARN_WAIT_PRESS && sm.learn.draft.count == 2u);
    assert(sm.learn.draft.entries[0].action == PN_BT_ACT_PREVIOUS);
    (void)pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_drift, 16u, t += 20u, &eff);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_RELEASE);
    assert(pn_bt_learn_select_optional(&sm, PN_BT_ACT_NEXT_CHAPTER, t += 20u) == PN_OK);
    assert(sm.learn.phase == PN_BT_LEARN_WAIT_PRESS && sm.learn.target_action == PN_BT_ACT_NEXT_CHAPTER);

    /* 跳过可选步 -> 进入核对试按区：按已学键只更新 last_test_action，绝不发射 READER_ACTION！ */
    assert(pn_bt_learn_next_or_save(&sm, t += 20u, &eff) == PN_OK);
    assert(sm.learn.phase == PN_BT_LEARN_REVIEW);
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 20u, &eff) == PN_BT_ACT_NONE);
    assert(eff.count == 0u && sm.learn.last_test_action == PN_BT_ACT_PREVIOUS);
    assert(pn_bt_learn_next_or_save(&sm, t += 20u, &eff) == PN_OK);
    assert(sm.learn.phase == PN_BT_LEARN_WRITING && has_effect(&eff, PN_BT_EFF_PERSIST_MAP));
    assert(!sm.map_loaded[sm.active_slot]);
    pn_bt_learn_save_result(&sm, &eff.items[0], PN_BUSY);
    assert(sm.learn.phase == PN_BT_LEARN_REVIEW && sm.learn.draft.count == 2u);
    assert(!sm.map_loaded[sm.active_slot]);
    assert(pn_bt_learn_next_or_save(&sm, t += 20u, &eff) == PN_OK);
    pn_bt_learn_save_result(&sm, &eff.items[0], PN_OK);
    assert(sm.learn.phase == PN_BT_LEARN_SAVE);
    assert(strcmp(sm.learn.notice, "按键配置已保存") == 0);
    assert(strcmp(sm.notice, "自定义按键配置已保存") == 0);
    assert(sm.map_loaded[sm.active_slot] && sm.maps[sm.active_slot].count == 2u);

    /* 回到阅读正文验证刚保存的 16 B 学习帧生效。/ Verify saved 16 B learned frame drives reading body. */
    pn_bt_set_settings_visible(&sm, false, t += 20u, &eff);
    pn_bt_set_reading_body(&sm, true, t += 20u, &eff);
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 200u, &eff) == PN_BT_ACT_PREVIOUS);
    assert(has_effect(&eff, PN_BT_EFF_READER_ACTION) && eff.items[0].reader_action == PN_APP_PREVIOUS);

    /* 恢复默认解码只清除映射，不删绑定。/ Restore default map clears map only, preserves bond. */
    assert(pn_bt_restore_default_map(&sm, sm.active_slot, &eff) == PN_OK);
    assert(has_effect(&eff, PN_BT_EFF_CLEAR_MAP) && !has_effect(&eff, PN_BT_EFF_DELETE_BOND));
    assert(!sm.map_loaded[sm.active_slot] && sm.registry.peers[sm.active_slot].state == PN_BT_PEER_ACTIVE);

    /* 3. 单射频仲裁：WiFi 请求先拆 BLE，绝不出现 live_bt + live_wifi > 1；WiFi 释放后在正文自动恢复。 */
    bool granted = pn_bt_rf_acquire_wifi(&sm, t += 100u, &eff);
    assert(!granted && has_effect(&eff, PN_BT_EFF_STOP_STACK) && sm.state == PN_BT_STOPPING);
    assert_rf_invariant(&sm);
    /* 过旧 radio_epoch 的 STACK_STOPPED 必须被丢弃。/ Stale radio_epoch STACK_STOPPED must be ignored. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_STACK_STOPPED;
    ev.radio_epoch = sm.radio_epoch - 1u;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.state == PN_BT_STOPPING && !sm.live_wifi);
    assert_rf_invariant(&sm);

    ev.radio_epoch = sm.radio_epoch;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.state == PN_BT_SUSPENDED && sm.block_reason == PN_BT_BLOCK_WIFI && sm.live_wifi && !sm.live_bt);
    assert(has_effect(&eff, PN_BT_EFF_WIFI_GRANTED));
    assert_rf_invariant(&sm);

    // Wi-Fi 在另一页释放，进入蓝牙设置后才恢复绑定连接。/ Resume a bond on entering Settings after Wi-Fi released on another page.
    pn_bt_sm_t delayed = sm;
    pn_bt_set_reading_body(&delayed, false, t, &eff);
    pn_bt_set_settings_visible(&delayed, false, t, &eff);
    pn_bt_rf_release_wifi(&delayed, t, &eff);
    assert(delayed.state == PN_BT_OFF && !delayed.live_bt);
    pn_bt_set_settings_visible(&delayed, true, t, &eff);
    assert(delayed.state == PN_BT_STARTING && has_effect(&eff, PN_BT_EFF_START_STACK));

    pn_bt_rf_release_wifi(&sm, t += 100u, &eff);
    assert(!sm.live_wifi && sm.live_bt && sm.state == PN_BT_STARTING && has_effect(&eff, PN_BT_EFF_START_STACK));
    assert_rf_invariant(&sm);

    /* 4. 有限退避回连 1 s / 4 s / 12 s（3 次后停止无限重试）。/ Finite reconnect backoff 1/4/12 s, stops after 3 attempts. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_STACK_STARTED;
    ev.radio_epoch = sm.radio_epoch;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.state == PN_BT_CONNECTING && has_effect(&eff, PN_BT_EFF_CONNECT));

    const uint64_t expected_backoffs[3] = {1000u, 4000u, 12000u};
    // 绑定连接一直没有加密事件也必须断开并进入有限退避。/ Missing encryption completion must disconnect and enter bounded backoff.
    delayed = sm;
    pn_bt_event_t up = {.kind=PN_BT_EV_LINK_UP,.radio_epoch=sm.radio_epoch,.conn_epoch=sm.conn_epoch};
    pn_bt_sm_step(&delayed, &up, t, &eff);
    pn_bt_tick(&delayed, t + PN_BT_PAIR_TIMEOUT_MS, &eff);
    assert(delayed.state == PN_BT_IDLE && delayed.reconnect_scheduled && has_effect(&eff, PN_BT_EFF_DISCONNECT));
    for (unsigned attempt = 0; attempt < 3u; attempt++) {
        memset(&ev, 0, sizeof(ev));
        ev.kind = PN_BT_EV_LINK_DOWN;
        ev.radio_epoch = sm.radio_epoch;
        ev.conn_epoch = sm.conn_epoch;
        pn_bt_sm_step(&sm, &ev, t, &eff);
        assert(sm.state == PN_BT_IDLE && sm.reconnect_scheduled);
        pn_bt_tick(&sm, t + expected_backoffs[attempt] - 1u, &eff);
        assert(eff.count == 0u && sm.state == PN_BT_IDLE);
        t += expected_backoffs[attempt];
        pn_bt_tick(&sm, t, &eff);
        assert(has_effect(&eff, PN_BT_EFF_CONNECT) && sm.state == PN_BT_CONNECTING);
    }
    /* 第 4 次断连不再自动重连。/ 4th failure stops scheduling reconnects. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_LINK_DOWN;
    ev.radio_epoch = sm.radio_epoch;
    ev.conn_epoch = sm.conn_epoch;
    pn_bt_sm_step(&sm, &ev, t += 100u, &eff);
    assert(sm.state == PN_BT_IDLE && !sm.reconnect_scheduled);

    /* 5. 配对边界：DISPLAY 保留前导零 + 30 s 超时；V1 拒绝 INPUT/NUMCMP。/ DISPLAY leading zeros + 30s timeout; INPUT/NUMCMP rejected. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_CONNECT_SCAN;
    ev.addr = addr_of(0x77u);
    snprintf(ev.name, sizeof(ev.name), "DisplayTurner");
    ev.has_hid = true;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_LINK_UP;
    ev.radio_epoch = sm.radio_epoch;
    ev.conn_epoch = sm.conn_epoch;
    ev.addr = addr_of(0x77u);
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_PAIR_REQUEST;
    ev.radio_epoch = sm.radio_epoch;
    ev.conn_epoch = sm.conn_epoch;
    ev.addr = addr_of(0x77u);
    ev.pair_kind = PN_BT_PAIR_DISPLAY;
    ev.passkey = 42u;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.pair_kind == PN_BT_PAIR_DISPLAY && strcmp(sm.pair_passkey, "000042") == 0);
    pn_bt_tick(&sm, t + PN_BT_PAIR_TIMEOUT_MS, &eff);
    assert(sm.pair_kind == PN_BT_PAIR_NONE && has_effect(&eff, PN_BT_EFF_PAIR_REJECT) && has_effect(&eff, PN_BT_EFF_DISCONNECT));

    /* V1 不支持的 INPUT/NUMCMP 直接拒绝。/ Unsupported INPUT/NUMCMP rejected immediately. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_CONNECT_SCAN;
    ev.addr = addr_of(0x88u);
    snprintf(ev.name, sizeof(ev.name), "NumCmpDev");
    ev.has_hid = true;
    pn_bt_sm_step(&sm, &ev, t += 31000u, &eff);
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_LINK_UP;
    ev.radio_epoch = sm.radio_epoch;
    ev.conn_epoch = sm.conn_epoch;
    ev.addr = addr_of(0x88u);
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_PAIR_REQUEST;
    ev.radio_epoch = sm.radio_epoch;
    ev.conn_epoch = sm.conn_epoch;
    ev.pair_unsupported = true;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(has_effect(&eff, PN_BT_EFF_PAIR_REJECT) && has_effect(&eff, PN_BT_EFF_DISCONNECT));

    /* 6. 锁屏拆栈与唤醒恢复策略：睡眠前必拆栈、取消配对/按键配置草稿、阻断空口输入；锁屏期间不启栈不唤醒；唤醒在书架不重连；回到阅读正文才触发有限重连。 */
    uint32_t pre_lock_epoch = sm.conn_epoch;
    bool sleep_now = pn_bt_prepare_sleep(&sm, t += 100u, &eff);
    assert(!sleep_now && has_effect(&eff, PN_BT_EFF_STOP_STACK) && sm.state == PN_BT_STOPPING);
    assert(sm.sleep_requested && sm.block_reason == PN_BT_BLOCK_SLEEP);
    assert(sm.pair_kind == PN_BT_PAIR_NONE && sm.learn.phase == PN_BT_LEARN_OFF);
    assert(sm.conn_epoch != pre_lock_epoch);
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_STACK_STOPPED;
    ev.radio_epoch = sm.radio_epoch;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.state == PN_BT_SUSPENDED && sm.block_reason == PN_BT_BLOCK_SLEEP && has_effect(&eff, PN_BT_EFF_SLEEP_READY));
    assert(!sm.live_bt);
    /* 锁屏期间：任何 GATT 通知均被拒收，且正文可见或定时推进绝不重开蓝牙协议栈。/ While locked, GATT frames are dropped and body/tick never restart BLE. */
    uint32_t unready_before = sm.dropped_unready_frames;
    assert(pn_bt_feed(&sm, sm.conn_epoch, 0x21u, key_prev, 16u, t += 10u, &eff) == PN_BT_ACT_NONE);
    assert(eff.count == 0u && sm.dropped_unready_frames == unready_before + 1u);
    pn_bt_set_reading_body(&sm, true, t += 10u, &eff);
    assert(!sm.live_bt && count_effect(&eff, PN_BT_EFF_START_STACK) == 0u);
    pn_bt_tick(&sm, t += 5000u, &eff);
    assert(!sm.live_bt && sm.state == PN_BT_SUSPENDED && sm.block_reason == PN_BT_BLOCK_SLEEP && count_effect(&eff, PN_BT_EFF_START_STACK) == 0u);

    /* 唤醒到非阅读正文（书架）不自动启动栈。/ Wake to shelf does NOT auto-start BLE. */
    pn_bt_resume_from_sleep(&sm, false, t += 100u, &eff);
    assert(!sm.live_bt && count_effect(&eff, PN_BT_EFF_START_STACK) == 0u);
    /* 进入阅读正文才恢复重连。/ Entering reading body resumes BLE. */
    pn_bt_set_reading_body(&sm, true, t += 100u, &eff);
    assert(sm.live_bt && has_effect(&eff, PN_BT_EFF_START_STACK));

    /* 7. 忘记事务：启动中先落盘 FORGET_PENDING + CLEAR_MAP，STACK_STARTED 后自动补发 DELETE_BOND，收 BOND_DELETED 后槽变 EMPTY 且 slot_gen 递增。 */
    uint8_t slot0 = 0u;
    uint32_t gen_before = sm.registry.peers[slot0].slot_gen;
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_USER_FORGET_PEER;
    ev.peer_slot = slot0;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.registry.peers[slot0].state == PN_BT_PEER_FORGET_PENDING);
    assert(has_effect(&eff, PN_BT_EFF_PERSIST_PEERS) && has_effect(&eff, PN_BT_EFF_CLEAR_MAP));
    assert(!has_effect(&eff, PN_BT_EFF_DELETE_BOND));
    /* STACK_STARTED 恢复队列，自动下发 DELETE_BOND。/ STACK_STARTED drains pending forgets and emits DELETE_BOND. */
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_STACK_STARTED;
    ev.radio_epoch = sm.radio_epoch;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(has_effect(&eff, PN_BT_EFF_DELETE_BOND));
    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_BOND_DELETED;
    ev.radio_epoch = sm.radio_epoch;
    ev.addr = dev;
    pn_bt_sm_step(&sm, &ev, t += 10u, &eff);
    assert(sm.registry.peers[slot0].state == PN_BT_PEER_EMPTY);
    assert(sm.registry.peers[slot0].slot_gen == gen_before + 1u);
    assert(has_effect(&eff, PN_BT_EFF_PERSIST_PEERS));
}

static void test_connection_phase_deadlines(void) {
    const pn_bt_state_t stops[] = {PN_BT_CONNECTING,PN_BT_SECURING,PN_BT_DISCOVERING,PN_BT_SUBSCRIBING};
    for (unsigned step=0; step<sizeof stops/sizeof *stops; step++) {
        pn_bt_sm_t sm;
        pn_bt_sm_init(&sm);
        pn_bt_addr_t addr=addr_of(6);
        uint64_t t=1000u;
        drive_to_ready(&sm,"Free 2",addr,&t);
        pn_bt_effects_t effects;
        pn_bt_set_reading_body(&sm,true,++t,&effects);
        uint8_t slot=sm.active_slot;
        pn_bt_event_t ev={.kind=PN_BT_EV_LINK_DOWN,.radio_epoch=sm.radio_epoch,.conn_epoch=sm.conn_epoch};
        pn_bt_sm_step(&sm,&ev,++t,&effects);
        pn_bt_set_reading_body(&sm,true,++t,&effects);
        assert(sm.state==PN_BT_IDLE && sm.reconnect_scheduled && !has_effect(&effects,PN_BT_EFF_CONNECT));
        pn_bt_tick(&sm,t=sm.reconnect_at_ms,&effects);
        assert(sm.state==PN_BT_CONNECTING && sm.active_slot==slot && sm.reconnect_attempts==1);
        ev.conn_epoch=sm.conn_epoch;
        if(step>=1){
            ev.kind=PN_BT_EV_LINK_UP;
            pn_bt_sm_step(&sm,&ev,++t,&effects);
        }
        if(step>=2){
            ev.kind=PN_BT_EV_ENCRYPTED;
            ev.addr=addr;
            pn_bt_sm_step(&sm,&ev,++t,&effects);
        }
        if(step>=3){
            ev.kind=PN_BT_EV_HID_DISCOVERED;
            ev.has_hid=true;
            ev.channel_count=1;
            ev.channels[0]=(pn_bt_channel_t){.handle=5,.report_type=PN_BT_REPORT_TYPE_INPUT};
            pn_bt_sm_step(&sm,&ev,++t,&effects);
        }
        assert(sm.state==stops[step] && sm.connection_deadline_ms>t);
        uint64_t deadline=sm.connection_deadline_ms;
        pn_bt_tick(&sm,deadline-1,&effects);
        assert(sm.state==stops[step] && !effects.count);
        pn_bt_tick(&sm,deadline,&effects);
        assert(sm.state==PN_BT_IDLE && sm.reconnect_scheduled && has_effect(&effects,PN_BT_EFF_DISCONNECT));
        ev.kind=PN_BT_EV_SUBSCRIBED;
        pn_bt_sm_step(&sm,&ev,deadline+1,&effects);
        assert(sm.state==PN_BT_IDLE && !pn_bt_input_gate_open(&sm));
        pn_bt_tick(&sm,sm.reconnect_at_ms,&effects);
        assert(sm.state==PN_BT_CONNECTING && sm.active_slot==slot && sm.reconnect_attempts==2);
    }
}

int main(void) {
    test_decoder_matrix();
    test_lifecycle_rf_pairing_learning_sleep();
    test_connection_phase_deadlines();
    puts("ble_turner: 5 models, HID kbd/consumer, Yuexingtong, 16B learning/DISABLED, 150ms release, RF arbiter, epochs, pairing, backoff, sleep & forget passed");
    return 0;
}
