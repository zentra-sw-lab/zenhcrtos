#include "app_config.h"
#include <stdio.h>



#ifdef WIFI_SUPPORT
#include "wifi.h"
#include<stdlib.h>
#include<unistd.h>


#ifdef __HCRTOS__
    #include <freertos/FreeRTOS.h>
    #include <freertos/task.h>
    #include <freertos/event_groups.h>
    #define WIFI_DEV_DETECTING_TIME 2000
#else
    #define WIFI_DEV_DETECTING_TIME 10000
#endif

#include <pthread.h>
#include <hccast/hccast_net.h>
#include "setup.h"

#include "factory_setting.h"

#include "mul_lang_text.h"
#include "com_api.h"
#include "osd_com.h"
#include "network_api.h"
#include "../../app_config.h"
#include "hcstring_id.h"
#include <hudi/hudi_list.h>
#include "../main_page/main_page.h"
#include "app_log.h"

#ifdef LVGL_RESOLUTION_240P_SUPPORT
    #define WIFI_SCR_HOR_PAD 0
    #define WIFI_SETTING_HOR_PAD 0
    #define WIFI_LIST_HOR_PAD 0
    #define WIFI_SUB_LIST_HOR_PAD 0
    #define WIFI_SUB_LIST_FLEX_GROUP0 3
    #define WIFI_SUB_LIST_FLEX_GROUP1 41
    #define WIFI_SUB_LIST_FLEX_GROUP2 22
    #define WIFI_SUB_LIST_FLEX_GROUP3 2
    #define WIFI_SETTING_WIDTH_PCT 28
    #define WIFI_SETTING_HEIGHT_PCT 70
    #define WIFI_IP_MSG_WIDGET_WIDTH_PCT 70
    #define WIFI_IP_MSG_WIDGET_HEIGHT_PCT 82
    #define WIFI_IP_MSG_SUB_LIST_PAD_VER 2
    #define WIFI_IP_MSG_PAD_HOR 4
    #define WIFI_LIST_FONT SiYuanHeiTi_Light_3500_12_1b
    #define WIFI_CONNE_WIDGET_HEIGHT_PCT 70
    #define WIFI_CONNE_WIDGET_WIDTH_PCT 60
    #define WIFI_CONNE_WIDGET_ALIGN_TOP 1
    #define WIFI_CONNE_WIDGET_ALIGN_TOP0 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP1 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP2 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP3 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP4 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP5 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP6 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP7 0
    #define STR_WIFI_CONNECT_ERR_MSG_BOX_W 50
    #define STR_WIFI_SAVED_CONNECT_MSG_BOX_W 50
    #define STR_WIFI_CONNECT_ERR_MSG_BOX_H 35
    #define STR_WIFI_SAVED_CONNECT_MSG_BOX_H 20
    #define WIFI_RECONN_MSG_BOX_W 45
    #define WIFI_RECONN_MSG_BOX_H 35
    #define STR_WIFI_ADD_HIDDEN_NET_WIDGET_W 62
    #define STR_WIFI_ADD_HIDDEN_NET_WIDGET_H 50      
    #define STR_WIFI_ADD_HIDDEN_DROP_OBJ_W 75
    #define STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_LINE_SPACE 3
    #define STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_PAD 3
    #define WIFI_ONOFF_H 90
    #define WIFI_NEW_PWD_WIDGET_W 65
    #define WIFI_NEW_PWD_WIDGET_H 40
    #define WIFI_SUB_TEXT_LIST_V_PCT 10 //LV_SIZE_CONTEXT
    #define SEARCHING_LABEL_HOR_PCT 30
    #define WIFI_CONN_WIDGET_SET_H 0
#else
    #define WIFI_SCR_HOR_PAD lv_disp_get_hor_res(lv_disp_get_default())/24
    #define WIFI_SETTING_HOR_PAD -1 //默认
    #define WIFI_LIST_HOR_PAD -1 //默认
    #define WIFI_SUB_LIST_HOR_PAD -1//默认
    #define WIFI_SUB_LIST_FLEX_GROUP0 1
    #define WIFI_SUB_LIST_FLEX_GROUP1 21
    #define WIFI_SUB_LIST_FLEX_GROUP2 6
    #define WIFI_SUB_LIST_FLEX_GROUP3 1
    #define WIFI_SETTING_WIDTH_PCT 30
    #define WIFI_SETTING_HEIGHT_PCT 52
    #define WIFI_IP_MSG_WIDGET_WIDTH_PCT 44
    #define WIFI_IP_MSG_WIDGET_HEIGHT_PCT 65
    #define WIFI_IP_MSG_SUB_LIST_PAD_VER -1 //默认
    #define WIFI_IP_MSG_PAD_HOR -1//默认
    #define WIFI_LIST_FONT LISTFONT_3000
    #define WIFI_CONNE_WIDGET_HEIGHT_PCT 52
    #define WIFI_CONNE_WIDGET_WIDTH_PCT 30
    #define WIFI_CONNE_WIDGET_ALIGN_TOP 3
    #define WIFI_CONNE_WIDGET_ALIGN_TOP0 7
    #define WIFI_CONNE_WIDGET_ALIGN_TOP1 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP2 7
    #define WIFI_CONNE_WIDGET_ALIGN_TOP3 0
    #define WIFI_CONNE_WIDGET_ALIGN_TOP4 7
    #define WIFI_CONNE_WIDGET_ALIGN_TOP5 3
    #define WIFI_CONNE_WIDGET_ALIGN_TOP6 7
    #define WIFI_CONNE_WIDGET_ALIGN_TOP7 6
    #define STR_WIFI_CONNECT_ERR_MSG_BOX_W 28 //默认
    #define STR_WIFI_SAVED_CONNECT_MSG_BOX_W 28 //默认
    #define STR_WIFI_CONNECT_ERR_MSG_BOX_H 0 //默认
    #define STR_WIFI_SAVED_CONNECT_MSG_BOX_H 0
    #define WIFI_RECONN_MSG_BOX_W 0 // 默认
    #define WIFI_RECONN_MSG_BOX_H 0 //默认
    #define WIFI_DISCONNECT_MSG_BOX_W 32
    #define WIFI_DISCONNECT_MSG_BOX_H 27 // two lines
    #define STR_WIFI_ADD_HIDDEN_NET_WIDGET_W 30 //默认
    #define STR_WIFI_ADD_HIDDEN_NET_WIDGET_H 35 //默认
    #define STR_WIFI_ADD_HIDDEN_DROP_OBJ_W 65
    #define STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_LINE_SPACE -1 //默认
    #define STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_PAD -1 //默认
    #define WIFI_ONOFF_H -1//默认
    #define WIFI_NEW_PWD_WIDGET_W 40
    #define WIFI_NEW_PWD_WIDGET_H 28
    #define WIFI_SUB_TEXT_LIST_V_PCT 10
    #define SEARCHING_LABEL_HOR_PCT 23
    #define WIFI_CONN_WIDGET_SET_H 1
#endif

lv_obj_t *wifi_scr = NULL;
lv_group_t *wifi_g = NULL;

LV_FONT_DECLARE(font_china_22);

LV_IMG_DECLARE(wifi4);
LV_IMG_DECLARE(wifi3);
LV_IMG_DECLARE(wifi2);
LV_IMG_DECLARE(wifi1);
LV_IMG_DECLARE(wifi0);
LV_IMG_DECLARE(wifi_no);
LV_IMG_DECLARE(wifi_icon);
LV_IMG_DECLARE(refresh_icon);
LV_IMG_DECLARE(pwd_icon);
LV_IMG_DECLARE(no_pwd_icon);
LV_IMG_DECLARE(wifi_add_icon);
LV_IMG_DECLARE(return_main_icon);
LV_IMG_DECLARE(prompt_icon);
LV_IMG_DECLARE(wifi_limited);
LV_IMG_DECLARE(IDB_Icon_unsupported);

wifi_scan_type scan_type = WIFI_SCAN_SEARCH;
wifi_conn_type conn_type = WIFI_CONN_NORMAL;
int saved_wifi_sig_strength_max_id = -1;
lv_obj_t* wifi_lists;
lv_obj_t *wifi_onoff;
lv_obj_t *wifi_search;
lv_obj_t *wifi_add;
lv_obj_t *cur_wifi_setting_obj;
lv_obj_t *wifi_return;
lv_obj_t *wifi_save_obj;
lv_obj_t *wifi_nearby_obj;
static lv_obj_t* msg_box, *reconn_msg_box;
static lv_obj_t *disconnect_box = NULL;
static lv_obj_t *cur_scr_focused_obj = NULL;
static bool is_reconn = false;
static int cur_wifi_id = -1;//wifi列表当前选中的id
static int cur_wifi_conning_id = -1;//wifi列表中当前正在连接的节点的id
static int next_wifi_connect_id = -1; // ID of the node to be connected in the Wi-Fi list
static lv_obj_t *show_ip_widget;
static lv_obj_t *wifi_conn_widget;
static int wifi_widget_x=0;
static int wifi_widget_y=0;
static lv_obj_t *wifi_add_hidden_net_widget;
static lv_obj_t *static_ip_input_widget;
static lv_obj_t *kb;
static bool wifi_had_con_by_cast = false;
static bool wifi_is_scaning = false;
static bool wifi_is_conning = false;
lv_obj_t *searching_label = NULL;//搜索时提示的指针
lv_timer_t *timer_scan=NULL;

static lv_obj_t* slave_mask = NULL;

extern lv_obj_t* slave_scr_obj;//top层上的对象
extern lv_obj_t *wifi_show;

static void list_sub_wifi_ssid_set(int id, char* ssid);
static void list_sub_wifi_sig_strength_set(int id, void* img);
static lv_obj_t* create_keypad_widget(lv_obj_t *, lv_event_cb_t,int);
static void list_sub_wifi_btn_event_handle(lv_event_t* e);
static void list_sub_wifi_btn_3_event_handle(lv_event_t *e);
static void list_sub_wifi_btn_1_event_handle(lv_event_t *e);
static void saved_wifi_reconn_event_handle(lv_event_t *e);
static void event_handle(lv_event_t *e);
void wifi_screen_init();
static void wifi_screen_open();
extern lv_obj_t* create_list_obj1(lv_obj_t *parent, int w, int h);
extern lv_obj_t* create_list_sub_text_obj1(lv_obj_t *parent, int w, int h, int str1, int font_id);
lv_obj_t* create_list_sub_wifi_text_obj(lv_obj_t *parent, int str1);
static lv_obj_t* create_list_sub_text_obj(lv_obj_t *parent,int w, int h, list_sub_param param, int type);
static lv_obj_t* create_list_sub_wifi_ip_msg_btn_obj(lv_obj_t *parent, int key, bool prompt1, char *value, bool prompt2, bool is_disable);
static lv_obj_t* create_list_sub_wifi_setting_btn_obj(lv_obj_t *parent, void *icon, int str);
static lv_obj_t* create_list_sub_wifi_btn_obj(lv_obj_t *parent, void *icon, char* str1);
static lv_obj_t* create_list_sub_wifi_btn_obj0(lv_obj_t *parent, void *icon, char* str1, int str2);
static char* get_list_sub_wifi_ssid(int id);
static lv_obj_t* get_list_sub_wifi_status_obj(int id);
static lv_obj_t* get_list_sub_wifi_prompt_obj(int id);
//static void wifi_conne_task(void* parm);
static bool kb_enter_btn_run_cb0();
static void wifi_scan_task(void* parm);
static void seaching_timer_handle(lv_timer_t* t);
void btns_event_handle(lv_event_t *e);
static void checkout_event_handle(lv_event_t*e);
static void wifi_conne_kb_event_handle(lv_event_t* e);
static void pwd_event_handle(lv_event_t *e);
static void focus_kb_timer_handle(lv_timer_t *t);
static void ssid_event_handle(lv_event_t *e);
static void create_wifi_new_pwd_conne_widget();
static lv_obj_t* create_ip_msg_widget(char* ssid, char* net_mode, char* ip_addr, char *freq, char *encryptmode, char *mac);
static void create_conn_ip_msg_widget(char* ssid, char* net_mode, char* ip_addr, char *freq, char *encryptmode, char *mac);
static void create_wifi_conne_widget_(char* name, char* strength, char *security, char* pwd);
static void create_connection_widget(char* name, char* strength, char *security);
static void create_static_ip_input_widget(char *name, int sel_id);
static void static_ip_keyboard_handle(lv_event_t* e);
static void ip_msg_event_handle(lv_event_t *e);
void wifi_onoff_event_handle(lv_event_t *e);
void wifi_search_event_handle(lv_event_t *e);
void wifi_add_event_handle(lv_event_t *e);
void wifi_return_event_handle(lv_event_t *e);
void wifi_sw_event_handle(lv_event_t *e);
void wifi_lists_event_handle(lv_event_t *e);
static void slave_scr_clear();
static int wifi_connect(char *ssid , char *pwd);
static int wifi_connect_timeout(hccast_wifi_ap_info_t *wifi_ap, int timeout);
int projector_wifi_scan();
//int projector_wifi_init(void);
int projector_wifi_exit(void);
//int projector_wifi_mgr_callback_func(hccast_wifi_event_e event, void* in, void* out);
static void win_wifi_control(void* arg1, void* arg2);
//wifi 保存列表
extern bool get_m_wifi_connecting();
static void _wifi_list_event_handler_process(lv_event_t* e);

static pthread_mutex_t wifi_list_mutex;
static pthread_mutex_t *wifi_list_mutex_p=NULL;
static bool __wifi_list_update_enable = false;
hccast_wifi_ap_info_t hidden_ap_info = {0};
hccast_wifi_ap_info_t cur_conne = {0};
hccast_wifi_ap_info_t *cur_conne_p = NULL;
wifi_connected_info_t connected_ap_info = {0};

hccast_udhcp_result_t udhcp_result={0};
static int m_wifi_detect_ready = 0;

static hudi_list_t *g_wifi_scan_list = NULL;
static wifi_scan_info_t cur_wifi_conning_node = {0};

static pthread_t g_connect_tid = 0;
static bool g_wifi_thread_running = false;

#define APP_WIFI_PWD_MIN_LEN                 (8)
#define APP_WIFI_PWD_MAX_LEN                 (32)
#define APP_WIFI_CONNECTING_TIMEOUT          (30)
#define APP_WIFI_CONNECTING_MAX_TIMEOUT      (60)



bool wifi_list_update_is_enable()
{
    return __wifi_list_update_enable;
}

void wifi_list_mutex_lock()
{
    if(wifi_list_mutex_p)
    {
        pthread_mutex_lock(wifi_list_mutex_p);
    }
}

void wifi_list_mutex_unlock()
{
    if(wifi_list_mutex_p)
    {
        pthread_mutex_unlock(wifi_list_mutex_p);
    }
}

static void wifi_list_node_free(void *val)
{
    if (!val)
    {
        return;
    }

    free(val);
}

hudi_list_t *wifi_list_create(void)
{
    if (g_wifi_scan_list == NULL)
    {
        g_wifi_scan_list = hudi_list_new();
        g_wifi_scan_list->free = wifi_list_node_free;
    }
    return g_wifi_scan_list;
}

static void wifi_list_destroy(void)
{
    if (g_wifi_scan_list)
    {
        hudi_list_destroy(g_wifi_scan_list);
        g_wifi_scan_list = NULL;
    }
}

static char* wifi_get_quality(int i){
    if(i>=68 && i<=100){
        return "very good";
    }else if(i>=46 && i<68){
        return "good";
    }else if (i>=24 && i<46){
        return "normal";
    }else{
        return "bad";
    }
}

static char* wifi_quality_to_img(int quality){
    void *img = (quality>=68) ? &wifi4 :
                (quality<68 && quality>=46) ? &wifi3 :
                (quality<46 && quality>=24) ? &wifi2 :
                (quality<24) ? &wifi1: &wifi1;
    return img;
}

static char* wifi_get_encryMode_str(int i){
    switch (i)
    {
    case HCCAST_WIFI_ENCRYPT_MODE_NONE:
        return "NONE";
    case HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP:
        return "WEP";
    case  HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP:
        return "SHARED WEP";
    case HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_TKIP:
    case HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_AES:
        return "WPA-PSK";
    case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_TKIP:
    case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES:;
        return "WPA/WPA2";
    case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE:
        return "WPA3";
    default:
        break;
    }
    return "";
}

void set_wifi_had_con_by_cast(bool b){
    wifi_had_con_by_cast = b;
}

bool wifi_is_conning_get(){
    return wifi_is_conning;
}

void wifi_is_reconning_set(bool en){
    if(lv_scr_act() != wifi_scr){
        is_reconn = en;        
    }
}

static lv_group_t* kb_g;
static lv_group_t* default_g;
static void kb_g_onoff(bool en){
    if(en){
        default_g = lv_group_get_default();
        kb_g = lv_group_create();
        key_set_group(kb_g);
    } else{
        key_set_group(default_g);
        lv_group_remove_all_objs(kb_g);
        lv_group_del(kb_g);
        kb_g = NULL;
    }
}

void wifi_get_udhcp_result(hccast_udhcp_result_t* result){
    memcpy(&udhcp_result, result, sizeof(hccast_udhcp_result_t));
}

static void slave_scr_clear()
{
    if (show_ip_widget)
    {
        lv_obj_del(show_ip_widget);
        show_ip_widget = NULL;
    }
    if (static_ip_input_widget)
    {
        lv_obj_del(static_ip_input_widget);
        static_ip_input_widget = NULL;
    }
    if (wifi_add_hidden_net_widget)
    {
        lv_obj_del(wifi_add_hidden_net_widget);
        wifi_add_hidden_net_widget = NULL;
    }
    if (wifi_conn_widget)
    {
        lv_obj_del(wifi_conn_widget);
        wifi_conn_widget = NULL;
    }
    if (reconn_msg_box)
    {
        lv_obj_del(reconn_msg_box);
        reconn_msg_box = NULL;
    }
    if (disconnect_box)
    {
        lv_obj_del(disconnect_box);
        disconnect_box = NULL;
    }
    if (kb)
    {
        lv_obj_del(kb);
        kb=NULL;
        kb_g_onoff(false);
    }
    if (slave_mask)
    {
        lv_obj_del(slave_mask);
        slave_mask = NULL;
    }
    if (cur_scr_focused_obj)
    {
        lv_group_focus_obj(cur_scr_focused_obj);
    }
}

static bool slave_is_show()
{
    if (show_ip_widget || static_ip_input_widget || wifi_add_hidden_net_widget \
       || wifi_conn_widget || reconn_msg_box || disconnect_box || kb || slave_mask)
    {
        return true;
    }
    return false;
}

static void update_saved_wifi_list()
{
    int i=0;
    lv_obj_t *obj;
    bool reset_index_flag = false;
    hccast_wifi_ap_info_t *res = NULL;
    int save_index = app_wifi_connect_status_get() ? 2 : 1;
    if ((cur_wifi_id - save_index) >= 0)
    {
        res = sysdata_get_wifi_info_by_index(cur_wifi_id - save_index);
    }
    if (res != NULL && res->quality < 0)
    {
        slave_scr_clear();
    }
    sysdata_wifi_ap_sort(app_wifi_connect_status_get());
    for (res = sysdata_get_wifi_info_by_index(i); res != NULL; res = sysdata_get_wifi_info_by_index(++i)){
        int quality = res->quality;
        void *img = wifi_quality_to_img(quality);
        if(i == 0 && app_wifi_connect_status_get()){
            if(app_wifi_is_limited_internet())
                img = &wifi_limited;
            list_sub_wifi_sig_strength_set(0, img);
            continue;
        }

        if(quality < 0){
            app_log(LL_NOTICE, "don't show ssid : %s", res->ssid);
            // When triggering a search in the wifi_setting_obj cur_wifi_id = -1
            if(save_index == cur_wifi_id)
            {
                reset_index_flag = 1;
            }
            continue;
        }

        if(save_index < lv_obj_get_index(wifi_nearby_obj)){
            list_sub_wifi_ssid_set(save_index, res->ssid);
            list_sub_wifi_sig_strength_set(save_index, img);
        }else{
            obj = create_list_sub_wifi_btn_obj0(wifi_lists, img, res->ssid, STR_BT_SAVED);
            lv_obj_move_to_index(obj, lv_obj_get_index(wifi_nearby_obj));
        }
        save_index++;
    }

    while(save_index < lv_obj_get_index(wifi_nearby_obj)){
        if(cur_wifi_id == lv_obj_get_index(wifi_nearby_obj)-1){
            cur_wifi_id--;
        }
        lv_obj_del(lv_obj_get_child(wifi_lists, lv_obj_get_index(wifi_nearby_obj)-1));
    }
    /*Avoid focusing on the label obj*/
    if(cur_wifi_id == lv_obj_get_index(wifi_save_obj)){
        cur_wifi_id++;
        reset_index_flag = true;
    }
    if(cur_wifi_id == lv_obj_get_index(wifi_nearby_obj)){
        cur_wifi_id++;
        reset_index_flag = true;
    }
    if (slave_is_show())
        return;
    if (cur_wifi_id >= 0 && cur_wifi_id < lv_obj_get_child_cnt(wifi_lists) && cur_scr_focused_obj == wifi_lists)
    {
        lv_obj_scroll_to_view(lv_obj_get_child(wifi_lists, cur_wifi_id), LV_ANIM_OFF);
        lv_obj_add_state(lv_obj_get_child(wifi_lists, cur_wifi_id), LV_STATE_CHECKED);
    }
    else
    {
        lv_group_focus_obj(cur_wifi_setting_obj);
        cur_wifi_id = -1;
    }
}

//add for wifi msg pop.
static lv_obj_t *m_obj_msg = NULL;
static lv_obj_t *ui_tip_img;
static lv_obj_t *ui_tip_lab;
static lv_timer_t *msgbox_timer = NULL;
static msg_timeout_func m_msg_timeout_func = NULL;
static void *m_timeout_func_data = NULL;

static void wifi_msgbox_msg_clear()
{
    if (msgbox_timer){
        lv_timer_pause(msgbox_timer);
        lv_timer_del(msgbox_timer);
    }
    msgbox_timer = NULL;

    if (m_obj_msg && lv_obj_is_valid(m_obj_msg))
    {
        lv_obj_del(m_obj_msg);
    }
    m_obj_msg = NULL;
}

