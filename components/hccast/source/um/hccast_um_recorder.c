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

#ifdef HC_RTOS
#include <um/iumirror_api.h>
#include <um/aumirror_api.h>
#else
#include <hccast/iumirror_api.h>
#include <hccast/aumirror_api.h>
#endif

#include <hccast_com.h>
#include <hccast_log.h>
#include <hccast_av.h>

#include <hccast_um.h>
#include "hccast_um_avplayer.h"
#include "hccast_um_api.h"

extern unsigned int g_hccast_um_type;
extern unsigned int g_hccast_um_vlt;
extern unsigned char g_hccast_um_play_mode;

extern hccast_um_cb g_ium_evt_cb;
extern hccast_um_cb g_aum_evt_cb;

static inline unsigned int hccast_um_recorder_get_tick(void)
{
    unsigned int cur_tick = 0;
    struct timespec time;

    clock_gettime(CLOCK_REALTIME, &time);

    cur_tick = (time.tv_sec * 1000) + (time.tv_nsec / 1000000);

    return cur_tick;
}

static int hccast_umrec_video_open(int um_type)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    g_hccast_um_type = um_type;
    g_hccast_um_vlt = 0;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_VIDEO_OPEN;
    cmd->data.um_type = um_type;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }

    return 0;
}

static void hccast_umrec_video_close()
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_VIDEO_CLOSE;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }

    g_hccast_um_play_mode = UM_PLAY_MODE_NORMAL;
}

static int hccast_umrec_video_feed(unsigned char *data, unsigned int len,
                                   unsigned long long pts, unsigned int rotate, int last_slice,
                                   unsigned int width, unsigned int height, unsigned char play_mode)
{
    unsigned char *ptr = NULL;
    hccast_um_rec_cmd_t *cmd = NULL;

    ptr = (unsigned char *)malloc(len + sizeof(hccast_um_rec_cmd_t));
    if (!ptr)
    {
        printf("video feed alloc fail\n");
        return -1;
    }

    g_hccast_um_vlt = hccast_um_recorder_get_tick();

    if ((0xFF != play_mode) && (play_mode != g_hccast_um_play_mode) && (g_hccast_um_type == HCCAST_UM_TYPE_IUM))
    {
        hccast_log(LL_NOTICE, "Play mode change %.2x\n", play_mode);
        g_hccast_um_play_mode = play_mode;
    }

    cmd = (hccast_um_rec_cmd_t *)ptr;
    cmd->cmd = HCCAST_UM_REC_VIDEO_FEED;
    cmd->data.video_feed.len = len;
    cmd->data.video_feed.pts = pts;
    cmd->data.video_feed.rotate = rotate;
    cmd->data.video_feed.last_slice = last_slice;
    cmd->data.video_feed.width = width;
    cmd->data.video_feed.height = height;
    cmd->data.video_feed.b_airplay = play_mode;

    memcpy(ptr + sizeof(hccast_um_rec_cmd_t), data, len);

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)ptr, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)ptr, NULL);
    }
    else
    {
        free(ptr);
    }

    return 0;
}

static void hccast_umrec_video_rotate(int rotate_en)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_VIDEO_ROTATE;
    cmd->data.video_rotate = rotate_en;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }

    return 0;
}

static int hccast_umrec_audio_open()
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_AUDIO_OPEN;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }

    return 0;
}

static void hccast_umrec_audio_close()
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_AUDIO_CLOSE;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }
}

static int hccast_umrec_audio_feed(int type, unsigned char *buf, int length, unsigned long long pts)
{
    unsigned char *ptr = NULL;
    hccast_um_rec_cmd_t *cmd = NULL;

    ptr = (unsigned char *)malloc(length + sizeof(hccast_um_rec_cmd_t));

    cmd = (hccast_um_rec_cmd_t *)ptr;
    cmd->cmd = HCCAST_UM_REC_AUDIO_FEED;
    cmd->data.audio_feed.type = type;
    cmd->data.audio_feed.len = length;
    cmd->data.audio_feed.pts = pts;

    memcpy(ptr + sizeof(hccast_um_rec_cmd_t), buf, length);

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)ptr, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)ptr, NULL);
    }
    else
    {
        free(ptr);
    }

    return 0;
}

static void hccast_umrec_set_timebase(unsigned int time_ms, unsigned int speed)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_TIMEBASE;
    cmd->data.timebase.time_ms = time_ms;
    cmd->data.timebase.speed = speed;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }

    return 0;
}

static void hccast_umrec_av_reset()
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_AV_RESET;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }
}

static void hccast_umrec_video_pause(int pause)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_VIDEO_PAUSE;
    cmd->data.video_pause = pause;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }
}

static void hccast_umrec_set_video_fps(unsigned int fps)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_VIDEO_FPS;
    cmd->data.video_fps = fps;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }
}

static void hccast_umrec_video_mode(int mode)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_VIDEO_MODE;
    cmd->data.video_mode = mode;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }
}

static void hccast_umrec_screen_mode(aum_screen_mode_t *screen_mode)
{
    hccast_um_rec_cmd_t *cmd = NULL;

    cmd = (hccast_um_rec_cmd_t *)malloc(sizeof(hccast_um_rec_cmd_t));
    memset(cmd, 0, sizeof(hccast_um_rec_cmd_t));

    cmd->cmd = HCCAST_UM_REC_SCR_MODE;
    cmd->data.screen_mode.mode = screen_mode->mode;
    cmd->data.screen_mode.video_width = screen_mode->video_width;
    cmd->data.screen_mode.video_height = screen_mode->video_height;
    cmd->data.screen_mode.screen_width = screen_mode->screen_width;
    cmd->data.screen_mode.screen_height = screen_mode->screen_height;

    if ((HCCAST_UM_TYPE_AUM == g_hccast_um_type) && g_aum_evt_cb)
    {
        g_aum_evt_cb(HCCAST_AUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else if ((HCCAST_UM_TYPE_IUM == g_hccast_um_type) && g_ium_evt_cb)
    {
        g_ium_evt_cb(HCCAST_IUM_EVT_RECORDER_CMD, (void *)cmd, NULL);
    }
    else
    {
        free(cmd);
    }
}

ium_av_func_t ium_rec_func =
{
    ._video_open    = hccast_umrec_video_open,
    ._video_close   = hccast_umrec_video_close,
    ._video_feed    = hccast_umrec_video_feed,
    ._video_rotate  = hccast_umrec_video_rotate,
    ._audio_open    = hccast_umrec_audio_open,
    ._audio_close   = hccast_umrec_audio_close,
    ._audio_feed    = hccast_umrec_audio_feed,
    ._set_timebase  = hccast_umrec_set_timebase,
    ._av_reset      = hccast_umrec_av_reset,
    ._video_pause   = hccast_umrec_video_pause,
    ._set_fps       = hccast_umrec_set_video_fps,
};

aum_av_func_t aum_rec_func =
{
    ._video_open    = hccast_umrec_video_open,
    ._video_close   = hccast_umrec_video_close,
    ._video_feed    = hccast_umrec_video_feed,
    ._video_rotate  = hccast_umrec_video_rotate,
    ._video_mode    = hccast_umrec_video_mode,
    ._screen_mode   = hccast_umrec_screen_mode,
    ._audio_open    = hccast_umrec_audio_open,
    ._audio_close   = hccast_umrec_audio_close,
    ._audio_feed    = hccast_umrec_audio_feed,
};
