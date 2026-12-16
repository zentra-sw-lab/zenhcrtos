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

#include <inttypes.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_bluetooth.h>
#include "hudi_bluetooth_inter.h"

#pragma GCC diagnostic error "-Wreturn-type"
#pragma GCC diagnostic error "-Wincompatible-pointer-types"
#pragma GCC diagnostic error "-Wformat"
#pragma GCC diagnostic error "-Wint-conversion"
#pragma GCC diagnostic error "-Wimplicit-function-declaration"
#pragma GCC diagnostic error "-Wswitch"
#pragma GCC diagnostic error "-Wsign-compare"
#pragma GCC diagnostic error "-Wmaybe-uninitialized"
#pragma GCC diagnostic error "-Wimplicit-fallthrough"

#define AB5602_FRAME_CMD_BUFFER_SIZE         4096
#define AB5602_MIN_FRMAE_SIZE                10
#define AB5602_PROTOCOL_FRAME_SIZE           (AB5602_FRAME_CMD_BUFFER_SIZE + AB5602_MIN_FRMAE_SIZE)
#define AB5602_PROTOCOL_ACK_TIMEOUT          2000        /* unit: ms */
#define AB5602_PROTOCOL_PBAP_ACK_TIMEOUT     10000       /* unit: ms */
#define AB5602_MAX_DAC_RANGE                 32

#define HCCAST_HID_DESC_KBD_MOUSE       (1)
#define HCCAST_HID_DESC_GROUP           (2)

#define HIDALGO_LIBRARY "/usr/lib/libhidalgo.so"

typedef enum {
    AB5602_AUDIO_PATH_SPEAKER = 1,
    AB5602_AUDIO_PATH_AUX,
    AB5602_AUDIO_PATH_FM,
} ab5602_audio_path_e;

#define ACK_ERR_CHECKSUM (1)
#define ACK_ERR_CMD_ID (2)
#define ACK_ERR_INCOMPLETE_FRAME (3)
#define ACK_ERR_CMD_FORMAT (4)
#define ACK_ERR_CMD_CONNECT_EXECUTE (5)
#define ACK_ERR_CMD_BT_MODE_ERR (6)

typedef enum {
    CMD_ACK_OK = 0x00,
    CMD_ACK_ERROR = 0x01,
    CMD_SET_BT_RF_ON = 0x02,
    CMD_SET_BT_RF_OFF = 0x03,
    CMD_SET_BT_APP_TASK = 0x04,
    CMD_SET_BT_RESET = 0x05,
    CMD_REPORT_BT_CONNECT = 0x06,

    CMD_SET_BT_RFCOM_CONN_MODE = 0x08,
    CMD_SET_BT_START_UART_UPDATE = 0x09,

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
   
    CMD_SET_BT_AUDIO_PATH = 0xa6,
    CMD_REPORT_BT_KEYSTATE = 0xa7,
    CMD_SET_BT_MUTE = 0xa8,

    // ab5602
    CMD_GET_BT_BACKDET = 0xac,
    CMD_REPORT_BT_BACKDET = 0xad,

    CMD_SET_BT_POWER_ON = 0xae,
    CMD_REPORT_BT_POWER_ON = 0xaf,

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
} hudi_bluetooth_ab5602_cmd_id_e;

static const char* g_cmd_names[] = {
    [CMD_ACK_OK] = "CMD_ACK_OK",
    [CMD_ACK_ERROR] = "CMD_ACK_ERROR",
    [CMD_SET_BT_RF_ON] = "CMD_SET_BT_RF_ON",
    [CMD_SET_BT_RF_OFF] = "CMD_SET_BT_RF_OFF",
    [CMD_SET_BT_APP_TASK] = "CMD_SET_BT_APP_TASK",
    [CMD_SET_BT_RESET] = "CMD_SET_BT_RESET",
    [CMD_REPORT_BT_CONNECT] = "CMD_REPORT_BT_CONNECT",

    [CMD_SET_BT_RFCOM_CONN_MODE] = "CMD_SET_BT_RFCOM_CONN_MODE",

    // GPIO
    [CMD_SET_BT_PIN_FUNCTION] = "CMD_SET_BT_PIN_FUNCTION",
    [CMD_SET_BT_GPO_POL] = "CMD_SET_BT_GPO_POL",
    [CMD_REPORT_BT_GPI_STAT] = "CMD_REPORT_BT_GPI_STAT",
    [CMD_SET_BT_PWM_PARAM] = "CMD_SET_BT_PWM_PARAM",
    [CMD_REPORT_BT_ADC_VOLTAGE] = "CMD_REPORT_BT_ADC_VOLTAGE",

    [CMD_REPORT_EBIKE_SIF] = "CMD_REPORT_EBIKE_SIF",
    [CMD_REPORT_EBIKE_LED_STATUS] = "CMD_REPORT_EBIKE_LED_STATUS",

    [CMD_GET_BT_VERSION] = "CMD_GET_BT_VERSION",
    [CMD_REPORT_BT_VERSION] = "CMD_REPORT_BT_VERSION",

    [CMD_SET_BT_AUDIO_PATH] = "CMD_SET_BT_AUDIO_PATH",
    [CMD_REPORT_BT_KEYSTATE] = "CMD_REPORT_BT_KEYSTATE",

    // ab5602
    [CMD_GET_BT_BACKDET] = "CMD_GET_BT_BACKDET",
    [CMD_REPORT_BT_BACKDET] = "CMD_REPORT_BT_BACKDET",

    [CMD_SET_BT_POWER_ON] = "CMD_SET_BT_POWER_ON",
    [CMD_REPORT_BT_POWER_ON] = "CMD_REPORT_BT_POWER_ON",

    [CMD_SET_HID_DESCRIPTOR] = "CMD_SET_HID_DESCRIPTOR",
    [CMD_SET_HID_MESSAGE] = "CMD_SET_HID_MESSAGE",
    [CMD_SET_HID_DEVICE_NAME] = "CMD_SET_HID_DEVICE_NAME",
    [CMD_GET_HID_DEVICE_NAME] = "CMD_GET_HID_DEVICE_NAME",
    [CMD_REPORT_HID_DEVICE_NAME] = "CMD_REPORT_HID_DEVICE_NAME",
    [CMD_SET_HID_RADIO_FREQ_START] = "CMD_SET_HID_RADIO_FREQ_START",
    [CMD_SET_HID_RADIO_FREQ_STOP] = "CMD_SET_HID_RADIO_FREQ_STOP",
    [CMD_GET_HID_DEVICE_STATUS] = "CMD_GET_HID_DEVICE_STATUS",
    [CMD_REPORT_HID_DEVICE_STATUS] = "CMD_REPORT_HID_DEVICE_STATUS",
    [CMD_GET_HID_FW_VERSION] = "CMD_GET_HID_FW_VERSION",
    [CMD_REPORT_HID_FW_VERSION] = "CMD_REPORT_HID_FW_VERSION",
    [CMD_SET_HID_FACTORY_SETTING] = "CMD_SET_HID_FACTORY_SETTING",
    [CMD_SET_HID_DELETE_DEVICE] = "CMD_SET_HID_DELETE_DEVICE",
    [CMD_GET_HID_BATTERY_LEVEL] = "CMD_GET_HID_BATTERY_LEVEL",
    [CMD_REPORT_HID_BATTERY_LEVEL] = "CMD_REPORT_HID_BATTERY_LEVEL",
    [CMD_SET_HID_DEVICE_DISCONNECT] = "CMD_SET_HID_DEVICE_DISCONNECT",

    [CMD_REPORT_SPP_CONNECT] = "CMD_REPORT_SPP_CONNECT",
    [CMD_SET_SPP_TX_DATA] = "CMD_SET_SPP_TX_DATA",
    [CMD_REPORT_SPP_RX_DATA] = "CMD_REPORT_SPP_RX_DATA",
    [CMD_SET_BT_LOCAL_NAME] = "CMD_SET_BT_LOCAL_NAME",
    [CMD_GET_BT_LOCAL_NAME] = "CMD_GET_BT_LOCAL_NAME",
    [CMD_REPORT_BT_LOCAL_NAME] = "CMD_REPORT_BT_LOCAL_NAME",
    [CMD_GET_HOST_NAME] = "CMD_GET_HOST_NAME",
    [CMD_REPORT_HOST_NAME] = "CMD_REPORT_HOST_NAME",
    [CMD_GET_BT_MAC_ADDR] = "CMD_GET_BT_MAC_ADDR",
    [CMD_REPORT_BT_MAC_ADDR] = "CMD_REPORT_BT_MAC_ADDR",
    [CMD_GET_HOST_MAC] = "CMD_GET_HOST_MAC",
    [CMD_REPORT_HOST_MAC] = "CMD_REPORT_HOST_MAC",
    [CMD_SET_DEVICE_DISCONNECT] = "CMD_SET_DEVICE_DISCONNECT",

    [CMD_SET_DEVICE_DELETE] = "CMD_SET_DEVICE_DELETE",
    [CMD_REPORT_SPP_DISCONNECT] = "CMD_REPORT_SPP_DISCONNECT",

    [CMD_GET_DEVICE_STATUS] = "CMD_GET_DEVICE_STATUS",
    [CMD_REPORT_DEVICE_STATUS] = "CMD_REPORT_DEVICE_STATUS",
    [CMD_SET_BT_DAC] = "CMD_SET_BT_DAC",
    [CMD_GET_BT_DAC] = "CMD_GET_BT_DAC",
    [CMD_REPORT_BT_DAC] = "CMD_REPORT_BT_DAC",
    [CMD_SET_DEVICE_RECONNECT] = "CMD_SET_DEVICE_RECONNECT",

    [CMD_GET_BT_PBAP] = "CMD_GET_BT_PBAP",
    [CMD_REPORT_BT_PBAP_NAME] = "CMD_REPORT_BT_PBAP_NAME",

    [CMD_GET_BT_PBAP_PART] = "CMD_GET_BT_PBAP_PART",
    [CMD_REPORT_BT_PBAP_PART] = "CMD_REPORT_BT_PBAP_PART",

    [CMD_GET_BT_CALL_STATUS] = "CMD_GET_BT_CALL_STATUS",
    [CMD_REPORT_BT_CALL_STATUS] = "CMD_REPORT_BT_CALL_STATUS",
    [CMD_SET_BT_CALL_BACK] = "CMD_SET_BT_CALL_BACK",
    [CMD_SET_BT_CALL_STATUS] = "CMD_SET_BT_CALL_STATUS",
    [CMD_GET_BT_CALL_PHONE_NUMBER] = "CMD_GET_BT_CALL_PHONE_NUMBER",
    [CMD_REPORT_BT_CALL_PHONE_NUMBER] = "CMD_REPORT_BT_CALL_PHONE_NUMBER",

    [CMD_SET_BT_MUSIC_TRACK_DETIALS] = "CMD_SET_BT_MUSIC_TRACK_DETIALS",
    [CMD_REPORT_BT_MUSIC_TRACK_DETAILS] = "CMD_REPORT_BT_MUSIC_TRACK_DETAILS",

    [CMD_SET_BT_MUSIC] = "CMD_SET_BT_MUSIC",
    [CMD_SET_BT_FMTX_ON] = "CMD_SET_BT_FMTX_ON",
    [CMD_SET_BT_FMTX_POWER] = "CMD_SET_BT_FMTX_POWER",
    [CMD_SET_BT_FMTX_FREQUENCY] = "CMD_SET_BT_FMTX_FREQUENCY",

    [CMD_SET_BT_FMRX_ON] = "CMD_SET_BT_FMRX_ON",
    [CMD_SET_BT_FMRX_SEARCH] = "CMD_SET_BT_FMRX_SEARCH",
    [CMD_SET_BT_FMRX_SEARCH_RANGE] = "CMD_SET_BT_FMRX_SEARCH_RANGE",
    [CMD_REPORT_BT_FMRX_PLAYING_FREQUENCY] = "CMD_REPORT_BT_FMRX_PLAYING_FREQUENCY",

    [CMD_SET_BT_FMRX_DAC_OUTPUT_LR] = "CMD_SET_BT_FMRX_DAC_OUTPUT_LR",
    [CMD_SET_BT_FMRX_SEARCH_POWER] = "CMD_SET_BT_FMRX_SEARCH_POWER",
    [CMD_SET_BT_FMRX_DAC_EQ] = "CMD_SET_BT_FMRX_DAC_EQ",

    [CMD_SET_BT_DTMF_SEND] = "CMD_SET_BT_DTMF_SEND",

    [CMD_GET_HOST_DATE_TIME] = "CMD_GET_HOST_DATE_TIME",
    [CMD_REPORT_HOST_DATE_TIME] = "CMD_REPORT_HOST_DATE_TIME",

    [CMD_GET_BT_A2DP_PLAYING_STATUS] = "CMD_GET_BT_A2DP_PLAYING_STATUS",
    [CMD_REPORT_BT_A2DP_PLAYING_STATUS] = "CMD_REPORT_BT_A2DP_PLAYING_STATUS",

    [CMD_GET_BT_MUSIC_PLAYING_TIME] = "CMD_GET_BT_MUSIC_PLAYING_TIME",
    [CMD_REPORT_BT_MUSIC_PLAYING_TIME] = "CMD_REPORT_BT_MUSIC_PLAYING_TIME",

    [CMD_SET_BT_CALLING_SCO_STATUS] = "CMD_SET_BT_CALLING_SCO_STATUS",
    [CMD_GET_BT_CALLING_SCO_STATUS] = "CMD_GET_BT_CALLING_SCO_STATUS",
    [CMD_REPORT_BT_CALLING_SCO_STATUS] = "CMD_REPORT_BT_CALLING_SCO_STATUS",

    [CMD_SET_BT_CONN_PINCODE] = "CMD_SET_BT_CONN_PINCODE",
    [CMD_GET_BT_CONN_PINCODE] = "CMD_GET_BT_CONN_PINCODE",
    [CMD_REPORT_BT_CONN_PINCODE] = "CMD_REPORT_BT_CONN_PINCODE",
};

