/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：受限资源与绘制的公共契约，不依赖设备或操作系统。
 * English: bounded resource and drawing contracts, independent of hardware and OS.
 *
 * 冻结：调用者串行访问；不修改硬件电源或设置。
 * Frozen: callers serialize access; never modify hardware power or settings.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifndef PN_MENU_CACHE_SLOTS
#define PN_MENU_CACHE_SLOTS 2 ///< 动态菜单上限，3 可恢复旧布局 / Dynamic menu cap, 3 restores the legacy layout
#endif
#ifndef PN_CACHE_PARTIAL_RECLAIM
#define PN_CACHE_PARTIAL_RECLAIM 1 ///< 有限压力先裁剪再整块释放 / Trim before whole drops under finite pressure
#endif
#ifndef PN_FOREGROUND_EVICTION
#define PN_FOREGROUND_EVICTION 1 ///< 仅显式准入时裁剪 / Trim only on explicit admission
#endif
typedef struct pn_pool pn_pool_t;
typedef enum {
    PN_CACHE_NEIGHBOR, ///< 未显示邻页 / Undisplayed neighbor pages
    PN_CACHE_GLYPH, ///< 可重建字形 / Rebuildable glyphs
    PN_CACHE_COVER, ///< 非活动封面 / Inactive covers
    PN_CACHE_CHAPTER, ///< 已验证章节语义，可在压力时重建 / Verified chapter semantics, rebuildable under pressure
    PN_CACHE_SOURCE, ///< 不变文件的小读块，压力时可重读 / Small-read blocks of immutable files, reloadable under pressure
    PN_CACHE_BITMAP, ///< 下一页像素帧，与节点分开计费 / Next-page pixels, charged separately from nodes
    PN_CACHE_MENU, ///< 首页/书库整页帧，返回时复用，压力下可丢 / Home/library whole-page frames reused on return, droppable under pressure
    PN_CACHE_GRAY, ///< 可回收漫画原灰度 / Reclaimable comic grays
    PN_CACHE_COUNT ///< 类别数 / Class count
} pn_cache_class_t;
typedef struct pn_cache_owner pn_cache_owner_t;
typedef size_t (*pn_cache_bytes_fn)(void *ctx); ///< 纯查询回调 / Pure query callback
typedef void (*pn_cache_drop_fn)(void *ctx); ///< 无分配释放回调 / Allocation-free release callback
/// 目标为零时只查可局部释放量。/ A zero target queries trimmable bytes without mutation.
typedef size_t (*pn_cache_trim_fn)(void *ctx,size_t target);
typedef enum {
    PN_CACHE_NORMAL, ///< 普通无副作用的整块释放 / Ordinary side-effect-free whole drop
    PN_CACHE_EVICT_PURE, ///< 已审计的按量释放 / Audited partial release
    PN_CACHE_CONTROL_ONLY ///< 可能取消任务，仅控制层 / May cancel a job, controller only
} pn_cache_policy_t;
struct pn_cache_owner {
    pn_pool_t *pool; ///< 注册池，必须先注销再释放owner / Registered pool; detach before freeing owner
    pn_cache_owner_t *next; ///< 无堆分配注册链 / Allocation-free registration chain
    void *ctx; ///< 寿命稳定的owner / Lifetime-stable owner
    pn_cache_bytes_fn bytes; ///< 仅查询可回收计费字节 / Query reclaimable charged bytes only
    pn_cache_drop_fn drop; ///< 任务取消须标为仅控制层 / Mark job cancellation as controller-only
    pn_cache_trim_fn trim; ///< 纯数据局部释放 / Partial data-only release
    pn_cache_policy_t policy; ///< 仲裁边界 / Reclaim boundary
    pn_cache_class_t kind; ///< 回收顺序 / Reclamation order
    uint64_t attach_gen; ///< 本次注册代次 / Generation of this attachment
    unsigned pins; ///< 借用期间禁止回收 / Prevent reclamation during borrowing
};
typedef struct {
    size_t bytes,peak,hits,misses,denied,evictions,reclaimed; ///< 当前/峰值、命中/未命中、拒绝/淘汰/回收字节 / Current/peak, hits/misses, denials/evictions/reclaimed bytes
} pn_cache_stats_t;

