#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <assert.h>

#define INLINE static inline __attribute__((always_inline))

#ifdef __mips__
//#error JUST_TO_CONFIRM_MIPS74K_OPT_IS_ACTIVE_REMOVE_ME
typedef union {
    int64_t i64;
    uint64_t u64;
    struct {
        uint32_t lo;
        uint32_t hi;
    };
} mips_accu_t;
INLINE void clear_accu(void)
{
    const uint32_t zero = 0;
    __asm__ __volatile__("mthi %0" :: "r"(zero));
    __asm__ __volatile__("mtlo %0" :: "r"(zero));
}
INLINE void set_accu(int64_t value)
{
    mips_accu_t accu;
    accu.i64 = value;
    __asm__ __volatile__("mthi %0" :: "r"(accu.hi));
    __asm__ __volatile__("mtlo %0" :: "r"(accu.lo));
}
INLINE int64_t get_accu(void)
{
    mips_accu_t accu;
    __asm__ __volatile__("mfhi %0" : "=r"(accu.hi));
    __asm__ __volatile__("mflo %0" : "=r"(accu.lo));
    return accu.i64;
}
INLINE void mult(int32_t x, int32_t y)
{
    __asm__ __volatile__("mult %0, %1" : : "r"(x), "r"(y));
}
INLINE void madd(int32_t x, int32_t y)
{
    __asm__ __volatile__("madd %0, %1" : : "r"(x), "r"(y));
}
INLINE void prefetch_cache_line(const void *p, int offset)
{
  __asm__ __volatile__("pref 4, %1(%0)" : : "r"(p), "i"(offset));
}
#else
INLINE void prefetch_cache_line(const void *p, int offset)
{
    (void)p;
    (void)offset;
}
#endif
INLINE bool aligned_log2(int x, int nbit_log2)
{
    const int mask = (1 << nbit_log2) - 1;
    return (x & mask) == 0;
}

typedef uint8_t rgb_t;

INLINE int clip(int x)
{
    return x < 0 ? 0 : x > 255 ? 255 : x;
}

INLINE void yuv2lrgb(int y, int u, int v, rgb_t *lrgb)
{
    // BT.709
    const int y1 = y << 8;
    u -= 128;
    v -= 128;
    // limited yuv -> limited rgb
    const int r = y1 + v * 394;
    const int g = y1 + u * -47 + v * -117;
    const int b = y1 + u * 464;
    lrgb[0] = clip(r >> 8);
    lrgb[1] = clip(g >> 8);
    lrgb[2] = clip(b >> 8);
}

INLINE void conv_bytes(const uint8_t *src_y, const uint8_t *src_c, int n, uint8_t *dst)
{
    for (int i = 0; i < (n >> 2); ++i, src_y += 4, src_c += 4, dst += 4 * 3) {
        // simply point sample chroma
        yuv2lrgb(src_y[0], src_c[0], src_c[1], dst);
        yuv2lrgb(src_y[1], src_c[0], src_c[1], dst + 3);
        yuv2lrgb(src_y[2], src_c[2], src_c[3], dst + 6);
        yuv2lrgb(src_y[3], src_c[2], src_c[3], dst + 9);
    }
}

/* conversion split into even and odd partitions
    offset Y    line Y  line C  offset C
    ---------------------------------------------
    0           0       0       0
    2           1
    1           2       1       2
    3           3
    ---------------------------------------------
    0           0       2       1
    2           1
    1           2       3       3
    3           3
 */

INLINE void _conv_16x4_even(const uint8_t *tile, const uint8_t *tile_c,
                            int pitch, uint8_t *raster)
{
    conv_bytes(tile, tile_c, 16, raster);             // Y 0 + C 0
    conv_bytes(tile + 16, tile_c + 32, 16, raster + pitch * 2); // Y 2 + C 1
    conv_bytes(tile + 32, tile_c, 16, raster + pitch);     // Y 1 + C 0
    conv_bytes(tile + 48, tile_c + 32, 16, raster + pitch * 3); // Y 3 + C 1
}