static void wifi_msgbox_timer_cb(lv_timer_t * t)
{
    wifi_msgbox_msg_clear();
	
    if (m_msg_timeout_func)
    {
        m_msg_timeout_func(m_timeout_func_data);
    }
}

void wifi_msgbox_msg_close(void)
{
    wifi_msgbox_msg_clear();
    m_msg_timeout_func = NULL;
    m_timeout_func_data = NULL;
}

static void wifi_msgbox_msg_open(int str_msg_id, uint32_t timeout, wifi_msg_timeout_func timeout_func, void *user_data)
{
    wifi_msgbox_msg_close();
    if (!m_obj_msg || !lv_obj_is_valid(m_obj_msg)){
        m_obj_msg = lv_obj_create(lv_layer_top());
        lv_obj_set_size(m_obj_msg,LV_PCT(40),LV_PCT(35));
        lv_obj_set_x(m_obj_msg, 0);
        lv_obj_set_y(m_obj_msg, MSGBOX_Y_OFS);
        lv_obj_set_align(m_obj_msg, LV_ALIGN_CENTER);
        lv_obj_clear_flag(m_obj_msg, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(m_obj_msg, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_color(m_obj_msg, lv_color_hex(0x4D72E0), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(m_obj_msg, 255, LV_PART_MAIN | LV_STATE_DEFAULT);

        // ui_tip_img
        ui_tip_img = lv_img_create(m_obj_msg);
        lv_obj_set_width(ui_tip_img, LV_SIZE_CONTENT);
        lv_obj_set_height(ui_tip_img, LV_SIZE_CONTENT);
        lv_obj_set_x(ui_tip_img, 0);
        lv_obj_set_y(ui_tip_img, 0);
        lv_img_set_src(ui_tip_img, &IDB_Icon_unsupported);
        lv_obj_set_align(ui_tip_img, LV_ALIGN_CENTER);
        lv_obj_add_flag(ui_tip_img, LV_OBJ_FLAG_ADV_HITTEST);
        lv_obj_clear_flag(ui_tip_img, LV_OBJ_FLAG_SCROLLABLE);
    
        // ui_tip_lab
        ui_tip_lab = lv_label_create(m_obj_msg);
        lv_obj_set_width(ui_tip_lab, LV_SIZE_CONTENT);
        lv_obj_set_height(ui_tip_lab, LV_SIZE_CONTENT);
        lv_obj_set_x(ui_tip_lab, 0);
        lv_obj_set_y(ui_tip_lab, 0);
        lv_obj_set_align(ui_tip_lab, LV_ALIGN_BOTTOM_MID);
        lv_label_set_long_mode(ui_tip_lab,LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_color(ui_tip_lab, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_opa(ui_tip_lab, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_font(ui_tip_lab, &lv_font_montserrat_28, LV_PART_MAIN | LV_STATE_DEFAULT);

        if (0 != timeout && INVALID_VALUE_32 != timeout){
            msgbox_timer = lv_timer_create(wifi_msgbox_timer_cb, timeout, NULL);
        }
    }
    if (msgbox_timer)
    {
        lv_timer_reset(msgbox_timer);
        lv_timer_set_period(msgbox_timer, timeout);
    }

    lv_label_set_text(ui_tip_lab,(char *)api_rsc_string_get(str_msg_id));
    lv_obj_set_style_text_font(ui_tip_lab, osd_font_get(FONT_MID), 0);

    if (timeout_func){
        m_msg_timeout_func = timeout_func;
        m_timeout_func_data = user_data;
    }else{
        m_msg_timeout_func = NULL;
        m_timeout_func_data = NULL;
    }
}

static void wifi_detect_func(void *user_data)
{
    (void)user_data;
    if(!network_wifi_module_get())
    {
        wifi_msgbox_msg_open(STR_WIFI_DEV_DETECT_FAIL, 2000, NULL, NULL);
    }
    else
    {
        wifi_msgbox_msg_open(STR_WIFI_DEV_DETECT_OK, 2000, NULL, NULL);
    }
}

//当前screen对象事件处理

static void event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            change_screen(SCREEN_CHANNEL_MAIN_PAGE);
        }
    }else if(code == LV_EVENT_SCREEN_LOAD_START){
        wifi_screen_open();
        lv_group_focus_obj(wifi_onoff);
        __wifi_list_update_enable = true;
        if(!app_get_wifi_init_done() && !m_wifi_detect_ready){
            m_wifi_detect_ready = 0;
            wifi_msgbox_msg_open(STR_WIFI_DEV_DETECTING, WIFI_DEV_DETECTING_TIME, wifi_detect_func, NULL);
            return;
        }
        else{
            m_wifi_detect_ready = 1;
        }
        if(lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN)){  
            return;
        }
        if(projector_get_some_sys_param(P_WIFI_ONOFF)){
            if(app_wifi_connect_status_get() || is_reconn){
                if(!cur_conne_p){
                    memcpy(&cur_conne, sysdata_get_wifi_info_by_index(0), sizeof(hccast_wifi_ap_info_t));
                    cur_conne_p = &cur_conne;
                }
            }else{
                cur_conne_p =  NULL;
            }
            if(is_reconn){
                cur_wifi_conning_id = 1;
                return;
            }
            if(!hccast_wifi_mgr_is_connecting()){
                wifi_is_conning = false;
                scan_type = WIFI_SCAN_ENTER;
                projector_wifi_scan();
            }        
        }
        app_log(LL_DEBUG, "%s: %d", __func__, __LINE__);
    }
    else if (code == LV_EVENT_SCREEN_UNLOAD_START){
        __wifi_list_update_enable = false;
        m_wifi_detect_ready = 0;
        wifi_msgbox_msg_close();
        if (lv_obj_is_valid(msg_box)){
            delete_message_box(msg_box);
            msg_box=NULL;
        }
        if (wifi_is_scaning || wifi_is_conning || is_reconn){
            hccast_wifi_mgr_op_abort();
            wifi_is_scaning = false;
            wifi_is_conning = false;
            is_reconn = false;
        }
        if (wifi_g)
            lv_group_del(wifi_g);
        wifi_g = NULL;
        key_set_group(NULL);

        if(timer_scan){
            lv_timer_pause(timer_scan);
            lv_timer_del(timer_scan);
            timer_scan = NULL;
        }
        wifi_list_mutex_lock();
        if (g_connect_tid)
        {
            g_wifi_thread_running = false;
            pthread_join(g_connect_tid, NULL);
            g_connect_tid = 0;
        }
        wifi_list_destroy();
        wifi_list_mutex_unlock();
        lv_obj_clean(wifi_scr);
        searching_label = NULL;
        wifi_save_obj = NULL;
        wifi_nearby_obj = NULL;
        cur_wifi_conning_id = -1;
        cur_wifi_id = -1;
        wifi_lists = NULL;
        wifi_onoff = NULL;
        wifi_return = NULL;
        wifi_search = NULL;
        cur_scr_focused_obj = NULL;
        conn_type = WIFI_CONN_NORMAL;
        slave_scr_clear();

        if(!projector_get_some_sys_param(P_WIFI_ONOFF)){
            api_wifi_pm_open();
        }

    }
}

void wifi_screen_init(){//wifi初始化
    wifi_scr = lv_obj_create(NULL);

    lv_obj_set_style_pad_ver(wifi_scr, lv_disp_get_ver_res(lv_disp_get_default())/30, 0);
    lv_obj_set_style_pad_hor(wifi_scr,WIFI_SCR_HOR_PAD, 0);
    lv_obj_set_style_pad_gap(wifi_scr, 0, 0);
    lv_obj_set_style_bg_color(wifi_scr, lv_color_make(81, 100, 117), 0);

    lv_obj_add_event_cb(wifi_scr, event_handle, LV_EVENT_ALL, 0);


    screen_entry_t wifi_entry;
    wifi_entry.screen = wifi_scr;
    wifi_entry.control = win_wifi_control;
    api_screen_regist_ctrl_handle(&wifi_entry);

    //初始化代码

    lv_obj_set_flex_flow(wifi_scr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(wifi_scr,LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    if(!wifi_list_mutex_p){
        pthread_mutex_init(&wifi_list_mutex, NULL);
        wifi_list_mutex_p = &wifi_list_mutex;
    }
}


static void wifi_screen_open(){ 

    lv_obj_t *wifi_setting;
    if (!wifi_g){
        wifi_g = lv_group_create();
        wifi_g->auto_focus_dis = 1;
    }
    key_set_group(wifi_g);

    wifi_setting = lv_obj_create(wifi_scr);
    lv_obj_set_size(wifi_setting,LV_PCT(WIFI_SETTING_WIDTH_PCT),LV_PCT(100));
    lv_obj_set_style_border_side(wifi_setting, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_radius(wifi_setting, 0, 0);
    lv_obj_set_style_pad_hor(wifi_setting, 0, 0);
    lv_obj_set_style_bg_opa(wifi_setting, LV_OPA_0, 0);    

    wifi_setting = create_list_obj1(wifi_setting,100 ,WIFI_SETTING_HEIGHT_PCT);
    lv_obj_set_style_bg_opa(wifi_setting, LV_OPA_0, 0);
    if(WIFI_SETTING_HOR_PAD>=0){
        lv_obj_set_style_pad_hor(wifi_setting, WIFI_SETTING_HOR_PAD, 0);
    }
    wifi_onoff = create_list_sub_wifi_setting_btn_obj(wifi_setting, &wifi_icon, -1);
    lv_obj_add_event_cb(wifi_onoff, wifi_onoff_event_handle,LV_EVENT_ALL, 0);
    if(projector_get_some_sys_param(P_WIFI_ONOFF)){
        lv_obj_add_state(lv_obj_get_child(wifi_onoff, 1) , LV_STATE_CHECKED);
    }
    wifi_search = create_list_sub_wifi_setting_btn_obj(wifi_setting, &refresh_icon, STR_WIFI_SEARCH);
    lv_obj_add_event_cb(wifi_search, wifi_search_event_handle, LV_EVENT_ALL, 0);
    wifi_add = create_list_sub_wifi_setting_btn_obj(wifi_setting, &wifi_add_icon, STR_WIFI_ADD);
    lv_obj_add_event_cb(wifi_add, wifi_add_event_handle, LV_EVENT_ALL, 0);
    wifi_return = create_list_sub_wifi_setting_btn_obj(wifi_setting, &return_main_icon, STR_WIFI_RET);
    lv_obj_add_event_cb(wifi_return, wifi_return_event_handle, LV_EVENT_ALL, 0);

    wifi_lists = create_list_obj1(wifi_scr,100-WIFI_SETTING_WIDTH_PCT, 100);
    lv_obj_add_flag(wifi_lists, LV_OBJ_FLAG_CHECKABLE);
    if(WIFI_LIST_HOR_PAD>=0){
        lv_obj_set_style_pad_hor(wifi_lists, WIFI_LIST_HOR_PAD, 0);
    }
    lv_obj_set_style_bg_opa(wifi_lists, LV_OPA_0, 0);
    if (!projector_get_some_sys_param(P_WIFI_ONOFF)){
        lv_obj_add_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_add_event_cb(wifi_lists, wifi_lists_event_handle, LV_EVENT_ALL, 0);

    int i=0;
    if(network_wifi_module_get() && app_wifi_connect_status_get()){
        void *img;
        hccast_wifi_ap_info_t * res = sysdata_get_wifi_info_by_index(0);
        if (app_wifi_is_limited_internet())
            img = &wifi_limited;
        else{
            int quality = res->quality;
            img = wifi_quality_to_img(quality);
        }
        create_list_sub_wifi_btn_obj0(wifi_lists,img, res->ssid, STR_BT_CONN);
        lv_obj_clear_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
        i = 1;
        m_wifi_detect_ready = 1;
    }

    wifi_save_obj = create_list_sub_wifi_text_obj(wifi_lists, STR_WIFI_SAVED);
    if(network_wifi_module_get()){
        for (hccast_wifi_ap_info_t * res = sysdata_get_wifi_info_by_index(i); res != NULL; res = sysdata_get_wifi_info_by_index(++i)){
            int quality = res->quality;
            void *img = wifi_quality_to_img(quality);
            if (hccast_wifi_is_connecting() && !strcmp(res->ssid, app_get_connecting_ssid())){ 
                lv_obj_t *obj = create_list_sub_wifi_btn_obj0(wifi_lists, &wifi4, res->ssid, STR_WIFI_CONNING);
                cur_wifi_conning_id = lv_obj_get_index(obj);
                conn_type = WIFI_CONN_NORMAL;
                wifi_is_conning = 1;
                m_wifi_detect_ready = 1;
            }
            else if (quality < 0){
                app_log(LL_NOTICE, "don't show ssid : %s", res->ssid);
                continue;
            }
            else{
                lv_obj_t *obj = create_list_sub_wifi_btn_obj0(wifi_lists, img, res->ssid, STR_BT_SAVED);
            }
        }
    }


    wifi_nearby_obj = create_list_sub_wifi_text_obj(wifi_lists,STR_WIFI_NEARBY);
    if (!searching_label){
        searching_label = lv_label_create(wifi_nearby_obj);
        lv_obj_align(searching_label, LV_ALIGN_TOP_RIGHT, 0,0);
       
        lv_obj_set_size(searching_label, LV_PCT(SEARCHING_LABEL_HOR_PCT), LV_PCT(100));//23
        lv_label_set_text(searching_label, " ");
        //set_label_text2(searching_label, STR_WIFI_SEARCHING, FONT_NORMAL);
        lv_obj_set_style_text_color(searching_label, lv_color_white(), 0);     
    }
    //lv_group_set_default(d_g);
}

lv_obj_t* create_list_sub_wifi_text_obj(lv_obj_t *parent, int str1){
    list_sub_param param;
    param.str_id = str1;
    return create_list_sub_text_obj(parent,100,WIFI_SUB_TEXT_LIST_V_PCT,param, LIST_PARAM_TYPE_INT);
}


static lv_obj_t* create_list_sub_text_obj(lv_obj_t *parent,int w, int h, list_sub_param param, int type){
    lv_obj_t *list_label;
    list_label = lv_list_add_text(parent, " ");
    lv_obj_set_style_text_align(list_label, LV_TEXT_ALIGN_LEFT, 0);
    if(WIFI_SUB_TEXT_LIST_V_PCT<0){
        lv_obj_set_size(list_label,LV_PCT(w),LV_SIZE_CONTENT);
    }else{
        lv_obj_set_size(list_label,LV_PCT(w),LV_PCT(WIFI_SUB_TEXT_LIST_V_PCT));
    }

    lv_obj_set_style_pad_ver(list_label, 0, 0);
    //lv_obj_set_style_pad_left(list_label,LV_PCT(1), 0);

    lv_obj_set_style_border_side(list_label, LV_BORDER_SIDE_FULL, LV_STATE_CHECKED);
    lv_obj_set_style_border_width(list_label, 0, 0);
    lv_obj_set_style_border_color(list_label, lv_color_white(), 0);
    lv_obj_set_style_border_opa(list_label, LV_OPA_0, 0);
    lv_obj_set_style_border_opa(list_label, LV_OPA_100, LV_STATE_CHECKED);

    lv_obj_set_style_bg_opa(list_label, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(list_label, LV_OPA_100, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(list_label, lv_palette_main(LV_PALETTE_BLUE), LV_STATE_CHECKED);

    lv_obj_set_style_text_color(list_label, lv_color_white(), 0);

    if(type == LIST_PARAM_TYPE_INT){
       //language_choose_add_label1(list_label, param.str_id);
       set_label_text2(list_label, param.str_id, FONT_NORMAL);
    }else if(type == LIST_PARAM_TYPE_STR){
        lv_label_set_text(list_label, param.str);
        lv_obj_set_style_text_font(list_label, &lv_font_montserrat_26,0);
    }

    return list_label;
}

static lv_obj_t* create_list_sub_wifi_ip_msg_btn_obj(lv_obj_t *parent, int key, bool prompt1, char *value, bool prompt2, bool is_disable){
    lv_obj_t *list_btn = lv_list_add_btn(parent, NULL, NULL);
    lv_obj_set_style_bg_color(list_btn, lv_palette_main(LV_PALETTE_BLUE), LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(list_btn, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(list_btn, LV_OPA_100, LV_STATE_CHECKED);
    lv_obj_set_style_pad_hor(list_btn, 0, 0);
    if(WIFI_IP_MSG_SUB_LIST_PAD_VER>=0){
        lv_obj_set_style_pad_ver(list_btn, WIFI_IP_MSG_SUB_LIST_PAD_VER, 0);
    }
    lv_group_remove_obj(list_btn);

    if(is_disable){
        lv_obj_set_style_text_color(list_btn, lv_color_make(175,175,175), 0);
    }else{
        lv_obj_set_style_text_color(list_btn, lv_color_white(), 0);
    }
    lv_obj_t *obj;

    obj = lv_label_create(list_btn);
    lv_label_set_text(obj , (char *)api_rsc_string_get(key));
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID), 0);
    lv_obj_set_flex_grow(obj, 11);
    lv_obj_set_height(obj, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(obj, 0, 0);

    if(prompt1){
        obj = lv_label_create(list_btn);
        lv_label_set_text(obj, LV_SYMBOL_LEFT);
        lv_obj_set_flex_grow(obj, 1);
    }

    obj = lv_label_create(list_btn);
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID), 0);
    lv_label_set_text(obj, value);
    lv_obj_set_flex_grow(obj, 10);
    lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_height(obj, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(obj, 0, 0);

    if(prompt2){
        obj = lv_label_create(list_btn);
        lv_label_set_text(obj, LV_SYMBOL_RIGHT);
        lv_obj_set_flex_grow(obj, 1);
    }
    return list_btn;
}



static lv_obj_t* create_list_sub_wifi_setting_btn_obj(lv_obj_t *parent, void *icon, int id){
    lv_obj_t *list_btn = lv_obj_create(parent);
    lv_obj_set_style_text_color(list_btn, lv_color_white(), 0);

    lv_group_add_obj(lv_group_get_default(), list_btn);
    if(icon){
        lv_obj_t *img = lv_img_create(list_btn);

        lv_img_set_src(img, icon);
        lv_obj_align(img, LV_ALIGN_LEFT_MID, 0, 0);
    }
    if(id == -1){
        lv_obj_t *sw = lv_switch_create(list_btn);

        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_add_event_cb(sw, wifi_sw_event_handle, LV_EVENT_ALL, 0);
        if(WIFI_ONOFF_H>=0){
            lv_obj_set_height(sw, lv_pct(WIFI_ONOFF_H));
        }
        
    } else{
        lv_obj_t *label = lv_label_create(list_btn);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);
        //language_choose_add_label1(label, id);
        set_label_text2(label, id, FONT_NORMAL);
        lv_obj_set_style_pad_ver(label, 0, 0);
        //lv_obj_set_style_text_font(label, &lv_font_montserrat_26, 0);
    }


    lv_obj_set_size(list_btn,LV_PCT(100),LV_PCT(25));

    //lv_obj_set_style_pad_gap(list_btn,40, 0);

    lv_obj_set_style_border_side(list_btn, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(list_btn, 2, 0);
    lv_obj_set_style_border_color(list_btn, lv_palette_main(LV_PALETTE_BLUE), 0);
    lv_obj_set_style_border_opa(list_btn, LV_OPA_0, LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(list_btn, LV_OPA_100, LV_STATE_FOCUSED);

    lv_obj_set_style_bg_opa(list_btn, LV_OPA_0, 0);
    lv_obj_set_style_pad_all(list_btn, 0, 0);    

    lv_obj_t *obj = lv_obj_get_child(list_btn, 0);
    lv_obj_set_flex_grow(obj, 1);
    lv_obj_set_style_pad_left(obj, 0, 0);

    obj = lv_obj_get_child(list_btn, 1);
    lv_obj_set_flex_grow(obj, 2);
    lv_obj_set_style_pad_right(obj, 0, 0);

    return list_btn;
}

static char* get_list_sub_wifi_ssid(int id){
    if(id>=0 && id < lv_obj_get_child_cnt(wifi_lists)){
        return lv_label_get_text(lv_obj_get_child(lv_obj_get_child(wifi_lists, id), 1));
    }else{
        app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
        return NULL;
    }
    
}

static lv_obj_t* get_list_sub_wifi_status_obj(int id){
    if(id>=0 && id < lv_obj_get_child_cnt(wifi_lists)){
        return lv_obj_get_child(lv_obj_get_child(wifi_lists, id), 2);
    }else{
        return NULL;
    }
}

static lv_obj_t* get_list_sub_wifi_prompt_obj(int id){
        if(id>=0 && id < lv_obj_get_child_cnt(wifi_lists)){
        return lv_obj_get_child(lv_obj_get_child(wifi_lists, id), 3);
    }else{
        return NULL;
    }
}

static void list_sub_wifi_ssid_set(int id, char* ssid){
    if(id>=0 && id < lv_obj_get_child_cnt(wifi_lists)){
        lv_obj_t* label = lv_obj_get_child(lv_obj_get_child(wifi_lists, id), 1);
        if(label){
            lv_label_set_text(label, ssid);
        }
    }
}

static void list_sub_wifi_sig_strength_set(int id, void* img){
    if(id>=0 && id < lv_obj_get_child_cnt(wifi_lists)){
        lv_obj_t* img_obj = lv_obj_get_child(lv_obj_get_child(wifi_lists, id), 0);
        if(img_obj && img_obj->class_p == &lv_img_class){
            lv_img_set_src(img_obj, img);
        }
    }
}

static lv_obj_t* create_list_sub_wifi_btn_obj0(lv_obj_t *parent, void *icon, char* str1, int str2){
    lv_obj_t *list_btn;
    list_btn = lv_list_add_btn(parent, NULL, NULL);
    lv_obj_set_style_bg_opa(list_btn, LV_OPA_0, 0);

    //lv_obj_set_style_pad_hor(list_btn, 0, 0);
    lv_group_remove_obj(list_btn);
    lv_obj_set_flex_align(list_btn, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_size(list_btn,LV_PCT(100),LV_PCT(10));
    lv_obj_set_style_border_side(list_btn, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_border_width(list_btn, 2, 0);
    lv_obj_set_style_border_color(list_btn, lv_palette_lighten(LV_PALETTE_BLUE, 1), 0);
    lv_obj_set_style_border_opa(list_btn, LV_OPA_0, 0);
    lv_obj_set_style_border_opa(list_btn, LV_OPA_100, LV_STATE_CHECKED);
    lv_obj_set_style_radius(list_btn, 7, 0);
    lv_obj_set_style_bg_opa(list_btn, LV_OPA_0, 0);
    if(WIFI_SUB_LIST_HOR_PAD>=0){
        lv_obj_set_style_pad_hor(list_btn, WIFI_SUB_LIST_HOR_PAD, 0);
    }
    lv_obj_set_style_text_color(list_btn, lv_color_white(), 0);
    lv_obj_add_event_cb(list_btn, list_sub_wifi_btn_event_handle, LV_EVENT_ALL, NULL);

    lv_obj_t *obj = lv_img_create(list_btn);
    //lv_obj_set_flex_grow(obj, WIFI_SUB_LIST_FLEX_GROUP0);
    lv_img_set_src(obj, icon);

    obj = lv_label_create(list_btn);
    lv_obj_set_style_text_font(obj, &WIFI_LIST_FONT, 0);
    lv_label_set_text(obj, str1);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_CLIP);
    // lv_obj_add_event_cb(obj,list_sub_wifi_btn_1_event_handle, LV_EVENT_ALL, 0);
    lv_obj_set_flex_grow(obj, WIFI_SUB_LIST_FLEX_GROUP1);

    obj = lv_obj_create(list_btn);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_flex_grow(obj, WIFI_SUB_LIST_FLEX_GROUP2);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_size(obj, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(obj, 0, 0);
    if(str2<0){
        lv_obj_t *img = lv_img_create(obj);
        lv_obj_center(img);
        lv_img_set_src(img, &pwd_icon);
    }else{
        lv_obj_t *label = lv_label_create(obj);
        lv_obj_center(label);
        lv_obj_set_style_bg_color(label, lv_color_make(23,54,112), 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        //lv_label_set_text(label, str2);
        //language_choose_add_label1(label, str2);
        set_label_text2(label, str2, FONT_NORMAL);
        //lv_obj_set_style_text_font(label, osd_font_get(FONT_MID), 0);
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
    }


    obj = lv_img_create(list_btn);
    lv_img_set_src(obj, &prompt_icon);
    lv_obj_set_flex_grow(obj, WIFI_SUB_LIST_FLEX_GROUP3);
    //lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(obj, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(obj, lv_palette_main(LV_PALETTE_BLUE), LV_STATE_FOCUSED);
    lv_group_add_obj(lv_group_get_default(), obj);

    lv_obj_add_event_cb(obj, list_sub_wifi_btn_3_event_handle, LV_EVENT_ALL, 0);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_pad_right(obj, 0, 0);

    return list_btn;
}

static lv_obj_t* create_list_sub_wifi_btn_obj(lv_obj_t *parent, void *icon, char* str1){
    return create_list_sub_wifi_btn_obj0(parent, icon, str1, -1);
}

static void list_sub_wifi_btn_event_handle(lv_event_t* e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            uint16_t index = lv_obj_get_index(obj);
            uint16_t saved_i = lv_obj_get_index(wifi_nearby_obj);
            lv_obj_t* parent_obj = lv_obj_get_parent(obj);
            lv_obj_clear_state(lv_obj_get_child(parent_obj, cur_wifi_id), LV_STATE_CHECKED);
            cur_wifi_id = index;            
            lv_group_focus_obj(wifi_lists);
            lv_obj_add_state(obj, LV_STATE_CHECKED);

            _wifi_list_event_handler_process(e);

        }
    }
}

static void list_sub_wifi_btn_1_event_handle(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    int i = (int) lv_event_get_param(e);

    if (code == LV_EVENT_REFRESH) {
        // if (i) {
        //     lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);
        // } else {
        //     lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
        // }
    }
}

static int wifi_update_connected_info(wifi_connected_info_t *info)
{
    hccast_wifi_signal_poll_result_t wifi_signal_info;
    hccast_wifi_mgr_get_signal_poll(&wifi_signal_info);

#ifdef __linux__
    // 2 * (dBm + 100)
    info->quality = wifi_signal_info.rssi > -50 ? 100 : 2 * (wifi_signal_info.rssi + 100);
#else
    if (wifi_signal_info.rssi >= 0)
    {
        info->quality = wifi_signal_info.rssi > 50 ? 100 : 2 * wifi_signal_info.rssi;
    }
    else
    {
        info->quality = wifi_signal_info.rssi > -50 ? 100 : 2 * (wifi_signal_info.rssi + 100);
    }
#endif

    if (wifi_signal_info.frequency > 0 && wifi_signal_info.frequency <= 2484)  // 2.4G
    {
        snprintf(info->freq, sizeof(info->freq), "%s", "2.4 GHz");
    }
    else if (wifi_signal_info.frequency >= 4915 && wifi_signal_info.frequency <= 5825) // 5G
    {
        snprintf(info->freq, sizeof(info->freq), "%s", "5 GHz");
    }
    else
    {
        snprintf(info->freq, sizeof(info->freq), "%s", "2.4 GHz");
    }

    snprintf(info->encryptmode, sizeof(info->encryptmode), "%s", wifi_get_encryMode_str(cur_conne.encryptMode));
}

static void list_sub_wifi_btn_3_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC || key == LV_KEY_LEFT){
            lv_group_focus_obj(obj->parent->parent);
        } else if(key == LV_KEY_ENTER || key == LV_KEY_RIGHT){

        }
    }else if(code == LV_EVENT_CLICKED){
        if(cur_wifi_id==0){
            wifi_update_connected_info(&connected_ap_info);
            char mac[6] = {0};
            if(!api_get_mac_addr(mac)){
                char buffer[19] = {0};
                sprintf(buffer, "%02x:%02x:%02x:%02x:%02x:%02x", (unsigned char)mac[0], (unsigned char)mac[1],(unsigned char)mac[2],(unsigned char)mac[3],
                (unsigned char)mac[4],(unsigned char)mac[5]);
                create_conn_ip_msg_widget(lv_label_get_text(lv_obj_get_child(obj->parent, 1)), "DHCP", udhcp_result.ip, connected_ap_info.freq, \
                                    connected_ap_info.encryptmode, buffer);

            }else{
                create_conn_ip_msg_widget(lv_label_get_text(lv_obj_get_child(obj->parent, 1)), "DHCP", udhcp_result.ip, connected_ap_info.freq, \
                                    connected_ap_info.encryptmode, "ff:ff:ff:ff:ff:ff");
            }

        }
    }
}
static void _new_pwd_btns_event_hander_process(lv_event_t* e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_btnmatrix_t *btnms = (lv_btnmatrix_t*)obj;
    if(btnms->btn_id_sel == 0 || btnms->btn_id_sel == 1){    
        if(btnms->btn_id_sel == 1){
            if(!kb_enter_btn_run_cb0()){

            }else{
                return;
            }
        }else if(btnms->btn_id_sel == 0){
            next_wifi_connect_id = -1;
        }
        slave_scr_clear();
    }
}
void new_pwd_btns_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_btnmatrix_t *btnms = (lv_btnmatrix_t*)obj;
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t* dsc = lv_event_get_draw_part_dsc(e);

        dsc->rect_dsc->border_side = LV_BORDER_SIDE_TOP;
        dsc->rect_dsc->border_width = 1;
        dsc->rect_dsc->outline_width = 0;
    }else if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
         if(key == LV_KEY_RIGHT || key == LV_KEY_LEFT){
            lv_btnmatrix_set_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
        } else if(key == LV_KEY_ENTER){
            _new_pwd_btns_event_hander_process(e);
        }else if(key == LV_KEY_UP){
            lv_btnmatrix_clear_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
            lv_group_focus_prev(lv_group_get_default());
        }else if(key == LV_KEY_ESC){
            next_wifi_connect_id = -1;
            slave_scr_clear();
        }
    }else if(code == LV_EVENT_FOCUSED && indev_type == LV_INDEV_TYPE_KEYPAD){
        btnms->btn_id_sel = 1;
        lv_btnmatrix_set_btn_ctrl(obj, 1, LV_BTNMATRIX_CTRL_CHECKED);
    }
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            lv_btnmatrix_set_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
            _new_pwd_btns_event_hander_process(e);            
        }
    }
}

static void _btns_event_hander_process(lv_event_t* e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_btnmatrix_t *btnms = (lv_btnmatrix_t*)obj;

    if(btnms->btn_id_sel == 0 || btnms->btn_id_sel == 1){    
        if(btnms->btn_id_sel == 1){
            if(strlen(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6)))==0){
                if(!lv_obj_is_valid(msg_box)){
                    msg_box=create_message_box((char *)api_rsc_string_get(STR_WIFI_PWD_NULL));
                }
                return;
            } else if (strlen(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6))) < APP_WIFI_PWD_MIN_LEN \
                        || strlen(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6))) > APP_WIFI_PWD_MAX_LEN) {
                if(!lv_obj_is_valid(msg_box)) {
                    msg_box=create_message_box((char *)api_rsc_string_get(STR_ENTER_WORD));
                }
                return;
            }
            
            wifi_connect(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 0)), lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6)));
        }    
        slave_scr_clear();
    }
}
void btns_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_btnmatrix_t *btnms = (lv_btnmatrix_t*)obj;
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
   if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t* dsc = lv_event_get_draw_part_dsc(e);

        dsc->rect_dsc->border_side = LV_BORDER_SIDE_TOP;
        dsc->rect_dsc->border_width = 1;
        dsc->rect_dsc->outline_width = 0;

    } else if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_RIGHT || key == LV_KEY_LEFT){
            lv_btnmatrix_set_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
        } else if(key == LV_KEY_ENTER){
            _btns_event_hander_process(e);
        } else if(key == LV_KEY_UP){
            lv_btnmatrix_clear_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 7));
        }else if(key == LV_KEY_DOWN){
            // lv_btnmatrix_clear_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
            // lv_group_focus_obj(kb);
        }else if(key == LV_KEY_ESC){
            slave_scr_clear();
        }
    } else if(code == LV_EVENT_FOCUSED && indev_type == LV_INDEV_TYPE_KEYPAD){
        btnms->btn_id_sel = 1;
        lv_btnmatrix_set_btn_ctrl(obj, 1, LV_BTNMATRIX_CTRL_CHECKED);
    } 
    
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            lv_btnmatrix_set_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
            _btns_event_hander_process(e);
        }
    }
}

