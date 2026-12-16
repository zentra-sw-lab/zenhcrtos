#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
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
#include "hccast_icar_api.h"

typedef enum
{
    HCCAST_ICAR_TELEPHONE_AUDIO = 0,
    HCCAST_ICAR_NAVIGATION_AUDIO,
    HCCAST_ICAR_MEDIA_AUDIO,
}hccast_icar_audio_type_e;

typedef struct
{
    int sample_rate;
    int channel;
    int bitdepth;
    hudi_handle hdl;
}_hccast_icar_audio_ouput_t;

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
}_hccast_icar_audio_record_t;

static hudi_handle g_vdec_hdl = NULL;
static _hccast_icar_audio_ouput_t g_audio_hdl[3] = {0};
static _hccast_icar_audio_record_t g_audio_record_hdl = {0};
static int g_vdec_started = 0;
static unsigned int g_vfeed_cnt = 0;
static unsigned int g_vfeed_len = 0;
static unsigned int g_afeed_cnt = 0;
static unsigned int g_afeed_len = 0;
static pthread_mutex_t g_icar_video_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_icar_audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_disable_video = 0;
static int g_disable_audio = 0;
static int g_video_first_showed = 0;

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

static int _hccast_icar_rotate_drv_translate(unsigned int rotate)
{
    rotate_type_e drv_rotate_angle = 0;

    switch (rotate)
    {
        case HCCAST_ICAR_SCREEN_ROTATE_0:
            drv_rotate_angle = ROTATE_TYPE_0;
            break;
        case HCCAST_ICAR_SCREEN_ROTATE_90:
            drv_rotate_angle = ROTATE_TYPE_90;
            break;
        case HCCAST_ICAR_SCREEN_ROTATE_180:
            drv_rotate_angle = ROTATE_TYPE_180;
            break;
        case HCCAST_ICAR_SCREEN_ROTATE_270:
            drv_rotate_angle = ROTATE_TYPE_270;
            break;
        default:
            drv_rotate_angle = ROTATE_TYPE_0;
            break;
    }

    return drv_rotate_angle;
}

static int _hccast_icar_screen_flip_drv_translate(unsigned int flip)
{
    mirror_type_e drv_flip = 0;

    switch (flip)
    {
        case HCCAST_ICAR_SCREEN_FLIP_NONE:
            drv_flip = MIRROR_TYPE_NONE;
            break;
        case HCCAST_ICAR_SCREEN_FLIP_LEFTRIGHT:
            drv_flip = MIRROR_TYPE_LEFTRIGHT;
            break;
        case HCCAST_ICAR_SCREEN_FLIP_UPDOWN:
            drv_flip = MIRROR_TYPE_UPDOWN;
            break;
        default:
            drv_flip = MIRROR_TYPE_NONE;
            break;
    }

    return drv_flip;
}

static int _hccast_icar_rotation_info_get(hccast_icar_event_args_u *arg)
{
    arg->rotation.rotate_angle = HCCAST_ICAR_SCREEN_ROTATE_270;
    hccast_icar_event_notify(HCCAST_ICAR_EVT_GET_ROTATION_INFO, arg);
    return 0;
}

static void *_hccast_icar_player_state_timer(void *args)
{
    while (g_vdec_started)
    {
        hccast_log(LL_NOTICE, "[FEED] V(%d:%d) A(%d:%d)\n", g_vfeed_cnt, g_vfeed_len,
                   g_afeed_cnt, g_afeed_len);
        g_vfeed_cnt = 0;
        g_vfeed_len = 0;
        g_afeed_cnt = 0;
        g_afeed_len = 0;

        sleep(2);
    }

    return NULL;
}

int hccast_icar_avplayer_video_disable(int disable)
{
    pthread_mutex_lock(&g_icar_video_mutex);
    hccast_log(LL_NOTICE, "disable_video: %d -> %d\n", g_disable_video, disable);
    g_disable_video = disable;
    pthread_mutex_unlock(&g_icar_video_mutex);
    return 0;
}

