#include "pic_bgra_dec_show.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#include <lvgl/lvgl.h>

#define PIC_BGRA_SCREEN_W	1920
#define PIC_BGRA_SCREEN_H	1088
#define PIC_BGRA_ROUNDUP(a, b)	(((a) + ((b) - 1)) & ~((b) - 1))
#define PIC_BGRA_LVGL_ASYNC_TIMEOUT_MS	3000

#if LVGL_VERSION_MAJOR >= 9
#define pic_bgra_lv_img_create(parent)		lv_image_create(parent)
#define pic_bgra_lv_img_set_src(obj, src)	lv_image_set_src(obj, src)
#else
#define pic_bgra_lv_img_create(parent)		lv_img_create(parent)
#define pic_bgra_lv_img_set_src(obj, src)	lv_img_set_src(obj, src)
#endif

struct pic_bgra_lvgl_async_job {
	struct pic_bgra_dec_show_ctx *ctx;
	volatile int done;
};

static void pic_bgra_calc_render_size(int src_w, int src_h, int max_w, int max_h,
				      int *dst_w, int *dst_h)
{
	int w = src_w & ~1;
	int h = src_h & ~1;
	int64_t scale_w, scale_h, scale;
	int64_t max_pixels = (int64_t)max_w * max_h;

	if (w <= 0)
		w = 2;
	if (h <= 0)
		h = 2;

	scale_w = ((int64_t)max_w << 16) / w;
	scale_h = ((int64_t)max_h << 16) / h;
	scale = scale_w < scale_h ? scale_w : scale_h;
	if (scale < (1 << 16)) {
		w = (int)(((int64_t)w * scale) >> 16) & ~1;
		h = (int)(((int64_t)h * scale) >> 16) & ~1;
	}

	if (w < 2)
		w = 2;
	if (h < 2)
		h = 2;

	if (w < 64 || h < 64) {
		w = PIC_BGRA_ROUNDUP(w, 4);
		h = PIC_BGRA_ROUNDUP(h, 4);
	} else {
		w = PIC_BGRA_ROUNDUP(w, 32);
		h = PIC_BGRA_ROUNDUP(h, 32);
	}

	while (w > 0 && h > 0 && (int64_t)w * h > max_pixels) {
		if (w >= h)
			w = (w - 32) & ~1;
		else
			h = (h - 32) & ~1;
	}
	if (w < 2)
		w = 2;
	if (h < 2)
		h = 2;

	*dst_w = w;
	*dst_h = h;
}

static void pic_bgra_lvgl_free_img_dsc(lv_img_dsc_t *img_dsc)
{
	if (img_dsc)
		free(img_dsc);
}

static void pic_bgra_lvgl_free_frame(struct pic_bgra_dec_show_ctx *ctx)
{
	pic_bgra_lvgl_free_img_dsc((lv_img_dsc_t *)ctx->img_dsc);
	ctx->img_dsc = NULL;
	hcplayer_pic_dec_data_free(ctx->data);
	ctx->data = NULL;
}

static void pic_bgra_lvgl_free_pending_frame(struct pic_bgra_dec_show_ctx *ctx)
{
	pic_bgra_lvgl_free_img_dsc((lv_img_dsc_t *)ctx->pending_img_dsc);
	ctx->pending_img_dsc = NULL;
	hcplayer_pic_dec_data_free(ctx->pending_data);
	ctx->pending_data = NULL;
}

static void pic_bgra_lvgl_init_img_dsc(lv_img_dsc_t *img, int dst_w, int dst_h,
				       const uint8_t *data)
{
	size_t data_size = (size_t)dst_w * dst_h * 4;

#if LVGL_VERSION_MAJOR >= 9
	img->header.magic = LV_IMAGE_HEADER_MAGIC;
	img->header.cf = LV_COLOR_FORMAT_ARGB8888;
#else
	img->header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
	img->header.always_zero = 0;
	img->header.reserved = 0;
#endif
	img->header.w = dst_w;
	img->header.h = dst_h;
	img->data_size = data_size;
	img->data = data;
}

static lv_img_dsc_t *pic_bgra_lvgl_alloc_img_dsc(int dst_w, int dst_h,
						 const uint8_t *data, int with_pixels)
{
	lv_img_dsc_t *img;
	size_t data_size = (size_t)dst_w * dst_h * 4;

	img = malloc(sizeof(lv_img_dsc_t) + (with_pixels ? data_size : 0));
	if (!img)
		return NULL;

	if (with_pixels)
		data = (const uint8_t *)img + sizeof(lv_img_dsc_t);
	pic_bgra_lvgl_init_img_dsc(img, dst_w, dst_h, data);
	return img;
}

