/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：屏幕方向与横屏偏好 A/B 事务持久化（PNDO 8 B / PNLS 24 B）。
 * English: A/B transactional persistence for display orientation (PNDO 8 B) and landscape preferences (PNLS 24 B).
 */
#include "pn_landscape_prefs.h"
#include <stdio.h>
#include <string.h>

#define ORIENT_BYTES 8u
#define ORIENT_VERSION 1u
#define LAND_BYTES 24u
#define LAND_VERSION 1u

static pn_landscape_prefs_t active_land_prefs;
static bool active_land_init;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static pn_status_t bind_pair(pn_journal_files_t *files, pn_media_t *media, const pn_media_lease_t *lease,
                             const char *root, const char *stem, pn_journal_io_t *io) {
    if (!files || !media || !lease || !root || !*root || !stem || !io) return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX], b[PN_JOURNAL_PATH_MAX];
    int na = snprintf(a, sizeof a, "%s/%s.a", root, stem);
    int nb = snprintf(b, sizeof b, "%s/%s.b", root, stem);
    if (na < 0 || nb < 0 || (size_t)na >= sizeof a || (size_t)nb >= sizeof b) return PN_LIMIT;
    return pn_journal_files_init(files, media, lease, a, b, io);
}

pn_status_t pn_display_orient_files(pn_journal_files_t *files, pn_media_t *media, const pn_media_lease_t *lease,
                                    const char *root, pn_journal_io_t *io) {
    return bind_pair(files, media, lease, root, "display_orient", io);
}

pn_status_t pn_display_orient_load(const pn_journal_io_t *io, pn_orientation_t *orient) {
    if (!io || !orient) return PN_INVALID;
    pn_record_t rec = {0};
    pn_status_t status = pn_journal_load(io, &rec);
    if (status != PN_OK) return status;
    if (rec.size != ORIENT_BYTES || memcmp(rec.payload, "PNDO", 4) != 0) return PN_CORRUPT;
    uint16_t ver = rd16(rec.payload + 4);
    if (ver != ORIENT_VERSION) return PN_UNSUPPORTED;
    if (rec.payload[6] >= PN_ORIENT_COUNT || rec.payload[7] != 0) return PN_CORRUPT;
    *orient = (pn_orientation_t)rec.payload[6];
    return PN_OK;
}

pn_status_t pn_display_orient_save(const pn_journal_io_t *io, pn_orientation_t orient) {
    if (!io || (unsigned)orient >= PN_ORIENT_COUNT) return PN_INVALID;
    pn_orientation_t existing = PN_ORIENT_PORTRAIT;
    pn_status_t check = pn_display_orient_load(io, &existing);
    if (check != PN_OK && check != PN_EMPTY) return check;
    uint8_t payload[ORIENT_BYTES] = {0};
    memcpy(payload, "PNDO", 4);
    wr16(payload + 4, ORIENT_VERSION);
    payload[6] = (uint8_t)orient;
    payload[7] = 0;
    return pn_journal_save(io, payload, sizeof payload);
}

pn_landscape_prefs_t pn_landscape_prefs_default(void) {
    return (pn_landscape_prefs_t){
        .columns = 1u,
        .divider_style = PN_LAND_DIVIDER_THIN,
        .vertical_flip_turn = 1u,
        .shelf_columns = 5u,
        .margin_top = PN_LAND_MARGIN_INHERIT,
        .margin_bottom = PN_LAND_MARGIN_INHERIT,
        .sbar_margin_top = PN_LAND_MARGIN_INHERIT,
        .sbar_margin_bot = PN_LAND_MARGIN_INHERIT,
        .gutter_px = PN_LAND_GUTTER_DEFAULT,
    };
}

static bool valid_land_margin(uint16_t v) {
    return v == PN_LAND_MARGIN_INHERIT || (v <= PN_LAND_MARGIN_MAX && (v & 1u) == 0u);
}

pn_status_t pn_landscape_prefs_validate(const pn_landscape_prefs_t *p) {
    if (!p) return PN_INVALID;
    if (p->columns > 1u || p->divider_style >= PN_LAND_DIVIDER_COUNT || p->vertical_flip_turn > 1u) return PN_INVALID;
    if (p->shelf_columns != 5u && p->shelf_columns != 6u) return PN_INVALID;
    if (!valid_land_margin(p->margin_top) || !valid_land_margin(p->margin_bottom)) return PN_INVALID;
    if (!valid_land_margin(p->sbar_margin_top) || !valid_land_margin(p->sbar_margin_bot)) return PN_INVALID;
    if (p->gutter_px < PN_LAND_GUTTER_MIN || p->gutter_px > PN_LAND_GUTTER_MAX || (p->gutter_px & 1u) != 0u) return PN_INVALID;
    return PN_OK;
}

pn_status_t pn_landscape_prefs_files(pn_journal_files_t *files, pn_media_t *media, const pn_media_lease_t *lease,
                                     const char *root, pn_journal_io_t *io) {
    return bind_pair(files, media, lease, root, "landscape_prefs", io);
}

