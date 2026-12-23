/* SPDX-License-Identifier: Apache-2.0
 * 同步合成专用，串行访问。/ Serialized synchronous composition only. */
#pragma once
#include "pn_alloc.h"
#include "pn_frame.h"
#ifndef PN_FRAME_SLOTS
#define PN_FRAME_SLOTS 0
#endif
_Static_assert(PN_FRAME_SLOTS>=0 && PN_FRAME_SLOTS<=2,"frame slot count");
#define PN_LEASE_BYTES (342u*1216u)
typedef struct pn_frame_lease pn_frame_lease_t;
typedef struct {
    uint8_t *base; ///< 唯一可归还池的地址 / Only address returnable to the pool
    pn_frame_lease_t *holder; ///< 原址借据 / Original ticket address
    uint64_t generation; ///< 最近借用代次 / Last generation
    size_t stride; ///< 342 或 608 / 342 or 608
    bool sealed; ///< 已提交只读 / Submitted read-only
} pn_frame_slot_t;
typedef struct {
    pn_frame_slot_t slots[4]; ///< 至多两槽保留，冲突用独立块 / Retain at most two, conflicts use independent blocks
    pn_pool_t *pool; ///< 绑定唯一计费池 / Unique pool charged for these frames
    unsigned count; ///< 固定复用槽上限 / Retained slot limit
    uint64_t serial; ///< 单调不回绕 / Monotone without wrap
    size_t requests,success,reused,corrupt; ///< 请求、成功、复用、哨兵损坏 / Requests, success, reuse, guard failures
} pn_frame_bank_t;
struct pn_frame_lease {
    pn_frame_bank_t *bank; ///< 非空表示未归还 / Non-null while outstanding
    uint64_t generation; ///< 认领代次 / Claim generation
    unsigned index; ///< 记录编号 / Record number
    size_t bytes,stride; ///< 逻辑大小和行宽 / Payload size and row pitch
    bool borrowed; ///< 复用槽借用，否则独立所有 / Borrowed reusable slot, otherwise owned
};
/// 零初始化借据，冲突退至独立主池块。/ Start with a zero ticket. Conflicts use a separate main-pool block.
bool pn_frame_acquire(pn_frame_bank_t *,pn_pool_t *,size_t stride,pn_frame_lease_t *);
/// 仅允许在提交前绑定可写画布。/ Bind writable pixels only before submission.
bool pn_frame_write(pn_frame_lease_t *,pn_frame_t *);
/// 封存到归还为止，调用者停止使用之前的可写视图。/ Seal until release. Retire prior writable views.
const uint8_t *pn_frame_seal(pn_frame_lease_t *);
/// 回执后核验代次与双哨兵，损坏块不再保留。/ Check generation and both guards after receipt. Discard corrupt blocks.
bool pn_frame_release(pn_frame_lease_t *);
/// 清退闲槽，仍有借用或哨兵错误返回 false。/ Drain idle slots. Report outstanding leases or guard errors.
bool pn_frame_drain(pn_frame_bank_t *);
