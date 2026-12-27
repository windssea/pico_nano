/* 书目列表的同源绘制与命中。/ Shared catalog-list drawing and hit testing. */
#pragma once
#include "pn_cover.h"
#include "pn_book_actions.h"
#include "pn_font.h"
#include "pn_favorites.h"
#include "pn_read_marks.h"
#include "pn_shelf_prefs.h"
#include "pn_home_prefs.h"
#include "pn_reading_stats.h"
#define PN_SHELF_PREVIOUS 40
#define PN_SHELF_NEXT 41
#define PN_SHELF_TOGGLE 43
#define PN_SHELF_READING_HOME 42 ///< 独立阅读首页 / Independent reading home
#define PN_SHELF_TAB_ENTERTAINMENT 45 ///< 娱乐分类 / Entertainment category
#define PN_SHELF_SOKOBAN 48 ///< 推箱子入口 / Sokoban entry
#define PN_SHELF_MINESWEEPER 49 ///< 扫雷入口 / Minesweeper entry
#define PN_SHELF_NONOGRAM 50 ///< 数织入口 / Nonogram entry
#define PN_SHELF_XIANGQI 51 ///< 象棋残局入口 / Chinese Chess endgame entry
#define PN_SHELF_KLOTSKI 52 ///< 华容道入口 / Klotski entry
#define PN_SHELF_TSUMEGO 53 ///< 围棋死活入口 / Go Tsumego entry
#define PN_SHELF_SCOUNDREL 58 ///< 地牢纸牌入口 / Scoundrel dungeon-card entry
#define PN_SHELF_SORT 54 ///< 切换书库排列方式 / Cycle library sort order
#define PN_SHELF_READING_STATS 55 ///< 点击主页阅读节奏进入阅读统计详情 / Tap Home reading rhythm to open statistics details
#define PN_SHELF_DELETE_FOLDER 60 ///< 长按当前图书目录，进入删除确认 / Hold the current book folder to open deletion confirmation
#define PN_SHELF_FOLDER_PAGE_SIZE PN_CATALOG_FOLDER_PAGE_SIZE ///< 目录弹窗每页显示项数（2列×4行）/ Folder picker items per page (2x4 grid)
#define PN_SHELF_FOLDER_PREV 158 ///< 目录弹窗上一页 / Previous folder picker page.
#define PN_SHELF_FOLDER_NEXT 159 ///< 目录弹窗下一页 / Next folder picker page.
#define PN_SHELF_FOLDER_CANCEL 160 ///< 关闭目录弹窗 / Dismiss folder selection.
#define PN_SHELF_FOLDER_PICK 161 ///< 加页内位置 0..7 / Add a page-local slot from 0 to 7.
#define PN_SHELF_VIEW_CANCEL 140 ///< 关闭书库视图下拉菜单 / Dismiss the library view dropdown menu.
#define PN_SHELF_VIEW_GRID 141 ///< 切换为网格展示 / Switch to grid view.
#define PN_SHELF_VIEW_LIST 142 ///< 切换为列表展示 / Switch to list view.
#define PN_SHELF_FOLDER_TOGGLE 143 ///< 点击书库标题显隐目录 / Toggle the folder picker via the library title.
#define PN_SHELF_FOLDER 56 ///< 切换书库目录筛选（全部/默认子目录/外部图书目录）/ Cycle library folder filter (All / subfolders / external book dirs)
#define PN_SHELF_EXCERPTS 57 ///< 点击主页“摘录”进入全局高亮摘录查询 / Tap Home "Excerpts" to open global highlights query
#define PN_SHELF_SUDOKU 46 ///< 数独入口 / Sudoku entry
#define PN_SHELF_ENTERTAINMENT_BACK 47 ///< 返回娱乐 / Return to entertainment
#define PN_SHELF_CONTINUE 44 ///< 点继续阅读卡 / Tap the continue-reading card
/// 绘制六行文字/无封面卡，纯绘制，不打开书籍或修改状态。
/// Draw six text/cover-fallback rows only, without opening books or changing state.
pn_status_t pn_shelf_render(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame);
/// 命中已存在的条目或导航，否则-1；分页由内容手势输出命令。
/// Hit existing entries or navigation, otherwise -1; content gestures emit paging commands.
int pn_shelf_hit(const pn_catalog_page_t *page,int x,int y);

