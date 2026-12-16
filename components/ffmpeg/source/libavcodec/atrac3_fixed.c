/*
 * ATRAC3 fixed-point decoder
 * Copyright (c) 2026
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include <stdint.h>
#include <string.h>

#include "libavutil/common.h"
#include "libavutil/intreadwrite.h"
#include "libavutil/mem.h"
#include "libavutil/thread.h"

#include "avcodec.h"
#include "bytestream.h"
#define FFT_FLOAT 0
#define FFT_FIXED_32 1
#include "fft.h"
#include "get_bits.h"
#include "internal.h"

#include "atrac3data.h"

#define MIN_CHANNELS        1
#define MAX_CHANNELS        8
#define MAX_JS_PAIRS        (MAX_CHANNELS / 2)
#define JOINT_STEREO        0x12
#define SINGLE              0x2
#define SAMPLES_PER_FRAME   1024
#define MDCT_SIZE           512
#define ATRAC3_VLC_BITS     8
#define ONE_16              (1 << 16)

typedef struct GainInfoFixed {
    int num_points;
    int lev_code[8];
    int loc_code[8];
} GainInfoFixed;

typedef struct GainBlockFixed {
    GainInfoFixed g_block[4];
} GainBlockFixed;

typedef struct TonalComponentFixed {
    int pos;
    int num_coefs;
    int32_t coef[8];
} TonalComponentFixed;

typedef struct ChannelUnitFixed {
    int bands_coded;
    int num_components;
    TonalComponentFixed components[64];
    int32_t *prev_frame;
    int gc_blk_switch;
    GainBlockFixed gain_block[2];

    int32_t *spectrum;
    int32_t *imdct_buf;

    int32_t delay_buf1[46];
    int32_t delay_buf2[46];
    int32_t delay_buf3[46];
} ChannelUnitFixed;

typedef struct ATRAC3FixedContext {
    GetBitContext gb;
    int coding_mode;
    int scrambled_stream;

    int matrix_coeff_index_prev[MAX_JS_PAIRS][4];
    int matrix_coeff_index_now[MAX_JS_PAIRS][4];
    int matrix_coeff_index_next[MAX_JS_PAIRS][4];
    int weighting_delay[MAX_JS_PAIRS][6];

    uint8_t *decoded_bytes_buffer;
    int32_t *temp_buf;
    int32_t *out_samples;

    ChannelUnitFixed *units;
    int32_t *spectra;
    int32_t *imdct_buf;
    int32_t *prev_frames;

    FFTContext mdct_ctx;
} ATRAC3FixedContext;

static VLC_TYPE atrac3_vlc_table[7 * 1 << ATRAC3_VLC_BITS][2];
static VLC spectral_coeff_tab[7];
static int32_t qmf_window[48];

/* scaled by 2^31 */
static const int32_t inv_max_quant_fix[8] = {
    0x00000000, 0x55555580, 0x33333340, 0x24924940,
    0x1c71c720, 0x11111120, 0x08421080, 0x04104108,
};

/* scaled by 2^16 */
static const int32_t sf_table_fixed[64] = {
    0x00000800, 0x00000a14, 0x00000cb3, 0x00001000, 0x00001429, 0x00001966,
    0x00002000, 0x00002851, 0x000032cc, 0x00004000, 0x000050a3, 0x00006598,
    0x00008000, 0x0000a145, 0x0000cb30, 0x00010000, 0x0001428a, 0x00019660,
    0x00020000, 0x00028514, 0x00032cc0, 0x00040000, 0x00050a29, 0x00065980,
    0x00080000, 0x000a1452, 0x000cb2ff, 0x00100000, 0x001428a3, 0x001965ff,
    0x00200000, 0x00285146, 0x0032cbfd, 0x00400000, 0x0050a28c, 0x006597fb,
    0x00800000, 0x00a14518, 0x00cb2ff5, 0x01000000, 0x01428a30, 0x01965fea,
    0x02000000, 0x02851460, 0x032cbfd4, 0x04000000, 0x050a28c0, 0x06597fa8,
    0x08000000, 0x0a145180, 0x0cb2ff50, 0x10000000, 0x1428a300, 0x1965fea0,
    0x20000000, 0x28514600, 0x32cbfd40, 0x40000000, 0x50a28c00, 0x6597fa80,
    0x80000000, 0x80000000, 0x80000000, 0x80000000,
};

/* floating point values scaled by 2^31 */
static const int32_t qmf_48tap_half_fix[24] = {
    0xffff855e, 0xfffcfbca, 0xfffe28eb, 0x0009de6b, 0x0007f028, 0xffe40d08,
    0xffeef140, 0x0042a692, 0x0019ab1f, 0xff75dec7, 0xffe738f5, 0x0100e928,
    0xfffdfedf, 0xfe478b84, 0x0050b279, 0x02c83f88, 0xff005ad7, 0xfba2ee80,
    0x02685970, 0x06f42798, 0xfa6b6f10, 0xf3475f80, 0x10e7f7c0, 0x3b6c44c0,
};

