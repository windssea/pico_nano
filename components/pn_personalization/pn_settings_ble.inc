/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：设置 V2「网络与蓝牙 → 蓝牙翻页器」主页签、扫描/配对模式与 16 B 按键配置向导绘制/命中/事件处理。
 * English: Settings V2 "Network & Bluetooth -> BLE Page Turner" tab, scan/pairing mode and 16 B learning wizard rendering, hit-testing and events.
 * 冻结：只读冻结快照 pn_bt_view_model_t 绘制，绝不直接调用射频、NVS 或文件系统；所有控制意图通过 ui->request 交由产品 owner 执行。
 * Frozen: renders strictly from the frozen pn_bt_view_model_t snapshot; never calls radio, NVS or filesystem directly; emits all intents via ui->request.
 */

enum {
    BLE_TOGGLE_Y = 224,
    BLE_TOGGLE_H = 88,
    BLE_STATUS_Y = 328,
    BLE_STATUS_H = 108,
    BLE_PEERS_Y = 482,
    BLE_PEER_ROW_H = 80,
    BLE_ACT_Y = 822,
    BLE_ACT_H = 72,
    BLE_SCAN_BTN_Y = 916,
    BLE_SCAN_BTN_H = 80,
    BLE_MSG_Y = 1016,
    BLE_MSG_H = 96,

    BLE_SCAN_STATUS_Y = 144,
    BLE_SCAN_STATUS_H = 76,
    BLE_SCAN_FILTER_Y = 236,
    BLE_SCAN_FILTER_H = 64,
    BLE_SCAN_LIST_Y = 318,
    BLE_SCAN_ROW_H = 92,
    BLE_SCAN_PER_PAGE = 6,
    BLE_SCAN_PAGER_Y = 890,
    BLE_SCAN_PAGER_H = 64,
    BLE_SCAN_ACT_Y = 976,
    BLE_SCAN_ACT_H = 80,
    BLE_SCAN_TIP_Y = 1076,
    BLE_SCAN_TIP_H = 84,

    BLE_LEARN_STEP_Y = 144,
    BLE_LEARN_STEP_H = 68,
    BLE_LEARN_GUIDE_Y = 228,
    BLE_LEARN_GUIDE_H = 164,
    BLE_LEARN_FRAME_Y = 408,
    BLE_LEARN_FRAME_H = 128,
    BLE_LEARN_BINDS_Y = 552,
    BLE_LEARN_BINDS_H = 276,
    BLE_LEARN_OPT_Y = 752,
    BLE_LEARN_OPT_H = 64,
    BLE_LEARN_OPT_X = 48,
    BLE_LEARN_OPT_W = 588,
    BLE_LEARN_OPT_COUNT = 6,
    BLE_LEARN_ACT_Y = 848,
    BLE_LEARN_ACT_H = 76,
    BLE_LEARN_DEF_Y = 944,
    BLE_LEARN_DEF_H = 76,
    BLE_LEARN_MSG_Y = 1040,
    BLE_LEARN_MSG_H = 88,

    BLE_MODAL_X = 56,
    BLE_MODAL_W = 572,
    BLE_MODAL_Y = 396,
    BLE_MODAL_H = 360,
    BLE_MODAL_BTN_Y = 656,
    BLE_MODAL_BTN_H = 72,

    BLE_PAIR_MODAL_Y = 356,
    BLE_PAIR_MODAL_H = 448,
    BLE_PAIR_BTN_Y = 700,
    BLE_PAIR_BTN_H = 72
};

static const pn_bt_action_t ble_opt_actions[BLE_LEARN_OPT_COUNT] = {
    PN_BT_ACT_TOOLS, PN_BT_ACT_REFRESH, PN_BT_ACT_BOOKMARK, PN_BT_ACT_LOCK,
    PN_BT_ACT_PREV_CHAPTER, PN_BT_ACT_NEXT_CHAPTER
};

static const char *ble_action_label(pn_bt_action_t a) {
    switch (a) {
    case PN_BT_ACT_PREVIOUS: return "上一页";
    case PN_BT_ACT_NEXT: return "下一页";
    case PN_BT_ACT_TOOLS: return "菜单";
    case PN_BT_ACT_REFRESH: return "全刷";
    case PN_BT_ACT_BOOKMARK: return "书签";
    case PN_BT_ACT_LOCK: return "锁屏";
    case PN_BT_ACT_PREV_CHAPTER: return "上一章";
    case PN_BT_ACT_NEXT_CHAPTER: return "下一章";
    case PN_BT_ACT_DISABLED: return "已禁用";
    default: return "未绑定";
    }
}

static void ble_format_peer_label(const pn_bt_view_model_t *ble, unsigned slot, char *out, size_t cap) {
    const pn_bt_peer_t *p = &ble->peers[slot];
    char tail[5];
    pn_bt_addr_tail_hex(&p->addr, tail);
    if (!p->name[0]) {
        snprintf(out, cap, "无名翻页器 · %s", tail);
        return;
    }
    bool dup = false;
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (i != slot && ble->peers[i].state != PN_BT_PEER_EMPTY &&
            strcmp(ble->peers[i].name, p->name) == 0) {
            dup = true;
            break;
        }
    }
    if (dup) {
        snprintf(out, cap, "%s · %s", p->name, tail);
    } else {
        snprintf(out, cap, "%s", p->name);
    }
}

static void ble_format_hex(const uint8_t *bytes, size_t len, char *out, size_t cap) {
    size_t pos = 0u;
    if (!out || cap == 0u) {
        return;
    }
    out[0] = '\0';
    for (size_t i = 0; i < len && pos + 4u < cap; i++) {
        int n = snprintf(out + pos, cap - pos, i ? " %02X" : "%02X", (unsigned)bytes[i]);
        if (n <= 0) {
            break;
        }
        pos += (size_t)n;
    }
}

static unsigned ble_visible_peer_slots(const pn_bt_view_model_t *ble, uint8_t slots[PN_BT_MAX_PEERS]) {
    unsigned n = 0u;
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (ble->peers[i].state != PN_BT_PEER_EMPTY) {
            slots[n++] = (uint8_t)i;
        }
    }
    return n;
}

static void ble_normalize_selection(su_t *u) {
    if (u->ble_selected_slot < PN_BT_MAX_PEERS &&
        u->ble.peers[u->ble_selected_slot].state != PN_BT_PEER_EMPTY) {
        return;
    }
    if (u->ble.active_slot < PN_BT_MAX_PEERS &&
        u->ble.peers[u->ble.active_slot].state != PN_BT_PEER_EMPTY) {
        u->ble_selected_slot = u->ble.active_slot;
        return;
    }
    if (u->ble.recent_slot < PN_BT_MAX_PEERS &&
        u->ble.peers[u->ble.recent_slot].state != PN_BT_PEER_EMPTY) {
        u->ble_selected_slot = u->ble.recent_slot;
        return;
    }
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (u->ble.peers[i].state != PN_BT_PEER_EMPTY) {
            u->ble_selected_slot = (uint8_t)i;
            return;
        }
    }
    u->ble_selected_slot = 0xFFu;
}

static size_t ble_filtered_scan_indices(const su_t *u, uint8_t indices[PN_BT_MAX_SCAN]) {
    size_t n = 0u;
    for (size_t i = 0; i < u->ble.scan_count && i < PN_BT_MAX_SCAN; i++) {
        const pn_bt_scan_item_t *it = &u->ble.scan[i];
        if (u->ble_scan_filter == 0u && !it->has_hid && !it->paired && it->model == PN_BT_MODEL_NONE) {
            continue;
        }
        indices[n++] = (uint8_t)i;
    }
    /* 排序：已配对 → HID → 信号强度高到低。/ Sort: paired -> HID -> strongest RSSI. */
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i + 1u; j < n; j++) {
            const pn_bt_scan_item_t *a = &u->ble.scan[indices[i]];
            const pn_bt_scan_item_t *b = &u->ble.scan[indices[j]];
            int sa = (a->paired ? 4 : 0) + (a->has_hid ? 2 : 0) + (a->model != PN_BT_MODEL_NONE ? 1 : 0);
            int sb = (b->paired ? 4 : 0) + (b->has_hid ? 2 : 0) + (b->model != PN_BT_MODEL_NONE ? 1 : 0);
            if (sb > sa || (sb == sa && b->rssi > a->rssi)) {
                uint8_t tmp = indices[i];
                indices[i] = indices[j];
                indices[j] = tmp;
            }
        }
    }
    return n;
}

