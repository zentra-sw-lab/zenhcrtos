#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_cvbsrx_api.hpp"

namespace HSVC
{

CvbsRxApi::CvbsRxApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CVBSRX_SERVICE, NULL);
}

int CvbsRxApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CVBSRX_MSG_OPEN_SESSION);
}

int CvbsRxApi::Start(HsvcCvbsRxInitArgs &args)
{
	HsvcCvbsRxInitArgs *req = (HsvcCvbsRxInitArgs *)::malloc(sizeof(HsvcCvbsRxInitArgs));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CVBSRX_MSG_START, req, sizeof(*req));
}

int CvbsRxApi::Stop(void)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_STOP);
}

int CvbsRxApi::Stop_PND(void)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_STOP_PND);
}

int CvbsRxApi::Training(void)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_TRAINING);
}

int CvbsRxApi::IsPlugin(void)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_GET_PLUGIN);
}

int CvbsRxApi::GetTvDecStatus(void)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_GET_TV_DEC_STATUS);
}

int CvbsRxApi::SetTraningVal(int val)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_SET_TRAINING_DC, (void *)val);
}

unsigned char CvbsRxApi::GetTraningVal(void) const
{
	return (unsigned char)SimpleRequest(HSVC_CVBSRX_MSG_GET_TRAINING_DC);
}

int CvbsRxApi::GetTvDecIsResumeStatus(void)
{
	return SimpleRequest(HSVC_CVBSRX_MSG_GET_TV_DEC_IS_RESUME_STATUS);
}

} // namespace HSVC
