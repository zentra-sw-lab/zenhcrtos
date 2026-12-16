#include "app_config.h"
#ifdef HCIPTV_YTB_SUPPORT
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pthread.h>
#include <cjson/cJSON.h>
#include "glist.h"
#include "com_api.h"
#include "webdata_mgr.h"
#include "win_webservice.h"
#include "../local_mp/file_mgr.h"
#include "os_api.h"
#include "factory_setting.h"
#include <hccast/hccast_iptv.h>
#include <app_log.h>

typedef enum
{
    // 0: category, 1: video, 2: trend
    YTB_TYPE_CATE = 0,
    YTB_TYPE_VIDEO,
    YTB_TYPE_TREND,
} ytb_list_req_type;

typedef enum
{
    YTB_UPDATE_READY = 0,
    YTB_UPDATE_FAIL,
    YTB_UPDATE_SUCCESS,
} ytb_update_type;

/* Current list source type */
typedef enum
{
    LIST_SOURCE_NONE = 0,
    LIST_SOURCE_CATEGORY,
    LIST_SOURCE_SEARCH,
} list_source_type_e;

pthread_mutex_t pic_download_lock;
pthread_mutex_t web_lock;

typedef struct
{
    uint32_t type; /* webiptv_req_type_e */
    void *data; /* webiptv_req_t* (heap), owned by worker */
} webiptv_msg_t;

typedef struct
{
    pthread_t thread_id;
    volatile bool stop;
    uint32_t msg_id;

    /* iptv instance handle */
    void *iptv_inst;

    hccast_iptv_channel_st *hc_channel;
    hccast_iptv_links_st *hc_video_link;
    hccast_iptv_info_req_st hc_url_info;
    hccast_iptv_info_list_st *hc_av_list;

    webvideo_list_t video_list;
    list_source_type_e list_source;     /* category or search */
    char search_key[256];               /* saved search key for paging */

    /* update state */
    int updated_state;
    bool demo_flag;
} webiptv_ctx_t;

static webiptv_ctx_t g_web_ctx = { 0 };
static iptv_channel_catalog_t g_iptv_channel_catalog = {0};

void hccast_iptv_callback_event(hccast_iptv_evt_e event, void *arg);
void ytb_app_config_read(hccast_iptv_app_config_st *hccast_iptv_config, hciptv_ytb_app_config_t *ytb_app_config);

/* ========== IPTV Playlist Data Implementation ========== */

iptv_channel_catalog_t *iptv_catalog_get(void)
{
    return &g_iptv_channel_catalog;
}

void iptv_catalog_reset(iptv_channel_catalog_t *data)
{
    if (!data)
        return;

    for (uint32_t r = 0; r < data->region_cnt; r++)
    {
        iptv_region_t *region = &data->regions[r];
        for (uint32_t c = 0; c < region->cate_cnt; c++)
        {
            iptv_category_t *cate = &region->cates[c];
            if (cate->channels)
            {
                free(cate->channels);
            }
        }
        if (region->cates)
        {
            free(region->cates);
        }
    }
    if (data->regions)
    {
        free(data->regions);
    }

    memset(data, 0, sizeof(iptv_channel_catalog_t));
}

iptv_region_t *iptv_catalog_find_region(iptv_channel_catalog_t *data, const char *reg)
{
    if (!data || !reg)
        return NULL;

    for (uint32_t i = 0; i < data->region_cnt; i++)
    {
        if (strcmp(data->regions[i].reg, reg) == 0)
            return &data->regions[i];
    }
    return NULL;
}

iptv_category_t *iptv_catalog_find_category(iptv_region_t *region, const char *cate_name)
{
    if (!region || !cate_name)
        return NULL;

    for (uint32_t i = 0; i < region->cate_cnt; i++)
    {
        if (strcmp(region->cates[i].name, cate_name) == 0)
            return &region->cates[i];
    }
    return NULL;
}

iptv_channel_t *iptv_catalog_find_channel(iptv_category_t *cate, const char *ch_id)
{
    if (!cate || !ch_id)
        return NULL;

    for (uint32_t i = 0; i < cate->channel_cnt; i++)
    {
        if (strcmp(cate->channels[i].id, ch_id) == 0)
            return &cate->channels[i];
    }
    return NULL;
}

