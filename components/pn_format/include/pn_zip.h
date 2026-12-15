/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：有界只读ZIP目录与资源流，源由调用方保活。
 * English: bounded read-only ZIP directory and resource streams, borrowing caller-owned sources.
 * 冻结：不写/解包到文件；未知ZIP特性拒绝，CRC未通过不称资源完整。
 * Frozen: no file writes/extraction; reject unknown ZIP features and never claim completeness before CRC verification.
 */
#pragma once
#include "pn_text.h"
#include "pn_identity.h"
#include "pn_alloc.h"
#include "pn_format_io.h"
#define PN_ZIP_PATH_MAX 1024
#define PN_ZIP_ENTRIES_MAX 32768
typedef struct {void *impl;} pn_zip_t; ///< 初始NULL，不可移动 / Initially NULL, never move
typedef struct {void *impl;} pn_zip_stream_t; ///< 初始NULL / Initially NULL
typedef struct {
    char path[PN_ZIP_PATH_MAX]; ///< ZIP内精确UTF8路径 / Exact UTF-8 ZIP path
    uint32_t packed,unpacked,local_offset; ///< 压缩/原长/本地头偏移 / Packed/unpacked sizes and local-header offset
    uint16_t method,flags; ///< 存储0/deflate8与标志 / Stored zero/deflate eight and flags
    bool directory; ///< 目录，不可正文流打开 / Directory, not readable as content
} pn_zip_info_t;
/// 验证全部中央/本地头及重叠，不解压整书；source含validate取消/介质错误。
/// Validate all central/local headers and overlap without inflating the book; source validate supplies cancellation/media errors.
pn_status_t pn_zip_open(pn_zip_t *zip,pn_pool_t *pool,const pn_text_source_t *source);
typedef struct {void *impl;} pn_zip_job_t; ///< 可恢复打开任务，初始NULL且活动时不可复制 / Resumable open job, initially NULL and never copied while active
/// 只准备任务，借用稳定源；不发布部分ZIP。/ Prepare a job borrowing a stable source, without publishing a partial ZIP.
pn_status_t pn_zip_job_begin(pn_zip_job_t *,pn_pool_t *,const pn_text_source_t *);
/// 每步最多4096B源供数、8次源read_at、32次状态推进；排序/条目另有固定配额。
/// At most 4096 source bytes, eight source read_at calls and 32 state transitions per step, with separate fixed sorting/entry quotas.
/// BUSY继续；CANCELLED保留任务可恢复；其他错误释放任务。完整校验成功才设置空zip并清空任务。
/// Continue on BUSY; CANCELLED preserves the job for resumption, other errors release it. Only full success sets an empty zip and clears the job.
pn_status_t pn_zip_job_step(pn_zip_job_t *,pn_zip_t *);
/// 放弃并释放私有暂存，不关闭借用源；幂等。/ Abandon private staging without closing the borrowed source; idempotent.
void pn_zip_job_close(pn_zip_job_t *);
typedef struct {void *impl;} pn_zip_scan_t; ///< 分步打开句柄，初始NULL / Staged-open handle, initially NULL
/// 只建立可暂停中央目录任务；沿用job关闭接口，不读取源、不交出可用ZIP。/ Establish a resumable central-directory job; close with the job API, without reading or publishing a usable ZIP.
pn_status_t pn_zip_scan_job_begin(pn_zip_job_t *,pn_pool_t *,const pn_text_source_t *);
/// 若尾窗已覆盖整源，借用其字节，不增加文件读取。/ Borrow the tail only when it already covers the entire file, without extra reads.
void pn_zip_scan_whole_tail(pn_zip_job_t *,pn_identity_tap_fn,void *);
/// 与完整job相同的4096B/8读/32状态配额；成功只交出待顺序feed和finish的scan，不代表本地头已验证。
/// The full job's 4096-byte/eight-read/32-transition budgets apply; success returns only a scan awaiting sequential feed and finish, never local-header validation.
/// BUSY继续，CANCELLED保留，其他错误释放；完整job与scan job不能混用step。/ BUSY continues, CANCELLED retains, other errors release; never mix full-job and scan-job step APIs.
pn_status_t pn_zip_scan_job_step(pn_zip_job_t *,pn_zip_scan_t *);
/// 接管scan并分步补齐本地头/重叠/重名校验，不重读中央目录；成功才清空scan。/ Adopt a scan and finish local-header/overlap/duplicate checks incrementally without rereading the directory; clear the scan only on successful adoption.
pn_status_t pn_zip_scan_finish_job_begin(pn_zip_job_t *,pn_zip_scan_t *);
/// 分步打开：先校验EOCD/中央目录；之后把整文件顺序读到的字节交给feed，本地头/描述符在流过时校验，免去逐条随机读。
/// Staged open: validate EOCD/central directory first; then feed bytes read sequentially across the file so local headers/descriptors are checked as they stream past, avoiding per-entry random reads.
pn_status_t pn_zip_scan_begin(pn_zip_scan_t *scan,pn_pool_t *pool,const pn_text_source_t *source);
/// 按偏移递增喂入源字节（可跳过）；不读源、不报错，错误留到finish。/ Feed source bytes in increasing offsets (gaps allowed); never reads the source or reports errors until finish.
void pn_zip_scan_feed(pn_zip_scan_t *scan,uint64_t offset,const uint8_t *bytes,size_t size);
/// 未截取的条目随机读校验，再查重叠/重名；与pn_zip_open相同的完整校验，成功才设置zip。scan随后为空。
/// Validate uncaptured entries with random reads, then overlap/duplicates; the same full validation as pn_zip_open, setting zip only on success. scan is empty afterwards.
pn_status_t pn_zip_scan_finish(pn_zip_scan_t *scan,pn_zip_t *zip);
/// 已验证中央目录起点 / Validated central directory offset
pn_status_t pn_zip_scan_directory(const pn_zip_scan_t *,uint64_t *);
/// 释放未完成的分步打开；幂等。/ Release an unfinished staged open idempotently.
void pn_zip_scan_abort(pn_zip_scan_t *scan);
/// 有流仍活动返回BUSY；不关闭借用的source。/ BUSY with active streams; never close borrowed source.
pn_status_t pn_zip_close(pn_zip_t *zip);
/// 验证目录数量或0。/ Validated entry count or zero.
size_t pn_zip_count(const pn_zip_t *zip);
/// 只验证源的介质代次，不为句柄校验读取条目名称。/ Validate source media generation without reading entry names for a handle check.
pn_status_t pn_zip_validate(pn_zip_t *zip);
/// 对完整原始文件分步计算身份，ZIP须保活。/ Hash the complete original file incrementally while the ZIP stays alive.
pn_status_t pn_zip_identity_begin(pn_zip_t *,pn_identity_job_t *);
/// 精确查找，EMPTY为不存在；错误不改index。/ Exact lookup, EMPTY if absent; preserve index on errors.
pn_status_t pn_zip_find(pn_zip_t *zip,const char *path,uint32_t *index);
/// 返回当前代条目，错误不改输出。/ Get current-generation entry, preserving output on errors.
pn_status_t pn_zip_info(pn_zip_t *zip,uint32_t index,pn_zip_info_t *info);
/// 可信模型对应的原字节范围；UINT32_MAX选择中央目录至EOF，其他索引包含本地头/数据/描述符。/ Original byte range from the trusted model; UINT32_MAX selects central directory through EOF, other indexes include header/data/descriptor.
pn_status_t pn_zip_source_range(pn_zip_t *,uint32_t,uint64_t *,uint64_t *);
/// owner串行使用，同一源读取可交错；每流约40KiB，不整条资源分配。
/// Serialized owner calls may interleave source reads; about 40 KiB per stream, without whole-resource allocation.
pn_status_t pn_zip_stream_open(pn_zip_t *zip,uint32_t index,pn_zip_stream_t *stream);
/// 每次最多8192byte；片段未校验完整，只有EOF校验成功才verified。
/// At most 8192 bytes per call; fragments are provisional until verified at successful EOF.
pn_status_t pn_zip_stream_read(pn_zip_stream_t *stream,uint8_t *out,size_t capacity,size_t *size);
/// CRC/长度/压缩结束均已验证。/ CRC, length and compressed end have all been verified.
bool pn_zip_stream_verified(const pn_zip_stream_t *stream);
/// 释放流与借用引用；幂等。/ Release stream and borrowed reference idempotently.
void pn_zip_stream_close(pn_zip_stream_t *stream);
/// 完整验证模型逐条导出；游标初始0，每步最多一条，BUSY继续。/ Export a fully validated model one record per step; cursor starts at zero, BUSY continues.
pn_status_t pn_zip_snapshot_write(pn_zip_t *,pn_format_io_t *,uint32_t *);
/// 仅可信完整包控制层可调用；先验证整源SHA或覆盖实际依赖的可信分块证明，包完整SHA未确认前不得使用输出。失败保持空ZIP。/ Trusted packet controllers only: verify full source SHA or authenticated block proofs covering actual dependencies first; never use output before full packet SHA; failure leaves ZIP empty.
pn_status_t pn_zip_snapshot_read(pn_zip_t *,pn_pool_t *,const pn_text_source_t *,pn_format_io_t *);
