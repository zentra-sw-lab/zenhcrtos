#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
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
#include "app/actions_public.h"

#define MAX_INPUT_DEVICES 10
#define MAX_INPUT_MSG_QUEUE 5

typedef struct {
	int w;
	int h;
	int h_invert;
	int v_invert;
	int rotation;  /* 旋转角度: 0, 90, 180, 270 */
} tp_info_t;

typedef struct tp_input {
	int x;
	int y;
	int status;
	bool event_ready;
} tp_input_t;

static tp_info_t g_tp_info = { 0 };
static tp_input_t g_tp_input = { 0 };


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
	tp->rotation = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/rotation");
	if (tp->rotation < 0)
		tp->rotation = 0;  /* 默认无旋转 */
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
	if (fdt_get_property_u_32_index(np, "rotation", 0, (u32 *)&(tp->rotation)) != 0)
		tp->rotation = 0;  /* 默认无旋转 */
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

		if (actions_get_key_disable()) {
			continue;
		}

		pointer_handler(&in);
	}

	close(fd);
	return 0;
}

static int map(int x, int in_min, int in_max, int out_min, int out_max)
{
	if (in_max == in_min)
		return out_min;
	return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

/* 坐标旋转函数
 * tp_x, tp_y: 触摸屏原始坐标
 * tp_w, tp_h: 触摸屏宽高
 * ui_w, ui_h: UI宽高
 * rotation: 旋转角度 (0, 90, 180, 270)
 * out_x, out_y: 输出旋转后的坐标
 */
static void rotate_coordinate(int tp_x, int tp_y, int tp_w, int tp_h,
			       int ui_w, int ui_h, int rotation,
			       int *out_x, int *out_y)
{
	int mapped_x, mapped_y;
	
	switch (rotation) {
	case 0:
		/* 无旋转 */
		mapped_x = map(tp_x, 0, tp_w, 0, ui_w);
		mapped_y = map(tp_y, 0, tp_h, 0, ui_h);
		*out_x = mapped_x;
		*out_y = mapped_y;
		break;
	case 90:
		/* 90度顺时针旋转: 触摸屏横屏 -> UI竖屏
		 * 触摸屏x轴(0-tp_w)映射到UI y轴(ui_h-1到0)
		 * 触摸屏y轴(0-tp_h)映射到UI x轴(0到ui_w)
		 */
		mapped_x = map(tp_y, 0, tp_h, 0, ui_w);
		mapped_y = map(tp_x, 0, tp_w, ui_h - 1, 0);
		*out_x = mapped_x;
		*out_y = mapped_y;
		break;
	case 180:
		/* 180度旋转 */
		mapped_x = map(tp_x, 0, tp_w, ui_w - 1, 0);
		mapped_y = map(tp_y, 0, tp_h, ui_h - 1, 0);
		*out_x = mapped_x;
		*out_y = mapped_y;
		break;
	case 270:
		/* 270度顺时针旋转(或90度逆时针)
		 * 触摸屏x轴(0-tp_w)映射到UI y轴(0到ui_h)
		 * 触摸屏y轴(0-tp_h)映射到UI x轴(ui_w-1到0)
		 */
		mapped_x = map(tp_y, 0, tp_h, ui_w - 1, 0);
		mapped_y = map(tp_x, 0, tp_w, 0, ui_h);
		*out_x = mapped_x;
		*out_y = mapped_y;
		break;
	default:
		/* 默认无旋转 */
		mapped_x = map(tp_x, 0, tp_w, 0, ui_w);
		mapped_y = map(tp_y, 0, tp_h, 0, ui_h);
		*out_x = mapped_x;
		*out_y = mapped_y;
		break;
	}
}

#if LVGL_VERSION_MAJOR >= 9
static void ui_input_pointer_read(lv_indev_t *indev, lv_indev_data_t *data)
#else
static void ui_input_pointer_read(lv_indev_drv_t *indev_drv, lv_indev_data_t *data)
#endif
{
	static int map_x;
	static int map_y;
#if LVGL_VERSION_MAJOR >= 9
	int ui_w = lv_display_get_horizontal_resolution(NULL);
	int ui_h = lv_display_get_vertical_resolution(NULL);
#else
	int ui_w = indev_drv->disp->driver->hor_res;
	int ui_h = indev_drv->disp->driver->ver_res;
#endif

	if (g_tp_input.event_ready) {
		if (g_tp_info.w && g_tp_info.h) {
			/* 如果触摸屏和UI方向不一致，应用旋转 */
			if (g_tp_info.rotation != 0) {
				rotate_coordinate(g_tp_input.x, g_tp_input.y,
						g_tp_info.w, g_tp_info.h,
						ui_w, ui_h, g_tp_info.rotation,
						&map_x, &map_y);
			} else {
				/* 无旋转，直接映射 */
				map_x = map(g_tp_input.x, 0, g_tp_info.w, 0, ui_w);
				map_y = map(g_tp_input.y, 0, g_tp_info.h, 0, ui_h);
			}
		} else {
			map_x = g_tp_input.x;
			map_y = g_tp_input.y;
		}
		
		/* 边界检查 */
		if (map_x < 0)
			map_x = 0;
		if (map_y < 0)
			map_y = 0;
		if (map_x >= ui_w)
			map_x = ui_w - 1;
		if (map_y >= ui_h)
			map_y = ui_h - 1;

		g_tp_input.event_ready = false;
	}

	data->point.x = map_x;
	data->point.y = map_y;
	data->state = g_tp_input.status;
}

void ui_input_pointer_init(void)
{
	static lv_indev_t *indev_point;
	pthread_t thread_id = 0;
	pthread_attr_t attr;

	get_tp_info(&g_tp_info);

#if LVGL_VERSION_MAJOR >= 9
	indev_point = lv_indev_create();
	lv_indev_set_type(indev_point, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(indev_point, ui_input_pointer_read);
#else
	static lv_indev_drv_t point_driver;
	lv_indev_drv_init(&point_driver);
	point_driver.type = LV_INDEV_TYPE_POINTER;
	point_driver.read_cb = ui_input_pointer_read;
	indev_point = lv_indev_drv_register(&point_driver);
#endif

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if(pthread_create(&thread_id, &attr, ui_input_pointer_task, NULL) != 0) {
		printf("pthread_create ui_input_pointer_task error!!!\n");
	}
	
	pthread_attr_destroy(&attr);
}
