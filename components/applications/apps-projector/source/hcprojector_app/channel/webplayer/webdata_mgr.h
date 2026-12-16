/*
 * @Description:
 * @Autor: Yanisin.chen
 * @Date: 2023-04-06 15:55:14
 */
/*
 * @Description:
 * @Autor: Yanisin.chen
 * @Date: 2023-03-29 19:17:20
 */
#ifndef __WEBDATA_MGR_H
#define __WEBDATA_MGR_H
#include <stdio.h> //printf()
#include <stdlib.h>
#include <string.h> //memcpy()
#include <unistd.h> //usleep()
#include <stdbool.h> //bool
#include <stdint.h> //uint32_t
#include <pthread.h>
#include <hccast/hccast_iptv.h>
#include "lvgl/lvgl.h"

#define WEBAPIS_RETRY_NUM 3

/* request/notify style like hsvc IptvMgr (request -> async notify)
 * Note: notify still uses control_msg_t (msg_type/msg_code), and data is read via *_data_get().
 */
#define WEBIPTV_CATE_ID_MAX_LEN        (16)
#define WEBIPTV_SEARCH_KEY_MAX_LEN     (256)
#define WEBIPTV_HISTORY_IDS_MAX_LEN    (768)

/* ========== Data structures for UI (copied data, not hccast pointers) ========== */

#define WEBIPTV_CATE_NAME_MAX_LEN    (32)
#define WEBIPTV_VIDEO_TITLE_MAX_LEN  (128)
#define WEBIPTV_VIDEO_ID_MAX_LEN     (32)
#define WEBIPTV_VIDEO_LINK_URL_LEN   (3072)

#define WEBIPTV_VIDEO_LIST_DEPTH     (800)

/* Video list state (minimal, legacy fields removed) */
typedef struct
{
    uint32_t is_eoh;                /* end of list flag */
    int av_type;                    /* current video type: 0 vod, 1 live */
} webvideo_list_t;

typedef enum
{
    CURRRENT_LINK_ASK,
    NEXT_LINK_ASK,
    PREV_LINK_ASK,
} videolink_ask_e;

typedef enum
{
    WEBIPTV_PAGE_PREV = 0,
    WEBIPTV_PAGE_NEXT,
} webiptv_page_dir_e;

typedef enum
{
    WEBIPTV_REQ_GET_CATE_ITEMS = 1,
    WEBIPTV_REQ_GET_CATE_AV_ITEMS,
    WEBIPTV_REQ_GET_HISTORY_AV_ITEMS,
    WEBIPTV_REQ_GET_PAGE_AV_ITEMS,
    WEBIPTV_REQ_PREFETCH_PAGE,      /* 预取下一批数据（静默，不发送UI消息） */
    WEBIPTV_REQ_GET_AV_LINK,
    WEBIPTV_REQ_GET_SEARCH_AV_ITEMS,
    WEBIPTV_REQ_ABORT,
} webiptv_req_type_e;

typedef struct
{
    webiptv_req_type_e type;
    union
    {
        struct
        {
            char cate_id[WEBIPTV_CATE_ID_MAX_LEN];
        } cate_av_items;
        struct
        {
            char history_ids[WEBIPTV_HISTORY_IDS_MAX_LEN];
        } history_av_items;
        struct
        {
            webiptv_page_dir_e dir;
        } page_av_items;
        struct
        {
            videolink_ask_e ask;
        } av_link;
        struct
        {
            char search_key[WEBIPTV_SEARCH_KEY_MAX_LEN];
        } search_av_items;
    } u;
} webiptv_req_t;

extern pthread_mutex_t pic_download_lock;
extern void *inst;

// mean something send to webservice_phtread

int webservice_pthread_create(void);
int webservice_pthread_delete(void);
void *list_nth_data(list_t *list, int n);
void *webvideo_url_data_get(void);
void webvideo_list_data_reset(void);
void *hciptv_handle_get(void);
void hccast_iptv_callback_event(hccast_iptv_evt_e event, void *arg);
void hciptv_y2b_service_init(hccast_iptv_notifier notifier);

/* request APIs (UI thread) */
int webiptv_req_get_cate_items(void);
int webiptv_req_get_cate_av_items(void);
int webiptv_req_get_history_av_items(const char *history_ids);
int webiptv_req_get_page_av_items(webiptv_page_dir_e dir);
int webiptv_req_prefetch_page(void);  /* 预取下一批数据 */
int webiptv_req_get_av_link(videolink_ask_e ask);
int webiptv_req_get_search_av_items(const char *search_key);
int webiptv_req_abort(void);

/* data access APIs (returns copied data, caller must NOT free) */
const hccast_iptv_info_list_st *webiptv_get_av_list(void);
int webiptv_is_eoh(void);
int webvideo_get_current_av_type(void);

/* ========== IPTV Catalog Data (REG -> CAT -> CHANNEL) ========== */

#define IPTV_CATALOG_ID_MAX_LEN    64
#define IPTV_CATALOG_NAME_MAX_LEN  64
#define IPTV_CATALOG_REG_MAX_LEN   8
#define IPTV_CATALOG_INIT_CAP      4   /* initial capacity */

/* Channel */
typedef struct
{
    char id[IPTV_CATALOG_ID_MAX_LEN];
    char name[IPTV_CATALOG_NAME_MAX_LEN];
} iptv_channel_t;

/* Category */
typedef struct
{
    char name[IPTV_CATALOG_NAME_MAX_LEN];
    iptv_channel_t *channels;           /* dynamic array */
    uint32_t channel_cnt;
    uint32_t channel_cap;               /* capacity */
} iptv_category_t;

/* Region */
typedef struct
{
    char reg[IPTV_CATALOG_REG_MAX_LEN];
    iptv_category_t *cates;             /* dynamic array */
    uint32_t cate_cnt;
    uint32_t cate_cap;                  /* capacity */
} iptv_region_t;

/* Top-level data */
typedef struct
{
    iptv_region_t *regions;             /* dynamic array */
    uint32_t region_cnt;
    uint32_t region_cap;                /* capacity */

    /* current selection */
    uint32_t cur_region_idx;
    uint32_t cur_cate_idx;
    uint32_t cur_channel_idx;
} iptv_channel_catalog_t;

/* API */
iptv_channel_catalog_t *iptv_catalog_get(void);
void iptv_catalog_reset(iptv_channel_catalog_t *data);

int iptv_catalog_add_channel(iptv_channel_catalog_t *data,
                          const char *reg,
                          const char *cate_name,
                          const char *ch_id, const char *ch_name);

iptv_region_t *iptv_catalog_find_region(iptv_channel_catalog_t *data, const char *reg);
iptv_category_t *iptv_catalog_find_category(iptv_region_t *region, const char *cate_name);
iptv_channel_t *iptv_catalog_find_channel(iptv_category_t *cate, const char *ch_id);

iptv_region_t *iptv_catalog_get_cur_region(iptv_channel_catalog_t *data);
iptv_category_t *iptv_catalog_get_cur_category(iptv_channel_catalog_t *data);
iptv_channel_t *iptv_catalog_get_cur_channel(iptv_channel_catalog_t *data);

#endif