typedef struct {
    hudi_bluetooth_ab5602_cmd_id_e waiting_cmd;
    hudi_bluetooth_backdet_status_e backdet;

    bool reported_id3_title;
    bool reported_id3_artist;
    bool reported_id3_album;
    char id3_title[49];
    char id3_artist[49];
    char id3_album[49];

    pthread_mutex_t output_pbap_mutex;
    atomic_bool pbap_end;

    hudi_bluetooth_music_pos_t music_pos;

    char phone_number[50];

    hudi_bluetooth_audio_path_e audio_path;

    int dev_type;

    bool reported_search_finish;
    bool reported_sppstat;
    bool reported_devtype;
    bool spp_state;
} hudi_bluetooth_ab5602_context_t;

static hudi_bluetooth_ab5602_context_t g_ab5602_context = {
    .backdet = HUDI_BLUETOOTH_BACKDET_OFF,
    .output_pbap_mutex = PTHREAD_MUTEX_INITIALIZER,
    .pbap_end = false,

    .dev_type = -1,
};

typedef enum {
    FOT_ERR_NONE = 0x00,
    FOT_ERR_NO_UPDATA = 0x01,
    FOT_ERR_KEY = 0x02,
    FOT_ERR_FILE_FORMAT = 0x03,
    FOT_ERR_FILE_TAG = 0x04,
    FOT_ERR_FILE_DATA = 0x05,
    FOT_ERR_CRC_VERIFY = 0x06,
} ota_fot_error_e;

// new ota constants
#define SIGN_55AA                  0x55AA
#define SIGN_BYTE0                 0xAA
#define SIGN_BYTE1                 0x55
#define UPD_CMD_LEN                12
#define DATA_BLOCK_SIZE            512

typedef enum {
    CMD_CHECK_UART_UPD = 0x01,
    CMD_SEND_DATA = 0x02,
    CMD_READ_STATUS = 0x03,
} ota_cmd_e;

/* 状态 */
#define UPD_STATUS_DONE            0xFF

/* ACK 状态码 (见文档 11.3.3) */
typedef enum {
    OTA_ACK_OK        = 0,   /* 接收成功，已写入 flash */
    OTA_ACK_CRC_ERR   = 1,   /* CRC 校验失败 */
    OTA_ACK_WRITE_ERR = 2,   /* 写 flash 失败 */
    OTA_ACK_LEN_ERR   = 3,   /* 数据长度超限（超出 total_len） */
    OTA_ACK_SEQ_ERR   = 4,   /* seq 序号错误 */
} ota_ack_status_e;

typedef enum {
    HUDI_BLUETOOTH_AB5602_PARSE_AT_CMD = 0,
    HUDI_BLUETOOTH_AB5602_PARSE_OTA = 1,
} hudi_bluetooth_ab5602_parse_mode_e;

typedef enum {
    OTA_NEW_PARSE_RECVSTART = 1,
    OTA_NEW_PARSE_55AA = 2,
} hudi_bluetooth_ab5602_parse_state_e;

/* OTA 会话上下文 */
typedef struct {
    int in_progress; /* 1 = 烧录会话进行中 */
    int ota_start_ok;
    int ota_end_ok;
    int ota_abort_ok;
    hudi_bluetooth_ab5602_parse_mode_e volatile parse_mode;
    uint32_t total_len;                                  /* 声明的固件总字节数 */
    uint32_t sent_len;                                   /* 已被设备确认接收的字节数 */
    uint16_t next_seq;                                   /* 下一个待发送的包序号 */
    uint16_t last_ack_seq;                               /* 最近收到的 ACK 序号 */
    ota_ack_status_e  last_ack_status;                   /* 最近收到的 ACK 状态码 */
    ota_fot_error_e fot_error;

    uint32_t end_len; // 执行 ota_end 时蓝牙返回的长度

    uint8_t g_rxcmd_scratch[UPD_CMD_LEN];

    // pthread_mutex_t g_rxcmd_scratch_lock;

    hudi_bluetooth_ab5602_parse_state_e volatile parse_state;
} ota_context_t;
static ota_context_t g_ota_ctx = { 0 /*.g_rxcmd_scratch_lock = PTHREAD_MUTEX_INITIALIZER*/ };

static int ota_new_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count);

typedef enum {
    PBAP_IDX_NO = 0,
    PBAP_IDX_TYPE = 1,
    PBAP_IDX_NAME_LEN = 2,
    PBAP_IDX_NAME_START = 3,
} hudi_bluetooth_ab5602_pbap_data_idx_e;

#define PBAP_IDX_PHONE_NUM_LEN(name_len) (PBAP_IDX_NAME_START + name_len)
#define PBAP_IDX_PHONE_NUM_START(name_len) (PBAP_IDX_PHONE_NUM_LEN(name_len) + sizeof(uint8_t))
#define PBAP_IDX_DATE_LEN(name_len, phone_len) (PBAP_IDX_PHONE_NUM_START(name_len) + phone_len)
#define PBAP_IDX_DATE_START(name_len, phone_len) (PBAP_IDX_DATE_LEN(name_len, phone_len)+sizeof(uint8_t))

typedef enum {
    MUSIC_DETIALS_IDX_LYRIC_LEN = 0,
    MUSIC_DETIALS_IDX_LYRIC_START = 1,
} hudi_bluetooth_ab5602_music_details_data_idx_e;

#define MUSIC_DETIALS_IDX_NAME_LEN(lyric_len) (MUSIC_DETIALS_IDX_LYRIC_START + lyric_len)
#define MUSIC_DETIALS_IDX_NAME_START(lyric_len) (MUSIC_DETIALS_IDX_NAME_LEN(lyric_len) + sizeof(uint8_t))
#define MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len) (MUSIC_DETIALS_IDX_NAME_START(lyric_len) + name_len)
#define MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len) (MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len) + sizeof(uint8_t))
#define MUSIC_DETIALS_IDX_DURATION(lyric_len, name_len, album_len) (MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len)+album_len)

typedef enum {
    AB5602_APP_TASK_DUMMY = 0,
    AB5602_APP_TASK_IIS = 1,
    AB5602_APP_TASK_BT = 2,
    AB5602_APP_TASK_FMRX = 3,
    AB5602_APP_TASK_SPDIF = 4,
} hudi_bluetooth_ab5602_app_task_e;

typedef enum {
    AB5602_CALL_ANSWER = 1,
    AB5602_CALL_REJECT = 2,
} hudi_bluetooth_ab5602_answer_status_e;

typedef enum {
    AB5602_CALL_STATUS_IDLE = 1,
    AB5602_CALL_STATUS_CALL_IN = 2,
    AB5602_CALL_STATUS_CALL_OUT = 3,
    AB5602_CALL_STATUS_IN_CALL = 4,
} hudi_bluetooth_ab5602_call_status_e;

typedef enum {
    AB5602_MUSIC_CTRL_PLAY_PREV = 1,
    AB5602_MUSIC_CTRL_PLAY_NEXT = 2,
    AB5602_MUSIC_CTRL_PLAY = 3,
    AB5602_MUSIC_CTRL_PAUSE = 4,
    AB5602_MUSIC_CTRL_VOL_UP = 5,
    AB5602_MUSIC_CTRL_VOL_DOWN = 6,
} hudi_bluetooth_ab5602_music_ctrl_e;

typedef enum {
    AB5602_FMRX_DAC_OUTPUT_MONO = 0, // 单声道
    AB5602_FMRX_DAC_OUTPUT_DUAL = 1, // 双声道
} hudi_bluetooth_ab5602_fmrx_dac_output_way_e;

