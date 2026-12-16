/**
 * VFT 字体加载器 - 用于 LVGL
 * 完整实现，支持加载和渲染 VFT 字体文件
 */

#include "lv_vft_font_loader.h"
#if LV_HC_USE_VFT

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if LV_HC_USE_ZLIB
#include <zlib.h>
#endif

// 声明 fallback 字体（由调用者定义，可以是真正的字体或 stub）
extern const lv_font_t lv_font_montserrat_30;
#define FALLBACK_FONT (&lv_font_montserrat_30)

// 字体缓存结构
typedef struct vft_font_cache_entry {
  unsigned int hash;                 // VFT 文件路径的 Hash 值（作为 key）
  lv_font_t *font;                   // 缓存的字体指针
  struct vft_font_cache_entry *next; // 链表指针
} vft_font_cache_entry_t;

// 全局字体缓存（使用链表实现）
static vft_font_cache_entry_t *g_font_cache = NULL;

// Timer operations interface (platform-specific)
static const vft_timer_ops_t *g_timer_ops = NULL;

// Auto-release configuration
static uint32_t g_auto_release_timeout_ms = 60000; // Default: 60 seconds
static uint32_t g_auto_release_miss_threshold =
    100; // Default: 100 consecutive misses
static uint32_t g_auto_release_check_period_ms = 5000; // Default: 5 seconds

static unsigned int BKDRHash(char *str, unsigned int hash) {
  unsigned int seed = 131; // 31 131 1313 13131 131313 etc..
  while (*str)
    hash = hash * seed + (*str++);
  return (hash & 0x7FFFFFFF);
}

// 在缓存中查找字体（使用 Hash 值）
static lv_font_t *find_cached_font(unsigned int hash) {
  vft_font_cache_entry_t *entry = g_font_cache;
  while (entry != NULL) {
    if (entry->hash == hash) {
      return entry->font;
    }
    entry = entry->next;
  }
  return NULL;
}

// 添加字体到缓存（使用 Hash 值）
static bool add_font_to_cache(unsigned int hash, lv_font_t *font) {
  if (!font) {
    return false;
  }

  // 检查是否已存在
  if (find_cached_font(hash) != NULL) {
    return true; // 已存在，不需要重复添加
  }

  // 创建新的缓存条目
  vft_font_cache_entry_t *entry =
      (vft_font_cache_entry_t *)malloc(sizeof(vft_font_cache_entry_t));
  if (!entry) {
    return false;
  }

  entry->hash = hash;
  entry->font = font;
  entry->next = g_font_cache;
  g_font_cache = entry;

  return true;
}

// VFT 格式常量
#define VFT_VERSION 4
#define VFT_FLAG_SUBSET_COMPRESSED 0x0001

#define VFT_PACKING_COMPACT 0
#define VFT_PACKING_ROW_ALIGNED 1

// 前向声明
static bool load_subset_on_demand(vft_font_ctx_t *ctx,
                                  vft_subset_ctx_t *subset);
static void update_access_stats(vft_font_ctx_t *ctx,
                                vft_subset_ctx_t *accessed_subset);
static void lv_vft_release_glyph_cb(const lv_font_t *font,
                                  lv_font_glyph_dsc_t *dsc);
static bool vft_pack_gid(uint16_t subset_index, int glyph_index,
                         uint32_t *gid_out);
static bool vft_unpack_gid(uint32_t gid, uint16_t *subset_index,
                           int *glyph_index);
static uint16_t vft_get_bitmap_stride_bytes(uint8_t width, uint8_t bpp,
                                            uint8_t packing);
static bool vft_expand_bitmap_to_a8(const uint8_t *in_data, uint8_t width,
                                    uint8_t height, uint8_t bpp,
                                    uint16_t stride_in,
                                    lv_draw_buf_t *draw_buf);

#define VFT_GID_INDEX_BITS 20U
#define VFT_GID_SUBSET_BITS (32U - VFT_GID_INDEX_BITS)
#define VFT_GID_INDEX_MASK ((1U << VFT_GID_INDEX_BITS) - 1U)
#define VFT_GID_SUBSET_MAX ((1U << VFT_GID_SUBSET_BITS) - 1U)

// 读取 little-endian 16位整数
static inline uint16_t read_le16(const uint8_t *data) {
  return data[0] | (data[1] << 8);
}

// 读取 little-endian 32位整数
static inline uint32_t read_le32(const uint8_t *data) {
  return data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24);
}

// 二分查找字符索引（不使用缓存，内部实现）
static int find_char_index_internal(const vft_subset_ctx_t *subset,
                                    uint32_t unicode) {
  int left = 0, right = (int)subset->header.char_count - 1;

  while (left <= right) {
    int mid = (left + right) / 2;
    if (subset->code_points[mid] == unicode) {
      return mid;
    } else if (subset->code_points[mid] < unicode) {
      left = mid + 1;
    } else {
      right = mid - 1;
    }
  }

  return -1; // 未找到
}

// 查找字符索引（带缓存优化）
// 由于 LVGL 会连续调用 get_glyph_dsc_cb 和 get_glyph_bitmap_cb 处理同一个字符
// 使用缓存可以避免重复的二分查找，提升性能
static int find_char_index(vft_font_ctx_t *ctx, const vft_subset_ctx_t *subset,
                           uint32_t unicode) {
  // 检查缓存是否有效
  if (ctx->cached_index >= 0 && ctx->cached_unicode == unicode) {
    // 缓存命中，直接返回缓存的索引（O(1)）
    return ctx->cached_index;
  }

  // 缓存未命中，执行二分查找（O(log n)）
  int index = find_char_index_internal(subset, unicode);

  // 更新缓存，供下一次查找使用
  ctx->cached_unicode = unicode;
  ctx->cached_index = index;

  return index;
}

// 查找子集索引（根据码点范围）
static int find_subset_index(vft_font_ctx_t *ctx, uint32_t unicode) {
  if (ctx->cached_subset_index >= 0 && ctx->cached_unicode == unicode) {
    return ctx->cached_subset_index;
  }

  for (uint16_t i = 0; i < ctx->subset_count; i++) {
    const vft_subset_ctx_t *subset = &ctx->subsets[i];
    if (unicode >= subset->codepoint_min && unicode <= subset->codepoint_max) {
      // Range matches, but must verify presence because ranges can overlap
      // e.g., Common might declare U+0020..U+9FFF but have gaps filled by Rare
      if (find_char_index_internal(subset, unicode) >= 0) {
        ctx->cached_subset_index = (int)i;
        return (int)i;
      }
    }
  }

  return -1;
}

// 获取字符数据偏移（直接使用预计算的偏移数组，避免重复计算）
static uint32_t get_glyph_data_offset(const vft_subset_ctx_t *subset,
                                      int index) {
  if (index < 0 || index >= (int)subset->header.char_count) {
    return 0;
  }

  // 直接使用在解析索引表时预计算的偏移数组
  // 这比循环累加要快得多（O(1) vs O(n)）
  return subset->header.data_offset + subset->data_offsets[index];
}

// 获取字符尺寸信息（仅用于 get_glyph_dsc_cb，避免获取不必要的位图数据）
static bool get_glyph_size(const vft_subset_ctx_t *subset, int index,
                           uint8_t *width, uint8_t *height) {
  if (index < 0 || index >= (int)subset->header.char_count) {
    return false;
  }

  // 计算数据偏移
  uint32_t offset = get_glyph_data_offset(subset, index);

  // 读取宽度和高度
  if (width)
    *width = subset->subset_base[offset];
  if (height)
    *height = subset->subset_base[offset + 1];

  return true;
}

