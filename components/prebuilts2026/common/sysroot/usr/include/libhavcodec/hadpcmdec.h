#ifndef AVCODEC_ADPCM_H
#define AVCODEC_ADPCM_H

#include <stdint.h>

typedef struct ADPCMChannelStatus {
    int predictor;
    int16_t step_index;
    int step;
    /* for encoding */
    int prev_sample;

    /* MS version */
    int sample1;
    int sample2;
    int coeff1;
    int coeff2;
    int idelta;
} ADPCMChannelStatus;

int16_t hc_adpcm_argo_expand_nibble(ADPCMChannelStatus *cs, int nibble, int shift, int flag);

typedef struct ADPCMDecodeContext {
    ADPCMChannelStatus status[14];
    int vqa_version;                /**< VQA version. Used for ADPCM_IMA_WS */
    int has_status;                 /**< Status flag. Reset to 0 after a flush. */
} ADPCMDecodeContext;

#endif /* AVCODEC_ADPCM_H */