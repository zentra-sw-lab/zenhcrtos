#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_display_mgr_api.hpp"

namespace HSVC
{

DisMgrApi::DisMgrApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
}

int DisMgrApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_HDMIRX_MSG_OPEN_SESSION);
}

int DisMgrApi::SetDisplayOnoff(bool on)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_DISPLAY_ONOFF, (void *)on);
}

int DisMgrApi::SetOSDOnoff(bool on)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_OSD_ONOFF, (void *)on);
}

int DisMgrApi::SetContrast(uint32 contrast)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_CONTRAST, (void *)contrast);
}

int DisMgrApi::SetBrightness(uint32 brightness)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_BRIGHTNESS, (void *)brightness);
}

int DisMgrApi::SetColor(uint32 color)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_COLOR, (void *)color);
}

int DisMgrApi::SetSharpness(uint32 sharpness)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_SHARPNESS, (void *)sharpness);
}

int DisMgrApi::SetHue(uint32 hue)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_HUE, (void *)hue);
}

int DisMgrApi::SetColorTemp(void *tempData, uint32 length)
{
	char *data = (char *)::malloc(length);
	if (!data)
		return -ENOMEM;

	::memcpy(data, tempData, length);
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_COLOR_TEMP, (void *)data, length);
}

int DisMgrApi::SetPqBlob(HsvcDisType disType, const void *data, uint32 length)
{
	if (!data || length == 0)
		return -EINVAL;
	if (length > (uint32)~0U - sizeof(HsvcPqBlobCfg))
		return -EINVAL;

	uint32 reqLen = sizeof(HsvcPqBlobCfg) + length;
	HsvcPqBlobCfg *req = (HsvcPqBlobCfg *)::malloc(reqLen);
	if (!req)
		return -ENOMEM;

	req->disType = disType;
	req->size = length;
	::memcpy(req->data, data, length);

	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_PQ_BLOB, (void *)req, reqLen);
}

int DisMgrApi::SetSharpnessIndex(HsvcDisType disType, uint32 index)
{
	HsvcPqIndex *req = (HsvcPqIndex *)::malloc(sizeof(HsvcPqIndex));
	if (!req)
		return -ENOMEM;

	req->disType = disType;
	req->index = index;

	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_SHARPNESS_INDEX, (void *)req, sizeof(HsvcPqIndex));
}

int DisMgrApi::SetColorTempIndex(HsvcDisType disType, uint32 index)
{
	HsvcPqIndex *req = (HsvcPqIndex *)::malloc(sizeof(HsvcPqIndex));
	if (!req)
		return -ENOMEM;

	req->disType = disType;
	req->index = index;

	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_DISP_COLOR_TEMP_INDEX, (void *)req, sizeof(HsvcPqIndex));
}

struct GetPqCountCallbackResult : CallbackResult
{
	uint32 &count;
	GetPqCountCallbackResult(uint32 &count, int ret = -1)
		: count(count)
		, CallbackResult(ret) {}
};

static void GetPqCountCallback(const Request *request, const Response *response)
{
	auto r = static_cast<GetPqCountCallbackResult *>((void *)request->opaque);
	HsvcPqCount *pqCount = (HsvcPqCount *)response->data;
	if (!pqCount) {
		r->ret = -1;
		return;
	}

	r->ret = 0;
	r->count = pqCount->count;
}

int DisMgrApi::GetSharpnessCount(HsvcDisType disType, uint32 &count)
{
	HsvcPqCount *req = (HsvcPqCount *)::malloc(sizeof(HsvcPqCount));
	if (!req)
		return -ENOMEM;

	req->disType = disType;
	req->count = 0;

	GetPqCountCallbackResult result(count);
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_SHARPNESS_COUNT,
		GetPqCountCallback, result, (void *)req, sizeof(HsvcPqCount));
}

int DisMgrApi::GetColorTempCount(HsvcDisType disType, uint32 &count)
{
	HsvcPqCount *req = (HsvcPqCount *)::malloc(sizeof(HsvcPqCount));
	if (!req)
		return -ENOMEM;

	req->disType = disType;
	req->count = 0;

	GetPqCountCallbackResult result(count);
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_DISP_COLOR_TEMP_COUNT,
		GetPqCountCallback, result, (void *)req, sizeof(HsvcPqCount));
}

