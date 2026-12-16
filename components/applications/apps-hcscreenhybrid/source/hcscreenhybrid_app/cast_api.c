/**
 * @file cast_api.c
 * @author your name (you@domain.com)
 * @brief hichip cast api
 * @version 0.1
 * @date 2022-01-21
 *
 * @copyright Copyright (c) 2022
 *
 */


#include <stdbool.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <net/if.h>
#include <time.h>
#include <pthread.h>

#include <hccast/hccast_scene.h>
#include <hcuapi/dis.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <hcuapi/snd.h>
#include <hccast/hccast_net.h>
#ifdef SUPPORT_UM_SLAVE
#include <kernel/drivers/hcusb.h>
#endif
#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
#include <kernel/drivers/avinit.h>
#endif

#include "com_api.h"
#include "osd_com.h"
#include "cast_api.h"
#include "data_mgr.h"
#include "app_log.h"
#include "network_api.h"

#ifdef HID_SUPPORT
#include "mira_uibc.h"
#include "usb_hid.h"
#include "cast_hid.h"
#include "hc_evdev.h"
#include <hidalgo/hccast_hid.h>
#include <hudi/hudi_bluetooth.h>
#endif

#define CAST_SERVICE_NAME               "HCcast"
#define CAST_AIRCAST_SERVICE_NAME       "HCcast"
#define CAST_DLNA_FIRENDLY_NAME         "HCcast"
#define CAST_MIRACAST_NAME              "HCcast"

#define UUID_HEADER "HCcast"
//#define CAST_PHOTO_DETECT

static bool m_um_is_demo = false;
static bool m_hid_is_demo = false;
static bool m_hidm_is_demo = false;
static bool m_air_is_demo = false;
static bool m_dial_is_demo = false;
static bool m_airp2p_is_demo = false;
static int m_cast_photo_detect_en = 0;
static char m_mira_ua[128] = {0};
static int m_airp2p_cur_ch = 0;

static cast_dial_conn_e m_dial_conn_state = CAST_DIAL_CONN_NONE;

#ifdef HID_SUPPORT
int hccast_hid_callback_event(hccast_hid_report_evt_e event, char *data, unsigned int len)
{
    int ret = 0;
    control_msg_t ctl_msg = {0};

    (void)data;
    (void)len;

    switch (event) {
        case HCCAST_HID_EVT_TP_INVALID:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hid_is_demo = true;
            printf("[%s],line:%d. HCCAST_HID_EVT_TP_INVALID\n", __func__, __LINE__);
            break;
        case HCCAST_HID_EVT_TPM_INVALID:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hidm_is_demo = true;
            printf("[%s],line:%d. HCCAST_HID_EVT_TPM_INVALID\n", __func__, __LINE__);
            break;
        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
        api_control_send_msg(&ctl_msg);

    return ret;
}
#endif

#if defined(MIRACAST_SUPPORT) && defined(HID_SUPPORT)
/**
 * @brief UIBC blacklist - devices that should not use UIBC control
 */
static const char *g_uibc_blacklist[] = {
    "OPPO",
    NULL  // End marker
};

/**
 * @brief Check if peer device is in UIBC blacklist
 * @return 1 if device is blacklisted, 0 otherwise
 */
static int cast_is_uibc_blacklisted(void)
{
    const char *peer_name = hccast_wifi_mgr_p2p_get_peer_device_name();
    if (!peer_name || peer_name[0] == '\0') {
        return 0;
    }

    app_log(LL_NOTICE, "peer device name: %s", peer_name);
    for (int i = 0; g_uibc_blacklist[i] != NULL; i++) {
        if (strcasestr(peer_name, g_uibc_blacklist[i]) != NULL) {
            app_log(LL_NOTICE, "Device [%s] is in UIBC blacklist\n", peer_name);
            return 1;
        }
    }

    return 0;
}
#endif

void cast_api_set_dis_zoom(av_area_t * src_rect, av_area_t * dst_rect, dis_scale_avtive_mode_e active_mode);

#ifdef __HCRTOS__
__attribute__((weak)) void set_eswin_drop_out_of_order_packet_flag(int enable) {}
#endif

#ifndef DLNA_SUPPORT
//implement fake functions
int hccast_dlna_service_uninit(void)
{
    return 0;
}

int hccast_dlna_service_start(void)
{
    return 0;
}

int hccast_dlna_service_stop(void)
{
    return 0;
}

#endif


#ifndef AIRCAST_SUPPORT
//implement fake functions
int hccast_air_audio_state_get(void)
{
    return 0;
}
int hccast_air_service_start(void)
{
    return 0;
}
int hccast_air_service_stop(void)
{
    return 0;
}
int hccast_air_mdnssd_start(void)
{
}
int hccast_air_mdnssd_stop(void)
{
}
int hccast_air_service_is_start(void)
{
    return 0;
}

#endif

#ifndef MIRACAST_SUPPORT
//implement fake functions


int hccast_mira_service_start(void)
{
    return 0;
}

int hccast_mira_service_stop(void)
{
    return 0;
}
int hccast_mira_player_init(void)
{
    return 0;
}

int hccast_mira_get_stat(void)
{
    return 0;
}

int hccast_mira_service_uninit(void)
{
    return 0;
}

#endif

#ifdef HID_SUPPORT

static cast_ble_info_t g_cast_ble_info = {0};

static int cast_ble_hid_event_cb(hudi_handle handle, hudi_bluetooth_event_e event, void *arg, void *user_data)
{
    (void)handle;
    (void)arg;
    (void)user_data;
    control_msg_t ctl_msg = {0};
    app_log(LL_NOTICE, "%s event: %d  args: %d", __func__, event, (int)arg);
    if ( event  == HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS) 
    {
        g_cast_ble_info.status = (int)arg;

        int msg_type = arg == HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED ? 
                       MSG_TYPE_CAST_HID_BT_DISCONNECTED : MSG_TYPE_CAST_HID_BT_CONNECTED; 
        ctl_msg.msg_type = msg_type;

        if (0 != ctl_msg.msg_type)
            api_control_send_msg(&ctl_msg);
    }
    return 0;
}

int cast_ble_hid_init(void)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)

    int ret = -1;
    int type ;
    char ble_hidname[32] = {0};

    app_data_t* app_data = data_mgr_app_get();
    if(app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_UIBC)
        return ret;

    if(g_cast_ble_info.ble_handle)
    {
        app_log(LL_NOTICE, "%s Invalid ble handle", __func__);
        return ret;
    }

    ret = hudi_bluetooth_open(&g_cast_ble_info.ble_handle);
    if (ret != 0)
    {
        app_log(LL_NOTICE, "%s fail", __func__);
        g_cast_ble_info.ble_handle = NULL;
        return ret;
    }

    ret = hudi_bluetooth_ac632gx_attach(g_cast_ble_info.ble_handle);
    if (ret != 0) 
    {
        app_log(LL_NOTICE, "%s fail", __func__);
        g_cast_ble_info.ble_handle = NULL;
        return ret;
    }
    hudi_bluetooth_event_register(g_cast_ble_info.ble_handle, cast_ble_hid_event_cb, NULL);

    hudi_bluetooth_hid_disc_set(g_cast_ble_info.ble_handle, HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI);
    type = HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI;

    ret = hudi_bluetooth_hid_device_name_get(g_cast_ble_info.ble_handle, ble_hidname);
    if(strcmp(ble_hidname, app_data->cast_dev_name))
    {
        ret = hudi_bluetooth_hid_device_name_set(g_cast_ble_info.ble_handle, app_data->cast_dev_name);
        app_log(LL_NOTICE, "%s  hid name setup", __func__);
    }

    ret = hudi_bluetooth_hid_rf_on(g_cast_ble_info.ble_handle);
    if (ret)
    {
        int retry_count = 3;
        while(retry_count)
        {
            ret = hudi_bluetooth_hid_rf_on(g_cast_ble_info.ble_handle);
            if (ret == 0)
                break;
            retry_count--;
        }
        
        if (ret)
        {
            app_log(LL_NOTICE, "Bluetooth rf open error \n");
            return ret;
        }
    }

    g_cast_ble_info.rf_onoff = 1;
    g_cast_ble_info.desc_type = type;
    memset(g_cast_ble_info.device_name, 0, sizeof(g_cast_ble_info.device_name));
    memcpy(g_cast_ble_info.device_name, ble_hidname, sizeof(ble_hidname));

#endif

    return 0; 

}

int cast_ble_hid_deinit(void)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)

    /* close ble hid radio freq , phone can not inquiry it */
    hudi_bluetooth_hid_device_delete(g_cast_ble_info.ble_handle);
    hudi_bluetooth_hid_rf_off(g_cast_ble_info.ble_handle);

    g_cast_ble_info.rf_onoff = 0;
    g_cast_ble_info.status = 0;

    if(g_cast_ble_info.ble_handle)
    {
        hudi_bluetooth_close(g_cast_ble_info.ble_handle);
        g_cast_ble_info.ble_handle = NULL;
    }
#endif

    return 0;
}

int cast_ble_hid_device_connect_status_get(void)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)
    return g_cast_ble_info.status;
#endif
}

cast_ble_info_t* cast_ble_hid_info_get(void)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)
    return &g_cast_ble_info;
#else
    return NULL;
#endif
}



int cast_ble_hid_event_feed(unsigned int type, char *data, unsigned int len)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)
    /* Using async interfaces in specific usage scenarios to solve the problem 
     * of touch lag and delay */
    hudi_bluetooth_hid_message_set_async(g_cast_ble_info.ble_handle, (uint8_t*)data, len);
#if 0
    printf("\n HID report:");
    for(int i= 0; i < len; i++)
    {
        printf(" %02x", (uint8_t)data[i]);
    }
    printf("\n");

#endif

#endif
    return 0;
}

static int cast_ble_hid_start(cast_hid_svc_type_e svc_type, cast_hid_type_e hid_type, cast_hid_channel_e hid_channel)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)
    cast_hid_start(svc_type, hid_type, hid_channel, cast_ble_hid_event_feed);
    app_log(LL_NOTICE, "%s", __func__);
#endif
    return 0;
}

static int cast_ble_hid_stop(void)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)
    /* disconnect phone connect and connect it need to manual pair ?
     * or disconnect phone connect */
    //hudi_bluetooth_hid_device_delete(g_cast_ble_info.ble_handle);
    cast_hid_stop();
#endif
    return 0;
}

#endif

void cast_api_set_volume(int vol)
{
    int snd_fd = open("/dev/sndC0i2so", O_WRONLY);
    if (snd_fd < 0)
    {
        printf("Open /dev/sndC0i2so fail.\n");
        return;
    }
    ioctl(snd_fd, SND_IOCTL_SET_VOLUME, &vol);
    close(snd_fd);
}

int cast_api_get_volume(void)
{
    int snd_fd = open("/dev/sndC0i2so", O_WRONLY);
    uint8_t vol = 0;
    if (snd_fd < 0)
    {
        return 0;
    }
    ioctl(snd_fd, SND_IOCTL_GET_VOLUME, &vol);
    //printf("get vol: %d\n", vol);
    close(snd_fd);

    return vol;
}

void cast_api_set_dis_zoom(av_area_t *src_rect,
                         av_area_t *dst_rect,
                         dis_scale_avtive_mode_e active_mode)
{
    int dis_fd = open("/dev/dis" , O_WRONLY);

    if (dis_fd >= 0) 
    {
        struct dis_zoom dz;
        dz.distype = DIS_TYPE_HD;
        dz.layer = DIS_LAYER_MAIN;
        dz.active_mode = active_mode;
        memcpy(&dz.src_area, src_rect, sizeof(struct av_area));
        memcpy(&dz.dst_area, dst_rect, sizeof(struct av_area));
        ioctl(dis_fd, DIS_SET_ZOOM, &dz);
        close(dis_fd);
    }
}

void cast_api_set_aspect_mode(dis_tv_mode_e ratio, 
                            dis_mode_e dis_mode, 
                            dis_scale_avtive_mode_e active_mode)
{
    int fd = open("/dev/dis", O_RDWR);
    if ( fd < 0)
        return;
    dis_aspect_mode_t aspect = {0};
    aspect.distype = DIS_TYPE_HD;
    aspect.tv_mode = ratio;
    aspect.dis_mode = dis_mode;
    aspect.active_mode = active_mode;
    ioctl(fd, DIS_SET_ASPECT_MODE, &aspect);
    close(fd);
}

int cast_get_service_name(cast_type_t cast_type, char *service_name, int length)
{
    unsigned char mac_addr[6] = {0};
    char service_prefix[32] = CAST_SERVICE_NAME;

    snprintf(service_prefix, sizeof(service_prefix)-1, "%s", CAST_SERVICE_NAME);
    if (0 != api_get_mac_addr((char*)mac_addr))
        memset(mac_addr, 0xff, sizeof(mac_addr));

    if (CAST_TYPE_AIRCAST == cast_type)
        snprintf(service_prefix, sizeof(service_prefix)-1, "%s", CAST_AIRCAST_SERVICE_NAME);
    else if (CAST_TYPE_DLNA == cast_type)
        snprintf(service_prefix, sizeof(service_prefix)-1, "%s", CAST_DLNA_FIRENDLY_NAME);
    else if (CAST_TYPE_MIRACAST == cast_type)
        snprintf(service_prefix, sizeof(service_prefix)-1, "%s", CAST_MIRACAST_NAME);

    snprintf(service_name, length, "%s-%02x%02x%02x",
             service_prefix, mac_addr[3]&0xFF, mac_addr[4]&0xFF, mac_addr[5]&0xFF);

    return 0;
}

int cast_get_flip_info(int *rotate_type, int *flip_type)
{
    return api_get_flip_info(rotate_type, flip_type);
}

#ifdef USBMIRROR_SUPPORT
#define DEFAULT_FRM_SIZE    (0x100000)

static char m_ium_uuid[40] = {0};
static char *g_um_upgrade_buf = NULL;
static unsigned int g_um_upgrade_size = 0;
static char *g_um_frame_buf = NULL;
static unsigned int g_um_frame_size = 0;
static hccast_ium_upg_bo_t ium_upg_buf_info;
static hccast_aum_upg_bo_t aum_upg_buf_info;
static int um_start_upgrade = 0;//0--idel, 1--download, 2--burning.
static unsigned char g_slave_port = 0xFF;
static int g_ium_vd_dis_mode = DIS_PILLBOX;
static int g_ium_full_screen = 0;
static int g_um_device_connected = 0;
static int g_aum_full_screen = -1;
static hccast_um_param_t g_um_param;
static pthread_mutex_t m_ium_rotate_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_ium_black_detect = 0;
static int g_ium_photo_vscreen = 0;
static int g_ium_video_width = 0;
static int g_ium_video_height = 0;
static int g_ium_detect_zoomed = 0;
static int g_ium_feed_data_tick = -1;
static pthread_t g_ium_rotate_tid = 0;
static int g_ium_rotate_run = 0;
static int g_ium_dis_rotate = -1;
static int g_ium_rotate_mode = 0;
static int m_ium_photo_detect_en = 0;

#ifdef HID_SUPPORT
static int g_um_hid_gadget_tp_fd = -1;
static int g_um_hid_gadget_mouse_fd = -1;
static int g_um_hid_gadget_kbd_fd = -1;
static int g_um_hid_channel_type = 0;

static int cast_um_hid_event_feed(unsigned int type, char *data, unsigned int len)
{
#ifdef __HCRTOS__
    if (g_um_hid_channel_type == CAST_HID_CHANNEL_IUM || g_um_hid_channel_type == CAST_HID_CHANNEL_AUMD)
    {
        if (type == HCCAST_HID_EVT_TP_MULTI || type == HCCAST_HID_EVT_FUNCKEY)
        {
            if (g_um_hid_gadget_tp_fd >= 0)
            {
                write(g_um_hid_gadget_tp_fd, data, len);
            }
        }
        else if (type == HCCAST_HID_EVT_KEYBOARD)
        {
            if (g_um_hid_gadget_kbd_fd >= 0)
            {
                write(g_um_hid_gadget_kbd_fd, data, len);
            }
        }
        else if (type == HCCAST_HID_EVT_MOUSE)
        {
            if (g_um_hid_gadget_mouse_fd >= 0)
            {
                write(g_um_hid_gadget_mouse_fd, data, len);
            }
        }
    }
    else
    {
        if (g_um_hid_channel_type == CAST_HID_CHANNEL_AUMH)
        {
            if (HCCAST_HID_EVT_TP_MULTI == type || HCCAST_HID_EVT_FUNCKEY == type)
            {
                hccast_aum_hid_feed(HCCAST_UM_HID_TP, data, len);
            }
            else if (HCCAST_HID_EVT_KEYBOARD == type)
            {
                hccast_aum_hid_feed(HCCAST_UM_HID_KEYBOARD, data, len);
            }
            else if (HCCAST_HID_EVT_MOUSE == type)
            {
                hccast_aum_hid_feed(HCCAST_UM_HID_MOUSE, data, len);
            }
        }
    }
#endif
    return 0;
}

static int cast_um_hid_start(cast_hid_svc_type_e svc_type, cast_hid_type_e hid_type, cast_hid_channel_e hid_channel)
{
#if defined(__HCRTOS__)
    if (CAST_HID_CHANNEL_IUM == hid_channel || CAST_HID_CHANNEL_AUMD == hid_channel)
    {
        g_um_hid_gadget_tp_fd = open("/dev/ffs-hid/ep1", O_RDWR);
        if (g_um_hid_gadget_tp_fd < 0)
        {
            printf("Open /dev/ffs-hid/ep1 fail\n");
            return -1;
        }
#ifdef BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_HID_MOUSE
        g_um_hid_gadget_mouse_fd = open("/dev/hidg-mouse", O_RDWR);
        if (g_um_hid_gadget_mouse_fd < 0)
        {
            printf("Open /dev/hidg-mouse fail\n");
            return -1;
        }
#endif

#ifdef BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_HID_KBD
        g_um_hid_gadget_kbd_fd = open("/dev/hidg-kbd", O_RDWR);
        if (g_um_hid_gadget_kbd_fd < 0)
        {
            printf("Open /dev/hidg-kbd fail\n");
            return -1;
        }
#endif
    }

    g_um_hid_channel_type = hid_channel;
    cast_hid_start(svc_type, hid_type, hid_channel, cast_um_hid_event_feed);
#endif
    return 0;
}

static int cast_um_hid_stop(void)
{
#ifdef __HCRTOS__
    cast_hid_stop();
    
    if (g_um_hid_gadget_tp_fd > 0)
    {
        close(g_um_hid_gadget_tp_fd);
        g_um_hid_gadget_tp_fd = -1;
    }

    if (g_um_hid_gadget_mouse_fd > 0)
    {
        close(g_um_hid_gadget_mouse_fd);
        g_um_hid_gadget_mouse_fd = -1;
    }

    if (g_um_hid_gadget_kbd_fd > 0)
    {
        close(g_um_hid_gadget_kbd_fd);
        g_um_hid_gadget_kbd_fd = -1;
    }

    g_um_hid_channel_type = 0;
#endif    
    return 0;
}
#endif

static void ium_event_process_cb(int event, void *param1, void *param2);

int cast_um_dev_is_connected(void)
{
    return g_um_device_connected;
}

void cast_um_free_upg_buf(void)
{   
    if (g_um_upgrade_buf)
    {
        free(g_um_upgrade_buf);
        g_um_upgrade_buf = NULL;
        g_um_upgrade_size = 0;
    }
}

char *cast_um_alloc_upg_buf(int buf_len)
{  
    char *upg_buf = NULL;
    
    if (um_start_upgrade == 0)
    {
        cast_um_free_upg_buf();  
        g_um_upgrade_buf = malloc(buf_len);
        g_um_upgrade_size = buf_len;
        upg_buf = g_um_upgrade_buf;
        printf("um upg fw size: %d\n", buf_len);
    }

    return upg_buf;
}

static void *ium_burning_process(void *arg)
{
    sys_upg_flash_burn(ium_upg_buf_info.buf, ium_upg_buf_info.len);

    um_start_upgrade = 0;
    cast_um_free_upg_buf();

    return NULL;
}

static void *aum_burning_process(void *arg)
{
    sys_upg_flash_burn(aum_upg_buf_info.buf, aum_upg_buf_info.len);

    um_start_upgrade = 0;
    cast_um_free_upg_buf();

    return NULL;
}

void cast_um_set_dis_zoom(hccast_um_zoom_info_t *um_zoom_info, int active_mode)
{
    av_area_t src_rect;
    av_area_t dst_rect;

    memcpy(&src_rect, &um_zoom_info->src_rect, sizeof(av_area_t));
    memcpy(&dst_rect, &um_zoom_info->dst_rect, sizeof(av_area_t));

    cast_api_set_dis_zoom(&src_rect, &dst_rect, active_mode);
}

static int cast_api_um_rotate_angle_convert(int rotate_mode)
{
    rotate_type_e rotate_angle = 0;
    
    switch (rotate_mode)
    {
        case HCCAST_UM_SCREEN_ROTATE_0:
            rotate_angle = ROTATE_TYPE_0;
            break;
        case HCCAST_UM_SCREEN_ROTATE_90:
            rotate_angle = ROTATE_TYPE_90;
            break;
        case HCCAST_UM_SCREEN_ROTATE_180:
            rotate_angle = ROTATE_TYPE_180;
            break;
        case HCCAST_UM_SCREEN_ROTATE_270:
            rotate_angle = ROTATE_TYPE_270;
            break;
        default:
            rotate_angle = ROTATE_TYPE_0;
            break;
    }

    return rotate_angle;
}

static void cast_vscreen_detect_enable(int enable)
{
    struct dis_miracast_vscreen_detect_param mpara = { 0 };
    int fd = -1;

    fd = open("/dev/dis", O_RDWR);
    if (fd < 0)
    {
        return ;
    }

    mpara.distype = DIS_TYPE_HD;
    if (enable)
    {
        mpara.on = 1;
    }
    else
    {
        mpara.on = 0;
    }

    if (m_ium_photo_detect_en)
        mpara.cast_photo_detect = true;

    ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &mpara);

    close(fd);
}

static void cast_get_picture_area(av_area_t *src_rect)
{
    int fd = open("/dev/dis" , O_RDWR);
    if(fd < 0)
        return;

    dis_screen_info_t picture_info = { 0 };

    picture_info.distype = DIS_TYPE_HD;
    ioctl(fd , DIS_GET_MIRACAST_PICTURE_ARER , &picture_info);
    src_rect->x = picture_info.area.x;
    src_rect->y = picture_info.area.y;
    src_rect->w = picture_info.area.w;
    src_rect->h = picture_info.area.h;

    printf("%s %d %d %d %d\n",__FUNCTION__,
           src_rect->x ,
           src_rect->y,
           src_rect->w,
           src_rect->h);

    close(fd);
}

static int cast_get_current_pic_info(struct dis_display_info *mpinfo)
{
    int fd = -1;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    mpinfo->distype = DIS_TYPE_HD;
    mpinfo->info.layer = DIS_PIC_LAYER_MAIN;
    ioctl(fd, DIS_GET_DISPLAY_INFO, (uint32_t)mpinfo);
    close(fd);
    return 0;
}

static int cast_get_video_info(int *width, int *heigth)
{
    struct dis_display_info mpinfo = {0};

    cast_get_current_pic_info(&mpinfo);
    
    if ((!mpinfo.info.pic_height) || (!mpinfo.info.pic_width))
    {
        printf("mpinfo param error.\n");
        return -1;
    }


    if ((mpinfo.info.rotate_mode == ROTATE_TYPE_90 ||mpinfo.info.rotate_mode == ROTATE_TYPE_270))
    {
        *width = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
        *heigth = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
    }
    else
    {
        *width = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
        *heigth = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
    }

    printf("video info: rotate=%d, w:%d, h:%d\n",
           mpinfo.info.rotate_mode, *width, *heigth);

    return 0;
}

static void cast_dis_rotate_set(int rotate, int enable)
{
    int fd = -1;
    dis_rotate_t dis_rotate;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        printf("%s open dis error.\n", __func__);
        return ;
    }

    dis_rotate.distype = DIS_TYPE_HD;
    dis_rotate.enable = enable;
    dis_rotate.mirror_enable = 0;
    dis_rotate.angle = rotate;
    dis_rotate.layer = DIS_LAYER_MAIN;

    ioctl(fd, DIS_SET_ROTATE, &dis_rotate);
    printf("set dis rotate done\n");
    close(fd);
}

static int cast_get_dis_rotate(int *dis_rotate)
{
    int fd = -1;
    int ret = 0;
    struct dis_display_info dis_info;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    dis_info.distype = DIS_TYPE_HD;
    dis_info.info.layer = DIS_PIC_LAYER_MAIN;
    ret = ioctl(fd, DIS_GET_DISPLAY_INFO, &dis_info);

    *dis_rotate = dis_info.info.rotate_mode;

    close(fd);
    return ret;
}