/// 可选键盘选中行，-1表示无选中。/ Optional keyboard-selected row; -1 means none.
pn_status_t pn_shelf_render_selected(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected);
/// 最近模式标题，绘图不查询存储。/ Recent-mode heading; painting never queries storage.
pn_status_t pn_shelf_render_mode(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent);

#define PN_SHELF_TRANSFER 64
#define PN_SHELF_MENU 65 ///< 点品牌标题打开菜单 / Tap the brand title to open the menu
#define PN_SHELF_TOOLS 74 ///< 书库标题切换工具可见性 / Library title toggles toolbar visibility
#define PN_SHELF_INDEX 66 ///< A–Z 打开字母跳转 / A–Z opens the letter index
#define PN_SHELF_HOME 67 ///< 点底栏“书架” / Tap the bottom-bar Shelf entry
#define PN_SHELF_TAB_ALL 68 ///< 点“全部” / Tap All
#define PN_SHELF_TAB_RECENT 69 ///< 点“最近” / Tap Recent
#define PN_SHELF_SEARCH 70 ///< 点“搜索” / Tap Search
#define PN_SHELF_TAB_FAVORITES 73 ///< 点“收藏” / Tap Favorites
#define PN_SHELF_MORE 96 ///< 加书籍序号打开操作菜单 / Add the book index for long-press actions
#define PN_SHELF_IMPORT 72 ///< 点“导入图书”（进入传书）/ Tap "import books" (opens transfer)
#define PN_SHELF_LAYOUT 71 ///< 点网格/列表切换 / Tap the grid/list toggle
#define PN_SHELF_QUICK_TYPESET 75 ///< 首页全局排版 / Home global typesetting
#define PN_SHELF_QUICK_BLE 76 ///< 横屏首页快捷设置：蓝牙（替换亮度，展示开关状态并一键进出/切换）/ Landscape Home quick setting: Bluetooth (replaces brightness)
#define PN_SHELF_QUICK_THEME 77 ///< 横屏首页快捷设置：主题（直达界面与书架外观）/ Landscape Home quick setting: Theme (Appearance & Shelf)
#define PN_SHELF_QUICK_FILES 78 ///< 首页文件管理 / Home file manager
#define PN_SHELF_QUICK_REFRESH 80 ///< 刷新与方向 / Refresh and orientation
#define PN_SHELF_QUICK_LOCK 81 ///< 锁屏设置 / Lock settings
#define PN_SHELF_COL_TOGGLE 79 ///< 横屏书架网格列数切换（5列/6列）/ Landscape bookshelf grid column toggle (5 or 6 cols)
/// 内容手势只输出命令，不绘制或访问存储；跨页保持至释放。/ Content gestures emit commands only, without drawing/storage; retain across page changes until release.
typedef struct {
    int x,y,last_x,last_y,hit; ///< 起点、终点和初始书籍 / Origin, endpoint and original book
    uint64_t began; ///< 单调按下时间 / Monotonic press time
    uint32_t identity; ///< 当前首页书脊模式、页索引与快照身份 / Active Home-spines mode, page index and snapshot identity
    unsigned empty; ///< 释放确认样本数 / Release confirmation sample count
    bool down,blocked,claimed,moved,swipe,home_spines; ///< 接触所有权、取消与首页书脊区边界状态 / Contact ownership, cancellation and Home-spines zone state
} pn_shelf_gesture_t;
/// active仅普通书架内容，swipe在首页非书脊关闭；book仅0..PAGE_MAX-1。返回是否消费，command仅触发时改写。
/// Active only for ordinary shelf content; disable swipe on non-spine Home. Book is 0..PAGE_MAX-1. Return consumption; change command only on activation.
bool pn_shelf_gesture_feed(pn_shelf_gesture_t *,bool active,bool swipe,unsigned count,int x,int y,bool valid,int book,uint64_t now,int *command);
/// 扩展内容手势：home_spines限定首页书脊内容区（y=[814,1085)）起手与越界取消，identity随模式、页索引或书目快照变化而取消。
/// Extended content gesture: home_spines restricts Home-spines origin and bounds to y=[814,1085) and cancels when mode, page index or snapshot identity changes.
bool pn_shelf_gesture_feed_ex(pn_shelf_gesture_t *,bool active,bool swipe,bool home_spines,uint32_t identity,unsigned count,int x,int y,bool valid,int book,uint64_t now,int *command);
/// 书架的可选外观与入口；全零（battery_percent=-1）等价于旧行为。
/// Optional shelf appearance and entries; all-zero with battery_percent=-1 matches the legacy behaviour.
typedef struct {
    bool home; ///< 首页读取实际最近快照，书库不画继续卡 / Home reads actual recent snapshots; library omits the continue card
    char home_date[40]; ///< owner准备的当地日期，空串表示未校时 / Owner-prepared local date; empty when unsynchronized
    const char *home_header; ///< 主页左上角自定义文案，NULL或空串显示PicoNano / Custom Home top-left text; NULL/empty shows PicoNano
    const pn_frame_t *home_banner; ///< 正在阅读上方自定义背景帧（684×146原始灰阶），NULL使用默认山水 / Custom Home top banner frame (684x146 raw grayscale); NULL uses default mountains
    bool home_banner_hide_text; ///< 隐藏首页横幅标题、副标题和日期 / Hide the Home banner title, subtitle and date
    uint16_t shortcuts; ///< 首页快捷菜单 / Home shortcuts
    uint8_t home_banner_depth; ///< 首页横幅颜色深浅（PN_HOME_BANNER_DEPTH_*，0为标准）/ Home banner shade (PN_HOME_BANNER_DEPTH_*, 0 standard)
    uint8_t home_recent_style,home_rhythm; ///< 首页最近阅读与节奏样式 / Home recent and rhythm styles
    pn_reading_summary_t reading; ///< 已加载的统计快照；known只对应继续卡同一本书 / Loaded statistics; known applies only to the Continue book
    pn_reading_month_t reading_month; ///< 本地当月日时长，仅月图使用 / Local daily dwell, used only by the monthly grid
    int battery_percent; ///< 0–100，<0不显示 / 0–100, hidden when negative
    bool list_mode; ///< 列表模式（每页5行）/ List mode, five rows per page
    bool folder_hidden; ///< 目录入口已收起 / Folder picker is hidden
    bool view_menu; ///< 书库视图菜单已展开 / Library view menu is open
    int view_menu_focus; ///< 可见菜单行的焦点，-1 无焦点 / Visible menu row focus, -1 for none
    uint8_t columns; ///< 网格3或4列，0默认3列 / Grid with three or four columns; zero defaults to three
    uint8_t style; ///< pn_shelf_style_t静态风格 / Static pn_shelf_style_t appearance
    uint8_t landscape_appearance; ///< 横屏网格或双向书脊设置 / Landscape grid or shared spine settings
    uint8_t sort; ///< pn_shelf_sort_t排列方式 / pn_shelf_sort_t library sort order
    const pn_catalog_folder_t *folder_choices; ///< 当前页的 8 个槽位，首页第一格为全部 / Eight slots on the current page, including All on page one.
    size_t folder_count,folder_selected,folder_focus,folder_page; ///< 实际目录总数、全局筛选序号、全局焦点与页码 / Real folder count, global selection and focus, and page index.
    const char *folder_label; ///< 非NULL时在书库信息栏展示目录筛选胶囊（如“全部”或子目录/外部目录名）/ When non-NULL, shows a folder filter pill in the library info row
    const pn_book_actions_t *actions; ///< 非NULL时在书架上叠画书籍操作面板（借用同一补字字体）/ When non-NULL, the book actions sheet is drawn over the shelf (sharing the fallback font)
    const pn_favorites_t *favorite_items; ///< 已验证的收藏快照，NULL不画标识 / Validated favorites snapshot; NULL hides markers
    const pn_read_marks_t *read_marks; ///< 已验证的手动已读/未读快照，NULL按进度100%判定 / Validated manual read marks; NULL falls back to 100% progress
    bool entertainment_tab; ///< 显示娱乐分类 / Show the entertainment category
    uint8_t entertainment; ///< 0书籍、1娱乐、2数独介绍；不含游戏状态 / 0 books, 1 entertainment, 2 Sudoku introduction; no game state
    bool favorites_tab; ///< 分类里显示“收藏” / Show Favorites among the categories
    bool favorites; ///< 当前为收藏视图 / Showing the favorites view
    bool recent; ///< 当前为书库“最近”分类视图 / Showing the library Recent tab view
    bool import_tile; ///< 最后一页空格放“导入图书”卡、空书架给“导入图书”按钮 / An import tile in a free last-page slot and an import button on an empty shelf
    bool layout_toggle; ///< 显示网格/列表切换 / Show the grid/list toggle
    bool search; ///< 兼容保留，书架不提供搜索入口 / Retained for compatibility; no shelf search entry
    bool query; ///< 当前为搜索结果，标题改为“搜索结果”、入口改为“清除” / Showing search results: heading says results and the entry says Clear
    bool ble_enabled; ///< 蓝牙翻页器开关已启用（横屏首页快捷设置蓝牙键状态展示）/ BLE page-turner master switch enabled (shown on Landscape Home quick setting)
    bool ble_connected; ///< 蓝牙翻页器已连接（横屏首页快捷设置蓝牙键连接态展示）/ BLE page-turner connected (shown on Landscape Home quick setting)
} pn_shelf_options_t;
/// 计算当前书架页与首页模式的稳定快照身份（不受异步封面或时钟重绘影响）。/ Compute a stable snapshot identity for the active shelf page and Home mode (invariant across async covers or clock repaints).
uint32_t pn_shelf_gesture_identity(const pn_catalog_page_t *page,const pn_shelf_options_t *options);
/// 同源的可见容量与样式缩略预览，纯绘制。/ Shared visible capacity and miniature style preview; drawing only.
/// 在分页后选择每层最近读过的书，无记录时使用本次种子，重绘复用结果。/ Pick each tier's latest read or a seeded choice; repaints reuse the page snapshot.
void pn_shelf_prepare_spines(pn_catalog_page_t *,const pn_recent_snapshot_t *,uint32_t seed);
/// 首页书脊页首使用展开封面槽。/ The first entry on a Home spine page uses the face-out cover slot.
void pn_shelf_prepare_home_spines(pn_catalog_page_t *);
/// 移动视图菜单焦点，跳过禁用项。/ Move view-menu focus, skipping disabled choices.
int pn_shelf_view_move(const pn_shelf_options_t *options,bool previous);
/// 取当前菜单焦点命令，无焦点时沿用当前视图。/ Resolve the focused command, defaulting to the current view.
int pn_shelf_view_select(const pn_shelf_options_t *options);
/// 判断命令是否为当前菜单可执行的工具。/ Check if a tool command is available in this menu.
bool pn_shelf_view_tool(const pn_shelf_options_t *options,int command);
size_t pn_shelf_capacity(const pn_shelf_options_t *options);
/// 按可见书目分页，横屏首页单独保留正在阅读。/ Page visible history and keep the current book separate on landscape Home.
pn_status_t pn_shelf_recent_page(const pn_recent_snapshot_t *snapshot,bool home,size_t start,size_t limit,pn_catalog_page_t *page);
/// 不依赖封面缓存的横屏续读快照。/ Landscape resume snapshot independent of the cover cache.
static inline const pn_catalog_item_t *pn_shelf_current(const pn_catalog_page_t *page){
    return page && page->has_current && page->count<PN_CATALOG_PAGE_MAX?&page->items[page->count]:NULL;
}
void pn_shelf_style_preview(pn_frame_t *frame,unsigned style,unsigned columns,int x,int y,int w,int h);
/// 使用实际横屏封面装饰绘制设置小样。/ Draw settings samples with the actual landscape cover decoration.
void pn_shelf_land_style_preview(pn_frame_t *frame,unsigned style,unsigned columns,uint8_t overrides,int x,int y,int w,int h);
/// 带选项的绘制与命中（options可为NULL）。list_mode下每页5行，条目序号按行计。
/// Drawing and hit testing with options (may be NULL). In list mode a page has five rows and item numbers count rows.
pn_status_t pn_shelf_render_ex(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,const pn_shelf_options_t *options);
/// 仅焦点改变时更新已确认底图；页面/封面/选项须保持相同，EMPTY免呈现，叠层返回UNSUPPORTED。不打开文件。
/// Update a confirmed base when only focus changes; page/covers/options must match, EMPTY skips presentation, and overlays return UNSUPPORTED. Never opens files.
pn_status_t pn_shelf_render_focus(const pn_catalog_page_t *,pn_font_t *,pn_frame_t *,int,int,const pn_shelf_covers_t *,const pn_shelf_options_t *);
#define PN_HOME_QUICK_BASE ((int)PN_CATALOG_PAGE_MAX) ///< 书目索引之后的四个快捷位 / Four shortcuts following book indices
/// 仅横屏包含快捷位，-1 表示到达页边界。/ Include shortcuts only in landscape and return -1 at a page boundary.
int pn_home_focus_move(const pn_catalog_page_t *page,int before,bool previous,bool paged);
/// 触控和按键共享同一快捷位映射。/ Touch and keys share the same shortcut mapping.
int pn_home_command(uint16_t shortcuts,unsigned slot);
int pn_shelf_hit_ex(const pn_catalog_page_t *page,int x,int y,const pn_shelf_options_t *options);
/// 字母跳转页：A–Z、#与返回，纯绘制。/ Letter-index page with A–Z, # and Back, paint only.
pn_status_t pn_shelf_index_render(pn_font_t *font,pn_frame_t *frame);
/// 命中返回'a'–'z'或'#'，返回键为'<'，空白0。/ Hits return 'a'–'z' or '#', '<' for Back, 0 for blank space.
char pn_shelf_index_hit(int x,int y);
/// 传输已装配的平台显式启用按钮，旧入口保持隐藏。/ Explicitly enable the button on wired platforms; legacy entries keep it hidden.
pn_status_t pn_shelf_render_mode_with_transfer(const pn_catalog_page_t *,pn_font_t *,pn_frame_t *,int,bool,bool);
int pn_shelf_hit_with_transfer(const pn_catalog_page_t *,int,int,bool);
/// 同上并绘制covers中已就绪的缩略图；covers可为NULL，纯绘制不提取封面。
/// Same as above, also drawing ready thumbnails from covers; covers may be NULL; drawing never extracts covers.
pn_status_t pn_shelf_render_covers(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers);

