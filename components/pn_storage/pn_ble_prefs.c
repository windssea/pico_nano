/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：蓝牙翻页器（务实 V1）紧凑 LittleFS A/B 持久化实现（ble_peers 与成对 ble_maps0/1）。
 * English: Compact LittleFS A/B journal codec for the Pragmatic V1 BLE page turner (ble_peers and paired ble_maps0/1).
 */
#include "pn_ble_prefs.h"
#include "pn_crc32.h"
#include <stdio.h>
#include <string.h>

#define PEERS_MAGIC "PNBP"
#define PEERS_VERSION 1u
#define PEERS_HEADER_BYTES 12u
#define PEER_SLOT_BYTES 48u
#define PEERS_PAYLOAD_BYTES (PEERS_HEADER_BYTES + PN_BT_MAX_PEERS * PEER_SLOT_BYTES + 4u)
_Static_assert(PEERS_PAYLOAD_BYTES == 208u, "ble_peers payload layout changed");
_Static_assert(PEERS_PAYLOAD_BYTES <= PN_JOURNAL_PAYLOAD_MAX, "ble_peers exceeds PN_JOURNAL_PAYLOAD_MAX");

#define MAPS_MAGIC "PNBM"
#define MAPS_VERSION 1u
#define MAPS_HEADER_BYTES 8u
#define MAP_ENTRY_BYTES 20u
#define MAP_PEER_HEADER_BYTES 16u
#define MAP_PEER_BYTES (MAP_PEER_HEADER_BYTES + PN_BT_LEARN_SLOTS * MAP_ENTRY_BYTES)
#define MAPS_PER_PAIR 2u
#define MAPS_PAYLOAD_BYTES (MAPS_HEADER_BYTES + MAPS_PER_PAIR * MAP_PEER_BYTES + 4u)
_Static_assert(MAP_PEER_BYTES == 96u, "ble_map peer record layout changed");
_Static_assert(MAPS_PAYLOAD_BYTES == 204u, "ble_maps payload layout changed");
_Static_assert(MAPS_PAYLOAD_BYTES <= PN_JOURNAL_PAYLOAD_MAX, "ble_maps exceeds PN_JOURNAL_PAYLOAD_MAX");

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool addr_nonzero(const pn_bt_addr_t *a) {
    for (unsigned i = 0; i < PN_BT_ADDR_LEN; i++) {
        if (a->val[i] != 0u) {
            return true;
        }
    }
    return false;
}

static bool valid_peer_slot(const pn_bt_peer_t *p) {
    if ((unsigned)p->state > PN_BT_PEER_FORGET_PENDING) {
        return false;
    }
    if ((unsigned)p->model > PN_BT_MODEL_YUEXINGTONG) {
        return false;
    }
    if ((p->flags & ~(PN_BT_PEER_FLAG_HID | PN_BT_PEER_FLAG_STANDBY)) != 0u) {
        return false;
    }
    if (p->state != PN_BT_PEER_EMPTY) {
        if (p->addr.type > 3u || !addr_nonzero(&p->addr)) {
            return false;
        }
    }
    return true;
}

static bool valid_map_record(const pn_bt_peer_map_t *m) {
    if (m->count > PN_BT_LEARN_SLOTS) {
        return false;
    }
    if (m->count > 0u && (m->addr.type > 3u || !addr_nonzero(&m->addr))) {
        return false;
    }
    for (uint8_t i = 0; i < m->count; i++) {
        const pn_bt_learn_entry_t *e = &m->entries[i];
        if ((unsigned)e->action > PN_BT_ACT_NEXT_CHAPTER || e->channel_kind > 4u ||
            e->frame_len == 0u || e->frame_len > PN_BT_FRAME_MAX) {
            return false;
        }
    }
    return true;
}

pn_bt_registry_t pn_ble_registry_default(void) {
    pn_bt_registry_t reg;
    memset(&reg, 0, sizeof(reg));
    reg.wanted = false;
    reg.recent_slot = 0xFFu;
    return reg;
}

