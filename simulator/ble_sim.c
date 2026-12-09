/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：PC SDL 模拟器虚拟 BLE 传输与 --ble-script 夹具执行器；所有输入一律走 pn_bt_sm_step / pn_bt_feed / pn_bt_tick 与真实解码器。
 * English: Virtual BLE transport and --ble-script fixture executor for the PC SDL simulator; all inputs flow through pn_bt_sm_step / pn_bt_feed / pn_bt_tick and the real decoder.
 */
#include "ble_sim.h"
#include "pn_ble_prefs.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_ble_script_path[512];

void pn_sim_ble_set_script(const char *path) {
    if (path && *path) {
        snprintf(g_ble_script_path, sizeof(g_ble_script_path), "%s", path);
    } else {
        g_ble_script_path[0] = '\0';
    }
}

uint64_t pn_sim_ble_now(const pn_sim_ble_t *ble, uint64_t sdl_now_ms) {
    return sdl_now_ms + (ble ? ble->virtual_offset_ms : 0u);
}

static bool parse_addr(const char *s, pn_bt_addr_t *out) {
    unsigned b[6];
    if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        return false;
    }
    out->type = 1u;
    for (int i = 0; i < 6; i++) {
        out->val[i] = (uint8_t)b[i];
    }
    return true;
}

static pn_bt_channel_kind_t parse_ch_kind(const char *k) {
    if (strcmp(k, "kbd") == 0) return PN_BT_CH_REPORT_KEYBOARD;
    if (strcmp(k, "boot_kbd") == 0) return PN_BT_CH_BOOT_KEYBOARD;
    if (strcmp(k, "consumer") == 0) return PN_BT_CH_CONSUMER;
    if (strcmp(k, "vendor") == 0) return PN_BT_CH_VENDOR_INPUT;
    return PN_BT_CH_UNKNOWN_INPUT;
}

static bool bond_exists(const pn_sim_ble_t *ble, const pn_bt_addr_t *addr) {
    for (size_t i = 0; i < ble->bond_count; i++) {
        if (pn_bt_addr_eq(&ble->bonds[i], addr)) {
            return true;
        }
    }
    return false;
}

static void bond_add(pn_sim_ble_t *ble, const pn_bt_addr_t *addr) {
    if (bond_exists(ble, addr) || ble->bond_count >= PN_SIM_BLE_MAX_BONDS) {
        return;
    }
    ble->bonds[ble->bond_count++] = *addr;
}

static void bond_remove(pn_sim_ble_t *ble, const pn_bt_addr_t *addr) {
    for (size_t i = 0; i < ble->bond_count; i++) {
        if (pn_bt_addr_eq(&ble->bonds[i], addr)) {
            ble->bonds[i] = ble->bonds[--ble->bond_count];
            return;
        }
    }
}

static const pn_sim_ble_dev_t *find_dev(const pn_sim_ble_t *ble, const pn_bt_addr_t *addr) {
    for (size_t i = 0; i < ble->dev_count; i++) {
        if (pn_bt_addr_eq(&ble->devs[i].addr, addr)) {
            return &ble->devs[i];
        }
    }
    return NULL;
}

