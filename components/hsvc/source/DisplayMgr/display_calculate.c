#include <hsvc_display_mgr.h>
#include <hcuapi/dis.h>

#define ALIGN_CENTER_OFFSET_FACTOR          -1.0f
#define RATIO_AUTO_ADAPT_DST_RECT           0.0f

enum RETURN_CODE {
	CAL_SUCCESS = 0,
	CAL_PARAM_ERROR,
	CAL_REACH_LIMIT,
};

static bool isApproximatelyTarget(float value, const float target) {
    float tolerance = 1e-6;
    return fabsf(value - target) <= tolerance;
}

static float DisTvModeToRatio(dis_tv_mode_e aspect)
{
	float ratio = RATIO_AUTO_ADAPT_DST_RECT;
	if (aspect == DIS_TV_16_9) {
		ratio = 16 / 9.0f;
	} else if (aspect == DIS_TV_4_3) {
		ratio = 4 / 3.0f;
	}
	return ratio;
}

static void Swap(uint16_t *w, uint16_t *h)
{
	uint16_t tmp = *w;
	*w = *h;
	*h = tmp;
}

static void SetRectAlign(dis_area_t *rect, dis_area_t screenInfo, float xOffsetFactor, float yOffsetFactor)
{
	if (isApproximatelyTarget(xOffsetFactor, ALIGN_CENTER_OFFSET_FACTOR))
		rect->x = (screenInfo.w - rect->w) / 2;
	else
		rect->x = screenInfo.w * xOffsetFactor;
	if (isApproximatelyTarget(yOffsetFactor, ALIGN_CENTER_OFFSET_FACTOR))
		rect->y = (screenInfo.h - rect->h) / 2;
	else
		rect->y = screenInfo.h * yOffsetFactor;
	rect->x += screenInfo.x;
	rect->y += screenInfo.y;
}

static int CalculateKeystoneParam(int dir, uint16_t *topWidth, uint16_t *bottomWidth, uint16_t step, uint16_t minWidth)
{
	uint16_t maxWidth = *topWidth > *bottomWidth ? *topWidth : *bottomWidth;
	if (dir == HSVC_KEYSTONE_TOP) {
		if (*bottomWidth < maxWidth) {
			*bottomWidth += step;
			if (*bottomWidth > maxWidth)
				*bottomWidth = maxWidth;
			*topWidth = maxWidth;
		} else {
			if (*topWidth == minWidth)
				return CAL_REACH_LIMIT;
			*topWidth -= step;
			if (*topWidth < minWidth)
				*topWidth = minWidth;
			*bottomWidth = maxWidth;
		}
	} else if (dir == HSVC_KEYSTONE_BOTTOM) {
		if (*topWidth < maxWidth) {
			*topWidth += step;
			if (*topWidth > maxWidth)
				*topWidth = maxWidth;
			*bottomWidth = maxWidth;
		} else {
			if (*bottomWidth == minWidth)
				return CAL_REACH_LIMIT;
			*bottomWidth -= step;
			if (*bottomWidth < minWidth)
				*bottomWidth = minWidth;
			*topWidth = maxWidth;
		}
	}
	return CAL_SUCCESS;
}

static int CalculateZoomArea(dis_area_t *srcRect, dis_area_t *dstRect, float zoomFactor, float targetRatio)
{
	if (dstRect->w == 0 || dstRect->h == 0) {
		return CAL_PARAM_ERROR;
	}
	float curRatio = dstRect->w / (float)dstRect->h;
	if (isApproximatelyTarget(targetRatio, RATIO_AUTO_ADAPT_DST_RECT))
		targetRatio = curRatio;

	if (zoomFactor <= 1.0f) {
		if (targetRatio > curRatio) {
			dstRect->w = (uint16_t)(dstRect->w * zoomFactor);
			dstRect->h = (uint16_t)(dstRect->w / targetRatio);
		} else {
			dstRect->h = (uint16_t)(dstRect->h * zoomFactor);
			dstRect->w = (uint16_t)(dstRect->h * targetRatio);
		}
	} else {
		float srcWidthByZoom = srcRect->w / zoomFactor;
		float srcHeightByZoom = srcRect->h / zoomFactor;
 
		if (targetRatio > curRatio) {
			srcHeightByZoom *= targetRatio / curRatio;
			if (srcHeightByZoom > srcRect->h) {
				dstRect->h = (uint16_t)(dstRect->h * srcRect->h / srcHeightByZoom);
				srcHeightByZoom = srcRect->h;
			}
		} else {
			srcWidthByZoom *= curRatio / targetRatio;
			if (srcWidthByZoom > srcRect->w) {
				dstRect->w = (uint16_t)(dstRect->w * srcRect->w / srcWidthByZoom);
				srcWidthByZoom = srcRect->w;
			}
		}
		srcRect->w = (uint16_t)srcWidthByZoom;
		srcRect->h = (uint16_t)srcHeightByZoom;
	}
	return CAL_SUCCESS;
}

static int ConvertRealAreaToLogicalArea(dis_area_t *rect, float screenRatio, float sysRatio, uint16_t fullW, uint16_t fullH)
{
	float wFactor = 1.0f, hFactor = 1.0f;
	float screenLogicalRatio = fullW / (float)fullH;
	if (screenRatio > sysRatio) {
		wFactor = screenLogicalRatio / screenRatio;
	} else {
		hFactor = screenRatio / screenLogicalRatio;
	}
	uint16_t w = (uint16_t)(rect->w * wFactor);
	uint16_t h = (uint16_t)(rect->h * hFactor);
	rect->x = rect->x + (rect->w - w) / 2;
	rect->y = rect->y + (rect->h - h) / 2;
	rect->w = w;
	rect->h = h;
}

static int ConvertVerticalDisArea(HsvcPropertyDisArea *rect, uint16_t fullW, uint16_t fullH, rotate_type_e rotate)
{
	uint16_t backupW = (uint32_t)fullW * rect->h / fullH;
	rect->h = (uint32_t)fullH * rect->w / fullW;
	rect->w = backupW;
	uint16_t backupX = (uint32_t)fullW * rect->y / fullH;
	if (rotate == ROTATE_TYPE_90)
		rect->y = fullH - rect->h - (uint32_t)fullH * rect->x / fullW;
	else if (rotate == ROTATE_TYPE_270)
		rect->y = (uint32_t)fullH * rect->x / fullW;
	rect->x = backupX;
	return CAL_SUCCESS;
}

static int ConvertAreaToMetadata(const HsvcPropertyDisArea *rect, uint16_t fullW, uint16_t fullH,
									float *zoomFactor, float *ratio,
									float *xOffsetFactor, float *yOffsetFactor)
{
	float factorW = rect->w / (float)fullW;
	float factorH = rect->h / (float)fullH;
	*zoomFactor = factorW > factorH ? factorW : factorH;
	*ratio = rect->w / (float)rect->h;
	*xOffsetFactor = rect->x / (float)fullW;
	*yOffsetFactor = rect->y / (float)fullH;
}

static void amend_dis_area(dis_area_t *rect)
{
	if (rect->w > 3) {
		rect->w -= 3;
		rect->x += 2;
	}
	if (rect->h > 3) {
		rect->h -= 3;
		rect->y += 2;
	}
}
