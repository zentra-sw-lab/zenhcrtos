/*  HICHIP CONFIDENTIAL
 *
 *    Copyright (C) Hichip Semiconductor
 *    All Rights Reserved
 *
 *  Unauthorized copying of this file, via any medium is strictly prohibited.
 *  If you encounter this file and do not have permission, please contact
 *  the copyright holders and delete this file.
 */

#include "avcodec.h"
#include <local_xform.h>

#pragma GCC diagnostic ignored "-Wdeclaration-after-statement"

int ff_get_buffer(AVCodecContext *avctx, AVFrame *frame, int flags);
int ff_get_buffer_lxf(AVCodecContext *avctx, AVFrame *frame, int flags)
{
    VFrameParam vfp;
    int ret;
    avcodec_lxf_push_frame_param(avctx->lxf, avctx, &vfp);
    ret = ff_get_buffer(avctx, frame, flags);
    avcodec_lxf_pop_frame_param(&vfp, avctx);
    return ret;
}

static inline LxfRect *lxfrect_set(int x, int y, int w, int h, LxfRect *rect)
{
    rect->x = x;
    rect->y = y;
    rect->w = w;
    rect->h = h;
    return rect;
}

static
void fit_by_fit(int scr_width, int scr_height, int pic_width, int pic_height,
                LxfRect *crop, LxfRect *viewport)
{
    AVRational aspect_ratio = {1, 1};
    int64_t width, height;

    if (av_cmp_q(aspect_ratio, av_make_q(0, 1)) <= 0)
        aspect_ratio = av_make_q(1, 1);

    aspect_ratio = av_mul_q(aspect_ratio, av_make_q(pic_width, pic_height));

    // assuming the screen has a 1.0 pixel ratio
    height = scr_height;
    width = av_rescale(height, aspect_ratio.num, aspect_ratio.den) & ~1;
    if (width > scr_width) {
        width = scr_width;
        height = av_rescale(width, aspect_ratio.den, aspect_ratio.num) & ~1;
    }
    int x = scr_width != INT_MAX ? (scr_width - width) / 2 : 0;
    int y = scr_height != INT_MAX ? (scr_height - height) / 2 : 0;
    lxfrect_set(0, 0, pic_width, pic_height, crop);
    // make x/y even for YUV420
    lxfrect_set(x & ~1, y & ~1, FFMAX((int)width,  1), FFMAX((int)height, 1), viewport);
}

static
void fit_by_stretch(int render_width, int render_height, int pic_width, int pic_height,
                    LxfRect *crop, LxfRect *viewport)
{
    lxfrect_set(0, 0, pic_width, pic_height, crop);
    lxfrect_set(0, 0, render_width, render_height, viewport);
}

// picture is not scaled, edges of picture is cropped accordingly
static
void fit_by_center(int render_width, int render_height, int pic_width, int pic_height,
                   LxfRect *crop, LxfRect *viewport)
{
    const int w = FFMIN(render_width, pic_width);
    const int h = FFMIN(render_height, pic_height);
    lxfrect_set(FFMAX(pic_width - w, 0) / 2, FFMAX(pic_height - h, 0) / 2, w, h, crop);
    lxfrect_set(FFMAX(render_width - w, 0) / 2, FFMAX(render_height - h, 0) / 2, w, h, viewport);
}

static
void fit_by_fill(int render_width, int render_height, int pic_width, int pic_height,
                 LxfRect *crop, LxfRect *viewport)
{
    AVRational disp_ar = av_make_q(render_width, render_height);
    AVRational pic_ar = av_make_q(pic_width, pic_height);
    int cmp = av_cmp_q(pic_ar, disp_ar);
    if (cmp == 0) {
        // matched aspect ratio
        lxfrect_set(0, 0, pic_width, pic_height, crop);
    } else {
        LxfRect tmp;
        fit_by_fit(pic_width, pic_height, render_width, render_height,
                   &tmp, crop);
    }
    lxfrect_set(0, 0, render_width, render_height, viewport);
}

static
void calc_display_rect(LxfPicFitMode mode, int render_width, int render_height,
        int pic_width, int pic_height, LxfRect *crop, LxfRect *rect)
{
    switch (mode) {
        case LXF_PFM_FILL:
            fit_by_fill(render_width, render_height, pic_width, pic_height, crop, rect);
            break;
        case LXF_PFM_FIT:
            fit_by_fit(render_width, render_height, pic_width, pic_height, crop, rect);
            break;
        case LXF_PFM_CENTER:
            fit_by_center(render_width, render_height, pic_width, pic_height, crop, rect);
            break;
        case LXF_PFM_STRETCH:
            fit_by_stretch(render_width, render_height, pic_width, pic_height, crop, rect);
            break;
    }
}

static inline
void set_avctx_frame_size(int width, int height, AVCodecContext *avctx)
{
    avctx->width = avctx->coded_width = width;
    avctx->height = avctx->coded_height = height;
}