static int cast_ium_rotation_setting_handle(void)
{
    int temp = 0;
    hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
    hccast_um_param_t um_param;
    hccast_um_param_get(&um_param);

    if ((um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90) || (um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270))
    {
        temp = 1;
    }
    else
    {
        temp = 0;
    }

    g_ium_feed_data_tick = api_get_time_ms();
    g_ium_dis_rotate = -1;

    //for avoid every time will call back the vscreen_detect_enable.
    if (temp != g_ium_black_detect)
    {
        if (temp)
        {
            cast_vscreen_detect_enable(1);
            g_ium_black_detect = 1;
        }
        else
        {
            cast_vscreen_detect_enable(0);
            cast_um_set_dis_zoom(&zoom_info, DIS_SCALE_ACTIVE_NEXTFRAME);
            cast_dis_rotate_set(ROTATE_TYPE_0, 0);
            g_ium_detect_zoomed = 0;
            g_ium_photo_vscreen = 0;
            g_ium_black_detect = 0;
        }
    }

    return 0;
}

static void *cast_ium_dis_rotate_task(void *arg)
{
    while(g_ium_rotate_run)
    {
        pthread_mutex_lock(&m_ium_rotate_mutex);
        if (g_ium_dis_rotate!= -1 && (api_get_time_ms() - g_ium_feed_data_tick >= 200))
        {
            cast_dis_rotate_set(g_ium_dis_rotate, 1);
            g_ium_dis_rotate = -1;
        }
        pthread_mutex_unlock(&m_ium_rotate_mutex);
        usleep(20*1000);
    }

    printf("%s exit!\n", __func__);

    return NULL;
}

static int cast_ium_screen_detect_handle(int is_v_screen)
{
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    dis_screen_info_t dis_area = {0};
    int flip_rotate = 0;
    int flip_mirror = 0;
    int cur_tick = 0;
    av_area_t m_picture_info = { 0, 0, 1920, 1080};
    int m_pic_vdec_w = 1920;
    int m_pic_vdec_h = 1080;
    int dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
    hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
    hccast_um_param_t um_param;
    hccast_um_param_get(&um_param);
    api_get_flip_info(&flip_rotate, &flip_mirror);
    api_get_screen_info(&dis_area);

    if (dis_area.area.w >= dis_area.area.h)
    {
        ratio_scr = (float)dis_area.area.w / dis_area.area.h;
        src_h = dis_area.area.w;
        src_w = dis_area.area.h;
    }
    else
    {
        ratio_scr = (float)dis_area.area.h / dis_area.area.w;
        src_w = dis_area.area.w;
        src_h = dis_area.area.h;
    }

    if (cast_get_video_info(&m_pic_vdec_w, &m_pic_vdec_h) < 0)
    {
        return -1;
    }

    pthread_mutex_lock(&m_ium_rotate_mutex);

    if (m_pic_vdec_w >= m_pic_vdec_h)
    {
        cast_get_picture_area(&m_picture_info);

        if (m_picture_info.h > (m_picture_info.w+8))
        {
            printf("V_SCR\n");
            ratio_pic = (float)m_picture_info.h / m_picture_info.w;

            if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
            {
                zoom_info.src_rect.x = 0;
                zoom_info.src_rect.y = (m_picture_info.x * 1080) / m_pic_vdec_w;
                zoom_info.src_rect.w = 1920;
                zoom_info.src_rect.h = 1080 - 2 * zoom_info.src_rect.y;

                if (um_param.full_screen_en == 0)
                {
                    if (ratio_scr > ratio_pic)
                    {
                        int x = src_w * m_picture_info.h / m_picture_info.w;
                        int pillbox_dst_w = x * 1920 / src_h;
                        int pillbox_dst_h = 1080;
                        zoom_info.dst_rect.w = pillbox_dst_w;
                        zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w)/2;

                    }
                    else
                    {
                        int x = src_h * m_picture_info.w / m_picture_info.h;
                        int pillbox_dst_h = x * 1080 / src_w;
                        int pillbox_dst_w = 1920;
                        zoom_info.dst_rect.h = pillbox_dst_h;
                        zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h)/2;
                    }
                }
            }
            else
            {
                zoom_info.src_rect.x = (m_picture_info.x * 1920) / m_pic_vdec_w;
                zoom_info.src_rect.y = 0;
                zoom_info.src_rect.w = 1920 - 2 * zoom_info.src_rect.x;
                zoom_info.src_rect.h = 1080;

                if (um_param.full_screen_en == 0)
                {
                    if (ratio_scr > ratio_pic)
                    {
                        int x = src_w * m_picture_info.h / m_picture_info.w;
                        int pillbox_dst_w = x * 1920 / src_h;
                        int pillbox_dst_h = 1080;
                        zoom_info.dst_rect.h = pillbox_dst_w * 1080 / 1920;
                        zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h)/2;

                    }
                    else
                    {
                        int x = src_h * m_picture_info.w / m_picture_info.h;
                        int pillbox_dst_h = x * 1080 / src_w;
                        int pillbox_dst_w = 1920;
                        zoom_info.dst_rect.w = pillbox_dst_h * 1920 / 1080;
                        zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w)/2;
                    }
                }
            }

            g_ium_dis_rotate = (flip_rotate + cast_api_um_rotate_angle_convert(um_param.screen_rotate_en)) % 4;
            g_ium_vd_dis_mode = DIS_NORMAL_SCALE;
            int dis_rotate;
            if (cast_get_dis_rotate(&dis_rotate) < 0)
            {
                printf("Get dis rotate error.\n");
                cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                if (dis_rotate == g_ium_dis_rotate)
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                    g_ium_dis_rotate = -1;
                }
                else
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
                    dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                }
            }

            cast_um_set_dis_zoom(&zoom_info, dis_active_mode);
            g_ium_photo_vscreen = 1;
            g_ium_detect_zoomed = 1;
            g_ium_feed_data_tick = api_get_time_ms();
        }
        else
        {
            printf("H_SCR\n");
            if (um_param.screen_rotate_auto)
                g_ium_dis_rotate = (flip_rotate + ROTATE_TYPE_0) % 4;

            g_ium_vd_dis_mode = DIS_PILLBOX;
            int dis_rotate;
            if (cast_get_dis_rotate(&dis_rotate) < 0)
            {
                printf("Get dis rotate error.\n");
                cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                if (dis_rotate == g_ium_dis_rotate || g_ium_dis_rotate == -1)
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                    if (dis_rotate == g_ium_dis_rotate)
                        g_ium_dis_rotate = -1;
                }
                else
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
                }
            }

            cast_um_set_dis_zoom(&zoom_info, dis_active_mode);
            g_ium_detect_zoomed = 0;
            g_ium_photo_vscreen = 0;
            g_ium_feed_data_tick = api_get_time_ms();
        }
    }
    else
    {
        int expect_dis_rotate = (flip_rotate + cast_api_um_rotate_angle_convert(um_param.screen_rotate_en)) % 4;
        int dis_rotate;
        if (cast_get_dis_rotate(&dis_rotate) < 0)
        {
            printf("Get dis rotate error.\n");
            dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
        }
        else
        {
            if (dis_rotate == expect_dis_rotate)
            {
                dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
            }
        }

        cast_um_set_dis_zoom(&zoom_info, dis_active_mode);
        g_ium_detect_zoomed = 0;
        g_ium_photo_vscreen = 0;
    }

    pthread_mutex_unlock(&m_ium_rotate_mutex);

    return 0;
}

static void cast_ium_vscreen_detect_start(void)
{
    hccast_um_param_t um_param;
    hccast_um_param_get(&um_param);

    if ((um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90) || (um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270))
    {
        cast_vscreen_detect_enable(1);
        g_ium_black_detect = 1;
    }
    else
    {
        cast_vscreen_detect_enable(0);
        g_ium_black_detect = 0;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    g_ium_rotate_run = 1;
    if (pthread_create(&g_ium_rotate_tid, &attr, cast_ium_dis_rotate_task, NULL) < 0)
    {
        printf("Create cast_ium_dis_rotate_task error.\n");
    }
}

static void cast_ium_vscreen_detect_stop(void)
{
    hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
    g_ium_rotate_run = 0;
    if (g_ium_rotate_tid > 0)
    {
        pthread_join(g_ium_rotate_tid, NULL);
        g_ium_rotate_tid = 0;
        cast_um_set_dis_zoom(&zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
        cast_vscreen_detect_enable(0);
        cast_dis_rotate_set(ROTATE_TYPE_0, 0);
        g_ium_photo_vscreen = 0;
        g_ium_detect_zoomed = 0;
        g_ium_feed_data_tick = -1;
        g_ium_black_detect = 0;
        g_ium_dis_rotate = -1;
    }
}

int cast_api_ium_get_rotate_info(hccast_ium_screen_mode_t *ium_screen_mode, hccast_um_rotate_info_t *rotate_info)
{
    rotate_type_e final_rotate_angle = 0;
    rotate_type_e ium_rotate_mode_angle = 0;
    rotate_type_e rotate_seting_angle = 0;
    rotate_type_e display_rotate = 0;
    int expect_vd_dis_mode = 0;
    hccast_um_param_t um_param;
    int video_width;
    int video_height;
    int ium_rotate_mode;
    int flip_rotate = 0;
    int flip_mirror = 0;
    int vscreen = 0;
    int maybe_photo_ui = 0;
    
    if (!ium_screen_mode || !rotate_info)
    {
        return -1;
    }

    pthread_mutex_lock(&m_ium_rotate_mutex);

    if (m_ium_photo_detect_en)
    {
        cast_ium_rotation_setting_handle();
        g_ium_video_width = ium_screen_mode->video_width;
        g_ium_video_height = ium_screen_mode->video_height;
    }

    hccast_um_param_get(&um_param);
    video_width = ium_screen_mode->video_width;
    video_height = ium_screen_mode->video_height;
    ium_rotate_mode = ium_screen_mode->rotate_mode;
    cast_get_flip_info(&flip_rotate, &flip_mirror);
    
    if (!um_param.screen_rotate_en)
    {
        ium_rotate_mode_angle = cast_api_um_rotate_angle_convert(ium_rotate_mode);
        rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);
        display_rotate = flip_rotate % 4;//flip_rotate;
        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate) % 4;//Angle superposition calculation.

        if (video_width >= video_height)
        {
            //See as VSCR
            if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
            {
                expect_vd_dis_mode = DIS_PILLBOX;
                vscreen = 1;
            }
            else
            {
                if (um_param.full_screen_en)
                {
                    expect_vd_dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }
            }
        }
        else
        {
            //see as HSCR
            if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
            {
                if (um_param.full_screen_en)
                {
                    expect_vd_dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }  
            }
            else
            {
                expect_vd_dis_mode = DIS_PILLBOX;
                vscreen = 1;
            }
        }
    }
    else
    {
        ium_rotate_mode_angle = cast_api_um_rotate_angle_convert(ium_rotate_mode);
        rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);
        display_rotate = (flip_rotate + rotate_seting_angle) % 4;
        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate + rotate_seting_angle) % 4;//Angle superposition calculation.

        if (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_0)
        {
            if ((video_height > video_width))
            {
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE; 
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                } 
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }

                vscreen = 1;
            }
            else 
            {
                //HSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.screen_rotate_auto && !g_ium_detect_zoomed)
                    {
                        final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;
                        display_rotate = flip_rotate % 4;
                        if (um_param.full_screen_en)
                        {
                            expect_vd_dis_mode = DIS_NORMAL_SCALE;
                        }
                        else
                        {
                            expect_vd_dis_mode = DIS_PILLBOX;
                        }
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }   
                else
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }

                maybe_photo_ui = 1;
            }
        }
        else if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
        {
            if (video_width >= video_height)
            {
                //See as VSCR
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }

                vscreen = 1;
            }
            else
            {
                //The case actually is a vertical screen stream but see as HSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.screen_rotate_auto)
                    {
                        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate) % 4;
                        display_rotate = flip_rotate % 4;
                        if (um_param.full_screen_en)
                        {
                            expect_vd_dis_mode = DIS_NORMAL_SCALE;
                        }
                        else
                        {
                            expect_vd_dis_mode = DIS_PILLBOX;
                        }
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
            }
        }
        else if (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_180)
        {
            if (video_width >= video_height)
            {
                //The case actually is a horizontal screen stream see as HSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.screen_rotate_auto)
                    {
                        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate) % 4;
                        display_rotate = flip_rotate % 4;
                        if (um_param.full_screen_en)
                        {
                            expect_vd_dis_mode = DIS_NORMAL_SCALE;
                        }
                        else
                        {
                            expect_vd_dis_mode = DIS_PILLBOX;
                        }
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
            }
            else
            {
                //The case actually is a vertical screen stream but see as VSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }

                vscreen = 1;
            }
        }
    }

    if (maybe_photo_ui)
    {
        if (g_ium_detect_zoomed)
        {
            expect_vd_dis_mode = g_ium_vd_dis_mode;
        }
    }
    else
    {
        if (g_ium_detect_zoomed)
        {
            hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
            cast_um_set_dis_zoom(&zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
            g_ium_detect_zoomed = 0;
        }
    }

    if (expect_vd_dis_mode !=  g_ium_vd_dis_mode)
    {
        if (um_param.full_screen_en != g_ium_full_screen)
            cast_api_set_aspect_mode(DIS_TV_16_9, expect_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
        else
            cast_api_set_aspect_mode(DIS_TV_16_9, expect_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
        g_ium_vd_dis_mode = expect_vd_dis_mode;
        g_ium_full_screen = um_param.full_screen_en;
    }

    rotate_info->rotate_angle = final_rotate_angle;
    rotate_info->flip_mode = flip_mirror;

#ifdef HID_SUPPORT
    hccast_hid_video_info_t hid_video_info = {0};
    if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
    {
        hid_video_info.w = video_height;
        hid_video_info.h = video_width;
    }
    else
    {
        hid_video_info.w = video_width;
        hid_video_info.h = video_height;
    }
    hid_video_info.cast_type = HCCAST_HID_SERV_IUM;
    hid_video_info.full_screen = (expect_vd_dis_mode == DIS_NORMAL_SCALE) ? 1 : 0;
    hid_video_info.rotate = display_rotate;
    hid_video_info.flip = flip_mirror;
    hccast_hid_video_info_set(&hid_video_info);
#endif
	pthread_mutex_unlock(&m_ium_rotate_mutex);
    return 0;
}

int cast_api_aum_get_rotate_info(hccast_aum_screen_mode_t *aum_screen_mode, hccast_um_rotate_info_t *rotate_info)
{
    rotate_type_e final_rotate_angle = 0;
    rotate_type_e rotate_seting_angle = 0;
    hccast_um_param_t um_param;
    int flip_rotate = 0;
    int flip_mirror = 0;
    
    if (!aum_screen_mode || !rotate_info)
    {
        return -1;
    }

    memcpy(&um_param, &g_um_param, sizeof(hccast_um_param_t));
    cast_get_flip_info(&flip_rotate, &flip_mirror);
    
    if (!um_param.screen_rotate_en)
    {
        final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;//Angle superposition calculation.
    }
    else
    {
        if ((um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90 \
            || um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270) \
            && um_param.screen_rotate_auto && aum_screen_mode->mode)
        {
            final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;//ROTATE_TYPE_0
        }
        else
        { 
            rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);
            final_rotate_angle = (flip_rotate + rotate_seting_angle) % 4;//Angle superposition calculation.
        }
    }

    rotate_info->rotate_angle = final_rotate_angle;
    rotate_info->flip_mode = flip_mirror;

    return 0;
}

int cast_api_ium_set_dis_aspect_mode(void)
{
    hccast_um_param_t um_param;
    hccast_um_zoom_info_t um_zoom_info = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}};

    hccast_um_param_get(&um_param);

    if (um_param.full_screen_en)
    {
        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
        cast_um_set_dis_zoom(&um_zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
        g_ium_vd_dis_mode = DIS_NORMAL_SCALE;
    }
    else
    {
        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
        cast_um_set_dis_zoom(&um_zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
        g_ium_vd_dis_mode = DIS_PILLBOX;
    }
            
    return 0;
}

int cast_api_aum_set_dis_aspect_mode(hccast_aum_screen_mode_t *screen_mode)
{
    hccast_um_param_t um_param;
    hccast_um_zoom_info_t um_zoom_info = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}};
    rotate_type_e rotate_seting_angle;
    rotate_type_e display_rotate = 0;
    int full_screen = 0;
    int flip_rotate = 0;
    int flip_mirror = 0;
    float ratio;
    dis_screen_info_t dis_area = {0};
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    int active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
    int dis_mode;

    if (!screen_mode)
    {
        return -1;
    }

    api_get_screen_info(&dis_area);
    memcpy(&um_param, &g_um_param, sizeof(um_param));
    cast_get_flip_info(&flip_rotate, &flip_mirror);
    rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);

    if (dis_area.area.w >= dis_area.area.h)
    {
        ratio_scr = (float)dis_area.area.w / dis_area.area.h;
        src_h = dis_area.area.h;
        src_w = dis_area.area.w;
    }
    else
    {
        ratio_scr = (float)dis_area.area.h / dis_area.area.w;
        src_w = dis_area.area.h;
        src_h = dis_area.area.w;
    }

    if (screen_mode->mode)
    {
        ratio_pic = (float)screen_mode->screen_width / screen_mode->screen_height;
    }
    else
    {
        ratio_pic = (float)screen_mode->screen_height / screen_mode->screen_width;
    }

    if (!screen_mode->mode)//VSCR
    {
        ratio = (float)screen_mode->screen_height / (float)screen_mode->screen_width;
        if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
        {
            if (ratio > 1.8)
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.h = (screen_mode->screen_width * 1920) / screen_mode->screen_height;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                    
                }
                else
                {
                    int tmp_h = (screen_mode->screen_width * 1920) / screen_mode->screen_height;
                    um_zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                    um_zoom_info.src_rect.h = 1080;
                    um_zoom_info.src_rect.y = 0;
                }
            }
            else
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.w = (screen_mode->screen_height * 1080) / screen_mode->screen_width;
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                }
                else
                {
                    int tmp_w = (screen_mode->screen_height * 1080) / screen_mode->screen_width;
                    um_zoom_info.src_rect.h = tmp_w * 1080 / 1920;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                    um_zoom_info.src_rect.w = 1920;
                    um_zoom_info.src_rect.x = 0;
                }
            }

            if (um_param.full_screen_en)
            {
                full_screen = 1;
            }
            else
            {
                full_screen = 0;
                
                if (ratio_scr >= ratio_pic)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                    else
                    { 
                        um_zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h) / 2;
                    }
                }
                else
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h)/2;
                    }
                    else
                    {
                        um_zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                }
            }

            dis_mode = DIS_NORMAL_SCALE;
        }
        else
        {
            //Fix for fold phone.
            if (ratio < 1.8)
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    //(screen_mode->screen_height * 1080) / screen_mode->screen_width / 1920 * 1080;
                    um_zoom_info.src_rect.h = screen_mode->screen_height * 1080 * 1080 / 1920 / screen_mode->screen_width;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;

                    um_zoom_info.dst_rect.w = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w;
                    um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                }
                else
                {
                    int tmp_h = screen_mode->screen_height * 1080 * 1080 / 1920 / screen_mode->screen_width;
                    um_zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                    um_zoom_info.src_rect.h = 1080;
                    um_zoom_info.src_rect.y = 0;

                    um_zoom_info.dst_rect.h = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w * 1080 / 1920;
                    um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h) / 2;
                }

                dis_mode = DIS_NORMAL_SCALE;
            }
            else
            {
                dis_mode = DIS_PILLBOX;
            }

            full_screen = 0;
        }
    }
    else if (screen_mode->mode)
    {
        ratio = (float)screen_mode->screen_width / (float)screen_mode->screen_height;
        if ((rotate_seting_angle == ROTATE_TYPE_180) || (rotate_seting_angle == ROTATE_TYPE_0) || um_param.screen_rotate_auto)
        {
            if (ratio > 1.8)
            {       
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.h = (screen_mode->screen_height * 1920) / screen_mode->screen_width;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                }
                else
                {
                    int tmp_h = (screen_mode->screen_height * 1920) / screen_mode->screen_width;
                    um_zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                    um_zoom_info.src_rect.h = 1080;
                    um_zoom_info.src_rect.y = 0;
                }
            }
            else
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.w = (screen_mode->screen_width * 1080) / screen_mode->screen_height;
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                }
                else
                {
                    int tmp_w = (screen_mode->screen_width * 1080) / screen_mode->screen_height;
                    um_zoom_info.src_rect.h = tmp_w * 1080 / 1920;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                    um_zoom_info.src_rect.w = 1920;
                    um_zoom_info.src_rect.x = 0;
                }
            }

            if (um_param.full_screen_en)
            {
                full_screen = 1;
            }
            else
            {
                full_screen = 0;

                if (ratio_scr >= ratio_pic)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                    else
                    { 
                        um_zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h) / 2;
                    }
                }
                else
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h)/2;
                    }
                    else
                    {
                        um_zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                }
            }

            dis_mode = DIS_NORMAL_SCALE;
        }
        else
        {
            dis_mode = DIS_PILLBOX;
            full_screen = 0;
        }
    }

    if (um_param.full_screen_en != g_aum_full_screen)
    {
        active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
    }

    g_aum_full_screen = um_param.full_screen_en;
    cast_api_set_aspect_mode(DIS_TV_16_9, dis_mode, active_mode);
    cast_um_set_dis_zoom(&um_zoom_info, active_mode);

    if (!um_param.screen_rotate_en)
    {
        display_rotate = (ROTATE_TYPE_0 + flip_rotate) % 4;
    }
    else
    {
        if (um_param.screen_rotate_auto && screen_mode->mode)
        {
            display_rotate = (ROTATE_TYPE_0 + flip_rotate) % 4;
        }
        else
        {
            display_rotate = (flip_rotate + rotate_seting_angle) % 4;
        }
    }

#ifdef HID_SUPPORT
    hccast_hid_video_info_t hid_video_info = {0};
    hid_video_info.w = screen_mode->screen_width;
    hid_video_info.h = screen_mode->screen_height;
    hid_video_info.cast_type = HCCAST_HID_SERV_AUM;
    hid_video_info.full_screen = full_screen ? 1 : 0;
    hid_video_info.rotate = display_rotate;
    hid_video_info.flip = flip_mirror;
    hccast_hid_video_info_set(&hid_video_info);
#endif

    return 0;
}

