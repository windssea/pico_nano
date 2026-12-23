/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：EPUB事件到有界页节点，保留语义位置和图片引用。
 * English: EPUB events to bounded page nodes retaining semantic positions and image references.
 * 冻结：完整正文CRC后才valid；不呈现、不保存、不使用TXT偏移。
 * Frozen: valid only after complete body CRC; no presentation, persistence or TXT offsets.
 */
#pragma once
#include "pn_xhtml.h"
typedef struct {void *impl; ///< 私有候选分页状态 / Private candidate pagination state
} pn_epub_page_job_t;
#include "pn_layout.h"
#include "pn_resource.h"
#define PN_EPUB_PAGE_IMAGES_MAX 16
#define PN_EPUB_PAGE_LINKS_MAX 32
typedef struct {
    char path[PN_ZIP_PATH_MAX]; ///< 链接目标资源路径 / Target resource path
    char fragment[PN_RESOURCE_FRAGMENT_MAX]; ///< 目标锚点id（可空）/ Target anchor fragment ID (may be empty)
    uint16_t start_node; ///< 页内首节点下标 / First page node index
    uint16_t end_node; ///< 页内尾节点后下标（开区间）/ Exclusive end page node index
    bool is_note; ///< 是否具备明确脚注/上标语义 / Whether explicitly marked as a footnote/superscript
} pn_epub_page_link_t;
typedef struct {
    int32_t advance_64; ///< 26.6字形宽度 / Glyph width in 26.6 units
    int ascent,descent,line_height; ///< 垂直度量；line_height为0则使用配置 / Vertical metrics; zero line_height uses configuration
    int pixels; ///< 当前字形像素字号，绘制须复用 / Glyph pixel size to reuse for drawing
} pn_epub_metrics_t;
typedef struct {
    void *ctx; ///< 字体/图片适配owner / Font/image adapter owner
    pn_status_t (*glyph)(void *,uint32_t,const pn_xhtml_style_t *,pn_epub_metrics_t *); ///< 样式相关实际字体度量 / Actual style-dependent font metrics
    pn_status_t (*image)(void *,const char *,int,int,int *,int *); ///< 可选图片尺寸，输入可用宽高；无适配时图片明确UNSUPPORTED / Optional image sizing with viewport bounds; absent adapter returns UNSUPPORTED
    bool (*heading_match)(void *,const char *,const uint32_t *,size_t); ///< 可选：按已解析目录核对无标题标签段落是否为章节标题 / Optional: match a non-<h*> paragraph against parsed TOC headings
} pn_epub_measure_t;
typedef struct {
    char path[PN_ZIP_PATH_MAX],alt[PN_EPUB_META_MAX]; ///< 图片资源及替代文字 / Image resource and alternative text
    int width,height; ///< 实际页内尺寸 / Actual in-page size
} pn_epub_page_image_t;
typedef struct {
    uint64_t source_order; ///< 本次完整解析的临时事件顺序，不持久化 / Transient event order for this complete parse, never persisted
    pn_xhtml_position_t position; ///< 对应源语义位置 / Corresponding source semantic position
    pn_xhtml_style_t style; ///< 源基础样式 / Basic source style
    bool heading_start; ///< 独立标题元素的首节点 / First node of a distinct heading block
    bool wide_heading; ///< 长题名使用正文栏宽 / Long title uses the full column
    int16_t press_bottom; ///< 首节点保存的版框底部留白 / Bottom margin of the plate, stored on its first node
    uint16_t chapter_mark; ///< 保留源节点的章号标记 / Ordinal presentation on the original source node
    pn_epub_metrics_t metrics; ///< 用于本次排版的实际度量 / Actual metrics used for this layout
    int32_t x_64; ///< 页内26.6横坐标 / In-page x coordinate in 26.6 units
    int baseline; ///< 页内基线 / In-page baseline
    uint32_t codepoint; ///< 字形标量；图片为0 / Glyph scalar, zero for image nodes
    unsigned image_index; ///< 图片槽；字形为UINT_MAX / Image slot, UINT_MAX for glyphs
} pn_epub_page_node_t;
typedef struct {
    pn_epub_page_node_t *nodes; ///< 调用方缓冲，最多4096项 / Caller buffer, at most 4096 nodes
    size_t capacity,count; ///< 容量与已验证节点数 / Capacity and verified node count
    pn_epub_page_image_t *images; ///< 调用方可选图片缓冲 / Optional caller-owned image buffer
    size_t image_capacity,image_count; ///< 最多16槽 / At most 16 slots
    pn_epub_page_link_t *links; ///< 可选页内链接/脚注缓冲，按需池分配 / Optional in-page link/footnote buffer, allocated on demand
    size_t link_capacity,link_count; ///< 最多32槽 / At most 32 slots
    uint64_t chapter_events; ///< 本节完整语义事件总数 / Complete semantic event count in this spine item
    uint64_t begin_order,next_order; ///< 临时源顺序，用于有界上一页重建 / Transient source order for bounded previous-page reconstruction
    pn_xhtml_position_t begin,next; ///< 首节点及下一页位置，不是永久页号 / First node and next-page positions, not permanent page numbers
    bool valid,has_next; ///< 完整CRC成功及还有下一页 / Complete CRC success and another page exists
    size_t candidate_limit; ///< 暂存候选各缓冲含头总额，零为常规页 / Charged buffer cap for staged candidates, zero for ordinary pages
    pn_pool_t *owner; ///< 非NULL为可增长的池内缓冲，NULL为调用方固定缓冲 / Non-NULL pooled growable buffers, NULL fixed caller buffers
} pn_epub_page_t;
/// 创建/增长自有缓冲，保留已有节点，最多4096/16项；不接管固定调用方缓冲。/ Create/grow owned buffers preserving nodes, bounded to 4096/16; never adopt fixed caller buffers.
pn_status_t pn_epub_page_reserve(pn_epub_page_t *,pn_pool_t *,size_t,size_t);
/// 只释放自有缓冲，固定缓冲保持不变。/ Release only owned buffers, leaving fixed buffers untouched.
void pn_epub_page_release(pn_epub_page_t *);
/// 分步候选分页，借用page直到终态；未完整验证前valid保持false。/ Staged candidate pagination, borrowing page until terminal; valid stays false until fully verified.
pn_status_t pn_epub_page_job_begin(pn_epub_page_job_t *,pn_pool_t *,pn_epub_t *,const char *,const uint8_t[16],const pn_xhtml_position_t *,const pn_layout_t *,const pn_epub_measure_t *,pn_epub_page_t *);
/// 推进一步，BUSY待续；成功/失败自动释放job，页面仅成功时有效。/ Advance one step; BUSY continues, terminal states release the job and only success validates the page.
pn_status_t pn_epub_page_job_step(pn_epub_page_job_t *);
/// 整书编译专用，相同分页/校验与32事件预算；成功保留job，须continue或close，错误自动关闭。/ Compiler only, identical layout/validation and 32-event budget; success retains the job for continue or close, errors close automatically.
pn_status_t pn_epub_page_job_index_step(pn_epub_page_job_t *);
/// 消费有效页后接续下一页，复用有界缓冲和已验证模型；EMPTY时关闭并按原路径重建。/ After consuming a valid page continue with bounded buffers and the verified model; close and rebuild normally on EMPTY.
pn_status_t pn_epub_page_job_index_continue(pn_epub_page_job_t *);
/// 取消暂定页面，无源读取；调用者仍拥有页面缓冲。/ Cancel the provisional page without source reads; caller retains page buffers.
void pn_epub_page_job_close(pn_epub_page_job_t *);
/// 输入流分页，start NULL为资源首；精确TEXT匹配或ELEMENT事件开启，错误清valid/count。
/// Paginate input, NULL start means resource beginning; exact TEXT match or ELEMENT event activation; errors clear valid/count.
pn_status_t pn_epub_page_input(pn_pool_t *pool,const pn_xml_input_t *input,const char *base,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page);
/// 出版物章节同源分页；填满页后继续验证全资源，不提交显示或持久状态。
/// Shared publication chapter pagination; continue full-resource validation after filling the page, without display or persistent commits.
pn_status_t pn_epub_page_prepare(pn_pool_t *pool,pn_epub_t *epub,const char *path,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_layout_t *layout,const pn_epub_measure_t *measure,pn_epub_page_t *page);

/// 在stop语义位置前停止生成节点，仍验证完整资源；用于恢复/重排后的上一页，不数值排序locator。
/// Stop nodes before semantic stop while validating the whole resource; reconstruct previous pages after resume/reflow without numeric locator ordering.
pn_status_t pn_epub_page_prepare_until(pn_pool_t *,pn_epub_t *,const char *,const uint8_t salt[16],const pn_xhtml_position_t *start,const pn_xhtml_position_t *stop,const pn_layout_t *,const pn_epub_measure_t *,pn_epub_page_t *);
