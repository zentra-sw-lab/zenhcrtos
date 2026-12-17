#include "player.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <hudi/hudi_com.h>
#include <hudi/hudi_vdec.h>
#include <hudi/hudi_avsync.h>
#include <hcuapi/snd.h>

#define CTXSCREEN_AUDIO_DEVICE "/dev/sndC0i2so"
#define CTXSCREEN_PCM_FRAME_BYTES 4u

/* Each decoder has one feeding thread. Only the video handle is also read by
 * the console for hardware counters. Video seeds the STC while audio is free-running. */
static pthread_mutex_t video_lock = PTHREAD_MUTEX_INITIALIZER;
static hudi_handle video, clock_handle;
static pthread_mutex_t audio_lock = PTHREAD_MUTEX_INITIALIZER;
static int audio_fd = -1;
static bool clock_seeded;

struct av_stats {
    uint64_t session_id;
    uint64_t video_frames, video_bytes;
    uint64_t audio_frames, audio_bytes, audio_written, audio_silent;
    unsigned audio_peak;
};

static pthread_mutex_t stats_lock = PTHREAD_MUTEX_INITIALIZER;
static struct av_stats received;
static uint64_t active_session;

void ctxscreen_player_event(const ctxscreen_event_t *event)
{
    if (event->type != CTXSCREEN_EVENT_PHASE_CHANGED) return;

    pthread_mutex_lock(&stats_lock);
    active_session = event->value == CTXSCREEN_RECEIVING ? event->session_id : 0;
    pthread_mutex_unlock(&stats_lock);
}

static void count_received(uint64_t id, uint32_t bytes)
{
    pthread_mutex_lock(&stats_lock);
    if (received.session_id != id)
        received = (struct av_stats){.session_id = id};
    received.video_frames++;
    received.video_bytes += bytes;
    pthread_mutex_unlock(&stats_lock);
}

static void count_audio(uint64_t id, const ctxscreen_frame_t *frame, bool written)
{
    unsigned peak = 0;
    if (!(frame->flags & CTXSCREEN_AV_SILENT)) {
        for (uint32_t i = 0; i + 1 < frame->bytes; i += 2) {
            int sample = (int16_t)((unsigned)frame->data[i] | (unsigned)frame->data[i + 1] << 8);
            unsigned level = sample < 0 ? -sample : sample;
            if (level > peak) peak = level;
        }
    }
    pthread_mutex_lock(&stats_lock);
    if (received.session_id != id)
        received = (struct av_stats){.session_id = id};
    received.audio_frames++;
    received.audio_bytes += frame->bytes;
    received.audio_written += written;
    received.audio_silent += peak == 0;
    if (peak > received.audio_peak) received.audio_peak = peak;
    pthread_mutex_unlock(&stats_lock);
}

static void *stats_worker(void *arg)
{
    (void)arg;
    for (;;) {
        sleep(1);
        struct av_stats counts = {0};
        pthread_mutex_lock(&stats_lock);
        uint64_t session_id = active_session;
        if (session_id && received.session_id == session_id) {
            counts = received;
            received = (struct av_stats){.session_id = session_id};
        }
        pthread_mutex_unlock(&stats_lock);
        if (!session_id) continue;

        printf("[CTX] V(%llu:%llu) A(%llu:%llu)\n",
               (unsigned long long)counts.video_frames, (unsigned long long)counts.video_bytes,
			   (unsigned long long)counts.audio_frames, (unsigned long long)counts.audio_bytes);
    }
    return NULL;
}

void ctxscreen_player_start_stats(void)
{
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 32768);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int err = pthread_create(&thread, &attr, stats_worker, NULL);
    pthread_attr_destroy(&attr);
    if (err) printf("[CTX] AV RX stats thread error=%d\n", err);
}

static int video_open(void *user, uint64_t id, const ctxscreen_video_format_t *fmt)
{
    (void)user;
    struct video_config cfg = {0};
    cfg.codec_id = HC_AVCODEC_ID_H264;
    cfg.sync_mode = AVSYNC_TYPE_FREERUN;
    cfg.decode_mode = VDEC_WORK_MODE_KSHM;
    cfg.quick_mode = 3;
    cfg.pic_width = 1920;
    cfg.pic_height = 1080;
    cfg.frame_rate = 60 * 1000;
    cfg.pixel_aspect_x = 1;
	cfg.pixel_aspect_y = 1;
    cfg.kshm_size = 0x400000;
    pthread_mutex_lock(&video_lock);
    int err = hudi_vdec_open(&video, &cfg);
    if (!err) err = hudi_vdec_start(video);
    if (!err) err = hudi_avsync_open(&clock_handle);
    if (err && video) { hudi_vdec_close(video, 0); video = NULL; }
    clock_seeded = false;
    pthread_mutex_unlock(&video_lock);
    printf("[CTX] H264 session=%llu %ux%u %u fps open=%d\n", (unsigned long long)id,
           fmt->width, fmt->height, (unsigned)fmt->fps, err);
    return err ? CTXSCREEN_AV_RETRY : 0;
}

