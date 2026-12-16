#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <kernel/vfs.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <kernel/io.h>
#include <getopt.h>
#include <malloc.h>
#include <kernel/lib/console.h>
#include <kernel/completion.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <hcuapi/common.h>

/* ************************************************ */
/* usb-serial tty console demo */
/* ************************************************ */
#define AT_FIRST_RESPONSE_TIMEOUT_MS	1500
#define AT_RESPONSE_GAP_TIMEOUT_MS	200
#define AT_RESPONSE_MAX_POLLS		15

static int usb_serial_read_response(int fd, struct pollfd *fds,
		char *response, size_t response_size)
{
	int length = 0;
	int polls = 0;
	int timeout = AT_FIRST_RESPONSE_TIMEOUT_MS;

	while (length < (int)response_size - 1 && polls < AT_RESPONSE_MAX_POLLS) {
		int ret = poll(fds, 1, timeout);

		if (ret < 0)
			return ret;
		if (ret == 0)
			break;

		do {
			ret = read(fd, response + length, response_size - 1 - length);
			if (ret > 0)
				length += ret;
		} while (ret > 0 && length < (int)response_size - 1);

		timeout = AT_RESPONSE_GAP_TIMEOUT_MS;
		polls++;
	}
	response[length] = '\0';
	return length;
}

int usb_serial_tty_console(int argc, char **argv)
{
	static const char * const default_at_cmd[] = {
		"AT\r\n",
		"ATI\r\n",
		"AT+CPIN?\r\n",
		"AT+CSQ\r\n",
		"AT+ECPCFG?\r\n",
		NULL,
	};
	char custom_at_cmd[128];
	const char *custom_cmds[] = { custom_at_cmd, NULL };
	const char * const *at_cmd = default_at_cmd;
	char at_resp[256];
	int fd, index;
	struct pollfd fds[1];

	if (argc != 2 && argc != 3) {
		printf("usage: usb at_cmd <tty> [AT command]\n");
		printf("example: usb at_cmd /dev/ttyACM0 'AT+ECPCFG?'\n");
		return -1;
	}
	if (argc == 3) {
		size_t len = strlen(argv[2]);

		if (len > sizeof(custom_at_cmd) - 3) {
			printf("[Error] AT command is too long\n");
			return -1;
		}
		memcpy(custom_at_cmd, argv[2], len);
		if (len < 2 || custom_at_cmd[len - 2] != '\r' ||
		    custom_at_cmd[len - 1] != '\n') {
			custom_at_cmd[len++] = '\r';
			custom_at_cmd[len++] = '\n';
		}
		custom_at_cmd[len] = '\0';
		at_cmd = custom_cmds;
	}
	fd = open(argv[1], O_RDWR | O_NONBLOCK);
	if (fd < 0) {
		printf("[Error] Cannot open device(%s)\n", argv[1]);
		return -1;
	}

	fds[0].fd = fd;
	fds[0].events = POLLIN | POLLRDNORM;

	for (index = 0; at_cmd[index] != NULL; index++) {
		int rd_cnt;
		int ret;
		size_t cmd_len = strlen(at_cmd[index]);

		printf("\n==> AT command (len:%zu): \n%s\n",
		       cmd_len, at_cmd[index]);

		ret = write(fd, at_cmd[index], cmd_len);
		if (ret != (int)cmd_len) {
			printf("[Error] write AT command failed: %d\n", ret);
			continue;
		}

		memset(at_resp, 0, sizeof(at_resp));
		rd_cnt = usb_serial_read_response(fd, fds, at_resp, sizeof(at_resp));
		if (rd_cnt < 0) {
			printf("[Error] read AT response failed: %d\n", rd_cnt);
			continue;
		}
		printf("==> AT response (len:%d): \n"
		       "%s\n"
		       "====================================\n",
		       rd_cnt, &at_resp[0]);
	}

	close(fd);

	printf("exit usb serial console\n");
	return 0;
}

