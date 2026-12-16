#ifndef __HCUAPI_SYSDEV_H_
#define __HCUAPI_SYSDEV_H_

#include <hcuapi/iocbase.h>

struct sysdev_timeval {
	long long    tv_sec;         /* seconds */
	long         tv_usec;        /* microseconds */
};

#define SYSDEV_IOCMD_SETTIMEOFDAY		_IOW (SYSDEV_IOCBASE, 0, struct sysdev_timeval)
#define SYSDEV_IOCMD_GETTIMEOFDAY		_IOR (SYSDEV_IOCBASE, 1, struct sysdev_timeval)

#endif /* __HCUAPI_SYSDEV_H_ */