static void ble_root_subtitle(const su_t *u, char *out, size_t cap) {
    const char *bt_s = "蓝牙未开启";
    if (u->ble.wanted) {
        if (u->ble.block_reason == PN_BT_BLOCK_WIFI || u->ble.rf_owner == PN_BT_RF_WIFI) {
            bt_s = "蓝牙暂停(WiFi)";
        } else if (u->ble.state == PN_BT_READY) {
            bt_s = "蓝牙已连接";
        } else {
            bt_s = "蓝牙已开启";
        }
    }
    if (*u->lan) {
        snprintf(out, cap, "WiFi: %s · %s", u->lan, bt_s);
    } else {
        snprintf(out, cap, "未设置 WiFi · %s", bt_s);
    }
}

static pn_status_t draw_ble_confirm_modal(pn_font_t *font, pn_frame_t *f,
                                          const char *title, const char *detail,
                                          const char *cancel_lbl, const char *ok_lbl) {
    pn_w_round_fill(f, BLE_MODAL_X + 4, BLE_MODAL_Y + 4, BLE_MODAL_W, BLE_MODAL_H, PN_UI_CARD_RADIUS, PN_UI_SELECT);
    pn_w_round_fill(f, BLE_MODAL_X, BLE_MODAL_Y, BLE_MODAL_W, BLE_MODAL_H, PN_UI_CARD_RADIUS, PN_UI_PAPER);
    pn_w_round_stroke(f, BLE_MODAL_X, BLE_MODAL_Y, BLE_MODAL_W, BLE_MODAL_H, PN_UI_CARD_RADIUS, 2.0f, PN_UI_INK);
    int orig = font->pixels;
    pn_status_t s = pn_font_size(font, 30);
    if (s == PN_OK) s = pn_w_text_ex(font, f, title, BLE_MODAL_X + 28, BLE_MODAL_Y + 62, BLE_MODAL_W - 56, PN_ALIGN_LEFT, PN_UI_INK, true);
    if (s == PN_OK) s = pn_font_size(font, 24);
    if (s == PN_OK) s = pn_w_text_lines_ex(font, f, detail, BLE_MODAL_X + 28, BLE_MODAL_Y + 122, BLE_MODAL_W - 56, 3u, 36, PN_UI_MUTED, false);
    if (s == PN_OK) s = pn_font_size(font, 26);
    if (s == PN_OK) s = pn_w_button(font, f, cancel_lbl, 80, BLE_MODAL_BTN_Y, 246, BLE_MODAL_BTN_H, 0u);
    if (s == PN_OK) s = pn_w_button(font, f, ok_lbl, 358, BLE_MODAL_BTN_Y, 246, BLE_MODAL_BTN_H, PN_W_SELECTED);
    pn_status_t r = pn_font_size(font, orig);
    return s == PN_OK ? r : s;
}

