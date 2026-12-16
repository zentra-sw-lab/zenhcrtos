/**
* @file
* @brief                hudi bluetooth interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <stdatomic.h>
#include <signal.h>
#include <time.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <hcuapi/input-event-codes.h>
#include <semaphore.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_bluetooth.h>
#include "hudi_bluetooth_inter.h"

#pragma GCC diagnostic error "-Wreturn-type"
#pragma GCC diagnostic error "-Wincompatible-pointer-types"
#pragma GCC diagnostic error "-Wformat"
#pragma GCC diagnostic error "-Wint-conversion"
#pragma GCC diagnostic error "-Wimplicit-function-declaration"

#define AC6951C_FRAME_CMD_BUFFER_SIZE         4096
#define AC6951C_MIN_FRMAE_SIZE                10
#define AC6951C_PROTOCOL_FRAME_SIZE           (AC6951C_FRAME_CMD_BUFFER_SIZE + AC6951C_MIN_FRMAE_SIZE)
#define AC6951C_PROTOCOL_ACK_TIMEOUT          200         /* unit: ms */
#define AC6951C_PROTOCOL_PBAP_ACK_TIMEOUT     10000       /* unit: ms */
#define AC6951C_MAX_DAC_RANGE                 32

#define HCCAST_HID_DESC_KBD_MOUSE       (1)
#define HCCAST_HID_DESC_GROUP           (2)

#define HIDALGO_LIBRARY "/usr/lib/libhidalgo.so"

typedef enum {
    CMD_ACK_OK = 0x00,
    CMD_ACK_ERROR = 0x01,
    CMD_SET_BT_RF_ON = 0x02,
    CMD_SET_BT_RF_OFF = 0x03,
    CMD_SET_BT_APP_TASK = 0x04,
    CMD_SET_BT_RESET = 0x05,
    CMD_REPORT_BT_CONNECT = 0x06,

    CMD_SET_BT_RFCOM_CONN_MODE = 0x08,

    // GPIO
    CMD_SET_BT_PIN_FUNCTION = 0x30,
    CMD_SET_BT_GPO_POL = 0x31,
    CMD_REPORT_BT_GPI_STAT = 0x32,
    CMD_SET_BT_PWM_PARAM = 0x33,
    CMD_REPORT_BT_ADC_VOLTAGE = 0x35,

    CMD_REPORT_EBIKE_SIF = 0x50,
    CMD_REPORT_EBIKE_LED_STATUS = 0x51,

    CMD_GET_BT_VERSION = 0xa4,
    CMD_REPORT_BT_VERSION = 0xa5,

    CMD_SET_HID_DESCRIPTOR = 0xb0,
    CMD_SET_HID_MESSAGE = 0xb1,
    CMD_SET_HID_DEVICE_NAME = 0xb2,
    CMD_GET_HID_DEVICE_NAME = 0xb3,
    CMD_REPORT_HID_DEVICE_NAME = 0xb4,
    CMD_SET_HID_RADIO_FREQ_START = 0xb5,
    CMD_SET_HID_RADIO_FREQ_STOP = 0xb6,
    CMD_GET_HID_DEVICE_STATUS = 0xb7,
    CMD_REPORT_HID_DEVICE_STATUS = 0xb8,
    CMD_GET_HID_FW_VERSION = 0xb9,
    CMD_REPORT_HID_FW_VERSION = 0xba,
    CMD_SET_HID_FACTORY_SETTING = 0xbb,
    CMD_SET_HID_DELETE_DEVICE = 0xbc,
    CMD_GET_HID_BATTERY_LEVEL = 0xbd,
    CMD_REPORT_HID_BATTERY_LEVEL = 0xbe,
    CMD_SET_HID_DEVICE_DISCONNECT = 0xbf,

    CMD_REPORT_SPP_CONNECT = 0xc0,
    CMD_SET_SPP_TX_DATA = 0xc1,
    CMD_REPORT_SPP_RX_DATA = 0xc2,
    CMD_SET_BT_LOCAL_NAME = 0xc3,
    CMD_GET_BT_LOCAL_NAME = 0xc4,
    CMD_REPORT_BT_LOCAL_NAME = 0xc5,
    CMD_GET_HOST_NAME = 0xc6,
    CMD_REPORT_HOST_NAME = 0xc7,
    CMD_GET_BT_MAC_ADDR = 0xc8,
    CMD_REPORT_BT_MAC_ADDR = 0xc9,
    CMD_GET_HOST_MAC = 0xca,
    CMD_REPORT_HOST_MAC = 0xcb,
    CMD_SET_DEVICE_DISCONNECT = 0xcc,

    CMD_SET_DEVICE_DELETE = 0xce,
    CMD_REPORT_SPP_DISCONNECT = 0xcf,

    CMD_GET_DEVICE_STATUS = 0xd0,
    CMD_REPORT_DEVICE_STATUS = 0xd1,
    CMD_SET_BT_DAC = 0xd2,
    CMD_GET_BT_DAC = 0xd3,
    CMD_REPORT_BT_DAC = 0xd4,
    CMD_SET_DEVICE_RECONNECT = 0xd5,

    CMD_GET_BT_PBAP = 0xd6,
    CMD_REPORT_BT_PBAP_NAME = 0xd7,

    CMD_GET_BT_PBAP_PART = 0xd8,
    CMD_REPORT_BT_PBAP_PART = 0xd9,

    CMD_GET_BT_CALL_STATUS = 0xda,
    CMD_REPORT_BT_CALL_STATUS = 0xdb,
    CMD_SET_BT_CALL_BACK = 0xdc,
    CMD_SET_BT_CALL_STATUS = 0xdd,
    CMD_GET_BT_CALL_PHONE_NUMBER = 0xde,
    CMD_REPORT_BT_CALL_PHONE_NUMBER = 0xdf,

    CMD_SET_BT_MUSIC_TRACK_DETIALS = 0xe0,
    CMD_REPORT_BT_MUSIC_TRACK_DETAILS = 0xe1,

    CMD_SET_BT_MUSIC = 0xe2,
    CMD_SET_BT_FMTX_ON = 0xe3,
    CMD_SET_BT_FMTX_POWER = 0xe4,
    CMD_SET_BT_FMTX_FREQUENCY = 0xe5,

    CMD_SET_BT_FMRX_ON = 0xe6,
    CMD_SET_BT_FMRX_SEARCH = 0xe7,
    CMD_SET_BT_FMRX_SEARCH_RANGE = 0xe8,
    CMD_REPORT_BT_FMRX_PLAYING_FREQUENCY = 0xe9,

    CMD_SET_BT_FMRX_DAC_OUTPUT_LR = 0xea,
    CMD_SET_BT_FMRX_SEARCH_POWER = 0xeb,
    CMD_SET_BT_FMRX_DAC_EQ = 0xec,

    CMD_SET_BT_DTMF_SEND = 0xed,

    CMD_GET_HOST_DATE_TIME = 0xee,
    CMD_REPORT_HOST_DATE_TIME = 0xef,

    CMD_GET_BT_A2DP_PLAYING_STATUS = 0xf0,
    CMD_REPORT_BT_A2DP_PLAYING_STATUS = 0xf1,

    CMD_GET_BT_MUSIC_PLAYING_TIME = 0xf2,
    CMD_REPORT_BT_MUSIC_PLAYING_TIME = 0xf3,

    CMD_SET_BT_CALLING_SCO_STATUS = 0xf4,
    CMD_GET_BT_CALLING_SCO_STATUS = 0xf5,
    CMD_REPORT_BT_CALLING_SCO_STATUS = 0xf6,

    CMD_SET_BT_CONN_PINCODE = 0xf7,
    CMD_GET_BT_CONN_PINCODE = 0xf8,
    CMD_REPORT_BT_CONN_PINCODE = 0xf9,
} hudi_bluetooth_ac6951c_cmd_id_e;

typedef enum {
    PBAP_IDX_NO = 0,
    PBAP_IDX_TYPE = 1,
    PBAP_IDX_NAME_LEN = 2,
    PBAP_IDX_NAME_START = 3,
} hudi_bluetooth_ac6951c_pbap_data_idx_e;

#define PBAP_IDX_PHONE_NUM_LEN(name_len) (PBAP_IDX_NAME_START + name_len)
#define PBAP_IDX_PHONE_NUM_START(name_len) (PBAP_IDX_PHONE_NUM_LEN(name_len) + sizeof(uint8_t))
#define PBAP_IDX_DATE_LEN(name_len, phone_len) (PBAP_IDX_PHONE_NUM_START(name_len) + phone_len)
#define PBAP_IDX_DATE_START(name_len, phone_len) (PBAP_IDX_DATE_LEN(name_len, phone_len)+sizeof(uint8_t))

typedef enum {
    MUSIC_DETIALS_IDX_LYRIC_LEN = 0,
    MUSIC_DETIALS_IDX_LYRIC_START = 1,
} hudi_bluetooth_ac6951c_music_details_data_idx_e;

#define MUSIC_DETIALS_IDX_NAME_LEN(lyric_len) (MUSIC_DETIALS_IDX_LYRIC_START + lyric_len)
#define MUSIC_DETIALS_IDX_NAME_START(lyric_len) (MUSIC_DETIALS_IDX_NAME_LEN(lyric_len) + sizeof(uint8_t))
#define MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len) (MUSIC_DETIALS_IDX_NAME_START(lyric_len) + name_len)
#define MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len) (MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len) + sizeof(uint8_t))
#define MUSIC_DETIALS_IDX_DURATION(lyric_len, name_len, album_len) (MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len)+album_len)

typedef enum {
    AC6951C_APP_TASK_DUMMY = 0,
    AC6951C_APP_TASK_IIS = 1,
    AC6951C_APP_TASK_BT = 2,
    AC6951C_APP_TASK_FMRX = 3,
    AC6951C_APP_TASK_SPDIF = 4,
} hudi_bluetooth_ac6951c_app_task_e;

typedef enum {
    AC6951C_CALL_ANSWER = 1,
    AC6951C_CALL_REJECT = 2,
} hudi_bluetooth_ac6951c_answer_status_e;

typedef enum {
    AC6951C_CALL_STATUS_IDLE = 1,
    AC6951C_CALL_STATUS_CALL_IN = 2,
    AC6951C_CALL_STATUS_CALL_OUT = 3,
    AC6951C_CALL_STATUS_IN_CALL = 4,
} hudi_bluetooth_ac6951c_call_status_e;

typedef enum {
    AC6951C_MUSIC_CTRL_PLAY_PREV = 1,
    AC6951C_MUSIC_CTRL_PLAY_NEXT = 2,
    AC6951C_MUSIC_CTRL_PLAY = 3,
    AC6951C_MUSIC_CTRL_PAUSE = 4,
    AC6951C_MUSIC_CTRL_VOL_UP = 5,
    AC6951C_MUSIC_CTRL_VOL_DOWN = 6,
} hudi_bluetooth_ac6951c_music_ctrl_e;

typedef enum {
    AC6951C_FMRX_DAC_OUTPUT_MONO = 0, // 单声道
    AC6951C_FMRX_DAC_OUTPUT_DUAL = 1, // 双声道
} hudi_bluetooth_ac6951c_fmrx_dac_output_way_e;