// 获取字符的BBox坐标（根据LVGL官方格式）
// BBox的(x, y)定义bottom left corner相对于原点(baseline, left)的坐标
// 根据LVGL font_spec.md: "Glyph BBox's (x, y) defines bottom left corner"
static bool get_glyph_bbox(const vft_subset_ctx_t *subset, int index,
                           int8_t *bbox_x, int8_t *bbox_y) {
  if (index < 0 || index >= (int)subset->header.char_count) {
    return false;
  }

  // 计算数据偏移
  uint32_t offset = get_glyph_data_offset(subset, index);

  // 数据格式：width(1) + height(1) + bbox_x(1) + bbox_y(1) + adv_w(2) +
  // bitmap_data bbox_x 和 bbox_y 是 signed bytes（-128 到 127） bbox_x: left
  // edge relative to origin (baseline, left) - usually 0 or small positive
  // bbox_y: bottom edge relative to baseline (according to LVGL spec)
  // LVGL渲染公式: bitmap_top_y = baseline_y - box_h - ofs_y
  // 所以: ofs_y = baseline_y - box_h - bitmap_top_y = -(bitmap_top_y -
  // baseline_y) - box_h 如果 bbox_y 是 bottom edge, 那么: top_edge = bbox_y +
  // height (relative to baseline) 所以: ofs_y = -(top_edge) - box_h =
  // -(bbox_y + height) - height = -bbox_y - 2*height
  // 但实际上，LVGL官方工具直接使用 bbox.y 作为 ofs_y，说明 ofs_y 应该是
  // bottom edge 让我重新检查 LVGL 渲染公式...
  if (bbox_x)
    *bbox_x = (int8_t)subset->subset_base[offset + 2];
  if (bbox_y)
    *bbox_y = (int8_t)subset->subset_base[offset + 3];

  return true;
}

// 获取字符的advance width（根据LVGL官方格式）
// adv_w以1/16像素为单位存储（LVGL格式）
static bool get_glyph_adv_w(const vft_subset_ctx_t *subset, int index,
                            uint16_t *adv_w) {
  if (index < 0 || index >= (int)subset->header.char_count) {
    return false;
  }

  // 计算数据偏移
  uint32_t offset = get_glyph_data_offset(subset, index);

  // 数据格式：width(1) + height(1) + bbox_x(1) + bbox_y(1) + adv_w(2) +
  // bitmap_data adv_w以UINT16格式存储（little-endian），单位是1/16像素
  if (adv_w) {
    uint16_t adv_w_low = subset->subset_base[offset + 4];
    uint16_t adv_w_high = subset->subset_base[offset + 5];
    *adv_w = adv_w_low | (adv_w_high << 8);
  }

  return true;
}

// 获取字符的位图数据（用于 get_glyph_bitmap_cb）
static const uint8_t *get_glyph_bitmap(const vft_subset_ctx_t *subset,
                                       int index, uint8_t *width,
                                       uint8_t *height, uint16_t *bitmap_size) {
  if (index < 0 || index >= (int)subset->header.char_count) {
    return NULL;
  }

  // 计算数据偏移（复用计算函数）
  uint32_t offset = get_glyph_data_offset(subset, index);

  // 读取宽度和高度
  // 数据格式：width(1) + height(1) + bbox_x(1) + bbox_y(1) + adv_w(2) +
  // bitmap_data
  if (width)
    *width = subset->subset_base[offset];
  if (height)
    *height = subset->subset_base[offset + 1];

  // 计算位图数据大小（总大小 - width - height - bbox_x - bbox_y - adv_w）
  // 总大小包括：width(1) + height(1) + bbox_x(1) + bbox_y(1) + adv_w(2) +
  // bitmap_data
  uint16_t total_size = subset->data_sizes[index];
  if (bitmap_size)
    *bitmap_size =
        total_size -
        6; // 减去 width(1) + height(1) + bbox_x(1) + bbox_y(1) + adv_w(2)

  // 返回位图数据指针（跳过 width, height, bbox_x, bbox_y, adv_w）
  return &subset->subset_base[offset + 6];
}

// LVGL 字体获取字符描述信息回调
// 注意：ctx 需要是非 const 的，因为 find_char_index 会更新缓存
bool lv_vft_get_glyph_dsc_cb(const lv_font_t *font, lv_font_glyph_dsc_t *dsc,
                             uint32_t unicode, uint32_t unicode_next) {
  (void)unicode_next;
  vft_font_ctx_t *ctx = (vft_font_ctx_t *)font->dsc; // 需要非 const 以更新缓存

  // 增加总访问计数
  ctx->access_count++;

  // 查找子集
  int subset_index = find_subset_index(ctx, unicode);
  if (subset_index < 0) {
    dsc->box_w = 0;
    dsc->box_h = 0;
    dsc->ofs_x = 0;
    dsc->ofs_y = 0;
    dsc->adv_w = 0;
    dsc->gid.index = 0;
    dsc->stride = 0;
#if LVGL_VERSION_MAJOR < 9
    dsc->bpp = 0;
#endif
    dsc->is_placeholder = true;
    return false;
  }
  vft_subset_ctx_t *subset = &ctx->subsets[subset_index];

  // 先用 code_points 精确查找（code_points 在首次加载时就有）
  // find_char_index 内部使用二分查找 code_points
  int index = find_char_index(ctx, subset, unicode);
  if (index < 0) {
    // 字符未找到
    dsc->box_w = 0;
    dsc->box_h = 0;
    dsc->ofs_x = 0;
    dsc->ofs_y = 0;
    dsc->adv_w = 0;
    dsc->gid.index = 0;
    dsc->stride = 0;
#if LVGL_VERSION_MAJOR < 9
    dsc->bpp = 0;
#endif
    dsc->is_placeholder = true;
    return false;
  }

  // 检查子集是否需要按需加载
  if (subset->load_state == VFT_SUBSET_NOT_LOADED) {
    if (!load_subset_on_demand(ctx, subset)) {
      // 加载失败
      dsc->box_w = 0;
      dsc->box_h = 0;
      dsc->ofs_x = 0;
      dsc->ofs_y = 0;
      dsc->adv_w = 0;
      dsc->gid.index = 0;
      dsc->stride = 0;
#if LVGL_VERSION_MAJOR < 9
      dsc->bpp = 0;
#endif
      dsc->is_placeholder = true;
      return false;
    }
    // 加载成功后需要重新查找索引（因为 code_points 可能被重新分配）
    index = find_char_index(ctx, subset, unicode);
    if (index < 0) {
      dsc->box_w = 0;
      dsc->box_h = 0;
      dsc->ofs_x = 0;
      dsc->ofs_y = 0;
      dsc->adv_w = 0;
      dsc->gid.index = 0;
      dsc->stride = 0;
#if LVGL_VERSION_MAJOR < 9
      dsc->bpp = 0;
#endif
      dsc->is_placeholder = true;
      return false;
    }
  }

  // 更新访问统计
  update_access_stats(ctx, subset);

  // 只获取字符尺寸信息和BBox坐标，不需要位图数据（优化：避免重复查找和计算）
  // LVGL 会先调用 get_glyph_dsc_cb，然后紧接着调用 get_glyph_bitmap_cb
  // 所以在 get_glyph_dsc_cb 中不需要获取位图数据，避免重复计算偏移
  uint8_t width, height;
  int8_t bbox_x, bbox_y;
  // 读取字符描述信息
  uint16_t adv_w;
  if (!get_glyph_size(subset, index, &width, &height) ||
      !get_glyph_bbox(subset, index, &bbox_x, &bbox_y) ||
      !get_glyph_adv_w(subset, index, &adv_w)) {
    dsc->box_w = 0;
    dsc->box_h = 0;
    dsc->ofs_x = 0;
    dsc->ofs_y = 0;
    dsc->adv_w = 0;
    dsc->gid.index = 0;
    dsc->stride = 0;
#if LVGL_VERSION_MAJOR < 9
    dsc->bpp = 0;
#endif
    dsc->is_placeholder = true;
    return false;
  }

  // 设置字符描述信息
  dsc->box_w = width;
  dsc->box_h = height;

  // 根据LVGL官方格式：BBox的(x, y)定义bottom left corner相对于原点(baseline,
  // left)的坐标 参考：lv_font_conv/doc/font_spec.md: "Glyph BBox's (x, y)
  // defines bottom left corner" ofs_x = bbox_x (left edge relative to origin,
  // usually 0 or small positive)
  // ofs_x = bbox_x (left edge relative to origin)
  dsc->ofs_x = bbox_x;

  // 直接使用 bbox_y，不再使用 baseline_delta
  // 按照正确版本的行为，基准线偏移应该在生成时已经处理好
  dsc->ofs_y = bbox_y;

  // adv_w在VFT文件中以1/16像素为单位存储（与LVGL官方格式一致）
  // 需要转换为像素值，与lv_font_get_glyph_dsc_fmt_txt的处理方式一致
  // 转换公式：(adv_w + 8) >> 4 （四舍五入除以16）
  // 这确保了与LVGL内置字体格式的一致性
  uint32_t adv_w_px = (adv_w + (1U << 3)) >> 4;
  dsc->adv_w = (uint16_t)adv_w_px;
#if LVGL_VERSION_MAJOR >= 9
  if (subset->header.bit_depth == 1) {
    dsc->format = LV_FONT_GLYPH_FORMAT_A1;
  } else if (subset->header.bit_depth == 2) {
    dsc->format = LV_FONT_GLYPH_FORMAT_A2;
  } else if (subset->header.bit_depth == 4) {
    dsc->format = LV_FONT_GLYPH_FORMAT_A4;
  } else if (subset->header.bit_depth == 8) {
    dsc->format = LV_FONT_GLYPH_FORMAT_A8;
  } else {
    dsc->format = LV_FONT_GLYPH_FORMAT_NONE;
  }
#else
  dsc->bpp = subset->header.bit_depth; // LVGL bpp 是位深度（bits per pixel）
#endif
  dsc->stride = (subset->header.compression_mode != 0)
                    ? 0
                    : vft_get_bitmap_stride_bytes(
                          width, subset->header.bit_depth, subset->header.packing);
  if (!vft_pack_gid((uint16_t)subset_index, index, &dsc->gid.index)) {
    dsc->box_w = 0;
    dsc->box_h = 0;
    dsc->ofs_x = 0;
    dsc->ofs_y = 0;
    dsc->adv_w = 0;
    dsc->gid.index = 0;
    dsc->stride = 0;
    dsc->is_placeholder = true;
    return false;
  }
  dsc->is_placeholder = false;

  return true;
}