static void _checkout_event_hander_process(lv_event_t* e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    lv_obj_t *ta = (lv_obj_t*)lv_event_get_user_data(e);
    lv_obj_t *co = lv_obj_get_child(obj, 0);

    if (lv_obj_has_state(co, LV_STATE_CHECKED))
    {
        lv_obj_clear_state(co, LV_STATE_CHECKED);
        lv_textarea_set_password_mode(ta, true);
    }
    else
    {
        lv_obj_add_state(co, LV_STATE_CHECKED);
        lv_textarea_set_password_mode(ta, false);
    }
}

static void checkout_event_handle(lv_event_t*e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_obj_t *ta = (lv_obj_t*)lv_event_get_user_data(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if (code == LV_EVENT_KEY)
    {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if (key == LV_KEY_UP)
        {
            lv_group_focus_prev(lv_group_get_default());
        }
        else if (key == LV_KEY_DOWN)
        {
            lv_group_focus_next(lv_group_get_default());
        }
        else if (key == LV_KEY_ENTER)
        {
            _checkout_event_hander_process(e);
        }
        else if (key == LV_KEY_ESC)
        {
            next_wifi_connect_id = -1;
            slave_scr_clear();
        }
    }
    else if (code == LV_EVENT_FOCUSED)
    {
        lv_obj_set_style_border_width(lv_obj_get_child(obj, 0), 1, 0);
        lv_obj_set_style_border_color(lv_obj_get_child(obj, 0), lv_palette_main(LV_PALETTE_BLUE), 0);
    }
    else if (code == LV_EVENT_DEFOCUSED && lv_obj_is_valid(lv_obj_get_child(obj, 0)))
    {
        lv_obj_set_style_border_width(lv_obj_get_child(obj, 0), 0, 0);
    }

    if (indev_type == LV_INDEV_TYPE_POINTER)
    {
        if (code == LV_EVENT_CLICKED)
        {
            _checkout_event_hander_process(e);   
        }
    }
}

static void checkout_draw_event_handle(lv_event_t*e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_obj_t *ta = (lv_obj_t*)lv_event_get_user_data(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if (code == LV_EVENT_DRAW_PART_BEGIN)
    {
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        if (dsc->type == LV_CHECKBOX_DRAW_PART_BOX && lv_group_get_focused(default_g) == lv_obj_get_parent(obj))
        {
            dsc->rect_dsc->bg_opa = LV_OPA_10;
        }
    }
    if (indev_type == LV_INDEV_TYPE_POINTER)
    {
        if(lv_obj_is_valid(obj) && lv_obj_is_valid(ta)){
            if (lv_obj_has_state(obj, LV_STATE_CHECKED))
            {
                lv_obj_clear_state(obj, LV_STATE_CHECKED);
                lv_textarea_set_password_mode(ta, true);
            }
            else
            {
                lv_obj_add_state(obj, LV_STATE_CHECKED);
                lv_textarea_set_password_mode(ta, false);
            }
        }


    }
}

static void wifi_conne_kb_event_handle_(lv_event_t* e, run_cb cb){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_obj_t *obj1 = (lv_obj_t*)lv_event_get_user_data(e);
    static uint sel_id = 0;
    if(code == LV_EVENT_KEY) {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            /*  should delete the object before deleting the focus group
                Otherwise, objects that have already been deleted 
                also process LV_EVENT_CANCEL events that cause a crash  */
            lv_obj_del(kb);
            kb=NULL;
            kb_g_onoff(false);
            wifi_widget_x = lv_obj_get_x(wifi_conn_widget);
            wifi_widget_y = lv_obj_get_y(wifi_conn_widget);
            lv_obj_center(wifi_conn_widget);
        }else if(key == LV_KEY_ENTER){
            const char * txt = lv_btnmatrix_get_btn_text(obj, lv_btnmatrix_get_selected_btn(obj));
            if (strcmp(txt, LV_SYMBOL_OK) == 0){      
                if(cb()){
                    return;
                }
                slave_scr_clear();
            }
        }else if (key == LV_KEY_UP) {
            lv_btnmatrix_t *btnm = &((lv_keyboard_t*)obj)->btnm;
            app_log(LL_DEBUG, "btn y1: %d", btnm->button_areas[btnm->btn_id_sel].y1);
            if(btnm->button_areas[sel_id].y1 == btnm->button_areas[0].y1){              
                lv_obj_del(kb);
                kb=NULL;
                kb_g_onoff(false);
                wifi_widget_x = lv_obj_get_x(wifi_conn_widget);
                wifi_widget_y = lv_obj_get_y(wifi_conn_widget);
                lv_obj_center(wifi_conn_widget);
                lv_group_focus_obj(obj1);
            }
         }
         sel_id = ((lv_keyboard_t*)obj)->btnm.btn_id_sel;
    }else if(code == LV_EVENT_FOCUSED){
        ((lv_textarea_t*)((lv_keyboard_t*)obj)->ta)->cursor.show=1;
    }
}

static bool kb_enter_btn_run_cb0(){
    if(strlen(lv_textarea_get_text(lv_obj_get_child(lv_obj_get_child(wifi_conn_widget, 0), 1)))==0){
        if(!lv_obj_is_valid(msg_box)){
            msg_box=create_message_box((char *)api_rsc_string_get(STR_WIFI_PWD_NULL));
        }
        return true;
    } else if (strlen(lv_textarea_get_text(lv_obj_get_child(lv_obj_get_child(wifi_conn_widget, 0), 1))) < APP_WIFI_PWD_MIN_LEN \
                || strlen(lv_textarea_get_text(lv_obj_get_child(lv_obj_get_child(wifi_conn_widget, 0), 1))) > APP_WIFI_PWD_MAX_LEN) {
        if(!lv_obj_is_valid(msg_box)) {
            msg_box=create_message_box((char *)api_rsc_string_get(STR_ENTER_WORD));
        }
        return true;
    }
    hccast_wifi_ap_info_t *info_p = NULL;
    if (next_wifi_connect_id == -1) {
        next_wifi_connect_id = cur_wifi_id;
    }
    info_p = sysdata_get_wifi_info(get_list_sub_wifi_ssid(next_wifi_connect_id));
    if(info_p){
        strcpy(info_p->pwd, lv_textarea_get_text(lv_obj_get_child(lv_obj_get_child(wifi_conn_widget, 0), 1)));
    }
    set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(next_wifi_connect_id), 0), STR_WIFI_CONNING, FONT_NORMAL);
    if (wifi_connect_timeout(info_p, APP_WIFI_CONNECTING_MAX_TIMEOUT)) {
        app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
    }

    return false;
}

static void wifi_new_pwd_conne_kb_event_handle(lv_event_t *e){
    wifi_conne_kb_event_handle_(e, kb_enter_btn_run_cb0);
}

static bool kb_enter_btn_run_cb1(){
    if(strlen(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6)))==0){
        if(!lv_obj_is_valid(msg_box)){
            msg_box=create_message_box((char *)api_rsc_string_get(STR_WIFI_PWD_NULL));
        }
        return true;
    } else if(strlen(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6))) < APP_WIFI_PWD_MIN_LEN \
                || strlen(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6))) > APP_WIFI_PWD_MAX_LEN){
        if(!lv_obj_is_valid(msg_box)){
            msg_box=create_message_box((char *)api_rsc_string_get(STR_ENTER_WORD));
        }
        return true;
    }
    wifi_connect(lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 0)), lv_textarea_get_text(lv_obj_get_child(wifi_conn_widget, 6)));

    return false;
}
static void wifi_conne_kb_event_handle(lv_event_t* e){
    wifi_conne_kb_event_handle_(e, kb_enter_btn_run_cb1);
}

static void focus_kb_timer_handle(lv_timer_t *t){//延时聚焦kb
    lv_obj_t *obj = (lv_obj_t*)t->user_data;
    lv_group_focus_obj(obj);
}

static void pwd_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_UP) {
           // lv_group_focus_obj(lv_obj_get_child(obj->parent, 0));
        }else if(key == LV_KEY_DOWN){
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 7));
        } else if(key == LV_KEY_ENTER){
            if(kb != NULL){
                lv_group_focus_obj(kb);
                return;
            }
            lv_obj_align(wifi_conn_widget,LV_ALIGN_TOP_LEFT, wifi_widget_x, wifi_widget_y);
            kb = create_keypad_widget(lv_obj_get_child(obj->parent, 8), wifi_conne_kb_event_handle,0);
            lv_keyboard_set_textarea(kb, obj);
        }else if(key == LV_KEY_ESC){
            slave_scr_clear();
        }

    }else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        
        if(dsc && lv_group_get_focused(default_g) == obj){
            dsc->rect_dsc->bg_opa = LV_OPA_10;
            dsc->rect_dsc->outline_width = 0;
        }

    }
}

static void new_pwd_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_textarea_t * ta = (lv_textarea_t *)obj;
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_UP) {

        }else if(key == LV_KEY_DOWN){
            lv_group_focus_obj(lv_obj_get_child(obj->parent->parent, 1));
        }else if(key == LV_KEY_ENTER){
            if(kb != NULL){
                lv_group_focus_obj(kb);
                return;
            }
            lv_obj_align(wifi_conn_widget, LV_ALIGN_TOP_LEFT, wifi_widget_x, wifi_widget_y);
            kb = create_keypad_widget(lv_obj_get_child(obj->parent->parent, 2), wifi_new_pwd_conne_kb_event_handle,0);
            lv_keyboard_set_textarea(kb, obj);
        }else if(key == LV_KEY_ESC){
            next_wifi_connect_id = -1;
            slave_scr_clear();
        }

    }else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);

        if(dsc && lv_group_get_focused(default_g) == obj){
            dsc->rect_dsc->bg_opa = LV_OPA_10;
            dsc->rect_dsc->outline_width = 0;
        }
    }
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            if(kb != NULL){
                lv_group_focus_obj(kb);
                return;
            }
            lv_obj_align(wifi_conn_widget, LV_ALIGN_TOP_LEFT, wifi_widget_x, wifi_widget_y);
            kb = create_keypad_widget(lv_obj_get_child(obj->parent->parent, 2), wifi_new_pwd_conne_kb_event_handle,0);
            lv_keyboard_set_textarea(kb, obj);        
        }
    }
}

static void ssid_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    if(code == LV_EVENT_KEY) {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if (key == LV_KEY_DOWN) {
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 6));
        }
    }else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        
        if(dsc && lv_group_get_focused(default_g) == obj){
            dsc->rect_dsc->bg_opa = LV_OPA_10;
              
        }
    }
}

static void _ip_msg_btn_event_handler_process(lv_event_t * e)
{
    bool is_delete = (bool)lv_event_get_user_data(e);
    if(cur_conne_p){
        hccast_wifi_mgr_disconnect();
        int index=sysdata_get_wifi_index_by_ssid(get_list_sub_wifi_ssid(0));
        if(is_delete){
            if(index>=0){
                sysdata_wifi_ap_delete(index);
                projector_sys_param_save();
                lv_obj_del(lv_obj_get_child(wifi_lists, 0));
                cur_wifi_id = -1;
                cur_conne_p = NULL;
            }
        }else{
            if(index>=0){
                sysdata_wifi_ap_set_nonauto(index);
                projector_sys_param_save();
            }
        }
        //lv_group_focus_obj(wifi_lists);  
        slave_scr_clear();
    }
}

static void ip_msg_btn_event_handle1(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    bool is_delete = (bool)lv_event_get_user_data(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ENTER){
            _ip_msg_btn_event_handler_process(e);
        }else if (key == LV_KEY_ESC){
            slave_scr_clear();
            lv_group_focus_obj(wifi_lists);
        }else if(key == LV_KEY_LEFT || key == LV_KEY_RIGHT){
            if(lv_obj_get_index(obj) == 0){
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 1));
            }else if(lv_obj_get_index(obj) == 1){
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 0));
            }
        }
    }
    
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED ){
            _ip_msg_btn_event_handler_process(e);
        }
    }
}