static void ium_event_process_cb(int event, void *param1, void *param2)
{
    control_msg_t ctl_msg = {0};
    int got_data_len;
    int total_data_len ;
    app_data_t* app_data = data_mgr_app_get();
    static int g_vol = 0;

    if ((event != HCCAST_IUM_EVT_GET_FLIP_MODE) \
        && (event != HCCAST_IUM_EVT_UPG_DOWNLOAD_PROGRESS) \
        && (event != HCCAST_IUM_EVT_GET_ROTATION_INFO))
        printf("ium event: %d\n", event);

    switch (event)
    {
        case HCCAST_IUM_EVT_DEVICE_ADD:
            um_start_upgrade = 0;
            g_um_device_connected = 1;
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_DEV_ADD;
            break;
        case HCCAST_IUM_EVT_DEVICE_REMOVE:
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_DEV_REMOVE;
            g_um_device_connected = 0;
            break;
        case HCCAST_IUM_EVT_MIRROR_START:
            printf("%s(), line:%d. HCCAST_IUM_EVT_MIRROR_START\n", __func__, __LINE__);
            //hccast_scene_switch(HCCAST_SCENE_IUMIRROR);
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_START;
            g_um_device_connected = 1;
            network_service_enable_set(false);
            hccast_scene_set_mira_restart_flag(0);
            api_set_wireless_playback_enable(false);

            g_vol = cast_api_get_volume();
            cast_api_set_volume(100);
            g_ium_full_screen = app_data->um_full_screen;
            printf("%s set vol %d->100\n", __func__, g_vol);

#ifdef HID_SUPPORT
            cast_um_hid_start(CAST_HID_SVC_TYPE_IUM, CAST_HID_TYPE_TP_MULTI, CAST_HID_CHANNEL_IUM);
            api_mouse_hid_step_set(10);
#endif
            if (m_ium_photo_detect_en)
                cast_ium_vscreen_detect_start();
            break;
        case HCCAST_IUM_EVT_MIRROR_STOP:
            printf("%s(), line:%d. HCCAST_IUM_EVT_MIRROR_STOP\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_STOP;
#ifdef HID_SUPPORT
            cast_um_hid_stop();
#endif
            g_um_device_connected = 0;
            network_service_enable_set(true);
            api_set_wireless_playback_enable(true);
            cast_api_set_volume(g_vol);
            cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
            if (m_ium_photo_detect_en)
                cast_ium_vscreen_detect_stop();
            break;
        case HCCAST_IUM_EVT_SAVE_PAIR_DATA: //param1: buf; param2: length
        {
            char *pair_buf = (char *)param1;
            int len = (int)param2;
            if (len > 20 * 1024)
            {
                printf("%s %d: error \n", __func__, __LINE__);
                if (pair_buf)
                {
                    free(pair_buf);
                }

                return ;
            }

            data_mgr_ium_pdata_len_set(len);
            data_mgr_ium_pair_data_set(pair_buf);
            free(pair_buf);
            break;
        }
        case HCCAST_IUM_EVT_GET_PAIR_DATA: //param1: buf; param2: length
        {
            if (app_data->ium_pdata_len > 0)
            {
                char **pair_buf = (char **)param1;
                int *len = (int*)param2;
                if (pair_buf)
                {
                    char *buf = malloc(app_data->ium_pdata_len);
                    memcpy(buf, app_data->ium_pair_data, app_data->ium_pdata_len);
                    *pair_buf = buf;
                    if (len) *len = app_data->ium_pdata_len;
                }
            }

            break;
        }
        case HCCAST_IUM_EVT_NEED_USR_TRUST:
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_NEED_TRUST;
            break;
        case HCCAST_IUM_EVT_USR_TRUST_DEVICE:
            break;
        case HCCAST_IUM_EVT_CREATE_CONN_FAILED:
            break;
        case HCCAST_IUM_EVT_CANNOT_GET_AV_DATA:
            break;
        case HCCAST_IUM_EVT_UPG_DOWNLOAD_PROGRESS: //param1: data len; param2: file len

            if (um_start_upgrade == 0)
            {
                ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_START_UPGRADE;
                um_start_upgrade = 1;
            }
            else if (um_start_upgrade == 1)
            {
                got_data_len = (int)param1;
                total_data_len = (int)param2;
                ctl_msg.msg_type = MSG_TYPE_UPG_DOWNLOAD_PROGRESS;
                ctl_msg.msg_code = got_data_len * 100 / total_data_len;

                printf("HCCAST_IUM_EVT_UPG_DOWNLOAD_PROGRESS progress: %d\n", ctl_msg.msg_code);
            }

            break;
        case HCCAST_IUM_EVT_GET_UPGRADE_DATA: //param1: hccast_ium_upg_bo_t

            if (um_start_upgrade == 1)
            {
                pthread_t pid;
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 0x2000);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
                memcpy(&ium_upg_buf_info, param1, sizeof(ium_upg_buf_info));
                um_start_upgrade = 2;
                if (pthread_create(&pid, &attr, ium_burning_process, NULL) != 0)
                {
                    um_start_upgrade = 0;
                    cast_um_free_upg_buf();
                }   

                pthread_attr_destroy(&attr);
            }

            break;
        case HCCAST_IUM_EVT_SAVE_UUID:
            memcpy(app_data->ium_uuid, param1, 37);
            data_mgr_ium_uuid_set(app_data->ium_uuid);
            break;
        case HCCAST_IUM_EVT_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_IUM_EVT_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_um_is_demo = true;
            break;
        case HCCAST_IUM_EVT_NO_DATA:
        {
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_NO_DATA;
            break;
        }
        case HCCAST_IUM_EVT_COPYRIGHT_PROTECTION:
        {
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_COPYRIGHT_PROTECTION;
            break;
        }
        case HCCAST_IUM_EVT_GET_UPGRADE_BUF:
        {
            hccast_ium_upg_bi_t *bi = (hccast_ium_upg_bi_t *)param1;
            if (bi)
            {
                bi->buf = cast_um_alloc_upg_buf(bi->len);
            }
            break;
        }
        case HCCAST_IUM_EVT_SET_DIS_ASPECT:
            cast_api_ium_set_dis_aspect_mode();
            break;
        case HCCAST_IUM_EVT_GET_ROTATION_INFO:
            cast_api_ium_get_rotate_info((hccast_ium_screen_mode_t*)param1, (hccast_um_rotate_info_t*)param2);
            break;
        case HCCAST_IUM_EVT_HID_CERT_INVALID:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hid_is_demo = true;
            printf("[%s],line:%d. HCCAST_IUM_EVT_HID_CERT_INVALID\n", __func__, __LINE__);
            break;
        case HCCAST_IUM_EVT_HIDM_CERT_INVALID:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hidm_is_demo = true;
            printf("[%s],line:%d. HCCAST_IUM_EVT_HIDM_CERT_INVALID\n", __func__, __LINE__);
            break;
        case HCCAST_IUM_EVT_MIRROR_SCREEN_DETECT:
        {
            int vscreen;
            if (param1)
            {
                vscreen = *(unsigned long*)param1;
                cast_ium_screen_detect_handle(vscreen);
            }

            break;
        }
        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }

    if (MSG_TYPE_CAST_IUSB_STOP == ctl_msg.msg_type)
    {
        //sometime it is still in cast play UI(not exit to win root UI),
        //the next dlna url play is starting, then the UI/logo may block the dlna playing.
        //So here exit callback function wait for win cast root UI opening
#ifdef AIRP2P_SUPPORT
        app_data_t * app_data = data_mgr_app_get();
        if (app_data->airp2p_en)
        {
            printf("[%s] wait cast airp2p start tick: %d\n", __func__, (int)time(NULL));
            bool win_cast_airp2p_wait_open(uint32_t timeout);
            win_cast_airp2p_wait_open(20000);
            printf("[%s] wait cast airp2p end tick: %d\n", __func__, (int)time(NULL));
        }
        else
#endif
        {
            printf("[%s] wait cast root start tick: %d\n", __func__, (int)time(NULL));
            bool win_cast_root_wait_open(uint32_t timeout);
            win_cast_root_wait_open(20000);
            printf("[%s] wait cast root end tick: %d\n", __func__, (int)time(NULL));
        }
    }

    if (MSG_TYPE_CAST_IUSB_START == ctl_msg.msg_type)
    {
        printf("[%s] wait um play start tick: %d\n",__func__,(int)time(NULL));
        bool win_um_play_wait_open(uint32_t timeout);
        win_um_play_wait_open(20000);
        printf("[%s] wait um play end tick: %d\n",__func__,(int)time(NULL));
#if CASTING_CLOSE_FB_SUPPORT	
        api_osd_show_onoff(false);
#endif
    }
}

static void aum_event_process_cb(int event, void *param1, void *param2)
{
    control_msg_t ctl_msg = {0};
    int got_data_len;
    int total_data_len ;
    app_data_t* app_data = data_mgr_app_get();
    static int screen_lock = 0;
    static int need_unlock = 0;

    if ((HCCAST_AUM_EVT_GET_FLIP_MODE != event) \
        && (HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS != event) \
        &&(HCCAST_AUM_EVT_GET_ROTATION_INFO != event))
        printf("aum event: %d\n", event);

    switch (event)
    {
        case HCCAST_AUM_EVT_DEVICE_ADD:
            printf("%s(), line:%d. HCCAST_AUM_EVT_DEVICE_ADD\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_DEV_ADD;
            um_start_upgrade = 0;
            g_um_device_connected = 1;
            screen_lock = 0;
            need_unlock = 0;
            network_service_enable_set(false);
            hccast_scene_set_mira_restart_flag(0);
            api_set_wireless_playback_enable(false);
            network_stop_services();
            api_logo_off2(0, 0);
            hccast_um_param_get(&g_um_param);
            break;
        case HCCAST_AUM_EVT_DEVICE_REMOVE:
            printf("%s(), line:%d. HCCAST_AUM_EVT_DEVICE_REMOVE\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_DEV_REMOVE;
            g_um_device_connected = 0;
            network_service_enable_set(true);
            api_set_wireless_playback_enable(true);
            network_start_services();
            break;
        case HCCAST_AUM_EVT_MIRROR_START:
            printf("%s(), line:%d. HCCAST_AUM_EVT_MIRROR_START\n", __func__, __LINE__);
            //hccast_scene_switch(HCCAST_SCENE_AUMIRROR);
            ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_START;
            api_osd_off_time(1000);
#ifdef HID_SUPPORT
#ifdef SUPPORT_UM_SLAVE
            cast_um_hid_start(CAST_HID_SVC_TYPE_AUM, CAST_HID_TYPE_TP_MULTI, CAST_HID_CHANNEL_AUMD);
#else
            cast_um_hid_start(CAST_HID_SVC_TYPE_AUM, CAST_HID_TYPE_TP_MULTI, CAST_HID_CHANNEL_AUMH);
#endif            
            api_mouse_hid_step_set(20);
#endif      
            g_aum_full_screen = -1;
            break;
        case HCCAST_AUM_EVT_MIRROR_STOP:
        {
            printf("%s(), line:%d. HCCAST_AUM_EVT_MIRROR_STOP\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_STOP;
            hccast_um_zoom_info_t um_zoom_info = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}};
            cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
            cast_um_set_dis_zoom(&um_zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
#ifdef HID_SUPPORT
            cast_um_hid_stop();
#endif
            break;
        }    
        case HCCAST_AUM_EVT_IGNORE_NEW_DEVICE:
            break;
        case HCCAST_AUM_EVT_SERVER_MSG:
            break;
        case HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS:

            if (um_start_upgrade == 0)
            {
                ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_START_UPGRADE;
                um_start_upgrade = 1;
            }
            else if (um_start_upgrade == 1)
            {
                got_data_len = (int)param1;
                total_data_len = (int)param2;
                ctl_msg.msg_type = MSG_TYPE_UPG_DOWNLOAD_PROGRESS;
                ctl_msg.msg_code = got_data_len * 100 / total_data_len;

                printf("HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS progress: %d\n", ctl_msg.msg_code);
            }

            break;
        case HCCAST_AUM_EVT_GET_UPGRADE_DATA:

            if (um_start_upgrade == 1)
            {
                pthread_t pid;
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 0x2000);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
                memcpy(&aum_upg_buf_info, param1, sizeof(aum_upg_buf_info));
                um_start_upgrade = 2;
                if (pthread_create(&pid, &attr, aum_burning_process, NULL) != 0)
                {
                    um_start_upgrade = 0;
                    cast_um_free_upg_buf();
                }

                pthread_attr_destroy(&attr);
            }

            break;
        case HCCAST_AUM_EVT_SET_SCREEN_ROTATE:
            data_mgr_cast_rotation_set((int)param1);
            g_um_param.screen_rotate_en = (int)param1;
            break;
        case HCCAST_AUM_EVT_SET_AUTO_ROTATE:
            g_um_param.screen_rotate_auto = (int)param1;
            break;
        case HCCAST_AUM_EVT_SET_FULL_SCREEN:
            data_mgr_cast_um_full_screen_set((int)param1);
            g_um_param.full_screen_en = (int)param1;
            break;
        case HCCAST_AUM_EVT_GET_UPGRADE_BUF:
        {
            hccast_aum_upg_bi_t *bi = (hccast_aum_upg_bi_t *)param1;
            if (bi)
            {
                bi->buf = cast_um_alloc_upg_buf(bi->len);
            }
            break;
        }
        case HCCAST_AUM_EVT_SET_DIS_ASPECT:
            cast_api_aum_set_dis_aspect_mode((hccast_aum_screen_mode_t*)param1);
            break;
        case HCCAST_AUM_EVT_GET_ROTATION_INFO:
            cast_api_aum_get_rotate_info((hccast_aum_screen_mode_t*)param1, (hccast_um_rotate_info_t*)param2);
            if (need_unlock)
            {
                need_unlock = 0;
                screen_lock = 0;
                ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_SCREEN_UNLOCK;
            }
            break;
        case HCCAST_AUM_EVT_HID_CERT_INVALID:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hid_is_demo = true;
            printf("[%s],line:%d. HCCAST_AUM_EVT_HID_CERT_INVALID\n", __func__, __LINE__);
            break;
        case HCCAST_AUM_EVT_HIDM_CERT_INVALID:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hidm_is_demo = true;
            printf("[%s],line:%d. HCCAST_AUM_EVT_HIDM_CERT_INVALID\n", __func__, __LINE__);
            break;
        case HCCAST_AUM_EVT_SCREEN_LOCK:
        {
            unsigned int lock = (unsigned int)param1;
            if (lock == 0)
            {
                if (screen_lock)
                {
                    need_unlock = 1;
                }
            }
            else
            {
                if (!screen_lock)
                {
                    screen_lock = 1;
                    ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_SCREEN_LOCK;
                }
            }
            break;
        }
        default:
            break;
    }
    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }
    
    if (MSG_TYPE_CAST_AUSB_STOP == ctl_msg.msg_type)
    {
        //sometime it is still in cast play UI(not exit to win root UI),
        //the next dlna url play is starting, then the UI/logo may block the dlna playing.
        //So here exit callback function wait for win cast root UI opening
#ifdef AIRP2P_SUPPORT
        app_data_t * app_data = data_mgr_app_get();
        if (app_data->airp2p_en)
        {
            printf("[%s] wait cast airp2p start tick: %d\n", __func__, (int)time(NULL));
            bool win_cast_airp2p_wait_open(uint32_t timeout);
            win_cast_airp2p_wait_open(20000);
            printf("[%s] wait cast airp2p end tick: %d\n", __func__, (int)time(NULL));
        }
        else
#endif
        {
            printf("[%s] wait cast root start tick: %d\n", __func__, (int)time(NULL));
            bool win_cast_root_wait_open(uint32_t timeout);
            win_cast_root_wait_open(20000);
            printf("[%s] wait cast root end tick: %d\n", __func__, (int)time(NULL));
        }
    }

    if (MSG_TYPE_CAST_AUSB_START == ctl_msg.msg_type)
    {
        printf("[%s] wait um play start tick: %d\n", __func__, (int)time(NULL));
        bool win_um_play_wait_open(uint32_t timeout);
        win_um_play_wait_open(20000);
        printf("[%s] wait um play end tick: %d\n", __func__, (int)time(NULL));
#if CASTING_CLOSE_FB_SUPPORT
        api_osd_show_onoff(false);
#endif
    }

}

int cast_usb_mirror_init(void)
{
    hccast_um_param_t um_param = {0};

    if (hccast_um_init() < 0)
    {
        printf("%s(), line:%d. hccast_um_init() fail!\n", __func__, __LINE__);
        return API_FAILURE;
    }

    if (data_mgr_cast_rotation_get())
        um_param.screen_rotate_en = 1;
    else
        um_param.screen_rotate_en = 0;

    um_param.screen_rotate_auto = 1;
    um_param.full_screen_en = data_mgr_cast_um_full_screen_get();
    hccast_um_param_set(&um_param);

    hccast_ium_init(ium_event_process_cb);

#if defined(HID_SINGLE_TOUCH_SUPPORT) || defined(HID_MULTI_TOUCH_SUPPORT)
    hccast_ium_hid_init();
    hccast_aum_hid_init();
#endif
#ifdef HID_MULTI_TOUCH_SUPPORT
    hccast_ium_hidm_init();
    hccast_aum_hidm_init();
#endif

#if defined(SUPPORT_UM_SLAVE)
    hccast_aum_set_resolution(HCCAST_AUM_RES_AUTO);
    hccast_aum_init(aum_event_process_cb);
#endif

    return API_SUCCESS;
}

int cast_usb_mirror_deinit(void)
{
    if (hccast_um_deinit() < 0)
        return API_FAILURE;
    else
        return API_SUCCESS;
}

#ifdef __linux__
#define AUM_UPG_URL "http://172.16.12.81/hccast/linux/%s/hcscreenhybrid/HCFOTA.json"
#else
#define AUM_UPG_URL "http://172.16.12.81/hccast/rtos/%s/hcscreenhybrid/HCFOTA.json"
#endif
#define AUM_APK_URL "https://apk.hichiptech.com/apk/download/hccast/?version=3.4.0" 

int cast_usb_mirror_start(void)
{
    int ret;
    hccast_aum_param_t aum_param = {0};
    sys_data_t* sys_data = data_mgr_sys_get();
    app_data_t* app_data = data_mgr_app_get();
    char *udc_name = NULL;
    hccast_um_dev_type_e gadget_type = HCCAST_UM_DEV_IUM;

    if (!g_um_frame_buf)
    {
        g_um_frame_buf = malloc(DEFAULT_FRM_SIZE);
        g_um_frame_size = DEFAULT_FRM_SIZE;
    }

    int np, port_num = -1;
    np = fdt_node_probe_by_path("/hcrtos/usb_slave_port");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "port_num", 0, &port_num);
    }

    hccast_ium_set_frm_buf(g_um_frame_buf, g_um_frame_size);

#ifdef HID_SUPPORT
    hccast_ium_set_hid_onoff(1);
    hccast_aum_hid_enable(1);
    gadget_type = HCCAST_UM_DEV_IUM_HID;
#endif

    ret = hccast_ium_start(app_data->ium_uuid, ium_event_process_cb);
    if (ret)
    {
        printf("%s(), line:%d. ret = %d\n", __func__, __LINE__, ret);
        return API_FAILURE;
    }

    strcat(aum_param.product_id, (char*)sys_data->product_id);//HCT-AT01
    sprintf(aum_param.fw_url, AUM_UPG_URL, (char*)sys_data->product_id);
    strcat(aum_param.apk_url, AUM_APK_URL);
    strcat(aum_param.aoa_desc, "ElfCast-Screen_Mirror");
    aum_param.fw_version = (unsigned int)sys_data->firmware_version;

    hccast_aum_set_frm_buf(g_um_frame_buf, g_um_frame_size);
    ret = hccast_aum_start(&aum_param, aum_event_process_cb);
    if (ret)
    {
        printf("%s(), line:%d. ret = %d\n", __func__, __LINE__, ret);
        return API_FAILURE;
    }

#ifdef SUPPORT_UM_SLAVE
    if ((0 == port_num) || (1 == port_num))
    {
        g_slave_port = port_num;
    }
    else
    {
        g_slave_port = 0;
    }
    
    udc_name = get_udc_name(g_slave_port);

#if defined(SUPPORT_UAC_GADGET)
#ifdef HID_SUPPORT   
    gadget_type = HCCAST_UM_DEV_IUM_UAC_HID;
#else    
    gadget_type = HCCAST_UM_DEV_IUM_UAC;
#endif
    hccast_aum_slave_start(g_slave_port, udc_name, gadget_type);
#endif
    hccast_ium_slave_start(g_slave_port, udc_name, gadget_type);
#endif

    return API_SUCCESS;
}

int cast_usb_mirror_stop(void)
{
    hccast_ium_stop();
#ifdef SUPPORT_UM_SLAVE
    if ((0 == g_slave_port) || (1 == g_slave_port))
    {
        hccast_ium_slave_stop(g_slave_port);
    }
#endif
    hccast_ium_set_frm_buf(NULL, 0);

#ifdef SUPPORT_UM_SLAVE
    if ((0 == g_slave_port) || (1 == g_slave_port))
    {
        hccast_aum_slave_stop(g_slave_port);
    }
#endif

    hccast_aum_stop();
    hccast_aum_set_frm_buf(NULL, 0);

    cast_um_free_upg_buf();

    if (g_um_frame_buf)
    {
        free(g_um_frame_buf);
        g_um_frame_buf = NULL;
        g_um_frame_size = 0;
    }

    return API_SUCCESS;
}
#endif

int cast_mira_set_default_res(void)
{
#ifdef MIRACAST_SUPPORT
#ifdef SOC_HC15XX
    hccast_mira_res_e res = HCCAST_MIRA_RES_1080P30; // HCCAST_MIRA_RES_720P30
#else
    hccast_mira_res_e res = HCCAST_MIRA_RES_1080P60; // HCCAST_MIRA_RES_720P30
#endif

    hccast_mira_service_set_resolution(res);
#endif

    return 0;
}

int cast_air_set_default_res(void)
{
#ifdef AIRCAST_SUPPORT
#ifdef SOC_HC15XX
    hccast_air_set_resolution(1920, 1080, 30);
#else
    hccast_air_set_resolution(1920, 1080, 60);
#endif
#endif

    return 0;
}

int cast_init(void)
{
#ifdef DLNA_SUPPORT
    hccast_dlna_service_init(hccast_dlna_callback_func);
#ifdef DIAL_SUPPORT
    hccast_dial_service_init(hccast_dial_callback_func);
#endif
#endif

#ifdef MIRACAST_SUPPORT
    hccast_mira_service_init(hccast_mira_callback_func);
    if (data_mgr_de_tv_sys_get() >= TV_LINE_4096X2160_30)
    {
        hccast_mira_service_set_resolution(HCCAST_MIRA_RES_1080F30);
    }
    else
    {
        cast_mira_set_default_res();
    }
#endif

#ifdef HCLINK_SUPPORT
    hccast_hclink_service_init(hccast_hclink_callback_func);
#endif

    hccast_scene_init();
    api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);

    return API_SUCCESS;
}

int cast_deinit(void)
{
#ifdef DLNA_SUPPORT
    hccast_dlna_service_stop();
    hccast_dlna_service_uninit();
#ifdef DIAL_SUPPORT
    hccast_dial_service_stop();
    hccast_dial_service_uninit();
#endif
#endif

#ifdef MIRACAST_SUPPORT
    hccast_mira_service_stop();
    hccast_mira_service_uninit();
#endif

#ifdef AIRCAST_SUPPORT
    hccast_air_service_stop();
#endif

#ifdef USBMIRROR_SUPPORT
    cast_usb_mirror_stop();
    cast_usb_mirror_deinit();
#endif

    return API_SUCCESS;
}

/*
static int cast_get_wifi_mac(unsigned char *mac)
{
    int ret = 0;
    int sock, if_count, i;
    struct ifconf ifc;
    struct ifreq ifr[10];

    if (!mac)
    {
        return 0;
    }

    memset(&ifc, 0, sizeof(struct ifconf));

    sock = socket(AF_INET, SOCK_DGRAM, 0);

    ifc.ifc_len = 10 * sizeof(struct ifreq);
    ifc.ifc_buf = ifr;
    ioctl(sock, SIOCGIFCONF, &ifc);

    if_count = ifc.ifc_len / sizeof(struct ifreq);

    for (i = 0; i < if_count; i ++)
    {
        if (ioctl(sock, SIOCGIFHWADDR, &ifr[i]) == 0)
        {
            memcpy(mac, ifr[i].ifr_hwaddr.sa_data, 6);
            if (!strcmp(ifr[i].ifr_name, "wlan0"))
            {
                return 1;
            }
        }
    }

    return 0;
}
*/