pn_status_t pn_ble_peers_files(pn_journal_files_t *files, pn_media_t *media,
                               const pn_media_lease_t *lease, const char *dir, pn_journal_io_t *io) {
    if (!files || !media || !lease || !dir || !*dir || !io) {
        return PN_INVALID;
    }
    char a[PN_JOURNAL_PATH_MAX], b[PN_JOURNAL_PATH_MAX];
    int na = snprintf(a, sizeof(a), "%s/ble_peers.a", dir);
    int nb = snprintf(b, sizeof(b), "%s/ble_peers.b", dir);
    if (na < 0 || (size_t)na >= sizeof(a) || nb < 0 || (size_t)nb >= sizeof(b)) {
        return PN_LIMIT;
    }
    return pn_journal_files_init(files, media, lease, a, b, io);
}

pn_status_t pn_ble_peers_load(const pn_journal_io_t *io, pn_bt_registry_t *out) {
    if (!io || !out) {
        return PN_INVALID;
    }
    pn_record_t r;
    memset(&r, 0, sizeof(r));
    pn_status_t s = pn_journal_load(io, &r);
    if (s != PN_OK) {
        return s;
    }
    if (r.size < 5u || memcmp(r.payload, PEERS_MAGIC, 4u) != 0) {
        return PN_CORRUPT;
    }
    if (r.payload[4] != PEERS_VERSION) {
        return PN_UNSUPPORTED;
    }
    if (r.size != PEERS_PAYLOAD_BYTES) {
        return PN_CORRUPT;
    }
    uint32_t expected_crc = pn_crc32_update(0u, r.payload, PEERS_PAYLOAD_BYTES - 4u);
    if (get32(r.payload + PEERS_PAYLOAD_BYTES - 4u) != expected_crc) {
        return PN_CORRUPT;
    }
    if ((r.payload[5] & ~0x01u) != 0u) {
        return PN_CORRUPT;
    }
    uint8_t recent = r.payload[6];
    if (recent != 0xFFu && recent >= PN_BT_MAX_PEERS) {
        return PN_CORRUPT;
    }
    pn_bt_registry_t parsed = pn_ble_registry_default();
    parsed.wanted = (r.payload[5] & 0x01u) != 0u;
    parsed.recent_slot = recent;
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        const uint8_t *slot = r.payload + PEERS_HEADER_BYTES + i * PEER_SLOT_BYTES;
        pn_bt_peer_t *p = &parsed.peers[i];
        p->state = (pn_bt_peer_state_t)slot[0];
        p->addr.type = slot[1];
        memcpy(p->addr.val, slot + 2, PN_BT_ADDR_LEN);
        p->slot_gen = get32(slot + 8);
        p->model = (pn_bt_model_t)slot[12];
        p->flags = slot[13];
        uint8_t nlen = slot[14];
        if (nlen >= PN_BT_NAME_MAX) {
            return PN_CORRUPT;
        }
        memcpy(p->name, slot + 16, nlen);
        p->name[nlen] = '\0';
        if (!valid_peer_slot(p)) {
            return PN_CORRUPT;
        }
    }
    *out = parsed;
    return PN_OK;
}

