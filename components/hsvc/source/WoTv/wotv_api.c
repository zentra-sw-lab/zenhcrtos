#include "wotv_internal.h"
#include "hsvc_com.h"

#include <curl/curl.h>
#include <cjson/cJSON.h>
#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/des3.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/md5.h>
#include <wolfssl/wolfcrypt/pwdbased.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/ssl.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#define WOTV_PROD_ROOT "https://woopen.chinaunicomvideo.cn"
#define WOTV_TIME_URL "http://woopen.chinaunicomvideo.cn/"

#define WOTV_SMS_PATH "/wovideo/sms/sendMsgForOutside"
#define WOTV_CARD_PATH "/wovideo/cooperation/queryCardContent"
#define WOTV_CARD_DETAIL_PATH "/wovideo/cooperation/queryContentPackageDetail"
#define WOTV_PLAY_MD5_PATH "/wovideo/auth/openapimd5auth"

#define WOTV_USERNAME "demo_username"
#define WOTV_USER_TOKEN "demo_usertoken"
#define WOTV_APP_NAME "demo_appname"
#define WOTV_VERSION "3.2.0"

#define WOTV_DES_KEY "kk!3*4@P"
#define WOTV_HTTP_LIMIT (256U * 1024U)
#define WOTV_PLAY_CONCURRENCY 4U
#ifndef WOTV_MEDIA_CACHE_LIMIT
#define WOTV_MEDIA_CACHE_LIMIT 120U
#endif
#define WOTV_CARD_CACHE_LIMIT 4U
#define WOTV_SERIES_CACHE_LIMIT 32U
#define WOTV_VERIFY_CACHE_LIMIT 16U
#define WOTV_PLAY_CACHE_SAFETY_SECONDS (60ULL * 60ULL)
#define WOTV_PLAY_URL_TTL_SECONDS (6ULL * 60ULL * 60ULL)
#define WOTV_VERIFY_TTL_SECONDS (5ULL * 60ULL)
#ifndef WOTV_CACHE_CHECK_INTERVAL_SECONDS
#define WOTV_CACHE_CHECK_INTERVAL_SECONDS (10ULL * 60ULL)
#endif
#define WOTV_CACHE_CHECK_MIN_SECONDS 1ULL
#define WOTV_CACHE_CHECK_MAX_SECONDS (7ULL * 24ULL * 60ULL * 60ULL)
#define WOTV_MIN_VALID_TIME ((time_t)1735689600)
#define WOTV_MAX_VALID_TIME ((time_t)2145916800)

/* Cipher suites currently accepted by the WoTv nginx TLS 1.2 endpoint. */
#define WOTV_TLS_CIPHERS \
    "ECDHE-RSA-AES128-GCM-SHA256:" \
    "ECDHE-RSA-AES256-GCM-SHA384:" \
    "ECDHE-RSA-AES128-SHA256:" \
    "ECDHE-RSA-AES256-SHA384"

static const unsigned char g_wotvDesIv[8] = {1, 2, 3, 4, 5, 6, 7, 8};

typedef struct {
    int error;
    int alert;
} WoTvSslState;

/* GlobalSign Root CA R3, trust anchor for *.chinaunicomvideo.cn. */
static const unsigned char g_wotvCa[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDXzCCAkegAwIBAgILBAAAAAABIVhTCKIwDQYJKoZIhvcNAQELBQAwTDEgMB4\n"
    "GA1UECxMXR2xvYmFsU2lnbiBSb290IENBIC0gUjMxEzARBgNVBAoTCkdsb2JhbF\n"
    "NpZ24xEzARBgNVBAMTCkdsb2JhbFNpZ24wHhcNMDkwMzE4MTAwMDAwWhcNMjkwM\n"
    "zE4MTAwMDAwWjBMMSAwHgYDVQQLExdHbG9iYWxTaWduIFJvb3QgQ0EgLSBSMzET\n"
    "MBEGA1UEChMKR2xvYmFsU2lnbjETMBEGA1UEAxMKR2xvYmFsU2lnbjCCASIwDQY\n"
    "JKoZIhvcNAQEBBQADggEPADCCAQoCggEBAMwldpB5BngiFvXAg7aEyiie/QV2Ec\n"
    "WtiHL8RgJDx7KKnQRfJMsuS+FggkbhUqsMgUdwbN1k0ev1LKMPgj0MK66X17YUh\n"
    "hB5uzsTgHeMCOFJ0mpiLx9e+pZo34knlTifBtc+ycsmWQ1z3rDI6SYOgxXG71uL\n"
    "0gRgykmmKPZpO/bLyCiR5Z2KYVc3rHQU3HTgOu5yLy6c+9C7v/U9AOEGM+iCK65\n"
    "TpjoWc4zdQQ4gOsC0p6Hpsk+QLjJg6VfLuQSSaGjlOCZgdbKfd/+RFO+uIEn8rU\n"
    "AVSNECMWEZXriX7613t2Saer9fwRPvm2L7DWzgVGkWqQPabumDk3F2xmmFghcCA\n"
    "wEAAaNCMEAwDgYDVR0PAQH/BAQDAgEGMA8GA1UdEwEB/wQFMAMBAf8wHQYDVR0O\n"
    "BBYEFI/wS3+oLkUkrk1Q+mOai97i3Ru8MA0GCSqGSIb3DQEBCwUAA4IBAQBLQNv\n"
    "AUKr+yAzv95ZURUm7lgAJQayzE4aGKAczymvmdLm6AC2upArT9fHxD4q/c2dKg8\n"
    "dEe3jgr25sbwMpjjM5RcOO5LlXbKr8EpbsU8Yt5CRsuZRj+9xTaGdWPoO4zzUhw\n"
    "8lo/s7awlOqzJCK6fBdRoyV3XpYKBovHd7NADdBj+1EbddTKJd+82cEHhXXipa0\n"
    "095MJ6RMG3NzdvQXmcIfeg7jLQitChws/zyrVQ4PkX4268NXSb7hLi18YIvDQVE\n"
    "TI53O9zJrlAGomecsMx86OyXShkDOOyyGeMlhLxS67ttVb9+E7gUJTb0o2HLO02\n"
    "JQZR7rkpeDMdmztcpHWD9f\n"
    "-----END CERTIFICATE-----\n";

static void WoTvSslMessage(int write, int version, int contentType,
                           const void *data, size_t size,
                           WOLFSSL *ssl, void *user)
{
    const unsigned char *message = (const unsigned char *)data;
    WoTvSslState *state = (WoTvSslState *)user;
    (void)version;
    (void)ssl;

    /* A TLS alert contains a one-byte level followed by its description. */
    if (state != NULL && !write && contentType == 21 && size >= 2 &&
        message[0] == 2) {
        state->alert = message[1];
    }
}

static CURLcode WoTvSslContext(CURL *curl, void *sslContext, void *user)
{
    int result;
    WoTvSslState *state = (WoTvSslState *)user;
    (void)curl;
    result = wolfSSL_CTX_load_verify_buffer((WOLFSSL_CTX *)sslContext,
        g_wotvCa, (long)(sizeof(g_wotvCa) - 1), WOLFSSL_FILETYPE_PEM);
    if (state != NULL) state->error = result;
    if (result != SSL_SUCCESS) {
        return CURLE_SSL_CACERT_BADFILE;
    }

    /* Keep this RTOS client on the endpoint's broadly supported P-256 group. */
    result = wolfSSL_CTX_UseSupportedCurve((WOLFSSL_CTX *)sslContext,
                                           WOLFSSL_ECC_SECP256R1);
    if (state != NULL) state->error = result;
    if (result != SSL_SUCCESS) {
        return CURLE_SSL_CONNECT_ERROR;
    }
    result = wolfSSL_CTX_set_msg_callback((WOLFSSL_CTX *)sslContext,
                                          WoTvSslMessage);
    if (result == SSL_SUCCESS) {
        result = wolfSSL_CTX_set_msg_callback_arg((WOLFSSL_CTX *)sslContext,
                                                   state);
    }
    if (state != NULL) state->error = result;
    return result == SSL_SUCCESS ? CURLE_OK : CURLE_SSL_CONNECT_ERROR;
}

/* WoTv service requests are serialized by the service task. */
static int g_wotvTimeCalibrated;
static time_t g_wotvNetworkEpoch;
static uint64_t g_wotvNetworkMonotonicMs;
static CURL *g_wotvCurl;
static CURLM *g_wotvMulti;
static char g_wotvBoundMobile[24];
static char g_wotvPendingMobile[24];
static int g_wotvDebugLog;
static volatile uint32_t g_wotvCacheCheckIntervalSeconds =
    (uint32_t)WOTV_CACHE_CHECK_INTERVAL_SECONDS;
static uint32_t g_wotvCardGeneration;
static WoTvCacheCheckStatus g_wotvCacheCheckStatus;

typedef struct WoTvMediaCacheEntry {
    struct WoTvMediaCacheEntry *next;
    char cid[128];
    char cardId[128];
    char cardUid[64];
    char superVideoId[128];
    char code[128];
    char videoType[32];
    char programType[64];
    char *title;
    char *brief;
    char *subtitle;
    char *corner;
    char *releaseYear;
    char *contentProvider;
    char *stills;
    char *posters;
    char *cardUrl;
    char *playUrl;
    char *rawCardJson;
    char *rawUrlJson;
    char playUid[64];
    int playRet;
    char playStatus[16];
    char playMessage[256];
    uint32_t duration;
    uint32_t episodeNumber;
    uint32_t episodeCount;
    uint64_t playUrlFetchedAt;
    uint64_t playUrlExpiresAt;
    uint64_t lastUsed;
} WoTvMediaCacheEntry;

typedef struct {
    int used;
    char cardId[128];
    char superCid[128];
    char uid[64];
    char title[128];
    uint32_t episodeCount;
    char (*episodeCids)[128];
    uint64_t contentHash;
    uint64_t lastUsed;
} WoTvSeriesCacheEntry;

typedef struct {
    int used;
    char mobile[24];
    char code[7];
    uint64_t issuedAt;
    uint64_t expiresAt;
    uint64_t lastUsed;
} WoTvVerifyCacheEntry;

typedef struct {
    int used;
    HsvcWoTvCardReq request;
    char status[16];
    char message[256];
    uint32_t total;
    uint32_t responseOffset;
    uint32_t itemCount;
    char cids[HSVC_WOTV_MAX_CARD_ITEMS][128];
    uint64_t contentHash;
    uint64_t lastChecked;
    uint64_t lastUsed;
} WoTvCardCacheEntry;

static WoTvMediaCacheEntry *g_wotvMediaCache;
static unsigned int g_wotvMediaCacheCount;
static WoTvVerifyCacheEntry g_wotvVerifyCache[WOTV_VERIFY_CACHE_LIMIT];
static WoTvCardCacheEntry g_wotvCardCache[WOTV_CARD_CACHE_LIMIT];
static WoTvSeriesCacheEntry g_wotvSeriesCache[WOTV_SERIES_CACHE_LIMIT];
static const char *g_wotvCardIds[];

static uint64_t WoTvNetworkNow(void);
static void WoTvCopy(char *dst, size_t dstSize, const char *src);
static void WoTvJsonTextAny(const cJSON *object, char *output,
                            size_t outputSize);
static int WoTvJsonUintValue(const cJSON *object, const char *name,
                             uint32_t *output);
static uint64_t WoTvHashBytes(uint64_t hash, const void *data, size_t size);
static uint64_t WoTvHashString(uint64_t hash, const char *value);
static uint64_t WoTvSeriesCacheHash(const char *cardId,
                                    const char *superCid,
                                    const char *uid);

static WoTvSeriesCacheEntry *WoTvSeriesCacheFind(const char *cardId,
                                                 const char *superCid,
                                                 const char *uid)
{
    unsigned int i;
    for (i = 0; i < WOTV_SERIES_CACHE_LIMIT; ++i) {
        WoTvSeriesCacheEntry *entry = &g_wotvSeriesCache[i];
        if (entry->used && strcmp(entry->cardId, cardId) == 0 &&
            strcmp(entry->superCid, superCid) == 0 &&
            strcmp(entry->uid, uid) == 0) {
            entry->lastUsed = WoTvNetworkNow();
            return entry;
        }
    }
    return NULL;
}

static int WoTvSeriesCacheStore(const char *cardId, const char *superCid,
                                const char *uid, const cJSON *details,
                                uint32_t episodeCount, const char *title)
{
    WoTvSeriesCacheEntry *slot = NULL;
    const cJSON *entry;
    char *serialized = NULL;
    uint64_t contentHash = 1469598103934665603ULL;
    uint32_t count = 0;
    unsigned int i;

    if (!cJSON_IsArray(details)) return HSVC_WOTV_ERR_JSON;
    serialized = cJSON_PrintUnformatted(details);
    contentHash = WoTvHashString(contentHash, title);
    if (serialized != NULL) {
        contentHash = WoTvHashString(contentHash, serialized);
        cJSON_free(serialized);
    }
    cJSON_ArrayForEach(entry, details) {
        char cid[128] = {0};
        if (!cJSON_IsObject(entry)) continue;
        WoTvJsonTextAny(entry, cid, sizeof(cid));
        if (cid[0] != '\0') count++;
    }
    if (count == 0) return HSVC_WOTV_ERR_JSON;
    {
        WoTvSeriesCacheEntry *existing =
            WoTvSeriesCacheFind(cardId, superCid, uid);
        if (existing != NULL && existing->contentHash == contentHash) {
            /* Keep the existing episode mapping when the detail payload is
             * unchanged.  This mirrors card-cache behavior and avoids
             * needlessly replacing related cached data on every check. */
            existing->lastUsed = WoTvNetworkNow();
            return HSVC_WOTV_OK;
        }
    }
    for (i = 0; i < WOTV_SERIES_CACHE_LIMIT; ++i) {
        if (g_wotvSeriesCache[i].used &&
            strcmp(g_wotvSeriesCache[i].cardId, cardId) == 0 &&
            strcmp(g_wotvSeriesCache[i].superCid, superCid) == 0 &&
            strcmp(g_wotvSeriesCache[i].uid, uid) == 0) {
            slot = &g_wotvSeriesCache[i];
            break;
        }
        if (!g_wotvSeriesCache[i].used && slot == NULL) {
            slot = &g_wotvSeriesCache[i];
        }
    }
    if (slot == NULL) {
        slot = &g_wotvSeriesCache[0];
        for (i = 1; i < WOTV_SERIES_CACHE_LIMIT; ++i) {
            if (g_wotvSeriesCache[i].lastUsed < slot->lastUsed) {
                slot = &g_wotvSeriesCache[i];
            }
        }
    }
    free(slot->episodeCids);
    memset(slot, 0, sizeof(*slot));
    slot->episodeCids = (char (*)[128])calloc(count, sizeof(*slot->episodeCids));
    if (slot->episodeCids == NULL) {
        free(slot->episodeCids);
        memset(slot, 0, sizeof(*slot));
        return HSVC_WOTV_ERR_NOMEM;
    }
    slot->used = 1;
    WoTvCopy(slot->cardId, sizeof(slot->cardId), cardId);
    WoTvCopy(slot->superCid, sizeof(slot->superCid), superCid);
    WoTvCopy(slot->uid, sizeof(slot->uid), uid);
    WoTvCopy(slot->title, sizeof(slot->title), title);
    slot->episodeCount = episodeCount != 0 ? episodeCount : count;
    count = 0;
    cJSON_ArrayForEach(entry, details) {
        char cid[128] = {0};
        if (!cJSON_IsObject(entry)) continue;
        WoTvJsonTextAny(entry, cid, sizeof(cid));
        if (cid[0] == '\0') continue;
        WoTvCopy(slot->episodeCids[count], sizeof(slot->episodeCids[count]), cid);
        count++;
    }
    slot->episodeCount = count;
    slot->contentHash = contentHash;
    slot->lastUsed = WoTvNetworkNow();
    return count == 0 ? HSVC_WOTV_ERR_JSON : HSVC_WOTV_OK;
}

static uint64_t WoTvSeriesCacheHash(const char *cardId,
                                    const char *superCid,
                                    const char *uid)
{
    WoTvSeriesCacheEntry *entry = WoTvSeriesCacheFind(cardId, superCid, uid);
    return entry != NULL ? entry->contentHash : 0;
}

static int WoTvSeriesCacheResolve(const char *cardId, const char *superCid,
                                  const char *uid, uint32_t index,
                                  char *cid, size_t cidSize)
{
    WoTvSeriesCacheEntry *entry = WoTvSeriesCacheFind(cardId, superCid, uid);
    if (entry == NULL || index >= entry->episodeCount ||
        entry->episodeCids[index][0] == '\0') return HSVC_WOTV_ERR_INVALID;
    WoTvCopy(cid, cidSize, entry->episodeCids[index]);
    return HSVC_WOTV_OK;
}

static int WoTvSeriesCacheResolveBySuperCid(const char *superCid,
                                            const char *uid, uint32_t index,
                                            char *cardId, size_t cardIdSize,
                                            char *cid, size_t cidSize)
{
    WoTvSeriesCacheEntry *match = NULL;
    unsigned int i;

    for (i = 0; i < WOTV_SERIES_CACHE_LIMIT; ++i) {
        WoTvSeriesCacheEntry *entry = &g_wotvSeriesCache[i];
        if (!entry->used || strcmp(entry->superCid, superCid) != 0 ||
            strcmp(entry->uid, uid) != 0) {
            continue;
        }
        if (match != NULL) return HSVC_WOTV_ERR_INVALID;
        match = entry;
    }
    if (match == NULL || index >= match->episodeCount ||
        match->episodeCids[index][0] == '\0') {
        return HSVC_WOTV_ERR_INVALID;
    }
    match->lastUsed = WoTvNetworkNow();
    WoTvCopy(cardId, cardIdSize, match->cardId);
    WoTvCopy(cid, cidSize, match->episodeCids[index]);
    return HSVC_WOTV_OK;
}

static WoTvSeriesCacheEntry *WoTvSeriesCacheFindUniqueBySuperCid(
    const char *superCid, const char *uid)
{
    WoTvSeriesCacheEntry *match = NULL;
    unsigned int i;
    for (i = 0; i < WOTV_SERIES_CACHE_LIMIT; ++i) {
        WoTvSeriesCacheEntry *entry = &g_wotvSeriesCache[i];
        if (!entry->used || strcmp(entry->superCid, superCid) != 0 ||
            (uid != NULL && uid[0] != '\0' &&
             strcmp(entry->uid, uid) != 0)) {
            continue;
        }
        if (match != NULL) return NULL;
        match = entry;
    }
    if (match != NULL) match->lastUsed = WoTvNetworkNow();
    return match;
}

int WoTvSeriesCacheGetCount(const char *superCid, const char *uid,
                            uint32_t *count, char *cardId,
                            size_t cardIdSize)
{
    WoTvSeriesCacheEntry *entry;
    if (superCid == NULL || superCid[0] == '\0' || count == NULL ||
        cardId == NULL || cardIdSize == 0) {
        return HSVC_WOTV_ERR_INVALID;
    }
    entry = WoTvSeriesCacheFindUniqueBySuperCid(superCid, uid);
    if (entry == NULL) return HSVC_WOTV_ERR_INVALID;
    *count = entry->episodeCount;
    WoTvCopy(cardId, cardIdSize, entry->cardId);
    return HSVC_WOTV_OK;
}

int WoTvSeriesCacheGetCid(const char *superCid, const char *uid,
                          uint32_t index, char *cid, size_t cidSize)
{
    WoTvSeriesCacheEntry *entry;
    if (cid == NULL || cidSize == 0 || superCid == NULL || superCid[0] == '\0') {
        return HSVC_WOTV_ERR_INVALID;
    }
    entry = WoTvSeriesCacheFindUniqueBySuperCid(superCid, uid);
    if (entry == NULL || index >= entry->episodeCount ||
        entry->episodeCids[index][0] == '\0') {
        return HSVC_WOTV_ERR_INVALID;
    }
    WoTvCopy(cid, cidSize, entry->episodeCids[index]);
    return HSVC_WOTV_OK;
}

int WoTvSeriesCacheGetTitle(const char *superCid, const char *uid,
                            char *title, size_t titleSize)
{
    WoTvSeriesCacheEntry *entry;
    if (title == NULL || titleSize == 0 || superCid == NULL ||
        superCid[0] == '\0') return HSVC_WOTV_ERR_INVALID;
    entry = WoTvSeriesCacheFindUniqueBySuperCid(superCid, uid);
    if (entry == NULL || entry->title[0] == '\0') return HSVC_WOTV_ERR_INVALID;
    WoTvCopy(title, titleSize, entry->title);
    return HSVC_WOTV_OK;
}

static CURL *WoTvCurlAcquire(void)
{
    if (g_wotvCurl == NULL) {
        g_wotvCurl = curl_easy_init();
    }
    return g_wotvCurl;
}

static void WoTvCurlDiscard(CURL *curl)
{
    if (curl != NULL && curl == g_wotvCurl) {
        curl_easy_cleanup(g_wotvCurl);
        g_wotvCurl = NULL;
    }
}

static CURLM *WoTvMultiAcquire(void)
{
    if (g_wotvMulti == NULL) {
        g_wotvMulti = curl_multi_init();
        if (g_wotvMulti != NULL) {
            curl_multi_setopt(g_wotvMulti, CURLMOPT_MAX_HOST_CONNECTIONS,
                              (long)WOTV_PLAY_CONCURRENCY);
            curl_multi_setopt(g_wotvMulti, CURLMOPT_MAX_TOTAL_CONNECTIONS,
                              (long)WOTV_PLAY_CONCURRENCY);
        }
    }
    return g_wotvMulti;
}

static void WoTvMultiDiscard(void)
{
    if (g_wotvMulti != NULL) {
        curl_multi_cleanup(g_wotvMulti);
        g_wotvMulti = NULL;
    }
}

static uint64_t WoTvMonotonicMs(void)
{
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) {
        return 0;
    }
    return (uint64_t)value.tv_sec * 1000U + (uint64_t)value.tv_nsec / 1000000U;
}

