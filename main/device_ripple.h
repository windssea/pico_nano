/* SPDX-License-Identifier: Apache-2.0
 * 中文：水波纹翻页的板级端口：GL16或GC16按弧形等级错峰，每个驱动像素完整执行原相位序列；GL16波纹不驱动颜色未变的像素；复用驱动保持原样。
 * English: board port for ripple turns: GL16 or GC16 staggered by arc level, every driven pixel running its complete phase sequence; GL16 ripples skip unchanged pixels; reused drivers stay unchanged. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "epd_waveform.h"
#include "pn_ripple.h"
#include "pn_orientation.h"
/// 为本次平铺扫描选择四列实验策略。/ Apply four diagnostic policies to this armed flat scan.
void pn_device_ripple_lab_columns(pn_orientation_t orientation,unsigned rotation,bool full,bool tick,bool follow);
/// 本次首擦是否捕获到需当页轻补白的深墨像素。/ Whether this first erase captured deep-ink pixels needing same-turn follow push.
bool pn_device_ripple_follow_needed(void);
/// 正文当页轻补白借用的原厂 FOLLOW 相数：前 3 相白推 + 1 相归零保持，跳过余下 4 个冗余零相。
/// Borrowed factory FOLLOW phases for body follow push: 3 white pulses + 1 zero-hold frame, skipping 4 redundant zero phases.
#define PN_DEVICE_FOLLOW_BODY_PHASES 4u
/// 首擦成功后切到同一事务的原厂 DU，结束时仍须调用 end。/ Switch to factory DU after successful erase, then end the same transaction.
bool pn_device_ripple_follow_begin(void);
/// 正文直接当页轻补白：单遍从候选位图填充差分缓冲与脏行标记，并借用原厂 FOLLOW 前 4 相只读波形（不改原表）。
/// Direct body same-turn follow push: populate difference_fb and dirty_lines in one pass from push_pending and borrow a 4-phase read-only view of E0470_FOLLOW_WAVEFORM without modifying vendor tables.
bool pn_device_ripple_follow_prepare(const EpdWaveform *original,uint8_t *difference,bool *dirty_lines,uint8_t *dirty_columns,const EpdWaveform **waveform);
/// 实验室旧入口，等价于 pn_device_ripple_follow_begin。/ Legacy lab alias for pn_device_ripple_follow_begin.
bool pn_device_ripple_lab_follow_begin(void);
/// 正文使用推荐、全白或自适应。/ Recommended, full or adaptive reading push.
void pn_device_ripple_body_push(unsigned policy);
/// 深墨页后的正文首翻：保留原厂首擦，同事务追加原厂 FOLLOW 轻补白（+3W）。/ First prose turn after deep-ink write: keep factory erase and append a light +3W factory FOLLOW pass.
void pn_device_ripple_body_follow(void);

/// 相邻等级起步间隔（相）。/ Start offset between adjacent levels, in phases.
#define PN_DEVICE_RIPPLE_STEP 1
/// 原表最大相数。/ Maximum original phases.
#define PN_DEVICE_RIPPLE_MAX_PHASES 64

/// 与epdiy构表/查表函数同签名。/ Same signatures as the epdiy LUT build/lookup functions.
typedef void (*pn_ripple_build_fn)(uint8_t *lut,const EpdWaveformPhases *phases,int frame);
typedef void (*pn_ripple_lookup_fn)(const uint32_t *line,uint8_t *out,const uint8_t *lut,uint32_t width);

/// 普通差分扫描每四个像素打包一字节，使用原驱动的 256 项 32 位动作表。
/// Pack four differential pixels per byte using the driver's 256-entry 32-bit action table.
void pn_device_pack_line(const uint32_t *line,uint8_t *out,const uint8_t *lut,uint32_t width);

/// 调用方提供 15/8/1 张 1 KiB 片内表与两方向行段。/ Caller provides 15/8/1 internal 1 KiB LUTs and per-direction row runs.
typedef struct {
    uint32_t (*tables)[256]; ///< 片内对齐表 / Aligned internal LUTs
    unsigned table_capacity; ///< 可用表数 1/8/15 / Available tables, 1/8/15
    pn_ripple_row_t *rows[2]; ///< [0]下一页、[1]上一页，各684行 / [0] next, [1] previous, 684 rows each
    unsigned geometry[2]; ///< 缓存方向及形状 / Cached orientation and shape
    bool rows_ready[2]; ///< 行段表已生成 / Row runs generated
} pn_device_ripple_memory_t;

/// 扫描开始前冻结方向、差分缓冲与所选模式（MODE_GL16=5柔和、MODE_GC16=2清残影）的原相位表；返回专用波形。失败不改变任何驱动状态。
/// Freeze direction, difference buffer and the phases of the chosen mode (MODE_GL16=5 gentle, MODE_GC16=2 cleaning) before scanning, returning the dedicated waveform; failure changes no driver state.
bool pn_device_ripple_begin(pn_device_ripple_memory_t *memory,const EpdWaveform *original,int mode,bool reverse,const uint8_t *difference,const EpdWaveform **waveform);
/// 平铺只需一张表。白推还需显式指定正文或实验室策略。/ Flat needs one LUT. Pushes also require an explicit prose or lab policy.
bool pn_device_ripple_begin_ex(pn_device_ripple_memory_t *memory,const EpdWaveform *original,int mode,bool reverse,bool flat,bool white_push,const uint8_t *difference,const EpdWaveform **waveform);
/// 0 普通，1 增强弧形，2 扫描。扫描需十五张表。/ Default, enhanced arc or scan. Scan requires fifteen tables.
bool pn_device_ripple_begin_motion(unsigned motion,pn_device_ripple_memory_t *memory,const EpdWaveform *original,int mode,bool reverse,bool flat,bool white_push,const uint8_t *difference,const EpdWaveform **waveform);
/// 非水波纹显示前调用：把目标帧与已显示参考（同为板级4bpp布局）不同的像素记入残影账本。账本不完整时不做事。
/// Call before non-ripple draws: record pixels where the target differs from the shown reference (both board 4bpp layout) into the ghost ledger. No-op while the ledger is incomplete.
void pn_device_ripple_ghost_note(const uint8_t *target,const uint8_t *shown);
/// 驱动选表入口：活动且为同模式1ppB差分时换成分区函数，记住原函数对。/ Driver selection hook: while active for the same-mode 1ppB difference, substitute regional functions and remember the original pair.
bool pn_device_ripple_select(int mode,pn_ripple_build_fn *build,pn_ripple_lookup_fn *lookup);
/// 扫描及两生产者停止后结束；仅在确实选表且无错误行指针时true。/ End after the scan and both producers stop; true only if selection happened with no invalid row pointer.
bool pn_device_ripple_end(void);
/// 专用波形总拍数，供日志/测试。/ Total ticks of the dedicated waveform for logs and tests.
int pn_device_ripple_ticks(void);
/// 残影账本：柔和波纹记下每个变过色的像素；下一次清残影波纹只驱动本次变化及账上像素，其余（从未变过的留白）保持不动。
/// 失去参考时调用forget让下一次清理退回整页；整屏GC16之后调用clear清空账本。
/// Ghost ledger: gentle ripples record every pixel that changed color; the next cleaning ripple drives only this turn's changes and ledger pixels, holding the rest (never-touched margins).
/// When the reference is lost call forget to make the next clean a full page; call clear after a full-screen GC16.
void pn_device_ripple_ghost_forget(void);
/// 整屏GC16已清除全部残影，清空账本。/ A full-screen GC16 removed every ghost; empty the ledger.
void pn_device_ripple_ghost_clear(void);
/// 下一次清残影是否只驱动账上像素（测试/日志）。/ Whether the next clean drives only ledger pixels (tests/logs).
bool pn_device_ripple_ghost_selective(void);

/// 分配片内表并同步实际几何 / Allocate internal tables and select matching geometry
bool pn_device_ripple_allocate(pn_device_ripple_memory_t *,unsigned *,bool *,bool,void *(*)(size_t));
/// 限定物理区域增量维护 / Track only this physical rectangle
void pn_device_ripple_note_area(const uint8_t *,const uint8_t *,unsigned,unsigned,unsigned,unsigned);
/// 绑定候选用途，零为丢弃 / Bind pending scope, zero discards
void pn_device_ripple_scope(unsigned key);
/// 根据最终扫描结果收口 / Commit the final physical outcome
void pn_device_ripple_finish(bool success,bool clean);

/// 列表跟随只记录实际驱动像素 / Track only driven list pixels
void pn_device_ripple_note_follow(const uint8_t *difference);