#ifdef DLNA_SUPPORT
int hccast_dlna_callback_func(hccast_dlna_event_e event, void* in, void* out)
{
    app_log(LL_INFO, "[%s] event: %d", __func__,event);
    char *str_tmp = NULL;
    control_msg_t ctl_msg = {0};
    sys_data_t *sys_data = data_mgr_sys_get();

    static char service_name[DLNA_SERVICE_NAME_LEN] = "hccast_dlna";
    static char service_ifname[DLNA_SERVICE_NAME_LEN] = DLNA_BIND_IFNAME;

    switch (event)
    {
        case HCCAST_DLNA_GET_DEVICE_NAME:
        {
            printf("[%s]HCCAST_DLNA_GET_DEVICE_NAME\n",__func__);
            if (in)
            {
                str_tmp = data_mgr_get_device_name();
                if (str_tmp)
                {
                    sprintf((char *)in, "%s_dlna", str_tmp);
                    printf("[%s]HCCAST_DLNA_GET_DEVICE_NAME:%s\n",__func__, str_tmp);
                }
            }
            break;
        }
        case HCCAST_DLNA_GET_DEVICE_PARAM:
        {
            hccast_dlna_param *dlna = (hccast_dlna_param*)in;
            if (dlna)
            {
                str_tmp = data_mgr_get_device_name();
                if (str_tmp)
                {
                    snprintf(service_name, sizeof(service_name), "%s_dlna", str_tmp);
                    printf("[%s]HCCAST_DLNA_GET_DEVICE_PARAM:%s\n",__func__, str_tmp);
                }

                if (hccast_wifi_mgr_get_hostap_status())
                {
                    hccast_wifi_mgr_get_ap_ifname(service_ifname, sizeof(service_ifname));
                }
                else
                {
                    hccast_wifi_mgr_get_sta_ifname(service_ifname, sizeof(service_ifname));
                }

                dlna->svrname = service_name;
                dlna->svrport = DLNA_UPNP_PORT; // need > 49152
                dlna->ifname  = service_ifname;
            }
            break;
        }
        case HCCAST_DLNA_GET_HOSTAP_STATE:
#ifdef NETWORK_SUPPORT
#ifdef WIFI_SUPPORT
            *(int*)in = hccast_wifi_mgr_get_hostap_status();
#endif
#endif
            break;
        case HCCAST_DLNA_HOSTAP_MODE_SKIP_URL:
            ctl_msg.msg_type = MSG_TYPE_DLNA_HOSTAP_SKIP_URL;
            break;
        case HCCAST_DLNA_GET_SAVE_AUDIO_VOL:
            *(int*)in = sys_data->volume;
            break;
        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
        api_control_send_msg(&ctl_msg);

    return 0;
}
#endif

#ifdef DIAL_SUPPORT
int hccast_dial_callback_func(hccast_dial_event_e event, void *in, void *out)
{
    app_log(LL_WARNING, "event: %d", event);
    char *str_tmp = NULL;
    control_msg_t ctl_msg = {0};

    switch (event)
    {
        case HCCAST_DIAL_GET_SVR_NAME:
        {
            if (in)
            {
                str_tmp = data_mgr_get_device_name();
                if (str_tmp)
                {
                    sprintf((char *)in, "%s_dial", str_tmp);
                    app_log(LL_INFO, "HCCAST_DIAL_GET_DEVICE_NAME:%s\n", str_tmp);
                }
            }

            break;
        }

        case HCCAST_DIAL_CONN_CONNECTING:
        {
            app_log(LL_INFO, "[%s] HCCAST_DIAL_CONN_CONNECTING", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_DIAL_CONNECTING;
            m_dial_conn_state = CAST_DIAL_CONN_CONNECTING;
            break;
        }

        case HCCAST_DIAL_CONN_CONNECTED:
        {
            app_log(LL_DEBUG, "[%s] HCCAST_DIAL_CONN_CONNECTED", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_DIAL_CONNECTED;
            m_dial_conn_state = CAST_DIAL_CONN_CONNECTED;
            break;
        }

        case HCCAST_DIAL_CONN_CONNECTED_FAILED:
        {
            app_log(LL_DEBUG, "[%s] HCCAST_DIAL_CONN_CONNECTED_FAILED", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_DIAL_CONNECTED_FAILED;
            break;
        }

        case HCCAST_DIAL_CONN_DISCONNECTED:
        {
            app_log(LL_DEBUG, "[%s] HCCAST_DIAL_CONN_DISCONNECTED", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_DIAL_DISCONNECTED;
            break;
        }

        case HCCAST_DIAL_CONN_DISCONNECTED_ALL:
        {
            app_log(LL_DEBUG, "[%s] HCCAST_DIAL_CONN_DISCONNECTED_ALL", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_DIAL_DISCONNECTED_ALL;
            m_dial_conn_state = CAST_DIAL_CONN_NONE;
            break;
        }

        case HCCAST_DIAL_CTRL_INVALID_CERT:
        {
            app_log(LL_WARNING, "[%s] HCCAST_DIAL_CTRL_INVALID_CERT", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_DIAL_INVALID_CERT;
            m_dial_is_demo = true;
            break;
        }

        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }

    return 0;
}
#endif

#ifdef AIRP2P_SUPPORT
#define SWITCH_TIMEOUT (1000)
#define ABNORMAL_TIMEOUT (20000)
static pthread_mutex_t g_p2p_switch_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_p2p_switch_thread_run = 0;
static pthread_t g_p2p_tid = 0;
static int g_airp2p_thread_run = 0;
static int g_airp2p_connected = 0;
static int g_mira_connecting = 0;
static int g_airp2p_enable = 0;
static int g_mira_p2p_effected = 0;
static int g_p2p_switch_en = 0;

int cast_get_p2p_switch_enable(void)
{
    return g_p2p_switch_en;
}

int cast_set_p2p_switch_enable(int enable)
{
    g_p2p_switch_en = enable;
    return 0;
}

#ifdef __HCRTOS__
#include <uapi/hcuapi/wireless_priv.h>
#include <wireless.h>
extern int iwpriv_cmd(int argc, char **argv, char *resp);

static int cast_p2p_iwpriv_fwcmd(char *cmd)
{
    char *argv[5];
    int argc = 0;
    /*char *resp = calloc(1024, sizeof(char));*/
    argv[argc++] = "iwpriv";
    argv[argc++] = "wlan0";
    argv[argc++] = "fwcmd";
    argv[argc++] = cmd;
    return iwpriv_cmd(argc,argv,NULL);
}

static int cast_p2p_iwpriv_common(char *cmd)
{
    char *argv[5];
    int argc = 0;
    /*char *resp = calloc(1024, sizeof(char));*/
    argv[argc++] = "iwpriv";
    argv[argc++] = "wlan0";
    argv[argc++] = "common";
    argv[argc++] = cmd;
    return iwpriv_cmd(argc,argv,NULL);
}

static inline __attribute__((always_inline)) int
cast_p2p_iw_set_ext(int			skfd,		/* Socket to the kernel */
           char			*ifname,	/* Device name */
           int			request,	/* WE ID */
           struct iwreq *	pwrq)		/* Fixed part of the request */
{
	/* Set device name */
	strncpy(pwrq->ifr_name, ifname, IFNAMSIZ);
	/* Do the request */
	return(ioctl(skfd, request, pwrq));
}

static int cast_p2p_set_monitor_mode(int skfd, char *ifname)
{
	struct iwreq wrq;
	wrq.u.mode = IW_MODE_MONITOR;

	if(cast_p2p_iw_set_ext(skfd, ifname, SIOCSIWMODE, &wrq) < 0)
	{
		printf("%s:set monitor error.\n", __func__);
		return -1;
	}

	return 0;
}

static int cast_p2p_set_managed_mode(int skfd, char *ifname)
{
	struct iwreq wrq;
	wrq.u.mode = IW_MODE_INFRA;

	if(cast_p2p_iw_set_ext(skfd, ifname, SIOCSIWMODE, &wrq) < 0)
	{
		printf("%s:set monitor error.\n", __func__);
		return -1;
	}

	return 0;
}

static void  cast_p2p_set_channel(int channel)
{
    char *argv[5];
    int argc = 0;
    int ret = 0;
    char cmds[32];
    char *resp = calloc(1024, sizeof(char));
    argv[argc++] = "iwpriv";
    argv[argc++] = "wlan0";
    argv[argc++] = "common";
    sprintf(cmds, "air_p2p_monitor,%d", channel);
    /*printf("cmds: %s\n", cmds);*/
    argv[argc++] = cmds;
    /*usleep(1000);*/
    ret = iwpriv_cmd(argc,argv,resp);
    /*printf("ret: %d, resp: %s\n", ret, resp);*/
    free(resp);
}

static void  cast_p2p_enable_airp2p_filter(void)
{
    cast_p2p_iwpriv_fwcmd("mfilter,1");
    /*cast_p2p_iwpriv_fwcmd("rate,1,10,255");*/
    cast_p2p_iwpriv_fwcmd("rate,2,10,255,0,0,0");
    cast_p2p_iwpriv_fwcmd("txtime,64");
    cast_p2p_iwpriv_common("set_ladder_txpower,3");
}

static void  cast_p2p_disable_airp2p_filter(void)
{
    cast_p2p_iwpriv_fwcmd("mfilter,0");
}

static void cast_p2p_restore_airp2p(void)
{
    app_data_t *app_data = data_mgr_app_get();
    int skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
    {
        printf("%s %d Socket error.\n", __func__, __LINE__);
        return;
    }

    cast_p2p_enable_airp2p_filter();
    cast_p2p_set_monitor_mode(skfd, "wlan0");
    cast_p2p_set_channel(app_data->airp2p_ch);
    close(skfd);
    printf("%s\n", __func__);
}

void  cast_p2p_enable_concurrent_mode(void)
{
    if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model())
    {
        char *argv[5];
        int argc = 0;
        int ret = 0;
        char cmds[32];
        char *resp = calloc(1024, sizeof(char));
        argv[argc++] = "iwpriv";
        argv[argc++] = "wlan0";
        argv[argc++] = "common";
        sprintf(cmds, "air_p2p_monitor,%d", 1001);
        /*printf("cmds: %s\n", cmds);*/
        argv[argc++] = cmds;
        /*usleep(1000);*/
        ret = iwpriv_cmd(argc,argv,resp);
        /*printf("ret: %d, resp: %s\n", ret, resp);*/
        free(resp);
    }
}

int cast_detect_p2p_exception(void)
{
    int ret = 0;
    struct ifreq ifr;
    int skfd;

    if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model())
    {
        return 0;
    }

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
    {
        printf("%s socket error.\n", __func__);
        return 0;
    }

    strncpy(ifr.ifr_name, AIRP2P_INTF, IFNAMSIZ);
    ifr.ifr_metric = 0;
    if (ioctl(skfd, SIOCDEVPRIVATE+6, &ifr) < 0)
    {
        printf("%s Detect wifi exception fail.\n", __func__);
        close(skfd);
        return 0;
    }
    
    if (ifr.ifr_metric)
    {
        printf("Detect wifi exception, restore wifi device\n");
        ifr.ifr_metric = 0;
        ret = 1;
        if (ioctl(skfd, SIOCDEVPRIVATE+7, &ifr) < 0)
        {
            printf("%s Reset wifi exception fail.\n", __func__);
        }
    }

    close(skfd);
    return ret;
}

int cast_reset_p2p_exception(void)
{
    int ret = 0;
    struct ifreq ifr;
    int skfd;

    if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model())
    {
        return 0;
    }

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
    {
        printf("%s socket error.\n", __func__);
        return 0;
    }

    strncpy(ifr.ifr_name, AIRP2P_INTF, IFNAMSIZ);
    ifr.ifr_metric = 0;
    if (ioctl(skfd, SIOCDEVPRIVATE+7, &ifr) < 0)
    {
        printf("%s Reset wifi exception fail.\n", __func__);
        close(skfd);
        return 0;
    }
    
    close(skfd);
    return ret;
}

int cast_set_wifi_p2p_state(int enable)
{
    return 0;
}

static int cast_air_get_cur_channel(void)
{
    int ret = 0;
    struct ifreq ifr;
    int skfd;

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
    {
        printf("%s socket error.\n", __func__);
        return 0;
    }

    strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ);
    ifr.ifr_metric = 0;
    if (ioctl(skfd, IW_PRIV_AIRP2P_GET_CH, &ifr) < 0)
    {
        printf("%s fail.\n", __func__);
        close(skfd);
        return 0;
    }

    printf("%s: %d\n", __func__, ifr.ifr_metric);
    if (ifr.ifr_metric < 0) {
        close(skfd);
        return 0;
    }
    close(skfd);
    return ifr.ifr_metric;
}

static void *cast_p2p_switch_thread(void *args)
{
    printf("p2p switch thread is running.\n");
    unsigned long switch_time = 0;
    unsigned long time_now = 0;
    app_data_t *app_data = data_mgr_app_get();

    int skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
    {
        printf("%s %d Socket error.\n", __func__, __LINE__);
        return NULL;
    }

    while (1)
    {
        pthread_mutex_lock(&g_p2p_switch_mutex);
        if (g_p2p_switch_thread_run == 0)
        {
            pthread_mutex_unlock(&g_p2p_switch_mutex);
            break;
        }

        if (hccast_mira_get_stat()
#ifdef HCLINK_SUPPORT
            || hccast_hclink_p2p_is_enable()
#endif
        )
        {
            time_now = api_get_time_ms();
            if(!g_airp2p_connected && !g_mira_connecting /*&& ((time_now - switch_time) > SWITCH_TIMEOUT)*/)
            {
                if(g_airp2p_enable == 0)
                {
                    hccast_wifi_mgr_p2p_send_cmd("P2P_STOP_FIND");
                    if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model())
                    {
                        cast_p2p_enable_airp2p_filter();
                        cast_p2p_set_monitor_mode(skfd, "wlan0");
                        cast_p2p_set_channel(app_data->airp2p_ch);
                    }
                    g_airp2p_enable = 1;
                }
                else
                {
                    hccast_wifi_mgr_p2p_send_cmd("P2P_LISTEN");
                    if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model())
                    {
                        cast_p2p_set_managed_mode(skfd, "wlan0");
                        cast_p2p_disable_airp2p_filter();
                    }
                    g_airp2p_enable = 0;
                }

                switch_time = time_now;
            }
            else
            {
                if (!hccast_air_audio_state_get()
                    && !g_mira_connecting
                    && g_airp2p_connected
#ifdef HCLINK_SUPPORT
                    && !cast_hclink_is_playing()
#endif
                    )
                {
                    if (((api_get_time_ms() - switch_time) > ABNORMAL_TIMEOUT) && hccast_air_connect_state_get())
                    {
                        g_airp2p_connected = 0;
                        printf("%s Reset airp2p connect status here.\n", __func__);
                    }
                }
            }
        }
        else
        {
            switch_time = api_get_time_ms();
        }

        pthread_mutex_unlock(&g_p2p_switch_mutex);

        if(g_airp2p_enable == 0)
            usleep(500 * 1000);

        usleep(1000 * 1000);
    }

    close(skfd);
    printf("p2p switch thread exit.\n");
    return NULL;
}

void cast_p2p_switch_thread_start(void)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);

    if (g_p2p_tid > 0)
    {
        printf("p2p switch thread has run.\n");
        return ;
    }

    g_airp2p_connected = 0;
    g_mira_connecting = 0;
    g_mira_p2p_effected = 0;
    g_p2p_switch_thread_run = 1;
    g_airp2p_enable = 1;
    if (pthread_create(&g_p2p_tid, &attr, cast_p2p_switch_thread, NULL) < 0)
    {
        printf("Create p2p switch thread error.\n");
    }

    pthread_attr_destroy(&attr);
}

void cast_p2p_switch_thread_stop(void)
{
    if (g_p2p_tid > 0)
    {
        g_p2p_switch_thread_run = 0;
        pthread_join(g_p2p_tid, NULL);
        g_p2p_tid = 0;
    }
}

int cast_air_set_p2p_switch(void)
{
    pthread_mutex_lock(&g_p2p_switch_mutex);
    if (g_p2p_switch_en)
    {
        g_airp2p_connected = 1;
        g_airp2p_enable = 1;
        if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model())
        {
            hccast_mira_service_stop();
            cast_p2p_restore_airp2p();
        }
		else if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model())
		{
			hccast_mira_service_stop();
			hccast_net_set_if_updown("p2p0", HCCAST_NET_IF_DOWN);
		}

    }
    pthread_mutex_unlock(&g_p2p_switch_mutex);

    return 0;
}

int cast_mira_set_p2p_switch(void)
{
    pthread_mutex_lock(&g_p2p_switch_mutex);
    if (g_p2p_switch_en)
    {
        if (g_mira_p2p_effected == 0)
        {
            g_mira_connecting = 1;
            g_airp2p_enable = 0;
            g_mira_p2p_effected = 1;
            hccast_air_service_stop();
            hccast_air_p2p_stop();
        }
    }
    pthread_mutex_unlock(&g_p2p_switch_mutex);
    return 0;
}

int cast_reset_p2p_switch_state(void)
{
    pthread_mutex_lock(&g_p2p_switch_mutex);
    if (g_p2p_switch_en)
    {
        g_mira_p2p_effected = 0;
        g_mira_connecting = 0;
        g_airp2p_connected = 0;
        g_airp2p_enable = 1;
        cast_p2p_enable_concurrent_mode();
        app_data_t *app_data = data_mgr_app_get();
        int channel = app_data->airp2p_ch;
        if (app_data->airp2p_ch == 0)
        {
            channel = network_get_airp2p_detected_channel();
        }
        printf("channel: %d\n", channel);
        hccast_air_p2p_start(AIRP2P_INTF, channel);
        hccast_air_service_start();
    }
    pthread_mutex_unlock(&g_p2p_switch_mutex);
    return 0;
}

#else

void  cast_p2p_enable_concurrent_mode(void)
{

}

int cast_detect_p2p_exception(void)
{
    int ret = 0;
    int fd = -1;
    char tmp[20] = {0};
    int len = 0;

    fd = open("/proc/net/hc/airp2p_exception", O_RDWR);
    if (fd < 0)
    {
        printf("%s open error.\n", __func__);
        return 0;
    }

    len = read(fd, tmp, sizeof(tmp));
    if (len > 0)
    {
        if (!strncmp("1", tmp, 1))
        {
           printf("Detect wifi exception, restore wifi device\n");
           write(fd, "0", 1);
           ret = 1;
        }
    }

    close(fd);
    return ret;
}

int cast_reset_p2p_exception(void)
{
    int ret = 0;
    int fd = -1;

    fd = open("/proc/net/hc/airp2p_exception", O_RDWR);
    if (fd < 0)
    {
        printf("%s open error.\n", __func__);
        return 0;
    }

    write(fd, "0", 1);
    close(fd);
    return ret;
}

int cast_set_wifi_p2p_state(int enable)
{
    int fd = -1;

    fd = open("/proc/net/hc/airp2p_enable", O_RDWR);
    if (fd < 0) 
    {
        printf("%s open error.\n", __func__);
        return -1;
    }

    if (enable)
    {
        write(fd, "1", 1);
    }
    else
    {
        write(fd, "0", 1);
    }
    
    close(fd);
    return 0;
}

static void *cast_p2p_switch_thread(void *args)
{
    printf("p2p switch thread is running.\n");
    unsigned long switch_time = 0;
    unsigned long time_now = 0;
    app_data_t *app_data = data_mgr_app_get();
    
    while (1)
    {
        pthread_mutex_lock(&g_p2p_switch_mutex);
        if (g_p2p_switch_thread_run == 0)
        {
            pthread_mutex_unlock(&g_p2p_switch_mutex);
            break;
        }
        
        if (hccast_mira_get_stat())
        {
            time_now = api_get_time_ms();
            if(!g_airp2p_connected && !g_mira_connecting && ((time_now - switch_time) > SWITCH_TIMEOUT)) 
            {
                if(g_airp2p_enable == 0) 
                {
                    hccast_wifi_mgr_p2p_send_cmd("P2P_STOP_FIND");
                    cast_set_wifi_p2p_state(1);
                    hccast_air_p2p_channel_set(app_data->airp2p_ch);
                    g_airp2p_enable = 1;
                } 
                else 
                {
                    hccast_wifi_mgr_p2p_send_cmd("P2P_LISTEN");
                    cast_set_wifi_p2p_state(0);
                    g_airp2p_enable = 0;
                }

                switch_time = time_now;
            }
            else
            {
                if (!hccast_air_audio_state_get() && !g_mira_connecting && g_airp2p_connected)
                {
                    if (((api_get_time_ms() - switch_time) > ABNORMAL_TIMEOUT) && hccast_air_connect_state_get())
                    {
                        g_airp2p_connected = 0;
                        printf("%s Reset airp2p connect status here.\n", __func__);
                    }
                }
            }
        }
        else
        {
            switch_time = api_get_time_ms();
        }
        
        pthread_mutex_unlock(&g_p2p_switch_mutex);

        usleep(100 * 1000);
    }

    printf("p2p switch thread exit.\n");  
    return NULL;
}

void cast_p2p_switch_thread_start(void)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);

    if (g_p2p_tid > 0)
    {
        printf("p2p switch thread has run.\n");
        return ;
    }

    g_airp2p_connected = 0;
    g_mira_connecting = 0;
    g_mira_p2p_effected = 0;
    g_p2p_switch_thread_run = 1;
    g_airp2p_enable = 1;
    if (pthread_create(&g_p2p_tid, &attr, cast_p2p_switch_thread, NULL) < 0)
    {
        printf("Create p2p switch thread error.\n");
    }
    
    pthread_attr_destroy(&attr);
}

void cast_p2p_switch_thread_stop(void)
{
    if (g_p2p_tid > 0)
    {
        g_p2p_switch_thread_run = 0;
        pthread_join(g_p2p_tid, NULL);
        g_p2p_tid = 0;
    }
}

int cast_air_set_p2p_switch(void)
{
    pthread_mutex_lock(&g_p2p_switch_mutex);
    if (g_p2p_switch_en)
    {
        g_airp2p_connected = 1;
        g_airp2p_enable = 1;
        cast_set_wifi_p2p_state(0);
        cast_set_wifi_p2p_state(1);
        app_data_t *app_data = data_mgr_app_get();
        hccast_air_p2p_channel_set(app_data->airp2p_ch);
    }
    pthread_mutex_unlock(&g_p2p_switch_mutex);
    return 0;
}

int cast_mira_set_p2p_switch(void)
{
    pthread_mutex_lock(&g_p2p_switch_mutex);
    if (g_p2p_switch_en)
    {
        if (g_mira_p2p_effected == 0)
        {
            g_mira_connecting = 1;
            g_airp2p_enable = 0;
            g_mira_p2p_effected = 1;
            hccast_air_service_stop();
            hccast_air_p2p_stop();
        }
    }     
    pthread_mutex_unlock(&g_p2p_switch_mutex);
    return 0;
}

int cast_reset_p2p_switch_state(void)
{
    pthread_mutex_lock(&g_p2p_switch_mutex);
    if (g_p2p_switch_en)
    {
        g_mira_p2p_effected = 0;
        g_mira_connecting = 0;
        g_airp2p_connected = 0;
        g_airp2p_enable = 1;
        cast_p2p_enable_concurrent_mode();
        app_data_t *app_data = data_mgr_app_get();
        hccast_air_p2p_start(AIRP2P_INTF, app_data->airp2p_ch);
        hccast_air_service_start();
    }    
    pthread_mutex_unlock(&g_p2p_switch_mutex);
    return 0;
}
#endif
#endif

#ifdef MIRACAST_SUPPORT
static int g_mira_enable_vrotation = 0;//v_screen enable
static int g_mira_v_screen = 0;
static av_area_t g_mira_picture_info = { 0, 0, 1920, 1080};
static int g_mira_pic_vdec_w;
static int g_mira_pic_vdec_h;
static int g_mira_full_vscreen = 0;
static int g_mira_force_detect_en = 0;
static hccast_mira_pic_t g_mira_pic = {1920, 1080};

void cast_mira_set_dis_zoom(hccast_mira_zoom_info_t *mira_zoom_info)
{
    av_area_t src_rect;
    av_area_t dst_rect;
    int dis_active_mode;

    memcpy(&src_rect, &mira_zoom_info->src_rect, sizeof(av_area_t));
    memcpy(&dst_rect, &mira_zoom_info->dst_rect, sizeof(av_area_t));
    dis_active_mode = mira_zoom_info->dis_active_mode;

    cast_api_set_dis_zoom(&src_rect, &dst_rect, dis_active_mode);
}

void cast_api_mira_reset_aspect_mode()
{
    hccast_mira_zoom_info_t mira_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};

    cast_mira_set_dis_zoom(&mira_zoom_info);
    cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
}

static int cast_api_mira_flip_rotate_covert(int flip_mode, int rotation)
{
    int flip_mode_0[4] = {ROTATE_TYPE_0, ROTATE_TYPE_270, ROTATE_TYPE_90, ROTATE_TYPE_180};
    int flip_mode_90[4] = {ROTATE_TYPE_90, ROTATE_TYPE_0, ROTATE_TYPE_180, ROTATE_TYPE_270};
    int flip_mode_180[4] = {ROTATE_TYPE_180, ROTATE_TYPE_90, ROTATE_TYPE_270, ROTATE_TYPE_0};
    int flip_mode_270[4] = {ROTATE_TYPE_270, ROTATE_TYPE_180, ROTATE_TYPE_0, ROTATE_TYPE_90};

    if (ROTATE_TYPE_0 == flip_mode)
    {
        return flip_mode_0[rotation];
    }
    else if (ROTATE_TYPE_90 == flip_mode)
    {
        return flip_mode_90[rotation];
    }
    else if (ROTATE_TYPE_180 == flip_mode)
    {
        return flip_mode_180[rotation];
    }
    else if (ROTATE_TYPE_270 == flip_mode)
    {
        return flip_mode_270[rotation];
    }

    return 0;
}

void cast_api_mira_vscreen_detect_enable(int enable)
{
    struct dis_miracast_vscreen_detect_param mpara = { 0 };
    int fd = -1;

    fd = open("/dev/dis", O_RDWR);
    if (fd < 0)
    {
        return ;
    }

    mpara.distype = DIS_TYPE_HD;
    if (enable)
    {
        mpara.on = 1;
    }
    else
    {
        mpara.on = 0;
    }

    if (m_cast_photo_detect_en)
        mpara.cast_photo_detect = true;

    ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &mpara);

    close(fd);
}

void cast_api_get_mira_picture_area(av_area_t *src_rect)
{
    int fd = open("/dev/dis" , O_RDWR);
    if(fd < 0)
        return;

    dis_screen_info_t picture_info = { 0 };

    picture_info.distype = DIS_TYPE_HD;
    ioctl(fd , DIS_GET_MIRACAST_PICTURE_ARER , &picture_info);
    src_rect->x = picture_info.area.x;
    src_rect->y = picture_info.area.y;
    src_rect->w = picture_info.area.w;
    src_rect->h = picture_info.area.h;

    printf("%s %d %d %d %d\n",__FUNCTION__, 
           src_rect->x , 
           src_rect->y, 
           src_rect->w, 
           src_rect->h);
    close(fd);
}

