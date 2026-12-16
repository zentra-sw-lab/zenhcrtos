#include <stdint.h>
#ifdef HC_RTOS
#include <dlna/dlna_api.h>
#else
#include <hccast/dlna_api.h>
#endif

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <openssl/md5.h>
#include <cjson/cJSON.h>
#include <hudi/hudi_list.h>

#include <stdint.h>
#include "hccast_media.h"
#include "hccast_qplay.h"


typedef struct
{
    int index;
    int next_index;
    int status; // 0: stopped, 1: playing
    char queue_id[128];
    int64_t duration;
    hudi_list_t *list;
    hudi_list_node_t *node;
	char  *track_info;
} qplay_track_t;

static char *_strdup_safe(const char *s);

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static qplay_track_t g_track = {0};

static char g_qplay_mid[64] = "20260903";
static char g_qplay_did[64] = "hccast";
static unsigned char g_qplay_psk[64] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
static int g_qplay_psk_len = 16;

inline static int _qplay_match_queue_id(const char *queue_id)
{
    const char *stored_id = g_track.queue_id;
    // g_track.queue_id may contain "qplay://" prefix, skip it for comparison
    if (strncmp(stored_id, "qplay://", 8) == 0)
    {
        stored_id += 8;
    }
    return strcasecmp(queue_id, stored_id) == 0;
}

inline static qplay_metadata_t *_qplay_get_metadata(qplay_track_t *track)
{
    if (track->list && track->list->len > 0 && track->node)
    {
        return (qplay_metadata_t *)track->node->val;
    }

    return NULL;
}

inline static qplay_metadata_t *_qplay_get_next_metadata(qplay_track_t *track)
{
    if (track->list && track->list->len > 0 && track->node && track->node->next)
    {
        return (qplay_metadata_t *)track->node->next->val;
    }

    return NULL;
}

int hccast_qplay_get_queue_id(char *queue_id)
{
    strncpy(queue_id, g_track.queue_id, sizeof(g_track.queue_id));
    return 0;
}

int hccast_qplay_set_queue_id(const char *queue_id)
{
    if (!queue_id)
    {
        queue_id = "";
    }

    strncpy(g_track.queue_id, queue_id, sizeof(g_track.queue_id) - 1);
    g_track.queue_id[sizeof(g_track.queue_id) - 1] = '\0';
    return 0;
}