static iptv_region_t *iptv_catalog_add_region(iptv_channel_catalog_t *data, const char *reg)
{
    /* expand */
    if (data->region_cnt >= data->region_cap)
    {
        uint32_t new_cap = data->region_cap ? data->region_cap * 2 : IPTV_CATALOG_INIT_CAP;
        iptv_region_t *new_regions = (iptv_region_t *)realloc(data->regions, new_cap * sizeof(iptv_region_t));
        if (!new_regions)
            return NULL;
        data->regions = new_regions;
        data->region_cap = new_cap;
    }

    iptv_region_t *region = &data->regions[data->region_cnt];
    memset(region, 0, sizeof(iptv_region_t));
    strncpy(region->reg, reg, IPTV_CATALOG_REG_MAX_LEN - 1);
    data->region_cnt++;
    return region;
}

static iptv_category_t *iptv_catalog_add_category(iptv_region_t *region, const char *cate_name)
{
    /* expand */
    if (region->cate_cnt >= region->cate_cap)
    {
        uint32_t new_cap = region->cate_cap ? region->cate_cap * 2 : IPTV_CATALOG_INIT_CAP;
        iptv_category_t *new_cates = (iptv_category_t *)realloc(region->cates, new_cap * sizeof(iptv_category_t));
        if (!new_cates)
            return NULL;
        region->cates = new_cates;
        region->cate_cap = new_cap;
    }

    iptv_category_t *cate = &region->cates[region->cate_cnt];
    memset(cate, 0, sizeof(iptv_category_t));
    strncpy(cate->name, cate_name, IPTV_CATALOG_NAME_MAX_LEN - 1);
    region->cate_cnt++;
    return cate;
}

static iptv_channel_t *iptv_catalog_add_channel_internal(iptv_category_t *cate, const char *ch_id, const char *ch_name)
{
    /* expand */
    if (cate->channel_cnt >= cate->channel_cap)
    {
        uint32_t new_cap = cate->channel_cap ? cate->channel_cap * 2 : IPTV_CATALOG_INIT_CAP;
        iptv_channel_t *new_chs = (iptv_channel_t *)realloc(cate->channels, new_cap * sizeof(iptv_channel_t));
        if (!new_chs)
            return NULL;
        cate->channels = new_chs;
        cate->channel_cap = new_cap;
    }

    iptv_channel_t *ch = &cate->channels[cate->channel_cnt];
    memset(ch, 0, sizeof(iptv_channel_t));
    strncpy(ch->id, ch_id, IPTV_CATALOG_ID_MAX_LEN - 1);
    strncpy(ch->name, ch_name, IPTV_CATALOG_NAME_MAX_LEN - 1);
    cate->channel_cnt++;
    return ch;
}

int iptv_catalog_add_channel(iptv_channel_catalog_t *data,
                          const char *reg,
                          const char *cate_name,
                          const char *ch_id, const char *ch_name)
{
    if (!data || !reg || !cate_name || !ch_id || !ch_name)
        return -1;

    iptv_region_t *region = iptv_catalog_find_region(data, reg);
    if (!region)
    {
        region = iptv_catalog_add_region(data, reg);
        if (!region)
            return -1;
    }

    iptv_category_t *cate = iptv_catalog_find_category(region, cate_name);
    if (!cate)
    {
        cate = iptv_catalog_add_category(region, cate_name);
        if (!cate)
            return -1;
    }

    iptv_channel_t *ch = iptv_catalog_find_channel(cate, ch_id);
    if (!ch)
    {
        ch = iptv_catalog_add_channel_internal(cate, ch_id, ch_name);
    }
    return ch ? 0 : -1;
}

iptv_region_t *iptv_catalog_get_cur_region(iptv_channel_catalog_t *data)
{
    if (!data || data->cur_region_idx >= data->region_cnt)
        return NULL;
    return &data->regions[data->cur_region_idx];
}

