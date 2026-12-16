/**
* @file
* @brief                hudi i2sitx interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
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
#include <sys/poll.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_snd_i2sitx.h>

#include "hudi_audio_inter.h"

int hudi_snd_i2sitx_open(hudi_handle *handle)
{
    hudi_snd_i2sitx_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid adec parameters\n");
        return -1;
    }

    inst = (hudi_snd_i2sitx_instance_t *)malloc(sizeof(hudi_snd_i2sitx_instance_t));
    memset(inst, 0, sizeof(hudi_snd_i2sitx_instance_t));
    inst->fd_i2sitx = -1;

    inst->fd_i2sitx = open(HUDI_SND_I2SITX_DEV, O_RDWR);
    if (inst->fd_i2sitx < 0)
    {
        free(inst);
        hudi_log(HUDI_LL_ERROR, "Open %s fail\n", HUDI_SND_I2SITX_DEV);
        return -1;
    }

    inst->inited = 1;
    *handle = inst;

    return 0;
}

int hudi_snd_i2sitx_close(hudi_handle handle)
{
    hudi_snd_i2sitx_instance_t *inst = (hudi_snd_i2sitx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "I2SITX not open\n");
        return -1;
    }

    if (inst->fd_i2sitx >= 0)
    {
        close(inst->fd_i2sitx);
    }

    memset(inst, 0, sizeof(hudi_snd_i2sitx_instance_t));
    free(inst);

    return 0;
}

int hudi_snd_i2sitx_start(hudi_handle handle, struct snd_pcm_params *config)
{
    hudi_snd_i2sitx_instance_t *inst = (hudi_snd_i2sitx_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "I2SITX not open\n");
        return -1;
    }

    if (inst->started)
    {
        hudi_log(HUDI_LL_ERROR, "I2SITX already started\n");
        return -1;
    }

    if (inst->fd_i2sitx >= 0)
    {
        if (0 != ioctl(inst->fd_i2sitx, SND_IOCTL_HW_PARAMS, config))
        {
            hudi_log(HUDI_LL_ERROR, "I2SITX start fail\n");
            return -1;
        }
    }

    inst->started = 1;

    return 0;
}

int hudi_snd_i2sitx_feed(hudi_handle handle, struct snd_xfer *pkt)
{
    hudi_snd_i2sitx_instance_t *inst = (hudi_snd_i2sitx_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited || !inst->started)
    {
        hudi_log(HUDI_LL_ERROR, "I2SITX not start\n");
        return -1;
    }

    if (inst->fd_i2sitx >= 0)
    {
        ret = ioctl(inst->fd_i2sitx, SND_IOCTL_XFER, pkt);
    }

    return ret;
}

int hudi_snd_i2sitx_volume_set(hudi_handle handle, unsigned char volume)
{
    hudi_snd_i2sitx_instance_t *inst = (hudi_snd_i2sitx_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "I2SITX not open\n");
        return -1;
    }

    if (inst->fd_i2sitx >= 0)
    {
        ret = ioctl(inst->fd_i2sitx, SND_IOCTL_SET_VOLUME, &volume);
    }

    return ret;
}

int hudi_snd_i2sitx_delay_get(hudi_handle handle, int *delay)
{
    hudi_snd_i2sitx_instance_t *inst = (hudi_snd_i2sitx_instance_t *)handle;
    int ret = -1;

    if (!inst || !inst->inited || !delay)
    {
        hudi_log(HUDI_LL_ERROR, "I2SITX not open\n");
        return -1;
    }

    if (inst->fd_i2sitx >= 0)
    {
        ret = ioctl(inst->fd_i2sitx, SND_IOCTL_DELAY, delay);
    }

    return ret;
}
