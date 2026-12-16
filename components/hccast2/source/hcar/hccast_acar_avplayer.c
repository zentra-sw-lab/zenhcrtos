#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <stdint.h>
#include <fcntl.h>

#include <hudi/hudi_com.h>
#include <hudi/hudi_vdec.h>
#include <hudi/hudi_audsink.h>
#include <hudi/hudi_snd.h>
#include <hudi/hudi_adec.h>
#include <hudi/hudi_avsync.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_snd_i2si.h>
#include <hudi/hudi_snd_i2sitx.h>

#include <hccast_com.h>
#include <hccast_log.h>
#include <hccast_av.h>
#include "hccast_acar_api.h"

typedef enum
{
    HCCAST_ACAR_MEDIA_AUDIO = 0,
    HCCAST_ACAR_NAVIGATION_AUDIO,
    HCCAST_ACAR_SYSTEM_AUDIO,
}hccast_acar_audio_type_e;

typedef struct
{
    int sample_rate;
    int channel;
    int bitdepth;
    hudi_handle hdl;
    bool is_pause;
}_hccast_acar_audio_ouput_t;

typedef struct
{
    int inited;
    int record_period_size;
    int record_channel;
    int record_sample_rate;
    int record_bitdepth;
    int sample_rate;
    int channel;
    int bitdepth;
    void *resample_hdl;
    void *read_buf;
    hudi_handle hdl;
}_hccast_acar_mic_t;

static hudi_handle g_vdec_hdl = NULL;
static _hccast_acar_audio_ouput_t g_audio_hdl[4] = {0};
static _hccast_acar_mic_t g_mic_hdl = {0};
static hccast_acar_video_focus_mode_e g_take_video = HCCAST_ACAR_AUDIO_FOCUS_PROJECTED;

static pthread_mutex_t g_av_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool g_video_first_showed = false;

__attribute__((weak)) void *audio_resample_init(struct snd_pcm_params *params)
{
    return NULL;
}

__attribute__((weak)) void audio_resample_deinit(void *rescale)
{
    return;
}

__attribute__((weak)) int audio_resample(void * handle, snd_pcm_uframes_t frames, void *in,
    void **out, int *out_format, int *out_access, int pts_in, int *pts_out)
{
    return 0;
}

static int g_vdec_started = 0;
static unsigned int g_vfeed_cnt = 0;
static unsigned int g_vfeed_len = 0;
static unsigned int g_afeed_cnt = 0;
static unsigned int g_afeed_len = 0;


static int _hccast_acar_rotate_drv_translate(unsigned int rotate)
{
    rotate_type_e drv_rotate_angle = 0;

    switch (rotate)
    {
        case HCCAST_ACAR_SCREEN_ROTATE_0:
            drv_rotate_angle = ROTATE_TYPE_0;
            break;
        case HCCAST_ACAR_SCREEN_ROTATE_90:
            drv_rotate_angle = ROTATE_TYPE_90;
            break;
        case HCCAST_ACAR_SCREEN_ROTATE_180:
            drv_rotate_angle = ROTATE_TYPE_180;
            break;
        case HCCAST_ACAR_SCREEN_ROTATE_270:
            drv_rotate_angle = ROTATE_TYPE_270;
            break;
        default:
            drv_rotate_angle = ROTATE_TYPE_0;
            break;
    }

    return drv_rotate_angle;
}

static int _hccast_acar_screen_flip_drv_translate(unsigned int flip)
{
    mirror_type_e drv_flip = 0;

    switch (flip)
    {
        case HCCAST_ACAR_SCREEN_FLIP_NONE:
            drv_flip = MIRROR_TYPE_NONE;
            break;
        case HCCAST_ACAR_SCREEN_FLIP_LEFTRIGHT:
            drv_flip = MIRROR_TYPE_LEFTRIGHT;
            break;
        case HCCAST_ACAR_SCREEN_FLIP_UPDOWN:
            drv_flip = MIRROR_TYPE_UPDOWN;
            break;
        default:
            drv_flip = MIRROR_TYPE_NONE;
            break;
    }

    return drv_flip;
}


