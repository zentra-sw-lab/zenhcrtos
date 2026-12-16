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
#include <hudi_display.h>
#include <kernel/fb.h>
#include <sys/mman.h>
#include "hudi_bluetooth_inter.h"

#pragma GCC diagnostic error "-Wreturn-type"
#pragma GCC diagnostic error "-Wincompatible-pointer-types"
#pragma GCC diagnostic error "-Wformat"
#pragma GCC diagnostic error "-Wint-conversion"
#pragma GCC diagnostic error "-Wimplicit-function-declaration"

#define AC6966YY_FRAME_CMD_BUFFER_SIZE         4096
#define AC6966YY_MIN_FRMAE_SIZE                10
#define AC6966YY_PROTOCOL_FRAME_SIZE           (AC6966YY_FRAME_CMD_BUFFER_SIZE + AC6966YY_MIN_FRMAE_SIZE)
#define AC6966YY_PROTOCOL_ACK_TIMEOUT          200         /* unit: ms */
/* 0xD0 后 0xD1 可能晚于 ACK；UART 拆包 + poll 周期可能导致整帧略晚于 wait 返回 */
#define AC6966YY_PROTOCOL_STATUS_GET_TIMEOUT_MS 500
/* 超时后短窗内重读 module->status，吸收「wait 刚返回、D1 下一拍才解析完」的竞态 */
#define AC6966YY_STATUS_GET_LATE_DRAIN_MS        80
#define AC6966YY_PROTOCOL_PBAP_ACK_TIMEOUT     10000       /* unit: ms */
#define AC6966YY_MAX_DAC_RANGE                 100
#define AC6966YY_FIXED_DAC_GAIN                10
#define AC6966YY_PB7_PINPAD                    0x17
#define AC6966YY_PB7_AVIN_LEVEL                0
#define AC6966YY_PB2_PINPAD                    0x12
#define AC6966YY_PB2_MUTE_LEVEL                1  /* 功放 mute，高电平静音（与 mute-gpios 极性一致） */
#define AC6966YY_PB0_PINPAD                    0x10
#define AC6966YY_PB0_LOW_LEVEL                 0

static int s_ac6966yy_pwm_freq_sent;
static volatile int s_ac6966yy_tx_inflight = 0;
static volatile int s_ac6966yy_mute_state_cached = -1;
static volatile int s_ac6966yy_first_proto_tx_done;
static volatile int s_ac6966yy_on_stat_query_scheduled;
#define AC6966YY_PENDING_CONNECT_NONE 0xffU
static volatile uint8_t s_ac6966yy_pending_connect_report = AC6966YY_PENDING_CONNECT_NONE;
static volatile int s_ac6966yy_allow_connect_report;
static volatile int s_ac6966yy_on_stat_needs_republish;
static uint8_t s_ac6966yy_last_connect_report = AC6966YY_PENDING_CONNECT_NONE;
static int _hudi_bluetooth_status_check(hudi_handle handle);
static int hudi_bluetooth_ac6966yy_extio_func_set(hudi_handle handle,
    int pinpad, hudi_bluetooth_extio_func_e func);
static int hudi_bluetooth_ac6966yy_extio_output(hudi_handle handle, int pinpad,
    int value);
static int ac6966yy_configure_pb7_avin(hudi_handle handle);
static int hudi_bluetooth_ac6966yy_bt_on_stat_get(hudi_handle handle,
    uint8_t *on_stat);
    
static void ac6966yy_schedule_on_stat_query(hudi_handle handle)
{
    if (s_ac6966yy_on_stat_query_scheduled)
        return;
    s_ac6966yy_on_stat_query_scheduled = 1;
    _hudi_bluetooth_status_check(handle);
}

static void ac6966yy_tx_cmd_complete(void)
{
    if (!s_ac6966yy_tx_inflight) {
        /* [超时收敛] 迟到的孤儿应答（命令早已超时放弃）：不得再投信号量，
         * 否则下一条命令会吃掉陈旧令牌“假成功”（应答错位的放大器）。 */
        hudi_log(HUDI_LL_DEBUG, "late ack ignored, no cmd in flight\n");
        return;
    }
    s_ac6966yy_tx_inflight = 0;
    _hudi_bluetooth_sem_post();
}

static int ac6966yy_tx_wait_idle(void)
{
    int ret = 0;

    while (s_ac6966yy_tx_inflight) {
        ret = _hudi_bluetooth_sem_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
        if (ret != 0) {
            hudi_log(HUDI_LL_ERROR, "AC6966yy tx wait idle timeout\n");
            s_ac6966yy_tx_inflight = 0;
            return ret;
        }
    }
    return 0;
}

/* [超时收敛] 命令 ACK 等待统一入口：超时即清 tx_inflight。原实现各命令
 * 超时返回后 inflight 残留 1，下一条命令要先 tx_wait_idle 里再吃一次
 * 200ms 超时（[hudi][95] 连锁）且本次发送被放弃。成功路径行为不变。
 * tx_wait_idle 自身的等待不走这里（它有自己的强清逻辑）。 */
static int ac6966yy_ack_timewait(int ms)
{
    int ret = _hudi_bluetooth_sem_timewait(ms);

    if (ret != 0)
        s_ac6966yy_tx_inflight = 0;
    return ret;
}

#define AC6966YY_CALL_PHONE_CACHE_SIZE 64
static char s_ac6966yy_call_phone_cache[AC6966YY_CALL_PHONE_CACHE_SIZE];
static int s_ac6966yy_call_phone_cache_len;

static void ac6966yy_call_phone_cache_clear(void)
{
    s_ac6966yy_call_phone_cache_len = 0;
    s_ac6966yy_call_phone_cache[0] = '\0';
}

static void ac6966yy_call_phone_cache_store(const uint8_t *data, size_t len)
{
    if (!data || len == 0)
        return;
    if (len >= AC6966YY_CALL_PHONE_CACHE_SIZE)
        len = AC6966YY_CALL_PHONE_CACHE_SIZE - 1;
    memcpy(s_ac6966yy_call_phone_cache, data, len);
    s_ac6966yy_call_phone_cache[len] = '\0';
    s_ac6966yy_call_phone_cache_len = (int)len;
}

static int ac6966yy_call_phone_cache_fill_out(hudi_bluetooth_phone_number_t **out)
{
    if (!out || s_ac6966yy_call_phone_cache_len <= 0)
        return -1;

    size_t len = (size_t)s_ac6966yy_call_phone_cache_len;
    size_t total_size = len + sizeof(char) + sizeof(hudi_bluetooth_phone_number_t);
    hudi_bluetooth_phone_number_t *o =
        (hudi_bluetooth_phone_number_t *)malloc(total_size);
    if (!o)
        return -1;
    memset(o, 0, total_size);
    o->len = len;
    memcpy(o->number, s_ac6966yy_call_phone_cache, len);
    o->number[len] = '\0';
    *out = o;
    return 0;
}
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
    CMD_SET_BT_SHUTDOWN_ACK = 0x07, /* SOC 同意关机（应答 0x06 value=2） */
    CMD_GET_BT_ON_STAT = 0x08,
    CMD_REPORT_BT_ON_STAT = 0x09,
    CMD_SET_BT_VOL = 0x0a,
    CMD_GET_BT_VOL = 0x0b,

    // GPIO
    CMD_SET_BT_PIN_FUNCTION = 0x30,
    CMD_SET_BT_GPO_POL = 0x31,
    CMD_REPORT_BT_GPI_STAT = 0x32,
    CMD_SET_BT_PWM_PARAM = 0x33,
    CMD_SET_BT_KEY_MUSIC = 0x34,
    CMD_REPORT_BT_ADC_VOLTAGE = 0x35,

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
    CMD_SET_BT_MUTE_STATUS = CMD_GET_BT_MUSIC_PLAYING_TIME,
    CMD_REPORT_BT_MUSIC_PLAYING_TIME = 0xf3,

    CMD_SET_BT_CALLING_SCO_STATUS = 0xf4,
    CMD_GET_BT_CALLING_SCO_STATUS = 0xf5,
    CMD_REPORT_BT_CALLING_SCO_STATUS = 0xf6,

    CMD_SET_BT_CONN_PINCODE = 0xf7,
    CMD_GET_BT_CONN_PINCODE = 0xf8,
    CMD_REPORT_BT_CONN_PINCODE = 0xf9,
    CMD_SET_SOC_DATE_TIME = 0xfa,
    CMD_REPORT_SOC_DATE_TIME = 0xfb,
} hudi_bluetooth_ac6966yy_cmd_id_e;

static int hudi_bluetooth_ac6966yy_dac_set(hudi_handle handle, uint8_t dac);
static int hudi_bluetooth_ac6966yy_fmrx_dac_eq_mode_set(
    hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode);
typedef enum {
    PBAP_IDX_NO = 0,
    PBAP_IDX_TYPE = 1,
    PBAP_IDX_NAME_LEN = 2,
    PBAP_IDX_NAME_START = 3,
} hudi_bluetooth_ac6966yy_pbap_data_idx_e;

#define PBAP_IDX_PHONE_NUM_LEN(name_len) (PBAP_IDX_NAME_START + name_len)
#define PBAP_IDX_PHONE_NUM_START(name_len) (PBAP_IDX_PHONE_NUM_LEN(name_len) + sizeof(uint8_t))
#define PBAP_IDX_DATE_LEN(name_len, phone_len) (PBAP_IDX_PHONE_NUM_START(name_len) + phone_len)
#define PBAP_IDX_DATE_START(name_len, phone_len) (PBAP_IDX_DATE_LEN(name_len, phone_len)+sizeof(uint8_t))

typedef enum {
    MUSIC_DETIALS_IDX_LYRIC_LEN = 0,
    MUSIC_DETIALS_IDX_LYRIC_START = 1,
} hudi_bluetooth_ac6966yy_music_details_data_idx_e;

#define MUSIC_DETIALS_IDX_NAME_LEN(lyric_len) (MUSIC_DETIALS_IDX_LYRIC_START + lyric_len)
#define MUSIC_DETIALS_IDX_NAME_START(lyric_len) (MUSIC_DETIALS_IDX_NAME_LEN(lyric_len) + sizeof(uint8_t))
#define MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len) (MUSIC_DETIALS_IDX_NAME_START(lyric_len) + name_len)
#define MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len) (MUSIC_DETIALS_IDX_ALBUM_LEN(lyric_len, name_len) + sizeof(uint8_t))
#define MUSIC_DETIALS_IDX_DURATION(lyric_len, name_len, album_len) (MUSIC_DETIALS_IDX_ALBUM_START(lyric_len, name_len)+album_len)

typedef enum {
    AC6966YY_APP_TASK_DUMMY = 0,
    AC6966YY_APP_TASK_IIS = 1,
    AC6966YY_APP_TASK_BT = 2,
    AC6966YY_APP_TASK_FMRX = 3,
    AC6966YY_APP_TASK_SPDIF = 4,
    AC6966YY_APP_TASK_AV_IN = 5,
} hudi_bluetooth_ac6966yy_app_task_e;

typedef enum {
    AC6966YY_CALL_REJECT = 1,
    AC6966YY_CALL_ANSWER = 2,
} hudi_bluetooth_ac6951_answer_status_e;

typedef enum {
    AC6966YY_CALL_STATUS_IDLE = 1,
    AC6966YY_CALL_STATUS_CALL_IN = 2,
    AC6966YY_CALL_STATUS_CALL_OUT = 3,
    AC6966YY_CALL_STATUS_IN_CALL = 4,
} hudi_bluetooth_ac6966yy_call_status_e;

typedef enum {
    AC6966YY_MUSIC_CTRL_PLAY_PREV = 1,
    AC6966YY_MUSIC_CTRL_PLAY_NEXT = 2,
    AC6966YY_MUSIC_CTRL_PLAY = 3,
    AC6966YY_MUSIC_CTRL_PAUSE = 4,
    AC6966YY_MUSIC_CTRL_VOL_UP = 5,
    AC6966YY_MUSIC_CTRL_VOL_DOWN = 6,
} hudi_bluetooth_ac6966yy_music_ctrl_e;

