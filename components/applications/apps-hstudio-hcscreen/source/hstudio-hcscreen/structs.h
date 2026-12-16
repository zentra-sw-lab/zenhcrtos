#ifndef EEZ_LVGL_UI_STRUCTS_H
#define EEZ_LVGL_UI_STRUCTS_H

#include "eez-flow.h"


#if defined(EEZ_FOR_LVGL)

#include <stdint.h>
#include <stdbool.h>

#include "vars.h"

using namespace eez;

enum FlowStructures {
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO = 16384,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO = 16385,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO = 16386,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA = 16387,
    FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA = 16388,
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO = 16389
};

enum FlowArrayOfStructures {
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_NETWORK_INFO = 81920,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO = 81921,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO = 81922,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SETTING_DATA = 81923,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SYSTEM_DATA = 81924,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_P2P_INFO = 81925
};

enum idv_struct_network_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_DETECTING = 0,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_ON = 1,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_MAC = 2,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_MODE = 3,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_PWD = 4,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_SSID = 5,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_PWD = 6,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_QUALITY = 7,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_IP = 8,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_ENCRYPTION = 9,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_FREQ = 10,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_SSID = 11,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_IP = 12,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_NUM = 13,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_CONNECTED = 14,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_CONNECTING = 15,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_SHOW = 16,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_SCANNING = 17,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_P2P_PIN = 18,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_IS_5G_SUPPORTED = 19,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_NUM_FIELDS
};

enum idv_struct_wirelesscast_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_HIDE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_VIDEO_HIDE = 1,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_CAST_VIDEO_HIDE = 2,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_CAST_QR_TEXT = 3,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WECHAT_QR_TEXT = 4,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_GUIDE_QR_TEXT = 5,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_NUM_FIELDS
};

enum idv_struct_wirelesscast_video_playinfoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAYING = 1,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_TOTAL_TIME = 2,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_TOTAL_TIME_STR = 3,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAY_TIME = 4,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAY_TIME_STR = 5,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_MEDIA_TYPE = 6,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_NUM_FIELDS
};

enum idv_struct_setting_dataFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_IMAGE_MODE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_CONTRAST = 1,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_CONTRAST = 2,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BRIGHTNESS = 3,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_BRIGHTNESS = 4,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_COLOR = 5,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_COLOR = 6,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_SHARPNESS = 7,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_SHARPNESS = 8,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_COLOR_TEMPERATURE = 9,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_SOUND_MODE = 10,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TREBLE = 11,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BASS = 12,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BALANCE = 13,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_EQ_ON_OFF = 14,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_EQ_MODE = 15,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_OUTPUT_DEVICE = 16,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_DIGITAL_OUTPUT = 17,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AUDIO_TRACK = 18,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_VOLUME = 19,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_FLIP = 20,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TIME_AUTO_SLEEP = 21,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TIME_MENU_SHOW = 22,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BLUETOOTH_MODE = 23,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_CONNECTED_DEVICE = 24,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_ISMUTE = 25,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_NUM_FIELDS
};

enum idv_struct_system_dataFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_FIELD_PRODUCT_ID = 0,
    FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_FIELD_FIRMWARE_VER = 1,
    FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_NUM_FIELDS
};

enum idv_struct_p2p_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_HIDE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_ENTERED = 1,
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_NUM_FIELDS
};

struct idv_struct_network_infoValue {
    Value value;
    