static int _hccast_acar_rotation_info_get(hccast_acar_event_args_u *arg)
{
    arg->rotation.rotate_angle = HCCAST_ACAR_SCREEN_ROTATE_270;
    hccast_acar_event_notify(HCCAST_ACAR_EVT_GET_ROTATION_INFO, arg);
    return 0;
}

static void *_hccast_acar_player_state_timer(void *args)
{
    while (g_vdec_started)
    {
        hccast_log(LL_NOTICE, "[ACAR FEED] V(%d:%d) A(%d:%d)\n", g_vfeed_cnt, g_vfeed_len,
                   g_afeed_cnt, g_afeed_len);
        g_vfeed_cnt = 0;
        g_vfeed_len = 0;
        g_afeed_cnt = 0;
        g_afeed_len = 0;

        sleep(2);
    }

    return NULL;
}
static int _hccast_acar_vdec_event_handler(unsigned int event,void *arg, void *user_data)
{
    switch (event)
    {
        case AVEVENT_VIDDEC_FIRST_FRAME_DECODED:
        case AVEVENT_VIDDEC_FIRST_FRAME_SHOWED:
            pthread_mutex_lock(&g_av_mutex);
            if (!g_video_first_showed)
            {
                g_video_first_showed = true;
                hccast_acar_event_notify(HCCAST_ACAR_EVT_START_FIRST_FRAME_DISP, NULL);
            }
            pthread_mutex_unlock(&g_av_mutex);
            break;
        default:
            break;
    }

    return 0;
}

int hccast_acar_avplayer_video_open(int id)
{
    struct video_config mvcfg;
    pthread_attr_t thread_attr;
    pthread_t tid;

    pthread_mutex_lock(&g_av_mutex);
    if (g_vdec_hdl)
    {
        hccast_log(LL_WARNING, "Video decoder already opened\n");
        pthread_mutex_unlock(&g_av_mutex);
        return 0;
    }

    if (g_take_video == HCCAST_ACAR_VIDEO_FOCUS_NATIV)
    {
        hccast_log(LL_WARNING, "UI is NATIVE\n");
        pthread_mutex_unlock(&g_av_mutex);
        return 0;
    }

    memset(&mvcfg, 0, sizeof(struct video_config));
    mvcfg.codec_id = HC_AVCODEC_ID_H264;
    mvcfg.sync_mode = AVSYNC_TYPE_UPDATESTC;
    mvcfg.decode_mode = VDEC_WORK_MODE_KSHM;
    mvcfg.pic_width = 1920;
    mvcfg.pic_height = 1080;
    mvcfg.pixel_aspect_x = 1;
    mvcfg.pixel_aspect_y = 1;
    mvcfg.frame_rate = 60 * 1000;
    mvcfg.preview = 0;
    mvcfg.extradata_size = 0;
    mvcfg.quick_mode = 3;
    mvcfg.kshm_size = 0x400000;
    mvcfg.rotate_enable = 1;

    if (0 != hudi_vdec_open(&g_vdec_hdl, &mvcfg))
    {
        g_vdec_hdl = NULL;
        hccast_log(LL_ERROR, "Failed to open video decoder\n");
        pthread_mutex_unlock(&g_av_mutex);
        return -1;
    }

    hudi_vdec_start(g_vdec_hdl);
    g_vdec_started = 1;
    g_vfeed_cnt = 0;
    g_vfeed_len = 0;
    g_video_first_showed = false;

    hudi_sysnotify_event_register(AVEVENT_VIDDEC_FIRST_FRAME_DECODED, _hccast_acar_vdec_event_handler, NULL);
    hudi_sysnotify_event_register(AVEVENT_VIDDEC_FIRST_FRAME_SHOWED, _hccast_acar_vdec_event_handler, NULL);

    pthread_attr_init(&thread_attr);
    pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &thread_attr, _hccast_acar_player_state_timer, NULL);
    pthread_attr_destroy(&thread_attr);

    hccast_log(LL_NOTICE, "ACAR video player opened successfully\n");
    pthread_mutex_unlock(&g_av_mutex);
    return 0;
}