int DisMgrApi::SetFlipMode(uint8 flipMode)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_FLIP_MODE, (void *)flipMode);
}

struct GetFlipParamCallbackResult : CallbackResult
{
	HsvcDisplayMgrFlipParam &flipParam;
	GetFlipParamCallbackResult(HsvcDisplayMgrFlipParam &flipParam, int ret = -1)
		: flipParam(flipParam)
		, CallbackResult(ret) {}
};

int DisMgrApi::GetFlipParam(HsvcDisplayMgrFlipParam &filpParam, HsvcDisType disType)
{
	GetFlipParamCallbackResult result(filpParam);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetFlipParamCallbackResult *>((void *)request->opaque);
		HsvcDisplayMgrFlipParam *flipParam = (HsvcDisplayMgrFlipParam*)response->data;
		if (!flipParam) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->flipParam = *flipParam;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM, handler, result, (void*)disType);	
}

int DisMgrApi::SetSystemZoom(float zoomFactor)
{
	void *data = (void *)*(uint32_t *)&zoomFactor;
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM, data);
}

struct GetSysZoomCallbackResult : CallbackResult
{
	HsvcZoomInfo &zoomInfo;
	GetSysZoomCallbackResult(HsvcZoomInfo &zoomInfo, int ret = -1)
		: zoomInfo(zoomInfo)
		, CallbackResult(ret) {}
};

int DisMgrApi::GetSystemZoom(HsvcZoomInfo &zoomInfo)
{
	GetSysZoomCallbackResult result(zoomInfo);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetSysZoomCallbackResult *>((void *)request->opaque);
		HsvcZoomInfo *zoomInfo = (HsvcZoomInfo*)response->data;
		if (!zoomInfo) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->zoomInfo = *zoomInfo;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM, handler, result);
}

int DisMgrApi::SetAspectMode(HsvcAspectMode aspectMode)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ASPECT, (void *)aspectMode);
}

int DisMgrApi::ResetSystemScale(void)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_RESET_SYSTEM_SCALE);
}

int DisMgrApi::SetPlayerZoom(float zoomFactor)
{
	void *data = (void *)*(uint32_t *)&zoomFactor;
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_PLAYER_ZOOM, data);
}

int DisMgrApi::SetPlayerAspect(uint32 aspectMode)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_PLAYER_ASPECT, (void *)aspectMode);
}

int DisMgrApi::GetPlayerAspect()
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_PLAYER_ASPECT);
}

int DisMgrApi::ResetPlayerZoom(void)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_RESET_PLAYER_ZOOM_PARAM);
}

struct SetPlayerAreaResult : CallbackResult
{
	HsvcPropertyDisArea &area;
	SetPlayerAreaResult(HsvcPropertyDisArea &area, int ret = -1)
		: area(area)
		, CallbackResult(ret) {}
};

int DisMgrApi::SetPlayerArea(HsvcDisAreaParam &areaParam, HsvcPropertyDisArea &area)
{
	HsvcDisAreaParam *req = (HsvcDisAreaParam *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = areaParam;
	SetPlayerAreaResult result(area);
	Handler handler = [](const Request *request, const Response *response) {
		HsvcPropertyDisArea *area = (HsvcPropertyDisArea *)response->data;
		auto r = static_cast<SetPlayerAreaResult *>((void *)request->opaque);
		if (area == NULL) {
			printf("[SetPlayerArea failed]\r\n");
			return ;
		}
		r->ret = 0;
		r->area = *area;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_PLAYER_AREA, handler, result, req, sizeof(*req));
}

int DisMgrApi::SetKeystone(HsvcKeystoneDir keystone)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_KEYSTONE, (void*)keystone);
}

int DisMgrApi::ResetKeystone(void)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_RESET_KEYSTONE);
}

int DisMgrApi::SetKeystone4p(HsvcKeystone4pParam &param)
{
	HsvcKeystone4pParam *data = (HsvcKeystone4pParam *)::malloc(sizeof(HsvcKeystone4pParam));
	if (!data)
		return -ENOMEM;
	::memcpy(data, &param, sizeof(HsvcKeystone4pParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_4P, (void *)data, sizeof(HsvcKeystone4pParam));
}

int DisMgrApi::ResetKeystone4p(void)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_RESET_KEYSTONE_4P);
}

