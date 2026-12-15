/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：锁屏壁纸预处理、内部A/B缓存与锁屏绘制。
 * English: lock-screen wallpaper preprocessing, internal A/B cache and lock-screen drawing.
 * 冻结：原图只读；缓存记录同时携带模式与位图，提交即切换；任何失败都可回退系统默认锁屏。
 * Frozen: source images are read-only; cache records carry mode and bitmap together so committing switches atomically; every failure can fall back to the system default lock screen.
 */
#pragma once
#include "pn_font.h"
#include "pn_frame.h"
#include "pn_storage.h"
#include "pn_identity.h"
#define PN_WALLPAPER_WIDTH 684
#define PN_WALLPAPER_HEIGHT 1216
#define PN_WALLPAPER_BYTES (PN_WALLPAPER_WIDTH/2*PN_WALLPAPER_HEIGHT)
#define PN_WALLPAPER_PATH_MAX 1024
#define PN_WALLPAPER_SHIFT_MAX 4
#define PN_HOME_BANNER_LAND_WIDTH 1216
#define PN_HOME_BANNER_LAND_HEIGHT 72
#define PN_HOME_BANNER_WIDTH 684
#define PN_HOME_BANNER_HEIGHT 146
#define PN_HOME_BANNER_BYTES (PN_HOME_BANNER_WIDTH/2*PN_HOME_BANNER_HEIGHT)

/// 锁屏模式。/ Lock-screen mode.
typedef enum {
    PN_LOCK_DEFAULT=0, ///< 固件内置黑白锁屏 / Built-in black-and-white lock screen
    PN_LOCK_CUSTOM=1, ///< 用户图片预处理位图 / Preprocessed user image bitmap
    PN_LOCK_SIMPLE=2, ///< 白底产品名与静态提示 / White background with product name and static hint
    PN_LOCK_BOOK=3, ///< 旧版书封记录 / Legacy book-cover record
    PN_LOCK_MASK=4, ///< 阅读及锁屏透明PNG遮罩，源缺失回退 / Transparent PNG mask for reading and locking, falling back when absent
    PN_LOCK_BOOKMARK=5 ///< 本地阅读书签与月历 / Local reading bookmark and month calendar
} pn_lock_mode_t;
/// 适配方式。/ Fit mode.
typedef enum {
    PN_WALLPAPER_CONTAIN=0, ///< 完整显示，白色留边 / Show whole image with white margins
    PN_WALLPAPER_COVER=1 ///< 铺满裁切 / Fill the screen and crop
} pn_wallpaper_fit_t;
/// 预处理参数。/ Preprocessing parameters.
typedef struct {
    pn_wallpaper_fit_t fit; ///< 适配方式 / Fit mode
    uint8_t rotation; ///< 顺时针四分之一圈0–3 / Clockwise quarter turns 0–3
    int8_t shift; ///< 铺满时溢出方向裁切位置-4..4，0居中 / Cover crop position along the overflow axis, -4..4, 0 centered
} pn_wallpaper_transform_t;
/// 当前锁屏选择；与位图同记录提交。/ Current lock selection, committed in the same record as the bitmap.
typedef struct {
    pn_lock_mode_t mode; ///< 模式 / Mode
    pn_wallpaper_transform_t transform; ///< 自定义时的参数 / Parameters for custom mode
    bool hint; ///< 旧记录兼容字段，显示路径忽略 / Legacy record field, ignored by rendering
    uint64_t sequence; ///< 记录序号，零为未保存 / Record sequence, zero when never saved
    uint64_t source_size; ///< 原图大小，仅供编辑页提示 / Source size, for edit-page hints only
    int64_t source_mtime; ///< 原图mtime / Source mtime
    char source[PN_WALLPAPER_PATH_MAX]; ///< 原图路径，原图可已不存在 / Source path; the source may no longer exist
    bool cached_book; ///< BOOK记录已含有效书封位图 / BOOK record contains a validated cover bitmap
    pn_book_id_t book; ///< 已缓存书封的内容身份 / Content identity of the cached book cover
} pn_lock_selection_t;
/// 缓存文件A/B两槽，由可信owner给出不同路径。/ Two cache slot paths supplied by a trusted owner.
typedef struct {
    pn_media_t *media; ///< 内部壁纸分区介质 / Internal wallpaper-partition media
    char slots[2][PN_WALLPAPER_PATH_MAX]; ///< 两槽路径 / Slot paths
} pn_wallpaper_store_t;

