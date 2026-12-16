#include "hsvc_com.h"
#include "hsvc_wotv.h"
#include "wotv_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__HCRTOS__) || defined(CONFIG_LIB_CONSOLE)
#include <kernel/lib/console.h>

#define WOTV_TEST_VIDEO_ID "883603c1982c4f9492ef0ba325a8f13b"

static int WoTvTestSend(int msgId, void *data, uint32_t size);
static Consumer g_wotvTestConsumer;
static int g_wotvTestSubscribed;

static const char *WoTvTestCardName(HsvcWoTvCardType cardType)
{
    switch (cardType) {
    case HSVC_WOTV_CARD_MOVIE: return "movie";
    case HSVC_WOTV_CARD_TV: return "tv";
    case HSVC_WOTV_CARD_SHORT_VIDEO: return "short-video";
    case HSVC_WOTV_CARD_SHORT_DRAMA: return "short-drama";
    default: return "unknown";
    }
}

static void WoTvTestNotifyCallback(Consumer *consumer, const Topic *topic,
                                   const Request *request)
{
    const HsvcWoTvNotifyTopic *notify;
    (void)consumer;
    (void)topic;
    if (request == NULL || request->data == NULL ||
        request->len != sizeof(HsvcWoTvNotifyTopic)) {
        printf("[wotv][cache] invalid refresh notification len=%u\n",
               request != NULL ? (unsigned)request->len : 0U);
        return;
    }
    notify = (const HsvcWoTvNotifyTopic *)request->data;
    printf("[wotv][cache] refresh notify type=%d card=%s items=%u generation=%u networkTime=%llu\n",
           notify->notifyType, WoTvTestCardName(notify->cardType),
           notify->changedCount, notify->generation,
           (unsigned long long)notify->networkTime);
}

static int WoTvTestSetSubscription(int enable)
{
    Topic topic = TOPIC_HSVC_WOTV_NOTIFY;
    int ret;

    if (enable) {
        if (g_wotvTestSubscribed) {
            printf("[wotv][cache] notification subscription already on\n");
            return 0;
        }
        memset(&g_wotvTestConsumer, 0, sizeof(g_wotvTestConsumer));
        g_wotvTestConsumer.identity.serviceId = INVALID_INDEX;
        g_wotvTestConsumer.identity.featureId = INVALID_INDEX;
        g_wotvTestConsumer.identity.queueId = NULL;
        g_wotvTestConsumer.Notify = WoTvTestNotifyCallback;
        ret = SAMGR_SubscribeTopic(&topic, &g_wotvTestConsumer);
        if (ret != 0) {
            printf("[wotv][cache] notification subscribe failed: %d\n", ret);
            return ret;
        }
        g_wotvTestSubscribed = 1;
        printf("[wotv][cache] notification subscription on\n");
        return 0;
    }
    if (!g_wotvTestSubscribed) {
        printf("[wotv][cache] notification subscription already off\n");
        return 0;
    }
    (void)SAMGR_UnsubscribeTopic(&topic, &g_wotvTestConsumer);
    g_wotvTestSubscribed = 0;
    printf("[wotv][cache] notification subscription off\n");
    return 0;
}

