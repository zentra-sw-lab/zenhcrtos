#include <stdlib.h>
#include <stdbool.h>
#include <poll.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <math.h>
#include <sys/ioctl.h>
#include <hcuapi/input.h>
#include <hcuapi/input-event-codes.h>
#include <kernel/lib/console.h>

#define GSENSOR_PATH_LEN 256
#define GSENSOR_DEFAULT_INTERVAL_MS 200

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static pthread_t g_gsensor_thread;
static volatile bool g_gsensor_thread_running;
static volatile bool g_gsensor_thread_stop;
static bool g_gsensor_thread_created;
static unsigned int g_gsensor_interval_ms = GSENSOR_DEFAULT_INTERVAL_MS;

static bool gsensor_name_contains_sensor(const char *name)
{
	char lower[256];
	size_t i;

	for (i = 0; i < sizeof(lower) - 1 && name[i] != '\0'; i++) {
		lower[i] = (char)tolower((unsigned char)name[i]);
	}
	lower[i] = '\0';

	return strstr(lower, "sensor") != NULL;
}

static void gsensor_print_help(void)
{
	printf("***********************************\n");
	printf("gsensor test cmds help\n");
	printf("\tgsensor -l                 list sensor-like input devices\n");
	printf("\tgsensor -s -n <num>        start test with /dev/input/event<num>\n");
	printf("\tgsensor -s -n <num> -i <ms> update data every ms\n");
	printf("\tgsensor -t                 stop test\n");
	printf("***********************************\n");
}

static void gsensor_reap_thread_if_needed(void)
{
	if (g_gsensor_thread_created && !g_gsensor_thread_running) {
		pthread_join(g_gsensor_thread, NULL);
		g_gsensor_thread_created = false;
	}
}

static bool gsensor_is_sensor_device(int fd)
{
	char name[256] = "Unknown";

	if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) < 0) {
		return false;
	}

	return gsensor_name_contains_sensor(name);
}

static int gsensor_list_devices(void)
{
	DIR *dir;
	struct dirent *dp;
	int found = 0;

	dir = opendir("/dev/input");
	if (dir == NULL) {
		printf("Error: Cannot open /dev/input\n");
		return -1;
	}

	while ((dp = readdir(dir)) != NULL) {
		int fd;
		int event_num;
		char path[GSENSOR_PATH_LEN];
		char name[256] = "Unknown";

		if (sscanf(dp->d_name, "event%d", &event_num) != 1) {
			continue;
		}

		snprintf(path, sizeof(path), "/dev/input/event%d", event_num);
		fd = open(path, O_RDONLY);
		if (fd < 0) {
			continue;
		}

		if (!gsensor_is_sensor_device(fd)) {
			close(fd);
			continue;
		}

		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		printf("event%d : %s\n", event_num, name);
		close(fd);
		found++;
	}

	closedir(dir);

	if (found == 0) {
		printf("No sensor-like input device found.\n");
	}

	return 0;
}

static void gsensor_calc_attitude(long x, long y, long z,
				 double *pitch, double *yaw, double *roll)
{
	double ax = (double)x;
	double ay = (double)y;
	double az = (double)z;
	double yz_norm = sqrt((ay * ay) + (az * az));

	*pitch = atan2(-ax, yz_norm) * 180.0 / M_PI;
	*roll = atan2(ay, az) * 180.0 / M_PI;
	*yaw = 0.0;
}

