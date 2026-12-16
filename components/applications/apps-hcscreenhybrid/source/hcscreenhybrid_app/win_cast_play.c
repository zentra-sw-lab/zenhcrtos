#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#include <signal.h>

#ifdef __HCRTOS__
#include <miracast/miracast_api.h>
#else
#include <hccast/miracast_api.h>
#endif

//#include <lvgl/lvgl.h>
#include "lvgl/lvgl.h"
#include "../lvgl/src/font/lv_font.h"

#include "menu_mgr.h"
#include "com_api.h"
#include "cast_api.h"
#include "osd_com.h"
#include "win_cast_root.h"

enum{
    CAST_TYPE_AIR,
    CAST_TYPE_MIRA,
    CAST_TYPE_HCLINK,
};
static uint32_t m_cast_type = CAST_TYPE_AIR;
static int g_hclink_upg_start = 0;
static volatile bool m_win_cast_play_open = false;
static lv_obj_t *m_label_msg = NULL;

bool win_cast_play_wait_open(uint32_t timeout)
{
    uint32_t count;
    count = timeout/20;
    int play_en = 0;

    while(count--){
        play_en = api_get_wireless_playback_enable();
        if (m_win_cast_play_open || !play_en){
            if (!play_en){
                printf("%s(), Exiting wireless menu.\n", __func__);
                return 0;
            }
            break;
        }     
        api_sleep_ms(20);
    }
    printf("%s(), m_win_cast_play_open(%d):%d\n", __func__, m_win_cast_play_open, count);
    return m_win_cast_play_open; 
}

static int win_cast_play_open(void *arg)
{
    printf("%s(), line: %d!\n", __func__, __LINE__);
    uint32_t msg_type;
    msg_type = (uint32_t)arg;

#if 0//CASTING_CLOSE_FB_SUPPORT	
    api_osd_show_onoff(false);
#endif	
    if (msg_type == MSG_TYPE_CAST_AIRMIRROR_START)
        m_cast_type = CAST_TYPE_AIR;
    else if (msg_type == MSG_TYPE_CAST_HCLINK_START)
        m_cast_type = CAST_TYPE_HCLINK;
    else
        m_cast_type = CAST_TYPE_MIRA;

    m_label_msg = lv_label_create(lv_layer_top());
    lv_obj_set_width(m_label_msg, LV_PCT(50));
    lv_obj_align(m_label_msg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(m_label_msg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(m_label_msg, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_text_font(m_label_msg, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_align(m_label_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(m_label_msg, LV_LABEL_LONG_WRAP);
    lv_label_set_text(m_label_msg, "Due to system limitations on mobile phones, please unlock your phone and use mirrored screen mirroring");
    lv_obj_add_flag(m_label_msg, LV_OBJ_FLAG_HIDDEN);
    m_win_cast_play_open = true;
    return API_SUCCESS;
}

static int win_cast_play_close(void *arg)
{
    printf("%s(), line: %d!\n", __func__, __LINE__);
    //lv_obj_clean(lv_scr_act());
#if 0//CASTING_CLOSE_FB_SUPPORT	    
    api_osd_show_onoff(true);
#endif
    win_msgbox_msg_close();
    lv_obj_del(m_label_msg);

    if (win_exit_to_cast_root_by_key_get())
    {
#if defined(MIRACAST_SUPPORT)
        if (CAST_TYPE_MIRA == m_cast_type)
        {
            hccast_mira_disconnect();
        }
#endif

#ifdef HCLINK_SUPPORT
        if (CAST_TYPE_HCLINK == m_cast_type && !g_hclink_upg_start)
        {
            hccast_hclink_stream_stop();
        }
#endif

#ifdef AIRCAST_SUPPORT
        if (CAST_TYPE_AIR == m_cast_type)
        {
            hccast_air_service_stop();
        }
#endif
    }

    win_exit_to_cast_root_by_key_set(false);
	m_win_cast_play_open = false;
	g_hclink_upg_start = 0;
    return API_SUCCESS;
}

static win_ctl_result_t win_cast_play_control(void *arg1, void *arg2)
{
    printf("%s()!\n", __FUNCTION__);

    (void)arg2;
    control_msg_t *ctl_msg = (control_msg_t*)arg1;
    win_ctl_result_t ret = WIN_CTL_SKIP;

    if(ctl_msg->msg_type == MSG_TYPE_CAST_AIRMIRROR_STOP ||
        ctl_msg->msg_type == MSG_TYPE_CAST_MIRACAST_STOP ||
        ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_STOP){

        ret = WIN_CTL_POPUP_CLOSE;
	}
	else if(ctl_msg->msg_type == MSG_TYPE_AIR_MIRROR_BAD_NETWORK)
	{
		win_msgbox_msg_open("Please try reconnect!", 1000*60*60, NULL, NULL);	
	}
    else if(ctl_msg->msg_type == MSG_TYPE_USB_WIFI_PLUGOUT)
    {
        win_exit_to_cast_root_by_key_set(true);
        ret = WIN_CTL_POPUP_CLOSE;
    }
    else if (ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_UPGADE_START)
    {
        printf("MSG_TYPE_CAST_HCLINK_UPGADE_START\n");
        g_hclink_upg_start = 1;
        win_des_t *cur_win = NULL;
        cur_win = &g_win_upgrade;
        cur_win->param = (void*)MSG_TYPE_HCLINK_UPGRADE;
        menu_mgr_push(cur_win);
        ret = WIN_CTL_PUSH_CLOSE;
    }
    else if (ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_SCREEN_LOCK)
    {
        printf("MSG_TYPE_CAST_HCLINK_SCREEN_LOCK\n");
        api_dis_show_onoff(false);
        lv_obj_clear_flag(m_label_msg, LV_OBJ_FLAG_HIDDEN);
    }
    else if (ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_SCREEN_UNLOCK)
    {
        printf("MSG_TYPE_CAST_HCLINK_SCREEN_UNLOCK\n");
        api_dis_show_onoff(true);
        lv_obj_add_flag(m_label_msg, LV_OBJ_FLAG_HIDDEN);
    }

    return ret;
}

win_des_t g_win_cast_play = 
{
    .open = win_cast_play_open,
    .close = win_cast_play_close,
    .control = win_cast_play_control,
};