static void WoTvTestUsage(void)
{
    printf("WoTv commands (all arguments are optional unless marked required):\n");
    printf("  wotv sms <mobile> [6-digit-code]\n");
    printf("    Send a specified code, or generate one when omitted.\n");
    printf("  wotv verify <6-digit-code> [mobile]\n");
    printf("    Verify the latest code for a mobile within 5 minutes.\n");
    printf("  wotv card [movie|tv|short-video|short-drama] [count] [offset] [mobile] [card-only|resolve] [refresh] [retry=N] [debug]\n");
    printf("    Query cooperation card content. Default: card-only.\n");
    printf("  wotv geturl episode <superCid> episodeIndex=N [uid=<mobile>] [retry=N] [debug]\n");
    printf("  wotv geturl <videoId> [superVideoId] [key=value ...] [debug]\n");
    printf("    Keys: cid, videoType, tid, superCid, uid, start, end, episodeIndex, retry, debug.\n");
    printf("    card: movie, tv, short-video, or short-drama (sets tid).\n");
    printf("    Defaults: recent card context, otherwise videoType=01, empty tid/superCid/start/end, bound uid.\n");
    printf("  wotv getallurl superCid=<series-parent-id> [uid=<mobile>] [retry=N] [debug]\n");
    printf("    Fetch all episode links and print titles as GseriesName 第N集.\n");
    printf("  wotv cache [interval=N|status|subscribe|unsubscribe]\n");
    printf("    Show cache statistics, checker status, set interval, or receive refresh notifications.\n");
    printf("Card IDs are fixed globally and cannot be changed by CMD.\n");
}

static int WoTvTestCache(int argc, char *argv[])
{
    if (argc > 1) {
        HsvcWoTvCacheCheckConfigReq *request;
        char *end = NULL;
        unsigned long value;

        if (argc == 2 && strcmp(argv[1], "status") == 0) {
            WoTvPrintCacheCheckStatus();
            return 0;
        }
        if (argc == 2 && strcmp(argv[1], "subscribe") == 0) {
            return WoTvTestSetSubscription(1);
        }
        if (argc == 2 && strcmp(argv[1], "unsubscribe") == 0) {
            return WoTvTestSetSubscription(0);
        }
        if (argc != 2 || strncmp(argv[1], "interval=", 9) != 0) {
            printf("[wotv][cache] usage: wotv cache [interval=N|status|subscribe|unsubscribe]\n");
            return -1;
        }
        value = strtoul(argv[1] + 9, &end, 10);
        if (end == argv[1] + 9 || *end != '\0' || value > UINT32_MAX) {
            printf("[wotv][cache] interval must be an integer in seconds\n");
            return -1;
        }
        request = (HsvcWoTvCacheCheckConfigReq *)calloc(1, sizeof(*request));
        if (request == NULL) return -1;
        request->intervalSeconds = (uint32_t)value;
        return WoTvTestSend(HSVC_WOTV_MSG_SET_CACHE_CHECK_INTERVAL,
                            request, sizeof(*request));
    }
    WoTvPrintCacheStats();
    return 0;
}

static int WoTvTestCardType(const char *value, HsvcWoTvCardType *type)
{
    if (value == NULL || strcmp(value, "movie") == 0) {
        *type = HSVC_WOTV_CARD_MOVIE;
    } else if (strcmp(value, "tv") == 0) {
        *type = HSVC_WOTV_CARD_TV;
    } else if (strcmp(value, "short-video") == 0) {
        *type = HSVC_WOTV_CARD_SHORT_VIDEO;
    } else if (strcmp(value, "short-drama") == 0) {
        *type = HSVC_WOTV_CARD_SHORT_DRAMA;
    } else {
        return -1;
    }
    return 0;
}

static const char *WoTvTestCardId(const char *value)
{
    if (value == NULL) return NULL;
    if (strcmp(value, "movie") == 0) return "catauto1111133335";
    if (strcmp(value, "tv") == 0) return "catauto1111133312";
    if (strcmp(value, "short-video") == 0) return "catauto1111133311";
    if (strcmp(value, "short-drama") == 0) return "catauto1111134284";
    return NULL;
}

