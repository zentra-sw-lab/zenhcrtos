
#include "app_config.h"

#if defined(AIRCAST_SUPPORT) || defined(MIRACAST_SUPPORT)

#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#include <signal.h>
//#include <lvgl/lvgl.h>
#include "lvgl/lvgl.h"
#include "../lvgl/src/font/lv_font.h"
#include "mul_lang_text.h"

#ifdef __HCRTOS__
#include <miracast/miracast_api.h>
#include <hcuapi/input.h>
#else
#include <hccast/miracast_api.h>
#endif

#include <hcuapi/input-event-codes.h>

#include "screen.h"
#include "setup.h"
//#include "menu_mgr.h"
#include "com_api.h"
#include "cast_api.h"
#include "network_api.h"
#include "osd_com.h"
#include "win_cast_root.h"
#include "factory_setting.h"
#include "key_event.h"

lv_obj_t *ui_cast_play = NULL;
static lv_obj_t *cast_play_root = NULL;
static lv_obj_t *m_label_msg = NULL;

static lv_group_t *m_cast_play_group = NULL;
static int g_hclink_upg_start = 0;

static volatile bool m_win_cast_play_open = false;
static void event_handler(lv_event_t * e);
static int win_cast_play_open(void *arg);
static int win_cast_play_close(void *arg);

static void win_cast_msg_pop(void)
{
    char text[128] = {0};
    
    if (api_key_hid_type_get() == KEY_HID_TYPE_MOUSE)
    {
        snprintf(text, sizeof(text), " %s ", api_rsc_string_get(STR_SWITCH_TO_MOUSE));
    }
    else if (api_key_hid_type_get() == KEY_HID_TYPE_KEYBOARD)
    {
        snprintf(text, sizeof(text), " %s ", api_rsc_string_get(STR_SWITCH_TO_KEYBOARD));
    }

    win_msg_pop_start(text);
}

static void event_handler(lv_event_t * e)
{
    lv_event_code_t event = lv_event_get_code(e);
    lv_obj_t * ta = lv_event_get_target(e);

    if (ta == ui_cast_play)
    {
        if(event == LV_EVENT_SCREEN_LOAD_START) 
            win_cast_play_open(NULL);
        else if (event == LV_EVENT_SCREEN_UNLOAD_START) 
            win_cast_play_close(NULL);
    } 
    else if (ta == cast_play_root)
    {
        if (event == LV_EVENT_KEY) 
        {
            lv_indev_t *key_indev = lv_indev_get_act();
            if (key_indev->proc.state == LV_INDEV_STATE_PRESSED)
            {
                uint32_t value = lv_indev_get_key(key_indev);
                if (value == LV_KEY_ESC)
                {
                    win_exit_to_cast_root_by_key_set(true);
#ifdef AIRP2P_SUPPORT
                    if (((win_cast_play_param() == MSG_TYPE_CAST_AIRMIRROR_START) \
                        || (win_cast_play_param() == MSG_TYPE_CAST_HCLINK_START) \
                        || (win_cast_play_param() == MSG_TYPE_CAST_MIRACAST_START)) && network_get_airp2p_state())
                    {   
                        _ui_screen_change(ui_airp2p_cast_root,0,0);
                    }
                    else
#endif
                    {
                        _ui_screen_change(ui_wifi_cast_root,0,0);
                    }    
                    
                    //change_screen(SCREEN_CHANNEL);
                }
                else if (value == FUNC_KEY_SCREEN_ROTATE)
                {
                    win_cast_mirror_rotate_switch();
                }
                else
                {   
#if 0                
                    int key = USER_KEY_FLAG^value;
                    if (key == KEY_BLUE)
                    {   
                        if(projector_get_some_sys_param(P_CAST_HID_CTRL_TYPE) == HID_CTRL_TYPE_IR)
                        {
                            int hid_type = api_key_hid_type_get() + 1;
                            api_key_hid_type_set(hid_type%KEY_HID_TYPE_MAX);
                            win_cast_msg_pop();
                        }
                    }
                    else if (key == KEY_GREEN)
                    {
                        win_cast_mirror_rotate_switch();
                    }
                    else if (key == KEY_YELLOW)
                    {
                        win_exit_to_cast_root_by_key_set(true);
                    #ifdef AIRP2P_SUPPORT
                        if (((win_cast_play_param() == MSG_TYPE_CAST_AIRMIRROR_START) \
                            || (win_cast_play_param() == MSG_TYPE_CAST_MIRACAST_START)) && network_get_airp2p_state())
                        {
                            _ui_screen_change(ui_airp2p_cast_root,0,0);
                        }
                        else
                    #endif
                        {
                            _ui_screen_change(ui_wifi_cast_root,0,0);
                        }
                    }
#endif
                }
            }
        }
    }
}