iptv_category_t *iptv_catalog_get_cur_category(iptv_channel_catalog_t *data)
{
    iptv_region_t *region = iptv_catalog_get_cur_region(data);
    if (!region || data->cur_cate_idx >= region->cate_cnt)
        return NULL;
    return &region->cates[data->cur_cate_idx];
}

iptv_channel_t *iptv_catalog_get_cur_channel(iptv_channel_catalog_t *data)
{
    iptv_category_t *cate = iptv_catalog_get_cur_category(data);
    if (!cate || data->cur_channel_idx >= cate->channel_cnt)
        return NULL;
    return &cate->channels[data->cur_channel_idx];
}

static void webiptv_notify(uint32_t msg_type, uint32_t msg_code)
{
    control_msg_t m = { 0 };
    m.msg_type = msg_type;
    m.msg_code = msg_code;
    api_control_send_msg(&m);
}

static int webiptv_send_msg(webiptv_req_t *req)
{
    if (!req)
        return -1;
    if (g_web_ctx.msg_id == 0)
    {
        free(req);
        return -1;
    }
    webiptv_msg_t msg = { 0 };
    msg.type = (uint32_t)req->type;
    msg.data = (void *)req;
    return api_message_send(g_web_ctx.msg_id, &msg, sizeof(msg));
}

