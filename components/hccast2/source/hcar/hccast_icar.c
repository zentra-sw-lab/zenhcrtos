#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <errno.h>

#include <hccast_com.h>
#include <hccast_log.h>
#include <hccast_icar.h>
#include <hcar/icar_api.h>

#include "hccast_hcar_hotplug.h"
#include "hccast_icar_api.h"

typedef enum
{
    ICAR_MODE_IDLE = 1,
    ICAR_MODE_BT,
    ICAR_MODE_USB,
} _hccast_icar_mode_e;

typedef struct
{
    int (*icar_init)(icar_evt_notifer notifier, unsigned int feature);
    int (*icar_deinit)(void);
    int (*icar_usb_start)(icar_args_t *config, void *libusb_dev, void *libusb_handle);
    int (*icar_usb_stop)();
    int (*icar_usb_reconnect)(icar_args_t *config);
    int (*icar_bt_start)(icar_args_t *config, icar_iap_write_f write_func);
    int (*icar_bt_stop)();
    int (*icar_bt_feed)(unsigned char *data, unsigned int len);
    int (*icar_bt_reconnect)(icar_args_t *config);
    int (*icar_iap_start)(icar_args_t *config, icar_iap_write_f write_func);
    int (*icar_iap_stop)(void);
    int (*icar_ctrl_nightmode_switch)(int on);
    int (*icar_ctrl_keyframe_fetch)(void);
    int (*icar_ctrl_screen_take)(icar_ctrl_constraint_e type);
    int (*icar_ctrl_screen_untake)(void);
    int (*icar_ctrl_audio_take)(icar_ctrl_constraint_e type);
    int (*icar_ctrl_audio_untake)(void);
    int (*icar_ctrl_phone_call_change)(int on_phone);
    int (*icar_ctrl_speech_mode_change)(icar_speech_mode_e speech_mode);
    int (*icar_hid_multi_touch_send)(int press, unsigned short x, unsigned short y, int press1, unsigned short x1, unsigned short y1);
    int (*icar_hid_media_button_send)(int press, icar_hid_media_e type);
    int (*icar_hid_telephony_send)(int press, icar_hid_telephony_e type);
} _hccast_icar_intf_t;

typedef struct
{
    pthread_mutex_t srv_mutex;
    hccast_icar_evt_notifer notifer;
    _hccast_icar_mode_e mode;
    icar_args_t icar_usb_config;
    icar_args_t icar_wl_config;
    int wired_srv_started;
    int wireless_srv_started;
    int wired_device_add;
    int last_audio_take_mode;
} _hccast_icar_inst_t;

static _hccast_icar_inst_t *g_icar_inst = NULL;
static _hccast_icar_intf_t g_icar_intf;

static int _hccast_icar_intf_init(void)
{
    memset(&g_icar_intf, 0, sizeof(g_icar_intf));

#ifdef __HCRTOS__
    g_icar_intf.icar_init                       = icar_init;
    g_icar_intf.icar_deinit                     = icar_deinit;
    g_icar_intf.icar_bt_start                   = icar_bt_start;
    g_icar_intf.icar_bt_stop                    = icar_bt_stop;
    g_icar_intf.icar_bt_feed                    = icar_bt_feed;
    g_icar_intf.icar_bt_reconnect               = icar_bt_reconnect;
    g_icar_intf.icar_iap_start                  = icar_iap_start;
    g_icar_intf.icar_iap_stop                   = icar_iap_stop;
    g_icar_intf.icar_ctrl_nightmode_switch      = icar_ctrl_nightmode_switch;
    g_icar_intf.icar_ctrl_keyframe_fetch        = icar_ctrl_keyframe_fetch;
    g_icar_intf.icar_ctrl_screen_take           = icar_ctrl_screen_take;
    g_icar_intf.icar_ctrl_screen_untake         = icar_ctrl_screen_untake;
    g_icar_intf.icar_ctrl_audio_take            = icar_ctrl_audio_take;
    g_icar_intf.icar_ctrl_audio_untake          = icar_ctrl_audio_untake;
    g_icar_intf.icar_ctrl_phone_call_change     = icar_ctrl_phone_call_change;
    g_icar_intf.icar_ctrl_speech_mode_change    = icar_ctrl_speech_mode_change;
    g_icar_intf.icar_hid_multi_touch_send       = icar_hid_multi_touch_send;
    g_icar_intf.icar_hid_media_button_send      = icar_hid_media_button_send;
    g_icar_intf.icar_hid_telephony_send         = icar_hid_telephony_send;
    g_icar_intf.icar_usb_start                  = icar_usb_start;
    g_icar_intf.icar_usb_stop                   = icar_usb_stop;
    g_icar_intf.icar_usb_reconnect              = icar_usb_reconnect;
#else
    hccast_log(LL_ERROR, "ICar Linux TBD\n");
#endif

    return 0;
}