typedef enum {
    AC6951C_FMRX_DAC_EQ_CLASSICAL = 1,  // 古典
    AC6951C_FMRX_DAC_EQ_POP       = 2,  // 流行
    AC6951C_FMRX_DAC_EQ_ROCK      = 3,  // 摇滚
    AC6951C_FMRX_DAC_EQ_JAZZ      = 4,  // 爵士
    AC6951C_FMRX_DAC_EQ_KNOCK     = 5,  // 敲打
} hudi_bluetooth_ac6951c_fmrx_dac_eq_mode_e;

typedef enum {
    AC6951C_PBAP_ITEM_TYPE_NAME = 0,
    AC6951C_PBAP_ITEM_TYPE_DIAL = 1,
    AC6951C_PBAP_ITEM_TYPE_ANSWERED = 2,
    AC6951C_PBAP_ITEM_TYPE_MISSED = 3,
    AC6951C_BPAP_ITEM_END = 255,
} hudi_bluetooth_ac6951c_pbap_item_type_e;

typedef enum {
    AC6951C_A2DP_STATUS_INITING    = 0x2A,  //! @brief 正在初始化
    AC6951C_A2DP_STATUS_WAITING    = 0x2B,  //! @brief 等待连接
    AC6951C_A2DP_STATUS_RECONN     = 0x2C,  //! @brief 正在回连
    AC6951C_A2DP_STATUS_IDLE       = 0x2D,  //! @brief 已连接、没有电话和音乐活动
    AC6951C_A2DP_STATUS_IN_CALL    = 0x2E,  //! @brief 正在播放电话
    AC6951C_A2DP_STATUS_STREAMING  = 0x2F,  //! @brief 正在播放音乐
} hudi_bluetooth_ac6951c_a2dp_playing_status_e;

typedef enum {
    AC6951C_CALLING_SCO_STATUS_DISCONNECTED = 0,
    AC6951C_CALLING_SCO_STATUS_CONNECTED,
} hudi_bluetooth_ac6951c_calling_sco_status_e;

typedef enum {
    AC6951C_RFCOM_CONNECT_MODE_BLUETOOTH = 0,
    AC6951C_RFCOM_CONNECT_MODE_CARPLAY,
    AC6951C_RFCOM_CONNECT_MODE_ANDROID_AUTO,
    AC6951C_RFCOM_CONNECT_MODE_CARLIFE,	//开启主动连接carlife(手机连接前调用)
    AC6951C_RFCOM_CONNECT_MODE_HICAR,
    AC6951C_RFCOM_CONNECT_MODE_CARLINK,
} hudi_bluetooth_ac6951c_rfcom_connect_mode_e;

typedef struct __attribute__((packed)) {
    uint16_t year;  // 4位年份，如2026
    uint8_t month;  // 1-12
    uint8_t day;   // 1-31
    uint8_t hour;   // 0-23
    uint8_t minute;  // 0-59
    uint8_t second;  // 0-59
} hudi_bluetooth_ac6951c_date_time_t;

typedef struct __attribute__((packed)) {
    uint16_t total_time;
    uint16_t current_time;
} hudi_bluetooth_ac6951c_music_playing_time_t;

typedef struct {
    int voltage_min;
    int voltage_max;
    int keycode;
} ac6951c_adckey_map_t;
typedef struct {
    int pinpad_lineout_det;
    int pinset_lineout_det;

    int pinpad_lcd_backlight;
    int pinset_lcd_backlight;

    int wifien_gpios;
    int wifien_gpios_value;

    int mute_gpios;
    int mute_gpios_value;
    /* DTS 可选 baudrate；0 表示使用 m_ac6951c_module_inst 默认（与模块固件一致，常见 115200） */
    int uart_baudrate;
    int adckey_num;
    ac6951c_adckey_map_t adckey_array[BLUETOOTH_ADCKEY_MAX_NUM];
    int adckey2_num;
    ac6951c_adckey_map_t adckey2_array[BLUETOOTH_ADCKEY_MAX_NUM];
} ac6951c_dts_resource_t;

static ac6951c_dts_resource_t m_ac6951c_dts_res = {0};

#ifdef __HCRTOS__

#include <kernel/completion.h>
#include <kernel/lib/fdt_api.h>

static int _hudi_bluetooth_ac6951c_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int np = fdt_node_probe_by_path("/hcrtos/bluetooth");
    if (np < 0)
    {
        return ret;
    }
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 0, (u32 *)&m_ac6951c_dts_res.pinpad_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 1, (u32 *)&m_ac6951c_dts_res.pinset_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 0, (u32 *)&m_ac6951c_dts_res.pinpad_lcd_backlight);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 1, (u32 *)&m_ac6951c_dts_res.pinset_lcd_backlight);
    fdt_get_property_u_32_index(np, "wifien-gpios", 0, (u32 *)&m_ac6951c_dts_res.wifien_gpios);
    fdt_get_property_u_32_index(np, "wifien-gpios", 1, (u32 *)&m_ac6951c_dts_res.wifien_gpios_value);
    fdt_get_property_u_32_index(np, "mute-gpios", 0, (u32 *)&m_ac6951c_dts_res.mute_gpios);
    fdt_get_property_u_32_index(np, "mute-gpios", 1, (u32 *)&m_ac6951c_dts_res.mute_gpios_value);

    m_ac6951c_dts_res.uart_baudrate = 0;
    {
        u32 br = 0;
        if (fdt_get_property_u_32_index(np, "baudrate", 0, &br) == 0 && br >= 9600u)
            m_ac6951c_dts_res.uart_baudrate = (int)br;
    }
    {
        u32 an = 0;
        if (fdt_get_property_u_32_index(np, "adckey-num", 0, &an) == 0)
            m_ac6951c_dts_res.adckey_num = (int)an;
        else
            m_ac6951c_dts_res.adckey_num = 0;
        if (m_ac6951c_dts_res.adckey_num > BLUETOOTH_ADCKEY_MAX_NUM)
            m_ac6951c_dts_res.adckey_num = BLUETOOTH_ADCKEY_MAX_NUM;
        if (m_ac6951c_dts_res.adckey_num > 0)
            fdt_get_property_u_32_array(np, "adckey-map", (u32 *)m_ac6951c_dts_res.adckey_array,
                                        m_ac6951c_dts_res.adckey_num * 3);
    }
    {
        u32 a2 = 0;
        if (fdt_get_property_u_32_index(np, "adckey2-num", 0, &a2) == 0)
            m_ac6951c_dts_res.adckey2_num = (int)a2;
        else
            m_ac6951c_dts_res.adckey2_num = 0;
        if (m_ac6951c_dts_res.adckey2_num > BLUETOOTH_ADCKEY_MAX_NUM)
            m_ac6951c_dts_res.adckey2_num = BLUETOOTH_ADCKEY_MAX_NUM;
        if (m_ac6951c_dts_res.adckey2_num > 0)
            fdt_get_property_u_32_array(np, "adckey2-map", (u32 *)m_ac6951c_dts_res.adckey2_array,
                                        m_ac6951c_dts_res.adckey2_num * 3);
    }
    inst->dts_res.priv = &m_ac6951c_dts_res;

    return 0;
}

int __attribute__((weak)) hccast_hid_desc_get(int type, char **data, int *len)
{
    printf("[weak] %s\n", __func__);
    return -1;
}

#else

#include <dlfcn.h>

static int _hudi_bluetooth_dts_uint32_get(const char *path)
{
    int fd = open(path, O_RDONLY);
    int value = -1;
    if (fd >= 0)
    {
        uint8_t buf[4];
        if (read(fd, buf, 4) != 4)
        {
            close(fd);
            return value;
        }
        close(fd);
        value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
    }
    return value;
}

static int _hudi_bluetooth_dts_uint32_get_by_index(const char *path, int index)
{
    int fd = open(path, O_RDONLY);
    int value = -1;
    if (fd >= 0)
    {
        lseek(fd, 4 * index, SEEK_SET);
        uint8_t buf[4];
        if (read(fd, buf, 4) != 4)
        {
            close(fd);
            return value;
        }
        close(fd);
        value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
    }
    return value;

}

static int _hudi_bluetooth_ac6951c_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    m_ac6951c_dts_res.pinpad_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 0);
    m_ac6951c_dts_res.pinset_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 1);
    m_ac6951c_dts_res.pinpad_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 0);
    m_ac6951c_dts_res.pinset_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 1);
    m_ac6951c_dts_res.wifien_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 0);
    m_ac6951c_dts_res.wifien_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 1);
    m_ac6951c_dts_res.mute_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 0);
    m_ac6951c_dts_res.mute_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 1);

    m_ac6951c_dts_res.uart_baudrate = 0;
    {
        int br = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "baudrate");
        if (br >= 9600)
            m_ac6951c_dts_res.uart_baudrate = br;
    }

    m_ac6951c_dts_res.adckey_num = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "adckey-num");
    if (m_ac6951c_dts_res.adckey_num > BLUETOOTH_ADCKEY_MAX_NUM)
        m_ac6951c_dts_res.adckey_num = BLUETOOTH_ADCKEY_MAX_NUM;
    if (m_ac6951c_dts_res.adckey_num > 0) {
        int i;
        for (i = 0; i < m_ac6951c_dts_res.adckey_num; i++) {
            m_ac6951c_dts_res.adckey_array[i].voltage_min =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3);
            m_ac6951c_dts_res.adckey_array[i].voltage_max =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3 + 1);
            m_ac6951c_dts_res.adckey_array[i].keycode =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3 + 2);
        }
    }
    m_ac6951c_dts_res.adckey2_num = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "adckey2-num");
    if (m_ac6951c_dts_res.adckey2_num > BLUETOOTH_ADCKEY_MAX_NUM)
        m_ac6951c_dts_res.adckey2_num = BLUETOOTH_ADCKEY_MAX_NUM;
    if (m_ac6951c_dts_res.adckey2_num > 0) {
        int j;
        for (j = 0; j < m_ac6951c_dts_res.adckey2_num; j++) {
            m_ac6951c_dts_res.adckey2_array[j].voltage_min =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3);
            m_ac6951c_dts_res.adckey2_array[j].voltage_max =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3 + 1);
            m_ac6951c_dts_res.adckey2_array[j].keycode =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3 + 2);
        }
    }
    inst->dts_res.priv = &m_ac6951c_dts_res;

    return 0;
}

#endif
static int ac6951c_adckey_lookup_mv(const ac6951c_adckey_map_t *arr, int n, uint16_t mv)
{
    int i;
    if (!arr || n <= 0)
        return -1;
    for (i = 0; i < n; i++) {
        if (mv >= (uint16_t)arr[i].voltage_min && mv <= (uint16_t)arr[i].voltage_max)
            return arr[i].keycode;
    }
    return -1;
}
static void ac6951c_adc_voltage_fill_dts_map(hudi_bluetooth_adc_voltage_t *adc_voltage)
{
    int r = -1;
    uint8_t pin = adc_voltage->adc_pin;
    uint16_t mv = adc_voltage->voltage_mv;
    adc_voltage->dts_map_code = 0;
    if (mv > 900)
        return;
    if ((pin == 0x25 || pin == 0x14) && m_ac6951c_dts_res.adckey_num > 0)
        r = ac6951c_adckey_lookup_mv(m_ac6951c_dts_res.adckey_array, m_ac6951c_dts_res.adckey_num, mv);
    else if ((pin == 0x16 || pin == 22) && m_ac6951c_dts_res.adckey2_num > 0)
        r = ac6951c_adckey_lookup_mv(m_ac6951c_dts_res.adckey2_array, m_ac6951c_dts_res.adckey2_num, mv);
    if (r > 0 && r <= 65535)
        adc_voltage->dts_map_code = (uint16_t)r;
}

