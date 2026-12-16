#include <errno.h>
#include <unistd.h>
#include <stdint.h>
#include <stdbool.h>
#include <kernel/types.h>
#include <kernel/module.h>
#include <kernel/wait.h>
#include <kernel/vfs.h>
#include <kernel/lib/fdt_api.h>
#include <linux/printk.h>
#include <linux/spinlock.h>
#include <linux/compiler.h>
#include <linux/types.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/jiffies.h>

#include <hcuapi/png.h>
#include <hcuapi/ge.h>

#define HCPNG_PERFORMANCE_TEST 0
#if HCPNG_PERFORMANCE_TEST 
	long g_hcpng_performance_test_interval_usec = 0;
	static struct timeval tmp_tv;
#endif
#define HCPNG_TEST 0

#define MODULE_NAME "/dev/png"
#define HCPNG_TIMEOUT	500

#if HCPNG_TEST
#define HCPNG_DBG(...) printk("[PNG_DRV]" __VA_ARGS__)
#else
#define HCPNG_DBG(...) \
do { \
} while (0)
#endif

#define IS_BIT_SET(data, bit) (((data) & (1 << (bit))) != 0)
#define BIT_FINISH_INT 8
#define BIT_ERR_INT    9

struct png_dev{
	int irq;
	int iomode_flag;
	spinlock_t lock;
	void __iomem *reg_base;
	void __iomem *reg_base_phy;
	void __iomem *sys_reg_base;
	u32 reg_size;
	bool irq_is_install;
	u32 irq_status;
	wait_queue_head_t wq;
};

static struct png_dev *g_png_dev = NULL;

static void hcpng_enable(void);
static void hcpng_disable(void);

static void hc_png_irq(uint32_t param)
{
	struct png_dev *png = (struct png_dev *)param;
	unsigned long flags = 0;

	spin_lock_irqsave(&png->lock, flags);
	
	png->irq_status = readl((void __iomem *)(png->reg_base + 0x80));
	if (png->irq_status) {
		writel(png->irq_status, (void __iomem *)(png->reg_base + 0x80));
	}
#if HCPNG_PERFORMANCE_TEST
	struct timeval tv;
	gettimeofday(&tv, NULL);
	long long start_time = (long long)tmp_tv.tv_sec * 1000000LL + tmp_tv.tv_usec;
	long long end_time = (long long)tv.tv_sec * 1000000LL + tv.tv_usec;
	g_hcpng_performance_test_interval_usec += (end_time - start_time);
#endif

	HCPNG_DBG("irq wakeup, irq status: %08x\n", png->irq_status);
	wake_up(&png->wq);
	spin_unlock_irqrestore(&png->lock, flags);
}

