#ifndef __HCCAST_ICAR_API_H__
#define __HCCAST_ICAR_API_H__
#include <hccast_icar.h>

int hccast_icar_avplayer_video_open(int id);
int hccast_icar_avplayer_video_close(int id);
int hccast_icar_avplayer_video_disable(int disable);
int hccast_icar_avplayer_video_feed(int id, unsigned char *data,
                                    unsigned int len, unsigned int pts,
                                    int last_slice, unsigned int width, unsigned int height);
int hccast_icar_avplayer_audio_open(int id, int sample_rate, int channel, int bitdepth, int mix_priority);
int hccast_icar_avplayer_audio_close(int id);
int hccast_icar_avplayer_audio_disable(int disable);
int hccast_icar_avplayer_audio_feed(int id, unsigned char *buf, int length, unsigned int pts);
int hccast_icar_avplayer_audio_delay_get(int id);
int hccast_icar_avplayer_audio_record_open(int sample_rate, int channel, int bitdepth, int period_size);
int hccast_icar_avplayer_audio_record_close(void);
int hccast_icar_avplayer_audio_record_data(unsigned char *output_buf, int output_buf_len);

int hccast_icar_aac_frame_decode(void *handle, void *input, int input_len, void *output, int output_len);
int hccast_icar_aac_decoder_init(void **handle, void *extradata, int extradata_size);
int hccast_icar_aac_decoder_deinit(void *handle);
int hccast_icar_opus_frame_decode(void *handle, void *input, int input_len, void *output, int output_len);
int hccast_icar_opus_decoder_init(void **handle, int sample_rate, int channels);
int hccast_icar_opus_decoder_deinit(void *handle);
int hccast_icar_opus_frame_encode(void *handle, void *input, int input_len, void *output, int output_len);
int hccast_icar_opus_encoder_init(void **handle, int sample_rate, int channels);
int hccast_icar_opus_encoder_deinit(void *handle);

int hccast_icar_event_notify(hccast_icar_event_e evt, hccast_icar_event_args_u *arg);
int hccast_icar_fps_get(void);
int hccast_icar_inter_screen_take(void);
int hccast_icar_inter_audio_take(void);

#endif