int hccast_icar_avplayer_video_open(int id)
{
    struct video_config mvcfg;
    pthread_attr_t thread_attr;
    pthread_t tid;
    int fps = hccast_icar_fps_get();

    pthread_mutex_lock(&g_icar_video_mutex);

    if (g_disable_video)
    {
        hccast_log(LL_NOTICE, "video disabled, skip open\n");
        hccast_icar_inter_screen_take();
        pthread_mutex_unlock(&g_icar_video_mutex);
        return -1;
    }

    memset(&mvcfg, 0, sizeof(struct video_config));
    mvcfg.codec_id = HC_AVCODEC_ID_H264;
    mvcfg.sync_mode = AVSYNC_TYPE_UPDATESTC;
    mvcfg.decode_mode = VDEC_WORK_MODE_KSHM;
    mvcfg.pic_width = 1920;
    mvcfg.pic_height = 1080;
    mvcfg.pixel_aspect_x = 1;
    mvcfg.pixel_aspect_y = 1;
    mvcfg.frame_rate = fps * 1000;
    mvcfg.preview = 0;
    mvcfg.extradata_size = 0;
    mvcfg.quick_mode = 3;
    mvcfg.kshm_size = 0x400000;
    mvcfg.rotate_enable = 1;
    if (0 != hudi_vdec_open(&g_vdec_hdl, &mvcfg))
    {
        g_vdec_hdl = NULL;
        pthread_mutex_unlock(&g_icar_video_mutex);
        return -1;
    }

    hudi_vdec_start(g_vdec_hdl);
    g_vdec_started = 1;
    g_vfeed_cnt = 0;
    g_vfeed_len = 0;
    g_video_first_showed = 0;

    pthread_attr_init(&thread_attr);
    pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &thread_attr, _hccast_icar_player_state_timer, NULL);
    pthread_attr_destroy(&thread_attr);

    pthread_mutex_unlock(&g_icar_video_mutex);

    return 0;
}

int hccast_icar_avplayer_video_close(int id)
{
    pthread_mutex_lock(&g_icar_video_mutex);
    if (g_vdec_hdl)
    {
        hudi_vdec_close(g_vdec_hdl, 0);
        g_vdec_hdl = NULL;
        g_vdec_started = 0;
        hccast_log(LL_ERROR, "icar video close.\n");
    }
    pthread_mutex_unlock(&g_icar_video_mutex);

    return 0;
}

int hccast_icar_avplayer_video_feed(int id, unsigned char *data,
                                    unsigned int len, unsigned int pts,
                                    int last_slice, unsigned int width, unsigned int height)
{
    AvPktHd pkt;
    hccast_icar_event_args_u arg = {0};

    pthread_mutex_lock(&g_icar_video_mutex);

    if (g_vdec_hdl)
    {
        _hccast_icar_rotation_info_get(&arg);

        g_vfeed_cnt ++;
        g_vfeed_len += len;

        pkt.dur = 0;
        pkt.size = len;
        pkt.flag = AV_PACKET_ES_DATA;
        pkt.pts = pts;
        pkt.video_rotate_mode = _hccast_icar_rotate_drv_translate(arg.rotation.rotate_angle);
        pkt.video_mirror_mode = _hccast_icar_screen_flip_drv_translate(arg.rotation.flip_mode);
        hudi_vdec_feed(g_vdec_hdl, data, &pkt);

        if (!g_video_first_showed)
        {
            struct vdec_decore_status stat = {0};
            hudi_vdec_stat_get(g_vdec_hdl, &stat);
            if (stat.frames_decoded > 0)
            {
                g_video_first_showed = 1;
                hccast_icar_event_notify(HCCAST_ICAR_EVT_FIRST_FRAME_SHOWED, NULL);
            }
        }
    }
    pthread_mutex_unlock(&g_icar_video_mutex);
    
    return 0;
}

