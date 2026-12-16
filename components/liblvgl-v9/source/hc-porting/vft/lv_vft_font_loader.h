/**
 * VFT font loader header for LVGL
 * Supports dynamic loading and auto-release of subsets
 */

#ifndef VFT_FONT_LOADER_H
#define VFT_FONT_LOADER_H

#include "../../lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Subset type IDs (for embedded identification)
#define VFT_SUBSET_TYPE_COMMON 1
#define VFT_SUBSET_TYPE_UNCOMMON 2
#define VFT_SUBSET_TYPE_RARE 3

// Subset load state
typedef enum {
  VFT_SUBSET_NOT_LOADED = 0, // Not loaded (only code_points available)
  VFT_SUBSET_LOADED = 1,     // Fully loaded
} vft_subset_load_state_t;

// Timer callback type
typedef void (*vft_timer_cb_t)(void *user_data);

// Timer operations interface (to be implemented by platform)
typedef struct {
  void *(*create)(vft_timer_cb_t cb, uint32_t period_ms, void *user_data);
  void (*del)(void *timer);
  uint32_t (*get_tick)(void); // Get current tick (ms)
} vft_timer_ops_t;

// VFT file header (28 bytes)
// Only global layout; subset params in subset header.
#if defined(_MSC_VER)
#pragma pack(push, 1)
typedef struct {
  char magic[4];              // "VFT "
  uint16_t version;           // File format version (little endian)
  uint16_t header_size;       // Header size in bytes
  uint16_t subset_count;      // Subset count
  uint16_t flags;             // File flags
  uint32_t payload_size;      // Payload size (bytes after header)
  uint32_t subset_dir_offset; // Subset directory offset (from payload start)
  uint32_t reserved0;         // Reserved
  uint32_t reserved1;         // Reserved
} vft_file_header_t;

// Subset directory entry (fixed size)
typedef struct {
  uint32_t subset_id;         // Subset ID
  uint32_t subset_offset;     // Subset block offset (from payload start)
  uint32_t subset_size;       // Subset block size (header + payload)
  uint32_t char_count;        // Char count
  uint32_t codepoint_min;     // Min codepoint
  uint32_t codepoint_max;     // Max codepoint
  uint32_t compressed_size;   // Compressed payload size
  uint32_t uncompressed_size; // Uncompressed payload size
  uint32_t flags;             // Subset flags

  // V4 Extension Fields
  uint8_t category;      // Subset category
  uint8_t freq_level;    // Frequency level
  uint16_t reserved_ext; // Reserved
  char name[32];         // Subset name (UTF-8)
} vft_subset_entry_t;

// Subset header (per-subset parameters)
typedef struct {
  uint32_t subset_id;       // Subset ID
  uint16_t font_height;     // Font height
  uint16_t base_line;       // Baseline from top
  uint16_t bitmap_width;    // Bitmap width
  uint16_t bitmap_height;   // Bitmap height
  uint8_t bit_depth;        // Bits per pixel (1/2/4/8)
  uint8_t packing;          // Packing (0=compact, 1=row-aligned)
  uint8_t index_flags;      // bit0:delta1, bit1:size1
  uint8_t compression_mode; // Compression mode (0: Plain, 1: RLE)
  uint32_t index_offset;    // Index offset (from subset start)
  uint32_t data_offset;     // Data offset (from subset start)
  uint32_t data_size;       // Data size
  uint32_t char_count;      // Char count
  uint16_t header_size;     // Header size in bytes
  uint16_t zlib_compressed; // ZLIB compression flag (0: None, 1: ZLIB)
} vft_subset_header_t;

#pragma pack(pop)
#else
typedef struct __attribute__((packed)) {
  char magic[4];              // "VFT "
  uint16_t version;           // File format version
  uint16_t header_size;       // Header size in bytes
  uint16_t subset_count;      // Subset count
  uint16_t flags;             // File flags
  uint32_t payload_size;      // Payload size (bytes after header)
  uint32_t subset_dir_offset; // Subset directory offset
  uint32_t reserved0;         // Reserved
  uint32_t reserved1;         // Reserved
} vft_file_header_t;

typedef struct __attribute__((packed)) {
  uint32_t subset_id;         // Subset ID
  uint32_t subset_offset;     // Subset block offset
  uint32_t subset_size;       // Subset block size
  uint32_t char_count;        // Char count
  uint32_t codepoint_min;     // Min codepoint
  uint32_t codepoint_max;     // Max codepoint
  uint32_t compressed_size;   // Compressed payload size
  uint32_t uncompressed_size; // Uncompressed payload size
  uint32_t flags;             // Subset flags

  // V4 Extension Fields
  uint8_t category;      // Subset category
  uint8_t freq_level;    // Frequency level
  uint16_t reserved_ext; // Reserved
  char name[32];         // Subset name (UTF-8)
} vft_subset_entry_t;

typedef struct __attribute__((packed)) {
  uint32_t subset_id;       // Subset ID
  uint16_t font_height;     // Font height
  uint16_t base_line;       // Baseline from top
  uint16_t bitmap_width;    // Bitmap width
  uint16_t bitmap_height;   // Bitmap height
  uint8_t bit_depth;        // Bits per pixel (1/2/4/8)
  uint8_t packing;          // Packing (0=compact, 1=row-aligned)
  uint8_t index_flags;      // bit0:delta1, bit1:size1
  uint8_t compression_mode; // Compression mode (0: Plain, 1: RLE)
  uint32_t index_offset;    // Index offset
  uint32_t data_offset;     // Data offset
  uint32_t data_size;       // Data size
  uint32_t char_count;      // Char count
  uint16_t header_size;     // Header size in bytes
  uint16_t zlib_compressed; // ZLIB compression flag (0: None, 1: ZLIB)
} vft_subset_header_t;
#endif