int hccast_acar_avplayer_video_close(int id)
{
    pthread_mutex_lock(&g_av_mutex);
    if (g_vdec_hdl)
    {
        hudi_sysnotify_event_unregister(AVEVENT_VIDDEC_FIRST_FRAME_DECODED, _hccast_acar_vdec_event_handler, NULL);
        hudi_sysnotify_event_unregister(AVEVENT_VIDDEC_FIRST_FRAME_SHOWED, _hccast_acar_vdec_event_handler, NULL);
        hudi_vdec_close(g_vdec_hdl, 0);
        g_vdec_hdl = NULL;
        g_vdec_started = 0;
        hccast_log(LL_NOTICE, "ACAR video player closed\n");
    }
    pthread_mutex_unlock(&g_av_mutex);
    return 0;
}

int hccast_acar_avplayer_video_feed(int id, unsigned char *data, unsigned int len,
                                    unsigned int pts, int last_slice,
                                    unsigned int width, unsigned int height)
{
    AvPktHd pkt;
    hccast_acar_event_args_u arg = {0};
    _hccast_acar_rotation_info_get(&arg);

    if (g_take_video == HCCAST_ACAR_VIDEO_FOCUS_NATIV)
    {
        return 0;
    }

    if (!g_vdec_hdl)
    {
        hccast_log(LL_ERROR, "Video decoder not initialized\n");
        return -1;
    }

    g_vfeed_cnt++;
    g_vfeed_len += len;

    pkt.dur = 0;
    pkt.flag = AV_PACKET_ES_DATA;
    pkt.size = (uint32_t)len;
    pkt.pts = (int32_t)(pts / 1000);

    pkt.video_rotate_mode = _hccast_acar_rotate_drv_translate(arg.rotation.rotate_angle);
    pkt.video_mirror_mode = _hccast_acar_screen_flip_drv_translate(arg.rotation.flip_mode);

    hudi_vdec_feed(g_vdec_hdl, data, &pkt);

    if (1)
    {
        unsigned char data_aux[8] = {0};
        data_aux[0] = 0x00;
        data_aux[1] = 0x00;
        data_aux[2] = 0x00;
        data_aux[3] = 0x01;
        data_aux[4] = 0x09;
        pkt.size = 5;
        hudi_vdec_feed(g_vdec_hdl, data_aux, &pkt);

        if (!g_video_first_showed)
        {
            struct vdec_decore_status stat;
            if (0 == hudi_vdec_stat_get(g_vdec_hdl, &stat) && stat.frames_decoded > 0)
            {
                g_video_first_showed = true;
                hccast_acar_event_notify(HCCAST_ACAR_EVT_START_FIRST_FRAME_DISP, NULL);
            }
        }
    }

    return 0;
}

static int _hccast_acar_avplayer_audio_i2sitx_open(void *priv, int sample_rate, int channel, int bitdepth, int period_size)
{
    struct snd_pcm_params params;
    int fd = -1;
    _hccast_acar_audio_ouput_t *audio_output_hdl = (_hccast_acar_audio_ouput_t *)priv;

    memset(&params, 0, sizeof(params));
    params.format = SND_PCM_FORMAT_S16_LE;
    params.sync_mode = 0;
    params.align = SND_PCM_ALIGN_LEFT;
    params.rate = sample_rate;
    params.channels = channel;
    params.period_size = period_size;
    params.periods = 60;
    params.bitdepth = bitdepth;
    params.start_threshold = period_size / 2;

    if (0 != hudi_snd_i2sitx_open(&audio_output_hdl->hdl))
    {
        hccast_log(LL_ERROR, "Open i2sitx fail\n");
        return -1;
    }

    if (0 != hudi_snd_i2sitx_start(audio_output_hdl->hdl, &params))
    {
        hudi_snd_i2sitx_close(audio_output_hdl->hdl);
        audio_output_hdl->hdl = NULL;
        hccast_log(LL_ERROR, "Start i2sitx fail\n");
        return -1;
    }

    return 0;
}

