#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <pthread.h>
#ifdef HC_RTOS
#include <wolfssl/openssl/md5.h>
#else
#include <openssl/md5.h>
#endif
#include <cjson/cJSON.h>
#include <hudi/hudi_list.h>

#include "cast_qplay.h"

typedef struct
{
    char *metadata;
    char **trackURIs;
    int trackURI_count;
    int trackURI_idx;
    char *trackURI;
    char *title;
    char *creator;
    char *album;
    char *albumArtURI;
    char *songID;
    char *duration;
    char *protocolInfo;
    int hq;
    int sq;
} qplay_metadata_t;

typedef struct
{
    int index;
    int next_index;
    int status;
    char queue_id[128];
    int64_t duration;
    hudi_list_t *list;
    hudi_list_node_t *node;
    char *track_info;
} qplay_track_t;

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static qplay_track_t g_track = {0};

static char g_qplay_mid[CAST_QPLAY_ID_LEN] = {0};
static char g_qplay_did[CAST_QPLAY_ID_LEN] = {0};
static unsigned char g_qplay_psk[CAST_QPLAY_PSK_MAX_LEN] = {0};
static int g_qplay_psk_len = 0;

static char *_strdup_safe(const char *s)
{
    if (!s)
    {
        return NULL;
    }
    return strdup(s);
}

static void _free_track_metadata(void *val)
{
    if (!val)
    {
        return;
    }

    qplay_metadata_t *track = (qplay_metadata_t *)val;

    free(track->metadata);
    if (track->trackURIs)
    {
        for (int i = 0; i < track->trackURI_count; i++)
        {
            free(track->trackURIs[i]);
        }
        free(track->trackURIs);
    }
    free(track->title);
    free(track->creator);
    free(track->album);
    free(track->albumArtURI);
    free(track->songID);
    free(track->duration);
    free(track->protocolInfo);
    free(track);
}

static void _qplay_reset_locked(int clear_queue_id)
{
    if (g_track.list)
    {
        hudi_list_destroy(g_track.list);
        g_track.list = NULL;
    }

    free(g_track.track_info);
    g_track.track_info = NULL;
    g_track.node = NULL;
    g_track.index = 0;
    g_track.next_index = 0;
    g_track.status = 0;
    g_track.duration = 0;

    if (clear_queue_id)
    {
        g_track.queue_id[0] = '\0';
    }
}

static inline int _qplay_match_queue_id(const char *queue_id)
{
    const char *stored_id = g_track.queue_id;
    if (strncmp(stored_id, "qplay://", 8) == 0)
    {
        stored_id += 8;
    }
    return queue_id && strcasecmp(queue_id, stored_id) == 0;
}

static uint64_t _qplay_parse_duration(const char *duration)
{
    int h = 0, m = 0, s = 0;
    if (!duration)
    {
        return 0;
    }

    sscanf(duration, "%d:%d:%d", &h, &m, &s);
    return h * 3600 + m * 60 + s;
}

static inline qplay_metadata_t *_qplay_get_metadata(qplay_track_t *track)
{
    if (track->list && track->list->len > 0 && track->node)
    {
        return (qplay_metadata_t *)track->node->val;
    }
    return NULL;
}

static hudi_list_node_t *_qplay_get_node_at_locked(int track_index)
{
    if (!g_track.list || track_index < 1 || track_index > (int)g_track.list->len)
    {
        return NULL;
    }

    return hudi_list_at(g_track.list, track_index - 1);
}

