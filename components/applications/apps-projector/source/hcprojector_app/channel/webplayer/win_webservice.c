#include "app_config.h"
#include <stdbool.h>
#ifdef  HCIPTV_YTB_SUPPORT
#include "lvgl/lvgl.h"
#include "win_webservice.h"
#include "com_api.h"
#include "webdata_mgr.h"
#include "glist.h"
#include "screen.h"
#include "os_api.h"
#include "win_webplay.h"
#include "osd_com.h"
#include "setup.h"
#include "network_api.h"
#include "key_event.h"
#include "factory_setting.h"
#include "ffplayer.h"

#define WEBIPTV_CATE_IDX_SEARCH   (-1)
#define WEBIPTV_CATE_IDX_HISTORY  (-2)

/*
    reg  : iptv region id
    desc : The full name of the region
*/
region_code_t g_region_code[] =
{
    {.reg = "US", .desc = STR_REGION_US},
    {.reg = "HK", .desc = STR_REGION_HK},
    {.reg = "TW", .desc = STR_REGION_TW},
    {.reg = "JP", .desc = STR_REGION_JP},
};

/*
    reg  : hccast_iptv_video_quality_e
    desc : description
*/
quality_code_t g_quality_code[] =
{
    {.qual = HCCAST_IPTV_VIDEO_1080P, .desc = "1080P"},
    {.qual = HCCAST_IPTV_VIDEO_720P,  .desc = "720P"},
    {.qual = HCCAST_IPTV_VIDEO_480P,  .desc = "480P"},
};

/*
    sear        : hccast_iptv_video_quality_e
    desc        : description

    Relevance   : Resources are sorted based on their relevance to the search query. This is the default value for this parameter.
    Upload Date : Resources are sorted in reverse chronological order based on the date they were created.
    Rating      : Resources are sorted from highest to lowest rating.
    Title       : Resources are sorted alphabetically by title.
    View Count  : Resources are sorted from highest to lowest number of views. For live broadcasts,
                    videos are sorted by number of concurrent viewers while the broadcasts are ongoing.
    Video Count : Channels are sorted in descending order of their number of uploaded videos.
*/
search_option_t g_search_option[] =
{
    {.sear = HCCAST_IPTV_SEARCH_ORDER_RELEVANCE,  .desc = STR_RELEVANCE},
    {.sear = HCCAST_IPTV_SEARCH_ORDER_DATE,       .desc = STR_UPLOAD_DATE},
    {.sear = HCCAST_IPTV_SEARCH_ORDER_VIEWCOUNT,  .desc = STR_VIEW_COUNT},
    {.sear = HCCAST_IPTV_SEARCH_ORDER_RATING,     .desc = STR_RATING},
    {.sear = HCCAST_IPTV_SEARCH_ORDER_TITLE,      .desc = STR_TITLE}, /*It is not recommended that the page YouTube is not available above*/
    //{.sear = HCCAST_IPTV_SEARCH_ORDER_VIDEOCOUNT, .desc = "Video Count"}, /*unsupported*/
};

lv_obj_t *webservice_scr = NULL;
static lv_obj_t *top_cont = NULL;
static lv_obj_t *search_btn = NULL;     /* Search button in top container */
// static lv_obj_t *history_btn = NULL; /* History button (reserved for future) */
static lv_obj_t *list_obj = NULL;       /* Left container for category list */
static lv_obj_t *channel_list_obj = NULL; /* Right container for channel list */
static lv_obj_t *objcont = NULL;        /* Video preview grid */
static lv_group_t *gp;

static thumbnail_info_t thumb_info[SUBCONT] = {0};
static bool webservice_msg_flag = false; // Wait for the msg to return for the next key response
static char ytb_history_cate_id[33 * MAX_YTB_HISTORY_VIDEO_SAVE + 1];

static grid_list_data_t grid_list_data = {0};
static int g_cur_cate_idx = 0;    /* Selected index in category list */
static int g_cur_channel_idx = -1; /* Selected index in channel list */

typedef enum
{
    FOCUS_AREA_CATEGORY,
    FOCUS_AREA_CHANNEL,
    FOCUS_AREA_VIDEO_GRID
} focus_area_e;

/* Focus area tracker */
static focus_area_e g_focus_area = FOCUS_AREA_CATEGORY;

void main_cont_list_add_catalog(lv_obj_t *obj, iptv_channel_catalog_t *catalog);
static void category_list_populate(iptv_channel_catalog_t *catalog);
static void channel_list_populate(iptv_channel_catalog_t *catalog, uint32_t cate_idx, bool auto_select_first);
static void category_focus_changed(uint32_t cate_idx, bool auto_select_first);
static void webservice_init_first_cate_and_channel(iptv_channel_catalog_t *catalog);
static void channel_list_group_refocus(lv_obj_t *f_obj);
static void win_webservice_msg_handle(void *arg1, void *arg2);
static void event_handler_cate_list_btn_item(lv_event_t *event);
static void event_handler_channel_list_item(lv_event_t *event);
static void event_handler_sobjcont_item(lv_event_t *event);
void create_menu_cont(lv_obj_t *p);
int webservice_pic_downloaded(const hccast_iptv_info_list_st *av_list);
static int objcont_group_refocus(grid_list_data_t *obj_data);
int webservice_pic_download_stop(void);
void webservice_thumb_buffer_free(void);
void webservice_pic_flush_by_thumb_info(void);

void webservice_set_webservice_msg_flag(bool en)
{
    webservice_msg_flag = en;
}

static void list_obj_add_checked(lv_obj_t *obj)
{
    if (obj == NULL || !lv_obj_is_valid(obj))
        return;
    lv_obj_set_style_bg_color(obj, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(0x000000), 0);
}

static void list_obj_clear_checked(lv_obj_t *obj)
{
    if (obj == NULL || !lv_obj_is_valid(obj))
        return;
    lv_obj_set_style_bg_color(obj, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(0xffffff), 0);
}