/// 读取JPEG/PNG原图并生成684×1216的4bpp位图；budget限定全部临时分配。成功才写out，out须为绑定好的整屏帧。
/// Decode a JPEG/PNG source into a 684×1216 4bpp bitmap; budget caps all temporary allocations. out, a bound full-screen frame, is written only on success.
/// 超宽/超高图在铺满时缩放后单边超过4096返回LIMIT。/ Cover scaling past 4096 on one side returns LIMIT.
pn_status_t pn_wallpaper_prepare(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,
    pn_wallpaper_transform_t transform,size_t budget,pn_frame_t *out);
/// 按源文件和画布尺寸缓存横幅。/ Cache the banner by source file and canvas dimensions.
pn_status_t pn_wallpaper_banner_cached(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,pn_frame_t *out,pn_media_t *state,const char *dir);
/// 竖屏铺满，横屏仅按宽度缩小。/ Fill portrait or shrink to landscape width.
pn_status_t pn_wallpaper_prepare_banner(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,size_t budget,pn_frame_t *out);
/// 保留PNG灰度与透明度，错误不修改两个输出；不支持JPEG遮罩。
/// Preserve PNG gray and alpha, leaving both outputs unchanged on errors; JPEG masks are unsupported.
pn_status_t pn_wallpaper_mask_prepare(pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *lease,const char *path,
    pn_wallpaper_transform_t transform,size_t budget,pn_frame_t *gray,pn_frame_t *alpha);
/// 同步预览缓存：命中须完整源SHA及整缓存CRC通过；失败重走原解码，缓存写失败不影响结果，cache_dir由owner固定。/ Preview cache: require full source SHA and cache CRC; rebuild misses, ignore cache-write failures; the owner fixes cache_dir.
pn_status_t pn_wallpaper_prepare_cached(pn_pool_t *,pn_media_t *,const pn_media_lease_t *,const char *,pn_wallpaper_transform_t,size_t,pn_frame_t *,const char *cache_dir);
/// 完整源摘要绑定的原生预览；expected可空，成功才输出身份。/ Native preview bound to a full source digest; expected may be NULL, identity is output only on success.
pn_status_t pn_wallpaper_prepare_identified(pn_pool_t *,pn_media_t *,const pn_media_lease_t *,const char *,pn_wallpaper_transform_t,size_t,pn_frame_t *,const char *,const pn_book_id_t *expected,pn_book_id_t *identity);
/// 生成遮罩两平面并返回原图身份，供应用时验证。/ Prepare both mask planes and return the source identity for apply-time verification.
pn_status_t pn_wallpaper_mask_prepare_identified(pn_pool_t *,pn_media_t *,const pn_media_lease_t *,const char *,pn_wallpaper_transform_t,size_t,pn_frame_t *,pn_frame_t *,const char *,pn_book_id_t *);
/// 缓存完整原生灰度/透明平面，不降低遮罩画质。/ Cache native gray/alpha planes without reducing mask quality.
pn_status_t pn_wallpaper_mask_prepare_cached(pn_pool_t *,pn_media_t *,const pn_media_lease_t *,const char *,pn_wallpaper_transform_t,size_t,pn_frame_t *,pn_frame_t *,const char *cache_dir);
/// 144x256的16灰阶缩略缓存；路径/size/mtime/算法作变化探测，整CRC；不是源身份或应用校验。失败像素不可呈现。/ 144x256 16-gray thumbnail cache, keyed by path/size/mtime/algorithm with full CRC; never source identity/application validation. Do not present failed pixels.
pn_status_t pn_wallpaper_thumbnail_load(pn_media_t *,const pn_media_lease_t *,const char *cache_dir,const char *source,pn_frame_t *);
/// 仅完整解码通过的缩略图可保存，固定目录CACHE_WRITE与源READ共享，写失败可忽略。/ Save only fully decoded thumbnails; fixed-directory CACHE_WRITE shares source READ, and failures are optional.
pn_status_t pn_wallpaper_thumbnail_save(pn_media_t *,const char *cache_dir,const char *source,const pn_frame_t *);
/// 安装事务完成且TF归还后失效该源缩略图，避免同size/mtime替换显示旧图。/ Invalidate a source thumbnail after installation and TF handback to reject same-size/mtime replacement previews.
pn_status_t pn_wallpaper_thumbnail_invalidate(pn_media_t *,const char *cache_dir,const char *source);
/// 将已校验遮罩叠加到文字底图；只绘制，无文件或硬件操作。
/// Composite a validated mask over a text underlay; drawing only, without file or hardware operations.
pn_status_t pn_wallpaper_mask_render(const pn_frame_t *gray,const pn_frame_t *alpha,pn_frame_t *underlay);
/// 解码一次的遮罩与最后成功呈现的文字底图缓存。/ A once-decoded mask and the last successfully presented text underlay.
typedef struct {void *impl;} pn_wallpaper_mask_t; ///< 初始NULL，控制层拥有 / Initially NULL, owned by the controller
/// 取得READ租约预处理，完成即释放；失效图片不留下活动缓存。
/// Prepare under a READ lease, releasing it immediately; unusable images leave no live cache.
pn_status_t pn_wallpaper_mask_open(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection);
/// 同上，并在cache_dir读写可重建的灰度/透明平面缓存（路径/大小/mtime/变换为键，CRC校验）；写失败不影响结果。
/// As above, reading/writing a rebuildable gray/alpha plane cache in cache_dir (keyed by path/size/mtime/transform, CRC-checked); write failures do not affect the result.
pn_status_t pn_wallpaper_mask_open_cached(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,const char *cache_dir);
#define PN_WALLPAPER_MASK_CACHE "mask.pnm" ///< 缓存目录内唯一遮罩缓存文件名 / Sole mask-cache file name inside the cache directory
/// 同上，但缓存读写使用cache_media（如内部壁纸分区），原图仍只在media上读取；PackBits压缩并整文件CRC。
/// As above, but cache I/O uses cache_media (such as the internal wallpaper partition) while the source is read only from media; PackBits-compressed with a whole-file CRC.
pn_status_t pn_wallpaper_mask_open_stored(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,pn_media_t *cache_media,const char *cache_dir);
/// 锁屏已有正文副本，仅预留灰阶与透明度平面。/ Open only gray and alpha planes when the lock controller owns the body snapshot.
pn_status_t pn_wallpaper_mask_open_for_lock(pn_wallpaper_mask_t *mask,pn_pool_t *pool,pn_media_t *media,const pn_lock_selection_t *selection,pn_media_t *cache_media,const char *cache_dir);
/// 锁屏遮罩纯绘制回调，不解码或读取文件。/ Lock-mask drawing callback without decoding or reading files.
pn_status_t pn_wallpaper_mask_paint(void *mask,pn_frame_t *frame);
/// 正文推屏完成通知；失败保留上一次成功底图。/ Body presentation notification; failures retain the previous successful underlay.
void pn_wallpaper_mask_complete(void *mask,const pn_frame_t *frame,bool shown);
/// 拷贝最后成功的阅读画面供锁屏使用，不重复合成半透明像素。
/// Copy the last successful reading image for locking without compositing semitransparent pixels twice.
bool pn_wallpaper_mask_snapshot(const pn_wallpaper_mask_t *mask,pn_frame_t *frame);
/// 幂等释放遮罩与底图。/ Idempotently release the mask and underlay.
void pn_wallpaper_mask_close(pn_wallpaper_mask_t *mask);

