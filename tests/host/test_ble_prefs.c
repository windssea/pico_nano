/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器紧凑 LittleFS A/B 持久化单测：4 槽 CRUD、PENDING/FORGET_PENDING 恢复、slot_gen 防串槽、成对 ble_maps0/1、CRC 回退、未知 schema 拒绝、不碰 NVS/PNGS。
 * English: Unit tests for compact LittleFS A/B BLE persistence: 4-slot CRUD, PENDING/FORGET_PENDING recovery, slot_gen isolation, paired ble_maps0/1, CRC fallback, unknown schema refusal, zero NVS/PNGS side effects.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_ble_prefs.h"
#include "pn_ble_turner.h"
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pn_bt_addr_t make_addr(uint8_t type, uint8_t b5) {
    pn_bt_addr_t a = {type, {0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, b5}};
    return a;
}

static bool dir_has_entry(const char *dir, const char *name) {
    DIR *d = opendir(dir);
    assert(d != NULL);
    struct dirent *ent;
    bool found = false;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, name) == 0) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

int main(void) {
    char root[] = "/tmp/pn-ble-prefs-XXXXXX";
    assert(mkdtemp(root) != NULL);

    pn_media_t media;
    pn_media_init(&media);
    assert(pn_media_attach(&media, 1u) == PN_OK);

    /* 1. 无记录时返回默认关闭且空槽，目录无 NVS/PNGS 副作用。/ Absent files yield disabled defaults without touching NVS/PNGS. */
    pn_bt_registry_t reg;
    assert(pn_ble_peers_load_dir(&media, root, &reg) == PN_OK);
    assert(!reg.wanted && reg.recent_slot == 0xFFu);
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        assert(reg.peers[i].state == PN_BT_PEER_EMPTY);
    }

    /* 2. 4 槽设备混合状态（ACTIVE / PENDING / FORGET_PENDING）与 UTF-8 名称往返。/ 4-slot CRUD with mixed states & UTF-8 names. */
    reg.wanted = true;
    reg.recent_slot = 0u;
    reg.peers[0].state = PN_BT_PEER_ACTIVE;
    reg.peers[0].addr = make_addr(1u, 0x11u);
    reg.peers[0].slot_gen = 1u;
    reg.peers[0].model = PN_BT_MODEL_FREE2;
    reg.peers[0].flags = PN_BT_PEER_FLAG_HID;
    snprintf(reg.peers[0].name, sizeof(reg.peers[0].name), "Free 2");

    reg.peers[1].state = PN_BT_PEER_PENDING;
    reg.peers[1].addr = make_addr(0u, 0x22u);
    reg.peers[1].slot_gen = 2u;
    reg.peers[1].model = PN_BT_MODEL_HBTR002_X;
    snprintf(reg.peers[1].name, sizeof(reg.peers[1].name), "翻页器二号");

    reg.peers[2].state = PN_BT_PEER_FORGET_PENDING;
    reg.peers[2].addr = make_addr(1u, 0x33u);
    reg.peers[2].slot_gen = 5u;
    reg.peers[2].model = PN_BT_MODEL_SMART1_E;
    snprintf(reg.peers[2].name, sizeof(reg.peers[2].name), "Smart 1-E");

    reg.peers[3].state = PN_BT_PEER_ACTIVE;
    reg.peers[3].addr = make_addr(1u, 0x44u);
    reg.peers[3].slot_gen = 9u;
    reg.peers[3].model = PN_BT_MODEL_FREE3_R;
    reg.peers[3].flags = PN_BT_PEER_FLAG_HID | PN_BT_PEER_FLAG_STANDBY;
    snprintf(reg.peers[3].name, sizeof(reg.peers[3].name), "Free3-R");

    assert(pn_ble_peers_save_dir(&media, root, &reg) == PN_OK);

    pn_bt_registry_t loaded;
    assert(pn_ble_peers_load_dir(&media, root, &loaded) == PN_OK);
    assert(loaded.wanted && loaded.recent_slot == 0u);
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        assert(loaded.peers[i].state == reg.peers[i].state);
        assert(pn_bt_addr_eq(&loaded.peers[i].addr, &reg.peers[i].addr));
        assert(loaded.peers[i].slot_gen == reg.peers[i].slot_gen);
        assert(loaded.peers[i].model == reg.peers[i].model);
        assert(loaded.peers[i].flags == reg.peers[i].flags);
        assert(strcmp(loaded.peers[i].name, reg.peers[i].name) == 0);
    }

    /* 3. 成对 ble_maps0（槽 0/1）与 ble_maps1（槽 2/3）互不覆盖，且严格核对 identity + slot_gen。
     * Paired ble_maps0 (slots 0/1) & ble_maps1 (slots 2/3) preserve siblings and enforce identity + slot_gen. */
    pn_bt_peer_map_t m0 = {0}, m1 = {0}, m3 = {0}, out_map = {0};
    m0.addr = reg.peers[0].addr;
    m0.slot_gen = 1u;
    m0.count = 2u;
    m0.entries[0] = (pn_bt_learn_entry_t){
        .action = PN_BT_ACT_PREVIOUS, .report_id = 1u, .channel_kind = PN_BT_CH_VENDOR_INPUT,
        .frame_len = 16u, .frame = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F}
    };
    m0.entries[1] = (pn_bt_learn_entry_t){
        .action = PN_BT_ACT_DISABLED, .report_id = 1u, .channel_kind = PN_BT_CH_VENDOR_INPUT,
        .frame_len = 3u, .frame = {0x00, 0x00, 0x01}
    };

    m1.addr = reg.peers[1].addr;
    m1.slot_gen = 2u;
    m1.count = 1u;
    m1.entries[0] = (pn_bt_learn_entry_t){
        .action = PN_BT_ACT_NEXT, .report_id = 2u, .channel_kind = PN_BT_CH_REPORT_KEYBOARD,
        .frame_len = 8u, .frame = {0, 0, 0x4E, 0, 0, 0, 0, 0}
    };

    m3.addr = reg.peers[3].addr;
    m3.slot_gen = 9u;
    m3.count = 1u;
    m3.entries[0] = (pn_bt_learn_entry_t){
        .action = PN_BT_ACT_LOCK, .report_id = 1u, .channel_kind = PN_BT_CH_VENDOR_INPUT,
        .frame_len = 3u, .frame = {0x00, 0x00, 0x01}
    };

    assert(pn_ble_peer_map_save_dir(&media, root, 0u, &m0) == PN_OK);
    assert(pn_ble_peer_map_save_dir(&media, root, 1u, &m1) == PN_OK);
    assert(pn_ble_peer_map_save_dir(&media, root, 3u, &m3) == PN_OK);

    assert(pn_ble_peer_map_load_dir(&media, root, 0u, &m0.addr, 1u, &out_map) == PN_OK);
    assert(out_map.count == 2u && out_map.entries[0].action == PN_BT_ACT_PREVIOUS && out_map.entries[0].frame_len == 16u);
    assert(out_map.entries[0].frame[15] == 0x1Fu && out_map.entries[1].action == PN_BT_ACT_DISABLED);

    /* 同对另一槽 m1 完好保留，slot_gen 变更或地址不匹配必须返回 PN_EMPTY（防串槽）。/ Sibling preserved; stale slot_gen or wrong addr returns PN_EMPTY. */
    assert(pn_ble_peer_map_load_dir(&media, root, 1u, &m1.addr, 2u, &out_map) == PN_OK && out_map.count == 1u);
    assert(pn_ble_peer_map_load_dir(&media, root, 0u, &m0.addr, 2u, &out_map) == PN_EMPTY);
    pn_bt_addr_t other = make_addr(1u, 0x99u);
    assert(pn_ble_peer_map_load_dir(&media, root, 0u, &other, 1u, &out_map) == PN_EMPTY);

    /* 清除槽 0 映射，不影响同文件的槽 1。/ Clearing slot 0 leaves sibling slot 1 intact. */
    assert(pn_ble_peer_map_clear_dir(&media, root, 0u) == PN_OK);
    assert(pn_ble_peer_map_load_dir(&media, root, 0u, &m0.addr, 1u, &out_map) == PN_EMPTY);
    assert(pn_ble_peer_map_load_dir(&media, root, 1u, &m1.addr, 2u, &out_map) == PN_OK && out_map.entries[0].action == PN_BT_ACT_NEXT);
    assert(pn_ble_peer_map_load_dir(&media, root, 3u, &m3.addr, 9u, &out_map) == PN_OK && out_map.entries[0].action == PN_BT_ACT_LOCK);

    /* 4. 损坏主槽文件（CRC 错）时自动回退到健康 A/B 备份槽。/ Corrupt active A/B file falls back to previous healthy slot. */
    reg.wanted = false;
    assert(pn_ble_peers_save_dir(&media, root, &reg) == PN_OK);
    pn_media_lease_t lease;
    assert(pn_media_acquire(&media, PN_MEDIA_WRITE, &lease) == PN_OK);
    pn_journal_files_t files;
    pn_journal_io_t io;
    assert(pn_ble_peers_files(&files, &media, &lease, root, &io) == PN_OK);
    FILE *bad = fopen(files.paths[1], "r+b");
    assert(bad != NULL && fseek(bad, -1, SEEK_END) == 0);
    int b = fgetc(bad);
    assert(b >= 0 && fseek(bad, -1, SEEK_END) == 0 && fputc(b ^ 0xFF, bad) >= 0 && fclose(bad) == 0);
    assert(pn_ble_peers_load(&io, &loaded) == PN_OK && loaded.wanted == true);

    /* 5. 未知未来 schema 版本：读返回 PN_UNSUPPORTED 且不改输出，写拒绝静默覆盖。/ Unknown future schema refuses load mutation and save overwrite. */
    uint8_t future[16] = {'P', 'N', 'B', 'P', 99u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    assert(pn_journal_save(&io, future, sizeof(future)) == PN_OK);
    pn_bt_registry_t guard = loaded;
    assert(pn_ble_peers_load(&io, &guard) == PN_UNSUPPORTED);
    assert(guard.wanted == loaded.wanted && guard.recent_slot == loaded.recent_slot);
    assert(pn_ble_peers_save(&io, &reg) == PN_UNSUPPORTED);
    assert(pn_media_release(&media, &lease) == PN_OK);

    /* 6. 同样验证 ble_maps 未来 schema 拒绝覆盖。/ Verify ble_maps also refuses overwriting future schema. */
    assert(pn_media_acquire(&media, PN_MEDIA_WRITE, &lease) == PN_OK);
    pn_journal_files_t mfiles;
    pn_journal_io_t mio;
    assert(pn_ble_maps_files(&mfiles, &media, &lease, root, 0u, &mio) == PN_OK);
    uint8_t mfuture[16] = {'P', 'N', 'B', 'M', 99u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    assert(pn_journal_save(&mio, mfuture, sizeof(mfuture)) == PN_OK);
    assert(pn_media_release(&media, &lease) == PN_OK);
    assert(pn_ble_peer_map_load_dir(&media, root, 1u, &m1.addr, 2u, &out_map) == PN_UNSUPPORTED);
    assert(pn_ble_peer_map_save_dir(&media, root, 1u, &m1) == PN_UNSUPPORTED);
    assert(pn_ble_peer_map_clear_dir(&media, root, 1u) == PN_UNSUPPORTED);

    /* 7. 验证目录仅含 ble_peers / ble_maps0 / ble_maps1，绝不污染 gestures (PNGS) 或 network。/ Only BLE journal files created; no PNGS/network contamination. */
    assert(dir_has_entry(root, "ble_peers.a") || dir_has_entry(root, "ble_peers.b"));
    assert(dir_has_entry(root, "ble_maps0.a") || dir_has_entry(root, "ble_maps0.b"));
    assert(dir_has_entry(root, "ble_maps1.a") || dir_has_entry(root, "ble_maps1.b"));
    assert(!dir_has_entry(root, "gestures.a") && !dir_has_entry(root, "gestures.b"));
    assert(!dir_has_entry(root, "network.a") && !dir_has_entry(root, "network.b"));

    puts("ble_prefs: 4-slot CRUD, paired maps, slot_gen anti-stale, CRC fallback, future-schema guard and isolation passed");
    return 0;
}
