/**
* @file
* @brief                hudi cvbsrx interface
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
#include <hudi_cvbsrx.h>
#include "hudi_cvbsrx_inter.h"



static pthread_mutex_t g_hudi_cvbsrx_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_cvbsrx_mutex_lock(void)
{
    pthread_mutex_lock(&g_hudi_cvbsrx_mutex);
    return 0;
}

static int _hudi_cvbsrx_mutex_unlock(void)
{
    pthread_mutex_unlock(&g_hudi_cvbsrx_mutex);
    return 0;
}

int hudi_cvbsrx_open(hudi_handle *handle)
{
    hudi_cvbsrx_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid cvbs rx parameters\n");
        return -1;
    }

    _hudi_cvbsrx_mutex_lock();

    inst = (hudi_cvbsrx_instance_t *)malloc(sizeof(hudi_cvbsrx_instance_t));
    memset(inst, 0, sizeof(hudi_cvbsrx_instance_t));

    inst->fd = open(HUDI_CVBS_RX_DEV, O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open cvbs rx fail\n");
        free(inst);
        _hudi_cvbsrx_mutex_unlock();
        return -1;
    }

    inst->inited = 1;
    * handle = inst;

    _hudi_cvbsrx_mutex_unlock();

    return 0;
}

int hudi_cvbsrx_close(hudi_handle handle)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open cvbs rx\n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    close(inst->fd);
    memset(inst, 0, sizeof(hudi_cvbsrx_instance_t));
    free(inst);

    _hudi_cvbsrx_mutex_unlock();

    return 0;
}

int hudi_cvbsrx_start(hudi_handle handle, tvtype_e type)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_START, type);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_stop(hudi_handle handle)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_STOP);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_stop_mode_set(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_VIDEO_STOP_MODE, value);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_data_path_set(hudi_handle handle, tvdec_video_data_path_e path)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_VIDEO_DATA_PATH, path);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_rotate_mode_set(hudi_handle handle, rotate_type_e type)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_VIDEO_ROTATE_MODE, type);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_mirror_mode_set(hudi_handle handle, mirror_type_e type)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_VIDEO_MIRROR_MODE, type);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_info_get(hudi_handle handle, struct tvdec_video_info *info)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited || !info)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_GET_VIDEO_INFO, info);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_training_start(hudi_handle handle, tvtype_e tvtype)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_TRAINING_START, tvtype);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_training_param_set(hudi_handle handle, struct tvdec_training_params *params)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited || !params)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_TRAINING_PARAMS, params);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_training_result_get(hudi_handle handle, struct tvdec_training_result *res)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited || !res)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_GET_TRAINING_RESULT, res);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_training_dc_offset_set(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_DC_OFFSET, value);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_brightness_set(hudi_handle handle, int value)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_BRIGHTNESS, value);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_display_info_set(hudi_handle handle, struct tvdec_display_info *info)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited || !info)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_DISPLAY_INFO, info);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_display_rect_set(hudi_handle handle, struct vdec_dis_rect *rect)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited || !rect)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_DISPLAY_RECT, rect);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_pbp_mode_set(hudi_handle handle, video_pbp_mode_e mode)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_PBP_MODE, mode);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_multi_screen_set(hudi_handle handle, video_pbp_screen_e screen_mode)
{
    int ret = -1;
    hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
        return ret;
    }

    _hudi_cvbsrx_mutex_lock();

    ret = ioctl(inst->fd, TVDEC_SET_VIDEO_MULTI_SCREEN, screen_mode);

    _hudi_cvbsrx_mutex_unlock();

    return ret;
}

int hudi_cvbsrx_tv_dec_pause(hudi_handle handle)
{
	int ret = -1;
	hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

	if (!inst || !inst->inited) {
		hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
		return ret;
	}

	_hudi_cvbsrx_mutex_lock();

	ret = ioctl(inst->fd, TVDEC_PAUSE);

	_hudi_cvbsrx_mutex_unlock();

	return ret;
}
int hudi_cvbsrx_tv_dec_resume(hudi_handle handle)
{
	int ret = -1;
	hudi_cvbsrx_instance_t *inst = (hudi_cvbsrx_instance_t *)handle;

	if (!inst || !inst->inited) {
		hudi_log(HUDI_LL_ERROR, "Hudi cvbs rx not open \n");
		return ret;
	}
	_hudi_cvbsrx_mutex_lock();

	ret = ioctl(inst->fd, TVDEC_RESUME);

	_hudi_cvbsrx_mutex_unlock();

	return ret;
}
