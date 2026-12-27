/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：固定内存的文件书目分页，借用已挂载介质租约。
 * English: fixed-memory file catalog pagination borrowing mounted-media leases.
 * 冻结：不写文件、不追随符号链接、不用路径充当内容身份。
 * Frozen: no file writes or symlink following; paths are not content identity.
 */
#pragma once
#include "pn_favorites.h"
#include "pn_scan_dirs.h"
#include "pn_shelf_prefs.h"
#include "pn_storage.h"
#include "pn_recent.h"
#define PN_SPINE_ROWS 3
#define PN_SPINES_PER_ROW 8
#define PN_CATALOG_PAGE_MAX (PN_SPINE_ROWS*PN_SPINES_PER_ROW)
#define PN_CATALOG_PAGE_DEFAULT 6 ///< 旧目录入口仍返回6项 / Legacy catalog entries still return six items
#define PN_CATALOG_NAME_MAX 768
#define PN_CATALOG_PATH_MAX 1024

typedef enum {PN_BOOK_TXT=1,PN_BOOK_EPUB,PN_BOOK_PDF,PN_BOOK_FB2,PN_BOOK_CBZ,PN_FILE_TTF,PN_FILE_IMAGE} pn_book_format_t;
/// EPUB 和 CBZ 共用归档阅读器，保留原始格式。/ Preserve the format while sharing the archive reader.
static inline bool pn_book_is_archive(pn_book_format_t f){return f==PN_BOOK_EPUB || f==PN_BOOK_CBZ;}
/// PDF值保留给旧索引/失败路径兼容，但书架不再扫描或支持.pdf。/ The PDF value remains for legacy index/failure-path compatibility; the shelf no longer scans or supports .pdf.
typedef struct {
    char name[PN_CATALOG_NAME_MAX]; ///< 原始UTF8文件名 / Original UTF8 filename
    char path[PN_CATALOG_PATH_MAX]; ///< 原实例路径，不是身份 / Instance path, not identity
    uint64_t size; ///< 源字节数 / Source byte size
    int64_t mtime; ///< 文件修改时间（秒），仅用于按添加时间排序，不作身份 / File modification time (seconds), used only for added-time sorting, never identity
    pn_book_format_t format; ///< 识别扩展名，不代表解析已支持 / Extension recognition, not implemented decoding
    pn_book_id_t expected; ///< 最近记录的预期身份 / Expected identity for recent records
    uint16_t progress; ///< 最近预览百分比万分数 / Recent preview in basis points
    bool identified; ///< 打开前必须核对expected / Must check expected before presenting
    bool prefer_embedded; ///< 展开封面的 EPUB 优先读取书内图 / Face-out EPUBs prefer the embedded image
    bool has_progress; ///< progress来自阅读记录（不要求核对身份）/ progress comes from a reading record (no identity check implied)
} pn_catalog_item_t;
typedef struct {
    pn_catalog_item_t items[PN_CATALOG_PAGE_MAX]; ///< 最多二十四条 / At most twenty-four entries
    size_t count; ///< 本页数量 / Page count
    bool has_current; ///< 横屏首页将正在阅读单独放在 items[count]，不计入分页 / Landscape Home reserves items[count] for the current book outside pagination
    bool skip_spine_covers; ///< 只加载正面封面，跳过书脊条带 / Load face-out covers only, skipping spine strips
    uint8_t face_count,face_indices[PN_SPINE_ROWS]; ///< 本页每层朝前书籍的序号 / Face-out book index for each occupied shelf
    size_t skipped; ///< 非法/过长等跳过数量 / Invalid/overlong entries skipped
    bool more; ///< 此游标后还有条目 / More entries after this cursor
    size_t index; ///< 本页首项在整个排序列表中的序号（从0起）/ Zero-based position of the first entry in the whole sorted list
    size_t per_page; ///< 输出：本页容量（1至24），列表模式为5 / Output: this page's capacity (1 to 24), 5 in list mode
    size_t total; ///< 排序列表条目总数（同一次扫描得到）/ Total entries in the sorted list, from the same scan
} pn_catalog_page_t;
/// after为空从头，其他用前页末尾完整name；不分配整库，扫描后按UTF8字节顺序取六条。
/// Empty after starts at beginning, otherwise use full last name from prior page; no whole-library allocation, six entries ordered by UTF8 bytes.
pn_status_t pn_catalog_page(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,
    const char *after,pn_catalog_page_t *page);

/// 取before之前最近六条，仍按升序返回；无须保留全库或所有历史游标。
/// Get nearest six entries before the cursor in ascending order, without whole-library or cursor-history storage.
pn_status_t pn_catalog_page_before(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,
    const char *before,pn_catalog_page_t *page);
