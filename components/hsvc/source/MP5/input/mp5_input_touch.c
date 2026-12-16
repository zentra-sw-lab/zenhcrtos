#ifdef __HCRTOS__
#include <generated/br2_autoconf.h>
#endif
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <math.h>
#ifdef __HCRTOS__
#include <sched.h>
#endif
#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif
#include <stdbool.h>
#include <string.h>
#include "hsvc_mp5_input.h"
#include "mp5_input_internal.h"
/* adc_tp ioctl ABI: independent of application headers. */
struct hc_adc_tp_calib { int32_t x_min_raw,x_max_raw,y_min_raw,y_max_raw; };
struct hc_adc_tp_raw { int32_t raw_x,raw_y; };
#define EVIOCADC_TP_SET_CALIB _IOW('E',0xb0,struct hc_adc_tp_calib)
#define EVIOCADC_TP_GET_RAW _IOR('E',0xb1,struct hc_adc_tp_raw)
#define MAX_INPUT_DEVICES 10
#define MAX_INPUT_MSG_QUEUE 5
#define TOUCH_RELEASE_TIMEOUT_MS 80
#define GT911_PRESS_WATCHDOG_MS 2000
#define TOUCH_SCROLL_LIMIT_PX 24
#define TOUCH_GESTURE_LIMIT_PX 70
#define TOUCH_SCROLL_THROW 6

#if defined(CONFIG_HC_GT911) && (CONFIG_HC_GT911)
#define UI_POINTER_USE_GT911 1
#else
#define UI_POINTER_USE_GT911 0
#endif
#if defined(CONFIG_HC_ADC_TP) && (CONFIG_HC_ADC_TP)
#define UI_POINTER_USE_ADC_TP 1
#else
#define UI_POINTER_USE_ADC_TP 0
#endif
#define TP_INPUT_DEBUG 0
#if TP_INPUT_DEBUG
#define TP_INPUT_DBG(fmt, ...) printf("[TP-APP] " fmt "\n", ##__VA_ARGS__)
#else
#define TP_INPUT_DBG(fmt, ...) do {} while (0)
#endif
/* ????????????1=??????????????????/????/????????? 0 */

/* Default touch calibration raw range (used when Property has no saved value) */
#define TP_DEFAULT_X_MIN_RAW 57
#define TP_DEFAULT_X_MAX_RAW 171
#define TP_DEFAULT_Y_MIN_RAW 25
#define TP_DEFAULT_Y_MAX_RAW 198

typedef struct {
	int w;
	int h;
	int h_invert;
	int v_invert;
	int app_x_invert; /* Application-only X inversion for Goodix touch */
	int swap_xy;  /* Whether to swap X/Y axes: 1=swap, 0=no swap */
	int mapped_in_driver; /* 1: adc_tp ????????????? w??h?????????????? LVGL ???? */
} tp_info_t;

typedef struct tp_input {
	int x;
	int y;
	int status;
	bool event_ready;
} tp_input_t;

/* Touch calibration parameters from Property */
typedef struct PointerInputState {
    struct Calibration {
        int g_tp_x_min_raw;
        int g_tp_x_max_raw;
        int g_tp_y_min_raw;
        int g_tp_y_max_raw;
        tp_info_t g_tp_info;
    } calibration;

    struct Sample {
        int g_tp_raw_x;
        int g_tp_raw_y;
        tp_input_t g_tp_input;
        int g_tp_press_coords_valid;
    } sample;

    struct Filter {
        int s_last_panel_x;
        int s_last_panel_y;
        int s_reject_cx;
        int s_reject_cy;
        int s_reject_cnt;
    } filter;

    struct Diagnostics {
        unsigned int s_debug_touch_seq;
        int s_debug_first_reset_cnt;
        int s_debug_reject_cnt;
        int s_debug_far_reject_cnt;
        int s_debug_escape_cnt;
        int s_debug_max_dx;
        int s_debug_max_dy;
    } diagnostics;
} PointerInputState;

static PointerInputState s_pointer_input = {
    { TP_DEFAULT_X_MIN_RAW, TP_DEFAULT_X_MAX_RAW, TP_DEFAULT_Y_MIN_RAW, TP_DEFAULT_Y_MAX_RAW, { 0 } },
    { -1, -1, { 0 }, 0 },
    { -1, -1, 0, 0, 0 },
    { 0 },
};