static void WoTvTestResponse(const Request *request, const Response *response)
{
    uint32_t i;
    if (response == NULL) {
        printf("[wotv] no response\n");
        return;
    }
    if (response->len == 0) {
        printf("[wotv] service error=%d\n", (int)(intptr_t)response->data);
        return;
    }

    switch (request->msgId) {
    case HSVC_WOTV_MSG_SEND_SMS: {
        const HsvcWoTvSmsResp *result = (const HsvcWoTvSmsResp *)response->data;
        if (response->len != sizeof(*result)) break;
        printf("[wotv][sms] ret=%d http=%ld elapsed=%ums issued=%llu expires=%llu status=%s message=%s\n",
               result->ret, result->httpStatus, result->elapsedMs,
               (unsigned long long)result->codeIssuedAt,
               (unsigned long long)result->codeExpiresAt,
               result->status, result->message);
        return;
    }
    case HSVC_WOTV_MSG_VERIFY_SMS: {
        const HsvcWoTvVerifyResp *result =
            (const HsvcWoTvVerifyResp *)response->data;
        if (response->len != sizeof(*result)) break;
        printf("[wotv][verify] ret=%d verified=%d elapsed=%ums now=%llu expires=%llu message=%s\n",
               result->ret, result->verified, result->elapsedMs,
               (unsigned long long)result->networkTime,
               (unsigned long long)result->codeExpiresAt,
               result->message);
        return;
    }
    case HSVC_WOTV_MSG_SET_CACHE_CHECK_INTERVAL: {
        const HsvcWoTvCacheCheckConfigResp *result =
            (const HsvcWoTvCacheCheckConfigResp *)response->data;
        if (response->len != sizeof(*result)) break;
        printf("[wotv][cache] interval ret=%d seconds=%u\n",
               result->ret, result->intervalSeconds);
        return;
    }
    case HSVC_WOTV_MSG_QUERY_CARD: {
        const HsvcWoTvCardReq *cardRequest =
            request->data != NULL && request->len == sizeof(*cardRequest) ?
            (const HsvcWoTvCardReq *)request->data : NULL;
        int resolvePlayUrl = cardRequest != NULL &&
            cardRequest->resolvePlayUrl == HSVC_WOTV_CARD_RESOLVE_PLAY_URL;
        const HsvcWoTvCardResp *result = (const HsvcWoTvCardResp *)response->data;
        if (response->len != sizeof(*result)) break;
        int debug = cardRequest != NULL && cardRequest->debug != 0;
        printf("[wotv][card] ret=%d http=%ld cache=%s request=%u/%u total=%u items=%u resolved=%u elapsed=%ums\n",
               result->ret, result->httpStatus,
               result->cardFromCache ? "hit" : "miss",
               cardRequest != NULL ? cardRequest->offset : 0,
               cardRequest != NULL ? cardRequest->count : 0,
               result->total, result->itemCount, result->playResolvedCount,
               result->elapsedMs);
        if (result->ret != HSVC_WOTV_OK || debug) {
            printf("status=%s message=%s", result->status, result->message);
            if (debug) {
                printf(" responseOffset=%u query=%ums resolve=%ums concurrency=%u networkTime=%llu",
                       result->offset, result->queryElapsedMs,
                       result->resolveElapsedMs, result->resolveConcurrency,
                       (unsigned long long)result->networkTime);
            }
            printf("\n");
        }
        for (i = 0; i < result->itemCount; ++i) {
            const HsvcWoTvCardItem *item = &result->items[i];
            if (i != 0) {
                printf("\n\n--------------------------------------------------------------------------------\n\n");
            }
            printf("[CARD %u]\n", i);
            printf("superCid=%s\n", item->superVideoId);
            printf("cid=%s\n", item->cid);
            printf("episode=%u/%u\n", item->episodeNumber, item->episodeCount);
            printf("title=%s\n", item->title);
            printf("brief=%s\n", item->brief);
            printf("poster=%s\n", item->posters);
            printf("still=%s\n", item->stills);
            if (resolvePlayUrl) {
                printf("url=%s\n", item->playUrl[0] != '\0' ? item->playUrl : "<unavailable>");
                if (item->playRet != HSVC_WOTV_OK || debug) {
                    printf("  play status=%s message=%s", item->playStatus,
                           item->playMessage);
                    if (debug) {
                        printf(" fetched=%llu expires=%llu",
                               (unsigned long long)item->playUrlFetchedAt,
                               (unsigned long long)item->playUrlExpiresAt);
                    }
                    printf("\n");
                }
            }
            if (debug) WoTvPrintCardJson(item->cid);
        }
        return;
    }
    case HSVC_WOTV_MSG_PLAY_MD5: {
        const HsvcWoTvPlayResp *result = (const HsvcWoTvPlayResp *)response->data;
        if (response->len != sizeof(*result)) break;
        printf("[wotv][geturl] ret=%d http=%ld cache=%s elapsed=%ums\n",
               result->ret, result->httpStatus,
               result->fromCache ? "hit" : "miss",
               result->elapsedMs);
        const HsvcWoTvPlayReq *playRequest =
            request->data != NULL && request->len == sizeof(*playRequest) ?
            (const HsvcWoTvPlayReq *)request->data : NULL;
        if (playRequest != NULL && playRequest->episodeIndexSpecified &&
            playRequest->superCid[0] != '\0') {
            char matchedTid[sizeof(playRequest->tid)] = {0};
            char episodeCid[sizeof(playRequest->cid)] = {0};
            HsvcWoTvCardItem item = {0};
            char seriesTitle[sizeof(item.title)] = {0};
            uint32_t total = 0;
            uint32_t episode = playRequest->episodeIndex + 1;
            if (WoTvSeriesCacheGetCount(playRequest->superCid,
                                         playRequest->uid, &total,
                                         matchedTid, sizeof(matchedTid)) ==
                    HSVC_WOTV_OK &&
                WoTvSeriesCacheGetCid(playRequest->superCid,
                                      playRequest->uid,
                                      playRequest->episodeIndex,
                                      episodeCid, sizeof(episodeCid)) ==
                    HSVC_WOTV_OK) {
                (void)WoTvMediaCacheGetItem(matchedTid, playRequest->uid,
                                            episodeCid, &item);
                if (WoTvSeriesCacheGetTitle(playRequest->superCid,
                                             playRequest->uid, seriesTitle,
                                             sizeof(seriesTitle)) != HSVC_WOTV_OK) {
                    snprintf(seriesTitle, sizeof(seriesTitle), "%s", item.title);
                }
                if (item.episodeNumber != 0) episode = item.episodeNumber;
                if (item.episodeCount != 0) total = item.episodeCount;
                printf("series=%s\nepisode=%u/%u\ncid=%s\n",
                       seriesTitle[0] != '\0' ? seriesTitle : "<unknown>",
                       episode, total, episodeCid);
            }
        }
        printf("url=%s\n", result->playUrl);
        if (result->ret != HSVC_WOTV_OK ||
            (playRequest != NULL && playRequest->debug != 0)) {
            printf("status=%s message=%s", result->status, result->message);
            if (playRequest != NULL && playRequest->debug != 0) {
                printf(" fetched=%llu expires=%llu expireTime=%llu urls=%u",
                       (unsigned long long)result->fetchedAt,
                       (unsigned long long)result->expiresAt,
                       (unsigned long long)result->expireTime,
                       result->urlCount);
            }
            printf("\n");
        }
        return;
    }
    default:
        break;
    }
    printf("[wotv] invalid response: msg=%d len=%u\n",
           request->msgId, (unsigned)response->len);
}