typedef enum {
    AC6966YY_FMRX_DAC_OUTPUT_MONO = 0, // 单声道
    AC6966YY_FMRX_DAC_OUTPUT_DUAL = 1, // 双声道
} hudi_bluetooth_ac6966yy_fmrx_dac_output_way_e;

typedef enum {
    AC6966YY_FMRX_DAC_EQ_NONE      = 0,  // 关闭
    AC6966YY_FMRX_DAC_EQ_CLASSICAL = 1,  // 古典
    AC6966YY_FMRX_DAC_EQ_POP       = 2,  // 流行
    AC6966YY_FMRX_DAC_EQ_ROCK      = 3,  // 摇滚
    AC6966YY_FMRX_DAC_EQ_JAZZ      = 4,  // 爵士
    AC6966YY_FMRX_DAC_EQ_KNOCK     = 5,  // 敲打
} hudi_bluetooth_ac6966yy_fmrx_dac_eq_mode_e;

typedef enum {
    AC6966YY_PBAP_ITEM_TYPE_NAME = 0,
    AC6966YY_PBAP_ITEM_TYPE_DIAL = 1,
    AC6966YY_PBAP_ITEM_TYPE_ANSWERED = 2,
    AC6966YY_PBAP_ITEM_TYPE_MISSED = 3,
    AC6966YY_BPAP_ITEM_END = 255,
    AC6966YY_PBAP_ITEM_END_CLOSE = 0x1f,
} hudi_bluetooth_ac6966yy_pbap_item_type_e;

typedef enum {
    AC6966YY_A2DP_STATUS_INITING    = 0x2A,  //! @brief 正在初始化
    AC6966YY_A2DP_STATUS_WAITING    = 0x2B,  //! @brief 等待连接
    AC6966YY_A2DP_STATUS_RECONN     = 0x2C,  //! @brief 正在回连
    AC6966YY_A2DP_STATUS_IDLE       = 0x2D,  //! @brief 已连接、没有电话和音乐活动
    AC6966YY_A2DP_STATUS_IN_CALL    = 0x2E,  //! @brief 正在播放电话
    AC6966YY_A2DP_STATUS_STREAMING  = 0x2F,  //! @brief 正在播放音乐
} hudi_bluetooth_ac6966yy_a2dp_playing_status_e;

typedef enum {
    AC6966YY_CALLING_SCO_STATUS_DISCONNECTED = 0,
    AC6966YY_CALLING_SCO_STATUS_CONNECTED,
} hudi_bluetooth_ac6966yy_calling_sco_status_e;

typedef struct __attribute__((packed)) {
    uint16_t year;  // 4位年份，如2026
    uint8_t month;  // 1-12
    uint8_t day;   // 1-31
    uint8_t hour;   // 0-23
    uint8_t minute;  // 0-59
    uint8_t second;  // 0-59
} hudi_bluetooth_ac6966yy_date_time_t;

typedef struct __attribute__((packed)) {
    uint16_t total_time;
    uint16_t current_time;
} hudi_bluetooth_ac6966yy_music_playing_time_t;

typedef struct {
    int voltage_min;
    int voltage_max;
    int keycode;
} ac6966yy_adckey_map_t;
typedef struct {
    int pinpad_lineout_det;
    int pinset_lineout_det;

    int pinpad_lcd_backlight;
    int pinset_lcd_backlight;

    int wifien_gpios;
    int wifien_gpios_value;

    int mute_gpios;
    int mute_gpios_value;
    /* DTS 可选 baudrate；0 表示使用 m_ac6966yy_module_inst 默认（与模块固件一致，常见 115200） */
    int uart_baudrate;
    int adckey_num;
    ac6966yy_adckey_map_t adckey_array[BLUETOOTH_ADCKEY_MAX_NUM];
    int adckey2_num;
    ac6966yy_adckey_map_t adckey2_array[BLUETOOTH_ADCKEY_MAX_NUM];
} ac6966yy_dts_resource_t;

static ac6966yy_dts_resource_t m_ac6966yy_dts_res = {0};

#ifdef __HCRTOS__

#include <kernel/completion.h>
#include <kernel/lib/fdt_api.h>

static int _hudi_bluetooth_ac6966yy_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int np = fdt_node_probe_by_path("/hcrtos/bluetooth");
    if (np < 0)
    {
        return ret;
    }
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 0, (u32 *)&m_ac6966yy_dts_res.pinpad_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 1, (u32 *)&m_ac6966yy_dts_res.pinset_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 0, (u32 *)&m_ac6966yy_dts_res.pinpad_lcd_backlight);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 1, (u32 *)&m_ac6966yy_dts_res.pinset_lcd_backlight);
    fdt_get_property_u_32_index(np, "wifien-gpios", 0, (u32 *)&m_ac6966yy_dts_res.wifien_gpios);
    fdt_get_property_u_32_index(np, "wifien-gpios", 1, (u32 *)&m_ac6966yy_dts_res.wifien_gpios_value);
    fdt_get_property_u_32_index(np, "mute-gpios", 0, (u32 *)&m_ac6966yy_dts_res.mute_gpios);
    fdt_get_property_u_32_index(np, "mute-gpios", 1, (u32 *)&m_ac6966yy_dts_res.mute_gpios_value);

    m_ac6966yy_dts_res.uart_baudrate = 0;
    {
        u32 br = 0;
        if (fdt_get_property_u_32_index(np, "baudrate", 0, &br) == 0 && br >= 9600u)
            m_ac6966yy_dts_res.uart_baudrate = (int)br;
    }
    {
        u32 an = 0;
        if (fdt_get_property_u_32_index(np, "adckey-num", 0, &an) == 0)
            m_ac6966yy_dts_res.adckey_num = (int)an;
        else
            m_ac6966yy_dts_res.adckey_num = 0;
        if (m_ac6966yy_dts_res.adckey_num > BLUETOOTH_ADCKEY_MAX_NUM)
            m_ac6966yy_dts_res.adckey_num = BLUETOOTH_ADCKEY_MAX_NUM;
        if (m_ac6966yy_dts_res.adckey_num > 0)
            fdt_get_property_u_32_array(np, "adckey-map", (u32 *)m_ac6966yy_dts_res.adckey_array,
                                        m_ac6966yy_dts_res.adckey_num * 3);
    }
    {
        u32 a2 = 0;
        if (fdt_get_property_u_32_index(np, "adckey2-num", 0, &a2) == 0)
            m_ac6966yy_dts_res.adckey2_num = (int)a2;
        else
            m_ac6966yy_dts_res.adckey2_num = 0;
        if (m_ac6966yy_dts_res.adckey2_num > BLUETOOTH_ADCKEY_MAX_NUM)
            m_ac6966yy_dts_res.adckey2_num = BLUETOOTH_ADCKEY_MAX_NUM;
        if (m_ac6966yy_dts_res.adckey2_num > 0)
            fdt_get_property_u_32_array(np, "adckey2-map", (u32 *)m_ac6966yy_dts_res.adckey2_array,
                                        m_ac6966yy_dts_res.adckey2_num * 3);
    }
    inst->dts_res.priv = &m_ac6966yy_dts_res;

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

static int _hudi_bluetooth_ac6966yy_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    m_ac6966yy_dts_res.pinpad_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 0);
    m_ac6966yy_dts_res.pinset_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 1);
    m_ac6966yy_dts_res.pinpad_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 0);
    m_ac6966yy_dts_res.pinset_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 1);
    m_ac6966yy_dts_res.wifien_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 0);
    m_ac6966yy_dts_res.wifien_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 1);
    m_ac6966yy_dts_res.mute_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 0);
    m_ac6966yy_dts_res.mute_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 1);

    m_ac6966yy_dts_res.uart_baudrate = 0;
    {
        int br = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "baudrate");
        if (br >= 9600)
            m_ac6966yy_dts_res.uart_baudrate = br;
    }

    m_ac6966yy_dts_res.adckey_num = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "adckey-num");
    if (m_ac6966yy_dts_res.adckey_num > BLUETOOTH_ADCKEY_MAX_NUM)
        m_ac6966yy_dts_res.adckey_num = BLUETOOTH_ADCKEY_MAX_NUM;
    if (m_ac6966yy_dts_res.adckey_num > 0) {
        int i;
        for (i = 0; i < m_ac6966yy_dts_res.adckey_num; i++) {
            m_ac6966yy_dts_res.adckey_array[i].voltage_min =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3);
            m_ac6966yy_dts_res.adckey_array[i].voltage_max =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3 + 1);
            m_ac6966yy_dts_res.adckey_array[i].keycode =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey-map", i * 3 + 2);
        }
    }
    m_ac6966yy_dts_res.adckey2_num = _hudi_bluetooth_dts_uint32_get(BLUETOOTH_DEVICE_TREE_PATH "adckey2-num");
    if (m_ac6966yy_dts_res.adckey2_num > BLUETOOTH_ADCKEY_MAX_NUM)
        m_ac6966yy_dts_res.adckey2_num = BLUETOOTH_ADCKEY_MAX_NUM;
    if (m_ac6966yy_dts_res.adckey2_num > 0) {
        int j;
        for (j = 0; j < m_ac6966yy_dts_res.adckey2_num; j++) {
            m_ac6966yy_dts_res.adckey2_array[j].voltage_min =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3);
            m_ac6966yy_dts_res.adckey2_array[j].voltage_max =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3 + 1);
            m_ac6966yy_dts_res.adckey2_array[j].keycode =
                _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "adckey2-map", j * 3 + 2);
        }
    }
    inst->dts_res.priv = &m_ac6966yy_dts_res;

    return 0;
}

#endif
static int ac6966yy_adckey_lookup_mv(const ac6966yy_adckey_map_t *arr, int n, uint16_t mv)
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
static void ac6966yy_adc_voltage_fill_dts_map(hudi_bluetooth_adc_voltage_t *adc_voltage)
{
    int r = -1;
    uint8_t pin = adc_voltage->adc_pin;
    uint16_t mv = adc_voltage->voltage_mv;
    adc_voltage->dts_map_code = 0;
    if (mv > 900)
        return;
    if ((pin == 0x25 || pin == 0x14) && m_ac6966yy_dts_res.adckey_num > 0)
        r = ac6966yy_adckey_lookup_mv(m_ac6966yy_dts_res.adckey_array, m_ac6966yy_dts_res.adckey_num, mv);
    else if ((pin == 0x16 || pin == 22) && m_ac6966yy_dts_res.adckey2_num > 0)
        r = ac6966yy_adckey_lookup_mv(m_ac6966yy_dts_res.adckey2_array, m_ac6966yy_dts_res.adckey2_num, mv);
    if (r > 0 && r <= 65535)
        adc_voltage->dts_map_code = (uint16_t)r;
}

typedef int (*hccast_api_hid_desc_get)(int type, char **data, int *len);
static hccast_api_hid_desc_get g_hid_desc_get = NULL;

static inline hudi_bluetooth_date_time_t ac6966yy_date_time_to_date_time(const hudi_bluetooth_ac6966yy_date_time_t* from)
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

static inline hudi_bluetooth_ac6966yy_date_time_t ac6966yy_date_time_from_date_time(
    const hudi_bluetooth_date_time_t* from)
{
    hudi_bluetooth_ac6966yy_date_time_t d = { 0 };
    d.year = from->year;
    d.month = from->month;
    d.day = from->day;
    d.hour = from->hour;
    d.minute = from->minute;
    d.second = from->second;
    return d;
}
static inline hudi_bluetooth_music_playing_time_t ac6966yy_music_playing_time_to_music_playing_time(const hudi_bluetooth_ac6966yy_music_playing_time_t* from) {
    hudi_bluetooth_music_playing_time_t t = { 0 };
    t.total_time = from->total_time;
    t.current_time = from->current_time;
    return t;
}

