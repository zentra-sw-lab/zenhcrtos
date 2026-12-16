#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/lib/fdt_api.h>
#include <hcuapi/sysdata.h>
#include <hcuapi/persistentmem.h>

int sys_get_sysdata(struct sysdata *sysdata)
{
	int fd;
	struct persistentmem_node node;

	fd = open("/dev/persistentmem", O_SYNC | O_RDWR);
	if (fd < 0) {
		printf("open /dev/persistentmem failed\n");
		return -1;
	}

	node.id = PERSISTENTMEM_NODE_ID_SYSDATA;
	node.offset = 0;
	node.size = sizeof(struct sysdata);
	node.buf = sysdata;
	if (ioctl(fd, PERSISTENTMEM_IOCTL_NODE_GET, &node) < 0) {
		close(fd);
		return -1;
	}

	close(fd);
	return 0;
}

int sys_get_sysdata_tvtype(tvtype_e *tvtype)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*tvtype = sysdata.tvtype;
		return 0;
	}

	return -1;
}

static int sys_get_kv(void *key, uint16_t key_len, void *value, uint16_t *value_len)
{
	int rc = 0;
	int fd = -1;

	do {
		fd = open("/dev/persistentmem", O_SYNC | O_RDWR);
		if (fd < 0) {
			printf("open /dev/persistentmem failed\n");
			rc = -1;
			break;
		}

		struct persistentmem_kv kv;
		kv.key = key;
		kv.key_len = key_len;
		kv.value = value;
		kv.value_len = *value_len;
		if ((rc = ioctl(fd, PERSISTENTMEM_IOCTL_NODE_GET_KV, &kv)) < 0) {
			rc = -1;
			break;
		}
		*value_len = kv.value_len;
	} while (0);

	if (fd >= 0)
		close(fd);
    return rc;
}

static int sys_put_kv(void *key, uint16_t key_len, void *value, uint16_t value_len)
{
	int rc = 0;
	int fd = -1;

	do {
		fd = open("/dev/persistentmem", O_SYNC | O_RDWR);
		if (fd < 0) {
			printf("open /dev/persistentmem failed\n");
			rc = -1;
			break;
		}

        struct persistentmem_kv kv;
        kv.key = key;
        kv.key_len = key_len;
        kv.value = value;
        kv.value_len = value_len;
        rc = ioctl(fd, PERSISTENTMEM_IOCTL_NODE_PUT_KV, &kv);
	} while (0);

	if (fd >= 0)
		close(fd);
    return rc;
}

//Get 2nd display engine tv type
int sys_get_sysdata_tvtype_2nd(tvtype_e *tvtype)
{
	char key[] = "system.tvtype_2nd";
	uint16_t key_len = sizeof(key)-1;
	uint16_t value = 11; //1080p
	uint16_t value_len = sizeof(value);

	if (sys_get_kv(key, key_len, &value, &value_len)) {

		int np;
		np = fdt_node_probe_by_path("/hcrtos/de4k-engine");
		if (np < 0) {
			return -1;
		}

		if (fdt_get_property_u_32_index(np, "tvtype", 0, (u32*)&value)) {
			return -1;
		}

		if (sys_put_kv(key, key_len, &value, value_len)) {
			return -1;
		}
	}
	printf("%s(), line:%d. get tvtype2:%d\n", __func__, __LINE__, (int)value);
	*tvtype = (tvtype_e)value;
	return 0;
}

int sys_get_sysdata_volume(uint8_t *volume)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*volume = sysdata.volume;
		return 0;
	}

	return -1;
}

int sys_get_sysdata_flip_mode(uint8_t *mode)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*mode = sysdata.flip_mode;
		return 0;
	}

	return -1;
}

int sys_get_sysdata_lcd_pwm_backlight(uint8_t *backlight)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*backlight = sysdata.lcd_pwm_backlight;
		return 0;
	}

	return -1;
}

int sys_get_sysdata_lcd_pwm_vcom(uint8_t *vcom)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*vcom = sysdata.lcd_pwm_vcom;
		return 0;
	}

	return -1;
}

int sys_get_sysdata_adc_adjust_value(uint8_t *value)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*value = sysdata.adc_adjust_value;
		return 0;
	}

	return -1;
}

int sys_set_sysdata_adc_adjust_value(uint8_t value)
{
	int fd;
	struct persistentmem_node node;
	struct sysdata sysdata = { 0 };

	fd = open("/dev/persistentmem", O_SYNC | O_RDWR);
	if (fd < 0) {
		return -1;
	}

	node.id = PERSISTENTMEM_NODE_ID_SYSDATA;
	node.offset = offsetof(struct sysdata, adc_adjust_value);
	node.size = sizeof(sysdata.adc_adjust_value);
	node.buf = &value;
	if (ioctl(fd, PERSISTENTMEM_IOCTL_NODE_PUT, &node) < 0) {
		close(fd);
		return -1;
	}

	close(fd);
	return 0;
}

int sys_get_sysdata_17xx_adc_adjust_value(uint16_t *value)
{
	struct sysdata sysdata;

	if (!sys_get_sysdata(&sysdata)) {
		*value = sysdata.adc_17xx_adjust_value;
		return 0;
	}

	return -1;
}

int sys_set_sysdata_17xx_adc_adjust_value(uint16_t value)
{
	int fd;
	struct persistentmem_node node;
	struct sysdata sysdata = { 0 };

	fd = open("/dev/persistentmem", O_SYNC | O_RDWR);
	if (fd < 0) {
		return -1;
	}

	node.id = PERSISTENTMEM_NODE_ID_SYSDATA;
	node.offset = offsetof(struct sysdata, adc_17xx_adjust_value);
	node.size = sizeof(sysdata.adc_17xx_adjust_value);
	node.buf = &value;
	if (ioctl(fd, PERSISTENTMEM_IOCTL_NODE_PUT, &node) < 0) {
		close(fd);
		return -1;
	}

	close(fd);
	return 0;
}
