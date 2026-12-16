#include "hsvc_com.h"
#include "hsvc_wotv.h"
#include "wotv_internal.h"

#include <curl/curl.h>
#include <log_inner.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Identity g_wotvServiceIdentity = INVALID_IDENTITY;
static pthread_t g_wotvCacheCheckThread;
static int g_wotvCacheCheckThreadStarted;
static pthread_mutex_t g_wotvCacheCheckLock = PTHREAD_MUTEX_INITIALIZER;
static int g_wotvCacheCheckPending;

int WoTvCacheCheckTrySchedule(void)
{
    int scheduled = 0;

    (void)pthread_mutex_lock(&g_wotvCacheCheckLock);
    if (!g_wotvCacheCheckPending) {
        g_wotvCacheCheckPending = 1;
        scheduled = 1;
    }
    (void)pthread_mutex_unlock(&g_wotvCacheCheckLock);
    return scheduled;
}

void WoTvCacheCheckComplete(void)
{
    (void)pthread_mutex_lock(&g_wotvCacheCheckLock);
    g_wotvCacheCheckPending = 0;
    (void)pthread_mutex_unlock(&g_wotvCacheCheckLock);
}

int WoTvCacheCheckIsPending(void)
{
    int pending;

    (void)pthread_mutex_lock(&g_wotvCacheCheckLock);
    pending = g_wotvCacheCheckPending;
    (void)pthread_mutex_unlock(&g_wotvCacheCheckLock);
    return pending;
}

static uint64_t WoTvServiceMonotonicMs(void)
{
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) {
        return 0;
    }
    return (uint64_t)value.tv_sec * 1000U + (uint64_t)value.tv_nsec / 1000000U;
}

static uint32_t WoTvServiceElapsedMs(uint64_t start)
{
    uint64_t end = WoTvServiceMonotonicMs();
    uint64_t elapsed = end >= start ? end - start : 0;
    return elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;
}

static void *WoTvCacheCheckThread(void *argument)
{
    (void)argument;
    for (;;) {
        uint32_t intervalSeconds = WoTvGetCacheCheckInterval();
        uint32_t waitedSeconds = 0;
        Request request = {0};

        if (intervalSeconds == 0) intervalSeconds = 1;
        /* Wake once per second so a runtime interval update takes effect
         * promptly instead of waiting for the previous long sleep. */
        while (waitedSeconds < intervalSeconds) {
            if (WoTvGetCacheCheckInterval() != intervalSeconds) break;
            (void)sleep(1);
            ++waitedSeconds;
        }
        if (WoTvGetCacheCheckInterval() != intervalSeconds) continue;
        /* Do not enqueue another network check while the previous request is
         * still queued or executing.  A slow card/detail request must not
         * build an unbounded service-message backlog when the interval is
         * configured shorter than the request duration. */
        if (!WoTvCacheCheckTrySchedule()) continue;
        request.msgId = HSVC_WOTV_MSG_CACHE_CHECK;
        if (g_wotvServiceIdentity.serviceId != INVALID_INDEX) {
            int ret = SAMGR_SendRequest(&g_wotvServiceIdentity, &request, NULL);
            if (ret != 0) {
                WoTvCacheCheckComplete();
                hsvc_log(HSVC_LL_WARNING,
                         "WoTv cache check request failed: %d", ret);
            }
        } else {
            WoTvCacheCheckComplete();
        }
    }
    return NULL;
}

static const char *WoTvGetName(Service *service)
{
    (void)service;
    return HSVC_WOTV_SERVICE_NAME;
}

static BOOL WoTvInitialize(Service *service, Identity identity)
{
    Topic topic = TOPIC_HSVC_WOTV_NOTIFY;

    (void)service;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        hsvc_log(HSVC_LL_ERROR, "WoTv curl initialization failed");
        return FALSE;
    }
    g_wotvServiceIdentity = identity;
    SAMGR_AddTopic(&topic);
    if (!g_wotvCacheCheckThreadStarted) {
        pthread_attr_t attr;
        int ret;

        ret = pthread_attr_init(&attr);
        if (ret == 0) {
            (void)pthread_attr_setstacksize(&attr, 0x2000);
            (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            ret = pthread_create(&g_wotvCacheCheckThread, &attr,
                                 WoTvCacheCheckThread, NULL);
            (void)pthread_attr_destroy(&attr);
        }
        if (ret != 0) {
            hsvc_log(HSVC_LL_WARNING,
                     "WoTv cache check thread creation failed: %d", ret);
        } else {
            g_wotvCacheCheckThreadStarted = 1;
        }
    }
    return TRUE;
}