/// 绑定两槽，路径必须不同。/ Bind two distinct slot paths.
pn_status_t pn_wallpaper_store_init(pn_wallpaper_store_t *store,pn_media_t *media,const char *a,const char *b);
/// 从壁纸存储目录派生独立的阅读遮罩 A/B 槽（mask.a/mask.b），使壁纸与遮罩互不覆盖。
/// Derive independent A/B reading-mask slots (mask.a/mask.b) in the same directory so lock wallpaper and reading mask never overwrite each other.
pn_status_t pn_wallpaper_mask_store_init(const pn_wallpaper_store_t *lock_store,pn_wallpaper_store_t *mask_store);
/// 横屏左右手共用一份记录。/ Both landscape handedness options use one record.
pn_status_t pn_wallpaper_mask_direction_store(const pn_wallpaper_store_t *,bool landscape,pn_wallpaper_store_t *);
/// 仅当本方向无记录时继承旧遮罩；显式关闭不继承。/ Inherit the legacy mask only when the direction has no record; explicit off wins.
pn_status_t pn_wallpaper_mask_load(const pn_wallpaper_store_t *,const pn_media_lease_t *,bool landscape,pn_lock_selection_t *);
/// 替换旧版壁纸槽之前保存其中的遮罩。/ Preserve a legacy mask before replacing the old wallpaper slots.
pn_status_t pn_wallpaper_preserve_legacy_mask(const pn_wallpaper_store_t *,const pn_media_lease_t *);
/// 更新引用旧路径的横竖遮罩，new_path 为 NULL 表示关闭。/ Update both masks referencing the old path; NULL new_path disables them.
pn_status_t pn_wallpaper_mask_relocate(const pn_wallpaper_store_t *,const pn_media_lease_t *,const char *old_path,const char *new_path);

