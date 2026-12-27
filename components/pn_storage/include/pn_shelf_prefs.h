/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 书架外观的独立内部A/B记录。/ Separate internal A/B record of shelf appearance.
 */
#pragma once
#include "pn_journal.h"
/// 静态灰阶书架样式。/ Static grayscale shelf styles.
typedef enum {PN_SHELF_DEFAULT=0,PN_SHELF_MINIMAL,PN_SHELF_WOOD,PN_SHELF_SPINES,PN_SHELF_PAPER,PN_SHELF_STYLE_COUNT} pn_shelf_style_t;
/// 书脊相对默认值的差异，零即显示书名与描边。/ Spine differences from the default outlined title.
enum { PN_SPINE_HIDE=1, PN_SPINE_PLAIN=2, PN_SPINE_PANEL=4, PN_SPINE_NO_COVER=8 };
/// 低四位保留 v3 题字编码，位 4 仅在关闭封面时使用。/ Preserve the v3 title trits and use bit 4 only when covers are disabled.
enum { PN_SPINE_SLOT_NO_COVER=16 };
static inline uint8_t pn_spine_flags(uint8_t slot){return (((slot&3u)+3*((slot>>2)&3u))&7u) | ((slot&PN_SPINE_SLOT_NO_COVER)?PN_SPINE_NO_COVER:0);}
/// 封面开启时沿用原编码。/ Keep the original encoding while covers are enabled.
static inline uint8_t pn_spine_slot(uint8_t flags){uint8_t title=flags&7u;return (title+title/3) | ((flags&PN_SPINE_NO_COVER)?PN_SPINE_SLOT_NO_COVER:0);}
/// 书库排列方式。/ Library sort order.
typedef enum {PN_SHELF_SORT_NAME=0,PN_SHELF_SORT_ADDED,PN_SHELF_SORT_RECENT,PN_SHELF_SORT_COUNT} pn_shelf_sort_t;
typedef struct {
    uint8_t columns; ///< 每行3或4本 / Three or four books per row
    uint8_t style; ///< pn_shelf_style_t样式 / A pn_shelf_style_t style
    uint8_t tools_hidden; ///< 仅保留旧版工具栏偏好 / Preserve the legacy toolbar preference for downgrades
    uint8_t folder_hidden; ///< 书库标题开关，1 收起目录入口 / Library title switch: one hides the folder picker
    uint8_t landscape_appearance[PN_SHELF_STYLE_COUNT]; ///< 两个二位字段：继承、关闭、开启 / Two two-bit fields: inherit, off, on
} pn_shelf_prefs_t;
typedef struct {
    bool rounded; ///< 封面圆角 / Rounded cover corners
    bool title; ///< 封面下书名 / Title below the cover
} pn_shelf_appearance_t;
/// 解析横屏网格样式及两项覆盖。/ Resolve both overrides for a landscape grid style.
pn_shelf_appearance_t pn_shelf_appearance(unsigned style,uint8_t overrides);
/// 读取独立目录偏好，缺失时保持默认显示。/ Read the independent folder preference, defaulting to visible.
pn_status_t pn_shelf_folder_load(pn_media_t *,const pn_media_lease_t *,const char *root,pn_shelf_prefs_t *);
/// 保存目录显隐，保留书架密度与样式。/ Persist folder visibility while preserving shelf density and style.
pn_status_t pn_shelf_toggle_folder(pn_media_t *,const char *root,pn_shelf_prefs_t *);
/// 默认3列与默认风格。/ Default three columns and default style.
pn_shelf_prefs_t pn_shelf_prefs_default(void);
/// 绑定root下shelf.a/b，不建目录。/ Bind shelf.a/b under root without making directories.
pn_status_t pn_shelf_prefs_files(pn_journal_files_t *,pn_media_t *,const pn_media_lease_t *,const char *root,pn_journal_io_t *);
/// 无记录EMPTY，错误保留输出。/ EMPTY without a record; errors preserve output.
pn_status_t pn_shelf_prefs_load(const pn_journal_io_t *,pn_shelf_prefs_t *);
/// 保存合法外观；失败可能已提交。/ Save valid appearance; failures may have committed.
pn_status_t pn_shelf_prefs_save(const pn_journal_io_t *,const pn_shelf_prefs_t *);
/// 绑定root下shelf_sort.a/b，不建目录（独立于shelf.a/b以保持旧记录兼容）。/ Bind shelf_sort.a/b under root without creating directories (separate from shelf.a/b for legacy compatibility).
pn_status_t pn_shelf_sort_files(pn_journal_files_t *,pn_media_t *,const pn_media_lease_t *,const char *root,pn_journal_io_t *);
/// 读取排序方式；无记录EMPTY，错误保留输出。/ Load sort order; EMPTY without a record; errors preserve output.
pn_status_t pn_shelf_sort_load(const pn_journal_io_t *,pn_shelf_sort_t *);
/// 保存合法排序方式。/ Save a valid sort order.
pn_status_t pn_shelf_sort_save(const pn_journal_io_t *,pn_shelf_sort_t);