typedef void *(*pn_malloc_fn)(void *ctx, size_t bytes);
typedef void (*pn_free_fn)(void *ctx, void *ptr);

typedef enum {
    PN_MEM_OTHER, ///< 未分类/基础分配 / Unclassified and infrastructure allocations
    PN_MEM_FRAME, ///< 产品帧与过渡 / Product frames and transitions
    PN_MEM_FONT, ///< 字体引擎与字形 / Font engines and glyphs
    PN_MEM_DOCUMENT, ///< 容器、解析与章缓存 / Containers, parsing and chapter caches
    PN_MEM_LAYOUT, ///< 排版节点与阅读对象 / Layout nodes and reader objects
    PN_MEM_IMAGE, ///< 图片解码及子池 / Image decoding and nested pools
    PN_MEM_INDEX, ///< 可重建索引 / Rebuildable indexes
    PN_MEM_UI, ///< 界面模型与展示资源 / UI models and display assets
    PN_MEM_TRANSFER, ///< 传输会话与接收 / Transfer sessions and receiving
    PN_MEM_COUNT ///< 分类数量，不能用于分配 / Class count, invalid for allocation
} pn_memory_tag_t; ///< 分配所有者分类，池外资源另计 / Allocation owner classes; external resources are counted separately
typedef struct {
    size_t used,peak,live; ///< 含分配头的当前/峰值/活动块 / Charged current/peak bytes and live blocks
    size_t allocations,failures; ///< 成功与失败请求数 / Successful and failed requests
} pn_memory_stats_t;
typedef struct {
    pn_pool_t *pool; ///< 令牌所属池 / Owning pool
    uint64_t previous,serial,parent; ///< 原阈值和本层、父层序号 / Previous threshold and current/parent serials
    unsigned depth; ///< 本层深度 / Nesting level
} pn_cache_scope_t;
typedef struct {
    size_t denied_probe; ///< 仅外部探测失败 / Standalone rejected probes only
    size_t denied_injected; ///< 注入失败 / Injected failures
    size_t denied_invalid; ///< 无效或重入请求 / Invalid or reentrant requests
    size_t denied_class_cap; ///< 分项上限 / Class cap
    size_t denied_shared; ///< 共享额度 / Shared allowance
    size_t denied_pool; ///< 总池或前台余量 / Pool capacity or reserve
    size_t denied_backing; ///< 底层最终失败 / Final backing failure
} pn_denials_t;
/// 单 owner 同时只授一个互斥作业，票据须原址归还。/ One exclusive job per owner, return the original ticket in place.
typedef struct {
    pn_pool_t *parent; ///< 仅父任务访问 / Parent task only
    size_t bytes; ///< 含私池与固定开销 / Includes private pools and fixed costs
    uint64_t serial; ///< 防止旧副本重放 / Prevent stale replay
} pn_quota_t;
/// 扣除未还额度，饱和减法。/ Saturating free space net of outstanding grants.
size_t pn_pool_available(const pn_pool_t *);
/// 票据须零初始化，额度不改变缓存分档。/ Start with a zero ticket, preserving cache tiers.
bool pn_pool_grant(pn_pool_t *,size_t,pn_quota_t *);
/// 仅在停止回执和发布完成后归还。/ Return only after shutdown and publication.
bool pn_pool_return(pn_pool_t *,pn_quota_t *);
struct pn_pool {
    size_t (*largest_free)(void); ///< 可选底层连续块查询 / Optional contiguous backing query
    pn_quota_t *grant; ///< 当前票地址 / Current ticket address
    uint64_t grant_serial; ///< 不回绕的授予序号 / Non-wrapping grant serial
    size_t reserved; ///< 不可再次分配 / Unavailable to parent allocations
    size_t limit; ///< 含分配头的总上限 / Total cap including allocation headers
    size_t used; ///< 当前计费字节 / Current charged bytes
    size_t peak; ///< 最大计费字节 / Peak charged bytes
    size_t live; ///< 当前分配数量 / Number of live allocations
    size_t attempts; ///< 有效非零请求次数 / Valid nonzero request count
    size_t fail_at; ///< 指定失败请求，零为禁用 / Failure request index, zero disables
    pn_malloc_fn malloc_fn; ///< 底层分配器 / Backing allocator
    pn_free_fn free_fn; ///< 底层释放器 / Backing deallocator
    void *ctx; ///< 底层上下文 / Backing context
    pn_memory_stats_t memory[PN_MEM_COUNT]; ///< 各类独立峰值不可相加当同时峰值 / Class peaks must not be summed as a simultaneous peak
    pn_cache_owner_t *caches; ///< owner串行访问的回收链 / Serialized owner reclamation chain
    size_t cache_limit,cache_reserve,cache_caps[PN_CACHE_COUNT]; ///< 总缓存/前台余量/分项上限 / Aggregate cache cap, foreground headroom and class caps
    pn_cache_stats_t cache_stats[PN_CACHE_COUNT]; ///< 池内可回收缓存诊断 / Reclaimable pool-cache diagnostics
    uint64_t next_attach_gen,protect_until_gen; ///< 最近注册和同步保护上界 / Latest attachment and inclusive protection bound
    uint64_t scope_serial,scope_top; ///< 唯一令牌与栈顶 / Unique serial and stack top
    unsigned protect_depth; ///< 同步借用层数 / Synchronous borrowing depth
    pn_denials_t denials; ///< 每次最终拒绝仅记一项 / One reason per final rejection
    size_t denied_at,denied_bytes,denied_free; ///< 最近失败的请求序号、载荷及池余量 / Last failed request index, payload and free bytes
    uint64_t denied_us; ///< 最近失败时刻，未绑定时钟时为零 / Last failure time, zero without a clock
    pn_memory_tag_t denied_tag; ///< 最近拒绝分类 / Last rejected tag
    uint64_t source_cache_clock; ///< 不变文件块的同池LRU时钟，owner串行 / Same-pool LRU clock for immutable-file blocks, serialized owner
    unsigned speculative; ///< 预排范围不回收或重试 / Speculative scopes never reclaim or retry
    pn_cache_class_t speculative_kind; ///< 最外层可选分配类别 / Outermost optional allocation class
    size_t speculative_begin; ///< 最外层预排开始用量 / Usage at outer speculative entry
    bool trimming; ///< 纯回调禁止改链 / Freeze registration during pure callbacks
    bool foreground_disabled; ///< 独立关闭前台驱逐 / Independently disable foreground eviction
    bool reclaiming; ///< 回收递归保护 / Reclamation recursion guard
};