INLINE void _conv_16x4_odd(const uint8_t *tile, const uint8_t *tile_c,
                           int pitch, uint8_t *raster)
{
    conv_bytes(tile, tile_c + 16, 16, raster);             // Y 0 + C 2
    conv_bytes(tile + 16, tile_c + 48, 16, raster + pitch * 2); // Y 2 + C 3
    conv_bytes(tile + 32, tile_c + 16, 16, raster + pitch);     // Y 1 + C 2
    conv_bytes(tile + 48, tile_c + 48, 16, raster + pitch * 3); // Y 3 + C 3
}

INLINE void prefetch_eighth_16x32(const uint8_t *p)
{
    prefetch_cache_line(p, 0);
    prefetch_cache_line(p, 16);
    prefetch_cache_line(p, 32);
    prefetch_cache_line(p, 48);
}
INLINE void prefetch_half_16x32(const uint8_t *p)
{
    prefetch_eighth_16x32(p);
    prefetch_eighth_16x32(p + 64);
    prefetch_eighth_16x32(p + 128);
    prefetch_eighth_16x32(p + 192);
}
INLINE void _conv_16x32(const uint8_t *tile_y, const uint8_t *tile_c,
                        int pitch, uint8_t *raster)
{
    const int raster_stepping = pitch * 4;
    uint8_t *out = raster;
    prefetch_half_16x32(tile_y);
    prefetch_half_16x32(tile_c);
    prefetch_half_16x32(tile_y + 256);
    for (int i = 0; i < 4; ++i) {
        _conv_16x4_even(tile_y, tile_c, pitch, out);
        out += raster_stepping;
        tile_y += 64;
        _conv_16x4_odd(tile_y, tile_c, pitch, out);
        out += raster_stepping;
        tile_y += 64;
        tile_c += 64;
    }
}

/// @brief
/// @param tiled
/// @param width
/// @param height
/// @param pitch_tiled pitch in byte from raster perspective (not tile)
/// @param pitch_raster
/// @param raster
void conv_16x32(const uint8_t *tiled, const uint8_t *tiled_c,
                int width, int height, int pitch_tiled,
                int pitch_raster, uint8_t *raster)
{
    const int tile_w_log2 = 4;
    const int tile_h_log2 = 5;
    assert(aligned_log2(width, tile_w_log2) && "width shall be aligned");
    assert(aligned_log2(pitch_tiled, tile_w_log2) && "pitch shall be aligned");
    assert(aligned_log2(height, tile_h_log2) && "height shall be aligned");
    const int tile_sz_log2 = tile_h_log2 + tile_w_log2;
    const int tiles_per_row = pitch_tiled >> tile_w_log2;
    // as our MIPS memory writes are faster than read, try to iterate from source side
    for (int tile_y = 0; tile_y < (height >> tile_h_log2); ++tile_y) {
        for (int tile_x = 0; tile_x < (width >> tile_w_log2); ++tile_x) {
            const int tile_offset = (tile_y * tiles_per_row + tile_x) << tile_sz_log2;
            const uint8_t *tile = tiled + tile_offset;
            const uint8_t *tile_c = tiled_c
                                  + ((tile_y / 2 * tiles_per_row + tile_x) << tile_sz_log2)
                                  + ((tile_y & 1) ? (1 << (tile_sz_log2 - 1)) : 0);
            const int raster_offset = (tile_y << tile_h_log2) * pitch_raster
                + (tile_x << tile_w_log2) * 3;
            uint8_t *out = raster + raster_offset;
            _conv_16x32(tile, tile_c, pitch_raster, out);
        }
    }
}
INLINE void prefetch_2lines_32x16(const uint8_t *p)
{
    prefetch_cache_line(p, 0);
    prefetch_cache_line(p, 16);
    prefetch_cache_line(p, 32);
    prefetch_cache_line(p, 48);
}

INLINE void prefetch_half_32x16(const uint8_t *p)
{
    prefetch_2lines_32x16(p);
    prefetch_2lines_32x16(p + 64);
    prefetch_2lines_32x16(p + 128);
    prefetch_2lines_32x16(p + 192);
}
INLINE void _conv_32x16(const uint8_t *tile_y, const uint8_t *tile_c,
                        int pitch, uint8_t *raster)
{
    prefetch_half_32x16(tile_y);
    prefetch_half_32x16(tile_c);
    prefetch_half_32x16(tile_y + 256);
    for (int i = 0; i < 8; ++i) {
        conv_bytes(tile_y, tile_c, 32, raster);
        raster += pitch;
        tile_y += 32;
        conv_bytes(tile_y, tile_c, 32, raster);
        raster += pitch;
        tile_y += 32;
        tile_c += 32;
    }
}