static void *gsensor_poll_thread(void *arg)
{
	char path[GSENSOR_PATH_LEN];
	struct input_event event;
	struct pollfd pfd;
	char name[256] = "Unknown";
	long x = 0;
	long y = 0;
	long z = 0;
	bool has_xyz = false;
	int fd;
	int event_num = (int)(uintptr_t)arg;

	snprintf(path, sizeof(path), "/dev/input/event%d", event_num);
	fd = open(path, O_RDONLY);
	if (fd < 0) {
		printf("Cannot open %s\n", path);
		goto out;
	}

	if (!gsensor_is_sensor_device(fd)) {
		printf("%s is not a sensor-like input device\n", path);
		close(fd);
		goto out;
	}

	ioctl(fd, EVIOCGNAME(sizeof(name)), name);
	pfd.fd = fd;
	pfd.events = POLLIN | POLLRDNORM;

	printf("gsensor test started: %s [%s], interval=%u ms\n",
	       path, name, g_gsensor_interval_ms);
	printf("Note: yaw is fixed to 0.00 because accelerometer-only data cannot determine yaw.\n");

	while (!g_gsensor_thread_stop) {
		int ret = poll(&pfd, 1, 300);

		if (ret < 0) {
			printf("Poll failed on %s\n", path);
			break;
		}

		if (ret == 0) {
			continue;
		}

		if ((pfd.revents & (POLLIN | POLLRDNORM)) == 0) {
			continue;
		}

		if (read(fd, &event, sizeof(event)) != sizeof(event)) {
			continue;
		}

		if (event.type == EV_ABS) {
			switch (event.code) {
			case ABS_X:
				x = event.value;
				has_xyz = true;
				break;
			case ABS_Y:
				y = event.value;
				has_xyz = true;
				break;
			case ABS_Z:
				z = event.value;
				has_xyz = true;
				break;
			default:
				break;
			}
		} else if (event.type == EV_SYN && event.code == SYN_REPORT && has_xyz) {
			double pitch;
			double yaw;
			double roll;

			gsensor_calc_attitude(x, y, z, &pitch, &yaw, &roll);
			printf("raw[x=%ld y=%ld z=%ld] pitch=%.2f deg yaw=%.2f deg roll=%.2f deg\n",
			       x, y, z, pitch, yaw, roll);
			has_xyz = false;

			if (g_gsensor_interval_ms > 0) {
				usleep(g_gsensor_interval_ms * 1000);
			}
		}
	}

	close(fd);
	printf("gsensor test stopped: %s\n", path);

out:
	g_gsensor_thread_running = false;
	return NULL;
}

static int gsensor_start_test(int event_num, unsigned int interval_ms)
{
	gsensor_reap_thread_if_needed();

	if (g_gsensor_thread_running) {
		printf("gsensor test is already running. Please stop it first.\n");
		return -1;
	}

	if (event_num < 0) {
		printf("Please select a sensor device with -n <event_num>.\n");
		return -1;
	}

	if (interval_ms == 0) {
		interval_ms = GSENSOR_DEFAULT_INTERVAL_MS;
	}

	g_gsensor_interval_ms = interval_ms;
	g_gsensor_thread_stop = false;
	g_gsensor_thread_running = true;

	if (pthread_create(&g_gsensor_thread, NULL, gsensor_poll_thread,
			   (void *)(uintptr_t)event_num) != 0) {
		printf("Failed to create gsensor test thread.\n");
		g_gsensor_thread_running = false;
		return -1;
	}

	g_gsensor_thread_created = true;
	return 0;
}

static int gsensor_stop_test(void)
{
	gsensor_reap_thread_if_needed();

	if (!g_gsensor_thread_created || !g_gsensor_thread_running) {
		printf("gsensor test is not running.\n");
		return -1;
	}

	g_gsensor_thread_stop = true;
	pthread_join(g_gsensor_thread, NULL);
	g_gsensor_thread_created = false;

	return 0;
}

static int gsensor_test_cmd(int argc, char *argv[])
{
	char ch;
	bool do_list = false;
	bool do_start = false;
	bool do_stop = false;
	unsigned long interval_ms = GSENSOR_DEFAULT_INTERVAL_MS;
	int event_num = -1;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hlsti:n:")) != EOF) {
		switch (ch) {
		case 'h':
			gsensor_print_help();
			return 0;
		case 'l':
			do_list = true;
			break;
		case 's':
			do_start = true;
			break;
		case 't':
			do_stop = true;
			break;
		case 'i':
			interval_ms = strtoul(optarg, NULL, 10);
			break;
		case 'n':
			event_num = (int)strtol(optarg, NULL, 10);
			break;
		default:
			printf("Invalid parameter %c\n", ch);
			gsensor_print_help();
			return -1;
		}
	}

	if (do_list) {
		return gsensor_list_devices();
	}

	if (do_stop) {
		return gsensor_stop_test();
	}

	if (do_start) {
		return gsensor_start_test(event_num, (unsigned int)interval_ms);
	}

	gsensor_print_help();
	return -1;
}

CONSOLE_CMD(gsensor, NULL, gsensor_test_cmd, CONSOLE_CMD_MODE_SELF,
	    "gsensor input-event test")