static int WoTvTestSend(int msgId, void *data, uint32_t size)
{
    Identity identity = SAMGR_GetIdentity(HSVC_WOTV_SERVICE_NAME, NULL);
    Request request = {0};

    if (identity.serviceId == INVALID_INDEX) {
        printf("[wotv] service is not registered\n");
        free(data);
        return -1;
    }
    request.msgId = msgId;
    request.data = data;
    request.len = size;
    if (SAMGR_SendRequest((const Identity *)&identity, &request,
                          WoTvTestResponse) != 0) {
        printf("[wotv] send request failed\n");
        free(data);
        return -1;
    }
    return 0;
}

static int WoTvTestSms(int argc, char *argv[])
{
    HsvcWoTvSmsReq *request = (HsvcWoTvSmsReq *)calloc(1, sizeof(*request));
    if (request == NULL) return -1;
    if (argc < 2 || argv[1][0] == '\0') {
        printf("[wotv] sms requires a mobile number\n");
        free(request);
        return -1;
    }
    snprintf(request->mobile, sizeof(request->mobile), "%s", argv[1]);
    if (argc > 2) {
        char *end = NULL;
        unsigned long value = strtoul(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || value > 999999UL) {
            printf("[wotv] verification code must be numeric and <= 999999\n");
            free(request);
            return -1;
        }
        request->verifyCodeSpecified = 1;
        request->verifyCode = (uint32_t)value;
        printf("[wotv] The specified verification code will be sent to %s\n",
               request->mobile);
    } else {
        printf("[wotv] A random verification code will be sent to %s\n",
               request->mobile);
    }
    return WoTvTestSend(HSVC_WOTV_MSG_SEND_SMS, request, sizeof(*request));
}

