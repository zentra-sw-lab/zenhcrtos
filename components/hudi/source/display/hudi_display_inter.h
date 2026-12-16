#ifndef __HUDI_DISPLAY_INTER_H__
#define __HUDI_DISPLAY_INTER_H__

#define HUDI_DISPLAY_DEV    "/dev/dis"

typedef struct
{
    int inited;
    int fd;
} hudi_display_instance_t;

#endif