static uint32_t WoTvElapsedMs(uint64_t start)
{
    uint64_t end = WoTvMonotonicMs();
    uint64_t elapsed = end >= start ? end - start : 0;
    return elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;
}

static uint64_t WoTvNetworkNow(void)
{
    uint64_t monotonic = WoTvMonotonicMs();
    if (g_wotvNetworkEpoch > 0 && monotonic >= g_wotvNetworkMonotonicMs) {
        return (uint64_t)g_wotvNetworkEpoch +
            (monotonic - g_wotvNetworkMonotonicMs) / 1000U;
    }
    return (uint64_t)time(NULL);
}

static const char *g_wotvCardIds[] = {
    "catauto1111133335",
    "catauto1111133312",
    "catauto1111133311",
    "catauto1111134284",
};

typedef struct {
    char *data;
    size_t size;
    size_t capacity;
    int overflow;
} WoTvBuffer;

typedef struct {
    char date[64];
} WoTvTimeHeader;

static void WoTvCopy(char *dst, size_t dstSize, const char *src)
{
    if (dst == NULL || dstSize == 0) {
        return;
    }
    snprintf(dst, dstSize, "%s", src == NULL ? "" : src);
}

static uint64_t WoTvHashBytes(uint64_t hash, const void *data, size_t size)
{
    const unsigned char *bytes = (const unsigned char *)data;
    size_t i;

    for (i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static uint64_t WoTvHashString(uint64_t hash, const char *value)
{
    static const unsigned char separator = 0;
    if (value != NULL) hash = WoTvHashBytes(hash, value, strlen(value));
    return WoTvHashBytes(hash, &separator, sizeof(separator));
}

static const char *WoTvCardPlaybackVideoTypeValue(const char *videoType)
{
    if (videoType == NULL) return "01";
    /* The card API uses 3 for short-form/collection content. The section 1.2
     * playback endpoint accepts those card IDs with its 00 enum. */
    if (strcmp(videoType, "3") == 0) return "00";
    if (strcmp(videoType, "4") == 0) return "04";
    if (strcmp(videoType, "0") == 0) return "00";
    return "01";
}

static const char *WoTvCardPlaybackVideoType(const HsvcWoTvCardItem *item)
{
    if (item != NULL && strcmp(item->videoType, "3") == 0 &&
        item->episodeCount > 0) {
        return "01";
    }
    return WoTvCardPlaybackVideoTypeValue(item != NULL ? item->videoType : NULL);
}

static unsigned int WoTvRetryAttempts(uint32_t requested)
{
    if (requested == 0) return HSVC_WOTV_DEFAULT_RETRY_COUNT;
    return requested > HSVC_WOTV_MAX_RETRY_COUNT ?
        HSVC_WOTV_MAX_RETRY_COUNT : requested;
}

static int WoTvRequestShouldRetry(int ret, long httpStatus)
{
    return ret == HSVC_WOTV_ERR_NETWORK &&
        (httpStatus == 0 || httpStatus == 502 || httpStatus == 503 ||
         httpStatus == 504);
}

static int WoTvResolveMobile(const char *requested, char *resolved,
                             size_t resolvedSize, int allowPending)
{
    if (requested != NULL && requested[0] != '\0') {
        WoTvCopy(resolved, resolvedSize, requested);
    } else if (allowPending && g_wotvPendingMobile[0] != '\0') {
        WoTvCopy(resolved, resolvedSize, g_wotvPendingMobile);
    } else if (g_wotvBoundMobile[0] != '\0') {
        WoTvCopy(resolved, resolvedSize, g_wotvBoundMobile);
    }
    return resolved != NULL && resolved[0] != '\0' ? HSVC_WOTV_OK :
        HSVC_WOTV_ERR_INVALID;
}

static int WoTvCacheStringSet(char **target, const char *value)
{
    char *copy;
    size_t size;

    if (value == NULL) return HSVC_WOTV_OK;
    if (*target != NULL && strcmp(*target, value) == 0) {
        return HSVC_WOTV_OK;
    }
    size = strlen(value) + 1;
    copy = (char *)malloc(size);
    if (copy == NULL) return HSVC_WOTV_ERR_NOMEM;
    memcpy(copy, value, size);
    free(*target);
    *target = copy;
    return HSVC_WOTV_OK;
}

static void WoTvMediaCacheFreeEntry(WoTvMediaCacheEntry *entry)
{
    if (entry == NULL) return;
    free(entry->title);
    free(entry->brief);
    free(entry->subtitle);
    free(entry->corner);
    free(entry->releaseYear);
    free(entry->contentProvider);
    free(entry->stills);
    free(entry->posters);
    free(entry->cardUrl);
    free(entry->playUrl);
    free(entry->rawCardJson);
    free(entry->rawUrlJson);
    free(entry);
}

static WoTvMediaCacheEntry *WoTvMediaCacheFind(const char *cardId,
                                               const char *cid)
{
    WoTvMediaCacheEntry *entry = g_wotvMediaCache;
    while (entry != NULL) {
        if (strcmp(entry->cid, cid) == 0 &&
            (cardId == NULL || cardId[0] == '\0' ||
             strcmp(entry->cardId, cardId) == 0)) {
            entry->lastUsed = WoTvNetworkNow();
            return entry;
        }
        entry = entry->next;
    }
    return NULL;
}

static void WoTvMediaCacheInvalidatePlayUrls(const char *cardId)
{
    WoTvMediaCacheEntry *entry;

    for (entry = g_wotvMediaCache; entry != NULL; entry = entry->next) {
        if (cardId != NULL && strcmp(entry->cardId, cardId) != 0) continue;
        free(entry->cardUrl);
        entry->cardUrl = NULL;
        free(entry->playUrl);
        entry->playUrl = NULL;
        free(entry->rawUrlJson);
        entry->rawUrlJson = NULL;
        memset(entry->playUid, 0, sizeof(entry->playUid));
        memset(entry->playStatus, 0, sizeof(entry->playStatus));
        memset(entry->playMessage, 0, sizeof(entry->playMessage));
        entry->playRet = 0;
        entry->playUrlFetchedAt = 0;
        entry->playUrlExpiresAt = 0;
    }
}

static void WoTvMediaCacheApplyPlayContext(HsvcWoTvPlayReq *request)
{
    WoTvMediaCacheEntry *entry;

    if (request == NULL || request->cid[0] == '\0') return;
    entry = WoTvMediaCacheFind(request->tid, request->cid);
    if (entry == NULL) return;
    if (request->videoType[0] == '\0') {
        const char *videoType = WoTvCardPlaybackVideoTypeValue(entry->videoType);
        if (entry->episodeCount > 0 && strcmp(entry->videoType, "3") == 0) {
            videoType = "01";
        }
        WoTvCopy(request->videoType, sizeof(request->videoType), videoType);
    }
    if (request->superCid[0] == '\0') {
        WoTvCopy(request->superCid, sizeof(request->superCid),
                 entry->superVideoId);
    }
    if (request->superVideoId[0] == '\0') {
        WoTvCopy(request->superVideoId, sizeof(request->superVideoId),
                 entry->superVideoId);
    }
    if (request->tid[0] == '\0') {
        WoTvCopy(request->tid, sizeof(request->tid), entry->cardId);
    }
    if (request->uid[0] == '\0') {
        WoTvCopy(request->uid, sizeof(request->uid), entry->cardUid);
    }
    entry->lastUsed = WoTvNetworkNow();
}

static uint32_t WoTvMediaCacheDuration(const char *cardId, const char *cid)
{
    WoTvMediaCacheEntry *entry;

    if (cid == NULL || cid[0] == '\0') return 0;
    entry = WoTvMediaCacheFind(cardId, cid);
    return entry != NULL ? entry->duration : 0;
}

static int WoTvPlayExpiryCanCover(uint64_t expiresAt, uint64_t now,
                                  uint32_t duration)
{
    uint64_t required;

    if (duration == 0 || expiresAt <= now) return 0;
    required = (uint64_t)duration + WOTV_PLAY_CACHE_SAFETY_SECONDS;
    return expiresAt - now > required;
}

static int WoTvMediaCacheLoadPlayResponse(const char *cardId, const char *cid,
                                          const char *uid,
                                          uint32_t duration,
                                          HsvcWoTvPlayResp *response)
{
    WoTvMediaCacheEntry *entry = WoTvMediaCacheFind(cardId, cid);
    uint64_t now = WoTvNetworkNow();

    if (entry == NULL || entry->playUrl == NULL ||
        strcmp(entry->playUid, uid) != 0 ||
        !WoTvPlayExpiryCanCover(entry->playUrlExpiresAt, now, duration)) {
        return 0;
    }
    memset(response, 0, sizeof(*response));
    response->ret = entry->playRet;
    response->fromCache = 1;
    response->fetchedAt = entry->playUrlFetchedAt;
    response->expiresAt = entry->playUrlExpiresAt;
    response->expireTime = entry->playUrlExpiresAt;
    WoTvCopy(response->status, sizeof(response->status), entry->playStatus);
    WoTvCopy(response->message, sizeof(response->message), entry->playMessage);
    WoTvCopy(response->playUrl, sizeof(response->playUrl), entry->playUrl);
    response->urlCount = 1;
    WoTvCopy(response->urls[0].playUrl, sizeof(response->urls[0].playUrl),
             entry->playUrl);
    return 1;
}

static void WoTvMediaCacheStorePlayResponse(const char *cardId,
                                            const char *cid, const char *uid,
                                            const HsvcWoTvPlayResp *response,
                                            const char *rawUrlJson)
{
    WoTvMediaCacheEntry *entry;
    uint64_t now;
    uint64_t expiresAt;

    if (response == NULL) return;
    entry = WoTvMediaCacheFind(cardId, cid);
    if (entry == NULL) return;
    entry->playRet = response->ret;
    WoTvCopy(entry->playStatus, sizeof(entry->playStatus), response->status);
    WoTvCopy(entry->playMessage, sizeof(entry->playMessage), response->message);
    if (rawUrlJson != NULL && rawUrlJson[0] != '\0') {
        (void)WoTvCacheStringSet(&entry->rawUrlJson, rawUrlJson);
    }
    if (response->ret != HSVC_WOTV_OK || response->playUrl[0] == '\0' ||
        WoTvCacheStringSet(&entry->playUrl, response->playUrl) != HSVC_WOTV_OK) {
        return;
    }
    now = WoTvNetworkNow();
    expiresAt = response->expireTime != 0 ? response->expireTime :
        (response->expiresAt != 0 ? response->expiresAt :
         now + WOTV_PLAY_URL_TTL_SECONDS);
    WoTvCopy(entry->playUid, sizeof(entry->playUid), uid);
    entry->playUrlFetchedAt = response->fetchedAt != 0 ? response->fetchedAt : now;
    entry->playUrlExpiresAt = expiresAt;
}

static void WoTvMediaCacheEvictOldest(void)
{
    WoTvMediaCacheEntry *entry = g_wotvMediaCache;
    WoTvMediaCacheEntry *oldest = NULL;
    WoTvMediaCacheEntry *previous = NULL;
    WoTvMediaCacheEntry *oldestPrevious = NULL;

    while (entry != NULL) {
        if (oldest == NULL || entry->lastUsed < oldest->lastUsed) {
            oldest = entry;
            oldestPrevious = previous;
        }
        previous = entry;
        entry = entry->next;
    }
    if (oldest == NULL) return;
    if (oldestPrevious == NULL) {
        g_wotvMediaCache = oldest->next;
    } else {
        oldestPrevious->next = oldest->next;
    }
    WoTvMediaCacheFreeEntry(oldest);
    if (g_wotvMediaCacheCount > 0) g_wotvMediaCacheCount--;
}

static WoTvMediaCacheEntry *WoTvMediaCacheGet(const char *cardId,
                                              const char *cid)
{
    WoTvMediaCacheEntry *entry = WoTvMediaCacheFind(cardId, cid);
    if (entry != NULL) return entry;
    if (g_wotvMediaCacheCount >= WOTV_MEDIA_CACHE_LIMIT) {
        WoTvMediaCacheEvictOldest();
    }
    entry = (WoTvMediaCacheEntry *)calloc(1, sizeof(*entry));
    if (entry == NULL) return NULL;
    WoTvCopy(entry->cid, sizeof(entry->cid), cid);
    WoTvCopy(entry->cardId, sizeof(entry->cardId), cardId);
    entry->lastUsed = WoTvNetworkNow();
    entry->next = g_wotvMediaCache;
    g_wotvMediaCache = entry;
    g_wotvMediaCacheCount++;
    return entry;
}

static void WoTvCacheFill(char *target, size_t targetSize,
                          const char *cached)
{
    if (target[0] == '\0' && cached != NULL) {
        WoTvCopy(target, targetSize, cached);
    }
}

static void WoTvMediaCachePrepare(const char *uid, const char *cardId,
                                  int resolvePlayUrl,
                                  HsvcWoTvCardItem *item)
{
    WoTvMediaCacheEntry *entry;
    uint64_t now;

    if (item->cid[0] == '\0') return;
    entry = WoTvMediaCacheGet(cardId, item->cid);
    if (entry == NULL) return;

    if (cardId != NULL && cardId[0] != '\0') {
        WoTvCopy(entry->cardId, sizeof(entry->cardId), cardId);
    }
    if (uid != NULL && uid[0] != '\0') {
        WoTvCopy(entry->cardUid, sizeof(entry->cardUid), uid);
    }

    WoTvCacheFill(item->title, sizeof(item->title), entry->title);
    WoTvCacheFill(item->brief, sizeof(item->brief), entry->brief);
    WoTvCacheFill(item->subtitle, sizeof(item->subtitle), entry->subtitle);
    WoTvCacheFill(item->corner, sizeof(item->corner), entry->corner);
    WoTvCacheFill(item->releaseYear, sizeof(item->releaseYear),
                  entry->releaseYear);
    WoTvCacheFill(item->contentProvider, sizeof(item->contentProvider),
                  entry->contentProvider);
    WoTvCacheFill(item->stills, sizeof(item->stills), entry->stills);
    WoTvCacheFill(item->posters, sizeof(item->posters), entry->posters);
    WoTvCacheFill(item->superVideoId, sizeof(item->superVideoId),
                  entry->superVideoId);
    WoTvCacheFill(item->code, sizeof(item->code), entry->code);
    WoTvCacheFill(item->videoType, sizeof(item->videoType), entry->videoType);
    WoTvCacheFill(item->programType, sizeof(item->programType),
                  entry->programType);
    if (item->episodeNumber == 0) item->episodeNumber = entry->episodeNumber;
    if (item->episodeCount == 0) item->episodeCount = entry->episodeCount;

    (void)WoTvCacheStringSet(&entry->title, item->title);
    (void)WoTvCacheStringSet(&entry->brief, item->brief);
    (void)WoTvCacheStringSet(&entry->subtitle, item->subtitle);
    (void)WoTvCacheStringSet(&entry->corner, item->corner);
    (void)WoTvCacheStringSet(&entry->releaseYear, item->releaseYear);
    (void)WoTvCacheStringSet(&entry->contentProvider,
                             item->contentProvider);
    (void)WoTvCacheStringSet(&entry->stills, item->stills);
    (void)WoTvCacheStringSet(&entry->posters, item->posters);
    WoTvCopy(entry->superVideoId, sizeof(entry->superVideoId),
             item->superVideoId);
    WoTvCopy(entry->code, sizeof(entry->code), item->code);
    WoTvCopy(entry->videoType, sizeof(entry->videoType), item->videoType);
    WoTvCopy(entry->programType, sizeof(entry->programType),
             item->programType);
    entry->episodeNumber = item->episodeNumber;
    entry->episodeCount = item->episodeCount;
    if (item->playUrl[0] != '\0') {
        (void)WoTvCacheStringSet(&entry->cardUrl, item->playUrl);
    }

    if (!resolvePlayUrl) return;

    now = WoTvNetworkNow();
    if (entry->playUrl != NULL &&
        WoTvPlayExpiryCanCover(entry->playUrlExpiresAt, now, entry->duration) &&
        strcmp(entry->playUid, uid) == 0) {
        WoTvCopy(item->playUrl, sizeof(item->playUrl), entry->playUrl);
        item->playRet = entry->playRet;
        item->playFromCache = 1;
        item->playUrlFetchedAt = entry->playUrlFetchedAt;
        item->playUrlExpiresAt = entry->playUrlExpiresAt;
        WoTvCopy(item->playStatus, sizeof(item->playStatus),
                 entry->playStatus);
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 entry->playMessage);
    } else if (entry->playUrl != NULL) {
        free(entry->playUrl);
        entry->playUrl = NULL;
        entry->playUrlFetchedAt = 0;
        entry->playUrlExpiresAt = 0;
    }
}

static void WoTvMediaCacheStorePlay(const char *uid, const char *cardId,
                                    HsvcWoTvCardItem *item,
                                    const char *rawUrlJson)
{
    WoTvMediaCacheEntry *entry;
    uint64_t now;

    if (item->cid[0] == '\0') {
        return;
    }
    entry = WoTvMediaCacheGet(cardId, item->cid);
    if (entry == NULL) {
        return;
    }
    entry->playRet = item->playRet;
    WoTvCopy(entry->playStatus, sizeof(entry->playStatus), item->playStatus);
    WoTvCopy(entry->playMessage, sizeof(entry->playMessage), item->playMessage);
    if (rawUrlJson != NULL && rawUrlJson[0] != '\0') {
        (void)WoTvCacheStringSet(&entry->rawUrlJson, rawUrlJson);
    }
    if (item->playRet != HSVC_WOTV_OK || item->playUrl[0] == '\0' ||
        WoTvCacheStringSet(&entry->playUrl, item->playUrl) != HSVC_WOTV_OK) {
        return;
    }
    now = WoTvNetworkNow();
    WoTvCopy(entry->playUid, sizeof(entry->playUid), uid);
    entry->playUrlFetchedAt = now;
    entry->playUrlExpiresAt = item->playUrlExpiresAt > now ?
        item->playUrlExpiresAt : now + WOTV_PLAY_URL_TTL_SECONDS;
    item->playFromCache = 0;
    item->playUrlFetchedAt = entry->playUrlFetchedAt;
    item->playUrlExpiresAt = entry->playUrlExpiresAt;
}

static int WoTvMediaCacheLoad(const char *uid, const char *cardId,
                              int resolvePlayUrl,
                              const char *cid,
                              HsvcWoTvCardItem *item)
{
    WoTvMediaCacheEntry *entry = WoTvMediaCacheFind(cardId, cid);
    if (entry == NULL) return 0;

    memset(item, 0, sizeof(*item));
    WoTvCopy(item->cid, sizeof(item->cid), cid);
    WoTvCopy(item->title, sizeof(item->title), entry->title);
    WoTvCopy(item->brief, sizeof(item->brief), entry->brief);
    WoTvCopy(item->subtitle, sizeof(item->subtitle), entry->subtitle);
    WoTvCopy(item->corner, sizeof(item->corner), entry->corner);
    WoTvCopy(item->releaseYear, sizeof(item->releaseYear),
             entry->releaseYear);
    WoTvCopy(item->contentProvider, sizeof(item->contentProvider),
             entry->contentProvider);
    WoTvCopy(item->stills, sizeof(item->stills), entry->stills);
    WoTvCopy(item->posters, sizeof(item->posters), entry->posters);
    WoTvCopy(item->superVideoId, sizeof(item->superVideoId),
             entry->superVideoId);
    WoTvCopy(item->code, sizeof(item->code), entry->code);
    WoTvCopy(item->videoType, sizeof(item->videoType), entry->videoType);
    WoTvCopy(item->programType, sizeof(item->programType),
             entry->programType);
    item->episodeNumber = entry->episodeNumber;
    item->episodeCount = entry->episodeCount;
    if (entry->cardUrl != NULL) {
        WoTvCopy(item->playUrl, sizeof(item->playUrl), entry->cardUrl);
    }
    WoTvMediaCachePrepare(uid, cardId, resolvePlayUrl, item);
    return 1;
}

static uint64_t WoTvCardResponseHash(const HsvcWoTvCardReq *request,
                                     const HsvcWoTvCardResp *response)
{
    uint64_t hash = 1469598103934665603ULL;
    const char *cardId;
    uint32_t i;

    if (request == NULL || response == NULL) return 0;
    cardId = g_wotvCardIds[request->cardType];
    hash = WoTvHashBytes(hash, &response->total, sizeof(response->total));
    hash = WoTvHashBytes(hash, &response->offset, sizeof(response->offset));
    hash = WoTvHashBytes(hash, &response->itemCount,
                         sizeof(response->itemCount));
    for (i = 0; i < response->itemCount && i < HSVC_WOTV_MAX_CARD_ITEMS; ++i) {
        const HsvcWoTvCardItem *item = &response->items[i];
        hash = WoTvHashString(hash, item->cid);
        hash = WoTvHashString(hash, item->superVideoId);
        hash = WoTvHashString(hash, item->code);
        hash = WoTvHashString(hash, item->videoType);
        hash = WoTvHashString(hash, item->programType);
        hash = WoTvHashString(hash, item->title);
        hash = WoTvHashString(hash, item->brief);
        hash = WoTvHashString(hash, item->subtitle);
        hash = WoTvHashString(hash, item->corner);
        hash = WoTvHashString(hash, item->releaseYear);
        hash = WoTvHashString(hash, item->contentProvider);
        hash = WoTvHashString(hash, item->stills);
        hash = WoTvHashString(hash, item->posters);
        hash = WoTvHashBytes(hash, &item->episodeNumber,
                             sizeof(item->episodeNumber));
        hash = WoTvHashBytes(hash, &item->episodeCount,
                             sizeof(item->episodeCount));
        if (item->episodeCount != 0 && item->superVideoId[0] != '\0') {
            uint64_t seriesHash = WoTvSeriesCacheHash(
                cardId, item->superVideoId, request->mobile);
            hash = WoTvHashBytes(hash, &seriesHash, sizeof(seriesHash));
        }
    }
    return hash;
}

static int WoTvCardCacheRequestEqual(const HsvcWoTvCardReq *left,
                                     const HsvcWoTvCardReq *right)
{
    return left->cardType == right->cardType &&
        left->count == right->count && left->offset == right->offset &&
        strcmp(left->mobile, right->mobile) == 0 &&
        strcmp(left->platform, right->platform) == 0;
}

static int WoTvCardCacheLoad(const HsvcWoTvCardReq *request,
                             HsvcWoTvCardResp *response)
{
    unsigned int i;
    unsigned int j;

    for (i = 0; i < WOTV_CARD_CACHE_LIMIT; ++i) {
        WoTvCardCacheEntry *entry = &g_wotvCardCache[i];
        if (!entry->used ||
            !WoTvCardCacheRequestEqual(&entry->request, request)) {
            continue;
        }
        for (j = 0; j < entry->itemCount; ++j) {
            /* Card metadata and playback URLs are cached independently.
             * Failed or expired URLs are not marked as cache hits and are
             * retried when resolve is requested again. */
            if (!WoTvMediaCacheLoad(request->mobile,
                                    g_wotvCardIds[request->cardType],
                                    request->resolvePlayUrl, entry->cids[j],
                                    &response->items[j])) {
                return 0;
            }
        }
        response->ret = HSVC_WOTV_OK;
        response->cardFromCache = 1;
        response->networkTime = WoTvNetworkNow();
        response->total = entry->total;
        response->offset = entry->responseOffset;
        response->itemCount = entry->itemCount;
        WoTvCopy(response->status, sizeof(response->status), entry->status);
        WoTvCopy(response->message, sizeof(response->message), entry->message);
        entry->lastUsed = response->networkTime;
        return 1;
    }
    return 0;
}

static WoTvCardCacheEntry *WoTvCardCacheFindEntry(
    const HsvcWoTvCardReq *request)
{
    unsigned int i;

    if (request == NULL) return NULL;
    for (i = 0; i < WOTV_CARD_CACHE_LIMIT; ++i) {
        WoTvCardCacheEntry *entry = &g_wotvCardCache[i];
        if (entry->used && WoTvCardCacheRequestEqual(&entry->request,
                                                      request)) {
            return entry;
        }
    }
    return NULL;
}

static int WoTvCardCacheStore(const HsvcWoTvCardReq *request,
                              const HsvcWoTvCardResp *response,
                              uint64_t contentHash)
{
    WoTvCardCacheEntry *slot = NULL;
    WoTvCardCacheEntry *existing;
    unsigned int i;

    existing = WoTvCardCacheFindEntry(request);
    if (existing != NULL && existing->contentHash == contentHash) {
        existing->total = response->total;
        existing->responseOffset = response->offset;
        existing->itemCount = response->itemCount;
        existing->lastChecked = WoTvNetworkNow();
        existing->lastUsed = existing->lastChecked;
        WoTvCopy(existing->status, sizeof(existing->status), response->status);
        WoTvCopy(existing->message, sizeof(existing->message),
                 response->message);
        return 0;
    }

    for (i = 0; i < WOTV_CARD_CACHE_LIMIT; ++i) {
        WoTvCardCacheEntry *entry = &g_wotvCardCache[i];
        if (entry->used && WoTvCardCacheRequestEqual(&entry->request,
                                                      request)) {
            slot = entry;
            break;
        }
        if (!entry->used && slot == NULL) slot = entry;
    }
    if (slot == NULL) {
        slot = &g_wotvCardCache[0];
        for (i = 1; i < WOTV_CARD_CACHE_LIMIT; ++i) {
            if (g_wotvCardCache[i].lastUsed < slot->lastUsed) {
                slot = &g_wotvCardCache[i];
            }
        }
    }
    memset(slot, 0, sizeof(*slot));
    slot->used = 1;
    slot->request = *request;
    slot->total = response->total;
    slot->responseOffset = response->offset;
    slot->itemCount = response->itemCount;
    slot->contentHash = contentHash;
    slot->lastChecked = WoTvNetworkNow();
    slot->lastUsed = slot->lastChecked;
    WoTvCopy(slot->status, sizeof(slot->status), response->status);
    WoTvCopy(slot->message, sizeof(slot->message), response->message);
    for (i = 0; i < response->itemCount; ++i) {
        WoTvCopy(slot->cids[i], sizeof(slot->cids[i]),
                 response->items[i].cid);
    }
    return 1;
}

int WoTvSetCacheCheckInterval(uint32_t intervalSeconds)
{
    if (intervalSeconds < WOTV_CACHE_CHECK_MIN_SECONDS ||
        intervalSeconds > WOTV_CACHE_CHECK_MAX_SECONDS) {
        return HSVC_WOTV_ERR_INVALID;
    }
    g_wotvCacheCheckIntervalSeconds = intervalSeconds;
    return HSVC_WOTV_OK;
}

uint32_t WoTvGetCacheCheckInterval(void)
{
    return g_wotvCacheCheckIntervalSeconds;
}

int WoTvCheckCachedCards(void)
{
    HsvcWoTvCardReq requests[WOTV_CARD_CACHE_LIMIT];
    HsvcWoTvCardResp *response;
    uint32_t requestCount = 0;
    uint32_t intervalSeconds = WoTvGetCacheCheckInterval();
    uint64_t now = WoTvNetworkNow();
    int firstError = HSVC_WOTV_OK;
    unsigned int i;

    if (g_wotvCacheCheckStatus.totalRuns < UINT32_MAX) {
        ++g_wotvCacheCheckStatus.totalRuns;
    }
    g_wotvCacheCheckStatus.running = 1;
    g_wotvCacheCheckStatus.intervalSeconds = intervalSeconds;
    g_wotvCacheCheckStatus.checkedCards = 0;
    g_wotvCacheCheckStatus.changedCards = 0;

    /* Take a request snapshot before doing any network I/O.  Querying a
     * changed card can evict or replace a cache slot, so iterating the live
     * array while refreshing would otherwise skip entries or check one twice.
     */
    for (i = 0; i < WOTV_CARD_CACHE_LIMIT; ++i) {
        WoTvCardCacheEntry *entry = &g_wotvCardCache[i];
        if (!entry->used || requestCount >= WOTV_CARD_CACHE_LIMIT) continue;
        if (entry->lastChecked != 0 &&
            now >= entry->lastChecked &&
            now - entry->lastChecked < intervalSeconds) {
            continue;
        }
        requests[requestCount] = entry->request;
        requests[requestCount].refresh = 1;
        requests[requestCount].resolvePlayUrl = HSVC_WOTV_CARD_CONTENT_ONLY;
        requests[requestCount].debug = 0;
        ++requestCount;
    }

    g_wotvCacheCheckStatus.checkedCards = requestCount;

    /* HsvcWoTvCardResp contains up to 50 items with several kilobyte-sized
     * strings per item.  Keep it off the WoTv service task stack; the normal
     * request path already allocates this response on the heap. */
    response = NULL;
    if (requestCount != 0) {
        response = (HsvcWoTvCardResp *)calloc(1, sizeof(*response));
    }
    if (requestCount != 0 && response == NULL) {
        firstError = HSVC_WOTV_ERR_NOMEM;
    } else if (response != NULL) {
        for (i = 0; i < requestCount; ++i) {
            int ret = WoTvQueryCard(&requests[i], response);
            if (ret != HSVC_WOTV_OK && firstError == HSVC_WOTV_OK) {
                firstError = ret;
            }
        }
        free(response);
    }
    g_wotvCacheCheckStatus.lastResult = firstError;
    g_wotvCacheCheckStatus.running = 0;
    return firstError;
}

void WoTvGetCacheCheckStatus(WoTvCacheCheckStatus *status)
{
    if (status == NULL) return;
    *status = g_wotvCacheCheckStatus;
    status->intervalSeconds = WoTvGetCacheCheckInterval();
    status->pending = WoTvCacheCheckIsPending();
}

void WoTvPrintCacheCheckStatus(void)
{
    WoTvCacheCheckStatus status = {0};
    WoTvGetCacheCheckStatus(&status);
    printf("[wotv][cache] state=%s interval=%us runs=%u checked=%u changed=%u lastResult=%d\n",
           status.running ? "running" :
           (status.pending ? "pending" : "idle"),
           status.intervalSeconds, status.totalRuns, status.checkedCards,
           status.changedCards, status.lastResult);
}

static void WoTvPublishCardUpdated(HsvcWoTvCardType cardType,
                                   uint32_t changedCount)
{
    HsvcWoTvNotifyTopic notify = {0};
    Topic topic = TOPIC_HSVC_WOTV_NOTIFY;

    notify.notifyType = HSVC_WOTV_NOTIFY_CARD_UPDATED;
    notify.cardType = cardType;
    notify.generation = ++g_wotvCardGeneration;
    notify.changedCount = changedCount;
    notify.networkTime = WoTvNetworkNow();
    (void)SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int WoTvAsciiEqualIgnoreCase(const char *left, const char *right,
                                    size_t size)
{
    size_t i;

    for (i = 0; i < size; ++i) {
        char a = left[i];
        char b = right[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
        if (a != b) return 0;
    }
    return 1;
}

static size_t WoTvTimeHeaderCallback(char *data, size_t size, size_t count,
                                     void *opaque)
{
    WoTvTimeHeader *header = (WoTvTimeHeader *)opaque;
    size_t bytes = size * count;
    const char *value;
    size_t valueSize;

    if (bytes < 5 || !WoTvAsciiEqualIgnoreCase(data, "Date:", 5)) {
        return bytes;
    }
    value = data + 5;
    valueSize = bytes - 5;
    while (valueSize > 0 && (*value == ' ' || *value == '\t')) {
        ++value;
        --valueSize;
    }
    while (valueSize > 0 &&
           (value[valueSize - 1] == '\r' || value[valueSize - 1] == '\n' ||
            value[valueSize - 1] == ' ' || value[valueSize - 1] == '\t')) {
        --valueSize;
    }
    if (valueSize >= sizeof(header->date)) {
        valueSize = sizeof(header->date) - 1;
    }
    memcpy(header->date, value, valueSize);
    header->date[valueSize] = '\0';
    return bytes;
}

static int WoTvCalibrateTime(char *errorMessage, size_t errorMessageSize)
{
    CURL *curl;
    CURLcode result;
    WoTvTimeHeader header = {{0}};
    char curlError[CURL_ERROR_SIZE] = {0};
    time_t serverTime;
    struct timeval value;

    if (g_wotvTimeCalibrated) {
        return HSVC_WOTV_OK;
    }
    curl = WoTvCurlAcquire();
    if (curl == NULL) {
        WoTvCopy(errorMessage, errorMessageSize, "time calibration: curl init failed");
        return HSVC_WOTV_ERR_NOMEM;
    }
    curl_easy_reset(curl);
    curl_easy_setopt(curl, CURLOPT_URL, WOTV_TIME_URL);
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, WoTvTimeHeaderCallback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &header);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curlError);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "hsvc-wotv/1.0");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
    result = curl_easy_perform(curl);

    if (result != CURLE_OK) {
        snprintf(errorMessage, errorMessageSize, "time calibration curl=%d: %s",
                 (int)result,
                 curlError[0] != '\0' ? curlError : curl_easy_strerror(result));
        WoTvCurlDiscard(curl);
        return HSVC_WOTV_ERR_TIME;
    }
    if (header.date[0] == '\0') {
        WoTvCopy(errorMessage, errorMessageSize,
                 "time calibration: Date header is missing");
        return HSVC_WOTV_ERR_TIME;
    }
    serverTime = curl_getdate(header.date, NULL);
    if (serverTime < WOTV_MIN_VALID_TIME || serverTime > WOTV_MAX_VALID_TIME) {
        snprintf(errorMessage, errorMessageSize,
                 "time calibration: invalid Date header: %s", header.date);
        return HSVC_WOTV_ERR_TIME;
    }
    value.tv_sec = serverTime;
    value.tv_usec = 0;
    if (settimeofday(&value, NULL) != 0) {
        snprintf(errorMessage, errorMessageSize,
                 "time calibration: settimeofday failed, errno=%d", errno);
        return HSVC_WOTV_ERR_TIME;
    }
    g_wotvNetworkEpoch = serverTime;
    g_wotvNetworkMonotonicMs = WoTvMonotonicMs();
    g_wotvTimeCalibrated = 1;
    return HSVC_WOTV_OK;
}

