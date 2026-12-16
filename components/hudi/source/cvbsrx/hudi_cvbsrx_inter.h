#ifndef __HUDI_CVBS_RX_INTER_H__
#define __HUDI_CVBS_RX_INTER_H__

#include "hudi_com.h"
#include "hudi_list.h"
#include "hudi_cvbsrx.h"

#define HUDI_CVBS_RX_DEV    "/dev/tv_decoder"

typedef struct
{
    int inited;
    int fd;
} hudi_cvbsrx_instance_t;

#endif
