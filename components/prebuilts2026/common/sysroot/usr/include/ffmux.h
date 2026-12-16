#ifndef FFMUX_H
#define FFMUX_H

#include <stdint.h>

enum codecid {
    CODEC_ID_NONE = 0,
    CODEC_ID_PCM,
    CODEC_ID_AAC_LC,
    CODEC_ID_AAC_ELD,
    CODEC_ID_H264,
    CODEC_ID_MJPEG,
};

typedef enum ffmux_stream_type {
    FFMUX_STREAM_VIDEO = 0,
    FFMUX_STREAM_AUDIO = 1,
} ffmux_stream_type;

typedef struct ffmux_config {
    enum codecid audio_codec_id;
    enum codecid video_codec_id;
    const char *out_filename;
    int width;
    int height;
    int audio_frame_size;
    int audio_samplerate;
    int audio_channels;
    int audio_buffer_size;
    int video_buffer_size;
    int fragmented_mp4;
    int video_fps;
    int fragment_duration_ms;
    int fragment_size;
} ffmux_config;

typedef struct ffmux_packet {
    ffmux_stream_type type;
    const void *data;
    int size;
    unsigned int pts_ms;
} ffmux_packet;

typedef struct ffmux_status {
    int running;
    int header_written;
    uint64_t audio_packets;
    uint64_t video_packets;
    uint64_t audio_bytes;
    uint64_t video_bytes;
    uint64_t video_dropped;
    uint64_t audio_dropped;
    uint32_t audio_buffer_size;
    uint32_t audio_buffer_used;
    uint32_t video_buffer_size;
    uint32_t video_buffer_used;
} ffmux_status;

typedef struct ffmux_handle ffmux_handle;

int  ffmux_open(const ffmux_config *config, ffmux_handle **out_handle);
int  ffmux_set_video_fps(ffmux_handle *handle, int video_fps);
int  ffmux_close(ffmux_handle *handle);
int  ffmux_write_packet(ffmux_handle *handle, const ffmux_packet *packet);
int  ffmux_get_status(ffmux_handle *handle, ffmux_status *status);

#endif