//tranfer encry mode by the dropdown encry list.
static int wifi_encryMode_transfer(int index)
{
    int encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NONE;

    switch (index)
    {
    case 0:
        encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NONE;
        break;
    case 1:
        encryptMode = HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP;
        break;
    case 2:
        encryptMode = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES;
        break;
    case 3:
        encryptMode = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE;
        break;

    }
    return encryptMode;
}

static void wifi_disconnect_event_handle(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *target = lv_event_get_current_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if (code == LV_EVENT_KEY)
    {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if (key == LV_KEY_ENTER)
        {
            if (lv_msgbox_get_active_btn(target) == 0)
            {
                app_log(LL_NOTICE, "msgbox wifi disconnect by user\n");
                if (wifi_is_conning || is_reconn)
                {
                    hccast_wifi_mgr_op_abort();
                    app_wifi_enable_ip_get(0);
                    is_reconn = false;
                    wifi_is_conning = false;
                    cur_wifi_conning_id = -1;
                    conn_type = WIFI_CONN_NORMAL;
                }

                lv_group_focus_obj(wifi_add);
                lv_obj_del(target);
                disconnect_box = NULL;
            }
        }
    }

    if (indev_type == LV_INDEV_TYPE_POINTER)
    {
        if (code == LV_EVENT_CLICKED)
        {
            app_log(LL_NOTICE, "msgbox wifi disconnect by user\n");
            if (wifi_is_conning || is_reconn)
            {
                hccast_wifi_mgr_op_abort();
                app_wifi_enable_ip_get(0);
                is_reconn = false;
                wifi_is_conning = false;
                cur_wifi_conning_id = -1;
                conn_type = WIFI_CONN_NORMAL;
            }

            lv_group_focus_obj(wifi_add);
            lv_obj_del(target);
            disconnect_box = NULL;
        }
    }
}

static int wifi_add_hidden_net_sure(void)
{
    char *pwd_text = lv_textarea_get_text(lv_obj_get_child(wifi_add_hidden_net_widget, 2));
    char *ssid_text = lv_textarea_get_text(lv_obj_get_child(wifi_add_hidden_net_widget, 1));
    int encrypt_mode = (int)lv_dropdown_get_selected(lv_obj_get_child(lv_obj_get_child(wifi_add_hidden_net_widget, 3), 0));

    if (strlen(ssid_text) == 0)
    {
        create_message_box(api_rsc_string_get(STR_WIFI_SSID_NULL));
        return -1;
    }
    if(strcmp(app_get_connecting_ssid(), ssid_text) == 0)
    {
        create_message_box(api_rsc_string_get(STR_BT_CONN));
        return -1;
    }

    if (strlen(pwd_text) == 0)
    {
        if (encrypt_mode > 0)
        {
            create_message_box(api_rsc_string_get(STR_WIFI_PWD_NULL));
            return -1;
        }
    }
    else if (strlen(pwd_text) > WIFI_MAX_SSID_LEN || strlen(pwd_text) < 8)
    {
        create_message_box(api_rsc_string_get(STR_ENTER_WORD));
        return -1;
    }

    strcpy(hidden_ap_info.ssid, ssid_text);
    strcpy(hidden_ap_info.pwd, pwd_text);
    hidden_ap_info.encryptMode = wifi_encryMode_transfer(encrypt_mode);
    hidden_ap_info.keyIdx = 1;
    hidden_ap_info.special_ap = 1;
    hidden_ap_info.quality = 75;
    conn_type = WIFI_CONN_HIDDEN;
    if (wifi_connect_timeout(&hidden_ap_info, APP_WIFI_CONNECTING_MAX_TIMEOUT)) 
    {
        app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
        return -1;
    }

    return 0;
}

static void wifi_add_hidden_net_kb_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_obj_t *obj1 = (lv_obj_t*)lv_event_get_user_data(e);

    static uint sel_id = 0;
    if(code == LV_EVENT_KEY) {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            /*  should delete the object before deleting the focus group
                Otherwise, objects that have already been deleted 
                also process LV_EVENT_CANCEL events that cause a crash  */
            lv_obj_del(kb);
            kb=NULL;
            kb_g_onoff(false);
            wifi_widget_x = lv_obj_get_x(wifi_add_hidden_net_widget);
            wifi_widget_y = lv_obj_get_y(wifi_add_hidden_net_widget);
            lv_obj_center(wifi_add_hidden_net_widget);
            // wifi_add_hidden_net_widget = NULL;
        }else if(key == LV_KEY_ENTER){
            const char * txt = lv_btnmatrix_get_btn_text(obj, lv_btnmatrix_get_selected_btn(obj));
            if(strlen(lv_textarea_get_text(((lv_keyboard_t*)obj)->ta))==((lv_textarea_t*)(((lv_keyboard_t*)obj)->ta))->max_length){
                create_message_box(api_rsc_string_get(STR_ENTER_WORD));
            }
            if (strcmp(txt, LV_SYMBOL_OK) == 0) {
                if (wifi_add_hidden_net_sure() != 0) {
                    return;
                }
                slave_scr_clear();
                disconnect_box = create_message_box2(
                    api_rsc_string_get(STR_WIFI_CONNECTING),
                    hidden_ap_info.ssid,
                    api_rsc_string_get(STR_BT_MAKE_DISCONN),
                    NULL,
                    wifi_disconnect_event_handle,
                    WIFI_DISCONNECT_MSG_BOX_W,
                    WIFI_DISCONNECT_MSG_BOX_H
                );
            }

        }else if (key == LV_KEY_UP) {
            lv_btnmatrix_t *btnm = &((lv_keyboard_t*)obj)->btnm;
            if(btnm->button_areas[sel_id].y1 == btnm->button_areas[0].y1){
                lv_obj_del(kb);
                kb=NULL;
                kb_g_onoff(false);
                wifi_widget_x = lv_obj_get_x(wifi_add_hidden_net_widget);
                wifi_widget_y = lv_obj_get_y(wifi_add_hidden_net_widget);
                lv_obj_center(wifi_add_hidden_net_widget);
                lv_group_focus_obj(obj1);//上方的取消和连接按钮矩阵
            }
        }
        sel_id = ((lv_keyboard_t*)obj)->btnm.btn_id_sel;
    }
}

static void wifi_add_hidden_net_name_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_DOWN){
            if ((int)lv_dropdown_get_selected(lv_obj_get_child(lv_obj_get_child(obj->parent, 3), 0)) == 0) { // NONE
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 3));
            } else {
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 2));
            }
        }else if(key == LV_KEY_ESC){
            slave_scr_clear();
        }else if(key == LV_KEY_ENTER){
            if (kb){
                lv_group_focus_obj(kb);
            }
            lv_obj_align(wifi_add_hidden_net_widget, LV_ALIGN_TOP_LEFT, wifi_widget_x, wifi_widget_y);
            kb = create_keypad_widget(lv_obj_get_child(wifi_add_hidden_net_widget, 4), wifi_add_hidden_net_kb_event_handle,0);
            lv_keyboard_set_textarea(kb, obj);
        }
    }else if (code == LV_EVENT_FOCUSED){
        //wifi_add_hidden_net_widget->user_data = obj;
        
    }else if(code == LV_EVENT_DRAW_PART_BEGIN){
        //if(lv_group_get_focused(lv_group_get_default()) == obj){
            lv_obj_draw_part_dsc_t* dsc = lv_event_get_draw_part_dsc(e);
            if(dsc && lv_group_get_focused(default_g) == obj){
                dsc->rect_dsc->bg_opa = LV_OPA_10;
                dsc->rect_dsc->outline_width = 0;
            }
            
    }
    if (indev_type == LV_INDEV_TYPE_POINTER){
        if (code == LV_EVENT_CLICKED)
        {
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 1));
            lv_keyboard_set_textarea(kb, obj);
        }
    }
    
}

static void wifi_add_hidden_net_pwd_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_DOWN){
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 3));
        }else if(key == LV_KEY_UP){
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 1));
        }else if(key == LV_KEY_ESC){
            slave_scr_clear();
        }else if(key == LV_KEY_ENTER){
            if (kb){
                lv_group_focus_obj(kb);
            }
            lv_obj_align(wifi_add_hidden_net_widget, LV_ALIGN_TOP_LEFT, wifi_widget_x, wifi_widget_y);
            kb = create_keypad_widget(lv_obj_get_child(wifi_add_hidden_net_widget, 4), wifi_add_hidden_net_kb_event_handle,0);
            lv_keyboard_set_textarea(kb, obj);
        }
    }else if (code == LV_EVENT_FOCUSED){
         //wifi_add_hidden_net_widget->user_data = obj;
         //lv_keyboard_set_textarea(kb, obj);
    }else if(code == LV_EVENT_DRAW_PART_BEGIN){
       // if(lv_group_get_focused(lv_group_get_default()) == obj){
            lv_obj_draw_part_dsc_t* dsc = lv_event_get_draw_part_dsc(e);
            //dsc->rect_dsc->outline_color = lv_color_make(255,255,0);  
            if(dsc && lv_group_get_focused(default_g) == obj){
                dsc->rect_dsc->bg_opa = LV_OPA_10;
                dsc->rect_dsc->outline_width = 0;
            }         
            

    }else if(code == LV_EVENT_VALUE_CHANGED){
       
    }
    if (indev_type == LV_INDEV_TYPE_POINTER){
        if (code == LV_EVENT_CLICKED){
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 2));
            lv_keyboard_set_textarea(kb, obj);
        }
        
    }
}

static void wifi_add_hidden_net_security_event_handle(lv_event_t *e){//安全协议
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* obj = lv_event_get_target(e);
    lv_obj_t *drop_obj = lv_obj_get_child(obj, 0);
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        static char parem;
        if(key == LV_KEY_DOWN){
            if(lv_dropdown_is_open(drop_obj)){
                parem = LV_KEY_DOWN;
                lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
            }else{
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 4)); 
            }
        }else if(key == LV_KEY_UP){
            if (lv_dropdown_is_open(drop_obj)) {
                parem = LV_KEY_UP;
                lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
            } else if ((int)lv_dropdown_get_selected(lv_obj_get_child(lv_obj_get_child(obj->parent, 3), 0)) == 0) { // NONE
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 1));
            } else {
                lv_group_focus_obj(lv_obj_get_child(obj->parent, 2));
            }
        }else if(key == LV_KEY_ENTER){
            if(lv_dropdown_is_open(drop_obj)){
                parem = LV_KEY_ENTER;
                lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
            }else{
                lv_dropdown_open(drop_obj);
            }
        }else if(key == LV_KEY_ESC){
            if(lv_dropdown_is_open(drop_obj)){
                parem = LV_KEY_ESC;
                lv_event_send(drop_obj, LV_EVENT_KEY, &parem);
            }else{
                slave_scr_clear();
            }
        }
    }else if (code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        if(dsc && lv_group_get_focused(wifi_g) == obj){
            dsc->rect_dsc->bg_opa = LV_OPA_10;
        }

    }
}

static void wifi_add_hidden_net_btnm_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* obj = lv_event_get_target(e);
    lv_btnmatrix_t *btnm = (lv_btnmatrix_t*)obj;

    if(code == LV_EVENT_CLICKED){
        if(btnm->btn_id_sel == 0){
            lv_obj_set_style_bg_opa(lv_layer_top(), LV_OPA_0, 0);
            /* debug here do nothing ,not */
            slave_scr_clear();
        }else if(btnm->btn_id_sel == 1){
            if (wifi_add_hidden_net_sure() != 0) {
                return;
            }
            slave_scr_clear();
            disconnect_box = create_message_box2(
                api_rsc_string_get(STR_WIFI_CONNECTING),
                hidden_ap_info.ssid,
                api_rsc_string_get(STR_BT_MAKE_DISCONN),
                NULL,
                wifi_disconnect_event_handle,
                WIFI_DISCONNECT_MSG_BOX_W,
                WIFI_DISCONNECT_MSG_BOX_H
            );
        }
    }else if(code == LV_EVENT_FOCUSED){
        btnm->btn_id_sel = 1;
        lv_btnmatrix_set_btn_ctrl(obj, 1, LV_BTNMATRIX_CTRL_CHECKED);
        //wifi_add_hidden_net_widget->user_data = obj;
    }else if(code == LV_EVENT_DEFOCUSED){
        //lv_btnmatrix_clear_btn_ctrl(obj, btnm->btn_id_sel, LV_BTNMATRIX_CTRL_CHECKED);//有bug
    }else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t* dsc = lv_event_get_draw_part_dsc(e);

        dsc->rect_dsc->border_side = LV_BORDER_SIDE_TOP;
        dsc->rect_dsc->border_width = 0;
        dsc->rect_dsc->outline_width = 0;
    }else if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_LEFT || key == LV_KEY_RIGHT){
            lv_btnmatrix_set_btn_ctrl(obj, lv_btnmatrix_get_selected_btn(obj), LV_BTNMATRIX_CTRL_CHECKED);
        }else if(key == LV_KEY_UP){
            lv_btnmatrix_clear_btn_ctrl(obj, btnm->btn_id_sel, LV_BTNMATRIX_CTRL_CHECKED);
            lv_group_focus_obj(lv_obj_get_child(obj->parent, 3));
        }else if(key == LV_KEY_DOWN){
            if(kb){
                lv_btnmatrix_clear_btn_ctrl(obj, btnm->btn_id_sel, LV_BTNMATRIX_CTRL_CHECKED);
                lv_group_focus_obj(kb);
            }
        }else if(key == LV_KEY_ESC){
            slave_scr_clear();
        }
    }
}

static void create_conn_ip_msg_widget(char* ssid, char* net_mode, char* ip_addr, char *freq, char *encryptmode, char *mac) //wifi 信息ui
{
    lv_obj_t *obj = create_ip_msg_widget(ssid, net_mode, ip_addr, freq, encryptmode, mac);

    lv_obj_t *btn = lv_btn_create(lv_obj_get_child(obj, 2));
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, api_rsc_string_get(STR_BT_MAKE_DISCONN));
    lv_obj_set_style_text_font(label, osd_font_get(FONT_MID),0);
    lv_obj_add_event_cb(btn, ip_msg_btn_event_handle1, LV_EVENT_ALL, (void*)false);
    lv_obj_set_style_radius(btn, 0, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_0, 0);
    lv_obj_set_style_shadow_ofs_y(btn, 0, 0);
    lv_obj_set_style_shadow_spread(btn, 1, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_100, LV_STATE_FOCUSED);
    lv_group_focus_obj(btn);

    btn = lv_btn_create(lv_obj_get_child(obj, 2));
    label = lv_label_create(btn);
    lv_label_set_text(label, api_rsc_string_get(STR_BT_DELETE));
    lv_obj_set_style_text_font(label, osd_font_get(FONT_MID),0);
    lv_obj_add_event_cb(btn, ip_msg_btn_event_handle1, LV_EVENT_ALL, (void*)true);
    lv_obj_set_style_radius(btn, 0, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_0, 0);
    lv_obj_set_style_shadow_ofs_y(btn, 0, 0);
    lv_obj_set_style_shadow_spread(btn, 1, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_100, LV_STATE_FOCUSED);
}

static lv_obj_t* create_ip_msg_widget(char* ssid, char* net_mode, char* ip_addr, char *freq, char *encryptmode, char *mac) //wifi 信息ui
{
    slave_mask = lv_obj_create(lv_layer_top());
    lv_obj_set_style_radius(slave_mask, 0, 0);
    lv_obj_set_size(slave_mask, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(slave_mask, LV_OPA_50, 0);
    show_ip_widget = lv_obj_create(slave_mask);

    lv_obj_center(show_ip_widget);
    lv_obj_set_size(show_ip_widget,LV_PCT(WIFI_IP_MSG_WIDGET_WIDTH_PCT),LV_PCT(WIFI_IP_MSG_WIDGET_HEIGHT_PCT));
    lv_obj_set_style_pad_gap(show_ip_widget, 0, 0);
    lv_obj_set_style_pad_hor(show_ip_widget, 0, 0);
    lv_obj_set_style_pad_ver(show_ip_widget, 0, 0);
    lv_obj_set_scrollbar_mode(show_ip_widget, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_color(show_ip_widget, lv_color_make(81, 100, 117), 0);
    lv_obj_set_style_text_color(show_ip_widget, lv_color_white(), 0);

    lv_obj_t *obj = lv_label_create(show_ip_widget);
    lv_obj_set_size(obj,LV_PCT(100),LV_PCT(14));
    lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(obj,10, 0);
    lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, 0);
    lv_label_set_text(obj, ssid);
    lv_obj_set_style_text_font(obj, &WIFI_LIST_FONT, 0);


    lv_obj_t *list = create_list_obj1(show_ip_widget, 100, 70);
    if(WIFI_IP_MSG_PAD_HOR>=0){
        lv_obj_set_style_pad_hor(list, WIFI_IP_MSG_PAD_HOR, 0);
    }
    lv_obj_add_event_cb(list, ip_msg_event_handle, LV_EVENT_ALL, 0);

    lv_obj_align_to(list, obj, LV_ALIGN_OUT_BOTTOM_MID, 0, 0);
    create_list_sub_wifi_ip_msg_btn_obj(list, STR_WIFI_NET_MODE, false, net_mode, false, false);
    create_list_sub_wifi_ip_msg_btn_obj(list, STR_WIFI_IP_ADDR, false, ip_addr, false, true);
    create_list_sub_wifi_ip_msg_btn_obj(list, STR_FREQUENCY, false, freq, false, true);
    create_list_sub_wifi_ip_msg_btn_obj(list, STR_ENCRYPTION_TYPE, false, encryptmode, false, true);
    create_list_sub_wifi_ip_msg_btn_obj(list, STR_WIFI_MAC, false, mac, false, true);

    list->user_data = (void *)true;

    lv_obj_t *foot = lv_obj_create(show_ip_widget);

    lv_obj_set_size(foot, LV_PCT(100),LV_PCT(16));
    lv_obj_set_scrollbar_mode(foot, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_radius(foot, 0, 0);
    lv_obj_set_style_border_width(foot, 0, 0);
    lv_obj_set_style_pad_gap(foot, 0, 0);
    lv_obj_set_style_bg_opa(foot, LV_OPA_0, 0);
    lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    return show_ip_widget;
}

static void create_wifi_conne_widget_(char* name, char* strength, char *security, char* pwd) // wifi连接ui
{
    slave_mask = lv_obj_create(lv_layer_top());
    lv_obj_set_style_radius(slave_mask, 0, 0);
    lv_obj_set_size(slave_mask, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(slave_mask, LV_OPA_50, 0);
    wifi_conn_widget = lv_obj_create(slave_mask);

    lv_obj_set_style_text_font(wifi_conn_widget, osd_font_get(FONT_MID), 0);
    lv_obj_set_style_text_color(wifi_conn_widget, lv_color_white(), 0);
    lv_obj_align(wifi_conn_widget, LV_ALIGN_TOP_MID, 0,LV_PCT(WIFI_CONNE_WIDGET_ALIGN_TOP));
    lv_obj_set_size(wifi_conn_widget,LV_PCT(WIFI_CONNE_WIDGET_WIDTH_PCT),LV_PCT(WIFI_CONNE_WIDGET_HEIGHT_PCT));
    lv_obj_set_style_pad_gap(wifi_conn_widget, 0, 0);
    lv_obj_set_style_pad_ver(wifi_conn_widget, 3, 0);
    lv_obj_set_style_pad_hor(wifi_conn_widget, 0, 0);
    lv_obj_set_style_bg_color(wifi_conn_widget, lv_color_make(81, 100, 117), 0);
    lv_obj_set_style_border_width(wifi_conn_widget,2,0);
    lv_obj_set_scrollbar_mode(wifi_conn_widget, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_radius(wifi_conn_widget, 5, 0);
    lv_obj_clear_flag(wifi_conn_widget, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *obj, *obj_prev;
    obj = lv_label_create(wifi_conn_widget);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_text_color(obj, lv_color_white(), 0);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(11));
    lv_obj_set_style_pad_ver(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_label_set_text(obj, name);
    lv_obj_set_style_text_font(obj, &WIFI_LIST_FONT, 0);
    lv_obj_align(obj, LV_ALIGN_TOP_MID, 9, 7);
    lv_obj_add_event_cb(obj, ssid_event_handle, LV_EVENT_ALL, 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);

    obj_prev=obj;
    obj = lv_label_create(wifi_conn_widget);
    set_label_text2(obj,STR_WIFI_STRENGTH,FONT_MID);
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, WIFI_CONNE_WIDGET_ALIGN_TOP0);
    if(WIFI_CONN_WIDGET_SET_H)
        lv_obj_set_height(obj, lv_pct(8));
    lv_obj_set_style_pad_ver(obj, 0, 0);

    obj_prev=obj;
    obj = lv_label_create(wifi_conn_widget);
    lv_label_set_text(obj, strength);
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, WIFI_CONNE_WIDGET_ALIGN_TOP1);
    if(WIFI_CONN_WIDGET_SET_H)
        lv_obj_set_height(obj, lv_pct(10));
    lv_obj_set_style_pad_ver(obj, 0, 0);

    obj_prev=obj;
    obj = lv_label_create(wifi_conn_widget);
    set_label_text2(obj, STR_ENCRYPTION_TYPE, FONT_MID);
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, WIFI_CONNE_WIDGET_ALIGN_TOP2);
    lv_obj_set_style_pad_ver(obj, 0, 0);
    if(WIFI_CONN_WIDGET_SET_H)
        lv_obj_set_height(obj, lv_pct(8));

    obj_prev=obj;
    obj = lv_label_create(wifi_conn_widget);
    lv_label_set_text(obj, security);
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, WIFI_CONNE_WIDGET_ALIGN_TOP3);
    if(WIFI_CONN_WIDGET_SET_H)
        lv_obj_set_height(obj, lv_pct(10));
    lv_obj_set_style_pad_ver(obj, 0, 0);

    obj_prev=obj;
    obj = lv_label_create(wifi_conn_widget);
    set_label_text2(obj,STR_WIFI_PWD,FONT_MID);
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, WIFI_CONNE_WIDGET_ALIGN_TOP4);
    if(WIFI_CONN_WIDGET_SET_H)
        lv_obj_set_height(obj, lv_pct(8));
    lv_obj_set_style_pad_ver(obj, 0, 0);

    obj_prev=obj;
    obj = lv_textarea_create(wifi_conn_widget);
    lv_textarea_set_max_length(obj, APP_WIFI_PWD_MAX_LEN);
    lv_obj_set_style_bg_color(obj, lv_palette_main(LV_PALETTE_BLUE), LV_PART_CURSOR);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(obj, lv_color_make(0,0,255), LV_STATE_FOCUSED);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_text_color(obj, lv_color_white(), 0);
    lv_obj_set_size(obj,LV_PCT(95),LV_PCT(15));
    //lv_obj_set_width(obj, lv_pct(96));
    lv_obj_set_style_pad_ver(obj, 0, 0);
    lv_textarea_set_one_line(obj, true);
    lv_textarea_set_placeholder_text(obj, "please enter password");
    if(pwd){
        lv_textarea_add_text(obj, pwd);
        lv_textarea_set_password_mode(obj, true);
    }
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, WIFI_CONNE_WIDGET_ALIGN_TOP5);
    lv_obj_add_event_cb(obj, pwd_event_handle, LV_EVENT_ALL, 0);
    lv_group_focus_obj(obj);

    obj_prev=obj;
    lv_obj_t* parent_obj = lv_obj_create(wifi_conn_widget);
    lv_obj_set_height(parent_obj, lv_pct(11));
    lv_obj_set_width(parent_obj, lv_pct(100));
    lv_obj_align_to(parent_obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 9);
    lv_obj_set_style_radius(parent_obj, 0, 0);
    lv_obj_set_style_pad_all(parent_obj, 0, 0);
    lv_obj_set_style_border_width(parent_obj, 0, 0);
    lv_obj_set_style_bg_opa(parent_obj, LV_OPA_0, 0);
    lv_group_add_obj(lv_group_get_default(), parent_obj);
    lv_obj_clear_flag(parent_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(parent_obj, checkout_event_handle, LV_EVENT_ALL, obj_prev);

    lv_obj_t *co = lv_checkbox_create(parent_obj);
    lv_obj_set_style_text_color(co, lv_color_white(), 0);
    lv_obj_set_style_text_font(co, osd_font_get(FONT_MID), 0);
    lv_checkbox_set_text(co, api_rsc_string_get(STR_WIFI_SHOW_PWD));
    if(!pwd){
        lv_obj_add_state(co, LV_STATE_CHECKED);
    }
    lv_obj_add_event_cb(co, checkout_draw_event_handle, LV_EVENT_ALL, obj_prev);
    lv_group_remove_obj(co);

    obj_prev = parent_obj;
    static const char* strs[3];
    strs[0] = (char *)api_rsc_string_get(STR_WIFI_CANCEL);
    strs[1] = (char *)api_rsc_string_get(STR_BT_MAKE_CONN);
    strs[2] = "";
    obj = lv_btnmatrix_create(wifi_conn_widget);
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID),0);
    lv_obj_align_to(obj, obj_prev, LV_ALIGN_OUT_BOTTOM_LEFT, -9, 9);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(obj, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(obj, lv_color_black(), LV_STATE_CHECKED | LV_PART_ITEMS);
    lv_obj_set_size(obj, LV_PCT(102), LV_PCT(18));
    lv_btnmatrix_set_map(obj, strs);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_pad_gap(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, LV_PART_ITEMS);
    lv_obj_set_style_radius(obj, 0, LV_PART_ITEMS);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_TOP, 0);

    lv_btnmatrix_set_btn_ctrl_all(obj, LV_BTNMATRIX_CTRL_CHECKABLE);
    lv_btnmatrix_set_one_checked(obj, true);
    lv_obj_add_event_cb(obj, btns_event_handle, LV_EVENT_ALL, wifi_conn_widget);

    kb = create_keypad_widget(obj, wifi_conne_kb_event_handle, 100-WIFI_CONNE_WIDGET_HEIGHT_PCT - WIFI_CONNE_WIDGET_ALIGN_TOP-1);
    lv_keyboard_set_textarea(kb, lv_obj_get_child(wifi_conn_widget, 6));
}

