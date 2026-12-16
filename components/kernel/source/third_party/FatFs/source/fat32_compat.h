#ifndef HCRTOS_FAT32_COMPAT_H
#define HCRTOS_FAT32_COMPAT_H

#include <stddef.h>
#include <stdint.h>

struct fat32_compat_info {
	uint64_t fat_lba;
	uint64_t data_lba;
	uint32_t total_sectors;
	uint32_t fat_sectors;
	uint32_t cluster_count;
	uint32_t root_cluster;
	uint16_t bytes_per_sector;
	uint8_t sectors_per_cluster;
	uint8_t fat_count;
};

/* 1: FAT32 layout with FAT12/16 cluster count; 0: other layout; -1: malformed candidate. */
int fat32_compat_probe(const uint8_t *boot, size_t len,
			uint64_t device_sectors, uint64_t volume_lba,
			struct fat32_compat_info *out);

#endif
