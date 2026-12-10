/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）协议解码实现：16 B 学习映射优先 → 五款主流型号 → 标准 HID 键盘/Consumer → 阅星瞳 1 B 短码。
 * English: Pragmatic V1 BLE page-turner decoder: 16 B learned maps -> 5 mainstream models -> HID Keyboard/Consumer -> Yuexingtong 1 B short codes.
 */
#include "pn_ble_turner.h"
#include <stdio.h>
#include <string.h>

static bool is_all_zero(const uint8_t *bytes, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (bytes[i] != 0u) {
            return false;
        }
    }
    return true;
}

static int abs_i16(int v) {
    return v < 0 ? -v : v;
}

static bool key_in_set(uint8_t key, const uint8_t set[6]) {
    for (unsigned i = 0; i < 6u; i++) {
        if (set[i] == key) {
            return true;
        }
    }
    return false;
}

bool pn_bt_addr_eq(const pn_bt_addr_t *a, const pn_bt_addr_t *b) {
    if (!a || !b) {
        return false;
    }
    return a->type == b->type && memcmp(a->val, b->val, PN_BT_ADDR_LEN) == 0;
}

bool pn_bt_addr_valid(const pn_bt_addr_t *a) {
    if (!a) {
        return false;
    }
    return !is_all_zero(a->val, PN_BT_ADDR_LEN);
}

void pn_bt_addr_tail_hex(const pn_bt_addr_t *a, char out[5]) {
    if (!out) {
        return;
    }
    if (!a) {
        strcpy(out, "0000");
        return;
    }
    snprintf(out, 5u, "%02X%02X", (unsigned)a->val[4], (unsigned)a->val[5]);
}

pn_bt_model_t pn_bt_detect_model(const char *name) {
    if (!name || !*name) {
        return PN_BT_MODEL_NONE;
    }
    if (strcmp(name, "Free 2") == 0) {
        return PN_BT_MODEL_FREE2;
    }
    if (strcmp(name, "Free3-R") == 0) {
        return PN_BT_MODEL_FREE3_R;
    }
    if (strcmp(name, "Smart 1-E") == 0) {
        return PN_BT_MODEL_SMART1_E;
    }
    if (strcmp(name, "HBTR002-X") == 0) {
        return PN_BT_MODEL_HBTR002_X;
    }
    if (strcmp(name, "HBTR003-X") == 0) {
        return PN_BT_MODEL_HBTR003_X;
    }
    if (strstr(name, "YXT") != NULL || strstr(name, "Yuexingtong") != NULL ||
        strstr(name, "\xE9\x98\x85\xE6\x98\x9F\xE7\x9E\xB3") != NULL) {
        return PN_BT_MODEL_YUEXINGTONG;
    }
    return PN_BT_MODEL_NONE;
}

bool pn_bt_action_to_reader(pn_bt_action_t action, pn_reader_action_t *out) {
    if (!out) {
        return false;
    }
    switch (action) {
    case PN_BT_ACT_PREVIOUS:
        *out = PN_APP_PREVIOUS;
        return true;
    case PN_BT_ACT_NEXT:
        *out = PN_APP_NEXT;
        return true;
    case PN_BT_ACT_PREV_CHAPTER:
        *out = PN_APP_PREV_CHAPTER;
        return true;
    case PN_BT_ACT_NEXT_CHAPTER:
        *out = PN_APP_NEXT_CHAPTER;
        return true;
    case PN_BT_ACT_TOOLS:
        *out = PN_APP_TOOLS;
        return true;
    case PN_BT_ACT_REFRESH:
        *out = PN_APP_REFRESH;
        return true;
    case PN_BT_ACT_BOOKMARK:
        *out = PN_APP_BOOKMARK;
        return true;
    case PN_BT_ACT_LOCK:
        *out = PN_APP_LOCK;
        return true;
    case PN_BT_ACT_NONE:
    case PN_BT_ACT_DISABLED:
    default:
        return false;
    }
}

void pn_bt_decoder_reset(pn_bt_decoder_t *dec, pn_bt_model_t model, bool allow_standby) {
    if (!dec) {
        return;
    }
    memset(dec, 0, sizeof(*dec));
    dec->model = model;
    dec->allow_standby = allow_standby;
}

void pn_bt_decoder_tick(pn_bt_decoder_t *dec, uint64_t now_ms) {
    if (!dec || !dec->raw_held) {
        return;
    }
    if (now_ms >= dec->raw_last_ms && (now_ms - dec->raw_last_ms) >= PN_BT_RELEASE_MS) {
        dec->raw_held = false;
    }
}

