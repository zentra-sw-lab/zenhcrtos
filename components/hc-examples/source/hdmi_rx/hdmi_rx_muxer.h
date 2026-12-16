#ifndef __HDMI_RX_MUXER_H
#define __HDMI_RX_MUXER_H

typedef struct mp4_muxer_info {
    char filepath[512];
    int record_time_ms;
} muxer_info;

int terminate_mp4_muxer();
int mp4_mux(muxer_info *muxer_info);

#endif