static void create_wifi_new_pwd_conne_widget(){//修改密码ui

    slave_mask = lv_obj_create(lv_layer_top());
    lv_obj_set_style_radius(slave_mask, 0, 0);
    lv_obj_set_size(slave_mask, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(slave_mask, LV_OPA_50, 0);

    wifi_conn_widget = lv_obj_create(slave_mask);
    lv_obj_set_style_text_color(wifi_conn_widget, lv_color_white(), 0);
    lv_obj_set_style_text_font(wifi_conn_widget, osd_font_get(FONT_MID), 0);
    lv_obj_align(wifi_conn_widget, LV_ALIGN_TOP_MID, 0,LV_PCT(50-WIFI_NEW_PWD_WIDGET_H));
    lv_obj_set_size(wifi_conn_widget,LV_PCT(WIFI_NEW_PWD_WIDGET_W),LV_PCT(WIFI_NEW_PWD_WIDGET_H));
    lv_obj_set_style_pad_hor(wifi_conn_widget, 0, 0);
    lv_obj_set_style_pad_bottom(wifi_conn_widget, 0, 0);
    lv_obj_set_style_bg_color(wifi_conn_widget, lv_color_make(81, 100, 117), 0);
    lv_obj_set_style_border_width(wifi_conn_widget,2,0);
    lv_obj_set_scrollbar_mode(wifi_conn_widget, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_radius(wifi_conn_widget, 5, 0);
    lv_obj_set_flex_flow(wifi_conn_widget, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(wifi_conn_widget, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);


    lv_obj_t* panel_obj = lv_obj_create(wifi_conn_widget);
    lv_obj_set_flex_grow(panel_obj, 9);
    lv_obj_set_style_text_color(panel_obj, lv_color_white(), 0);
    lv_obj_set_style_border_width(panel_obj,0,0);
    lv_obj_set_scrollbar_mode(panel_obj, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_radius(panel_obj, 0, 0); 
    lv_obj_set_width(panel_obj, lv_pct(100));
    lv_obj_set_flex_flow(panel_obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(panel_obj, LV_OPA_0, 0);
    lv_obj_set_style_pad_gap(panel_obj, 0, 0);
    lv_obj_set_flex_align(panel_obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    
    lv_obj_t *obj = lv_label_create(panel_obj);
    lv_label_set_text_fmt(obj,"%s:",(char *)api_rsc_string_get(STR_WIFI_PWD));
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID),0);
    lv_obj_align(obj, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_flex_grow(obj, 4);

    lv_obj_t* ta = lv_textarea_create(panel_obj);
    lv_obj_set_flex_grow(ta, 8);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, APP_WIFI_PWD_MAX_LEN);
    lv_textarea_set_placeholder_text(ta, "New password");
    lv_obj_set_style_border_side(ta, LV_BORDER_SIDE_NONE, 0);
    lv_obj_set_style_radius(ta, 0, 0);
    lv_obj_set_style_text_color(ta, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(ta, LV_OPA_10, 0);
    lv_obj_set_style_radius(ta, 5, 0);
    lv_group_focus_obj(ta);
    lv_obj_add_event_cb(ta, new_pwd_event_handle, LV_EVENT_ALL, 0);

    lv_obj_t* parent_obj = lv_obj_create(wifi_conn_widget);
    lv_obj_set_flex_grow(parent_obj, 7);
    lv_obj_set_width(parent_obj, lv_pct(100));
    lv_obj_set_style_bg_opa(parent_obj, LV_OPA_0, 0);
    lv_obj_set_style_border_width(parent_obj, 0, 0);
    lv_obj_set_style_radius(parent_obj, 0, 0);
    lv_obj_set_style_pad_all(parent_obj, 0, 0);
    lv_obj_clear_flag(parent_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_group_add_obj(lv_group_get_default(), parent_obj);
    lv_obj_add_event_cb(parent_obj, checkout_event_handle, LV_EVENT_ALL, ta);

    lv_obj_t *co = lv_checkbox_create(parent_obj);
    lv_obj_set_style_text_color(co, lv_color_white(), 0);
    lv_obj_set_style_text_font(co, osd_font_get(FONT_MID), 0);
    lv_obj_align_to(co, parent_obj, LV_ALIGN_TOP_LEFT, lv_pct(4), 0);
    lv_checkbox_set_text(co, api_rsc_string_get(STR_WIFI_SHOW_PWD));
    lv_obj_add_state(co, LV_STATE_CHECKED);
    lv_obj_add_event_cb(co, checkout_draw_event_handle, LV_EVENT_ALL, ta);
    lv_group_remove_obj(co);

    static const char* strs[3];
    strs[0] = api_rsc_string_get(STR_WIFI_CANCEL);
    strs[1] = api_rsc_string_get(STR_BT_MAKE_CONN);
    strs[2] = "";
    obj = lv_btnmatrix_create(wifi_conn_widget);
    lv_obj_set_flex_grow(obj, 11);
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID),0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(obj, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(obj, lv_color_black(), LV_STATE_CHECKED | LV_PART_ITEMS);
    lv_obj_set_width(obj,LV_PCT(103));
    lv_btnmatrix_set_map(obj, strs);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_pad_bottom(obj, -6, 0);
    lv_obj_set_style_pad_gap(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, LV_PART_ITEMS);
    lv_obj_set_style_radius(obj, 0, LV_PART_ITEMS);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_TOP, 0);

    lv_btnmatrix_set_btn_ctrl_all(obj, LV_BTNMATRIX_CTRL_CHECKABLE);
    lv_btnmatrix_set_one_checked(obj, true);
    lv_obj_add_event_cb(obj, new_pwd_btns_event_handle, LV_EVENT_ALL, wifi_conn_widget);
    
    kb = create_keypad_widget(obj, wifi_new_pwd_conne_kb_event_handle,0);
    lv_keyboard_set_textarea(kb, ta);
}

static lv_obj_t* create_keypad_widget(lv_obj_t* obj, lv_event_cb_t event_cb,int height) {//键盘ui
    kb_g_onoff(true);

    if(!slave_mask){
        slave_mask = lv_obj_create(lv_layer_top());
        lv_obj_set_style_radius(slave_mask, 0, 0);
        lv_obj_set_size(slave_mask, LV_PCT(100), LV_PCT(100));
    }

    lv_obj_set_style_pad_all(slave_mask, 0, 0);
    lv_obj_set_style_bg_opa(slave_mask, LV_OPA_50, 0);

    kb = lv_keyboard_create(slave_mask);
    lv_obj_set_style_text_font(kb, osd_font_get_by_langid(0, FONT_MID), 0);
   
    lv_obj_set_style_bg_color(kb, lv_color_make(81, 100, 117), 0);
    lv_obj_set_size(kb,LV_PCT(100),LV_PCT((height <= 0 ? 38 : height)));
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(kb, event_cb, LV_EVENT_ALL, obj);
    

    lv_keyboard_t *keyb = (lv_keyboard_t *)kb;
    lv_obj_t *btns = (lv_obj_t*)(&keyb->btnm);
    lv_obj_set_style_bg_opa(btns, LV_OPA_0, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(btns, lv_palette_darken(LV_PALETTE_GREY, 1), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_border_width(btns, 1, LV_PART_ITEMS);
    lv_obj_set_style_border_color(btns, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(btns, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(btns, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_pad_hor(btns, lv_disp_get_hor_res(lv_disp_get_default())/10, 0);
    lv_timer_t* timer_focus_kb = lv_timer_create(focus_kb_timer_handle, 250, kb);//延迟focus到kb对象
    lv_timer_set_repeat_count(timer_focus_kb, 1);
    lv_timer_reset(timer_focus_kb);

    return kb;   
}

void create_wifi_add_hidden_net_widget(){//添加隐藏wifi ui
    slave_mask = lv_obj_create(lv_layer_top());
    lv_obj_set_style_radius(slave_mask, 0, 0);
    lv_obj_set_size(slave_mask, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(slave_mask, LV_OPA_50, 0);

    wifi_add_hidden_net_widget = lv_obj_create(slave_mask);
    lv_obj_set_style_text_font(wifi_add_hidden_net_widget, osd_font_get(FONT_MID), 0);
    lv_obj_set_style_text_color(wifi_add_hidden_net_widget, lv_color_white(), 0);
    lv_obj_align(wifi_add_hidden_net_widget, LV_ALIGN_TOP_MID, 0,LV_PCT(10));
    lv_obj_set_size(wifi_add_hidden_net_widget,LV_PCT(STR_WIFI_ADD_HIDDEN_NET_WIDGET_W),LV_PCT(STR_WIFI_ADD_HIDDEN_NET_WIDGET_H));//30 40
    lv_obj_set_style_pad_gap(wifi_add_hidden_net_widget, 0, 0);
    lv_obj_set_style_pad_top(wifi_add_hidden_net_widget, 3, 0);
    lv_obj_set_style_pad_bottom(wifi_add_hidden_net_widget, 0, 0);
    lv_obj_set_style_pad_hor(wifi_add_hidden_net_widget, 0, 0);
    lv_obj_set_style_bg_color(wifi_add_hidden_net_widget, lv_color_make(81, 100, 117), 0);
    lv_obj_set_style_border_width(wifi_add_hidden_net_widget,2,0);
    lv_obj_set_style_radius(wifi_add_hidden_net_widget, 10, 0);
    lv_obj_set_scrollbar_mode(wifi_add_hidden_net_widget, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(wifi_add_hidden_net_widget, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(wifi_add_hidden_net_widget, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *obj;
    obj = lv_label_create(wifi_add_hidden_net_widget);
    lv_label_set_text(obj, api_rsc_string_get(STR_WIFI_ADD));
    lv_obj_set_style_pad_ver(obj, 0, 0);
    lv_obj_set_flex_grow(obj, 2);
    lv_obj_set_width(obj, lv_pct(100));
   
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID),0);
    lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    
    obj = lv_textarea_create(wifi_add_hidden_net_widget);
    lv_obj_set_style_pad_ver(obj, 0, 0);
    lv_obj_set_flex_grow(obj, 2);
    lv_obj_set_width(obj, lv_pct(98));
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_textarea_set_placeholder_text(obj, "Net name");
    lv_textarea_set_max_length(obj, WIFI_MAX_SSID_LEN);
    
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
    lv_textarea_set_one_line(obj, true);
    lv_obj_set_style_text_color(obj, lv_color_white(), 0);
    lv_obj_set_style_border_color(obj, lv_color_make(30,80,160), LV_STATE_FOCUSED);
    lv_obj_add_event_cb(obj, wifi_add_hidden_net_name_event_handle, LV_EVENT_ALL, 0);
    
    obj = lv_textarea_create(wifi_add_hidden_net_widget);
    lv_obj_set_style_pad_ver(obj, 0, 0);
    lv_obj_set_flex_grow(obj, 2);
    lv_obj_set_width(obj, lv_pct(98));
    lv_textarea_set_placeholder_text(obj, "Password");
    lv_textarea_set_max_length(obj, APP_WIFI_PWD_MAX_LEN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM, 0);
    lv_textarea_set_one_line(obj, true);
    lv_obj_set_style_text_color(obj, lv_color_white(), 0);
    lv_obj_set_style_border_color(obj, lv_color_make(30,80,160), LV_STATE_FOCUSED);
    lv_obj_add_event_cb(obj, wifi_add_hidden_net_pwd_event_handle,LV_EVENT_ALL, 0);

    obj = lv_obj_create(wifi_add_hidden_net_widget);
    lv_group_add_obj(lv_group_get_default(),obj);
    lv_obj_set_flex_grow(obj, 2);
    lv_obj_set_width(obj, lv_pct(100));
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_border_width(obj, 2, 0);
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_BOTTOM,0);
    lv_obj_set_style_border_color(obj, lv_color_make(30,80,160), LV_STATE_FOCUSED);
    lv_obj_add_event_cb(obj, wifi_add_hidden_net_security_event_handle, LV_EVENT_ALL, 0);
    lv_obj_t *drop_obj =  lv_dropdown_create(obj);
#ifdef __linux__
    char options_str[64] = "NONE\nWEP\nWPA/WPA2\nWPA3";
#else
    char options_str[64] = "NONE\nWEP\nWPA/WPA2";
    if (hccast_wifi_mgr_get_wifi_model() == HCCAST_NET_WIFI_ECR6600U)
    {
        strcat(options_str, "\nWPA3");
    }
#endif
    lv_dropdown_set_options(drop_obj, options_str);
    lv_obj_set_size(drop_obj, LV_PCT(STR_WIFI_ADD_HIDDEN_DROP_OBJ_W), LV_PCT(100));
    lv_dropdown_set_selected(drop_obj, 2); // focus to WPA/WPA2
    lv_obj_set_style_pad_ver(drop_obj, 0, 0);
    lv_obj_set_style_border_width(drop_obj, 0, 0);
    lv_dropdown_set_dir(drop_obj, LV_DIR_RIGHT);
    lv_dropdown_set_symbol(drop_obj, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(drop_obj, lv_color_white(), 0);
    lv_obj_set_style_text_font(drop_obj, osd_font_get_by_langid(LANGUAGE_ENGLISH, FONT_MID), 0);
    //lv_dropdown_set_text(obj, "security");
    lv_obj_set_style_bg_opa(drop_obj, LV_OPA_0, LV_PART_MAIN);
    //lv_obj_add_event_cb(drop_obj, wifi_add_hidden_net_dropdown_obj_event_handle, LV_EVENT_ALL, 0);
   
    lv_obj_t *list = lv_dropdown_get_list(drop_obj);
    lv_obj_set_style_text_font(list, osd_font_get(FONT_MID), 0);
    if( STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_LINE_SPACE>=0){
        lv_obj_set_style_text_line_space(list, STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_LINE_SPACE, 0);
    }
    if(STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_PAD>=0){
        lv_obj_set_style_pad_all(list,  STR_WIFI_ADD_HIDDEN_DROP_OBJ_LIST_PAD, 0);
    }
    static const char* strs[3];
    strs[0] = api_rsc_string_get(STR_WIFI_CANCEL);
    strs[1] = api_rsc_string_get(STR_BT_MAKE_CONN);
    strs[2] = "";
    obj = lv_btnmatrix_create(wifi_add_hidden_net_widget);
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID),0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, LV_PART_ITEMS);
    lv_obj_set_style_text_color(obj, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(obj, lv_color_black(), LV_STATE_CHECKED | LV_PART_ITEMS);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_flex_grow(obj, 3);
    lv_obj_set_width(obj, lv_pct(105));
    lv_btnmatrix_set_map(obj, strs);
    lv_obj_set_style_pad_gap(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_shadow_width(obj, 0, LV_PART_ITEMS);
    lv_obj_set_style_radius(obj, 0, LV_PART_ITEMS);
    lv_btnmatrix_set_btn_ctrl_all(obj, LV_BTNMATRIX_CTRL_CHECKABLE);
    lv_btnmatrix_set_one_checked(obj, true);
    lv_obj_add_event_cb(obj, wifi_add_hidden_net_btnm_event_handle, LV_EVENT_ALL, wifi_add_hidden_net_widget);
    
    kb = create_keypad_widget(obj, wifi_add_hidden_net_kb_event_handle,0);
    lv_keyboard_set_textarea(kb, lv_obj_get_child(wifi_add_hidden_net_widget, 1));
    lv_group_focus_obj(lv_obj_get_child(wifi_add_hidden_net_widget, 1));
}

static void create_connection_widget(char* name, char* strength, char *security){
    create_wifi_conne_widget_(name, strength, security, NULL);
}

static void create_static_ip_input_widget(char *name, int sel_id){
    slave_mask = lv_obj_create(lv_layer_top());
    lv_obj_set_style_radius(slave_mask, 0, 0);
    lv_obj_set_size(slave_mask, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(slave_mask, LV_OPA_50, 0);

    static_ip_input_widget = lv_obj_create(slave_mask);
    lv_obj_center(static_ip_input_widget);
    lv_obj_set_size(static_ip_input_widget,LV_PCT(55),LV_PCT(40));
    lv_obj_set_style_pad_gap(static_ip_input_widget, 0, 0);
    lv_obj_set_scrollbar_mode(static_ip_input_widget, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(static_ip_input_widget, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_color(static_ip_input_widget, lv_color_make(81, 100, 117), 0);
    lv_obj_set_style_text_font(static_ip_input_widget, &lv_font_montserrat_26, 0);
    lv_obj_set_style_text_color(static_ip_input_widget, lv_color_white(), 0);

    lv_obj_t *obj;

    obj = lv_label_create(static_ip_input_widget);
    lv_obj_set_size(obj,LV_PCT(100),LV_PCT(20));
    lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(obj, name);
    lv_obj_set_style_text_font(obj, osd_font_get(FONT_MID), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_text_color(obj, lv_color_white(), 0);

    obj = lv_textarea_create(static_ip_input_widget);
    lv_textarea_set_password_mode(obj, false);
    lv_obj_set_size(obj,LV_PCT(100),LV_PCT(30));
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);
    lv_obj_set_style_text_color(obj, lv_color_white(), 0);

    lv_obj_t  *keyboard= lv_keyboard_create(static_ip_input_widget);
    lv_keyboard_set_textarea(keyboard, obj);
    static const char* map[] = {"1", "2", "3","4","5","6","7","\n","8","9","0",".","DES","RET","OK",""};
    lv_btnmatrix_ctrl_t ctrl_map[] = {1 | LV_BTNMATRIX_CTRL_POPOVER,1,1,1,1,1,1,
                                      1,1,1,1,LV_KEYBOARD_CTRL_BTN_FLAGS |1,LV_KEYBOARD_CTRL_BTN_FLAGS |1,LV_KEYBOARD_CTRL_BTN_FLAGS | 1};
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_USER_1, map, ctrl_map);
    lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_USER_1);

    lv_obj_set_size(keyboard,LV_PCT(100),LV_PCT(50));
    lv_obj_set_style_bg_opa(keyboard, LV_OPA_0, 0);
    lv_obj_t *cur_focused = lv_group_get_focused(lv_group_get_default());
    lv_obj_remove_event_dsc(keyboard, keyboard->spec_attr->event_dsc);

    lv_obj_add_event_cb(keyboard, static_ip_keyboard_handle, LV_EVENT_ALL, (void*)sel_id);

    lv_group_focus_obj(keyboard);
}
//UI代码结束














static void static_ip_keyboard_handle(lv_event_t* e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_keyboard_t *kb = (lv_keyboard_t*)obj;
    int sel_id = (int)lv_event_get_user_data(e);

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());

       if(key == LV_KEY_ENTER){
            const char* str = lv_btnmatrix_get_btn_text(obj, lv_btnmatrix_get_selected_btn(obj));
            if(kb->btnm.btn_id_sel == 12){
                lv_obj_del(obj->parent);
                lv_group_focus_obj(show_ip_widget);
                static_ip_input_widget = NULL;
            }else if(kb->btnm.btn_id_sel == 11){
                lv_textarea_del_char(kb->ta);
            }else if(kb->btnm.btn_id_sel == 13){
                char* str = lv_textarea_get_text(kb->ta);
                lv_label_set_text(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(show_ip_widget, 1), sel_id), 1),
                                  str);
                lv_obj_del(obj->parent);
                static_ip_input_widget = NULL;
                lv_group_focus_obj(show_ip_widget);
            }else{
                lv_textarea_add_text(kb->ta, str);
            }
        }else if(key == LV_KEY_ESC){
                lv_obj_del(obj->parent);
                kb_g_onoff(false);
                lv_group_focus_obj(show_ip_widget);
                static_ip_input_widget = NULL;
        }
    }
}

static void ip_msg_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    static int cur_id = -1;
    bool is_disable = (bool)obj->user_data;
    if(code == LV_EVENT_KEY) {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            slave_scr_clear();
            lv_group_focus_obj(wifi_lists);
        } else if(key == LV_KEY_DOWN){

            if(!is_disable){
                lv_obj_clear_state(lv_obj_get_child(obj, cur_id), LV_STATE_CHECKED);
                cur_id++;
                if(cur_id>= lv_obj_get_child_cnt(obj)){
                    cur_id = 0;
                }
                lv_obj_add_state(lv_obj_get_child(obj, cur_id), LV_STATE_CHECKED);
            }
        } else if(key == LV_KEY_UP){
            bool is_disable = (bool)obj->user_data;
            if(!is_disable){
                lv_obj_clear_state(lv_obj_get_child(obj, cur_id), LV_STATE_CHECKED);
                cur_id--;
                if(cur_id<0){
                    cur_id = lv_obj_get_child_cnt(obj)-1;
                }
                lv_obj_add_state(lv_obj_get_child(obj, cur_id), LV_STATE_CHECKED);
            }
        } else if(key == LV_KEY_RIGHT || key == LV_KEY_LEFT){

        } else if(key == LV_KEY_ENTER){
            if(cur_id>0){
                create_static_ip_input_widget(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(obj, cur_id), 0)), cur_id);
            }
        }
    } else if(code == LV_EVENT_FOCUSED){
        if(cur_id>=0 && cur_id< lv_obj_get_child_cnt(obj)){

        } else if(lv_obj_get_child_cnt(obj)>0){
            cur_id = 0;
        }
        lv_obj_add_state(lv_obj_get_child(obj, cur_id), LV_STATE_CHECKED);
    } else if(code == LV_EVENT_DELETE){
        cur_id = -1;
    }
}

static void _wifi_onoff_event_handler_process(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);

    if(!app_get_wifi_init_done() && !m_wifi_detect_ready){
        wifi_msgbox_msg_open(STR_WIFI_DEV_DETECTING, WIFI_DEV_DETECTING_TIME, wifi_detect_func, NULL);
        return;
    }
    else{
        wifi_msgbox_msg_close();
    }

    if(lv_obj_has_state(lv_obj_get_child(obj, 1) , LV_STATE_CHECKED)){
        lv_obj_clear_state(lv_obj_get_child(obj, 1) , LV_STATE_CHECKED);
    }else{
        lv_obj_add_state(lv_obj_get_child(obj, 1), LV_STATE_CHECKED);
    }

    lv_event_send(lv_obj_get_child(obj, 1), LV_EVENT_VALUE_CHANGED, NULL);
}

void wifi_onoff_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ENTER){
            _wifi_onoff_event_handler_process(e);
        }else if(key == LV_KEY_DOWN || key == LV_KEY_RIGHT){
            #ifdef REMOTE_KEY
            if(key == LV_KEY_RIGHT){
                if(!lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_child_cnt(wifi_lists)>2){
                    lv_group_focus_obj(wifi_lists);
                }
                return;
            }
            #endif 
            lv_group_focus_obj(wifi_search);
        } else if(key == LV_KEY_UP || key == LV_KEY_LEFT){
            lv_group_focus_obj(wifi_return);
        }else if(key == LV_KEY_ESC){
            cur_wifi_id = -1;
            cur_wifi_setting_obj = wifi_onoff;
            change_screen(SCREEN_CHANNEL_MAIN_PAGE);
        }
    } else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        dsc->rect_dsc->bg_color = lv_color_white();
    }else if(code == LV_EVENT_FOCUSED){
        cur_wifi_setting_obj = wifi_onoff;
    }
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            _wifi_onoff_event_handler_process(e);
        }
    }
}

