/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：同源设置（一级页）：字体、壁纸、按键与手势、刷新与屏幕、存储与关于。
 * English: shared Settings root tab: fonts, wallpaper, keys and gestures, refresh and screen, storage and about.
 * 冻结：开关立即保存，失败保持旧值；子页面由调用方打开。/ Frozen: switches save immediately and keep old values on failure; sub-pages are opened by the caller.
 */
#pragma once
#include "pn_display.h"
#include "pn_font.h"
#include "pn_input_prefs.h"
#include "pn_network_store.h"
#include "pn_ble_turner.h"
#include "pn_shelf_prefs.h"
#include "pn_home_prefs.h"
#include "pn_landscape_prefs.h"
#include "pn_orientation.h"
#include "pn_style.h"
#define PN_SETUI_BACK 1
#define PN_SETUI_WALLPAPER 2
#define PN_SETUI_FONTS 3
#define PN_SETUI_LAN 4 ///< 局域网传书（仅已保存家庭网络时出现）/ LAN transfer (shown only when a home network is saved)
#define PN_SETUI_KEYS 5 ///< 打开“按键与手势” / Open "keys and gestures"
#define PN_SETUI_QUICK_OPEN 1200 ///< 首页配置 / Home shortcuts
#define PN_SETUI_SCAN 1310 ///< 竖带扫描 / Vertical scan
#define PN_SETUI_PUSH 1312 ///< 1312..1314 推荐、全白、自适应 / Recommended, full, adaptive
#define PN_SETUI_SAME_PAGE_PUSH 1315 ///< 1315 关、1316 开：直接/水波纹/扫描每页当页补白 / 1315 off, 1316 on: same-page white-push for direct/ripple/scan
/// 扫描覆盖：0 沿用原有翻页方式，1 扫描。/ Use the stored turn mode unless scan is selected.
unsigned pn_settings_scan_enabled(void);
/// 正文次翻补白比例：0 推荐，1 全白，2 自适应。/ Reading next-turn push ratio: recommended, full, adaptive.
unsigned pn_settings_white_push(void);
/// 当页补白开关（直接/水波纹/扫描生效）：false 仅全刷后首翻当页补白，true 每页当页补白。
/// Same-page white-push toggle (direct/ripple/scan): false for post-clean first turn only, true for every turn.
bool pn_settings_same_page_push(void);
#define PN_SETUI_LAB 1300 ///< 打开刷新实验室 / Open refresh lab
#define PN_SETUI_LAB_MODE 1301 ///< 1301..1303 四档、文字、错行 / Four levels, text, staggered text
#define PN_SETUI_LAB_GROUP 1308 ///< 切换实验 / Cycle experiments
#define PN_SETUI_LAB_SWAP 1304 ///< 轮换四栏 / Rotate columns
#define PN_SETUI_LAB_RUN 1305 ///< 重做标准对比 / Repeat controlled comparison
#define PN_SETUI_LAB_PAGES 1307 ///< 连续翻页对照 / Continuous page comparison
#define PN_SETUI_LAB_REF 1306 ///< 同图整刷参考 / Full refresh reference
#define PN_SETUI_REFRESH 6 ///< 打开“刷新与屏幕” / Open "refresh and screen"
#define PN_SETUI_ABOUT 7 ///< 打开“存储与关于” / Open "storage and about"
#define PN_SETUI_TOGGLE 8 ///< 加0–3对应左手/滑动/边缘点按/三键（在“按键与手势”页）/ Plus 0–3 for hand/swipe/edge taps/keys (on the keys page)
#define PN_SETUI_LEVEL 12 ///< 加0–2对应均衡/清晰/省电刷新策略 / Plus 0–2 for the balanced/crisp/saver refresh policy
#define PN_SETUI_FULL_REFRESH 15 ///< 立即整屏刷新本页 / Fully refresh this page now
#define PN_SETUI_SHELF 16 ///< 底栏“书架”（request）/ Bottom-bar Shelf (request)
#define PN_SETUI_TRANSFER 17 ///< 底栏“传书”（request）/ Bottom-bar Transfer (request)
#define PN_SETUI_THEME 1320 ///< 1320..1323 默认、素纸、藏书票、羊年 / Default, Plain, Bookplate, Sheep
#define PN_SETUI_SYSTEM_DEPTH 903 ///< 903..905 系统文字深浅 / Interface darkness presets
#define PN_SETUI_CHAPTER_PERCENT 906 ///< 本章百分比 / Chapter percentage
#define PN_SETUI_CHAPTER_PAGES 907 ///< 本章页码 / Chapter pages
#define PN_SETUI_BANNER_DEPTH 908 ///< 908..911 首页横幅颜色深浅（浅/标准/深/原图）/ 908..911 Home banner shade (light/standard/dark/raw)
#define PN_SETUI_BANNER_HIDE_TEXT 912 ///< 切换隐藏首页横幅文字 / Toggle Home banner text visibility
#define PN_SETUI_SYSTEM_SIZE 900 ///< 900..902 系统字号 / System text size presets
#define PN_SETUI_APPEARANCE 18 ///< 打开书架外观 / Open shelf appearance
#define PN_SETUI_COLUMNS 19 ///< 加0或1选择3或4列 / Plus zero or one for three or four columns
#define PN_SETUI_HOME 25 ///< 底栏首页请求 / Bottom-bar home request
#define PN_SETUI_STYLE_PAPER 980 ///< 纸页书架 / Paper shelf
#define PN_SETUI_SHELF_CORNERS 1075 ///< 直角或圆角 / Square or rounded corners
#define PN_SETUI_SHELF_TITLE 1077 ///< 隐藏或显示书名 / Hide or show titles
#define PN_SETUI_SHELF_RESET 1079 ///< 恢复当前横屏样式默认 / Restore current landscape style defaults
#define PN_SETUI_STYLE 21 ///< 加0至3选择书架样式 / Plus zero through three for a shelf style
#define PN_SETUI_TURN 26 ///< 加0直接（优化消残影）、加1水波纹翻页 / Plus 0 direct (anti-ghost), plus 1 ripple turns
#define PN_SETUI_TURN_CRISP 122 ///< 高清无闪翻页（完整48相GL16+静默白推）/ Flash-free crisp turns (full 48-phase GL16 + white-push)
#define PN_SETUI_TURN_FAST 123 ///< 极速翻页（20相DU二值快翻）/ Fast binary turns (20-phase DU)
#define PN_SETUI_TIME 29 ///< 日期与时间子页 / Date and time page
#define PN_SETUI_TIME_SYNC 30 ///< 请求联网对时，由控制层处理 / Request network synchronization from the controller
#define PN_SETUI_TIME_CANCEL 31 ///< 请求结束对时 / Request cancellation of synchronization
#define PN_SETUI_UPDATE 32 ///< 系统更新子页 / System update page
#define PN_SETUI_UPDATE_CHECK 33 ///< 只检查新版本 / Check for a new version only
#define PN_SETUI_UPDATE_INSTALL 34 ///< 用户确认下载并写入非活动槽 / User confirms download into the inactive slot
#define PN_SETUI_UPDATE_REBOOT 35 ///< 校验成功后确认提交启动及重启 / Confirm boot commit/restart after verification
#define PN_SETUI_UPDATE_CANCEL 36 ///< 取消并等待完整停止 / Cancel and await complete shutdown
#define PN_SETUI_WIFI 37 ///< 打开“WiFi 网络”子页 / Open the WiFi network page
#define PN_SETUI_WIFI_SCAN 960 ///< 枚举附近网络 / Scan for nearby networks
#define PN_SETUI_WIFI_SCAN_PICK 961 ///< 加结果行号 / Add scan result row index
#define PN_SETUI_WIFI_ADD 944 ///< 添加新网络 / Add a network
#define PN_SETUI_WIFI_SELECT 945 ///< 加保存列表索引切换网络 / Plus saved index to select a network
#define PN_SETUI_WIFI_EDIT 38 ///< 开始输入网络名称与密码 / Start entering a network name and password
#define PN_SETUI_WIFI_FORGET 39 ///< 忘记网络，需再点一次确认 / Forget the network after a second confirming tap
#define PN_SETUI_WIFI_NEXT 40 ///< 名称页下一步，密码页保存 / Next on the name step, save on the password step
#define PN_SETUI_WIFI_CLEAR 41 ///< 清空当前输入框 / Clear the current field
#define PN_SETUI_WIFI_REVEAL 42 ///< 显示/隐藏密码 / Show or hide the password
#define PN_SETUI_KB_SHIFT 43 ///< 键盘大小写 / Keyboard case latch
#define PN_SETUI_KB_LAYER 44 ///< 键盘字母/符号层 / Keyboard letter/symbol layer
#define PN_SETUI_KB_DELETE 45 ///< 删除末位字符 / Delete the last character
#define PN_SETUI_WIFI_TEST 46 ///< 请求控制层用候选凭据测试连接 / Ask the controller to test the candidate credentials
#define PN_SETUI_WIFI_TEST_CANCEL 47 ///< 取消测试（请求或命令）/ Cancel the test (request or command)
#define PN_SETUI_WIFI_FORCE 48 ///< 测试失败后仍然保存 / Save anyway after a failed test
#define PN_SETUI_INDEX_WAIT 49 ///< 首次开书等待整书索引 / Wait for whole-book indexing before the first open
#define PN_SETUI_VERTICAL_TURN 50 ///< 切换上下翻页模式（关闭左右翻页，开启上下翻页）/ Toggle vertical page-turn mode (off horizontal, on vertical)
#define PN_SETUI_GLOBAL_STYLE 51 ///< 打开“全局排版”子页 / Open the global typesetting sub-page
#define PN_SETUI_GSTYLE_PRESET 52 ///< 52..54对应舒适/紧凑/大字全局预设 / 52..54 for comfortable/compact/large global presets
#define PN_SETUI_DIRECTION 850 ///< 切换阅读方向 / Toggle reading direction
#define PN_SETUI_DIRECTION_H 851 ///< 设为横排阅读 / Set horizontal reading direction
#define PN_SETUI_DIRECTION_V 852 ///< 设为竖排阅读 / Set vertical reading direction
#define PN_SETUI_GSTYLE_TAB 854 ///< 854..855切换排版分页（0基础排版/1样式与显示）/ 854..855 switch typesetting tabs (0 basic / 1 style & display)
#define PN_SETUI_LOCK 860 ///< 打开「锁屏与唤醒」二级页 / Open the "Lock & Wake" sub-page
#define PN_SETUI_KEYS_TAB 862 ///< 862..865切换「翻页与按键」四页签（0屏下三键/1屏幕手势/2触控区域/3摘录自翻）/ 862..865 switch "Page Turn & Keys" 4 tabs
#define PN_SETUI_ABOUT_TAB 866 ///< 866..867切换「时间、更新与关于」双页签（0时间与更新/1设备与存储）/ 866..867 switch "Time, Update & About" 2 tabs
#define PN_SETUI_FONTS_TAB 868 ///< 界面页签 / Display tab
#define PN_SETUI_SHELF_TAB 1085 ///< 书架页签 / Shelf tab
#define PN_SETUI_SPINE 1086 ///< 1086..1089 显示、描边、背景、封面 / Visibility, outline, background, cover
#define PN_SETUI_LOCK_TAB 869 ///< 当前「锁屏与唤醒 → 锁屏与唤醒」左页签 / Active left tab on "Lock & Wake"
#define PN_SETUI_GSTYLE_BARS 55 ///< 全局去上下栏开关 / Toggle global hide top/bottom bars
#define PN_SETUI_GSTYLE_RESET 56 ///< 恢复全局默认排版 / Reset global default typesetting
#define PN_SETUI_GSTYLE_ADJ 60 ///< 60..75对应8项全局排版减/加 / 60..75 for dec/inc of 8 global style controls
#define PN_SETUI_HOME_MOTTO 76 ///< 打开“主页左上角文案”子页 / Open the Home top-left motto sub-page
#define PN_SETUI_MOTTO_RESET 77 ///< 恢复默认PicoNano文案 / Reset top-left motto to PicoNano
#define PN_SETUI_MOTTO_EDIT 78 ///< 打开键盘自定义主页文案 / Open on-screen keyboard to edit motto
#define PN_SETUI_MOTTO_SAVE 79 ///< 保存键盘输入的主页文案 / Save keyboard-entered motto
#define PN_SETUI_MOTTO_CLEAR 80 ///< 清空主页文案输入框 / Clear motto entry field
#define PN_SETUI_MOTTO_PRESET 81 ///< 81..86对应6条中文名言预设 / 81..86 for 6 Chinese reading-motto presets
#define PN_SETUI_HOME_BANNER 88 ///< 打开“正在阅读上方背景”选图子页 / Open Home top banner picker sub-page
#define PN_SETUI_BANNER_DEFAULT 89 ///< 恢复默认山水背景 / Restore default Home mountain banner
#define PN_SETUI_BANNER_PREV 90 ///< 背景图列表上一页 / Previous banner image page
#define PN_SETUI_BANNER_NEXT 91 ///< 背景图列表下一页 / Next banner image page
#define PN_SETUI_BANNER_ITEM 92 ///< 92..96对应本页5张可选背景图 / 92..96 for 5 banner image choices on current page
#define PN_SETUI_GSTYLE_IMAGES 98 ///< 全局书内图片开关 / Toggle global hide book images
#define PN_SETUI_GSTYLE_MARGINS 99 ///< 打开全局边距详调子页 / Open global 4-side margins sub-page
#define PN_SETUI_GSTYLE_MARGINS_RESET 100 ///< 重置全局四周边距 / Reset global 4-side margins
#define PN_SETUI_GSTYLE_BG 101 ///< 打开全局阅读背景选择子页 / Open global reading background sub-page
#define PN_SETUI_GSTYLE_EXT 102 ///< 102..107对应阅读线/阅读线深浅/上下位置减加 / 102..107 for reading line/shade/offset dec/inc
#define PN_SETUI_GSTYLE_BG_ITEM 108 ///< 内置阅读背景项 / Built-in reading background slots
#define PN_SETUI_GSTYLE_BG_EXTERNAL 600 ///< 当前页的六个存储卡背景项 / Six card background slots on the current page
#define PN_SETUI_GSTYLE_BG_PREV 606 ///< 上一页存储卡背景 / Previous card background page
#define PN_SETUI_GSTYLE_BG_NEXT 607 ///< 下一页存储卡背景 / Next card background page
#define PN_SETUI_GSTYLE_CHAPTER 120 ///< 打开全局“阅读线与章节”详调子页 / Open global reading-guide and chapter sub-page
#define PN_SETUI_GSTYLE_CHAPTER_RESET 121 ///< 重置全局阅读线扩展与章节/页脚设置 / Reset global extended guide and chapter/footer options
#define PN_SETUI_GSTYLE_MADJ 260 ///< 260..275对应8项全局四周边距减加（0..3正文上下左右，4..7背景上下左右）/ 260..275 for 8 global margin dec/inc controls
#define PN_SETUI_GSTYLE_CADJ 280 ///< 280..295对应8项全局阅读线与章节/页脚减加 / 280..295 for 8 global guide/chapter/footer controls
#define PN_SETUI_KB_IME_BASE 300 ///< 300..360映射全拼中文键盘功能/候选/标点码（300 + (-key)）/ 300..360 map Chinese Pinyin IME function/candidate/punctuation codes (300 + (-key))
#define PN_SETUI_AUTO_LOCK 370 ///< 加0–4对应自动锁屏时间档位（1/5/10/30分钟、从不）/ Plus 0–4 for auto-lock timeout presets (1/5/10/30 min, never)
#define PN_SETUI_STATUS_BAR 380 ///< 打开可视化“状态栏设置”子页 / Open visual status-bar settings sub-page
#define PN_SETUI_SBAR_SLOT 381 ///< 381..385点击状态栏预览的5个插槽 / 381..385 tap one of 5 preview status-bar slots
#define PN_SETUI_SBAR_PICK 386 ///< 386..392选择插槽内容（0..6）/ 386..392 pick slot content
#define PN_SETUI_SBAR_POS 393 ///< 393..395状态栏位置（上方/下方/关闭）/ 393..395 position (top/bottom/off)
#define PN_SETUI_SBAR_FONT_DEC 396 ///< 状态栏字号减1px / Decrease bar font size by 1 px
#define PN_SETUI_SBAR_FONT_INC 397 ///< 状态栏字号加1px / Increase bar font size by 1 px
#define PN_SETUI_SBAR_PROG 398 ///< 398..400进度条模式（全书/本章/关闭）/ 398..400 progress bar (book/chapter/off)
#define PN_SETUI_SBAR_MARGIN_DEC 401 ///< 上栏屏边距减一步 / Decrease upper edge spacing by one step
#define PN_SETUI_SBAR_MARGIN_INC 402 ///< 上栏屏边距加一步 / Increase upper edge spacing by one step
#define PN_SETUI_SBAR_BOTTOM_MARGIN_DEC 1058 ///< 下栏屏边距减 / Decrease lower edge spacing
#define PN_SETUI_SBAR_BOTTOM_MARGIN_INC 1059 ///< 下栏屏边距加 / Increase lower edge spacing
#define PN_SETUI_SBAR_SIDE 1050 ///< 1050..1057 上栏再下栏，各左减/加、右减/加 / Left and right decrease/increase for upper then lower bar
#define PN_SETUI_SBAR_RESET 403 ///< 恢复默认经典双栏 / Restore default dual-bar status layout
#define PN_SETUI_SBAR_STEP 405 ///< 405..407 状态栏距屏倍率 / Status bar edge step multipliers
#define PN_SETUI_SBAR_MODAL_CLOSE 404 ///< 关闭状态栏插槽选择弹窗 / Dismiss slot picker modal
#define PN_SETUI_GESTURES 410 ///< 打开可视化“屏幕手势”线框页 / Open visual screen-gesture wireframe sub-page
#define PN_SETUI_GSLOT 411 ///< 411..419点击9个手势方位胶囊 / 411..419 tap one of 9 gesture wireframe slots
#define PN_SETUI_GACT_PICK 420 ///< 420..432在弹窗中选择手势动作 / 420..432 pick gesture action in modal
#define PN_SETUI_GMODAL_CLOSE 459 ///< 关闭手势动作选择弹窗 / Dismiss gesture action modal
#define PN_SETUI_TAP_ZONES 433 ///< 打开“阅读触控区域”可视化选择页 / Open visual tap-zone picker sub-page
#define PN_SETUI_TAP_ZONE_PICK 480 ///< 480..486选择7种触控区方案 / 480..486 pick 7 tap-zone schemes
#define PN_SETUI_KEY_HIGHLIGHT 437 ///< 打开“三键、摘录与自动翻页”子页 / Open bottom keys, highlight & auto-turn sub-page
#define PN_SETUI_KEY_MAP 438 ///< 438..441底部三键映射（默认/反手/双下页/关闭）/ 438..441 bottom 3-key map
#define PN_SETUI_KEY2_SHORT 470 ///< 470..474中键短按快捷动作（0首页默认/1菜单/2全刷/3书签/4自翻）/ 470..474 KEY2 short shortcut (0 home default .. 4 auto-turn)
#define PN_SETUI_KEY2_LONG 475 ///< 475..479中键长按动作（阅读时：0锁屏默认/1菜单/2排版/3首页/4关闭）/ 475..479 reading-body KEY2 long action (0 lock default .. 4 off)
#define PN_SETUI_LP_MODE 490 ///< 490..493正文长按行为（查词/摘录/关闭/双选浮条）/ 490..493 long-press mode
#define PN_SETUI_SWIPE_TURN 496 ///< 496..498滑动翻页方向（左右/上下/关闭）/ 496..498 swipe page-turn mode (LR/TB/off)
#define PN_SETUI_MIDDLE_HOLD_WAKE 610 ///< 长按中键唤醒 / Hold middle key to wake
#define PN_SETUI_DOUBLE_TAP_WAKE 609 ///< 锁屏双击唤醒开关 / Double-tap wake toggle
#define PN_SETUI_SHAKE_TOGGLE 500 ///< 体感晃动翻页开关（默认关闭）/ Shake-to-turn toggle (default off)
#define PN_SETUI_ROOT_EFFECT 674 ///< 674..675 一级页直接/水波纹 / Root tabs direct or ripple
#define PN_SETUI_SHAKE_SENS 670 ///< 670..673体感灵敏度（低/中/高/极高）/ 670..673 shake sensitivity (low/med/high)
#define PN_SETUI_GSTYLE_GUIDE 504 ///< 打开全局半屏“阅读线微调”子页 / Open global half-screen reading-line micro-editor
#define PN_SETUI_GSTYLE_GUIDE_STYLE 505 ///< 505..508全局阅读线样式（0关闭/1虚线/2点线/3实线）/ 505..508 global guide style (off/dash/dot/solid)
#define PN_SETUI_GSTYLE_GUIDE_ADJ 510 ///< 510..521全局阅读线6项微调减加（粗细/深浅/长度/间隔/偏移/对齐）/ 510..521 global guide 6-control steppers
#define PN_SETUI_GSTYLE_GUIDE_RESET 522 ///< 重置全局阅读线全部参数 / Reset all global reading-line parameters
#define PN_SETUI_GSTYLE_PREVIEW 523 ///< 打开全局排版 1:1 全屏预览（轻点返回）/ Open 1:1 full-screen global typesetting preview (tap to return)
#define PN_SETUI_GSTYLE_QUOTE 524 ///< 打开全局引号格式 / Open global quotation formatting
#define PN_SETUI_GSTYLE_QUOTE_RESET 525 ///< 恢复默认引号格式 / Reset quotation formatting
#define PN_SETUI_GSTYLE_FONTS 527 ///< 从排版页打开全局正文字体管理 / Open global body fonts from typesetting
#define PN_SETUI_GSTYLE_FONT 526 ///< 选择全局标题或引号字体 / Choose a global title or quote font
#define PN_SETUI_GSTYLE_DESIGNS 569 ///< 打开章节样式图览 / Open chapter design gallery
#define PN_SETUI_GSTYLE_DESIGN_PICK 570 ///< 图览中选择样式 / Select gallery design by ID
#define PN_SETUI_GSTYLE_FONT_PICK 550 ///< 全局字体选择页命令 / Global font picker commands
#define PN_SETUI_GSTYLE_TYPE_ADJ 530 ///< 标题与引号调节按钮起点 / First heading and quotation adjustment command
#define PN_SETUI_AUTO_TURN_DEC 448 ///< 减小自动翻页间隔 / Decrease auto-turn interval
#define PN_SETUI_AUTO_TURN_INC 449 ///< 增大自动翻页间隔 / Increase auto-turn interval
#define PN_SETUI_MOTTO_EXCERPTS 450 ///< 打开“从我的摘录中选择左上角文案”子页 / Open excerpt picker for Home top-left motto
#define PN_SETUI_MOTTO_EXCERPT_PREV 451 ///< 摘录文案列表上一页 / Previous excerpt motto page
#define PN_SETUI_MOTTO_EXCERPT_NEXT 452 ///< 摘录文案列表下一页 / Next excerpt motto page
#define PN_SETUI_MOTTO_EXCERPT_ITEM 453 ///< 453..458 选择本页第 0..5 条摘录设为左上角文案 / 453..458 apply excerpt 0..5 as top-left motto
#define PN_SETUI_SBAR_POS_DUAL 460 ///< 选择自定义上下双栏模式 / Select customizable dual top+bottom status bars
#define PN_SETUI_SBAR_BSLOT 461 ///< 461..465 点击双栏模式底栏的5个插槽 / 461..465 tap one of 5 bottom-bar slots in dual mode
#define PN_SETUI_GSTYLE_MSTEP 466 ///< 466..468 全局边距步进倍率（×1=2px / ×5=10px / ×10=20px）/ 466..468 global margin step multiplier (x1/x5/x10)
#define PN_SETUI_CHAR 128 ///< 加可打印ASCII（32–126）输入一个字符 / Plus printable ASCII (32–126) types one character
#define PN_SETUI_NET_TAB 1000 ///< 1000..1001 切换「网络与蓝牙」双页签（0 WiFi 网络 / 1 蓝牙翻页器）/ Switch Network & Bluetooth 2 tabs (0 WiFi / 1 BLE)
#define PN_SETUI_BLE_TOGGLE 1002 ///< 切换「启用蓝牙翻页器」总开关 / Toggle master BLE page-turner switch
#define PN_SETUI_BLE_PEER 1004 ///< 1004..1007 选中已配对设备槽 0..3 / Select paired peer slot 0..3
#define PN_SETUI_BLE_CONNECT 1008 ///< 连接或断开当前选中的已配对设备 / Connect or disconnect selected paired peer
#define PN_SETUI_BLE_LEARN 1009 ///< 进入当前 READY 设备的 16 B 按键配置向导 / Open 16 B key-config wizard for selected READY peer
#define PN_SETUI_BLE_FORGET 1010 ///< 打开忘记设备二次确认弹窗 / Open forget confirmation modal
#define PN_SETUI_BLE_FORGET_OK 1011 ///< 确认忘记选中设备 / Confirm forgetting selected peer
#define PN_SETUI_BLE_FORGET_CANCEL 1012 ///< 取消忘记弹窗 / Dismiss forget modal
#define PN_SETUI_BLE_SCAN 1013 ///< 进入或重启 15 秒扫描附近翻页器 / Enter or restart 15 s nearby scan
#define PN_SETUI_BLE_SCAN_STOP 1014 ///< 停止进行中的扫描 / Stop active scan
#define PN_SETUI_BLE_SCAN_FILTER 1015 ///< 1015 翻页器优先 / 1016 所有设备 / Scan filter (0 turner-first / 1 all)
#define PN_SETUI_BLE_SCAN_PICK 1018 ///< 1018..1023 点选当前页扫描结果 0..5 / Pick visible scan row 0..5
#define PN_SETUI_BLE_SCAN_PREV 1024 ///< 扫描列表上一组 / Previous scan page
#define PN_SETUI_BLE_SCAN_NEXT 1025 ///< 扫描列表下一组 / Next scan page
#define PN_SETUI_BLE_PAIR_ACCEPT 1026 ///< 确认 Just Works 配对弹窗 / Accept Just Works pairing prompt
#define PN_SETUI_BLE_PAIR_REJECT 1027 ///< 拒绝或取消当前配对弹窗 / Reject or cancel active pairing prompt
#define PN_SETUI_BLE_LEARN_RETRY 1028 ///< 按键配置：重新录入当前步骤 / Key config: retry current step
#define PN_SETUI_BLE_LEARN_NEXT 1029 ///< 按键配置：继续 / 跳过 / 保存 / Key config: continue / skip / save
#define PN_SETUI_BLE_LEARN_DEFAULT 1034 ///< 打开「恢复本设备默认解码」确认弹窗 / Open restore-default confirmation
#define PN_SETUI_BLE_LEARN_DEFAULT_OK 1035 ///< 确认恢复默认解码 / Confirm restoring default decoding
#define PN_SETUI_BLE_LEARN_DEFAULT_CANCEL 1036 ///< 取消恢复默认或放弃草稿弹窗 / Cancel restore-default or discard modal
#define PN_SETUI_BLE_LEARN_DISCARD_OK 1037 ///< 确认放弃未保存的学习草稿并返回 / Confirm discarding unsaved learning draft
#define PN_SETUI_BLE_LEARN_OPT 1038 ///< 1038..1043 可选扩展动作，控制层接收基值 / Optional learning actions, controller receives the base value
#define PN_SETUI_HOME_RECENT_STYLE 1044 ///< 1044..1047 选择首页最近阅读样式 / Select Home recent reading style
#define PN_SETUI_HOME_RHYTHM 1048 ///< 1048..1049 选择首页阅读节奏样式 / Select Home reading rhythm style
#define PN_SETUI_ORIENT_PORTRAIT 1060 ///< 请求切换屏幕方向为竖屏 / Request portrait screen orientation
#define PN_SETUI_ORIENT_LAND_R 1061 ///< 请求切换屏幕方向为横屏·右手 / Request right-hand landscape orientation
#define PN_SETUI_ORIENT_CONFIRM 1062 ///< 确认切换屏幕方向并落盘重启 / Confirm orientation change, persist, and restart
#define PN_SETUI_ORIENT_CANCEL 1063 ///< 取消切换屏幕方向弹窗 / Dismiss orientation switch confirmation modal
#define PN_SETUI_COLUMN_SINGLE 1064 ///< 横屏分栏布局：单栏 / Landscape column layout: single column
#define PN_SETUI_COLUMN_DUAL 1065 ///< 横屏分栏布局：双栏 / Landscape column layout: dual column
#define PN_SETUI_DIVIDER 1066 ///< 1066..1068 双栏中缝线（0细线/1古籍双线/2隐藏）/ Dual-column divider (thin/classic/none)
#define PN_SETUI_ORIENT_LAND_L 1069 ///< 请求切换屏幕方向为横屏·左手（180°）/ Request left-hand landscape orientation (180 deg)
#define PN_SETUI_VERT_FLIP_TURN 1070 ///< 切换竖排顺向翻页开关 / Toggle vertical natural-order page turns
#define PN_SETUI_LAND_COLUMNS 1071 ///< 1071..1072 横屏书架每行本数（5列/6列）/ Landscape shelf columns (5 or 6)
#define PN_SETUI_GUTTER_DEC 1073 ///< 减小双栏间距（步进 8px，最小 16px）/ Decrease dual-column gutter (-8 px, min 16 px)
#define PN_SETUI_GUTTER_INC 1074 ///< 增大双栏间距（步进 8px，最大 120px）/ Increase dual-column gutter (+8 px, max 120 px)

