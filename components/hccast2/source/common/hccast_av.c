#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdbool.h>
#include <sys/poll.h>
#include <sys/ioctl.h>

#include <hudi/hudi_com.h>
#include <hudi/hudi_snd.h>
#include <hudi/hudi_vdec.h>
#include <hudi/hudi_display.h>

#include <hccast_log.h>
#include <hccast_com.h>
#include <hccast_av.h>

static unsigned int g_audio_sink = AUDSINK_SND_DEVBIT_I2SO;
static unsigned int g_audio_disable = 0;
static unsigned int g_audio_dec_force = 0;

int hccast_com_audsink_get(unsigned int *audsink)
{
    if (!audsink)
    {
        return -1;
    }

    *audsink = g_audio_sink;

    return 0;
}

int hccast_com_audsink_set(unsigned int audsink)
{
    g_audio_sink = audsink;

    return 0;
}

int hccast_com_audio_disable_set(unsigned int disable)
{
    g_audio_disable = disable;
    return 0;
}

int hccast_com_audio_disable_get(unsigned int *disable)
{
    if (!disable)
    {
        return -1;
    }

    *disable = g_audio_disable;

    return 0;
}

int hccast_com_force_auddec_set(unsigned int enable)
{
    g_audio_dec_force = enable;
    return 0;
}

int hccast_com_force_auddec_get(unsigned int *enable)
{
    if (!enable)
    {
        return -1;
    }

    *enable = g_audio_dec_force;

    return 0;
}
