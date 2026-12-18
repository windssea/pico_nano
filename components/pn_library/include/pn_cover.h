/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：书架封面提取、灰阶缩略图与可重建TF缓存。
 * English: shelf cover extraction, grayscale thumbnails and a rebuildable TF cache.
 * 冻结：原书/侧车只读；只写缓存目录；不改阅读位置；失败不改输出缩略图。
 * Frozen: books/sidecars are read-only; only the cache directory is written; reading positions untouched; failures never change the output thumbnail.
 */
#pragma once
#include "pn_catalog.h"
#include "pn_frame.h"
#define PN_COVER_WIDTH 184 ///< 网格封面宽，见UI_UX书架布局 / Grid cover width, see the shelf layout in UI_UX
#define PN_COVER_HEIGHT 256 ///< 网格封面高 / Grid cover height
#define PN_COVER_BYTES (PN_COVER_WIDTH*PN_COVER_HEIGHT/2)
/// 区分同一路径的封面优先级，用于像素缓存和开书预览。/ Distinguish source preferences for cached pixels and opening previews.
pn_status_t pn_cover_path_id(const pn_catalog_item_t *item,pn_book_id_t *id);
#define PN_COVER_CACHE_VERSION 6 ///< ZIP兼容及提取修正后重建失败记录 / Rebuild failure records after ZIP compatibility and extraction fixes
#define PN_COVER_SLOT_LAST 12 ///< 最近阅读卡使用的额外槽 / Extra slot used by the continue-reading card

/// 单书封面状态。/ Per-book cover state.
typedef enum {
    PN_COVER_NONE=0, ///< 不提取或无封面，显示排版卡 / Not extracted or no cover; draw the typographic card
    PN_COVER_PENDING, ///< 等待后台逐条提取 / Waiting for incremental extraction
    PN_COVER_READY, ///< 缩略图已完整校验可绘制 / Thumbnail fully verified and drawable
    PN_COVER_FAILED ///< 封面存在但损坏/超限，书仍可打开 / Cover present but corrupt/over budget; the book still opens
} pn_cover_state_t;

/// 已验证作品元数据；空串使用文件名回退。/ Verified publication metadata; empty strings use filename fallback.
typedef struct {
    char title[512]; ///< OPF作品名 / OPF publication title
    char author[512]; ///< OPF作者，不从文件名猜测 / OPF author, never guessed from filenames
} pn_book_display_t;

/// 只读单书已有PNCV缓存，完整CRC/来源复核后才写输出；未命中不解码或写盘，临时内存约48KiB。
/// Read one existing PNCV cache only; publish outputs after complete CRC/source checks; misses never decode or write, using about 48 KiB temporary memory.
pn_status_t pn_cover_cached_one(pn_pool_t *pool,pn_media_t *media,const char *cache_dir,const pn_catalog_item_t *item,pn_frame_t *thumb,pn_book_display_t *display);

/// 展开封面在输入松开后尽早启动；其他页面沿用原等待时间。/ Start face-out covers soon after release and keep the normal delay on other pages.
static inline unsigned pn_cover_idle_delay_ms(const pn_catalog_page_t *page){
    return page && page->face_count ? 80u : 250u;
}
/// 书脊页按展开位置绑定封面，含仍未准备的密排书库页。/ Spine pages bind face-out slots, including dense library pages before preparation.
static inline bool pn_shelf_face_cover_slots(const pn_catalog_page_t *page){
    return page && (page->face_count || page->per_page==PN_CATALOG_PAGE_MAX);
}
/// 书脊页仅为展开书保留完整槽。/ Only face-out books retain full slots on spine pages.
static inline size_t pn_shelf_page_cover_count(const pn_catalog_page_t *page){
    if(!page)return 0;
    if(pn_shelf_face_cover_slots(page))return page->face_count<=PN_SPINE_ROWS?page->face_count:0;
    return page->count<PN_COVER_SLOT_LAST?page->count:PN_COVER_SLOT_LAST;
}
/// 查找该书当前绑定的封面槽，未展开的书返回 SIZE_MAX。/ Find the current cover slot; an unexposed spine returns SIZE_MAX.
static inline size_t pn_shelf_item_cover_slot(const pn_catalog_page_t *page,size_t index){
    size_t slots=pn_shelf_page_cover_count(page);
    if(pn_shelf_face_cover_slots(page)){
        for(size_t i=0;i<slots;i++)if(page->face_indices[i]==index)return i;
        return SIZE_MAX;
    }
    return index<slots?index:SIZE_MAX;
}