/* mdct window scaled by 2^31 */
static const int32_t window_lookup[128] = {
    -0xffffb10c, -0xfffd394b, -0xfff8494f, -0xfff0e025, -0xffe6fc5f, -0xffda9c15,
    -0xffcbbce6, -0xffba5bf4, -0xffa675e8, -0xff9006f0, -0xff770aba, -0xff5b7c7e,
    -0xff3d56f2, -0xff1c9452, -0xfef92e59, -0xfed31e45, -0xfeaa5cd5, -0xfe7ee247,
    -0xfe50a657, -0xfe1fa041, -0xfdebc6c1, -0xfdb5100d, -0xfd7b71d5, -0xfd3ee149,
    -0xfcff5311, -0xfcbcbb49, -0xfc770d99, -0xfc2e3d15, -0xfbe23c39, -0xfb92fd29,
    -0xfb407141, -0xfaea8989, -0xfa913661, -0xfa3467b1, -0xf9d40cd9, -0xf9701499,
    -0xf9086d41, -0xf89d04a9, -0xf82dc7f1, -0xf7baa3e1, -0xf74384b1, -0xf6c85611,
    -0xf6490321, -0xf5c576b1, -0xf53d9b21, -0xf4b15a01, -0xf4209ce1, -0xf38b4c71,
    -0xf2f15171, -0xf2529411, -0xf1aefbf1, -0xf10670a1, -0xf058d941, -0xefa61cc1,
    -0xeeee21c1, -0xee30cec1, -0xed6e0a41, -0xeca5ba61, -0xebd7c5c1, -0xeb041241,
    -0xea2a8601, -0xe94b0861, -0xe8657f61, -0xe779d241, -0xe687e861, -0xe58fa9e1,
    -0xe490fec1, -0xe38bd101, -0xe28009c1, -0xe16d93e1, -0xe0545ba1, -0xdf344dc1,
    -0xde0d5881, -0xdcdf6bc1, -0xdbaa7801, -0xda6e70c1, -0xd92b4ac1, -0xd7e0fc81,
    -0xd68f7ec1, -0xd536cd41, -0xd3d6e5c1, -0xd26fc901, -0xd10179c1, -0xcf8bff41,
    -0xce0f6301, -0xcc8bb241, -0xcb00fdc1, -0xc96f5b01, -0xc7d6e141, -0xc637af41,
    -0xc491e4c1, -0xc2e5a801, -0xc1332401, -0xbf7a8701, -0xbdbc0681, -0xbbf7da01,
    -0xba2e4181, -0xb85f7f81, -0xb68bde01, -0xb4b3a981, -0xb2d73781, -0xb0f6df01,
    -0xaf12ff01, -0xad2bfa81, -0xab423981, -0xa9562981, -0xa7683c01, -0xa578e701,
    -0xa388a681, -0xa197f801, -0x9fa75e81, -0x9db75f01, -0x9bc88201, -0x99db5301,
    -0x97f06001, -0x96083601, -0x94236601, -0x92427f81, -0x90661481, -0x8e8eb481,
    -0x8cbced01, -0x8af14d81, -0x892c5f81, -0x876eab01, -0x85b8b681, -0x840b0301,
    -0x82660c01, -0x80ca4a01,
};

/* Gain tables scaled by 2^16 */
static const int32_t gain_tab2[31] = {
    0x0003ab03, 0x00035d14, 0x0003159d, 0x0002d414, 0x000297fb, 0x000260e0,
    0x00022e57, 0x00020000, 0x0001d582, 0x0001ae8a, 0x00018ace, 0x00016a0a,
    0x00014bfe, 0x00013070, 0x0001172c, 0x00010000, 0x0000eac1, 0x0000d745,
    0x0000c567, 0x0000b505, 0x0000a5ff, 0x00009838, 0x00008b96, 0x00008000,
    0x00007560, 0x00006ba2, 0x000062b4, 0x00005a82, 0x000052ff, 0x00004c1c,
    0x000045cb,
};

/* Joint-stereo related tables, scaled by 2^16 */
static const int32_t matrix_coeffs_fix[8] = {
    0x00000000, 0x00020000, 0x00020000, 0x00020000,
    0x00000000, 0x00000000, 0x00010000, 0x00010000,
};

static const int32_t channel_weights0_fix[8] = {
    0x00000000, 0x00002492, 0x00004925, 0x00006db7,
    0x00009249, 0x0000b6db, 0x0000db6d, 0x00010000,
};

static const int32_t channel_weights1_fix[8] = {
    0x00016a0a, 0x00016830, 0x00016293, 0x00015904,
    0x00014b2b, 0x00013877, 0x00011ff7, 0x00010000,
};

static av_always_inline int32_t fixmul16(int32_t x, int32_t y)
{
    return (int32_t)(((int64_t)x * y) >> 16);
}

static av_always_inline int32_t fixmul31(int32_t x, int32_t y)
{
    return (int32_t)(((int64_t)x * y) >> 31);
}

static av_always_inline int32_t atrac3_rshift_round(int32_t value, int shift)
{
    if (shift <= 0)
        return value;
    if (value >= 0)
        return (value + (1 << (shift - 1))) >> shift;
    return -(((-value) + (1 << (shift - 1))) >> shift);
}

