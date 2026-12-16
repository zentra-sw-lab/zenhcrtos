#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_audiodec_api.hpp"

namespace HSVC
{

AudioDecApi::AudioDecApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_AUDIODEC_SERVICE, NULL);
}

int AudioDecApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_AUDIODEC_MSG_OPEN_SESSION);
}

int AudioDecApi::PlayWav(bool play)
{
	int id = mSessionId;
	if (play)
	{
		SimpleRequest(HSVC_AUDIODEC_MSG_PLAY_WAV, (void *)id, 0);
	}
	return 0;
}

}
