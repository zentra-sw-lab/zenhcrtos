#ifndef AC3DEC_COMMON_H
#define AC3DEC_COMMON_H

#include <stdint.h>
#include "havcodec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Shared fixed-point data table */
extern const int end_freq_inv_tab[8];

/* AC3 decoder functions - exported for use by wrappers */
int ac3_decode_init(AVCodecContext *avctx);
int ac3_decode_frame(AVCodecContext *avctx, void *data, int *got_frame_ptr, AVPacket *avpkt);
int ac3_decode_end(AVCodecContext *avctx);

#ifdef __cplusplus
}
#endif

#endif /* AC3DEC_COMMON_H */
