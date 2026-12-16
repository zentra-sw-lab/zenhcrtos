#include <pthread.h>
#include <stdbool.h>
#if defined(__linux__)
#include <fcntl.h>
#include <linux/fb.h>
#endif
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#if defined(__linux__)
#include <sys/ioctl.h>
#endif
#include <unistd.h>

extern "C" {
#include "lvgl/lvgl.h"
#include "lv_drivers/display/fbdev.h"
#include "hc-porting/hc_lvgl_init.h"
}

#include <hsvc/hsvc_hdmi_net_display.h>
#include <hsvc/hsvc_hdmi_net_display_api.hpp>

#include "hdmi_net_display_ui.h"

static pthread_t g_ui_tid;
static pthread_mutex_t g_ui_mutex;
static pthread_once_t g_ui_once = PTHREAD_ONCE_INIT;
static bool g_ui_running;
static bool g_ui_enabled;
static bool g_lvgl_initialized;

#if defined(__HCRTOS__)
static void hnd_fb_blank(bool blank)
{
	fbdev_set_blank(blank);
}
#elif defined(__linux__)
static void hnd_fb_blank(bool blank)
{
	int fd = open("/dev/fb0", O_RDWR);

	if (fd < 0)
		return;

	if (ioctl(fd, FBIOBLANK, blank ? FB_BLANK_NORMAL : FB_BLANK_UNBLANK) != 0)
		perror("ioctl(FBIOBLANK)");
	close(fd);
}
#else
static void hnd_fb_blank(bool blank)
{
	(void)blank;
}
#endif

static void init_ui_mutex(void)
{
	pthread_mutex_init(&g_ui_mutex, NULL);
}

static void ensure_ui_mutex(void)
{
	pthread_once(&g_ui_once, init_ui_mutex);
}

static uint64_t ui_get_time_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

static void create_searching_screen(lv_obj_t **label, lv_obj_t **demo_label)
{
	lv_obj_t *scr = lv_scr_act();

	lv_obj_clean(scr);
	lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

	*label = lv_label_create(scr);
	lv_label_set_text(*label, "Searching TX");
	lv_obj_set_style_text_font(*label, &lv_font_montserrat_40, LV_PART_MAIN);
	lv_obj_set_style_text_color(*label, lv_color_white(), 0);
	lv_obj_center(*label);

	*demo_label = lv_label_create(scr);
	lv_label_set_text(*demo_label, "Demo");
	lv_obj_set_style_text_font(*demo_label, &lv_font_montserrat_40, LV_PART_MAIN);
	lv_obj_set_style_text_color(*demo_label, lv_color_white(), 0);
	lv_obj_align(*demo_label, LV_ALIGN_TOP_LEFT, 12, 8);
	lv_obj_add_flag(*demo_label, LV_OBJ_FLAG_HIDDEN);
}

static void update_searching_label(lv_obj_t *label, bool searching)
{
	static const char *texts[] = {
		"Searching TX",
		"Searching TX.",
		"Searching TX..",
		"Searching TX...",
	};
	static uint64_t last_update_ms;
	static unsigned int text_index;
	uint64_t now_ms;

	if (!label || !searching) {
		last_update_ms = 0;
		text_index = 0;
		return;
	}

	now_ms = ui_get_time_ms();
	if (last_update_ms != 0 && now_ms - last_update_ms < 500)
		return;

	last_update_ms = now_ms;
	text_index = (text_index + 1) % (sizeof(texts) / sizeof(texts[0]));
	lv_label_set_text(label, texts[text_index]);
	lv_obj_center(label);
}

static bool ui_is_enabled(void)
{
	bool enabled;

	ensure_ui_mutex();
	pthread_mutex_lock(&g_ui_mutex);
	enabled = g_ui_enabled;
	pthread_mutex_unlock(&g_ui_mutex);
	return enabled;
}

static void set_ui_enabled(bool enabled)
{
	ensure_ui_mutex();
	pthread_mutex_lock(&g_ui_mutex);
	g_ui_enabled = enabled;
	pthread_mutex_unlock(&g_ui_mutex);
}

static void *hdmi_net_display_ui_thread(void *arg)
{
	(void)arg;

	printf("[hdmi_net_display_ui] thread start\n");
	if (!g_lvgl_initialized) {
		hc_lvgl_init();
		g_lvgl_initialized = true;
		printf("[hdmi_net_display_ui] lvgl initialized\n");
	}

	lv_obj_t *label = NULL;
	lv_obj_t *demo_label = NULL;
	bool label_visible = true;
	bool demo_visible = false;
	bool fb_blank = false;
	create_searching_screen(&label, &demo_label);

	while (1) {
		HSVC::HdmiNetDisplayApi api;
		HsvcHdmiNetDisplayStatus status;
		bool enabled = ui_is_enabled();
		bool searching = enabled;
		bool connected = false;
		bool show_demo = false;

		memset(&status, 0, sizeof(status));
		if (enabled && api.GetStatus(status) == 0) {
			connected = status.running &&
				    status.role == HSVC_HDMI_NET_DISPLAY_ROLE_SINK &&
				    status.connected;
			searching = !connected;
			show_demo = status.running &&
				    status.role == HSVC_HDMI_NET_DISPLAY_ROLE_SINK &&
				    status.audioOnlyNoVideo;
		}

		if (label && searching != label_visible) {
			if (searching)
				lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
			else
				lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
			label_visible = searching;
		}

		if (demo_label && show_demo != demo_visible) {
			if (show_demo)
				lv_obj_clear_flag(demo_label, LV_OBJ_FLAG_HIDDEN);
			else
				lv_obj_add_flag(demo_label, LV_OBJ_FLAG_HIDDEN);
			demo_visible = show_demo;
		}

		update_searching_label(label, searching);

		if (searching || show_demo) {
			if (fb_blank) {
				hnd_fb_blank(false);
				fb_blank = false;
			}
			lv_timer_handler();
		} else if (!fb_blank) {
			lv_timer_handler();
			hnd_fb_blank(true);
			fb_blank = true;
		}

		usleep(20 * 1000);
	}
}

int hdmi_net_display_ui_start(void)
{
	int ret;

	ensure_ui_mutex();
	pthread_mutex_lock(&g_ui_mutex);
	g_ui_enabled = true;
	if (g_ui_running) {
		pthread_mutex_unlock(&g_ui_mutex);
		hnd_fb_blank(false);
		printf("[hdmi_net_display_ui] enable existing ui\n");
		return 0;
	}
	g_ui_running = true;
	pthread_mutex_unlock(&g_ui_mutex);

	ret = pthread_create(&g_ui_tid, NULL, hdmi_net_display_ui_thread, NULL);
	if (ret != 0) {
		pthread_mutex_lock(&g_ui_mutex);
		g_ui_running = false;
		g_ui_enabled = false;
		pthread_mutex_unlock(&g_ui_mutex);
		printf("[hdmi_net_display_ui] pthread_create failed: %d\n", ret);
		return ret;
	}

	pthread_detach(g_ui_tid);
	printf("[hdmi_net_display_ui] start ok\n");
	return 0;
}

void hdmi_net_display_ui_stop(void)
{
	printf("[hdmi_net_display_ui] stop\n");
	set_ui_enabled(false);
}