// LVGL 字体获取位图数据回调
// 注意：ctx 需要是非 const 的，因为 find_char_index 会更新缓存
// --- RLE Decompression Helpers (Ported from lv_font_fmt_txt.c) ---

typedef enum {
  RLE_STATE_SINGLE = 0,
  RLE_STATE_REPEATE,
  RLE_STATE_COUNTER,
} rle_state_t;

typedef struct {
  const uint8_t *in;
  uint32_t rdp; // Read pointer (bits)
  uint8_t bpp;
  uint8_t prev_v;
  uint8_t cnt;
  rle_state_t state;
} rle_ctx_t;

static inline uint8_t get_bits(const uint8_t *in, uint32_t bit_pos,
                               uint8_t len) {
  uint8_t bit_mask;
  switch (len) {
  case 1:
    bit_mask = 0x1;
    break;
  case 2:
    bit_mask = 0x3;
    break;
  case 3:
    bit_mask = 0x7;
    break;
  case 4:
    bit_mask = 0xF;
    break;
  case 8:
    bit_mask = 0xFF;
    break;
  default:
    bit_mask = (uint16_t)((uint16_t)1 << len) - 1;
  }

  uint32_t byte_pos = bit_pos >> 3;
  bit_pos = bit_pos & 0x7;

  if (bit_pos + len >= 8) {
    uint16_t in16 = (in[byte_pos] << 8) + in[byte_pos + 1];
    return (in16 >> (16 - bit_pos - len)) & bit_mask;
  } else {
    return (in[byte_pos] >> (8 - bit_pos - len)) & bit_mask;
  }
}

static bool vft_pack_gid(uint16_t subset_index, int glyph_index,
                         uint32_t *gid_out) {
  if (!gid_out || glyph_index < 0) {
    return false;
  }

  if ((uint32_t)subset_index > VFT_GID_SUBSET_MAX ||
      (uint32_t)glyph_index > VFT_GID_INDEX_MASK) {
    return false;
  }

  *gid_out =
      ((uint32_t)subset_index << VFT_GID_INDEX_BITS) | (uint32_t)glyph_index;
  return true;
}

static bool vft_unpack_gid(uint32_t gid, uint16_t *subset_index,
                           int *glyph_index) {
  if (!subset_index || !glyph_index) {
    return false;
  }

  *subset_index = (uint16_t)(gid >> VFT_GID_INDEX_BITS);
  *glyph_index = (int)(gid & VFT_GID_INDEX_MASK);
  return true;
}

static uint16_t vft_get_bitmap_stride_bytes(uint8_t width, uint8_t bpp,
                                            uint8_t packing) {
  if (packing == VFT_PACKING_ROW_ALIGNED) {
    return (uint16_t)((((uint32_t)width * (uint32_t)bpp) + 7U) >> 3);
  }

  return 0;
}

static uint8_t vft_opacity_from_bpp(uint8_t px, uint8_t bpp) {
  if (bpp == 1)
    return px ? 255 : 0;
  if (bpp == 2)
    return (uint8_t)(px * 85U);
  if (bpp == 4)
    return (uint8_t)(px * 17U);
  if (bpp == 8)
    return px;

  uint32_t maxv = (1U << bpp) - 1U;
  return (uint8_t)((px * 255U) / maxv);
}

static bool vft_expand_bitmap_to_a8(const uint8_t *in_data, uint8_t width,
                                    uint8_t height, uint8_t bpp,
                                    uint16_t stride_in,
                                    lv_draw_buf_t *draw_buf) {
  if (!in_data || !draw_buf || !draw_buf->data) {
    return false;
  }

  if (bpp != 1 && bpp != 2 && bpp != 4 && bpp != 8) {
    return false;
  }

  uint32_t stride_out = draw_buf->header.stride;
  uint8_t *out = (uint8_t *)draw_buf->data;

  if (stride_in == 0) {
    uint32_t base_bit = 0;
    for (uint32_t y = 0; y < height; y++) {
      uint8_t *row = out + y * stride_out;
      for (uint32_t x = 0; x < width; x++) {
        uint8_t px = get_bits(in_data, base_bit + x * bpp, bpp);
        row[x] = vft_opacity_from_bpp(px, bpp);
      }
      base_bit += (uint32_t)width * bpp;
    }
  } else {
    uint32_t line_bits = (uint32_t)stride_in * 8U;
    for (uint32_t y = 0; y < height; y++) {
      uint8_t *row = out + y * stride_out;
      uint32_t row_bit_base = y * line_bits;
      for (uint32_t x = 0; x < width; x++) {
        uint8_t px = get_bits(in_data, row_bit_base + x * bpp, bpp);
        row[x] = vft_opacity_from_bpp(px, bpp);
      }
    }
  }

  lv_draw_buf_flush_cache(draw_buf, NULL);
  return true;
}

static inline uint8_t rle_next(rle_ctx_t *ctx) {
  uint8_t v = 0;
  uint8_t ret = 0;

  if (ctx->state == RLE_STATE_SINGLE) {
    ret = get_bits(ctx->in, ctx->rdp, ctx->bpp);
    if (ctx->rdp != 0 && ctx->prev_v == ret) {
      ctx->cnt = 0;
      ctx->state = RLE_STATE_REPEATE;
    }

    ctx->prev_v = ret;
    ctx->rdp += ctx->bpp;
  } else if (ctx->state == RLE_STATE_REPEATE) {
    v = get_bits(ctx->in, ctx->rdp, 1);
    ctx->cnt++;
    ctx->rdp += 1;
    if (v == 1) {
      ret = ctx->prev_v;
      if (ctx->cnt == 11) {
        ctx->cnt = get_bits(ctx->in, ctx->rdp, 6);
        ctx->rdp += 6;
        if (ctx->cnt != 0) {
          ctx->state = RLE_STATE_COUNTER;
        } else {
          ret = get_bits(ctx->in, ctx->rdp, ctx->bpp);
          ctx->prev_v = ret;
          ctx->rdp += ctx->bpp;
          ctx->state = RLE_STATE_SINGLE;
        }
      }
    } else {
      ret = get_bits(ctx->in, ctx->rdp, ctx->bpp);
      ctx->prev_v = ret;
      ctx->rdp += ctx->bpp;
      ctx->state = RLE_STATE_SINGLE;
    }

  } else if (ctx->state == RLE_STATE_COUNTER) {
    ret = ctx->prev_v;
    ctx->cnt--;
    if (ctx->cnt == 0) {
      ret = get_bits(ctx->in, ctx->rdp, ctx->bpp);
      ctx->prev_v = ret;
      ctx->rdp += ctx->bpp;
      ctx->state = RLE_STATE_SINGLE;
    }
  }

  return ret;
}

