#ifndef TAKDEC_H
#define TAKDEC_H

#include <havcodec.h>

int tak_decode_init(AVCodecContext *avctx);
int tak_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);
int tak_decode_end(AVCodecContext *avctx);

#endif /* TAKDEC_H */