typedef int (*hccast_api_hid_desc_get)(int type, char **data, int *len);
static hccast_api_hid_desc_get g_hid_desc_get = NULL;

static inline hudi_bluetooth_date_time_t ac6951c_date_time_to_date_time(const hudi_bluetooth_ac6951c_date_time_t* from)
{
    hudi_bluetooth_date_time_t d = { 0 };
    d.year = from->year;
    d.month = from->month;
    d.day = from->day;
    d.hour = from->hour;
    d.minute = from->minute;
    d.second = from->second;

    return d;
}

static inline hudi_bluetooth_music_playing_time_t ac6951c_music_playing_time_to_music_playing_time(const hudi_bluetooth_ac6951c_music_playing_time_t* from) {
    hudi_bluetooth_music_playing_time_t t = { 0 };
    t.total_time = from->total_time;
    t.current_time = from->current_time;
    return t;
}

static inline int map_calling_sco_status(hudi_bluetooth_ac6951c_calling_sco_status_e s)
{
    switch (s)
    {
    default:
        return -1;
        break;
    case AC6951C_CALLING_SCO_STATUS_DISCONNECTED:
        return HUDI_BLUETOOTH_CALLING_SCO_STATUS_DISCONNECTED;
        break;
    case AC6951C_CALLING_SCO_STATUS_CONNECTED:
        return HUDI_BLUETOOTH_CALLING_SCO_STATUS_CONNECTED;
        break;
    }

    return -1;
}

static inline int map_pbap_type(hudi_bluetooth_ac6951c_pbap_item_type_e t)
{
    switch (t) {
    default:
        return -1;
        break;
    case AC6951C_PBAP_ITEM_TYPE_NAME:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME;
        break;
    case AC6951C_PBAP_ITEM_TYPE_DIAL:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_DIAL;
        break;
    case AC6951C_PBAP_ITEM_TYPE_ANSWERED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_ANSWERED;
        break;
    case AC6951C_PBAP_ITEM_TYPE_MISSED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_MISSED;
        break;
    }

    return -1;
}

static inline int map_call_status(hudi_bluetooth_ac6951c_call_status_e task) {
    switch (task) {
    case AC6951C_CALL_STATUS_IDLE:
        return HUDI_BLUETOOTH_CALL_STATUS_IDLE;
        break;
    case AC6951C_CALL_STATUS_CALL_IN:
        return HUDI_BLUETOOTH_CALL_STATUS_CALL_IN;
        break;
    case AC6951C_CALL_STATUS_CALL_OUT:
        return HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT;
        break;
    case AC6951C_CALL_STATUS_IN_CALL:
        return HUDI_BLUETOOTH_CALL_STATUS_IN_CALL;
        break;
    default:
        return -1;
        break;
    }

    return -1;
}

static inline int map_music_ctrl(hudi_bluetooth_music_ctrl_e ctrl) {
    switch (ctrl) {
    default:
        return -1;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_PREV:
        return AC6951C_MUSIC_CTRL_PLAY_PREV;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_NEXT:
        return AC6951C_MUSIC_CTRL_PLAY_NEXT;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY:
        return AC6951C_MUSIC_CTRL_PLAY;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PAUSE:
        return AC6951C_MUSIC_CTRL_PAUSE;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_UP:
        return AC6951C_MUSIC_CTRL_VOL_UP;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_DOWN:
        return AC6951C_MUSIC_CTRL_VOL_DOWN;
        break;
    }
    return -1;
}

static inline int map_fmrx_dac_output_lr(hudi_bluetooth_fmrx_dac_output_way_e output) {
    switch (output) {
    default:
        return -1;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_OUTPUT_MONO:
        return AC6951C_FMRX_DAC_OUTPUT_MONO;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_OUTPUT_DUAL:
        return AC6951C_FMRX_DAC_OUTPUT_DUAL;
        break;
    }

    return -1;
}

static int map_fmrx_dac_eq_mode(hudi_bluetooth_fmrx_dac_eq_mode_e mode) {
    switch (mode) {
    default:
        return -1;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_CLASSICAL:
        return AC6951C_FMRX_DAC_EQ_CLASSICAL;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_POP:
        return AC6951C_FMRX_DAC_EQ_POP;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_ROCK:
        return AC6951C_FMRX_DAC_EQ_ROCK;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_JAZZ:
        return AC6951C_FMRX_DAC_EQ_JAZZ;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_KNOCK:
        return AC6951C_FMRX_DAC_EQ_KNOCK;
        break;
    }

    return -1;
}

static inline int map_a2dp_status(hudi_bluetooth_ac6951c_a2dp_playing_status_e t)
{
    switch (t) {
    default:
        return -1;
        break;
    case AC6951C_A2DP_STATUS_INITING:
        return HUDI_BLUETOOTH_A2DP_STATUS_INITING;
        break;
    case AC6951C_A2DP_STATUS_WAITING:
        return HUDI_BLUETOOTH_A2DP_STATUS_WAITING;
        break;
    case AC6951C_A2DP_STATUS_RECONN:
        return HUDI_BLUETOOTH_A2DP_STATUS_RECONN;
        break;
    case AC6951C_A2DP_STATUS_IDLE:
        return HUDI_BLUETOOTH_A2DP_STATUS_IDLE;
        break;
    case AC6951C_A2DP_STATUS_IN_CALL:
        return HUDI_BLUETOOTH_A2DP_STATUS_IN_CALL;
        break;
    case AC6951C_A2DP_STATUS_STREAMING:
        return HUDI_BLUETOOTH_A2DP_STATUS_STREAMING;
        break;
    }

    return -1;
}

#if 0
typedef struct
{
    unsigned short  frame_head;
    unsigned short  frame_len;
    unsigned char   frame_id;
    unsigned char   cmd_id;
    unsigned short  cmd_len;
    unsigned char   cmd_value[AC6951C_FRAME_CMD_BUFFER_SIZE];
    unsigned short  checksum;
} hudi_bluetooth_ac6951c_frame_t;
#endif

static pthread_mutex_t g_output_pbap_mutex = PTHREAD_MUTEX_INITIALIZER;

static atomic_bool g_pbap_end = false;

static void output_pbap_lock(void)
{
    int r = pthread_mutex_lock(&g_output_pbap_mutex);
    (void)r;
    assert(r == 0);
}

static void output_pbap_unlock(void)
{
    int r = pthread_mutex_unlock(&g_output_pbap_mutex);
    (void)r;
    assert(r == 0);
}

typedef struct
{
    uint16_t frame_head;
    uint16_t frame_len;
    uint8_t frame_id;
    uint8_t cmd_id;
    uint16_t cmd_len;
    uint8_t cmd_value[AC6951C_FRAME_CMD_BUFFER_SIZE];
    uint16_t checksum;
} hudi_bluetooth_ac6951c_frame_t;

static hudi_bluetooth_ac6951c_frame_t g_ac6951c_tx_frame;
static char g_ac6951c_tx_buf[AC6951C_PROTOCOL_FRAME_SIZE];

static void _hudi_bluetooth_ac6951c_checksum_calc(hudi_bluetooth_ac6951c_frame_t *frame)
{
    uint16_t sum = 0;
    uint16_t data_len = 0;

    if (frame == NULL)return;
    sum += (frame->frame_head & 0x00ff);
    sum += (frame->frame_head >> 8);
    sum += (frame->frame_len & 0x00ff);
    sum += (frame->frame_len >> 8);
    sum += frame->frame_id;
    sum += frame->cmd_id;
    sum += frame->cmd_len & 0x00ff;
    sum += frame->cmd_len >> 8;

    for (int i = 0; i < frame->cmd_len; i++)
    {
        sum += frame->cmd_value[i];
    }
    frame->checksum = sum;
}

static int _hudi_bluetooth_ac6951c_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ac6951c_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ac6951c_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < AC6951C_MIN_FRMAE_SIZE)
    {
        ret = offset[1] == 0x69 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;
        return ret;
    }

    frame.frame_head = *offset++;
    if (frame.frame_head != 0xac)
    {
        ret = HUDI_BLUETOOTH_FRAME_INVALID;
        return ret;
    }

    frame.frame_head <<= 8;
    frame.frame_head |= (*offset++);

    if (frame.frame_head != 0xac69)
    {
        ret = HUDI_BLUETOOTH_FRAME_INVALID;
        return ret;
    }

    frame.frame_len = *offset++;
    temp = *offset++;
    frame.frame_len |= (temp << 8);

    if (frame.frame_len < AC6951C_MIN_FRMAE_SIZE || frame.frame_len > AC6951C_PROTOCOL_FRAME_SIZE)
    {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }

    if (frame.frame_len > len)
    {
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    }

    frame.frame_id = *offset++;
    frame.cmd_id = *offset++;

    frame.cmd_len = *offset++;
    temp = *offset++;
    frame.cmd_len |= (temp << 8);

    if(frame.cmd_len > (frame.frame_len - AC6951C_MIN_FRMAE_SIZE)) {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }
    memcpy(frame.cmd_value, offset, frame.cmd_len);
    offset += frame.cmd_len;
    _hudi_bluetooth_ac6951c_checksum_calc(&frame);
    temp = 0;
    temp1 = (*offset++) & 0x00ff;
    temp = (*offset++) & 0x00ff;
    temp <<= 8;
    temp += temp1;
    if (frame.checksum == temp)
    {
        ret = HUDI_BLUETOOTH_FRAME_OK;
    }
    else
    {
        ret = HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR;
    }
    return ret;
}

static int _hudi_bluetooth_ac6951c_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ac6951c_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ac6951c_frame_fmt_package(char *buf, int len, hudi_bluetooth_ac6951c_frame_t *frame)
{
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;
    if (frame == NULL || buf == NULL || len <= 0)
        return -1;
    frame->frame_head = *offset++;
    frame->frame_head <<= 8;
    frame->frame_head += (*offset++);
    if (frame->frame_head != 0xac69)
    {
        return -1;
    }

    frame->frame_len = *offset++;
    temp = *offset++;
    frame->frame_len |= (temp << 8);

    frame->frame_id = *offset++;
    frame->cmd_id = *offset++;

    frame->cmd_len = *offset++;
    temp = *offset++;
    frame->cmd_len |= (temp << 8);

#if 0
    if (frame->cmd_len + 9 >= UART_RX_BUFFER_SIZE || frame->cmd_len >= PROTO_FRAME_CMD_SIZE)
    {
        return -1;
    }
#endif

    memcpy(frame->cmd_value, offset, frame->cmd_len);
    offset += frame->cmd_len;
    _hudi_bluetooth_ac6951c_checksum_calc(frame);
    temp = 0;
    temp1 = (*offset++) & 0x00ff;
    temp = (*offset++) & 0x00ff;
    temp <<= 8;
    temp += temp1;
    if (frame->checksum == temp) {
        return 0;
    } else {
        return HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR;
    }
}