pn_status_t pn_landscape_prefs_load(const pn_journal_io_t *io, pn_landscape_prefs_t *prefs) {
    if (!io || !prefs) return PN_INVALID;
    pn_record_t rec = {0};
    pn_status_t status = pn_journal_load(io, &rec);
    if (status != PN_OK) return status;
    const uint8_t *payload = rec.payload;
    if (rec.size != LAND_BYTES || memcmp(payload, "PNLS", 4) != 0) return PN_CORRUPT;
    uint16_t ver = rd16(payload + 4);
    if (ver != LAND_VERSION) return PN_UNSUPPORTED;
    if (payload[20] != 0 || payload[21] != 0 || payload[22] != 0 || payload[23] != 0) return PN_CORRUPT;
    pn_landscape_prefs_t out = {
        .columns = payload[6],
        .divider_style = payload[7],
        .vertical_flip_turn = payload[8],
        .shelf_columns = payload[9],
        .margin_top = rd16(payload + 10),
        .margin_bottom = rd16(payload + 12),
        .sbar_margin_top = rd16(payload + 14),
        .sbar_margin_bot = rd16(payload + 16),
        .gutter_px = rd16(payload + 18),
    };
    if (pn_landscape_prefs_validate(&out) != PN_OK) return PN_CORRUPT;
    *prefs = out;
    return PN_OK;
}

pn_status_t pn_landscape_prefs_save(const pn_journal_io_t *io, const pn_landscape_prefs_t *prefs) {
    if (!io || pn_landscape_prefs_validate(prefs) != PN_OK) return PN_INVALID;
    pn_landscape_prefs_t existing;
    pn_status_t check = pn_landscape_prefs_load(io, &existing);
    if (check != PN_OK && check != PN_EMPTY) return check;
    uint8_t payload[LAND_BYTES] = {0};
    memcpy(payload, "PNLS", 4);
    wr16(payload + 4, LAND_VERSION);
    payload[6] = prefs->columns;
    payload[7] = prefs->divider_style;
    payload[8] = prefs->vertical_flip_turn;
    payload[9] = prefs->shelf_columns;
    wr16(payload + 10, prefs->margin_top);
    wr16(payload + 12, prefs->margin_bottom);
    wr16(payload + 14, prefs->sbar_margin_top);
    wr16(payload + 16, prefs->sbar_margin_bot);
    wr16(payload + 18, prefs->gutter_px);
    return pn_journal_save(io, payload, sizeof payload);
}

pn_status_t pn_display_orient_load_dir(pn_media_t *media, const char *root, pn_orientation_t *orient) {
    if (!media || !root || !*root || !orient) return PN_INVALID;
    pn_media_lease_t lease = {0};
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_READ, &lease);
    if (s != PN_OK) return s;
    pn_journal_files_t files; pn_journal_io_t io;
    s = pn_display_orient_files(&files, media, &lease, root, &io);
    if (s == PN_OK) s = pn_display_orient_load(&io, orient);
    (void)pn_media_release(media, &lease);
    return s;
}

pn_status_t pn_display_orient_save_dir(pn_media_t *media, const char *root, pn_orientation_t orient) {
    if (!media || !root || !*root || (unsigned)orient >= PN_ORIENT_COUNT) return PN_INVALID;
    pn_media_lease_t lease = {0};
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_WRITE, &lease);
    if (s != PN_OK) return s;
    pn_journal_files_t files; pn_journal_io_t io;
    s = pn_display_orient_files(&files, media, &lease, root, &io);
    if (s == PN_OK) s = pn_display_orient_save(&io, orient);
    (void)pn_media_release(media, &lease);
    return s;
}

pn_status_t pn_landscape_prefs_load_dir(pn_media_t *media, const char *root, pn_landscape_prefs_t *prefs) {
    if (!media || !root || !*root || !prefs) return PN_INVALID;
    pn_media_lease_t lease = {0};
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_READ, &lease);
    if (s != PN_OK) return s;
    pn_journal_files_t files; pn_journal_io_t io;
    s = pn_landscape_prefs_files(&files, media, &lease, root, &io);
    if (s == PN_OK) s = pn_landscape_prefs_load(&io, prefs);
    (void)pn_media_release(media, &lease);
    return s;
}

pn_status_t pn_landscape_prefs_save_dir(pn_media_t *media, const char *root, const pn_landscape_prefs_t *prefs) {
    if (!media || !root || !*root || pn_landscape_prefs_validate(prefs) != PN_OK) return PN_INVALID;
    pn_media_lease_t lease = {0};
    pn_status_t s = pn_media_acquire(media, PN_MEDIA_WRITE, &lease);
    if (s != PN_OK) return s;
    pn_journal_files_t files; pn_journal_io_t io;
    s = pn_landscape_prefs_files(&files, media, &lease, root, &io);
    if (s == PN_OK) s = pn_landscape_prefs_save(&io, prefs);
    (void)pn_media_release(media, &lease);
    return s;
}

void pn_landscape_prefs_set_active(const pn_landscape_prefs_t *prefs) {
    if (prefs && pn_landscape_prefs_validate(prefs) == PN_OK) {
        active_land_prefs = *prefs;
        active_land_init = true;
    } else {
        active_land_prefs = pn_landscape_prefs_default();
        active_land_init = true;
    }
}

pn_landscape_prefs_t pn_landscape_prefs_active(void) {
    if (!active_land_init) {
        active_land_prefs = pn_landscape_prefs_default();
        active_land_init = true;
    }
    return active_land_prefs;
}