typedef enum {
    AB5602_FMRX_DAC_EQ_CLASSICAL = 1,  // 古典
    AB5602_FMRX_DAC_EQ_POP       = 2,  // 流行
    AB5602_FMRX_DAC_EQ_ROCK      = 3,  // 摇滚
    AB5602_FMRX_DAC_EQ_JAZZ      = 4,  // 爵士
    AB5602_FMRX_DAC_EQ_KNOCK     = 5,  // 敲打
} hudi_bluetooth_ab5602_fmrx_dac_eq_mode_e;

typedef enum {
    AB5602_PBAP_ITEM_TYPE_NAME = 0,
    AB5602_PBAP_ITEM_TYPE_DIAL = 1,
    AB5602_PBAP_ITEM_TYPE_ANSWERED = 2,
    AB5602_PBAP_ITEM_TYPE_MISSED = 3,
    AB5602_BPAP_ITEM_END = 255,
} hudi_bluetooth_ab5602_pbap_item_type_e;

typedef enum {
    AB5602_A2DP_STATUS_INITING    = 0x2A,  //! @brief 正在初始化
    AB5602_A2DP_STATUS_WAITING    = 0x2B,  //! @brief 等待连接
    AB5602_A2DP_STATUS_RECONN     = 0x2C,  //! @brief 正在回连
    AB5602_A2DP_STATUS_IDLE       = 0x2D,  //! @brief 已连接、没有电话和音乐活动
    AB5602_A2DP_STATUS_IN_CALL    = 0x2E,  //! @brief 正在播放电话
    AB5602_A2DP_STATUS_STREAMING  = 0x2F,  //! @brief 正在播放音乐
} hudi_bluetooth_ab5602_a2dp_playing_status_e;

typedef enum {
    AB5602_CALLING_SCO_STATUS_DISCONNECTED = 0,
    AB5602_CALLING_SCO_STATUS_CONNECTED,
} hudi_bluetooth_ab5602_calling_sco_status_e;

typedef enum {
    AB5602_RFCOM_CONNECT_MODE_BLUETOOTH = 0,
    AB5602_RFCOM_CONNECT_MODE_CARPLAY,
    AB5602_RFCOM_CONNECT_MODE_ANDROID_AUTO,
    AB5602_RFCOM_CONNECT_MODE_CARLIFE,	//开启主动连接carlife(手机连接前调用)
    AB5602_RFCOM_CONNECT_MODE_HICAR,
    AB5602_RFCOM_CONNECT_MODE_CARLINK,
} hudi_bluetooth_ab5602_rfcom_connect_mode_e;

typedef struct __attribute__((packed)) {
    uint16_t year;  // 4位年份，如2026
    uint8_t month;  // 1-12
    uint8_t day;   // 1-31
    uint8_t hour;   // 0-23
    uint8_t minute;  // 0-59
    uint8_t second;  // 0-59
} hudi_bluetooth_ab5602_date_time_t;

typedef struct __attribute__((packed)) {
    uint16_t total_time;
    uint16_t current_time;
} hudi_bluetooth_ab5602_music_playing_time_t;

typedef struct {
    int voltage_min;
    int voltage_max;
    int keycode;
} ab5602_adckey_map_t;

typedef struct {
    int pinpad_lineout_det;
    int pinset_lineout_det;

    int pinpad_lcd_backlight;
    int pinset_lcd_backlight;

    int wifien_gpios;
    int wifien_gpios_value;

    int mute_gpios;
    int mute_gpios_value;
    /* DTS 可选 baudrate；0 表示使用 m_ab5602_module_inst 默认（与模块固件一致，常见 115200） */
    int uart_baudrate;
    int adckey_num;
    ab5602_adckey_map_t adckey_array[BLUETOOTH_ADCKEY_MAX_NUM];
    int adckey2_num;
    ab5602_adckey_map_t adckey2_array[BLUETOOTH_ADCKEY_MAX_NUM];
} ab5602_dts_resource_t;

static ab5602_dts_resource_t m_ab5602_dts_res = {0};

#ifdef __HCRTOS__

#include <kernel/completion.h>
#include <kernel/lib/fdt_api.h>

static int _hudi_bluetooth_ab5602_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int np = fdt_node_probe_by_path("/hcrtos/bluetooth");
    if (np < 0)
    {
        return ret;
    }
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 0, (u32 *)&m_ab5602_dts_res.pinpad_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 1, (u32 *)&m_ab5602_dts_res.pinset_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 0, (u32 *)&m_ab5602_dts_res.pinpad_lcd_backlight);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 1, (u32 *)&m_ab5602_dts_res.pinset_lcd_backlight);
    fdt_get_property_u_32_index(np, "wifien-gpios", 0, (u32 *)&m_ab5602_dts_res.wifien_gpios);
    fdt_get_property_u_32_index(np, "wifien-gpios", 1, (u32 *)&m_ab5602_dts_res.wifien_gpios_value);
    fdt_get_property_u_32_index(np, "mute-gpios", 0, (u32 *)&m_ab5602_dts_res.mute_gpios);
    fdt_get_property_u_32_index(np, "mute-gpios", 1, (u32 *)&m_ab5602_dts_res.mute_gpios_value);

    m_ab5602_dts_res.uart_baudrate = 0;
    {
        u32 br = 0;
        if (fdt_get_property_u_32_index(np, "baudrate", 0, &br) == 0 && br >= 9600u)
            m_ab5602_dts_res.uart_baudrate = (int)br;
    }
    {
        u32 an = 0;
        if (fdt_get_property_u_32_index(np, "adckey-num", 0, &an) == 0)
            m_ab5602_dts_res.adckey_num = (int)an;
        else
            m_ab5602_dts_res.adckey_num = 0;
        if (m_ab5602_dts_res.adckey_num > BLUETOOTH_ADCKEY_MAX_NUM)
            m_ab5602_dts_res.adckey_num = BLUETOOTH_ADCKEY_MAX_NUM;
        if (m_ab5602_dts_res.adckey_num > 0)
            fdt_get_property_u_32_array(np, "adckey-map", (u32 *)m_ab5602_dts_res.adckey_array,
                                        m_ab5602_dts_res.adckey_num * 3);
    }
    {
        u32 a2 = 0;
        if (fdt_get_property_u_32_index(np, "adckey2-num", 0, &a2) == 0)
            m_ab5602_dts_res.adckey2_num = (int)a2;
        else
            m_ab5602_dts_res.adckey2_num = 0;
        if (m_ab5602_dts_res.adckey2_num > BLUETOOTH_ADCKEY_MAX_NUM)
            m_ab5602_dts_res.adckey2_num = BLUETOOTH_ADCKEY_MAX_NUM;
        if (m_ab5602_dts_res.adckey2_num > 0)
            fdt_get_property_u_32_array(np, "adckey2-map", (u32 *)m_ab5602_dts_res.adckey2_array,
                                        m_ab5602_dts_res.adckey2_num * 3);
    }
    inst->dts_res.priv = &m_ab5602_dts_res;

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

static int _hudi_bluetooth_ab5602_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    m_ab5602_dts_res.pinpad_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 0);
    m_ab5602_dts_res.pinset_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 1);
    m_ab5602_dts_res.pinpad_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 0);
    m_ab5602_dts_res.pinset_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 1);
    m_ab5602_dts_res.wifien_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 0);
    m_ab5602_dts_res.wifien_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 1);
    m_ab5602_dts_res.mute_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 0);
    m_ab5602_dts_res.mute_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 1);

    m_ab5602_dts_res.uart_baudrate = 0;
    {
        int br = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "baudrate");
        if (br >= 9600)
            m_ab5602_dts_res.uart_baudrate = br;
    }

    m_ab5602_dts_res.adckey_num = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "adckey-num");
    if (m_ab5602_dts_res.adckey_num > BLUETOOTH_ADCKEY_MAX_NUM)
        m_ab5602_dts_res.adckey_num = BLUETOOTH_ADCKEY_MAX_NUM;
    if (m_ab5602_dts_res.adckey_num > 0) {
        int i;
        for (i = 0; i < m_ab5602_dts_res.adckey_num; i++) {
            m_ab5602_dts_res.adckey_array[i].voltage_min =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3);
            m_ab5602_dts_res.adckey_array[i].voltage_max =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3 + 1);
            m_ab5602_dts_res.adckey_array[i].keycode =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3 + 2);
        }
    }
    m_ab5602_dts_res.adckey2_num = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "adckey2-num");
    if (m_ab5602_dts_res.adckey2_num > BLUETOOTH_ADCKEY_MAX_NUM)
        m_ab5602_dts_res.adckey2_num = BLUETOOTH_ADCKEY_MAX_NUM;
    if (m_ab5602_dts_res.adckey2_num > 0) {
        int j;
        for (j = 0; j < m_ab5602_dts_res.adckey2_num; j++) {
            m_ab5602_dts_res.adckey2_array[j].voltage_min =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3);
            m_ab5602_dts_res.adckey2_array[j].voltage_max =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3 + 1);
            m_ab5602_dts_res.adckey2_array[j].keycode =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3 + 2);
        }
    }
    inst->dts_res.priv = &m_ab5602_dts_res;

    return 0;
}

#endif
static int ab5602_adckey_lookup_mv(const ab5602_adckey_map_t *arr, int n, uint16_t mv)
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
static void ab5602_adc_voltage_fill_dts_map(hudi_bluetooth_adc_voltage_t *adc_voltage)
{
    int r = -1;
    uint8_t pin = adc_voltage->adc_pin;
    uint16_t mv = adc_voltage->voltage_mv;
    adc_voltage->dts_map_code = 0;
    if (mv > 900)
        return;
    if ((pin == 0x25 || pin == 0x14) && m_ab5602_dts_res.adckey_num > 0)
        r = ab5602_adckey_lookup_mv(m_ab5602_dts_res.adckey_array, m_ab5602_dts_res.adckey_num, mv);
    else if ((pin == 0x16 || pin == 22) && m_ab5602_dts_res.adckey2_num > 0)
        r = ab5602_adckey_lookup_mv(m_ab5602_dts_res.adckey2_array, m_ab5602_dts_res.adckey2_num, mv);
    if (r > 0 && r <= 65535)
        adc_voltage->dts_map_code = (uint16_t)r;
}

typedef int (*hccast_api_hid_desc_get)(int type, char **data, int *len);
static hccast_api_hid_desc_get g_hid_desc_get = NULL;

static inline hudi_bluetooth_date_time_t ab5602_date_time_to_date_time(const hudi_bluetooth_ab5602_date_time_t* from)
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