/// 当前书目页最多十二条封面槽外加一个“继续阅读”槽，调用方拥有，可放pool或静态区。
/// Up to twelve cover slots for the current catalog page plus one continue-reading slot, caller-owned in pool or static storage.
typedef struct {
    uint8_t pixels[PN_COVER_SLOT_LAST+1][PN_COVER_BYTES]; ///< 4bpp行内低半字节在左 / 4bpp rows, left pixel in low nibble
    pn_cover_state_t state[PN_COVER_SLOT_LAST+1]; ///< 每槽状态 / Per-slot state
    pn_status_t reason[PN_COVER_SLOT_LAST+1]; ///< 最后一次提取结果 / Last extraction status
    pn_book_display_t display[PN_COVER_SLOT_LAST+1]; ///< 当前槽展示快照 / Current slot display snapshots
    bool has_last; ///< last有效 / last is valid
    pn_catalog_item_t last; ///< 继续阅读的书（路径、名称、进度） / The continue-reading book (path, name, progress)
    uint16_t cache_dirty; ///< 已验证待写槽，重绑随来源移动，离页不继续写 / Verified pending writes move with their sources on rebind; off-page writes stop
    uint8_t cache_key[PN_COVER_SLOT_LAST+1][33]; ///< 重试与内存复用的来源快照，不是书籍身份 / Source snapshots for retries and resident reuse, never book identity
    size_t cache_budget[PN_COVER_SLOT_LAST+1]; ///< 失败结论的原解码预算 / Original decode budget for failure outcomes
    uint8_t resident_path_hash[PN_COVER_SLOT_LAST+1][32]; ///< 完整路径字符串的SHA，仅匹配封面来源，不是书籍内容身份 / SHA of the full path string for cover-source matching, never book content identity
    pn_book_format_t resident_format[PN_COVER_SLOT_LAST+1]; ///< 已验证槽的格式 / Format of each verified slot
    pn_media_t *resident_media; ///< 可重用像素所属介质对象 / Media object owning reusable pixels
    uint64_t resident_epoch,resident_media_id; ///< 像素所属介质代次与实例号 / Media generation and instance ID owning the pixels
    uint64_t resident_writes[PN_COVER_SLOT_LAST+1]; ///< 各槽来源键验证时介质的替换租约计数；未变则书与旁图不可能变化 / Per-slot media replacing-lease count when its source key was verified; unchanged means the book and sidecars cannot have changed
    uint16_t resident_valid; ///< 路径、来源键和当前像素/结论一致的槽 / Slots whose path, source key and current pixels/outcome agree
    uint16_t resident_deferred; ///< 离页暂停的待写资格，重绑回来再写 / Pending persistence paused off-page, resumed when rebound
    uint32_t spine_ready; ///< 当前页已验证的书背位图 / Verified spine strips by page index
    uint32_t spine_done; ///< 已从缓存或解码完成判定的书背位图 / Spine slots already resolved from cache or decoding
    uint8_t spine_next; ///< 待处理书目下标，满页上限表示结束 / Next catalog index or page capacity when done
    bool spine_active; ///< 临时整图槽正在服务收起书 / Temporary full slot serves a closed book
} pn_shelf_covers_t;

/// 借用当前绑定页的书背像素，重绑后失效。/ Borrow spine pixels until the next page bind.
bool pn_shelf_spine_frame(const pn_shelf_covers_t *covers,size_t index,pn_frame_t *frame);

typedef struct {
    pn_book_display_t display; ///< 完整来源复核后的标题/作者 / Title and author after complete source checks
    uint8_t pixels[PN_COVER_BYTES]; ///< 原生缩略图副本，不借用可回收槽 / Native thumbnail copy, never borrowing an evictable slot
    bool ready; ///< 像素可用；仅元数据时为false / Pixels are ready; false for metadata-only previews
} pn_book_preview_t;
/// 只复用已验证常驻/PNCV，不解析书或解码；失败清空out，输出不借用槽。/ Reuse verified resident/PNCV data without parsing books or decoding; failure clears out and outputs never borrow slots.
pn_status_t pn_cover_preview(pn_pool_t *,pn_media_t *,const char *,const pn_catalog_item_t *,const pn_shelf_covers_t *,pn_book_preview_t *out);

