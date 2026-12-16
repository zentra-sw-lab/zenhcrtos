#ifndef RA288DEC_H
#define RA288DEC_H

#include <havcodec.h>

int ra_288_decode_init(AVCodecContext *avctx);
int ra_288_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);
int ra_288_decode_end(AVCodecContext *avctx);

#endif /* RA288DEC_H */
