#ifndef __HUDI_ADEC_INTER_H__
#define __HUDI_ADEC_INTER_H__

#include <hudi_snd.h>
#include <hudi_adec.h>

#define HUDI_ADEC_DEV           "/dev/auddec"
#define HUDI_SND_I2SO_DEV       "/dev/sndC0i2so"
#define HUDI_SND_I2SI_DEV       "/dev/sndC0i2si"
#define HUDI_SND_SPO_DEV        "/dev/sndC0spo"
#define HUDI_ASINK_DEV          "/dev/audsink"
#define HUDI_SND_KSHM           "/dev/kshmdev"
#define HUDI_SND_I2SITX_DEV     "/dev/i2sitx"

typedef struct
{
    hudi_adec_cb notifier;
    int inited;
    int fd;
} hudi_adec_instance_t;

typedef struct
{
    hudi_snd_cb notifier;
    int inited;
    int started;
    int fd_i2so;
    int fd_spo;
    int i2so_feeded;
    int fd_kshm;
    struct kshm_info aud_hdl;
} hudi_snd_instance_t;

typedef struct
{
    int inited;
    int started;
    int fd_i2si;
} hudi_snd_i2si_instance_t;

typedef struct
{
    int inited;
    int started;
    int fd_i2sitx;
} hudi_snd_i2sitx_instance_t;

static inline int hudi_snd_silence_detect_ioctl(int fd, unsigned int onoff,
    unsigned int duration_ms)
{
    struct snd_silence_detect silence_cfg = { 0 };

    silence_cfg.onoff = onoff;
    silence_cfg.duration_ms = duration_ms;

    return ioctl(fd, SND_IOCTL_SET_SILENCE_DETECT_ONOFF, &silence_cfg);
}
#endif
