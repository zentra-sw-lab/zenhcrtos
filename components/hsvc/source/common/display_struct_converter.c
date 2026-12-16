#include <hcuapi/dis.h>
#include "hsvc_display_mgr.h"

static void dis_area_t_to_HsvcPropertyDisArea(dis_area_t *disArea, HsvcPropertyDisArea *hsvcArea)
{
	hsvcArea->x = disArea->x;
	hsvcArea->y = disArea->y;
	hsvcArea->w = disArea->w;
	hsvcArea->h = disArea->h;
}

static void HsvcPropertyDisArea_to_dis_area_t(dis_area_t *disArea, HsvcPropertyDisArea *hsvcArea)
{
	disArea->x = hsvcArea->x;
	disArea->y = hsvcArea->y;
	disArea->w = hsvcArea->w;
	disArea->h = hsvcArea->h;
}

static void dis_zoom_t_to_HsvcZoomInfo(dis_zoom_t *disZoom, HsvcZoomInfo *hsvcZoom)
{
	hsvcZoom->disType = DIS_TYPE_UHD == disZoom->distype ?
		HSVC_DIS_TYPE_UHD : HSVC_DIS_TYPE_HD;

	hsvcZoom->disLayer = DIS_LAYER_AUXP == disZoom->layer ?
		HSVC_DIS_LAYER_AUXP : HSVC_DIS_LAYER_MAIN;

	hsvcZoom->activeMode = DIS_SCALE_ACTIVE_NEXTFRAME == disZoom->active_mode ?
		HSVC_DIS_SCALE_ACTIVE_NEXTFRAME : HSVC_DIS_SCALE_ACTIVE_IMMEDIATELY;

	dis_area_t_to_HsvcPropertyDisArea(&disZoom->src_area, &hsvcZoom->srcRect);
	dis_area_t_to_HsvcPropertyDisArea(&disZoom->dst_area, &hsvcZoom->dstRect);
}

static void HsvcZoomInfo_to_dis_zoom_t(const HsvcZoomInfo *hsvcZoom, dis_zoom_t *disZoom)
{
	disZoom->distype = HSVC_DIS_TYPE_UHD == hsvcZoom->disType ?
		DIS_TYPE_UHD : DIS_TYPE_HD;

	disZoom->layer = HSVC_DIS_LAYER_AUXP == hsvcZoom->disLayer ?
		DIS_LAYER_AUXP : DIS_LAYER_MAIN;

	disZoom->active_mode = HSVC_DIS_SCALE_ACTIVE_NEXTFRAME == hsvcZoom->activeMode ?
		DIS_SCALE_ACTIVE_NEXTFRAME : DIS_SCALE_ACTIVE_IMMEDIATELY;

	HsvcPropertyDisArea_to_dis_area_t(&disZoom->src_area, &hsvcZoom->srcRect);
	HsvcPropertyDisArea_to_dis_area_t(&disZoom->dst_area, &hsvcZoom->dstRect);
}