int CastQplayClearQueue(void)
{
    pthread_mutex_lock(&g_mutex);
    _qplay_reset_locked(1);
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int CastQplaySetQueueId(const char *queue_id)
{
    pthread_mutex_lock(&g_mutex);
    if (!queue_id)
    {
        queue_id = "";
    }
    strncpy(g_track.queue_id, queue_id, sizeof(g_track.queue_id) - 1);
    g_track.queue_id[sizeof(g_track.queue_id) - 1] = '\0';
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int CastQplayGetQueueId(char *queue_id, int len)
{
    if (!queue_id || len <= 0)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);
    snprintf(queue_id, len, "%s", g_track.queue_id);
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int CastQplayPlayNr(const char *track_nr)
{
    if (!track_nr)
    {
        return -1;
    }

    int nr = strtol(track_nr, NULL, 10);
    pthread_mutex_lock(&g_mutex);
    hudi_list_node_t *node = _qplay_get_node_at_locked(nr);
    if (!node)
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    g_track.node = node;
    g_track.index = nr;
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int CastQplayPlayNext(void)
{
    pthread_mutex_lock(&g_mutex);
    if (!g_track.list || g_track.list->len == 0)
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    if (!g_track.node)
    {
        g_track.node = g_track.list->head;
        g_track.index = 1;
        pthread_mutex_unlock(&g_mutex);
        return 0;
    }

    if (g_track.node->next)
    {
        g_track.node = g_track.node->next;
        g_track.index++;
    }
    else
    {
        g_track.node = g_track.list->head;
        g_track.index = 1;
    }

    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int CastQplayGetUri(char **uri)
{
    if (!uri)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);
    qplay_metadata_t *metadata = _qplay_get_metadata(&g_track);
    if (!metadata)
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    *uri = _strdup_safe(metadata->trackURI);
    pthread_mutex_unlock(&g_mutex);
    return *uri ? 0 : -1;
}

int CastQplaySetAuthParam(const char *mid, const char *did, const unsigned char *psk, int psk_len)
{
    if (mid)
    {
        strncpy(g_qplay_mid, mid, sizeof(g_qplay_mid) - 1);
        g_qplay_mid[sizeof(g_qplay_mid) - 1] = '\0';
    }
    if (did)
    {
        strncpy(g_qplay_did, did, sizeof(g_qplay_did) - 1);
        g_qplay_did[sizeof(g_qplay_did) - 1] = '\0';
    }
    if (psk && psk_len > 0 && psk_len <= (int)sizeof(g_qplay_psk))
    {
        memcpy(g_qplay_psk, psk, psk_len);
        g_qplay_psk_len = psk_len;
    }
    return 0;
}

static int _qplay_init(void)
{
    pthread_mutex_lock(&g_mutex);
    _qplay_reset_locked(0);
    g_track.list = hudi_list_new();
    if (!g_track.list)
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }
    g_track.list->free = _free_track_metadata;
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_deinit(void)
{
    return CastQplayClearQueue();
}

static int _qplay_set_network(const char *ssid, const char *key, const char *auth_algo, const char *cipher_algo)
{
    printf("qplay_set_network: ssid=%s, key=%s, auth_algo=%s, cipher_algo=%s\n", ssid, key, auth_algo, cipher_algo);
    return 0;
}

static int _qplay_auth(const char *seed, char **code, char **mid, char **did)
{
    if (mid)
    {
        *mid = strdup(g_qplay_mid);
    }
    if (did)
    {
        *did = strdup(g_qplay_did);
    }
    if (code)
    {
        MD5_CTX ctx;
        unsigned char md5[MD5_DIGEST_LENGTH];
        char *code_str = NULL;

        MD5_Init(&ctx);
        MD5_Update(&ctx, seed, strlen(seed));
        MD5_Update(&ctx, g_qplay_psk, g_qplay_psk_len);
        MD5_Final(md5, &ctx);

        code_str = (char *)malloc(MD5_DIGEST_LENGTH * 2 + 1);
        if (code_str)
        {
            for (int i = 0; i < MD5_DIGEST_LENGTH; i++)
            {
                sprintf(code_str + (i * 2), "%02X", md5[i]);
            }
            code_str[MD5_DIGEST_LENGTH * 2] = '\0';
            *code = code_str;
        }
    }

    return 0;
}

static int _qplay_insert_tracks(const char *queue_id, const char *starting_index, const char *track_metadata)
{
    if (!queue_id || !starting_index || !track_metadata)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);
    if (!_qplay_match_queue_id(queue_id))
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    if (!g_track.list)
    {
        g_track.list = hudi_list_new();
        if (!g_track.list)
        {
            pthread_mutex_unlock(&g_mutex);
            return -1;
        }
        g_track.list->free = _free_track_metadata;
    }

    cJSON *root = cJSON_Parse(track_metadata);
    if (!root)
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    cJSON *tracks = cJSON_GetObjectItem(root, "TracksMetaData");
    if (!tracks || !cJSON_IsArray(tracks))
    {
        cJSON_Delete(root);
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    int success_count = 0;
    int track_count = cJSON_GetArraySize(tracks);
    for (int i = 0; i < track_count; i++)
    {
        cJSON *track = cJSON_GetArrayItem(tracks, i);
        if (!track)
        {
            continue;
        }

        qplay_metadata_t *track_data = (qplay_metadata_t *)calloc(1, sizeof(qplay_metadata_t));
        if (!track_data)
        {
            continue;
        }

        track_data->metadata = cJSON_PrintUnformatted(track);

        cJSON *trackURIs = cJSON_GetObjectItem(track, "trackURIs");
        if (trackURIs && cJSON_IsArray(trackURIs) && cJSON_GetArraySize(trackURIs) > 0)
        {
            int uri_count = cJSON_GetArraySize(trackURIs);
            track_data->trackURIs = (char **)calloc(uri_count + 1, sizeof(char *));
            if (track_data->trackURIs)
            {
                track_data->trackURI_count = uri_count;
                for (int u = 0; u < uri_count; u++)
                {
                    cJSON *uri_item = cJSON_GetArrayItem(trackURIs, u);
                    if (cJSON_IsString(uri_item))
                    {
                        track_data->trackURIs[u] = _strdup_safe(uri_item->valuestring);
                    }
                }
                track_data->trackURI = track_data->trackURIs[0];
            }
        }

        cJSON *item = NULL;
        if ((item = cJSON_GetObjectItem(track, "title")) && cJSON_IsString(item)) track_data->title = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "creator")) && cJSON_IsString(item)) track_data->creator = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "album")) && cJSON_IsString(item)) track_data->album = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "albumArtURI")) && cJSON_IsString(item)) track_data->albumArtURI = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "songID")) && cJSON_IsString(item)) track_data->songID = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "duration")) && cJSON_IsString(item)) track_data->duration = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "protocolInfo")) && cJSON_IsString(item)) track_data->protocolInfo = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "HQ"))) track_data->hq = cJSON_IsTrue(item);
        if ((item = cJSON_GetObjectItem(track, "SQ"))) track_data->sq = cJSON_IsTrue(item);

        hudi_list_node_t *node = hudi_list_node_new(track_data);
        if (node && hudi_list_rpush(g_track.list, node))
        {
            success_count++;
        }
        else
        {
            _free_track_metadata(track_data);
            free(node);
        }
    }

    cJSON_Delete(root);
    pthread_mutex_unlock(&g_mutex);
    return success_count;
}