static void atrac3_iqmf_matrixing(int32_t *dst, const int32_t *inlo,
                                  const int32_t *inhi, unsigned int n)
{
    unsigned int i;

    for (i = 0; i < n; i += 2) {
        dst[2 * i + 0] = inlo[i]     + inhi[i];
        dst[2 * i + 1] = inlo[i]     - inhi[i];
        dst[2 * i + 2] = inlo[i + 1] + inhi[i + 1];
        dst[2 * i + 3] = inlo[i + 1] - inhi[i + 1];
    }
}

static void atrac3_iqmf_dewindowing(int32_t *out, const int32_t *in,
                                    const int32_t *win, unsigned int n)
{
    unsigned int i, j;

    for (j = n; j != 0; j--, in += 2, out += 2) {
        int32_t s1 = 0;
        int32_t s2 = 0;

        for (i = 0; i < 48; i += 2) {
            s1 += fixmul31(in[i],     win[i]);
            s2 += fixmul31(in[i + 1], win[i + 1]);
        }

        out[0] = s2;
        out[1] = s1;
    }
}

static void atrac3_iqmf(const int32_t *inlo, const int32_t *inhi,
                        unsigned int n, int32_t *out,
                        int32_t *delay_buf, int32_t *temp)
{
    memcpy(temp, delay_buf, 46 * sizeof(*temp));
    atrac3_iqmf_matrixing(temp + 46, inlo, inhi, n);
    atrac3_iqmf_dewindowing(out, temp, qmf_window, n);
    memcpy(delay_buf, temp + (n << 1), 46 * sizeof(*temp));
}

static void atrac3_imdct_windowing(int32_t *buffer)
{
    int i;

    for (i = 0; i < 128; i++) {
        buffer[i]       = fixmul31(window_lookup[i], buffer[i]);
        buffer[511 - i] = fixmul31(window_lookup[i], buffer[511 - i]);
    }
}

static void atrac3_imlt(ATRAC3FixedContext *q, int32_t *input, int32_t *output,
                        int odd_band)
{
    int i;

    if (odd_band) {
        for (i = 0; i < 128; i++)
            FFSWAP(int32_t, input[i], input[255 - i]);
    }

    q->mdct_ctx.imdct_calc(&q->mdct_ctx, output, input);
    atrac3_imdct_windowing(output);
}

static int decode_bytes(const uint8_t *input, uint8_t *out, int bytes)
{
    int i, off;
    uint32_t c;
    const uint32_t *buf;
    uint32_t *output = (uint32_t *)out;

    off = (intptr_t)input & 3;
    buf = (const uint32_t *)(input - off);
    if (off)
        c = av_be2ne32((0x537F6103U >> (off * 8)) |
                       (0x537F6103U << (32 - (off * 8))));
    else
        c = av_be2ne32(0x537F6103U);

    bytes += 3 + off;
    for (i = 0; i < bytes / 4; i++)
        output[i] = c ^ buf[i];

    return off;
}

static av_cold void atrac3_fixed_init_static_data(void)
{
    VLC_TYPE (*table)[2] = atrac3_vlc_table;
    const uint8_t (*hufftabs)[2] = atrac3_hufftabs;
    int i;

    for (i = 0; i < 24; i++) {
        int32_t s = qmf_48tap_half_fix[i] << 1;
        qmf_window[i] = qmf_window[47 - i] = s;
    }

    for (i = 0; i < 7; i++) {
        spectral_coeff_tab[i].table           = table;
        spectral_coeff_tab[i].table_allocated = 256;
        ff_init_vlc_from_lengths(&spectral_coeff_tab[i], ATRAC3_VLC_BITS,
                                 huff_tab_sizes[i], &hufftabs[0][1], 2,
                                 &hufftabs[0][0], 2, 1, -31,
                                 INIT_VLC_USE_NEW_STATIC, NULL);
        hufftabs += huff_tab_sizes[i];
        table += 256;
    }
}

static void read_quant_spectral_coeffs(GetBitContext *gb, int selector,
                                       int coding_flag, int *mantissas,
                                       int num_codes)
{
    int i, code, huff_symb;

    if (selector == 1)
        num_codes /= 2;

    if (coding_flag != 0) {
        int num_bits = clc_length_tab[selector];

        if (selector > 1) {
            for (i = 0; i < num_codes; i++) {
                code = num_bits ? get_sbits(gb, num_bits) : 0;
                mantissas[i] = code;
            }
        } else {
            for (i = 0; i < num_codes; i++) {
                code = num_bits ? get_bits(gb, num_bits) : 0;
                mantissas[i * 2]     = mantissa_clc_tab[code >> 2];
                mantissas[i * 2 + 1] = mantissa_clc_tab[code & 3];
            }
        }
    } else {
        if (selector != 1) {
            for (i = 0; i < num_codes; i++) {
                mantissas[i] = get_vlc2(gb, spectral_coeff_tab[selector - 1].table,
                                        ATRAC3_VLC_BITS, 1);
            }
        } else {
            for (i = 0; i < num_codes; i++) {
                huff_symb = get_vlc2(gb, spectral_coeff_tab[selector - 1].table,
                                     ATRAC3_VLC_BITS, 1);
                mantissas[i * 2]     = mantissa_vlc_tab[huff_symb * 2];
                mantissas[i * 2 + 1] = mantissa_vlc_tab[huff_symb * 2 + 1];
            }
        }
    }
}

