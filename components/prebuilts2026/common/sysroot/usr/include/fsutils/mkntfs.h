/****************************************************************************
 * fsutils/mkntfs.h - Make an NTFS file system on a block device
 ****************************************************************************/

#ifndef __FSUTILS_MKNTFS_H
#define __FSUTILS_MKNTFS_H

#include <stdint.h>
#include <stdbool.h>

#define MKNTFS_DEFAULT_CLUSTER_SIZE  0
#define MKNTFS_DEFAULT_SECTOR_SIZE   0
#define MKNTFS_DEFAULT_NSECTORS      0

#define NTFS_FORMAT_INITIALIZER \
{ \
  MKNTFS_DEFAULT_CLUSTER_SIZE, \
  MKNTFS_DEFAULT_SECTOR_SIZE, \
  MKNTFS_DEFAULT_NSECTORS, \
  true, \
  { 0 } \
}

struct ntfs_format_s {
	long cluster_size;      /* Cluster size in bytes, 0 = auto */
	long sector_size;       /* Sector size in bytes, 0 = auto */
	uint32_t nf_nsectors;   /* Number of sectors to use, 0 = all */
	bool nf_quick_format;   /* true: quick format, false: full zero fill */
	char nf_label[128];     /* Volume label, empty for none */
};

int mkntfs(const char *pathname, struct ntfs_format_s *fmt);

#endif /* __FSUTILS_MKNTFS_H */