static pn_status_t draw_ble_tab(su_t *u) {
    pn_font_t *font = &u->font;
    pn_frame_t *f = &u->canvas;
    ble_normalize_selection(u);
    const pn_bt_view_model_t *ble = &u->ble;
    static const char *const net_tabs[2] = {"WiFi 网络", "蓝牙翻页器"};
    pn_status_t s = pn_w_header(font, f, "< 设置", "网络与蓝牙", NULL);
    if (s == PN_OK) s = pn_w_tabs(font, f, net_tabs, 2u, 1u, PN_W_TABS_Y, PN_W_TABS_H);

    /* 启用开关卡（y=224..312）。/ Master enable toggle card. */
    pn_w_round_fill(f, PN_UI_MARGIN, BLE_TOGGLE_Y, 620, BLE_TOGGLE_H, PN_UI_CARD_RADIUS, PN_UI_PAPER);
    pn_w_round_stroke(f, PN_UI_MARGIN, BLE_TOGGLE_Y, 620, BLE_TOGGLE_H, PN_UI_CARD_RADIUS, 1.5f, PN_UI_CARD_STROKE);
    int orig = font->pixels;
    if (s == PN_OK) s = pn_font_size(font, 28);
    if (s == PN_OK) s = pn_w_text_ex(font, f, "启用蓝牙翻页器", 56, BLE_TOGGLE_Y + 54, 460, PN_ALIGN_LEFT, PN_UI_INK, true);
    pn_w_toggle(f, 652 - 24 - 64, BLE_TOGGLE_Y + (BLE_TOGGLE_H - 36) / 2, ble->wanted);

    /* 状态提示卡（非按钮，y=328..436）。/ Status callout card (info-only). */
    char title[72], detail[112];
    if (!ble->wanted) {
        snprintf(title, sizeof(title), "蓝牙翻页器已关闭");
        snprintf(detail, sizeof(detail), "开启上方开关后可重连已配对设备或扫描新翻页器。");
    } else if (ble->block_reason == PN_BT_BLOCK_WIFI || ble->rf_owner == PN_BT_RF_WIFI) {
        snprintf(title, sizeof(title), "因 WiFi 占用已暂停");
        snprintf(detail, sizeof(detail), "WiFi 传书、联网或更新期间暂停蓝牙，结束后自动恢复。");
    } else if (ble->block_reason == PN_BT_BLOCK_LOW_MEMORY) {
        snprintf(title, sizeof(title), "阅读内存不足，翻页器已暂停");
        snprintf(detail, sizeof(detail), "可返回首页重试，本机按键与触控仍可正常翻页。");
    } else if (ble->block_reason == PN_BT_BLOCK_LOW_BATTERY) {
        snprintf(title, sizeof(title), "电量过低，已暂停蓝牙翻页器");
        snprintf(detail, sizeof(detail), "充电或电量恢复后将重新允许连接。");
    } else if (ble->state == PN_BT_ERROR || ble->block_reason == PN_BT_BLOCK_ERROR) {
        snprintf(title, sizeof(title), "蓝牙启动失败");
        snprintf(detail, sizeof(detail), "可关闭后重新开启开关，或重启设备后再试。");
    } else if (ble->state == PN_BT_READY && ble->active_slot < PN_BT_MAX_PEERS) {
        char pname[48];
        ble_format_peer_label(ble, ble->active_slot, pname, sizeof(pname));
        snprintf(title, sizeof(title), "已连接 · %s", pname);
        snprintf(detail, sizeof(detail), "回到阅读正文即可翻页，如需改键点「按键配置」。");
    } else if (ble->state == PN_BT_CONNECTING || ble->state == PN_BT_SECURING ||
               ble->state == PN_BT_DISCOVERING || ble->state == PN_BT_SUBSCRIBING ||
               ble->state == PN_BT_STARTING) {
        snprintf(title, sizeof(title), "正在连接并验证翻页器…");
        snprintf(detail, sizeof(detail), "请保持翻页器唤醒，正在确认加密与按键通道。");
    } else {
        uint8_t dummy[PN_BT_MAX_PEERS];
        if (ble_visible_peer_slots(ble, dummy) > 0u) {
            snprintf(title, sizeof(title), "已开启 · 未连接");
            snprintf(detail, sizeof(detail), "按一下翻页器唤醒，再选择下方设备点「连接」。");
        } else {
            snprintf(title, sizeof(title), "已开启 · 尚未配对设备");
            snprintf(detail, sizeof(detail), "点击下方「扫描附近翻页器」添加您的蓝牙翻页器。");
        }
    }
    pn_w_round_fill(f, PN_UI_MARGIN, BLE_STATUS_Y, 620, BLE_STATUS_H, PN_UI_RADIUS, PN_UI_SURFACE);
    pn_frame_rect(f, PN_UI_MARGIN + 10, BLE_STATUS_Y + 14, 4, BLE_STATUS_H - 28, PN_UI_INK);
    if (s == PN_OK) s = pn_font_size(font, 26);
    if (s == PN_OK) s = pn_w_text_ex(font, f, title, PN_UI_MARGIN + 26, BLE_STATUS_Y + 38, 578, PN_ALIGN_LEFT, PN_UI_INK, true);
    if (s == PN_OK) s = pn_font_size(font, 21);
    if (s == PN_OK) s = pn_w_text_lines_ex(font, f, detail, PN_UI_MARGIN + 26, BLE_STATUS_Y + 68, 578, 2u, 28, PN_UI_MUTED, false);

    /* 已配对设备列表（最多 4 行 × 80 px，y=482..802）。/ Paired peer list (up to 4 rows x 80 px). */
    if (s == PN_OK) s = pn_w_group(font, f, "已配对设备", BLE_PEERS_Y - 14);
    uint8_t slots[PN_BT_MAX_PEERS];
    unsigned count = ble_visible_peer_slots(ble, slots);
    int list_h = (int)(count ? count : 1u) * BLE_PEER_ROW_H;
    pn_w_round_fill(f, PN_UI_MARGIN, BLE_PEERS_Y, 620, list_h, PN_UI_CARD_RADIUS, PN_UI_PAPER);
    pn_w_round_stroke(f, PN_UI_MARGIN, BLE_PEERS_Y, 620, list_h, PN_UI_CARD_RADIUS, 1.5f, PN_UI_CARD_STROKE);
    if (count == 0u) {
        if (s == PN_OK) s = pn_font_size(font, 24);
        if (s == PN_OK) s = pn_w_text_ex(font, f, "尚未配对翻页器 · 点下方扫描添加", 56, BLE_PEERS_Y + 48, 572, PN_ALIGN_LEFT, PN_UI_MUTED, false);
    } else {
        for (unsigned i = 0; i < count && s == PN_OK; i++) {
            uint8_t slot = slots[i];
            int ry = BLE_PEERS_Y + (int)i * BLE_PEER_ROW_H;
            bool selected = (slot == u->ble_selected_slot);
            bool connected = (ble->state == PN_BT_READY && ble->active_slot == slot);
            if (selected) {
                pn_w_round_fill(f, PN_UI_MARGIN + 6, ry + 6, 608, BLE_PEER_ROW_H - 12, 14, PN_UI_SURFACE);
                pn_w_round_stroke(f, PN_UI_MARGIN + 6, ry + 6, 608, BLE_PEER_ROW_H - 12, 14, 2.0f, PN_UI_INK);
            }
            char pname[48];
            ble_format_peer_label(ble, slot, pname, sizeof(pname));
            const char *sub = connected ? (ble->has_learned_map[slot] ? "已连接 · 已自定义按键" : "已连接 · 可翻页")
                : ble->peers[slot].state == PN_BT_PEER_PENDING ? "未完成验证 · 请重扫配对"
                : ble->peers[slot].state == PN_BT_PEER_FORGET_PENDING ? "等待清除配对密钥"
                : (ble->has_learned_map[slot] ? "已配对 · 已自定义按键" : "已配对 · 未连接");
            s = pn_font_size(font, 25);
            if (s == PN_OK) s = pn_w_text_ex(font, f, pname, 56, ry + 34, 440, PN_ALIGN_LEFT, PN_UI_INK, selected || connected);
            if (s == PN_OK) s = pn_font_size(font, 20);
            if (s == PN_OK) s = pn_w_text_ex(font, f, sub, 56, ry + 63, 440, PN_ALIGN_LEFT, PN_UI_MUTED, false);
            if (connected) {
                pn_w_round_fill(f, 540, ry + 22, 92, 36, 10, PN_UI_INK);
                if (s == PN_OK) s = pn_font_size(font, 20);
                if (s == PN_OK) s = pn_w_text_ex(font, f, "已连接", 540, ry + 47, 92, PN_ALIGN_CENTER, PN_UI_PAPER, true);
            } else if (selected) {
                pn_w_icon(f, PN_ICON_CHECK, 602, ry + 28, 24, PN_UI_INK);
            }
            if (i + 1u < count) {
                pn_frame_rect(f, 56, ry + BLE_PEER_ROW_H - 1, 572, 1, PN_UI_SELECT);
            }
        }
    }

    /* 选中设备操作栏（y=822..894）。/ Action bar for selected peer. */
    bool has_sel = (u->ble_selected_slot < PN_BT_MAX_PEERS && ble->peers[u->ble_selected_slot].state != PN_BT_PEER_EMPTY);
    bool sel_connected = has_sel && ble->state == PN_BT_READY && ble->active_slot == u->ble_selected_slot;
    bool sel_active = has_sel && ble->peers[u->ble_selected_slot].state == PN_BT_PEER_ACTIVE;
    bool wifi_busy = (ble->block_reason == PN_BT_BLOCK_WIFI || ble->rf_owner == PN_BT_RF_WIFI);
    bool can_conn = has_sel && ble->wanted && !wifi_busy && (sel_connected || sel_active);
    bool can_learn = sel_connected;
    bool can_forget = has_sel && ble->peers[u->ble_selected_slot].state != PN_BT_PEER_FORGET_PENDING;
    if (s == PN_OK) s = pn_font_size(font, 24);
    if (s == PN_OK) s = pn_w_button(font, f, sel_connected ? "断开" : "连接", 32, BLE_ACT_Y, 196, BLE_ACT_H, can_conn ? 0u : PN_W_DISABLED);
    if (s == PN_OK) s = pn_w_button(font, f, "按键配置", 244, BLE_ACT_Y, 196, BLE_ACT_H, can_learn ? 0u : PN_W_DISABLED);
    if (s == PN_OK) s = pn_w_button(font, f, "忘记", 456, BLE_ACT_Y, 196, BLE_ACT_H, can_forget ? 0u : PN_W_DISABLED);

    /* 主按钮：扫描附近翻页器（y=916..996）。/ Primary button: Scan nearby turners. */
    bool can_scan = ble->wanted && !wifi_busy && ble->block_reason != PN_BT_BLOCK_LOW_MEMORY;
    if (s == PN_OK) s = pn_font_size(font, 26);
    if (s == PN_OK) s = pn_w_button(font, f, "扫描附近翻页器", PN_UI_MARGIN, BLE_SCAN_BTN_Y, 620, BLE_SCAN_BTN_H, can_scan ? PN_W_SELECTED : PN_W_DISABLED);

    /* 底部反馈区（y=1016..1112）。/ Bottom feedback callout. */
    const char *msg = *u->message ? u->message : (*ble->notice ? ble->notice : "最多保存 4 台翻页器，锁屏时自动拆栈省电。");
    if (s == PN_OK) s = pn_w_callout(font, f, msg, BLE_MSG_Y, BLE_MSG_H, 2u);

    /* 忘记设备二次确认弹窗。/ Forget confirmation modal. */
    if (s == PN_OK && u->ble_forget_modal && has_sel) {
        char pname[48], tail[5], body[192];
        ble_format_peer_label(ble, u->ble_selected_slot, pname, sizeof(pname));
        pn_bt_addr_tail_hex(&ble->peers[u->ble_selected_slot].addr, tail);
        snprintf(body, sizeof(body), "设备：%s（尾码 %s）。将清除此设备的配对密钥与 16 字节按键配置记录。", pname, tail);
        s = draw_ble_confirm_modal(font, f, "忘记此翻页器？", body, "保留", "确认忘记");
    }
    pn_status_t r = pn_font_size(font, orig);
    return s == PN_OK ? r : s;
}

