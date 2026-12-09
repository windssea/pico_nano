/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）核心状态机：单射频仲裁、代次隔离、Just Works/DISPLAY 配对、有限回连与 16 B 学习向导。
 * English: Pragmatic V1 BLE page-turner state machine: single-RF arbitration, epoch isolation, Just Works/DISPLAY pairing, finite reconnect and 16 B learning wizard.
 */
#include "pn_ble_turner.h"
#include <stdio.h>
#include <string.h>

static const uint32_t RECONNECT_BACKOFF_MS[PN_BT_RECONNECT_MAX] = {1000u, 4000u, 12000u};
enum { CONNECT_TIMEOUT_MS = 12000u, DISCOVERY_TIMEOUT_MS = 12000u, SUBSCRIBE_TIMEOUT_MS = 8000u };

static void effects_clear(pn_bt_effects_t *effects) {
    if (effects) {
        effects->count = 0u;
    }
}

static void emit_effect(pn_bt_effects_t *effects, const pn_bt_effect_t *eff) {
    if (!effects || !eff || effects->count >= PN_BT_EFFECTS_MAX) {
        return;
    }
    effects->items[effects->count++] = *eff;
}

static void emit_simple(pn_bt_sm_t *sm, pn_bt_effects_t *effects, pn_bt_effect_kind_t kind) {
    pn_bt_effect_t e;
    memset(&e, 0, sizeof(e));
    e.kind = kind;
    e.radio_epoch = sm->radio_epoch;
    e.conn_epoch = sm->conn_epoch;
    e.view_epoch = sm->view_epoch;
    e.peer_slot = sm->active_slot;
    emit_effect(effects, &e);
}

static void set_notice(pn_bt_sm_t *sm, const char *msg) {
    snprintf(sm->notice, sizeof(sm->notice), "%s", msg ? msg : "");
}

static bool is_all_zero_buf(const uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (b[i] != 0u) {
            return false;
        }
    }
    return true;
}

static int find_peer_by_addr(const pn_bt_sm_t *sm, const pn_bt_addr_t *addr) {
    if (!pn_bt_addr_valid(addr)) {
        return -1;
    }
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (sm->registry.peers[i].state != PN_BT_PEER_EMPTY &&
            pn_bt_addr_eq(&sm->registry.peers[i].addr, addr)) {
            return (int)i;
        }
    }
    return -1;
}

static int find_empty_peer_slot(const pn_bt_sm_t *sm) {
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (sm->registry.peers[i].state == PN_BT_PEER_EMPTY) {
            return (int)i;
        }
    }
    return -1;
}

static int find_first_active_peer(const pn_bt_sm_t *sm) {
    if (sm->registry.recent_slot < PN_BT_MAX_PEERS &&
        sm->registry.peers[sm->registry.recent_slot].state == PN_BT_PEER_ACTIVE) {
        return (int)sm->registry.recent_slot;
    }
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (sm->registry.peers[i].state == PN_BT_PEER_ACTIVE) {
            return (int)i;
        }
    }
    return -1;
}

static void clear_pairing(pn_bt_sm_t *sm) {
    sm->pair_kind = PN_BT_PAIR_NONE;
    memset(&sm->pair_addr, 0, sizeof(sm->pair_addr));
    sm->pair_name[0] = 0;
    sm->pair_passkey[0] = 0;
    sm->pair_deadline_ms = 0u;
}

static void clear_link_state(pn_bt_sm_t *sm) {
    sm->connection_deadline_ms = 0;
    sm->conn_epoch++;
    sm->link_up = false;
    sm->encrypted = false;
    sm->authorized_peer = false;
    sm->hid_verified = false;
    sm->input_subscribed = false;
    sm->channel_count = 0u;
    memset(sm->channels, 0, sizeof(sm->channels));
    pn_bt_decoder_reset(&sm->decoder, PN_BT_MODEL_NONE, false);
    clear_pairing(sm);
    if (sm->learn.phase != PN_BT_LEARN_OFF) {
        pn_bt_learn_cancel(sm);
    }
}

static void clear_reconnect(pn_bt_sm_t *sm) {
    sm->reconnect_scheduled = false;
    sm->reconnect_attempts = 0u;
    sm->reconnect_at_ms = 0u;
}

static void request_stack_start(pn_bt_sm_t *sm, pn_bt_effects_t *effects) {
    /* 严守单射频红线：WiFi 活动或请求中、睡眠中、低电/低内存时禁止启栈。
     * Enforce single-RF invariant: never start BLE while WiFi/sleep/low-bat/low-mem blocks it. */
    if (sm->live_wifi || sm->wifi_requested || sm->sleep_requested ||
        sm->block_reason == PN_BT_BLOCK_WIFI || sm->block_reason == PN_BT_BLOCK_SLEEP ||
        sm->block_reason == PN_BT_BLOCK_LOW_BATTERY || sm->block_reason == PN_BT_BLOCK_LOW_MEMORY) {
        return;
    }
    if (sm->live_bt || sm->state == PN_BT_STARTING || sm->state == PN_BT_STOPPING) {
        return;
    }
    sm->radio_epoch++;
    sm->live_bt = true;
    sm->state = PN_BT_STARTING;
    emit_simple(sm, effects, PN_BT_EFF_START_STACK);
}

static void request_stack_stop(pn_bt_sm_t *sm, pn_bt_effects_t *effects) {
    sm->pending_scan_after_start = false;
    sm->pending_connect_slot = 0xFFu;
    sm->pending_connect_from_scan = false;
    sm->scan_deadline_ms = 0u;
    clear_reconnect(sm);
    if (sm->pair_kind != PN_BT_PAIR_NONE) {
        emit_simple(sm, effects, PN_BT_EFF_PAIR_REJECT);
    }
    if (sm->state == PN_BT_SCANNING) {
        emit_simple(sm, effects, PN_BT_EFF_STOP_SCAN);
    }
    if (sm->link_up || sm->state == PN_BT_CONNECTING || sm->state == PN_BT_SECURING ||
        sm->state == PN_BT_DISCOVERING || sm->state == PN_BT_SUBSCRIBING || sm->state == PN_BT_READY) {
        emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
    }
    clear_link_state(sm);
    if (!sm->live_bt) {
        sm->state = sm->block_reason != PN_BT_BLOCK_NONE ? PN_BT_SUSPENDED : PN_BT_OFF;
        return;
    }
    if (sm->state != PN_BT_STOPPING) {
        sm->state = PN_BT_STOPPING;
        emit_simple(sm, effects, PN_BT_EFF_STOP_STACK);
    }
}

static void initiate_connect_slot(pn_bt_sm_t *sm, uint8_t slot, uint64_t now_ms, pn_bt_effects_t *effects) {
    if (slot >= PN_BT_MAX_PEERS || sm->registry.peers[slot].state == PN_BT_PEER_EMPTY ||
        sm->registry.peers[slot].state == PN_BT_PEER_FORGET_PENDING) {
        return;
    }
    if (!sm->live_bt || sm->state == PN_BT_STARTING || sm->state == PN_BT_STOPPING) {
        sm->pending_connect_slot = slot;
        sm->pending_connect_from_scan = false;
        sm->pending_connect_addr = sm->registry.peers[slot].addr;
        request_stack_start(sm, effects);
        return;
    }
    if (sm->state == PN_BT_SCANNING) {
        sm->scan_deadline_ms = 0u;
        emit_simple(sm, effects, PN_BT_EFF_STOP_SCAN);
    }
    if (sm->link_up || sm->state == PN_BT_READY || sm->state == PN_BT_CONNECTING ||
        sm->state == PN_BT_SECURING || sm->state == PN_BT_DISCOVERING || sm->state == PN_BT_SUBSCRIBING) {
        emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
        clear_link_state(sm);
    }
    sm->active_slot = slot;
    sm->conn_epoch++;
    sm->state = PN_BT_CONNECTING;
    sm->connection_deadline_ms = now_ms + CONNECT_TIMEOUT_MS;
    pn_bt_effect_t e;
    memset(&e, 0, sizeof(e));
    e.kind = PN_BT_EFF_CONNECT;
    e.radio_epoch = sm->radio_epoch;
    e.conn_epoch = sm->conn_epoch;
    e.peer_slot = slot;
    e.addr = sm->registry.peers[slot].addr;
    emit_effect(effects, &e);
}

static void schedule_next_reconnect(pn_bt_sm_t *sm, uint64_t now_ms) {
    if (!sm->registry.wanted || sm->block_reason != PN_BT_BLOCK_NONE || sm->low_battery) {
        clear_reconnect(sm);
        return;
    }
    if (sm->active_slot >= PN_BT_MAX_PEERS ||
        sm->registry.peers[sm->active_slot].state != PN_BT_PEER_ACTIVE) {
        clear_reconnect(sm);
        return;
    }
    if (sm->reconnect_attempts >= PN_BT_RECONNECT_MAX) {
        sm->reconnect_scheduled = false;
        set_notice(sm, "未连上翻页器，请按一下翻页器再点连接");
        return;
    }
    uint32_t delay = RECONNECT_BACKOFF_MS[sm->reconnect_attempts];
    sm->reconnect_scheduled = true;
    sm->reconnect_at_ms = now_ms + delay;
}

