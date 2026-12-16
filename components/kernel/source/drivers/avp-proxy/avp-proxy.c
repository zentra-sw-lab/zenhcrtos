#include <generated/br2_autoconf.h>
#include <stdint.h>
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <kernel/types.h>
#include <kernel/module.h>
#include <kernel/vfs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/libfdt/libfdt.h>
#include <hcuapi/common.h>
#include <hcuapi/amprpc.h>
#include <hcuapi/kshm.h>
#include <hcuapi/kumsgq.h>
#include <hcuapi/snd.h>
#include <asm/io.h>
#include <hcuapi/auddec.h>
#include <hcuapi/viddec.h>
#include <hcuapi/vidsink.h>

struct proxy_device {
	SemaphoreHandle_t lock;
	const char *slave_dev;
};

struct proxy_fpriv {
	SemaphoreHandle_t lock;
	wait_queue_head_t wait;
	int avp_fd;
	int remote_key;
};

static int proxy_open(struct file *filep)
{
	struct inode *inode = filep->f_inode;
	struct proxy_device *proxy_dev = (struct proxy_device *)inode->i_private;
	struct proxy_fpriv *fpriv = NULL;
	const char *devname;

	xSemaphoreTake(proxy_dev->lock, portMAX_DELAY);

	fpriv = calloc(1, sizeof(struct proxy_fpriv));
	if (!fpriv) {
		printf("no memory\n");
		goto error_open;
	}

	devname = proxy_dev->slave_dev;
	fpriv->avp_fd = avp_open((char *)devname, filep->f_oflags, filep->f_oflags & O_ACCMODE);
	if (fpriv->avp_fd < 0) {
		printf("open %s err\n", devname);
		goto error_open;
	}

	init_waitqueue_head(&fpriv->wait);
	fpriv->lock = xSemaphoreCreateMutex();
	filep->f_priv = (void *)fpriv;
	fpriv->remote_key = -1;

	xSemaphoreGive(proxy_dev->lock);
	return 0;

error_open:
	printf("err: proxy_open %s failed!\n", proxy_dev->slave_dev);
	if (fpriv) {
		if (fpriv->avp_fd >= 0)
			avp_close(fpriv->avp_fd);
		free(fpriv);
	}
	xSemaphoreGive(proxy_dev->lock);
	return -1;
}

static int proxy_close(struct file *filep)
{
	struct inode *inode = filep->f_inode;
	struct proxy_fpriv *fpriv = (struct proxy_fpriv *)filep->f_priv;
	struct proxy_device *proxy_dev = (struct proxy_device *)inode->i_private;

	int ret = 0;

	xSemaphoreTake(proxy_dev->lock, portMAX_DELAY);

	if (fpriv) {
		if (fpriv->remote_key != -1)
			avp_work_notifier_teardown(fpriv->remote_key);
		if (fpriv->avp_fd >= 0)
			ret = avp_close(fpriv->avp_fd);
		free(fpriv);
		filep->f_priv = NULL;
	}

	xSemaphoreGive(proxy_dev->lock);
	return ret;
}

static ssize_t proxy_write(struct file *filep, const char *buf, size_t count)
{
	struct proxy_fpriv *fpriv = (struct proxy_fpriv *)filep->f_priv;

	if (!fpriv || fpriv->avp_fd < 0)
		return -1;
	return avp_write2(fpriv->avp_fd, (char *)buf, count);
}

static ssize_t proxy_read(struct file *filep, char *buf, size_t buflen)
{
	struct proxy_fpriv *fpriv = (struct proxy_fpriv *)filep->f_priv;

	if (!fpriv || fpriv->avp_fd < 0)
		return -1;
	return avp_read2(fpriv->avp_fd, buf, buflen);
}

static long avp_ioctl_preproc(struct proxy_fpriv *fpriv, unsigned int cmd,
			      unsigned long parg)
{
	long ret = 0;

	switch (cmd) {
	default:
		break;
	}

	return ret;
}

static long avp_ioctl_postproc(struct proxy_fpriv *fpriv, unsigned int cmd,
			       unsigned long parg, long ret)
{
	switch (cmd) {
	default:
		break;
	}

	return ret;
}

static long default_ioctl(struct proxy_fpriv *fpriv, unsigned int cmd, unsigned long parg)
{
	long ret = -EFAULT;

	ret = avp_ioctl_preproc(fpriv, cmd, parg);
	if (ret < 0) {
		goto err_ret;
	}

	ret = avp_ioctl2(fpriv->avp_fd, cmd, parg, NULL);
	if (ret < 0) {
		goto err_ret;
	}

	ret = avp_ioctl_postproc(fpriv, cmd, parg, ret);
	if (ret < 0) {
		goto err_ret;
	}

err_ret:
	return ret;
}