#define g_tp_x_min_raw s_pointer_input.calibration.g_tp_x_min_raw
#define g_tp_x_max_raw s_pointer_input.calibration.g_tp_x_max_raw
#define g_tp_y_min_raw s_pointer_input.calibration.g_tp_y_min_raw
#define g_tp_y_max_raw s_pointer_input.calibration.g_tp_y_max_raw
#define g_tp_info s_pointer_input.calibration.g_tp_info
#define g_tp_raw_x s_pointer_input.sample.g_tp_raw_x
#define g_tp_raw_y s_pointer_input.sample.g_tp_raw_y
#define g_tp_input s_pointer_input.sample.g_tp_input
#define g_tp_press_coords_valid s_pointer_input.sample.g_tp_press_coords_valid
#define s_last_panel_x s_pointer_input.filter.s_last_panel_x
#define s_last_panel_y s_pointer_input.filter.s_last_panel_y
#define s_reject_cx s_pointer_input.filter.s_reject_cx
#define s_reject_cy s_pointer_input.filter.s_reject_cy
#define s_reject_cnt s_pointer_input.filter.s_reject_cnt
#define s_debug_touch_seq s_pointer_input.diagnostics.s_debug_touch_seq
#define s_debug_first_reset_cnt s_pointer_input.diagnostics.s_debug_first_reset_cnt
#define s_debug_reject_cnt s_pointer_input.diagnostics.s_debug_reject_cnt
#define s_debug_far_reject_cnt s_pointer_input.diagnostics.s_debug_far_reject_cnt
#define s_debug_escape_cnt s_pointer_input.diagnostics.s_debug_escape_cnt
#define s_debug_max_dx s_pointer_input.diagnostics.s_debug_max_dx
#define s_debug_max_dy s_pointer_input.diagnostics.s_debug_max_dy

/* ????????????????????????????????????????????????????? 690,449 ?????? */
#define TP_OUTLIER_MAX_PX       30
#define TP_OUTLIER_FAR_PX       120
#define TP_OUTLIER_ESCAPE_CNT   3
#define TP_FIRST_STABLE_PX      30
#define TP_FIRST_STABLE_CNT     2

static void touch_debug_filter_reset(void)
{
	s_debug_first_reset_cnt = 0;
	s_debug_reject_cnt = 0;
	s_debug_far_reject_cnt = 0;
	s_debug_escape_cnt = 0;
	s_debug_max_dx = 0;
	s_debug_max_dy = 0;
}

static void touch_panel_filter_reset(void)
{
	s_last_panel_x = -1;
	s_last_panel_y = -1;
	s_reject_cnt = 0;

}

static void touch_panel_commit(int x, int y)
{
	s_last_panel_x = x;
	s_last_panel_y = y;
	g_tp_input.x = x;
	g_tp_input.y = y;
	g_tp_press_coords_valid = 1;
	s_reject_cnt = 0;
}

static void touch_on_release(void)
{
	g_tp_input.status = MP5_TOUCH_UP;
	/* [问题:滑动语言列表概率性误选] 抬手保留最后有效触点：快速滑动时
	 * "移动+抬起"事件可能都落在两次 LVGL 采样之间，若此处清零坐标/
	 * 置无效，抬手采样点会回退到上一次已消费的旧坐标，上层无法用
	 * 按下→抬起位移识别滑动手势。抬手读点上报后由 ui_input_pointer_read
	 * 统一 touch_clear_coords() 清理坐标与按压滤波状态 */
	g_tp_press_coords_valid = 1;
	g_tp_input.event_ready = true;
}
static void touch_on_press(void)
{

	if (g_tp_input.status != MP5_TOUCH_DOWN)
		touch_debug_filter_reset();
	g_tp_input.status = MP5_TOUCH_DOWN;
}