static int decode_spectrum(GetBitContext *gb, int32_t *output)
{
    int num_subbands, coding_mode, i, j, first, last, subband_size;
    int subband_vlc_index[32], sf_index[32];
    int mantissas[128];
    int32_t scale_factor;

    num_subbands = get_bits(gb, 5);
    coding_mode  = get_bits1(gb);

    for (i = 0; i <= num_subbands; i++)
        subband_vlc_index[i] = get_bits(gb, 3);

    for (i = 0; i <= num_subbands; i++) {
        if (subband_vlc_index[i] != 0)
            sf_index[i] = get_bits(gb, 6);
    }

    for (i = 0; i <= num_subbands; i++) {
        first = subband_tab[i];
        last  = subband_tab[i + 1];
        subband_size = last - first;

        if (subband_vlc_index[i] != 0) {
            read_quant_spectral_coeffs(gb, subband_vlc_index[i], coding_mode,
                                       mantissas, subband_size);
            scale_factor = fixmul31(sf_table_fixed[sf_index[i]],
                                    inv_max_quant_fix[subband_vlc_index[i]]);
            scale_factor <<= 2;

            for (j = 0; first < last; first++, j++)
                output[first] = fixmul16(mantissas[j], scale_factor);
        } else {
            memset(output + first, 0, subband_size * sizeof(*output));
        }
    }

    first = subband_tab[i];
    memset(output + first, 0, (SAMPLES_PER_FRAME - first) * sizeof(*output));
    return num_subbands;
}

static int decode_tonal_components(GetBitContext *gb,
                                   TonalComponentFixed *components,
                                   int num_bands)
{
    int i, b, c, m;
    int nb_components, coding_mode_selector, coding_mode;
    int band_flags[4], mantissa[8];
    int component_count = 0;

    nb_components = get_bits(gb, 5);
    if (nb_components == 0)
        return 0;

    coding_mode_selector = get_bits(gb, 2);
    if (coding_mode_selector == 2)
        return AVERROR_INVALIDDATA;

    coding_mode = coding_mode_selector & 1;

    for (i = 0; i < nb_components; i++) {
        int coded_values_per_component, quant_step_index;

        for (b = 0; b <= num_bands; b++)
            band_flags[b] = get_bits1(gb);

        coded_values_per_component = get_bits(gb, 3);
        quant_step_index           = get_bits(gb, 3);
        if (quant_step_index <= 1)
            return AVERROR_INVALIDDATA;

        if (coding_mode_selector == 3)
            coding_mode = get_bits1(gb);

        for (b = 0; b < (num_bands + 1) * 4; b++) {
            int coded_components;

            if (!band_flags[b >> 2])
                continue;

            coded_components = get_bits(gb, 3);
            for (c = 0; c < coded_components; c++) {
                TonalComponentFixed *cmp = &components[component_count];
                int sf_index, coded_values, max_coded_values;
                int32_t scale_factor;

                if (component_count >= 64)
                    return AVERROR_INVALIDDATA;

                sf_index = get_bits(gb, 6);
                cmp->pos = b * 64 + get_bits(gb, 6);

                max_coded_values = SAMPLES_PER_FRAME - cmp->pos;
                coded_values     = FFMIN(max_coded_values, coded_values_per_component + 1);

                scale_factor = fixmul31(sf_table_fixed[sf_index],
                                        inv_max_quant_fix[quant_step_index]);
                scale_factor <<= 2;

                read_quant_spectral_coeffs(gb, quant_step_index, coding_mode,
                                           mantissa, coded_values);

                cmp->num_coefs = coded_values;
                for (m = 0; m < coded_values; m++)
                    cmp->coef[m] = fixmul16(mantissa[m], scale_factor);

                component_count++;
            }
        }
    }

    return component_count;
}

static int decode_gain_control(GetBitContext *gb, GainBlockFixed *block,
                               int num_bands)
{
    int b, j;
    int *level, *loc;
    GainInfoFixed *gain = block->g_block;

    for (b = 0; b <= num_bands; b++) {
        gain[b].num_points = get_bits(gb, 3);
        level = gain[b].lev_code;
        loc   = gain[b].loc_code;

        for (j = 0; j < gain[b].num_points; j++) {
            level[j] = get_bits(gb, 4);
            loc[j]   = get_bits(gb, 5);
            if (j && loc[j] <= loc[j - 1])
                return AVERROR_INVALIDDATA;
        }
    }

    for (; b < 4; b++)
        gain[b].num_points = 0;

    return 0;
}