static inline hudi_bluetooth_music_playing_time_t ab5602_music_playing_time_to_music_playing_time(const hudi_bluetooth_ab5602_music_playing_time_t* from) {
    hudi_bluetooth_music_playing_time_t t = { 0 };
    t.total_time = from->total_time;
    t.current_time = from->current_time;
    return t;
}

static inline int map_calling_sco_status(hudi_bluetooth_ab5602_calling_sco_status_e s)
{
    switch (s)
    {
    default:
        return -1;
        break;
    case AB5602_CALLING_SCO_STATUS_DISCONNECTED:
        return HUDI_BLUETOOTH_CALLING_SCO_STATUS_DISCONNECTED;
        break;
    case AB5602_CALLING_SCO_STATUS_CONNECTED:
        return HUDI_BLUETOOTH_CALLING_SCO_STATUS_CONNECTED;
        break;
    }

    return -1;
}

static inline int map_pbap_type(hudi_bluetooth_ab5602_pbap_item_type_e t)
{
    switch (t) {
    default:
        return -1;
        break;
    case AB5602_PBAP_ITEM_TYPE_NAME:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME;
        break;
    case AB5602_PBAP_ITEM_TYPE_DIAL:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_DIAL;
        break;
    case AB5602_PBAP_ITEM_TYPE_ANSWERED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_ANSWERED;
        break;
    case AB5602_PBAP_ITEM_TYPE_MISSED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_MISSED;
        break;
    }

    return -1;
}

static inline int map_call_status(hudi_bluetooth_ab5602_call_status_e task) {
    switch (task) {
    case AB5602_CALL_STATUS_IDLE:
        return HUDI_BLUETOOTH_CALL_STATUS_IDLE;
        break;
    case AB5602_CALL_STATUS_CALL_IN:
        return HUDI_BLUETOOTH_CALL_STATUS_CALL_IN;
        break;
    case AB5602_CALL_STATUS_CALL_OUT:
        return HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT;
        break;
    case AB5602_CALL_STATUS_IN_CALL:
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
        return AB5602_MUSIC_CTRL_PLAY_PREV;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_NEXT:
        return AB5602_MUSIC_CTRL_PLAY_NEXT;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY:
        return AB5602_MUSIC_CTRL_PLAY;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PAUSE:
        return AB5602_MUSIC_CTRL_PAUSE;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_UP:
        return AB5602_MUSIC_CTRL_VOL_UP;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_DOWN:
        return AB5602_MUSIC_CTRL_VOL_DOWN;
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
        return AB5602_FMRX_DAC_OUTPUT_MONO;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_OUTPUT_DUAL:
        return AB5602_FMRX_DAC_OUTPUT_DUAL;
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
        return AB5602_FMRX_DAC_EQ_CLASSICAL;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_POP:
        return AB5602_FMRX_DAC_EQ_POP;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_ROCK:
        return AB5602_FMRX_DAC_EQ_ROCK;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_JAZZ:
        return AB5602_FMRX_DAC_EQ_JAZZ;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_KNOCK:
        return AB5602_FMRX_DAC_EQ_KNOCK;
        break;
    }

    return -1;
}

static inline int map_a2dp_status(hudi_bluetooth_ab5602_a2dp_playing_status_e t)
{
    switch (t) {
    default:
        return -1;
        break;
    case AB5602_A2DP_STATUS_INITING:
        return HUDI_BLUETOOTH_A2DP_STATUS_INITING;
        break;
    case AB5602_A2DP_STATUS_WAITING:
        return HUDI_BLUETOOTH_A2DP_STATUS_WAITING;
        break;
    case AB5602_A2DP_STATUS_RECONN:
        return HUDI_BLUETOOTH_A2DP_STATUS_RECONN;
        break;
    case AB5602_A2DP_STATUS_IDLE:
        return HUDI_BLUETOOTH_A2DP_STATUS_IDLE;
        break;
    case AB5602_A2DP_STATUS_IN_CALL:
        return HUDI_BLUETOOTH_A2DP_STATUS_IN_CALL;
        break;
    case AB5602_A2DP_STATUS_STREAMING:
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
    unsigned char   cmd_value[AB5602_FRAME_CMD_BUFFER_SIZE];
    unsigned short  checksum;
} hudi_bluetooth_ab5602_frame_t;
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
    uint8_t cmd_value[AB5602_FRAME_CMD_BUFFER_SIZE];
    uint16_t checksum;
} hudi_bluetooth_ab5602_frame_t;

static hudi_bluetooth_ab5602_frame_t g_ab5602_tx_frame;
static char g_ab5602_tx_buf[AB5602_PROTOCOL_FRAME_SIZE];

static void _hudi_bluetooth_ab5602_checksum_calc(hudi_bluetooth_ab5602_frame_t *frame)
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

static int _hudi_bluetooth_ab5602_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ab5602_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ab5602_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < AB5602_MIN_FRMAE_SIZE)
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

    if (frame.frame_len < AB5602_MIN_FRMAE_SIZE || frame.frame_len > AB5602_PROTOCOL_FRAME_SIZE)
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

    if(frame.cmd_len > (frame.frame_len - AB5602_MIN_FRMAE_SIZE)) {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }
    memcpy(frame.cmd_value, offset, frame.cmd_len);
    offset += frame.cmd_len;
    _hudi_bluetooth_ab5602_checksum_calc(&frame);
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

static int _hudi_bluetooth_ab5602_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ab5602_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ab5602_frame_fmt_package(char *buf, int len, hudi_bluetooth_ab5602_frame_t *frame)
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
    _hudi_bluetooth_ab5602_checksum_calc(frame);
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

