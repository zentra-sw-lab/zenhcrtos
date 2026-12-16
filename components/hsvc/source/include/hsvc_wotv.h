#ifndef __HSVC_WOTV_H__
#define __HSVC_WOTV_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_WOTV_SERVICE_NAME "hsvc_wotv"
#define HSVC_WOTV_SERVICE HSVC_WOTV_SERVICE_NAME

#define HSVC_WOTV_MAX_CARD_ITEMS 50
#define HSVC_WOTV_MAX_PLAY_URLS 4
#define HSVC_WOTV_DEFAULT_RETRY_COUNT 3
#define HSVC_WOTV_MAX_RETRY_COUNT 10

#define HSVC_WOTV_CARD_CONTENT_ONLY 0
#define HSVC_WOTV_CARD_RESOLVE_PLAY_URL 1

typedef enum {
    HSVC_WOTV_MSG_SEND_SMS = 0,
    HSVC_WOTV_MSG_QUERY_CARD,
    HSVC_WOTV_MSG_PLAY_MD5,
    HSVC_WOTV_MSG_VERIFY_SMS,
    HSVC_WOTV_MSG_SET_CACHE_CHECK_INTERVAL,
    /* Internal message sent by the periodic cache checker. */
    HSVC_WOTV_MSG_CACHE_CHECK,
} HsvcWoTvMsgId;

#define HSVC_WOTV_MSG_PLAY_AUTH HSVC_WOTV_MSG_PLAY_MD5

typedef enum {
    HSVC_WOTV_CARD_MOVIE = 0,
    HSVC_WOTV_CARD_TV,
    HSVC_WOTV_CARD_SHORT_VIDEO,
    HSVC_WOTV_CARD_SHORT_DRAMA,
} HsvcWoTvCardType;

typedef enum {
    HSVC_WOTV_NOTIFY_CARD_UPDATED = 0,
} HsvcWoTvNotifyType;

/* Payload published on TOPIC_HSVC_WOTV_NOTIFY when cached content changes. */
typedef struct {
    HsvcWoTvNotifyType notifyType;
    HsvcWoTvCardType cardType;
    uint32_t generation;
    uint32_t changedCount;
    uint64_t networkTime;
} HsvcWoTvNotifyTopic;

typedef struct {
    /* Cache check interval in seconds, in the inclusive range 1..604800. */
    uint32_t intervalSeconds;
} HsvcWoTvCacheCheckConfigReq;

typedef struct {
    int ret;
    uint32_t intervalSeconds;
} HsvcWoTvCacheCheckConfigResp;

typedef enum {
    HSVC_WOTV_OK = 0,
    HSVC_WOTV_ERR_INVALID = -22,
    HSVC_WOTV_ERR_NOMEM = -12,
    HSVC_WOTV_ERR_NETWORK = -1001,
    HSVC_WOTV_ERR_JSON = -1002,
    HSVC_WOTV_ERR_CRYPTO = -1003,
    HSVC_WOTV_ERR_SERVER = -1004,
    HSVC_WOTV_ERR_OVERFLOW = -1005,
    HSVC_WOTV_ERR_TIME = -1006,
    HSVC_WOTV_ERR_EXPIRED = -1007,
    HSVC_WOTV_ERR_MISMATCH = -1008,
} HsvcWoTvResult;

typedef struct {
    char mobile[24];
    /* Set to 1 to use verifyCode; 0 means generate a random code. */
    uint32_t verifyCodeSpecified;
    /* Numeric value in the inclusive range 0..999999, formatted as 6 digits. */
    uint32_t verifyCode;
} HsvcWoTvSmsReq;

typedef struct {
    int ret;
    long httpStatus;
    uint32_t elapsedMs;
    uint64_t codeIssuedAt;
    uint64_t codeExpiresAt;
    char status[16];
    char message[256];
} HsvcWoTvSmsResp;

typedef struct {
    char mobile[24];
    char verifyCode[16];
} HsvcWoTvVerifyReq;

typedef struct {
    int ret;
    int verified;
    uint32_t elapsedMs;
    uint64_t networkTime;
    uint64_t codeExpiresAt;
    char message[256];
} HsvcWoTvVerifyResp;

typedef struct {
    HsvcWoTvCardType cardType;
    char mobile[24];
    char platform[16];
    uint32_t count;
    uint32_t offset;
    int resolvePlayUrl;
    int refresh;
    /* 0 uses HSVC_WOTV_DEFAULT_RETRY_COUNT; otherwise total attempts. */
    uint32_t retryCount;
    int debug;
} HsvcWoTvCardReq;

typedef struct {
    int playRet;
    int playFromCache;
    uint64_t playUrlFetchedAt;
    uint64_t playUrlExpiresAt;
    char playStatus[16];
    char playMessage[256];
    char cid[128];
    char superVideoId[128];
    char code[128];
    char videoType[32];
    char programType[64];
    char title[128];
    char brief[1024];
    char subtitle[256];
    char corner[64];
    char releaseYear[32];
    char contentProvider[256];
    char stills[1024];
    char posters[1024];
    char playUrl[4096];
    uint32_t episodeNumber;
    uint32_t episodeCount;
} HsvcWoTvCardItem;

typedef struct {
    int ret;
    int cardFromCache;
    long httpStatus;
    uint32_t elapsedMs;
    uint32_t queryElapsedMs;
    uint32_t resolveElapsedMs;
    uint32_t resolveConcurrency;
    uint64_t networkTime;
    char status[16];
    char message[256];
    uint32_t total;
    uint32_t offset;
    uint32_t itemCount;
    uint32_t playResolvedCount;
    HsvcWoTvCardItem items[HSVC_WOTV_MAX_CARD_ITEMS];
} HsvcWoTvCardResp;

typedef struct {
    char videoId[128];
    char superVideoId[128];
    /* Deprecated old-protocol fields retained for source compatibility. */
    char cid[128];
    char videoType[16];
    char superCid[128];
    char tid[128];
    char uid[64];
    char start[32];
    char end[32];
    /* 0 uses HSVC_WOTV_DEFAULT_RETRY_COUNT; otherwise total attempts. */
    uint32_t retryCount;
    /* For series playback, select an episode by zero-based index. */
    uint32_t episodeIndexSpecified;
    uint32_t episodeIndex;
    int debug;
} HsvcWoTvPlayReq;

typedef struct {
    char playUrl[4096];
    char bitrate[32];
    char cp[128];
    char freeFlag[16];
} HsvcWoTvPlayUrl;

typedef struct {
    int ret;
    int fromCache;
    long httpStatus;
    uint32_t elapsedMs;
    uint64_t fetchedAt;
    uint64_t expiresAt;
    char status[16];
    char message[256];
    char playUrl[4096];
    uint64_t expireTime;
    /* Deprecated old-protocol fields retained for source compatibility. */
    char sourceType[16];
    uint32_t urlCount;
    HsvcWoTvPlayUrl urls[HSVC_WOTV_MAX_PLAY_URLS];
} HsvcWoTvPlayResp;

#ifdef __cplusplus
}
#endif

#endif