static void _wifi_search_event_handler_process(lv_event_t* e)
{
    (void*)e;
    if(!app_get_wifi_init_done() && !m_wifi_detect_ready){
        wifi_msgbox_msg_open(STR_WIFI_DEV_DETECTING, WIFI_DEV_DETECTING_TIME, wifi_detect_func, NULL);
        return;
    }
    else{
        wifi_msgbox_msg_close();
    }

    if(!lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN)){
        if(network_wifi_module_get()){
            projector_wifi_scan();
        }else{
            wifi_msgbox_msg_open(STR_WIFI_DEVICE_ABNORMAL, 3000, NULL, NULL);
        }
    }
}

void wifi_search_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ENTER){
            _wifi_search_event_handler_process(e);
        } else if(key == LV_KEY_UP || key == LV_KEY_LEFT){
            lv_group_focus_obj(wifi_onoff);
        } else if(key == LV_KEY_DOWN || key == LV_KEY_RIGHT){
            #ifdef REMOTE_KEY
            if(key == LV_KEY_RIGHT){
                if(!lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_child_cnt(wifi_lists)>2){
                    lv_group_focus_obj(wifi_lists);
                }
                return;
            }
            #endif
            lv_group_focus_obj(wifi_add);
        }else if(key == LV_KEY_ESC){
            cur_wifi_id = -1;
            cur_wifi_setting_obj = wifi_onoff;
            change_screen(SCREEN_CHANNEL_MAIN_PAGE);
        }
    } else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        dsc->rect_dsc->bg_color = lv_color_white();
    } else if(code == LV_EVENT_FOCUSED){
        cur_wifi_setting_obj = wifi_search;
    }

    if(indev_type == LV_INDEV_TYPE_POINTER){ 
        if(code == LV_EVENT_CLICKED){
            _wifi_search_event_handler_process(e);
        }
    }
}

static void _wifi_add_event_handler_process(lv_event_t* e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    if(!app_get_wifi_init_done() && !m_wifi_detect_ready){
        wifi_msgbox_msg_open(STR_WIFI_DEV_DETECTING, WIFI_DEV_DETECTING_TIME, wifi_detect_func, NULL);
        return;
    }
    else{
        wifi_msgbox_msg_close();
    }

    if(!lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN)){
        cur_scr_focused_obj = obj;
        create_wifi_add_hidden_net_widget();
    }
}

void wifi_add_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ENTER){
            _wifi_add_event_handler_process(e);
        } else if(key == LV_KEY_UP || key == LV_KEY_LEFT){
            lv_group_focus_obj(wifi_search);
        } else if(key == LV_KEY_DOWN || key == LV_KEY_RIGHT){
            #ifdef REMOTE_KEY
            if(key == LV_KEY_RIGHT){
                if(!lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_child_cnt(wifi_lists)>2){
                    lv_group_focus_obj(wifi_lists);
                }
                return;
            }
            #endif
            lv_group_focus_obj(wifi_return);
        }else if(key == LV_KEY_ESC){
            cur_wifi_id = -1;
            cur_wifi_setting_obj = wifi_onoff;
            change_screen(SCREEN_CHANNEL_MAIN_PAGE);
        }
    } else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        dsc->rect_dsc->bg_color = lv_color_white();
    } else if(code == LV_EVENT_FOCUSED){
        cur_wifi_setting_obj = wifi_add;
    } 
    
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            _wifi_add_event_handler_process(e);
        }
    }
}

static void _wifi_return_event_handler_process(lv_event_t *e)
{
    (void*)e;
    cur_wifi_id = -1;
    cur_wifi_setting_obj = wifi_onoff;
    change_screen(SCREEN_CHANNEL_MAIN_PAGE);
}

void wifi_return_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ENTER){
            _wifi_return_event_handler_process(e);
        } else if(key == LV_KEY_RIGHT && lv_obj_get_child_cnt(wifi_lists)>2){
            if(!lv_obj_has_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN)){
                lv_group_focus_obj(wifi_lists);
            }

        } 
        #ifdef REMOTE_KEY
        else if(key == LV_KEY_UP || key == LV_KEY_LEFT){
        #else
        else if(key == LV_KEY_UP){
        #endif
            lv_group_focus_obj(wifi_add);
        } else if(key == LV_KEY_DOWN){
            lv_group_focus_obj(wifi_onoff);
        }else if(key == LV_KEY_ESC){
            cur_wifi_id = -1;
            cur_wifi_setting_obj = wifi_onoff;
            change_screen(SCREEN_CHANNEL_MAIN_PAGE);
        }
    } else if(code == LV_EVENT_DRAW_PART_BEGIN){
        lv_obj_draw_part_dsc_t *dsc = lv_event_get_draw_part_dsc(e);
        dsc->rect_dsc->bg_color = lv_color_white();
    }else if(code == LV_EVENT_FOCUSED){
        cur_wifi_setting_obj = wifi_return;
    }    
    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            _wifi_return_event_handler_process(e);
        }
    }
}

void wifi_sw_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);

    if(code == LV_EVENT_VALUE_CHANGED){
        if(!app_get_wifi_init_done() && !m_wifi_detect_ready){
            wifi_msgbox_msg_open(STR_WIFI_DEV_DETECTING, WIFI_DEV_DETECTING_TIME, wifi_detect_func, NULL);
            return;
        }
        else{
            wifi_msgbox_msg_close();
        }

        if(lv_obj_has_state(obj, LV_STATE_CHECKED) == false){
            lv_obj_add_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN);
            projector_set_some_sys_param(P_WIFI_ONOFF, 0);
            if (wifi_is_scaning || wifi_is_conning || is_reconn) {
                hccast_wifi_mgr_op_abort();
                app_wifi_enable_ip_get(0);
                hccast_wifi_mgr_udhcpc_stop();
                if (cur_wifi_conning_id >= 0)
                {
                    set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0), STR_BT_SAVED, FONT_NORMAL);
                    cur_wifi_conning_id = -1;
                }
                wifi_is_scaning = false;
                wifi_is_conning = false;
                is_reconn = false;
            }
            if(cur_conne_p){
                hccast_wifi_mgr_disconnect();
            }

            cur_wifi_id = -1;
        }else{
            lv_obj_clear_flag(wifi_lists, LV_OBJ_FLAG_HIDDEN);
            projector_set_some_sys_param(P_WIFI_ONOFF, 1);
            if(network_wifi_module_get()){
                scan_type = WIFI_SCAN_ONOFF;
                projector_wifi_scan();
            }
        }
        projector_sys_param_save();
    }

    if(code == LV_EVENT_FOCUSED)
    {
        lv_group_focus_obj(lv_obj_get_parent(obj));
    }
}

static void saved_wifi_event_handle(lv_event_t *e){
    lv_obj_t *target = lv_event_get_current_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    bool end_handle = false;
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            end_handle = true;
        }else if(key == LV_KEY_ENTER){
            if(lv_msgbox_get_active_btn(target) == 0){
                char *ssid = get_list_sub_wifi_ssid(cur_wifi_id);
                hccast_wifi_ap_info_t* info = sysdata_get_wifi_info(ssid);
                if(info){
                    if(info->encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE){
                        lv_obj_del(target);
                        reconn_msg_box = create_message_box1(STR_WIFI_RE_ENTER_PWD, STR_PROMPT_YES, STR_PROMPT_NO, saved_wifi_reconn_event_handle, WIFI_RECONN_MSG_BOX_W, WIFI_RECONN_MSG_BOX_H);  
                    }
                    else
                    {
                        wifi_connect(ssid, sysdata_get_wifi_info(ssid)->pwd);
                        end_handle = true;
                    }
                }
            }else if(lv_msgbox_get_active_btn(target) == 1){
                int i=sysdata_get_wifi_index_by_ssid(get_list_sub_wifi_ssid(cur_wifi_id));
                if(i>=0 && i<MAX_WIFI_SAVE){
                    sysdata_wifi_ap_delete(i);
                }
                projector_sys_param_save();
                if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id > cur_wifi_id) {
                    cur_wifi_conning_id--;
                } else if (cur_wifi_conning_id == cur_wifi_id) {
                    cur_wifi_conning_id = -1;
                }
                lv_obj_del(lv_obj_get_child(wifi_lists, cur_wifi_id));
                if(cur_wifi_id == lv_obj_get_index(wifi_save_obj)+1){
                    cur_wifi_id = 0;
                }else{
                    cur_wifi_id-=1;
                }
                end_handle=true;
            }
        }
    }

    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            if(lv_msgbox_get_active_btn(target) == 0){
                char *ssid = get_list_sub_wifi_ssid(cur_wifi_id);
                hccast_wifi_ap_info_t* info = sysdata_get_wifi_info(ssid);
                if(info){
                    if(info->encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE){
                        lv_obj_del(target);
                        reconn_msg_box = create_message_box1(STR_WIFI_RE_ENTER_PWD, STR_PROMPT_YES, STR_PROMPT_NO, saved_wifi_reconn_event_handle, WIFI_RECONN_MSG_BOX_W, WIFI_RECONN_MSG_BOX_H);  
                    }else{
                        wifi_connect(ssid, sysdata_get_wifi_info(ssid)->pwd);
                        end_handle = true;
                    }
                }
            }else if(lv_msgbox_get_active_btn(target) == 1){
                int i=sysdata_get_wifi_index_by_ssid(get_list_sub_wifi_ssid(cur_wifi_id));
                if(i>=0 && i<MAX_WIFI_SAVE){
                    sysdata_wifi_ap_delete(i);
                }
                projector_sys_param_save();
                if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id > cur_wifi_id) {
                    cur_wifi_conning_id--;
                } else if (cur_wifi_conning_id == cur_wifi_id) {
                    cur_wifi_conning_id = -1;
                }
                lv_obj_del(lv_obj_get_child(wifi_lists, cur_wifi_id));
                if(cur_wifi_id == lv_obj_get_index(wifi_save_obj)+1){
                    cur_wifi_id = 0;
                }else{
                    cur_wifi_id-=1;
                }
                end_handle=true;
            }
        }
    }

    if(end_handle){
        lv_group_focus_obj(wifi_lists);
        lv_obj_del(target);
        reconn_msg_box = NULL;
    }
    
}

static void wifi_cancel_disconnect_event_handle(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *target = lv_event_get_current_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if (code == LV_EVENT_KEY)
    {
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if (key == LV_KEY_ESC)
        {
            lv_group_focus_obj(wifi_lists);
            lv_obj_del(target);
            disconnect_box = NULL;
        }
        else if (key == LV_KEY_ENTER)
        {
            if (lv_msgbox_get_active_btn(target) == 0)
            {
                lv_group_focus_obj(wifi_lists);
                lv_obj_del(target);
                disconnect_box = NULL;
            }
            else if (lv_msgbox_get_active_btn(target) == 1)
            {
                app_log(LL_NOTICE, "msgbox wifi disconnect by user\n");
                if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id != lv_obj_get_index(wifi_save_obj))
                {
                    set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0), STR_BT_SAVED, FONT_NORMAL);
                }
                else if (cur_wifi_conning_id > lv_obj_get_index(wifi_nearby_obj))
                {
                    lv_obj_del(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0));
                    if (cur_wifi_conning_node.res.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE)
                    {
                        lv_obj_t *img = lv_img_create(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2));
                        lv_obj_center(img);
                        lv_img_set_src(img, &pwd_icon);
                    }
                }
                if (wifi_is_conning || is_reconn)
                {
                    hccast_wifi_mgr_op_abort();
                    app_wifi_enable_ip_get(0);
                    is_reconn = false;
                    wifi_is_conning = false;
                    cur_wifi_conning_id = -1;
                }

                lv_group_focus_obj(wifi_lists);
                lv_obj_del(target);
                disconnect_box = NULL;
            }
        }
    }

    if (indev_type == LV_INDEV_TYPE_POINTER)
    {
        if (code == LV_EVENT_CLICKED)
        {
            if (lv_msgbox_get_active_btn(target) == 0)
            {
                lv_group_focus_obj(wifi_lists);
                lv_obj_del(target);
                disconnect_box = NULL;
            }
            else if (lv_msgbox_get_active_btn(target) == 1)
            {
                app_log(LL_NOTICE, "msgbox wifi disconnect by user\n");
                if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id != lv_obj_get_index(wifi_save_obj))
                {
                    set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0), STR_BT_SAVED, FONT_NORMAL);
                }
                else if (cur_wifi_conning_id > lv_obj_get_index(wifi_nearby_obj))
                {
                    lv_obj_del(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0));
                    if (cur_wifi_conning_node.res.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE)
                    {
                        lv_obj_t *img = lv_img_create(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2));
                        lv_obj_center(img);
                        lv_img_set_src(img, &pwd_icon);
                    }
                }
                if (wifi_is_conning || is_reconn)
                {
                    hccast_wifi_mgr_op_abort();
                    app_wifi_enable_ip_get(0);
                    is_reconn = false;
                    wifi_is_conning = false;
                    cur_wifi_conning_id = -1;
                }

                lv_group_focus_obj(wifi_lists);
                lv_obj_del(target);
                disconnect_box = NULL;
            }
        }
    }
}

static void _wifi_list_event_handler_process(lv_event_t* e)
{
    if (cur_wifi_id == cur_wifi_conning_id) {
        cur_scr_focused_obj = wifi_lists;
        disconnect_box = create_message_box2(
            api_rsc_string_get(STR_WIFI_CONNECTING),
            get_list_sub_wifi_ssid(cur_wifi_conning_id),
            api_rsc_string_get(STR_WIFI_CANCEL),
            api_rsc_string_get(STR_BT_MAKE_DISCONN),
            wifi_cancel_disconnect_event_handle,
            WIFI_DISCONNECT_MSG_BOX_W,
            WIFI_DISCONNECT_MSG_BOX_H
        );
        return;
    }

    if(cur_wifi_id < lv_obj_get_index(wifi_save_obj)){
        cur_scr_focused_obj = wifi_lists;
        lv_event_send(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 3), LV_EVENT_CLICKED, NULL);
    }else if(cur_wifi_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_id != lv_obj_get_index(wifi_save_obj)){
        cur_scr_focused_obj = wifi_lists;
        reconn_msg_box = create_message_box1(STR_NONE, STR_BT_MAKE_CONN, STR_BT_DELETE, saved_wifi_event_handle,
                                        STR_WIFI_SAVED_CONNECT_MSG_BOX_W,STR_WIFI_SAVED_CONNECT_MSG_BOX_H);
    } else if(cur_wifi_id > lv_obj_get_index(wifi_nearby_obj) && cur_wifi_id < lv_obj_get_child_cnt(wifi_lists)){
        wifi_list_mutex_lock();
        if (g_wifi_scan_list == NULL)
        {
            wifi_list_mutex_unlock();
            return;
        }
        wifi_scan_info_t wifi_node = {0};
        int wifi_list_index = cur_wifi_id - lv_obj_get_index(wifi_nearby_obj) - 1;
        hudi_list_node_t *list_node = hudi_list_at(g_wifi_scan_list, wifi_list_index);
        memset(&wifi_node, 0, sizeof(wifi_scan_info_t));
        memcpy(&wifi_node, (wifi_scan_info_t *)list_node->val, sizeof(wifi_scan_info_t));
        wifi_list_mutex_unlock();
        if(wifi_node.res.encryptMode == HCCAST_WIFI_ENCRYPT_MODE_NONE){
            wifi_connect(wifi_node.res.ssid, NULL);
        }else{
            if(!wifi_conn_widget){
                cur_scr_focused_obj = wifi_lists;
                create_connection_widget(get_list_sub_wifi_ssid(cur_wifi_id),
                wifi_get_quality(wifi_node.res.quality), wifi_get_encryMode_str(wifi_node.res.encryptMode));
            }
        }
    }
}