int hccast_qplay_clear_queue()
{
    printf("hccast_qplay_clear_queue\n");
    pthread_mutex_lock(&g_mutex);
    if (g_track.list)
    {
        hudi_list_destroy(g_track.list);
        g_track.list = NULL;
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int hccast_qplay_play_nr(const char *track_nr)
{
    int nr = strtol(track_nr, NULL, 10);
    printf("hccast_qplay_play_nr: nr = %d\n", nr);
    pthread_mutex_lock(&g_mutex);
    if (g_track.list && nr >= 1 && nr <= g_track.list->len)
    {
        hudi_list_node_t *node = hudi_list_at(g_track.list, nr - 1);
        if (node)
        {
            g_track.node = node;
            g_track.index = nr;
            printf("curr title: %s\n", ((qplay_metadata_t *)node->val)->title ? ((qplay_metadata_t *)node->val)->title : "");
        }
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int hccast_qplay_play()
{
    printf("hccast_qplay_play\n");
    int ret = -1;
    pthread_mutex_lock(&g_mutex);
    qplay_metadata_t *metadata = _qplay_get_metadata(&g_track);
    if (metadata)
    {
        hccast_media_url_t mp_url;
        memset(&mp_url, 0, sizeof(hccast_media_url_t));
        mp_url.url = metadata->trackURI;
        mp_url.url1 = NULL;
        mp_url.url_mode = HCCAST_MEDIA_URL_DLNA;
        mp_url.media_type = HCCAST_MEDIA_MUSIC;

        hccast_media_seturl(&mp_url);
        ret = 0;
    }

    pthread_mutex_unlock(&g_mutex);
    return ret;
}

int hccast_qplay_play_next()
{
    pthread_mutex_lock(&g_mutex);
    if (!g_track.list || g_track.list->len == 0 || !g_track.node)
    {
        pthread_mutex_unlock(&g_mutex);
        return 1;
    }

    hudi_list_node_t *next = g_track.node->next;
    if (!next)
    {
        // End of queue - wrap to first track
        // (libdlna layer decides whether to call play_next based on play mode)
        pthread_mutex_unlock(&g_mutex);
        hccast_qplay_play_nr("1");
        hccast_qplay_play();
        return 0;
    }

    g_track.node = next;
    g_track.index++;
    printf("hccast_qplay_play_next: index=%d\n", g_track.index);
    printf("hccast_qplay_play_next: len=%d\n", g_track.list->len);

    qplay_metadata_t *track = (qplay_metadata_t *)next->val;
    hccast_media_url_t mp_url;
    memset(&mp_url, 0, sizeof(hccast_media_url_t));
    mp_url.url = track->trackURI;
    mp_url.url1 = NULL;
    mp_url.url_mode = HCCAST_MEDIA_URL_DLNA;
    mp_url.media_type = HCCAST_MEDIA_MUSIC;

    hccast_media_seturl(&mp_url);
    hccast_media_resume();
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int hccast_qplay_get_uri(char **uri)
{
    printf("hccast_qplay_get_uri: uri=%p\n", uri);
    pthread_mutex_lock(&g_mutex);
    qplay_metadata_t *metadata = _qplay_get_metadata(&g_track);
    if (metadata)
    {
        *uri = _strdup_safe(metadata->trackURI);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int hccast_qplay_get_metadata(char **s)
{
    printf("hccast_qplay_get_metadata: metadata=%p\n", s);
    pthread_mutex_lock(&g_mutex);
    qplay_metadata_t *tmp = _qplay_get_metadata(&g_track);
    if (tmp)
    {
        *s = _strdup_safe(tmp->metadata);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

int hccast_qplay_get_metadatas(char **s)
{
    printf("hccast_qplay_get_metadata: metadata=%p\n", s);
    pthread_mutex_lock(&g_mutex);
	*s = _strdup_safe(g_track.track_info);
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

// ****************************
void _qplay_print_tracks(void)
{
    if (!g_track.list || g_track.list->len == 0)
    {
        printf("No tracks in the list\n");
        return;
    }

    printf("\n=== Tracks List (%d items) ===\n", g_track.list->len);

    hudi_list_iterator_t *it = hudi_list_iterator_new(g_track.list, HUDI_LIST_HEAD);
    hudi_list_node_t *node;
    int i = 0;

    while ((node = hudi_list_iterator_next(it)))
    {
        qplay_metadata_t *track = (qplay_metadata_t *)node->val;
        if (!track) continue;

        printf("\n[%d] %s - %s\n", i++,
               track->creator ? track->creator : "Unknown",
               track->title ? track->title : "Untitled");
        printf("  Album: %s\n", track->album ? track->album : "N/A");
        printf("  URI: %s\n", track->trackURI ? track->trackURI : "N/A");
        printf("  Duration: %s\n", track->duration ? track->duration : "N/A");
        printf("  HQ: %s, SQ: %s\n",
               track->hq ? "Yes" : "No",
               track->sq ? "Yes" : "No");
    }

    hudi_list_iterator_destroy(it);
}

static void _free_track_metadata(void *val)
{
    if (!val) return;

    qplay_metadata_t *track = (qplay_metadata_t *)val;

    // Free all allocated strings
    if (track->metadata) free(track->metadata);
    if (track->trackURIs) {
        for (int i = 0; i < track->trackURI_count; i++) {
            if (track->trackURIs[i]) free(track->trackURIs[i]);
        }
        free(track->trackURIs);
    }
    // trackURI is a shortcut, not separately allocated
    if (track->title) free(track->title);
    if (track->creator) free(track->creator);
    if (track->album) free(track->album);
    if (track->albumArtURI) free(track->albumArtURI);
    if (track->songID) free(track->songID);
    if (track->duration) free(track->duration);
    if (track->protocolInfo) free(track->protocolInfo);

    free(track);
}

static char *_strdup_safe(const char *s)
{
    if (!s) return NULL;
    return strdup(s);
}

static int _qplay_init(void)
{
    if (g_track.list)
    {
        hudi_list_destroy(g_track.list);
    }

    g_track.list = hudi_list_new();
    if (!g_track.list)
    {
        return -1;
    }

    g_track.list->free = _free_track_metadata;
    printf("qplay_init: g_track.list=%p\n", g_track.list);
    return 0;
}

static int _qplay_deinit(void)
{
    if (g_track.list)
    {
        hudi_list_destroy(g_track.list);
        g_track.list = NULL;
    }
    return 0;
}

static int _qplay_set_network(const char *ssid, const char *key, const char *auth_algo, const char *cipher_algo)
{
    printf("qplay_set_network: ssid=%s, key=%s, auth_algo=%s, cipher_algo=%s\n", ssid, key, auth_algo, cipher_algo);
    return 0;
}

int hccast_qplay_set_auth_param(const char *mid, const char *did, const unsigned char *psk, int psk_len)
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

static int _qplay_auth(const char *seed, char **code, char **mid, char **did)
{
    printf("qplay_auth: seed=%s\n", seed);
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
        int i;

        MD5_Init(&ctx);
        MD5_Update(&ctx, seed, strlen(seed));
        MD5_Update(&ctx, g_qplay_psk, g_qplay_psk_len);
        MD5_Final(md5, &ctx);

        code_str = (char *)malloc(MD5_DIGEST_LENGTH * 2 + 1);
        if (code_str)
        {
            for (i = 0; i < MD5_DIGEST_LENGTH; i++)
            {
                sprintf(code_str + (i * 2), "%02X", md5[i]);
            }

            code_str[MD5_DIGEST_LENGTH * 2] = '\0';
            printf("code_str: %s\n", code_str);
            *code = code_str;
        }
    }

    return 0;
}

static int _qplay_insert_tracks(const char *queue_id, const char *starting_index, const char *track_metadata)
{
    printf("qplay_insert_tracks: queue_id=%s, starting_index=%s\n", queue_id, starting_index);

    if (!queue_id || !starting_index || !track_metadata) {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);

    // Validate QueueID
    if (!_qplay_match_queue_id(queue_id)) {
        pthread_mutex_unlock(&g_mutex);
        return -1;  // invalid QueueID
    }

    // Initialize the tracks list if not already done
    if (!g_track.list) {
        g_track.list = hudi_list_new();
        if (!g_track.list) {
            pthread_mutex_unlock(&g_mutex);
            return -1;
        }
        g_track.list->free = _free_track_metadata;
    }

    // Parse the JSON string
    cJSON *root = cJSON_Parse(track_metadata);
    if (!root) {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    cJSON *tracks = cJSON_GetObjectItem(root, "TracksMetaData");
    if (!tracks || !cJSON_IsArray(tracks)) {
        cJSON_Delete(root);
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    int insert_pos = strtol(starting_index, NULL, 10) - 1;  // index from 1
    if (insert_pos < 0) insert_pos = 0;

    int track_count = cJSON_GetArraySize(tracks);
    int success_count = 0;

    for (int i = 0; i < track_count; i++) {
        cJSON *track = cJSON_GetArrayItem(tracks, i);
        if (!track) continue;

        qplay_metadata_t *track_data = (qplay_metadata_t *)calloc(1, sizeof(qplay_metadata_t));
        if (!track_data) continue;

        track_data->metadata = cJSON_PrintUnformatted(track);

        // Parse trackURIs - store all URIs for fallback per QPlay spec
        cJSON *trackURIs = cJSON_GetObjectItem(track, "trackURIs");
        if (trackURIs && cJSON_IsArray(trackURIs) && cJSON_GetArraySize(trackURIs) > 0) {
            int uri_count = cJSON_GetArraySize(trackURIs);
            track_data->trackURIs = (char **)calloc(uri_count + 1, sizeof(char *));
            if (track_data->trackURIs) {
                track_data->trackURI_count = uri_count;
                track_data->trackURI_idx = 0;
                for (int u = 0; u < uri_count; u++) {
                    cJSON *uri_item = cJSON_GetArrayItem(trackURIs, u);
                    if (cJSON_IsString(uri_item)) {
                        track_data->trackURIs[u] = _strdup_safe(uri_item->valuestring);
                    }
                }
                track_data->trackURIs[uri_count] = NULL;
                track_data->trackURI = track_data->trackURIs[0];
            }
        }

        cJSON *item;
        if ((item = cJSON_GetObjectItem(track, "title")) && cJSON_IsString(item))
            track_data->title = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "creator")) && cJSON_IsString(item))
            track_data->creator = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "album")) && cJSON_IsString(item))
            track_data->album = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "albumArtURI")) && cJSON_IsString(item))
            track_data->albumArtURI = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "songID")) && cJSON_IsString(item))
            track_data->songID = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "duration")) && cJSON_IsString(item))
            track_data->duration = _strdup_safe(item->valuestring);
        if ((item = cJSON_GetObjectItem(track, "protocolInfo")) && cJSON_IsString(item))
            track_data->protocolInfo = _strdup_safe(item->valuestring);

        hudi_list_node_t *node = hudi_list_node_new(track_data);
        if (node && hudi_list_rpush(g_track.list, node)) {
            success_count++;
        } else {
            _free_track_metadata(track_data);
            if (node) free(node);
        }
    }

    cJSON_Delete(root);
    pthread_mutex_unlock(&g_mutex);
    return success_count;
}