static int WoTvHasTerminator(const char *value, size_t size)
{
    return value != NULL && memchr(value, '\0', size) != NULL;
}

static int WoTvBufferReserve(WoTvBuffer *buffer, size_t required)
{
    size_t capacity;
    char *next;

    if (required > WOTV_HTTP_LIMIT) {
        buffer->overflow = 1;
        return -1;
    }
    if (required <= buffer->capacity) {
        return 0;
    }

    capacity = buffer->capacity == 0 ? 1024 : buffer->capacity;
    while (capacity < required) {
        capacity *= 2;
        if (capacity > WOTV_HTTP_LIMIT) {
            capacity = WOTV_HTTP_LIMIT;
        }
    }
    next = (char *)realloc(buffer->data, capacity);
    if (next == NULL) {
        return -1;
    }
    buffer->data = next;
    buffer->capacity = capacity;
    return 0;
}

static int WoTvBufferAppend(WoTvBuffer *buffer, const char *data, size_t size)
{
    if (WoTvBufferReserve(buffer, buffer->size + size + 1) != 0) {
        return -1;
    }
    memcpy(buffer->data + buffer->size, data, size);
    buffer->size += size;
    buffer->data[buffer->size] = '\0';
    return 0;
}

static void WoTvBufferClear(WoTvBuffer *buffer)
{
    buffer->size = 0;
    buffer->overflow = 0;
    if (buffer->data != NULL) {
        buffer->data[0] = '\0';
    }
}