static int WoTvTestVerify(int argc, char *argv[])
{
    HsvcWoTvVerifyReq *request;
    if (argc < 2) {
        printf("[wotv] verify requires a 6-digit code\n");
        return -1;
    }
    request = (HsvcWoTvVerifyReq *)calloc(1, sizeof(*request));
    if (request == NULL) return -1;
    snprintf(request->verifyCode, sizeof(request->verifyCode), "%s", argv[1]);
    if (argc > 2) {
        snprintf(request->mobile, sizeof(request->mobile), "%s", argv[2]);
    }
    return WoTvTestSend(HSVC_WOTV_MSG_VERIFY_SMS, request, sizeof(*request));
}

static int WoTvTestCard(int argc, char *argv[])
{
    HsvcWoTvCardReq *request = (HsvcWoTvCardReq *)calloc(1, sizeof(*request));
    if (request == NULL) return -1;
    if (WoTvTestCardType(argc > 1 ? argv[1] : NULL, &request->cardType) != 0) {
        printf("[wotv] invalid card type\n");
        free(request);
        WoTvTestUsage();
        return -1;
    }
    request->count = 50;
    request->offset = 0;
    if (argc > 2 && strcmp(argv[2], "debug") == 0) {
        request->debug = 1;
        request->resolvePlayUrl = HSVC_WOTV_CARD_CONTENT_ONLY;
    } else if (argc > 2 && strncmp(argv[2], "retry=", 6) == 0) {
        request->retryCount = (uint32_t)strtoul(argv[2] + 6, NULL, 10);
        request->resolvePlayUrl = HSVC_WOTV_CARD_CONTENT_ONLY;
    } else if (argc > 2 && strcmp(argv[2], "refresh") == 0) {
        request->refresh = 1;
        request->resolvePlayUrl = HSVC_WOTV_CARD_CONTENT_ONLY;
    } else if (argc > 2 && (strcmp(argv[2], "resolve") == 0 ||
                            strcmp(argv[2], "card-only") == 0)) {
        request->resolvePlayUrl = strcmp(argv[2], "card-only") == 0 ?
            HSVC_WOTV_CARD_CONTENT_ONLY : HSVC_WOTV_CARD_RESOLVE_PLAY_URL;
        if (argc > 3 && strcmp(argv[3], "refresh") == 0) {
            request->refresh = 1;
        }
    } else {
        request->count = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) : 50;
        request->offset = argc > 3 ? (uint32_t)strtoul(argv[3], NULL, 10) : 0;
        request->resolvePlayUrl = HSVC_WOTV_CARD_CONTENT_ONLY;
        if (argc > 4 && strcmp(argv[4], "refresh") == 0) {
            request->refresh = 1;
        } else if (argc > 4 && strncmp(argv[4], "retry=", 6) == 0) {
            /* retry=N is parsed below; keep the optional mobile empty. */
        } else if (argc > 4 && (strcmp(argv[4], "card-only") == 0 ||
                         strcmp(argv[4], "resolve") == 0)) {
            request->resolvePlayUrl = strcmp(argv[4], "resolve") == 0 ?
                HSVC_WOTV_CARD_RESOLVE_PLAY_URL :
                HSVC_WOTV_CARD_CONTENT_ONLY;
            if (argc > 5 && strncmp(argv[5], "retry=", 6) == 0) {
                /* retry=N is parsed below. */
            } else if (argc > 5 && strcmp(argv[5], "refresh") == 0) {
                request->refresh = 1;
            }
        } else if (argc > 4) {
            snprintf(request->mobile, sizeof(request->mobile), "%s", argv[4]);
            if (argc > 5 && strcmp(argv[5], "refresh") == 0) {
                request->refresh = 1;
            } else if (argc > 5 && strcmp(argv[5], "resolve") == 0) {
                request->resolvePlayUrl = HSVC_WOTV_CARD_RESOLVE_PLAY_URL;
            } else if (argc > 5 && strncmp(argv[5], "retry=", 6) != 0 &&
                       strcmp(argv[5], "card-only") != 0) {
                printf("[wotv] invalid card resolve mode\n");
                free(request);
                WoTvTestUsage();
                return -1;
            }
            if (argc > 6 && strncmp(argv[6], "retry=", 6) == 0) {
                /* retry=N is parsed below. */
            } else if (argc > 6 && strcmp(argv[6], "refresh") == 0) {
                request->refresh = 1;
            }
        }
    }
    {
        int i;
        for (i = 2; i < argc; ++i) {
            if (strncmp(argv[i], "retry=", 6) == 0) {
                request->retryCount = (uint32_t)strtoul(argv[i] + 6, NULL, 10);
            }
            if (strcmp(argv[i], "debug") == 0) request->debug = 1;
        }
    }
    snprintf(request->platform, sizeof(request->platform), "%s", "android");
    return WoTvTestSend(HSVC_WOTV_MSG_QUERY_CARD, request, sizeof(*request));
}