int DisMgrApi::SetKeystoneAngle(HsvcKeystoneAngleAdjustParam &param)
{
	HsvcKeystoneAngleAdjustParam *data = (HsvcKeystoneAngleAdjustParam *)::malloc(sizeof(HsvcKeystoneAngleAdjustParam));
	if (!data)
		return -ENOMEM;
	::memcpy(data, &param, sizeof(HsvcKeystoneAngleAdjustParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_ANGLE, (void *)data, sizeof(HsvcKeystoneAngleAdjustParam));
}

struct GetKeystone4pStepsResult : CallbackResult
{
	HsvcKeystone4pStepsInfo &stepsInfo;
	GetKeystone4pStepsResult(HsvcKeystone4pStepsInfo &stepsInfo, int ret = -1)
		: stepsInfo(stepsInfo)
		, CallbackResult(ret) {}
};

int DisMgrApi::GetKeystone4pSteps(HsvcKeystone4pStepsInfo &stepsInfo)
{
	GetKeystone4pStepsResult result(stepsInfo);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetKeystone4pStepsResult *>((void *)request->opaque);
		HsvcKeystone4pStepsInfo *steps = (HsvcKeystone4pStepsInfo*)response->data;
		if (!steps) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->stepsInfo = *steps;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_KEYSTONE_4P_STEPS, handler, result);
}

struct GetKeystoneAngleResult : CallbackResult
{
	HsvcKeystoneAngleInfo &angleInfo;
	GetKeystoneAngleResult(HsvcKeystoneAngleInfo &angleInfo, int ret = -1)
		: angleInfo(angleInfo)
		, CallbackResult(ret) {}
};

int DisMgrApi::GetKeystoneAngle(HsvcKeystoneAngleInfo &angleInfo)
{
	GetKeystoneAngleResult result(angleInfo);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetKeystoneAngleResult *>((void *)request->opaque);
		HsvcKeystoneAngleInfo *angle = (HsvcKeystoneAngleInfo*)response->data;
		if (!angle) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->angleInfo = *angle;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_KEYSTONE_4P_ANGLE, handler, result);
}

int DisMgrApi::SetBackLight(uint32 backlight)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT, (void *)backlight);
}

int DisMgrApi::SetBackLightOnOff(bool on)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT_ONOFF, (void *)on);
}

int DisMgrApi::PlayerZoomMove(HsvcDisZoomMoveDirect dir)
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_PLAYER_ZOOM_MOVE, (void *)dir);
}

void DisMgrApi::SetScreenFullColor(int color)
{
	SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_SCREEN_FULL_COLOR, (void *)color);
}

struct GetFbScaleCallbackResult : CallbackResult
{
	HsvcFbScaleParam &fbScale;
	GetFbScaleCallbackResult(HsvcFbScaleParam &fbScale, int ret = -1)
		: fbScale(fbScale)
		, CallbackResult(ret) {}
};

int DisMgrApi::GetFbScale(HsvcFbScaleParam &fbScale)
{
	GetFbScaleCallbackResult result(fbScale);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetFbScaleCallbackResult *>((void *)request->opaque);
		HsvcFbScaleParam *fbScale = (HsvcFbScaleParam*)response->data;
		if (!fbScale || !fbScale->hDiv || !fbScale->vDiv ||
			!fbScale->hMul || !fbScale->vMul) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->fbScale = *fbScale;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_FB_SCALE, handler, result);
}

struct GetInitRotateCallbackResult : CallbackResult
{
	HsvcDisplayMgrInitRotateParam &initRotate;
	GetInitRotateCallbackResult(HsvcDisplayMgrInitRotateParam &initRotate, int ret = -1)
		: initRotate(initRotate)
		, CallbackResult(ret) {}
};

int DisMgrApi::GetDisplayInitedRotate(int multiSrc, HsvcDisplayMgrInitRotateParam &initRotate)
{
	GetInitRotateCallbackResult result(initRotate);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetInitRotateCallbackResult *>((void *)request->opaque);
		if (!response->data) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->initRotate = *(HsvcDisplayMgrInitRotateParam*)response->data;
	};
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_INIT_ROTATE, handler, result, (void*)multiSrc);
}

int DisMgrApi::SetLayerOrder(HsvcDisplayLayerOrder &order)
{
	HsvcDisplayLayerOrder *data = (HsvcDisplayLayerOrder *)::malloc(sizeof(HsvcDisplayLayerOrder));
	if (!data)
		return -ENOMEM;
	::memcpy(data, &order, sizeof(HsvcDisplayLayerOrder));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_LAYER_ORDER, (void *)data, sizeof(HsvcDisplayLayerOrder));
}

