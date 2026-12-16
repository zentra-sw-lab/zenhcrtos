#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_audio_mgr_api.hpp"

namespace HSVC
{

AudioMgrApi::AudioMgrApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_AUDIOMGR_SERVICE, NULL);
}

int AudioMgrApi::SetOutputMute(bool isMute)
{
	return SimpleRequest(HSVC_AUDIOMGR_MSG_SET_OUTPUT_MUTE, (void *)isMute);
}

}