static void _hudi_bluetooth_ac6951c_extio_preproc(hudi_handle handle, hudi_bluetooth_ac6951c_frame_t* frame)
{
    // TODO;
    hudi_bluetooth_status_e status = 0;
    int pinpad = frame->cmd_value[0];
    int value = frame->cmd_value[1];
    if (pinpad == m_ac6951c_dts_res.pinpad_lineout_det) 
    {
        hudi_bluetooth_status_get(handle, &status);
        if (status == HUDI_BLUETOOTH_STATUS_CONNECTED) 
            return;

        int mute_prop = 1;
        /* mute polarity. mute enable is hight level */
        /* When btModule Lineout inserted, Pinpad io will pull down  */
        if (!value) {
            /* mute loudspeaker. earphone sound output */ 
            hudi_bluetooth_extio_output(handle, m_ac6951c_dts_res.mute_gpios, mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout insert. LoudSpeaker mute\n");
        } else {
            hudi_bluetooth_extio_output(handle, m_ac6951c_dts_res.mute_gpios, !mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout pull out. LoudSpeaker unmute\n");
        }
    }
}

typedef struct {
    uint8_t device_no; // 设备编码 ##
    uint16_t seq_code; // SEQ_CODE 流水号，每一包数据会进行递增 ##

    int8_t P;                // P 档(东莞台铃专用位) 	1:挂P挡，UI挡位显示P ##
    int8_t ride_mode;        // 骑行模式，0:无  1：自动  2：超车  3  运动  4 舒适 5 节能
    int8_t side_bracket;     // 侧撑指示
    int8_t pass_protectiont; // 密码设防
    int8_t speed_limiting;   // 限速中
    int8_t is_charging;      // 充电中
    int8_t overspeed;        // 超速报警

    int8_t motor_phase_loss;        // 电机缺相 ##
    int8_t boost;                   // 助力 ##
    int8_t cruise;                  // 巡航 ##
    int8_t undervoltage_protection; // 欠压保护 ##
    int8_t controller_failure;      // 控制器故障 ##
    int8_t handle_failure;          // 转把故障 ##
    int8_t hall_fault;              // 霍尔故障 ##
    int8_t push_cart_sign_6km;      // 6KM 推行推车标志
    int8_t frequency_conversion;    // 变频动力

    int8_t anti_flying_vehicle_protection; // 防飞车保护
    int8_t move_charging;                  // 滑行充电 ##
    int8_t controller_protection;          // 控制器保护
    int8_t brake;                          // 刹车 ##
    int8_t motor_working;                  // 电机运行中(1 运行，0 停止) pwm有无输出 ##
    int8_t speed_gear;                     // 速度档位(一般情况下为1-3，三个挡位) ##

    int8_t speed_limit;                     // 限速
    int8_t electronic_brake;                // 电子刹车
    int8_t reverse_sitter;                  // 倒车 R挡 ##
    int8_t locked_rotor_protection;         // 堵转保护
    int8_t overcurrent_protection;          // 过流保护
    int8_t enable_ekk_standby_power_supply; // 启用EKK 备用电源
    int8_t speed_protocol;                  // 速度协议指示
    int8_t enable_push_to_talk;             // 启用一键通
    int8_t current_mark_70;                 // 70%电流标志
    int8_t cloud_powered;                   // 云动力模式(速度提升)

    // 运行电流: 控制器发送对应实际电流值，单位1A
    // 如25A，控制器发送0x19
    // 如-1A， 控制器发送0xFF
    int8_t electric_current; // ##

    uint32_t speed_V; // 实际速度 xx(km/h) ##

    // 锂电模式: BMS SOC 数据仪表根据控制器发送数值显示0~100
    // 铅酸模式: 仪表自行计算电量百分比，怎么计算？
    int8_t battery_percent;  // 电池电量百分比 ##
    int8_t battery_type;     // 电池类型：锂电模式=1，铅酸模式=0 ##
    int8_t electric_percent; // 电流百分比

    // 以下哪个置1代表 目前用的多少v电瓶
    int8_t V36;  // D0 36V ##
    int8_t V48;  // D1 48V ##
    int8_t V60;  // D2 60V ##
    int8_t V64;  // D3 64V ##
    int8_t V72;  // D4 72V ##
    int8_t V80;  // D5 80V ##
    int8_t V84;  // D6 84V ##
    int8_t V96;  // D7 96V ##
    int8_t V108; //  108V

    int8_t time_minute;     // 时间：分钟。精度为1
    int8_t time_minute_has; // 是否有时间
    int8_t time_hour;       // 时间：小时。精度为1
    int8_t time_hour_has;   // 是否有时间

    uint32_t circumscribed_hall; //  外接霍尔
    int8_t sif_left_turn;        // 左转向(一些车厂SIF协议没有该数据，以io口读取为准)
    int8_t sif_right_turn;       // 右转向(一些车厂SIF协议没有该数据，以io口读取为准)
    int8_t mode;                 // 行车模式

    int8_t brake_failure; // 刹车故障（仅艾利特防盗器接收）
    int8_t hibernate;     // 仪表休眠（断电黑屏） 置1黑屏，置0正常工作
    
    // 双显SOC指示位：  0：SOC1    1：SOC2
    // 双电版本时：
    // 该位为 0 时，锂电 SOC 数据表示第一组电池数据
    // 该位为 1 时，锂电 SOC 数据表示第二组电池数据
    // 电控交替发送两组 SOC 数据给仪表，间隔200ms
    // 单电版本时：
    // 始终发送 0
    int8_t double_battery;

    int8_t tire_pressure;     // 胎压 1 ： 胎压不足 0： 胎压正常
    int8_t cushion;           // 坐垫 ，3 备用 ，2 坐垫开关断开，1 坐垫开关闭合，0 无坐垫功能
    int8_t battery_over_vol;  // 电池过压
    int8_t battery_over_cur;  // 电池过流
    int8_t battery_over_temp; // 电池过温
    int8_t battery_vol_type;  // 电压采集类型 1：仪表从一线通获取 0：仪表从ADC自己采集
    float battery_vol;        // 电池电压

    double cur_mileage;     //本次里程
    double total_mileage;   //总里程
} TSIFFrame;

typedef struct {
    uint8_t left_turn_Signal;  //左转灯 ui显示的时候需要进行闪烁显示
    uint8_t right_turn_Signal; //右转灯 ui显示的时候需要进行闪烁显示
    uint8_t Headlight;         //大灯 ui显示的时常亮
    uint8_t Position_Light;    //示廓灯 ui显示的时常亮
    uint8_t low_beam;          //近光灯
} EBIKE_LED;

static int _hudi_bluetooth_ac6951c_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int name_len = 0;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ac6951c_frame_t frame = {0};
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_spp_packet_t spp_packet = {0};
    hudi_bluetooth_extio_input_t *input_pinset = &module->input_pinset;
    hudi_bluetooth_adc_voltage_t *adc_voltage = &module->adc_voltage_report;

#if 0
    printf("rx_buf: ");
    for (int i = 0; i < len; i++)
    {
        printf("%2x ", (uint8_t)buf[i]);
    }
    printf("\n");
#endif

    ret = _hudi_bluetooth_ac6951c_proto_framecheck(buf, len);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Protocol frame check error\n");
        return ret;
    }

    ret = _hudi_bluetooth_ac6951c_frame_fmt_package(buf, len, &frame);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Frame format package error\n");
        return ret;
    }

    switch (frame.cmd_id)
    {
        case CMD_ACK_OK :
            if (inst->module->sync_flag)
            {
                module->ret_code = 0;
                _hudi_bluetooth_sem_post();
                hudi_log(HUDI_LL_DEBUG, "CMD ack ok\n");
            }
            break;
        case CMD_ACK_ERROR:
            if (inst->module->sync_flag)
            {
                module->ret_code = frame.cmd_value[0];
                _hudi_bluetooth_sem_post();
                hudi_log(HUDI_LL_DEBUG, "CMD ack error\n");
            }
            break;
        case CMD_REPORT_BT_CONNECT:
        {
            uint8_t r = frame.cmd_value[0];
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE, (void *)(uintptr_t)r, user_data);
            break;
        }

        case CMD_REPORT_SPP_CONNECT:
            spp_packet.data = frame.cmd_value;
            spp_packet.len = frame.cmd_len;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_CONNECTED, (void *)&spp_packet, user_data);
            break;
        case CMD_REPORT_BT_LOCAL_NAME:
            memset(module->device_name, 0, sizeof(module->device_name));
            name_len = frame.cmd_len >= sizeof(module->device_name) ? (sizeof(module->device_name) - 1) : frame.cmd_len;
            memcpy(module->device_name, frame.cmd_value, name_len);
            break;
        case CMD_REPORT_BT_MAC_ADDR:
            memset(module->mac_addr, 0, 6);
            module->mac_addr[0] = frame.cmd_value[5];
            module->mac_addr[1] = frame.cmd_value[4];
            module->mac_addr[2] = frame.cmd_value[3];
            module->mac_addr[3] = frame.cmd_value[2];
            module->mac_addr[4] = frame.cmd_value[1];
            module->mac_addr[5] = frame.cmd_value[0];
            break;
        case CMD_REPORT_SPP_RX_DATA:
            spp_packet.data = frame.cmd_value;
            spp_packet.len = frame.cmd_len;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_RX_PACKET, (void *)&spp_packet, user_data);
            break;
        case CMD_REPORT_HOST_NAME:
            memset(module->host_name, 0, sizeof(module->host_name));
            name_len = frame.cmd_len >= sizeof(module->host_name) ? (sizeof(module->host_name) - 1) : frame.cmd_len;
            memcpy(module->host_name, frame.cmd_value, name_len);
            break;
        case CMD_REPORT_HOST_MAC:
            memset(module->host_mac, 0, sizeof(module->host_mac));
            memcpy(module->host_mac, frame.cmd_value, frame.cmd_len);
            break;
        case CMD_REPORT_SPP_DISCONNECT:
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_DISCONNECT, NULL, user_data);
            break;
        case CMD_REPORT_BT_VERSION :
            memset(module->firmware_ver, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->firmware_ver, frame.cmd_value, frame.cmd_len);
            //_hudi_bluetooth_sem_post();
            break;
        case CMD_REPORT_DEVICE_STATUS:
            module->status = frame.cmd_value[0];
            //_hudi_bluetooth_sem_post();
            break;

        case CMD_REPORT_BT_DAC:
            module->dac = frame.cmd_value[0];
            break;

        case CMD_REPORT_BT_CALL_STATUS:
        {
            int need_notify = frame.cmd_value[0];
            int s = map_call_status(frame.cmd_value[1]);
            if (s == -1)
            {
                hudi_log(HUDI_LL_ERROR, "reporting invalid status: %d\n", frame.cmd_value[1]);
                break;
            }

            module->call_status = s;
            if (need_notify) {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_CALL_STATUS_UPDATE, (void*)(uintptr_t)module->call_status, user_data);
            }
            break;
        }

        case CMD_REPORT_BT_PBAP_NAME:
        case CMD_REPORT_BT_PBAP_PART:
        {
            output_pbap_lock();
            if (inst->module->pbap_list == NULL)
            {
                output_pbap_unlock();
                break;
            }

            uint8_t no = frame.cmd_value[PBAP_IDX_NO];
            int type = frame.cmd_value[PBAP_IDX_TYPE];

            if (type == AC6951C_BPAP_ITEM_END)
            {
                atomic_store(&g_pbap_end, true);
                output_pbap_unlock();
                break;
            }

            type = map_pbap_type(type);

            if (type == -1)
            {
                hudi_log(HUDI_LL_ERROR, "invalid phap item type: %d\n", frame.cmd_value[PBAP_IDX_TYPE]);
                break;
            }

            if (type != HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME && frame.cmd_id == CMD_REPORT_BT_PBAP_NAME)
            {
                output_pbap_unlock();
                break;
            }

            assert(module->pbap_list);

            uint8_t name_len = frame.cmd_value[PBAP_IDX_NAME_LEN];

            const char* name = (const char*)&frame.cmd_value[PBAP_IDX_NAME_START];

            uint8_t phone_num_len = frame.cmd_value[PBAP_IDX_PHONE_NUM_LEN(name_len)];

            const char* phone_num = (const char*)&frame.cmd_value[PBAP_IDX_PHONE_NUM_START(name_len)];

            uint8_t date_len = frame.cmd_value[PBAP_IDX_DATE_LEN(name_len, phone_num_len)];

            const char* date = (const char*)&frame.cmd_value[PBAP_IDX_DATE_START(name_len, phone_num_len)];

            HUDI_BLUETOOTH_PBAP_LIST_PUSH(module->pbap_list, {
                .type = type,
                .name_len = name_len,
                .name = name,
                .phone_num_len = phone_num_len,
                .phone_num = phone_num,
                .date_len = date_len,
                .date = date,
                });
            output_pbap_unlock();
            break;
        }

        case CMD_REPORT_BT_CALL_PHONE_NUMBER:
        {
            if (module->output_phone_number == NULL)
                break;
            size_t len = frame.cmd_len;
            size_t total_size = len + sizeof(char) + sizeof(hudi_bluetooth_phone_number_t);
            const char* number = (const char*)frame.cmd_value;

            hudi_bluetooth_phone_number_t* o = (hudi_bluetooth_phone_number_t*)malloc(total_size);
            assert(o);
            memset(o, 0, total_size);

            o->len = len;
            memcpy(o->number, frame.cmd_value, len);
            o->number[len] = '\0';

            *module->output_phone_number = o;
            break;
        }

        case CMD_REPORT_BT_MUSIC_TRACK_DETAILS:
        {
            size_t lyric_len = frame.cmd_value[MUSIC_DETIALS_IDX_LYRIC_LEN];
            const char* lyric = (const char*)&frame.cmd_value[MUSIC_DETIALS_IDX_LYRIC_START];

            size_t name_len = frame.cmd_value[MUSIC_DETIALS_IDX_NAME_LEN(lyric_len)];
            const char* name = (const char*)&frame.cmd_value[MUSIC_DETIALS_IDX_NAME_START(lyric_len)];

            size_t album_len = frame.cmd_value[MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len)];

            const char* album = (const char*)&frame.cmd_value[MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len)];

            uint8_t* duration = &frame.cmd_value[MUSIC_DETIALS_IDX_DURATION(lyric_len, name_len, album_len)];

            size_t total_len = (name_len + 1) + (album_len + 1) + (lyric_len + 1);
            size_t total_size = total_len + sizeof(hudi_bluetooth_music_track_detials_t);

            hudi_bluetooth_music_track_detials_t* o = (hudi_bluetooth_music_track_detials_t*)malloc(total_size);
            assert(o);
            memset(o, 0, total_size);

            memcpy(&o->duration, duration, sizeof(o->duration));
            o->total_len = total_len;

            o->lyric_offset = 0;
            memcpy(&o->str[o->lyric_offset], lyric, lyric_len);
            o->str[o->lyric_offset + lyric_len] = '\0';

            o->name_offset = o->lyric_offset + lyric_len + 1;
            memcpy(&o->str[o->name_offset], name, name_len);
            o->str[o->name_offset + name_len] = '\0';

            o->album_offset = o->name_offset + name_len + 1;
            memcpy(&o->str[o->album_offset], album, album_len);
            o->str[o->album_offset + album_len] = '\0';

            inst->notifier(handle, HUDI_BLUETOOTH_EVT_MUSIC_TRACKS_UPDATE, o, user_data);
            break;
        }

        case CMD_REPORT_BT_FMRX_PLAYING_FREQUENCY:
        {
            uint16_t frequency = 0;
            memcpy(&frequency, frame.cmd_value, sizeof(frequency));
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_FMRX_FREQUENCY_UPDATE, (void*)(uintptr_t)(frequency), user_data);
            break;
        }

        case CMD_REPORT_HOST_DATE_TIME:
        {
            hudi_bluetooth_ac6951c_date_time_t date_time = { 0 };
            int need_notify = frame.cmd_value[0];
            memcpy(&date_time, &frame.cmd_value[1], sizeof(date_time));
            module->date_time = ac6951c_date_time_to_date_time(&date_time);
            if (need_notify) {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DATE_TIME_UPDATE, (void*)&module->date_time, user_data);
            }
            break;
        }

        case CMD_REPORT_BT_MUSIC_PLAYING_TIME:
        {
            hudi_bluetooth_ac6951c_music_playing_time_t music_playing_time = { 0 };
            memcpy(&music_playing_time, frame.cmd_value, sizeof(music_playing_time));
            module->music_playing_time = ac6951c_music_playing_time_to_music_playing_time(&music_playing_time);
            break;
        }

        case CMD_REPORT_BT_A2DP_PLAYING_STATUS:
        {
            int need_notify = frame.cmd_value[0];
            int e = map_a2dp_status(frame.cmd_value[1]);
            if (e == -1)
            {
                hudi_log(HUDI_LL_ERROR, "reporting invalid status: %d\n", frame.cmd_value[1]);
                break;
            }

            module->a2dp_playing_status = e;
            if (need_notify) {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_A2DP_STATUS_UPDATE, (void*)(uintptr_t)module->a2dp_playing_status, user_data);
            }
            break;
        }

        case CMD_REPORT_BT_CALLING_SCO_STATUS:
        {
            int need_notify = frame.cmd_value[0];
            int s = map_calling_sco_status(frame.cmd_value[1]);
            if (s == -1)
            {
                hudi_log(HUDI_LL_ERROR, "reporting invalid calling sco status: %d\n", frame.cmd_value[1]);
                break;
            }

            module->calling_sco_status = s;
            if (need_notify) {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_CALLING_SCO_STATUS_UPDATE, (void*)(uintptr_t)module->calling_sco_status, user_data);
            }
            break;
        }

        case CMD_REPORT_BT_CONN_PINCODE:
        {
            memcpy(module->pincode.pin, frame.cmd_value, sizeof(module->pincode.pin));
            break;
        }

        case CMD_REPORT_HID_DEVICE_NAME:
        {
            memset(module->device_name, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->device_name, frame.cmd_value, frame.cmd_len);
            break;
        }

        case CMD_REPORT_HID_DEVICE_STATUS:
        {
            module->hid_status = frame.cmd_value[0];
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS, (void *)module->hid_status, user_data);
            break;
        }

        case CMD_REPORT_HID_FW_VERSION:
        {
            memset(module->firmware_ver, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->firmware_ver, frame.cmd_value, frame.cmd_len);
            break;
        }

        case CMD_REPORT_HID_BATTERY_LEVEL:
        {
            module->battery_level = frame.cmd_value[0];
            break;
        }

        case CMD_REPORT_BT_GPI_STAT:
        {
            memset(input_pinset, 0, sizeof(hudi_bluetooth_extio_input_t));
            input_pinset->pinpad = frame.cmd_value[0];
            if (frame.cmd_len >= 3) {
                input_pinset->value = frame.cmd_value[2];
            } else {
            input_pinset->value = frame.cmd_value[1];
            }
            if (frame.cmd_len >= 3) {
                hudi_log(HUDI_LL_NOTICE,
                     "[AC6951C] CMD 0x32 GPI: %02x %02x %02x (lvl=%u) -> notify\n",
                     (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1],
                     (unsigned)frame.cmd_value[2], (unsigned)input_pinset->value);
                printf("[AC6951C] 0x32 GPI %02x %02x %02x lvl=%u\n",
                       (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1],
                       (unsigned)frame.cmd_value[2], (unsigned)input_pinset->value);
            } else {
                hudi_log(HUDI_LL_NOTICE,
                     "[AC6951C] CMD 0x32 GPI: pin=0x%02x lvl=0x%02x (ex: PC4 pin=0x24) -> notify\n",
                     (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1]);
                printf("[AC6951C] 0x32 GPI pin=0x%02x lvl=0x%02x\n",
                       (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1]);
            }
            _hudi_bluetooth_ac6951c_extio_preproc(handle, &frame);
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_GPI_STATUS, (void*)input_pinset, user_data);
        }
        break;
        case CMD_REPORT_BT_ADC_VOLTAGE:
        {
            if (frame.cmd_len < 3) {
                hudi_log(HUDI_LL_ERROR, "CMD_REPORT_BT_ADC_VOLTAGE: cmd_len %u < 3\n",
                         (unsigned int)frame.cmd_len);
                break;
            }
            adc_voltage->adc_pin = frame.cmd_value[0];
            adc_voltage->voltage_mv = (uint16_t)frame.cmd_value[1]
                | ((uint16_t)frame.cmd_value[2] << 8); /* little-endian mV on wire */
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_BT_ADC_VOLTAGE, (void *)adc_voltage, user_data);
            break;
        }

        case CMD_REPORT_EBIKE_SIF: {
            TSIFFrame data = { 0 };
            if (frame.cmd_len != sizeof(data)) {
                hudi_log(HUDI_LL_ERROR, "CMD_REPORT_EBIKE_SIF: cmd_len %u != %lu(sizeof(TSIFFrame))\n",
                    (unsigned int)frame.cmd_len, sizeof(data));
                break;
            }

            memcpy(&data, frame.cmd_value, sizeof(data));

            hudi_bluetooth_ebike_sif_t out = {
                .device_no = data.device_no,
                .seq_code = data.seq_code,

                .P = data.P,
                .ride_mode = data.ride_mode,
                .side_bracket = data.side_bracket,
                .pass_protectiont = data.pass_protectiont,
                .speed_limiting = data.speed_limiting,
                .is_charging = data.is_charging,
                .overspeed = data.overspeed,

                .motor_phase_loss = data.motor_phase_loss,
                .boost = data.boost,
                .cruise = data.cruise,
                .undervoltage_protection = data.undervoltage_protection,
                .controller_failure = data.controller_failure,
                .handle_failure = data.handle_failure,
                .hall_fault = data.hall_fault,
                .push_cart_sign_6km = data.push_cart_sign_6km,
                .frequency_conversion = data.frequency_conversion,

                .anti_flying_vehicle_protection = data.anti_flying_vehicle_protection,
                .move_charging = data.move_charging,
                .controller_protection = data.controller_protection,
                .brake = data.brake,
                .motor_working = data.motor_working,
                .speed_gear = data.speed_gear,

                .speed_limit = data.speed_limit,
                .electronic_brake = data.electronic_brake,
                .reverse_sitter = data.reverse_sitter,
                .locked_rotor_protection = data.locked_rotor_protection,
                .overcurrent_protection = data.overcurrent_protection,
                .enable_ekk_standby_power_supply = data.enable_ekk_standby_power_supply,
                .speed_protocol = data.speed_protocol,
                .enable_push_to_talk = data.enable_push_to_talk,
                .current_mark_70 = data.current_mark_70,
                .cloud_powered = data.cloud_powered,

                .electric_current = data.electric_current,

                .speed_V = data.speed_V,

                .battery_percent = data.battery_percent,
                .battery_type = data.battery_type,
                .electric_percent = data.electric_percent,

                .V36 = data.V36,
                .V48 = data.V48,
                .V60 = data.V60,
                .V64 = data.V64,
                .V72 = data.V72,
                .V80 = data.V80,
                .V84 = data.V84,
                .V96 = data.V96,
                .V108 = data.V108,

                .time_minute = data.time_minute,
                .time_minute_has = data.time_minute_has,
                .time_hour = data.time_hour,
                .time_hour_has = data.time_hour_has,

                .circumscribed_hall = data.circumscribed_hall,
                .sif_left_turn = data.sif_left_turn,
                .sif_right_turn = data.sif_right_turn,
                .mode = data.mode,

                .brake_failure = data.brake_failure,
                .hibernate = data.hibernate,

                .double_battery = data.double_battery,

                .tire_pressure = data.tire_pressure,
                .cushion = data.cushion,
                .battery_over_vol = data.battery_over_vol,
                .battery_over_cur = data.battery_over_cur,
                .battery_over_temp = data.battery_over_temp,
                .battery_vol_type = data.battery_vol_type,
                .battery_vol = data.battery_vol,

                .cur_mileage = data.cur_mileage,
                .total_mileage = data.total_mileage,
            };

            module->ebike_sif = out;

            inst->notifier(handle, HUDI_BLUETOOTH_EVT_EBIKE_SIF_UPDATE, (void*)&module->ebike_sif, user_data);
            break;
        }

        case CMD_REPORT_EBIKE_LED_STATUS: {
            EBIKE_LED data = { 0 };
            if (frame.cmd_len != sizeof(data)) {
                hudi_log(HUDI_LL_ERROR, "CMD_REPORT_LED_STATUS: cmd_len %u != %lu(sizeof(EBKIE_LED))\n",
                    (unsigned int)frame.cmd_len, sizeof(data));
                break;
            }

            memcpy(&data, &frame.cmd_value[0], sizeof(data));

            hudi_bluetooth_ebike_led_status_t out = {
                .left_turn_Signal = data.left_turn_Signal,
                .right_turn_Signal = data.right_turn_Signal,
                .Headlight = data.Headlight,
                .Position_Light = data.Position_Light,
                .low_beam = data.low_beam,
            };

            module->ebike_led_status = out;

            inst->notifier(handle, HUDI_BLUETOOTH_EVT_EBIKE_LED_STATUS_UPDATE, (void*)&module->ebike_led_status, user_data);
            break;
        }