static void parse_script_file(pn_sim_ble_t *ble, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "ble_sim: cannot open script %s\n", path);
        return;
    }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0' || *p == '#') continue;
        size_t n = strlen(p);
        while (n > 0u && isspace((unsigned char)p[n - 1u])) p[--n] = '\0';

        if (strncmp(p, "device ", 7) == 0 && ble->dev_count < PN_SIM_BLE_MAX_DEVS) {
            /* 格式：device <name_underscored> <AA:BB:CC:DD:EE:FF> <hid:0|1> <rssi> <jw|display:NNNNNN|unsupported> [handle_hex:rid:kind ...] */
            pn_sim_ble_dev_t *d = &ble->devs[ble->dev_count];
            memset(d, 0, sizeof(*d));
            char name_tok[64], addr_tok[32], pair_tok[32];
            int hid = 0, rssi = -55, consumed = 0;
            if (sscanf(p + 7, "%63s %31s %d %d %31s%n", name_tok, addr_tok, &hid, &rssi, pair_tok, &consumed) >= 5) {
                for (char *c = name_tok; *c; c++) {
                    if (*c == '_') *c = ' ';
                }
                snprintf(d->name, sizeof(d->name), "%.*s", (int)(sizeof(d->name) - 1u), name_tok);
                if (!parse_addr(addr_tok, &d->addr)) continue;
                d->has_hid = hid != 0;
                d->rssi = (int8_t)rssi;
                if (strcmp(pair_tok, "jw") == 0) {
                    d->pair_kind = PN_BT_PAIR_JUST_WORKS;
                } else if (strncmp(pair_tok, "display:", 8) == 0) {
                    d->pair_kind = PN_BT_PAIR_DISPLAY;
                    d->passkey = (uint32_t)strtoul(pair_tok + 8, NULL, 10);
                } else if (strcmp(pair_tok, "unsupported") == 0) {
                    d->pair_unsupported = true;
                } else {
                    d->pair_kind = PN_BT_PAIR_JUST_WORKS;
                }
                char *rest = p + 7 + consumed;
                while (*rest && d->channel_count < PN_BT_MAX_CHANNELS) {
                    while (*rest && isspace((unsigned char)*rest)) rest++;
                    if (!*rest) break;
                    char ch_tok[64];
                    int cn = 0;
                    if (sscanf(rest, "%63s%n", ch_tok, &cn) != 1) break;
                    rest += cn;
                    unsigned h = 0u, rid = 0u;
                    char kname[24];
                    if (sscanf(ch_tok, "%x:%u:%23s", &h, &rid, kname) == 3) {
                        pn_bt_channel_t *ch = &d->channels[d->channel_count++];
                        ch->handle = (uint16_t)h;
                        ch->report_id = (uint8_t)rid;
                        ch->report_type = PN_BT_REPORT_TYPE_INPUT;
                        ch->kind = parse_ch_kind(kname);
                        ch->subscribed = true;
                    }
                }
                if (d->channel_count == 0u) {
                    d->channels[0] = (pn_bt_channel_t){
                        .handle = 0x21u, .report_id = 1u, .report_type = PN_BT_REPORT_TYPE_INPUT,
                        .kind = PN_BT_CH_VENDOR_INPUT, .subscribed = true
                    };
                    d->channel_count = 1u;
                }
                ble->dev_count++;
            }
        } else if (strncmp(p, "notify ", 7) == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            pn_sim_ble_step_t *st = &ble->steps[ble->step_count];
            memset(st, 0, sizeof(*st));
            st->kind = PN_SIM_BLE_STEP_NOTIFY;
            unsigned h = 0u;
            int consumed = 0;
            if (sscanf(p + 7, "%x%n", &h, &consumed) == 1) {
                st->handle = (uint16_t)h;
                char *rest = p + 7 + consumed;
                while (*rest && st->len < PN_BT_INPUT_MAX) {
                    while (*rest && isspace((unsigned char)*rest)) rest++;
                    if (!*rest) break;
                    unsigned byte_v = 0u;
                    int bn = 0;
                    if (sscanf(rest, "%x%n", &byte_v, &bn) != 1) break;
                    st->bytes[st->len++] = (uint8_t)(byte_v & 0xFFu);
                    rest += bn;
                }
                if (st->len > 0u) ble->step_count++;
            }
        } else if (strncmp(p, "tick ", 5) == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            pn_sim_ble_step_t *st = &ble->steps[ble->step_count];
            memset(st, 0, sizeof(*st));
            st->kind = PN_SIM_BLE_STEP_TICK;
            unsigned long ms = 0;
            if (sscanf(p + 5, "%lu", &ms) == 1) {
                st->delta_ms = (uint64_t)ms;
                ble->step_count++;
            }
        } else if (strcmp(p, "wifi_acquire") == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            ble->steps[ble->step_count++] = (pn_sim_ble_step_t){.kind = PN_SIM_BLE_STEP_WIFI_ACQUIRE};
        } else if (strcmp(p, "wifi_release") == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            ble->steps[ble->step_count++] = (pn_sim_ble_step_t){.kind = PN_SIM_BLE_STEP_WIFI_RELEASE};
        } else if (strcmp(p, "disconnect") == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            ble->steps[ble->step_count++] = (pn_sim_ble_step_t){.kind = PN_SIM_BLE_STEP_DISCONNECT};
        } else if (strcmp(p, "memory_low") == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            ble->steps[ble->step_count++] = (pn_sim_ble_step_t){.kind = PN_SIM_BLE_STEP_MEMORY_LOW};
        } else if (strncmp(p, "battery ", 8) == 0 && ble->step_count < PN_SIM_BLE_MAX_STEPS) {
            int pct = 80, chg = 0;
            if (sscanf(p + 8, "%d %d", &pct, &chg) == 2) {
                ble->steps[ble->step_count++] = (pn_sim_ble_step_t){
                    .kind = PN_SIM_BLE_STEP_BATTERY, .battery_percent = pct, .charging = chg != 0
                };
            }
        }
    }
    fclose(f);
}

