/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_alloc.h"
#include "pn_types.h"
/// 读取至多 capacity，正常结束返回零字节。/ Read at most capacity, returning zero bytes for EOF.
typedef pn_status_t (*pn_receive_fn)(void *,uint8_t *,size_t,size_t *);
/// 负长度表示未知，成功交付带 NUL 的独占块。/ Negative length means unknown, success transfers one NUL-terminated block.
pn_status_t pn_receive(pn_pool_t *,int64_t,size_t,pn_receive_fn,void *,uint8_t **,size_t *);
/// 单写者原图，代次与目录索引同时匹配才移交。/ Single-writer image, transferred only on generation and catalog index match.
typedef struct {
    uint8_t *data; ///< 独占所有权 / Sole owner
    size_t length; ///< 内容长度 / Content length
    uint32_t generation,index; ///< 导航代次和目录序号 / Navigation generation and catalog index
} pn_raw_t;
/// 转走后原槽清空，导航不可释放已移交内容。/ Empty the source so navigation cannot free transferred bytes.
uint8_t *pn_raw_take(pn_raw_t *,uint32_t,uint32_t,uint64_t);
/// 先释放旧图。/ Discard the old image first.
void pn_raw_clear(pn_raw_t *);
/// 以含头实际分配量限额，拒绝时调用方仍持有。/ Charge actual allocation with header, retaining caller ownership on refusal.
bool pn_raw_store(pn_raw_t *,size_t,size_t,pn_raw_t);