static int _qplay_remove_tracks(const char *queue_id, const char *starting_index, const char *number_of_tracks)
{
    printf("qplay_remove_tracks: queue_id=%s, starting_index=%s, number_of_tracks=%s\n", queue_id, starting_index, number_of_tracks);

    if (!queue_id || !starting_index || !number_of_tracks) {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);

    // Validate QueueID
    if (!_qplay_match_queue_id(queue_id)) {
        pthread_mutex_unlock(&g_mutex);
        return -1;  // invalid QueueID
    }

    int number_of_success = 0;

    if (g_track.list && g_track.list->len > 0) {
        int start = strtol(starting_index, NULL, 10) - 1;  // index from 1
        int count = strtol(number_of_tracks, NULL, 10);

        if (start < 0) start = 0;
        if (count == -1) count = g_track.list->len - start;  // remove until end
        if (start >= (int)g_track.list->len) {
            pthread_mutex_unlock(&g_mutex);
            return 0;
        }

        if (count > (int)g_track.list->len - start) {
            count = g_track.list->len - start;
        }

        // Remove tracks from the list
        for (int i = 0; i < count; i++) {
            hudi_list_node_t *node = hudi_list_at(g_track.list, start);
            if (node) {
                hudi_list_remove(g_track.list, node);
                number_of_success++;
            }
        }
    }

    pthread_mutex_unlock(&g_mutex);
    return number_of_success;
}