static void process_effects(pn_sim_ble_t *ble, const pn_bt_effects_t *eff, uint64_t now_ms, int depth);

static void complete_encryption_and_subscribe(pn_sim_ble_t *ble, const pn_sim_ble_dev_t *dev,
                                              uint32_t radio_epoch, uint32_t conn_epoch,
                                              uint64_t now_ms, int depth) {
    pn_bt_effects_t next;
    pn_bt_event_t ev;
    bond_add(ble, &dev->addr);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_ENCRYPTED;
    ev.radio_epoch = radio_epoch;
    ev.conn_epoch = conn_epoch;
    ev.addr = dev->addr;
    pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
    process_effects(ble, &next, now_ms, depth + 1);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_HID_DISCOVERED;
    ev.radio_epoch = radio_epoch;
    ev.conn_epoch = conn_epoch;
    ev.has_hid = dev->has_hid;
    ev.channel_count = dev->channel_count;
    memcpy(ev.channels, dev->channels, dev->channel_count * sizeof(pn_bt_channel_t));
    pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
    process_effects(ble, &next, now_ms, depth + 1);

    memset(&ev, 0, sizeof(ev));
    ev.kind = PN_BT_EV_SUBSCRIBED;
    ev.radio_epoch = radio_epoch;
    ev.conn_epoch = conn_epoch;
    pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
    process_effects(ble, &next, now_ms, depth + 1);
}