int DisMgrApi::SetDisplayLayerOnoff(HsvcDisplayLayerOnoff &disLayerOnoff)
{
	HsvcDisplayLayerOnoff *data = (HsvcDisplayLayerOnoff *)::malloc(sizeof(HsvcDisplayLayerOnoff));
	if (!data)
		return -ENOMEM;
	::memcpy(data, &disLayerOnoff, sizeof(HsvcDisplayLayerOnoff));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_DISPLAY_LAYER_ONOFF, (void *)data, sizeof(HsvcDisplayLayerOnoff));
}

int DisMgrApi::GetScreenIsVertical()
{
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_GET_SCREEN_IS_VERTICAL);
}

int DisMgrApi::SetGammaConfig(const HsvcDisplayMgrGammaParam &gammaParam)
{
	HsvcDisplayMgrGammaParam *data =
		(HsvcDisplayMgrGammaParam *)::malloc(sizeof(HsvcDisplayMgrGammaParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &gammaParam, sizeof(HsvcDisplayMgrGammaParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_GAMMA_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrGammaParam));
}

int DisMgrApi::SetGrmConfig(const HsvcDisplayMgrGrmParam &param)
{
	HsvcDisplayMgrGrmParam *data =
		(HsvcDisplayMgrGrmParam *)::malloc(sizeof(HsvcDisplayMgrGrmParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrGrmParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_GRM_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrGrmParam));
}

int DisMgrApi::SetGrm3Config(const HsvcDisplayMgrGrm3ConfigParam &param)
{
	HsvcDisplayMgrGrm3ConfigParam *data =
		(HsvcDisplayMgrGrm3ConfigParam *)::malloc(sizeof(HsvcDisplayMgrGrm3ConfigParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrGrm3ConfigParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_GRM3_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrGrm3ConfigParam));
}

int DisMgrApi::SetL3dConfig(const HsvcDisplayMgrL3dParam &param)
{
	HsvcDisplayMgrL3dParam *data =
		(HsvcDisplayMgrL3dParam *)::malloc(sizeof(HsvcDisplayMgrL3dParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrL3dParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_L3D_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrL3dParam));
}

int DisMgrApi::SetAuxpL3dConfig(const HsvcDisplayMgrAuxpL3dParam &param)
{
	HsvcDisplayMgrAuxpL3dParam *data =
		(HsvcDisplayMgrAuxpL3dParam *)::malloc(sizeof(HsvcDisplayMgrAuxpL3dParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrAuxpL3dParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_AUXP_L3D_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrAuxpL3dParam));
}

int DisMgrApi::SetL1dConfig(const HsvcDisplayMgrL1dParam &param)
{
	HsvcDisplayMgrL1dParam *data =
		(HsvcDisplayMgrL1dParam *)::malloc(sizeof(HsvcDisplayMgrL1dParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrL1dParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_L1D_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrL1dParam));
}

int DisMgrApi::SetS2dConfig(const HsvcDisplayMgrS2dParam &param)
{
	HsvcDisplayMgrS2dParam *data =
		(HsvcDisplayMgrS2dParam *)::malloc(sizeof(HsvcDisplayMgrS2dParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrS2dParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_S2D_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrS2dParam));
}

int DisMgrApi::SetDciConfig(const HsvcDisplayMgrDciParam &param)
{
	HsvcDisplayMgrDciParam *data =
		(HsvcDisplayMgrDciParam *)::malloc(sizeof(HsvcDisplayMgrDciParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgrDciParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_DCI_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgrDciParam));
}

int DisMgrApi::Set1dLutConfig(const HsvcDisplayMgr1dLutParam &param)
{
	HsvcDisplayMgr1dLutParam *data =
		(HsvcDisplayMgr1dLutParam *)::malloc(sizeof(HsvcDisplayMgr1dLutParam));
	if (!data)
		return -ENOMEM;

	::memcpy(data, &param, sizeof(HsvcDisplayMgr1dLutParam));
	return SimpleRequest(HSVC_DISPLAYMGR_MSG_SET_1D_LUT_CONFIG,
		(void *)data, sizeof(HsvcDisplayMgr1dLutParam));
}

}
