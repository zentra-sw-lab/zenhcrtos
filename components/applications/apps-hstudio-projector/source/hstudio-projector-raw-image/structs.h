#ifndef EEZ_LVGL_UI_STRUCTS_H
#define EEZ_LVGL_UI_STRUCTS_H

#include "eez-flow.h"


#if defined(EEZ_FOR_LVGL)

#include <stdint.h>
#include <stdbool.h>

#include "vars.h"

using namespace eez;

enum FlowStructures {
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM = 16384,
    FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY = 16385,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO = 16386,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO = 16387,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO = 16388,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO = 16389,
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO = 16390,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO = 16391,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO = 16392,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO = 16393,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM = 16394,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO = 16395,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO = 16396,
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO = 16397,
    FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO = 16398,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA = 16399,
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM = 16400,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA = 16401,
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO = 16402
};

enum FlowArrayOfStructures {
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_FILELIST_ITEM = 81920,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_INT_ARRAY = 81921,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_MUSICINFO = 81922,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO = 81923,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO = 81924,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_VIDEO_PLAYINFO = 81925,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_EBOOK_INFO = 81926,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO = 81927,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_PLAYINFO = 81928,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO = 81929,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM = 81930,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_NETWORK_INFO = 81931,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO = 81932,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_P2P_INFO = 81933,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO = 81934,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SETTING_DATA = 81935,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM = 81936,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA = 81937,
    FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO = 81938
};

enum idv_struct_filelist_itemFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_IDX = 0,
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_NAME = 1,
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_EMPTY = 2,
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_ISDIR = 3,
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_ISRETURN = 4,
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_IMAGE = 5,
    FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_NUM_FIELDS
};

enum idv_struct_int_arrayFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY_FIELD_ITEMS = 0,
    FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY_NUM_FIELDS
};

enum idv_struct_musicinfoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_ALBUM_NAME = 1,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_ARTIST_NAME = 2,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_FILE_SIZE = 3,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAYING = 4,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_REPEAT_MODE = 5,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_TOTAL_TIME = 6,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_TOTAL_TIME_STR = 7,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_TIME = 8,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_TIME_STR = 9,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_SEEK_TIME = 10,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_SEEK_TIME_STR = 11,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_RATE = 12,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_RATE_STR = 13,
    FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_NUM_FIELDS
};

enum idv_struct_iptv_media_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_DURATION = 0,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IS_LIVE = 1,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IS_UPCOMING = 2,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_VIEW = 3,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IMAGE = 4,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_TITLE = 5,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_HIDDEN = 6,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_VIEW_HIDDEN = 7,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_NUM_FIELDS
};

enum idv_struct_iptv_playinfoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAYING = 1,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_TOTAL_TIME = 2,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_TOTAL_TIME_STR = 3,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAY_TIME = 4,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAY_TIME_STR = 5,
    FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_NUM_FIELDS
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

enum idv_struct_ebook_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_HAVE_MUSIC = 0,
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_NAME = 1,
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_CONTENT = 2,
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_PERCENT = 3,
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_SIZE = 4,
    FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_NUM_FIELDS
};

enum idv_struct_photo_playinfoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_RESOLUTION = 1,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_FILE_SIZE = 2,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_PLAYING = 3,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_REPEAT_MODE = 4,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_DIS_MODE = 5,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_DATE = 6,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_TIME = 7,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_ZOOM_STATE = 8,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_EFFECT = 9,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_MUSIC_PLAYING = 10,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_MULTI_GRID = 11,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_IN_PHOTO_FLAG = 12,
    FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_NUM_FIELDS
};

enum idv_struct_playinfoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_RESOLUTION = 1,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_AUDIO_INFO = 2,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SUBTT_INFO = 3,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_FILE_SIZE = 4,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAYING = 5,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_REPEAT_MODE = 6,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_ASPECT_MODE = 7,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_ZOOM_FACTOR = 8,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TOTAL_TIME = 9,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TOTAL_TIME_STR = 10,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_TIME = 11,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_TIME_STR = 12,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SEEK_TIME = 13,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SEEK_TIME_STR = 14,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_RATE = 15,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_RATE_STR = 16,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_CLIP_MODE = 17,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_DATE = 18,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TIME = 19,
    FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_NUM_FIELDS
};

