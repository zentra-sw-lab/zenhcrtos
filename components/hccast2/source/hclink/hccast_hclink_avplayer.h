#ifndef __HCCAST_HCLINK_AVPLAYER_H__
#define __HCCAST_HCLINK_AVPLAYER_H__

int hccast_hclink_video_open();
void hccast_hclink_video_close();
int hccast_hclink_video_feed(unsigned char *data, unsigned int len,
                                unsigned long long pts, int last_slice,
                                unsigned int width, unsigned int height);

int hccast_hclink_audio_open();                                
void hccast_hclink_audio_close();
int hccast_hclink_audio_feed(unsigned char *buf, int length, unsigned long long pts);
void hccast_hclink_video_rotate_set(int rotate_en);
void hccast_hclink_video_mode_set(void);
void hccast_hclink_screen_mode_set(hccast_hclink_screen_mode_t *screen_mode);
void hccast_hclink_video_format_set(unsigned int format);
void hccast_hclink_service_type_set(int type);

#endif