void wifi_lists_event_handle(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = lv_event_get_target(e);
    if(code == LV_EVENT_KEY){
   
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        #ifdef REMOTE_KEY
        if( key == LV_KEY_ESC || key == LV_KEY_LEFT){
        #else
        if( key == LV_KEY_ESC){
        #endif
            cur_scr_focused_obj = NULL;
            lv_group_focus_obj(cur_wifi_setting_obj);
        } 
        #ifdef REMOTE_KEY
        else if(key == LV_KEY_UP){
        #else
        else if(key == LV_KEY_UP || key == LV_KEY_LEFT){
        #endif   
            lv_obj_clear_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);
            // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, 0);
            cur_wifi_id--;
            while (cur_wifi_id>=0 && lv_obj_get_child(obj, cur_wifi_id)->class_p == &lv_list_text_class){
                cur_wifi_id--;
            }
            if(cur_wifi_id<0){
                cur_wifi_id = lv_obj_get_child_cnt(obj)-1;
                while (cur_wifi_id>=0 && lv_obj_get_child(obj, cur_wifi_id)->class_p == &lv_list_text_class){
                    cur_wifi_id--;
                }
            }
            if(cur_wifi_id>= 0 ){
                lv_obj_add_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);
                if(cur_wifi_id == lv_obj_get_index(wifi_nearby_obj)+1 || cur_wifi_id == lv_obj_get_index(wifi_save_obj + 1)){
                    lv_obj_scroll_to_view(lv_obj_get_child(obj, 0), LV_ANIM_OFF);
                }else{
                    lv_obj_scroll_to_view(lv_obj_get_child(obj, cur_wifi_id), LV_ANIM_OFF);   
                }
                // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, (void*)1);
            }
        } 
        #ifdef REMOTE_KEY
        else if(key == LV_KEY_DOWN){
        #else
        else if(key == LV_KEY_DOWN || key == LV_KEY_RIGHT){
        #endif
            lv_obj_clear_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);
            // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, 0);
            cur_wifi_id++;
            bool scroll_min = false;
            while (cur_wifi_id< lv_obj_get_child_cnt(obj) && lv_obj_get_child(obj, cur_wifi_id)->class_p == &lv_list_text_class){
                cur_wifi_id++;
            }
            if(cur_wifi_id >= lv_obj_get_child_cnt(obj)){
                cur_wifi_id = 0;
                while (cur_wifi_id < lv_obj_get_child_cnt(obj) && lv_obj_get_child(obj, cur_wifi_id)->class_p == &lv_list_text_class){
                    cur_wifi_id++;
                }
                scroll_min = true;
            }
            if(cur_wifi_id < lv_obj_get_child_cnt(obj)){
                app_log(LL_DEBUG, "CUR ID: %d", cur_wifi_id);
                lv_obj_add_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);

                if(scroll_min){
                    lv_obj_scroll_to_view(lv_obj_get_child(obj, 0), LV_ANIM_OFF);
                }else{
                    lv_obj_scroll_to_view(lv_obj_get_child(obj, cur_wifi_id), LV_ANIM_OFF);
                }
                // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, (void*)1);
            }

        } else if( key == LV_KEY_ENTER){
            _wifi_list_event_handler_process(e);
        }
    } else if(code == LV_EVENT_FOCUSED){
        cur_scr_focused_obj = wifi_lists;
        if(cur_wifi_id>=0 && cur_wifi_id< lv_obj_get_child_cnt(obj) && lv_obj_get_child(obj, cur_wifi_id)->class_p != &lv_list_text_class){
            lv_obj_add_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);
            // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, (void*)1);
            lv_obj_scroll_to_view(lv_obj_get_child(obj, cur_wifi_id), LV_ANIM_OFF);
            return;
        }
        cur_wifi_id = 0;
        while (cur_wifi_id < lv_obj_get_child_cnt(obj) && lv_obj_get_child(obj, cur_wifi_id)->class_p == &lv_list_text_class){
            cur_wifi_id++;
        }

        if(cur_wifi_id<lv_obj_get_child_cnt(obj)){
            lv_obj_add_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);
            // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, (void*)1);
            lv_obj_scroll_to_view(lv_obj_get_child(obj, cur_wifi_id), LV_ANIM_OFF);  
        }else{
            cur_wifi_id = -1;
            lv_group_focus_obj(wifi_onoff);
        }

    } else if(code == LV_EVENT_DEFOCUSED){
        if(cur_wifi_id<0 || cur_wifi_id>=lv_obj_get_child_cnt(obj)){
            return;
        }
        lv_obj_clear_state(lv_obj_get_child(obj, cur_wifi_id), LV_STATE_CHECKED);
        // lv_event_send(lv_obj_get_child(lv_obj_get_child(obj, cur_wifi_id), 1), LV_EVENT_REFRESH, 0);
    }
}

static void saved_wifi_reconn_event_handle(lv_event_t *e){
    lv_obj_t *target = lv_event_get_current_target(e);
    lv_event_code_t code = lv_event_get_code(e); 
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    bool end_handle = false;
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            next_wifi_connect_id = -1;
            end_handle = true;
        }
        else if (key == LV_KEY_ENTER)
        {
            if(lv_msgbox_get_active_btn(target) == 0){
                lv_obj_del(target);
                reconn_msg_box = NULL;
                create_wifi_new_pwd_conne_widget();
            }else if(lv_msgbox_get_active_btn(target) == 1){
                if (next_wifi_connect_id == -1) {
                    // if next_wifi_connect_id >= 0, from saved_wifi_conn_faild_event_handle()
                    next_wifi_connect_id = cur_wifi_id;
                }
                char *ssid = get_list_sub_wifi_ssid(next_wifi_connect_id);
                set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(next_wifi_connect_id), 0), STR_WIFI_CONNING, FONT_NORMAL);
                if (wifi_connect_timeout(sysdata_get_wifi_info(ssid), APP_WIFI_CONNECTING_MAX_TIMEOUT)) {
                    app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
                }
                end_handle = true;
            }
        }
    }else if(code == LV_EVENT_FOCUSED){
        lv_obj_t * btnm = lv_msgbox_get_btns(target);
        lv_btnmatrix_set_selected_btn(btnm, 1);
    }

    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            if(lv_msgbox_get_active_btn(target) == 0){
                lv_obj_del(target);
                reconn_msg_box = NULL;
                create_wifi_new_pwd_conne_widget();
            }else if(lv_msgbox_get_active_btn(target) == 1){
                if (next_wifi_connect_id == -1) {
                    next_wifi_connect_id = cur_wifi_id;
                }
                char *ssid = get_list_sub_wifi_ssid(cur_wifi_id);
                set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_id), 0), STR_WIFI_CONNING, FONT_NORMAL);
                if (wifi_connect_timeout(sysdata_get_wifi_info(ssid), APP_WIFI_CONNECTING_MAX_TIMEOUT)) {
                    app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
                }
                end_handle = true;
            }
        }
    }

    if(end_handle){
        lv_group_focus_obj(wifi_lists);
        lv_obj_del(target);
        reconn_msg_box = NULL;
    }
}

static void saved_wifi_conn_faild_event_handle (lv_event_t *e){
    lv_obj_t *target = lv_event_get_current_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    bool end_handle = false;
    if(code == LV_EVENT_KEY){
        uint16_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_ESC){
            end_handle = true;
            cur_wifi_conning_id = -1;
            cur_conne_p = NULL;
            wifi_is_conning = false;
        }else if(key == LV_KEY_ENTER){
            if(lv_msgbox_get_active_btn(target) == 0){
                char *ssid = get_list_sub_wifi_ssid(cur_wifi_conning_id);
                hccast_wifi_ap_info_t* info = sysdata_get_wifi_info(ssid);
                if(info){
                    if(info->encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE){
                        app_log(LL_NOTICE, "pwd is: %s", sysdata_get_wifi_info(ssid)->pwd);
                        next_wifi_connect_id = cur_wifi_conning_id;
                        cur_wifi_conning_id = -1;
                        wifi_is_conning = false;
                        lv_obj_del(target);
                        reconn_msg_box = create_message_box1(STR_WIFI_RE_ENTER_PWD, STR_PROMPT_YES, STR_PROMPT_NO, saved_wifi_reconn_event_handle, WIFI_RECONN_MSG_BOX_W, WIFI_RECONN_MSG_BOX_H);  
                    }else{
                        wifi_connect(ssid, NULL);
                        end_handle = true;
                    }
                }
            }else if(lv_msgbox_get_active_btn(target) == 1){
                if(cur_wifi_id == cur_wifi_conning_id){
                    if(cur_wifi_id == lv_obj_get_index(wifi_save_obj)+1){
                        cur_wifi_id = 0;
                    }else{
                        cur_wifi_id-=1;
                    }
                }
            
                int i=sysdata_get_wifi_index_by_ssid(get_list_sub_wifi_ssid(cur_wifi_conning_id));
                if(i>=0 && i<MAX_WIFI_SAVE){
                    sysdata_wifi_ap_delete(i);
                }
                lv_obj_del(lv_obj_get_child(wifi_lists, cur_wifi_conning_id));
                cur_wifi_conning_id = -1;
                wifi_is_conning = false;
                end_handle = true;
            }
        }
    }

    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            if(lv_msgbox_get_active_btn(target) == 0){
                char *ssid = get_list_sub_wifi_ssid(cur_wifi_conning_id);
                hccast_wifi_ap_info_t* info = sysdata_get_wifi_info(ssid);
                if(info){
                    if(info->encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE){
                        app_log(LL_NOTICE, "pwd is: %s", sysdata_get_wifi_info(ssid)->pwd);
                        next_wifi_connect_id = cur_wifi_conning_id;
                        cur_wifi_conning_id = -1;
                        wifi_is_conning = false;
                        lv_obj_del(target);
                        reconn_msg_box = create_message_box1(STR_WIFI_RE_ENTER_PWD, STR_PROMPT_YES, STR_PROMPT_NO, saved_wifi_reconn_event_handle, WIFI_RECONN_MSG_BOX_W, WIFI_RECONN_MSG_BOX_H);  
                    }else{
                        wifi_connect(ssid, NULL);
                        end_handle = true;
                    }
                }
            }else if(lv_msgbox_get_active_btn(target) == 1){
                if(cur_wifi_id == cur_wifi_conning_id){
                    if(cur_wifi_id == lv_obj_get_index(wifi_save_obj)+1){
                        cur_wifi_id = 0;
                    }else{
                        cur_wifi_id-=1;
                    }
                }
            
                int i=sysdata_get_wifi_index_by_ssid(get_list_sub_wifi_ssid(cur_wifi_conning_id));
                if(i>=0 && i<MAX_WIFI_SAVE){
                    sysdata_wifi_ap_delete(i);
                }
                lv_obj_del(lv_obj_get_child(wifi_lists, cur_wifi_conning_id));
                cur_wifi_conning_id = -1;
                wifi_is_conning = false;
                end_handle = true;
            }
        }
    }

    if(end_handle){
        lv_group_focus_obj(wifi_lists);
        lv_obj_del(target);
        reconn_msg_box = NULL;
    }
}

static void win_wifi_control(void* arg1, void* arg2){
    (void)arg2;
    control_msg_t *ctl_msg = (control_msg_t*)arg1;

    if (projector_get_some_sys_param(P_WIFI_ONOFF) == 0)
    {
        if (ctl_msg->msg_type != MSG_TYPE_NETWORK_WIFI_DISCONNECTED)
        {
            return;
        }
    }

    switch (ctl_msg->msg_type)
    {
    case MSG_TYPE_NETWORK_WIFI_SCAN_DONE:
    {
        int i = 0;
        int quality = 0;
        void *img = NULL;
        hudi_list_node_t *list_node = NULL;
        wifi_scan_info_t *node = NULL;
        hccast_wifi_ap_info_t *res = NULL;
        wifi_list_mutex_lock();
        if(g_wifi_scan_list == NULL)
        {
            wifi_list_mutex_unlock();
            return;
        }
        hudi_list_iterator_t *it = hudi_list_iterator_new(g_wifi_scan_list, HUDI_LIST_HEAD);
        for(list_node = hudi_list_iterator_next(it); list_node != NULL; list_node = hudi_list_iterator_next(it)){
            i++;
            node = (wifi_scan_info_t *)list_node->val;
            res = &node->res;
            quality = res->quality;
            img = wifi_quality_to_img(quality);
            app_log(LL_INFO, "ssid: %s, quality: %d", res->ssid, res->quality);
            if(res->encryptMode == HCCAST_WIFI_ENCRYPT_MODE_NONE){
                create_list_sub_wifi_btn_obj0(wifi_lists, img, res->ssid, STR_NONE);
            }else{
                create_list_sub_wifi_btn_obj(wifi_lists, img, res->ssid);
            }
        }
        hudi_list_iterator_destroy(it);
        wifi_list_mutex_unlock();

        if(timer_scan){
            lv_timer_pause(timer_scan);
            lv_timer_del(timer_scan);
            timer_scan = NULL;
        }
        lv_obj_set_style_text_align(searching_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text_fmt(searching_label, "%d", i);
        network_cur_wifi_quality_update();
        update_saved_wifi_list();
        if(scan_type == WIFI_SCAN_ONOFF || scan_type == WIFI_SCAN_ENTER){
            for(i = 0; i<sysdata_get_saved_wifi_count(); i++){
                if(sysdata_wifi_ap_get_auto(i)){
                    saved_wifi_sig_strength_max_id = i;
                    break;
                }
            }
            if(saved_wifi_sig_strength_max_id>=0 && saved_wifi_sig_strength_max_id<MAX_WIFI_SAVE){
                hccast_wifi_ap_info_t *info = sysdata_get_wifi_info_by_index(saved_wifi_sig_strength_max_id);
                if(!cur_conne_p && info && info->quality>=0){
                    next_wifi_connect_id = saved_wifi_sig_strength_max_id+lv_obj_get_index(wifi_save_obj)+1;
                    app_log(LL_NOTICE, "connect ssid : %s next_wifi_connect_id : %d", info->ssid, next_wifi_connect_id);
                    if (cur_wifi_id == next_wifi_connect_id) {
                        slave_scr_clear();
                    }
                    set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(next_wifi_connect_id), 0), STR_WIFI_CONNING, FONT_NORMAL);
                    if (wifi_connect_timeout(info, APP_WIFI_CONNECTING_MAX_TIMEOUT)) {
                        app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
                    }
                }
            }   
            saved_wifi_sig_strength_max_id=-1;
            scan_type = WIFI_SCAN_SEARCH;
        }
        break;
    }
    case MSG_TYPE_NETWORK_WIFI_GETIP_FAIL:
    {
        app_log(LL_NOTICE, "%s %d\n", __func__, ctl_msg->msg_type);
        if (disconnect_box) {
            if (conn_type == WIFI_CONN_HIDDEN)
                lv_group_focus_obj(wifi_add);
            else
                lv_group_focus_obj(wifi_lists);
            lv_obj_del(disconnect_box);
            disconnect_box = NULL;
        }
        is_reconn = false;
        if(conn_type == WIFI_CONN_NORMAL && cur_wifi_conning_id < 0){
            return; /*A connection that is not initiated by a web interface operation, Not processed*/
        }
        if(conn_type == WIFI_CONN_NORMAL){
            lv_obj_t *label;
            if(cur_wifi_conning_id>(int)lv_obj_get_index(wifi_nearby_obj)){
                hudi_list_node_t *list_node = NULL;
                int wifi_list_index = cur_wifi_conning_id - lv_obj_get_index(wifi_nearby_obj) - 1;
                lv_obj_del(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0));
                label = lv_label_create(get_list_sub_wifi_status_obj(cur_wifi_conning_id));
                lv_obj_center(label);
                lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER,0);
                lv_obj_set_style_text_color(label, lv_color_white(), 0);
                wifi_list_mutex_lock();
                list_node = hudi_list_at(g_wifi_scan_list, wifi_list_index);
                hudi_list_remove(g_wifi_scan_list, list_node);
                wifi_list_mutex_unlock();
            }else{
                label = lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id),0);
            }
            set_label_text2(label, STR_BT_SAVED, FONT_NORMAL);
            lv_obj_move_to_index(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), lv_obj_get_index(wifi_save_obj) + 1);

            if(cur_wifi_id == cur_wifi_conning_id){
                cur_wifi_id = lv_obj_get_index(wifi_save_obj) + 1;
            }else if(cur_wifi_id<cur_wifi_conning_id){
                cur_wifi_id+=1;
            }
            cur_wifi_conning_id=-1;
        }else if(conn_type == WIFI_CONN_HIDDEN){
            lv_obj_t * sub_list = create_list_sub_wifi_btn_obj0(wifi_lists, &wifi4, cur_conne_p->ssid, STR_BT_SAVED);
            lv_obj_move_to_index(sub_list, lv_obj_get_index(wifi_save_obj) + 1);
            cur_wifi_id = lv_obj_get_index(wifi_save_obj) + 1;
            conn_type = WIFI_CONN_NORMAL;
        }
        wifi_msgbox_msg_open(STR_GET_IP_FAIL, 3000, NULL, NULL);
        lv_obj_scroll_to_view(lv_obj_get_child(wifi_lists, 0), LV_ANIM_OFF);
        
        update_saved_wifi_list();
        wifi_is_conning = false;
        break;
    }
    case MSG_TYPE_NETWORK_WIFI_CONNECTED:
        app_log(LL_NOTICE, "%s %d\n", __func__, ctl_msg->msg_type);
        if (disconnect_box) {
            if (conn_type == WIFI_CONN_HIDDEN)
                lv_group_focus_obj(wifi_add);
            else
                lv_group_focus_obj(wifi_lists);
            lv_obj_del(disconnect_box);
            disconnect_box = NULL;
        }
        is_reconn = false;
        if(conn_type == WIFI_CONN_NORMAL && cur_wifi_conning_id < 0){
            return; /*A connection that is not initiated by a web interface operation, Not processed*/
        }
        if(cur_conne_p && lv_obj_get_index(wifi_save_obj)>0){//之前有连接的wifi
            int i;
            if ((i=sysdata_check_ap_saved(cur_conne_p)) >= 0)
            {
                //language_choose_add_label1(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 2), 0), );

                hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(i); /*wifi_limited icon clear*/
                int quality = res->quality;
                void *img = wifi_quality_to_img(quality);
                lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);
                if(cur_wifi_id == 0){
                    cur_wifi_id = lv_obj_get_index(wifi_save_obj);
                }
            }
            set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 2), 0), STR_BT_SAVED, FONT_NORMAL);
            lv_obj_add_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_to_index(lv_obj_get_child(wifi_lists, 0), lv_obj_get_index(wifi_save_obj));
        }

        /*update connected wifi quality icon*/
        network_cur_wifi_quality_update();
        hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(0);
        int quality = res->quality;
        void *img = wifi_quality_to_img(quality);

        if(conn_type == WIFI_CONN_NORMAL){
            lv_obj_t *label;
            if(cur_wifi_conning_id>(int)lv_obj_get_index(wifi_nearby_obj)){
                hudi_list_node_t *list_node = NULL;
                int wifi_list_index = cur_wifi_conning_id - lv_obj_get_index(wifi_nearby_obj) - 1;
                lv_obj_del(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0));
                label = lv_label_create(get_list_sub_wifi_status_obj(cur_wifi_conning_id));
                lv_obj_center(label);
                lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER,0);
                lv_obj_set_style_text_color(label, lv_color_white(), 0);
                wifi_list_mutex_lock();
                memcpy(&cur_conne, &cur_wifi_conning_node.res, sizeof(hccast_wifi_ap_info_t));
                cur_conne_p = &cur_conne;
                list_node = hudi_list_at(g_wifi_scan_list, wifi_list_index);
                hudi_list_remove(g_wifi_scan_list, list_node);
                wifi_list_mutex_unlock();
            }else{
                app_log(LL_DEBUG, "id:%d, ssid:%s", cur_wifi_conning_id, lv_label_get_text(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 1)));
                hccast_wifi_ap_info_t *info = sysdata_get_wifi_info(get_list_sub_wifi_ssid(cur_wifi_conning_id));
                if(info){
                    memcpy(&cur_conne, info, sizeof(hccast_wifi_ap_info_t));
                    cur_conne_p = &cur_conne;
                }
                label = lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id),0);
            }
            set_label_text2(label, STR_BT_CONN, FONT_NORMAL);
            lv_obj_clear_flag(get_list_sub_wifi_prompt_obj(cur_wifi_conning_id), LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_to_index(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 0);
            lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);

            if(cur_wifi_id == cur_wifi_conning_id){
                cur_wifi_id=0;
            }else if(cur_wifi_id<cur_wifi_conning_id){
                cur_wifi_id+=1;
            }
            cur_wifi_conning_id=-1;

            // lv_btnmatrix_get_selected_btn(btns, 0);

        }else if(conn_type == WIFI_CONN_HIDDEN){
            memcpy(&cur_conne, &hidden_ap_info, sizeof(hccast_wifi_ap_info_t));
            cur_conne_p = &cur_conne;
            lv_obj_t * sub_list = create_list_sub_wifi_btn_obj0(wifi_lists, img, cur_conne_p->ssid, STR_BT_CONN);
            lv_obj_move_to_index(sub_list, 0);
            lv_obj_clear_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
            cur_wifi_id = 0;
            conn_type = WIFI_CONN_NORMAL;
            // create_message_box(api_rsc_string_get(STR_WIFI_CONN_SUCCESS));
        }

        lv_obj_scroll_to_view(lv_obj_get_child(wifi_lists, 0), LV_ANIM_OFF);
        update_saved_wifi_list();

        wifi_is_conning = false;
        sleep(1);

        break;
    case MSG_TYPE_NETWORK_WIFI_MAY_LIMITED:
        if(lv_obj_get_index(wifi_save_obj)>0)
            lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), &wifi_limited);
        break;
    case MSG_TYPE_NETWORK_WIFI_CONNECT_FAIL:
    case MSG_TYPE_NETWORK_WIFI_DISCONNECTED:
        if (disconnect_box)
        {
            if (conn_type == WIFI_CONN_HIDDEN)
                lv_group_focus_obj(wifi_add);
            else
                lv_group_focus_obj(wifi_lists);
            lv_obj_del(disconnect_box);
            disconnect_box = NULL;
        }
        slave_scr_clear();
        if(lv_obj_get_index(wifi_save_obj)>0){
            if(cur_conne_p && sysdata_check_ap_saved(cur_conne_p)>=0){
                hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(0); /*wifi_limited icon clear*/
                int quality = res->quality;
                void *img = wifi_quality_to_img(quality);
                lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);
                set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 2), 0), STR_BT_SAVED, FONT_NORMAL);

                if(cur_wifi_id==0){
                    cur_wifi_id = lv_obj_get_index(wifi_save_obj);
                }
                lv_obj_add_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
                if(show_ip_widget){
                    lv_obj_del(show_ip_widget);
                    show_ip_widget = NULL;
                    lv_group_focus_obj(wifi_lists);
                }
                lv_obj_move_to_index(lv_obj_get_child(wifi_lists, 0), lv_obj_get_index(wifi_save_obj));

            }
        }
        if (ctl_msg->msg_type == MSG_TYPE_NETWORK_WIFI_CONNECT_FAIL){
            if(cur_wifi_conning_id>(int)lv_obj_get_index(wifi_nearby_obj)){
                if(cur_wifi_conning_node.res.encryptMode == HCCAST_WIFI_ENCRYPT_MODE_NONE){
                    set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0), STR_NONE, FONT_NORMAL);
                    lv_label_set_text(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0),"");
                }else{
                    lv_obj_del(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0));
                    lv_obj_t *img = lv_img_create(get_list_sub_wifi_status_obj(cur_wifi_conning_id));
                    lv_img_set_src(img, &pwd_icon);
                    lv_obj_center(img);
                }
                wifi_msgbox_msg_open(STR_WIFI_CONNECT_ERR, 3000, NULL, NULL);
            }else if(cur_wifi_conning_id>(int)lv_obj_get_index(wifi_save_obj)){
                /*The reconnection failure of the saved list will no longer trigger the reconnection and will only generate a pop-up window once*/
                if(!hccast_wifi_mgr_is_connecting()){
                    set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0), STR_BT_SAVED, FONT_NORMAL);
                    reconn_msg_box = create_message_box1(STR_WIFI_CONNECT_ERR, STR_BT_MAKE_CONN, STR_BT_DELETE, saved_wifi_conn_faild_event_handle, \
                                                         STR_WIFI_CONNECT_ERR_MSG_BOX_W,STR_WIFI_CONNECT_ERR_MSG_BOX_H);
                    is_reconn = false;
                }
                return;
            }
        }else if(ctl_msg->msg_type == MSG_TYPE_NETWORK_WIFI_DISCONNECTED){
            if((cur_wifi_conning_id>(int)lv_obj_get_index(wifi_save_obj)) && (cur_wifi_conning_id<(int)lv_obj_get_index(wifi_nearby_obj))){
                wifi_msgbox_msg_open(STR_WIFI_CONNECT_ERR, 3000, NULL, NULL);
                set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0), STR_BT_SAVED, FONT_NORMAL);
            }
        }

        cur_wifi_conning_id=-1;
        cur_conne_p = NULL;
        conn_type = WIFI_CONN_NORMAL;
        wifi_is_conning = false;

        if(is_reconn){
            is_reconn = false;
            if(lv_obj_get_index(wifi_nearby_obj) - lv_obj_get_index(wifi_save_obj) > 2){
                sleep(1);
                conn_type = WIFI_CONN_NORMAL;
                next_wifi_connect_id = lv_obj_get_index(wifi_save_obj) + 2;
                char *ssid = get_list_sub_wifi_ssid(next_wifi_connect_id);
                set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(next_wifi_connect_id), 0), STR_WIFI_CONNING, FONT_NORMAL);
                if (wifi_connect_timeout(sysdata_get_wifi_info(ssid), APP_WIFI_CONNECTING_MAX_TIMEOUT)) {
                    app_log(LL_ERROR, " error %s() %d", __func__, __LINE__);
                }
            }
        }

        break;
    case MSG_TYPE_USB_WIFI_PLUGOUT:
        //exit to main menu.
        change_screen(SCREEN_CHANNEL_MAIN_PAGE);
        break;
    case MSG_TYPE_NETWORK_WIFI_RECONNECTE:
        is_reconn = true;
        slave_scr_clear();
        if (lv_obj_get_index(wifi_save_obj) > 0)
        {
            cur_wifi_conning_id = 1;
            if (cur_wifi_id == 0)
            {
                cur_wifi_id = cur_wifi_conning_id;
            }
            hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(0); /*wifi_limited icon clear*/
            int quality = res->quality;
            void *img = wifi_quality_to_img(quality);
            lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);
            lv_obj_add_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
            set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(0), 0), STR_WIFI_CONNING, FONT_NORMAL);
            lv_obj_move_to_index(lv_obj_get_child(wifi_lists, 0), lv_obj_get_index(wifi_save_obj));
        }
        break;
    case MSG_TYPE_NETWORK_WIFI_RECONNECTED:
        is_reconn = false;
        break;
    case MSG_TYPE_NETWORK_WIFI_CONNECTING:
        if (!m_wifi_detect_ready && !wifi_is_conning)
        {
            conn_type = WIFI_CONN_NORMAL;
            int i = 0;
            if (lv_obj_get_child_cnt(wifi_lists) <= 2){
                for (hccast_wifi_ap_info_t * res = sysdata_get_wifi_info_by_index(i); res != NULL; res = sysdata_get_wifi_info_by_index(++i)){
                    int quality = res->quality;
                    void *img = wifi_quality_to_img(quality);
                    if (strcmp(res->ssid, app_get_connecting_ssid()) == 0){
                        lv_obj_t *obj = create_list_sub_wifi_btn_obj0(wifi_lists, &wifi4, app_get_connecting_ssid(), STR_WIFI_CONNING);
                        lv_obj_move_to_index(obj, lv_obj_get_index(wifi_nearby_obj));
                        cur_wifi_conning_id = lv_obj_get_index(obj);
                    }
                    else if (quality < 0){
                        app_log(LL_NOTICE, "don't show ssid : %s", res->ssid);
                        continue;
                    }
                    else{
                        lv_obj_t *obj = create_list_sub_wifi_btn_obj0(wifi_lists, img, res->ssid, STR_BT_SAVED);
                        lv_obj_move_to_index(obj, lv_obj_get_index(wifi_nearby_obj));
                    }
                }
            }
            else{
                int start_idx = lv_obj_get_index(wifi_save_obj) + 1;
                for(i = start_idx; i < lv_obj_get_index(wifi_nearby_obj); i++){
                    if (strcmp(get_list_sub_wifi_ssid(i), app_get_connecting_ssid()) == 0){
                        lv_obj_t *obj = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, i), 2), 0);
                        app_log(LL_DEBUG, "%s %s", get_list_sub_wifi_ssid(i), app_get_connecting_ssid());
                        lv_label_set_text(obj,(char *)api_rsc_string_get(STR_WIFI_CONNING));
                        cur_wifi_conning_id = i;
                        wifi_is_conning = 1;
                        break;
                    }
                }

                if (!wifi_is_conning){
                    int index=sysdata_get_wifi_index_by_ssid(app_get_connecting_ssid());
                    if (index >= 0)
                    {
                        hccast_wifi_ap_info_t * res = sysdata_get_wifi_info_by_index(i);
                        lv_obj_t *obj = create_list_sub_wifi_btn_obj0(wifi_lists, &wifi4, app_get_connecting_ssid(), STR_WIFI_CONNING);
                        lv_obj_move_to_index(obj, lv_obj_get_index(wifi_save_obj) + 1);
                        cur_wifi_conning_id = lv_obj_get_index(obj);
                    }
                }
            }

            wifi_is_conning = 1;
            m_wifi_detect_ready = 1;
            app_log(LL_NOTICE, "%s MSG_TYPE_NETWORK_WIFI_CONNECTING", __func__);
        }

        break;
    case MSG_TYPE_NETWORK_WIFI_STATUS_UPDATE:
    {
        int i = 0;
        if (m_wifi_detect_ready == 0){
            m_wifi_detect_ready = 1;
            wifi_msgbox_msg_close();
            if (lv_obj_get_child_cnt(wifi_lists) <= 2){
                for (hccast_wifi_ap_info_t * res = sysdata_get_wifi_info_by_index(i); res != NULL; res = sysdata_get_wifi_info_by_index(++i)){
                    int quality = res->quality;
                    void *img = wifi_quality_to_img(quality);
                    lv_obj_t *obj = create_list_sub_wifi_btn_obj0(wifi_lists, img, res->ssid, STR_BT_SAVED);
                    lv_obj_move_to_index(obj, lv_obj_get_index(wifi_nearby_obj));
                }
            }

            if (i == 0){
                wifi_msgbox_msg_open(STR_WIFI_DEV_DETECT_OK, 2000, NULL, NULL);
            }
        }   
        
        break;
    }
    case MSG_TYPE_NETWORK_WIFI_INIT_DONE:
        wifi_msgbox_msg_open(STR_WIFI_DEV_DETECT_OK, 2000, NULL, NULL);
        break;
    default:
        break;
    }
}

