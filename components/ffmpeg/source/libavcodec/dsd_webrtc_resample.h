/*
 * DSD decoder 内 WebRTC N:1 重采样（自 libauddsp/resample_webrtc.c 抽取）
 */
#ifndef AVCODEC_DSDDEC_WEBRTC_RESAMPLE_H
#define AVCODEC_DSDDEC_WEBRTC_RESAMPLE_H

#include <stdint.h>
#include "dsd.h"

/* WebRTC 整数比 N:1（2/4/8/16/32） */
#define DSD_WEBRTC_RATIO_2   2
#define DSD_WEBRTC_RATIO_4   4
#define DSD_WEBRTC_RATIO_8   8
#define DSD_WEBRTC_RATIO_16  16
#define DSD_WEBRTC_RATIO_32  32

#define DSD_WEBRTC_REMAIN_MAX  32
#define DSD_WEBRTC_NSTAGES_MAX 5
#define DSD_WEBRTC_FILT_INTS   8

typedef struct DSDWebRtcChan {
    int         remains;
    int16_t     remains_buf[DSD_WEBRTC_REMAIN_MAX];
    int         state[DSD_WEBRTC_NSTAGES_MAX][DSD_WEBRTC_FILT_INTS];
} DSDWebRtcChan;

int dsd_webrtc_ratio_from_rates(int dsd_pcm_rate, int out_rate);

/* 单声道 planar；in 可作 in-place 工作区。返回 0 成功，outsamples 为输出样点数 */
int dsd_webrtc_resample(DSDWebRtcChan *ch, int ratio,
                        int16_t *in, int insamples,
                        int16_t *out, int *outsamples);

/* EOF flush：用 0 补齐 remains 后输出最后一小段 PCM */
int dsd_webrtc_resample_flush(DSDWebRtcChan *ch, int ratio,
                              int16_t *out, int *outsamples);

/* 按降采样比返回增益分子/分母（如 8:1 -> 4/3） */
void dsd_webrtc_gain_for_ratio(int ratio, int *gain_num, int *gain_den);

int dsd_webrtc_resample_interleave(DSDWebRtcChan *ch, int ratio,
                                   int16_t *in, int insamples,
                                   int16_t *dst, int ch_index, int channels,
                                   int gain_num, int gain_den, int *outsamples);

int dsd_webrtc_resample_flush_interleave(DSDWebRtcChan *ch, int ratio,
                                         int16_t *dst, int ch_index, int channels,
                                         int gain_num, int gain_den, int *outsamples);

int dsd_webrtc_scatter_interleave(int16_t *dst, int ch_index, int channels,
                                  int gain_num, int gain_den,
                                  const int16_t *mono, int out_len);

#endif /* AVCODEC_DSDDEC_WEBRTC_RESAMPLE_H */