static int _qplay_remove_all_tracks(const char *queue_id)
{
    printf("qplay_remove_all_tracks: queue_id=%s\n", queue_id);
    pthread_mutex_lock(&g_mutex);
    strncpy(g_track.queue_id, "Removed", sizeof(g_track.queue_id) - 1);
    g_track.queue_id[sizeof(g_track.queue_id) - 1] = '\0';
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_tracks_info(const char *starting_index, const char *number_of_tracks, char **tracks_info)
{
    printf("qplay_get_tracks_info: starting_index=%s, number_of_tracks=%s\n", starting_index, number_of_tracks);

    if (!starting_index || !number_of_tracks || !tracks_info) {
        return -1;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_track.list || g_track.list->len == 0) {
        pthread_mutex_unlock(&g_mutex);
        return -1;
    }

    // StartingIndex is 1-based per QPlay protocol
    int start = strtol(starting_index, NULL, 10);
    int number = strtol(number_of_tracks, NULL, 10);

    if (start < 1) {
        start = 1;
    }

    // -1 means "until end of queue"
    if (number < 0) {
        number = g_track.list->len - start + 1;
    }

    if (number <= 0) {
        *tracks_info = _strdup_safe("");
        pthread_mutex_unlock(&g_mutex);
        return 0;
    }

    // Build JSON array of track metadata
    cJSON *result = cJSON_CreateArray();
    hudi_list_node_t *node = g_track.list->head;
    int pos = 1;  // 1-based position

    while (node && pos < start) {
        node = node->next;
        pos++;
    }

    int count = 0;
    while (node && count < number) {
        qplay_metadata_t *track = (qplay_metadata_t *)node->val;
        if (track && track->metadata) {
            // Return metadata as-is (kept intact per protocol requirement)
            cJSON *item = cJSON_Parse(track->metadata);
            if (item) {
                cJSON_AddItemToArray(result, item);
            } else {
                // If metadata is not valid JSON, add as raw string
                cJSON_AddItemToArray(result, cJSON_CreateString(track->metadata));
            }
        }
        node = node->next;
        count++;
    }

    char *json_str = cJSON_PrintUnformatted(result);
    cJSON_Delete(result);

    *tracks_info = json_str;
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_current_tracks_info(char **tracks_info)
{
    printf("_qplay_get_current_tracks_info\n");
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

static long parse_duration(const char *duration)
{
    int h = 0, m = 0, s = 0;
    sscanf(duration, "%d:%d:%d", &h, &m, &s);
    return h * 3600 + m * 60 + s;
}

static int _qplay_set_tracks_info(const char *queue_id, const char *starting_index,
                                  const char *next_index, const char *track_metadata)
{
    int ret = 0;
    cJSON *root = NULL;
    cJSON *tracks = NULL;

    if (!queue_id || !starting_index || !next_index || !track_metadata)
    {
        printf("qplay_set_tracks_info: invalid parameters\n");
        return -1;
    }

    printf("set tracks: queue_id=%s, start_id=%s, next_id=%s\n", queue_id, starting_index, next_index);

    pthread_mutex_lock(&g_mutex);
    if (!_qplay_match_queue_id(queue_id))
    {
        printf("qplay_set_tracks_info: queue_id mismatch\n");
        //goto cleanup;
    }

    if (!strcasecmp(starting_index, "-1"))
    {
        g_track.index = 1;
        //g_track.duration = 0;
    }

    strncpy(g_track.queue_id, queue_id, sizeof(g_track.queue_id) - 1);
    g_track.queue_id[sizeof(g_track.queue_id) - 1] = '\0';
    g_track.next_index = strtol(next_index, NULL, 10);
    // Initialize the tracks list if not already done
    if (!g_track.list)
    {
        if (_qplay_init() != 0)
        {
            printf("Failed to initialize tracks list\n");
            goto cleanup;
        }
    }
    else
    {
        // Clear existing tracks if needed
        printf("qplay_set_tracks_info: Clear existing tracks\n");
        hudi_list_destroy(g_track.list);
        g_track.list = hudi_list_new();
        g_track.list->free = _free_track_metadata;
    }

	if (g_track.track_info) free(g_track.track_info);
	g_track.track_info = _strdup_safe(track_metadata);

    // Parse the JSON string
    root = cJSON_Parse(track_metadata);
    if (!root)
    {
        printf("qplay_set_tracks_info: failed to parse JSON\n");
        goto cleanup;
    }

    // Get the TracksMetaData array
    tracks = cJSON_GetObjectItem(root, "TracksMetaData");
    if (!tracks || !cJSON_IsArray(tracks))
    {
        printf("qplay_set_tracks_info: invalid or missing TracksMetaData\n");
        goto cleanup;
    }

    int track_count = cJSON_GetArraySize(tracks);
    printf("found %d tracks\n", track_count);

    // Process each track in the array
    for (int i = 0; i < track_count; i++)
    {
        cJSON *track = cJSON_GetArrayItem(tracks, i);
        if (!track)
        {
            printf("qplay_set_tracks_info: failed to get track %d\n", i);
            continue;
        }

        // Allocate new track metadata
        qplay_metadata_t *track_data = (qplay_metadata_t *)calloc(1, sizeof(qplay_metadata_t));
        if (!track_data)
        {
            printf("qplay_set_tracks_info: failed to allocate track data\n");
            continue;
        }

        track_data->metadata = cJSON_PrintUnformatted(track);

        // Get trackURIs array - store all URIs for fallback per QPlay spec
        cJSON *trackURIs = cJSON_GetObjectItem(track, "trackURIs");
        if (trackURIs && cJSON_IsArray(trackURIs) && cJSON_GetArraySize(trackURIs) > 0)
        {
            int uri_count = cJSON_GetArraySize(trackURIs);
            track_data->trackURIs = (char **)calloc(uri_count + 1, sizeof(char *));
            if (track_data->trackURIs) {
                track_data->trackURI_count = uri_count;
                track_data->trackURI_idx = 0;
                for (int u = 0; u < uri_count; u++) {
                    cJSON *uri_item = cJSON_GetArrayItem(trackURIs, u);
                    if (cJSON_IsString(uri_item)) {
                        track_data->trackURIs[u] = _strdup_safe(uri_item->valuestring);
                    }
                }
                track_data->trackURIs[uri_count] = NULL;
                track_data->trackURI = track_data->trackURIs[0];
            }
        }

        // Get other track metadata
        cJSON *item;
        if ((item = cJSON_GetObjectItem(track, "title")) && cJSON_IsString(item))
        {
            track_data->title = _strdup_safe(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "creator")) && cJSON_IsString(item))
        {
            track_data->creator = _strdup_safe(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "album")) && cJSON_IsString(item))
        {
            track_data->album = _strdup_safe(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "albumArtURI")) && cJSON_IsString(item))
        {
            track_data->albumArtURI = _strdup_safe(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "songID")) && cJSON_IsString(item))
        {
            track_data->songID = _strdup_safe(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "duration")) && cJSON_IsString(item))
        {
            track_data->duration = _strdup_safe(item->valuestring);
            //g_track.duration += parse_duration(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "protocolInfo")) && cJSON_IsString(item))
        {
            track_data->protocolInfo = _strdup_safe(item->valuestring);
        }
        if ((item = cJSON_GetObjectItem(track, "HQ")))
        {
            track_data->hq = cJSON_IsTrue(item);
        }
        if ((item = cJSON_GetObjectItem(track, "SQ")))
        {
            track_data->sq = cJSON_IsTrue(item);
        }

        // Create a new list node and add it to the list
        hudi_list_node_t *node = hudi_list_node_new(track_data);
        if (!node)
        {
            printf("qplay_set_tracks_info: failed to create list node\n");
            _free_track_metadata(track_data);
            continue;
        }

        if (i == 0)
        {
            g_track.node = node;
        }

        if (!hudi_list_rpush(g_track.list, node))
        {
            printf("qplay_set_tracks_info: failed to add track to list\n");
            _free_track_metadata(node->val);
            free(node);
            continue;
        }

        printf("Added track to list: %s - %s\n",
               track_data->creator ? track_data->creator : "Unknown",
               track_data->title ? track_data->title : "Untitled");
    }

    ret = track_count;