static void apply_fix_gain(const int32_t *in, const int32_t *prev, int32_t *out,
                           int start, int32_t gain)
{
    int i;

    if (gain == ONE_16) {
        for (i = start; i < 256; i++)
            out[i] = in[i] + prev[i];
    } else {
        for (i = start; i < 256; i++)
            out[i] = fixmul16(in[i], gain) + prev[i];
    }
}

static int apply_variable_gain(const int32_t *in, const int32_t *prev,
                               int32_t *out, int start, int end,
                               int32_t gain1, int32_t gain2, int32_t gain_inc)
{
    int i = start;

    for (; i < end; i++)
        out[i] = fixmul16(fixmul16(in[i], gain1) + prev[i], gain2);

    for (; i < end + 8; i++) {
        out[i] = fixmul16(fixmul16(in[i], gain1) + prev[i], gain2);
        gain2 = fixmul16(gain2, gain_inc);
    }

    return i;
}

static void gain_compensate_and_overlap(const int32_t *in, int32_t *prev,
                                        int32_t *out, GainInfoFixed *gain1,
                                        GainInfoFixed *gain2)
{
    int32_t current_gain, target_gain, gain_inc;
    int cnt, nsample, start_loc;

    current_gain = gain2->num_points ? ((ONE_16 << 4) >> gain2->lev_code[0]) : ONE_16;

    if (!gain1->num_points) {
        apply_fix_gain(in, prev, out, 0, current_gain);
    } else {
        int num_points = gain1->num_points;
        gain1->loc_code[num_points] = 32;
        gain1->lev_code[num_points] = 4;

        nsample = 0;
        for (cnt = 0; cnt < num_points; cnt++) {
            start_loc  = gain1->loc_code[cnt] * 8;
            target_gain = (ONE_16 << 4) >> gain1->lev_code[cnt];
            gain_inc   = gain_tab2[gain1->lev_code[cnt + 1] -
                                   gain1->lev_code[cnt] + 15];
            nsample = apply_variable_gain(in, prev, out, nsample, start_loc,
                                          current_gain, target_gain, gain_inc);
        }
        apply_fix_gain(in, prev, out, nsample, current_gain);
    }

    memcpy(prev, in + 256, 256 * sizeof(*prev));
}

static int add_tonal_components(int32_t *spectrum, int num_components,
                                TonalComponentFixed *components)
{
    int cnt, i, last_pos = -1;

    for (cnt = 0; cnt < num_components; cnt++) {
        TonalComponentFixed *cmp = &components[cnt];
        last_pos = FFMAX(cmp->pos + cmp->num_coefs, last_pos);
        for (i = 0; i < cmp->num_coefs; i++)
            spectrum[cmp->pos + i] += cmp->coef[i];
    }

    return last_pos;
}

static av_always_inline int32_t interpolate_fp16(int32_t x, int32_t y, int s)
{
    return x + ((s * (y - x)) >> 3);
}

static void reverse_matrixing(int32_t *su1, int32_t *su2,
                              int *prev_code, int *curr_code)
{
    int i, band, sample;

    for (i = 0, band = 0; band < 4 * 256; band += 256, i++) {
        int s1 = prev_code[i];
        int s2 = curr_code[i];

        sample = 0;
        if (s1 != s2) {
            int32_t mc1_l = matrix_coeffs_fix[s1 * 2];
            int32_t mc1_r = matrix_coeffs_fix[s1 * 2 + 1];
            int32_t mc2_l = matrix_coeffs_fix[s2 * 2];
            int32_t mc2_r = matrix_coeffs_fix[s2 * 2 + 1];

            for (; sample < 8; sample++) {
                int32_t c1 = su1[band + sample];
                int32_t c2 = su2[band + sample];
                int32_t mix = fixmul16(c1, interpolate_fp16(mc1_l, mc2_l, sample)) +
                              fixmul16(c2, interpolate_fp16(mc1_r, mc2_r, sample));
                su1[band + sample] = mix;
                su2[band + sample] = (c1 << 1) - mix;
            }
        }

        switch (s2) {
        case 0:
            for (; sample < 256; sample++) {
                int32_t c1 = su1[band + sample];
                int32_t c2 = su2[band + sample];
                su1[band + sample] = c2 << 1;
                su2[band + sample] = (c1 - c2) << 1;
            }
            break;
        case 1:
            for (; sample < 256; sample++) {
                int32_t c1 = su1[band + sample];
                int32_t c2 = su2[band + sample];
                su1[band + sample] = (c1 + c2) << 1;
                su2[band + sample] = -(c2 << 1);
            }
            break;
        case 2:
        case 3:
            for (; sample < 256; sample++) {
                int32_t c1 = su1[band + sample];
                int32_t c2 = su2[band + sample];
                su1[band + sample] = c1 + c2;
                su2[band + sample] = c1 - c2;
            }
            break;
        }
    }
}

static void get_channel_weights(int index, int flag, int32_t ch[2])
{
    if (flag) {
        ch[1] = channel_weights0_fix[index & 7];
        ch[0] = channel_weights1_fix[index & 7];
    } else {
        ch[0] = channel_weights0_fix[index & 7];
        ch[1] = channel_weights1_fix[index & 7];
    }
}