pn_status_t pn_ble_peers_save(const pn_journal_io_t *io, const pn_bt_registry_t *reg) {
    if (!io || !reg) {
        return PN_INVALID;
    }
    if (reg->recent_slot != 0xFFu && reg->recent_slot >= PN_BT_MAX_PEERS) {
        return PN_INVALID;
    }
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        if (!valid_peer_slot(&reg->peers[i])) {
            return PN_INVALID;
        }
    }
    /* 拒绝覆盖未知未来版本日志。/ Refuse to overwrite an unknown future schema. */
    pn_bt_registry_t probe;
    pn_status_t cur = pn_ble_peers_load(io, &probe);
    if (cur == PN_UNSUPPORTED) {
        return PN_UNSUPPORTED;
    }
    uint8_t buf[PEERS_PAYLOAD_BYTES];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, PEERS_MAGIC, 4u);
    buf[4] = PEERS_VERSION;
    buf[5] = reg->wanted ? 0x01u : 0x00u;
    buf[6] = reg->recent_slot;
    for (unsigned i = 0; i < PN_BT_MAX_PEERS; i++) {
        uint8_t *slot = buf + PEERS_HEADER_BYTES + i * PEER_SLOT_BYTES;
        const pn_bt_peer_t *p = &reg->peers[i];
        slot[0] = (uint8_t)p->state;
        slot[1] = p->addr.type;
        memcpy(slot + 2, p->addr.val, PN_BT_ADDR_LEN);
        put32(slot + 8, p->slot_gen);
        slot[12] = (uint8_t)p->model;
        slot[13] = p->flags;
        size_t nlen = 0u;
        while (nlen < PN_BT_NAME_MAX - 1u && p->name[nlen] != '\0') {
            nlen++;
        }
        slot[14] = (uint8_t)nlen;
        if (nlen > 0u) {
            memcpy(slot + 16, p->name, nlen);
        }
    }
    put32(buf + PEERS_PAYLOAD_BYTES - 4u, pn_crc32_update(0u, buf, PEERS_PAYLOAD_BYTES - 4u));
    return pn_journal_save(io, buf, sizeof(buf));
}

pn_status_t pn_ble_peers_load_dir(pn_media_t *media, const char *dir, pn_bt_registry_t *out) {
    if (!out) {
        return PN_INVALID;
    }
    if (!media || !dir || !*dir) {
        *out = pn_ble_registry_default();
        return PN_OK;
    }
    pn_media_lease_t lease;
    memset(&lease, 0, sizeof(lease));
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_READ, &lease);
    if (s != PN_OK) {
        return s;
    }
    pn_journal_files_t files;
    pn_journal_io_t io;
    s = pn_ble_peers_files(&files, media, &lease, dir, &io);
    if (s == PN_OK) {
        s = pn_ble_peers_load(&io, out);
        if (s == PN_EMPTY) {
            *out = pn_ble_registry_default();
            s = PN_OK;
        }
    }
    (void)pn_media_release(media, &lease);
    return s;
}

pn_status_t pn_ble_peers_save_dir(pn_media_t *media, const char *dir, const pn_bt_registry_t *reg) {
    if (!media || !dir || !*dir || !reg) {
        return PN_INVALID;
    }
    pn_media_lease_t lease;
    memset(&lease, 0, sizeof(lease));
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_WRITE, &lease);
    if (s != PN_OK) {
        return s;
    }
    pn_journal_files_t files;
    pn_journal_io_t io;
    s = pn_ble_peers_files(&files, media, &lease, dir, &io);
    if (s == PN_OK) {
        s = pn_ble_peers_save(&io, reg);
    }
    (void)pn_media_release(media, &lease);
    return s;
}

pn_status_t pn_ble_maps_files(pn_journal_files_t *files, pn_media_t *media,
                              const pn_media_lease_t *lease, const char *dir,
                              unsigned pair_index, pn_journal_io_t *io) {
    if (!files || !media || !lease || !dir || !*dir || !io || pair_index >= 2u) {
        return PN_INVALID;
    }
    char a[PN_JOURNAL_PATH_MAX], b[PN_JOURNAL_PATH_MAX];
    int na = snprintf(a, sizeof(a), "%s/ble_maps%u.a", dir, pair_index);
    int nb = snprintf(b, sizeof(b), "%s/ble_maps%u.b", dir, pair_index);
    if (na < 0 || (size_t)na >= sizeof(a) || nb < 0 || (size_t)nb >= sizeof(b)) {
        return PN_LIMIT;
    }
    return pn_journal_files_init(files, media, lease, a, b, io);
}