static void refresh_scan_paired_flags(pn_bt_sm_t *sm) {
    for (size_t i = 0; i < sm->scan_count; i++) {
        int slot = find_peer_by_addr(sm, &sm->scan[i].addr);
        sm->scan[i].paired = (slot >= 0 && sm->registry.peers[slot].state == PN_BT_PEER_ACTIVE);
    }
}

static void merge_scan_report(pn_bt_sm_t *sm, const pn_bt_event_t *ev) {
    if (!pn_bt_addr_valid(&ev->addr)) {
        return;
    }
    int existing = -1;
    for (size_t i = 0; i < sm->scan_count; i++) {
        if (pn_bt_addr_eq(&sm->scan[i].addr, &ev->addr)) {
            existing = (int)i;
            break;
        }
    }
    int paired_slot = find_peer_by_addr(sm, &ev->addr);
    bool is_paired = paired_slot >= 0 && sm->registry.peers[paired_slot].state == PN_BT_PEER_ACTIVE;
    if (existing >= 0) {
        pn_bt_scan_item_t *it = &sm->scan[existing];
        it->rssi = ev->rssi;
        it->has_hid = it->has_hid || ev->has_hid;
        it->connectable = it->connectable || ev->connectable;
        it->paired = is_paired;
        if (ev->name[0] != '\0') {
            snprintf(it->name, sizeof(it->name), "%s", ev->name);
            it->model = pn_bt_detect_model(it->name);
        }
        return;
    }
    size_t idx = sm->scan_count;
    if (idx >= PN_BT_MAX_SCAN) {
        /* 满表时仅为 HID/已配对设备替换普通非 HID 项。/ When full, evict a non-HID entry only for HID/paired devices. */
        if (!ev->has_hid && !is_paired) {
            return;
        }
        int victim = -1;
        for (size_t i = 0; i < PN_BT_MAX_SCAN; i++) {
            if (!sm->scan[i].has_hid && !sm->scan[i].paired) {
                victim = (int)i;
                break;
            }
        }
        if (victim < 0) {
            return;
        }
        idx = (size_t)victim;
    } else {
        sm->scan_count++;
    }
    pn_bt_scan_item_t *it = &sm->scan[idx];
    memset(it, 0, sizeof(*it));
    it->addr = ev->addr;
    it->rssi = ev->rssi;
    it->has_hid = ev->has_hid;
    it->connectable = ev->connectable;
    it->paired = is_paired;
    snprintf(it->name, sizeof(it->name), "%s", ev->name);
    it->model = pn_bt_detect_model(it->name);
}

static void maybe_finalize_ready(pn_bt_sm_t *sm, pn_bt_effects_t *effects) {
    if (!sm->link_up || !sm->encrypted || !sm->hid_verified || !sm->input_subscribed) {
        return;
    }
    if (sm->active_slot >= PN_BT_MAX_PEERS) {
        return;
    }
    pn_bt_peer_t *peer = &sm->registry.peers[sm->active_slot];
    if (peer->state == PN_BT_PEER_FORGET_PENDING || peer->state == PN_BT_PEER_EMPTY) {
        return;
    }
    bool registry_changed = false;
    if (peer->state == PN_BT_PEER_PENDING) {
        peer->state = PN_BT_PEER_ACTIVE;
        registry_changed = true;
    }
    peer->flags |= PN_BT_PEER_FLAG_HID;
    if (sm->registry.recent_slot != sm->active_slot) {
        sm->registry.recent_slot = sm->active_slot;
        registry_changed = true;
    }
    sm->authorized_peer = (peer->state == PN_BT_PEER_ACTIVE);
    sm->state = PN_BT_READY;
    sm->connection_deadline_ms = 0;
    clear_reconnect(sm);
    pn_bt_decoder_reset(&sm->decoder, peer->model, (peer->flags & PN_BT_PEER_FLAG_STANDBY) != 0u);
    refresh_scan_paired_flags(sm);
    snprintf(sm->notice, sizeof(sm->notice), "已连接 · %s", peer->name[0] ? peer->name : "蓝牙翻页器");
    if (registry_changed) {
        emit_simple(sm, effects, PN_BT_EFF_PERSIST_PEERS);
    }
}

static void maybe_resume_pending_forgets(pn_bt_sm_t *sm, pn_bt_effects_t *effects) {
    if (!sm->live_bt || sm->state == PN_BT_STARTING || sm->state == PN_BT_STOPPING) {
        return;
    }
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (sm->registry.peers[i].state == PN_BT_PEER_FORGET_PENDING) {
            pn_bt_effect_t e;
            memset(&e, 0, sizeof(e));
            e.kind = PN_BT_EFF_DELETE_BOND;
            e.radio_epoch = sm->radio_epoch;
            e.peer_slot = (uint8_t)i;
            e.addr = sm->registry.peers[i].addr;
            emit_effect(effects, &e);
        }
    }
}

void pn_bt_sm_init(pn_bt_sm_t *sm) {
    if (!sm) {
        return;
    }
    memset(sm, 0, sizeof(*sm));
    sm->registry.recent_slot = 0xFFu;
    sm->active_slot = 0xFFu;
    sm->pending_connect_slot = 0xFFu;
    sm->learn.peer_slot = 0xFFu;
    sm->state = PN_BT_OFF;
    sm->block_reason = PN_BT_BLOCK_NONE;
}

void pn_bt_sm_load_registry(pn_bt_sm_t *sm, const pn_bt_registry_t *reg) {
    if (!sm || !reg) {
        return;
    }
    sm->registry = *reg;
    if (sm->registry.recent_slot >= PN_BT_MAX_PEERS ||
        sm->registry.peers[sm->registry.recent_slot].state != PN_BT_PEER_ACTIVE) {
        int active = find_first_active_peer(sm);
        sm->registry.recent_slot = active >= 0 ? (uint8_t)active : 0xFFu;
    }
    /* 启动载入不自动打开射频，亦不将任何未验证槽标记为已连接。/ Startup load never opens RF or marks slots ready. */
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (sm->map_loaded[i]) {
            const pn_bt_peer_t *p = &sm->registry.peers[i];
            if (p->state != PN_BT_PEER_ACTIVE || !pn_bt_addr_eq(&p->addr, &sm->maps[i].addr) ||
                p->slot_gen != sm->maps[i].slot_gen) {
                sm->map_loaded[i] = false;
                memset(&sm->maps[i], 0, sizeof(sm->maps[i]));
            }
        }
    }
}

bool pn_bt_sm_apply_map(pn_bt_sm_t *sm, uint8_t slot, const pn_bt_peer_map_t *map) {
    if (!sm || slot >= PN_BT_MAX_PEERS || !map) {
        return false;
    }
    const pn_bt_peer_t *p = &sm->registry.peers[slot];
    if (p->state != PN_BT_PEER_ACTIVE || !pn_bt_addr_eq(&p->addr, &map->addr) ||
        p->slot_gen != map->slot_gen || map->count > PN_BT_LEARN_SLOTS) {
        sm->map_loaded[slot] = false;
        memset(&sm->maps[slot], 0, sizeof(sm->maps[slot]));
        return false;
    }
    for (uint8_t i = 0; i < map->count; i++) {
        if (map->entries[i].frame_len == 0u || map->entries[i].frame_len > PN_BT_FRAME_MAX) {
            return false;
        }
    }
    sm->maps[slot] = *map;
    sm->map_loaded[slot] = (map->count > 0u);
    return true;
}

bool pn_bt_input_gate_open(const pn_bt_sm_t *sm) {
    if (!sm || sm->state != PN_BT_READY || sm->active_slot >= PN_BT_MAX_PEERS) {
        return false;
    }
    if (sm->registry.peers[sm->active_slot].state != PN_BT_PEER_ACTIVE) {
        return false;
    }
    return sm->link_up && sm->encrypted && sm->authorized_peer && sm->hid_verified && sm->input_subscribed;
}

static void learn_enter_step(pn_bt_sm_t *sm, uint8_t step, uint64_t now_ms) {
    pn_bt_learn_state_t *l = &sm->learn;
    l->step_index = step;
    l->step_started_ms = now_ms;
    l->has_first_press = false;
    l->timed_out = false;
    memset(&l->candidate, 0, sizeof(l->candidate));
    if (step == 0u) {
        l->phase = PN_BT_LEARN_BASELINE;
        l->target_action = PN_BT_ACT_NONE;
        snprintf(l->notice, sizeof(l->notice), "请松开所有按键，正在采集静默基线…");
    } else if (step == 1u) {
        l->phase = PN_BT_LEARN_WAIT_PRESS;
        l->target_action = PN_BT_ACT_PREVIOUS;
        snprintf(l->notice, sizeof(l->notice), "请按「上一页」按键，松开后再按一次确认");
    } else if (step == 2u) {
        l->phase = PN_BT_LEARN_WAIT_PRESS;
        l->target_action = PN_BT_ACT_NEXT;
        snprintf(l->notice, sizeof(l->notice), "请按「下一页」按键，松开后再按一次确认");
    } else if (step == 3u || step == 4u) {
        l->phase = PN_BT_LEARN_WAIT_PRESS;
        if (l->optional_choice != PN_BT_ACT_TOOLS && l->optional_choice != PN_BT_ACT_REFRESH &&
            l->optional_choice != PN_BT_ACT_BOOKMARK && l->optional_choice != PN_BT_ACT_LOCK) {
            l->optional_choice = step == 3u ? PN_BT_ACT_TOOLS : PN_BT_ACT_REFRESH;
        }
        l->target_action = l->optional_choice;
        snprintf(l->notice, sizeof(l->notice), "可选：按下要绑定的扩展键，或点「跳过」");
    } else {
        l->phase = PN_BT_LEARN_REVIEW;
        l->target_action = PN_BT_ACT_NONE;
        l->last_test_action = PN_BT_ACT_NONE;
        snprintf(l->notice, sizeof(l->notice), "可试按核对映射（不翻页不锁屏），确认后点「保存」");
    }
}