static void _hudi_bluetooth_ab5602_extio_preproc(hudi_handle handle, hudi_bluetooth_ab5602_frame_t* frame)
{
    // TODO;
    hudi_bluetooth_status_e status = 0;
    int pinpad = frame->cmd_value[0];
    int value = frame->cmd_value[1];
    if (pinpad == m_ab5602_dts_res.pinpad_lineout_det) 
    {
        hudi_bluetooth_status_get(handle, &status);
        if (status == HUDI_BLUETOOTH_STATUS_CONNECTED) 
            return;

        int mute_prop = 1;
        /* mute polarity. mute enable is hight level */
        /* When btModule Lineout inserted, Pinpad io will pull down  */
        if (!value) {
            /* mute loudspeaker. earphone sound output */ 
            hudi_bluetooth_extio_output(handle, m_ab5602_dts_res.mute_gpios, mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout insert. LoudSpeaker mute\n");
        } else {
            hudi_bluetooth_extio_output(handle, m_ab5602_dts_res.mute_gpios, !mute_prop);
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

static int dump_buf_content_hex(const char* func, int line, const char* msg, const char* buf, int len)
{
    if (func != NULL) {
        printf("[%s: %d] dump %d, %s: \n", func, line, len, msg);
    }
    else {
        printf("dump %d, %s: \n", len, msg);
    }

    for (int i = 0; i < len; ++i) {
        if (i % 16 == 0 && func != NULL) {
            printf("[%s: %d] ", func, line);
        }
        printf("0x%02x, ", ((const uint8_t* )buf)[i]);
        if ((i + 1) % 16 == 0) {
            printf("\n");
        }
    }
    printf("\n");

    return 0;
}

#include <ctype.h>
static int print_buf_content1(const char* func, int line, const char* msg, const char* buf, int len) {
    (void)func;
    (void)line;
    printf(" dump %d, %s: \r\n", len, msg);
    for (int i = 0;i < len;++i) {
        if (isprint(buf[i]))
            putchar(buf[i]);
        else
            putchar('.');
    }
    printf("\r\n");
    return 0;
}

static int _hudi_bluetooth_ab5602_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int name_len = 0;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ab5602_frame_t frame = {0};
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

    ret = _hudi_bluetooth_ab5602_proto_framecheck(buf, len);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Protocol frame check error\n");
        return ret;
    }

    ret = _hudi_bluetooth_ab5602_frame_fmt_package(buf, len, &frame);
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
                if (g_ab5602_context.waiting_cmd == CMD_SET_BT_START_UART_UPDATE) {
                    hudi_log(HUDI_LL_NOTICE, "switch to ota mode\r\n");
                    g_ota_ctx.parse_state = OTA_NEW_PARSE_RECVSTART;
                    g_ota_ctx.parse_mode = HUDI_BLUETOOTH_AB5602_PARSE_OTA;
                }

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
            dump_buf_content_hex(__func__, __LINE__, "spp connect", spp_packet.data, spp_packet.len);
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
            dump_buf_content_hex(__func__, __LINE__, "spp rx", spp_packet.data, spp_packet.len);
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

            if (type == AB5602_BPAP_ITEM_END)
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
            hudi_bluetooth_ab5602_date_time_t date_time = { 0 };
            int need_notify = frame.cmd_value[0];
            memcpy(&date_time, &frame.cmd_value[1], sizeof(date_time));
            module->date_time = ab5602_date_time_to_date_time(&date_time);
            if (need_notify) {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DATE_TIME_UPDATE, (void*)&module->date_time, user_data);
            }
            break;
        }

        case CMD_REPORT_BT_MUSIC_PLAYING_TIME:
        {
            hudi_bluetooth_ab5602_music_playing_time_t music_playing_time = { 0 };
            memcpy(&music_playing_time, frame.cmd_value, sizeof(music_playing_time));
            module->music_playing_time = ab5602_music_playing_time_to_music_playing_time(&music_playing_time);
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
                     "[AB5602] CMD 0x32 GPI: %02x %02x %02x (lvl=%u) -> notify\n",
                     (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1],
                     (unsigned)frame.cmd_value[2], (unsigned)input_pinset->value);
                printf("[AB5602] 0x32 GPI %02x %02x %02x lvl=%u\n",
                       (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1],
                       (unsigned)frame.cmd_value[2], (unsigned)input_pinset->value);
            } else {
                hudi_log(HUDI_LL_NOTICE,
                     "[AB5602] CMD 0x32 GPI: pin=0x%02x lvl=0x%02x (ex: PC4 pin=0x24) -> notify\n",
                     (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1]);
                printf("[AB5602] 0x32 GPI pin=0x%02x lvl=0x%02x\n",
                       (unsigned)frame.cmd_value[0], (unsigned)frame.cmd_value[1]);
            }
            _hudi_bluetooth_ab5602_extio_preproc(handle, &frame);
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
        case CMD_REPORT_BT_POWER_ON: {
            if (frame.cmd_len != 1) {
                hudi_log(HUDI_LL_ERROR, "invalid power on/off report!\r\n");
            }

            uint8_t v = frame.cmd_value[0];
            if (v == 0) {
                hudi_log(HUDI_LL_INFO, "POWER OFF!\r\n");
            }
            else {
                hudi_log(HUDI_LL_INFO, "POWER ON!\r\n");
            }
            break;
        }

        case CMD_REPORT_BT_BACKDET: {
            if (frame.cmd_len != 1) {
                hudi_log(HUDI_LL_ERROR, "invalid backdet report!\r\n");
            }

            uint8_t v = frame.cmd_value[0];
            hudi_bluetooth_backdet_status_e onoff = HUDI_BLUETOOTH_BACKDET_OFF;

            switch (v) {
            case 0:
                onoff = HUDI_BLUETOOTH_BACKDET_ON;
                break;
            case 1:
                onoff = HUDI_BLUETOOTH_BACKDET_OFF;
                break;
            default:
                hudi_log(HUDI_LL_WARNING, "invalid backdet value: %d\r\n", v);
            }

            module->backdet = onoff;
            g_ab5602_context.backdet = module->backdet;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_BACKDET, (void*)(uintptr_t)module->backdet, user_data);
            hudi_log(HUDI_LL_DEBUG, "backdet: %d\r\n", module->backdet);
            break;
        }

        case CMD_REPORT_BT_KEYSTATE: {
            if (frame.cmd_len != 1) {
                hudi_log(HUDI_LL_ERROR, "invalid backdet report!\r\n");
            }

            int state = frame.cmd_value[0];
            if (state < 0 || state > 3)
                break;
            hudi_bluetooth_input_event_t key_event = { 0 };
            key_event.type = EV_KEY;
            if (state == 1) {
                key_event.code = KEY_POWER;
            }
            else if (state == 2) {
                key_event.code = KEY_HOME;
            }
            else {
                key_event.code = KEY_POWER;
            }
            key_event.value = state;
            hudi_bluetooth_input_event_send(key_event);
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_INPUT_EVENT, (void*)&key_event, user_data);
            break;
        }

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
static int hudi_bluetooth_ab5602_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
{
    if (g_ota_ctx.parse_mode == HUDI_BLUETOOTH_AB5602_PARSE_OTA) {
        // dump_buf_content_hex(__func__, __LINE__, "ota", buf, len);
        return ota_new_proto_parse(handle, buf, len, parsed_count);
    }
    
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

        ret = _hudi_bluetooth_ab5602_frame_parse(handle, buf, buf_len);

        /* ret < 0  frame parse error, parsed n byte or parsed n frame and last n byte */

        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ab5602_proto_resync(buf, buf_len);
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
                printf("AB5602 PARSE OK[%d]: ", frame_len);
                for (i = 0; i < frame_len; i++)
                {
                    printf("%02x ", (unsigned char)buf[i]);
                }
                printf("\n");
            }
            else if (ret == 3)
            {
                printf("AB5602 PARSE DROP[%d]: ", frame_len);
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

        if (g_ota_ctx.parse_mode == HUDI_BLUETOOTH_AB5602_PARSE_OTA) {
            hudi_log(HUDI_LL_NOTICE, "return enter ota\r\n");
            break;
        }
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
static int _hudi_bluetooth_ab5602_frame_fmt_parse2buf(hudi_bluetooth_ab5602_frame_t *frame, char *buf)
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


static int _hudi_bluetooth_ab5602_proto_write(hudi_handle handle, hudi_bluetooth_ab5602_cmd_id_e proto_cmd, const char* cmd_value, int cmd_len)
{
    char *buf = g_ab5602_tx_buf;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_ab5602_frame_t *frame = &g_ab5602_tx_frame;
    int ret = -1;

    if (cmd_len < 0 || cmd_len > AB5602_FRAME_CMD_BUFFER_SIZE)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol invalid cmd_len %d\n", cmd_len);
        return -1;
    }

    memset(frame, 0, sizeof(*frame));
    memset(buf, 0, AB5602_PROTOCOL_FRAME_SIZE);

    frame->frame_head = 0xac69;
    frame->cmd_len = cmd_len;
    frame->frame_len = AB5602_MIN_FRMAE_SIZE + frame->cmd_len;
    frame->frame_id = 0x00;
    if (cmd_value)
    {
        memcpy(frame->cmd_value, cmd_value, frame->cmd_len);
    }
    frame->cmd_id = proto_cmd;
    _hudi_bluetooth_ab5602_checksum_calc(frame);

    _hudi_bluetooth_ab5602_frame_fmt_parse2buf(frame, buf);

#if 0
    printf("tx_buf:");
    for (int i = 0; i < frame->frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
    ret = hudi_bluetooth_write(handle, (uint8_t *)buf, frame->frame_len);
    return ret;

}

static int _hudi_bluetooth_ab5602_proto_write_with_response(hudi_handle handle, hudi_bluetooth_ab5602_cmd_id_e proto_cmd, const char* cmd_value, int cmd_len)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    g_ab5602_context.waiting_cmd = proto_cmd;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, proto_cmd, cmd_value, cmd_len);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd %s write error\n", g_cmd_names[proto_cmd]);
        return ret;
    }

    if (proto_cmd == CMD_SET_SPP_TX_DATA) {
        ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT * 2);
    } else {
        ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    }
    if (ret != 0)
    {
        g_ab5602_context.waiting_cmd = 0;
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd %s(%x) response timeout\n", g_cmd_names[proto_cmd], proto_cmd);
        return -1;
    }

    g_ab5602_context.waiting_cmd = 0;
    ret = inst->module->ret_code;
    inst->module->sync_flag = 0;
    return ret;
}

static int hudi_bluetooth_ab5602_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    //blue_handle = (hudi_bluetooth_instance_t *)handle;

    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_RF_ON, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_RF_OFF, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

#if 1
static int hudi_bluetooth_ab5602_firmware_ver_get(hudi_handle handle, char *fw)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_VERSION, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(fw, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *sta = inst->module->status;
    ret = inst->module->ret_code;
    return ret;
}



#endif



static int hudi_bluetooth_ab5602_spp_write(hudi_handle handle, char *data, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    int rest = size;
    char* cur = data;
    while (rest > 0) {
        uint8_t buf[32] = { 0 };
        int send_len = rest < (int)sizeof(buf) ? rest : (int)sizeof(buf);
        memcpy(buf, cur, send_len);

        // dump_buf_content_hex(__func__, __LINE__, "spp tx", buf, send_len);
        int i = 0;
        for (;i < 3; ++i) {
            ret = _hudi_bluetooth_ab5602_proto_write_with_response(handle, CMD_SET_SPP_TX_DATA, buf, send_len);
            if (ret < 0) {
                hudi_log(HUDI_LL_ERROR, "AB5602 spp write error %d\n", __LINE__);
                return ret;
            }

            if (ret == ACK_ERR_CMD_CONNECT_EXECUTE) {
                usleep(100 * 1000);
                continue;
            }

            if (ret != 0) {
                hudi_log(HUDI_LL_ERROR, "AB5602 spp ack error %d\n", ret);
                return ret;
            }

            break;
        }

        if (i >= 3) {
            hudi_log(HUDI_LL_ERROR, "AB5602 retry too much times, abort %d\n", __LINE__);
            return -1;
        }

        if (ret != 0) {
            hudi_log(HUDI_LL_ERROR, "AB5602 spp write error %d\n", __LINE__);
            return ret;
        }

        rest -= send_len;
        cur += send_len;
        usleep(20 * 1000);
    }

#if 0
    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }
    ret = inst->module->ret_code;
#endif

    return ret;
}