static pn_status_t load_map_pair(const pn_journal_io_t *io, unsigned pair_index,
                                 pn_bt_peer_map_t out[MAPS_PER_PAIR]) {
    pn_record_t r;
    memset(&r, 0, sizeof(r));
    pn_status_t s = pn_journal_load(io, &r);
    if (s != PN_OK) {
        return s;
    }
    if (r.size < 5u || memcmp(r.payload, MAPS_MAGIC, 4u) != 0) {
        return PN_CORRUPT;
    }
    if (r.payload[4] != MAPS_VERSION) {
        return PN_UNSUPPORTED;
    }
    if (r.size != MAPS_PAYLOAD_BYTES || r.payload[5] != (uint8_t)pair_index) {
        return PN_CORRUPT;
    }
    uint32_t expected_crc = pn_crc32_update(0u, r.payload, MAPS_PAYLOAD_BYTES - 4u);
    if (get32(r.payload + MAPS_PAYLOAD_BYTES - 4u) != expected_crc) {
        return PN_CORRUPT;
    }
    pn_bt_peer_map_t parsed[MAPS_PER_PAIR];
    memset(parsed, 0, sizeof(parsed));
    for (unsigned i = 0; i < MAPS_PER_PAIR; i++) {
        const uint8_t *rec = r.payload + MAPS_HEADER_BYTES + i * MAP_PEER_BYTES;
        pn_bt_peer_map_t *m = &parsed[i];
        m->addr.type = rec[0];
        memcpy(m->addr.val, rec + 1, PN_BT_ADDR_LEN);
        m->count = rec[7];
        m->slot_gen = get32(rec + 8);
        for (unsigned j = 0; j < PN_BT_LEARN_SLOTS; j++) {
            const uint8_t *eb = rec + MAP_PEER_HEADER_BYTES + j * MAP_ENTRY_BYTES;
            pn_bt_learn_entry_t *e = &m->entries[j];
            e->action = (pn_bt_action_t)eb[0];
            e->report_id = eb[1];
            e->channel_kind = eb[2];
            e->frame_len = eb[3];
            if (e->frame_len > PN_BT_FRAME_MAX) {
                return PN_CORRUPT;
            }
            memcpy(e->frame, eb + 4, PN_BT_FRAME_MAX);
        }
        if (!valid_map_record(m)) {
            return PN_CORRUPT;
        }
    }
    out[0] = parsed[0];
    out[1] = parsed[1];
    return PN_OK;
}

static pn_status_t save_map_pair(const pn_journal_io_t *io, unsigned pair_index,
                                 const pn_bt_peer_map_t pair[MAPS_PER_PAIR]) {
    if (!valid_map_record(&pair[0]) || !valid_map_record(&pair[1])) {
        return PN_INVALID;
    }
    uint8_t buf[MAPS_PAYLOAD_BYTES];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, MAPS_MAGIC, 4u);
    buf[4] = MAPS_VERSION;
    buf[5] = (uint8_t)pair_index;
    for (unsigned i = 0; i < MAPS_PER_PAIR; i++) {
        uint8_t *rec = buf + MAPS_HEADER_BYTES + i * MAP_PEER_BYTES;
        const pn_bt_peer_map_t *m = &pair[i];
        rec[0] = m->addr.type;
        memcpy(rec + 1, m->addr.val, PN_BT_ADDR_LEN);
        rec[7] = m->count;
        put32(rec + 8, m->slot_gen);
        for (unsigned j = 0; j < m->count && j < PN_BT_LEARN_SLOTS; j++) {
            uint8_t *eb = rec + MAP_PEER_HEADER_BYTES + j * MAP_ENTRY_BYTES;
            const pn_bt_learn_entry_t *e = &m->entries[j];
            eb[0] = (uint8_t)e->action;
            eb[1] = e->report_id;
            eb[2] = e->channel_kind;
            eb[3] = e->frame_len;
            memcpy(eb + 4, e->frame, e->frame_len);
        }
    }
    put32(buf + MAPS_PAYLOAD_BYTES - 4u, pn_crc32_update(0u, buf, MAPS_PAYLOAD_BYTES - 4u));
    return pn_journal_save(io, buf, sizeof(buf));
}