enum idv_struct_setting_bluetooth_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_BLUETOOTH_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_MODE = 1,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_STATUS = 2,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_HID_ENABLE = 3,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_NUM_FIELDS
};

enum idv_struct_bt_device_itemFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_TYPE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_NAME = 1,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_STATUS = 2,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IDX = 3,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IS_DIS = 4,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IS_TITLE = 5,
    FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_NUM_FIELDS
};

enum idv_struct_network_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_NOT_EXIST = 0,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_DETECTING = 1,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_ON = 2,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_MAC = 3,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_MODE = 4,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_AP_PWD = 5,
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_STA_SSID = 6,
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
    FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_NUM_FIELDS
};

enum idv_struct_wirelesscast_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_HIDE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_VIDEO_HIDE = 1,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_FIELD_WIRELESSCAST_CAST_VIDEO_HIDE = 2,
    FLOW_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO_NUM_FIELDS
};

enum idv_struct_p2p_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_FIELD_P2P_HIDE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_P2P_INFO_NUM_FIELDS
};

enum idv_struct_wiredcast_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO_FIELD_WIREDCAST_HIDE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO_NUM_FIELDS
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
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_ZOOMOUT_CNT = 26,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AIRP2P_CHANNEL = 27,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AIRCAST_MODE = 28,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_VIDEO_DELAY = 29,
    FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_NUM_FIELDS
};

enum idv_struct_wifilist_itemFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_NAME = 0,
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_EMPTY = 1,
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_STRENGTH = 2,
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_STATUS = 3,
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_ENCRYPTION = 4,
    FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_NUM_FIELDS
};

enum idv_struct_factory_setting_dataFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CHANNEL = 0,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_PQ_ONOFF = 1,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_DYN_CONTRAST_ONOFF = 2,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_HW_INFO = 3,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_IMAGE_MODE = 4,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CONTRAST = 5,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_BRIGHTNESS = 6,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_COLOR = 7,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_SHARPNESS = 8,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_COLOR_TEMPERATURE = 9,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CVBS_AEF = 10,
    FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_NUM_FIELDS
};

enum idv_struct_keystone_infoFlowStructureFields {
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_X_VALUE = 0,
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_Y_VALUE = 1,
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_YAW = 2,
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_PITCH = 3,
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_ROLL = 4,
    FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_NUM_FIELDS
};

struct idv_struct_filelist_itemValue {
    Value value;
    
    idv_struct_filelist_itemValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM, 0);
    }
    
    idv_struct_filelist_itemValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    int idx() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_IDX].getInt();
    }
    void idx(int idx) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_IDX] = IntegerValue(idx);
    }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_NAME] = StringValue(name);
    }
    
    bool empty() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_EMPTY].getBoolean();
    }
    void empty(bool empty) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_EMPTY] = BooleanValue(empty);
    }
    
    bool isdir() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_ISDIR].getBoolean();
    }
    void isdir(bool isdir) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_ISDIR] = BooleanValue(isdir);
    }
    
    bool isreturn() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_ISRETURN].getBoolean();
    }
    void isreturn(bool isreturn) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_ISRETURN] = BooleanValue(isreturn);
    }
    
    int image() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_IMAGE].getInt();
    }
    void image(int image) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FILELIST_ITEM_FIELD_IMAGE] = IntegerValue(image);
    }
};

typedef ArrayOf<idv_struct_filelist_itemValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_FILELIST_ITEM> ArrayOfidv_struct_filelist_itemValue;
struct idv_struct_int_arrayValue {
    Value value;
    
    idv_struct_int_arrayValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY, 0);
    }
    
    idv_struct_int_arrayValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    ArrayOfInteger items() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY_FIELD_ITEMS];
    }
    void items(ArrayOfInteger items) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_INT_ARRAY_FIELD_ITEMS] = items.value;
    }
};

typedef ArrayOf<idv_struct_int_arrayValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_INT_ARRAY> ArrayOfidv_struct_int_arrayValue;
struct idv_struct_musicinfoValue {
    Value value;
    
