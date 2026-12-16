#include <stdint.h>            
#include <unistd.h>
#include <stdio.h>             
#include <stdlib.h>            
#include <string.h>            
#include <stdbool.h>            
#include <getopt.h>            
#include <fcntl.h>             
#include <sys/ioctl.h>
#include <linux/types.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_flash.h>
#include "hudi_flash_inter.h"
                               
#ifdef __HCRTOS__
#include <uapi/mtd/mtd-abi.h>
#include <hcuapi/spidev.h>
#include <kernel/lib/console.h>
#else
#include <mtd/mtd-abi.h>
#include <linux/spi/spidev.h>
#endif

static int fdlock = -1;

static int __hudi_flash_local_lock(void)
{
#ifdef __HCRTOS__
	fdlock = open("/dev/sf_prodect", O_RDWR);
	if (fdlock < 0) {
		fdlock = open("/dev/sf_protect", O_RDWR);
		if (fdlock < 0) {
			perror("Open lock");
			return -1;
		}
	}
#else
	fdlock = open("/sys/devices/platform/soc/1882e000.spi/protect", O_RDWR);
	if (fdlock < 0) {
		perror("Open lock");
		return -1;
	}

	if (write(fdlock, "lock", 4) <= 0) {
		perror("Write lock");
		close(fdlock);
		return -1;
	}
#endif

	return 0;
}

static int hudi_flash_local_lock(void)
{
	int ret = 0;
	hudi_flash_lock();
	ret = __hudi_flash_local_lock();
	hudi_flash_unlock();
	return ret;
}

static int hudi_flash_local_unlock(void)
{
#ifdef __HCRTOS__
#else
	if (write(fdlock, "unlock", 6) <= 0) {
		perror("Write unlock");
		close(fdlock);
		return -1;
	}
#endif
	close(fdlock);
	hudi_flash_unlock();
	return 0;
}

static int __hudi_flash_lock_ioctl(const char *path, uint32_t cmd)
{
	int fd;
	int ret = -1;
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("can't open device mtd path: %s\n", path);
		return -1;
	}
	struct erase_info_user ops_info;
	struct mtd_info_user mtd_info;

	if (ioctl(fd, MEMGETINFO, &mtd_info) != 0) {
		perror("Error get MTD block");
		close(fd);
		return -1;
	}

	ops_info.start = 0x00;
	ops_info.length = mtd_info.size;

	switch (cmd) {
	case MEMLOCK2:
		ret = ioctl(fd, MEMLOCK2, &ops_info);
		break;
	case MEMUNLOCK2:
		ret = ioctl(fd, MEMUNLOCK2, &ops_info);
		break;
	case MEMISLOCKED2:
		ret = ioctl(fd, MEMISLOCKED2, &ops_info);
		break;
	}

	close(fd);

	return ret;
}

int hudi_flash_memlock(hudi_handle handle)
{
	int ret = 0;
	int status = -1;

	hudi_flash_instance_t *inst = (hudi_flash_instance_t *)handle;

	ret = hudi_flash_local_lock();
	if (ret < 0)
		return ret;

	if (HUDI_FLASH_TYPE_NOR == inst->type) {
		status = __hudi_flash_lock_ioctl("/dev/mtd0", MEMLOCK2);
	}

	ret = hudi_flash_local_unlock();
	if (ret < 0)
		return ret;

	return status;
}

int hudi_flash_memunlock(hudi_handle handle)
{
	int ret = 0;
	int status = -1;

	hudi_flash_instance_t *inst = (hudi_flash_instance_t *)handle;

	ret = hudi_flash_local_lock();
	if (ret < 0)
		return ret;

	if (HUDI_FLASH_TYPE_NOR == inst->type) {
		status = __hudi_flash_lock_ioctl("/dev/mtd0", MEMUNLOCK2);
	}

	ret = hudi_flash_local_unlock();
	if (ret < 0)
		return ret;

	return status;
}

int hudi_flash_memislocked(hudi_handle handle)
{
	int ret = 0;
	int status = -1;

	hudi_flash_instance_t *inst = (hudi_flash_instance_t *)handle;

	ret = hudi_flash_local_lock();
	if (ret < 0)
		return ret;

	if (HUDI_FLASH_TYPE_NOR == inst->type) {
		status = __hudi_flash_lock_ioctl("/dev/mtd0", MEMISLOCKED2);
	}

	ret = hudi_flash_local_unlock();
	if (ret < 0)
		return ret;

	return status;
}

#if 0
#ifdef __HCRTOS__
int flash_protect(int argc, char *argv[])
#else
int main(int argc, char **argv)
#endif
{
	char ch;
	long tmp;
	opterr = 0;
	optind = 0;

	int ret = 0;

	hudi_handle hdl = NULL;

	if (0 != hudi_flash_open(&hdl, HUDI_FLASH_TYPE_NOR)) {
		printf("hudi flash open fail\n");
		return -1;
	}

	ret = hudi_flash_memislocked(hdl);
	if (ret == 0) {
		printf("flash is no lock\n");
	} else if (ret == 1) {
		printf("flash is lock\n");
	}

	ret = hudi_flash_memlock(hdl);
	if (ret < 0) {
		printf("hudi flash memlock fail\n");
	}

	ret = hudi_flash_memislocked(hdl);
	if (ret == 0) {
		printf("flash is no lock\n");
	} else if (ret == 1) {
		printf("flash is lock\n");
	}

	ret = hudi_flash_memunlock(hdl);
	if (ret < 0) {
		printf("hudi flash memunlock fail\n");
	}

	ret = hudi_flash_memislocked(hdl);
	if (ret == 0) {
		printf("flash is no lock\n");
	} else if (ret == 1) {
		printf("flash is lock\n");
	}

	return ret;
}

#ifdef __HCRTOS__
CONSOLE_CMD(flash_protect, NULL, flash_protect, CONSOLE_CMD_MODE_SELF, "test key-adc function app of 1512")
#endif
#endif