static size_t WoTvWriteCallback(void *data, size_t size, size_t count, void *opaque)
{
    WoTvBuffer *buffer = (WoTvBuffer *)opaque;
    size_t bytes = size * count;
    return WoTvBufferAppend(buffer, (const char *)data, bytes) == 0 ? bytes : 0;
}

static int WoTvAddParam(CURL *curl, WoTvBuffer *url, int *first,
                        const char *key, const char *value)
{
    char *escapedKey = curl_easy_escape(curl, key, 0);
    char *escapedValue = curl_easy_escape(curl, value == NULL ? "" : value, 0);
    int ret = 0;

    if (escapedKey == NULL || escapedValue == NULL ||
        WoTvBufferAppend(url, *first ? "?" : "&", 1) != 0 ||
        WoTvBufferAppend(url, escapedKey, strlen(escapedKey)) != 0 ||
        WoTvBufferAppend(url, "=", 1) != 0 ||
        WoTvBufferAppend(url, escapedValue, strlen(escapedValue)) != 0) {
        ret = -1;
    }
    if (escapedKey != NULL) {
        curl_free(escapedKey);
    }
    if (escapedValue != NULL) {
        curl_free(escapedValue);
    }
    *first = 0;
    return ret;
}

static void WoTvHttpConfigure(CURL *curl, WoTvBuffer *url, int post,
                              WoTvBuffer *body, char *curlError,
                              WoTvSslState *sslState)
{
    curl_easy_reset(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url->data);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curlError);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WoTvWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "hsvc-wotv/1.0");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
    curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    curl_easy_setopt(curl, CURLOPT_SSL_CIPHER_LIST, WOTV_TLS_CIPHERS);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    sslState->error = SSL_SUCCESS;
    sslState->alert = 0;
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, WoTvSslContext);
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_DATA, sslState);
    curl_easy_setopt(curl, CURLOPT_SSL_SESSIONID_CACHE, 1L);
    if (post) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, 0L);
    }
}

static int WoTvHttpResult(CURL *curl, CURLcode result, WoTvBuffer *body,
                          long *httpStatus, const char *curlError,
                          char *errorMessage, size_t errorMessageSize,
                          int discardOnError, const WoTvSslState *sslState)
{
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, httpStatus);
    if (result != CURLE_OK) {
        snprintf(errorMessage, errorMessageSize, "curl=%d: %s",
                 (int)result,
                 curlError[0] != '\0' ? curlError : curl_easy_strerror(result));
        if (sslState->error != SSL_SUCCESS) {
            size_t used = strlen(errorMessage);
            snprintf(errorMessage + used, errorMessageSize - used,
                     ", wolfssl=%d", sslState->error);
        }
        if (sslState->alert != 0) {
            size_t used = strlen(errorMessage);
            snprintf(errorMessage + used, errorMessageSize - used,
                     ", tls-alert=%d", sslState->alert);
        }
        if (discardOnError) {
            WoTvCurlDiscard(curl);
        }
        return body->overflow ? HSVC_WOTV_ERR_OVERFLOW : HSVC_WOTV_ERR_NETWORK;
    }
    if (*httpStatus < 200 || *httpStatus >= 300) {
        snprintf(errorMessage, errorMessageSize, "HTTP status %ld", *httpStatus);
        return HSVC_WOTV_ERR_NETWORK;
    }
    return HSVC_WOTV_OK;
}

static int WoTvHttp(CURL *curl, WoTvBuffer *url, int post,
                    WoTvBuffer *body, long *httpStatus,
                    char *errorMessage, size_t errorMessageSize)
{
    CURLcode result;
    char curlError[CURL_ERROR_SIZE] = {0};
    WoTvSslState sslState = {0};

    WoTvHttpConfigure(curl, url, post, body, curlError, &sslState);
    result = curl_easy_perform(curl);
    return WoTvHttpResult(curl, result, body, httpStatus, curlError,
                          errorMessage, errorMessageSize, 1, &sslState);
}

typedef struct {
    const char *key;
    const char *value;
} WoTvSignParam;

static int WoTvBase64(const unsigned char *input, size_t inputSize,
                      char *output, size_t outputSize);

static int WoTvHttpJsonRoot(CURL *curl, const char *root, const char *path,
                            const char *json, WoTvBuffer *body,
                            long *httpStatus, char *errorMessage,
                            size_t errorMessageSize)
{
    WoTvBuffer url = {0};
    struct curl_slist *headers = NULL;
    CURLcode result;
    char curlError[CURL_ERROR_SIZE] = {0};
    WoTvSslState sslState = {0};
    int ret;

    if (curl == NULL || root == NULL || json == NULL ||
        WoTvBufferAppend(&url, root, strlen(root)) != 0 ||
        WoTvBufferAppend(&url, path, strlen(path)) != 0) {
        free(url.data);
        return curl == NULL ? HSVC_WOTV_ERR_NOMEM : HSVC_WOTV_ERR_OVERFLOW;
    }
    headers = curl_slist_append(headers, "Content-Type: application/json");
    /* Keep request headers explicit for the cooperation gateway. */
    headers = curl_slist_append(headers, "Accept: */*");
    headers = curl_slist_append(headers, "User-Agent: curl/8.21.0");
    if (headers == NULL) {
        free(url.data);
        return HSVC_WOTV_ERR_NOMEM;
    }
    WoTvHttpConfigure(curl, &url, 1, body, curlError, &sslState);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)strlen(json));
    result = curl_easy_perform(curl);
    ret = WoTvHttpResult(curl, result, body, httpStatus, curlError,
                         errorMessage, errorMessageSize, 1, &sslState);
    curl_slist_free_all(headers);
    free(url.data);
    return ret;
}

static int WoTvHttpJson(CURL *curl, const char *path, const char *json,
                        WoTvBuffer *body, long *httpStatus,
                        char *errorMessage, size_t errorMessageSize)
{
    return WoTvHttpJsonRoot(curl, WOTV_PROD_ROOT, path, json, body,
                            httpStatus, errorMessage, errorMessageSize);
}

static int WoTvRandomBytes(unsigned char *output, size_t size)
{
    WC_RNG rng;
    int ret;

    if (wc_InitRng(&rng) != 0) return HSVC_WOTV_ERR_CRYPTO;
    ret = wc_RNG_GenerateBlock(&rng, output, (word32)size);
    wc_FreeRng(&rng);
    return ret == 0 ? HSVC_WOTV_OK : HSVC_WOTV_ERR_CRYPTO;
}

static int WoTvNonce(char output[33])
{
    static const char hex[] = "0123456789abcdef";
    unsigned char random[16];
    size_t i;

    if (WoTvRandomBytes(random, sizeof(random)) != HSVC_WOTV_OK) {
        return HSVC_WOTV_ERR_CRYPTO;
    }
    for (i = 0; i < sizeof(random); ++i) {
        output[i * 2] = hex[random[i] >> 4];
        output[i * 2 + 1] = hex[random[i] & 0x0f];
    }
    output[32] = '\0';
    return HSVC_WOTV_OK;
}

static int WoTvHmacSha256(const char *text, const char *key, char output[65])
{
    static const char hex[] = "0123456789abcdef";
    unsigned char digest[32];
    Hmac hmac;
    size_t i;
    int ret;

    memset(&hmac, 0, sizeof(hmac));
    ret = wc_HmacInit(&hmac, NULL, INVALID_DEVID);
    if (ret == 0) {
        ret = wc_HmacSetKey(&hmac, WC_SHA256, (const byte *)key,
                            (word32)strlen(key));
    }
    if (ret == 0) {
        ret = wc_HmacUpdate(&hmac, (const byte *)text,
                            (word32)strlen(text));
    }
    if (ret == 0) ret = wc_HmacFinal(&hmac, digest);
    wc_HmacFree(&hmac);
    if (ret != 0) return HSVC_WOTV_ERR_CRYPTO;
    for (i = 0; i < sizeof(digest); ++i) {
        output[i * 2] = hex[digest[i] >> 4];
        output[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    output[64] = '\0';
    return HSVC_WOTV_OK;
}

static int WoTvSign(WoTvSignParam *params, size_t count, const char *key,
                    char output[65])
{
    WoTvBuffer canonical = {0};
    size_t i;
    size_t j;
    int first = 1;
    int ret = HSVC_WOTV_OK;

    for (i = 1; i < count; ++i) {
        WoTvSignParam value = params[i];
        j = i;
        while (j > 0 && strcmp(params[j - 1].key, value.key) > 0) {
            params[j] = params[j - 1];
            --j;
        }
        params[j] = value;
    }
    for (i = 0; i < count; ++i) {
        if (params[i].value == NULL || params[i].value[0] == '\0') continue;
        if ((!first && WoTvBufferAppend(&canonical, "&", 1) != 0) ||
            WoTvBufferAppend(&canonical, params[i].key,
                             strlen(params[i].key)) != 0 ||
            WoTvBufferAppend(&canonical, "=", 1) != 0 ||
            WoTvBufferAppend(&canonical, params[i].value,
                             strlen(params[i].value)) != 0) {
            ret = HSVC_WOTV_ERR_OVERFLOW;
            goto done;
        }
        first = 0;
    }
    if (WoTvBufferAppend(&canonical, key, strlen(key)) != 0) {
        ret = HSVC_WOTV_ERR_OVERFLOW;
        goto done;
    }
    ret = WoTvHmacSha256(canonical.data, key, output);

done:
    free(canonical.data);
    return ret;
}

static int WoTvEncryptAesGcm(const char *plainText, char *output,
                             size_t outputSize)
{
    unsigned char key[16];
    unsigned char iv[12];
    unsigned char tag[16];
    unsigned char packed[128];
    size_t plainSize = strlen(plainText);
    Aes aes;
    int ret;

    if (plainSize == 0 || sizeof(iv) + plainSize + sizeof(tag) >
        sizeof(packed)) {
        return HSVC_WOTV_ERR_INVALID;
    }
    memset(&aes, 0, sizeof(aes));
    ret = wc_PBKDF2(key, (const byte *)WOTV_USER_TOKEN,
                    (int)strlen(WOTV_USER_TOKEN),
                    (const byte *)WOTV_APP_NAME,
                    (int)strlen(WOTV_APP_NAME), 10000, sizeof(key),
                    WC_SHA256);
    if (ret != 0 || WoTvRandomBytes(iv, sizeof(iv)) != HSVC_WOTV_OK) {
        return HSVC_WOTV_ERR_CRYPTO;
    }
    ret = wc_AesInit(&aes, NULL, INVALID_DEVID);
    if (ret == 0) ret = wc_AesGcmSetKey(&aes, key, sizeof(key));
    if (ret == 0) {
        ret = wc_AesGcmEncrypt(&aes, packed + sizeof(iv),
                               (const byte *)plainText, (word32)plainSize,
                               iv, sizeof(iv), tag, sizeof(tag), NULL, 0);
    }
    wc_AesFree(&aes);
    if (ret != 0) return HSVC_WOTV_ERR_CRYPTO;
    memcpy(packed, iv, sizeof(iv));
    memcpy(packed + sizeof(iv) + plainSize, tag, sizeof(tag));
    return WoTvBase64(packed, sizeof(iv) + plainSize + sizeof(tag),
                      output, outputSize);
}

static int WoTvMd5Upper(const char *text, char output[33])
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned char digest[WC_MD5_DIGEST_SIZE];
    wc_Md5 md5;
    size_t i;

    if (wc_InitMd5(&md5) != 0 ||
        wc_Md5Update(&md5, (const unsigned char *)text, (word32)strlen(text)) != 0 ||
        wc_Md5Final(&md5, digest) != 0) {
        return HSVC_WOTV_ERR_CRYPTO;
    }
    for (i = 0; i < sizeof(digest); ++i) {
        output[i * 2] = hex[digest[i] >> 4];
        output[i * 2 + 1] = hex[digest[i] & 0x0f];
    }
    output[32] = '\0';
    return HSVC_WOTV_OK;
}

static int WoTvTimestamp14(char output[15])
{
    time_t now = time(NULL);
    struct tm value;

    if (localtime_r(&now, &value) == NULL) {
        return -1;
    }
    return strftime(output, 15, "%Y%m%d%H%M%S", &value) == 14 ? 0 : -1;
}

static void WoTvTimestampMillis(char output[24])
{
    struct timeval now;
    gettimeofday(&now, NULL);
    snprintf(output, 24, "%lld", (long long)now.tv_sec * 1000LL + now.tv_usec / 1000);
}

static int WoTvCommonSignature(char timestamp[15], char signature[33])
{
    char source[128];
    if (WoTvTimestamp14(timestamp) != 0) {
        return HSVC_WOTV_ERR_CRYPTO;
    }
    snprintf(source, sizeof(source), "%s%s%s", WOTV_USERNAME, timestamp,
             WOTV_USER_TOKEN);
    return WoTvMd5Upper(source, signature);
}

static int WoTvBase64(const unsigned char *input, size_t inputSize,
                      char *output, size_t outputSize)
{
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t required = ((inputSize + 2) / 3) * 4 + 1;
    size_t in = 0;
    size_t out = 0;

    if (outputSize < required) {
        return HSVC_WOTV_ERR_OVERFLOW;
    }
    while (in < inputSize) {
        size_t remain = inputSize - in;
        unsigned int value = (unsigned int)input[in] << 16;
        if (remain > 1) {
            value |= (unsigned int)input[in + 1] << 8;
        }
        if (remain > 2) {
            value |= input[in + 2];
        }
        output[out++] = table[(value >> 18) & 0x3f];
        output[out++] = table[(value >> 12) & 0x3f];
        output[out++] = remain > 1 ? table[(value >> 6) & 0x3f] : '=';
        output[out++] = remain > 2 ? table[value & 0x3f] : '=';
        in += 3;
    }
    output[out] = '\0';
    return HSVC_WOTV_OK;
}

static int WoTvEncryptMobile(const char *mobile, char output[64])
{
    unsigned char padded[32];
    unsigned char encrypted[32];
    size_t length = strlen(mobile);
    size_t paddedLength;
    unsigned char padding;
    Des des;

    if (length == 0 || length >= sizeof(padded)) {
        return HSVC_WOTV_ERR_INVALID;
    }
    padding = (unsigned char)(8 - (length % 8));
    paddedLength = length + padding;
    memcpy(padded, mobile, length);
    memset(padded + length, padding, padding);

    if (wc_Des_SetKey(&des, (const unsigned char *)WOTV_DES_KEY,
                      g_wotvDesIv, DES_ENCRYPTION) != 0 ||
        wc_Des_CbcEncrypt(&des, encrypted, padded, (word32)paddedLength) != 0) {
        return HSVC_WOTV_ERR_CRYPTO;
    }
    return WoTvBase64(encrypted, paddedLength, output, 64);
}

static cJSON *WoTvParseJson(const WoTvBuffer *body)
{
    if (body->data == NULL || body->size == 0) {
        return NULL;
    }
    return cJSON_ParseWithLength(body->data, body->size);
}

static void WoTvJsonText(const cJSON *object, const char *name,
                         char *output, size_t outputSize)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (cJSON_IsString(item)) {
        WoTvCopy(output, outputSize, item->valuestring);
    } else if (cJSON_IsNumber(item)) {
        snprintf(output, outputSize, "%d", item->valueint);
    }
}

static void WoTvPrintJsonValue(const cJSON *value, const char *path)
{
    const cJSON *child;
    char childPath[512];
    char *serialized;
    int index;

    if (value == NULL || path == NULL) return;
    if (cJSON_IsObject(value)) {
        child = value->child;
        if (child == NULL) {
            printf("| %s : {}\n", path);
            return;
        }
        while (child != NULL) {
            int length = snprintf(childPath, sizeof(childPath), "%s.%s", path,
                                  child->string != NULL ? child->string : "");
            if (length < 0 || (size_t)length >= sizeof(childPath)) {
                printf("| %s : <path too long>\n", path);
            } else {
                WoTvPrintJsonValue(child, childPath);
            }
            child = child->next;
        }
        return;
    }
    if (cJSON_IsArray(value)) {
        int count = cJSON_GetArraySize(value);
        if (count == 0) {
            printf("| %s : []\n", path);
            return;
        }
        for (index = 0; index < count; ++index) {
            const cJSON *arrayItem = cJSON_GetArrayItem(value, index);
            int length;
            length = snprintf(childPath, sizeof(childPath), "%s[%d]",
                              path, index);
            if (length < 0 || (size_t)length >= sizeof(childPath)) {
                printf("| %s : <path too long>\n", path);
                break;
            }
            WoTvPrintJsonValue(arrayItem, childPath);
        }
        return;
    }

    serialized = cJSON_PrintUnformatted(value);
    printf("| %s : %s\n", path,
           serialized != NULL ? serialized : "<print failed>");
    if (serialized != NULL) cJSON_free(serialized);
}

