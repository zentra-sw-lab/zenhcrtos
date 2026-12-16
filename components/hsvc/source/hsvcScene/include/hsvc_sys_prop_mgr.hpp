#pragma once
#include "hsvc_api.hpp"
#include "hsvc_sys_prop_mgr_var_interface.h"
#include <mutex>

namespace HSVC::SYS_PROP_MGR {

enum EQMode {
	EQ_NORMAL = 0,
	EQ_ROCK,
	EQ_POP,
	EQ_JAZZ,
	EQ_CLASSIC,
	EQ_VOICE,
	EQ_CUSTOM,
};

struct AudioProp {
	unsigned char mOutputDevice;
	unsigned char mMappedOutputDevice;
	unsigned char mDigitalOutputFormat;
	unsigned char mVolume;
	unsigned char mMute;
	unsigned char mOutputDuplicateMode;
	unsigned char mLrBalanceOnOff;
	unsigned char mEqOnOff;
	unsigned char mEqMode;
	unsigned char mTwoToneOnOff;
	char mLrBalanceParam;
	HsvcPropertyEqParam mEqParam;
	HsvcPropertyTwoToneParam mTwoToneParam;

	HSVC::AudioPropertyApi mAudioApi;
	AudioProp();
	~AudioProp() = default;
};

struct DisProp {
	unsigned char mContrast;
	unsigned char mBrightness;
	unsigned char mColor;
	unsigned char mSharpness;
	unsigned char mHue;
	unsigned char mFlipMode;
	unsigned char mUiLayout;
	unsigned char mPwmBlight;
	unsigned int mVcom;

	HSVC::DisplayPropertyApi mDisplayApi;
	HSVC::SystemPropertyApi mSystemApi;
	DisProp();
	~DisProp() = default;
};

class StateMgr {
private:
    AudioProp *mAudioProp;
    DisProp *mDisProp;

    StateMgr();

    StateMgr(const StateMgr&) = delete;
    StateMgr& operator=(const StateMgr&) = delete;

public:
    static StateMgr& Instance() {
        static StateMgr instance;
        return instance;
    }

    AudioProp* GetAudioProp() { return mAudioProp; }
    DisProp* GetDisProp() { return mDisProp; }

    void ReloadFromProperty();
    ~StateMgr();
};

}