static void channel_weighting(int32_t *su1, int32_t *su2, int *delay)
{
    int band, sample;
    int32_t w[2][2];

    if (delay[1] == 7 && delay[3] == 7)
        return;

    get_channel_weights(delay[1], delay[0], w[0]);
    get_channel_weights(delay[3], delay[2], w[1]);

    for (band = 1; band < 4; band++) {
        for (sample = 0; sample < 8; sample++) {
            su1[band * 256 + sample] =
                fixmul16(su1[band * 256 + sample],
                         interpolate_fp16(w[0][0], w[0][1], sample));
            su2[band * 256 + sample] =
                fixmul16(su2[band * 256 + sample],
                         interpolate_fp16(w[1][0], w[1][1], sample));
        }
        for (; sample < 256; sample++) {
            su1[band * 256 + sample] = fixmul16(su1[band * 256 + sample], w[1][0]);
            su2[band * 256 + sample] = fixmul16(su2[band * 256 + sample], w[1][1]);
        }
    }
}

static int decode_channel_sound_unit(ATRAC3FixedContext *q, GetBitContext *gb,
                                     ChannelUnitFixed *snd, int32_t *output,
                                     int channel_num, int coding_mode)
{
    int ret, band, num_subbands, last_tonal, num_bands;
    GainBlockFixed *gain1, *gain2;

    if (coding_mode == JOINT_STEREO && channel_num & 1) {
        if (get_bits(gb, 2) != 3)
            return AVERROR_INVALIDDATA;
    } else {
        if (get_bits(gb, 6) != 0x28)
            return AVERROR_INVALIDDATA;
    }

    snd->bands_coded = get_bits(gb, 2);
    gain1 = &snd->gain_block[snd->gc_blk_switch];
    gain2 = &snd->gain_block[1 - snd->gc_blk_switch];

    ret = decode_gain_control(gb, gain1, snd->bands_coded);
    if (ret < 0)
        return ret;

    ret = decode_tonal_components(gb, snd->components, snd->bands_coded);
    if (ret < 0)
        return ret;
    snd->num_components = ret;

    num_subbands = decode_spectrum(gb, snd->spectrum);
    last_tonal   = add_tonal_components(snd->spectrum, snd->num_components,
                                        snd->components);

    num_bands = (subband_tab[num_subbands] - 1) >> 8;
    if (last_tonal >= 0)
        num_bands = FFMAX((last_tonal + 256) >> 8, num_bands);

    for (band = 0; band < 4; band++) {
        if (band <= num_bands)
            atrac3_imlt(q, &snd->spectrum[band * 256], snd->imdct_buf, band & 1);
        else
            memset(snd->imdct_buf, 0, MDCT_SIZE * sizeof(*snd->imdct_buf));

        gain_compensate_and_overlap(
            snd->imdct_buf,
            &snd->prev_frame[band * 256],
            &output[band * 256],
            &gain2->g_block[band],
            &gain1->g_block[band]);
    }

    snd->gc_blk_switch ^= 1;
    return 0;
}