static pn_status_t draw_ble_scan(su_t *u) {
    pn_font_t *font = &u->font;
    pn_frame_t *f = &u->canvas;
    const pn_bt_view_model_t *ble = &u->ble;
    int orig = font->pixels;
    pn_status_t s = pn_w_header(font, f, "< 返回", "附近翻页器", NULL);

    uint8_t idx[PN_BT_MAX_SCAN];
    size_t total = ble_filtered_scan_indices(u, idx);
    unsigned pages = total ? (unsigned)((total + BLE_SCAN_PER_PAGE - 1u) / BLE_SCAN_PER_PAGE) : 1u;
    if (u->ble_scan_page >= pages) {
        u->ble_scan_page = pages - 1u;
    }

    char status_line[96];
    if (ble->state == PN_BT_SCANNING) {
        snprintf(status_line, sizeof(status_line), "正在扫描 · 已发现 %u 台（余 %u 秒）",
                 (unsigned)ble->scan_count, (unsigned)ble->scan_remain_sec);
    } else if (ble->state == PN_BT_CONNECTING || ble->state == PN_BT_SECURING ||
               ble->state == PN_BT_DISCOVERING || ble->state == PN_BT_SUBSCRIBING) {
        snprintf(status_line, sizeof(status_line), "正在连接并验证目标翻页器…");
    } else {
        snprintf(status_line, sizeof(status_line), "扫描结束 · 已发现 %u 台（当前显示 %u 台）",
                 (unsigned)ble->scan_count, (unsigned)total);
    }
    if (s == PN_OK) s = pn_w_callout(font, f, status_line, BLE_SCAN_STATUS_Y, BLE_SCAN_STATUS_H, 1u);

    static const char *const flabels[2] = {"翻页器优先", "所有设备"};
    if (s == PN_OK) s = pn_w_segments(font, f, flabels, NULL, 2u, (int)u->ble_scan_filter, BLE_SCAN_FILTER_Y, BLE_SCAN_FILTER_H);

    pn_w_round_fill(f, PN_UI_MARGIN, BLE_SCAN_LIST_Y, 620, BLE_SCAN_PER_PAGE * BLE_SCAN_ROW_H, PN_UI_CARD_RADIUS, PN_UI_PAPER);
    pn_w_round_stroke(f, PN_UI_MARGIN, BLE_SCAN_LIST_Y, 620, BLE_SCAN_PER_PAGE * BLE_SCAN_ROW_H, PN_UI_CARD_RADIUS, 1.5f, PN_UI_CARD_STROKE);
    if (total == 0u) {
        if (s == PN_OK) s = pn_font_size(font, 24);
        if (s == PN_OK) s = pn_w_text_lines_ex(font, f, "暂未发现匹配设备，请按一下翻页器让它进入配对状态，或切到「所有设备」。",
                                               56, BLE_SCAN_LIST_Y + 80, 572, 3u, 36, PN_UI_MUTED, false);
    } else {
        size_t start = (size_t)u->ble_scan_page * BLE_SCAN_PER_PAGE;
        for (unsigned row = 0; row < BLE_SCAN_PER_PAGE && start + row < total && s == PN_OK; row++) {
            const pn_bt_scan_item_t *it = &ble->scan[idx[start + row]];
            int ry = BLE_SCAN_LIST_Y + (int)row * BLE_SCAN_ROW_H;
            char tail[5], name_buf[56], rssi_buf[20];
            pn_bt_addr_tail_hex(&it->addr, tail);
            if (it->name[0]) {
                snprintf(name_buf, sizeof(name_buf), "%s", it->name);
            } else if (it->has_hid) {
                snprintf(name_buf, sizeof(name_buf), "无名 HID · %s", tail);
            } else {
                snprintf(name_buf, sizeof(name_buf), "未命名设备 · %s", tail);
            }
            const char *sub = it->paired ? "已配对 · 点选重连"
                : it->has_hid ? "HID 翻页器 · 点选配对"
                : "可连接设备 · 点选验证";
            snprintf(rssi_buf, sizeof(rssi_buf), "%d dBm", (int)it->rssi);
            s = pn_font_size(font, 26);
            if (s == PN_OK) s = pn_w_text_ex(font, f, name_buf, 56, ry + 38, 430, PN_ALIGN_LEFT, PN_UI_INK, true);
            if (s == PN_OK) s = pn_font_size(font, 20);
            if (s == PN_OK) s = pn_w_text_ex(font, f, sub, 56, ry + 70, 430, PN_ALIGN_LEFT, PN_UI_MUTED, false);
            if (s == PN_OK) s = pn_w_text_ex(font, f, rssi_buf, 492, ry + 54, 136, PN_ALIGN_RIGHT, PN_UI_MUTED, false);
            if (row + 1u < BLE_SCAN_PER_PAGE && start + row + 1u < total) {
                pn_frame_rect(f, 56, ry + BLE_SCAN_ROW_H - 1, 572, 1, PN_UI_SELECT);
            }
        }
    }

    if (s == PN_OK) s = pn_font_size(font, 24);
    if (s == PN_OK) s = pn_w_button(font, f, "上一组", 32, BLE_SCAN_PAGER_Y, 296, BLE_SCAN_PAGER_H, u->ble_scan_page > 0u ? 0u : PN_W_DISABLED);
    if (s == PN_OK) s = pn_w_button(font, f, "下一组", 356, BLE_SCAN_PAGER_Y, 296, BLE_SCAN_PAGER_H, u->ble_scan_page + 1u < pages ? 0u : PN_W_DISABLED);
    if (s == PN_OK) s = pn_font_size(font, 26);
    if (s == PN_OK) s = pn_w_button(font, f, ble->state == PN_BT_SCANNING ? "停止扫描" : "再扫 15 秒",
                                    PN_UI_MARGIN, BLE_SCAN_ACT_Y, 620, BLE_SCAN_ACT_H, PN_W_SELECTED);
    const char *tip = *u->message ? u->message : (*ble->notice ? ble->notice : "按一下翻页器进入配对；点击列表行发起连接。");
    if (s == PN_OK) s = pn_w_callout(font, f, tip, BLE_SCAN_TIP_Y, BLE_SCAN_TIP_H, 2u);

    /* 务实 V1 配对弹窗（仅 Just Works 确认与 6 位纯数字只读 DISPLAY）。/ Pragmatic V1 pairing modal (Just Works or read-only DISPLAY only). */
    if (s == PN_OK && ble->pair_kind != PN_BT_PAIR_NONE) {
        pn_w_round_fill(f, BLE_MODAL_X + 4, BLE_PAIR_MODAL_Y + 4, BLE_MODAL_W, BLE_PAIR_MODAL_H, PN_UI_CARD_RADIUS, PN_UI_SELECT);
        pn_w_round_fill(f, BLE_MODAL_X, BLE_PAIR_MODAL_Y, BLE_MODAL_W, BLE_PAIR_MODAL_H, PN_UI_CARD_RADIUS, PN_UI_PAPER);
        pn_w_round_stroke(f, BLE_MODAL_X, BLE_PAIR_MODAL_Y, BLE_MODAL_W, BLE_PAIR_MODAL_H, PN_UI_CARD_RADIUS, 2.0f, PN_UI_INK);
        char tail[5], target[80], tline[128];
        pn_bt_addr_tail_hex(&ble->pair_addr, tail);
        snprintf(target, sizeof(target), "目标：%s · %s", ble->pair_name[0] ? ble->pair_name : "蓝牙翻页器", tail);
        if (ble->pair_kind == PN_BT_PAIR_JUST_WORKS) {
            s = pn_font_size(font, 30);
            if (s == PN_OK) s = pn_w_text_ex(font, f, "确认配对翻页器", BLE_MODAL_X + 28, BLE_PAIR_MODAL_Y + 60, BLE_MODAL_W - 56, PN_ALIGN_LEFT, PN_UI_INK, true);
            if (s == PN_OK) s = pn_font_size(font, 24);
            if (s == PN_OK) s = pn_w_text_ex(font, f, target, BLE_MODAL_X + 28, BLE_PAIR_MODAL_Y + 112, BLE_MODAL_W - 56, PN_ALIGN_LEFT, PN_UI_MUTED, false);
            pn_w_round_fill(f, BLE_MODAL_X + 28, BLE_PAIR_MODAL_Y + 144, BLE_MODAL_W - 56, 128, 14, PN_UI_SURFACE);
            snprintf(tline, sizeof(tline), "此设备没有验证码。请确认是您正在操作的翻页器（余 %u 秒）。",
                     (unsigned)ble->pair_remain_sec);
            if (s == PN_OK) s = pn_w_text_lines_ex(font, f, tline, BLE_MODAL_X + 44, BLE_PAIR_MODAL_Y + 186, BLE_MODAL_W - 88, 3u, 34, PN_UI_INK, false);
            if (s == PN_OK) s = pn_font_size(font, 26);
            if (s == PN_OK) s = pn_w_button(font, f, "取消", 80, BLE_PAIR_BTN_Y, 246, BLE_PAIR_BTN_H, 0u);
            if (s == PN_OK) s = pn_w_button(font, f, "确认配对", 358, BLE_PAIR_BTN_Y, 246, BLE_PAIR_BTN_H, PN_W_SELECTED);
        } else if (ble->pair_kind == PN_BT_PAIR_DISPLAY) {
            s = pn_font_size(font, 30);
            if (s == PN_OK) s = pn_w_text_ex(font, f, "在翻页器上输入配对码", BLE_MODAL_X + 28, BLE_PAIR_MODAL_Y + 60, BLE_MODAL_W - 56, PN_ALIGN_LEFT, PN_UI_INK, true);
            if (s == PN_OK) s = pn_font_size(font, 24);
            if (s == PN_OK) s = pn_w_text_ex(font, f, target, BLE_MODAL_X + 28, BLE_PAIR_MODAL_Y + 110, BLE_MODAL_W - 56, PN_ALIGN_LEFT, PN_UI_MUTED, false);
            pn_w_round_fill(f, BLE_MODAL_X + 86, BLE_PAIR_MODAL_Y + 142, 400, 96, 16, PN_UI_SURFACE);
            pn_w_round_stroke(f, BLE_MODAL_X + 86, BLE_PAIR_MODAL_Y + 142, 400, 96, 16, 2.0f, PN_UI_INK);
            if (s == PN_OK) s = pn_font_size(font, 48);
            if (s == PN_OK) s = pn_w_text_ex(font, f, ble->pair_passkey[0] ? ble->pair_passkey : "000000",
                                             BLE_MODAL_X + 86, BLE_PAIR_MODAL_Y + 206, 400, PN_ALIGN_CENTER, PN_UI_INK, true);
            if (s == PN_OK) s = pn_font_size(font, 22);
            snprintf(tline, sizeof(tline), "请输入这 6 位数字并按回车确认（余 %u 秒）", (unsigned)ble->pair_remain_sec);
            if (s == PN_OK) s = pn_w_text_ex(font, f, tline, BLE_MODAL_X + 28, BLE_PAIR_MODAL_Y + 284, BLE_MODAL_W - 56, PN_ALIGN_CENTER, PN_UI_MUTED, false);
            if (s == PN_OK) s = pn_font_size(font, 26);
            if (s == PN_OK) s = pn_w_button(font, f, "取消配对", 192, BLE_PAIR_BTN_Y, 300, BLE_PAIR_BTN_H, 0u);
        }
    }
    pn_status_t r = pn_font_size(font, orig);
    return s == PN_OK ? r : s;
}