// Write val (len bits) to out buffer at bit_pos
// NOTE: VFT/LVGL packing seems to be:
// 1bpp: MSB first (bit 7, 6, 5...)
// 2bpp: MSB first (bit 7-6, 5-4...)
// We need to match what ConvertBitmapDepth produced in "Standard Packing" mode.
// convert_compact_to_row_aligned reads:
//  1bpp: bit_pos = 7 - compact_bit_idx
//  2bpp: MSB first (mask 0xC0 for idx 0)
// This implies simple MSB-first packing stream.
static void write_bits_compact(uint8_t *out, uint32_t bit_pos, uint8_t val,
                               uint8_t len) {
  // Implementation matching convert_compact_to_row_aligned reading logic
  uint32_t byte_pos = bit_pos >> 3;
  uint32_t bit_idx = bit_pos & 0x7;

  // We want to write 'len' bits starting at 'bit_idx' from MSB
  // e.g. bit_idx=0, len=4 -> bits 7-4
  // shift = 8 - bit_idx - len
  int shift = 8 - bit_idx - len;

  // Mask to clear target bits
  uint8_t mask = ((1 << len) - 1) << shift;

  out[byte_pos] &= ~mask;
  out[byte_pos] |= (val << shift);
}

// Decompress RLE data to a provided Compact Bitmap buffer
static bool vft_rle_decompress_to_buf(const uint8_t *in_data, uint32_t width,
                                      uint32_t height, uint8_t bpp,
                                      uint8_t *out_data, uint32_t out_size) {
  uint32_t total_pixels = width * height;
  if (total_pixels == 0 || !out_data)
    return false;

  memset(out_data, 0, out_size);

  rle_ctx_t ctx;
  ctx.in = in_data;
  ctx.rdp = 0;
  ctx.bpp = bpp;
  ctx.prev_v = 0;
  ctx.cnt = 0;
  ctx.state = RLE_STATE_SINGLE;

  uint32_t write_bit_pos = 0;

  for (uint32_t i = 0; i < total_pixels; i++) {
    uint8_t pixel = rle_next(&ctx);
    // Write pixel to compact buffer
    write_bits_compact(out_data, write_bit_pos, pixel, bpp);
    write_bit_pos += bpp;
  }

  return true;
}

// ---------------------------------------------------------

// LVGL 字体获取位图数据回调
// 注意：ctx 需要是非 const 的，因为 find_char_index 会更新缓存
const void *lv_vft_get_glyph_bitmap_cb(lv_font_glyph_dsc_t *dsc,
                                       lv_draw_buf_t *draw_buf) {
  if (!dsc || !dsc->resolved_font || !dsc->resolved_font->dsc) {
    return NULL;
  }

  const lv_font_t *font = dsc->resolved_font;
  vft_font_ctx_t *ctx = (vft_font_ctx_t *)font->dsc;
  uint16_t subset_index;
  int index;

  if (!vft_unpack_gid(dsc->gid.index, &subset_index, &index)) {
    return NULL;
  }

  if (subset_index >= ctx->subset_count || index < 0) {
    return NULL;
  }

  vft_subset_ctx_t *subset = &ctx->subsets[subset_index];

  // 检查子集是否已加载（正常情况下 get_glyph_dsc_cb 已经加载了）
  if (subset->load_state == VFT_SUBSET_NOT_LOADED) {
    if (!load_subset_on_demand(ctx, subset)) {
      return NULL;
    }
  }

  // 1. 获取原始位图数据指针（VFT 原始格式）
  uint8_t width, height;
  uint16_t bitmap_size;
  const uint8_t *raw_bitmap_ptr =
      get_glyph_bitmap(subset, index, &width, &height, &bitmap_size);
  (void)bitmap_size;
  if (!raw_bitmap_ptr) {
    return NULL;
  }

  const uint8_t *bitmap_ptr = raw_bitmap_ptr;

  // 2. RLE 压缩模式先解压到紧凑位图缓存
  if (subset->header.compression_mode != 0) {
    // 检查缓存是否有效
    if (ctx->cached_bitmap_index == index &&
        ctx->cached_bitmap_subset == (int)subset_index &&
        ctx->cached_bitmap_data == ctx->decomp_buf) {
      bitmap_ptr = ctx->decomp_buf;
    } else {
      uint32_t total_pixels = width * height;
      uint32_t pixels_per_byte = 8 / subset->header.bit_depth;
      uint32_t compact_size =
          (total_pixels + pixels_per_byte - 1) / pixels_per_byte;

      // 调整持久缓冲区大小
      if (ctx->decomp_buf_size < compact_size) {
        uint8_t *tmp = (uint8_t *)realloc(ctx->decomp_buf, compact_size);
        if (!tmp)
          return NULL;
        ctx->decomp_buf = tmp;
        ctx->decomp_buf_size = compact_size;
      }

      // 直接解压到持久缓冲区
      if (!vft_rle_decompress_to_buf(raw_bitmap_ptr, width, height,
                                     subset->header.bit_depth, ctx->decomp_buf,
                                     compact_size)) {
        return NULL;
      }

      // 更新缓存标记
      ctx->cached_bitmap_data = ctx->decomp_buf;
      ctx->cached_bitmap_index = index;
      ctx->cached_bitmap_subset = subset_index;
      ctx->cached_bitmap_size = compact_size;
      bitmap_ptr = ctx->decomp_buf;
    }
  }

  // 3. raw 请求：直接返回紧凑位图
  if (dsc->req_raw_bitmap) {
    return bitmap_ptr;
  }

  // 4. 默认路径：转换为 A8 填充 draw_buf，返回 draw_buf 指针（LVGL v9 约定）
  if (!draw_buf) {
    return NULL;
  }

  if (!vft_expand_bitmap_to_a8(bitmap_ptr, width, height, subset->header.bit_depth,
                               dsc->stride, draw_buf)) {
    return NULL;
  }

  return draw_buf;
}

static void lv_vft_release_glyph_cb(const lv_font_t *font,
                                    lv_font_glyph_dsc_t *dsc) {
  (void)font;
  (void)dsc;
}

// 解析文件头（版本3+）
static bool parse_file_header(const uint8_t *data, vft_file_header_t *header) {
  if (memcmp(data, "VFT ", 4) != 0) {
    return false;
  }

  memcpy(header->magic, data, 4);
  header->version = read_le16(data + 4);
  header->header_size = read_le16(data + 6);
  header->subset_count = read_le16(data + 8);
  header->flags = read_le16(data + 10);
  header->payload_size = read_le32(data + 12);
  header->subset_dir_offset = read_le32(data + 16);
  header->reserved0 = read_le32(data + 20);
  header->reserved1 = read_le32(data + 24);

  return true;
}

// 解压数据
static bool decompress_data(const uint8_t *compressed_data,
                            uint32_t compressed_size,
                            uint32_t uncompressed_size,
                            uint8_t **decompressed_data,
                            uint32_t *decompressed_size) {
#if LV_HC_USE_ZLIB
  // 使用文件头中的准确大小，无需估算
  uLong dest_len = uncompressed_size;
  uint8_t *dest = (uint8_t *)malloc(dest_len);
  if (!dest)
    return false;

  int ret = uncompress(dest, &dest_len, (const Bytef *)compressed_data,
                       compressed_size);

  if (ret != Z_OK) {
    free(dest);
    return false;
  }

  // 验证解压后大小是否匹配
  if (dest_len != uncompressed_size) {
    free(dest);
    return false;
  }

  *decompressed_data = dest;
  *decompressed_size = dest_len;
  return true;
#else
  // 需要解压但未启用 zlib，直接报错
  (void)compressed_data;
  (void)compressed_size;
  (void)uncompressed_size;
  (void)decompressed_data;
  (void)decompressed_size;
  assert(!"LV_HC_USE_ZLIB is required for compressed VFT subsets");
  return false;
#endif
}