#ifdef __linux__
#define DTS_TOUCHPAD_INFO_PATH "/proc/device-tree/tp-info"
#define DTS_GOODIX_APP_X_INVERT_PATH "/proc/device-tree/hcrtos/goodix_ts@5d/app-x-invert"
#define DTS_GOODIX_APP_X_INVERT_FALLBACK_PATH "/proc/device-tree/goodix_ts@5d/app-x-invert"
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
#if defined(CONFIG_HC_GT911) && CONFIG_HC_GT911
	tp->app_x_invert = fdt_get_property_u_32_index(DTS_GOODIX_APP_X_INVERT_PATH);
	if (tp->app_x_invert < 0)
		tp->app_x_invert = fdt_get_property_u_32_index(DTS_GOODIX_APP_X_INVERT_FALLBACK_PATH);
	if (tp->app_x_invert < 0)
		tp->app_x_invert = 0;
#endif
	tp->swap_xy = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/swap-xy");
	tp->mapped_in_driver = UI_POINTER_USE_GT911 ? 1 : 0;
	{
		int mi = fdt_get_property_u_32_index(DTS_TOUCHPAD_INFO_PATH "/mapped-in-driver");
		if (mi != -1)
			tp->mapped_in_driver = mi;
	}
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
	tp->app_x_invert = 0;
#if defined(CONFIG_HC_GT911) && CONFIG_HC_GT911
	{
		int goodix_np = fdt_get_node_offset_by_path("/hcrtos/goodix_ts@5d/");
		if (goodix_np >= 0) {
			u32 app_x_invert = 1;
			tp->app_x_invert = 1;
			if (fdt_get_property_u_32_index(goodix_np, "app-x-invert", 0, &app_x_invert) == 0)
				tp->app_x_invert = (int)app_x_invert;
		}
	}
#endif
	fdt_get_property_u_32_index(np, "swap-xy", 0, (u32 *)&(tp->swap_xy));
	{
		u32 mi = 0;
		if (fdt_get_property_u_32_index(np, "mapped-in-driver", 0, &mi) == 0)
			tp->mapped_in_driver = (int)mi;
		else
			tp->mapped_in_driver = 0;
	}
	return 0;
}
#endif

/* Coordinate calibration parameters - based on driver layer output coordinates and upper layer application coordinates
 * Note: X and Y axes are reversed in the driver layer, so driver X actually corresponds to screen Y, driver Y to screen X
 *
 * Driver output coordinates -> Upper layer application coordinates (target)
 * Top-left: driver output x=789, y=85 -> upper x=10, y=0 (should be 0, 0)
 * Bottom-left: driver output x=314, y=88 -> upper x=1023, y=0 (should be 0, 599)
 * Top-right: driver output x=794, y=533 -> upper x=0, y=591 (should be 1023, 0)
 * Bottom-right: driver output x=319, y=533 -> upper x=1012, y=591 (should be 1023, 599)
 *
 * Analysis (considering X and Y axes reversed):
 * Driver X (actually screen Y): 794 and 314, should map to 0 and 599
 *   - 794 should map to 0, 314 should map to 599 (reversed)
 * Driver Y (actually screen X): 88 and 533, should map to 0 and 1023
 *   - 88 should map to 0, 533 should map to 1023 (not reversed)
 */
/* Recalibrate 800x480 screen based on actual print information:
 * Top-left: ABS_X=612, ABS_Y=68 ?? expected (0, 0)
 * Bottom-left: ABS_X=226, ABS_Y=70 ?? expected (0, 480)
 * Top-right: ABS_X=632, ABS_Y=411 ?? expected (800, 0)
 * Bottom-right: ABS_X=234, ABS_Y=409 ?? expected (800, 480)
 *
 * When swap_xy=1:
 * - ABS_X ?? screen Y coordinate
 * - ABS_Y ?? screen X coordinate
 *
 * X axis (Y direction): ABS_X=612(top-left)->0, ABS_X=226(bottom-left)->480
 * Y axis (X direction): ABS_Y=68(left)->0, ABS_Y=411(right)->800
 */
/* Load touch calibration from Property (implemented in actions_idd_setting_calibraction.cpp) */


#if !defined(__linux__) && UI_POINTER_USE_ADC_TP
static int adc_tp_open_ioctl_device(void)
{
	static int s_adc_tp_fd = -1;
	int i;

	if (s_adc_tp_fd >= 0)
		return s_adc_tp_fd;

	for (i = 0; i < MAX_INPUT_DEVICES; i++) {
		char path[32];
		char name[128] = "";
		int fd;

		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, O_RDWR);
		if (fd < 0)
			continue;

		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		if (strstr(name, "adc_tp")) {
			s_adc_tp_fd = fd;
			return s_adc_tp_fd;
		}

		close(fd);
	}

	return -1;
}