static pn_status_t draw_ble_learn(su_t *u) {
    pn_font_t *font = &u->font;
    pn_frame_t *f = &u->canvas;
    const pn_bt_view_model_t *ble = &u->ble;
    const pn_bt_learn_state_t *l = &ble->learn;
    int orig = font->pixels;

    char title[80];
    if (l->peer_slot < PN_BT_MAX_PEERS && ble->peers[l->peer_slot].name[0]) {
        snprintf(title, sizeof(title), "%s · 按键配置", ble->peers[l->peer_slot].name);
    } else {
        snprintf(title, sizeof(title), "翻页器 · 按键配置");
    }
    pn_status_t s = pn_w_header(font, f, "< 返回", title, NULL);

    /* 步骤条（y=144..212）。/ Step header bar. */
    static const char *const step_names[6] = {
        "步骤 1/5 · 静默基线（400 ms）",
        "步骤 2/5 · 录入「上一页」（必选）",
        "步骤 3/5 · 录入「下一页」（必选）",
        "步骤 4/5 · 可选扩展键 1（可跳过）",
        "步骤 4/5 · 可选扩展键 2（可跳过）",
        "步骤 5/5 · 试按核对与保存"
    };
    unsigned st = l->step_index < 6u ? l->step_index : 5u;
    if (s == PN_OK) s = pn_w_callout(font, f, step_names[st], BLE_LEARN_STEP_Y, BLE_LEARN_STEP_H, 1u);

    /* 引导卡片（y=228..392）。/ Instruction card. */
    pn_w_round_fill(f, PN_UI_MARGIN, BLE_LEARN_GUIDE_Y, 620, BLE_LEARN_GUIDE_H, PN_UI_CARD_RADIUS, PN_UI_PAPER);
    pn_w_round_stroke(f, PN_UI_MARGIN, BLE_LEARN_GUIDE_Y, 620, BLE_LEARN_GUIDE_H, PN_UI_CARD_RADIUS, 1.5f, PN_UI_CARD_STROKE);
    const char *ghead = l->phase == PN_BT_LEARN_BASELINE ? "请松开所有按键"
        : l->phase == PN_BT_LEARN_WAIT_RELEASE ? "请松开按键（无松开包 150 ms 自动确认）"
        : l->phase == PN_BT_LEARN_VERIFY ? "请再次按下同一按键以核对稳定帧"
        : l->phase == PN_BT_LEARN_REVIEW ? "试按核对：按任意已配置键查看命中动作"
        : l->phase == PN_BT_LEARN_SAVE ? "按键配置已保存"
        : "请按下目标功能键";
    const char *gbody = l->notice[0] ? l->notice : "16 字节按键配置仅在阅读正文生效，试按区不翻页不锁屏。";
    if (s == PN_OK) s = pn_font_size(font, 26);
    if (s == PN_OK) s = pn_w_text_ex(font, f, ghead, 56, BLE_LEARN_GUIDE_Y + 46, 572, PN_ALIGN_LEFT, PN_UI_INK, true);
    if (s == PN_OK) s = pn_font_size(font, 22);
    if (s == PN_OK) s = pn_w_text_lines_ex(font, f, gbody, 56, BLE_LEARN_GUIDE_Y + 86, 572, 2u, 32, PN_UI_MUTED, false);

    /* 实时 16 B 帧摘要卡（y=408..536）。/ Live 16 B frame summary card. */
    pn_w_round_fill(f, PN_UI_MARGIN, BLE_LEARN_FRAME_Y, 620, BLE_LEARN_FRAME_H, PN_UI_RADIUS, PN_UI_SURFACE);
    char frame_line[112], hex_buf[64];
    if (l->has_last_frame) {
        ble_format_hex(l->last_frame, l->last_frame_len, hex_buf, sizeof(hex_buf));
        snprintf(frame_line, sizeof(frame_line), "ID %02X · %u B · %s",
                 (unsigned)l->last_report_id, (unsigned)l->last_frame_len, hex_buf);
    } else {
        snprintf(frame_line, sizeof(frame_line), "等待接收翻页器原始 16 字节帧…");
    }
    if (s == PN_OK) s = pn_font_size(font, 22);
    if (s == PN_OK) s = pn_w_text_ex(font, f, l->phase == PN_BT_LEARN_REVIEW ? "试按实时帧与命中结果（不触发真实动作）" : "最近接收 16 B 原始帧摘要",
                                     52, BLE_LEARN_FRAME_Y + 34, 580, PN_ALIGN_LEFT, PN_UI_MUTED, false);
    if (s == PN_OK) s = pn_font_size(font, 24);
    if (s == PN_OK) s = pn_w_text_ex(font, f, frame_line, 52, BLE_LEARN_FRAME_Y + 74, 580, PN_ALIGN_LEFT, PN_UI_INK, true);
    if (s == PN_OK && l->phase == PN_BT_LEARN_REVIEW) {
        char test_line[64];
        snprintf(test_line, sizeof(test_line), "试按命中：%s", ble_action_label(l->last_test_action));
        s = pn_font_size(font, 22);
        if (s == PN_OK) s = pn_w_text_ex(font, f, test_line, 52, BLE_LEARN_FRAME_Y + 108, 580, PN_ALIGN_LEFT, PN_UI_INK, false);
    }

    /* 已录映射汇总 + 可选动作分段（y=552..828）。/ Recorded bindings + optional selector. */
    pn_w_round_fill(f, PN_UI_MARGIN, BLE_LEARN_BINDS_Y, 620, BLE_LEARN_BINDS_H, PN_UI_CARD_RADIUS, PN_UI_PAPER);
    pn_w_round_stroke(f, PN_UI_MARGIN, BLE_LEARN_BINDS_Y, 620, BLE_LEARN_BINDS_H, PN_UI_CARD_RADIUS, 1.5f, PN_UI_CARD_STROKE);
    bool show_opt = (l->step_index == 3u || l->step_index == 4u);
    unsigned max_rows = show_opt ? 3u : 4u;
    for (unsigned i = 0; i < max_rows && s == PN_OK; i++) {
        int ry = BLE_LEARN_BINDS_Y + 16 + (int)i * 58;
        char row_left[32], row_right[96];
        if (i < l->draft.count) {
            const pn_bt_learn_entry_t *e = &l->draft.entries[i];
            snprintf(row_left, sizeof(row_left), "%s", ble_action_label(e->action));
            ble_format_hex(e->frame, e->frame_len, hex_buf, sizeof(hex_buf));
            snprintf(row_right, sizeof(row_right), "%u B · %s", (unsigned)e->frame_len, hex_buf);
        } else {
            snprintf(row_left, sizeof(row_left), i == 0u ? "上一页（必选）" : i == 1u ? "下一页（必选）" : i == 2u ? "扩展键 1（可选）" : "扩展键 2（可选）");
            snprintf(row_right, sizeof(row_right), "待录入");
        }
        s = pn_font_size(font, 23);
        if (s == PN_OK) s = pn_w_text_ex(font, f, row_left, 56, ry + 34, 210, PN_ALIGN_LEFT, PN_UI_INK, i < l->draft.count);
        if (s == PN_OK) s = pn_w_text_ex(font, f, row_right, 274, ry + 34, 354, PN_ALIGN_RIGHT, i < l->draft.count ? PN_UI_INK : PN_UI_MUTED, false);
        if (i + 1u < max_rows) {
            pn_frame_rect(f, 56, ry + 52, 572, 1, PN_UI_SELECT);
        }
    }
    if (s == PN_OK && show_opt) {
        int sel_opt = 0;
        const char *labels[BLE_LEARN_OPT_COUNT];
        for (int k = 0; k < BLE_LEARN_OPT_COUNT; k++) {
            labels[k] = ble_action_label(ble_opt_actions[k]);
            if (ble_opt_actions[k] == l->optional_choice) sel_opt = k;
        }
        s = draw_inline_seg(font, f, labels, BLE_LEARN_OPT_COUNT, sel_opt,
                            BLE_LEARN_OPT_X, BLE_LEARN_OPT_Y, BLE_LEARN_OPT_W, BLE_LEARN_OPT_H);
    }

    /* 控制按钮行（y=848..924）。/ Control row. */
    const char *next_lbl = l->phase == PN_BT_LEARN_REVIEW ? "保存映射"
        : (l->step_index == 3u || l->step_index == 4u) ? "跳过"
        : "继续";
    bool can_next = (l->phase == PN_BT_LEARN_BASELINE || l->step_index == 3u || l->step_index == 4u ||
                     (l->phase == PN_BT_LEARN_REVIEW && l->draft.count >= 2u));
    if (s == PN_OK) s = pn_font_size(font, 26);
    if (s == PN_OK) s = pn_w_button(font, f, "重新录入", 32, BLE_LEARN_ACT_Y, 296, BLE_LEARN_ACT_H, 0u);
    if (s == PN_OK) s = pn_w_button(font, f, next_lbl, 356, BLE_LEARN_ACT_Y, 296, BLE_LEARN_ACT_H, can_next ? PN_W_SELECTED : PN_W_DISABLED);

    /* 恢复默认解码按钮（y=944..1020）。/ Restore default decoding button. */
    bool can_def = (l->peer_slot < PN_BT_MAX_PEERS && ble->has_learned_map[l->peer_slot]);
    if (s == PN_OK) s = pn_font_size(font, 25);
    if (s == PN_OK) s = pn_w_button(font, f, "恢复本设备默认解码", PN_UI_MARGIN, BLE_LEARN_DEF_Y, 620, BLE_LEARN_DEF_H, can_def ? 0u : PN_W_DISABLED);

    const char *msg = *u->message ? u->message : "恢复默认解码只清除按键配置记录，不会删除蓝牙配对。";
    if (s == PN_OK) s = pn_w_callout(font, f, msg, BLE_LEARN_MSG_Y, BLE_LEARN_MSG_H, 2u);

    if (s == PN_OK && u->ble_default_modal) {
        s = draw_ble_confirm_modal(font, f, "恢复默认解码？",
                                   "将清除此翻页器的 16 字节自定义按键配置记录，保留蓝牙配对与密钥。",
                                   "取消", "确认恢复");
    } else if (s == PN_OK && u->ble_discard_modal) {
        s = draw_ble_confirm_modal(font, f, "放弃未保存的配置？",
                                   "当前配置草稿尚未保存，返回将保留设备原有的按键配置。",
                                   "继续编辑", "放弃返回");
    }
    pn_status_t r = pn_font_size(font, orig);
    return s == PN_OK ? r : s;
}

