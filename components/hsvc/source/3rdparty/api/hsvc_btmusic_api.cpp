#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_btmusic_api.hpp"

namespace HSVC
{

BtMusicApi::BtMusicApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_BTMUSIC_SERVICE, NULL);
}

int BtMusicApi::PowerOff(void)
{
	return SimpleRequest(HSVC_BTMUSIC_MSG_POWER_OFF);
}

}
