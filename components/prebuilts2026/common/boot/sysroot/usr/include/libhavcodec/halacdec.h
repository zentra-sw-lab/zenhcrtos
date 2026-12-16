#ifndef ALACDEC_H
#define ALACDEC_H

#include <havcodec.h>

/**
 * Initialize ALAC decoder
 * @param avctx: AVCodecContext for ALAC decoder
 * @return 0 on success, negative on error
 */
int alac_decode_init(AVCodecContext *avctx);

/**
 * Decode ALAC frame
 * @param avctx: AVCodecContext for ALAC decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int alac_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close ALAC decoder
 * @param avctx: AVCodecContext for ALAC decoder
 * @return 0 on success
 */
int alac_decode_end(AVCodecContext *avctx);

#endif /* ALACDEC_H */