static int ble_tab_hit(const su_t *u, int x, int y) {
    const pn_bt_view_model_t *ble = &u->ble;
    if (u->ble_forget_modal) {
        if (y >= BLE_MODAL_BTN_Y && y < BLE_MODAL_BTN_Y + BLE_MODAL_BTN_H) {
            if (x >= 80 && x < 326) return PN_SETUI_BLE_FORGET_CANCEL;
            if (x >= 358 && x < 604) return PN_SETUI_BLE_FORGET_OK;
        }
        return -1;
    }
    int tab = pn_w_tabs_hit(2u, PN_W_TABS_Y, PN_W_TABS_H, x, y);
    if (tab >= 0) return PN_SETUI_NET_TAB + tab;
    if (x < PN_UI_MARGIN || x >= 652) return -1;
    if (y >= BLE_TOGGLE_Y && y < BLE_TOGGLE_Y + BLE_TOGGLE_H) return PN_SETUI_BLE_TOGGLE;
    uint8_t slots[PN_BT_MAX_PEERS];
    unsigned count = ble_visible_peer_slots(ble, slots);
    if (count > 0u && y >= BLE_PEERS_Y && y < BLE_PEERS_Y + (int)count * BLE_PEER_ROW_H) {
        unsigned row = (unsigned)((y - BLE_PEERS_Y) / BLE_PEER_ROW_H);
        if (row < count) return PN_SETUI_BLE_PEER + (int)slots[row];
    }
    bool has_sel = (u->ble_selected_slot < PN_BT_MAX_PEERS && ble->peers[u->ble_selected_slot].state != PN_BT_PEER_EMPTY);
    bool sel_connected = has_sel && ble->state == PN_BT_READY && ble->active_slot == u->ble_selected_slot;
    bool sel_active = has_sel && ble->peers[u->ble_selected_slot].state == PN_BT_PEER_ACTIVE;
    bool wifi_busy = (ble->block_reason == PN_BT_BLOCK_WIFI || ble->rf_owner == PN_BT_RF_WIFI);
    bool can_conn = has_sel && ble->wanted && !wifi_busy && (sel_connected || sel_active);
    bool can_learn = sel_connected;
    bool can_forget = has_sel && ble->peers[u->ble_selected_slot].state != PN_BT_PEER_FORGET_PENDING;
    if (y >= BLE_ACT_Y && y < BLE_ACT_Y + BLE_ACT_H) {
        if (x >= 32 && x < 228 && can_conn) return PN_SETUI_BLE_CONNECT;
        if (x >= 244 && x < 440 && can_learn) return PN_SETUI_BLE_LEARN;
        if (x >= 456 && x < 652 && can_forget) return PN_SETUI_BLE_FORGET;
    }
    bool can_scan = ble->wanted && !wifi_busy && ble->block_reason != PN_BT_BLOCK_LOW_MEMORY;
    if (y >= BLE_SCAN_BTN_Y && y < BLE_SCAN_BTN_Y + BLE_SCAN_BTN_H && can_scan) return PN_SETUI_BLE_SCAN;
    return -1;
}