static bool match_learned_entry(const pn_bt_peer_map_t *map, const pn_bt_channel_t *channel,
                                const uint8_t *bytes, size_t len, pn_bt_action_t *action_out) {
    if (!map || map->count == 0u || len == 0u || len > PN_BT_FRAME_MAX) {
        return false;
    }
    uint8_t n = map->count > PN_BT_LEARN_SLOTS ? PN_BT_LEARN_SLOTS : map->count;
    for (uint8_t i = 0; i < n; i++) {
        const pn_bt_learn_entry_t *e = &map->entries[i];
        if (e->frame_len != len) {
            continue;
        }
        if (e->report_id != 0u && channel->report_id != 0u && e->report_id != channel->report_id) {
            continue;
        }
        if (memcmp(e->frame, bytes, len) == 0) {
            *action_out = e->action;
            return true;
        }
    }
    return false;
}

static pn_bt_action_t decode_raw_edge(pn_bt_decoder_t *dec, uint8_t report_id,
                                      const uint8_t *bytes, size_t len,
                                      pn_bt_action_t mapped_action, uint64_t now_ms) {
    if (dec->raw_held && dec->raw_last_len == len && dec->raw_last_report_id == report_id &&
        memcmp(dec->raw_last_bytes, bytes, len) == 0) {
        if (now_ms >= dec->raw_last_ms && (now_ms - dec->raw_last_ms) < PN_BT_RELEASE_MS) {
            dec->raw_last_ms = now_ms;
            return PN_BT_ACT_NONE;
        }
    }
    dec->raw_held = true;
    dec->raw_last_ms = now_ms;
    dec->raw_last_report_id = report_id;
    dec->raw_last_len = (uint8_t)len;
    memcpy(dec->raw_last_bytes, bytes, len);
    return mapped_action == PN_BT_ACT_DISABLED ? PN_BT_ACT_NONE : mapped_action;
}