static void pic_bgra_lvgl_scale_bgra(const uint8_t *bgra, int width, int height, int pitch,
				     uint8_t *dst, int dst_w, int dst_h)
{
	int x, y;

	for (y = 0; y < dst_h; y++) {
		int sy = y * height / dst_h;

		for (x = 0; x < dst_w; x++) {
			int sx = x * width / dst_w;
			const uint8_t *px = bgra + (size_t)sy * (size_t)pitch +
					    (size_t)sx * 4;
			uint8_t *out = dst + ((size_t)y * dst_w + x) * 4;

			out[0] = px[0];
			out[1] = px[1];
			out[2] = px[2];
			out[3] = px[3];
		}
	}
}

static int pic_bgra_lvgl_prepare_frame(struct pic_bgra_dec_show_ctx *ctx,
				       HCPicDecData *data, int width, int height,
				       int pitch, int dst_w, int dst_h)
{
	const uint8_t *bgra;
	lv_img_dsc_t *img;
	uint8_t *dst;
	int y;

	if (!data || !data->data)
		return -1;
	bgra = data->data;
	pic_bgra_lvgl_free_pending_frame(ctx);

	if (width == dst_w && height == dst_h && pitch == width * 4) {
		img = pic_bgra_lvgl_alloc_img_dsc(dst_w, dst_h, bgra, 0);
		if (!img)
			return -1;
		ctx->pending_img_dsc = img;
		ctx->pending_data = data;
		return 0;
	}

	img = pic_bgra_lvgl_alloc_img_dsc(dst_w, dst_h, NULL, 1);
	if (!img)
		return -1;
	dst = (uint8_t *)img->data;
	if (width == dst_w && height == dst_h) {
		for (y = 0; y < height; y++)
			memcpy(dst + (size_t)y * dst_w * 4,
			       bgra + (size_t)y * pitch, (size_t)width * 4);
	} else {
		pic_bgra_lvgl_scale_bgra(bgra, width, height, pitch, dst, dst_w, dst_h);
	}
	ctx->pending_img_dsc = img;
	hcplayer_pic_dec_data_free(data);
	return 0;
}

