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
#ifdef __HCRTOS__
#include <kernel/drivers/avinit.h>
#endif

#include "com_api.h"
#include "osd_com.h"
#include "cast_api.h"
#include "data_mgr.h"
#include "app_log.h"
#include "network_api.h"

#ifdef HID_SUPPORT
#include "cast_hid.h"
#include "hc_evdev.h"
#include <hidalgo/hccast_hid.h>
#include <hudi/hudi_bluetooth.h>
#endif

#if defined(AIRP2P_SUPPORT) && defined(__HCRTOS__)
#include <uapi/hcuapi/wireless_priv.h>
#endif

#define CAST_SERVICE_NAME               "HCcast"
#define CAST_AIRCAST_SERVICE_NAME       "HCcast"
#define CAST_DLNA_FIRENDLY_NAME         "HCcast"
#define CAST_MIRACAST_NAME              "HCcast"

#define UUID_HEADER "HCcast"

static bool m_hid_is_demo = false;
static bool m_hidm_is_demo = false;
static bool m_cast_enable_play_request = false;
static char m_mira_ua[128] = {0};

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

void cast_api_set_dis_zoom(av_area_t * src_rect, av_area_t * dst_rect, dis_scale_avtive_mode_e active_mode);

#ifdef __HCRTOS__
__attribute__((weak)) void set_eswin_drop_out_of_order_packet_flag(int enable) {}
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
    if (event == HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS) 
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

#ifdef BR2_PACKAGE_PREBUILTS_HBT
    hudi_bluetooth_event_register_by_mode(g_cast_ble_info.ble_handle, cast_ble_hid_event_cb, NULL,
                                          HUDI_BLUETOOTH_EVENT_NO_UART_POLL);
#ifdef WIFI_SUPPORT
    ret = network_wait_wifi_ready_for_hbt(30000);
    if(ret != 0) {
        // CAST_HID_TOUCH_LOG("%s wifi not ready for HBT, skip attach (need hostapd STATUS or p2p STATUS)\n", __func__);
        hudi_bluetooth_close(g_cast_ble_info.ble_handle);
        g_cast_ble_info.ble_handle = NULL;
        return -1;
    }
    // CAST_HID_TOUCH_LOG("%s wifi ready (hostapd or p2p STATUS ok), hbt_usb_attach\n", __func__);
#endif
    ret = hudi_bluetooth_hbt_usb_attach(g_cast_ble_info.ble_handle);
    if(ret != 0) {
        // CAST_HID_TOUCH_LOG("%s hbt_usb_attach fail ret=%d\n", __func__, ret);
        g_cast_ble_info.ble_handle = NULL;
        return ret;
    }
    // CAST_HID_TOUCH_LOG("%s hbt_usb_attach ok\n", __func__);
#else
    
    ret = hudi_bluetooth_ac632gx_attach(g_cast_ble_info.ble_handle);
    if(ret != 0) {
        app_log(LL_NOTICE, "%s fail", __func__);
        g_cast_ble_info.ble_handle = NULL;
        return ret;
    }
    hudi_bluetooth_event_register(g_cast_ble_info.ble_handle, cast_ble_hid_event_cb, NULL);
#endif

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

static int cast_ble_hid_stop(void)
{
#if defined(__HCRTOS__) && defined(BLUETOOTH_HID_SUPPORT)
    cast_hid_stop();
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

int cast_init(void)
{
#ifdef HCLINK_SUPPORT
    hccast_hclink_service_init(hccast_hclink_callback_func);
#endif

    hccast_scene_init();
    api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);

    return API_SUCCESS;
}