static uint32_t WoTvJsonUint(const cJSON *object, const char *name);

static void WoTvMediaCacheStoreJson(const char *cardId, const char *cid,
                                    const cJSON *content)
{
    WoTvMediaCacheEntry *entry;
    char *serialized;
    uint32_t duration;

    if (cid == NULL || cid[0] == '\0' || !cJSON_IsObject(content)) return;
    serialized = cJSON_PrintUnformatted(content);
    if (serialized == NULL) return;
    entry = WoTvMediaCacheGet(cardId, cid);
    if (entry != NULL) {
        duration = WoTvJsonUint(content, "duration");
        entry->duration = duration;
        entry->episodeNumber = WoTvJsonUint(content, "episodeNumber");
        entry->episodeCount = WoTvJsonUint(content, "episodeCount");
        (void)WoTvCacheStringSet(&entry->rawCardJson, serialized);
    }
    cJSON_free(serialized);
}

void WoTvPrintCardJson(const char *cid)
{
    WoTvMediaCacheEntry *entry;
    cJSON *content;
    const cJSON *field;

    if (cid == NULL || cid[0] == '\0') {
        printf("| <json> : <unavailable>\n");
        return;
    }
    entry = WoTvMediaCacheFind(NULL, cid);
    if (entry == NULL || entry->rawCardJson == NULL) {
        printf("| <json> : <unavailable>\n");
        return;
    }
    content = cJSON_Parse(entry->rawCardJson);
    if (!cJSON_IsObject(content)) {
        if (content != NULL) cJSON_Delete(content);
        printf("| <json> : <parse failed>\n");
        return;
    }
    cJSON_ArrayForEach(field, content) {
        WoTvPrintJsonValue(field,
                           field->string != NULL ? field->string : "<key>");
    }
    cJSON_Delete(content);
}

void WoTvPrintCacheStats(void)
{
    static const char *cardNames[] = {
        "movie", "tv", "short-video", "short-drama"
    };
    WoTvMediaCacheEntry *entry;
    unsigned int counts[4] = {0};
    size_t bytes[4] = {0};
    size_t totalBytes = 0;
    unsigned int i;

    for (entry = g_wotvMediaCache; entry != NULL; entry = entry->next) {
        size_t entryBytes = sizeof(*entry);
        unsigned int cardIndex;
        entryBytes += entry->title != NULL ? strlen(entry->title) + 1 : 0;
        entryBytes += entry->brief != NULL ? strlen(entry->brief) + 1 : 0;
        entryBytes += entry->subtitle != NULL ? strlen(entry->subtitle) + 1 : 0;
        entryBytes += entry->corner != NULL ? strlen(entry->corner) + 1 : 0;
        entryBytes += entry->releaseYear != NULL ? strlen(entry->releaseYear) + 1 : 0;
        entryBytes += entry->contentProvider != NULL ? strlen(entry->contentProvider) + 1 : 0;
        entryBytes += entry->stills != NULL ? strlen(entry->stills) + 1 : 0;
        entryBytes += entry->posters != NULL ? strlen(entry->posters) + 1 : 0;
        entryBytes += entry->cardUrl != NULL ? strlen(entry->cardUrl) + 1 : 0;
        entryBytes += entry->playUrl != NULL ? strlen(entry->playUrl) + 1 : 0;
        entryBytes += entry->rawCardJson != NULL ? strlen(entry->rawCardJson) + 1 : 0;
        entryBytes += entry->rawUrlJson != NULL ? strlen(entry->rawUrlJson) + 1 : 0;
        cardIndex = 4;
        for (i = 0; i < 4; ++i) {
            if (strcmp(entry->cardId, g_wotvCardIds[i]) == 0) {
                cardIndex = i;
                break;
            }
        }
        if (cardIndex < 4) {
            counts[cardIndex]++;
            bytes[cardIndex] += entryBytes;
        }
        totalBytes += entryBytes;
    }
    printf("[wotv][cache] limit cards=4 media-total=%u total-media=%u bytes=%u\n",
           WOTV_MEDIA_CACHE_LIMIT,
           g_wotvMediaCacheCount, (unsigned int)totalBytes);
    for (i = 0; i < 4; ++i) {
        printf("[wotv][cache] card=%s media=%u bytes=%u\n",
               cardNames[i], counts[i], (unsigned int)bytes[i]);
    }
}

static uint32_t WoTvJsonUint(const cJSON *object, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (cJSON_IsNumber(item)) {
        return item->valuedouble < 0 ? 0 : (uint32_t)item->valuedouble;
    }
    if (cJSON_IsString(item)) {
        return (uint32_t)strtoul(item->valuestring, NULL, 10);
    }
    return 0;
}

static int WoTvJsonUintValue(const cJSON *object, const char *name,
                             uint32_t *output)
{
    const cJSON *item;
    char *end;
    unsigned long value;

    if (object == NULL || output == NULL) return 0;
    item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (cJSON_IsNumber(item)) {
        if (item->valuedouble < 0) return 0;
        *output = (uint32_t)item->valuedouble;
        return 1;
    }
    if (!cJSON_IsString(item) || item->valuestring == NULL ||
        item->valuestring[0] == '\0') {
        return 0;
    }
    value = strtoul(item->valuestring, &end, 10);
    if (end == item->valuestring || *end != '\0') return 0;
    *output = (uint32_t)value;
    return 1;
}

int WoTvMediaCacheGetItem(const char *cardId, const char *uid,
                          const char *cid, HsvcWoTvCardItem *item)
{
    if (cardId == NULL || cid == NULL || item == NULL) {
        return HSVC_WOTV_ERR_INVALID;
    }
    return WoTvMediaCacheLoad(uid, cardId, 0, cid, item) ?
        HSVC_WOTV_OK : HSVC_WOTV_ERR_INVALID;
}

static int WoTvServerResult(const char *status)
{
    return strcmp(status, "0") == 0 ? HSVC_WOTV_OK : HSVC_WOTV_ERR_SERVER;
}

static void WoTvExtractCid(const char *playUrl, char *cid, size_t cidSize)
{
    const char *cursor = playUrl;
    while ((cursor = strstr(cursor, "id=")) != NULL) {
        const char previous = cursor == playUrl ? '?' : cursor[-1];
        if (previous == '?' || previous == '&') {
            size_t length;
            cursor += 3;
            length = strcspn(cursor, "&#");
            if (length >= cidSize) {
                length = cidSize - 1;
            }
            memcpy(cid, cursor, length);
            cid[length] = '\0';
            return;
        }
        cursor += 3;
    }
}

static int WoTvPreparePlayUrl(const HsvcWoTvPlayReq *request, CURL *curl,
                              WoTvBuffer *url)
{
    char timestamp[15];
    char signature[33];
    int first = 1;
    int ret = WoTvCommonSignature(timestamp, signature);

    if (ret != 0 || curl == NULL ||
        WoTvBufferAppend(url, WOTV_PROD_ROOT,
                         strlen(WOTV_PROD_ROOT)) != 0 ||
        WoTvBufferAppend(url, WOTV_PLAY_MD5_PATH,
                         strlen(WOTV_PLAY_MD5_PATH)) != 0 ||
        WoTvAddParam(curl, url, &first, "signature", signature) != 0 ||
        WoTvAddParam(curl, url, &first, "timeStamp", timestamp) != 0 ||
        WoTvAddParam(curl, url, &first, "username", WOTV_USERNAME) != 0 ||
        WoTvAddParam(curl, url, &first, "cid", request->cid) != 0 ||
        WoTvAddParam(curl, url, &first, "videoType", request->videoType) != 0 ||
        WoTvAddParam(curl, url, &first, "superCid", request->superCid) != 0 ||
        WoTvAddParam(curl, url, &first, "tid", request->tid) != 0 ||
        WoTvAddParam(curl, url, &first, "appName", WOTV_APP_NAME) != 0 ||
        WoTvAddParam(curl, url, &first, "version", WOTV_VERSION) != 0 ||
        WoTvAddParam(curl, url, &first, "uid", request->uid) != 0 ||
        WoTvAddParam(curl, url, &first, "start", request->start) != 0 ||
        WoTvAddParam(curl, url, &first, "end", request->end) != 0 ||
        WoTvAddParam(curl, url, &first, "checkUid", "0") != 0) {
        return ret != 0 ? ret :
            (curl == NULL ? HSVC_WOTV_ERR_NOMEM : HSVC_WOTV_ERR_OVERFLOW);
    }
    return HSVC_WOTV_OK;
}

static int WoTvParsePlayBody(const WoTvBuffer *body,
                             HsvcWoTvPlayResp *response)
{
    cJSON *root = WoTvParseJson(body);
    const cJSON *urls;
    const cJSON *entry;
    uint32_t index = 0;
    int ret;

    if (root == NULL) {
        return HSVC_WOTV_ERR_JSON;
    }
    WoTvJsonText(root, "status", response->status, sizeof(response->status));
    WoTvJsonText(root, "message", response->message, sizeof(response->message));
    WoTvJsonText(root, "sourceType", response->sourceType,
                 sizeof(response->sourceType));
    ret = WoTvServerResult(response->status);
    urls = cJSON_GetObjectItemCaseSensitive(root, "urls");
    if (ret == HSVC_WOTV_OK && !cJSON_IsArray(urls)) {
        ret = HSVC_WOTV_ERR_JSON;
    }
    if (ret == HSVC_WOTV_OK) {
        cJSON_ArrayForEach(entry, urls) {
            HsvcWoTvPlayUrl *item;
            if (index >= HSVC_WOTV_MAX_PLAY_URLS || !cJSON_IsObject(entry)) {
                break;
            }
            item = &response->urls[index++];
            WoTvJsonText(entry, "playurl", item->playUrl,
                         sizeof(item->playUrl));
            if (item->playUrl[0] == '\0') {
                WoTvJsonText(entry, "playUrl", item->playUrl,
                             sizeof(item->playUrl));
            }
            WoTvJsonText(entry, "bitrate", item->bitrate,
                         sizeof(item->bitrate));
            WoTvJsonText(entry, "cp", item->cp, sizeof(item->cp));
            WoTvJsonText(entry, "free", item->freeFlag,
                         sizeof(item->freeFlag));
        }
        response->urlCount = index;
    }
    cJSON_Delete(root);
    return ret;
}

/* Document 2, section 1.2: MD5 playback authentication. */
static int WoTvPlayMd5LegacyWithCurl(const HsvcWoTvPlayReq *request,
                                     HsvcWoTvPlayResp *response, CURL *curl,
                                     char **rawUrlJson)
{
    WoTvBuffer url = {0};
    WoTvBuffer body = {0};
    char curlError[CURL_ERROR_SIZE] = {0};
    WoTvSslState sslState = {0};
    CURLcode result;
    int ret;

    if (response == NULL) return HSVC_WOTV_ERR_INVALID;
    if (rawUrlJson != NULL) *rawUrlJson = NULL;
    memset(response, 0, sizeof(*response));
    if (request == NULL || curl == NULL ||
        !WoTvHasTerminator(request->cid, sizeof(request->cid)) ||
        !WoTvHasTerminator(request->videoType, sizeof(request->videoType)) ||
        !WoTvHasTerminator(request->superCid, sizeof(request->superCid)) ||
        !WoTvHasTerminator(request->tid, sizeof(request->tid)) ||
        !WoTvHasTerminator(request->uid, sizeof(request->uid)) ||
        !WoTvHasTerminator(request->start, sizeof(request->start)) ||
        !WoTvHasTerminator(request->end, sizeof(request->end)) ||
        request->cid[0] == '\0' || request->videoType[0] == '\0' ||
        request->uid[0] == '\0') {
        if (response != NULL) {
            response->ret = HSVC_WOTV_ERR_INVALID;
            WoTvCopy(response->message, sizeof(response->message),
                     "invalid MD5 play request");
        }
        return HSVC_WOTV_ERR_INVALID;
    }

    ret = WoTvPreparePlayUrl(request, curl, &url);
    if (ret != HSVC_WOTV_OK) goto done;
    WoTvHttpConfigure(curl, &url, 1, &body, curlError, &sslState);
    result = curl_easy_perform(curl);
    ret = WoTvHttpResult(curl, result, &body, &response->httpStatus,
                         curlError, response->message,
                         sizeof(response->message), 1, &sslState);
    if (ret != HSVC_WOTV_OK) goto done;
    ret = WoTvParsePlayBody(&body, response);
    if (rawUrlJson != NULL && ret == HSVC_WOTV_OK && body.data != NULL) {
        (void)WoTvCacheStringSet(rawUrlJson, body.data);
    }
    if (ret == HSVC_WOTV_OK && response->urlCount > 0 &&
        response->urls[0].playUrl[0] != '\0') {
        WoTvCopy(response->playUrl, sizeof(response->playUrl),
                 response->urls[0].playUrl);
        response->fetchedAt = WoTvNetworkNow();
        response->expiresAt = response->fetchedAt +
            WOTV_PLAY_URL_TTL_SECONDS;
    }

done:
    response->ret = ret;
    free(url.data);
    free(body.data);
    return ret;
}

static void WoTvResolveCardPlayUrlsSequential(const HsvcWoTvCardReq *request,
                                              HsvcWoTvCardResp *response)
{
    uint32_t i;

    response->resolveConcurrency = 1;

    for (i = 0; i < response->itemCount; ++i) {
        HsvcWoTvCardItem *item = &response->items[i];
        HsvcWoTvPlayReq playRequest;
        HsvcWoTvPlayResp *playResponse;
        CURL *curl;
        unsigned int attempt;
        unsigned int attempts = WoTvRetryAttempts(request->retryCount);
        char *rawUrlJson = NULL;

        memset(&playRequest, 0, sizeof(playRequest));
        if (item->playFromCache) {
            response->playResolvedCount++;
            continue;
        }
        if (item->cid[0] == '\0') {
            item->playRet = HSVC_WOTV_ERR_INVALID;
            WoTvCopy(item->playMessage, sizeof(item->playMessage),
                     "card URL does not contain a CID");
            continue;
        }
        playResponse = (HsvcWoTvPlayResp *)calloc(1, sizeof(*playResponse));
        if (playResponse == NULL) {
            item->playRet = HSVC_WOTV_ERR_NOMEM;
            WoTvCopy(item->playMessage, sizeof(item->playMessage),
                     "geturl response allocation failed");
            continue;
        }

        WoTvCopy(playRequest.cid, sizeof(playRequest.cid), item->cid);
        WoTvCopy(playRequest.videoId, sizeof(playRequest.videoId), item->cid);
        WoTvCopy(playRequest.videoType, sizeof(playRequest.videoType),
                 WoTvCardPlaybackVideoType(item));
        WoTvCopy(playRequest.superCid, sizeof(playRequest.superCid),
                 item->superVideoId);
        WoTvCopy(playRequest.superVideoId,
                 sizeof(playRequest.superVideoId), item->superVideoId);
        WoTvCopy(playRequest.tid, sizeof(playRequest.tid),
                 g_wotvCardIds[request->cardType]);
        WoTvCopy(playRequest.uid, sizeof(playRequest.uid), request->mobile);
        for (attempt = 0; attempt < attempts; ++attempt) {
            free(rawUrlJson);
            rawUrlJson = NULL;
            curl = WoTvCurlAcquire();
            if (curl == NULL) {
                item->playRet = HSVC_WOTV_ERR_NOMEM;
                playResponse->ret = item->playRet;
                WoTvCopy(playResponse->message, sizeof(playResponse->message),
                         "geturl curl init failed");
                break;
            }
            item->playRet = WoTvPlayMd5LegacyWithCurl(&playRequest,
                                                      playResponse, curl,
                                                      &rawUrlJson);
            if (!WoTvRequestShouldRetry(item->playRet,
                                     playResponse->httpStatus) ||
                attempt + 1 >= attempts) {
                break;
            }
            WoTvCurlDiscard(curl);
        }
        WoTvCopy(item->playStatus, sizeof(item->playStatus),
                 playResponse->status);
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 playResponse->message);
        if (item->playRet == HSVC_WOTV_OK && playResponse->urlCount > 0 &&
            playResponse->urls[0].playUrl[0] != '\0') {
            WoTvCopy(item->playUrl, sizeof(item->playUrl),
                     playResponse->urls[0].playUrl);
            response->playResolvedCount++;
            item->playUrlFetchedAt = playResponse->fetchedAt;
            item->playUrlExpiresAt = playResponse->expireTime != 0 ?
                playResponse->expireTime : playResponse->expiresAt;
            WoTvMediaCacheStorePlay(request->mobile,
                                    g_wotvCardIds[request->cardType], item,
                                    rawUrlJson);
        }
        free(rawUrlJson);
        free(playResponse);
    }
}

typedef struct {
    CURL *curl;
    WoTvBuffer url;
    WoTvBuffer body;
    HsvcWoTvPlayResp *response;
    char curlError[CURL_ERROR_SIZE];
    WoTvSslState sslState;
    uint32_t itemIndex;
    unsigned int attempt;
    int active;
} WoTvPlaySlot;

static void WoTvApplyPlayResponse(HsvcWoTvCardResp *cardResponse,
                                  uint32_t itemIndex,
                                  const HsvcWoTvPlayResp *playResponse)
{
    HsvcWoTvCardItem *item = &cardResponse->items[itemIndex];

    item->playRet = playResponse->ret;
    WoTvCopy(item->playStatus, sizeof(item->playStatus),
             playResponse->status);
    WoTvCopy(item->playMessage, sizeof(item->playMessage),
             playResponse->message);
    if (item->playRet == HSVC_WOTV_OK && playResponse->urlCount > 0 &&
        playResponse->urls[0].playUrl[0] != '\0') {
        WoTvCopy(item->playUrl, sizeof(item->playUrl),
                 playResponse->urls[0].playUrl);
        cardResponse->playResolvedCount++;
    }
}

static void WoTvPlaySlotRelease(CURLM *multi, WoTvPlaySlot *slot)
{
    if (slot->active && slot->curl != NULL) {
        curl_multi_remove_handle(multi, slot->curl);
    }
    if (slot->curl != NULL) {
        curl_easy_cleanup(slot->curl);
    }
    free(slot->url.data);
    free(slot->body.data);
    free(slot->response);
    memset(slot, 0, sizeof(*slot));
}