static int _hccast_icar_avplayer_audio_i2sitx_open(void *priv, int sample_rate, int channel, int bitdepth, int period_size)
{
    struct snd_pcm_params params;
    int fd = -1;
    _hccast_icar_audio_ouput_t *audio_output_hdl = (_hccast_icar_audio_ouput_t *)priv;

    memset(&params, 0, sizeof(params));
    params.format = SND_PCM_FORMAT_S16_LE;
    params.sync_mode = 0;
    params.align = SND_PCM_ALIGN_LEFT;
    params.rate = sample_rate;
    params.channels = channel;
    params.period_size = period_size;
    params.periods = 20;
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

static int _hccast_icar_audio_resume(void)
{
    if (g_audio_hdl[HCCAST_ICAR_MEDIA_AUDIO].hdl || g_audio_hdl[HCCAST_ICAR_TELEPHONE_AUDIO].hdl)
    {
        hccast_icar_inter_audio_take();
        hccast_log(LL_NOTICE, "icar reset audio.\n");
    }

    return 0;
}

int hccast_icar_avplayer_audio_disable(int disable)
{
    pthread_mutex_lock(&g_icar_audio_mutex);
    hccast_log(LL_NOTICE, "disable_audio: %d -> %d\n", g_disable_audio, disable);
    if ((g_disable_audio != disable) && !disable)
    {
        _hccast_icar_audio_resume();
    }

    g_disable_audio = disable;
    pthread_mutex_unlock(&g_icar_audio_mutex);
    return 0;
}

int hccast_icar_avplayer_audio_open(int id, int sample_rate, int channel, int bitdepth, int period_size)
{
    struct snd_pcm_params params;

    pthread_mutex_lock(&g_icar_audio_mutex);
    if (id > ((sizeof(g_audio_hdl) / sizeof(g_audio_hdl[0])) - 1))
    {
        hccast_log(LL_ERROR, "id invaild: %d\n", id);
        pthread_mutex_unlock(&g_icar_audio_mutex);
        return -1;
    }

    hccast_log(LL_NOTICE, "%s %d %d %d %d, index:%d\n", __func__, sample_rate, channel, bitdepth, period_size, id);

    g_audio_hdl[id].sample_rate = sample_rate;
    g_audio_hdl[id].channel = channel;
    g_audio_hdl[id].bitdepth = bitdepth;

    if (_hccast_icar_avplayer_audio_i2sitx_open(&g_audio_hdl[id], sample_rate, channel, bitdepth, period_size) < 0)
    {
        hccast_log(LL_ERROR, "Open audio fail.\n");
        pthread_mutex_unlock(&g_icar_audio_mutex);
        return -1;
    }

    if (id == HCCAST_ICAR_NAVIGATION_AUDIO)
    {
        int mix_volume = 20;
        int volume = 100;
        if (g_audio_hdl[HCCAST_ICAR_MEDIA_AUDIO].hdl)
            hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ICAR_MEDIA_AUDIO].hdl, mix_volume);
        if (g_audio_hdl[HCCAST_ICAR_TELEPHONE_AUDIO].hdl)
            hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ICAR_TELEPHONE_AUDIO].hdl, mix_volume);
        hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ICAR_NAVIGATION_AUDIO].hdl, volume);
    }

    g_afeed_cnt = 0;
    g_afeed_len = 0;
    pthread_mutex_unlock(&g_icar_audio_mutex);

    return 0;
} 