static int decode_frame(AVCodecContext *avctx, ATRAC3FixedContext *q,
                        const uint8_t *databuf)
{
    int ret, i, ch;

    if (q->coding_mode == JOINT_STEREO) {
        int js_pair, js_block_align;

        js_block_align = (avctx->block_align / avctx->channels) * 2;

        for (ch = 0; ch < avctx->channels; ch += 2) {
            const uint8_t *js_databuf = databuf + (ch / 2) * js_block_align;
            uint8_t *ptr1;

            js_pair = ch / 2;
            init_get_bits(&q->gb, js_databuf, js_block_align * 8);
            ret = decode_channel_sound_unit(q, &q->gb, &q->units[ch],
                                            &q->out_samples[ch * SAMPLES_PER_FRAME],
                                            ch, JOINT_STEREO);
            if (ret < 0)
                return ret;

            if (js_databuf == q->decoded_bytes_buffer) {
                uint8_t *ptr2 = q->decoded_bytes_buffer + js_block_align - 1;
                ptr1 = q->decoded_bytes_buffer;
                for (i = 0; i < js_block_align / 2; i++, ptr1++, ptr2--)
                    FFSWAP(uint8_t, *ptr1, *ptr2);
            } else {
                const uint8_t *ptr2 = js_databuf + js_block_align - 1;
                for (i = 0; i < js_block_align; i++)
                    q->decoded_bytes_buffer[i] = *ptr2--;
            }

            ptr1 = q->decoded_bytes_buffer;
            for (i = 4; *ptr1 == 0xF8; i++, ptr1++) {
                if (i >= js_block_align)
                    return AVERROR_INVALIDDATA;
            }

            ret = init_get_bits8(&q->gb, ptr1,
                                 q->decoded_bytes_buffer + js_block_align - ptr1);
            if (ret < 0)
                return ret;

            memmove(q->weighting_delay[js_pair],
                    &q->weighting_delay[js_pair][2],
                    4 * sizeof(*q->weighting_delay[js_pair]));
            q->weighting_delay[js_pair][4] = get_bits1(&q->gb);
            q->weighting_delay[js_pair][5] = get_bits(&q->gb, 3);

            for (i = 0; i < 4; i++) {
                q->matrix_coeff_index_prev[js_pair][i] =
                    q->matrix_coeff_index_now[js_pair][i];
                q->matrix_coeff_index_now[js_pair][i] =
                    q->matrix_coeff_index_next[js_pair][i];
                q->matrix_coeff_index_next[js_pair][i] =
                    get_bits(&q->gb, 2);
            }

            ret = decode_channel_sound_unit(q, &q->gb, &q->units[ch + 1],
                                            &q->out_samples[(ch + 1) * SAMPLES_PER_FRAME],
                                            ch + 1, JOINT_STEREO);
            if (ret < 0)
                return ret;

            reverse_matrixing(&q->out_samples[ch * SAMPLES_PER_FRAME],
                              &q->out_samples[(ch + 1) * SAMPLES_PER_FRAME],
                              q->matrix_coeff_index_prev[js_pair],
                              q->matrix_coeff_index_now[js_pair]);
            channel_weighting(&q->out_samples[ch * SAMPLES_PER_FRAME],
                              &q->out_samples[(ch + 1) * SAMPLES_PER_FRAME],
                              q->weighting_delay[js_pair]);
        }
    } else {
        for (i = 0; i < avctx->channels; i++) {
            init_get_bits(&q->gb,
                          databuf + i * avctx->block_align / avctx->channels,
                          avctx->block_align * 8 / avctx->channels);
            ret = decode_channel_sound_unit(q, &q->gb, &q->units[i],
                                            &q->out_samples[i * SAMPLES_PER_FRAME],
                                            i, q->coding_mode);
            if (ret < 0)
                return ret;
        }
    }

    for (i = 0; i < avctx->channels; i++) {
        int32_t *p1 = &q->out_samples[i * SAMPLES_PER_FRAME];
        int32_t *p2 = p1 + 256;
        int32_t *p3 = p2 + 256;
        int32_t *p4 = p3 + 256;

        atrac3_iqmf(p1, p2, 256, p1, q->units[i].delay_buf1, q->temp_buf);
        atrac3_iqmf(p4, p3, 256, p3, q->units[i].delay_buf2, q->temp_buf);
        atrac3_iqmf(p1, p3, 512, p1, q->units[i].delay_buf3, q->temp_buf);
    }

    return 0;
}

static av_cold int atrac3_fixed_decode_close(AVCodecContext *avctx)
{
    ATRAC3FixedContext *q = avctx->priv_data;

    av_freep(&q->units);
    av_freep(&q->spectra);
    av_freep(&q->imdct_buf);
    av_freep(&q->prev_frames);
    av_freep(&q->decoded_bytes_buffer);
    av_freep(&q->temp_buf);
    av_freep(&q->out_samples);

    ff_mdct_end(&q->mdct_ctx);
    return 0;
}