static void wifi_scan_task(void* parm){
    hccast_wifi_scan_result_t *scan_res = (hccast_wifi_scan_result_t *)calloc(1, sizeof(hccast_wifi_scan_result_t));
    int ret = 0;
    int i = 0;
    ret = hccast_wifi_mgr_scan(scan_res);
    if(ret != 0){
        if(ret == HCCAST_WIFI_ERR_CMD_WPAS_NO_RUN){
            wifi_msgbox_msg_open(STR_WIFI_NOT_READY, 3000, NULL, NULL);
        }else{
            app_log(LL_WARNING, "%s:%d: hccast_wifi_mgr_scan failed, ret=%d\n", __func__, __LINE__, ret);
        }
    }

    free(scan_res);
    if (ret != HCCAST_WIFI_ERR_USER_ABORT){
        wifi_is_scaning = false;
    }
#ifdef __HCRTOS__
    vTaskDelete(NULL);
#endif
}


static void seaching_timer_handle(lv_timer_t* t){
    static int i = 0;

    if (!wifi_is_scaning){
        i = 0;
        lv_timer_del(t);
        timer_scan = NULL;
        if (searching_label){
            lv_label_set_text(searching_label, "");
        }
        return;
    }

    i = (++i) % 4;
    char *dot_str = i == 0 ? " " : i == 1 ? "." : i==2 ? ".." : "...";
    if (searching_label){
        lv_label_set_text_fmt(searching_label, "%s%s", (char*)api_rsc_string_get(STR_WIFI_SEARCHING), dot_str);
    }
}

int projector_wifi_scan(){
    if (wifi_is_scaning) {
        return -1;
    }
    if (wifi_is_conning || is_reconn) {
        hccast_wifi_mgr_op_abort();
        app_wifi_enable_ip_get(0);
        wifi_is_conning = false;
        is_reconn = false;
        if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id != lv_obj_get_index(wifi_save_obj)) {
            set_label_text2(lv_obj_get_child(get_list_sub_wifi_status_obj(cur_wifi_conning_id), 0), STR_BT_SAVED, FONT_NORMAL);
        }
        cur_wifi_conning_id = -1;
        if (lv_obj_get_index(wifi_save_obj) > 0) {
            hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(0); /*wifi_limited icon clear*/
            int quality = res->quality;
            void *img = wifi_quality_to_img(quality);
            lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);
            set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 2), 0), STR_BT_SAVED, FONT_NORMAL);

            if (cur_wifi_id == 0) {
                cur_wifi_id = lv_obj_get_index(wifi_save_obj);
            }
            lv_obj_add_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
            if (show_ip_widget) {
                lv_obj_del(show_ip_widget);
                show_ip_widget = NULL;
                lv_group_focus_obj(wifi_lists);
            }
            lv_obj_move_to_index(lv_obj_get_child(wifi_lists, 0), lv_obj_get_index(wifi_save_obj));
        }
    }

    app_wifi_switch_work_mode(WIFI_MODE_STATION);

    if (cur_wifi_id >= lv_obj_get_index(wifi_nearby_obj)){
        cur_wifi_id = -1;
    }

    int size = lv_obj_get_child_cnt(wifi_lists);
    int j = lv_obj_get_index(wifi_nearby_obj)+1;
    for(int i = j; i<size; i++){
        app_log(LL_DEBUG, "%d/%d",size, i);
        lv_obj_del(lv_obj_get_child(wifi_lists, j));
    }

    wifi_is_scaning = true;
    lv_obj_set_style_text_align(searching_label, LV_TEXT_ALIGN_LEFT, 0);
    if(!timer_scan){
        timer_scan = lv_timer_create(seaching_timer_handle, 300, NULL);
        seaching_timer_handle(timer_scan);
        lv_timer_reset(timer_scan);
    }
    wifi_list_mutex_lock();
    wifi_list_destroy();
    wifi_list_mutex_unlock();
#ifdef __HCRTOS__
    xTaskCreate(wifi_scan_task, "wifi scan", 0x2000, NULL, portPRI_TASK_NORMAL, NULL);
#else
    pthread_t thread_id = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
    pthread_create(&thread_id, &attr, wifi_scan_task, NULL);
    pthread_attr_destroy(&attr);
#endif

    return 0;
}

static void *wifi_connect_task(void *parm)
{
    int ret = 0;
    wifi_connect_info_t *connect_info = (wifi_connect_info_t *)parm;

    while (g_wifi_thread_running)
    {
        if (app_wifi_connecting_status_get() == false)
        {
            break;
        }
        usleep(100 * 1000);
    }

    if (g_wifi_thread_running)
    {    
        ret = app_wifi_reconnect(connect_info->res, connect_info->timeout);
        if (ret == 0)
        {
            wifi_is_conning = true;
        }
        else
        {
            app_log(LL_ERROR, "%s() %d : ret = %d\n", __func__, __LINE__, ret);
        }
    }
    free(connect_info);
}

static int wifi_connect_timeout(hccast_wifi_ap_info_t *wifi_ap, int timeout) // need next_wifi_connect_id
{
    if (next_wifi_connect_id < 0 && conn_type == WIFI_CONN_NORMAL)
    {
        return -1;
    }

    if (lv_obj_get_index(wifi_save_obj) > 0)
    {
        cur_conne_p = NULL;
        hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(0); /*wifi_limited icon clear*/
        int quality = res->quality;
        void *img = wifi_quality_to_img(quality);
        lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);
        set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 2), 0), STR_BT_SAVED, FONT_NORMAL);

        if (next_wifi_connect_id == 0)
        {
            next_wifi_connect_id = lv_obj_get_index(wifi_save_obj);
        }
        lv_obj_add_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
        if (show_ip_widget)
        {
            lv_obj_del(show_ip_widget);
            show_ip_widget = NULL;
            lv_group_focus_obj(wifi_lists);
        }
        lv_obj_move_to_index(lv_obj_get_child(wifi_lists, 0), lv_obj_get_index(wifi_save_obj));
    }

    app_log(LL_NOTICE, "%s() %d wifi_is_conning = %d, next_wifi_connect_id = %d, cur_wifi_conning_id = %d\n", __func__, __LINE__, wifi_is_conning, next_wifi_connect_id, cur_wifi_conning_id);

    if ((next_wifi_connect_id != cur_wifi_conning_id) && (cur_wifi_conning_id != -1))
    {
        if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id != lv_obj_get_index(wifi_save_obj))
        {
            set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0), STR_BT_SAVED, FONT_NORMAL);
        }
        else if (cur_wifi_conning_id > lv_obj_get_index(wifi_nearby_obj))
        {
            lv_obj_del(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0));
            if (cur_wifi_conning_node.res.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE)
            {
                lv_obj_t *img = lv_img_create(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2));
                lv_obj_center(img);
                lv_img_set_src(img, &pwd_icon);
            }
        }
    }

    if (wifi_is_scaning || wifi_is_conning || is_reconn)
    {
        hccast_wifi_mgr_op_abort();
        if (wifi_is_conning || is_reconn)
        {
            app_wifi_enable_ip_get(0);
        }
        wifi_is_scaning = false;
        wifi_is_conning = false;
        is_reconn = false;
    }

    cur_wifi_conning_id = next_wifi_connect_id;
    next_wifi_connect_id = -1;

    wifi_connect_info_t *connect_info = (wifi_connect_info_t *)malloc(sizeof(wifi_connect_info_t));
    if (NULL == connect_info)
    {
        app_log(LL_ERROR, "%s malloc ap_info fail\n", __func__);
        return -1;
    }
    memset(connect_info, 0, sizeof(wifi_connect_info_t));
    connect_info->timeout = timeout;
    connect_info->res = wifi_ap;

    wifi_list_mutex_lock();
    if (g_connect_tid)
    {
        g_wifi_thread_running = false;
        pthread_join(g_connect_tid, NULL);
        g_connect_tid = 0;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    g_wifi_thread_running = true;
    if (pthread_create(&g_connect_tid, &attr, wifi_connect_task, (void*)connect_info) != 0)
    {
        free(connect_info);
        g_wifi_thread_running = false;
        app_log(LL_ERROR, "%s pthread_create error.\n", __func__);
        pthread_attr_destroy(&attr);
        wifi_list_mutex_unlock();
        return -1;
    }
    pthread_attr_destroy(&attr);
    wifi_list_mutex_unlock();

    return 0;
}

static int wifi_connect(char *ssid , char *pwd)
{
    app_log(LL_NOTICE, "CONNECTION");

    int time_out = 0;
    int wifi_list_index = 0;
    hudi_list_node_t *list_node = NULL;
    hccast_wifi_ap_info_t *ap_info = NULL;
    wifi_scan_info_t *wifi_list_info = NULL;
    wifi_scan_info_t last_wifi_list_info;
    last_wifi_list_info = cur_wifi_conning_node;
    next_wifi_connect_id = cur_wifi_id;

    if ((next_wifi_connect_id>lv_obj_get_index(wifi_save_obj) && next_wifi_connect_id<lv_obj_get_index(wifi_nearby_obj)) || next_wifi_connect_id==-1) // -1表示打开wifi后自动连接
    {
        ap_info = sysdata_get_wifi_info(ssid);
        time_out = APP_WIFI_CONNECTING_MAX_TIMEOUT;
        if(!ap_info)
        {
            return -1;
        }
    }
    else if (next_wifi_connect_id > (int)lv_obj_get_index(wifi_nearby_obj))
    {
        wifi_list_index = next_wifi_connect_id - lv_obj_get_index(wifi_nearby_obj) - 1;
        wifi_list_mutex_lock();
        if (g_wifi_scan_list == NULL)
        {
            wifi_list_mutex_unlock();
            return -1;
        }
        list_node = hudi_list_at(g_wifi_scan_list, wifi_list_index);
        memset(&cur_wifi_conning_node, 0, sizeof(wifi_scan_info_t));
        memcpy(&cur_wifi_conning_node, (wifi_scan_info_t *)list_node->val, sizeof(wifi_scan_info_t));
        wifi_list_mutex_unlock();
        ap_info = &cur_wifi_conning_node.res;
        time_out = cur_wifi_conning_node.same_wifi_num * APP_WIFI_CONNECTING_TIMEOUT;
        app_log(LL_INFO, "same_wifi_num : %d", cur_wifi_conning_node.same_wifi_num);
        if(!(ap_info->encryptMode == HCCAST_WIFI_ENCRYPT_MODE_NONE)){
            strcpy(ap_info->pwd, pwd); 
        }
    }
    else if (next_wifi_connect_id == lv_obj_get_index(wifi_save_obj) || next_wifi_connect_id == lv_obj_get_index(wifi_nearby_obj))
    {
        return -1;
    }
    else if (next_wifi_connect_id>=lv_obj_get_child_cnt(wifi_lists))
    {
        return -1;
    }

    if (lv_obj_get_index(wifi_save_obj) > 0)
    {
        cur_conne_p = NULL;
        hccast_wifi_ap_info_t *res = sysdata_get_wifi_info_by_index(0); /*wifi_limited icon clear*/
        int quality = res->quality;
        void *img = wifi_quality_to_img(quality);
        lv_img_set_src(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 0), img);
        set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, 0), 2), 0), STR_BT_SAVED, FONT_NORMAL);

        if (next_wifi_connect_id == 0)
        {
            next_wifi_connect_id = lv_obj_get_index(wifi_save_obj);
        }
        lv_obj_add_flag(get_list_sub_wifi_prompt_obj(0), LV_OBJ_FLAG_HIDDEN);
        if (show_ip_widget)
        {
            lv_obj_del(show_ip_widget);
            show_ip_widget = NULL;
            lv_group_focus_obj(wifi_lists);
        }
        lv_obj_move_to_index(lv_obj_get_child(wifi_lists, 0), lv_obj_get_index(wifi_save_obj));
    }

    app_log(LL_NOTICE, "%s() %d wifi_is_conning = %d, next_wifi_connect_id = %d, cur_wifi_conning_id = %d\n", __func__, __LINE__, wifi_is_conning, next_wifi_connect_id, cur_wifi_conning_id);

    if ((next_wifi_connect_id != cur_wifi_conning_id) && (cur_wifi_conning_id != -1))
    {
        if (cur_wifi_conning_id < lv_obj_get_index(wifi_nearby_obj) && cur_wifi_conning_id != lv_obj_get_index(wifi_save_obj))
        {
            set_label_text2(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0), STR_BT_SAVED, FONT_NORMAL);
        }
        else if (cur_wifi_conning_id > lv_obj_get_index(wifi_nearby_obj))
        {
            lv_obj_del(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2), 0));
            if (last_wifi_list_info.res.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_NONE)
            {
                lv_obj_t *img = lv_img_create(lv_obj_get_child(lv_obj_get_child(wifi_lists, cur_wifi_conning_id), 2));
                lv_obj_center(img);
                lv_img_set_src(img, &pwd_icon);
            }
        }
    }

    if (wifi_is_scaning || wifi_is_conning || is_reconn)
    {
        hccast_wifi_mgr_op_abort();
        if (wifi_is_conning || is_reconn)
        {
            app_wifi_enable_ip_get(0);
        }
        wifi_is_scaning = false;
        wifi_is_conning = false;
        is_reconn = false;
    }

    ap_info->keyIdx = 1;

    if (lv_obj_is_valid(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, next_wifi_connect_id), 2), 0)))
    {
        lv_obj_del(lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(wifi_lists, next_wifi_connect_id), 2), 0));
    }
    lv_obj_t *label = lv_label_create(lv_obj_get_child(lv_obj_get_child(wifi_lists, next_wifi_connect_id), 2));
    lv_obj_center(label);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER,0);
    set_label_text2(label, STR_WIFI_CONNING, FONT_NORMAL);

    cur_wifi_conning_id = next_wifi_connect_id;
    next_wifi_connect_id = -1;

    if(time_out > APP_WIFI_CONNECTING_MAX_TIMEOUT)
        time_out = APP_WIFI_CONNECTING_MAX_TIMEOUT;
    app_log(LL_DEBUG, "time_out : %d", time_out);

    wifi_connect_info_t *connect_info = (wifi_connect_info_t *)malloc(sizeof(wifi_connect_info_t));
    if (NULL == connect_info)
    {
        app_log(LL_ERROR, "%s malloc ap_info fail\n", __func__);
        return -1;
    }
    memset(connect_info, 0, sizeof(wifi_connect_info_t));
    connect_info->timeout = time_out;
    connect_info->res = ap_info;

    wifi_list_mutex_lock();
    if (g_connect_tid)
    {
        g_wifi_thread_running = false;
        pthread_join(g_connect_tid, NULL);
        g_connect_tid = 0;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    g_wifi_thread_running = true;
    if (pthread_create(&g_connect_tid, &attr, wifi_connect_task, (void*)connect_info) != 0)
    {
        free(connect_info);
        g_wifi_thread_running = false;
        app_log(LL_ERROR, "%s pthread_create error.\n", __func__);
        pthread_attr_destroy(&attr);
        wifi_list_mutex_unlock();
        return -1;
    }
    pthread_attr_destroy(&attr);
    wifi_list_mutex_unlock();

    return 0;
}



int projector_wifi_init(void)
{

    return 0;
}

int projector_wifi_exit(void)
{
    hccast_wifi_mgr_uninit();

    return 0;
}
#endif