static void process_effects(pn_sim_ble_t *ble, const pn_bt_effects_t *eff, uint64_t now_ms, int depth) {
    if (!eff || depth > 8) {
        return;
    }
    for (size_t i = 0; i < eff->count; i++) {
        const pn_bt_effect_t *e = &eff->items[i];
        pn_bt_effects_t next;
        pn_bt_event_t ev;
        memset(&ev, 0, sizeof(ev));
        switch (e->kind) {
        case PN_BT_EFF_PERSIST_PEERS:
            if (ble->state_media && ble->state_dir) {
                (void)pn_ble_peers_save_dir(ble->state_media, ble->state_dir, &ble->sm.registry);
            }
            break;
        case PN_BT_EFF_PERSIST_MAP: {
            pn_status_t status = PN_STALE_MEDIA;
            if (ble->state_media && ble->state_dir)
                status = pn_ble_peer_map_save_dir(ble->state_media, ble->state_dir, e->peer_slot, &ble->sm.learn.draft);
            pn_bt_learn_save_result(&ble->sm, e, status);
            break;
        }
        case PN_BT_EFF_CLEAR_MAP:
            if (ble->state_media && ble->state_dir && e->peer_slot < PN_BT_MAX_PEERS) {
                (void)pn_ble_peer_map_clear_dir(ble->state_media, ble->state_dir, e->peer_slot);
            }
            break;
        case PN_BT_EFF_START_STACK:
            ev.kind = PN_BT_EV_STACK_STARTED;
            ev.radio_epoch = e->radio_epoch;
            pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
            process_effects(ble, &next, now_ms, depth + 1);
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_STOP_STACK:
            ble->awaiting_pair = false;
            ev.kind = PN_BT_EV_STACK_STOPPED;
            ev.radio_epoch = e->radio_epoch;
            pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
            process_effects(ble, &next, now_ms, depth + 1);
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_START_SCAN:
            for (size_t d = 0; d < ble->dev_count; d++) {
                memset(&ev, 0, sizeof(ev));
                ev.kind = PN_BT_EV_ADV_REPORT;
                ev.radio_epoch = e->radio_epoch;
                ev.addr = ble->devs[d].addr;
                snprintf(ev.name, sizeof(ev.name), "%s", ble->devs[d].name);
                ev.rssi = ble->devs[d].rssi;
                ev.has_hid = ble->devs[d].has_hid;
                ev.connectable = true;
                pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
                process_effects(ble, &next, now_ms, depth + 1);
            }
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_STOP_SCAN:
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_CONNECT: {
            const pn_sim_ble_dev_t *dev = find_dev(ble, &e->addr);
            if (!dev) {
                ev.kind = PN_BT_EV_LINK_DOWN;
                ev.radio_epoch = e->radio_epoch;
                ev.conn_epoch = e->conn_epoch;
                pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
                process_effects(ble, &next, now_ms, depth + 1);
                ble->ui_dirty = true;
                break;
            }
            ble->active_addr = dev->addr;
            ev.kind = PN_BT_EV_LINK_UP;
            ev.radio_epoch = e->radio_epoch;
            ev.conn_epoch = e->conn_epoch;
            ev.addr = dev->addr;
            pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
            process_effects(ble, &next, now_ms, depth + 1);
            if (bond_exists(ble, &dev->addr)) {
                complete_encryption_and_subscribe(ble, dev, e->radio_epoch, e->conn_epoch, now_ms, depth + 1);
            } else {
                ble->awaiting_pair = true;
                memset(&ev, 0, sizeof(ev));
                ev.kind = PN_BT_EV_PAIR_REQUEST;
                ev.radio_epoch = e->radio_epoch;
                ev.conn_epoch = e->conn_epoch;
                ev.addr = dev->addr;
                ev.pair_kind = dev->pair_kind;
                ev.pair_unsupported = dev->pair_unsupported;
                ev.passkey = dev->passkey;
                pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
                process_effects(ble, &next, now_ms, depth + 1);
            }
            ble->ui_dirty = true;
            break;
        }
        case PN_BT_EFF_PAIR_ACCEPT: {
            ble->awaiting_pair = false;
            const pn_sim_ble_dev_t *dev = find_dev(ble, &ble->active_addr);
            if (dev) {
                complete_encryption_and_subscribe(ble, dev, e->radio_epoch, e->conn_epoch, now_ms, depth + 1);
            }
            ble->ui_dirty = true;
            break;
        }
        case PN_BT_EFF_PAIR_REJECT:
            ble->awaiting_pair = false;
            ev.kind = PN_BT_EV_SEC_FAILED;
            ev.radio_epoch = e->radio_epoch;
            ev.conn_epoch = e->conn_epoch;
            pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
            process_effects(ble, &next, now_ms, depth + 1);
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_DISCONNECT:
            ble->awaiting_pair = false;
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_DELETE_BOND:
            bond_remove(ble, &e->addr);
            ev.kind = PN_BT_EV_BOND_DELETED;
            ev.radio_epoch = ble->sm.radio_epoch;
            ev.addr = e->addr;
            pn_bt_sm_step(&ble->sm, &ev, now_ms, &next);
            process_effects(ble, &next, now_ms, depth + 1);
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_WIFI_GRANTED:
            printf("ble_sim wifi_granted live_bt=%d live_wifi=%d state=%d\n",
                   (int)ble->sm.live_bt, (int)ble->sm.live_wifi, (int)ble->sm.state);
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_SLEEP_READY:
            printf("ble_sim sleep_ready live_bt=%d state=%d\n", (int)ble->sm.live_bt, (int)ble->sm.state);
            ble->ui_dirty = true;
            break;
        case PN_BT_EFF_READER_ACTION:
            ble->has_pending_action = true;
            ble->pending_action = e->reader_action;
            printf("ble_sim reader_action=%d bt_action=%d\n", (int)e->reader_action, (int)e->bt_action);
            break;
        case PN_BT_EFF_NONE:
        default:
            break;
        }
    }
}