static bool win_cast_play_wait_open(uint32_t timeout)
{
    uint32_t count;
    count = timeout/20;
    int play_en = 0;

    while(count--){
        play_en = win_cast_get_play_request_flag();
        if (m_win_cast_play_open || !play_en){
            if (!play_en){
                printf("%s(), Exiting wireless menu.\n", __func__);
                return 0;
            }
            break;
        }
        api_sleep_ms(20);
    }
    printf("%s(), m_win_cast_play_open(%d):%d\n", __func__, (int)m_win_cast_play_open, (int)count);
    return m_win_cast_play_open; 
}


static uint32_t m_hotkey[] = {KEY_POWER, KEY_VOLUMEUP, \
                    KEY_VOLUMEDOWN, KEY_MUTE, KEY_ROTATE_DISPLAY, KEY_FLIP,KEY_CAMERA_FOCUS,KEY_FORWARD,KEY_BACK,KEY_HOME,KEY_EPG};
static int win_cast_play_open(void *arg)
{
    (void)arg;
    uint32_t cast_type = win_cast_play_param();
	win_cast_set_m_stop_service_exit(true);
    printf("%s(): %s!\n", __func__, cast_type == MSG_TYPE_CAST_AIRMIRROR_START ? "Air mirror!" : "Miracast");    


    cast_play_root = lv_obj_create(ui_cast_play);
    osd_draw_background(cast_play_root, true);
    lv_obj_clear_flag(cast_play_root, LV_OBJ_FLAG_SCROLLABLE);

    api_hotkey_enable_set(m_hotkey, sizeof(m_hotkey)/sizeof(m_hotkey[0]));

    m_cast_play_group = lv_group_create();
    key_set_group(m_cast_play_group);

    lv_obj_add_event_cb(cast_play_root, event_handler, LV_EVENT_ALL, NULL);    
    lv_group_add_obj(m_cast_play_group, cast_play_root);
    lv_group_focus_obj(cast_play_root);

    m_label_msg = lv_label_create(lv_layer_top());
    lv_obj_set_width(m_label_msg, LV_PCT(50));
    lv_obj_align(m_label_msg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(m_label_msg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(m_label_msg, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_text_font(m_label_msg, osd_font_get(FONT_MID), 0);
    lv_obj_set_style_text_align(m_label_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(m_label_msg, LV_LABEL_LONG_WRAP);
    lv_label_set_text(m_label_msg, "Due to system limitations on mobile phones, please unlock your phone and use mirrored screen mirroring");
    lv_obj_add_flag(m_label_msg, LV_OBJ_FLAG_HIDDEN);

    //extern void api_set_i2so_gpio_mute_auto(void);
    api_set_i2so_gpio_mute_auto();

    //exit by phone, the flag would be set false, so set true here
    //to avoid hot key exit.
    win_exit_to_cast_root_by_key_set(true);
	m_win_cast_play_open = true;
	return API_SUCCESS;
}

static int win_cast_play_close(void *arg)
{
    printf("%s(), line: %d!\n", __func__, __LINE__);
    //lv_obj_clean(lv_scr_act());

    uint32_t cast_type = win_cast_play_param();

    if (win_exit_to_cast_root_by_key_get()){
        if (MSG_TYPE_CAST_AIRMIRROR_START == cast_type){
            hccast_air_service_stop();
            hccast_air_service_start();
        }
    }

    if (MSG_TYPE_CAST_MIRACAST_START == cast_type)
    {
        hccast_mira_service_stop();
    }

    if (MSG_TYPE_CAST_HCLINK_START == cast_type && !g_hclink_upg_start)
    {
#ifdef HCLINK_SUPPORT
        if (win_exit_to_cast_root_by_key_get())
            hccast_hclink_stream_stop();
#endif
    }

    if (m_cast_play_group){
        lv_group_remove_all_objs(m_cast_play_group);
        lv_group_del(m_cast_play_group);
        key_set_group(NULL);
        //lv_group_set_default(NULL);
    }
    lv_obj_del(cast_play_root);
    lv_obj_del(m_label_msg);
    win_msg_pop_stop();
	m_win_cast_play_open = false;
	g_hclink_upg_start = 0;
    printf("%s(), line: %d!\n", __func__, __LINE__);

    api_hotkey_disable_clear();

    win_clear_popup();

    return API_SUCCESS;
}

static void win_cast_play_control(void *arg1, void *arg2)
{
    printf("%s()!\n", __FUNCTION__);

    (void)arg2;
    control_msg_t *ctl_msg = (control_msg_t*)arg1;

    if(ctl_msg->msg_type == MSG_TYPE_CAST_AIRMIRROR_STOP ||
        ctl_msg->msg_type == MSG_TYPE_CAST_MIRACAST_STOP ||
        ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_STOP)
    {
        
        win_exit_to_cast_root_by_key_set(false);
#ifdef AIRP2P_SUPPORT
        if (((ctl_msg->msg_type == MSG_TYPE_CAST_AIRMIRROR_STOP) \
            || (ctl_msg->msg_type == MSG_TYPE_CAST_MIRACAST_STOP) \
            || (ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_STOP)) && (network_get_airp2p_state()))
        {
            _ui_screen_change(ui_airp2p_cast_root,0,0);
        }
        else
#endif
        {
            _ui_screen_change(ui_wifi_cast_root,0,0);
        }     
    }
    else if(ctl_msg->msg_type == MSG_TYPE_AIR_MIRROR_BAD_NETWORK)
    {
        win_msgbox_msg_open(STR_NETWORK_ERR, 1000*60*60, NULL, NULL);	
    }
    else if(ctl_msg->msg_type == MSG_TYPE_CAST_AIRCAST_VOL_SET)
    {
        int vol = (int)ctl_msg->msg_code;
        if (ui_mute_get()){
            ui_mute_set();
        }
        api_media_set_vol(vol);
        projector_set_some_sys_param(P_VOLUME, (int)vol);
        projector_sys_param_save();
    }
    else if (ctl_msg->msg_type == MSG_TYPE_CAST_HCLINK_UPGADE_START)
    {
        g_hclink_upg_start = 1;
        control_msg_t m_ctl_msg = {0};
        m_ctl_msg.msg_type = MSG_TYPE_NET_UPGRADE;
        api_control_send_msg(&m_ctl_msg);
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

}

void ui_cast_play_init(void)
{
    screen_entry_t cast_play_entry;

    ui_cast_play = lv_obj_create(NULL);

    lv_obj_clear_flag(ui_cast_play, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_add_event_cb(ui_cast_play, event_handler, LV_EVENT_ALL, NULL);
    lv_obj_set_style_bg_opa(ui_cast_play, LV_OPA_TRANSP, 0);

    cast_play_entry.screen = ui_cast_play;
    cast_play_entry.control = win_cast_play_control;
    api_screen_regist_ctrl_handle(&cast_play_entry);
    cast_mira_ui_wait_init(win_cast_play_wait_open);
    cast_air_ui_wait_init(win_cast_play_wait_open);
}


// win_des_t g_win_cast_play = 
// {
//     .open = win_cast_play_open,
//     .close = win_cast_play_close,
//     .control = win_cast_play_control,
// };


#endif