#if 0
        case CMD_REPORT_CONNECT_RESULTS:
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_RES, NULL, user_data);
            break;
        case CMD_REPORT_DISCONNECT_RESULTS:
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_DISCONNECT_RES, NULL, user_data);
            break;
        case CMD_REPORT_BT_LOG:
            log_len = frame.cmd_len > sizeof(log_buf) ? sizeof(log_buf) : frame.cmd_len;
            memcpy(log_buf, frame.cmd_value, log_len);
            hudi_log(HUDI_LL_NOTICE, "%s \n", log_buf);
            break;
#endif
        default :
            break;
    }

    return ret;
}

/**
* @brief       Parse Bluetooth device report data
* @param[in]   handle            Handle of the instance
* @param[in]   buf               Bluetooth uart read buffer
* @param[in]   len               Bluetooth uart read buffer len
* @param[out]  parsed_count      parsed date size
*/
static int hudi_bluetooth_ac6951c_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
{
    uint16_t frame_head = 0;
    uint16_t temp = 0;
    int ret = -1;
    int frame_len = 0;
    int offset = 0;
    int buf_len = len;
    unsigned char *p_offset = NULL;
    *parsed_count = 0;

    while (offset != len)
    {
        if (buf_len < 4)
        {
            *parsed_count = offset > 0 ? offset : len;
            return HUDI_BLUETOOTH_FRAME_INCOMPLETE;
        }

        p_offset = buf;
        frame_head = *p_offset;
        p_offset++;

        frame_head <<= 8;
        frame_head |= *p_offset;
        p_offset++;

        frame_len = *p_offset;
        p_offset++;
        temp = *p_offset;
        temp <<= 8;
        frame_len |= temp;

        ret = _hudi_bluetooth_ac6951c_frame_parse(handle, buf, buf_len);
        /* ret < 0  frame parse error, parsed n byte or parsed n frame and last n byte */

        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ac6951c_proto_resync(buf, buf_len);
            if (sync_offset > 0)
            {
                offset += sync_offset;
                buf += sync_offset;
                buf_len -= sync_offset;
                continue;
            }
            if (sync_offset < 0)
            {
                offset -= sync_offset;
                buf -= sync_offset;
                buf_len += sync_offset;
                *parsed_count = offset;
                return -1;
            }
            sync_offset = buf_len - ((unsigned char)buf[buf_len - 1] == 0xac);
            offset += sync_offset;
            buf += sync_offset;
            buf_len -= sync_offset;
            continue;
        }

        if (ret == HUDI_BLUETOOTH_FRAME_INVALID)
        {
            offset++;
            buf++;
            buf_len--;
            continue;
        }
        if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE)
        {
            if (offset > 0)
            {
                /* device module has send n frames + n bytes, return parsed byte to parsed_count */
                *parsed_count = offset;
            }
            else if (offset <= 0)
            {
                /* device module had send n bytes ,but not a frame package ,return n byte to parsed_count */
                *parsed_count = len;
            }
            break;
        }

