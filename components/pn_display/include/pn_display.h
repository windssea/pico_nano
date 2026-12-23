/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：有限缓冲显示任务的公共契约，不执行扫描或波形操作。
 * English: bounded display-job contracts without scanning or waveform operations.
 *
 * 冻结：服务owner串行仲裁；扫描缓冲在完成前不得修改或复用。
 * Frozen: service-owner arbitration; never modify or reuse scanning buffers before completion.
 */
#pragma once
#include "pn_types.h"
#include "pn_frame.h"
#define PN_DISPLAY_MAX_BUFFERS 3

/// 临时实验参数，不持久化 / Transient experiment parameters, never persisted
typedef enum {
    PN_LAB_FACTOR,PN_LAB_FULL, ///< 双因子与全覆盖 / Factorial and full coverage
    PN_LAB_FOLLOW_GC,PN_LAB_FOLLOW_48, ///< 当页轻补白，GC 底或 48 相写入 / Same-page push over GC or 48-phase writing
    PN_LAB_TICK_OFF,PN_LAB_TICK_ON, ///< 原厂白拍 / Factory white tick
    PN_LAB_WRITE37,PN_LAB_WRITE48, ///< 写入对照 / Writing control
    PN_LAB_ERASE37,PN_LAB_ERASE48, ///< 擦除对照 / Erasure control
    PN_LAB_GROUP_COUNT ///< 试验组数量 / Number of groups
} pn_lab_group_t;
/// 需要先铺白场再写底图的组 / Groups that write their seed after a white reset
static inline bool pn_lab_writes_seed(unsigned group){
    return group==PN_LAB_WRITE37 || group==PN_LAB_WRITE48 || group==PN_LAB_FOLLOW_48;
}
/// 首擦带当页补白的组 / Groups with an immediate follow-up on first erase
static inline bool pn_lab_uses_follow(unsigned group){
    return group==PN_LAB_FOLLOW_GC || group==PN_LAB_FOLLOW_48;
}

typedef enum {
    PN_REFRESH_GC16=0, ///< 清残影整刷 / Ghost-clearing full update
    PN_REFRESH_GL16, ///< 清晰页刷新 / Clear page update
    PN_REFRESH_DU, ///< 快速二值刷新 / Fast binary update
    PN_REFRESH_RIPPLE, ///< 下一页水波纹：GL16按弧形错峰、只驱动变化像素；只由翻页呈现产生，不进入调度队列 / Next-page ripple: GL16 staggered by arc driving changed pixels only; produced only by turn presentation, never queued
    PN_REFRESH_RIPPLE_REVERSE, ///< 上一页水波纹（镜像）/ Previous-page ripple (mirrored)
    PN_REFRESH_RIPPLE_CLEAN, ///< 定期清残影的下一页：原GC16按弧形错峰 / Next page on a cleaning turn: original GC16 staggered by arc
    PN_REFRESH_RIPPLE_CLEAN_REVERSE, ///< 定期清残影的上一页 / Previous page on a cleaning turn
    PN_REFRESH_EXIT_GC16, ///< 退出阅读/游戏时完整整屏GC16；控制层专用 / Full-screen original GC16 on reading/game exit; control-layer only
    PN_REFRESH_CRISP, ///< 高清无闪翻页：完整48相GL16平铺仅驱动变化像素+静默白推；只由翻页呈现产生 / Flash-free crisp turn: full 48-phase flat GL16 over changed pixels + white-push; produced only by turn presentation
    PN_REFRESH_FAST_TURN, ///< 极速翻页：8帧 FOLLOW 扫描；只由翻页呈现产生，周期清残影仍走GC16 / Fast turn: eight-frame FOLLOW; produced only by turn presentation, periodic cleans still use GC16
    PN_REFRESH_LAB_BASE=48, ///< 诊断请求保留在单字节内 / Keep diagnostic requests within one byte
    PN_REFRESH_LAB_END=PN_REFRESH_LAB_BASE+20*PN_LAB_GROUP_COUNT ///< 诊断请求上界（不含） / Exclusive diagnostic limit
} pn_refresh_t;
/// 顺序编码供同步呈现回调使用 / Ordered stages for synchronous presentation
typedef enum {
    PN_LAB_BLANK,PN_LAB_SEED, ///< 白场与底图 / White and pattern
    PN_LAB_FIRST,PN_LAB_NEXT, ///< 首擦与后续 / First and subsequent erasures
    PN_LAB_REFERENCE ///< 同图参考 / Identical reference
} pn_lab_stage_t;
/// 编码组别、栏位和阶段 / Encode group, rotation and stage
static inline pn_refresh_t pn_lab_profile(unsigned group,unsigned rotation,pn_lab_stage_t stage){
    return (pn_refresh_t)(PN_REFRESH_LAB_BASE+group*20u+rotation*5u+stage);
}
/// 判断临时诊断请求 / Identify transient diagnostic requests
static inline bool pn_lab_profile_valid(pn_refresh_t p){return p>=PN_REFRESH_LAB_BASE && p<PN_REFRESH_LAB_END;}
/// 提取实验阶段 / Decode experiment stage
static inline pn_lab_stage_t pn_lab_stage(pn_refresh_t p){return (pn_lab_stage_t)((p-PN_REFRESH_LAB_BASE)%5u);}
typedef enum {
    PN_BUFFER_FREE=0, ///< 空闲 / Free
    PN_BUFFER_DRAWING, ///< 绘制者独占 / Exclusive drawing
    PN_BUFFER_READY, ///< 不可变排队 / Immutable queued frame
    PN_BUFFER_SCANNING ///< 不可变扫描 / Immutable scanning frame
} pn_buffer_state_t;

