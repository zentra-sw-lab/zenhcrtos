#pragma once
#include "hsvc_api.hpp"




namespace HSVC {
    
    class ScreenshotApi : public BaseApi {
    public:
        ScreenshotApi();
        ~ScreenshotApi() = default;
        int ScreenshotStart(void);
        int ScreenshotStop(void);

    };

}  // namespace HSVC