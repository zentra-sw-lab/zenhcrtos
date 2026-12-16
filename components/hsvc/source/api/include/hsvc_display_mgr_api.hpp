#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class DisMgrApi : public BaseApi {
public:
	DisMgrApi();
	~DisMgrApi() = default;

	int OpenSession(uint32 sessionId);
	int SetDisplayOnoff(bool on);
	int SetOSDOnoff(bool on);
	int SetContrast(uint32 contrast);
	int SetBrightness(uint32 brightness);
	int SetColor(uint32 color);
	int SetSharpness(uint32 sharpness);
	int SetHue(uint32 hue);
	int SetColorTemp(void *tempData, uint32 length);
	int SetPqBlob(HsvcDisType disType, const void *data, uint32 length);
	int SetSharpnessIndex(HsvcDisType disType, uint32 index);
	int SetColorTempIndex(HsvcDisType disType, uint32 index);
	int GetSharpnessCount(HsvcDisType disType, uint32 &count);
	int GetColorTempCount(HsvcDisType disType, uint32 &count);
	int SetFlipMode(uint8 flipMode);
	int GetFlipParam(HsvcDisplayMgrFlipParam &filpParam, HsvcDisType disType = HSVC_DIS_TYPE_HD);
	int SetSystemZoom(float zoomFactor);
	int GetSystemZoom(HsvcZoomInfo &zoomInfo);
	int SetAspectMode(HsvcAspectMode aspectMode);
	int ResetSystemScale(void);
	int SetPlayerZoom(float zoomFactor);
	int SetPlayerAspect(uint32 aspectMode);
	int GetPlayerAspect();
	int ResetPlayerZoom(void);
	int SetPlayerArea(HsvcDisAreaParam &areaParam, HsvcPropertyDisArea &area);
	int SetDisplayArea(HsvcZoomInfo &zoomInfo);
	int SetKeystone(HsvcKeystoneDir keystone);
	int ResetKeystone(void);
	int SetKeystone4p(HsvcKeystone4pParam &param);
	int ResetKeystone4p(void);
	int SetKeystoneAngle(HsvcKeystoneAngleAdjustParam &param);
	int GetKeystone4pSteps(HsvcKeystone4pStepsInfo &stepsInfo);
	int GetKeystoneAngle(HsvcKeystoneAngleInfo &angleInfo);
	int SetBackLight(uint32 backlight);
	int SetBackLightOnOff(bool on);
	int PlayerZoomMove(HsvcDisZoomMoveDirect dir);
	void SetScreenFullColor(int color);
	int GetFbScale(HsvcFbScaleParam &fbScale);
	int SetLayerOrder(HsvcDisplayLayerOrder &order);
	int SetDisplayLayerOnoff(HsvcDisplayLayerOnoff &disLayerOnoff);
	int GetScreenIsVertical();
	int GetDisplayInitedRotate(int multiSrc, HsvcDisplayMgrInitRotateParam &initRotate);
	int SetGammaConfig(const HsvcDisplayMgrGammaParam &gammaParam);
	int SetGrmConfig(const HsvcDisplayMgrGrmParam &param);
	int SetGrm3Config(const HsvcDisplayMgrGrm3ConfigParam &param);
	int SetL3dConfig(const HsvcDisplayMgrL3dParam &param);
	int SetAuxpL3dConfig(const HsvcDisplayMgrAuxpL3dParam &param);
	int SetL1dConfig(const HsvcDisplayMgrL1dParam &param);
	int SetS2dConfig(const HsvcDisplayMgrS2dParam &param);
	int SetDciConfig(const HsvcDisplayMgrDciParam &param);
	int Set1dLutConfig(const HsvcDisplayMgr1dLutParam &param);
};

}  // namespace HSVC