static int hudi_bluetooth_ab5602_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_LOCAL_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_LOCAL_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_mac_addr_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_MAC_ADDR, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(addr, inst->module->mac_addr, sizeof(inst->module->mac_addr));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ab5602_host_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_HOST_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->host_name, sizeof(inst->module->host_name));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ab5602_host_mac_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_HOST_MAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(addr, inst->module->host_mac, sizeof(inst->module->host_mac));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ab5602_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_DEVICE_DISCONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ab5602_reconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_DEVICE_RECONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ab5602_ignore(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_DEVICE_DELETE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int map_bluetooth_app_task(hudi_bluetooth_app_task_e task)
{
    switch (task) {
    case HUDI_BLUETOOTH_APP_TASK_DUMMY:
        return AB5602_APP_TASK_DUMMY;
    case HUDI_BLUETOOTH_APP_TASK_IIS:
        return AB5602_APP_TASK_IIS;
    case HUDI_BLUETOOTH_APP_TASK_BT:
        return AB5602_APP_TASK_BT;
    case HUDI_BLUETOOTH_APP_TASK_FMRX:
        return AB5602_APP_TASK_FMRX;
    case HUDI_BLUETOOTH_APP_TASK_SPDIF:
        return AB5602_APP_TASK_SPDIF;
    default:
        return -1;
    }

    return -1;
}

static int hudi_bluetooth_ab5602_app_task_set(hudi_handle handle, hudi_bluetooth_app_task_e task)
{
    int ret = -1;
    int t = map_bluetooth_app_task(task);
    if (t < 0)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    char cmd_value[1] = { t };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_APP_TASK, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_dac_set(hudi_handle handle, uint8_t dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 0;
    dac = dac / 3 >= AB5602_MAX_DAC_RANGE ? AB5602_MAX_DAC_RANGE : dac / 3;
    char cmd_value[1] = { dac };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_DAC, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    // ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    // if (ret != 0)
    // {
    //     hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
    //     return ret;
    // }

    // ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_dac_get(hudi_handle handle, int *dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_DAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *dac = inst->module->dac;
    ret = inst->module->ret_code;
    return ret;
}

/* 与 AC6956CGX 类似：音量走 DAC 增益命令，避免 hsvc 调 volume 时接口为空 */
static int hudi_bluetooth_ab5602_volume_set(hudi_handle handle, int vol)
{
    if (vol < 0)
        vol = 0;
    return hudi_bluetooth_ab5602_dac_set(handle, (uint8_t)vol);
}

static int hudi_bluetooth_ab5602_volume_get(hudi_handle handle, int *vol)
{
    if (!vol)
        return -1;
    return hudi_bluetooth_ab5602_dac_get(handle, vol);
}

static int hudi_bluetooth_ab5602_dial_back(hudi_handle handle, size_t len, const char *number) {
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_CALL_BACK, number, len);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e* status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_CALL_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);

    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);

        return ret;
    }

    *status = inst->module->call_status;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_call_answer(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { AB5602_CALL_ANSWER };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_CALL_STATUS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_call_reject(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { AB5602_CALL_REJECT };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_CALL_STATUS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_report_music_track_detials_enabled_set(hudi_handle handle, bool enabled)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { enabled ? 1 : 0 };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_MUSIC_TRACK_DETIALS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_music_play_ctrl(hudi_handle handle, hudi_bluetooth_music_ctrl_e ctrl)
{
    int ret = -1;
    int c = map_music_ctrl(ctrl);
    if (c == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { c };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_MUSIC, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmtx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { on ? 1 : 0 };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMTX_ON, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmrx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { on ? 1 : 0 };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMRX_ON, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmrx_search(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMRX_SEARCH, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmtx_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { power };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMTX_POWER, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmrx_dac_output_lr_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_output_way_e output)
{
    int ret = -1;
    int i = map_fmrx_dac_output_lr(output);
    if (i == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { i };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMRX_DAC_OUTPUT_LR, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmrx_search_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { power };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMRX_SEARCH_POWER, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmrx_dac_eq_mode_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode)
{
    int ret = -1;
    int i = map_fmrx_dac_eq_mode(mode);
    if (i == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { i };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMRX_DAC_EQ, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int hudi_bluetooth_ab5602_pbap_get(hudi_handle handle,
    hudi_bluetooth_ab5602_cmd_id_e cmd,
    hudi_bluetooth_pbap_list_t* l) {
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    inst->module->pbap_list = l;

    atomic_store(&g_pbap_end, false);
    ret = _hudi_bluetooth_ab5602_proto_write(handle, cmd, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write cmd: %d error\n", cmd);
        inst->module->pbap_list = NULL;
        return ret;
    }

    while (!atomic_load(&g_pbap_end))
    {
        ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_PBAP_ACK_TIMEOUT);
        if (ret != 0) {
            output_pbap_lock();
            inst->module->pbap_list = NULL;
            output_pbap_unlock();
            break;
        }
    }

    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd: %d response timeout \n", cmd);
        return ret;
    }

    inst->module->pbap_list = NULL;
    ret = inst->module->ret_code;
    inst->module->sync_flag = 0;
    return ret;
}

static int hudi_bluetooth_ab5602_pbap_name_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    return hudi_bluetooth_ab5602_pbap_get(handle, CMD_GET_BT_PBAP, l);
}

static int hudi_bluetooth_ab5602_pbap_part_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    return hudi_bluetooth_ab5602_pbap_get(handle, CMD_GET_BT_PBAP_PART, l);
}

static int hudi_bluetooth_ab5602_phone_number_get(hudi_handle handle, hudi_bluetooth_phone_number_t** out)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_CALL_PHONE_NUMBER, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_fmtx_frequency_set(hudi_handle handle, uint16_t frequency)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { 0 };
    memcpy(cmd_value, &frequency, sizeof(frequency));

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMTX_FREQUENCY, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_reboot(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_RESET, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_fmrx_search_range_set(hudi_handle handle, uint16_t lower, uint16_t upper)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[4] = { 0 };
    memcpy(&cmd_value[0], &lower, sizeof(lower));
    memcpy(&cmd_value[sizeof(lower)], &upper, sizeof(upper));

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_FMRX_SEARCH_RANGE, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_dtmf_send(hudi_handle handle, char ch)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { ch };

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_DTMF_SEND, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_host_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date_time)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_HOST_DATE_TIME, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_PBAP_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *date_time = inst->module->date_time;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_a2dp_playing_status_get(hudi_handle handle, hudi_bluetooth_a2dp_playing_status_e* s)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_A2DP_PLAYING_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *s = inst->module->a2dp_playing_status;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_music_playing_time_get(hudi_handle handle, hudi_bluetooth_music_playing_time_t* t)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_MUSIC_PLAYING_TIME, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *t = inst->module->music_playing_time;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_calling_sco_status_set(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_CALLING_SCO_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_calling_sco_status_get(hudi_handle handle, hudi_bluetooth_calling_sco_status_e* s)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_CALLING_SCO_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *s = inst->module->calling_sco_status;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_pincode_set(hudi_handle handle, const hudi_bluetooth_pincode_t* p)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_CONN_PINCODE, p->pin, sizeof(p->pin));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_pincode_get(hudi_handle handle, hudi_bluetooth_pincode_t* p)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_CONN_PINCODE, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *p = inst->module->pincode;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_extio_func_set(hudi_handle handle, int pinpad, hudi_bluetooth_extio_func_e func)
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
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_PIN_FUNCTION, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_extio_output(hudi_handle handle, int pinpad, int value)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { (uint8_t)pinpad, (uint8_t)value };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_GPO_POL, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_extio_pwm_set(hudi_handle handle, int pinpad, int freq, int duty)
{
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
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_PWM_PARAM, cmd_value_freq, sizeof(cmd_value_freq));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    if (ret < 0)
        return ret;

    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_PWM_PARAM, cmd_value_duty, sizeof(cmd_value_duty));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static void *_hudi_bluetooth_ab5602_status_check_task(void *param)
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
    pthread_create(&id, &attr,_hudi_bluetooth_ab5602_status_check_task, (void*)handle);
    pthread_attr_destroy(&attr);

    return 0;
}

static int hudi_bluetooth_ab5602_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
{
    int ret = -1;
    int type = -1, len;
    char *desc_data = NULL;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    if (inst->module->desc_type == (int)disc_type)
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

    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_DESCRIPTOR, desc_data, len);

    inst->module->desc_type = disc_type;
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ab5602_hid_msg_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ab5602_hid_msg_set_async(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    return ret ;
}

static int hudi_bluetooth_ab5602_hid_devname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_DEVICE_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ab5602_hid_devname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_HID_DEVICE_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_hid_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_RADIO_FREQ_START, NULL, 0);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_hid_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_RADIO_FREQ_STOP, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret ;
}