static int _qplay_remove_tracks(const char *queue_id, const char *starting_index, const char *number_of_tracks)
{
    if (!queue_id || !starting_index || !number_of_tracks)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);
    if (!_qplay_match_queue_id(queue_id))
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    int removed = 0;
    if (g_track.list && g_track.list->len > 0)
    {
        int start = strtol(starting_index, NULL, 10) - 1;
        int count = strtol(number_of_tracks, NULL, 10);
        if (start < 0) start = 0;
        if (count == -1) count = g_track.list->len - start;
        if (count > (int)g_track.list->len - start) count = g_track.list->len - start;

        for (int i = 0; i < count; i++)
        {
            hudi_list_node_t *node = hudi_list_at(g_track.list, start);
            if (node)
            {
                hudi_list_remove(g_track.list, node);
                removed++;
            }
        }
    }

    pthread_mutex_unlock(&g_mutex);
    return removed;
}

static int _qplay_remove_all_tracks(const char *queue_id)
{
    (void)queue_id;
    pthread_mutex_lock(&g_mutex);
    _qplay_reset_locked(0);
    strncpy(g_track.queue_id, "Removed", sizeof(g_track.queue_id) - 1);
    g_track.queue_id[sizeof(g_track.queue_id) - 1] = '\0';
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_tracks_info(const char *starting_index, const char *number_of_tracks, char **tracks_info)
{
    if (!starting_index || !number_of_tracks || !tracks_info)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);
    if (!g_track.list || g_track.list->len == 0)
    {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    int start = strtol(starting_index, NULL, 10);
    int number = strtol(number_of_tracks, NULL, 10);
    if (start < 1) start = 1;
    if (number < 0) number = g_track.list->len - start + 1;
    if (number <= 0)
    {
        *tracks_info = _strdup_safe("");
        pthread_mutex_unlock(&g_mutex);
        return 0;
    }

    cJSON *result = cJSON_CreateArray();
    hudi_list_node_t *node = g_track.list->head;
    int pos = 1;
    while (node && pos < start)
    {
        node = node->next;
        pos++;
    }

    int count = 0;
    while (node && count < number)
    {
        qplay_metadata_t *track = (qplay_metadata_t *)node->val;
        if (track && track->metadata)
        {
            cJSON *item = cJSON_Parse(track->metadata);
            if (item)
            {
                cJSON_AddItemToArray(result, item);
            }
            else
            {
                cJSON_AddItemToArray(result, cJSON_CreateString(track->metadata));
            }
        }
        node = node->next;
        count++;
    }

    *tracks_info = cJSON_PrintUnformatted(result);
    cJSON_Delete(result);
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_current_tracks_info(char **tracks_info)
{
    pthread_mutex_lock(&g_mutex);
    if (g_track.list && g_track.list->len > 0)
    {
        qplay_metadata_t *tmp = _qplay_get_metadata(&g_track);
        if (tmp)
        {
            *tracks_info = _strdup_safe(tmp->metadata);
        }
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_set_tracks_info(const char *queue_id, const char *starting_index,
                                  const char *next_index, const char *track_metadata)
{
    int ret = 0;
    cJSON *root = NULL;
    cJSON *tracks = NULL;

    if (!queue_id || !starting_index || !next_index || !track_metadata)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);
    if (!_qplay_match_queue_id(queue_id))
    {
        printf("qplay_set_tracks_info: queue_id mismatch\n");
    }

    if (!strcasecmp(starting_index, "-1"))
    {
        g_track.index = 1;
    }

    g_track.next_index = strtol(next_index, NULL, 10);
    strncpy(g_track.queue_id, queue_id, sizeof(g_track.queue_id) - 1);
    g_track.queue_id[sizeof(g_track.queue_id) - 1] = '\0';

    if (!g_track.list)
    {
        g_track.list = hudi_list_new();
        if (!g_track.list)
        {
            pthread_mutex_unlock(&g_mutex);
            return -1;
        }
        g_track.list->free = _free_track_metadata;
    }
    else
    {
        _qplay_reset_locked(0);
        g_track.list = hudi_list_new();
        if (!g_track.list)
        {
            pthread_mutex_unlock(&g_mutex);
            return -1;
        }
        g_track.list->free = _free_track_metadata;
    }

    g_track.track_info = _strdup_safe(track_metadata);
    root = cJSON_Parse(track_metadata);
    if (!root)
    {
        goto cleanup;
    }

    tracks = cJSON_GetObjectItem(root, "TracksMetaData");
    if (!tracks || !cJSON_IsArray(tracks))
    {
        goto cleanup;
    }

    int track_count = cJSON_GetArraySize(tracks);
    for (int i = 0; i < track_count; i++)
    {
        cJSON *track = cJSON_GetArrayItem(tracks, i);
        if (!track)
        {
            continue;
        }

        qplay_metadata_t *track_data = (qplay_metadata_t *)calloc(1, sizeof(qplay_metadata_t));
        if (!track_data)
        {
            continue;
        }

        track_data->metadata = cJSON_PrintUnformatted(track);

        cJSON *trackURIs = cJSON_GetObjectItem(track, "trackURIs");
        if (trackURIs && cJSON_IsArray(trackURIs) && cJSON_GetArraySize(trackURIs) > 0)
        {
            int uri_count = cJSON_GetArraySize(trackURIs);
            track_data->trackURIs = (char **)calloc(uri_count + 1, sizeof(char *));
            if (track_data->trackURIs)
            {
                track_data->trackURI_count = uri_count;
                for (int u = 0; u < uri_count; u++)
                {
                    cJSON *uri_item = cJSON_GetArrayItem(trackURIs, u);
                    if (cJSON_IsString(uri_item))
                    {
                        track_data->trackURIs[u] = _strdup_safe(uri_item->valuestring);
                    }
                }
                track_data->trackURI = track_data->trackURIs[0];
            }
        }

        cJSON *item = NULL;
        if ((item = cJSON_GetObjectItem(track, "title")) && cJSON_IsString(item)) track_data->title = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "creator")) && cJSON_IsString(item)) track_data->creator = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "album")) && cJSON_IsString(item)) track_data->album = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "albumArtURI")) && cJSON_IsString(item)) track_data->albumArtURI = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "songID")) && cJSON_IsString(item)) track_data->songID = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "duration")) && cJSON_IsString(item)) track_data->duration = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "protocolInfo")) && cJSON_IsString(item)) track_data->protocolInfo = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "HQ"))) track_data->hq = cJSON_IsTrue(item);
        if ((item = cJSON_GetObjectItem(track, "SQ"))) track_data->sq = cJSON_IsTrue(item);

        hudi_list_node_t *node = hudi_list_node_new(track_data);
        if (!node)
        {
            _free_track_metadata(track_data);
            continue;
        }

        if (i == 0)
        {
            g_track.node = node;
        }

        if (!hudi_list_rpush(g_track.list, node))
        {
            _free_track_metadata(node->val);
            free(node);
            continue;
        }
    }

    ret = g_track.list ? g_track.list->len : 0;