    idv_struct_musicinfoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO, 0);
    }
    
    idv_struct_musicinfoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_NAME] = StringValue(name);
    }
    
    const char *album_name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_ALBUM_NAME].getString();
    }
    void album_name(const char *album_name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_ALBUM_NAME] = StringValue(album_name);
    }
    
    const char *artist_name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_ARTIST_NAME].getString();
    }
    void artist_name(const char *artist_name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_ARTIST_NAME] = StringValue(artist_name);
    }
    
    const char *file_size() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_FILE_SIZE].getString();
    }
    void file_size(const char *file_size) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_FILE_SIZE] = StringValue(file_size);
    }
    
    bool playing() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAYING].getBoolean();
    }
    void playing(bool playing) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAYING] = BooleanValue(playing);
    }
    
    int repeat_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_REPEAT_MODE].getInt();
    }
    void repeat_mode(int repeat_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_REPEAT_MODE] = IntegerValue(repeat_mode);
    }
    
    int total_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_TOTAL_TIME].getInt();
    }
    void total_time(int total_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_TOTAL_TIME] = IntegerValue(total_time);
    }
    
    const char *total_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_TOTAL_TIME_STR].getString();
    }
    void total_time_str(const char *total_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_TOTAL_TIME_STR] = StringValue(total_time_str);
    }
    
    int play_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_TIME].getInt();
    }
    void play_time(int play_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_TIME] = IntegerValue(play_time);
    }
    
    const char *play_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_TIME_STR].getString();
    }
    void play_time_str(const char *play_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_TIME_STR] = StringValue(play_time_str);
    }
    
    int seek_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_SEEK_TIME].getInt();
    }
    void seek_time(int seek_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_SEEK_TIME] = IntegerValue(seek_time);
    }
    
    const char *seek_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_SEEK_TIME_STR].getString();
    }
    void seek_time_str(const char *seek_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_SEEK_TIME_STR] = StringValue(seek_time_str);
    }
    
    float play_rate() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_RATE].getFloat();
    }
    void play_rate(float play_rate) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_RATE] = FloatValue(play_rate);
    }
    
    const char *play_rate_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_RATE_STR].getString();
    }
    void play_rate_str(const char *play_rate_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_MUSICINFO_FIELD_PLAY_RATE_STR] = StringValue(play_rate_str);
    }
};

typedef ArrayOf<idv_struct_musicinfoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_MUSICINFO> ArrayOfidv_struct_musicinfoValue;
struct idv_struct_iptv_media_infoValue {
    Value value;
    
    idv_struct_iptv_media_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO, 0);
    }
    
    idv_struct_iptv_media_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *duration() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_DURATION].getString();
    }
    void duration(const char *duration) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_DURATION] = StringValue(duration);
    }
    
    bool is_live() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IS_LIVE].getBoolean();
    }
    void is_live(bool is_live) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IS_LIVE] = BooleanValue(is_live);
    }
    
    bool is_upcoming() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IS_UPCOMING].getBoolean();
    }
    void is_upcoming(bool is_upcoming) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IS_UPCOMING] = BooleanValue(is_upcoming);
    }
    
    int view() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_VIEW].getInt();
    }
    void view(int view) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_VIEW] = IntegerValue(view);
    }
    
    int image() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IMAGE].getInt();
    }
    void image(int image) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_IMAGE] = IntegerValue(image);
    }
    
    const char *title() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_TITLE].getString();
    }
    void title(const char *title) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_TITLE] = StringValue(title);
    }
    
    bool hidden() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_HIDDEN].getBoolean();
    }
    void hidden(bool hidden) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_HIDDEN] = BooleanValue(hidden);
    }
    
    bool view_hidden() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_VIEW_HIDDEN].getBoolean();
    }
    void view_hidden(bool view_hidden) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO_FIELD_VIEW_HIDDEN] = BooleanValue(view_hidden);
    }
};

typedef ArrayOf<idv_struct_iptv_media_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_IPTV_MEDIA_INFO> ArrayOfidv_struct_iptv_media_infoValue;
struct idv_struct_iptv_playinfoValue {
    Value value;
    