    idv_struct_network_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO, 0);
    }
    
    idv_struct_network_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    bool wifi_detecting() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_DETECTING].getBoolean();
    }
    void wifi_detecting(bool wifi_detecting) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_DETECTING] = BooleanValue(wifi_detecting);
    }
    
    bool wifi_on() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_ON].getBoolean();
    }
    void wifi_on(bool wifi_on) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_ON] = BooleanValue(wifi_on);
    }
    
    const char *mac() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_MAC].getString();
    }
    void mac(const char *mac) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_MAC] = StringValue(mac);
    }
    
    bool ap_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_MODE].getBoolean();
    }
    void ap_mode(bool ap_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_MODE] = BooleanValue(ap_mode);
    }
    
    const char *ap_pwd() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_PWD].getString();
    }
    void ap_pwd(const char *ap_pwd) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_PWD] = StringValue(ap_pwd);
    }
    
    const char *sta_ssid() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_SSID].getString();
    }
    void sta_ssid(const char *sta_ssid) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_SSID] = StringValue(sta_ssid);
    }
    
    const char *sta_pwd() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_PWD].getString();
    }
    void sta_pwd(const char *sta_pwd) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_PWD] = StringValue(sta_pwd);
    }
    
    int quality() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_QUALITY].getInt();
    }
    void quality(int quality) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_QUALITY] = IntegerValue(quality);
    }
    
    const char *sta_ip() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_IP].getString();
    }
    void sta_ip(const char *sta_ip) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_IP] = StringValue(sta_ip);
    }
    
    const char *sta_encryption() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_ENCRYPTION].getString();
    }
    void sta_encryption(const char *sta_encryption) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_ENCRYPTION] = StringValue(sta_encryption);
    }
    
    int sta_freq() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_FREQ].getInt();
    }
    void sta_freq(int sta_freq) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_FREQ] = IntegerValue(sta_freq);
    }
    
    const char *ap_ssid() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_SSID].getString();
    }
    void ap_ssid(const char *ap_ssid) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_SSID] = StringValue(ap_ssid);
    }
    
    const char *ap_ip() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_IP].getString();
    }
    void ap_ip(const char *ap_ip) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_IP] = StringValue(ap_ip);
    }
    
    int ap_num() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_NUM].getInt();
    }
    void ap_num(int ap_num) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_NUM] = IntegerValue(ap_num);
    }
    
    bool wifi_connected() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_CONNECTED].getBoolean();
    }
    void wifi_connected(bool wifi_connected) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_CONNECTED] = BooleanValue(wifi_connected);
    }
    
    bool wifi_connecting() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_CONNECTING].getBoolean();
    }
    void wifi_connecting(bool wifi_connecting) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_CONNECTING] = BooleanValue(wifi_connecting);
    }
    
    bool wifi_show() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_SHOW].getBoolean();
    }
    void wifi_show(bool wifi_show) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_SHOW] = BooleanValue(wifi_show);
    }
    
    bool wifi_scanning() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_SCANNING].getBoolean();
    }
    void wifi_scanning(bool wifi_scanning) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_SCANNING] = BooleanValue(wifi_scanning);
    }
    
    const char *p2p_pin() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_P2P_PIN].getString();
    }
    void p2p_pin(const char *p2p_pin) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_P2P_PIN] = StringValue(p2p_pin);
    }
    
    bool is_5g_supported() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_IS_5G_SUPPORTED].getBoolean();
    }
    void is_5g_supported(bool is_5g_supported) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_IS_5G_SUPPORTED] = BooleanValue(is_5g_supported);
    }
};

typedef ArrayOf<idv_struct_network_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_NETWORK_INFO> ArrayOfidv_struct_network_infoValue;
struct idv_struct_wirelesscast_infoValue {
    Value value;
    
    idv_struct_wirelesscast_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO, 0);
    }
    
    idv_struct_wirelesscast_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    bool wirelesscast_hide() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_HIDE].getBoolean();
    }
    void wirelesscast_hide(bool wirelesscast_hide) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_HIDE] = BooleanValue(wirelesscast_hide);
    }
    
    bool wirelesscast_video_hide() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_VIDEO_HIDE].getBoolean();
    }
    void wirelesscast_video_hide(bool wirelesscast_video_hide) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_VIDEO_HIDE] = BooleanValue(wirelesscast_video_hide);
    }
    
    bool wirelesscast_cast_video_hide() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_CAST_VIDEO_HIDE].getBoolean();
    }
    void wirelesscast_cast_video_hide(bool wirelesscast_cast_video_hide) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_CAST_VIDEO_HIDE] = BooleanValue(wirelesscast_cast_video_hide);
    }
    
    const char *cast_qr_text() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_CAST_QR_TEXT].getString();
    }
    void cast_qr_text(const char *cast_qr_text) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_CAST_QR_TEXT] = StringValue(cast_qr_text);
    }
    
    const char *wechat_qr_text() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WECHAT_QR_TEXT].getString();
    }
    void wechat_qr_text(const char *wechat_qr_text) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WECHAT_QR_TEXT] = StringValue(wechat_qr_text);
    }
    
    const char *guide_qr_text() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_GUIDE_QR_TEXT].getString();
    }
    void guide_qr_text(const char *guide_qr_text) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_GUIDE_QR_TEXT] = StringValue(guide_qr_text);
    }
};