/// 同pn_shelf_render_covers，另按font_path打开一份字体作书名缺字回退（NULL或打开失败则只用UI字体）；绘制后立即关闭，不长期持有租约。
/// Same as pn_shelf_render_covers, additionally opening font_path as a title glyph fallback (UI font only when NULL or on failure); closed right after drawing so no lease is held long-term.
pn_status_t pn_shelf_render_with_font_file(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,
    pn_pool_t *pool,pn_media_t *media,const char *font_path);
/// 同上，带选项。/ Same with options.
pn_status_t pn_shelf_render_with_font_file_ex(const pn_catalog_page_t *page,pn_font_t *font,pn_frame_t *frame,int selected,bool recent,bool transfer,const pn_shelf_covers_t *covers,
    pn_pool_t *pool,pn_media_t *media,const char *font_path,const pn_shelf_options_t *options);
/// 控制层为焦点准备与完整绘制相同的补字作用域；纯列表标记无需打开外置字体。/ Controller prepares the same fallback scope for focus as full painting; list markers need no external font opens.
pn_status_t pn_shelf_focus_with_font_file(const pn_catalog_page_t *,pn_font_t *,pn_frame_t *,int,int,const pn_shelf_covers_t *,pn_pool_t *,pn_media_t *,const char *,const pn_shelf_options_t *);

/// 用书库装帧与字形绘制示例。/ Preview the library bindings and lettering.
pn_status_t pn_shelf_spine_preview(pn_font_t *,pn_frame_t *,int x,int y,uint8_t slot);
