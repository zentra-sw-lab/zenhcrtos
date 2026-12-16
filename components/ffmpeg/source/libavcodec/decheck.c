#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <hcuapi/vidsink.h>
#ifndef __linux__
#include <kernel/lib/fdt_api.h>
#endif
#include "avcodec.h"
#include "decheck.h"

static uint32_t get_param_from_dts(const char *path)
{
	int fd = open(path, O_RDONLY);
	int value = 0;

	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4) {
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 |
			(buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static int get_dual_de_enable(void)
{
	int dual_de_enable = 0;
#ifdef __linux__
	dual_de_enable =
		get_param_from_dts("/proc/device-tree/hcrtos/de-engine/dual-de-enable");
#else
	int np = fdt_node_probe_by_path("/hcrtos/de-engine");
	if (np < 0)
		return 0;
	fdt_get_property_u_32_index(np, "dual-de-enable", 0, &dual_de_enable);
#endif
	return dual_de_enable;
}


static int get_de4k_output(void)
{
	int de4k_output = 0;
#ifdef __linux__
	de4k_output =
		get_param_from_dts("/proc/device-tree/hcrtos/de-engine/de4k-output");
#else
	int np = fdt_node_probe_by_path("/hcrtos/de-engine");
	if (np < 0)
		return 0;
	fdt_get_property_u_32_index(np, "de4k-output", 0, &de4k_output);
#endif
	return de4k_output;
}


/**
 * @brief check if dis_type is 4k de
 * 
 * @param dis_type 
 * @return true  4k de
 * @return false 2k de
 */
int is_4k_de(dis_type_e dis_type)
{
	int de4k_output    = get_de4k_output();
	int dual_de_enable = get_dual_de_enable();
	av_log(NULL, AV_LOG_VERBOSE, "de4k_output %d, dual_de_enable %d\n", de4k_output, dual_de_enable);
	if (dis_type == DIS_TYPE_UHD || (dual_de_enable == 0 && de4k_output == 1)) {
		return 1;
	} else {
		return 0;
	}
}

static int vidsink_get_de_buffer_max(AVCodecContext *avctx, int *max_w, int *max_h)
{
	int fd, ret;
	struct vidsink_de_scale_limit_t lim;
	int render_w = avctx->render_width;
	int render_h = avctx->render_height;
	int screen_w = avctx->screen_width;
	int screen_h = avctx->screen_height;
	int64_t vw, vh;

	if (render_w <= 0 || render_h <= 0)
		return -1;
	if (screen_w <= 0)
		screen_w = render_w;
	if (screen_h <= 0)
		screen_h = render_h;

	fd = open("/dev/vidsink", O_RDWR);
	if (fd < 0)
		return -1;

	memset(&lim, 0, sizeof(lim));
	lim.display_area.x = 0;
	lim.display_area.y = 0;
	vw = (int64_t)render_w * 1920 / screen_w;
	vh = (int64_t)render_h * 1080 / screen_h;
	if (vw <= 0 || vw > 65535 || vh <= 0 || vh > 65535) {
		close(fd);
		return -1;
	}
	lim.display_area.w = (uint16_t)vw;
	lim.display_area.h = (uint16_t)vh;
	lim.dis_type   = (dis_type_e)avctx->dis_type;
	lim.dis_layer  = (dis_layer_e)avctx->dis_layer;

	ret = ioctl(fd, VIDSINK_GET_DE_SCALE_LIMIT, &lim);
	close(fd);
	if (ret < 0)
		return -1;
	*max_w = lim.buffer_max_area.w;
	*max_h = lim.buffer_max_area.h;
	return 0;
}

int decheck_mjpeg_nv16_direct_ok(AVCodecContext *avctx, int vfb_w, int vfb_h)
{
	int max_w = 0, max_h = 0;

	if (!avctx || vfb_w <= 0 || vfb_h <= 0)
		return 0;

	if (vfb_w < 2048 && vfb_h < 2048)
		return 1;

	if (!is_4k_de(avctx->dis_type)) {
		return 0;
	}

	if (vidsink_get_de_buffer_max(avctx, &max_w, &max_h) < 0)
		return 0;
	av_log(avctx, AV_LOG_VERBOSE, "max_w %d, max_h %d\n", max_w, max_h);
	return vfb_w <= max_w && vfb_h <= max_h;
}
