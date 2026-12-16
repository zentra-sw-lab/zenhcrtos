#ifndef __HUDI_HDMI_INTER_H__
#define __HUDI_HDMI_INTER_H__

#define HUDI_HDMI_DEV   "/dev/hdmi"

typedef struct
{
    int inited;
    int fd;
} hudi_hdmi_instance_t;

#endif