static int WoTvTestPlay(int argc, char *argv[])
{
    int i;
    int firstOption = 1;
    HsvcWoTvPlayReq *request = (HsvcWoTvPlayReq *)calloc(1, sizeof(*request));
    if (request == NULL) return -1;
    if (argc > 2 && strcmp(argv[1], "episode") == 0) {
        snprintf(request->superVideoId, sizeof(request->superVideoId), "%s",
                 argv[2]);
        snprintf(request->superCid, sizeof(request->superCid), "%s", argv[2]);
        firstOption = 3;
    } else if (argc > 1 && strchr(argv[1], '=') == NULL) {
        snprintf(request->videoId, sizeof(request->videoId), "%s", argv[1]);
        firstOption = 2;
    } else {
        snprintf(request->videoId, sizeof(request->videoId), "%s",
                 WOTV_TEST_VIDEO_ID);
    }
    for (i = firstOption; i < argc; ++i) {
        const char *argument = argv[i];
        const char *value = strchr(argument, '=');

        if (value == NULL) {
            if (strcmp(argument, "debug") == 0) {
                request->debug = 1;
                continue;
            }
            if (firstOption == 2 && i == 2 &&
                request->superVideoId[0] == '\0') {
                snprintf(request->superVideoId,
                         sizeof(request->superVideoId), "%s", argument);
                snprintf(request->superCid, sizeof(request->superCid), "%s",
                         argument);
                continue;
            }
            printf("[wotv] invalid geturl argument: %s\n", argument);
            free(request);
            WoTvTestUsage();
            return 0;
        }
        ++value;
        if (strncmp(argument, "cid=", 4) == 0) {
            snprintf(request->cid, sizeof(request->cid), "%s", value);
            snprintf(request->videoId, sizeof(request->videoId), "%s", value);
        } else if (strncmp(argument, "videoType=", 10) == 0) {
            snprintf(request->videoType, sizeof(request->videoType), "%s",
                     value);
        } else if (strncmp(argument, "tid=", 4) == 0) {
            snprintf(request->tid, sizeof(request->tid), "%s", value);
        } else if (strncmp(argument, "card=", 5) == 0) {
            const char *cardId = WoTvTestCardId(value);
            if (cardId == NULL) {
                printf("[wotv] invalid geturl card: %s\n", value);
                free(request);
                WoTvTestUsage();
                return 0;
            }
            snprintf(request->tid, sizeof(request->tid), "%s", cardId);
        } else if (strncmp(argument, "superCid=", 9) == 0 ||
                   strncmp(argument, "superVideoId=", 13) == 0) {
            snprintf(request->superCid, sizeof(request->superCid), "%s",
                     value);
            snprintf(request->superVideoId,
                     sizeof(request->superVideoId), "%s", value);
        } else if (strncmp(argument, "uid=", 4) == 0) {
            snprintf(request->uid, sizeof(request->uid), "%s", value);
        } else if (strncmp(argument, "start=", 6) == 0) {
            snprintf(request->start, sizeof(request->start), "%s", value);
        } else if (strncmp(argument, "end=", 4) == 0) {
            snprintf(request->end, sizeof(request->end), "%s", value);
        } else if (strncmp(argument, "episodeIndex=", 13) == 0) {
            char *end = NULL;
            unsigned long index = strtoul(value, &end, 10);
            if (end == value || *end != '\0' || index > UINT32_MAX) {
                printf("[wotv] episodeIndex must be a non-negative integer\n");
                free(request);
                return 0;
            }
            request->episodeIndexSpecified = 1;
            request->episodeIndex = (uint32_t)index;
        } else if (strncmp(argument, "retry=", 6) == 0) {
            request->retryCount = (uint32_t)strtoul(value, NULL, 10);
        } else if (strcmp(argument, "debug") == 0) {
            request->debug = 1;
        } else {
            printf("[wotv] unknown geturl key: %.*s\n",
                   (int)(value - argument - 1), argument);
            free(request);
            WoTvTestUsage();
            return 0;
        }
    }
    return WoTvTestSend(HSVC_WOTV_MSG_PLAY_MD5, request, sizeof(*request));
}