static bool learn_draft_has_action(const pn_bt_peer_map_t *draft, pn_bt_action_t act) {
    for (uint8_t i = 0; i < draft->count && i < PN_BT_LEARN_SLOTS; i++) {
        if (draft->entries[i].action == act) {
            return true;
        }
    }
    return false;
}

static void learn_draft_store_entry(pn_bt_peer_map_t *draft, const pn_bt_learn_entry_t *entry) {
    /* 若已有相同帧或相同动作则原地覆盖，避免重复冲突。/ Replace matching frame or action in place. */
    for (uint8_t i = 0; i < draft->count && i < PN_BT_LEARN_SLOTS; i++) {
        bool same_frame = (draft->entries[i].frame_len == entry->frame_len &&
                           draft->entries[i].report_id == entry->report_id &&
                           memcmp(draft->entries[i].frame, entry->frame, entry->frame_len) == 0);
        if (draft->entries[i].action == entry->action || same_frame) {
            draft->entries[i] = *entry;
            return;
        }
    }
    if (draft->count < PN_BT_LEARN_SLOTS) {
        draft->entries[draft->count++] = *entry;
    }
}

pn_status_t pn_bt_learn_begin(pn_bt_sm_t *sm, uint64_t now_ms) {
    if (!sm) {
        return PN_INVALID;
    }
    if (!pn_bt_input_gate_open(sm)) {
        return PN_BUSY;
    }
    pn_bt_learn_state_t *l = &sm->learn;
    memset(l, 0, sizeof(*l));
    l->conn_epoch = sm->conn_epoch;
    l->peer_slot = sm->active_slot;
    l->draft.addr = sm->registry.peers[sm->active_slot].addr;
    l->draft.slot_gen = sm->registry.peers[sm->active_slot].slot_gen;
    l->optional_choice = PN_BT_ACT_TOOLS;
    pn_bt_decoder_reset(&sm->decoder, sm->decoder.model, sm->decoder.allow_standby);
    learn_enter_step(sm, 0u, now_ms);
    return PN_OK;
}

pn_status_t pn_bt_learn_retry(pn_bt_sm_t *sm, uint64_t now_ms) {
    if (!sm || sm->learn.phase == PN_BT_LEARN_OFF) {
        return PN_INVALID;
    }
    uint8_t step = sm->learn.step_index;
    if (step >= 5u) {
        step = 1u;
        sm->learn.draft.count = 0u;
    }
    learn_enter_step(sm, step, now_ms);
    return PN_OK;
}

pn_status_t pn_bt_learn_select_optional(pn_bt_sm_t *sm, pn_bt_action_t action) {
    if (!sm || sm->learn.phase == PN_BT_LEARN_OFF) {
        return PN_INVALID;
    }
    if (action != PN_BT_ACT_TOOLS && action != PN_BT_ACT_REFRESH &&
        action != PN_BT_ACT_BOOKMARK && action != PN_BT_ACT_LOCK) {
        return PN_INVALID;
    }
    sm->learn.optional_choice = action;
    if (sm->learn.step_index == 3u || sm->learn.step_index == 4u) {
        sm->learn.target_action = action;
    }
    return PN_OK;
}

pn_status_t pn_bt_learn_next_or_save(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm || sm->learn.phase == PN_BT_LEARN_OFF) {
        return PN_INVALID;
    }
    pn_bt_learn_state_t *l = &sm->learn;
    if (!pn_bt_input_gate_open(sm) || l->conn_epoch != sm->conn_epoch || l->peer_slot != sm->active_slot) {
        pn_bt_learn_cancel(sm);
        return PN_STALE_JOB;
    }
    if (l->phase == PN_BT_LEARN_BASELINE) {
        learn_enter_step(sm, 1u, now_ms);
        return PN_OK;
    }
    if (l->step_index == 1u) {
        if (!learn_draft_has_action(&l->draft, PN_BT_ACT_PREVIOUS)) {
            snprintf(l->notice, sizeof(l->notice), "请先完成「上一页」两次按键确认");
            return PN_BUSY;
        }
        learn_enter_step(sm, 2u, now_ms);
        return PN_OK;
    }
    if (l->step_index == 2u) {
        if (!learn_draft_has_action(&l->draft, PN_BT_ACT_NEXT)) {
            snprintf(l->notice, sizeof(l->notice), "请先完成「下一页」两次按键确认");
            return PN_BUSY;
        }
        learn_enter_step(sm, 3u, now_ms);
        return PN_OK;
    }
    if (l->step_index == 3u) {
        /* 跳过可选 1 直接进核对；若已录可选 1 则可进可选 2。/ Skip optional 1 to review, or proceed to optional 2 if bound. */
        if (l->draft.count >= 3u) {
            l->optional_choice = l->optional_choice == PN_BT_ACT_TOOLS ? PN_BT_ACT_REFRESH : PN_BT_ACT_BOOKMARK;
            learn_enter_step(sm, 4u, now_ms);
        } else {
            learn_enter_step(sm, 5u, now_ms);
        }
        return PN_OK;
    }
    if (l->step_index == 4u) {
        learn_enter_step(sm, 5u, now_ms);
        return PN_OK;
    }
    if (l->phase == PN_BT_LEARN_REVIEW) {
        if (!learn_draft_has_action(&l->draft, PN_BT_ACT_PREVIOUS) ||
            !learn_draft_has_action(&l->draft, PN_BT_ACT_NEXT)) {
            snprintf(l->notice, sizeof(l->notice), "上一页与下一页为必选项");
            return PN_INVALID;
        }
        uint8_t slot = l->peer_slot;
        l->phase = PN_BT_LEARN_WRITING;
        pn_bt_effect_t e;
        memset(&e, 0, sizeof(e));
        e.kind = PN_BT_EFF_PERSIST_MAP;
        e.radio_epoch = sm->radio_epoch;
        e.conn_epoch = sm->conn_epoch;
        e.peer_slot = slot;
        e.addr = sm->registry.peers[slot].addr;
        emit_effect(effects, &e);
        return PN_OK;
    }
    return PN_OK;
}

void pn_bt_learn_save_result(pn_bt_sm_t *sm, const pn_bt_effect_t *request, pn_status_t status) {
    if (!sm || !request || request->kind != PN_BT_EFF_PERSIST_MAP ||
        request->peer_slot >= PN_BT_MAX_PEERS ||
        request->radio_epoch != sm->radio_epoch || request->conn_epoch != sm->conn_epoch ||
        sm->learn.phase != PN_BT_LEARN_WRITING || sm->learn.peer_slot != request->peer_slot) return;
    pn_bt_learn_state_t *learn = &sm->learn;
    if (status != PN_OK) {
        learn->phase = PN_BT_LEARN_REVIEW;
        snprintf(learn->notice, sizeof(learn->notice), "保存失败，已保留草稿，请重试");
        return;
    }
    sm->maps[request->peer_slot] = learn->draft;
    sm->map_loaded[request->peer_slot] = true;
    learn->phase = PN_BT_LEARN_SAVE;
    snprintf(learn->notice, sizeof(learn->notice), "按键配置已保存");
    set_notice(sm, "自定义按键配置已保存");
}

void pn_bt_learn_cancel(pn_bt_sm_t *sm) {
    if (!sm) {
        return;
    }
    memset(&sm->learn, 0, sizeof(sm->learn));
    sm->learn.phase = PN_BT_LEARN_OFF;
    sm->learn.peer_slot = 0xFFu;
}

pn_status_t pn_bt_restore_default_map(pn_bt_sm_t *sm, uint8_t slot, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm || slot >= PN_BT_MAX_PEERS || sm->registry.peers[slot].state != PN_BT_PEER_ACTIVE) {
        return PN_INVALID;
    }
    memset(&sm->maps[slot], 0, sizeof(sm->maps[slot]));
    sm->map_loaded[slot] = false;
    pn_bt_effect_t e;
    memset(&e, 0, sizeof(e));
    e.kind = PN_BT_EFF_CLEAR_MAP;
    e.radio_epoch = sm->radio_epoch;
    e.peer_slot = slot;
    e.addr = sm->registry.peers[slot].addr;
    emit_effect(effects, &e);
    set_notice(sm, "已恢复该翻页器默认解码");
    return PN_OK;
}

static bool frame_matches_baseline(const pn_bt_learn_state_t *l, uint8_t report_id,
                                   const uint8_t *bytes, size_t len) {
    return l->has_baseline && l->baseline_len == len && l->baseline_report_id == report_id &&
           memcmp(l->baseline, bytes, len) == 0;
}