static int ble_scan_hit(const su_t *u, int x, int y) {
    const pn_bt_view_model_t *ble = &u->ble;
    if (ble->pair_kind != PN_BT_PAIR_NONE) {
        if (y >= BLE_PAIR_BTN_Y && y < BLE_PAIR_BTN_Y + BLE_PAIR_BTN_H) {
            if (ble->pair_kind == PN_BT_PAIR_JUST_WORKS) {
                if (x >= 80 && x < 326) return PN_SETUI_BLE_PAIR_REJECT;
                if (x >= 358 && x < 604) return PN_SETUI_BLE_PAIR_ACCEPT;
            } else if (ble->pair_kind == PN_BT_PAIR_DISPLAY) {
                if (x >= 192 && x < 492) return PN_SETUI_BLE_PAIR_REJECT;
            }
        }
        return -1;
    }
    if (pn_w_header_hit(x, y, false) == 1) return PN_SETUI_BACK;
    if (x < PN_UI_MARGIN || x >= 652) return -1;
    int seg = pn_w_segments_hit(2u, BLE_SCAN_FILTER_Y, BLE_SCAN_FILTER_H, x, y);
    if (seg >= 0) return PN_SETUI_BLE_SCAN_FILTER + seg;
    uint8_t idx[PN_BT_MAX_SCAN];
    size_t total = ble_filtered_scan_indices(u, idx);
    unsigned pages = total ? (unsigned)((total + BLE_SCAN_PER_PAGE - 1u) / BLE_SCAN_PER_PAGE) : 1u;
    size_t start = (size_t)u->ble_scan_page * BLE_SCAN_PER_PAGE;
    if (total > start && y >= BLE_SCAN_LIST_Y && y < BLE_SCAN_LIST_Y + BLE_SCAN_PER_PAGE * BLE_SCAN_ROW_H) {
        unsigned row = (unsigned)((y - BLE_SCAN_LIST_Y) / BLE_SCAN_ROW_H);
        if (start + row < total) return PN_SETUI_BLE_SCAN_PICK + (int)row;
    }
    if (y >= BLE_SCAN_PAGER_Y && y < BLE_SCAN_PAGER_Y + BLE_SCAN_PAGER_H) {
        if (x >= 32 && x < 328 && u->ble_scan_page > 0u) return PN_SETUI_BLE_SCAN_PREV;
        if (x >= 356 && x < 652 && u->ble_scan_page + 1u < pages) return PN_SETUI_BLE_SCAN_NEXT;
    }
    if (y >= BLE_SCAN_ACT_Y && y < BLE_SCAN_ACT_Y + BLE_SCAN_ACT_H) {
        return ble->state == PN_BT_SCANNING ? PN_SETUI_BLE_SCAN_STOP : PN_SETUI_BLE_SCAN;
    }
    return -1;
}

static int ble_learn_hit(const su_t *u, int x, int y) {
    const pn_bt_view_model_t *ble = &u->ble;
    const pn_bt_learn_state_t *l = &ble->learn;
    if (u->ble_default_modal) {
        if (y >= BLE_MODAL_BTN_Y && y < BLE_MODAL_BTN_Y + BLE_MODAL_BTN_H) {
            if (x >= 80 && x < 326) return PN_SETUI_BLE_LEARN_DEFAULT_CANCEL;
            if (x >= 358 && x < 604) return PN_SETUI_BLE_LEARN_DEFAULT_OK;
        }
        return -1;
    }
    if (u->ble_discard_modal) {
        if (y >= BLE_MODAL_BTN_Y && y < BLE_MODAL_BTN_Y + BLE_MODAL_BTN_H) {
            if (x >= 80 && x < 326) return PN_SETUI_BLE_LEARN_DEFAULT_CANCEL;
            if (x >= 358 && x < 604) return PN_SETUI_BLE_LEARN_DISCARD_OK;
        }
        return -1;
    }
    if (pn_w_header_hit(x, y, false) == 1) return PN_SETUI_BACK;
    if (x < PN_UI_MARGIN || x >= 652) return -1;
    if ((l->step_index == 3u || l->step_index == 4u) &&
        y >= BLE_LEARN_OPT_Y && y < BLE_LEARN_OPT_Y + BLE_LEARN_OPT_H &&
        x >= BLE_LEARN_OPT_X + 4 && x < BLE_LEARN_OPT_X + BLE_LEARN_OPT_W - 4) {
        // 使用分段绘制的内边界计算命中。/ Match the inner boundaries used to draw the segments.
        int idx = ((x - BLE_LEARN_OPT_X - 3) * BLE_LEARN_OPT_COUNT - 1) / (BLE_LEARN_OPT_W - 8);
        return PN_SETUI_BLE_LEARN_OPT + idx;
    }
    bool can_next = (l->phase == PN_BT_LEARN_BASELINE || l->step_index == 3u || l->step_index == 4u ||
                     (l->phase == PN_BT_LEARN_REVIEW && l->draft.count >= 2u));
    if (y >= BLE_LEARN_ACT_Y && y < BLE_LEARN_ACT_Y + BLE_LEARN_ACT_H) {
        if (x >= 32 && x < 328) return PN_SETUI_BLE_LEARN_RETRY;
        if (x >= 356 && x < 652 && can_next) return PN_SETUI_BLE_LEARN_NEXT;
    }
    bool can_def = (l->peer_slot < PN_BT_MAX_PEERS && ble->has_learned_map[l->peer_slot]);
    if (y >= BLE_LEARN_DEF_Y && y < BLE_LEARN_DEF_Y + BLE_LEARN_DEF_H && can_def) {
        return PN_SETUI_BLE_LEARN_DEFAULT;
    }
    return -1;
}