static int WoTvTestPlayAll(int argc, char *argv[])
{
    HsvcWoTvPlayReq request = {0};
    HsvcWoTvPlayResp response;
    char superCid[sizeof(request.superCid)] = {0};
    char matchedTid[sizeof(request.tid)] = {0};
    char uid[sizeof(request.uid)] = {0};
    char seriesTitle[128] = {0};
    uint32_t count = 0;
    uint32_t i;
    int ret;

    for (i = 1; i < (uint32_t)argc; ++i) {
        const char *argument = argv[i];
        const char *value = strchr(argument, '=');
        if (value == NULL) {
            if (strcmp(argument, "debug") == 0) {
                request.debug = 1;
                continue;
            }
            printf("[wotv][getallurl] invalid argument: %s\n", argument);
            return 0;
        }
        ++value;
        if (strncmp(argument, "superCid=", 9) == 0) {
            snprintf(superCid, sizeof(superCid), "%s", value);
        } else if (strncmp(argument, "cid=", 4) == 0 ||
                   strncmp(argument, "tid=", 4) == 0) {
            /* Compatibility only: getallurl resolves the card ID from superCid. */
        } else if (strncmp(argument, "uid=", 4) == 0) {
            snprintf(uid, sizeof(uid), "%s", value);
        } else if (strncmp(argument, "retry=", 6) == 0) {
            request.retryCount = (uint32_t)strtoul(value, NULL, 10);
        } else {
            printf("[wotv][getallurl] unknown key: %.*s\n",
                   (int)(value - argument - 1), argument);
            return 0;
        }
    }
    if (superCid[0] == '\0') {
        printf("[wotv][getallurl] superCid is required\n");
        return 0;
    }
    snprintf(request.superCid, sizeof(request.superCid), "%s", superCid);
    snprintf(request.superVideoId, sizeof(request.superVideoId), "%s", superCid);
    snprintf(request.uid, sizeof(request.uid), "%s", uid);
    snprintf(request.videoType, sizeof(request.videoType), "01");
    ret = WoTvSeriesCacheGetCount(superCid, uid, &count, matchedTid,
                                  sizeof(matchedTid));
    if (ret != HSVC_WOTV_OK) {
        printf("[wotv][getallurl] ret=%d no unique series cache; run wotv card tv/short-drama first\n", ret);
        return 0;
    }
    if (WoTvSeriesCacheGetTitle(superCid, uid, seriesTitle,
                                sizeof(seriesTitle)) != HSVC_WOTV_OK ||
        seriesTitle[0] == '\0') {
        snprintf(seriesTitle, sizeof(seriesTitle), "%s", "未知剧集");
    }
    printf("[wotv][getallurl] superCid=%s tid=%s total=%u\n", superCid,
           matchedTid, count);
    for (i = 0; i < count; ++i) {
        char cid[128] = {0};
        char title[sizeof(seriesTitle) + 32];
        HsvcWoTvCardItem item = {0};
        int playRet;
        request.episodeIndexSpecified = 1;
        request.episodeIndex = i;
        memset(&response, 0, sizeof(response));
        playRet = WoTvPlayAuth(&request, &response);
        if (WoTvSeriesCacheGetCid(superCid, uid, i, cid, sizeof(cid)) !=
            HSVC_WOTV_OK) {
            snprintf(cid, sizeof(cid), "<cache lookup failed>");
        }
        WoTvMediaCacheGetItem(matchedTid, uid, cid, &item);
        snprintf(title, sizeof(title), "%s 第%u集", seriesTitle, i + 1);
        printf("\n[EPISODE %u]\n", i);
        printf("--------------------------------------------------------------------------------\n");
        printf("cid=%s\n", cid);
        printf("title=%s\n", title);
        printf("episode=%u/%u\n",
               item.episodeNumber != 0 ? item.episodeNumber : i + 1,
               item.episodeCount != 0 ? item.episodeCount : count);
        printf("url=%s\n",
               response.playUrl[0] != '\0' ? response.playUrl : "<unavailable>");
        if (playRet != HSVC_WOTV_OK || response.playUrl[0] == '\0') {
            printf("playRet=%d http=%ld status=%s message=%s\n",
                   playRet, response.httpStatus, response.status,
                   response.message[0] != '\0' ? response.message :
                   "no playable URL returned");
        }
    }
    return 0;
}