#if 0
        if (frame_len > 0 && frame_len <= buf_len)
        {
            int i = 0;

            if (ret == 0)
            {
                printf("AC6951C PARSE OK[%d]: ", frame_len);
                for (i = 0; i < frame_len; i++)
                {
                    printf("%02x ", (unsigned char)buf[i]);
                }
                printf("\n");
            }
            else if (ret == 3)
            {
                printf("AC6951C PARSE DROP[%d]: ", frame_len);
                for (i = 0; i < frame_len; i++)
                {
                    printf("%02x ", (unsigned char)buf[i]);
                }
                printf("\n");
            }
        }
#endif

        offset += frame_len;
        buf += frame_len;
        buf_len -= frame_len;
    }

    if (ret == HUDI_BLUETOOTH_FRAME_OK ||
        ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
    {
        *parsed_count = offset;
    }

    return ret;
}


/*
 * frame_struct, frame->cmd_len  frame->frame_len mean real size
 * not protocol frame member */
static int _hudi_bluetooth_ac6951c_frame_fmt_parse2buf(hudi_bluetooth_ac6951c_frame_t *frame, char *buf)
{
    *buf++ = frame->frame_head >> 8;
    *buf++ = frame->frame_head & 0x00ff;
    *buf++ = frame->frame_len & 0x00ff;
    *buf++ = frame->frame_len >> 8;
    *buf++ = frame->frame_id;
    *buf++ = frame->cmd_id;
    *buf++ = frame->cmd_len & 0x00ff;
    *buf++ = frame->cmd_len >> 8;

    memcpy(buf, frame->cmd_value, frame->cmd_len);
    buf += frame->cmd_len;
    *buf++ = frame->checksum & 0x00ff;
    *buf = frame->checksum >> 8;

    return 0;
}


static int _hudi_bluetooth_ac6951c_proto_write(hudi_handle handle, hudi_bluetooth_ac6951c_cmd_id_e proto_cmd, const char* cmd_value, int cmd_len)
{
    char *buf = g_ac6951c_tx_buf;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_ac6951c_frame_t *frame = &g_ac6951c_tx_frame;
    int ret = -1;

    if (cmd_len < 0 || cmd_len > AC6951C_FRAME_CMD_BUFFER_SIZE)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol invalid cmd_len %d\n", cmd_len);
        return -1;
    }

    memset(frame, 0, sizeof(*frame));
    memset(buf, 0, AC6951C_PROTOCOL_FRAME_SIZE);

    frame->frame_head = 0xac69;
    frame->cmd_len = cmd_len;
    frame->frame_len = AC6951C_MIN_FRMAE_SIZE + frame->cmd_len;
    frame->frame_id = 0x00;
    if (cmd_value)
    {
        memcpy(frame->cmd_value, cmd_value, frame->cmd_len);
    }
    frame->cmd_id = proto_cmd;
    _hudi_bluetooth_ac6951c_checksum_calc(frame);

    _hudi_bluetooth_ac6951c_frame_fmt_parse2buf(frame, buf);

#if 0
    printf("tx_buf:");
    for (int i = 0; i < frame->frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
    ret = hudi_bluetooth_write(handle, (uint8_t *)buf, frame->frame_len);
    return ret;

}

static int hudi_bluetooth_ac6951c_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    //blue_handle = (hudi_bluetooth_instance_t *)handle;

    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_RF_ON, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_RF_OFF, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

#if 1
static int hudi_bluetooth_ac6951c_firmware_ver_get(hudi_handle handle, char *fw)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_VERSION, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(fw, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *sta = inst->module->status;
    ret = inst->module->ret_code;
    return ret;
}



#endif



static int hudi_bluetooth_ac6951c_spp_write(hudi_handle handle, char *data, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_SPP_TX_DATA, data, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

#if 0
    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }
    ret = inst->module->ret_code;
#endif

    return ret;
}

