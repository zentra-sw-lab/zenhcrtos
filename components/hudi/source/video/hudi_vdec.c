/**
* @file
* @brief                hudi video decoder interface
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

#ifdef __HCRTOS__
#include <kernel/dynload.h>
#endif

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_vdec.h>

#include "hudi_video_inter.h"

static pthread_mutex_t g_hudi_vdec_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_vdec_mutex_lock()
{
    pthread_mutex_lock(&g_hudi_vdec_mutex);

    return 0;
}

static int _hudi_vdec_mutex_unlock()
{
    pthread_mutex_unlock(&g_hudi_vdec_mutex);

    return 0;
}

int hudi_vdec_open(hudi_handle *handle, struct video_config *config)
{
    hudi_vdec_instance_t *inst = NULL;


    if (!handle || !config)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid vdec parameters\n");
        return -1;
    }

#ifdef __HCRTOS__
    if (config->codec_id == HC_AVCODEC_ID_H264)
        dynload_builtin_section(DYNLOAD_SECTION_ID_H264);
#endif

    _hudi_vdec_mutex_lock();

    inst = (hudi_vdec_instance_t *)malloc(sizeof(hudi_vdec_instance_t));
    memset(inst, 0, sizeof(hudi_vdec_instance_t));

    inst->fd = open(HUDI_VDEC_DEV, O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open vdec fail\n");
        free(inst);
        _hudi_vdec_mutex_unlock();
        return -1;
    }

    if (0 != ioctl(inst->fd, VIDDEC_INIT, config))
    {
        hudi_log(HUDI_LL_ERROR, "Init vdec fail\n");
        close(inst->fd);
        free(inst);
        _hudi_vdec_mutex_unlock();
        return -1;
    }
    
    inst->inited = 1;
    *handle = inst;

    _hudi_vdec_mutex_unlock();

    return 0;
}

int hudi_vdec_close(hudi_handle handle, int frame_backup)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    struct vdec_rls_param rls_param = {0, 0};
    int i;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    if (frame_backup)
    {
        ioctl(inst->fd, VIDDEC_RLS, &rls_param);
    }
    close(inst->fd);

    memset(inst, 0, sizeof(hudi_vdec_instance_t));
    free(inst);

    _hudi_vdec_mutex_unlock();

    return 0;
}

int hudi_vdec_start(hudi_handle handle)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    ret = ioctl(inst->fd, VIDDEC_START, 0);

    _hudi_vdec_mutex_unlock();

    return ret;
}

int hudi_vdec_pause(hudi_handle handle)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    ret = ioctl(inst->fd, VIDDEC_PAUSE, 0);

    _hudi_vdec_mutex_unlock();

    return ret;
}

int hudi_vdec_feed(hudi_handle handle, char *data, AvPktHd *pkt)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    unsigned char data_aux[8] = {0};
    float rate = 1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    if (write(inst->fd, (uint8_t *)pkt, sizeof(AvPktHd)) != sizeof(AvPktHd))
    {
        hudi_log(HUDI_LL_ERROR, "Write vpkt fail\n");
        ioctl(inst->fd, VIDDEC_FLUSH, &rate);
        _hudi_vdec_mutex_unlock();
        return -1;
    }
    
    if (write(inst->fd, data, pkt->size) != pkt->size)
    {
        hudi_log(HUDI_LL_ERROR, "Write vframe fail\n");
        ioctl(inst->fd, VIDDEC_FLUSH, &rate);
        _hudi_vdec_mutex_unlock();
        return -1;
    }

    _hudi_vdec_mutex_unlock();

    return 0;
}

int hudi_vdec_stat_get(hudi_handle handle, struct vdec_decore_status *stat)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;

    if (!inst || !inst->inited || !stat)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    if (0 != ioctl(inst->fd, VIDDEC_GET_STATUS, stat))
    {
        hudi_log(HUDI_LL_ERROR, "Get status fail\n");
        _hudi_vdec_mutex_unlock();
        return -1;
    }

    _hudi_vdec_mutex_unlock();

    return 0;
}

int hudi_vdec_pts_get(hudi_handle handle, long long *pts)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    ret = ioctl(inst->fd, VIDDEC_GET_CUR_TIME, pts);

    _hudi_vdec_mutex_unlock();

    return ret;
}

int hudi_vdec_fps_set(hudi_handle handle, unsigned int fps)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    ret = ioctl(inst->fd, VIDDEC_SET_FRAMERATE, fps);

    _hudi_vdec_mutex_unlock();

    return ret;
}

int hudi_vdec_waterline_get(hudi_handle handle, unsigned int *percent)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    unsigned int value = 0;
    int ret = -1;

    if (!inst || !inst->inited || !percent)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    ret = ioctl(inst->fd, GET_AV_BUFFERING_PERCENT, &value);
    *percent = value;

    _hudi_vdec_mutex_unlock();

    return ret;
}

int hudi_vdec_masaic_mode_set(hudi_handle handle, unsigned int mode)
{
    hudi_vdec_instance_t *inst = (hudi_vdec_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "VDEC not open\n");
        return -1;
    }

    _hudi_vdec_mutex_lock();

    ret = ioctl(inst->fd, VIDDEC_SET_SHOW_MASAIC_ON_ERR, mode);

    _hudi_vdec_mutex_unlock();

    return ret;
}