static int hudi_bluetooth_ab5602_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_HID_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *status = inst->module->hid_status;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_factory_set(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_FACTORY_SETTING, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_hid_device_delete(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_DELETE_DEVICE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_hid_battery_level_get(hudi_handle handle, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_HID_BATTERY_LEVEL, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *value = inst->module->battery_level;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ab5602_hid_device_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_HID_DEVICE_DISCONNECT , NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int map_rf_com_connect_mode(hudi_bluetooth_rfcom_connect_mode_e mode)
{
    switch (mode) {
    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_BLUETOOTH:
        return AB5602_RFCOM_CONNECT_MODE_BLUETOOTH;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARPLAY:
        return AB5602_RFCOM_CONNECT_MODE_CARPLAY;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_ANDROID_AUTO:
        return AB5602_RFCOM_CONNECT_MODE_ANDROID_AUTO;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLIFE:
        return AB5602_RFCOM_CONNECT_MODE_CARLIFE;
        break;

    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_HICAR:
        return AB5602_RFCOM_CONNECT_MODE_HICAR;
        break;
    case HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLINK:
        return AB5602_RFCOM_CONNECT_MODE_CARLINK;
        break;
    }

    return -1;
}

static int hudi_bluetooth_ab5602_rfcom_connect_mode_set(hudi_handle handle, hudi_bluetooth_rfcom_connect_mode_e mode)
{
    int ret = -1;

    int v = map_rf_com_connect_mode(mode);
    if(v < 0) {
        return -1;
    }

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;

    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { v };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_RFCOM_CONN_MODE, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_power_off(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;

    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { 0 };
    ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_POWER_ON, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_audio_path_set(hudi_handle handle, hudi_bluetooth_audio_path_e path)
{
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    int v = -1;
    switch (path) {
    case HUDI_BLUETOOTH_AUDIO_PATH_SPEAKER:
        v = AB5602_AUDIO_PATH_SPEAKER;
        break;
    case HUDI_BLUETOOTH_AUDIO_PATH_AUX:
        v = AB5602_AUDIO_PATH_AUX;
        break;
    case HUDI_BLUETOOTH_AUDIO_PATH_FM:
        v = AB5602_AUDIO_PATH_FM;
        break;
    }
    if(v == -1)
        return -1;

    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { v };
    int ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_SET_BT_AUDIO_PATH, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_backdet_get(hudi_handle handle, hudi_bluetooth_backdet_status_e* status)
{
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    int ret = _hudi_bluetooth_ab5602_proto_write(handle, CMD_GET_BT_BACKDET, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AB5602 protocol cmd response timeout \n");
        return ret;
    }

    *status = inst->module->backdet;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ab5602_mute_set(hudi_handle handle, int status) {
    uint8_t cmd_value[1] = { status };
    return _hudi_bluetooth_ab5602_proto_write_with_response(handle, CMD_SET_BT_MUTE, cmd_value, sizeof(cmd_value));
}

int hudi_bluetooth_ab5602_gpio_backdet_get(hudi_bluetooth_backdet_status_e *status)
{
	// int ret = _hudi_bluetooth_ab5602_send_cmd_with_response(g_handle, AT_CMD_TYPE_BACKDET, NULL);
	// if (ret != 0)
	// 	return ret;
	// hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)g_handle;
	// *status = inst->module->backdet;
	*status = g_ab5602_context.backdet;
	return 0;
}

static int hudi_bluetooth_ab5602_ota_start(hudi_handle handle, uint32_t total_len) {
    int ret = -1;
    char param[16] = { 0 };

    if (!handle) {
        return -1;
    }

    if (g_ota_ctx.in_progress) {
        hudi_log(HUDI_LL_ERROR, "[ab5602_ota] OTA already in progress\n");
        return -1;
    }

    hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] starting OTA, total_len=%"PRIu32"\n", total_len);

    ret = _hudi_bluetooth_ab5602_proto_write_with_response(handle, CMD_SET_BT_START_UART_UPDATE, NULL, 0);
    if (ret != 0) {
        hudi_log(HUDI_LL_ERROR, "Ab5602 AT+SPPDATA response timeout\n");
        return ret;
    }

    g_ota_ctx.ota_start_ok = 1;

    g_ota_ctx.parse_mode = HUDI_BLUETOOTH_AB5602_PARSE_OTA;
    if (g_ota_ctx.parse_mode != HUDI_BLUETOOTH_AB5602_PARSE_OTA) {
        hudi_log(HUDI_LL_ERROR, "[ab5602_ota] OTA start failed, can't enter binary mode\r\n");
        return -1;
    }

    g_ota_ctx.ota_start_ok = 0;
    g_ota_ctx.in_progress = 1;
    g_ota_ctx.total_len = total_len;
    g_ota_ctx.sent_len = 0;
    g_ota_ctx.next_seq = 0;
    g_ota_ctx.last_ack_seq = 0;
    g_ota_ctx.last_ack_status = OTA_ACK_OK;

    hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] OTA started, entered binary mode\n");
    return 0;
}

/* ---------- CRC：简单字节求和（非 CRC16，与 SDK uart_cal_calc_crc 一致） ---------- */
static uint16_t ota_new_calc_sum_crc(const void *buf, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < len; i++) {
        sum += p[i];
    }
    return (uint16_t)(sum & 0xFFFF);
}

static const char g_str_receive_start[] = "RECEIVESTART";
static const size_t g_str_receive_start_size = sizeof(g_str_receive_start) - 1;

static const char g_str_start_upd[] = "START_UPD^_^";
static const size_t g_str_start_upd_size = sizeof(g_str_start_upd) - 1;

#pragma pack(push, 1)
typedef struct {
    uint16_t sign;
    uint8_t cmd;
    uint8_t status;
    uint32_t addr;
    uint32_t len;//当为读取数据时，为读取数据的长度
    uint16_t crc;
} ota_rxcmd_t;

typedef struct {
    uint16_t sign;
    uint8_t cmd;
    uint8_t status;
    uint32_t addr;
    uint32_t data_crc;//当为发送数据时，是发送数据对应的crc
    uint16_t crc;
    uint16_t padding;
} ota_txcmd_t;
#pragma pack(pop)

static int send_txcmd(hudi_handle handle, ota_txcmd_t *tx)
{
    tx->sign = SIGN_55AA;
    tx->crc  = ota_new_calc_sum_crc(tx, sizeof(*tx) - 2);
    return hudi_bluetooth_write(handle, (char *)tx, sizeof(*tx));
}

static int hudi_bluetooth_ab5602_ota_on_write(hudi_handle handle, const uint8_t* data, uint32_t len)
{
    uint32_t offset = 0;

    if (!handle) {
        hudi_log(HUDI_LL_ERROR, "[ab5602_ota] hudi handle is null\n");
        return -1;
    }

    if (!data) {
        hudi_log(HUDI_LL_ERROR, "[ab5602_ota] OTA data is null\n");
        return -1;
    }

    if (!g_ota_ctx.in_progress) {
        hudi_log(HUDI_LL_ERROR, "[ab5602_ota] OTA not started\n");
        return -1;
    }

    int ret = 0;

    size_t i = 0;
    for (; i < 100;) {
        // send START_UPD^_^ until recieve RECEIVESTART
        hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] sending START_UPD^_^\r\n");
        ret = hudi_bluetooth_write(handle, (char*)g_str_start_upd, g_str_receive_start_size);
        if (ret != 0) {
            hudi_log(HUDI_LL_ERROR, "[ab5602_ota] sending START_UPD^_^ failed\r\n");
            return -1;
        }

        usleep(100 * 1000); // 100ms

        hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] waiting RECEIVESTART\r\n");
        ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT* 2);
        if (ret != 0) {
            hudi_log(HUDI_LL_ERROR, "[ab5602_ota] waiting RECEIVESTART failed\r\n");
            return -1;
        }

        if (g_ota_ctx.parse_state != OTA_NEW_PARSE_RECVSTART) {
            break;
        }

        break;
    }

    if (i >= 100 && g_ota_ctx.parse_state == OTA_NEW_PARSE_RECVSTART) {
        hudi_log(HUDI_LL_ERROR, "[ab5602_ota] waiting RECEIVESTART failed\r\n");
        return -1;
    }

    // hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] waiting RECEIVESTART\r\n");
    // ret = _hudi_bluetooth_sem_timewait(AT_CMD_TIMEOUT * 2);
    // if (ret != 0) {
    //     hudi_log(HUDI_LL_ERROR, "[ab5602_ota] waiting RECEIVESTART failed\r\n");
    //     return -1;
    // }

    uint32_t total_send = 0;
    for (;;) {
        hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] waiting rxcmd\r\n");
        ret = _hudi_bluetooth_sem_timewait(AB5602_PROTOCOL_ACK_TIMEOUT * 4);
        // ret = my_hudi_bluetooth_sem_wait();
        if (ret != 0) {
            hudi_log(HUDI_LL_ERROR, "[ab5602_ota] waiting rxcmd failed, total_send: %lu\r\n", total_send);
            return -1;
        }

        ota_rxcmd_t rxcmd = { 0 };
        memcpy(&rxcmd, g_ota_ctx.g_rxcmd_scratch, UPD_CMD_LEN);
        dump_buf_content_hex(__func__, __LINE__, "rxcmd", g_ota_ctx.g_rxcmd_scratch, UPD_CMD_LEN);

        // if (rxcmd_crc_valid(&rxcmd) == 0) {
        //     hudi_log(HUDI_LL_ERROR, "[ab5602_ota] rxcmd crc check failed\r\n");
        //     return -1;
        // }

        ota_txcmd_t txcmd = { .cmd = rxcmd.cmd };

        switch ((ota_cmd_e)rxcmd.cmd) {
        case CMD_CHECK_UART_UPD:
            // dump_buf_content_hex(__func__, __LINE__, "txcmd", (char*)&txcmd, UPD_CMD_LEN);
            ret = send_txcmd(handle, &txcmd);
            if (ret != 0) {
                hudi_log(HUDI_LL_ERROR, "[ab5602_ota] write first txcmd failed\r\n");
            }
            break;

        case CMD_SEND_DATA: {
            uint32_t offset = 0;
            uint32_t rest = rxcmd.len < len ? rxcmd.len : len;
            while (offset < rxcmd.len) {
                const uint8_t* buf = data + offset + rxcmd.addr;
                uint32_t rlen = rest < DATA_BLOCK_SIZE ? rest : DATA_BLOCK_SIZE;
                if (rlen == 0)
                    break;
                txcmd.addr = rxcmd.addr + offset;
                txcmd.data_crc = ota_new_calc_sum_crc(buf, rlen);
                ret = send_txcmd(handle, &txcmd);
                if (ret != 0) {
                    hudi_log(HUDI_LL_ERROR, "[ab5602_ota] write sending data txcmd failed\r\n");
                }

                hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] rxcmd.addr: %lu, len: %lx\r\n", rxcmd.addr, rxcmd.len);

                hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] write data len: %lu, crc: %lx\r\n", rlen, txcmd.data_crc);
                dump_buf_content_hex(__func__, __LINE__, "txcmd", (char*)&txcmd, sizeof(txcmd));

                dump_buf_content_hex(__func__, __LINE__, "txcmd first 16 bytes in hex", (char*)buf, 16);
                print_buf_content1(__func__, __LINE__, "txcmd first 16 bytes", (char*)buf, 16);
                ret = hudi_bluetooth_write(handle, (char*)buf, rlen);
                if (ret != 0) {
                    hudi_log(HUDI_LL_ERROR, "[ab5602_ota] write sending data txcmd failed\r\n");
                }

                rest -= rlen;
                offset += rlen;
                total_send += rlen;
                g_ota_ctx.sent_len = total_send;
            }
            break;
        }

        case CMD_READ_STATUS:
            if (rxcmd.status == 0xFF)
                return 0;
            break;

        default:
            hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] unknow ota cmd: %u\r\n", rxcmd.cmd);
            break;
        }
        usleep(100 * 1000); // 100ms
    }

    hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] update succeed, total_send: %lu\r\n", total_send);
    return 0;
}

static int hudi_bluetooth_ab5602_ota_upgrade(hudi_handle handle, const uint8_t *firmware, uint32_t len)
{
    int ret = -1;

    if (!handle || !firmware || len == 0) {
        return -1;
    }

    ret = hudi_bluetooth_ab5602_ota_start(handle, len);
    if (ret != 0) {
        return ret;
    }

    ret = hudi_bluetooth_ab5602_ota_on_write(handle, firmware, len);
    if (ret != 0) {
        return ret;
    }

    uint32_t end_len = 0;
    hudi_bluetooth_fot_error_e fot_error = 0;

    hudi_log(HUDI_LL_NOTICE, "[ab5602_ota] OTA end success, device will reset\n");

    g_ota_ctx.in_progress = 0;
    memset(&g_ota_ctx, 0, sizeof(g_ota_ctx));

    g_ota_ctx.parse_mode = HUDI_BLUETOOTH_AB5602_PARSE_AT_CMD;
    g_ota_ctx.ota_end_ok = 0;
    g_ota_ctx.parse_state = OTA_NEW_PARSE_RECVSTART;
    return ret;
}

static int hudi_bluetooth_ab5602_ota_progress(hudi_handle handle, uint32_t *sent, uint32_t *total, bool *in_progress)
{
    if (!handle || !sent || !total || !in_progress) {
        return -1;
    }

    *sent = g_ota_ctx.sent_len;
    *total = g_ota_ctx.total_len;
    *in_progress = (g_ota_ctx.in_progress != 0);

    return 0;
}

static const char* may_end_with_receive_start(const char* buf, int len)
{
    int rest = len > (int)g_str_receive_start_size ? (int)g_str_receive_start_size : len;
    const char* const end = buf + len;
    for (;rest > 0; --rest) {
        const char* pos = end - rest;
        if (memcmp(pos, g_str_receive_start, rest) == 0)
            return pos;
    }

    return NULL;
}

static int ota_new_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
{
    (void)handle;
    if (g_ota_ctx.parse_state == OTA_NEW_PARSE_RECVSTART) {
        if (len > (int)g_str_receive_start_size) {
            const char* pos = strnstr(buf, g_str_receive_start, len);
            if (pos != NULL) {
                // dump_buf_content(__func__, __LINE__, "reciev start", buf, len);
                ptrdiff_t pos_i = pos - buf;
                *parsed_count = pos_i + g_str_receive_start_size;

                g_ota_ctx.parse_state = OTA_NEW_PARSE_55AA;
                _hudi_bluetooth_sem_post();
                return 0;
            }
        }

        const char* pos = may_end_with_receive_start(buf, len);
        if (pos != NULL) {
            ptrdiff_t pos_i = pos - buf;
            *parsed_count = pos_i;
            return -1;
        }

        return -1;
    }

    dump_buf_content_hex(__func__, __LINE__, "ota content hex", buf, len);
    print_buf_content1(__func__, __LINE__, "ota content", buf, len);
    ptrdiff_t offset = 0;

    const char* pos = memchr(buf, SIGN_BYTE0, len);
    if (pos == NULL) {
        *parsed_count = len;
        return -1;
    }

    offset = pos - buf;
    if (offset + 1 >= len) {
        *parsed_count = len - 1;
        return -1;
    }

    const uint8_t* start_pos = (const uint8_t*)pos;

    if (start_pos[1] != SIGN_BYTE1) {
        *parsed_count = offset + 1;
        return -1;
    }

    if (len - offset < UPD_CMD_LEN) {
        *parsed_count = offset;
        return -1;
    }

    if (start_pos[0] != SIGN_BYTE0 || start_pos[1] != SIGN_BYTE1) {
        hudi_log(HUDI_LL_ERROR, "[%s: %d] should not happend\r\n", __func__, __LINE__);
        return -1;
    }

    memcpy(g_ota_ctx.g_rxcmd_scratch, start_pos, UPD_CMD_LEN);
    *parsed_count = offset + UPD_CMD_LEN;
    _hudi_bluetooth_sem_post();

    return 0;
}

static hudi_handle g_handle;