/// 产品owner持有的可暂停缓存写入；零初始化，释放池/介质前abort。/ Resumable cache writer owned by the product owner; zero-initialize and abort before releasing pool/media.
typedef struct {
    void *impl; ///< 自有暂存与租约，不借用封面槽 / Owned staging and lease without borrowing cover slots
} pn_cover_write_t;
/// 是否还有缓存步骤；不表示缓存已经持久化。/ Whether cache steps remain, without claiming persistence.
bool pn_cover_write_pending(const pn_cover_write_t *write);
/// 放弃未提交缓存并释放文件/租约；不提交剩余数据。/ Discard uncommitted cache and release files/lease without finishing the write.
void pn_cover_write_abort(pn_cover_write_t *write);
/// 一次CRC最多4KiB或一个文件阶段；BUSY需继续，取消仅暂停；OK仅在替换完成后返回。
/// At most 4 KiB of CRC or one file stage; BUSY needs continuation, cancellation pauses, and OK requires completed replacement.
pn_status_t pn_cover_write_step(pn_cover_write_t *write);

typedef struct {
    pn_cover_write_t writer; ///< 独立持久化状态 / Independent persistence state
    void *extract; ///< 自有解析/解码上下文，不借用UI槽 / Owned parsing/decoding context without borrowed UI slots
    uint16_t cache_checked; ///< 当前绑定已探测缓存的槽；abort后清零 / Cache-probed slots for the current binding; cleared on abort
} pn_cover_work_t; ///< 产品owner零初始化且不可移动的后台任务 / Product-owner background task, zero-initialized and never moved while active
/// 是否有解码或持久化待续；不是完成回执。/ Whether decoding or persistence remains, never a completion receipt.
bool pn_cover_work_pending(const pn_cover_work_t *);
/// 放弃全部暂定工作，关源/解码器/租约；不提交像素。/ Discard provisional work, closing sources/decoders/leases without presenting pixels.
void pn_cover_work_abort(pn_cover_work_t *);
/// 每轮只探测一个PENDING槽的磁盘缓存，不解析书籍或写盘；EMPTY表示探测结束。重绑前须abort。
/// Probe disk cache for only one PENDING slot per call without book parsing or writes; EMPTY means probes finished. Abort before rebinding.
pn_status_t pn_shelf_covers_cache_step(pn_cover_work_t *,pn_shelf_covers_t *,const pn_catalog_page_t *,pn_pool_t *,pn_media_t *,const char *,bool *);

/// 提取单本封面并contain缩放到thumb整帧（白底居中）；EPUB用OPF声明或cover文件名候选，TXT用同名侧车。
/// Extract one cover and contain-fit it into the whole thumb frame (centered on white); EPUB uses OPF declarations or cover filename candidates, TXT uses same-basename sidecars.
/// salt为XML哈希盐，须来自可信随机源；budget限制本次全部临时分配并同时计入pool。
/// salt is the XML hash salt from a trusted random source; budget caps all temporary allocations, which are also charged to pool.
/// 无封面EMPTY；图片/ZIP校验失败CORRUPT；任何非OK都不改thumb，结束时本次分配全部释放。
/// EMPTY without a cover; CORRUPT for image/ZIP verification failures; any non-OK result leaves thumb unchanged and every allocation is released.
pn_status_t pn_cover_render(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const pn_catalog_item_t *item,
    const uint8_t salt[16],size_t budget,pn_frame_t *thumb);