static av_cold int atrac3_fixed_decode_init(AVCodecContext *avctx)
{
    static AVOnce init_static_once = AV_ONCE_INIT;
    ATRAC3FixedContext *q = avctx->priv_data;
    const uint8_t *edata_ptr = avctx->extradata;
    int i, js_pair, ret;
    int version, delay, samples_per_frame, frame_factor;

    if (avctx->channels < MIN_CHANNELS || avctx->channels > MAX_CHANNELS)
        return AVERROR(EINVAL);

    if (avctx->extradata_size == 14) {
        bytestream_get_le16(&edata_ptr);
        edata_ptr += 4;
        q->coding_mode = bytestream_get_le16(&edata_ptr);
        bytestream_get_le16(&edata_ptr);
        frame_factor = bytestream_get_le16(&edata_ptr);
        bytestream_get_le16(&edata_ptr);

        samples_per_frame   = SAMPLES_PER_FRAME * avctx->channels;
        version             = 4;
        delay               = 0x88E;
        q->coding_mode      = q->coding_mode ? JOINT_STEREO : SINGLE;
        q->scrambled_stream = 0;

        if (avctx->block_align != 96 * avctx->channels * frame_factor &&
            avctx->block_align != 152 * avctx->channels * frame_factor &&
            avctx->block_align != 192 * avctx->channels * frame_factor)
            return AVERROR_INVALIDDATA;
    } else if (avctx->extradata_size == 12 || avctx->extradata_size == 10) {
        version             = bytestream_get_be32(&edata_ptr);
        samples_per_frame   = bytestream_get_be16(&edata_ptr);
        delay               = bytestream_get_be16(&edata_ptr);
        q->coding_mode      = bytestream_get_be16(&edata_ptr);
        q->scrambled_stream = 1;
    } else {
        return AVERROR(EINVAL);
    }

    if (version != 4 || delay != 0x88E)
        return AVERROR_INVALIDDATA;
    if (samples_per_frame != SAMPLES_PER_FRAME * avctx->channels)
        return AVERROR_INVALIDDATA;
    if (q->coding_mode == JOINT_STEREO && (avctx->channels & 1))
        return AVERROR_INVALIDDATA;
    if (q->coding_mode != JOINT_STEREO && q->coding_mode != SINGLE)
        return AVERROR_INVALIDDATA;
    if (avctx->block_align <= 0 || avctx->block_align > 4096)
        return AVERROR(EINVAL);

    q->decoded_bytes_buffer = av_mallocz(FFALIGN(avctx->block_align, 4) +
                                         AV_INPUT_BUFFER_PADDING_SIZE);
    q->temp_buf = av_mallocz_array(1070, sizeof(*q->temp_buf));
    q->out_samples = av_mallocz_array(avctx->channels * SAMPLES_PER_FRAME,
                                      sizeof(*q->out_samples));
    q->units = av_mallocz_array(avctx->channels, sizeof(*q->units));
    q->spectra = av_mallocz_array(avctx->channels * SAMPLES_PER_FRAME,
                                  sizeof(*q->spectra));
    q->imdct_buf = av_mallocz_array(avctx->channels * MDCT_SIZE,
                                    sizeof(*q->imdct_buf));
    q->prev_frames = av_mallocz_array(avctx->channels * SAMPLES_PER_FRAME,
                                      sizeof(*q->prev_frames));
    if (!q->decoded_bytes_buffer || !q->temp_buf || !q->out_samples ||
        !q->units || !q->spectra || !q->imdct_buf || !q->prev_frames)
        return AVERROR(ENOMEM);

    avctx->sample_fmt = AV_SAMPLE_FMT_S16P;

    if ((ret = ff_mdct_init(&q->mdct_ctx, 9, 1, 1.0 / 32768.0)) < 0)
        return ret;

    for (js_pair = 0; js_pair < MAX_JS_PAIRS; js_pair++) {
        q->weighting_delay[js_pair][0] = 0;
        q->weighting_delay[js_pair][1] = 7;
        q->weighting_delay[js_pair][2] = 0;
        q->weighting_delay[js_pair][3] = 7;
        q->weighting_delay[js_pair][4] = 0;
        q->weighting_delay[js_pair][5] = 7;

        for (i = 0; i < 4; i++) {
            q->matrix_coeff_index_prev[js_pair][i] = 3;
            q->matrix_coeff_index_now[js_pair][i]  = 3;
            q->matrix_coeff_index_next[js_pair][i] = 3;
        }
    }

    for (i = 0; i < avctx->channels; i++) {
        q->units[i].spectrum   = q->spectra + i * SAMPLES_PER_FRAME;
        q->units[i].imdct_buf  = q->imdct_buf + i * MDCT_SIZE;
        q->units[i].prev_frame = q->prev_frames + i * SAMPLES_PER_FRAME;
    }

    ff_thread_once(&init_static_once, atrac3_fixed_init_static_data);
    return 0;
}

static int atrac3_fixed_decode_frame(AVCodecContext *avctx, void *data,
                                     int *got_frame_ptr, AVPacket *avpkt)
{
    ATRAC3FixedContext *q = avctx->priv_data;
    AVFrame *frame = data;
    const uint8_t *databuf = avpkt->data;
    int ret, ch, n;

    if (avpkt->size < avctx->block_align)
        return AVERROR_INVALIDDATA;

    frame->nb_samples = SAMPLES_PER_FRAME;
    if ((ret = ff_get_buffer(avctx, frame, 0)) < 0)
        return ret;

    if (q->scrambled_stream) {
        decode_bytes(avpkt->data, q->decoded_bytes_buffer, avctx->block_align);
        databuf = q->decoded_bytes_buffer;
    }

    ret = decode_frame(avctx, q, databuf);
    if (ret < 0) {
        av_log(avctx, AV_LOG_ERROR, "Frame decoding error\n");
        return ret;
    }

    for (ch = 0; ch < avctx->channels; ch++) {
        int16_t *dst = (int16_t *)frame->extended_data[ch];
        int32_t *src = q->out_samples + ch * SAMPLES_PER_FRAME;

        for (n = 0; n < SAMPLES_PER_FRAME; n++)
            dst[n] = av_clip_int16(atrac3_rshift_round(src[n], 2));
    }

    *got_frame_ptr = 1;
    return avctx->block_align;
}

AVCodec ff_atrac3_decoder = {
    .name             = "atrac3",
    .long_name        = NULL_IF_CONFIG_SMALL("ATRAC3 (Adaptive TRansform Acoustic Coding 3)"),
    .type             = AVMEDIA_TYPE_AUDIO,
    .id               = AV_CODEC_ID_ATRAC3,
    .priv_data_size   = sizeof(ATRAC3FixedContext),
    .init             = atrac3_fixed_decode_init,
    .close            = atrac3_fixed_decode_close,
    .decode           = atrac3_fixed_decode_frame,
    .capabilities     = AV_CODEC_CAP_SUBFRAMES | AV_CODEC_CAP_DR1,
    .sample_fmts      = (const enum AVSampleFormat[]) { AV_SAMPLE_FMT_S16P,
                                                        AV_SAMPLE_FMT_NONE },
    .caps_internal    = FF_CODEC_CAP_INIT_THREADSAFE | FF_CODEC_CAP_INIT_CLEANUP,
};
