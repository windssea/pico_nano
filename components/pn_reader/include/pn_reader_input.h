/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读手势与按钮的一次提交识别器，设备和PC共用。
 * English: single-commit reader gesture/button recognizer shared by device and PC.
 * 冻结：多点/读错取消，滑出按钮不再触发；两次空采样确认释放。
 * Frozen: multitouch/read errors cancel; leaving a button prevents activation; two empty samples confirm release.
 */
#pragma once
#include "pn_reader_app.h"
#include "pn_input_prefs.h"
/// 翻页偏好；全零为默认（右手、左右翻页、滑动与边缘点按开启、含上下栏）。/ Page-turn preferences; all zero is the default (right hand, horizontal turns, swipe and edge taps on, bars shown).
typedef struct {
    bool left_hand; ///< 左手：左边缘下一页、右边缘上一页（左右翻页模式）/ Left hand: left edge next, right edge previous (horizontal mode)
    bool no_swipe; ///< 关闭滑动翻页 / Disable swipe turns
    bool no_edge_tap; ///< 关闭点按翻页 / Disable tap turns
    bool no_keys; ///< 关闭三键翻页（调用方使用）/ Disable key turns (used by callers)
    bool vertical_turn; ///< 上下翻页模式：上滑/点下半屏下一页，下滑/点上半屏上一页 / Vertical turn mode: swipe up or tap bottom half for next, swipe down or tap top half for previous
    bool full_screen; ///< 去上下栏全屏模式：整屏0..1215均响应翻页 / Bar-less full-screen mode: entire 0..1215 height accepts page turns
    bool vertical_layout; ///< 竖排阅读布局：排除左右状态栏带而非横排上下栏 / Vertical reading layout: exclude side status rails instead of horizontal top/bottom bars
    uint16_t left_bar; ///< 竖排左侧状态栏排除宽度（px）/ Vertical left status rail exclusion width in px
    uint16_t right_bar; ///< 竖排右侧状态栏排除宽度（px）/ Vertical right status rail exclusion width in px
    bool use_gestures; ///< 启用自定义屏幕手势、触控区与长按行为（默认false保持旧调用零变）/ Enable custom gestures, tap zones & long-press mode (default false preserves legacy callers)
    pn_gesture_prefs_t gestures; ///< 自定义手势、触控区域与长按模式 / Custom gestures, tap-zone scheme and long-press mode
} pn_reader_input_config_t;
#define PN_READER_LONG_PRESS_MS 450u ///< 正文长按查词触发时长（毫秒）/ Long-press duration (ms) for dictionary lookup
typedef struct {
    pn_reader_input_config_t config; ///< 当前偏好，可随时替换 / Current preferences, replaceable at any time
    int start_x,start_y,last_x,last_y; ///< 手势起止坐标 / Gesture start and last coordinates
    int region; ///< 按钮或正文区域 / Button or content region
    unsigned empty_samples; ///< 稳定空采样 / Stable empty samples
    bool down,cancelled,blocked; ///< 手势与取消状态 / Gesture and cancellation state
    uint64_t down_ms; ///< 按下时间戳（毫秒）/ Press start timestamp in ms
    bool long_fired; ///< 本次按压已触发长按查词 / Long-press lookup already fired for this press
    bool last_tap; ///< 最近一次 feed 抬起判定为正文轻点（不含滑动与长按，即使关闭点按翻页也为真）/ True when the latest feed release was a plain body tap (excludes swipes/long-press, even with no_edge_tap)
} pn_reader_input_t;
typedef struct {
    int x,y; ///< 本次接触起点 / Initial contact position
    unsigned view; ///< 按下时所在一级页 / Root view at press
    bool down,blocked,claimed; ///< 跟踪、取消与已接管标志 / Tracking, cancelled and claimed state
} pn_root_swipe_t;
/// 底栏与已绑定的滑动共用起点时，切页等抬手。/ Defer tab switches to release when a bound swipe can start on the bottom bar.
bool pn_root_swipe_delays_nav(const pn_gesture_prefs_t *prefs);
/// 一级页只接管锁屏和全刷，view 为零表示离开一级页。/ Root views claim lock and refresh only. A zero view means the root is inactive.
bool pn_root_swipe_feed(pn_root_swipe_t *swipe,const pn_gesture_prefs_t *prefs,unsigned view,unsigned count,int x,int y,bool valid,bool ending,pn_reader_action_t *action);
/// 初始零状态；count为活动触点，invalid或多点必须等全部释放。
/// Initially zero; count is active contacts; invalid/multitouch requires full release.
bool pn_reader_input_feed(pn_reader_input_t *input,unsigned count,int x,int y,bool valid,pn_reader_action_t *action);
/// 带毫秒时间戳的输入投喂：在正文区静止按压满 PN_READER_LONG_PRESS_MS 时立即触发 PN_APP_LOOKUP，并屏蔽随后抬起翻页。
/// Timestamped input feed: fires PN_APP_LOOKUP after holding still in the body for PN_READER_LONG_PRESS_MS and suppresses the subsequent release turn.
bool pn_reader_input_feed_timed(pn_reader_input_t *input,unsigned count,int x,int y,bool valid,uint64_t now_ms,pn_reader_action_t *action);
/// 带硬件抬手终点标志的时间戳投喂：首次空采样携带 UP 终点坐标时先更新终点再确认释放，避免快滑丢位移且不被重复 UP 重置释放计数。
/// Timestamped feed with hardware release-endpoint flag: applies the first UP endpoint before release settling so quick swipes retain displacement without resetting release on repeated UP reports.
bool pn_reader_input_feed_timed_ex(pn_reader_input_t *input,unsigned count,int x,int y,bool valid,bool ending,uint64_t now_ms,pn_reader_action_t *action);
/// 切页/睡眠/字体重载时取消，不允许同一手指释放误提交。
/// Cancel on page/sleep/font reload, preventing the same finger's release from committing.
void pn_reader_input_cancel(pn_reader_input_t *input);
