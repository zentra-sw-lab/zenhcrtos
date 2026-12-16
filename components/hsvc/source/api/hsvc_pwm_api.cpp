#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_pwm_api.hpp"
#include <hsvc_pwm.h>

namespace HSVC
{
PwmApi::PwmApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_PWM_SERVICE, NULL);
}

int PwmApi::SetVcom(uint32 vcom_level)
{
	return SimpleRequest(HSVC_PWM_MSG_SET_VCOM, (void *)vcom_level);
}

} // namespace HSVC
