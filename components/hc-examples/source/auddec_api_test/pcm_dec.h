#ifndef _DECODER_H_H_
#define _DECODER_H_H_
#include <stdint.h>
#include <stdio.h>
#include <hcuapi/dis.h>

void *pcm_decoder_init(int bits, int channels, int samplerate);
int pcm_decode(void *phandle, uint8_t *audio_frame, size_t packet_size);
void pcm_decoder_flush(void *phandle);
void pcm_decoder_destroy(void *phandle);
int pcm_play_task ();

extern void sound_driver_init(int USE_HDMI_OUT, int samplerate, int channels);
extern int sound_driver_deinit(void);
extern int sound_driver_playframe(const void *data, int len);

#endif