int cast_deinit(void)
{

    return API_SUCCESS;
}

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
        api_upgrade_buffer_free(g_hclink_upgrade_buf);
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
        g_hclink_upgrade_buf = api_upgrade_buffer_alloc(buf_len);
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

    //printf("src :%d %d %d %d\n", src_rect.x, src_rect.y, src_rect.w, src_rect.h);
    //printf("dst :%d %d %d %d %d\n", dst_rect.x, dst_rect.y, dst_rect.w, dst_rect.h, dis_active_mode);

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

    if (screen_mode->mode)
    {
        src_screen_ratio = (float)screen_mode->screen_width / screen_mode->screen_height;
        src_video_ratio = (float)screen_mode->video_width / screen_mode->video_height;        
    }
    else
    {
        src_screen_ratio = (float)screen_mode->screen_height / screen_mode->screen_width;
        src_video_ratio = (float)screen_mode->video_height / screen_mode->video_width;
    }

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
            if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
            {
                if (src_screen_ratio > src_video_ratio)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        zoom_info.src_rect.h = (screen_mode->screen_width * 1080 * screen_mode->video_height) / 
                            (screen_mode->screen_height * screen_mode->video_width);
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;
                    }
                    else
                    {
                        int tmp_h = (screen_mode->screen_width * 1080 * screen_mode->video_height) / 
                            (screen_mode->screen_height * screen_mode->video_width);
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
                        zoom_info.src_rect.w = (screen_mode->screen_height * 1920 * screen_mode->video_width) / 
                            (screen_mode->screen_width * screen_mode->video_height);
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                    }
                    else
                    {
                        int tmp_w = (screen_mode->screen_height * 1920 * screen_mode->video_width) / 
                            (screen_mode->screen_width * screen_mode->video_height);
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
                if (src_screen_ratio < src_video_ratio)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        //(screen_mode->screen_height * 1080) / screen_mode->screen_width / 1920 * 1080;
                        zoom_info.src_rect.h = (screen_mode->screen_height * 1080 * screen_mode->video_width) /
                            (screen_mode->screen_width * screen_mode->video_height);
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;

                        zoom_info.dst_rect.w = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w;
                        zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w) / 2;
                    }
                    else
                    {
                        int tmp_h = (screen_mode->screen_height * 1080 * screen_mode->video_width) /
                            (screen_mode->screen_width * screen_mode->video_height);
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
            if ((rotate_seting_angle == ROTATE_TYPE_180) || (rotate_seting_angle == ROTATE_TYPE_0) || hclink_param.screen_rotate_auto)
            {
                if (src_screen_ratio > src_video_ratio)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        zoom_info.src_rect.h = (screen_mode->screen_height * 1080 * screen_mode->video_width) / 
                            (screen_mode->screen_width * screen_mode->video_height);
                        zoom_info.src_rect.y = (1080 - zoom_info.src_rect.h) / 2;
                    }
                    else
                    {
                        int tmp_h = (screen_mode->screen_height * 1080 * screen_mode->video_width) / 
                            (screen_mode->screen_width * screen_mode->video_height);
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
                        zoom_info.src_rect.w = (screen_mode->screen_width * 1920 * screen_mode->video_height) / 
                            (screen_mode->screen_height * screen_mode->video_width);
                        zoom_info.src_rect.x = (1920 - zoom_info.src_rect.w) / 2;
                    }
                    else
                    {
                        int tmp_w = (screen_mode->screen_width * 1920 * screen_mode->video_height) / 
                            (screen_mode->screen_height * screen_mode->video_width);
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
                    cast_air_reset_p2p_switch_state();
                    g_airp2p_connected = 0;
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
                if ((time_msec - g_msec_backup >= 100) || (ctl_msg.msg_code == 100)) {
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
            char p2p_ifname[32] = {0};
            hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
            snprintf(param->wifi_p2p_param.p2p_ifname, sizeof(param->wifi_p2p_param.p2p_ifname), "%s", p2p_ifname);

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
            ctl_msg.msg_type = MSG_TYPE_CAST_HCLINK_INVALID_CERT;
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
        bool win_cast_root_wait_open(uint32_t timeout);
        win_cast_root_wait_open(20000);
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

#endif // HCP2P_SUPPORT


bool cast_hid_is_demo(void)
{
    return m_hid_is_demo;
}

bool cast_hidm_is_demo(void)
{
    return m_hidm_is_demo;
}

bool cast_api_get_play_request_flag(void)
{
	return m_cast_enable_play_request;
}

void cast_api_set_play_request_flag(bool val)
{
	m_cast_enable_play_request = val;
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
