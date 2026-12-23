/* SPDX-License-Identifier: Apache-2.0
 * 中文：串行owner的无分配阶段诊断，线程端口独立。/ English: allocation-free phase diagnostics with thread-local owner ports. */
#pragma once
#include <stdbool.h>
#include "pn_alloc.h"
#include "pn_types.h"
typedef struct {
    uint64_t bytes,reads,seeks,hits; ///< 累计实际文件IO，不含推测工作 / Actual cumulative file I/O, excluding speculative estimates
} pn_profile_io_t;
typedef struct {
    const uint8_t *book; ///< 借用32字节书籍SHA，不提供来源验证资格 / Borrowed 32-byte book SHA, never source verification authority
    const char *path; ///< 借用规范章路径 / Borrowed canonical chapter path
    uint64_t element,offset; ///< 语义元素及文本偏移 / Semantic element and text offset
    uint32_t run; ///< 文本段序号 / Text run index
    unsigned version,kind; ///< 原生定位版本与类型 / Native locator version and kind
    bool chapter_start; ///< 是否章起点请求 / Whether this is a chapter-start request
    int slot,copy; ///< -1用户进度，否则续读槽0/1；copy为主0/备1或不适用-1 / -1 user progress, otherwise resume slot 0/1; copy main 0, backup 1, or -1 inapplicable
} pn_profile_position_t;
typedef struct {
    uint64_t phase_us[6],total_us,max_us; ///< 六阶段和外层批次 / Six phases and outer batches
    size_t extra_budget; ///< 全图冗余硬上限 / Image-wide spare capacity limit
    size_t len,cap,peak_len,peak_cap; ///< 稀疏系数有效长度与容量 / Sparse coefficient lengths and capacities
    unsigned steps,created,grow,reuse,freed,zero,read_blocks,write_blocks; ///< 批次及稀疏操作 / Batches and sparse operations
} pn_profile_jpeg_t;
/// 解码终态汇总，回调同步借用。/ Terminal decoder summary borrowed synchronously.
void pn_profile_jpeg(pn_pool_t *,pn_status_t,const pn_profile_jpeg_t *);
typedef struct {
    const pn_profile_jpeg_t *jpeg; ///< 解码汇总 / Decoder summary
    const char *phase; ///< 阶段名称仅在同步回调期间借用 / Phase name borrowed only during the synchronous callback
    uint64_t elapsed_us; ///< 单调时钟耗时，包含嵌套阶段 / Monotonic elapsed time including nested phases
    pn_status_t status; ///< 操作真实结果，失败样本不隐藏 / Actual operation result, including failures
    size_t begin_bytes,end_bytes,peak_bytes,attempts; ///< 本阶段池内起止/同时峰值/请求数 / Phase start/end/simultaneous peak and requests
    const pn_pool_t *pool; ///< 仅回调期间借用，由当前owner独占 / Borrowed only during callback, exclusively owned by the caller
    pn_profile_io_t io; ///< 可选IO快照，普通scope为零 / Optional I/O snapshot, zero for ordinary scopes
    const char *resource; ///< 仅同步回调期间借用的诊断路径，不授予文件访问权 / Diagnostic path borrowed only during the synchronous callback, never file authority
    const pn_profile_position_t *position; ///< 仅同步回调借用的原生位置，不授予缓存命中资格 / Native position borrowed only during callback, never cache-hit authority
} pn_profile_event_t;
typedef uint64_t (*pn_profile_clock_fn)(void *); ///< 单调微秒时钟 / Monotonic microsecond clock
typedef void (*pn_profile_emit_fn)(void *,const pn_profile_event_t *); ///< 同步只读回调，不得递归产品操作 / Synchronous read-only callback without recursive product operations
typedef struct pn_profile_span {
    unsigned slot,token; ///< 线程内峰值槽与代次 / Thread-local peak slot and generation
    pn_pool_t *pool; ///< 当前owner池，可为空 / Owner pool, optionally NULL
    const char *phase; ///< 静态阶段名 / Static phase name
    uint64_t started; ///< 起始微秒 / Starting microseconds
    size_t begin_bytes,peak_bytes,attempts; ///< 起始记账与局部峰值 / Initial accounting and local peak
    bool active; ///< 已启用的配对scope / Enabled paired scope
} pn_profile_span_t;
typedef struct {
    uintptr_t owner; ///< 仅比较池地址 / Pool address for comparison only
    size_t peak; ///< 局部峰值 / Local peak
    unsigned token; ///< 槽代次 / Slot generation
} pn_profile_peak_t;
typedef struct {
    pn_profile_peak_t peaks[16]; ///< 当前线程独占的计数槽 / Counters exclusive to the profiling thread
} pn_profile_workspace_t;
/// 仅在无活动阶段时绑定线程独占的常驻工作区，NULL 解除绑定。/ Bind persistent thread-exclusive storage outside scopes. NULL detaches.
void pn_profile_bind(pn_profile_workspace_t *,pn_profile_clock_fn,pn_profile_emit_fn,void *);
#ifndef ESP_PLATFORM
/// 主机端使用线程本地工作区，NULL 禁用。/ Host convenience port using thread-local storage. NULL disables it.
void pn_profile_port(pn_profile_clock_fn,pn_profile_emit_fn,void *);
#endif
/// 仅诊断启用时读取微秒时钟；禁用为0，不作为产品调度时钟。/ Read microseconds only with diagnostics enabled; zero when disabled, never a product scheduling clock.
uint64_t pn_profile_time(void);
/// 输出跨让出的累计诊断，不保留栈scope、不分配；IO可NULL。/ Emit a cumulative observation across yields without retaining stack scopes or allocating; I/O may be NULL.
void pn_profile_observe(pn_pool_t *,const char *,pn_status_t,uint64_t,const pn_profile_io_t *);
/// 无分配记录文件生命周期，不额外读写文件，路径只在回调中有效。/ Record file lifecycle without allocation or extra I/O; the path is valid only during the callback.
void pn_profile_file(pn_pool_t *,const char *,pn_status_t,const char *);
/// 记录已有原生位置，不分配、不访问文件；所有指针只在同步回调期间有效。/ Observe an existing native position without allocation or file access; all pointers are valid only during the synchronous callback.
void pn_profile_position(pn_pool_t *,const char *,pn_status_t,const pn_profile_position_t *);
/// 开始栈scope，必须在同线程逆序end；禁用时不读时钟。/ Begin a stack scope; end in reverse order on the same thread; disabled scopes do not read the clock.
void pn_profile_begin(pn_profile_span_t *,pn_pool_t *,const char *);
/// 结束并同步输出；回调耗时不计入本阶段。/ End and emit synchronously; callback time is excluded from this phase.
void pn_profile_end(pn_profile_span_t *,pn_status_t);
/// 分配器内部更新活动scope峰值，不执行输出或分配。/ Allocator-internal scope peak update without output or allocation.
void pn_profile_allocation(pn_pool_t *);
