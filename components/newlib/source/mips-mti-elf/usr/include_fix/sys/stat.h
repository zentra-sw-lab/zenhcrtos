#ifndef _ADAPT_SYS_STAT_H
#define _ADAPT_SYS_STAT_H

#ifdef __cplusplus
extern "C" {
#endif

int chattr(const char *path, char *attr);
int lsattr(const char *path, int *attr);

/* Include the original sys/stat.h */
#include_next <sys/stat.h>

/* UTIME_OMIT and UTIME_NOW for utimensat() - defined in POSIX.1-2008 */
#ifndef UTIME_NOW
#define UTIME_NOW  ((1l << 30) - 1l)
#endif

#ifndef UTIME_OMIT
#define UTIME_OMIT ((1l << 30) - 2l)
#endif

/* lstat adapt for HCRTOS - treat as stat since symlinks may not be fully supported */
int lstat(const char *__restrict __path, struct stat *__restrict __buf);

#ifdef __cplusplus
}
#endif

#endif
