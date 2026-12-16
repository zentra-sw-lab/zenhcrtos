#ifndef __WOTV_INTERNAL_H__
#define __WOTV_INTERNAL_H__

#include <stddef.h>

#include "hsvc_wotv.h"

int WoTvSendSms(const HsvcWoTvSmsReq *request, HsvcWoTvSmsResp *response);
int WoTvVerifySms(const HsvcWoTvVerifyReq *request,
                  HsvcWoTvVerifyResp *response);
int WoTvQueryCard(const HsvcWoTvCardReq *request, HsvcWoTvCardResp *response);
int WoTvPlayAuth(const HsvcWoTvPlayReq *request, HsvcWoTvPlayResp *response);
int WoTvPlayMd5(const HsvcWoTvPlayReq *request, HsvcWoTvPlayResp *response);
int WoTvSeriesCacheGetCount(const char *superCid, const char *uid,
                            uint32_t *count, char *cardId,
                            size_t cardIdSize);
int WoTvSeriesCacheGetCid(const char *superCid, const char *uid,
                          uint32_t index, char *cid, size_t cidSize);
int WoTvSeriesCacheGetTitle(const char *superCid, const char *uid,
                            char *title, size_t titleSize);
int WoTvMediaCacheGetItem(const char *cardId, const char *uid,
                          const char *cid, HsvcWoTvCardItem *item);
int WoTvSetCacheCheckInterval(uint32_t intervalSeconds);
uint32_t WoTvGetCacheCheckInterval(void);
/* The periodic checker uses a single in-flight request. */
int WoTvCacheCheckTrySchedule(void);
void WoTvCacheCheckComplete(void);
int WoTvCacheCheckIsPending(void);
int WoTvCheckCachedCards(void);
typedef struct {
    uint32_t intervalSeconds;
    /* Total number of checker runs started, including a currently running run. */
    uint32_t totalRuns;
    /* Number of cached card requests selected in the current/last run. */
    uint32_t checkedCards;
    /* Number of cached card entries whose content hash changed in the
     * current/last run. */
    uint32_t changedCards;
    int lastResult;
    int running;
    int pending;
} WoTvCacheCheckStatus;
void WoTvGetCacheCheckStatus(WoTvCacheCheckStatus *status);
void WoTvPrintCacheCheckStatus(void);
void WoTvPrintCardJson(const char *cid);
void WoTvPrintCacheStats(void);

#endif