void pn_sim_ble_init(pn_sim_ble_t *ble, pn_media_t *state_media, const char *state_dir, uint64_t now_ms) {
    if (!ble) return;
    memset(ble, 0, sizeof(*ble));
    ble->state_media = state_media;
    ble->state_dir = state_dir;
    pn_bt_sm_init(&ble->sm);

    const char *script = g_ble_script_path[0] ? g_ble_script_path : getenv("PN_SIM_BLE_SCRIPT");
    if (script && *script) {
        parse_script_file(ble, script);
    }

    if (state_media && state_dir) {
        pn_bt_registry_t reg;
        if (pn_ble_peers_load_dir(state_media, state_dir, &reg) == PN_OK) {
            pn_bt_sm_load_registry(&ble->sm, &reg);
            for (uint8_t i = 0; i < PN_BT_MAX_PEERS; i++) {
                if (reg.peers[i].state == PN_BT_PEER_ACTIVE) {
                    bond_add(ble, &reg.peers[i].addr);
                    pn_bt_peer_map_t map;
                    if (pn_ble_peer_map_load_dir(state_media, state_dir, i,
                                                 &reg.peers[i].addr, reg.peers[i].slot_gen, &map) == PN_OK) {
                        (void)pn_bt_sm_apply_map(&ble->sm, i, &map);
                    }
                }
            }
        }
    }
    (void)now_ms;
}

void pn_sim_ble_sync_settings(const pn_sim_ble_t *ble, pn_settings_ui_t *settings, uint64_t sdl_now_ms) {
    if (!ble || !settings || !settings->impl) return;
    pn_bt_view_model_t vm;
    pn_bt_sm_snapshot(&ble->sm, pn_sim_ble_now(ble, sdl_now_ms), &vm);
    pn_settings_ui_set_ble(settings, &vm);
}

