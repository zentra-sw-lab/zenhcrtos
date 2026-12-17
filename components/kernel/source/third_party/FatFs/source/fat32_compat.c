#include "fat32_compat.h"

#define FAT16_MAX_CLUSTERS 0xFFF5u

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)le16(p) | (uint32_t)le16(p + 2) << 16;
}

int fat32_compat_probe(const uint8_t *boot, size_t len,
			uint64_t device_sectors, uint64_t volume_lba,
			struct fat32_compat_info *out)
{
	uint64_t total, fat_area, overhead, clusters, fat_entries;
	uint32_t fat_size, root;
	uint16_t sector_size, reserved;
	uint8_t spc, fats;

	if (!boot || !out || len < 512)
		return -1;
	/* These fields describe the FAT12/16 root and FAT layout, not FAT32. */
	if (le16(boot + 17) != 0 || le16(boot + 22) != 0)
		return 0;
	if (boot[510] != 0x55 || boot[511] != 0xaa)
		return -1;
	sector_size = le16(boot + 11);
	spc = boot[13];
	reserved = le16(boot + 14);
	fats = boot[16];
	total = le16(boot + 19);
	if (total == 0)
		total = le32(boot + 32);
	fat_size = le32(boot + 36);
	root = le32(boot + 44);
	if (sector_size != len || spc == 0 || (spc & (spc - 1)) != 0 ||
	    reserved == 0 || (fats != 1 && fats != 2) || total == 0 ||
	    fat_size == 0 || le16(boot + 19) != 0 ||
	    le16(boot + 40) != 0 || le16(boot + 42) != 0 ||
	    volume_lba > device_sectors || total > device_sectors - volume_lba)
		return -1;
	fat_area = (uint64_t)fat_size * fats;
	overhead = (uint64_t)reserved + fat_area;
	if (total <= overhead)
		return -1;
	clusters = (total - overhead) / spc;
	if (clusters == 0 || clusters > FAT16_MAX_CLUSTERS)
		return 0;
	fat_entries = clusters + 2;
	if (fat_entries * 4 > (uint64_t)fat_size * sector_size ||
	    root < 2 || root >= fat_entries)
		return -1;
	out->fat_lba = volume_lba + reserved;
	out->data_lba = volume_lba + overhead;
	out->total_sectors = (uint32_t)total;
	out->fat_sectors = fat_size;
	out->cluster_count = (uint32_t)clusters;
	out->root_cluster = root;
	out->bytes_per_sector = sector_size;
	out->sectors_per_cluster = spc;
	out->fat_count = fats;
	return 1;
}