static int webservice_video_list_get(int type)
{
    int yt_ret = -1;
    hccast_iptv_channel_req_st channel_req = { 0 };
    hccast_iptv_search_req_st search_req = { 0 };

    hccast_iptv_handle_abort(g_web_ctx.iptv_inst);

    int cnt = g_web_ctx.hc_av_list == NULL ? 0 : g_web_ctx.hc_av_list->list.len;

    if (g_web_ctx.list_source == LIST_SOURCE_CATEGORY)
    {
        snprintf(channel_req.channel_id, sizeof(channel_req.channel_id), "%s",
                 iptv_catalog_get_cur_channel(&g_iptv_channel_catalog)->id);
        printf("%s(), line:%d. channel_id = %s\n", __func__, __LINE__, channel_req.channel_id);
        if (type != WEBIPTV_REQ_GET_CATE_AV_ITEMS)
            channel_req.type = 1;

        for (int i = 1; i < (WEBAPIS_RETRY_NUM + 1) && !g_web_ctx.stop; i++)
        {
            yt_ret = hccast_iptv_channel_fetch(g_web_ctx.iptv_inst, &channel_req, &g_web_ctx.hc_av_list);
            if (!yt_ret || yt_ret == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
                break;
            printf("channel fetch retry: %d\n", i);
            usleep(i * 500 * 1000);
        }
    }
    else
    {
        unsigned int search_option = sysdata_get_iptv_app_search_option();
        search_req.key_word = g_web_ctx.search_key;
        search_req.option = HCCAST_IPTV_SEARCH_CONTINUE | HCCAST_IPTV_SEARCH_TYPE_VIDEO | search_option;

        for (int i = 1; i < (WEBAPIS_RETRY_NUM + 1) && !g_web_ctx.stop; i++)
        {
            yt_ret = hccast_iptv_search_fetch_v2(g_web_ctx.iptv_inst, &search_req, &g_web_ctx.hc_av_list);
            if (!yt_ret || yt_ret == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
                break;
            printf("cate fetch retry: %d\n", i);
            usleep(i * 500 * 1000);
        }
    }

    if (g_web_ctx.hc_av_list)
    {
        if (g_web_ctx.hc_av_list->list.len <= cnt || g_web_ctx.hc_av_list->list.len > WEBIPTV_VIDEO_LIST_DEPTH)
        {
            g_web_ctx.video_list.is_eoh = 1;
        }
    }

    printf("get cate av items: ret=%d\n", yt_ret);
    return yt_ret;
}

int webservice_video_link_get(hccast_iptv_info_req_st *urls_info, videolink_ask_e vlink_ask)
{
    (void)vlink_ask;
    int yt_ret = -1;
    memset(urls_info, 0, sizeof(hccast_iptv_info_req_st));

    /* use grid_list_data.index as the source of truth */
    grid_list_data_t *grid_data = grid_list_data_get();
    int index = (int)grid_data->index;

    if (index >= 0 && g_web_ctx.hc_av_list && index < g_web_ctx.hc_av_list->info_num)
    {
        list_node_t *sel_node = list_at(&g_web_ctx.hc_av_list->list, index);
        hccast_iptv_info_node_st *sel_videonode = (hccast_iptv_info_node_st *)sel_node->val;
        if (sel_videonode)
        {
            g_web_ctx.video_list.av_type = sel_videonode->type;
            g_web_ctx.hc_url_info.extra_info = sel_videonode;
            snprintf(urls_info->id, sizeof(urls_info->id), "%s", sel_videonode->id);

            for (int i = 1; i < (WEBAPIS_RETRY_NUM + 1) && !g_web_ctx.stop; i++)
            {
                yt_ret = hccast_iptv_link_fetch(g_web_ctx.iptv_inst, urls_info, &g_web_ctx.hc_video_link);
                if (!yt_ret || yt_ret == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
                    break;
                printf("link fetch retry: %d\n", i);
                usleep(i * 500 * 1000);
            }
        }
    }

    printf("get av link: ret=%d\n", yt_ret);
    return yt_ret;
}

static int webservice_search_list_get_by_key(const char *search_key)
{
    if (!search_key)
        return -1;

    int yt_ret = -1;
    hccast_iptv_search_req_st req = { 0 };
    req.key_word = (char *)search_key;
    unsigned int search_option = sysdata_get_iptv_app_search_option();
    req.option = HCCAST_IPTV_SEARCH_TYPE_VIDEO | search_option;

    for (int i = 1; i < (WEBAPIS_RETRY_NUM + 1) && !g_web_ctx.stop; i++)
    {
        yt_ret = hccast_iptv_search_fetch_v2(g_web_ctx.iptv_inst, &req, &g_web_ctx.hc_av_list);
        if (!yt_ret || yt_ret == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
            break;
        printf("search retry: %d\n", i);
        usleep(i * 500 * 1000);
    }

    return yt_ret;
}

static int webiptv_handle_get_cate_items(void)
{
    static int first_time = 1;
    if (first_time > 1)
    {
        webiptv_notify(MSG_TYPE_WEBIPTV_CATE_LIST_SUCCESS, 0);
        return 0;
    }

    hccast_iptv_ret_e ret = hccast_iptv_channel_get(g_web_ctx.iptv_inst, &g_web_ctx.hc_channel);

    if (ret == HCCAST_IPTV_RET_NO_ERROR && g_web_ctx.hc_channel != NULL)
    {
        iptv_catalog_reset(&g_iptv_channel_catalog);
        hccast_iptv_channel_st *channel_list = (hccast_iptv_channel_st *)g_web_ctx.hc_channel;
        list_node_t *node;
        list_iterator_t *it = list_iterator_new(&channel_list->list, LIST_HEAD);
        while ((node = list_iterator_next(it)))
        {
            hccast_iptv_channel_node_st *ch_node = (hccast_iptv_channel_node_st *)node->val;
            iptv_catalog_add_channel(&g_iptv_channel_catalog, ch_node->region, ch_node->cate_name,
                                     ch_node->channel_id, ch_node->channel_name);
        }
        list_iterator_destroy(it);

        webiptv_notify(MSG_TYPE_WEBIPTV_CATE_LIST_SUCCESS, 0);
        first_time++;
        return 0;
    }

    webiptv_notify(MSG_TYPE_WEBIPTV_CATE_LIST_ERROR, 0);
    return -1;
}

static void webiptv_video_list_clear(void)
{
    memset(&g_web_ctx.video_list, 0, sizeof(g_web_ctx.video_list));
}

static int webiptv_do_req(const webiptv_req_t *req)
{
    if (!req)
        return -1;

    int ret_code = -1;
    control_msg_t webservice_msg = { 0 };

    switch (req->type)
    {
        case WEBIPTV_REQ_GET_CATE_ITEMS:
            return webiptv_handle_get_cate_items();

        case WEBIPTV_REQ_GET_HISTORY_AV_ITEMS:
        {
            webiptv_video_list_clear();
            webservice_pic_download_stop();
            // const char *ids = req->u.history_av_items.history_ids[0] ? req->u.history_av_items.history_ids : NULL;
            ret_code = webservice_video_list_get(req->type);
            webservice_msg.msg_type = ((ret_code == 0) ? MSG_TYPE_WEBIPTV_VIDEO_LIST_SUCCESS :
                                       (ret_code == HCCAST_IPTV_RET_USER_ABORT_HANDLE) ? MSG_TYPE_WEBIPTV_VIDEO_LIST_ABORT :
                                       MSG_TYPE_WEBIPTV_VIDEO_LIST_ERROR);
            api_control_send_msg(&webservice_msg);
            return ret_code;
        }

        case WEBIPTV_REQ_GET_CATE_AV_ITEMS:
        {
            webiptv_video_list_clear();
            webservice_pic_download_stop();
            g_web_ctx.list_source = LIST_SOURCE_CATEGORY;
            ret_code = webservice_video_list_get(req->type);
            webservice_msg.msg_type = ((ret_code == 0) ? MSG_TYPE_WEBIPTV_VIDEO_LIST_SUCCESS :
                                       (ret_code == HCCAST_IPTV_RET_USER_ABORT_HANDLE) ? MSG_TYPE_WEBIPTV_VIDEO_LIST_ABORT :
                                       MSG_TYPE_WEBIPTV_VIDEO_LIST_ERROR);
            api_control_send_msg(&webservice_msg);
            return ret_code;
        }

        case WEBIPTV_REQ_GET_PAGE_AV_ITEMS:
        {
            if (!g_web_ctx.hc_av_list)
            {
                webservice_msg.msg_type = MSG_TYPE_WEBIPTV_PAGE_NEXT_ERROR;
                api_control_send_msg(&webservice_msg);
                return -1;
            }
            if (g_web_ctx.list_source == LIST_SOURCE_SEARCH)
            {
                ret_code = webservice_search_list_get_by_key(g_web_ctx.search_key);
            }
            else
            {
                ret_code = webservice_video_list_get(req->type);
            }
            webservice_msg.msg_type = ((req->u.page_av_items.dir == WEBIPTV_PAGE_NEXT) ?
                                       ((ret_code == 0) ? MSG_TYPE_WEBIPTV_PAGE_NEXT_SUCCESS : MSG_TYPE_WEBIPTV_PAGE_NEXT_ERROR) :
                                       ((ret_code == 0) ? MSG_TYPE_WEBIPTV_PAGE_PREV_SUCCESS : MSG_TYPE_WEBIPTV_PAGE_PREV_ERROR));
            api_control_send_msg(&webservice_msg);
            return ret_code;
        }

        case WEBIPTV_REQ_PREFETCH_PAGE:
        {
            if (!g_web_ctx.hc_av_list || g_web_ctx.video_list.is_eoh)
                return 0;

            ret_code = webservice_video_list_get(req->type);
            printf("prefetch page: ret=%d, list_len=%d, source=%d\n", ret_code,
                   g_web_ctx.hc_av_list ? (int)g_web_ctx.hc_av_list->list.len : 0,
                   g_web_ctx.list_source);
            if (ret_code == 0)
            {
                webservice_msg.msg_type = MSG_TYPE_WEBIPTV_PREFETCH_SUCCESS;
            }
            else
            {
                webservice_msg.msg_type = MSG_TYPE_WEBIPTV_PREFETCH_ERROR;
            }
            api_control_send_msg(&webservice_msg);
            return ret_code;
        }

        case WEBIPTV_REQ_GET_AV_LINK:
        {
            videolink_ask_e ask = req->u.av_link.ask;
            if (ask == CURRRENT_LINK_ASK)
                webservice_pic_download_stop();
            ret_code = webservice_video_link_get(&g_web_ctx.hc_url_info, ask);
            if (ret_code == 0)
            {
                webservice_msg.msg_type = ((ask == CURRRENT_LINK_ASK) ? MSG_TYPE_WEBIPTV_LINK_SUCCESS :
                                           (ask == NEXT_LINK_ASK)     ? MSG_TYPE_WEBIPTV_NEXT_LINK_SUCCESS :
                                           MSG_TYPE_WEBIPTV_PREV_LINK_SUCCESS);
                // ytb_history_video_id_save(g_web_ctx.hc_url_info.id);
            }
            else if (ret_code == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
            {
                webservice_msg.msg_type = MSG_TYPE_WEBIPTV_LINK_ABORT;
            }
            else
            {
                webservice_msg.msg_type = ((ask == CURRRENT_LINK_ASK) ? MSG_TYPE_WEBIPTV_LINK_ERROR :
                                           (ask == NEXT_LINK_ASK)     ? MSG_TYPE_WEBIPTV_NEXT_LINK_ERROR :
                                           MSG_TYPE_WEBIPTV_PREV_LINK_ERROR);
            }
            api_control_send_msg(&webservice_msg);
            return ret_code;
        }

        case WEBIPTV_REQ_GET_SEARCH_AV_ITEMS:
        {
            hccast_iptv_handle_abort(g_web_ctx.iptv_inst);
            webservice_pic_download_stop();
            webiptv_video_list_clear();
            g_web_ctx.list_source = LIST_SOURCE_SEARCH;
            snprintf(g_web_ctx.search_key, sizeof(g_web_ctx.search_key), "%s", req->u.search_av_items.search_key);

            ret_code = webservice_search_list_get_by_key(req->u.search_av_items.search_key);
            webservice_msg.msg_type = ((ret_code == 0) ? MSG_TYPE_WEBIPTV_SEARCH_SUCCESS :
                                       (ret_code == HCCAST_IPTV_RET_USER_ABORT_HANDLE) ? MSG_TYPE_WEBIPTV_SEARCH_ABORT :
                                       MSG_TYPE_WEBIPTV_SEARCH_ERROR);
            api_control_send_msg(&webservice_msg);
            return ret_code;
        }

        case WEBIPTV_REQ_ABORT:
            hccast_iptv_handle_abort(g_web_ctx.iptv_inst);
            return 0;

        default:
            return -1;
    }
}

void *webservice_pthread(void *args)
{
    g_web_ctx.stop = false;
    if (g_web_ctx.msg_id == 0)
    {
        g_web_ctx.msg_id = api_message_create(100, sizeof(webiptv_msg_t));
    }
    if (g_web_ctx.updated_state == YTB_UPDATE_READY)
    {
        webiptv_notify(MSG_TYPE_WEBIPTV_VERSION_UPDATE_START, 0);
    }
    while (g_web_ctx.updated_state == YTB_UPDATE_READY)
    {
        if (g_web_ctx.stop)
            goto EXIT;
        api_sleep_ms(10);
    }
    if (g_web_ctx.updated_state == YTB_UPDATE_SUCCESS)
    {
        hccast_iptv_app_deinit(g_web_ctx.iptv_inst);
        hccast_iptv_service_app_deinit(HCCAST_IPTV_APP_YT);

        hccast_iptv_service_app_init(HCCAST_IPTV_APP_YT);
        hccast_iptv_app_config_st hccast_iptv_config = { 0 };
        hccast_iptv_config_get(g_web_ctx.iptv_inst, &hccast_iptv_config);
        hciptv_ytb_app_config_t *ytb_app_config;
        ytb_app_config = sysdata_get_iptv_app_config();
        ytb_app_config_read(&hccast_iptv_config, ytb_app_config);
        hccast_iptv_app_init(g_web_ctx.iptv_inst, &hccast_iptv_config, hccast_iptv_callback_event);
    }

    /* initial load: category list */
    (void)webiptv_handle_get_cate_items();

    while (!g_web_ctx.stop)
    {
        webiptv_msg_t in = { 0 };
        if (api_message_receive(g_web_ctx.msg_id, &in, sizeof(in)) == 0)
        {
            webiptv_req_t *req = (webiptv_req_t *)in.data;
            (void)webiptv_do_req(req);
            if (req)
                free(req);
        }
        api_sleep_ms(10);
    }

EXIT:
    webservice_pic_download_stop();
    hccast_iptv_handle_abort(g_web_ctx.iptv_inst);
    hccast_iptv_app_deinit(g_web_ctx.iptv_inst);

    printf("%s(), line:%d. stop_webservice=%d\n", __func__, __LINE__, g_web_ctx.stop);
    return NULL;
}

int webservice_pthread_delete(void)
{
    g_web_ctx.stop = true;
    hccast_iptv_handle_abort(g_web_ctx.iptv_inst);
    webservice_set_webservice_msg_flag(false);
    pthread_mutex_destroy(&web_lock);
    pthread_mutex_destroy(&pic_download_lock);
    printf("%s(), line:%d. stop_webservice=%d\n", __func__, __LINE__, g_web_ctx.stop);
    if (g_web_ctx.thread_id)
    {
        pthread_join(g_web_ctx.thread_id, NULL);
    }
    g_web_ctx.thread_id = 0;
    memset(&g_web_ctx.video_list, 0, sizeof(webvideo_list_t));
    api_hotkey_disable_clear();
    printf("%s(), line:%d\n", __func__, __LINE__);
    return 0;
}

void ytb_app_config_read(hccast_iptv_app_config_st *hccast_iptv_config, hciptv_ytb_app_config_t *ytb_app_config)
{
    hccast_iptv_config->log_level = LL_NOTICE;
    snprintf(hccast_iptv_config->region, sizeof(hccast_iptv_config->region), "%s",
             ytb_app_config->iptv_config.region);
    snprintf(hccast_iptv_config->page_max, sizeof(hccast_iptv_config->page_max), "%s",
             ytb_app_config->iptv_config.page_max);
    hccast_iptv_config->quality_option = ytb_app_config->iptv_config.quality_option;
    snprintf(hccast_iptv_config->service_addr, sizeof(hccast_iptv_config->service_addr), "%s",
             ytb_app_config->iptv_config.service_addr);
}

static uint32_t m_hotkey[] = { KEY_POWER, KEY_VOLUMEUP,	    KEY_VOLUMEDOWN, KEY_MUTE, KEY_ROTATE_DISPLAY,
                               KEY_FLIP,  KEY_CAMERA_FOCUS, KEY_FORWARD,    KEY_BACK, KEY_HOME, KEY_EPG
                             };

int webservice_pthread_create(void)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x8000);

    hccast_iptv_app_config_st hccast_iptv_config = { 0 };
    hccast_iptv_config_get(g_web_ctx.iptv_inst, &hccast_iptv_config);
    hciptv_ytb_app_config_t *ytb_app_config;
    ytb_app_config = sysdata_get_iptv_app_config();
    ytb_app_config_read(&hccast_iptv_config, ytb_app_config);
    hccast_iptv_app_init(g_web_ctx.iptv_inst, &hccast_iptv_config, hccast_iptv_callback_event);
    g_web_ctx.updated_state = hccast_iptv_version_update(HCCAST_IPTV_APP_YT);

    api_hotkey_enable_set(m_hotkey, sizeof(m_hotkey) / sizeof(m_hotkey[0]));

    if (pthread_create(&g_web_ctx.thread_id, &attr, webservice_pthread, (void *)NULL))
    {
        printf("create pthread fail %s,%d \n", __func__, __LINE__);
    }
    pthread_attr_destroy(&attr);
    pthread_mutex_init(&web_lock, NULL);
    pthread_mutex_init(&pic_download_lock, NULL);
    return 0;
}

void webvideo_list_data_reset(void)
{
    pthread_mutex_lock(&web_lock);
    g_web_ctx.video_list.is_eoh = 0;
    g_web_ctx.video_list.av_type = 0;
    pthread_mutex_unlock(&web_lock);
}

void *list_nth_data(list_t *list, int n)
{
    list_node_t *node = NULL;
    if (list)
        node = list_at(list, n);
    return node ? node->val : NULL;
}

void *webvideo_url_data_get(void)
{
    return &g_web_ctx.hc_url_info;
}

void *hciptv_handle_get(void)
{
    return g_web_ctx.iptv_inst;
}

static bool is_demo_flag = false;
bool iptv_is_demo(void)
{
    return is_demo_flag;
}

void hccast_iptv_callback_event(hccast_iptv_evt_e event, void *arg)
{
    control_msg_t ctl_msg = { 0 };
    switch (event)
    {
        case HCCAST_IPTV_EVT_INVALID_CERT:
            ctl_msg.msg_type = MSG_TYPE_HCIPTV_INVALID_CERT;
            printf(">>!%s ,%d\n", __func__, __LINE__);
            is_demo_flag = true;
            break;
        case HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_SUCCESS:
            printf("%s(), line:%d. HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_SUCCESS\n", __func__, __LINE__);
            hccast_iptv_version_update_set(HCCAST_IPTV_APP_YT, (hccast_iptv_update_st *)arg);
            g_web_ctx.updated_state = YTB_UPDATE_SUCCESS;
            break;
        case HCCAST_IPTV_EVT_ALREADY_LATEST_VERSION:
            printf("%s(), line:%d. HCCAST_IPTV_EVT_ALREADY_LATEST_VERSION\n", __func__, __LINE__);
            hccast_iptv_version_update_set(HCCAST_IPTV_APP_YT, NULL);
            g_web_ctx.updated_state = YTB_UPDATE_FAIL;
            break;
        case HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_FAILED:
            printf("%s(), line:%d. HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_FAILED\n", __func__, __LINE__);
            g_web_ctx.updated_state = YTB_UPDATE_FAIL;
            break;
        default:
            break;
    }
    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }
    return;
}

void hciptv_y2b_service_init(hccast_iptv_notifier notifier)
{
    hccast_iptv_service_init();
    hccast_iptv_service_app_init(HCCAST_IPTV_APP_YT);
    g_web_ctx.iptv_inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
    hccast_iptv_app_config_st hccast_iptv_config = { 0 };
    hciptv_ytb_app_config_t *ytb_app_config;

    ytb_app_config = sysdata_get_iptv_app_config();
    hccast_iptv_config_get(g_web_ctx.iptv_inst, &hccast_iptv_config);
    ytb_app_config_read(&hccast_iptv_config, ytb_app_config);

    hccast_iptv_app_init(g_web_ctx.iptv_inst, &hccast_iptv_config, notifier);
    return;
}

int webiptv_req_get_cate_items(void)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_GET_CATE_ITEMS;
    return webiptv_send_msg(req);
}

int webiptv_req_get_cate_av_items(void)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_GET_CATE_AV_ITEMS;
    return webiptv_send_msg(req);
}