/// 按页面重置：TXT/EPUB为PENDING，其他格式NONE。/ Reset for a page: TXT/EPUB become PENDING, other formats NONE.
void pn_shelf_covers_reset(pn_shelf_covers_t *covers,const pn_catalog_page_t *page);
/// 设置或清除继续阅读的书（item为NULL清除）；下次reset/step/cached起为其提取封面。
/// Set or clear the continue-reading book (NULL clears it); its cover is extracted by later reset/step/cached calls.
void pn_shelf_covers_set_last(pn_shelf_covers_t *covers,const pn_catalog_item_t *item);
/// 当前页/继续阅读槽是否仍有封面结论待提取；不含缓存写盘。/ Whether page/continue-reading slots still await extraction, excluding cache persistence.
bool pn_shelf_covers_pending(const pn_shelf_covers_t *,const pn_catalog_page_t *);
/// 只从缓存填充PENDING槽，供首次绘制前调用以免墨水屏二次刷新；未命中仍PENDING，介质失效STALE_MEDIA。
/// Fill PENDING slots from the cache only, called before the first paint to avoid a second e-ink refresh; misses stay PENDING, STALE_MEDIA on invalidation.
pn_status_t pn_shelf_covers_cached(pn_shelf_covers_t *covers,const pn_catalog_page_t *page,pn_pool_t *pool,pn_media_t *media,const char *cache_dir,bool *changed);
/// owner先abort任务；重绑页/继续阅读，复核来源键后原位重排已验证槽，缺失才读PNCV；可用空槽保留离页像素，预算不扩大。
/// Abort work first; rebind page/continue-reading, recheck source keys and rearrange verified slots in place, reading PNCV only on misses; spare slots retain off-page pixels within the same budget.
/// cache_dir为空时只复核可匹配的内存源，无内存结果的来源stat与磁盘读取由cache_step延后。
/// With NULL cache_dir, validate only matching resident sources; cache_step defers source stats and disk reads for absent results.
pn_status_t pn_shelf_covers_bind(pn_shelf_covers_t *,const pn_catalog_page_t *,const pn_catalog_item_t *last,pn_pool_t *,pn_media_t *,const char *cache_dir,bool *changed);
/// 空闲时处理下一条PENDING；单次解码仍同步，changed表示需要重绘。
/// Process the next PENDING slot while idle; individual decodes remain synchronous, and changed requests a redraw.
/// 内部短暂取得READ读书/缓存，需写缓存时另取WRITE；cache_dir为NULL不用缓存，由可信owner给出。
/// Briefly acquires READ for book/cache reads and WRITE for cache stores; NULL cache_dir disables caching; the directory comes from a trusted owner.
/// budget为单书解码上限（大渐进式JPEG需数MiB）；无剩余EMPTY；介质失效/占用返回STALE_MEDIA/BUSY并保留PENDING；单书失败记FAILED并返回OK。
/// budget caps one book's decode (large progressive JPEGs need several MiB); EMPTY when none remain; STALE_MEDIA/BUSY keep the slot PENDING; per-book failures become FAILED and return OK.
pn_status_t pn_shelf_covers_step(pn_shelf_covers_t *covers,const pn_catalog_page_t *page,pn_pool_t *pool,pn_media_t *media,
    const char *cache_dir,const uint8_t salt[16],size_t budget,bool *changed);
/// 产品空闲入口：先推进缓存写入，再提取下一本；BUSY表示本轮有进展，单书解析/解码仍同步。
/// Product idle entry: advance cache writes before extracting another book; BUSY means work remains, while parsing/decoding one book is still synchronous.
/// write必须零初始化，任何前台操作/导航/介质交接前abort；缓存失败不使已验证缩略图失效。
/// Zero-initialize write and abort before foreground actions/navigation/media handoff; cache failures do not invalidate verified thumbnails.
pn_status_t pn_shelf_covers_idle(pn_cover_write_t *write,pn_shelf_covers_t *covers,const pn_catalog_page_t *page,pn_pool_t *pool,pn_media_t *media,
    const char *cache_dir,const uint8_t salt[16],size_t budget,bool *changed);
/// 产品分步入口：一个出版物阶段/4KiB元信息XML、八个解码子步骤、四行缩小或一个持久化阶段；BUSY待续。
/// Product staged entry: one publication stage/4 KiB metadata XML, eight decoder substeps, four downsampled rows, or one persistence stage; continue on BUSY.
/// 完整校验及来源复核前槽不变；ZIP目录、模型排序关联、图像头和单个系统调用仍可能阻塞。
/// Slots stay unchanged until complete checks and source revalidation; ZIP directories, model sorting/linking, image headers and individual system calls may still block.
/// 可见槽先补齐，再从已验证槽快照写盘；显示可在pending为false后进行，无须等待缓存提交。
/// Fill visible slots before snapshotting them to disk; display once pending is false, without waiting for cache commits.
pn_status_t pn_shelf_covers_work(pn_cover_work_t *,pn_shelf_covers_t *,const pn_catalog_page_t *,pn_pool_t *,pn_media_t *,const char *,const uint8_t[16],size_t,bool *);
/// 槽位已就绪时绑定只读帧视图，否则false。/ Bind a read-only frame view for a ready slot, otherwise false.
bool pn_shelf_cover_frame(const pn_shelf_covers_t *covers,size_t index,pn_frame_t *frame);

/// 已验证封面首次立即呈现，后续每秒合并刷新；不依赖整页提取完成。
/// Present the first verified cover immediately, then coalesce redraws once per second without waiting for the whole page.
bool pn_cover_refresh_due(bool dirty,uint64_t now,uint64_t last_shown);
