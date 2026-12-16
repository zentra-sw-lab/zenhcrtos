#include <hsvc_com_inner.h>
#include <errno.h>
#include <hudi/hudi_display.h>
#include "display_struct_converter.c"

int ExecuteSetAspect(const HsvcAspectInfo *aspectInfo)
{
	if (aspectInfo == NULL)
		return -EINVAL;
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_aspect_mode_t aspectInfoInner = { 0 };
	HsvcAspectInfo_to_dis_aspect_mode_t(aspectInfo, &aspectInfoInner);
	int rc = hudi_display_aspect_set(handle, &aspectInfoInner);
	if (rc != 0)
		printf("%s:%d: execute set aspect failed, ret: %d\r\n", __func__, __LINE__, rc);

	hudi_display_close(handle);
	return rc;
}

int ExecuteSetDisZoom(const HsvcZoomInfo *zoomInfo)
{
	if (zoomInfo == NULL)
		return -EINVAL;
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_zoom_t zoomInfoInner = { 0 };
	HsvcZoomInfo_to_dis_zoom_t(zoomInfo, &zoomInfoInner);
	printf("DE Execute zoom: [src]%d, %d, %d, %d, [dst]%d, %d, %d, %d\n",
		zoomInfoInner.src_area.x,zoomInfoInner.src_area.y,zoomInfoInner.src_area.w,zoomInfoInner.src_area.h,
		zoomInfoInner.dst_area.x,zoomInfoInner.dst_area.y,zoomInfoInner.dst_area.w,zoomInfoInner.dst_area.h);
	int rc = hudi_display_zoom_set(handle, &zoomInfoInner);
	if (rc != 0)
		printf("%s:%d: execute set dis zoom failed, ret: %d\r\n", __func__, __LINE__, rc);

	hudi_display_close(handle);
	return rc;
}

static HsvcMultiDisInfo s_multiDisInfo = { 0, };
static void MultiDisCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_INFOR)
		s_multiDisInfo = *(HsvcMultiDisInfo*)response->data;
}

void GetMultiDisInfo(HsvcPropertyMultiDisSrc multiSrc, HsvcMultiDisInfo *disInfo)
{
	if (MULTI_DIS_NONE == multiSrc) {
		disInfo->disCfg.disMode = HSVC_MULTIDIS_OFF;
		disInfo->disCfg.disRotateEffect = HSVC_DIS_ROTATE_EFFECT_ALL;
		disInfo->disSrc.multiSrc = MULTI_DIS_NONE;
		disInfo->disSrc.disType = HSVC_DIS_TYPE_HD;
		disInfo->disSrc.disLayer = HSVC_DIS_LAYER_MAIN;
		return;			
	}

	Request request = {
		.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_INFOR,
		.data = (void*)multiSrc
	};

	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	SAMGR_SendRequestSync(&id, &request, MultiDisCallback);

	*disInfo = s_multiDisInfo;
}

void GetMultiDisSetting(HsvcPropertyMultiDisSrc multiSrc, HsvcMultiDisSetting *disSetting)
{
	HsvcMultiDisInfo *disInfo;
	HsvcMultiDisInfo disInfoTmp;
	disInfo = &disInfoTmp;

	GetMultiDisInfo(multiSrc, &disInfoTmp);

	disSetting->disMode = disInfo->disCfg.disMode;
	disSetting->pbpMode = VIDEO_PBP_OFF;
	disSetting->screenMode = VIDEO_PBP_SCREEN_ALL;
	disSetting->disType = DIS_TYPE_HD;
	disSetting->disLayer = DIS_LAYER_MAIN;
	if (HSVC_MULTIDIS_OFF == disInfo->disCfg.disMode) {

	} else if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == disInfo->disCfg.disMode) {

		disSetting->pbpMode = VIDEO_PBP_2P_ON;

		if (HSVC_DIS_TYPE_UHD == disInfo->disSrc.disType)
			disSetting->disType = DIS_TYPE_UHD;
		if (HSVC_DIS_LAYER_AUXP == disInfo->disSrc.disLayer)
			disSetting->disLayer = DIS_LAYER_AUXP;

	} else if (HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == disInfo->disCfg.disMode) {

		disSetting->pbpMode = VIDEO_PBP_MULTI_SCREEN_ON;

		if (HSVC_DIS_ROTATE_EFFECT_ALL == disInfo->disCfg.disRotateEffect)
			disSetting->screenMode = VIDEO_PBP_SCREEN_ALL;
		else if (HSVC_DIS_ROTATE_EFFECT_PRIMARY == disInfo->disCfg.disRotateEffect)
			disSetting->screenMode = VIDEO_PBP_SCREEN_PRIMARY;
		else
			disSetting->screenMode = VIDEO_PBP_SCREEN_SECONDARY;

		if (HSVC_DIS_TYPE_UHD == disInfo->disSrc.disType)
			disSetting->disType = DIS_TYPE_UHD;
		if (HSVC_DIS_LAYER_AUXP == disInfo->disSrc.disLayer)
			disSetting->disLayer = DIS_LAYER_AUXP;

	} else if (HSVC_MULTIDIS_DUAL_DEC_SINGLE_OUTPUT == disInfo->disCfg.disMode) {

		disSetting->pbpMode = VIDEO_PBP_2P_ON;

		//There is only one display engine for single display output mode,
		//So fixed use DIS_TYPE_HD
		disSetting->disType = DIS_TYPE_HD;

		if (HSVC_DIS_LAYER_AUXP == disInfo->disSrc.disLayer)
			disSetting->disLayer = DIS_LAYER_AUXP;
	}

}

//Get the fixed output zoom rect area for aux layer
int GetAuxLayerZoomScreen(dis_type_e disType, HsvcPropertyDisArea *area)
{
	hudi_handle handle = NULL;
	if (hudi_display_open(&handle))
		return -1;

	dis_area_t disArea = { 0, };
	if (!hudi_display_screen_info_get(handle, disType, &disArea)) {
		if (disArea.w >= disArea.h) {
			//Screen is horizontal
			area->x = AUXP_SCREEN_X;
			area->y = AUXP_SCREEN_Y;
			area->w = AUXP_SCREEN_W;
			area->h = AUXP_SCREEN_H;
		} else {
			//Screen is vertical
			area->x = 0;
			area->y = 0;
			area->w = AUXP_SCREEN_W;
			area->h = AUXP_SCREEN_H;
		}
	}
	
	hudi_display_close(handle);
	return 0;
}

