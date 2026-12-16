#include <unistd.h>
#include <stdlib.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif
#include "lvgl/lvgl.h"

#define MAX_INPUT_DEVICES 10
#define MAX_INPUT_MSG_QUEUE 5

typedef struct {
	int w;
	int h;
	int h_invert;
	int v_invert;
} tp_info_t;

typedef struct tp_input {
	int x;
	int y;
	int status;
	bool event_ready;
} tp_input_t;

static tp_info_t g_tp_info = { 0 };
static tp_input_t g_tp_input = { 0 };

extern bool action_get_key_disable(void);

#ifdef __linux__
#define DTS_TOUCHPAD_INFO_PATH "/proc/device-tree/tp-info"
static int fdt_get_property_u_32_index(const char *path)
{
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;
	uint8_t buf[4];
	if (read(fd, buf, 4) != 4) {
		close(fd);
		return -1;
	}
	close(fd);
	return buf[0] << 24 | buf[1] << 16 | buf[2] << 8 | buf[3];
}

static int get_tp_info(tp_info_t *tp)
{
	tp->w = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/width");
	tp->h = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/height");
	tp->h_invert = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/h-invert");
	tp->v_invert = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/v-invert");
	return 0;
}
#else
#include <kernel/lib/fdt_api.h>
static int get_tp_info(tp_info_t *tp)
{
	int np = fdt_get_node_offset_by_path("/hcrtos/tp-info/");
	if (np < 0) {
		return -1;
	}

	fdt_get_property_u_32_index(np, "width", 0, (u32 *)&(tp->w));
	fdt_get_property_u_32_index(np, "height", 0, (u32 *)&(tp->h));
	fdt_get_property_u_32_index(np, "h-invert", 0, (u32 *)&(tp->h_invert));
	fdt_get_property_u_32_index(np, "v-invert", 0, (u32 *)&(tp->v_invert));
	return 0;
}
#endif

static int pointer_handler(struct input_event *e)
{
	switch (e->type) {
	case EV_REL:
		if (e->code == REL_X)
			g_tp_input.x += e->value;
		else if (e->code == REL_Y)
			g_tp_input.y += e->value;
		break;
	case EV_ABS:
		if (e->code == ABS_X) {
			g_tp_input.x = e->value;
		} else if (e->code == ABS_Y) {
			g_tp_input.y = e->value;
		} else if (e->code == ABS_MT_POSITION_X) {
			if (g_tp_info.h_invert) {
				/* Horizontal flipping of coord axis, update its axis */
				g_tp_input.x = g_tp_info.w - 1 - e->value;
			} else {
				g_tp_input.x = e->value;
			}
		} else if (e->code == ABS_MT_POSITION_Y) {
			if (g_tp_info.v_invert) {
				g_tp_input.y = g_tp_info.h - 1 - e->value;
			} else {
				g_tp_input.y = e->value;
			}
		} else if (e->code == ABS_MT_TRACKING_ID) {
			if (e->value == -1)
				g_tp_input.status = LV_INDEV_STATE_REL;
			else if (e->value == 0)
				g_tp_input.status = LV_INDEV_STATE_PR;
		}
		break;
	case EV_KEY:
		if (e->code == BTN_MOUSE || e->code == BTN_TOUCH) {
			if (e->value == 0)
				g_tp_input.status = LV_INDEV_STATE_REL;
			else if (e->value == 1)
				g_tp_input.status = LV_INDEV_STATE_PR;
		}
		break;
	default:
		return -1;
	}

	g_tp_input.event_ready = true;

	return 0;
}

static void *ui_input_pointer_task(void *arg)
{
	struct pollfd pfd;
	uint8_t path[32];
	int fd;
	char name[128] = "Unknown";
	struct input_event in;
	int i;

	for (i = 0; i < MAX_INPUT_DEVICES; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, O_RDONLY);
		if (fd < 0)
			break;

		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		if (!strstr(name, "tp")) {
			close(fd);
		} else {
			break;
		}
	}

	if (i == MAX_INPUT_DEVICES || fd < 0)
		return NULL;

	pfd.fd = fd;
	pfd.events = POLLIN | POLLRDNORM;
	while (1) {
		if (poll(&pfd, 1, -1) <= 0)
			continue;
		if (pfd.revents == 0)
			continue;
		if (read(fd, &in, sizeof(struct input_event)) != sizeof(struct input_event))
			continue;

		if (action_get_key_disable()) {
			continue;
		}

		pointer_handler(&in);
	}

	close(fd);
	return 0;
}

static int map(int x, int in_min, int in_max, int out_min, int out_max)
{
	return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

static void ui_input_pointer_read(lv_indev_drv_t *indev_drv, lv_indev_data_t *data)
{
	static int map_x;
	static int map_y;

	if (g_tp_input.event_ready) {
		if (g_tp_info.w && g_tp_info.h) {
			map_x = map(g_tp_input.x, 0, g_tp_info.w, 0, indev_drv->disp->driver->hor_res);
			map_y = map(g_tp_input.y, 0, g_tp_info.h, 0, indev_drv->disp->driver->ver_res);
		} else {
			map_x = g_tp_input.x;
			map_y = g_tp_input.y;
		}
		
		if (data->point.x < 0)
		map_x = 0;
		if (data->point.y < 0)
		map_y = 0;
		if (data->point.x >= indev_drv->disp->driver->hor_res)
		map_x = indev_drv->disp->driver->hor_res - 1;
		if (data->point.y >= indev_drv->disp->driver->ver_res)
		map_y = indev_drv->disp->driver->ver_res - 1;

		g_tp_input.event_ready = false;
	}

	data->point.x = map_x;
	data->point.y = map_y;
	data->state = g_tp_input.status;
}

__attribute__((weak)) void ui_input_pointer_init(void)
{
	static lv_indev_drv_t point_driver;
	static lv_indev_t *indev_point;
	pthread_t thread_id = 0;
	pthread_attr_t attr;

	get_tp_info(&g_tp_info);

	lv_indev_drv_init(&point_driver);
	point_driver.type = LV_INDEV_TYPE_POINTER;
	point_driver.read_cb = ui_input_pointer_read;
	indev_point = lv_indev_drv_register(&point_driver);

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	assert(pthread_create(&thread_id, &attr, ui_input_pointer_task, NULL) == 0);
	pthread_attr_destroy(&attr);
}