static inline int map_calling_sco_status(hudi_bluetooth_ac6966yy_calling_sco_status_e s)
{
    switch (s)
    {
    default:
        return -1;
        break;
    case AC6966YY_CALLING_SCO_STATUS_DISCONNECTED:
        return HUDI_BLUETOOTH_CALLING_SCO_STATUS_DISCONNECTED;
        break;
    case AC6966YY_CALLING_SCO_STATUS_CONNECTED:
        return HUDI_BLUETOOTH_CALLING_SCO_STATUS_CONNECTED;
        break;
    }

    return -1;
}

static inline int map_pbap_type(hudi_bluetooth_ac6966yy_pbap_item_type_e t)
{
    switch (t) {
    default:
        return -1;
        break;
    case AC6966YY_PBAP_ITEM_TYPE_NAME:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME;
        break;
    case AC6966YY_PBAP_ITEM_TYPE_DIAL:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_DIAL;
        break;
    case AC6966YY_PBAP_ITEM_TYPE_ANSWERED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_ANSWERED;
        break;
    case AC6966YY_PBAP_ITEM_TYPE_MISSED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_MISSED;
        break;
    }

    return -1;
}

static inline int map_call_status(hudi_bluetooth_ac6966yy_call_status_e task) {
    switch (task) {
    case AC6966YY_CALL_STATUS_IDLE:
        return HUDI_BLUETOOTH_CALL_STATUS_IDLE;
        break;
    case AC6966YY_CALL_STATUS_CALL_IN:
        return HUDI_BLUETOOTH_CALL_STATUS_CALL_IN;
        break;
    case AC6966YY_CALL_STATUS_CALL_OUT:
        return HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT;
        break;
    case AC6966YY_CALL_STATUS_IN_CALL:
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
        return AC6966YY_MUSIC_CTRL_PLAY_PREV;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_NEXT:
        return AC6966YY_MUSIC_CTRL_PLAY_NEXT;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY:
        return AC6966YY_MUSIC_CTRL_PLAY;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_PAUSE:
        return AC6966YY_MUSIC_CTRL_PAUSE;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_UP:
        return AC6966YY_MUSIC_CTRL_VOL_UP;
        break;

    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_DOWN:
        return AC6966YY_MUSIC_CTRL_VOL_DOWN;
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
        return AC6966YY_FMRX_DAC_OUTPUT_MONO;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_OUTPUT_DUAL:
        return AC6966YY_FMRX_DAC_OUTPUT_DUAL;
        break;
    }

    return -1;
}

static int map_fmrx_dac_eq_mode(hudi_bluetooth_fmrx_dac_eq_mode_e mode) {
    switch (mode) {
    default:
        return -1;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_NONE:
        return AC6966YY_FMRX_DAC_EQ_NONE;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_CLASSICAL:
        return AC6966YY_FMRX_DAC_EQ_CLASSICAL;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_POP:
        return AC6966YY_FMRX_DAC_EQ_POP;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_ROCK:
        return AC6966YY_FMRX_DAC_EQ_ROCK;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_JAZZ:
        return AC6966YY_FMRX_DAC_EQ_JAZZ;
        break;
    case HUDI_BLUETOOTH_FMRX_DAC_EQ_KNOCK:
        return AC6966YY_FMRX_DAC_EQ_KNOCK;
        break;
    }

    return -1;
}

static inline int map_a2dp_status(hudi_bluetooth_ac6966yy_a2dp_playing_status_e t)
{
    switch (t) {
    default:
        return -1;
        break;
    case AC6966YY_A2DP_STATUS_INITING:
        return HUDI_BLUETOOTH_A2DP_STATUS_INITING;
        break;
    case AC6966YY_A2DP_STATUS_WAITING:
        return HUDI_BLUETOOTH_A2DP_STATUS_WAITING;
        break;
    case AC6966YY_A2DP_STATUS_RECONN:
        return HUDI_BLUETOOTH_A2DP_STATUS_RECONN;
        break;
    case AC6966YY_A2DP_STATUS_IDLE:
        return HUDI_BLUETOOTH_A2DP_STATUS_IDLE;
        break;
    case AC6966YY_A2DP_STATUS_IN_CALL:
        return HUDI_BLUETOOTH_A2DP_STATUS_IN_CALL;
        break;
    case AC6966YY_A2DP_STATUS_STREAMING:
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
    unsigned char   cmd_value[AC6966YY_FRAME_CMD_BUFFER_SIZE];
    unsigned short  checksum;
} hudi_bluetooth_ac6966yy_frame_t;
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
    uint8_t cmd_value[AC6966YY_FRAME_CMD_BUFFER_SIZE];
    uint16_t checksum;
} hudi_bluetooth_ac6966yy_frame_t;

static hudi_bluetooth_ac6966yy_frame_t g_ac6966yy_tx_frame;
static char g_ac6966yy_tx_buf[AC6966YY_PROTOCOL_FRAME_SIZE];

static void _hudi_bluetooth_ac6966yy_checksum_calc(hudi_bluetooth_ac6966yy_frame_t *frame)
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

static int _hudi_bluetooth_ac6966yy_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ac6966yy_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ac6966yy_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < AC6966YY_MIN_FRMAE_SIZE)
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

    if (frame.frame_len < AC6966YY_MIN_FRMAE_SIZE || frame.frame_len > AC6966YY_PROTOCOL_FRAME_SIZE)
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

    if(frame.cmd_len > (frame.frame_len - AC6966YY_MIN_FRMAE_SIZE)) {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }
    memcpy(frame.cmd_value, offset, frame.cmd_len);
    offset += frame.cmd_len;
    _hudi_bluetooth_ac6966yy_checksum_calc(&frame);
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

static int _hudi_bluetooth_ac6966yy_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ac6966yy_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ac6966yy_frame_fmt_package(char *buf, int len, hudi_bluetooth_ac6966yy_frame_t *frame)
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
    _hudi_bluetooth_ac6966yy_checksum_calc(frame);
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

