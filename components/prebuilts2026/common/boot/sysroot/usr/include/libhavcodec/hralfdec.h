#ifndef RALFDEC_H
#define RALFDEC_H

#include <havcodec.h>

int ralf_decode_init(AVCodecContext *avctx);
int ralf_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);
int ralf_decode_end(AVCodecContext *avctx);
int ralf_decode_flush(AVCodecContext *avctx);

#endif /* RALFDEC_H */
