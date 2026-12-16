#ifndef GSMDEC_H
#define GSMDEC_H

#include <havcodec.h>

/**
 * Initialize GSM decoder
 * @param avctx: AVCodecContext for GSM decoder
 * @return 0 on success, negative on error
 */
int gsm_decode_init(AVCodecContext *avctx);

/**
 * Decode GSM frame
 * @param avctx: AVCodecContext for GSM decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int gsm_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close GSM decoder
 * @param avctx: AVCodecContext for GSM decoder
 * @return 0 on success
 */
int gsm_decode_end(AVCodecContext *avctx);

#endif /* GSMDEC_H */