#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_reverse_api.hpp"
#include <hsvc_reverse.h>

namespace HSVC
{
ReverseApi::ReverseApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_REVERSE_SERVICE, NULL);
}

int ReverseApi::ReverseStart(HsvcReverseInitArgs &args)
{
	HsvcReverseInitArgs *req = (HsvcReverseInitArgs *)::malloc(sizeof(HsvcReverseInitArgs));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_REVERSE_MSG_START, req, sizeof(*req));
}

int ReverseApi::ReversePrepare(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_PREPARE);
}
int ReverseApi::ReverseStop(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_STOP);
}

int ReverseApi::ReverseDisplayInit(HsvcReverseDisInitArgs &args)
{
	HsvcReverseDisInitArgs *req = (HsvcReverseDisInitArgs *)::malloc(sizeof(HsvcReverseDisInitArgs));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_DISPLAY_DISPLAY, req, sizeof(*req));
}

char ReverseApi::GetReversePreview(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_INQUIRY_PREVIEW);
}

char ReverseApi::GetReverseDetect(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_DETECT);
}

int ReverseApi::SetReversePowerOn(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_SET_POWER_ON);
}

int ReverseApi::SetReversePowerOff(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_SET_POWER_OFF);
}

char ReverseApi::GetCameraIsOutput(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_GET_CAMERA_IS_OUTPUT);
}

int ReverseApi::SetServiceReady(void)
{
	return SimpleRequest(HSVC_REVERSE_MSG_READY);
}

int ReverseApi::SetNormalCvbsSwitch(bool enabled)
{
	return SimpleRequest(HSVC_REVERSE_MSG_SET_NORMAL_CVBS_SWITCH,
			     (void *)(intptr_t)enabled);
}

} // namespace HSVC