// VFT subset context (with dynamic loading support)
typedef struct {
  vft_subset_header_t header;
  const uint8_t *subset_base; // Subset buffer base (NULL if not loaded)
  uint32_t *code_points;      // Code points (always loaded for lookup)
  uint32_t *data_offsets;     // Data offsets (NULL if not loaded)
  uint16_t *data_sizes;       // Data sizes (NULL if not loaded)
  uint32_t codepoint_min;
  uint32_t codepoint_max;

  // Dynamic loading support
  vft_subset_load_state_t load_state; // Load state
  uint32_t last_access_tick;          // Last access time (ms)
  uint32_t consecutive_miss_count;    // Consecutive misses (times)
  uint32_t file_offset;       // Subset offset in file (for on-demand loading)
  uint32_t compressed_size;   // Compressed size
  uint32_t uncompressed_size; // Uncompressed size
} vft_subset_ctx_t;

// VFT font context (with dynamic loading support)
typedef struct {
  const uint8_t *file_data;  // Unused for subset compression
  uint32_t file_size;        // File size (optional)
  vft_file_header_t header;  // File header
  uint16_t subset_count;     // Subset count
  vft_subset_ctx_t *subsets; // Subsets

  // Lookup cache
  uint32_t cached_unicode; // Cached codepoint
  int cached_index;        // Cached index (-1 invalid)
  int cached_subset_index; // Cached subset index (-1 invalid)

  // Bitmap cache (row-aligned)
  uint8_t *cached_bitmap_data; // Cached bitmap data
  int cached_bitmap_index;     // Cached bitmap index (-1 invalid)
  int cached_bitmap_subset;    // Cached subset index (-1 invalid)
  uint32_t cached_bitmap_size; // Cached bitmap size
  // Persistent decompression buffer (optimized for RLE)
  uint8_t *decomp_buf;       // Persistent buffer for decompression
  uint32_t decomp_buf_size;  // Current size of decompression buffer

  // Dynamic loading support
  char *vft_file_path;          // VFT file path (for on-demand loading)
  uint32_t access_count;        // Total access count
  uint32_t uncommon_miss_count; // Consecutive misses for UNCOMMON subset
  uint32_t rare_miss_count;     // Consecutive misses for RARE subset
  void *release_timer;          // Auto-release timer handle
} vft_font_ctx_t;

/**
 * Load VFT font from file
 * @param vft_path VFT file path
 * @return pointer to LVGL font on success, pointer to fallback font
 * (lv_font_montserrat_30) on failure
 */
lv_font_t *lv_vft_font_load_from_file(const char *vft_path);

/**
 * Load VFT font from memory
 * @param data VFT data pointer
 * @param size data size
 * @param font_out output LVGL font pointer
 * @return true on success, false on failure
 */
bool lv_vft_font_load_from_mem(const uint8_t *data, uint32_t size,
                               lv_font_t **font_out);

/**
 * Free VFT font resources
 * @param font LVGL font pointer
 */
void lv_vft_font_free(lv_font_t *font);

/**
 * Unload all cached VFT fonts
 */
void vft_font_unload_all(void);

/**
 * Unload cached VFT font by file path
 * @param vft_path VFT file path
 */
void vft_font_unload_by_file(const char *vft_path);

bool lv_vft_get_glyph_dsc_cb(const lv_font_t *font, lv_font_glyph_dsc_t *dsc,
                             uint32_t unicode, uint32_t unicode_next);

/**
 * Get glyph bitmap callback (LVGL v9 signature)
 * @param dsc Pointer to glyph descriptor (contains resolved_font and glyph index)
 * @param draw_buf Draw buffer for storing the bitmap (optional, can be NULL)
 * @return Pointer to glyph bitmap data, or NULL on failure
 */
const void *lv_vft_get_glyph_bitmap_cb(lv_font_glyph_dsc_t *dsc,
                                       lv_draw_buf_t *draw_buf);

/**
 * Set timer operations interface
 * Must be called before loading any VFT fonts if auto-release is needed
 * @param ops Timer operations (can be NULL to disable auto-release)
 */
void lv_vft_set_timer_ops(const vft_timer_ops_t *ops);

/**
 * Set auto-release configuration
 * @param timeout_ms Release subset if not accessed for this duration (default:
 * 60000ms)
 * @param miss_count_threshold Release subset after this many consecutive
 * accesses to other subsets without accessing this one (default: 100)
 * @param check_period_ms Timer check period (default: 5000ms)
 */
void lv_vft_set_auto_release_config(uint32_t timeout_ms,
                                    uint32_t miss_count_threshold,
                                    uint32_t check_period_ms);

/**
 * Manually trigger auto-release check for all loaded fonts
 * Useful for testing or when timer is not available
 */
void lv_vft_trigger_auto_release_check(void);

/**
 * Get subset load statistics for debugging
 * @param font LVGL font pointer
 * @param subset_index Subset index
 * @param is_loaded Output: whether subset is loaded
 * @param last_access_tick Output: last access tick
 * @return true if subset exists, false otherwise
 */
bool lv_vft_get_subset_stats(const lv_font_t *font, int subset_index,
                             bool *is_loaded, uint32_t *last_access_tick);

#ifdef __cplusplus
}
#endif

#endif // VFT_FONT_LOADER_H
