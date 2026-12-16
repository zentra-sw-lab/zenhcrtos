#ifndef __hccast_acar_api_h__
#define __hccast_acar_api_h__
#include <hccast_acar.h>

int hccast_acar_avplayer_video_open(int id);
int hccast_acar_avplayer_video_close(int id);
int hccast_acar_avplayer_video_feed(int id, unsigned char *data, unsigned int len,
                                    unsigned int pts, int last_slice,
                                    unsigned int width, unsigned int height);
int hccast_acar_avplayer_audio_open(int id, int sample_rate, int channel, int bitdepth, int period_size);
int hccast_acar_avplayer_audio_close(int id);
int hccast_acar_avplayer_audio_feed(int id, unsigned char *data, unsigned int len);
int hccast_acar_avplayer_mic_open(int sample_rate, int channel, int bitdepth);
int hccast_acar_avplayer_mic_close(void);
int hccast_acar_avplayer_mic_read(unsigned char *buffer, unsigned int max_len);
int hccast_acar_avplayer_audio_pause(int id);
int hccast_acar_avplayer_audio_resume(int id);

int hccast_acar_avplayer_reset(void);

int hccast_acar_event_notify(hccast_acar_event_e evt, hccast_acar_event_args_u *arg);
#endif