enum {
    PN_WALLPAPER_ROTATE_WALL=1, ///< 锁屏壁纸随机轮播 / Random lock wallpaper rotation
    PN_WALLPAPER_ROTATE_MASK=2 ///< 阅读锁屏遮罩随机轮播 / Random reading lock mask rotation
};
typedef struct {
    uint8_t flags; ///< 轮播开关 / Shuffle flags
    uint8_t angles; ///< 从低到高每两位为竖壁纸、竖遮罩、横壁纸、横遮罩 / Two bits each for portrait wall/mask then landscape wall/mask
} pn_wallpaper_rotation_t;
/// 缺记录默认关闭，旧版角度为零。/ Default off when absent; legacy angles are zero.
pn_status_t pn_wallpaper_rotation_load(const pn_wallpaper_store_t *,const pn_media_lease_t *,pn_wallpaper_rotation_t *);
/// -1切换开关，0至3保存指定方向的绝对角度。/ Toggle with -1 or save an absolute quarter turn (0..3).
pn_status_t pn_wallpaper_rotation_change(const pn_wallpaper_store_t *,uint8_t flag,bool landscape,int angle,pn_wallpaper_rotation_t *);
/// 读取对应类别与方向相对原图的顺时针角度。/ Clockwise quarter turns from the source for a category and orientation.
uint8_t pn_wallpaper_rotation_angle(pn_wallpaper_rotation_t,bool landscape,bool mask);
/// 轮播预览与锁屏共用解码，失败时丢弃临时画布。/ Shared preview and lock decode; discard scratch output on failure.
pn_status_t pn_wallpaper_rotation_image(pn_pool_t *,pn_media_t *,const pn_media_lease_t *,const char *path,
    pn_wallpaper_rotation_t rotation,pn_frame_t *gray,pn_frame_t *alpha);
/// 随机准备锁屏图。underlay 非空时从 PNG 遮罩合成到正文副本；成功才更新 frame 和 chosen。/ Prepare a random lock image. With an underlay, composite a PNG mask over a copy of the reading frame. Update frame and chosen only on success.
pn_status_t pn_wallpaper_rotation_prepare(pn_pool_t *pool,pn_media_t *media,const char *dir,uint32_t seed,
    pn_wallpaper_rotation_t rotation,uint64_t previous,const uint8_t *underlay,pn_frame_t *frame,uint64_t *chosen);
/// 选最高有效序号；自定义/已缓存书封把位图读入frame（整屏、stride 342）。EMPTY无记录；CORRUPT两槽皆坏；错误时frame可能变化不可呈现，选择不变。
/// Pick the highest valid sequence; custom/cached-book modes read the bitmap into frame (full screen, stride 342). EMPTY without records; CORRUPT when both slots are bad; on error frame may change and must not be shown while selection stays unchanged.
pn_status_t pn_wallpaper_load(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_lock_selection_t *selection,pn_frame_t *frame);
/// 写入非活动槽、同步并读回CRC；sequence由现有最高有效代加一并回填selection。自定义/已缓存书封须给bitmap。
/// Write the inactive slot, sync and read back the CRC; the sequence is the highest valid one plus one and is written back into selection. Custom/cached-book modes require bitmap.
/// 失败可能已经提交，调用方应重新load确认。/ Failures may still have committed; callers should reload to confirm.
pn_status_t pn_wallpaper_save(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,pn_lock_selection_t *selection,const pn_frame_t *bitmap);

/// 将已预览的16灰阶/16级透明度平面写入内部缓存；调用方持源READ和缓存WRITE租约，源元数据须与预览一致。
/// Cache previewed sixteen-gray/sixteen-alpha planes internally; caller holds source READ and cache WRITE leases and verifies source metadata against the preview.
pn_status_t pn_wallpaper_mask_cache_save(const pn_wallpaper_store_t *store,const pn_media_lease_t *lease,const pn_lock_selection_t *selection,const pn_book_id_t *identity,const pn_frame_t *gray,const pn_frame_t *alpha);

/// 按选择绘制锁屏；custom/book时frame须已含位图，只叠加提示带。font为常驻UI字体，hint为一行提示文本。
/// book模式由调用方先把封面画入frame；取不到封面时调用方应改用默认选择，本函数不检查frame内容。
/// Draw the lock screen for a selection; in custom/book mode frame already holds the bitmap and only the hint band is overlaid. font is the resident UI font; hint is one line of text.
/// In book mode the caller first draws the cover into frame; when no cover is available the caller must switch to the default selection, as this function does not inspect frame contents.
pn_status_t pn_lock_render(const pn_lock_selection_t *selection,pn_font_t *font,const char *hint,pn_frame_t *frame);