static int adc_tp_sync_calib_to_driver_if_needed(void)
{
	int fd = adc_tp_open_ioctl_device();
	struct hc_adc_tp_calib c;

	if (fd < 0)
		return -1;

	c.x_min_raw = g_tp_x_min_raw;
	c.x_max_raw = g_tp_x_max_raw;
	c.y_min_raw = g_tp_y_min_raw;
	c.y_max_raw = g_tp_y_max_raw;
	return ioctl(fd, EVIOCADC_TP_SET_CALIB, &c);
}
#elif UI_POINTER_USE_ADC_TP
static int adc_tp_sync_calib_to_driver_if_needed(void) { return 0; }
#endif
/* Update touch calibration parameters (called from calibration interface) */
static void touch_set_calibration(int x_min, int x_max, int y_min, int y_max)
{
	g_tp_x_min_raw = x_min;
	g_tp_x_max_raw = x_max;
	g_tp_y_min_raw = y_min;
	g_tp_y_max_raw = y_max;
#if UI_POINTER_USE_ADC_TP
	adc_tp_sync_calib_to_driver_if_needed();
#endif
}

/* Get current raw touch coordinates (for calibration) */
static void touch_get_raw_coords(int *x, int *y)
{
#if !defined(__linux__) && UI_POINTER_USE_ADC_TP
	{
		int fd = adc_tp_open_ioctl_device();
		struct hc_adc_tp_raw raw;

		if (fd >= 0 && ioctl(fd, EVIOCADC_TP_GET_RAW, &raw) == 0) {
			*x = raw.raw_x;
			*y = raw.raw_y;
			return;
		}
	}
#endif
	*x = g_tp_raw_x;
	*y = g_tp_raw_y;
}

/* ?? SYN_REPORT ??????? raw ???????????? ABS_X ?? ABS_Y ??????????????+?????? LVGL */
static void touch_apply_mapped_from_raw(void)
{
#if UI_POINTER_USE_GT911
	int x = g_tp_raw_x;
	int y = g_tp_raw_y;
	int mw = g_tp_info.w > 1 ? g_tp_info.w - 1 : 1;
	int mh = g_tp_info.h > 1 ? g_tp_info.h - 1 : 1;
	if (g_tp_info.h_invert)
		x = mw - x;
	if (g_tp_info.v_invert)
		y = mh - y;
	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	if (x > mw)
		x = mw;
	if (y > mh)
		y = mh;
	if (g_tp_info.app_x_invert)
		x = mw - x;
	g_tp_input.x = x;
	g_tp_input.y = y;
	return;
#else
	if (g_tp_info.mapped_in_driver) {
		int x = g_tp_raw_x;
		int y = g_tp_raw_y;
		int mw = g_tp_info.w > 1 ? g_tp_info.w - 1 : 1;
		int mh = g_tp_info.h > 1 ? g_tp_info.h - 1 : 1;
		if (x < 0)
			x = 0;
		if (y < 0)
			y = 0;
		if (x > mw)
			x = mw;
		if (y > mh)
			y = mh;
		if (g_tp_info.app_x_invert)
			x = mw - x;
		g_tp_input.x = x;
		g_tp_input.y = y;
		return;
	}
	int x_range = g_tp_x_max_raw - g_tp_x_min_raw;
	int y_range = g_tp_y_max_raw - g_tp_y_min_raw;
	if (x_range <= 0 || y_range <= 0)
		return;
	int raw_x = g_tp_raw_x;
	int raw_y = g_tp_raw_y;
	if (raw_x < g_tp_x_min_raw)
		raw_x = g_tp_x_min_raw;
	if (raw_x > g_tp_x_max_raw)
		raw_x = g_tp_x_max_raw;
	if (raw_y < g_tp_y_min_raw)
		raw_y = g_tp_y_min_raw;
	if (raw_y > g_tp_y_max_raw)
		raw_y = g_tp_y_max_raw;
	if (g_tp_info.swap_xy) {
		g_tp_input.y = (g_tp_x_max_raw - raw_x) * (g_tp_info.h - 1) / x_range;
		g_tp_input.x = (raw_y - g_tp_y_min_raw) * (g_tp_info.w - 1) / y_range;
	} else {
		g_tp_input.x = (g_tp_x_max_raw - raw_x) * (g_tp_info.w - 1) / x_range;
		g_tp_input.y = (raw_y - g_tp_y_min_raw) * (g_tp_info.h - 1) / y_range;
	}
#if defined(CONFIG_HC_GT911) && CONFIG_HC_GT911
	if (g_tp_info.app_x_invert) {
		int max_x = g_tp_info.w > 1 ? g_tp_info.w - 1 : 1;
		g_tp_input.x = max_x - g_tp_input.x;
	}
#endif
#endif
}
static void touch_clear_coords(void)
{
	g_tp_input.x = 0;
	g_tp_input.y = 0;
	g_tp_press_coords_valid = 0;
	touch_panel_filter_reset();
}