static int WoTvTestHelp(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    WoTvTestUsage();
    return 0;
}

CONSOLE_CMD(wotv, NULL, WoTvTestHelp, CONSOLE_CMD_MODE_SELF, "WoTv API tests")
CONSOLE_CMD(sms, "wotv", WoTvTestSms, CONSOLE_CMD_MODE_SELF,
            "sms [mobile]")
CONSOLE_CMD(verify, "wotv", WoTvTestVerify, CONSOLE_CMD_MODE_SELF,
            "verify <6-digit-code> [mobile]")
CONSOLE_CMD(card, "wotv", WoTvTestCard, CONSOLE_CMD_MODE_SELF,
            "card [movie|tv|short-video|short-drama] [count] [offset] [mobile] [card-only|resolve] [refresh]")
CONSOLE_CMD(geturl, "wotv", WoTvTestPlay, CONSOLE_CMD_MODE_SELF,
            "geturl [videoId] [superVideoId] [key=value ...]")
CONSOLE_CMD(getallurl, "wotv", WoTvTestPlayAll, CONSOLE_CMD_MODE_SELF,
            "getallurl superCid=<series-parent-id> [uid=...] [retry=N] [debug]")
CONSOLE_CMD(cache, "wotv", WoTvTestCache, CONSOLE_CMD_MODE_SELF,
            "cache [interval=N|status|subscribe|unsubscribe]")

#endif
