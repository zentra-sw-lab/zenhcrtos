#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <kernel/types.h>
#include <kernel/module.h>
#include <kernel/vfs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>

#include <kernel/list.h>
#include <nuttx/wqueue.h>
#include <hcuapi/virtuart.h>

#include <kernel/ld.h>

#include <linux/io.h>
#include <hcuapi/iocbase.h>

#define	ESDDET_L_RISE_INT_EN			0x00000001
#define	ESDDET_L_FALL_INT_EN			0x00000002
#define	ESDDET_B_RISE_INT_EN			0x00000004
#define	ESDDET_B_FALL_INT_EN			0x00000008
#define	ESDDET_R_RISE_INT_EN			0x00000010
#define	ESDDET_R_FALL_INT_EN			0x00000020
#define	ESDDET_T_RISE_INT_EN			0x00000040
#define	ESDDET_T_FALL_INT_EN			0x00000080
#define	ESDDET_ALL_INT_EN				0x000000FF

#define	ESDDET_L_RESET_EN				0x00000100
#define	ESDDET_B_RESET_EN				0x00000200
#define	ESDDET_R_RESET_EN				0x00000400
#define	ESDDET_T_RESET_EN				0x00000800
#define	ESDDET_ALL_RESET_EN				0x00000F00

#define	ESDDET_L_RISE_STATUS			0x01000000
#define	ESDDET_L_FALL_STATUS			0x02000000
#define	ESDDET_B_RISE_STATUS			0x04000000
#define	ESDDET_B_FALL_STATUS			0x08000000
#define	ESDDET_R_RISE_STATUS			0x10000000
#define	ESDDET_R_FALL_STATUS			0x20000000
#define	ESDDET_T_RISE_STATUS			0x40000000
#define	ESDDET_T_FALL_STATUS			0x80000000

#define	ESDDET_RESET_PWD				0x000B3000





struct esd_device {
	void *esd_iobase;
	int esd_irq;
	SemaphoreHandle_t esd_lock;
	wait_queue_head_t wait;
	struct work_s work;
};


static int esddet_open(struct file *filep)
{
	return 0;
}

static int esddet_close(struct file *filep)
{
	return 0;
}

static ssize_t esddet_read(struct file *filep, char *buf, size_t size)
{
	return 0;
}

static ssize_t esddet_write(struct file *filep, const char *buf, size_t size)
{
	return 0;
}

static const struct file_operations esd_fops = {
	.open 	= 	esddet_open,
	.close 	= 	esddet_close,
	.read 	= 	esddet_read,
	.write 	= 	esddet_write,
	.poll 	= 	NULL,
	.ioctl 	= 	NULL
};


static void hc_esddet_set_int_mode(struct esd_device *esd_dev)
{
	uint32_t esd_reg = readl(esd_dev->esd_iobase)&0xffffff00;

#ifdef CONFIG_ESDDET_T_FALL_INT
	esd_reg |= ESDDET_T_FALL_INT_EN;
#elif defined(CONFIG_ESDDET_T_RISE_INT)
	esd_reg |= ESDDET_T_RISE_INT_EN;
#elif defined(CONFIG_ESDDET_R_FALL_INT)
	esd_reg |= ESDDET_R_FALL_INT_EN;
#elif defined(CONFIG_ESDDET_R_RISE_INT)
	esd_reg |= ESDDET_R_RISE_INT_EN;
#elif defined(CONFIG_ESDDET_B_FALL_INT)
	esd_reg |= ESDDET_B_FALL_INT_EN;
#elif defined(CONFIG_ESDDET_B_RISE_INT)
	esd_reg |= ESDDET_B_RISE_INT_EN;
#elif defined(CONFIG_ESDDET_L_FALL_INT)
	esd_reg |= ESDDET_L_FALL_INT_EN;
#elif defined(CONFIG_ESDDET_L_RISE_INT)
	esd_reg |= ESDDET_L_RISE_INT_EN;
#elif defined(CONFIG_ESDDET_ALL_INT)
	esd_reg |= ESDDET_ALL_INT_EN;
#endif

	writel(esd_reg, esd_dev->esd_iobase);
}

static void hc_esddet_set_reset_mode(struct esd_device *esd_dev)
{
	uint32_t esd_reg = readl(esd_dev->esd_iobase)&0xfffff0ff;

#ifdef CONFIG_ESDDET_T_RESET
	esd_reg |= ESDDET_T_RESET_EN;
#elif defined(CONFIG_ESDDET_R_RESET)
	esd_reg |= ESDDET_R_RESET_EN;
#elif defined(CONFIG_ESDDET_B_RESET)
	esd_reg |= ESDDET_B_RESET_EN;
#elif defined(CONFIG_ESDDET_L_RESET)
	esd_reg |= ESDDET_L_RESET_EN;
#elif defined(CONFIG_ESDDET_ALL_RESET)
	esd_reg |= ESDDET_ALL_RESET_EN;
#endif

	writel(esd_reg, esd_dev->esd_iobase);
}

static void hc_esddet_interrupt(uint32_t priv)
{
	struct esd_device *esd_dev = (struct esd_device *)priv;
	
	uint32_t esd_st = readl(esd_dev->esd_iobase);

	switch(esd_st&0xff000000){
	case ESDDET_L_RISE_STATUS:
		
		break;
	case ESDDET_L_FALL_STATUS:
		
		break;
	case ESDDET_B_RISE_STATUS:
		
		break;
	case ESDDET_B_FALL_STATUS:
		
		break;
	case ESDDET_R_RISE_STATUS:
		
		break;
	case ESDDET_R_FALL_STATUS:
		
		break;
	case ESDDET_T_RISE_STATUS:
		
		break;
	case ESDDET_T_FALL_STATUS:
		
		break;
	default:
		break;
	}

	return;
}

static int esddet_driver_init(void)
{
	int np;
	const char *status;
	const char *path;

	np = fdt_get_node_offset_by_path("/hcrtos/esd");
	if (np < 0) {
		printf("no found esd in dts\n");
		return -1;
	}
	if (!fdt_get_property_string_index(np, "status", 0, &status) && !strcmp(status, "disabled"))
		return -1;

	if (fdt_get_property_string_index(np, "devpath", 0, &path))
		return -1;

	struct esd_device *esd_dev = malloc((sizeof(struct esd_device)));

	esd_dev->esd_lock = xSemaphoreCreateMutex();
	init_waitqueue_head(&esd_dev->wait);

	esd_dev->esd_iobase = (void *)&ESDDETCTRL;
	esd_dev->esd_irq = (int)&ESDDET_INTR;

	writel(ESDDET_RESET_PWD, esd_dev->esd_iobase);

	hc_esddet_set_int_mode(esd_dev);
	hc_esddet_set_reset_mode(esd_dev);

	register_driver(path, &esd_fops, 0666, esd_dev);

	xPortInterruptInstallISR(esd_dev->esd_irq, hc_esddet_interrupt, (uint32_t)esd_dev);

	return 0;
}

module_system(esd_module, esddet_driver_init, NULL, 0)


