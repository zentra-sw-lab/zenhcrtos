#ifndef __HUDI_VDEC_INTER_H__
#define __HUDI_VDEC_INTER_H__

#include <hudi_list.h>

#define HUDI_VDEC_DEV   "/dev/viddec"
#define HUDI_VIDSINK_DEV   "/dev/vidsink"

typedef struct
{
    int inited;
    int fd;
} hudi_vdec_instance_t;

typedef struct
{
    int inited;
    int fd;
} hudi_vidsink_instance_t;

#endif
