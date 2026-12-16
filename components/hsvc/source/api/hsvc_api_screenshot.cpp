#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_api_screenshot.hpp"



namespace HSVC
{
    ScreenshotApi::ScreenshotApi()
    {
        mIdentity = SAMGR_GetIdentity(HSVC_SCREENSHOT_SERVICE, NULL);
    }

    int ScreenshotApi::ScreenshotStart(void)
    {
         return SimpleRequest(HSVC_SCREENSHOT_MSG_START);
    }
    int ScreenshotApi::ScreenshotStop(void)
    {
         return SimpleRequest(HSVC_SCREENSHOT_MSG_STOP);
    }
}