int hccast_acar_avplayer_audio_open(int id, int sample_rate, int channel, int bitdepth, int period_size)
{
    struct snd_pcm_params params;

    if (id > ((sizeof(g_audio_hdl) / sizeof(g_audio_hdl[0])) - 1))
    {
        hccast_log(LL_ERROR, "id invaild: %d\n", id);
        return -1;
    }

    hccast_log(LL_NOTICE, "%s %d %d %d %d, index:%d\n", __func__, sample_rate, channel, bitdepth, period_size, id);

    g_audio_hdl[id].sample_rate = sample_rate;
    g_audio_hdl[id].channel = channel;
    g_audio_hdl[id].bitdepth = bitdepth;
    int period_size2 = 1536;

    if (_hccast_acar_avplayer_audio_i2sitx_open(&g_audio_hdl[id], sample_rate, channel, bitdepth, period_size2) < 0)
    {
        hccast_log(LL_ERROR, "Open audio fail.\n");
        return -1;
    }

    if (id == HCCAST_ACAR_NAVIGATION_AUDIO)
    {
        int mix_volume = 20;
        int volume = 100;
        if (g_audio_hdl[HCCAST_ACAR_MEDIA_AUDIO].hdl)
            hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ACAR_MEDIA_AUDIO].hdl, mix_volume);
        hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ACAR_NAVIGATION_AUDIO].hdl, volume);
    }

    g_afeed_cnt = 0;
    g_afeed_len = 0;

    return 0;
}

int hccast_acar_avplayer_audio_close(int id)
{
    if (g_audio_hdl[id].hdl)
    {
        //hudi_snd_i2sitx_close(g_audio_hdl[id].hdl);
        //g_audio_hdl[id].hdl = NULL;

        if (id == HCCAST_ACAR_NAVIGATION_AUDIO)
        {
            int mix_volume = 100;
            if (g_audio_hdl[HCCAST_ACAR_MEDIA_AUDIO].hdl)
                hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ACAR_MEDIA_AUDIO].hdl, mix_volume);
        }
    }

    return 0;
}

int hccast_acar_avplayer_audio_pause(int id)
{
    //if (g_audio_hdl[id].hdl)
    {
        g_audio_hdl[id].is_pause = true;
    }
    return 0;
}

int hccast_acar_avplayer_audio_resume(int id)
{
    //if (g_audio_hdl[id].hdl)
    {
        g_audio_hdl[id].is_pause = false;
    }
    return 0;
}

int hccast_acar_avplayer_reset(void)
{
    for (int i = 0; i < sizeof(g_audio_hdl) / sizeof(g_audio_hdl[0]); i++)
    {
        if (g_audio_hdl[i].hdl)
        {
            g_audio_hdl[i].is_pause = false;
        }
    }
    return 0;
}

int hccast_acar_avplayer_audio_feed(int id, unsigned char *data, unsigned int len)
{
    int ret = 0;
    struct snd_xfer xfer = {0};
    xfer.data = data;
    xfer.frames = len / (g_audio_hdl[id].channel * (g_audio_hdl[id].bitdepth / 8));

    if (g_audio_hdl[id].hdl && !g_audio_hdl[id].is_pause)
    {
        ret = hudi_snd_i2sitx_feed(g_audio_hdl[id].hdl, &xfer);
        if (ret < 0)
        {
            return -1; //not continue.
        }
    }

    g_afeed_cnt ++;
    g_afeed_len += len;

    return 0;
}

