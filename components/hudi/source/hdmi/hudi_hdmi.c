/**
* @file
* @brief                hudi hdmi interface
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

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_list.h>
#include <hudi_hdmi.h>

#include "hudi_hdmi_inter.h"

static pthread_mutex_t g_hudi_hdmi_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_hdmi_mutex_lock()
{
    pthread_mutex_lock(&g_hudi_hdmi_mutex);

    return 0;
}

static int _hudi_hdmi_mutex_unlock()
{
    pthread_mutex_unlock(&g_hudi_hdmi_mutex);

    return 0;
}

int hudi_hdmi_open(hudi_handle *handle)
{
    hudi_hdmi_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid hdmi parameters\n");
        return -1;
    }

    _hudi_hdmi_mutex_lock();

    inst = (hudi_hdmi_instance_t *)malloc(sizeof(hudi_hdmi_instance_t));
    memset(inst, 0, sizeof(hudi_hdmi_instance_t));

    inst->fd = open(HUDI_HDMI_DEV, O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open hdmi fail\n");
        free(inst);
        _hudi_hdmi_mutex_unlock();
        return -1;
    }

    inst->inited = 1;
    *handle = inst;

    _hudi_hdmi_mutex_unlock();

    return 0;
}

int hudi_hdmi_close(hudi_handle handle)
{
    hudi_hdmi_instance_t *inst = (hudi_hdmi_instance_t *)handle;
    int i;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "HDMI not open\n");
        return -1;
    }

    _hudi_hdmi_mutex_lock();
    
    close(inst->fd);

    memset(inst, 0, sizeof(hudi_hdmi_instance_t));
    free(inst);

    _hudi_hdmi_mutex_unlock();

    return 0;
}

int hudi_hdmi_edid_tvsys_get(hudi_handle handle, tvsys_e *tvsys_info)
{
    hudi_hdmi_instance_t *inst = (hudi_hdmi_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "HDMI not open\n");
        return -1;
    }

    if (!tvsys_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid Hdmi parameters\n");
        return -1;
    }

    _hudi_hdmi_mutex_lock();

    ret = ioctl(inst->fd, HDMI_TX_GET_EDID_TVSYS, tvsys_info);

    _hudi_hdmi_mutex_unlock();

    return ret;
}

int hudi_hdmi_edid_info_get(hudi_handle handle, hdmi_edidinfo_t *edid_info)
{
    hudi_hdmi_instance_t *inst = (hudi_hdmi_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "HDMI not open\n");
        return -1;
    }

    if (!edid_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid hdmi parameters\n");
        return -1;
    }

    _hudi_hdmi_mutex_lock();

    ret = ioctl(inst->fd, HDMI_TX_GET_EDIDINFO, edid_info);

    _hudi_hdmi_mutex_unlock();

    return ret;
}