void avcodec_lxf_push_frame_param(LxfContext *lxfctx, AVCodecContext *avctx,
                          VFrameParam *vfp)
{
    vfp->pix_fmt = avctx->pix_fmt;
    vfp->width = avctx->width;
    vfp->height = avctx->height;
    vfp->coded_width = avctx->coded_width;
    vfp->coded_height = avctx->coded_height;
    const uint32_t lxf_knobs = lxf_concat_geo_transform(avctx->lxf_knobs, lxfctx->geo_flag);
    if (avctx->vdec_knobs & VDEC_KNOB_LXF) {
        int img_width = avctx->width;
        int img_height = avctx->height;
        if (lxf_knobs & LXF_KNOB_TRANSPOSE) {
            FFSWAP(int, img_width, img_height);
        }
        const bool disp_size_buf = lxf_knobs & LXF_KNOB_DISP_SIZE_BUF;
        if (disp_size_buf && avctx->render_width > 0 && avctx->render_height > 0) {
            // both display width and height are set
            LxfPicFitMode fit_mode = avctx->dis_mode;
            if (fit_mode == LXF_PFM_FIT && lxfctx->eval_pic_fit_mode)
                fit_mode = lxfctx->eval_pic_fit_mode(
                    avctx->render_width, avctx->render_height, img_width, img_height);
            calc_display_rect(fit_mode, avctx->render_width, avctx->render_height,
                img_width, img_height, &vfp->cropping, &vfp->viewport);
            set_avctx_frame_size(avctx->render_width, avctx->render_height, avctx);
        } else if (avctx->render_width > 0 || avctx->render_height > 0) {
            // only one of display width or height is set
            const int render_width = avctx->render_width > 0 ? avctx->render_width : INT_MAX;
            const int render_height = avctx->render_height > 0 ? avctx->render_height : INT_MAX;
            calc_display_rect(LXF_PFM_FIT, render_width, render_height,
                img_width, img_height, &vfp->cropping, &vfp->viewport);
            set_avctx_frame_size(vfp->viewport.w, vfp->viewport.h, avctx);
            vfp->viewport.x = vfp->viewport.y = 0;
        } else {
            // image size
            lxfrect_set(0, 0, img_width, img_height, &vfp->viewport);
            set_avctx_frame_size(img_width, img_height, avctx);
        }
        av_log(NULL, AV_LOG_INFO, "[lxf] display viewport (%d, %d), %d x %d\n",
            vfp->viewport.x, vfp->viewport.y, vfp->viewport.w, vfp->viewport.h);
        avctx->pix_fmt = AV_PIX_FMT_NV12; // do not support other formats so far
    }
    if (avctx->vdec_knobs & VDEC_KNOB_DECODE_TO_NV12) {
        avctx->pix_fmt = AV_PIX_FMT_NV12;
    }
}

void avcodec_lxf_pop_frame_param(const VFrameParam *vfp, AVCodecContext *avctx)
{
    avctx->pix_fmt = vfp->pix_fmt;
    avctx->width = vfp->width;
    avctx->height = vfp->height;
    avctx->coded_width = vfp->coded_width;
    avctx->coded_height = vfp->coded_height;
}

void avcodec_lxf_push_frame_param_simple(LxfContext *lxfctx,
    AVCodecContext *avctx, AVFrame *frame, VFrameParam *vfp, int raster)
{
    vfp->pix_fmt = frame->format;
    vfp->width = frame->width;
    vfp->height = frame->height;
    if (avctx->render_width > 0 && avctx->render_height > 0) {
        vfp->coded_width = avctx->render_width;
        vfp->coded_height = avctx->render_height;
    } else {
        vfp->coded_width = frame->width;
        vfp->coded_height = frame->height;
    }

    int img_width = frame->width;
    int img_height = frame->height;
    if (avctx->lxf_knobs & LXF_KNOB_TRANSPOSE) {
        FFSWAP(int, img_width, img_height);
    }

    if (raster && avctx->render_width > 0 && avctx->render_height > 0) {
        // both display width and height are set
        calc_display_rect(avctx->dis_mode, avctx->render_width, avctx->render_height,
            img_width, img_height, &vfp->cropping, &vfp->viewport);
        set_avctx_frame_size(avctx->render_width, avctx->render_height, avctx);
    } else if (avctx->render_width > 0 && avctx->render_height > 0) {
        calc_display_rect(avctx->dis_mode, avctx->render_width, avctx->render_height,
            img_width, img_height, &vfp->cropping, &vfp->viewport);
    } else {
        lxfrect_set(0, 0, img_width, img_height, &vfp->viewport);
        lxfrect_set(0, 0, img_width, img_height, &vfp->cropping);
    }

}

void avcodec_lxf_push_frame_param_simple2(LxfContext *lxfctx,
	AVCodecContext *avctx, int format, int width, int height, VFrameParam *vfp)
{
	vfp->pix_fmt = format;
	vfp->width = width;
	vfp->height = height;
	if (avctx->render_width > 0 && avctx->render_height > 0) {
		vfp->coded_width = avctx->render_width;
		vfp->coded_height = avctx->render_height;
	} else {
		vfp->coded_width = width;
		vfp->coded_height = height;
	}

	int img_width = width;
	int img_height = height;
	if (avctx->lxf_knobs & LXF_KNOB_TRANSPOSE) {
		FFSWAP(int, img_width, img_height);
	}

	if (avctx->render_width > 0 && avctx->render_height > 0) {
		calc_display_rect(avctx->dis_mode, avctx->render_width, avctx->render_height,
			img_width, img_height, &vfp->cropping, &vfp->viewport);
	} else {
		lxfrect_set(0, 0, img_width, img_height, &vfp->viewport);
		lxfrect_set(0, 0, img_width, img_height, &vfp->cropping);
	}

}