static int video_feed(void *user, uint64_t id, const ctxscreen_frame_t *frame)
{
    static char delimiter[] = {0, 0, 0, 1, 9};
    (void)user;
    count_received(id, frame->bytes);
    bool valid = !!(frame->flags & CTXSCREEN_AV_PTS_VALID);
    AvPktHd pkt = { .pts = valid ? (int64_t)frame->pts_ms : -1,
                    .size = frame->bytes, .flag = AV_PACKET_ES_DATA };
    if (!clock_seeded && valid) {
        clock_seeded = hudi_avsync_stc_set(clock_handle, (uint32_t)frame->pts_ms) == 0;
    }
    int err = hudi_vdec_feed(video, (char *)frame->data, &pkt);
    if (!err) {
        pkt.size = sizeof(delimiter);
        err = hudi_vdec_feed(video, delimiter, &pkt);
    }
    if (err) {
        printf("[CTX] video write failed: session=%llu seq=%u rc=%d; waiting for keyframe to reopen\n",
               (unsigned long long)id, (unsigned)frame->sequence, err);
        return CTXSCREEN_AV_RETRY;
    }
    return 0;
}

static void video_close(void *user, uint64_t id)
{
    (void)user;
    (void)id;
    pthread_mutex_lock(&video_lock);
    if (video) hudi_vdec_close(video, 0);
    if (clock_handle) hudi_avsync_close(clock_handle);
    video = clock_handle = NULL;
    pthread_mutex_unlock(&video_lock);
}

static int read_volume(int fd, unsigned char *volume)
{
    /* The A3100 driver both writes the volume and returns it from ioctl. */
    return ioctl(fd, SND_IOCTL_GET_VOLUME, volume) < 0 ? EIO : 0;
}

static int set_volume(int fd, unsigned char volume)
{
    if (ioctl(fd, SND_IOCTL_SET_VOLUME, &volume) < 0 ||
        ioctl(fd, SND_IOCTL_SET_MUTE, volume == 0) < 0)
        return EIO;
    return 0;
}

static void close_pcm(int fd)
{
    ioctl(fd, SND_IOCTL_DROP, 0);
    ioctl(fd, SND_IOCTL_HW_FREE, 0);
    close(fd);
}

static int open_pcm(const ctxscreen_audio_format_t *fmt, int *out)
{
    struct snd_pcm_params cfg = {
        .access = SND_PCM_ACCESS_RW_INTERLEAVED,
        .format = SND_PCM_FORMAT_S16_LE,
        .sync_mode = AVSYNC_TYPE_FREERUN,
        .rate = fmt->sample_rate,
        .channels = fmt->channels,
        .bitdepth = fmt->bits_per_sample,
        .period_size = 3072,
        .periods = 40,
        .start_threshold = 2,
        .audio_flush_thres = 200,
        .auto_audio_master = 1,
        .pcm_source = SND_PCM_SOURCE_AUDPAD
    };
    int fd = open(CTXSCREEN_AUDIO_DEVICE, O_RDWR | O_NONBLOCK);
    if (fd < 0) return errno;
    if (ioctl(fd, SND_IOCTL_HW_PARAMS, &cfg) < 0) {
        int err = errno;
        close(fd);
        return err;
    }
    if (ioctl(fd, SND_IOCTL_START, 0) < 0) {
        int err = errno;
        close_pcm(fd);
        return err;
    }

    unsigned char volume;
    int err = read_volume(fd, &volume);
    if (!err) err = set_volume(fd, volume);
    if (err) printf("[CTX] I2SO volume apply failed: error=%d\n", err);
    else printf("[CTX] I2SO volume=%u%% mute=%d\n", (unsigned)volume, volume == 0);
    *out = fd;
    return 0;
}

static int write_pcm(int fd, const void *data, size_t bytes, uint32_t pts)
{
    struct snd_xfer xfer = {
        .data = (void *)data,
        .frames = bytes / CTXSCREEN_PCM_FRAME_BYTES,
        .tstamp_ms = pts
    };
    /* Allow up to 40 ms for FIFO space. The receiver retries the output if
     * the sink stays blocked, so a failing device cannot hold the session. */
    int err = EIO;
    for (unsigned i = 0; i < 20; ++i) {
        if (ioctl(fd, SND_IOCTL_XFER, &xfer) >= 0) return 0;
        if (errno) err = errno;
        usleep(2000);
    }
    return err;
}