static void _hudi_bluetooth_ac6966yy_extio_preproc(hudi_handle handle, hudi_bluetooth_ac6966yy_frame_t* frame)
{
    // TODO;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int pinpad = frame->cmd_value[0];
    int value = frame->cmd_value[1];
    if (pinpad == m_ac6966yy_dts_res.pinpad_lineout_det) 
    {
        /* 解析路径内禁止再走 UART 同步 status_get（会与 App 侧 GET 交错并可能死锁） */
        if (inst->module->status == HUDI_BLUETOOTH_STATUS_CONNECTED)
            return;

        int mute_prop = 1;
        /* mute polarity. mute enable is hight level */
        /* When btModule Lineout inserted, Pinpad io will pull down  */
        if (!value) {
            /* mute loudspeaker. earphone sound output */ 
            hudi_bluetooth_extio_output(handle, m_ac6966yy_dts_res.mute_gpios, mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout insert. LoudSpeaker mute\n");
        } else {
            hudi_bluetooth_extio_output(handle, m_ac6966yy_dts_res.mute_gpios, !mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout pull out. LoudSpeaker unmute\n");
        }
    }
}

/* 0x06 主动上报与 0xD1（应答 0xD0）使用同一套 BT_STATUS，与 hudi_bluetooth_connect_report_e 一致 */
static void ac6966yy_apply_connect_report_to_status(hudi_bluetooth_module_st *module, uint8_t r)
{
	switch ((hudi_bluetooth_connect_report_e)r) {
	case HUDI_BLUETOOTH_CONNECT_REPORT_DISCONNECTED:
	case HUDI_BLUETOOTH_CONNECT_REPORT_SHUTDOWN_REQUEST:
		module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
		module->dac = -1;
		module->audio_volume = -1;
		memset(module->host_name, 0, sizeof(module->host_name)); /* 新连接前清缓存，确保下次 GetDeviceName 重新拉取 */
		break;
	case HUDI_BLUETOOTH_CONNECT_REPORT_CONNECTED:
		module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
		break;
	default:
		break;
	}
}
static void ac6966yy_apply_on_stat_to_status(hudi_bluetooth_module_st *module, uint8_t on_stat)
{
	if (on_stat == (uint8_t)HUDI_BLUETOOTH_ON_STAT_ACC ||
	    on_stat == (uint8_t)HUDI_BLUETOOTH_ON_STAT_COLD) {
		module->bt_on_stat = on_stat;
		/* ACC/cold-start is a power-state report, not a disconnect report.
		 * Preserve an already connected phone state so a subsequent D0 query
		 * does not incorrectly turn the top-bar icon gray. */
		if (module->status != HUDI_BLUETOOTH_STATUS_CONNECTED)
			module->status = HUDI_BLUETOOTH_STATUS_ACTIVE;
		else
			hudi_log(HUDI_LL_DEBUG,
				"AC6966YY keep CONNECTED on power-state report %u\n",
				(unsigned)on_stat);
	}
}

static void ac6966yy_notify_connect_report(hudi_handle handle,
    hudi_bluetooth_instance_t *inst, uint8_t report)
{
    if ((report == (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_DISCONNECTED ||
         report == (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_CONNECTED) &&
        !s_ac6966yy_allow_connect_report) {
        s_ac6966yy_pending_connect_report = report;
        hudi_log(HUDI_LL_NOTICE, "AC6966YY defer connect report %u before RF on\n",
            (unsigned)report);
        return;
    }
    if (report == (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_DISCONNECTED ||
        report == (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_CONNECTED) {
        if (s_ac6966yy_last_connect_report == report)
            return;
        s_ac6966yy_last_connect_report = report;
    }
    if (inst->notifier)
        inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE,
            (void *)(uintptr_t)report, inst->user_data);
}
static void ac6966yy_notify_on_stat(hudi_handle handle,
    hudi_bluetooth_instance_t *inst, uint8_t on_stat)
{
    s_ac6966yy_on_stat_needs_republish = 1;
    if (inst->notifier)
        inst->notifier(handle, HUDI_BLUETOOTH_EVT_BT_ON_STAT_UPDATE,
            (void *)(uintptr_t)on_stat, inst->user_data);
}
static void ac6966yy_republish_on_stat(hudi_handle handle,
    hudi_bluetooth_instance_t *inst)
{
    uint8_t on_stat;

    if (!s_ac6966yy_on_stat_needs_republish)
        return;
    on_stat = inst->module->bt_on_stat;
    if (on_stat != (uint8_t)HUDI_BLUETOOTH_ON_STAT_ACC &&
        on_stat != (uint8_t)HUDI_BLUETOOTH_ON_STAT_COLD)
        return;

    s_ac6966yy_on_stat_needs_republish = 0;
    if (inst->notifier)
        inst->notifier(handle, HUDI_BLUETOOTH_EVT_BT_ON_STAT_UPDATE,
            (void *)(uintptr_t)on_stat, inst->user_data);
    hudi_log(HUDI_LL_NOTICE, "AC6966YY republish on_stat %u after RF on\n",
        (unsigned)on_stat);
}
static void ac6966yy_enable_connect_reports(hudi_handle handle,
    hudi_bluetooth_instance_t *inst)
{
    uint8_t pending = s_ac6966yy_pending_connect_report;
    s_ac6966yy_allow_connect_report = 1;
    s_ac6966yy_pending_connect_report = AC6966YY_PENDING_CONNECT_NONE;
    if (pending == AC6966YY_PENDING_CONNECT_NONE ||
        pending == (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_DISCONNECTED)
        return;
    ac6966yy_notify_connect_report(handle, inst, pending);
}
static int hudi_bluetooth_ac6966yy_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e* status);

/* SCO断开有两种可能：通话结束，或手机端把通话音频切到手机（通话仍继续）。
 * 延时后向模组查询真实通话状态：确认为IDLE才结束通话，否则保持通话。 */
static void *ac6966yy_sco_drop_check_thread(void *arg)
{
    hudi_handle handle = (hudi_handle)arg;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_call_status_e status;

    usleep(400 * 1000); /* 等模组自身的通话状态0xDB上报先到 */

    if (inst->module->call_status != HUDI_BLUETOOTH_CALL_STATUS_IN_CALL &&
        inst->module->call_status != HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT)
        return NULL; /* 通话状态已由0xDB上报更新，无需处理 */

    if (hudi_bluetooth_ac6966yy_call_status_get(handle, &status) != 0)
        return NULL; /* 查询失败（总线忙）：保持通话，等0xDB上报给出真实状态 */
    if (status != HUDI_BLUETOOTH_CALL_STATUS_IDLE)
        return NULL; /* 模组确认通话仍在：音频已切到手机端，保持通话 */

    inst->module->dac = -1;
    inst->module->call_status = HUDI_BLUETOOTH_CALL_STATUS_IDLE;
    ac6966yy_call_phone_cache_clear();
    if (inst->notifier)
        inst->notifier(handle, HUDI_BLUETOOTH_EVT_CALL_STATUS_UPDATE,
            (void *)(uintptr_t)HUDI_BLUETOOTH_CALL_STATUS_IDLE, inst->user_data);
    return NULL;
}

static int _hudi_bluetooth_ac6966yy_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int name_len = 0;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ac6966yy_frame_t frame = {0};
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

    ret = _hudi_bluetooth_ac6966yy_proto_framecheck(buf, len);
    if (ret != HUDI_BLUETOOTH_FRAME_OK)
    {
        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR &&
            _hudi_bluetooth_ac6966yy_frame_fmt_package(buf, len, &frame) == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR &&
            frame.cmd_id == CMD_REPORT_BT_CALL_STATUS &&
            frame.cmd_len == 2 &&
            map_call_status((hudi_bluetooth_ac6966yy_call_status_e)frame.cmd_value[1]) != -1)
        {
            hudi_log(HUDI_LL_WARNING,
                     "[CALL] accept CALL_STATUS checksum mismatch: need_notify=%u raw=0x%02x calc=0x%04x\n",
                     frame.cmd_value[0], frame.cmd_value[1], frame.checksum);
        }
        else
        {
        hudi_log(HUDI_LL_DEBUG, "Protocol frame check error\n");
        return ret;
        }
    }
    else
    {
    ret = _hudi_bluetooth_ac6966yy_frame_fmt_package(buf, len, &frame);
    }

    if (ret != HUDI_BLUETOOTH_FRAME_OK &&
        !(ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR &&
          frame.cmd_id == CMD_REPORT_BT_CALL_STATUS))
    {
        if (frame.cmd_id == CMD_ACK_OK || frame.cmd_id == CMD_ACK_ERROR)
        {
            hudi_log(HUDI_LL_DEBUG, "ACK frame checksum error, force accept cmd_id=0x%02x\n", frame.cmd_id);
        }
        else
        {
        hudi_log(HUDI_LL_DEBUG, "Frame format package error\n");
        return ret;
        }
    }

    switch (frame.cmd_id)
    {
        case CMD_ACK_OK :
            if (inst->module->sync_flag)
            {
                if (inst->module->sync_wait_report_cmd != 0)
                {
                    hudi_log(HUDI_LL_DEBUG, "CMD ack ok deferred, wait report 0x%02x\n",
                        inst->module->sync_wait_report_cmd);
                    break;
                }
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                inst->module->sync_wait_report_cmd = 0;
                hudi_log(HUDI_LL_DEBUG, "CMD ack ok\n");
            }
            ac6966yy_tx_cmd_complete();
            break;
        case CMD_ACK_ERROR:
            if (inst->module->sync_flag)
            {
                module->ret_code = frame.cmd_value[0];
                inst->module->sync_flag = 0;
                inst->module->sync_wait_report_cmd = 0;
                hudi_log(HUDI_LL_DEBUG, "CMD ack error\n");
            }
            ac6966yy_tx_cmd_complete();
            break;
        case CMD_REPORT_BT_CONNECT:
        {
            if (frame.cmd_len < 1)
                break;
            uint8_t r = frame.cmd_value[0];
            if (r > (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_SHUTDOWN_REQUEST) {
                hudi_log(HUDI_LL_WARNING, "CMD 0x06 ignore invalid connect value %u\n", r);
                break;
            }
            ac6966yy_apply_connect_report_to_status(module, r);
            ac6966yy_notify_connect_report(handle, inst, r);
            if (inst->module->sync_flag &&
                inst->module->sync_wait_report_cmd == CMD_REPORT_DEVICE_STATUS) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;
        }
        case CMD_REPORT_BT_ON_STAT:
        {
            if (frame.cmd_len < 1)
                break;
            uint8_t v = frame.cmd_value[0];
            ac6966yy_apply_on_stat_to_status(module, v);
            if (v == (uint8_t)HUDI_BLUETOOTH_ON_STAT_ACC ||
                v == (uint8_t)HUDI_BLUETOOTH_ON_STAT_COLD) {
                ac6966yy_notify_on_stat(handle, inst, v);
            } else {
                hudi_log(HUDI_LL_WARNING, "CMD 0x09 unknown on_stat value %u\n", v);
            }
            if (inst->module->sync_flag &&
                inst->module->sync_wait_report_cmd == CMD_REPORT_BT_ON_STAT) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;
        }

        case CMD_REPORT_SPP_CONNECT:
            spp_packet.data = frame.cmd_value;
            spp_packet.len = frame.cmd_len;
            if (inst->notifier)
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
            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_RX_PACKET, (void *)&spp_packet, user_data);
            break;
        case CMD_REPORT_HOST_NAME:
            memset(module->host_name, 0, sizeof(module->host_name));
            name_len = frame.cmd_len >= sizeof(module->host_name) ? (sizeof(module->host_name) - 1) : frame.cmd_len;
            memcpy(module->host_name, frame.cmd_value, name_len);
            /* GET 0xC6 以 REPORT 0xC7 携带数据，与 0xA4/0xA5 相同而非仅靠 ACK */
            if (inst->module->sync_flag &&
                inst->module->sync_wait_report_cmd == CMD_REPORT_HOST_NAME) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;
        case CMD_REPORT_HOST_MAC:
            memset(module->host_mac, 0, sizeof(module->host_mac));
            memcpy(module->host_mac, frame.cmd_value, frame.cmd_len);
            break;
        case CMD_REPORT_SPP_DISCONNECT:
            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_DISCONNECT, NULL, user_data);
            break;
        case CMD_REPORT_BT_VERSION :
            memset(module->firmware_ver, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->firmware_ver, frame.cmd_value, frame.cmd_len);
            /* GET 0xA4 常以 REPORT 0xA5 应答而非单独 ACK */
            if (inst->module->sync_flag) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;
        case CMD_REPORT_DEVICE_STATUS:
            /* 0xD1 应答 0xD0：BT_STATUS 与 0x06 同一枚举，同步更新 module->status */
            if (frame.cmd_len >= 1) {
                uint8_t r = frame.cmd_value[0];
                hudi_bluetooth_status_e prev_sta = module->status;
                if (r <= (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_SHUTDOWN_REQUEST) {
                ac6966yy_apply_connect_report_to_status(module, r);
                if (module->status != prev_sta ||
                        r != (uint8_t)HUDI_BLUETOOTH_CONNECT_REPORT_CONNECTED) {
                    ac6966yy_notify_connect_report(handle, inst, r);
                    }
                }
            }
            if (inst->module->sync_flag) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;

        case CMD_REPORT_BT_DAC:
            if (frame.cmd_len < 1)
                break;
            module->dac = frame.cmd_value[0];
            if (inst->module->sync_flag &&
                inst->module->sync_wait_report_cmd == CMD_REPORT_BT_DAC) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;
        case CMD_GET_BT_VOL:
            if (frame.cmd_len < 1)
                break;
            module->audio_volume = frame.cmd_value[0];
            if (inst->module->sync_flag &&
                inst->module->sync_wait_report_cmd == CMD_GET_BT_VOL) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
            break;

        case CMD_REPORT_BT_CALL_STATUS:
        {
            int need_notify = frame.cmd_value[0];
            uint8_t raw_status = frame.cmd_value[1];
            int s = map_call_status(raw_status);
            hudi_log(HUDI_LL_NOTICE, "[CALL] REPORT_BT_CALL_STATUS: need_notify=%d raw=0x%02x mapped=%d (prev=%d)\n",
                     need_notify, raw_status, s, module->call_status);
            if (s == -1)
            {
                hudi_log(HUDI_LL_ERROR, "reporting invalid status: %d\n", raw_status);
                break;
            }

            int prev_status = module->call_status;
            module->call_status = s;
            if (s == HUDI_BLUETOOTH_CALL_STATUS_IDLE)
                ac6966yy_call_phone_cache_clear();
            else if ((s == HUDI_BLUETOOTH_CALL_STATUS_CALL_IN ||
                      s == HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT) &&
                     prev_status != s)
                /* [挂断后来电显示上一通号码] 模组上报序列不保证两通电话
                 * 中间有 idle（呼出 3 未收到挂断 1 直接来电 2 的丢帧场景，
                 * 同族问题：拨号后先报 idle 再报 outgoing）。任何"新呼叫
                 * 建立"转移都必须清号码缓存，否则 phone_number_get 的
                 * 缓存优先分支会把上一通号码当本通来电返回。 */
                ac6966yy_call_phone_cache_clear();
            if (prev_status != s &&
                (s == HUDI_BLUETOOTH_CALL_STATUS_IDLE ||
                 prev_status == HUDI_BLUETOOTH_CALL_STATUS_IDLE ||
                 s == HUDI_BLUETOOTH_CALL_STATUS_IN_CALL)) {
                module->dac = -1;
                module->audio_volume = -1;
            }
            if (need_notify || (s != prev_status)) {
                if (inst->notifier)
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

            if (frame.cmd_len < 2) {
                hudi_log(HUDI_LL_WARNING,
                    "AC6966YY PBAP report 0x%02x too short: %u\n",
                    (unsigned)frame.cmd_id, (unsigned)frame.cmd_len);
                output_pbap_unlock();
                break;
            }
            uint8_t no = frame.cmd_value[PBAP_IDX_NO];
            int type = frame.cmd_value[PBAP_IDX_TYPE];

            if (type == AC6966YY_BPAP_ITEM_END ||
                type == AC6966YY_PBAP_ITEM_END_CLOSE)
            {
                atomic_store(&g_pbap_end, true);
                if (inst->module->sync_flag) {
                    inst->module->ret_code = 0;
                    inst->module->sync_flag = 0;
                    inst->module->sync_wait_report_cmd = 0;
                    ac6966yy_tx_cmd_complete();
                }
                output_pbap_unlock();
                break;
            }

            type = map_pbap_type(type);

            if (type == -1)
            {
                hudi_log(HUDI_LL_ERROR, "invalid pbap item type: %d, no=%u\n",
                    frame.cmd_value[PBAP_IDX_TYPE], (unsigned)no);
                output_pbap_unlock();
                break;
            }

            if (type != HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME && frame.cmd_id == CMD_REPORT_BT_PBAP_NAME)
            {
                output_pbap_unlock();
                break;
            }

            assert(module->pbap_list);

            if (frame.cmd_len < PBAP_IDX_NAME_START) {
                output_pbap_unlock();
                break;
            }
            uint8_t name_len = frame.cmd_value[PBAP_IDX_NAME_LEN];
            size_t phone_num_len_idx = PBAP_IDX_PHONE_NUM_LEN(name_len);
            if (phone_num_len_idx >= frame.cmd_len) {
                hudi_log(HUDI_LL_WARNING,
                    "AC6966YY PBAP invalid name length %u, frame len=%u\n",
                    (unsigned)name_len, (unsigned)frame.cmd_len);
                output_pbap_unlock();
                break;
            }
            const char* name = (const char*)&frame.cmd_value[PBAP_IDX_NAME_START];
            uint8_t phone_num_len = frame.cmd_value[phone_num_len_idx];
            size_t date_len_idx = PBAP_IDX_DATE_LEN(name_len, phone_num_len);
            if (date_len_idx >= frame.cmd_len) {
                hudi_log(HUDI_LL_WARNING,
                    "AC6966YY PBAP invalid phone length %u, frame len=%u\n",
                    (unsigned)phone_num_len, (unsigned)frame.cmd_len);
                output_pbap_unlock();
                break;
            }
            const char* phone_num = (const char*)&frame.cmd_value[PBAP_IDX_PHONE_NUM_START(name_len)];
            uint8_t date_len = frame.cmd_value[date_len_idx];
            size_t date_end = PBAP_IDX_DATE_START(name_len, phone_num_len) + date_len;
            if (date_end > frame.cmd_len) {
                hudi_log(HUDI_LL_WARNING,
                    "AC6966YY PBAP invalid date length %u, frame len=%u\n",
                    (unsigned)date_len, (unsigned)frame.cmd_len);
                output_pbap_unlock();
                break;
            }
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
            if (frame.cmd_len > 0) {
                if (inst->module->sync_flag ||
                    module->call_status != HUDI_BLUETOOTH_CALL_STATUS_IDLE) {
                    ac6966yy_call_phone_cache_store(frame.cmd_value, frame.cmd_len);
                }
                /* 空闲态孤儿 0xdf 静默丢弃（迟到应答，不落缓存） */
            }
            if (module->output_phone_number != NULL) {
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
            }
            if (inst->module->sync_flag) {
                inst->module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }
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

            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_MUSIC_TRACKS_UPDATE, o, user_data);
            break;
        }

        case CMD_REPORT_BT_FMRX_PLAYING_FREQUENCY:
        {
            uint16_t frequency = 0;
            memcpy(&frequency, frame.cmd_value, sizeof(frequency));
            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_FMRX_FREQUENCY_UPDATE, (void*)(uintptr_t)(frequency), user_data);
            break;
        }

        case CMD_REPORT_HOST_DATE_TIME:
        {
            if (frame.cmd_len < (sizeof(hudi_bluetooth_ac6966yy_date_time_t) + 1)) {
                hudi_log(HUDI_LL_WARNING, "AC6966YY host date time report too short: %u\n",
                    (unsigned)frame.cmd_len);
                break;
            }
            hudi_bluetooth_ac6966yy_date_time_t date_time = { 0 };
            int need_notify = frame.cmd_value[0];
            memcpy(&date_time, &frame.cmd_value[1], sizeof(date_time));
            module->date_time = ac6966yy_date_time_to_date_time(&date_time);
            if (need_notify) {
                if (inst->notifier)
                    inst->notifier(handle, HUDI_BLUETOOTH_EVT_DATE_TIME_UPDATE, (void*)&module->date_time, user_data);
            }
            break;
        }

        case CMD_REPORT_SOC_DATE_TIME:
        {
            hudi_bluetooth_ac6966yy_date_time_t date_time = { 0 };
            uint8_t bt_status;

            if (frame.cmd_len < (sizeof(date_time) + 1)) {
                hudi_log(HUDI_LL_WARNING, "AC6966YY SOC date time report too short: %u\n",
                    (unsigned)frame.cmd_len);
                break;
            }

            memcpy(&date_time, frame.cmd_value, sizeof(date_time));
            bt_status = frame.cmd_value[sizeof(date_time)];
            module->soc_date_time = ac6966yy_date_time_to_date_time(&date_time);

            if (inst->module->sync_flag &&
                inst->module->sync_wait_report_cmd == CMD_REPORT_SOC_DATE_TIME) {
                inst->module->sync_wait_report_cmd = 0;
                module->ret_code = 0;
                inst->module->sync_flag = 0;
                ac6966yy_tx_cmd_complete();
            }

            if (bt_status == 1 && inst->notifier) {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_SOC_DATE_TIME_UPDATE,
                    (void *)&module->soc_date_time, user_data);
            } else if (bt_status > 1) {
                hudi_log(HUDI_LL_WARNING, "AC6966YY SOC date time invalid BT status: %u\n",
                    (unsigned)bt_status);
            }
            break;
        }

        case CMD_REPORT_BT_MUSIC_PLAYING_TIME:
        {
            hudi_bluetooth_ac6966yy_music_playing_time_t music_playing_time = { 0 };
            memcpy(&music_playing_time, frame.cmd_value, sizeof(music_playing_time));
            module->music_playing_time = ac6966yy_music_playing_time_to_music_playing_time(&music_playing_time);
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
                if (inst->notifier)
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

            int prev_sco = module->calling_sco_status;
            module->calling_sco_status = s;
            if (s == HUDI_BLUETOOTH_CALLING_SCO_STATUS_DISCONNECTED &&
                (module->call_status == HUDI_BLUETOOTH_CALL_STATUS_IN_CALL ||
                 module->call_status == HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT)) {
                /* SCO断开不等于通话结束：手机端把通话音频切到手机时SCO同样断开。
                 * 延时查询模组真实通话状态，确认为IDLE才结束通话 */
                pthread_t id;
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
                pthread_attr_setstacksize(&attr, 0x2000);
                if (pthread_create(&id, &attr, ac6966yy_sco_drop_check_thread, handle) != 0)
                    hudi_log(HUDI_LL_ERROR, "[CALL] sco drop check thread create failed\n");
                pthread_attr_destroy(&attr);
            }
            if (need_notify || s != prev_sco) {
                if (inst->notifier)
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
            if (inst->notifier)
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

            _hudi_bluetooth_ac6966yy_extio_preproc(handle, &frame);
            if (inst->notifier)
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
            ac6966yy_adc_voltage_fill_dts_map(adc_voltage);
            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_BT_ADC_VOLTAGE, (void *)adc_voltage, user_data);
            break;
        }
#if 0
        case CMD_REPORT_CONNECT_RESULTS:
            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_RES, NULL, user_data);
            break;
        case CMD_REPORT_DISCONNECT_RESULTS:
            if (inst->notifier)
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
static int hudi_bluetooth_ac6966yy_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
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

        ret = _hudi_bluetooth_ac6966yy_frame_parse(handle, buf, buf_len);
        /* ret < 0  frame parse error, parsed n byte or parsed n frame and last n byte */

        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ac6966yy_proto_resync(buf, buf_len);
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
static int _hudi_bluetooth_ac6966yy_frame_fmt_parse2buf(hudi_bluetooth_ac6966yy_frame_t *frame, char *buf)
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


static int _hudi_bluetooth_ac6966yy_proto_write(hudi_handle handle, hudi_bluetooth_ac6966yy_cmd_id_e proto_cmd, const char* cmd_value, int cmd_len)
{
    char *buf = g_ac6966yy_tx_buf;
    hudi_bluetooth_ac6966yy_frame_t *frame = &g_ac6966yy_tx_frame;
    int ret = 0;

    if (cmd_len < 0 || cmd_len > AC6966YY_FRAME_CMD_BUFFER_SIZE)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966YY protocol invalid cmd_len %d\n", cmd_len);
        return -1;
    }

    if (proto_cmd != CMD_SET_BT_MUTE_STATUS)
        s_ac6966yy_mute_state_cached = -1;
    ret = ac6966yy_tx_wait_idle();
    if (ret != 0)
        return ret;

    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (inst && inst->inited && inst->fd >= 0) {
        char drain[64];
        while (read(inst->fd, drain, sizeof(drain)) > 0) {
            /* Preserve the existing pre-command drain. */
        }
    }
    memset(frame, 0, sizeof(*frame));
    memset(buf, 0, AC6966YY_PROTOCOL_FRAME_SIZE);

    frame->frame_head = 0xac69;
    frame->cmd_len = cmd_len;
    frame->frame_len = AC6966YY_MIN_FRMAE_SIZE + frame->cmd_len;
    frame->frame_id = 0x00;
    if (cmd_value)
    {
        memcpy(frame->cmd_value, cmd_value, frame->cmd_len);
    }
    frame->cmd_id = proto_cmd;
    _hudi_bluetooth_ac6966yy_checksum_calc(frame);

    _hudi_bluetooth_ac6966yy_frame_fmt_parse2buf(frame, buf);

#if 0
    printf("tx_buf:");
    for (int i = 0; i < frame->frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
    s_ac6966yy_tx_inflight = 1;
    ret = hudi_bluetooth_write(handle, (uint8_t *)buf, frame->frame_len);
    if (ret < 0) {
        s_ac6966yy_tx_inflight = 0;
        return ret;
    }
    if (!s_ac6966yy_first_proto_tx_done) {
        s_ac6966yy_first_proto_tx_done = 1;
        ac6966yy_schedule_on_stat_query(handle);
    }

    return ret;
}
#define AC6966YY_FMRX_DAC_EQ_BOOT_DEFAULT AC6966YY_FMRX_DAC_EQ_NONE
static void ac6966yy_boot_module_state_assert(hudi_handle handle)
{
    int round;
    for (round = 0; round < 3; round++) {
        if (hudi_bluetooth_ac6966yy_fmrx_dac_eq_mode_set(handle,
                AC6966YY_FMRX_DAC_EQ_BOOT_DEFAULT) == 0)
            break;
        usleep(100 * 1000);
    }
}

static int hudi_bluetooth_ac6966yy_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    ac6966yy_republish_on_stat(handle, inst);

    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_RF_ON, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        goto done;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        goto done;
    }

    ret = inst->module->ret_code;
    if (ret == 0) {
        uint8_t on_stat = 0;
        inst->module->audio_volume = -1;
        inst->module->dac = -1;
        if (hudi_bluetooth_ac6966yy_bt_on_stat_get(handle, &on_stat) != 0)
            hudi_log(HUDI_LL_WARNING,
                "AC6966YY CMD 0x08 query after RF on failed\n");
        (void)ac6966yy_configure_pb7_avin(handle);
        (void)hudi_bluetooth_ac6966yy_dac_set(handle, AC6966YY_FIXED_DAC_GAIN);
    }
done:
    ac6966yy_boot_module_state_assert(handle);
    ac6966yy_enable_connect_reports(handle, inst);
    return ret;
}

