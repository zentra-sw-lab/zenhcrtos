#ifndef G729DEC_H
#define G729DEC_H

#include <havcodec.h>

/**
 * Initialize G729 decoder
 * @param avctx: AVCodecContext for G729 decoder
 * @return 0 on success, negative on error
 */
int g729_decode_init(AVCodecContext *avctx);

/**
 * Decode G729 frame
 * @param avctx: AVCodecContext for G729 decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int g729_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close G729 decoder
 * @param avctx: AVCodecContext for G729 decoder
 * @return 0 on success
 */
int g729_decode_end(AVCodecContext *avctx);

#endif /* G729DEC_H */