static int WoTvPlaySlotStart(CURLM *multi, WoTvPlaySlot *slot,
                             const HsvcWoTvCardReq *request,
                             HsvcWoTvCardResp *response, uint32_t itemIndex,
                             unsigned int attempt)
{
    HsvcWoTvCardItem *item = &response->items[itemIndex];
    HsvcWoTvPlayReq playRequest;
    CURLMcode multiResult;
    int ret;

    memset(slot, 0, sizeof(*slot));
    slot->itemIndex = itemIndex;
    slot->attempt = attempt;
    if (item->cid[0] == '\0') {
        item->playRet = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 "card URL does not contain a CID");
        return item->playRet;
    }
    slot->curl = curl_easy_init();
    slot->response = (HsvcWoTvPlayResp *)calloc(1, sizeof(*slot->response));
    if (slot->curl == NULL || slot->response == NULL) {
        item->playRet = HSVC_WOTV_ERR_NOMEM;
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 "parallel geturl allocation failed");
        WoTvPlaySlotRelease(multi, slot);
        return item->playRet;
    }

    memset(&playRequest, 0, sizeof(playRequest));
    WoTvCopy(playRequest.cid, sizeof(playRequest.cid), item->cid);
    WoTvCopy(playRequest.videoType, sizeof(playRequest.videoType),
             WoTvCardPlaybackVideoType(item));
    WoTvCopy(playRequest.superCid, sizeof(playRequest.superCid),
             item->superVideoId);
    WoTvCopy(playRequest.tid, sizeof(playRequest.tid),
             g_wotvCardIds[request->cardType]);
    WoTvCopy(playRequest.uid, sizeof(playRequest.uid), request->mobile);
    ret = WoTvPreparePlayUrl(&playRequest, slot->curl, &slot->url);
    if (ret != HSVC_WOTV_OK) {
        item->playRet = ret;
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 "parallel geturl preparation failed");
        WoTvPlaySlotRelease(multi, slot);
        return ret;
    }

    WoTvHttpConfigure(slot->curl, &slot->url, 1, &slot->body,
                      slot->curlError, &slot->sslState);
    curl_easy_setopt(slot->curl, CURLOPT_PRIVATE, slot);
    multiResult = curl_multi_add_handle(multi, slot->curl);
    if (multiResult != CURLM_OK) {
        item->playRet = HSVC_WOTV_ERR_NETWORK;
        snprintf(item->playMessage, sizeof(item->playMessage),
                 "curl multi add=%d", (int)multiResult);
        WoTvPlaySlotRelease(multi, slot);
        return item->playRet;
    }
    slot->active = 1;
    return HSVC_WOTV_OK;
}

static WoTvPlaySlot *WoTvFindFreePlaySlot(WoTvPlaySlot *slots)
{
    unsigned int i;
    for (i = 0; i < WOTV_PLAY_CONCURRENCY; ++i) {
        if (!slots[i].active && slots[i].curl == NULL) {
            return &slots[i];
        }
    }
    return NULL;
}

static void WoTvResolveCardPlayUrls(const HsvcWoTvCardReq *request,
                                    HsvcWoTvCardResp *response)
{
    CURLM *multi = WoTvMultiAcquire();
    WoTvPlaySlot *slots;
    uint32_t nextItem = 0;
    int running = 0;
    int fatal = 0;

    if (multi == NULL) {
        WoTvResolveCardPlayUrlsSequential(request, response);
        return;
    }
    slots = (WoTvPlaySlot *)calloc(WOTV_PLAY_CONCURRENCY, sizeof(*slots));
    if (slots == NULL) {
        WoTvResolveCardPlayUrlsSequential(request, response);
        return;
    }
    response->resolveConcurrency = WOTV_PLAY_CONCURRENCY;
    for (nextItem = 0; nextItem < response->itemCount; ++nextItem) {
        if (response->items[nextItem].playFromCache) {
            response->playResolvedCount++;
        }
    }
    nextItem = 0;

    while ((nextItem < response->itemCount || running > 0) && !fatal) {
        CURLMcode multiResult;
        CURLMsg *message;
        int messagesLeft;
        int stillRunning;

        while (nextItem < response->itemCount &&
               running < (int)WOTV_PLAY_CONCURRENCY) {
            WoTvPlaySlot *slot = WoTvFindFreePlaySlot(slots);
            if (response->items[nextItem].playFromCache) {
                nextItem++;
                continue;
            }
            if (slot == NULL) break;
            if (WoTvPlaySlotStart(multi, slot, request, response,
                                  nextItem, 1) == HSVC_WOTV_OK) {
                running++;
            }
            nextItem++;
        }

        do {
            multiResult = curl_multi_perform(multi, &stillRunning);
        } while (multiResult == CURLM_CALL_MULTI_PERFORM);
        if (multiResult != CURLM_OK) {
            fatal = 1;
            break;
        }

        while ((message = curl_multi_info_read(multi, &messagesLeft)) != NULL) {
            WoTvPlaySlot *slot = NULL;
            int ret;
            if (message->msg != CURLMSG_DONE) continue;
            curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &slot);
            if (slot == NULL) {
                fatal = 1;
                break;
            }
            curl_multi_remove_handle(multi, slot->curl);
            slot->active = 0;
            ret = WoTvHttpResult(slot->curl, message->data.result,
                                 &slot->body, &slot->response->httpStatus,
                                 slot->curlError, slot->response->message,
                                 sizeof(slot->response->message), 0,
                                 &slot->sslState);
            if (WoTvRequestShouldRetry(ret, slot->response->httpStatus) &&
                slot->attempt < WoTvRetryAttempts(request->retryCount)) {
                uint32_t itemIndex = slot->itemIndex;
                unsigned int attempt = slot->attempt + 1;
                WoTvPlaySlotRelease(multi, slot);
                if (WoTvPlaySlotStart(multi, slot, request, response,
                                      itemIndex, attempt) != HSVC_WOTV_OK) {
                    running--;
                }
                continue;
            }
            if (ret == HSVC_WOTV_OK) {
                ret = WoTvParsePlayBody(&slot->body, slot->response);
            }
            slot->response->ret = ret;
            WoTvApplyPlayResponse(response, slot->itemIndex, slot->response);
            WoTvMediaCacheStorePlay(request->mobile,
                                    g_wotvCardIds[request->cardType],
                                    &response->items[slot->itemIndex],
                                    slot->body.data);
            WoTvPlaySlotRelease(multi, slot);
            running--;
        }

        if (!fatal && running > 0) {
            int numFds = 0;
            multiResult = curl_multi_wait(multi, NULL, 0, 1000, &numFds);
            if (multiResult != CURLM_OK) {
                fatal = 1;
            }
        }
    }

    if (fatal) {
        unsigned int i;
        for (i = 0; i < WOTV_PLAY_CONCURRENCY; ++i) {
            if (slots[i].active && slots[i].curl != NULL) {
                curl_multi_remove_handle(multi, slots[i].curl);
                slots[i].active = 0;
            }
        }
        WoTvMultiDiscard();
        multi = NULL;
        for (i = 0; i < WOTV_PLAY_CONCURRENCY; ++i) {
            if (slots[i].curl != NULL) {
                HsvcWoTvCardItem *item =
                    &response->items[slots[i].itemIndex];
                item->playRet = HSVC_WOTV_ERR_NETWORK;
                WoTvCopy(item->playMessage, sizeof(item->playMessage),
                         "curl multi dispatcher failed");
                slots[i].active = 0;
                WoTvPlaySlotRelease(NULL, &slots[i]);
            }
        }
        while (nextItem < response->itemCount) {
            HsvcWoTvCardItem *item = &response->items[nextItem++];
            item->playRet = HSVC_WOTV_ERR_NETWORK;
            WoTvCopy(item->playMessage, sizeof(item->playMessage),
                     "curl multi dispatcher failed");
        }
    }
    free(slots);
}

static int WoTvGenerateVerifyCode(char output[7])
{
    WC_RNG rng;
    word32 value;
    int ret;

    ret = wc_InitRng(&rng);
    if (ret != 0) return HSVC_WOTV_ERR_CRYPTO;
    ret = wc_RNG_GenerateBlock(&rng, (byte *)&value, sizeof(value));
    wc_FreeRng(&rng);
    if (ret != 0) return HSVC_WOTV_ERR_CRYPTO;
    snprintf(output, 7, "%06u", (unsigned int)(value % 1000000U));
    return HSVC_WOTV_OK;
}

static void WoTvVerifyCacheStore(const char *mobile, const char *code,
                                 uint64_t issuedAt)
{
    WoTvVerifyCacheEntry *slot = NULL;
    unsigned int i;

    for (i = 0; i < WOTV_VERIFY_CACHE_LIMIT; ++i) {
        WoTvVerifyCacheEntry *entry = &g_wotvVerifyCache[i];
        if (entry->used && strcmp(entry->mobile, mobile) == 0) {
            slot = entry;
            break;
        }
        if (!entry->used && slot == NULL) slot = entry;
    }
    if (slot == NULL) {
        slot = &g_wotvVerifyCache[0];
        for (i = 1; i < WOTV_VERIFY_CACHE_LIMIT; ++i) {
            if (g_wotvVerifyCache[i].lastUsed < slot->lastUsed) {
                slot = &g_wotvVerifyCache[i];
            }
        }
    }
    memset(slot, 0, sizeof(*slot));
    slot->used = 1;
    WoTvCopy(slot->mobile, sizeof(slot->mobile), mobile);
    WoTvCopy(slot->code, sizeof(slot->code), code);
    slot->issuedAt = issuedAt;
    slot->expiresAt = issuedAt + WOTV_VERIFY_TTL_SECONDS;
    slot->lastUsed = issuedAt;
}

int WoTvSendSms(const HsvcWoTvSmsReq *request, HsvcWoTvSmsResp *response)
{
    CURL *curl = NULL;
    WoTvBuffer url = {0};
    WoTvBuffer body = {0};
    char timestamp[15];
    char signature[33];
    char msgContent[512];
    char verifyCode[7];
    char mobile[24];
    int first = 1;
    int ret;
    cJSON *root = NULL;

    memset(response, 0, sizeof(*response));
    if (request == NULL ||
        !WoTvHasTerminator(request->mobile, sizeof(request->mobile)) ||
        WoTvResolveMobile(request->mobile, mobile, sizeof(mobile), 0) !=
            HSVC_WOTV_OK) {
        response->ret = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(response->message, sizeof(response->message),
                 "mobile is required");
        return response->ret;
    }
    ret = WoTvCalibrateTime(response->message, sizeof(response->message));
    if (ret != HSVC_WOTV_OK) {
        response->ret = ret;
        return ret;
    }
    if (request->verifyCodeSpecified != 0) {
        if (request->verifyCode > 999999U) {
            response->ret = HSVC_WOTV_ERR_INVALID;
            WoTvCopy(response->message, sizeof(response->message),
                     "verifyCode must be in the range 0..999999");
            return response->ret;
        }
        snprintf(verifyCode, sizeof(verifyCode), "%06u",
                 (unsigned int)request->verifyCode);
    } else {
        ret = WoTvGenerateVerifyCode(verifyCode);
        if (ret != HSVC_WOTV_OK) {
            response->ret = ret;
            WoTvCopy(response->message, sizeof(response->message),
                     "verification code generation failed");
            return ret;
        }
    }
    snprintf(msgContent, sizeof(msgContent),
             "【5G宽视界】尊敬的用户：您的验证码为%s,五分钟内有效，请完成验证，如非本人操作，请忽略本短信",
             verifyCode);
    ret = WoTvCommonSignature(timestamp, signature);
    curl = WoTvCurlAcquire();
    if (ret != 0 || curl == NULL ||
        WoTvBufferAppend(&url, WOTV_PROD_ROOT, strlen(WOTV_PROD_ROOT)) != 0 ||
        WoTvBufferAppend(&url, WOTV_SMS_PATH, strlen(WOTV_SMS_PATH)) != 0 ||
        WoTvAddParam(curl, &url, &first, "signature", signature) != 0 ||
        WoTvAddParam(curl, &url, &first, "timeStamp", timestamp) != 0 ||
        WoTvAddParam(curl, &url, &first, "username", WOTV_USERNAME) != 0 ||
        WoTvAddParam(curl, &url, &first, "mobile", mobile) != 0 ||
        WoTvAddParam(curl, &url, &first, "msgContent", msgContent) != 0) {
        ret = ret != 0 ? ret :
            (curl == NULL ? HSVC_WOTV_ERR_NOMEM : HSVC_WOTV_ERR_OVERFLOW);
        goto done;
    }
    ret = WoTvHttp(curl, &url, 1, &body, &response->httpStatus,
                   response->message, sizeof(response->message));
    if (ret != 0) {
        goto done;
    }
    root = WoTvParseJson(&body);
    if (root == NULL) {
        ret = HSVC_WOTV_ERR_JSON;
        goto done;
    }
    WoTvJsonText(root, "status", response->status, sizeof(response->status));
    WoTvJsonText(root, "message", response->message, sizeof(response->message));
    ret = WoTvServerResult(response->status);
    if (ret == HSVC_WOTV_OK) {
        response->codeIssuedAt = WoTvNetworkNow();
        response->codeExpiresAt =
            response->codeIssuedAt + WOTV_VERIFY_TTL_SECONDS;
        WoTvVerifyCacheStore(mobile, verifyCode,
                             response->codeIssuedAt);
        WoTvCopy(g_wotvPendingMobile, sizeof(g_wotvPendingMobile), mobile);
    }

done:
    response->ret = ret;
    if (root != NULL) cJSON_Delete(root);
    free(url.data);
    free(body.data);
    return ret;
}

int WoTvVerifySms(const HsvcWoTvVerifyReq *request,
                  HsvcWoTvVerifyResp *response)
{
    WoTvVerifyCacheEntry *entry = NULL;
    uint64_t now;
    unsigned int i;
    unsigned char difference = 0;
    char mobile[24];
    int ret;

    memset(response, 0, sizeof(*response));
    if (request == NULL ||
        !WoTvHasTerminator(request->mobile, sizeof(request->mobile)) ||
        !WoTvHasTerminator(request->verifyCode, sizeof(request->verifyCode)) ||
        WoTvResolveMobile(request->mobile, mobile, sizeof(mobile), 1) !=
            HSVC_WOTV_OK || strlen(request->verifyCode) != 6) {
        response->ret = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(response->message, sizeof(response->message),
                 "mobile is required and verifyCode must be 6 digits");
        return response->ret;
    }
    for (i = 0; i < 6; ++i) {
        if (request->verifyCode[i] < '0' || request->verifyCode[i] > '9') {
            response->ret = HSVC_WOTV_ERR_INVALID;
            WoTvCopy(response->message, sizeof(response->message),
                     "verifyCode must be 6 digits");
            return response->ret;
        }
    }
    ret = WoTvCalibrateTime(response->message, sizeof(response->message));
    if (ret != HSVC_WOTV_OK) {
        response->ret = ret;
        return ret;
    }
    now = WoTvNetworkNow();
    response->networkTime = now;
    for (i = 0; i < WOTV_VERIFY_CACHE_LIMIT; ++i) {
        WoTvVerifyCacheEntry *candidate = &g_wotvVerifyCache[i];
        if (candidate->used &&
            strcmp(candidate->mobile, mobile) == 0) {
            entry = candidate;
            break;
        }
    }
    if (entry == NULL) {
        response->ret = HSVC_WOTV_ERR_MISMATCH;
        WoTvCopy(response->message, sizeof(response->message),
                 "verification code not found");
        return response->ret;
    }
    response->codeExpiresAt = entry->expiresAt;
    if (now >= entry->expiresAt) {
        memset(entry, 0, sizeof(*entry));
        response->ret = HSVC_WOTV_ERR_EXPIRED;
        WoTvCopy(response->message, sizeof(response->message),
                 "verification code expired");
        return response->ret;
    }
    entry->lastUsed = now;
    for (i = 0; i < 6; ++i) {
        difference |= (unsigned char)(entry->code[i] ^ request->verifyCode[i]);
    }
    if (difference != 0) {
        response->ret = HSVC_WOTV_ERR_MISMATCH;
        WoTvCopy(response->message, sizeof(response->message),
                 "verification code mismatch");
        return response->ret;
    }
    memset(entry, 0, sizeof(*entry));
    WoTvCopy(g_wotvBoundMobile, sizeof(g_wotvBoundMobile), mobile);
    memset(g_wotvPendingMobile, 0, sizeof(g_wotvPendingMobile));
    response->ret = HSVC_WOTV_OK;
    response->verified = 1;
    WoTvCopy(response->message, sizeof(response->message),
             "verification succeeded");
    return response->ret;
}

static void WoTvJsonFirstArrayText(const cJSON *object, const char *name,
                                   char *output, size_t outputSize)
{
    const cJSON *array = cJSON_GetObjectItemCaseSensitive(object, name);
    const cJSON *first = cJSON_IsArray(array) ? cJSON_GetArrayItem(array, 0) : NULL;
    if (cJSON_IsString(first)) WoTvCopy(output, outputSize, first->valuestring);
}

static void WoTvJsonFirstDetailCode(const cJSON *content, char *output,
                                    size_t outputSize)
{
    const cJSON *details;
    const cJSON *first;

    if (content == NULL || output == NULL || outputSize == 0) return;
    details = cJSON_GetObjectItemCaseSensitive(content, "mobVodDetails");
    first = cJSON_IsArray(details) ? cJSON_GetArrayItem(details, 0) : NULL;
    if (cJSON_IsObject(first)) {
        WoTvJsonText(first, "code", output, outputSize);
    }
}

static void WoTvJsonExtensionText(const cJSON *content, const char *key,
                                  char *output, size_t outputSize)
{
    const cJSON *fields = cJSON_GetObjectItemCaseSensitive(content,
                                                            "extensionFields");
    const cJSON *field;
    if (!cJSON_IsArray(fields)) return;
    cJSON_ArrayForEach(field, fields) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(field, "key");
        if (cJSON_IsString(name) && strcmp(name->valuestring, key) == 0) {
            WoTvJsonFirstArrayText(field, "values", output, outputSize);
            return;
        }
    }
}

static void WoTvJsonLongBrief(const cJSON *object, char *output,
                              size_t outputSize)
{
    static const char *const names[] = {
        "longBrief", "longDescription", "description", "introduce",
        "introduction", "summary", "brief", "desc"
    };
    size_t i;

    if (output == NULL || outputSize == 0) return;
    output[0] = '\0';
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        WoTvJsonText(object, names[i], output, outputSize);
        if (output[0] != '\0') return;
    }
}

static int WoTvIsSeriesContent(const cJSON *content,
                               HsvcWoTvCardType cardType)
{
    (void)content;
    return cardType == HSVC_WOTV_CARD_TV ||
        cardType == HSVC_WOTV_CARD_SHORT_DRAMA;
}