int hcpng_ioctl(FAR struct file *filep, int cmd, unsigned long arg)
{
	int ret = 0;
	struct png_dev *png = g_png_dev;
	if (!png)
		return -ENODEV;

	switch (cmd) {
	case HCPNG_REQUEST_IRQ: {
		if (!png->irq_is_install) {
			HCPNG_DBG("PNG register IRQ\n");
			xPortInterruptInstallISR((uint32_t)png->irq, hc_png_irq, (uint32_t)png);
			png->irq_is_install = true;
		} else {
			HCPNG_DBG("PNG IRQ is already installed\n");
		}
		break;
	}
	case HCPNG_START_AND_SYNC_TIMEOUT: {
		u32 timeout = msecs_to_jiffies(HCPNG_TIMEOUT);
		u32 start_ctrl = (u32)arg;

		hcpng_enable();
		HCPNG_DBG("Reg write: %p, 0x%08x\n", png->reg_base + 0x04, start_ctrl);
#if HCPNG_PERFORMANCE_TEST
	gettimeofday(&tmp_tv, NULL);
	if (start_ctrl == 0x1) {
		g_hcpng_performance_test_interval_usec = 0;
	}
#endif
		writel(0xf, (void __iomem *)(png->reg_base + 0x80));
		writel(start_ctrl, (void __iomem *)(png->reg_base + 0x04));
		ret = wait_event_interruptible_timeout(png->wq, png->irq_status != 0, timeout);
		writel(0x0, (void __iomem *)(png->reg_base + 0x80));
		if (ret == 0) {
			HCPNG_DBG("wait png irq time out, timeout = %d, ret = %d\n", timeout, ret);
			return (-2);
		}
		break;
	}
	case HCPNG_FREE_IRQ: {
		if (png->irq_is_install) {
			xPortInterruptRemoveISR((uint32_t)png->irq, hc_png_irq);
			png->irq_is_install = false;
		}
		break;
	}
	case HCPNG_RESET: {
		u32 val = 0;
		val = readl((void __iomem *)(png->sys_reg_base + 0x84));
		val |= (1 << 25);
		writel(val, (void __iomem *)(png->sys_reg_base + 0x84));

		usleep(10000);

		val = readl((void __iomem *)(png->sys_reg_base + 0x84));
		val &= ~(1 << 25);
		writel(val, (void __iomem *)(png->sys_reg_base + 0x84));
		break;
	}
	case HCPNG_GET_REGISTER: {
		void **addr = (void	**)arg;
		*addr = (void *)g_png_dev->reg_base;
		break;
	}
	case HCPNG_GET_IRQ_STATUS: {
		u32 *addr = (u32 *)arg;
		*addr = png->irq_status;
		if (IS_BIT_SET(png->irq_status, BIT_ERR_INT) || IS_BIT_SET(png->irq_status, BIT_FINISH_INT)) {
			hcpng_disable();
		}
		png->irq_status = 0;
		break;
	}
	default:
		break;
	}

	return ret;
}

static int hcpng_open(struct file *file)
{
	if (!g_png_dev)
		return -ENODEV;
	return 0;
}

static int hcpng_close(struct file *file)
{
	return 0;
}

static struct file_operations hcpng_ops = {
	.open = hcpng_open,
	.close = hcpng_close,
	.ioctl = hcpng_ioctl,
	.read = dummy_read,
	.write = dummy_write,
};

static void hcpng_enable(void)
{
	volatile uint32_t *CLK_REG = (volatile uint32_t *)0xb8806310;
	uint32_t tmp;
	tmp = *CLK_REG;
	*CLK_REG = tmp | (0x00000101);
}

static void hcpng_disable(void)
{
	volatile uint32_t *CLK_REG = (volatile uint32_t *)0xb8806310;
	uint32_t tmp;
	tmp = *CLK_REG;
	*CLK_REG = tmp & (~0x00000100);
}

static int hcpng_probe(const char *node)
{
	struct png_dev *png;
	// int np = fdt_node_probe_by_path(node);
	hcpng_enable();

	// if (np < 0)
	//     return 0;

	png = kmalloc(sizeof(struct png_dev), GFP_KERNEL);
	if (!png) {
		dev_err(&pdev->dev, "No enough memory\n");
		return -ENOMEM;
	}
	memset(png, 0, sizeof(struct png_dev));

	// fdt_get_property_u_32_index(np, "reg", 0, (u32 *)&png->reg_base);
	// fdt_get_property_u_32_index(np, "reg", 1, (u32 *)&png->reg_size);
	png->reg_base = (void *)0xb8807000;		/* TODO */
	png->reg_size = 0x1000;
	png->sys_reg_base = (void *)0xb8800000;	/* TODO */

	png->reg_base_phy = png->reg_base;

	png->irq = (int)&PNG_INTR;
	xPortInterruptInstallISR((uint32_t)png->irq, hc_png_irq, (uint32_t)png);
	png->irq_is_install = true;

	spin_lock_init(&png->lock);

	init_waitqueue_head(&png->wq);
	png->irq_status = 0;

	g_png_dev = png;
	printk("Init PNG dec success.\n");

	return register_driver(MODULE_NAME, &hcpng_ops, 0666, NULL);
}

static int png_init(void)
{
	int ret = hcpng_probe("/hcrtos/png");     /* TODO: dts */
	if (ret < 0) {
		printk("Init PNG driver failed.\n");
	}
	return 0;
}

static int png_exit(void)
{
	unregister_driver(MODULE_NAME);
	return 0;
}

module_driver(png_dev, png_init, png_exit, 1)