static int hudi_bluetooth_ac6966yy_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_RF_OFF, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static volatile int s_ac6966yy_shutdown_sequence_scheduled;
static int hudi_bluetooth_ac6966yy_extio_pwm_set(hudi_handle handle, int pinpad, int freq, int duty);

static int hudi_bluetooth_ac6966yy_shutdown_ack_send(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_SHUTDOWN_ACK, NULL, 0);
    if (ret != 0) {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY shutdown_ack write error\n");
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0) {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY shutdown_ack timeout\n");
        return ret;
    }
    ret = inst->module->ret_code;
    hudi_log(HUDI_LL_NOTICE, "AC6966YY shutdown_ack (CMD 0x07) ret=%d\n", ret);
    return ret;
}

static void *hudi_bluetooth_ac6966yy_shutdown_sequence_task(void *param)
{
    hudi_handle handle = (hudi_handle)param;
    int ack_ret;
    int dim_ret = -1;
    int i;

    /* Leave the 0x06 receive callback before waiting for command ACKs. */
    usleep(20 * 1000);
    /* [问题124] 关机静音硬件序列（用户指定）：PB2 功放 mute → PB0 拉低，
     * 再走 PB10 压暗与 0x07 应答。模组收到 0x07 才断电，此前完成即可；
     * 各步尽力而为不阻塞后续（失败仅日志）。 */
    (void)hudi_bluetooth_ac6966yy_extio_func_set(handle,
        AC6966YY_PB2_PINPAD, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);
    (void)hudi_bluetooth_ac6966yy_extio_output(handle,
        AC6966YY_PB2_PINPAD, AC6966YY_PB2_MUTE_LEVEL);
    hudi_log(HUDI_LL_NOTICE, "AC6966YY shutdown PB2 mute done\n");
#if 0
    (void)hudi_bluetooth_ac6966yy_extio_func_set(handle,
        AC6966YY_PB0_PINPAD, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);
    (void)hudi_bluetooth_ac6966yy_extio_output(handle,
        AC6966YY_PB0_PINPAD, AC6966YY_PB0_LOW_LEVEL);
    hudi_log(HUDI_LL_NOTICE, "AC6966YY shutdown PB0 low done\n");
    #endif
    /* [问题123] 压暗是下次 ACC 上电背光起点的唯一保证（模组常供电、
     * PB10 保持上次值）；关机窗口 UART 应答偶发错配超时（曾见
     * shutdown_ack write error），单发失败会让下次上电背光先于 Logo
     * 亮——失败必须重试。 */
    for (i = 0; i < 3; ++i) {
        dim_ret = hudi_bluetooth_ac6966yy_extio_pwm_set(handle,
            16 * 1 + 10, 100, 100);
        if (dim_ret == 0)
            break;
        usleep(20 * 1000);
    }
    hudi_log(dim_ret == 0 ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
        "AC6966YY shutdown PB10 dim ret=%d\n", dim_ret);

    ack_ret = hudi_bluetooth_ac6966yy_shutdown_ack_send(handle);

    hudi_log(ack_ret == 0 ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
        "AC6966YY shutdown sequence ACK_ret=%d\n", ack_ret);
    __sync_lock_release(&s_ac6966yy_shutdown_sequence_scheduled);
    return NULL;
}