cleanup:
    pthread_mutex_unlock(&g_mutex);
    if (root)
    {
        cJSON_Delete(root);
    }

    printf("%s time %d\n", __func__, time(NULL));
    return ret;
}

static int _qplay_get_tracks_count()
{
    pthread_mutex_lock(&g_mutex);
    if (g_track.list)
    {
        int max_tracks = g_track.list->len;
        printf("qplay_get_max_tracks: max_tracks=%d\n", max_tracks);
        pthread_mutex_unlock(&g_mutex);
        return max_tracks;
    }
    pthread_mutex_unlock(&g_mutex);

    return 1;
}

static int _qplay_get_max_tracks()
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
        *duration = parse_duration(metadata->duration);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

static int _qplay_get_uri(char **uri)
{
    printf("hccast_qplay_get_uri: uri=%p\n", uri);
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
    printf("hccast_qplay_get_queue: queue=%p\n", queue);
    pthread_mutex_lock(&g_mutex);
    if (g_track.list)
    {
        *queue = _strdup_safe(g_track.queue_id);
    }
    pthread_mutex_unlock(&g_mutex);
    return 0;
}

struct output_module_qplay output_qplay =
{
    .shortname = "qplay",
    .description = "qplay implementation",

    .init = _qplay_init,
    .deinit = _qplay_deinit,
    .set_network = _qplay_set_network,
    .auth = _qplay_auth,
    .insert_tracks = _qplay_insert_tracks,
    .remove_all_tracks = _qplay_remove_all_tracks,
    .remove_tracks = _qplay_remove_tracks,
    .get_tracks_info = _qplay_get_tracks_info,
    .set_tracks_info = _qplay_set_tracks_info,
    .get_tracks_count = _qplay_get_tracks_count,
    .get_max_tracks = _qplay_get_max_tracks,
    .get_media_duration = _qplay_get_media_duration,
    .get_uri = _qplay_get_uri,
    .get_queue = _qplay_get_queue,
    .get_current_track_info = _qplay_get_current_tracks_info,
};