int cast_api_mira_get_current_pic_info(struct dis_display_info *mpinfo)
{
    int fd = -1;

    fd = open("/dev/dis" , O_WRONLY);
    if(fd < 0)
    {
        return -1;
    }

    mpinfo->distype = DIS_TYPE_HD;
    mpinfo->info.layer = DIS_PIC_LAYER_MAIN;
    ioctl(fd , DIS_GET_DISPLAY_INFO , (uint32_t)mpinfo);
    close(fd);
    return 0;
}

int cast_api_mira_get_video_info(int *width, int *heigth)
{
    struct dis_display_info mpinfo = {0};

    cast_api_mira_get_current_pic_info(&mpinfo);

    if ((!mpinfo.info.pic_height) || (!mpinfo.info.pic_width))
    {
        printf("mpinfo param error.\n");
        return -1;
    }


    if ((mpinfo.info.rotate_mode == ROTATE_TYPE_90 ||mpinfo.info.rotate_mode == ROTATE_TYPE_270)
        && !mpinfo.info.use_de_rotate)
    {
        *width = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
        *heigth = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
    }
    else
    {
        *width = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
        *heigth = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
    }

    printf("video info: rotate=%d, w:%ld, h:%ld\n",
           mpinfo.info.rotate_mode, *width, *heigth);

    return 0;
}

static int cast_mira_get_dis_rotate(int *dis_rotate)
{
    int fd = -1;
    int ret = 0;
    struct dis_display_info dis_info;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    dis_info.distype = DIS_TYPE_HD;
    dis_info.info.layer = DIS_PIC_LAYER_MAIN;
    ret = ioctl(fd, DIS_GET_DISPLAY_INFO, &dis_info);
    
    *dis_rotate = dis_info.info.rotate_mode;
    
    close(fd);
    return ret;
}

int cast_api_mira_reset_vscreen_zoom()
{
    int width_ori = g_mira_pic_vdec_w;
    int flip_rotate = 0;
    int flip_mirror = 0;
    cast_get_flip_info(&flip_rotate, &flip_mirror);
    hccast_mira_zoom_info_t mira_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};
    app_data_t * app_data = data_mgr_app_get();
    int full_vscreen = app_data->mirror_full_vscreen;

    cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
    float w_ratio = 1080/(float)g_mira_picture_info.w;
    float h_ratio = 1920/(float)g_mira_picture_info.h;
    
    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
    {
        mira_zoom_info.src_rect.x = 0;
        mira_zoom_info.src_rect.y = (g_mira_picture_info.x * 1080) / width_ori;
        mira_zoom_info.src_rect.w = 1920;
        mira_zoom_info.src_rect.h = 1080 - 2 * mira_zoom_info.src_rect.y;
        mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;

        if (full_vscreen == 0)
        {
            if (w_ratio >= h_ratio)
            {
                mira_zoom_info.dst_rect.h = g_mira_picture_info.w*h_ratio;
                mira_zoom_info.dst_rect.y = (1080 - mira_zoom_info.dst_rect.h)/2;
            }
            else
            {
                mira_zoom_info.dst_rect.w = g_mira_picture_info.h*w_ratio;
                mira_zoom_info.dst_rect.x = (1920 - mira_zoom_info.dst_rect.w)/2;
            }
        }

        cast_mira_set_dis_zoom(&mira_zoom_info);
    }
    else
    {
        mira_zoom_info.src_rect.x = (g_mira_picture_info.x * 1920) / width_ori;
        mira_zoom_info.src_rect.y = 0;
        mira_zoom_info.src_rect.w = 1920 - 2 * mira_zoom_info.src_rect.x;
        mira_zoom_info.src_rect.h = 1080;
        mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;

        if (full_vscreen == 0)
        {
            if (w_ratio >= h_ratio)
            {
                mira_zoom_info.dst_rect.w = g_mira_picture_info.w*h_ratio*1920/1080;
                mira_zoom_info.dst_rect.x = (1920 - mira_zoom_info.dst_rect.w)/2;
            }
            else
            {
                mira_zoom_info.dst_rect.h = g_mira_picture_info.h*w_ratio*1080/1920;
                mira_zoom_info.dst_rect.y = (1080 - mira_zoom_info.dst_rect.h)/2;
            }
        }

        cast_mira_set_dis_zoom(&mira_zoom_info);
    }
    
    printf("%s\n", __func__);
    
    return 0;   
}

int cast_api_mira_process_rotation_change()
{
    int temp = 0;
    int rotate = 0;
    hccast_mira_zoom_info_t mira_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};
    app_data_t * app_data = data_mgr_app_get();
    int full_vscreen = app_data->mirror_full_vscreen;

    rotate = app_data->mirror_rotation;
    if ((rotate == MIRROR_ROTATE_90) || (rotate == MIRROR_ROTATE_270))
    {
        temp = 1;
    }
    else
    {
        temp = 0;
    }

    //for avoid every time will call back the hccast_mira_vscreen_detect_enable.
    if (temp != g_mira_enable_vrotation)
    {
        if (temp)
        {
            g_mira_enable_vrotation = 1;

            if (g_mira_force_detect_en)
            {
                if (g_mira_v_screen)
                {
                    cast_api_mira_reset_vscreen_zoom();
                }
            }
            else
            {
                cast_api_mira_vscreen_detect_enable(1);
            }
        }
        else
        {
            if (!app_data->mirror_vscreen_auto_rotation || !full_vscreen)
            {
                cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
            }

            if (!g_mira_force_detect_en)      
            {
                cast_api_mira_vscreen_detect_enable(0);
                g_mira_v_screen = 0;
            }
            
            cast_mira_set_dis_zoom(&mira_zoom_info);
            g_mira_enable_vrotation = 0;
        }
    }

    if (g_mira_full_vscreen != full_vscreen && g_mira_enable_vrotation)
    {
        if (g_mira_v_screen)
        {
            cast_api_mira_reset_vscreen_zoom();
        }

        g_mira_full_vscreen = full_vscreen;
    }

    return rotate;
}

int cast_api_mira_get_rotation_info(hccast_mira_rotation_t* rotate_info)
{
    int seting_rotate;
    int rotation_angle = MIRROR_ROTATE_0;
    int flip_mode;
    int flip_rotate;
    app_data_t * app_data = data_mgr_app_get();

    if (!rotate_info)
    {
        return -1;
    }
      
    seting_rotate = cast_api_mira_process_rotation_change();
    cast_get_flip_info(&flip_rotate, &flip_mode);

    if (g_mira_enable_vrotation)
    {
        if (g_mira_v_screen)
        {
            rotation_angle = cast_api_mira_flip_rotate_covert(flip_rotate, seting_rotate);
        }
        else
        {
            if (app_data->mirror_vscreen_auto_rotation)
            {
                rotation_angle = flip_rotate;
            }
            else
                {
                rotation_angle = cast_api_mira_flip_rotate_covert(flip_rotate, seting_rotate);
            }
        }
    }
    else
    {
        rotation_angle = cast_api_mira_flip_rotate_covert(flip_rotate, seting_rotate);
    }

    rotate_info->rotate_angle = rotation_angle;
    rotate_info->flip_mode = flip_mode;

#ifdef HID_SUPPORT
    int width = g_mira_pic.w - 2.0 * g_mira_pic.w / g_mira_pic_vdec_w * g_mira_picture_info.x;
    int height = g_mira_pic.h - 2.0 * g_mira_pic.h / g_mira_pic_vdec_h * g_mira_picture_info.y;

    if (m_cast_photo_detect_en && g_mira_picture_info.y > 0)
    {
        height = g_mira_pic.h;
    }

    hccast_hid_video_info_t hid_video_info = {0};
    hid_video_info.w = width;
    hid_video_info.h = height;
    
    hid_video_info.src_w = g_mira_pic.w;
    hid_video_info.src_h = g_mira_pic.h;
    hid_video_info.full_screen = app_data->mirror_full_vscreen;
    hid_video_info.rotate = rotation_angle;
    hid_video_info.flip = flip_mode;

    hid_video_info.cast_type = HCCAST_HID_SERV_MIRA;

    if (!strcasecmp(m_mira_ua, "HarmonyOS"))
    {
        if (g_mira_v_screen) {
            if (app_data->mirror_full_vscreen && ((seting_rotate == MIRROR_ROTATE_90) || (seting_rotate == MIRROR_ROTATE_270)))
                hid_video_info.full_screen = 1;
            else
                hid_video_info.full_screen = 0;
        } else {
            hid_video_info.full_screen = 1;
        }

        hid_video_info.cast_type = HCCAST_HID_SERV_MIRA2;
    }

    if (hccast_hid_is_started())
        hccast_hid_video_info_set(&hid_video_info);
#endif

    return 0;
}

int cast_api_mira_screen_detect_handle(int is_v_screen)
{
    int width_ori = 1920;       //MIRACAST CAST SEND
    int width_height = 1080;    //MIRACAST CAST SEND
    int flip_rotate = 0;
    int flip_mirror = 0;
    dis_screen_info_t dis_area = {0};
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    av_area_t m_mira_picture_info = {0};
    hccast_mira_zoom_info_t mira_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};  
    app_data_t * app_data = data_mgr_app_get();
    int full_vscreen = app_data->mirror_full_vscreen;
    int vscreen_auto_rotation = app_data->mirror_vscreen_auto_rotation;
    int cast_photo_detect_en = m_cast_photo_detect_en;
    cast_get_flip_info(&flip_rotate, &flip_mirror);

    if(cast_api_mira_get_video_info(&g_mira_pic_vdec_w,  &g_mira_pic_vdec_h) < 0)
    {
        printf("get video info fail.\n"); 
        return 0;
    }

    memcpy(&m_mira_picture_info, &g_mira_picture_info, sizeof(g_mira_picture_info));
    cast_api_get_mira_picture_area(&g_mira_picture_info);
    api_get_screen_info(&dis_area);
    if (dis_area.area.w >= dis_area.area.h)
    {
        ratio_scr = (float)dis_area.area.w / dis_area.area.h;
        src_h = dis_area.area.h;
        src_w = dis_area.area.w;
    }
    else
    {
        ratio_scr = (float)dis_area.area.h / dis_area.area.w;
        src_w = dis_area.area.h;
        src_h = dis_area.area.w;
    }

    if (cast_photo_detect_en)
    {
        if (abs(g_mira_picture_info.w - g_mira_picture_info.h) <= 8)
        {
            printf("1:1 picture.\n");
            is_v_screen = 0;
        }
    }
    else
    {   
       if (g_mira_picture_info.x >= ((((g_mira_pic_vdec_w + 15) >> 4) / 3) << 4))
        {
            is_v_screen = 1;
        }
        else
        {
            is_v_screen = 0;
        }     
    }

    if (is_v_screen)
    {
        printf("V_SCR\n");
        int last_vscreen = g_mira_v_screen;
        g_mira_v_screen = 1;

        if (g_mira_enable_vrotation)
        {
            if (!full_vscreen)
            {
                float w_ratio = 1080/(float)g_mira_picture_info.w;
                float h_ratio = 1920/(float)g_mira_picture_info.h;

                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    mira_zoom_info.src_rect.x = 0;
                    mira_zoom_info.src_rect.y = (g_mira_picture_info.x * 1080) / g_mira_pic_vdec_w;
                    mira_zoom_info.src_rect.w = 1920;
                    mira_zoom_info.src_rect.h = 1080 - 2 * mira_zoom_info.src_rect.y;

                    if (w_ratio >= h_ratio)
                    {
                        mira_zoom_info.dst_rect.h = g_mira_picture_info.w*h_ratio;
                        mira_zoom_info.dst_rect.y = (1080 - mira_zoom_info.dst_rect.h)/2;
                    }
                    else
                    {
                        mira_zoom_info.dst_rect.w = g_mira_picture_info.h*w_ratio;
                        mira_zoom_info.dst_rect.x = (1920 - mira_zoom_info.dst_rect.w)/2;
                    }
                }
                else
                {
                    mira_zoom_info.src_rect.x = (g_mira_picture_info.x * 1920) / g_mira_pic_vdec_w;
                    mira_zoom_info.src_rect.y = 0;
                    mira_zoom_info.src_rect.w = 1920 - 2 * mira_zoom_info.src_rect.x;
                    mira_zoom_info.src_rect.h = 1080;

                    if (w_ratio >= h_ratio)
                    {
                        mira_zoom_info.dst_rect.w = g_mira_picture_info.w*h_ratio*1920/1080;
                        mira_zoom_info.dst_rect.x = (1920 - mira_zoom_info.dst_rect.w)/2;
                    }
                    else
                    {
                        mira_zoom_info.dst_rect.h = g_mira_picture_info.h*w_ratio*1080/1920;
                        mira_zoom_info.dst_rect.y = (1080 - mira_zoom_info.dst_rect.h)/2;
                    }
                }

                mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                cast_mira_set_dis_zoom(&mira_zoom_info);
                cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_NEXTFRAME);
            }
            else
            {
                width_ori = g_mira_pic_vdec_w;
                if (vscreen_auto_rotation)
                {
                    if (last_vscreen)
                    {
                        int dis_rotate;
                        int expect_rotate = cast_api_mira_flip_rotate_covert(flip_rotate, app_data->mirror_rotation);
                        if (cast_mira_get_dis_rotate(&dis_rotate) < 0)
                        {
                            mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                        }
                        else
                        {
                            if (dis_rotate == expect_rotate)
                            {
                                mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                            }
                            else
                            {
                                mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                            }
                        }
                    }
                    else
                    {
                        mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                    }

                    cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_NEXTFRAME);
                }
                else
                {
                    mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                    cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
                }

                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    mira_zoom_info.src_rect.x = 0;
                    mira_zoom_info.src_rect.y = (g_mira_picture_info.x * 1080) / width_ori;
                    mira_zoom_info.src_rect.w = 1920;
                    mira_zoom_info.src_rect.h = 1080 - 2 * mira_zoom_info.src_rect.y;
                    cast_mira_set_dis_zoom(&mira_zoom_info);
                }
                else
                {
                    mira_zoom_info.src_rect.x = (g_mira_picture_info.x * 1920) / width_ori;
                    mira_zoom_info.src_rect.y = 0;
                    mira_zoom_info.src_rect.w = 1920 - 2 * mira_zoom_info.src_rect.x;
                    mira_zoom_info.src_rect.h = 1080;
                    cast_mira_set_dis_zoom(&mira_zoom_info);
                }
            }
        }
        else
        {
            cast_mira_set_dis_zoom(&mira_zoom_info);
        }
    }
    else
    {
        printf("H_SCR\n");
        int last_vscreen = g_mira_v_screen;
        g_mira_v_screen = 0;
        
        if (g_mira_enable_vrotation)
        {
            if (!full_vscreen)
            {
                if (vscreen_auto_rotation)
                {
                    if (cast_photo_detect_en)
                    {
                        ratio_pic = (float)g_mira_picture_info.w / g_mira_picture_info.h;
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            mira_zoom_info.src_rect.x = (g_mira_picture_info.x * 1920) / g_mira_pic_vdec_w;
                            mira_zoom_info.src_rect.y = (g_mira_picture_info.y * 1080) / g_mira_pic_vdec_h;
                            mira_zoom_info.src_rect.w = 1920 - (2 * mira_zoom_info.src_rect.x);
                            mira_zoom_info.src_rect.h = 1080 - (2 * mira_zoom_info.src_rect.y);

                            if (ratio_scr >= ratio_pic)
                            {
                                mira_zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                                mira_zoom_info.dst_rect.x = (1920 - mira_zoom_info.dst_rect.w)/2;
                            }
                            else
                            {
                                mira_zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                                mira_zoom_info.dst_rect.y = (1080 - mira_zoom_info.dst_rect.h)/2;
                            }
                        }
                        else
                        {
                            mira_zoom_info.src_rect.x = (g_mira_picture_info.y * 1920) / g_mira_pic_vdec_h;
                            mira_zoom_info.src_rect.y = (g_mira_picture_info.x * 1080) / g_mira_pic_vdec_w;
                            mira_zoom_info.src_rect.w = 1920 - mira_zoom_info.src_rect.x * 2;
                            mira_zoom_info.src_rect.h = 1080 - mira_zoom_info.src_rect.y * 2;

                            if (ratio_scr >= ratio_pic)
                            {
                                mira_zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                                mira_zoom_info.dst_rect.y = (1080 - mira_zoom_info.dst_rect.h)/2;
                            }
                            else
                            {
                                mira_zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                                mira_zoom_info.dst_rect.x = (1920 - mira_zoom_info.dst_rect.w)/2;
                            }
                        }
                        
                        cast_mira_set_dis_zoom(&mira_zoom_info);
                        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    }        
                    else
                    {
                        mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                        cast_mira_set_dis_zoom(&mira_zoom_info);
                        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
                    }             
                }
                else
                {
                    cast_mira_set_dis_zoom(&mira_zoom_info);
                    cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
                }        
            }
            else
            {
                if (vscreen_auto_rotation)
                {
                    if (cast_photo_detect_en)
                    {
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            mira_zoom_info.src_rect.x = (g_mira_picture_info.x * 1920) / g_mira_pic_vdec_w;
                            mira_zoom_info.src_rect.y = (g_mira_picture_info.y * 1080) / g_mira_pic_vdec_h;
                            mira_zoom_info.src_rect.w = 1920 - (2 * mira_zoom_info.src_rect.x);
                            mira_zoom_info.src_rect.h = 1080 - (2 * mira_zoom_info.src_rect.y);
                        }
                        else
                        {
                            mira_zoom_info.src_rect.x = (1920 * g_mira_picture_info.y) / 1080;
                            mira_zoom_info.src_rect.w = 1920 - mira_zoom_info.src_rect.x * 2;
                            mira_zoom_info.src_rect.y = 1080 * g_mira_picture_info.x / 1920;
                            mira_zoom_info.src_rect.h = 1080 - mira_zoom_info.src_rect.y * 2;
                        }

                        if (last_vscreen)
                        {
                            mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                        }
                        else
                        {
                            int dis_rotate;
                            int expect_rotate = flip_rotate;
                            if (cast_mira_get_dis_rotate(&dis_rotate) < 0)
                            {
                                mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                            }
                            else
                            {
                                if (dis_rotate == expect_rotate)
                                {
                                    mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                                }
                                else
                                {
                                    mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                                }
                            }
                        }

                        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, mira_zoom_info.dis_active_mode);
                        cast_mira_set_dis_zoom(&mira_zoom_info);
                    }
                    else
                    {
                        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
                        mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                        cast_mira_set_dis_zoom(&mira_zoom_info);
                    }
                }
                else
                {
                    if (cast_photo_detect_en)
                    {
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            mira_zoom_info.src_rect.x = 0;
                            mira_zoom_info.src_rect.y = (g_mira_picture_info.x * 1080) / g_mira_pic_vdec_w;
                            mira_zoom_info.src_rect.w = 1920;
                            mira_zoom_info.src_rect.h = 1080 - 2 * mira_zoom_info.src_rect.y;
                        }
                        else
                        {
                            mira_zoom_info.src_rect.x = (g_mira_picture_info.x * 1920) / g_mira_pic_vdec_w;
                            mira_zoom_info.src_rect.y = 0;
                            mira_zoom_info.src_rect.w = 1920 - 2 * mira_zoom_info.src_rect.x;
                            mira_zoom_info.src_rect.h = 1080;
                        }
                        
                        mira_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, mira_zoom_info.dis_active_mode);
                        cast_mira_set_dis_zoom(&mira_zoom_info);
                    }
                    else
                    {
                        cast_mira_set_dis_zoom(&mira_zoom_info);
                        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    }
                }
            }
        }
        else
        {
            cast_mira_set_dis_zoom(&mira_zoom_info);
        }
    }

    return 0;
}

