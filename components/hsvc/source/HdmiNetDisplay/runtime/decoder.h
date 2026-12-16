#ifndef _HSVC_HND_DECODER_H_
#define _HSVC_HND_DECODER_H_

#include <stdint.h>
#include <stdio.h>
#include <hcuapi/dis.h>

void *hsvc_hnd_video_decoder_init(int width, int height, uint8_t *extradata, int size, int type);
int hsvc_hnd_video_decoder_set_show_mosaic_on_err(void *phandle, int enable);
int hsvc_hnd_video_decoder_decode(void *phandle, uint8_t *video_frame, size_t packet_size, int32_t pts);
void hsvc_hnd_video_decoder_flush(void *phandle);
void hsvc_hnd_video_decoder_destroy(void *phandle);

void *hsvc_hnd_pcm_decoder_init(int bits, int channels, int samplerate);
int hsvc_hnd_pcm_decoder_decode(void *phandle, uint8_t *audio_frame, size_t packet_size, int32_t pts);
void hsvc_hnd_pcm_decoder_flush(void *phandle);
void hsvc_hnd_pcm_decoder_destroy(void *phandle);

void hsvc_hnd_set_volume(uint8_t vol);
void hsvc_hnd_set_aspect_mode(dis_mode_e ratio, dis_mode_e dis_mode);
void hsvc_hnd_set_display_win_onoff(bool on);
#endif