static inline char* load_whole_file(FILE* input_file, size_t* size) {
    size_t len = 0;
    fseek(input_file, 0, SEEK_END);
    long r = ftell(input_file);
    if (r < 0) {
        return NULL;
    }
    len = (size_t)r;
    fseek(input_file, 0, SEEK_SET);

    char* buf = malloc(len);
    if (buf == NULL)
        return NULL;
    *size = len;
    hudi_log(HUDI_LL_INFO, "[%s: %d] file len: %lu\r\n", __func__, __LINE__, len);

    if (fread(buf, len, 1, input_file) < 1) {
        free(buf);
        *size = 0;
        return NULL;
    }

    return buf;
}

static int test_ota_update_main(int argc, char** argv) {
    const char* filename = NULL;
    if (argc == 2) {
        filename = argv[1];
    } else if(argc == 1) {
        filename = "media/mmcblk0/test.upd";
    }

    if(filename == NULL) {
        return -1;
    }

    FILE* fp = fopen(filename, "rb");
    if (fp == NULL) {
        hudi_log(HUDI_LL_ERROR, "[%s: %d] failed to open file: %s\r\n", __func__, __LINE__, filename);
        return -1;
    }

    size_t size = 0;
    char* buf = load_whole_file(fp, &size);
    if (buf == NULL) {
        fclose(fp);
        hudi_log(HUDI_LL_ERROR, "[%s: %d] failed to read file: %s\r\n", __func__, __LINE__, filename);
        return -1;
    }

    fclose(fp);
    int r = hudi_bluetooth_ab5602_ota_upgrade(g_handle, (const char*)buf, size);
    free(buf);
    size = 0;
    return r;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(ab5602, NULL, NULL, CONSOLE_CMD_MODE_SELF, "ab5602");
CONSOLE_CMD(test_ota_update, "ab5602", test_ota_update_main, CONSOLE_CMD_MODE_SELF, "test ota update");

hudi_bluetooth_module_st m_ab5602_module_inst = {
    .device_id = "AB5602",
    .baudrate = 115200,
    .proto_parse = hudi_bluetooth_ab5602_proto_parse,
    .rf_on = hudi_bluetooth_ab5602_rf_on,
    .rf_off = hudi_bluetooth_ab5602_rf_off,
    .firmware_ver_get = hudi_bluetooth_ab5602_firmware_ver_get,
    .spp_write = hudi_bluetooth_ab5602_spp_write,
    .localname_set = hudi_bluetooth_ab5602_localname_set,
    .localname_get = hudi_bluetooth_ab5602_localname_get,
    .mac_addr_get = hudi_bluetooth_ab5602_mac_addr_get,
    .host_name_get = hudi_bluetooth_ab5602_host_name_get,
    .host_mac_get = hudi_bluetooth_ab5602_host_mac_get,
    .reconnect = hudi_bluetooth_ab5602_reconnect,
    .disconnect = hudi_bluetooth_ab5602_disconnect,
    .ignore = hudi_bluetooth_ab5602_ignore,
    .status_get = hudi_bluetooth_ab5602_status_get,
    .volume_set = hudi_bluetooth_ab5602_volume_set,
    .volume_get = hudi_bluetooth_ab5602_volume_get,

    .app_task_set = hudi_bluetooth_ab5602_app_task_set,
    .dac_set = hudi_bluetooth_ab5602_dac_set,
    .dac_get = hudi_bluetooth_ab5602_dac_get,

    .dial_back = hudi_bluetooth_ab5602_dial_back,

    .call_answer = hudi_bluetooth_ab5602_call_answer,
    .call_reject = hudi_bluetooth_ab5602_call_reject,
    .call_status_get = hudi_bluetooth_ab5602_call_status_get,
    .report_music_track_detials_enabled_set = hudi_bluetooth_ab5602_report_music_track_detials_enabled_set,

    .music_play_ctrl = hudi_bluetooth_ab5602_music_play_ctrl,
    .fmtx_on_set = hudi_bluetooth_ab5602_fmtx_on_set,
    .fmtx_power_set = hudi_bluetooth_ab5602_fmtx_power_set,

    .fmrx_on_set = hudi_bluetooth_ab5602_fmrx_on_set,
    .fmrx_search = hudi_bluetooth_ab5602_fmrx_search,

    .fmrx_dac_output_lr_set = hudi_bluetooth_ab5602_fmrx_dac_output_lr_set,
    .fmrx_search_power_set = hudi_bluetooth_ab5602_fmrx_search_power_set,

    .fmrx_dac_eq_mode_set = hudi_bluetooth_ab5602_fmrx_dac_eq_mode_set,

    .phone_number_get = hudi_bluetooth_ab5602_phone_number_get,
    .pbap_name_get = hudi_bluetooth_ab5602_pbap_name_get,
    .pbap_part_get = hudi_bluetooth_ab5602_pbap_part_get,

    .fmtx_frequency_set = hudi_bluetooth_ab5602_fmtx_frequency_set,
    .reboot = hudi_bluetooth_ab5602_reboot,

    .fmrx_search_range_set = hudi_bluetooth_ab5602_fmrx_search_range_set,

    .dtmf_send = hudi_bluetooth_ab5602_dtmf_send,

    .host_date_time_get = hudi_bluetooth_ab5602_host_date_time_get,
    .a2dp_playing_status_get = hudi_bluetooth_ab5602_a2dp_playing_status_get,
    .music_playing_time_get = hudi_bluetooth_ab5602_music_playing_time_get,

    .calling_sco_status_set = hudi_bluetooth_ab5602_calling_sco_status_set,
    .calling_sco_status_get = hudi_bluetooth_ab5602_calling_sco_status_get,
    .pincode_set = hudi_bluetooth_ab5602_pincode_set,
    .pincode_get = hudi_bluetooth_ab5602_pincode_get,

    .extio_func_set = hudi_bluetooth_ab5602_extio_func_set,
    .extio_output = hudi_bluetooth_ab5602_extio_output,
    .extio_pwm_set = hudi_bluetooth_ab5602_extio_pwm_set,

    .hid_disc_set = hudi_bluetooth_ab5602_hid_disc_set,
    .hid_message_set = hudi_bluetooth_ab5602_hid_msg_set,
    .hid_message_set_async = hudi_bluetooth_ab5602_hid_msg_set_async,
    .hid_device_name_set = hudi_bluetooth_ab5602_hid_devname_set,
    .hid_device_name_get = hudi_bluetooth_ab5602_hid_devname_get,
    .hid_rf_on = hudi_bluetooth_ab5602_hid_rf_on,
    .hid_rf_off = hudi_bluetooth_ab5602_hid_rf_off,
    .hid_device_status_get = hudi_bluetooth_ab5602_hid_device_status_get,
    .factory_set = hudi_bluetooth_ab5602_factory_set,
    .hid_device_delete = hudi_bluetooth_ab5602_hid_device_delete,
    .hid_device_battery_level_get = hudi_bluetooth_ab5602_hid_battery_level_get,
    .hid_device_disconnect = hudi_bluetooth_ab5602_hid_device_disconnect,

    .rfcom_connect_mode_set = hudi_bluetooth_ab5602_rfcom_connect_mode_set,

    .power_off = hudi_bluetooth_ab5602_power_off,
    .audio_path_set = hudi_bluetooth_ab5602_audio_path_set,
    .backdet_get = hudi_bluetooth_ab5602_backdet_get,
    .ota_upgrade = hudi_bluetooth_ab5602_ota_upgrade,
    .mute_set = hudi_bluetooth_ab5602_mute_set,
    .ota_progress = hudi_bluetooth_ab5602_ota_progress,
};

static int _hudi_bluetooth_ab5602_configure(hudi_handle handle)
{
    ab5602_dts_resource_t *node_attr = NULL;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;

    _hudi_bluetooth_ab5602_dts_parse(handle);
    node_attr = (ab5602_dts_resource_t *)inst->dts_res.priv;

    // hudi_bluetooth_ab5602_extio_func_set(handle, node_attr->pinpad_lineout_det, node_attr->pinset_lineout_det);
    // hudi_bluetooth_ab5602_extio_func_set(handle, node_attr->pinpad_lcd_backlight, node_attr->pinset_lcd_backlight);
    // hudi_bluetooth_ab5602_extio_func_set(handle, node_attr->wifien_gpios, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);

    // usleep(200 * 1000);

    // hudi_bluetooth_ab5602_extio_output(handle, node_attr->wifien_gpios, node_attr->wifien_gpios_value);
    // hudi_bluetooth_ab5602_extio_func_set(handle, node_attr->mute_gpios, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);
    // hudi_bluetooth_ab5602_extio_output(handle, node_attr->mute_gpios, node_attr->mute_gpios_value);
    return 0;
}

int hudi_bluetooth_ab5602_attach(hudi_handle handle)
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

    hudi_bluetooth_module_register(handle, &m_ab5602_module_inst);
    /* 先解析 AB5602 专用 DTS（含可选 baudrate），再配置 UART 波特率 */
    _hudi_bluetooth_ab5602_dts_parse(handle);
    if (m_ab5602_dts_res.uart_baudrate > 0)
        m_ab5602_module_inst.baudrate = m_ab5602_dts_res.uart_baudrate;

    hudi_log(HUDI_LL_NOTICE, "AB5602 BT UART baudrate %d\n", inst->module->baudrate);
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);
    _hudi_bluetooth_status_check(handle);
    _hudi_bluetooth_ab5602_configure(handle);
    g_handle = handle;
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

static void _hudi_bluetooth_ab5602_checksum_get(bluetooth_frame *frame)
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

static int _hudi_bluetooth_ab5602_frame_fmt_parse(bluetooth_frame *frame, char *buf)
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

static int _hudi_bluetooth_ab5602_gain_set(hudi_handle handle, hudi_bluetooth_ab5602_cmd_id_e proto_cmd, int cmd_value, int cmd_len)
{
    char buf[AB5602_PROTOCOL_FRAME_SIZE] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    bluetooth_frame frame = {0};

    frame.frame_head = 0xac69;
    frame.cmd_len = cmd_len;
    frame.frame_len = 10 + frame.cmd_len;
    frame.frame_id = 0x00;
    frame.cmd_value= cmd_value;

    frame.cmd_id = proto_cmd;
    printf("_hudi_bluetooth_ab5602_gain_set: %x, %x\n", frame.cmd_id, frame.cmd_value);
    _hudi_bluetooth_ab5602_checksum_get(&frame);

    _hudi_bluetooth_ab5602_frame_fmt_parse(&frame, buf);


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
    _hudi_bluetooth_ab5602_gain_set(blue_handle, CMD_SET_BT_DAC, gain, 1);

    return 0;
}

CONSOLE_CMD(blue_gain, "NULL", blue_gain, CONSOLE_CMD_MODE_SELF, "blue_gain 0/10/20/30")
#endif