static void WoTvJsonTextAny(const cJSON *object, char *output,
                            size_t outputSize)
{
    static const char *const names[] = {"code", "id", "cid", "videoId"};
    size_t i;

    if (output == NULL || outputSize == 0) return;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        WoTvJsonText(object, names[i], output, outputSize);
        if (output[0] != '\0') return;
    }
}

static int WoTvHttpJsonRetry(CURL **curlPointer, const char *root,
                             const char *path, const char *payload,
                             unsigned int attempts, WoTvBuffer *body,
                             long *httpStatus, char *errorMessage,
                             size_t errorMessageSize)
{
    unsigned int attempt;
    int ret = HSVC_WOTV_ERR_NETWORK;

    if (curlPointer == NULL || root == NULL || path == NULL ||
        payload == NULL || body == NULL) {
        return HSVC_WOTV_ERR_INVALID;
    }
    for (attempt = 0; attempt < attempts; ++attempt) {
        CURL *curl = *curlPointer != NULL ? *curlPointer : WoTvCurlAcquire();
        if (curl == NULL) return HSVC_WOTV_ERR_NOMEM;
        *curlPointer = curl;
        ret = WoTvHttpJsonRoot(curl, root, path, payload, body, httpStatus,
                               errorMessage, errorMessageSize);
        if (ret == HSVC_WOTV_OK ||
            !WoTvRequestShouldRetry(ret, httpStatus != NULL ? *httpStatus : 0) ||
            attempt + 1 >= attempts) {
            return ret;
        }
        free(body->data);
        memset(body, 0, sizeof(*body));
        WoTvCurlDiscard(curl);
        *curlPointer = NULL;
    }
    return ret;
}

static int WoTvQueryContentPackageDetail(const HsvcWoTvCardReq *request,
                                         const char *superCid,
                                         cJSON **rootOutput,
                                         long *httpStatus,
                                         char *errorMessage,
                                         size_t errorMessageSize)
{
    unsigned int attempt;
    unsigned int attempts;

    if (rootOutput == NULL || request == NULL || superCid == NULL ||
        superCid[0] == '\0') {
        return HSVC_WOTV_ERR_INVALID;
    }
    *rootOutput = NULL;
    attempts = WoTvRetryAttempts(request->retryCount);
    if (httpStatus != NULL) *httpStatus = 0;

    for (attempt = 0; attempt < attempts; ++attempt) {
        char encryptedMobile[64];
        char timestamp[24];
        char nonce[33];
        char sign[65];
        char *payload = NULL;
        cJSON *requestJson = NULL;
        WoTvSignParam params[5];
        WoTvBuffer body = {0};
        CURL *curl;
        int ret;

        ret = WoTvEncryptAesGcm(request->mobile, encryptedMobile,
                                sizeof(encryptedMobile));
        if (ret != HSVC_WOTV_OK) return ret;
        snprintf(timestamp, sizeof(timestamp), "%llu",
                 (unsigned long long)WoTvNetworkNow());
        ret = WoTvNonce(nonce);
        if (ret != HSVC_WOTV_OK) return ret;
        params[0] = (WoTvSignParam){"mobile", encryptedMobile};
        params[1] = (WoTvSignParam){"superCid", superCid};
        params[2] = (WoTvSignParam){"appid", WOTV_APP_NAME};
        params[3] = (WoTvSignParam){"timestamp", timestamp};
        params[4] = (WoTvSignParam){"nonce", nonce};
        ret = WoTvSign(params, sizeof(params) / sizeof(params[0]),
                       WOTV_USER_TOKEN, sign);
        if (ret != HSVC_WOTV_OK) return ret;

        requestJson = cJSON_CreateObject();
        if (requestJson == NULL ||
            cJSON_AddStringToObject(requestJson, "mobile", encryptedMobile) == NULL ||
            cJSON_AddStringToObject(requestJson, "superCid", superCid) == NULL ||
            cJSON_AddStringToObject(requestJson, "appid", WOTV_APP_NAME) == NULL ||
            cJSON_AddStringToObject(requestJson, "timestamp", timestamp) == NULL ||
            cJSON_AddStringToObject(requestJson, "nonce", nonce) == NULL ||
            cJSON_AddStringToObject(requestJson, "sign", sign) == NULL) {
            if (requestJson != NULL) cJSON_Delete(requestJson);
            return HSVC_WOTV_ERR_NOMEM;
        }
        payload = cJSON_PrintUnformatted(requestJson);
        cJSON_Delete(requestJson);
        curl = WoTvCurlAcquire();
        if (payload == NULL || curl == NULL) {
            cJSON_free(payload);
            return HSVC_WOTV_ERR_NOMEM;
        }
        ret = WoTvHttpJsonRoot(curl, WOTV_PROD_ROOT, WOTV_CARD_DETAIL_PATH,
                               payload, &body, httpStatus, errorMessage,
                               errorMessageSize);
        cJSON_free(payload);
        if (ret == HSVC_WOTV_OK) {
            cJSON *root = WoTvParseJson(&body);
            const cJSON *status;
            if (root == NULL) {
                free(body.data);
                return HSVC_WOTV_ERR_JSON;
            }
            status = cJSON_GetObjectItemCaseSensitive(root, "status");
            if (!cJSON_IsString(status)) {
                cJSON_Delete(root);
                free(body.data);
                return HSVC_WOTV_ERR_JSON;
            }
            if (strcmp(status->valuestring, "0") != 0) {
                WoTvJsonText(root, "message", errorMessage, errorMessageSize);
                cJSON_Delete(root);
                free(body.data);
                return HSVC_WOTV_ERR_SERVER;
            }
            *rootOutput = root;
            free(body.data);
            return HSVC_WOTV_OK;
        }
        free(body.data);
        if (!WoTvRequestShouldRetry(ret, httpStatus != NULL ? *httpStatus : 0) ||
            attempt + 1 >= attempts) {
            return ret;
        }
        WoTvCurlDiscard(curl);
    }
    return HSVC_WOTV_ERR_NETWORK;
}

typedef struct {
    cJSON *details;
    uint32_t episodeCount;
    char superCid[128];
    char title[128];
} WoTvSeriesResolveInfo;

static int WoTvResolveSeriesItem(const HsvcWoTvCardReq *request,
                                 const cJSON *content,
                                 HsvcWoTvCardItem *item,
                                 cJSON **resolvedContent,
                                 WoTvSeriesResolveInfo *seriesInfo)
{
    char superCid[128] = {0};
    char seriesTitle[128] = {0};
    cJSON *root = NULL;
    const cJSON *data;
    const cJSON *package;
    const cJSON *details;
    const cJSON *episode = NULL;
    const cJSON *entry;
    uint32_t firstNumber = 0;
    uint32_t episodeCount = 0;
    uint32_t index = 0;
    int firstHasNumber = 0;
    long httpStatus = 0;
    int ret;

    if (resolvedContent != NULL) *resolvedContent = NULL;
    if (seriesInfo != NULL) memset(seriesInfo, 0, sizeof(*seriesInfo));
    WoTvJsonText(content, "code", superCid, sizeof(superCid));
    if (superCid[0] == '\0') {
        WoTvJsonText(content, "id", superCid, sizeof(superCid));
    }
    WoTvJsonExtensionText(content, "GseriesName", seriesTitle,
                          sizeof(seriesTitle));
    if (seriesTitle[0] == '\0') {
        WoTvJsonText(content, "name", seriesTitle, sizeof(seriesTitle));
    }
    if (seriesTitle[0] == '\0') {
        WoTvJsonText(content, "title", seriesTitle, sizeof(seriesTitle));
    }
    ret = WoTvQueryContentPackageDetail(request, superCid, &root,
                                        &httpStatus, item->playMessage,
                                        sizeof(item->playMessage));
    if (ret != HSVC_WOTV_OK) {
        WoTvCopy(item->superVideoId, sizeof(item->superVideoId), superCid);
        WoTvCopy(item->cid, sizeof(item->cid), superCid);
        return ret;
    }
    data = cJSON_GetObjectItemCaseSensitive(root, "data");
    package = cJSON_IsObject(data) ?
        cJSON_GetObjectItemCaseSensitive(data, "contentPackageDetail") : NULL;
    details = cJSON_IsObject(data) ?
        cJSON_GetObjectItemCaseSensitive(data, "mobVodDetails") : NULL;
    if (!cJSON_IsArray(details) && cJSON_IsObject(package)) {
        details = cJSON_GetObjectItemCaseSensitive(package, "mobVodDetails");
    }
    if (!cJSON_IsArray(details)) {
        cJSON_Delete(root);
        WoTvCopy(item->superVideoId, sizeof(item->superVideoId), superCid);
        WoTvCopy(item->cid, sizeof(item->cid), superCid);
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 "4.7 response has no mobVodDetails");
        return HSVC_WOTV_ERR_JSON;
    }
    if (cJSON_IsObject(data)) episodeCount = WoTvJsonUint(data, "total");
    if (episodeCount == 0 && cJSON_IsObject(data)) {
        episodeCount = WoTvJsonUint(data, "vodNum");
    }
    if (episodeCount == 0 && cJSON_IsObject(package)) {
        episodeCount = WoTvJsonUint(package, "total");
    }
    if (episodeCount == 0 && cJSON_IsObject(package)) {
        episodeCount = WoTvJsonUint(package, "vodNum");
    }
    if (episodeCount == 0 && cJSON_IsObject(data)) {
        episodeCount = WoTvJsonUint(data, "episodeCount");
    }
    if (episodeCount == 0 && cJSON_IsObject(package)) {
        episodeCount = WoTvJsonUint(package, "episodeCount");
    }
    cJSON_ArrayForEach(entry, details) {
        uint32_t number;
        int hasNumber;
        if (!cJSON_IsObject(entry)) continue;
        hasNumber = WoTvJsonUintValue(entry, "episodeNumber", &number);
        if (episode == NULL || (hasNumber &&
            (!firstHasNumber || number < firstNumber))) {
            episode = entry;
            firstHasNumber = hasNumber;
            if (hasNumber) firstNumber = number;
        }
        ++index;
    }
    if (episode == NULL) {
        cJSON_Delete(root);
        WoTvCopy(item->superVideoId, sizeof(item->superVideoId), superCid);
        WoTvCopy(item->cid, sizeof(item->cid), superCid);
        WoTvCopy(item->playMessage, sizeof(item->playMessage),
                 "4.7 response has no episode");
        return HSVC_WOTV_ERR_JSON;
    }
    if (episodeCount == 0) episodeCount = index;
    WoTvJsonTextAny(episode, item->cid, sizeof(item->cid));
    WoTvCopy(item->code, sizeof(item->code), item->cid);
    WoTvCopy(item->superVideoId, sizeof(item->superVideoId), superCid);
    WoTvCopy(item->title, sizeof(item->title), seriesTitle);
    item->episodeNumber = firstHasNumber ? firstNumber : 0;
    item->episodeCount = episodeCount;
    if (resolvedContent != NULL) {
        cJSON *merged = cJSON_Duplicate(content, 1);
        const cJSON *child;
        if (merged == NULL) {
            cJSON_Delete(root);
            return HSVC_WOTV_ERR_NOMEM;
        }
        for (child = episode->child; child != NULL; child = child->next) {
            cJSON *copy;
            if (child->string == NULL) continue;
            copy = cJSON_Duplicate(child, 1);
            if (copy == NULL) {
                cJSON_Delete(merged);
                cJSON_Delete(root);
                return HSVC_WOTV_ERR_NOMEM;
            }
            cJSON_DeleteItemFromObjectCaseSensitive(merged, child->string);
            cJSON_AddItemToObject(merged, child->string, copy);
        }
        cJSON_DeleteItemFromObjectCaseSensitive(merged, "episodeCount");
        cJSON_AddNumberToObject(merged, "episodeCount", episodeCount);
        cJSON_DeleteItemFromObjectCaseSensitive(merged, "collectionId");
        cJSON_AddStringToObject(merged, "collectionId", superCid);
        *resolvedContent = merged;
    }
    if (seriesInfo != NULL) {
        seriesInfo->details = cJSON_Duplicate(details, 1);
        if (seriesInfo->details == NULL) {
            if (resolvedContent != NULL && *resolvedContent != NULL) {
                cJSON_Delete(*resolvedContent);
                *resolvedContent = NULL;
            }
            cJSON_Delete(root);
            return HSVC_WOTV_ERR_NOMEM;
        }
        seriesInfo->episodeCount = episodeCount;
        WoTvCopy(seriesInfo->superCid, sizeof(seriesInfo->superCid), superCid);
        WoTvCopy(seriesInfo->title, sizeof(seriesInfo->title), seriesTitle);
    }
    cJSON_Delete(root);
    return item->cid[0] == '\0' ? HSVC_WOTV_ERR_JSON : HSVC_WOTV_OK;
}