static int hudi_bluetooth_ac6951c_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_LOCAL_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_LOCAL_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_mac_addr_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_MAC_ADDR, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(addr, inst->module->mac_addr, sizeof(inst->module->mac_addr));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6951c_host_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_HOST_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->host_name, sizeof(inst->module->host_name));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6951c_host_mac_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_HOST_MAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(addr, inst->module->host_mac, sizeof(inst->module->host_mac));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6951c_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_DEVICE_DISCONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6951c_reconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_DEVICE_RECONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6951c_ignore(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_DEVICE_DELETE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int map_bluetooth_app_task(hudi_bluetooth_app_task_e task)
{
    switch (task) {
    case HUDI_BLUETOOTH_APP_TASK_DUMMY:
        return AC6951C_APP_TASK_DUMMY;
    case HUDI_BLUETOOTH_APP_TASK_IIS:
        return AC6951C_APP_TASK_IIS;
    case HUDI_BLUETOOTH_APP_TASK_BT:
        return AC6951C_APP_TASK_BT;
    case HUDI_BLUETOOTH_APP_TASK_FMRX:
        return AC6951C_APP_TASK_FMRX;
    case HUDI_BLUETOOTH_APP_TASK_SPDIF:
        return AC6951C_APP_TASK_SPDIF;
    default:
        return -1;
    }

    return -1;
}

static int hudi_bluetooth_ac6951c_app_task_set(hudi_handle handle, hudi_bluetooth_app_task_e task)
{
    int ret = -1;
    int t = map_bluetooth_app_task(task);
    if (t < 0)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    char cmd_value[1] = { t };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_APP_TASK, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_dac_set(hudi_handle handle, uint8_t dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    dac = dac / 3 >= AC6951C_MAX_DAC_RANGE ? AC6951C_MAX_DAC_RANGE : dac / 3;
    char cmd_value[1] = { dac };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_DAC, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_dac_get(hudi_handle handle, int *dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_DAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *dac = inst->module->dac;
    ret = inst->module->ret_code;
    return ret;
}

/* 与 AC6956CGX 类似：音量走 DAC 增益命令，避免 hsvc 调 volume 时接口为空 */
static int hudi_bluetooth_ac6951c_volume_set(hudi_handle handle, int vol)
{
    if (vol < 0)
        vol = 0;
    return hudi_bluetooth_ac6951c_dac_set(handle, (uint8_t)vol);
}

static int hudi_bluetooth_ac6951c_volume_get(hudi_handle handle, int *vol)
{
    if (!vol)
        return -1;
    return hudi_bluetooth_ac6951c_dac_get(handle, vol);
}

static int hudi_bluetooth_ac6951c_dial_back(hudi_handle handle, size_t len, const char *number) {
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_CALL_BACK, number, len);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e* status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_CALL_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);

    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);

        return ret;
    }

    *status = inst->module->call_status;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_call_answer(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { AC6951C_CALL_ANSWER };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_CALL_STATUS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_call_reject(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { AC6951C_CALL_REJECT };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_CALL_STATUS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_report_music_track_detials_enabled_set(hudi_handle handle, bool enabled)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { enabled ? 1 : 0 };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_MUSIC_TRACK_DETIALS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_music_play_ctrl(hudi_handle handle, hudi_bluetooth_music_ctrl_e ctrl)
{
    int ret = -1;
    int c = map_music_ctrl(ctrl);
    if (c == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { c };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_MUSIC, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmtx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { on ? 1 : 0 };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMTX_ON, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmrx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { on ? 1 : 0 };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMRX_ON, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmrx_search(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMRX_SEARCH, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmtx_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { power };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMTX_POWER, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmrx_dac_output_lr_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_output_way_e output)
{
    int ret = -1;
    int i = map_fmrx_dac_output_lr(output);
    if (i == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { i };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMRX_DAC_OUTPUT_LR, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmrx_search_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { power };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMRX_SEARCH_POWER, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmrx_dac_eq_mode_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode)
{
    int ret = -1;
    int i = map_fmrx_dac_eq_mode(mode);
    if (i == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { i };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMRX_DAC_EQ, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int hudi_bluetooth_ac6951c_pbap_get(hudi_handle handle,
    hudi_bluetooth_ac6951c_cmd_id_e cmd,
    hudi_bluetooth_pbap_list_t* l) {
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    inst->module->pbap_list = l;

    atomic_store(&g_pbap_end, false);
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, cmd, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write cmd: %d error\n", cmd);
        inst->module->pbap_list = NULL;
        return ret;
    }

    while (!atomic_load(&g_pbap_end))
    {
        ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_PBAP_ACK_TIMEOUT);
        if (ret != 0) {
            output_pbap_lock();
            inst->module->pbap_list = NULL;
            output_pbap_unlock();
            break;
        }
    }

    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd: %d response timeout \n", cmd);
        return ret;
    }

    inst->module->pbap_list = NULL;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_pbap_name_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    return hudi_bluetooth_ac6951c_pbap_get(handle, CMD_GET_BT_PBAP, l);
}

static int hudi_bluetooth_ac6951c_pbap_part_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    return hudi_bluetooth_ac6951c_pbap_get(handle, CMD_GET_BT_PBAP_PART, l);
}

static int hudi_bluetooth_ac6951c_phone_number_get(hudi_handle handle, hudi_bluetooth_phone_number_t** out)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_CALL_PHONE_NUMBER, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_fmtx_frequency_set(hudi_handle handle, uint16_t frequency)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { 0 };
    memcpy(cmd_value, &frequency, sizeof(frequency));

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMTX_FREQUENCY, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_reboot(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_RESET, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_fmrx_search_range_set(hudi_handle handle, uint16_t lower, uint16_t upper)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[4] = { 0 };
    memcpy(&cmd_value[0], &lower, sizeof(lower));
    memcpy(&cmd_value[sizeof(lower)], &upper, sizeof(upper));

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_FMRX_SEARCH_RANGE, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_dtmf_send(hudi_handle handle, char ch)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { ch };

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_DTMF_SEND, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_host_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date_time)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_HOST_DATE_TIME, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_PBAP_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *date_time = inst->module->date_time;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_a2dp_playing_status_get(hudi_handle handle, hudi_bluetooth_a2dp_playing_status_e* s)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_A2DP_PLAYING_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *s = inst->module->a2dp_playing_status;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_music_playing_time_get(hudi_handle handle, hudi_bluetooth_music_playing_time_t* t)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_MUSIC_PLAYING_TIME, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *t = inst->module->music_playing_time;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_calling_sco_status_set(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_CALLING_SCO_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_calling_sco_status_get(hudi_handle handle, hudi_bluetooth_calling_sco_status_e* s)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_CALLING_SCO_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *s = inst->module->calling_sco_status;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_pincode_set(hudi_handle handle, const hudi_bluetooth_pincode_t* p)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_CONN_PINCODE, p->pin, sizeof(p->pin));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_pincode_get(hudi_handle handle, hudi_bluetooth_pincode_t* p)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_BT_CONN_PINCODE, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *p = inst->module->pincode;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_extio_func_set(hudi_handle handle, int pinpad, hudi_bluetooth_extio_func_e func)
{
    int ret = -1;

    uint8_t f = 0;
    switch (func) {
    default:
        return ret;
        break;
        break;
    case HUDI_BLUETOOTH_EXTIO_FUNC_INPUT:
        f = 0;
        break;
    case HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT:
        f = 1;
        break;
    }

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { (uint8_t)pinpad, (uint8_t)f };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_PIN_FUNCTION, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_extio_output(hudi_handle handle, int pinpad, int value)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { (uint8_t)pinpad, (uint8_t)value };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_GPO_POL, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_extio_pwm_set(hudi_handle handle, int pinpad, int freq, int duty)
{
    return -1;
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    int duty_value = 0;
    /* set pwm frquency param */
    if (freq > 100 || duty > 100)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid intput param\n");
        return ret;
    }

    duty_value = 100 - duty;

    uint8_t cmd_value_freq[3] = { (uint8_t)pinpad, 0,  (uint8_t)freq };
    uint8_t cmd_value_duty[3] = { (uint8_t)pinpad, 1, (uint8_t)duty_value };

    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_PWM_PARAM, cmd_value_freq, sizeof(cmd_value_freq));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    if (ret < 0)
        return ret;

    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_PWM_PARAM, cmd_value_duty, sizeof(cmd_value_duty));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static void *_hudi_bluetooth_ac6951c_status_check_task(void *param)
{
    int count = 3;
    hudi_bluetooth_status_e sta = 0;
    hudi_handle handle = (hudi_handle)param;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t*)handle;

    while(count)
    {
        count--;
        hudi_bluetooth_status_get(handle, &sta);
        //sta = HUDI_BLUETOOTH_STATUS_ACTIVE;
        if (sta == HUDI_BLUETOOTH_STATUS_ACTIVE)
        {
            hudi_log(HUDI_LL_NOTICE, "%s sta: %d\n", __func__, sta);
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_ACTIVE, NULL, NULL);
            break;
        }

        usleep(2 * 1000 * 1000);
    }

    return NULL;
}

static int _hudi_bluetooth_status_check(hudi_handle handle)
{
    pthread_t id;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED); //release task resource itself
    pthread_attr_setstacksize(&attr, 0x1000);
    pthread_create(&id, &attr,_hudi_bluetooth_ac6951c_status_check_task, (void*)handle);
    pthread_attr_destroy(&attr);

    return 0;
}

static int hudi_bluetooth_ac6951c_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
{
    int ret = -1;
    int type, len;
    char *desc_data = NULL;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    if (inst->module->desc_type == disc_type)
        return 0;

    if (disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE)
    {
        type = HCCAST_HID_DESC_KBD_MOUSE;
    }
    else if (disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI)
    {
        type = HCCAST_HID_DESC_GROUP;
    }

    if (g_hid_desc_get)
    {
        ret = g_hid_desc_get(type, &desc_data, &len);
    }

    if (ret < 0)
        return ret;

    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_DESCRIPTOR, desc_data, len);

    inst->module->desc_type = disc_type;
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac6951c_hid_msg_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac6951c_hid_msg_set_async(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    return ret ;
}

static int hudi_bluetooth_ac6951c_hid_devname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_DEVICE_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac6951c_hid_devname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_HID_DEVICE_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_hid_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_RADIO_FREQ_START, NULL, 0);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6951c_hid_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_RADIO_FREQ_STOP, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret ;
}