    idv_struct_iptv_playinfoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO, 0);
    }
    
    idv_struct_iptv_playinfoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_NAME] = StringValue(name);
    }
    
    bool playing() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAYING].getBoolean();
    }
    void playing(bool playing) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAYING] = BooleanValue(playing);
    }
    
    int total_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_TOTAL_TIME].getInt();
    }
    void total_time(int total_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_TOTAL_TIME] = IntegerValue(total_time);
    }
    
    const char *total_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_TOTAL_TIME_STR].getString();
    }
    void total_time_str(const char *total_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_TOTAL_TIME_STR] = StringValue(total_time_str);
    }
    
    int play_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAY_TIME].getInt();
    }
    void play_time(int play_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAY_TIME] = IntegerValue(play_time);
    }
    
    const char *play_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAY_TIME_STR].getString();
    }
    void play_time_str(const char *play_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO_FIELD_PLAY_TIME_STR] = StringValue(play_time_str);
    }
};

typedef ArrayOf<idv_struct_iptv_playinfoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_IPTV_PLAYINFO> ArrayOfidv_struct_iptv_playinfoValue;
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
struct idv_struct_ebook_infoValue {
    Value value;
    
    idv_struct_ebook_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO, 0);
    }
    
    idv_struct_ebook_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    bool have_music() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_HAVE_MUSIC].getBoolean();
    }
    void have_music(bool have_music) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_HAVE_MUSIC] = BooleanValue(have_music);
    }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_NAME] = StringValue(name);
    }
    
    const char *content() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_CONTENT].getString();
    }
    void content(const char *content) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_CONTENT] = StringValue(content);
    }
    
    const char *percent() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_PERCENT].getString();
    }
    void percent(const char *percent) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_PERCENT] = StringValue(percent);
    }
    
    const char *size() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_SIZE].getString();
    }
    void size(const char *size) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_EBOOK_INFO_FIELD_SIZE] = StringValue(size);
    }
};

typedef ArrayOf<idv_struct_ebook_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_EBOOK_INFO> ArrayOfidv_struct_ebook_infoValue;
struct idv_struct_photo_playinfoValue {
    Value value;
    
    idv_struct_photo_playinfoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO, 0);
    }
    
    idv_struct_photo_playinfoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_NAME] = StringValue(name);
    }
    
    const char *resolution() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_RESOLUTION].getString();
    }
    void resolution(const char *resolution) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_RESOLUTION] = StringValue(resolution);
    }
    
    const char *file_size() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_FILE_SIZE].getString();
    }
    void file_size(const char *file_size) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_FILE_SIZE] = StringValue(file_size);
    }
    
    bool playing() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_PLAYING].getBoolean();
    }
    void playing(bool playing) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_PLAYING] = BooleanValue(playing);
    }
    
    int repeat_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_REPEAT_MODE].getInt();
    }
    void repeat_mode(int repeat_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_REPEAT_MODE] = IntegerValue(repeat_mode);
    }
    
    int dis_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_DIS_MODE].getInt();
    }
    void dis_mode(int dis_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_DIS_MODE] = IntegerValue(dis_mode);
    }
    
    const char *date() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_DATE].getString();
    }
    void date(const char *date) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_DATE] = StringValue(date);
    }
    
    const char *time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_TIME].getString();
    }
    void time(const char *time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_TIME] = StringValue(time);
    }
    
    int zoom_state() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_ZOOM_STATE].getInt();
    }
    void zoom_state(int zoom_state) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_ZOOM_STATE] = IntegerValue(zoom_state);
    }
    
    int effect() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_EFFECT].getInt();
    }
    void effect(int effect) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_EFFECT] = IntegerValue(effect);
    }
    
    bool music_playing() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_MUSIC_PLAYING].getBoolean();
    }
    void music_playing(bool music_playing) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_MUSIC_PLAYING] = BooleanValue(music_playing);
    }
    
    int multi_grid() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_MULTI_GRID].getInt();
    }
    void multi_grid(int multi_grid) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_MULTI_GRID] = IntegerValue(multi_grid);
    }
    
    bool in_photo_flag() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_IN_PHOTO_FLAG].getBoolean();
    }
    void in_photo_flag(bool in_photo_flag) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO_FIELD_IN_PHOTO_FLAG] = BooleanValue(in_photo_flag);
    }
};

typedef ArrayOf<idv_struct_photo_playinfoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_PHOTO_PLAYINFO> ArrayOfidv_struct_photo_playinfoValue;
struct idv_struct_playinfoValue {
    Value value;
    
