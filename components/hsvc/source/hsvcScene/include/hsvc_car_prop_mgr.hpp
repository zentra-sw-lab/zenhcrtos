#pragma once
#include "hsvc_api.hpp"
#include <mutex>

namespace HSVC::CAR_PROP_MGR {

class CarPropMgr {
private:
    CarPropMgr();

    CarPropMgr(const CarPropMgr&) = delete;
    CarPropMgr& operator=(const CarPropMgr&) = delete;
public:
	int mLogoId;
	unsigned char mreverseCarTrackLineOnOff;
	unsigned char msuspensionOnoff;
	unsigned char mdriveMode;
	uint16_t      mdefaultPhonelinkType;
	unsigned char mdefaultAudioOutput;
	uint16_t      mfmtxFrequency;
	int 		  mlastSceneId;

	HSVC::CarPropertyApi mCarApi;
	
	static CarPropMgr& Instance() {
		static CarPropMgr instance;
		return instance;
	}
	~CarPropMgr() = default;

	static void SaveAll();
};

}