int hccast_mira_callback_func(hccast_mira_event_e event, void* in, void* out)
{
    control_msg_t ctl_msg = {0};
    char *str_tmp = NULL;
    app_data_t * app_data = data_mgr_app_get();
    static int vdec_first_show = 0;
    static int ui_logo_close = 0;
    static uint8_t g_vol = 100;
    static int mira_cat = 0;

    switch (event)
    {
        case HCCAST_MIRA_GET_DEVICE_NAME:
        {
            if (in)
            {
                str_tmp = data_mgr_get_device_name();
                if (str_tmp)
                {
#ifdef AIRP2P_SUPPORT                
                    if (app_data->airp2p_en)
                    {
                        sprintf((char *)in, "%s_p2p", str_tmp);
                    }
                    else
#endif                   
                    {
                        sprintf((char *)in, "%s_mira", str_tmp);
                    }     
                    app_log(LL_INFO, "HCCAST_MIRA_GET_DEVICE_NAME:%s\n", str_tmp);
                }
            }
            break;
        }
        case HCCAST_MIRA_GET_DEVICE_PARAM:
        {
            hccast_wifi_p2p_param_t *p2p_param = (hccast_wifi_p2p_param_t*)in;
            if (p2p_param)
            {
                str_tmp = data_mgr_get_device_name();
                if (str_tmp)
                {
#ifdef AIRP2P_SUPPORT                
                    if (app_data->airp2p_en)
                    {
                        sprintf((char *)p2p_param->device_name, "%s_p2p", str_tmp);
                    }
                    else
#endif                    
                    {
                        sprintf((char *)p2p_param->device_name, "%s_mira", str_tmp);
                    }      
                }

                char p2p_ifname[32] = {0};
                hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
                snprintf(p2p_param->p2p_ifname, sizeof(p2p_param->p2p_ifname), "%s", p2p_ifname);
#ifdef AIRP2P_SUPPORT
                if (cast_get_p2p_switch_enable())
                {
                    p2p_param->listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                }
                else
#endif
                {
                    int ch = hccast_wifi_mgr_get_current_freq();
                    if (ch > 0)
                    {
                        if (hccast_wifi_mgr_get_hostap_status())
                        { // AP
                            // Some Special models P2P listen channel must be consistent with AP
                            if (HCCAST_NET_WIFI_8800D == network_wifi_module_get())
                            {
                                p2p_param->listen_channel = ch;
                            }
                            else if (1 == ch || 6 == ch || 11 == ch)
                            {
                                p2p_param->listen_channel = ch;
                            }
                            else
                            {
                                p2p_param->listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                            }
                        }
                        else if (ch >= 36)
                        { // STA 5G
                            p2p_param->listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                        }
                        else if ((ch == 1) || (ch >= 11))
                        { // STA 2.4G
                            p2p_param->listen_channel = 6;
                        }
                        else
                        {
                            p2p_param->listen_channel = 1;
                        }
                        if (HCCAST_NET_WIFI_ECR6600U == network_wifi_module_get())
                        {
                            p2p_param->listen_channel = ch;
                        }
                    }
                    else
                    {
                        p2p_param->listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                    }
                }
            }
            break;
        }
        case HCCAST_MIRA_SSID_DONE:
        {
            app_log(LL_DEBUG, "[%s]HCCAST_MIRA_SSID_DONE\n",__func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_SSID_DONE;
            break;
        }
        case HCCAST_MIRA_GET_CUR_WIFI_INFO:
        {
            app_log(LL_DEBUG, "[%s]HCCAST_MIRA_GET_CUR_WIFI_INFO\n",__func__);
            hccast_wifi_ap_info_t *cur_ap;
            char* cur_ssid = app_get_connecting_ssid();
            cur_ap = data_mgr_get_wifi_info(cur_ssid);
            if(cur_ap)
            {
                memcpy(in, cur_ap, sizeof(hccast_wifi_ap_info_t));
            }
            if (HCCAST_NET_WIFI_ECR6600U == hccast_wifi_mgr_get_wifi_model() \
                && ((hccast_wifi_ap_info_t*)in)->encryptMode != HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP \
                && ((hccast_wifi_ap_info_t*)in)->encryptMode != HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP \
                )
                ((hccast_wifi_ap_info_t*)in)->encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE;
            break;
        }
        case HCCAST_MIRA_CONNECT:
        {
            //miracast connect start
            app_log(LL_DEBUG, "[%s]HCCAST_MIRA_CONNECT\n",__func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_CONNECTING;
#ifdef AIRP2P_SUPPORT
            cast_mira_set_p2p_switch();
#endif
            break;
        }
        case HCCAST_MIRA_CONNECTED:
        {
#ifdef HID_SUPPORT
            if ((app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_UIBC
                || app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_AUTO)
                && !cast_is_uibc_blacklisted())
            {
                if (hc_evdev_device_count_get(api_touchpad_evdev_handle_get()))
                {
                    hccast_mira_dev_t dev = {0};
                    dev.cat     = HCCAST_MIRA_CAT_HID;
                    dev.path    = 1; // 1=USB
                    dev.type    = HID_MULTI_TOUCH; // 3=HID_MULTI_TOUCH
                    dev.valid   = 1;
                    hccast_mira_uibc_add_device(&dev);

                    dev.cat     = HCCAST_MIRA_CAT_GENERIC;
                    hccast_mira_uibc_add_device(&dev);
                }
            }
#endif

            //miracast connect success
            app_log(LL_DEBUG, "[%s]HCCAST_MIRA_CONNECTED\n",__func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_CONNECTED;
            break;
        }
        case HCCAST_MIRA_DISCONNECT:
        {
            //miracast disconnect
            app_log(LL_DEBUG, "[%s]HCCAST_MIRA_DISCONNECT\n",__func__);
            break;
        }

        case HCCAST_MIRA_START_DISP:
        {
            //miracast start
            printf("[%s] HCCAST_MIRA_START_DISP [%d:%d]\n",__func__, vdec_first_show, ui_logo_close);
            g_vol = cast_api_get_volume();
            cast_api_set_volume(100);
            printf("%s set vol %d->100\n", __func__, g_vol);
#ifdef USBMIRROR_SUPPORT
            cast_usb_mirror_stop();
#endif
            ui_logo_close = 1;
            api_logo_off2(0,0);
            cast_api_set_volume(0);//set to mute until recv HCCAST_MIRA_START_FIRST_FRAME_DISP event.
            g_mira_full_vscreen = app_data->mirror_full_vscreen;
            m_cast_photo_detect_en = app_data->cast_photo_detect_en;
            
            int rotate = app_data->mirror_rotation;
            if ((rotate == MIRROR_ROTATE_90) || (rotate == MIRROR_ROTATE_270))
            {
                cast_api_mira_vscreen_detect_enable(1);
                g_mira_enable_vrotation = 1;
            }
            else
            {
                cast_api_mira_vscreen_detect_enable(0);
                g_mira_enable_vrotation = 0;
            }

            cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_NEXTFRAME);
            cast_set_drv_hccast_type(CAST_TYPE_MIRACAST);
#ifdef __HCRTOS__
            set_eswin_drop_out_of_order_packet_flag(1);
#endif

#ifdef HID_SUPPORT
            int mira_support = hccast_mira_uibc_get_supported(NULL);
            if(app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_BLE
            || app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_AUTO)
            {
                mira_cat = hccast_mira_uibc_get_device_cat(HID_MULTI_TOUCH);
                if (mira_support == HCCAST_MIRA_CAT_NONE || mira_cat == HCCAST_MIRA_CAT_NONE)
                {
                    hccast_mira_get_useragent(m_mira_ua, sizeof(m_mira_ua));
                    if (!strcasecmp(m_mira_ua, "HarmonyOS"))
                    {
                        cast_ble_hid_start(CAST_HID_SVC_TYPE_MIRA2, CAST_HID_TYPE_TP_MULTI, CAST_HID_CHANNEL_BT);
                    }
                    else
                    {
                        cast_ble_hid_start(CAST_HID_SVC_TYPE_MIRA, CAST_HID_TYPE_TP_MULTI, CAST_HID_CHANNEL_BT);
                    }
                    g_mira_force_detect_en = 1;
                }
            }
#endif

            if (g_mira_force_detect_en)
            {
                cast_api_mira_vscreen_detect_enable(1);
            }

            break;
        }
        case HCCAST_MIRA_START_FIRST_FRAME_DISP:
        {
            printf("[%s] HCCAST_MIRA_START_FIRST_FRAME_DISP [%d:%d]\n",__func__, vdec_first_show, ui_logo_close);

            vdec_first_show = 1;
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_START;
            cast_api_set_volume(100);
            
            break;
        }
        case HCCAST_MIRA_STOP_DISP:
        {
            //miracast stop
            printf("[%s] HCCAST_MIRA_STOP_DISP [%d:%d]\n",__func__, vdec_first_show, ui_logo_close);
#ifdef __HCRTOS__
            set_eswin_drop_out_of_order_packet_flag(0);
#endif
            g_mira_enable_vrotation = 0;
            g_mira_v_screen = 0;
            cast_api_mira_reset_aspect_mode();
            cast_api_set_volume(g_vol);
            cast_api_mira_vscreen_detect_enable(0);
            cast_set_drv_hccast_type(CAST_TYPE_NONE);
            printf("%s reset vol 100->%d\n", __func__, g_vol);

#ifdef HID_SUPPORT
            if(app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_BLE)
            {
                cast_ble_hid_stop();
            }
            else if (app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_UIBC)
            {
                uibc_hid_disable();
            }
            else if (app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_AUTO)
            {
                if (mira_cat == HCCAST_MIRA_CAT_NONE)
                    cast_ble_hid_stop();
                else 
                    uibc_hid_disable();
            }
            g_mira_force_detect_en = 0;
#endif
            if((vdec_first_show == 0) && (ui_logo_close == 1))
            {   
                //If there is a logo on the ui menu, please display the corresponding ui menu logo again.
                if (app_data->airp2p_en)
                {
                    //mean p2p mode.
                    //api_logo_show("P2P.logo");
                }
                else
                {
                    //mean classics mode.
                    api_logo_show(NULL);
                }
                ui_logo_close = 0;
#ifdef USBMIRROR_SUPPORT
                cast_usb_mirror_start();
#endif
                return 0;
            }
            vdec_first_show = 0;
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_STOP;
#ifdef USBMIRROR_SUPPORT
            cast_usb_mirror_start();
#endif
            break;
        }
        case HCCAST_MIRA_RESET:
        {
            printf("[%s] HCCAST_MIRA_RESET\n", __func__);
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_RESET;
            ctl_msg.msg_code = *(uint32_t*) in;
            bool *valid = (bool*) out;
            if (valid)
            {
                *valid = true;
            }
            break;
        }
        case HCCAST_MIRA_GET_MIRROR_QUICK_MODE_NUM:
        {
            if(app_data->mirror_mode == 1)
            {
                *(int*)in = 2;
            }
            else if(app_data->mirror_mode == 2)
            {
                *(int*)in = 6;       
            }
            else
            {
                printf("[%s] unkown mirror mode.\n", __func__);
            }

            break;
        }
        case HCCAST_MIRA_GET_MIRROR_ROTATION_INFO:
            cast_api_mira_get_rotation_info((hccast_mira_rotation_t*)out);
            break;
        case HCCAST_MIRA_MIRROR_SCREEN_DETECT_NOTIFY:
        {
            int v_screen;
            if (in)
            {
                v_screen = *(unsigned long*)in;
                cast_api_mira_screen_detect_handle(v_screen);   
            }    
            break;
        }    

        case HCCAST_MIRA_GOT_IP:
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_GOT_IP;
            break;

        case HCCAST_MIRA_GET_CONTINUE_ON_ERROR:
            if (out)
            {
                *(uint8_t *)out = app_data->mira_continue_on_error;
            }
            break;

#ifdef HID_SUPPORT
        case HCCAST_MIRA_UIBC_ENABLE:
        {
            if (app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_UIBC
            || app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_AUTO)
            {
                uibc_hid_enable();
#ifdef BLUETOOTH_HID_SUPPORT
                uibc_funckey_callback_register((void *)cast_hid_queue_event_feed);
#endif
                g_mira_force_detect_en = 1;
                cast_api_mira_vscreen_detect_enable(1);
            }
            break;
        }
        case HCCAST_MIRA_UIBC_DISABLE:
        {
            if (app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_UIBC
            || app_data->cast_backctrl_method == CAST_BACKCTRL_METHOD_AUTO)
            {
                uibc_hid_disable();
                g_mira_force_detect_en = 0;
            }
            break;
        }
#endif
        default:
            break;

    }

    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }

    if (MSG_TYPE_CAST_MIRACAST_STOP == ctl_msg.msg_type)
    {
        //printf("[%s] wait cast root start tick: %d\n",__func__,(int)time(NULL));
#ifdef AIRP2P_SUPPORT
        if (app_data->airp2p_en)
        {
            bool win_cast_airp2p_wait_open(uint32_t timeout);
            win_cast_airp2p_wait_open(20000);
        }
        else
#endif  
        {
            bool win_cast_root_wait_open(uint32_t timeout);
            win_cast_root_wait_open(20000);
        }
        //printf("[%s] wait cast root end tick: %d\n",__func__,(int)time(NULL));
    }

    if (MSG_TYPE_CAST_MIRACAST_START == ctl_msg.msg_type)
    {
        //printf("[%s] wait cast play start tick: %d\n",__func__,(int)time(NULL));
        bool win_cast_play_wait_open(uint32_t timeout);
        win_cast_play_wait_open(20000);
        //printf("[%s] wait cast play end tick: %d\n",__func__,(int)time(NULL));
#if CASTING_CLOSE_FB_SUPPORT	
        api_osd_show_onoff(false);
#endif

#ifdef HID_SUPPORT
        int cat = hccast_mira_uibc_get_supported(NULL);
        if (cat == HCCAST_MIRA_CAT_NONE)
        {
            ctl_msg.msg_type = MSG_TYPE_CAST_MIRACAST_UIBC_UNSUPPORTED;
            api_control_send_msg(&ctl_msg);
            // show ui hint 
        }
#endif

    }

    return 0;
}

#endif

#ifdef HCLINK_SUPPORT
typedef struct
{
    av_area_t src_rect;
    av_area_t dst_rect;
    int dis_active_mode;
} cast_hclink_zoom_info_t;

static int g_hclink_full_screen = -1;
static hccast_hclink_param_t g_hclink_param;
static int g_hclink_start_upgrade = 0;//0--idel, 1--download, 2--burning.
static char *g_hclink_upgrade_buf = NULL;
static unsigned int g_hclink_upgrade_size = 0;
static unsigned int g_hclink_playing = 0;
static unsigned int g_hclink_mode = CAST_HCLINK_MODE_P2P;
static int64_t g_msec_backup = 0;
static bool g_hclink_is_demo = false;

bool cast_hclink_is_demo(void)
{
    return g_hclink_is_demo;
}

static void cast_hclink_free_upg_buf(void)
{
    if (g_hclink_upgrade_buf)
    {
        free(g_hclink_upgrade_buf);
        g_hclink_upgrade_buf = NULL;
        g_hclink_upgrade_size = 0;
    }
}

static char *cast_hclink_alloc_upg_buf(int buf_len)
{
    char *upg_buf = NULL;

    if (g_hclink_start_upgrade == 0)
    {
        cast_hclink_free_upg_buf();
        g_hclink_upgrade_buf = malloc(buf_len);
        g_hclink_upgrade_size = buf_len;
        upg_buf = g_hclink_upgrade_buf;
        printf("hclink upg fw size: %d\n", buf_len);
    }

    return upg_buf;
}

static void *cast_hclink_burning_process(void *arg)
{
    sys_upg_flash_burn(g_hclink_upgrade_buf, g_hclink_upgrade_size);

    g_hclink_start_upgrade = 0;
    cast_hclink_free_upg_buf();

    return NULL;
}

static void cast_hclink_set_dis_zoom(cast_hclink_zoom_info_t *zoom_info)
{
    av_area_t src_rect;
    av_area_t dst_rect;
    int dis_active_mode;

    memcpy(&src_rect, &zoom_info->src_rect, sizeof(av_area_t));
    memcpy(&dst_rect, &zoom_info->dst_rect, sizeof(av_area_t));
    dis_active_mode = zoom_info->dis_active_mode;

    cast_api_set_dis_zoom(&src_rect, &dst_rect, dis_active_mode);
}

void cast_hclink_mirror_rotate_init(void)
{
    hccast_hclink_param_t p2p_param = {0};
    app_data_t *app_data = data_mgr_app_get();

    p2p_param.screen_rotate = app_data->mirror_rotation;
    p2p_param.screen_rotate_auto = app_data->mirror_vscreen_auto_rotation;
    p2p_param.full_screen_en = app_data->mirror_full_vscreen;

    hccast_hclink_param_set(&p2p_param);
}

int cast_hclink_service_start(void)
{
    hccast_hclink_args_t hclink_args = {0};
    sys_data_t *sys_data = data_mgr_sys_get();
    app_data_t *app_data = data_mgr_app_get();

    cast_hclink_mirror_rotate_init();

    strncpy(hclink_args.service_name, (char*)data_mgr_get_device_name(), sizeof(hclink_args.service_name));
    strcat(hclink_args.product_id, sys_data->product_id);
    snprintf(hclink_args.fw_url, sizeof(hclink_args.fw_url), APK_UPG_CONIG_URL, sys_data->product_id);
    strcat(hclink_args.apk_url, HCLINK_APK_URL);
    hclink_args.fw_version = (uint32_t)sys_data->firmware_version;
#ifdef CONFIG_SOC_HC15XX
    hclink_args.fps = 30;
    hclink_args.baudrate = 4000000;
#endif

    if (g_hclink_mode == CAST_HCLINK_MODE_P2P)
    {
        hclink_args.mode = HCCAST_HCLINK_MODE_P2P;
    }
    else
    {
        hclink_args.mode = HCCAST_HCLINK_MODE_AP;
    }

#ifdef CONFIG_APPS_HCLINK_VIDEO_FORMAT_MJPEG
    hclink_args.video_format = HCCAST_HCLINK_VIDEO_FORMAT_JPEG;
    hccast_hclink_resolution_set(HCCAST_HCLINK_RES_1024X768);
#else
    hclink_args.video_format = HCCAST_HCLINK_VIDEO_FORMAT_H264;
#endif

    return hccast_hclink_service_start(&hclink_args);
}

int cast_hclink_service_stop(void)
{
    hccast_hclink_service_stop();
    cast_hclink_free_upg_buf();
    return 0;
}

int cast_hclink_is_playing(void)
{
    return g_hclink_playing;
}

int cast_hclink_set_mode(int mode)
{
    g_hclink_mode = mode;
    return 0;
}

int cast_hclink_get_mode(void)
{
    return g_hclink_mode;
}

static int cast_api_hclink_rotate_type_convert(int rotate_mode)
{
    rotate_type_e rotate_angle = 0;

    switch (rotate_mode)
    {
        case HCCAST_HCLINK_SCREEN_ROTATE_0:
            rotate_angle = ROTATE_TYPE_0;
            break;
        case HCCAST_HCLINK_SCREEN_ROTATE_90:
            rotate_angle = ROTATE_TYPE_90;
            break;
        case HCCAST_HCLINK_SCREEN_ROTATE_180:
            rotate_angle = ROTATE_TYPE_180;
            break;
        case HCCAST_HCLINK_SCREEN_ROTATE_270:
            rotate_angle = ROTATE_TYPE_270;
            break;
        default:
            rotate_angle = ROTATE_TYPE_0;
            break;
    }

    return rotate_angle;
}

static int cast_api_hclink_drv_rotate_type_convert(int rotate_mode)
{
    hccast_hclink_rotate_e rotate_angle = 0;

    switch (rotate_mode)
    {
        case ROTATE_TYPE_0:
            rotate_angle = HCCAST_HCLINK_SCREEN_ROTATE_0;
            break;
        case ROTATE_TYPE_90:
            rotate_angle = HCCAST_HCLINK_SCREEN_ROTATE_90;
            break;
        case ROTATE_TYPE_180:
            rotate_angle = HCCAST_HCLINK_SCREEN_ROTATE_180;
            break;
        case ROTATE_TYPE_270:
            rotate_angle = HCCAST_HCLINK_SCREEN_ROTATE_270;
            break;
        default:
            rotate_angle = HCCAST_HCLINK_SCREEN_ROTATE_0;
            break;
    }

    return rotate_angle;
}

static int cast_api_hclink_drv_flip_type_convert(int flip_mode)
{
    hccast_hclink_flip_e rotate_angle = 0;

    switch (flip_mode)
    {
        case MIRROR_TYPE_NONE:
            rotate_angle = HCCAST_HCLINK_SCREEN_FLIP_NONE;
            break;
        case MIRROR_TYPE_LEFTRIGHT:
            rotate_angle = HCCAST_HCLINK_SCREEN_FLIP_LEFTRIGHT;
            break;
        case MIRROR_TYPE_UPDOWN:
            rotate_angle = HCCAST_HCLINK_SCREEN_FLIP_UPDOWN;
            break;
        default:
            rotate_angle = HCCAST_HCLINK_SCREEN_FLIP_NONE;
            break;
    }

    return rotate_angle;
}

static int cast_api_hclink_set_dis_aspect_mode(hccast_hclink_screen_mode_t *screen_mode)
{
    hccast_hclink_param_t hclink_param;
    cast_hclink_zoom_info_t zoom_info = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, 0};
    rotate_type_e rotate_seting_angle;
    rotate_type_e display_rotate = 0;
    int full_screen = 0;
    int flip_rotate = 0;
    int flip_mirror = 0;
    float ratio;
    dis_screen_info_t dis_area = {0};
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    float src_screen_ratio = 0.0;
    float src_video_ratio = 0.0;
    int active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
    int dis_mode;

    if (!screen_mode)
    {
        return -1;
    }

    api_get_screen_info(&dis_area);
    memcpy(&hclink_param, &g_hclink_param, sizeof(hclink_param));
    cast_get_flip_info(&flip_rotate, &flip_mirror);
    rotate_seting_angle = cast_api_hclink_rotate_type_convert(hclink_param.screen_rotate);

    src_screen_ratio = (float)screen_mode->screen_width / screen_mode->screen_height;
    src_video_ratio = (float)screen_mode->video_width / screen_mode->video_height;

    if (src_screen_ratio == src_video_ratio) //No black border.
    {
        printf("Video no black border.\n");
        if (!screen_mode->mode)//VSCR
        {
            if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
            {
                if (hclink_param.full_screen_en)
                {
                    full_screen = 1;
                    dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    full_screen = 0;
                    dis_mode = DIS_PILLBOX;
                }
            }
            else
            {
                dis_mode = DIS_PILLBOX;
            }
        }
        else
        {
            if (((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90)) && !hclink_param.screen_rotate_auto)
            {
                dis_mode = DIS_PILLBOX;
            }
            else
            {
                if (hclink_param.full_screen_en)
                {
                    full_screen = 1;
                    dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    full_screen = 0;
                    dis_mode = DIS_PILLBOX;
                }
            }
        }
    }
    else
    {
        if (dis_area.area.w >= dis_area.area.h)
        {
            ratio_scr = (float)dis_area.area.w / dis_area.area.h;
            src_h = dis_area.area.h;
            src_w = dis_area.area.w;
        }
        else
        {
            ratio_scr = (float)dis_area.area.h / dis_area.area.w;
            src_w = dis_area.area.h;
            src_h = dis_area.area.w;
        }

        if (screen_mode->mode)
        {
            ratio_pic = (float)screen_mode->screen_width / screen_mode->screen_height;
        }
        else
        {
            ratio_pic = (float)screen_mode->screen_height / screen_mode->screen_width;
        }

        printf("screen w: %d, h: %d, radio: %f %f\n", dis_area.area.w, dis_area.area.h, ratio_scr, ratio_pic);

        if (!screen_mode->mode)//VSCR
        {
            ratio = (float)screen_mode->screen_height / (float)screen_mode->screen_width;
            if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
            {
                if (ratio > 1.8)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        zoom_info.src_rect.h = (screen_mode->screen_width * 1920) / screen_mode->screen_height;
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;
                    }
                    else
                    {
                        int tmp_h = (screen_mode->screen_width * 1920) / screen_mode->screen_height;
                        zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                        zoom_info.src_rect.h = 1080;
                        zoom_info.src_rect.y = 0;
                    }
                }
                else
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        zoom_info.src_rect.w = (screen_mode->screen_height * 1080) / screen_mode->screen_width;
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                    }
                    else
                    {
                        int tmp_w = (screen_mode->screen_height * 1080) / screen_mode->screen_width;
                        zoom_info.src_rect.h = tmp_w * 1080 / 1920;
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;
                        zoom_info.src_rect.w = 1920;
                        zoom_info.src_rect.x = 0;
                    }
                }

                if (hclink_param.full_screen_en)
                {
                    full_screen = 1;
                }
                else
                {
                    full_screen = 0;

                    if (ratio_scr >= ratio_pic)
                    {
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                            zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w) / 2;
                        }
                        else
                        {
                            zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                            zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h) / 2;
                        }
                    }
                    else
                    {
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                            zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h)/2;
                        }
                        else
                        {
                            zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                            zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w) / 2;
                        }
                    }
                }

                dis_mode = DIS_NORMAL_SCALE;
            }
            else
            {
                //Fix for fold phone.
                if (ratio < 1.8)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        //(screen_mode->screen_height * 1080) / screen_mode->screen_width / 1920 * 1080;
                        zoom_info.src_rect.h = screen_mode->screen_height * 1080 * 1080 / 1920 / screen_mode->screen_width;
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;

                        zoom_info.dst_rect.w = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w;
                        zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w) / 2;
                    }
                    else
                    {
                        int tmp_h = screen_mode->screen_height * 1080 * 1080 / 1920 / screen_mode->screen_width;
                        zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                        zoom_info.src_rect.h = 1080;
                        zoom_info.src_rect.y = 0;

                        zoom_info.dst_rect.h = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w * 1080 / 1920;
                        zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h) / 2;
                    }

                    dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    dis_mode = DIS_PILLBOX;
                }

                full_screen = 0;
            }
        }
        else if (screen_mode->mode)
        {
            ratio = (float)screen_mode->screen_width / (float)screen_mode->screen_height;
            if ((rotate_seting_angle == ROTATE_TYPE_180) || (rotate_seting_angle == ROTATE_TYPE_0) || hclink_param.screen_rotate_auto)
            {
                if (ratio > 1.8)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        zoom_info.src_rect.h = (screen_mode->screen_height * 1920) / screen_mode->screen_width;
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;
                    }
                    else
                    {
                        int tmp_h = (screen_mode->screen_height * 1920) / screen_mode->screen_width;
                        zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                        zoom_info.src_rect.h = 1080;
                        zoom_info.src_rect.y = 0;
                    }
                }
                else
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        zoom_info.src_rect.w = (screen_mode->screen_width * 1080) / screen_mode->screen_height;
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                    }
                    else
                    {
                        int tmp_w = (screen_mode->screen_width * 1080) / screen_mode->screen_height;
                        zoom_info.src_rect.h = tmp_w * 1080 / 1920;
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;
                        zoom_info.src_rect.w = 1920;
                        zoom_info.src_rect.x = 0;
                    }
                }

                if (hclink_param.full_screen_en)
                {
                    full_screen = 1;
                }
                else
                {
                    full_screen = 0;

                    if (ratio_scr >= ratio_pic)
                    {
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                            zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w) / 2;
                        }
                        else
                        {
                            zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                            zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h) / 2;
                        }
                    }
                    else
                    {
                        if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                        {
                            zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                            zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h)/2;
                        }
                        else
                        {
                            zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                            zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w) / 2;
                        }
                    }
                }

                dis_mode = DIS_NORMAL_SCALE;
            }
            else
            {
                dis_mode = DIS_PILLBOX;
                full_screen = 0;
            }
        }
    }

    if (hclink_param.full_screen_en != g_hclink_full_screen)
    {
        active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
    }

    g_hclink_full_screen = hclink_param.full_screen_en;

    cast_api_set_aspect_mode(DIS_TV_16_9, dis_mode, active_mode);
    zoom_info.dis_active_mode = active_mode;
    cast_hclink_set_dis_zoom(&zoom_info);

    if (!hclink_param.screen_rotate)
    {
        display_rotate = (ROTATE_TYPE_0 + flip_rotate) % 4;
    }
    else
    {
        if (hclink_param.screen_rotate_auto && screen_mode->mode)
        {
            display_rotate = (ROTATE_TYPE_0 + flip_rotate) % 4;
        }
        else
        {
            display_rotate = (flip_rotate + rotate_seting_angle) % 4;
        }
    }

#ifdef HID_SUPPORT
    hccast_hid_video_info_t hid_video_info = {0};
    hid_video_info.w = screen_mode->screen_width;
    hid_video_info.h = screen_mode->screen_height;
    hid_video_info.cast_type = HCCAST_HID_SERV_MIRA2;
    hid_video_info.full_screen = full_screen ? 1 : 0;
    hid_video_info.rotate = display_rotate;
    hid_video_info.flip = flip_mirror;
    hccast_hid_video_info_set(&hid_video_info);
#endif

    return 0;
}