int hccast_icar_avplayer_audio_close(int id)
{
    pthread_mutex_lock(&g_icar_audio_mutex);
    if (g_audio_hdl[id].hdl)
    {
        hudi_snd_i2sitx_close(g_audio_hdl[id].hdl);
        g_audio_hdl[id].hdl = NULL;

        if (id == HCCAST_ICAR_NAVIGATION_AUDIO)
        {
            int mix_volume = 100;
            if (g_audio_hdl[HCCAST_ICAR_MEDIA_AUDIO].hdl)
                hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ICAR_MEDIA_AUDIO].hdl, mix_volume);
            if (g_audio_hdl[HCCAST_ICAR_TELEPHONE_AUDIO].hdl)
                hudi_snd_i2sitx_volume_set(g_audio_hdl[HCCAST_ICAR_TELEPHONE_AUDIO].hdl, mix_volume);
        }
    }
    pthread_mutex_unlock(&g_icar_audio_mutex);

    return 0;
}

int hccast_icar_avplayer_audio_feed(int id, unsigned char *buf, int length, unsigned int pts)
{
    int ret = 0;
    struct snd_xfer xfer = {0};

    pthread_mutex_lock(&g_icar_audio_mutex);
    if (g_audio_hdl[id].hdl == NULL)
    {
        pthread_mutex_unlock(&g_icar_audio_mutex);
        return -1;
    }

    if (g_disable_audio)
    {
        usleep(10 * 1000);
        pthread_mutex_unlock(&g_icar_audio_mutex);
        return -1;
    }

    xfer.data = buf;
    xfer.frames = length / (g_audio_hdl[id].channel * (g_audio_hdl[id].bitdepth / 8));
    xfer.tstamp_ms = pts;

    if (g_audio_hdl[id].hdl)
    {
        ret = hudi_snd_i2sitx_feed(g_audio_hdl[id].hdl, &xfer);
        if (ret < 0)
        {
            pthread_mutex_unlock(&g_icar_audio_mutex);
            return -1; //not continue.
        }
    }

    g_afeed_cnt ++;
    g_afeed_len += length;
    pthread_mutex_unlock(&g_icar_audio_mutex);

    return 0;
}

int hccast_icar_avplayer_audio_delay_get(int id)
{
    snd_pcm_uframes_t delay = 0;

    pthread_mutex_lock(&g_icar_audio_mutex);
    if (g_audio_hdl[id].hdl)
    {
        hudi_snd_i2sitx_delay_get(g_audio_hdl[id].hdl, &delay);
    }

    //printf("delay: %d\n", delay);
    pthread_mutex_unlock(&g_icar_audio_mutex);

    return delay;
}

int hccast_icar_avplayer_audio_record_open(int sample_rate, int channel, int bitdepth, int period_size)
{
    struct snd_pcm_params params = {0};
    unsigned int record_period_size = 48000 * (period_size * 1000 / sample_rate) / 1000;

    if (g_audio_record_hdl.inited)
    {
        hccast_log(LL_ERROR, "Audio Record has inited.\n");
        return -1;
    }

    hccast_log(LL_NOTICE, "%s %d %d %d %d\n", __func__, sample_rate, channel, bitdepth, period_size);
    hccast_icar_event_notify(HCCAST_ICAR_EVT_PHONE_CALL_START, NULL);

    g_audio_record_hdl.record_channel = channel;
    g_audio_record_hdl.record_sample_rate = 48000;
    g_audio_record_hdl.record_period_size = record_period_size;
    g_audio_record_hdl.record_bitdepth = bitdepth;

    g_audio_record_hdl.sample_rate = sample_rate;
    g_audio_record_hdl.channel = channel;
    g_audio_record_hdl.bitdepth = bitdepth;

    params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
    params.format = SND_PCM_FORMAT_S16_LE;
    params.bitdepth = bitdepth;
    params.channels = g_audio_record_hdl.record_channel;
    params.align = SND_PCM_ALIGN_LEFT;
    params.src_rate = g_audio_record_hdl.record_sample_rate;
    params.rate = g_audio_record_hdl.sample_rate;

    if (g_audio_record_hdl.sample_rate != 48000)
    {
        g_audio_record_hdl.resample_hdl = audio_resample_init(&params);
        if (!g_audio_record_hdl.resample_hdl)
        {
            hccast_log(LL_ERROR, "Audio resample init fail.\n");
            return -1;
        }
    }

    params.period_size = record_period_size;
    params.periods = 20;
    params.sync_mode = AVSYNC_TYPE_FREERUN;
    params.pcm_source = SND_PCM_SOURCE_AUDPAD;
    params.src_rate = 0;
    params.rate = g_audio_record_hdl.sample_rate;

    if (hudi_snd_i2si_open(&g_audio_record_hdl.hdl) != 0)
    {
        hccast_log(LL_ERROR, "Open i2si fail\n");
        goto error;
    }

    if (hudi_snd_i2si_start(g_audio_record_hdl.hdl, &params) != 0)
    {
        hccast_log(LL_ERROR, "Start i2si fail\n");
        goto error;
    }

    g_audio_record_hdl.read_buf = malloc(record_period_size * (bitdepth / 8) * g_audio_record_hdl.record_channel);
    if (!g_audio_record_hdl.read_buf)
    {
        goto error;
    }

    hccast_log(LL_NOTICE, "Audio Record open done.\n");
    g_audio_record_hdl.inited = 1;
    return 0;

error:
    if (g_audio_record_hdl.resample_hdl)
    {
        audio_resample_deinit(g_audio_record_hdl.resample_hdl);
        g_audio_record_hdl.resample_hdl = NULL;
    }

    if (g_audio_record_hdl.hdl)
    {
        hudi_snd_i2si_close(g_audio_record_hdl.hdl);
        g_audio_record_hdl.hdl = NULL;
    }

    if (g_audio_record_hdl.read_buf)
    {
        free(g_audio_record_hdl.read_buf);
        g_audio_record_hdl.read_buf = NULL;
    }

    return -1;
}

