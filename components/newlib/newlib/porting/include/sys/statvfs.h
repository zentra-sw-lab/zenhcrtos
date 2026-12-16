#ifndef _SYS_STATVFS_H
#define _SYS_STATVFS_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Stub statvfs structure for RTOS - filesystem stats not fully supported */
struct statvfs {
    unsigned long  f_bsize;    /* Filesystem block size */
    unsigned long  f_frsize;   /* Fragment size */
    fsblkcnt_t     f_blocks;   /* Size of fs in f_frsize units */
    fsblkcnt_t     f_bfree;    /* Number of free blocks */
    fsblkcnt_t     f_bavail;   /* Number of free blocks for unprivileged users */
    fsfilcnt_t     f_files;    /* Number of inodes */
    fsfilcnt_t     f_ffree;    /* Number of free inodes */
    fsfilcnt_t     f_favail;   /* Number of free inodes for unprivileged users */
    unsigned long  f_fsid;     /* Filesystem ID */
    unsigned long  f_flag;     /* Mount flags */
    unsigned long  f_namemax;  /* Maximum filename length */
};

/* Stub function - returns error for RTOS */
static inline int statvfs(const char *path, struct statvfs *buf) {
    (void)path;
    (void)buf;
    return -1;  /* Not implemented */
}

static inline int fstatvfs(int fd, struct statvfs *buf) {
    (void)fd;
    (void)buf;
    return -1;  /* Not implemented */
}

#ifdef __cplusplus
}
#endif

#endif /* _SYS_STATVFS_H */