    idv_struct_playinfoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO, 0);
    }
    
    idv_struct_playinfoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_NAME] = StringValue(name);
    }
    
    const char *resolution() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_RESOLUTION].getString();
    }
    void resolution(const char *resolution) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_RESOLUTION] = StringValue(resolution);
    }
    
    const char *audio_info() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_AUDIO_INFO].getString();
    }
    void audio_info(const char *audio_info) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_AUDIO_INFO] = StringValue(audio_info);
    }
    
    const char *subtt_info() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SUBTT_INFO].getString();
    }
    void subtt_info(const char *subtt_info) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SUBTT_INFO] = StringValue(subtt_info);
    }
    
    const char *file_size() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_FILE_SIZE].getString();
    }
    void file_size(const char *file_size) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_FILE_SIZE] = StringValue(file_size);
    }
    
    bool playing() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAYING].getBoolean();
    }
    void playing(bool playing) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAYING] = BooleanValue(playing);
    }
    
    int repeat_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_REPEAT_MODE].getInt();
    }
    void repeat_mode(int repeat_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_REPEAT_MODE] = IntegerValue(repeat_mode);
    }
    
    int aspect_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_ASPECT_MODE].getInt();
    }
    void aspect_mode(int aspect_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_ASPECT_MODE] = IntegerValue(aspect_mode);
    }
    
    float zoom_factor() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_ZOOM_FACTOR].getFloat();
    }
    void zoom_factor(float zoom_factor) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_ZOOM_FACTOR] = FloatValue(zoom_factor);
    }
    
    int total_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TOTAL_TIME].getInt();
    }
    void total_time(int total_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TOTAL_TIME] = IntegerValue(total_time);
    }
    
    const char *total_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TOTAL_TIME_STR].getString();
    }
    void total_time_str(const char *total_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TOTAL_TIME_STR] = StringValue(total_time_str);
    }
    
    int play_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_TIME].getInt();
    }
    void play_time(int play_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_TIME] = IntegerValue(play_time);
    }
    
    const char *play_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_TIME_STR].getString();
    }
    void play_time_str(const char *play_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_TIME_STR] = StringValue(play_time_str);
    }
    
    int seek_time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SEEK_TIME].getInt();
    }
    void seek_time(int seek_time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SEEK_TIME] = IntegerValue(seek_time);
    }
    
    const char *seek_time_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SEEK_TIME_STR].getString();
    }
    void seek_time_str(const char *seek_time_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_SEEK_TIME_STR] = StringValue(seek_time_str);
    }
    
    float play_rate() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_RATE].getFloat();
    }
    void play_rate(float play_rate) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_RATE] = FloatValue(play_rate);
    }
    
    const char *play_rate_str() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_RATE_STR].getString();
    }
    void play_rate_str(const char *play_rate_str) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_PLAY_RATE_STR] = StringValue(play_rate_str);
    }
    
    int clip_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_CLIP_MODE].getInt();
    }
    void clip_mode(int clip_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_CLIP_MODE] = IntegerValue(clip_mode);
    }
    
    Value date() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_DATE];
    }
    void date(Value date) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_DATE] = date;
    }
    
    int time() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TIME].getInt();
    }
    void time(int time) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_PLAYINFO_FIELD_TIME] = IntegerValue(time);
    }
};

typedef ArrayOf<idv_struct_playinfoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_PLAYINFO> ArrayOfidv_struct_playinfoValue;
struct idv_struct_setting_bluetooth_infoValue {
    Value value;
    
    idv_struct_setting_bluetooth_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO, 0);
    }
    
    idv_struct_setting_bluetooth_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *bluetooth_name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_BLUETOOTH_NAME].getString();
    }
    void bluetooth_name(const char *bluetooth_name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_BLUETOOTH_NAME] = StringValue(bluetooth_name);
    }
    
    int mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_MODE].getInt();
    }
    void mode(int mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_MODE] = IntegerValue(mode);
    }
    
    int status() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_STATUS].getInt();
    }
    void status(int status) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_STATUS] = IntegerValue(status);
    }
    
    bool hid_enable() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_HID_ENABLE].getBoolean();
    }
    void hid_enable(bool hid_enable) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO_FIELD_HID_ENABLE] = BooleanValue(hid_enable);
    }
};