static int cast_api_hclink_get_rotate_info(hccast_hclink_screen_mode_t *screen_mode, hccast_hclink_rotate_info_t *rotate_info)
{
    rotate_type_e final_rotate_angle = 0;
    rotate_type_e rotate_seting_angle = 0;
    hccast_hclink_param_t hclink_param;
    int flip_rotate = 0;
    int flip_mirror = 0;

    if (!screen_mode || !rotate_info)
    {
        return -1;
    }

    memcpy(&hclink_param, &g_hclink_param, sizeof(hccast_hclink_param_t));
    cast_get_flip_info(&flip_rotate, &flip_mirror);

    if (!hclink_param.screen_rotate)
    {
        final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;//Angle superposition calculation.
    }
    else
    {
        if ((hclink_param.screen_rotate == HCCAST_HCLINK_SCREEN_ROTATE_90 \
            || hclink_param.screen_rotate == HCCAST_HCLINK_SCREEN_ROTATE_270) \
            && hclink_param.screen_rotate_auto && screen_mode->mode)
        {
            final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;//ROTATE_TYPE_0
        }
        else
        {
            rotate_seting_angle = cast_api_hclink_rotate_type_convert(hclink_param.screen_rotate);
            final_rotate_angle = (flip_rotate + rotate_seting_angle) % 4;//Angle superposition calculation.
        }
    }

    rotate_info->rotate_angle = cast_api_hclink_drv_rotate_type_convert(final_rotate_angle);
    rotate_info->flip_mode = cast_api_hclink_drv_flip_type_convert(flip_mirror);

    return 0;
}

int hccast_hclink_callback_func(hccast_hclink_event_e event, hccast_hclink_event_args_u *param)
{
    control_msg_t ctl_msg = {0};
    char *str_tmp = NULL;
    int ret = 0;
    static int screen_lock = 0;
    static int need_unlock = 0;
    cast_hclink_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, 0};
    static int reset_type = 0;
    app_data_t *app_data = data_mgr_app_get();

    switch (event)
    {
        case HCCAST_HCLINK_EVT_MIRROR_START:
            printf("%s(), line:%d. HCCAST_HCLINK_EVT_MIRROR_START\n", __func__, __LINE__);
            g_hclink_full_screen = -1;
            g_hclink_start_upgrade = 0;
            screen_lock = 0;
            need_unlock = 0;
            g_hclink_playing = 1;
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_START;
            hccast_hclink_param_get(&g_hclink_param);

#ifdef HID_SUPPORT
            cast_ble_hid_start(CAST_HID_SVC_TYPE_MIRA2, CAST_HID_TYPE_TP_MULTI, CAST_HID_CHANNEL_BT);
#endif
            break;
        case HCCAST_HCLINK_EVT_MIRROR_STOP:
            printf("%s(), line:%d. HCCAST_HCLINK_EVT_MIRROR_STOP\n", __func__, __LINE__);
            g_hclink_playing = 0;
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_STOP;
            cast_hclink_set_dis_zoom(&zoom_info);
#ifdef HID_SUPPORT
            cast_ble_hid_stop();
#endif
            break;
        case HCCAST_HCLINK_EVT_PEER_CONNECTED:
#ifdef AIRP2P_SUPPORT
            if (!param->wifi_direct_connect)
            {
                cast_air_set_p2p_switch();
            }
#endif
            break;
        case HCCAST_HCLINK_EVT_PEER_DISCONNECTED:
#ifdef AIRP2P_SUPPORT
            if (!param->wifi_direct_connect)
            {
                pthread_mutex_lock(&g_p2p_switch_mutex);
                if (g_p2p_switch_en)
                {
                    g_airp2p_connected = 0;
                    if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model()
                        || HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model())
                        hccast_scene_set_mira_restart_flag(1);
                }     
                pthread_mutex_unlock(&g_p2p_switch_mutex);
            }
#endif
            break;
        case HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTING:
        {
            printf("%s(), line:%d. HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTING\n", __func__, __LINE__);
#ifdef AIRP2P_SUPPORT
#endif
            char* cur_ssid = app_get_connecting_ssid();
            if (strlen(cur_ssid) > 0)
            {
                reset_type = 1;
            }
            else
            {
                reset_type = 0;
            }
            printf("hclink wifi reset_type: %d\n", reset_type);
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_P2P_CONNECTING;
            break;
        }
        case HCCAST_HCLINK_EVT_WIFI_P2P_DISCONNECT:
        {
            printf("%s(), line:%d. HCCAST_HCLINK_EVT_WIFI_P2P_DISCONNECT\n", __func__, __LINE__);
            printf("hclink wifi reset_type: %d\n", reset_type);
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_RESET;
            ctl_msg.msg_code = reset_type;
            reset_type = 0;
            break;
        }
        case HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTED:
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_P2P_CONNECTED;
            break;
        case HCCAST_HCLINK_EVT_WIFI_P2P_GOTIP:
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_P2P_GOT_IP;
            break;
        case HCCAST_HCLINK_EVT_SET_SCREEN_ROTATE:
            printf("hclink set screen rotate: %d\n", param->screen_rotate);
            app_data->mirror_rotation = param->screen_rotate;
            data_mgr_save();
            g_hclink_param.screen_rotate = param->screen_rotate;
            break;
        case HCCAST_HCLINK_EVT_SET_AUTO_ROTATE:
            printf("hclink set screen auto rotate: %d\n", param->auto_rotate);
            app_data->mirror_vscreen_auto_rotation = param->auto_rotate;
            data_mgr_save();
            g_hclink_param.screen_rotate_auto = param->auto_rotate;
            break;
        case HCCAST_HCLINK_EVT_SET_FULL_SCREEN:
            printf("hclink set full screen: %d\n", param->full_screen);
            app_data->mirror_full_vscreen = param->full_screen;
            data_mgr_save();
            g_hclink_param.full_screen_en = param->full_screen;
            break;
        case HCCAST_HCLINK_EVT_SET_DIS_ASPECT:
        {
            cast_api_hclink_set_dis_aspect_mode(&param->rotation.screen_mode);
            break;
        }
        case HCCAST_HCLINK_EVT_GET_ROTATION_INFO:
            cast_api_hclink_get_rotate_info(&param->rotation.screen_mode, &param->rotation.rotate_info);
            if (need_unlock)
            {
                need_unlock = 0;
                screen_lock = 0;
                ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_SCREEN_UNLOCK;
            }
            break;
        case HCCAST_HCLINK_EVT_GET_UPGRADE_BUF:
            param->upgrade_buf.buf = cast_hclink_alloc_upg_buf(param->upgrade_buf.fw_len);
            break;
        case HCCAST_HCLINK_EVT_UPG_DOWNLOAD_PROGRESS:
        {
            unsigned int time_msec;
            if (g_hclink_start_upgrade == 0)
            {
                ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_UPGADE_START;
                g_hclink_start_upgrade = 1;
                printf("HCLINK UPGRADE START.\n");
            }
            else if (g_hclink_start_upgrade == 1)
            {
                time_msec = api_get_time_ms();

                ctl_msg.msg_code = param->upg_progress;
                if ((time_msec - g_msec_backup >= 25) || (ctl_msg.msg_code == 100)) {
                    g_msec_backup = time_msec;
                    ctl_msg.msg_type = MSG_TYPE_UPG_DOWNLOAD_PROGRESS;
                    printf("HCCAST_HCLINK_EVT_UPG_DOWNLOAD_PROGRESS progress: %d\n", (int)ctl_msg.msg_code);
                }
            }
        }
            break;
        case HCCAST_HCLINK_EVT_UPG_DOWNLOAD_COMPLETED:
            if (g_hclink_start_upgrade == 1)
            {
                pthread_t tid;
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 0x2000);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

                g_hclink_start_upgrade = 2;
                if (pthread_create(&tid, &attr, cast_hclink_burning_process, NULL) != 0)
                {
                    g_hclink_start_upgrade = 0;
                    cast_hclink_free_upg_buf();
                }

                pthread_attr_destroy(&attr);
            }
            break;
        case HCCAST_HCLINK_EVT_SCREEN_LOCK:
        {
            int lock = param->screen_lock;
            if (lock == 0)
            {
                if (screen_lock)
                {
                    need_unlock = 1;
                }
            }
            else
            {
                if (!screen_lock)
                {
                    screen_lock = 1;
                    ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_SCREEN_LOCK;
                }
            }
            break;
        }
        case HCCAST_HCLINK_EVT_GET_WIFI_P2P_PARAM:
        {
#ifdef MIRACAST_SUPPORT
            str_tmp = data_mgr_get_device_name();
            if (str_tmp)
            {
                if (app_data->airp2p_en)
                {
                    sprintf(param->wifi_p2p_param.device_name, "%s_p2p", str_tmp);
                }
                else
                {
                    sprintf(param->wifi_p2p_param.device_name, "%s_mira", str_tmp);
                }
            }
#endif
            char p2p_ifname[32] = {0};
            hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
            snprintf(param->wifi_p2p_param.p2p_ifname, sizeof(param->wifi_p2p_param.p2p_ifname), "%s", p2p_ifname);
#ifdef AIRP2P_SUPPORT
            if (cast_get_p2p_switch_enable())
            {
                param->wifi_p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
            }
            else
#endif
            {
                int ch = hccast_wifi_mgr_get_current_freq();
                if (ch > 0)
                {
                    if (hccast_wifi_mgr_get_hostap_status())
                    {
                        if (HCCAST_NET_WIFI_ATBM6132C == network_wifi_module_get())
                        {
                            param->wifi_p2p_param.listen_channel = ch == 6 ? 1 : 6;
                        }
                        else if (1 == ch || 6 == ch || 11 == ch)
                        {
                            param->wifi_p2p_param.listen_channel = ch;
                        }
                        else
                        {
                            param->wifi_p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                        }
                    }
                    else if (ch >= 36)
                    {
                        if (HCCAST_NET_WIFI_SWT6621S == network_wifi_module_get())
                        {
                            param->wifi_p2p_param.listen_channel = ch;
                        }
                        else
                        {
                            param->wifi_p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                        }
                    }
                    else if (ch >= 1 && ch < 6)
                    {
                        param->wifi_p2p_param.listen_channel = 6;
                    }
                    else if (ch >= 6 && ch < 11)
                    {
                        param->wifi_p2p_param.listen_channel = 11;
                    }
                    else if (ch >= 11 && ch <= 14)
                    {
                        param->wifi_p2p_param.listen_channel = 6;
                    }
                    else
                    {
                        param->wifi_p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                    }
                    if (HCCAST_NET_WIFI_ECR6600U == network_wifi_module_get())
                    {
                        param->wifi_p2p_param.listen_channel = ch;
                    }
                }
                else
                {
                    param->wifi_p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                }
            }
            break;
        }
        case HCCAST_HCLINK_EVT_INVALID_CERT:
            g_hclink_is_demo = true;
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            break;
        default:
            break;
    }
    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }

    if (MSG_TYPE_CAST_HCLINK_STOP == ctl_msg.msg_type)
    {
        printf("[%s] wait cast root start tick: %d\n",__func__,(int)time(NULL));
#ifdef AIRP2P_SUPPORT
        if (app_data->airp2p_en)
        {
            bool win_cast_airp2p_wait_open(uint32_t timeout);
            win_cast_airp2p_wait_open(20000);
        }
        else
#endif  
        {
            bool win_cast_root_wait_open(uint32_t timeout);
            win_cast_root_wait_open(20000);
        }
        printf("[%s] wait cast root end tick: %d\n",__func__,(int)time(NULL));
    }

    if (MSG_TYPE_CAST_HCLINK_START == ctl_msg.msg_type)
    {
        printf("[%s] wait cast play start tick: %d\n",__func__,(int)time(NULL));
        bool win_cast_play_wait_open(uint32_t timeout);
        win_cast_play_wait_open(20000);
        printf("[%s] wait cast play end tick: %d\n",__func__,(int)time(NULL));
#if CASTING_CLOSE_FB_SUPPORT
        api_osd_show_onoff(false);
#endif
    }

    return ret;
}

#endif // HCLINK_SUPPORT

#ifdef AIRCAST_SUPPORT
static int g_air_vd_dis_mode = DIS_PILLBOX;
static int g_air_black_detect = 0;
static int g_air_photo_vscreen = 0;
static int g_air_video_width = 0;
static int g_air_video_height = 0;
static int g_air_detect_zoomed = 0;
static int g_air_feed_data_tick = -1;
static pthread_t g_air_rotate_tid = 0;
static int g_air_rotate_run = 0;
static int g_air_dis_rotate = -1;
static int g_air_full_vscreen = 0;
static pthread_mutex_t m_air_rotate_mutex = PTHREAD_MUTEX_INITIALIZER;

typedef struct
{
    av_area_t src_rect;
    av_area_t dst_rect;
    int dis_active_mode;
} cast_air_zoom_info_t;

static void cast_air_set_dis_zoom(cast_air_zoom_info_t *air_zoom_info)
{
    av_area_t src_rect;
    av_area_t dst_rect;
    int dis_active_mode;

    memcpy(&src_rect, &air_zoom_info->src_rect, sizeof(av_area_t));
    memcpy(&dst_rect, &air_zoom_info->dst_rect, sizeof(av_area_t));
    dis_active_mode = air_zoom_info->dis_active_mode;

    cast_api_set_dis_zoom(&src_rect, &dst_rect, dis_active_mode);
}

static void cast_air_vscreen_detect_enable(int enable)
{
    struct dis_miracast_vscreen_detect_param mpara = { 0 };
    int fd = -1;

    fd = open("/dev/dis", O_RDWR);
    if (fd < 0)
    {
        return ;
    }

    mpara.distype = DIS_TYPE_HD;
    if (enable)
    {
        mpara.on = 1;
    }
    else
    {
        mpara.on = 0;
    }

    if (m_cast_photo_detect_en)
        mpara.cast_photo_detect = true;

    ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &mpara);

    close(fd);
}

static void cast_air_get_picture_area(av_area_t *src_rect)
{
    int fd = open("/dev/dis" , O_RDWR);
    if(fd < 0)
        return;

    dis_screen_info_t picture_info = { 0 };

    picture_info.distype = DIS_TYPE_HD;
    ioctl(fd , DIS_GET_MIRACAST_PICTURE_ARER , &picture_info);
    src_rect->x = picture_info.area.x;
    src_rect->y = picture_info.area.y;
    src_rect->w = picture_info.area.w;
    src_rect->h = picture_info.area.h;

    printf("%s %d %d %d %d\n",__FUNCTION__, 
           src_rect->x , 
           src_rect->y, 
           src_rect->w, 
           src_rect->h);
           
    close(fd);
}

static int cast_air_get_current_pic_info(struct dis_display_info *mpinfo)
{
    int fd = -1;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    mpinfo->distype = DIS_TYPE_HD;
    mpinfo->info.layer = DIS_PIC_LAYER_MAIN;
    ioctl(fd, DIS_GET_DISPLAY_INFO, (uint32_t)mpinfo);
    close(fd);
    return 0;
}

static int cast_air_get_video_info(int *width, int *heigth)
{
    struct dis_display_info mpinfo = {0};

    cast_air_get_current_pic_info(&mpinfo);
    
    if ((!mpinfo.info.pic_height) || (!mpinfo.info.pic_width))
    {
        printf("mpinfo param error.\n");
        return -1;
    }


    if ((mpinfo.info.rotate_mode == ROTATE_TYPE_90 ||mpinfo.info.rotate_mode == ROTATE_TYPE_270)
        && !mpinfo.info.use_de_rotate)
    {
        *width = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
        *heigth = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
    }
    else
    {
        *width = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
        *heigth = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
    }

    printf("video info: rotate=%d, w:%ld, h:%ld\n",
           mpinfo.info.rotate_mode, *width, *heigth);

    return 0;
}

static void cast_air_dis_rotate_set(int rotate, int enable)
{
    int fd = -1;
    dis_rotate_t dis_rotate;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        printf("%s open dis error.\n", __func__);
        return ;
    }

    dis_rotate.distype = DIS_TYPE_HD;
    dis_rotate.enable = enable;
    dis_rotate.mirror_enable = 0;
    dis_rotate.angle = rotate;
    dis_rotate.layer = DIS_LAYER_MAIN;
    
    ioctl(fd, DIS_SET_ROTATE, &dis_rotate);
    printf("set dis rotate done\n");
    close(fd);
}

static int cast_air_get_dis_rotate(int *dis_rotate)
{
    int fd = -1;
    int ret = 0;
    struct dis_display_info dis_info;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    dis_info.distype = DIS_TYPE_HD;
    dis_info.info.layer = DIS_PIC_LAYER_MAIN;
    ret = ioctl(fd, DIS_GET_DISPLAY_INFO, &dis_info);
    
    *dis_rotate = dis_info.info.rotate_mode;
    
    close(fd);
    return ret;
}

static int cast_air_flip_rotate_covert(int flip_mode, int rotation)
{
    int flip_mode_0[4] = {ROTATE_TYPE_0, ROTATE_TYPE_270, ROTATE_TYPE_90, ROTATE_TYPE_180};
    int flip_mode_90[4] = {ROTATE_TYPE_90, ROTATE_TYPE_0, ROTATE_TYPE_180, ROTATE_TYPE_270};
    int flip_mode_180[4] = {ROTATE_TYPE_180, ROTATE_TYPE_90, ROTATE_TYPE_270, ROTATE_TYPE_0};
    int flip_mode_270[4] = {ROTATE_TYPE_270, ROTATE_TYPE_180, ROTATE_TYPE_0, ROTATE_TYPE_90};
    
    if (ROTATE_TYPE_0 == flip_mode)
    {
        return flip_mode_0[rotation];
    }
    else if (ROTATE_TYPE_90 == flip_mode)
    {
        return flip_mode_90[rotation];
    }
    else if (ROTATE_TYPE_180 == flip_mode)
    {
        return flip_mode_180[rotation];
    }
    else if (ROTATE_TYPE_270 == flip_mode)
    {
        return flip_mode_270[rotation];
    }
    
    return 0;
}

static int cast_air_rotation_setting_handle()
{
    int temp = 0;
    cast_air_zoom_info_t air_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_NEXTFRAME};

    app_data_t * app_data = data_mgr_app_get();
    int rotate = app_data->mirror_rotation;
    if ((rotate == MIRROR_ROTATE_90) || (rotate == MIRROR_ROTATE_270))
    {
        temp = 1;
    }
    else
    {
        temp = 0;
    }

    g_air_feed_data_tick = api_get_time_ms();
    g_air_dis_rotate = -1;
    
    //for avoid every time will call back the vscreen_detect_enable.
    if (temp != g_air_black_detect)
    {
        if (temp)
        {
            cast_air_vscreen_detect_enable(1);
            g_air_black_detect = 1;
        }
        else
        {
            cast_air_vscreen_detect_enable(0);
            cast_air_set_dis_zoom(&air_zoom_info);
            cast_air_dis_rotate_set(ROTATE_TYPE_0, 0);
            g_air_detect_zoomed = 0;
            g_air_photo_vscreen = 0;
            g_air_black_detect = 0;
        }
    }

    return 0;
}

static void *cast_air_dis_rotate_task(void *arg)
{
    while(g_air_rotate_run)
    {
        pthread_mutex_lock(&m_air_rotate_mutex);
        if (g_air_dis_rotate!= -1 && (api_get_time_ms() - g_air_feed_data_tick >= 200))
        {
            cast_air_dis_rotate_set(g_air_dis_rotate, 1);
            g_air_dis_rotate = -1;
        }
        pthread_mutex_unlock(&m_air_rotate_mutex);
        usleep(20*1000);
    }

    printf("%s exit!\n", __func__);

    return NULL;
}

static int cast_air_screen_detect_handle(int is_v_screen)
{
    app_data_t * app_data = data_mgr_app_get();
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    dis_screen_info_t dis_area = {0};
    int flip_rotate = 0;
    int flip_mirror = 0;
    int cur_tick = 0;
    av_area_t m_air_picture_info = { 0, 0, 1920, 1080};
    int m_air_pic_vdec_w = 1920;
    int m_air_pic_vdec_h = 1080;
    cast_air_zoom_info_t air_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_NEXTFRAME};
    cast_get_flip_info(&flip_rotate, &flip_mirror);
    api_get_screen_info(&dis_area);

    if (dis_area.area.w >= dis_area.area.h)
    {
        ratio_scr = (float)dis_area.area.w / dis_area.area.h;
        src_h = dis_area.area.w;
        src_w = dis_area.area.h;
    }
    else
    {
        ratio_scr = (float)dis_area.area.h / dis_area.area.w;
        src_w = dis_area.area.w;
        src_h = dis_area.area.h;
    }

    pthread_mutex_lock(&m_air_rotate_mutex);
    printf("Air detect %s\n", (is_v_screen ? "V_SCR" : "H_SCR"));
    
    if (g_air_video_width >= g_air_video_height)
    {
        cast_air_get_picture_area(&m_air_picture_info);
        if (cast_air_get_video_info(&m_air_pic_vdec_w, &m_air_pic_vdec_h) < 0)
        {
            m_air_pic_vdec_w = g_air_video_width;
        }

        if (m_air_picture_info.h > (m_air_picture_info.w+8))
        {
            ratio_pic = (float)m_air_picture_info.h / m_air_picture_info.w;

            if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)      
            {
                air_zoom_info.src_rect.x = 0;
                air_zoom_info.src_rect.y = (m_air_picture_info.x * 1080) / m_air_pic_vdec_w;
                air_zoom_info.src_rect.w = 1920;
                air_zoom_info.src_rect.h = 1080 - 2 * air_zoom_info.src_rect.y;

                if (app_data->mirror_full_vscreen == 0)
                {
                    if (ratio_scr > ratio_pic)
                    {
                        int x = src_w * m_air_picture_info.h / m_air_picture_info.w;
                        int pillbox_dst_w = x * 1920 / src_h;
                        int pillbox_dst_h = 1080;
                        air_zoom_info.dst_rect.w = pillbox_dst_w;
                        air_zoom_info.dst_rect.x = (1920 - air_zoom_info.dst_rect.w)/2;

                    }
                    else
                    {
                        int x = src_h * m_air_picture_info.w / m_air_picture_info.h;
                        int pillbox_dst_h = x * 1080 / src_w;
                        int pillbox_dst_w = 1920;
                        air_zoom_info.dst_rect.h = pillbox_dst_h;
                        air_zoom_info.dst_rect.y = (1080 - air_zoom_info.dst_rect.h)/2;
                    }
                }
            }
            else
            {
                air_zoom_info.src_rect.x = (m_air_picture_info.x * 1920) / m_air_pic_vdec_w;
                air_zoom_info.src_rect.y = 0;
                air_zoom_info.src_rect.w = 1920 - 2 * air_zoom_info.src_rect.x;
                air_zoom_info.src_rect.h = 1080;

                if (app_data->mirror_full_vscreen == 0)
                {
                    if (ratio_scr > ratio_pic)
                    {
                        int x = src_w * m_air_picture_info.h / m_air_picture_info.w;
                        int pillbox_dst_w = x * 1920 / src_h;
                        int pillbox_dst_h = 1080;
                        air_zoom_info.dst_rect.h = pillbox_dst_w * 1080 / 1920;
                        air_zoom_info.dst_rect.y = (1080 - air_zoom_info.dst_rect.h)/2;

                    }
                    else
                    {
                        int x = src_h * m_air_picture_info.w / m_air_picture_info.h;
                        int pillbox_dst_h = x * 1080 / src_w;
                        int pillbox_dst_w = 1920;
                        air_zoom_info.dst_rect.w = pillbox_dst_h * 1920 / 1080;
                        air_zoom_info.dst_rect.x = (1920 - air_zoom_info.dst_rect.w)/2;
                    }
                }
            }

            g_air_dis_rotate = cast_air_flip_rotate_covert(flip_rotate, app_data->mirror_rotation);
            g_air_vd_dis_mode = DIS_NORMAL_SCALE;
            int dis_rotate;
            if (cast_air_get_dis_rotate(&dis_rotate) < 0)
            {
                printf("air get dis rotate error.\n");
                cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                if (dis_rotate == g_air_dis_rotate)
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                }
                else
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
                    air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                }
            }
            
            cast_air_set_dis_zoom(&air_zoom_info);
            g_air_detect_zoomed = 1;
            g_air_photo_vscreen = 1;
        }
        else
        {
            if (app_data->mirror_vscreen_auto_rotation)
            {
                g_air_dis_rotate = cast_air_flip_rotate_covert(flip_rotate, ROTATE_TYPE_0);
            }

            g_air_vd_dis_mode = DIS_PILLBOX;
            int dis_rotate;
            if (cast_air_get_dis_rotate(&dis_rotate) < 0)
            {
                printf("air get dis rotate error.\n");
                cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                if (dis_rotate == g_air_dis_rotate || g_air_dis_rotate == -1)
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                }    
                else
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
                }
            }
            
            cast_air_set_dis_zoom(&air_zoom_info);
            g_air_detect_zoomed = 0;
            g_air_photo_vscreen = 0;
        }
    }
    else
    {
        int expect_dis_rotate = cast_air_flip_rotate_covert(flip_rotate, app_data->mirror_rotation);
        int dis_rotate;
        if (cast_air_get_dis_rotate(&dis_rotate) < 0)
        {
            printf("air get dis rotate error.\n");
            air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
        }
        else
        {
            if (dis_rotate == expect_dis_rotate)
            {
                air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }    
            else
            {
                air_zoom_info.dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
            }
        }
        
        cast_air_set_dis_zoom(&air_zoom_info);
        g_air_detect_zoomed = 0;
        g_air_photo_vscreen = 0;
    }

    pthread_mutex_unlock(&m_air_rotate_mutex);

    return 0;
}

