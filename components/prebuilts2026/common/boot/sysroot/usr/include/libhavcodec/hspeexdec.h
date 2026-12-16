#ifndef SPEEXDEC_H
#define SPEEXDEC_H

#include <havcodec.h>

/**
 * Initialize Speex decoder
 * @param avctx: AVCodecContext for Speex decoder
 * @return 0 on success, negative on error
 */
int speex_decode_init(AVCodecContext *avctx);

/**
 * Decode Speex frame
 * @param avctx: AVCodecContext for Speex decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int speex_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close Speex decoder
 * @param avctx: AVCodecContext for Speex decoder
 * @return 0 on success
 */
int speex_decode_end(AVCodecContext *avctx);

#endif /* SPEEXDEC_H */