static int hudi_bluetooth_ac6951c_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_HID_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *status = inst->module->hid_status;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_factory_set(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_FACTORY_SETTING, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_hid_device_delete(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_DELETE_DEVICE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_hid_battery_level_get(hudi_handle handle, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_GET_HID_BATTERY_LEVEL, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *value = inst->module->battery_level;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6951c_hid_device_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_HID_DEVICE_DISCONNECT , NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int map_rf_com_connect_mode(hudi_bluetooth_rfcom_connect_mode_e mode)
{
    switch (mode) {
    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_BLUETOOTH:
        return AC6951C_RFCOM_CONNECT_MODE_BLUETOOTH;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARPLAY:
        return AC6951C_RFCOM_CONNECT_MODE_CARPLAY;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_ANDROID_AUTO:
        return AC6951C_RFCOM_CONNECT_MODE_ANDROID_AUTO;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLIFE:
        return AC6951C_RFCOM_CONNECT_MODE_CARLIFE;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_HICAR:
        return AC6951C_RFCOM_CONNECT_MODE_HICAR;
        break;
    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLINK:
        return AC6951C_RFCOM_CONNECT_MODE_CARLINK;
        break;
    }

    return -1;
}

static int hudi_bluetooth_ac6951c_rfcom_connect_mode_set(hudi_handle handle, hudi_bluetooth_rfcom_connect_mode_e mode)
{
    int ret = -1;

    int v = map_rf_com_connect_mode(mode);
    if(v < 0) {
        return -1;
    }

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;

    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { v };
    ret = _hudi_bluetooth_ac6951c_proto_write(handle, CMD_SET_BT_RFCOM_CONN_MODE, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC6951C_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

hudi_bluetooth_module_st m_ac6951c_module_inst = {
    .device_id = "AC6951C",
    .baudrate = 2000000,
    .proto_parse = hudi_bluetooth_ac6951c_proto_parse,
    .rf_on = hudi_bluetooth_ac6951c_rf_on,
    .rf_off = hudi_bluetooth_ac6951c_rf_off,
    .firmware_ver_get = hudi_bluetooth_ac6951c_firmware_ver_get,
    .spp_write = hudi_bluetooth_ac6951c_spp_write,
    .localname_set = hudi_bluetooth_ac6951c_localname_set,
    .localname_get = hudi_bluetooth_ac6951c_localname_get,
    .mac_addr_get = hudi_bluetooth_ac6951c_mac_addr_get,
    .host_name_get = hudi_bluetooth_ac6951c_host_name_get,
    .host_mac_get = hudi_bluetooth_ac6951c_host_mac_get,
    .reconnect = hudi_bluetooth_ac6951c_reconnect,
    .disconnect = hudi_bluetooth_ac6951c_disconnect,
    .ignore = hudi_bluetooth_ac6951c_ignore,
    .status_get = hudi_bluetooth_ac6951c_status_get,
    .volume_set = hudi_bluetooth_ac6951c_volume_set,
    .volume_get = hudi_bluetooth_ac6951c_volume_get,

    .app_task_set = hudi_bluetooth_ac6951c_app_task_set,
    .dac_set = hudi_bluetooth_ac6951c_dac_set,
    .dac_get = hudi_bluetooth_ac6951c_dac_get,

    .dial_back = hudi_bluetooth_ac6951c_dial_back,

    .call_answer = hudi_bluetooth_ac6951c_call_answer,
    .call_reject = hudi_bluetooth_ac6951c_call_reject,
    .call_status_get = hudi_bluetooth_ac6951c_call_status_get,
    .report_music_track_detials_enabled_set = hudi_bluetooth_ac6951c_report_music_track_detials_enabled_set,

    .music_play_ctrl = hudi_bluetooth_ac6951c_music_play_ctrl,
    .fmtx_on_set = hudi_bluetooth_ac6951c_fmtx_on_set,
    .fmtx_power_set = hudi_bluetooth_ac6951c_fmtx_power_set,

    .fmrx_on_set = hudi_bluetooth_ac6951c_fmrx_on_set,
    .fmrx_search = hudi_bluetooth_ac6951c_fmrx_search,

    .fmrx_dac_output_lr_set = hudi_bluetooth_ac6951c_fmrx_dac_output_lr_set,
    .fmrx_search_power_set = hudi_bluetooth_ac6951c_fmrx_search_power_set,

    .fmrx_dac_eq_mode_set = hudi_bluetooth_ac6951c_fmrx_dac_eq_mode_set,

    .phone_number_get = hudi_bluetooth_ac6951c_phone_number_get,
    .pbap_name_get = hudi_bluetooth_ac6951c_pbap_name_get,
    .pbap_part_get = hudi_bluetooth_ac6951c_pbap_part_get,

    .fmtx_frequency_set = hudi_bluetooth_ac6951c_fmtx_frequency_set,
    .reboot = hudi_bluetooth_ac6951c_reboot,

    .fmrx_search_range_set = hudi_bluetooth_ac6951c_fmrx_search_range_set,

    .dtmf_send = hudi_bluetooth_ac6951c_dtmf_send,

    .host_date_time_get = hudi_bluetooth_ac6951c_host_date_time_get,
    .a2dp_playing_status_get = hudi_bluetooth_ac6951c_a2dp_playing_status_get,
    .music_playing_time_get = hudi_bluetooth_ac6951c_music_playing_time_get,

    .calling_sco_status_set = hudi_bluetooth_ac6951c_calling_sco_status_set,
    .calling_sco_status_get = hudi_bluetooth_ac6951c_calling_sco_status_get,
    .pincode_set = hudi_bluetooth_ac6951c_pincode_set,
    .pincode_get = hudi_bluetooth_ac6951c_pincode_get,

    .extio_func_set = hudi_bluetooth_ac6951c_extio_func_set,
    .extio_output = hudi_bluetooth_ac6951c_extio_output,
    .extio_pwm_set = hudi_bluetooth_ac6951c_extio_pwm_set,

    .hid_disc_set = hudi_bluetooth_ac6951c_hid_disc_set,
    .hid_message_set = hudi_bluetooth_ac6951c_hid_msg_set,
    .hid_message_set_async = hudi_bluetooth_ac6951c_hid_msg_set_async,
    .hid_device_name_set = hudi_bluetooth_ac6951c_hid_devname_set,
    .hid_device_name_get = hudi_bluetooth_ac6951c_hid_devname_get,
    .hid_rf_on = hudi_bluetooth_ac6951c_hid_rf_on,
    .hid_rf_off = hudi_bluetooth_ac6951c_hid_rf_off,
    .hid_device_status_get = hudi_bluetooth_ac6951c_hid_device_status_get,
    .factory_set = hudi_bluetooth_ac6951c_factory_set,
    .hid_device_delete = hudi_bluetooth_ac6951c_hid_device_delete,
    .hid_device_battery_level_get = hudi_bluetooth_ac6951c_hid_battery_level_get,
    .hid_device_disconnect = hudi_bluetooth_ac6951c_hid_device_disconnect,

    .rfcom_connect_mode_set = hudi_bluetooth_ac6951c_rfcom_connect_mode_set,
};

static int _hudi_bluetooth_ac6951c_configure(hudi_handle handle)
{
    ac6951c_dts_resource_t *node_attr = NULL;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;

    _hudi_bluetooth_ac6951c_dts_parse(handle);
    node_attr = (ac6951c_dts_resource_t *)inst->dts_res.priv;

    // hudi_bluetooth_ac6951c_extio_func_set(handle, node_attr->pinpad_lineout_det, node_attr->pinset_lineout_det);
    // hudi_bluetooth_ac6951c_extio_func_set(handle, node_attr->pinpad_lcd_backlight, node_attr->pinset_lcd_backlight);
    // hudi_bluetooth_ac6951c_extio_func_set(handle, node_attr->wifien_gpios, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);

    // usleep(200 * 1000);

    // hudi_bluetooth_ac6951c_extio_output(handle, node_attr->wifien_gpios, node_attr->wifien_gpios_value);
    // hudi_bluetooth_ac6951c_extio_func_set(handle, node_attr->mute_gpios, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);
    // hudi_bluetooth_ac6951c_extio_output(handle, node_attr->mute_gpios, node_attr->mute_gpios_value);
    return 0;
}

int hudi_bluetooth_ac6951c_attach(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

#ifdef __HCRTOS__
    g_hid_desc_get = hccast_hid_desc_get;
#else
    void *hidalgo_dl_handle = dlopen(HIDALGO_LIBRARY, RTLD_LAZY);
    if (hidalgo_dl_handle)
    {
        g_hid_desc_get = dlsym(hidalgo_dl_handle, "hccast_hid_desc_get");
        dlclose(hidalgo_dl_handle);
    }
#endif

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open \n");
        return ret;
    }

    ret = _hudi_bluetooth_dts_resource_parse(inst);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth dts resource configuration failure\n");
        return ret;
    }

    inst->fd = open(inst->dts_res.dev_path, O_RDWR | O_NONBLOCK);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "open uart fail\n");
        return -1;
    }

    hudi_bluetooth_module_register(handle, &m_ac6951c_module_inst);
    /* 先解析 AC6951C 专用 DTS（含可选 baudrate），再配置 UART 波特率 */
    _hudi_bluetooth_ac6951c_dts_parse(handle);
    if (m_ac6951c_dts_res.uart_baudrate > 0)
        m_ac6951c_module_inst.baudrate = m_ac6951c_dts_res.uart_baudrate;

    hudi_log(HUDI_LL_NOTICE, "AC6951C BT UART baudrate %d\n", inst->module->baudrate);
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);
    _hudi_bluetooth_status_check(handle);
    _hudi_bluetooth_ac6951c_configure(handle);
    return 0;
}

#if 0
#include <kernel/lib/console.h>
typedef struct
{
    unsigned short  frame_head;
    unsigned short  frame_len;
    unsigned char   frame_id;
    unsigned char   cmd_id;
    unsigned short  cmd_len;
    unsigned char   cmd_value;
    unsigned short  checksum;
} bluetooth_frame;

static void _hudi_bluetooth_ac6951c_checksum_get(bluetooth_frame *frame)
{
    unsigned short sum = 0;
    uint16_t data_len = 0;

    if (frame == NULL)return;
    sum += (frame->frame_head & 0x00ff);
    sum += (frame->frame_head >> 8);
    sum += (frame->frame_len & 0x00ff);
    sum += (frame->frame_len >> 8);
    sum += frame->frame_id;
    sum += frame->cmd_id;
    sum += frame->cmd_len & 0x00ff;
    sum += frame->cmd_len >> 8;
    sum += frame->cmd_value;
    frame->checksum = sum;
}

static int _hudi_bluetooth_ac6951c_frame_fmt_parse(bluetooth_frame *frame, char *buf)
{
    *buf++ = frame->frame_head >> 8;
    *buf++ = frame->frame_head & 0x00ff;
    *buf++ = frame->frame_len & 0x00ff;
    *buf++ = frame->frame_len >> 8;
    *buf++ = frame->frame_id;
    *buf++ = frame->cmd_id;
    *buf++ = frame->cmd_len & 0x00ff;
    *buf++ = frame->cmd_len >> 8;
    *buf++ = frame->cmd_value;
    *buf++ = frame->checksum & 0x00ff;
    *buf = frame->checksum >> 8;

    return 0;
}

static int _hudi_bluetooth_ac6951c_gain_set(hudi_handle handle, hudi_bluetooth_ac6951c_cmd_id_e proto_cmd, int cmd_value, int cmd_len)
{
    char buf[AC6951C_PROTOCOL_FRAME_SIZE] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    bluetooth_frame frame = {0};

    frame.frame_head = 0xac69;
    frame.cmd_len = cmd_len;
    frame.frame_len = 10 + frame.cmd_len;
    frame.frame_id = 0x00;
    frame.cmd_value= cmd_value;

    frame.cmd_id = proto_cmd;
    printf("_hudi_bluetooth_ac6951c_gain_set: %x, %x\n", frame.cmd_id, frame.cmd_value);
    _hudi_bluetooth_ac6951c_checksum_get(&frame);

    _hudi_bluetooth_ac6951c_frame_fmt_parse(&frame, buf);


    printf("tx_buf:");
    for (int i = 0; i < frame.frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");

    return hudi_bluetooth_write(handle, (uint8_t *)buf, frame.frame_len);

}
static hudi_bluetooth_instance_t *blue_handle = NULL;

static int blue_gain(int argc , char *argv[])
{

    int gain = atoi(argv[1]);
    printf("BLUE SET gain %d\n", gain);
    if(gain > 255) {
        gain = 255;
    } else if(gain < 0) {
        gain = 0;
    }
    if (!blue_handle) {
        printf("not get blue handle\n");
        return - 1;
    }
    _hudi_bluetooth_ac6951c_gain_set(blue_handle, CMD_SET_BT_DAC, gain, 1);

    return 0;
}

CONSOLE_CMD(blue_gain, "NULL", blue_gain, CONSOLE_CMD_MODE_SELF, "blue_gain 0/10/20/30")
#endif