cleanup:
    pthread_mutex_unlock(&g_mutex);
    if (root)
    {
        cJSON_Delete(root);
    }
    return ret;
}

static int _qplay_get_tracks_count(void)
{
    pthread_mutex_lock(&g_mutex);
    int count = g_track.list ? g_track.list->len : 1;
    pthread_mutex_unlock(&g_mutex);
    return count;
}

static int _qplay_get_max_tracks(void)
{
    return 200;
}

static int _qplay_get_media_duration(uint64_t *duration)
{
    if (!duration)
    {
        return -1;
    }

    *duration = 0;
    pthread_mutex_lock(&g_mutex);
    qplay_metadata_t *metadata = _qplay_get_metadata(&g_track);
    if (metadata && metadata->duration)
    {
        *duration = _qplay_parse_duration(metadata->duration);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_uri(char **uri)
{
    pthread_mutex_lock(&g_mutex);
    qplay_metadata_t *metadata = _qplay_get_metadata(&g_track);
    if (metadata)
    {
        *uri = _strdup_safe(metadata->trackURI);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_queue(char **queue)
{
    pthread_mutex_lock(&g_mutex);
    if (g_track.queue_id[0])
    {
        *queue = _strdup_safe(g_track.queue_id);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

struct output_qplay_t output_qplay =
{
    .shortname = "qplay",
    .description = "qplay implementation",
    .init = _qplay_init,
    .deinit = _qplay_deinit,
    .set_network = _qplay_set_network,
    .auth = _qplay_auth,
    .insert_tracks = _qplay_insert_tracks,
    .remove_tracks = _qplay_remove_tracks,
    .remove_all_tracks = _qplay_remove_all_tracks,
    .get_tracks_info = _qplay_get_tracks_info,
    .set_tracks_info = _qplay_set_tracks_info,
    .get_tracks_count = _qplay_get_tracks_count,
    .get_max_tracks = _qplay_get_max_tracks,
    .get_media_duration = _qplay_get_media_duration,
    .get_current_track_info = _qplay_get_current_tracks_info,
    .get_uri = _qplay_get_uri,
    .get_queue = _qplay_get_queue,
};