bool pn_sim_ble_handle_settings_req(pn_sim_ble_t *ble, pn_settings_ui_t *settings, int req, uint64_t sdl_now_ms) {
    if (!ble || (!settings && req != PN_SETUI_BLE_TOGGLE) ||
        req < PN_SETUI_NET_TAB || req > PN_SETUI_BLE_LEARN_DISCARD_OK) {
        return false;
    }
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_settings_ble_req_t param = {0};
    if (settings) (void)pn_settings_ui_ble_request(settings, &param);
    pn_bt_effects_t eff;
    memset(&eff, 0, sizeof(eff));
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));

    switch (req) {
    case PN_SETUI_BLE_TOGGLE:
        ev.kind = PN_BT_EV_USER_SET_WANTED;
        ev.wanted = !ble->sm.registry.wanted;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_CONNECT:
        if (ble->sm.state == PN_BT_READY && ble->sm.active_slot == param.peer_slot) {
            ev.kind = PN_BT_EV_USER_DISCONNECT;
        } else {
            ev.kind = PN_BT_EV_USER_CONNECT_PEER;
            ev.peer_slot = param.peer_slot;
        }
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_FORGET_OK:
        ev.kind = PN_BT_EV_USER_FORGET_PEER;
        ev.peer_slot = param.peer_slot;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_SCAN:
        ev.kind = PN_BT_EV_USER_SCAN_START;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_SCAN_STOP:
        ev.kind = PN_BT_EV_USER_SCAN_STOP;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_SCAN_PICK:
        ev.kind = PN_BT_EV_USER_CONNECT_SCAN;
        ev.addr = param.addr;
        snprintf(ev.name, sizeof(ev.name), "%s", param.name);
        ev.has_hid = param.has_hid;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_PAIR_ACCEPT:
        ev.kind = PN_BT_EV_USER_PAIR_ACCEPT;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_PAIR_REJECT:
        ev.kind = PN_BT_EV_USER_PAIR_REJECT;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_LEARN:
        (void)pn_bt_learn_begin(&ble->sm, now);
        break;
    case PN_SETUI_BLE_LEARN_OPT:
        (void)pn_bt_learn_select_optional(&ble->sm, param.opt_action);
        break;
    case PN_SETUI_BLE_LEARN_RETRY:
        (void)pn_bt_learn_retry(&ble->sm, now);
        break;
    case PN_SETUI_BLE_LEARN_NEXT:
        (void)pn_bt_learn_next_or_save(&ble->sm, now, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_LEARN_DEFAULT_OK:
        (void)pn_bt_restore_default_map(&ble->sm, param.peer_slot, &eff);
        process_effects(ble, &eff, now, 0);
        break;
    case PN_SETUI_BLE_LEARN_DISCARD_OK:
        pn_bt_learn_cancel(&ble->sm);
        break;
    default:
        return false;
    }

    printf("ble_sim req=%d state=%d wanted=%d active=%u learn_phase=%d\n",
           req, (int)ble->sm.state, (int)ble->sm.registry.wanted,
           (unsigned)ble->sm.active_slot, (int)ble->sm.learn.phase);
    pn_sim_ble_sync_settings(ble, settings, sdl_now_ms);
    ble->ui_dirty = false;
    return true;
}

void pn_sim_ble_tick(pn_sim_ble_t *ble, uint64_t sdl_now_ms) {
    if (!ble) return;
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_bt_effects_t eff;
    pn_bt_tick(&ble->sm, now, &eff);
    process_effects(ble, &eff, now, 0);
}

