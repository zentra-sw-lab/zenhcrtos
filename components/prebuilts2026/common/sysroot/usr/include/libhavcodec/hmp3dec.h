#ifndef MP3DEC_H
#define MP3DEC_H

#include <havcodec.h>

/**
 * Initialize MP3 decoder
 * @param avctx: AVCodecContext for MP3 decoder
 * @return 0 on success, negative on error
 */
int mp3_decode_init(AVCodecContext *avctx);

/**
 * Decode MP3 frame
 * @param avctx: AVCodecContext for MP3 decoder
 * @param frame: output AVFrame
 * @param got_frame_ptr: pointer to flag indicating if frame was decoded
 * @param avpkt: input AVPacket
 * @return number of bytes consumed, negative on error
 */
int mp3_decode_frame(AVCodecContext *avctx, void *frame, int *got_frame_ptr, AVPacket *avpkt);

/**
 * Close MP3 decoder
 * @param avctx: AVCodecContext for MP3 decoder
 * @return 0 on success
 */
int mp3_decode_end(AVCodecContext *avctx);

/**
 * Flush MP3 decoder
 * @param avctx: AVCodecContext for MP3 decoder
 */
void mp3_decode_flush(AVCodecContext *avctx);

#endif /* MP3DEC_H */