/// 将单条阅读记录映射到书目，不分配整页。/ Map one reading record to a catalog entry without allocating a page.
pn_status_t pn_catalog_recent_item(const pn_recent_item_t *,pn_catalog_item_t *);
/// 最近快照映射为六行，路径完整，过长显示名按字符边界省略。
/// Map a recent snapshot into six rows, preserving paths and eliding long display names at character boundaries.
pn_status_t pn_catalog_recent_page(const pn_recent_snapshot_t *snapshot,size_t start,pn_catalog_page_t *page);

/// 书名排序：拼音首字母（GB2312一级汉字）与拉丁字母交错，其余字符排在字母后，完全同键再按字节；全序，可作分页游标。
/// Title order: pinyin initials (GB2312 level-1 hanzi) interleave with Latin letters, other characters follow letters, byte order breaks ties; a total order usable as page cursors.
int pn_catalog_compare(const char *a,const char *b);
/// 索引字母：a–z；数字/符号开头为'#'；其他（如二级汉字、假名）为'~'。/ Index letter: a–z; '#' for digits/symbols; '~' for others such as level-2 hanzi or kana.
char pn_catalog_initial(const char *name);
/// 从字母letter（a–z）起的第一页（含之后所有字母及'~'）；'#'即首页。/ First page from letter (a–z) onward, including later letters and '~'; '#' is the first page.
pn_status_t pn_catalog_page_from(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,char letter,pn_catalog_page_t *page);
/// 字体目录专用，仅TTF/OTF扩展名；仍须实际引擎校验。/ Font-only directory pages, TTF/OTF extensions only; actual engine validation remains required.
pn_status_t pn_catalog_font_page(pn_media_t *,const pn_media_lease_t *,const char *,const char *,pn_catalog_page_t *);
/// 字体目录向前六项，源/输出规则同普通目录。/ Previous six font items using the same source/output rules as regular catalogs.
pn_status_t pn_catalog_font_page_before(pn_media_t *,const pn_media_lease_t *,const char *,const char *,pn_catalog_page_t *);
/// 壁纸目录专用，仅JPG/JPEG/PNG扩展名；内容仍须解码器确认。/ Wallpaper-only pages with JPG/JPEG/PNG extensions; content still requires decoder confirmation.
pn_status_t pn_catalog_image_page(pn_media_t *,const pn_media_lease_t *,const char *,const char *,pn_catalog_page_t *);
/// 壁纸目录向前六项。/ Previous six wallpaper items.
pn_status_t pn_catalog_image_page_before(pn_media_t *,const pn_media_lease_t *,const char *,const char *,pn_catalog_page_t *);
/// 按名称和指定行数分页。/ Page images by name with the requested row count.
pn_status_t pn_catalog_image_page_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,
    const char *cursor,bool previous,size_t limit,pn_catalog_page_t *page);
/// 按名称及完整路径分页，空游标从首项开始。/ Page by name and full path, starting at the first item with a null cursor.
pn_status_t pn_catalog_image_page_from_item(pn_media_t *,const pn_media_lease_t *,const char *,
    const pn_catalog_item_t *cursor,bool previous,pn_catalog_page_t *);
typedef void (*pn_catalog_image_visit_fn)(void *ctx,const char *path); ///< 回调期间借用的原图路径 / Source path borrowed for the duration of the callback
/// 遍历同图片列表一致的目录，不排序、分配整页或保留路径。/ Visit the same sources as the image list without sorting, allocating a page, or retaining paths.
pn_status_t pn_catalog_visit_images(pn_media_t *media,const pn_media_lease_t *lease,const char *dir,pn_catalog_image_visit_fn visit,void *ctx);

/// 把阅读记录里的进度填进本页同路径的条目（has_progress=true），不改变identified。
/// Fill reading-record progress into entries of this page with the same path (has_progress=true) without touching identified.
void pn_catalog_apply_recent(pn_catalog_page_t *page,const pn_recent_snapshot_t *snapshot);

#define PN_CATALOG_QUERY_MAX 24 ///< 搜索词最长字符数 / Longest search query in characters
/// name是否匹配query（小写a–z/0–9；命中英文原文或汉字拼音首字母序列的连续片段，空query匹配全部）。
/// Whether name matches query (lowercase a–z/0–9; hits plain Latin text or a run of the pinyin-initial sequence; an empty query matches everything).
bool pn_catalog_match(const char *name,const char *query);
/// 同pn_catalog_page/pn_catalog_page_before，但只列出匹配query的书；total/index按匹配结果计。
/// Like pn_catalog_page/pn_catalog_page_before but listing only books matching query; total/index count matches only.
pn_status_t pn_catalog_search_page(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *query,const char *after,pn_catalog_page_t *page);
pn_status_t pn_catalog_search_page_before(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *query,const char *after,pn_catalog_page_t *page);