// 解析索引表
static uint32_t parse_index_table(const uint8_t *data, uint32_t char_count,
                                  bool use_1byte_delta, bool use_1byte_size,
                                  uint32_t **code_points,
                                  uint32_t **data_offsets,
                                  uint16_t **data_sizes) {

  // 计算索引项大小
  uint8_t index_entry_size;
  if (use_1byte_delta && use_1byte_size) {
    index_entry_size = 3; // delta(1) + size(1) + reserved(1)
  } else if (use_1byte_delta && !use_1byte_size) {
    index_entry_size = 3; // delta(1) + size(2)
  } else if (!use_1byte_delta && use_1byte_size) {
    index_entry_size = 3; // delta(2) + size(1)
  } else {
    index_entry_size = 4; // delta(2) + size(2)
  }

  uint32_t index_size = char_count * index_entry_size;

  // 分配数组
  *code_points = (uint32_t *)malloc(sizeof(uint32_t) * char_count);
  *data_offsets = (uint32_t *)malloc(sizeof(uint32_t) * char_count);
  *data_sizes = (uint16_t *)malloc(sizeof(uint16_t) * char_count);

  if (!*code_points || !*data_offsets || !*data_sizes) {
    if (*code_points)
      free(*code_points);
    if (*data_offsets)
      free(*data_offsets);
    if (*data_sizes)
      free(*data_sizes);
    return 0;
  }

  // 解析索引表
  uint32_t current_code_point = 0;
  uint32_t current_data_offset = 0;
  const uint8_t *index_ptr = data;

  for (uint32_t i = 0; i < char_count; i++) {
    // 读取码点增量
    uint32_t delta;
    if (use_1byte_delta) {
      delta = index_ptr[0];
      index_ptr += 1;
    } else {
      delta = read_le16(index_ptr);
      index_ptr += 2;
    }

    current_code_point += delta;
    (*code_points)[i] = current_code_point;

    // 读取数据大小
    uint32_t size;
    if (use_1byte_size) {
      size = index_ptr[0];
      index_ptr += 1;
    } else {
      size = read_le16(index_ptr);
      index_ptr += 2;
    }

    (*data_sizes)[i] = (uint16_t)size;
    (*data_offsets)[i] = current_data_offset;

    // 跳过保留字节（紧凑格式：delta1 + size1 + reserved1）
    if (use_1byte_delta && use_1byte_size) {
      index_ptr += 1; // reserved byte
    }

    // 数据区格式：width(1) + height(1) + bbox_x(1) + bbox_y(1) + adv_w(2)
    // + bitmap_data
    // 所以实际偏移需要加上前一个字符的数据大小
    current_data_offset += size;
  }

  return index_size;
}

// 只解析 code_points（用于延迟加载的子集）
static uint32_t parse_index_table_codepoints_only(const uint8_t *data,
                                                  uint32_t char_count,
                                                  bool use_1byte_delta,
                                                  bool use_1byte_size,
                                                  uint32_t **code_points) {
  // 计算索引项大小
  uint8_t index_entry_size;
  if (use_1byte_delta && use_1byte_size) {
    index_entry_size = 3; // delta(1) + size(1) + reserved(1)
  } else if (use_1byte_delta && !use_1byte_size) {
    index_entry_size = 3; // delta(1) + size(2)
  } else if (!use_1byte_delta && use_1byte_size) {
    index_entry_size = 3; // delta(2) + size(1)
  } else {
    index_entry_size = 4; // delta(2) + size(2)
  }

  uint32_t index_size = char_count * index_entry_size;

  // 只分配 code_points 数组
  *code_points = (uint32_t *)malloc(sizeof(uint32_t) * char_count);
  if (!*code_points) {
    return 0;
  }

  // 解析索引表，只提取 code_points
  uint32_t current_code_point = 0;
  const uint8_t *index_ptr = data;

  for (uint32_t i = 0; i < char_count; i++) {
    // 读取码点增量
    uint32_t delta;
    if (use_1byte_delta) {
      delta = index_ptr[0];
      index_ptr += 1;
    } else {
      delta = read_le16(index_ptr);
      index_ptr += 2;
    }

    current_code_point += delta;
    (*code_points)[i] = current_code_point;

    // 跳过 size 字段
    if (use_1byte_size) {
      index_ptr += 1;
    } else {
      index_ptr += 2;
    }

    // 跳过保留字节（紧凑格式：delta1 + size1 + reserved1）
    if (use_1byte_delta && use_1byte_size) {
      index_ptr += 1; // reserved byte
    }
  }

  return index_size;
}

// 获取当前 tick（如果定时器接口可用）
static uint32_t get_current_tick(void) {
  if (g_timer_ops && g_timer_ops->get_tick) {
    return g_timer_ops->get_tick();
  }
  return 0;
}

// 释放子集数据（保留 code_points）
static void release_subset_data(vft_subset_ctx_t *subset) {
  if (subset->subset_base) {
    free((void *)subset->subset_base);
    subset->subset_base = NULL;
  }
  if (subset->data_offsets) {
    free(subset->data_offsets);
    subset->data_offsets = NULL;
  }
  if (subset->data_sizes) {
    free(subset->data_sizes);
    subset->data_sizes = NULL;
  }

  subset->load_state = VFT_SUBSET_NOT_LOADED;
  printf("[VFT] Released subset %u data (code_points retained)\n",
         (unsigned)subset->header.subset_id);
}

// 按需加载子集数据
static bool load_subset_on_demand(vft_font_ctx_t *ctx,
                                  vft_subset_ctx_t *subset) {
  if (subset->load_state == VFT_SUBSET_LOADED) {
    return true; // 已加载
  }

  if (!ctx->vft_file_path) {
    printf("[VFT] Error: No file path for on-demand loading\n");
    return false;
  }

  printf("[VFT] On-demand loading subset %u from file...\n",
         (unsigned)subset->header.subset_id);

  // 从文件重新读取子集数据
  FILE *f = fopen(ctx->vft_file_path, "rb");
  if (!f) {
    printf("[VFT] Error: Failed to open file for on-demand loading\n");
    return false;
  }

  // 计算子集在文件中的绝对位置
  uint32_t abs_offset = ctx->header.header_size + subset->file_offset;

  // 读取子集块
  fseek(f, abs_offset, SEEK_SET);

  // 读取子集头
  vft_subset_header_t subset_header;
  if (fread(&subset_header, 1, sizeof(vft_subset_header_t), f) !=
      sizeof(vft_subset_header_t)) {
    fclose(f);
    printf("[VFT] Error: Failed to read subset header\n");
    return false;
  }

  if (subset_header.header_size < sizeof(vft_subset_header_t)) {
    subset_header.header_size = sizeof(vft_subset_header_t);
  }

  // 定位到子集数据开始位置
  fseek(f, abs_offset + subset_header.header_size, SEEK_SET);

  uint32_t compressed_size = subset->compressed_size;
  uint32_t uncompressed_size = subset->uncompressed_size;

  if ((ctx->header.flags & VFT_FLAG_SUBSET_COMPRESSED) == 0) {
    compressed_size = uncompressed_size;
  }

  // 读取压缩/未压缩数据
  uint8_t *raw_data = (uint8_t *)malloc(compressed_size);
  if (!raw_data) {
    fclose(f);
    printf("[VFT] Error: Failed to allocate memory for subset data\n");
    return false;
  }

  if (fread(raw_data, 1, compressed_size, f) != compressed_size) {
    free(raw_data);
    fclose(f);
    printf("[VFT] Error: Failed to read subset data\n");
    return false;
  }
  fclose(f);

  // 分配子集缓冲区
  uint32_t subset_buffer_size = subset_header.header_size + uncompressed_size;
  uint8_t *subset_buffer = (uint8_t *)malloc(subset_buffer_size);
  if (!subset_buffer) {
    free(raw_data);
    printf("[VFT] Error: Failed to allocate subset buffer\n");
    return false;
  }

  memcpy(subset_buffer, &subset_header, subset_header.header_size);

  // 解压或复制数据
  if (ctx->header.flags & VFT_FLAG_SUBSET_COMPRESSED) {
    uint8_t *decompressed_data = NULL;
    uint32_t decompressed_size = 0;

    if (!decompress_data(raw_data, compressed_size, uncompressed_size,
                         &decompressed_data, &decompressed_size)) {
      free(raw_data);
      free(subset_buffer);
      printf("[VFT] Error: Failed to decompress subset data\n");
      return false;
    }

    memcpy(subset_buffer + subset_header.header_size, decompressed_data,
           decompressed_size);
    free(decompressed_data);
  } else {
    // Check if reserved1 indicates ZLIB compression (per-subset flag)
    if (subset_header.zlib_compressed == 1) {
      uint8_t *decompressed_data = NULL;
      uint32_t decompressed_size = 0;

      if (!decompress_data(raw_data, compressed_size, uncompressed_size,
                           &decompressed_data, &decompressed_size)) {
        free(raw_data);
        free(subset_buffer);
        printf("[VFT] Error: Failed to decompress subset data (ZLIB)\n");
        return false;
      }

      memcpy(subset_buffer + subset_header.header_size, decompressed_data,
             decompressed_size);
      free(decompressed_data);
    } else {
      memcpy(subset_buffer + subset_header.header_size, raw_data,
             uncompressed_size);
    }
  }

  free(raw_data);

  subset->subset_base = subset_buffer;
  subset->header = subset_header;

  // Debug output of compression mode
  if (subset_header.compression_mode == 1) {
    printf("[VFT] Subset %u uses RLE bitmap compression\n",
           (unsigned)subset_header.subset_id);
  }

  // 解析索引表（data_offsets 和 data_sizes）
  bool use_1byte_delta = (subset_header.index_flags & 0x01) != 0;
  bool use_1byte_size = (subset_header.index_flags & 0x02) != 0;

  const uint8_t *index_ptr = subset->subset_base + subset_header.index_offset;

  // code_points 已经在首次加载时解析了，这里只需要解析 data_offsets 和
  // data_sizes 但 parse_index_table 会重新分配
  // code_points，所以我们需要保存旧的
  uint32_t *old_code_points = subset->code_points;

  uint32_t index_size = parse_index_table(
      index_ptr, subset_header.char_count, use_1byte_delta, use_1byte_size,
      &subset->code_points, &subset->data_offsets, &subset->data_sizes);

  if (index_size == 0) {
    free(subset_buffer);
    subset->subset_base = NULL;
    subset->code_points = old_code_points; // 恢复旧的
    printf("[VFT] Error: Failed to parse index table\n");
    return false;
  }

  // 释放旧的 code_points（parse_index_table 分配了新的）
  if (old_code_points) {
    free(old_code_points);
  }

  subset->load_state = VFT_SUBSET_LOADED;
  subset->last_access_tick = get_current_tick();

  printf("[VFT] On-demand loaded subset %u successfully\n",
         (unsigned)subset->header.subset_id);

  return true;
}