static int audio_open(void *user, uint64_t id, const ctxscreen_audio_format_t *fmt)
{
    (void)user;
    pthread_mutex_lock(&audio_lock);
    int err = open_pcm(fmt, &audio_fd);
    pthread_mutex_unlock(&audio_lock);
    printf("[CTX] PCM direct output=I2SO session=%llu %u Hz %u ch %u bit open=%d\n",
           (unsigned long long)id, (unsigned)fmt->sample_rate, fmt->channels,
           fmt->bits_per_sample, err);
    return err ? CTXSCREEN_AV_RETRY : 0;
}

static int audio_feed(void *user, uint64_t id, const ctxscreen_frame_t *frame)
{
    static const int16_t silence[960];
    (void)user;
    bool valid = !!(frame->flags & CTXSCREEN_AV_PTS_VALID);
    const void *data = frame->flags & CTXSCREEN_AV_SILENT ? (const void *)silence : frame->data;
    uint32_t pts = valid ? (uint32_t)frame->pts_ms : UINT32_MAX;
    pthread_mutex_lock(&audio_lock);
    int err = write_pcm(audio_fd, data, frame->bytes, pts);
    pthread_mutex_unlock(&audio_lock);
    count_audio(id, frame, !err);
    if (err) {
        printf("[CTX] I2SO write failed: session=%llu seq=%u error=%d; reopening output\n",
               (unsigned long long)id, (unsigned)frame->sequence, err);
        return CTXSCREEN_AV_RETRY;
    }
    return 0;
}

static void audio_close(void *user, uint64_t id)
{
    (void)user;
    (void)id;
    pthread_mutex_lock(&audio_lock);
    if (audio_fd >= 0) close_pcm(audio_fd);
    audio_fd = -1;
    pthread_mutex_unlock(&audio_lock);
}

int ctxscreen_player_volume(int requested)
{
    unsigned char volume = 0;
    pthread_mutex_lock(&audio_lock);
    int fd = audio_fd >= 0 ? audio_fd : open(CTXSCREEN_AUDIO_DEVICE, O_RDWR | O_NONBLOCK);
    int err = fd < 0 ? errno : 0;
    if (!err && requested >= 0) err = set_volume(fd, (unsigned char)requested);
    if (!err) err = read_volume(fd, &volume);
    if (fd >= 0 && fd != audio_fd) close(fd);
    pthread_mutex_unlock(&audio_lock);
    if (err) printf("[CTX] I2SO volume %s failed: error=%d\n", requested < 0 ? "read" : "set", err);
    else printf("[CTX] I2SO volume=%u%%\n", (unsigned)volume);
    return err;
}

int ctxscreen_player_tone(void)
{
    const ctxscreen_audio_format_t fmt = {48000, 2, 16};
    int16_t samples[480 * 2];
    for (unsigned i = 0; i < 480; ++i) {
        /* 1 kHz triangle wave, approximately -21 dBFS. */
        unsigned phase = i % 48;
        int level = (int)(phase < 24 ? phase : 48 - phase) * 256 - 3072;
        samples[2 * i] = samples[2 * i + 1] = (int16_t)level;
    }

    pthread_mutex_lock(&audio_lock);
    int fd = -1;
    int err = audio_fd >= 0 ? EBUSY : open_pcm(&fmt, &fd);
    unsigned packets = 0;
    if (!err) {
        for (; packets < 100; ++packets) {
            err = write_pcm(fd, samples, sizeof(samples), UINT32_MAX);
            if (err) break;
            usleep(10000);
        }
        if (!err) usleep(100000);
        close_pcm(fd);
    }
    pthread_mutex_unlock(&audio_lock);
    printf("[CTX] I2SO tone: written=%u/100 error=%d\n", packets, err);
    return err;
}

void ctxscreen_player_status(void)
{
    struct vdec_decore_status stat = {0};
    pthread_mutex_lock(&video_lock);
    if (video && !hudi_vdec_stat_get(video, &stat))
        printf("[CTX] hardware decoded=%u\n", (unsigned)stat.frames_decoded);
    pthread_mutex_unlock(&video_lock);
    ctxscreen_player_volume(-1);
    pthread_mutex_lock(&audio_lock);
    if (audio_fd >= 0) {
        snd_pcm_uframes_t delay = 0;
        int err = ioctl(audio_fd, SND_IOCTL_DELAY, &delay);
        if (err >= 0) printf("[CTX] I2SO queued_frames=%lu\n", (unsigned long)delay);
    }
    pthread_mutex_unlock(&audio_lock);
}

const ctxscreen_av_callbacks_t ctxscreen_player = {
    .video_open = video_open,
	.video_feed = video_feed,
	.video_close = video_close,
    .audio_open = audio_open,
	.audio_feed = audio_feed,
	.audio_close = audio_close
};
