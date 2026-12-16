#ifndef RA_144DEC_H
#define RA_144DEC_H

#include <havcodec.h>

int ra_144_decode_init(AVCodecContext *avctx);
int ra_144_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);
int ra_144_decode_end(AVCodecContext *avctx);

#endif /* RA_144DEC_H */