static void learn_feed_frame(pn_bt_sm_t *sm, const pn_bt_channel_t *ch,
                             const uint8_t *bytes, size_t len, uint64_t now_ms) {
    pn_bt_learn_state_t *l = &sm->learn;
    if (len == 0u || len > PN_BT_FRAME_MAX) {
        snprintf(l->notice, sizeof(l->notice), "该按键帧超过 16 字节，暂不支持配置");
        return;
    }
    l->has_last_frame = true;
    l->last_report_id = ch->report_id;
    l->last_frame_len = (uint8_t)len;
    memcpy(l->last_frame, bytes, len);
    l->last_frame_ms = now_ms;
    l->timed_out = false;

    if (l->phase == PN_BT_LEARN_BASELINE) {
        if (!is_all_zero_buf(bytes, len)) {
            l->has_baseline = true;
            l->baseline_len = (uint8_t)len;
            l->baseline_report_id = ch->report_id;
            memcpy(l->baseline, bytes, len);
        }
        return;
    }

    if (l->phase == PN_BT_LEARN_REVIEW) {
        if (is_all_zero_buf(bytes, len) || frame_matches_baseline(l, ch->report_id, bytes, len)) {
            return;
        }
        pn_bt_action_t matched = PN_BT_ACT_NONE;
        for (uint8_t i = 0; i < l->draft.count && i < PN_BT_LEARN_SLOTS; i++) {
            const pn_bt_learn_entry_t *e = &l->draft.entries[i];
            if (e->frame_len == len &&
                (e->report_id == 0u || ch->report_id == 0u || e->report_id == ch->report_id) &&
                memcmp(e->frame, bytes, len) == 0) {
                matched = e->action;
                break;
            }
        }
        l->last_test_action = matched;
        if (matched == PN_BT_ACT_NONE) {
            snprintf(l->notice, sizeof(l->notice), "试按未命中已配置按键（仅测试，不翻页）");
        } else {
            snprintf(l->notice, sizeof(l->notice), "试按命中已配置动作（仅测试，不执行）");
        }
        return;
    }

    bool is_release = is_all_zero_buf(bytes, len) || frame_matches_baseline(l, ch->report_id, bytes, len);
    if (l->phase == PN_BT_LEARN_WAIT_RELEASE) {
        if (is_release) {
            l->phase = PN_BT_LEARN_VERIFY;
            l->step_started_ms = now_ms;
            snprintf(l->notice, sizeof(l->notice), "已松开，请再按一次同一键以确认");
        }
        return;
    }

    if (is_release) {
        if (l->phase == PN_BT_LEARN_WAIT_PRESS) {
            snprintf(l->notice, sizeof(l->notice), "收到全零或静止帧，请按下功能键");
        }
        return;
    }

    if (l->phase == PN_BT_LEARN_WAIT_PRESS) {
        l->candidate.action = l->target_action;
        l->candidate.report_id = ch->report_id;
        l->candidate.channel_kind = (uint8_t)ch->kind;
        l->candidate.frame_len = (uint8_t)len;
        memcpy(l->candidate.frame, bytes, len);
        l->has_first_press = true;
        l->phase = PN_BT_LEARN_WAIT_RELEASE;
        l->step_started_ms = now_ms;
        snprintf(l->notice, sizeof(l->notice), "已收到第 1 次按键，请松开后再按一次确认");
        return;
    }

    if (l->phase == PN_BT_LEARN_VERIFY) {
        if (l->candidate.frame_len != len || l->candidate.report_id != ch->report_id ||
            memcmp(l->candidate.frame, bytes, len) != 0) {
            l->phase = PN_BT_LEARN_WAIT_PRESS;
            l->has_first_press = false;
            l->step_started_ms = now_ms;
            snprintf(l->notice, sizeof(l->notice), "两次按键帧不一致（可能漂移），请重新按同一键");
            return;
        }
        /* 检查是否与已录入的其他动作同帧。/ Check duplicate frame conflict against earlier actions. */
        bool conflict = false;
        for (uint8_t i = 0; i < l->draft.count && i < PN_BT_LEARN_SLOTS; i++) {
            const pn_bt_learn_entry_t *e = &l->draft.entries[i];
            if (e->action != l->target_action && e->frame_len == len &&
                e->report_id == ch->report_id && memcmp(e->frame, bytes, len) == 0) {
                conflict = true;
                break;
            }
        }
        learn_draft_store_entry(&l->draft, &l->candidate);
        if (l->step_index == 1u) {
            learn_enter_step(sm, 2u, now_ms);
            if (conflict) {
                snprintf(l->notice, sizeof(l->notice), "已改绑上一页；请继续录入「下一页」");
            }
        } else if (l->step_index == 2u) {
            learn_enter_step(sm, 3u, now_ms);
            if (conflict) {
                snprintf(l->notice, sizeof(l->notice), "已改绑下一页；可选扩展键或点「跳过」");
            }
        } else if (l->step_index == 3u) {
            l->optional_choice = l->optional_choice == PN_BT_ACT_TOOLS ? PN_BT_ACT_REFRESH : PN_BT_ACT_BOOKMARK;
            learn_enter_step(sm, 4u, now_ms);
        } else {
            learn_enter_step(sm, 5u, now_ms);
        }
    }
}

