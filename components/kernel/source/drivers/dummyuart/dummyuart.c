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
#include <kernel/completion.h>
#include <kernel/list.h>
#include <kernel/ld.h>
#include <kernel/delay.h>
#include <kernel/soc/soc_common.h>
#include <nuttx/wqueue.h>
#include <hcuapi/sci.h>
#include <hcuapi/pinmux.h>
#include <kernel/lib/fdt_api.h>
#include <generated/br2_autoconf.h>

struct dummy_uart_instance {
	struct list_head list;
	wait_queue_head_t wait;
};

static int dummy_uart_open(struct file *filep)
{
	struct dummy_uart_instance *ins;

	ins = malloc(sizeof(struct dummy_uart_instance));
	if (!ins)
		return -ENOMEM;
	memset(ins, 0, sizeof(struct dummy_uart_instance));
	init_waitqueue_head(&ins->wait);
	filep->f_priv = ins;
	return 0;
}

static int dummy_uart_close(struct file *filep)
{
	struct dummy_uart_instance *ins = filep->f_priv;
	free(ins);
	return 0;
}

static int dummy_uart_poll(struct file *filep, poll_table *wait)
{
	struct dummy_uart_instance *ins = filep->f_priv;
	poll_wait(filep, &ins->wait, wait);
	return 0;
}

static const struct file_operations g_dummyops = {
	.open = dummy_uart_open, /* open */
	.close = dummy_uart_close, /* close */
	.read = dummy_read, /* read */
	.write = dummy_write, /* write */
	.seek = NULL, /* seek */
	.ioctl = NULL, /* ioctl */
	.poll = dummy_uart_poll /* poll */
#ifndef CONFIG_DISABLE_PSEUDOFS_OPERATIONS
	,
	.unlink = NULL /* unlink */
#endif
};

static int sci_dummy_probe(const char *node)
{
	int np;
	const char *path;

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return 0;

	if (fdt_get_property_string_index(np, "devpath", 0, &path))
		return 0;

	register_driver(path, &g_dummyops, 0666, NULL);

	return 0;
}

static int dummysci_module_init(void)
{
	int rc = 0;

	rc |= sci_dummy_probe("/hcrtos/uart_dummy");

	return rc;
}

module_arch(dummyuart, dummysci_module_init, NULL, 0)
