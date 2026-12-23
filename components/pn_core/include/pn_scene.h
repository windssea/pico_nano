/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "pn_alloc.h"
/// 主界面，射频和 TF 权限由各自端口管理。/ Foreground UI, with RF and TF authority retained by their ports.
typedef enum {PN_SCENE_SHELL,PN_SCENE_READER,PN_SCENE_MANAGEMENT,PN_SCENE_GAME,
              PN_SCENE_TRANSFER,PN_SCENE_ONLINE,PN_SCENE_USB_MSC} pn_scene_kind_t;
/// 无线作业与父页面正交。/ Radio jobs are independent of the parent screen.
typedef enum {PN_RF_IDLE,PN_RF_TIME,PN_RF_OTA,PN_RF_SCAN,PN_RF_PROBE,PN_RF_TRANSFER,PN_RF_ONLINE} pn_scene_rf_t;
/// 只保存观测值，绝不替代介质租约。/ Observations only, never a media lease.
typedef struct {
    pn_scene_kind_t kind,lock_origin; ///< 前台与锁屏来源 / Foreground and lock origin
    pn_scene_rf_t radio; ///< 射频占用 / Radio claim
    size_t quota; ///< 已预留业务额度 / Outstanding grant
    bool tf_exclusive,frozen; ///< TF 交接与显示冻结 / TF handoff and display freeze
    bool opening,first_confirmed,index_gate; ///< 开书门和真实显示回执 / Opening gates and actual display receipt
    bool paused,suspended,locked; ///< 暂停和保留 / Pause and retention
    bool starting,stopping,retry,released; ///< 启停和停止回执 / Startup, shutdown and release receipt
    bool hub,settings,probe; ///< 传书入口与设置子态 / Transfer hub and settings substates
    bool reader,hot,overlay; ///< 阅读来源、热对象和活动弹层 / Reader, warm session and active overlays
    bool cover,preview; ///< 活动封面与自有展示快照 / Active cover and owned preview
    bool face,scope,borrowed; ///< 常驻字面、补字作用域及嵌套借用 / Resident face, fallback scope and nested borrow
} pn_scene_t;
/// 稳定点发布，拒绝时保留上一镜像，不修改业务对象。/ Publish stable observations, retaining the old mirror and all objects on rejection.
bool pn_scene_commit(pn_scene_t *,pn_scene_t,const pn_pool_t *);
/// 交还系统字体前所有消费者须退出。/ Consumers must exit before retiring the system font.
bool pn_scene_font_idle(const pn_scene_t *);
/// 为绘制留出空间，按实有余量拨款。/ Leave drawing headroom and grant from actual free space.
bool pn_scene_grant(pn_pool_t *,pn_quota_t *,size_t,size_t,size_t);