typedef ArrayOf<idv_struct_setting_bluetooth_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SETTING_BLUETOOTH_INFO> ArrayOfidv_struct_setting_bluetooth_infoValue;
struct idv_struct_bt_device_itemValue {
    Value value;
    
    idv_struct_bt_device_itemValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM, 0);
    }
    
    idv_struct_bt_device_itemValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    int type() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_TYPE].getInt();
    }
    void type(int type) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_TYPE] = IntegerValue(type);
    }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_NAME] = StringValue(name);
    }
    
    int status() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_STATUS].getInt();
    }
    void status(int status) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_STATUS] = IntegerValue(status);
    }
    
    int idx() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IDX].getInt();
    }
    void idx(int idx) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IDX] = IntegerValue(idx);
    }
    
    bool is_dis() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IS_DIS].getBoolean();
    }
    void is_dis(bool is_dis) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IS_DIS] = BooleanValue(is_dis);
    }
    
    bool is_title() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IS_TITLE].getBoolean();
    }
    void is_title(bool is_title) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM_FIELD_IS_TITLE] = BooleanValue(is_title);
    }
};

typedef ArrayOf<idv_struct_bt_device_itemValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_BT_DEVICE_ITEM> ArrayOfidv_struct_bt_device_itemValue;
struct idv_struct_network_infoValue {
    Value value;
    
    idv_struct_network_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO, 0);
    }
    
    idv_struct_network_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    bool wifi_not_exist() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_NOT_EXIST].getBoolean();
    }
    void wifi_not_exist(bool wifi_not_exist) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_NETWORK_INFO_FIELD_WIFI_NOT_EXIST] = BooleanValue(wifi_not_exist);
    }
    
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
};

typedef ArrayOf<idv_struct_wirelesscast_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIRELESSCAST_INFO> ArrayOfidv_struct_wirelesscast_infoValue;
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
};

typedef ArrayOf<idv_struct_p2p_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_P2P_INFO> ArrayOfidv_struct_p2p_infoValue;
struct idv_struct_wiredcast_infoValue {
    Value value;
    
    idv_struct_wiredcast_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO, 0);
    }
    
    idv_struct_wiredcast_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    bool wiredcast_hide() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO_FIELD_WIREDCAST_HIDE].getBoolean();
    }
    void wiredcast_hide(bool wiredcast_hide) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO_FIELD_WIREDCAST_HIDE] = BooleanValue(wiredcast_hide);
    }
};

typedef ArrayOf<idv_struct_wiredcast_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIREDCAST_INFO> ArrayOfidv_struct_wiredcast_infoValue;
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
    
    int zoomout_cnt() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_ZOOMOUT_CNT].getInt();
    }
    void zoomout_cnt(int zoomout_cnt) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_ZOOMOUT_CNT] = IntegerValue(zoomout_cnt);
    }
    
    int airp2p_channel() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AIRP2P_CHANNEL].getInt();
    }
    void airp2p_channel(int airp2p_channel) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AIRP2P_CHANNEL] = IntegerValue(airp2p_channel);
    }
    
    int aircast_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AIRCAST_MODE].getInt();
    }
    void aircast_mode(int aircast_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_AIRCAST_MODE] = IntegerValue(aircast_mode);
    }
    
    int video_delay() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_VIDEO_DELAY].getInt();
    }
    void video_delay(int video_delay) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_SETTING_DATA_FIELD_VIDEO_DELAY] = IntegerValue(video_delay);
    }
};

typedef ArrayOf<idv_struct_setting_dataValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_SETTING_DATA> ArrayOfidv_struct_setting_dataValue;
struct idv_struct_wifilist_itemValue {
    Value value;
    
    idv_struct_wifilist_itemValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM, 0);
    }
    
    idv_struct_wifilist_itemValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    const char *name() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_NAME].getString();
    }
    void name(const char *name) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_NAME] = StringValue(name);
    }
    
    bool empty() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_EMPTY].getBoolean();
    }
    void empty(bool empty) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_EMPTY] = BooleanValue(empty);
    }
    
    int strength() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_STRENGTH].getInt();
    }
    void strength(int strength) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_STRENGTH] = IntegerValue(strength);
    }
    
    int status() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_STATUS].getInt();
    }
    void status(int status) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_STATUS] = IntegerValue(status);
    }
    
    const char *encryption() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_ENCRYPTION].getString();
    }
    void encryption(const char *encryption) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM_FIELD_ENCRYPTION] = StringValue(encryption);
    }
};

