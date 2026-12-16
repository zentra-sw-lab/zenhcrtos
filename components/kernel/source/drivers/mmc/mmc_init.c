#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <generated/br2_autoconf.h>
#include <kernel/module.h>
#include <sys/ioctl.h>
#include <freertos/FreeRTOS.h>
#include <stdio.h>

int get_config_mmc_decrypt_mbr_blk(void)
{
#ifdef CONFIG_MMC_DECRYPT_MBR_BLK
	return CONFIG_MMC_DECRYPT_MBR_BLK;
#else
	return 0;
#endif
}

