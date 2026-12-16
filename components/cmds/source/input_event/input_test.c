#include <stdlib.h>
#include <stdbool.h>
#include <poll.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <dirent.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <hcuapi/input.h>
#include <kernel/lib/console.h>

#define INPUT_PATH_LEN 512

struct input_test_ctx {
	int event_num;
	char path[INPUT_PATH_LEN];
};

static pthread_t g_input_thread;
static volatile bool g_input_thread_running;
static volatile bool g_input_thread_stop;
static bool g_input_thread_created;

static void print_help(void)
{
	printf("***********************************\n");
	printf("input test cmds help\n");
	printf("\tinput -l            list input devices\n");
	printf("\tinput -i <n>        start polling /dev/input/event<n>\n");
	printf("\tinput -t            stop current polling task\n");
	printf("***********************************\n");
}

static void input_test_reap_thread_if_needed(void)
{
	if (g_input_thread_created && !g_input_thread_running) {
		pthread_join(g_input_thread, NULL);
		g_input_thread_created = false;
	}
}

static int input_list_devices(void)
{
	DIR *dir;
	struct dirent *dp;
	int count = 0;

	dir = opendir("/dev/input");
	if (dir == NULL) {
		printf("Error: Cannot open /dev/input\n");
		return -1;
	}

	while ((dp = readdir(dir)) != NULL) {
		int fd;
		char path[INPUT_PATH_LEN];
		char name[256] = "Unknown";

		if (strncmp(dp->d_name, "event", 5) != 0) {
			continue;
		}

		snprintf(path, sizeof(path), "/dev/input/%s", dp->d_name);
		fd = open(path, O_RDONLY);
		if (fd < 0) {
			printf("%s : open failed\n", path);
			continue;
		}

		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		printf("[%d] %s : %s\n", count, path, name);
		close(fd);
		count++;
	}

	closedir(dir);

	if (count == 0) {
		printf("No input event device found.\n");
	}

	return 0;
}

static void *input_poll_thread(void *arg)
{
	struct input_test_ctx *ctx = (struct input_test_ctx *)arg;
	struct input_event event;
	struct pollfd pfd;
	char name[256] = "Unknown";
	int fd;

	fd = open(ctx->path, O_RDONLY);
	if (fd < 0) {
		printf("Cannot open %s\n", ctx->path);
		goto out;
	}

	pfd.fd = fd;
	pfd.events = POLLIN | POLLRDNORM;

	ioctl(fd, EVIOCGNAME(sizeof(name)), name);
	printf("Input polling started: %s [%s]\n", ctx->path, name);

	while (!g_input_thread_stop) {
		int ret = poll(&pfd, 1, 300);

		if (ret < 0) {
			printf("Poll failed on %s\n", ctx->path);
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

		printf("[%s] type:%d, code:%d, value:0x%lx\n",
		       ctx->path, event.type, event.code, event.value);
	}

	close(fd);
	printf("Input polling stopped: %s\n", ctx->path);

out:
	g_input_thread_running = false;
	free(ctx);
	return NULL;
}

static int input_start_poll(int event_num)
{
	struct input_test_ctx *ctx;

	input_test_reap_thread_if_needed();

	if (g_input_thread_running) {
		printf("Input polling is already running. Please stop it first.\n");
		return -1;
	}

	ctx = malloc(sizeof(*ctx));
	if (ctx == NULL) {
		printf("No memory for input polling task.\n");
		return -1;
	}

	memset(ctx, 0, sizeof(*ctx));
	ctx->event_num = event_num;
	snprintf(ctx->path, sizeof(ctx->path), "/dev/input/event%d", event_num);

	g_input_thread_stop = false;
	g_input_thread_running = true;

	if (pthread_create(&g_input_thread, NULL, input_poll_thread, ctx) != 0) {
		printf("Failed to create input polling task.\n");
		g_input_thread_running = false;
		free(ctx);
		return -1;
	}

	g_input_thread_created = true;
	return 0;
}

static int input_stop_poll(void)
{
	input_test_reap_thread_if_needed();

	if (!g_input_thread_created || !g_input_thread_running) {
		printf("Input polling task is not running.\n");
		return -1;
	}

	g_input_thread_stop = true;
	pthread_join(g_input_thread, NULL);
	g_input_thread_created = false;

	return 0;
}

static int input_test(int argc, char *argv[])
{
	long tmp;
	int event_num = -1;
	bool do_list = false;
	bool do_stop = false;
	char ch;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hli:t")) != EOF) {
		switch (ch) {
		case 'h':
			print_help();
			return 0;
		case 'l':
			do_list = true;
			break;
		case 'i':
			tmp = strtoll(optarg, NULL, 10);
			event_num = (int)tmp;
			break;
		case 't':
			do_stop = true;
			break;
		default:
			printf("Invalid parameter %c\r\n", ch);
			print_help();
			return -1;
		}
	}

	if (do_list) {
		return input_list_devices();
	}

	if (do_stop) {
		return input_stop_poll();
	}

	if (event_num >= 0) {
		return input_start_poll(event_num);
	}

	print_help();
	return -1;
}

CONSOLE_CMD(input, NULL, input_test, CONSOLE_CMD_MODE_SELF, "input test with list/start/stop polling")

