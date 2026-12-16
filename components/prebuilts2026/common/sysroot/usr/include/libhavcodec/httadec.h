#ifndef TTADEC_H
#define TTADEC_H

#include <havcodec.h>

int tta_decode_init(AVCodecContext *avctx);
int tta_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);
int tta_decode_end(AVCodecContext *avctx);

#endif /* TTADEC_H */