static void touch_syn_apply_if_ready(void)
{
	int nx, ny;
#if !UI_POINTER_USE_GT911
	int dx, dy;
#endif

	if (g_tp_raw_x < 0 || g_tp_raw_y < 0)
		return;
	touch_apply_mapped_from_raw();
	nx = g_tp_input.x;
	ny = g_tp_input.y;

#if UI_POINTER_USE_GT911
	touch_panel_commit(nx, ny);
	return;
#else
	if (s_last_panel_x < 0) {
		int cdx = nx - s_reject_cx;
		int cdy = ny - s_reject_cy;
		if (cdx < 0)
			cdx = -cdx;
		if (cdy < 0)
			cdy = -cdy;
		if (s_reject_cnt == 0 || cdx > TP_FIRST_STABLE_PX ||
		    cdy > TP_FIRST_STABLE_PX) {
			if (s_reject_cnt == 0)
				cdx = cdy = 0;
			s_reject_cx = nx;
			s_reject_cy = ny;
			s_reject_cnt = 1;
			s_debug_first_reset_cnt++;
		} else {
			s_reject_cnt++;
		}
		if (s_reject_cnt < TP_FIRST_STABLE_CNT) {
			g_tp_press_coords_valid = 0;
			return;
		}
		touch_panel_commit(nx, ny);
		return;
	}

	dx = nx - s_last_panel_x;
	dy = ny - s_last_panel_y;
	if (dx < 0)
		dx = -dx;
	if (dy < 0)
		dy = -dy;
	if (dx > s_debug_max_dx)
		s_debug_max_dx = dx;
	if (dy > s_debug_max_dy)
		s_debug_max_dy = dy;
	if (dx > TP_OUTLIER_MAX_PX || dy > TP_OUTLIER_MAX_PX) {
		int cdx = nx - s_reject_cx;
		int cdy = ny - s_reject_cy;
		if (dx > TP_OUTLIER_FAR_PX || dy > TP_OUTLIER_FAR_PX) {
			s_debug_far_reject_cnt++;
			s_reject_cnt = 0;
			g_tp_input.x = s_last_panel_x;
			g_tp_input.y = s_last_panel_y;
			g_tp_press_coords_valid = 1;
			return;
		}

		if (cdx < 0)
			cdx = -cdx;
		if (cdy < 0)
			cdy = -cdy;
		if (s_reject_cnt == 0 || cdx > TP_OUTLIER_MAX_PX / 2 ||
		    cdy > TP_OUTLIER_MAX_PX / 2) {
			s_reject_cx = nx;
			s_reject_cy = ny;
			s_reject_cnt = 1;
		} else {
			s_reject_cnt++;
		}
		if (s_reject_cnt >= TP_OUTLIER_ESCAPE_CNT) {
			s_debug_escape_cnt++;
			touch_panel_commit(nx, ny);
			return;
		}
		s_debug_reject_cnt++;
		g_tp_input.x = s_last_panel_x;
		g_tp_input.y = s_last_panel_y;
		g_tp_press_coords_valid = 1;
		return;
	}

	s_reject_cnt = 0;
	touch_panel_commit(nx, ny);
#endif
}
static int pointer_handler(struct input_event *e)
{
	switch (e->type) {
	case EV_REL:
		if (e->code == REL_X)
			g_tp_input.x += e->value;
		else if (e->code == REL_Y)
			g_tp_input.y += e->value;
		g_tp_input.event_ready = true;
		break;
	case EV_ABS:
		if (e->code == ABS_X || e->code == ABS_MT_POSITION_X) {
			g_tp_raw_x = e->value;
			touch_on_press();
		} else if (e->code == ABS_Y || e->code == ABS_MT_POSITION_Y) {
			g_tp_raw_y = e->value;
			touch_on_press();
		} else if (e->code == ABS_MT_TRACKING_ID) {
			if (e->value == -1) {
				touch_on_release();
			} else if (e->value >= 0) {
				touch_on_press();
			}
		}
		break;
	case EV_KEY:
		if (e->code == BTN_MOUSE || e->code == BTN_TOUCH) {
			if (e->value == 0) {
				touch_on_release();
			} else if (e->value == 1) {
				touch_on_press();
			}
		}
		break;
	case EV_SYN:
		if (e->code == SYN_REPORT) {
			if (g_tp_input.status == MP5_TOUCH_DOWN) {
				touch_syn_apply_if_ready();
			} else {
				touch_on_release();
			}
			g_tp_input.event_ready = true;
		}
		break;
	default:
		return -1;
	}

	return 0;
}


