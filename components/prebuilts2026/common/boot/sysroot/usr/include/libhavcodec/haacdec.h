#ifndef AACDEC_H
#define AACDEC_H

#include <havcodec.h>

/**
 * Initialize AAC decoder
 * @param avctx: AVCodecContext for AAC decoder
 * @return 0 on success, negative on error
 */
int aac_decode_init(AVCodecContext *avctx);

/**
 * Decode AAC frame
 * @param avctx: AVCodecContext for AAC decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int aac_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close AAC decoder
 * @param avctx: AVCodecContext for AAC decoder
 * @return 0 on success
 */
int aac_decode_end(AVCodecContext *avctx);

/**
 * Initialize AAC LATM decoder
 * @param avctx: AVCodecContext for AAC LATM decoder
 * @return 0 on success, negative on error
 */
int latm_decode_init(AVCodecContext *avctx);

/**
 * Decode AAC LATM frame
 * @param avctx: AVCodecContext for AAC LATM decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int latm_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

#endif /* AACDEC_H */




