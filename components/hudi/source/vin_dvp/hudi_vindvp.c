/**
* @file
* @brief                hudi vin_dvp interface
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
#include <sys/mman.h>
#include <hudi_log.h>
#include <hudi_vindvp.h>
#include <hudi_vindvp_inter.h>

static pthread_mutex_t g_hudi_vin_dvp_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_vin_dvp_mutex_lock(void)
{
    pthread_mutex_lock(&g_hudi_vin_dvp_mutex);
    return 0;
}

static int _hudi_vin_dvp_mutex_unlock(void)
{
    pthread_mutex_unlock(&g_hudi_vin_dvp_mutex);
    return 0;
}

int hudi_vin_dvp_open(hudi_handle *handle)
{
    hudi_vin_dvp_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid vin_dvp parameters\n");
        return -1;
    }

    _hudi_vin_dvp_mutex_lock();

    inst = (hudi_vin_dvp_instance_t *)malloc(sizeof(hudi_vin_dvp_instance_t));
    memset(inst, 0, sizeof(hudi_vin_dvp_instance_t));

    inst->fd = open(HUDI_VIN_DVP_DEV, O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open vin_dvp fail\n");
        free(inst);
        _hudi_vin_dvp_mutex_unlock();
        return -1;
    }

    inst->inited = 1;
    *handle = inst;

    _hudi_vin_dvp_mutex_unlock();

    return 0;
}

int hudi_vin_dvp_close(hudi_handle handle)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open vin_dvp\n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    close(inst->fd);
    memset(inst, 0, sizeof(hudi_vin_dvp_instance_t));
    free(inst);

    _hudi_vin_dvp_mutex_unlock();

    return 0;
}

int hudi_vin_dvp_start(hudi_handle handle)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_START);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_stop(hudi_handle handle)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_STOP);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_enable(hudi_handle handle)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_ENABLE);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_disable(hudi_handle handle)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_DISABLE);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_video_stop_mode(hudi_handle handle, int stop_mode)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_VIDEO_STOP_MODE, stop_mode);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_video_data_path(hudi_handle handle, vindvp_video_data_path_e path)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_VIDEO_DATA_PATH, path);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_rotate_mode(hudi_handle handle, rotate_type_e type)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_VIDEO_ROTATE_MODE, type);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_mirror_mode(hudi_handle handle, mirror_type_e type)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_VIDEO_MIRROR_MODE, type);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_get_kshm_access(hudi_handle handle, struct kshm_info *video_hld)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_VIDEO_KSHM_ACCESS, video_hld);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_combine_mode(hudi_handle handle, vindvp_combined_mode_e mode)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_COMBINED_MODE, mode);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_combine_region_freeze(hudi_handle handle, combine_region_freeze_cfg_t * arg)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_COMBINED_REGION_FREEZE, arg);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_capture_one_picture(hudi_handle handle, vindvp_combined_capture_mode_e mode)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_CAPTURE_ONE_PICTURE, mode);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_ext_dev_input_port_num(hudi_handle handle, unsigned int port_num)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_EXT_DEV_INPUT_PORT_NUM, port_num);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_display_layer(hudi_handle handle, dis_layer_e layer)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_DISPLAY_LAYRER, layer);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_bg_color(hudi_handle handle, vindvp_bg_color_e bg_color)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_BG_COLOR, bg_color);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_get_video_info(hudi_handle handle, struct vindvp_video_info *info)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited || !info)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_GET_VIDEO_INFO, info);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_mmap(hudi_handle handle, void **addr, unsigned int size)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    void *buf = mmap(0, size, PROT_READ | PROT_WRITE ,MAP_SHARED, inst->fd , 0);    
    *addr = buf;

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_swisp_enable(hudi_handle handle, int enable)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_SWISP_ENABLE, enable);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_yuv_buf_capture_format(hudi_handle handle, vindvp_yuv_buf_capture_format_e format)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_YUV_BUF_CAPTURE_FORMAT, format);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_yuv_buf_capture_rotate_mode(hudi_handle handle, int mode)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_YUV_BUF_CAPTURE_ROTATE_MODE, mode);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_kshm(hudi_handle handle, struct vindvp_to_kshm_setting setting)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_TO_KSHM_SETTING, &setting);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_ext_dev(hudi_handle handle, unsigned int dev_index)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_EXT_DEV, dev_index);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_display_info(hudi_handle handle, struct vindvp_to_display_info *info)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited || !info)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_DISPLAY_INFO, info);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_display_rect(hudi_handle handle, struct vdec_dis_rect *rect)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited || !rect)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_DISPLAY_RECT, rect);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_pbp_mode(hudi_handle handle, video_pbp_mode_e mode)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_PBP_MODE, mode);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}

int hudi_vin_dvp_set_enhance(hudi_handle handle, dvp_enhance_t * arg)
{
    int ret = -1;
    hudi_vin_dvp_instance_t *inst = (hudi_vin_dvp_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Hudi vin_dvp not open \n");
        return ret;
    }

    _hudi_vin_dvp_mutex_lock();

    ret = ioctl(inst->fd, VINDVP_SET_ENHANCE, arg);

    _hudi_vin_dvp_mutex_unlock();

    return ret;
}