static int proxy_ioctl(struct file *filep, int cmd, unsigned long parg)
{
	long ret = -EFAULT;
	struct proxy_fpriv *fpriv = (struct proxy_fpriv *)filep->f_priv;

	xSemaphoreTake(fpriv->lock, portMAX_DELAY);

	switch (cmd) {
	case AVPPROXY_GET_AVP_FD:
		if (parg) {
			*(int *)parg = fpriv->avp_fd;
			ret = 0;
		}
		break;

	default:
		ret = default_ioctl(fpriv, cmd, parg);
		break;
	}

	xSemaphoreGive(fpriv->lock);

	return ret;
}

static void proxy_wakeup(void *arg, unsigned long param)
{
	struct proxy_fpriv *fpriv = (struct proxy_fpriv *)arg;
	wake_up(&fpriv->wait);
}

static int proxy_poll(struct file *filep, poll_table *wait)
{
	struct proxy_fpriv *fpriv = (struct proxy_fpriv *)filep->f_priv;
	int mask = 0;

	poll_wait(filep, &fpriv->wait, wait);

	if (fpriv->remote_key == -1)
		fpriv->remote_key = avp_work_notifier_setup_proxy2(AVPPROXY_NOTIFY_WAKEUP, proxy_wakeup, (void *)fpriv, (void *)fpriv->avp_fd);

	mask = avp_fpoll(fpriv->avp_fd, (void *)fpriv->avp_fd);

	return mask;
}

static const struct file_operations proxy_fops = {
	.open = proxy_open, /* open */
	.close = proxy_close, /* close */
	.read = proxy_read, /* read */
	.write = proxy_write, /* write */
	.seek = NULL, /* seek */
	.ioctl = proxy_ioctl, /* ioctl */
	.poll = proxy_poll  /* poll */
#ifndef CONFIG_DISABLE_PSEUDOFS_OPERATIONS
	,
	.unlink = NULL /* unlink */
#endif
};

static int avp_proxy_probe(unsigned long node, const char *uname, int depth, void *data)
{
	struct proxy_device *proxy_dev = NULL;
	const char *master_path = NULL;
	const char *slave_path = NULL;
	int np = (int)node;
	const char *status;

	if (!fdt_get_property_string_index(np, "status", 0, &status) && !strcmp(status, "disabled"))
		return 0;

	if (fdt_get_property_string_index(np, "slave-dev", 0, &slave_path))
		return 0;

	if (fdt_get_property_string_index(np, "master-dev", 0, &master_path))
		master_path = slave_path;

	proxy_dev = calloc(1, sizeof(struct proxy_device));
	if (!proxy_dev)
		return -ENOMEM;

	proxy_dev->lock = xSemaphoreCreateMutex();
	proxy_dev->slave_dev = slave_path;

	register_driver(master_path, &proxy_fops, 0666, proxy_dev);

	return 0;
}

static int avp_proxy_init(void)
{
	int np = fdt_node_probe_by_path("/hcrtos/avpproxy");
	if (np < 0)
		return 0;
	of_scan_child_of_node(avp_proxy_probe, "/hcrtos/avpproxy", NULL);
	return 0;
}

module_driver_late(avp_proxy, avp_proxy_init, NULL, 1)


#include <kernel/lib/console.h>
#include <hcuapi/virtuart.h>
static bool exit_avpconsole;
static void avp_virtuart_exit(void *arg, unsigned long param)
{
        exit_avpconsole = 1;
}
static int cmd_avpconsole(int argc, char *argv[])
{
	int fd;
	char buf[512];
	int ret;

	fd = open("/dev/virtuart", O_RDWR | O_NONBLOCK);
	if (fd < 0) {
		printf("open /dev/virtuart fail!\n");
		return -1;
	}

	int flags = fcntl(0, F_GETFL, 0);
	fcntl(0, F_SETFL, flags | O_NONBLOCK);

	int key_exit = avp_work_notifier_setup_proxy(VIRTUART_NOTIFY_EXIT, avp_virtuart_exit, NULL);
	exit_avpconsole = 0;

	for (;;) {
		usleep(10000);
		ret = read(fd, buf, 512);
		if (ret > 0)
			write(0, buf, ret);

		ret = read(0, buf, 512);
		if (ret > 0)
			write(fd, buf, ret);
		if (exit_avpconsole)
			break;
	}

	avp_work_notifier_teardown(key_exit);
	fcntl(0, F_SETFL, flags);
	close(fd);

	return 0;
}
CONSOLE_CMD(avpconsole, NULL, cmd_avpconsole, CONSOLE_CMD_MODE_SELF, "avpconsole")