typedef ArrayOf<idv_struct_wirelesscast_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO> ArrayOfidv_struct_wirelesscast_infoValue;
struct idv_struct_wirelesscast_video_playinfoValue {
    Value value;
    
    idv_struct_wirelesscast_video_playinfoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO, 0);
    }
    
    idv_struct_wirelesscast_video_playinfoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_NAME] = StringValue(name);
    }
    
    bool playing() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAYING].getBoolean();
    }
    void playing(bool playing) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAYING] = BooleanValue(playing);
    }
    
    int total_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_TOTAL_TIME].getInt();
    }
    void total_time(int total_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_TOTAL_TIME] = IntegerValue(total_time);
    }
    
    const char *total_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_TOTAL_TIME_STR].getString();
    }
    void total_time_str(const char *total_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_TOTAL_TIME_STR] = StringValue(total_time_str);
    }
    
    int play_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAY_TIME].getInt();
    }
    void play_time(int play_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAY_TIME] = IntegerValue(play_time);
    }
    
    const char *play_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAY_TIME_STR].getString();
    }
    void play_time_str(const char *play_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_PLAY_TIME_STR] = StringValue(play_time_str);
    }
    
    const char *media_type() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_MEDIA_TYPE].getString();
    }
    void media_type(const char *media_type) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO_FIELD_MEDIA_TYPE] = StringValue(media_type);
    }
};

typedef ArrayOf<idv_struct_wirelesscast_video_playinfoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO> ArrayOfidv_struct_wirelesscast_video_playinfoValue;
struct idv_struct_setting_dataValue {
    Value value;
    