typedef ArrayOf<idv_struct_wifilist_itemValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_WIFILIST_ITEM> ArrayOfidv_struct_wifilist_itemValue;
struct idv_struct_factory_setting_dataValue {
    Value value;
    
    idv_struct_factory_setting_dataValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA, 0);
    }
    
    idv_struct_factory_setting_dataValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    int channel() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CHANNEL].getInt();
    }
    void channel(int channel) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CHANNEL] = IntegerValue(channel);
    }
    
    int pq_onoff() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_PQ_ONOFF].getInt();
    }
    void pq_onoff(int pq_onoff) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_PQ_ONOFF] = IntegerValue(pq_onoff);
    }
    
    int dyn_contrast_onoff() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_DYN_CONTRAST_ONOFF].getInt();
    }
    void dyn_contrast_onoff(int dyn_contrast_onoff) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_DYN_CONTRAST_ONOFF] = IntegerValue(dyn_contrast_onoff);
    }
    
    const char *hw_info() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_HW_INFO].getString();
    }
    void hw_info(const char *hw_info) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_HW_INFO] = StringValue(hw_info);
    }
    
    int image_mode() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_IMAGE_MODE].getInt();
    }
    void image_mode(int image_mode) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_IMAGE_MODE] = IntegerValue(image_mode);
    }
    
    int contrast() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CONTRAST].getInt();
    }
    void contrast(int contrast) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CONTRAST] = IntegerValue(contrast);
    }
    
    int brightness() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_BRIGHTNESS].getInt();
    }
    void brightness(int brightness) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_BRIGHTNESS] = IntegerValue(brightness);
    }
    
    int color() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_COLOR].getInt();
    }
    void color(int color) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_COLOR] = IntegerValue(color);
    }
    
    int sharpness() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_SHARPNESS].getInt();
    }
    void sharpness(int sharpness) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_SHARPNESS] = IntegerValue(sharpness);
    }
    
    int color_temperature() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_COLOR_TEMPERATURE].getInt();
    }
    void color_temperature(int color_temperature) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_COLOR_TEMPERATURE] = IntegerValue(color_temperature);
    }
    
    int cvbs_aef() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CVBS_AEF].getInt();
    }
    void cvbs_aef(int cvbs_aef) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA_FIELD_CVBS_AEF] = IntegerValue(cvbs_aef);
    }
};

typedef ArrayOf<idv_struct_factory_setting_dataValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_FACTORY_SETTING_DATA> ArrayOfidv_struct_factory_setting_dataValue;
struct idv_struct_keystone_infoValue {
    Value value;
    
    idv_struct_keystone_infoValue() {
        value = Value::makeArrayRef(FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_NUM_FIELDS, FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO, 0);
    }
    
    idv_struct_keystone_infoValue(Value value) : value(value) {}
    
    operator Value() const { return value; }
    
    operator bool() const { return value.isArray(); }
    
    int x_value() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_X_VALUE].getInt();
    }
    void x_value(int x_value) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_X_VALUE] = IntegerValue(x_value);
    }
    
    int y_value() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_Y_VALUE].getInt();
    }
    void y_value(int y_value) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_Y_VALUE] = IntegerValue(y_value);
    }
    
    const char *yaw() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_YAW].getString();
    }
    void yaw(const char *yaw) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_YAW] = StringValue(yaw);
    }
    
    const char *pitch() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_PITCH].getString();
    }
    void pitch(const char *pitch) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_PITCH] = StringValue(pitch);
    }
    
    const char *roll() {
        return value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_ROLL].getString();
    }
    void roll(const char *roll) {
        value.getArray()->values[FLOW_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO_FIELD_ROLL] = StringValue(roll);
    }
};

typedef ArrayOf<idv_struct_keystone_infoValue, FLOW_ARRAY_OF_STRUCTURE_IDV_STRUCT_KEYSTONE_INFO> ArrayOfidv_struct_keystone_infoValue;


#endif

#endif /*EEZ_LVGL_UI_STRUCTS_H*/
