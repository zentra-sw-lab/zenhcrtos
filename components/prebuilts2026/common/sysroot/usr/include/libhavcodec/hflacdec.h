#ifndef FLACDEC_H
#define FLACDEC_H

#include <havcodec.h>

/**
 * Initialize FLAC decoder
 * @param avctx: AVCodecContext for FLAC decoder
 * @return 0 on success, negative on error
 */
int flac_decode_init(AVCodecContext *avctx);

/**
 * Decode FLAC frame
 * @param avctx: AVCodecContext for FLAC decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int flac_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close FLAC decoder
 * @param avctx: AVCodecContext for FLAC decoder
 * @return 0 on success
 */
int flac_decode_end(AVCodecContext *avctx);

#endif /* FLACDEC_H */