int webiptv_req_get_history_av_items(const char *history_ids)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_GET_HISTORY_AV_ITEMS;
    if (history_ids)
        snprintf(req->u.history_av_items.history_ids, sizeof(req->u.history_av_items.history_ids), "%s",
                 history_ids);
    return webiptv_send_msg(req);
}

int webiptv_req_get_page_av_items(webiptv_page_dir_e dir)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_GET_PAGE_AV_ITEMS;
    req->u.page_av_items.dir = dir;
    return webiptv_send_msg(req);
}

int webiptv_req_prefetch_page(void)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_PREFETCH_PAGE;
    return webiptv_send_msg(req);
}

int webiptv_req_get_av_link(videolink_ask_e ask)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_GET_AV_LINK;
    req->u.av_link.ask = ask;
    return webiptv_send_msg(req);
}

int webiptv_req_get_search_av_items(const char *search_key)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_GET_SEARCH_AV_ITEMS;
    if (search_key)
        snprintf(req->u.search_av_items.search_key, sizeof(req->u.search_av_items.search_key), "%s",
                 search_key);
    return webiptv_send_msg(req);
}

int webiptv_req_abort(void)
{
    webiptv_req_t *req = (webiptv_req_t *)calloc(1, sizeof(*req));
    if (!req)
        return -1;
    req->type = WEBIPTV_REQ_ABORT;
    return webiptv_send_msg(req);
}

const hccast_iptv_info_list_st *webiptv_get_av_list(void)
{
    return g_web_ctx.hc_av_list;
}

int webiptv_is_eoh(void)
{
    return g_web_ctx.video_list.is_eoh;
}

int webvideo_get_current_av_type(void)
{
    return g_web_ctx.video_list.av_type;
}

#endif

