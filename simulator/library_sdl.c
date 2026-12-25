/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：共享书目与阅读控制器的PC窗口，保存成功才返回书架。
 * English: PC window sharing catalog and reader controllers, returning only after saving.
 * 冻结：TXT/EPUB按内容验证后阅读；窗口呈现成功才确认；ARGB不计入设备预算。
 * Frozen: validate TXT/EPUB content before reading; confirm after window presentation; ARGB is outside the device budget.
 */
#define _XOPEN_SOURCE 700 // realpath
#include "pn_brand.h"
#include "pn_orientation.h"
#include "pn_landscape_prefs.h"
#include "pn_profile.h"
#include "pn_brand_image.h"
#include "pn_builtin_art.h"
#include "pn_reader_app.h"
#include "pn_epub_app.h"
#include "pn_epub.h"
#include "pn_hot_session.h"
#include "pn_scene.h"
#include "pn_opening_view.h"
#include "pn_reader_input.h"
#include "pn_auto_turn.h"
#include "pn_shelf_view.h"
#include "pn_stats_view.h"
#include "pn_excerpts_ui.h"
#include "pn_sudoku.h"
#include "pn_sokoban.h"
#include "pn_minesweeper.h"
#include "pn_nonogram.h"
#include "pn_xiangqi.h"
#include "pn_klotski.h"
#include "pn_tsumego.h"
#include "pn_scoundrel.h"
#include "pn_reader_chrome.h"
#include "pn_reader_toolbar.h"
#include "pn_dict_ui.h"
#include "pn_footnote_ui.h"
#include "pn_wallpaper_ui.h"
#include "pn_bookmark_lock.h"
#include "pn_appearance_nav.h"
#include "pn_font_manage.h"
#include "pn_settings_ui.h"
#include "pn_typeset_panel.h"
#include "pn_turn_transition.h"
#include "pn_ripple.h"
#include "pn_tap.h"
#include "pn_key.h"
#include "pn_focus.h"
#include "async_sdl.h"
#include <SDL.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "pn_search_ui.h"
#include "pn_jump_ui.h"
#include "pn_transfer_hub.h"
#include "pn_book_actions.h"
#include "pn_file_manager.h"
#include "pn_catalog_index.h"
#include <sys/statvfs.h>
#include "bookmark_sdl.h"
#include "input_script.h"
#include "style_sdl.h"
#include "font_sdl.h"
#include "toc_sdl.h"
#include "ble_sim.h"
typedef struct {
    pn_catalog_index_t catalog_index;bool recent_loaded;
    pn_sdl_async_t async; ///< SDL主线程端口 / SDL main-thread port
    const char *cover_argument,*wallpaper_store_argument; ///< 启动参数 / Startup arguments
    pn_pool_t *pool;
    pn_frame_bank_t draw_bank; ///< 同步绘制租约 / Synchronous draw leases
    const char *directory,*font_path,*fallback_path,*state_dir;
    char font_dir_real[1024],wallpaper_dir_real[1024]; ///< 目录的绝对路径：字体引用和壁纸源路径要求绝对路径 / Absolute directories: font references and wallpaper sources require absolute paths
    char font_real[1024]; ///< font_path的绝对路径，书名回退字体要求绝对路径 / Absolute form of font_path; the title fallback font requires absolute paths
    pn_media_t media;
    pn_media_t state_media;
    pn_recent_snapshot_t *recent;
    bool recent_mode;
    size_t recent_start;
    pn_shelf_prefs_t shelf_prefs; ///< 已保存书架外观 / Saved shelf appearance
    uint32_t spine_seed; ///< 本次书库分页的选书种子 / Face-out choices for this page visit
    pn_shelf_sort_t shelf_sort; ///< 已保存书库排序方式 / Saved library sort order
    pn_home_prefs_t home_prefs; ///< 主页左上角文案与顶部背景偏好 / Home top-left motto and top banner preferences
    pn_scan_dirs_t scan_dirs; ///< 用户外部扫描目录配置 / User external scan directories configuration
    char scan_mount[PN_SCAN_PATH_MAX]; ///< 模拟器存储根路径 / Simulator storage mount root
    pn_catalog_folder_t shelf_folders[PN_CATALOG_FOLDER_MAX]; ///< 书库目录筛选列表 / Filterable book folders
    size_t shelf_folder_count;
    bool folder_picker;
    size_t folder_focus;
    size_t folder_page;
    bool view_menu;
    int view_menu_focus;
    size_t shelf_folder_index;
    uint8_t *home_banner_pixels; ///< 主页顶部自定义背景缓冲（684×146 / 1216×72）/ Home custom top banner buffer (684x146 / 1216x72)
    pn_frame_t home_banner_frame;
    char home_banner_loaded[PN_HOME_BANNER_MAX];
    pn_scoundrel_t scoundrel; ///< 同源地牢纸牌 / Shared Scoundrel
    pn_tsumego_t tsumego; ///< 同源围棋死活题 / Shared Go Tsumego
    pn_klotski_t klotski; ///< 同源三国华容道 / Shared Three Kingdoms Klotski
    pn_xiangqi_t xiangqi; ///< 同源中国象棋残局 / Shared Xiangqi endgame
    pn_nonogram_t nonogram; ///< 同源数织会话 / Shared Nonogram session
    pn_minesweeper_t minesweeper; ///< 按需扫雷会话 / On-demand Minesweeper session
    pn_sokoban_t sokoban; ///< 同源推箱子 / Shared Sokoban
    pn_sudoku_t sudoku; ///< 同源数独状态 / Shared Sudoku state
    bool landscape;
    int old_width,old_height;
    uint8_t entertainment; ///< 0书籍、1娱乐；棋局由独立控制器拥有 / 0 books, 1 entertainment; a separate controller owns the game
    bool game_exit_clean_pending; ///< 一次游戏退出清屏意图，成功目标回执后消费；PC不仿真面板相位 / One game-exit clear intent, consumed by a successful destination receipt; PC does not simulate panel phases
    bool list_mode; ///< 列表模式（每页5本）/ List mode (five per page)
    bool home; ///< 阅读首页与书库共用快照，不改阅读来源 / Home and library share snapshots, preserving reading origin
    bool shelf_focus_visible; ///< 仅主动键盘导航显示轻量焦点 / Show subtle focus only during deliberate keyboard navigation
    bool shelf_draw_valid;uint32_t shelf_draw_revision;pn_w_status_snapshot_t shelf_draw_status; ///< 已确认底图/代次/状态带 / Confirmed base, revision and status band
    pn_catalog_page_t *page;
    pn_font_t font;
    pn_w_font_scope_t ui_scope; ///< owner寿命的常驻补字缓存 / Resident fallback cache with owner lifetime
    pn_frame_t frame;
    pn_reader_app_t reader;
    pn_epub_app_t epub;
    bool index_wait,index_gate,index_finishing;uint64_t index_progress_at;pn_book_index_state_t opening_index; ///< 开书等待/后台共用编译游标 / Shared compile progress for waiting/background opening
    bool reader_turn_pending; ///< NEXT准备跨事件轮继续 / Continue NEXT preparation across event ticks
    pn_scene_t scene; ///< 最外层调度快照 / Outer loop snapshot
    unsigned scene_errors; ///< 拒绝发布的次数 / Rejected observations
    pn_hot_session_t hot; ///< 单个已保存会话，写入前释放 / One saved session, released before writes
    pn_opening_view_t opening_view; ///< 开书重试共用固定展示，不参与原书校验 / Fixed presentation across opening retries, never source validation
    pn_epub_open_job_t foreground_open;pn_catalog_item_t *opening_book; ///< 私有开书任务及唯一请求快照，不提前覆盖last_read / Private opening job and sole request snapshot, never overwriting last_read early
    bool opening_feedback_shown; ///< 本请求最多一次普通加载页，快速恢复可省略 / At most one regular loader for this request; fast recovery may omit it
    uint64_t open_measure_us,turn_measure_us; ///< 完整操作含让出等待，仅主机观察 / Whole operation including yield gaps, host observation only
    pn_toc_ui_t toc;
    bool toc_pointer,pointer_down;
    pn_feedback_t feedback; ///< 独立原图/按下局部像素 / Independent original/pressed local pixels
    pn_tap_t feedback_tap; ///< 管理按压取消与释放，不代替阅读手势 / Management press cancellation/release, independent of reader gestures
    bool feedback_enabled,feedback_known,feedback_release; ///< 可见开发开关、底图已知、抬手恢复待处理 / Visible dev switch, known base, pending release restoration
    pn_feedback_idle_t feedback_idle; ///< 产品owner空闲定稿状态 / Product-owner idle-settle state
    bool follow_enabled,follow_trace,follow_fail; ///< 连续列表软件演练及一次故障注入 / Continuous-list software exercise and one-shot failure injection
    pn_feedback_box_t content_area; ///< 最近普通显示的实际变化范围 / Actual change bounds of the last normal presentation
    pn_bookmark_ui_t bookmarks;
    pn_dict_ui_t dict_ui; ///< 离线词典界面 / Offline dictionary UI
    bool dict_pointer; ///< 词典弹窗自身按下的指针所有权，屏蔽长按触发后的首次抬手 / Pointer ownership pressed inside dictionary popup, ignoring release from the opening long-press
    pn_footnote_ui_t footnote_ui; ///< EPUB 脚注弹窗 / EPUB footnote popup UI
    pn_lp_menu_t lp_menu; ///< 正文长按双选浮条（摘录 | 查词）/ Body long-press dual action pill (Excerpt | Dict)
    bool lp_menu_pointer; ///< 双选浮条自身按下的指针所有权，屏蔽触发长按后的松手 / Pointer ownership inside pill, ignoring release from opening long-press
    pn_style_ui_t styles;
    pn_font_ui_t fonts;bool font_pointer;
    uint64_t ui_retry;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    uint32_t *argb;
    int selected;
    pn_cache_owner_t cover_cache; ///< 封面预算owner / Cover-budget owner
    bool covers_inactive; ///< 借用完毕才允许回收 / Reclaim only after all cover borrowing ends
    pn_shelf_covers_t *covers; ///< 当前页封面槽 / Current-page cover slots
    pn_cover_work_t cover_work; ///< 自有分步提取/缓存上下文，不借用封面槽 / Owned staged extraction/cache contexts without borrowed cover slots
    char cover_dir[512]; ///< 显式--cover-cache目录，空则只解码不缓存 / Explicit --cover-cache directory; empty decodes without caching
    uint8_t salt[16]; ///< EPUB XML哈希盐 / EPUB XML hash salt
    uint64_t covers_shown_at; ///< 最近一次封面补绘 / Last incremental cover presentation
    bool covers_dirty; ///< 本页有新封面待重绘 / New covers await a redraw for this page
    bool covers_cache_done; ///< 当前绑定的逐槽磁盘探测完成 / Per-slot disk probes finished for this binding
    pn_wallpaper_ui_t wallpaper; ///< 壁纸设置页 / Wallpaper settings page
    pn_bookmark_lock_t bookmark_lock; ///< 最后确认的本地阅读快照 / Last confirmed local reading snapshot
    pn_reading_stats_t reading_stats; ///< 与设备同源的阅读统计 / Reading statistics shared with the device
    uint64_t home_stats_retry; ///< 首页空闲读档重试 / Home idle load retry
    uint64_t stats_retry; ///< 读档失败限频 / Throttled load retries
    bool stats_display_failed; ///< 失败推屏后成功恢复才计时 / Resume timing only after successful display recovery
    pn_catalog_item_t bookmark_lock_item; ///< 快照所对应的书，不能跟随未确认选择 / Snapshot source, never an unconfirmed selection
    pn_wallpaper_mask_t lock_mask; ///< 锁屏时临时遮罩 / Temporary mask used only while locked
    uint64_t last_rotated_wallpaper,last_rotated_mask; ///< 两类锁屏上次成功呈现的原图标识 / Last successfully presented source for each lock image category
    const char *wallpaper_dir; ///< 原图目录，NULL禁用 / Source directory, NULL disables the page
    pn_media_t wallpaper_media; ///< 模拟内部壁纸分区 / Simulated internal wallpaper partition
    pn_wallpaper_store_t wallpaper_store; ///< 显式记录目录的两槽 / Two slots in the explicit record directory
    bool wallpaper_store_ok; ///< 已给出记录目录 / Record directory supplied
    pn_font_manage_t font_manage; ///< 字体管理页 / Font management page
    const char *font_dir; ///< --font-dir，NULL禁用 / --font-dir, NULL disables the page
    pn_settings_ui_t settings; ///< 设置页 / Settings page
    uint8_t input_flags; ///< 已保存翻页标志 / Saved page-turn flags
    bool vertical_turn; ///< 上下翻页模式 / Vertical page-turn mode
    uint16_t auto_lock_minutes; ///< 已保存自动锁屏时间（分钟），0表示从不 / Saved auto-lock timeout in minutes; 0 disables auto-lock
    pn_status_bar_prefs_t status_bar; ///< 自定义状态栏偏好 / Custom status bar preferences
    pn_gesture_prefs_t gestures; ///< 屏幕手势、触控区、三键与自动翻页偏好 / Screen gestures, tap zones, 3-key and auto-turn prefs
    pn_auto_turn_t auto_turn; ///< 自动翻页状态机 / Auto page-turn timer state machine
    bool index; ///< 字母跳转页 / Letter-index page
    bool toolbar; ///< 阅读工具栏正显示 / The reading toolbar is showing
    int shown_root,painting_root; ///< 已呈现与正在绘制的一级标签加一 / Previous and pending root tab plus one
    uint8_t *page_px; ///< 最近一次呈现帧的副本，关闭工具栏时恢复 / Copy of the latest presented frame, restored when the toolbar closes
    char jump; ///< 下次首页查询的字母 / Letter for the next first-page query
    bool fav_mode; ///< 书架“收藏”分类 / Shelf Favorites category
    size_t fav_start; ///< 收藏页起点 / Favorites page start
    pn_favorites_t *favorites; ///< 收藏夹（按需分配）/ Favorites (allocated on demand)
    bool favorites_valid; ///< 当前收藏快照可复用 / Reusable favorite snapshot
    pn_read_marks_t *read_marks; ///< 手动已读/未读标记快照 / Manual read/unread marks snapshot
    bool read_marks_valid; ///< 当前已读标记快照可复用 / Reusable read-marks snapshot
    pn_focus_t management_focus; ///< 管理页确认目标 / Management confirmation target
    bool actions_mode; ///< 书籍操作面板 / Book actions sheet
    pn_book_actions_t actions; ///< 面板状态 / Sheet state
    bool hub; ///< 传书一级页正显示 / The Transfer root tab is showing
    bool files_open; ///< 存储卡文件管理页正显示 / TF card file manager is showing
    pn_file_manager_t *file_manager; ///< 按需分配的文件管理状态 / On-demand file manager state
    char storage[64]; ///< 书库所在磁盘容量说明 / Capacity note of the library disk
    uint8_t settings_style_tab; ///< 字体管理前的排版页签 / Typesetting tab before font management
    bool settings_style_home; ///< 排版来自首页快捷入口 / Typesetting came from Home
    int settings_parent; ///< 返回设置首页或全局排版的命令，0 表示书架 / Settings root or global typesetting return command, zero for shelf
    pn_jump_ui_t jumpui; ///< 进度跳转面板 / Progress jump panel
    pn_search_ui_t search; ///< 搜索页输入状态 / Search page input state
    bool search_open; ///< 搜索页正显示 / The search page is showing
    bool stats_open; ///< 详细阅读数据页正显示 / The detailed reading statistics page is showing
    pn_excerpts_ui_t excerpts_ui; ///< 全局「我的摘录」查询页 / Global cross-book excerpts UI
    uint64_t pending_highlight_jump_id; ///< 跨书摘录跳转挂起 ID / Deferred highlight ID for cross-book excerpt jump
    char query[PN_CATALOG_QUERY_MAX+1]; ///< 当前生效的搜索词，空表示不过滤 / Active search query, empty means unfiltered
    bool open_failed; ///< 打开失败时在书架显示提示 / Show a shelf notice after an open failure
    pn_catalog_item_t last_read;bool last_read_known; ///< 最近成功打开书的快照 / Snapshot of the latest successfully opened book
    pn_double_tap_t wake_taps; ///< 锁屏专用手势状态 / Gesture history scoped to this lock screen
    bool locked; ///< PC锁屏预览，不模拟PMU睡眠 / PC lock preview without pretending to simulate PMU sleep
    pn_sim_ble_t ble; ///< 虚拟蓝牙翻页器传输与同源状态机 / Virtual BLE page-turner transport and shared core
} library_t;
/* 书架选项：模拟器没有电量计，故不显示电量。/ Shelf options: the simulator has no fuel gauge so no battery is shown. */
/* 模拟器没有电量计：电量取环境变量PN_SIM_BATTERY（0–100，默认85，仅为演示值，不是实测）。
 * The simulator has no fuel gauge: the battery comes from PN_SIM_BATTERY (0–100, default 85), a demo value, not a measurement. */
static int sim_battery(void){const char *v=getenv("PN_SIM_BATTERY");if(!v || !*v)return 85;int n=atoi(v);return n<0?-1:n>100?100:n;}
static bool stats_clock(uint64_t *utc);
static pn_shelf_options_t shelf_options(const library_t *s){
    const char *charging=getenv("PN_SIM_CHARGING");pn_w_set_charging(charging && !strcmp(charging,"1"));
    pn_w_set_battery(sim_battery());bool query=!s->recent_mode && !s->fav_mode && *s->query;
    const char *folder_lbl=(!s->home && !s->recent_mode && !s->fav_mode && !query && s->shelf_folder_count>0)?(s->shelf_folder_index==0?"全部":s->shelf_folders[s->shelf_folder_index-1u].label):NULL;
    pn_shelf_options_t o={.home=s->home,.shortcuts=s->home_prefs.shortcuts,.home_header=s->home_prefs.header,.home_banner=(s->home && s->home_banner_pixels)?&s->home_banner_frame:NULL,.home_banner_depth=s->home_prefs.banner_depth,.home_banner_hide_text=s->home_prefs.banner_hide_text,.entertainment_tab=!pn_ui_landscape(),.entertainment=s->home?0:s->entertainment,.battery_percent=-1,.tools_hidden=s->shelf_prefs.tools_hidden,.view_menu=s->view_menu,.view_menu_focus=s->view_menu_focus,.columns=s->shelf_prefs.columns,.style=s->shelf_prefs.style,.landscape_appearance=s->shelf_prefs.landscape_appearance[(s->home && s->home_prefs.recent_style==PN_HOME_RECENT_SPINES)?PN_SHELF_SPINES:s->shelf_prefs.style],.sort=(uint8_t)s->shelf_sort,.folder_label=folder_lbl,.folder_choices=s->folder_picker?s->shelf_folders:NULL,.folder_count=s->shelf_folder_count,.folder_selected=s->shelf_folder_index,.folder_focus=s->folder_focus,.folder_page=s->folder_page,.actions=s->actions_mode?&s->actions:NULL,.search=true,.layout_toggle=true,.favorites_tab=true,.favorites=s->fav_mode,.recent=s->recent_mode,.list_mode=s->list_mode || query,.query=query};
    if(o.home){uint64_t utc=0;bool dated=stats_clock(&utc);o.reading=pn_reading_stats_summary(&s->reading_stats,dated,utc);
        o.home_recent_style=s->home_prefs.recent_style;o.home_rhythm=s->home_prefs.rhythm;
        char bt_msg[48]="";pn_bt_toolbar_label(&s->ble.sm,bt_msg,sizeof bt_msg);
        o.ble_enabled=bt_msg[0]!=0;o.ble_connected=strncmp(bt_msg,"已连接",9)==0;
        o.reading.known=o.reading.known && s->covers && s->covers->has_last && s->covers->last.identified && !memcmp(s->covers->last.expected.sha256,s->reading_stats.book.id.sha256,32);
        unsigned year,month,day,weekday;if(dated && pn_bookmark_lock_date((uint32_t)(utc/1000u),&year,&month,&day,&weekday)){
            o.reading.dated=true;o.reading.weekday=weekday;snprintf(o.home_date,sizeof o.home_date,"%u月%u日 · 周%s",month,day,((const char *const[]){"一","二","三","四","五","六","日"})[weekday]);
            if(o.home_rhythm==PN_HOME_RHYTHM_MONTH)o.reading_month=pn_reading_stats_month(&s->reading_stats,utc,month,day,pn_bookmark_lock_month_days(year,month));
        }
    }
    return o;
}
static size_t shelf_per_page(const library_t *s){pn_shelf_options_t o=shelf_options(s);return pn_shelf_capacity(&o);}
static bool reading(library_t *s){return s->reader.impl || s->epub.impl;}
static bool stats_clock(uint64_t *utc){struct timespec t;if(clock_gettime(CLOCK_REALTIME,&t) || t.tv_sec<0)return false;*utc=(uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u;return *utc<=UINT64_C(4294967295999);}
static void stats_pause(library_t *s){uint64_t utc=0;bool dated=stats_clock(&utc);pn_reading_stats_gate(&s->reading_stats,SDL_GetTicks64(),false,dated,utc);}
static void stats_poll(library_t *s,bool body){
    body=body && !s->stats_display_failed;
    if(!s->reading_stats.media && s->state_media.available)(void)pn_reading_stats_init(&s->reading_stats,&s->state_media,s->state_dir);
    bool matched=false;uint64_t now=SDL_GetTicks64(),utc=0;
    if(body && s->reading_stats.media){pn_book_id_t id;unsigned basis=0;size_t section=0,count=0;
        if((s->epub.impl?pn_epub_app_identity(&s->epub,&id):pn_reader_app_identity(&s->reader,&id))==PN_OK){
            matched=s->reading_stats.loaded && s->reading_stats.has_book && !memcmp(id.sha256,s->reading_stats.book.id.sha256,32);
            pn_status_t visible=matched?PN_OK:s->epub.impl?pn_epub_app_percent(&s->epub,&basis,&section,&count):pn_reader_app_percent(&s->reader,&basis);
            if(!matched && visible==PN_OK && now>=s->stats_retry){stats_pause(s);pn_status_t status=pn_reading_stats_select(&s->reading_stats,&id);matched=status==PN_OK;if(!matched){s->stats_retry=SDL_GetTicks64()+3000u;fprintf(stderr,"reading_stats load status=%d\n",(int)status);}}
        }}
    bool dated=stats_clock(&utc);pn_reading_stats_gate(&s->reading_stats,SDL_GetTicks64(),body && matched,dated,utc);
}
static void stats_flush(library_t *s){stats_pause(s);if(s->reading_stats.media){pn_status_t status=pn_reading_stats_save(&s->reading_stats,SDL_GetTicks64(),true);if(status!=PN_OK)fprintf(stderr,"reading_stats save status=%d\n",(int)status);}}
static void stats_snapshot(library_t *s,pn_bookmark_lock_t *snapshot){
    if(!s->reading_stats.media && s->state_media.available)(void)pn_reading_stats_init(&s->reading_stats,&s->state_media,s->state_dir);
    if(s->reading_stats.media && pn_reading_stats_load(&s->reading_stats)==PN_OK){uint64_t utc=0;bool dated=stats_clock(&utc);snapshot->reading=pn_reading_stats_summary(&s->reading_stats,dated,utc);
        snapshot->reading.known=s->bookmark_lock_item.identified && s->reading_stats.has_book && !memcmp(s->bookmark_lock_item.expected.sha256,s->reading_stats.book.id.sha256,32);}
}
static pn_status_t toolbar_show_ex(library_t *,const char *,bool);
static pn_status_t active_step(library_t *s,pn_reader_action_t action,uint64_t now,pn_reader_present_fn present,void *ctx){
    if(action==PN_APP_NEXT && !s->reader_turn_pending)s->turn_measure_us=pn_profile_time();
    stats_pause(s);
    pn_reader_app_refresh_period(&s->reader,pn_settings_refresh_pages(s->input_flags));
    pn_epub_app_refresh_period(&s->epub,pn_settings_refresh_pages(s->input_flags));
    pn_frame_t before;pn_turn_t effect={.pool=s->pool,.style=(pn_turn_style_t)((s->input_flags&PN_INPUT_TURN_MASK)>>6),.reverse=action==PN_APP_PREVIOUS,.present=present,.ctx=ctx};
    if(pn_settings_scan_enabled()==1)effect.style=PN_TURN_RIPPLE;
    // 漫画保留原始 GL16/GC16 请求，禁用正文极速 DU 和水波纹。/ Preserve GL16/GC16 in comics without prose DU or ripple effects.
    if(effect.style!=PN_TURN_NONE){
        pn_style_t current_style;
        if(pn_epub_app_style_get(&s->epub,&current_style)==PN_OK && (current_style.comic&PN_COMIC_ON))effect.style=PN_TURN_NONE;
    }
    if((action==PN_APP_NEXT || action==PN_APP_PREVIOUS) && s->page_px && pn_frame_bind(&before,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))effect.before=&before;else effect.style=PN_TURN_NONE;
    // 与设备保持相同步数/软时间预算，不把主机耗时当硬件指标。/ Match the device step/soft-time budget without treating host timings as hardware measurements.
    pn_status_t status;uint64_t batch_started=SDL_GetTicks64();unsigned batch_steps=0;
    do{status=s->epub.impl?pn_epub_app_step_yield(&s->epub,action,now,pn_turn_present,&effect):pn_reader_app_step(&s->reader,action,now,pn_turn_present,&effect);}
    while(s->epub.impl && action==PN_APP_NEXT && status==PN_BUSY && ++batch_steps<32u && SDL_GetTicks64()-batch_started<8u);
    if(action==PN_APP_NEXT && status!=PN_BUSY && s->turn_measure_us){uint64_t end=pn_profile_time();pn_profile_observe(s->pool,"sim.next.request",status,end-s->turn_measure_us,NULL);s->turn_measure_us=0;}
    s->reader_turn_pending=s->epub.impl && action==PN_APP_NEXT && status==PN_BUSY;
    s->async.defer_ack=s->reader_turn_pending;
    const char *notice=pn_epub_app_turn_notice(&s->epub,action,status);
    if(notice && !s->toolbar){
        pn_auto_turn_stop(&s->auto_turn);
        (void)toolbar_show_ex(s,notice,false);
    }
    if((action==PN_APP_NEXT || action==PN_APP_PREVIOUS) && (s->epub.impl?pn_epub_app_last_confirmed(&s->epub):pn_reader_app_last_confirmed(&s->reader))){stats_poll(s,true);stats_pause(s);uint64_t utc=0;bool dated=stats_clock(&utc);pn_book_id_t id;
        if((s->epub.impl?pn_epub_app_identity(&s->epub,&id):pn_reader_app_identity(&s->reader,&id))==PN_OK && s->reading_stats.has_book && !memcmp(id.sha256,s->reading_stats.book.id.sha256,32))pn_reading_stats_turn(&s->reading_stats,dated,utc);}
    return status;
}
static pn_status_t opening_abort(library_t *s){
    if(s->opening_book || s->index_gate || s->foreground_open.impl)s->covers_inactive=false;
    pn_opening_view_close(&s->opening_view);
    if(s->opening_book || s->index_gate)s->pending_highlight_jump_id=0;
    if(s->index_gate){s->index_gate=false;if(s->epub.impl)(void)pn_epub_app_discard_unshown(&s->epub);if(s->reader.impl)(void)pn_reader_app_discard_unshown(&s->reader);}
    pn_status_t status=pn_epub_app_open_job_close(&s->foreground_open);if(s->opening_book){pn_free(s->opening_book);s->opening_book=NULL;s->async.defer_ack=false;pn_async_block_controls(&s->async.input,false);pn_sdl_async_title(&s->async,PN_BRAND_NAME);}return status;}
/// 在关闭或挂起前捕获已确认进度，不解析书籍。/ Capture confirmed progress before closing or suspending, without parsing books.
static void bookmark_lock_capture(library_t *s){
    pn_bookmark_lock_t next={.battery=-1};unsigned basis=0;size_t section=0,count=0;
    pn_status_t status=s->epub.impl?pn_epub_app_recent_percent(&s->epub,&basis,&section,&count):pn_reader_app_recent_percent(&s->reader,&basis);
    if(status!=PN_OK || !s->last_read_known)return;
    if(s->epub.impl && pn_epub_app_book_display(&s->epub,&next.book)!=PN_OK)return;
    if(!*next.book.title){const char *name=s->last_read.name;if(strlen(name)<sizeof next.book.title){strcpy(next.book.title,name);char *dot=strrchr(next.book.title,'.');if(dot)*dot=0;}else strcpy(next.book.title,"当前书籍");}
    next.basis=basis;next.section=section;next.count=count;next.progress_known=true;s->bookmark_lock=next;s->bookmark_lock_item=s->last_read;
    s->bookmark_lock_item.identified=(s->epub.impl?pn_epub_app_identity(&s->epub,&s->bookmark_lock_item.expected):pn_reader_app_identity(&s->reader,&s->bookmark_lock_item.expected))==PN_OK;
}
static pn_status_t active_close(library_t *s,uint64_t now){stats_flush(s);bookmark_lock_capture(s);s->recent_loaded=false;pn_status_t status=opening_abort(s);if(status==PN_OK)status=pn_hot_session_drop_for_switch(&s->hot);if(status!=PN_OK)return status;return s->epub.impl?pn_epub_app_close(&s->epub,now):pn_reader_app_close(&s->reader,now);}
/// 与设备同源的缓存写租约，不因索引构建关闭只读字体/热会话。/ Match device cache-write leases without closing read-only fonts/warm sessions for indexing.
static pn_status_t catalog_build_idle(library_t *s){return pn_catalog_index_build(&s->catalog_index);}
static bool timing_on(void){static int on=-1;if(on<0){const char *v=getenv("PN_SIM_TIMING");on=v && *v=='1';}return on;}
static uint64_t profile_clock(void *ctx){(void)ctx;uint64_t c=SDL_GetPerformanceCounter(),f=SDL_GetPerformanceFrequency();return (c/f)*1000000u+(c%f)*1000000u/f;}
/// 索引诊断只聚合，避免每个32事件小步打印多行；嵌套阶段不可相加。/ Aggregate index diagnostics instead of printing each 32-event step; nested stages are not additive.
static struct {const char *phase;uint64_t calls,total,maximum;} index_profile[12];
static void profile_index_flush(void){
    for(unsigned i=0;i<12;i++)if(index_profile[i].calls){
        fprintf(stderr,"index_phase phase=%s calls=%llu total_us=%llu max_us=%llu backend=host\n",index_profile[i].phase,(unsigned long long)index_profile[i].calls,(unsigned long long)index_profile[i].total,(unsigned long long)index_profile[i].maximum);
        index_profile[i].calls=index_profile[i].total=index_profile[i].maximum=0;
    }
}
static void profile_emit(void *ctx,const pn_profile_event_t *e){
    if(!strncmp(e->phase,"index.",6)){
        for(unsigned i=0;i<12;i++)if(!index_profile[i].phase || !strcmp(index_profile[i].phase,e->phase)){
            index_profile[i].phase=e->phase;index_profile[i].calls++;index_profile[i].total+=e->elapsed_us;
            if(e->elapsed_us>index_profile[i].maximum)index_profile[i].maximum=e->elapsed_us;
            break;
        }
        return;
    }
    (void)ctx;fprintf(stderr,"profile phase=%s elapsed_us=%llu status=%d begin=%zu end=%zu peak=%zu attempts=%zu backend=host\n",e->phase,(unsigned long long)e->elapsed_us,(int)e->status,e->begin_bytes,e->end_bytes,e->peak_bytes,e->attempts);
    if(e->pool){fprintf(stderr,"memory phase=%s",e->phase);for(unsigned j=0;j<PN_MEM_COUNT;j++){const pn_memory_stats_t *m=&e->pool->memory[j];fprintf(stderr," %s=%zu/%zu/%zu/%zu",pn_memory_tag_name((pn_memory_tag_t)j),m->used,m->peak,m->allocations,m->failures);}fprintf(stderr," heap=unavailable stack=unavailable\n");}
    if(e->pool)for(unsigned k=0;k<PN_CACHE_COUNT;k++){const pn_cache_stats_t *c=&e->pool->cache_stats[k];fprintf(stderr,"cache phase=%s kind=%u bytes=%zu peak=%zu hits=%zu misses=%zu denied=%zu evictions=%zu reclaimed=%zu backend=host\n",e->phase,k,c->bytes,c->peak,c->hits,c->misses,c->denied,c->evictions,c->reclaimed);}
}
/* 呈现并记住最近一帧（工具栏打开时不记，以便关闭后恢复原页面）。/ Present and remember the latest frame (not while the toolbar is open, so closing restores the original page). */
static pn_status_t present_raw_main(void *ctx,const pn_frame_t *frame);
static int root_navigation_hit(library_t *s,int x,int y);
static pn_status_t present_raw(library_t *s,const pn_frame_t *frame){
    // 非一级页呈现立即切断底栏连续上下文，不能等下一轮事件循环。
    // Non-root presentations immediately break continuous navigation context, without waiting for the next event loop.
    if(root_navigation_hit(s,80,pn_w_nav_y()+40)<0)pn_async_set_root(&s->async.input,false);
    pn_status_t status=pn_sdl_async_present(&s->async,frame,PN_REFRESH_GC16);
    if(status!=PN_OK)return status;
    if(pn_cancel_checkpoint()!=PN_OK && !getenv("PN_SIM_CAPTURE_CANCELLED"))return status; // 已成功呈现可跳过开发截图；竞争验证可显式捕获已呈现但随后取消的帧。/ A successful presentation may skip its dev capture; race checks may explicitly capture a displayed frame even when cancellation follows.
    // 开发辅助：PN_SIM_FRAME_DIR指向目录时，每次呈现另存一张PGM，便于审查界面；不影响显示。/ Dev aid: when PN_SIM_FRAME_DIR names a directory, every present also saves a PGM for UI review; display is unaffected.
    const char *dump=getenv("PN_SIM_FRAME_DIR");
    if(dump && *dump && strlen(dump)<400){static unsigned index;char path[512];snprintf(path,sizeof path,"%s/frame-%04u.pgm",dump,++index);
        FILE *file=fopen(path,"wb");
        if(file){
            fprintf(file,"P5\n%d %d\n255\n",frame->width,frame->height);
            uint8_t row[1216]; // 行批量写，适配竖屏684与横屏1216宽度。/ Write rows in batches, supporting both 684 portrait and 1216 landscape widths.
            for(int y=0;frame->width<=(int)sizeof row && y<frame->height;y++){for(int x=0;x<frame->width;x++)row[x]=(uint8_t)(pn_frame_get(frame,x,y)*17u);if(fwrite(row,1,(size_t)frame->width,file)!=(size_t)frame->width)break;}
            fclose(file);
            printf("ui_frame=%u settings=%d tab=%d fonts=%d\n",index,s->settings.impl?pn_settings_ui_screen(&s->settings):-1,
                   pn_settings_ui_tab(&s->settings),s->font_manage.impl!=NULL);
            if(getenv("PN_SIM_CAPTURE_READING") && reading(s) && !s->locked && !s->toolbar && !s->footnote_ui.active && !s->lp_menu.active && !s->styles.active && !s->fonts.active && !(s->foreground_open.impl || s->index_gate))printf("reading_frame=%u\n",index);
        }
    }
    return status;
}
/// 模拟器演示水波纹调度：与设备同源的弧形等级逐级推进；柔和波纹只替换变化像素，清理波纹前沿显示深色波带；只示意顺序，不模拟粒子光学。
/// Simulator demo of the ripple schedule: the same arc levels as the device advance one by one; gentle ripples replace changed pixels only and cleaning ripples show a dark band at the front; order only, not particle optics.
static pn_status_t ripple_demo(library_t *s,const pn_frame_t *next,bool reverse,bool clean,bool root){
    static pn_ripple_row_t rows[2][PN_RIPPLE_ROWS];int d=reverse?1:0;
    // 只在可见窗口演示；无头自动测试不插入示意帧与延时。/ Demonstrate only in a visible window; headless automated tests get no illustrative frames or delays.
    const char *driver=SDL_GetCurrentVideoDriver();if(driver && !strcmp(driver,"dummy"))return PN_OK;
    if((root?!s->feedback_known:!s->page_px) || (root && next->width!=684))return PN_OK;
    unsigned motion=!root && pn_settings_scan_enabled()==1?1:0;
    unsigned bands=motion?PN_SWEEP_BANDS:PN_RIPPLE_BANDS;
    if((motion?pn_sweep_rows(reverse,rows[d],PN_RIPPLE_ROWS):pn_ripple_rows(reverse,rows[d],PN_RIPPLE_ROWS))!=PN_OK)return PN_OK;
    pn_frame_lease_t draw={0},previous={0};pn_frame_t old,step;
    size_t stride=(size_t)next->width/2;
    if(!pn_frame_acquire(&s->draw_bank,s->pool,stride,&draw))return PN_OK;
    if(root && !pn_frame_acquire(&s->draw_bank,s->pool,stride,&previous)){
        (void)pn_frame_release(&draw);return PN_OK;
    }
    bool ready=root?pn_frame_write(&previous,&old):pn_frame_bind(&old,s->page_px,PN_LEASE_BYTES,next->width,next->height);
    pn_status_t status=ready && pn_frame_write(&draw,&step)?PN_OK:PN_INVALID;
    if(root && status==PN_OK)for(int y=0;y<1216;y++)for(int x=0;x<684;x++)pn_frame_pixel(&old,x,y,(uint8_t)((s->argb[(size_t)y*684+x]&255u)/17u));
    if(root && !pn_frame_seal(&previous))status=PN_INVALID;
    for(unsigned front=0;front<bands && status==PN_OK;front++){
        for(int r=0;r<684;r++){const pn_ripple_row_t *row=&rows[d][r];unsigned segment=0;
            for(int c=0;c<1216;c++){
                int x=next->width==684?683-r:pn_ui_orientation()==PN_ORIENT_LANDSCAPE_L?1215-c:c;
                int y=next->width==684?c:pn_ui_orientation()==PN_ORIENT_LANDSCAPE_L?683-r:r;
                while(row->end[segment]<=c)segment++;
                unsigned band=row->band[segment];
                uint8_t to=pn_frame_get(next,x,y),from=pn_frame_get(&old,x,y);
                pn_frame_pixel(&step,x,y,band<front?to:band==front?(clean?(uint8_t)(to/3u):(uint8_t)((to+from)/2u)):from);}}
        status=present_raw(s,&step);SDL_Delay(root?30:motion==1?24:46);
    }
    if(previous.bank && !pn_frame_release(&previous))status=PN_INVALID;
    if(!pn_frame_release(&draw))status=PN_INVALID;
    return status;
}
static bool management_active(const library_t *s){
    return s->fonts.active || s->toc.active || s->jumpui.active || s->styles.active || s->bookmarks.mode!=PN_BUI_CLOSED || s->dict_ui.mode!=PN_DUI_CLOSED || s->footnote_ui.active || s->lp_menu.active || s->actions_mode || s->stats_open || s->excerpts_ui.mode!=PN_EXUI_CLOSED || s->files_open || s->settings.impl || s->font_manage.impl || s->wallpaper.impl || s->hub || s->search_open || s->index || s->toolbar;
}
static pn_status_t present_impl(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    library_t *s=ctx;
    bool game_exit_clean=s->game_exit_clean_pending;
    int target=s->painting_root;
    if(!target && s->settings.impl && pn_settings_ui_screen(&s->settings)==0)target=4;
    int from=s->shown_root;
    if(!game_exit_clean && s->gestures.root_ripple && target && from && target!=from){
        pn_status_t effect=ripple_demo(s,frame,target>from,false,true);
        if(effect!=PN_OK){s->shown_root=0;return effect;}
        printf("root_ripple from=%d to=%d\n",from,target);
    }
    if(pn_lab_profile_valid(profile))profile=pn_lab_stage(profile)==PN_LAB_FIRST || pn_lab_stage(profile)==PN_LAB_NEXT?PN_REFRESH_GL16:PN_REFRESH_GC16;
    if(game_exit_clean)profile=PN_REFRESH_EXIT_GC16;
    if(profile>=PN_REFRESH_RIPPLE && profile<=PN_REFRESH_RIPPLE_CLEAN_REVERSE){bool clean=profile>=PN_REFRESH_RIPPLE_CLEAN;pn_status_t shown=ripple_demo(s,frame,profile==PN_REFRESH_RIPPLE_REVERSE || profile==PN_REFRESH_RIPPLE_CLEAN_REVERSE,clean,false);if(shown!=PN_OK)return shown;profile=clean?PN_REFRESH_GC16:PN_REFRESH_GL16;}
    else if(profile==PN_REFRESH_CRISP || profile==PN_REFRESH_FAST_TURN)profile=PN_REFRESH_GL16;
    pn_status_t stopped=pn_font_manage_motion_abort(&s->font_manage);if(stopped!=PN_OK)return stopped;stopped=pn_toc_ui_motion_abort(&s->toc);if(stopped!=PN_OK)return stopped;
    if(!reading(s)){pn_free(s->page_px);s->page_px=NULL;}
    // 备份只供阅读工具栏关闭时恢复；书架/设置不需要，避免挤占封面解码预算。/ Only reading needs the backup for toolbar restoration; shelf/settings copies waste the cover decode budget.
    const pn_frame_t *shown=frame;pn_frame_lease_t focus_lease={0};pn_frame_t focus_frame;
    const pn_focus_item_t *focus_item=management_active(s)?pn_focus_current(&s->management_focus):NULL;
    int uw=pn_ui_width(),uh=pn_ui_height();size_t us=pn_ui_stride();
    if(focus_item && frame->width==uw && frame->height==uh && frame->stride>=us){
        if(pn_focus_compose(&s->draw_bank,s->pool,frame,focus_item,&focus_lease,&focus_frame))shown=&focus_frame;
    }
    pn_status_t status=present_raw(s,shown);s->shown_root=status==PN_OK?target:0;
    if(focus_lease.bank && !pn_frame_release(&focus_lease))status=PN_INVALID;
    if(status==PN_OK){s->feedback_known=true;(void)pn_feedback_discard(&s->feedback);pn_feedback_idle_cover(&s->feedback_idle,(profile==PN_REFRESH_GC16 || profile==PN_REFRESH_EXIT_GC16)?(pn_feedback_box_t){0,0,uw,uh}:s->content_area);
        if(game_exit_clean){s->game_exit_clean_pending=false;printf("game_exit_clean destination=entertainment presentations=1 status=0\n");}}
    else if(status!=PN_CANCELLED && status!=PN_BUSY){s->feedback_known=false;(void)pn_feedback_discard(&s->feedback);}
    if(status==PN_OK && reading(s) && !s->toolbar && !s->footnote_ui.active && !s->lp_menu.active && s->dict_ui.mode==PN_DUI_CLOSED && frame->width==uw && frame->height==uh && frame->stride>=us){
        if(!s->page_px)s->page_px=pn_alloc_tagged(s->pool,PN_MEM_FRAME,342u*1216u);
        if(s->page_px && frame->pixels!=s->page_px)for(int y=0;y<uh;y++)memcpy(s->page_px+(size_t)y*us,frame->pixels+(size_t)y*frame->stride,us);
    }
    return status;
}
static pn_status_t present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    stats_pause(ctx);
    pn_profile_span_t span;pn_profile_begin(&span,((library_t *)ctx)->pool,"display.receipt");
    pn_status_t status=present_impl(ctx,frame,profile);pn_profile_end(&span,status);((library_t *)ctx)->stats_display_failed=status!=PN_OK;return status;
}
static pn_status_t present_full(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)profile;return present(ctx,frame,PN_REFRESH_GC16);
}
static pn_status_t present_raw_main(void *ctx,const pn_frame_t *frame){
    library_t *s=ctx;
    int fw=frame->width,fh=frame->height;
    bool known=s->feedback_known;int x0=fw,x1=-1,y0=fh,y1=-1;
    uint64_t t0=SDL_GetTicks64();
    for(int y=0;y<fh;y++)for(int x=0;x<fw;x++){
        uint32_t value=pn_frame_get(frame,x,y)*17u,rgba=0xff000000u|value*0x010101u;
        if(known && s->argb[(size_t)y*fw+x]!=rgba){if(x<x0)x0=x;if(x>x1)x1=x;if(y<y0)y0=y;if(y>y1)y1=y;}
        s->argb[(size_t)y*fw+x]=rgba;
    }
    if(SDL_UpdateTexture(s->texture,NULL,s->argb,fw*(int)sizeof(uint32_t))!=0 || SDL_RenderClear(s->renderer)!=0)return PN_IO;
    if(SDL_RenderCopy(s->renderer,s->texture,NULL,NULL)!=0)return PN_IO;
    uint64_t t1=SDL_GetTicks64();SDL_RenderPresent(s->renderer);
    if(!known)s->content_area=(pn_feedback_box_t){0,0,fw,fh};
    else if(x1<0)s->content_area=(pn_feedback_box_t){0};
    else{int left=x0>8?x0-8:0,right=x1+9<fw?x1+9:fw,top=(y0&~1)>8?(y0&~1)-8:0,bottom=(y1|1)+9<fh?(y1|1)+9:fh;s->content_area=(pn_feedback_box_t){left,top,right-left,bottom-top};}
    if(timing_on())fprintf(stderr,"timing present convert+upload=%llums swap=%llums\n",(unsigned long long)(t1-t0),(unsigned long long)(SDL_GetTicks64()-t1));
    return PN_OK;
}
static pn_status_t favorites_load(library_t *s);
/// 收藏修改后才重新加载，失败不缓存。/ Reload after favorite writes; do not cache failures.
static pn_status_t favorites_ensure(library_t *s){
    if(s->favorites_valid)return PN_OK;
    pn_status_t status=favorites_load(s);s->favorites_valid=status==PN_OK;return status;
}
static pn_status_t read_marks_load(library_t *s){
    if(!s->state_dir)return PN_UNSUPPORTED;
    if(!s->read_marks)s->read_marks=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *s->read_marks);
    if(!s->read_marks)return PN_NO_MEMORY;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(&s->state_media,PN_MEDIA_READ,&lease);if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;status=pn_read_marks_files(&files,&s->state_media,&lease,s->state_dir,&io);
    if(status==PN_OK)status=pn_read_marks_load(&io,s->pool,s->read_marks);
    (void)pn_media_release(&s->state_media,&lease);
    // 空快照由有效标志和空指针表示，首次书架绘制无需保留整张路径表。
    // Cache a valid empty snapshot without pinning the full path table during shelf rendering.
    if(status==PN_EMPTY || (status==PN_OK && !s->read_marks->count)){
        pn_free(s->read_marks);
        s->read_marks=NULL;
        return PN_OK;
    }
    return status;
}
static pn_status_t read_marks_ensure(library_t *s){
    if(s->read_marks_valid)return PN_OK;
    pn_status_t status=read_marks_load(s);s->read_marks_valid=status==PN_OK;return status;
}
static size_t cover_bytes(void *ctx){library_t *s=ctx;return pn_alloc_size(s->covers);}
static void release_covers(library_t *s){
    if(s->covers_inactive){pn_free(s->covers);s->covers=NULL;s->covers_dirty=false;}
}
static void cover_drop(void *ctx){library_t *s=ctx;if(s->covers_inactive){release_covers(s);pn_free(s->favorites);s->favorites=NULL;s->favorites_valid=false;pn_free(s->read_marks);s->read_marks=NULL;s->read_marks_valid=false;}}
static void covers_ensure(library_t *s){
    s->covers_inactive=false;
    if(!s->covers){s->covers=pn_cache_alloc(s->pool,PN_CACHE_COVER,PN_MEM_UI,sizeof *s->covers);if(s->covers)pn_shelf_covers_reset(s->covers,NULL);}
}
/// 模拟器同样在管理前归还系统源，返回书架重新加载。/ The simulator releases the system source before management and reloads it on return.
static pn_scene_t scene_borrows(library_t *s){
    return (pn_scene_t){.reader=reading(s),.opening=s->opening_book || s->foreground_open.impl || s->index_gate,
        .hot=s->hot.media || s->hot.txt.impl || s->hot.epub.impl || s->hot.opening.impl,
        .overlay=s->toolbar || s->footnote_ui.active || s->lp_menu.active || s->toc.active || s->fonts.active ||
            s->styles.active || s->jumpui.active || s->bookmarks.mode!=PN_BUI_CLOSED || s->dict_ui.mode!=PN_DUI_CLOSED ||
            s->font_manage.impl || s->wallpaper.impl,
        .cover=s->covers && !s->covers_inactive,.preview=s->opening_view.preview!=NULL,.settings=s->settings.impl!=NULL,
        .face=s->font.impl!=NULL,.scope=s->ui_scope.active,.borrowed=!pn_w_font_scope_top(&s->ui_scope)};
}
static bool observe_scene(library_t *s){
    pn_scene_t b=scene_borrows(s);
    b.first_confirmed=s->epub.impl?pn_epub_app_visible(&s->epub,&b.suspended):pn_reader_app_visible(&s->reader,&b.suspended);
    b.hub=s->hub;b.locked=s->locked;b.paused=s->locked;b.index_gate=s->index_gate;b.quota=s->pool->reserved;
    bool game=s->scoundrel.active || s->tsumego.active || s->klotski.active || s->xiangqi.active ||
              s->nonogram.active || s->minesweeper.active || s->sokoban.active || s->sudoku.active;
    b.kind=game?PN_SCENE_GAME:b.reader || b.opening?PN_SCENE_READER:
        b.settings || b.overlay || s->files_open || s->stats_open || s->excerpts_ui.mode!=PN_EXUI_CLOSED?PN_SCENE_MANAGEMENT:PN_SCENE_SHELL;
    b.lock_origin=b.locked?(s->scene.locked?s->scene.lock_origin:s->scene.kind):b.kind;
    return pn_scene_commit(&s->scene,b,s->pool);
}
static pn_status_t retire_font(library_t *s,bool tiles){
    pn_scene_t b=scene_borrows(s);
    if(b.reader || b.opening || b.hot || b.overlay || b.borrowed)return PN_BUSY;
    pn_settings_ui_close(&s->settings);
    if(tiles)pn_w_handoff_font_prepare(s->pool);
    pn_font_close(&s->font);pn_w_font_scope_end(&s->ui_scope);
    b=scene_borrows(s);
    return pn_scene_font_idle(&b)?pn_font_system_close():PN_BUSY;
}
static void system_font_ready(library_t *s){
    pn_w_handoff_font_close();
    if(!s->ui_scope.active && pn_pool_ui_room(s->pool))(void)pn_w_font_scope_begin(&s->ui_scope,s->pool,NULL);
    if(!s->font_dir || pn_font_system_available())return;
    pn_font_close(&s->font);char path[PN_FONT_REFERENCE_PATH_MAX];int n=snprintf(path,sizeof path,"%s/HarmonyOS_Sans_SC_Regular.ttf",s->font_dir);
    // 与设备同源：字体管理所选系统字体优先，失败回到默认。/ Same as the device: the font-management choice wins, falling back to the default on failure.
    char chosen[PN_FONT_REFERENCE_PATH_MAX];
    if(s->state_dir && *s->state_dir && pn_font_preferences_system_path(&s->state_media,s->state_dir,s->pool,s->font_dir,chosen,sizeof chosen)==PN_OK && pn_font_system_open(s->pool,&s->media,chosen)==PN_OK)return;
    if(n>0 && (size_t)n<sizeof path)(void)pn_font_system_open(s->pool,&s->media,path);
}
static pn_status_t list_motion_present(void *,pn_list_stage_t,const pn_frame_t *,pn_follow_box_t,const pn_follow_job_t *);
static void feedback_restore(library_t *);
static pn_status_t open_reading_style(library_t *s){
    pn_status_t status=s->epub.impl?pn_style_ui_open_epub(&s->styles,&s->epub,present,s):pn_style_ui_open(&s->styles,&s->reader,present,s);
    pn_style_ui_set_font_catalog(&s->styles,s->pool,&s->media,s->font_dir,&s->state_media,s->state_dir);
    return status;
}
static pn_status_t open_font_management_ex(library_t *s,bool tabbed){pn_status_t status=pn_hot_session_drop_for_switch(&s->hot);if(status!=PN_OK)return status;status=retire_font(s,true);if(status!=PN_OK)return status;status=pn_font_manage_open_tabbed(&s->font_manage,s->pool,&s->media,s->font_dir,&s->state_media,s->state_dir,tabbed,present,s);if(status==PN_OK && s->follow_enabled){pn_status_t enabled=pn_font_manage_motion(&s->font_manage,list_motion_present,s);printf("font_scroll enabled=%d status=%d\n",enabled==PN_OK,(int)enabled);}return status;}
static pn_status_t open_font_management(library_t *s){return open_font_management_ex(s,false);}
static pn_status_t open_toc(library_t *s){pn_status_t status=s->follow_enabled?pn_toc_ui_open_motion(&s->toc,&s->epub,s->pool,present,s,list_motion_present,s):pn_toc_ui_open(&s->toc,&s->epub,present,s);if(s->follow_enabled)printf("toc_scroll enabled=%d status=%d\n",s->toc.motion_ctx!=NULL,(int)status);return status;}
typedef struct {library_t *s;pn_list_stage_t stage;const pn_frame_t *frame;pn_follow_box_t area;bool fail,started;} motion_window_t; ///< 原生窗口借用，主线程不读模型 / Native window borrow, main never reads models
static pn_status_t motion_window(void *ctx){
    motion_window_t *p=ctx;library_t *s=p->s;p->started=true;if(p->fail)return PN_IO;
    pn_status_t status=PN_OK;
    if(p->stage==PN_LIST_SETTLE || p->stage==PN_LIST_RECOVER)status=present_raw_main(s,p->frame);
    else{
        int uw=pn_ui_width();
        pn_follow_box_t b=p->area;for(int y=b.y;y<b.y+b.height;y++)for(int x=b.x;x<b.x+b.width;x++){uint32_t v=pn_frame_get(p->frame,x,y)*17u;s->argb[(size_t)y*(size_t)uw+x]=0xff000000u|v*0x010101u;}
        if(SDL_UpdateTexture(s->texture,NULL,s->argb,(int)((size_t)uw*sizeof *s->argb))!=0 || SDL_RenderClear(s->renderer)!=0 || SDL_RenderCopy(s->renderer,s->texture,NULL,NULL)!=0)return PN_IO;
        SDL_RenderPresent(s->renderer);
    }
    const char *capture=getenv("PN_SIM_FOLLOW_CAPTURE");const char *directory=getenv("PN_SIM_FRAME_DIR");
    if(status==PN_OK && capture && *capture=='1' && directory && strlen(directory)<400){static unsigned sequence;char path[512];snprintf(path,sizeof path,"%s/follow-%04u-%u.pgm",directory,++sequence,(unsigned)p->stage);FILE *file=fopen(path,"wb");if(file){int uw=pn_ui_width(),uh=pn_ui_height();fprintf(file,"P5\n%d %d\n255\n",uw,uh);uint8_t row[1216];for(int y=0;y<uh;y++){for(int x=0;x<uw;x++)row[x]=(uint8_t)s->argb[(size_t)y*(size_t)uw+x];if(fwrite(row,1,(size_t)uw,file)!=(size_t)uw)break;}fclose(file);}}
    return status;
}
static pn_status_t list_motion_present(void *ctx,pn_list_stage_t stage,const pn_frame_t *frame,pn_follow_box_t area,const pn_follow_job_t *job){
    library_t *s=ctx;
    if(stage==PN_LIST_ABANDON){s->feedback_known=false;return PN_OK;}
    if(stage==PN_LIST_REFERENCE)return PN_OK;
    if(stage==PN_LIST_NORMALIZE){feedback_restore(s);s->feedback_tap=(pn_tap_t){0};s->feedback_release=false;}
    motion_window_t p={.s=s,.stage=stage,.frame=frame,.area=area,.fail=s->follow_fail && stage==PN_LIST_PHASE};
    pn_status_t status=pn_sdl_async_native(&s->async,motion_window,&p);
    if(p.started && p.fail)s->follow_fail=false;
    if(stage==PN_LIST_PHASE){pn_status_t completed=p.started?pn_follow_complete(job->owner,job,status==PN_OK):pn_follow_unsubmit(job->owner,job);if(completed==PN_STALE_JOB)return completed;}
    if(status==PN_OK){if(stage==PN_LIST_SETTLE || stage==PN_LIST_RECOVER)pn_feedback_idle_cover(&s->feedback_idle,(pn_feedback_box_t){0,0,pn_ui_width(),pn_ui_height()});s->feedback_known=true;}else if(p.started)s->feedback_known=false;
    if(s->follow_trace){bool toc=s->toc.active && s->toc.motion_ctx;pn_list_motion_stats_t state=toc?pn_toc_ui_motion_stats(&s->toc):pn_font_manage_motion_stats(&s->font_manage);printf("%s_motion stage=%u status=%d offset=%d pending=%zu revision=%u\n",toc?"toc":"font",(unsigned)stage,(int)status,state.offset,state.pending,s->async.revision);}
    return status;
}
static void home_banner_release(library_t *s){
    pn_free(s->home_banner_pixels);s->home_banner_pixels=NULL;s->home_banner_frame=(pn_frame_t){0};s->home_banner_loaded[0]=0;
}
static bool sibling_image_dir(const char *wallpaper_dir,const char *leaf,char *out,size_t cap){
    if(!wallpaper_dir || !*wallpaper_dir || !leaf || !*leaf || !out || !cap)return false;
    size_t len=strlen(wallpaper_dir);
    while(len>1 && (wallpaper_dir[len-1]=='/' || wallpaper_dir[len-1]=='\\'))len--;
    const char *slash=NULL;
    for(size_t i=len;i>0;i--)if(wallpaper_dir[i-1]=='/' || wallpaper_dir[i-1]=='\\'){slash=wallpaper_dir+i-1;break;}
    if(!slash || slash==wallpaper_dir)return false;
    size_t base_len=(size_t)(slash-wallpaper_dir);
    size_t tail_len=len-base_len-1u;
    if(tail_len!=10 || strncmp(slash+1,"wallpapers",10)!=0)return false;
    int n=snprintf(out,cap,"%.*s/%s",(int)base_len,wallpaper_dir,leaf);
    if(n<=0 || (size_t)n>=cap)return false;
    struct stat info;return stat(out,&info)==0 && S_ISDIR(info.st_mode);
}
static void home_banner_ensure(library_t *s){
    if(!*s->home_prefs.banner || !s->wallpaper_dir || !*s->wallpaper_dir){home_banner_release(s);return;}
    if(!s->home)return;
    int width=pn_ui_landscape()?PN_HOME_BANNER_LAND_WIDTH:PN_HOME_BANNER_WIDTH;
    int height=pn_ui_landscape()?PN_HOME_BANNER_LAND_HEIGHT:PN_HOME_BANNER_HEIGHT;
    size_t bytes=(size_t)width/2u*(size_t)height;
    if(s->home_banner_pixels && s->home_banner_frame.width==width && !strcmp(s->home_banner_loaded,s->home_prefs.banner))return;
    home_banner_release(s);
    uint8_t *px=pn_alloc_optional(s->pool,PN_MEM_UI,bytes);if(!px)return;
    pn_frame_t f;if(!pn_frame_bind(&f,px,bytes,width,height)){pn_free(px);return;}
    pn_status_t st=PN_EMPTY;
    {
        char path[PN_WALLPAPER_PATH_MAX],bdir[PN_WALLPAPER_PATH_MAX];
        bool ok=false;
        if(sibling_image_dir(s->wallpaper_dir,"banners",bdir,sizeof bdir)){
            ok=pn_scan_dirs_find_file(PN_SCAN_CAT_BANNERS,bdir,s->home_prefs.banner,path,sizeof path);
            if(!ok && (size_t)snprintf(path,sizeof path,"%s/%s",bdir,s->home_prefs.banner)<sizeof path){
                struct stat info;if(stat(path,&info)==0 && S_ISREG(info.st_mode))ok=true;
            }
        }
        if(!ok)ok=pn_scan_dirs_find_file(PN_SCAN_CAT_WALLPAPERS,s->wallpaper_dir,s->home_prefs.banner,path,sizeof path);
        if(!ok)ok=(size_t)snprintf(path,sizeof path,"%s/%s",s->wallpaper_dir,s->home_prefs.banner)<sizeof path;
        if(ok){
            pn_media_lease_t lease={0};st=pn_media_acquire(&s->media,PN_MEDIA_READ,&lease);
            if(st==PN_OK){st=pn_wallpaper_banner_cached(s->pool,&s->media,&lease,path,&f,s->state_dir?&s->state_media:NULL,s->state_dir);(void)pn_media_release(&s->media,&lease);}
        }
    }
    if(st==PN_OK){s->home_banner_pixels=px;s->home_banner_frame=f;strcpy(s->home_banner_loaded,s->home_prefs.banner);}
    else pn_free(px);
}
static pn_status_t draw_impl(library_t *s){
    s->shelf_draw_valid=false;
    home_banner_ensure(s);
    system_font_ready(s);
    if(!s->entertainment)covers_ensure(s);
    pn_wallpaper_mask_close(&s->lock_mask);
    if(!s->frame.pixels){uint8_t *pixels=pn_alloc_tagged(s->pool,PN_MEM_FRAME,342u*1216u);if(!pixels || !pn_frame_bind(&s->frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())){pn_free(pixels);return PN_NO_MEMORY;}}
    if(!s->font.impl){pn_text_source_t builtin=pn_font_builtin_source();pn_status_t opened=pn_font_open(&s->font,s->pool,&builtin,24);if(opened!=PN_OK)return opened;}
    s->font.interface_text=true;
    uint64_t t0=SDL_GetTicks64();
    pn_shelf_options_t options=shelf_options(s);
    if(!options.entertainment && favorites_ensure(s)==PN_OK)options.favorite_items=s->favorites;
    if(!options.entertainment && read_marks_ensure(s)==PN_OK)options.read_marks=s->read_marks;
    pn_status_t status=pn_shelf_render_with_font_file_ex(s->page,&s->font,&s->frame,s->shelf_focus_visible?s->selected:-1,s->recent_mode,false,s->covers,s->pool,&s->media,*s->font_real?s->font_real:NULL,&options);
    if(status==PN_OK && s->open_failed){pn_frame_rect(&s->frame,32,970,620,64,15);status=pn_font_size(&s->font,28);if(status==PN_OK)status=pn_w_text(&s->font,&s->frame,"打开失败，请重试",48,1012,580,PN_ALIGN_LEFT);}
    if(timing_on())fprintf(stderr,"timing shelf render=%llums\n",(unsigned long long)(SDL_GetTicks64()-t0));
    if(status==PN_OK)printf("navigation root=%s count=%zu\n",s->home?"home":"library",s->page->count);
    s->painting_root=s->home?1:2;
    if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GC16);
    s->painting_root=0;
    if(status==PN_OK){s->shelf_draw_valid=true;s->shelf_draw_revision=s->async.revision;s->shelf_draw_status=pn_w_status_snapshot();}
    return status;
}
static pn_status_t draw(library_t *s){
    pn_profile_span_t span;pn_profile_begin(&span,s->pool,"ui.shelf");
    pn_status_t status=draw_impl(s);pn_profile_end(&span,status);return status;
}
/// 游戏借用原窗口画布和字体；呈现成功后开始计时。/ The game borrows the existing canvas/font; timing starts after presentation.
static pn_status_t sudoku_draw(library_t *s){
    pn_profile_span_t timing;pn_profile_begin(&timing,s->pool,"ui.sudoku.render");
    pn_status_t r=pn_sudoku_render_update(&s->sudoku,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_sudoku_render(&s->sudoku,&s->font,&s->frame);
    pn_profile_end(&timing,r);
    if(r==PN_OK)r=present(s,&s->frame,PN_REFRESH_GL16);
    pn_sudoku_displayed(&s->sudoku,r==PN_OK,SDL_GetTicks64());
    s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("sudoku screen=%d status=%d used=%zu peak=%zu\n",pn_sudoku_screen(&s->sudoku),r,s->pool->used,s->pool->peak);
    return r;
}
static pn_status_t sudoku_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;
    pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_sudoku_open(&s->sudoku,s->pool,&s->state_media,s->state_dir,NULL,0,SDL_GetTicks64());
    if(r==PN_OK)r=sudoku_draw(s);
    return r;
}
/// 无定时重绘，借用同一窗口画布。/ No periodic repaint; borrow the same window canvas.
static pn_status_t sokoban_draw(library_t *s,bool clean){
    pn_status_t r=pn_sokoban_render_update(&s->sokoban,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_sokoban_render(&s->sokoban,&s->font,&s->frame);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_sokoban_displayed(&s->sokoban,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("sokoban screen=%d status=%d used=%zu peak=%zu\n",pn_sokoban_screen(&s->sokoban),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t sokoban_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_sokoban_open(&s->sokoban,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=sokoban_draw(s,false);return r;
}
/// 扫雷复用原画布和呈现回执，无周期绘制。/ Minesweeper reuses the canvas and acknowledgment, without periodic painting.
static pn_status_t minesweeper_draw(library_t *s,bool clean){
    pn_status_t r=pn_minesweeper_render(&s->minesweeper,&s->font,&s->frame);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_minesweeper_displayed(&s->minesweeper,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("minesweeper screen=%d status=%d used=%zu peak=%zu\n",pn_minesweeper_screen(&s->minesweeper),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t minesweeper_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_minesweeper_open(&s->minesweeper,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=minesweeper_draw(s,false);return r;
}
/// 数织复用原画布与局部变格更新。/ Nonogram reuses the shared canvas and changed-cell partial updates.
static pn_status_t nonogram_draw(library_t *s,bool clean){
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,s->pool,NULL);
    pn_status_t r=pn_nonogram_render_update(&s->nonogram,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_nonogram_render(&s->nonogram,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_nonogram_displayed(&s->nonogram,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("nonogram screen=%d status=%d used=%zu peak=%zu\n",pn_nonogram_screen(&s->nonogram),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t nonogram_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_nonogram_open(&s->nonogram,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=nonogram_draw(s,false);return r;
}
/// 象棋残局复用原画布与交叉点增量更新。/ Xiangqi reuses the shared canvas and intersection partial updates.
static pn_status_t xiangqi_draw(library_t *s,bool clean){
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,s->pool,NULL);
    pn_status_t r=pn_xiangqi_render_update(&s->xiangqi,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_xiangqi_render(&s->xiangqi,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_xiangqi_displayed(&s->xiangqi,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("xiangqi screen=%d status=%d used=%zu peak=%zu\n",pn_xiangqi_screen(&s->xiangqi),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t xiangqi_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_xiangqi_open(&s->xiangqi,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=xiangqi_draw(s,false);return r;
}
/// 华容道复用原画布与变格增量更新。/ Klotski reuses the shared canvas and changed-cell partial updates.
static pn_status_t klotski_draw(library_t *s,bool clean){
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,s->pool,NULL);
    pn_status_t r=pn_klotski_render_update(&s->klotski,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_klotski_render(&s->klotski,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_klotski_displayed(&s->klotski,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("klotski screen=%d status=%d used=%zu peak=%zu\n",pn_klotski_screen(&s->klotski),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t klotski_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_klotski_open(&s->klotski,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=klotski_draw(s,false);return r;
}
/// 围棋死活复用原画布与交叉点增量更新。/ Tsumego reuses the shared canvas and intersection partial updates.
static pn_status_t tsumego_draw(library_t *s,bool clean){
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,s->pool,NULL);
    pn_status_t r=pn_tsumego_render_update(&s->tsumego,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_tsumego_render(&s->tsumego,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_tsumego_displayed(&s->tsumego,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("tsumego screen=%d status=%d used=%zu peak=%zu\n",pn_tsumego_screen(&s->tsumego),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t tsumego_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_tsumego_open(&s->tsumego,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=tsumego_draw(s,false);return r;
}
/// 地牢纸牌复用原画布与牌槽局部更新。/ Scoundrel reuses the shared canvas and slot partial updates.
static pn_status_t scoundrel_draw(library_t *s,bool clean){
    pn_w_font_scope_t scope={0};(void)pn_w_font_scope_begin(&scope,s->pool,NULL);
    pn_status_t r=pn_scoundrel_render_update(&s->scoundrel,&s->font,&s->frame);
    if(r==PN_UNSUPPORTED)r=pn_scoundrel_render(&s->scoundrel,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(r==PN_OK)r=present(s,&s->frame,clean?PN_REFRESH_GC16:PN_REFRESH_GL16);
    pn_scoundrel_displayed(&s->scoundrel,r==PN_OK);s->ui_retry=SDL_GetTicks64();s->shelf_draw_valid=false;
    printf("scoundrel screen=%d status=%d used=%zu peak=%zu\n",pn_scoundrel_screen(&s->scoundrel),r,s->pool->used,s->pool->peak);return r;
}
static pn_status_t scoundrel_open(library_t *s){
    pn_cover_work_abort(&s->cover_work);s->covers_inactive=true;pn_status_t r=pn_hot_session_drop_for_switch(&s->hot);if(r!=PN_OK)return r;
    r=pn_scoundrel_open(&s->scoundrel,s->pool,&s->state_media,s->state_dir,SDL_GetTicks64());if(r==PN_OK)r=scoundrel_draw(s,false);return r;
}

/// 仅键盘焦点变动复用已确认画布，失败/叠层/封面或状态更新完整恢复。/ Reuse confirmed pixels only for keyboard focus; failures, overlays, cover/status changes restore fully.
static pn_status_t draw_focus(library_t *s,int before){
    feedback_restore(s);pn_w_status_snapshot_t state=pn_w_status_snapshot();
    if(!s->shelf_draw_valid || !s->feedback_known || s->shelf_draw_revision!=s->async.revision || s->covers_dirty || s->actions_mode || s->open_failed || state.battery!=s->shelf_draw_status.battery || state.charging!=s->shelf_draw_status.charging || state.wifi!=s->shelf_draw_status.wifi || strcmp(state.clock,s->shelf_draw_status.clock))return draw(s);
    int after=s->shelf_focus_visible?s->selected:-1;
    pn_shelf_options_t options=shelf_options(s);if(s->favorites_valid)options.favorite_items=s->favorites;if(s->read_marks_valid)options.read_marks=s->read_marks;pn_status_t status=pn_shelf_focus_with_font_file(s->page,&s->font,&s->frame,before,after,s->covers,s->pool,&s->media,*s->font_real?s->font_real:NULL,&options);
    if(status==PN_UNSUPPORTED)return draw(s);
    if(status==PN_OK){status=present(s,&s->frame,PN_REFRESH_GL16);if(status==PN_OK)s->shelf_draw_revision=s->async.revision;}
    if(status!=PN_OK && status!=PN_EMPTY)s->shelf_draw_valid=false;
    printf("shelf_focus before=%d after=%d partial=1 status=%d\n",before,after,(int)status);return status==PN_EMPTY?PN_OK:status;
}
static pn_status_t recent_load(library_t *s);
/* 最近阅读第一本作为“继续阅读”卡；没有记录时清除。/ The first recent entry becomes the continue-reading card; cleared when there is none. */
static bool covers_last(library_t *s,pn_catalog_item_t *last){
    bool loaded=recent_load(s)==PN_OK;
    if(loaded && s->page)pn_catalog_apply_recent(s->page,s->recent);
    bool found=loaded && s->recent->count && pn_catalog_recent_item(&s->recent->items[0],last)==PN_OK;
    if(found && !*s->bookmark_lock.book.title){s->bookmark_lock_item=*last;pn_bookmark_lock_from_recent(&s->bookmark_lock,last);}
    return found;
}
/* 首帧前同步读取已缓存封面，一次成画；未缓存的书留给可打断的空闲解码。/ Read cached covers before the first paint for a single complete frame; uncached books wait for interruptible idle decoding. */
static void covers_reset(library_t *s){
    pn_cover_work_abort(&s->cover_work);
    s->shelf_focus_visible=false;
    covers_ensure(s);
    bool changed;pn_catalog_item_t last;bool has_last=covers_last(s,&last);
    if(s->home && s->home_prefs.recent_style==PN_HOME_RECENT_SPINES)pn_shelf_prepare_home_spines(s->page);
    else pn_shelf_prepare_spines(s->page,has_last?s->recent:NULL,s->spine_seed);
    s->page->skip_spine_covers=(pn_spine_flags(s->shelf_prefs.landscape_appearance[PN_SHELF_SPINES])&PN_SPINE_NO_COVER)!=0;
    if(!s->covers)return;
    s->covers_shown_at=0;s->covers_dirty=false;s->covers_cache_done=true;
    if(pn_shelf_covers_bind(s->covers,s->page,has_last?&last:NULL,s->pool,&s->media,*s->cover_dir?s->cover_dir:NULL,&changed)!=PN_OK){pn_shelf_covers_set_last(s->covers,NULL);pn_shelf_covers_reset(s->covers,NULL);}
}
static void covers_tick(library_t *s,bool decode){
    if(!s->covers)return;
    if(!s->covers_cache_done){bool changed=false;pn_status_t status=pn_shelf_covers_cache_step(&s->cover_work,s->covers,s->page,s->pool,&s->media,*s->cover_dir?s->cover_dir:NULL,&changed);s->covers_dirty|=changed;
        if(status==PN_EMPTY){s->covers_cache_done=true;if(s->covers_dirty && draw(s)==PN_OK)s->covers_dirty=false;}return;}
    if(!decode)return;
    bool changed=false;
    // 仅在余量不足时让字形缓存让出，缓存命中不逐屏清空。/ Yield glyph caches only under pressure; cache hits no longer clear them on every screen.
    pn_cache_reclaim(s->pool,128u*1024u+s->pool->cache_reserve);
    pn_status_t status=PN_BUSY;unsigned steps=0;uint64_t began=SDL_GetTicks64();
    if(s->covers_dirty && !pn_shelf_covers_pending(s->covers,s->page))status=PN_EMPTY;
    else do{status=pn_shelf_covers_work(&s->cover_work,s->covers,s->page,s->pool,&s->media,*s->cover_dir?s->cover_dir:NULL,s->salt,(s->pool->limit>s->pool->used?s->pool->limit-s->pool->used:0)+pn_cache_reclaimable(s->pool,(1u<<PN_CACHE_BITMAP)|(1u<<PN_CACHE_SOURCE)|(1u<<PN_CACHE_NEIGHBOR)|(1u<<PN_CACHE_GLYPH)|(1u<<PN_CACHE_CHAPTER))+1,&changed);}while(status==PN_BUSY && !changed && pn_shelf_covers_pending(s->covers,s->page) && ++steps<32u && SDL_GetTicks64()-began<8u);
    if(changed)s->covers_dirty=true;
    if((status==PN_OK || status==PN_EMPTY || status==PN_BUSY) && ((s->covers_dirty && !pn_shelf_covers_pending(s->covers,s->page)) || pn_cover_refresh_due(s->covers_dirty,SDL_GetTicks64(),s->covers_shown_at))){size_t slots=pn_shelf_page_cover_count(s->page),ready=0;
        for(size_t i=0;i<slots;i++)ready+=s->covers->state[i]==PN_COVER_READY;
        pn_status_t shown=draw(s);if(shown==PN_OK){s->covers_dirty=false;s->covers_shown_at=SDL_GetTicks64();}printf("covers ready=%zu status=%d\n",ready,(int)shown);}
    else if(status!=PN_OK && status!=PN_EMPTY && status!=PN_BUSY && status!=PN_CANCELLED)pn_shelf_covers_reset(s->covers,NULL);
}
static pn_status_t recent_load(library_t *s){
    if(s->recent_loaded)return PN_OK;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(&s->state_media,PN_MEDIA_READ,&lease);if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;status=pn_recent_files(&files,&s->state_media,&lease,s->state_dir,&io);
    if(status==PN_OK)status=pn_recent_load(&io,s->pool,s->recent);
    (void)pn_media_release(&s->state_media,&lease);if(status==PN_EMPTY){memset(s->recent,0,sizeof *s->recent);status=PN_OK;}if(status==PN_OK)s->recent_loaded=true;return status;
}
/* 书库所在磁盘的容量（模拟器的“存储卡”）。/ Capacity of the disk holding the library (the simulator's "card"). */
static void storage_note(library_t *s){
    // 像时钟一样允许像素测试固定显示输入；真实文件空间准入仍直接查询文件系统。
    // Like the clock, allow pixel tests to fix this display input; real file-space admission still queries the filesystem directly.
    const char *fixed=getenv("PN_SIM_STORAGE");if(fixed && *fixed){snprintf(s->storage,sizeof s->storage,"%s",fixed);return;}
    struct statvfs st;s->storage[0]=0;
    if(statvfs(s->directory,&st)==0 && st.f_blocks){unsigned long long total=(unsigned long long)st.f_blocks*st.f_frsize,avail=(unsigned long long)st.f_bavail*st.f_frsize;
        snprintf(s->storage,sizeof s->storage,"共 %llu.%llu GB · 可用 %llu.%llu GB",total>>30,((total%(1ull<<30))*10)>>30,avail>>30,((avail%(1ull<<30))*10)>>30);}
}
static void open_actions(library_t *s,int index){
    if(index<0 || (size_t)index>=s->page->count)return;
    s->actions=(pn_book_actions_t){.item=s->page->items[index]};
    size_t slot=pn_shelf_item_cover_slot(s->page,(size_t)index);
    if(s->covers && slot<PN_COVER_SLOT_LAST){snprintf(s->actions.title,sizeof s->actions.title,"%s",s->covers->display[slot].title);snprintf(s->actions.author,sizeof s->actions.author,"%s",s->covers->display[slot].author);}
    uint64_t started=SDL_GetTicks64();
    s->actions.favorites_known=favorites_ensure(s)==PN_OK;s->actions.favorite=s->actions.favorites_known && pn_favorites_contains(s->favorites,s->actions.item.path);
    s->actions.read_marks_known=read_marks_ensure(s)==PN_OK;s->actions.read_done=pn_read_marks_is_read(s->actions.read_marks_known?s->read_marks:NULL,s->actions.item.path,s->actions.item.identified || s->actions.item.has_progress,s->actions.item.progress);
    pn_w_font_scope_t scope={0};pn_status_t status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK)status=pn_book_actions_render(&s->actions,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);
    s->actions_mode=status==PN_OK;s->management_focus.index=-1;
    printf("actions open index=%d status=%d favorite=%d prepare+present=%llums\n",index,(int)status,(int)s->actions.favorite,(unsigned long long)(SDL_GetTicks64()-started));
}
static int shelf_hit(library_t *s,int x,int y){pn_shelf_options_t o=shelf_options(s);return pn_shelf_hit_ex(s->page,x,y,&o);}
static pn_status_t open_settings_at(library_t *s,int initial_screen,uint8_t initial_tab){
    pn_status_t dropped=pn_hot_session_drop_for_switch(&s->hot);if(dropped!=PN_OK)return dropped;
    system_font_ready(s);
    pn_settings_snapshot_t snap={0};
    storage_note(s);
    snprintf(snap.about.version,sizeof snap.about.version,"版本 %s · PC 模拟器",PN_PRODUCT_VERSION);
    snprintf(snap.about.storage,sizeof snap.about.storage,"%s",s->storage);
    snprintf(snap.about.internal,sizeof snap.about.internal,"%s",s->state_dir?"可用（--state-dir）":"未指定 --state-dir");
    snprintf(snap.about.screen,sizeof snap.about.screen,"%d×%d · 16 级灰阶（模拟）",pn_ui_width(),pn_ui_height());
    snap.has_about=true;
    snap.font_media=&s->media;snap.font_directory=s->font_dir;
    if(initial_screen==PN_SETUI_GSTYLE_FONTS){
        initial_screen=PN_SETUI_GLOBAL_STYLE;
        snap.global_from_home=s->settings_style_home;
    }else snap.global_from_home=s->home && initial_screen==PN_SETUI_GLOBAL_STYLE;
    if(initial_screen){snap.has_initial_screen=true;snap.initial_screen=initial_screen;snap.initial_tab=initial_tab;}
    pn_status_t status=pn_settings_ui_open_fast(&s->settings,s->pool,&s->state_media,s->state_dir,pn_pool_ui_room(s->pool)?&s->font:NULL,&snap,NULL,present,s);
    if(status==PN_OK){
        pn_settings_time_t clock={0};time_t utc=time(NULL);if(utc>=1704067200 && (uint64_t)utc<=4102444799u)(void)pn_settings_time_format(&clock,(uint32_t)utc);snprintf(clock.message,sizeof clock.message,"模拟器显示本机时间，联网校时需在阅读器验证。");pn_settings_ui_set_time(&s->settings,&clock);
        pn_settings_update_t update={0};snprintf(update.message,sizeof update.message,"PC 模拟器只展示同源升级界面，不连接 Gitee 或写入设备 Flash。设备 OTA 需完成签名配置与真机回滚验收。");pn_settings_ui_set_update(&s->settings,&update);
        pn_settings_ui_set_wallpaper_dir(&s->settings,&s->media,s->wallpaper_dir);
        if(s->wallpaper_dir){
            char bdir[PN_WALLPAPER_PATH_MAX];
            if(sibling_image_dir(s->wallpaper_dir,"banners",bdir,sizeof bdir))pn_settings_ui_set_banner_dir(&s->settings,&s->media,bdir);
        }
        pn_sim_ble_sync_settings(&s->ble,&s->settings,SDL_GetTicks64());}
    return status;
}
static pn_status_t open_settings(library_t *s){return open_settings_at(s,0,0);}
static void file_manager_close(library_t *s){
    s->files_open=false;pn_free(s->file_manager);s->file_manager=NULL;
}
static pn_status_t file_manager_paint(library_t *s){
    if(!s->file_manager)return PN_INVALID;
    pn_w_font_scope_t scope={0};pn_status_t status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK)status=pn_file_manager_render(s->file_manager,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);
    return status;
}
static void file_manager_usage(library_t *s,pn_fm_usage_t *u,char sys_font[PN_FONT_REFERENCE_PATH_MAX],char read_font[PN_FONT_REFERENCE_PATH_MAX],
    char lock_wp[PN_WALLPAPER_PATH_MAX],char lock_mk[PN_WALLPAPER_PATH_MAX*2],char reading_bg[PN_BACKGROUND_NAME_MAX]){
    memset(u,0,sizeof *u);sys_font[0]=read_font[0]=lock_wp[0]=lock_mk[0]=lock_mk[PN_WALLPAPER_PATH_MAX]=reading_bg[0]=0;
    if(s->last_read_known && *s->last_read.path)u->current_book=s->last_read.path;
    if(*s->home_prefs.banner)u->home_banner=s->home_prefs.banner;
    if(s->state_dir){
        pn_media_lease_t lease={0};
        if(pn_media_acquire(&s->state_media,PN_MEDIA_READ,&lease)==PN_OK){
            pn_journal_files_t jf;pn_journal_io_t io;pn_font_preferences_t fp;
            memset(&fp,0,sizeof fp);
            if(pn_font_preferences_system_files(&jf,&s->state_media,&lease,s->state_dir,&io)==PN_OK && pn_font_preferences_load(&io,s->pool,NULL,&fp)==PN_OK && fp.primary.kind==PN_FONT_FILE && *fp.primary.path){snprintf(sys_font,PN_FONT_REFERENCE_PATH_MAX,"%s",fp.primary.path);u->system_font=sys_font;}
            memset(&fp,0,sizeof fp);
            if(pn_font_preferences_files(&jf,&s->state_media,&lease,s->state_dir,NULL,&io)==PN_OK && pn_font_preferences_load(&io,s->pool,NULL,&fp)==PN_OK && fp.primary.kind==PN_FONT_FILE && *fp.primary.path){snprintf(read_font,PN_FONT_REFERENCE_PATH_MAX,"%s",fp.primary.path);u->reading_font=read_font;}
            (void)pn_media_release(&s->state_media,&lease);
        }
        pn_style_t st={0};
        if(pn_style_global_load(&s->state_media,s->state_dir,&st)==PN_OK && st.background && *st.background_name){snprintf(reading_bg,PN_BACKGROUND_NAME_MAX,"%s",st.background_name);u->reading_bg=reading_bg;}
    }
    if(s->wallpaper_store_ok){
        pn_media_lease_t lease={0};
        if(pn_media_acquire(&s->wallpaper_media,PN_MEDIA_READ,&lease)==PN_OK){
            pn_lock_selection_t sel={0};
            if(pn_wallpaper_load(&s->wallpaper_store,&lease,&sel,NULL)==PN_OK && sel.mode==PN_LOCK_CUSTOM && *sel.source){snprintf(lock_wp,PN_WALLPAPER_PATH_MAX,"%s",sel.source);u->lock_wallpaper=lock_wp;}
            for(unsigned land=0;land<2;land++){
                if(pn_wallpaper_mask_load(&s->wallpaper_store,&lease,land!=0,&sel)==PN_OK && sel.mode==PN_LOCK_MASK){
                    char *path=lock_mk+land*PN_WALLPAPER_PATH_MAX;
                    snprintf(path,PN_WALLPAPER_PATH_MAX,"%s",sel.source);
                    if(land)u->lock_mask_landscape=path;else u->lock_mask=path;
                }
            }
            (void)pn_media_release(&s->wallpaper_media,&lease);
        }
    }
}
static void file_manager_mask_moved(library_t *s,const char *old_path,const char *new_path){
    pn_media_lease_t lease;
    if(s->wallpaper_store_ok && pn_media_acquire(&s->wallpaper_media,PN_MEDIA_WRITE,&lease)==PN_OK){
        (void)pn_wallpaper_mask_relocate(&s->wallpaper_store,&lease,old_path,new_path);
        (void)pn_media_release(&s->wallpaper_media,&lease);
        pn_wallpaper_mask_close(&s->lock_mask);
    }
}
static pn_status_t file_manager_refresh(library_t *s){
    if(!s->file_manager)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t st=pn_media_acquire(&s->media,PN_MEDIA_READ,&lease);
    if(st==PN_OK){
        if(s->file_manager->view==PN_FM_VIEW_ROOT)st=pn_file_manager_scan_roots(s->file_manager,&s->media,&lease);
        else if(s->file_manager->view==PN_FM_VIEW_MOVE)st=pn_file_manager_scan_move_targets(s->file_manager,&s->media,&lease);
        else if(s->file_manager->view==PN_FM_VIEW_EXT_BROWSE)st=pn_file_manager_scan_browse(s->file_manager,&s->media,&lease);
        else if(s->file_manager->view==PN_FM_VIEW_EXT_LIST)st=PN_OK;
        else if(s->file_manager->view==PN_FM_VIEW_LIST || s->file_manager->view==PN_FM_VIEW_ACTIONS){
            char *bufs=pn_alloc_tagged(s->pool,PN_MEM_UI,PN_FONT_REFERENCE_PATH_MAX*2u+PN_WALLPAPER_PATH_MAX*3u+PN_BACKGROUND_NAME_MAX);
            if(bufs){
                pn_fm_usage_t u;
                char *sf=bufs,*rf=sf+PN_FONT_REFERENCE_PATH_MAX,*lw=rf+PN_FONT_REFERENCE_PATH_MAX,*lm=lw+PN_WALLPAPER_PATH_MAX,*rb=lm+2u*PN_WALLPAPER_PATH_MAX;
                file_manager_usage(s,&u,sf,rf,lw,lm,rb);
                st=pn_file_manager_scan(s->file_manager,&s->media,&lease,&u);
                pn_free(bufs);
            }else st=pn_file_manager_scan(s->file_manager,&s->media,&lease,NULL);
        }
        (void)pn_media_release(&s->media,&lease);
    }
    if(st!=PN_OK && !*s->file_manager->notice)snprintf(s->file_manager->notice,sizeof s->file_manager->notice,"读取存储卡失败，请重试");
    return file_manager_paint(s);
}
static void file_manager_compat_after_delete(library_t *s,unsigned cat,const char *full_path,const char *name,const char *new_path){
    if(cat==PN_FM_CAT_BOOKS){
        pn_catalog_index_invalidate(&s->catalog_index);s->recent_loaded=false;s->favorites_valid=false;s->read_marks_valid=false;
        if(s->last_read_known && !strcmp(s->last_read.path,full_path))s->last_read_known=false;
        if(s->covers && s->covers->has_last && !strcmp(s->covers->last.path,full_path))s->covers->has_last=false;
    }else if(cat==PN_FM_CAT_FONTS && s->state_dir){
        pn_media_lease_t lease={0};
        if(pn_media_acquire(&s->state_media,PN_MEDIA_WRITE,&lease)==PN_OK){
            pn_journal_files_t jf;pn_journal_io_t io;pn_font_preferences_t fp;
            memset(&fp,0,sizeof fp);
            if(pn_font_preferences_system_files(&jf,&s->state_media,&lease,s->state_dir,&io)==PN_OK && pn_font_preferences_load(&io,s->pool,NULL,&fp)==PN_OK){
                bool ch=false;
                if(fp.primary.kind==PN_FONT_FILE && !strcmp(fp.primary.path,full_path)){memset(&fp.primary,0,sizeof fp.primary);ch=true;}
                if(fp.fallback.kind==PN_FONT_FILE && !strcmp(fp.fallback.path,full_path)){memset(&fp.fallback,0,sizeof fp.fallback);ch=true;}
                if(ch)(void)pn_font_preferences_save(&io,s->pool,NULL,&fp);
            }
            memset(&fp,0,sizeof fp);
            if(pn_font_preferences_files(&jf,&s->state_media,&lease,s->state_dir,NULL,&io)==PN_OK && pn_font_preferences_load(&io,s->pool,NULL,&fp)==PN_OK){
                bool ch=false;
                if(fp.primary.kind==PN_FONT_FILE && !strcmp(fp.primary.path,full_path)){memset(&fp.primary,0,sizeof fp.primary);ch=true;}
                if(fp.fallback.kind==PN_FONT_FILE && !strcmp(fp.fallback.path,full_path)){memset(&fp.fallback,0,sizeof fp.fallback);ch=true;}
                if(ch)(void)pn_font_preferences_save(&io,s->pool,NULL,&fp);
            }
            (void)pn_media_release(&s->state_media,&lease);
        }
    }else if(cat==PN_FM_CAT_WALLPAPERS || cat==PN_FM_CAT_BANNERS || cat==PN_FM_CAT_MASKS){
        if(name && *s->home_prefs.banner && !strcmp(s->home_prefs.banner,name)){
            s->home_prefs.banner[0]=0;
            if(s->state_dir){(void)pn_home_prefs_save_dir(&s->state_media,s->state_dir,&s->home_prefs);(void)pn_home_banner_cache_clear(&s->state_media,s->state_dir);}
            home_banner_release(s);
        }
        if(s->wallpaper_store_ok){
            pn_media_lease_t lease={0};
            if(pn_media_acquire(&s->wallpaper_media,PN_MEDIA_WRITE,&lease)==PN_OK){
                pn_lock_selection_t sel={0};
                if(pn_wallpaper_load(&s->wallpaper_store,&lease,&sel,NULL)==PN_OK && sel.mode==PN_LOCK_CUSTOM && !strcmp(sel.source,full_path)){pn_lock_selection_t def={.mode=PN_LOCK_DEFAULT};(void)pn_wallpaper_save(&s->wallpaper_store,&lease,&def,NULL);}
                (void)pn_wallpaper_mask_relocate(&s->wallpaper_store,&lease,full_path,new_path);
                pn_wallpaper_mask_close(&s->lock_mask);
                (void)pn_media_release(&s->wallpaper_media,&lease);
            }
        }
    }else if(cat==PN_FM_CAT_BACKGROUNDS && s->state_dir && name){
        pn_style_t st={0};
        if(pn_style_global_load(&s->state_media,s->state_dir,&st)==PN_OK && st.background && !strcmp(st.background_name,name)){
            st.background=0;st.background_name[0]=0;memset(&st.background_identity,0,sizeof st.background_identity);
            (void)pn_style_global_save(&s->state_media,s->state_dir,&st);
        }
    }else if(cat==PN_FM_CAT_COVERS){
        s->covers_dirty=true;
    }
}
static pn_status_t open_file_manager(library_t *s,const char *confirm_folder){
    file_manager_close(s);
    s->file_manager=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *s->file_manager);
    if(!s->file_manager)return PN_NO_MEMORY;
    storage_note(s);
    char root_dir[PN_SCAN_PATH_MAX]={0};
    const char *slash=s->directory?strrchr(s->directory,'/'):NULL;
    if(slash && slash>s->directory)snprintf(root_dir,sizeof root_dir,"%.*s",(int)(slash-s->directory),s->directory);
    else snprintf(root_dir,sizeof root_dir,"%s",s->directory?s->directory:".");
    snprintf(s->scan_mount,sizeof s->scan_mount,"%s",root_dir);
    if(s->state_dir)(void)pn_scan_dirs_load_all(&s->state_media,s->state_dir,&s->scan_dirs);
    pn_scan_dirs_set_active(&s->scan_dirs,s->scan_mount);
    pn_file_manager_init(s->file_manager,root_dir,s->storage);
    s->file_manager->scan_dirs=s->scan_dirs;
    pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_BOOKS,s->directory);
    pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_FONTS,s->font_dir);
    pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_WALLPAPERS,s->wallpaper_dir);
    char sibling[PN_FM_PATH_MAX]={0};
    if(slash && slash>s->directory){
        snprintf(sibling,sizeof sibling,"%.*s/backgrounds",(int)(slash-s->directory),s->directory);
        pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_BACKGROUNDS,sibling);
        snprintf(sibling,sizeof sibling,"%.*s/covers",(int)(slash-s->directory),s->directory);
        pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_COVERS,sibling);
        snprintf(sibling,sizeof sibling,"%.*s/banners",(int)(slash-s->directory),s->directory);
        pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_BANNERS,sibling);
        snprintf(sibling,sizeof sibling,"%.*s/masks",(int)(slash-s->directory),s->directory);
        pn_file_manager_set_dir(s->file_manager,PN_FM_CAT_MASKS,sibling);
    }
    if(confirm_folder && !pn_file_manager_confirm_folder(s->file_manager,confirm_folder)){
        file_manager_close(s);
        return PN_INVALID;
    }
    s->hub=false;s->files_open=true;
    if(confirm_folder){
        // 长按可在空闲轮询中成立。先呈现目标确认页，松手不能取消首帧。/ A hold may mature during idle polling. Present the requested confirmation before processing the release.
        pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);
        pn_status_t shown=file_manager_paint(s);
        pn_cancel_leave(&shield);
        if(shown!=PN_OK)file_manager_close(s);
        return shown;
    }
    return file_manager_refresh(s);
}
/* 传书一级页：模拟器没有无线传书，只显示原因，支持存储卡文件管理。/ Transfer root tab: the simulator has no wireless transfer, only shows the reason, and enables storage file management. */
static void file_manager_removed_book(void *ctx,const char *path){
    const char *name=strrchr(path,'/');
    file_manager_compat_after_delete(ctx,PN_FM_CAT_BOOKS,path,name?name+1:path,NULL);
}
static pn_transfer_hub_info_t hub_info(library_t *s){return (pn_transfer_hub_info_t){.storage_manage=s->directory && *s->directory,.storage=s->storage,.unavailable="PC 模拟器不提供无线传书"};}
static pn_status_t open_hub(library_t *s){
    system_font_ready(s);
    if(!s->font.impl){
        pn_text_source_t source=pn_font_builtin_source();
        pn_status_t ready=pn_font_open(&s->font,s->pool,&source,24);
        if(ready!=PN_OK)return ready;
    }
    s->font.interface_text=true;
    storage_note(s);pn_transfer_hub_info_t info=hub_info(s);
    pn_status_t status=pn_transfer_hub_render(&s->font,&s->frame,&info);s->painting_root=3;
    if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);
    s->painting_root=0;
    s->hub=status==PN_OK;printf("hub open status=%d\n",(int)status);return status;
}
static pn_status_t open_stats(library_t *s){
    if(!s->reading_stats.media && s->state_media.available)(void)pn_reading_stats_init(&s->reading_stats,&s->state_media,s->state_dir);
    if(s->reading_stats.media)(void)pn_reading_stats_load(&s->reading_stats);
    (void)recent_load(s);(void)read_marks_ensure(s);
    pn_stats_view_t view={0};
    uint64_t utc=0;bool dated=stats_clock(&utc);
    view.summary=pn_reading_stats_summary(&s->reading_stats,dated,utc);
    view.summary.known=view.summary.known && s->covers && s->covers->has_last && s->covers->last.identified && !memcmp(s->covers->last.expected.sha256,s->reading_stats.book.id.sha256,32);
    unsigned year,month,day,weekday;
    if(dated && pn_bookmark_lock_date((uint32_t)(utc/1000u),&year,&month,&day,&weekday)){
        view.summary.dated=true;view.summary.weekday=weekday;
        snprintf(view.date_label,sizeof view.date_label,"%u年%u月%u日 · 周%s",year,month,day,((const char *const[]){"一","二","三","四","五","六","日"})[weekday]);
    }
    if(s->covers && s->covers->has_last){
        if(*s->covers->display[PN_COVER_SLOT_LAST].title)snprintf(view.current_title,sizeof view.current_title,"%.127s",s->covers->display[PN_COVER_SLOT_LAST].title);
        else snprintf(view.current_title,sizeof view.current_title,"%.127s",s->covers->last.name);
    }
    view.recent=s->recent_loaded?s->recent:NULL;
    view.read_marks=s->read_marks_valid?s->read_marks:NULL;
    pn_w_font_scope_t scope={0};pn_status_t status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK)status=pn_stats_view_render(&view,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);
    s->stats_open=status==PN_OK;printf("stats_view open status=%d\n",(int)status);return status;
}
static pn_status_t render_excerpts(library_t *s){
    if(s->excerpts_ui.mode==PN_EXUI_CLOSED)return PN_EMPTY;
    pn_w_font_scope_t scope={0};pn_status_t status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK)status=pn_excerpts_ui_render(&s->excerpts_ui,&s->font,&s->frame);
    pn_w_font_scope_end(&scope);
    if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);
    return status;
}
static pn_status_t open_excerpts(library_t *s){
    (void)recent_load(s);
    if(!s->state_dir)return PN_UNSUPPORTED;
    pn_status_t status=pn_excerpts_ui_open(&s->excerpts_ui,s->pool,&s->state_media,s->state_dir,s->recent_loaded?s->recent:NULL);
    if(status==PN_OK)status=render_excerpts(s);
    printf("excerpts_ui open status=%d count=%zu\n",(int)status,pn_excerpts_ui_total_count(&s->excerpts_ui));
    return status;
}
static pn_status_t favorites_load(library_t *s){
    if(!s->state_dir)return PN_UNSUPPORTED;
    if(!s->favorites)s->favorites=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *s->favorites);
    if(!s->favorites)return PN_NO_MEMORY;
    pn_media_lease_t lease;pn_status_t status=pn_media_acquire(&s->state_media,PN_MEDIA_READ,&lease);if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;status=pn_favorites_files(&files,&s->state_media,&lease,s->state_dir,&io);
    if(status==PN_OK)status=pn_favorites_load(&io,s->pool,s->favorites);
    (void)pn_media_release(&s->state_media,&lease);if(status==PN_EMPTY){memset(s->favorites,0,sizeof *s->favorites);status=PN_OK;}return status;
}
static pn_status_t page(library_t *s,bool previous,bool first){
    s->open_failed=false;
    s->spine_seed=(uint32_t)SDL_GetPerformanceCounter();
    if(s->home)s->entertainment=0;
    if(pn_ui_landscape() && s->entertainment){s->entertainment=0;s->fav_mode=false;s->recent_mode=false;*s->query=0;s->selected=-1;first=true;}
    if(s->entertainment){
        pn_cover_work_abort(&s->cover_work);s->covers_dirty=false;s->covers_inactive=true;s->selected=-1;
        pn_status_t status=draw(s);printf("entertainment page=%u status=%d used=%zu peak=%zu\n",s->entertainment,(int)status,s->pool->used,s->pool->peak);return status;
    }
    if(!s->home && s->fav_mode){pn_status_t status=favorites_load(s);if(status!=PN_OK)return status;
        size_t per=shelf_per_page(s),start=first?0:previous?(s->fav_start>=per?s->fav_start-per:0):s->fav_start+per;
        if(start>=s->favorites->count && start)return PN_EMPTY;
        status=pn_catalog_favorites_page(s->favorites,start,per,s->page);if(status==PN_OK){s->fav_start=start;s->selected=s->page->count?0:-1;covers_reset(s);status=draw(s);printf("favorites_page start=%zu count=%zu\n",start,s->page->count);}return status;
    }
    if(s->home || s->recent_mode){
        if(!first && s->home && ((!pn_ui_landscape() && s->home_prefs.recent_style!=PN_HOME_RECENT_SPINES) || (previous?!s->page->index:!s->page->more)))return PN_EMPTY;
        pn_status_t status=recent_load(s);if(status!=PN_OK)return status;
        size_t per=shelf_per_page(s);size_t start=first?0:previous?(s->recent_start>=per?s->recent_start-per:0):s->recent_start+per;
        if(start>=s->recent->count && start)return PN_EMPTY;
        status=pn_catalog_recent_page_n(s->recent,start,per,s->page);if(status==PN_OK){s->recent_start=start;s->selected=s->page->count?0:-1;covers_reset(s);status=draw(s);printf("recent_page start=%zu count=%zu\n",start,s->page->count);}return status;
    }
    if(!first && (!s->page->count || (!previous && !s->page->more)))return PN_EMPTY;
    pn_catalog_page_t *next=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *next);if(!next)return PN_NO_MEMORY;
    if(s->shelf_sort==PN_SHELF_SORT_RECENT)(void)recent_load(s);
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(&s->media,PN_MEDIA_READ,&lease);
    if(status==PN_OK){
        (void)pn_catalog_list_book_folders(&s->media,&lease,s->directory,s->shelf_folders,PN_CATALOG_FOLDER_MAX,&s->shelf_folder_count);
        if(s->shelf_folder_index>s->shelf_folder_count)s->shelf_folder_index=0;
    }
    const char *scan_dir=(s->shelf_folder_index>0 && s->shelf_folder_index<=s->shelf_folder_count)?s->shelf_folders[s->shelf_folder_index-1u].path:s->directory;
    bool multi_or_filtered=s->shelf_folder_count>0 || s->shelf_folder_index>0;
    const char *cursor=first?"":s->page->items[previous?0:s->page->count-1].name;
    if(status==PN_OK && ((s->shelf_sort!=PN_SHELF_SORT_NAME && !s->jump) || (multi_or_filtered && !s->jump))){
        const pn_catalog_item_t *sort_cursor=first?NULL:&s->page->items[previous?0:s->page->count-1];
        status=pn_catalog_page_sorted_n(&s->media,&lease,scan_dir,*s->query?s->query:NULL,s->shelf_sort,s->recent,sort_cursor,previous,shelf_per_page(s),next);
        (void)pn_media_release(&s->media,&lease);
    }else if(status==PN_OK){
        pn_catalog_index_stats_t before,after;pn_catalog_index_stats(&s->catalog_index,&before);
        status=multi_or_filtered?PN_EMPTY:pn_catalog_index_page(&s->catalog_index,&lease,cursor,previous,s->jump,*s->query?s->query:NULL,shelf_per_page(s),next);
        pn_catalog_index_stats(&s->catalog_index,&after);if(timing_on() && status==PN_OK)fprintf(stderr,"timing catalog index hit records=%llu total=%zu\n",(unsigned long long)(after.records_read-before.records_read),next->total);
        if(status==PN_EMPTY)status=*s->query?(previous?pn_catalog_search_page_before_n(&s->media,&lease,scan_dir,s->query,cursor,shelf_per_page(s),next):pn_catalog_search_page_n(&s->media,&lease,scan_dir,s->query,cursor,shelf_per_page(s),next)):s->jump?pn_catalog_page_from_n(&s->media,&lease,scan_dir,s->jump,shelf_per_page(s),next):previous?pn_catalog_page_before_n(&s->media,&lease,scan_dir,cursor,shelf_per_page(s),next):pn_catalog_page_n(&s->media,&lease,scan_dir,cursor,shelf_per_page(s),next);
        s->jump=0;
        (void)pn_media_release(&s->media,&lease);
    }
    if(status==PN_OK && (first || next->count)){*s->page=*next;s->selected=next->count?0:-1;covers_reset(s);status=draw(s);
        if(status==PN_OK)printf("library_page first=%s count=%zu\n",next->count?next->items[0].name:"",next->count);
    }else if(status==PN_OK)status=PN_EMPTY;
    pn_free(next);return status;
}
/// 保存成功的游戏退出只提交一次娱乐目标帧，清屏意图由端口消费。/ A saved game exit submits the Entertainment destination once; its port consumes the clear intent.
static pn_status_t game_return_to_entertainment(library_t *s){
    s->entertainment=1;s->home=false;s->game_exit_clean_pending=true;return page(s,false,true);
}
/// 复用已验证封面，不因开场反馈重新解析书籍。/ Reuse verified covers without reparsing books for opening feedback.
static pn_status_t opening_paint(library_t *s,pn_font_t *font,pn_frame_t *frame,const pn_catalog_item_t *book,const char *note){
    pn_status_t status=pn_opening_view_resolve(&s->opening_view,s->pool,&s->media,s->cover_dir,book,s->covers_inactive?NULL:s->covers);
    return status==PN_OK?pn_reader_opening_render(font,frame,book->name,s->opening_view.preview,note):status;
}
static void opening_loading(library_t *s,const pn_catalog_item_t *book){
    uint8_t *pixels=pn_alloc_optional(s->pool,PN_MEM_FRAME,415872);pn_frame_t frame;pn_font_t font={0};pn_text_source_t source=pn_font_builtin_source();char detail[128];snprintf(detail,sizeof detail,"已建立 %u 页 · 中间键取消",s->opening_index.pages);
    pn_status_t shown=pn_frame_bind(&frame,pixels,415872,pn_ui_width(),pn_ui_height())?pn_font_open(&font,s->pool,&source,28):PN_NO_MEMORY;
    if(shown==PN_OK)shown=opening_paint(s,&font,&frame,book,s->index_gate?detail:NULL);
    if(shown==PN_OK)(void)present(s,&frame,PN_REFRESH_GL16);
    pn_font_close(&font);pn_free(pixels);
}
static pn_status_t finish_open(library_t *s,const pn_catalog_item_t *book,uint64_t now,pn_status_t status){
    fprintf(stderr,"library_open prepare name=%s status=%d pool=%zu/%zu\n",book->name,(int)status,s->pool->used,s->pool->limit);
    if(status==PN_OK && !s->index_finishing && s->fallback_path)status=s->epub.impl?pn_epub_app_fallback_font(&s->epub,s->fallback_path):pn_reader_app_fallback_font(&s->reader,s->fallback_path);
    if(status==PN_OK && book->identified && !pn_epub_app_provisional(&s->epub)){pn_book_id_t actual;status=s->epub.impl?pn_epub_app_identity(&s->epub,&actual):pn_reader_app_identity(&s->reader,&actual);if(status==PN_OK && memcmp(actual.sha256,book->expected.sha256,32))status=PN_STALE_JOB;printf("recent_identity status=%d\n",(int)status);}
    if(status==PN_OK && !s->index_wait && !s->pending_highlight_jump_id && s->epub.impl && pn_epub_app_restore_pending(&s->epub)){
        if(!s->opening_feedback_shown && pn_epub_app_verify_pending(&s->epub)){s->opening_feedback_shown=true;opening_loading(s,book);}
        pn_status_t restored=pn_epub_app_prepare_resume_unshown(&s->epub);
        if(restored!=PN_OK && restored!=PN_EMPTY)status=restored;
        else if(restored==PN_EMPTY && !s->opening_feedback_shown){s->opening_feedback_shown=true;opening_loading(s,book);}
    }
    if(status==PN_OK && !s->index_finishing && s->index_wait && (s->epub.impl?pn_epub_app_index_pending(&s->epub):pn_reader_app_index_pending(&s->reader))){
        s->opening_index=(pn_book_index_state_t){0};pn_status_t built=s->epub.impl?pn_epub_app_index_step(&s->epub,&s->opening_index):pn_reader_app_index_step(&s->reader,&s->opening_index);
        if(built==PN_CANCELLED || built==PN_STALE_MEDIA)status=built;
        if(built==PN_BUSY){
            if(!s->opening_book){s->opening_book=pn_alloc_tagged(s->pool,PN_MEM_DOCUMENT,sizeof *s->opening_book);if(!s->opening_book)status=PN_NO_MEMORY;else *s->opening_book=*book;}
            if(s->opening_book){s->index_gate=true;s->async.defer_ack=true;opening_loading(s,s->opening_book);s->index_progress_at=SDL_GetTicks64();printf("book_index wait begin\n");return PN_BUSY;}
        }
    }
    if(status==PN_OK){
        if(s->pending_highlight_jump_id){
            uint64_t hl_id=s->pending_highlight_jump_id;s->pending_highlight_jump_id=0;
            pn_status_t hs=s->epub.impl?pn_epub_app_highlight_jump(&s->epub,hl_id,now,present,s)
                                       :pn_reader_app_highlight_jump(&s->reader,hl_id,now,present,s);
            if(hs!=PN_OK){
                fprintf(stderr,"library_open highlight_jump id=%llu failed status=%d; falling back\n",(unsigned long long)hl_id,(int)hs);
                status=active_step(s,PN_APP_OPEN,now,present,s);
            }
        }else status=active_step(s,PN_APP_OPEN,now,present,s);
    }
    if(s->open_measure_us){uint64_t end=pn_profile_time();pn_profile_observe(s->pool,"sim.open.request",status,end-s->open_measure_us,NULL);s->open_measure_us=0;}
    fprintf(stderr,"library_open first-page name=%s status=%d\n",book->name,(int)status);
    if(status==PN_OK)release_covers(s);
    else{s->covers_inactive=false;s->shelf_draw_valid=false;}
    if(status==PN_OK){pn_txt_progress_t progress;s->last_read=*book;
        s->last_read.identified=(s->epub.impl?pn_epub_app_identity(&s->epub,&s->last_read.expected):pn_reader_app_identity(&s->reader,&s->last_read.expected))==PN_OK;s->last_read_known=s->last_read.identified;
        printf("library_open name=%s\n",book->name);
        if(s->epub.impl){pn_epub_progress_t location;if(pn_epub_app_progress(&s->epub,&location)==PN_OK)printf("epub_library_position path=%s element=%llu run=%u offset=%llu\n",location.location.path,(unsigned long long)location.location.position.element,location.location.position.run,(unsigned long long)location.location.position.offset);}
        else if(pn_reader_app_progress(&s->reader,&progress)==PN_OK)printf("library_position offset=%llu\n",(unsigned long long)progress.source_offset);
    }
    else if(reading(s)){s->open_failed=status!=PN_CANCELLED;pn_status_t closed=active_close(s,now);if(closed==PN_OK && status!=PN_CANCELLED){(void)draw(s);printf("shelf_open_failed status=%d notice=1\n",(int)status);}}
    else{s->open_failed=status!=PN_CANCELLED;if(status!=PN_CANCELLED){(void)draw(s);printf("shelf_open_failed status=%d notice=1\n",(int)status);}}
    return status;
}
static pn_status_t open_item_impl(library_t *s,const pn_catalog_item_t *book,uint64_t now){
    (void)pn_frame_drain(&s->draw_bank);
    pn_cover_work_abort(&s->cover_work);
    if(book->format!=PN_BOOK_TXT && !pn_book_is_archive(book->format)){pn_sdl_async_title(&s->async,PN_BRAND_NAME " - 此格式尚未接入");return PN_EMPTY;}
    pn_status_t status;
    // 进入阅读后不再使用书架备份，先释放，给首章图片留出解码预算。/ The shelf backup is unused after entering reading; release it before decoding first-section images.
    status=pn_opening_view_resolve_resident(&s->opening_view,s->pool,book,s->covers);
    if(status!=PN_OK)return status;
    if(s->opening_view.lookup_status==PN_EMPTY)pn_opening_view_close(&s->opening_view);
    pn_wallpaper_mask_close(&s->lock_mask);
    s->covers_inactive=true;s->shelf_draw_valid=false;
    s->open_failed=false;pn_free(s->page_px);s->page_px=NULL;
    if(s->font.impl && s->frame.pixels && pn_hot_session_source_selected(&s->hot,&s->media,book->path,book->format,book->identified?&book->expected:NULL,1,now)){
        s->opening_feedback_shown=true;
        status=opening_paint(s,&s->font,&s->frame,book,NULL);if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);if(status==PN_CANCELLED)return status;
        s->opening_book=pn_alloc_tagged(s->pool,PN_MEM_DOCUMENT,sizeof *s->opening_book);if(!s->opening_book)return PN_NO_MEMORY;*s->opening_book=*book;
        status=pn_hot_session_take_opening(&s->hot,&s->media,book->path,book->identified?&book->expected:NULL,1,now,&s->foreground_open);
        if(status==PN_OK){pn_font_close(&s->font);pn_free(s->frame.pixels);s->frame.pixels=NULL;return PN_BUSY;}
        pn_free(s->opening_book);s->opening_book=NULL;
    }
    status=pn_hot_session_take_prepared(&s->hot,&s->media,book->path,book->format,book->identified?&book->expected:NULL,1,now,&s->reader,&s->epub);
    if(status==PN_OK){if(s->epub.impl){pn_font_close(&s->font);pn_free(s->frame.pixels);s->frame.pixels=NULL;}printf("library_prepared take=%zu name=%s\n",s->hot.takes,book->name);goto first_page;}
    if(status==PN_CANCELLED)return status;
    status=(s->index_wait || s->pending_highlight_jump_id)?PN_EMPTY:pn_hot_session_resume(&s->hot,&s->media,book->path,book->format,book->identified?&book->expected:NULL,1,now,&s->reader,&s->epub,present,s);
    if(status==PN_OK){s->last_read=*book;s->last_read.identified=(s->epub.impl?pn_epub_app_identity(&s->epub,&s->last_read.expected):pn_reader_app_identity(&s->reader,&s->last_read.expected))==PN_OK;s->last_read_known=s->last_read.identified;printf("library_hot hit=%zu name=%s\n",s->hot.hits,book->name);if(book->identified)printf("recent_identity status=0\n");printf("library_open name=%s\n",book->name);
        if(s->epub.impl){pn_epub_progress_t location;if(pn_epub_app_progress(&s->epub,&location)==PN_OK)printf("epub_library_position path=%s element=%llu run=%u offset=%llu\n",location.location.path,(unsigned long long)location.location.position.element,location.location.position.run,(unsigned long long)location.location.position.offset);}
        else{pn_txt_progress_t progress;if(pn_reader_app_progress(&s->reader,&progress)==PN_OK)printf("library_position offset=%llu\n",(unsigned long long)progress.source_offset);}
        return PN_OK;}
    if(status!=PN_EMPTY && status!=PN_STALE_JOB && status!=PN_STALE_MEDIA)return status;
    status=pn_hot_session_drop_for_switch(&s->hot);if(status!=PN_OK)return status;
    if(!pn_book_is_archive(book->format) && pn_reader_loading_needed(book->format==PN_BOOK_TXT,book->size) && s->font.impl && s->frame.pixels){status=opening_paint(s,&s->font,&s->frame,book,NULL);if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);if(status==PN_CANCELLED)return status;}
    if(pn_book_is_archive(book->format)){
        s->opening_book=pn_alloc_tagged(s->pool,PN_MEM_DOCUMENT,sizeof *s->opening_book);if(!s->opening_book)return PN_NO_MEMORY;*s->opening_book=*book;
        pn_font_close(&s->font);pn_free(s->frame.pixels);s->frame.pixels=NULL;
        status=book->identified && book->size>=64u*1024u*1024u && pn_epub_saved_identity(s->state_dir,&book->expected)?
            pn_epub_app_open_job_begin_trusted(&s->foreground_open,s->pool,&s->media,book->path,s->font_path,s->state_dir,PN_STYLE_DEFAULT_PIXELS,now,&book->expected,book->size):
            pn_epub_app_open_job_begin(&s->foreground_open,s->pool,&s->media,book->path,s->font_path,s->state_dir,PN_STYLE_DEFAULT_PIXELS,now);
        if(status==PN_OK && !s->pending_highlight_jump_id)pn_epub_app_defer_identity(&s->foreground_open);
        if(status==PN_OK){if(pn_epub_app_open_job_feedback_due(&s->foreground_open)){s->opening_feedback_shown=true;opening_loading(s,s->opening_book);}return PN_BUSY;}
        (void)opening_abort(s);
    }
    else status=pn_reader_app_open_on_media(&s->reader,s->pool,&s->media,book->path,s->font_path,s->state_dir,PN_STYLE_DEFAULT_PIXELS,now);
first_page:
    return finish_open(s,book,now,status);
}
static pn_status_t open_item(library_t *s,const pn_catalog_item_t *book,uint64_t now){
    if((s->foreground_open.impl || s->index_gate))return PN_BUSY;
    pn_catalog_item_t selected=*book;book=&selected;
    pn_opening_view_close(&s->opening_view);
    s->opening_feedback_shown=false;
    s->open_measure_us=pn_profile_time();
    pn_async_block_controls(&s->async.input,true);pn_sdl_async_title(&s->async,PN_BRAND_NAME " - 正在打开书籍");
    s->async.context=18;pn_async_set_view(&s->async.input,18u|(s->async.revision<<16),false);
    printf("opening begin name=%s\n",book->name);pn_status_t status=open_item_impl(s,book,now);
    if(status==PN_BUSY && (s->foreground_open.impl || s->index_gate)){s->async.defer_ack=true;return status;}
    if(status==PN_OK)release_covers(s);
    else s->covers_inactive=false;
    pn_opening_view_close(&s->opening_view);
    pn_async_block_controls(&s->async.input,false);pn_sdl_async_title(&s->async,PN_BRAND_NAME);
    if(s->open_measure_us){uint64_t end=pn_profile_time();pn_profile_observe(s->pool,"sim.open.request",status,end-s->open_measure_us,NULL);s->open_measure_us=0;}
    printf("opening end status=%d\n",(int)status);return status;
}
static void tick_opening(library_t *s,uint64_t now){
    if(s->index_gate){
        pn_book_index_state_t progress=s->opening_index;pn_status_t built;unsigned steps=0;uint64_t began=SDL_GetTicks64();
        do{built=s->epub.impl?pn_epub_app_index_step(&s->epub,&progress):pn_reader_app_index_step(&s->reader,&progress);}while(built==PN_BUSY && ++steps<PN_BOOK_INDEX_STEP_MAX && SDL_GetTicks64()-began<8);
        if(built==PN_BUSY || built==PN_CANCELLED){if(progress.pages/PN_BOOK_INDEX_BATCH_PAGES!=s->opening_index.pages/PN_BOOK_INDEX_BATCH_PAGES && now>=s->index_progress_at && now-s->index_progress_at>=2000){s->opening_index=progress;s->index_progress_at=now;opening_loading(s,s->opening_book);}return;}
        s->index_gate=false;s->index_finishing=true;pn_catalog_item_t *book=s->opening_book;s->opening_book=NULL;
        profile_index_flush();printf("book_index wait end status=%d pages=%u\n",built,progress.pages);(void)finish_open(s,book,now,built==PN_STALE_MEDIA?built:PN_OK);pn_free(book);s->index_finishing=false;
        pn_opening_view_close(&s->opening_view);s->async.defer_ack=false;pn_async_block_controls(&s->async.input,false);pn_sdl_async_title(&s->async,PN_BRAND_NAME);return;
    }

    pn_status_t status=pn_epub_app_open_job_advance(&s->foreground_open,&s->epub);
    if(status==PN_BUSY || (status==PN_CANCELLED && pn_epub_app_open_job_pending(&s->foreground_open))){
        if(status==PN_BUSY && !s->opening_feedback_shown && pn_epub_app_open_job_feedback_due(&s->foreground_open)){s->opening_feedback_shown=true;opening_loading(s,s->opening_book);}
        return;
    }
    pn_catalog_item_t *book=s->opening_book;s->opening_book=NULL;
    if((s->foreground_open.impl || s->index_gate))(void)pn_epub_app_open_job_close(&s->foreground_open);
    (void)finish_open(s,book,now,status);pn_free(book);
    if(!s->index_gate){pn_opening_view_close(&s->opening_view);s->async.defer_ack=false;pn_async_block_controls(&s->async.input,false);pn_sdl_async_title(&s->async,PN_BRAND_NAME);printf("opening end status=%d\n",(int)status);}
}
static pn_status_t layout_event(library_t *s,int command,uint64_t now){
    pn_status_t status=pn_style_ui_event(&s->styles,command,now,present,s);
    style_report(&s->styles,command,status);
    if(status!=PN_OK || !s->styles.profile_reload)return status;
    status=active_close(s,now);
    if(status!=PN_OK)return status;
    pn_style_ui_close(&s->styles);
    return open_item(s,&s->last_read,now);
}
static pn_status_t open_book(library_t *s,int selected,uint64_t now){
    if(selected<0 || (size_t)selected>=s->page->count)return PN_EMPTY;
    return open_item(s,&s->page->items[selected],now);
}
/* 继续阅读：直接打开最近一本，不改变书架的全部/最近模式。/ Continue reading: open the latest book directly without changing the shelf's All/Recent mode. */
static pn_status_t continue_book(library_t *s,uint64_t now){
    if(recent_load(s)!=PN_OK || !s->recent->count)return PN_EMPTY;
    pn_catalog_page_t *tmp=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *tmp);if(!tmp)return PN_NO_MEMORY;
    pn_status_t status=pn_catalog_recent_page(s->recent,0,tmp);
    if(status==PN_OK && tmp->count)status=open_item(s,&tmp->items[0],now);else if(status==PN_OK)status=PN_EMPTY;
    pn_free(tmp);return status;
}
/// 原书/字体准备在首页安静且封面全部完成后进行，CLI额外补字仍走原显式配置。/ Prepare book/fonts only on a quiet Home after all covers finish; an extra CLI fallback retains explicit configuration.
static void prepare_continue(library_t *s,uint64_t now,uint64_t activity){
    if(!s->home || !s->shelf_draw_valid || !s->covers || !s->covers->has_last || !s->covers->last.identified || (s->covers->last.format!=PN_BOOK_TXT && !pn_book_is_archive(s->covers->last.format)) || s->fallback_path || now<activity || now-activity<1500 || pn_cover_work_pending(&s->cover_work) || pn_shelf_covers_pending(s->covers,s->page))return;
    if(pn_hot_session_source_pending(&s->hot)){pn_status_t status=pn_hot_session_source_step(&s->hot,now);if(status!=PN_BUSY && status!=PN_EMPTY)printf("book_prepare status=%d ready=%d preparations=%zu\n",(int)status,s->hot.prepared,s->hot.preparations);return;}
    if(pn_hot_session_layout_pending(&s->hot)){pn_status_t laid=pn_hot_session_layout(&s->hot,now);printf("book_layout status=%d\n",(int)laid);return;}
    if(pn_hot_session_paint_pending(&s->hot)){
        pn_status_t painted=pn_hot_session_paint(&s->hot,now,8);if(!pn_hot_session_paint_pending(&s->hot))printf("book_paint status=%d\n",(int)painted);return;
    }
    pn_status_t status=pn_hot_session_prepare_step(&s->hot,s->pool,&s->media,&s->covers->last,s->font_path,s->state_dir,PN_STYLE_DEFAULT_PIXELS,1,now,activity);
    if(status!=PN_EMPTY && status!=PN_BUSY)printf("book_prepare status=%d ready=%d preparations=%zu\n",(int)status,s->hot.prepared,s->hot.preparations);
}
/* 工具栏中当前书不能用的入口：TXT没有目录，搜索尚未实现。/ Entries unavailable for the current book: TXT has no TOC and search is not implemented. */
static unsigned toolbar_unavailable(library_t *s){return s->epub.impl?0u:1u;}
/* 在上一帧页面上叠加工具栏与顶部阅读信息条并呈现。/ Overlay the toolbar and top reading info bar on the last page frame and present it. */
static pn_status_t toolbar_show_ex(library_t *s,const char *notice,bool bookmarked){
    if(!reading(s) || !s->page_px)return PN_EMPTY;
    pn_frame_t frame;if(!pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))return PN_INVALID;
    pn_font_t ui={0};pn_text_source_t builtin=pn_font_builtin_source();pn_status_t status=pn_font_open(&ui,s->pool,&builtin,34);
    ui.interface_text=true;
    pn_w_font_scope_t scope={0};if(status==PN_OK)status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK){
        char title_buf[128]={0};const char *src=s->last_read_known?s->last_read.name:"";
        if(s->covers && s->covers->has_last && s->last_read_known && !strcmp(s->covers->last.path,s->last_read.path) && *s->covers->display[PN_COVER_SLOT_LAST].title)src=s->covers->display[PN_COVER_SLOT_LAST].title;
        pn_reader_toolbar_title(title_buf,src);
        char *dot=strrchr(title_buf,'.');if(dot && (!strcasecmp(dot,".txt") || !strcasecmp(dot,".epub")))*dot=0;
        unsigned basis=0;size_t sec=0,cnt=0;
        bool has_pct=s->epub.impl?(pn_epub_app_percent(&s->epub,&basis,&sec,&cnt)==PN_OK):(pn_reader_app_percent(&s->reader,&basis)==PN_OK);
        char ble_label[64];
        pn_bt_toolbar_label(&s->ble.sm,ble_label,sizeof ble_label);
        pn_toolbar_top_t top={.comic=pn_epub_app_comic_action(&s->epub),.title=title_buf,.basis=has_pct?(int)basis:-1,.bookmarked=bookmarked,
                              .quick_bookmark=true,.ble_status=s->ble.dev_count?ble_label:NULL,
                              .shake_status=pn_reader_toolbar_shake_status(&s->gestures)};
        s->toolbar=true;
        status=pn_reader_toolbar_present_ex(s->pool,&ui,&frame,toolbar_unavailable(s),notice,&top,present,s);
        if(status!=PN_OK)s->toolbar=false;
    }
    pn_w_font_scope_end(&scope);pn_font_close(&ui);
    printf("toolbar open status=%d\n",(int)status);return status;
}
static pn_status_t toolbar_show(library_t *s){return toolbar_show_ex(s,NULL,false);}
/* 关闭工具栏：恢复原页面；refresh为真时按强刷重画。/ Close the toolbar and restore the page; a full refresh repaint when refresh is true. */
static pn_status_t toolbar_close(library_t *s,bool refresh){
    s->toolbar=false;pn_footnote_ui_close(&s->footnote_ui);s->lp_menu.active=false;s->lp_menu_pointer=false;s->lp_menu.active=false;s->lp_menu_pointer=false;
    if(!s->page_px)return PN_EMPTY;
    pn_frame_t frame;if(!pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))return PN_INVALID;
    pn_status_t status=present_raw(s,&frame);if(status==PN_OK && refresh){pn_reader_app_refresh_reset(&s->reader);pn_epub_app_refresh_reset(&s->epub);}
    printf("toolbar close refresh=%d status=%d\n",(int)refresh,(int)status);return status;
}
static pn_status_t return_to_shelf(library_t *s,uint64_t now){
    (void)pn_frame_drain(&s->draw_bank);
    stats_flush(s);
    bookmark_lock_capture(s);
    // 与设备一致，退出首帧合并已验证RAM预览；后台日志提交不授予额外来源信任。/ Match the device by merging a verified RAM preview for the exit frame; deferred journal commits grant no extra source trust.
    pn_recent_item_t preview;bool has_preview=s->recent_loaded && s->recent &&
        (s->epub.impl?pn_epub_app_recent_item(&s->epub,&preview):pn_reader_app_recent_item(&s->reader,&preview))==PN_OK;
    pn_status_t status=PN_EMPTY;
    if(reading(s) && s->last_read_known && !s->toolbar && !pn_epub_app_provisional(&s->epub) && !s->toc.active && !s->fonts.active && !s->styles.active && !s->jumpui.active && s->bookmarks.mode==PN_BUI_CLOSED && s->dict_ui.mode==PN_DUI_CLOSED && !s->footnote_ui.active && !s->lp_menu.active)
        status=pn_hot_session_park(&s->hot,s->pool,&s->media,s->last_read.path,1,now,&s->reader,&s->epub);
    if(status==PN_EMPTY || status==PN_BUSY)status=active_close(s,now);
    s->recent_loaded=status==PN_OK && has_preview && pn_recent_preview(s->recent,&preview,NULL)==PN_OK;
    if(timing_on())printf("scene_return used=%zu live=%zu errors=%u\n",s->pool->used,s->pool->live,s->scene_errors);
    printf("library_hot park=%zu retained=%d status=%d\n",s->hot.parks,s->hot.media!=NULL,(int)status);
    if(status==PN_OK){pn_toc_ui_close(&s->toc);pn_bookmark_ui_cancel(&s->bookmarks);pn_dict_ui_close(&s->dict_ui);s->dict_pointer=false;pn_footnote_ui_close(&s->footnote_ui);s->lp_menu.active=false;s->lp_menu_pointer=false;pn_style_ui_close(&s->styles);pn_jump_ui_close(&s->jumpui);pn_font_ui_close(&s->fonts);pn_sdl_async_text(&s->async,false);if(s->home)status=page(s,false,true);else{covers_reset(s);status=draw(s);}printf("library_return status=%d\n",(int)status);}return status;
}
/// 打开离线词典界面：解析书库同级 dicts 目录，长按自动提取候选词，工具栏入口进入手动查词。
/// Open offline dictionary UI using sibling dicts dir; long-press extracts candidates, toolbar enters manual search.
static pn_status_t dict_open_selection(library_t *s,int x,int y,bool open_search,const pn_highlight_t *selection){
    s->dict_pointer=false;
    char ddir[1024]={0};
    if(!sibling_image_dir(s->directory,"dicts",ddir,sizeof ddir) && s->wallpaper_dir)
        (void)sibling_image_dir(s->wallpaper_dir,"dicts",ddir,sizeof ddir);
    char cands[PN_DICT_UI_CAND_MAX][PN_DICT_WORD_MAX];
    size_t count=0;
    if(selection && *selection->text){snprintf(cands[0],sizeof cands[0],"%s",selection->text);count=1;}
    else if(!open_search){
        pn_status_t ws=s->epub.impl?pn_epub_app_word_at(&s->epub,x,y,cands,PN_DICT_UI_CAND_MAX,&count):pn_reader_app_word_at(&s->reader,x,y,cands,PN_DICT_UI_CAND_MAX,&count);
        if(ws!=PN_OK)count=0;
    }
    pn_frame_t page_frame={0};
    pn_dict_ui_options_t opt={
        .selection=selection,.anchor_x=open_search?0:x,
        .anchor_y=open_search?0:y,
        .page_frame=(s->page_px && pn_frame_bind(&page_frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))?&page_frame:NULL,
        .pref_media=(s->state_dir && *s->state_dir)?&s->state_media:NULL,
        .pref_dir=(s->state_dir && *s->state_dir)?s->state_dir:NULL
    };
    pn_status_t status=pn_dict_ui_open_ex(&s->dict_ui,s->pool,s->epub.impl?NULL:&s->reader,s->epub.impl?&s->epub:NULL,ddir,(const char (*)[PN_DICT_WORD_MAX])cands,count,open_search || count==0,&opt,present,s);
    printf("dict_ui open status=%d mode=%d dicts=%zu selected=%zu cands=%zu\n",(int)status,(int)s->dict_ui.mode,pn_dict_ui_dict_count(&s->dict_ui),pn_dict_ui_selected_dict(&s->dict_ui),count);
    return status;
}
static pn_status_t dict_open_at(library_t *s,int x,int y,bool open_search){return dict_open_selection(s,x,y,open_search,NULL);}
/// 在已显示阅读页上局部叠加呈现 EPUB 脚注弹窗。/ Overlay and present the active EPUB footnote popup on top of the current reading page.
static pn_status_t footnote_present(library_t *s){
    if(!s->footnote_ui.active || !reading(s) || !s->page_px)return PN_EMPTY;
    pn_frame_t frame;if(!pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))return PN_INVALID;
    pn_font_t ui={0};pn_text_source_t builtin=pn_font_builtin_source();pn_status_t status=pn_font_open(&ui,s->pool,&builtin,30);
    pn_w_font_scope_t scope={0};if(status==PN_OK)status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK)status=pn_footnote_ui_present(&s->footnote_ui,s->pool,&ui,&frame,present,s);
    pn_w_font_scope_end(&scope);pn_font_close(&ui);
    return status;
}
static pn_status_t footnote_close(library_t *s,bool repaint){
    if(!s->footnote_ui.active)return PN_EMPTY;
    pn_footnote_ui_close(&s->footnote_ui);
    if(!repaint || !s->page_px)return PN_OK;
    pn_frame_t frame;if(!pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))return PN_INVALID;
    pn_status_t status=present_raw(s,&frame);
    printf("footnote_ui close status=%d\n",(int)status);return status;
}
static bool footnote_open_at(library_t *s,int x,int y){
    if(!s->epub.impl || !s->page_px)return false;
    char *buf=pn_alloc_tagged(s->pool,PN_MEM_UI,PN_FOOTNOTE_TEXT_MAX);
    if(!buf)return false;
    pn_epub_footnote_t meta={0};size_t len=0;
    pn_status_t status=pn_epub_app_footnote_at(&s->epub,x,y,&meta,buf,PN_FOOTNOTE_TEXT_MAX,&len);
    if(status==PN_OK)status=pn_footnote_ui_open(&s->footnote_ui,s->pool,&meta,buf,len);
    pn_free(buf);
    if(status!=PN_OK)return false;
    status=footnote_present(s);
    if(status!=PN_OK){pn_footnote_ui_close(&s->footnote_ui);return false;}
    printf("footnote_ui open label=%s pages=%zu can_jump=%d\n",meta.label,pn_footnote_ui_page_count(&s->footnote_ui),(int)meta.can_jump);
    return true;
}
static pn_status_t footnote_jump(library_t *s,uint64_t now){
    const pn_epub_footnote_t *src=pn_footnote_ui_meta(&s->footnote_ui);
    if(!src || !s->epub.impl)return footnote_close(s,true);
    pn_epub_footnote_t meta=*src;
    pn_footnote_ui_close(&s->footnote_ui);
    pn_status_t status=pn_epub_app_footnote_jump(&s->epub,&meta,now,present,s);
    printf("footnote_ui jump path=%s frag=%s status=%d\n",meta.path,meta.fragment,(int)status);
    if(status!=PN_OK && s->page_px){pn_frame_t frame;if(pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))(void)present_raw(s,&frame);}
    return status;
}
static pn_status_t lp_menu_present(library_t *s){
    if(!s->lp_menu.active || !reading(s) || !s->page_px)return PN_EMPTY;
    uint8_t *pixels=pn_alloc_tagged(s->pool,PN_MEM_FRAME,342u*1216u);pn_frame_t frame;
    if(!pixels || !pn_frame_bind(&frame,pixels,342u*1216u,pn_ui_width(),pn_ui_height())){pn_free(pixels);return PN_NO_MEMORY;}
    memcpy(pixels,s->page_px,342u*1216u);
    pn_font_t ui={0};pn_text_source_t builtin=pn_font_builtin_source();pn_status_t status=pn_font_open(&ui,s->pool,&builtin,26);
    pn_w_font_scope_t scope={0};if(status==PN_OK)status=pn_w_font_scope_begin(&scope,s->pool,NULL);
    if(status==PN_OK && s->lp_menu.dragged){
        pn_highlight_t selection;
        status=s->epub.impl?pn_epub_app_select_text(&s->epub,s->lp_menu.anchor_x,s->lp_menu.anchor_y,s->lp_menu.end_x,s->lp_menu.end_y,&selection,&frame):
                         pn_reader_app_select_text(&s->reader,s->lp_menu.anchor_x,s->lp_menu.anchor_y,s->lp_menu.end_x,s->lp_menu.end_y,&selection,&frame);
    }
    if(status==PN_OK)status=pn_lp_menu_render(&s->lp_menu,&ui,&frame);
    pn_w_font_scope_end(&scope);pn_font_close(&ui);
    if(status==PN_OK)status=present(s,&frame,PN_REFRESH_GL16);
    pn_free(pixels);
    return status;
}
static void lp_menu_drag(library_t *s,int x,int y){
    if(!s->lp_menu.dragged && abs(x-s->lp_menu.anchor_x)<16 && abs(y-s->lp_menu.anchor_y)<16)return;
    pn_highlight_t selection;
    pn_status_t st=s->epub.impl?pn_epub_app_select_text(&s->epub,s->lp_menu.anchor_x,s->lp_menu.anchor_y,x,y,&selection,NULL):
                            pn_reader_app_select_text(&s->reader,s->lp_menu.anchor_x,s->lp_menu.anchor_y,x,y,&selection,NULL);
    if(st!=PN_OK || (s->lp_menu.dragged && selection.start==s->lp_menu.selected.start && selection.end==s->lp_menu.selected.end && selection.start_run==s->lp_menu.selected.start_run && selection.end_run==s->lp_menu.selected.end_run))return;
    s->lp_menu.highlighted=s->epub.impl?pn_epub_app_selection_highlighted(&s->epub,&selection):pn_reader_app_selection_highlighted(&s->reader,&selection);
    s->lp_menu.end_x=x;s->lp_menu.end_y=y;s->lp_menu.selected=selection;s->lp_menu.dragged=true;
    printf("lp_menu drag start=%llu end=%llu\n",(unsigned long long)selection.start,(unsigned long long)selection.end);
    (void)lp_menu_present(s);
}
static pn_status_t lp_menu_close(library_t *s,bool repaint){
    if(!s->lp_menu.active)return PN_EMPTY;
    s->lp_menu.active=false;s->lp_menu_pointer=false;
    if(!repaint || !s->page_px)return PN_OK;
    pn_frame_t frame;if(!pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))return PN_INVALID;
    return present_raw(s,&frame);
}
static pn_status_t lp_menu_open_at(library_t *s,int x,int y){
    if(!reading(s) || !s->page_px)return PN_EMPTY;
    bool hl=false;
    pn_status_t hs=s->epub.impl?pn_epub_app_highlight_at(&s->epub,x,y,&hl):pn_reader_app_highlight_at(&s->reader,x,y,&hl);
    s->lp_menu=(pn_lp_menu_t){.active=true,.anchor_x=x,.anchor_y=y,.highlighted=(hs==PN_OK && hl)};
    s->lp_menu_pointer=false;
    pn_status_t st=lp_menu_present(s);
    if(st!=PN_OK)s->lp_menu.active=false;
    printf("lp_menu open x=%d y=%d highlighted=%d status=%d\n",x,y,(int)s->lp_menu.highlighted,(int)st);
    return st;
}
/// 管理页命中源，与点击共用。/ Management hit source shared with pointer input.
static int management_hit(void *ctx,int x,int y){
    library_t *s=ctx;
    if(s->fonts.active)return pn_font_ui_hit(&s->fonts,x,y);
    if(s->toc.active)return pn_toc_ui_hit(&s->toc,x,y);
    if(s->jumpui.active)return pn_jump_ui_hit(&s->jumpui,x,y);
    if(s->styles.active)return pn_style_ui_hit(&s->styles,x,y);
    if(s->bookmarks.mode!=PN_BUI_CLOSED)return pn_bookmark_ui_hit(&s->bookmarks,x,y);
    if(s->dict_ui.mode!=PN_DUI_CLOSED)return pn_dict_ui_hit(&s->dict_ui,x,y);
    if(s->footnote_ui.active)return pn_footnote_ui_hit(&s->footnote_ui,x,y);
    if(s->lp_menu.active)return pn_lp_menu_hit(&s->lp_menu,x,y);
    if(s->actions_mode)return pn_book_actions_hit(&s->actions,x,y);
    if(s->stats_open)return pn_stats_view_hit(x,y);
    if(s->excerpts_ui.mode!=PN_EXUI_CLOSED)return pn_excerpts_ui_hit(&s->excerpts_ui,x,y);
    if(s->files_open && s->file_manager)return pn_file_manager_hit(s->file_manager,x,y);
    if(s->settings.impl)return pn_settings_ui_hit(&s->settings,x,y);
    if(s->font_manage.impl)return pn_font_manage_hit(&s->font_manage,x,y);
    if(s->wallpaper.impl)return pn_wallpaper_ui_hit(&s->wallpaper,x,y);
    if(s->hub){pn_transfer_hub_info_t info=hub_info(s);return pn_transfer_hub_hit(&info,x,y);}
    if(s->search_open)return pn_search_ui_hit(x,y);
    if(s->index){char letter=pn_shelf_index_hit(x,y);return letter?(unsigned char)letter:-1;}
    if(s->toolbar)return pn_reader_toolbar_switch_hit(x,y,toolbar_unavailable(s),s->ble.dev_count!=0,true,pn_epub_app_comic_action(&s->epub)!=0);
    return -1;
}
/// 只把一级页真实底栏交给按下路由，内容区、子页与模态保留原点击语义。/ Route only real root navigation on press; content, subpages and modals retain their click semantics.
static int root_navigation_hit(library_t *s,int x,int y){
    if(s->folder_picker || s->view_menu || s->files_open)return -1;
    if((s->foreground_open.impl || s->index_gate) || s->opening_book)return -1;
    if(s->scoundrel.active || s->tsumego.active || s->klotski.active || s->xiangqi.active || s->nonogram.active || s->minesweeper.active || s->sokoban.active || s->sudoku.active || s->locked || s->fonts.active || s->toc.active || s->jumpui.active || s->styles.active || s->bookmarks.mode!=PN_BUI_CLOSED || s->dict_ui.mode!=PN_DUI_CLOSED || s->footnote_ui.active || s->lp_menu.active || s->actions_mode || s->stats_open || s->excerpts_ui.mode!=PN_EXUI_CLOSED || s->font_manage.impl || s->wallpaper.impl || s->search_open || s->index || s->toolbar || pn_w_navigation_hit(x,y)<0)return -1;
    if(s->settings.impl)return pn_settings_ui_screen(&s->settings)==0?pn_settings_ui_hit(&s->settings,x,y):-1;
    if(s->hub){pn_transfer_hub_info_t info=hub_info(s);return pn_transfer_hub_hit(&info,x,y);}
    return reading(s) || !s->page?-1:shelf_hit(s,x,y);
}
// 与设备端一样，快照返回后才呈现，释放/失焦先沿原接触所有权消费。
// As on device, present only after returning from the snapshot frame, consuming release/focus edges through original contact ownership first.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static pn_status_t root_navigation_merge(library_t *s,pn_tap_press_t *press,SDL_Event *chosen,int *selected){
    pn_async_event_t pending[PN_ASYNC_CONTROLS];size_t n=0;pn_status_t status=pn_sdl_async_drain_root(&s->async,pending,PN_ASYNC_CONTROLS,&n);
    if(status!=PN_OK){int ignored;(void)pn_tap_press_feed(press,1,-1,false,&ignored);return status;}
    unsigned selections=1;
    for(size_t i=0;i<n;i++){
        if(pending[i].bytes!=sizeof(SDL_Event))continue;
        SDL_Event event;memcpy(&event,pending[i].payload,sizeof event);int next=-1;
        if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){
            (void)pn_tap_press_feed(press,1,-1,false,&next);if(!(event.window.data1&SDL_BUTTON_LMASK)){(void)pn_tap_press_feed(press,0,-1,true,&next);(void)pn_tap_press_feed(press,0,-1,true,&next);}continue;}
        bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;
        if(!(motion && (event.motion.state&SDL_BUTTON_LMASK)) && !((event.type==SDL_MOUSEBUTTONDOWN || up) && event.button.button==SDL_BUTTON_LEFT))continue;
        int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
        int hit=pn_async_root_current(&s->async.input,&pending[i])?root_navigation_hit(s,x,y):-1;
        (void)pn_tap_press_feed(press,up?0u:1u,hit,up || hit>=0,&next);if(up)(void)pn_tap_press_feed(press,0,-1,true,&next);
        if(next>=0){*selected=next;*chosen=event;selections++;}
    }
    if(selections>1)printf("navigation merged events=%zu selections=%u\n",n,selections);
    return PN_OK;
}
/// 从真实显示端口的已确认像素取区域，UI对象关闭后局部原图仍自有。/ Read confirmed port pixels; local originals remain owned after UI closure.
static pn_status_t feedback_read(void *ctx,pn_feedback_box_t b,pn_frame_t *out){
    library_t *s=ctx;if(!s->feedback_known)return PN_EMPTY;
    int uw=pn_ui_width();
    for(int y=0;y<b.height;y++)for(int x=0;x<b.width;x++)pn_frame_pixel(out,x,y,(uint8_t)((s->argb[(size_t)(b.y+y)*(size_t)uw+b.x+x]&255u)/17u));
    return PN_OK;
}
static pn_status_t feedback_submit(void *ctx,const pn_feedback_patch_t *p){library_t *s=ctx;pn_status_t r=pn_sdl_async_feedback(&s->async,p);if(r==PN_OK && !p->settle)pn_feedback_idle_note(&s->feedback_idle,p->box,SDL_GetTicks64());return r;}
/// SDL只由窗口owner调用；局部上传，不改变语义页面。/ SDL is called only by the window owner; upload a local patch without changing the semantic view.
static pn_status_t feedback_raw_main(void *ctx,const pn_feedback_patch_t *p){
    library_t *s=ctx;pn_feedback_box_t b=p->box;int uw=pn_ui_width(),uh=pn_ui_height();
    if(p->settle){static bool failed;if(getenv("PN_SIM_SETTLE_FAIL_ONCE") && !failed){failed=true;printf("feedback_settle status=%d\n",(int)PN_IO);return PN_IO;}}
    else for(int y=0;y<b.height;y++)for(int x=0;x<b.width;x++){unsigned value=pn_frame_get(&p->frame,x,y)*17u;s->argb[(size_t)(b.y+y)*(size_t)uw+b.x+x]=0xff000000u|value*0x010101u;}
    SDL_Rect rect={b.x,b.y,b.width,b.height};
    if(SDL_UpdateTexture(s->texture,&rect,s->argb+(size_t)b.y*(size_t)uw+b.x,uw*(int)sizeof(uint32_t))!=0 || SDL_RenderClear(s->renderer)!=0 || SDL_RenderCopy(s->renderer,s->texture,NULL,NULL)!=0)return PN_IO;
    SDL_RenderPresent(s->renderer);printf("feedback pressed=%d hit=%d view=%llu revision=%u box=%d,%d,%d,%d settle=%d\n",(int)p->pressed,p->hit,(unsigned long long)p->view,s->async.revision,b.x,b.y,b.width,b.height,(int)p->settle);
    const char *dump=getenv("PN_SIM_FRAME_DIR");
    if(dump && *dump && strlen(dump)<400){static unsigned index;char path[512];snprintf(path,sizeof path,"%s/feedback-%04u-%s.pgm",dump,++index,p->settle?"settle":p->pressed?"press":"restore");FILE *file=fopen(path,"wb");
        if(file){fprintf(file,"P5\n%d %d\n255\n",uw,uh);uint8_t row[1216];for(int y=0;y<uh;y++){for(int x=0;x<uw;x++)row[x]=(uint8_t)(s->argb[(size_t)y*(size_t)uw+x]&255u);if(fwrite(row,1,(size_t)uw,file)!=(size_t)uw)break;}fclose(file);}}
    return PN_OK;
}
static pn_status_t jump_preview_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)profile;library_t *s=ctx;
    int uw=pn_ui_width(),by=pn_ui_landscape()?186:PN_JUI_PREVIEW_Y,bh=pn_ui_landscape()?228:PN_JUI_PREVIEW_HEIGHT;
    pn_feedback_patch_t patch={.box={0,by,uw,bh},
        .frame={frame->pixels+(size_t)by*frame->stride,uw,bh,frame->stride},
        .view=atomic_load(&s->async.input.view),.hit=PN_JUI_PERCENT};
    pn_status_t status=pn_sdl_async_feedback(&s->async,&patch);
    printf("jump_preview value=%u settled=%u status=%d\n",s->jumpui.dragging?s->jumpui.preview:s->jumpui.draft,s->jumpui.draft,status);
    return status;
}
static pn_status_t feedback_idle_tick(library_t *s,uint64_t now,bool busy){
    if(!s->feedback_enabled || !s->feedback_known || s->feedback.active)return PN_EMPTY;
    pn_feedback_idle_plan_t plan;pn_status_t r=pn_feedback_idle_plan(&s->feedback_idle,now,busy,&plan);if(r!=PN_OK)return r;
    pn_feedback_patch_t p={.box=plan.area,.view=atomic_load(&s->async.input.view),.settle=true};r=feedback_submit(s,&p);pn_feedback_idle_receipt(&s->feedback_idle,plan,r,SDL_GetTicks64());return r;
}
/// 恢复是取消/收尾责任，临时屏蔽已处理的取消信号而不执行选择命令。/ Restoration is cancellation/cleanup work; mask the handled cancel signal without executing selection commands.
static void feedback_restore(library_t *s){
    if(!s->feedback.active)return;
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);pn_status_t r=pn_feedback_present(&s->feedback,false,feedback_submit,s);pn_cancel_leave(&shield);
    if(r!=PN_OK)s->feedback_known=false;
    (void)pn_feedback_discard(&s->feedback);
}
/* 按下只显示；滑出/焦点丢失撤销；松手先让命令产生内容回执，无内容则下一轮恢复。
 * Press only displays; leaving/focus loss cancels; release lets the command produce content, restoring next round if no content replaces it. */
static bool feedback_event(library_t *s,const SDL_Event *e){
    if(!s->feedback_enabled)return true;
    if(e->type==SDL_KEYDOWN || e->type==SDL_QUIT || (e->type==SDL_WINDOWEVENT && e->window.event==SDL_WINDOWEVENT_FOCUS_LOST)){
        feedback_restore(s);s->feedback_tap=(pn_tap_t){0};return true;}
    bool motion=e->type==SDL_MOUSEMOTION;
    if(!motion && e->type!=SDL_MOUSEBUTTONDOWN && e->type!=SDL_MOUSEBUTTONUP)return true;
    if((motion && !(e->motion.state&SDL_BUTTON_LMASK)) || (!motion && e->button.button!=SDL_BUTTON_LEFT))return true;
    int x=motion?e->motion.x:e->button.x,y=motion?e->motion.y:e->button.y;
    int hit=management_hit(s,x,y);bool supported=s->settings.impl || s->font_manage.impl || s->wallpaper.impl || s->files_open || s->hub || s->toolbar || s->footnote_ui.active || s->lp_menu.active || s->actions_mode || s->stats_open || s->excerpts_ui.mode!=PN_EXUI_CLOSED || s->fonts.active || s->toc.active || s->styles.active || s->jumpui.active || s->bookmarks.mode!=PN_BUI_CLOSED || s->dict_ui.mode!=PN_DUI_CLOSED || s->search_open || s->index;
    if(!supported)return true;
    if(e->type!=SDL_MOUSEBUTTONDOWN && !s->feedback_tap.down)return s->jumpui.active;
    int selected=-1;bool was_down=s->feedback_tap.down;
    (void)pn_tap_feed(&s->feedback_tap,1,hit,true,&selected);
    if(s->feedback_tap.cancelled){feedback_restore(s);if(motion && !s->jumpui.active)return false;}
    if(e->type==SDL_MOUSEBUTTONDOWN && !was_down && !s->feedback_tap.cancelled && !(s->jumpui.active && pn_tap_track(hit)) && !(s->footnote_ui.active && hit>=PN_FNUI_DISMISS) && !(s->lp_menu.active && hit==PN_LPM_DISMISS) && !((s->dict_ui.mode==PN_DUI_RESULT || s->dict_ui.mode==PN_DUI_PICKER) && hit>=PN_DUI_DISMISS && hit<=PN_DUI_BODY_NEXT)){pn_feedback_box_t box;int code;
        if(pn_feedback_region(management_hit,s,x,y,&box,&code)==PN_OK && pn_feedback_prepare(&s->feedback,s->pool,box,atomic_load(&s->async.input.view),code,feedback_read,s)==PN_OK){
            pn_status_t r=pn_feedback_present(&s->feedback,true,feedback_submit,s);if(r!=PN_OK)feedback_restore(s);}}
    if(e->type==SDL_MOUSEBUTTONUP){(void)pn_tap_feed(&s->feedback_tap,0,-1,true,&selected);bool commit=pn_tap_feed(&s->feedback_tap,0,-1,true,&selected);s->feedback_release=true;if(!commit && !s->jumpui.active)return false;}
    return true;
}
static int management_focus_hit(void *ctx,int x,int y){library_t *s=ctx;int c=management_hit(s,x,y);return (s->jumpui.active && c>=PN_JUI_PERCENT) || (s->footnote_ui.active && c>=PN_FNUI_DISMISS) || (s->lp_menu.active && c==PN_LPM_DISMISS) || ((s->dict_ui.mode==PN_DUI_RESULT || s->dict_ui.mode==PN_DUI_PICKER) && c>=PN_DUI_DISMISS && c<=PN_DUI_BODY_NEXT)?-1:c;}
static void management_focus_rescan(library_t *s){
    int keep=-1;const pn_focus_item_t *current=pn_focus_current(&s->management_focus);if(current)keep=current->code;
    pn_focus_scan(&s->management_focus,management_focus_hit,s,NULL,0);
    if(s->files_open)pn_file_manager_order_focus(s->file_manager,&s->management_focus);
    for(size_t i=0;keep>=0 && i<s->management_focus.count;i++)if(s->management_focus.items[i].code==keep)s->management_focus.index=(int)i;
}
static void management_repaint(library_t *s){
    if(s->wallpaper.impl)(void)pn_wallpaper_ui_present(&s->wallpaper,present,s);
    else if(s->font_manage.impl)(void)pn_font_manage_present(&s->font_manage,present,s);
    else if(s->settings.impl)(void)pn_settings_ui_present(&s->settings,present,s);
    else if(s->files_open)(void)file_manager_paint(s);
    else if(s->hub){pn_transfer_hub_info_t info=hub_info(s);if(pn_transfer_hub_render(&s->font,&s->frame,&info)==PN_OK)(void)present(s,&s->frame,PN_REFRESH_GL16);}
    else if(s->search_open){if(pn_search_ui_render(&s->search,&s->font,&s->frame)==PN_OK)(void)present(s,&s->frame,PN_REFRESH_GL16);}
    else if(s->stats_open)(void)open_stats(s);
    else if(s->excerpts_ui.mode!=PN_EXUI_CLOSED)(void)render_excerpts(s);
    else if(s->index){if(pn_shelf_index_render(&s->font,&s->frame)==PN_OK)(void)present(s,&s->frame,PN_REFRESH_GL16);}
    else if(s->fonts.active)(void)pn_font_ui_present(&s->fonts,present,s);
    else if(s->toc.active)(void)pn_toc_ui_present(&s->toc,present,s);
    else if(s->jumpui.active)(void)pn_jump_ui_present(&s->jumpui,present,s);
    else if(s->styles.active)(void)pn_style_ui_present(&s->styles,present,s);
    else if(s->bookmarks.mode!=PN_BUI_CLOSED)(void)pn_bookmark_ui_present(&s->bookmarks,present,s);
    else if(s->dict_ui.mode!=PN_DUI_CLOSED)(void)pn_dict_ui_present(&s->dict_ui,present,s);
    else if(s->footnote_ui.active)(void)footnote_present(s);
    else if(s->lp_menu.active)(void)lp_menu_present(s);
    else if(s->toolbar)(void)toolbar_show(s);
    else if(s->actions_mode){
        pn_w_font_scope_t scope={0};pn_status_t st=pn_w_font_scope_begin(&scope,s->pool,NULL);
        if(st==PN_OK)st=pn_book_actions_render(&s->actions,&s->font,&s->frame);
        pn_w_font_scope_end(&scope);
        if(st==PN_OK)(void)present(s,&s->frame,PN_REFRESH_GL16);
    }
}
static bool management_dispatch_code(library_t *s,SDL_Event *event,int code){
    for(size_t i=0;i<s->management_focus.count;i++)if(s->management_focus.items[i].code==code){
        // 同命中码可能有分离区域，外接矩形中心未必可点。/ A code can span disjoint regions; its bounding-box center may not be clickable.
        for(int y=4;y<pn_ui_height();y+=8)for(int x=4;x<pn_ui_width();x+=8)if(management_hit(s,x,y)==code){
            *event=(SDL_Event){.type=SDL_MOUSEBUTTONUP};event->button.button=SDL_BUTTON_LEFT;event->button.x=x;event->button.y=y;
            s->toc_pointer=true;s->font_pointer=true;s->dict_pointer=true;s->lp_menu_pointer=true;return true;
        }
    }
    return false;
}
/// 数字1/2/3模拟左/中/右键，F10模拟中键长按（统一方案A）。/ Digits 1/2/3 simulate KEY1/KEY2/KEY3 and F10 simulates KEY2 long press (unified Plan A).
static bool management_event(library_t *s,SDL_Event *event,uint64_t now){
    if(event->type==SDL_MOUSEBUTTONDOWN || event->type==SDL_MOUSEBUTTONUP){s->management_focus.index=-1;}
    if(!management_active(s) || event->type!=SDL_KEYDOWN)return false;
    SDL_Keycode sym=event->key.keysym.sym;
    if(sym!=SDLK_1 && sym!=SDLK_2 && sym!=SDLK_3 && sym!=SDLK_F10)return false;
    if(event->key.repeat)return true;
    bool long_middle=sym==SDLK_F10;
    int key=long_middle?PN_KEY_2:(int)(sym-SDLK_1);
    int back=s->fonts.active?(s->fonts.preview?PN_FUI_FORM:PN_FUI_BACK):s->toc.active?PN_TOC_UI_BACK:s->jumpui.active?PN_JUI_CANCEL:s->styles.active?(s->styles.preview?PN_SUI_FORM:s->styles.margins?PN_SUI_MARGINS_BACK:s->styles.backgrounds?PN_SUI_BACKGROUND_BACK:s->styles.more?PN_SUI_BACK_MAIN:PN_SUI_CANCEL):s->bookmarks.mode!=PN_BUI_CLOSED?PN_BUI_BACK:s->dict_ui.mode!=PN_DUI_CLOSED?PN_DUI_BACK:s->footnote_ui.active?PN_FNUI_CLOSE:s->lp_menu.active?PN_LPM_DISMISS:s->actions_mode?PN_BA_CANCEL:s->stats_open?PN_STATS_BACK:s->excerpts_ui.mode!=PN_EXUI_CLOSED?PN_EXUI_BACK:s->files_open?(s->file_manager && s->file_manager->view==PN_FM_VIEW_ACTIONS?PN_FM_ACT_CANCEL:PN_FM_BACK):s->settings.impl?PN_SETUI_BACK:s->font_manage.impl?PN_FMU_BACK:s->wallpaper.impl?(s->wallpaper.screen==PN_WUI_LIST?PN_WUI_BACK:PN_WUI_CANCEL):s->hub?PN_HUB_SHELF:s->search_open?PN_SEARCH_BACK:s->index?'<':PN_TOOL_CLOSE;
    bool dialog=(s->actions_mode && s->actions.confirming) || (s->files_open && s->file_manager && s->file_manager->view==PN_FM_VIEW_CONFIRM) || (s->font_manage.impl && s->font_manage.screen==PN_FMU_CONFIRMING) || s->bookmarks.mode==PN_BUI_DELETE;
    int dlg_confirm=s->actions_mode?PN_BA_CONFIRM:s->files_open?PN_FM_CONFIRM_DELETE:s->font_manage.impl?PN_FMU_CONFIRM:PN_BUI_CONFIRM;
    int dlg_cancel=s->actions_mode?PN_BA_CANCEL:s->files_open?PN_FM_CONFIRM_CANCEL:s->font_manage.impl?PN_FMU_CANCEL:PN_BUI_CANCEL;
    if(long_middle){
        s->management_focus.index=-1;
        if(dialog){
            management_focus_rescan(s);s->management_focus.index=-1;
            if(management_dispatch_code(s,event,dlg_cancel))return false;
            event->key.keysym.sym=SDLK_ESCAPE;return false;
        }
        if((s->settings.impl && pn_settings_ui_screen(&s->settings)==0) || s->hub){
            pn_status_t status=active_close(s,now);
            if(status!=PN_OK){printf("management home status=%d retained=1\n",(int)status);return true;}
            pn_settings_ui_close(&s->settings);s->hub=false;s->settings_parent=0;s->home=true;
            s->management_focus.index=-1;pn_sdl_async_text(&s->async,false);status=page(s,false,true);printf("management home status=%d\n",(int)status);return true;
        }
        if(s->toolbar){pn_status_t status=toolbar_close(s,false);printf("reading settings middle status=%d active=%d\n",(int)status,(int)s->toolbar);return true;}
        if(s->footnote_ui.active){(void)footnote_close(s,true);return true;}
        if(s->lp_menu.active){(void)lp_menu_close(s,true);return true;}
        management_focus_rescan(s);s->management_focus.index=-1;
        if(management_dispatch_code(s,event,back))return false;
        event->key.keysym.sym=SDLK_ESCAPE;return false;
    }
    if(key==PN_KEY_1 || key==PN_KEY_3){
        if((s->fonts.active && s->fonts.preview) || (s->styles.active && s->styles.preview)){s->management_focus.index=-1;event->key.keysym.sym=SDLK_ESCAPE;return false;}
        management_focus_rescan(s);
        if(s->management_focus.count){(void)pn_focus_move(&s->management_focus,key==PN_KEY_3?1:-1);management_repaint(s);}
        return true;
    }
    // KEY2短按：确认当前焦点；未选中时确认弹窗安全落到取消，排版/工具栏保留快捷保存/关闭，其余管理页先落到首个非返回项。
    // KEY2 short: confirm focused item; when unfocused, dialogs safely focus Cancel, typesetting/toolbar keep quick apply/close, and other management pages focus the first non-back item.
    management_focus_rescan(s);const pn_focus_item_t *item=pn_focus_current(&s->management_focus);
    if(dialog){
        if(item && (item->code==dlg_confirm || item->code==dlg_cancel)){
            int code=item->code;s->management_focus.index=-1;
            if(management_dispatch_code(s,event,code))return false;
            return true;
        }
        s->management_focus.index=0;
        for(size_t i=0;i<s->management_focus.count;i++)if(s->management_focus.items[i].code==dlg_cancel){s->management_focus.index=(int)i;break;}
        if(s->management_focus.count)management_repaint(s);
        return true;
    }
    if(item){
        int code=item->code;s->management_focus.index=-1;
        if(management_dispatch_code(s,event,code))return false;
        return true;
    }
    if((s->settings.impl && pn_settings_ui_screen(&s->settings)>0) || s->font_manage.impl || s->wallpaper.impl || s->stats_open || s->excerpts_ui.mode!=PN_EXUI_CLOSED || s->files_open){
        s->management_focus.index=-1;
        if(management_dispatch_code(s,event,back))return false;
        event->key.keysym.sym=SDLK_ESCAPE;return false;
    }
    if(s->fonts.active){
        pn_status_t status=pn_font_ui_event(&s->fonts,s->fonts.mode==1?PN_FUI_APPLY:PN_FUI_BACK,now,present,s);
        if(!s->fonts.active){pn_font_ui_close(&s->fonts);if(s->styles.active)status=pn_style_ui_event(&s->styles,PN_SUI_APPLY,now,present,s);}
        printf("reading settings middle status=%d active=%d\n",(int)status,(int)(s->fonts.active || s->styles.active));return true;
    }
    if(s->styles.active){pn_status_t status=pn_style_ui_event(&s->styles,PN_SUI_APPLY,now,present,s);style_report(&s->styles,PN_SUI_APPLY,status);return true;}
    if(s->toolbar){pn_status_t status=toolbar_close(s,false);printf("reading settings middle status=%d active=%d\n",(int)status,(int)s->toolbar);return true;}
    if(s->footnote_ui.active){(void)footnote_close(s,true);return true;}
    if(s->lp_menu.active){(void)lp_menu_close(s,true);return true;}
    if(s->toc.active || s->jumpui.active || s->bookmarks.mode!=PN_BUI_CLOSED){event->key.keysym.sym=SDLK_RETURN;return false;}
    for(size_t i=0;i<s->management_focus.count;i++)if(s->management_focus.items[i].code!=back){s->management_focus.index=(int)i;break;}
    if(s->management_focus.index<0 && s->management_focus.count)s->management_focus.index=0;
    if(s->management_focus.count)management_repaint(s);
    return true;
}
/// 设置页借用在读书快照，正文关闭后仍能预览封面。/ Settings use an in-progress book snapshot, allowing cover preview after the reader closes.
static pn_status_t wallpaper_open_ex(library_t *s,bool tabbed){
    pn_status_t dropped=pn_hot_session_drop_for_switch(&s->hot);if(dropped!=PN_OK)return dropped;
    // 打开壁纸设置前释放系统字体对介质的读租约，使预览页跨目录移动可直接获取写租约且不使内部 UI 字体失效。
    // Release the system font media read lease before opening wallpaper UI so cross-dir image moves acquire write leases without invalidating its font.
    dropped=retire_font(s,true);if(dropped!=PN_OK)return dropped;
    pn_wallpaper_mask_close(&s->lock_mask);
    char cache_dir[PN_WALLPAPER_PATH_MAX];const char *cache=NULL;
    if(s->wallpaper_store_argument && (size_t)snprintf(cache_dir,sizeof cache_dir,"%s/images",s->wallpaper_store_argument)<sizeof cache_dir)cache=cache_dir;
    pn_status_t status=pn_wallpaper_ui_open_tabbed(&s->wallpaper,s->pool,&s->media,s->wallpaper_dir,s->wallpaper_store_ok?&s->wallpaper_store:NULL,tabbed,present,s,cache);
    if(status==PN_OK){
        char mdir[PN_WALLPAPER_PATH_MAX],mcache[PN_WALLPAPER_PATH_MAX];
        if(sibling_image_dir(s->wallpaper_dir,"masks",mdir,sizeof mdir)){
            const char *mc=NULL;
            if(s->wallpaper_store_argument && (size_t)snprintf(mcache,sizeof mcache,"%s/masks_thumbs",s->wallpaper_store_argument)<sizeof mcache)mc=mcache;
            (void)pn_wallpaper_ui_set_mask_dir(&s->wallpaper,mdir,mc);
        }
        pn_bookmark_lock_t snapshot=s->bookmark_lock;snapshot.battery=-1;time_t utc=time(NULL);snapshot.date_known=utc>=0 && (uint64_t)utc<=UINT32_MAX;snapshot.utc=snapshot.date_known?(uint32_t)utc:0;stats_snapshot(s,&snapshot);pn_wallpaper_ui_set_bookmark(&s->wallpaper,&snapshot);
    }
    return status;
}
static pn_status_t wallpaper_open(library_t *s){return wallpaper_open_ex(s,false);}
/// PC电源边界：保存关闭正文后，用共用锁屏记录/绘制预览；不模拟硬件睡眠或功耗。/ PC power boundary: save/close the reader and preview shared lock records/rendering; no hardware sleep or power simulation.
static pn_status_t lock_preview(library_t *s,uint64_t now){
    (void)pn_frame_drain(&s->draw_bank);
    s->folder_picker=false;
    s->view_menu=false;
    if(s->scoundrel.active){pn_status_t saved=pn_scoundrel_pause(&s->scoundrel,now);if(saved!=PN_OK){(void)scoundrel_draw(s,false);return saved;}}
    if(s->tsumego.active){pn_status_t saved=pn_tsumego_pause(&s->tsumego,now);if(saved!=PN_OK){(void)tsumego_draw(s,false);return saved;}}
    if(s->klotski.active){pn_status_t saved=pn_klotski_pause(&s->klotski,now);if(saved!=PN_OK){(void)klotski_draw(s,false);return saved;}}
    if(s->xiangqi.active){pn_status_t saved=pn_xiangqi_pause(&s->xiangqi,now);if(saved!=PN_OK){(void)xiangqi_draw(s,false);return saved;}}
    if(s->nonogram.active){pn_status_t saved=pn_nonogram_pause(&s->nonogram,now);if(saved!=PN_OK){(void)nonogram_draw(s,false);return saved;}}
    if(s->minesweeper.active){pn_status_t saved=pn_minesweeper_pause(&s->minesweeper,now);if(saved!=PN_OK){(void)minesweeper_draw(s,false);return saved;}}
    if(s->sokoban.active){pn_status_t saved=pn_sokoban_pause(&s->sokoban,now);if(saved!=PN_OK){(void)sokoban_draw(s,false);return saved;}}
    if(s->sudoku.active){pn_status_t saved=pn_sudoku_pause(&s->sudoku,now);if(saved!=PN_OK){(void)sudoku_draw(s);return saved;}}
    pn_sim_ble_prepare_sleep(&s->ble,now);
    stats_flush(s);
    bookmark_lock_capture(s);
    pn_status_t status=opening_abort(s);
    bool from_body=reading(s) && s->page_px && !s->toolbar;
    if(reading(s)){status=s->epub.impl?pn_epub_app_suspend(&s->epub,now):pn_reader_app_suspend(&s->reader,now);if(status==PN_BUSY)status=active_close(s,now);}
    if(status!=PN_OK)return status;
    s->toolbar=false;pn_footnote_ui_close(&s->footnote_ui);s->lp_menu.active=false;s->lp_menu_pointer=false;
    if(!s->frame.pixels){uint8_t *pixels=pn_alloc_tagged(s->pool,PN_MEM_FRAME,PN_WALLPAPER_BYTES);if(!pixels)return PN_NO_MEMORY;pn_frame_bind(&s->frame,pixels,PN_WALLPAPER_BYTES,pn_ui_width(),pn_ui_height());}
    if(!s->font.impl){pn_text_source_t font=pn_font_builtin_source();status=pn_font_open(&s->font,s->pool,&font,32);}
    pn_lock_selection_t selection={.mode=PN_LOCK_DEFAULT,.hint=false},mask_sel={.mode=PN_LOCK_DEFAULT,.hint=false};
    pn_wallpaper_rotation_t rotation={0};uint64_t next_wallpaper=0,next_mask=0;
    if(status==PN_OK && s->wallpaper_store_ok){pn_media_lease_t lease;pn_status_t loaded=pn_media_acquire(&s->wallpaper_media,PN_MEDIA_READ,&lease);
        if(loaded==PN_OK){
            loaded=pn_wallpaper_load(&s->wallpaper_store,&lease,&selection,&s->frame);
            pn_status_t mask_loaded=pn_wallpaper_mask_load(&s->wallpaper_store,&lease,pn_ui_landscape(),&mask_sel);
            (void)pn_wallpaper_rotation_load(&s->wallpaper_store,&lease,&rotation);
            (void)pn_media_release(&s->wallpaper_media,&lease);
            // 方向切换导致缓存锁屏几何不匹配（PN_STALE_JOB）时，按当前方向从原图重生成或安全回退默认锁屏，不双份缓存。
            // On orientation geometry mismatch (PN_STALE_JOB), regenerate from source for current (W,H) or fall back to default; no dual caching.
            if(loaded==PN_STALE_JOB && selection.mode==PN_LOCK_CUSTOM && *selection.source && s->media.available){
                pn_media_lease_t sl={0};
                if(pn_media_acquire(&s->media,PN_MEDIA_READ,&sl)==PN_OK){
                    pn_status_t regen=pn_wallpaper_prepare(s->pool,&s->media,&sl,selection.source,selection.transform,4u*1024u*1024u,&s->frame);
                    (void)pn_media_release(&s->media,&sl);
                    if(regen==PN_OK){
                        loaded=PN_OK;
                        pn_media_lease_t wl={0};
                        // 轮播时方向不匹配只在内存重建备用图。/ Keep fallback geometry regeneration in RAM during shuffle.
                        if(!rotation.flags && pn_media_acquire(&s->wallpaper_media,PN_MEDIA_WRITE,&wl)==PN_OK){(void)pn_wallpaper_save(&s->wallpaper_store,&wl,&selection,&s->frame);(void)pn_media_release(&s->wallpaper_media,&wl);}
                    }
                }
            }
            if(loaded!=PN_OK)selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};
            if(mask_loaded!=PN_OK)mask_sel=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT};
            if(selection.mode==PN_LOCK_MASK)selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT};
        }else selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};}
    if(selection.mode==PN_LOCK_SIMPLE || selection.mode==PN_LOCK_BOOK)selection=(pn_lock_selection_t){.mode=PN_LOCK_DEFAULT,.hint=false};
    uint32_t seed=(uint32_t)SDL_GetPerformanceCounter();
    char mask_sources[PN_WALLPAPER_PATH_MAX];
    if(status==PN_OK && (rotation.flags&PN_WALLPAPER_ROTATE_MASK) && from_body && s->page_px &&
        sibling_image_dir(s->wallpaper_dir,"masks",mask_sources,sizeof mask_sources) &&
        pn_wallpaper_rotation_prepare(s->pool,&s->media,mask_sources,seed,rotation,s->last_rotated_mask,s->page_px,&s->frame,&next_mask)==PN_OK){
        selection=(pn_lock_selection_t){.mode=PN_LOCK_MASK};
    }else if(status==PN_OK && mask_sel.mode==PN_LOCK_MASK && from_body && s->page_px){
        // 与设备一致，使用应用时写入壁纸分区的两平面。/ As on device, use the planes written to the wallpaper store on apply.
        pn_status_t mask=pn_wallpaper_mask_open_for_lock(&s->lock_mask,s->pool,&s->media,&mask_sel,&s->wallpaper_media,s->wallpaper_store_argument);
        if(mask==PN_OK){memcpy(s->frame.pixels,s->page_px,PN_WALLPAPER_BYTES);mask=pn_wallpaper_mask_paint(&s->lock_mask,&s->frame);}
        printf("lock_mask status=%d\n",(int)mask);pn_wallpaper_mask_close(&s->lock_mask);
        if(mask==PN_OK)selection=mask_sel;
    }
    if(status==PN_OK && !(from_body && (mask_sel.mode==PN_LOCK_MASK || (rotation.flags&PN_WALLPAPER_ROTATE_MASK))) && selection.mode!=PN_LOCK_MASK && (rotation.flags&PN_WALLPAPER_ROTATE_WALL) &&
        pn_wallpaper_rotation_prepare(s->pool,&s->media,s->wallpaper_dir,seed,rotation,s->last_rotated_wallpaper,NULL,&s->frame,&next_wallpaper)==PN_OK){
        selection=(pn_lock_selection_t){.mode=PN_LOCK_CUSTOM};
    }
    if(!reading(s))pn_wallpaper_mask_close(&s->lock_mask);
    if(status==PN_OK && selection.mode==PN_LOCK_BOOKMARK){
        pn_bookmark_lock_t snapshot=s->bookmark_lock;snapshot.battery=-1;time_t utc=time(NULL);
        stats_snapshot(s,&snapshot);
        if(*s->home_prefs.header)snprintf(snapshot.quote,sizeof snapshot.quote,"%s",s->home_prefs.header);
        snapshot.date_known=utc>=0 && (uint64_t)utc<=UINT32_MAX;snapshot.utc=snapshot.date_known?(uint32_t)utc:0;
        uint8_t *cover_px=pn_alloc_tagged(s->pool,PN_MEM_UI,PN_COVER_BYTES);pn_frame_t cover;pn_book_display_t display;bool ready=false;
        if(cover_px && *s->bookmark_lock_item.path && pn_frame_bind(&cover,cover_px,PN_COVER_BYTES,PN_COVER_WIDTH,PN_COVER_HEIGHT))
            ready=pn_cover_cached_one(s->pool,&s->media,s->cover_dir,&s->bookmark_lock_item,&cover,&display)==PN_OK;
        if(ready){if(*display.title)snapshot.book=display;}
        status=pn_bookmark_lock_render(&snapshot,ready?&cover:NULL,&s->font,"",&s->frame);pn_free(cover_px);
    }else if(status==PN_OK)status=pn_lock_render(&selection,&s->font,"",&s->frame);
    if(status==PN_OK)status=present_raw(s,&s->frame);
    if(status==PN_OK){
        if(next_wallpaper)s->last_rotated_wallpaper=next_wallpaper;
        if(next_mask)s->last_rotated_mask=next_mask;
    }
    s->wake_taps=(pn_double_tap_t){.blocked=(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)!=0};
    s->locked=status==PN_OK;printf("lock_preview status=%d mode=%d cached=%d\n",(int)status,(int)selection.mode,selection.cached_book);return status;
}
static int library_worker(void *ctx){
    library_t *s=ctx;pn_pool_t *pool=s->pool;
    if(timing_on())pn_profile_port(profile_clock,profile_emit,NULL);
    const char *font_path=s->font_path,*cover_cache=s->cover_argument,*wallpaper_dir=s->wallpaper_dir,*wallpaper_store=s->wallpaper_store_argument,*font_dir=s->font_dir;
    if(font_path){char *resolved=realpath(font_path,NULL);if(resolved){if(strlen(resolved)<sizeof s->font_real)strcpy(s->font_real,resolved);free(resolved);}}
    s->page=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *s->page);s->frame.pixels=pn_alloc_tagged(pool,PN_MEM_FRAME,342u*1216u);
    s->recent=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *s->recent);pn_cache_attach(pool,&s->cover_cache,PN_CACHE_COVER,s,cover_bytes,cover_drop);covers_ensure(s);
    if(cover_cache && (size_t)snprintf(s->cover_dir,sizeof s->cover_dir,"%s",cover_cache)>=sizeof s->cover_dir)s->cover_dir[0]=0;
    s->wallpaper_dir=wallpaper_dir;s->font_dir=font_dir;
    if(font_dir){char *resolved=realpath(font_dir,NULL);if(resolved){if(strlen(resolved)<sizeof s->font_dir_real){strcpy(s->font_dir_real,resolved);s->font_dir=s->font_dir_real;}free(resolved);}}
    if(wallpaper_dir){char *resolved=realpath(wallpaper_dir,NULL);if(resolved){if(strlen(resolved)<sizeof s->wallpaper_dir_real){strcpy(s->wallpaper_dir_real,resolved);s->wallpaper_dir=s->wallpaper_dir_real;}free(resolved);}}
    if(wallpaper_store){char a[PN_WALLPAPER_PATH_MAX],b[PN_WALLPAPER_PATH_MAX];pn_media_init(&s->wallpaper_media);
        s->wallpaper_store_ok=(size_t)snprintf(a,sizeof a,"%s/lock.a",wallpaper_store)<sizeof a && (size_t)snprintf(b,sizeof b,"%s/lock.b",wallpaper_store)<sizeof b &&
            pn_media_attach(&s->wallpaper_media,3)==PN_OK && pn_wallpaper_store_init(&s->wallpaper_store,&s->wallpaper_media,a,b)==PN_OK;}
    {FILE *random=fopen("/dev/urandom","rb");bool seeded=random && fread(s->salt,1,sizeof s->salt,random)==sizeof s->salt;if(random)fclose(random);if(!seeded){pn_free(s->covers);s->covers=NULL;}}
    s->argb=malloc(684u*1216u*sizeof(uint32_t));
    int result=1;pn_status_t status=PN_NO_MEMORY;
    if(!s->page || !s->recent || !s->frame.pixels || !s->argb)goto cleanup;
    memset(s->page,0,sizeof *s->page);
    if(!pn_frame_bind(&s->frame,s->frame.pixels,342u*1216u,pn_ui_width(),pn_ui_height()))goto cleanup;
    if(getenv("PN_SIM_BOOT_PREVIEW")){status=pn_boot_art_draw(pool,&s->frame);if(status!=PN_OK)status=pn_brand_image_render(&s->frame);if(status==PN_OK)status=pn_brand_version_render(&s->frame,PN_PRODUCT_VERSION);if(status==PN_OK)status=present_raw(s,&s->frame);if(status!=PN_OK)goto cleanup;SDL_Delay(900);}
    pn_media_init(&s->media);status=pn_media_attach(&s->media,1);if(status!=PN_OK)goto cleanup;
    // 与设备使用同一系统字库加载器，模拟器只替换目录port。/ Use the same system-font loader as the device with only the directory port replaced.
    if(s->font_dir){char path[PN_FONT_REFERENCE_PATH_MAX];int n=snprintf(path,sizeof path,"%s/HarmonyOS_Sans_SC_Regular.ttf",s->font_dir);if(n>0 && (size_t)n<sizeof path)(void)pn_font_system_open(pool,&s->media,path);}
    if(pn_pool_ui_room(pool)){status=pn_w_font_scope_begin(&s->ui_scope,pool,NULL);if(status!=PN_OK)goto cleanup;}
    pn_text_source_t source=pn_font_builtin_source();status=pn_font_open(&s->font,pool,&source,24);if(status!=PN_OK)goto cleanup;
    if(cover_cache){char cache[PN_CATALOG_PATH_MAX];int n=snprintf(cache,sizeof cache,"%s/library",cover_cache);if(n>0 && (size_t)n<sizeof cache)(void)pn_catalog_index_init(&s->catalog_index,pool,&s->media,s->directory,cache);}
    pn_media_init(&s->state_media);status=pn_media_attach(&s->state_media,1);if(status!=PN_OK)goto cleanup;
    pn_sim_ble_init(&s->ble,&s->state_media,s->state_dir,SDL_GetTicks64());
    s->shelf_prefs=pn_shelf_prefs_default();
    (void)pn_settings_load_shelf(&s->state_media,s->state_dir,&s->shelf_prefs);
    {const char *sl=s->directory?strrchr(s->directory,'/'):NULL;
     if(sl && sl>s->directory)snprintf(s->scan_mount,sizeof s->scan_mount,"%.*s",(int)(sl-s->directory),s->directory);
     else snprintf(s->scan_mount,sizeof s->scan_mount,"%s",s->directory?s->directory:".");
     if(s->state_dir)(void)pn_scan_dirs_load_all(&s->state_media,s->state_dir,&s->scan_dirs);
     pn_scan_dirs_set_active(&s->scan_dirs,s->scan_mount);}
    if(s->state_dir){pn_media_lease_t lease={0};if(pn_media_acquire(&s->state_media,PN_MEDIA_READ,&lease)==PN_OK){pn_journal_files_t files;pn_journal_io_t io;if(pn_shelf_sort_files(&files,&s->state_media,&lease,s->state_dir,&io)==PN_OK)(void)pn_shelf_sort_load(&io,&s->shelf_sort);(void)pn_media_release(&s->state_media,&lease);}}
    if(s->state_dir){(void)pn_home_prefs_load_dir(&s->state_media,s->state_dir,&s->home_prefs);pn_w_set_brand(s->home_prefs.header);pn_w_set_system_size(s->home_prefs.ui_size);pn_w_set_system_depth(s->home_prefs.ui_depth);}
    s->home=true;status=page(s,false,true);if(status!=PN_OK)goto cleanup;
    if(pn_settings_load_flags(&s->state_media,s->state_dir,&s->input_flags)!=PN_OK)s->input_flags=PN_INPUT_FLAGS_DEFAULT;
    (void)pn_settings_load_vertical_turn(&s->state_media,s->state_dir,&s->vertical_turn);
    s->auto_lock_minutes=PN_AUTO_LOCK_DEFAULT_MIN;
    (void)pn_settings_load_auto_lock(&s->state_media,s->state_dir,&s->auto_lock_minutes);
    s->status_bar=pn_status_bar_prefs_default();
    (void)pn_settings_load_status_bar(&s->state_media,s->state_dir,&s->status_bar);
    pn_status_bar_set_active(&s->status_bar);
    s->gestures=pn_gesture_prefs_default();
    (void)pn_settings_load_gestures(&s->state_media,s->state_dir,&s->gestures);
    (void)pn_settings_load_index(&s->state_media,s->state_dir,&s->index_wait);
    result=0;bool running=true,prefetch_work=false,background_samples=false;pn_tap_t tap={0};pn_tap_press_t navigation_press={0};pn_root_swipe_t root_swipe={0};pn_shelf_gesture_t shelf_gesture={0};pn_reader_input_t input={0};uint64_t font_activity=SDL_GetTicks64(),settings_retry_at=0;
    while(running){
        if(!observe_scene(s))s->scene_errors++;
        if(s->feedback_release){feedback_restore(s);s->feedback_release=false;}
        {static time_t last;const char *fixed=getenv("PN_SIM_CLOCK");time_t t=time(NULL);if(fixed)pn_w_set_clock(fixed);else if(t!=last){last=t;struct tm local;char text[8];if(localtime_r(&t,&local) && strftime(text,sizeof text,"%H:%M",&local))pn_w_set_clock(text);}} // 本机时钟；固定值仅用于可复跑测试 / Host clock; a fixed value is only for reproducible tests
        uint32_t view=s->locked?1:s->xiangqi.active?23:s->nonogram.active?22:s->minesweeper.active?21:s->sokoban.active?20:s->sudoku.active?19:(s->foreground_open.impl || s->index_gate)?18:s->fonts.active?2:s->toc.active?3:s->styles.active?4:s->jumpui.active?5:s->bookmarks.mode!=PN_BUI_CLOSED?6:s->dict_ui.mode!=PN_DUI_CLOSED?27:s->footnote_ui.active?28:s->actions_mode?7:s->stats_open?26:s->excerpts_ui.mode!=PN_EXUI_CLOSED?29:s->settings.impl?8:s->wallpaper.impl?9:s->font_manage.impl?10:s->hub?11:s->index?12:s->search_open?13:s->toolbar?14:reading(s)?15:s->home?16:17;
        stats_poll(s,view==15);
        pn_sim_ble_set_reading_body(&s->ble,view==15,SDL_GetTicks64());
        pn_sim_ble_set_settings_visible(&s->ble,!s->locked && s->settings.impl && pn_settings_ui_showing_ble(&s->settings),SDL_GetTicks64());
        pn_sim_ble_tick(&s->ble,SDL_GetTicks64());
        if(!s->xiangqi.active && !s->nonogram.active && !s->minesweeper.active && !s->sokoban.active && !s->sudoku.active && !(s->foreground_open.impl || s->index_gate) && !reading(s) && !s->home && s->page)view+=(uint32_t)s->page->index*32u;
        pn_list_motion_stats_t moving=s->toc.active?pn_toc_ui_motion_stats(&s->toc):pn_font_manage_motion_stats(&s->font_manage);
        uint64_t paint_now=SDL_GetTicks64();bool paint_work=view==16 && !s->pointer_down && atomic_load(&s->async.mouse)==0 && paint_now>=font_activity && paint_now-font_activity>=1500 && (pn_hot_session_source_pending(&s->hot) || pn_hot_session_layout_pending(&s->hot) || pn_hot_session_paint_pending(&s->hot));
        bool deferred_work=(view%32u==16u || view%32u==17u) && !s->pointer_down && atomic_load(&s->async.mouse)==0 && paint_now>=font_activity && paint_now-font_activity>=800 && pn_hot_session_deferred_pending(&s->hot);
        // EPUB候选分步待续时使用短等待，每轮仍先处理真实输入。/ Use a short wait while an EPUB candidate continues, still handling real input first each tick.
        bool cache_work=background_samples || pn_sudoku_pending(&s->sudoku) || s->reader_turn_pending || pn_wallpaper_ui_pending(&s->wallpaper) || (s->foreground_open.impl || s->index_gate) || (view==15 && (prefetch_work || pn_epub_app_cache_pending(&s->epub))) || pn_cover_work_pending(&s->cover_work) || (!s->entertainment && (view%32u==16u || view%32u==17u) && pn_shelf_covers_pending(s->covers,s->page)) || paint_work || deferred_work;
        bool on_root=root_navigation_hit(s,80,pn_w_nav_y()+40)>=0;
        bool eager_nav=!pn_root_swipe_delays_nav(&s->gestures);
        SDL_Event event;bool got=pn_sdl_async_wait(&s->async,&event,moving.active || moving.coasting || cache_work?1u:((view==15 && s->pointer_down) || view==PN_JUI_VIEW)?20u:100u,view,on_root && eager_nav);uint64_t now=SDL_GetTicks64();prefetch_work=false;background_samples=false;
        if(got && event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_F12){
            pn_sim_ble_set_reading_body(&s->ble,view==15,now);
            pn_sim_ble_set_settings_visible(&s->ble,!s->locked && s->settings.impl && pn_settings_ui_showing_ble(&s->settings),now);
            (void)pn_sim_ble_run_next_step(&s->ble,now);
            if(!s->locked && s->settings.impl && s->ble.ui_dirty){
                pn_sim_ble_sync_settings(&s->ble,&s->settings,now);s->ble.ui_dirty=false;
                (void)pn_settings_ui_present(&s->settings,present,s);
            }
            pn_reader_action_t bt_act=PN_APP_OPEN;
            if(pn_sim_ble_take_reader_action(&s->ble,&bt_act) && !s->locked && view==15 && reading(s)){
                if(bt_act==PN_APP_TOOLS)status=toolbar_show(s);
                else if(bt_act==PN_APP_LOCK)status=lock_preview(s,now);
                else if(bt_act==PN_APP_BOOKMARK){uint64_t bid=0;pn_status_t bs=s->epub.impl?pn_epub_app_bookmark_add(&s->epub,"书签",&bid):pn_reader_app_bookmark_add(&s->reader,"书签",&bid);status=bs==PN_OK?PN_OK:toolbar_show_ex(s,"书签保存失败",false);}
                else if(bt_act==PN_APP_REFRESH){pn_reader_app_refresh_reset(&s->reader);pn_epub_app_refresh_reset(&s->epub);status=active_step(s,PN_APP_OPEN,now,present,s);}
                else if(bt_act==PN_APP_NEXT || bt_act==PN_APP_PREVIOUS || bt_act==PN_APP_PREV_CHAPTER || bt_act==PN_APP_NEXT_CHAPTER){
                    pn_auto_turn_stop(&s->auto_turn);
                    status=active_step(s,bt_act,now,present,s);
                    printf("library_turn pointer=0 ble=1 status=%d\n",(int)status);
                    if(status==PN_OK && s->reader.impl){pn_txt_progress_t position;if(pn_reader_app_progress(&s->reader,&position)==PN_OK)printf("library_confirmed offset=%llu\n",(unsigned long long)position.source_offset);}
                }
            }
            continue;
        }
        if(got)stats_pause(s);
        if(s->folder_picker && got && event.type==SDL_KEYDOWN && !event.key.repeat){
            SDL_Keycode key=event.key.keysym.sym;
            if(key==SDLK_RETURN || key==SDLK_2){s->folder_picker=false;s->shelf_folder_index=s->folder_focus;s->selected=-1;status=page(s,false,true);}
            else if(key==SDLK_ESCAPE){s->folder_picker=false;status=draw(s);}
            else if(key==SDLK_UP || key==SDLK_DOWN || key==SDLK_LEFT || key==SDLK_RIGHT || key==SDLK_1 || key==SDLK_3){
                bool prev=(key==SDLK_UP || key==SDLK_LEFT || key==SDLK_1);
                s->folder_focus=(s->folder_focus+(prev?s->shelf_folder_count:1))%(s->shelf_folder_count+1);
                s->folder_page=s->folder_focus/PN_SHELF_FOLDER_PAGE_SIZE;
                status=draw(s);
            }
            continue;
        }
        if(s->view_menu && got && event.type==SDL_KEYDOWN && !event.key.repeat){
            SDL_Keycode key=event.key.keysym.sym;
            bool query=!s->recent_mode && !s->fav_mode && *s->query;
            if(key==SDLK_ESCAPE || key==SDLK_F10){s->view_menu=false;status=draw(s);}
            else if(key==SDLK_RETURN || key==SDLK_2){
                int focus=s->view_menu_focus<0?(query?1:(s->list_mode?1:0)):s->view_menu_focus;
                s->view_menu=false;
                if(focus==0){if(!query && s->list_mode){s->list_mode=false;s->selected=-1;status=page(s,false,true);}else status=draw(s);}
                else if(focus==1){if(!s->list_mode){s->list_mode=true;s->selected=-1;status=page(s,false,true);}else status=draw(s);}
                else{
                    if(s->state_dir)status=pn_shelf_toggle_tools(&s->state_media,s->state_dir,&s->shelf_prefs);
                    else{s->shelf_prefs.tools_hidden=!s->shelf_prefs.tools_hidden;status=PN_OK;}
                    if(status==PN_OK)status=draw(s);
                    printf("library tools_hidden=%u status=%d\n",s->shelf_prefs.tools_hidden,(int)status);
                }
            }else if(key==SDLK_UP || key==SDLK_DOWN || key==SDLK_LEFT || key==SDLK_RIGHT || key==SDLK_1 || key==SDLK_3){
                int dir=(key==SDLK_UP || key==SDLK_LEFT || key==SDLK_1)?-1:1;
                int cur=s->view_menu_focus<0?(dir>0?-1:3):s->view_menu_focus;
                do{cur=(cur+dir+3)%3;}while(query && cur==0);
                s->view_menu_focus=cur;status=draw(s);
            }
            continue;
        }
        else if(!s->pointer_down && atomic_load(&s->async.mouse)==0 && s->reading_stats.media && now>=font_activity && now-font_activity>=1500u)(void)pn_reading_stats_save(&s->reading_stats,now,false);
        if(got && (event.type==SDL_KEYDOWN || event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION || event.type==SDL_QUIT || (event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST))){pn_epub_app_cache_activity(&s->epub,now);pn_reader_app_cache_activity(&s->reader,now);font_activity=now;}
        if((s->foreground_open.impl || s->index_gate)){
            if(!got)tick_opening(s,now);
            else if(event.type==SDL_QUIT){(void)opening_abort(s);running=false;printf("opening end status=%d\n",(int)PN_CANCELLED);}
            else if(event.type==SDL_KEYDOWN && !event.key.repeat){SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_ESCAPE || key==SDLK_1 || key==SDLK_2 || key==SDLK_h || key==SDLK_l || key==SDLK_k){
                    pn_status_t dropped=opening_abort(s);if(dropped==PN_OK){if(key==SDLK_l || key==SDLK_k)status=lock_preview(s,now);else{if(key==SDLK_2 || key==SDLK_h)s->home=true;status=page(s,false,true);}}
                    printf("opening end status=%d\n",(int)PN_CANCELLED);
                }
            }
            cancel_pointer(&input,&tap,true);navigation_press=(pn_tap_press_t){0};shelf_gesture=(pn_shelf_gesture_t){0};continue;
        }
        if(got){bool cover_focus=(view%32u==16u || view%32u==17u) && !s->covers_inactive && s->pool->used<=s->pool->limit && s->pool->limit-s->pool->used>=512u*1024u;
            if(cover_focus)pn_cover_write_abort(&s->cover_work.writer);else pn_cover_work_abort(&s->cover_work);pn_feedback_idle_activity(&s->feedback_idle,now);}
        if(got && event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){s->pointer_down=false;s->toc_pointer=false;s->font_pointer=false;s->dict_pointer=false;cancel_pointer(&input,&tap,true);}
        if(got && event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_F10 && on_root){
            status=lock_preview(s,now);continue;
        }
        if(got && event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST)root_swipe=(pn_root_swipe_t){.blocked=(event.window.data1&SDL_BUTTON_LMASK)!=0};
        if(got && ((event.type==SDL_MOUSEMOTION && (event.motion.state&SDL_BUTTON_LMASK)) ||
           ((event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP) && event.button.button==SDL_BUTTON_LEFT))){
            bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;
            int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
            pn_reader_action_t shortcut;
            if(pn_root_swipe_feed(&root_swipe,&s->gestures,on_root?view:0,up?0:1,x,y,true,up,&shortcut)){
                feedback_restore(s);s->feedback_tap=(pn_tap_t){0};s->pointer_down=false;tap=(pn_tap_t){0};shelf_gesture=(pn_shelf_gesture_t){0};
                if(shortcut==PN_APP_LOCK)status=lock_preview(s,now);
                else if(shortcut==PN_APP_REFRESH){status=s->settings.impl?pn_settings_ui_present(&s->settings,present_full,s):present(s,&s->frame,PN_REFRESH_GC16);printf("root full refresh view=%u status=%d\n",view,(int)status);}
                continue;
            }
        }
        int navigation=-1;bool navigation_consumed=false,navigation_selected=false;
        if(got && event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){
            navigation_consumed=pn_tap_press_feed(&navigation_press,1,-1,false,&navigation);
            if(s->async.discarded_release || !(event.window.data1&SDL_BUTTON_LMASK)){
                if(s->async.discarded_release && navigation_press.claimed)printf("navigation stale release consumed\n");
                (void)pn_tap_press_feed(&navigation_press,0,-1,true,&navigation);(void)pn_tap_press_feed(&navigation_press,0,-1,true,&navigation);}}
        else if(got && ((event.type==SDL_MOUSEMOTION && (event.motion.state&SDL_BUTTON_LMASK)) || ((event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP) && event.button.button==SDL_BUTTON_LEFT))){
            bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
            navigation_consumed=pn_tap_press_feed(&navigation_press,up?0u:1u,eager_nav?root_navigation_hit(s,x,y):-1,true,&navigation);
            if(up)navigation_consumed=pn_tap_press_feed(&navigation_press,0,-1,true,&navigation) || navigation_consumed;
            if(navigation>=0){
                if(root_navigation_merge(s,&navigation_press,&event,&navigation)!=PN_OK){feedback_restore(s);s->feedback_tap=(pn_tap_t){0};s->pointer_down=false;tap=(pn_tap_t){0};pn_reader_input_cancel(&input);continue;}
                // 已确认的导航沿原松手分支执行一次；真实松手仍由独立所有权消费。/ Execute confirmed navigation once through its existing release route; separate ownership consumes the real release.
                feedback_restore(s);s->feedback_tap=(pn_tap_t){0};tap=(pn_tap_t){0};pn_reader_input_cancel(&input);s->pointer_down=navigation_press.down || navigation_press.blocked;
                event.type=SDL_MOUSEBUTTONUP;event.button.type=SDL_MOUSEBUTTONUP;navigation_selected=true;printf("navigation press hit=%d\n",navigation);}}
        else if(!got && !(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)){
            (void)pn_tap_press_feed(&navigation_press,0,-1,true,&navigation);(void)pn_tap_press_feed(&navigation_press,0,-1,true,&navigation);}
        if(navigation_consumed)shelf_gesture=(pn_shelf_gesture_t){0};
        if(navigation_consumed && !navigation_selected){feedback_restore(s);s->feedback_tap=(pn_tap_t){0};s->pointer_down=false;tap=(pn_tap_t){0};pn_reader_input_cancel(&input);continue;}
        {bool active=!s->folder_picker && !s->view_menu && !s->entertainment && !reading(s) && !s->locked && !s->hub && !s->files_open && !s->index && !s->search_open && !s->actions_mode && !s->stats_open && s->excerpts_ui.mode==PN_EXUI_CLOSED && !s->settings.impl && !s->wallpaper.impl && !s->font_manage.impl;
         bool home_spines=active && s->home && s->home_prefs.recent_style==PN_HOME_RECENT_SPINES && s->page && s->page->count>0;
         bool swipe=active && (!s->home || (home_spines && (s->page->more || s->page->index>0)));
         pn_shelf_options_t opt={.home=s->home,.home_recent_style=s->home_prefs.recent_style,.home_rhythm=s->home_prefs.rhythm};
         uint32_t identity=active?pn_shelf_gesture_identity(s->page,&opt):0;
         int command=-1;bool consumed=false;
         bool pointer=got && ((event.type==SDL_MOUSEMOTION && (event.motion.state&SDL_BUTTON_LMASK)) || ((event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP) && event.button.button==SDL_BUTTON_LEFT));
         if(!navigation_selected && pointer){bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y,book=active?shelf_hit(s,x,y):-1;
             bool folder=book==PN_SHELF_FOLDER && s->shelf_folder_index && s->shelf_folder_index<=s->shelf_folder_count && !s->shelf_folders[s->shelf_folder_index-1].is_external;
             int target=folder || (book>=0 && book<(int)s->page->count)?book:-1;
             consumed=pn_shelf_gesture_feed_ex(&shelf_gesture,active,swipe,home_spines,identity,1,x,y,true,target,now,&command);
             if(up){consumed=pn_shelf_gesture_feed_ex(&shelf_gesture,active,swipe,home_spines,identity,0,x,y,true,-1,now,&command) || consumed;consumed=pn_shelf_gesture_feed_ex(&shelf_gesture,active,swipe,home_spines,identity,0,x,y,true,-1,now,&command) || consumed;}}
         else if(!got && shelf_gesture.down && (atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK))consumed=pn_shelf_gesture_feed_ex(&shelf_gesture,active,swipe,home_spines,identity,1,shelf_gesture.last_x,shelf_gesture.last_y,true,shelf_gesture.hit,now,&command);
         else if(got && event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST)shelf_gesture=(pn_shelf_gesture_t){.blocked=(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)!=0};
         if(command==PN_SHELF_DELETE_FOLDER && s->shelf_folder_index && s->shelf_folder_index<=s->shelf_folder_count && !s->shelf_folders[s->shelf_folder_index-1].is_external){
             status=open_file_manager(s,s->shelf_folders[s->shelf_folder_index-1].path);
             printf("shelf folder confirmation status=%d\n",(int)status);
         }else if(command>=PN_SHELF_MORE && command<PN_SHELF_MORE+PN_CATALOG_PAGE_MAX){open_actions(s,command-PN_SHELF_MORE);printf("shelf long press book=%d\n",command-PN_SHELF_MORE);}
         else if((command==PN_SHELF_NEXT && s->page->more) || (command==PN_SHELF_PREVIOUS && s->page->index>0)){s->shelf_focus_visible=false;status=page(s,command==PN_SHELF_PREVIOUS,false);printf("shelf swipe command=%d index=%zu status=%d\n",command,s->page->index,(int)status);}
         if(consumed){feedback_restore(s);s->feedback_tap=(pn_tap_t){0};tap=(pn_tap_t){0};pn_reader_input_cancel(&input);s->pointer_down=pointer && event.type!=SDL_MOUSEBUTTONUP;continue;}}
        if(got && s->follow_enabled && (s->font_manage.impl || s->toc.active) && (((event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP) && event.button.button==SDL_BUTTON_LEFT) || (event.type==SDL_MOUSEMOTION && (event.motion.state&SDL_BUTTON_LMASK)) || (event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST))){
            unsigned count=event.type==SDL_MOUSEBUTTONUP || event.type==SDL_WINDOWEVENT?0u:1u;int px=event.type==SDL_MOUSEMOTION?event.motion.x:event.button.x,py=event.type==SDL_MOUSEMOTION?event.motion.y:event.button.y;
            bool consumed=s->toc.active?pn_toc_ui_pointer(&s->toc,count,px,py,event.type!=SDL_WINDOWEVENT,now,present,s,&status):pn_font_manage_pointer(&s->font_manage,count,px,py,event.type!=SDL_WINDOWEVENT,now,present,s,&status);
            if(consumed){
                bool active=s->toc.active?pn_toc_ui_motion_stats(&s->toc).active:pn_font_manage_motion_stats(&s->font_manage).active;
                if(event.type==SDL_MOUSEBUTTONDOWN && !active)(void)feedback_event(s,&event);
                if(!count || event.type==SDL_WINDOWEVENT){feedback_restore(s);s->feedback_tap=(pn_tap_t){0};s->feedback_release=false;}
                cancel_pointer(&input,&tap,true);if(s->toc.active)(void)pn_toc_ui_tick(&s->toc,now);else (void)pn_font_manage_tick(&s->font_manage,now);continue;
            }
        }
        if(got && !navigation_selected && !feedback_event(s,&event))continue;

        if(reading(s)){status=s->epub.impl?pn_epub_app_tick(&s->epub,now):pn_reader_app_tick(&s->reader,now);if(status!=PN_OK && status!=PN_BUSY)pn_sdl_async_title(&s->async,PN_BRAND_NAME " - 保存失败，关闭前请重试");}
        if(s->bookmarks.mode!=PN_BUI_CLOSED && !s->bookmarks.presented && now-s->ui_retry>=1000){s->ui_retry=now;status=pn_bookmark_ui_present(&s->bookmarks,present,s);}
        // 页面请求不等待下一次输入，空闲轮询也完成导航。/ Navigation requests complete during idle polling without waiting for another input.
        if(!s->locked && s->styles.request_fonts){s->styles.request_fonts=false;status=pn_font_ui_open(&s->fonts,s->pool,s->epub.impl?NULL:&s->reader,s->epub.impl?&s->epub:NULL,s->font_dir,present,s);pn_font_ui_return_to(&s->fonts,pn_style_ui_render,&s->styles);printf("font_ui open status=%d active=%d\n",status,s->fonts.active);}
        if(!s->locked && s->scoundrel.active){
            (void)pn_scoundrel_tick(&s->scoundrel,now);
            if(!s->scoundrel.presented && now-s->ui_retry>=100)(void)scoundrel_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->tsumego.active){
            (void)pn_tsumego_tick(&s->tsumego,now);
            if(!s->tsumego.presented && now-s->ui_retry>=100)(void)tsumego_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->klotski.active){
            (void)pn_klotski_tick(&s->klotski,now);
            if(!s->klotski.presented && now-s->ui_retry>=100)(void)klotski_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->xiangqi.active){
            (void)pn_xiangqi_tick(&s->xiangqi,now);
            if(!s->xiangqi.presented && now-s->ui_retry>=100)(void)xiangqi_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->nonogram.active){
            (void)pn_nonogram_tick(&s->nonogram,now);
            if(!s->nonogram.presented && now-s->ui_retry>=100)(void)nonogram_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->minesweeper.active){
            (void)pn_minesweeper_tick(&s->minesweeper,now);
            if(!s->minesweeper.presented && now-s->ui_retry>=100)(void)minesweeper_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->sokoban.active){
            (void)pn_sokoban_tick(&s->sokoban,now);
            if(!s->sokoban.presented && now-s->ui_retry>=100)(void)sokoban_draw(s,false);
            if(!got)continue;
        }
        if(!s->locked && s->sudoku.active){
            (void)pn_sudoku_tick(&s->sudoku,now);
            if(!s->sudoku.presented && now-s->ui_retry>=100)(void)sudoku_draw(s);
            if(!got)continue;
        }
        if(!got){
            if(s->jumpui.active && !s->locked){
                if(!s->jumpui.presented && now-s->ui_retry>=1000){s->ui_retry=now;(void)pn_jump_ui_present(&s->jumpui,present,s);}
                else (void)pn_jump_ui_preview_tick(&s->jumpui,now,jump_preview_present,present,s);
            }
            bool body=reading(s) && !s->toolbar && !s->footnote_ui.active && !s->styles.active && !s->fonts.active && !s->toc.active && !s->jumpui.active && s->bookmarks.mode==PN_BUI_CLOSED && s->dict_ui.mode==PN_DUI_CLOSED;
            if(!s->locked && body && s->pointer_down && input.down && !input.cancelled && !input.blocked){
                pn_reader_action_t long_action=PN_APP_OPEN;
                if(pn_reader_input_feed_timed(&input,1,input.last_x,input.last_y,true,now,&long_action) && (long_action==PN_APP_LOOKUP || long_action==PN_APP_HIGHLIGHT || long_action==PN_APP_LONG_PRESS_MENU)){
                    int lx=input.start_x,ly=input.start_y;s->pointer_down=false;cancel_pointer(&input,&tap,true);
                    status=lp_menu_open_at(s,lx,ly);s->lp_menu.tracking=status==PN_OK;
                    s->lp_menu.release_command=long_action==PN_APP_HIGHLIGHT?PN_LPM_EXCERPT:long_action==PN_APP_LOOKUP?PN_LPM_DICT:0;
                    continue;
                }
            }
            if(!body || s->locked)pn_auto_turn_stop(&s->auto_turn);
            else if(!s->pointer_down && atomic_load(&s->async.mouse)==0 && pn_auto_turn_due(&s->auto_turn,now)){
                pn_status_t ast=active_step(s,PN_APP_NEXT,now,present,s);
                pn_auto_turn_receipt(&s->auto_turn,SDL_GetTicks64(),ast==PN_OK);
                printf("auto_turn step status=%d\n",(int)ast);
                continue;
            }
            if(!s->locked && !s->pointer_down && !s->feedback_tap.down && atomic_load(&s->async.mouse)==0 && now>=font_activity && now-font_activity>=800){pn_status_t sampled=pn_font_manage_samples_idle(&s->font_manage,now,present,s);if(sampled==PN_OK)printf("font samples presented\n");}
            (void)pn_font_manage_tick(&s->font_manage,now);
            (void)pn_toc_ui_tick(&s->toc,now);
            (void)feedback_idle_tick(s,now,s->locked || body || moving.active || s->pointer_down || s->feedback_tap.down || atomic_load(&s->async.mouse)!=0);
            if(s->reader_turn_pending && (!body || s->locked)){s->reader_turn_pending=false;s->async.defer_ack=false;}
            if(s->reader_turn_pending && !s->pointer_down && atomic_load(&s->async.mouse)==0){status=active_step(s,PN_APP_NEXT,now,present,s);prefetch_work=true;if(status!=PN_BUSY){printf("library_turn pointer=0 status=%d\n",(int)status);pn_sdl_async_title(&s->async,status==PN_OK?PN_BRAND_NAME:PN_BRAND_NAME " - 操作未完成，请重试");}continue;}
            if(!s->locked && body && !s->pointer_down && atomic_load(&s->async.mouse)==0){
                pn_status_t numbering=s->epub.impl?pn_epub_app_chapter_tick(&s->epub,present,s):pn_reader_app_chapter_tick(&s->reader,present,s);
                if(numbering==PN_OK || numbering==PN_BUSY){prefetch_work=true;continue;}
                // 与设备空闲路径使用相同步数和软预算。/ Match the device idle step count and soft budget.
                uint64_t batch_started=SDL_GetTicks64();unsigned steps=0;
                do{status=s->epub.impl?pn_epub_app_prefetch(&s->epub):pn_reader_app_prefetch(&s->reader);}
                while(s->epub.impl && status==PN_OK && ++steps<32u && SDL_GetTicks64()-batch_started<8u);
                prefetch_work=status==PN_OK;if(status==PN_OK)printf("neighbor prefetch work\n");
                pn_status_t resumed;steps=0;batch_started=SDL_GetTicks64();
                do{resumed=s->epub.impl?pn_epub_app_resume_cache_idle(&s->epub):pn_reader_app_resume_cache_idle(&s->reader);}
                while(resumed==PN_BUSY && ++steps<32u && SDL_GetTicks64()-batch_started<8u);
                prefetch_work=prefetch_work || resumed==PN_BUSY;pn_status_t cached=resumed==PN_EMPTY && s->epub.impl && (pn_epub_app_cache_pending(&s->epub) || !pn_epub_app_prefetch_pending(&s->epub))?pn_epub_app_cache_idle(&s->epub,now):PN_EMPTY;if(cached==PN_OK)printf("semantic cache stored\n");
                if(now>=font_activity && now-font_activity>=300u && pn_epub_app_verify_pending(&s->epub)){
                    steps=0;batch_started=SDL_GetTicks64();
                    do{status=pn_epub_app_verify_step(&s->epub);}
                    while(status==PN_BUSY && ++steps<32u && SDL_GetTicks64()-batch_started<8u);
                    prefetch_work|=status==PN_BUSY;
                }
                if(now>=font_activity && now-font_activity>=1500u){pn_status_t recent=s->epub.impl?pn_epub_app_recent_idle(&s->epub,now):pn_reader_app_recent_idle(&s->reader,now);if(recent==PN_OK)printf("recent record stored when idle\n");
                    if(!(s->epub.impl && pn_epub_app_bootstrap_pending(&s->epub)) && !(s->epub.impl?pn_epub_app_resume_cache_pending(&s->epub):pn_reader_app_resume_cache_pending(&s->reader)) && !(s->epub.impl?pn_epub_app_prefetch_pending(&s->epub):pn_reader_app_warm_pending(&s->reader)) && (s->epub.impl?pn_epub_app_index_pending(&s->epub):pn_reader_app_index_pending(&s->reader))){pn_book_index_state_t progress;pn_status_t indexed;unsigned steps=0;uint64_t began=SDL_GetTicks64();do{indexed=s->epub.impl?pn_epub_app_index_step(&s->epub,&progress):pn_reader_app_index_step(&s->reader,&progress);}while(indexed==PN_BUSY && ++steps<PN_BOOK_INDEX_STEP_MAX && SDL_GetTicks64()-began<8);prefetch_work=prefetch_work || indexed==PN_BUSY;if(indexed==PN_OK){profile_index_flush();printf("book_index background complete pages=%u\n",progress.pages);}}
}}
            if(!s->locked && s->styles.active && !s->pointer_down && atomic_load(&s->async.mouse)==0)(void)pn_style_ui_tick(&s->styles,present,s);
            if(!s->locked && s->settings.impl && !s->pointer_down && atomic_load(&s->async.mouse)==0){
                // 与设备一样，在空闲时补交被快速触摸打断的设置帧。/ Retry an interrupted settings frame when input is idle, as on the device.
                if(s->settings.active && !s->settings.presented && now>=settings_retry_at && pn_cancel_checkpoint()==PN_OK){
                    settings_retry_at=now+1000;
                    (void)pn_settings_ui_present(&s->settings,present,s);
                }
                pn_status_t sampled=pn_settings_ui_tick(&s->settings,present,s);
                background_samples=sampled==PN_OK || sampled==PN_BUSY;
            }
            if(!s->locked && s->wallpaper.impl && !s->pointer_down && atomic_load(&s->async.mouse)==0)(void)pn_wallpaper_ui_tick(&s->wallpaper,present,s);
            if(!s->locked && !reading(s) && !s->pointer_down && atomic_load(&s->async.mouse)==0 && !s->hub && !s->files_open && !s->index && !s->search_open && !s->actions_mode && !s->stats_open && s->excerpts_ui.mode==PN_EXUI_CLOSED && !s->wallpaper.impl && !s->font_manage.impl && !s->settings.impl && now>=font_activity && now-font_activity>=80){
                // 与设备一致：真实输入已处理，安静后才到期释放，不为释放新写缓存。/ Match the device: expire only after real input is handled and quiet, without writing caches just to release them.
                if(now-font_activity>=1500)(void)pn_hot_session_expire(&s->hot,now);
                if(s->home && !s->reading_stats.loaded && s->reading_stats.media && !s->covers_dirty && s->covers && !pn_shelf_covers_pending(s->covers,s->page) && now-font_activity>=1500u && now>=s->home_stats_retry){s->home_stats_retry=now+3000u;
                    if(pn_reading_stats_load(&s->reading_stats)==PN_OK){if(draw(s)!=PN_OK)s->covers_dirty=true;printf("home statistics ready\n");}}
                if(now-font_activity>=800){
                    if(pn_hot_session_deferred_pending(&s->hot)){pn_status_t saved=pn_hot_session_deferred_idle(&s->hot,profile_clock,NULL);if(saved!=PN_OK && saved!=PN_BUSY && saved!=PN_EMPTY && saved!=PN_CANCELLED)printf("deferred save status=%d\n",(int)saved);}
                    else if(!s->entertainment){pn_status_t indexed=catalog_build_idle(s);if(indexed==PN_OK)printf("catalog index built\n");}
                }
                if(!s->entertainment && !pn_hot_session_checkpoint_pending(&s->hot)){covers_tick(s,now-font_activity>=pn_cover_idle_delay_ms(s->page));if(!pn_hot_session_deferred_pending(&s->hot))prepare_continue(s,now,font_activity);}}
            continue;}

        if(!s->scoundrel.active && !s->tsumego.active && !s->klotski.active && !s->xiangqi.active && !s->nonogram.active && !s->minesweeper.active && !s->sokoban.active && !s->sudoku.active && !s->locked && management_event(s,&event,now)){cancel_pointer(&input,&tap,true);continue;}
        if(s->locked){
            if(event.type==SDL_QUIT){running=false;continue;}
            bool double_tap=false;
            if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST)s->wake_taps=(pn_double_tap_t){0};
            if(s->gestures.double_tap_wake){
                bool motion=event.type==SDL_MOUSEMOTION && (event.motion.state&SDL_BUTTON_LMASK)!=0;
                bool button=(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP) && event.button.button==SDL_BUTTON_LEFT;
                if(motion || button){
                    bool up=event.type==SDL_MOUSEBUTTONUP;
                    double_tap=pn_double_tap_feed(&s->wake_taps,up?0:1,motion?event.motion.x:event.button.x,
                                                  motion?event.motion.y:event.button.y,up,event.common.timestamp);
                }
            }
            bool middle_hold=s->gestures.middle_hold_wake && event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_F10;
            if(middle_hold || double_tap || (event.type==SDL_KEYDOWN && !event.key.repeat && (event.key.keysym.sym==SDLK_l || event.key.keysym.sym==SDLK_RETURN || event.key.keysym.sym==SDLK_ESCAPE))){
                s->locked=false;
                if(s->scoundrel.active)status=scoundrel_draw(s,false);
                else if(s->tsumego.active)status=tsumego_draw(s,false);
                else if(s->klotski.active)status=klotski_draw(s,false);
                else if(s->xiangqi.active)status=xiangqi_draw(s,false);
                else if(s->nonogram.active)status=nonogram_draw(s,false);
                else if(s->minesweeper.active)status=minesweeper_draw(s,false);
                else if(s->sokoban.active)status=sokoban_draw(s,false);
                else if(s->sudoku.active)status=sudoku_draw(s);
                else if(s->files_open && s->file_manager){status=file_manager_paint(s);s->locked=status!=PN_OK;}
                else if(reading(s))status=s->epub.impl?pn_epub_app_resume(&s->epub,now,present,s):pn_reader_app_resume(&s->reader,now,present,s);
                else if(s->settings.impl)status=pn_settings_ui_present(&s->settings,present,s);
                else if(s->hub)status=open_hub(s);
                else status=draw(s);
                {bool in_body=reading(s) && !s->toolbar && !s->toc.active && !s->styles.active && !s->fonts.active && !s->jumpui.active && s->bookmarks.mode==PN_BUI_CLOSED && s->dict_ui.mode==PN_DUI_CLOSED && !s->footnote_ui.active && !s->lp_menu.active;
                 pn_sim_ble_resume_from_sleep(&s->ble,in_body,now);}
                printf("lock_preview wake status=%d source=%s\n",(int)status,middle_hold?"middle-hold":double_tap?"double-tap":"key");}
            continue;
        }
        if(s->scoundrel.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_scoundrel_pause(&s->scoundrel,now);if(status==PN_OK)running=false;else (void)scoundrel_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                pn_sc_screen_t scr=pn_scoundrel_screen(&s->scoundrel);
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_SC_BACK;
                else if(key==SDLK_RETURN)command=scr==PN_SC_SELECT?PN_SC_START:scr==PN_SC_CONFIRM?PN_SC_ACCEPT:scr==PN_SC_COMPLETE?PN_SC_START:PN_SC_EXIT;
                else if(key==SDLK_f)command=PN_SC_FLEE;
                else if(key==SDLK_z || key==SDLK_BACKSPACE)command=PN_SC_UNDO_MOVE;
                else if(key==SDLK_w)command=PN_SC_FIGHT_WEAPON;
                else if(key==SDLK_b)command=PN_SC_FIGHT_BARE;
                else if(key==SDLK_r)command=PN_SC_RESTART;
                else if(key==SDLK_c)command=PN_SC_CLEAN;
                else if(key==SDLK_p)command=PN_SC_CHOOSE;
                else if(key>=SDLK_1 && key<=SDLK_4)command=scr==PN_SC_SELECT?(key<=SDLK_2?PN_SC_MODE_BASE+(int)(key-SDLK_1):0):PN_SC_SLOT_BASE+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){int target=pn_scoundrel_hit(&s->scoundrel,x,y);(void)pn_tap_feed(&tap,1,target>0?target:-1,true,&command);if(up){(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){cancel_pointer(&input,&tap,true);s->pointer_down=false;}
            if(command>0){status=pn_scoundrel_event(&s->scoundrel,command,now);printf("scoundrel command=%d status=%d\n",command,status);if(!s->scoundrel.active){pn_scoundrel_close(&s->scoundrel);status=game_return_to_entertainment(s);}else if(!s->scoundrel.presented)status=scoundrel_draw(s,command==PN_SC_CLEAN);}
            continue;
        }
        if(s->tsumego.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_tsumego_pause(&s->tsumego,now);if(status==PN_OK)running=false;else (void)tsumego_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                pn_tg_screen_t scr=pn_tsumego_screen(&s->tsumego);
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_TG_BACK;
                else if(key==SDLK_RETURN)command=scr==PN_TG_SELECT?PN_TG_START:scr==PN_TG_CONFIRM?PN_TG_ACCEPT:scr==PN_TG_COMPLETE?PN_TG_NEXT:PN_TG_EXIT;
                else if(key==SDLK_SPACE)command=PN_TG_ACTIVATE;
                else if(key==SDLK_UP)command=PN_TG_UP;else if(key==SDLK_DOWN)command=PN_TG_DOWN;
                else if(key==SDLK_LEFT)command=scr==PN_TG_SELECT?PN_TG_PREV_LEVEL:PN_TG_LEFT;
                else if(key==SDLK_RIGHT)command=scr==PN_TG_SELECT?PN_TG_NEXT_LEVEL:PN_TG_RIGHT;
                else if(key==SDLK_z || key==SDLK_BACKSPACE)command=PN_TG_UNDO_MOVE;
                else if(key==SDLK_h)command=PN_TG_HINT;else if(key==SDLK_r)command=PN_TG_RESTART;
                else if(key==SDLK_c)command=PN_TG_CLEAN;else if(key==SDLK_p)command=PN_TG_CHOOSE;
                else if(key>=SDLK_1 && key<=SDLK_3)command=PN_TG_TIER+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){int target=pn_tsumego_hit(&s->tsumego,x,y);(void)pn_tap_feed(&tap,1,target>0?target:-1,true,&command);if(up){(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){cancel_pointer(&input,&tap,true);s->pointer_down=false;}
            if(command>0){status=pn_tsumego_event(&s->tsumego,command,now);printf("tsumego command=%d status=%d\n",command,status);if(!s->tsumego.active){pn_tsumego_close(&s->tsumego);status=game_return_to_entertainment(s);}else if(!s->tsumego.presented)status=tsumego_draw(s,command==PN_TG_CLEAN);}
            continue;
        }
        if(s->klotski.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_klotski_pause(&s->klotski,now);if(status==PN_OK)running=false;else (void)klotski_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                pn_kl_screen_t scr=pn_klotski_screen(&s->klotski);
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_KL_BACK;
                else if(key==SDLK_RETURN)command=scr==PN_KL_SELECT?PN_KL_START:scr==PN_KL_CONFIRM?PN_KL_ACCEPT:scr==PN_KL_COMPLETE?PN_KL_NEXT:PN_KL_EXIT;
                else if(key==SDLK_SPACE)command=PN_KL_ACTIVATE;
                else if(key==SDLK_UP)command=PN_KL_UP;else if(key==SDLK_DOWN)command=PN_KL_DOWN;
                else if(key==SDLK_LEFT)command=scr==PN_KL_SELECT?PN_KL_PREV_LEVEL:PN_KL_LEFT;
                else if(key==SDLK_RIGHT)command=scr==PN_KL_SELECT?PN_KL_NEXT_LEVEL:PN_KL_RIGHT;
                else if(key==SDLK_z || key==SDLK_BACKSPACE)command=PN_KL_UNDO_MOVE;
                else if(key==SDLK_h)command=PN_KL_HINT;else if(key==SDLK_r)command=PN_KL_RESTART;
                else if(key==SDLK_c)command=PN_KL_CLEAN;else if(key==SDLK_p)command=PN_KL_CHOOSE;
                else if(key>=SDLK_1 && key<=SDLK_3)command=PN_KL_TIER+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){(void)pn_klotski_touch(&s->klotski,1,x,y,true);if(up){command=pn_klotski_touch(&s->klotski,0,x,y,true);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){(void)pn_klotski_touch(&s->klotski,0,0,0,false);(void)pn_klotski_touch(&s->klotski,0,0,0,true);s->pointer_down=false;}
            if(command>0){status=pn_klotski_event(&s->klotski,command,now);printf("klotski command=%d status=%d\n",command,status);if(!s->klotski.active){pn_klotski_close(&s->klotski);status=game_return_to_entertainment(s);}else if(!s->klotski.presented)status=klotski_draw(s,command==PN_KL_CLEAN);}
            continue;
        }
        if(s->xiangqi.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_xiangqi_pause(&s->xiangqi,now);if(status==PN_OK)running=false;else (void)xiangqi_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                pn_xq_screen_t scr=pn_xiangqi_screen(&s->xiangqi);
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_XQ_BACK;
                else if(key==SDLK_RETURN)command=scr==PN_XQ_SELECT?PN_XQ_START:scr==PN_XQ_CONFIRM?PN_XQ_ACCEPT:PN_XQ_EXIT;
                else if(key==SDLK_SPACE)command=PN_XQ_ACTIVATE;
                else if(key==SDLK_UP)command=PN_XQ_UP;else if(key==SDLK_DOWN)command=PN_XQ_DOWN;
                else if(key==SDLK_LEFT)command=scr==PN_XQ_SELECT?PN_XQ_PREV_LEVEL:PN_XQ_LEFT;
                else if(key==SDLK_RIGHT)command=scr==PN_XQ_SELECT?PN_XQ_NEXT_LEVEL:PN_XQ_RIGHT;
                else if(key==SDLK_z || key==SDLK_BACKSPACE)command=PN_XQ_UNDO_MOVE;
                else if(key==SDLK_h)command=PN_XQ_HINT;else if(key==SDLK_r)command=PN_XQ_RESTART;
                else if(key==SDLK_c)command=PN_XQ_CLEAN;else if(key==SDLK_p)command=PN_XQ_CHOOSE;
                else if(key>=SDLK_1 && key<=SDLK_3)command=PN_XQ_TIER+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){int target=pn_xiangqi_hit(&s->xiangqi,x,y);(void)pn_tap_feed(&tap,1,target>0?target:-1,true,&command);if(up){(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){cancel_pointer(&input,&tap,true);s->pointer_down=false;}
            if(command>0){status=pn_xiangqi_event(&s->xiangqi,command,now);printf("xiangqi command=%d status=%d\n",command,status);if(!s->xiangqi.active){pn_xiangqi_close(&s->xiangqi);status=game_return_to_entertainment(s);}else if(!s->xiangqi.presented)status=xiangqi_draw(s,command==PN_XQ_CLEAN);}
            continue;
        }
        if(s->nonogram.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_nonogram_pause(&s->nonogram,now);if(status==PN_OK)running=false;else (void)nonogram_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                pn_no_screen_t scr=pn_nonogram_screen(&s->nonogram);
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_NO_BACK;
                else if(key==SDLK_RETURN)command=scr==PN_NO_SELECT?PN_NO_START:scr==PN_NO_CONFIRM?PN_NO_ACCEPT:scr==PN_NO_COMPLETE?PN_NO_NEXT:PN_NO_EXIT;
                else if(key==SDLK_SPACE){const pn_no_state_t *q=pn_nonogram_state(&s->nonogram);if(q && scr==PN_NO_PLAY)command=PN_NO_CELL+(int)q->selected;}
                else if(key==SDLK_LEFT && scr==PN_NO_SELECT)command=PN_NO_PREV_LEVEL;
                else if(key==SDLK_RIGHT && scr==PN_NO_SELECT)command=PN_NO_NEXT_LEVEL;
                else if(key==SDLK_f)command=PN_NO_FILL_MODE;else if(key==SDLK_x)command=PN_NO_CROSS_MODE;
                else if(key==SDLK_z || key==SDLK_BACKSPACE)command=PN_NO_UNDO_MOVE;
                else if(key==SDLK_h)command=PN_NO_HINT;else if(key==SDLK_r)command=PN_NO_RESTART;
                else if(key==SDLK_c)command=PN_NO_CLEAN;else if(key==SDLK_p)command=PN_NO_CHOOSE;
                else if(key>=SDLK_1 && key<=SDLK_3)command=PN_NO_TIER+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){(void)pn_nonogram_touch(&s->nonogram,1,x,y,true);if(up){command=pn_nonogram_touch(&s->nonogram,0,x,y,true);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){(void)pn_nonogram_touch(&s->nonogram,0,0,0,false);(void)pn_nonogram_touch(&s->nonogram,0,0,0,true);s->pointer_down=false;}
            if(command>0){status=pn_nonogram_event(&s->nonogram,command,now);printf("nonogram command=%d status=%d\n",command,status);if(!s->nonogram.active){pn_nonogram_close(&s->nonogram);status=game_return_to_entertainment(s);}else if(!s->nonogram.presented)status=nonogram_draw(s,command==PN_NO_CLEAN);}
            continue;
        }
        if(s->minesweeper.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_minesweeper_pause(&s->minesweeper,now);if(status==PN_OK)running=false;else (void)minesweeper_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_MI_BACK;
                else if(key==SDLK_RETURN)command=pn_minesweeper_screen(&s->minesweeper)==PN_MI_SELECT?PN_MI_START:PN_MI_EXIT;
                else if(key==SDLK_f){const pn_mi_state_t *q=pn_minesweeper_state(&s->minesweeper);command=q && q->flag_mode?PN_MI_REVEAL_MODE:PN_MI_FLAG_MODE;}
                else if(key==SDLK_r)command=PN_MI_NEW;
                else if(key==SDLK_c)command=PN_MI_CLEAN;
                else if(key>=SDLK_1 && key<=SDLK_3)command=PN_MI_TIER+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){int target=pn_minesweeper_hit(&s->minesweeper,x,y);(void)pn_tap_feed(&tap,1,target>0?target:-1,true,&command);if(up){(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){cancel_pointer(&input,&tap,true);s->pointer_down=false;}
            if(command>0){status=pn_minesweeper_event(&s->minesweeper,command,now);printf("minesweeper command=%d status=%d\n",command,status);if(!s->minesweeper.active){pn_minesweeper_close(&s->minesweeper);status=game_return_to_entertainment(s);}else if(!s->minesweeper.presented)status=minesweeper_draw(s,command==PN_MI_CLEAN);}
            continue;
        }
        if(s->sokoban.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_sokoban_pause(&s->sokoban,now);if(status==PN_OK)running=false;else (void)sokoban_draw(s,false);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_SO_BACK;
                else if(key==SDLK_RETURN)command=pn_sokoban_screen(&s->sokoban)==PN_SO_SELECT?PN_SO_START:PN_SO_EXIT;
                else if(key==SDLK_UP)command=PN_SO_UP;else if(key==SDLK_RIGHT)command=PN_SO_RIGHT;else if(key==SDLK_DOWN)command=PN_SO_DOWN;else if(key==SDLK_LEFT)command=PN_SO_LEFT;
                else if(key==SDLK_z || key==SDLK_BACKSPACE)command=PN_SO_UNDO_MOVE;
                else if(key==SDLK_r)command=PN_SO_RESTART;else if(key==SDLK_c)command=PN_SO_CLEAN;else if(key==SDLK_p)command=PN_SO_CHOOSE;
                else if(key>=SDLK_1 && key<=SDLK_3)command=PN_SO_TIER+(int)(key-SDLK_1);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){(void)pn_sokoban_touch(&s->sokoban,1,x,y,true);if(up){command=pn_sokoban_touch(&s->sokoban,0,x,y,true);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){(void)pn_sokoban_touch(&s->sokoban,0,0,0,false);(void)pn_sokoban_touch(&s->sokoban,0,0,0,true);s->pointer_down=false;}
            if(command>0){status=pn_sokoban_event(&s->sokoban,command,now);printf("sokoban command=%d status=%d\n",command,status);if(!s->sokoban.active){pn_sokoban_close(&s->sokoban);status=game_return_to_entertainment(s);}else if(!s->sokoban.presented)status=sokoban_draw(s,command==PN_SO_CLEAN);}
            continue;
        }
        if(s->sudoku.active){
            int command=0;
            if(event.type==SDL_QUIT){status=pn_sudoku_pause(&s->sudoku,now);if(status==PN_OK)running=false;else (void)sudoku_draw(s);continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_l){status=lock_preview(s,now);continue;}
                if(key==SDLK_ESCAPE)command=PN_SU_BACK;
                else if(key>=SDLK_1 && key<=SDLK_9)command=PN_SU_DIGIT+(int)(key-SDLK_0);
                else if(key==SDLK_BACKSPACE || key==SDLK_DELETE)command=PN_SU_ERASE;
                else if(key==SDLK_n)command=PN_SU_NOTES;
                else if(key==SDLK_z)command=PN_SU_UNDO;
                else if(key==SDLK_RETURN)command=PN_SU_EXIT;
                else if(key==SDLK_LEFT || key==SDLK_RIGHT || key==SDLK_UP || key==SDLK_DOWN){const pn_sudoku_state_t *q=pn_sudoku_state(&s->sudoku);if(q)command=PN_SU_CELL+(q->selected+81+(key==SDLK_LEFT?-1:key==SDLK_RIGHT?1:key==SDLK_UP?-9:9))%81;}
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;
                if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
                if(s->pointer_down){int target=pn_sudoku_hit(&s->sudoku,x,y);(void)pn_tap_feed(&tap,1,target>0?target:-1,true,&command);if(up){(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);s->pointer_down=false;}}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){cancel_pointer(&input,&tap,true);s->pointer_down=false;}
            if(command>0){status=pn_sudoku_event(&s->sudoku,command,now);printf("sudoku command=%d status=%d dirty=%d\n",command,status,pn_sudoku_dirty(&s->sudoku));if(!s->sudoku.active){pn_sudoku_close(&s->sudoku);status=game_return_to_entertainment(s);}else if(!s->sudoku.presented)status=sudoku_draw(s);}
            continue;
        }
        if(font_modal(&s->fonts,&event,now,present,s,&tap,&s->font_pointer,atomic_load(&s->async.mouse))){if(!s->fonts.active){bool returned=s->fonts.return_presented;pn_font_ui_close(&s->fonts);if(s->styles.active){if(returned){s->styles.presented=true;s->styles.preview=false;}else (void)pn_style_ui_present(&s->styles,present,s);}}continue;}

        if(event.type==SDL_KEYDOWN || event.type==SDL_TEXTINPUT)s->pointer_down=false;
        if(s->toc.active && event.type!=SDL_QUIT){
            if(!s->toc.presented && now-s->ui_retry>=1000){s->ui_retry=now;(void)pn_toc_ui_present(&s->toc,present,s);}
            int command=event.type==SDL_KEYDOWN && !event.key.repeat?toc_key(&s->toc,event.key.keysym.sym):-1;
            if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                if(event.type==SDL_MOUSEBUTTONDOWN && event.button.button==SDL_BUTTON_LEFT)s->toc_pointer=true;
                if((event.type!=SDL_MOUSEMOTION && event.button.button!=SDL_BUTTON_LEFT) || !s->toc_pointer)continue;
                bool motion=event.type==SDL_MOUSEMOTION;int target=pn_toc_ui_hit(&s->toc,motion?event.motion.x:event.button.x,motion?event.motion.y:event.button.y);
                (void)pn_tap_feed(&tap,1,target,true,&command);
                if(event.type==SDL_MOUSEBUTTONUP){s->toc_pointer=false;(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){s->toc_pointer=false;int ignored;(void)pn_tap_feed(&tap,1,-1,false,&ignored);}
            if(command>=0){if(event.type==SDL_KEYDOWN)s->toc_pointer=false;status=pn_toc_ui_event(&s->toc,command,now,present,s);toc_report(&s->toc,command,status);cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);}continue;
        }
        if(s->dict_ui.mode!=PN_DUI_CLOSED){
            int command=-1;
            if(event.type==SDL_QUIT){pn_dict_ui_close(&s->dict_ui);s->dict_pointer=false;if(reading(s)){status=return_to_shelf(s,now);}if(!reading(s))running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_ESCAPE)command=PN_DUI_BACK;
                else if(s->dict_ui.mode==PN_DUI_RESULT && (key==SDLK_LEFT || key==SDLK_PAGEUP))command=PN_DUI_PREV_PAGE;
                else if(s->dict_ui.mode==PN_DUI_RESULT && (key==SDLK_RIGHT || key==SDLK_PAGEDOWN))command=PN_DUI_NEXT_PAGE;
                else if(s->dict_ui.mode==PN_DUI_PICKER && key==SDLK_RETURN)command=PN_DUI_PICKER_DONE;
                else if(s->dict_ui.mode==PN_DUI_PICKER && (key==SDLK_LEFT || key==SDLK_PAGEUP))command=PN_DUI_PICKER_PREV;
                else if(s->dict_ui.mode==PN_DUI_PICKER && (key==SDLK_RIGHT || key==SDLK_PAGEDOWN))command=PN_DUI_PICKER_NEXT;
                else if(s->dict_ui.mode==PN_DUI_SEARCH && key==SDLK_RETURN)command=PN_DUI_SEARCH_GO;
                else if(s->dict_ui.mode==PN_DUI_SEARCH && key==SDLK_BACKSPACE)command=PN_DUI_KB_ENCODE(PN_KB_DELETE);
            }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                // 仅响应弹窗打开之后的新左键按下，避免正文长按弹卡后松手立即触发点外关闭。
                // Only handle fresh left presses that started while the popup was open, so releasing a long-press never dismisses it.
                if(event.type==SDL_MOUSEBUTTONDOWN && event.button.button==SDL_BUTTON_LEFT)s->dict_pointer=true;
                if((event.type!=SDL_MOUSEMOTION && event.button.button!=SDL_BUTTON_LEFT) || !s->dict_pointer)continue;
                bool motion=event.type==SDL_MOUSEMOTION;
                int target=pn_dict_ui_hit(&s->dict_ui,motion?event.motion.x:event.button.x,motion?event.motion.y:event.button.y);
                (void)pn_tap_feed(&tap,1,target,true,&command);
                if(event.type==SDL_MOUSEBUTTONUP){s->dict_pointer=false;(void)pn_tap_feed(&tap,0,-1,true,&command);(void)pn_tap_feed(&tap,0,-1,true,&command);}
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){
                s->dict_pointer=false;int ignored;(void)pn_tap_feed(&tap,1,-1,false,&ignored);
            }
            if(command>=0){if(event.type==SDL_KEYDOWN)s->dict_pointer=false;status=pn_dict_ui_event(&s->dict_ui,command,now,present,s);printf("dict_ui command=%d status=%d mode=%d\n",command,(int)status,(int)s->dict_ui.mode);cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);}
            continue;
        }
        if(s->footnote_ui.active){
            int command=-1;
            if(event.type==SDL_QUIT){pn_footnote_ui_close(&s->footnote_ui);if(reading(s)){status=return_to_shelf(s,now);}if(!reading(s))running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_ESCAPE)command=PN_FNUI_CLOSE;
                else if(key==SDLK_LEFT || key==SDLK_PAGEUP)command=PN_FNUI_PREV;
                else if(key==SDLK_RIGHT || key==SDLK_PAGEDOWN)command=PN_FNUI_NEXT;
                else if(key==SDLK_RETURN)command=PN_FNUI_JUMP;
            }else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT){
                command=pn_footnote_ui_hit(&s->footnote_ui,event.button.x,event.button.y);
            }
            if(command==PN_FNUI_CLOSE || command==PN_FNUI_DISMISS)status=footnote_close(s,true);
            else if(command==PN_FNUI_PREV || command==PN_FNUI_BODY_PREV){if(pn_footnote_ui_step(&s->footnote_ui,-1)==PN_OK)status=footnote_present(s);}
            else if(command==PN_FNUI_NEXT || command==PN_FNUI_BODY_NEXT){if(pn_footnote_ui_step(&s->footnote_ui,1)==PN_OK)status=footnote_present(s);}
            else if(command==PN_FNUI_JUMP)status=footnote_jump(s,now);
            if(command>=0)cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);
            continue;
        }
        if(s->lp_menu.active){
            int command=-1;
            if(event.type==SDL_QUIT){s->lp_menu.active=false;s->lp_menu_pointer=false;if(reading(s)){status=return_to_shelf(s,now);}if(!reading(s))running=false;continue;}
            if(s->lp_menu.tracking){
                if(event.type==SDL_MOUSEMOTION && (event.motion.state&SDL_BUTTON_LMASK)){lp_menu_drag(s,event.motion.x,event.motion.y);continue;}
                if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT){
                    lp_menu_drag(s,event.button.x,event.button.y);s->lp_menu.tracking=false;command=s->lp_menu.release_command;
                }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){s->lp_menu.tracking=false;command=PN_LPM_DISMISS;}
            }
            if(event.type==SDL_KEYDOWN && !event.key.repeat){
                SDL_Keycode key=event.key.keysym.sym;
                if(key==SDLK_ESCAPE)command=PN_LPM_DISMISS;
                else if(key==SDLK_e)command=PN_LPM_EXCERPT;
                else if(key==SDLK_d)command=PN_LPM_DICT;
            }else if(event.type==SDL_MOUSEBUTTONDOWN && event.button.button==SDL_BUTTON_LEFT){
                s->lp_menu_pointer=true;
            }else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT && s->lp_menu_pointer){
                s->lp_menu_pointer=false;
                command=pn_lp_menu_hit(&s->lp_menu,event.button.x,event.button.y);
            }
            if(command==PN_LPM_DISMISS)status=lp_menu_close(s,true);
            else if(command==PN_LPM_EXCERPT){
                int ax=s->lp_menu.anchor_x,ay=s->lp_menu.anchor_y;
                s->lp_menu.active=false;s->lp_menu_pointer=false;
                bool added=false;
                status=s->lp_menu.dragged?(s->epub.impl?pn_epub_app_toggle_selection(&s->epub,&s->lp_menu.selected,now,present,s,&added,NULL,0):pn_reader_app_toggle_selection(&s->reader,&s->lp_menu.selected,now,present,s,&added,NULL,0)):s->epub.impl?pn_epub_app_highlight_toggle(&s->epub,ax,ay,now,present,s,&added,NULL,0)
                    :pn_reader_app_highlight_toggle(&s->reader,ax,ay,now,present,s,&added,NULL,0);
                if(status!=PN_OK && s->page_px){pn_frame_t frame;if(pn_frame_bind(&frame,s->page_px,342u*1216u,pn_ui_width(),pn_ui_height()))(void)present_raw(s,&frame);}
                printf("lp_menu excerpt added=%d status=%d\n",(int)added,(int)status);
            }else if(command==PN_LPM_DICT){
                int ax=s->lp_menu.anchor_x,ay=s->lp_menu.anchor_y;
                s->lp_menu.active=false;s->lp_menu_pointer=false;
                status=dict_open_selection(s,ax,ay,false,s->lp_menu.dragged?&s->lp_menu.selected:NULL);
            }
            if(command>=0)cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);
            continue;
        }
        if(s->jumpui.active){
            // 跳转面板：Esc取消，Enter跳转，左右键±1，上下翻页键±大步；鼠标松开命中。/ Jump panel: Esc cancels, Enter jumps, left/right step by 1, page keys by the large step; mouse release hits.
            int command=-1;
            if(event.type==SDL_KEYDOWN && !event.key.repeat){SDL_Keycode key=event.key.keysym.sym;
                command=key==SDLK_ESCAPE?PN_JUI_CANCEL:key==SDLK_RETURN?PN_JUI_CONFIRM:key==SDLK_LEFT?PN_JUI_STEP+1:key==SDLK_RIGHT?PN_JUI_STEP+2:key==SDLK_PAGEUP?PN_JUI_STEP:key==SDLK_PAGEDOWN?PN_JUI_STEP+3:-1;}
            else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
                bool motion=event.type==SDL_MOUSEMOTION,up=event.type==SDL_MOUSEBUTTONUP;
                if(motion || event.button.button==SDL_BUTTON_LEFT)
                    command=pn_jump_ui_pointer(&s->jumpui,motion?PN_JUI_POINTER_MOVE:up?PN_JUI_POINTER_END:PN_JUI_POINTER_START,
                                               motion?event.motion.x:event.button.x,motion?event.motion.y:event.button.y,up);
            }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST)
                (void)pn_jump_ui_pointer(&s->jumpui,PN_JUI_POINTER_CANCEL,0,0,false);
            if(command>=0){
                if(command==PN_JUI_CONFIRM || command==PN_JUI_CANCEL)pn_async_set_view(&s->async.input,17,false);
                status=pn_tap_track(command)?PN_OK:pn_jump_ui_event(&s->jumpui,command,now,present,s);
                printf("jump_ui command=%d status=%d active=%d draft=%u\n",command,(int)status,(int)s->jumpui.active,s->jumpui.draft);
                cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);
            }
            continue;
        }
        if(s->styles.active){
            if(!s->styles.presented && now-s->ui_retry>=1000){s->ui_retry=now;(void)pn_style_ui_present(&s->styles,present,s);}
            int command=event.type==SDL_KEYDOWN && !event.key.repeat?style_key(&s->styles,event.key.keysym.sym):-1;
            if(command>=0){status=layout_event(s,command,now);cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);continue;}
        }
        if(s->bookmarks.mode!=PN_BUI_CLOSED){
            int command=event.type==SDL_KEYDOWN && !event.key.repeat?bookmark_key(&s->bookmarks,event.key.keysym.sym):event.type==SDL_TEXTINPUT && s->bookmarks.mode==PN_BUI_RENAME?PN_BUI_TEXT:-1;
            if(command>=0){status=pn_bookmark_ui_event(&s->bookmarks,command,event.type==SDL_TEXTINPUT?event.text.text:NULL,now,present,s);bookmark_report(&s->bookmarks,command,status);cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);continue;}
        }
        bool bars_hidden=reading(s) && (s->epub.impl?pn_epub_app_bars_hidden(&s->epub):s->reader.impl?pn_reader_app_bars_hidden(&s->reader):false);
        pn_style_t read_style={0};
        bool has_read_style=reading(s) && ((s->epub.impl?pn_epub_app_style_get(&s->epub,&read_style):s->reader.impl?pn_reader_app_style_get(&s->reader,&read_style):PN_EMPTY)==PN_OK);
        int rail_left=0,rail_right=0;
        if(has_read_style && read_style.vertical)pn_reader_bar_rail_insets(&read_style,&rail_left,&rail_right);
        input.config=(pn_reader_input_config_t){.left_hand=(s->input_flags&PN_INPUT_LEFT_HAND)!=0,.no_swipe=(s->input_flags&PN_INPUT_NO_SWIPE)!=0,.no_edge_tap=(s->input_flags&PN_INPUT_NO_EDGE_TAP)!=0,.no_keys=(s->input_flags&PN_INPUT_NO_KEYS)!=0,.vertical_turn=s->vertical_turn,.full_screen=bars_hidden,.vertical_layout=has_read_style && read_style.vertical,.left_bar=(uint16_t)rail_left,.right_bar=(uint16_t)rail_right,.use_gestures=true,.gestures=s->gestures};
        if(s->actions_mode){
            // 书籍操作面板：鼠标松开命中，Esc取消。/ Book actions sheet: mouse release hits, Esc cancels.
            int hit=-1;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)hit=PN_BA_CANCEL;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)hit=pn_book_actions_hit(&s->actions,event.button.x,event.button.y);
            if(hit<0)continue;
            if(hit==PN_BA_CANCEL){if(s->actions.confirming)s->actions.confirming=false;else s->actions_mode=false;status=draw(s);}
            else if(hit==PN_BA_DELETE || hit==PN_BA_HISTORY){s->actions.history=hit==PN_BA_HISTORY;s->actions.confirming=true;s->actions.notice=NULL;status=draw(s);}
            else if(hit==PN_BA_FAVORITE){
                pn_media_lease_t lease;bool now=s->actions.favorite;status=pn_media_acquire(&s->state_media,PN_MEDIA_WRITE,&lease);
                if(status==PN_OK){pn_journal_files_t files;pn_journal_io_t io;status=pn_favorites_files(&files,&s->state_media,&lease,s->state_dir,&io);if(status==PN_OK)status=pn_favorites_toggle(&io,s->pool,s->actions.item.path,&now);(void)pn_media_release(&s->state_media,&lease);}
                if(status==PN_OK)s->actions.favorite=now;
                s->favorites_valid=false;
                s->actions.notice=status==PN_OK?(now?"已加入收藏":"已取消收藏"):status==PN_LIMIT?"收藏最多 50 本":"保存失败，请重试";(void)draw(s);
            }
            else if(hit==PN_BA_MARK_READ){
                pn_media_lease_t lease;status=pn_media_acquire(&s->state_media,PN_MEDIA_WRITE,&lease);
                bool auto_done=(s->actions.item.identified || s->actions.item.has_progress) && s->actions.item.progress==10000u;
                bool want_read=!s->actions.read_done;
                pn_read_mark_t next_state=want_read?(auto_done?PN_READ_MARK_AUTO:PN_READ_MARK_READ):(auto_done?PN_READ_MARK_UNREAD:PN_READ_MARK_AUTO);
                if(status==PN_OK){pn_journal_files_t files;pn_journal_io_t io;status=pn_read_marks_files(&files,&s->state_media,&lease,s->state_dir,&io);if(status==PN_OK)status=pn_read_marks_set(&io,s->pool,s->actions.item.path,next_state);(void)pn_media_release(&s->state_media,&lease);}
                if(status==PN_OK)s->actions.read_done=want_read;
                s->read_marks_valid=false;
                s->actions.notice=status==PN_OK?(want_read?"已标记为已读":"已标记为未读"):status==PN_LIMIT?"手动标记最多 64 本":"保存失败，请重试";(void)draw(s);
            }
            else if(hit==PN_BA_CONFIRM && s->actions.confirming && s->actions.history){
                status=pn_hot_session_drop_for_switch(&s->hot);
                pn_book_id_t id;pn_media_lease_t lease={0};
                if(status==PN_OK)status=pn_media_acquire(&s->media,PN_MEDIA_READ,&lease);
                if(status==PN_OK)status=pn_identity_file_pooled(s->pool,&s->media,&lease,s->actions.item.path,UINT64_MAX,&id);
                if(lease.ticket)(void)pn_media_release(&s->media,&lease);
                if(status==PN_OK && !s->reading_stats.media)status=pn_reading_stats_init(&s->reading_stats,&s->state_media,s->state_dir);
                if(status==PN_OK)status=pn_reading_history_clear(&s->reading_stats,s->pool,&id,s->actions.item.path,pn_book_is_archive(s->actions.item.format),now);
                s->recent_loaded=s->read_marks_valid=false;
                if(status==PN_OK){
                    if(s->last_read_known && !memcmp(&s->last_read.expected,&id,sizeof id))s->last_read_known=false;
                    if(!memcmp(&s->bookmark_lock_item.expected,&id,sizeof id)){s->bookmark_lock=(pn_bookmark_lock_t){.battery=-1};s->bookmark_lock_item=(pn_catalog_item_t){0};}
                    s->actions_mode=false;status=page(s,false,true);
                }else{s->actions.notice="阅读记录未完全清除，请重试";(void)draw(s);}
            }
            else if(hit==PN_BA_CONFIRM && s->actions.confirming){
                // 先绘制loading遮罩，再归还媒体只读消费者并删除文件。
                // Present the loading overlay before releasing media read consumers and deleting the file.
                s->actions.deleting=true;s->actions.notice=NULL;(void)draw(s);
                pn_cover_work_abort(&s->cover_work);
                pn_media_lease_t lease={0};status=pn_hot_session_drop_for_switch(&s->hot);
                if(status==PN_OK){status=retire_font(s,false);if(status==PN_OK)status=pn_media_acquire(&s->media,PN_MEDIA_WRITE,&lease);}
                if(status==PN_OK){if(remove(s->actions.item.path)!=0)status=PN_IO;else{pn_catalog_index_invalidate(&s->catalog_index);s->recent_loaded=false;if(s->covers)s->covers->has_last=false;}(void)pn_media_release(&s->media,&lease);}
                system_font_ready(s);
                if(!s->font.impl){pn_text_source_t source=pn_font_builtin_source();(void)pn_font_open(&s->font,s->pool,&source,24);}
                s->actions.deleting=false;
                if(status==PN_OK){s->actions_mode=false;status=page(s,false,true);}else{s->actions.notice="删除失败，文件仍保留";(void)draw(s);}
            }
            else if(hit==PN_BA_OPEN){pn_catalog_item_t *book=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *book);s->actions_mode=false;if(book){*book=s->actions.item;status=open_item(s,book,now);pn_free(book);}}
            printf("actions command=%d status=%d active=%d favorite=%d\n",hit,(int)status,(int)s->actions_mode,(int)s->actions.favorite);
            continue;
        }
        if(s->stats_open){
            int hit=-1;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)hit=PN_STATS_BACK;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)hit=pn_stats_view_hit(event.button.x,event.button.y);
            if(hit==PN_STATS_BACK){s->stats_open=false;s->home=true;status=page(s,false,true);printf("stats_view closed status=%d\n",(int)status);}
            continue;
        }
        if(s->excerpts_ui.mode!=PN_EXUI_CLOSED){
            int hit=-1;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)hit=PN_EXUI_BACK;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)hit=pn_excerpts_ui_hit(&s->excerpts_ui,event.button.x,event.button.y);
            if(hit>=0){
                pn_status_t es=pn_excerpts_ui_event(&s->excerpts_ui,hit);
                if(s->excerpts_ui.motto_changed){s->excerpts_ui.motto_changed=false;if(s->state_dir)(void)pn_home_prefs_load_dir(&s->state_media,s->state_dir,&s->home_prefs);pn_w_set_brand(s->home_prefs.header);pn_w_set_system_size(s->home_prefs.ui_size);pn_w_set_system_depth(s->home_prefs.ui_depth);}
                if(s->excerpts_ui.mode==PN_EXUI_CLOSED){s->home=false;status=page(s,false,true);}
                else if(s->excerpts_ui.open_request){
                    pn_catalog_item_t *book=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *book);
                    if(book){
                        memset(book,0,sizeof *book);
                        snprintf(book->path,sizeof book->path,"%s",s->excerpts_ui.open_path);
                        const char *slash=strrchr(book->path,'/');
                        const char *bname=slash?slash+1:book->path;
                        size_t bnl=strlen(bname);if(bnl>=sizeof book->name)bnl=sizeof book->name-1u;
                        memcpy(book->name,bname,bnl);book->name[bnl]=0;
                        book->format=pn_cbz_path(book->path)?PN_BOOK_CBZ:s->excerpts_ui.open_is_epub?PN_BOOK_EPUB:PN_BOOK_TXT;
                        book->identified=true;book->expected=s->excerpts_ui.open_book;
                        uint64_t hl_id=s->excerpts_ui.open_highlight_id;
                        pn_excerpts_ui_close(&s->excerpts_ui);
                        s->pending_highlight_jump_id=hl_id;
                        status=open_item(s,book,now);
                        pn_free(book);
                    }
                }else if(es==PN_OK)status=render_excerpts(s);
            }
            continue;
        }
        if(s->files_open && s->file_manager){
            int hit=-1;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_l){
                status=lock_preview(s,now);continue;
            }
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)
                hit=s->file_manager->view==PN_FM_VIEW_CONFIRM?PN_FM_CONFIRM_CANCEL:s->file_manager->view==PN_FM_VIEW_ACTIONS?PN_FM_ACT_CANCEL:PN_FM_BACK;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)
                hit=pn_file_manager_hit(s->file_manager,event.button.x,event.button.y);
            if(hit>=0){
                pn_file_manager_t *fm=s->file_manager;
                fm->notice[0]=0;
                if(fm->view==PN_FM_VIEW_ROOT){
                    if(hit==PN_FM_BACK){bool home=fm->return_home;file_manager_close(s);if(home){s->home=true;status=page(s,false,true);}else status=open_hub(s);}
                    else if(hit==PN_FM_EXT_OPEN){fm->scan_dirs=s->scan_dirs;fm->ext_cat=0;fm->view=PN_FM_VIEW_EXT_LIST;status=file_manager_paint(s);}
                    else if(hit>=PN_FM_CAT_BASE && hit<PN_FM_CAT_BASE+(int)PN_FM_CAT_COUNT){fm->category=(unsigned)(hit-PN_FM_CAT_BASE);fm->subpath[0]=0;fm->page=0;fm->view=PN_FM_VIEW_LIST;status=file_manager_refresh(s);}
                }else if(fm->view==PN_FM_VIEW_EXT_LIST){
                    if(hit==PN_FM_BACK){fm->view=PN_FM_VIEW_ROOT;status=file_manager_refresh(s);}
                    else if(hit>=PN_FM_EXT_CAT_BASE && hit<PN_FM_EXT_CAT_BASE+(int)PN_SCAN_CAT_COUNT){fm->ext_cat=(unsigned)(hit-PN_FM_EXT_CAT_BASE);status=file_manager_paint(s);}
                    else if(hit==PN_FM_EXT_BROWSE){fm->browse_rel[0]=0;fm->browse_page=0;fm->view=PN_FM_VIEW_EXT_BROWSE;status=file_manager_refresh(s);}
                    else if(hit>=PN_FM_EXT_DEL_BASE && hit<PN_FM_EXT_DEL_BASE+(int)PN_SCAN_DIR_MAX){
                        pn_scan_cat_t cat=(pn_scan_cat_t)fm->ext_cat;
                        pn_scan_dirs_t next=s->scan_dirs;
                        if(pn_scan_dirs_remove(&next,cat,(size_t)(hit-PN_FM_EXT_DEL_BASE))==PN_OK){
                            pn_status_t sv=s->state_dir?pn_scan_dirs_save_cat(&s->state_media,s->state_dir,cat,&next):PN_OK;
                            if(sv==PN_OK){s->scan_dirs=next;pn_scan_dirs_set_active(&s->scan_dirs,s->scan_mount);fm->scan_dirs=s->scan_dirs;pn_catalog_index_invalidate(&s->catalog_index);s->shelf_folder_index=0;snprintf(fm->notice,sizeof fm->notice,"已移出外部目录（原文件未删除）");}
                        }
                        status=file_manager_paint(s);
                    }
                }else if(fm->view==PN_FM_VIEW_EXT_BROWSE){
                    if(hit==PN_FM_BACK){
                        if(*fm->browse_rel){char *sl=strrchr(fm->browse_rel,'/');if(sl)*sl=0;else fm->browse_rel[0]=0;fm->browse_page=0;status=file_manager_refresh(s);}
                        else{fm->view=PN_FM_VIEW_EXT_LIST;status=file_manager_paint(s);}
                    }else if(hit==PN_FM_PREV && fm->browse_page>0){fm->browse_page--;status=file_manager_refresh(s);}
                    else if(hit==PN_FM_NEXT){fm->browse_page++;status=file_manager_refresh(s);}
                    else if(hit>=PN_FM_BROWSE_BASE && hit<PN_FM_BROWSE_BASE+(int)fm->browse_count){
                        const char *leaf=fm->browse_items[hit-PN_FM_BROWSE_BASE];char joined[PN_SCAN_REL_MAX];
                        int n=*fm->browse_rel?snprintf(joined,sizeof joined,"%s/%s",fm->browse_rel,leaf):snprintf(joined,sizeof joined,"%s",leaf);
                        if(n>0 && (size_t)n<sizeof joined){strcpy(fm->browse_rel,joined);fm->browse_page=0;status=file_manager_refresh(s);}
                    }else if(hit==PN_FM_EXT_PICK){
                        pn_scan_cat_t cat=(pn_scan_cat_t)fm->ext_cat;
                        pn_scan_dirs_t next=s->scan_dirs;
                        if(pn_scan_dirs_add(&next,cat,fm->browse_rel)==PN_OK){
                            pn_status_t sv=s->state_dir?pn_scan_dirs_save_cat(&s->state_media,s->state_dir,cat,&next):PN_OK;
                            if(sv==PN_OK){s->scan_dirs=next;pn_scan_dirs_set_active(&s->scan_dirs,s->scan_mount);fm->scan_dirs=s->scan_dirs;pn_catalog_index_invalidate(&s->catalog_index);s->shelf_folder_index=0;fm->view=PN_FM_VIEW_EXT_LIST;snprintf(fm->notice,sizeof fm->notice,"已添加外部目录：%.48s",fm->browse_rel);}
                        }
                        status=file_manager_paint(s);
                    }
                }else if(fm->view==PN_FM_VIEW_LIST){
                    if(hit==PN_FM_BACK){if(*fm->subpath){fm->subpath[0]=0;fm->page=0;status=file_manager_refresh(s);}else{fm->view=PN_FM_VIEW_ROOT;status=file_manager_refresh(s);}}
                    else if(hit==PN_FM_MKDIR_OPEN){fm->renaming=false;fm->input[0]=0;pn_keyboard_set_ime(&fm->keyboard,true,true);fm->view=PN_FM_VIEW_MKDIR;status=file_manager_paint(s);}
                    else if(hit==PN_FM_PREV && fm->page>0){fm->page--;status=file_manager_refresh(s);}
                    else if(hit==PN_FM_NEXT){fm->page++;status=file_manager_refresh(s);}
                    else if(hit==PN_FM_DELETE_DIR && *fm->subpath && fm->category==PN_FM_CAT_BOOKS){fm->delete_current_dir=true;fm->view=PN_FM_VIEW_CONFIRM;status=file_manager_paint(s);}
                    else if(hit>=PN_FM_ITEM_BASE && hit<PN_FM_ITEM_BASE+(int)fm->count){
                        const pn_fm_entry_t *e=&fm->items[hit-PN_FM_ITEM_BASE];
                        if(e->is_dir){snprintf(fm->subpath,sizeof fm->subpath,"%s",e->name);fm->page=0;status=file_manager_refresh(s);}
                        else{fm->selected=*e;fm->delete_current_dir=false;fm->view=PN_FM_VIEW_ACTIONS;status=file_manager_paint(s);}
                    }
                }else if(fm->view==PN_FM_VIEW_ACTIONS){
                    if(hit==PN_FM_ACT_CANCEL || hit==PN_FM_BACK){fm->view=PN_FM_VIEW_LIST;status=file_manager_paint(s);}
                    else if(hit==PN_FM_ACT_OPEN && fm->category==PN_FM_CAT_BOOKS && fm->selected.readable_book){
                        char full[PN_FM_PATH_MAX];
                        if(pn_file_manager_build_path(fm,fm->selected.name,full,sizeof full)==PN_OK){
                            pn_catalog_item_t *book=pn_alloc_tagged(s->pool,PN_MEM_UI,sizeof *book);
                            if(book){
                                memset(book,0,sizeof *book);
                                snprintf(book->path,sizeof book->path,"%s",full);
                                snprintf(book->name,sizeof book->name,"%s",fm->selected.name);
                                book->size=fm->selected.size;
                                const char *dot=strrchr(full,'.');
                                book->format=pn_cbz_path(dot)?PN_BOOK_CBZ:(dot && (!strcmp(dot,".epub") || !strcmp(dot,".EPUB")))?PN_BOOK_EPUB:PN_BOOK_TXT;
                                file_manager_close(s);status=open_item(s,book,now);pn_free(book);
                            }
                        }
                    }else if(hit==PN_FM_ACT_RENAME && !fm->selected.protected_item){pn_file_manager_edit_name(fm);status=file_manager_paint(s);}
                    else if(hit==PN_FM_ACT_MOVE && (fm->category==PN_FM_CAT_BOOKS || pn_file_manager_is_image_category(fm->category))){fm->move_page=0;fm->view=PN_FM_VIEW_MOVE;status=file_manager_refresh(s);}
                    else if(hit==PN_FM_ACT_DELETE && !fm->selected.protected_item){fm->delete_current_dir=false;fm->view=PN_FM_VIEW_CONFIRM;status=file_manager_paint(s);}
                }else if(fm->view==PN_FM_VIEW_MOVE){
                    if(hit==PN_FM_BACK){fm->view=PN_FM_VIEW_ACTIONS;status=file_manager_paint(s);}
                    else if(hit==PN_FM_PREV && fm->move_page>0){fm->move_page--;status=file_manager_refresh(s);}
                    else if(hit==PN_FM_NEXT){fm->move_page++;status=file_manager_refresh(s);}
                    else if(hit>=PN_FM_MOVE_BASE && hit<PN_FM_MOVE_BASE+(int)fm->move_count){
                        char target[PN_FM_SUBPATH_MAX];snprintf(target,sizeof target,"%s",fm->move_targets[hit-PN_FM_MOVE_BASE]);
                        fm->deleting=true;(void)file_manager_paint(s);
                        pn_cover_work_abort(&s->cover_work);pn_media_lease_t lease={0};
                        pn_status_t st=pn_hot_session_drop_for_switch(&s->hot);
                        if(st==PN_OK){st=retire_font(s,false);if(st==PN_OK)st=pn_media_acquire(&s->media,PN_MEDIA_WRITE,&lease);}
                        char old_p[PN_FM_PATH_MAX]={0},new_p[PN_FM_PATH_MAX]={0};
                        if(st==PN_OK){st=pn_file_manager_move(fm,&s->media,&lease,fm->selected.name,target,old_p,sizeof old_p,new_p,sizeof new_p);(void)pn_media_release(&s->media,&lease);}
                        system_font_ready(s);if(!s->font.impl){pn_text_source_t src=pn_font_builtin_source();(void)pn_font_open(&s->font,s->pool,&src,24);}
                        fm->deleting=false;
                        if(st==PN_OK){
                            pn_catalog_index_invalidate(&s->catalog_index);s->recent_loaded=false;s->favorites_valid=false;s->read_marks_valid=false;
                            if(s->last_read_known && !strcmp(s->last_read.path,old_p))s->last_read_known=false;
                            if(s->covers && s->covers->has_last && !strcmp(s->covers->last.path,old_p))s->covers->has_last=false;
                            if(pn_file_manager_is_image_category(fm->category) && *s->home_prefs.banner && !strcmp(s->home_prefs.banner,fm->selected.name)){
                                if(s->state_dir)(void)pn_home_banner_cache_clear(&s->state_media,s->state_dir);
                                home_banner_release(s);
                            }
                            if(pn_file_manager_is_image_category(fm->category))file_manager_mask_moved(s,old_p,new_p);
                            fm->view=PN_FM_VIEW_LIST;
                            const char *img_lbl=pn_file_manager_move_target_label(target);
                            snprintf(fm->notice,sizeof fm->notice,"已移动到 %.60s",img_lbl?img_lbl:(*target?target:"图书根目录"));
                            status=file_manager_refresh(s);
                        }else{snprintf(fm->notice,sizeof fm->notice,"%s",st==PN_BUSY?"目标目录已有同名文件":"移动失败，原文件未改动");status=file_manager_paint(s);}
                    }
                }else if(fm->view==PN_FM_VIEW_MKDIR){
                    bool kb_changed=false;
                    if(hit==PN_FM_BACK){fm->view=PN_FM_VIEW_LIST;status=file_manager_refresh(s);}
                    else if(hit==PN_FM_MKDIR_CLEAR){fm->input[0]=0;fm->keyboard.pinyin[0]=0;fm->keyboard.cand_page=0;status=file_manager_paint(s);}
                    else if(pn_file_manager_apply_kb(fm,hit,&kb_changed)){if(kb_changed)status=file_manager_paint(s);}
                    else{
                        if(hit==PN_FM_MKDIR_COMMIT)(void)pn_keyboard_flush(&fm->keyboard,fm->input,sizeof fm->input,fm->renaming?sizeof fm->input-1:48u);
                        const char *folder=hit==PN_FM_MKDIR_COMMIT && *fm->input?fm->input:(hit>=PN_FM_PRESET_BASE && hit<PN_FM_PRESET_BASE+(int)PN_FM_PRESET_COUNT?pn_file_manager_preset_name((unsigned)(hit-PN_FM_PRESET_BASE)):NULL);
                        if(folder){
                            pn_cover_work_abort(&s->cover_work);pn_media_lease_t lease={0};
                            pn_status_t st=pn_hot_session_drop_for_switch(&s->hot);
                            if(st==PN_OK){st=retire_font(s,false);if(st==PN_OK)st=pn_media_acquire(&s->media,PN_MEDIA_WRITE,&lease);}
                            bool rename_file=fm->renaming;char old_path[PN_FM_PATH_MAX],new_path[PN_FM_PATH_MAX];
                            if(st==PN_OK){st=rename_file?pn_file_manager_rename(fm,&s->media,&lease,folder,old_path,new_path):pn_file_manager_mkdir(fm,&s->media,&lease,folder);(void)pn_media_release(&s->media,&lease);}
                            system_font_ready(s);if(!s->font.impl){pn_text_source_t src=pn_font_builtin_source();(void)pn_font_open(&s->font,s->pool,&src,24);}
                            if(st==PN_OK){fm->view=PN_FM_VIEW_LIST;
                                if(rename_file && strcmp(old_path,new_path)){
                                    pn_catalog_index_invalidate(&s->catalog_index);s->recent_loaded=false;s->favorites_valid=false;s->read_marks_valid=false;
                                    if(s->last_read_known && !strcmp(s->last_read.path,old_path))s->last_read_known=false;
                                    if(fm->category!=PN_FM_CAT_BOOKS)file_manager_compat_after_delete(s,fm->category,old_path,fm->selected.name,new_path);
                                }
                                snprintf(fm->notice,sizeof fm->notice,rename_file?"已改名为「%.48s」":"已创建文件夹「%.48s」",folder);
                if(rename_file && fm->category==PN_FM_CAT_BOOKS && strcmp(old_path,new_path) &&
                   pn_file_manager_repath_book(&s->state_media,s->state_dir,s->pool,old_path,new_path)!=PN_OK)
                    snprintf(fm->notice,sizeof fm->notice,"文件已改名，阅读记录同步失败");
                                status=file_manager_refresh(s);}
                            else{snprintf(fm->notice,sizeof fm->notice,"%s",st==PN_BUSY?"名称已存在":st==PN_INVALID?"名称包含非法字符":"未能保存名称，请重试");status=file_manager_paint(s);}
                        }
                    }
                }else if(fm->view==PN_FM_VIEW_CONFIRM){
                    if(hit==PN_FM_CONFIRM_CANCEL || hit==PN_FM_BACK){
                        if(fm->return_to_shelf){file_manager_close(s);status=page(s,false,true);continue;}
                        fm->view=fm->delete_current_dir?PN_FM_VIEW_LIST:PN_FM_VIEW_ACTIONS;status=file_manager_paint(s);}
                    else if(hit==PN_FM_CONFIRM_DELETE){
                        fm->deleting=true;(void)file_manager_paint(s);
                        pn_cover_work_abort(&s->cover_work);pn_media_lease_t lease={0};
                        pn_status_t st=pn_hot_session_drop_for_switch(&s->hot);
                        if(st==PN_OK){st=retire_font(s,false);if(st==PN_OK)st=pn_media_acquire(&s->media,PN_MEDIA_WRITE,&lease);}
                        char del_path[PN_FM_PATH_MAX]={0};bool del_dir=fm->delete_current_dir;unsigned cat=fm->category;
                        char del_name[PN_FM_NAME_MAX];snprintf(del_name,sizeof del_name,"%s",del_dir?fm->subpath:fm->selected.name);
                        if(st==PN_OK){st=del_dir?pn_file_manager_delete_folder(fm,&s->media,&lease,file_manager_removed_book,s):pn_file_manager_delete(fm,&s->media,&lease,fm->selected.name,false,del_path,sizeof del_path);(void)pn_media_release(&s->media,&lease);}
                        if(st==PN_OK && !del_dir)file_manager_compat_after_delete(s,cat,del_path,del_name,NULL);
                        system_font_ready(s);if(!s->font.impl){pn_text_source_t src=pn_font_builtin_source();(void)pn_font_open(&s->font,s->pool,&src,24);}
                        fm->deleting=false;
                        if(st==PN_OK){
                            if(del_dir){fm->subpath[0]=0;s->shelf_folder_index=0;pn_catalog_index_invalidate(&s->catalog_index);}
                            if(fm->return_to_shelf){file_manager_close(s);status=page(s,false,true);continue;}
                            fm->delete_current_dir=false;fm->view=PN_FM_VIEW_LIST;
                            snprintf(fm->notice,sizeof fm->notice,"%s",del_dir?"已删除文件夹及其内容":"已删除，如正在使用已回退默认");
                            status=file_manager_refresh(s);
                        }else{snprintf(fm->notice,sizeof fm->notice,"%s",st==PN_UNSUPPORTED?"系统保留文件不可删除":del_dir?"删除未完成，请返回核对剩余内容":"删除失败，请重试");status=file_manager_paint(s);}
                    }
                }
                printf("file_manager command=%d status=%d\n",hit,(int)status);
            }
            continue;
        }
        if(s->hub){
            // 传书一级页：底栏切换书架/设置，存储卡行进文件管理，Esc回书架。/ Transfer root tab: bottom bar switches tabs, storage row opens File Manager, Esc returns to shelf.
            int hit=-1;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)hit=PN_HUB_SHELF;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT){pn_transfer_hub_info_t info=hub_info(s);hit=pn_transfer_hub_hit(&info,event.button.x,event.button.y);}
            if(hit==PN_HUB_STORAGE){status=open_file_manager(s,NULL);}
            else if(hit==PN_HUB_SHELF || hit==PN_HUB_HOME){s->hub=false;s->home=hit==PN_HUB_HOME;status=page(s,false,true);}
            else if(hit==PN_HUB_SETTINGS){s->hub=false;status=open_settings(s);}
            if(hit>=0)printf("hub command=%d status=%d\n",hit,(int)status);
            continue;
        }
        if(s->index){
            // 字母页：鼠标松开选字母，Esc返回。/ Index page: mouse release picks a letter, Esc returns.
            char letter=0;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)letter='<';
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)letter=pn_shelf_index_hit(event.button.x,event.button.y);
            if(letter){s->index=false;if(letter!='<'){s->jump=letter;s->recent_mode=false;}status=page(s,false,true);printf("index letter=%c status=%d first=%s\n",letter,(int)status,s->page->count?s->page->items[0].name:"");}
            continue;
        }
        if(s->search_open){
            // 搜索页：字母/数字键输入，Backspace删除，Enter搜索，Esc返回；鼠标松开命中屏幕键盘。/ Search page: letter/digit keys type, Backspace deletes, Enter searches, Esc returns; mouse release hits the on-screen keyboard.
            int key=PN_SEARCH_NONE;
            if(event.type==SDL_QUIT){running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){SDL_Keycode sym=event.key.keysym.sym;
                key=sym==SDLK_ESCAPE?PN_SEARCH_BACK:sym==SDLK_BACKSPACE?PN_SEARCH_DELETE:sym==SDLK_RETURN?PN_SEARCH_DONE:(sym>='a' && sym<='z') || (sym>='0' && sym<='9')?(int)sym:PN_SEARCH_NONE;}
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)key=pn_search_ui_hit(event.button.x,event.button.y);
            if(key==PN_SEARCH_NONE)continue;
            if(key==PN_SEARCH_BACK){s->search_open=false;status=draw(s);}
            else if(key==PN_SEARCH_DONE){snprintf(s->query,sizeof s->query,"%s",s->search.query);s->search_open=false;s->recent_mode=false;status=page(s,false,true);printf("search query=%s status=%d count=%zu\n",s->query,(int)status,s->page->count);}
            else{
                bool changed=key==PN_SEARCH_DELETE?pn_search_ui_delete(&s->search):key==PN_SEARCH_CLEAR?(*s->search.query?(s->search.query[0]=0,true):false):pn_search_ui_append(&s->search,(char)key);
                if(changed){status=pn_search_ui_render(&s->search,&s->font,&s->frame);if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);}
            }
            continue;
        }
        if(s->settings.impl){
            // 设置页：Esc返回，鼠标松开命中；子页按已启用选项打开。/ Settings: Esc returns, mouse release hits; sub-pages open when their options are enabled.
            int command=-1;
            if(event.type==SDL_QUIT){pn_settings_ui_close(&s->settings);running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)command=PN_SETUI_BACK;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)command=pn_settings_ui_hit(&s->settings,event.button.x,event.button.y);
            if(command>=0){status=pn_settings_ui_event(&s->settings,command,present,s);if(command==PN_SETUI_FULL_REFRESH && status==PN_OK){pn_reader_app_refresh_reset(&s->reader);pn_epub_app_refresh_reset(&s->epub);}s->input_flags=s->settings.flags;s->vertical_turn=s->settings.vertical_turn;s->auto_lock_minutes=s->settings.auto_lock_minutes;s->status_bar=s->settings.status_bar;pn_status_bar_set_active(&s->status_bar);s->gestures=s->settings.gestures;s->index_wait=s->settings.index_wait;s->shelf_prefs=s->settings.shelf;s->home_prefs=s->settings.home;pn_w_set_brand(s->home_prefs.header);pn_w_set_system_size(s->home_prefs.ui_size);pn_w_set_system_depth(s->home_prefs.ui_depth);printf("settings command=%d status=%d flags=%u active=%d vertical=%d auto_lock=%u\n",command,(int)status,(unsigned)s->settings.flags,(int)s->settings.active,(int)s->settings.vertical_turn,(unsigned)s->settings.auto_lock_minutes);
                // PC没有无线：连接测试回报不能测试，用户可选择仍然保存。/ The PC has no radio: report the test as unsupported so the user may save anyway.
                if(s->settings.request==PN_SETUI_WIFI_SCAN){s->settings.request=0;status=pn_settings_ui_scan_result(&s->settings,PN_UNSUPPORTED,NULL,present,s);}
                if(s->settings.request==PN_SETUI_WIFI_TEST || s->settings.request==PN_SETUI_WIFI_TEST_CANCEL){int test=s->settings.request;s->settings.request=0;status=pn_settings_ui_wifi_result(&s->settings,test==PN_SETUI_WIFI_TEST?PN_UNSUPPORTED:PN_CANCELLED,present,s);printf("settings wifi_test status=%d\n",(int)status);}
                if(pn_sim_ble_handle_settings_req(&s->ble,&s->settings,s->settings.request,now)){s->settings.request=0;status=pn_settings_ui_present(&s->settings,present,s);}
                int request=s->settings.request;
                if(request==PN_SETUI_ORIENT_CONFIRM){
                    printf("orientation_changed=%u\n",(unsigned)s->settings.pending_orientation);
                    pn_settings_ui_close(&s->settings);running=false;continue;
                }
                if(request || !s->settings.active){
                    if(request==PN_SETUI_GSTYLE_FONTS){
                        s->settings_style_tab=(uint8_t)pn_settings_ui_tab(&s->settings);
                        s->settings_style_home=s->settings.global_from_home;
                    }
                    pn_settings_ui_close(&s->settings);
                    bool fonts=request==PN_SETUI_FONTS || request==PN_SETUI_GSTYLE_FONTS;
                    s->settings_parent=request==PN_SETUI_GSTYLE_FONTS?PN_SETUI_GLOBAL_STYLE:(fonts || request==PN_SETUI_WALLPAPER)?PN_SETUI_BACK:0;
                    if(request==PN_SETUI_TRANSFER)status=open_hub(s);
                    else if(fonts && s->font_dir)status=open_font_management_ex(s,request==PN_SETUI_FONTS);
                    else if(request==PN_SETUI_FONTS && !s->font_dir){s->settings_parent=0;status=open_settings_at(s,PN_SETUI_APPEARANCE,0);}
                    else if(request==PN_SETUI_WALLPAPER && s->wallpaper_dir)status=wallpaper_open_ex(s,true);
                    else if(request==PN_SETUI_WALLPAPER && !s->wallpaper_dir){s->settings_parent=0;status=open_settings_at(s,PN_SETUI_LOCK,0);}
                    else{if(request==PN_SETUI_HOME)s->home=true;else if(request==PN_SETUI_SHELF)s->home=false;status=page(s,false,true);}
                    printf("settings closed request=%d columns=%u style=%u\n",request,(unsigned)s->shelf_prefs.columns,(unsigned)s->shelf_prefs.style);}}
            continue;
        }
        if(s->font_manage.impl){
            // 字体管理：Esc返回/取消，鼠标松开命中。/ Font management: Esc back/cancel, mouse release hits.
            int command=-1;
            if(event.type==SDL_QUIT){pn_font_manage_close(&s->font_manage);running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)command=s->font_manage.screen==PN_FMU_CONFIRMING?PN_FMU_CANCEL:PN_FMU_BACK;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)command=pn_font_manage_hit(&s->font_manage,event.button.x,event.button.y);
            if(command>=0){status=pn_font_manage_event(&s->font_manage,command,present,s);printf("font_manage command=%d status=%d screen=%d active=%d\n",command,(int)status,(int)s->font_manage.screen,(int)s->font_manage.active);
                if(!s->font_manage.active){
                    int req=s->font_manage.request;
                    pn_font_manage_close(&s->font_manage);
                    int parent=s->settings_parent;s->settings_parent=0;
                    if(req>=PN_APPEARANCE_NAV+PN_APPEARANCE_DISPLAY && req<PN_APPEARANCE_NAV+PN_APPEARANCE_COUNT){
                        status=open_settings_at(s,PN_SETUI_APPEARANCE,(uint8_t)(req-PN_APPEARANCE_NAV));
                    }else if(req==PN_FMU_TAB_APPEARANCE){
                        status=open_settings_at(s,PN_SETUI_APPEARANCE,0);
                    }else if(parent==PN_SETUI_GLOBAL_STYLE){
                        status=open_settings_at(s,PN_SETUI_GSTYLE_FONTS,s->settings_style_tab);
                    }else if(parent){
                        status=open_settings(s);
                    }else (void)draw(s);
                }}
            continue;
        }
        if(s->wallpaper.impl){
            // 壁纸页：Esc返回/取消，Enter应用，鼠标松开命中。/ Wallpaper page: Esc back/cancel, Enter apply, mouse release hits.
            int command=-1;
            if(event.type==SDL_QUIT){pn_wallpaper_ui_close(&s->wallpaper);running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat){SDL_Keycode key=event.key.keysym.sym;if(key==SDLK_ESCAPE)command=s->wallpaper.screen==PN_WUI_LIST?PN_WUI_BACK:PN_WUI_CANCEL;else if(key==SDLK_RETURN)command=PN_WUI_APPLY;}
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)command=pn_wallpaper_ui_hit(&s->wallpaper,event.button.x,event.button.y);
            if(command>=0){status=pn_wallpaper_ui_event(&s->wallpaper,command,present,s);printf("wallpaper_ui command=%d status=%d screen=%d active=%d\n",command,(int)status,(int)s->wallpaper.screen,(int)s->wallpaper.active);
                if(!s->wallpaper.active){int req=s->wallpaper.request;pn_wallpaper_ui_close(&s->wallpaper);system_font_ready(s);if(!s->font.impl){pn_text_source_t src=pn_font_builtin_source();(void)pn_font_open(&s->font,s->pool,&src,24);}if(req==PN_WUI_TAB_LOCK){s->settings_parent=0;status=open_settings_at(s,PN_SETUI_LOCK,0);}else if(s->settings_parent){s->settings_parent=0;status=open_settings(s);}else (void)draw(s);}}
            continue;
        }
        if(s->toolbar){
            // 工具栏：Esc或点上方正文关闭，点按钮执行；鼠标松开命中。/ Toolbar: Esc or tapping the text above closes, buttons act; hits on mouse release.
            int tool=-1;
            if(event.type==SDL_QUIT){s->toolbar=false;if(reading(s)){status=return_to_shelf(s,now);if(status!=PN_OK){pn_sdl_async_title(&s->async,PN_BRAND_NAME " - 保存失败，按退出键重试");}}if(!reading(s))running=false;continue;}
            if(event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)tool=PN_TOOL_CLOSE;
            else if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_LEFT)tool=pn_reader_toolbar_switch_hit(event.button.x,event.button.y,toolbar_unavailable(s),s->ble.dev_count!=0,true,pn_epub_app_comic_action(&s->epub)!=0);
            if(tool==PN_TOOL_COMIC && pn_epub_app_comic_action(&s->epub)){
                s->toolbar=false;
                status=pn_epub_app_toggle_comic(&s->epub,now,present,s);
                if(status!=PN_OK)status=toolbar_show_ex(s,"漫画模式切换失败",false);
            }else if(tool==PN_TOOL_CLOSE || tool==PN_TOOL_COMIC)status=toolbar_close(s,false);
            else if(tool==PN_TOOL_QUICK_BOOKMARK){
                uint64_t bid=0;pn_status_t bs=s->epub.impl?pn_epub_app_bookmark_add(&s->epub,"书签",&bid):pn_reader_app_bookmark_add(&s->reader,"书签",&bid);
                status=toolbar_show_ex(s,bs==PN_OK?"已添加书签":bs==PN_LIMIT?"书签已满":"书签保存失败",bs==PN_OK);
                printf("toolbar quick_bookmark status=%d\n",(int)bs);
            }
            else if(tool==PN_TOOL_DICT){s->toolbar=false;status=dict_open_at(s,0,0,true);}
            else if(tool==PN_TOOL_REFRESH)status=toolbar_close(s,true);
            else if(tool==PN_TOOL_TOC){s->toolbar=false;status=open_toc(s);toc_report(&s->toc,0,status);}
            else if(tool==PN_TOOL_BOOKMARKS){s->toolbar=false;status=s->epub.impl?pn_bookmark_ui_open_epub(&s->bookmarks,&s->epub,present,s):pn_bookmark_ui_open(&s->bookmarks,&s->reader,present,s);printf("bookmark_ui open status=%d mode=%d count=%zu\n",(int)status,(int)s->bookmarks.mode,s->bookmarks.count);pn_sdl_async_text(&s->async,false);}
            else if(tool==PN_TOOL_JUMP){s->toolbar=false;status=s->epub.impl?pn_jump_ui_open_epub(&s->jumpui,&s->epub,present,s):pn_jump_ui_open(&s->jumpui,&s->reader,present,s);}
            else if(tool==PN_TOOL_TYPESET){s->toolbar=false;status=open_reading_style(s);printf("style_ui open status=%d pixels=%u\n",(int)status,s->styles.draft.pixels);}
            else if(tool==PN_TOOL_GUIDE){s->toolbar=false;status=s->epub.impl?pn_style_ui_open_guide_epub(&s->styles,&s->epub,now,present,s):pn_style_ui_open_guide(&s->styles,&s->reader,now,present,s);printf("guide_sheet open status=%d\n",(int)status);}
            else if(tool==PN_TOOL_AUTO_TURN){status=toolbar_close(s,false);pn_auto_turn_start(&s->auto_turn,s->gestures.auto_turn_sec,now);printf("auto_turn started interval=%u\n",(unsigned)s->gestures.auto_turn_sec);}
            else if(tool==PN_TOOL_BLE_TOGGLE){(void)pn_sim_ble_handle_settings_req(&s->ble,NULL,PN_SETUI_BLE_TOGGLE,now);status=toolbar_show(s);}
            else if(tool==PN_TOOL_SHAKE_TOGGLE){
                pn_status_t saved=pn_settings_toggle_shake(&s->state_media,s->state_dir,&s->gestures);
                status=toolbar_show_ex(s,saved==PN_OK?NULL:"晃动翻页保存失败，请重试",false);
            }
            else if(tool==PN_TOOL_SHELF){s->toolbar=false;status=return_to_shelf(s,now);}
            cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);
            continue;
        }
        if(s->entertainment && !s->home && event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE){s->entertainment=s->entertainment==2?1:0;status=page(s,false,true);continue;}
        if(event.type==SDL_QUIT || (event.type==SDL_KEYDOWN && !event.key.repeat && event.key.keysym.sym==SDLK_ESCAPE)){
            if(reading(s)){status=return_to_shelf(s,now);if(status!=PN_OK){pn_sdl_async_title(&s->async,PN_BRAND_NAME " - 保存失败，按退出键重试");if(!reading(s)){result=1;running=false;}}}
            else running=false;
            if(event.type==SDL_QUIT && !reading(s))running=false;
            cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);continue;
        }
        int hit=-1;bool commit=false;pn_reader_action_t action=PN_APP_OPEN;bool turn=false,body_tap=false;
        if(event.type==SDL_KEYDOWN || event.type==SDL_MOUSEBUTTONDOWN)pn_auto_turn_stop(&s->auto_turn);
        if(event.type==SDL_KEYDOWN && !event.key.repeat){
            SDL_Keycode key=event.key.keysym.sym;cancel_pointer(&input,&tap,(atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);
            if(key==SDLK_l){status=lock_preview(s,now);continue;}
            if(key==SDLK_h && reading(s)){s->toolbar=false;s->home=true;status=return_to_shelf(s,now);continue;}
            if(reading(s)){
                if(s->styles.active)continue;
                if(key==SDLK_2 || key==SDLK_F10){
                    pn_key_reading_command_t command=pn_key_reading_middle(key==SDLK_F10?PN_KEY_LONG:PN_KEY_SHORT);
                    if(command==PN_KEY_READING_HOME){
                        if(s->gestures.key2_short_action==1){status=toolbar_show(s);}
                        else if(s->gestures.key2_short_action==2){status=active_step(s,PN_APP_OPEN,now,present,s);}
                        else if(s->gestures.key2_short_action==3){uint64_t bid=0;(void)(s->epub.impl?pn_epub_app_bookmark_add(&s->epub,"书签",&bid):pn_reader_app_bookmark_add(&s->reader,"书签",&bid));}
                        else if(s->gestures.key2_short_action==4){pn_auto_turn_start(&s->auto_turn,s->gestures.auto_turn_sec,now);}
                        else{s->toolbar=false;s->home=true;status=return_to_shelf(s,now);printf("reading middle home status=%d\n",(int)status);}
                    }else if(command==PN_KEY_READING_LOCK){
                        // KEY2 长按（阅读正文）：0默认锁屏，1阅读菜单，2本书排版（受限格式安全回退至工具栏），3返回首页，4关闭。
                        // KEY2 long press (reading body): 0 Lock (default), 1 toolbar menu, 2 book typesetting (safe toolbar fallback), 3 Home, 4 off.
                        if(s->gestures.key2_long_action==PN_KEY2_LONG_MENU){status=toolbar_show(s);}
                        else if(s->gestures.key2_long_action==PN_KEY2_LONG_TYPESET){
                            if((toolbar_unavailable(s)&(1u<<3))==0u){
                                status=open_reading_style(s);
                                printf("style_ui open status=%d pixels=%u\n",(int)status,s->styles.draft.pixels);
                            }
                            if(!s->styles.active){status=toolbar_show(s);}
                        }else if(s->gestures.key2_long_action==PN_KEY2_LONG_HOME){
                            s->toolbar=false;s->home=true;status=return_to_shelf(s,now);
                            printf("reading middle home status=%d\n",(int)status);
                        }else if(s->gestures.key2_long_action==PN_KEY2_LONG_OFF){
                            status=PN_OK;printf("reading middle long off\n");
                        }else{
                            status=lock_preview(s,now);
                        }
                    }
                    continue;
                }
                if(key==SDLK_g){status=s->epub.impl?pn_jump_ui_open_epub(&s->jumpui,&s->epub,present,s):pn_jump_ui_open(&s->jumpui,&s->reader,present,s);printf("jump_ui open status=%d\n",(int)status);continue;}
                if(s->bookmarks.mode!=PN_BUI_CLOSED)continue;
                if(key==SDLK_t && s->epub.impl){status=open_toc(s);toc_report(&s->toc,0,status);continue;}
                if(key==SDLK_m){status=s->epub.impl?pn_bookmark_ui_open_epub(&s->bookmarks,&s->epub,present,s):pn_bookmark_ui_open(&s->bookmarks,&s->reader,present,s);printf("bookmark_ui open status=%d mode=%d count=%zu\n",(int)status,(int)s->bookmarks.mode,s->bookmarks.count);pn_sdl_async_text(&s->async,false);continue;}
                if(key==SDLK_s){status=open_reading_style(s);printf("style_ui open status=%d pixels=%u\n",(int)status,s->styles.draft.pixels);continue;}
                if(key==SDLK_k){status=toolbar_show(s);continue;}
                if(key==SDLK_d){status=dict_open_at(s,0,0,true);continue;}
                if(key==SDLK_j && s->gestures.shake_turn){action=PN_APP_NEXT;turn=true;printf("shake_turn simulated\n");}
                else if(key==SDLK_u){status=s->epub.impl?pn_epub_app_bookmark_return(&s->epub,now,present,s):pn_reader_app_bookmark_return(&s->reader,now,present,s);printf("bookmark_return status=%d\n",(int)status);continue;}
                if(key==SDLK_RIGHT || key==SDLK_DOWN || key==SDLK_PAGEDOWN || key==SDLK_SPACE){action=PN_APP_NEXT;turn=true;}
                else if(key==SDLK_LEFT || key==SDLK_UP || key==SDLK_PAGEUP){action=PN_APP_PREVIOUS;turn=true;}
                else if(key==SDLK_PLUS || key==SDLK_EQUALS){action=PN_APP_LARGER;turn=true;}
                else if(key==SDLK_MINUS){action=PN_APP_SMALLER;turn=true;}
            }else{
                if(key==SDLK_h || key==SDLK_b){s->entertainment=0;s->home=key==SDLK_h;status=page(s,false,true);printf("navigation root=%s status=%d\n",s->home?"home":"library",(int)status);continue;}
                if(s->entertainment){
                    if(key==SDLK_F10){s->entertainment=s->entertainment==2?1:0;s->shelf_focus_visible=false;s->selected=-1;status=page(s,false,true);continue;}
                    if(s->entertainment==2){if(key==SDLK_2 || key==SDLK_RETURN){s->entertainment=1;s->shelf_focus_visible=false;s->selected=-1;status=page(s,false,true);}continue;}
                    if(key==SDLK_1 || key==SDLK_3){
                        s->selected=!s->shelf_focus_visible?(key==SDLK_3?0:7):(s->selected+(key==SDLK_3?1:7))%8;
                        s->shelf_focus_visible=true;status=draw(s);continue;
                    }
                    if(key==SDLK_2){
                        if(!s->shelf_focus_visible){s->selected=0;s->shelf_focus_visible=true;status=draw(s);continue;}
                        int pick=s->selected>=0 && s->selected<8?s->selected:0;s->shelf_focus_visible=false;s->selected=-1;
                        status=pick==0?sudoku_open(s):pick==1?sokoban_open(s):pick==2?minesweeper_open(s):pick==3?nonogram_open(s):pick==4?xiangqi_open(s):pick==5?klotski_open(s):pick==6?tsumego_open(s):scoundrel_open(s);
                        continue;
                    }
                    if(key==SDLK_RETURN){status=sudoku_open(s);}
                    else if(key==SDLK_4){status=minesweeper_open(s);}
                    else if(key==SDLK_5){status=nonogram_open(s);}
                    else if(key==SDLK_6){status=xiangqi_open(s);}
                    else if(key==SDLK_7){status=klotski_open(s);}
                    else if(key==SDLK_8){status=tsumego_open(s);}
                    else if(key==SDLK_9){status=scoundrel_open(s);}
                    continue;
                }
                if(key==SDLK_F10){
                    if(s->shelf_focus_visible){int before=s->selected;s->shelf_focus_visible=false;status=draw_focus(s,before);}
                    else if(!s->home){s->home=true;status=page(s,false,true);}
                    continue;
                }
                if(key==SDLK_1 || key==SDLK_2 || key==SDLK_3){
                    if(s->home){
                        bool spines=s->home_prefs.recent_style==PN_HOME_RECENT_SPINES;
                        bool paged=spines || pn_ui_landscape();
                        if(key==SDLK_2 && pn_ui_landscape() && s->shelf_focus_visible && s->selected>=PN_HOME_QUICK_BASE){hit=pn_home_command(s->home_prefs.shortcuts,(unsigned)(s->selected-PN_HOME_QUICK_BASE));s->shelf_focus_visible=false;commit=true;}
                        else if(key==SDLK_2){hit=s->page->count?(s->shelf_focus_visible?s->selected:paged && s->page->index?PN_SHELF_CONTINUE:0):PN_SHELF_HOME;commit=true;}
                        else{
                            bool previous=key==SDLK_1;
                            int before=s->shelf_focus_visible?s->selected:-1;
                            int next=pn_home_focus_move(s->page,before,previous,paged);
                            if(next>=0){s->selected=next;s->shelf_focus_visible=true;status=draw_focus(s,before);}
                            else if(paged && (previous?s->page->index>0:s->page->more)){
                                status=page(s,previous,false);
                                if(status==PN_OK){s->selected=previous?(int)s->page->count-1:0;s->shelf_focus_visible=true;status=draw_focus(s,-1);}
                            }
                        }
                    }else if(key==SDLK_2){
                        if(!s->page->count)continue;
                        if(!s->shelf_focus_visible){s->selected=0;s->shelf_focus_visible=true;status=draw_focus(s,-1);}
                        else{hit=s->selected;commit=true;}
                    }else if(s->page->count){
                        if(s->shelf_focus_visible){
                            if(key==SDLK_3){
                                if(s->selected+1<(int)s->page->count){int before=s->selected;s->selected++;status=draw_focus(s,before);}
                                else if(s->page->more){status=page(s,false,false);if(status==PN_OK && s->page->count){s->selected=0;s->shelf_focus_visible=true;status=draw_focus(s,-1);}}
                            }else{
                                if(s->selected>0){int before=s->selected;s->selected--;status=draw_focus(s,before);}
                                else if(s->page->index>0){status=page(s,true,false);if(status==PN_OK && s->page->count){s->selected=(int)s->page->count-1;s->shelf_focus_visible=true;status=draw_focus(s,-1);}}
                            }
                        }else{hit=key==SDLK_3?PN_SHELF_NEXT:PN_SHELF_PREVIOUS;commit=true;}
                    }
                    if(!commit)continue;
                }
                if(key==SDLK_j && !s->recent_mode){status=pn_shelf_index_render(&s->font,&s->frame);if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);s->index=status==PN_OK;printf("index open status=%d\n",(int)status);continue;}
                if(key==SDLK_p){status=open_settings(s);printf("settings open status=%d flags=%u\n",(int)status,(unsigned)s->settings.flags);continue;}
                if(key==SDLK_f && s->font_dir){status=open_font_management(s);printf("font_manage open status=%d\n",(int)status);continue;}
                if(key==SDLK_w && s->wallpaper_dir){status=wallpaper_open(s);printf("wallpaper_ui open status=%d\n",(int)status);continue;}
                if(key==SDLK_r){s->entertainment=0;s->home=false;s->recent_mode=!s->recent_mode;*s->query=0;status=page(s,false,true);continue;}
                if(key==SDLK_c){status=continue_book(s,now);continue;}
                if(key==SDLK_RETURN && s->home && pn_ui_landscape() && s->shelf_focus_visible && s->selected>=PN_HOME_QUICK_BASE){hit=pn_home_command(s->home_prefs.shortcuts,(unsigned)(s->selected-PN_HOME_QUICK_BASE));s->shelf_focus_visible=false;commit=true;}
                else if(key==SDLK_RETURN){hit=s->home?(s->page->count?(s->shelf_focus_visible?s->selected:PN_SHELF_CONTINUE):PN_SHELF_HOME):s->selected;commit=true;}
                else if(key==SDLK_PAGEDOWN){hit=PN_SHELF_NEXT;commit=true;}
                else if(key==SDLK_PAGEUP){hit=PN_SHELF_PREVIOUS;commit=true;}
                else if(key==SDLK_DOWN || key==SDLK_UP){int next=s->selected+(s->shelf_focus_visible?(key==SDLK_DOWN?1:-1):0);if(next>=0 && (size_t)next<s->page->count){int before=s->shelf_focus_visible?s->selected:-1;s->selected=next;s->shelf_focus_visible=true;status=draw_focus(s,before);}}
            }
        }else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP || event.type==SDL_MOUSEMOTION){
            if(event.type==SDL_MOUSEBUTTONUP && event.button.button==SDL_BUTTON_RIGHT){
                if(!reading(s)){int h=shelf_hit(s,event.button.x,event.button.y);if(h>=0 && h<PN_CATALOG_PAGE_MAX)open_actions(s,h);}
                else if(s->bookmarks.mode==PN_BUI_CLOSED && !s->styles.active && s->dict_ui.mode==PN_DUI_CLOSED && !s->footnote_ui.active && !s->lp_menu.active){
                    if(s->gestures.long_press_mode==PN_LP_MENU){
                        status=lp_menu_open_at(s,event.button.x,event.button.y);
                    }else if(s->gestures.long_press_mode==PN_LP_HIGHLIGHT){
                        bool added=false;
                        status=s->epub.impl?pn_epub_app_highlight_toggle(&s->epub,event.button.x,event.button.y,now,present,s,&added,NULL,0)
                            :pn_reader_app_highlight_toggle(&s->reader,event.button.x,event.button.y,now,present,s,&added,NULL,0);
                    }else if(s->gestures.long_press_mode!=PN_LP_OFF){
                        status=dict_open_at(s,event.button.x,event.button.y,false);
                    }
                }
                continue;
            } // 右键=长按 / Right click = long press
            bool motion=event.type==SDL_MOUSEMOTION;
            if((motion && !(event.motion.state&SDL_BUTTON_LMASK)) || (!motion && event.button.button!=SDL_BUTTON_LEFT))continue;
            if(event.type==SDL_MOUSEBUTTONDOWN)s->pointer_down=true;
            // 批次已释放也执行这次已确认导航；真正持有仍由独立底栏所有权保留。
            // Execute confirmed navigation even after a drained release; separate navigation ownership still preserves a real hold.
            if(!s->pointer_down && !navigation_selected)continue;
            int x=motion?event.motion.x:event.button.x,y=motion?event.motion.y:event.button.y;

            int target=s->styles.active?pn_style_ui_hit(&s->styles,x,y):s->bookmarks.mode!=PN_BUI_CLOSED?pn_bookmark_ui_hit(&s->bookmarks,x,y):reading(s)?(has_read_style?pn_reader_bar_hit_style(x,y,&read_style,s->epub.impl?pn_epub_app_bookmark_can_return(&s->epub):pn_reader_app_bookmark_can_return(&s->reader)):pn_reader_bar_hit(x,y,bars_hidden,s->epub.impl?pn_epub_app_bookmark_can_return(&s->epub):pn_reader_app_bookmark_can_return(&s->reader))):shelf_hit(s,x,y);
            (void)pn_tap_feed(&tap,1,target,true,&hit);
            if(reading(s) && s->bookmarks.mode==PN_BUI_CLOSED && !s->styles.active && s->dict_ui.mode==PN_DUI_CLOSED && !s->footnote_ui.active && !s->lp_menu.active){
                if(pn_reader_input_feed_timed(&input,1,x,y,true,now,&action) && (action==PN_APP_LOOKUP || action==PN_APP_HIGHLIGHT || action==PN_APP_LONG_PRESS_MENU)){turn=true;}
            }
            if(event.type==SDL_MOUSEBUTTONUP){
                s->pointer_down=navigation_selected && (navigation_press.down || navigation_press.blocked);
                (void)pn_tap_feed(&tap,0,-1,true,&hit);commit=pn_tap_feed(&tap,0,-1,true,&hit);
                if(reading(s) && s->bookmarks.mode==PN_BUI_CLOSED && !s->styles.active && s->dict_ui.mode==PN_DUI_CLOSED && !s->footnote_ui.active && !s->lp_menu.active && !turn){(void)pn_reader_input_feed_timed(&input,0,0,0,true,now,&action);turn=pn_reader_input_feed_timed(&input,0,0,0,true,now,&action);body_tap=input.last_tap;}
            }
        }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_FOCUS_LOST){
            s->pointer_down=false;pn_reader_input_cancel(&input);(void)pn_tap_feed(&tap,1,-1,false,&hit);
        }else if(event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_SIZE_CHANGED){
            status=present_raw(s,&s->frame);
        }
        if(commit){
            if(s->styles.active){status=layout_event(s,hit,now);turn=false;}
            else if(reading(s) && hit==12 && s->bookmarks.mode==PN_BUI_CLOSED){status=open_reading_style(s);turn=false;}
            else if(s->bookmarks.mode!=PN_BUI_CLOSED){status=pn_bookmark_ui_event(&s->bookmarks,hit,NULL,now,present,s);bookmark_report(&s->bookmarks,hit,status);turn=false;}
            else if(reading(s) && hit==10){status=s->epub.impl?pn_bookmark_ui_open_epub(&s->bookmarks,&s->epub,present,s):pn_bookmark_ui_open(&s->bookmarks,&s->reader,present,s);turn=false;pn_reader_input_cancel(&input);}
            else if(reading(s) && hit==11){status=s->epub.impl?pn_epub_app_bookmark_return(&s->epub,now,present,s):pn_reader_app_bookmark_return(&s->reader,now,present,s);printf("bookmark_return status=%d\n",(int)status);turn=false;}
            else if(reading(s) && hit==14){status=s->epub.impl?pn_jump_ui_open_epub(&s->jumpui,&s->epub,present,s):pn_jump_ui_open(&s->jumpui,&s->reader,present,s);printf("jump_ui open status=%d\n",(int)status);turn=false;pn_reader_input_cancel(&input);}
            else if(reading(s) && hit==13 && s->epub.impl){status=open_toc(s);toc_report(&s->toc,0,status);turn=false;}
            else if(reading(s) && hit==8){status=return_to_shelf(s,now);turn=false;}
            else if(!reading(s)){
                if(s->view_menu){
                    bool query=!s->recent_mode && !s->fav_mode && *s->query;
                    if(hit==PN_SHELF_VIEW_CANCEL){s->view_menu=false;status=draw(s);}
                    else if(hit==PN_SHELF_VIEW_GRID){
                        s->view_menu=false;
                        if(!query && s->list_mode){s->list_mode=false;s->selected=-1;status=page(s,false,true);}
                        else status=draw(s);
                    }else if(hit==PN_SHELF_VIEW_LIST){
                        s->view_menu=false;
                        if(!s->list_mode){s->list_mode=true;s->selected=-1;status=page(s,false,true);}
                        else status=draw(s);
                    }else if(hit==PN_SHELF_VIEW_TOOLS){
                        s->view_menu=false;
                        if(s->state_dir)status=pn_shelf_toggle_tools(&s->state_media,s->state_dir,&s->shelf_prefs);
                        else{s->shelf_prefs.tools_hidden=!s->shelf_prefs.tools_hidden;status=PN_OK;}
                        if(status==PN_OK)status=draw(s);
                        printf("library tools_hidden=%u status=%d\n",s->shelf_prefs.tools_hidden,(int)status);
                    }
                }
                else if(hit==PN_SHELF_TAB_ENTERTAINMENT || hit==PN_SHELF_ENTERTAINMENT_BACK || hit==PN_SHELF_SUDOKU || hit==PN_SHELF_SOKOBAN || hit==PN_SHELF_MINESWEEPER || hit==PN_SHELF_NONOGRAM || hit==PN_SHELF_XIANGQI || hit==PN_SHELF_KLOTSKI || hit==PN_SHELF_TSUMEGO || hit==PN_SHELF_SCOUNDREL){s->home=false;s->entertainment=1;status=hit==PN_SHELF_SUDOKU?sudoku_open(s):hit==PN_SHELF_SOKOBAN?sokoban_open(s):hit==PN_SHELF_MINESWEEPER?minesweeper_open(s):hit==PN_SHELF_NONOGRAM?nonogram_open(s):hit==PN_SHELF_XIANGQI?xiangqi_open(s):hit==PN_SHELF_KLOTSKI?klotski_open(s):hit==PN_SHELF_TSUMEGO?tsumego_open(s):hit==PN_SHELF_SCOUNDREL?scoundrel_open(s):page(s,false,true);}
                else if(hit==PN_SHELF_READING_HOME){s->home=true;status=page(s,false,true);}
                else if(hit==PN_SHELF_READING_STATS){status=open_stats(s);}
                else if(hit==PN_SHELF_EXCERPTS){status=open_excerpts(s);}
                else if(hit==PN_SHELF_LAYOUT && !s->home && !s->entertainment){
                    s->view_menu=true;s->view_menu_focus=-1;status=draw(s);
                    if(status!=PN_OK)s->view_menu=false;
                }
                else if(hit==PN_SHELF_COL_TOGGLE && pn_ui_landscape() && !s->home && !s->entertainment && !s->list_mode){
                    pn_landscape_prefs_t lp=pn_landscape_prefs_active();
                    lp.shelf_columns=(lp.shelf_columns==6u)?5u:6u;
                    pn_landscape_prefs_set_active(&lp);
                    if(s->state_dir)(void)pn_landscape_prefs_save_dir(&s->state_media,s->state_dir,&lp);
                    status=page(s,false,true);
                }
                else if(hit==PN_SHELF_QUICK_REFRESH){status=open_settings_at(s,PN_SETUI_REFRESH,0);}
                else if(hit==PN_SHELF_QUICK_LOCK){status=open_settings_at(s,PN_SETUI_LOCK,0);}
                else if(hit==PN_SHELF_QUICK_TYPESET){status=open_settings_at(s,PN_SETUI_GLOBAL_STYLE,0);}
                else if(hit==PN_SHELF_QUICK_BLE){status=open_settings_at(s,PN_SETUI_WIFI,1);}
                else if(hit==PN_SHELF_QUICK_THEME){status=open_settings_at(s,PN_SETUI_APPEARANCE,0);}
                else if(hit==PN_SHELF_QUICK_FILES){status=open_file_manager(s,NULL);if(s->file_manager)s->file_manager->return_home=true;}
                else if(hit==PN_SHELF_SORT && !s->home && !s->entertainment && !s->recent_mode && !s->fav_mode && !*s->query){
                    s->shelf_sort=(pn_shelf_sort_t)((s->shelf_sort+1)%PN_SHELF_SORT_COUNT);
                    if(s->state_dir){pn_media_lease_t lease={0};if(pn_media_acquire(&s->state_media,PN_MEDIA_WRITE,&lease)==PN_OK){pn_journal_files_t files;pn_journal_io_t io;if(pn_shelf_sort_files(&files,&s->state_media,&lease,s->state_dir,&io)==PN_OK)(void)pn_shelf_sort_save(&io,s->shelf_sort);(void)pn_media_release(&s->state_media,&lease);}}
                    status=page(s,false,true);printf("shelf_sort mode=%u status=%d\n",(unsigned)s->shelf_sort,(int)status);}
                else if(hit==PN_SHELF_FOLDER && !s->home && !s->entertainment && !s->recent_mode && !s->fav_mode && !*s->query && s->shelf_folder_count>0){
                    s->folder_focus=s->shelf_folder_index;s->folder_page=s->folder_focus/PN_SHELF_FOLDER_PAGE_SIZE;s->folder_picker=true;status=draw(s);}
                else if(s->folder_picker && hit==PN_SHELF_FOLDER_CANCEL){s->folder_picker=false;status=draw(s);}
                else if(s->folder_picker && hit==PN_SHELF_FOLDER_PREV){if(s->folder_page>0){s->folder_page--;s->folder_focus=s->folder_page*PN_SHELF_FOLDER_PAGE_SIZE;status=draw(s);}}
                else if(s->folder_picker && hit==PN_SHELF_FOLDER_NEXT){if((s->folder_page+1u)*PN_SHELF_FOLDER_PAGE_SIZE<=s->shelf_folder_count){s->folder_page++;s->folder_focus=s->folder_page*PN_SHELF_FOLDER_PAGE_SIZE;status=draw(s);}}
                else if(s->folder_picker && hit>=PN_SHELF_FOLDER_PICK && (size_t)(hit-PN_SHELF_FOLDER_PICK)<=s->shelf_folder_count){
                    s->folder_picker=false;
    s->view_menu=false;s->shelf_folder_index=(size_t)(hit-PN_SHELF_FOLDER_PICK);s->selected=-1;
                    status=page(s,false,true);printf("shelf_folder index=%zu status=%d\n",s->shelf_folder_index,(int)status);}
                else if(hit==PN_SHELF_TOGGLE){s->recent_mode=!s->recent_mode;*s->query=0;status=page(s,false,true);}
                else if(hit==PN_SHELF_SEARCH && *s->query && !s->recent_mode){*s->query=0;status=page(s,false,true);}
                else if(hit==PN_SHELF_SEARCH){pn_search_ui_open(&s->search,NULL);s->search_open=true;status=pn_search_ui_render(&s->search,&s->font,&s->frame);if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);}
                else if(hit==PN_SHELF_TAB_ALL || hit==PN_SHELF_TAB_RECENT || hit==PN_SHELF_HOME || hit==PN_SHELF_TAB_FAVORITES){bool want=hit==PN_SHELF_TAB_RECENT,fav=hit==PN_SHELF_TAB_FAVORITES;if(s->home || hit==PN_SHELF_HOME || s->entertainment || want!=s->recent_mode || fav!=s->fav_mode){s->entertainment=0;s->home=false;s->recent_mode=want;s->fav_mode=fav;s->fav_start=0;*s->query=0;status=page(s,false,true);}}
                else if(hit==PN_SHELF_INDEX && !s->recent_mode && !*s->query){status=pn_shelf_index_render(&s->font,&s->frame);if(status==PN_OK)status=present(s,&s->frame,PN_REFRESH_GL16);s->index=status==PN_OK;printf("index open status=%d\n",(int)status);}
                else if(hit>=PN_SHELF_MORE && hit<PN_SHELF_MORE+PN_CATALOG_PAGE_MAX)open_actions(s,hit-PN_SHELF_MORE);
                else if(hit==PN_SHELF_TRANSFER || hit==PN_SHELF_IMPORT)status=open_hub(s);
                else if(hit==PN_SHELF_MENU){status=open_settings(s);printf("settings open status=%d flags=%u\n",(int)status,(unsigned)s->settings.flags);}
                else if(hit==PN_SHELF_CONTINUE)status=continue_book(s,now);
                else if(hit==PN_SHELF_NEXT || hit==PN_SHELF_PREVIOUS)status=page(s,hit==PN_SHELF_PREVIOUS,false);
                else status=open_book(s,hit,now);
            }
            cancel_pointer(&input,&tap,event.type==SDL_MOUSEBUTTONUP || (atomic_load(&s->async.mouse)&SDL_BUTTON_LMASK)==0);
        }
        if(body_tap && !commit && reading(s) && s->epub.impl && footnote_open_at(s,input.start_x,input.start_y)){turn=false;status=PN_OK;}
        if(turn && reading(s) && action==PN_APP_TOOLS){turn=false;status=toolbar_show(s);}
        if(turn && reading(s) && (action==PN_APP_LOOKUP || action==PN_APP_LONG_PRESS_MENU || action==PN_APP_HIGHLIGHT)){
            int lx=input.start_x,ly=input.start_y;turn=false;s->pointer_down=false;cancel_pointer(&input,&tap,true);
            status=lp_menu_open_at(s,lx,ly);s->lp_menu.tracking=status==PN_OK;
            s->lp_menu.release_command=action==PN_APP_HIGHLIGHT?PN_LPM_EXCERPT:action==PN_APP_LOOKUP?PN_LPM_DICT:0;
        }
        if(turn && reading(s) && action==PN_APP_TOC){turn=false;if(s->epub.impl){status=open_toc(s);toc_report(&s->toc,0,status);}}
        if(turn && reading(s) && action==PN_APP_JUMP){turn=false;status=s->epub.impl?pn_jump_ui_open_epub(&s->jumpui,&s->epub,present,s):pn_jump_ui_open(&s->jumpui,&s->reader,present,s);}
        if(turn && reading(s) && action==PN_APP_LOCK){turn=false;status=lock_preview(s,now);}
        if(turn && reading(s) && action==PN_APP_BOOKMARK){turn=false;uint64_t bid=0;pn_status_t bs=s->epub.impl?pn_epub_app_bookmark_add(&s->epub,"书签",&bid):pn_reader_app_bookmark_add(&s->reader,"书签",&bid);status=bs==PN_OK?PN_OK:toolbar_show_ex(s,"书签保存失败",false);}
        if(turn && reading(s) && action==PN_APP_DICT_SEARCH){turn=false;status=dict_open_at(s,0,0,true);}
        if(turn && reading(s) && action==PN_APP_REFRESH){turn=false;pn_reader_app_refresh_reset(&s->reader);pn_epub_app_refresh_reset(&s->epub);status=active_step(s,PN_APP_OPEN,now,present,s);}
        if(turn && reading(s) && action==PN_APP_AUTO_TURN){turn=false;pn_auto_turn_start(&s->auto_turn,s->gestures.auto_turn_sec,now);}
        if(turn && reading(s)){pn_sdl_async_title(&s->async,PN_BRAND_NAME " - 正在翻页");uint64_t turn_start=SDL_GetTicks64();status=active_step(s,action,now,present,s);if(timing_on())fprintf(stderr,"timing page-turn total=%llums\n",(unsigned long long)(SDL_GetTicks64()-turn_start));printf("library_turn pointer=%d status=%d\n",event.type==SDL_MOUSEBUTTONUP,(int)status);if(status==PN_OK && s->reader.impl){pn_txt_progress_t position;if(pn_reader_app_progress(&s->reader,&position)==PN_OK)printf("library_confirmed offset=%llu\n",(unsigned long long)position.source_offset);}}
        if(turn && reading(s) && (status==PN_OK || status==PN_EMPTY))pn_sdl_async_title(&s->async,PN_BRAND_NAME);
        if(status!=PN_OK && status!=PN_EMPTY && status!=PN_CANCELLED && !(status==PN_BUSY && s->reader_turn_pending)){
            bool confirmed=turn && reading(s) && (s->epub.impl?pn_epub_app_last_confirmed(&s->epub):pn_reader_app_last_confirmed(&s->reader));
            pn_sdl_async_title(&s->async,confirmed?PN_BRAND_NAME " - 当前页已显示，保存失败，请重试":PN_BRAND_NAME " - 操作未完成，请重试");
        }
    }
cleanup:;
    pn_cancel_scope_t shield;pn_cancel_enter(&shield,NULL,NULL);
    // 最终关窗保留原检查点收口；前台交接仍不新增可丢页包。/ Preserve checkpoint finalization on final window shutdown; foreground handoffs still avoid new disposable packets.
    (void)pn_hot_session_drop(&s->hot);
    (void)pn_feedback_discard(&s->feedback);
    (void)active_close(s,SDL_GetTicks64());
    pn_dict_ui_close(&s->dict_ui);
    pn_footnote_ui_close(&s->footnote_ui);
    pn_excerpts_ui_close(&s->excerpts_ui);
    pn_scoundrel_close(&s->scoundrel);
    pn_tsumego_close(&s->tsumego);
    pn_klotski_close(&s->klotski);
    pn_xiangqi_close(&s->xiangqi);
    pn_nonogram_close(&s->nonogram);
    pn_minesweeper_close(&s->minesweeper);
    pn_sokoban_close(&s->sokoban);
    pn_sudoku_close(&s->sudoku);
    pn_catalog_index_close(&s->catalog_index);
    pn_wallpaper_mask_close(&s->lock_mask);
    pn_wallpaper_ui_close(&s->wallpaper);pn_font_manage_close(&s->font_manage);pn_settings_ui_close(&s->settings);file_manager_close(s);
    pn_font_ui_close(&s->fonts);
    home_banner_release(s);pn_cover_work_abort(&s->cover_work);pn_w_font_scope_end(&s->ui_scope);pn_cache_detach(&s->cover_cache);pn_font_close(&s->font);pn_free(s->frame.pixels);pn_free(s->page_px);pn_free(s->favorites);pn_free(s->read_marks);pn_free(s->page);pn_free(s->recent);pn_free(s->covers);
    pn_w_handoff_font_close();(void)pn_font_system_close();
    profile_index_flush();free(s->argb);s->argb=NULL;pn_cancel_leave(&shield);return result;
}

int pn_sim_library_window(pn_pool_t *pool,const char *directory,const char *font_path,const char *fallback_path,const char *state_dir,const char *cover_cache,const char *wallpaper_dir,const char *wallpaper_store,const char *font_dir){
    library_t *s=pn_alloc_tagged(pool,PN_MEM_UI,sizeof *s);if(!s)return 1;memset(s,0,sizeof *s);
    const char *slots=getenv("PN_SIM_FRAME_SLOTS");
    s->draw_bank.count=slots && slots[0]>='0' && slots[0]<='2' && !slots[1]?(unsigned)(slots[0]-'0'):PN_FRAME_SLOTS;
    s->pool=pool;s->directory=directory;s->font_path=font_path;s->fallback_path=fallback_path;s->state_dir=state_dir;s->cover_argument=cover_cache;s->wallpaper_dir=wallpaper_dir;s->wallpaper_store_argument=wallpaper_store;s->font_dir=font_dir;
    const char *follow=getenv("PN_SIM_FOLLOW"),*trace=getenv("PN_SIM_FOLLOW_TRACE"),*fail=getenv("PN_SIM_FOLLOW_FAIL_ONCE");s->follow_enabled=follow && *follow=='1';s->follow_trace=trace && *trace=='1';s->follow_fail=fail && *fail=='1';
    if(!pn_sdl_async_init(&s->async,present_raw_main,s)){pn_sdl_async_close(&s->async);pn_free(s);return 1;}
    s->async.feedback=feedback_raw_main;const char *feedback=getenv("PN_SIM_FEEDBACK");s->feedback_enabled=feedback && *feedback=='1';
    s->window=s->async.window;s->renderer=s->async.renderer;s->texture=s->async.texture;
    int result=pn_sdl_async_run(&s->async,library_worker,s);
    printf("async mailbox coalesced=%llu dropped=%llu\n",(unsigned long long)s->async.input.coalesced,(unsigned long long)s->async.input.dropped);
    if(!pn_frame_drain(&s->draw_bank))s->scene_errors++;
    if(timing_on())printf("frame_trial slots=%u requests=%zu success=%zu reused=%zu corrupt=%zu peak=%zu neighbor_hits=%zu\n",
        s->draw_bank.count,s->draw_bank.requests,s->draw_bank.success,s->draw_bank.reused,s->draw_bank.corrupt,pool->peak,pool->cache_stats[PN_CACHE_NEIGHBOR].hits);
    unsigned errors=s->scene_errors;
    pn_sdl_async_close(&s->async);pn_free(s);
    if(timing_on() || errors)printf("scene_cleanup used=%zu live=%zu errors=%u\n",pool->used,pool->live,errors);
    return result;
}