static pn_status_t ble_handle_event(pn_settings_ui_t *ui, su_t *u, int command,
                                    pn_settings_present_fn present, void *ctx) {
    ble_normalize_selection(u);
    if (u->screen == SCREEN_WIFI && command >= PN_SETUI_NET_TAB && command <= PN_SETUI_NET_TAB + 1) {
        uint8_t next_tab = (uint8_t)(command - PN_SETUI_NET_TAB);
        u->ble_forget_modal = false;
        u->forget_armed = false;
        u->message[0] = '\0';
        if (u->net_tab == next_tab) return PN_OK;
        u->net_tab = next_tab;
        return show(ui, present, ctx);
    }
    if (u->screen == SCREEN_WIFI && u->net_tab == 1u) {
        if (u->ble_forget_modal) {
            if (command == PN_SETUI_BLE_FORGET_CANCEL || command == PN_SETUI_BACK) {
                u->ble_forget_modal = false;
                return show(ui, present, ctx);
            }
            if (command == PN_SETUI_BLE_FORGET_OK && u->ble_selected_slot < PN_BT_MAX_PEERS) {
                u->ble_forget_modal = false;
                memset(&u->ble_req, 0, sizeof(u->ble_req));
                u->ble_req.peer_slot = u->ble_selected_slot;
                ui->request = PN_SETUI_BLE_FORGET_OK;
                return show(ui, present, ctx);
            }
            return PN_EMPTY;
        }
        if (command == PN_SETUI_BLE_TOGGLE) {
            u->message[0] = '\0';
            ui->request = PN_SETUI_BLE_TOGGLE;
            return show(ui, present, ctx);
        }
        if (command >= PN_SETUI_BLE_PEER && command < PN_SETUI_BLE_PEER + (int)PN_BT_MAX_PEERS) {
            uint8_t slot = (uint8_t)(command - PN_SETUI_BLE_PEER);
            if (u->ble.peers[slot].state == PN_BT_PEER_EMPTY) return PN_EMPTY;
            u->ble_selected_slot = slot;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_CONNECT && u->ble_selected_slot < PN_BT_MAX_PEERS) {
            memset(&u->ble_req, 0, sizeof(u->ble_req));
            u->ble_req.peer_slot = u->ble_selected_slot;
            ui->request = PN_SETUI_BLE_CONNECT;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_LEARN && u->ble_selected_slot < PN_BT_MAX_PEERS &&
            u->ble.state == PN_BT_READY && u->ble.active_slot == u->ble_selected_slot) {
            u->ble_default_modal = false;
            u->ble_discard_modal = false;
            u->message[0] = '\0';
            memset(&u->ble_req, 0, sizeof(u->ble_req));
            u->ble_req.peer_slot = u->ble_selected_slot;
            u->screen = SCREEN_BLE_LEARN;
            ui->request = PN_SETUI_BLE_LEARN;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_FORGET && u->ble_selected_slot < PN_BT_MAX_PEERS &&
            u->ble.peers[u->ble_selected_slot].state != PN_BT_PEER_EMPTY) {
            u->ble_forget_modal = true;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_SCAN) {
            if (!u->ble.wanted) {
                snprintf(u->message, sizeof(u->message), "请先打开上方「启用蓝牙翻页器」开关");
                return show(ui, present, ctx);
            }
            if (u->ble.block_reason == PN_BT_BLOCK_WIFI || u->ble.rf_owner == PN_BT_RF_WIFI) {
                snprintf(u->message, sizeof(u->message), "WiFi 正在使用，结束后可扫描翻页器");
                return show(ui, present, ctx);
            }
            u->ble_scan_page = 0u;
            u->message[0] = '\0';
            u->screen = SCREEN_BLE_SCAN;
            ui->request = PN_SETUI_BLE_SCAN;
            return show(ui, present, ctx);
        }
        return PN_EMPTY;
    }
    if (u->screen == SCREEN_BLE_SCAN) {
        if (u->ble.pair_kind != PN_BT_PAIR_NONE) {
            if (command == PN_SETUI_BLE_PAIR_ACCEPT && u->ble.pair_kind == PN_BT_PAIR_JUST_WORKS) {
                ui->request = PN_SETUI_BLE_PAIR_ACCEPT;
                return show(ui, present, ctx);
            }
            if (command == PN_SETUI_BLE_PAIR_REJECT || command == PN_SETUI_BACK) {
                ui->request = PN_SETUI_BLE_PAIR_REJECT;
                return show(ui, present, ctx);
            }
            return PN_EMPTY;
        }
        if (command == PN_SETUI_BACK) {
            u->screen = SCREEN_WIFI;
            u->net_tab = 1u;
            u->message[0] = '\0';
            ui->request = PN_SETUI_BLE_SCAN_STOP;
            return show(ui, present, ctx);
        }
        if (command >= PN_SETUI_BLE_SCAN_FILTER && command <= PN_SETUI_BLE_SCAN_FILTER + 1) {
            u->ble_scan_filter = (uint8_t)(command - PN_SETUI_BLE_SCAN_FILTER);
            u->ble_scan_page = 0u;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_SCAN_PREV && u->ble_scan_page > 0u) {
            u->ble_scan_page--;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_SCAN_NEXT) {
            uint8_t idx[PN_BT_MAX_SCAN];
            size_t total = ble_filtered_scan_indices(u, idx);
            unsigned pages = total ? (unsigned)((total + BLE_SCAN_PER_PAGE - 1u) / BLE_SCAN_PER_PAGE) : 1u;
            if (u->ble_scan_page + 1u < pages) {
                u->ble_scan_page++;
                return show(ui, present, ctx);
            }
            return PN_EMPTY;
        }
        if (command == PN_SETUI_BLE_SCAN || command == PN_SETUI_BLE_SCAN_STOP) {
            u->message[0] = '\0';
            ui->request = command;
            return show(ui, present, ctx);
        }
        if (command >= PN_SETUI_BLE_SCAN_PICK && command < PN_SETUI_BLE_SCAN_PICK + BLE_SCAN_PER_PAGE) {
            uint8_t idx[PN_BT_MAX_SCAN];
            size_t total = ble_filtered_scan_indices(u, idx);
            size_t pos = (size_t)u->ble_scan_page * BLE_SCAN_PER_PAGE + (size_t)(command - PN_SETUI_BLE_SCAN_PICK);
            if (pos >= total) return PN_EMPTY;
            const pn_bt_scan_item_t *it = &u->ble.scan[idx[pos]];
            memset(&u->ble_req, 0, sizeof(u->ble_req));
            u->ble_req.peer_slot = 0xFFu;
            u->ble_req.addr = it->addr;
            size_t name_len = strnlen(it->name, sizeof(u->ble_req.name) - 1u);
            memcpy(u->ble_req.name, it->name, name_len);
            u->ble_req.name[name_len] = '\0';
            u->ble_req.has_hid = it->has_hid;
            ui->request = PN_SETUI_BLE_SCAN_PICK;
            return show(ui, present, ctx);
        }
        return PN_EMPTY;
    }
    if (u->screen == SCREEN_BLE_LEARN) {
        if (u->ble_default_modal) {
            if (command == PN_SETUI_BLE_LEARN_DEFAULT_CANCEL || command == PN_SETUI_BACK) {
                u->ble_default_modal = false;
                return show(ui, present, ctx);
            }
            if (command == PN_SETUI_BLE_LEARN_DEFAULT_OK) {
                u->ble_default_modal = false;
                memset(&u->ble_req, 0, sizeof(u->ble_req));
                u->ble_req.peer_slot = u->ble.learn.peer_slot < PN_BT_MAX_PEERS ? u->ble.learn.peer_slot : u->ble_selected_slot;
                ui->request = PN_SETUI_BLE_LEARN_DEFAULT_OK;
                return show(ui, present, ctx);
            }
            return PN_EMPTY;
        }
        if (u->ble_discard_modal) {
            if (command == PN_SETUI_BLE_LEARN_DEFAULT_CANCEL) {
                u->ble_discard_modal = false;
                return show(ui, present, ctx);
            }
            if (command == PN_SETUI_BLE_LEARN_DISCARD_OK || command == PN_SETUI_BACK) {
                u->ble_discard_modal = false;
                u->screen = SCREEN_WIFI;
                u->net_tab = 1u;
                ui->request = PN_SETUI_BLE_LEARN_DISCARD_OK;
                return show(ui, present, ctx);
            }
            return PN_EMPTY;
        }
        if (command == PN_SETUI_BACK) {
            if (u->ble.learn.phase != PN_BT_LEARN_OFF && u->ble.learn.phase != PN_BT_LEARN_SAVE &&
                u->ble.learn.draft.count > 0u) {
                u->ble_discard_modal = true;
                return show(ui, present, ctx);
            }
            u->screen = SCREEN_WIFI;
            u->net_tab = 1u;
            ui->request = PN_SETUI_BLE_LEARN_DISCARD_OK;
            return show(ui, present, ctx);
        }
        if (command >= PN_SETUI_BLE_LEARN_OPT && command < PN_SETUI_BLE_LEARN_OPT + BLE_LEARN_OPT_COUNT) {
            memset(&u->ble_req, 0, sizeof(u->ble_req));
            u->ble_req.opt_action = ble_opt_actions[command - PN_SETUI_BLE_LEARN_OPT];
            ui->request = PN_SETUI_BLE_LEARN_OPT;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_LEARN_RETRY || command == PN_SETUI_BLE_LEARN_NEXT) {
            ui->request = command;
            return show(ui, present, ctx);
        }
        if (command == PN_SETUI_BLE_LEARN_DEFAULT) {
            u->ble_default_modal = true;
            return show(ui, present, ctx);
        }
        return PN_EMPTY;
    }
    return PN_EMPTY;
}
