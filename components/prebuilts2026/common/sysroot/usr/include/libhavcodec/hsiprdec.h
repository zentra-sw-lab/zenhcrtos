#ifndef SIPRDEC_H
#define SIPRDEC_H

#include <havcodec.h>

/**
 * Initialize SIPR decoder
 * @param avctx: AVCodecContext for SIPR decoder
 * @return 0 on success, negative on error
 */
int sipr_decode_init(AVCodecContext *avctx);

/**
 * Decode SIPR frame
 * @param avctx: AVCodecContext for SIPR decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int sipr_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close SIPR decoder
 * @param avctx: AVCodecContext for SIPR decoder
 * @return 0 on success
 */
int sipr_decode_end(AVCodecContext *avctx);

#endif /* SIPRDEC_H */