void pn_bt_sm_step(pn_bt_sm_t *sm, const pn_bt_event_t *ev, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm || !ev) {
        return;
    }

    /* 校验底层异步回执的代次，过期代次事件一律丢弃。/ Reject stale transport events by epoch. */
    bool is_radio_ev = (ev->kind == PN_BT_EV_STACK_STARTED || ev->kind == PN_BT_EV_STACK_START_FAILED ||
                        ev->kind == PN_BT_EV_STACK_STOPPED || ev->kind == PN_BT_EV_ADV_REPORT ||
                        ev->kind == PN_BT_EV_SCAN_DONE || ev->kind == PN_BT_EV_BOND_DELETED);
    bool is_conn_ev = (ev->kind == PN_BT_EV_LINK_UP || ev->kind == PN_BT_EV_LINK_DOWN ||
                       ev->kind == PN_BT_EV_PAIR_REQUEST || ev->kind == PN_BT_EV_ENCRYPTED ||
                       ev->kind == PN_BT_EV_SEC_FAILED || ev->kind == PN_BT_EV_HID_DISCOVERED ||
                       ev->kind == PN_BT_EV_SUBSCRIBED);
    if ((is_radio_ev || is_conn_ev) && ev->radio_epoch != sm->radio_epoch) {
        sm->dropped_stale_events++;
        return;
    }
    if (is_conn_ev && (ev->conn_epoch == 0u || ev->conn_epoch != sm->conn_epoch)) {
        sm->dropped_stale_events++;
        return;
    }

    switch (ev->kind) {
    case PN_BT_EV_USER_SET_WANTED:
        sm->registry.wanted = ev->wanted;
        emit_simple(sm, effects, PN_BT_EFF_PERSIST_PEERS);
        if (!ev->wanted) {
            if (sm->block_reason == PN_BT_BLOCK_USER_DISCONNECTED || sm->block_reason == PN_BT_BLOCK_ERROR ||
                sm->block_reason == PN_BT_BLOCK_LOW_MEMORY) {
                sm->block_reason = PN_BT_BLOCK_NONE;
            }
            request_stack_stop(sm, effects);
            set_notice(sm, "已关闭蓝牙翻页器");
        } else {
            if (sm->block_reason == PN_BT_BLOCK_USER_DISCONNECTED || sm->block_reason == PN_BT_BLOCK_ERROR ||
                sm->block_reason == PN_BT_BLOCK_LOW_MEMORY) {
                sm->block_reason = PN_BT_BLOCK_NONE;
            }
            if (sm->live_wifi || sm->wifi_requested) {
                sm->block_reason = PN_BT_BLOCK_WIFI;
                sm->state = PN_BT_SUSPENDED;
                set_notice(sm, "因 WiFi 占用已暂停，结束后自动恢复");
            } else if (sm->sleep_requested) {
                sm->block_reason = PN_BT_BLOCK_SLEEP;
                sm->state = PN_BT_SUSPENDED;
            } else if (sm->low_battery) {
                sm->block_reason = PN_BT_BLOCK_LOW_BATTERY;
                sm->state = PN_BT_SUSPENDED;
                set_notice(sm, "电量过低，充电后可启用翻页器");
            } else {
                int slot = find_first_active_peer(sm);
                if (slot >= 0) {
                    initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
                } else {
                    request_stack_start(sm, effects);
                }
            }
        }
        break;

    case PN_BT_EV_USER_SCAN_START:
        if (!sm->registry.wanted) {
            set_notice(sm, "请先打开「启用蓝牙翻页器」开关");
            return;
        }
        if (sm->live_wifi || sm->wifi_requested || sm->block_reason == PN_BT_BLOCK_WIFI) {
            set_notice(sm, "WiFi 正在使用，暂不能扫描翻页器");
            return;
        }
        if (sm->block_reason == PN_BT_BLOCK_SLEEP || sm->block_reason == PN_BT_BLOCK_LOW_MEMORY) {
            set_notice(sm, "当前状态不可扫描，请稍后重试");
            return;
        }
        sm->block_reason = PN_BT_BLOCK_NONE;
        clear_reconnect(sm);
        sm->scan_count = 0u;
        memset(sm->scan, 0, sizeof(sm->scan));
        if (!sm->live_bt || sm->state == PN_BT_STARTING || sm->state == PN_BT_STOPPING) {
            sm->pending_scan_after_start = true;
            request_stack_start(sm, effects);
            return;
        }
        if (sm->link_up || sm->state == PN_BT_READY || sm->state == PN_BT_CONNECTING ||
            sm->state == PN_BT_SECURING || sm->state == PN_BT_DISCOVERING || sm->state == PN_BT_SUBSCRIBING) {
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
        }
        sm->state = PN_BT_SCANNING;
        sm->scan_deadline_ms = now_ms + PN_BT_SCAN_DEFAULT_MS;
        {
            pn_bt_effect_t e;
            memset(&e, 0, sizeof(e));
            e.kind = PN_BT_EFF_START_SCAN;
            e.radio_epoch = sm->radio_epoch;
            e.duration_ms = (int32_t)PN_BT_SCAN_DEFAULT_MS;
            emit_effect(effects, &e);
        }
        set_notice(sm, "正在扫描附近翻页器…");
        break;

    case PN_BT_EV_USER_SCAN_STOP:
        sm->pending_scan_after_start = false;
        if (sm->state == PN_BT_SCANNING) {
            sm->scan_deadline_ms = 0u;
            sm->state = PN_BT_IDLE;
            emit_simple(sm, effects, PN_BT_EFF_STOP_SCAN);
            set_notice(sm, "已停止扫描");
        }
        break;

    case PN_BT_EV_USER_CONNECT_SCAN: {
        if (!sm->registry.wanted || !pn_bt_addr_valid(&ev->addr)) {
            return;
        }
        if (sm->live_wifi || sm->wifi_requested) {
            set_notice(sm, "WiFi 正在使用，无法连接翻页器");
            return;
        }
        int slot = find_peer_by_addr(sm, &ev->addr);
        if (slot < 0) {
            slot = find_empty_peer_slot(sm);
            if (slot < 0) {
                set_notice(sm, "已配对达 4 台上限，请先忘记一台再添加");
                return;
            }
            pn_bt_peer_t *p = &sm->registry.peers[slot];
            uint32_t next_gen = p->slot_gen + 1u;
            memset(p, 0, sizeof(*p));
            p->state = PN_BT_PEER_PENDING;
            p->addr = ev->addr;
            p->slot_gen = next_gen;
            p->model = pn_bt_detect_model(ev->name);
            p->flags = ev->has_hid ? PN_BT_PEER_FLAG_HID : 0u;
            snprintf(p->name, sizeof(p->name), "%s", ev->name);
            sm->map_loaded[slot] = false;
            memset(&sm->maps[slot], 0, sizeof(sm->maps[slot]));
            /* 跨库事务：先落盘 PENDING 再发起配对连接。/ Persist PENDING before initiating pairing. */
            emit_simple(sm, effects, PN_BT_EFF_PERSIST_PEERS);
        } else if (sm->registry.peers[slot].state == PN_BT_PEER_FORGET_PENDING) {
            set_notice(sm, "该设备正在等待清除旧配对，请稍候");
            return;
        }
        sm->block_reason = PN_BT_BLOCK_NONE;
        clear_reconnect(sm);
        initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
        break;
    }

    case PN_BT_EV_USER_CONNECT_PEER:
        if (!sm->registry.wanted || ev->peer_slot >= PN_BT_MAX_PEERS) {
            return;
        }
        if (sm->registry.peers[ev->peer_slot].state != PN_BT_PEER_ACTIVE) {
            set_notice(sm, "请重新扫描并完成该设备的配对验证");
            return;
        }
        if (sm->live_wifi || sm->wifi_requested) {
            set_notice(sm, "WiFi 正在使用，结束后自动重连");
            return;
        }
        sm->block_reason = PN_BT_BLOCK_NONE;
        clear_reconnect(sm);
        initiate_connect_slot(sm, ev->peer_slot, now_ms, effects);
        break;

    case PN_BT_EV_USER_DISCONNECT:
        clear_reconnect(sm);
        sm->block_reason = PN_BT_BLOCK_USER_DISCONNECTED;
        if (sm->link_up || sm->state == PN_BT_READY || sm->state == PN_BT_CONNECTING ||
            sm->state == PN_BT_SECURING || sm->state == PN_BT_DISCOVERING || sm->state == PN_BT_SUBSCRIBING) {
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
        }
        if (sm->live_bt && sm->state != PN_BT_STOPPING) {
            sm->state = PN_BT_IDLE;
        }
        set_notice(sm, "已手动断开翻页器");
        break;

    case PN_BT_EV_USER_PAIR_ACCEPT:
        if (sm->pair_kind == PN_BT_PAIR_JUST_WORKS) {
            clear_pairing(sm);
            sm->connection_deadline_ms = now_ms + PN_BT_PAIR_TIMEOUT_MS;
            emit_simple(sm, effects, PN_BT_EFF_PAIR_ACCEPT);
            set_notice(sm, "已确认配对，正在加密验证…");
        }
        break;

    case PN_BT_EV_USER_PAIR_REJECT:
        if (sm->pair_kind != PN_BT_PAIR_NONE) {
            clear_pairing(sm);
            emit_simple(sm, effects, PN_BT_EFF_PAIR_REJECT);
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
            sm->state = sm->live_bt ? PN_BT_IDLE : PN_BT_OFF;
            set_notice(sm, "已取消配对");
        }
        break;

    case PN_BT_EV_USER_FORGET_PEER: {
        if (ev->peer_slot >= PN_BT_MAX_PEERS) {
            return;
        }
        pn_bt_peer_t *p = &sm->registry.peers[ev->peer_slot];
        if (p->state == PN_BT_PEER_EMPTY) {
            return;
        }
        /* 跨库事务第 1 步：立即标 FORGET_PENDING 并要求先持久化，屏蔽输入与重连。
         * Cross-store step 1: mark FORGET_PENDING and persist before bond deletion. */
        p->state = PN_BT_PEER_FORGET_PENDING;
        if (sm->registry.recent_slot == ev->peer_slot) {
            int next_active = find_first_active_peer(sm);
            sm->registry.recent_slot = next_active >= 0 ? (uint8_t)next_active : 0xFFu;
        }
        if (sm->active_slot == ev->peer_slot) {
            clear_reconnect(sm);
            if (sm->link_up || sm->state == PN_BT_READY || sm->state == PN_BT_CONNECTING ||
                sm->state == PN_BT_SECURING || sm->state == PN_BT_DISCOVERING || sm->state == PN_BT_SUBSCRIBING) {
                emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            }
            clear_link_state(sm);
            sm->active_slot = 0xFFu;
            if (sm->live_bt && sm->state != PN_BT_STOPPING) {
                sm->state = PN_BT_IDLE;
            }
        }
        memset(&sm->maps[ev->peer_slot], 0, sizeof(sm->maps[ev->peer_slot]));
        sm->map_loaded[ev->peer_slot] = false;
        emit_simple(sm, effects, PN_BT_EFF_PERSIST_PEERS);
        {
            pn_bt_effect_t clr;
            memset(&clr, 0, sizeof(clr));
            clr.kind = PN_BT_EFF_CLEAR_MAP;
            clr.radio_epoch = sm->radio_epoch;
            clr.peer_slot = ev->peer_slot;
            clr.addr = p->addr;
            emit_effect(effects, &clr);
        }
        if (sm->live_bt && sm->state != PN_BT_STARTING && sm->state != PN_BT_STOPPING) {
            pn_bt_effect_t del;
            memset(&del, 0, sizeof(del));
            del.kind = PN_BT_EFF_DELETE_BOND;
            del.radio_epoch = sm->radio_epoch;
            del.peer_slot = ev->peer_slot;
            del.addr = p->addr;
            emit_effect(effects, &del);
        } else {
            set_notice(sm, "已标记忘记，待蓝牙就绪后清除配对密钥");
        }
        refresh_scan_paired_flags(sm);
        break;
    }

    case PN_BT_EV_STACK_STARTED:
        if (sm->state != PN_BT_STARTING) {
            return;
        }
        sm->state = PN_BT_IDLE;
        maybe_resume_pending_forgets(sm, effects);
        if (sm->pending_scan_after_start) {
            sm->pending_scan_after_start = false;
            sm->state = PN_BT_SCANNING;
            sm->scan_deadline_ms = now_ms + PN_BT_SCAN_DEFAULT_MS;
            pn_bt_effect_t e;
            memset(&e, 0, sizeof(e));
            e.kind = PN_BT_EFF_START_SCAN;
            e.radio_epoch = sm->radio_epoch;
            e.duration_ms = (int32_t)PN_BT_SCAN_DEFAULT_MS;
            emit_effect(effects, &e);
            set_notice(sm, "正在扫描附近翻页器…");
        } else if (sm->pending_connect_slot < PN_BT_MAX_PEERS) {
            uint8_t slot = sm->pending_connect_slot;
            sm->pending_connect_slot = 0xFFu;
            initiate_connect_slot(sm, slot, now_ms, effects);
        }
        break;

    case PN_BT_EV_STACK_START_FAILED:
        sm->live_bt = false;
        sm->pending_scan_after_start = false;
        sm->pending_connect_slot = 0xFFu;
        clear_link_state(sm);
        clear_reconnect(sm);
        sm->block_reason = PN_BT_BLOCK_ERROR;
        sm->state = PN_BT_ERROR;
        set_notice(sm, "蓝牙启动失败，请关闭后重试");
        if (sm->wifi_requested && !sm->live_wifi) {
            sm->live_wifi = true;
            sm->block_reason = PN_BT_BLOCK_WIFI;
            sm->state = PN_BT_SUSPENDED;
            emit_simple(sm, effects, PN_BT_EFF_WIFI_GRANTED);
        }
        if (sm->sleep_requested) {
            sm->block_reason = PN_BT_BLOCK_SLEEP;
            sm->state = PN_BT_SUSPENDED;
            emit_simple(sm, effects, PN_BT_EFF_SLEEP_READY);
        }
        break;

    case PN_BT_EV_STACK_STOPPED:
        sm->live_bt = false;
        clear_link_state(sm);
        if (sm->sleep_requested) {
            sm->block_reason = PN_BT_BLOCK_SLEEP;
            sm->state = PN_BT_SUSPENDED;
            emit_simple(sm, effects, PN_BT_EFF_SLEEP_READY);
        } else if (sm->wifi_requested && !sm->live_wifi) {
            sm->live_wifi = true;
            sm->block_reason = PN_BT_BLOCK_WIFI;
            sm->state = PN_BT_SUSPENDED;
            emit_simple(sm, effects, PN_BT_EFF_WIFI_GRANTED);
        } else if (sm->registry.wanted && sm->block_reason != PN_BT_BLOCK_NONE) {
            sm->state = PN_BT_SUSPENDED;
        } else {
            sm->state = PN_BT_OFF;
        }
        break;

    case PN_BT_EV_ADV_REPORT:
        if (sm->state == PN_BT_SCANNING) {
            merge_scan_report(sm, ev);
        }
        break;

    case PN_BT_EV_SCAN_DONE:
        if (sm->state == PN_BT_SCANNING) {
            sm->scan_deadline_ms = 0u;
            sm->state = PN_BT_IDLE;
            if (sm->scan_count == 0u) {
                set_notice(sm, "未发现附近翻页器，请按一下翻页器进入配对");
            } else {
                set_notice(sm, "扫描已结束，请点选设备配对");
            }
        }
        break;

    case PN_BT_EV_LINK_UP:
        if (sm->state != PN_BT_CONNECTING) {
            return;
        }
        sm->link_up = true;
        sm->state = PN_BT_SECURING;
        sm->connection_deadline_ms = now_ms + PN_BT_PAIR_TIMEOUT_MS;
        set_notice(sm, "正在验证安全连接…");
        break;

    case PN_BT_EV_LINK_DOWN: {
        bool was_active = (sm->active_slot < PN_BT_MAX_PEERS &&
                           sm->registry.peers[sm->active_slot].state == PN_BT_PEER_ACTIVE);
        clear_link_state(sm);
        if (!sm->live_bt || sm->state == PN_BT_STOPPING) {
            return;
        }
        sm->state = PN_BT_IDLE;
        set_notice(sm, "翻页器已断开");
        if (was_active && sm->registry.wanted && sm->block_reason == PN_BT_BLOCK_NONE)
            schedule_next_reconnect(sm, now_ms);
        break;
    }

    case PN_BT_EV_PAIR_REQUEST:
        if (!sm->link_up) {
            return;
        }
        /* 务实 V1 裁剪红线：仅允许 Just Works 与 6 位纯数字只读 DISPLAY，拒绝 INPUT/NUMCMP。
         * Pragmatic V1 boundary: allow Just Works & read-only DISPLAY only; reject INPUT/NUMCMP. */
        if (ev->pair_unsupported ||
            (ev->pair_kind != PN_BT_PAIR_JUST_WORKS && ev->pair_kind != PN_BT_PAIR_DISPLAY)) {
            clear_pairing(sm);
            emit_simple(sm, effects, PN_BT_EFF_PAIR_REJECT);
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
            sm->state = PN_BT_IDLE;
            set_notice(sm, "该设备需要暂不支持的配对方式（V1 仅支持无码确认或 6 位只读码）");
            return;
        }
        sm->state = PN_BT_SECURING;
        sm->pair_kind = ev->pair_kind;
        sm->pair_deadline_ms = now_ms + PN_BT_PAIR_TIMEOUT_MS;
        if (sm->active_slot < PN_BT_MAX_PEERS) {
            sm->pair_addr = sm->registry.peers[sm->active_slot].addr;
            snprintf(sm->pair_name, sizeof(sm->pair_name), "%s", sm->registry.peers[sm->active_slot].name);
        } else {
            sm->pair_addr = ev->addr;
            snprintf(sm->pair_name, sizeof(sm->pair_name), "%s", ev->name);
        }
        if (ev->pair_kind == PN_BT_PAIR_DISPLAY) {
            snprintf(sm->pair_passkey, sizeof(sm->pair_passkey), "%06u", (unsigned)(ev->passkey % 1000000u));
            set_notice(sm, "请在翻页器输入屏幕上的 6 位配对码");
        } else {
            sm->pair_passkey[0] = 0;
            set_notice(sm, "此设备没有验证码，请在弹窗确认配对");
        }
        break;

    case PN_BT_EV_ENCRYPTED:
        if (sm->state != PN_BT_SECURING || !sm->link_up || sm->active_slot >= PN_BT_MAX_PEERS) {
            return;
        }
        clear_pairing(sm);
        sm->encrypted = true;
        if (pn_bt_addr_valid(&ev->addr)) {
            sm->registry.peers[sm->active_slot].addr = ev->addr;
        }
        if (ev->name[0] != '\0') {
            snprintf(sm->registry.peers[sm->active_slot].name,
                     sizeof(sm->registry.peers[sm->active_slot].name), "%s", ev->name);
            sm->registry.peers[sm->active_slot].model = pn_bt_detect_model(ev->name);
        }
        sm->state = PN_BT_DISCOVERING;
        sm->connection_deadline_ms = now_ms + DISCOVERY_TIMEOUT_MS;
        set_notice(sm, "已加密，正在确认按键通道…");
        maybe_finalize_ready(sm, effects);
        break;

    case PN_BT_EV_SEC_FAILED:
        clear_pairing(sm);
        emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
        clear_link_state(sm);
        if (sm->live_bt && sm->state != PN_BT_STOPPING) {
            sm->state = PN_BT_IDLE;
        }
        set_notice(sm, "配对或加密验证失败，请重试");
        break;

    case PN_BT_EV_HID_DISCOVERED: {
        if (sm->state != PN_BT_DISCOVERING || !sm->link_up) {
            return;
        }
        size_t n = ev->channel_count > PN_BT_MAX_CHANNELS ? PN_BT_MAX_CHANNELS : ev->channel_count;
        sm->channel_count = 0u;
        for (size_t i = 0; i < n; i++) {
            if (ev->channels[i].report_type == PN_BT_REPORT_TYPE_INPUT) {
                sm->channels[sm->channel_count++] = ev->channels[i];
            }
        }
        if (!ev->has_hid || sm->channel_count == 0u) {
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
            if (sm->live_bt && sm->state != PN_BT_STOPPING) {
                sm->state = PN_BT_IDLE;
            }
            set_notice(sm, "未找到兼容的 HID 按键输入通道");
            return;
        }
        sm->hid_verified = true;
        sm->state = PN_BT_SUBSCRIBING;
        sm->connection_deadline_ms = now_ms + SUBSCRIBE_TIMEOUT_MS;
        maybe_finalize_ready(sm, effects);
        break;
    }

    case PN_BT_EV_SUBSCRIBED: {
        if (sm->state != PN_BT_SUBSCRIBING || !sm->link_up || !sm->hid_verified) {
            return;
        }
        bool any_sub = false;
        for (size_t i = 0; i < sm->channel_count; i++) {
            if (ev->channel_count == 0u) {
                sm->channels[i].subscribed = true;
                any_sub = true;
            } else {
                for (size_t j = 0; j < ev->channel_count && j < PN_BT_MAX_CHANNELS; j++) {
                    if (sm->channels[i].handle == ev->channels[j].handle && ev->channels[j].subscribed) {
                        sm->channels[i].subscribed = true;
                    }
                }
                if (sm->channels[i].subscribed) {
                    any_sub = true;
                }
            }
        }
        if (!any_sub) {
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
            if (sm->live_bt && sm->state != PN_BT_STOPPING) {
                sm->state = PN_BT_IDLE;
            }
            set_notice(sm, "按键通知订阅失败");
            return;
        }
        sm->input_subscribed = true;
        maybe_finalize_ready(sm, effects);
        break;
    }

    case PN_BT_EV_BOND_DELETED: {
        int slot = ev->peer_slot < PN_BT_MAX_PEERS ? (int)ev->peer_slot : find_peer_by_addr(sm, &ev->addr);
        if (slot >= 0 && sm->registry.peers[slot].state == PN_BT_PEER_FORGET_PENDING) {
            uint32_t next_gen = sm->registry.peers[slot].slot_gen + 1u;
            memset(&sm->registry.peers[slot], 0, sizeof(sm->registry.peers[slot]));
            sm->registry.peers[slot].state = PN_BT_PEER_EMPTY;
            sm->registry.peers[slot].slot_gen = next_gen;
            memset(&sm->maps[slot], 0, sizeof(sm->maps[slot]));
            sm->map_loaded[slot] = false;
            emit_simple(sm, effects, PN_BT_EFF_PERSIST_PEERS);
            refresh_scan_paired_flags(sm);
            set_notice(sm, "已忘记该翻页器");
        }
        break;
    }

    case PN_BT_EV_MEMORY_LOW:
        sm->block_reason = PN_BT_BLOCK_LOW_MEMORY;
        request_stack_stop(sm, effects);
        set_notice(sm, "阅读内存不足，翻页器已暂停；可返回首页重试");
        break;

    case PN_BT_EV_BATTERY_STATE:
        if (ev->battery_percent >= 0) {
            if (ev->charging || ev->battery_percent >= 15) {
                sm->low_battery = false;
                if (sm->block_reason == PN_BT_BLOCK_LOW_BATTERY) {
                    sm->block_reason = PN_BT_BLOCK_NONE;
                    if (sm->registry.wanted && sm->reading_body_visible && !sm->live_wifi && !sm->sleep_requested) {
                        int slot = find_first_active_peer(sm);
                        if (slot >= 0) {
                            initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
                        }
                    }
                }
            } else if (ev->battery_percent <= 10) {
                sm->low_battery = true;
                if (sm->live_bt) {
                    sm->block_reason = PN_BT_BLOCK_LOW_BATTERY;
                    request_stack_stop(sm, effects);
                    set_notice(sm, "电量过低，已暂停蓝牙翻页器");
                }
            }
        }
        break;

    case PN_BT_EV_NONE:
    default:
        break;
    }
}