#ifdef HC_RTOS
#include <sys/socket.h>
#include <sys/types.h>
#include <net/if.h>
#include <sys/ioctl.h>

#if 0
void __eth_device_random_addr(unsigned char *addr)
{
    addr[0] = 0x98;
    addr[1] = 0x03;
    addr[2] = 0xcf;
    addr[3] = 0x1a;
    addr[4] = 0x22;
    addr[5] = 0x9e;
    hccast_log(LL_NOTICE, "%s config mac done.\n", __func__);
}
#endif

static int _hccast_icar_if_updown_set(const char *ifname)
{
    struct ifreq ifr;
    int skfd;

    if (!ifname)
    {
        return -1;
    }

    if ((skfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
    {
        return -1;
    }

    strncpy(ifr.ifr_name, ifname, IFNAMSIZ);

    if (ioctl(skfd, SIOCGIFFLAGS, &ifr) < 0)
    {
        close(skfd);
        return -1;
    }


    ifr.ifr_flags |= IFF_UP | IFF_RUNNING;

    if (ioctl(skfd, SIOCSIFFLAGS, &ifr) < 0)
    {
        close(skfd);
        return -1;
    }

    close(skfd);
    return 0;
}

static int _hccast_icar_usb_up(void)
{
    _hccast_icar_if_updown_set("usb0");
    return 0;
}

static int _hccast_icar_usb_wait_ready(void)
{
    int ret = 0;
    int count = 10;
    int fd, ifno;
    struct ifreq ifr[10];
    struct ifreq usb_ifr;
    struct ifconf ifconfig;

    if ((fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)) < 0)
    {
        hccast_log(LL_ERROR, "%s Socket error.\n", __func__);
        return ret;
    }

again:
    memset(ifr, 0, sizeof(ifr));
    memset(&usb_ifr, 0, sizeof(usb_ifr));
    ifconfig.ifc_buf = (char *)ifr;
    ifconfig.ifc_len = sizeof(ifr);

    strncpy(usb_ifr.ifr_name, "usb0", IFNAMSIZ);
    if (ioctl(fd, SIOCGIFFLAGS, &usb_ifr) < 0)
        goto error;

    if (ioctl(fd, SIOCGLIFCONF, &ifconfig) < 0)
        goto error;

    if (ifconfig.ifc_len % sizeof(struct ifreq))
    {
        errno = EINVAL;
        goto error;
    }

    ifno = ifconfig.ifc_len / sizeof(struct ifreq);
    for (int i = 0; i < ifno; i++)
    {
        if (ifr[i].ifr_name[0] == 'u')
        {
            ret = 1;
            break;
        }
    }

    if (ret == 0 && count)
    {
        count--;
        usleep(200 * 1000);
        goto again;
    }

error:
    close(fd);
    fd = -1;
    return ret;
}
#else
static int _hccast_icar_usb_up(void)
{
    system("ifconfig usb0 up");
    system("echo 0 > /proc/sys/net/ipv6/conf/usb0/accept_dad");
    system("echo 0 > /proc/sys/net/ipv6/conf/usb0/router_solicitation_delay");
    system("echo 0 > /proc/sys/net/ipv6/conf/usb0/router_solicitation_interval");
}

static int _hccast_icar_usb_wait_ready(void)
{
    return 1;
}
#endif

static unsigned int _hccast_icar_feature_translate(hccast_icar_feature_e feature)
{
    unsigned int icar_feature = 0;

    switch (feature)
    {
        case HCCAST_ICAR_FEATURE_WIRELESS_ONLY:
            icar_feature = ICAR_FEATURE_WIRELESS;
            break;

        case HCCAST_ICAR_FEATURE_WIRED_ONLY:
            icar_feature = ICAR_FEATURE_WIRED;
            break;

        case HCCAST_ICAR_FEATURE_WIRELESS_AND_WIRED:
            icar_feature = ICAR_FEATURE_WIRELESS | ICAR_FEATURE_WIRED;
            break;
    }

    return icar_feature;
}

static int _hccast_icar_constraint_type_icar_translate(hccast_icar_ctrl_constraint_e type)
{
    icar_ctrl_constraint_e icar_type = ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;

    switch (type)
    {
        case HCCAST_ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE:
            icar_type = ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;
            break;
        case HCCAST_ICAR_CTRL_CONSTRAINT_ANYTIME:
            icar_type = ICAR_CTRL_CONSTRAINT_ANYTIME;
            break;
        case HCCAST_ICAR_CTRL_CONSTRAINT_USER_INITIATED:
            icar_type = ICAR_CTRL_CONSTRAINT_USER_INITIATED;
            break;
        case HCCAST_ICAR_CTRL_CONSTRAINT_NEVER:
            icar_type = ICAR_CTRL_CONSTRAINT_NEVER;
            break;
    }

    return icar_type;
}

static int _hccast_icar_constraint_type_hccast_translate(icar_ctrl_constraint_e type)
{
    hccast_icar_ctrl_constraint_e hccast_type = HCCAST_ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;

    switch (type)
    {
        case ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE:
            hccast_type = HCCAST_ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;
            break;
        case ICAR_CTRL_CONSTRAINT_ANYTIME:
            hccast_type = HCCAST_ICAR_CTRL_CONSTRAINT_ANYTIME;
            break;
        case ICAR_CTRL_CONSTRAINT_USER_INITIATED:
            hccast_type = HCCAST_ICAR_CTRL_CONSTRAINT_USER_INITIATED;
            break;
        case ICAR_CTRL_CONSTRAINT_NEVER:
            hccast_type = HCCAST_ICAR_CTRL_CONSTRAINT_NEVER;
            break;
    }

    return hccast_type;
}

static int _hccast_icar_ownership_type_icar_translate(hccast_icar_play_ownership_e type)
{
    icar_play_ownership_e icar_type = ICAR_PLAY_OWNERSHIP_NA;

    switch (type)
    {
        case HCCAST_ICAR_PLAY_OWNERSHIP_NA:
            icar_type = ICAR_PLAY_OWNERSHIP_NA;
            break;
        case HCCAST_ICAR_PLAY_OWNERSHIP_PHONE:
            icar_type = ICAR_PLAY_OWNERSHIP_PHONE;
            break;
        case HCCAST_ICAR_PLAY_OWNERSHIP_CAR:
            icar_type = ICAR_PLAY_OWNERSHIP_CAR;
            break;
    }

    return icar_type;
}

static int _hccast_icar_ownership_type_hccast_translate(icar_play_ownership_e type)
{
    hccast_icar_play_ownership_e hccast_type = HCCAST_ICAR_PLAY_OWNERSHIP_NA;

    switch (type)
    {
        case ICAR_PLAY_OWNERSHIP_NA:
            hccast_type = HCCAST_ICAR_PLAY_OWNERSHIP_NA;
            break;
        case ICAR_PLAY_OWNERSHIP_PHONE:
            hccast_type = HCCAST_ICAR_PLAY_OWNERSHIP_PHONE;
            break;
        case ICAR_PLAY_OWNERSHIP_CAR:
            hccast_type = HCCAST_ICAR_PLAY_OWNERSHIP_CAR;
            break;
    }

    return hccast_type;
}

static int _hccast_icar_speech_type_icar_translate(hccast_icar_speech_mode_e type)
{
    icar_speech_mode_e icar_type = ICAR_SPEECH_MODE_NA;

    switch (type)
    {
        case HCCAST_ICAR_SPEECH_MODE_NA:
            icar_type = ICAR_SPEECH_MODE_NA;
            break;
        case HCCAST_ICAR_SPEECH_MODE_NONE:
            icar_type = ICAR_SPEECH_MODE_NONE;
            break;
        case HCCAST_ICAR_SPEECH_MODE_SPEAKING:
            icar_type = ICAR_SPEECH_MODE_SPEAKING;
            break;
        case HCCAST_ICAR_SPEECH_MODE_RECOGNIZING:
            icar_type = ICAR_SPEECH_MODE_RECOGNIZING;
            break;
    }

    return icar_type;
}

static int _hccast_icar_speech_type_hccast_translate(icar_speech_mode_e type)
{
    hccast_icar_speech_mode_e hccast_type = HCCAST_ICAR_SPEECH_MODE_NA;

    switch (type)
    {
        case ICAR_SPEECH_MODE_NA:
            hccast_type = HCCAST_ICAR_SPEECH_MODE_NA;
            break;
        case ICAR_SPEECH_MODE_NONE:
            hccast_type = HCCAST_ICAR_SPEECH_MODE_NONE;
            break;
        case ICAR_SPEECH_MODE_SPEAKING:
            hccast_type = HCCAST_ICAR_SPEECH_MODE_SPEAKING;
            break;
        case ICAR_SPEECH_MODE_RECOGNIZING:
            hccast_type = HCCAST_ICAR_SPEECH_MODE_RECOGNIZING;
            break;
    }

    return hccast_type;
}

static int _hccast_icar_hotplug_callback(hccast_hcar_hotplug_event_e event, void *libusb_dev, void *libusb_handle)
{
    int ret = -1;

    if (event == HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_ARRIVED)
    {
        if (g_icar_intf.icar_usb_start)
        {
            ret = g_icar_intf.icar_usb_start(&g_icar_inst->icar_usb_config, libusb_dev, libusb_handle);
        }
    }

    return ret;
}

static int _hccast_icar_evt_notifer(icar_event_e evt, void *arg)
{
    hccast_icar_event_e event = 0;
    hccast_icar_event_args_u *parg = NULL;
    hccast_icar_event_args_u m_evt_arg = {0};
    int ret = 0;

    if (!g_icar_inst || !g_icar_inst->notifer)
    {
        hccast_log(LL_ERROR, "ICar already inited\n");
        return -1;
    }

    switch (evt)
    {
        case ICAR_EVT_INVALID_CERT_WIRED:
            hccast_log(LL_NOTICE, "ICAR_EVT_INVALID_CERT_WIRED(%d)\n", evt);
            event = HCCAST_ICAR_EVT_INVALID_CERT_WIRED;
            parg = NULL;
            break;
        case ICAR_EVT_INVALID_CERT_WIRELESS:
            hccast_log(LL_NOTICE, "ICAR_EVT_INVALID_CERT_WIRELESS(%d)\n", evt);
            event = HCCAST_ICAR_EVT_INVALID_CERT_WIRELESS;
            parg = NULL;
            break;
        case ICAR_EVT_IDENT_FAIL:
            event = HCCAST_ICAR_EVT_IDENT_FAIL;
            parg = NULL;
            break;
        case ICAR_EVT_AUTH_FAIL:
            event = HCCAST_ICAR_EVT_AUTH_FAIL;
            parg = NULL;
            break;
        case ICAR_EVT_AUTH_PASS:
            event = HCCAST_ICAR_EVT_AUTH_PASS;
            parg = NULL;
            if (g_icar_inst->mode == ICAR_MODE_USB)
            {
                if (!_hccast_icar_usb_wait_ready())
                    hccast_log(LL_WARNING, "Usb net not ready.\n");
            }
            break;
        case ICAR_EVT_CONNECT_FAIL:
            event = HCCAST_ICAR_EVT_CONNECT_FAIL;
            parg = NULL;
            break;
        case ICAR_EVT_CONNECT_PASS:
            event = HCCAST_ICAR_EVT_CONNECT_PASS;
            parg = NULL;
            break;
        case ICAR_EVT_MIRROR_START:
            if (!g_icar_inst->wired_device_add) //wireless and wired must be one effect.
            {
                g_icar_inst->mode = ICAR_MODE_BT;
                if (g_icar_inst->wired_srv_started)
                {
                    hccast_hcar_hotplug_stop(HCCAST_HCAR_DEV_TYPE_CP);
                }
            }
            event = HCCAST_ICAR_EVT_MIRROR_START;
            if (arg)
            {
                memcpy(m_evt_arg.client_mac.mac, arg, 6);
                parg = &m_evt_arg;
            }
            else
            {
                parg = NULL;
            }
            break;
        case ICAR_EVT_MIRROR_STOP:
            event = HCCAST_ICAR_EVT_MIRROR_STOP;
            parg = NULL;
            break;
        case ICAR_EVT_DEVICE_ADD:
            event = HCCAST_ICAR_EVT_USB_DEVICE_ADD;
            parg = NULL;
            _hccast_icar_usb_up();
            g_icar_inst->wired_device_add = 1;
            g_icar_inst->mode = ICAR_MODE_USB;
            break;
        case ICAR_EVT_DEVICE_REMOVE:
            event = HCCAST_ICAR_EVT_USB_DEVICE_REMOVE;
            parg = NULL;
            g_icar_inst->mode = ICAR_MODE_IDLE;
            g_icar_inst->wired_device_add = 0;
            hccast_icar_avplayer_video_disable(0);
            hccast_icar_avplayer_audio_disable(0);
            break;
        case ICAR_EVT_PLAY_MODE_STATE_CHANGED:
        {
            icar_play_mode_state_t *icar_state = (icar_play_mode_state_t*)arg;
            event = HCCAST_ICAR_EVT_PLAY_MODE_STATE_CHANGED;
            parg = &m_evt_arg;

            m_evt_arg.play_mode_state.screen = _hccast_icar_ownership_type_hccast_translate(icar_state->screen);
            m_evt_arg.play_mode_state.audio = _hccast_icar_ownership_type_hccast_translate(icar_state->audio);
            m_evt_arg.play_mode_state.phone_call = _hccast_icar_ownership_type_hccast_translate(icar_state->phone_call);
            m_evt_arg.play_mode_state.navigation = _hccast_icar_ownership_type_hccast_translate(icar_state->navigation);
            m_evt_arg.play_mode_state.speech.ownership = _hccast_icar_ownership_type_hccast_translate(icar_state->speech.ownership);
            m_evt_arg.play_mode_state.speech.mode = _hccast_icar_speech_type_hccast_translate(icar_state->speech.mode);
            break;
        }
        case ICAR_EVT_BACK_TO_HOME:
            event = HCCAST_ICAR_EVT_BACK_TO_HOME_MENU;
            parg = NULL;
            break;
        case ICAR_EVT_DISABLE_BLUETOOTH:
            event = HCCAST_ICAR_EVT_DISABLE_BLUETOOTH;
            parg = NULL;
            break;
        case ICAR_EVT_TIME_UPDATE:
        {
            icar_time_t *icar_time = (icar_time_t*)arg;
            event = HCCAST_ICAR_EVT_TIME_UPDATE;
            parg = &m_evt_arg;

            m_evt_arg.time_info.is_dst = icar_time->is_dst;
            m_evt_arg.time_info.utc_time = icar_time->utc_time;
            m_evt_arg.time_info.time_zone_offset_sec = icar_time->time_zone_offset_sec;
            break;
        }
    }

    if (g_icar_inst->mode == ICAR_MODE_BT)
    {
        if (evt == ICAR_EVT_CONNECT_FAIL || evt == ICAR_EVT_AUTH_FAIL || evt == ICAR_EVT_IDENT_FAIL)
        {
            hccast_icar_bt_stop();
        }
        else if (evt == ICAR_EVT_MIRROR_STOP)
        {
            if (g_icar_inst->wired_srv_started)
            {
                hccast_hcar_hotplug_start(HCCAST_HCAR_DEV_TYPE_CP, _hccast_icar_hotplug_callback);
            }
        }
    }

    ret = g_icar_inst->notifer(event, parg);

    return ret;
}

static int _hccast_icar_keychain_read(unsigned char **data, unsigned int *len)
{
    hccast_icar_event_args_u evt_arg = {0};

    printf("[%s - %d]\n", __func__, __LINE__);

    if (!g_icar_inst || !g_icar_inst->notifer)
    {
        hccast_log(LL_ERROR, "ICar already inited\n");
        return -1;
    }

    g_icar_inst->notifer(HCCAST_ICAR_EVT_KEYCHAIN_READ, &evt_arg);

    *data = evt_arg.keychain.data;
    *len = evt_arg.keychain.len;

    return 0;
}

static int _hccast_icar_keychain_write(unsigned char *data, unsigned int len)
{
    hccast_icar_event_args_u evt_arg = {0};

    printf("[%s - %d]\n", __func__, __LINE__);

    if (!g_icar_inst || !g_icar_inst->notifer)
    {
        hccast_log(LL_ERROR, "ICar already inited\n");
        return -1;
    }

    evt_arg.keychain.data = data;
    evt_arg.keychain.len = len;
    g_icar_inst->notifer(HCCAST_ICAR_EVT_KEYCHAIN_WRITE, &evt_arg);

    return 0;
}

static int _hccast_icar_args_store(icar_args_t *args, hccast_icar_args_t *config)
{
    memset(args, 0, sizeof(icar_args_t));
    memcpy(args->icar_ssid, config->icar_ssid, 64);
    memcpy(args->auth_i2c_dev, config->auth_i2c_dev, 64);
    memcpy(args->netif_name, config->netif_name, 16);
    memcpy(args->bt_mac, config->bt_mac, 6);
    memcpy(args->wifi_ssid, config->wifi_ssid, 64);
    memcpy(args->wifi_passwd, config->wifi_passwd, 64);
    args->wifi_ch = config->wifi_ch;
    args->width_pixel = config->width_pixel;
    args->height_pixel = config->height_pixel;
    args->max_fps = config->max_fps;
    args->right_hand_drive = config->right_hand_drive;
    args->disable_audio = config->disable_audio;
    args->modes.screen = _hccast_icar_constraint_type_icar_translate(config->modes.screen);
    args->modes.audio = _hccast_icar_constraint_type_icar_translate(config->modes.audio);
    args->modes.speech = _hccast_icar_speech_type_icar_translate(config->modes.speech);
    args->modes.phone_call_state = config->modes.phone_call_state;
    args->modes.navigating_state = config->modes.navigating_state;
    args->av_func._video_open = hccast_icar_avplayer_video_open;
    args->av_func._video_close = hccast_icar_avplayer_video_close;
    args->av_func._video_feed = hccast_icar_avplayer_video_feed;
    args->av_func._audio_open = hccast_icar_avplayer_audio_open;
    args->av_func._audio_close = hccast_icar_avplayer_audio_close;
    args->av_func._audio_feed = hccast_icar_avplayer_audio_feed;
    args->av_func._audio_delay_get = hccast_icar_avplayer_audio_delay_get;
    args->av_func._audio_record_open = hccast_icar_avplayer_audio_record_open;
    args->av_func._audio_record_close = hccast_icar_avplayer_audio_record_close;
    args->av_func._audio_record_data = hccast_icar_avplayer_audio_record_data;
    args->keychain_func._keychain_read = _hccast_icar_keychain_read;
    args->keychain_func._keychain_write = _hccast_icar_keychain_write;
    args->dec_func._aac_dec_init = hccast_icar_aac_decoder_init;
    args->dec_func._aac_dec_deinit = hccast_icar_aac_decoder_deinit;
    args->dec_func._aac_dec_buf = hccast_icar_aac_frame_decode;
    args->dec_func._opus_dec_init = hccast_icar_opus_decoder_init;
    args->dec_func._opus_dec_deinit = hccast_icar_opus_decoder_deinit;
    args->dec_func._opus_dec_buf = hccast_icar_opus_frame_decode;
    args->dec_func._opus_enc_init = hccast_icar_opus_encoder_init;
    args->dec_func._opus_enc_deinit = hccast_icar_opus_encoder_deinit;
    args->dec_func._opus_enc_buf = hccast_icar_opus_frame_encode;
    args->cp_func._cp_dev_open = config->cp_func._cp_dev_open;
    args->cp_func._cp_dev_close = config->cp_func._cp_dev_close;
    args->cp_func._cp_dev_info_get = config->cp_func._cp_dev_info_get;
    args->cp_func._cp_certificate_get = config->cp_func._cp_certificate_get;
    args->cp_func._cp_signature_get = config->cp_func._cp_signature_get;
    args->auth_inside.cert_data = config->auth_inside.cert_data;
    args->auth_inside.cert_len = config->auth_inside.cert_len;
    args->auth_inside.key_data = config->auth_inside.key_data;
    args->auth_inside.key_len = config->auth_inside.key_len;
    args->auth_inside.flag = config->auth_inside.flag;
    args->oem_icon.oem_icon_visible = config->oem_icon.oem_icon_visible;
    strncpy(args->oem_icon.oem_icon_path, config->oem_icon.oem_icon_path, sizeof(args->oem_icon.oem_icon_path));
    strncpy(args->oem_icon.oem_icon_label, config->oem_icon.oem_icon_label, sizeof(args->oem_icon.oem_icon_label));
    return 0;
}

int hccast_icar_init(hccast_icar_evt_notifer notifier, hccast_icar_feature_e feature)
{
    int ret = -1;

    if (g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar already inited\n");
        return -1;
    }

    g_icar_inst = (_hccast_icar_inst_t *)malloc(sizeof(_hccast_icar_inst_t));
    memset(g_icar_inst, 0, sizeof(_hccast_icar_inst_t));

    pthread_mutex_init(&g_icar_inst->srv_mutex, NULL);
    g_icar_inst->notifer = notifier;
    g_icar_inst->mode = ICAR_MODE_IDLE;

    _hccast_icar_intf_init();

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_init)
    {
        ret = g_icar_intf.icar_init(_hccast_icar_evt_notifer, _hccast_icar_feature_translate(feature));
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_deinit()
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_deinit)
    {
        ret = g_icar_intf.icar_deinit();
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_usb_start(hccast_icar_args_t *config)
{
    int ret = -1;
    icar_args_t args;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_usb_start)
    {
        _hccast_icar_args_store(&args, config);
        memcpy(&g_icar_inst->icar_usb_config, &args, sizeof(icar_args_t));
        hccast_hcar_hotplug_start(HCCAST_HCAR_DEV_TYPE_CP, _hccast_icar_hotplug_callback);
        g_icar_inst->wired_srv_started = 1;
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_usb_reconnect(hccast_icar_args_t *config)
{
    int ret = -1;
    icar_args_t args;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_usb_reconnect)
    {
        _hccast_icar_args_store(&args, config);
        memcpy(&g_icar_inst->icar_usb_config, &args, sizeof(icar_args_t));
        g_icar_intf.icar_usb_reconnect(&g_icar_inst->icar_usb_config);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_resolution_set(int width, int height, int fps)
{
    g_icar_inst->icar_usb_config.width_pixel = width;
    g_icar_inst->icar_usb_config.height_pixel = height;
    g_icar_inst->icar_usb_config.max_fps = fps;
    return 0;
}

int hccast_icar_right_hand_drive_set(unsigned int enable)
{
    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    g_icar_inst->icar_usb_config.right_hand_drive = enable;
    return 0;
}

int hccast_icar_usb_stop()
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_usb_stop && g_icar_inst->wired_srv_started)
    {
        ret = g_icar_intf.icar_usb_stop();
        hccast_hcar_hotplug_stop(HCCAST_HCAR_DEV_TYPE_CP);
        g_icar_inst->wired_srv_started = 0;
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_bt_start(hccast_icar_args_t *config, hccast_icar_bt_write_f write_func)
{
    int ret = -1;
    icar_args_t args;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    hccast_icar_avplayer_video_disable(0);
    hccast_icar_avplayer_audio_disable(0);

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_inst->mode == ICAR_MODE_USB)
    {
        hccast_log(LL_ERROR, "ICar usb connecting\n");
        pthread_mutex_unlock(&g_icar_inst->srv_mutex);
        return -1;
    }

    if (g_icar_intf.icar_bt_stop)
    {
        g_icar_intf.icar_bt_stop();
    }

    if (g_icar_intf.icar_bt_start)
    {
        _hccast_icar_args_store(&args, config);
        memcpy(&g_icar_inst->icar_wl_config, &args, sizeof(icar_args_t));
        ret = g_icar_intf.icar_bt_start(&args, write_func);
        g_icar_inst->wireless_srv_started = 1;
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_bt_stop()
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    hccast_icar_avplayer_video_disable(0);
    hccast_icar_avplayer_audio_disable(0);

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_bt_stop && g_icar_inst->wireless_srv_started)
    {
        ret = g_icar_intf.icar_bt_stop();
        g_icar_inst->mode = ICAR_MODE_IDLE;
        g_icar_inst->wireless_srv_started = 0;
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_bt_feed(unsigned char *data, unsigned int len)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_bt_feed)
    {
        ret = g_icar_intf.icar_bt_feed(data, len);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_bt_reconnect(hccast_icar_args_t *config)
{
    int ret = -1;
    icar_args_t args;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_inst->mode == ICAR_MODE_USB)
    {
        hccast_log(LL_ERROR, "ICar usb connecting\n");
        pthread_mutex_unlock(&g_icar_inst->srv_mutex);
        return -1;
    }

    if (g_icar_intf.icar_bt_reconnect)
    {
        _hccast_icar_args_store(&args, config);
        memcpy(&g_icar_inst->icar_wl_config, &args, sizeof(icar_args_t));
        ret = g_icar_intf.icar_bt_reconnect(&args);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_iap_start(hccast_icar_args_t *config, hccast_icar_bt_write_f write_func)
{
    int ret = -1;
    icar_args_t args;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_iap_start)
    {
        _hccast_icar_args_store(&args, config);
        ret = g_icar_intf.icar_iap_start(&args, write_func);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_iap_stop(void)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_iap_stop)
    {
        ret = g_icar_intf.icar_iap_stop();
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_ctrl_nightmode_switch(int on)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_nightmode_switch)
    {
        ret = g_icar_intf.icar_ctrl_nightmode_switch(on);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_inter_screen_take(void)
{
    if (!g_icar_inst || !g_icar_intf.icar_ctrl_screen_take)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    g_icar_intf.icar_ctrl_screen_take(ICAR_CTRL_CONSTRAINT_NEVER);

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return 0;
}

int hccast_icar_ctrl_screen_take(hccast_icar_ctrl_constraint_e type)
{
    int ret = -1;
    icar_ctrl_constraint_e icar_type = ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    hccast_icar_avplayer_video_disable(1);
    hccast_icar_avplayer_video_close(0);

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_screen_take)
    {
        switch (type)
        {
            case HCCAST_ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE:
                icar_type = ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;
                break;
            case HCCAST_ICAR_CTRL_CONSTRAINT_ANYTIME:
                icar_type = ICAR_CTRL_CONSTRAINT_ANYTIME;
                break;
            case HCCAST_ICAR_CTRL_CONSTRAINT_USER_INITIATED:
                icar_type = ICAR_CTRL_CONSTRAINT_USER_INITIATED;
                break;
            case HCCAST_ICAR_CTRL_CONSTRAINT_NEVER:
                icar_type = ICAR_CTRL_CONSTRAINT_NEVER;
                break;
        }

        ret = g_icar_intf.icar_ctrl_screen_take(icar_type);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_ctrl_screen_untake(void)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    hccast_icar_avplayer_video_disable(0);

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_screen_untake)
    {
        ret = g_icar_intf.icar_ctrl_screen_untake();
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_inter_audio_take(void)
{
    if (!g_icar_inst || !g_icar_intf.icar_ctrl_audio_take)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    g_icar_intf.icar_ctrl_audio_take(g_icar_inst->last_audio_take_mode);

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return 0;
}

int hccast_icar_ctrl_audio_take(hccast_icar_ctrl_constraint_e type)
{
    int ret = -1;
    icar_ctrl_constraint_e icar_type = ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    hccast_icar_avplayer_audio_close(0);
    hccast_icar_avplayer_audio_close(1);
    hccast_icar_avplayer_audio_close(2);
    hccast_icar_avplayer_audio_disable(1);

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_audio_take)
    {
        switch (type)
        {
            case HCCAST_ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE:
                icar_type = ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE;
                break;
            case HCCAST_ICAR_CTRL_CONSTRAINT_ANYTIME:
                icar_type = ICAR_CTRL_CONSTRAINT_ANYTIME;
                break;
            case HCCAST_ICAR_CTRL_CONSTRAINT_USER_INITIATED:
                icar_type = ICAR_CTRL_CONSTRAINT_USER_INITIATED;
                break;
            case HCCAST_ICAR_CTRL_CONSTRAINT_NEVER:
                icar_type = ICAR_CTRL_CONSTRAINT_NEVER;
                break;
        }

        g_icar_inst->last_audio_take_mode = icar_type;
        ret = g_icar_intf.icar_ctrl_audio_take(icar_type);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_ctrl_audio_untake(void)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    hccast_icar_avplayer_audio_disable(0);

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_audio_untake)
    {
        ret = g_icar_intf.icar_ctrl_audio_untake();
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_ctrl_phone_call_change(int on_the_phone)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_phone_call_change)
    {
        ret = g_icar_intf.icar_ctrl_phone_call_change(on_the_phone);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_ctrl_speech_mode_change(hccast_icar_speech_mode_e mode)
{
    int ret = -1;
    icar_speech_mode_e icar_speech_mode = ICAR_SPEECH_MODE_NA;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_ctrl_speech_mode_change)
    {
        switch (mode)
        {
            case HCCAST_ICAR_SPEECH_MODE_NA:
                icar_speech_mode = ICAR_SPEECH_MODE_NA;
                break;
            case HCCAST_ICAR_SPEECH_MODE_NONE:
                icar_speech_mode = ICAR_SPEECH_MODE_NONE;
                break;
            case HCCAST_ICAR_SPEECH_MODE_SPEAKING:
                icar_speech_mode = ICAR_SPEECH_MODE_SPEAKING;
                break;
            case HCCAST_ICAR_SPEECH_MODE_RECOGNIZING:
                icar_speech_mode = ICAR_SPEECH_MODE_RECOGNIZING;
                break;
        }

        ret = g_icar_intf.icar_ctrl_speech_mode_change(icar_speech_mode);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_hid_multi_touch_send(int press, unsigned short x, unsigned short y, int press1, unsigned short x1, unsigned short y1)
{
    int ret = -1;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_hid_multi_touch_send)
    {
        ret = g_icar_intf.icar_hid_multi_touch_send(press, x, y, press1, x1, y1);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_hid_media_button_send(int press, hccast_icar_hid_media_e type)
{
    int ret = -1;
    icar_hid_media_e icar_type = ICAR_HID_MEDIA_PLAY;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_hid_media_button_send)
    {
        switch (type)
        {
            case HCCAST_ICAR_HID_MEDIA_PLAY:
                icar_type = ICAR_HID_MEDIA_PLAY;
                break;
            case HCCAST_ICAR_HID_MEDIA_PAUSE:
                icar_type = ICAR_HID_MEDIA_PAUSE;
                break;
            case HCCAST_ICAR_HID_MEDIA_NEXT_TRACK:
                icar_type = ICAR_HID_MEDIA_NEXT_TRACK;
                break;
            case HCCAST_ICAR_HID_MEDIA_PREV_TRACK:
                icar_type = ICAR_HID_MEDIA_PREV_TRACK;
                break;
        }

        ret = g_icar_intf.icar_hid_media_button_send(press, icar_type);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_hid_telephony_send(int press, hccast_icar_hid_telephony_e type)
{
    int ret = -1;
    icar_hid_telephony_e icar_type = ICAR_HID_TELEPHONY_HOOK_SWICH;

    if (!g_icar_inst)
    {
        hccast_log(LL_ERROR, "ICar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_icar_inst->srv_mutex);

    if (g_icar_intf.icar_hid_telephony_send)
    {
        switch (type)
        {
            case HCCAST_ICAR_HID_TELEPHONY_HOOK_SWICH:
                icar_type = ICAR_HID_TELEPHONY_HOOK_SWICH;
                break;
            case HCCAST_ICAR_HID_TELEPHONY_DROP:
                icar_type = ICAR_HID_TELEPHONY_DROP;
                break;
        }

        ret = g_icar_intf.icar_hid_telephony_send(press, icar_type);
    }

    pthread_mutex_unlock(&g_icar_inst->srv_mutex);

    return ret;
}

int hccast_icar_event_notify(hccast_icar_event_e evt, hccast_icar_event_args_u *arg)
{
    if (g_icar_inst->notifer)
        g_icar_inst->notifer(evt, arg);

    return 0;
}

int hccast_icar_fps_get(void)
{
    if (g_icar_inst->mode == ICAR_MODE_USB)
    {
        return g_icar_inst->icar_usb_config.max_fps;
    }
    else
    {
        return g_icar_inst->icar_wl_config.max_fps;
    }
}

int hccast_icar_video_disable_clear(void)
{
    return hccast_icar_avplayer_video_disable(0);
}
