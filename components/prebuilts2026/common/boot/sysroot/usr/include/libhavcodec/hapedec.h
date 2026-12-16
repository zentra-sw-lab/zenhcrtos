#ifndef APEDEC_H
#define APEDEC_H

#include <havcodec.h>

/**
 * Initialize APE decoder
 * @param avctx: AVCodecContext for APE decoder
 * @return 0 on success, negative on error
 */
int ape_decode_init(AVCodecContext *avctx);

/**
 * Decode APE frame
 * @param avctx: AVCodecContext for APE decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int ape_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close APE decoder
 * @param avctx: AVCodecContext for APE decoder
 * @return 0 on success
 */
int ape_decode_end(AVCodecContext *avctx);

#endif /* APEDEC_H */