void pn_bt_tick(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm) {
        return;
    }

    /* 1. 解码器 150 ms 无松开合成 release（严格边界 elapsed >= 150）。/ 1. Decoder 150 ms synthetic release. */
    pn_bt_decoder_tick(&sm->decoder, now_ms);

    if (sm->pair_kind == PN_BT_PAIR_NONE && sm->connection_deadline_ms &&
        now_ms >= sm->connection_deadline_ms) {
        const char *message = "连接翻页器超时";
        if (sm->state == PN_BT_SECURING) message = "等待加密超时";
        else if (sm->state == PN_BT_DISCOVERING) message = "查找按键通道超时";
        else if (sm->state == PN_BT_SUBSCRIBING) message = "订阅按键通知超时";
        emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
        clear_link_state(sm);
        sm->state = PN_BT_IDLE;
        set_notice(sm, message);
        schedule_next_reconnect(sm, now_ms);
    }

    /* 2. 扫描限时结束。/ 2. Limited scan timeout. */
    if (sm->state == PN_BT_SCANNING && sm->scan_deadline_ms > 0u && now_ms >= sm->scan_deadline_ms) {
        sm->scan_deadline_ms = 0u;
        sm->state = PN_BT_IDLE;
        emit_simple(sm, effects, PN_BT_EFF_STOP_SCAN);
        if (sm->scan_count == 0u) {
            set_notice(sm, "扫描结束，未发现翻页器，请按一下翻页器重试");
        } else {
            set_notice(sm, "扫描已结束");
        }
    }

    /* 3. 配对弹窗 30 s 超时销毁。/ 3. Pairing prompt 30 s timeout. */
    if (sm->pair_kind != PN_BT_PAIR_NONE && sm->pair_deadline_ms > 0u && now_ms >= sm->pair_deadline_ms) {
        clear_pairing(sm);
        emit_simple(sm, effects, PN_BT_EFF_PAIR_REJECT);
        emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
        clear_link_state(sm);
        if (sm->live_bt && sm->state != PN_BT_STOPPING) {
            sm->state = PN_BT_IDLE;
        }
        set_notice(sm, "配对超时，请重新点选设备");
    }

    /* 4. 学习向导 400 ms 基线 / 150 ms 合成松开 / 15 s 无键超时。/ 4. Learning wizard timers. */
    if (sm->learn.phase != PN_BT_LEARN_OFF) {
        pn_bt_learn_state_t *l = &sm->learn;
        if (l->phase == PN_BT_LEARN_BASELINE && now_ms >= l->step_started_ms &&
            (now_ms - l->step_started_ms) >= PN_BT_BASELINE_MS) {
            learn_enter_step(sm, 1u, now_ms);
        } else if (l->phase == PN_BT_LEARN_WAIT_RELEASE && now_ms >= l->last_frame_ms &&
                   (now_ms - l->last_frame_ms) >= PN_BT_RELEASE_MS) {
            l->phase = PN_BT_LEARN_VERIFY;
            l->step_started_ms = now_ms;
            snprintf(l->notice, sizeof(l->notice), "已松开，请再按一次同一键以确认");
        } else if ((l->phase == PN_BT_LEARN_WAIT_PRESS || l->phase == PN_BT_LEARN_VERIFY) &&
                   !l->timed_out && now_ms >= l->step_started_ms &&
                   (now_ms - l->step_started_ms) >= PN_BT_LEARN_TIMEOUT_MS) {
            l->timed_out = true;
            snprintf(l->notice, sizeof(l->notice), "15 秒未收到按键，请检查翻页器或点「重新录入」");
        }
    }

    /* 5. 有限退避回连（1/4/12 s，3 次后停止，绝不做常驻扫描）。/ 5. Finite backoff reconnect (1/4/12 s). */
    if (sm->reconnect_scheduled && now_ms >= sm->reconnect_at_ms) {
        sm->reconnect_scheduled = false;
        if (sm->registry.wanted && sm->block_reason == PN_BT_BLOCK_NONE && !sm->low_battery &&
            !sm->live_wifi && !sm->wifi_requested && !sm->sleep_requested &&
            sm->active_slot < PN_BT_MAX_PEERS &&
            sm->registry.peers[sm->active_slot].state == PN_BT_PEER_ACTIVE) {
            if (sm->reconnect_attempts < PN_BT_RECONNECT_MAX) {
                sm->reconnect_attempts++;
                initiate_connect_slot(sm, sm->active_slot, now_ms, effects);
            }
        }
    }
}