    idv_struct_setting_dataValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA, 0);
    }
    
    idv_struct_setting_dataValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    int image_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_IMAGE_MODE].getInt();
    }
    void image_mode(int image_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_IMAGE_MODE] = IntegerValue(image_mode);
    }
    
    int contrast() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_CONTRAST].getInt();
    }
    void contrast(int contrast) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_CONTRAST] = IntegerValue(contrast);
    }
    
    int user_contrast() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_CONTRAST].getInt();
    }
    void user_contrast(int user_contrast) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_CONTRAST] = IntegerValue(user_contrast);
    }
    
    int brightness() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BRIGHTNESS].getInt();
    }
    void brightness(int brightness) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BRIGHTNESS] = IntegerValue(brightness);
    }
    
    int user_brightness() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_BRIGHTNESS].getInt();
    }
    void user_brightness(int user_brightness) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_BRIGHTNESS] = IntegerValue(user_brightness);
    }
    
    int color() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_COLOR].getInt();
    }
    void color(int color) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_COLOR] = IntegerValue(color);
    }
    
    int user_color() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_COLOR].getInt();
    }
    void user_color(int user_color) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_COLOR] = IntegerValue(user_color);
    }
    
    int sharpness() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_SHARPNESS].getInt();
    }
    void sharpness(int sharpness) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_SHARPNESS] = IntegerValue(sharpness);
    }
    
    int user_sharpness() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_SHARPNESS].getInt();
    }
    void user_sharpness(int user_sharpness) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_USER_SHARPNESS] = IntegerValue(user_sharpness);
    }
    
    int color_temperature() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_COLOR_TEMPERATURE].getInt();
    }
    void color_temperature(int color_temperature) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_COLOR_TEMPERATURE] = IntegerValue(color_temperature);
    }
    
    int sound_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_SOUND_MODE].getInt();
    }
    void sound_mode(int sound_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_SOUND_MODE] = IntegerValue(sound_mode);
    }
    
    int treble() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TREBLE].getInt();
    }
    void treble(int treble) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TREBLE] = IntegerValue(treble);
    }
    
    int bass() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BASS].getInt();
    }
    void bass(int bass) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BASS] = IntegerValue(bass);
    }
    
    int balance() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BALANCE].getInt();
    }
    void balance(int balance) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BALANCE] = IntegerValue(balance);
    }
    
    bool eq_on_off() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_EQ_ON_OFF].getBoolean();
    }
    void eq_on_off(bool eq_on_off) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_EQ_ON_OFF] = BooleanValue(eq_on_off);
    }
    
    int eq_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_EQ_MODE].getInt();
    }
    void eq_mode(int eq_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_EQ_MODE] = IntegerValue(eq_mode);
    }
    
    int output_device() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_OUTPUT_DEVICE].getInt();
    }
    void output_device(int output_device) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_OUTPUT_DEVICE] = IntegerValue(output_device);
    }
    
    int digital_output() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_DIGITAL_OUTPUT].getInt();
    }
    void digital_output(int digital_output) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_DIGITAL_OUTPUT] = IntegerValue(digital_output);
    }
    
    int audio_track() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AUDIO_TRACK].getInt();
    }
    void audio_track(int audio_track) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AUDIO_TRACK] = IntegerValue(audio_track);
    }
    
    int volume() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_VOLUME].getInt();
    }
    void volume(int volume) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_VOLUME] = IntegerValue(volume);
    }
    
    int flip() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_FLIP].getInt();
    }
    void flip(int flip) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_FLIP] = IntegerValue(flip);
    }
    
    int time_auto_sleep() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TIME_AUTO_SLEEP].getInt();
    }
    void time_auto_sleep(int time_auto_sleep) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TIME_AUTO_SLEEP] = IntegerValue(time_auto_sleep);
    }
    
    int time_menu_show() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TIME_MENU_SHOW].getInt();
    }
    void time_menu_show(int time_menu_show) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_TIME_MENU_SHOW] = IntegerValue(time_menu_show);
    }
    
    int bluetooth_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BLUETOOTH_MODE].getInt();
    }
    void bluetooth_mode(int bluetooth_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_BLUETOOTH_MODE] = IntegerValue(bluetooth_mode);
    }
    
    const char *connected_device() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_CONNECTED_DEVICE].getString();
    }
    void connected_device(const char *connected_device) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_CONNECTED_DEVICE] = StringValue(connected_device);
    }
    
    bool ismute() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_ISMUTE].getBoolean();
    }
    void ismute(bool ismute) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_ISMUTE] = BooleanValue(ismute);
    }
};

typedef ArrayOf<idv_struct_setting_dataValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SETTING_DATA> ArrayOfidv_struct_setting_dataValue;
struct idv_struct_system_dataValue {
    Value value;
    
    idv_struct_system_dataValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA, 0);
    }
    
    idv_struct_system_dataValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *product_id() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_FIELD_PRODUCT_ID].getString();
    }
    void product_id(const char *product_id) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_FIELD_PRODUCT_ID] = StringValue(product_id);
    }
    
    const char *firmware_ver() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_FIELD_FIRMWARE_VER].getString();
    }
    void firmware_ver(const char *firmware_ver) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SYSTEM_DATA_FIELD_FIRMWARE_VER] = StringValue(firmware_ver);
    }
};

typedef ArrayOf<idv_struct_system_dataValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SYSTEM_DATA> ArrayOfidv_struct_system_dataValue;
struct idv_struct_p2p_infoValue {
    Value value;
    
    idv_struct_p2p_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO, 0);
    }
    
    idv_struct_p2p_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    bool p2p_hide() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_HIDE].getBoolean();
    }
    void p2p_hide(bool p2p_hide) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_HIDE] = BooleanValue(p2p_hide);
    }
    
    bool p2p_entered() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_ENTERED].getBoolean();
    }
    void p2p_entered(bool p2p_entered) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_ENTERED] = BooleanValue(p2p_entered);
    }
};

typedef ArrayOf<idv_struct_p2p_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_P2P_INFO> ArrayOfidv_struct_p2p_infoValue;


#endif

#endif /*EEZ_LVGL_UI_STRUCTS_H*/
