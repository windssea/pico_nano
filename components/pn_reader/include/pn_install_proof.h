/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_upload_files.h"
#include "pn_identity_cache.h"
/// 传输和在线下载共用单写者，关闭屏障后才交给产品任务。/ Transfer and online download share one writer, handed back only after shutdown.
void pn_device_install_init(pn_malloc_fn,pn_free_fn);
/// 仅在工作线程退出后调用。/ Drain only after the worker exits.
void pn_device_install_publish(pn_media_t *,pn_media_t *,pn_identity_cache_t *,const char *,const char *);
/// 注册可选捕获端口。/ Register optional capture hooks.
void pn_install_proof_bind(pn_upload_files_options_t *);