int hccast_icar_avplayer_audio_record_close()
{
    if (g_audio_record_hdl.inited)
    {
        if (g_audio_record_hdl.read_buf)
        {
            free(g_audio_record_hdl.read_buf);
            g_audio_record_hdl.read_buf = NULL;
        }

        if (g_audio_record_hdl.resample_hdl)
        {
            audio_resample_deinit(g_audio_record_hdl.resample_hdl);
            g_audio_record_hdl.resample_hdl = NULL;
        }

        if (g_audio_record_hdl.hdl)
        {
            hudi_snd_i2si_close(g_audio_record_hdl.hdl);
            g_audio_record_hdl.hdl = NULL;
        }

        g_audio_record_hdl.inited = 0;
    }

    return 0;
}

int hccast_icar_avplayer_audio_record_data(unsigned char *output_buf, int output_buf_len)
{
    struct snd_xfer xfer = {0};
    void *out_tmp_buf = NULL;
    int out_pts;
    int out_frames;
    int out_format, out_access;
    int copy_len;

    if (g_audio_record_hdl.inited)
    {
        int frame_size = g_audio_record_hdl.record_bitdepth / 8 * g_audio_record_hdl.record_channel;
        xfer.data = g_audio_record_hdl.read_buf;
        xfer.frames = g_audio_record_hdl.record_period_size;
        if (hudi_snd_i2si_data_get(g_audio_record_hdl.hdl, &xfer) < 0)
        {
            return -1;
        }

        if (g_audio_record_hdl.sample_rate == 48000)
        {
            copy_len = ((xfer.frames * frame_size) > output_buf_len) ? output_buf_len : (xfer.frames * frame_size);
            memcpy(output_buf, xfer.data, copy_len);
            return 0;
        }

        out_frames = audio_resample(g_audio_record_hdl.resample_hdl, xfer.frames, xfer.data, &out_tmp_buf,
            &out_format, &out_access, xfer.tstamp_ms, &out_pts);
        if (out_frames > 0)
        {
            copy_len = ((out_frames * frame_size) > output_buf_len) ? output_buf_len : (out_frames * frame_size);
			memcpy(output_buf, out_tmp_buf, copy_len);
        }
    }

    return 0;
}