static void pic_bgra_lvgl_show_cb(void *user_data)
{
	struct pic_bgra_lvgl_async_job *job = user_data;
	struct pic_bgra_dec_show_ctx *ctx = job->ctx;
	lv_obj_t *img = ctx->img;
	lv_img_dsc_t *img_dsc = ctx->pending_img_dsc;

	if (img && img_dsc) {
		pic_bgra_lvgl_free_frame(ctx);
		ctx->img_dsc = ctx->pending_img_dsc;
		ctx->pending_img_dsc = NULL;
		ctx->data = ctx->pending_data;
		ctx->pending_data = NULL;
		img_dsc = ctx->img_dsc;
		pic_bgra_lv_img_set_src(img, img_dsc);
		lv_obj_set_size(img, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
		lv_obj_center(img);
		lv_obj_clear_flag(img, LV_OBJ_FLAG_HIDDEN);
		lv_obj_invalidate(img);
	}

	job->done = 1;
}

static void pic_bgra_lvgl_hide_cb(void *user_data)
{
	struct pic_bgra_lvgl_async_job *job = user_data;
	struct pic_bgra_dec_show_ctx *ctx = job->ctx;
	lv_obj_t *img = ctx->img;

	if (img)
		lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
	pic_bgra_lvgl_free_frame(ctx);
	pic_bgra_lvgl_free_pending_frame(ctx);
	job->done = 1;
}

static int pic_bgra_lvgl_async_run(lv_async_cb_t cb, struct pic_bgra_lvgl_async_job *job)
{
	int i;

	job->done = 0;
	if (lv_async_call(cb, job) != LV_RES_OK)
		return -1;

	for (i = 0; i < PIC_BGRA_LVGL_ASYNC_TIMEOUT_MS; i++) {
		if (job->done)
			return 0;
		usleep(1000);
	}

	fprintf(stderr, "lvgl async timeout\n");
	return -1;
}

int pic_bgra_dec_show_open(struct pic_bgra_dec_show_ctx *ctx)
{
	lv_disp_t *disp;

	if (!ctx)
		return -1;

	memset(ctx, 0, sizeof(*ctx));
	if (!lv_is_initialized()) {
		fprintf(stderr, "lvgl is not initialized, start UI first\n");
		return -1;
	}

	disp = lv_disp_get_default();
	if (!disp) {
		fprintf(stderr, "lvgl display is not ready\n");
		return -1;
	}

	ctx->screen_w = lv_disp_get_hor_res(disp);
	ctx->screen_h = lv_disp_get_ver_res(disp);
	if (ctx->screen_w <= 0 || ctx->screen_h <= 0) {
		ctx->screen_w = PIC_BGRA_SCREEN_W;
		ctx->screen_h = PIC_BGRA_SCREEN_H;
	}

	ctx->img = pic_bgra_lv_img_create(lv_layer_top());
	if (!ctx->img) {
		fprintf(stderr, "create lvgl image failed\n");
		return -1;
	}

	lv_obj_add_flag((lv_obj_t *)ctx->img, LV_OBJ_FLAG_HIDDEN);
	lv_obj_clear_flag((lv_obj_t *)ctx->img, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_clear_flag((lv_obj_t *)ctx->img, LV_OBJ_FLAG_SCROLLABLE);
	return 0;
}

void pic_bgra_dec_show_mark_start(struct pic_bgra_dec_show_ctx *ctx)
{
	if (!ctx || ctx->start_marked)
		return;

	gettimeofday(&ctx->start_tv, NULL);
	ctx->start_marked = 1;
}

static int64_t pic_bgra_tv_diff_ms(const struct timeval *later,
				   const struct timeval *earlier)
{
	int64_t elapsed_us;

	elapsed_us = (int64_t)(later->tv_sec - earlier->tv_sec) * 1000000 +
		     (later->tv_usec - earlier->tv_usec);
	return elapsed_us / 1000;
}

static int64_t pic_bgra_elapsed_ms(const struct pic_bgra_dec_show_ctx *ctx)
{
	struct timeval now;

	if (!ctx || !ctx->start_marked)
		return 0;

	gettimeofday(&now, NULL);
	return pic_bgra_tv_diff_ms(&now, &ctx->start_tv);
}

static int pic_bgra_should_stop(const struct pic_bgra_dec_show_ctx *ctx)
{
	return ctx && ctx->stop_flag && *ctx->stop_flag;
}

static void pic_bgra_wait_until_ms(struct pic_bgra_dec_show_ctx *ctx, int target_ms)
{
	struct timeval now;
	int64_t elapsed_ms;
	int sleep_ms;

	if (!ctx || !ctx->start_marked || target_ms <= 0)
		return;

	gettimeofday(&now, NULL);
	elapsed_ms = pic_bgra_tv_diff_ms(&now, &ctx->start_tv);
	if (elapsed_ms >= target_ms)
		return;

	sleep_ms = (int)(target_ms - elapsed_ms);
	while (sleep_ms > 0 && !pic_bgra_should_stop(ctx)) {
		int chunk = sleep_ms > 100 ? 100 : sleep_ms;

		usleep((useconds_t)chunk * 1000);
		sleep_ms -= chunk;
	}
}

void pic_bgra_dec_show_wait_until_ms(struct pic_bgra_dec_show_ctx *ctx, int target_ms)
{
	pic_bgra_wait_until_ms(ctx, target_ms);
}

static void pic_bgra_wait_pts(struct pic_bgra_dec_show_ctx *ctx, int pts_ms)
{
	pic_bgra_wait_until_ms(ctx, pts_ms);
}

int pic_bgra_dec_show_frame(struct pic_bgra_dec_show_ctx *ctx,
			    HCPicDecData *data, int width, int height, int pitch,
			    int pts_ms)
{
	struct pic_bgra_lvgl_async_job job;
	int ret;

	if (!ctx || !ctx->img || !data || !data->data || width <= 0 || height <= 0)
		return -1;
	if (pic_bgra_should_stop(ctx))
		return -1;

	pic_bgra_wait_pts(ctx, pts_ms);
	if (pic_bgra_should_stop(ctx))
		return -1;

	if (pitch <= 0)
		pitch = width * 4;

	pic_bgra_calc_render_size(width, height, ctx->screen_w, ctx->screen_h,
				  &ctx->dst_w, &ctx->dst_h);

	if (pic_bgra_lvgl_prepare_frame(ctx, data, width, height, pitch,
					 ctx->dst_w, ctx->dst_h) != 0) {
		fprintf(stderr, "update lvgl image failed, %dx%d\n", ctx->dst_w, ctx->dst_h);
		return -1;
	}

	job.ctx = ctx;
	ret = pic_bgra_lvgl_async_run(pic_bgra_lvgl_show_cb, &job);
	if (ret < 0)
		return ret;

	printf("PIC_SHOW\t%d\t%lld\n", pts_ms, (long long)pic_bgra_elapsed_ms(ctx));
	return 0;
}

void pic_bgra_dec_show_close(struct pic_bgra_dec_show_ctx *ctx)
{
	struct pic_bgra_lvgl_async_job job;

	if (!ctx)
		return;

	if (ctx->img) {
		lv_obj_t *img = ctx->img;

		job.ctx = ctx;
		job.done = 0;
		if (lv_is_initialized())
			pic_bgra_lvgl_async_run(pic_bgra_lvgl_hide_cb, &job);
		else
			pic_bgra_lvgl_hide_cb(&job);

		lv_async_call((lv_async_cb_t)lv_obj_del_async, img);
		ctx->img = NULL;
	} else {
		pic_bgra_lvgl_free_frame(ctx);
		pic_bgra_lvgl_free_pending_frame(ctx);
	}
}