int WoTvQueryCard(const HsvcWoTvCardReq *request, HsvcWoTvCardResp *response)
{
    HsvcWoTvCardReq effectiveRequest;
    char mobile[24];
    char encryptedMobile[64];
    char timestamp[24];
    char nonce[33];
    char sign[65];
    char count[16];
    char offset[16];
    const char *cardId;
    WoTvSignParam params[7];
    cJSON *requestJson = NULL;
    cJSON *root = NULL;
    const cJSON *data;
    const cJSON *videos;
    const cJSON *video;
    char *payload = NULL;
    WoTvBuffer body = {0};
    CURL *curl;
    uint32_t index = 0;
    uint32_t sourceIndex = 0;
    uint64_t queryStarted;
    uint64_t resolveStarted;
    uint64_t contentHash;
    uint64_t rawContentHash = 1469598103934665603ULL;
    const cJSON *cacheContents[HSVC_WOTV_MAX_CARD_ITEMS] = {0};
    cJSON *ownedCacheContents[HSVC_WOTV_MAX_CARD_ITEMS] = {0};
    WoTvSeriesResolveInfo *seriesInfo = NULL;
    uint32_t cacheIndex;
    WoTvCardCacheEntry *cachedEntry;
    int cacheWasPopulated;
    int cacheChanged;
    int detailFailure = 0;
    int detailFailureRet = HSVC_WOTV_ERR_JSON;
    unsigned int attempts;
    int ret;

    memset(response, 0, sizeof(*response));
    g_wotvDebugLog = request != NULL && request->debug != 0;
    if (request == NULL || request->cardType < HSVC_WOTV_CARD_MOVIE ||
        request->cardType > HSVC_WOTV_CARD_SHORT_DRAMA ||
        !WoTvHasTerminator(request->mobile, sizeof(request->mobile)) ||
        request->count > HSVC_WOTV_MAX_CARD_ITEMS ||
        (request->resolvePlayUrl != HSVC_WOTV_CARD_CONTENT_ONLY &&
         request->resolvePlayUrl != HSVC_WOTV_CARD_RESOLVE_PLAY_URL) ||
        (request->refresh != 0 && request->refresh != 1)) {
        response->ret = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(response->message, sizeof(response->message),
                 "invalid card request");
        return response->ret;
    }
    /* An empty mobile is allowed only when a previous SMS verification
     * established the process-local bound mobile. */
    if (request->mobile[0] == '\0' && g_wotvBoundMobile[0] == '\0') {
        response->ret = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(response->message, sizeof(response->message),
                 "mobile is not bound; verify SMS or provide mobile");
        return response->ret;
    }
    effectiveRequest = *request;
    if (effectiveRequest.count == 0) {
        effectiveRequest.count = HSVC_WOTV_MAX_CARD_ITEMS;
    }
    if (WoTvResolveMobile(request->mobile, mobile, sizeof(mobile), 0) !=
        HSVC_WOTV_OK) {
        response->ret = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(response->message, sizeof(response->message),
                 "mobile is not bound");
        return response->ret;
    }
    WoTvCopy(effectiveRequest.mobile, sizeof(effectiveRequest.mobile), mobile);
    request = &effectiveRequest;
    ret = WoTvCalibrateTime(response->message, sizeof(response->message));
    if (ret != HSVC_WOTV_OK) goto done;
    if (!request->refresh && WoTvCardCacheLoad(request, response)) {
        if (request->resolvePlayUrl) {
            resolveStarted = WoTvMonotonicMs();
            WoTvResolveCardPlayUrlsSequential(request, response);
            response->resolveElapsedMs = WoTvElapsedMs(resolveStarted);
        }
        return response->ret;
    }
    /* A series entry keeps the complete 4.7 detail JSON until the whole
     * card has been processed.  Keep the fixed 50-entry bookkeeping array
     * off the service task stack; the task stack is intentionally small. */
    seriesInfo = (WoTvSeriesResolveInfo *)calloc(
        HSVC_WOTV_MAX_CARD_ITEMS, sizeof(*seriesInfo));
    if (seriesInfo == NULL) {
        ret = HSVC_WOTV_ERR_NOMEM;
        goto done;
    }
    cardId = g_wotvCardIds[request->cardType];
    ret = WoTvEncryptAesGcm(request->mobile, encryptedMobile,
                            sizeof(encryptedMobile));
    if (ret != HSVC_WOTV_OK) goto done;
    snprintf(timestamp, sizeof(timestamp), "%llu",
             (unsigned long long)WoTvNetworkNow());
    snprintf(count, sizeof(count), "%u", request->count);
    snprintf(offset, sizeof(offset), "%u", request->offset);
    ret = WoTvNonce(nonce);
    if (ret != HSVC_WOTV_OK) goto done;
    params[0] = (WoTvSignParam){"mobile", encryptedMobile};
    params[1] = (WoTvSignParam){"cardId", cardId};
    params[2] = (WoTvSignParam){"offset", offset};
    params[3] = (WoTvSignParam){"count", count};
    params[4] = (WoTvSignParam){"appid", WOTV_APP_NAME};
    params[5] = (WoTvSignParam){"timestamp", timestamp};
    params[6] = (WoTvSignParam){"nonce", nonce};
    ret = WoTvSign(params, sizeof(params) / sizeof(params[0]),
                   WOTV_USER_TOKEN, sign);
    if (ret != HSVC_WOTV_OK) goto done;
    requestJson = cJSON_CreateObject();
    if (requestJson == NULL ||
        cJSON_AddStringToObject(requestJson, "mobile", encryptedMobile) == NULL ||
        cJSON_AddStringToObject(requestJson, "cardId", cardId) == NULL ||
        cJSON_AddStringToObject(requestJson, "offset", offset) == NULL ||
        cJSON_AddStringToObject(requestJson, "count", count) == NULL ||
        cJSON_AddStringToObject(requestJson, "appid", WOTV_APP_NAME) == NULL ||
        cJSON_AddStringToObject(requestJson, "timestamp", timestamp) == NULL ||
        cJSON_AddStringToObject(requestJson, "nonce", nonce) == NULL ||
        cJSON_AddStringToObject(requestJson, "sign", sign) == NULL) {
        ret = HSVC_WOTV_ERR_NOMEM;
        goto done;
    }
    payload = cJSON_PrintUnformatted(requestJson);
    curl = WoTvCurlAcquire();
    if (payload == NULL || curl == NULL) {
        ret = HSVC_WOTV_ERR_NOMEM;
        goto done;
    }
    if (g_wotvDebugLog) {
        printf("[wotv][card] request url=%s%s\n", WOTV_PROD_ROOT,
               WOTV_CARD_PATH);
        printf("[wotv][card] sign params=");
    }
    {
        size_t paramIndex;
        int firstParam = 1;
        for (paramIndex = 0;
             paramIndex < sizeof(params) / sizeof(params[0]);
             ++paramIndex) {
            if (params[paramIndex].value == NULL ||
                params[paramIndex].value[0] == '\0') {
                continue;
            }
            if (g_wotvDebugLog) {
                printf("%s%s=%s", firstParam ? "" : "&",
                       params[paramIndex].key, params[paramIndex].value);
            }
            firstParam = 0;
        }
    }
    if (g_wotvDebugLog) {
        printf("\n[wotv][card] request body=%s\n", payload);
    }
    queryStarted = WoTvMonotonicMs();
    attempts = WoTvRetryAttempts(request->retryCount);
    ret = WoTvHttpJsonRetry(&curl, WOTV_PROD_ROOT, WOTV_CARD_PATH, payload,
                            attempts, &body, &response->httpStatus,
                            response->message, sizeof(response->message));
    response->queryElapsedMs = WoTvElapsedMs(queryStarted);
    if (ret != HSVC_WOTV_OK) goto done;
    root = WoTvParseJson(&body);
    if (root == NULL) {
        ret = HSVC_WOTV_ERR_JSON;
        goto done;
    }
    WoTvJsonText(root, "status", response->status, sizeof(response->status));
    WoTvJsonText(root, "message", response->message, sizeof(response->message));
    ret = WoTvServerResult(response->status);
    if (ret != HSVC_WOTV_OK) goto done;
    data = cJSON_GetObjectItemCaseSensitive(root, "data");
    videos = cJSON_IsObject(data) ?
        cJSON_GetObjectItemCaseSensitive(data, "vc") : NULL;
    if (!cJSON_IsArray(videos)) {
        ret = HSVC_WOTV_ERR_JSON;
        goto done;
    }
    response->total = WoTvJsonUint(data, "total");
    response->offset = WoTvJsonUint(data, "offset");
    cJSON_ArrayForEach(video, videos) {
        const cJSON *content;
        const cJSON *resolvedContent;
        const cJSON *picture;
        char id[128] = {0};
        char subsetId[128] = {0};
        cJSON *mergedContent = NULL;
        HsvcWoTvCardItem *item;
        int isSeries;
        int seriesRet;
        if (index >= HSVC_WOTV_MAX_CARD_ITEMS) {
            if (g_wotvDebugLog) {
                printf("[wotv][card] skip sourceIndex=%u reason=item limit=%u\n",
                       sourceIndex, HSVC_WOTV_MAX_CARD_ITEMS);
            }
            break;
        }
        if (!cJSON_IsObject(video)) {
            if (g_wotvDebugLog) {
                printf("[wotv][card] skip sourceIndex=%u reason=video is not an object\n",
                       sourceIndex);
            }
            sourceIndex++;
            continue;
        }
        content = cJSON_GetObjectItemCaseSensitive(video, "woContent");
        if (!cJSON_IsObject(content)) {
            if (g_wotvDebugLog) {
                printf("[wotv][card] skip sourceIndex=%u reason=woContent missing or not an object\n",
                       sourceIndex);
            }
            sourceIndex++;
            continue;
        }
        item = &response->items[index];
        isSeries = WoTvIsSeriesContent(content, request->cardType);
        resolvedContent = content;
        if (isSeries) {
            seriesRet = WoTvResolveSeriesItem(request, content, item,
                                              &mergedContent,
                                              &seriesInfo[index]);
            if (seriesRet != HSVC_WOTV_OK) {
                if (!detailFailure) {
                    detailFailure = 1;
                    detailFailureRet = seriesRet;
                }
                if (g_wotvDebugLog) {
                    printf("[wotv][card] skip sourceIndex=%u reason=4.7 detail failed ret=%d parentCid=%s message=%s\n",
                           sourceIndex, seriesRet,
                           item->superVideoId[0] != '\0' ? item->superVideoId :
                           item->cid,
                           item->playMessage[0] != '\0' ? item->playMessage :
                           "unknown");
                }
                ++sourceIndex;
                if (response->message[0] == '\0') {
                    snprintf(response->message, sizeof(response->message),
                             "4.7 detail unavailable for card item");
                }
                continue;
            }
            if (mergedContent != NULL) resolvedContent = mergedContent;
        }
        WoTvJsonText(resolvedContent, "id", id, sizeof(id));
        WoTvJsonText(resolvedContent, "code", item->code, sizeof(item->code));
        WoTvJsonText(resolvedContent, "videoType", item->videoType,
                     sizeof(item->videoType));
        if (isSeries) {
            if (item->cid[0] == '\0') {
                WoTvCopy(item->cid, sizeof(item->cid),
                         item->code[0] != '\0' ? item->code : id);
            }
        } else if (strcmp(item->videoType, "3") == 0 && id[0] != '\0') {
            /* Prefer the explicit first episode code when present. */
            WoTvJsonFirstDetailCode(resolvedContent, subsetId, sizeof(subsetId));
            WoTvCopy(item->cid, sizeof(item->cid),
                     subsetId[0] != '\0' ? subsetId : id);
            if (subsetId[0] != '\0') {
                WoTvCopy(item->superVideoId, sizeof(item->superVideoId), id);
            } else if (item->code[0] != '\0' && strcmp(item->code, id) != 0) {
                WoTvCopy(item->superVideoId, sizeof(item->superVideoId),
                         item->code);
            }
        } else {
            WoTvCopy(item->cid, sizeof(item->cid),
                     item->code[0] != '\0' ? item->code : id);
            if (item->code[0] != '\0' && id[0] != '\0' &&
                strcmp(item->code, id) != 0) {
                WoTvCopy(item->superVideoId, sizeof(item->superVideoId), id);
            }
        }
        WoTvJsonText(resolvedContent, "programType", item->programType,
                     sizeof(item->programType));
        if (!isSeries) {
            WoTvJsonText(resolvedContent, "name", item->title,
                         sizeof(item->title));
        }
        WoTvJsonLongBrief(resolvedContent, item->brief, sizeof(item->brief));
        WoTvCopy(item->subtitle, sizeof(item->subtitle), item->brief);
        picture = cJSON_GetObjectItemCaseSensitive(resolvedContent, "picture");
        if (cJSON_IsObject(picture)) {
            WoTvJsonFirstArrayText(picture, "stills", item->stills,
                                   sizeof(item->stills));
            WoTvJsonFirstArrayText(picture, "posters", item->posters,
                                   sizeof(item->posters));
        }
        WoTvJsonExtensionText(resolvedContent, "Corner", item->corner,
                              sizeof(item->corner));
        WoTvJsonExtensionText(resolvedContent, "MReleaseYear", item->releaseYear,
                              sizeof(item->releaseYear));
        WoTvJsonExtensionText(resolvedContent, "ContentProvider",
                              item->contentProvider,
                              sizeof(item->contentProvider));
        /* Keep the source content for the cache commit below.  This makes a
         * failed 4.7 lookup leave the previous media cache untouched. */
        {
            char *serializedContent = cJSON_PrintUnformatted(resolvedContent);
            if (serializedContent != NULL) {
                rawContentHash = WoTvHashString(rawContentHash,
                                                serializedContent);
                cJSON_free(serializedContent);
            }
        }
        cacheContents[index] = resolvedContent;
        ownedCacheContents[index] = mergedContent;
        ++index;
        ++sourceIndex;
    }
    response->itemCount = index;
    response->networkTime = WoTvNetworkNow();
    if (detailFailure) {
        ret = detailFailureRet;
        goto done;
    }
    /* Commit all episode mappings as one card-level operation. */
    for (cacheIndex = 0; cacheIndex < response->itemCount; ++cacheIndex) {
        if (seriesInfo[cacheIndex].details == NULL) continue;
        ret = WoTvSeriesCacheStore(
            cardId, seriesInfo[cacheIndex].superCid, request->mobile,
            seriesInfo[cacheIndex].details, seriesInfo[cacheIndex].episodeCount,
            seriesInfo[cacheIndex].title);
        if (ret != HSVC_WOTV_OK) {
            WoTvCopy(response->message, sizeof(response->message),
                     "4.7 episode cache store failed");
            goto done;
        }
    }
    /* Commit media metadata only after every series detail lookup succeeded. */
    for (cacheIndex = 0; cacheIndex < response->itemCount; ++cacheIndex) {
        HsvcWoTvCardItem *item = &response->items[cacheIndex];
        WoTvMediaCacheStoreJson(cardId, item->cid,
                                cacheContents[cacheIndex]);
        WoTvMediaCachePrepare(request->mobile, cardId,
                              request->resolvePlayUrl, item);
    }
    contentHash = WoTvCardResponseHash(request, response);
    contentHash = WoTvHashBytes(contentHash, &rawContentHash,
                                sizeof(rawContentHash));
    cachedEntry = WoTvCardCacheFindEntry(request);
    cacheWasPopulated = cachedEntry != NULL && cachedEntry->contentHash != 0;
    cacheChanged = WoTvCardCacheStore(request, response, contentHash);
    if (cacheChanged && cacheWasPopulated) {
        if (g_wotvCacheCheckStatus.running) {
            g_wotvCacheCheckStatus.changedCards++;
        }
        uint32_t itemIndex;
        WoTvMediaCacheInvalidatePlayUrls(cardId);
        for (itemIndex = 0; itemIndex < response->itemCount; ++itemIndex) {
            HsvcWoTvCardItem *item = &response->items[itemIndex];
            memset(item->playUrl, 0, sizeof(item->playUrl));
            memset(item->playStatus, 0, sizeof(item->playStatus));
            memset(item->playMessage, 0, sizeof(item->playMessage));
            item->playRet = 0;
            item->playFromCache = 0;
            item->playUrlFetchedAt = 0;
            item->playUrlExpiresAt = 0;
        }
    }
    if (request->resolvePlayUrl) {
        resolveStarted = WoTvMonotonicMs();
        WoTvResolveCardPlayUrlsSequential(request, response);
        response->resolveElapsedMs = WoTvElapsedMs(resolveStarted);
    }
    if (cacheChanged && cacheWasPopulated) {
        WoTvPublishCardUpdated(request->cardType, response->itemCount);
    }

done:
    response->ret = ret;
    for (cacheIndex = 0; cacheIndex < HSVC_WOTV_MAX_CARD_ITEMS; ++cacheIndex) {
        if (ownedCacheContents[cacheIndex] != NULL) {
            cJSON_Delete(ownedCacheContents[cacheIndex]);
            ownedCacheContents[cacheIndex] = NULL;
        }
        if (seriesInfo != NULL && seriesInfo[cacheIndex].details != NULL) {
            cJSON_Delete(seriesInfo[cacheIndex].details);
            seriesInfo[cacheIndex].details = NULL;
        }
    }
    if (root != NULL) cJSON_Delete(root);
    if (requestJson != NULL) cJSON_Delete(requestJson);
    if (payload != NULL) cJSON_free(payload);
    free(body.data);
    free(seriesInfo);
    return ret;
}

int WoTvPlayAuth(const HsvcWoTvPlayReq *request, HsvcWoTvPlayResp *response)
{
    HsvcWoTvPlayReq effectiveRequest;
    char resolvedUid[24];
    CURL *curl;
    unsigned int attempt;
    uint32_t duration;
    char *rawUrlJson = NULL;
    int cacheable;
    int ret;
    unsigned int attempts;

    g_wotvDebugLog = request != NULL && request->debug != 0;
    if (request == NULL || response == NULL ||
        (request != NULL &&
         (!WoTvHasTerminator(request->videoId, sizeof(request->videoId)) ||
          !WoTvHasTerminator(request->superVideoId,
                             sizeof(request->superVideoId)) ||
          !WoTvHasTerminator(request->cid, sizeof(request->cid)) ||
          !WoTvHasTerminator(request->videoType,
                             sizeof(request->videoType)) ||
          !WoTvHasTerminator(request->superCid,
                             sizeof(request->superCid)) ||
          !WoTvHasTerminator(request->tid, sizeof(request->tid)) ||
          !WoTvHasTerminator(request->uid, sizeof(request->uid)) ||
          !WoTvHasTerminator(request->start, sizeof(request->start)) ||
          !WoTvHasTerminator(request->end, sizeof(request->end))))) {
        if (response != NULL) {
            memset(response, 0, sizeof(*response));
            response->ret = HSVC_WOTV_ERR_INVALID;
            WoTvCopy(response->message, sizeof(response->message),
                     "invalid MD5 play request");
        }
        return HSVC_WOTV_ERR_INVALID;
    }
    effectiveRequest = *request;
    if (effectiveRequest.cid[0] == '\0') {
        WoTvCopy(effectiveRequest.cid, sizeof(effectiveRequest.cid),
                 effectiveRequest.videoId);
    }
    if (effectiveRequest.videoId[0] == '\0') {
        WoTvCopy(effectiveRequest.videoId, sizeof(effectiveRequest.videoId),
                 effectiveRequest.cid);
    }
    WoTvMediaCacheApplyPlayContext(&effectiveRequest);
    if (effectiveRequest.videoType[0] == '\0') {
        WoTvCopy(effectiveRequest.videoType,
                 sizeof(effectiveRequest.videoType), "01");
    }
    if (effectiveRequest.superVideoId[0] == '\0') {
        WoTvCopy(effectiveRequest.superVideoId,
                 sizeof(effectiveRequest.superVideoId),
                 effectiveRequest.superCid);
    }
    if (effectiveRequest.superCid[0] == '\0') {
        WoTvCopy(effectiveRequest.superCid,
                 sizeof(effectiveRequest.superCid),
                 effectiveRequest.superVideoId);
    }
    if (effectiveRequest.uid[0] == '\0') {
        if (WoTvResolveMobile(NULL, resolvedUid, sizeof(resolvedUid), 0) ==
            HSVC_WOTV_OK) {
            WoTvCopy(effectiveRequest.uid, sizeof(effectiveRequest.uid),
                     resolvedUid);
        }
    }
    if (effectiveRequest.uid[0] == '\0') {
        memset(response, 0, sizeof(*response));
        response->ret = HSVC_WOTV_ERR_INVALID;
        WoTvCopy(response->message, sizeof(response->message),
                 "mobile is not bound; provide uid");
        return response->ret;
    }
    if (effectiveRequest.episodeIndexSpecified != 0) {
        char episodeCid[128] = {0};
        int episodeRet;
        if (effectiveRequest.superCid[0] == '\0') {
            episodeRet = HSVC_WOTV_ERR_INVALID;
        } else if (effectiveRequest.tid[0] == '\0') {
            char matchedCardId[128] = {0};
            episodeRet = WoTvSeriesCacheResolveBySuperCid(
                effectiveRequest.superCid, effectiveRequest.uid,
                effectiveRequest.episodeIndex, matchedCardId,
                sizeof(matchedCardId), episodeCid, sizeof(episodeCid));
            if (episodeRet == HSVC_WOTV_OK) {
                WoTvCopy(effectiveRequest.tid, sizeof(effectiveRequest.tid),
                         matchedCardId);
            }
        } else {
            episodeRet = WoTvSeriesCacheResolve(
                effectiveRequest.tid, effectiveRequest.superCid,
                effectiveRequest.uid, effectiveRequest.episodeIndex,
                episodeCid, sizeof(episodeCid));
        }
        if (episodeRet != HSVC_WOTV_OK) {
            memset(response, 0, sizeof(*response));
            response->ret = HSVC_WOTV_ERR_INVALID;
            WoTvCopy(response->message, sizeof(response->message),
                     "episode index or series cache match is not available");
            return response->ret;
        }
        WoTvCopy(effectiveRequest.cid, sizeof(effectiveRequest.cid), episodeCid);
        WoTvCopy(effectiveRequest.videoId, sizeof(effectiveRequest.videoId),
                 episodeCid);
    }
    request = &effectiveRequest;
    duration = WoTvMediaCacheDuration(request->tid, request->cid);
    if (g_wotvDebugLog) {
        printf("[wotv][geturl] request params=cid=%s&videoType=%s&superCid=%s"
               "&tid=%s&uid=%s&start=%s&end=%s\n",
               request->cid, request->videoType, request->superCid,
               request->tid, request->uid, request->start, request->end);
    }
    cacheable = g_wotvTimeCalibrated &&
        WoTvHasTerminator(request->videoId, sizeof(request->videoId)) &&
        WoTvHasTerminator(request->superVideoId,
                          sizeof(request->superVideoId));
    if (cacheable && request->uid[0] != '\0' &&
        WoTvMediaCacheLoadPlayResponse(request->tid, request->cid,
                                       request->uid,
                                       duration, response)) {
        return response->ret;
    }
    attempts = WoTvRetryAttempts(request->retryCount);
    ret = HSVC_WOTV_ERR_NETWORK;
    for (attempt = 0; attempt < attempts; ++attempt) {
        free(rawUrlJson);
        rawUrlJson = NULL;
        curl = WoTvCurlAcquire();
        if (curl == NULL) {
            ret = HSVC_WOTV_ERR_NOMEM;
            response->ret = ret;
            WoTvCopy(response->message, sizeof(response->message),
                     "geturl curl init failed");
            break;
        }
        ret = WoTvPlayMd5LegacyWithCurl(request, response, curl,
                                        &rawUrlJson);
        if (!WoTvRequestShouldRetry(ret, response->httpStatus) ||
            attempt + 1 >= attempts) {
            break;
        }
        WoTvCurlDiscard(curl);
    }
    response->ret = ret;
    if (ret == HSVC_WOTV_OK) {
        WoTvMediaCacheStorePlayResponse(request->tid, request->cid,
                                        request->uid,
                                        response, rawUrlJson);
    }
    free(rawUrlJson);
    return ret;
}

int WoTvPlayMd5(const HsvcWoTvPlayReq *request, HsvcWoTvPlayResp *response)
{
    return WoTvPlayAuth(request, response);
}