static pn_bt_action_t decode_known_model(pn_bt_decoder_t *dec, const pn_bt_channel_t *ch,
                                         const uint8_t *bytes, size_t len, bool *handled) {
    *handled = false;
    switch (dec->model) {
    case PN_BT_MODEL_FREE2:
        if (ch->report_id == 1u && len == 1u) {
            if (dec->free2_locked_report_id != 0u && dec->free2_locked_report_id != 1u) {
                *handled = true;
                return PN_BT_ACT_NONE;
            }
            if (bytes[0] == 0x01u) {
                dec->free2_locked_report_id = 1u;
                *handled = true;
                return PN_BT_ACT_PREVIOUS;
            }
            if (bytes[0] == 0x02u) {
                dec->free2_locked_report_id = 1u;
                *handled = true;
                return PN_BT_ACT_NEXT;
            }
            *handled = true;
            return PN_BT_ACT_NONE;
        }
        if ((ch->report_id == 3u || ch->report_id == 4u) && len == 3u) {
            if (dec->free2_locked_report_id != 0u && dec->free2_locked_report_id != ch->report_id) {
                *handled = true;
                return PN_BT_ACT_NONE;
            }
            *handled = true;
            if (bytes[1] != 0u || bytes[2] != 0u) {
                return PN_BT_ACT_NONE;
            }
            uint8_t code = bytes[0];
            if (code == 0x00u) {
                dec->free2_last_code = 0u;
                return PN_BT_ACT_NONE;
            }
            if (code == dec->free2_last_code) {
                return PN_BT_ACT_NONE;
            }
            if (code == 0x01u || code == 0x02u) {
                dec->free2_locked_report_id = ch->report_id;
                dec->free2_last_code = code;
                return code == 0x01u ? PN_BT_ACT_PREVIOUS : PN_BT_ACT_NEXT;
            }
            return PN_BT_ACT_NONE;
        }
        return PN_BT_ACT_NONE;

    case PN_BT_MODEL_FREE3_R:
        if (ch->report_id == 3u && len == 3u) {
            *handled = true;
            if (bytes[1] != 0u || bytes[2] != 0u) {
                return PN_BT_ACT_NONE;
            }
            uint8_t code = bytes[0];
            if (code == 0x00u) {
                dec->free3_last_code = 0u;
                return PN_BT_ACT_NONE;
            }
            if (code == dec->free3_last_code) {
                return PN_BT_ACT_NONE;
            }
            dec->free3_last_code = code;
            if (code == 0x02u) {
                return PN_BT_ACT_PREVIOUS;
            }
            if (code == 0x01u) {
                return PN_BT_ACT_NEXT;
            }
            if (code == 0x08u) {
                return dec->allow_standby ? PN_BT_ACT_LOCK : PN_BT_ACT_NONE;
            }
        }
        return PN_BT_ACT_NONE;

    case PN_BT_MODEL_SMART1_E:
        if (ch->report_id == 1u && len == 1u) {
            *handled = true;
            if (bytes[0] == 0x01u) {
                return PN_BT_ACT_PREVIOUS;
            }
            if (bytes[0] == 0x02u) {
                return PN_BT_ACT_NEXT;
            }
            if (bytes[0] == 0x06u) {
                return dec->allow_standby ? PN_BT_ACT_LOCK : PN_BT_ACT_NONE;
            }
        }
        return PN_BT_ACT_NONE;

    case PN_BT_MODEL_HBTR002_X:
    case PN_BT_MODEL_HBTR003_X:
        if (ch->report_id == 2u && len == 4u) {
            *handled = true;
            uint8_t flag = bytes[0];
            int16_t x = (int16_t)((unsigned)bytes[1] | (((unsigned)bytes[2] & 0x0Fu) << 8));
            int16_t y = (int16_t)((((unsigned)bytes[2] >> 4) & 0x0Fu) | ((unsigned)bytes[3] << 4));
            if (flag == 7u) {
                if (!dec->hbtr_touch_active) {
                    dec->hbtr_touch_active = true;
                    dec->hbtr_x0 = x;
                    dec->hbtr_y0 = y;
                }
                return PN_BT_ACT_NONE;
            }
            if (flag == 0u || flag == 2u) {
                if (!dec->hbtr_touch_active) {
                    return PN_BT_ACT_NONE;
                }
                dec->hbtr_touch_active = false;
                int dx = (int)x - (int)dec->hbtr_x0;
                int dy = (int)y - (int)dec->hbtr_y0;
                int adx = abs_i16(dx);
                int ady = abs_i16(dy);
                if (adx >= 100 && ady <= adx) {
                    return dx > 0 ? PN_BT_ACT_PREVIOUS : PN_BT_ACT_NEXT;
                }
                return PN_BT_ACT_NONE;
            }
            return PN_BT_ACT_NONE;
        }
        if (ch->report_id == 1u && len == 2u) {
            *handled = true;
            if (bytes[0] == 0x00u && bytes[1] == 0x00u) {
                dec->hbtr_standby_held = false;
                return PN_BT_ACT_NONE;
            }
            if (bytes[0] == 0x00u && bytes[1] == 0x10u) {
                if (!dec->hbtr_standby_held) {
                    dec->hbtr_standby_held = true;
                    return dec->allow_standby ? PN_BT_ACT_LOCK : PN_BT_ACT_NONE;
                }
            }
            return PN_BT_ACT_NONE;
        }
        return PN_BT_ACT_NONE;

    default:
        return PN_BT_ACT_NONE;
    }
}

static pn_bt_action_t decode_keyboard(pn_bt_decoder_t *dec, const pn_bt_channel_t *ch,
                                      const uint8_t *bytes, size_t len) {
    const uint8_t *keys = NULL;
    uint8_t mods = 0u;
    if (len == 8u) {
        mods = bytes[0];
        keys = bytes + 2;
    } else if (len == 9u && ch->kind == PN_BT_CH_REPORT_KEYBOARD) {
        mods = bytes[1];
        keys = bytes + 3;
    } else {
        return PN_BT_ACT_NONE;
    }
    /* ErrorRollOver (0x01), POSTFail (0x02), ErrorUndefined (0x03) 整包丢弃并清按住态。
     * Discard ErrorRollOver/POSTFail/ErrorUndefined and clear held keys. */
    for (unsigned i = 0; i < 6u; i++) {
        if (keys[i] >= 0x01u && keys[i] <= 0x03u) {
            memset(dec->prev_kbd_keys, 0, sizeof(dec->prev_kbd_keys));
            return PN_BT_ACT_NONE;
        }
    }
    pn_bt_action_t emitted = PN_BT_ACT_NONE;
    for (unsigned i = 0; i < 6u && emitted == PN_BT_ACT_NONE; i++) {
        uint8_t k = keys[i];
        if (k == 0u || key_in_set(k, dec->prev_kbd_keys)) {
            continue;
        }
        switch (k) {
        case 0x4Bu: /* PageUp */
        case 0x50u: /* LeftArrow */
        case 0x52u: /* UpArrow */
            emitted = PN_BT_ACT_PREVIOUS;
            break;
        case 0x4Eu: /* PageDown */
        case 0x4Fu: /* RightArrow */
        case 0x51u: /* DownArrow */
            emitted = PN_BT_ACT_NEXT;
            break;
        case 0x2Cu: /* Space */
        case 0x28u: /* Return / Enter */
            if (mods == 0u) {
                emitted = PN_BT_ACT_NEXT;
            }
            break;
        default:
            break;
        }
    }
    memcpy(dec->prev_kbd_keys, keys, sizeof(dec->prev_kbd_keys));
    return emitted;
}