int hccast_acar_avplayer_mic_open(int sample_rate, int channel, int bitdepth)
{
    pthread_mutex_lock(&g_av_mutex);
    struct snd_pcm_params params = {0};
    int period_size = (16000 * 20 / 1000) * (16 / 8 * 1);
    unsigned int record_period_size = 48000 * (period_size * 1000 / sample_rate) / 1000;

    if (g_mic_hdl.inited)
    {
        hccast_log(LL_WARNING, "Microphone already opened\n");
        pthread_mutex_unlock(&g_av_mutex);
        return 0;
    }

    hccast_log(LL_NOTICE, "%s %d %d %d %d\n", __func__, sample_rate, channel, bitdepth, record_period_size);

    g_mic_hdl.record_channel = channel;
    g_mic_hdl.record_sample_rate = 48000;
    g_mic_hdl.record_period_size = record_period_size;
    g_mic_hdl.record_bitdepth = bitdepth;

    g_mic_hdl.sample_rate = sample_rate;
    g_mic_hdl.channel = channel;
    g_mic_hdl.bitdepth = bitdepth;

    params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
    params.format = SND_PCM_FORMAT_S16_LE;
    params.bitdepth = bitdepth;
    params.channels = g_mic_hdl.record_channel;
    params.align = SND_PCM_ALIGN_LEFT;
    params.src_rate = g_mic_hdl.record_sample_rate;
    params.rate = g_mic_hdl.sample_rate;

    // Note: For Android Auto, resampling may not be needed as it typically uses 16kHz
    // Keeping the resample logic for compatibility with different sample rates
    if (g_mic_hdl.sample_rate != 48000)
    {
        g_mic_hdl.resample_hdl = audio_resample_init(&params);
        if (!g_mic_hdl.resample_hdl)
        {
            hccast_log(LL_ERROR, "Audio resample init fail.\n");
            pthread_mutex_unlock(&g_av_mutex);
            return -1;
        }
    }

    params.period_size = record_period_size;
    params.periods = 20;
    params.sync_mode = AVSYNC_TYPE_FREERUN;
    params.pcm_source = SND_PCM_SOURCE_AUDPAD;
    params.src_rate = 0;
    params.rate = g_mic_hdl.sample_rate;

    if (hudi_snd_i2si_open(&g_mic_hdl.hdl) != 0)
    {
        hccast_log(LL_ERROR, "Open i2si fail\n");
        goto error;
    }

    if (hudi_snd_i2si_start(g_mic_hdl.hdl, &params) != 0)
    {
        hccast_log(LL_ERROR, "Start i2si fail\n");
        goto error;
    }

    g_mic_hdl.read_buf = malloc(record_period_size * (bitdepth / 8) * g_mic_hdl.record_channel);
    if (!g_mic_hdl.read_buf)
    {
        hccast_log(LL_ERROR, "Failed to allocate mic buffer\n");
        goto error;
    }

    hccast_log(LL_NOTICE, "ACAR microphone opened successfully\n");
    g_mic_hdl.inited = 1;
    pthread_mutex_unlock(&g_av_mutex);
    return 0;

error:
    if (g_mic_hdl.resample_hdl)
    {
        audio_resample_deinit(g_mic_hdl.resample_hdl);
        g_mic_hdl.resample_hdl = NULL;
    }

    if (g_mic_hdl.hdl)
    {
        hudi_snd_i2si_close(g_mic_hdl.hdl);
        g_mic_hdl.hdl = NULL;
    }

    if (g_mic_hdl.read_buf)
    {
        free(g_mic_hdl.read_buf);
        g_mic_hdl.read_buf = NULL;
    }

    pthread_mutex_unlock(&g_av_mutex);
    return -1;
}