static void cast_air_vscreen_detect_start(void)
{
    app_data_t * app_data = data_mgr_app_get();
    int rotate = app_data->mirror_rotation;
    if ((rotate == MIRROR_ROTATE_90) || (rotate == MIRROR_ROTATE_270))
    {
        cast_air_vscreen_detect_enable(1);
        g_air_black_detect = 1;       
    }
    else
    {
        cast_air_vscreen_detect_enable(0);
        g_air_black_detect = 0;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    g_air_rotate_run = 1;
    if (pthread_create(&g_air_rotate_tid, &attr, cast_air_dis_rotate_task, NULL) < 0)
    {
        printf("Create cast_air_dis_rotate_task error.\n");
    }
}

static void cast_air_vscreen_detect_stop(void)
{
    cast_air_zoom_info_t air_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};
    g_air_rotate_run = 0;
    if (g_air_rotate_tid > 0)
    {
        pthread_join(g_air_rotate_tid, NULL);
        g_air_rotate_tid = 0;
        api_dis_show_onoff(false);
        cast_air_set_dis_zoom(&air_zoom_info);
        cast_air_vscreen_detect_enable(0);
        cast_air_dis_rotate_set(ROTATE_TYPE_0, 0);
        g_air_photo_vscreen = 0;
        g_air_detect_zoomed = 0;
        g_air_feed_data_tick = -1;
        g_air_black_detect = 0;
        g_air_dis_rotate = -1;    
    }
}

static void cast_air_dis_mode_set(int rotate, unsigned int width, unsigned int height)
{
    app_data_t * app_data = data_mgr_app_get();
    int full_vscreen = app_data->mirror_full_vscreen;
    int dis_mode;
    
    if (!rotate)
    {
        dis_mode = DIS_PILLBOX;
    }
    else
    {
        if ((rotate == MIRROR_ROTATE_270) || (rotate == MIRROR_ROTATE_90))
        {
            if ((height > width) && full_vscreen)
            {
                dis_mode = DIS_NORMAL_SCALE;
            }
            else
            {
                if (g_air_photo_vscreen)
                {
                    if (height > width)
                    {
                        dis_mode = DIS_PILLBOX;
                    }
                    else
                    {
                        dis_mode = DIS_NORMAL_SCALE;
                    }    
                }
                else
                {
                    dis_mode = DIS_PILLBOX;
                }
            }
        }
        else
        {
            dis_mode = DIS_PILLBOX;
        }
    }

    if (g_air_detect_zoomed && (g_air_video_height > g_air_video_width))
    {
        g_air_detect_zoomed = 0;
        cast_air_zoom_info_t air_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};
        cast_air_set_dis_zoom(&air_zoom_info);
        cast_api_set_aspect_mode(DIS_TV_16_9, dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
        g_air_vd_dis_mode = dis_mode;
        printf("[%s] reset zoom.\n", __func__);
    }  

    if (dis_mode != g_air_vd_dis_mode)
    {
        if (full_vscreen != g_air_full_vscreen)
            cast_api_set_aspect_mode(DIS_TV_16_9, dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
        else
            cast_api_set_aspect_mode(DIS_TV_16_9, dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
        g_air_vd_dis_mode = dis_mode;
        g_air_full_vscreen = full_vscreen;
    }
}

static int cast_air_get_rotation_info(hccast_air_rotation_t *rotate_info)
{
    int seting_rotate;
    int rotation_angle = MIRROR_ROTATE_0;
    int flip_mode;
    int flip_rotate;
    app_data_t * app_data = data_mgr_app_get();
    
    if (!rotate_info)
    {
        return -1;
    }

    pthread_mutex_lock(&m_air_rotate_mutex);
    g_air_video_width = rotate_info->src_w;
    g_air_video_height = rotate_info->src_h;

    if (m_cast_photo_detect_en)
        cast_air_rotation_setting_handle();

    seting_rotate = app_data->mirror_rotation;

    if(((seting_rotate == MIRROR_ROTATE_90) || (seting_rotate == MIRROR_ROTATE_270)) && !g_air_photo_vscreen)
    {
        if (rotate_info->src_w >= rotate_info->src_h) 
        {
            if(app_data->mirror_vscreen_auto_rotation)
            {
                seting_rotate = MIRROR_ROTATE_0;
            }  
        }
    }
    
    cast_air_dis_mode_set(seting_rotate, rotate_info->src_w, rotate_info->src_h);
    cast_get_flip_info(&flip_rotate, &flip_mode);
    rotation_angle = cast_air_flip_rotate_covert(flip_rotate, seting_rotate);

    rotate_info->rotate_angle = rotation_angle;
    rotate_info->flip_mode = flip_mode;

#ifdef HID_SUPPORT
    /* not support yet , mirror coordrate is not ready yet */
    hccast_hid_video_info_t hid_video_info = {0};

    hid_video_info.w = rotate_info->src_w;
    hid_video_info.h = rotate_info->src_h;

    hid_video_info.cast_type = HCCAST_HID_SERV_AIR;
    hid_video_info.full_screen = (g_air_vd_dis_mode ==  DIS_NORMAL_SCALE) ? 1 : 0;
    hid_video_info.rotate = rotation_angle;
    hid_video_info.flip = flip_mode;

    if ((hid_video_info.w != 0) && (hid_video_info.h != 0))
        hccast_hid_video_info_set(&hid_video_info);
#endif
    pthread_mutex_unlock(&m_air_rotate_mutex);
    
    return 0;
}

static void cast_air_reset_zoom(void)
{
    app_data_t * app_data = data_mgr_app_get();
    int flip_rotate = 0;
    int flip_mirror = 0;
    av_area_t m_air_picture_info = { 0, 0, 1920, 1080};
    int m_air_pic_vdec_w = 1920;
    int m_air_pic_vdec_h = 1080;
    cast_air_zoom_info_t air_zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }, DIS_SCALE_ACTIVE_IMMEDIATELY};
    cast_get_flip_info(&flip_rotate, &flip_mirror);

    printf("%s %d.\n", __func__, __LINE__);

    if (g_air_video_width >= g_air_video_height)
    {
        cast_air_get_picture_area(&m_air_picture_info);
        if (cast_air_get_video_info(&m_air_pic_vdec_w, &m_air_pic_vdec_h) < 0)
        {
            m_air_pic_vdec_w = g_air_video_width;
        }

        if (m_air_picture_info.h > (m_air_picture_info.w+8))
        {
            float w_ratio = 1080/(float)m_air_picture_info.w;
            float h_ratio = 1920/(float)m_air_picture_info.h;

            if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)      
            {
                air_zoom_info.src_rect.x = 0;
                air_zoom_info.src_rect.y = (m_air_picture_info.x * 1080) / m_air_pic_vdec_w;
                air_zoom_info.src_rect.w = 1920;
                air_zoom_info.src_rect.h = 1080 - 2 * air_zoom_info.src_rect.y;

                if (app_data->mirror_full_vscreen == 0)
                {
                    if (w_ratio >= h_ratio)
                    {
                        air_zoom_info.dst_rect.h = m_air_picture_info.w*h_ratio;
                        air_zoom_info.dst_rect.y = (1080 - air_zoom_info.dst_rect.h)/2;
                    }
                    else
                    {
                        air_zoom_info.dst_rect.w = m_air_picture_info.h*w_ratio;
                        air_zoom_info.dst_rect.x = (1920 - air_zoom_info.dst_rect.w)/2;
                    }
                }
            }
            else
            {
                air_zoom_info.src_rect.x = (m_air_picture_info.x * 1920) / m_air_pic_vdec_w;
                air_zoom_info.src_rect.y = 0;
                air_zoom_info.src_rect.w = 1920 - 2 * air_zoom_info.src_rect.x;
                air_zoom_info.src_rect.h = 1080;

                if (app_data->mirror_full_vscreen == 0)
                {
                    if (w_ratio >= h_ratio)
                    {
                        air_zoom_info.dst_rect.w = m_air_picture_info.w*h_ratio*1920/1080;
                        air_zoom_info.dst_rect.x = (1920 - air_zoom_info.dst_rect.w)/2;
                    }
                    else
                    {
                        air_zoom_info.dst_rect.h = m_air_picture_info.h*w_ratio*1080/1920;
                        air_zoom_info.dst_rect.y = (1080 - air_zoom_info.dst_rect.h)/2;
                    }
                }
            }

            g_air_detect_zoomed = 1;
            g_air_photo_vscreen = 1;
            g_air_vd_dis_mode = DIS_NORMAL_SCALE;
            cast_api_set_aspect_mode(DIS_TV_16_9, g_air_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
            cast_air_set_dis_zoom(&air_zoom_info);
        }
    }
}

void cast_air_reset_video(void)
{
    app_data_t * app_data = data_mgr_app_get();
    int flip_rotate = 0;
    int flip_mode = 0;
    int rotation_angle;

    pthread_mutex_lock(&m_air_rotate_mutex);
    int seting_rotate = app_data->mirror_rotation;

    if (g_air_photo_vscreen && ((seting_rotate == MIRROR_ROTATE_90) || (seting_rotate == MIRROR_ROTATE_270)))
    {
        cast_air_reset_zoom();
    }
    else if (((seting_rotate == MIRROR_ROTATE_90) || (seting_rotate == MIRROR_ROTATE_270)))
    {
        if (g_air_video_width >= g_air_video_height) 
        {
            if(app_data->mirror_vscreen_auto_rotation)
            {
                seting_rotate = MIRROR_ROTATE_0;
            }  
        }

        cast_air_dis_mode_set(seting_rotate, g_air_video_width, g_air_video_height);
    }
 
    pthread_mutex_unlock(&m_air_rotate_mutex);
}

int hccast_air_callback_event(hccast_air_event_e event, void* in, void* out)
{
    control_msg_t ctl_msg = {0};
    app_data_t * app_data = data_mgr_app_get();
    sys_data_t* sys_data = data_mgr_sys_get();
    int vol = 0;
    int menu_status = 1;//0 -- win_cast_play ui menu not open, 1 -- open.
    int method_type = 0;

    switch (event)
    {
        case HCCAST_AIR_GET_SERVICE_NAME:
            printf("[%s]HCCAST_AIR_GET_SERVICE_NAME\n",__func__);
#ifdef AIRP2P_SUPPORT            
            if(app_data->airp2p_en)
            {
                sprintf((char *)in, "%s_p2p", data_mgr_get_device_name());
            }
            else
#endif            
            {
                sprintf((char *)in, "%s_itv", data_mgr_get_device_name());
            }    

            break;

        case HCCAST_AIR_GET_NETWORK_DEVICE:
            printf("[%s]HCCAST_AIR_GET_NETWORK_DEVICE\n",__func__);
#ifdef AIRP2P_SUPPORT
            if(app_data->airp2p_en)
            {
                sprintf((char *)in, "%s", AIRP2P_INTF);
            }
            else
#endif
            {
                sprintf((char *)in, "%s", "wlan0");
            }
            break;
        case HCCAST_AIR_GET_MIRROR_MODE:
            printf("[%s]HCCAST_AIR_GET_MIRROR_MODE\n",__func__);
            hccast_air_mode_e mode = HCCAST_AIR_MODE_MIRROR_ONLY;
            if (0 == app_data->aircast_mode)
            {
                mode = HCCAST_AIR_MODE_MIRROR_STREAM;
            }
            else if (1 == app_data->aircast_mode)
            {
                mode = HCCAST_AIR_MODE_MIRROR_ONLY;
            }
            else
            {
#ifdef WIFI_SUPPORT
                if (hccast_wifi_mgr_get_hostap_status())
                {
                    mode = HCCAST_AIR_MODE_MIRROR_ONLY;
                }
                else
                {
                    mode = HCCAST_AIR_MODE_MIRROR_STREAM;
                }
#endif
            }
            *(int*)in = mode;
            break;
        case HCCAST_AIR_GET_NETWORK_STATUS:
#ifdef WIFI_SUPPORT
            printf("[%s]HCCAST_AIR_GET_NETWORK_STATUS\n",__func__);
            *(int*)in = hccast_wifi_mgr_get_hostap_status();
#endif
            break;
        case HCCAST_AIR_MIRROR_START:
            printf("[%s]HCCAST_AIR_MIRROR_START\n",__func__);
#ifdef USBMIRROR_SUPPORT
            cast_usb_mirror_stop();
#endif
            m_cast_photo_detect_en = app_data->cast_photo_detect_en;
            if (m_cast_photo_detect_en)
                cast_air_vscreen_detect_start();
                
            ctl_msg.msg_type = MSG_TYPE_CAST_AIRMIRROR_START;
            g_air_vd_dis_mode = -1;
            g_air_full_vscreen = app_data->mirror_full_vscreen;
            cast_set_drv_hccast_type(CAST_TYPE_AIRCAST);
#ifdef __HCRTOS__
            set_eswin_drop_out_of_order_packet_flag(1);
#endif
#ifdef HID_SUPPORT
            method_type = app_data->cast_backctrl_method;
            if (method_type == CAST_BACKCTRL_METHOD_UIBC)
                break;

            cast_ble_hid_start(CAST_HID_SVC_TYPE_AIR, CAST_HID_TYPE_TP_MOUSE, CAST_HID_CHANNEL_BT);
#endif

#ifdef AIRP2P_SUPPORT
            if (cast_get_cur_airp2p_channel() == 0)
            {
                int cur_channel = cast_air_get_cur_channel();
                cast_set_cur_airp2p_channel(cur_channel);
            }
#endif
            break;
        case HCCAST_AIR_MIRROR_STOP:
            if (m_cast_photo_detect_en)
                cast_air_vscreen_detect_stop();
            printf("[%s]HCCAST_AIR_MIRROR_STOP\n",__func__);
#ifdef USBMIRROR_SUPPORT
            cast_usb_mirror_start();
#endif
            ctl_msg.msg_type = MSG_TYPE_CAST_AIRMIRROR_STOP;
            cast_set_drv_hccast_type(CAST_TYPE_NONE);
#ifdef __HCRTOS__
            set_eswin_drop_out_of_order_packet_flag(0);
#endif
#ifdef HID_SUPPORT
            method_type = app_data->cast_backctrl_method;
            if (method_type == CAST_BACKCTRL_METHOD_BLE || method_type == CAST_BACKCTRL_METHOD_AUTO)
                cast_ble_hid_stop();
#endif

#ifdef AIRP2P_SUPPORT
            if ((HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model()) \
                || (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model()))
            {
                pthread_mutex_lock(&g_p2p_switch_mutex);
                if (g_p2p_switch_en)
                {
                    hccast_scene_set_mira_restart_flag(1);
                }
                pthread_mutex_unlock(&g_p2p_switch_mutex);
            }
#endif
            break;
        case HCCAST_AIR_AUDIO_START:
            printf("[%s]HCCAST_AIR_AUDIO_START\n",__func__);
#ifdef USBMIRROR_SUPPORT
            cast_usb_mirror_stop();
#endif
            ctl_msg.msg_type = MSG_TYPE_CAST_AIRCAST_AUDIO_START;
            break;
        case HCCAST_AIR_AUDIO_STOP:
            ctl_msg.msg_type = MSG_TYPE_CAST_AIRCAST_AUDIO_STOP;
            printf("[%s]HCCAST_AIR_AUDIO_STOP\n",__func__);
#ifdef USBMIRROR_SUPPORT
            cast_usb_mirror_start();
#endif
            break;
        case HCCAST_AIR_INVALID_CERT:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_air_is_demo = true;
            printf("[%s],line:%d. HCCAST_AIR_INVALID_CERT\n",__func__, __LINE__);
            break;
        case HCCAST_AIR_P2P_INVALID_CERT:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_airp2p_is_demo = true;
            printf("[%s],line:%d. HCCAST_AIR_P2P_INVALID_CERT\n",__func__, __LINE__);
            break;
        case HCCAST_AIR_HID_INVALID_CERT:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hid_is_demo = true;
            printf("[%s],line:%d. HCCAST_AIR_HID_INVALID_CERT\n",__func__, __LINE__);
            break;
        case HCCAST_AIR_HIDM_INVALID_CERT:
            ctl_msg.msg_type = MSG_TYPE_AIR_INVALID_CERT;
            m_hidm_is_demo = true;
            printf("[%s],line:%d. HCCAST_AIR_HIDM_INVALID_CERT\n",__func__, __LINE__);
            break;    
        case HCCAST_AIR_GET_4K_MODE:
            if(data_mgr_de_tv_sys_get() < TV_LINE_4096X2160_30)
            {
                *(int*)in = 0;
                printf("[%s] NOT 4K MODE, tv_sys:%d\n",__func__,data_mgr_de_tv_sys_get());

            }
            else
            {
                *(int*)in = 1;
                printf("[%s] NOW IS 4K MODE, tv_sys:%d\n",__func__,data_mgr_de_tv_sys_get());
            }

            break;
        case HCCAST_AIR_HOSTAP_MODE_SKIP_URL:
            ctl_msg.msg_type = MSG_TYPE_AIR_HOSTAP_SKIP_URL;
            printf("[%s]HCCAST_AIR_HOSTAP_MODE_SKIP_URL\n",__func__);
            break;
        case HCCAST_AIR_BAD_NETWORK:
            ctl_msg.msg_type = MSG_TYPE_AIR_MIRROR_BAD_NETWORK;
            printf("[%s]HCCAST_AIR_BAD_NETWORK\n",__func__);
            break;
        case HCCAST_AIR_URL_ENABLE_SET_DEFAULT_VOL:
            *(int*)in = 1;
            break; 
        case HCCAST_AIR_SET_AUDIO_VOL:
            vol = (int)in;
            printf("%s set vol:%d\n", __func__, vol);
            cast_api_set_volume(vol);
            data_mgr_volume_set(vol);     
            break;
        case HCCAST_AIR_GET_AUDIO_VOL:
            *(int*)in = sys_data->volume;
            break;    
#ifdef AIRP2P_SUPPORT            
        case HCCAST_AIR_GET_AIRP2P_PIN:
            sprintf((char *)in, "%s", app_data->airp2p_pin);
            break;
#endif 
        case HCCAST_AIR_GET_MIRROR_QUICK_MODE_NUM:
        {
#ifdef AIRP2P_SUPPORT                  
            if(app_data->airp2p_en)
            {
                *(int*)in = 7;//set to support the max level.
            }
            else
#endif        
            {
                if(app_data->mirror_mode == 1)
                {
                    *(int*)in = 2;
                }
                else if(app_data->mirror_mode == 2)
                {
                    *(int*)in = 6;       
                }
                else
                {
                    printf("[%s] unkown mirror mode.\n", __func__);
                }
            }
        
            break;
        }
        case HCCAST_AIR_GET_MIRROR_ROTATION_INFO:
            cast_air_get_rotation_info((hccast_air_rotation_t*)in);
            break;    
        case HCCAST_AIR_MIRROR_SCREEN_DETECT_NOTIFY:
        {
            int vscreen;
            if (in)
            {
                vscreen = *(unsigned long*)in;
                cast_air_screen_detect_handle(vscreen);
            }
            
            break;
        }

        case HCCAST_AIR_PHONE_CONNECT:
#ifdef AIRP2P_SUPPORT
            cast_air_set_p2p_switch();
#endif
            break;
        case HCCAST_AIR_PHONE_DISCONNECT:
#ifdef AIRP2P_SUPPORT
            pthread_mutex_lock(&g_p2p_switch_mutex);
            if (g_p2p_switch_en)
            {
                printf("[%s]Airp2p device disconnected.\n", __func__);
                g_airp2p_connected = 0;
                if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model()
                    || HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model())
                    hccast_scene_set_mira_restart_flag(1);
            }
            pthread_mutex_unlock(&g_p2p_switch_mutex);
#endif
            break;
        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
        api_control_send_msg(&ctl_msg);

    if (MSG_TYPE_CAST_AIRMIRROR_STOP == ctl_msg.msg_type)
    {
        //While dlna preempt air mirror(air mirror->air play), air mirror stop and dlna start,
        //sometime it is still in cast play UI(not exit to win root UI),
        //the next dlna url play is starting, then the UI/logo may block the dlna playing.
        //So here exit callback function wait for win cast root UI opening
        printf("[%s] wait cast root start tick: %d\n",__func__,(int)time(NULL));
#ifdef AIRP2P_SUPPORT
        if (app_data->airp2p_en)
        {
            bool win_cast_airp2p_wait_open(uint32_t timeout);
            win_cast_airp2p_wait_open(20000);
        }
        else
#endif  
        {
            bool win_cast_root_wait_open(uint32_t timeout);
            win_cast_root_wait_open(20000);
        }
        printf("[%s] wait cast root end tick: %d\n",__func__,(int)time(NULL));
    }

    if (MSG_TYPE_CAST_AIRMIRROR_START == ctl_msg.msg_type)
    {
        printf("[%s] wait cast play start tick: %d\n",__func__,(int)time(NULL));
        bool win_cast_play_wait_open(uint32_t timeout);
        menu_status = win_cast_play_wait_open(20000);
        printf("[%s] wait cast play end tick: %d\n",__func__,(int)time(NULL));

        if (menu_status == 0)
        {
            if(in)
            {
                *(int *)in = 0;//in: 0 -- mean not open mirror video, 1 -- mean open mirror video.
            }
            printf("[%s] win cast play menu not open: %d\n",__func__,menu_status);
            return 0;
        }        
        
#if CASTING_CLOSE_FB_SUPPORT	
        api_osd_show_onoff(false);
#endif
    }

    return 0;
}
#endif

void cast_restart_services()
{
    if(hccast_get_current_scene() != HCCAST_SCENE_NONE)
    {
        hccast_scene_switch(HCCAST_SCENE_NONE);
    }

    printf("[%s]  begin restart services.\n",__func__);

#ifdef DLNA_SUPPORT
    hccast_dlna_service_stop();
    hccast_dlna_service_start();
#ifdef DIAL_SUPPORT
    hccast_dial_service_stop();
    hccast_dial_service_start();
#endif
#endif

    hccast_air_service_stop();
    hccast_air_service_start();

}

void restart_air_service_by_hdmi_change(void)
{
#ifdef AIRCAST_SUPPORT
    int cur_scene = 0;
    cur_scene = hccast_get_current_scene();
    if((cur_scene != HCCAST_SCENE_AIRCAST_PLAY) && (cur_scene != HCCAST_SCENE_AIRCAST_MIRROR))
    {
        if(hccast_air_service_is_start())
        {
            hccast_air_service_stop();
            hccast_air_service_start();
        }
    }
#endif
}

bool cast_air_is_demo(void)
{
    return m_air_is_demo;
}

bool cast_dial_is_demo(void)
{
    return m_dial_is_demo;
}

bool cast_um_is_demo(void)
{
    return m_um_is_demo;
}

bool cast_airp2p_is_demo(void)
{
    return m_airp2p_is_demo;
}

bool cast_hid_is_demo(void)
{
    return m_hid_is_demo;
}

bool cast_hidm_is_demo(void)
{
    return m_hidm_is_demo;
}

cast_dial_conn_e cast_dial_connect_state(void)
{
    return m_dial_conn_state;
}

int cast_set_drv_hccast_type(cast_type_t type)
{
#ifdef __HCRTOS__
    switch (type)
    {
        case CAST_TYPE_NONE:
            set_config_hccast_type(HCCAST_TYPE_NONE);
            break;
        case CAST_TYPE_AIRCAST:
            set_config_hccast_type(HCCAST_TYPE_AIR);
            break;
        case CAST_TYPE_DLNA:
            set_config_hccast_type(HCCAST_TYPE_DLNA);
            break; 
        case CAST_TYPE_MIRACAST:
            set_config_hccast_type(HCCAST_TYPE_MIRROR);
            break;
        default:
            printf("Unkown cast type!\n");
            break;
    }
#endif
    return 0;
}

void cast_set_photo_detect_enable(int enable)
{
    app_data_t * app_data = data_mgr_app_get();
    int cast_photo_detect_en = app_data->cast_photo_detect_en;

    if (cast_photo_detect_en != enable)
    {
        app_data->cast_photo_detect_en = enable;
        data_mgr_save();
        cast_air_set_default_res();
        printf("%s detect_en: %d\n", __func__, enable);
    }
}

int cast_set_cur_airp2p_channel(int channel)
{
    m_airp2p_cur_ch = channel;
    return 0;
}

int cast_get_cur_airp2p_channel(void)
{
    return m_airp2p_cur_ch;
}