pn_status_t pn_ble_peer_map_load_dir(pn_media_t *media, const char *dir, uint8_t slot,
                                     const pn_bt_addr_t *expected_addr, uint32_t expected_slot_gen,
                                     pn_bt_peer_map_t *out) {
    if (!out || slot >= PN_BT_MAX_PEERS || !expected_addr) {
        return PN_INVALID;
    }
    if (!media || !dir || !*dir) {
        return PN_EMPTY;
    }
    unsigned pair_index = (unsigned)(slot / MAPS_PER_PAIR);
    unsigned lane = (unsigned)(slot % MAPS_PER_PAIR);
    pn_media_lease_t lease;
    memset(&lease, 0, sizeof(lease));
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_READ, &lease);
    if (s != PN_OK) {
        return s;
    }
    pn_journal_files_t files;
    pn_journal_io_t io;
    pn_bt_peer_map_t pair[MAPS_PER_PAIR];
    memset(pair, 0, sizeof(pair));
    s = pn_ble_maps_files(&files, media, &lease, dir, pair_index, &io);
    if (s == PN_OK) {
        s = load_map_pair(&io, pair_index, pair);
    }
    (void)pn_media_release(media, &lease);
    if (s != PN_OK) {
        return s;
    }
    const pn_bt_peer_map_t *m = &pair[lane];
    if (m->count == 0u || m->addr.type != expected_addr->type ||
        memcmp(m->addr.val, expected_addr->val, PN_BT_ADDR_LEN) != 0 ||
        m->slot_gen != expected_slot_gen) {
        return PN_EMPTY;
    }
    *out = *m;
    return PN_OK;
}

pn_status_t pn_ble_peer_map_save_dir(pn_media_t *media, const char *dir, uint8_t slot,
                                     const pn_bt_peer_map_t *map) {
    if (!media || !dir || !*dir || slot >= PN_BT_MAX_PEERS || !map || !valid_map_record(map)) {
        return PN_INVALID;
    }
    unsigned pair_index = (unsigned)(slot / MAPS_PER_PAIR);
    unsigned lane = (unsigned)(slot % MAPS_PER_PAIR);
    pn_media_lease_t lease;
    memset(&lease, 0, sizeof(lease));
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_WRITE, &lease);
    if (s != PN_OK) {
        return s;
    }
    pn_journal_files_t files;
    pn_journal_io_t io;
    pn_bt_peer_map_t pair[MAPS_PER_PAIR];
    memset(pair, 0, sizeof(pair));
    s = pn_ble_maps_files(&files, media, &lease, dir, pair_index, &io);
    if (s == PN_OK) {
        pn_status_t loaded = load_map_pair(&io, pair_index, pair);
        if (loaded == PN_UNSUPPORTED) {
            s = PN_UNSUPPORTED;
        } else {
            if (loaded != PN_OK) {
                memset(pair, 0, sizeof(pair));
            }
            pair[lane] = *map;
            s = save_map_pair(&io, pair_index, pair);
        }
    }
    (void)pn_media_release(media, &lease);
    return s;
}

pn_status_t pn_ble_peer_map_clear_dir(pn_media_t *media, const char *dir, uint8_t slot) {
    if (!media || !dir || !*dir || slot >= PN_BT_MAX_PEERS) {
        return PN_INVALID;
    }
    pn_bt_peer_map_t empty;
    memset(&empty, 0, sizeof(empty));
    return pn_ble_peer_map_save_dir(media, dir, slot, &empty);
}
