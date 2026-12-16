#ifndef __HUDI_HDMIRX_INTER_H__
#define __HUDI_HDMIRX_INTER_H__

#include "hudi_com.h"
#include "hudi_list.h"
#include "hudi_hdmirx.h"

#define HUDI_HDMI_RX_DEV    "/dev/hdmi_rx"
#define HUDI_HDMI_RX_SWITCH_DEV     "/dev/ms9601a"

typedef struct
{
    int inited;
    int fd;
} hudi_hdmirx_instance_t;

typedef struct
{
    int inited;
    int fd;
} hudi_hdmirx_ms9601a_instance_t;

#endif