// 更新访问统计
static void update_access_stats(vft_font_ctx_t *ctx,
                                vft_subset_ctx_t *accessed_subset) {
  uint32_t now = get_current_tick();

  // 1. 被访问的子集：更新激活时间，并将连续 Miss 计数重置为 0
  accessed_subset->last_access_tick = now;
  accessed_subset->consecutive_miss_count = 0;

  // 2. 所有其他已加载的子集：连续 Miss 计数累加 1
  for (uint16_t i = 0; i < ctx->subset_count; i++) {
    vft_subset_ctx_t *subset = &ctx->subsets[i];
    
    // 如果是当前正在使用的，或者是未加载的（已经释放），则跳过
    if (subset == accessed_subset || subset->load_state == VFT_SUBSET_NOT_LOADED) {
      continue;
    }

    // 增加逃漏计数
    subset->consecutive_miss_count++;
  }
}

// 自动释放定时器回调
static void auto_release_timer_cb(void *user_data) {
  vft_font_ctx_t *ctx = (vft_font_ctx_t *)user_data;
  if (!ctx || !ctx->subsets)
    return;

  uint32_t now = get_current_tick();

  for (uint16_t i = 0; i < ctx->subset_count; i++) {
    vft_subset_ctx_t *subset = &ctx->subsets[i];

    // Check if loaded
    if (subset->load_state == VFT_SUBSET_NOT_LOADED) {
      continue;
    }

    // Common subsets (ID=0 or category=COMMON) usually stay resident,
    // but user requested "Any VFT subset".
    // However, the "Root" subset (subset 0) typically contains the font index
    // and fundamental chars. If we unload subset 0, we might lose critical info
    // if not handled carefully. Spec says: "对任何VFT子集". We will abide, but
    // ensuring we don't break the font. Note: release_subset_data only frees
    // the bitmap/data payload. code_points are kept if originally parsed
    // separately? Wait, release_subset_data in its original form frees
    // subset_base. If subset_base contains index tables needed for other
    // things, we might have issues. In V4, code_points are usually allocated
    // separately or point into subset_base. We must ensure release_subset_data
    // handles this safely.

    bool should_release = false;
    const char *reason = "";

    // Condition 1: Timeout (超时释放)
    if (subset->last_access_tick > 0 &&
        (now - subset->last_access_tick) > g_auto_release_timeout_ms) {
      should_release = true;
      reason = "timeout";
    }

    // Condition 2: Miss Count (连续逃漏释放)
    if (!should_release && subset->consecutive_miss_count > g_auto_release_miss_threshold) {
      should_release = true;
      reason = "consecutive miss";
    }

    if (should_release) {
      printf("[VFT] Auto-releasing subset %u (reason: %s, elapsed=%ums)\n",
             (unsigned)subset->header.subset_id, reason,
             (unsigned)(now - subset->last_access_tick));

      release_subset_data(subset);

      // Reset load state
      subset->load_state = VFT_SUBSET_NOT_LOADED;
      subset->last_access_tick = 0;
    }
  }
}

// 设置定时器接口
void lv_vft_set_timer_ops(const vft_timer_ops_t *ops) { g_timer_ops = ops; }

// 设置自动释放配置
void lv_vft_set_auto_release_config(uint32_t timeout_ms,
                                    uint32_t miss_count_threshold,
                                    uint32_t check_period_ms) {
  g_auto_release_timeout_ms = timeout_ms;
  g_auto_release_miss_threshold = miss_count_threshold;
  g_auto_release_check_period_ms = check_period_ms;
}

// 手动触发自动释放检查
void lv_vft_trigger_auto_release_check(void) {
  vft_font_cache_entry_t *entry = g_font_cache;
  while (entry != NULL) {
    if (entry->font && entry->font->dsc) {
      auto_release_timer_cb((void *)entry->font->dsc);
    }
    entry = entry->next;
  }
}

