#ifndef MACEDEC_H
#define MACEDEC_H

#include <havcodec.h>

int mace_decode_init(AVCodecContext *avctx);
int mace_decode_frame(AVCodecContext *avctx, void *data, int *got_frame_ptr, AVPacket *avpkt);
int mace_decode_end(AVCodecContext *avctx);

#endif /* MACEDEC_H */