static pthread_mutex_t touch_lock=PTHREAD_MUTEX_INITIALIZER;
static HsvcMp5TouchFrame touch_queue[32],touch_current;
static unsigned touch_rd,touch_count;
static uint32_t touch_seq,touch_generation=1,touch_contact,touch_last_tick;
static int touch_published_down,touch_suppressed;
static int touch_emit(int state,uint32_t now)
{
    HsvcMp5TouchFrame f={0};
    f.sequence=++touch_seq; f.generation=touch_generation; f.contact=touch_contact;
    f.timestamp_ms=now; f.x=g_tp_input.x; f.y=g_tp_input.y;
    touch_get_raw_coords(&f.raw_x,&f.raw_y);
    f.state=state; f.valid=g_tp_press_coords_valid;
    touch_current=f;
    /* Coalesce MOVE only; DOWN/UP order survives quick taps. */
    if (state==MP5_TOUCH_DOWN && touch_published_down && touch_count>1) {
        unsigned tail=(touch_rd+touch_count-1)%32;
        if (touch_queue[tail].state==MP5_TOUCH_DOWN && touch_queue[tail].contact==f.contact) {
            touch_queue[tail]=f; return 1;
        }
    }
    if (touch_count==32) {
        touch_rd=touch_count=0; ++touch_generation; f.generation=touch_generation;
        f.state=MP5_TOUCH_CANCEL; touch_suppressed=1; touch_published_down=0;
    }
    touch_current=f;
    touch_queue[(touch_rd+touch_count++)%32]=f;
    return f.state==state;
}
void mp5_touch_init(void)
{
    pthread_mutex_lock(&touch_lock);
    touch_rd=touch_count=0; touch_published_down=touch_suppressed=0;
    touch_on_release(); touch_clear_coords(); memset(&touch_current,0,sizeof(touch_current));
    int info_ret=get_tp_info(&g_tp_info);
    if(g_tp_info.h_invert<0) g_tp_info.h_invert=0;
    if(g_tp_info.v_invert<0) g_tp_info.v_invert=0;
    if(g_tp_info.swap_xy<0) g_tp_info.swap_xy=0;
    if (g_tp_info.w<=1) g_tp_info.w=800;
    if (g_tp_info.h<=1) g_tp_info.h=480;
    printf("[MP5][TP] mode=%s dts_ret=%d size=%dx%d h-invert=%d v-invert=%d app-x-invert=%d mapped-in-driver=%d\n",
        UI_POINTER_USE_GT911?"GT911":(UI_POINTER_USE_ADC_TP?"ADC_TP":"UNKNOWN"),info_ret,
        g_tp_info.w,g_tp_info.h,g_tp_info.h_invert,g_tp_info.v_invert,
        g_tp_info.app_x_invert,g_tp_info.mapped_in_driver);
    pthread_mutex_unlock(&touch_lock);
}
void mp5_touch_feed(uint16_t type,uint16_t code,int value,uint32_t now)
{
    struct input_event e={0}; e.type=type; e.code=code; e.value=value;
    pthread_mutex_lock(&touch_lock);
    pointer_handler(&e); touch_last_tick=now;
    touch_current.raw_x=g_tp_raw_x; touch_current.raw_y=g_tp_raw_y;
    touch_current.state=g_tp_input.status;
    if(!touch_suppressed) mp5_raw_feed(MP5_SOURCE_TOUCH,type,code,value);
    /* A suppressed real UP still releases the phone-side contact. */
    else if((type==EV_KEY && (code==BTN_TOUCH || code==BTN_MOUSE) && value==0) ||
            (type==EV_ABS && code==ABS_MT_TRACKING_ID && value==-1)) mp5_raw_touch_cancel();
    if (type==EV_SYN && code==SYN_REPORT) {
        if (g_tp_input.status==MP5_TOUCH_DOWN && g_tp_press_coords_valid && !touch_suppressed) {
            if (!touch_published_down) ++touch_contact;
            touch_published_down=touch_emit(MP5_TOUCH_DOWN,now);
        } else if (g_tp_input.status==MP5_TOUCH_UP) {
            if (touch_published_down) touch_emit(MP5_TOUCH_UP,now);
            touch_published_down=0; touch_suppressed=0; touch_clear_coords();
            touch_current.state=MP5_TOUCH_UP;
        }
    }
    pthread_mutex_unlock(&touch_lock);
}
void mp5_touch_tick(uint32_t now)
{
    unsigned timeout=UI_POINTER_USE_ADC_TP?TOUCH_RELEASE_TIMEOUT_MS:GT911_PRESS_WATCHDOG_MS;
    pthread_mutex_lock(&touch_lock);
    if (g_tp_input.status==MP5_TOUCH_DOWN && (uint32_t)(now-touch_last_tick)>timeout) {
        /* A watchdog is cancellation, not a business click/hold-release fallback. */
        if (touch_published_down) touch_emit(MP5_TOUCH_CANCEL,now);
        touch_published_down=0; touch_suppressed=1; touch_on_release(); touch_clear_coords();
        mp5_raw_touch_cancel();
        touch_current.state=MP5_TOUCH_UP;
    }
    pthread_mutex_unlock(&touch_lock);
}
int hsvc_mp5_touch_poll(HsvcMp5TouchFrame *f)
{
    int ok=0; if (!f) return 0;
    pthread_mutex_lock(&touch_lock);
    if (touch_count) { *f=touch_queue[touch_rd]; touch_rd=(touch_rd+1)%32; --touch_count; ok=1; }
    pthread_mutex_unlock(&touch_lock); return ok;
}
void hsvc_mp5_touch_snapshot(HsvcMp5TouchFrame *f)
{
    if (!f) return;
    pthread_mutex_lock(&touch_lock); *f=touch_current; pthread_mutex_unlock(&touch_lock);
}
void hsvc_mp5_touch_info(HsvcMp5TouchInfo *info)
{
    if (!info) return;
    pthread_mutex_lock(&touch_lock); memcpy(info,&g_tp_info,sizeof(*info)); pthread_mutex_unlock(&touch_lock);
}
int hsvc_mp5_touch_set_calibration(int xmin,int xmax,int ymin,int ymax)
{
    if (xmin<0 || ymin<0 || xmax>1024 || ymax>1024 || xmax-xmin<50 || ymax-ymin<50) return -1;
    pthread_mutex_lock(&touch_lock); touch_set_calibration(xmin,xmax,ymin,ymax);
    pthread_mutex_unlock(&touch_lock); return 0;
}
void hsvc_mp5_touch_cancel(void)
{
    pthread_mutex_lock(&touch_lock); ++touch_generation; touch_rd=touch_count=0;
    touch_emit(MP5_TOUCH_CANCEL,hsvc_mp5_input_clock());
    mp5_raw_touch_cancel();
    touch_suppressed=touch_suppressed || (g_tp_input.status==MP5_TOUCH_DOWN); touch_published_down=0;
    pthread_mutex_unlock(&touch_lock);
}