static int hudi_bluetooth_ac6966yy_bt_shutdown_ack(hudi_handle handle)
{
    pthread_t id;
    pthread_attr_t attr;
    int ret;

    if (__sync_lock_test_and_set(&s_ac6966yy_shutdown_sequence_scheduled, 1))
        return 0;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 0x2000);
    ret = pthread_create(&id, &attr,
        hudi_bluetooth_ac6966yy_shutdown_sequence_task, (void *)handle);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        __sync_lock_release(&s_ac6966yy_shutdown_sequence_scheduled);
        hudi_log(HUDI_LL_ERROR, "AC6966YY shutdown sequence task create failed ret=%d\n", ret);
        return -ret;
    }
    return 0;
}
#if 1
static int hudi_bluetooth_ac6966yy_firmware_ver_get(hudi_handle handle, char *fw)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    inst->module->sync_wait_report_cmd = CMD_REPORT_BT_VERSION;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_VERSION, NULL, 0);
    if (ret < 0)
    {
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    inst->module->sync_wait_report_cmd = 0;
    if (ret != 0)
    {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    inst->module->sync_flag = 0;
    memcpy(fw, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_wait_report_cmd = CMD_REPORT_DEVICE_STATUS;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_DEVICE_STATUS, NULL, 0);
    if (ret < 0) {
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        *sta = inst->module->status;
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    inst->module->sync_wait_report_cmd = 0;
    *sta = inst->module->status;
    if (ret != 0) {
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }
    inst->module->sync_flag = 0;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_bt_on_stat_get(hudi_handle handle, uint8_t *on_stat)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    if (!on_stat)
        return ret;
    inst->module->sync_wait_report_cmd = CMD_REPORT_BT_ON_STAT;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_ON_STAT, NULL, 0);
    if (ret < 0) {
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966yy CMD 0x08 write error %d\n", __LINE__);
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    inst->module->sync_wait_report_cmd = 0;
    if (ret != 0) {
        inst->module->sync_flag = 0;
        return ret;
    }
    *on_stat = inst->module->bt_on_stat;
    inst->module->sync_flag = 0;
    if (*on_stat != (uint8_t)HUDI_BLUETOOTH_ON_STAT_ACC &&
        *on_stat != (uint8_t)HUDI_BLUETOOTH_ON_STAT_COLD) {
        hudi_log(HUDI_LL_WARNING, "CMD 0x08/0x09 invalid on_stat %u\n", *on_stat);
        return -1;
    }
    return inst->module->ret_code;
}

#endif



static int hudi_bluetooth_ac6966yy_spp_write(hudi_handle handle, char *data, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_SPP_TX_DATA, data, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

#if 0
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }
    ret = inst->module->ret_code;
#endif

    return ret;
}

static int hudi_bluetooth_ac6966yy_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_LOCAL_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_LOCAL_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_mac_addr_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_MAC_ADDR, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(addr, inst->module->mac_addr, sizeof(inst->module->mac_addr));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6966yy_host_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    if (inst->module->host_name[0] != '\0') {
        memcpy(name, inst->module->host_name, sizeof(inst->module->host_name));
        return 0;
    }

    inst->module->sync_wait_report_cmd = CMD_REPORT_HOST_NAME;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_HOST_NAME, NULL, 0);
    if (ret < 0)
    {
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    inst->module->sync_wait_report_cmd = 0;
    if (ret != 0)
    {
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    inst->module->sync_flag = 0;
    memcpy(name, inst->module->host_name, sizeof(inst->module->host_name));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6966yy_host_mac_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_HOST_MAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(addr, inst->module->host_mac, sizeof(inst->module->host_mac));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6966yy_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_DEVICE_DISCONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6966yy_reconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_DEVICE_RECONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac6966yy_ignore(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_DEVICE_DELETE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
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
        return AC6966YY_APP_TASK_DUMMY;
    case HUDI_BLUETOOTH_APP_TASK_IIS:
        return AC6966YY_APP_TASK_IIS;
    case HUDI_BLUETOOTH_APP_TASK_BT:
        return AC6966YY_APP_TASK_BT;
    case HUDI_BLUETOOTH_APP_TASK_FMRX:
        return AC6966YY_APP_TASK_FMRX;
    case HUDI_BLUETOOTH_APP_TASK_SPDIF:
        return AC6966YY_APP_TASK_SPDIF;
    case HUDI_BLUETOOTH_APP_TASK_AV_IN:
        return AC6966YY_APP_TASK_AV_IN;
    default:
        return -1;
    }

    return -1;
}

static int hudi_bluetooth_ac6966yy_app_task_set(hudi_handle handle, hudi_bluetooth_app_task_e task)
{
    int ret = -1;
    int t = map_bluetooth_app_task(task);
    if (t < 0)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    char cmd_value[1] = { t };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_APP_TASK, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    if (ret == 0)
    {
        if (inst->module->audio_volume >= 0)
            hudi_log(HUDI_LL_NOTICE,
                "AC6966YY task switch (0x04) invalidates cached volume %d\n",
                inst->module->audio_volume);
        inst->module->audio_volume = -1;
    }
    return ret;
}

static int hudi_bluetooth_ac6966yy_dac_set(hudi_handle handle, uint8_t dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    uint8_t out_dac = dac;
    if (out_dac > AC6966YY_MAX_DAC_RANGE)
        out_dac = AC6966YY_MAX_DAC_RANGE;
    if (inst->module->dac >= 0 &&
        out_dac == (uint8_t)inst->module->dac)
        return 0;
    inst->module->sync_flag = 1;
    char cmd_value[1] = { out_dac };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_DAC, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    if (ret == 0)
        inst->module->dac = (int)out_dac;
    return ret;
}
static int ac6966yy_configure_pb7_avin(hudi_handle handle)
{
    int ret;
    ret = hudi_bluetooth_ac6966yy_extio_func_set(handle,
        AC6966YY_PB7_PINPAD,
        HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);
    if (ret != 0)
        return ret;
    ret = hudi_bluetooth_ac6966yy_extio_output(handle,
        AC6966YY_PB7_PINPAD, AC6966YY_PB7_AVIN_LEVEL);
    return ret;
}

static int hudi_bluetooth_ac6966yy_dac_get(hudi_handle handle, int *dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    if (!dac)
        return -1;
    inst->module->sync_flag = 1;
    inst->module->sync_wait_report_cmd = CMD_REPORT_BT_DAC;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_DAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    *dac = inst->module->dac;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_music_cmd_send(hudi_handle handle, uint8_t value)
{
    int ret;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    uint8_t cmd_value[1] = { value };
/* 与 AC6956CGX 类似：音量走 DAC 增益命令，避免 hsvc 调 volume 时接口为空 */
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_MUSIC,
                                                cmd_value, sizeof(cmd_value));
    if (ret < 0) {
        hudi_log(HUDI_LL_ERROR, "AC6966YY music cmd write error, value=%u\n",
                 value);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0) {
        hudi_log(HUDI_LL_ERROR, "AC6966YY music cmd response timeout, value=%u\n",
                 value);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }
    return inst->module->ret_code;
}
static int hudi_bluetooth_ac6966yy_volume_set(hudi_handle handle, int vol)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int ret;
    uint8_t value;
    if (vol < 0)
        vol = 0;
    if (vol > AC6966YY_MAX_DAC_RANGE)
        vol = AC6966YY_MAX_DAC_RANGE;

    if (inst->module->audio_volume >= 0 && vol == inst->module->audio_volume)
        return 0;
    value = (uint8_t)vol;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_VOL,
                                                &value, sizeof(value));
    if (ret < 0) {
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        inst->module->audio_volume = -1;
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0) {
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        inst->module->audio_volume = -1;
        return ret;
    }
    ret = inst->module->ret_code;
    if (ret == 0) {
        inst->module->audio_volume = vol;
    }
    return ret;
}

static int hudi_bluetooth_ac6966yy_volume_get(hudi_handle handle, int *vol)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int ret;
    if (!vol)
        return -1;
    inst->module->sync_flag = 1;
    inst->module->sync_wait_report_cmd = CMD_GET_BT_VOL;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_VOL, NULL, 0);
    if (ret < 0) {
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0) {
        inst->module->sync_wait_report_cmd = 0;
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }
    *vol = inst->module->audio_volume;
    return inst->module->ret_code;
}

static int hudi_bluetooth_ac6966yy_dial_back(hudi_handle handle, size_t len, const char *number) {
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_CALL_BACK, number, len);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e* status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    hudi_log(HUDI_LL_NOTICE, "[CALL] call_status_get: entry, current_module_status=%d\n", inst->module->call_status);
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_CALL_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);

    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);

        return ret;
    }

    *status = inst->module->call_status;
    ret = inst->module->ret_code;
    hudi_log(HUDI_LL_NOTICE, "[CALL] call_status_get: exit, got_status=%d ret=%d\n", *status, ret);
    return ret;
}

