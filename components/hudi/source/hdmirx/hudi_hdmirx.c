/**
* @file
* @brief                hudi hdmirx interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <hudi_log.h>
#include <hudi_hdmirx.h>
#include "hudi_hdmirx_inter.h"



static pthread_mutex_t g_hudi_hdmirx_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_hdmirx_mutex_lock(void)
{
    pthread_mutex_lock(&g_hudi_hdmirx_mutex);
    return 0;
}

static int _hudi_hdmirx_mutex_unlock(void)
{
    pthread_mutex_unlock(&g_hudi_hdmirx_mutex);
    return 0;
}

int hudi_hdmirx_open(hudi_handle *handle)
{
    hudi_hdmirx_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid hdmi rx parameters\n");
        return -1;
    }

    _hudi_hdmirx_mutex_lock();

    inst = (hudi_hdmirx_instance_t *)malloc(sizeof(hudi_hdmirx_instance_t));
    memset(inst, 0, sizeof(hudi_hdmirx_instance_t));

    inst->fd = open(HUDI_HDMI_RX_DEV, O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open hdmi rx fail\n");
        free(inst);
        _hudi_hdmirx_mutex_unlock();
        return -1;
    }

    inst->inited = 1;
    *handle = inst;

    _hudi_hdmirx_mutex_unlock();

    return 0;
}

int hudi_hdmirx_close(hudi_handle handle)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open hdmi rx\n");
        return ret;
    }


    _hudi_hdmirx_mutex_lock();

    close(inst->fd);
    memset(inst, 0, sizeof(hudi_hdmirx_instance_t));
    free(inst);

    _hudi_hdmirx_mutex_unlock();

    return 0;
}

int hudi_hdmirx_start(hudi_handle handle)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_START);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_stop(hudi_handle handle)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_STOP);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_pause(hudi_handle handle)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_PAUSE);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_resume(hudi_handle handle)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_RESUME);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_stop_mode_set(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_VIDEO_STOP_MODE, value);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_video_data_path_set(hudi_handle handle, hdmi_rx_video_data_path_e path)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_VIDEO_DATA_PATH, path);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_audio_data_path_set(hudi_handle handle, hdmi_rx_audio_data_path_e path)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_AUDIO_DATA_PATH, path);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_rotate_mode_set(hudi_handle handle, rotate_type_e type)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_VIDEO_ROTATE_MODE, type);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_mirror_mode_set(hudi_handle handle, mirror_type_e type)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_VIDEO_MIRROR_MODE, type);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_info_get(hudi_handle handle, hdmi_rx_video_info_t *info)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !info)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_GET_VIDEO_INFO, info);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_video_blank_set(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_VIDEO_BLANK, value);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_hdcp_key_set(hudi_handle handle, hdmi_rx_hdcp_key_t *key)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !key)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_HDCP_KEY, key);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_edid_set(hudi_handle handle, hdmi_rx_edid_data_t *data)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !data)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_EDID, data);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_buf_yuv2rgb_onoff(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_BUF_YUV2RGB_ONOFF, value);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_video_enc_quality_set(hudi_handle handle, jpeg_enc_quality_type_e type)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_VIDEO_ENC_QUALITY, type);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_video_enc_quant_set(hudi_handle handle, jpeg_enc_quant_t *quant)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !quant)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_ENC_QUANT, quant);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_enc_framerate_get(hudi_handle handle, uint32_t *rate)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !rate)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_GET_ENC_FRAMERATE, rate);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_display_info_set(hudi_handle handle, hdmi_rx_display_info_t *info)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !info)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_DISPLAY_INFO, info);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_display_rect_set(hudi_handle handle, struct vdec_dis_rect *rect)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited || !rect)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_DISPLAY_RECT, rect);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_pbp_mode_set(hudi_handle handle, video_pbp_mode_e mode)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_PBP_MODE, mode);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_rec_samplerate_set(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_REC_SAMPLERATE, value);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}

int hudi_hdmirx_multi_screen_set(hudi_handle handle, video_pbp_screen_e screen_mode)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_VIDEO_MULTI_SCREEN, screen_mode);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}


int hudi_hdmirx_soc_channel_set(hudi_handle handle, int port)
{
    int ret = -1;
    hudi_hdmirx_instance_t *inst = (hudi_hdmirx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi hdmi rx not open \n");
        return ret;
    }

    _hudi_hdmirx_mutex_lock();

    ret = ioctl(inst->fd, HDMI_RX_SET_PORT, port);

    _hudi_hdmirx_mutex_unlock();

    return ret;
}