pn_bt_action_t pn_bt_feed(pn_bt_sm_t *sm, uint32_t conn_epoch, uint16_t attr_handle,
                          const uint8_t *bytes, size_t len, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm || !bytes || len == 0u || len > PN_BT_INPUT_MAX) {
        return PN_BT_ACT_NONE;
    }
    if (conn_epoch == 0u || conn_epoch != sm->conn_epoch) {
        sm->dropped_stale_events++;
        return PN_BT_ACT_NONE;
    }
    /* 锁屏或 5 条件输入门禁未全满足时严禁放行。/ Never admit input while sleeping or input gate closed. */
    if (sm->sleep_requested || sm->block_reason == PN_BT_BLOCK_SLEEP || !pn_bt_input_gate_open(sm)) {
        sm->dropped_unready_frames++;
        return PN_BT_ACT_NONE;
    }
    /* 匹配已验证且已订阅的 Input 通道句柄。/ Match verified subscribed Input channel handle. */
    const pn_bt_channel_t *ch = NULL;
    for (size_t i = 0; i < sm->channel_count; i++) {
        if (sm->channels[i].handle == attr_handle && sm->channels[i].subscribed &&
            sm->channels[i].report_type == PN_BT_REPORT_TYPE_INPUT) {
            ch = &sm->channels[i];
            break;
        }
    }
    if (!ch) {
        sm->dropped_unready_frames++;
        return PN_BT_ACT_NONE;
    }
    /* 学习模式独占输入，屏蔽所有阅读翻页与锁屏动作。/ Learning wizard consumes input and suppresses all reader actions. */
    if (sm->learn.phase != PN_BT_LEARN_OFF && sm->learn.phase != PN_BT_LEARN_SAVE) {
        learn_feed_frame(sm, ch, bytes, len, now_ms);
        return PN_BT_ACT_NONE;
    }
    const pn_bt_peer_map_t *map = sm->map_loaded[sm->active_slot] ? &sm->maps[sm->active_slot] : NULL;
    pn_bt_action_t act = pn_bt_decode_report(&sm->decoder, map, ch, bytes, len, now_ms);
    if (act == PN_BT_ACT_NONE || act == PN_BT_ACT_DISABLED) {
        return PN_BT_ACT_NONE;
    }
    /* 仅无模态遮挡的阅读正文可接收阅读语义动作。/ Emit reader actions only when unoccluded reading body is visible. */
    if (!sm->reading_body_visible) {
        return PN_BT_ACT_NONE;
    }
    pn_reader_action_t reader_act;
    if (pn_bt_action_to_reader(act, &reader_act)) {
        pn_bt_effect_t e;
        memset(&e, 0, sizeof(e));
        e.kind = PN_BT_EFF_READER_ACTION;
        e.radio_epoch = sm->radio_epoch;
        e.conn_epoch = sm->conn_epoch;
        e.view_epoch = sm->view_epoch;
        e.peer_slot = sm->active_slot;
        e.bt_action = act;
        e.reader_action = reader_act;
        emit_effect(effects, &e);
        sm->emitted_actions++;
    }
    return act;
}

