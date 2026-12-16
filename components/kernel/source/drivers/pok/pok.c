#include "pok.h"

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

#define POK_OUT33_LEVEL	0x20000
#define POK_FALL33_INT_FLAG 0X800
#define POK_RISE33_INT_FLAG 0x400

#define	POK_VIO_SEL_CORE_3_3V			0x00000000
#define	POK_VIO_SEL_CORE_3_0V			0x00000010
#define	POK_VIO_SEL_CORE_2_7V			0x00000020
#define	POK_VIO_SEL_CORE_2_5V			0x00000030
#define	POK_OUT_3_3_RISE_INT			0x04000000
#define	POK_OUT_3_3_FALL_INT			0x08000000
#define	POK_OUT_3_3_RISE_INT_ENABLE		0x00000400
#define	POK_OUT_3_3_FALL_INT_ENABLE		0x00000800
#define	POK_EN_ENABLE				0x00000001

extern unsigned long POKCTRL;
extern unsigned long POK_OUT_INTR;

struct pok_device {
	void *pok_iobase;
	int pok_irq;
	SemaphoreHandle_t pok_lock;
	wait_queue_head_t wait;
	struct work_s work;
};

static int pok_open(struct file *filep)
{
	return 0;
}

static int pok_close(struct file *filep)
{
	return 0;
}

static ssize_t pok_read(struct file *filep, char *buf, size_t size)
{
	return 0;
}

static ssize_t pok_write(struct file *filep, const char *buf, size_t size)
{
	return 0;
}

static const struct file_operations pok_fops = {
	.open 	= 	pok_open,
	.close 	= 	pok_close,
	.read 	= 	pok_read,
	.write 	= 	pok_write,
	.poll 	= 	NULL,
	.ioctl 	= 	NULL
};

void hc_pok_set_rise_thr_voltage(struct pok_device *pok_dev)
{
	uint32_t pok_status = POK_OUT_3_3_RISE_INT | POK_OUT_3_3_RISE_INT_ENABLE | POK_EN_ENABLE;

#ifdef CONFIG_POK_VOLTAGE_ABOVE_2_5V
	pok_status |= POK_VIO_SEL_CORE_2_5V;
#elif defined(CONFIG_POK_VOLTAGE_ABOVE_2_7V)
	pok_status |= POK_VIO_SEL_CORE_2_7V;
#elif defined(CONFIG_POK_VOLTAGE_ABOVE_3_0V)
	pok_status |= POK_VIO_SEL_CORE_3_0V;
#elif defined(CONFIG_POK_VOLTAGE_ABOVE_3_3V)
	pok_status |= POK_VIO_SEL_CORE_3_3V;
#endif

	writel(pok_status, pok_dev->pok_iobase);
}

void hc_pok_set_fall_thr_voltage(struct pok_device *pok_dev)
{
	uint32_t pok_status = POK_OUT_3_3_FALL_INT | POK_OUT_3_3_FALL_INT_ENABLE | POK_EN_ENABLE;

#ifdef CONFIG_POK_VOLTAGE_BELOW_2_5V
	pok_status |= POK_VIO_SEL_CORE_2_5V;
#elif defined(CONFIG_POK_VOLTAGE_BELOW_2_7V)
	pok_status |= POK_VIO_SEL_CORE_2_7V;
#elif defined(CONFIG_POK_VOLTAGE_BELOW_3_0V)
	pok_status |= POK_VIO_SEL_CORE_3_0V;
#elif defined(CONFIG_POK_VOLTAGE_BELOW_3_3V)
	pok_status |= POK_VIO_SEL_CORE_3_3V;
#endif

	writel(pok_status, pok_dev->pok_iobase);
}

static void hc_pok_interrupt(uint32_t priv)
{
	struct pok_device *pok_dev = (struct pok_device *)priv;

	static uint32_t pok_reg_s = 0;
	pok_reg_s = readl(pok_dev->pok_iobase);
	writeb(0x0F, pok_dev->pok_iobase + 0x3);

	if ((((pok_reg_s & POK_OUT33_LEVEL) >> 17) == 0) && (pok_reg_s & POK_OUT_3_3_FALL_INT) &&
	    (pok_reg_s & POK_OUT_3_3_FALL_INT_ENABLE)) {
		hc_pok_set_rise_thr_voltage(pok_dev);

		taskENTER_CRITICAL();

		while (1) {
			pok_reg_s = readl(pok_dev->pok_iobase);
			writeb(0x0F, pok_dev->pok_iobase + 0x3);

			if ((((pok_reg_s & POK_OUT33_LEVEL) >> 17) == 1) && (pok_reg_s & POK_OUT_3_3_RISE_INT) &&
			    (pok_reg_s & POK_OUT_3_3_RISE_INT_ENABLE)) {
				hc_pok_set_fall_thr_voltage(pok_dev);

				taskEXIT_CRITICAL();
				return;
			}
		}
	}
	return;
}

static int pok_driver_init(void)
{
	int np;
	const char *status;
	const char *path;

	np = fdt_get_node_offset_by_path("/hcrtos/pok");
	if (np < 0) {
		printf("no found pok in dts\n");
		return -1;
	}
	if (!fdt_get_property_string_index(np, "status", 0, &status) && !strcmp(status, "disabled"))
		return -1;

	if (fdt_get_property_string_index(np, "devpath", 0, &path))
		return -1;

	struct pok_device *pok_dev = malloc((sizeof(struct pok_device)));

	pok_dev->pok_lock = xSemaphoreCreateMutex();
	init_waitqueue_head(&pok_dev->wait);

	pok_dev->pok_iobase = (void *)&POKCTRL;
	pok_dev->pok_irq = (int)&POK_OUT_INTR;

	writel(0x0, pok_dev->pok_iobase);

	hc_pok_set_fall_thr_voltage(pok_dev);

	register_driver(path, &pok_fops, 0666, pok_dev);

	xPortInterruptInstallISR(pok_dev->pok_irq, hc_pok_interrupt, (uint32_t)pok_dev);

	return 0;
}

module_system(pok_module, pok_driver_init, NULL, 0)