bool pn_sim_ble_run_next_step(pn_sim_ble_t *ble, uint64_t sdl_now_ms) {
    if (!ble || ble->step_cursor >= ble->step_count) {
        return false;
    }
    const pn_sim_ble_step_t *st = &ble->steps[ble->step_cursor++];
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_bt_effects_t eff;
    memset(&eff, 0, sizeof(eff));
    pn_bt_event_t ev;
    memset(&ev, 0, sizeof(ev));

    switch (st->kind) {
    case PN_SIM_BLE_STEP_NOTIFY: {
        pn_bt_action_t act = pn_bt_feed(&ble->sm, ble->sm.conn_epoch, st->handle,
                                        st->bytes, st->len, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=notify handle=0x%x len=%zu act=%d state=%d learn_phase=%d learn_step=%u\n",
               (unsigned)st->handle, st->len, (int)act, (int)ble->sm.state,
               (int)ble->sm.learn.phase, (unsigned)ble->sm.learn.step_index);
        ble->ui_dirty = true;
        break;
    }
    case PN_SIM_BLE_STEP_TICK:
        ble->virtual_offset_ms += st->delta_ms;
        now = pn_sim_ble_now(ble, sdl_now_ms);
        pn_bt_tick(&ble->sm, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=tick delta=%llu state=%d learn_phase=%d learn_step=%u\n",
               (unsigned long long)st->delta_ms, (int)ble->sm.state,
               (int)ble->sm.learn.phase, (unsigned)ble->sm.learn.step_index);
        ble->ui_dirty = true;
        break;
    case PN_SIM_BLE_STEP_WIFI_ACQUIRE:
        (void)pn_bt_rf_acquire_wifi(&ble->sm, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=wifi_acquire state=%d block=%d live_bt=%d live_wifi=%d\n",
               (int)ble->sm.state, (int)ble->sm.block_reason, (int)ble->sm.live_bt, (int)ble->sm.live_wifi);
        ble->ui_dirty = true;
        break;
    case PN_SIM_BLE_STEP_WIFI_RELEASE:
        pn_bt_rf_release_wifi(&ble->sm, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=wifi_release state=%d block=%d live_bt=%d live_wifi=%d\n",
               (int)ble->sm.state, (int)ble->sm.block_reason, (int)ble->sm.live_bt, (int)ble->sm.live_wifi);
        ble->ui_dirty = true;
        break;
    case PN_SIM_BLE_STEP_DISCONNECT:
        ev.kind = PN_BT_EV_LINK_DOWN;
        ev.radio_epoch = ble->sm.radio_epoch;
        ev.conn_epoch = ble->sm.conn_epoch;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=disconnect state=%d reconnect=%d\n", (int)ble->sm.state, (int)ble->sm.reconnect_scheduled);
        ble->ui_dirty = true;
        break;
    case PN_SIM_BLE_STEP_MEMORY_LOW:
        ev.kind = PN_BT_EV_MEMORY_LOW;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=memory_low state=%d block=%d\n", (int)ble->sm.state, (int)ble->sm.block_reason);
        ble->ui_dirty = true;
        break;
    case PN_SIM_BLE_STEP_BATTERY:
        ev.kind = PN_BT_EV_BATTERY_STATE;
        ev.battery_percent = st->battery_percent;
        ev.charging = st->charging;
        pn_bt_sm_step(&ble->sm, &ev, now, &eff);
        process_effects(ble, &eff, now, 0);
        printf("ble_sim step=battery pct=%d chg=%d low_bat=%d\n", st->battery_percent, (int)st->charging, (int)ble->sm.low_battery);
        ble->ui_dirty = true;
        break;
    case PN_SIM_BLE_STEP_NONE:
    default:
        break;
    }
    return true;
}

void pn_sim_ble_set_reading_body(pn_sim_ble_t *ble, bool visible, uint64_t sdl_now_ms) {
    if (!ble || ble->sm.reading_body_visible == visible) return;
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_bt_effects_t eff;
    pn_bt_set_reading_body(&ble->sm, visible, now, &eff);
    process_effects(ble, &eff, now, 0);
}

void pn_sim_ble_set_settings_visible(pn_sim_ble_t *ble, bool visible, uint64_t sdl_now_ms) {
    if (!ble || ble->sm.settings_visible == visible) return;
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_bt_effects_t eff;
    pn_bt_set_settings_visible(&ble->sm, visible, now, &eff);
    process_effects(ble, &eff, now, 0);
}

void pn_sim_ble_prepare_sleep(pn_sim_ble_t *ble, uint64_t sdl_now_ms) {
    if (!ble) return;
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_bt_effects_t eff;
    (void)pn_bt_prepare_sleep(&ble->sm, now, &eff);
    process_effects(ble, &eff, now, 0);
}

void pn_sim_ble_resume_from_sleep(pn_sim_ble_t *ble, bool in_reading_body, uint64_t sdl_now_ms) {
    if (!ble) return;
    uint64_t now = pn_sim_ble_now(ble, sdl_now_ms);
    pn_bt_effects_t eff;
    pn_bt_resume_from_sleep(&ble->sm, in_reading_body, now, &eff);
    process_effects(ble, &eff, now, 0);
}

bool pn_sim_ble_take_reader_action(pn_sim_ble_t *ble, pn_reader_action_t *out) {
    if (!ble || !out || !ble->has_pending_action) {
        return false;
    }
    *out = ble->pending_action;
    ble->has_pending_action = false;
    return true;
}
