#ifndef PCMDEC_H
#define PCMDEC_H

#include <havcodec.h>

/**
 * Initialize PCM decoder
 * @param avctx: AVCodecContext for PCM decoder
 * @return 0 on success, negative on error
 */
int pcm_decode_init(AVCodecContext *avctx);

/**
 * Decode PCM frame
 * @param avctx: AVCodecContext for PCM decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int pcm_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close PCM decoder
 * @param avctx: AVCodecContext for PCM decoder
 * @return 0 on success
 */
int pcm_decode_end(AVCodecContext *avctx);

#endif /* PCMDEC_H */