/// 蓝牙设置页向控制层提交的目标参数（只读副本，无内部指针）。/ Target parameters emitted by BLE settings to the controller.
typedef struct {
    uint8_t peer_slot;             ///< 目标已配对槽（0..3，0xFF 无）/ Target paired slot (0..3, 0xFF none)
    pn_bt_addr_t addr;             ///< 扫描点选设备的稳定地址 / Stable address of picked scan item
    char name[PN_BT_NAME_MAX];     ///< 扫描点选设备名称 / Name of picked scan item
    bool has_hid;                  ///< 扫描项是否广播 HID / Whether picked scan item advertises HID
    pn_bt_action_t opt_action;     ///< 学习可选动作 / Selected optional learning action
} pn_settings_ble_req_t;
typedef struct {
    char message[160]; ///< 端口提供的真实阶段/错误 / Actual phase/error supplied by the port
    char version[32]; ///< 已签名校验的候选版本 / Signature-verified candidate version
    bool determinate; ///< 已获得真实进度 / Measured progress is available
    unsigned percent; ///< 写入进度，不能代表校验或切槽完成 / Write progress, never verification or boot-commit completion
    bool available,running,install,reboot; ///< 可检查/处理中/可安装/可重启 / Can check, busy, can install, can reboot
} pn_settings_update_t;
typedef struct {
    char datetime[32]; ///< 已确认UTC格式化日期，空串为未知 / Date formatted from confirmed UTC, empty if unknown
    char message[96]; ///< 控制层任务提示 / Operation notice supplied by the controller
    bool running; ///< 对时或清理尚未结束 / Synchronization or cleanup is still running
    bool available; ///< 已保存家庭WiFi，可请求联网 / Saved home WiFi permits a network request
} pn_settings_time_t; ///< 控制层提供的时间与任务快照 / Clock and operation snapshot supplied by the controller
/// “存储与关于”页显示的信息，由调用方按实际读取填写；空串不显示猜测值。/ Information on the "storage and about" page, filled by the caller from actual reads; empty strings never show guesses.
typedef struct {char version[32];char storage[64];char internal[48];char screen[64];} pn_settings_about_t;
typedef pn_status_t (*pn_settings_present_fn)(void *,const pn_frame_t *,pn_refresh_t); ///< 与阅读呈现同签名 / Same signature as reader presentation
/// 可选预加载设置快照：控制层将内存中已缓存的偏好直接传入，避免每次打开设置重复读 10 组 LittleFS 日志。
/// Optional preloaded settings snapshot: controller passes already-cached RAM prefs so opening Settings skips redundant LittleFS journal reads.
typedef struct {
    bool has_flags;uint8_t flags;
    bool has_shelf;pn_shelf_prefs_t shelf;
    bool has_lan;char lan[PN_NETWORK_SSID_MAX+1];
    bool has_index;bool index_wait;
    bool has_vertical;bool vertical_turn;
    bool has_auto_lock;uint16_t auto_lock_minutes;
    bool has_status_bar;pn_status_bar_prefs_t status_bar;
    bool has_gestures;pn_gesture_prefs_t gestures;
    bool has_home;pn_home_prefs_t home;
    bool has_global_style;pn_style_t global_style;
    bool has_about;pn_settings_about_t about;
    pn_media_t *font_media; ///< 首帧前准备样张字体 / Prepare sample faces before first paint
    const char *font_directory; ///< 借用字体目录 / Borrowed font directory
    bool global_from_home; ///< 从首页直达全局排版 / Global typesetting opened from Home
    bool has_initial_screen;int initial_screen;uint8_t initial_tab; ///< 可选直达子页命令与分页，避免跨页签切换时闪现主页 / Optional direct-entry screen command and tab to avoid flashing root
} pn_settings_snapshot_t;
/// 可选设置主屏整页帧缓存适配器（由控制层挂接到 pn_menu_cache，不引入跨组件依赖）。
/// Optional Settings-root whole-frame cache adapter wired by the controller to pn_menu_cache without cross-component coupling.
typedef struct {
    void *ctx;
    uint8_t *(*begin)(void *ctx,uint64_t key,uint64_t aux,bool *hit,bool *same_aux);
    void (*commit)(void *ctx,uint64_t key,uint64_t aux);
    void (*abort)(void *ctx);
    uint32_t font_epoch; ///< 系统字体代次，换字后自动失效 / System font epoch for automatic cache invalidation
} pn_settings_frame_cache_t;
typedef struct {
    void *impl; ///< 初始NULL / Initially NULL
    bool active; ///< 返回后false / False after Back
    bool global_from_home; ///< 全局排版的返回来源 / Return route for global typesetting
    bool presented; ///< 最近绘制已呈现 / Latest drawing was presented
    int request; ///< 0或导航/对时请求，调用方处理后清零 / Zero or a navigation/time request; callers clear it after handling
    bool index_wait; ///< 开启等待完整索引，关闭首屏后后台构建 / Wait for a full index when on, build after the first frame when off
    bool vertical_turn; ///< false左右翻页，true上下翻页 / False for horizontal page turns, true for vertical page turns
    uint16_t auto_lock_minutes; ///< 自动锁屏时间（分钟），0表示从不自动锁屏 / Auto-lock timeout in minutes; 0 disables auto-lock
    pn_status_bar_prefs_t status_bar; ///< 当前已保存自定义状态栏配置 / Saved custom status-bar configuration
    pn_gesture_prefs_t gestures; ///< 当前已保存屏幕手势、触控区、三键与摘录偏好 / Saved gestures, tap-zone, key-map & highlight prefs
    uint8_t flags; ///< 当前已保存翻页标志 / Saved page-turn flags
    pn_shelf_prefs_t shelf; ///< 当前已保存书架外观 / Saved shelf appearance
    pn_home_prefs_t home; ///< 当前已保存主页个性化（左上角文案与顶部背景）/ Saved Home personalization (top-left motto and top banner)
    pn_landscape_prefs_t landscape; ///< 当前已保存横屏阅读与布局偏好 / Saved landscape reading and layout preferences
    pn_orientation_t pending_orientation; ///< 已确认待重启生效的新屏幕方向 / Confirmed orientation awaiting restart
    bool network_changed; ///< 本页保存或忘记了WiFi，调用方刷新网络名后清零 / WiFi was saved or forgotten here; callers refresh the network name and clear it
} pn_settings_ui_t;
/// 打开并读取翻页记录；state_media为NULL时只读默认且不能保存。/ Open and read the page-turn record; NULL state_media shows defaults without saving.
pn_status_t pn_settings_ui_open(pn_settings_ui_t *ui,pn_pool_t *pool,pn_media_t *state_media,const char *state_dir,pn_settings_present_fn present,void *ctx);
/// 可选移交同池固定UI字体并在close时归还；空槽首次创建，槽须存活到close且期间不得使用，源失效/交接前先close并释放槽。/ Optionally move a same-pool fixed UI face in and return it on close; an empty slot is created on first use, must outlive the UI and remain unused until close, and must be closed/released before source invalidation or handoff.
pn_status_t pn_settings_ui_open_cached(pn_settings_ui_t *,pn_pool_t *,pn_media_t *,const char *,pn_font_t *return_slot,pn_settings_present_fn,void *);
/// 带内存快照与主屏整页缓存的快速打开入口：跳过已缓存日志重读，命中主屏缓存时免重绘直接呈现。
/// Fast open entry with preloaded RAM snapshot and optional root frame cache: skips redundant journal I/O and reuses cached root frames.
pn_status_t pn_settings_ui_open_fast(pn_settings_ui_t *,pn_pool_t *,pn_media_t *,const char *,pn_font_t *return_slot,const pn_settings_snapshot_t *snapshot,const pn_settings_frame_cache_t *frame_cache,pn_settings_present_fn,void *);
/// 读取设置会话中最新的全局排版（用于同步控制层内存缓存）。/ Read latest global typesetting style from an open Settings session.
bool pn_settings_ui_global_style(const pn_settings_ui_t *ui,pn_style_t *out);
/// 保存成功后只重画变化的开关/分段/预览；旧提示、外部快照或显示失败后完整恢复。/ After persistence succeeds repaint changed toggles/segments/previews; restore completely after old notices, external snapshots or display failure.
pn_status_t pn_settings_ui_event(pn_settings_ui_t *ui,int command,pn_settings_present_fn present,void *ctx);
/// 重画。/ Repaint.
pn_status_t pn_settings_ui_present(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx);
/// 空闲时推进背景缩略图或一页诊断翻页。/ Advance thumbnails or one diagnostic page per idle tick.
pn_status_t pn_settings_ui_tick(pn_settings_ui_t *ui,pn_settings_present_fn present,void *ctx);
/// 命中，空白-1。/ Hit test, -1 for blank.
int pn_settings_ui_hit(const pn_settings_ui_t *ui,int x,int y);
/// 释放，幂等。/ Release idempotently.
void pn_settings_ui_close(pn_settings_ui_t *ui);
/// 从内部记录读取翻页标志，无记录得0。/ Read page-turn flags from the internal record, 0 without one.
pn_status_t pn_settings_load_flags(pn_media_t *state_media,const char *state_dir,uint8_t *flags);
/// 读取书架外观，无记录使用默认；错误保留输出。/ Load shelf appearance with defaults without a record; errors preserve output.
pn_status_t pn_settings_load_shelf(pn_media_t *state_media,const char *state_dir,pn_shelf_prefs_t *prefs);