static pn_bt_action_t decode_consumer(pn_bt_decoder_t *dec, const pn_bt_channel_t *ch,
                                      const uint8_t *bytes, size_t len) {
    uint16_t usage = 0u;
    if (len == 2u) {
        usage = (uint16_t)((unsigned)bytes[0] | ((unsigned)bytes[1] << 8));
    } else if (len == 3u && ch->report_id != 0u && bytes[0] == ch->report_id) {
        usage = (uint16_t)((unsigned)bytes[1] | ((unsigned)bytes[2] << 8));
    } else {
        return PN_BT_ACT_NONE;
    }
    if (usage == 0u) {
        dec->prev_consumer_usage = 0u;
        return PN_BT_ACT_NONE;
    }
    if (usage == dec->prev_consumer_usage) {
        return PN_BT_ACT_NONE;
    }
    dec->prev_consumer_usage = usage;
    switch (usage) {
    case 0x0224u: /* AC Back */
    case 0x00B6u: /* Scan Previous Track */
        return PN_BT_ACT_PREVIOUS;
    case 0x0225u: /* AC Forward */
    case 0x00B5u: /* Scan Next Track */
        return PN_BT_ACT_NEXT;
    default:
        return PN_BT_ACT_NONE;
    }
}

pn_bt_action_t pn_bt_decode_report(pn_bt_decoder_t *dec, const pn_bt_peer_map_t *learned_map,
                                   const pn_bt_channel_t *channel, const uint8_t *bytes,
                                   size_t len, uint64_t now_ms) {
    if (!dec || !channel || !bytes || len == 0u || len > PN_BT_INPUT_MAX) {
        return PN_BT_ACT_NONE;
    }
    if (channel->report_type != PN_BT_REPORT_TYPE_INPUT || !channel->subscribed) {
        return PN_BT_ACT_NONE;
    }

    /* 1. 显式保存的 16 B 学习映射优先（含显式禁用，绝不落回内置解码）。
     * 1. Explicit saved 16 B learned mapping wins first (including explicit disable). */
    pn_bt_action_t learned_act = PN_BT_ACT_NONE;
    if (match_learned_entry(learned_map, channel, bytes, len, &learned_act)) {
        return decode_raw_edge(dec, channel->report_id, bytes, len, learned_act, now_ms);
    }
    if (is_all_zero(bytes, len)) {
        dec->raw_held = false;
    }

    /* 2. 五款主流翻页器解码。/ 2. Five mainstream page-turner models. */
    bool model_handled = false;
    pn_bt_action_t model_act = decode_known_model(dec, channel, bytes, len, &model_handled);
    if (model_handled) {
        return model_act;
    }

    /* 3. 标准 HID Keyboard (0x07 Boot/Report)。/ 3. Standard HID Keyboard. */
    if (channel->kind == PN_BT_CH_BOOT_KEYBOARD || channel->kind == PN_BT_CH_REPORT_KEYBOARD) {
        return decode_keyboard(dec, channel, bytes, len);
    }

    /* 4. 标准 HID Consumer (0x0C)。/ 4. Standard HID Consumer Control. */
    if (channel->kind == PN_BT_CH_CONSUMER) {
        return decode_consumer(dec, channel, bytes, len);
    }

    /* 5. 阅星瞳明确兼容 1 B 短码（仅非键盘通道 01/02）。
     * 5. Yuexingtong explicit 1-byte short codes (non-keyboard channels only). */
    if (len == 1u && (channel->kind == PN_BT_CH_VENDOR_INPUT || channel->kind == PN_BT_CH_UNKNOWN_INPUT)) {
        if (bytes[0] == 0x00u) {
            dec->raw_held = false;
            return PN_BT_ACT_NONE;
        }
        if (bytes[0] == 0x01u || bytes[0] == 0x02u) {
            pn_bt_action_t act = bytes[0] == 0x01u ? PN_BT_ACT_PREVIOUS : PN_BT_ACT_NEXT;
            return decode_raw_edge(dec, channel->report_id, bytes, len, act, now_ms);
        }
    }

    /* 6. 未识别帧不产生动作。/ 6. Unrecognized frames emit no action. */
    return PN_BT_ACT_NONE;
}