typedef struct pn_display pn_display_t;
typedef struct {
    pn_display_t *owner; ///< 所属调度器 / Owning scheduler
    uint64_t ticket; ///< 不重复任务号 / Nonrepeating job ID
    size_t slot; ///< 缓冲槽号 / Buffer slot
    pn_job_token_t token; ///< 会话与代次 / Session and generation
} pn_draw_lease_t;
typedef struct {
    pn_draw_lease_t lease; ///< 扫描所有权句柄 / Scan ownership handle
    const pn_frame_t *frame; ///< 完成前有效，只读 / Valid until completion, read-only
    uint64_t page_id; ///< 调用者页面标识 / Caller page identity
    pn_refresh_t profile; ///< 请求刷新档位 / Requested refresh profile
} pn_display_job_t;
typedef struct {
    pn_frame_t frame; ///< 初始化后几何和存储不变 / Geometry and storage fixed after initialization
    pn_buffer_state_t state; ///< 当前所有权状态 / Current ownership state
    pn_draw_lease_t lease; ///< 本次缓冲租约 / Current buffer lease
    uint64_t page_id; ///< 准备好的页面标识 / Prepared page ID
    pn_refresh_t profile; ///< 准备好的刷新档 / Prepared refresh profile
} pn_display_slot_t;
struct pn_display {
    pn_job_token_t current; ///< 当前有效代次 / Current valid generation
    uint64_t next_ticket; ///< 下一任务号，零表示耗尽 / Next job ID, zero means exhausted
    size_t count; ///< 绑定缓冲数量 / Bound buffer count
    int queued; ///< 排队槽，负一为无 / Queued slot, minus one means none
    int active; ///< 扫描槽，负一为无 / Scanning slot, minus one means none
    pn_display_slot_t slots[PN_DISPLAY_MAX_BUFFERS]; ///< 固定缓冲状态 / Fixed buffer state
};

/// 绑定1至3个等几何且存储不重叠的帧；像素和对象须保持到全部任务结束。
/// Bind one to three equally sized frames with nonoverlapping storage, alive until all jobs finish.
pn_status_t pn_display_init(pn_display_t *display, const pn_frame_t *frames, size_t count, pn_job_token_t token);
/// 代次只前进；丢弃旧排队帧，正在绘制和扫描的旧帧仍由其owner释放。
/// Advance generations only; drop old queued frames while old drawing/scanning owners retain cleanup duties.
pn_status_t pn_display_set_token(pn_display_t *display, pn_job_token_t token);
/// 取得空闲帧的独占绘制租约；输出像素只能在租约有效且未publish时写入。
/// Acquire an exclusive free-frame draw lease; write pixels only while valid and unpublished.
pn_status_t pn_display_begin_draw(pn_display_t *display, pn_job_token_t token, pn_draw_lease_t *lease, pn_frame_t **frame);
/// 检查绘制租约并返回可写帧；过期代次须停止写入并discard。
/// Validate a draw lease and return a writable frame; expired generations must stop writing and discard.
pn_status_t pn_display_draw_frame(pn_display_t *display, const pn_draw_lease_t *lease, pn_frame_t **frame);
/// 发布后像素不可改；替换尚未开始的旧排队帧，最多一帧排队。
/// Pixels become immutable on publish; replace an unstarted queued frame, keeping at most one queued frame.
pn_status_t pn_display_publish(pn_display_t *display, const pn_draw_lease_t *lease, uint64_t page_id, pn_refresh_t profile);
/// 放弃绘制租约；不允许撤销正在扫描的帧。
/// Abandon a draw lease; never revoke a scanning frame.
pn_status_t pn_display_discard(pn_display_t *display, const pn_draw_lease_t *lease);
/// 唯一显示owner取得排队帧；已有扫描时返回BUSY。
/// The sole display owner takes a queued frame; return BUSY if a scan is already active.
pn_status_t pn_display_start(pn_display_t *display, pn_display_job_t *job);
/// 扫描安全结束后释放；过期完成返回STALE_JOB，不能更新新会话。
/// Release after a safe scan end; expired completion returns STALE_JOB and must not update the new session.
pn_status_t pn_display_complete(pn_display_t *display, const pn_display_job_t *job, bool success);