// 获取子集统计信息
bool lv_vft_get_subset_stats(const lv_font_t *font, int subset_index,
                             bool *is_loaded, uint32_t *last_access_tick) {
  if (!font || !font->dsc)
    return false;

  vft_font_ctx_t *ctx = (vft_font_ctx_t *)font->dsc;
  if (subset_index < 0 || subset_index >= (int)ctx->subset_count) {
    return false;
  }

  vft_subset_ctx_t *subset = &ctx->subsets[subset_index];
  if (is_loaded)
    *is_loaded = (subset->load_state == VFT_SUBSET_LOADED);
  if (last_access_tick)
    *last_access_tick = subset->last_access_tick;

  return true;
}
// 从文件加载 VFT 字体（新版本：返回字体指针，支持缓存和 fallback）
lv_font_t *lv_vft_font_load_from_file(const char *vft_path) {
  if (!vft_path) {
    // 返回 fallback 字体
    return (lv_font_t *)FALLBACK_FONT;
  }

  // 计算 Hash 值（只计算一次）
  unsigned int hash = BKDRHash((char *)vft_path, 0);

  // 1. 检查缓存
  lv_font_t *cached_font = find_cached_font(hash);
  if (cached_font != NULL) {
    return cached_font;
  }

  // 2. 读取文件到内存
  FILE *f = fopen(vft_path, "rb");
  if (!f) {
    // 加载失败，返回 fallback 字体
    return (lv_font_t *)FALLBACK_FONT;
  }

  fseek(f, 0, SEEK_END);
  uint32_t file_size = ftell(f);
  fseek(f, 0, SEEK_SET);

  uint8_t *file_data = (uint8_t *)malloc(file_size);
  if (!file_data) {
    fclose(f);
    // 加载失败，返回 fallback 字体
    return (lv_font_t *)FALLBACK_FONT;
  }

  size_t read_count = fread(file_data, 1, file_size, f);
  fclose(f);

  if (read_count != file_size) {
    free(file_data);
    // 加载失败，返回 fallback 字体
    return (lv_font_t *)FALLBACK_FONT;
  }

  // 3. 从内存加载
  lv_font_t *font_out = NULL;
  bool result = lv_vft_font_load_from_mem(file_data, file_size, &font_out);

  // 释放 file_data（lv_vft_font_load_from_mem 已经复制/解压了数据）
  free(file_data);

  if (!result || !font_out) {
    // 加载失败，返回 fallback 字体
    return (lv_font_t *)FALLBACK_FONT;
  }

  // 4. 保存文件路径（用于按需加载）
  vft_font_ctx_t *ctx = (vft_font_ctx_t *)font_out->dsc;
  if (ctx) {
    size_t path_len = strlen(vft_path);
    ctx->vft_file_path = (char *)malloc(path_len + 1);
    if (ctx->vft_file_path) {
      memcpy(ctx->vft_file_path, vft_path, path_len + 1);
    }

    // 创建自动释放定时器（如果定时器接口可用）
    if (g_timer_ops && g_timer_ops->create) {
      ctx->release_timer = g_timer_ops->create(
          auto_release_timer_cb, g_auto_release_check_period_ms, ctx);
      if (ctx->release_timer) {
        printf("[VFT] Auto-release timer created (period=%ums)\n",
               (unsigned)g_auto_release_check_period_ms);
      }
    }
  }

  // 5. 添加到缓存（使用已计算的 Hash 值）
  if (!add_font_to_cache(hash, font_out)) {
    // 缓存添加失败不影响使用，继续返回字体
  }

  return font_out;
}

// 从内存加载 VFT 字体
bool lv_vft_font_load_from_mem(const uint8_t *data, uint32_t size,
                               lv_font_t **font_out) {
  // 1. 分配上下文
  vft_font_ctx_t *ctx = (vft_font_ctx_t *)malloc(sizeof(vft_font_ctx_t));
  if (!ctx) {
    return false;
  }

  memset(ctx, 0, sizeof(vft_font_ctx_t));

  // 初始化缓存（-1 表示无效）
  ctx->cached_unicode = 0;
  ctx->cached_index = -1;
  ctx->cached_subset_index = -1;
  ctx->cached_bitmap_index = -1;
  ctx->cached_bitmap_subset = -1;
  ctx->cached_bitmap_data = NULL;
  ctx->cached_bitmap_size = 0;
  ctx->subset_count = 0;
  ctx->decomp_buf = NULL;
  ctx->decomp_buf_size = 0;

  // 2. 解析文件头版本
  if (size < 6 || memcmp(data, "VFT ", 4) != 0) {
    free(ctx);
    return false;
  }

  uint16_t version = read_le16(data + 4);

  uint8_t *decompressed_data = NULL;
  uint32_t decompressed_size = 0;

  if (version < VFT_VERSION) {
    free(ctx);
    return false;
  }

  if (!parse_file_header(data, &ctx->header)) {
    free(ctx);
    return false;
  }

  printf("[VFT] version=%u, header_size=%u, subset_count=%u, flags=0x%04X\n",
         (unsigned)ctx->header.version, (unsigned)ctx->header.header_size,
         (unsigned)ctx->header.subset_count, (unsigned)ctx->header.flags);

  uint32_t header_size = ctx->header.header_size;
  if (header_size < sizeof(vft_file_header_t)) {
    header_size = sizeof(vft_file_header_t);
  }

  if (size < header_size) {
    free(ctx);
    return false;
  }

  const uint8_t *payload_base = data + header_size;
  uint32_t payload_size = size - header_size;

  if (ctx->header.payload_size != 0 &&
      ctx->header.payload_size != payload_size) {
    free(ctx);
    return false;
  }

  ctx->file_data = NULL;
  ctx->file_size = 0;
  ctx->subset_count = ctx->header.subset_count;

  if (ctx->subset_count == 0) {
    free(ctx);
    return false;
  }

  uint32_t dir_size = (uint32_t)ctx->subset_count * sizeof(vft_subset_entry_t);
  if (ctx->header.subset_dir_offset + dir_size > payload_size) {
    free(ctx);
    return false;
  }

  ctx->subsets =
      (vft_subset_ctx_t *)calloc(ctx->subset_count, sizeof(vft_subset_ctx_t));
  if (!ctx->subsets) {
    free(ctx);
    return false;
  }

  for (uint16_t i = 0; i < ctx->subset_count; i++) {
    vft_subset_entry_t entry;
    const uint8_t *entry_ptr = payload_base + ctx->header.subset_dir_offset +
                               i * sizeof(vft_subset_entry_t);
    memcpy(&entry, entry_ptr, sizeof(vft_subset_entry_t));

    if (entry.subset_offset + entry.subset_size > payload_size) {
      free(ctx->subsets);
      free(ctx);
      return false;
    }

    const uint8_t *subset_block = payload_base + entry.subset_offset;

    vft_subset_header_t subset_header;
    memcpy(&subset_header, subset_block, sizeof(vft_subset_header_t));

    if (subset_header.header_size < sizeof(vft_subset_header_t)) {
      subset_header.header_size = sizeof(vft_subset_header_t);
    }

    if (subset_header.header_size > entry.subset_size) {
      free(ctx->subsets);
      free(ctx);
      return false;
    }

    const uint8_t *subset_payload = subset_block + subset_header.header_size;
    uint32_t compressed_size = entry.compressed_size;
    uint32_t uncompressed_size = entry.uncompressed_size;

    if ((ctx->header.flags & VFT_FLAG_SUBSET_COMPRESSED) == 0) {
      compressed_size = entry.uncompressed_size;
    }

    if (subset_header.header_size + compressed_size > entry.subset_size) {
      free(ctx->subsets);
      free(ctx);
      return false;
    }

    vft_subset_ctx_t *subset = &ctx->subsets[i];
    subset->header = subset_header;
    subset->subset_base = NULL;
    subset->codepoint_min = entry.codepoint_min;
    subset->codepoint_max = entry.codepoint_max;
    subset->code_points = NULL;
    subset->data_offsets = NULL;
    subset->data_sizes = NULL;

    // 保存用于按需加载的信息
    subset->file_offset = entry.subset_offset;
    subset->compressed_size = entry.compressed_size;
    subset->uncompressed_size = entry.uncompressed_size;
    subset->last_access_tick = 0;

    bool is_common = (entry.subset_id == VFT_SUBSET_TYPE_COMMON);

    // V4: Also read category/freq/name if available
    if (ctx->header.version >= 4) {
      // subset->category = entry.category; // need field in ctx?
      // For now just debug print
      printf("[VFT] subset[%u] V4: cat=%u, freq=%u, name='%s'\n", (unsigned)i,
             (unsigned)entry.category, (unsigned)entry.freq_level, entry.name);
    }

    printf("[VFT] subset[%u]: id=%u, chars=%u, cp=[U+%04X..U+%04X], "
           "comp=%u, uncomp=%u, size=%u, load=%s\n",
           (unsigned)i, (unsigned)entry.subset_id, (unsigned)entry.char_count,
           (unsigned)entry.codepoint_min, (unsigned)entry.codepoint_max,
           (unsigned)entry.compressed_size, (unsigned)entry.uncompressed_size,
           (unsigned)entry.subset_size, is_common ? "FULL" : "CODEPOINTS_ONLY");

    bool use_1byte_delta = (subset_header.index_flags & 0x01) != 0;
    bool use_1byte_size = (subset_header.index_flags & 0x02) != 0;

    if (is_common) {
      // COMMON 子集：完整加载（位图数据 + 索引）
      uint32_t subset_buffer_size =
          subset_header.header_size + uncompressed_size;
      uint8_t *subset_buffer = (uint8_t *)malloc(subset_buffer_size);
      if (!subset_buffer) {
        free(ctx->subsets);
        free(ctx);
        return false;
      }
      memcpy(subset_buffer, &subset_header, subset_header.header_size);

      if (ctx->header.flags & VFT_FLAG_SUBSET_COMPRESSED) {
        if (!decompress_data(subset_payload, compressed_size, uncompressed_size,
                             &decompressed_data, &decompressed_size)) {
          free(subset_buffer);
          free(ctx->subsets);
          free(ctx);
          return false;
        }
        memcpy(subset_buffer + subset_header.header_size, decompressed_data,
               decompressed_size);
        free(decompressed_data);
      } else {
        memcpy(subset_buffer + subset_header.header_size, subset_payload,
               uncompressed_size);
      }

      subset->subset_base = subset_buffer;

      const uint8_t *index_ptr =
          subset->subset_base + subset_header.index_offset;
      uint32_t index_size = parse_index_table(
          index_ptr, subset_header.char_count, use_1byte_delta, use_1byte_size,
          &subset->code_points, &subset->data_offsets, &subset->data_sizes);

      if (index_size == 0) {
        for (uint16_t j = 0; j <= i; j++) {
          if (ctx->subsets[j].subset_base)
            free((void *)ctx->subsets[j].subset_base);
          if (ctx->subsets[j].code_points)
            free(ctx->subsets[j].code_points);
          if (ctx->subsets[j].data_offsets)
            free(ctx->subsets[j].data_offsets);
          if (ctx->subsets[j].data_sizes)
            free(ctx->subsets[j].data_sizes);
        }
        free(ctx->subsets);
        free(ctx);
        return false;
      }

      subset->load_state = VFT_SUBSET_LOADED;
      subset->last_access_tick = get_current_tick();

    } else {
      // UNCOMMON/RARE 子集：只加载 code_points（用于查找判断）
      // 需要解压或读取索引表来获取 code_points
      uint8_t *temp_data = NULL;
      const uint8_t *index_data = NULL;

      if (ctx->header.flags & VFT_FLAG_SUBSET_COMPRESSED) {
        // 需要解压才能读取索引表
        if (!decompress_data(subset_payload, compressed_size, uncompressed_size,
                             &decompressed_data, &decompressed_size)) {
          // 解压失败，跳过这个子集
          printf("[VFT] Warning: Failed to decompress subset %u for codepoint "
                 "extraction\n",
                 (unsigned)entry.subset_id);
          subset->load_state = VFT_SUBSET_NOT_LOADED;
          continue;
        }
        temp_data = decompressed_data;
        // index_offset 是相对于 subset_header 后的偏移
        // 对于解压后的数据，需要从 0 开始计算
        index_data = temp_data +
                     (subset_header.index_offset - subset_header.header_size);
      } else {
        // 未压缩，直接从 subset_payload 读取
        index_data = subset_payload +
                     (subset_header.index_offset - subset_header.header_size);
      }

      uint32_t index_size = parse_index_table_codepoints_only(
          index_data, subset_header.char_count, use_1byte_delta, use_1byte_size,
          &subset->code_points);

      if (temp_data) {
        free(temp_data);
      }

      if (index_size == 0) {
        printf("[VFT] Warning: Failed to parse codepoints for subset %u\n",
               (unsigned)entry.subset_id);
      }

      subset->load_state = VFT_SUBSET_NOT_LOADED;
    }
  }

  // 3. 创建 LVGL 字体结构
  lv_font_t *font = (lv_font_t *)malloc(sizeof(lv_font_t));
  if (!font) {
    for (uint16_t i = 0; i < ctx->subset_count; i++) {
      if (ctx->subsets[i].code_points)
        free(ctx->subsets[i].code_points);
      if (ctx->subsets[i].data_offsets)
        free(ctx->subsets[i].data_offsets);
      if (ctx->subsets[i].data_sizes)
        free(ctx->subsets[i].data_sizes);
    }
    free(ctx->subsets);
    free((void *)ctx->file_data);
    free(ctx);
    return false;
  }
  memset(font, 0, sizeof(lv_font_t));

  // 计算全局 line_height / base_line（以最大值为准）
  uint16_t max_height = 0;
  uint16_t max_base_line = 0;
  for (uint16_t i = 0; i < ctx->subset_count; i++) {
    if (ctx->subsets[i].header.font_height > max_height) {
      max_height = ctx->subsets[i].header.font_height;
    }
    if (ctx->subsets[i].header.base_line > max_base_line) {
      max_base_line = ctx->subsets[i].header.base_line;
    }
  }
  if (max_height == 0) {
    max_height = 1;
  }
  if (max_base_line >= max_height) {
    max_base_line = (uint16_t)(max_height - 1);
  }

  // 初始化字体结构
  font->get_glyph_dsc = lv_vft_get_glyph_dsc_cb;
  font->get_glyph_bitmap = lv_vft_get_glyph_bitmap_cb;
  font->release_glyph = lv_vft_release_glyph_cb;
  font->line_height = max_height;
  font->base_line = max_base_line;
  font->dsc = ctx; // 保存上下文
  font->subpx = LV_FONT_SUBPX_NONE;
  font->kerning = LV_FONT_KERNING_NORMAL;
  font->static_bitmap = 0;
  font->fallback = NULL; // 修复：初始化 fallback 指针
#if LV_USE_USER_DATA
  font->user_data = NULL;
#endif
  font->underline_position = 0;
  font->underline_thickness = 0;

  // 设置字体范围（根据字符集确定）
  // 这里可以根据实际需求设置
  //  font->range_first = 0x0000;
  //  font->range_last = 0x10FFFF;  // Unicode 最大码点

  *font_out = font;
  return true;
}