bool pn_bt_rf_acquire_wifi(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects) {
    (void)now_ms;
    effects_clear(effects);
    if (!sm) {
        return false;
    }
    sm->wifi_requested = true;
    sm->block_reason = PN_BT_BLOCK_WIFI;
    if (sm->live_wifi) {
        return true;
    }
    if (sm->live_bt) {
        request_stack_stop(sm, effects);
        set_notice(sm, "因 WiFi 占用已暂停，结束后自动恢复");
        return false;
    }
    sm->live_wifi = true;
    if (sm->registry.wanted) {
        sm->state = PN_BT_SUSPENDED;
        set_notice(sm, "因 WiFi 占用已暂停，结束后自动恢复");
    }
    emit_simple(sm, effects, PN_BT_EFF_WIFI_GRANTED);
    return true;
}

void pn_bt_rf_release_wifi(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm) {
        return;
    }
    sm->live_wifi = false;
    sm->wifi_requested = false;
    if (sm->block_reason == PN_BT_BLOCK_WIFI) {
        sm->block_reason = PN_BT_BLOCK_NONE;
    }
    if (sm->sleep_requested) {
        sm->block_reason = PN_BT_BLOCK_SLEEP;
        sm->state = PN_BT_SUSPENDED;
        return;
    }
    if (!sm->registry.wanted) {
        sm->state = PN_BT_OFF;
        return;
    }
    if (sm->low_battery) {
        sm->block_reason = PN_BT_BLOCK_LOW_BATTERY;
        sm->state = PN_BT_SUSPENDED;
        return;
    }
    sm->state = PN_BT_OFF;
    if (sm->reading_body_visible || sm->settings_visible) {
        int slot = find_first_active_peer(sm);
        if (slot >= 0) {
            clear_reconnect(sm);
            initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
        }
    }
    (void)now_ms;
}

bool pn_bt_prepare_sleep(pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_effects_t *effects) {
    (void)now_ms;
    effects_clear(effects);
    if (!sm) {
        return true;
    }
    sm->sleep_requested = true;
    sm->view_epoch++;
    sm->block_reason = PN_BT_BLOCK_SLEEP;
    if (sm->live_bt) {
        request_stack_stop(sm, effects);
        return false;
    }
    clear_link_state(sm);
    clear_reconnect(sm);
    if (sm->registry.wanted) {
        sm->state = PN_BT_SUSPENDED;
    }
    emit_simple(sm, effects, PN_BT_EFF_SLEEP_READY);
    return true;
}

void pn_bt_resume_from_sleep(pn_bt_sm_t *sm, bool in_reading_body, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm) {
        return;
    }
    sm->sleep_requested = false;
    sm->reading_body_visible = in_reading_body;
    sm->view_epoch++;
    if (sm->block_reason == PN_BT_BLOCK_SLEEP) {
        sm->block_reason = PN_BT_BLOCK_NONE;
    }
    if (!sm->registry.wanted) {
        sm->state = PN_BT_OFF;
        return;
    }
    if (sm->live_wifi || sm->wifi_requested) {
        sm->block_reason = PN_BT_BLOCK_WIFI;
        sm->state = PN_BT_SUSPENDED;
        return;
    }
    if (sm->low_battery) {
        sm->block_reason = PN_BT_BLOCK_LOW_BATTERY;
        sm->state = PN_BT_SUSPENDED;
        return;
    }
    sm->state = PN_BT_OFF;
    /* 唤醒仅在回到阅读正文且有已授权设备时发起有限重连。/ Reconnect on wake only when back in reading body. */
    if (in_reading_body) {
        int slot = find_first_active_peer(sm);
        if (slot >= 0) {
            clear_reconnect(sm);
            initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
        }
    }
    (void)now_ms;
}

void pn_bt_set_reading_body(pn_bt_sm_t *sm, bool visible, uint64_t now_ms, pn_bt_effects_t *effects) {
    effects_clear(effects);
    if (!sm) {
        return;
    }
    bool entering = visible && !sm->reading_body_visible;
    if (sm->reading_body_visible != visible) {
        sm->reading_body_visible = visible;
        sm->view_epoch++;
    }
    if (entering && !sm->reconnect_scheduled && sm->registry.wanted && sm->block_reason == PN_BT_BLOCK_NONE &&
        !sm->live_wifi && !sm->wifi_requested && !sm->sleep_requested && !sm->low_battery &&
        sm->state != PN_BT_READY && sm->state != PN_BT_CONNECTING && sm->state != PN_BT_SECURING &&
        sm->state != PN_BT_DISCOVERING && sm->state != PN_BT_SUBSCRIBING && sm->state != PN_BT_STARTING) {
        int slot = find_first_active_peer(sm);
        if (slot >= 0) {
            clear_reconnect(sm);
            initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
        }
    }
    (void)now_ms;
}

void pn_bt_set_settings_visible(pn_bt_sm_t *sm, bool visible, uint64_t now_ms, pn_bt_effects_t *effects) {
    (void)now_ms;
    effects_clear(effects);
    if (!sm) {
        return;
    }
    bool entering = visible && !sm->settings_visible;
    sm->settings_visible = visible;
    if (entering && sm->state == PN_BT_OFF && sm->registry.wanted &&
        sm->block_reason == PN_BT_BLOCK_NONE && !sm->live_wifi && !sm->wifi_requested &&
        !sm->sleep_requested && !sm->low_battery) {
        int slot = find_first_active_peer(sm);
        if (slot >= 0) initiate_connect_slot(sm, (uint8_t)slot, now_ms, effects);
    }
    if (!visible) {
        sm->pending_scan_after_start = false;
        if (sm->state == PN_BT_SCANNING) {
            sm->scan_deadline_ms = 0u;
            sm->state = PN_BT_IDLE;
            emit_simple(sm, effects, PN_BT_EFF_STOP_SCAN);
        }
        if (sm->pair_kind != PN_BT_PAIR_NONE) {
            clear_pairing(sm);
            emit_simple(sm, effects, PN_BT_EFF_PAIR_REJECT);
            emit_simple(sm, effects, PN_BT_EFF_DISCONNECT);
            clear_link_state(sm);
            if (sm->live_bt && sm->state != PN_BT_STOPPING) {
                sm->state = PN_BT_IDLE;
            }
        }
        if (sm->learn.phase != PN_BT_LEARN_OFF) {
            pn_bt_learn_cancel(sm);
        }
    }
}

void pn_bt_sm_snapshot(const pn_bt_sm_t *sm, uint64_t now_ms, pn_bt_view_model_t *out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->active_slot = 0xFFu;
    out->recent_slot = 0xFFu;
    if (!sm) {
        return;
    }
    out->available = true;
    out->wanted = sm->registry.wanted;
    out->state = sm->state;
    out->block_reason = sm->block_reason;
    out->rf_owner = sm->live_wifi ? PN_BT_RF_WIFI : (sm->live_bt ? PN_BT_RF_BLE : PN_BT_RF_NONE);
    out->active_slot = sm->active_slot;
    out->recent_slot = sm->registry.recent_slot;
    memcpy(out->peers, sm->registry.peers, sizeof(out->peers));
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        out->has_learned_map[i] = sm->map_loaded[i];
    }
    out->scan_count = sm->scan_count;
    memcpy(out->scan, sm->scan, sizeof(out->scan));
    if (sm->state == PN_BT_SCANNING && sm->scan_deadline_ms > now_ms) {
        out->scan_remain_sec = (uint32_t)((sm->scan_deadline_ms - now_ms + 999u) / 1000u);
    }
    out->pair_kind = sm->pair_kind;
    out->pair_addr = sm->pair_addr;
    memcpy(out->pair_name, sm->pair_name, sizeof(out->pair_name));
    memcpy(out->pair_passkey, sm->pair_passkey, sizeof(out->pair_passkey));
    if (sm->pair_kind != PN_BT_PAIR_NONE && sm->pair_deadline_ms > now_ms) {
        out->pair_remain_sec = (uint32_t)((sm->pair_deadline_ms - now_ms + 999u) / 1000u);
    }
    out->learn = sm->learn;
    memcpy(out->notice, sm->notice, sizeof(out->notice));
}

const char *pn_bt_toolbar_status(const pn_bt_sm_t *sm) {
    if (!sm || !sm->registry.wanted) {
        return "";
    }
    if (sm->block_reason == PN_BT_BLOCK_WIFI || sm->live_wifi) {
        return "翻页器暂停（WiFi 占用）";
    }
    if (sm->state == PN_BT_READY && pn_bt_input_gate_open(sm)) {
        return "翻页器已连接";
    }
    if (sm->state == PN_BT_STARTING || sm->state == PN_BT_CONNECTING || sm->state == PN_BT_SECURING ||
        sm->state == PN_BT_DISCOVERING || sm->state == PN_BT_SUBSCRIBING) {
        return "翻页器连接中";
    }
    if (sm->reconnect_scheduled) return "等待重连";
    return "翻页器已断开";
}

void pn_bt_toolbar_label(const pn_bt_sm_t *sm, char *out, size_t capacity) {
    if (pn_bt_input_gate_open(sm) && sm->registry.peers[sm->active_slot].name[0]) {
        snprintf(out, capacity, "已连接 · %s", sm->registry.peers[sm->active_slot].name);
    } else {
        snprintf(out, capacity, "%s", pn_bt_toolbar_status(sm));
    }
}