static void create_top_cont(lv_obj_t *p)
{
    top_cont = lv_obj_create(p);
    lv_obj_set_size(top_cont, LV_PCT(100), LV_PCT(17));
    lv_obj_set_pos(top_cont, lv_pct(0), LV_PCT(0));
    lv_obj_set_style_radius(top_cont, 0, 0);
    lv_obj_set_style_bg_color(top_cont, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_width(top_cont, 0, 0);
    lv_obj_set_style_pad_all(top_cont, 3, 0);
    lv_obj_clear_flag(top_cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *img = lv_img_create(top_cont);
    lv_img_set_src(img, &Youtube_logo);
    lv_img_set_zoom(img, 210);  //to large set zoom with user size

    lv_obj_t *page_label = lv_label_create(top_cont);
    lv_obj_align(page_label, LV_ALIGN_BOTTOM_RIGHT, -10, 0);
    lv_label_set_text(page_label, "");
    lv_obj_set_style_text_color(page_label, lv_color_hex(0xffffff), 0);
    return;
}

static void grid_list_data_init(const hccast_iptv_info_list_st *list)
{
    if (list == NULL)
        return;
    grid_list_data.index = 0;
    grid_list_data.depth = SUBCONT;
    grid_list_data.list_cnt = list->list.len;
    grid_list_data.page_cnt = (grid_list_data.list_cnt + grid_list_data.depth - 1) / grid_list_data.depth;
    grid_list_data.page_idx = 1;
    grid_list_data.prefetch_pages = 2;
    grid_list_data.prefetching = false;
}

static void grid_list_data_update(const hccast_iptv_info_list_st *list)
{
    if (list == NULL)
        return;
    grid_list_data.list_cnt = list->list.len;
    grid_list_data.page_cnt = (grid_list_data.list_cnt + grid_list_data.depth - 1) / grid_list_data.depth;
}

grid_list_data_t *grid_list_data_get(void)
{
    return &grid_list_data;
}

static void grid_list_apply_pending_index(void)
{
    grid_list_data.index = grid_list_data.pending_index;
    grid_list_data.page_idx = grid_list_data.index / grid_list_data.depth + 1;
}

static void grid_list_display_flush_by_empty(void)
{
    for (int k = 0; k < SUBCONT; k++)
    {
        lv_obj_t *child_obj = lv_obj_get_child(objcont, k);
        lv_obj_clean(child_obj);
    }
}

static void grid_list_display_flush(bool is_reload, grid_list_data_t *grid_list, const hccast_iptv_info_list_st *av_list)
{
    int j = 0;
    hccast_iptv_info_node_st *video_node = NULL;
    if (is_reload == false)
    {
        webservice_pic_download_stop();
        lv_refr_now(lv_disp_get_default());
    }

    for (int k = 0; k < SUBCONT; k++)
    {
        lv_obj_t *child_obj = lv_obj_get_child(objcont, k);
        if (child_obj)
            lv_obj_clean(child_obj);
    }

    if (av_list != NULL)
    {
        uint32_t page_start = (grid_list->page_idx - 1) * grid_list->depth;
        for (uint32_t i = page_start; i < page_start + grid_list->depth; i++)
        {
            video_node = (hccast_iptv_info_node_st *)list_nth_data((list_t *)&av_list->list, i);
            if (video_node != NULL)
            {
                lv_obj_t *subobj = lv_obj_get_child(objcont, j);
                lv_obj_t *label = lv_label_create(subobj);
                lv_obj_set_size(label, lv_pct(100), LV_SIZE_CONTENT);
                lv_obj_set_align(label, LV_ALIGN_BOTTOM_MID);
                lv_obj_set_style_text_color(label, lv_color_hex(0xffffff), 0);
                lv_obj_set_style_text_font(label, &YTB_MID_FONT, 0);
                lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
                lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
                lv_label_set_text(label, video_node->title);

                lv_obj_t *img_cont = lv_obj_create(subobj);
                lv_obj_set_style_bg_opa(img_cont, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_width(img_cont, 0, 0);
                lv_obj_clear_flag(img_cont, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_clear_flag(img_cont, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_set_size(img_cont, LV_PCT(59), lv_pct(62));
                lv_obj_set_align(img_cont, LV_ALIGN_TOP_LEFT);
                thumb_info[j].img_obj = lv_img_create(img_cont);
                lv_obj_set_size(thumb_info[j].img_obj, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
                lv_obj_center(thumb_info[j].img_obj);
                lv_img_set_src(thumb_info[j].img_obj, &thumbnail_default);
                if (is_reload == false)
                    thumb_info[j].is_data_ready = false;

                lv_obj_t *label_cont = lv_obj_create(subobj);
                lv_obj_set_size(label_cont, LV_PCT(41), LV_PCT(62));
                lv_obj_set_style_bg_opa(label_cont, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_width(label_cont, 0, 0);
                lv_obj_clear_flag(label_cont, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_clear_flag(label_cont, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_align_to(label_cont, img_cont, LV_ALIGN_OUT_RIGHT_MID, 0, 0);

                lv_obj_t *total_tim = lv_label_create(label_cont);
                lv_obj_set_align(total_tim, LV_ALIGN_TOP_LEFT);
                char time_fmt[16] = {0};
                memset(time_fmt, 0, 16);
                lv_obj_set_style_text_font(total_tim, &YTB_MID_FONT, 0);
                if (video_node->type == 0 && video_node->duration != NULL) // (0: vod, 1: live)
                {
                    sprintf(time_fmt, "%s", video_node->duration);
                    lv_obj_set_style_text_color(total_tim, lv_color_hex(0xffffff), 0);
                }
                else if (video_node->type == 1)
                {
                    sprintf(time_fmt, "LIVE");
                    lv_obj_set_style_text_color(total_tim, lv_color_hex(0xED1C24), 0); //red
                }
                lv_label_set_text(total_tim, time_fmt);

                if (video_node->viewCount > 0)
                {
                    lv_obj_t *view = lv_label_create(label_cont);
                    lv_obj_set_align(view, LV_ALIGN_BOTTOM_LEFT);
                    lv_label_set_text_fmt(view, "view: \n%ld", video_node->viewCount);
                    lv_obj_set_style_text_color(view, lv_color_hex(0xffffff), 0);
                    lv_obj_set_style_text_font(view, &YTB_MID_FONT, 0);
                }

                j++;

            }
        }
        lv_obj_t *pagelabel = lv_obj_get_child(top_cont, 1);
        lv_label_set_text_fmt(pagelabel, "[%ld / %ld]", grid_list->page_idx, grid_list->page_cnt);
        // video thumb downloading and then to flush thumb when downloaded
        // before dowmloaded new pic stop downloading pic if it is not ready
        if (is_reload == false)
        {
            webservice_pic_downloaded(av_list);
        }
        else if (is_reload == true)
        {
            // flush something when from webplayscr into, flush thumb whitout loaded
            webservice_pic_flush_by_thumb_info();
        }
    }
}

/* 计算按键后的目标 index，不修改 grid_list */
static uint32_t grid_list_calc_next_index(grid_list_data_t *grid_list, uint32_t lv_key)
{
    uint32_t idx = grid_list->index;
    int step;

    switch (lv_key)
    {
        case LV_KEY_UP:
            if (idx >= 2) idx -= 2;
            break;
        case LV_KEY_DOWN:
            idx += 2;
            break;
        case LV_KEY_LEFT:
            if (idx >= 1) idx--;
            break;
        case LV_KEY_RIGHT:
            idx++;
            break;
        case LV_KEY_PREV:
            step = idx % SUBCONT + SUBCONT;
            if (idx >= (uint32_t)step) idx -= step;
            break;
        case LV_KEY_NEXT:
            step = SUBCONT - (idx % SUBCONT);
            idx += step;
            break;
    }
    return idx;
}
/**
 * @description: handle focus, update gridlist struct when key input in objcont
 * @param {uint32_t} lv_key
 * @param {hccast_iptv_info_list_st*} av_list
 * @return {bool} true if need load more data
 */
static bool grid_list_key_ctrl(lv_obj_t *obj, uint32_t lv_key, const hccast_iptv_info_list_st *av_list)
{
    (void)obj;
    if (av_list == NULL)
        return false;

    uint32_t list_len = grid_list_data.list_cnt;  /* 使用页面绘制时的视频数，而非实时数量 */
    uint32_t next_index = grid_list_calc_next_index(&grid_list_data, lv_key);

    /* 目标 index 超出已有数据 */
    if (next_index >= list_len)
    {
        if (webiptv_is_eoh())
            return false;  /* 已到末尾，不移动 */
        /* 保存目标 index，请求成功后再应用 */
        grid_list_data.pending_index = next_index;
        return true;
    }

    /* 正常更新 index */
    uint32_t old_page_idx = grid_list_data.page_idx;
    grid_list_data.index = next_index;
    grid_list_data.page_idx = grid_list_data.index / grid_list_data.depth + 1;

    uint32_t prefetch_threshold = grid_list_data.prefetch_pages * grid_list_data.depth;
    uint32_t fetched_len = av_list->list.len;
    if (!grid_list_data.prefetching && !webiptv_is_eoh() && grid_list_data.index + prefetch_threshold >= fetched_len)
    {
        grid_list_data.prefetching = true;
        webiptv_req_prefetch_page();
    }

    uint32_t ui_pos = grid_list_data.index % grid_list_data.depth;
    if (lv_obj_is_valid(lv_obj_get_child(objcont, ui_pos)))
        lv_group_focus_obj(lv_obj_get_child(objcont, ui_pos));

    if (old_page_idx != grid_list_data.page_idx)
        grid_list_display_flush(false, &grid_list_data, av_list);

    return false;
}

static bool grid_list_get_item_index(int ui_pos, const hccast_iptv_info_list_st *av_list, uint32_t *index_out)
{
    if (!av_list || !index_out || ui_pos < 0 || grid_list_data.depth == 0)
        return false;

    if ((uint32_t)ui_pos >= grid_list_data.depth)
        return false;

    uint32_t page_start = (grid_list_data.page_idx > 0 ? grid_list_data.page_idx - 1 : 0) * grid_list_data.depth;
    uint32_t list_index = page_start + (uint32_t)ui_pos;
    if (list_index >= grid_list_data.list_cnt || list_index >= av_list->list.len)
        return false;

    if (!list_nth_data((list_t *)&av_list->list, (int)list_index))
        return false;

    *index_out = list_index;
    return true;
}

static bool webservice_grid_has_video(int ui_pos, const hccast_iptv_info_list_st *av_list, uint32_t *index_out)
{
    return grid_list_get_item_index(ui_pos, av_list, index_out);
}

static bool webservice_grid_focus_item(lv_obj_t *target, int ui_pos)
{
    const hccast_iptv_info_list_st *av_list = webiptv_get_av_list();
    uint32_t list_index = 0;

    if (!webservice_grid_has_video(ui_pos, av_list, &list_index))
    {
        return false;
    }

    grid_list_data.index = list_index;
    grid_list_data.page_idx = grid_list_data.index / grid_list_data.depth + 1;
    g_focus_area = FOCUS_AREA_VIDEO_GRID;

    if (target && lv_obj_is_valid(target))
        lv_group_focus_obj(target);

    return true;
}

/* Populate category list (left column) */
static void category_list_populate(iptv_channel_catalog_t *catalog)
{
    if (!list_obj)
        return;

    lv_obj_clean(list_obj);
    lv_obj_set_style_pad_hor(list_obj, 0, 0);

    lv_obj_t *btn = lv_btn_create(list_obj);
    lv_obj_add_event_cb(btn, event_handler_cate_list_btn_item, LV_EVENT_ALL, 0);
    lv_obj_set_width(btn, lv_pct(100));
    lv_obj_set_style_bg_color(btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_text_color(btn, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(btn, 3, 0);
    lv_obj_set_style_border_color(btn, lv_palette_lighten(LV_PALETTE_RED, 1), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_color(btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_outline_width(btn, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_radius(btn, 0, 0);

    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, PREBUILD_SERARCH_CATEGORY);
    lv_obj_set_style_text_font(label, &YTB_LARGET_FONT, 0);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);

    /* store search index */
    lv_obj_set_user_data(btn, (void *)(uintptr_t)WEBIPTV_CATE_IDX_SEARCH);

    /* Update global search_btn pointer to this new object */
    search_btn = btn;

    /* Add category items */
    iptv_region_t *region = iptv_catalog_get_cur_region(catalog);
    if (!region)
        return;

    for (uint32_t c = 0; c < region->cate_cnt; c++)
    {
        iptv_category_t *cate = &region->cates[c];

        lv_obj_t *btn = lv_btn_create(list_obj);
        lv_obj_add_event_cb(btn, event_handler_cate_list_btn_item, LV_EVENT_ALL, 0);
        lv_obj_set_width(btn, lv_pct(100));
        lv_obj_set_style_bg_color(btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_text_color(btn, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_FULL, 0);
        lv_obj_set_style_border_width(btn, 3, 0);
        lv_obj_set_style_border_color(btn, lv_palette_lighten(LV_PALETTE_RED, 1), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_border_color(btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_outline_width(btn, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_radius(btn, 0, 0);

        lv_obj_t *label = lv_label_create(btn);
        lv_label_set_text(label, cate->name);
        lv_obj_set_style_text_font(label, &YTB_LARGET_FONT, 0);
        lv_obj_set_width(label, lv_pct(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);

        /* store category index in user_data */
        lv_obj_set_user_data(btn, (void *)(uintptr_t)c);
    }
}

/* Populate channel list (right column) for a specific category */
static void channel_list_populate(iptv_channel_catalog_t *catalog, uint32_t cate_idx, bool auto_select_first)
{
    if (!channel_list_obj)
        return;

    lv_obj_clean(channel_list_obj);

    iptv_region_t *region = iptv_catalog_get_cur_region(catalog);
    if (!region || cate_idx >= region->cate_cnt)
        return;

    iptv_category_t *cate = &region->cates[cate_idx];

    for (uint32_t ch = 0; ch < cate->channel_cnt; ch++)
    {
        iptv_channel_t *channel = &cate->channels[ch];

        lv_obj_t *btn = lv_btn_create(channel_list_obj);
        lv_obj_add_event_cb(btn, event_handler_channel_list_item, LV_EVENT_ALL, 0);
        lv_obj_set_width(btn, lv_pct(100));
        lv_obj_set_style_bg_color(btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_text_color(btn, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_FULL, 0);
        lv_obj_set_style_border_width(btn, 3, 0);
        lv_obj_set_style_border_color(btn, lv_palette_lighten(LV_PALETTE_RED, 1), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_border_color(btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_outline_width(btn, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_radius(btn, 0, 0);

        lv_obj_t *label = lv_label_create(btn);
        lv_label_set_text(label, channel->name);
        lv_obj_set_style_text_font(label, &YTB_LARGET_FONT, 0);
        lv_obj_set_width(label, lv_pct(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);

        /* store cat/channel index for event handler */
        lv_obj_set_user_data(btn, (void *)(uintptr_t)((cate_idx << 16) | ch));
    }

    /* Select channel based on auto_select_first flag and current video / selection state */
    if (cate->channel_cnt > 0)
    {
        int selected_idx = -1;

        /* Check if we already have videos loaded in the grid */
        const hccast_iptv_info_list_st *av_list = webiptv_get_av_list();
        bool has_videos = (av_list && av_list->list.len > 0);

        if (auto_select_first)
        {
            /* 初始化场景（第一次进来或切换地区后）：优先选中第一个 channel */
            /* 如果有视频列表，先尝试匹配当前播放的 channel */
            /* 初始化场景（第一次进来或切换地区后）：优先选中第一个 channel */
            selected_idx = 0;

            lv_obj_t *target_channel = lv_obj_get_child(channel_list_obj, selected_idx);
            if (target_channel)
            {
                /* 仅在明确标识要勾选第一个频道（初始化场景或按下确认）时，才进行视觉勾选 */
                list_obj_add_checked(target_channel);
                g_cur_channel_idx = selected_idx;
                catalog->cur_channel_idx = (uint32_t)selected_idx;
            }
        }
        else if (g_cur_channel_idx >= 0)
        {
            /*
             * Check if we are repopulating the "Active" category (the one currently playing/confirmed).
             * If so, try to restore the selection from catalog->cur_channel_idx.
             */
            if (catalog && cate_idx == catalog->cur_cate_idx && catalog->cur_channel_idx < cate->channel_cnt)
            {
                int restore_idx = (int)catalog->cur_channel_idx;
                lv_obj_t *restore_channel = lv_obj_get_child(channel_list_obj, restore_idx);
                if (restore_channel)
                {
                    /* Restore visual selection for the active category's active channel */
                    list_obj_add_checked(restore_channel);
                    g_cur_channel_idx = restore_idx;
                }
                else
                {
                    g_cur_channel_idx = -1;
                }
            }
            else
            {
                /* Different category: Do NOT clear g_cur_channel_idx.
                 * We want to remember the active selection so it can be restored
                 * if the user navigates back to the active category.
                 */
            }
        }
    }
}

/* Apply "Checked" style (White background) to the specific category index only */
static void category_apply_selection_by_index(uint32_t cate_idx)
{
    if (cate_idx == WEBIPTV_CATE_IDX_SEARCH)
    {
        list_obj_add_checked(search_btn);
        g_cur_cate_idx = WEBIPTV_CATE_IDX_SEARCH;
        g_cur_channel_idx = -1;

        if (channel_list_obj)
        {
            lv_obj_clean(channel_list_obj);
        }
    }
    else
    {
        list_obj_clear_checked(search_btn);
    }

    /* HISTORY_FRAMEWORK_PRESET: Handle History Button Selection
    if (history_btn)
    {
        if (cat_idx == WEBIPTV_CATE_IDX_HISTORY)
        {
            list_obj_add_checked(history_btn);
            g_cur_cate_idx = -1;

            if (channel_list_obj)
            {
                uint32_t child_cnt = lv_obj_get_child_cnt(channel_list_obj);
                for (uint32_t i = 0; i < child_cnt; i++)
                {
                    lv_obj_t *child = lv_obj_get_child(channel_list_obj, i);
                    if (child) list_obj_clear_checked(child);
                }
            }
        }
        else
        {
            list_obj_clear_checked(history_btn);
        }
    }
    */

    if (!list_obj) return;

    uint32_t child_cnt = lv_obj_get_child_cnt(list_obj);
    for (uint32_t i = 0; i < child_cnt; i++)
    {
        lv_obj_t *child = lv_obj_get_child(list_obj, i);
        if (!child) continue;

        uintptr_t udata = (uintptr_t)lv_obj_get_user_data(child);
        if (udata == cate_idx)
        {
            list_obj_add_checked(child);
            g_cur_cate_idx = (int)cate_idx;
        }
        else
        {
            list_obj_clear_checked(child);
        }
    }
}

/* Handle category focus change - update channel list ONLY (Preview mode) */
static void category_focus_changed(uint32_t cat_idx, bool auto_select_first)
{
    if (cat_idx == WEBIPTV_CATE_IDX_SEARCH)
    {
        lv_obj_clean(channel_list_obj);
        return;
    }

    iptv_channel_catalog_t *catalog = iptv_catalog_get();
    if (!catalog)
        return;

    iptv_region_t *region = iptv_catalog_get_cur_region(catalog);
    if (!region || cat_idx >= region->cate_cnt)
        return;

    channel_list_populate(catalog, cat_idx, auto_select_first);
}

/* Group management for Search and Category list (left side) */
static void category_group_refocus(int idx)
{
    lv_group_t *g = lv_group_get_default();
    if (!g)
        return;

    lv_group_remove_all_objs(g);

    /* Add all category items */
    if (list_obj && lv_obj_is_valid(list_obj))
    {
        uint32_t child_cnt = lv_obj_get_child_cnt(list_obj);
        for (uint32_t i = 0; i < child_cnt; i++)
        {
            lv_obj_t *child = lv_obj_get_child(list_obj, i);
            if (child && lv_obj_is_valid(child) && lv_obj_has_flag(child, LV_OBJ_FLAG_CLICKABLE))
            {
                lv_group_add_obj(g, child);
            }
        }
    }

    /* Focus on target object */
    if (idx >= 0)
    {
        lv_obj_t *child = lv_obj_get_child(list_obj, idx + PREBUILD_CATEGORY_CNT);
        lv_group_focus_obj(child);
    }
    else if (idx == WEBIPTV_CATE_IDX_SEARCH)
    {
        lv_group_focus_obj(search_btn);
    }
    else
    {
        lv_obj_t *child = lv_obj_get_child(list_obj, PREBUILD_CATEGORY_CNT);
        lv_group_focus_obj(child);
    }
}

/* Group management for Channel list (right side) */
static void channel_list_group_refocus(lv_obj_t *f_obj)
{
    lv_group_t *g = lv_group_get_default();
    if (!g)
        return;

    lv_group_remove_all_objs(g);

    /* Add all channel items */
    if (channel_list_obj && lv_obj_is_valid(channel_list_obj))
    {
        uint32_t child_cnt = lv_obj_get_child_cnt(channel_list_obj);
        for (uint32_t i = 0; i < child_cnt; i++)
        {
            lv_obj_t *child = lv_obj_get_child(channel_list_obj, i);
            if (child && lv_obj_is_valid(child) && lv_obj_has_flag(child, LV_OBJ_FLAG_CLICKABLE))
            {
                lv_group_add_obj(g, child);
            }
        }
    }

    /* Focus on target object */
    if (f_obj && lv_obj_is_valid(f_obj))
    {
        lv_group_focus_obj(f_obj);
    }
    else if (channel_list_obj && lv_obj_is_valid(channel_list_obj) && lv_obj_get_child_cnt(channel_list_obj) > 0)
    {
        lv_obj_t *first_ch = lv_obj_get_child(channel_list_obj, 0);
        if (first_ch && lv_obj_is_valid(first_ch))
        {
            lv_group_focus_obj(first_ch);
        }
    }
}

/* Add list items from iptv_channel_catalog_t structure (wrapper for compatibility) */
void main_cont_list_add_catalog(lv_obj_t *obj, iptv_channel_catalog_t *catalog)
{
    (void)obj;  /* unused, we use global list_obj and channel_list_obj */

    /* Ensure objects are created before populating */
    if (!list_obj || !channel_list_obj)
        return;

    /* Reset focus area */
    g_focus_area = FOCUS_AREA_CATEGORY;

    /* Populate category list */
    category_list_populate(catalog);

    /* Populate channel list with first category */
    if (catalog)
    {
        iptv_region_t *region = iptv_catalog_get_cur_region(catalog);
        if (region && region->cate_cnt > 0)
        {
            if (catalog->cur_cate_idx >= region->cate_cnt)
                catalog->cur_cate_idx = 0;

            channel_list_populate(catalog, catalog->cur_cate_idx, true);

            /* channel_list_populate handles g_cur_channel_idx, just sync catalog */
            if (g_cur_channel_idx >= 0)
                catalog->cur_channel_idx = g_cur_channel_idx;
            else
                catalog->cur_channel_idx = 0;

            /* Set initial focus to first channel */
            if (channel_list_obj && lv_obj_get_child_cnt(channel_list_obj) > 0)
            {
                lv_obj_t *first_channel = lv_obj_get_child(channel_list_obj, 0);
                if (first_channel)
                {
                    channel_list_group_refocus(first_channel);
                    g_focus_area = FOCUS_AREA_CHANNEL;
                }
            }
        }
    }

    /* If no channel available, fallback to category group */
    if (g_focus_area == FOCUS_AREA_CATEGORY)
    {
        category_group_refocus(0);
    }
}

void create_main_cont(lv_obj_t *p)
{
    lv_obj_t *main_cont = lv_obj_create(p);
    lv_obj_set_size(main_cont, lv_pct(100), lv_pct(75));
    lv_obj_set_pos(main_cont, lv_pct(0), LV_PCT(17));
    lv_obj_set_style_pad_all(main_cont, 0, 0);
    lv_obj_set_style_radius(main_cont, 0, 0);
    lv_obj_set_style_bg_color(main_cont, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_width(main_cont, 0, 0);

    /* Left container for search, category and channel lists (35%) */
    lv_obj_t *left_cont = lv_obj_create(main_cont);
    lv_obj_set_align(left_cont, LV_ALIGN_LEFT_MID);
    lv_obj_set_size(left_cont, lv_pct(35), lv_pct(100));
    lv_obj_set_style_pad_all(left_cont, 0, 0);
    lv_obj_set_style_radius(left_cont, 0, 0);
    lv_obj_set_style_bg_color(left_cont, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_width(left_cont, 4, 0);
    lv_obj_set_style_border_side(left_cont, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_color(left_cont, lv_color_hex(0x3f9cd6), 0);
    lv_obj_clear_flag(left_cont, LV_OBJ_FLAG_SCROLLABLE);

    // /* Search and History button container at top of left container */
    // lv_obj_t *search_cont = lv_obj_create(left_cont);
    // lv_obj_set_align(search_cont, LV_ALIGN_TOP_MID);
    // lv_obj_set_size(search_cont, lv_pct(100), LV_SIZE_CONTENT);
    // lv_obj_set_style_pad_all(search_cont, 0, 0);
    // lv_obj_set_style_radius(search_cont, 0, 0);
    // lv_obj_set_style_bg_color(search_cont, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    // lv_obj_set_style_border_width(search_cont, 0, 0);
    // lv_obj_clear_flag(search_cont, LV_OBJ_FLAG_SCROLLABLE);
    // lv_obj_set_flex_flow(search_cont, LV_FLEX_FLOW_ROW);
    // lv_obj_set_flex_align(search_cont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    // /* Search button */
    // search_btn = lv_btn_create(search_cont);
    // lv_obj_add_event_cb(search_btn, event_handler_cate_list_btn_item, LV_EVENT_ALL, 0);
    // lv_obj_set_size(search_btn, lv_pct(100), LV_SIZE_CONTENT);
    // lv_obj_set_style_pad_all(search_btn, 8, 0);
    // lv_obj_set_style_bg_color(search_btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    // lv_obj_set_style_text_color(search_btn, lv_color_hex(0xffffff), 0);
    // lv_obj_set_style_border_side(search_btn, LV_BORDER_SIDE_FULL, 0);
    // lv_obj_set_style_border_width(search_btn, 3, 0);
    // lv_obj_set_style_border_color(search_btn, lv_palette_lighten(LV_PALETTE_RED, 1), LV_STATE_FOCUS_KEY);
    // lv_obj_set_style_border_color(search_btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    // lv_obj_set_style_outline_width(search_btn, 0, LV_STATE_FOCUS_KEY);
    // lv_obj_set_style_radius(search_btn, 0, 0);
    // lv_obj_t *search_label = lv_label_create(search_btn);
    // lv_label_set_text(search_label, PREBUILD_SERARCH_CATEGORY);
    // lv_obj_set_style_text_font(search_label, &YTB_LARGET_FONT, 0);
    // lv_obj_set_style_text_align(search_label, LV_TEXT_ALIGN_CENTER, 0);
    // lv_obj_align(search_label, LV_ALIGN_CENTER, 0, 0);
    // lv_obj_set_user_data(search_btn, (void *)(uintptr_t)WEBIPTV_CATE_IDX_SEARCH);  /* special marker for search */

    /* HISTORY_FRAMEWORK_PRESET: To enable History, uncomment this and change search_btn size to pct(50)
    history_btn = lv_btn_create(search_cont);
    lv_obj_add_event_cb(history_btn, event_handler_cate_list_btn_item, LV_EVENT_ALL, 0);
    lv_obj_set_size(history_btn, lv_pct(50), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(history_btn, 8, 0);
    lv_obj_set_style_bg_color(history_btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_text_color(history_btn, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_border_color(history_btn, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_side(history_btn, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(history_btn, 3, 0);
    lv_obj_set_style_border_color(history_btn, lv_palette_lighten(LV_PALETTE_RED, 1), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(history_btn, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_radius(history_btn, 0, 0);
    lv_obj_t *history_label = lv_label_create(history_btn);
    lv_label_set_text(history_label, "History");
    lv_obj_set_style_text_font(history_label, &YTB_LARGET_FONT, 0);
    lv_obj_set_style_text_align(history_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(history_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_user_data(history_btn, (void *)(uintptr_t)0xFFFFFFFE);
    */

    /* Lists container below search */
    lv_obj_t *lists_cont = lv_obj_create(left_cont);
    lv_obj_set_align(lists_cont, LV_ALIGN_BOTTOM_MID);
    lv_obj_set_size(lists_cont, lv_pct(100), lv_pct(100));
    lv_obj_set_style_pad_all(lists_cont, 0, 0);
    lv_obj_set_style_radius(lists_cont, 0, 0);
    lv_obj_set_style_bg_color(lists_cont, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_width(lists_cont, 0, 0);
    lv_obj_clear_flag(lists_cont, LV_OBJ_FLAG_SCROLLABLE);

    /* Category list (left column, 50% of lists_cont) */
    list_obj = lv_list_create(lists_cont);
    lv_obj_set_align(list_obj, LV_ALIGN_TOP_LEFT);
    lv_obj_set_size(list_obj, lv_pct(50), lv_pct(100));
    lv_obj_set_style_pad_all(list_obj, 0, 0);
    lv_obj_set_style_pad_top(list_obj, 0, 0);
    lv_obj_set_style_pad_bottom(list_obj, 0, 0);
    lv_obj_set_style_pad_left(list_obj, 0, 0);
    lv_obj_set_style_pad_right(list_obj, 0, 0);
    lv_obj_set_style_border_width(list_obj, 2, 0);
    lv_obj_set_style_radius(list_obj, 0, 0);
    lv_obj_set_style_bg_color(list_obj, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_side(list_obj, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_color(list_obj, lv_color_hex(0x555555), 0);

    /* Channel list (right column, 50% of lists_cont) */
    channel_list_obj = lv_list_create(lists_cont);
    lv_obj_set_align(channel_list_obj, LV_ALIGN_TOP_RIGHT);
    lv_obj_set_size(channel_list_obj, lv_pct(50), lv_pct(100));
    lv_obj_set_style_pad_all(channel_list_obj, 0, 0);
    lv_obj_set_style_pad_top(channel_list_obj, 0, 0);
    lv_obj_set_style_pad_bottom(channel_list_obj, 0, 0);
    lv_obj_set_style_pad_left(channel_list_obj, 0, 0);
    lv_obj_set_style_pad_right(channel_list_obj, 0, 0);
    /* Add transparent border to match list_obj border width for alignment */
    lv_obj_set_style_border_width(channel_list_obj, 2, 0);
    lv_obj_set_style_border_side(channel_list_obj, LV_BORDER_SIDE_NONE, 0);
    lv_obj_set_style_border_color(channel_list_obj, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_radius(channel_list_obj, 0, 0);
    lv_obj_set_style_bg_color(channel_list_obj, lv_color_hex(BLACKCOLOR_LEVEL1), 0);

    /* Video preview grid (right, 65%) */
    objcont = lv_obj_create(main_cont);
    lv_obj_set_align(objcont, LV_ALIGN_RIGHT_MID);
    lv_obj_set_size(objcont, lv_pct(65), lv_pct(100));
    lv_obj_set_flex_flow(objcont, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(objcont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(objcont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(objcont, 0, 0);
    lv_obj_set_style_bg_color(objcont, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_border_width(objcont, 0, 0);

    for (int i = 0; i < SUBCONT; i++)
    {
        lv_obj_t *subobjcont = lv_obj_create(objcont);
        lv_obj_set_size(subobjcont, lv_pct(43), lv_pct(43));
        lv_obj_clear_flag(subobjcont, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(subobjcont, lv_color_hex(BLACKCOLOR_LEVEL2), 0);
        lv_obj_set_style_border_width(subobjcont, 3, 0);
        lv_obj_set_style_border_color(subobjcont, lv_color_hex(BLACKCOLOR_LEVEL2), 0);
        lv_obj_set_style_border_color(subobjcont, lv_color_hex(0xFF0000), LV_STATE_FOCUSED);
        lv_obj_set_style_border_color(subobjcont, lv_color_hex(0xFF0000), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_width(subobjcont, 0, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_width(subobjcont, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_text_color(subobjcont, lv_color_hex(0xffffff), 0);
    }

    /* Add event callbacks for video preview grid */
    for (int j = 0; j < SUBCONT; j++)
    {
        lv_obj_t *tmp_obj = lv_obj_get_child(objcont, j);
        if (tmp_obj)
            lv_obj_add_event_cb(tmp_obj, event_handler_sobjcont_item, LV_EVENT_ALL, 0);
    }
}

void create_bottom_cont(lv_obj_t *p)
{
    lv_obj_t *foot = lv_obj_create(p);
    lv_obj_set_size(foot, LV_PCT(100), LV_PCT(8));
    lv_obj_set_pos(foot, lv_pct(0), LV_PCT(92));
    lv_obj_set_style_bg_color(foot, lv_color_hex(0x303030), 0);
    lv_obj_set_style_bg_opa(foot, LV_OPA_100, 0);
    lv_obj_set_style_border_width(foot, 2, 0);
    lv_obj_set_style_border_side(foot, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(foot, lv_color_hex(0x303030), 0);
    lv_obj_set_style_border_opa(foot, LV_OPA_100, 0);
    lv_obj_set_style_outline_width(foot, 0, 0);
    lv_obj_set_style_pad_all(foot, 0, 0);
    lv_obj_set_style_pad_gap(foot, 0, 0);
    lv_obj_set_style_radius(foot, 0, 0);

    lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_ROW);
    lv_obj_t *obj, *label, *img;
    lv_img_dsc_t *img_dsc[4] = {&MENU_IMG_LIST_PAGE, &MENU_IMG_LIST_TABLE, &MENU_IMG_LIST_OK, &MENU_IMG_LIST_MENU};

    int foot_map[4] = {STR_FOOT_PAGE, STR_FOOT_MENU, STR_FOOT_SURE, STR_FOOT_OFF};
    for (int i = 0; i < 4; i++)
    {
        obj = lv_obj_create(foot);
        lv_obj_set_size(obj, LV_PCT(25), LV_PCT(100));
        lv_obj_set_style_pad_ver(obj, 2, 0);
        lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        //lv_obj_set_style_pad_hor(obj, LV_PCT(20), 0);
        set_pad_and_border_and_outline(obj);

        lv_obj_set_style_radius(obj, 0, 0);
        lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);

        img = lv_img_create(obj);
        lv_img_set_src(img, img_dsc[i]);
        //lv_obj_align(img, LV_ALIGN_TOP_LEFT, LV_PCT(30), 0);
        label = lv_label_create(obj);
        lv_obj_align_to(label, img, LV_ALIGN_OUT_RIGHT_MID, 2, -10);
        lv_label_set_recolor(label, true);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);

        //language_choose_add_label1(label, );
        set_label_text2(label, foot_map[i], FONT_NORMAL);
    }

}
int win_webservice_open(void *args)
{
    create_top_cont(webservice_scr);
    create_main_cont(webservice_scr);
    create_bottom_cont(webservice_scr);
    return 0;
}

int webservice_init(void *args)
{
    // webservice_pthread_create();
    // has start youtube pthread when press key
    gp = lv_group_create();
    gp->auto_focus_dis = 1;
    lv_group_set_default(gp);
    lv_indev_set_group(indev_keypad, gp);     // 键盘
    // lv_group_add_obj(gp,webservice_scr);
    // lv_group_focus_obj(webservice_scr);
    win_webservice_open(NULL);
    return 0;
}

int webservice_deinit(void *args)
{
    // webservice_pthread_delete();
    lv_group_remove_all_objs(gp);
    lv_group_del(gp);
    lv_obj_clean(webservice_scr);
    if (win_data_buffing_is_open())
    {
        win_data_buffing_close();
    }
    win_msgbox_msg_close();
    return 0;
}

static void screen_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t *target = lv_event_get_target(event);
    if (code == LV_EVENT_SCREEN_LOAD_START)
    {
        printf("g_cur_cate_idx : %d\n", g_cur_cate_idx);
        webservice_init(NULL);
        if (lv_scr_act() == webplay_scr)
        {
            /* from webplay_scr turn into webservice scr */
            iptv_channel_catalog_t *catalog = iptv_catalog_get();
            int saved_channel_idx = g_cur_channel_idx;

            /* rebuild category and channel list */
            category_list_populate(catalog);
            iptv_region_t *region = iptv_catalog_get_cur_region(catalog);

            channel_list_populate(catalog, (uint32_t)g_cur_cate_idx, false);

            /* restore category selection */
            if (g_cur_cate_idx == WEBIPTV_CATE_IDX_SEARCH)
            {
                category_apply_selection_by_index(WEBIPTV_CATE_IDX_SEARCH);
                if (search_btn)
                {
                    lv_group_focus_obj(search_btn);
                    g_focus_area = FOCUS_AREA_CATEGORY;
                }
            }
            else if (g_cur_cate_idx >= 0 && list_obj)
            {
                // /* Clear any previous checked state to avoid double-selected categories */
                // uint32_t child_cnt = lv_obj_get_child_cnt(list_obj);
                // for (uint32_t i = 0; i < child_cnt; i++)
                // {
                //     lv_obj_t *child = lv_obj_get_child(list_obj, i);
                //     if (child)
                //         list_obj_clear_checked(child);
                // }

                lv_obj_t *target_item = lv_obj_get_child(list_obj, g_cur_cate_idx + PREBUILD_CATEGORY_CNT);
                if (target_item)
                {
                    list_obj_add_checked(target_item);
                    lv_obj_scroll_to_view_recursive(target_item, LV_ANIM_OFF);
                }
            }

            /* restore channel selection */
            if (g_cur_cate_idx != WEBIPTV_CATE_IDX_SEARCH && saved_channel_idx >= 0 && channel_list_obj)
            {
                /* Straightforward index restoration */
                uint32_t child_cnt = lv_obj_get_child_cnt(channel_list_obj);
                for (uint32_t i = 0; i < child_cnt; i++)
                {
                    lv_obj_t *child = lv_obj_get_child(channel_list_obj, i);
                    if (child)
                        list_obj_clear_checked(child);
                }

                if (saved_channel_idx < (int)child_cnt)
                {
                    lv_obj_t *ch_item = lv_obj_get_child(channel_list_obj, saved_channel_idx);
                    if (ch_item)
                    {
                        list_obj_add_checked(ch_item);
                        lv_obj_scroll_to_view_recursive(ch_item, LV_ANIM_OFF);
                        g_cur_channel_idx = saved_channel_idx;
                        catalog->cur_channel_idx = saved_channel_idx;
                    }
                }
            }


            /* restore video grid */
            const hccast_iptv_info_list_st *av_list = webiptv_get_av_list();
            if (av_list && av_list->list.len > 0)
            {
                /*
                 * Ensure page index is synced with current video index
                 * (Player might have advanced to next page)
                 */
                grid_list_data.page_idx = grid_list_data.index / grid_list_data.depth + 1;

                /*
                 * Flush grid with is_reload=false to FORCE redownload/refresh of thumbnails
                 * as requested by user ("even if same interface, re-download if missing")
                 */
                grid_list_display_flush(false, &grid_list_data, av_list);

                /* Focus on video grid (four-grid preview) */
                g_focus_area = FOCUS_AREA_VIDEO_GRID;
                objcont_group_refocus(&grid_list_data);
            }
            else
            {
                /* If no video grid, focus on channel list or category list */
                lv_obj_t *focus_target = NULL;
                if (saved_channel_idx >= 0 && channel_list_obj)
                {
                    focus_target = lv_obj_get_child(channel_list_obj, saved_channel_idx);
                    channel_list_group_refocus(focus_target);
                }
                else if (g_cur_cate_idx >= 0)
                {
                    category_group_refocus(g_cur_cate_idx);
                }
            }
        }
        else if (lv_scr_act() == main_page_scr)
        {
            // show a hint when press into
            win_data_buffing_open(lv_layer_top());
            win_data_buffing_label_set("Loading...");
            /*from main_page_scr turn into webservice scr */
            webservice_pthread_create();
        }
    }
    else if (code == LV_EVENT_SCREEN_LOADED)
    {
        // do not work in foreground
    }
    else if (code == LV_EVENT_SCREEN_UNLOAD_START)
    {
        webservice_deinit(NULL);
    }
    else if (code == LV_EVENT_SCREEN_UNLOADED)
    {
        if (lv_scr_act() == setup_scr || lv_scr_act() == channel_scr || lv_scr_act() == main_page_scr)
        {
            /*when press into the setup scr or channel scr need to do something */
            webservice_pthread_delete();
            webservice_thumb_buffer_free();
        }
    }
    return;
}

void webservice_screen_init()
{
    webservice_scr = lv_obj_create(NULL);
    lv_obj_set_size(webservice_scr, LV_PCT(100), LV_PCT(100));
    lv_obj_add_event_cb(webservice_scr, screen_event_cb, LV_EVENT_ALL, 0);
    lv_obj_set_style_pad_gap(webservice_scr, 0, 0);
    lv_obj_set_style_bg_color(webservice_scr, lv_color_hex(0x303030), 0);
    // lv_scr_load(webservice_scr);

    screen_entry_t webservice_entry;
    webservice_entry.screen = webservice_scr;
    webservice_entry.control = win_webservice_msg_handle;
    api_screen_regist_ctrl_handle(&webservice_entry);
}

static int objcont_group_refocus(grid_list_data_t *obj_data)
{
    lv_group_remove_all_objs(lv_group_get_default());
    for (int i = 0; i < lv_obj_get_child_cnt(objcont); i++)
    {
        lv_group_add_obj(lv_group_get_default(), lv_obj_get_child(objcont, i));
    }
    // do focused handle in other obj
    uint32_t ui_pos = obj_data->index % obj_data->depth;
    if (lv_obj_is_valid(lv_obj_get_child(objcont, ui_pos)))
    {
        lv_group_focus_obj(lv_obj_get_child(objcont, ui_pos));
    }
    else
    {
        printf("reset focus error\n");
    }
    return 0;
}

/* reset the new video list info when into diff cate */
static int webvideo_list_reset_by_webcate(void)
{
    void *iptv_hdl = hciptv_handle_get();
    hccast_iptv_handle_abort(iptv_hdl);
    webvideo_list_data_reset();
    return 0;
}

bool webservice_get_msg_flag(void)
{
    return webservice_msg_flag;
}

void webservice_set_prefetch_pages(uint32_t pages)
{
    if (pages > 0)
        grid_list_data.prefetch_pages = pages;
}

uint32_t webservice_get_prefetch_pages(void)
{
    return grid_list_data.prefetch_pages;
}

lv_obj_t *kb_obj;
lv_obj_t *ta;
lv_obj_t *ask_btn;
static uint16_t sel_id = 0;
char search_str[1024] = {0};
char *win_search_cont_str_get(void)
{
    return search_str;
}

static void search_content_close(void)
{
    lv_obj_t *ta_parent = NULL;

    if (ta && lv_obj_is_valid(ta))
    {
        ta_parent = lv_obj_get_parent(ta);
    }

    if (kb_obj && lv_obj_is_valid(kb_obj))
    {
        lv_obj_del(kb_obj);
    }

    if (ta_parent && lv_obj_is_valid(ta_parent))
    {
        lv_obj_del(ta_parent);
    }

    kb_obj = NULL;
    ta = NULL;
    ask_btn = NULL;
}

static void search_content_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t *target = lv_event_get_target(event);
    uint32_t lv_key = 0;

    if (target == kb_obj)
    {
        if (code == LV_EVENT_KEY)
        {
            lv_key = lv_indev_get_key(lv_indev_get_act());
            if (lv_key == LV_KEY_ESC)
            {
                /*del kb obj and set flag*/
                /*  should delete the object before deleting the focus group
                    Otherwise, objects that have already been deleted
                    also process LV_EVENT_CANCEL events that cause a crash  */
                search_content_close();
                category_group_refocus(WEBIPTV_CATE_IDX_SEARCH);
                if (search_btn && lv_obj_has_state(search_btn, LV_STATE_PRESSED))
                {
                    lv_obj_clear_state(search_btn, LV_STATE_PRESSED);
                }
                webservice_msg_flag = true;
            }
            else if (lv_key == LV_KEY_UP)
            {
                lv_btnmatrix_t *btnm = &((lv_keyboard_t *)target)->btnm;
                if (btnm->button_areas[sel_id].y1 == btnm->button_areas[0].y1)
                {
                    lv_group_focus_obj(ask_btn);
                }
            }
            if (kb_obj)
                sel_id = ((lv_keyboard_t *)target)->btnm.btn_id_sel;
        }
        else if (code == LV_EVENT_PRESSED)
        {
            const char *txt = lv_btnmatrix_get_btn_text(kb_obj, lv_btnmatrix_get_selected_btn(kb_obj));
            if (strcmp(txt, LV_SYMBOL_OK) == 0)
            {
                const char *obj_str = lv_textarea_get_text(ta);
                if (obj_str)
                {
                    int size = strlen(obj_str);
                    if (size > 1024)
                    {
                        printf("too long string\n");
                        return ;
                    }
                    memset(search_str, 0, 1024);
                    memcpy(search_str, obj_str, strlen(obj_str));
                    search_content_close();
                    if (search_str[0])
                    {
                        printf(">>! search keyword:%s \n", search_str);
                        webiptv_req_get_search_av_items(search_str);
                        win_data_buffing_close();
                        win_data_buffing_open(lv_layer_top());
                        win_data_buffing_label_set("Loading...");

                        /* Select Search Button and Deselect Categories */
                        g_cur_cate_idx = WEBIPTV_CATE_IDX_SEARCH;
                        category_apply_selection_by_index(WEBIPTV_CATE_IDX_SEARCH);
                    }
                    category_group_refocus(WEBIPTV_CATE_IDX_SEARCH);
                }
            }
        }

    }
    else if (target == ask_btn)
    {
        if (code == LV_EVENT_KEY)
        {
            lv_key = lv_indev_get_key(lv_indev_get_act());
            if (lv_key == LV_KEY_ESC)
            {
                search_content_close();
                category_group_refocus(WEBIPTV_CATE_IDX_SEARCH);
                if (search_btn && lv_obj_has_state(search_btn, LV_STATE_PRESSED))
                {
                    lv_obj_clear_state(search_btn, LV_STATE_PRESSED);
                }
                webservice_msg_flag = true;
            }
            else if (lv_key == LV_KEY_DOWN)
            {
                lv_group_focus_obj(kb_obj);
            }
        }
        else if (code == LV_EVENT_PRESSED)
        {
            const char *obj_str = lv_textarea_get_text(ta);
            int size = strlen(obj_str);
            if (size > 1024)
            {
                printf("too long string\n");
                return ;
            }
            memset(search_str, 0, 1024);
            memcpy(search_str, obj_str, strlen(obj_str));
            search_content_close();
            if (search_str[0])
            {
                printf(">>! search keyword:%s \n", search_str);
                webiptv_req_get_search_av_items(search_str);
                win_data_buffing_close();
                win_data_buffing_open(lv_layer_top());
                win_data_buffing_label_set("Loading...");

                /* Select Search Button and Deselect Categories */
                g_cur_cate_idx = WEBIPTV_CATE_IDX_SEARCH;
                category_apply_selection_by_index(WEBIPTV_CATE_IDX_SEARCH);
            }
            category_group_refocus(WEBIPTV_CATE_IDX_SEARCH);
        }
    }
    return ;
}

static int win_search_content_create(lv_obj_t *p)
{
    if (kb_obj && lv_obj_is_valid(kb_obj))
    {
        return 0;
    }

    kb_obj = NULL;
    ta = NULL;
    ask_btn = NULL;

    lv_group_remove_all_objs(lv_group_get_default());
    kb_obj = lv_keyboard_create(p);
    lv_obj_set_style_text_font(kb_obj, &lv_font_montserrat_28, 0);

    lv_obj_set_style_bg_color(kb_obj, lv_color_make(81, 100, 117), 0);
    lv_obj_set_size(kb_obj, LV_PCT(100), LV_PCT(46));
    lv_obj_align(kb_obj, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(kb_obj, search_content_event_cb, LV_EVENT_ALL, NULL);

    lv_keyboard_t *keyb = (lv_keyboard_t *)kb_obj;
    lv_obj_t *btns = (lv_obj_t *)(&keyb->btnm);
    lv_obj_set_style_bg_opa(btns, LV_OPA_0, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(btns, lv_palette_darken(LV_PALETTE_GREY, 1), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_border_width(btns, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(btns, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(btns, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(btns, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_pad_hor(btns, lv_disp_get_hor_res(lv_disp_get_default()) / 10, 0);

    lv_obj_t *cont = lv_obj_create(p);
    lv_obj_align_to(cont, kb_obj, LV_ALIGN_OUT_TOP_LEFT, 0, 50);
    lv_obj_set_size(cont, lv_pct(100), lv_pct(10));
    lv_obj_set_style_pad_ver(cont, 5, 0);
    ta = lv_textarea_create(cont);
    lv_obj_set_align(ta, LV_ALIGN_LEFT_MID);
    lv_obj_set_size(ta, lv_pct(93), lv_pct(100));
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_align(ta, LV_ALIGN_CENTER, 0);
    lv_textarea_set_placeholder_text(ta, "Please input keyword!");
    lv_keyboard_set_textarea(kb_obj, ta);
    ask_btn = lv_btn_create(cont);
    lv_obj_set_align(ask_btn, LV_ALIGN_RIGHT_MID);
    lv_obj_set_size(ask_btn, lv_pct(6), LV_PCT(100));
    lv_obj_set_style_text_font(ask_btn, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_align(ask_btn, LV_ALIGN_CENTER, 0);
    lv_obj_set_style_outline_width(ask_btn, 6, LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(ask_btn, search_content_event_cb, LV_EVENT_ALL, NULL);
    lv_obj_t *label = lv_label_create(ask_btn);
    lv_label_set_text(label, LV_SYMBOL_OK);
    lv_obj_center(label);

    sel_id = 0;
    return 0;
}

static lv_obj_t *menu_obj;

static void menu_obj_del(void)
{
    hciptv_ytb_app_config_t *ytb_app_config;
    ytb_app_config = sysdata_get_iptv_app_config();
    hccast_iptv_app_config_st hccast_iptv_config = {0};
    hccast_iptv_config_get(hciptv_handle_get(), &hccast_iptv_config);
    bool region_modify_flag = 0;
    iptv_channel_catalog_t *catalog = iptv_catalog_get();
    lv_obj_t *drop_obj = lv_obj_get_child(lv_obj_get_child(menu_obj, 0), 1);
    int sel = lv_dropdown_get_selected(drop_obj);
    if (sel >= 0 && sel < (int)catalog->region_cnt && (uint32_t)sel != catalog->cur_region_idx)
    {
        printf("modify Region : %s -> %s\n",
               catalog->regions[catalog->cur_region_idx].reg,
               catalog->regions[sel].reg);
        catalog->cur_region_idx = sel;
        region_modify_flag = 1;
        snprintf(ytb_app_config->iptv_config.region, sizeof(ytb_app_config->iptv_config.region),
                 "%s", catalog->regions[sel].reg);
        snprintf(hccast_iptv_config.region, sizeof(hccast_iptv_config.region),
                 "%s", catalog->regions[sel].reg);
        hccast_iptv_config_set(hciptv_handle_get(), &hccast_iptv_config);
        projector_sys_param_save();
    }

    drop_obj = lv_obj_get_child(lv_obj_get_child(menu_obj, 1), 1);
    sel = lv_dropdown_get_selected(drop_obj);
    if (ytb_app_config->iptv_config.quality_option != g_quality_code[sel].qual)
    {
        printf("modify Quality : %d ", ytb_app_config->iptv_config.quality_option);
        ytb_app_config->iptv_config.quality_option = g_quality_code[sel].qual;
        hccast_iptv_config.quality_option = ytb_app_config->iptv_config.quality_option;
        hccast_iptv_config_set(hciptv_handle_get(), &hccast_iptv_config);
        printf("-> %d\n", hccast_iptv_config.quality_option);
        projector_sys_param_save();
    }

#if SUPPORT_SEARCH_SORT_OPTION
    drop_obj = lv_obj_get_child(lv_obj_get_child(menu_obj, 2), 1);
    sel = lv_dropdown_get_selected(drop_obj);
    if (ytb_app_config->iptv_config.search_option != g_search_option[sel].sear)
    {
        printf("modify Search_option : %d ", ytb_app_config->iptv_config.search_option);
        ytb_app_config->iptv_config.search_option = g_search_option[sel].sear;
        printf("-> %d\n", ytb_app_config->iptv_config.search_option);
        projector_sys_param_save();
    }
#endif

    /*should delete the object before deleting the focus group*/
    lv_obj_del(menu_obj);

    if (region_modify_flag)
    {
        /* Region changed - refresh list with new region data */
        lv_group_remove_all_objs(lv_group_get_default());
        lv_obj_clean(list_obj);  /* clear old list items */

        /* 统一和第一次进入时的行为：默认选中当前地区的第一个 cate & 第一个 channel */
        webservice_init_first_cate_and_channel(catalog);
        webiptv_req_get_cate_av_items();
        win_data_buffing_open(lv_layer_top());
        webservice_msg_flag = false;
    }
    else
    {
        if (lv_group_get_obj_count(lv_group_get_default()) == SUBCONT)
            objcont_group_refocus(grid_list_data_get());
        else
        {
            lv_obj_t *focus_obj = NULL;
            if (g_cur_cate_idx >= 0 && list_obj)
            {
                focus_obj = lv_obj_get_child(list_obj, g_cur_cate_idx);
            }
            else if (search_btn)
            {
                focus_obj = search_btn;
            }
            category_group_refocus(g_cur_cate_idx);
        }
        if (g_focus_area == FOCUS_AREA_VIDEO_GRID)
        {
            objcont_group_refocus(grid_list_data_get());
        }
        else if (g_focus_area == FOCUS_AREA_CATEGORY)
        {
            category_group_refocus(g_cur_cate_idx);
        }
        else
        {
            lv_obj_t *focus_ch = lv_obj_get_child(channel_list_obj,
                                                  g_cur_channel_idx >= 0 ? g_cur_channel_idx : 0);
            channel_list_group_refocus(focus_ch);
        }
    }
}

static void event_handler_menu_obj(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *target = lv_event_get_target(e);
    lv_obj_t *drop_obj = lv_obj_get_child(target, 1);
    int index = lv_obj_get_index(target);
    if (code == LV_EVENT_KEY)
    {
        uint32_t lv_key = lv_indev_get_key(lv_indev_get_act());
        uint32_t user_vkey = key_convert_vkey(lv_key);
        static char parem;

        switch (user_vkey)
        {
            case V_KEY_ENTER:
                if (lv_dropdown_is_open(drop_obj))
                {
                    parem = LV_KEY_ENTER;
                    lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
                }
                else
                    lv_dropdown_open(drop_obj);
                break;
            case V_KEY_UP:
                if (lv_dropdown_is_open(drop_obj))
                {
                    parem = LV_KEY_UP;
                    lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
                }
                else
                {
                    index = (index - 1 + Y2B_MENU_CNT) % Y2B_MENU_CNT;
                    lv_group_focus_obj(lv_obj_get_child(target->parent, index));
                }
                break;
            case V_KEY_DOWN:
                if (lv_dropdown_is_open(drop_obj))
                {
                    parem = LV_KEY_DOWN;
                    lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
                }
                else
                {
                    index = (index + 1 + Y2B_MENU_CNT) % Y2B_MENU_CNT;
                    lv_group_focus_obj(lv_obj_get_child(target->parent, index));
                }
                break;
            case V_KEY_MENU:
            case V_KEY_EXIT:
                if (lv_dropdown_is_open(drop_obj))
                {
                    parem = LV_KEY_ESC;
                    lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
                }
                else
                {
                    menu_obj_del();
                }
                break;
        }
    }
}

void create_menu_cont(lv_obj_t *p)
{
    lv_obj_t *btn[Y2B_MENU_CNT];
    lv_obj_t *label[Y2B_MENU_CNT];
    lv_obj_t *drop_obj[Y2B_MENU_CNT];
    lv_obj_t *list;
    int sel = -1, i = 0;
    int menu_str[] = {STR_REGION, STR_QUALITY
#if SUPPORT_SEARCH_SORT_OPTION
                      , STR_SEARCH_SOET_BY
#endif
                     };

    menu_obj = lv_obj_create(p);
    lv_obj_set_size(menu_obj, lv_pct(35), lv_pct(9 * Y2B_MENU_CNT));
    lv_obj_set_pos(menu_obj, lv_pct(20), lv_pct(100 - 8 - 9 * Y2B_MENU_CNT));
    lv_obj_set_style_radius(menu_obj, 0, 0);
    lv_obj_set_style_pad_all(menu_obj, 0, 0);
    lv_obj_set_style_bg_color(menu_obj, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
    lv_obj_set_style_outline_width(menu_obj, 1, 0);
    lv_obj_set_style_outline_color(menu_obj, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_outline_opa(menu_obj, LV_OPA_100, 0);
    lv_obj_set_flex_flow(menu_obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(menu_obj, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_SPACE_BETWEEN);
    lv_obj_set_scrollbar_mode(menu_obj, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(menu_obj, LV_OBJ_FLAG_SCROLLABLE);
    for (i = 0; i < Y2B_MENU_CNT; i++)
    {
        btn[i] = lv_btn_create(menu_obj);
        lv_obj_set_size(btn[i], lv_pct(100), lv_pct(100 / Y2B_MENU_CNT));
        lv_obj_add_event_cb(btn[i], event_handler_menu_obj, LV_EVENT_ALL, 0);
        lv_obj_set_style_bg_color(btn[i], lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_text_color(btn[i], lv_color_hex(0xffffff), 0);
        lv_obj_set_style_text_align(btn[i], LV_ALIGN_CENTER, 0);
        lv_obj_set_style_border_side(btn[i], LV_BORDER_SIDE_FULL, 0);
        lv_obj_set_style_border_width(btn[i], 3, 0);
        lv_obj_set_style_border_color(btn[i], lv_palette_lighten(LV_PALETTE_RED, 1), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_border_color(btn[i], lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_outline_width(btn[i], 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_radius(btn[i], 0, 0);

        label[i] = lv_label_create(btn[i]);
        lv_obj_set_style_text_font(label[i], osd_font_get(FONT_NORMAL), 0);
        lv_label_set_text(label[i], api_rsc_string_get(menu_str[i]));
        lv_obj_set_align(label[i], LV_ALIGN_LEFT_MID);
        lv_obj_set_size(label[i], lv_pct(50), lv_pct(100));
        lv_obj_set_style_text_align(label[i], LV_TEXT_ALIGN_CENTER, 0);

        drop_obj[i] = lv_dropdown_create(btn[i]);
        lv_group_remove_obj(drop_obj[i]);
        lv_obj_set_align(drop_obj[i], LV_ALIGN_RIGHT_MID);
        lv_obj_set_size(drop_obj[i], LV_PCT(50), LV_PCT(100));
        lv_dropdown_clear_options(drop_obj[i]);
        lv_obj_set_style_pad_ver(drop_obj[i], 0, 0);
        lv_obj_set_style_border_width(drop_obj[i], 0, 0);
        lv_dropdown_set_dir(drop_obj[i], LV_DIR_RIGHT);
        lv_dropdown_set_symbol(drop_obj[i], NULL);
        lv_obj_set_style_text_color(drop_obj[i], lv_color_white(), 0);
        if (i == 1)
            lv_obj_set_style_text_font(drop_obj[i], &YTB_MENU_FONT, 0);
        else
            lv_obj_set_style_text_font(drop_obj[i], osd_font_get(FONT_NORMAL), 0);
        lv_obj_set_style_bg_opa(drop_obj[i], LV_OPA_0, LV_PART_MAIN);
        lv_obj_set_style_text_align(drop_obj[i], LV_TEXT_ALIGN_CENTER, 0);

        list = lv_dropdown_get_list(drop_obj[i]);
        if (i == 1)
            lv_obj_set_style_text_font(list, &YTB_MENU_FONT, 0);
        else
            lv_obj_set_style_text_font(list, osd_font_get(FONT_NORMAL), 0);
        lv_obj_set_style_bg_color(list, lv_color_hex(BLACKCOLOR_LEVEL1), 0);
        lv_obj_set_style_text_color(list, lv_color_hex(0xffffff), 0);
        lv_obj_set_style_text_color(list, lv_color_hex(0x000000), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_bg_color(list, lv_color_hex(0xffffff), LV_STATE_FOCUS_KEY);
    }

    /*Region - use iptv_channel_catalog */
    iptv_channel_catalog_t *catalog = iptv_catalog_get();
    for (i = 0; i < (int)catalog->region_cnt; i++)
    {
        lv_dropdown_add_option(drop_obj[0], catalog->regions[i].reg, LV_DROPDOWN_POS_LAST);
    }
    if (catalog->region_cnt > 0)
    {
        sel = catalog->cur_region_idx;
        if (sel < 0 || sel >= (int)catalog->region_cnt)
            sel = 0;
    }
    else
    {
        sel = 0;
    }
    lv_dropdown_set_selected(drop_obj[0], sel);

    /*Quality*/
    hciptv_ytb_app_config_t *ytb_app_config = sysdata_get_iptv_app_config();
    hccast_iptv_app_config_st hccast_iptv_config = {0};
    hccast_iptv_config_get(hciptv_handle_get(), &hccast_iptv_config);

    sel = -1;
    for (int i = 0; i < sizeof(g_quality_code) / sizeof(g_quality_code[0]); i++)
    {
        lv_dropdown_add_option(drop_obj[1], g_quality_code[i].desc, LV_DROPDOWN_POS_LAST);
        if (hccast_iptv_config.quality_option == g_quality_code[i].qual)
            sel = i;
    }
    if (sel == -1)
    {
        printf("not find quality, default is the first one\n");
        sel = 0;
    }
    lv_dropdown_set_selected(drop_obj[1], sel);

#if SUPPORT_SEARCH_SORT_OPTION
    /*Search Sort*/
    sel = -1;
    for (int i = 0; i < sizeof(g_search_option) / sizeof(g_search_option[0]); i++)
    {
        lv_dropdown_add_option(drop_obj[2], api_rsc_string_get(g_search_option[i].desc), LV_DROPDOWN_POS_LAST);
        if (ytb_app_config->iptv_config.search_option == g_search_option[i].sear)
            sel = i;
    }
    if (sel == -1)
    {
        printf("not find search_option, default is the first one\n");
        sel = 0;
    }
    lv_dropdown_set_selected(drop_obj[2], sel);
#endif

    lv_group_focus_obj(lv_obj_get_child(menu_obj, 0));
}

static char *ytb_history_video_id_get(void)
{
    hciptv_ytb_app_config_t *ytb_app_config;
    ytb_app_config = sysdata_get_iptv_app_config();
    memset(ytb_history_cate_id, 0, sizeof(ytb_history_cate_id));
    int total_num = ytb_app_config->ytb_history_video.total_index;
    int i = ytb_app_config->ytb_history_video.new_index - 1;

    if (total_num == 0)
        return NULL;
    if (i < 0)
        i = MAX_YTB_HISTORY_VIDEO_SAVE - 1;

    while (total_num)
    {
        strncat(ytb_history_cate_id, ytb_app_config->ytb_history_video.history_info[i].id, sizeof(ytb_app_config->ytb_history_video.history_info[i].id));
        strncat(ytb_history_cate_id, ",", 1);
        i--;
        if (i < 0)
            i = MAX_YTB_HISTORY_VIDEO_SAVE - 1;
        total_num--;
    }
    return ytb_history_cate_id;
}

void ytb_history_video_id_save(char *video_id)
{
    hciptv_ytb_app_config_t *ytb_app_config;
    ytb_app_config = sysdata_get_iptv_app_config();
    int index = ytb_app_config->ytb_history_video.new_index;
    ytb_app_config->ytb_history_video.new_index++;
    int total_num = ytb_app_config->ytb_history_video.total_index;
    int j = index - 1;
    int i;
    bool cmp_flag = false;
    ytb_app_config->ytb_history_video.new_index = ytb_app_config->ytb_history_video.new_index % MAX_YTB_HISTORY_VIDEO_SAVE;

    // Filter for the same video ID
    while (total_num)
    {
        if (cmp_flag || strcmp(ytb_app_config->ytb_history_video.history_info[j].id, video_id) == 0)
        {
            i = j - 1;
            if (i < 0)
                i = MAX_YTB_HISTORY_VIDEO_SAVE - 1;
            strcpy(ytb_app_config->ytb_history_video.history_info[j].id, ytb_app_config->ytb_history_video.history_info[i].id);
            cmp_flag = true;
        }
        j--;
        if (j < 0)
            j = MAX_YTB_HISTORY_VIDEO_SAVE - 1;
        total_num--;
    }

    if (ytb_app_config->ytb_history_video.total_index < MAX_YTB_HISTORY_VIDEO_SAVE && !cmp_flag)
        ytb_app_config->ytb_history_video.total_index++;

    snprintf(ytb_app_config->ytb_history_video.history_info[index].id, sizeof(ytb_app_config->ytb_history_video.history_info[index].id), "%s", video_id);
    projector_sys_param_save();
}

/* Event handler for category list (left column) */
static void event_handler_cate_list_btn_item(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t *target = lv_event_get_target(event);
    int obj_index = lv_obj_get_index(target);
    uint32_t cat_idx = (uint32_t)lv_obj_get_user_data(target);

    if (code == LV_EVENT_KEY)
    {
        uint32_t lv_key = lv_indev_get_key(lv_indev_get_act());
        uint32_t user_vkey = key_convert_vkey(lv_key);

        switch (user_vkey)
        {
            case V_KEY_UP:
                lv_obj_scroll_to_view(target, LV_ANIM_OFF);
                {
                    if (obj_index == 0)
                    {
                        int last_idx = lv_obj_get_child_cnt(list_obj) - 1;
                        if (last_idx > 0)
                        {
                            lv_obj_t *last_cat = lv_obj_get_child(list_obj, last_idx);
                            if (last_cat)
                            {
                                lv_group_focus_obj(last_cat);
                            }
                        }
                    }
                    else
                    {
                        /* Not first, move to previous */
                        lv_group_focus_prev(lv_group_get_default());
                    }
                }
                break;
            case V_KEY_DOWN:
                lv_obj_scroll_to_view(target, LV_ANIM_OFF);
                {
                    int child_cnt = lv_obj_get_child_cnt(list_obj);
                    if (obj_index == child_cnt - 1)
                    {
                        /* Last category, cycle back to Search button or first category */
                        if (search_btn && lv_obj_is_valid(search_btn))
                        {
                            lv_group_focus_obj(search_btn);
                        }
                        else if (child_cnt > 0)
                        {
                            lv_obj_t *first_cat = lv_obj_get_child(list_obj, 0);
                            if (first_cat)
                            {
                                lv_group_focus_obj(first_cat);
                            }
                        }
                    }
                    else
                    {
                        /* Not last, move to next */
                        lv_group_focus_next(lv_group_get_default());
                    }
                }
                break;
            case V_KEY_RIGHT:
            {
                if (channel_list_obj && lv_obj_get_child_cnt(channel_list_obj) > 0)
                {
                    g_focus_area = FOCUS_AREA_CHANNEL;
                    lv_obj_t *focus_ch = lv_obj_get_child(channel_list_obj,
                                                          g_cur_channel_idx >= 0 ? g_cur_channel_idx : 0);
                    channel_list_group_refocus(focus_ch);
                }
                else
                {
                    grid_list_data_t *obj_data = grid_list_data_get();
                    const hccast_iptv_info_list_st *av_list = webiptv_get_av_list();
                    if (av_list && av_list->list.len > 0)
                    {
                        g_focus_area = FOCUS_AREA_VIDEO_GRID;
                        objcont_group_refocus(obj_data);
                    }
                }
            }
            break;
            case V_KEY_MENU:
                create_menu_cont(lv_layer_top());
                break;
            case V_KEY_EXIT:
                change_screen(SCREEN_CHANNEL_MAIN_PAGE);
                break;
        }
    }
    else if (code == LV_EVENT_FOCUSED)
    {
        /* When focus moves to a category, update channel list immediately */
        category_focus_changed(cat_idx, false);
        lv_obj_t *label = lv_obj_get_child(target, 0);
        if (label && lv_obj_check_type(label, &lv_label_class))
        {
            lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        }
    }
    else if (code == LV_EVENT_DEFOCUSED)
    {
        lv_obj_t *label = lv_obj_get_child(target, 0);
        if (label && lv_obj_check_type(label, &lv_label_class))
        {
            lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        }
    }
    else if (code == LV_EVENT_PRESSED)
    {
        if (!app_wifi_connect_status_get())
        {
            win_msgbox_msg_open(STR_WIFI_NOT_CONNECTING, WIN_WEB_MSG_TIMEOUT, NULL, NULL);
            return;
        }

        /* Check if it's Search button */
        if (cat_idx == WEBIPTV_CATE_IDX_SEARCH)
        {
            win_msgbox_msg_close();
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            win_search_content_create(lv_layer_top());
            return;
        }

        g_cur_cate_idx = cat_idx;
        iptv_channel_catalog_t *catalog = iptv_catalog_get();
        if (catalog)
        {
            catalog->cur_cate_idx = cat_idx;
        }

        category_apply_selection_by_index(cat_idx); // This applies visual checked style to category
    }
}

/* Event handler for channel list (right column of left container) */
static void event_handler_channel_list_item(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t *target = lv_event_get_target(event);
    int obj_index = lv_obj_get_index(target);

    if (code == LV_EVENT_KEY)
    {
        uint32_t lv_key = lv_indev_get_key(lv_indev_get_act());
        uint32_t user_vkey = key_convert_vkey(lv_key);
        grid_list_data_t *obj_data = grid_list_data_get();
        const hccast_iptv_info_list_st *av_list = webiptv_get_av_list();

        switch (user_vkey)
        {
            case V_KEY_UP:
                lv_obj_scroll_to_view(target, LV_ANIM_OFF);
                lv_group_focus_prev(lv_group_get_default());
                break;
            case V_KEY_DOWN:
                lv_obj_scroll_to_view(target, LV_ANIM_OFF);
                lv_group_focus_next(lv_group_get_default());
                break;
            case V_KEY_LEFT:
                /* Switch focus back to category list */
                g_focus_area = FOCUS_AREA_CATEGORY;
                category_group_refocus(g_cur_cate_idx);
                break;
            case V_KEY_RIGHT:
                /* Switch focus to video grid */
                if (av_list && av_list->list.len > 0)
                {
                    g_focus_area = FOCUS_AREA_VIDEO_GRID;
                    objcont_group_refocus(obj_data);
                }
                break;
            case V_KEY_MENU:
                create_menu_cont(lv_layer_top());
                break;
            case V_KEY_EXIT:
                change_screen(SCREEN_CHANNEL_MAIN_PAGE);
                break;
        }
    }
    else if (code == LV_EVENT_FOCUSED)
    {
        lv_obj_t *label = lv_obj_get_child(target, 0);
        if (label && lv_obj_check_type(label, &lv_label_class))
        {
            lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        }
    }
    else if (code == LV_EVENT_DEFOCUSED)
    {
        lv_obj_t *label = lv_obj_get_child(target, 0);
        if (label && lv_obj_check_type(label, &lv_label_class))
        {
            lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        }
    }
    else if (code == LV_EVENT_PRESSED)
    {
        if (!app_wifi_connect_status_get())
        {
            win_msgbox_msg_open(STR_WIFI_NOT_CONNECTING, WIN_WEB_MSG_TIMEOUT, NULL, NULL);
            return;
        }

        if (!webservice_msg_flag)
        {
            printf(">>! Waiting for previous request\n");
            return;
        }

        /* Clear all channel selections first to ensure only one is selected */
        if (channel_list_obj)
        {
            uint32_t child_cnt = lv_obj_get_child_cnt(channel_list_obj);
            for (uint32_t i = 0; i < child_cnt; i++)
            {
                lv_obj_t *child = lv_obj_get_child(channel_list_obj, i);
                if (child)
                    list_obj_clear_checked(child);
            }
        }

        /* Set new selection */
        list_obj_add_checked(target);
        g_cur_channel_idx = obj_index;

        /* Get cat/channel index from user_data */
        uintptr_t data = (uintptr_t)lv_obj_get_user_data(target);
        uint32_t cat_idx = (data >> 16) & 0xFFFF;
        uint32_t ch_idx = data & 0xFFFF;

        iptv_channel_catalog_t *catalog = iptv_catalog_get();
        iptv_region_t *region = iptv_catalog_get_cur_region(catalog);

        if (region && cat_idx < region->cate_cnt)
        {
            iptv_category_t *cat = &region->cates[cat_idx];
            if (ch_idx < cat->channel_cnt)
            {
                iptv_channel_t *channel = &cat->channels[ch_idx];

                /* Save current selection */
                catalog->cur_cate_idx = cat_idx;
                catalog->cur_channel_idx = ch_idx;

                /* Commit visual selection for Category (Decoupled logic) */
                category_apply_selection_by_index(cat_idx);

                /* Request video list */
                webiptv_req_get_cate_av_items();
                win_msgbox_msg_close();
                win_data_buffing_open(lv_layer_top());
                win_data_buffing_label_set("Loading...");
                webservice_msg_flag = false;
            }
        }
    }
}

/* Common init: first time enter, or region changed -> use first cate & first channel */
static void webservice_init_first_cate_and_channel(iptv_channel_catalog_t *catalog)
{
    if (!catalog || !list_obj || !channel_list_obj)
        return;

    iptv_region_t *region = iptv_catalog_get_cur_region(catalog);
    bool found_history = false;

    catalog->cur_cate_idx = 0;
    catalog->cur_channel_idx = 0;

    /* 重建左侧列表，internal logic will now use catalog->cur_cate_idx */
    main_cont_list_add_catalog(list_obj, catalog);

    if (region && region->cate_cnt > 0)
    {
        uint32_t c_idx = catalog->cur_cate_idx < region->cate_cnt ? catalog->cur_cate_idx : 0;

        /* Apply initial visual selection */
        category_apply_selection_by_index(c_idx);
    }


    /* 聚焦到选中的 channel (无论是历史恢复的还是默认的) */
    if (channel_list_obj && lv_obj_get_child_cnt(channel_list_obj) > 0)
    {
        lv_obj_t *target_channel = NULL;
        if (g_cur_channel_idx >= 0 && g_cur_channel_idx < lv_obj_get_child_cnt(channel_list_obj))
        {
            target_channel = lv_obj_get_child(channel_list_obj, g_cur_channel_idx);
        }
        else
        {
            target_channel = lv_obj_get_child(channel_list_obj, 0);
        }

        if (target_channel)
        {
            channel_list_group_refocus(target_channel);
            g_focus_area = FOCUS_AREA_CHANNEL;
        }
    }
}

static void event_handler_sobjcont_item(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t *target = lv_event_get_target(event);
    int sobj_index = lv_obj_get_index(target);

    if (code == LV_EVENT_KEY)
    {
        uint32_t lv_key = lv_indev_get_key(lv_indev_get_act());
        uint32_t user_vkey = key_convert_vkey(lv_key);

        if (lv_key == LV_KEY_ESC)
        {
            change_screen(SCREEN_CHANNEL_MAIN_PAGE);
            return;
        }
        else if (!webservice_msg_flag || lv_key == LV_KEY_ENTER)
        {
            return;
        }
        else if (lv_key == LV_KEY_LEFT)
        {
            if (sobj_index == 0 || sobj_index == 2)
            {
                /* If Search (or History) is selected, return focus to the top button directly */
                if ((g_cur_cate_idx == WEBIPTV_CATE_IDX_SEARCH  || g_cur_cate_idx == -1) && search_btn)
                {
                    g_focus_area = FOCUS_AREA_CATEGORY;
                    /* Determine which button to refocus to (currently only search_btn is active) */
                    category_group_refocus(WEBIPTV_CATE_IDX_SEARCH);
                }
                /* Otherwise return to channel list */
                else if (channel_list_obj && lv_obj_get_child_cnt(channel_list_obj) > 0)
                {
                    g_focus_area = FOCUS_AREA_CHANNEL;
                    lv_obj_t *focus_ch = lv_obj_get_child(channel_list_obj,
                                                          g_cur_channel_idx >= 0 ? g_cur_channel_idx : 0);
                    channel_list_group_refocus(focus_ch);
                }
                return;
            }
        }
        else if (user_vkey == V_KEY_MENU)
        {
            create_menu_cont(lv_layer_top());
            return;
        }
        bool need_load = grid_list_key_ctrl(NULL, lv_key, webiptv_get_av_list());
        if (need_load)
        {
            if (!grid_list_data.prefetching)
            {
                webiptv_req_get_page_av_items(WEBIPTV_PAGE_NEXT);
                webservice_msg_flag = false;
            }
            win_data_buffing_open(lv_layer_top());
            win_data_buffing_label_set("Loading...");
        }
    }
    else if (code == LV_EVENT_PRESSED && webservice_msg_flag)
    {
        webservice_grid_focus_item(target, sobj_index);
    }
    else if (code == LV_EVENT_RELEASED && webservice_msg_flag)
    {
        if (!webservice_grid_focus_item(target, sobj_index))
            return;

        if (app_wifi_connect_status_get())
        {
            webiptv_req_get_av_link(CURRRENT_LINK_ASK);
            printf("lvgl pthread had send message to web pthread\n");
            webplayer_handle_create(); // create a player handle before the video link data get success
            change_screen(SCREEN_WEBPLAYER);
        }
        else
        {
            win_msgbox_msg_open(STR_WIFI_NOT_CONNECTING, WIN_WEB_MSG_TIMEOUT, NULL, NULL);
        }
    }
    else if (code == LV_EVENT_DEFOCUSED)
    {
    }
    else if (code == LV_EVENT_FOCUSED)
    {
    }

    return ;
}

static char *webservice_thumb_data_select(int sel_node, char *quality, const hccast_iptv_info_list_st *av_list)
{
    char *thumb_url = NULL;
    if (av_list == NULL)
        return NULL;
    hccast_iptv_info_node_st *node = (hccast_iptv_info_node_st *)list_nth_data((list_t *)&av_list->list, sel_node);
    if (node)
    {
        for (int i = 0; i < HCCAST_IPTV_THUMB_MAX; i++)
        {
            // if (strstr(node->thumb[i].quality, quality))
            {
                thumb_url = node->thumb[i].url;
                return thumb_url;
            }
        }
    }
    return thumb_url;
}

static int grid_list_display_flush_by_thumbnail(int id)
{
    thumbnail_info_t *info_arr = webservice_thumb_buffer_get();
    if (info_arr[id].is_data_ready == false)
    {
        return -1;
    }
    /* 转码函数已设置好 header，直接显示 */
    if (info_arr[id].img_obj && lv_obj_is_valid(info_arr[id].img_obj))
    {
        lv_img_set_src(info_arr[id].img_obj, &info_arr[id].lv_img_dsc);
    }
    return 0;
}

/**
 * @description: 将下载的缩略图数据转码成 LVGL 可显示的 jpg 格式
 * @param {thumbnail_info_t *} thumb - 缩略图信息结构体
 * @param {int} data_length - 下载数据的长度
 * @return {int} 0: 成功, -1: 失败
 */
static int webservice_thumb_transcode(thumbnail_info_t *thumb, int data_length)
{
    if (thumb == NULL || data_length <= 0)
        return -1;

    HCPlayerTranscodeArgs transcode_args = {0};
    transcode_args.url = NULL;
    transcode_args.read_data = thumb->data;
    transcode_args.read_size = data_length;
    transcode_args.render_width = 320;
    transcode_args.render_height = 180;
    transcode_args.transcode_mode = IMG_TRANSCODE_MODE_CENTER;
    transcode_args.transcode_format = IMG_TRANSCODE_BGRA;
    printf("thumb->data = %p, size = %d\n", thumb->data, data_length);

    int ret = hcplayer_pic_transcode2(&transcode_args);
    if (ret == 0 && transcode_args.out)
    {
        thumb->lv_img_dsc.header.w = transcode_args.out_width;
        thumb->lv_img_dsc.header.h = transcode_args.out_height;
        thumb->lv_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
        thumb->lv_img_dsc.data_size = transcode_args.out_size;
        thumb->lv_img_dsc.data = transcode_args.out;  /* need malloc memory */
        return 0;
    }

    return -1;
}

// do not show lvgl here because this callback belong other network downloading pthread
// goto this callback when downloading pthread run
static void Net_PicDownloaded_cb(void *user_data, int data_length)
{
    thumbnail_info_t *signle_thumb = (thumbnail_info_t *)user_data;
    int i = signle_thumb->obj_idx;

    // 将下载的数据转码成 LVGL 可显示的格式
    int ret = webservice_thumb_transcode(&thumb_info[i], data_length);
    if (ret == 0)
    {
        thumb_info[i].is_data_ready = true;
        thumb_info[i].is_data_loaded = true;
        control_msg_t msg;
        msg.msg_type = MSG_TYPE_WEBIPTV_THUMBNAIL_SUCCESS;
        msg.msg_code = i;
        api_control_send_msg(&msg);
    }
    else
    {
        printf("webservice_thumb_transcode fail\n");
    }
}

void *webservice_thumb_buffer_get(void)
{
    return thumb_info;
}

void webservice_thumb_buffer_free(void)
{
    for (int i = 0; i < SUBCONT; i++)
    {
        /* 只释放转码后 malloc 的数据，不释放静态 buffer */
        if (thumb_info[i].lv_img_dsc.data && thumb_info[i].lv_img_dsc.data != thumb_info[i].data)
        {
            free((void *)thumb_info[i].lv_img_dsc.data);
        }
        thumb_info[i].lv_img_dsc.data = NULL;
        thumb_info[i].is_data_ready = false;
        thumb_info[i].is_data_loaded = false;
    }
}

int webservice_pic_downloaded(const hccast_iptv_info_list_st *av_list)
{
    grid_list_data_t *gridlist = grid_list_data_get();
    uint32_t page_start = (gridlist->page_idx - 1) * gridlist->depth;
    for (int i = 0; i < SUBCONT; i++)
    {
        if (thumb_info[i].lv_img_dsc.data && thumb_info[i].lv_img_dsc.data != thumb_info[i].data)
        {
            free((void *)thumb_info[i].lv_img_dsc.data);
        }
        thumb_info[i].lv_img_dsc.data = thumb_info[i].data;
        thumb_info[i].top = page_start;
        thumb_info[i].obj_idx = i;
        thumb_info[i].is_data_loaded = false;
        int weblist_index = page_start + i;
        char *pic_url = webservice_thumb_data_select(weblist_index, THUMBNAIL_QUALITY, av_list);
        if (pic_url)
        {
            network_download_args_t down_args = {0};
            down_args.url = pic_url;
            down_args.size = MAXTHUNB_DATASIZE;
            down_args.data = thumb_info[i].data;
            down_args.end_cb = Net_PicDownloaded_cb;
            down_args.user_data = (void *)&thumb_info[i];
            down_args.block_mode = false;
            void *handle = api_network_download_create();
            thumb_info[i].curl_handle = handle;
            api_network_download_start(handle, &down_args);
        }
    }
    return 0;
}

/**
 * @description: stop all the thumbnail pic downloaded pthread which if run or not run
 */
int webservice_pic_download_stop(void)
{
    pthread_mutex_lock(&pic_download_lock);
    for (int i = 0; i < SUBCONT; i++)
    {
        if (thumb_info[i].curl_handle != NULL)
        {
            api_network_download_flag_stop(thumb_info[i].curl_handle);
        }
    }
    for (int i = 0; i < SUBCONT; i++)
    {
        if (thumb_info[i].curl_handle != NULL)
        {
            //api_network_download_stop(thumb_info[i].curl_handle);
            api_network_download_pthread_stop(thumb_info[i].curl_handle);
            thumb_info[i].curl_handle = NULL;
        }
    }
    pthread_mutex_unlock(&pic_download_lock);
    return 0;
}

void webservice_pic_flush_by_thumb_info(void)
{
    // to do somethig when turninto page after playing video
    for (int i = 0; i < SUBCONT; i++)
    {
        if (thumb_info[i].is_data_loaded == true)
        {
            grid_list_display_flush_by_thumbnail(i);
        }
        else
        {
            // dont stop single curl handle,beacuse it has stop all the curl handle in player
            // api_network_download_stop(thumb_info[i].curl_handle);
            // thumb_info[i].curl_handle=NULL;
            char *pic_url = webservice_thumb_data_select(thumb_info[i].top + i, THUMBNAIL_QUALITY, webiptv_get_av_list());
            if (pic_url)
            {
                network_download_args_t down_args = {0};
                down_args.url = pic_url;
                down_args.size = MAXTHUNB_DATASIZE;
                down_args.data = thumb_info[i].data;
                down_args.end_cb = Net_PicDownloaded_cb;
                down_args.user_data = (void *)&thumb_info[i];
                down_args.block_mode = false;
                thumb_info[i].is_data_ready = false;

                void *handle = api_network_download_create();
                thumb_info[i].curl_handle = handle;
                api_network_download_start(handle, &down_args);
            }
        }
    }
}

static void win_webservice_msg_handle(void *arg1, void *arg2)
{
    (void)arg2;
    control_msg_t *ctl_msg = (control_msg_t *)arg1;
    msg_type_t notify_type = ctl_msg->msg_type;

    if (notify_type == MSG_TYPE_WEBIPTV_THUMBNAIL_SUCCESS)
        printf("THUMBNAIL_SUCCESS %ld\n", ctl_msg->msg_code);
    else
        printf("%s(), notify_type:%d\n", __func__, notify_type);
    if (lv_scr_act() != webservice_scr)
        return;

    switch (notify_type)
    {
        case MSG_TYPE_WEBIPTV_CATE_LIST_SUCCESS:
        {
            iptv_channel_catalog_t *catalog = iptv_catalog_get();
            hciptv_ytb_app_config_t *ytb_config = sysdata_get_iptv_app_config();
            catalog->cur_region_idx = 0;
            for (int i = 0; i < catalog->region_cnt; i++)
            {
                if (strcmp(catalog->regions[i].reg, ytb_config->iptv_config.region) == 0)
                {
                    catalog->cur_region_idx = i;
                    break;
                }
            }

            /* 第一次进来：行为与切换地区后保持一致，默认选中第一个 cate & channel */
            webservice_init_first_cate_and_channel(catalog);
            webiptv_req_get_cate_av_items();
            break;
        }

        case MSG_TYPE_WEBIPTV_CATE_LIST_ERROR:
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            main_cont_list_add_catalog(list_obj, NULL);
            webservice_msg_flag = true;
            break;

        case MSG_TYPE_WEBIPTV_VIDEO_LIST_SUCCESS:
        case MSG_TYPE_WEBIPTV_SEARCH_SUCCESS:
        {
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            grid_list_data_init(webiptv_get_av_list());
            grid_list_display_flush(false, &grid_list_data, webiptv_get_av_list());
            webservice_msg_flag = true;
            break;
        }

        case MSG_TYPE_WEBIPTV_VIDEO_LIST_ERROR:
        case MSG_TYPE_WEBIPTV_SEARCH_ERROR:
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            grid_list_display_flush_by_empty();
            /* reset page label to [0 / 0] on error */
            if (top_cont && lv_obj_is_valid(top_cont))
            {
                lv_obj_t *pagelabel = lv_obj_get_child(top_cont, 1);
                if (pagelabel)
                {
                    lv_label_set_text_fmt(pagelabel, "[%d / %d]", 0, 0);
                }
            }
            win_msgbox_msg_open(STR_VIDEO_INFO_ERR_RETRY, WIN_WEB_MSG_TIMEOUT, NULL, NULL);
            webservice_msg_flag = true;
            break;

        case MSG_TYPE_WEBIPTV_PAGE_NEXT_SUCCESS:
        {
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            grid_list_data.prefetching = false;
            const hccast_iptv_info_list_st *av_list = webiptv_get_av_list();
            grid_list_data_update(av_list);
            if (grid_list_data.pending_index < av_list->list.len)
            {
                grid_list_apply_pending_index();
                uint32_t ui_pos = grid_list_data.index % grid_list_data.depth;
                lv_group_focus_obj(lv_obj_get_child(objcont, ui_pos));
                grid_list_display_flush(false, &grid_list_data, av_list);
            }
            webservice_msg_flag = true;
            break;
        }

        case MSG_TYPE_WEBIPTV_PAGE_NEXT_ERROR:
        {
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            grid_list_data.prefetching = false;
            win_msgbox_msg_open(STR_VIDEO_INFO_ERR_RETRY_AGAIN, WIN_WEB_MSG_TIMEOUT, NULL, NULL);
            webservice_msg_flag = true;
            break;
        }

        case MSG_TYPE_WEBIPTV_PREFETCH_SUCCESS:
        {
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            grid_list_data.prefetching = false;
            bool is_last_page = (grid_list_data.page_idx == grid_list_data.page_cnt);
            bool page_not_full = (grid_list_data.list_cnt % grid_list_data.depth != 0);
            grid_list_data_update(webiptv_get_av_list());
            if (is_last_page && page_not_full)
            {
                uint32_t ui_pos = grid_list_data.index % grid_list_data.depth;
                lv_group_focus_obj(lv_obj_get_child(objcont, ui_pos));
                grid_list_display_flush(false, &grid_list_data, webiptv_get_av_list());
            }
            else
            {
                lv_obj_t *pagelabel = lv_obj_get_child(top_cont, 1);
                lv_label_set_text_fmt(pagelabel, "[%ld / %ld]", grid_list_data.page_idx, grid_list_data.page_cnt);
            }
            break;
        }

        case MSG_TYPE_WEBIPTV_PREFETCH_ERROR:
            if (win_data_buffing_is_open())
            {
                win_data_buffing_close();
                win_msgbox_msg_open(STR_VIDEO_INFO_ERR_RETRY_AGAIN, WIN_WEB_MSG_TIMEOUT, NULL, NULL);
            }
            grid_list_data.prefetching = false;
            break;

        case MSG_TYPE_WEBIPTV_VIDEO_LIST_ABORT:
        case MSG_TYPE_WEBIPTV_SEARCH_ABORT:
            grid_list_display_flush_by_empty();
            break;

        case MSG_TYPE_WEBIPTV_VERSION_UPDATE_START:
            win_data_buffing_open(lv_layer_top());
            break;

        case MSG_TYPE_WEBIPTV_VERSION_UPDATE_DONE:
            if (win_data_buffing_is_open())
                win_data_buffing_close();
            break;

        case MSG_TYPE_WEBIPTV_THUMBNAIL_SUCCESS:
            grid_list_display_flush_by_thumbnail(ctl_msg->msg_code);
            break;

        default:
            break;
    }

    return;
}
#endif