static int hudi_bluetooth_ac6966yy_call_answer(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { AC6966YY_CALL_ANSWER };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_CALL_STATUS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_call_reject(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    /* 来电(2)发 0x01 会接听；拒接发 0x02，通话中挂断发 0x01 */
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { AC6966YY_CALL_REJECT };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_CALL_STATUS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;

    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_report_music_track_detials_enabled_set(hudi_handle handle, bool enabled)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { enabled ? 1 : 0 };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_MUSIC_TRACK_DETIALS, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_music_play_ctrl(hudi_handle handle, hudi_bluetooth_music_ctrl_e ctrl)
{
    int c = map_music_ctrl(ctrl);
    if (c == -1)
        return -1;
    return hudi_bluetooth_ac6966yy_music_cmd_send(handle, (uint8_t)c);


}

static int hudi_bluetooth_ac6966yy_key_music(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_KEY_MUSIC, NULL, 0);
    if (ret < 0) {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0) {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }
    return inst->module->ret_code;
}
static int hudi_bluetooth_ac6966yy_fmtx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { on ? 1 : 0 };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMTX_ON, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmrx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { on ? 1 : 0 };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMRX_ON, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmrx_search(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMRX_SEARCH, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmtx_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { power };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMTX_POWER, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmrx_dac_output_lr_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_output_way_e output)
{
    int ret = -1;
    int i = map_fmrx_dac_output_lr(output);
    if (i == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { i };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMRX_DAC_OUTPUT_LR, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmrx_search_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { power };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMRX_SEARCH_POWER, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmrx_dac_eq_mode_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode)
{
    int ret = -1;
    int i = map_fmrx_dac_eq_mode(mode);
    if (i == -1)
        return ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;
    uint8_t cmd_value[] = { i };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMRX_DAC_EQ, cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static inline int hudi_bluetooth_ac6966yy_pbap_get(hudi_handle handle,
    hudi_bluetooth_ac6966yy_cmd_id_e cmd,
    hudi_bluetooth_pbap_list_t* l) {
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    inst->module->pbap_list = l;

    atomic_store(&g_pbap_end, false);
    inst->module->sync_wait_report_cmd =
        (cmd == CMD_GET_BT_PBAP) ? CMD_REPORT_BT_PBAP_NAME : CMD_REPORT_BT_PBAP_PART;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, cmd, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write cmd: %d error\n", cmd);
        inst->module->pbap_list = NULL;
        inst->module->sync_flag = 0;
        inst->module->sync_wait_report_cmd = 0;
        return ret;
    }

    while (!atomic_load(&g_pbap_end))
    {
        ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_PBAP_ACK_TIMEOUT);
        if (ret != 0) {
            output_pbap_lock();
            if (l != NULL && l->count > 0) {
                hudi_log(HUDI_LL_NOTICE,
                    "AC6966YY PBAP cmd 0x%02x: timeout with %zu items, use partial list\n",
                    (unsigned)cmd, l->count);
                atomic_store(&g_pbap_end, true);
                ret = 0;
            }
            inst->module->pbap_list = NULL;
            inst->module->sync_flag = 0;
            inst->module->sync_wait_report_cmd = 0;
            output_pbap_unlock();
            ac6966yy_tx_cmd_complete();
            break;
        }
        if (!inst->module->sync_flag &&
            inst->module->sync_wait_report_cmd == 0 &&
            inst->module->ret_code != 0) {
            ret = inst->module->ret_code;
            inst->module->pbap_list = NULL;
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
    if (ret != 0 && l != NULL && l->count > 0)
        ret = 0;
    return ret;
}

static int hudi_bluetooth_ac6966yy_pbap_name_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    return hudi_bluetooth_ac6966yy_pbap_get(handle, CMD_GET_BT_PBAP, l);
}

static int hudi_bluetooth_ac6966yy_pbap_part_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    return hudi_bluetooth_ac6966yy_pbap_get(handle, CMD_GET_BT_PBAP_PART, l);
}

static int hudi_bluetooth_ac6966yy_phone_number_get(hudi_handle handle, hudi_bluetooth_phone_number_t** out)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->output_phone_number = out;   /* allow subsequent 0xdf fragments to be stored */
    if (out && ac6966yy_call_phone_cache_fill_out(out) == 0) {
        inst->module->ret_code = 0;
        return 0;
    }

    if (inst->module->call_status == HUDI_BLUETOOTH_CALL_STATUS_CALL_IN) {
        for (int i = 0; i < 10 && s_ac6966yy_call_phone_cache_len <= 0; i++)
            usleep(30000);
        if (out && ac6966yy_call_phone_cache_fill_out(out) == 0) {
            return 0;
        }
        return 0;
    }
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_CALL_PHONE_NUMBER, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        inst->module->sync_flag = 0;
        ac6966yy_tx_cmd_complete();
        if (out && ac6966yy_call_phone_cache_fill_out(out) == 0) {
            inst->module->ret_code = 0;
            return 0;
        }
        return ret;
    }

    ret = inst->module->ret_code;
    if (ret == 0 && out && *out == NULL)
        ac6966yy_call_phone_cache_fill_out(out);
    inst->module->output_phone_number = NULL;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmtx_frequency_set(hudi_handle handle, uint16_t frequency)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { 0 };
    memcpy(cmd_value, &frequency, sizeof(frequency));

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMTX_FREQUENCY, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_reboot(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_RESET, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    s_ac6966yy_pwm_freq_sent = 0;
    return ret;
}

static int hudi_bluetooth_ac6966yy_fmrx_search_range_set(hudi_handle handle, uint16_t lower, uint16_t upper)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[4] = { 0 };
    memcpy(&cmd_value[0], &lower, sizeof(lower));
    memcpy(&cmd_value[sizeof(lower)], &upper, sizeof(upper));

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_FMRX_SEARCH_RANGE, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_dtmf_send(hudi_handle handle, char ch)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[1] = { ch };

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_DTMF_SEND, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_host_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date_time)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_HOST_DATE_TIME, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_PBAP_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *date_time = inst->module->date_time;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_soc_date_time_set(hudi_handle handle,
    const hudi_bluetooth_date_time_t* date_time)
{
    int ret;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    hudi_bluetooth_ac6966yy_date_time_t wire_date_time;
    if (date_time == NULL)
        return -1;
    wire_date_time = ac6966yy_date_time_from_date_time(date_time);
    inst->module->sync_flag = 1;
    inst->module->sync_wait_report_cmd = 0;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_SOC_DATE_TIME,
        (const char *)&wire_date_time, sizeof(wire_date_time));
    if (ret < 0) {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY SOC date time write error\n");
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0) {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY SOC date time response timeout\n");
        return ret;
    }
    return inst->module->ret_code;
}
static int hudi_bluetooth_ac6966yy_soc_date_time_get(hudi_handle handle,
    hudi_bluetooth_date_time_t* date_time)
{
    int ret;
    uint8_t request_value[sizeof(hudi_bluetooth_ac6966yy_date_time_t) + 1] = { 0 };
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    if (date_time == NULL)
        return -1;
    inst->module->sync_flag = 1;
    inst->module->sync_wait_report_cmd = CMD_REPORT_SOC_DATE_TIME;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_REPORT_SOC_DATE_TIME,
        (const char *)request_value, sizeof(request_value));
    if (ret < 0) {
        inst->module->sync_flag = 0;
        inst->module->sync_wait_report_cmd = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY SOC date time request write error\n");
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_STATUS_GET_TIMEOUT_MS);
    inst->module->sync_wait_report_cmd = 0;
    if (ret != 0) {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY SOC date time report timeout\n");
        return ret;
    }
    *date_time = inst->module->soc_date_time;
    return inst->module->ret_code;
}
static int hudi_bluetooth_ac6966yy_a2dp_playing_status_get(hudi_handle handle, hudi_bluetooth_a2dp_playing_status_e* s)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_A2DP_PLAYING_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *s = inst->module->a2dp_playing_status;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_music_playing_time_get(hudi_handle handle, hudi_bluetooth_music_playing_time_t* t)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_MUSIC_PLAYING_TIME, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *t = inst->module->music_playing_time;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_mute_set(hudi_handle handle, int status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    char cmd_value[1];
    if (status != 0 && status != 1)
        return -1;
    if (s_ac6966yy_mute_state_cached == status)
    {
        hudi_log(HUDI_LL_DEBUG, "AC6966YY mute already %d, skip duplicate tx\n", status);
        return 0;
    }
    cmd_value[0] = (char)status;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_MUTE_STATUS,
                                                cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY mute status write error\n");
        return ret;
    }
    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC6966YY mute status response timeout\n");
        return ret;
    }
    if (inst->module->ret_code == 0)
        s_ac6966yy_mute_state_cached = status;
    return inst->module->ret_code;
}
static int hudi_bluetooth_ac6966yy_calling_sco_status_set(hudi_handle handle)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_CALLING_SCO_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

/* CMD_REPORT_BT_CALLING_SCO_STATUS(0xf6): value = active_reporting + sco_status。
 * active_reporting: 1=主动上报; sco_status: 0=disconnect 1=connect(填当前值)。
 * 使能后模块在 sco 连接/断开时主动上报，解析侧已有对应 case 并通知
 * HUDI_BLUETOOTH_EVT_CALLING_SCO_STATUS_UPDATE。 */
static int hudi_bluetooth_ac6966yy_calling_sco_report_set(hudi_handle handle, int sco_status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    char cmd_value[2];

    if (!inst || !inst->inited)
    {
        return ret;
    }

    cmd_value[0] = 0x01;
    cmd_value[1] = sco_status ? 0x01 : 0x00;

    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_REPORT_BT_CALLING_SCO_STATUS,
                                               cmd_value, sizeof(cmd_value));
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966YY protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966YY protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    return inst->module->ret_code;
}
static int hudi_bluetooth_ac6966yy_calling_sco_status_get(hudi_handle handle, hudi_bluetooth_calling_sco_status_e* s)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_CALLING_SCO_STATUS, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *s = inst->module->calling_sco_status;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_pincode_set(hudi_handle handle, const hudi_bluetooth_pincode_t* p)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_CONN_PINCODE, p->pin, sizeof(p->pin));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_pincode_get(hudi_handle handle, hudi_bluetooth_pincode_t* p)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_BT_CONN_PINCODE, NULL, 0);

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *p = inst->module->pincode;
    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_extio_func_set(hudi_handle handle, int pinpad, hudi_bluetooth_extio_func_e func)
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
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_PIN_FUNCTION, cmd_value, sizeof(cmd_value));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_extio_output(hudi_handle handle, int pinpad, int value)
{
    int ret = -1;

    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    inst->module->sync_flag = 1;

    uint8_t cmd_value[2] = { (uint8_t)pinpad, (uint8_t)value };
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_GPO_POL, cmd_value, sizeof(cmd_value));

    if (ret != 0)
    {
        inst->module->sync_flag = 0;
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_extio_pwm_set(hudi_handle handle, int pinpad, int freq, int duty)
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

    if (!s_ac6966yy_pwm_freq_sent)
    {
        inst->module->sync_flag = 1;
        ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_PWM_PARAM, cmd_value_freq, sizeof(cmd_value_freq));

        if (ret < 0)
        {
            hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        }

        ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
        if (ret != 0)
        {
            hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
            return ret;
        }

        ret = inst->module->ret_code;

        if (ret < 0)
            return ret;

        s_ac6966yy_pwm_freq_sent = 1;
    }

    inst->module->sync_flag = 1;

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_BT_PWM_PARAM, cmd_value_duty, sizeof(cmd_value_duty));

    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = ac6966yy_ack_timewait(AC6966YY_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

#define AC6966YY_ON_STAT_QUERY_RETRY_MAX         15
#define AC6966YY_ON_STAT_QUERY_RETRY_INTERVAL_MS 100
static void *_hudi_bluetooth_ac6966yy_status_check_task(void *param)
{
    int retry = AC6966YY_ON_STAT_QUERY_RETRY_MAX;
    uint8_t on_stat = 0;
    hudi_handle handle = (hudi_handle)param;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t*)handle;

    while (retry > 0) {
        retry--;
        if (hudi_bluetooth_ac6966yy_bt_on_stat_get(handle, &on_stat) == 0) {
        //sta = HUDI_BLUETOOTH_STATUS_ACTIVE;
            hudi_log(HUDI_LL_NOTICE, "%s bt on_stat: %u (retry left %d)\n",
                __func__, on_stat, retry);
            if (s_ac6966yy_allow_connect_report)
                ac6966yy_enable_connect_reports(handle, inst);
            if (inst->notifier)
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_ACTIVE, NULL, inst->user_data);
            break;
        }
        hudi_log(HUDI_LL_WARNING, "%s CMD 0x08 on_stat query failed, retry left %d\n",
            __func__, retry);
        if (retry > 0)
            usleep(AC6966YY_ON_STAT_QUERY_RETRY_INTERVAL_MS * 1000);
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
    pthread_create(&id, &attr,_hudi_bluetooth_ac6966yy_status_check_task, (void*)handle);
    pthread_attr_destroy(&attr);

    return 0;
}

static int hudi_bluetooth_ac6966yy_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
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

    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_DESCRIPTOR, desc_data, len);

    inst->module->desc_type = disc_type;
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac6966yy_hid_msg_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac6966yy_hid_msg_set_async(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    return ret ;
}

static int hudi_bluetooth_ac6966yy_hid_devname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_DEVICE_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac6966yy_hid_devname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_HID_DEVICE_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_hid_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_RADIO_FREQ_START, NULL, 0);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac6966yy_hid_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_RADIO_FREQ_STOP, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret ;
}