/// 主池初始化后、首个消费者前选择产品工作集。/ Select the product working set before first use.
void pn_pool_product_budget(pn_pool_t *);
/// 一帧和轻量管理字体仍有空间。/ Room for a frame and a light management face.
bool pn_pool_ui_room(const pn_pool_t *);
/// 仅在前台控制边界为单块载荷腾空间，不分配。/ Make room for one payload at a foreground control boundary without allocating.
bool pn_cache_ensure_foreground(pn_pool_t *,pn_cache_class_t,size_t);
/// 初始化无活动分配的池；成对提供回调或都为空使用libc。
/// Initialize a pool without live allocations; provide both callbacks or neither for libc.
int pn_pool_init(pn_pool_t *pool, size_t limit, pn_malloc_fn alloc, pn_free_fn release, void *ctx);
/// 分配成功计费实际请求及头；零、溢出、超限或指定故障返回空。
/// Charge payload and header on success; return null for zero, overflow, cap or injected failure.
void *pn_alloc(pn_pool_t *pool, size_t bytes);
/// 分类计费；分类错误拒绝，释放时使用块内原分类。/ Charge by class; reject invalid classes and free using the stored original class.
void *pn_alloc_tagged(pn_pool_t *pool,pn_memory_tag_t tag,size_t bytes);
/// 可选临时块保留前台余量，不回收缓存或底层重试；失败不影响已有数据。/ Optional temporary blocks preserve foreground headroom without cache eviction/backing-heap retries; failures leave existing data intact.
void *pn_alloc_optional(pn_pool_t *pool,pn_memory_tag_t tag,size_t bytes);
/// 稳定诊断名称，不分配或修改池。/ Stable diagnostic name without allocations or pool mutations.
const char *pn_memory_tag_name(pn_memory_tag_t tag);
/// 空指针安全；仅释放本接口返回的活动指针，池须比指针活得久。
/// Null-safe; free only live pointers returned here, whose pool must outlive them.
void pn_free(void *ptr);
/// 查询本接口活动块的计费字节，NULL为零。/ Charged bytes of a live allocation from this API; zero for NULL.
size_t pn_alloc_size(const void *ptr);
/// 每个块的分配头计费尺寸。/ Charged allocation-header size per block.
size_t pn_alloc_overhead(void);
/// 同步保护进入时已注册的缓存，空链也须配对退出。/ Protect existing registrations, pairing even empty scopes.
pn_cache_scope_t pn_cache_scope_enter(pn_pool_t *);
/// 仅栈顶令牌可恢复阈值，错序或重复退出返回 false。/ Only the top token restores the cutoff. Reject stale or misordered tokens.
bool pn_cache_scope_leave(pn_pool_t *,pn_cache_scope_t);
/// 独立借用或同步作用域均阻止淘汰。/ Both independent pins and synchronous scopes prevent eviction.
bool pn_cache_owner_protected(const pn_pool_t *,const pn_cache_owner_t *);
/// 初始化零值owner；同一owner先注销再重新注册。/ Attach a zero-initialized owner; detach before registering it again.
void pn_cache_attach(pn_pool_t *,pn_cache_owner_t *,pn_cache_class_t,void *,pn_cache_bytes_fn,pn_cache_drop_fn);
/// 关闭前注销；不得在回收回调内调用。/ Detach before closing; never call inside a reclamation callback.
void pn_cache_detach(pn_cache_owner_t *);
/// 短期借用保护，可嵌套；仅已注册owner生效。/ Nested short borrowing protection; applies only to attached owners.
void pn_cache_pin(pn_cache_owner_t *);
/// 结束一次借用保护。/ End one borrowing protection scope.
void pn_cache_unpin(pn_cache_owner_t *);
/// 可选缓存准入，不触发回收，保留前台余量。/ Optional cache admission without reclamation, preserving foreground headroom.
bool pn_cache_allow(pn_pool_t *,pn_cache_class_t,size_t bytes);
/// 可选分配不抢占其他缓存或重试；仍保留故障注入。/ Optional allocation never evicts other caches or retries; retains failure injection.
void *pn_cache_alloc(pn_pool_t *,pn_cache_class_t,pn_memory_tag_t,size_t bytes);
/// 更新字节快照并记命中；不分配。/ Refresh byte snapshots and record a hit/miss without allocation.
void pn_cache_observe(pn_pool_t *,pn_cache_class_t,bool hit);
/// 刷新当前/峰值字节，不修改命中计数。/ Refresh current/peak bytes without changing hit counts.
void pn_cache_snapshot(pn_pool_t *);
/// 前台安全边界先回收文件块、像素帧，再回收邻页、字形、封面与章节。/ At a safe foreground boundary reclaim file blocks and pixel frames, then neighbors, glyphs, covers and chapters.
size_t pn_cache_reclaim(pn_pool_t *,size_t headroom);
/// 仅裁剪或释放已审计的纯数据缓存，不触碰仅控制层或普通有副作用回调。/ Trim or drop only audited pure-data caches without touching controller-only or ordinary callbacks.
size_t pn_cache_reclaim_pure(pn_pool_t *,size_t headroom);
/// 指定类别（位掩码1<<kind）中未借用、可按需回收的缓存字节；含仅控制层可回收部分。
/// Unpinned cache bytes of the given kinds (mask 1<<kind) including controller-only drops.
size_t pn_cache_reclaimable(pn_pool_t *,unsigned kinds);
/// 预排所有临时分配受共享预算约束；必须成对退出。/ All speculative temporary allocations share the budget; entry/exit must be paired.
void pn_cache_speculate(pn_pool_t *,bool enter);

/// 无端口时以净额为上界。/ Use net headroom as the upper bound without a port.
static inline size_t pn_pool_largest(const pn_pool_t *p){
    size_t available=pn_pool_available(p),block=p && p->largest_free?p->largest_free():available;
    return block<available?block:available;
}
