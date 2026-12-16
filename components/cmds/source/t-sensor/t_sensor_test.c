#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <kernel/lib/console.h>
#include <string.h>
#include <errno.h>
#include <hcuapi/tsensor.h>

#define TSENSOR_DEVICE_PATH "/dev/tsensor"

struct tsensor_ip_desc {
	tsensor_ip_type_e type;
	const char *name;
};

static const struct tsensor_ip_desc tsensor_ips[] = {
	{ TSENSOR_IP_H265, "h265" },
	{ TSENSOR_IP_DDR, "ddr" },
	{ TSENSOR_IP_HCPU, "hcpu" },
	{ TSENSOR_IP_MCPU, "mcpu" },
	{ TSENSOR_IP_DE, "de" },
};

static void print_help(void)
{
	printf("***********************************\n");
	printf("T-Sensor test command help\n");
	printf("\tUsage: tsensor_test [options]\n");
	printf("\tOptions:\n");
	printf("\t  -h          Show this help\n");
	printf("\t  -i <0-4>    Read specific IP (0:h265, 1:ddr, 2:hcpu, 3:mcpu, 4:de)\n");
	printf("\t  -l          Loop mode (read all IPs continuously)\n");
	printf("\t  -c <count>  Read count times (default: 1)\n");
	printf("\tExamples:\n");
	printf("\t  tsensor_test           - Read all IPs once\n");
	printf("\t  tsensor_test -i 2      - Read hcpu temperature\n");
	printf("\t  tsensor_test -l        - Loop read all IPs\n");
	printf("\t  tsensor_test -c 5      - Read all IPs 5 times\n");
	printf("***********************************\n");
}

static const char *tsensor_ip_name(tsensor_ip_type_e ip_type)
{
	int i;

	for (i = 0; i < (int)(sizeof(tsensor_ips) / sizeof(tsensor_ips[0])); i++) {
		if (tsensor_ips[i].type == ip_type)
			return tsensor_ips[i].name;
	}

	return "unknown";
}

static int tsensor_get_value(int fd, tsensor_ip_type_e ip_type,
			     struct tsensor_value *value)
{
	memset(value, 0, sizeof(*value));
	value->ip_type = ip_type;

	return ioctl(fd, TSENSOR_GET_VALUE, value);
}

static int tsensor_print_value(int fd, tsensor_ip_type_e ip_type)
{
	struct tsensor_value value;
	const char *name = tsensor_ip_name(ip_type);
	int ret;

	ret = tsensor_get_value(fd, ip_type, &value);
	if (ret < 0) {
		printf("Error: ioctl TSENSOR_GET_VALUE failed for %s (errno=%d: %s)\n",
		       name, errno, strerror(errno));
		return ret;
	}

	printf("%s temperature raw: 0x%04x (%u)\n",
	       name, value.value, value.value);

	return 0;
}

static int tsensor_test(int argc, char *argv[])
{
	int fd;
	int ret;
	int ip_type = -1;  /* -1 表示读取所有 IP */
	int loop_mode = 0;
	int count = 1;
	int i, j;
	char ch;

	opterr = 0;
	optind = 0;

	/* 解析命令行参数 */
	while ((ch = getopt(argc, argv, "hi:lc:")) != EOF) {
		switch (ch) {
		case 'h':
			print_help();
			return 0;
		case 'i':
			ip_type = strtol(optarg, NULL, 10);
			if (ip_type < 0 || ip_type >= TSENSOR_IP_MAX) {
				printf("Error: IP type must be 0-%d\n", TSENSOR_IP_MAX - 1);
				print_help();
				return -1;
			}
			break;
		case 'l':
			loop_mode = 1;
			break;
		case 'c':
			count = strtol(optarg, NULL, 10);
			if (count <= 0) {
				printf("Error: count must be > 0\n");
				return -1;
			}
			break;
		default:
			printf("Invalid parameter: %c\n", ch);
			print_help();
			return -1;
		}
	}

	/* 打开设备 */
	fd = open(TSENSOR_DEVICE_PATH, O_RDONLY);
	if (fd < 0) {
		printf("Error: failed to open %s (errno=%d: %s)\n",
		       TSENSOR_DEVICE_PATH, errno, strerror(errno));
		printf("Please check if the driver is loaded\n");
		return -1;
	}

	/* 循环模式 */
	if (loop_mode) {
		printf("Loop mode: Press Ctrl+C to stop\n");
		printf("========================================\n");
		count = -1;  /* 无限循环 */
	}

	/* 读取温度值 */
	for (j = 0; count < 0 || j < count; j++) {
		if (ip_type >= 0) {
			/* 读取指定 IP */
			ret = tsensor_print_value(fd, ip_type);
			if (ret < 0) {
				close(fd);
				return -1;
			}
		} else {
			/* 读取所有 IP */
			if (loop_mode || count > 1) {
				printf("------ Round %d ------\n", j + 1);
			}
			for (i = 0; i < (int)(sizeof(tsensor_ips) / sizeof(tsensor_ips[0])); i++)
				tsensor_print_value(fd, tsensor_ips[i].type);

			if (loop_mode || count > 1) {
				printf("\n");
			}
		}

		/* 循环模式下延时 */
		if (loop_mode) {
			sleep(1);
		}
	}

	close(fd);
	return 0;
}

CONSOLE_CMD(tsensor_test, NULL, tsensor_test, CONSOLE_CMD_MODE_ALL, "t-sensor test")