// 释放 VFT 字体资源
void lv_vft_font_free(lv_font_t *font) {
  if (!font || !font->dsc)
    return;

  vft_font_ctx_t *ctx = (vft_font_ctx_t *)font->dsc;

  // 删除自动释放定时器
  if (ctx->release_timer && g_timer_ops && g_timer_ops->del) {
    g_timer_ops->del(ctx->release_timer);
    ctx->release_timer = NULL;
  }

  // 释放文件路径
  if (ctx->vft_file_path) {
    free(ctx->vft_file_path);
    ctx->vft_file_path = NULL;
  }

  // 释放持久解压缓冲区
  if (ctx->decomp_buf) {
    free(ctx->decomp_buf);
    ctx->decomp_buf = NULL;
  }

  if (ctx->subsets) {
    for (uint16_t i = 0; i < ctx->subset_count; i++) {
      if (ctx->subsets[i].subset_base)
        free((void *)ctx->subsets[i].subset_base);
      if (ctx->subsets[i].code_points)
        free(ctx->subsets[i].code_points);
      if (ctx->subsets[i].data_offsets)
        free(ctx->subsets[i].data_offsets);
      if (ctx->subsets[i].data_sizes)
        free(ctx->subsets[i].data_sizes);
    }
    free(ctx->subsets);
  }
  if (ctx->file_data)
    free((void *)ctx->file_data);

  free(ctx);
  free(font);
}

// 卸载所有缓存的字体
void vft_font_unload_all(void) {
  vft_font_cache_entry_t *entry = g_font_cache;
  while (entry != NULL) {
    vft_font_cache_entry_t *next = entry->next;

    // 释放字体资源
    if (entry->font) {
      lv_vft_font_free(entry->font);
    }

    // 释放缓存条目
    free(entry);

    entry = next;
  }
  g_font_cache = NULL;
}

// 卸载指定路径的字体
void vft_font_unload_by_file(const char *vft_path) {
  if (!vft_path) {
    return;
  }

  unsigned int hash = BKDRHash((char *)vft_path, 0);
  vft_font_cache_entry_t *prev = NULL;
  vft_font_cache_entry_t *entry = g_font_cache;

  while (entry != NULL) {
    if (entry->hash == hash) {
      // 找到匹配的条目
      vft_font_cache_entry_t *next = entry->next;

      // 释放字体资源
      if (entry->font) {
        lv_vft_font_free(entry->font);
      }

      // 从链表中移除
      if (prev == NULL) {
        // 是第一个条目
        g_font_cache = next;
      } else {
        prev->next = next;
      }

      // 释放缓存条目
      free(entry);

      return;
    }
    prev = entry;
    entry = entry->next;
  }
}

#endif /* LV_HC_USE_VFT */