static void dis_aspect_mode_t_to_HsvcAspectInfo(dis_aspect_mode_t *disAspect, HsvcAspectInfo *hsvcAspect)
{
	hsvcAspect->disType = DIS_TYPE_UHD == disAspect->distype ?
		HSVC_DIS_TYPE_UHD : HSVC_DIS_TYPE_HD;

	hsvcAspect->disLayer = DIS_LAYER_AUXP == disAspect->layer ?
		HSVC_DIS_LAYER_AUXP : HSVC_DIS_LAYER_MAIN;

	hsvcAspect->activeMode = DIS_SCALE_ACTIVE_NEXTFRAME == disAspect->active_mode ?
		HSVC_DIS_SCALE_ACTIVE_NEXTFRAME : HSVC_DIS_SCALE_ACTIVE_IMMEDIATELY;

	const HsvcAspectMode hsvcAspectMap[] = {
		[DIS_TV_4_3] = HSVC_DIS_TV_4_3,
		[DIS_TV_16_9] = HSVC_DIS_TV_16_9,
		[DIS_TV_AUTO] = HSVC_DIS_TV_AUTO,
	};
	hsvcAspect->tvMode = hsvcAspectMap[disAspect->tv_mode];

	const HsvcDisMode hsvcModeMap[] = {
		[DIS_PANSCAN] = HSVC_DIS_PANSCAN,
		[DIS_PANSCAN_NOLINEAR] = HSVC_DIS_PANSCAN_NOLINEAR,
		[DIS_LETTERBOX] = HSVC_DIS_LETTERBOX,
		[DIS_PILLBOX] = HSVC_DIS_PILLBOX,
		[DIS_VERTICALCUT] = HSVC_DIS_VERTICALCUT,
		[DIS_NORMAL_SCALE] = HSVC_DIS_NORMAL_SCALE,
		[DIS_LETTERBOX149] = HSVC_DIS_LETTERBOX149,
		[DIS_AFDZOOM] = HSVC_DIS_AFDZOOM,
		[DIS_PANSCAN43ON169] = HSVC_DIS_PANSCAN43ON169,
		[DIS_COMBINED_SCALE] = HSVC_DIS_COMBINED_SCALE,
		[DIS_VERTICALCUT_149] = HSVC_DIS_VERTICALCUT_149,
		[DIS_POINT2POINT] = HSVC_DIS_POINT2POINT,
	};
	hsvcAspect->disMode = hsvcModeMap[disAspect->dis_mode];
}

static void HsvcAspectInfo_to_dis_aspect_mode_t(const HsvcAspectInfo *hsvcAspect, dis_aspect_mode_t *disAspect)
{
	disAspect->distype = HSVC_DIS_TYPE_UHD == hsvcAspect->disType ?
		DIS_TYPE_UHD : DIS_TYPE_HD;

	disAspect->layer = HSVC_DIS_LAYER_AUXP == hsvcAspect->disLayer ?
		DIS_LAYER_AUXP : DIS_LAYER_MAIN;

	disAspect->active_mode = HSVC_DIS_SCALE_ACTIVE_NEXTFRAME == hsvcAspect->activeMode ?
		DIS_SCALE_ACTIVE_NEXTFRAME : DIS_SCALE_ACTIVE_IMMEDIATELY;

	const dis_tv_mode_e disAspectMap[] = {
		[HSVC_DIS_TV_4_3] = DIS_TV_4_3,
		[HSVC_DIS_TV_16_9] = DIS_TV_16_9,
		[HSVC_DIS_TV_AUTO] = DIS_TV_AUTO,
	};
	disAspect->tv_mode = disAspectMap[hsvcAspect->tvMode];

	const dis_mode_e disModeMap[] = {
		[HSVC_DIS_PANSCAN] = DIS_PANSCAN,
		[HSVC_DIS_PANSCAN_NOLINEAR] = DIS_PANSCAN_NOLINEAR,
		[HSVC_DIS_LETTERBOX] = DIS_LETTERBOX,
		[HSVC_DIS_PILLBOX] = DIS_PILLBOX,
		[HSVC_DIS_VERTICALCUT] = DIS_VERTICALCUT,
		[HSVC_DIS_NORMAL_SCALE] = DIS_NORMAL_SCALE,
		[HSVC_DIS_LETTERBOX149] = DIS_LETTERBOX149,
		[HSVC_DIS_AFDZOOM] = DIS_AFDZOOM,
		[HSVC_DIS_PANSCAN43ON169] = DIS_PANSCAN43ON169,
		[HSVC_DIS_COMBINED_SCALE] = DIS_COMBINED_SCALE,
		[HSVC_DIS_VERTICALCUT_149] = DIS_VERTICALCUT_149,
		[HSVC_DIS_POINT2POINT] = DIS_POINT2POINT,
	};
	disAspect->dis_mode = disModeMap[hsvcAspect->disMode];
}