/// 指定每页条数limit（1至24，0表示6）的取页函数，其余语义同无后缀版本；列表模式每页5本。
/// Paging functions with an explicit entries-per-page limit (1 to 24, 0 means 6), otherwise like the unsuffixed versions; list mode uses 5.
pn_status_t pn_catalog_page_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *after,size_t limit,pn_catalog_page_t *page);
pn_status_t pn_catalog_page_before_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *before,size_t limit,pn_catalog_page_t *page);
pn_status_t pn_catalog_page_from_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,char letter,size_t limit,pn_catalog_page_t *page);
pn_status_t pn_catalog_search_page_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *query,const char *after,size_t limit,pn_catalog_page_t *page);
pn_status_t pn_catalog_search_page_before_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *query,const char *before,size_t limit,pn_catalog_page_t *page);
pn_status_t pn_catalog_recent_page_n(const pn_recent_snapshot_t *snapshot,size_t start,size_t limit,pn_catalog_page_t *page);
/// 收藏夹映射为一页（不扫描目录）；文件不存在的条目大小为0。/ Map favorites into a page without scanning; missing files get size 0.
pn_status_t pn_catalog_favorites_page(const pn_favorites_t *favorites,size_t start,size_t limit,pn_catalog_page_t *page);
/// 校验单个书籍条目，不追随链接、不读取内容；仅元数据不是身份。/ Validate one book entry without links or content reads; metadata is never identity.
pn_status_t pn_catalog_item(pn_media_t *,const pn_media_lease_t *,const char *,const char *,pn_catalog_item_t *);
/// 按指定排列方式固定内存分页：NAME按书名，ADDED按文件修改时间降序，RECENT按最近阅读顺序；cursor为空从头，非空按previous向前/向后翻页。
/// Fixed-memory paging by sort order: NAME by title, ADDED by mtime descending, RECENT by recent-reading rank; NULL cursor starts at page 0, non-NULL pages backward/forward per previous.
pn_status_t pn_catalog_page_sorted_n(pn_media_t *media,const pn_media_lease_t *lease,const char *directory,const char *query,
    pn_shelf_sort_t sort,const pn_recent_snapshot_t *recent,const pn_catalog_item_t *cursor,bool previous,size_t limit,pn_catalog_page_t *page);

/// 校验非空UTF8安全文件名，不访问介质。/ Validate a nonempty safe UTF-8 filename without media access.
bool pn_catalog_name_valid(const char *);

#define PN_CATALOG_FOLDER_PAGE_SIZE 8u ///< 每页两列四行，首页含全部目录 / Two columns by four rows, including All on page one
typedef struct {
    char path[PN_SCAN_PATH_MAX]; ///< 完整路径，空串表示全部目录 / Full path, empty for All
    uint8_t external; ///< 默认子目录为零，外部目录按登记顺序从一开始 / Zero for local, otherwise one-based registry position
} pn_catalog_folder_t;
typedef struct {
    pn_catalog_folder_t selected; ///< 已选路径，翻页或取消不改变 / Active filter, independent of browsing and cancellation
    pn_catalog_folder_t items[PN_CATALOG_FOLDER_PAGE_SIZE]; ///< 可见页，页内下标从零开始 / Visible page indexed from zero
    pn_catalog_folder_t pending[PN_CATALOG_FOLDER_PAGE_SIZE]; ///< 取页成功后才替换可见页 / Candidate page committed only on success
    size_t total; ///< 实际目录数，不计全部目录 / Folder count excluding All
    size_t index; ///< 已选目录全局序号，零为全部 / Global selected index, zero for All
    size_t focus; ///< 当前焦点全局序号 / Global focused index
} pn_catalog_folders_t;
typedef enum {
    PN_FOLDER_OPEN, ///< 定位到所选目录 / Open on the selected folder
    PN_FOLDER_PREV_PAGE,PN_FOLDER_NEXT_PAGE, ///< 触控分页 / Touch paging
    PN_FOLDER_PREV_ITEM,PN_FOLDER_NEXT_ITEM ///< 按键循环移焦 / Wrap keyboard focus
} pn_folder_move_t;
/// 清除筛选，保持已读页不变。/ Clear the active filter without changing the buffered page.
static inline void pn_catalog_folders_clear_filter(pn_catalog_folders_t *f){
    f->index=0;f->selected=(pn_catalog_folder_t){0};
}
/// 取完整目录末段，空路径返回全部。/ Return the full leaf name, or All for an empty path.
const char *pn_catalog_folder_name(const pn_catalog_folder_t *folder);
/// 刷新目录总数，按路径跟踪已选目录，不缓存全表。/ Recount folders and track selection by path without a full list.
pn_status_t pn_catalog_folders_refresh(pn_media_t *,const pn_media_lease_t *,const char *root,pn_catalog_folders_t *);
/// 跨页时临时取得只读租约，同页移焦不读卡。/ Acquire a read lease for page changes only, never for focus within a page.
pn_status_t pn_catalog_folders_move(pn_media_t *,const char *root,pn_catalog_folders_t *,pn_folder_move_t);
/// 按可见页的局部位置选择，拒绝空格。/ Select a page-local slot, rejecting empty cells.
bool pn_catalog_folders_pick(pn_catalog_folders_t *,size_t slot);