static int hudi_bluetooth_ac6966yy_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_HID_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *status = inst->module->hid_status;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_factory_set(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_FACTORY_SETTING, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_hid_device_delete(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_DELETE_DEVICE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_hid_battery_level_get(hudi_handle handle, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_GET_HID_BATTERY_LEVEL, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    *value = inst->module->battery_level;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac6966yy_hid_device_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac6966yy_proto_write(handle, CMD_SET_HID_DEVICE_DISCONNECT , NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error %d\n", __LINE__);
        return ret;
    }

    ret = ac6966yy_ack_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout %d\n", __LINE__);
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

hudi_bluetooth_module_st m_ac6966yy_module_inst = {
    .device_id = "AC6966YY",
    .baudrate = 2000000,
    .dac = -1,
    .audio_volume = -1,
    .proto_parse = hudi_bluetooth_ac6966yy_proto_parse,
    .rf_on = hudi_bluetooth_ac6966yy_rf_on,
    .rf_off = hudi_bluetooth_ac6966yy_rf_off,
    .bt_shutdown_ack = hudi_bluetooth_ac6966yy_bt_shutdown_ack,
    .firmware_ver_get = hudi_bluetooth_ac6966yy_firmware_ver_get,
    .spp_write = hudi_bluetooth_ac6966yy_spp_write,
    .localname_set = hudi_bluetooth_ac6966yy_localname_set,
    .localname_get = hudi_bluetooth_ac6966yy_localname_get,
    .mac_addr_get = hudi_bluetooth_ac6966yy_mac_addr_get,
    .host_name_get = hudi_bluetooth_ac6966yy_host_name_get,
    .host_mac_get = hudi_bluetooth_ac6966yy_host_mac_get,
    .reconnect = hudi_bluetooth_ac6966yy_reconnect,
    .disconnect = hudi_bluetooth_ac6966yy_disconnect,
    .ignore = hudi_bluetooth_ac6966yy_ignore,
    .status_get = hudi_bluetooth_ac6966yy_status_get,
    .bt_on_stat_get = hudi_bluetooth_ac6966yy_bt_on_stat_get,
    .volume_set = hudi_bluetooth_ac6966yy_volume_set,
    .volume_get = hudi_bluetooth_ac6966yy_volume_get,

    .app_task_set = hudi_bluetooth_ac6966yy_app_task_set,
    .dac_set = hudi_bluetooth_ac6966yy_dac_set,
    .dac_get = hudi_bluetooth_ac6966yy_dac_get,

    .dial_back = hudi_bluetooth_ac6966yy_dial_back,

    .call_answer = hudi_bluetooth_ac6966yy_call_answer,
    .call_reject = hudi_bluetooth_ac6966yy_call_reject,
    .call_status_get = hudi_bluetooth_ac6966yy_call_status_get,
    .report_music_track_detials_enabled_set = hudi_bluetooth_ac6966yy_report_music_track_detials_enabled_set,

    .music_play_ctrl = hudi_bluetooth_ac6966yy_music_play_ctrl,
    .key_music = hudi_bluetooth_ac6966yy_key_music,
    .fmtx_on_set = hudi_bluetooth_ac6966yy_fmtx_on_set,
    .fmtx_power_set = hudi_bluetooth_ac6966yy_fmtx_power_set,

    .fmrx_on_set = hudi_bluetooth_ac6966yy_fmrx_on_set,
    .fmrx_search = hudi_bluetooth_ac6966yy_fmrx_search,

    .fmrx_dac_output_lr_set = hudi_bluetooth_ac6966yy_fmrx_dac_output_lr_set,
    .fmrx_search_power_set = hudi_bluetooth_ac6966yy_fmrx_search_power_set,

    .fmrx_dac_eq_mode_set = hudi_bluetooth_ac6966yy_fmrx_dac_eq_mode_set,

    .phone_number_get = hudi_bluetooth_ac6966yy_phone_number_get,
    .pbap_name_get = hudi_bluetooth_ac6966yy_pbap_name_get,
    .pbap_part_get = hudi_bluetooth_ac6966yy_pbap_part_get,

    .fmtx_frequency_set = hudi_bluetooth_ac6966yy_fmtx_frequency_set,
    .reboot = hudi_bluetooth_ac6966yy_reboot,

    .fmrx_search_range_set = hudi_bluetooth_ac6966yy_fmrx_search_range_set,

    .dtmf_send = hudi_bluetooth_ac6966yy_dtmf_send,

    .host_date_time_get = hudi_bluetooth_ac6966yy_host_date_time_get,
    .soc_date_time_set = hudi_bluetooth_ac6966yy_soc_date_time_set,
    .soc_date_time_get = hudi_bluetooth_ac6966yy_soc_date_time_get,
    .a2dp_playing_status_get = hudi_bluetooth_ac6966yy_a2dp_playing_status_get,
    .music_playing_time_get = hudi_bluetooth_ac6966yy_music_playing_time_get,

    .calling_sco_status_set = hudi_bluetooth_ac6966yy_calling_sco_status_set,
    .calling_sco_report_set = hudi_bluetooth_ac6966yy_calling_sco_report_set,
    .calling_sco_status_get = hudi_bluetooth_ac6966yy_calling_sco_status_get,
    .pincode_set = hudi_bluetooth_ac6966yy_pincode_set,
    .pincode_get = hudi_bluetooth_ac6966yy_pincode_get,
    .mute_set = hudi_bluetooth_ac6966yy_mute_set,

    .extio_func_set = hudi_bluetooth_ac6966yy_extio_func_set,
    .extio_output = hudi_bluetooth_ac6966yy_extio_output,
    .extio_pwm_set = hudi_bluetooth_ac6966yy_extio_pwm_set,

    .hid_disc_set = hudi_bluetooth_ac6966yy_hid_disc_set,
    .hid_message_set = hudi_bluetooth_ac6966yy_hid_msg_set,
    .hid_message_set_async = hudi_bluetooth_ac6966yy_hid_msg_set_async,
    .hid_device_name_set = hudi_bluetooth_ac6966yy_hid_devname_set,
    .hid_device_name_get = hudi_bluetooth_ac6966yy_hid_devname_get,
    .hid_rf_on = hudi_bluetooth_ac6966yy_hid_rf_on,
    .hid_rf_off = hudi_bluetooth_ac6966yy_hid_rf_off,
    .hid_device_status_get = hudi_bluetooth_ac6966yy_hid_device_status_get,
    .factory_set = hudi_bluetooth_ac6966yy_factory_set,
    .hid_device_delete = hudi_bluetooth_ac6966yy_hid_device_delete,
    .hid_device_battery_level_get = hudi_bluetooth_ac6966yy_hid_battery_level_get,
    .hid_device_disconnect = hudi_bluetooth_ac6966yy_hid_device_disconnect,
};

static int _hudi_bluetooth_ac6966yy_configure(hudi_handle handle)
{
    ac6966yy_dts_resource_t *node_attr = NULL;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;

    _hudi_bluetooth_ac6966yy_dts_parse(handle);
    node_attr = (ac6966yy_dts_resource_t *)inst->dts_res.priv;

    // hudi_bluetooth_ac6966yy_extio_func_set(handle, node_attr->pinpad_lineout_det, node_attr->pinset_lineout_det);
    // hudi_bluetooth_ac6966yy_extio_func_set(handle, node_attr->pinpad_lcd_backlight, node_attr->pinset_lcd_backlight);
    // hudi_bluetooth_ac6966yy_extio_func_set(handle, node_attr->wifien_gpios, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);

    // usleep(200 * 1000);

    // hudi_bluetooth_ac6966yy_extio_output(handle, node_attr->wifien_gpios, node_attr->wifien_gpios_value);
    // hudi_bluetooth_ac6966yy_extio_func_set(handle, node_attr->mute_gpios, HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT);
    // hudi_bluetooth_ac6966yy_extio_output(handle, node_attr->mute_gpios, node_attr->mute_gpios_value);
    return 0;
}

/* [白屏修正] 本方案车机板的背光由 AC6966YY 模组 PB10 驱动：ACC 快速断电
 * 时 PB10 保持上次亮度、冷启动固件默认也为亮，而引导阶段的帧缓冲白底与
 * VDEC logo（MAIN 视频层）要到应用绘制（~2s）才被覆盖——背光点亮早于
 * 应用即露出白屏（"白一下→黑一下→才出Logo"）。attach 时（蓝牙服务
 * 初始化，~0.6s，早于冷启动背光点亮）清黑 UI 帧缓冲并关闭 MAIN/AUXP
 * 视频层。与关机序列压暗 PB10（本文件 shutdown_sequence_task）配套：
 * 关机命令偶发失败及冷启动默认背光为亮时的兜底。 */
static void ac6966yy_boot_screen_blank(void)
{
    int fd = open("/dev/fb0", O_RDWR);
    struct fb_var_screeninfo var;

    if (fd >= 0) {
        if (ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0 &&
            var.xres > 0 && var.yres > 0 && var.bits_per_pixel >= 8) {
            size_t len = (size_t)var.xres * var.yres * (var.bits_per_pixel / 8);
            void *fb = mmap(NULL, len, PROT_WRITE, MAP_SHARED, fd, 0);
            if (fb != MAP_FAILED) {
                memset(fb, 0, len);
                munmap(fb, len);
            }
        }
        close(fd);
    }

    {
        hudi_handle dis = NULL;

        /* 引导 VDEC logo 驻留在 MAIN；AUXP 一并确保关闭 */
        if (hudi_display_open(&dis) == 0 && dis) {
            hudi_display_onoff_set(dis, DIS_TYPE_HD, DIS_LAYER_MAIN, 0);
            hudi_display_onoff_set(dis, DIS_TYPE_HD, DIS_LAYER_AUXP, 0);
            hudi_display_close(dis);
        }
    }
}

int hudi_bluetooth_ac6966yy_attach(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    /* [白屏修正] 尽早执行（先于 UART/DTS 解析），见函数注释 */
    ac6966yy_boot_screen_blank();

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

    hudi_bluetooth_module_register(handle, &m_ac6966yy_module_inst);
    /* 先解析 AC6966YY 专用 DTS（含可选 baudrate），再配置 UART 波特率 */
    _hudi_bluetooth_ac6966yy_dts_parse(handle);
    if (m_ac6966yy_dts_res.uart_baudrate > 0)
        m_ac6966yy_module_inst.baudrate = m_ac6966yy_dts_res.uart_baudrate;

    hudi_log(HUDI_LL_NOTICE, "AC6966YY BT UART baudrate %d\n", inst->module->baudrate);
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);
    /* [超时收敛] 先启动 RX 轮询再发初始化命令：否则首条 PWM（背光配置）
     * 发出时无人解析应答，必吃 200ms ACK 超时并把 inflight 罚给下一条。
     * notifier 注册前解析线程只完成 ACK 语义（sync_flag/信号量），
     * 事件上报全部判空跳过。 */
    (void)hudi_bluetooth_rx_polling_start_early(handle);
    (void)hudi_bluetooth_ac6966yy_extio_pwm_set(handle, 16 * 1 + 10, 100, 100);
    _hudi_bluetooth_ac6966yy_configure(handle);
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

static void _hudi_bluetooth_ac6966yy_checksum_get(bluetooth_frame *frame)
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

static int _hudi_bluetooth_ac6966yy_frame_fmt_parse(bluetooth_frame *frame, char *buf)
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

static int _hudi_bluetooth_ac6966yy_gain_set(hudi_handle handle, hudi_bluetooth_ac6966yy_cmd_id_e proto_cmd, int cmd_value, int cmd_len)
{
    char buf[AC6966YY_PROTOCOL_FRAME_SIZE] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    bluetooth_frame frame = {0};

    frame.frame_head = 0xac69;
    frame.cmd_len = cmd_len;
    frame.frame_len = 10 + frame.cmd_len;
    frame.frame_id = 0x00;
    frame.cmd_value= cmd_value;

    frame.cmd_id = proto_cmd;
    _hudi_bluetooth_ac6966yy_checksum_get(&frame);

    _hudi_bluetooth_ac6966yy_frame_fmt_parse(&frame, buf);

#if 0
    printf("tx_buf:");
    for (int i = 0; i < frame.frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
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
    _hudi_bluetooth_ac6966yy_gain_set(blue_handle, CMD_SET_BT_DAC, gain, 1);

    return 0;
}

CONSOLE_CMD(blue_gain, "NULL", blue_gain, CONSOLE_CMD_MODE_SELF, "blue_gain 0/10/20/30")
#endif
