#ifndef __HUDI_VINDVP_INTER_H__
#define __HUDI_VINDVP_INTER_H__

#include "hudi_com.h"
#include "hudi_vindvp.h"

#define HUDI_VIN_DVP_DEV    "/dev/vindvp"
// #define HUDI_VIN_DVP_SWITCH_DEV     "/dev/ms9601a"

typedef struct
{
    int inited;
    int fd;
} hudi_vin_dvp_instance_t;

typedef struct
{
    int inited;
    int fd;
} hudi_vin_dvp_ms9601a_instance_t;

#endif