int hccast_acar_avplayer_mic_close(void)
{
    pthread_mutex_lock(&g_av_mutex);

    if (g_mic_hdl.inited)
    {
        if (g_mic_hdl.read_buf)
        {
            free(g_mic_hdl.read_buf);
            g_mic_hdl.read_buf = NULL;
        }

        if (g_mic_hdl.resample_hdl)
        {
            audio_resample_deinit(g_mic_hdl.resample_hdl);
            g_mic_hdl.resample_hdl = NULL;
        }

        if (g_mic_hdl.hdl)
        {
            hudi_snd_i2si_close(g_mic_hdl.hdl);
            g_mic_hdl.hdl = NULL;
        }

        g_mic_hdl.inited = 0;
        hccast_log(LL_NOTICE, "ACAR microphone closed\n");
    }

    pthread_mutex_unlock(&g_av_mutex);
    return 0;
}

int hccast_acar_avplayer_mic_read(unsigned char *buffer, unsigned int max_len)
{
    struct snd_xfer xfer = {0};
    void *out_tmp_buf = NULL;
    int out_pts;
    int out_frames;
    int out_format, out_access;
    int copy_len;
    int ret = 0;

    pthread_mutex_lock(&g_av_mutex);

    if (!g_mic_hdl.inited)
    {
        hccast_log(LL_ERROR, "Microphone not initialized\n");
        pthread_mutex_unlock(&g_av_mutex);
        return -1;
    }

    if (!buffer || max_len <= 0)
    {
        hccast_log(LL_ERROR, "Invalid buffer parameters\n");
        pthread_mutex_unlock(&g_av_mutex);
        return -1;
    }

    int frame_size = g_mic_hdl.record_bitdepth / 8 * g_mic_hdl.record_channel;
    xfer.data = g_mic_hdl.read_buf;
    xfer.frames = g_mic_hdl.record_period_size;

    ret = hudi_snd_i2si_data_get(g_mic_hdl.hdl, &xfer);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "Microphone read failed (%d)\n", ret);
        pthread_mutex_unlock(&g_av_mutex);
        return -1;
    }

    // Calculate actual data size from I2SI read
    int raw_data_size = xfer.frames * frame_size;

    // Log RAW I2SI data amplitude (before resampling)
    static int log_count = 0;
    if (log_count < 5)
    {
        int16_t *samples = (int16_t *)xfer.data;
        int max_val = 0;
        for (int i = 0; i < xfer.frames && i < 100; i++)
        {
            if (abs(samples[i]) > max_val)
                max_val = abs(samples[i]);
        }
        hccast_log(LL_NOTICE, "[MIC DEBUG RAW] frames=%d, size=%d, max_amplitude=%d\n", 
                   xfer.frames, raw_data_size, max_val);
        log_count++;
    }

    // If sample rate is 48000, no resampling needed
    if (g_mic_hdl.sample_rate == 48000)
    {
        copy_len = ((xfer.frames * frame_size) > max_len) ? max_len : (xfer.frames * frame_size);
        memcpy(buffer, xfer.data, copy_len);
        ret = copy_len;
    }
    else
    {
        // Resample from 48000 to target sample rate
        out_frames = audio_resample(g_mic_hdl.resample_hdl, xfer.frames, xfer.data, &out_tmp_buf,
            &out_format, &out_access, xfer.tstamp_ms, &out_pts);

        if (out_frames > 0)
        {
            copy_len = ((out_frames * frame_size) > max_len) ? max_len : (out_frames * frame_size);
            memcpy(buffer, out_tmp_buf, copy_len);
            ret = copy_len;
        }
    }

    pthread_mutex_unlock(&g_av_mutex);
    return ret;
}

int hccast_acar_avplayer_take_video_set(hccast_acar_video_focus_mode_e mode)
{
    g_take_video = mode;
    return 0;
}

hccast_acar_video_focus_mode_e hccast_acar_avplayer_take_video_get(void)
{
    return g_take_video;
}
