#pragma once

#include "hsvc_base_api.hpp"
#include "hsvc_wotv.h"

namespace HSVC {

class WoTvApi : public BaseApi {
public:
    WoTvApi();
    ~WoTvApi() = default;

    int SendSms(const HsvcWoTvSmsReq &request, HsvcWoTvSmsResp &response);
    int VerifySms(const HsvcWoTvVerifyReq &request,
                  HsvcWoTvVerifyResp &response);
    int QueryCard(const HsvcWoTvCardReq &request, HsvcWoTvCardResp &response);
    int PlayMd5(const HsvcWoTvPlayReq &request, HsvcWoTvPlayResp &response);
};

} // namespace HSVC
