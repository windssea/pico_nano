/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读进度跳转面板（docs/UI_UX.md第4节“点击进度条打开跳转面板”）：数值步进＋预览＋确认，避免一次随手触摸直接跨越大量内容。
 * English: reading progress jump panel (docs/UI_UX.md section 4, "tap the progress to open the jump panel"): numeric stepping, preview and confirmation so one stray touch never leaps across a lot of content.
 * 冻结：步进只改草稿；只有“跳转”才移动阅读位置；取消重画当前页。TXT与EPUB都按百分比，多节EPUB定位到节首，单节定位到页首。
 * Frozen: stepping only edits the draft; only "Jump" moves the reading position; cancel redraws the current page. TXT and EPUB both jump by percentage; multi-section EPUB lands at a section start and single-section EPUB at a page start.
 */
#pragma once
#include "pn_tap.h"
#include "pn_reader_app.h"
#include "pn_epub_app.h"
#define PN_JUI_CANCEL 1 ///< 取消并重画当前页 / Cancel and redraw the current page
#define PN_JUI_CONFIRM 2 ///< 跳转到草稿位置 / Jump to the draft position
#define PN_JUI_RETRY 3 ///< 重画面板 / Repaint the panel
#define PN_JUI_STEP 10 ///< 10..13：-大步/-1/+1/+大步 / 10..13: -large/-1/+1/+large
#define PN_JUI_PERCENT PN_TAP_TRACK_PERCENT ///< 点按进度条直接设定草稿百分比0..100 / Tap the progress bar to set draft percent 0..100 directly
#define PN_JUI_VIEW 5u ///< 进度面板的异步输入上下文 / Async input context of the progress panel
#define PN_JUI_PREVIEW_Y 288 ///< 局刷带上沿 / Top of the preview band
#define PN_JUI_PREVIEW_HEIGHT 352 ///< 数值、轨道与位置说明的局刷高度 / Band height for value, track and location summary
typedef enum {PN_JUI_POINTER_NONE,PN_JUI_POINTER_START,PN_JUI_POINTER_MOVE,PN_JUI_POINTER_END,PN_JUI_POINTER_CANCEL} pn_jui_pointer_t;
typedef struct {
    pn_reader_app_t *reader; ///< TXT会话（与epub互斥）/ TXT session (exclusive with epub)
    pn_epub_app_t *epub; ///< EPUB会话 / EPUB session
    bool active,presented; ///< 面板活动与呈现确认 / Panel active and presentation confirmed
    bool endpoint_selected; ///< 显式选择首末页 / Explicitly selected endpoint
    unsigned current; ///< 打开时的位置：百分比0..100 / Position at opening: percent 0..100
    unsigned draft; ///< 草稿目标，范围同current / Draft target, same range as current
    unsigned maximum; ///< 草稿最大值100 / Largest draft, 100
    unsigned large; ///< 大步长 / Large step
    unsigned sections; ///< EPUB章节数，用于预览说明 / EPUB section count for the preview line
    const char *notice; ///< 静态反馈 / Static feedback
    pn_tap_t pointer; ///< 进度面板自己的接触状态 / Contact state owned by this panel
    bool dragging,shown_endpoint,paint_buttons; ///< 临时预览、已显示端点与待刷新按键 / Temporary preview, shown endpoint and pending button repaint
    unsigned preview,shown; ///< 接触中的草稿与最近已回执的数值 / Live draft and last acknowledged value
    uint64_t preview_due; ///< 允许再次发出跟手扫描的时刻 / Earliest next live preview scan
} pn_jump_ui_t;
/// 打开面板并呈现；失败时不改变阅读位置。/ Open and present the panel; a failure leaves the reading position unchanged.
pn_status_t pn_jump_ui_open(pn_jump_ui_t *ui,pn_reader_app_t *reader,pn_reader_present_fn present,void *ctx);
pn_status_t pn_jump_ui_open_epub(pn_jump_ui_t *ui,pn_epub_app_t *epub,pn_reader_present_fn present,void *ctx);
/// 命令：CANCEL/CONFIRM/RETRY或STEP+0..3。CONFIRM成功或CANCEL后面板关闭（active=false）。
/// Commands: CANCEL/CONFIRM/RETRY or STEP+0..3. The panel closes (active=false) after a successful CONFIRM or a CANCEL.
pn_status_t pn_jump_ui_event(pn_jump_ui_t *ui,int command,uint64_t now,pn_reader_present_fn present,void *ctx);
/// 重画面板。/ Repaint the panel.
pn_status_t pn_jump_ui_present(pn_jump_ui_t *ui,pn_reader_present_fn present,void *ctx);
/// 命中返回命令，空白-1。/ Hit test returning a command, or -1 for blank space.
int pn_jump_ui_hit(const pn_jump_ui_t *ui,int x,int y);
/// 与模型无关的固定面板命中，用于合并不会隐去离轨的移动。/ Fixed panel hit without model access, allowing motion merges that preserve track exits.
int pn_jump_ui_target(int x,int y);
/// 消费一个接触边沿；轨道结束只提交草稿，普通按钮返回独立命令。/ Consume a contact edge; track release only settles the draft, while buttons return a separate command.
int pn_jump_ui_pointer(pn_jump_ui_t *ui,pn_jui_pointer_t phase,int x,int y,bool endpoint);
/// 刷新最新待显示草稿。partial只借用预览区域，normal用于需要重画按钮或恢复的情况。/ Refresh the latest draft. Partial borrows the preview region; normal handles button changes and recovery.
pn_status_t pn_jump_ui_preview_tick(pn_jump_ui_t *ui,uint64_t now,pn_reader_present_fn partial,pn_reader_present_fn normal,void *ctx);
/// 离书/锁屏时清状态，不改阅读位置。/ Clear state when leaving the book or locking, without moving the reading position.
void pn_jump_ui_close(pn_jump_ui_t *ui);