static BOOL WoTvMessageHandle(Service *service, Request *request)
{
    Response response = {0};
    void *result = NULL;
    uint32_t resultSize = 0;
    uint64_t started;

    (void)service;
    if (request == NULL) {
        return FALSE;
    }
    if (request->msgId == HSVC_WOTV_MSG_CACHE_CHECK) {
        int ret = WoTvCheckCachedCards();
        WoTvCacheCheckComplete();
        if (ret != HSVC_WOTV_OK) {
            hsvc_log(HSVC_LL_WARNING, "WoTv cache check failed: %d", ret);
        }
        return TRUE;
    }
    started = WoTvServiceMonotonicMs();

    switch (request->msgId) {
    case HSVC_WOTV_MSG_SEND_SMS:
        resultSize = sizeof(HsvcWoTvSmsResp);
        result = calloc(1, resultSize);
        if (result != NULL) {
            WoTvSendSms(request->data != NULL &&
                        request->len == sizeof(HsvcWoTvSmsReq) ?
                        (const HsvcWoTvSmsReq *)request->data : NULL,
                        (HsvcWoTvSmsResp *)result);
        }
        break;
    case HSVC_WOTV_MSG_QUERY_CARD:
        resultSize = sizeof(HsvcWoTvCardResp);
        result = calloc(1, resultSize);
        if (result != NULL) {
            WoTvQueryCard(request->data != NULL &&
                          request->len == sizeof(HsvcWoTvCardReq) ?
                          (const HsvcWoTvCardReq *)request->data : NULL,
                          (HsvcWoTvCardResp *)result);
        }
        break;
    case HSVC_WOTV_MSG_PLAY_MD5:
        resultSize = sizeof(HsvcWoTvPlayResp);
        result = calloc(1, resultSize);
        if (result != NULL) {
            WoTvPlayAuth(request->data != NULL &&
                        request->len == sizeof(HsvcWoTvPlayReq) ?
                        (const HsvcWoTvPlayReq *)request->data : NULL,
                        (HsvcWoTvPlayResp *)result);
        }
        break;
    case HSVC_WOTV_MSG_VERIFY_SMS:
        resultSize = sizeof(HsvcWoTvVerifyResp);
        result = calloc(1, resultSize);
        if (result != NULL) {
            WoTvVerifySms(request->data != NULL &&
                          request->len == sizeof(HsvcWoTvVerifyReq) ?
                          (const HsvcWoTvVerifyReq *)request->data : NULL,
                          (HsvcWoTvVerifyResp *)result);
        }
        break;
    case HSVC_WOTV_MSG_SET_CACHE_CHECK_INTERVAL: {
        HsvcWoTvCacheCheckConfigResp *config;
        HsvcWoTvCacheCheckConfigReq *input =
            request->data != NULL &&
            request->len == sizeof(HsvcWoTvCacheCheckConfigReq) ?
            (HsvcWoTvCacheCheckConfigReq *)request->data : NULL;

        resultSize = sizeof(HsvcWoTvCacheCheckConfigResp);
        result = calloc(1, resultSize);
        if (result != NULL) {
            config = (HsvcWoTvCacheCheckConfigResp *)result;
            config->ret = input == NULL ? HSVC_WOTV_ERR_INVALID :
                WoTvSetCacheCheckInterval(input->intervalSeconds);
            config->intervalSeconds = WoTvGetCacheCheckInterval();
        }
        break;
    }
    default:
        hsvc_log(HSVC_LL_WARNING, "Unknown WoTv msg: %d", request->msgId);
        return FALSE;
    }

    if (result == NULL) {
        response.data = (void *)(intptr_t)HSVC_WOTV_ERR_NOMEM;
        response.len = 0;
    } else {
        uint32_t elapsedMs = WoTvServiceElapsedMs(started);
        if (request->msgId == HSVC_WOTV_MSG_SEND_SMS) {
            ((HsvcWoTvSmsResp *)result)->elapsedMs = elapsedMs;
        } else if (request->msgId == HSVC_WOTV_MSG_QUERY_CARD) {
            ((HsvcWoTvCardResp *)result)->elapsedMs = elapsedMs;
        } else if (request->msgId == HSVC_WOTV_MSG_PLAY_MD5) {
            ((HsvcWoTvPlayResp *)result)->elapsedMs = elapsedMs;
        } else if (request->msgId == HSVC_WOTV_MSG_VERIFY_SMS) {
            ((HsvcWoTvVerifyResp *)result)->elapsedMs = elapsedMs;
        }
        response.data = result;
        response.len = resultSize;
    }
    SAMGR_SendResponse(request, &response);
    return TRUE;
}

static TaskConfig WoTvGetTaskConfig(Service *service)
{
    TaskConfig config = {LEVEL_HIGH, PRI_NORMAL, 0x5000, 16, SINGLE_TASK};
    (void)service;
    return config;
}

static Service g_wotvService = {
    WoTvGetName,
    WoTvInitialize,
    WoTvMessageHandle,
    WoTvGetTaskConfig,
};

static void WoTvServiceInit(void)
{
    SAMGR_GetInstance()->RegisterService(&g_wotvService);
    hsvc_log(HSVC_LL_INFO, "Register WoTv Service");
}

SYSEX_SERVICE_INIT(WoTvServiceInit);
