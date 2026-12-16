#include "hsvc_api.hpp"
#include "hsvc_car_prop_mgr.hpp"

namespace HSVC::CAR_PROP_MGR {

CarPropMgr::CarPropMgr()
{
	mLogoId = mCarApi.GetCarCurBgLogoId();
	mreverseCarTrackLineOnOff = mCarApi.GetCarReverseCarTrackLineOnOff();
	msuspensionOnoff = mCarApi.GetCarSuspensionOnoff();
	mdriveMode = mCarApi.GetCarDriveMode();
	mdefaultPhonelinkType = mCarApi.GetCarDefaultPhonelinkType();
	mdefaultAudioOutput = mCarApi.GetCarDefaultAudioOutput();
	mfmtxFrequency = mCarApi.GetCarFmtxFrequency();
	mlastSceneId = mCarApi.GetCarLastSceneId();
}

void CarPropMgr::SaveAll()
{
	Instance().mCarApi.SaveAll();
}
}