void conv_32x16(const uint8_t *tiled, const uint8_t *tiled_c,
                int width, int height, int pitch_tiled,
                int pitch_raster, uint8_t *raster)
{
    const int tile_w_log2 = 5;
    const int tile_h_log2 = 4;
    assert(aligned_log2(width, tile_w_log2) && "width shall be aligned");
    assert(aligned_log2(pitch_tiled, tile_w_log2) && "pitch shall be aligned");
    assert(aligned_log2(height, tile_h_log2) && "height shall be aligned");
    const int tile_sz_log2 = tile_h_log2 + tile_w_log2;
    const int tiles_per_row = pitch_tiled >> tile_w_log2;
    // as our MIPS memory writes are faster than read, try to iterate from source side
    for (int tile_y = 0; tile_y < (height >> tile_h_log2); ++tile_y) {
        for (int tile_x = 0; tile_x < (width >> tile_w_log2); ++tile_x) {
            const int tile_offset = (tile_y * tiles_per_row + tile_x) << tile_sz_log2;
            const uint8_t *tile = tiled + tile_offset;
            const uint8_t *tile_c = tiled_c
                                  + ((tile_y / 2 * tiles_per_row + tile_x) << tile_sz_log2)
                                  + ((tile_y & 1) ? (1 << (tile_sz_log2 - 1)) : 0);
            const int raster_offset = (tile_y << tile_h_log2) * pitch_raster
                + (tile_x << tile_w_log2) * 3;
            uint8_t *out = raster + raster_offset;
            _conv_32x16(tile, tile_c, pitch_raster, out);
        }
    }
    printf("width = %d height = %d\n", width, height);
}

#ifdef FB_LAYOUT_C_UNIT_TEST
#include <stdio.h>
#include <stdlib.h>

void test_conv_16x32()
{
    FILE *fp_y = fopen("twoparrots_420_y_16x32.bin", "rb");
    FILE *fp_c = fopen("twoparrots_420_c_16x32.bin", "rb");
    const int width = 1920;
    const int height = 1088;
    uint8_t *fb_tiled_y = (uint8_t *)malloc(width * height);
    uint8_t *fb_tiled_c = (uint8_t *)malloc(width * height / 2);
    int nread = fread(fb_tiled_y, 1, width * height, fp_y);
    assert(nread == width * height);
    nread = fread(fb_tiled_c, 1, width * height / 2, fp_c);
    assert(nread == width * height / 2);
    fclose(fp_y);
    fclose(fp_c);
    uint8_t *fb_raster = (uint8_t *)malloc(width * height * 3);
    conv_16x32(fb_tiled_y, fb_tiled_c, width, height, width, width * 3, fb_raster);
    FILE *fp_out = fopen("out_16x32.bin", "wb");
    fwrite(fb_raster, 1, width * height * 3, fp_out);
    fclose(fp_out);
}

void test_conv_32x16()
{
    FILE *fp_y = fopen("twoparrots_420_y_32x16.bin", "rb");
    FILE *fp_c = fopen("twoparrots_420_c_32x16.bin", "rb");
    const int width = 1920;
    const int height = 1088;
    uint8_t *fb_tiled_y = (uint8_t *)malloc(width * height);
    uint8_t *fb_tiled_c = (uint8_t *)malloc(width * height / 2);
    int nread = fread(fb_tiled_y, 1, width * height, fp_y);
    assert(nread == width * height);
    nread = fread(fb_tiled_c, 1, width * height / 2, fp_c);
    assert(nread == width * height / 2);
    fclose(fp_y);
    fclose(fp_c);
    uint8_t *fb_raster = (uint8_t *)malloc(width * height * 3);
    conv_32x16(fb_tiled_y, fb_tiled_c, width, height, width, width * 3, fb_raster);
    FILE *fp_out = fopen("out_32x16.bin", "wb");
    fwrite(fb_raster, 1, width * height * 3, fp_out);
    fclose(fp_out);
}

int main()
{
    test_conv_16x32();
    test_conv_32x16();
    return 0;
}
#endif