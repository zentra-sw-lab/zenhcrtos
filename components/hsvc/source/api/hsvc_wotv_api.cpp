#include <cerrno>
#include <cstdint>
#include <cstring>

#include "hsvc_wotv_api.hpp"

namespace HSVC {

WoTvApi::WoTvApi()
{
    mIdentity = SAMGR_GetIdentity(HSVC_WOTV_SERVICE_NAME, nullptr);
}

struct WoTvCallbackResult : CallbackResult {
    void *response;
    uint32_t responseSize;

    WoTvCallbackResult(void *response, uint32_t responseSize)
        : CallbackResult(-1), response(response), responseSize(responseSize) {}
};

static void WoTvResponseHandler(const Request *request, const Response *response)
{
    auto *result = reinterpret_cast<WoTvCallbackResult *>(
        static_cast<uintptr_t>(request->opaque));

    if (response == nullptr) {
        result->ret = -EIO;
        return;
    }
    if (response->len == 0) {
        result->ret = static_cast<int>(reinterpret_cast<intptr_t>(response->data));
        return;
    }
    if (response->data == nullptr || response->len != result->responseSize) {
        result->ret = -EIO;
        return;
    }
    std::memcpy(result->response, response->data, result->responseSize);
    result->ret = *static_cast<const int *>(response->data);
}

int WoTvApi::SendSms(const HsvcWoTvSmsReq &request, HsvcWoTvSmsResp &response)
{
    HsvcWoTvSmsReq local = request;
    WoTvCallbackResult result(&response, sizeof(response));
    local.mobile[sizeof(local.mobile) - 1] = '\0';
    return SimpleRequest(HSVC_WOTV_MSG_SEND_SMS, WoTvResponseHandler,
                         result, &local, sizeof(local));
}

int WoTvApi::VerifySms(const HsvcWoTvVerifyReq &request,
                       HsvcWoTvVerifyResp &response)
{
    HsvcWoTvVerifyReq local = request;
    WoTvCallbackResult result(&response, sizeof(response));
    local.mobile[sizeof(local.mobile) - 1] = '\0';
    local.verifyCode[sizeof(local.verifyCode) - 1] = '\0';
    return SimpleRequest(HSVC_WOTV_MSG_VERIFY_SMS, WoTvResponseHandler,
                         result, &local, sizeof(local));
}

int WoTvApi::QueryCard(const HsvcWoTvCardReq &request, HsvcWoTvCardResp &response)
{
    HsvcWoTvCardReq local = request;
    WoTvCallbackResult result(&response, sizeof(response));
    local.mobile[sizeof(local.mobile) - 1] = '\0';
    local.platform[sizeof(local.platform) - 1] = '\0';
    return SimpleRequest(HSVC_WOTV_MSG_QUERY_CARD, WoTvResponseHandler,
                         result, &local, sizeof(local));
}

int WoTvApi::PlayMd5(const HsvcWoTvPlayReq &request, HsvcWoTvPlayResp &response)
{
    HsvcWoTvPlayReq local = request;
    WoTvCallbackResult result(&response, sizeof(response));
    local.videoId[sizeof(local.videoId) - 1] = '\0';
    local.superVideoId[sizeof(local.superVideoId) - 1] = '\0';
    local.cid[sizeof(local.cid) - 1] = '\0';
    local.videoType[sizeof(local.videoType) - 1] = '\0';
    local.superCid[sizeof(local.superCid) - 1] = '\0';
    local.tid[sizeof(local.tid) - 1] = '\0';
    local.uid[sizeof(local.uid) - 1] = '\0';
    local.start[sizeof(local.start) - 1] = '\0';
    local.end[sizeof(local.end) - 1] = '\0';
    return SimpleRequest(HSVC_WOTV_MSG_PLAY_MD5, WoTvResponseHandler,
                         result, &local, sizeof(local));
}

} // namespace HSVC