/// 保留网络名兼容快照，不重画；网络入口已移到传书页。/ Retain the network-name compatibility snapshot without repainting; network entry lives on Transfer.
pn_status_t pn_settings_ui_set_lan(pn_settings_ui_t *ui,const char *ssid,pn_settings_present_fn present,void *ctx);
/// 填写“存储与关于”信息（不重画）。/ Fill the "storage and about" information (no repaint).
void pn_settings_ui_set_about(pn_settings_ui_t *ui,const pn_settings_about_t *about);
/// 设置日期/任务快照，不重画、不读时钟或联网。 / Set the clock/operation snapshot without painting, reading the clock or networking.
void pn_settings_ui_set_time(pn_settings_ui_t *,const pn_settings_time_t *);
/// 只复制升级快照；不联网、不写Flash或触发重启。 / Copy an update snapshot without networking, flash writes or restarting.
void pn_settings_ui_set_update(pn_settings_ui_t *,const pn_settings_update_t *);
/// 注入冻结的蓝牙视图快照；只读存储到 UI 状态，不访问射频、NVS 或 LittleFS。/ Supply a frozen BLE view model for paint-only rendering without radio or storage side effects.
void pn_settings_ui_set_ble(pn_settings_ui_t *ui,const pn_bt_view_model_t *ble);
/// 读取最近一次蓝牙 UI 请求附带的槽位/目标地址参数。/ Read the peer slot or scan target attached to the latest BLE UI request.
bool pn_settings_ui_ble_request(const pn_settings_ui_t *ui,pn_settings_ble_req_t *out);
/// 当前是否正在显示蓝牙翻页器主页签、扫描模式或学习模式。/ Whether the BLE tab, scan mode, or learning mode is currently shown.
bool pn_settings_ui_showing_ble(const pn_settings_ui_t *ui);
/// 测试中复制候选凭据；调用方用后pn_network_wipe。非测试中返回EMPTY。/ Copy the candidate credentials while testing; callers wipe them after use. EMPTY when not testing.
pn_status_t pn_settings_ui_wifi_candidate(const pn_settings_ui_t *,pn_network_credentials_t *);
/// 交回连接测试结果：OK则保存并回网络页；EMPTY找不到网络、INVALID认证失败、IO超时、BUSY无线占用、UNSUPPORTED不能测试、CANCELLED已取消，均保留输入，除取消外可选择仍然保存。
/// Report the connection test: OK saves and returns to the network page; EMPTY no network, INVALID authentication, IO timeout, BUSY radio in use, UNSUPPORTED untestable, CANCELLED; all keep the input and, except cancellation, offer saving anyway.
pn_status_t pn_settings_ui_scan_result(pn_settings_ui_t *,pn_status_t,const pn_network_scan_t *,pn_settings_present_fn,void *); ///< 交付扫描结果 / Deliver a completed scan
pn_status_t pn_settings_ui_wifi_result(pn_settings_ui_t *,pn_status_t result,pn_settings_present_fn present,void *ctx);
/// 当前子页：0首页，1翻页与按键，2屏幕刷新与方向，3时间更新与关于，4界面与书架，5锁屏与唤醒等。/ Current screen: 0 root, 1 keys, 2 refresh & orientation, 3 about/time/update, 4 appearance, 5 lock & wake, etc.
int pn_settings_ui_screen(const pn_settings_ui_t *ui);
/// 当前分页序号（带页签子页返回0..3，其余返回0）。/ Active tab index on tabbed sub-pages (0 otherwise).
int pn_settings_ui_tab(const pn_settings_ui_t *ui);
/// 当前是否正在显示「时间与更新」页签（用于控制层推送时间或OTA状态）。/ Whether the Time & Update tab is currently shown for controller clock/OTA repaints.
bool pn_settings_ui_showing_time(const pn_settings_ui_t *ui);
bool pn_settings_ui_showing_update(const pn_settings_ui_t *ui);
/// 刷新策略对应的整屏刷新间隔（页）。/ Pages between full refreshes for the saved refresh policy.
unsigned pn_settings_refresh_pages(uint8_t flags);

