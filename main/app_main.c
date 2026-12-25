/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：设备TXT接入：共享阅读器、只读VCOM、触摸、内部非破坏挂载。
 * English: device TXT wiring with shared reader, read-only VCOM, touch and non-destructive internal mounting.
 * 冻结：不格式化/擦NVS，不写SY标定；未读有效VCOM不推屏。
 * Frozen: no formatting/NVS erase or SY calibration writes; no presentation without valid VCOM.
 */
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
#include "esp_private/esp_clk.h"
#include "esp_pm.h"
#endif
#include "pn_brand.h"
#include "pn_orientation.h"
#include "pn_landscape_prefs.h"
#include "pn_profile.h"
#ifdef ESP_PLATFORM
#include "esp_system.h"
#endif
#include "pn_catalog_index.h"
#include "pn_brand_image.h"
#include "pn_builtin_art.h"
#include "pn_reader_app.h"
#include "pn_turn_transition.h"
#include "pn_epub_app.h"
#include "pn_epub.h"
#include <dirent.h>
#include "pn_source_blocks.h"
#ifdef ESP_PLATFORM
#include "driver/usb_serial_jtag.h"
#endif
#include "device_upload_storage.h"
#include "pn_bootstrap.h"
#include "pn_semantic_file.h"
#include "pn_hot_session.h"
#include "pn_scene.h"
#include <limits.h>
#include "pn_opening_view.h"
#include "pn_identity_cache.h"
#include "pn_resume.h"
#include "pn_toc_ui.h"
#include "pn_reader_input.h"
#include "pn_auto_turn.h"
#include "pn_reader_chrome.h"
#include "device_card_presence.h"
#include "pn_reader_toolbar.h"
#include "pn_widgets.h"
#include "pn_search_ui.h"
#include "pn_jump_ui.h"
#include "pn_transfer_hub.h"
#include "device_online.h"
#include "pn_book_actions.h"
#include "esp_vfs_fat.h"
#include "esp_app_desc.h"
#include "pn_focus.h"
#include "pn_sd_layout.h"
#include "pn_shelf_view.h"
#include "pn_stats_view.h"
#include "pn_excerpts_ui.h"
#include "pn_file_manager.h"
#include "pn_sudoku.h"
#include "pn_sokoban.h"
#include "pn_minesweeper.h"
#include "pn_nonogram.h"
#include "pn_xiangqi.h"
#include "pn_klotski.h"
#include "pn_tsumego.h"
#include "pn_scoundrel.h"
#include "pn_menu_cache.h"
#include "pn_wallpaper.h"
#include "pn_wallpaper_ui.h"
#include "pn_bookmark_lock.h"
#include "pn_appearance_nav.h"
#include "pn_font_manage.h"
#include "pn_network_store.h"
#include "pn_settings_ui.h"
#include "pn_typeset_panel.h"
#include "pn_key.h"
#include "device_sleep.h"
#include "device_async.h"
#include "device_test_console.h"
#include "device_identity.h"
#include "pn_hardware.h"
#include "device_sd.h"
#include "pn_tap.h"
#include "pn_feedback.h"
#include "e0470_epaper_waveform.h"
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
#include "device_follow.h"
#endif
#include "pn_bookmark_ui.h"
#include "pn_dict_ui.h"
#include "pn_footnote_ui.h"
#include "pn_style_ui.h"
#include "pn_font_ui.h"
#include "device_text.h"
#include "device_frame.h"
#include "device_refresh.h"
#if defined(ESP_PLATFORM)
#include "device_wave.h"
#include "device_ripple.h"
#if defined(ESP_PLATFORM)
#include "device_font_stack.h"
#endif
#include "e0470_epaper_waveform.h"
#endif
#include "device_usb.h"
#include "pn_usb_view.h"
#include "device_power.h"
#include "device_transfer.h"
#include "device_time.h"
#include "device_ota.h"
#include "device_wifi_probe.h"
#include "device_ble.h"
#include <sys/time.h>
#ifdef ESP_PLATFORM
#include "esp_system.h"
#endif
#include "pn_transfer_view.h"
#include "read_pico.h"
#include "device_pmu.h"
#include "esp_littlefs.h"
#ifdef ESP_PLATFORM
#include "pn_lfs_scan.h"
#endif
#include "pn_reading_store.h"
#include "esp_heap_caps.h"
#include "pn_mem_attr.h"
#define PN_EXT_BSS PN_EXT_BSS_ATTR ///< 非DMA/非ISR大型界面静态状态放PSRAM，片内连续DMA堆留给无线与SDMMC / Place large non-DMA/non-ISR static UI state in PSRAM to keep contiguous internal DMA heap for radio and SDMMC
#include "esp_random.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <stdio.h>
#include <time.h>
#include <errno.h>
static const char *TAG="pico_nano";
static read_pico_handle_t hardware;
static pn_pool_t pool;
static pn_frame_bank_t draw_bank={.count=PN_FRAME_SLOTS};
static pn_hot_session_t hot_session PN_EXT_BSS; ///< 已保存热会话，所有写入/换卡出口先释放 / Saved warm session, released before writes/card changes
static pn_font_t management_font; ///< owner间歇借用的界面字库及可回收字形 / UI face with reclaimable glyphs borrowed between owner operations
static pn_settings_ui_t settings_ui PN_EXT_BSS; ///< 设置借用同一界面引擎，源交接前先归还 / Settings borrow the same UI engine and return it before source handoff
static pn_w_font_scope_t management_scope; ///< 常驻中文补字作用域，无TF租约 / Resident CJK scope without a TF lease
static unsigned face_borrows; ///< 同步借用数 / Synchronous borrows
static bool shelf_draw_valid; ///< 最近普通书架回执及字库来源仍有效 / Latest ordinary shelf receipt and font source remain valid
/// 移交字体对象而非重开；字号与缓存随对象回收。/ Transfer the font object instead of reopening; size and caches return with it.
static pn_status_t management_font_begin(pn_font_t *font,int pixels){
    pn_status_t s=!pn_pool_ui_room(&pool) || management_scope.active?PN_OK:pn_w_font_scope_begin(&management_scope,&pool,NULL);
    if(s!=PN_OK)return s;
    if(management_font.impl){*font=management_font;management_font=(pn_font_t){0};s=pn_font_size(font,pixels);}
    else{pn_text_source_t source=pn_font_builtin_source();s=pn_font_open(font,&pool,&source,pixels);}
    if(s==PN_OK){font->interface_text=true;face_borrows++;}
    else pn_font_close(font);
    return s;
}
static void management_font_end(pn_font_t *font){if(font->impl && face_borrows)face_borrows--;if(!pn_pool_ui_room(&pool) || management_font.impl)pn_font_close(font);else{management_font=*font;*font=(pn_font_t){0};}}

/// 系统源关闭或换代前释放界面消费者，避免缓存借用旧TF句柄。/ Release UI consumers before system-source close/replacement to avoid stale TF handles.
static pn_menu_cache_t menu_cache PN_EXT_BSS; ///< 首页/书库整页帧，返回时复用 / Whole home/library frames reused on return
static uint32_t menu_font_epoch; ///< 界面字体变化即失效 / Invalidated whenever the UI font changes
static void management_fonts_close(void){menu_font_epoch++;pn_menu_cache_invalidate(&menu_cache);pn_menu_cache_drop(&menu_cache);shelf_draw_valid=false;pn_settings_ui_close(&settings_ui);pn_font_close(&management_font);pn_w_font_scope_end(&management_scope);}
static pn_cover_work_t cover_work; ///< 封面解析/解码/写入由产品owner分步推进 / Cover parsing/decoding/writes advanced by the product owner
static struct {uint64_t epoch;bool stable;} system_font_failure; ///< 仅当前挂载的稳定失败，资源交接清除 / Stable failure for this mount only, cleared on resource handoff
static pn_status_t opening_abort(void);
static void identity_job_stop(void);
static bool system_font_release(void);
static pn_quota_t wireless_grant; ///< 仅主任务持有 / Product task only
static pn_scene_t scene; ///< 稳定提交快照 / Stable observation
static bool scene_released,probe_scan,online_stopping,online_starting;
static unsigned scene_errors;


static pn_media_t sd_media;
static pn_device_sd_t sd_recovery; ///< TF挂载请求的异步完成状态 / Asynchronous completion state of the TF mount request
static pn_media_t data_media;
static pn_media_t wallpaper_media;
static bool wallpaper_ready;
static pn_wallpaper_ui_t wallpaper_ui;
static pn_background_gallery_t resource_previews; ///< 上传后空闲缩略预热 / Idle thumbnail warming after uploads
static unsigned resource_preview_pending,resource_preview_kind,resource_preview_force;
static uint64_t resource_preview_retry;
static void resource_previews_close(void);
static pn_wallpaper_mask_t lock_mask; ///< 锁屏时临时遮罩 / Temporary mask used only while locked
static uint64_t last_rotated_wallpaper,last_rotated_mask; ///< 两类锁屏上次成功呈现的原图标识 / Last successfully presented source for each lock image category
static pn_font_manage_t font_manage;
static pn_device_time_t time_sync;
static pn_device_ota_t ota; ///< 独占无线升级会话 / Exclusive wireless update session
static pn_device_wifi_probe_t wifi_probe; ///< 保存前WiFi连接测试 / WiFi connection test before saving
static pn_device_online_t online_assets; ///< 设备端在线素材下载会话 / On-device online asset download session
static bool online_lock_pending; ///< 在线下载收口后再锁屏 / Lock after online download stops
static uint64_t online_poll_at; ///< 在线下载轮询节流 / Online download poll throttle
static bool probe_lock_pending; ///< 测试结束后再锁屏 / Lock only after the test stops
static uint64_t probe_poll_at; ///< 有界轮询 / Bounded polling
static char ota_notice[160] PN_EXT_BSS; ///< 升级阶段及错误 / Update phase and error
static bool ota_lock_pending; ///< 停止后再执行电源键锁屏 / Lock only after update shutdown
static bool ota_commit_failed; ///< 启动元数据写入失败，需重启核对实际选择 / Boot-metadata write failed; verify actual selection after restart
static uint64_t ota_poll_at; ///< 有界快照轮询 / Bounded snapshot polling
static char time_notice[96];
static bool time_lock_pending;
static uint64_t time_poll_at;
static uint8_t input_flags=PN_INPUT_FLAGS_DEFAULT; ///< 已保存翻页标志，无记录时默认水波纹 / Saved page-turn flags, ripple by default without a record
static bool input_flags_loaded;
static bool vertical_turn; ///< 上下翻页模式 / Vertical page-turn mode
static bool vertical_turn_loaded;
static uint16_t auto_lock_minutes=PN_AUTO_LOCK_DEFAULT_MIN; ///< 自动锁屏时间（分钟），0表示关闭 / Auto-lock timeout in minutes; 0 disables auto-lock
static bool auto_lock_loaded;
static pn_status_bar_prefs_t status_bar_prefs; ///< 自定义状态栏偏好 / Custom status bar preferences
static bool status_bar_loaded;
static pn_gesture_prefs_t gesture_prefs; ///< 屏幕手势、触控区、三键与自动翻页偏好 / Screen gestures, tap zones, 3-key and auto-turn prefs
static bool gesture_prefs_loaded;
static pn_auto_turn_t auto_turn; ///< 自动翻页定时器状态机 / Auto page-turn timer state machine
static pn_shelf_prefs_t shelf_prefs={.columns=3,.style=PN_SHELF_DEFAULT,.tools_hidden=1}; ///< 已保存书架外观 / Saved shelf appearance
static pn_shelf_sort_t shelf_sort=PN_SHELF_SORT_NAME; ///< 已保存书库排序方式 / Saved library sort order
static bool shelf_sort_loaded; ///< 已尝试加载书库排序偏好 / Whether shelf sort preference has been loaded
static pn_home_prefs_t home_prefs PN_EXT_BSS; ///< 主页左上角文案与顶部背景偏好 / Home top-left motto and top banner preferences
static bool home_prefs_loaded; ///< 已尝试加载主页个性化偏好 / Whether Home personalization preferences have been loaded
static pn_style_t global_style_cache PN_EXT_BSS; ///< 缓存的全局默认排版，避免打开设置重复读 LittleFS / Cached global typesetting style to avoid redundant LittleFS reads on Settings open
static bool global_style_loaded; ///< 是否已加载全局默认排版缓存 / Whether cached global style is valid
static bool saved_network_loaded; ///< 是否已加载已保存 WiFi 名称缓存 / Whether saved WiFi SSID has been loaded into RAM
static pn_scan_dirs_t scan_dirs PN_EXT_BSS; ///< 用户外部扫描目录配置 / User external scan directories configuration
static bool scan_dirs_loaded; ///< 已加载外部扫描目录 / Whether external scan dirs have been loaded
static pn_catalog_folder_t shelf_folders[PN_CATALOG_FOLDER_MAX] PN_EXT_BSS; ///< 书库目录筛选列表 / Filterable book folders
static size_t shelf_folder_count; ///< 可选筛选目录数 / Number of filterable book folders
static bool folder_picker;
static size_t folder_focus;
static size_t folder_page;
static bool view_menu;
static int view_menu_focus;
static size_t shelf_folder_index; ///< 0表示全部目录，1..N对应shelf_folders[i-1] / 0=All, 1..N=filtered folder
static uint8_t *home_banner_pixels; ///< 主页顶部自定义背景缓冲（684×146 / 1216×72，仅主页按需加载）/ Home custom top banner buffer (684x146 / 1216x72, loaded on demand)
static pn_frame_t home_banner_frame;
static char home_banner_loaded[PN_HOME_BANNER_MAX] PN_EXT_BSS; ///< 当前已解码到缓冲的文件名 / Basename currently decoded in the banner buffer
static uint64_t home_banner_epoch; ///< 介质代次 / Media epoch when banner was decoded
static bool shelf_prefs_loaded;
static pn_key_t keys={.key=-1};
static bool home_mode=true; ///< 默认阅读首页，阅读返回保留来源 / Default reading home, preserving the reading return origin
static bool index_mode; ///< 字母跳转页 / Letter-index page
static pn_sokoban_t sokoban; ///< 按需推箱子控制器 / On-demand Sokoban controller
static uint64_t sokoban_retry;
static uint32_t sokoban_draw_revision;
static pn_minesweeper_t minesweeper; ///< 按需扫雷控制器 / On-demand Minesweeper controller
static uint64_t minesweeper_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t minesweeper_draw_revision; ///< 游戏回执的屏幕代次 / Screen revision of the game receipt
static pn_nonogram_t nonogram; ///< 按需数织控制器 / On-demand Nonogram controller
static uint64_t nonogram_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t nonogram_draw_revision; ///< 游戏回执的屏幕代次 / Screen revision of the game receipt
static pn_xiangqi_t xiangqi; ///< 按需象棋残局控制器 / On-demand Xiangqi controller
static uint64_t xiangqi_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t xiangqi_draw_revision; ///< 游戏回执的屏幕代次 / Screen revision of the game receipt
static pn_klotski_t klotski; ///< 按需华容道控制器 / On-demand Klotski controller
static uint64_t klotski_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t klotski_draw_revision; ///< 游戏回执的屏幕代次 / Screen revision of the game receipt
static pn_tsumego_t tsumego; ///< 按需围棋死活控制器 / On-demand Tsumego controller
static uint64_t tsumego_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t tsumego_draw_revision; ///< 游戏回执的屏幕代次 / Screen revision of the game receipt
static pn_scoundrel_t scoundrel; ///< 按需地牢纸牌控制器 / On-demand Scoundrel controller
static uint64_t scoundrel_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t scoundrel_draw_revision; ///< 游戏回执的屏幕代次 / Screen revision of the game receipt
static pn_sudoku_t sudoku; ///< 按需数独控制器 / On-demand Sudoku controller
static uint64_t sudoku_retry; ///< 呈现重试节流 / Display retry throttle
static uint32_t sudoku_draw_revision; ///< 最近游戏回执的屏幕代次 / Screen revision of the latest game receipt
static uint8_t entertainment; ///< 0书籍、1娱乐；棋局由独立控制器拥有 / 0 books, 1 entertainment; a separate controller owns the game
static int shelf_focus=-1; ///< 三键书架焦点（-1无）/ Three-key shelf focus (-1 none)
static int pending_shelf_focus=-2; ///< 书架选择态跨页翻页后的目标焦点（-2默认清除，-3末项）/ Target shelf focus after selection-mode paging (-2 clear, -3 last item)
static uint32_t shelf_draw_revision; ///< 已确认底图所属页面代次 / View revision of the confirmed base
static pn_w_status_snapshot_t shelf_draw_status; ///< 确认时的状态带 / Status band at confirmation
static uint8_t settings_style_tab; ///< 字体管理前的排版页签 / Typesetting tab before font management
static bool settings_style_home; ///< 排版来自首页快捷入口 / Typesetting came from Home
static int settings_parent; ///< 返回设置首页或全局排版的命令，0 表示书架 / Settings root or global typesetting return command, zero for shelf
static bool fav_mode; ///< 书架“收藏”分类 / Shelf Favorites category
static size_t fav_start;static pn_favorites_t *favorites;
static pn_read_marks_t *read_marks;static bool read_marks_valid; ///< 手动已读/未读标记快照 / Manual read/unread marks snapshot
static bool actions_mode; ///< 书籍操作面板 / Book actions sheet
static bool stats_mode; ///< 详细阅读数据页 / Detailed reading statistics page
static pn_excerpts_ui_t excerpts_ui PN_EXT_BSS; ///< 全局「我的摘录」查询页 / Global cross-book excerpts browser UI
static uint64_t pending_highlight_jump_id; ///< 跨书摘录跳转挂起 ID，开书完成后直接定位目标句 / Deferred highlight ID for cross-book excerpt jump upon open completion
static pn_book_actions_t actions PN_EXT_BSS;
static bool hub_mode; ///< 传书一级页 / Transfer root tab
static pn_transfer_hub_info_t hub_info;static char hub_storage[64];
static bool files_mode; ///< 存储卡文件管理页 / TF card file manager page
static pn_file_manager_t *file_manager; ///< 按需分配的文件管理状态 / On-demand file manager state
static bool search_mode; ///< 搜索输入页 / Search input page
static pn_search_ui_t search_ui; ///< 搜索页输入状态 / Search page input state
static char search_query[PN_CATALOG_QUERY_MAX+1]; ///< 生效中的搜索词，空表示不过滤 / Active search query, empty means unfiltered
static char jump_letter; ///< 下次书架查询从此字母起 / The next shelf query starts at this letter
static uint64_t last_input; ///< 最近一次触摸/按键，用于自动锁屏 / Latest touch or key, for auto-lock
#define AUTO_LOCK_MS (5u*60u*1000u)
#if defined(CONFIG_PN_DIAG_NO_AUTO_LOCK) && CONFIG_PN_DIAG_NO_AUTO_LOCK
#define PN_AUTO_LOCK 0 ///< 诊断镜像不自动锁屏，电源键锁屏保留 / Diagnostic images never auto-lock; the power key still locks
#else
#define PN_AUTO_LOCK 1 ///< 产品镜像空闲自动锁屏 / Product images lock when idle
#endif
static void lock_and_sleep(const char *hint);
static bool prepare_lock(void);
static void reader_checkpoint_current(void);
static void resume_reader(void);
static bool reader_active(void);
static bool focus_page(void);
static bool ota_busy(void);
static void reading_stats_pause(void);
static void reading_stats_poll(bool body);
static void reading_stats_turn(void);
static void reading_stats_flush(void);
static bool reading_stats_display_failed; ///< 失败推屏后等待成功恢复，不能按模式标记提前计时 / Wait for successful restoration after a failed presentation instead of timing from mode flags alone
static int root_navigation_hit(int x,int y);
static bool reader_suspended; ///< 热挂起会话 / Warm suspended session
static bool management_home_pending; ///< 传输停止后回阅读首页 / Return home after transfer shutdown
static char saved_network[PN_NETWORK_SSID_MAX+1]; ///< 已保存网络名，不缓存口令 / Saved network name; the password is not cached
static pn_reader_app_t reader;
static pn_epub_app_t epub;
static pn_toc_ui_t toc PN_EXT_BSS;
static pn_book_format_t selected_format=PN_BOOK_TXT;
static pn_bookmark_ui_t bookmarks PN_EXT_BSS;
static pn_dict_ui_t dict_ui; ///< 离线词典界面 / Offline dictionary UI
static pn_footnote_ui_t footnote_ui; ///< EPUB 脚注弹窗 / EPUB footnote popup UI
static pn_lp_menu_t lp_menu PN_EXT_BSS; ///< 正文长按双选浮条（摘录 | 查词）/ Body long-press dual action pill (Excerpt | Dict)
static pn_style_ui_t styles PN_EXT_BSS;
static pn_jump_ui_t jump_ui; ///< 进度跳转面板 / Progress jump panel
static pn_font_ui_t fonts;
static bool panel_known,data_ready,boot_data_tried,locked,status_page,shelf_mode;
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
static void wake_trace_ready(uint64_t now);
#if defined(ESP_PLATFORM)
static void lock_power_trace(void);
#endif
#endif
#if PN_DEVICE_TEST_CONSOLE
// 仅显示任务调用：panel_known与后缓冲都由显示owner维护。/ Display task only: both panel_known and the back buffer are maintained by the display owner.
static bool test_console_shown(const uint8_t **buffer,size_t *bytes){*buffer=hardware.hl.back_fb;*bytes=hardware.hl.back_fb?684u*1216u/2u:0;return panel_known;}
#endif
static bool index_wait,index_wait_loaded,index_gate; ///< 首次开书等待模式及可取消编译门 / First-open waiting preference and cancellable compiler gate
static pn_book_index_state_t opening_index;
#if PN_DEVICE_TEST_CONSOLE
static uint64_t index_started_at;static bool index_seen; ///< 诊断等待阶段与首次有效游标 / Diagnostic waiting stage and first effective cursor
static uint64_t index_work_us,index_max_batch_us,index_steps,index_batches; ///< 索引批次总耗时与让出外开销分开，非TF总线计数 / Separate compiler batch cost from time outside batches; never TF bus counts
#endif
static uint64_t index_progress_at; ///< 限制索引等待页重绘频率 / Throttle index-loader redraws
static bool opening; ///< 开书控制门，产品owner串行管理 / Opening gate owned by the serial product owner
static bool opening_mount; ///< 保留原开书请求等待异步挂载，取消不重放请求 / Retain the opening request across asynchronous mounting; cancellation never replays it
static bool loading_shown; ///< 当前开书已显示加载反馈 / Loading feedback already shown for this opening
#if PN_DEVICE_TEST_CONSOLE
static bool loading_preview_active; ///< 诊断专用画面演示，不创建阅读对象或记录 / Diagnostic-only visual rehearsal without reading objects or records
#endif
static pn_epub_open_job_t foreground_open; ///< 跨输入轮保留的私有开书任务，不是可阅读对象 / Private opening job across input ticks, never a readable object
static bool opening_overlap; ///< 加载页扫描期间推进前台开书任务 / Advance the foreground opening job while the loading page scans
static bool opening_sources_only; ///< 早期反馈扫描只准备书源，原系统字体就绪后再绑定字形 / Early feedback scans prepare book sources only; bind glyphs after the original system face is ready
static bool loading_layout_ready; ///< 只在本次加载扫描中准备一次真实首屏 / Prepare the real first-page layout once during this loading scan
static uint64_t opening_requested_us; ///< 产品请求到首屏回执的诊断起点，含身份接管 / Diagnostic origin from product request to first-frame receipt, including identity takeover
static uint64_t reader_exit_requested_us; ///< 退出入口至首页显示回执，零表示无待测退出 / Exit entry to home receipt; zero means no pending measurement
static bool opening_request_timed; ///< 活动的跨轮诊断，无栈scope / Active cross-tick observation without a stack scope
static bool reader_turn_pending; ///< NEXT准备跨输入轮继续，不提交部分页 / Continue NEXT preparation across input ticks without committing partial pages
static uint64_t reader_turn_steps; ///< 当前NEXT实际推进次数，用于区分慢进展与资源等待 / Actual steps for this NEXT, distinguishing slow progress from resource waits
static const char *reader_turn_phase="prepare"; ///< 仅借静态诊断标签，不持有解析对象 / Borrow only a static diagnostic label, never a parser object
static bool reader_prefetch_batch; ///< 空闲预排批次中的诊断归并 / Diagnostic aggregation during an idle prefetch batch
static uint64_t reader_turn_started; ///< 原请求的单调计时 / Monotonic time of the original request
static atomic_bool keep_candidates; ///< 同一阅读会话中的覆盖层 / Overlay in the same reading session
static unsigned reading_generation; ///< 产品任务会话序号 / Product task session generation
static atomic_uint turn_scope; ///< 仅白底正文翻页非零 / Nonzero only for white prose turns
static atomic_bool reading_presentation; ///< 此次显示的用途，独立于输入页面状态 / Purpose of this presentation, independent of input view state
static atomic_bool reading_background; ///< 当前阅读页是否启用静态阅读背景，供内容风险判断排除未变底纹 / Whether the active reading page uses a static paper background so unchanged artwork is excluded from content-risk cleans
static atomic_bool sudoku_presentation; ///< 已知游戏帧只更新变化像素，退出另走整屏清理 / Known game frames update changed pixels; exit cleans the full screen separately
static pn_status_t opening_overlap_result=PN_BUSY; ///< 扫描中已结束的开书步骤结果，tick_opening消费 / Result of an opening step that finished during the scan, consumed by tick_opening
static atomic_bool deep_clean_pending; ///< 显式清屏意图，由显示owner消费 / Explicit cleaning intent consumed by the display owner
static pn_catalog_index_t catalog_index;
static bool recent_loaded;static uint64_t recent_epoch;
static pn_catalog_page_t *shelf_page;
static pn_recent_snapshot_t *recent_snapshot;
static bool recent_mode,selected_identified;
#if PN_DEVICE_TEST_CONSOLE
static bool cold_proof_next; ///< 仅诊断下一次旧书整源扫描 / Diagnostic full scan for the next legacy book
static bool fresh_next,fresh_active; ///< 仅下一次归档诊断跳过状态目录 / Omit persistent state for one diagnostic archive open
#endif
static uint64_t selected_size; ///< 最近记录中的原书大小，快开门槛 / Source size from the recent record, gating fast opening
static char trust_failed_path[PN_CATALOG_PATH_MAX] PN_EXT_BSS; ///< 后台复核失败过的书，下次走完整打开 / A book whose background verification failed opens fully next time
static size_t recent_start;
static bool list_mode; ///< 书架列表模式（每页5本）/ Shelf list mode (five per page)
/// 当前书架每页条数。/ Entries per shelf page right now.
static size_t shelf_per_page(void){pn_shelf_options_t o={.home=home_mode,.home_recent_style=home_prefs.recent_style,.style=shelf_prefs.style,.columns=shelf_prefs.columns,.list_mode=list_mode || (!recent_mode && !fav_mode && *search_query)};
    return pn_shelf_capacity(&o);}
static pn_book_id_t selected_expected;
static char selected_path[PN_CATALOG_PATH_MAX] PN_EXT_BSS;
static pn_opening_view_t opening_view; ///< 同一次开书/解锁的自有展示快照，不作来源凭据 / Owned presentation snapshot for one opening/unlock, never source credentials
static bool identity_takeover_active; ///< 点击正在预计算的书，异步接续后再快开 / Clicked a book already being precomputed; continue it asynchronously before fast open
static char identity_takeover_path[PN_CATALOG_PATH_MAX] PN_EXT_BSS;
static void identity_job_stop(void);
static void start_reader_impl(void);
static void start_reader_finish(void);
static void report_reader_result(pn_status_t);
static pn_catalog_item_t last_read_book PN_EXT_BSS; ///< 已成功关闭阅读的书快照，不借用正文句柄 / Snapshot of a successfully closed book, without borrowing a reader handle
static bool last_read_known; ///< 已有可信在读书身份 / A trusted in-progress book identity is available
static const char *const book_directory=PN_SD_MOUNT "/" PN_SD_BOOKS;
static uint64_t card_instance=1;
static pn_device_transfer_t transfer;
static pn_device_usb_t usb; ///< 手动进入的TF独占USB会话 / Manually entered exclusive TF USB session
static pn_usb_view_t usb_view,last_usb_view;
static bool usb_return,usb_lock,usb_home,usb_ble_paused;
static uint64_t usb_draw_at;
static bool reading_menu,transfer_return,transfer_lock;
static pn_transfer_view_t transfer_view PN_EXT_BSS;
static pn_transfer_view_t last_transfer_view PN_EXT_BSS;
static uint64_t last_transfer_draw;
static uint64_t transfer_busy_until; ///< 传输分块间隙的忙碌保持截止时间 / Busy-indicator hold deadline across chunk gaps
static pn_cache_owner_t cover_cache_owner; ///< 封面预算owner / Cover-budget owner
static bool covers_inactive; ///< 非活动且不再借用时可回收 / Reclaim only when inactive and no longer borrowed
static pn_shelf_covers_t *shelf_covers;
static bool covers_dirty,covers_cache_done,touch_held;
static uint64_t covers_shown_at; ///< 最近一次封面补绘 / Last incremental cover presentation
static size_t cover_bytes(void *ctx){(void)ctx;return pn_alloc_size(shelf_covers);}
static void cover_drop(void *ctx){(void)ctx;if(covers_inactive){pn_free(shelf_covers);shelf_covers=NULL;covers_dirty=false;pn_menu_cache_invalidate(&menu_cache);}}

static uint8_t cover_salt[16];
static const char *const cover_cache=PN_SD_MOUNT "/" PN_SD_COVER_CACHE;
/// 最近记录只作展示过滤；用户自行整理同名书后可关联新路径，原记录不因缺文件被清除。
/// Filter recent entries only for display; user-organized books can resolve by basename at the new path, without deleting missing-file records.
static void scan_dirs_ensure(void){
    if(scan_dirs_loaded)return;
    if(data_ready){
        if(pn_scan_dirs_load_all(&data_media,"/data/progress",&scan_dirs)==PN_OK)scan_dirs_loaded=true;
    }
    pn_scan_dirs_set_active(&scan_dirs,PN_SD_MOUNT);
}
static const char *active_book_directory(void){
    return (shelf_folder_index>0 && shelf_folder_index<=shelf_folder_count)?shelf_folders[shelf_folder_index-1u].path:book_directory;
}
static void filter_recent_available(pn_recent_snapshot_t *snapshot){
    scan_dirs_ensure();
    size_t kept=0;const char *prefix=PN_SD_MOUNT "/" PN_SD_BOOKS "/";
    for(size_t i=0;i<snapshot->count;i++){
        pn_recent_item_t *item=&snapshot->items[i];char path[PN_RECENT_PATH_MAX];struct stat info;
        // 优先核对原路径（支持默认子目录与外部图书目录），缺失时尝试按书名回落查找。
        // Check the recorded path first (supports subfolders & external dirs), falling back to filename lookup if moved.
        bool ok=false;
        if(pn_scan_dirs_path_allowed(PN_SCAN_CAT_BOOKS,item->path) && stat(item->path,&info)==0 && S_ISREG(info.st_mode) && info.st_size>=0 && (uint64_t)info.st_size==item->source_size){
            snprintf(path,sizeof path,"%s",item->path);ok=true;
        }else{
            const char *name=strrchr(item->path,'/');name=name?name+1:item->path;
            int n=snprintf(path,sizeof path,"%s%s",prefix,name);
            if(n>0 && (size_t)n<sizeof path && stat(path,&info)==0 && S_ISREG(info.st_mode) && info.st_size>=0 && (uint64_t)info.st_size==item->source_size)ok=true;
            else if(pn_scan_dirs_find_file(PN_SCAN_CAT_BOOKS,book_directory,name,path,sizeof path) && stat(path,&info)==0 && S_ISREG(info.st_mode) && info.st_size>=0 && (uint64_t)info.st_size==item->source_size)ok=true;
        }
        if(!ok)continue;
        if(kept!=i)snapshot->items[kept]=*item;
        strcpy(snapshot->items[kept++].path,path);
    }
    snapshot->count=kept;
}
/// 复用同代展示快照并合并已确认条目；日志提交仍独立，失效沿原重载退路。/ Reuse same-epoch display snapshots and merge confirmed items; journal commits stay separate and stale state reloads.
static uint64_t recent_observer_epoch;
static void recent_saved(void *ctx,const pn_recent_snapshot_t *snapshot){
    (void)ctx;if(!recent_snapshot || !sd_media.available || sd_media.epoch!=recent_observer_epoch)return;
    *recent_snapshot=*snapshot;filter_recent_available(recent_snapshot);recent_epoch=sd_media.epoch;recent_loaded=true;
}
static void reader_recent_observe(void){
    recent_observer_epoch=sd_media.epoch;
    if(epub.impl)pn_epub_app_recent_observer(&epub,recent_saved,NULL);else pn_reader_app_recent_observer(&reader,recent_saved,NULL);
}
#ifdef ESP_PLATFORM
static size_t psram_largest(void){return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);}
#endif
static void *psram_alloc(void *ctx,size_t size){(void)ctx;return heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);}
static void psram_free(void *ctx,void *ptr){(void)ctx;heap_caps_free(ptr);}
static uint64_t now_ms(void){return (uint64_t)(esp_timer_get_time()/1000);}
/// 调度时钟也供主机设备替身使用，不依赖诊断编译。/ Scheduling clock also serves host device fixtures, independently of diagnostic compilation.
static uint64_t profile_clock(void *ctx){(void)ctx;return (uint64_t)esp_timer_get_time();}
#if defined(ESP_PLATFORM)
static void profile_task_stacks(const char *);
#if PN_DEVICE_TEST_CONSOLE
/// 索引小步仅聚合，完成/进度边界输出；阶段含嵌套IO与字体耗时，不可相加。/ Aggregate index steps until completion/progress boundaries; stages include nested I/O and font time and are not additive.
static struct {const char *phase;uint64_t calls,total,maximum;} index_profile[]={
    {.phase="index.begin"},{.phase="index.seek"},{.phase="index.layout"},{.phase="index.xml"},
    {.phase="index.css"},{.phase="index.load"},{.phase="index.fallback"},{.phase="index.store"},{.phase="index.reclaim"}};
static void index_profile_collect(const pn_profile_event_t *e){
    for(unsigned i=0;i<sizeof index_profile/sizeof index_profile[0];i++)if(!strcmp(e->phase,index_profile[i].phase)){
        index_profile[i].calls++;index_profile[i].total+=e->elapsed_us;
        if(e->elapsed_us>index_profile[i].maximum)index_profile[i].maximum=e->elapsed_us;
        return;
    }
}
static void index_profile_flush(void){
    for(unsigned i=0;i<sizeof index_profile/sizeof index_profile[0];i++)if(index_profile[i].calls){
        ESP_LOGI(TAG,"index_phase phase=%s calls=%llu total_us=%llu max_us=%llu",index_profile[i].phase,(unsigned long long)index_profile[i].calls,(unsigned long long)index_profile[i].total,(unsigned long long)index_profile[i].maximum);
        index_profile[i].calls=index_profile[i].total=index_profile[i].maximum=0;
    }
}
/// 串口逐次IO输出会改变字体/摘要耗时；只在阶段边界汇总。/ Per-IO serial output distorts font/hash timing; aggregate at phase boundaries.
static struct {const char *phase;uint64_t calls,total,maximum,failed;} profile_io[]={
    {.phase="storage.file-read"},{.phase="storage.file-seek"},{.phase="content.sha-read"},{.phase="content.sha-update"},
    {.phase="source.blocks.capture-hash"},
    {.phase="font.measure-load"},{.phase="font.raster-load"}};
static bool profile_io_collect(const pn_profile_event_t *e){
    for(unsigned i=0;i<sizeof profile_io/sizeof profile_io[0];i++)if(!strcmp(e->phase,profile_io[i].phase)){
        profile_io[i].calls++;profile_io[i].total+=e->elapsed_us;
        if(e->elapsed_us>profile_io[i].maximum)profile_io[i].maximum=e->elapsed_us;
        if(e->status!=PN_OK)profile_io[i].failed++;
        return true;
    }
    return false;
}
static void profile_io_flush(void){
    for(unsigned i=0;i<sizeof profile_io/sizeof profile_io[0];i++)if(profile_io[i].calls){
        ESP_LOGI(TAG,"diag_io phase=%s calls=%llu total_us=%llu max_us=%llu non_ok=%llu backend=device",profile_io[i].phase,(unsigned long long)profile_io[i].calls,(unsigned long long)profile_io[i].total,(unsigned long long)profile_io[i].maximum,(unsigned long long)profile_io[i].failed);
        profile_io[i].calls=profile_io[i].total=profile_io[i].maximum=profile_io[i].failed=0;
    }
}
#endif
static void profile_emit(void *ctx,const pn_profile_event_t *e){
    (void)ctx;
    if(atomic_load(&reading_presentation) && (!strncmp(e->phase,"epub.prefetch.",14) || !strcmp(e->phase,"resume.load")))reader_turn_phase=e->phase;
    if(!strncmp(e->phase,"index.",6)){
#if PN_DEVICE_TEST_CONSOLE
        index_profile_collect(e);
#endif
        return;
    }
#if !PN_DEVICE_TEST_CONSOLE
    // 字形细计时仅供诊断聚合，产品路径不增加逐字日志。/ Fine glyph timings are diagnostic aggregates only; product paths add no per-glyph logs.
    if(!strcmp(e->phase,"font.measure-load") || !strcmp(e->phase,"font.raster-load"))return;
#endif
#if PN_DEVICE_TEST_CONSOLE
    // 生命周期沿实际读写记录同一文件标识，不能把缺历史的missing猜成清理或未生成。/ Correlate lifecycle events by actual file identity; missing history never proves eviction or non-generation.
    if(e->jpeg){
        const pn_profile_jpeg_t *j=e->jpeg;
        const uint64_t *t=j->phase_us;
        ESP_LOGI(TAG,"image.jpeg.summary status=%d steps=%u total_us=%llu max_us=%llu",e->status,j->steps,j->total_us,j->max_us);
        ESP_LOGI(TAG,"jpeg.us header_start=%llu input=%llu output=%llu row=%llu paint=%llu end_padding=%llu",t[0],t[1],t[2],t[3],t[4],t[5]);
        ESP_LOGI(TAG,"jpeg.sparse new=%u grow=%u reuse=%u free=%u zero=%u peak_len=%zu peak_cap=%zu read_blocks=%u write_blocks=%u",
                 j->created,j->grow,j->reuse,j->freed,j->zero,j->peak_len,j->peak_cap,j->read_blocks,j->write_blocks);
        return;
    }
    if(e->position){const pn_profile_position_t *p=e->position;char book[65];for(unsigned i=0;i<32;i++)snprintf(book+i*2,3,"%02x",p->book[i]);
        // 控制台每行仅200字节；分组短行保留完整位置，路径块不切断UTF-8，不增加日志缓冲或深栈副本。/ The console keeps only 200 bytes per line; grouped short records preserve the full position with UTF-8-safe path chunks, without larger log buffers or deep-stack copies.
        static uint32_t position_sequence;uint32_t id=++position_sequence;
        ESP_LOGI(TAG,"Position id=%lu phase=%s status=%d book=%s slot=%d copy=%d",(unsigned long)id,e->phase,(int)e->status,book,p->slot,p->copy);
        ESP_LOGI(TAG,"Position id=%lu element=%llu offset=%llu run=%lu kind=%u version=%u chapter_start=%u",(unsigned long)id,(unsigned long long)p->element,(unsigned long long)p->offset,(unsigned long)p->run,p->kind,p->version,(unsigned)p->chapter_start);
        size_t bytes=strlen(p->path);for(size_t at=0;at<bytes;){size_t end=at+84u;if(end>bytes)end=bytes;while(end<bytes && ((unsigned char)p->path[end]&0xc0u)==0x80u)end--;
            ESP_LOGI(TAG,"Position id=%lu path_offset=%zu path_bytes=%zu text=%.*s",(unsigned long)id,at,bytes,(int)(end-at),p->path+at);at=end;}
        return;}
    if(e->resource){const char *name=strrchr(e->resource,'/');ESP_LOGI(TAG,"Cache file phase=%s status=%d name=%s",e->phase,(int)e->status,name?name+1:e->resource);return;}
    if(profile_io_collect(e))return;
    // 预取小步的开销计入批次，避免逐行日志占用串口。/ Batch profiles include bitmap slices without per-slice serial traffic.
    if(e->status==PN_OK && !strcmp(e->phase,"epub.bitmap.step"))return;
    // 保留分段总计，避免数万行串口小步日志拖慢大书。/ Retain aggregate I/O and final spans without per-slice serial flooding.
    if(e->status==PN_BUSY && (!strcmp(e->phase,"content.sha-step") || !strcmp(e->phase,"epub.open.identity") ||
       !strcmp(e->phase,"image.jpeg-step") || !strcmp(e->phase,"image.png-step") || !strcmp(e->phase,"epub.bitmap.image")))return;
    // 前台短批次的外层scope保留耗时/池峰，避免每小步重复串口日志拖慢NEXT。/ The foreground batch scope retains timing/pool peaks without duplicate per-step serial traffic delaying NEXT.
    if(e->status==PN_BUSY && ((!strcmp(e->phase,"epub.next") && atomic_load(&reading_presentation)) || (!strcmp(e->phase,"epub.prefetch") && (atomic_load(&reading_presentation) || reader_prefetch_batch))))return;
    // 空轮次不输出；完整计数仍在独立heap命令中，避免诊断自身主导响应。/ Skip empty ticks; explicit heap commands retain snapshots without diagnostics dominating responsiveness.
    if(e->status==PN_EMPTY && strcmp(e->phase,"epub.model-load") && strcmp(e->phase,"epub.image-probe") && strcmp(e->phase,"epub.gray.disk-miss") && strncmp(e->phase,"resume.miss.",12) && strncmp(e->phase,"bootstrap.miss.",15) && strncmp(e->phase,"source.blocks.miss.",19) && (strncmp(e->phase,"idle.",5) || e->elapsed_us<8000u))return;
    // 短预读轮次沿用累计计数，在阶段边界输出。/ Accumulate short warmup slices until the next phase boundary.
    if(e->status==PN_OK && e->elapsed_us<16000u && !strcmp(e->phase,"idle.prepare"))return;
    profile_io_flush();
#endif
    bool detailed=!strncmp(e->phase,"epub.open.",10) || !strncmp(e->phase,"content.sha-",12) || !strncmp(e->phase,"idle.",5) || !strncmp(e->phase,"storage.file-",13);
#ifndef CONFIG_PN_PROFILE
    if(detailed)return;
#endif
    bool timing=!strcmp(e->phase,"cover.extract") || !strcmp(e->phase,"cover.cache-snapshot") || !strncmp(e->phase,"epub.model-",11) || !strncmp(e->phase,"epub.raster",11) || !strncmp(e->phase,"epub.layout",11) || !strcmp(e->phase,"epub.zip") || !strcmp(e->phase,"epub.publication") || !strncmp(e->phase,"storage.",8) || !strncmp(e->phase,"display.",8);
#ifdef CONFIG_PN_WAKE_TRACE
    // 续读只记提交/命中/载入，不逐行打印写包，避免串口主导保存时间。/ Log resume commits/hits/loads, never per-row writes that would dominate storage timing.
    timing=timing || !strcmp(e->phase,"resume.stored") || !strcmp(e->phase,"resume.hit") || !strcmp(e->phase,"resume.load") || !strncmp(e->phase,"bootstrap.",10);
#endif
#if PN_DEVICE_TEST_CONSOLE
    // 界面绘制分段只在诊断镜像输出，产品镜像不增加菜单日志。/ UI drawing splits log only in diagnostic images; product images add no menu logs.
    timing=timing || !strncmp(e->phase,"ui.",3) || !strncmp(e->phase,"bootstrap.",10);
#else
    if(!strncmp(e->phase,"ui.",3))return;
#endif
#ifndef CONFIG_PN_PROFILE
    if(e->status==PN_EMPTY || (!timing && strcmp(e->phase,"epub.open") && strcmp(e->phase,"content.stream-sha") && strcmp(e->phase,"epub.prepare") && strcmp(e->phase,"epub.next") && strcmp(e->phase,"epub.previous") && strcmp(e->phase,"epub.prefetch") && strcmp(e->phase,"font.layout-key")))return;
#endif
    ESP_LOGI(TAG,"profile phase=%s elapsed_us=%llu status=%d begin=%zu end=%zu peak=%zu attempts=%zu bytes=%llu reads=%llu seeks=%llu hits=%llu backend=device",e->phase,(unsigned long long)e->elapsed_us,(int)e->status,e->begin_bytes,e->end_bytes,e->peak_bytes,e->attempts,(unsigned long long)e->io.bytes,(unsigned long long)e->io.reads,(unsigned long long)e->io.seeks,(unsigned long long)e->io.hits);
    // 高频步骤不遍历堆/栈；扫描期间诊断也不能屏蔽中断十余毫秒。/ Never walk heaps/stacks for frequent steps, including diagnostics during a scan.
    if(detailed){
#ifdef CONFIG_PN_PROFILE
        if(!strcmp(e->phase,"epub.open.request") && e->pool)for(unsigned k=0;k<PN_CACHE_COUNT;k++){const pn_cache_stats_t *c=&e->pool->cache_stats[k];ESP_LOGI(TAG,"cache phase=%s kind=%u bytes=%zu hits=%zu misses=%zu denied=%zu evictions=%zu",e->phase,k,c->bytes,c->hits,c->misses,c->denied,c->evictions);}
#endif
        return;
    }
#if PN_DEVICE_TEST_CONSOLE
    // 诊断阶段仅记录时间/池峰，堆与栈按需在显示job间采样。/ Diagnostic phases keep timings/pool peaks; sample heaps/stacks on demand between display jobs.
    return;
#endif
    if(opening || atomic_load(&reading_presentation))return;
#ifndef CONFIG_PN_PROFILE
    // 高频子阶段只记耗时，避免重复堆/栈遍历和串口输出拖慢响应。/ Frequent subphases log timing only, avoiding repeated heap/stack scans and serial overhead.
    if(timing)return;
#endif
    const unsigned caps[]={MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT};
#ifdef CONFIG_PN_PROFILE
    // 阶段日志只读O(1)堆计数；最大块遍历留给独立快照，不能干扰扫描。
    // Phase logs read O(1) heap counters; largest-block walks belong to isolated snapshots and must not interfere with scans.
    for(unsigned j=0;j<2;j++)ESP_LOGI(TAG,"heap phase=%s region=%s free=%zu minimum=%zu",e->phase,j?"psram":"internal",heap_caps_get_free_size(caps[j]),heap_caps_get_minimum_free_size(caps[j]));
#else
    // 产品阶段日志只读O(1)计数：真机连续翻页时PSRAM最大块遍历正落在重叠预取的扫描中并触发欠载。
    // Product phase logs read O(1) counters only: on hardware the PSRAM largest-block walk landed inside an overlapped-prefetch scan and triggered an underrun.
    for(unsigned j=0;j<2;j++)ESP_LOGI(TAG,"heap phase=%s region=%s free=%zu minimum=%zu",e->phase,j?"psram":"internal",heap_caps_get_free_size(caps[j]),heap_caps_get_minimum_free_size(caps[j]));
#endif
    #ifdef CONFIG_PN_PROFILE
    if(e->pool)for(unsigned j=0;j<PN_MEM_COUNT;j++){const pn_memory_stats_t *m=&e->pool->memory[j];ESP_LOGI(TAG,"memory phase=%s tag=%s used=%zu peak=%zu live=%zu allocations=%zu failures=%zu",e->phase,pn_memory_tag_name((pn_memory_tag_t)j),m->used,m->peak,m->live,m->allocations,m->failures);}
    #endif
    ESP_LOGI(TAG,"stack phase=%s owner=product minimum_bytes=%u",e->phase,(unsigned)uxTaskGetStackHighWaterMark(NULL));
    profile_task_stacks(e->phase);
    if(e->pool)for(unsigned k=0;k<PN_CACHE_COUNT;k++){const pn_cache_stats_t *c=&e->pool->cache_stats[k];ESP_LOGI(TAG,"cache phase=%s kind=%u bytes=%zu peak=%zu hits=%zu misses=%zu denied=%zu evictions=%zu reclaimed=%zu",e->phase,k,c->bytes,c->peak,c->hits,c->misses,c->denied,c->evictions,c->reclaimed);}
}
#endif
/// 高压轨空闲保活毫秒；断电需等放电、再上电要数十毫秒，连续翻页期间不应反复开关。/ Idle keep-alive for the HV rails; power-off waits for discharge and power-on takes tens of ms, so do not toggle them between consecutive page turns.
#define RAILS_IDLE_MS 8000u
/// 供数不足后退回的安全像素时钟(MHz)。/ Safe pixel clock (MHz) used after a line-queue underrun.
#define PCLK_SAFE_MHZ READ_PICO_EPD_PCLK_MIN_MHZ
/// 轨到期时刻(ms)，0表示已断电。/ Rail expiry time (ms); 0 means the rails are off.
static uint64_t rails_deadline_ms;
/// 显示owner发布清理回执，产品owner下次操作消费。/ Display owner publishes a cleaning receipt for the next product operation.
static atomic_bool full_clean_completed;
/// 一旦出现供数欠载就停用扫描期重叠，避免PSRAM争用反复触发恢复。/ Stop scan-time overlap after any line-queue underrun so PSRAM contention cannot keep triggering recovery.
static atomic_bool overlap_disabled;
/// 立即断开高压轨；未上电时无操作。/ Drop the HV rails now; no-op when already off.
static void rails_release(void){if(rails_deadline_ms){rails_deadline_ms=0;epd_poweroff();}pn_device_power_busy(PN_POWER_RAILS,false);}
/// 主循环调用：轨空闲满期后断电。/ Called by the main loop: power the rails down once the idle period has elapsed.
static void rails_idle_check(uint64_t now){if(rails_deadline_ms && now>=rails_deadline_ms)rails_release();}
/// 阅读工具栏是否显示，以及最近一次呈现帧的副本（关闭工具栏时原样恢复）。/ Whether the reading toolbar is showing, and a copy of the latest presented frame (restored as is when the toolbar closes).
static bool toolbar_open;
static uint8_t *page_copy;
static bool lock_from_body; ///< 锁屏来源与能否热恢复分别记录 / Remember reading origin independently of warm resume eligibility
static const char *reader_notice; ///< 下一次工具栏携带错误反馈 / Error feedback included in the next toolbar
static bool progress_save_failed; ///< 后台保存失败，不冒充翻页失败 / Background save failure is distinct from turn failure
static pn_focus_t focus_nav PN_EXT_BSS; ///< 当前页的三键焦点表 / Three-key focus table of the current page
/* 局部刷新：GL16时只推变化的外接矩形（逻辑坐标，epdiy按旋转换算）；变化超过45%或没有已知参考则整屏。
 * 已显示参考就是epdiy后缓冲（每次绘制后与前缓冲一致），不再另存一份406KiB逻辑副本。
 * Partial refresh: for GL16 push only the bounding box of what changed (logical coordinates, rotated by epdiy); more than 45% changed or no known reference means a full update.
 * The shown reference is epdiy's back buffer (equal to the front buffer after every draw), so no separate 406 KiB logical copy is kept. */
#define PARTIAL_MAX_PERCENT 45
static pn_device_async_t async_port;
static void opening_controls(bool active){opening=active;if(active){pn_device_async_first_complete(&async_port,false);pn_async_block_controls(&async_port.input,true);pn_device_async_view(&async_port,18,false,input_flags);}else pn_device_async_first_complete(&async_port,false);}
/// 所有开书阶段共用取消出口；任务已结束或接管标志已清也必须归还输入门。/ Every opening stage shares this abort exit; return the input gate even after the job or takeover flag is gone.
static pn_status_t opening_abort(void){
    if(opening){covers_inactive=false;pn_opening_view_close(&opening_view);}
    if(opening_mount)sd_recovery.pending=false;
    opening_mount=false;
#if PN_DEVICE_TEST_CONSOLE
    if(index_gate)ESP_LOGI(TAG,"Whole-book index wait cancel t=%llu elapsed_ms=%llu displayed_pages=%u",(unsigned long long)now_ms(),(unsigned long long)(now_ms()-index_started_at),(unsigned)opening_index.pages);
#endif
    index_gate=false;
    if(identity_takeover_active)identity_job_stop();
    identity_takeover_active=false;identity_takeover_path[0]=0;opening_overlap_result=PN_BUSY;loading_shown=false;opening_sources_only=false;pending_highlight_jump_id=0;
    pn_status_t s=pn_epub_app_open_job_close(&foreground_open);opening_controls(false);return s;
}
static pn_feedback_t press_feedback; ///< 独立、可撤销的按下区域，不借用UI对象 / Independent reversible press region without borrowing UI objects
static pn_device_refresh_t maintenance; ///< 内容维护与可选反馈分开记账 / Content maintenance accounted separately from optional feedback
static pn_feedback_idle_t feedback_idle; ///< 产品owner的反馈定稿候选 / Product-owner feedback settle candidates
static pn_feedback_box_t content_area; ///< 最近内容回执的实际扫描范围 / Actual scan bounds of the latest content receipt
static bool settle_recoverable; ///< 只允许失败定稿的已确认图重建，不确认失败内容 / Rebuild only confirmed images after settle failure, never failed content
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
static atomic_bool list_unknown; ///< 半程驱动必须由灰阶/GC恢复，不能用旧back做内容差分 / Gray/GC must restore partial drives; old back cannot be used for content differences
static bool list_vcom_valid; ///< 启动门成功后固定，不读写VCOM副本 / Fixed after the boot gate, without reading/writing a VCOM copy
static pn_status_t list_present(void *,pn_list_stage_t,const pn_frame_t *,pn_follow_box_t,const pn_follow_job_t *);
#endif
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
static bool feedback_was_full; ///< 最近反馈回执已经做全屏清理 / The last feedback receipt performed full-screen cleaning
static void feedback_restore(void);
#endif
#if defined(ESP_PLATFORM)
static void profile_task_stacks(const char *phase){
    if(async_port.input_task_handle)ESP_LOGI(TAG,"stack phase=%s owner=input minimum_bytes=%u",phase,(unsigned)uxTaskGetStackHighWaterMark(async_port.input_task_handle));
    if(async_port.display_task_handle)ESP_LOGI(TAG,"stack phase=%s owner=display minimum_bytes=%u",phase,(unsigned)uxTaskGetStackHighWaterMark(async_port.display_task_handle));
}
#endif
#if defined(ESP_PLATFORM)
/// 临时借用 15/8/1 张表 / Borrow 15/8/1 LUTs per scan
static void *ripple_allocate(size_t bytes){
    return heap_caps_aligned_alloc(16,bytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
}
static unsigned lab_session; ///< 仅显示任务使用，零表示无效 / Display owner only, zero invalidates
static bool panel_deep_write; ///< 当前画面是否由深墨波形（GC16 或 48 相高清）写入，仅显示任务维护 / Whether the current panel frame came from a deep-ink write (GC16 or 48-phase crisp), owned by display task
/// 逻辑区域转换至物理账本 / Map logical bounds onto the physical ledger
static void note_region(int x,int y,int w,int h){
    pn_orientation_t o=pn_ui_orientation();
    if(o==PN_ORIENT_PORTRAIT)pn_device_ripple_note_area(hardware.framebuffer,hardware.hl.back_fb,y,684-x-w,h,w);
    else if(o==PN_ORIENT_LANDSCAPE_R)pn_device_ripple_note_area(hardware.framebuffer,hardware.hl.back_fb,x,y,w,h);
    else pn_device_ripple_note_area(hardware.framebuffer,hardware.hl.back_fb,1216-x-w,684-y-h,w,h);
}
static pn_device_ripple_memory_t ripple_memory;
/// 行段表开机时一次分配，避免运行中切碎PSRAM大块（大图解码需要连续大块）；片内LUT只在扫描期间临时借用，传书等不再因片内不足失败。
/// Row runs are allocated once at boot so they never fragment large PSRAM blocks later (big image decodes need them); internal LUTs are borrowed only during a scan so transfers no longer fail on internal shortages.
static void ripple_memory_ensure(void){
    for(int i=0;i<2;i++)if(!ripple_memory.rows[i])ripple_memory.rows[i]=heap_caps_malloc(sizeof(pn_ripple_row_t)*PN_RIPPLE_ROWS,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
}
#endif
/// 书库翻页：只局部替换变化的列表像素，不升级为内容风险整屏GC16。/ Library paging: replace only the changed list pixels locally, never escalating to a content-risk full GC16.
static atomic_bool shelf_flip;
/// 管理页整屏保洁间隔与一级页切换提示（按刷新档位映射，跨线程原子同步）。
/// Management full-clean interval and root-tab switch hint (mapped from refresh level, atomically synced across tasks).
static atomic_uint mgmt_refresh_limit=8u;
static atomic_bool mgmt_root_switch;
static atomic_int root_effect_direction; ///< 仅在已确认的一级导航调用内有效 / Valid only within a committed root navigation
static unsigned mgmt_clean_limit_for_flags(uint8_t flags){
    unsigned pages=pn_settings_refresh_pages(flags);
    return pages<=8u?6u:(pages<=14u?8u:12u);
}
static void sync_mgmt_refresh_limit(uint8_t flags){
    atomic_store(&mgmt_refresh_limit,mgmt_clean_limit_for_flags(flags));
}
static pn_status_t present_panel(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)ctx;
    content_area=(pn_feedback_box_t){0};settle_recoverable=false;
    int root_direction=atomic_exchange(&root_effect_direction,0);(void)root_direction;
#ifdef CONFIG_PN_TEST_CONSOLE
    bool lab=pn_lab_profile_valid(profile);
#else
    const bool lab=false;
#endif
#ifdef ESP_PLATFORM
    unsigned group=lab?(profile-PN_REFRESH_LAB_BASE)/20u:0;
    unsigned rotation=lab?(profile-PN_REFRESH_LAB_BASE)/5u%4u:0;
    unsigned session=1+group*4+rotation+4u*PN_LAB_GROUP_COUNT*pn_ui_orientation();
    pn_lab_stage_t stage=lab?pn_lab_stage(profile):PN_LAB_BLANK;
    bool writing=pn_lab_writes_seed(group);
    bool lab_follow=lab && stage==PN_LAB_FIRST && pn_lab_uses_follow(group);
    bool lab_gc=lab && (stage==PN_LAB_BLANK || stage==PN_LAB_REFERENCE || (stage==PN_LAB_SEED && !writing));
    bool start=stage==PN_LAB_BLANK || (stage==PN_LAB_SEED && !writing);
    bool valid_round=start || lab_session==session;
    lab_session=0;
    if(lab_gc)profile=PN_REFRESH_GC16;
#endif
    bool reading_exit=profile==PN_REFRESH_EXIT_GC16;
    // 水波纹只在已知参考的正文翻页执行；其余情况按普通GL16显示，不让特效阻塞翻页。
    // Ripple runs only for reading turns with a known reference; otherwise show as plain GL16 so the effect never blocks a turn.
    bool ripple_clean=profile==PN_REFRESH_RIPPLE_CLEAN || profile==PN_REFRESH_RIPPLE_CLEAN_REVERSE;
    bool ripple_turn=ripple_clean || profile==PN_REFRESH_RIPPLE || profile==PN_REFRESH_RIPPLE_REVERSE,ripple_reverse=profile==PN_REFRESH_RIPPLE_REVERSE || profile==PN_REFRESH_RIPPLE_CLEAN_REVERSE;
    bool crisp_turn=profile==PN_REFRESH_CRISP;
    bool fast_turn=profile==PN_REFRESH_FAST_TURN;
    // 退路：清理页按原GC16、普通/高清/极速页按GL16进入公共决策流程。/ Fallback: cleaning pages enter as GC16, ordinary/crisp/fast turns as GL16.
    if(ripple_turn)profile=ripple_clean?PN_REFRESH_GC16:PN_REFRESH_GL16;
    else if(crisp_turn || fast_turn)profile=PN_REFRESH_GL16;
    uint64_t prepared_at=now_ms();
    (void)prepared_at; // 无日志主机桩仍编译同源路径。/ Compile the same path with logging disabled in host stubs.
    if(profile==PN_REFRESH_DU)return PN_UNSUPPORTED;
    // 先转换到前缓冲，再与后缓冲（已显示参考）比较；未知参考时不比较。/ Convert into the front buffer first, then compare with the back buffer (shown reference); skip comparison without a known reference.
    pn_status_t converted=pn_device_frame_copy(frame,hardware.framebuffer,684u*1216u/2u);if(converted!=PN_OK)return converted;
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
    if(atomic_exchange(&list_unknown,false)){
        panel_known=false;
#ifdef ESP_PLATFORM
        panel_deep_write=false;
#endif
    }
#endif
    uint64_t converted_at=now_ms();(void)converted_at;
    pn_device_box_t dirty={0};uint8_t dirty_rows[PN_DEVICE_ROW_MASK_BYTES];bool known=panel_known && pn_device_frame_dirty_mask(hardware.framebuffer,hardware.hl.back_fb,684u*1216u/2u,8,&dirty,dirty_rows,sizeof dirty_rows)==PN_OK;
    EpdRect changed={.x=dirty.x,.y=dirty.y,.width=dirty.width,.height=dirty.height};
    uint64_t dirty_at=now_ms();(void)dirty_at;
#ifdef ESP_PLATFORM
    if(lab && (!known || !valid_round || atomic_load(&deep_clean_pending) || (stage==PN_LAB_REFERENCE && changed.width))){
        pn_device_ripple_scope(0);
        return PN_IO;
    }
    unsigned purpose=atomic_load(&turn_scope);
    if(lab)pn_device_ripple_scope(0x10000u+session);
    else if(!known || fast_turn || reading_exit || !atomic_load(&keep_candidates) || root_direction || atomic_load(&shelf_flip))pn_device_ripple_scope(0);
    else if(purpose)pn_device_ripple_scope((purpose+pn_settings_white_push())|(pn_settings_same_page_push()?0x80000000u:0u));
#endif
    if(profile==PN_REFRESH_GL16 && known && !changed.width && !atomic_load(&deep_clean_pending))return PN_OK;
    enum EpdDrawMode mode=(reading_exit || profile==PN_REFRESH_GC16)?MODE_GC16:MODE_GL16;
    // 风险或累计满额时在本次提交选择现有GC16，保持目标帧。/ Select existing GC16 within this submission for risk or accumulated limits, preserving the target frame.
    // 管理页按刷新档位使用独立保洁周期（清晰6/均衡8/省电12），一级页切换或离开设置达到半周期提前清残影，不再降级为GL16白推。
    // Management pages use a separate clean interval derived from refresh level (6/8/12), cleaning early on root-tab switches at half-interval with real GC16 instead of GL16 white-push.
    bool body_refresh=lab || atomic_load(&reading_presentation),game_refresh=atomic_load(&sudoku_presentation);
    unsigned mgmt_limit=atomic_load(&mgmt_refresh_limit);if(mgmt_limit<4u || mgmt_limit>24u)mgmt_limit=8u;
    unsigned tab_limit=(mgmt_limit+2u)/3u;if(tab_limit<2u)tab_limit=2u;
    bool root_switch=atomic_exchange(&mgmt_root_switch,false);
    bool mgmt_due=!reading_exit && !body_refresh && !game_refresh && (maintenance.management+1u>=mgmt_limit || (root_switch && maintenance.management+1u>=tab_limit));
    // 退出阅读已有完整整屏GC16，GC16/深清/到期维护也已指定整屏路径，均不再做内容风险与局部区域分类。
    // Reading exit already selects full-screen original GC16; GC16/deep clean/due maintenance also select a full path, so skip content-risk and regional classification.
    bool full_clean=reading_exit || profile==PN_REFRESH_GC16 || atomic_load(&deep_clean_pending) || mgmt_due;
    pn_device_refresh_plan_t maintenance_plan=(lab || !known || full_clean || game_refresh)?(pn_device_refresh_plan_t){.area=dirty}:pn_device_refresh_plan_ex(&maintenance,hardware.framebuffer,hardware.hl.back_fb,body_refresh,body_refresh && atomic_load(&reading_background),dirty,dirty_rows,sizeof dirty_rows);
    const char *reason=mode==MODE_GC16?"requested":body_refresh?"reading":"management";
    (void)reason;
    // 大面积灰/深色内容（书库封面、自定义横幅、壁纸缩略图等）切回浅底时，允许管理页升级为完整GC16清残影。
    // When large gray/dark content (covers, banners, thumbnails) transitions back to white, allow management pages to escalate to full GC16.
    if(mode!=MODE_GC16 && maintenance_plan.content_clean && !atomic_load(&shelf_flip)){mode=MODE_GC16;reason="content-transition";}
    if(mgmt_due && mode!=MODE_GC16){mode=MODE_GC16;reason=(maintenance.management+1u>=mgmt_limit)?"maintenance":"tab-clean";}
    // 已知参考的普通管理操作仍只局部替换变化像素，避免每次点按整屏闪动；需要区域整理或GC16保洁时走完整驱动。
    // Ordinary management updates with a known reference replace only changed pixels locally to avoid flashing on every tap; regional settling or GC16 cleans run the full drive.
    bool flip=known && !reading_exit && !body_refresh && mode!=MODE_GC16 && !maintenance_plan.regional;
    (void)flip;
    uint64_t maintenance_at=now_ms();(void)maintenance_at;
    read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);epd_poweron();
    bool management_full=false;
    enum EpdDrawError result;
    uint64_t panel_at=now_ms();
    (void)panel_at;
    bool deep_clean=atomic_exchange(&deep_clean_pending,false);
    content_area=(pn_feedback_box_t){0,0,pn_ui_width(),pn_ui_height()};
    // 完整清理借用现成48相GC16，普通GL16保留当前表，退出阅读仍沿用36相原表；本次扫描结束总是归还指针。
    // Full cleans borrow the existing 48-phase GC16 while GL16 keeps the current table and reading-exit keeps the 36-phase table; always restore the pointer after this scan.
    const void *reading_waveform=hardware.hl.waveform;
    bool full_gc16=!reading_exit && (mode==MODE_GC16 || !panel_known || deep_clean);
    if(full_gc16)hardware.hl.waveform=&E0470_FULL_WAVEFORM;
    bool selective_clean=false;
#if defined(ESP_PLATFORM)
    const EpdWaveform *ripple_wave=NULL;
    bool clean_wanted=ripple_clean || mode==MODE_GC16;
    // 用户设定的周期清屏覆盖所有像素，即使此前白推已将像素移出账本。/ An explicitly requested reading clean drives even pixels retired by earlier white pushes.
    if(!known || (body_refresh && profile==PN_REFRESH_GC16))pn_device_ripple_ghost_forget();
    // 正文直接/高清/水波纹普通页启用跨页残影账本静默白推（0→15纯白相，无黑闪）；
    // 平铺与水波纹都保留既有扫描顺序；明确请求的周期清屏驱动全部像素，内容触发的清理可按账本选择。
    // Direct/crisp/ripple ordinary reading turns enable per-pixel ghost-ledger white-push (0->15 pure white phases, no dark flash);
    // Keep the flat or staggered scan order; requested periodic cleans drive all pixels and content-triggered cleans may use the ledger.
    bool flat_engine=!ripple_turn && body_refresh && known && !deep_clean && !reading_exit && (!fast_turn || mode==MODE_GC16);
    bool root_effect=root_direction && !body_refresh && !game_refresh && !maintenance_plan.regional && mode==MODE_GL16;
    if(root_effect)ripple_reverse=root_direction>0;
    bool use_engine=!lab_gc && (((ripple_turn || flat_engine) && body_refresh) || root_effect) && known && !deep_clean && !reading_exit;
    bool lab_push=lab && (group<=PN_LAB_FULL || lab_follow);
    bool white_push=(lab?lab_push:purpose!=0) && use_engine && !root_effect && !clean_wanted && pn_device_ripple_ghost_selective();
    int ripple_mode=clean_wanted?MODE_GC16:MODE_GL16;
    const EpdWaveform *crisp_wave=pn_device_wave_full_aligned()?pn_device_wave_full_aligned():&E0470_FULL_WAVEFORM;
    const EpdWaveform *engine_source=(flat_engine && !clean_wanted && crisp_turn)?crisp_wave:hardware.hl.waveform;
    unsigned motion=0;
    if(ripple_turn && body_refresh && !lab)motion=pn_settings_scan_enabled()==1?2:1;
    bool tick_group=group==PN_LAB_TICK_OFF || group==PN_LAB_TICK_ON;
    if(lab && !lab_gc){
        bool use48=(stage==PN_LAB_SEED && (group==PN_LAB_WRITE48 || group==PN_LAB_FOLLOW_48)) || (stage!=PN_LAB_SEED && group==PN_LAB_ERASE48);
        engine_source=tick_group?&E0470_WAVEFORM:use48?pn_device_wave_full_aligned():pn_device_wave_aligned();
    }
    unsigned requested=flat_engine?1:motion==2?PN_SWEEP_BANDS:PN_RIPPLE_BANDS;
    bool allocated=use_engine && pn_device_ripple_allocate(&ripple_memory,&motion,&flat_engine,ripple_reverse,ripple_allocate);
    if(use_engine && requested!=ripple_memory.table_capacity)
        ESP_LOGW(TAG,"LUT requested=%u actual=%u largest=%u",requested,ripple_memory.table_capacity,(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    bool rippling=allocated && pn_device_ripple_begin_motion(motion,&ripple_memory,engine_source,ripple_mode,ripple_reverse,flat_engine,white_push,hardware.hl.difference_fb,&ripple_wave);
#ifdef CONFIG_PN_TEST_CONSOLE
    if(lab && rippling)pn_device_ripple_lab_columns(pn_ui_orientation(),rotation,group==PN_LAB_FULL,group==PN_LAB_TICK_ON,lab_follow);
    if(lab)ESP_LOGI(TAG,"lab group=%u rotation=%u stage=%u source=%s phases=%d skip=0",group,rotation,(unsigned)stage,lab_gc?"GC16":tick_group?"unaligned-37":"aligned",lab_gc?48:rippling?pn_device_ripple_ticks():0);
#endif
    const bool body_push=body_refresh && !lab && rippling && white_push;
    // 直接/水波纹/扫描开启「当页补白」时每页追加；关闭时维持全刷/高清深墨后的首翻追加。
    // Direct/ripple/scan append every turn when same-page push is on; when off, keep post-deep-write first-turn follow only.
    const bool body_follow=body_push && (panel_deep_write || (!crisp_turn && pn_settings_same_page_push()));
    unsigned push=pn_settings_white_push();
    if(body_push){
        pn_device_ripple_body_push(push);
        if(body_follow)pn_device_ripple_body_follow();
    }
    bool lab_valid=!lab || lab_gc || (rippling && !clean_wanted && (!lab_push || white_push));
    selective_clean=rippling && clean_wanted && pn_device_ripple_ghost_selective();
    if(!rippling && ripple_memory.tables){heap_caps_free(ripple_memory.tables);ripple_memory.tables=NULL;ripple_memory.table_capacity=0;}
    bool white_cleaned=false;
    // 非账本驱动的普通显示先比较目标帧与已显示参考，把将变化的像素记入账本。/ Non-engine draws record the pixels about to change by comparing target with the shown reference.
    if(known && !rippling && mode==MODE_GL16)note_region(changed.x,changed.y,changed.width,changed.height);
#else
    (void)ripple_reverse;(void)ripple_turn;(void)crisp_turn;(void)fast_turn;bool white_cleaned=false;
#endif
    if(!panel_known || deep_clean){
        reason=deep_clean?(reading_exit?"game-exit-clear":"manual"):"unknown-reference";mode=MODE_GC16;
        // 游戏退出的清屏与目标帧共用此分支，只清一次再从白场显示，不追加退出GC16扫描。/ Game exit clears once in this branch, then displays the target from white without another exit-GC16 scan.
        const void *saved=hardware.hl.waveform;if(reading_exit && deep_clean)hardware.hl.waveform=&E0470_WAVEFORM;
        epd_clear();result=epd_hl_update_screen_from_white(&hardware.hl,MODE_GC16,25);hardware.hl.waveform=saved;
    }
    else if(reading_exit){
        // 退出正文直接用完整原表GC16显示目标首页/书库；不先清白、不借局部或同色清零表，失败也归还阅读波形。
        // Present the target home/library with full-screen original GC16 on exit; no white pre-pass, partial or same-color-suppressed table, restoring the reading waveform even on failure.
        const void *saved=hardware.hl.waveform;hardware.hl.waveform=&E0470_WAVEFORM;
        result=epd_hl_update_screen_full(&hardware.hl,MODE_GC16,25);hardware.hl.waveform=saved;
        management_full=true;reason="reading-exit-gc16";
    }
#if defined(ESP_PLATFORM)
    else if(rippling){
        // 普通翻页使用账本白推；到期清理使用完整 GC16。
        // Ordinary turns use ledger white pushes; scheduled cleans use the full GC16 transitions.
        const EpdWaveform *saved=hardware.hl.waveform;hardware.hl.waveform=ripple_wave;
        // 补白改变差分索引，不能沿用改写前的跳相缓存。/ Pushes change transition indices, invalidating cached leading holds.
        epd_set_leading_skip(false);
        const bool want_follow=lab_follow || body_follow;
#ifdef CONFIG_PN_TEST_CONSOLE
        uint64_t gl_start=want_follow?now_ms():0;
#endif
        result=epd_hl_update_screen_full(&hardware.hl,(enum EpdDrawMode)ripple_mode,25);
        bool follow_ran=false;
        if(want_follow){
            // 同一上电窗口内重扫相同目标，首擦失败绝不追加；无深黑转白像素时跳过二次扫描。
            // Repeat the identical target on powered rails only after a successful first pass; skip when no deep-black pixels erased to white.
#ifdef CONFIG_PN_TEST_CONSOLE
            uint64_t gl_end=now_ms();
#endif
            bool needed=result==EPD_DRAW_SUCCESS && lab_valid && pn_device_ripple_follow_needed();
            unsigned follow_frames=0;
            if(needed){
                if(lab_follow){
                    if(pn_device_ripple_follow_begin()){
                        follow_ran=true;follow_frames=E0470_FOLLOW_FRAMES;
                        hardware.hl.waveform=&E0470_FOLLOW_WAVEFORM;
                        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FAST);
                        result=epd_hl_update_screen_full(&hardware.hl,MODE_DU,25);
                        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
                    }else lab_valid=false;
                }else{
                    // 正文跳过重复整屏差分与回写：单遍写有效行差分并直驱 4 相（3W+1H）原厂 FOLLOW 视图。
                    // Skip redundant full-screen diff/memcpy for body turns: fill dirty rows directly and drive the borrowed 4-phase (3W+1H) factory FOLLOW view.
                    const EpdWaveform *follow_wave=NULL;
                    if(pn_device_ripple_follow_prepare(&E0470_FOLLOW_WAVEFORM,hardware.hl.difference_fb,
                            hardware.hl.dirty_lines,hardware.hl.dirty_columns,&follow_wave)){
                        follow_ran=true;follow_frames=PN_DEVICE_FOLLOW_BODY_PHASES;
                        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FAST);
                        result=epd_draw_base(epd_full_screen(),hardware.hl.difference_fb,epd_full_screen(),
                            MODE_PACKING_1PPB_DIFFERENCE|MODE_DU,25,
                            hardware.hl.dirty_lines,hardware.hl.dirty_columns,follow_wave);
                        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
                    }
                }
            }else if(lab_follow && result!=EPD_DRAW_SUCCESS)lab_valid=false;
            (void)follow_frames;
#ifdef CONFIG_PN_TEST_CONSOLE
            if(lab_follow)ESP_LOGI(TAG,"lab group=%u gl37_ms=%llu follow_ms=%llu frames=%u status=%u",group,
                     (unsigned long long)(gl_end-gl_start),(unsigned long long)(follow_ran?now_ms()-gl_end:0),
                     follow_frames,(unsigned)result);
            else ESP_LOGI(TAG,"body_follow gl_ms=%llu follow_ms=%llu ran=%d frames=%u status=%u",
                     (unsigned long long)(gl_end-gl_start),(unsigned long long)(follow_ran?now_ms()-gl_end:0),
                     (int)follow_ran,follow_frames,(unsigned)result);
#endif
        }
        (void)follow_ran;
        epd_set_leading_skip(true);
        hardware.hl.waveform=saved;
        // 同步驱动已等待两个供数任务，至此才可释放表。/ The synchronous driver has joined both producers before release.
        if(!pn_device_ripple_end() && result==EPD_DRAW_SUCCESS)result=EPD_DRAW_LOOKUP_NOT_IMPLEMENTED;
        mode=(enum EpdDrawMode)ripple_mode;
        reason=ripple_mode==MODE_GC16?(flat_engine?"direct-clean":"ripple-clean"):flat_engine?(crisp_turn?"crisp-48":"direct-wp"):root_effect?"root-ripple":"ripple";
#ifdef CONFIG_PN_TEST_CONSOLE
        if(body_push){
            static const char *const names[][3]={
                {"direct-wp875","direct-full","direct-adaptive"},
                {"ripple-wp875","ripple-full","ripple-adaptive"},
                {"scan-wp875","scan-full","scan-adaptive"},
                {"crisp-wp875","crisp-full","crisp-adaptive"}
            };
            static const char *const follow_names[]={"direct-follow3w","ripple-follow3w","scan-follow3w","crisp-follow3w"};
            reason=follow_ran?follow_names[crisp_turn?3:motion]:names[crisp_turn?3:motion][push];
        }else if(clean_wanted && motion==2)reason="scan-clean";
#endif
        heap_caps_free(ripple_memory.tables);ripple_memory.tables=NULL;ripple_memory.table_capacity=0;
    }
    else if(fast_turn && body_refresh && known && !deep_clean && mode==MODE_GL16){
        // 极速使用八帧 FOLLOW，DU 仅为模式编号。/ Fast scan uses eight-frame FOLLOW with the DU mode ID.
        const int uw=pn_ui_width(),uh=pn_ui_height();
        const int footer_band=pn_ui_landscape()?uh-60:PN_READER_FOOTER_BAND_Y;
        bool footer=changed.width && changed.y+changed.height>footer_band;
        content_area.height=footer?uh:footer_band;
        const EpdWaveform *saved=hardware.hl.waveform;hardware.hl.waveform=&E0470_FOLLOW_WAVEFORM;
        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FAST);
        result=epd_hl_update_area(&hardware.hl,MODE_DU,25,(EpdRect){0,0,uw,footer?uh:footer_band});
        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
        hardware.hl.waveform=saved;
        reason="fast-follow-8";
    }
#endif
    // 已知参考帧的周期GC16直接全屏转换；无需先另做一次白场清除。/ Periodic GC16 with a known reference directly updates every pixel without an extra white-field clear.
    else if(mode==MODE_GC16){
#ifdef ESP_PLATFORM
        if(lab_gc)epd_set_leading_skip(false);
#endif
        result=epd_hl_update_screen_full(&hardware.hl,MODE_GC16,25);
#ifdef ESP_PLATFORM
        if(lab_gc)epd_set_leading_skip(true);
#endif
        management_full=!body_refresh;
    }
#if defined(ESP_PLATFORM)
    else if(flip && changed.width && pn_device_wave_menu()){
        // 只扫变化外接框，且框内颜色未变的像素（标题、底栏、留白）不驱动，避免整屏闪动；累计仍计入管理带维护。
        // Scan only the changed bounds and leave unchanged pixels (header, bar, margins) undriven to avoid a full-screen flicker; the update still counts toward band maintenance.
        const EpdWaveform *saved=hardware.hl.waveform;hardware.hl.waveform=pn_device_wave_menu();
        result=epd_hl_update_area_full(&hardware.hl,MODE_GL16,25,changed);
        hardware.hl.waveform=saved;
        content_area=(pn_feedback_box_t){changed.x,changed.y,changed.width,changed.height};reason=atomic_load(&shelf_flip)?"shelf-flip":"local";
    }
#endif
    else if(body_refresh){
        // 页脚未变时只全像素清理正文带，不驱动灰色进度轨；页脚变化时合并为一次整屏更新。
        // 面板旋转90°，逻辑页脚是横跨全部物理行的窄列，单独再画一次也要扫完整帧（真机约+400ms，扫描877ms）。
        // Without footer changes clean only the body band, leaving the gray rail undriven; with footer changes merge into one full-screen update.
        // The panel is rotated 90 degrees, so the logical footer is a narrow column across every physical row and a separate draw costs a whole extra scan (about +400 ms on device, 877 ms scans).
        const int uw=pn_ui_width(),uh=pn_ui_height();
        const int footer_band=pn_ui_landscape()?uh-60:PN_READER_FOOTER_BAND_Y;
        bool footer=changed.width && changed.y+changed.height>footer_band;
        content_area.height=footer?uh:footer_band;
#if defined(ESP_PLATFORM)
        // 退路（如片内暂不足分配1KiB表）：仍优先用同色清零表避免整页白底闪动。/ Fallback when 1 KiB table alloc fails: still prefer changed-only wave to avoid background flicker.
        const EpdWaveform *saved=hardware.hl.waveform;
        if(pn_device_wave_changed_only())hardware.hl.waveform=pn_device_wave_changed_only();
        result=epd_hl_update_area_full(&hardware.hl,MODE_GL16,25,(EpdRect){0,0,uw,footer?uh:footer_band});
        hardware.hl.waveform=saved;
#else
        result=epd_hl_update_area_full(&hardware.hl,MODE_GL16,25,(EpdRect){0,0,uw,footer?uh:footer_band});
#endif
    }
    else{
        pn_device_box_t planned=maintenance_plan.area;
        EpdRect box={planned.x,planned.y,planned.width,planned.height};int limit=actions_mode && !actions.confirming?60:PARTIAL_MAX_PERCENT;
        bool partial=!body_refresh && mode==MODE_GL16 && known && (long)box.width*box.height*100<=684L*1216L*limit;
        management_full=!partial;
        if(partial)content_area=(pn_feedback_box_t){box.x,box.y,box.width,box.height};
        if(maintenance_plan.regional)reason="regional-settle";
        // 不变帧已在上电及转换前返回，不消耗软刷新额度。/ Unchanged frames returned before power-up/conversion without consuming the soft-refresh allowance.
        if(partial && !box.width)result=EPD_DRAW_SUCCESS;
        else if(partial)result=epd_hl_update_area_full(&hardware.hl,mode,25,box);
        else result=epd_hl_update_screen_full(&hardware.hl,mode,25);
    }
#if defined(ESP_PLATFORM)
    // 不把整刷回退当成有效样本。/ Never report a fallback clean as a valid experiment.
    if(lab && result!=EPD_DRAW_SUCCESS)lab_valid=false;
#endif
    bool rebuilt=(result&EPD_DRAW_EMPTY_LINE_QUEUE)!=0;
    if(rebuilt){
        // 供数不足：退回安全时钟，白场重建参考帧，目标帧保留在framebuffer。/ Underrun: fall back to the safe clock and rebuild the reference frame from white; the target stays in the framebuffer.
        ESP_LOGW(TAG,"Line queue underrun, pclk back to %d MHz",PCLK_SAFE_MHZ);
        read_pico_epd_set_pclk(PCLK_SAFE_MHZ);read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
        if(!reading_exit){hardware.hl.waveform=&E0470_FULL_WAVEFORM;full_gc16=true;}
        epd_clear();result=epd_hl_update_screen_from_white(&hardware.hl,MODE_GC16,25);mode=MODE_GC16;reason="underrun";selective_clean=false;atomic_store(&overlap_disabled,true);
        content_area=(pn_feedback_box_t){0,0,pn_ui_width(),pn_ui_height()};
    }
    uint64_t scanned_at=now_ms();(void)scanned_at;
    hardware.hl.waveform=reading_waveform;
    panel_known=result==EPD_DRAW_SUCCESS;
#if defined(ESP_PLATFORM)
    if(!panel_known)panel_deep_write=false;
    else if(mode==MODE_GC16)panel_deep_write=true;
    else if(body_refresh)panel_deep_write=!lab && crisp_turn;
    // 以最终物理结果为准，包含欠载后的重建。/ Include underrun recovery in the final physical outcome.
    pn_device_ripple_finish(panel_known,mode==MODE_GC16 && (!rippling || rebuilt));
    if(lab_follow && !lab_valid)pn_device_ripple_ghost_forget();
    if(lab && panel_known && lab_valid && stage!=PN_LAB_REFERENCE)lab_session=session;
    if(lab && (!lab_valid || stage==PN_LAB_REFERENCE))pn_device_ripple_scope(0);
#endif
    if(panel_known){
        // 完整GC16清零维护计数与全部局部带，防止下次立即再触发。/ Full GC16 resets maintenance counters and all local bands so it does not retrigger at once.
        pn_device_refresh_commit(&maintenance,body_refresh || game_refresh,mode==MODE_GC16 || white_cleaned,management_full,maintenance_plan);
        if((mode==MODE_GC16 && !selective_clean) || white_cleaned)atomic_store(&full_clean_completed,true);
    }else if(deep_clean)atomic_store(&deep_clean_pending,true);
    // epdiy已把前缓冲写入后缓冲；失败时panel_known=false，下次从白场整屏重建。/ epdiy already copied the front buffer into the back buffer; on failure panel_known=false forces a full rebuild from white next time.
    // 成功则保活到空闲期满；失败立即断电。/ Keep the rails up until idle expiry on success; drop them at once on failure.
    rails_deadline_ms=now_ms()+RAILS_IDLE_MS;pn_device_power_busy(PN_POWER_RAILS,true);if(!panel_known)rails_release();
    if(!panel_known)ESP_LOGE(TAG,"Panel present failed: %u",(unsigned)result);
    if(full_gc16)ESP_LOGI(TAG,"%s clean waveform=full-gc16 phases=48 status=%u",body_refresh?"Reading":"Menu",(unsigned)result);
    ESP_LOGI(TAG,"Present mode=%u reason=%s body=%d prepare=%llu ms panel=%llu ms pool=%u/%u",(unsigned)mode,reason,body_refresh,(unsigned long long)(panel_at-prepared_at),(unsigned long long)(now_ms()-panel_at),(unsigned)pool.used,(unsigned)pool.limit);
    ESP_LOGI(TAG,"Display stages dirty=%llu convert=%llu maintenance=%llu power=%llu scan=%llu remember=%llu ms",(unsigned long long)(dirty_at-converted_at),(unsigned long long)(converted_at-prepared_at),(unsigned long long)(maintenance_at-dirty_at),(unsigned long long)(panel_at-maintenance_at),(unsigned long long)(scanned_at-panel_at),(unsigned long long)(now_ms()-scanned_at));
#if defined(ESP_PLATFORM)
    if(!lab_valid){
        ESP_LOGW(TAG,"Invalid lab scan group=%u stage=%u",group,(unsigned)stage);
        return PN_IO;
    }
#endif
    return panel_known?PN_OK:PN_IO;
}
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
/// 显示owner的有界局部反馈，仅使用原FOLLOW表；恢复失败时丢失已知参考。/ Display-owner bounded feedback using the original FOLLOW table; failed restoration loses the known reference.
static pn_status_t feedback_panel(void *ctx,const pn_feedback_patch_t *patch){
    feedback_was_full=false;
    (void)ctx;if(!patch || atomic_load(&reading_presentation) || atomic_load(&deep_clean_pending))return PN_EMPTY;
#ifdef ESP_PLATFORM
    lab_session=0;
#endif
    if(patch->settle){
        pn_feedback_box_t b=patch->box;
        if(patch->pressed || patch->frame.pixels || b.x!=0 || b.width!=pn_ui_width() || b.y<0 || b.y%64 || b.height<64 || b.height%64 || b.height>pn_ui_height()-b.y)return PN_INVALID;
        if(press_feedback.active)return PN_BUSY;
        if(!panel_known && !settle_recoverable)return PN_EMPTY;
        // 定稿只重新驱动当前确认图，不能展示转换中或失败的内容目标。
        // Settling re-drives the confirmed image, never a converted or failed content target.
        memcpy(hardware.framebuffer,hardware.hl.back_fb,684u*1216u/2u);read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);epd_poweron();
        bool full=!panel_known;enum EpdDrawError result;
        if(full){epd_clear();result=epd_hl_update_screen_from_white(&hardware.hl,MODE_GC16,25);}
        else result=epd_hl_update_area_full(&hardware.hl,MODE_GL16,25,(EpdRect){b.x,b.y,b.width,b.height});
        if(result&EPD_DRAW_EMPTY_LINE_QUEUE){read_pico_epd_set_pclk(PCLK_SAFE_MHZ);atomic_store(&overlap_disabled,true);epd_clear();result=epd_hl_update_screen_from_white(&hardware.hl,MODE_GC16,25);full=true;}
        panel_known=result==EPD_DRAW_SUCCESS;settle_recoverable=!panel_known;
#ifdef ESP_PLATFORM
        if(!panel_known)panel_deep_write=false;else if(full)panel_deep_write=true;
        pn_device_ripple_finish(panel_known,full);
#endif
        if(panel_known){if(full){pn_device_refresh_commit(&maintenance,false,true,true,(pn_device_refresh_plan_t){0});atomic_store(&full_clean_completed,true);}else pn_device_refresh_settle(&maintenance,(pn_device_box_t){b.x,b.y,b.width,b.height});}
        rails_deadline_ms=now_ms()+RAILS_IDLE_MS;pn_device_power_busy(PN_POWER_RAILS,true);if(!panel_known)rails_release();
        ESP_LOGI(TAG,"Feedback settle y=%d height=%d result=%u full=%d",b.y,b.height,(unsigned)result,(int)full);
        return panel_known?PN_OK:PN_IO;
    }
    settle_recoverable=false;
    if(patch->pressed && !panel_known)return PN_EMPTY;
    if(patch->frame.height<1 || patch->frame.width<1 || patch->frame.stride>PN_FEEDBACK_MAX_PIXELS/2u/(size_t)patch->frame.height)return PN_INVALID;
    pn_status_t s=pn_device_frame_patch(&patch->frame,patch->box,hardware.framebuffer,684u*1216u/2u);if(s!=PN_OK)return s;
#if defined(ESP_PLATFORM)
    // 按下反馈也记入残影账本，不让菜单维护因此退回整屏GC16。/ Press feedback is recorded in the ghost ledger too, so menu maintenance does not fall back to full GC16.
    if(panel_known)note_region(patch->box.x,patch->box.y,patch->box.width,patch->box.height);else pn_device_ripple_ghost_forget();
#endif
    enum EpdDrawError result;
    epd_poweron();
    if(!panel_known){
        // 失败的短扫描只动过此区域；原图补回后以既有GC16重建整个参考。
        // A failed short scan touched only this region; restore its original pixels then rebuild the complete reference with existing GC16.
        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);epd_clear();result=epd_hl_update_screen_from_white(&hardware.hl,MODE_GC16,25);
        if(result==EPD_DRAW_SUCCESS){pn_device_refresh_commit(&maintenance,false,true,true,(pn_device_refresh_plan_t){0});atomic_store(&full_clean_completed,true);feedback_was_full=true;}
    }else{
        const void *saved=hardware.hl.waveform;hardware.hl.waveform=&E0470_FOLLOW_WAVEFORM;read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FAST);
        pn_feedback_box_t b=patch->box;result=epd_hl_update_area(&hardware.hl,MODE_DU,25,(EpdRect){b.x,b.y,b.width,b.height});
        hardware.hl.waveform=saved;read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
    }
    if(result&EPD_DRAW_EMPTY_LINE_QUEUE){read_pico_epd_set_pclk(PCLK_SAFE_MHZ);atomic_store(&overlap_disabled,true);}
#ifdef ESP_PLATFORM
    if(result!=EPD_DRAW_SUCCESS)panel_deep_write=false;else if(feedback_was_full)panel_deep_write=true;
    pn_device_ripple_finish(result==EPD_DRAW_SUCCESS,!panel_known);
#endif
    panel_known=result==EPD_DRAW_SUCCESS;rails_deadline_ms=now_ms()+RAILS_IDLE_MS;pn_device_power_busy(PN_POWER_RAILS,true);if(!panel_known)rails_release();
    return panel_known?PN_OK:PN_IO;
}
#endif
static pn_status_t present_impl(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)ctx;
    // 临时子页/模态在下一轮发布view前也必须撤销旧底栏资格；只有主循环在已返回一级页后重新启用。
    // Transient subpages/modals revoke old root eligibility before the next view publication; only the loop enables it again after returning to a root.
    if(async_port.panel && root_navigation_hit(pn_ui_width()/8,pn_w_nav_y()+pn_w_nav_h()/2)<0)pn_async_set_root(&async_port.input,false);
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
    pn_status_t stopped=pn_font_manage_motion_abort(&font_manage);if(stopped!=PN_OK)return stopped;
    stopped=pn_toc_ui_motion_abort(&toc);if(stopped!=PN_OK)return stopped;
#endif
    settle_recoverable=false; // 新内容尝试即交回其确认责任，定稿不得替代。/ A new content attempt owns its receipt; settling must never substitute for it.
    // 池只由产品worker分配；显示任务只写epdiy自有缓冲。/ Only the product worker allocates; display writes only epdiy-owned buffers.
    if(!reader_active() && !lock_from_body){pn_free(page_copy);page_copy=NULL;}
    const int uw=pn_ui_width(),uh=pn_ui_height();const size_t us=pn_ui_stride();
    bool backup=reader_active() && !locked && !toolbar_open && !footnote_ui.active && !lp_menu.active && dict_ui.mode==PN_DUI_CLOSED && frame->width==uw && frame->height==uh && frame->stride>=us;
    if(backup && !page_copy)page_copy=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);
    const pn_frame_t *shown=frame;pn_frame_lease_t focus_lease={0};pn_frame_t focus_frame;
    const pn_focus_item_t *focus_item=focus_page()?pn_focus_current(&focus_nav):NULL;
    if(!pn_lab_profile_valid(profile) && focus_item && frame->width==uw && frame->height==uh && frame->stride>=us){
        if(pn_focus_compose(&draw_bank,&pool,frame,focus_item,&focus_lease,&focus_frame))shown=&focus_frame;
    }
    atomic_store(&keep_candidates,reader_active() && !locked && !settings_ui.impl && !shelf_mode &&
        (!atomic_load(&reading_presentation) || atomic_load(&turn_scope)!=0));
    pn_status_t status=async_port.panel?pn_device_async_present(&async_port,shown,profile):present_panel(NULL,shown,profile);
    if(focus_lease.bank && !pn_frame_release(&focus_lease))status=PN_INVALID;
    if(status==PN_OK)pn_feedback_idle_cover(&feedback_idle,content_area);
    if(status==PN_OK || !panel_known)(void)pn_feedback_discard(&press_feedback);
    if(status==PN_OK && backup && page_copy && frame->pixels!=page_copy)for(int y=0;y<uh;y++)memcpy(page_copy+(size_t)y*us,frame->pixels+(size_t)y*frame->stride,us);
    return status;
}
static unsigned presents_ok; ///< 成功回执计数，饱和于2；开机图之后的首帧证明界面可用 / Successful receipts saturating at two; the first frame after boot art proves a usable UI
static pn_status_t present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    reading_stats_pause();
    pn_profile_span_t span;pn_profile_begin(&span,&pool,"display.receipt");
    pn_status_t status=present_impl(ctx,frame,profile);pn_profile_end(&span,status);reading_stats_display_failed=status!=PN_OK;if(status==PN_OK && presents_ok<2u)presents_ok++;
    if(profile==PN_REFRESH_EXIT_GC16 && reader_exit_requested_us){uint64_t end=pn_profile_time();pn_profile_observe(&pool,"reader.exit.request",status,end>=reader_exit_requested_us?end-reader_exit_requested_us:0,NULL);reader_exit_requested_us=0;}
    return status;
}
static pn_status_t jump_preview_scan(void *ctx){
    const pn_frame_t *frame=ctx;
    if(!panel_known || atomic_load(&deep_clean_pending))return PN_IO;
    int uw=pn_ui_width(),by=pn_ui_landscape()?186:PN_JUI_PREVIEW_Y,bh=pn_ui_landscape()?228:PN_JUI_PREVIEW_HEIGHT;
    pn_feedback_box_t box={0,by,uw,bh};
    pn_frame_t band={frame->pixels+(size_t)box.y*frame->stride,box.width,box.height,frame->stride};
    pn_status_t status=pn_device_frame_patch(&band,box,hardware.framebuffer,684u*1216u/2u);
    if(status!=PN_OK)return status;
    settle_recoverable=false;
    read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);epd_poweron();
#ifdef ESP_PLATFORM
    lab_session=0;
    note_region(box.x,box.y,box.width,box.height);
#endif
    enum EpdDrawError result=epd_hl_update_area(&hardware.hl,MODE_GL16,25,(EpdRect){box.x,box.y,box.width,box.height});
    if(result&EPD_DRAW_EMPTY_LINE_QUEUE){read_pico_epd_set_pclk(PCLK_SAFE_MHZ);atomic_store(&overlap_disabled,true);}
    panel_known=result==EPD_DRAW_SUCCESS;
    rails_deadline_ms=now_ms()+RAILS_IDLE_MS;pn_device_power_busy(PN_POWER_RAILS,true);
#ifdef ESP_PLATFORM
    if(!panel_known)panel_deep_write=false;
    pn_device_ripple_finish(panel_known,false);
#endif
    if(panel_known)pn_device_refresh_settle(&maintenance,(pn_device_box_t){box.x,box.y,box.width,box.height});
    else rails_release();
    return panel_known?PN_OK:PN_IO;
}
static pn_status_t jump_preview_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)ctx;(void)profile;
    if(!frame || !frame->pixels || frame->width!=pn_ui_width() || frame->height!=pn_ui_height() || frame->stride<pn_ui_stride())return PN_INVALID;
    pn_status_t status=pn_device_async_native(&async_port,jump_preview_scan,(void *)frame);
#if PN_DEVICE_TEST_CONSOLE
    ESP_LOGI("pn-jump","draft t=%llu value=%u settled=%u area=0,%d,684,%d receipt=%d",
             (unsigned long long)now_ms(),jump_ui.dragging?jump_ui.preview:jump_ui.draft,jump_ui.draft,
             PN_JUI_PREVIEW_Y,PN_JUI_PREVIEW_HEIGHT,status);
#endif
    return status;
}
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
typedef struct {pn_list_stage_t stage;const pn_frame_t *frame;pn_follow_box_t area;const EpdWaveform *wave;const pn_follow_job_t *job;uint8_t *difference;bool *lines;uint8_t *columns;bool started,full;} list_scan_t; ///< 回执前只读借用，显示owner不分配或修改模型 / Read-only borrow until receipt; display owner never allocates or mutates models
/// 全帧源仅覆盖指定逻辑区域，保持框外及奇偶半字节。/ Patch only the requested region from a full frame, preserving exterior and odd-boundary nibbles.
static pn_status_t list_region(const pn_frame_t *f,pn_follow_box_t b,uint8_t *board){
    int uw=pn_ui_width(),uh=pn_ui_height();size_t us=pn_ui_stride();
    if(!f || !f->pixels || f->width!=uw || f->height!=uh || f->stride<us || f->stride>SIZE_MAX/(size_t)uh || !board || b.x<0 || b.y<0 || b.width<1 || b.height<1 || b.width>uw-b.x || b.height>uh-b.y)return PN_INVALID;
    pn_frame_t sub={f->pixels+(size_t)b.y*f->stride,uw,b.height,f->stride};
    if(b.x==0 && b.width==uw)return pn_device_frame_patch(&sub,(pn_feedback_box_t){b.x,b.y,b.width,b.height},board,684u*1216u/2u);
    pn_orientation_t orient=pn_ui_orientation();
    for(int y=b.y;y<b.y+b.height;y++)for(int x=b.x;x<b.x+b.width;x++){
        int px=orient==PN_ORIENT_PORTRAIT?y:(orient==PN_ORIENT_LANDSCAPE_R?x:1215-x);
        int py=orient==PN_ORIENT_PORTRAIT?683-x:(orient==PN_ORIENT_LANDSCAPE_R?y:683-y);
        unsigned shift=((unsigned)px&1u)*4u;uint8_t *p=board+(size_t)py*608u+(size_t)px/2u;
        *p=(uint8_t)((*p&~(15u<<shift))|((unsigned)pn_frame_get(f,x,y)<<shift));
    }
    return PN_OK;
}
/// 一次扫描结束归还时序并处理欠载，失败不能确认back。/ Restore scan timing and handle underruns after one scan; failures never confirm back.
static pn_status_t list_scan_result(enum EpdDrawError result){
    read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
    if(result&EPD_DRAW_EMPTY_LINE_QUEUE){read_pico_epd_set_pclk(PCLK_SAFE_MHZ);atomic_store(&overlap_disabled,true);}
    if(result!=EPD_DRAW_SUCCESS)panel_known=false;
    rails_deadline_ms=now_ms()+RAILS_IDLE_MS;pn_device_power_busy(PN_POWER_RAILS,true);if(result!=EPD_DRAW_SUCCESS)rails_release();
    return result==EPD_DRAW_SUCCESS?PN_OK:PN_IO;
}
/// 只有显示owner访问SDK缓冲；借用job被冻结，仅作只读差分，模型回执留产品owner。/ Only display owner touches SDK buffers; frozen jobs provide read-only differences, with model receipts left to product owner.
static pn_status_t list_scan_native(void *ctx){
    list_scan_t *p=ctx;if(!list_vcom_valid || !hardware.framebuffer || !hardware.hl.back_fb)return PN_UNSUPPORTED;
#if defined(ESP_PLATFORM)
    lab_session=0;pn_device_ripple_scope(0);
#endif
    if(p->stage==PN_LIST_PHASE){
        pn_status_t s=pn_device_follow_difference(p->job,p->difference,684u*1216u,p->lines,p->columns);if(s!=PN_OK)return s;
        p->started=true;settle_recoverable=false;atomic_store(&list_unknown,true);panel_known=false;read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FAST);epd_poweron();
#ifdef ESP_PLATFORM
        panel_deep_write=false;
        pn_device_ripple_note_follow(p->difference);
#endif
        pn_status_t scan=list_scan_result(epd_draw_base(epd_full_screen(),p->difference,epd_full_screen(),MODE_PACKING_1PPB_DIFFERENCE|MODE_DU,25,p->lines,p->columns,p->wave));
#ifdef ESP_PLATFORM
        if(scan!=PN_OK)pn_device_ripple_ghost_forget();
#endif
        return scan;
    }
    if(p->stage==PN_LIST_REFERENCE){
        pn_status_t s=list_region(p->frame,p->area,hardware.hl.back_fb);if(s!=PN_OK)return s;
        memcpy(hardware.framebuffer,hardware.hl.back_fb,684u*1216u/2u);atomic_store(&list_unknown,false);panel_known=true;
#ifdef ESP_PLATFORM
        panel_deep_write=false;
#endif
        return PN_OK;
    }
    if(!p->frame || !p->frame->pixels || p->frame->width!=pn_ui_width() || p->frame->height!=pn_ui_height())return PN_INVALID;
    settle_recoverable=false;
    bool unknown=atomic_load(&list_unknown) || !panel_known || atomic_load(&deep_clean_pending) || p->stage==PN_LIST_RECOVER;
    enum EpdDrawError result;
    if(p->stage==PN_LIST_NORMALIZE && !unknown){
        memcpy(hardware.framebuffer,hardware.hl.back_fb,684u*1216u/2u);pn_status_t s=list_region(p->frame,p->area,hardware.framebuffer);if(s!=PN_OK)return s;
#ifdef ESP_PLATFORM
        note_region(p->area.x,p->area.y,p->area.width,p->area.height);
#endif
        const void *wave=hardware.hl.waveform;hardware.hl.waveform=&E0470_FOLLOW_WAVEFORM;read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FAST);epd_poweron();p->started=true;
        result=epd_hl_update_area(&hardware.hl,MODE_DU,25,(EpdRect){p->area.x,p->area.y,p->area.width,p->area.height});hardware.hl.waveform=wave;
    }else{
        pn_status_t s=pn_device_frame_copy(p->frame,hardware.framebuffer,684u*1216u/2u);if(s!=PN_OK)return s;
        read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);epd_poweron();p->started=true;p->full=true;
#ifdef ESP_PLATFORM
        if(!unknown)pn_device_ripple_ghost_note(hardware.framebuffer,hardware.hl.back_fb);
#endif
        if(unknown){epd_clear();result=epd_hl_update_screen_from_white(&hardware.hl,MODE_GC16,25);}
        else result=epd_hl_update_screen_full(&hardware.hl,MODE_GL16,25);
    }
    pn_status_t s=list_scan_result(result);panel_known=s==PN_OK;atomic_store(&list_unknown,s!=PN_OK);
#ifdef ESP_PLATFORM
    if(s!=PN_OK)panel_deep_write=false;else if(unknown)panel_deep_write=true;
    pn_device_ripple_finish(s==PN_OK,unknown);
#endif
    if(s==PN_OK){if(unknown){pn_device_refresh_commit(&maintenance,false,true,true,(pn_device_refresh_plan_t){0});atomic_store(&full_clean_completed,true);atomic_store(&deep_clean_pending,false);}else if(p->stage==PN_LIST_SETTLE)pn_device_refresh_settle(&maintenance,(pn_device_box_t){0,0,pn_ui_width(),pn_ui_height()});}
    return s;
}
static pn_status_t list_phase_draw(void *ctx,const EpdWaveform *wave,const pn_follow_job_t *job,uint8_t *difference,bool *lines,uint8_t *columns,bool *started){
    (void)ctx;list_scan_t p={.stage=PN_LIST_PHASE,.wave=wave,.job=job,.difference=difference,.lines=lines,.columns=columns};pn_status_t s=pn_device_async_native(&async_port,list_scan_native,&p);*started=p.started;return s;
}
static pn_status_t list_present(void *ctx,pn_list_stage_t stage,const pn_frame_t *frame,pn_follow_box_t area,const pn_follow_job_t *job){
    (void)ctx;
    if(stage==PN_LIST_ABANDON){atomic_store(&list_unknown,true);return PN_OK;}
    if(!list_vcom_valid)return PN_UNSUPPORTED;
    if(stage==PN_LIST_PHASE){pn_device_follow_port_t port={.draw=list_phase_draw,.difference=hardware.hl.difference_fb,.capacity=684u*1216u,.lines=hardware.hl.dirty_lines,.columns=hardware.hl.dirty_columns,.qualified=true,.vcom_valid=list_vcom_valid};return pn_device_follow_scan(&port,job);}
    // 控制器已校验排空且二值帧与确认目标相同，端口不借别页的状态替代确认。
    // The controller verified draining and exact binary targets; the port never substitutes another page's state.
    if(stage==PN_LIST_NORMALIZE){
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
        feedback_restore();
#endif
    }
    list_scan_t p={.stage=stage,.frame=frame,.area=area};pn_status_t s=pn_device_async_native(&async_port,list_scan_native,&p);
    if(s==PN_OK && stage!=PN_LIST_REFERENCE)pn_feedback_idle_cover(&feedback_idle,p.full?(pn_feedback_box_t){0,0,pn_ui_width(),pn_ui_height()}:(pn_feedback_box_t){area.x,area.y,area.width,area.height});
    return s;
}
#endif
static bool reader_active(void){return reader.impl || epub.impl;}
static bool reader_bars_hidden(void){return epub.impl?pn_epub_app_bars_hidden(&epub):reader.impl?pn_reader_app_bars_hidden(&reader):false;}
static bool reader_style_get(pn_style_t *out){
    if(!out)return false;
    pn_status_t s=epub.impl?pn_epub_app_style_get(&epub,out):reader.impl?pn_reader_app_style_get(&reader,out):PN_EMPTY;
    return s==PN_OK;
}
static void reader_bar_rails(bool *vertical_layout,uint16_t *left_bar,uint16_t *right_bar){
    pn_style_t st={0};int l=0,r=0;bool v=false;
    if(reader_style_get(&st) && st.vertical){v=true;pn_reader_bar_rail_insets(&st,&l,&r);}
    if(vertical_layout)*vertical_layout=v;
    if(left_bar)*left_bar=(uint16_t)l;
    if(right_bar)*right_bar=(uint16_t)r;
}
/// 仅阅读翻页的扫描期间为待确认页准备下一页。/ Prepare the page after the pending one only during reading-turn scans.
static pn_status_t reader_overlap(void *ctx){(void)ctx;
    // 加载页扫描约0.45s CPU原本空等：在此推进开书任务；取消只停重叠，进度保留给事件循环接续。
    // The loading-page scan used to idle the CPU for about 0.45 s: advance the opening job here; cancellation only stops overlapping and keeps progress for the event loop.
    if(opening_overlap && foreground_open.impl && opening_overlap_result==PN_BUSY && !atomic_load(&overlap_disabled)){
        if(opening_sources_only){pn_status_t s=pn_epub_app_open_job_source_step(&foreground_open);if(s==PN_BUSY)return PN_OK;if(s!=PN_EMPTY && s!=PN_CANCELLED)opening_overlap_result=s;return PN_EMPTY;}
        pn_status_t step=pn_epub_app_open_job_step(&foreground_open,&epub);
        if(step==PN_BUSY)return PN_OK;
        if(step!=PN_CANCELLED)opening_overlap_result=step;
        return step==PN_OK?PN_OK:PN_EMPTY;}
    if(opening_overlap && opening_overlap_result==PN_OK && epub.impl && !atomic_load(&overlap_disabled)){
        // 待续读页先由前台完整查包，不在扫描中抢先重排并绕过续读入口。/ Let the foreground fully probe a restored page first; eager scan-time layout would bypass resume recovery.
        if(pn_epub_app_restore_pending(&epub))return PN_EMPTY;
        if(!loading_layout_ready){
            pn_profile_span_t timing;pn_profile_begin(&timing,&pool,"epub.open.first-layout");
            pn_status_t s=pn_epub_app_prepare_unshown(&epub);pn_profile_end(&timing,s);loading_layout_ready=s==PN_OK;
            return s==PN_OK?PN_OK:PN_EMPTY;
        }
        if(pn_epub_app_unshown_paint_pending(&epub))return pn_epub_app_paint_unshown(&epub,8,2u*1024u*1024u)==PN_OK?PN_OK:PN_EMPTY;
        return PN_EMPTY;
    }
    if(atomic_load(&overlap_disabled) || !atomic_load(&reading_presentation) || !reader_active())return PN_EMPTY;
    return epub.impl?pn_epub_app_overlap(&epub):pn_reader_app_overlap(&reader);}
/// 完整准备的首屏开始呈现才识别新翻页，提交成功前不执行。 / Recognize new turns only when a fully prepared first page starts presentation, never executing before its commit.
static pn_status_t first_reader_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    if(opening && !atomic_load(&async_port.first_reader)){bool vlayout=false;uint16_t lbar=0,rbar=0;reader_bar_rails(&vlayout,&lbar,&rbar);pn_device_async_reader_mode(&async_port,vertical_turn,reader_bars_hidden());pn_device_async_bar_rails(&async_port,vlayout,lbar,rbar);pn_status_t s=pn_device_async_first_begin(&async_port,input_flags);if(s!=PN_OK)return s;}
    return present(ctx,frame,profile);
}
/// 当前打开书籍是否启用静态阅读背景（内置或外部背景图，不含已退回“无”的旧编号）。
/// Whether the active book uses a static reading background (built-in or external paper artwork, excluding retired IDs resolved to None).
static bool active_has_reading_background(void){
    pn_style_t style={0};
    pn_status_t s=epub.impl?pn_epub_app_style_get(&epub,&style):reader.impl?pn_reader_app_style_get(&reader,&style):PN_EMPTY;
    return s==PN_OK && (pn_reading_background_resolve(style.background)!=PN_READING_BACKGROUND_NONE || style.background==PN_READING_BACKGROUND_EXTERNAL);
}
static bool toolbar_bookmarked; ///< 当前工具栏会话是否刚添加书签 / Whether the current toolbar session just added a bookmark
static void toolbar_show_notice(const char *);
#ifdef CONFIG_PN_PROFILE
static uint64_t turn_input_us,turn_ack_us; ///< 阅读线程跨批次计时 / Reader-thread timing across batches
static pn_status_t timed_turn_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    pn_status_t s=pn_turn_present(ctx,frame,profile);
    if(s==PN_OK)turn_ack_us=pn_profile_time();
    return s;
}
#else
#define timed_turn_present pn_turn_present
#endif
static pn_status_t active_step(pn_reader_action_t action,uint64_t now){
#ifdef CONFIG_PN_PROFILE
    if(!reader_turn_pending){turn_input_us=pn_profile_time();turn_ack_us=0;}
#endif
    static uint64_t waiting_reported; ///< BUSY诊断节流，不改变调度期限 / Throttle BUSY diagnostics without changing scheduling deadlines
    reading_stats_pause();
    uint64_t started=reader_turn_pending?reader_turn_started:now_ms();(void)started;
    if(!reader_turn_pending){reader_turn_steps=0;reader_turn_phase="prepare";}
    pn_reader_app_refresh_period(&reader,pn_settings_refresh_pages(input_flags));
    pn_epub_app_refresh_period(&epub,pn_settings_refresh_pages(input_flags));
    if(atomic_exchange(&full_clean_completed,false)){pn_reader_app_refresh_reset(&reader);pn_epub_app_refresh_reset(&epub);}
    pn_frame_t before;pn_turn_t effect={.pool=&pool,.style=(pn_turn_style_t)((input_flags&PN_INPUT_TURN_MASK)>>6),.reverse=action==PN_APP_PREVIOUS,.present=action==PN_APP_OPEN?first_reader_present:present};
    if(pn_settings_scan_enabled()==1)effect.style=PN_TURN_RIPPLE;
    // 漫画保留原始 GL16/GC16 请求，禁用正文极速 DU 和水波纹。/ Preserve GL16/GC16 in comics without prose DU or ripple effects.
    if(effect.style!=PN_TURN_NONE){
        pn_style_t current_style;
        if(pn_epub_app_style_get(&epub,&current_style)==PN_OK && (current_style.comic&PN_COMIC_ON))effect.style=PN_TURN_NONE;
    }
#if defined(ESP_PLATFORM)
    // 片内LUT不足时水波纹自动退成直接显示。/ Ripple falls back to direct presentation when internal LUT memory is unavailable.
    if(effect.style==PN_TURN_RIPPLE && (!ripple_memory.rows[0] || !ripple_memory.rows[1]))ripple_memory_ensure();
#endif
    if((action==PN_APP_NEXT || action==PN_APP_PREVIOUS) && panel_known && page_copy && pn_frame_bind(&before,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()))effect.before=&before;
    else effect.style=PN_TURN_NONE;
    pn_style_t paper={0};
    pn_status_t style_status=epub.impl?pn_epub_app_style_get(&epub,&paper):reader.impl?pn_reader_app_style_get(&reader,&paper):PN_EMPTY;
    bool prose=(action==PN_APP_NEXT || action==PN_APP_PREVIOUS) && style_status==PN_OK &&
        !(paper.comic&PN_COMIC_ON) && paper.background==PN_READING_BACKGROUND_NONE && !pn_style_has_bg_margins(&paper);
    atomic_store(&turn_scope,prose?1024u*reading_generation+4u+4u*(pn_ui_orientation()+4u*(effect.style+8u*(unsigned)effect.reverse)):0u);
    atomic_store(&reading_background,active_has_reading_background());
    atomic_store(&reading_presentation,true);
    // 短批次摊薄让出开销；单次库调用仍可能超过软预算。/ Short batches amortize yield overhead; an individual library call can exceed the soft budget.
    pn_profile_span_t batch_timing={0};if(epub.impl && action==PN_APP_NEXT)pn_profile_begin(&batch_timing,&pool,"epub.next.batch");
    pn_status_t status;uint64_t batch_started=now_ms();unsigned batch_steps=0;
    do{reader_turn_steps++;status=epub.impl?pn_epub_app_step_yield(&epub,action,now,timed_turn_present,&effect):pn_reader_app_step(&reader,action,now,timed_turn_present,&effect);}
    while(epub.impl && action==PN_APP_NEXT && status==PN_BUSY && ++batch_steps<32u && now_ms()-batch_started<8u);
    pn_profile_end(&batch_timing,status);
    atomic_store(&turn_scope,0);
    atomic_store(&reading_presentation,false);
    atomic_store(&reading_background,false);
    reader_turn_pending=epub.impl && action==PN_APP_NEXT && status==PN_BUSY;
    if(reader_turn_pending){
        reader_turn_started=started;uint64_t tick=now_ms();
        // 未完成翻页也留下证据；否则连续BUSY没有原有的action完成日志。/ Record unfinished turns too: repeated BUSY otherwise has no action-completion log.
        if(!waiting_reported || (tick>=waiting_reported && tick-waiting_reported>=5000u)){
            ESP_LOGI(TAG,"Reader NEXT waiting status=%d elapsed=%llu ms used=%zu limit=%zu steps=%llu phase=%s",(int)status,(unsigned long long)(tick-started),pool.used,pool.limit,(unsigned long long)reader_turn_steps,reader_turn_phase);
            waiting_reported=tick?tick:1;
        }
        return status;
    }
    waiting_reported=0;
    const char *notice=pn_epub_app_turn_notice(&epub,action,status);
    if(notice && page_copy && !toolbar_open){
        pn_auto_turn_stop(&auto_turn);
        toolbar_bookmarked=false;
        toolbar_show_notice(notice);
    }
    if((action==PN_APP_NEXT || action==PN_APP_PREVIOUS) && (epub.impl?pn_epub_app_last_confirmed(&epub):pn_reader_app_last_confirmed(&reader)))reading_stats_turn();
#ifdef CONFIG_PN_PROFILE
    if(action==PN_APP_NEXT || action==PN_APP_PREVIOUS){
        uint64_t end=pn_profile_time();
        ESP_LOGI(TAG,"turn action=%u input_us=%llu ack_us=%llu end_us=%llu to_ack_us=%llu post_us=%llu",
                 (unsigned)action,turn_input_us,turn_ack_us,end,turn_ack_us?turn_ack_us-turn_input_us:0,turn_ack_us?end-turn_ack_us:0);
    }
#endif
    ESP_LOGI(TAG,"Reader action=%u status=%d elapsed=%llu ms",(unsigned)action,(int)status,(unsigned long long)(now_ms()-started));
#if PN_DEVICE_TEST_CONSOLE
    // 记录已提交的文档位置，供跨章节连续性核验。/ Log committed document positions for chapter continuity checks.
    if(epub.impl){
        pn_epub_progress_t at;
        if(pn_epub_app_progress(&epub,&at)==PN_OK)
            ESP_LOGI(TAG,"EPUB position path=%s element=%llu run=%u offset=%llu used=%zu peak=%zu",
                at.location.path,(unsigned long long)at.location.position.element,(unsigned)at.location.position.run,
                (unsigned long long)at.location.position.offset,pool.used,pool.peak);
    }
    // 诊断：下一页预渲染位图是否命中/被拒，定位翻页光栅耗时。/ Diagnostic: whether the next-page bitmap hit or was denied, locating turn raster cost.
    {pn_page_bitmap_stats_t b=epub.impl?pn_epub_app_prerender_stats(&epub):pn_reader_app_prerender_stats(&reader);
     ESP_LOGI(TAG,"Prerender bytes=%zu hits=%zu steps=%zu completed=%zu denied=%zu cache_limit=%zu",b.bytes,b.hits,b.steps,b.completed,b.denied,pool.cache_limit);}
#endif
    // 翻页诊断区分实际EOF与失败，不把百分比或未确认候选页当作文件结束。/ Turn diagnostics distinguish EOF from failure without treating a percentage or unconfirmed candidate as EOF.
    if(reader.impl && (action==PN_APP_NEXT || action==PN_APP_PREVIOUS)){
        pn_txt_progress_t at;unsigned basis=0;
        if(pn_reader_app_progress(&reader,&at)==PN_OK && pn_reader_app_percent(&reader,&basis)==PN_OK)
            ESP_LOGI(TAG,"TXT turn action=%u status=%d offset=%llu/%llu progress=%u",(unsigned)action,(int)status,(unsigned long long)at.source_offset,(unsigned long long)at.source_size,basis);
    }
    return status;
}
static pn_status_t active_close(uint64_t now){reader_recent_observe();pn_status_t status=epub.impl?pn_epub_app_close(&epub,now):pn_reader_app_close(&reader,now);if(status==PN_OK){reader_notice=NULL;progress_save_failed=false;}return status;}
static void message(const char *title,const char *detail){
    reading_menu=false;settings_parent=0;
    pn_toc_ui_close(&toc);
    pn_bookmark_ui_cancel(&bookmarks);
    pn_dict_ui_close(&dict_ui);
    pn_footnote_ui_close(&footnote_ui);
    lp_menu.active=false;
    pn_style_ui_close(&styles);pn_font_ui_close(&fonts);pn_wallpaper_ui_close(&wallpaper_ui);pn_font_manage_close(&font_manage);pn_settings_ui_close(&settings_ui);
    status_page=true;shelf_mode=false;index_mode=false;search_mode=false;hub_mode=false;actions_mode=false;stats_mode=false;pn_excerpts_ui_close(&excerpts_ui);
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,28);
    // 状态页：按逻辑画布自适应横竖屏排布，底部圆角“重试”按钮始终位于屏内。
    // Status page: adapt layout to portrait/landscape logical dimensions so the rounded Retry button stays on screen.
    int uw=pn_ui_width(),uh=pn_ui_height(),cw=uw-64;
    bool land=pn_ui_landscape();
    int title_y=land?150:250,detail_y=land?244:380,detail_step=land?42:56;
    int btn_h=land?76:96,btn_y=uh-(land?108:126);
    if(status==PN_OK){pn_frame_clear(&frame,15);status=pn_w_text(&font,&frame,PN_BRAND_NAME,32,44,cw,PN_ALIGN_LEFT);}
    if(status==PN_OK)status=pn_font_size(&font,land?38:44);
    if(status==PN_OK)status=pn_w_text_lines(&font,&frame,title,32,title_y,cw,2,land?48:56,NULL);
    if(status==PN_OK)status=pn_font_size(&font,land?26:32);
    for(int line=0,at=0;status==PN_OK && detail[at] && line<8;line++){
        char part[128];int n=0;while(detail[at] && detail[at]!='\n' && n<(int)sizeof part-1)part[n++]=detail[at++];
        part[n]=0;if(detail[at]=='\n')at++;
        int ly=detail_y+line*detail_step;
        if(ly>=btn_y-16)break;
        status=pn_w_text(&font,&frame,part,32,ly,cw,PN_ALIGN_LEFT);
    }
    if(status==PN_OK && !locked){status=pn_font_size(&font,land?30:34);if(status==PN_OK)status=pn_w_button(&font,&frame,"重试",land?(uw-360)/2:32,btn_y,land?360:cw,btn_h,PN_W_SELECTED);}
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GC16);
    management_font_end(&font);pn_free(pixels);if(status!=PN_OK)ESP_LOGE(TAG,"Message unavailable: %d",(int)status);
}
static bool mount_data(void){
    esp_vfs_littlefs_conf_t config={.base_path="/data",.partition_label="data",.format_if_mount_failed=false,.read_only=false,.dont_mount=false,.grow_on_mount=false};
    esp_err_t error=esp_vfs_littlefs_register(&config);
    if(error!=ESP_OK){ESP_LOGE(TAG,"Internal data mount failed: %s; preserving partition",esp_err_to_name(error));return false;}
    size_t total=0,used=0;error=esp_littlefs_info("data",&total,&used);if(error!=ESP_OK){(void)esp_vfs_littlefs_unregister("data");return false;}
    if(!data_media.available && pn_media_attach(&data_media,1)!=PN_OK)return false;
    // 确保内部进度与游戏存档目录在首次开书前也已存在。/ Ensure the internal progress and game-save directory exists even before opening any book.
    if(mkdir("/data/progress",0700)!=0 && errno!=EEXIST)ESP_LOGW(TAG,"Internal progress dir init failed: errno=%d",errno);
    ESP_LOGI(TAG,"Internal data mounted: %u/%u bytes",(unsigned)used,(unsigned)total);return true;
}
/// 非破坏挂载内部壁纸分区；失败只回退默认锁屏，不格式化。/ Non-destructively mount the internal wallpaper partition; failures only fall back to the default lock screen, never formatting.
static bool mount_wallpaper(void){
    if(wallpaper_ready)return true;
    esp_vfs_littlefs_conf_t config={.base_path="/wallpaper",.partition_label="wallpaper",.format_if_mount_failed=false,.read_only=false,.dont_mount=false,.grow_on_mount=false};
    esp_err_t error=esp_vfs_littlefs_register(&config);
    if(error!=ESP_OK){ESP_LOGW(TAG,"Wallpaper partition unavailable: %s; using default lock screen",esp_err_to_name(error));return false;}
    if(!wallpaper_media.available && pn_media_attach(&wallpaper_media,1)!=PN_OK){(void)esp_vfs_littlefs_unregister("wallpaper");return false;}
    wallpaper_ready=true;return true;
}
/// 锁屏页：读内部有效壁纸记录，任何失败用系统默认图，再失败退回文字页。/ Lock page: load the valid internal wallpaper record, use the system default on any failure, and fall back to the text page last.
/// 保留最后已呈现的本地书籍快照，退出阅读后仍可锁屏；不保存虚构统计。/ Retain the last presented local book snapshot for locking after leaving reading, without invented statistics.
static pn_bookmark_lock_t bookmark_lock={.battery=-1};
static pn_catalog_item_t bookmark_lock_item PN_EXT_BSS;
static uint64_t bookmark_lock_epoch; ///< 快照所属介质代次，不跨换卡复用封面 / Snapshot media generation; never reuse a cover across card changes
static void bookmark_lock_capture(void){
    pn_bookmark_lock_t next={.battery=-1};unsigned basis=0;size_t section=0,count=0;
    pn_status_t status=epub.impl?pn_epub_app_recent_percent(&epub,&basis,&section,&count):pn_reader_app_recent_percent(&reader,&basis);
    if(status!=PN_OK)return;
    if(epub.impl && pn_epub_app_book_display(&epub,&next.book)!=PN_OK)return;
    if(!*next.book.title){const char *name=strrchr(selected_path,'/');name=name?name+1:selected_path;
        if(strlen(name)<sizeof next.book.title){strcpy(next.book.title,name);char *dot=strrchr(next.book.title,'.');if(dot)*dot=0;}else strcpy(next.book.title,"当前书籍");}
    next.basis=basis;next.section=section;next.count=count;next.progress_known=true;bookmark_lock=next;
    memset(&bookmark_lock_item,0,sizeof bookmark_lock_item);bookmark_lock_item.format=selected_format;bookmark_lock_epoch=sd_media.epoch;
    bookmark_lock_item.identified=(epub.impl?pn_epub_app_identity(&epub,&bookmark_lock_item.expected):pn_reader_app_identity(&reader,&bookmark_lock_item.expected))==PN_OK;
    snprintf(bookmark_lock_item.path,sizeof bookmark_lock_item.path,"%s",selected_path);
}
/// 日期与电量由控制层准备，绘制层不访问PMU。/ Prepare date and battery in the controller, keeping PMU access out of drawing.
static void bookmark_lock_environment(pn_bookmark_lock_t *snapshot);
static enum {LOCK_RETURN_DEFAULT,LOCK_RETURN_SETTINGS,LOCK_RETURN_TRANSFER} lock_return;
static void sync_settings_prefs(void);
static void show_lock(const char *hint){
    lock_return=settings_ui.impl && pn_settings_ui_screen(&settings_ui)==0?LOCK_RETURN_SETTINGS:
        hub_mode && !files_mode?LOCK_RETURN_TRANSFER:LOCK_RETURN_DEFAULT;
    if(lock_return==LOCK_RETURN_SETTINGS)sync_settings_prefs();
    reading_menu=false;pn_toc_ui_close(&toc);pn_bookmark_ui_cancel(&bookmarks);pn_dict_ui_close(&dict_ui);pn_footnote_ui_close(&footnote_ui);lp_menu.active=false;pn_style_ui_close(&styles);pn_font_ui_close(&fonts);pn_wallpaper_ui_close(&wallpaper_ui);pn_font_manage_close(&font_manage);pn_settings_ui_close(&settings_ui);
    status_page=true;shelf_mode=false;index_mode=false;search_mode=false;hub_mode=false;actions_mode=false;stats_mode=false;pn_excerpts_ui_close(&excerpts_ui);
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,PN_WALLPAPER_BYTES);pn_frame_t frame;pn_font_t font={0};
    pn_lock_selection_t selection={.mode=PN_LOCK_DEFAULT,.hint=false},mask_sel={.mode=PN_LOCK_DEFAULT,.hint=false};
    pn_wallpaper_rotation_t rotation={0};uint64_t next_wallpaper=0,next_mask=0;uint32_t seed=0;
    pn_status_t status=pn_frame_bind(&frame,pixels,PN_WALLPAPER_BYTES,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK && mount_wallpaper()){pn_wallpaper_store_t store;pn_media_lease_t lease;
        if(pn_wallpaper_store_init(&store,&wallpaper_media,"/wallpaper/lock.a","/wallpaper/lock.b")==PN_OK && pn_media_acquire(&wallpaper_media,PN_MEDIA_READ,&lease)==PN_OK){
            pn_status_t loaded=pn_wallpaper_load(&store,&lease,&selection,&frame);
            pn_status_t mask_loaded=pn_wallpaper_mask_load(&store,&lease,pn_ui_landscape(),&mask_sel);
            (void)pn_wallpaper_rotation_load(&store,&lease,&rotation);
            (void)pn_media_release(&wallpaper_media,&lease);
            // 方向切换导致 /wallpaper 中缓存的锁屏几何不匹配（PN_STALE_JOB）时，按新方向重生成或回退安全默认锁屏。
            // On orientation geometry mismatch (PN_STALE_JOB), regenerate from source at current (W,H) or safely fall back to default.
            if(loaded==PN_STALE_JOB && selection.mode==PN_LOCK_CUSTOM && *selection.source && sd_media.available){
                pn_media_lease_t sl={0};
                if(pn_media_acquire(&sd_media,PN_MEDIA_READ,&sl)==PN_OK){
                    pn_status_t regen=pn_wallpaper_prepare(&pool,&sd_media,&sl,selection.source,selection.transform,4u*1024u*1024u,&frame);
                    (void)pn_media_release(&sd_media,&sl);
                    if(regen==PN_OK){
                        loaded=PN_OK;
                        pn_media_lease_t wl={0};
                        // 轮播时方向不匹配只在内存重建备用图。/ Keep fallback geometry regeneration in RAM during shuffle.
                        if(!rotation.flags && pn_media_acquire(&wallpaper_media,PN_MEDIA_WRITE,&wl)==PN_OK){(void)pn_wallpaper_save(&store,&wl,&selection,&frame);(void)pn_media_release(&wallpaper_media,&wl);}
                    }
                }
            }
            if(loaded!=PN_OK){if(loaded!=PN_EMPTY)ESP_LOGW(TAG,"Wallpaper record unusable: %d; default lock screen",(int)loaded);selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};}
            if(mask_loaded!=PN_OK)mask_sel=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT};
            if(selection.mode==PN_LOCK_MASK)selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT};}}
    if(rotation.flags)esp_fill_random(&seed,sizeof seed);
    pn_status_t rotated=PN_EMPTY,fixed=PN_EMPTY;
    if(status==PN_OK && (rotation.flags&PN_WALLPAPER_ROTATE_MASK) && lock_from_body && page_copy)
        rotated=pn_wallpaper_rotation_prepare(&pool,&sd_media,PN_SD_MOUNT "/" PN_SD_MASKS,seed,rotation,last_rotated_mask,page_copy,&frame,&next_mask);
    if(rotated==PN_OK){
        selection=(pn_lock_selection_t){.mode=PN_LOCK_MASK};
    }else if(status==PN_OK && mask_sel.mode==PN_LOCK_MASK && lock_from_body && page_copy && (pn_sd_resource_path(mask_sel.source,PN_SD_MASKS) || pn_sd_resource_path(mask_sel.source,PN_SD_WALLPAPERS) || pn_scan_dirs_path_allowed(PN_SCAN_CAT_MASKS,mask_sel.source) || pn_scan_dirs_path_allowed(PN_SCAN_CAT_WALLPAPERS,mask_sel.source))){
        // 仅在阅读中锁屏叠加遮罩；失败或非阅读页时自动保留用户锁屏壁纸，不覆盖为默认图。
        // Apply the mask only while locking from reading; on failure or outside reading, preserve the user's lock wallpaper instead of reverting to default.
        fixed=pn_wallpaper_mask_open_for_lock(&lock_mask,&pool,&sd_media,&mask_sel,&wallpaper_media,"/wallpaper");
        if(fixed==PN_OK){memcpy(frame.pixels,page_copy,PN_WALLPAPER_BYTES);fixed=pn_wallpaper_mask_paint(&lock_mask,&frame);}
        pn_wallpaper_mask_close(&lock_mask);
        if(fixed==PN_OK)selection=mask_sel;
    }
#if PN_DEVICE_TEST_CONSOLE && defined(ESP_PLATFORM)
    if(lock_from_body && (mask_sel.mode==PN_LOCK_MASK || (rotation.flags&PN_WALLPAPER_ROTATE_MASK)) && selection.mode!=PN_LOCK_MASK){
        ESP_LOGW(TAG,"Reading mask fallback page_copy=%u fixed=%d rotation=%d pool_free=%u psram_largest=%u",
                 page_copy!=NULL,(int)fixed,(int)rotated,(unsigned)(pool.limit-pool.used),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    }
#endif
    if(status==PN_OK && !(lock_from_body && (mask_sel.mode==PN_LOCK_MASK || (rotation.flags&PN_WALLPAPER_ROTATE_MASK))) && selection.mode!=PN_LOCK_MASK && (rotation.flags&PN_WALLPAPER_ROTATE_WALL) &&
        pn_wallpaper_rotation_prepare(&pool,&sd_media,PN_SD_MOUNT "/" PN_SD_WALLPAPERS,seed,rotation,last_rotated_wallpaper,NULL,&frame,&next_wallpaper)==PN_OK){
        selection=(pn_lock_selection_t){.mode=PN_LOCK_CUSTOM};
    }
    if(selection.mode==PN_LOCK_SIMPLE || selection.mode==PN_LOCK_BOOK || (selection.mode==PN_LOCK_MASK && !(lock_from_body && page_copy)))selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};
    if(status==PN_OK)status=management_font_begin(&font,32);
    if(status==PN_OK && selection.mode==PN_LOCK_BOOKMARK){
        pn_bookmark_lock_t snapshot=bookmark_lock;bookmark_lock_environment(&snapshot);
        if(*home_prefs.header)snprintf(snapshot.quote,sizeof snapshot.quote,"%s",home_prefs.header);
        uint8_t *cover_px=pn_alloc_tagged(&pool,PN_MEM_UI,PN_COVER_BYTES);pn_frame_t cover;pn_book_display_t display;bool ready=false;
        if(cover_px && bookmark_lock_epoch==sd_media.epoch && *bookmark_lock_item.path && pn_frame_bind(&cover,cover_px,PN_COVER_BYTES,PN_COVER_WIDTH,PN_COVER_HEIGHT))
            ready=pn_cover_cached_one(&pool,&sd_media,cover_cache,&bookmark_lock_item,&cover,&display)==PN_OK;
        if(ready){if(*display.title)snapshot.book=display;}
        status=pn_bookmark_lock_render(&snapshot,ready?&cover:NULL,&font,selection.hint?hint:"",&frame);pn_free(cover_px);
    }else if(status==PN_OK)status=pn_lock_render(&selection,&font,hint,&frame);
    // 锁屏画面生效前先触发整屏深度清屏，避免阅读正文或界面残影。/ Trigger a full deep clean before presenting the lock screen to eliminate reading/UI ghosting.
    if(status==PN_OK){atomic_store(&deep_clean_pending,true);status=present(NULL,&frame,PN_REFRESH_GC16);}
    if(status==PN_OK){
        if(next_wallpaper)last_rotated_wallpaper=next_wallpaper;
        if(next_mask)last_rotated_mask=next_mask;
    }
    management_font_end(&font);pn_free(pixels);
    if(status!=PN_OK){ESP_LOGE(TAG,"Lock screen unavailable: %d",(int)status);message("已锁屏",hint);}
}
static bool stop_reader_impl(bool retain){
    reading_generation++;
    reader_turn_pending=false;
    reading_stats_pause();reading_stats_flush();
    if(reader_active())bookmark_lock_capture();
    if(opening_abort()!=PN_OK)return false;
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
    if(pn_font_manage_motion_abort(&font_manage)!=PN_OK)return false;
    if(pn_toc_ui_motion_abort(&toc)!=PN_OK)return false;
#endif
    // 所有前台交接不为旧册新做可丢缓存；必要保存仍由release_retained强制完成。/ No foreground handoff builds disposable caches for the old book; release_retained still forces mandatory saving.
    if(pn_hot_session_drop_for_switch(&hot_session)!=PN_OK)return false;
    if(!reader_active()){toolbar_open=false;pn_toc_ui_close(&toc);pn_bookmark_ui_cancel(&bookmarks);pn_dict_ui_close(&dict_ui);pn_footnote_ui_close(&footnote_ui);lp_menu.active=false;pn_style_ui_close(&styles);pn_jump_ui_close(&jump_ui);pn_font_ui_close(&fonts);return true;}
#if PN_DEVICE_TEST_CONSOLE
    if(fresh_active)retain=false;
#endif
    reader_recent_observe();
    pn_book_id_t id;bool identified=(epub.impl?pn_epub_app_identity(&epub,&id):pn_reader_app_identity(&reader,&id))==PN_OK;
    pn_recent_item_t preview;bool has_preview=retain && recent_loaded && recent_snapshot && recent_epoch==sd_media.epoch && (epub.impl?pn_epub_app_recent_item(&epub,&preview):pn_reader_app_recent_item(&reader,&preview))==PN_OK;
    pn_status_t status=PN_EMPTY;
    (void)pn_frame_drain(&draw_bank);
    if(retain && !pn_epub_app_provisional(&epub) && !toolbar_open && !footnote_ui.active && !lp_menu.active && !toc.active && !fonts.active && !styles.active && !jump_ui.active && bookmarks.mode==PN_BUI_CLOSED && dict_ui.mode==PN_DUI_CLOSED)
    {
        if(epub.impl)(void)pn_epub_app_trim_bitmap(&epub);else (void)pn_reader_app_trim_bitmap(&reader);
        status=pn_hot_session_park(&hot_session,&pool,&sd_media,selected_path,1,now_ms(),&reader,&epub);
    }
    if(status==PN_EMPTY || status==PN_BUSY){reader_checkpoint_current();status=active_close(now_ms());}
    if(status!=PN_OK && reader_active()){ESP_LOGE(TAG,"Save barrier failed: %d; session retained",(int)status);message("保存失败","仍保留当前位置\n修复内部存储后重试");return false;}
    if(status!=PN_OK)recent_loaded=false; // 保存未确认则沿原读取路径。/ Reload when saving was not confirmed.
    // 只提前更新展示，不能将RAM合并当作日志已提交。/ Update display only; a RAM merge never means the journal committed.
    if(status==PN_OK && has_preview && pn_recent_preview(recent_snapshot,&preview,NULL)==PN_OK){recent_epoch=sd_media.epoch;recent_loaded=true;}
#if PN_DEVICE_TEST_CONSOLE
    if(fresh_active){identified=false;fresh_active=false;}
#endif
    if(status==PN_OK && identified){memset(&last_read_book,0,sizeof last_read_book);last_read_book.format=selected_format;last_read_book.expected=id;last_read_book.identified=true;
        snprintf(last_read_book.path,sizeof last_read_book.path,"%s",selected_path);const char *name=strrchr(selected_path,'/');name=name?name+1:selected_path;
        size_t length=strlen(name);if(length<sizeof last_read_book.name)memcpy(last_read_book.name,name,length+1); // 超长名保留完整路径/身份，不切断UTF8。/ Keep full path/identity for overlong names without splitting UTF-8.
        struct stat info;if(stat(selected_path,&info)==0 && info.st_size>=0)last_read_book.size=(uint64_t)info.st_size;last_read_known=true;}
    reader_suspended=false;toolbar_open=false;pn_toc_ui_close(&toc);
    pn_bookmark_ui_cancel(&bookmarks);pn_dict_ui_close(&dict_ui);pn_footnote_ui_close(&footnote_ui);lp_menu.active=false;pn_style_ui_close(&styles);pn_jump_ui_close(&jump_ui);pn_font_ui_close(&fonts);return true;
}
static bool reader_overlay(void){
    return toolbar_open || footnote_ui.active || lp_menu.active || toc.active || fonts.active || styles.active ||
           jump_ui.active || bookmarks.mode!=PN_BUI_CLOSED || dict_ui.mode!=PN_DUI_CLOSED;
}
static pn_scene_t scene_borrows(void){
    return (pn_scene_t){.reader=reader_active(),.opening=opening || foreground_open.impl,
        .hot=hot_session.media || hot_session.txt.impl || hot_session.epub.impl || hot_session.opening.impl,
        .settings=settings_ui.impl!=NULL,.overlay=reader_overlay() || font_manage.impl || wallpaper_ui.impl,
        .face=management_font.impl!=NULL,.scope=management_scope.active,
        .borrowed=face_borrows || !pn_w_font_scope_top(&management_scope),
        .cover=shelf_covers && !covers_inactive,.preview=opening_view.preview!=NULL};
}
static bool system_font_release(void){
    if(reader_active() || face_borrows || font_manage.impl || wallpaper_ui.impl || reader_overlay())return false;
    identity_job_stop();pn_cover_work_abort(&cover_work);
    if(opening_abort()!=PN_OK || pn_hot_session_drop_for_switch(&hot_session)!=PN_OK)return false;
    if(!pn_w_font_scope_top(&management_scope))return false;
    pn_settings_ui_close(&settings_ui);
    management_fonts_close();
    pn_scene_t b=scene_borrows();
    if(!pn_scene_font_idle(&b))return false;
    system_font_failure.epoch=0;system_font_failure.stable=false;
    return pn_font_system_close()==PN_OK;
}
static bool stop_reader(void){return stop_reader_impl(false);}
static bool leave_reader(void){reader_exit_requested_us=pn_profile_time();bool saved=stop_reader_impl(true);if(!saved)reader_exit_requested_us=0;return saved;}
/// 索引只写专用可重建缓存，保留只读字体和热会话，忙时留待下一轮。/ Index writes only its rebuildable cache, retaining read-only fonts/warm sessions and retrying busy work later.
static pn_status_t catalog_build_idle(void){return pn_catalog_index_build(&catalog_index);}
/* 状态带时间：开机或手动联网对时后读取已确认的PMU UTC，之后按开机计时推算；书签锁屏复用已确认日期。时区固定为UTC+8。
 * Status-band clock: read confirmed PMU UTC at boot or after explicit network synchronization, then advance by uptime; the bookmark lock shares the confirmed date. The time zone is fixed at UTC+8. */
#define CLOCK_UTC_OFFSET (8*3600)
static bool clock_known;static uint32_t clock_base_sec;static uint64_t clock_base_ms;
static pn_reading_stats_t reading_stats PN_EXT_BSS; ///< 仅产品owner访问，内部小日志不读TF正文 / Product-owner only; small internal journals never read TF body data
static uint64_t reading_stats_retry;
static bool reading_stats_clock(uint64_t now,uint64_t *utc){
    if(!clock_known || now<clock_base_ms)return false;
    *utc=(uint64_t)clock_base_sec*1000u+now-clock_base_ms;return *utc<=UINT64_C(4294967295999);
}
static pn_status_t index_space(void *ctx,uint64_t *available);
/// 统计恢复按文件检查余量，给原有进度留出写空间。/ Check every restore write to reserve room for existing progress.
static pn_status_t reading_stats_admit(bool publishing){
    if(!publishing){
        // 旧开发版大批量恢复同一目录，给 IDLE1 留出运行时间。/ Let IDLE1 run during long legacy directory scans.
#ifdef ESP_PLATFORM
        vTaskDelay(1);
#endif
        return PN_OK;
    }
    uint64_t available=0;
    pn_status_t s=index_space(NULL,&available);
    if(s!=PN_OK)return s;
    return available<20u*4096u?PN_LIMIT:PN_OK;
}
static pn_status_t reading_stats_bind(void){
    pn_status_t s=pn_reading_stats_init(&reading_stats,&data_media,"/data/progress");
    if(s==PN_OK)reading_stats.restore_admit=reading_stats_admit;
    return s;
}
static void reading_stats_pause(void){uint64_t now=now_ms(),utc=0;bool dated=reading_stats_clock(now,&utc);pn_reading_stats_gate(&reading_stats,now,false,dated,utc);}
static void reading_stats_poll(bool body){
    body=body && !reading_stats_display_failed;
    if(!reading_stats.media && data_ready)(void)reading_stats_bind();
    uint64_t now=now_ms(),utc=0;bool matched=false;
    if(body && reading_stats.media){pn_book_id_t id;unsigned basis=0;size_t section=0,count=0;
        if((epub.impl?pn_epub_app_identity(&epub,&id):pn_reader_app_identity(&reader,&id))==PN_OK){
            matched=reading_stats.loaded && reading_stats.has_book && !memcmp(id.sha256,reading_stats.book.id.sha256,32);
            pn_status_t visible=matched?PN_OK:epub.impl?pn_epub_app_percent(&epub,&basis,&section,&count):pn_reader_app_percent(&reader,&basis);
            if(!matched && visible==PN_OK && now>=reading_stats_retry){reading_stats_pause();pn_status_t status=pn_reading_stats_select(&reading_stats,&id);matched=status==PN_OK;
                if(!matched){reading_stats_retry=now_ms()+3000u;ESP_LOGW(TAG,"Reading statistics unavailable: %d; retrying without blocking reading",(int)status);}}
        }}
    now=now_ms();bool dated=reading_stats_clock(now,&utc);pn_reading_stats_gate(&reading_stats,now,body && matched,dated,utc);
}
static void reading_stats_turn(void){
    reading_stats_poll(true);reading_stats_pause();uint64_t utc=0,now=now_ms();bool dated=reading_stats_clock(now,&utc);
    pn_book_id_t id;if((epub.impl?pn_epub_app_identity(&epub,&id):pn_reader_app_identity(&reader,&id))==PN_OK && reading_stats.has_book && !memcmp(id.sha256,reading_stats.book.id.sha256,32))pn_reading_stats_turn(&reading_stats,dated,utc);
}
static void reading_stats_flush(void){
    if(!reading_stats.media)return;
    pn_status_t status=pn_reading_stats_save(&reading_stats,now_ms(),true);if(status!=PN_OK)ESP_LOGW(TAG,"Reading statistics checkpoint failed: %d; pending counters retained",(int)status);
}
static void clock_read_boot(uint64_t now){
    pmu_snapshot_t value;
    if(pn_device_pmu_cmd_copy(PMU_CMD_TIME_GET,NULL,0,&value)!=ESP_OK)return;
    const pmu_snapshot_t *snapshot=&value;
    if(!snapshot->time_ok || !snapshot->time_synced || snapshot->unix_sec<1700000000u)return;
    clock_base_sec=snapshot->unix_sec;clock_base_ms=now;clock_known=true;
}
static void clock_tick(uint64_t now){
    if(!clock_known){pn_w_set_clock(NULL);return;}
    uint64_t t=(uint64_t)clock_base_sec+(now-clock_base_ms)/1000u+CLOCK_UTC_OFFSET;
    char text[8];unsigned hh=(unsigned)((t/3600u)%24u),mm=(unsigned)((t/60u)%60u);
    text[0]=(char)('0'+hh/10);text[1]=(char)('0'+hh%10);text[2]=':';text[3]=(char)('0'+mm/10);text[4]=(char)('0'+mm%10);text[5]=0;
    pn_w_set_clock(text);
}
/// 日期时间显示只用已确认UTC与单调计时，不拿编译时间猜日期。 / Display dates only from confirmed UTC and monotonic elapsed time, never compilation time.
static void update_time_ui(bool redraw){
    if(!settings_ui.impl)return;
    pn_settings_time_t value={.running=time_sync.impl!=NULL,.available=*saved_network!=0};
    if(clock_known){uint64_t ms=now_ms(),utc=(uint64_t)clock_base_sec+(ms>=clock_base_ms?(ms-clock_base_ms)/1000u:0);if(utc<=4102444799u)(void)pn_settings_time_format(&value,(uint32_t)utc);}
    snprintf(value.message,sizeof value.message,"%s",time_notice);pn_settings_ui_set_time(&settings_ui,&value);
    if(redraw && pn_settings_ui_showing_time(&settings_ui))(void)pn_settings_ui_present(&settings_ui,present,NULL);
}
/// 仅自然呈现和定时检查发布状态。/ Publish only for natural presentation and periodic checks.
static int battery_publish(pn_device_battery_t b){
    pn_w_set_charging(b.charging);
    pn_w_set_battery(b.percent);
    return b.percent;
}
static void bookmark_lock_environment(pn_bookmark_lock_t *snapshot){
    snapshot->battery=pn_device_battery_sample().percent;snapshot->date_known=false;
    if(clock_known){uint64_t ms=now_ms(),utc=(uint64_t)clock_base_sec+(ms>=clock_base_ms?(ms-clock_base_ms)/1000u:0);
        if(utc<=UINT32_MAX){snapshot->utc=(uint32_t)utc;snapshot->date_known=true;}}
    if(!reading_stats.media && data_ready)(void)reading_stats_bind();
    if(reading_stats.media && pn_reading_stats_load(&reading_stats)==PN_OK){uint64_t utc=0;bool dated=reading_stats_clock(now_ms(),&utc);snapshot->reading=pn_reading_stats_summary(&reading_stats,dated,utc);
        snapshot->reading.known=bookmark_lock_item.identified && reading_stats.has_book && !memcmp(bookmark_lock_item.expected.sha256,reading_stats.book.id.sha256,32);}
}
/// 只按当前页与封面槽绘制书架，不扫描目录。/ Draw the shelf from the current page and cover slots only, without scanning.
/// 书架选项（绘制与命中共用）。/ Shelf options shared by drawing and hit testing.
static void shelf_sort_load(void){
    if(shelf_sort_loaded || !data_ready)return;
    shelf_sort_loaded=true;
    pn_media_lease_t lease={0};if(pn_media_acquire(&data_media,PN_MEDIA_READ,&lease)!=PN_OK)return;
    pn_journal_files_t files;pn_journal_io_t io;pn_shelf_sort_t loaded=PN_SHELF_SORT_NAME;
    if(pn_shelf_sort_files(&files,&data_media,&lease,"/data/progress",&io)==PN_OK && pn_shelf_sort_load(&io,&loaded)==PN_OK)shelf_sort=loaded;
    (void)pn_media_release(&data_media,&lease);
}
static void shelf_sort_save(void){
    if(!data_ready)return;
    pn_media_lease_t lease={0};if(pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease)!=PN_OK)return;
    pn_journal_files_t files;pn_journal_io_t io;
    if(pn_shelf_sort_files(&files,&data_media,&lease,"/data/progress",&io)==PN_OK)(void)pn_shelf_sort_save(&io,shelf_sort);
    (void)pn_media_release(&data_media,&lease);
}
static void home_banner_release(void){
    pn_free(home_banner_pixels);home_banner_pixels=NULL;home_banner_frame=(pn_frame_t){0};home_banner_loaded[0]=0;home_banner_epoch=0;
}
static void home_prefs_ensure(void){
    if(home_prefs_loaded || !data_ready)return;
    home_prefs_loaded=true;
    (void)pn_home_prefs_load_dir(&data_media,"/data/progress",&home_prefs);
    pn_w_set_brand(home_prefs.header);pn_w_set_system_size(home_prefs.ui_size);pn_w_set_system_depth(home_prefs.ui_depth);
}
static void home_banner_ensure(void){
    home_prefs_ensure();
    if(!*home_prefs.banner || !sd_media.available || usb.open || transfer.impl){home_banner_release();return;}
    // 不在离开首页时立即释放 49KiB 横幅缓存，避免在书库/设置往返时重复读取和解码。/ Keep the 49 KiB banner buffer warm across Home/Library/Settings switches to avoid repeated I/O and decoding.
    if(!home_mode)return;
    int width=pn_ui_landscape()?PN_HOME_BANNER_LAND_WIDTH:PN_HOME_BANNER_WIDTH;
    int height=pn_ui_landscape()?PN_HOME_BANNER_LAND_HEIGHT:PN_HOME_BANNER_HEIGHT;
    size_t bytes=(size_t)width/2u*(size_t)height;
    if(home_banner_pixels && home_banner_frame.width==width && !strcmp(home_banner_loaded,home_prefs.banner) && home_banner_epoch==sd_media.epoch)return;
    home_banner_release();
    uint8_t *px=pn_alloc_optional(&pool,PN_MEM_UI,bytes);if(!px)return;
    pn_frame_t f;if(!pn_frame_bind(&f,px,bytes,width,height)){pn_free(px);return;}
    pn_status_t st=PN_EMPTY;
    {
        char path[PN_WALLPAPER_PATH_MAX];
        // 优先从独立横幅目录及已配置横幅外部扫描目录读取，兼顾旧版保存在wallpapers目录的已选横幅（只读回退，不迁移用户文件）。
        // Prefer dedicated banners directory and its external scan dirs, with read-only fallback to wallpapers for previously saved legacy selections.
        bool found=pn_scan_dirs_find_file(PN_SCAN_CAT_BANNERS,PN_SD_MOUNT "/" PN_SD_BANNERS,home_prefs.banner,path,sizeof path);
        if(!found)found=(size_t)snprintf(path,sizeof path,"%s/%s",PN_SD_MOUNT "/" PN_SD_BANNERS,home_prefs.banner)<sizeof path && access(path,R_OK)==0;
        if(!found)found=pn_scan_dirs_find_file(PN_SCAN_CAT_WALLPAPERS,PN_SD_MOUNT "/" PN_SD_WALLPAPERS,home_prefs.banner,path,sizeof path);
        if(!found)found=(size_t)snprintf(path,sizeof path,"%s/%s",PN_SD_MOUNT "/" PN_SD_WALLPAPERS,home_prefs.banner)<sizeof path;
        if(found){
            pn_media_lease_t lease={0};st=pn_media_acquire(&sd_media,PN_MEDIA_READ,&lease);
            if(st==PN_OK){st=pn_wallpaper_banner_cached(&pool,&sd_media,&lease,path,&f,data_ready?&data_media:NULL,"/data/progress");(void)pn_media_release(&sd_media,&lease);}
        }
    }
    if(st==PN_OK){home_banner_pixels=px;home_banner_frame=f;strcpy(home_banner_loaded,home_prefs.banner);home_banner_epoch=sd_media.epoch;}
    else pn_free(px);
}
static pn_shelf_options_t shelf_options(void){
    shelf_sort_load();
    home_prefs_ensure();
    scan_dirs_ensure();
    bool query=!recent_mode && !fav_mode && *search_query;
    const char *folder_lbl=(!home_mode && !recent_mode && !fav_mode && !query && shelf_folder_count>0)?(shelf_folder_index==0?"全部":shelf_folders[shelf_folder_index-1u].label):NULL;
    pn_shelf_options_t o={.home=home_mode,.shortcuts=home_prefs.shortcuts,.home_header=home_prefs.header,.home_banner=(home_mode && home_banner_pixels)?&home_banner_frame:NULL,.home_banner_depth=home_prefs.banner_depth,.home_banner_hide_text=home_prefs.banner_hide_text,.entertainment_tab=!pn_ui_landscape(),.entertainment=home_mode?0:entertainment,.battery_percent=-1,.tools_hidden=shelf_prefs.tools_hidden,.view_menu=view_menu,.view_menu_focus=view_menu_focus,.columns=shelf_prefs.columns,.style=shelf_prefs.style,.landscape_appearance=shelf_prefs.landscape_appearance[(home_mode && home_prefs.recent_style==PN_HOME_RECENT_SPINES)?PN_SHELF_SPINES:shelf_prefs.style],.sort=(uint8_t)shelf_sort,.folder_label=folder_lbl,.folder_choices=folder_picker?shelf_folders:NULL,.folder_count=shelf_folder_count,.folder_selected=shelf_folder_index,.folder_focus=folder_focus,.folder_page=folder_page,.actions=actions_mode?&actions:NULL,.search=true,.import_tile=true,.layout_toggle=true,.favorites_tab=true,.favorites=fav_mode,.recent=recent_mode,.list_mode=list_mode || query,.query=query};
    if(o.home){uint64_t utc=0;bool dated=reading_stats_clock(now_ms(),&utc);o.reading=pn_reading_stats_summary(&reading_stats,dated,utc);
        o.home_recent_style=home_prefs.recent_style;o.home_rhythm=home_prefs.rhythm;
        const char *bt_msg=pn_device_ble_toolbar_status();
        o.ble_enabled=pn_device_ble_is_compiled() && bt_msg && bt_msg[0]!=0;
        o.ble_connected=o.ble_enabled && strncmp(bt_msg,"已连接",9)==0;
        o.reading.known=o.reading.known && shelf_covers && shelf_covers->has_last && shelf_covers->last.identified && !memcmp(shelf_covers->last.expected.sha256,reading_stats.book.id.sha256,32);
        unsigned year,month,day,weekday;if(dated && pn_bookmark_lock_date((uint32_t)(utc/1000u),&year,&month,&day,&weekday)){
            o.reading.dated=true;o.reading.weekday=weekday;snprintf(o.home_date,sizeof o.home_date,"%u月%u日 · 周%s",month,day,((const char *const[]){"一","二","三","四","五","六","日"})[weekday]);
            if(o.home_rhythm==PN_HOME_RHYTHM_MONTH)o.reading_month=pn_reading_stats_month(&reading_stats,utc,month,day,pn_bookmark_lock_month_days(year,month));
        }
    }
    return o;
}
/// 读收藏夹到favorites（没有记录为空表）。/ Load favorites (an empty list without a record).
static pn_status_t favorites_load(void){
    if(!data_ready)return PN_UNSUPPORTED;
    if(!favorites)favorites=pn_alloc_tagged(&pool,PN_MEM_UI,sizeof *favorites);
    if(!favorites)return PN_NO_MEMORY;
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(&data_media,PN_MEDIA_READ,&lease);
    pn_journal_files_t files;pn_journal_io_t io;
    if(status==PN_OK)status=pn_favorites_files(&files,&data_media,&lease,"/data/progress",&io);
    if(status==PN_OK)status=pn_favorites_load(&io,&pool,favorites);
    if(lease.ticket)(void)pn_media_release(&data_media,&lease);
    if(status==PN_EMPTY){memset(favorites,0,sizeof *favorites);status=PN_OK;}
    return status;
}
static bool favorites_valid; ///< 收藏快照有效，修改后失效 / Valid favorite snapshot, invalidated after writes
/// 页面内复用收藏快照，失败允许下次重试。/ Reuse favorites within a page; failures can be retried.
static pn_status_t favorites_ensure(void){
    if(favorites_valid)return PN_OK;
    pn_status_t status=favorites_load();favorites_valid=status==PN_OK;return status;
}
static pn_status_t read_marks_load(void){
    if(!data_ready)return PN_UNSUPPORTED;
    if(!read_marks)read_marks=pn_alloc_tagged(&pool,PN_MEM_UI,sizeof *read_marks);
    if(!read_marks)return PN_NO_MEMORY;
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(&data_media,PN_MEDIA_READ,&lease);
    pn_journal_files_t files;pn_journal_io_t io;
    if(status==PN_OK)status=pn_read_marks_files(&files,&data_media,&lease,"/data/progress",&io);
    if(status==PN_OK)status=pn_read_marks_load(&io,&pool,read_marks);
    if(lease.ticket)(void)pn_media_release(&data_media,&lease);
    if(status==PN_EMPTY || (status==PN_OK && !read_marks->count)){
        pn_free(read_marks);
        read_marks=NULL;
        status=PN_OK;
    }
    return status;
}
static pn_status_t read_marks_ensure(void){
    if(read_marks_valid)return PN_OK;
    pn_status_t status=read_marks_load();read_marks_valid=status==PN_OK;return status;
}
/// 菜单帧键：所有会改变首页/书库像素的输入都参与；状态带单独补画，因此时间/电量不使整页失效。
/// Menu-frame key: every input that changes home/library pixels participates; the status band is patched separately, so clock/battery do not invalidate the page.
static uint64_t menu_hash(uint64_t h,uint64_t value){h^=value+0x9e3779b97f4a7c15ull+(h<<6)+(h>>2);return h;}
static uint64_t menu_hash_text(uint64_t h,const char *text){if(!text)return menu_hash(h,0);while(*text){h^=(unsigned char)*text++;h*=1099511628211ull;}return h;}
/// 与首页分钟及周余数进位一致，毫秒变化不强制整页重绘。/ Match home minutes and weekly remainder carry, avoiding full redraw for invisible millisecond changes.
static uint64_t home_reading_key(uint64_t h,const pn_reading_summary_t *reading){
    bool dated=reading->dated && reading->weekday<7;
    h=menu_hash(h,reading->known);h=menu_hash(h,dated);h=menu_hash(h,dated?reading->weekday:0);
    h=menu_hash(h,reading->known?reading->total_ms/60000u:0);
    uint64_t remainder=0;
    for(unsigned i=0;i<7;i++){uint64_t ms=dated?reading->week_ms[i]:0;h=menu_hash(h,ms/60000u);remainder+=ms%60000u;}
    return menu_hash(h,remainder/60000u);
}
static uint64_t shelf_render_key(void){
    uint64_t h=0x504e4d454e5531ull; // "PNMENU1"
    h=menu_hash(h,home_mode);h=menu_hash(h,entertainment);h=menu_hash(h,recent_mode);h=menu_hash(h,fav_mode);h=menu_hash(h,list_mode);h=menu_hash(h,search_mode);
    h=menu_hash(h,shelf_prefs.tools_hidden);h=menu_hash(h,shelf_prefs.columns);h=menu_hash(h,shelf_prefs.style);h=menu_hash(h,shelf_prefs.landscape_appearance[(home_mode && home_prefs.recent_style==PN_HOME_RECENT_SPINES)?PN_SHELF_SPINES:shelf_prefs.style]);h=menu_hash(h,(uint64_t)shelf_sort);h=menu_hash(h,(uint64_t)(shelf_focus+1));
    h=menu_hash_text(h,search_query);h=menu_hash(h,menu_font_epoch);h=menu_hash(h,home_prefs.ui_depth);h=menu_hash(h,home_prefs.ui_size);h=menu_hash_text(h,home_prefs.header);
    if(shelf_page && shelf_page->face_count){
        for(size_t slot=0;slot<shelf_page->face_count;slot++){
            h=menu_hash(h,shelf_page->face_indices[slot]);
            if(shelf_covers)h=menu_hash(h,shelf_covers->state[slot]);
        }
    }
    if(!home_mode){h=menu_hash(h,shelf_folder_count);h=menu_hash_text(h,active_book_directory());}
    if(home_mode){
        pn_shelf_options_t o=shelf_options();
        h=menu_hash(h,home_prefs.shortcuts);h=menu_hash(h,o.home_banner_hide_text);
        if(!o.home_banner_hide_text)h=menu_hash_text(h,o.home_date);
        h=menu_hash_text(h,home_banner_pixels?home_banner_loaded:"");h=menu_hash(h,home_prefs.banner_depth);
        h=menu_hash(h,o.home_recent_style);h=menu_hash(h,o.home_rhythm);h=menu_hash(h,(uint64_t)o.ble_enabled);h=menu_hash(h,(uint64_t)o.ble_connected);h=home_reading_key(h,&o.reading);
        if(shelf_covers && shelf_covers->has_last){
            const pn_catalog_item_t *last=&shelf_covers->last;
            h=menu_hash_text(h,last->path);h=menu_hash(h,last->progress);
        }
        if(o.home_rhythm==PN_HOME_RHYTHM_MONTH){
            h=menu_hash(h,o.reading_month.days);h=menu_hash(h,o.reading_month.first_weekday);
            for(unsigned i=0;i<o.reading_month.today;i++)h=menu_hash(h,o.reading_month.day_ms[i]);
        }
    }

    if(shelf_page){
        h=menu_hash(h,shelf_page->count);h=menu_hash(h,shelf_page->index);h=menu_hash(h,shelf_page->total);h=menu_hash(h,shelf_page->per_page);h=menu_hash(h,shelf_page->more);
        for(size_t i=0;i<shelf_page->count;i++){
            const pn_catalog_item_t *item=&shelf_page->items[i];
            h=menu_hash_text(h,item->path);h=menu_hash_text(h,item->name);h=menu_hash(h,item->size);h=menu_hash(h,(uint64_t)item->format);
            h=menu_hash(h,item->progress);h=menu_hash(h,item->identified);h=menu_hash(h,item->has_progress);
        }
    }
    if(favorites_valid && favorites){h=menu_hash(h,favorites->count);for(size_t i=0;i<favorites->count;i++)h=menu_hash_text(h,favorites->paths[i]);}
    if(read_marks_valid && read_marks){h=menu_hash(h,read_marks->count);for(size_t i=0;i<read_marks->count;i++){h=menu_hash(h,read_marks->states[i]);h=menu_hash_text(h,read_marks->paths[i]);}}
    return h?h:1;
}
/// 动态带摘要：每槽单独保存，避免返回另一页时沿用上一页的时间/电量。/ Dynamic-band digest stored per slot so returning to another page never reuses the previous page's clock/battery.
static uint64_t shelf_status_key(void){
    battery_publish(pn_device_battery_sample());pn_w_status_snapshot_t status=pn_w_status_snapshot();
    uint64_t h=menu_hash(0,(uint64_t)(status.battery+1));h=menu_hash(h,status.wifi);h=menu_hash(h,status.charging);return menu_hash_text(h,status.clock);
}
static pn_status_t draw_shelf(pn_refresh_t profile){
    shelf_draw_valid=false;
    home_banner_ensure();
    ESP_LOGI(TAG,"Shelf draw profile=%u home=%u covers_dirty=%u",(unsigned)profile,(unsigned)home_mode,(unsigned)covers_dirty);
    if(!menu_cache.pool)(void)pn_menu_cache_init(&menu_cache,&pool);
    // 普通GL16或退出阅读GC16都复用整页，刷新标志随本次提交传递；命中只补状态带，未命中直接画进缓存槽。
    // Ordinary GL16 and reading-exit GC16 reuse the page while preserving this submission's refresh flag; hits patch the status band and misses draw into the cache slot.
    if((profile==PN_REFRESH_GL16 || profile==PN_REFRESH_EXIT_GC16) && !actions_mode && !folder_picker && !view_menu && !covers_dirty && !transfer.impl && !usb.open && !time_sync.impl && menu_cache.pool){
        // 仅首次前台整页可让其他缓存让位。/ Only the first foreground page can ask other caches to yield.
        if(!pn_menu_cache_bytes(&menu_cache))(void)pn_cache_ensure_foreground(&pool,PN_CACHE_MENU,415872);
        uint64_t key=shelf_render_key(),aux=shelf_status_key();bool hit=false,same_status=false;uint8_t *cached=pn_menu_cache_begin(&menu_cache,key,aux,&hit,&same_status);
        if(cached){
            pn_frame_t frame;pn_font_t font={0};
            pn_status_t status=pn_frame_bind(&frame,cached,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
            if(status==PN_OK && hit){
                if(!same_status){
                    status=management_font_begin(&font,24);
                    if(status==PN_OK){pn_frame_rect(&frame,0,0,pn_ui_width(),50,PN_UI_PAPER);status=pn_w_status(&font,&frame);management_font_end(&font);}
                }
            }else if(status==PN_OK){
                status=management_font_begin(&font,24);
                if(status==PN_OK){
                    pn_shelf_options_t options=shelf_options();if(!options.entertainment && favorites_ensure()==PN_OK)options.favorite_items=favorites;if(!options.entertainment && read_marks_ensure()==PN_OK)options.read_marks=read_marks;
                    pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.shelf.render");
                    status=pn_shelf_render_with_font_file_ex(shelf_page,&font,&frame,shelf_focus,recent_mode,true,shelf_covers,&pool,&sd_media,NULL,&options);
                    pn_profile_end(&span,status);management_font_end(&font);
                }
            }
            if(status==PN_OK)status=present(NULL,&frame,profile);
            if(status==PN_OK){
                pn_menu_cache_commit(&menu_cache,key,aux);
                shelf_draw_valid=true;shelf_draw_revision=async_port.revision;shelf_draw_status=pn_w_status_snapshot();return PN_OK;
            }
            pn_menu_cache_abort(&menu_cache);
            if(status==PN_CANCELLED)return status;
        }
    }
    pn_frame_lease_t draw={0};pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_acquire(&draw_bank,&pool,pn_ui_stride(),&draw) && pn_frame_write(&draw,&frame)?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,24);
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.shelf.render");
    if(status==PN_OK){battery_publish(pn_device_battery_sample());pn_shelf_options_t options=shelf_options();if(!options.entertainment && favorites_ensure()==PN_OK)options.favorite_items=favorites;if(!options.entertainment && read_marks_ensure()==PN_OK)options.read_marks=read_marks;status=pn_shelf_render_with_font_file_ex(shelf_page,&font,&frame,shelf_focus,recent_mode,true,shelf_covers,&pool,&sd_media,NULL,&options);}
    // 书籍操作面板叠在书架上（删除确认为整页）。/ The book actions sheet overlays the shelf (the delete confirmation is a full page).
    pn_profile_end(&span,status);
    if(status==PN_OK)status=pn_frame_seal(&draw)?present(NULL,&frame,profile):PN_INVALID;
    if(status==PN_OK){shelf_draw_valid=true;shelf_draw_revision=async_port.revision;shelf_draw_status=pn_w_status_snapshot();}
    management_font_end(&font);if(draw.bank && !pn_frame_release(&draw))status=PN_INVALID;return status;
}
/// 焦点只改变已确认书架底图；未知/新封面/状态变化保留完整绘制。/ Focus patches only a confirmed shelf; unknown references, new covers and status changes retain full painting.
static pn_status_t draw_shelf_focus(int before){
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
    feedback_restore();
#endif
    battery_publish(pn_device_battery_sample());pn_w_status_snapshot_t state=pn_w_status_snapshot();
    if(!shelf_draw_valid || !panel_known || shelf_draw_revision!=async_port.revision || covers_dirty || actions_mode || state.battery!=shelf_draw_status.battery || state.charging!=shelf_draw_status.charging || state.wifi!=shelf_draw_status.wifi || strcmp(state.clock,shelf_draw_status.clock))return draw_shelf(PN_REFRESH_GL16);
    if(before==shelf_focus)return PN_OK;
    pn_frame_lease_t draw={0};pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};pn_status_t s=pn_frame_acquire(&draw_bank,&pool,pn_ui_stride(),&draw) && pn_frame_write(&draw,&frame)?PN_OK:PN_NO_MEMORY;
    if(s==PN_OK)s=pn_device_frame_restore(hardware.hl.back_fb,415872,&frame);
    if(s==PN_OK)s=management_font_begin(&font,24);
    if(s==PN_OK)s=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(s==PN_OK){pn_shelf_options_t options=shelf_options();if(favorites_valid)options.favorite_items=favorites;if(read_marks_valid)options.read_marks=read_marks;s=pn_shelf_render_focus(shelf_page,&font,&frame,before,shelf_focus,shelf_covers,&options);}
    pn_w_font_scope_end(&scope);
    if(s==PN_OK){s=pn_frame_seal(&draw)?present(NULL,&frame,PN_REFRESH_GL16):PN_INVALID;if(s==PN_OK)shelf_draw_revision=async_port.revision;}
    management_font_end(&font);if(draw.bank && !pn_frame_release(&draw))s=PN_INVALID;
    if(s==PN_UNSUPPORTED)return draw_shelf(PN_REFRESH_GL16);
    if(s!=PN_OK && s!=PN_EMPTY)shelf_draw_valid=false;
    return s==PN_EMPTY?PN_OK:s;
}
/// 首张验证封面立即补绘，后续限频合并；落盘不挡住可见结果。/ Present the first verified cover immediately, coalesce later redraws, and keep persistence behind visible results.
/// 返回本轮是否做了封面/重画工作。/ Return whether this round did cover or redraw work.
static bool tick_covers(void){
    if(!covers_cache_done){
        bool changed=false;pn_status_t s=pn_shelf_covers_cache_step(&cover_work,shelf_covers,shelf_page,&pool,&sd_media,cover_cache,&changed);
        covers_dirty|=changed;if(changed)pn_menu_cache_invalidate(&menu_cache);
        if(s==PN_EMPTY){covers_cache_done=true;if(covers_dirty && draw_shelf(PN_REFRESH_GL16)==PN_OK)covers_dirty=false;}
        return s==PN_OK || changed;
    }
    if(now_ms()<last_input || now_ms()-last_input<pn_cover_idle_delay_ms(shelf_page))return false;
    // 邻页/字形/章节缓存可按需回收，计入封面解码预算；封面缓存本身不计。/ Neighbor/glyph/chapter caches are reclaimable on demand and count toward the cover budget; the cover cache itself does not.
    size_t free_bytes=(pool.limit>pool.used?pool.limit-pool.used:0)+pn_cache_reclaimable(&pool,(1u<<PN_CACHE_BITMAP)|(1u<<PN_CACHE_SOURCE)|(1u<<PN_CACHE_NEIGHBOR)|(1u<<PN_CACHE_GLYPH)|(1u<<PN_CACHE_CHAPTER)),reserve=128u*1024u;bool changed=false;
    // 最多32个廉价步骤/8ms软预算；单次I/O不声称硬实时。/ Batch at most 32 cheap steps within a soft 8 ms budget; individual IO is not hard real time.
    pn_status_t status=PN_BUSY;unsigned steps=0;int64_t began=esp_timer_get_time();
    if(covers_dirty && !pn_shelf_covers_pending(shelf_covers,shelf_page))status=PN_EMPTY;
    else do{status=pn_shelf_covers_work(&cover_work,shelf_covers,shelf_page,&pool,&sd_media,cover_cache,cover_salt,free_bytes>reserve?free_bytes-reserve:1,&changed);}
    while(status==PN_BUSY && !changed && pn_shelf_covers_pending(shelf_covers,shelf_page) && ++steps<32u && esp_timer_get_time()-began<8000);
    if(changed){covers_dirty=true;pn_menu_cache_invalidate(&menu_cache);}
    if((status==PN_OK || status==PN_EMPTY || status==PN_BUSY) && ((covers_dirty && !pn_shelf_covers_pending(shelf_covers,shelf_page)) || pn_cover_refresh_due(covers_dirty,now_ms(),covers_shown_at))){pn_status_t shown=draw_shelf(PN_REFRESH_GL16);if(shown==PN_OK){covers_dirty=false;covers_shown_at=now_ms();}else if(shown!=PN_CANCELLED)ESP_LOGW(TAG,"Cover redraw failed");}
    else if(status!=PN_OK && status!=PN_EMPTY && status!=PN_BUSY && status!=PN_CANCELLED){ESP_LOGW(TAG,"Cover queue stopped: %d",(int)status);pn_shelf_covers_reset(shelf_covers,NULL);covers_dirty=false;}
    // 首页首帧后才读内部统计日志；与封面完成共用原空闲调度，不阻塞开书。/ Read internal statistics only after the home first frame, within existing idle cover scheduling, never on the opening path.
    static uint64_t stats_at;
    if(home_mode && !reading_stats.loaded && reading_stats.media && !covers_dirty && !pn_shelf_covers_pending(shelf_covers,shelf_page) && now_ms()>=last_input && now_ms()-last_input>=1500u && now_ms()>=stats_at){
        stats_at=now_ms()+3000u;pn_status_t loaded=pn_reading_stats_load(&reading_stats);
        if(loaded==PN_OK){pn_menu_cache_invalidate(&menu_cache);if(draw_shelf(PN_REFRESH_GL16)!=PN_OK)covers_dirty=true;return true;}
    }
    return status==PN_OK || status==PN_BUSY || changed;
}
/// 最近记录在本owner内复用，关闭阅读或换卡后重载。/ Reuse recents within this owner; reload after closing a reader or changing media.
static pn_status_t load_recent(void){
    if(recent_loaded && recent_epoch==sd_media.epoch)return PN_OK;
    if(!recent_snapshot)recent_snapshot=pn_alloc_tagged(&pool,PN_MEM_UI,sizeof *recent_snapshot);
    pn_media_lease_t lease={0};pn_status_t status=recent_snapshot?pn_media_acquire(&data_media,PN_MEDIA_READ,&lease):PN_NO_MEMORY;
    pn_journal_files_t files;pn_journal_io_t io;
    if(status==PN_OK)status=pn_recent_files(&files,&data_media,&lease,"/data/progress",&io);
    if(status==PN_OK)status=pn_recent_load(&io,&pool,recent_snapshot);
    if(lease.ticket)(void)pn_media_release(&data_media,&lease);
    if(status==PN_EMPTY){memset(recent_snapshot,0,sizeof *recent_snapshot);status=PN_OK;}
    if(status==PN_OK){filter_recent_available(recent_snapshot);recent_loaded=true;recent_epoch=sd_media.epoch;}
    return status;
}
/// 取最近阅读第一本作为“继续阅读”卡；读取失败或没有记录时不显示卡。/ Use the first recent entry as the continue-reading card; show none when unreadable or empty.
static bool refresh_last(pn_catalog_item_t *last){
    bool found=false;
    if(data_ready){
        pn_status_t status=load_recent();
        // 书架条目的“进度 · 格式”行用同一份记录。/ The shelf entries' progress line uses the same snapshot.
        if(status==PN_OK && shelf_page)pn_catalog_apply_recent(shelf_page,recent_snapshot);
        found=status==PN_OK && recent_snapshot->count && pn_catalog_recent_item(&recent_snapshot->items[0],last)==PN_OK;
    }
    if(found && !*bookmark_lock.book.title){
        bookmark_lock_item=*last;bookmark_lock_epoch=sd_media.epoch;pn_bookmark_lock_from_recent(&bookmark_lock,last);
    }
    return found;
}
/// 首次正常产品访问加载固定系统字库；关闭/换卡后重新核验，缺失保持应急字体。/ Load the fixed UI face on normal product access; reverify after close/media changes and retain emergency fonts when absent.
static void system_font_ready(void){
    pn_w_handoff_font_close();
    static uint32_t reported_epoch;static bool reported;
    if(sd_media.available && !usb.open && !transfer.impl && !online_assets.impl){
        bool opening=!pn_font_system_available();uint64_t started=now_ms();(void)started;
        // 有效性检查也会返回协作取消；取消不是源失效，不能拆掉仍有效的界面缓存。
        // Availability also observes cooperative cancellation; cancellation is not source invalidation and must not tear down valid UI caches.
        if(pn_cancel_checkpoint()!=PN_OK)return;
        if(system_font_failure.epoch!=sd_media.epoch)system_font_failure.stable=false;
        if(opening && system_font_failure.stable && system_font_failure.epoch==sd_media.epoch)return;
        // 仍被借用的旧外置源先归还；不可变内置源可以等新源成功后再关闭，失败保留其字形。
        // Retire consumers of an old external source first; immutable resident consumers close only after a new source succeeds, preserving glyphs on failure.
        bool retired=opening && pn_font_system_retained();
        if(opening && (face_borrows || !pn_w_font_scope_top(&management_scope) ||
           (retired && (reader_active() || hot_session.media || foreground_open.impl))))return;
        if(retired)management_fonts_close();
        // 字体管理里选的系统字体优先；未选、已删除或打不开时回到默认系统字体，再不行用内置应急字库。
        // The system font chosen in font management wins; unset, deleted or unopenable choices fall back to the default system font, then the resident emergency face.
        static char chosen[PN_FONT_REFERENCE_PATH_MAX] PN_EXT_BSS;const char *path=PN_SD_MOUNT "/" PN_SD_SYSTEM_FONT;
        if(opening && data_ready && pn_font_preferences_system_path(&data_media,"/data/progress",&pool,PN_SD_MOUNT "/" PN_SD_FONTS,chosen,sizeof chosen)==PN_OK)path=chosen;
        // 已可用时用当前路径复核（快速路径），不因默认路径不同而重开。/ When available, recheck the current path via the fast path instead of reopening a different default.
        if(!opening && *pn_font_system_path())path=pn_font_system_path();
        pn_status_t s=pn_font_system_open(&pool,&sd_media,path);
        if(s!=PN_OK && s!=PN_CANCELLED && path==chosen){ESP_LOGW(TAG,"Chosen system font unavailable: %d; using default",(int)s);path=PN_SD_MOUNT "/" PN_SD_SYSTEM_FONT;s=pn_font_system_open(&pool,&sd_media,path);}
        if(s==PN_OK){system_font_failure.stable=false;if(opening && !retired)management_fonts_close();}
        else if(s!=PN_CANCELLED && pn_cancel_checkpoint()==PN_OK && sd_media.available){
            bool stable=s==PN_CORRUPT || s==PN_UNSUPPORTED;
            if(s==PN_IO){struct stat info;stable=stat(path,&info)!=0 && errno==ENOENT;}
            if(stable){system_font_failure.epoch=sd_media.epoch;system_font_failure.stable=true;}
        }
        if(opening)ESP_LOGI(TAG,"System font open status=%d elapsed=%llu ms epoch=%llu",(int)s,(unsigned long long)(now_ms()-started),(unsigned long long)sd_media.epoch);
        if(s==PN_OK && (!reported || reported_epoch!=sd_media.epoch)){pn_text_source_t source=pn_font_builtin_source();(void)source;ESP_LOGI(TAG,"System font source=TF bytes=%llu",(unsigned long long)source.size);reported=true;reported_epoch=sd_media.epoch;}
        else if(s!=PN_OK && s!=PN_IO)ESP_LOGW(TAG,"System font unavailable: %d",(int)s);
    }
}
static void show_shelf_profile(const char *cursor,bool previous,pn_refresh_t profile){
    pn_opening_view_close(&opening_view);
    pn_cover_work_abort(&cover_work);
    system_font_ready();
    pn_wallpaper_mask_close(&lock_mask);
    if(!shelf_page){shelf_page=pn_alloc_tagged(&pool,PN_MEM_UI,sizeof *shelf_page);if(!shelf_page){message("内存不足","稍后重试");return;}}
    if(home_mode){home_prefs_ensure();entertainment=0;}
    if(pn_ui_landscape() && entertainment){entertainment=0;fav_mode=false;recent_mode=false;search_query[0]=0;shelf_focus=-1;cursor="";previous=false;}
    if(entertainment){
        covers_dirty=false;covers_inactive=true;shelf_focus=-1;
        pn_status_t shown=draw_shelf(panel_known?profile:PN_REFRESH_GC16);
        if(shown==PN_OK){status_page=false;shelf_mode=true;locked=false;}
        else message("绘制失败","请重试");
        return;
    }
    pn_catalog_page_t *next=pn_alloc_tagged(&pool,PN_MEM_UI,sizeof *next);if(!next){message("内存不足","稍后重试");return;}
    pn_media_lease_t lease={0};pn_status_t status;pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.shelf.catalog");
    if(!home_mode && fav_mode){
        status=favorites_load();
        size_t start=!*cursor?0:previous?(fav_start>=shelf_per_page()?fav_start-shelf_per_page():0):fav_start+shelf_per_page();
        if(status==PN_OK && start>=favorites->count && start){pn_profile_end(&span,PN_EMPTY);pn_free(next);return;}
        if(status==PN_OK){status=pn_catalog_favorites_page(favorites,start,shelf_per_page(),next);if(status==PN_OK)fav_start=start;}
        if(status==PN_OK && recent_snapshot)pn_catalog_apply_recent(next,recent_snapshot);
        if(status!=PN_OK){fav_mode=false;pn_profile_end(&span,status);pn_free(next);message("收藏读取失败","记录保留，点下方回书架");return;}
    }else if(home_mode || recent_mode){
        status=load_recent();
        size_t per=shelf_per_page();
        size_t start=!*cursor?0:previous?(recent_start>=per?recent_start-per:0):recent_start+per;
        if(status==PN_OK && start>=recent_snapshot->count && start){pn_profile_end(&span,PN_EMPTY);pn_free(next);return;}
        if(status==PN_OK){status=pn_catalog_recent_page_n(recent_snapshot,start,per,next);if(status==PN_OK)recent_start=start;}
        if(status!=PN_OK){recent_mode=false;pn_profile_end(&span,status);pn_free(next);message("历史读取失败","记录保留，点下方回书架");return;}
    }else{
        shelf_sort_load();
        scan_dirs_ensure();
        if(shelf_sort==PN_SHELF_SORT_RECENT)(void)load_recent();
        status=pn_media_acquire(&sd_media,PN_MEDIA_READ,&lease);
        if(status==PN_OK){
            (void)pn_catalog_list_book_folders(&sd_media,&lease,book_directory,shelf_folders,PN_CATALOG_FOLDER_MAX,&shelf_folder_count);
            if(shelf_folder_index>shelf_folder_count)shelf_folder_index=0;
        }
        const char *scan_dir=active_book_directory();
        bool multi_or_filtered=shelf_folder_count>0 || shelf_folder_index>0;
        if(status==PN_OK && ((shelf_sort!=PN_SHELF_SORT_NAME && !jump_letter) || (multi_or_filtered && !jump_letter))){
            const pn_catalog_item_t *sort_cursor=(*cursor && shelf_page && shelf_page->count)?&shelf_page->items[previous?0:shelf_page->count-1]:NULL;
            status=pn_catalog_page_sorted_n(&sd_media,&lease,scan_dir,*search_query?search_query:NULL,shelf_sort,recent_snapshot,sort_cursor,previous,shelf_per_page(),next);
        }else{
            if(status==PN_OK && !multi_or_filtered)status=pn_catalog_index_page(&catalog_index,&lease,cursor,previous,jump_letter,*search_query?search_query:NULL,shelf_per_page(),next);
            else if(status==PN_OK)status=PN_EMPTY;
            if(status==PN_EMPTY)status=*search_query?(previous?pn_catalog_search_page_before_n(&sd_media,&lease,scan_dir,search_query,cursor,shelf_per_page(),next):pn_catalog_search_page_n(&sd_media,&lease,scan_dir,search_query,cursor,shelf_per_page(),next)):jump_letter?pn_catalog_page_from_n(&sd_media,&lease,scan_dir,jump_letter,shelf_per_page(),next):previous?pn_catalog_page_before_n(&sd_media,&lease,scan_dir,cursor,shelf_per_page(),next):pn_catalog_page_n(&sd_media,&lease,scan_dir,cursor,shelf_per_page(),next);
            jump_letter=0;
        }
        if(lease.ticket)(void)pn_media_release(&sd_media,&lease);
    }
    if(status==PN_OK && (next->count || !*cursor)){
        *shelf_page=*next;
        if(pending_shelf_focus==-3)shelf_focus=shelf_page->count?(int)shelf_page->count-1:-1;
        else if(pending_shelf_focus>=0)shelf_focus=shelf_page->count?(pending_shelf_focus<(int)shelf_page->count?pending_shelf_focus:(int)shelf_page->count-1):-1;
        else shelf_focus=-1;
    }
    pending_shelf_focus=-2;
    pn_free(next);pn_profile_end(&span,status);pn_profile_begin(&span,NULL,"ui.shelf.bind");
    // 首帧前同步读取已缓存PNCV，书库一次成画不再二次刷封面；未缓存的书仍等输入安静后解码。
    // Read cached PNCV synchronously before the first paint so the library appears complete without a second cover refresh; uncached books still decode after input settles.
    covers_inactive=false;
    if(status==PN_OK && !shelf_covers){shelf_covers=pn_cache_alloc(&pool,PN_CACHE_COVER,PN_MEM_UI,sizeof *shelf_covers);if(shelf_covers)pn_shelf_covers_reset(shelf_covers,NULL);}
    if(status==PN_OK){bool changed;pn_catalog_item_t last;bool has_last=refresh_last(&last);
        uint32_t seed=0;if(shelf_page->per_page==PN_CATALOG_PAGE_MAX)esp_fill_random(&seed,sizeof seed);
        if(home_mode && home_prefs.recent_style==PN_HOME_RECENT_SPINES)pn_shelf_prepare_home_spines(shelf_page);
        else pn_shelf_prepare_spines(shelf_page,has_last?recent_snapshot:NULL,seed);
        shelf_page->skip_spine_covers=(pn_spine_flags(shelf_prefs.landscape_appearance[PN_SHELF_SPINES])&PN_SPINE_NO_COVER)!=0;
        covers_dirty=false;covers_cache_done=true;covers_shown_at=0;
        if(shelf_covers && pn_shelf_covers_bind(shelf_covers,shelf_page,has_last?&last:NULL,&pool,&sd_media,cover_cache,&changed)!=PN_OK){pn_shelf_covers_set_last(shelf_covers,NULL);pn_shelf_covers_reset(shelf_covers,NULL);}}
    pn_profile_end(&span,status);
    // 同一书库内翻页只局部替换列表；首次进入、换栏仍整页显示。/ Paging within the library replaces the list locally; first entry and tab switches still show the whole page.
    bool flipping=shelf_mode && *cursor && panel_known;
    if(flipping)atomic_store(&shelf_flip,true);
    if(status==PN_OK)status=draw_shelf(panel_known?profile:PN_REFRESH_GC16);
    if(flipping)atomic_store(&shelf_flip,false);
    if(status!=PN_OK){message("读取书架失败","当前位置仍保留，重试");return;}
    status_page=false;shelf_mode=true;locked=false;
}
static void show_shelf(const char *cursor,bool previous){show_shelf_profile(cursor,previous,PN_REFRESH_GL16);}
/// 触摸页码按钮与首页书脊按键走同一翻页路径。/ Touch pager buttons and Home spine keys use the same page-turn path.
static void turn_shelf(bool previous){
    if(!shelf_page->count || (previous?!shelf_page->index:!shelf_page->more))return;
    char cursor[PN_CATALOG_NAME_MAX];
    strcpy(cursor,shelf_page->items[previous?0:shelf_page->count-1].name);
    show_shelf(cursor,previous);
}
/// 借用原池画布；不常驻第二张屏幕。/ Borrow a canvas from the existing pool; retain no second screen.
static pn_status_t sudoku_draw(void){
    pn_profile_span_t timing;pn_profile_begin(&timing,&pool,"ui.sudoku.render");
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,28):PN_NO_MEMORY;
    if(r==PN_OK){
        pn_status_t patch=panel_known && sudoku_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_sudoku_render_update(&sudoku,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_sudoku_render(&sudoku,&font,&frame):patch;
    }
    pn_profile_end(&timing,r);
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_sudoku_screen(&sudoku)==PN_SU_PLAY);r=present(NULL,&frame,PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)sudoku_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);sudoku_retry=now_ms();pn_sudoku_displayed(&sudoku,r==PN_OK,sudoku_retry);
    ESP_LOGI(TAG,"Sudoku screen=%d status=%d used=%u peak=%u",pn_sudoku_screen(&sudoku),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void sudoku_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_sudoku_open(&sudoku,&pool,&data_media,data_ready?"/data/progress":NULL,NULL,0,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)sudoku_draw();}
    else message("数独暂不可用","内部存储未就绪，请重试");
}
/// 只在游戏已确认保存并退出后请求一次完整清屏，目标娱乐页仍只呈现一次。/ Request one complete clear only after a saved game exits; present the destination Entertainment page once.
static void game_return_to_entertainment(void){
    entertainment=1;home_mode=false;atomic_store(&deep_clean_pending,true);
    show_shelf_profile("",false,PN_REFRESH_EXIT_GC16);
}
static void sudoku_command(int command){
    pn_status_t r=pn_sudoku_event(&sudoku,command,now_ms());
    if(!sudoku.active){pn_sudoku_close(&sudoku);game_return_to_entertainment();}
    else if(!sudoku.presented)(void)sudoku_draw();
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Sudoku command=%d status=%d",command,r);
}
/// 推箱子借用原管理画布，成功回执后才更新变格基准。/ Sokoban borrows the management canvas and updates its patch baseline only after acknowledgment.
static pn_status_t sokoban_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,28):PN_NO_MEMORY;
    if(r==PN_OK){pn_status_t patch=panel_known && sokoban_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_sokoban_render_update(&sokoban,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_sokoban_render(&sokoban,&font,&frame):patch;}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_sokoban_screen(&sokoban)==PN_SO_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)sokoban_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);sokoban_retry=now_ms();pn_sokoban_displayed(&sokoban,r==PN_OK);
    ESP_LOGI(TAG,"Sokoban screen=%d status=%d used=%u peak=%u",pn_sokoban_screen(&sokoban),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void sokoban_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_sokoban_open(&sokoban,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)sokoban_draw(false);}else message("推箱子暂不可用","内部存储未就绪，请重试");
}
static void sokoban_finish(int command,pn_status_t r){
    if(!sokoban.active){pn_sokoban_close(&sokoban);game_return_to_entertainment();}
    else if(!sokoban.presented)(void)sokoban_draw(command==PN_SO_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Sokoban command=%d status=%d",command,r);
}
static void sokoban_command(int command){sokoban_finish(command,pn_sokoban_event(&sokoban,command,now_ms()));}
/// 扫雷借用原画布与游戏差分通路，不改变面板刷新算法。/ Minesweeper borrows the existing canvas and game-diff path without changing panel refresh algorithms.
static pn_status_t minesweeper_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,28):PN_NO_MEMORY;
    if(r==PN_OK){pn_status_t patch=panel_known && minesweeper_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_minesweeper_render_update(&minesweeper,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_minesweeper_render(&minesweeper,&font,&frame):patch;}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_minesweeper_screen(&minesweeper)==PN_MI_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)minesweeper_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);minesweeper_retry=now_ms();pn_minesweeper_displayed(&minesweeper,r==PN_OK);
    ESP_LOGI(TAG,"Minesweeper screen=%d status=%d used=%u peak=%u",pn_minesweeper_screen(&minesweeper),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void minesweeper_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_minesweeper_open(&minesweeper,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)minesweeper_draw(false);}else message("扫雷暂不可用","内部存储未就绪，请重试");
}
static void minesweeper_command(int command){
    pn_status_t r=pn_minesweeper_event(&minesweeper,command,now_ms());
    if(!minesweeper.active){pn_minesweeper_close(&minesweeper);game_return_to_entertainment();}
    else if(!minesweeper.presented)(void)minesweeper_draw(command==PN_MI_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Minesweeper command=%d status=%d",command,r);
}
/// 数织借用原画布与局部差分通路。/ Nonogram borrows the shared canvas and game-diff path.
static pn_status_t nonogram_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,28):PN_NO_MEMORY;
    if(r==PN_OK){(void)pn_w_font_scope_begin(&scope,&pool,NULL);
        pn_status_t patch=panel_known && nonogram_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_nonogram_render_update(&nonogram,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_nonogram_render(&nonogram,&font,&frame):patch;
        pn_w_font_scope_end(&scope);}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_nonogram_screen(&nonogram)==PN_NO_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)nonogram_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);nonogram_retry=now_ms();pn_nonogram_displayed(&nonogram,r==PN_OK);
    ESP_LOGI(TAG,"Nonogram screen=%d status=%d used=%u peak=%u",pn_nonogram_screen(&nonogram),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void nonogram_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_nonogram_open(&nonogram,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)nonogram_draw(false);}else message("数织暂不可用","内部存储未就绪，请重试");
}
static void nonogram_command(int command){
    pn_status_t r=pn_nonogram_event(&nonogram,command,now_ms());
    if(!nonogram.active){pn_nonogram_close(&nonogram);game_return_to_entertainment();}
    else if(!nonogram.presented)(void)nonogram_draw(command==PN_NO_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Nonogram command=%d status=%d",command,r);
}
/// 象棋残局借用原画布与交叉点增量差分通路。/ Xiangqi borrows the shared canvas and intersection-diff path.
static pn_status_t xiangqi_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,28):PN_NO_MEMORY;
    if(r==PN_OK){(void)pn_w_font_scope_begin(&scope,&pool,NULL);
        pn_status_t patch=panel_known && xiangqi_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_xiangqi_render_update(&xiangqi,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_xiangqi_render(&xiangqi,&font,&frame):patch;
        pn_w_font_scope_end(&scope);}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_xiangqi_screen(&xiangqi)==PN_XQ_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)xiangqi_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);xiangqi_retry=now_ms();pn_xiangqi_displayed(&xiangqi,r==PN_OK);
    ESP_LOGI(TAG,"Xiangqi screen=%d status=%d used=%u peak=%u",pn_xiangqi_screen(&xiangqi),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void xiangqi_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_xiangqi_open(&xiangqi,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)xiangqi_draw(false);}else message("象棋残局暂不可用","内部存储未就绪，请重试");
}
static void xiangqi_command(int command){
    pn_status_t r=pn_xiangqi_event(&xiangqi,command,now_ms());
    if(!xiangqi.active){pn_xiangqi_close(&xiangqi);game_return_to_entertainment();}
    else if(!xiangqi.presented)(void)xiangqi_draw(command==PN_XQ_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Xiangqi command=%d status=%d",command,r);
}
/// 华容道借用原画布与变格增量差分通路。/ Klotski borrows the shared canvas and changed-cell diff path.
static pn_status_t klotski_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,24):PN_NO_MEMORY;
    if(r==PN_OK){(void)pn_w_font_scope_begin(&scope,&pool,NULL);
        pn_status_t patch=panel_known && klotski_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_klotski_render_update(&klotski,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_klotski_render(&klotski,&font,&frame):patch;
        pn_w_font_scope_end(&scope);}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_klotski_screen(&klotski)==PN_KL_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)klotski_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);klotski_retry=now_ms();pn_klotski_displayed(&klotski,r==PN_OK);
    ESP_LOGI(TAG,"Klotski screen=%d status=%d used=%u peak=%u",pn_klotski_screen(&klotski),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void klotski_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_klotski_open(&klotski,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)klotski_draw(false);}else message("华容道暂不可用","内部存储未就绪，请重试");
}
static void klotski_command(int command){
    pn_status_t r=pn_klotski_event(&klotski,command,now_ms());
    if(!klotski.active){pn_klotski_close(&klotski);game_return_to_entertainment();}
    else if(!klotski.presented)(void)klotski_draw(command==PN_KL_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Klotski command=%d status=%d",command,r);
}
/// 围棋死活借用原画布与交叉点增量差分通路。/ Tsumego borrows the shared canvas and intersection-diff path.
static pn_status_t tsumego_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,24):PN_NO_MEMORY;
    if(r==PN_OK){(void)pn_w_font_scope_begin(&scope,&pool,NULL);
        pn_status_t patch=panel_known && tsumego_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_tsumego_render_update(&tsumego,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_tsumego_render(&tsumego,&font,&frame):patch;
        pn_w_font_scope_end(&scope);}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_tsumego_screen(&tsumego)==PN_TG_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)tsumego_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);tsumego_retry=now_ms();pn_tsumego_displayed(&tsumego,r==PN_OK);
    ESP_LOGI(TAG,"Tsumego screen=%d status=%d used=%u peak=%u",pn_tsumego_screen(&tsumego),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void tsumego_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_tsumego_open(&tsumego,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)tsumego_draw(false);}else message("围棋死活暂不可用","内部存储未就绪，请重试");
}
static void tsumego_command(int command){
    pn_status_t r=pn_tsumego_event(&tsumego,command,now_ms());
    if(!tsumego.active){pn_tsumego_close(&tsumego);game_return_to_entertainment();}
    else if(!tsumego.presented)(void)tsumego_draw(command==PN_TG_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Tsumego command=%d status=%d",command,r);
}
/// 地牢纸牌借用原画布与牌槽局部差分通路。/ Scoundrel borrows the shared canvas and slot-diff path.
static pn_status_t scoundrel_draw(bool clean){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t r=pixels && pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?management_font_begin(&font,24):PN_NO_MEMORY;
    if(r==PN_OK){(void)pn_w_font_scope_begin(&scope,&pool,NULL);
        pn_status_t patch=panel_known && scoundrel_draw_revision==async_port.revision?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_UNSUPPORTED;
        if(patch==PN_OK)patch=pn_scoundrel_render_update(&scoundrel,&font,&frame);
        r=patch==PN_UNSUPPORTED?pn_scoundrel_render(&scoundrel,&font,&frame):patch;
        pn_w_font_scope_end(&scope);}
    if(r==PN_OK){atomic_store(&sudoku_presentation,pn_scoundrel_screen(&scoundrel)==PN_SC_PLAY);r=present(NULL,&frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);atomic_store(&sudoku_presentation,false);}
    if(r==PN_OK)scoundrel_draw_revision=async_port.revision;
    management_font_end(&font);pn_free(pixels);scoundrel_retry=now_ms();pn_scoundrel_displayed(&scoundrel,r==PN_OK);
    ESP_LOGI(TAG,"Scoundrel screen=%d status=%d used=%u peak=%u",pn_scoundrel_screen(&scoundrel),r,(unsigned)pool.used,(unsigned)pool.peak);return r;
}
static void scoundrel_open(void){
    pn_cover_work_abort(&cover_work);pn_status_t r=pn_hot_session_drop(&hot_session);
    if(r==PN_OK)r=pn_scoundrel_open(&scoundrel,&pool,&data_media,data_ready?"/data/progress":NULL,now_ms());
    if(r==PN_OK){shelf_mode=false;status_page=false;shelf_draw_valid=false;(void)scoundrel_draw(false);}else message("地牢纸牌暂不可用","内部存储未就绪，请重试");
}
static void scoundrel_command(int command){
    pn_status_t r=pn_scoundrel_event(&scoundrel,command,now_ms());
    if(!scoundrel.active){pn_scoundrel_close(&scoundrel);game_return_to_entertainment();}
    else if(!scoundrel.presented)(void)scoundrel_draw(command==PN_SC_CLEAN);
    if(r!=PN_OK && r!=PN_EMPTY && r!=PN_BUSY)ESP_LOGW(TAG,"Scoundrel command=%d status=%d",command,r);
}
/// 缓存预算查询由设备port提供，不用TF大小推断内部状态容量。/ The device port reports cache capacity without inferring internal-state space from TF size.
static pn_status_t index_space(void *ctx,uint64_t *available){(void)ctx;size_t total=0,used=0;if(esp_littlefs_info("data",&total,&used)!=ESP_OK || used>total)return PN_IO;*available=total-used;return PN_OK;}
/// TF容量来自实际挂载卷，不能用内部LittleFS容量替代。/ Obtain TF capacity from its actual mounted volume, never internal LittleFS.
static pn_status_t tf_index_space(void *ctx,const char *path,uint64_t *available){(void)ctx;(void)path;uint64_t total=0;return esp_vfs_fat_info(PN_SD_MOUNT,&total,available)==ESP_OK?PN_OK:PN_IO;}
static pn_status_t semantic_space(void *ctx,const char *path,uint64_t *available){(void)path;return index_space(ctx,available);}

static pn_status_t show_loading_phase(const char *path,unsigned phase){
    (void)phase;
    pn_profile_span_t timing;pn_profile_begin(&timing,&pool,"epub.open.loading");
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,28):PN_NO_MEMORY;
    const char *title=strrchr(path,'/');title=title?title+1:path;
    if(status==PN_OK){
#if PN_DEVICE_TEST_CONSOLE
        if(loading_preview_active){pn_frame_clear(&frame,PN_UI_PAPER);status=pn_w_loading_phase(&font,&frame,"熊猫吃竹子","画面演示 · 中间键返回",-1,-1,phase);}
        else
#endif
        {
            pn_catalog_item_t item={.format=selected_format};size_t path_length=strlen(path);
            bool path_fits=path_length<sizeof item.path;if(path_fits)memcpy(item.path,path,path_length+1);
            if(path_fits)status=pn_opening_view_resolve(&opening_view,&pool,&sd_media,cover_cache,&item,covers_inactive?NULL:shelf_covers);
            else status=PN_INVALID;
            char detail[128];if(index_gate)snprintf(detail,sizeof detail,"已建立 %u 页 · 中间键取消",(unsigned)opening_index.pages);
            if(status==PN_OK)status=pn_reader_opening_render(&font,&frame,title,opening_view.preview,index_gate?detail:NULL);
        }
    }
    if(status==PN_OK)status=present(NULL,&frame,panel_known?PN_REFRESH_GL16:PN_REFRESH_GC16);
    management_font_end(&font);pn_free(pixels);pn_profile_end(&timing,status);return status;
}
static pn_status_t show_loading(const char *path){
    pn_status_t status=show_loading_phase(path,0);
    return status;
}
/// 冷开反馈只读Flash字库和已验证的内存展示，先于字体/原书/挂载复核；不确认正文。
/// Cold-opening feedback reads only Flash fonts and existing RAM artwork before font/book/mount verification; it never confirms body content.
static pn_status_t show_loading_resident(void){
    if(loading_shown || !*selected_path)return PN_EMPTY;
    pn_catalog_item_t item={.format=selected_format};size_t length=strlen(selected_path)+1;if(length>sizeof item.path)return PN_INVALID;memcpy(item.path,selected_path,length);
    pn_profile_span_t timing;pn_profile_begin(&timing,&pool,"epub.open.feedback");
    pn_status_t s=pn_opening_view_resolve_resident(&opening_view,&pool,&item,covers_inactive?NULL:shelf_covers);
    uint8_t *pixels=s==PN_OK?pn_alloc_optional(&pool,PN_MEM_FRAME,415872):NULL;
    pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    if(s==PN_OK)s=pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    pn_text_source_t source=pn_font_resident_ui_source();
    if(s==PN_OK)s=pn_font_open(&font,&pool,&source,28);
    if(s==PN_OK)s=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(s==PN_OK){pn_w_set_fallback(NULL);const char *title=strrchr(selected_path,'/');s=pn_reader_opening_render(&font,&frame,title?title+1:selected_path,opening_view.preview,NULL);}
    if(s==PN_OK)s=present(NULL,&frame,panel_known?PN_REFRESH_GL16:PN_REFRESH_GC16);
    pn_w_font_scope_end(&scope);pn_font_close(&font);pn_free(pixels);
    if(s==PN_OK){loading_shown=true;ESP_LOGI(TAG,"Reader opening feedback ready; Flash fonts/RAM artwork");}
    pn_profile_end(&timing,s);
    return s;
}
#if PN_DEVICE_TEST_CONSOLE
/// 从已确认设备帧恢复，只换插画；不重新打开UI字体或重画书名。/ Restore the confirmed device frame and replace only artwork, without reopening UI fonts or redrawing the book name.
static pn_status_t show_loading_motion(unsigned phase){
    if(!panel_known)return PN_EMPTY;
    pn_profile_span_t timing;pn_profile_begin(&timing,&pool,"epub.open.motion");
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;
    pn_status_t status=pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?pn_device_frame_restore(hardware.hl.back_fb,342u*1216u,&frame):PN_NO_MEMORY;
    if(status==PN_OK){pn_w_loading_pose(&frame,-1,phase);status=present(NULL,&frame,PN_REFRESH_GL16);}
    pn_free(pixels);pn_profile_end(&timing,status);return status;
}
#endif
/// 选择字段已独立复制。趁封面仍活动时冻结预览，未命中留给原有磁盘查询。
/// Selection fields are owned. Freeze resident art before handoff, leaving misses for the usual disk lookup.
static pn_status_t opening_handoff(void){
    if(shelf_covers && !opening_view.resolved){
        pn_catalog_item_t item={.format=selected_format,.identified=selected_identified,.expected=selected_expected,.size=selected_size};
        size_t n=strlen(selected_path)+1;if(n>sizeof item.path)return PN_INVALID;
        memcpy(item.path,selected_path,n);
        pn_status_t s=pn_opening_view_resolve_resident(&opening_view,&pool,&item,shelf_covers);
        if(s!=PN_OK)return s;
        if(opening_view.lookup_status==PN_EMPTY)pn_opening_view_close(&opening_view);
    }
    pn_wallpaper_mask_close(&lock_mask);
    covers_inactive=true;shelf_draw_valid=false;
    return PN_OK;
}
static void reader_open_result(pn_status_t status){
    if(index_gate && status==PN_BUSY)return;
    if(status==PN_OK)cover_drop(NULL);
    else covers_inactive=false;
    loading_shown=false;
    pn_opening_view_close(&opening_view);
    if(opening_request_timed){uint64_t end=pn_profile_time();pn_profile_observe(&pool,selected_format==PN_BOOK_TXT?"txt.open.request":"epub.open.request",status,end>=opening_requested_us?end-opening_requested_us:0,NULL);opening_request_timed=false;}
    if(status==PN_CANCELLED){pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);if(stop_reader())show_shelf("",false);pn_cancel_leave(&shield);return;}
    if(status==PN_STALE_JOB){if(stop_reader()){recent_mode=false;selected_identified=false;selected_path[0]=0;message("书籍内容已改变","从全部书架重新选择\n历史记录仍保留");}return;}
    if(status!=PN_OK){ESP_LOGE(TAG,"Reader open/present failed: %d",(int)status);if(stop_reader())message("打开书籍失败",
        status==PN_MISSING_CONTENT?"缺少正文文件，请换完整版本":
        status==PN_CORRUPT?"书籍格式错误或文件损坏":
        status==PN_UNSUPPORTED?"不支持此格式或加密方式":
        status==PN_LIMIT?"书籍超出处理上限":"检查书籍或字体后重试");return;}
    locked=false;status_page=false;shelf_mode=false;
    // 首屏及模型均已确认；输入不再等待下轮主循环或近期记录IO。 / Both first screen and model are confirmed; input no longer waits for another loop or recent-record IO.
    if(opening){pn_device_async_first_complete(&async_port,true);opening=false;pn_device_async_view(&async_port,15,true,input_flags);last_input=now_ms();ESP_LOGI(TAG,"Reader input ready t=%llu",(unsigned long long)last_input);}
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    wake_trace_ready(now_ms());
#endif
}
/* 书籍身份预计算：先完整复核最近两书，再为未知身份建表；持久元数据不充当同代完整证明。
 * Book-identity precompute: fully reverify the two recent books, then index unknown identities; persisted metadata is never same-generation full proof. */
#define IDENTITY_CACHE_FILE "/data/progress/book-identities.bin"
#if defined(ESP_PLATFORM)
static pn_identity_cache_t identity_cache EXT_RAM_BSS_ATTR;
#else
static pn_identity_cache_t identity_cache;
#endif
static bool identity_cache_loaded;
static pn_identity_warm_t identity_warm; ///< 最近两书的非证明调度状态 / Non-proof scheduling state for two recent books
static pn_identity_cache_job_t identity_job;
static pn_page_migration_t index_migration;
static bool index_migrated;
static bool prebuilding; ///< 插电预建占有当前任务 / Powered prebuild owns the current job

static bool prebuild_power(void){
#ifdef ESP_PLATFORM
    // 主机供电且电池已满时，充电图标可能消失。/ A full battery can hide the charging icon on host power.
    if(!usb.open && usb_serial_jtag_is_connected())return true;
#endif
    return pn_w_status_snapshot().charging;
}
static bool prebuild_begin(pn_book_format_t format){
    if(format!=PN_BOOK_EPUB)return true;
    if(!prebuild_power() || pn_identity_cache_job_proof(&identity_job,&data_media,pn_page_index_tf_directory(),"/data/progress")!=PN_OK){
        pn_identity_cache_job_close(&identity_job);return false;
    }
    prebuilding=true;return true;
}
static uint64_t identity_next_scan;
static pn_identity_idle_probe_t identity_idle_probe PN_EXT_BSS; ///< 文件访问前的有界空闲探测去重 / Bounded idle-probe deduplication before file access
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
static struct {
    uint64_t next,stats,hints; ///< 下次日志时点与实际探测调用累计 / Next log deadline and actual probe-call totals
} identity_power_trace;
#endif
/// 只累计真实后台文件访问，不计被调度去重跳过的候选。/ Count actual background file probes, excluding deduplicated candidates.
static bool identity_probe_stat(const char *path,uint64_t *size,int64_t *mtime){
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    identity_power_trace.stats++;
#endif
    return pn_identity_cache_stat(path,size,mtime);
}
/// 提示只是调度信息；诊断计数不改变来源检查。/ Hints only guide scheduling; diagnostic counts never alter source checks.
static bool identity_probe_hint(const char *tf,const char *state,const pn_book_id_t *book){
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    identity_power_trace.hints++;
#endif
    return pn_source_blocks_hint(tf,state,book);
}
/// 仅唤醒诊断每10秒采样一次实际CPU频率/产品owner锁，不持锁、不写盘、不增加唤醒源。/ Wake diagnostics sample actual CPU frequency/product lock every 10 s, without locks, disk writes or extra wake sources.
static void idle_power_trace(uint64_t now,unsigned rounds,bool reading){
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    if(now<identity_power_trace.next)return;
    identity_power_trace.next=now+10000u;
    unsigned mhz=(unsigned)esp_clk_cpu_freq()/1000000u;
    ESP_LOGI(TAG,"Idle power t=%llu cpu_mhz=%u product_lock=%u idle_rounds=%u stats=%llu hints=%llu candidates=%u reading=%u",(unsigned long long)now,mhz,(unsigned)pn_device_power_held(PN_POWER_PRODUCT),rounds,(unsigned long long)identity_power_trace.stats,(unsigned long long)identity_power_trace.hints,identity_idle_probe.count,(unsigned)reading);
    lock_power_trace();
#if defined(CONFIG_PM_PROFILING) && CONFIG_PM_PROFILING
    // 运行任务自带RTOS满频锁；使用SDK驻留账本验证真正空闲降频。/ Running tasks carry RTOS max-frequency locks; use SDK residency accounting to verify idle DFS.
    esp_err_t status=esp_pm_dump_locks(stdout);
    if(status!=ESP_OK)ESP_LOGW(TAG,"Idle PM statistics unavailable: %s",esp_err_to_name(status));
#endif
#else
    (void)now;(void)rounds;(void)reading;
#endif
}

static void identity_job_stop(void){

    pn_page_migrate_abort(&index_migration);
    prebuilding=false;pn_identity_cache_job_close(&identity_job);
}
static void identity_cache_ready(void){
    if(identity_cache_loaded || !data_ready)return;
    pn_status_t s=pn_identity_cache_load(&identity_cache,IDENTITY_CACHE_FILE);identity_cache_loaded=true;
    if(s!=PN_OK && s!=PN_EMPTY)ESP_LOGW(TAG,"Identity cache discarded: %d",(int)s);
}
static void identity_cache_store(void){
    if(!identity_cache.dirty || !data_ready)return;
    pn_media_lease_t lease={0};pn_status_t s=pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease);
    if(s==PN_OK){s=pn_identity_cache_save(&identity_cache,IDENTITY_CACHE_FILE);(void)pn_media_release(&data_media,&lease);}
    if(s!=PN_OK)ESP_LOGW(TAG,"Identity cache save deferred: %d",(int)s);
}
/// 传输停止屏障后把本次已确认安装的书籍身份写入预计算缓存；仍从实际文件读取大小/修改时间复核，不按安装名猜身份。
/// After the transfer stop barrier, record identities confirmed by this session; still re-check size/mtime from the actual file, never infer identity from the install name.
static void publish_installs(void){
    identity_cache_ready();
    pn_device_install_publish(&sd_media,&data_media,identity_cache_loaded?&identity_cache:NULL,pn_page_index_tf_directory(),"/data/progress");
    identity_cache_store();
}
static void identity_cache_transfer_installs(void){
    publish_installs();
    identity_cache_ready();unsigned overflow=0;resource_preview_pending|=pn_device_transfer_take_image_changes(&transfer,&overflow);resource_preview_force|=overflow;
    pn_upload_kind_t kind;char name[PN_UPLOAD_NAME_MAX];pn_book_id_t digest;bool changed=false;
    while(pn_device_transfer_take_install(&transfer,&kind,name,sizeof name,&digest)==PN_OK){
        if(kind==PN_UPLOAD_WALLPAPER || kind==PN_UPLOAD_BACKGROUND || kind==PN_UPLOAD_MASK || kind==PN_UPLOAD_BANNER){
            const char *directory=pn_upload_directory(kind);
            const char *cache=kind==PN_UPLOAD_BACKGROUND?PN_SD_BACKGROUND_CACHE:kind==PN_UPLOAD_MASK?PN_SD_MASK_CACHE:kind==PN_UPLOAD_BANNER?PN_SD_BANNER_CACHE:PN_SD_WALLPAPER_CACHE;
            char image[PN_CATALOG_PATH_MAX];int n=snprintf(image,sizeof image,"%s/%s/%s",PN_SD_MOUNT,directory,name);
            // 使用各类别固定缓存目录，不将客户端名字用作目录。/ Use each purpose's fixed cache directory, never a client name as a folder.
            char cache_path[PN_CATALOG_PATH_MAX];snprintf(cache_path,sizeof cache_path,"%s/%s",PN_SD_MOUNT,cache);
            if(n>0 && (size_t)n<sizeof image)(void)pn_wallpaper_thumbnail_invalidate(&sd_media,cache_path,image);
            if(kind==PN_UPLOAD_BANNER && data_ready && *home_prefs.banner && !strcmp(home_prefs.banner,name)){pn_home_banner_cache_clear(&data_media,"/data/progress");home_banner_release();}
            resource_preview_pending|=kind==PN_UPLOAD_BACKGROUND?2u:kind==PN_UPLOAD_MASK?4u:kind==PN_UPLOAD_BANNER?0u:1u;
        }
        if(kind!=PN_UPLOAD_BOOK || !identity_cache_loaded)continue;
        char path[PN_CATALOG_PATH_MAX];int n=snprintf(path,sizeof path,"%s/%s/%s",PN_SD_MOUNT,PN_SD_BOOKS,name);
        if(n<0 || (size_t)n>=sizeof path)continue;
        uint64_t size;int64_t mtime;if(!pn_identity_cache_stat(path,&size,&mtime))continue;
        pn_identity_cache_put(&identity_cache,path,size,mtime,&digest);changed=true;
    }
    if(changed)identity_cache_store();
}
/// 未读过的书若已预计算身份，就当作已识别书交给可信快开。/ A not-yet-read book with a precomputed identity is treated as identified and handed to the trusted fast path.
static void identity_trust_selected(void){
    if(!*selected_path || (selected_identified && selected_format!=PN_BOOK_EPUB))return;
    identity_cache_ready();if(!identity_cache_loaded)return;
    uint64_t size;int64_t mtime;pn_book_id_t id;
    if(pn_identity_cache_stat(selected_path,&size,&mtime) && !pn_cbz_sampled(selected_path,size) && pn_identity_cache_find(&identity_cache,selected_path,size,mtime,&id)){
        if(selected_format==PN_BOOK_EPUB && (selected_identified || (size>=64u*1024u*1024u && !pn_epub_saved_identity("/data/progress",&id))) &&
           !pn_source_blocks_hint(pn_page_index_tf_directory(),"/data/progress",&id))return;
        selected_identified=true;selected_expected=id;selected_size=size;ESP_LOGI(TAG,"Precomputed identity used for first open");
    }
}
/// 启动一个可回收身份任务；缓存命中、格式不支持或失败路径返回false。
/// Start one reclaimable identity job; cache hits, unsupported formats and the failed path return false.
static bool identity_precompute_start(const char *path,pn_book_format_t format){
    if(!path || !*path || (format!=PN_BOOK_TXT && !pn_book_is_archive(format)))return false;
    if(!pn_identity_idle_probe(&identity_idle_probe,&sd_media,path,last_input,format==PN_BOOK_EPUB))return false;
    uint64_t size;int64_t mtime;pn_book_id_t id;
    if(!identity_probe_stat(path,&size,&mtime) || (format==PN_BOOK_CBZ && size>=64u*1024u*1024u))return false;
    bool known=pn_identity_cache_find(&identity_cache,path,size,mtime,&id);
    if(format==PN_BOOK_EPUB){
        if(!prebuild_power() || (known && identity_probe_hint(pn_page_index_tf_directory(),"/data/progress",&id)))return false;
    }else if(known)return false;
    pn_status_t s=pn_identity_cache_job_begin(&identity_job,&pool,&sd_media,path);
    if(s!=PN_OK){if(s==PN_BUSY || s==PN_CANCELLED)pn_identity_idle_probe_retry(&identity_idle_probe,path,format==PN_BOOK_EPUB);return false;}
    if(!prebuild_begin(format))return false;
    pn_device_power_busy(PN_POWER_PRODUCT,true);return true;
}
/// 百分比只用来避开重复的首页预读，打开时以内部进度及完整源为准。/ Use preview progress only to schedule work; opening uses the journal and authenticated source.
static bool deep_txt_preview(const pn_catalog_item_t *item){
    return item && item->identified && item->format==PN_BOOK_TXT && item->progress<=10000 &&
        item->size<=PN_TEXT_FILE_MAX_BYTES && item->size*item->progress/10000u>PN_TXT_OPEN_PREFIX_BYTES;
}
/// 不被磁盘身份缓存挡住的整书预验证；来源证明仍由完整SHA产生。/ Preverify whole books even when disk metadata exists; only a complete SHA creates source proof.
static bool identity_warm_start(const char *path,pn_book_format_t format){
    if(format==PN_BOOK_CBZ || (format!=PN_BOOK_TXT && !pn_book_is_archive(format)))return false;
    if(shelf_covers && shelf_covers->has_last && deep_txt_preview(&shelf_covers->last) && !strcmp(path,shelf_covers->last.path))return false;
    if(!pn_identity_idle_probe(&identity_idle_probe,&sd_media,path,last_input,true))return false;
    if(pn_book_is_archive(format)){
        uint64_t size;int64_t mtime;pn_book_id_t id;
        // 仅选择调度入口；点击后仍完整验证表及实际依赖块，坏提示沿原整书扫描。/ Choose only the scheduling entry; opening still authenticates the table and all used blocks, with full-scan fallback for bad hints.
        if(identity_probe_stat(path,&size,&mtime) && (!prebuild_power() ||
           (pn_identity_cache_find(&identity_cache,path,size,mtime,&id) && identity_probe_hint(pn_page_index_tf_directory(),"/data/progress",&id))))return false;
    }
    pn_status_t s=pn_identity_cache_warm_begin(&identity_warm,&identity_job,&pool,&sd_media,path,last_input);
    if(s==PN_OK){if(!prebuild_begin(format))return false;pn_device_power_busy(PN_POWER_PRODUCT,true);ESP_LOGI(TAG,"Recent book full verification started");return true;}
    if(s==PN_BUSY || s==PN_CANCELLED)pn_identity_idle_probe_retry(&identity_idle_probe,path,true);
    return false;
}
/// 最近两书在首页安静800ms后复核；原未知书焦点300ms、整页2秒的轮转门保留。
/// Reverify two recent home books after 800 quiet ms; keep the unknown-book focus 300 ms/bulk two-second rotation gates.
static bool tick_identity(uint64_t now){
    static bool powered;
    bool supply=prebuild_power();
    if(powered!=supply){
        powered=supply;identity_idle_probe=(pn_identity_idle_probe_t){0};identity_warm=(pn_identity_warm_t){0};
    }
    if(prebuilding && (!supply || sd_media.usb_pending || !sd_media.available || last_input!=identity_idle_probe.activity)){
        identity_job_stop();return false;
    }
    if(!data_ready || !sd_media.available || !shelf_page || now<last_input || now-last_input<300)return false;
    identity_cache_ready();if(!identity_cache_loaded)return false;
    if(identity_job.impl){
        pn_device_power_busy(PN_POWER_PRODUCT,true);
        uint64_t began=now_ms();unsigned steps=0;pn_status_t s;
        do{s=pn_identity_cache_job_step(&identity_job,&identity_cache);}while(s==PN_BUSY && ++steps<32u && now_ms()-began<8u);
        if(s==PN_BUSY)return true;
        if(s==PN_CANCELLED && !prebuilding)return true;
#if PN_DEVICE_TEST_CONSOLE
        if(prebuilding)ESP_LOGI(TAG,"Prebuild finished status=%d",(int)s);
#endif
        identity_job_stop();
        if(s==PN_OK)identity_cache_store();else ESP_LOGW(TAG,"Identity precompute stopped: %d",(int)s);
        return true;
    }
    if(supply && now-last_input>=5000 && pn_page_index_tf_directory() && !reader_active() && !transfer.impl && !online_assets.impl && !usb.open && !ota_busy()){
        if(!index_migrated){
            pn_status_t moved=pn_page_migrate_step(&index_migration,&pool,&data_media,&sd_media,"/data/progress",pn_page_index_tf_directory());
            if(moved==PN_BUSY)return true;
            pn_page_migrate_abort(&index_migration);index_migrated=moved==PN_EMPTY;
        }

    }
    if(now<identity_next_scan)return false;
    identity_next_scan=now+250;
    if(home_mode && shelf_draw_valid && panel_known && now-last_input>=800u){
        if(recent_snapshot){size_t n=recent_snapshot->count<2u?recent_snapshot->count:2u;for(size_t i=0;i<n;i++)if(identity_warm_start(recent_snapshot->items[i].path,(pn_book_format_t)recent_snapshot->items[i].format))return true;}
        else if(last_read_known && identity_warm_start(last_read_book.path,last_read_book.format))return true;
    }

    if(!home_mode && shelf_focus>=0 && (size_t)shelf_focus<shelf_page->count){
        const pn_catalog_item_t *focus=&shelf_page->items[shelf_focus];
        if(!focus->identified && identity_precompute_start(focus->path,focus->format))return true;
    }
    if(last_read_known && !last_read_book.identified && identity_precompute_start(last_read_book.path,last_read_book.format))return true;
    if(*selected_path && !selected_identified && identity_precompute_start(selected_path,selected_format))return true;
    if(recent_snapshot){
        size_t recent=recent_snapshot->count<3?recent_snapshot->count:3;
        for(size_t i=0;i<recent;i++)if(identity_precompute_start(recent_snapshot->items[i].path,(pn_book_format_t)recent_snapshot->items[i].format))return true;
    }
    if(now-last_input<2000)return false;
    identity_cache_store();
    for(size_t i=0;i<shelf_page->count;i++){
        const pn_catalog_item_t *item=&shelf_page->items[i];
        if(item->identified && !(supply && item->format==PN_BOOK_EPUB))continue;
        if(identity_precompute_start(item->path,item->format))return true;
    }
    return false;
}
static bool tick_identity_takeover(void){
    if(!identity_takeover_active)return false;
    const char *path=pn_identity_cache_job_path(&identity_job);
    if(!path || strcmp(path,identity_takeover_path) || strcmp(selected_path,identity_takeover_path)){
        identity_takeover_active=false;identity_job_stop();start_reader_impl();start_reader_finish();return true;
    }
    pn_device_power_busy(PN_POWER_PRODUCT,true);
    pn_status_t s=pn_identity_cache_job_step(&identity_job,&identity_cache);
    if(s==PN_BUSY || s==PN_CANCELLED)return true;
    identity_job_stop();
    // 身份已在RAM提交，落盘留给后续书库空闲，避免Flash写挡住接管首屏。/ Identity is committed in RAM; persist during later shelf idle so Flash writes do not delay the first page.
    identity_takeover_active=false;
    if(s==PN_OK)identity_trust_selected();
    start_reader_impl();
    start_reader_finish();
    return true;
}
static pn_status_t first_open_or_highlight(void){
    if(pending_highlight_jump_id){
        uint64_t hl_id=pending_highlight_jump_id;pending_highlight_jump_id=0;
        pn_reader_app_refresh_period(&reader,pn_settings_refresh_pages(input_flags));
        pn_epub_app_refresh_period(&epub,pn_settings_refresh_pages(input_flags));
        atomic_store(&reading_background,active_has_reading_background());
        atomic_store(&reading_presentation,true);
        pn_status_t hs=epub.impl?pn_epub_app_highlight_jump(&epub,hl_id,now_ms(),first_reader_present,NULL)
                                :pn_reader_app_highlight_jump(&reader,hl_id,now_ms(),first_reader_present,NULL);
        atomic_store(&reading_presentation,false);
        atomic_store(&reading_background,false);
        if(hs==PN_OK)return PN_OK;
        ESP_LOGW(TAG,"Pending highlight jump id=%llu failed: %d; falling back to saved position",(unsigned long long)hl_id,(int)hs);
    }
    return active_step(PN_APP_OPEN,now_ms());
}
/// 选项开启时先建立当前布局整表，仍由开书事件门接续，不阻塞输入轮。/ The enabled option builds the layout table through opening ticks without blocking the input loop.
static pn_status_t first_page_or_index(void){
    if(index_wait && (epub.impl?pn_epub_app_index_pending(&epub):pn_reader_app_index_pending(&reader))){
#if PN_DEVICE_TEST_CONSOLE
        uint64_t began=now_ms();
#endif
        opening_index=(pn_book_index_state_t){0};pn_status_t built=epub.impl?pn_epub_app_index_step(&epub,&opening_index):pn_reader_app_index_step(&reader,&opening_index);
        if(built==PN_CANCELLED || built==PN_STALE_MEDIA)return built;
        if(built==PN_BUSY){
#if PN_DEVICE_TEST_CONSOLE
            index_started_at=began;index_work_us=index_max_batch_us=index_steps=index_batches=0;index_seen=opening_index.pages!=0;ESP_LOGI(TAG,"Whole-book index wait begin t=%llu first_pages=%u path=%s",(unsigned long long)began,(unsigned)opening_index.pages,selected_path);
#endif
            index_gate=true;opening_controls(true);pn_status_t shown=show_loading(selected_path);loading_shown=shown==PN_OK;index_progress_at=now_ms();return shown==PN_CANCELLED?shown:PN_BUSY;}
    }
    return first_open_or_highlight();
}
static void start_reader_impl(void){
    (void)pn_frame_drain(&draw_bank);
    if(!index_wait_loaded && data_ready && pn_settings_load_index(&data_media,"/data/progress",&index_wait)==PN_OK)index_wait_loaded=true;
    resource_previews_close();
    pn_cover_work_abort(&cover_work);
    pn_menu_cache_drop(&menu_cache);
    // 点击正在预计算的书：保留任务、先显示加载页，由后台轮次接续；不在此同步读完整书。
    // Clicking a book already being precomputed: keep the job and show the loader; later ticks continue it instead of hashing the whole book synchronously here.
    const char *running_identity=pn_identity_cache_job_path(&identity_job);
    bool block_candidate=pn_book_is_archive(selected_format) && selected_identified && pn_source_blocks_hint(pn_page_index_tf_directory(),"/data/progress",&selected_expected);
    if(selected_format!=PN_BOOK_EPUB && running_identity && *selected_path && !strcmp(running_identity,selected_path) && !block_candidate){
        if(!loading_shown){
            pn_status_t loading=show_loading(selected_path);
            if(loading==PN_CANCELLED){identity_job_stop();return;}
            if(loading==PN_OK)loading_shown=true;
            if(loading!=PN_OK)ESP_LOGW(TAG,"Opening feedback unavailable: %d",(int)loading);
        }
        snprintf(identity_takeover_path,sizeof identity_takeover_path,"%s",selected_path);
        identity_takeover_active=true;return;
    }
    identity_job_stop();identity_trust_selected();
#if PN_DEVICE_TEST_CONSOLE
    // 只在诊断版记录实际选择，按书对应人工慢开记录；不额外探查文件。/ Log actual selections only in diagnostics to identify manual slow opens, without additional file probing.
    {const char *name=strrchr(selected_path,'/');ESP_LOGI(TAG,"Reader selected format=%u name=%s",(unsigned)selected_format,name?name+1:selected_path);}
#endif
    if(transfer.impl || usb.open)return;
    bool isolated=false;
#if PN_DEVICE_TEST_CONSOLE
    isolated=(fresh_next && pn_book_is_archive(selected_format)) || (cold_proof_next && selected_format==PN_BOOK_EPUB);
#endif
    if(!isolated && !reader_active() && *selected_path && hot_session.media){
        if(opening_handoff()!=PN_OK)return;
        if(pn_hot_session_source_selected(&hot_session,&sd_media,selected_path,selected_format,selected_identified?&selected_expected:NULL,1,now_ms())){
            pn_status_t loading=show_loading(selected_path);if(loading==PN_CANCELLED)return;
            if(loading==PN_OK)loading_shown=true;
            if(loading!=PN_OK)ESP_LOGW(TAG,"Opening feedback unavailable: %d",(int)loading);
            pn_status_t moved=pn_hot_session_take_opening(&hot_session,&sd_media,selected_path,selected_identified?&selected_expected:NULL,1,now_ms(),&foreground_open);
            if(moved==PN_OK)return;
        }
        pn_status_t taken=pn_hot_session_take_prepared(&hot_session,&sd_media,selected_path,selected_format,selected_identified?&selected_expected:NULL,1,now_ms(),&reader,&epub);
        if(taken==PN_OK){ESP_LOGI(TAG,"Prepared book take=%zu",hot_session.takes);reader_open_result(first_page_or_index());return;}
        if(taken==PN_CANCELLED)return;
        atomic_store(&reading_presentation,true);
        pn_status_t resumed=(index_wait || pending_highlight_jump_id)?PN_EMPTY:pn_hot_session_resume(&hot_session,&sd_media,selected_path,selected_format,selected_identified?&selected_expected:NULL,1,now_ms(),&reader,&epub,first_reader_present,NULL);
        atomic_store(&reading_presentation,false);
        if(resumed==PN_OK){reader_open_result(PN_OK);ESP_LOGI(TAG,"Hot book hit=%zu",hot_session.hits);return;}
        if(resumed==PN_CANCELLED)return;
        if(resumed!=PN_EMPTY && resumed!=PN_STALE_JOB && resumed!=PN_STALE_MEDIA){message("显示失败","保留阅读会话\n请重试打开");return;}
    }
    if(*selected_path && !loading_shown && !sd_media.available){
        pn_status_t feedback=show_loading_resident();if(feedback==PN_CANCELLED)return;
    }
    // 另一册保留对象可能需同步收口；先显示新选择的固定封面，不在反馈前释放冻结页。/ Another retained book may need synchronous saving: show the newly selected fixed cover before releasing its frozen page.
    if(*selected_path && pn_book_is_archive(selected_format) && !loading_shown && !hot_session.prepared && (hot_session.epub.impl || hot_session.txt.impl)){
        pn_status_t feedback=show_loading(selected_path);if(feedback==PN_CANCELLED)return;if(feedback==PN_OK)loading_shown=true;
    }
    bool had_loading=loading_shown;uint64_t saved_hl=pending_highlight_jump_id;
    // 旧会话退出不应丢弃本次请求已经显示的预览。/ Preserve this request’s displayed preview when closing the previous session.
    pn_opening_view_t saved_view=opening_view;opening_view=(pn_opening_view_t){0};
    if(!stop_reader()){pn_opening_view_close(&saved_view);return;}
    opening_view=saved_view;
    loading_shown=had_loading;pending_highlight_jump_id=saved_hl;
    // 旧任务清理已归还控制门；同一次新开书请求重新持有，直到完成或取消。/ Cleanup returned the old gate; the new opening request owns it again until completion or cancellation.
    if(*selected_path)opening_controls(true);
    if(*selected_path && !loading_shown && !sd_media.available){
        pn_status_t feedback=show_loading_resident();if(feedback==PN_CANCELLED)return;
    }
    if(!data_ready){if(!boot_data_tried)data_ready=mount_data();boot_data_tried=false;if(!data_ready){message("内部存储不可用","保留数据，未格式化\n请先初始化数据分区");return;}}
    if(!shelf_prefs_loaded && pn_settings_load_shelf(&data_media,"/data/progress",&shelf_prefs)==PN_OK)shelf_prefs_loaded=true;
    if(!input_flags_loaded && pn_settings_load_flags(&data_media,"/data/progress",&input_flags)==PN_OK){input_flags_loaded=true;sync_mgmt_refresh_limit(input_flags);}
    if(!vertical_turn_loaded && pn_settings_load_vertical_turn(&data_media,"/data/progress",&vertical_turn)==PN_OK)vertical_turn_loaded=true;
    if(!auto_lock_loaded && pn_settings_load_auto_lock(&data_media,"/data/progress",&auto_lock_minutes)==PN_OK)auto_lock_loaded=true;
    if(!status_bar_loaded && pn_settings_load_status_bar(&data_media,"/data/progress",&status_bar_prefs)==PN_OK){status_bar_loaded=true;pn_status_bar_set_active(&status_bar_prefs);}
    if(!gesture_prefs_loaded && pn_settings_load_gestures(&data_media,"/data/progress",&gesture_prefs)==PN_OK){gesture_prefs_loaded=true;pn_device_async_gestures(&async_port,&gesture_prefs);}
    if(!index_wait_loaded && pn_settings_load_index(&data_media,"/data/progress",&index_wait)==PN_OK)index_wait_loaded=true;
    bool waiting=sd_recovery.pending;pn_status_t recovered=pn_device_sd_prepare(&sd_recovery,&sd_media,now_ms());
    if(recovered!=PN_OK){
        if(recovered==PN_BUSY && sd_recovery.pending && *selected_path && !loading_shown){
            opening_mount=true;pn_status_t feedback=show_loading_resident();
            if(feedback==PN_CANCELLED){reader_open_result(feedback);return;}
            if(!loading_shown)opening_mount=false;
        }
        if(recovered==PN_BUSY && sd_recovery.pending && loading_shown){opening_mount=true;return;}
        if(recovered==PN_BUSY){if(!waiting)message(sd_recovery.pending?"正在读取TF卡":"卡仍被占用",sd_recovery.pending?"请稍后\n未格式化":"等待旧文件关闭后重试");}
        else if(recovered==PN_STALE_MEDIA)message("请插入TF卡","书籍放 piconano/books\n字体放 piconano/fonts");
        else{ESP_LOGW(TAG,"TF prepare failed: %d",(int)recovered);message("TF卡不可用","未格式化\n检查卡后重试");}
        return;
    }
    if(!sd_media.available){pn_status_t s=pn_media_attach(&sd_media,card_instance++);if(s!=PN_OK){message("卡仍被占用","等待旧文件关闭后重试");return;}}
    if(!*selected_path){system_font_ready();show_shelf("",false);return;}
    scan_dirs_ensure();
    // 缺失或非法路径的书只退回可操作书库，不反复进入重试错误页；持久记录保留。/ Missing books or disallowed paths return to a usable library without an error loop; durable records stay intact.
    const char *prefix=PN_SD_MOUNT "/" PN_SD_BOOKS "/";struct stat selected_info;
    bool path_ok=!strncmp(selected_path,prefix,strlen(prefix)) || pn_scan_dirs_path_allowed(PN_SCAN_CAT_BOOKS,selected_path);
    if(!path_ok || stat(selected_path,&selected_info) || !S_ISREG(selected_info.st_mode)){
        ESP_LOGW(TAG,"Selected book unavailable; returning to canonical library");selected_path[0]=0;selected_identified=false;home_mode=false;show_shelf("",false);return;
    }
    const char *font=NULL;
    if(opening_handoff()!=PN_OK)return;
    bool need_loading=!loading_shown && pn_reader_loading_needed(selected_format==PN_BOOK_TXT,(uint64_t)selected_info.st_size);
    if(pn_book_is_archive(selected_format)){
        // 先建开书任务再显示加载页，扫描期间即推进；完成结果由tick_opening消费。/ Create the opening job before the loading page so it advances during the scan; tick_opening consumes a finished result.
        // 读过的EPUB同样跳过首屏前整书摘要，阅读空闲时后台复核。/ Previously read EPUBs also skip the pre-screen whole-book hash and verify in the background while idle.
        bool fast=selected_identified && selected_size && strcmp(trust_failed_path,selected_path);
        const char *archive_state="/data/progress";
#if PN_DEVICE_TEST_CONSOLE
        if(isolated && fresh_next){
            fresh_next=false;fresh_active=true;fast=false;selected_identified=false;archive_state=NULL;
            ESP_LOGI(TAG,"Isolated archive open without persistent state");
        }
#endif
        pn_status_t status=fast?pn_epub_app_open_job_begin_trusted(&foreground_open,&pool,&sd_media,selected_path,font,"/data/progress",PN_STYLE_DEFAULT_PIXELS,now_ms(),&selected_expected,selected_size)
            :pn_epub_app_open_job_begin(&foreground_open,&pool,&sd_media,selected_path,font,archive_state,PN_STYLE_DEFAULT_PIXELS,now_ms());if(status!=PN_OK){reader_open_result(status);return;}
#if PN_DEVICE_TEST_CONSOLE
        if(cold_proof_next && selected_format==PN_BOOK_EPUB){
            cold_proof_next=false;
            ESP_LOGI(TAG,"Source proof miss injected=%d",pn_epub_diag_cold_source(&foreground_open));
        }
#endif
        if(!pending_highlight_jump_id)pn_epub_app_defer_identity(&foreground_open);
        opening_overlap_result=PN_BUSY;loading_layout_ready=false;
        // 第一轮耗时步骤之前提交反馈；字体已就绪时复用完整扫描重叠，否则只推进来源。/ Submit feedback before expensive steps; reuse full scan overlap when fonts are ready, otherwise advance sources only.
        if(need_loading){
            bool ready=pn_font_system_available();opening_overlap=true;opening_sources_only=!ready;pn_status_t loading=ready?show_loading(selected_path):show_loading_resident();opening_overlap=opening_sources_only=false;
            if(loading==PN_CANCELLED){reader_open_result(loading);return;}
            if(loading==PN_OK)loading_shown=true;
        }
        system_font_ready();
        if(opening_overlap_result!=PN_BUSY){if(opening_overlap_result!=PN_OK)reader_open_result(opening_overlap_result);return;}
        if(need_loading && !loading_shown && pn_epub_app_open_job_feedback_due(&foreground_open)){loading_shown=true;opening_overlap=true;pn_status_t loading=show_loading(selected_path);opening_overlap=false;if(loading!=PN_OK && loading!=PN_CANCELLED)ESP_LOGW(TAG,"Opening feedback unavailable: %d",(int)loading);}
        return;}
    if(need_loading && !pn_font_system_available()){pn_status_t feedback=show_loading_resident();if(feedback==PN_CANCELLED){reader_open_result(feedback);return;}}
    system_font_ready();
    pn_status_t loading=need_loading && !loading_shown?show_loading(selected_path):PN_OK;
    if(loading==PN_CANCELLED)return;
    if(loading!=PN_OK)ESP_LOGW(TAG,"Opening feedback unavailable: %d",(int)loading);
    uint64_t opened_at=now_ms();(void)opened_at;
    // TXT按持久续读位置选择验证时机。/ The TXT reader selects verification timing from durable progress.
    bool fast=selected_identified && selected_size && strcmp(trust_failed_path,selected_path);
    pn_status_t status=fast?pn_reader_app_open_trusted(&reader,&pool,&sd_media,selected_path,font,"/data/progress",PN_STYLE_DEFAULT_PIXELS,now_ms(),&selected_expected,selected_size)
        :pn_reader_app_open_on_media(&reader,&pool,&sd_media,selected_path,font,"/data/progress",PN_STYLE_DEFAULT_PIXELS,now_ms());
    if(fast && status==PN_STALE_JOB){
        pn_identity_cache_forget(&identity_cache,selected_path);
        snprintf(trust_failed_path,sizeof trust_failed_path,"%s",selected_path);
    }
    ESP_LOGI(TAG,"Book prepare format=%u status=%d elapsed=%llu ms",(unsigned)selected_format,(int)status,(unsigned long long)(now_ms()-opened_at));
    if(status==PN_OK && selected_identified){pn_book_id_t actual;status=epub.impl?pn_epub_app_identity(&epub,&actual):pn_reader_app_identity(&reader,&actual);if(status==PN_OK && memcmp(actual.sha256,selected_expected.sha256,32))status=PN_STALE_JOB;}
    if(status==PN_OK)status=first_page_or_index();
    reader_open_result(status);
}
/// 封面/索引之后才准备继续阅读；不显示、不改选书或记录，每次输入安静周期至多一次。/ Prepare Continue only after covers/indexing; no display, selection or record changes, at most once per quiet-input activity.
static bool tick_prepare_book(uint64_t now){
    if(!home_mode || !shelf_draw_valid || !panel_known || !shelf_covers || !shelf_covers->has_last || !shelf_covers->last.identified || (shelf_covers->last.format!=PN_BOOK_TXT && !pn_book_is_archive(shelf_covers->last.format)) || !data_ready || !sd_media.available || reader_active() || now<last_input || now-last_input<1500 || pn_cover_work_pending(&cover_work) || pn_shelf_covers_pending(shelf_covers,shelf_page))return false;
    if(deep_txt_preview(&shelf_covers->last))return false;
    if(pn_hot_session_source_pending(&hot_session)){
        pn_device_power_busy(PN_POWER_PRODUCT,true);pn_status_t s=pn_hot_session_source_step(&hot_session,now);(void)s;
        if(s!=PN_BUSY)ESP_LOGI(TAG,"Idle book prepare status=%d ready=%u",(int)s,(unsigned)hot_session.prepared);
        return true;
    }
    if(scene_errors)return false;
    if(pn_hot_session_layout_pending(&hot_session)){
        pn_device_power_busy(PN_POWER_PRODUCT,true);pn_status_t s=pn_hot_session_layout(&hot_session,now);(void)s;ESP_LOGI(TAG,"Idle book layout status=%d",(int)s);return true;
    }
    if(pn_hot_session_paint_pending(&hot_session)){
        pn_device_power_busy(PN_POWER_PRODUCT,true);(void)pn_hot_session_paint(&hot_session,now,8);return true;
    }
    if(hot_session.tried && hot_session.activity==last_input && hot_session.attempt_epoch==sd_media.epoch && hot_session.attempt_policy==1)return false;
    bool attempted=!hot_session.txt.impl && !hot_session.epub.impl && pn_pool_available(&pool)>=PN_HOT_PREPARE_HEADROOM;
    if(attempted && shelf_covers->last.format==PN_BOOK_EPUB &&
       !pn_source_blocks_hint(pn_page_index_tf_directory(),"/data/progress",&shelf_covers->last.expected)){
        hot_session.tried=true;hot_session.activity=last_input;hot_session.attempt_epoch=sd_media.epoch;hot_session.attempt_policy=1;
        return false;
    }
    if(attempted)pn_device_power_busy(PN_POWER_PRODUCT,true);
    pn_status_t status=pn_hot_session_prepare_step(&hot_session,&pool,&sd_media,&shelf_covers->last,NULL,"/data/progress",PN_STYLE_DEFAULT_PIXELS,1,now,last_input);
    (void)status;
    if(attempted)ESP_LOGI(TAG,"Idle book prepare status=%d ready=%u",(int)status,(unsigned)hot_session.prepared);
    return attempted;
}
/// 离开阅读后的进度与页码索引在首页首显之后、输入安静800ms才写出，不挡退出反馈。/ Write the progress and page index left by the reader only after the home display and 800 ms of quiet input, never delaying exit feedback.
static bool tick_hot_deferred(uint64_t now){
    if(reader_active() || locked || now<last_input || now-last_input<800 || !pn_hot_session_deferred_pending(&hot_session))return false;
    pn_device_power_busy(PN_POWER_PRODUCT,true);pn_status_t s=pn_hot_session_deferred_idle(&hot_session,profile_clock,NULL);
    if(s!=PN_OK && s!=PN_BUSY && s!=PN_EMPTY && s!=PN_CANCELLED)ESP_LOGW(TAG,"Deferred progress/index write: %d",(int)s);
    return true;
}
/// 输入先消费，空闲到期只释放已保留会话；单次必要文件系统调用仍可能阻塞。/ Consume input first; idle expiry releases retained sessions only, while an individual mandatory filesystem call may still block.
static pn_status_t expire_hot_idle(uint64_t now,bool idle){
    if(!idle || touch_held || reader_active() || locked || opening || scoundrel.active || tsumego.active || klotski.active || xiangqi.active || nonogram.active || minesweeper.active || sokoban.active || sudoku.active || !shelf_mode || focus_page() || transfer.impl || usb.open || time_sync.impl || ota_busy() || wifi_probe.impl || now<last_input || now-last_input<1500u)return PN_EMPTY;
    if(!hot_session.media || hot_session.expire_failed || now<hot_session.at || now-hot_session.at<PN_HOT_SESSION_MS)return PN_EMPTY;
    pn_status_t s=pn_cancel_checkpoint();if(s!=PN_OK)return s;
    pn_device_power_busy(PN_POWER_PRODUCT,true);pn_profile_span_t span;pn_profile_begin(&span,&pool,"hot.expire");
    s=pn_hot_session_expire(&hot_session,now);pn_profile_end(&span,s);return s;
}
static bool tick_opening(void);
/// 普通打开和身份接管共用完成回执，包含加载扫描中已完成的任务。/ Normal opening and identity takeover share completion handling, including jobs completed during loading scans.
static void start_reader_finish(void){
    if(opening_mount && sd_recovery.pending)return;
    if(identity_takeover_active || index_gate)return;
    if(foreground_open.impl)return;
    if(!opening)loading_shown=false;
    if(opening && !foreground_open.impl){
        if(opening_overlap_result!=PN_BUSY)(void)tick_opening();
        else{covers_inactive=false;pn_opening_view_close(&opening_view);opening_controls(false);}
    }
}
static void start_reader(void){
    if(opening)return;
    home_banner_release();
    bool gate=*selected_path!=0 && !transfer.impl && !usb.open;
    opening_request_timed=gate && (pn_book_is_archive(selected_format) || selected_format==PN_BOOK_TXT);opening_requested_us=pn_profile_time();
    if(gate)opening_controls(true);
    start_reader_impl();
    start_reader_finish();
}
/// 前台开书每轮一步；任务/加载页不确认正文，完整成功后走原唯一首帧回执。/ One foreground opening step per tick; neither job nor loader confirms content, and full success uses the original sole first-page receipt.
static bool tick_opening(void){
    if(opening_mount)return false;
    if(index_gate){
        pn_book_index_state_t progress=opening_index;pn_status_t built;int64_t began=esp_timer_get_time();unsigned steps=0;
        do{built=epub.impl?pn_epub_app_index_step(&epub,&progress):pn_reader_app_index_step(&reader,&progress);
#if PN_DEVICE_TEST_CONSOLE
            if(!index_seen && progress.pages){index_seen=true;ESP_LOGI(TAG,"Whole-book index first-cursor t=%llu pages=%u section=%u",(unsigned long long)now_ms(),(unsigned)progress.pages,(unsigned)progress.section);}
#endif
            steps++;
        }while(built==PN_BUSY && steps<PN_BOOK_INDEX_STEP_MAX && esp_timer_get_time()-began<8000);
#if PN_DEVICE_TEST_CONSOLE
        uint64_t cost=(uint64_t)(esp_timer_get_time()-began);index_work_us+=cost;index_steps+=steps;index_batches++;if(cost>index_max_batch_us)index_max_batch_us=cost;
#endif
        if(built==PN_BUSY || built==PN_CANCELLED){if(progress.pages/PN_BOOK_INDEX_BATCH_PAGES!=opening_index.pages/PN_BOOK_INDEX_BATCH_PAGES && now_ms()>=index_progress_at && now_ms()-index_progress_at>=2000){opening_index=progress;index_progress_at=now_ms();(void)show_loading_phase(selected_path,0);}return true;}
#if PN_DEVICE_TEST_CONSOLE
        ESP_LOGI(TAG,"Whole-book index wait end t=%llu elapsed_ms=%llu status=%d pages=%u complete=%d",(unsigned long long)now_ms(),(unsigned long long)(now_ms()-index_started_at),(int)built,(unsigned)progress.pages,(int)progress.complete);
        ESP_LOGI(TAG,"Whole-book index batches=%llu steps=%llu work_us=%llu max_batch_us=%llu",(unsigned long long)index_batches,(unsigned long long)index_steps,(unsigned long long)index_work_us,(unsigned long long)index_max_batch_us);
        index_profile_flush();profile_io_flush();
#endif
        index_gate=false;if(built!=PN_OK)ESP_LOGW(TAG,"Whole-book index unavailable: %d; normal reading fallback",(int)built);
        reader_open_result(built==PN_STALE_MEDIA?built:first_open_or_highlight());start_reader_finish();return true;
    }
    if(identity_takeover_active)return tick_identity_takeover();
    // 扫描重叠中完成的任务已自行关闭，只留结果；仍须在此消费，否则开书门永不解除（加载页卡住）。
    // A job finished during scan overlap has closed itself, leaving only its result; it must still be consumed here or the opening gate never releases (stuck loading page).
    if(!foreground_open.impl && opening_overlap_result==PN_BUSY)return false;
    pn_status_t s=opening_overlap_result!=PN_BUSY?opening_overlap_result:pn_epub_app_open_job_advance(&foreground_open,&epub);opening_overlap_result=PN_BUSY;
    if(s==PN_BUSY || (s==PN_CANCELLED && pn_epub_app_open_job_pending(&foreground_open))){
        if(s==PN_BUSY && !loading_shown && pn_epub_app_open_job_feedback_due(&foreground_open)){
            loading_shown=true;opening_overlap=true;pn_status_t shown=show_loading(selected_path);opening_overlap=false;
            if(shown!=PN_OK && shown!=PN_CANCELLED)ESP_LOGW(TAG,"Opening feedback unavailable: %d",(int)shown);
        }
        return true;
    }
    if(s==PN_OK && pn_epub_app_provisional(&epub))selected_identified=false;
    if(s==PN_OK && selected_identified){
        pn_book_id_t actual;s=pn_epub_app_identity(&epub,&actual);
        if(s==PN_OK && memcmp(actual.sha256,selected_expected.sha256,32)){
            // 只接受已完成整源校验的显式重新导入；旧身份仍保留自己的阅读记录。/ Accept only explicit reimports with completed whole-source verification; old identities keep their own reading records.
            if(pn_epub_app_source_reimported(&epub)){selected_expected=actual;selected_size=0;}
            else s=PN_STALE_JOB;
        }
    }
    if(s==PN_OK && !index_wait && !pending_highlight_jump_id){
        // 完整来源复核可能较慢，先反馈；已验证快路先查包，真正未命中才补加载页。/ Give feedback before potentially slow source verification; otherwise probe the verified fast path first and show a loader on a real miss.
        if(!loading_shown && pn_epub_app_verify_pending(&epub)){loading_shown=true;s=show_loading(selected_path);}
        if(s==PN_OK){pn_status_t restored=pn_epub_app_prepare_resume_unshown(&epub);if(restored!=PN_OK && restored!=PN_EMPTY)s=restored;else if(restored==PN_EMPTY && !loading_shown){loading_shown=true;s=show_loading(selected_path);}}
    }
    if(s==PN_OK){pn_profile_span_t timing;pn_profile_begin(&timing,&pool,"epub.open.first-frame");s=first_page_or_index();pn_profile_end(&timing,s);}
    if(foreground_open.impl)(void)pn_epub_app_open_job_close(&foreground_open);
    reader_open_result(s);if(!index_gate)opening_controls(false);return true;
}
static void opening_cancel(int key){
    if(opening_request_timed){uint64_t end=pn_profile_time();pn_profile_observe(&pool,selected_format==PN_BOOK_TXT?"txt.open.request":"epub.open.request",PN_CANCELLED,end>=opening_requested_us?end-opening_requested_us:0,NULL);opening_request_timed=false;}
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);
    if(key==PN_KEY_2){home_mode=true;selected_path[0]=0;}
    if(stop_reader())show_shelf("",false);
    pn_cancel_leave(&shield);
}
/// 同一owner每轮只推进一个有工作类别，空类别只在8ms软预算内探测；底层IO可超预算并独立计时。
/// Advance one working category per owner tick; probe empty categories only within a soft 8 ms budget, measuring any over-budget underlying I/O separately.
static bool tick_shelf_background(uint64_t now){
    if(entertainment && !home_mode)return tick_hot_deferred(now);
    // 已显示页先于未来书籍/封面的提示IO；保持原800ms安静门及输入取消，不在退出/切书入口等待落盘。/ Give the displayed page priority over hint I/O for future books/covers; keep the original 800 ms quiet gate and input cancellation, without waiting in exit/switch entry points.
    if(pn_hot_session_checkpoint_pending(&hot_session) && tick_hot_deferred(now))return true;
    // 可见封面先于未来书的身份/续读预热；保留封面自己的输入安静门。/ Visible covers precede future-book verification/warming, retaining their input quiet gate.
    if(shelf_covers && shelf_page && pn_shelf_covers_pending(shelf_covers,shelf_page) && tick_covers())return true;
    static unsigned cursor;int64_t started=esp_timer_get_time();
    for(unsigned probe=0;probe<4;probe++){
        if(pn_cancel_checkpoint()!=PN_OK)return false;
        unsigned slot=cursor++%4u;bool worked=false;pn_profile_span_t timing;
        static const char *const names[]={"idle.identity","idle.covers","idle.prepare","idle.catalog"};pn_profile_begin(&timing,&pool,names[slot]);
        if(slot==0)worked=tick_identity(now);
        else if(slot==1)worked=tick_covers();
        else if(slot==2){worked=tick_hot_deferred(now);if(!worked && esp_timer_get_time()-started<8000)worked=tick_prepare_book(now);}
        else if(now>=last_input && now-last_input>=800)worked=catalog_build_idle()==PN_OK;
        pn_profile_end(&timing,worked?PN_OK:PN_EMPTY);
        if(worked)return true;
        // 超预算只结束本轮探测；EMPTY不能重置空闲降频计数或持续持满频锁。/ Exceeding the budget ends this probe round only; EMPTY must not reset idle counting or sustain the max-frequency lock.
        if(esp_timer_get_time()-started>=8000)return false;
    }
    return false;
}
/// 预热/校验立即轮转；可选落盘等5秒安静，避免卷容量遍历和同步阻塞连续翻页；退出保存另有屏障。/ Rotate warming/verification immediately; wait five quiet seconds before optional writes so volume scans/sync do not block rapid turns; exit saves use a separate barrier.
static pn_status_t verify_reading_source(void){
    bool pending=pn_epub_app_provisional(&epub);
    pn_status_t s=pn_epub_app_verify_step(&epub);
    if(pending && s==PN_OK && !pn_epub_app_provisional(&epub)){
        uint64_t size;int64_t mtime;pn_book_id_t id;
        if(pn_epub_app_identity(&epub,&id)==PN_OK && pn_identity_cache_stat(selected_path,&size,&mtime)){
            identity_cache_ready();
            if(identity_cache_loaded){pn_identity_cache_put(&identity_cache,selected_path,size,mtime,&id);identity_cache_store();}
        }
    }
    return s;
}
static bool tick_reader_background(uint64_t now){
    if(reader_turn_pending){pn_status_t status=active_step(PN_APP_NEXT,now);if(status!=PN_BUSY)report_reader_result(status);return true;}
    // 先预排邻页，再用空闲轮补章页码。/ Prepare the adjacent page before spending idle rounds counting the chapter.
    static unsigned neighbor_rounds;
    bool preparing_neighbor=epub.impl?pn_epub_app_prefetch_pending(&epub):pn_reader_app_warm_pending(&reader);
    // 慢页或可选缓存不足时仍让章页计算取得一个轮次。/ Guarantee chapter work a turn even on slow or memory-constrained pages.
    if(!preparing_neighbor || ++neighbor_rounds>=8u){
        neighbor_rounds=0;
        pn_status_t numbering=epub.impl?pn_epub_app_chapter_tick(&epub,present,NULL):pn_reader_app_chapter_tick(&reader,present,NULL);
        if(numbering==PN_BUSY || numbering==PN_OK)return true;
    }
    static unsigned cursor;int64_t started=esp_timer_get_time();
    bool quiet=now>=last_input && now-last_input>=5000u;
    // 正在准备邻页时，四轮中先给三轮预排；剩余轮继续校验与落盘。
    // Give a pending neighbor first choice in three of four rounds while allowing verification and writes to advance.
    static unsigned prefetch_round;
    bool verifying=epub.impl?(pn_epub_app_verify_pending(&epub) || pn_epub_app_font_recovery_pending(&epub)):pn_reader_app_verify_pending(&reader);
    bool prefer=preparing_neighbor && !verifying && (++prefetch_round%4u)!=0;
    for(unsigned probe=0;probe<5;probe++){
        if(pn_cancel_checkpoint()!=PN_OK)return false;
        unsigned slot=prefer && !probe?0:cursor++%5u;pn_status_t s=PN_EMPTY;bool advanced=false;pn_profile_span_t timing;
        if(!probe && quiet && epub.impl && pn_epub_app_recent_due(&epub,now_ms()))slot=3;
        pn_profile_begin(&timing,&pool,slot==0?"idle.prefetch":slot==1?"idle.semantic":slot==2?"idle.verify":slot==3?"idle.recent":"idle.index");
        if(slot==0){
            // 空闲预排也合并廉价小步，验证/近期任务仍按原轮转；不改变扫描期预算。/ Batch cheap idle steps while preserving verification/recent rotation and the scan-time budget.
            uint64_t batch_started=now_ms();unsigned steps=0;reader_prefetch_batch=true;
            do{s=epub.impl?pn_epub_app_prefetch(&epub):pn_reader_app_prefetch(&reader);advanced|=s==PN_OK || s==PN_BUSY;}
            while(epub.impl && s==PN_OK && ++steps<32u && now_ms()-batch_started<8u);
            reader_prefetch_batch=false;
        }
        // 已开始的落盘须能收口，避免其借用与预排优先级互等。/ Let an existing write finish so its borrow cannot deadlock with prefetch priority.
        else if(slot==1 && (quiet || (epub.impl?pn_epub_app_resume_cache_pending(&epub):pn_reader_app_resume_cache_pending(&reader)) || (epub.impl && pn_epub_app_cache_pending(&epub)))){
            unsigned steps=0;int64_t began=esp_timer_get_time();
            do{s=epub.impl?pn_epub_app_resume_cache_idle(&epub):pn_reader_app_resume_cache_idle(&reader);advanced|=s==PN_OK || s==PN_BUSY;}
            while(s==PN_BUSY && ++steps<32u && esp_timer_get_time()-began<8000);
            if(s==PN_EMPTY && epub.impl && (pn_epub_app_cache_pending(&epub) || !pn_epub_app_prefetch_pending(&epub)))s=pn_epub_app_cache_idle(&epub,now_ms());
        }
        else if(slot==2 && now>=last_input && now-last_input>=300 && ((reader.impl && pn_reader_app_verify_pending(&reader)) || (epub.impl && (pn_epub_app_verify_pending(&epub) || pn_epub_app_font_recovery_pending(&epub))))){
            s=epub.impl?verify_reading_source():pn_reader_app_verify_step(&reader);
            if(epub.impl && pn_epub_app_font_recovery_pending(&epub)){
                pn_status_t repainted=active_step(PN_APP_OPEN,now_ms());report_reader_result(repainted);
            }else if(s==PN_OK)ESP_LOGI(TAG,"Fast-open verification complete");
            else if(s==PN_STALE_JOB || s==PN_CORRUPT){
                ESP_LOGW(TAG,"Fast-open verification failed: %d; reopening fully",(int)s);
                snprintf(trust_failed_path,sizeof trust_failed_path,"%s",selected_path);pn_identity_cache_forget(&identity_cache,selected_path);if(stop_reader())start_reader();
            }else if(s!=PN_BUSY && s!=PN_CANCELLED)ESP_LOGW(TAG,"Fast-open verification stopped: %d",(int)s);
        }
        if(slot==4 && quiet && !(epub.impl && pn_epub_app_bootstrap_pending(&epub)) && !(epub.impl?pn_epub_app_resume_cache_pending(&epub):pn_reader_app_resume_cache_pending(&reader)) && !(epub.impl?pn_epub_app_prefetch_pending(&epub):pn_reader_app_warm_pending(&reader)) && (epub.impl?pn_epub_app_index_pending(&epub):pn_reader_app_index_pending(&reader))){
            pn_book_index_state_t progress;unsigned steps=0;int64_t began=esp_timer_get_time();do{s=epub.impl?pn_epub_app_index_step(&epub,&progress):pn_reader_app_index_step(&reader,&progress);}while(s==PN_BUSY && ++steps<PN_BOOK_INDEX_STEP_MAX && esp_timer_get_time()-began<8000);if(s==PN_OK)ESP_LOGI(TAG,"Whole-book index complete: %u pages",(unsigned)progress.pages);
#if PN_DEVICE_TEST_CONSOLE
            if(s!=PN_BUSY && s!=PN_CANCELLED)index_profile_flush();
#endif
        }
        if(slot==3 && quiet && pn_cancel_checkpoint()==PN_OK && (epub.impl?pn_epub_app_recent_due(&epub,now_ms()):!pn_reader_app_warm_pending(&reader)))s=epub.impl?pn_epub_app_recent_idle(&epub,now_ms()):pn_reader_app_recent_idle(&reader,now_ms());
        pn_profile_end(&timing,s);
        // 合批内已推进仍算工作；纯空轮超预算只让出，不阻止空闲降频。/ Progress earlier in a batch remains work; a purely empty over-budget probe only yields, without blocking idle frequency.
        if(opening || advanced || s==PN_OK || s==PN_BUSY || s==PN_CANCELLED)return true;
        if(esp_timer_get_time()-started>=8000)return false;
    }
    return false;
}
/// 挂载完成后继续原请求，失败保留重试入口；不在轮询中重新发起挂载。/ Continue the original request after mounting, keep Retry on failure, and never restart a mount from polling.
static void tick_sd_recovery(uint64_t now){
    pn_status_t status=pn_device_sd_poll(&sd_recovery,now);
    if(status==PN_BUSY || status==PN_EMPTY)return;
    bool retained=opening_mount;opening_mount=false;
    if(status==PN_OK){ESP_LOGI(TAG,"TF remount complete; resuming request");if(retained){start_reader_impl();start_reader_finish();}else start_reader();}
    else{
        if(retained){
            if(opening_request_timed){uint64_t end=pn_profile_time();pn_profile_observe(&pool,selected_format==PN_BOOK_TXT?"txt.open.request":"epub.open.request",status,end>=opening_requested_us?end-opening_requested_us:0,NULL);opening_request_timed=false;}
            (void)opening_abort();pn_opening_view_close(&opening_view);
        }
        if(status==PN_STALE_MEDIA)message("请插入TF卡","插卡后点下方重试");
        else{ESP_LOGW(TAG,"TF recovery failed: %d",(int)status);message("TF卡不可用","未格式化\n检查卡后重试");}
    }
}
/// 读取已保存网络（含口令），调用方用后清零。/ Read the saved network including its password; callers wipe it after use.
static pn_status_t load_network(pn_network_credentials_t *out){
    if(!data_ready)data_ready=mount_data();
    if(!data_ready)return PN_IO;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(&data_media,PN_MEDIA_READ,&lease);if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;status=pn_network_files(&files,&data_media,&lease,"/data/progress",&io);
    if(status==PN_OK)status=pn_network_load(&io,out);
    (void)pn_media_release(&data_media,&lease);return status;
}
/// 对时只借用无线；打开时复制凭据，所有长网络等待由poll推进。 / Time sync borrows only radio; opening copies credentials and polls advance all long network waits.
static void begin_time_sync(void){
    if(time_sync.impl || ota.impl || wifi_probe.impl || transfer.impl || online_assets.impl || usb.open)return;
    pn_network_credentials_t credentials={0};pn_status_t status=load_network(&credentials);
    if(status==PN_OK && !credentials.ssid[0])status=PN_EMPTY;
    pn_device_wifi_config_t config={.mode=PN_WIFI_STA};
    if(status==PN_OK){memcpy(config.ssid,credentials.ssid,sizeof config.ssid);memcpy(config.password,credentials.password,sizeof config.password);status=pn_device_time_open(&time_sync,&config);}
    pn_network_wipe(&credentials);volatile unsigned char *bytes=(volatile unsigned char *)&config;for(size_t i=0;i<sizeof config;i++)bytes[i]=0;
    snprintf(time_notice,sizeof time_notice,"%s",status==PN_OK?"正在连接家庭WiFi…":status==PN_EMPTY?"请先保存家庭WiFi":"对时未开始，稍后重试");time_poll_at=0;update_time_ui(true);
}
/// Flash任务及无线尚未收口时冻结推屏，避免与EPD争用；取消也必须等退出。/ Freeze presentation until flash work and radio cleanup finish, including cancellation, to avoid EPD contention.
static bool ota_display_frozen(void){
    pn_device_ota_state_t state={0};return ota.impl && (pn_device_ota_state(&ota,&state)!=PN_OK || (state.total && !state.radio_released));
}
/// 升级快照只供同源UI绘制；长网络和Flash操作不进入render。 / Update snapshots only feed the shared UI; render never performs network/flash work.
static void update_ota_ui(bool paint){
    pn_device_ota_state_t state={0};if(ota.impl)(void)pn_device_ota_state(&ota,&state);
    pn_settings_update_t value={.available=pn_device_ota_configured() && *saved_network && clock_known};
    if(ota.impl){value.running=!state.radio_released;value.install=state.phase==PN_DEVICE_OTA_AVAILABLE;value.reboot=state.phase==PN_DEVICE_OTA_READY;value.determinate=state.phase==PN_DEVICE_OTA_DOWNLOADING && state.total;memcpy(value.version,state.version,sizeof value.version);if(state.total)value.percent=(unsigned)((uint64_t)state.bytes*100u/state.total);}
    const char *text=*ota_notice?ota_notice:!pn_device_ota_configured()?"此固件尚未配置正式更新公钥及回滚能力。":!*saved_network?"请先在设置的“WiFi 网络”中保存家庭 WiFi。":!clock_known?"请先联网校时，以验证 HTTPS 证书。":"从 Gitee 检查经过签名校验的正式更新。";
    snprintf(value.message,sizeof value.message,"%s",text);pn_settings_ui_set_update(&settings_ui,&value);
    if(paint && !ota_display_frozen() && settings_ui.impl && pn_settings_ui_showing_update(&settings_ui))(void)pn_settings_ui_present(&settings_ui,present,NULL);
}
static void update_command(int command){
    if(command==PN_SETUI_UPDATE_CANCEL){(void)pn_device_ota_stop(&ota);snprintf(ota_notice,sizeof ota_notice,"正在结束升级，等待网络与写入任务退出…");update_ota_ui(true);return;}
    if(command==PN_SETUI_UPDATE_REBOOT){
        if(!pn_device_battery_allows_ota(pn_device_battery_sample())){snprintf(ota_notice,sizeof ota_notice,"请充电至至少 30%% 后再完成升级。");update_ota_ui(true);return;}
        pn_status_t status=pn_device_ota_commit(&ota);
        if(status==PN_OK){
#ifdef ESP_PLATFORM
            esp_restart();
#endif
        }else{ota_commit_failed=true;snprintf(ota_notice,sizeof ota_notice,"升级收尾失败，请重启核对版本，必要时使用 USB 恢复。");update_ota_ui(true);}return;
    }
    if(time_sync.impl || wifi_probe.impl || transfer.impl || online_assets.impl || usb.open){snprintf(ota_notice,sizeof ota_notice,"请先结束传书、在线下载或对时，再检查更新。");update_ota_ui(true);return;}
    if(!pn_device_ota_configured() || !clock_known)return;
    if(command==PN_SETUI_UPDATE_CHECK){
        ota_commit_failed=false;
        if(ota.impl || !leave_reader())return;
        if(pn_hot_session_drop(&hot_session)!=PN_OK){snprintf(ota_notice,sizeof ota_notice,"阅读保存尚未完成，请稍后重试。");update_ota_ui(true);return;}
    }
    pn_network_credentials_t credentials={0};pn_status_t status=load_network(&credentials);pn_device_wifi_config_t config={.mode=PN_WIFI_STA};
    if(status==PN_OK && credentials.ssid[0]){memcpy(config.ssid,credentials.ssid,sizeof config.ssid);memcpy(config.password,credentials.password,sizeof config.password);
#ifdef ESP_PLATFORM
        struct timeval now={.tv_sec=(time_t)((uint64_t)clock_base_sec+(now_ms()-clock_base_ms)/1000u)};
        if(settimeofday(&now,NULL)!=0)status=PN_IO;
#endif
        // 写入任务启动前确认静态提示，不在擦写中播放动画或刷新进度。/ Confirm static feedback before starting writes; never animate or redraw progress during flash operations.
        if(status==PN_OK && command==PN_SETUI_UPDATE_INSTALL && pn_device_battery_allows_ota(pn_device_battery_sample())){
            pn_settings_update_t busy={.running=true};snprintf(busy.message,sizeof busy.message,"正在下载、写入并完整校验固件。期间屏幕保持此画面，请保持供电；取消需等待任务退出。");
            pn_settings_ui_set_update(&settings_ui,&busy);status=pn_settings_ui_present(&settings_ui,present,NULL);
        }
        if(status==PN_OK && command==PN_SETUI_UPDATE_INSTALL)status=pn_device_ota_install(&ota,&config,pn_device_battery_allows_ota(pn_device_battery_sample()));
        else if(status==PN_OK){
            if(!pn_scene_grant(&pool,&wireless_grant,0,256u*1024u,256u*1024u))status=PN_NO_MEMORY;
            else{
                ota.budget=wireless_grant.bytes;status=pn_device_ota_open(&ota,&config);
                if(status!=PN_OK){(void)pn_pool_return(&pool,&wireless_grant);ota.budget=0;}
            }
        }
    }else if(status==PN_OK)status=PN_EMPTY;
    pn_network_wipe(&credentials);volatile uint8_t *bytes=(volatile uint8_t *)&config;for(size_t i=0;i<sizeof config;i++)bytes[i]=0;
    snprintf(ota_notice,sizeof ota_notice,"%s",status==PN_OK?"正在连接家庭 WiFi…":status==PN_BUSY?"请充电至至少 30%，并等待其他操作完成。":"更新未开始，请检查已保存的 WiFi 和设备时间。");ota_poll_at=0;update_ota_ui(true);
}
static void tick_ota(uint64_t now){
    if(!ota.impl || (ota_poll_at && now<ota_poll_at))return;
    ota_poll_at=now+100;
    pn_device_ota_state_t before={0},state={0};(void)pn_device_ota_state(&ota,&before);(void)pn_device_ota_poll(&ota);(void)pn_device_ota_state(&ota,&state);
    static unsigned last_percent;unsigned percent=state.total?(unsigned)((uint64_t)state.bytes*100u/state.total):0;
    bool changed=state.phase!=before.phase || (percent/10!=last_percent/10);
    if(changed){
        last_percent=percent;
        if(state.phase==PN_DEVICE_OTA_CHECKING)snprintf(ota_notice,sizeof ota_notice,"正在读取 Gitee 更新及签名清单…");
        else if(state.phase==PN_DEVICE_OTA_DOWNLOADING)snprintf(ota_notice,sizeof ota_notice,"正在下载、写入并验证固件：%u%%",percent);
        else if(state.phase==PN_DEVICE_OTA_AVAILABLE)snprintf(ota_notice,sizeof ota_notice,"更新清单与兼容检查通过。确认后下载并安装。");
        else if(state.phase==PN_DEVICE_OTA_READY)snprintf(ota_notice,sizeof ota_notice,"固件与 Flash 读回校验通过。确认重启完成升级。");
        else if(state.phase==PN_DEVICE_OTA_STOPPING)snprintf(ota_notice,sizeof ota_notice,"正在停止网络与升级任务…");
    }
    if(state.phase==PN_DEVICE_OTA_ERROR && state.radio_released){
        pn_status_t error=state.error;if(pn_device_ota_close(&ota)!=PN_OK || !pn_pool_return(&pool,&wireless_grant))return;
        ota.budget=0;
        snprintf(ota_notice,sizeof ota_notice,"%s",ota_commit_failed?"升级收尾失败，请重启核对版本，必要时使用 USB 恢复。":error==PN_EMPTY?"当前发行版暂无可用的 OTA 更新。":error==PN_UNSUPPORTED?"此设备需要先通过 USB 安装兼容版本。":error==PN_CANCELLED?"已取消升级，原版本继续使用。":error==PN_CORRUPT?"固件校验失败，原版本继续使用。":"网络或安装失败，原版本继续使用，可稍后重试。");ota_commit_failed=false;update_ota_ui(true);
        if(ota_lock_pending){ota_lock_pending=false;if(prepare_lock())lock_and_sleep("");}
    }else if(changed || (!before.radio_released && state.radio_released))update_ota_ui(true);
}
/// 设置页回执取消后仅在空闲重试最新快照，不覆盖锁屏或子页面。 / Retry the latest settings snapshot only when idle, never over a lock or child page.
static void retry_settings_ui(uint64_t now,uint64_t *last_retry){
    if(!settings_ui.impl || !settings_ui.active || settings_ui.presented || ota_display_frozen() || locked || opening || wallpaper_ui.impl || font_manage.impl || transfer.impl || usb.open || now-*last_retry<1000 || pn_cancel_checkpoint()!=PN_OK)return;
    *last_retry=now;(void)pn_settings_ui_present(&settings_ui,present,NULL);
}
/// 无线或写入仍在进行；AVAILABLE/READY只等用户确认，不阻止锁屏或休眠。
/// Radio or writes still running; AVAILABLE/READY merely await confirmation and never block locking or sleep.
static bool ota_busy(void){pn_device_ota_state_t state={0};return ota.impl && (pn_device_ota_state(&ota,&state)!=PN_OK || !state.radio_released);}
static void refresh_network_name(void);
/// 设置页请求测试候选凭据；只借用无线，结果交回设置页决定是否保存。/ Settings ask to test candidate credentials; borrow only the radio and hand the result back to settings to decide on saving.
static void begin_wifi_probe(bool scan){
    pn_status_t status=PN_BUSY;
    if(!wifi_probe.impl && !time_sync.impl && !ota.impl && !transfer.impl && !online_assets.impl && !usb.open){
        pn_network_credentials_t c={0};pn_device_wifi_config_t config={.mode=scan?PN_WIFI_SCAN:PN_WIFI_STA};status=scan?PN_OK:pn_settings_ui_wifi_candidate(&settings_ui,&c);
        if(status==PN_OK){memcpy(config.ssid,c.ssid,sizeof config.ssid);memcpy(config.password,c.password,sizeof config.password);status=pn_device_wifi_probe_open(&wifi_probe,&config);}
        pn_network_wipe(&c);volatile uint8_t *bytes=(volatile uint8_t *)&config;for(size_t i=0;i<sizeof config;i++)bytes[i]=0;
        if(status==PN_OK){probe_scan=scan;probe_poll_at=0;return;}
    }
    if(scan)(void)pn_settings_ui_scan_result(&settings_ui,status,NULL,present,NULL);
    else (void)pn_settings_ui_wifi_result(&settings_ui,status,present,NULL);
}
static void tick_wifi_probe(uint64_t now){
    if(!wifi_probe.impl || (probe_poll_at && now<probe_poll_at))return;
    probe_poll_at=now+100;
    // 设置页已关闭（如中间键回书）即取消，结果丢弃不保存。/ If settings closed (e.g. the middle key resumed the book), cancel and drop the result unsaved.
    if(!settings_ui.impl)(void)pn_device_wifi_probe_stop(&wifi_probe);
    (void)pn_device_wifi_probe_poll(&wifi_probe,now);
    pn_device_wifi_probe_state_t state={0};
    if(pn_device_wifi_probe_state(&wifi_probe,&state)!=PN_OK || !state.released || pn_device_wifi_probe_close(&wifi_probe)!=PN_OK)return;
    ESP_LOGI(TAG,"WiFi test result=%d reason=%u",(int)state.result,state.reason);
    if(settings_ui.impl){if(state.scan)(void)pn_settings_ui_scan_result(&settings_ui,state.result,&state.nearby,present,NULL);
        else (void)pn_settings_ui_wifi_result(&settings_ui,state.result,present,NULL);
        if(settings_ui.network_changed){settings_ui.network_changed=false;refresh_network_name();update_time_ui(false);update_ota_ui(false);}}
    if(probe_lock_pending){probe_lock_pending=false;if(prepare_lock())lock_and_sleep("");}
}
static void refresh_network_name(void){pn_network_credentials_t c={0};pn_status_t status=load_network(&c);if(status==PN_OK){strcpy(saved_network,c.ssid);saved_network_loaded=true;}else if(status==PN_EMPTY){saved_network[0]=0;saved_network_loaded=true;}pn_network_wipe(&c);}
/// 主任务保存网页提交的网络，再回报给网页。/ The main task saves the network submitted by the web page, then reports back.
static void handle_network_request(void){
    pn_network_credentials_t c={0};bool forget=false;
    if(pn_device_transfer_take_network(&transfer,&c,&forget)!=PN_OK)return;
    if(forget)pn_network_wipe(&c);
    pn_status_t status=data_ready?PN_OK:PN_IO;pn_media_lease_t lease;
    if(status==PN_OK)status=pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease);
    if(status==PN_OK){pn_journal_files_t files;pn_journal_io_t io;status=pn_network_files(&files,&data_media,&lease,"/data/progress",&io);if(status==PN_OK)status=pn_network_save(&io,&c);(void)pn_media_release(&data_media,&lease);}
    pn_network_wipe(&c);refresh_network_name();
    if(status!=PN_OK)ESP_LOGW(TAG,"Network save failed: %d",(int)status);
    (void)pn_device_transfer_network_result(&transfer,status,saved_network);
}
static void paint_transfer(bool menu){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,32);
    if(status==PN_OK)status=menu?pn_reading_menu_render_lan(reader_active(),*saved_network?saved_network:NULL,&font,&frame):pn_transfer_view_render(&transfer_view,&font,&frame);
    if(status==PN_OK)status=present(NULL,&frame,panel_known?PN_REFRESH_GL16:PN_REFRESH_GC16);
    management_font_end(&font);pn_free(pixels);
    if(status==PN_OK){status_page=true;shelf_mode=false;if(!menu)last_transfer_view=transfer_view;}
    else if(!menu)last_transfer_view.phase=(pn_transfer_view_phase_t)-1;
}
// 输入/交接立即关闭任务，下一次安静期重用已完成缓存。/ Input/handoff closes jobs immediately; the next quiet period reuses finished caches.
static void resource_previews_close(void){pn_background_gallery_close(&resource_previews);resource_preview_kind=0;}
static bool resource_previews_idle(uint64_t now){
    if(!resource_preview_pending || now<resource_preview_retry)return false;
    if(!resource_previews.impl){resource_preview_kind=resource_preview_pending&1u?1u:resource_preview_pending&2u?2u:4u;
        const char *directory=resource_preview_kind==1u?PN_SD_MOUNT "/" PN_SD_WALLPAPERS:resource_preview_kind==2u?PN_SD_MOUNT "/" PN_SD_BACKGROUNDS:PN_SD_MOUNT "/" PN_SD_MASKS;
        const char *cache=resource_preview_kind==1u?PN_SD_MOUNT "/" PN_SD_WALLPAPER_CACHE:resource_preview_kind==2u?PN_SD_MOUNT "/" PN_SD_BACKGROUND_CACHE:PN_SD_MOUNT "/" PN_SD_MASK_CACHE;
        if(pn_background_gallery_open_at(&resource_previews,&pool,&sd_media,directory,cache,resource_preview_kind==2u)!=PN_OK){resource_preview_retry=now+5000u;return false;}if(resource_preview_force&resource_preview_kind)pn_background_gallery_invalidate(&resource_previews);}
    pn_status_t s=pn_background_gallery_tick(&resource_previews);
    if(s==PN_EMPTY){if(pn_background_gallery_can_page(&resource_previews,false)){if(pn_background_gallery_page(&resource_previews,false)==PN_OK)return true;}
        resource_preview_pending&=~resource_preview_kind;resource_preview_force&=~resource_preview_kind;resource_previews_close();}
    else if(s!=PN_BUSY && s!=PN_OK){resource_previews_close();resource_preview_retry=now+5000u;}
    return s==PN_BUSY || s==PN_OK;
}
/// 进入壁纸设置：先保存并关闭正文释放内存，退出后回原书或书架。/ Enter wallpaper settings: save and close the book first to free memory, then return to the book or shelf on exit.
static void begin_wallpaper_ex(bool tabbed){
    if(transfer.impl || usb.open || wallpaper_ui.impl)return;
    if(!stop_reader())return;
    // 与字体管理一致：进入前释放系统字体与空闲缩略图对 TF 的读租约，避免跨目录移动图片时触发 PN_BUSY 或字体句柄失效。
    // Match font management: release SD read leases from system font and background previews before opening wallpaper UI so cross-dir image moves succeed without invalidating the UI font.
    resource_previews_close();
    pn_w_handoff_font_prepare(&pool);
    if(!system_font_release()){pn_w_handoff_font_close();return;}
    pn_wallpaper_mask_close(&lock_mask);reading_menu=false;pn_wallpaper_store_t store;
    bool store_ok=mount_wallpaper() && pn_wallpaper_store_init(&store,&wallpaper_media,"/wallpaper/lock.a","/wallpaper/lock.b")==PN_OK;
    pn_status_t status=pn_wallpaper_ui_open_tabbed(&wallpaper_ui,&pool,&sd_media,PN_SD_MOUNT "/" PN_SD_WALLPAPERS,store_ok?&store:NULL,tabbed,present,NULL,PN_SD_MOUNT "/" PN_SD_WALLPAPER_CACHE);
    if(status==PN_OK){(void)pn_wallpaper_ui_set_mask_dir(&wallpaper_ui,PN_SD_MOUNT "/" PN_SD_MASKS,PN_SD_MOUNT "/" PN_SD_MASK_CACHE);pn_bookmark_lock_t snapshot=bookmark_lock;bookmark_lock_environment(&snapshot);pn_wallpaper_ui_set_bookmark(&wallpaper_ui,&snapshot);}
    if(status!=PN_OK){settings_parent=0;message("壁纸设置未打开","保留原锁屏，稍后重试");return;}
    status_page=true;shelf_mode=false;index_mode=false;search_mode=false;hub_mode=false;actions_mode=false;stats_mode=false;pn_excerpts_ui_close(&excerpts_ui);
}
/// 进入字体管理：先关闭正文和其字体源，删除/设默认在无消费者时进行。/ Enter font management after closing the book and its font sources, so deletion and defaults happen without consumers.
static void begin_fonts_ex(bool tabbed){
    if(transfer.impl || font_manage.impl || wallpaper_ui.impl)return;
    if(!stop_reader())return;
    pn_w_handoff_font_prepare(&pool);
    if(!system_font_release()){pn_w_handoff_font_close();return;}
    pn_wallpaper_mask_close(&lock_mask);
    reading_menu=false;
    if(!data_ready)data_ready=mount_data();
    pn_status_t status=pn_font_manage_open_tabbed(&font_manage,&pool,&sd_media,PN_SD_MOUNT "/" PN_SD_FONTS,data_ready?&data_media:NULL,data_ready?"/data/progress":NULL,tabbed,present,NULL);
    if(status!=PN_OK){message("字体管理未打开","字体与选择均保留，稍后重试");return;}
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
    if(list_vcom_valid){pn_status_t motion=pn_font_manage_motion(&font_manage,list_present,NULL);(void)motion;ESP_LOGI(TAG,"Font list qualification status=%d",(int)motion);}
#endif
    status_page=true;shelf_mode=false;index_mode=false;search_mode=false;hub_mode=false;actions_mode=false;stats_mode=false;pn_excerpts_ui_close(&excerpts_ui);
}
/// 设置页：壁纸/字体入口与翻页开关；进入前同样保存并关闭正文。/ Settings: wallpaper/font entries and page-turn switches; the book is saved and closed first as well.
static void storage_note(char *out,size_t cap);
static void show_hub(void);
static uint8_t *settings_cache_begin(void *ctx,uint64_t key,uint64_t aux,bool *hit,bool *same_aux){
    pn_menu_cache_t *c=ctx;if(!c->pool)(void)pn_menu_cache_init(c,&pool);
    return pn_menu_cache_begin(c,key,aux,hit,same_aux);
}
static void settings_cache_commit(void *ctx,uint64_t key,uint64_t aux){pn_menu_cache_commit((pn_menu_cache_t *)ctx,key,aux);}
static void settings_cache_abort(void *ctx){pn_menu_cache_abort((pn_menu_cache_t *)ctx);}
static void begin_settings_at(int initial_screen,uint8_t initial_tab){
    if(transfer.impl || settings_ui.impl || font_manage.impl || wallpaper_ui.impl)return;
    if(!stop_reader())return;
    pn_wallpaper_mask_close(&lock_mask);
    reading_menu=false;
    if(!data_ready)data_ready=mount_data();
    // 从字体管理返回时系统字体可能已更换，先按新选择加载再画设置。/ Returning from font management may have changed the system font; load the new choice before painting settings.
    system_font_ready();
    home_prefs_ensure();
    if(!saved_network_loaded && data_ready)refresh_network_name();
    pn_settings_snapshot_t snap={0};
    if(data_ready){
        if(input_flags_loaded){snap.has_flags=true;snap.flags=input_flags;}
        if(shelf_prefs_loaded){snap.has_shelf=true;snap.shelf=shelf_prefs;}
        if(saved_network_loaded){snap.has_lan=true;snprintf(snap.lan,sizeof snap.lan,"%s",saved_network);}
        if(index_wait_loaded){snap.has_index=true;snap.index_wait=index_wait;}
        if(vertical_turn_loaded){snap.has_vertical=true;snap.vertical_turn=vertical_turn;}
        if(auto_lock_loaded){snap.has_auto_lock=true;snap.auto_lock_minutes=auto_lock_minutes;}
        if(status_bar_loaded){snap.has_status_bar=true;snap.status_bar=status_bar_prefs;}
        if(gesture_prefs_loaded){snap.has_gestures=true;snap.gestures=gesture_prefs;}
        if(home_prefs_loaded){snap.has_home=true;snap.home=home_prefs;}
        if(global_style_loaded){snap.has_global_style=true;snap.global_style=global_style_cache;}
    }
    snap.font_media=&sd_media;snap.font_directory=PN_SD_MOUNT "/" PN_SD_FONTS;
    if(initial_screen==PN_SETUI_GSTYLE_FONTS){
        initial_screen=PN_SETUI_GLOBAL_STYLE;
        snap.global_from_home=settings_style_home;
    }else snap.global_from_home=home_mode && initial_screen==PN_SETUI_GLOBAL_STYLE;
    if(initial_screen){snap.has_initial_screen=true;snap.initial_screen=initial_screen;snap.initial_tab=initial_tab;}
    {const esp_app_desc_t *app=esp_app_get_description();if(app){char version[24];memcpy(version,app->version,sizeof version-1);version[sizeof version-1]=0;snprintf(snap.about.version,sizeof snap.about.version,"版本 %.20s",version);}
     storage_note(snap.about.storage,sizeof snap.about.storage);snprintf(snap.about.internal,sizeof snap.about.internal,"%s",data_ready?"可用（阅读记录、书签与设置）":"不可用");
     snprintf(snap.about.screen,sizeof snap.about.screen,"%s",pn_ui_landscape()?"4.7 英寸 · 1216×684（横屏）· 16 级灰阶":"4.7 英寸 · 684×1216 · 16 级灰阶");snap.has_about=true;}
    pn_settings_frame_cache_t fc={.ctx=&menu_cache,.begin=settings_cache_begin,.commit=settings_cache_commit,.abort=settings_cache_abort,.font_epoch=menu_font_epoch};
    pn_profile_span_t span;pn_profile_begin(&span,NULL,"ui.settings.open");
    pn_status_t status=pn_settings_ui_open_fast(&settings_ui,&pool,data_ready?&data_media:NULL,data_ready?"/data/progress":NULL,pn_pool_ui_room(&pool)?&management_font:NULL,&snap,pn_pool_ui_room(&pool)?&fc:NULL,present,NULL);
    pn_profile_end(&span,status);
    if(status==PN_CANCELLED)return;
    if(status!=PN_OK){message("设置未打开","原设置保留，稍后重试");return;}
    if(pn_settings_ui_global_style(&settings_ui,&global_style_cache))global_style_loaded=true;
    update_time_ui(false);update_ota_ui(false);
    pn_device_ble_sync_settings(&settings_ui,now_ms());
    if(pn_device_ble_toolbar_status()[0] && pn_settings_ui_screen(&settings_ui)==0)(void)pn_settings_ui_present(&settings_ui,present,NULL);
    pn_settings_ui_set_wallpaper_dir(&settings_ui,&sd_media,PN_SD_MOUNT "/" PN_SD_WALLPAPERS);
    pn_settings_ui_set_banner_dir(&settings_ui,&sd_media,PN_SD_MOUNT "/" PN_SD_BANNERS);
    status_page=true;shelf_mode=false;index_mode=false;search_mode=false;hub_mode=false;actions_mode=false;stats_mode=false;pn_excerpts_ui_close(&excerpts_ui);
}
static void begin_settings(void){begin_settings_at(0,0);}
static void sync_gesture_prefs(const pn_gesture_prefs_t *prefs){
    gesture_prefs=*prefs;gesture_prefs_loaded=true;pn_device_async_gestures(&async_port,&gesture_prefs);
}
static void sync_settings_prefs(void){
    input_flags=settings_ui.flags;input_flags_loaded=true;sync_mgmt_refresh_limit(input_flags);
    vertical_turn=settings_ui.vertical_turn;vertical_turn_loaded=true;
    auto_lock_minutes=settings_ui.auto_lock_minutes;auto_lock_loaded=true;
    status_bar_prefs=settings_ui.status_bar;status_bar_loaded=true;pn_status_bar_set_active(&status_bar_prefs);
    sync_gesture_prefs(&settings_ui.gestures);
    index_wait=settings_ui.index_wait;index_wait_loaded=true;
    shelf_prefs=settings_ui.shelf;shelf_prefs_loaded=true;
    home_prefs=settings_ui.home;home_prefs_loaded=true;pn_w_set_brand(home_prefs.header);pn_w_set_system_size(home_prefs.ui_size);pn_w_set_system_depth(home_prefs.ui_depth);
    if(pn_settings_ui_global_style(&settings_ui,&global_style_cache))global_style_loaded=true;
}
static void end_settings(void){sync_settings_prefs();pn_settings_ui_close(&settings_ui);atomic_store(&mgmt_root_switch,true);if(*selected_path)start_reader();else show_shelf("",false);}
static void end_fonts(void){
    int req=font_manage.request;
    pn_font_manage_close(&font_manage);
    int parent=settings_parent;settings_parent=0;
    if(req>=PN_APPEARANCE_NAV+PN_APPEARANCE_DISPLAY && req<PN_APPEARANCE_NAV+PN_APPEARANCE_COUNT){
        begin_settings_at(PN_SETUI_APPEARANCE,(uint8_t)(req-PN_APPEARANCE_NAV));
    }else if(req==PN_FMU_TAB_APPEARANCE){
        begin_settings_at(PN_SETUI_APPEARANCE,0);
    }else if(parent==PN_SETUI_GLOBAL_STYLE){
        begin_settings_at(PN_SETUI_GSTYLE_FONTS,settings_style_tab);
    }else if(parent){
        begin_settings();
    }else if(*selected_path)start_reader();else show_shelf("",false);
}
static pn_status_t begin_toc(void){
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
    if(list_vcom_valid)return pn_toc_ui_open_motion(&toc,&epub,&pool,present,NULL,list_present,NULL);
#endif
    return pn_toc_ui_open(&toc,&epub,present,NULL);
}
static void end_wallpaper(void){
    int req=wallpaper_ui.request;
    pn_wallpaper_ui_close(&wallpaper_ui);
    if(req==PN_WUI_TAB_LOCK){settings_parent=0;begin_settings_at(PN_SETUI_LOCK,0);return;}
    if(settings_parent){settings_parent=0;begin_settings();return;}
    if(*selected_path)start_reader();else show_shelf("",false);
}
// 预留一帧和 UI 字形；tiles 等已在 used，不能重复扣减。/ Keep a frame and UI glyphs, tiles are already charged.
static bool grant_install(size_t *budget){
    if(pool.grant || !pn_install_proof_idle() || !pn_scene_grant(&pool,&wireless_grant,896u*1024u,
        PN_INSTALL_PROOF_BYTES+1024u*1024u,PN_INSTALL_PROOF_BYTES+4096u*1024u))return false;
    *budget=wireless_grant.bytes-PN_INSTALL_PROOF_BYTES;
    return true;
}
static void wipe_session_password(pn_device_wifi_config_t *config){
    volatile uint8_t *secret=(volatile uint8_t *)config->password;
    for(size_t i=0;i<sizeof config->password;i++)secret[i]=0;
}
static void begin_transfer(bool station){
    resource_previews_close();
    if(time_sync.impl || ota.impl || wifi_probe.impl || online_assets.impl){message("无线操作尚未结束","请先结束在线下载、对时或固件更新");return;}
    if(transfer.impl || usb.open)return;
    if(reader_active()){
        pn_status_t status=epub.impl?pn_epub_app_identity(&epub,&selected_expected):pn_reader_app_identity(&reader,&selected_expected);
        if(status!=PN_OK){message("身份读取失败","保留原书，稍后重试");return;}
        selected_identified=true;
    }
    if(!stop_reader())return;
    pn_device_wifi_config_t config={.mode=PN_WIFI_AP};
    pn_font_manage_close(&font_manage);
    if(station){pn_network_credentials_t c={0};pn_status_t loaded=load_network(&c);
        if(loaded!=PN_OK || !c.ssid[0]){pn_network_wipe(&c);message("没有已保存的网络","可在热点传书网页中保存");return;}
        config.mode=PN_WIFI_STA;strcpy(config.ssid,c.ssid);strcpy(config.password,c.password);pn_network_wipe(&c);}
    pn_w_handoff_font_prepare(&pool);
    if(!system_font_release()){pn_w_handoff_font_close();wipe_session_password(&config);return;}
    // 传输工作池与无线缓冲都从PSRAM分配；先归还产品池里可重建的封面/字形/页面缓存，避免大字体校验时“内存不足”。
    // The transfer pool and radio buffers both come from PSRAM; return rebuildable cover/glyph/page caches first so large font validation does not run out of memory.
    (void)pn_frame_drain(&draw_bank);
    covers_inactive=true;pn_free(page_copy);page_copy=NULL;(void)pn_cache_reclaim(&pool,SIZE_MAX);
    bool granted=grant_install(&transfer.budget);
    pn_status_t status=granted?pn_device_transfer_open(&transfer,&sd_media,PN_SD_MOUNT,&config):PN_NO_MEMORY;
    if(granted && status!=PN_OK && !pn_install_proof_return(&pool,&wireless_grant))scene_errors++;
    wipe_session_password(&config);
    if(status!=PN_OK){system_font_ready();message("传输未开启","保留阅读位置，请重试");return;}
    if(!data_ready)data_ready=mount_data();
    (void)pn_device_transfer_network_result(&transfer,PN_EMPTY,saved_network);
    reading_menu=false;transfer_return=false;transfer_lock=false;transfer_busy_until=0;memset(&transfer_view,0,sizeof transfer_view);transfer_view.phase=PN_TVIEW_STARTING;
    paint_transfer(false);last_transfer_draw=now_ms();
}
static void tick_transfer(uint64_t now){
    pn_device_transfer_state_t state;if(pn_device_transfer_state(&transfer,&state)!=PN_OK)return;
    handle_network_request();
    memset(&transfer_view,0,sizeof transfer_view);transfer_view.released=state.released;transfer_view.station=state.network.mode==PN_WIFI_STA;
    // 传输分块间隙保留6秒忙碌显示，避免每秒反复整屏刷新与Core0/EPD高压升压争抢无线。
    // Hold the busy indicator for 6 s across chunk gaps to avoid per-second full refreshes competing with radio on Core 0 and EPD HV boost.
    if(state.phase==PN_DTRANSFER_READY){
        if(state.work.busy)transfer_busy_until=now+6000u;
        transfer_view.busy=state.work.busy || (transfer_busy_until && now<transfer_busy_until);
    }else{
        transfer_busy_until=0;
        transfer_view.busy=state.work.busy;
    }
    transfer_view.phase=state.phase==PN_DTRANSFER_READY?PN_TVIEW_READY:state.phase==PN_DTRANSFER_STOPPING?PN_TVIEW_STOPPING:state.phase==PN_DTRANSFER_STARTING?PN_TVIEW_STARTING:PN_TVIEW_FAILED;
    transfer_view.failed_stage=state.stage;transfer_view.error=state.error;transfer_view.native_error=state.network.error;
    memcpy(transfer_view.ssid,state.network.ssid,sizeof transfer_view.ssid);memcpy(transfer_view.password,state.network.ap_password,sizeof transfer_view.password);
    if(state.network.address[0])snprintf(transfer_view.address,sizeof transfer_view.address,"http://%s",state.network.address);
    // 资源已释放但页面尚未返回时也落身份缓存；空环时只是一次空检查。/ Record identities as soon as resources are released, even before leaving the page; an empty ring is just one EMPTY check.
    if(state.released && transfer.impl)identity_cache_transfer_installs();
    if(state.released && transfer_return){
        // 先取出本轮已确认安装身份，再释放传输上下文；写缓存失败只记日志，不回滚安装。
        // Take this session's confirmed install identities before releasing the transfer context; a cache write failure is logged and never rolls back the install.
        identity_cache_transfer_installs();
        if(pn_device_transfer_close(&transfer)==PN_OK){
            if(!pn_install_proof_return(&pool,&wireless_grant))return;
            transfer.budget=0;scene_released=true;
            transfer_busy_until=0;
            // 关闭完成后前台返回；抬手等普通事件不能取消这次唯一重绘，紧急导航仍可取消。/ Return in the foreground after shutdown; ordinary release events cannot cancel the only redraw, while urgent navigation can.
            pn_async_scope_t returned;pn_async_begin(&async_port.input,&returned,false);
            reading_menu=false;favorites_valid=false;recent_loaded=false;pn_catalog_index_invalidate(&catalog_index);
            if(management_home_pending){management_home_pending=false;home_mode=true;selected_path[0]=0;show_shelf("",false);}
            else if(transfer_lock)lock_and_sleep("传输已停止，按电源键继续阅读");else start_reader();
            pn_async_end(&returned);
            return;
        }
    }
    if(now-last_transfer_draw>=1000 && memcmp(&transfer_view,&last_transfer_view,sizeof transfer_view)){paint_transfer(false);last_transfer_draw=now;}
}
/// 绘制设备端在线素材下载页；不借用外置字体，确保后台下载与 SD 写入互不争抢。
/// Render the on-device online asset store using built-in UI font so background SD installs never contend on font files.
static void paint_online(bool full){
    if(!online_assets.impl)return;
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,&pool,NULL);
    pn_status_t s=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(s==PN_OK){pn_text_source_t builtin=pn_font_builtin_source();s=pn_font_open(&font,&pool,&builtin,28);if(s==PN_OK)font.interface_text=true;}
    if(s==PN_OK)s=pn_device_online_render(&online_assets,&font,&frame);
    if(s==PN_OK)s=present(NULL,&frame,full?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_w_font_scope_end(&scope);
    pn_font_close(&font);pn_free(pixels);
}
static void file_manager_close(void);
static pn_status_t file_manager_paint(void);
static pn_status_t file_manager_refresh(void);
static void begin_online(void){
    resource_previews_close();
    if(time_sync.impl || ota.impl || wifi_probe.impl || transfer.impl || usb.open || online_assets.impl){message("无线操作尚未结束","请先结束当前传输或更新");return;}
    if(!sd_media.available){message("未读取到存储卡","插入存储卡后再使用在线下载");return;}
    if(!stop_reader())return;
    pn_font_manage_close(&font_manage);pn_wallpaper_ui_close(&wallpaper_ui);pn_settings_ui_close(&settings_ui);file_manager_close();
    pn_network_credentials_t c={0};pn_status_t loaded=load_network(&c);
    if(loaded!=PN_OK || !c.ssid[0]){pn_network_wipe(&c);message("没有已保存的网络","请先在设置或热点传书里保存家庭 Wi-Fi");return;}
    pn_device_wifi_config_t config={.mode=PN_WIFI_STA};
    strcpy(config.ssid,c.ssid);strcpy(config.password,c.password);pn_network_wipe(&c);
    pn_w_handoff_font_prepare(&pool);
    if(!system_font_release()){pn_w_handoff_font_close();wipe_session_password(&config);return;}
    (void)pn_frame_drain(&draw_bank);
    covers_inactive=true;pn_free(page_copy);page_copy=NULL;(void)pn_cache_reclaim(&pool,SIZE_MAX);
    bool granted=grant_install(&online_assets.budget);
    pn_status_t status=granted?pn_device_online_open(&online_assets,&sd_media,&config,PN_SD_MOUNT):PN_NO_MEMORY;
    if(granted && status!=PN_OK && !pn_install_proof_return(&pool,&wireless_grant))scene_errors++;
    wipe_session_password(&config);
    if(status!=PN_OK){system_font_ready();message("在线下载未开启","请检查网络后稍后重试");return;}
    online_stopping=false;online_starting=true;online_lock_pending=false;online_poll_at=0;status_page=true;shelf_mode=false;hub_mode=false;
    paint_online(true);
}
static void tick_online(uint64_t now){
    if(!online_assets.impl || (online_poll_at && now<online_poll_at))return;
    online_poll_at=now+120u;
    pn_device_online_poll_t p={0};
    if(pn_device_online_poll(&online_assets,&p)!=PN_OK)return;
    online_stopping=p.stopping;online_starting=!p.stopping && p.screen==PN_ONLINE_SCREEN_CONNECTING;
    if(p.time_synced && p.synced_utc){
        clock_base_sec=p.synced_utc;clock_base_ms=now;clock_known=true;
        clock_tick(now);
    }
    if(p.exited){
        if(pn_device_online_close(&online_assets)==PN_OK){
            publish_installs();
            if(!pn_install_proof_return(&pool,&wireless_grant))return;
            online_assets.budget=0;scene_released=true;
            // 关闭完成后前台返回；抬手等普通事件不能取消这次唯一重绘，避免停留在“正在关闭网络”。
            // Return in foreground after shutdown; ordinary touch releases must not cancel the exit redraw and leave "Closing network" stuck.
            pn_async_scope_t returned;pn_async_begin(&async_port.input,&returned,false);
            pn_catalog_index_invalidate(&catalog_index);
            resource_preview_pending|=15u;
            system_font_ready();
            if(online_lock_pending){online_lock_pending=false;lock_and_sleep("已关闭在线下载，按电源键继续阅读");}
            else show_hub();
            pn_async_end(&returned);
        }
        return;
    }
    if(p.dirty){paint_online(p.full_refresh);}
}
/// 锁屏后浅睡，电源键唤醒即解锁回原书；唤醒源不可用时保持锁屏等待轮询。/ Light-sleep after locking and unlock back to the book on a power-key wake; if the wake source is unavailable stay locked and keep polling.

/// 画布释放/睡眠前的可选当前页收口，180ms为软预算，不能截断一次文件系统调用。/ Optional current-page checkpoint before frame release/sleep; 180 ms is a soft budget and cannot interrupt a filesystem call.
static void reader_checkpoint_current(void) {
    uint64_t began = now_ms();
    unsigned steps = 0;
    pn_status_t status = PN_EMPTY;
    while (reader_active() && steps++ < 512u && now_ms() - began < 180u) {
        bool pending =
            epub.impl ? pn_epub_app_resume_checkpoint_pending(&epub) : pn_reader_app_resume_checkpoint_pending(&reader);
        if (!pending)
            break;
        status = epub.impl ? pn_epub_app_resume_checkpoint_step(&epub) : pn_reader_app_resume_checkpoint_step(&reader);
        if (status != PN_OK && status != PN_BUSY)
            break;
    }
    bool unfinished=epub.impl?pn_epub_app_resume_checkpoint_pending(&epub):pn_reader_app_resume_checkpoint_pending(&reader);
    if(unfinished && (status==PN_OK || status==PN_BUSY))status=PN_BUSY;
    // 没完成也必须归还CACHE_WRITE与借帧，不把可丢缓存事务带进睡眠。/ Always return CACHE_WRITE and frame borrows,
    // including unfinished disposable transactions, before sleeping.
    pn_epub_app_cache_activity(&epub, now_ms());
    pn_reader_app_cache_activity(&reader, now_ms());
    pn_profile_observe(&pool, "resume.exit-checkpoint", status, (now_ms() - began) * 1000u, NULL);
    if(unfinished)pn_profile_observe(&pool,"resume.exit-checkpoint.incomplete",PN_BUSY,0,NULL);
}

static bool prepare_lock(void){
    (void)pn_frame_drain(&draw_bank);
    folder_picker=false;
    view_menu=false;
    lock_from_body=reader_active() && !status_page && !toolbar_open && !footnote_ui.active && !lp_menu.active && !styles.active && !fonts.active && !toc.active && !jump_ui.active && bookmarks.mode==PN_BUI_CLOSED && dict_ui.mode==PN_DUI_CLOSED;
    if(scoundrel.active){pn_status_t r=pn_scoundrel_pause(&scoundrel,now_ms());if(r!=PN_OK)(void)scoundrel_draw(false);return r==PN_OK;}
    if(tsumego.active){pn_status_t r=pn_tsumego_pause(&tsumego,now_ms());if(r!=PN_OK)(void)tsumego_draw(false);return r==PN_OK;}
    if(klotski.active){pn_status_t r=pn_klotski_pause(&klotski,now_ms());if(r!=PN_OK)(void)klotski_draw(false);return r==PN_OK;}
    if(xiangqi.active){pn_status_t r=pn_xiangqi_pause(&xiangqi,now_ms());if(r!=PN_OK)(void)xiangqi_draw(false);return r==PN_OK;}
    if(nonogram.active){pn_status_t r=pn_nonogram_pause(&nonogram,now_ms());if(r!=PN_OK)(void)nonogram_draw(false);return r==PN_OK;}
    if(minesweeper.active){pn_status_t r=pn_minesweeper_pause(&minesweeper,now_ms());if(r!=PN_OK)(void)minesweeper_draw(false);return r==PN_OK;}
    if(sokoban.active){pn_status_t r=pn_sokoban_pause(&sokoban,now_ms());if(r!=PN_OK)(void)sokoban_draw(false);return r==PN_OK;}
    if(sudoku.active){pn_status_t r=pn_sudoku_pause(&sudoku,now_ms());if(r!=PN_OK)(void)sudoku_draw();return r==PN_OK;}
    reading_stats_pause();reading_stats_flush();
    if(reader_active())bookmark_lock_capture();
    pn_cover_work_abort(&cover_work);
    reader_suspended=false;
    if(!reader_active() || toolbar_open || footnote_ui.active || lp_menu.active || styles.active || fonts.active || toc.active || jump_ui.active || bookmarks.mode!=PN_BUI_CLOSED || dict_ui.mode!=PN_DUI_CLOSED){toolbar_open=false;pn_footnote_ui_close(&footnote_ui);lp_menu.active=false;return stop_reader();}
    pn_status_t status=epub.impl?pn_epub_app_suspend(&epub,now_ms()):pn_reader_app_suspend(&reader,now_ms());
    // 锁屏保持原先挂起即写进度与索引的行为；进度写失败不能入睡。/ Locking keeps writing progress and index during suspend; a failed progress write must not sleep.
    if(status==PN_OK){pn_status_t saved=epub.impl?pn_epub_app_deferred_flush(&epub):pn_reader_app_deferred_flush(&reader);
        // 用户进度已先同步；可丢缓存不持有写租约跨入睡眠。/ User progress was synchronized first; disposable caches must not carry a write lease into sleep.
        pn_epub_app_cache_activity(&epub,now_ms());pn_reader_app_cache_activity(&reader,now_ms());
        if(saved!=PN_OK && saved!=PN_EMPTY){ESP_LOGE(TAG,"Warm save barrier failed: %d",(int)saved);message("保存失败","当前位置仍保留，稍后重试");return false;}
        // 仍有有效介质时保存纯展示快照，冷恢复释放/重挂载不再把真封面切成默认封面。
        // Snapshot presentation while media is valid, so cold release/remount never replaces artwork with a default.
        if(*selected_path){pn_catalog_item_t item={.format=selected_format};snprintf(item.path,sizeof item.path,"%s",selected_path);(void)pn_opening_view_resolve(&opening_view,&pool,&sd_media,cover_cache,&item,shelf_covers);}
        reader_suspended=true;return true;}
    if(status==PN_BUSY || status==PN_EMPTY)return stop_reader();
    ESP_LOGE(TAG,"Warm save barrier failed: %d",(int)status);message("保存失败","当前位置仍保留，稍后重试");return false;
}
static bool lock_slept; ///< 最近一次锁屏进入过睡眠适配器，成功次数另记 / The latest lock entered the sleep adapter; successes are counted separately
static bool lock_ble_pending; ///< 等待停栈 / Awaiting teardown
static uint64_t lock_started_at,lock_retry_at; ///< 本轮锁屏起点与失败重试期限 / Current lock start and retry deadline
static bool lock_peripherals_pending,lock_wake_pending; ///< 未完成外设恢复与已接受的解锁键 / Unfinished peripheral restore and an accepted unlock key
static unsigned lock_failures; ///< 本轮失败数；重试不重画锁屏或保存进度 / Failures in this lock; retries do not redraw or resave progress
static const char *lock_failure_reason; ///< 首次失败使介质证明持续失效，后续重试不能清除 / First failure keeps media proof invalid across retries
static int lock_first_error; ///< 首次SDK错误码 / First SDK error
static pn_device_sleep_stats_t lock_sleep_totals; ///< 同一product owner累加的RAM睡眠统计 / RAM sleep statistics accumulated by the product owner
/// 任一次失败都不能被后来成功的尝试覆盖成连续性证明。/ A later successful attempt cannot erase a prior continuity failure.
static bool lock_media_unchanged(void){return !lock_failure_reason && pn_device_sleep_media_unchanged();}
static const char *lock_media_reason(void){return lock_failure_reason?lock_failure_reason:pn_device_sleep_media_reason();}
static uint64_t unlocked_at; ///< 最近一次解锁时间：随后1.5秒内的电源短按不再锁屏，避免连按来回切换 / Latest unlock time: power shorts within the next 1.5 s never relock, preventing toggling from repeated presses
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
static struct {
    uint64_t lock_at,locked_ms,due; ///< 仅诊断的锁屏间隔与延后日志时点 / Diagnostic lock interval and deferred-log deadline
    uint64_t start,ready; ///< 本轮恢复入口与正文回执的设备时间 / Device timestamps of restore entry and body receipt
    const char *reason; ///< 不可变原因字面量的快照 / Snapshot of an immutable reason literal
    int sd,warm; ///< 挂载查询与热恢复结果，-1表示未执行 / Mount query and warm result; -1 means not attempted
    uint64_t warm_ms; ///< 恢复入口到显示回执耗时，不含延后日志等待 / Restore entry to display receipt, excluding deferred-log waits
    const char *source; ///< 本轮实际接受的唤醒输入 / Wake input accepted during this lock
    unsigned sleeps; ///< 已成功完成的浅睡次数 / Successful light-sleep calls
    unsigned left; ///< 有界重播次数，最多5条 / Bounded replay count, at most five lines
    bool slept,retained,continuity,present,mounted; ///< 同一product owner采集/输出，不跨任务读取 / Captured/emitted by one product owner, never read across tasks
} wake_trace;
static pn_record_t wake_previous; ///< 启动时读出的完整上轮记录，不随本轮写入改变 / Complete previous-boot record, unchanged by this boot's writes
static bool wake_previous_loaded,wake_write_warned; ///< 单次启动读取与限频故障提示 / Once-per-boot read and rate-limited failure notice
static unsigned wake_previous_left; ///< 启动记录最多重播五次 / Replay a boot record at most five times
static uint64_t wake_previous_due; ///< 上轮记录延后输出时点 / Deferred previous-record deadline
/// 只访问诊断专用A/B小记录，复用原CRC/同步/读回；不创建目录或擦除数据。/ Only access diagnostic A/B records using existing CRC/sync/readback; never create directories or erase data.
static pn_status_t wake_trace_journal(pn_media_t *media,const char *root,const char *payload,pn_record_t *record){
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];if(!root)return PN_INVALID;
    if(snprintf(a,sizeof a,"%s/wake-diag.a",root)>=(int)sizeof a || snprintf(b,sizeof b,"%s/wake-diag.b",root)>=(int)sizeof b)return PN_INVALID;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(media,payload?PN_MEDIA_WRITE:PN_MEDIA_READ,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;status=pn_journal_files_init(&files,media,&lease,a,b,&io);
    if(status==PN_OK)status=payload?pn_journal_save(&io,(const uint8_t *)payload,strlen(payload)):pn_journal_load(&io,record);
    (void)pn_media_release(media,&lease);return status;
}
/// 每次锁屏仅在少数阶段写入，绝不在500ms浅睡复核中写盘；失败不改变原恢复结果。/ Write only a few stages per lock, never the 500 ms sleep polls; failures never change restore results.
static void wake_trace_store(const char *stage){
    if(!data_ready)return;
    uint64_t free_bytes=0;pn_status_t status=index_space(NULL,&free_bytes);
    if(status==PN_OK && free_bytes<64u*1024u)status=PN_NO_MEMORY;
    if(status==PN_OK){char payload[PN_JOURNAL_PAYLOAD_MAX];unsigned flags=(unsigned)wake_trace.slept|((unsigned)wake_trace.retained<<1)|((unsigned)wake_trace.continuity<<2)|((unsigned)wake_trace.present<<3)|((unsigned)wake_trace.mounted<<4);
        int n=snprintf(payload,sizeof payload,"wake-v1 stage=%s at=%llu start=%llu ready=%llu wait=%llu reason=%s sd=%d warm=%d flags=%u input=%s sleeps=%u",stage,(unsigned long long)now_ms(),(unsigned long long)wake_trace.start,(unsigned long long)wake_trace.ready,(unsigned long long)wake_trace.locked_ms,wake_trace.reason?wake_trace.reason:"not-entered",wake_trace.sd,wake_trace.warm,flags,wake_trace.source?wake_trace.source:"none",wake_trace.sleeps);
        status=n>0 && n<(int)sizeof payload?wake_trace_journal(&data_media,"/data/progress",payload,NULL):PN_INVALID;
    }
    if(status!=PN_OK && !wake_write_warned){wake_write_warned=true;ESP_LOGW(TAG,"Wake diagnostic persistence unavailable: %d; reader policy unchanged",(int)status);}
}
static void wake_trace_ready(uint64_t now){if(wake_trace.start && !wake_trace.ready){wake_trace.ready=now;wake_trace_store("body-ready");}}
/// USB浅睡会断连：最早2秒后每3秒重播固定快照，最多5条，繁忙时后延。/ USB disconnects in light sleep: replay a fixed snapshot after at least 2 s, then every 3 s, at most five lines, deferred while busy.
static void wake_trace_capture(uint64_t now){
    wake_trace.locked_ms=wake_trace.lock_at && now>=wake_trace.lock_at?now-wake_trace.lock_at:0;
    wake_trace.reason=lock_slept?lock_media_reason():"not-slept";
    wake_trace.slept=lock_slept;wake_trace.retained=reader_suspended;wake_trace.continuity=!lock_slept || lock_media_unchanged();
    wake_trace.sd=wake_trace.warm=-1;wake_trace.warm_ms=0;wake_trace.present=wake_trace.mounted=false;
    wake_trace.start=now;wake_trace.ready=0;
    wake_trace.due=now+2000;wake_trace.left=5;
    wake_trace_store("resume");
}
static void wake_trace_poll(uint64_t now){
    if(data_ready && !wake_previous_loaded){wake_previous_loaded=true;pn_status_t s=wake_trace_journal(&data_media,"/data/progress",NULL,&wake_previous);
        if(s==PN_OK && wake_previous.size>=8 && !memcmp(wake_previous.payload,"wake-v1 ",8)){wake_previous_left=5;wake_previous_due=now;}}
    if(wake_previous_left && now>=wake_previous_due){ESP_LOGW(TAG,"Reader wake saved: %.*s",(int)wake_previous.size,(const char *)wake_previous.payload);wake_previous_left--;wake_previous_due=now+3000;}
    if(!wake_trace.left || now<wake_trace.due)return;
    ESP_LOGI(TAG,"Reader wake trace locked_ms=%llu slept=%u retained=%u continuity=%u reason=%s sd=%d present=%u mounted=%u warm=%d warm_ms=%llu start_ms=%llu ready_ms=%llu input=%s sleeps=%u",(unsigned long long)wake_trace.locked_ms,(unsigned)wake_trace.slept,(unsigned)wake_trace.retained,(unsigned)wake_trace.continuity,wake_trace.reason,wake_trace.sd,(unsigned)wake_trace.present,(unsigned)wake_trace.mounted,wake_trace.warm,(unsigned long long)wake_trace.warm_ms,(unsigned long long)wake_trace.start,(unsigned long long)wake_trace.ready,wake_trace.source?wake_trace.source:"none",wake_trace.sleeps);
    wake_trace.left--;wake_trace.due=now+3000;
}
#endif
static void resume_reader_impl(void){
    uint64_t resume_at=now_ms();(void)resume_at;
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    wake_trace_capture(resume_at);
#endif
    if(scoundrel.active){locked=false;if(scoundrel_draw(false)!=PN_OK)locked=true;return;}
    if(tsumego.active){locked=false;if(tsumego_draw(false)!=PN_OK)locked=true;return;}
    if(klotski.active){locked=false;if(klotski_draw(false)!=PN_OK)locked=true;return;}
    if(xiangqi.active){locked=false;if(xiangqi_draw(false)!=PN_OK)locked=true;return;}
    if(nonogram.active){locked=false;if(nonogram_draw(false)!=PN_OK)locked=true;return;}
    if(minesweeper.active){locked=false;if(minesweeper_draw(false)!=PN_OK)locked=true;return;}
    if(sokoban.active){locked=false;if(sokoban_draw(false)!=PN_OK)locked=true;return;}
    if(sudoku.active){locked=false;if(sudoku_draw()!=PN_OK)locked=true;return;}
    clock_tick(now_ms());battery_publish(pn_device_battery_sample());
    if(lock_return!=LOCK_RETURN_DEFAULT){
        bool settings=lock_return==LOCK_RETURN_SETTINGS;lock_return=LOCK_RETURN_DEFAULT;
        atomic_store(&deep_clean_pending,true);locked=false;
        if(settings)begin_settings();else show_hub();
        return;
    }
    if(files_mode && file_manager){
        // 唤醒先重绘原文件管理页，让屏幕和输入一起恢复。/ Restore the original file manager frame before resuming its input.
        pn_status_t card=pn_device_card_presence();
        if(card==PN_STALE_MEDIA || !sd_media.available){
            if(sd_media.available){
                if(!system_font_release())return;
                (void)pn_media_detach(&sd_media);
            }
            locked=false;show_hub();
            return;
        }
        if(card!=PN_OK)return;
        if(lock_slept && !lock_media_unchanged()){
            // 介质连续性未知时废弃旧列表和待确认操作。/ Discard stale listings and pending actions when card continuity is unknown.
            pn_file_manager_init(file_manager,PN_SD_MOUNT,hub_storage);
            file_manager->scan_dirs=scan_dirs;
            locked=file_manager_refresh()!=PN_OK;
        }else locked=file_manager_paint()!=PN_OK;
        return;
    }
    if(!reader_suspended && *selected_path)ESP_LOGW(TAG,"Reader wake cold fallback: reason=no-suspended-page");
    if(reader_suspended){
        read_pico_sd_info_t card={0};esp_err_t checked=read_pico_sd_get_info(&card);
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
        wake_trace.sd=(int)checked;wake_trace.present=card.present;wake_trace.mounted=card.mounted;
        wake_trace_store("media");
#endif
        // 锁页绘制中再按电源键会跳过睡眠，介质不可能变化；不能读取上一次（或初始false）的睡眠结论。
        // A power press while the lock page is drawing skips sleep, so the media cannot have changed; never reuse the previous (or initial false) sleep verdict.
        bool unchanged=!lock_slept || lock_media_unchanged();
        if(checked==ESP_OK && card.mounted && unchanged){
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
            wake_trace_store("warm-begin");
#endif
            pn_status_t status=epub.impl?pn_epub_app_resume(&epub,now_ms(),present,NULL):pn_reader_app_resume(&reader,now_ms(),present,NULL);
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
            wake_trace.warm=(int)status;wake_trace.warm_ms=now_ms()-resume_at;
            if(status==PN_OK)wake_trace.ready=now_ms();
            wake_trace_store(status==PN_OK?"warm-ready":"warm-failed");
#endif
            if(status==PN_OK){pn_opening_view_close(&opening_view);reader_suspended=false;locked=false;status_page=false;shelf_mode=false;ESP_LOGI(TAG,"Warm reader resumed without reopening book elapsed_ms=%llu",(unsigned long long)(now_ms()-resume_at));return;}
            if(status!=PN_STALE_MEDIA && status!=PN_STALE_JOB){
                locked=true;ESP_LOGW(TAG,"Warm display restore failed: %d; power key retries retained page",(int)status);return;
            }
            ESP_LOGW(TAG,"Reader wake retained source unavailable: status=%d elapsed_ms=%llu",(int)status,(unsigned long long)(now_ms()-resume_at));
        }
        if(checked!=ESP_OK || !card.mounted || !unchanged){
            ESP_LOGW(TAG,"Reader wake cold fallback: slept=%u continuity=%u reason=%s sd=%d present=%u mounted=%u check_ms=%llu",(unsigned)lock_slept,(unsigned)unchanged,lock_slept?lock_media_reason():"not-slept",(int)checked,(unsigned)card.present,(unsigned)card.mounted,(unsigned long long)(now_ms()-resume_at));
            // 与拔卡相同：关闭书并释放系统字库的TF租约，start_reader才能重新挂载并完整校验后重开；否则旧租约令挂载BUSY、所有界面STALE而卡死在锁屏。
            // Same as card removal: close the book and release the system font's TF leases so start_reader can remount and reopen with full verification; otherwise stale leases make the mount BUSY and every screen STALE, freezing on the lock page.
            pn_status_t feedback=show_loading_resident();
            (void)feedback;
            ESP_LOGI(TAG,"Reader wake feedback status=%d elapsed_ms=%llu",(int)feedback,(unsigned long long)(now_ms()-resume_at));
            bool had_loading=loading_shown;
            if(epub.impl)(void)pn_epub_app_media_lost(&epub);else (void)pn_reader_app_media_lost(&reader);
            if(!stop_reader() || !system_font_release())return;
            reader_suspended=false;loading_shown=had_loading;
            if(sd_media.available)(void)pn_media_detach(&sd_media);
        }
    }
    // 首页与书架直接从白场重画，清除锁屏壁纸的残影；冷开书仍先显示加载页。
    // Restore home and library directly from white to erase wallpaper ghosts. Cold book opens still show loading feedback.
    if(!*selected_path)atomic_store(&deep_clean_pending,true);
    else if(!loading_shown){pn_status_t feedback=show_loading_resident();(void)feedback;ESP_LOGI(TAG,"Reader wake feedback status=%d elapsed_ms=%llu",(int)feedback,(unsigned long long)(now_ms()-resume_at));}
    locked=false;
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    wake_trace_store("cold-begin");
#endif
    start_reader();
}
static void resume_reader(void){
    resume_reader_impl();
    if(!locked){
        bool woke_body=reader_active() && !status_page && !shelf_mode && !reading_menu && !toolbar_open && !footnote_ui.active && !lp_menu.active && !focus_page();
        pn_device_ble_resume_from_sleep(woke_body,now_ms());
    }
}
/// 失败后按0.5/1/2/4/8秒退避；正常输入owner在间隔内继续接收电源键。/ Back off for 0.5/1/2/4/8 seconds; the normal input owner keeps accepting power keys between attempts.
static void lock_sleep_retry(const char *reason,int error){
    if(!lock_failure_reason){lock_failure_reason=reason;lock_first_error=error;}
    unsigned delay=500u<<(lock_failures<4u?lock_failures:4u);
    if(lock_failures<~0u)lock_failures++;
    lock_retry_at=now_ms()+delay;
    pn_device_power_busy(PN_POWER_PRODUCT,false);
    ESP_LOGW(TAG,"Locked sleep retry failures=%u delay_ms=%u error=%d reason=%s",lock_failures,delay,error,reason);
}
#if defined(ESP_PLATFORM) && defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
/// USB晚接时仍可看到本轮真实调用统计，不在睡眠轮询中打印或写盘。/ Late USB reconnects still see real call statistics; no printing or writes in the sleep polling loop.
static void lock_power_trace(void){
    if(!lock_started_at)return;
    ESP_LOGI(TAG,"Lock power start=%llu failures=%u attempts=%u success=%u call_us=%llu wait_us=%llu timer=%u gpio=%u held=%u timer_only=%u irq_cooldowns=%u rejects=%u single=%u touch_fail=%u first_error=%d reason=%s retry=%u",(unsigned long long)lock_started_at,lock_failures,lock_sleep_totals.attempts,lock_sleep_totals.successes,(unsigned long long)lock_sleep_totals.sleep_call_us,(unsigned long long)lock_sleep_totals.elapsed_us,lock_sleep_totals.timer,lock_sleep_totals.gpio,lock_sleep_totals.held,lock_sleep_totals.timer_only,lock_sleep_totals.irq_cooldowns,lock_sleep_totals.rejects,lock_sleep_totals.single_polls,lock_sleep_totals.touch_irq_failures,lock_first_error,lock_failure_reason?lock_failure_reason:"none",(unsigned)(lock_retry_at!=0));
}
#endif
/// 只重试已完成保存和锁页呈现后的硬件交接，不重复刷屏、保存或消费书源。/ Retry only hardware handoff after save and lock presentation, without redraw, resave or book I/O.
static void lock_sleep_wait(void){
    if(lock_ble_pending && !pn_device_ble_prepare_sleep(2500u)){lock_sleep_retry("ble-stop",0);return;}
    lock_ble_pending=false;
    bool wake_pending=lock_wake_pending;
    // 先重试未完成恢复，不重复断轨/停车；已接受的按键保留到恢复成功。/ Retry unfinished restoration before rails-off/parking; retain accepted keys until recovery succeeds.
    if(lock_peripherals_pending){
        pn_status_t restored=pn_device_async_peripherals(&async_port,false);
        if(restored!=PN_OK){lock_sleep_retry("peripherals-resume",restored);return;}
        lock_peripherals_pending=false;
    }
    if(!pn_device_async_off(&async_port)){lock_sleep_retry("display-off",0);return;}
    if(!pn_device_async_pause(&async_port,true)){(void)pn_device_async_pause(&async_port,false);lock_sleep_retry("input-pause",0);return;}
    // 输入owner已暂停，丢弃锁页呈现期间的旧输入；尤其不能在唤醒后重放电源短按再次锁屏。
    // With the input owner paused, discard input from lock-page presentation, especially power shorts that would relock after waking.
    pn_device_input_event_t stale;while(pn_device_async_take(&async_port,&stale)!=PN_EMPTY)if(stale.kind==PN_DASYNC_POWER && stale.at>lock_started_at)wake_pending=true;
    // 锁页扫描期间的新短按仍表示解锁，不与触发锁屏的旧事件一起丢弃。/ A new short press during lock-page scanning still requests unlock, unlike stale lock-trigger events.
    lock_slept=lock_slept || !wake_pending;
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    if(!lock_failures){wake_trace.slept=lock_slept;wake_trace.retained=reader_suspended;wake_trace_store(wake_pending?"wake-pending":"sleep-entry");}
#endif
    // 保存/断轨/输入暂停后放开产品及已停止会话的旧锁；退避同样允许DFS/自动浅睡。/ Release product and stopped-session locks after save/rails-off/input pause; backoff also permits DFS/automatic light sleep.
    pn_device_power_busy(PN_POWER_PRODUCT,false);
    pn_device_power_busy(PN_POWER_SESSION,false);
    pn_status_t prepared=PN_OK;
    if(!wake_pending){bool rails_quiet=pn_device_sleep_handoff_begin();lock_peripherals_pending=true;prepared=rails_quiet?pn_device_async_peripherals(&async_port,true):PN_IO;}
    pn_device_sleep_touch_t touch;
    bool key=wake_pending || (prepared==PN_OK && pn_device_sleep_until_key(pn_device_async_lock_touch(&async_port,&touch)?&touch:NULL));
    if(!wake_pending && prepared==PN_OK){pn_device_sleep_stats_t sample=pn_device_sleep_stats();
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
        wake_trace.sleeps+=sample.successes;
        if(key)wake_trace.source=sample.outcome && (!strcmp(sample.outcome,"double-tap") || !strcmp(sample.outcome,"middle-hold"))?sample.outcome:"power";
#endif
        lock_sleep_totals.elapsed_us+=sample.elapsed_us;lock_sleep_totals.sleep_call_us+=sample.sleep_call_us;
        lock_sleep_totals.attempts+=sample.attempts;lock_sleep_totals.successes+=sample.successes;
        lock_sleep_totals.timer+=sample.timer;lock_sleep_totals.gpio+=sample.gpio;lock_sleep_totals.other+=sample.other;
        lock_sleep_totals.pending+=sample.pending;lock_sleep_totals.held+=sample.held;lock_sleep_totals.timer_only+=sample.timer_only;
        lock_sleep_totals.irq_cooldowns+=sample.irq_cooldowns;
        lock_sleep_totals.rejects+=sample.rejects;lock_sleep_totals.single_polls+=sample.single_polls;
        lock_sleep_totals.touch_irq_failures+=sample.touch_irq_failures;
        if(!key)lock_sleep_retry(lock_media_reason(),sample.error);}
    if(lock_peripherals_pending){
        pn_status_t restored=pn_device_async_peripherals(&async_port,false);
        if(restored!=PN_OK){lock_wake_pending=key;lock_sleep_retry("peripherals-resume",restored);return;}
        lock_peripherals_pending=false;
    }
    if(!wake_pending && prepared==PN_OK)pn_device_sleep_handoff_end();
    lock_wake_pending=false;
    if(prepared!=PN_OK)lock_sleep_retry("peripherals-suspend",prepared);
    if(key){lock_retry_at=0;pn_device_power_busy(PN_POWER_PRODUCT,true);last_input=now_ms();unlocked_at=last_input;
        ESP_LOGI(TAG,"Wake key accepted at %llu ms locked_ms=%llu slept=%u retained=%u continuity=%u reason=%s",(unsigned long long)last_input,(unsigned long long)(last_input-lock_started_at),(unsigned)lock_slept,(unsigned)reader_suspended,(unsigned)(!lock_slept || lock_media_unchanged()),lock_slept?lock_media_reason():"not-slept");resume_reader();
        if(locked)lock_sleep_retry("resume-failed",0);
    }
    if(!pn_device_async_pause(&async_port,false))ESP_LOGW(TAG,"Input resume acknowledgement timed out");
}
static void lock_and_sleep_impl(const char *hint){
    // 无论正常浅睡还是 PN_DIAG_NO_LOCK_SLEEP 诊断锁屏，锁屏前一律同步拆除 NimBLE 协议栈与蓝牙控制器并释放射频；蓝牙绝不作锁屏唤醒源。
    // Unconditionally tear down NimBLE and the BT controller before entering lock (normal light sleep or PN_DIAG_NO_LOCK_SLEEP); BLE never wakes lock.
    lock_ble_pending=!pn_device_ble_prepare_sleep(2500u);
    resource_previews_close();lock_started_at=now_ms();lock_retry_at=0;lock_failures=0;lock_failure_reason=NULL;lock_first_error=0;
    lock_slept=false;lock_sleep_totals=(pn_device_sleep_stats_t){0};
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
    memset(&wake_trace,0,sizeof wake_trace);wake_trace.lock_at=lock_started_at;wake_trace.reason="not-entered";wake_trace.sd=wake_trace.warm=-1;
#endif
    ESP_LOGI(TAG,"Locking; idle at %llu ms",(unsigned long long)last_input);
    locked=true;show_lock(hint);lock_from_body=false;if(reader_suspended)reader_checkpoint_current();if(!reader_suspended)pn_wallpaper_mask_close(&lock_mask);
    if(lock_ble_pending){lock_sleep_retry("ble-stop",0);return;}
    lock_sleep_wait();
}
/// 不抢占已到输入；只在锁屏失败期限到达后重试原睡眠交接。/ Never preempt queued input; retry the original sleep handoff only when its deadline expires.
static void lock_sleep_retry_tick(uint64_t now,bool idle){
    if(!locked){lock_retry_at=0;return;}
    if(!idle || !lock_retry_at || now<lock_retry_at)return;
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);lock_sleep_wait();pn_cancel_leave(&shield);
}
static void lock_and_sleep(const char *hint){
    // 锁屏/断轨/交接是串行屏障，后到输入在唤醒后处理，不半途取消硬件步骤。/ Lock/off/handoff form a serial barrier; handle later input after wake without cancelling hardware steps midway.
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);lock_and_sleep_impl(hint);pn_cancel_leave(&shield);
}
/// 字母跳转页。/ Letter-index page.
/// 打开搜索输入页；沿用字母页的状态约定（不在书架模式）。/ Open the search input page, following the letter-index page's state conventions (not in shelf mode).
static void show_search(void){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,40);
    if(status==PN_OK)status=pn_search_ui_render(&search_ui,&font,&frame);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    if(status==PN_OK){search_mode=true;shelf_mode=false;status_page=true;}
}
/// 存储卡容量说明（实际读取，读不到为空串）。/ Card capacity note from an actual read; empty when unreadable.
static void storage_note(char *out,size_t cap){
    out[0]=0;uint64_t total=0,free_bytes=0;
    if(sd_media.available && esp_vfs_fat_info(PN_SD_MOUNT,&total,&free_bytes)==ESP_OK && total)
        snprintf(out,cap,"共 %llu.%llu GB · 可用 %llu.%llu GB",(unsigned long long)(total>>30),(unsigned long long)((total%(1ull<<30))*10>>30),(unsigned long long)(free_bytes>>30),(unsigned long long)((free_bytes%(1ull<<30))*10>>30));
}
/// 无等待状态推进；PMU提交在本控制owner且无线已释放后进行。 / Advance without waiting; this controller commits PMU only after radio release.
static void tick_time_sync(uint64_t now){
    if(!time_sync.impl || (time_poll_at && now<time_poll_at))return;
    time_poll_at=now+100;pn_device_time_state_t before={0},state={0};(void)pn_device_time_state(&time_sync,&before);(void)pn_device_time_poll(&time_sync,now);(void)pn_device_time_state(&time_sync,&state);
    if(!state.released){if(state.phase!=before.phase){snprintf(time_notice,sizeof time_notice,"%s",state.phase==PN_TIME_WAITING?"正在获取网络时间…":state.phase==PN_TIME_STOPPING?"正在结束网络服务…":"正在连接家庭WiFi…");update_time_ui(true);}return;}
    if(state.phase==PN_TIME_SUCCEEDED){uint32_t confirmed=0;pn_status_t status=PN_IO;uint64_t observed=now_ms();
        // 清理重试的耗时计入UTC，单调倒退或超出日期范围时不提交。 / Advance UTC across cleanup retries; never commit on monotonic rollback or date overflow.
        if(observed>=state.acquired_ms){uint64_t utc=(uint64_t)state.utc+(observed-state.acquired_ms)/1000u;if(utc<=4102444799u){state.utc=(uint32_t)utc;status=pn_device_time_commit(&state,&confirmed);}}
        if(status==PN_OK){clock_base_sec=confirmed;clock_base_ms=now_ms();clock_known=true;clock_tick(clock_base_ms);snprintf(time_notice,sizeof time_notice,"已校准，设备时钟继续走时");}
        else snprintf(time_notice,sizeof time_notice,"网络时间已获取，设备时钟未确认");}
    else snprintf(time_notice,sizeof time_notice,"%s",state.phase==PN_TIME_CANCELLED?"已结束对时":state.sdk_error==ESP_ERR_TIMEOUT?"网络对时超时，原显示时间保留":"对时失败，原显示时间保留");
    ESP_LOGI(TAG,"Time sync phase=%d error=%d sdk=%d",(int)state.phase,(int)state.error,state.sdk_error);(void)pn_device_time_close(&time_sync);update_time_ui(true);
    if(time_lock_pending){time_lock_pending=false;if(prepare_lock())lock_and_sleep("");}
}
static void file_manager_close(void){
    files_mode=false;
    pn_free(file_manager);
    file_manager=NULL;
}
/// 收集当前正在使用的资源路径，供文件管理界面标注“使用中”。/ Collect active resource paths so the file manager can badge in-use items.
static void file_manager_usage(pn_fm_usage_t *u,char sys_font[PN_FONT_REFERENCE_PATH_MAX],char read_font[PN_FONT_REFERENCE_PATH_MAX],
    char lock_wp[PN_WALLPAPER_PATH_MAX],char lock_mk[PN_WALLPAPER_PATH_MAX*2],char reading_bg[PN_BACKGROUND_NAME_MAX]){
    memset(u,0,sizeof *u);
    sys_font[0]=read_font[0]=lock_wp[0]=lock_mk[0]=lock_mk[PN_WALLPAPER_PATH_MAX]=reading_bg[0]=0;
    if(*selected_path)u->current_book=selected_path;
    else if(last_read_known && *last_read_book.path)u->current_book=last_read_book.path;
    home_prefs_ensure();
    if(*home_prefs.banner)u->home_banner=home_prefs.banner;
    if(data_ready){
        pn_media_lease_t lease={0};
        if(pn_media_acquire(&data_media,PN_MEDIA_READ,&lease)==PN_OK){
            pn_journal_files_t jf;pn_journal_io_t io;
            pn_font_preferences_t fp={0};
            if(pn_font_preferences_system_files(&jf,&data_media,&lease,"/data/progress",&io)==PN_OK && pn_font_preferences_load(&io,&pool,NULL,&fp)==PN_OK && fp.primary.kind==PN_FONT_FILE && *fp.primary.path){
                snprintf(sys_font,PN_FONT_REFERENCE_PATH_MAX,"%s",fp.primary.path);u->system_font=sys_font;
            }
            memset(&fp,0,sizeof fp);
            if(pn_font_preferences_files(&jf,&data_media,&lease,"/data/progress",NULL,&io)==PN_OK && pn_font_preferences_load(&io,&pool,NULL,&fp)==PN_OK && fp.primary.kind==PN_FONT_FILE && *fp.primary.path){
                snprintf(read_font,PN_FONT_REFERENCE_PATH_MAX,"%s",fp.primary.path);u->reading_font=read_font;
            }
            (void)pn_media_release(&data_media,&lease);
        }
        pn_style_t st={0};
        if(pn_style_global_load(&data_media,"/data/progress",&st)==PN_OK && st.background && *st.background_name){
            snprintf(reading_bg,PN_BACKGROUND_NAME_MAX,"%s",st.background_name);u->reading_bg=reading_bg;
        }
    }
    if(mount_wallpaper()){
        pn_wallpaper_store_t store;pn_media_lease_t lease={0};
        if(pn_wallpaper_store_init(&store,&wallpaper_media,"/wallpaper/lock.a","/wallpaper/lock.b")==PN_OK && pn_media_acquire(&wallpaper_media,PN_MEDIA_READ,&lease)==PN_OK){
            pn_lock_selection_t sel={0};
            if(pn_wallpaper_load(&store,&lease,&sel,NULL)==PN_OK && sel.mode==PN_LOCK_CUSTOM && *sel.source){snprintf(lock_wp,PN_WALLPAPER_PATH_MAX,"%s",sel.source);u->lock_wallpaper=lock_wp;}
            for(unsigned land=0;land<2;land++){
                if(pn_wallpaper_mask_load(&store,&lease,land!=0,&sel)==PN_OK && sel.mode==PN_LOCK_MASK){
                    char *path=lock_mk+land*PN_WALLPAPER_PATH_MAX;
                    snprintf(path,PN_WALLPAPER_PATH_MAX,"%s",sel.source);
                    if(land)u->lock_mask_landscape=path;else u->lock_mask=path;
                }
            }
            (void)pn_media_release(&wallpaper_media,&lease);
        }
    }
}
static pn_status_t file_manager_paint(void){
    if(!file_manager)return PN_INVALID;
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,24):PN_NO_MEMORY;
    if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(status==PN_OK)status=pn_file_manager_render(file_manager,&font,&frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    return status;
}
static pn_status_t file_manager_refresh(void){
    if(!file_manager)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t st=pn_media_acquire(&sd_media,PN_MEDIA_READ,&lease);
    if(st==PN_OK){
        if(file_manager->view==PN_FM_VIEW_ROOT)st=pn_file_manager_scan_roots(file_manager,&sd_media,&lease);
        else if(file_manager->view==PN_FM_VIEW_MOVE)st=pn_file_manager_scan_move_targets(file_manager,&sd_media,&lease);
        else if(file_manager->view==PN_FM_VIEW_EXT_BROWSE)st=pn_file_manager_scan_browse(file_manager,&sd_media,&lease);
        else if(file_manager->view==PN_FM_VIEW_EXT_LIST)st=PN_OK;
        else if(file_manager->view==PN_FM_VIEW_LIST || file_manager->view==PN_FM_VIEW_ACTIONS){
            char *bufs=pn_alloc_tagged(&pool,PN_MEM_UI,PN_FONT_REFERENCE_PATH_MAX*2u+PN_WALLPAPER_PATH_MAX*3u+PN_BACKGROUND_NAME_MAX);
            if(bufs){
                pn_fm_usage_t u;
                char *sf=bufs,*rf=sf+PN_FONT_REFERENCE_PATH_MAX,*lw=rf+PN_FONT_REFERENCE_PATH_MAX,*lm=lw+PN_WALLPAPER_PATH_MAX,*rb=lm+2u*PN_WALLPAPER_PATH_MAX;
                file_manager_usage(&u,sf,rf,lw,lm,rb);
                st=pn_file_manager_scan(file_manager,&sd_media,&lease,&u);
                pn_free(bufs);
            }else st=pn_file_manager_scan(file_manager,&sd_media,&lease,NULL);
        }
        (void)pn_media_release(&sd_media,&lease);
    }
    if(st!=PN_OK && !*file_manager->notice)snprintf(file_manager->notice,sizeof file_manager->notice,"读取存储卡失败，请重试");
    return file_manager_paint();
}
/// 删除文件后的兼容清理：若目标正是当前阅读书籍、字体、锁屏壁纸/遮罩、主页横幅或阅读背景，则安全回退系统默认。
/// Compatibility cleanup after deletion: safely revert to system defaults if the deleted file was an active book, font, wallpaper/mask, home banner, or reading background.
static void file_manager_compat_after_delete(unsigned cat,const char *full_path,const char *name){
    if(cat==PN_FM_CAT_BOOKS){
        pn_catalog_index_invalidate(&catalog_index);recent_loaded=false;favorites_valid=false;read_marks_valid=false;pn_menu_cache_invalidate(&menu_cache);
        if(!strcmp(selected_path,full_path))selected_path[0]=0;
        if(last_read_known && !strcmp(last_read_book.path,full_path))last_read_known=false;
        if(shelf_covers && shelf_covers->has_last && !strcmp(shelf_covers->last.path,full_path))shelf_covers->has_last=false;
        if(data_ready){
            if(favorites_ensure()==PN_OK && pn_favorites_contains(favorites,full_path)){
                pn_media_lease_t lease={0};
                if(pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease)==PN_OK){
                    pn_journal_files_t jf;pn_journal_io_t io;bool fav=false;
                    if(pn_favorites_files(&jf,&data_media,&lease,"/data/progress",&io)==PN_OK)(void)pn_favorites_toggle(&io,&pool,full_path,&fav);
                    (void)pn_media_release(&data_media,&lease);favorites_valid=false;
                }
            }
            if(read_marks_ensure()==PN_OK && pn_read_marks_get(read_marks,full_path)!=PN_READ_MARK_AUTO){
                pn_media_lease_t lease={0};
                if(pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease)==PN_OK){
                    pn_journal_files_t jf;pn_journal_io_t io;
                    if(pn_read_marks_files(&jf,&data_media,&lease,"/data/progress",&io)==PN_OK)(void)pn_read_marks_set(&io,&pool,full_path,PN_READ_MARK_AUTO);
                    (void)pn_media_release(&data_media,&lease);read_marks_valid=false;
                }
            }
        }
    }else if(cat==PN_FM_CAT_FONTS){
        if(data_ready){
            pn_media_lease_t lease={0};
            if(pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease)==PN_OK){
                pn_journal_files_t jf;pn_journal_io_t io;pn_font_preferences_t fp;
                memset(&fp,0,sizeof fp);
                if(pn_font_preferences_system_files(&jf,&data_media,&lease,"/data/progress",&io)==PN_OK && pn_font_preferences_load(&io,&pool,NULL,&fp)==PN_OK){
                    bool ch=false;
                    if(fp.primary.kind==PN_FONT_FILE && !strcmp(fp.primary.path,full_path)){memset(&fp.primary,0,sizeof fp.primary);ch=true;}
                    if(fp.fallback.kind==PN_FONT_FILE && !strcmp(fp.fallback.path,full_path)){memset(&fp.fallback,0,sizeof fp.fallback);ch=true;}
                    if(ch)(void)pn_font_preferences_save(&io,&pool,NULL,&fp);
                }
                memset(&fp,0,sizeof fp);
                if(pn_font_preferences_files(&jf,&data_media,&lease,"/data/progress",NULL,&io)==PN_OK && pn_font_preferences_load(&io,&pool,NULL,&fp)==PN_OK){
                    bool ch=false;
                    if(fp.primary.kind==PN_FONT_FILE && !strcmp(fp.primary.path,full_path)){memset(&fp.primary,0,sizeof fp.primary);ch=true;}
                    if(fp.fallback.kind==PN_FONT_FILE && !strcmp(fp.fallback.path,full_path)){memset(&fp.fallback,0,sizeof fp.fallback);ch=true;}
                    if(ch)(void)pn_font_preferences_save(&io,&pool,NULL,&fp);
                }
                (void)pn_media_release(&data_media,&lease);
            }
        }
        menu_font_epoch++;pn_menu_cache_invalidate(&menu_cache);
    }else if(cat==PN_FM_CAT_WALLPAPERS || cat==PN_FM_CAT_BANNERS || cat==PN_FM_CAT_MASKS){
        home_prefs_ensure();
        if(name && *home_prefs.banner && !strcmp(home_prefs.banner,name)){
            home_prefs.banner[0]=0;
            if(data_ready){(void)pn_home_prefs_save_dir(&data_media,"/data/progress",&home_prefs);(void)pn_home_banner_cache_clear(&data_media,"/data/progress");}
            home_banner_release();pn_menu_cache_invalidate(&menu_cache);
        }
        if(mount_wallpaper()){
            pn_wallpaper_store_t store;pn_media_lease_t lease={0};
            if(pn_wallpaper_store_init(&store,&wallpaper_media,"/wallpaper/lock.a","/wallpaper/lock.b")==PN_OK && pn_media_acquire(&wallpaper_media,PN_MEDIA_WRITE,&lease)==PN_OK){
                pn_lock_selection_t sel={0};
                if(pn_wallpaper_load(&store,&lease,&sel,NULL)==PN_OK && sel.mode==PN_LOCK_CUSTOM && !strcmp(sel.source,full_path)){
                    pn_lock_selection_t def={.mode=PN_LOCK_DEFAULT};(void)pn_wallpaper_save(&store,&lease,&def,NULL);
                }
                (void)pn_wallpaper_mask_relocate(&store,&lease,full_path,NULL);
                pn_wallpaper_mask_close(&lock_mask);
                (void)pn_media_release(&wallpaper_media,&lease);
            }
        }
    }else if(cat==PN_FM_CAT_BACKGROUNDS){
        if(data_ready && name){
            pn_style_t st={0};
            if(pn_style_global_load(&data_media,"/data/progress",&st)==PN_OK && st.background && !strcmp(st.background_name,name)){
                st.background=0;st.background_name[0]=0;memset(&st.background_identity,0,sizeof st.background_identity);
                (void)pn_style_global_save(&data_media,"/data/progress",&st);
                global_style_loaded=false;
            }
        }
    }else if(cat==PN_FM_CAT_COVERS){
        covers_dirty=true;pn_menu_cache_invalidate(&menu_cache);
    }
}
static void file_manager_removed_book(void *ctx,const char *path){
    (void)ctx;const char *name=strrchr(path,'/');
    file_manager_compat_after_delete(PN_FM_CAT_BOOKS,path,name?name+1:path);
}
static void file_manager_compat_after_move(unsigned cat,const char *name,const char *old_path,const char *new_path){
    pn_catalog_index_invalidate(&catalog_index);recent_loaded=false;favorites_valid=false;read_marks_valid=false;pn_menu_cache_invalidate(&menu_cache);
    if(cat==PN_FM_CAT_BOOKS){
        if(!strcmp(selected_path,old_path))snprintf(selected_path,sizeof selected_path,"%s",new_path);
        if(last_read_known && !strcmp(last_read_book.path,old_path))last_read_known=false;
        if(shelf_covers && shelf_covers->has_last && !strcmp(shelf_covers->last.path,old_path))shelf_covers->has_last=false;
        return;
    }
    if(pn_file_manager_is_image_category(cat)){
        // 移动四类图片后同步更新正在使用的横幅缓存及壁纸/遮罩原图路径，避免移动后失效。
        // After moving an image across the 4 folders, refresh banner cache and keep active wallpaper/mask source paths valid.
        home_prefs_ensure();
        if(name && *home_prefs.banner && !strcmp(home_prefs.banner,name)){
            if(data_ready)(void)pn_home_banner_cache_clear(&data_media,"/data/progress");
            home_banner_release();
        }
        if(mount_wallpaper()){
            pn_wallpaper_store_t store;pn_media_lease_t lease={0};
            if(pn_wallpaper_store_init(&store,&wallpaper_media,"/wallpaper/lock.a","/wallpaper/lock.b")==PN_OK && pn_media_acquire(&wallpaper_media,PN_MEDIA_WRITE,&lease)==PN_OK){
                pn_lock_selection_t sel={0};
                if(pn_wallpaper_load(&store,&lease,&sel,NULL)==PN_OK && sel.mode==PN_LOCK_CUSTOM && !strcmp(sel.source,old_path)){
                    snprintf(sel.source,sizeof sel.source,"%s",new_path);
                    (void)pn_wallpaper_save(&store,&lease,&sel,NULL);
                }
                (void)pn_wallpaper_mask_relocate(&store,&lease,old_path,new_path);
                pn_wallpaper_mask_close(&lock_mask);
                (void)pn_media_release(&wallpaper_media,&lease);
            }
        }
    }
}
static void file_manager_open(void){
    if(!sd_media.available || usb.open || transfer.impl)return;
    file_manager_close();
    file_manager=pn_alloc_tagged(&pool,PN_MEM_UI,sizeof *file_manager);
    if(!file_manager){message("文件管理未打开","内存不足，请稍后重试");return;}
    storage_note(hub_storage,sizeof hub_storage);
    scan_dirs_ensure();
    pn_file_manager_init(file_manager,PN_SD_MOUNT,hub_storage);
    file_manager->scan_dirs=scan_dirs;
    hub_mode=false;shelf_mode=false;index_mode=false;search_mode=false;files_mode=true;status_page=true;
    file_manager_refresh();
}
static void file_manager_apply(int selection){
    if(!file_manager)return;
    file_manager->notice[0]=0;
    if(file_manager->view==PN_FM_VIEW_ROOT){
        if(selection==PN_FM_BACK){bool home=file_manager->return_home;file_manager_close();if(home){home_mode=true;show_shelf("",false);}else show_hub();return;}
        if(selection==PN_FM_EXT_OPEN){
            scan_dirs_ensure();
            file_manager->scan_dirs=scan_dirs;
            file_manager->ext_cat=0;
            file_manager->view=PN_FM_VIEW_EXT_LIST;
            (void)file_manager_paint();return;
        }
        if(selection>=PN_FM_CAT_BASE && selection<PN_FM_CAT_BASE+(int)PN_FM_CAT_COUNT){
            file_manager->category=(unsigned)(selection-PN_FM_CAT_BASE);
            file_manager->subpath[0]=0;file_manager->page=0;file_manager->view=PN_FM_VIEW_LIST;
            file_manager_refresh();
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_EXT_LIST){
        if(selection==PN_FM_BACK){file_manager->view=PN_FM_VIEW_ROOT;file_manager_refresh();return;}
        if(selection>=PN_FM_EXT_CAT_BASE && selection<PN_FM_EXT_CAT_BASE+(int)PN_SCAN_CAT_COUNT){
            file_manager->ext_cat=(unsigned)(selection-PN_FM_EXT_CAT_BASE);
            (void)file_manager_paint();return;
        }
        if(selection==PN_FM_EXT_BROWSE){
            file_manager->browse_rel[0]=0;file_manager->browse_page=0;
            file_manager->view=PN_FM_VIEW_EXT_BROWSE;
            file_manager_refresh();return;
        }
        if(selection>=PN_FM_EXT_DEL_BASE && selection<PN_FM_EXT_DEL_BASE+(int)PN_SCAN_DIR_MAX){
            pn_scan_cat_t cat=(pn_scan_cat_t)file_manager->ext_cat;
            size_t idx=(size_t)(selection-PN_FM_EXT_DEL_BASE);
            pn_scan_dirs_t next=scan_dirs;
            if(pn_scan_dirs_remove(&next,cat,idx)==PN_OK){
                pn_status_t sv=data_ready?pn_scan_dirs_save_cat(&data_media,"/data/progress",cat,&next):PN_UNSUPPORTED;
                if(sv==PN_OK){
                    scan_dirs=next;pn_scan_dirs_set_active(&scan_dirs,PN_SD_MOUNT);
                    file_manager->scan_dirs=scan_dirs;
                    pn_catalog_index_invalidate(&catalog_index);pn_menu_cache_invalidate(&menu_cache);recent_loaded=false;
                    shelf_folder_index=0;
                    snprintf(file_manager->notice,sizeof file_manager->notice,"已移出外部目录（卡上原文件未删除）");
                }else snprintf(file_manager->notice,sizeof file_manager->notice,"保存失败，请重试");
            }
            (void)file_manager_paint();return;
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_EXT_BROWSE){
        if(selection==PN_FM_BACK){
            if(*file_manager->browse_rel){
                char *slash=strrchr(file_manager->browse_rel,'/');
                if(slash)*slash=0;else file_manager->browse_rel[0]=0;
                file_manager->browse_page=0;file_manager_refresh();
            }else{
                file_manager->view=PN_FM_VIEW_EXT_LIST;(void)file_manager_paint();
            }
            return;
        }
        if(selection==PN_FM_PREV && file_manager->browse_page>0){file_manager->browse_page--;file_manager_refresh();return;}
        if(selection==PN_FM_NEXT){file_manager->browse_page++;file_manager_refresh();return;}
        if(selection>=PN_FM_BROWSE_BASE && selection<PN_FM_BROWSE_BASE+(int)file_manager->browse_count){
            const char *leaf=file_manager->browse_items[selection-PN_FM_BROWSE_BASE];
            char joined[PN_SCAN_REL_MAX];
            int n=*file_manager->browse_rel?snprintf(joined,sizeof joined,"%s/%s",file_manager->browse_rel,leaf):snprintf(joined,sizeof joined,"%s",leaf);
            if(n>0 && (size_t)n<sizeof joined){
                strcpy(file_manager->browse_rel,joined);file_manager->browse_page=0;
                file_manager_refresh();
            }else{
                snprintf(file_manager->notice,sizeof file_manager->notice,"目录路径过长，请选择更浅层级");
                (void)file_manager_paint();
            }
            return;
        }
        if(selection==PN_FM_EXT_PICK){
            pn_scan_cat_t cat=(pn_scan_cat_t)file_manager->ext_cat;
            pn_scan_dirs_t next=scan_dirs;
            pn_status_t add_st=pn_scan_dirs_add(&next,cat,file_manager->browse_rel);
            if(add_st==PN_OK){
                pn_status_t sv=data_ready?pn_scan_dirs_save_cat(&data_media,"/data/progress",cat,&next):PN_UNSUPPORTED;
                if(sv==PN_OK){
                    scan_dirs=next;pn_scan_dirs_set_active(&scan_dirs,PN_SD_MOUNT);
                    file_manager->scan_dirs=scan_dirs;
                    pn_catalog_index_invalidate(&catalog_index);pn_menu_cache_invalidate(&menu_cache);recent_loaded=false;
                    shelf_folder_index=0;
                    file_manager->view=PN_FM_VIEW_EXT_LIST;
                    snprintf(file_manager->notice,sizeof file_manager->notice,"已添加外部目录：%.48s",file_manager->browse_rel);
                }else snprintf(file_manager->notice,sizeof file_manager->notice,"保存失败，请重试");
            }
            (void)file_manager_paint();return;
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_LIST){
        if(selection==PN_FM_BACK){
            if(*file_manager->subpath){file_manager->subpath[0]=0;file_manager->page=0;file_manager_refresh();}
            else{file_manager->view=PN_FM_VIEW_ROOT;file_manager_refresh();}
            return;
        }
        if(selection==PN_FM_MKDIR_OPEN){
            file_manager->renaming=false;file_manager->input[0]=0;pn_keyboard_set_ime(&file_manager->keyboard,true,true);file_manager->view=PN_FM_VIEW_MKDIR;
            (void)file_manager_paint();return;
        }
        if(selection==PN_FM_PREV && file_manager->page>0){file_manager->page--;file_manager_refresh();return;}
        if(selection==PN_FM_NEXT){file_manager->page++;file_manager_refresh();return;}
        if(selection==PN_FM_DELETE_DIR && *file_manager->subpath && file_manager->category==PN_FM_CAT_BOOKS){
            file_manager->delete_current_dir=true;file_manager->view=PN_FM_VIEW_CONFIRM;(void)file_manager_paint();return;
        }
        if(selection>=PN_FM_ITEM_BASE && selection<PN_FM_ITEM_BASE+(int)file_manager->count){
            const pn_fm_entry_t *e=&file_manager->items[selection-PN_FM_ITEM_BASE];
            if(e->is_dir){snprintf(file_manager->subpath,sizeof file_manager->subpath,"%s",e->name);file_manager->page=0;file_manager_refresh();}
            else{file_manager->selected=*e;file_manager->delete_current_dir=false;file_manager->view=PN_FM_VIEW_ACTIONS;(void)file_manager_paint();}
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_ACTIONS){
        if(selection==PN_FM_ACT_CANCEL || selection==PN_FM_BACK){file_manager->view=PN_FM_VIEW_LIST;(void)file_manager_paint();return;}
        if(selection==PN_FM_ACT_RENAME && !file_manager->selected.protected_item){pn_file_manager_edit_name(file_manager);(void)file_manager_paint();return;}
        if(selection==PN_FM_ACT_OPEN && file_manager->category==PN_FM_CAT_BOOKS && file_manager->selected.readable_book){
            char full[PN_FM_PATH_MAX];
            if(pn_file_manager_build_path(file_manager,file_manager->selected.name,full,sizeof full)==PN_OK){
                const char *dot=strrchr(full,'.');
                selected_format=pn_cbz_path(dot)?PN_BOOK_CBZ:(dot && (!strcmp(dot,".epub") || !strcmp(dot,".EPUB")))?PN_BOOK_EPUB:PN_BOOK_TXT;
                snprintf(selected_path,sizeof selected_path,"%s",full);
                selected_identified=false;selected_size=0;
                file_manager_close();start_reader();
            }
            return;
        }
        if(selection==PN_FM_ACT_MOVE && (file_manager->category==PN_FM_CAT_BOOKS || pn_file_manager_is_image_category(file_manager->category))){
            file_manager->move_page=0;file_manager->view=PN_FM_VIEW_MOVE;file_manager_refresh();return;
        }
        if(selection==PN_FM_ACT_DELETE && !file_manager->selected.protected_item){
            file_manager->delete_current_dir=false;file_manager->view=PN_FM_VIEW_CONFIRM;(void)file_manager_paint();return;
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_MOVE){
        if(selection==PN_FM_BACK){file_manager->view=PN_FM_VIEW_ACTIONS;(void)file_manager_paint();return;}
        if(selection==PN_FM_PREV && file_manager->move_page>0){file_manager->move_page--;file_manager_refresh();return;}
        if(selection==PN_FM_NEXT){file_manager->move_page++;file_manager_refresh();return;}
        if(selection>=PN_FM_MOVE_BASE && selection<PN_FM_MOVE_BASE+(int)file_manager->move_count){
            char target[PN_FM_SUBPATH_MAX];snprintf(target,sizeof target,"%s",file_manager->move_targets[selection-PN_FM_MOVE_BASE]);
            file_manager->deleting=true;(void)file_manager_paint();
            resource_previews_close();
            pn_status_t st=stop_reader()?PN_OK:PN_BUSY;pn_media_lease_t lease={0};
            if(st==PN_OK){st=system_font_release()?pn_media_acquire(&sd_media,PN_MEDIA_WRITE,&lease):PN_BUSY;}
            char old_p[PN_FM_PATH_MAX]={0},new_p[PN_FM_PATH_MAX]={0};
            if(st==PN_OK){st=pn_file_manager_move(file_manager,&sd_media,&lease,file_manager->selected.name,target,old_p,sizeof old_p,new_p,sizeof new_p);(void)pn_media_release(&sd_media,&lease);}
            file_manager->deleting=false;
            if(st==PN_OK){
                file_manager_compat_after_move(file_manager->category,file_manager->selected.name,old_p,new_p);
                system_font_ready();
                file_manager->view=PN_FM_VIEW_LIST;
                const char *img_lbl=pn_file_manager_move_target_label(target);
                snprintf(file_manager->notice,sizeof file_manager->notice,"已移动到 %.60s",img_lbl?img_lbl:(*target?target:"图书根目录"));
                file_manager_refresh();
            }else{
                system_font_ready();
                snprintf(file_manager->notice,sizeof file_manager->notice,"%s",st==PN_BUSY?"目标目录已有同名文件":"移动失败，原文件未改动");
                (void)file_manager_paint();
            }
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_MKDIR){
        if(selection==PN_FM_BACK){file_manager->view=PN_FM_VIEW_LIST;file_manager_refresh();return;}
        if(selection==PN_FM_MKDIR_CLEAR){file_manager->input[0]=0;file_manager->keyboard.pinyin[0]=0;file_manager->keyboard.cand_page=0;(void)file_manager_paint();return;}
        {bool kb_changed=false;if(pn_file_manager_apply_kb(file_manager,selection,&kb_changed)){if(kb_changed)(void)file_manager_paint();return;}}
        const char *folder=NULL;
        if(selection==PN_FM_MKDIR_COMMIT){(void)pn_keyboard_flush(&file_manager->keyboard,file_manager->input,sizeof file_manager->input,file_manager->renaming?sizeof file_manager->input-1:48u);if(*file_manager->input)folder=file_manager->input;}
        else if(selection>=PN_FM_PRESET_BASE && selection<PN_FM_PRESET_BASE+(int)PN_FM_PRESET_COUNT)folder=pn_file_manager_preset_name((unsigned)(selection-PN_FM_PRESET_BASE));
        if(folder){
            resource_previews_close();
            pn_status_t st=stop_reader()?PN_OK:PN_BUSY;pn_media_lease_t lease={0};
            if(st==PN_OK){st=system_font_release()?pn_media_acquire(&sd_media,PN_MEDIA_WRITE,&lease):PN_BUSY;}
            bool rename_file=file_manager->renaming;
            char old_path[PN_FM_PATH_MAX],new_path[PN_FM_PATH_MAX];
            if(st==PN_OK){st=rename_file?pn_file_manager_rename(file_manager,&sd_media,&lease,folder,old_path,new_path):
                                         pn_file_manager_mkdir(file_manager,&sd_media,&lease,folder);(void)pn_media_release(&sd_media,&lease);}
            system_font_ready();
            if(st==PN_OK){
                file_manager->view=PN_FM_VIEW_LIST;
                if(rename_file && strcmp(old_path,new_path)){
                    if(file_manager->category==PN_FM_CAT_BOOKS || pn_file_manager_is_image_category(file_manager->category))
                        file_manager_compat_after_move(file_manager->category,file_manager->selected.name,old_path,new_path);
                    else file_manager_compat_after_delete(file_manager->category,old_path,file_manager->selected.name);
                }
                snprintf(file_manager->notice,sizeof file_manager->notice,rename_file?"已改名为「%.48s」":"已创建文件夹「%.48s」",folder);
                if(rename_file && file_manager->category==PN_FM_CAT_BOOKS && strcmp(old_path,new_path) &&
                   pn_file_manager_repath_book(&data_media,"/data/progress",&pool,old_path,new_path)!=PN_OK)
                    snprintf(file_manager->notice,sizeof file_manager->notice,"文件已改名，阅读记录同步失败");
                file_manager_refresh();
            }else{
                snprintf(file_manager->notice,sizeof file_manager->notice,"%s",st==PN_BUSY?"名称已存在":st==PN_INVALID?"名称包含非法字符":"未能保存名称，请重试");
                (void)file_manager_paint();
            }
        }
        return;
    }
    if(file_manager->view==PN_FM_VIEW_CONFIRM){
        if(selection==PN_FM_CONFIRM_CANCEL || selection==PN_FM_BACK){
            if(file_manager->return_to_shelf){file_manager_close();show_shelf("",false);return;}
            file_manager->view=file_manager->delete_current_dir?PN_FM_VIEW_LIST:PN_FM_VIEW_ACTIONS;(void)file_manager_paint();return;}
        if(selection==PN_FM_CONFIRM_DELETE){
            file_manager->deleting=true;(void)file_manager_paint();
            resource_previews_close();
            pn_status_t st=stop_reader()?PN_OK:PN_BUSY;pn_media_lease_t lease={0};
            if(st==PN_OK){st=system_font_release()?pn_media_acquire(&sd_media,PN_MEDIA_WRITE,&lease):PN_BUSY;}
            char del_path[PN_FM_PATH_MAX]={0};
            bool del_dir=file_manager->delete_current_dir;
            unsigned cat=file_manager->category;
            char del_name[PN_FM_NAME_MAX];snprintf(del_name,sizeof del_name,"%s",del_dir?file_manager->subpath:file_manager->selected.name);
            if(st==PN_OK){st=del_dir?pn_file_manager_delete_folder(file_manager,&sd_media,&lease,file_manager_removed_book,NULL):pn_file_manager_delete(file_manager,&sd_media,&lease,file_manager->selected.name,false,del_path,sizeof del_path);(void)pn_media_release(&sd_media,&lease);}
            file_manager->deleting=false;
            if(st==PN_OK){
                if(!del_dir)file_manager_compat_after_delete(cat,del_path,del_name);
                system_font_ready();
                if(del_dir){file_manager->subpath[0]=0;shelf_folder_index=0;pn_catalog_index_invalidate(&catalog_index);}
                if(file_manager->return_to_shelf){file_manager_close();show_shelf("",false);return;}
                file_manager->delete_current_dir=false;
                file_manager->view=PN_FM_VIEW_LIST;
                snprintf(file_manager->notice,sizeof file_manager->notice,"%s",del_dir?"已删除文件夹及其内容":"已删除，如正在使用已回退默认");
                file_manager_refresh();
            }else{
                system_font_ready();
                snprintf(file_manager->notice,sizeof file_manager->notice,"%s",st==PN_UNSUPPORTED?"系统保留文件不可删除":del_dir?"删除未完成，请返回核对剩余内容":"删除失败，请重试");
                (void)file_manager_paint();
            }
        }
    }
}
/// 传书一级页：按实际能力列出通道。/ Transfer root tab listing channels by real capability.
static void show_hub(void){
    if(transfer.impl || online_assets.impl || usb.open)return;
    file_manager_close();system_font_ready();
    refresh_network_name();storage_note(hub_storage,sizeof hub_storage);
    pn_device_usb_port_t usb_port=pn_device_usb_board_port();
    hub_info=(pn_transfer_hub_info_t){.hotspot=true,.lan=*saved_network!=0,.online=*saved_network!=0 && sd_media.available,.usb=usb_port.start!=NULL,.storage_manage=sd_media.available,.lan_name=saved_network,.storage=hub_storage};
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,28);
    if(status==PN_OK)status=pn_transfer_hub_render(&font,&frame,&hub_info);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    if(status==PN_OK){shelf_mode=false;index_mode=false;search_mode=false;hub_mode=true;status_page=true;}
    else message("传书页未打开","稍后重试");
}
/// USB状态页仅使用内置字体；TF移交期间不可访问外置资源。/ USB status uses built-in fonts only; external resources are forbidden during TF handoff.
static void paint_usb(void){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,PN_HW_FRAME_BYTES);pn_frame_t f;pn_font_t font={0};
    pn_status_t s=pn_frame_bind(&f,pixels,PN_HW_FRAME_BYTES,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(s==PN_OK)s=management_font_begin(&font,28);
    if(s==PN_OK)s=pn_usb_view_render(&usb_view,&font,&f);
    if(s==PN_OK)s=present(NULL,&f,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    if(s==PN_OK){last_usb_view=usb_view;usb_draw_at=now_ms();}
}
/// 保存并关闭全部TF消费者，再取得USB独占；没有插线也可等待枚举。/ Save/close all TF consumers before exclusive USB ownership, allowing enumeration wait without a cable.
static void begin_usb(void){
    resource_previews_close();
    if(usb.open || transfer.impl || online_assets.impl || time_sync.impl || ota.impl || wifi_probe.impl)return;
    if(!stop_reader())return;
    pn_device_ble_diag_t ble_diag={0};pn_device_ble_diag_snapshot(&ble_diag);
    pn_device_usb_diag_mark(PN_USB_DIAG_BEGIN_USB,0,ble_diag.stack_running);
    // 进入 USB 传输前同步停止蓝牙翻页器，减少片内内存与射频峰值电流竞争，与界面文案保持一致。
    // Synchronously stop BLE before USB transfer to reduce internal RAM and RF current contention, matching the UI copy.
    (void)pn_device_ble_prepare_sleep(2500u);usb_ble_paused=true;
    pn_device_usb_diag_mark(PN_USB_DIAG_BLE_STOPPED,0,ble_diag.stack_running);
    pn_wallpaper_mask_close(&lock_mask);pn_wallpaper_ui_close(&wallpaper_ui);pn_font_manage_close(&font_manage);pn_settings_ui_close(&settings_ui);file_manager_close();
    pn_catalog_index_close(&catalog_index);covers_inactive=true;cover_drop(NULL);
    pn_w_handoff_font_prepare(&pool);
    if(!system_font_release()){
        pn_w_handoff_font_close();
        if(usb_ble_paused){pn_device_ble_resume_from_sleep(false,now_ms());usb_ble_paused=false;}
        pn_device_usb_diag_mark(PN_USB_DIAG_USB_FAILED,(int32_t)PN_BUSY,false);
        return;
    }
    pn_device_usb_diag_mark(PN_USB_DIAG_FONT_HANDOFF,0,false);
    pn_status_t s=pn_device_usb_open(&usb,&sd_media,pn_device_usb_board_port());
    if(s!=PN_OK){
        if(usb_ble_paused){pn_device_ble_resume_from_sleep(false,now_ms());usb_ble_paused=false;}
        pn_device_usb_diag_mark(PN_USB_DIAG_USB_FAILED,(int32_t)s,false);
        message("USB 未开启","存储卡不可用或仍被占用，请重试");
        return;
    }
    usb_return=usb_lock=usb_home=false;hub_mode=shelf_mode=index_mode=search_mode=reading_menu=false;status_page=true;sd_recovery.pending=false;
    usb_view=(pn_usb_view_t){.starting=true};last_usb_view=(pn_usb_view_t){0};paint_usb();
    pn_device_usb_diag_mark(PN_USB_DIAG_PAINT_PREP,0,false);
    // 准备页首刷完成后先关断墨水屏高压轨，错开后续 SDMMC 重初始化与 USB OTG PHY 上电峰值电流。
    // Power off display HV rails after the prep paint so SDMMC re-init and USB OTG PHY startup avoid overlapping peak current.
    (void)pn_device_async_off(&async_port);
    pn_device_usb_diag_mark(PN_USB_DIAG_RAILS_OFF,0,false);
}
/// 仅完整停止屏障后返回；失败保留入口重试，不提前恢复卡或休眠。/ Return only after the complete barrier; failures retain retry access without early card access or sleep.
static void tick_usb(uint64_t now){
    if(!usb.stop_requested && pn_device_card_presence()==PN_STALE_MEDIA){usb_return=true;pn_device_usb_request_stop(&usb);}
    pn_device_usb_phase_t before=usb.phase;(void)pn_device_usb_poll(&usb,now);
    if(before!=usb.phase){
        ESP_LOGI(TAG,"USB phase=%d error=%d released=%d",(int)usb.phase,(int)usb.error,(int)usb.released);
        if(usb.phase==PN_USB_READY)pn_device_usb_diag_mark(PN_USB_DIAG_USB_READY,0,false);
        else if(usb.phase==PN_USB_FAILED)pn_device_usb_diag_mark(PN_USB_DIAG_USB_FAILED,(int32_t)usb.error,false);
    }
    usb_view=(pn_usb_view_t){.starting=usb.phase==PN_USB_STARTING,.connected=usb.phase==PN_USB_READY && usb.port.connected(usb.port.ctx),.stopping=usb.phase==PN_USB_STOPPING || usb.phase==PN_USB_RESTORING,.failed=usb.phase==PN_USB_FAILED,.released=usb.released};
    if(usb.released && usb_return){
        pn_status_t error=usb.error;if(pn_device_usb_close(&usb)!=PN_OK)return;
        bool resume_ble=usb_ble_paused && !usb_lock;
        usb_ble_paused=false;
        scene_released=true;
        favorites_valid=false;recent_loaded=false;last_read_known=false;selected_identified=false;pn_catalog_index_invalidate(&catalog_index);
        if(resume_ble)pn_device_ble_resume_from_sleep(false,now_ms());
        pn_async_scope_t returned;pn_async_begin(&async_port.input,&returned,false);
        if(error!=PN_OK)message("USB 已停止，卡未恢复","保留阅读记录，插卡后重试");
        else if(usb_lock){usb_lock=false;lock_and_sleep("USB 已停止，按电源键继续");}
        else if(usb_home){usb_home=false;home_mode=true;selected_path[0]=0;show_shelf("",false);}
        else show_hub();
        pn_async_end(&returned);return;
    }
    if(now-usb_draw_at>=500 && memcmp(&usb_view,&last_usb_view,sizeof usb_view)){paint_usb();pn_device_usb_diag_mark(PN_USB_DIAG_PAINT_READY,0,false);}
}
static void show_index(void){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,40);
    if(status==PN_OK)status=pn_shelf_index_render(&font,&frame);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    if(status==PN_OK){index_mode=true;shelf_mode=false;status_page=true;}
}
static void show_stats(void){
    if(!reading_stats.media && data_ready)(void)reading_stats_bind();
    if(reading_stats.media)(void)pn_reading_stats_load(&reading_stats);
    (void)load_recent();(void)read_marks_ensure();
    pn_stats_view_t view={0};
    uint64_t utc=0;bool dated=reading_stats_clock(now_ms(),&utc);
    view.summary=pn_reading_stats_summary(&reading_stats,dated,utc);
    view.summary.known=view.summary.known && shelf_covers && shelf_covers->has_last && shelf_covers->last.identified && !memcmp(shelf_covers->last.expected.sha256,reading_stats.book.id.sha256,32);
    unsigned year,month,day,weekday;
    if(dated && pn_bookmark_lock_date((uint32_t)(utc/1000u),&year,&month,&day,&weekday)){
        view.summary.dated=true;view.summary.weekday=weekday;
        snprintf(view.date_label,sizeof view.date_label,"%u年%u月%u日 · 周%s",year,month,day,((const char *const[]){"一","二","三","四","五","六","日"})[weekday]);
    }
    if(shelf_covers && shelf_covers->has_last){
        if(*shelf_covers->display[PN_COVER_SLOT_LAST].title)snprintf(view.current_title,sizeof view.current_title,"%.127s",shelf_covers->display[PN_COVER_SLOT_LAST].title);
        else snprintf(view.current_title,sizeof view.current_title,"%.127s",shelf_covers->last.name);
    }
    view.recent=recent_loaded?recent_snapshot:NULL;
    view.read_marks=read_marks_valid?read_marks:NULL;
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,24):PN_NO_MEMORY;
    if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(status==PN_OK)status=pn_stats_view_render(&view,&font,&frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    if(status==PN_OK){stats_mode=true;shelf_mode=false;status_page=false;}else message("阅读数据未打开","请重试");
}
/// 渲染并呈现全局「我的摘录」界面。/ Render and present the global "My Excerpts" UI.
static void show_excerpts_render(void){
    if(excerpts_ui.mode==PN_EXUI_CLOSED)return;
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,24):PN_NO_MEMORY;
    if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(status==PN_OK)status=pn_excerpts_ui_render(&excerpts_ui,&font,&frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    management_font_end(&font);pn_free(pixels);
    if(status!=PN_OK){pn_excerpts_ui_close(&excerpts_ui);message("摘录页未打开","请重试");}
    else{shelf_mode=false;status_page=false;}
}
/// 扫描全部书籍的高亮摘录日志并打开全局「我的摘录」界面。/ Scan all books' highlight journals and open the global "My Excerpts" UI.
static void show_excerpts(void){
    (void)load_recent();
    pn_status_t s=data_ready?pn_excerpts_ui_open(&excerpts_ui,&pool,&data_media,"/data/progress",recent_loaded?recent_snapshot:NULL):PN_UNSUPPORTED;
    if(s!=PN_OK){message("无法读取摘录","内部存储暂不可用");return;}
    show_excerpts_render();
}
/// 屏下三键：阅读KEY1/3翻页、KEY2短按回书架主页、长按KEY2开工具栏；书架KEY1/3翻书目页；工具栏KEY2关闭。/ Touch keys: reading KEY1/3 turn pages, short KEY2 returns to the shelf home and long KEY2 opens the toolbar; shelf KEY1/3 page the catalog; toolbar KEY2 closes.
/// 当前书不可用的工具栏入口：TXT没有目录，搜索尚未实现。/ Toolbar entries unavailable for the current book: TXT has no TOC and search is not implemented.
static unsigned tool_unavailable(void){return epub.impl?0u:1u;}
static char toolbar_ble_drawn[64]; ///< 最后呈现的蓝牙状态 / Last shown Bluetooth status
/// 构建阅读工具栏顶部信息条快照（书名、进度与一键书签状态）。/ Build reader toolbar top-bar snapshot (title, progress and quick-bookmark state).
static void toolbar_top_info(pn_toolbar_top_t *out,char title_buf[128]){
    memset(out,0,sizeof *out);title_buf[0]=0;
    const char *src=selected_path;
    if(shelf_covers && shelf_covers->has_last && !strcmp(shelf_covers->last.path,selected_path) && *shelf_covers->display[PN_COVER_SLOT_LAST].title)src=shelf_covers->display[PN_COVER_SLOT_LAST].title;
    else{const char *slash=strrchr(selected_path,'/');if(slash)src=slash+1;}
    pn_reader_toolbar_title(title_buf,src);
    char *dot=strrchr(title_buf,'.');
    if(dot && (!strcmp(dot,".txt") || !strcmp(dot,".TXT") || !strcmp(dot,".epub") || !strcmp(dot,".EPUB") || pn_cbz_path(dot)))*dot=0;
    unsigned basis=0;size_t sec=0,cnt=0;
    bool has_pct=epub.impl?(pn_epub_app_percent(&epub,&basis,&sec,&cnt)==PN_OK):(pn_reader_app_percent(&reader,&basis)==PN_OK);
    out->title=title_buf;out->basis=has_pct?(int)basis:-1;out->bookmarked=toolbar_bookmarked;out->quick_bookmark=true;out->comic=pn_epub_app_comic_action(&epub);
}
/// 在最近一页上叠加工具栏并呈现；失败时保持原页面。/ Overlay the toolbar on the latest page and present it; the page stays on failure.
static void toolbar_show_notice(const char *override_notice){
    if(!reader_active() || status_page || !page_copy)return;
    pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t status=pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,34):PN_INVALID;
    if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(status==PN_OK){
        pn_toolbar_top_t top;char title_buf[128];toolbar_top_info(&top,title_buf);
        const char *bt_msg=pn_device_ble_toolbar_status();
        top.ble_status=pn_device_ble_is_compiled()?bt_msg:NULL;
        top.shake_status=pn_reader_toolbar_shake_status(&gesture_prefs);
        const char *msg=override_notice?override_notice:progress_save_failed?"保存失败，当前页保留，稍后重试":reader_notice;
        toolbar_open=true;
        status=pn_reader_toolbar_present_ex(&pool,&font,&frame,tool_unavailable(),msg,&top,present,NULL);
        if(status!=PN_OK)toolbar_open=false;
        else snprintf(toolbar_ble_drawn,sizeof toolbar_ble_drawn,"%s",bt_msg);
    }
    pn_w_font_scope_end(&scope);management_font_end(&font);if(status!=PN_OK)ESP_LOGW(TAG,"Toolbar: %d",(int)status);
}
static void toolbar_show(void){
    if(toolbar_open)return;
    toolbar_bookmarked=false;
    toolbar_show_notice(NULL);
}
/// 关闭工具栏并恢复原页面；强刷传PN_REFRESH_GC16。/ Close the toolbar and restore the page; pass PN_REFRESH_GC16 for a full refresh.
static void toolbar_close(pn_refresh_t profile){
    toolbar_open=false;if(!page_copy)return;
    // 工具栏清屏在旧视图用途下恢复正文，显式借用阅读用途直至显示回执；普通关闭仍沿原路径。/ A toolbar clean restores the body before the view purpose updates; borrow the reading purpose through receipt, leaving ordinary closure unchanged.
    bool restore_reading=profile==PN_REFRESH_GC16 && !atomic_exchange(&reading_presentation,true);
    pn_frame_t frame;if(pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()) && present(NULL,&frame,profile)!=PN_OK)ESP_LOGW(TAG,"Toolbar close failed");
    if(restore_reading)atomic_store(&reading_presentation,false);
}
/// 打开离线词典界面：长按正文提取屏幕坐标处候选词，工具栏“查词”直接进入手动搜索。
/// Open offline dictionary UI: extract tapped candidates on long-press, or open manual search from the toolbar.
static void dict_open_selection(int x,int y,bool open_search,const pn_highlight_t *selection){
    char cands[PN_DICT_UI_CAND_MAX][PN_DICT_WORD_MAX];
    size_t count=0;
    if(selection && *selection->text){snprintf(cands[0],sizeof cands[0],"%s",selection->text);count=1;}
    else if(!open_search){
        pn_status_t ws=epub.impl?pn_epub_app_word_at(&epub,x,y,cands,PN_DICT_UI_CAND_MAX,&count):pn_reader_app_word_at(&reader,x,y,cands,PN_DICT_UI_CAND_MAX,&count);
        if(ws!=PN_OK)count=0;
    }
    pn_frame_t page_frame={0};
    pn_dict_ui_options_t opt={
        .selection=selection,.anchor_x=open_search?0:x,
        .anchor_y=open_search?0:y,
        .page_frame=(page_copy && pn_frame_bind(&page_frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()))?&page_frame:NULL,
        .pref_media=data_ready?&data_media:NULL,
        .pref_dir=data_ready?"/data/progress":NULL
    };
    pn_status_t status=pn_dict_ui_open_ex(&dict_ui,&pool,epub.impl?NULL:&reader,epub.impl?&epub:NULL,PN_SD_MOUNT "/" PN_SD_DICTS,(const char (*)[PN_DICT_WORD_MAX])cands,count,open_search || count==0,&opt,present,NULL);
    if(status!=PN_OK)ESP_LOGW(TAG,"Dict UI open: %d",(int)status);
}
static void dict_open_at(int x,int y,bool open_search){dict_open_selection(x,y,open_search,NULL);}
/// 在已显示阅读页上局部叠加渲染 EPUB 脚注弹窗。/ Overlay and locally present the active EPUB footnote popup on top of the current reading page.
static pn_status_t footnote_present(void){
    if(!footnote_ui.active || !reader_active() || status_page || !page_copy)return PN_EMPTY;
    pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t status=pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height())?management_font_begin(&font,30):PN_INVALID;
    if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(status==PN_OK)status=pn_footnote_ui_present(&footnote_ui,&pool,&font,&frame,present,NULL);
    pn_w_font_scope_end(&scope);management_font_end(&font);
    if(status!=PN_OK)ESP_LOGW(TAG,"Footnote present: %d",(int)status);
    return status;
}
/// 关闭脚注弹窗并局部恢复原阅读页。/ Close the footnote popup and locally restore the reading page.
static void footnote_close(bool repaint){
    if(!footnote_ui.active)return;
    pn_footnote_ui_close(&footnote_ui);
    if(!repaint || !page_copy)return;
    pn_frame_t frame;
    if(pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()) && present(NULL,&frame,PN_REFRESH_GL16)!=PN_OK)
        ESP_LOGW(TAG,"Footnote close failed");
}
/// 点按 EPUB 正文坐标：若命中脚注标记则弹出注释浮层，返回 true 拦截翻页。
/// Tap an EPUB body coordinate: if a footnote marker is hit, present the popup and return true to suppress page turn.
static bool footnote_open_at(int x,int y){
    if(!epub.impl || !page_copy || status_page)return false;
    char *buf=pn_alloc_tagged(&pool,PN_MEM_UI,PN_FOOTNOTE_TEXT_MAX);
    if(!buf)return false;
    pn_epub_footnote_t meta={0};size_t len=0;
    pn_status_t status=pn_epub_app_footnote_at(&epub,x,y,&meta,buf,PN_FOOTNOTE_TEXT_MAX,&len);
    if(status==PN_OK)status=pn_footnote_ui_open(&footnote_ui,&pool,&meta,buf,len);
    pn_free(buf);
    if(status!=PN_OK)return false;
    if(footnote_present()!=PN_OK){pn_footnote_ui_close(&footnote_ui);return false;}
    return true;
}
/// 关闭弹窗并跳转到脚注锚点位置（保留返回原页入口）。/ Close popup and jump to the footnote anchor while preserving the return-to-origin anchor.
static void footnote_jump(uint64_t now){
    const pn_epub_footnote_t *src=pn_footnote_ui_meta(&footnote_ui);
    if(!src || !epub.impl){footnote_close(true);return;}
    pn_epub_footnote_t meta=*src;
    pn_footnote_ui_close(&footnote_ui);
    atomic_store(&reading_background,active_has_reading_background());
    atomic_store(&reading_presentation,true);
    pn_status_t status=pn_epub_app_footnote_jump(&epub,&meta,now,present,NULL);
    atomic_store(&reading_presentation,false);
    atomic_store(&reading_background,false);
    if(status!=PN_OK){
        ESP_LOGW(TAG,"Footnote jump failed: %d",(int)status);
        pn_frame_t frame;
        if(page_copy && pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()))(void)present(NULL,&frame,PN_REFRESH_GL16);
    }
}
/// 在已显示阅读页副本上叠加绘制正文长按双选浮条「摘录 | 查词」。
/// Overlay and present the body long-press dual action pill ("Excerpt | Dict") over the reading page copy.
static pn_status_t lp_menu_present(void){
    if(!lp_menu.active || !reader_active() || status_page || !page_copy)return PN_EMPTY;
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;pn_font_t font={0};pn_w_font_scope_t scope={0};
    pn_status_t status=pixels && pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
    if(status==PN_OK){memcpy(pixels,page_copy,342u*1216u);status=management_font_begin(&font,26);}
    if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
    if(status==PN_OK && lp_menu.dragged){
        pn_highlight_t selection;
        status=epub.impl?pn_epub_app_select_text(&epub,lp_menu.anchor_x,lp_menu.anchor_y,lp_menu.end_x,lp_menu.end_y,&selection,&frame):
                         pn_reader_app_select_text(&reader,lp_menu.anchor_x,lp_menu.anchor_y,lp_menu.end_x,lp_menu.end_y,&selection,&frame);
    }
    if(status==PN_OK)status=pn_lp_menu_render(&lp_menu,&font,&frame);
    pn_w_font_scope_end(&scope);management_font_end(&font);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    pn_free(pixels);
    if(status!=PN_OK)ESP_LOGW(TAG,"LP menu present: %d",(int)status);
    return status;
}
/// 关闭正文长按双选浮条；repaint 为真时恢复原阅读页。
/// Close the body long-press dual action pill; restore the reading page when repaint is true.
static void lp_menu_drag(int x,int y){
    if(!lp_menu.dragged && abs(x-lp_menu.anchor_x)<16 && abs(y-lp_menu.anchor_y)<16)return;
    pn_highlight_t selection;
    pn_status_t st=epub.impl?pn_epub_app_select_text(&epub,lp_menu.anchor_x,lp_menu.anchor_y,x,y,&selection,NULL):
                            pn_reader_app_select_text(&reader,lp_menu.anchor_x,lp_menu.anchor_y,x,y,&selection,NULL);
    if(st!=PN_OK || (lp_menu.dragged && selection.start==lp_menu.selected.start && selection.end==lp_menu.selected.end && selection.start_run==lp_menu.selected.start_run && selection.end_run==lp_menu.selected.end_run))return;
    lp_menu.highlighted=epub.impl?pn_epub_app_selection_highlighted(&epub,&selection):pn_reader_app_selection_highlighted(&reader,&selection);
    lp_menu.end_x=x;lp_menu.end_y=y;lp_menu.selected=selection;lp_menu.dragged=true;
    (void)lp_menu_present();
}
static void lp_menu_close(bool repaint){
    if(!lp_menu.active)return;
    lp_menu.active=false;
    if(!repaint || !page_copy)return;
    pn_frame_t frame;
    if(pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()) && present(NULL,&frame,PN_REFRESH_GL16)!=PN_OK)
        ESP_LOGW(TAG,"LP menu close failed");
}
/// 在长按坐标 (x,y) 呼出双选浮条，自动检测该句是否已摘录以切换「摘录 / 取消摘录」。
/// Open the dual action pill at (x,y), detecting whether the anchored sentence is already highlighted.
static void lp_menu_open_at(int x,int y){
    if(!reader_active() || !page_copy || status_page)return;
    bool hl=false;
    pn_status_t hs=epub.impl?pn_epub_app_highlight_at(&epub,x,y,&hl):pn_reader_app_highlight_at(&reader,x,y,&hl);
    lp_menu=(pn_lp_menu_t){.active=true,.anchor_x=x,.anchor_y=y,.highlighted=(hs==PN_OK && hl)};
    if(lp_menu_present()!=PN_OK)lp_menu.active=false;
}
/// 翻页错误也在异步输入路径可见；已显示页与保存故障分别反馈。/ Surface errors for asynchronous input, distinguishing shown pages from save failures.
static void report_reader_result(pn_status_t status){
    if(status==PN_BUSY && reader_turn_pending)return;
    if(status==PN_OK){reader_notice=NULL;return;}
    if(status==PN_EMPTY || status==PN_CANCELLED)return;
    bool confirmed=epub.impl?pn_epub_app_last_confirmed(&epub):pn_reader_app_last_confirmed(&reader);
    if(confirmed)progress_save_failed=true;
    else reader_notice="翻页未完成，原页保留，请重试";
    ESP_LOGW(TAG,"Reader result=%d confirmed=%d",(int)status,confirmed);
    // 正文错误已在翻页入口提示，保留最后确认的原页。/ Turn errors were reported at the action boundary. Keep the last confirmed page.
    if(page_copy)return;
    message("阅读未完成","重试或按电源键返回");
}
static int active_hit(int x,int y);
static void apply_selection(int selection);
/// 三键焦点导航适用的页面：触摸页与工具栏等（书架和阅读正文各有自己的按键规则）。/ Pages three-key focus navigation applies to: touch pages and the toolbar (the shelf and the reading text have their own key rules).
static bool focus_page(void){
    return actions_mode || stats_mode || excerpts_ui.mode!=PN_EXUI_CLOSED || files_mode || hub_mode || transfer.impl || online_assets.impl || usb.open || wallpaper_ui.impl || font_manage.impl || settings_ui.impl || search_mode || index_mode || reading_menu || fonts.active || toc.active || jump_ui.active || styles.active || bookmarks.mode!=PN_BUI_CLOSED || dict_ui.mode!=PN_DUI_CLOSED || footnote_ui.active || lp_menu.active || toolbar_open || status_page;
}
static bool reader_body_active(void){
    return reader_active() && !locked && !opening && !shelf_mode && !focus_page() &&
        !scoundrel.active && !tsumego.active && !klotski.active && !xiangqi.active &&
        !nonogram.active && !minesweeper.active && !sokoban.active && !sudoku.active;
}
/// 充电状态变化只补顶部，失败留待安静时重试；锁屏/传输/模态不被后台画面覆盖。/ Patch only the top on charge changes, retrying when quiet; never cover locks, transfers or modals.
static pn_status_t battery_status_present(bool reader_body){
    pn_list_motion_stats_t motion=pn_font_manage_motion_stats(&font_manage);if(motion.active || motion.pending || motion.coasting)return PN_BUSY;
    if(locked || opening || !panel_known || transfer.impl || usb.open || time_sync.impl || ota_busy() || wifi_probe.impl || reader_turn_pending || (focus_page() && !settings_ui.impl && !font_manage.impl && !hub_mode && !search_mode && !index_mode && !reading_menu && !actions_mode))return PN_BUSY;
    if(reader_active())return !reader_body?PN_BUSY:epub.impl?pn_epub_app_status_refresh(&epub,present,NULL):pn_reader_app_status_refresh(&reader,present,NULL);
    if(!shelf_mode && !settings_ui.impl && !font_manage.impl && !hub_mode && !search_mode && !index_mode && !reading_menu && !actions_mode)return PN_BUSY;
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
    feedback_restore();
#endif
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};
    pn_status_t status=pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?pn_device_frame_restore(hardware.hl.back_fb,415872,&frame):PN_NO_MEMORY;
    if(status==PN_OK)status=management_font_begin(&font,24);
    if(status==PN_OK){pn_frame_rect(&frame,0,0,pn_ui_width(),50,PN_UI_PAPER);status=pn_w_status(&font,&frame);}
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
    if(status==PN_OK && shelf_mode && !focus_page() && shelf_draw_valid){shelf_draw_revision=async_port.revision;shelf_draw_status=pn_w_status_snapshot();}
    management_font_end(&font);pn_free(pixels);return status;
}
static int focus_hit(void *ctx,int x,int y){(void)ctx;int c=active_hit(x,y);return (jump_ui.active && c>=PN_JUI_PERCENT) || (footnote_ui.active && c>=PN_FNUI_DISMISS) || (lp_menu.active && c==PN_LPM_DISMISS) || ((dict_ui.mode==PN_DUI_RESULT || dict_ui.mode==PN_DUI_PICKER) && c>=PN_DUI_DISMISS && c<=PN_DUI_BODY_NEXT)?-1:c;}
/// 重新扫描当前页的焦点表，尽量保持原焦点。/ Rescan the page's focus table, keeping the focus where possible.
static void focus_rescan(void){
    int keep=-1;const pn_focus_item_t *current=pn_focus_current(&focus_nav);if(current)keep=current->code;
    pn_focus_scan(&focus_nav,focus_hit,NULL,NULL,0);
    if(files_mode)pn_file_manager_order_focus(file_manager,&focus_nav);
    for(size_t i=0;keep>=0 && i<focus_nav.count;i++)if(focus_nav.items[i].code==keep)focus_nav.index=(int)i;
}
/// 当前是否是阻断确认弹窗（删除字体/删除书签），是则给出确认与取消的命中码。/ Whether a blocking confirmation dialog (delete font / delete bookmark) is showing, giving its confirm and cancel hit codes.
static bool dialog_codes(int *confirm,int *cancel){
    if(font_manage.impl && font_manage.screen==PN_FMU_CONFIRMING){*confirm=PN_FMU_CONFIRM;*cancel=PN_FMU_CANCEL;return true;}
    if(bookmarks.mode==PN_BUI_DELETE){*confirm=PN_BUI_CONFIRM;*cancel=PN_BUI_CANCEL;return true;}
    if(actions_mode && actions.confirming){*confirm=PN_BA_CONFIRM;*cancel=PN_BA_CANCEL;return true;}
    if(files_mode && file_manager && file_manager->view==PN_FM_VIEW_CONFIRM){*confirm=PN_FM_CONFIRM_DELETE;*cancel=PN_FM_CONFIRM_CANCEL;return true;}
    return false;
}
/// 重绘当前焦点页以刷新三键焦点框。/ Repaint the active focus page to update the three-key focus ring.
static void focus_repaint(void){
    if(wallpaper_ui.impl)(void)pn_wallpaper_ui_present(&wallpaper_ui,present,NULL);
    else if(font_manage.impl)(void)pn_font_manage_present(&font_manage,present,NULL);
    else if(settings_ui.impl)(void)pn_settings_ui_present(&settings_ui,present,NULL);
    else if(files_mode)(void)file_manager_paint();
    else if(hub_mode)show_hub();
    else if(search_mode)show_search();
    else if(stats_mode)show_stats();
    else if(excerpts_ui.mode!=PN_EXUI_CLOSED)show_excerpts_render();
    else if(index_mode)show_index();
    else if(reading_menu)paint_transfer(true);
    else if(fonts.active)(void)pn_font_ui_present(&fonts,present,NULL);
    else if(toc.active)(void)pn_toc_ui_present(&toc,present,NULL);
    else if(jump_ui.active)(void)pn_jump_ui_present(&jump_ui,present,NULL);
    else if(styles.active)(void)pn_style_ui_present(&styles,present,NULL);
    else if(bookmarks.mode!=PN_BUI_CLOSED)(void)pn_bookmark_ui_present(&bookmarks,present,NULL);
    else if(dict_ui.mode!=PN_DUI_CLOSED)(void)pn_dict_ui_present(&dict_ui,present,NULL);
    else if(footnote_ui.active)(void)footnote_present();
    else if(lp_menu.active)(void)lp_menu_present();
    else if(toolbar_open)toolbar_show();
    else if(actions_mode)(void)draw_shelf(PN_REFRESH_GL16);
}
/// 确认弹窗统一三键：KEY1/KEY3切换焦点，KEY2短按确认当前焦点（未选中时先安全落到取消），KEY2长按立即取消。
/// Unified three-key dialog: KEY1/KEY3 move focus, KEY2 short activates focused button (safely focusing Cancel first when unfocused), KEY2 long cancels.
static void dialog_key(int key,pn_key_event_t event,int confirm,int cancel){
    if(key==PN_KEY_2 && event==PN_KEY_LONG){focus_nav.index=-1;apply_selection(cancel);return;}
    if(event!=PN_KEY_SHORT)return;
    if(key==PN_KEY_1 || key==PN_KEY_3){
        focus_rescan();
        if(focus_nav.count){(void)pn_focus_move(&focus_nav,key==PN_KEY_3?1:-1);focus_repaint();}
        return;
    }
    if(key==PN_KEY_2){
        focus_rescan();const pn_focus_item_t *item=pn_focus_current(&focus_nav);
        if(item && (item->code==confirm || item->code==cancel)){int code=item->code;focus_nav.index=-1;apply_selection(code);return;}
        focus_nav.index=0;
        for(size_t i=0;i<focus_nav.count;i++)if(focus_nav.items[i].code==cancel){focus_nav.index=(int)i;break;}
        if(focus_nav.count)focus_repaint();
    }
}
/// 打开第index本书的操作面板。/ Open the actions sheet for entry index.
static void open_actions(int index){
    if(!shelf_page || index<0 || (size_t)index>=shelf_page->count)return;
    actions=(pn_book_actions_t){.item=shelf_page->items[index]};
    size_t slot=pn_shelf_item_cover_slot(shelf_page,(size_t)index);
    if(shelf_covers && slot<PN_COVER_SLOT_LAST){snprintf(actions.title,sizeof actions.title,"%s",shelf_covers->display[slot].title);snprintf(actions.author,sizeof actions.author,"%s",shelf_covers->display[slot].author);}
    uint64_t started=now_ms();(void)started;
    actions.favorites_known=favorites_ensure()==PN_OK;actions.favorite=actions.favorites_known && pn_favorites_contains(favorites,actions.item.path);
    actions.read_marks_known=read_marks_ensure()==PN_OK;actions.read_done=pn_read_marks_is_read(actions.read_marks_known?read_marks:NULL,actions.item.path,actions.item.identified || actions.item.has_progress,actions.item.progress);
    uint64_t favorites_ms=now_ms()-started,paint_ms=0;(void)favorites_ms;(void)paint_ms;
    actions_mode=true;
    // 成功底图直接叠加面板，按需准备面板文字；不扫描目录或重绘封面。/ Overlay the confirmed shelf with the sheet's glyphs, without directory scans or cover painting.
    pn_status_t status=PN_UNSUPPORTED;
    if(panel_known){
        uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;pn_font_t font={0};
        status=pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())?PN_OK:PN_NO_MEMORY;
        if(status==PN_OK)status=pn_device_frame_restore(hardware.hl.back_fb,684u*1216u/2u,&frame);
        if(status==PN_OK)status=management_font_begin(&font,24);
        pn_w_font_scope_t scope={0};
        if(status==PN_OK)status=pn_w_font_scope_begin(&scope,&pool,NULL);
        if(status==PN_OK)status=pn_book_actions_render(&actions,&font,&frame);
        pn_w_font_scope_end(&scope);
        paint_ms=now_ms()-started-favorites_ms;
        if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GL16);
        management_font_end(&font);pn_free(pixels);
    }else status=draw_shelf(PN_REFRESH_GL16);
    ESP_LOGI(TAG,"Actions favorites=%llu ms paint=%llu ms total=%llu ms status=%d",(unsigned long long)favorites_ms,(unsigned long long)paint_ms,(unsigned long long)(now_ms()-started),(int)status);
    if(status!=PN_OK){actions_mode=false;ESP_LOGW(TAG,"Book actions present failed");}
}
/// 打开书架第index项（触摸与KEY2共用）。/ Open shelf entry index (shared by touch and KEY2).
static void open_shelf_item(int index){
    if(!shelf_page || index<0 || (size_t)index>=shelf_page->count)return;
    const pn_catalog_item_t *item=&shelf_page->items[index];
    if(item->format==PN_BOOK_TXT || pn_book_is_archive(item->format)){selected_format=item->format;strcpy(selected_path,item->path);selected_identified=item->identified;selected_expected=item->expected;selected_size=item->identified?item->size:0;start_reader();}
    else message("格式尚未接入","书籍仍保留，选择TXT或EPUB");
}
static void open_reading_style(void);
static void handle_key(int key,pn_key_event_t event){
    pn_auto_turn_stop(&auto_turn);
    if(scoundrel.active){if(event==PN_KEY_SHORT){pn_sc_screen_t scr=pn_scoundrel_screen(&scoundrel);scoundrel_command(key==PN_KEY_1?(scr==PN_SC_PLAY?PN_SC_FLEE:PN_SC_BACK):key==PN_KEY_2?PN_SC_EXIT:PN_SC_UNDO_MOVE);}return;}
    if(tsumego.active){if(event==PN_KEY_SHORT)tsumego_command(key==PN_KEY_1?PN_TG_BACK:key==PN_KEY_2?PN_TG_EXIT:PN_TG_UNDO_MOVE);return;}
    if(klotski.active){if(event==PN_KEY_SHORT)klotski_command(key==PN_KEY_1?PN_KL_BACK:key==PN_KEY_2?PN_KL_EXIT:PN_KL_UNDO_MOVE);return;}
    if(xiangqi.active){if(event==PN_KEY_SHORT)xiangqi_command(key==PN_KEY_1?PN_XQ_BACK:key==PN_KEY_2?PN_XQ_EXIT:PN_XQ_UNDO_MOVE);return;}
    if(nonogram.active){if(event==PN_KEY_SHORT){const pn_no_state_t *state=pn_nonogram_state(&nonogram);nonogram_command(key==PN_KEY_1?PN_NO_BACK:key==PN_KEY_2?PN_NO_EXIT:state && state->cross_mode?PN_NO_FILL_MODE:PN_NO_CROSS_MODE);}return;}
    if(minesweeper.active){if(event==PN_KEY_SHORT){const pn_mi_state_t *state=pn_minesweeper_state(&minesweeper);minesweeper_command(key==PN_KEY_1?PN_MI_BACK:key==PN_KEY_2?PN_MI_EXIT:state && state->flag_mode?PN_MI_REVEAL_MODE:PN_MI_FLAG_MODE);}return;}
    if(sokoban.active){if(event==PN_KEY_SHORT)sokoban_command(key==PN_KEY_1?PN_SO_BACK:key==PN_KEY_2?PN_SO_EXIT:PN_SO_UNDO_MOVE);return;}
    if(sudoku.active){if(event==PN_KEY_SHORT)sudoku_command(key==PN_KEY_1?PN_SU_BACK:key==PN_KEY_2?PN_SU_EXIT:PN_SU_NEXT_CELL);return;}
    reading_stats_pause();
#if PN_DEVICE_TEST_CONSOLE
    if(loading_preview_active){if(event==PN_KEY_SHORT && key==PN_KEY_2){loading_preview_active=false;home_mode=true;show_shelf("",false);}return;}
#endif
    if(folder_picker){
        if(key==PN_KEY_2 && event==PN_KEY_LONG)apply_selection(PN_SHELF_FOLDER_CANCEL);
        else if(event==PN_KEY_SHORT){
            if(key==PN_KEY_2)apply_selection(PN_SHELF_FOLDER_PICK+(int)folder_focus);
            else {folder_focus=(folder_focus+(key==PN_KEY_1?shelf_folder_count:1))%(shelf_folder_count+1);folder_page=folder_focus/PN_SHELF_FOLDER_PAGE_SIZE;(void)draw_shelf(PN_REFRESH_GL16);}
        }
        return;
    }
    if(view_menu){
        bool query=!recent_mode && !fav_mode && *search_query;
        if(key==PN_KEY_2 && event==PN_KEY_LONG)apply_selection(PN_SHELF_VIEW_CANCEL);
        else if(event==PN_KEY_SHORT){
            if(key==PN_KEY_2){
                int focus=view_menu_focus<0?(query?1:(list_mode?1:0)):view_menu_focus;
                apply_selection(focus==0?PN_SHELF_VIEW_GRID:focus==1?PN_SHELF_VIEW_LIST:PN_SHELF_VIEW_TOOLS);
            }else{
                int dir=(key==PN_KEY_1)?-1:1;
                int cur=view_menu_focus<0?(dir>0?-1:3):view_menu_focus;
                do{cur=(cur+dir+3)%3;}while(query && cur==0);
                view_menu_focus=cur;(void)draw_shelf(PN_REFRESH_GL16);
            }
        }
        return;
    }
    if(ota.impl){if(event==PN_KEY_SHORT && (key==PN_KEY_1 || key==PN_KEY_2))update_command(PN_SETUI_UPDATE_CANCEL);else if(event==PN_KEY_SHORT && key==PN_KEY_3){pn_device_ota_state_t state={0};(void)pn_device_ota_state(&ota,&state);if(state.phase==PN_DEVICE_OTA_AVAILABLE)update_command(PN_SETUI_UPDATE_INSTALL);else if(state.phase==PN_DEVICE_OTA_READY)update_command(PN_SETUI_UPDATE_REBOOT);}return;}
    if(opening){if(event==PN_KEY_SHORT && (key==PN_KEY_1 || key==PN_KEY_2))opening_cancel(key);return;}
    if(usb.open){if(event==PN_KEY_SHORT || (key==PN_KEY_2 && event==PN_KEY_LONG)){usb_return=true;usb_home=key==PN_KEY_2;usb_lock=false;pn_device_usb_request_stop(&usb);}return;}
    {int confirm=0,cancel=0;if(dialog_codes(&confirm,&cancel)){dialog_key(key,event,confirm,cancel);return;}}
    // 统一方案A三键：KEY1/KEY3移动焦点，KEY2短按确认/进入焦点，KEY2长按返回/关闭（顶层设置与传书返回主页）。
    // Unified Plan A three-key navigation: KEY1/KEY3 move focus, KEY2 short confirms/enters focus, KEY2 long returns/closes (top-level Settings/Hub return Home).
    if(key==PN_KEY_2 && event==PN_KEY_LONG && root_navigation_hit(pn_ui_width()/8,pn_w_nav_y()+pn_w_nav_h()/2)>=0){
        if(prepare_lock())lock_and_sleep("");
        return;
    }
    if(focus_page()){
        int back=transfer.impl?PN_TRANSFER_VIEW_STOP:online_assets.impl?PN_ONLINE_CMD_BACK:wallpaper_ui.impl?(wallpaper_ui.screen==PN_WUI_LIST?PN_WUI_BACK:PN_WUI_CANCEL):font_manage.impl?PN_FMU_BACK:settings_ui.impl?PN_SETUI_BACK:actions_mode?PN_BA_CANCEL:stats_mode?PN_STATS_BACK:excerpts_ui.mode!=PN_EXUI_CLOSED?PN_EXUI_BACK:files_mode?(file_manager && file_manager->view==PN_FM_VIEW_ACTIONS?PN_FM_ACT_CANCEL:PN_FM_BACK):hub_mode?PN_HUB_SHELF:search_mode?PN_SEARCH_BACK:index_mode?'<':reading_menu?PN_READING_MENU_RESUME:fonts.active?(fonts.preview?PN_FUI_FORM:PN_FUI_BACK):toc.active?PN_TOC_UI_BACK:jump_ui.active?PN_JUI_CANCEL:styles.active?(styles.guide_sheet?PN_SUI_CANCEL:styles.preview?PN_SUI_FORM:styles.margins?PN_SUI_MARGINS_BACK:styles.backgrounds?PN_SUI_BACKGROUND_BACK:styles.more?PN_SUI_BACK_MAIN:PN_SUI_CANCEL):bookmarks.mode!=PN_BUI_CLOSED?PN_BUI_BACK:dict_ui.mode!=PN_DUI_CLOSED?PN_DUI_BACK:footnote_ui.active?PN_FNUI_CLOSE:lp_menu.active?PN_LPM_DISMISS:toolbar_open?PN_TOOL_CLOSE:-1;
        if(key==PN_KEY_2 && event==PN_KEY_LONG){
            focus_nav.index=-1;
            if(transfer.impl){management_home_pending=true;transfer_return=true;transfer_lock=false;(void)pn_device_transfer_request_stop(&transfer);return;}
            if(settings_ui.impl && pn_settings_ui_screen(&settings_ui)==0){
                if(*selected_path){end_settings();return;}
                if(!stop_reader())return;
                sync_settings_prefs();
                pn_settings_ui_close(&settings_ui);settings_parent=0;home_mode=true;selected_path[0]=0;atomic_store(&mgmt_root_switch,true);show_shelf("",false);return;
            }
            if(hub_mode){hub_mode=false;home_mode=true;selected_path[0]=0;atomic_store(&mgmt_root_switch,true);show_shelf("",false);return;}
            if(back>=0){apply_selection(back);return;}
            if(status_page){if(!stop_reader())return;home_mode=true;selected_path[0]=0;show_shelf("",false);}
            return;
        }
        if(event!=PN_KEY_SHORT)return;
        if(key==PN_KEY_1 || key==PN_KEY_3){
            if(fonts.active && fonts.preview){focus_nav.index=-1;apply_selection(PN_FUI_FORM);return;}
            if(styles.active && styles.preview){focus_nav.index=-1;apply_selection(PN_SUI_FORM);return;}
            focus_rescan();
            if(focus_nav.count){(void)pn_focus_move(&focus_nav,key==PN_KEY_3?1:-1);focus_repaint();}
            return;
        }
        if(key==PN_KEY_2){
            if(transfer.impl){focus_nav.index=-1;apply_selection(PN_TRANSFER_VIEW_STOP);return;}
            focus_rescan();const pn_focus_item_t *item=pn_focus_current(&focus_nav);
            if(item){int code=item->code;focus_nav.index=-1;focus_nav.count=0;apply_selection(code);return;}
            // 设置二级/三级子页、字体管理、锁屏壁纸、阅读数据与文件管理在未聚焦时，短按中键直接返回上一级页面。
            // In 2nd/3rd-level settings subpages (and font/wallpaper/stats/file manager) when unfocused, short-pressing KEY2 returns to the previous level.
            if((settings_ui.impl && pn_settings_ui_screen(&settings_ui)>0) || font_manage.impl || wallpaper_ui.impl || stats_mode || excerpts_ui.mode!=PN_EXUI_CLOSED || files_mode){
                if(back>=0){focus_nav.index=-1;focus_nav.count=0;apply_selection(back);return;}
            }
            // 未移动焦点时的快捷确认：排版/工具栏/目录/书签/跳转保留直接确认或关闭；其余管理页先进入首个非返回焦点。
            // Quick confirm when unfocused: typesetting/toolbar/TOC/bookmarks/jump keep direct apply/close; other management pages focus the first non-back item first.
            if(fonts.active){apply_selection(fonts.mode==1?PN_FUI_APPLY:PN_FUI_BACK);if(!fonts.active && styles.active)apply_selection(PN_SUI_APPLY);return;}
            if(styles.active){apply_selection(PN_SUI_APPLY);return;}
            if(toolbar_open){toolbar_close(PN_REFRESH_GL16);return;}
            if(footnote_ui.active){footnote_close(true);return;}
            if(lp_menu.active){lp_menu_close(true);return;}
            if(reading_menu){apply_selection(PN_READING_MENU_RESUME);return;}
            if(jump_ui.active){apply_selection(PN_JUI_CONFIRM);return;}
            if(toc.active){if(toc.selected<toc.count)apply_selection(pn_toc_ui_selected_command(&toc));return;}
            if(bookmarks.mode!=PN_BUI_CLOSED){apply_selection(bookmarks.mode==PN_BUI_RENAME?PN_BUI_SAVE:bookmarks.mode==PN_BUI_ACTIONS?PN_BUI_JUMP:PN_BUI_SELECT);return;}
            if(dict_ui.mode!=PN_DUI_CLOSED){apply_selection(dict_ui.mode==PN_DUI_SEARCH?PN_DUI_SEARCH_GO:dict_ui.mode==PN_DUI_PICKER?PN_DUI_PICKER_DONE:PN_DUI_BACK);return;}
            for(size_t i=0;i<focus_nav.count;i++)if(focus_nav.items[i].code!=back){focus_nav.index=(int)i;break;}
            if(focus_nav.index<0 && focus_nav.count)focus_nav.index=0;
            if(focus_nav.count)focus_repaint();
            return;
        }
        return;
    }
    if(transfer.impl || usb.open || wallpaper_ui.impl || font_manage.impl || settings_ui.impl)return;
    if(bookmarks.mode!=PN_BUI_CLOSED || dict_ui.mode!=PN_DUI_CLOSED || footnote_ui.active || lp_menu.active || styles.active || fonts.active || toc.active || jump_ui.active)return;
    if(toolbar_open){if(key==PN_KEY_2 && (event==PN_KEY_SHORT || event==PN_KEY_LONG))toolbar_close(PN_REFRESH_GL16);return;}
    if(reading_menu){
        if((event==PN_KEY_SHORT || event==PN_KEY_LONG) && key==PN_KEY_2){reading_menu=false;if(reader_active()){if(active_step(PN_APP_OPEN,now_ms())==PN_OK){status_page=false;shelf_mode=false;}}else start_reader();}
        return;
    }
    if(shelf_mode && shelf_page){
        if(entertainment && !home_mode){
            if(key==PN_KEY_2 && event==PN_KEY_LONG){entertainment=entertainment==2?1:0;shelf_focus=-1;show_shelf("",false);return;}
            if(event!=PN_KEY_SHORT)return;
            if(entertainment==2){if(key==PN_KEY_2){entertainment=1;shelf_focus=-1;show_shelf("",false);}return;}
            if(key==PN_KEY_1 || key==PN_KEY_3){
                shelf_focus=shelf_focus<0?(key==PN_KEY_3?0:7):(shelf_focus+(key==PN_KEY_3?1:7))%8;
                (void)draw_shelf(PN_REFRESH_GL16);return;
            }
            if(key==PN_KEY_2){
                if(shelf_focus<0){shelf_focus=0;(void)draw_shelf(PN_REFRESH_GL16);return;}
                static const int games[8]={PN_SHELF_SUDOKU,PN_SHELF_SOKOBAN,PN_SHELF_MINESWEEPER,PN_SHELF_NONOGRAM,PN_SHELF_XIANGQI,PN_SHELF_KLOTSKI,PN_SHELF_TSUMEGO,PN_SHELF_SCOUNDREL};
                int pick=shelf_focus<8?shelf_focus:0;shelf_focus=-1;apply_selection(games[pick]);
            }
            return;
        }
        if(home_mode){
            if(key==PN_KEY_2 && event==PN_KEY_LONG){if(shelf_focus>=0){int before=shelf_focus;shelf_focus=-1;(void)draw_shelf_focus(before);}return;}
            if(event!=PN_KEY_SHORT)return;
            bool spines=home_prefs.recent_style==PN_HOME_RECENT_SPINES;
            bool paged=spines || pn_ui_landscape();
            if(key==PN_KEY_2){
                if(pn_ui_landscape() && shelf_focus>=PN_HOME_QUICK_BASE){int cmd=pn_home_command(home_prefs.shortcuts,(unsigned)(shelf_focus-PN_HOME_QUICK_BASE));shelf_focus=-1;apply_selection(cmd);}
                else if(!shelf_page->count){home_mode=false;show_shelf("",false);}
                else if(paged && shelf_focus<0 && shelf_page->index)apply_selection(PN_SHELF_CONTINUE);
                else open_shelf_item(shelf_focus<0?0:shelf_focus);
            }else{
                bool previous=key==PN_KEY_1;
                int next=pn_home_focus_move(shelf_page,shelf_focus,previous,paged);
                if(next>=0){int before=shelf_focus;shelf_focus=next;(void)draw_shelf_focus(before);}
                else if(paged && (previous?shelf_page->index>0:shelf_page->more)){
                    pending_shelf_focus=previous?-3:0;turn_shelf(previous);
                }
            }
            return;
        }
        // 书库统一方案A：浏览态 KEY1/KEY3 翻页、KEY2短按进入选择态、KEY2长按回主页；选择态 KEY1/KEY3 移动书目焦点（支持跨页）、KEY2短按打开、KEY2长按退出选择态。
        // Library Plan A: browse mode KEY1/KEY3 turn pages, KEY2 short enters selection, KEY2 long goes Home; selection mode KEY1/KEY3 move focus (across pages), KEY2 short opens, KEY2 long exits selection.
        if(key==PN_KEY_2 && event==PN_KEY_LONG){
            if(shelf_focus>=0){int before=shelf_focus;shelf_focus=-1;(void)draw_shelf_focus(before);}
            else{home_mode=true;show_shelf("",false);}
            return;
        }
        if(event!=PN_KEY_SHORT)return;
        if(key==PN_KEY_2){
            if(!shelf_page->count)return;
            if(shelf_focus<0){int before=shelf_focus;shelf_focus=0;if(draw_shelf_focus(before)!=PN_OK)ESP_LOGW(TAG,"Shelf focus redraw failed");}
            else{int index=shelf_focus;shelf_focus=-1;open_shelf_item(index);}
            return;
        }
        if(!shelf_page->count)return;
        if(shelf_focus>=0){
            if(key==PN_KEY_3){
                if(shelf_focus+1<(int)shelf_page->count){int before=shelf_focus;shelf_focus++;(void)draw_shelf_focus(before);return;}
                if(!shelf_page->more)return;
                char cursor[PN_CATALOG_NAME_MAX];strcpy(cursor,shelf_page->items[shelf_page->count-1].name);
                pending_shelf_focus=0;show_shelf(cursor,false);return;
            }
            if(shelf_focus>0){int before=shelf_focus;shelf_focus--;(void)draw_shelf_focus(before);return;}
            if(!shelf_page->index)return;
            char cursor[PN_CATALOG_NAME_MAX];strcpy(cursor,shelf_page->items[0].name);
            pending_shelf_focus=-3;show_shelf(cursor,true);return;
        }
        char cursor[PN_CATALOG_NAME_MAX];strcpy(cursor,shelf_page->items[key==PN_KEY_3?shelf_page->count-1:0].name);show_shelf(cursor,key==PN_KEY_1);return;
    }
    if(!reader_active() || status_page)return;
    if(key==PN_KEY_2){
        pn_key_reading_command_t command=pn_key_reading_middle(event);
        if(command==PN_KEY_READING_HOME){
            // KEY2 短按：0默认返回首页，1阅读菜单，2立即全刷，3快速书签，4自动翻页。
            // KEY2 short press: 0 Home (default), 1 toolbar menu, 2 full refresh, 3 quick bookmark, 4 auto-turn.
            if(gesture_prefs.key2_short_action==1){toolbar_show();}
            else if(gesture_prefs.key2_short_action==2){atomic_store(&deep_clean_pending,true);report_reader_result(active_step(PN_APP_OPEN,now_ms()));}
            else if(gesture_prefs.key2_short_action==3){uint64_t bid=0;pn_status_t bs=epub.impl?pn_epub_app_bookmark_add(&epub,"书签",&bid):pn_reader_app_bookmark_add(&reader,"书签",&bid);if(bs==PN_OK)toolbar_bookmarked=true;else toolbar_show_notice("书签保存失败");}
            else if(gesture_prefs.key2_short_action==4){pn_auto_turn_start(&auto_turn,gesture_prefs.auto_turn_sec,now_ms());}
            else if(leave_reader()){home_mode=true;selected_path[0]=0;show_shelf_profile("",false,PN_REFRESH_EXIT_GC16);}
        }else if(command==PN_KEY_READING_LOCK){
            // KEY2 长按（阅读正文）：0默认锁屏，1阅读菜单，2本书排版（受限格式安全回退至工具栏），3返回首页，4关闭（防误触）。
            // KEY2 long press (reading body): 0 Lock (default), 1 toolbar menu, 2 book typesetting (safe toolbar fallback), 3 Home, 4 off.
            if(gesture_prefs.key2_long_action==PN_KEY2_LONG_MENU){toolbar_show();}
            else if(gesture_prefs.key2_long_action==PN_KEY2_LONG_TYPESET){
                if((tool_unavailable()&(1u<<3))==0u){open_reading_style();}
                if(!styles.active){toolbar_show();}
            }else if(gesture_prefs.key2_long_action==PN_KEY2_LONG_HOME){
                if(leave_reader()){home_mode=true;selected_path[0]=0;show_shelf_profile("",false,PN_REFRESH_EXIT_GC16);}
            }else if(gesture_prefs.key2_long_action==PN_KEY2_LONG_OFF){
                // 关闭：阅读正文时长按中键不触发任何动作 / Off: ignore KEY2 long press in reading body
            }else{
                if(prepare_lock())lock_and_sleep("");
            }
        }
        return;
    }
    if(event!=PN_KEY_SHORT || gesture_prefs.key_map==PN_KEY_MAP_OFF)return;
    pn_reader_action_t key_act=(gesture_prefs.key_map==PN_KEY_MAP_BOTH_NEXT)?PN_APP_NEXT:(gesture_prefs.key_map==PN_KEY_MAP_SWAP_LR)?(key==PN_KEY_1?PN_APP_NEXT:PN_APP_PREVIOUS):(key==PN_KEY_1?PN_APP_PREVIOUS:PN_APP_NEXT);
    pn_status_t status=active_step(key_act,now_ms());
    report_reader_result(status);
}
/// 按当前活动页面扫描命中码（触摸与三键焦点共用）。/ Hit code of the active page at a point (shared by touch and three-key focus).
static int active_hit(int x,int y){
    if(scoundrel.active){int h=pn_scoundrel_hit(&scoundrel,x,y);return h>0?h:-1;}
    if(tsumego.active){int h=pn_tsumego_hit(&tsumego,x,y);return h>0?h:-1;}
    if(klotski.active){int h=pn_klotski_hit(&klotski,x,y);return h>0?h:-1;}
    if(xiangqi.active){int h=pn_xiangqi_hit(&xiangqi,x,y);return h>0?h:-1;}
    if(nonogram.active){int h=pn_nonogram_hit(&nonogram,x,y);return h>0?h:-1;}
    if(minesweeper.active){int h=pn_minesweeper_hit(&minesweeper,x,y);return h>0?h:-1;}
    if(sokoban.active){int h=pn_sokoban_hit(&sokoban,x,y);return h>0?h:-1;}
    if(sudoku.active){int h=pn_sudoku_hit(&sudoku,x,y);return h>0?h:-1;}
    int hit=-1;
    if(usb.open)hit=pn_usb_view_hit(x,y);
    else if(transfer.impl)hit=pn_transfer_view_hit(&transfer_view,x,y);
    else if(online_assets.impl)hit=pn_device_online_hit(&online_assets,x,y);
    else if(wallpaper_ui.impl)hit=pn_wallpaper_ui_hit(&wallpaper_ui,x,y);
    else if(font_manage.impl)hit=pn_font_manage_hit(&font_manage,x,y);
    else if(settings_ui.impl)hit=pn_settings_ui_hit(&settings_ui,x,y);
    else if(files_mode && file_manager)hit=pn_file_manager_hit(file_manager,x,y);
    else if(hub_mode)hit=pn_transfer_hub_hit(&hub_info,x,y);
    else if(search_mode)hit=pn_search_ui_hit(x,y);
    else if(stats_mode)hit=pn_stats_view_hit(x,y);
    else if(excerpts_ui.mode!=PN_EXUI_CLOSED)hit=pn_excerpts_ui_hit(&excerpts_ui,x,y);
    else if(index_mode){char letter=pn_shelf_index_hit(x,y);hit=letter?(int)(unsigned char)letter:-1;}
    else if(reading_menu)hit=pn_reading_menu_hit_lan(x,y,*saved_network!=0);
    else if(fonts.active)hit=pn_font_ui_hit(&fonts,x,y);
    else if(toc.active)hit=pn_toc_ui_hit(&toc,x,y);
    else if(jump_ui.active)hit=pn_jump_ui_hit(&jump_ui,x,y);
    else if(styles.active)hit=pn_style_ui_hit(&styles,x,y);
    else if(bookmarks.mode!=PN_BUI_CLOSED)hit=pn_bookmark_ui_hit(&bookmarks,x,y);
    else if(dict_ui.mode!=PN_DUI_CLOSED)hit=pn_dict_ui_hit(&dict_ui,x,y);
    else if(footnote_ui.active)hit=pn_footnote_ui_hit(&footnote_ui,x,y);
    else if(lp_menu.active)hit=pn_lp_menu_hit(&lp_menu,x,y);
    else if(actions_mode)hit=pn_book_actions_hit(&actions,x,y);
    else if(shelf_mode && shelf_page){pn_shelf_options_t options=shelf_options();hit=pn_shelf_hit_ex(shelf_page,x,y,&options);}
    else if(toolbar_open)hit=pn_reader_toolbar_switch_hit(x,y,tool_unavailable(),pn_device_ble_is_compiled(),true,pn_epub_app_comic_action(&epub)!=0);
    else if(reader_active() && !status_page){
        bool can_ret=epub.impl?pn_epub_app_bookmark_can_return(&epub):pn_reader_app_bookmark_can_return(&reader);
        pn_style_t st={0};
        hit=reader_style_get(&st)?pn_reader_bar_hit_style(x,y,&st,can_ret):pn_reader_bar_hit(x,y,reader_bars_hidden(),can_ret);
    }
    else if(status_page && y>=pn_ui_height()-(pn_ui_landscape()?124:146))hit=9;
    return hit;
}
/// 只有显示固定底栏的四个一级页允许按下切页；子页、模态和活动传输沿原确认规则。/ Only the four roots with fixed navigation switch on press; subpages, modals and active transfers retain normal confirmation.
static int root_navigation_hit(int x,int y){
    if(folder_picker || view_menu || files_mode)return -1;
    if(scoundrel.active || tsumego.active || klotski.active || xiangqi.active || nonogram.active || minesweeper.active || sokoban.active || sudoku.active)return -1;
    if(opening)return -1;
    if(locked || usb.open || transfer.impl || online_assets.impl || time_sync.impl || ota.impl || wallpaper_ui.impl || font_manage.impl || reading_menu || fonts.active || toc.active || jump_ui.active || styles.active || bookmarks.mode!=PN_BUI_CLOSED || dict_ui.mode!=PN_DUI_CLOSED || footnote_ui.active || lp_menu.active || actions_mode || stats_mode || excerpts_ui.mode!=PN_EXUI_CLOSED || index_mode || search_mode || toolbar_open)return -1;
    if(settings_ui.impl){if(pn_settings_ui_screen(&settings_ui)!=0)return -1;}
    else if(!hub_mode && !(shelf_mode && shelf_page))return -1;
    return pn_w_navigation_hit(x,y)>=0?active_hit(x,y):-1;
}
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
static pn_status_t feedback_read(void *ctx,pn_feedback_box_t box,pn_frame_t *out){(void)ctx;if(!panel_known)return PN_EMPTY;return pn_device_frame_extract(hardware.hl.back_fb,684u*1216u/2u,box,out);}
static pn_status_t feedback_submit(void *ctx,const pn_feedback_patch_t *patch){(void)ctx;pn_status_t s=pn_device_async_feedback(&async_port,patch);if(s==PN_OK && !patch->settle){if(feedback_was_full)pn_feedback_idle_cover(&feedback_idle,(pn_feedback_box_t){0,0,pn_ui_width(),pn_ui_height()});else pn_feedback_idle_note(&feedback_idle,patch->box,now_ms());}return s;}
/// 空闲维护借用只有不可变范围，不借用UI或分配帧；失败保留候选并限频。/ Idle maintenance borrows immutable bounds only, without UI/frame allocation; failures retain/rate-limit candidates.
static pn_status_t feedback_idle_tick(uint64_t now,bool busy){
    if((!panel_known && !settle_recoverable) || busy || press_feedback.active)return PN_EMPTY;
    pn_feedback_idle_plan_t plan;pn_status_t s=pn_feedback_idle_plan(&feedback_idle,now,false,&plan);if(s!=PN_OK)return s;
    pn_feedback_patch_t patch={.box=plan.area,.view=atomic_load(&async_port.input.view),.settle=true};
    pn_device_power_busy(PN_POWER_PRODUCT,true);s=feedback_submit(NULL,&patch);pn_feedback_idle_receipt(&feedback_idle,plan,s,now_ms());return s;
}
/// 取消/收尾只恢复原像素，屏蔽已处理的取消信号，不执行选择或存储动作。/ Cancellation/cleanup restores original pixels while masking handled cancellation, without selection/storage actions.
static void feedback_restore(void){
    if(!press_feedback.active)return;
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);(void)pn_feedback_present(&press_feedback,false,feedback_submit,NULL);pn_cancel_leave(&shield);(void)pn_feedback_discard(&press_feedback);
}
static void feedback_begin(int x,int y){
    if(press_feedback.active || !panel_known || pn_settings_ui_showing_lab(&settings_ui))return;
    pn_feedback_box_t box;int code;pn_status_t s=pn_feedback_region(focus_hit,NULL,x,y,&box,&code);
    if(s==PN_OK)s=pn_feedback_prepare(&press_feedback,&pool,box,atomic_load(&async_port.input.view),code,feedback_read,NULL);
    if(s==PN_OK && pn_feedback_present(&press_feedback,true,feedback_submit,NULL)!=PN_OK)feedback_restore();
}
#endif
/// 执行一次已确认的选择（点击或KEY2确认）。/ Perform one confirmed selection (a tap or a KEY2 confirmation).
static void open_reading_style(void){
    if(epub.impl)(void)pn_style_ui_open_epub(&styles,&epub,present,NULL);
    else (void)pn_style_ui_open(&styles,&reader,present,NULL);
    pn_style_ui_set_font_catalog(&styles,&pool,&sd_media,PN_SD_MOUNT "/" PN_SD_FONTS,
        data_ready?&data_media:NULL,data_ready?"/data/progress":NULL);
}

static void apply_selection_inner(int selection){
    if(folder_picker){
        if(selection==PN_SHELF_FOLDER_CANCEL){folder_picker=false;(void)draw_shelf(PN_REFRESH_GL16);}
        else if(selection==PN_SHELF_FOLDER_PREV){if(folder_page>0){folder_page--;folder_focus=folder_page*PN_SHELF_FOLDER_PAGE_SIZE;(void)draw_shelf(PN_REFRESH_GL16);}}
        else if(selection==PN_SHELF_FOLDER_NEXT){if((folder_page+1u)*PN_SHELF_FOLDER_PAGE_SIZE<=shelf_folder_count){folder_page++;folder_focus=folder_page*PN_SHELF_FOLDER_PAGE_SIZE;(void)draw_shelf(PN_REFRESH_GL16);}}
        else if(selection>=PN_SHELF_FOLDER_PICK && (size_t)(selection-PN_SHELF_FOLDER_PICK)<=shelf_folder_count){
            folder_picker=false;
    view_menu=false;shelf_folder_index=(size_t)(selection-PN_SHELF_FOLDER_PICK);shelf_focus=-1;show_shelf("",false);
        }
        return;
    }
    if(view_menu){
        bool query=!recent_mode && !fav_mode && *search_query;
        if(selection==PN_SHELF_VIEW_CANCEL){view_menu=false;(void)draw_shelf(PN_REFRESH_GL16);}
        else if(selection==PN_SHELF_VIEW_GRID){
            view_menu=false;
            if(!query && list_mode){list_mode=false;shelf_focus=-1;show_shelf("",false);}
            else (void)draw_shelf(PN_REFRESH_GL16);
        }else if(selection==PN_SHELF_VIEW_LIST){
            view_menu=false;
            if(!list_mode){list_mode=true;shelf_focus=-1;show_shelf("",false);}
            else (void)draw_shelf(PN_REFRESH_GL16);
        }else if(selection==PN_SHELF_VIEW_TOOLS){
            view_menu=false;
            if(pn_shelf_toggle_tools(&data_media,"/data/progress",&shelf_prefs)==PN_OK){shelf_prefs_loaded=true;(void)draw_shelf(PN_REFRESH_GL16);}
            else{(void)draw_shelf(PN_REFRESH_GL16);message("书库设置保存失败","请重试");}
        }
        return;
    }
    // 任意已确认选择执行前清除旧焦点表，避免传书/设置页选择框残留到切换后的页面。
    // Clear any prior focus selection before executing a confirmed action so focus rings never leak across page switches.
    focus_nav.index=-1;focus_nav.count=0;
    if(scoundrel.active){scoundrel_command(selection);return;}
    if(tsumego.active){tsumego_command(selection);return;}
    if(klotski.active){klotski_command(selection);return;}
    if(xiangqi.active){xiangqi_command(selection);return;}
    if(nonogram.active){nonogram_command(selection);return;}
    if(minesweeper.active){minesweeper_command(selection);return;}
    if(sokoban.active){sokoban_command(selection);return;}
    if(sudoku.active){sudoku_command(selection);return;}
    reading_stats_pause();
    if(ota.impl && (selection<PN_SETUI_UPDATE_CHECK || selection>PN_SETUI_UPDATE_CANCEL)){if(selection==PN_SETUI_BACK)update_command(PN_SETUI_UPDATE_CANCEL);return;}
    if(usb.open){if(selection==PN_USB_VIEW_STOP){usb_return=true;pn_device_usb_request_stop(&usb);}}
    else if(transfer.impl){if(selection==PN_TRANSFER_VIEW_STOP){transfer_return=true;(void)pn_device_transfer_request_stop(&transfer);}}
    else if(online_assets.impl){(void)pn_device_online_command(&online_assets,selection);tick_online(now_ms());}
    else if(wallpaper_ui.impl){
        pn_status_t status=pn_wallpaper_ui_event(&wallpaper_ui,selection,present,NULL);
        if(selection==PN_WUI_MOVE_OTHER && status==PN_OK){resource_preview_pending|=5u;resource_preview_force|=5u;}
        if(status!=PN_OK && status!=PN_EMPTY)ESP_LOGW(TAG,"Wallpaper UI: %d",(int)status);
        if(!wallpaper_ui.active)end_wallpaper();
    }
    else if(font_manage.impl){pn_status_t status=pn_font_manage_event(&font_manage,selection,present,NULL);if(status!=PN_OK && status!=PN_EMPTY)ESP_LOGW(TAG,"Font management: %d",(int)status);if(!font_manage.active)end_fonts();}
    else if(actions_mode){
        if(selection==PN_BA_CANCEL){if(actions.confirming){actions.confirming=false;actions.notice=NULL;(void)draw_shelf(PN_REFRESH_GL16);}else{actions_mode=false;(void)draw_shelf(PN_REFRESH_GL16);}}
        else if(selection==PN_BA_OPEN){actions_mode=false;
            if(actions.item.format==PN_BOOK_TXT || pn_book_is_archive(actions.item.format)){selected_format=actions.item.format;strcpy(selected_path,actions.item.path);selected_identified=false;selected_size=0;start_reader();}
            else message("格式尚未接入","书籍仍保留，选择TXT或EPUB");}
        else if(selection==PN_BA_FAVORITE){
            pn_media_lease_t lease={0};pn_status_t status=data_ready?pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease):PN_UNSUPPORTED;pn_journal_files_t files;pn_journal_io_t io;bool now=actions.favorite;
            if(status==PN_OK)status=pn_favorites_files(&files,&data_media,&lease,"/data/progress",&io);
            if(status==PN_OK)status=pn_favorites_toggle(&io,&pool,actions.item.path,&now);
            if(lease.ticket)(void)pn_media_release(&data_media,&lease);
            actions.notice=status==PN_OK?(now?"已加入收藏":"已取消收藏"):status==PN_LIMIT?"收藏最多 50 本":"保存失败，请重试";
            if(status==PN_OK)actions.favorite=now;
            favorites_valid=false;
            (void)draw_shelf(PN_REFRESH_GL16);}
        else if(selection==PN_BA_MARK_READ){
            pn_media_lease_t lease={0};pn_status_t status=data_ready?pn_media_acquire(&data_media,PN_MEDIA_WRITE,&lease):PN_UNSUPPORTED;pn_journal_files_t files;pn_journal_io_t io;
            bool auto_done=(actions.item.identified || actions.item.has_progress) && actions.item.progress==10000u;
            bool want_read=!actions.read_done;
            pn_read_mark_t next_state=want_read?(auto_done?PN_READ_MARK_AUTO:PN_READ_MARK_READ):(auto_done?PN_READ_MARK_UNREAD:PN_READ_MARK_AUTO);
            if(status==PN_OK)status=pn_read_marks_files(&files,&data_media,&lease,"/data/progress",&io);
            if(status==PN_OK)status=pn_read_marks_set(&io,&pool,actions.item.path,next_state);
            if(lease.ticket)(void)pn_media_release(&data_media,&lease);
            if(status==PN_OK){actions.read_done=want_read;actions.notice=want_read?"已标记为已读":"已标记为未读";}
            else actions.notice=status==PN_LIMIT?"手动标记最多 64 本":"保存失败，请重试";
            read_marks_valid=false;
            (void)draw_shelf(PN_REFRESH_GL16);}
        else if(selection==PN_BA_DELETE || selection==PN_BA_HISTORY){actions.history=selection==PN_BA_HISTORY;actions.confirming=true;actions.notice=NULL;(void)draw_shelf(PN_REFRESH_GL16);}
        else if(selection==PN_BA_CONFIRM && actions.confirming && actions.history){
            pn_status_t st=pn_hot_session_drop_for_switch(&hot_session);
            pn_book_id_t id;pn_media_lease_t lease={0};
            if(st==PN_OK)st=pn_media_acquire(&sd_media,PN_MEDIA_READ,&lease);
            if(st==PN_OK)st=pn_identity_file_pooled(&pool,&sd_media,&lease,actions.item.path,UINT64_MAX,&id);
            if(lease.ticket)(void)pn_media_release(&sd_media,&lease);
            if(st==PN_OK && !reading_stats.media)st=reading_stats_bind();
            if(st==PN_OK)st=pn_reading_history_clear(&reading_stats,&pool,&id,actions.item.path,pn_book_is_archive(actions.item.format),now_ms());
            recent_loaded=read_marks_valid=false;
            if(st==PN_OK){
                if(last_read_known && !memcmp(&last_read_book.expected,&id,sizeof id))last_read_known=false;
                if(!strcmp(selected_path,actions.item.path))selected_path[0]=0;
                if(!memcmp(&bookmark_lock_item.expected,&id,sizeof id)){bookmark_lock=(pn_bookmark_lock_t){.battery=-1};bookmark_lock_item=(pn_catalog_item_t){0};}
                pn_menu_cache_invalidate(&menu_cache);actions_mode=false;show_shelf("",false);
            }else{actions.notice="阅读记录未完全清除，请重试";(void)draw_shelf(PN_REFRESH_GL16);}
        }
        else if(selection==PN_BA_CONFIRM && actions.confirming){
            // 先显示loading遮罩，再归还TF只读消费者并删除选中的文件，避免界面看似卡死。
            // Present the loading overlay before releasing TF read consumers and deleting the selected file so the UI never appears frozen.
            actions.deleting=true;actions.notice=NULL;(void)draw_shelf(PN_REFRESH_GL16);
            resource_previews_close();
            pn_status_t status=stop_reader()?PN_OK:PN_BUSY;pn_media_lease_t lease={0};
            if(status==PN_OK){status=system_font_release()?pn_media_acquire(&sd_media,PN_MEDIA_WRITE,&lease):PN_BUSY;}
            if(status==PN_OK){
                if(remove(actions.item.path)!=0){ESP_LOGW(TAG,"Delete book failed errno=%d path=%s",errno,actions.item.path);status=PN_IO;}
                else{pn_catalog_index_invalidate(&catalog_index);recent_loaded=false;if(last_read_known && !strcmp(last_read_book.path,actions.item.path))last_read_known=false;}
            }else ESP_LOGW(TAG,"Delete book media acquire failed status=%d active_leases=%zu",(int)status,pn_media_active(&sd_media));
            if(lease.ticket)(void)pn_media_release(&sd_media,&lease);
            actions.deleting=false;
            if(status==PN_OK){actions_mode=false;if(!strcmp(selected_path,actions.item.path))selected_path[0]=0;show_shelf("",false);}
            else{system_font_ready();actions.notice="删除失败，文件仍保留";(void)draw_shelf(PN_REFRESH_GL16);}}
    }
    else if(files_mode){file_manager_apply(selection);}
    else if(hub_mode){
        if(selection==PN_HUB_USB){begin_usb();}
        else if(selection==PN_HUB_HOTSPOT){hub_mode=false;begin_transfer(false);}
        else if(selection==PN_HUB_LAN){hub_mode=false;begin_transfer(true);}
        else if(selection==PN_HUB_ONLINE){hub_mode=false;begin_online();}
        else if(selection==PN_HUB_STORAGE){file_manager_open();}
        else if(selection==PN_HUB_SHELF || selection==PN_HUB_HOME){hub_mode=false;home_mode=selection==PN_HUB_HOME;atomic_store(&mgmt_root_switch,true);show_shelf("",false);}
        else if(selection==PN_HUB_SETTINGS){hub_mode=false;atomic_store(&mgmt_root_switch,true);begin_settings();}
    }
    else if(search_mode){
        if(selection==PN_SEARCH_BACK){search_mode=false;show_shelf("",false);}
        else if(selection==PN_SEARCH_DONE){snprintf(search_query,sizeof search_query,"%s",search_ui.query);search_mode=false;recent_mode=false;show_shelf("",false);}
        else{
            bool changed=selection==PN_SEARCH_DELETE?pn_search_ui_delete(&search_ui):selection==PN_SEARCH_CLEAR?(*search_ui.query?(search_ui.query[0]=0,true):false):pn_search_ui_append(&search_ui,(char)selection);
            if(changed)show_search();
        }
    }
    else if(index_mode){index_mode=false;if(selection!='<'){jump_letter=(char)selection;recent_mode=false;}show_shelf("",false);}
    else if(stats_mode){if(selection==PN_STATS_BACK){stats_mode=false;home_mode=true;show_shelf("",false);}}
    else if(excerpts_ui.mode!=PN_EXUI_CLOSED){
        pn_status_t es=pn_excerpts_ui_event(&excerpts_ui,selection);
        if(excerpts_ui.motto_changed){excerpts_ui.motto_changed=false;home_prefs_loaded=false;home_prefs_ensure();}
        if(excerpts_ui.mode==PN_EXUI_CLOSED){home_mode=false;show_shelf("",false);}
        else if(excerpts_ui.open_request){
            char path[PN_RECENT_PATH_MAX];snprintf(path,sizeof path,"%s",excerpts_ui.open_path);
            uint64_t hl_id=excerpts_ui.open_highlight_id;bool is_epub=excerpts_ui.open_is_epub;
            pn_book_id_t book_id=excerpts_ui.open_book;
            pn_excerpts_ui_close(&excerpts_ui);
            selected_format=pn_cbz_path(path)?PN_BOOK_CBZ:is_epub?PN_BOOK_EPUB:PN_BOOK_TXT;
            snprintf(selected_path,sizeof selected_path,"%s",path);
            struct stat st;
            selected_identified=true;selected_expected=book_id;
            selected_size=(stat(path,&st)==0 && st.st_size>0)?(uint64_t)st.st_size:0;
            pending_highlight_jump_id=hl_id;
            start_reader();
        }else if(es==PN_OK)show_excerpts_render();
    }
    else if(settings_ui.impl){update_time_ui(false);pn_device_ble_sync_settings(&settings_ui,now_ms());if(selection==PN_SETUI_FULL_REFRESH)atomic_store(&deep_clean_pending,true);pn_status_t status=pn_settings_ui_event(&settings_ui,selection,present,NULL);if(status!=PN_OK && status!=PN_EMPTY && status!=PN_LIMIT)ESP_LOGW(TAG,"Settings: %d",(int)status);
        sync_settings_prefs();
        // 设置页自行保存/忘记WiFi后，刷新对时、更新与传书使用的网络名快照。/ After settings save or forget WiFi, refresh the network-name snapshot used by time sync, updates and transfer.
        if(settings_ui.network_changed){settings_ui.network_changed=false;refresh_network_name();update_time_ui(false);update_ota_ui(false);}
        if(settings_ui.request==PN_SETUI_WIFI_SCAN || settings_ui.request==PN_SETUI_WIFI_TEST || settings_ui.request==PN_SETUI_WIFI_TEST_CANCEL){int request=settings_ui.request;settings_ui.request=0;
            if(request!=PN_SETUI_WIFI_TEST_CANCEL)begin_wifi_probe(request==PN_SETUI_WIFI_SCAN);else if(wifi_probe.impl)(void)pn_device_wifi_probe_stop(&wifi_probe);else (void)pn_settings_ui_wifi_result(&settings_ui,PN_CANCELLED,present,NULL);}
        else if(settings_ui.request>=PN_SETUI_BLE_TOGGLE && settings_ui.request<=PN_SETUI_BLE_LEARN_OPT){int request=settings_ui.request;settings_ui.request=0;
            if(pn_device_ble_handle_settings_req(data_ready?&data_media:NULL,data_ready?"/data/progress":NULL,&settings_ui,request,now_ms()))(void)pn_settings_ui_present(&settings_ui,present,NULL);}
        else if(settings_ui.request>=PN_SETUI_UPDATE_CHECK && settings_ui.request<=PN_SETUI_UPDATE_CANCEL){int request=settings_ui.request;settings_ui.request=0;update_command(request);}
        else if(settings_ui.request==PN_SETUI_TIME_SYNC || settings_ui.request==PN_SETUI_TIME_CANCEL){int request=settings_ui.request;settings_ui.request=0;if(request==PN_SETUI_TIME_SYNC)begin_time_sync();else{(void)pn_device_time_request_stop(&time_sync);snprintf(time_notice,sizeof time_notice,"正在结束对时…");update_time_ui(true);}}
        else if(settings_ui.request==PN_SETUI_ORIENT_CONFIRM){
            pn_orientation_t target_orient=settings_ui.pending_orientation;
            (void)target_orient;
            settings_ui.request=0;sync_settings_prefs();pn_settings_ui_close(&settings_ui);
            reading_stats_flush();(void)stop_reader_impl(false);
            ESP_LOGI(TAG,"Orientation switched to %u; restarting",(unsigned)target_orient);
#ifdef ESP_PLATFORM
            esp_restart();
#endif
        }
        else if(settings_ui.request){int request=settings_ui.request;sync_settings_prefs();
            if(request==PN_SETUI_GSTYLE_FONTS){
                settings_style_tab=(uint8_t)pn_settings_ui_tab(&settings_ui);
                settings_style_home=settings_ui.global_from_home;
            }
            pn_settings_ui_close(&settings_ui);settings_parent=request==PN_SETUI_GSTYLE_FONTS?PN_SETUI_GLOBAL_STYLE:(request==PN_SETUI_WALLPAPER || request==PN_SETUI_FONTS)?PN_SETUI_BACK:0;if(request==PN_SETUI_WALLPAPER)begin_wallpaper_ex(true);else if(request==PN_SETUI_LAN)begin_transfer(true);else if(request==PN_SETUI_SHELF || request==PN_SETUI_HOME){home_mode=request==PN_SETUI_HOME;selected_path[0]=0;atomic_store(&mgmt_root_switch,true);show_shelf("",false);}else if(request==PN_SETUI_TRANSFER){atomic_store(&mgmt_root_switch,true);show_hub();}else begin_fonts_ex(request==PN_SETUI_FONTS);}
        else if(!settings_ui.active)end_settings();}
    else if(footnote_ui.active){
        if(selection==PN_FNUI_CLOSE || selection==PN_FNUI_DISMISS)footnote_close(true);
        else if(selection==PN_FNUI_PREV || selection==PN_FNUI_BODY_PREV){if(pn_footnote_ui_step(&footnote_ui,-1)==PN_OK)(void)footnote_present();}
        else if(selection==PN_FNUI_NEXT || selection==PN_FNUI_BODY_NEXT){if(pn_footnote_ui_step(&footnote_ui,1)==PN_OK)(void)footnote_present();}
        else if(selection==PN_FNUI_JUMP)footnote_jump(now_ms());
    }
    else if(lp_menu.active){
        int ax=lp_menu.anchor_x,ay=lp_menu.anchor_y;
        if(selection==PN_LPM_DISMISS)lp_menu_close(true);
        else if(selection==PN_LPM_EXCERPT){
            lp_menu.active=false;
            bool added=false;
            pn_status_t hs=lp_menu.dragged?(epub.impl?pn_epub_app_toggle_selection(&epub,&lp_menu.selected,now_ms(),present,NULL,&added,NULL,0):pn_reader_app_toggle_selection(&reader,&lp_menu.selected,now_ms(),present,NULL,&added,NULL,0)):epub.impl?pn_epub_app_highlight_toggle(&epub,ax,ay,now_ms(),present,NULL,&added,NULL,0)
                :pn_reader_app_highlight_toggle(&reader,ax,ay,now_ms(),present,NULL,&added,NULL,0);
            if(hs!=PN_OK){
                if(hs!=PN_EMPTY)ESP_LOGW(TAG,"Highlight toggle: %d",(int)hs);
                pn_frame_t frame;if(page_copy && pn_frame_bind(&frame,page_copy,342u*1216u,pn_ui_width(),pn_ui_height()))(void)present(NULL,&frame,PN_REFRESH_GL16);
            }
        }else if(selection==PN_LPM_DICT){
            lp_menu.active=false;
            dict_open_selection(ax,ay,false,lp_menu.dragged?&lp_menu.selected:NULL);
        }
    }
    else if(toolbar_open){
        if(selection==PN_TOOL_COMIC && pn_epub_app_comic_action(&epub)){
            toolbar_open=false;
            if(pn_epub_app_toggle_comic(&epub,now_ms(),present,NULL)!=PN_OK)toolbar_show_notice("漫画模式切换失败");
        }else if(selection==PN_TOOL_CLOSE || selection==PN_TOOL_COMIC)toolbar_close(PN_REFRESH_GL16);
        else if(selection==PN_TOOL_QUICK_BOOKMARK){
            uint64_t bid=0;pn_status_t bs=epub.impl?pn_epub_app_bookmark_add(&epub,"书签",&bid):pn_reader_app_bookmark_add(&reader,"书签",&bid);
            if(bs==PN_OK){toolbar_bookmarked=true;toolbar_show_notice("已添加书签");}
            else toolbar_show_notice(bs==PN_LIMIT?"书签已满，请先管理书签":"书签保存失败，请重试");
        }
        else if(selection==PN_TOOL_DICT){toolbar_open=false;dict_open_at(0,0,true);}
        else if(selection==PN_TOOL_REFRESH){atomic_store(&deep_clean_pending,true);toolbar_close(PN_REFRESH_GC16);}
        else if(selection==PN_TOOL_TOC){toolbar_open=false;if(epub.impl)(void)begin_toc();}
        else if(selection==PN_TOOL_BOOKMARKS){toolbar_open=false;if(epub.impl)(void)pn_bookmark_ui_open_epub(&bookmarks,&epub,present,NULL);else (void)pn_bookmark_ui_open(&bookmarks,&reader,present,NULL);}
        else if(selection==PN_TOOL_JUMP){toolbar_open=false;pn_status_t status=epub.impl?pn_jump_ui_open_epub(&jump_ui,&epub,present,NULL):pn_jump_ui_open(&jump_ui,&reader,present,NULL);if(status!=PN_OK)ESP_LOGW(TAG,"Jump UI open: %d",(int)status);}
        else if(selection==PN_TOOL_TYPESET){toolbar_open=false;open_reading_style();}
        else if(selection==PN_TOOL_GUIDE){toolbar_open=false;if(epub.impl)(void)pn_style_ui_open_guide_epub(&styles,&epub,now_ms(),present,NULL);else (void)pn_style_ui_open_guide(&styles,&reader,now_ms(),present,NULL);}
        else if(selection==PN_TOOL_AUTO_TURN){toolbar_close(PN_REFRESH_GL16);pn_auto_turn_start(&auto_turn,gesture_prefs.auto_turn_sec,now_ms());}
        else if(selection==PN_TOOL_BLE_TOGGLE){
            bool handled=pn_device_ble_handle_settings_req(data_ready?&data_media:NULL,data_ready?"/data/progress":NULL,
                                                          NULL,PN_SETUI_BLE_TOGGLE,now_ms());
            toolbar_show_notice(handled?NULL:"蓝牙暂不可用，请重试");
        }
        else if(selection==PN_TOOL_SHAKE_TOGGLE){
            pn_gesture_prefs_t next=gesture_prefs;
            pn_status_t saved=data_ready && gesture_prefs_loaded?pn_settings_toggle_shake(&data_media,"/data/progress",&next):PN_UNSUPPORTED;
            if(saved==PN_OK)sync_gesture_prefs(&next);
            toolbar_show_notice(saved==PN_OK?NULL:"晃动翻页保存失败，请重试");
        }
        else if(selection==PN_TOOL_SHELF){toolbar_open=false;if(leave_reader()){selected_path[0]=0;show_shelf_profile("",false,PN_REFRESH_EXIT_GC16);}}
    }
    else if(reading_menu){if(selection==PN_READING_MENU_LAN)begin_transfer(true);else if(selection==PN_READING_MENU_SETTINGS)begin_settings();else if(selection==PN_READING_MENU_TRANSFER)begin_transfer(false);else if(selection==PN_READING_MENU_SHELF){home_mode=false;recent_mode=false;fav_mode=false;search_query[0]=0;reading_menu=false;if(leave_reader()){selected_path[0]=0;show_shelf_profile("",false,PN_REFRESH_EXIT_GC16);}}else if(selection==PN_READING_MENU_RESUME){reading_menu=false;if(reader_active()){if(active_step(PN_APP_OPEN,now_ms())==PN_OK){status_page=false;shelf_mode=false;}}else start_reader();}}
    else if(shelf_mode && (selection==PN_SHELF_TAB_ENTERTAINMENT || selection==PN_SHELF_ENTERTAINMENT_BACK || selection==PN_SHELF_SUDOKU || selection==PN_SHELF_SOKOBAN || selection==PN_SHELF_MINESWEEPER || selection==PN_SHELF_NONOGRAM || selection==PN_SHELF_XIANGQI || selection==PN_SHELF_KLOTSKI || selection==PN_SHELF_TSUMEGO || selection==PN_SHELF_SCOUNDREL)){
        home_mode=false;entertainment=1;if(selection==PN_SHELF_SUDOKU)sudoku_open();else if(selection==PN_SHELF_SOKOBAN)sokoban_open();else if(selection==PN_SHELF_MINESWEEPER)minesweeper_open();else if(selection==PN_SHELF_NONOGRAM)nonogram_open();else if(selection==PN_SHELF_XIANGQI)xiangqi_open();else if(selection==PN_SHELF_KLOTSKI)klotski_open();else if(selection==PN_SHELF_TSUMEGO)tsumego_open();else if(selection==PN_SHELF_SCOUNDREL)scoundrel_open();else show_shelf("",false);
    }
    else if(shelf_mode && selection==PN_SHELF_READING_HOME){if(!home_mode){home_mode=true;atomic_store(&mgmt_root_switch,true);show_shelf("",false);}}
    else if(shelf_mode && selection==PN_SHELF_READING_STATS){show_stats();}
    else if(shelf_mode && selection==PN_SHELF_EXCERPTS){show_excerpts();}
    else if(shelf_mode && selection==PN_SHELF_LAYOUT && !home_mode && !entertainment){
        view_menu=true;view_menu_focus=-1;
        if(draw_shelf(PN_REFRESH_GL16)!=PN_OK)view_menu=false;
    }
    else if(shelf_mode && selection==PN_SHELF_COL_TOGGLE && pn_ui_landscape() && !home_mode && !entertainment && !list_mode){
        pn_landscape_prefs_t lp=pn_landscape_prefs_active();
        lp.shelf_columns=(lp.shelf_columns==6u)?5u:6u;
        pn_landscape_prefs_set_active(&lp);
        if(data_ready)(void)pn_landscape_prefs_save_dir(&data_media,"/data/progress",&lp);
        pn_menu_cache_invalidate(&menu_cache);shelf_focus=-1;show_shelf("",false);
    }
    else if(shelf_mode && selection==PN_SHELF_QUICK_REFRESH){begin_settings_at(PN_SETUI_REFRESH,0);}
    else if(shelf_mode && selection==PN_SHELF_QUICK_LOCK){begin_settings_at(PN_SETUI_LOCK,0);}
    else if(shelf_mode && selection==PN_SHELF_QUICK_TYPESET){begin_settings_at(PN_SETUI_GLOBAL_STYLE,0);}
    else if(shelf_mode && selection==PN_SHELF_QUICK_BLE){begin_settings_at(PN_SETUI_WIFI,1);}
    else if(shelf_mode && selection==PN_SHELF_QUICK_THEME){begin_settings_at(PN_SETUI_APPEARANCE,0);}
    else if(shelf_mode && selection==PN_SHELF_QUICK_FILES){file_manager_open();if(file_manager)file_manager->return_home=true;}
    else if(shelf_mode && selection==PN_SHELF_SORT && !home_mode && !entertainment && !recent_mode && !fav_mode && !*search_query){shelf_sort=(pn_shelf_sort_t)((shelf_sort+1)%PN_SHELF_SORT_COUNT);shelf_sort_save();shelf_focus=-1;show_shelf("",false);}
    else if(shelf_mode && selection==PN_SHELF_DELETE_FOLDER && shelf_folder_index && shelf_folder_index<=shelf_folder_count && !shelf_folders[shelf_folder_index-1].is_external){
        file_manager_open();
        if(file_manager && pn_file_manager_confirm_folder(file_manager,shelf_folders[shelf_folder_index-1].path))(void)file_manager_paint();
    }
    else if(shelf_mode && selection==PN_SHELF_FOLDER && !home_mode && !entertainment && !recent_mode && !fav_mode && !*search_query && shelf_folder_count>0){
        folder_focus=shelf_folder_index;folder_page=folder_focus/PN_SHELF_FOLDER_PAGE_SIZE;folder_picker=true;
        if(draw_shelf(PN_REFRESH_GL16)!=PN_OK)folder_picker=false;
    }

                else if(shelf_mode && selection==PN_SHELF_IMPORT && !recent_mode){atomic_store(&mgmt_root_switch,true);show_hub();}
    else if(shelf_mode && selection>=PN_SHELF_MORE && selection<PN_SHELF_MORE+PN_CATALOG_PAGE_MAX)open_actions(selection-PN_SHELF_MORE);
    else if(shelf_mode && selection==PN_SHELF_TRANSFER){atomic_store(&mgmt_root_switch,true);show_hub();}
    else if(shelf_mode && selection==PN_SHELF_SEARCH){if(*search_query && !recent_mode){search_query[0]=0;show_shelf("",false);}else{pn_search_ui_open(&search_ui,NULL);show_search();}}
    else if(shelf_mode && selection==PN_SHELF_INDEX && !recent_mode && !*search_query)show_index();
    else if(shelf_mode && selection==PN_SHELF_MENU){atomic_store(&mgmt_root_switch,true);begin_settings();}
    else if(jump_ui.active){
        if(selection==PN_JUI_CONFIRM || selection==PN_JUI_CANCEL)pn_device_async_view(&async_port,17,false,input_flags);
        pn_status_t status=pn_jump_ui_event(&jump_ui,selection,now_ms(),present,NULL);
        if(status!=PN_OK && status!=PN_EMPTY && status!=PN_BUSY)ESP_LOGW(TAG,"Jump UI: %d",(int)status);
    }
    else if(fonts.active){(void)pn_font_ui_event(&fonts,selection,now_ms(),present,NULL);
#if defined(ESP_PLATFORM) && PN_DEVICE_TEST_CONSOLE
        ESP_LOGI(TAG,"stack phase=font_ui_event cmd=%d owner=product minimum_bytes=%u",selection,(unsigned)uxTaskGetStackHighWaterMark(NULL));
#endif
        if(!fonts.active){bool returned=fonts.return_presented;pn_font_ui_close(&fonts);if(styles.active){if(returned){styles.presented=true;styles.preview=false;}else (void)pn_style_ui_present(&styles,present,NULL);}}}
    else if(toc.active){(void)pn_toc_ui_event(&toc,selection,now_ms(),present,NULL);}
    else if(selection==14 && reader_active() && !shelf_mode && !status_page && bookmarks.mode==PN_BUI_CLOSED && !styles.active && !toc.active && !fonts.active){pn_status_t status=epub.impl?pn_jump_ui_open_epub(&jump_ui,&epub,present,NULL):pn_jump_ui_open(&jump_ui,&reader,present,NULL);if(status!=PN_OK)ESP_LOGW(TAG,"Jump UI open: %d",(int)status);}
    else if(selection==13 && !shelf_mode && epub.impl && bookmarks.mode==PN_BUI_CLOSED && !styles.active){(void)begin_toc();}
    else if(styles.active){pn_status_t status=pn_style_ui_event(&styles,selection,now_ms(),present,NULL);if(styles.profile_reload && stop_reader()){global_style_loaded=false;start_reader();}
        if(!styles.active)global_style_loaded=false;
        if(status!=PN_OK && status!=PN_EMPTY && status!=PN_BUSY)ESP_LOGW(TAG,"Style UI: %d",(int)status);}
    else if(selection==12 && reader_active() && bookmarks.mode==PN_BUI_CLOSED && !shelf_mode && !status_page){open_reading_style();}
    else if(bookmarks.mode!=PN_BUI_CLOSED){pn_status_t status=pn_bookmark_ui_event(&bookmarks,selection,NULL,now_ms(),present,NULL);if(status!=PN_OK && status!=PN_EMPTY && status!=PN_BUSY)ESP_LOGW(TAG,"Bookmark UI: %d",(int)status);}
    else if(dict_ui.mode!=PN_DUI_CLOSED){pn_status_t status=pn_dict_ui_event(&dict_ui,selection,now_ms(),present,NULL);if(status!=PN_OK && status!=PN_EMPTY && status!=PN_BUSY)ESP_LOGW(TAG,"Dict UI: %d",(int)status);}
    else if(selection==10 && reader_active() && !shelf_mode && !status_page){if(epub.impl)(void)pn_bookmark_ui_open_epub(&bookmarks,&epub,present,NULL);else (void)pn_bookmark_ui_open(&bookmarks,&reader,present,NULL);}
    else if(selection==11 && reader_active() && !shelf_mode && !status_page){if(epub.impl)(void)pn_epub_app_bookmark_return(&epub,now_ms(),present,NULL);else (void)pn_reader_app_bookmark_return(&reader,now_ms(),present,NULL);}
    else if(shelf_mode && (selection==PN_SHELF_TAB_ALL || selection==PN_SHELF_TAB_RECENT || selection==PN_SHELF_HOME || selection==PN_SHELF_TAB_FAVORITES)){bool want_recent=selection==PN_SHELF_TAB_RECENT,want_fav=selection==PN_SHELF_TAB_FAVORITES;if(home_mode || entertainment || want_recent!=recent_mode || want_fav!=fav_mode){if(home_mode)atomic_store(&mgmt_root_switch,true);entertainment=0;home_mode=false;recent_mode=want_recent;fav_mode=want_fav;fav_start=0;search_query[0]=0;show_shelf("",false);}}
    else if(shelf_mode && selection==PN_SHELF_CONTINUE){
        // 继续阅读卡直接打开最近一本，不改变当前书架模式。/ The continue card opens the latest book directly without changing the shelf mode.
        if(shelf_covers && shelf_covers->has_last){const pn_catalog_item_t *last=&shelf_covers->last;
            if(last->format!=PN_BOOK_TXT && !pn_book_is_archive(last->format))message("格式尚未接入","历史记录仍保留");
            else{selected_format=last->format;strcpy(selected_path,last->path);selected_identified=last->identified;selected_expected=last->expected;selected_size=last->identified?last->size:0;start_reader();}}
    }
    else if(shelf_mode && !entertainment && selection>=0 && selection<PN_CATALOG_PAGE_MAX && shelf_page)open_shelf_item(selection);else if(shelf_mode && !entertainment && shelf_page && shelf_page->count && (selection==PN_SHELF_NEXT || selection==PN_SHELF_PREVIOUS)){
        turn_shelf(selection==PN_SHELF_PREVIOUS);
    }else if(selection==8){reading_menu=true;refresh_network_name();paint_transfer(true);}
    else if(selection==9){selected_path[0]=0;start_reader();}
}
static void apply_selection(int selection){
    if(gesture_prefs.root_ripple && selection>=0){
        int from=settings_ui.impl?3:hub_mode?2:home_mode?0:1;
        int ny=pn_w_nav_y()+pn_w_nav_h()/2,uw=pn_ui_width();
        for(int to=0;to<4;to++)if(to!=from && root_navigation_hit((uw*(2*to+1))/8,ny)==selection){
            atomic_store(&root_effect_direction,to>from?1:-1);break;
        }
    }
    apply_selection_inner(selection);
    atomic_store(&root_effect_direction,0);
}

// 快照单独成帧，返回后才绘制，避免把24条边沿的栈空间叠到字体/页面绘制调用链。
// Isolate the snapshot in its own stack frame and return before painting, keeping 24 edges off the font/page raster call chain.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int root_navigation_merge(pn_tap_press_t *press,pn_async_scope_t *scope,int selected){
    pn_async_event_t pending[PN_ASYNC_CONTROLS];size_t n=0;pn_status_t status=pn_async_drain_root_controls(scope,pending,PN_ASYNC_CONTROLS,&n);
    if(status!=PN_OK){int ignored;(void)pn_tap_press_feed(press,1,-1,false,&ignored);touch_held=true;return -1;}
    unsigned selections=1;
    for(size_t i=0;i<n;i++){
        if(pending[i].bytes!=sizeof(pn_device_input_event_t))continue;
        pn_device_input_event_t input;memcpy(&input,pending[i].payload,sizeof input);if(input.kind!=PN_DASYNC_TOUCH)continue;
        int next=-1,hit=input.valid && input.count==1 && pn_async_root_current(&async_port.input,&pending[i])?root_navigation_hit(input.x,input.y):-1;
        bool release=input.valid && !input.count;
        (void)pn_tap_press_feed(press,release?0u:input.count?input.count:1u,hit,release || hit>=0,&next);
        if(next>=0){selected=next;selections++;}
    }
    if(selections>1)ESP_LOGI(TAG,"Root navigation merged events=%u selections=%u",(unsigned)n,selections);
    // 批次可能已消费最后两个空样本；不能再等一个不会重新投递的UP来恢复空闲任务。
    // The batch may contain both final empty samples; idle work must not wait for an UP that will never be posted again.
    touch_held=press->down || press->blocked;
    return selected;
}
/// 导航消费接触直到释放；已排队的独立底栏接触只绘制最后目标，同一次持有不能追加选择。
/// Navigation owns contacts through release; queued independent root contacts paint only the last target, while the same hold never adds a selection.
static bool root_navigation_touch(pn_tap_press_t *press,unsigned count,int x,int y,bool valid,pn_async_scope_t *scope){
    int navigation=-1;if(!pn_tap_press_feed(press,count,root_navigation_hit(x,y),valid,&navigation))return false;
    if(navigation>=0 && async_port.input_active && scope)navigation=root_navigation_merge(press,scope,navigation);
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
    feedback_restore();
#endif
    if(navigation>=0){focus_nav.index=-1;focus_nav.count=0;ESP_LOGI(TAG,"Root navigation press hit=%d",navigation);apply_selection(navigation);}
    return true;
}
/// 过期输入只可用有效松手解除所有权；其他过期事件等待重新释放。/ Stale input can end ownership only with a valid release; other stale events wait for release again.
static void root_navigation_cancel(pn_tap_press_t *press,const pn_device_input_event_t *event){
    bool released=event && event->kind==PN_DASYNC_TOUCH && event->valid && !event->count;int ignored;
    (void)pn_tap_press_feed(press,released?0u:1u,-1,released,&ignored);
}
/// 真机UP先补最后坐标，再确认释放；普通空报告不得伪造终点。/ Apply the hardware UP endpoint before release confirmation; ordinary empty reports never invent an endpoint.
static bool shelf_content_touch(pn_shelf_gesture_t *gesture,unsigned count,int x,int y,bool valid,bool ending,uint64_t at){
    bool active=shelf_mode && !folder_picker && !view_menu && !entertainment && !stats_mode && shelf_page && !locked && !actions_mode && !status_page && !reading_menu && !hub_mode && !index_mode && !search_mode && !settings_ui.impl && !transfer.impl && !usb.open;
    bool home_spines=active && home_mode && home_prefs.recent_style==PN_HOME_RECENT_SPINES && shelf_page->count>0;
    bool swipe=active && (!home_mode || (home_spines && (shelf_page->more || shelf_page->index>0)));
    pn_shelf_options_t opt={.home=home_mode,.home_recent_style=home_prefs.recent_style,.home_rhythm=home_prefs.rhythm};
    uint32_t identity=active?pn_shelf_gesture_identity(shelf_page,&opt):0;
    int hit=active?active_hit(x,y):-1,command=-1;bool consumed=false;
    bool folder=hit==PN_SHELF_FOLDER && shelf_folder_index && shelf_folder_index<=shelf_folder_count && !shelf_folders[shelf_folder_index-1].is_external;
    int target=folder || (hit>=0 && hit<PN_CATALOG_PAGE_MAX)?hit:-1;
    if(valid && !count && ending && gesture->down && !gesture->empty)
        consumed=pn_shelf_gesture_feed_ex(gesture,active,swipe,home_spines,identity,1,x,y,true,target,at,&command);
    consumed=pn_shelf_gesture_feed_ex(gesture,active,swipe,home_spines,identity,count,x,y,valid,target,at,&command) || consumed;
    if(command>=0 && (command!=PN_SHELF_NEXT || shelf_page->more) && (command!=PN_SHELF_PREVIOUS || shelf_page->index>0))apply_selection(command);
    return consumed;
}
/// 共用开机图只借一帧内存，推屏后立即归还；不读TF。/ Shared boot art borrows one frame, releases it after presentation, and never reads the SD card.
static void show_boot_brand(void){
    uint8_t *pixels=pn_alloc_tagged(&pool,PN_MEM_FRAME,684u*1216u/2u);pn_frame_t frame;
    pn_status_t status=pn_frame_bind(&frame,pixels,684u*1216u/2u,pn_ui_width(),pn_ui_height())?pn_boot_art_draw(&pool,&frame):PN_NO_MEMORY;
    // 资源或内存失败时保留原品牌图退路。/ Retain the original brand fallback on resource or memory failure.
    if(status!=PN_OK && pixels)status=pn_brand_image_render(&frame);
    // 只有开机画面带版本号；默认锁屏仍用纯品牌图。/ Only the boot screen carries the version; the default lock screen keeps the plain brand art.
    if(status==PN_OK)status=pn_brand_version_render(&frame,PN_PRODUCT_VERSION);
    if(status==PN_OK)status=present(NULL,&frame,PN_REFRESH_GC16);
    pn_free(pixels);if(status!=PN_OK)ESP_LOGW(TAG,"Brand screen unavailable: %d",(int)status);
}
/// 统一执行阅读正文手势/触控动作（支持目录、进度、书签、查词、全刷、自动翻页与按句摘录）。
/// Dispatch a reader gesture/tap action uniformly (TOC, jump, bookmark, dict, refresh, auto-turn, highlight).
static void execute_reader_action(pn_reader_action_t action,int x,int y,bool is_tap,uint64_t now,pn_tap_t *tap_state,pn_reader_input_t *input_state){
    pn_auto_turn_stop(&auto_turn);
    if(action==PN_APP_TOOLS){toolbar_show();return;}
    if(action==PN_APP_LOOKUP || action==PN_APP_LONG_PRESS_MENU || action==PN_APP_HIGHLIGHT){
        lp_menu_open_at(x,y);
        lp_menu.tracking=lp_menu.active;
        lp_menu.release_command=action==PN_APP_HIGHLIGHT?PN_LPM_EXCERPT:action==PN_APP_LOOKUP?PN_LPM_DICT:0;
        int ignored;if(tap_state)(void)pn_tap_feed(tap_state,1,-1,false,&ignored);
        if(input_state)pn_reader_input_cancel(input_state);
        return;
    }
    if(action==PN_APP_TOC){if(epub.impl)(void)begin_toc();return;}
    if(action==PN_APP_JUMP){pn_status_t s=epub.impl?pn_jump_ui_open_epub(&jump_ui,&epub,present,NULL):pn_jump_ui_open(&jump_ui,&reader,present,NULL);if(s!=PN_OK)ESP_LOGW(TAG,"Jump UI open: %d",(int)s);return;}
    if(action==PN_APP_LOCK){if(prepare_lock())lock_and_sleep("");return;}
    if(action==PN_APP_BOOKMARK){uint64_t bid=0;pn_status_t bs=epub.impl?pn_epub_app_bookmark_add(&epub,"书签",&bid):pn_reader_app_bookmark_add(&reader,"书签",&bid);if(bs==PN_OK)toolbar_bookmarked=true;else toolbar_show_notice("书签保存失败");return;}
    if(action==PN_APP_DICT_SEARCH){dict_open_at(0,0,true);return;}
    if(action==PN_APP_REFRESH){atomic_store(&deep_clean_pending,true);report_reader_result(active_step(PN_APP_OPEN,now));return;}
    if(action==PN_APP_AUTO_TURN){pn_auto_turn_start(&auto_turn,gesture_prefs.auto_turn_sec,now);return;}
    if(is_tap && epub.impl && footnote_open_at(x,y))return;
    if(action!=PN_APP_TAP){pn_status_t status=active_step(action,now);report_reader_result(status);}
}
static void ble_wake_product_cb(void *ctx){pn_device_async_wake((pn_device_async_t *)ctx);}
// 最外层调度边界只读管理快照，不跨核读取已交出的介质。/ Observe owner state only, never inspect handed-off media.
static bool observe_scene(void){
    pn_scene_t b=scene_borrows();
    b.quota=pool.reserved;b.hub=hub_mode;b.probe=wifi_probe.impl!=NULL;b.index_gate=index_gate;
    b.first_confirmed=epub.impl?pn_epub_app_visible(&epub,&b.suspended):pn_reader_app_visible(&reader,&b.suspended);
    b.locked=locked;b.paused=atomic_load(&async_port.paused);
    b.lock_origin=lock_from_body?PN_SCENE_READER:lock_return==LOCK_RETURN_SETTINGS?PN_SCENE_MANAGEMENT:
        locked?(scene.locked?scene.lock_origin:scene.kind):PN_SCENE_SHELL;
    if(locked && lock_return==LOCK_RETURN_TRANSFER)b.hub=true;
    bool game=scoundrel.active || tsumego.active || klotski.active || xiangqi.active || nonogram.active || minesweeper.active || sokoban.active || sudoku.active;
    b.kind=usb.open?PN_SCENE_USB_MSC:transfer.impl?PN_SCENE_TRANSFER:online_assets.impl?PN_SCENE_ONLINE:
        game?PN_SCENE_GAME:b.reader || b.opening?PN_SCENE_READER:
        b.settings || b.overlay || files_mode || stats_mode || excerpts_ui.mode!=PN_EXUI_CLOSED?PN_SCENE_MANAGEMENT:PN_SCENE_SHELL;
    b.released=scene_released || (usb.open && usb.released) || (transfer.impl && transfer_view.released);
    b.tf_exclusive=(usb.open || transfer.impl || online_assets.impl) && !b.released;
    b.radio=transfer.impl && !transfer_view.released?PN_RF_TRANSFER:online_assets.impl?PN_RF_ONLINE:
        time_sync.impl?PN_RF_TIME:b.probe?(probe_scan?PN_RF_SCAN:PN_RF_PROBE):PN_RF_IDLE;
    b.starting=usb.open?usb.phase==PN_USB_STARTING:transfer.impl?transfer_view.phase==PN_TVIEW_STARTING:online_assets.impl && online_starting;
    b.stopping=usb.open?usb.stop_requested:transfer.impl?transfer_return || transfer_view.phase==PN_TVIEW_STOPPING:online_assets.impl && online_stopping;
    b.retry=!b.released && ((usb.open && usb.phase==PN_USB_FAILED) || (transfer.impl && transfer_view.phase==PN_TVIEW_FAILED));
    if(ota.impl){
        pn_device_ota_state_t state={0};
        if(pn_device_ota_state(&ota,&state)!=PN_OK)return false;
        if(!state.radio_released)b.radio=PN_RF_OTA;
        b.frozen=state.total && !state.radio_released;b.stopping=state.phase==PN_DEVICE_OTA_STOPPING;
        b.starting=state.phase==PN_DEVICE_OTA_CONNECTING;
    }
    if(!pn_scene_commit(&scene,b,&pool))return false;
    scene_released=false;return true;
}
/// 无效包仍进入取消流程，不延长自动锁屏期限。/ Invalid packets still cancel gestures without extending idle time.
static void record_input(const pn_device_input_event_t *e){
    if(e->kind!=PN_DASYNC_TOUCH || (e->valid && (e->count || e->ending || touch_held)))last_input=e->at;
}
static void device_task(void *arg){
#if defined(ESP_PLATFORM)
    // IDF 为每个任务在栈上预留 TLS，仅产品任务需要完整的峰值表。
    // IDF reserves TLS on every task stack. Only the product task needs the full peak table.
    static pn_profile_workspace_t profile_workspace;
    pn_profile_bind(&profile_workspace,profile_clock,profile_emit,NULL);
#endif
    #ifdef ESP_PLATFORM
    pn_status_t sha_status=pn_device_identity_init();ESP_LOGI(TAG,"Hardware SHA self-test status=%d",(int)sha_status);
    pn_device_power_init();
    pn_device_usb_diag_boot();
    {int rst=0;pn_device_usb_diag_t prev={0};pn_device_usb_diag_snapshot(&rst,&prev,NULL);
     bool abnormal=rst!=1 && rst!=3 && rst!=8;
     if(abnormal || (prev.valid && prev.stage!=PN_USB_DIAG_NONE && prev.stage!=PN_USB_DIAG_REMOUNT_DONE))
         ESP_LOGW(TAG,"Boot reset=%d prev_usb valid=%d stage=%u err=%ld ms=%lu slot0=%lu prio=%u ble=%u int=%lu dma=%lu phwm=%lu uhwm=%lu",
                  rst,(int)prev.valid,(unsigned)prev.stage,(long)prev.last_err,(unsigned long)prev.elapsed_ms,
                  (unsigned long)prev.notify_slot0,(unsigned)prev.prio_before,(unsigned)prev.ble_active,
                  (unsigned long)prev.internal_free,(unsigned long)prev.dma_largest,
                  (unsigned long)prev.product_stack_hwm,(unsigned long)prev.tusb_stack_hwm);
     else ESP_LOGI(TAG,"Boot reset=%d prev_usb valid=%d stage=%u",rst,(int)prev.valid,(unsigned)prev.stage);}
#endif
    (void)arg;pn_device_ota_boot_begin();esp_err_t error=nvs_flash_init();if(error!=ESP_OK){ESP_LOGE(TAG,"NVS unavailable: %s; preserving data",esp_err_to_name(error));vTaskDelete(NULL);return;}
    pn_profile_span_t board_span;pn_profile_begin(&board_span,NULL,"device.board-init");
    error=read_pico_init(&hardware);pn_profile_end(&board_span,error==ESP_OK?PN_OK:PN_IO);if(error!=ESP_OK){ESP_LOGE(TAG,"Board init failed: %s",esp_err_to_name(error));read_pico_deinit(&hardware);vTaskDelete(NULL);return;}
    // GL16改用同起点派生时序，消除翻页时旧字描边、新字空心；失败保留原表。
    // Use start-aligned derived GL16 timing to remove outlined old glyphs and hollow new ones on turns; keep the original on failure.
#if defined(ESP_PLATFORM)
    {pn_device_wave_info_t wave;if(pn_device_wave_init(&E0470_WAVEFORM,E0470_TRIM_HOLD,&wave)){hardware.hl.waveform=pn_device_wave_aligned();ESP_LOGI(TAG,"GL16 start-aligned phases=%d/%d start=%d",wave.phases,wave.original_phases,wave.start);}
     else ESP_LOGW(TAG,"GL16 start alignment unavailable; original timing kept");}
    {pn_device_wave_info_t full_wave;if(pn_device_wave_full_init(&E0470_FULL_WAVEFORM,E0470_TRIM_HOLD,&full_wave)){ESP_LOGI(TAG,"GL16 full start-aligned phases=%d/%d start=%d",full_wave.phases,full_wave.original_phases,full_wave.start);}
     else ESP_LOGW(TAG,"GL16 full start alignment unavailable; original full table kept");}
#endif
    int vcom=0;if(!hardware.pmu_ready || !pn_device_pmu_init() || pn_device_pmu_vcom_get(&vcom)!=ESP_OK){ESP_LOGE(TAG,"Factory VCOM unavailable; display withheld");read_pico_deinit(&hardware);vTaskDelete(NULL);return;}
    epd_set_vcom((uint16_t)vcom);
    size_t available=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    size_t budget=available>PN_HW_PSRAM_RESERVE?available-PN_HW_PSRAM_RESERVE:0;if(budget>PN_HW_POOL_BYTES)budget=PN_HW_POOL_BYTES;
    pn_device_install_init(psram_alloc,psram_free);
    if(pn_pool_init(&pool,budget,psram_alloc,psram_free,NULL)!=0){read_pico_deinit(&hardware);vTaskDelete(NULL);return;}
#ifdef ESP_PLATFORM
    pool.largest_free=psram_largest;
#endif
    pn_pool_product_budget(&pool);
    pn_cache_attach(&pool,&cover_cache_owner,PN_CACHE_COVER,NULL,cover_bytes,cover_drop);
    pn_media_init(&sd_media);pn_media_init(&data_media);pn_media_init(&wallpaper_media);pn_device_pmu_drain_events();esp_fill_random(cover_salt,sizeof cover_salt);
    if(pn_device_pmu_report_ready()!=ESP_OK){ESP_LOGE(TAG,"PMU running handshake failed; display withheld");read_pico_deinit(&hardware);vTaskDelete(NULL);return;}
    // 开机加载屏幕方向与横屏偏好，并应用至 epdiy 与运行时视口契约（不改动 vendor read_pico_init）。
    // Load persisted display orientation & landscape prefs at boot and apply to epdiy & UI viewport contract without modifying vendor read_pico_init.
    if(!data_ready){boot_data_tried=true;data_ready=mount_data();}
    {
        pn_orientation_t boot_orient=PN_ORIENT_PORTRAIT;
        pn_landscape_prefs_t boot_lp=pn_landscape_prefs_default();
        if(data_ready){
            (void)pn_display_orient_load_dir(&data_media,"/data/progress",&boot_orient);
            (void)pn_landscape_prefs_load_dir(&data_media,"/data/progress",&boot_lp);
        }
        pn_ui_set_orientation(boot_orient);
        pn_landscape_prefs_set_active(&boot_lp);
#ifdef ESP_PLATFORM
        epd_set_rotation(boot_orient==PN_ORIENT_LANDSCAPE_R?EPD_ROT_LANDSCAPE:
                         boot_orient==PN_ORIENT_LANDSCAPE_L?EPD_ROT_INVERTED_LANDSCAPE:
                         EPD_ROT_INVERTED_PORTRAIT);
#endif
    }
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
    list_vcom_valid=true;
#endif
    pn_device_async_start(&async_port,&hardware,present_panel,rails_idle_check,rails_release);pn_device_async_bind_product(&async_port);async_port.overlap=reader_overlap;pn_device_power_sleep_pins();
    pn_device_ble_init(ble_wake_product_cb,&async_port);
#if defined(ESP_PLATFORM)
    ripple_memory_ensure(); // 开机早分配行段表，PSRAM尚未碎片化 / Allocate row runs early at boot, before PSRAM fragments
#endif
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
    async_port.feedback=feedback_panel;
#endif
#if PN_DEVICE_TEST_CONSOLE
    pn_device_test_console_start(&async_port,test_console_shown);
#endif
    if(!async_port.input_active || !async_port.display_active)ESP_LOGW(TAG,"Async task startup degraded: input=%d display=%d",(int)async_port.input_active,(int)async_port.display_active);
    clock_read_boot(now_ms());
    show_boot_brand();
    pn_page_index_space_port(index_space,NULL);
    pn_page_index_tf_space_port(tf_index_space,NULL);
    pn_semantic_file_space_port(semantic_space,NULL);
#ifdef ESP_PLATFORM
    pn_reading_store_scan_port(pn_lfs_scan);
#endif
    pn_resume_space_ports(tf_index_space,semantic_space,NULL);
    (void)pn_catalog_index_init(&catalog_index,&pool,&sd_media,book_directory,PN_SD_MOUNT "/" PN_SD_INDEX_CACHE);
    status_bar_prefs=pn_status_bar_prefs_default();pn_status_bar_set_active(&status_bar_prefs);
    gesture_prefs=pn_gesture_prefs_default();pn_device_async_gestures(&async_port,&gesture_prefs);
    start_reader();pn_reader_input_t input={0};pn_tap_t tap={0};int hold_hit=-1;uint64_t hold_start=0,hold_last=0;bool hold_fired=false;uint64_t last_card=0,last_key=0,last_ui_retry=0,boot=now_ms();
    pn_async_scope_t scope;bool scope_active=false;pn_tap_press_t navigation_press={0};pn_shelf_gesture_t shelf_gesture={0};pn_root_swipe_t root_swipe={0};
#define POWER_IDLE_ROUNDS 100u ///< 约1秒，覆盖输入后的邻页预排与字形预热 / About one second, covering neighbor prefetch and glyph warming after input
    bool battery_pending=false;uint64_t battery_retry=0; ///< 充电图标待更新及失败重试时点 / Pending charging icon and retry deadline
    unsigned power_idle=0; ///< 连续无输入轮数（每轮约10ms）/ Consecutive rounds without input (about 10 ms each)
    unsigned background_rounds=0; ///< 连续1ms让出的预热轮数 / Consecutive warming rounds using 1 ms yields
    for(;;){uint64_t now=now_ms();
#if defined(CONFIG_PN_WAKE_TRACE) && CONFIG_PN_WAKE_TRACE
        wake_trace_poll(now);
#endif
        if(scope_active)pn_async_end(&scope);
        if(!observe_scene() && scene_errors<UINT_MAX)scene_errors++;
        bool body=reader_body_active();
        reading_stats_poll(body && !opening && !reader_turn_pending);
        uint32_t view=locked?1:scoundrel.active?30:tsumego.active?25:klotski.active?24:xiangqi.active?23:nonogram.active?22:minesweeper.active?21:sokoban.active?20:sudoku.active?19:opening?18:fonts.active?2:toc.active?3:styles.active?4:jump_ui.active?PN_JUI_VIEW:bookmarks.mode!=PN_BUI_CLOSED?6:dict_ui.mode!=PN_DUI_CLOSED?27:footnote_ui.active?28:lp_menu.active?29:actions_mode?7:settings_ui.impl?8:wallpaper_ui.impl?(wallpaper_ui.screen==PN_WUI_PREVIEW?PN_DASYNC_PREVIEW:PN_DASYNC_WALLPAPER):font_manage.impl?10:hub_mode?11:index_mode?12:search_mode?13:toolbar_open?14:body?15:home_mode?16:17;
        if(!opening && !wallpaper_ui.impl && shelf_mode && !home_mode && shelf_page)view+=(uint32_t)shelf_page->index*32u;
        bool vlayout=false;uint16_t lbar=0,rbar=0;reader_bar_rails(&vlayout,&lbar,&rbar);
        pn_device_async_reader_mode(&async_port,vertical_turn,reader_bars_hidden());
        pn_device_async_bar_rails(&async_port,vlayout,lbar,rbar);
        bool on_root=root_navigation_hit(80,pn_w_nav_y()+40)>=0;
        bool eager_nav=!pn_root_swipe_delays_nav(&gesture_prefs);
        pn_device_async_root_view(&async_port,view,body,input_flags,on_root && eager_nav);
        pn_device_input_event_t queued={0};pn_status_t available=async_port.input_active?pn_device_async_take(&async_port,&queued):PN_EMPTY;
        if(available!=PN_EMPTY){reading_stats_pause();resource_previews_close();}
        // 有输入立即回到最高频；连续空闲约1秒才放锁，交互中不反复切频。/ Input returns to maximum at once; release only after about one second idle so interaction does not toggle frequency.
        if(available==PN_OK){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);pn_feedback_idle_activity(&feedback_idle,now);}
        // 输入健康：首个事件立即记录，之后计数变化时最多每分钟一行。/ Input health: log the first event at once, then at most one line a minute when counters change.
        {static bool first_logged;static uint64_t health_at;static unsigned last_reads,last_errors,last_sent;unsigned reads=atomic_load(&async_port.touch_reads),errors=atomic_load(&async_port.touch_errors),sent=atomic_load(&async_port.events_sent);
         if((available==PN_OK && !first_logged) || (now-health_at>=60000u && (reads!=last_reads || errors!=last_errors || sent!=last_sent))){
            if(available==PN_OK && !first_logged){first_logged=true;ESP_LOGI(TAG,"Input first event kind=%d after boot=%llu ms",(int)queued.kind,(unsigned long long)(now-boot));}
            else ESP_LOGI(TAG,"Input health reads=%u errors=%u events=%u touch_wake=%d",reads,errors,sent,(int)async_port.touch_wake);
            health_at=now;last_reads=reads;last_errors=errors;last_sent=sent;}}
        pn_device_power_busy(PN_POWER_SESSION,transfer.impl!=NULL || time_sync.impl!=NULL || ota_busy() || wifi_probe.impl!=NULL || usb.open || opening);
        pn_async_begin(&async_port.input,&scope,available==PN_EMPTY);scope_active=true;
        if(available==PN_OK || available==PN_CANCELLED){
            // 同页触摸/按键只暂停；真正开书/换页/锁屏入口仍释放，低余量不保活。/ Same-page touch/keys pause; opening/paging/locking still release work, with no retention under low headroom.
            bool keep_cover=(queued.kind==PN_DASYNC_TOUCH || queued.kind==PN_DASYNC_KEY) && shelf_mode && !covers_inactive && !actions_mode && !locked && !status_page && !reading_menu && pool.used<=pool.limit && pool.limit-pool.used>=512u*1024u;
            if(keep_cover)pn_cover_write_abort(&cover_work.writer);else pn_cover_work_abort(&cover_work);
            pn_epub_app_cache_activity(&epub,now_ms());pn_reader_app_cache_activity(&reader,now_ms());}
        if(available==PN_CANCELLED && lp_menu.active && lp_menu.tracking && queued.kind==PN_DASYNC_TOUCH){
            // 浮条切换了视图代数，仍须处理同一根手指已排队的抬手。/ A queued release from the originating reader still completes its drag.
            if(!queued.valid || queued.count>1){lp_menu.tracking=false;lp_menu_close(true);}
            else if(!queued.count){
                if(queued.ending)lp_menu_drag(queued.x,queued.y);
                lp_menu.tracking=false;if(lp_menu.release_command)apply_selection(lp_menu.release_command);
            }
        }
        if(available==PN_CANCELLED){pn_reader_input_cancel(&input);pn_key_cancel(&keys);int ignored;(void)pn_tap_feed(&tap,1,-1,false,&ignored);
            if(jump_ui.active && queued.pointer==PN_JUI_POINTER_CANCEL)(void)pn_jump_ui_pointer(&jump_ui,queued.pointer,0,0,false);
            if(queued.kind==PN_DASYNC_TOUCH && queued.valid && !queued.count){
                (void)pn_tap_feed(&tap,0,-1,true,&ignored);(void)pn_tap_feed(&tap,0,-1,true,&ignored);
            }
            // 旧页有效松手只解除输入所有权，不把旧坐标交给新页面。/ Valid releases from an old view only end input ownership; never route old coordinates into the new page.
            root_swipe=(pn_root_swipe_t){.blocked=queued.kind==PN_DASYNC_TOUCH && (!queued.valid || queued.count!=0)};
            root_navigation_cancel(&navigation_press,&queued);hold_hit=-1;touch_held=false;
            if(queued.kind==PN_DASYNC_TOUCH && queued.valid && !queued.count){int ignored;(void)pn_shelf_gesture_feed(&shelf_gesture,false,false,0,0,0,true,-1,now,&ignored);}else shelf_gesture=(pn_shelf_gesture_t){.blocked=true};
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
            pn_status_t motion;(void)pn_font_manage_pointer(&font_manage,0,0,0,false,now,present,NULL,&motion);
            (void)pn_toc_ui_pointer(&toc,0,0,0,false,now,present,NULL,&motion);
#endif
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
            feedback_restore();
#endif
        }
        if(available==PN_OK){record_input(&queued);
            if(queued.kind!=PN_DASYNC_TOUCH || queued.count>0)pn_auto_turn_stop(&auto_turn);
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
            if(queued.kind!=PN_DASYNC_TOUCH)feedback_restore();
#endif
            if(queued.kind==PN_DASYNC_KEY && !locked)handle_key(queued.key,queued.key_event);
            if(queued.kind==PN_DASYNC_OPEN_CANCEL && !locked && !usb.open)opening_cancel(queued.key);
            if(queued.kind==PN_DASYNC_ACTION && body && !locked){execute_reader_action(queued.action,queued.x,queued.y,queued.tap,now,&tap,&input);}}
        if(!async_port.display_active)rails_idle_check(now);
        if(transfer.impl)tick_transfer(now);
        if(online_assets.impl)tick_online(now);
        if(usb.open)tick_usb(now);
        if(time_sync.impl)tick_time_sync(now);
        if(ota.impl)tick_ota(now);
        if(wifi_probe.impl)tick_wifi_probe(now);
        if(data_ready)pn_device_ble_load_storage(&data_media,"/data/progress");
        if(!usb.open){
            pn_w_status_snapshot_t bt_ws=pn_w_status_snapshot();
            bool settings_ble=settings_ui.impl && pn_settings_ui_showing_ble(&settings_ui);
            pn_reader_action_t bt_action=PN_APP_OPEN;
            bool bt_ui_dirty=false;
            pn_device_ble_poll(data_ready?&data_media:NULL,data_ready?"/data/progress":NULL,
                               reader_body_active(),settings_ble && !locked,
                               bt_ws.battery,bt_ws.charging,
                               settings_ui.impl?&settings_ui:NULL,now,&bt_action,&bt_ui_dirty);
            if(bt_ui_dirty && settings_ui.impl && !locked && !touch_held && !tap.down)(void)pn_settings_ui_present(&settings_ui,present,NULL);
            if(toolbar_open && !locked && !touch_held && !tap.down &&
               strcmp(toolbar_ble_drawn,pn_device_ble_toolbar_status()))toolbar_show_notice(NULL);
            if(bt_action!=PN_APP_OPEN && reader_body_active()){
                last_input=now_ms();power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);
                execute_reader_action(bt_action,0,0,false,now_ms(),&tap,&input);
            }
        }
        // 首启确认只看固件自身：内部记录可读、输入/显示任务在线、开机图后又成功推出一帧；无卡、坏书或提示页不算失败。
        // First-boot confirmation checks the firmware itself: readable internal records, live input/display tasks and one more frame after boot art; no card, bad books or notice pages are not failures.
        if(data_ready && shelf_prefs_loaded && input_flags_loaded && panel_known && async_port.input_active && async_port.display_active && presents_ok>=2u)(void)pn_device_ota_boot_confirm(true);
        if(!transfer.impl && !usb.open && !locked && sd_recovery.pending)tick_sd_recovery(now);
        {static uint64_t last_battery,last_clock,date_minute;if(now-last_battery>=5000 || !last_battery){last_battery=now;bool charging=pn_w_status_snapshot().charging;battery_publish(pn_device_battery_sample());battery_pending|=charging!=pn_w_status_snapshot().charging;}if(now-last_clock>=10000 || !last_clock){last_clock=now;clock_tick(now);if(settings_ui.impl && pn_settings_ui_showing_time(&settings_ui) && now/60000u!=date_minute){date_minute=now/60000u;update_time_ui(true);}}} // 清醒时每5秒读取电量/充电，只有充电状态变化请求补画；日期页仍按分钟推进。/ Poll battery/charge every 5 s while awake; only charge transitions request a patch, with the date page still advancing by minute.
        {static uint64_t prefs_retry;
         if(!opening && data_ready && (!shelf_prefs_loaded || !input_flags_loaded || !vertical_turn_loaded || !auto_lock_loaded || !status_bar_loaded || !gesture_prefs_loaded) && now>=prefs_retry){
            prefs_retry=now+3000;
            if(!shelf_prefs_loaded && pn_settings_load_shelf(&data_media,"/data/progress",&shelf_prefs)==PN_OK){shelf_prefs_loaded=true;if(shelf_mode)show_shelf("",false);}
            if(!input_flags_loaded && pn_settings_load_flags(&data_media,"/data/progress",&input_flags)==PN_OK){input_flags_loaded=true;sync_mgmt_refresh_limit(input_flags);}
            if(!vertical_turn_loaded && pn_settings_load_vertical_turn(&data_media,"/data/progress",&vertical_turn)==PN_OK)vertical_turn_loaded=true;
            if(!auto_lock_loaded && pn_settings_load_auto_lock(&data_media,"/data/progress",&auto_lock_minutes)==PN_OK)auto_lock_loaded=true;
            if(!status_bar_loaded && pn_settings_load_status_bar(&data_media,"/data/progress",&status_bar_prefs)==PN_OK){status_bar_loaded=true;pn_status_bar_set_active(&status_bar_prefs);}
            if(!gesture_prefs_loaded && pn_settings_load_gestures(&data_media,"/data/progress",&gesture_prefs)==PN_OK){gesture_prefs_loaded=true;pn_device_async_gestures(&async_port,&gesture_prefs);}
            if(!index_wait_loaded && pn_settings_load_index(&data_media,"/data/progress",&index_wait)==PN_OK)index_wait_loaded=true;
         }} // 读取失败限频重试，不能每10ms重复访问存储。/ Rate-limit failed loads instead of repeating storage reads every 10 ms.
        input.config=(pn_reader_input_config_t){.left_hand=(input_flags&PN_INPUT_LEFT_HAND)!=0,.no_swipe=(input_flags&PN_INPUT_NO_SWIPE)!=0,.no_edge_tap=(input_flags&PN_INPUT_NO_EDGE_TAP)!=0,.no_keys=(input_flags&PN_INPUT_NO_KEYS)!=0,.vertical_turn=vertical_turn,.full_screen=reader_bars_hidden(),.vertical_layout=vlayout,.left_bar=lbar,.right_bar=rbar,.use_gestures=true,.gestures=gesture_prefs};
        if((prebuilding || index_migration.dir) && (available!=PN_EMPTY || locked || opening || reader_active() || !shelf_mode || !prebuild_power() ||
           transfer.impl || online_assets.impl || usb.open || ota_busy() || sd_media.usb_pending))identity_job_stop();
        if(!transfer.impl && !online_assets.impl && !usb.open && !ota.impl && now-last_card>=250){last_card=now;
            if(sd_media.available && pn_device_card_presence()==PN_STALE_MEDIA){
                if(reader_active()){
                    if(epub.impl)(void)pn_epub_app_media_lost(&epub);else (void)pn_reader_app_media_lost(&reader);
                    if(!stop_reader())continue;
                }else (void)pn_media_detach(&sd_media);
                pn_reader_input_cancel(&input);
                pn_wallpaper_ui_close(&wallpaper_ui);pn_font_manage_close(&font_manage);
                if(!system_font_release())continue;
                selected_path[0]=0;message("卡已移除","保留上次阅读位置\n插卡后点下方重试");
            }
        }
        if((async_port.input_active && available==PN_OK && queued.kind==PN_DASYNC_POWER) || (!async_port.input_active && now-last_key>=100)){last_key=now;if((async_port.input_active || pn_device_pmu_take_key_short()) && now-boot>=1000){pn_reader_input_cancel(&input);
                if(usb.open){usb_return=true;usb_lock=true;usb_home=false;pn_device_usb_request_stop(&usb);}
                else if(transfer.impl){transfer_return=true;transfer_lock=true;(void)pn_device_transfer_request_stop(&transfer);}
                else if(online_assets.impl){online_lock_pending=true;(void)pn_device_online_request_stop(&online_assets);}
                else if(time_sync.impl){time_lock_pending=true;(void)pn_device_time_request_stop(&time_sync);}
                else if(ota.impl){if(!ota_lock_pending){ota_lock_pending=true;update_command(PN_SETUI_UPDATE_CANCEL);}}
                else if(wifi_probe.impl){probe_lock_pending=true;(void)pn_device_wifi_probe_stop(&wifi_probe);}
                else if(locked){last_input=now;if(lock_peripherals_pending){lock_wake_pending=true;lock_sleep_wait();}else{resume_reader();if(locked)lock_sleep_retry("resume-failed",0);unlocked_at=now_ms();}}
                else if(now>=unlocked_at && now-unlocked_at<1500){} // 解锁后紧接的连按不再锁屏 / Presses right after unlocking never relock
                else if(prepare_lock())lock_and_sleep("");}}
        // 按键路径可能睡眠后更新last_input；重取当前时间，避免睡前时间减去唤醒时间下溢后立即锁屏。
        // The key path can sleep and update last_input; refresh time to avoid subtracting wake time from pre-sleep time.
        now=now_ms();
        // 无操作满设定时间自动锁屏（0表示从不自动锁屏）；传输中由其停止流程负责。
        // Auto-lock after the configured idle timeout (0 disables auto-lock); transfers handle their own stop flow.
        // 升级只等确认时也自动锁屏：先取消会话，停止完成后由tick_ota锁屏，新版本留在非活动槽不切换。
        // Auto-lock also while an update merely awaits confirmation: cancel first and let tick_ota lock after shutdown, leaving the inactive slot unselected.
        // 自动翻页推进：翻页成功自动重置空闲计时避免触发自动锁屏，到书尾或出错立即停表。
        // Auto page-turn tick: successful turns refresh last_input to defer auto-lock; EOF or errors stop it cleanly.
        if(!body || locked || opening)pn_auto_turn_stop(&auto_turn);
        else if(!touch_held && !tap.down && pn_auto_turn_due(&auto_turn,now)){
            pn_status_t ast=active_step(PN_APP_NEXT,now);
            if(ast==PN_OK){pn_auto_turn_receipt(&auto_turn,now_ms(),true);last_input=now_ms();}
            else{pn_auto_turn_receipt(&auto_turn,now_ms(),false);report_reader_result(ast);}
        }
        uint64_t auto_lock_ms=pn_settings_auto_lock_ms(auto_lock_minutes);
        if(PN_AUTO_LOCK && auto_lock_ms>0u && !locked && !transfer.impl && !online_assets.impl && !usb.open && !time_sync.impl && !ota_busy() && !wifi_probe.impl && !ota_lock_pending && now>=last_input && now-last_input>=auto_lock_ms && now-boot>=auto_lock_ms){pn_reader_input_cancel(&input);
            if(ota.impl){ota_lock_pending=true;update_command(PN_SETUI_UPDATE_CANCEL);}else if(prepare_lock())lock_and_sleep("");else last_input=now;}
        lock_sleep_retry_tick(now_ms(),available==PN_EMPTY);now=now_ms();
        #if PN_DEVICE_TEST_CONSOLE
        {unsigned target=pn_device_test_console_take_anchor();
         if(target && !locked && !opening && epub.impl && reader_active() && !status_page && !toolbar_open &&
            !footnote_ui.active && !lp_menu.active && !styles.active && !fonts.active && !toc.active &&
            !jump_ui.active && bookmarks.mode==PN_BUI_CLOSED && dict_ui.mode==PN_DUI_CLOSED){
            pn_status_t result=pn_epub_app_element_jump(&epub,(target>>16)-1,target&65535u,now_ms(),present,NULL);
            ESP_LOGI(TAG,"Anchor result=%d",result);
            report_reader_result(result);
         }}
        {unsigned mode;if(pn_device_test_console_take_cache(&mode)){
            if(locked || opening || reader_active())ESP_LOGW(TAG,"Bootstrap test rejected: return to idle home first");
#ifdef PN_DIAG_VOLATILE
            else if(mode==11){
                unsigned reads=0;
                uint64_t start=now_ms();
                pn_status_t s=PN_BUSY;
                if(home_mode && shelf_mode && reading_stats.loaded && !usb.open && !transfer.impl && !online_assets.impl && !ota_busy()){
                    identity_job_stop();
                    s=pn_journal_diag_check(&data_media,"/data/progress",reading_stats_admit,&reads);
                }
                ESP_LOGW(TAG,"Counter read-only status=%d reads=%u ms=%llu",(int)s,reads,(unsigned long long)(now_ms()-start));
            }
#endif
            else if(mode>=7){
                // 只重走已有候选的完整预建，不移除任何证明。/ Exercise the full powered job without removing existing proofs.
                unsigned slot=mode-7;
                pn_status_t built=PN_EMPTY;
                if(home_mode && shelf_mode && !usb.open && !transfer.impl && !online_assets.impl && !ota_busy() &&
                   sd_media.available && !sd_media.usb_pending && prebuild_power() && recent_snapshot && slot<recent_snapshot->count &&
                   recent_snapshot->items[slot].format==PN_BOOK_EPUB){
                    const char *path=recent_snapshot->items[slot].path;
                    identity_job_stop();identity_cache_ready();
                    built=pn_identity_cache_job_begin(&identity_job,&pool,&sd_media,path);
                    if(built==PN_OK && !prebuild_begin(PN_BOOK_EPUB))built=PN_NO_MEMORY;
                    if(built==PN_OK)identity_idle_probe.activity=last_input;
                    ESP_LOGI(TAG,"Prebuild candidate bytes=%llu",(unsigned long long)recent_snapshot->items[slot].source_size);
                }
                ESP_LOGI(TAG,"Prebuild request slot=%u status=%d",slot,(int)built);
            }
            else if(mode==6){fresh_next=false;cold_proof_next=true;ESP_LOGI(TAG,"Source miss armed");}
            else if(mode==4 || mode==5){
                cold_proof_next=false;
                if(pn_hot_session_drop_for_switch(&hot_session)==PN_OK){
#ifdef PN_DIAG_VOLATILE
                    // 验收会话启动后仅对内部日志使用内存副本。TF 安装仍使用原事务。/ Shadow internal journals only. Keep the actual TF installation transaction.
                    static bool shadowed;
                    if(mode==4 && !shadowed && reading_stats.loaded){
                        size_t bytes=96*1024;
                        void *memory=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
                        shadowed=pn_journal_diag_overlay(memory,bytes)==PN_OK;
                        if(!shadowed)heap_caps_free(memory);
                    }
                    ESP_LOGW(TAG,"Volatile journal until reboot=%d",shadowed);
#endif
                    pn_epub_diag_pause_recents(mode==4);recent_loaded=false;last_read_known=false;
                    ESP_LOGI(TAG,"Archive recent writes paused=%d",mode==4);
                }
            }
            else if(mode==3){cold_proof_next=false;fresh_next=true;ESP_LOGI(TAG,"Isolated archive open armed");}
            else{cold_proof_next=false;fresh_next=false;pn_bootstrap_diag_fault(mode);ESP_LOGI(TAG,"Bootstrap test fault=%u (read-only injection)",mode);}
        }}
        if(locked)loading_preview_active=false;
        {unsigned pose;
         if(pn_device_test_console_take_loading(&pose)){
            if(locked || reader_active() || opening || (!loading_preview_active && (!home_mode || !shelf_mode || focus_page())) || pool.used>pool.limit || pool.limit-pool.used<512u*1024u)ESP_LOGW(TAG,"Loading preview rejected: return to idle home first");
            else{
                // 演示只在首页进入，阻止旧菜单触点；产品owner绘制，不创建书对象或写进度。/ Enter rehearsal only from home and suppress old menu contacts; the product owner draws without creating books or saving progress.
                bool already_shown=loading_preview_active;pn_cover_work_abort(&cover_work);loading_preview_active=true;status_page=true;shelf_mode=false;
                // 下一轮随状态页发布视图，避免提前改代次取消本次绘制。/ Publish the status view next tick, avoiding self-cancellation by an early generation change.
                pn_status_t visual=already_shown?show_loading_motion(pose):show_loading_phase("",pose);last_input=now_ms();
                ESP_LOGI(TAG,"Loading preview pose=%u status=%d",pose,(int)visual);
                if(visual!=PN_OK){loading_preview_active=false;show_shelf("",false);}
            }
         }}
        if(loading_preview_active){pn_device_power_busy(PN_POWER_PRODUCT,false);pn_device_async_wait(&async_port,50);continue;}
        #endif
        if(opening){
            // 加载态独占内容路由；紧急键/电源先处理，普通书架触点与后台画面不进入旧页面。
            // Loading owns content routing: urgent keys/power run first; ordinary shelf contacts and background draws never reach the old page.
            if(!async_port.input_active && hardware.touch_ready){cst836u_touch_t touch={0};bool ending=false;bool valid=cst836u_read(hardware.touch,&touch)==ESP_OK && pn_device_touch_normalize(&touch,&ending)==PN_OK;int key=-1;pn_key_event_t event=pn_key_feed(&keys,touch.count,touch.x,touch.y,valid,now_ms(),&key);if(event!=PN_KEY_NONE)handle_key(key,event);}
            if(opening && available==PN_EMPTY){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);(void)tick_opening();}
            // 顺序整书校验每轮仍检查输入，每四轮让出一拍。其他加载任务保留原等待策略。
            // Poll input every batch during sequential hashing, sleep one tick every fourth batch.
            uint64_t hashed,total;
            if(available==PN_EMPTY && pn_epub_app_open_job_progress(&foreground_open,&hashed,&total)==PN_OK && hashed && hashed<total){
                if(++background_rounds>=4u){background_rounds=0;pn_device_async_wait(&async_port,1);}
            }else if(++background_rounds>=50u){background_rounds=0;pn_device_async_wait(&async_port,10);}else pn_device_async_wait(&async_port,1);
            continue;
        }
        if(reader_active() && !locked){pn_status_t saved=epub.impl?pn_epub_app_tick(&epub,now_ms()):pn_reader_app_tick(&reader,now_ms());if(saved==PN_OK)progress_save_failed=false;else if(saved!=PN_BUSY){progress_save_failed=true;ESP_LOGW(TAG,"Pending progress save: %d",(int)saved);}}
        if(available==PN_EMPTY)retry_settings_ui(now,&last_ui_retry);
        if(bookmarks.mode!=PN_BUI_CLOSED && !bookmarks.presented && !locked && now-last_ui_retry>=1000){last_ui_retry=now;(void)pn_bookmark_ui_present(&bookmarks,present,NULL);}
        if(toc.active && !toc.presented && !locked && now-last_ui_retry>=1000){last_ui_retry=now;(void)pn_toc_ui_present(&toc,present,NULL);}
        if(styles.active && !styles.presented && !locked && now-last_ui_retry>=1000){last_ui_retry=now;(void)pn_style_ui_present(&styles,present,NULL);}
        if(jump_ui.active && !jump_ui.presented && !locked && now-last_ui_retry>=1000){last_ui_retry=now;(void)pn_jump_ui_present(&jump_ui,present,NULL);}
        if(jump_ui.active && !locked && available==PN_EMPTY)(void)pn_jump_ui_preview_tick(&jump_ui,now,jump_preview_present,present,NULL);
        if(styles.request_fonts && !locked){styles.request_fonts=false;(void)pn_font_ui_open(&fonts,&pool,epub.impl?NULL:&reader,epub.impl?&epub:NULL,PN_SD_MOUNT "/" PN_SD_FONTS,present,NULL);pn_font_ui_return_to(&fonts,pn_style_ui_render,&styles);}
        if(fonts.active && !fonts.presented && !locked && now-last_ui_retry>=1000){last_ui_retry=now;(void)pn_font_ui_present(&fonts,present,NULL);}
        if(!lock_peripherals_pending && hardware.touch_ready && (!async_port.input_active || (available==PN_OK && queued.kind==PN_DASYNC_TOUCH))){cst836u_touch_t touch={0};esp_err_t read;bool ending=false;uint64_t touch_at=now_ms();if(async_port.input_active){touch.count=queued.count;touch.x=queued.x;touch.y=queued.y;read=queued.valid?ESP_OK:ESP_FAIL;ending=queued.ending;touch_at=queued.at;}else{read=cst836u_read(hardware.touch,&touch);if(read==ESP_OK && pn_device_touch_normalize(&touch,&ending)!=PN_OK)read=ESP_FAIL;}pn_reader_action_t action;if(!async_port.input_active && read==ESP_OK && (touch.count || ending || touch_held))last_input=touch_at;touch_held=read==ESP_OK && touch.count>0;
            if(!async_port.input_active && (read!=ESP_OK || touch.count)){
                if(shelf_mode && !covers_inactive && pool.used<=pool.limit && pool.limit-pool.used>=512u*1024u)pn_cover_write_abort(&cover_work.writer);else pn_cover_work_abort(&cover_work);
                pn_epub_app_cache_activity(&epub,now_ms());pn_reader_app_cache_activity(&reader,now_ms());}
            if(lp_menu.active && lp_menu.tracking){
                if(read!=ESP_OK || touch.count>1){lp_menu.tracking=false;lp_menu_close(true);}
                else{
                    if(touch.count || ending)lp_menu_drag(touch.x,touch.y);
                    if(!touch.count){lp_menu.tracking=false;if(lp_menu.release_command)apply_selection(lp_menu.release_command);}
                }
                tap=(pn_tap_t){0};continue;
            }
            pn_reader_action_t shortcut=PN_APP_OPEN;
            bool list_consumed=pn_root_swipe_feed(&root_swipe,&gesture_prefs,on_root?view:0,touch.count,touch.x,touch.y,read==ESP_OK,ending,&shortcut);
            if(shortcut==PN_APP_REFRESH || shortcut==PN_APP_LOCK){
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
                feedback_restore();
#endif
                if(shortcut==PN_APP_LOCK){if(prepare_lock())lock_and_sleep("");}
                else{atomic_store(&deep_clean_pending,true);
                    if(settings_ui.impl)(void)pn_settings_ui_present(&settings_ui,present,NULL);
                    else if(hub_mode)show_hub();else (void)draw_shelf(PN_REFRESH_GC16);}
            }
            if(!list_consumed && eager_nav)list_consumed=root_navigation_touch(&navigation_press,touch.count,touch.x,touch.y,read==ESP_OK,&scope);
            if(list_consumed)shelf_gesture=(pn_shelf_gesture_t){0};
            else list_consumed=shelf_content_touch(&shelf_gesture,touch.count,touch.x,touch.y,read==ESP_OK,ending,touch_at);
            if(list_consumed){pn_reader_input_cancel(&input);tap=(pn_tap_t){0};hold_hit=-1;hold_fired=false;}
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
            if(!list_consumed && !locked && font_manage.impl){bool was_list_down=pn_font_manage_motion_stats(&font_manage).down;pn_status_t motion;
                list_consumed=pn_font_manage_pointer(&font_manage,touch.count,touch.x,touch.y,read==ESP_OK,touch_at,present,NULL,&motion);
                if(list_consumed){pn_reader_input_cancel(&input);tap=(pn_tap_t){0};hold_hit=-1;hold_fired=false;
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
                    if(!was_list_down && pn_font_manage_motion_stats(&font_manage).down && !pn_font_manage_motion_stats(&font_manage).active)feedback_begin(touch.x,touch.y);
                    if(!touch.count || read!=ESP_OK)feedback_restore();
#else
                    (void)was_list_down;
#endif
                    if(motion!=PN_OK && motion!=PN_EMPTY && motion!=PN_CANCELLED && motion!=PN_BUSY)ESP_LOGW(TAG,"Font list input status=%d",(int)motion);
                }}
            else if(!list_consumed && !locked && toc.active){bool was_list_down=pn_toc_ui_motion_stats(&toc).down;pn_status_t motion;
                list_consumed=pn_toc_ui_pointer(&toc,touch.count,touch.x,touch.y,read==ESP_OK,touch_at,present,NULL,&motion);
                if(list_consumed){pn_reader_input_cancel(&input);tap=(pn_tap_t){0};hold_hit=-1;hold_fired=false;
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
                    if(!was_list_down && pn_toc_ui_motion_stats(&toc).down && !pn_toc_ui_motion_stats(&toc).active)feedback_begin(touch.x,touch.y);
                    if(!touch.count || read!=ESP_OK)feedback_restore();
#else
                    (void)was_list_down;
#endif
                    if(motion!=PN_OK && motion!=PN_EMPTY && motion!=PN_CANCELLED && motion!=PN_BUSY)ESP_LOGW(TAG,"TOC motion input status=%d",(int)motion);
                }}
#endif
            if(!locked && klotski.active){
                int command=pn_klotski_touch(&klotski,touch.count,touch.x,touch.y,read==ESP_OK);
                if(command>0)klotski_command(command);
                list_consumed=true;pn_reader_input_cancel(&input);tap=(pn_tap_t){0};
                if(!async_port.input_active){int key=-1;pn_key_event_t event=pn_key_feed(&keys,touch.count,touch.x,touch.y,read==ESP_OK,now_ms(),&key);if(event!=PN_KEY_NONE)handle_key(key,event);}
            }
            if(!locked && nonogram.active){
                int command=pn_nonogram_touch(&nonogram,touch.count,touch.x,touch.y,read==ESP_OK);
                if(command>0)nonogram_command(command);
                list_consumed=true;pn_reader_input_cancel(&input);tap=(pn_tap_t){0};
                if(!async_port.input_active){int key=-1;pn_key_event_t event=pn_key_feed(&keys,touch.count,touch.x,touch.y,read==ESP_OK,now_ms(),&key);if(event!=PN_KEY_NONE)handle_key(key,event);}
            }
            if(!locked && sokoban.active){
                int command=pn_sokoban_touch(&sokoban,touch.count,touch.x,touch.y,read==ESP_OK);
                if(command>0)sokoban_command(command);
                list_consumed=true;pn_reader_input_cancel(&input);tap=(pn_tap_t){0};
                if(!async_port.input_active){int key=-1;pn_key_event_t event=pn_key_feed(&keys,touch.count,touch.x,touch.y,read==ESP_OK,now_ms(),&key);if(event!=PN_KEY_NONE)handle_key(key,event);}
            }
            if(!list_consumed){
            int hit=active_hit(touch.x,touch.y),selection=-1;
            if(jump_ui.active && !locked){
                pn_jui_pointer_t phase=queued.pointer;
                if(!async_port.input_active){
                    // 同步退路也要等这次接触完全结束再允许新按下。/ In the synchronous fallback, wait for this contact to end before allowing another press.
                    if(read!=ESP_OK || touch.count>1){phase=PN_JUI_POINTER_CANCEL;tap.blocked=true;}
                    else if(!touch.count){phase=PN_JUI_POINTER_END;tap.blocked=false;}
                    else if(!tap.blocked)phase=jump_ui.pointer.down?PN_JUI_POINTER_MOVE:PN_JUI_POINTER_START;
                }
                if(phase!=PN_JUI_POINTER_NONE){
                    selection=pn_jump_ui_pointer(&jump_ui,phase,touch.x,touch.y,ending || (async_port.input_active && phase==PN_JUI_POINTER_END));
                    if(phase==PN_JUI_POINTER_START){hold_hit=hit;hold_start=touch_at;hold_last=0;hold_fired=false;}
                    if(phase==PN_JUI_POINTER_MOVE && hold_hit==hit && !jump_ui.pointer.cancelled &&
                       hit>=PN_JUI_STEP && hit<PN_JUI_STEP+4 && touch_at-hold_start>=600 && touch_at-hold_last>=180){
                        hold_last=touch_at;hold_fired=true;apply_selection(hit);
                        // 步进重绘继续占用原触点，直到实际松手。/ A step repaint keeps the original contact until release.
                        jump_ui.pointer=(pn_tap_t){.down=true,.held=hit};
                    }
                    if(phase==PN_JUI_POINTER_CANCEL || phase==PN_JUI_POINTER_END){touch_held=false;hold_hit=-1;}
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
                    if(phase==PN_JUI_POINTER_START && hit>=0 && !pn_tap_track(hit))feedback_begin(touch.x,touch.y);
                    if(phase==PN_JUI_POINTER_CANCEL || phase==PN_JUI_POINTER_END)feedback_restore();
#endif
#if PN_DEVICE_TEST_CONSOLE
                    if(phase!=PN_JUI_POINTER_MOVE)ESP_LOGI("pn-jump","consume=%d sample=%llu t=%llu select=%d draft=%u original=%u",
                        phase,(unsigned long long)touch_at,(unsigned long long)now_ms(),selection,jump_ui.draft,jump_ui.current);
#endif
                    if(selection>=0 && !pn_tap_track(selection) && !hold_fired){focus_nav.index=-1;apply_selection(selection);}
                }
                if(!async_port.input_active){int key=-1;pn_key_event_t event=pn_key_feed(&keys,touch.count,touch.x,touch.y,read==ESP_OK,now_ms(),&key);if(event!=PN_KEY_NONE)handle_key(key,event);}
            }else{
            // 步进键长按：按住满600 ms后每180 ms再走一档；松手时不再多走一档（docs/ARCHITECTURE.md“三键与步进输入”）。
            // Stepper hold: after 600 ms held, step again every 180 ms; releasing does not add another step (docs/ARCHITECTURE.md, key and stepper input).
            {bool repeatable=styles.active && ((hit>=PN_SUI_FIELD && hit<PN_SUI_FIELD+PN_SUI_FIELDS*2) || (hit>=PN_SUI_MARGIN_ADJ && hit<PN_SUI_MARGIN_ADJ+16) || (hit>=PN_SUI_GUIDE_ADJ && hit<PN_SUI_GUIDE_ADJ+12));
             uint64_t tick=touch_at;
             if(touch_held && repeatable && hit==hold_hit){if(tick-hold_start>=600 && tick-hold_last>=180 && !locked){hold_last=tick;hold_fired=true;apply_selection(hit);}}
             else{hold_hit=touch_held && repeatable?hit:-1;hold_start=tick;hold_last=0;if(touch_held)hold_fired=false;}}
            if(ending && !touch.count && tap.down && pn_tap_track(tap.held))
                (void)pn_tap_feed(&tap,1,hit,read==ESP_OK,&selection);
            bool was_down=tap.down;bool commit=pn_tap_feed(&tap,touch.count,hit,read==ESP_OK,&selection);(void)was_down;
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
            if(press_feedback.active && (tap.cancelled || tap.blocked || locked))feedback_restore();
            if(!was_down && tap.down && !tap.cancelled && !tap.blocked && !locked && !body)feedback_begin(touch.x,touch.y);
#endif
            if(commit && !locked){
                focus_nav.index=-1;
                if(hold_fired)hold_fired=false;else apply_selection(selection);
                pn_reader_input_cancel(&input);
            }
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
            if(!tap.down)feedback_restore();
#endif
            {if(!async_port.input_active){int key=-1;pn_key_event_t event=pn_key_feed(&keys,touch.count,touch.x,touch.y,read==ESP_OK,now_ms(),&key);if(event!=PN_KEY_NONE && !locked){pn_reader_input_cancel(&input);handle_key(key,event);}}}
            if(!tsumego.active && !klotski.active && !xiangqi.active && !nonogram.active && !minesweeper.active && !sokoban.active && !sudoku.active && !transfer.impl && !usb.open && !wallpaper_ui.impl && !font_manage.impl && !settings_ui.impl && !reading_menu && !shelf_mode && !status_page && bookmarks.mode==PN_BUI_CLOSED && dict_ui.mode==PN_DUI_CLOSED && !footnote_ui.active && !lp_menu.active && !styles.active && !jump_ui.active && !fonts.active && !toc.active && !toolbar_open && !async_port.input_active && !locked){
                bool fired=pn_reader_input_feed_timed_ex(&input,touch.count,touch.x,touch.y,read==ESP_OK,ending,now_ms(),&action);
                if(fired){
                    execute_reader_action(action,input.start_x,input.start_y,input.last_tap,now_ms(),&tap,&input);
                }else if(input.last_tap && epub.impl)(void)footnote_open_at(input.start_x,input.start_y);}}}}
        bool background=false;
        if(!locked && scoundrel.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_scoundrel_tick(&scoundrel,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Scoundrel background save failed: %d",(int)st);
            if(!scoundrel.presented && now_ms()-scoundrel_retry>=1000)(void)scoundrel_draw(false);
        }
        if(!locked && tsumego.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_tsumego_tick(&tsumego,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Tsumego background save failed: %d",(int)st);
            if(!tsumego.presented && now_ms()-tsumego_retry>=1000)(void)tsumego_draw(false);
        }
        if(!locked && klotski.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_klotski_tick(&klotski,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Klotski background save failed: %d",(int)st);
            if(!klotski.presented && now_ms()-klotski_retry>=1000)(void)klotski_draw(false);
        }
        if(!locked && xiangqi.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_xiangqi_tick(&xiangqi,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Xiangqi background save failed: %d",(int)st);
            if(!xiangqi.presented && now_ms()-xiangqi_retry>=1000)(void)xiangqi_draw(false);
        }
        if(!locked && nonogram.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_nonogram_tick(&nonogram,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Nonogram background save failed: %d",(int)st);
            if(!nonogram.presented && now_ms()-nonogram_retry>=1000)(void)nonogram_draw(false);
        }
        if(!locked && minesweeper.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_minesweeper_tick(&minesweeper,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Minesweeper background save failed: %d",(int)st);
            if(!minesweeper.presented && now_ms()-minesweeper_retry>=1000)(void)minesweeper_draw(false);
        }
        if(!locked && sokoban.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_sokoban_tick(&sokoban,now_ms());
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Sokoban background save failed: %d",(int)st);
            if(!sokoban.presented && now_ms()-sokoban_retry>=1000)(void)sokoban_draw(false);
        }
        if(!locked && sudoku.active && available==PN_EMPTY && !touch_held && !tap.down){
            pn_status_t st=pn_sudoku_tick(&sudoku,now_ms());background=pn_sudoku_pending(&sudoku);
            if(st!=PN_OK && st!=PN_EMPTY && st!=PN_BUSY)ESP_LOGW(TAG,"Sudoku background save failed: %d",(int)st);
            if(!sudoku.presented && now_ms()-sudoku_retry>=1000)(void)sudoku_draw();
        }
        if(available==PN_EMPTY && !locked && styles.active && !touch_held && !tap.down){pn_status_t sampled=pn_style_ui_tick(&styles,present,NULL);background=sampled==PN_BUSY;}
        if(available==PN_EMPTY && !locked && settings_ui.impl && !touch_held && !tap.down){
            pn_status_t sampled=pn_settings_ui_tick(&settings_ui,present,NULL);
            background|=sampled==PN_BUSY;
            if(sampled==PN_OK || sampled==PN_BUSY){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}
        }
        if(available==PN_EMPTY && !locked && wallpaper_ui.impl && !touch_held && !tap.down){
            pn_status_t sampled=pn_wallpaper_ui_tick(&wallpaper_ui,present,NULL);background=sampled==PN_BUSY;
            if(sampled==PN_OK || sampled==PN_BUSY){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
        if(available==PN_EMPTY && !locked && !transfer.impl && !usb.open && font_manage.impl && !touch_held && !tap.down && now_ms()>=last_input && now_ms()-last_input>=800){
            pn_status_t sampled=pn_font_manage_samples_idle(&font_manage,now_ms(),present,NULL);background=sampled==PN_BUSY;
            if(sampled==PN_OK || sampled==PN_BUSY){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
        if(battery_pending && available==PN_EMPTY && !touch_held && !tap.down && now>=battery_retry){
            pn_status_t patched=battery_status_present(body);battery_retry=now_ms()+1000;
            if(patched==PN_OK || patched==PN_EMPTY)battery_pending=false;
            if(patched==PN_OK){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}
        }
        if(available==PN_EMPTY && !touch_held && !tap.down && !locked && !opening && reading_stats.media && now>=last_input && now-last_input>=1500u && pn_cancel_checkpoint()==PN_OK)(void)pn_reading_stats_save(&reading_stats,now,false);
        {pn_status_t expired=expire_hot_idle(now_ms(),available==PN_EMPTY && !tap.down);if(expired!=PN_EMPTY && expired!=PN_CANCELLED)background=true;}
        if(available==PN_EMPTY && shelf_mode && shelf_covers && shelf_page && !actions_mode && !transfer.impl && !usb.open && !wallpaper_ui.impl && !font_manage.impl && !settings_ui.impl && !locked && !status_page && !reading_menu && !touch_held && !tap.down && now_ms()>=last_input && now_ms()-last_input>=80){
            // 后台确有工作时回到最高频，封面/索引不在降频下变慢。/ Real background work returns to maximum so covers and indexing are not slowed by DFS.
            bool worked=tick_shelf_background(now_ms());background=worked || pn_cover_work_pending(&cover_work) || pn_shelf_covers_pending(shelf_covers,shelf_page) || (home_mode && now_ms()-last_input>=1500 && (pn_hot_session_source_pending(&hot_session) || pn_hot_session_layout_pending(&hot_session) || pn_hot_session_paint_pending(&hot_session)));if(worked){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
#if defined(CONFIG_PN_UI_FOLLOW) && CONFIG_PN_UI_FOLLOW
        if(!locked && !transfer.impl && !usb.open && font_manage.impl){pn_status_t motion=pn_font_manage_tick(&font_manage,now_ms());pn_list_motion_stats_t moving=pn_font_manage_motion_stats(&font_manage);background|=moving.pending!=0 || moving.coasting;
            if(motion==PN_OK){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
        else if(!locked && !transfer.impl && !usb.open && toc.active){pn_status_t motion=pn_toc_ui_tick(&toc,now_ms());pn_list_motion_stats_t moving=pn_toc_ui_motion_stats(&toc);background=moving.pending!=0 || moving.coasting;
            if(motion==PN_OK){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
#endif
#if defined(CONFIG_PN_UI_FEEDBACK) && CONFIG_PN_UI_FEEDBACK
        if(available==PN_EMPTY){pn_status_t settled=feedback_idle_tick(now_ms(),body || locked || touch_held || tap.down || pn_font_manage_motion_stats(&font_manage).active || pn_toc_ui_motion_stats(&toc).active || transfer.impl || online_assets.impl || usb.open || time_sync.impl || ota_busy() || wifi_probe.impl);if(settled!=PN_EMPTY){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
#endif
        if(!background && available==PN_EMPTY && shelf_mode && !focus_page() && !transfer.impl && !online_assets.impl && !usb.open && !locked && !opening && !touch_held && !tap.down && now>=last_input && now-last_input>=1500u)background=resource_previews_idle(now);
        if(!body)reader_turn_pending=false;
        if(body && available==PN_EMPTY && !touch_held){background=tick_reader_background(now_ms());
            if(background){power_idle=0;pn_device_power_busy(PN_POWER_PRODUCT,true);}}
        if(available!=PN_OK){if(power_idle<POWER_IDLE_ROUNDS)power_idle++;if(power_idle>=POWER_IDLE_ROUNDS)pn_device_power_busy(PN_POWER_PRODUCT,false);
            // 活动/会话/降级输入时10ms；长空闲时等输入通知，最多100ms处理定时职责。/ 10 ms while active, in sessions or with degraded input; when long idle wait for input notification, at most 100 ms for timed duties.
            bool slow=async_port.input_active && power_idle>=POWER_IDLE_ROUNDS && !transfer.impl && !online_assets.impl && !usb.open && !time_sync.impl && !ota_busy() && !wifi_probe.impl;
#if PN_DEVICE_TEST_CONSOLE && defined(ESP_PLATFORM)
            // 仅在显示回执后的空闲轮采样，合并高频拒绝。/ Coalesce denials and sample only on idle ticks after display receipts.
            static uint64_t sampled_us;
            if(slow && !background && available==PN_EMPTY && !opening && !reader_turn_pending && !touch_held &&
               !tap.down && !pool.protect_depth && !pool.speculative && !pool.reclaiming && pool.denied_us>sampled_us){
                uint64_t at=pn_profile_time();
                if(at>=sampled_us && at-sampled_us>=10000000u){
                    sampled_us=at;pn_cache_snapshot(&pool);
                    pn_denials_t d=pool.denials;
                    ESP_LOGI(TAG,"Memory deferred delay_us=%llu request=%zu tag=%s bytes=%zu free=%zu psram_max=%zu dma_max=%zu probe=%zu injected=%zu invalid=%zu class=%zu shared=%zu pool=%zu backing=%zu",
                        (unsigned long long)(at-pool.denied_us),pool.denied_at,pn_memory_tag_name(pool.denied_tag),pool.denied_bytes,pool.denied_free,
                        heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA),
                        d.denied_probe,d.denied_injected,d.denied_invalid,d.denied_class_cap,d.denied_shared,d.denied_pool,d.denied_backing);
                }
            }
#endif
            if(background && background_rounds<50u){background_rounds++;vTaskDelay(pdMS_TO_TICKS(1));}
            else{background_rounds=0;if(async_port.product_task)pn_device_async_wait(&async_port,slow?100u:10u);else vTaskDelay(pdMS_TO_TICKS(10));}}
        idle_power_trace(now_ms(),power_idle,body);
    }
}
void app_main(void){
    // CFF(OTF)字形解释器单帧约16KiB，先备好深栈worker再启动任何读字体的任务。/ The CFF (OTF) glyph interpreter needs about 16 KiB in one frame; prepare the deep-stack worker before any font-reading task starts.
#if defined(ESP_PLATFORM)
    (void)pn_device_font_stack_start();
#endif
    // 字体/解析独占一个较大栈的worker，不在小型启动栈上运行。/ Run font/parsing on one larger-stack worker, not the small boot stack.
    if(xTaskCreatePinnedToCore(device_task,"pn_device",PN_HW_PRODUCT_STACK_BYTES,NULL,3,NULL,1)!=pdPASS)ESP_LOGE(TAG,"Device worker creation failed");
}
