#include <stdio.h>
#include <string.h>
#include <getopt.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <malloc.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <kernel/lib/fdt_api.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

static int switch_tty(const char *devpath)
{
	int fd;

	if ((fd = open(devpath, O_RDWR, 0)) != -1) {
		dup2(fd, STDIN_FILENO);
		dup2(fd, STDOUT_FILENO);
		dup2(fd, STDERR_FILENO);
		if (fd > 2) {
			close(fd);
		}
		return 0;
	}
	return -1;
}

static int cmd_ttyuser(int argc, char *argv[])
{
	if (argc == 2 && argv[1] != NULL) {
		return switch_tty(argv[1]);
	}
	return -1;
}

static int cmd_ttyusb(int argc, char *argv[])
{
	return switch_tty("/dev/ttyUSB0");
}

extern const char *fdt_get_stdio_path(void);
static int cmd_ttyreset(int argc, char *argv[])
{
	const char *path = NULL;
	int np;

	np = fdt_get_node_offset_by_path(fdt_get_stdio_path());
	assert(np >= 0);
	assert(fdt_get_property_string_index(np, "serial0", 0, &path) == 0);
	assert(path != NULL);

	np = fdt_node_probe_by_path(path);
	if (np < 0)
		np = fdt_node_probe_by_path("/hcrtos/uart_dummy");
	assert(np >= 0);
	assert(fdt_get_property_string_index(np, "devpath", 0, &path) == 0);

	return switch_tty(path);
}

CONSOLE_CMD(tty, NULL, NULL, CONSOLE_CMD_MODE_SELF, "tty switch test")

CONSOLE_CMD(ttyuser, "tty", cmd_ttyuser, CONSOLE_CMD_MODE_SELF,
	    "eg: ttyuser </dev/uart0>")

CONSOLE_CMD(ttyusb, "tty", cmd_ttyusb, CONSOLE_CMD_MODE_SELF,
	    "switch stdio to /dev/ttyUSB0")

CONSOLE_CMD(ttyreset, "tty", cmd_ttyreset, CONSOLE_CMD_MODE_SELF,
	    "switch stdio to original device as specified in DTS")