/// 将2024..2099的UTC秒格式化为北京时间，不改变任务字段，错误保持输出。 / Format UTC seconds in 2024..2099 as China time without changing operation fields; errors preserve output.
pn_status_t pn_settings_time_format(pn_settings_time_t *,uint32_t utc);

/// 无记录默认后台，失败保持输出，不修复未知记录。/ Default to background if absent, preserving output on failure without repairing unknown records.
pn_status_t pn_settings_load_index(pn_media_t *,const char *,bool *);
/// 读取上下翻页偏好；无记录默认左右翻页（false），失败保持输出，不修复未知记录。
/// Load vertical page-turn preference; absent defaults to horizontal (false), preserving output on failure without repairing unknown records.
pn_status_t pn_settings_load_vertical_turn(pn_media_t *,const char *,bool *);
/// 读取自动锁屏时间（分钟）；无记录默认5分钟，0表示从不自动锁屏，失败保持输出，不修复未知记录。
/// Load auto-lock timeout in minutes; absent defaults to 5 min, 0 disables auto-lock, preserving output on failure without repairing unknown records.
pn_status_t pn_settings_load_auto_lock(pn_media_t *state_media,const char *state_dir,uint16_t *minutes);
/// 自动锁屏分钟数换算毫秒（0返回0表示关闭，超上限回退默认5分钟）。/ Convert auto-lock minutes to milliseconds (0 disables; out-of-range falls back to 5 min).
uint64_t pn_settings_auto_lock_ms(uint16_t minutes);
/// 读取自定义状态栏配置（无记录返回默认）；同时更新运行时状态栏快照请由调用方调用 pn_status_bar_set_active。
/// Load custom status bar preferences (absent returns default).
pn_status_t pn_settings_load_status_bar(pn_media_t *state_media,const char *state_dir,pn_status_bar_prefs_t *prefs);
/// 同步保存自定义状态栏配置。/ Save custom status bar preferences synchronously.
pn_status_t pn_settings_save_status_bar(pn_media_t *state_media,const char *state_dir,const pn_status_bar_prefs_t *prefs);
/// 读取/保存屏幕手势、触控区、三键与长按摘录配置（无记录返回默认）。
/// Load/save gesture, tap-zone, key-map & highlight preferences (absent returns default).
pn_status_t pn_settings_load_gestures(pn_media_t *state_media,const char *state_dir,pn_gesture_prefs_t *prefs);
pn_status_t pn_settings_save_gestures(pn_media_t *state_media,const char *state_dir,const pn_gesture_prefs_t *prefs);
/// 保存晃动翻页开关，保存成功后替换手势快照。/ Toggle shake-to-turn in storage, then replace the gesture snapshot on success.
pn_status_t pn_settings_toggle_shake(pn_media_t *state_media,const char *state_dir,pn_gesture_prefs_t *prefs);
/// 可选注入壁纸介质与目录，用于兼容历史回退路径（不持长期租约）。/ Optionally provide wallpaper media and directory for legacy fallback (no long-lived leases).
/// 绑定已安装字体目录。/ Bind the installed font directory.
void pn_settings_ui_set_font_catalog(pn_settings_ui_t *,pn_media_t *,const char *);
void pn_settings_ui_set_wallpaper_dir(pn_settings_ui_t *ui,pn_media_t *media,const char *directory);
/// 可选注入独立首页横幅介质与目录，用于“正在阅读上方背景”选图列表（不持长期租约）。/ Optionally provide dedicated Home banner media and directory for the banner picker (no long-lived leases).
void pn_settings_ui_set_banner_dir(pn_settings_ui_t *ui,pn_media_t *media,const char *directory);

/// 刷新实验室不插入反馈帧 / Suppress feedback frames in the refresh lab
bool pn_settings_ui_showing_lab(const pn_settings_ui_t *);
