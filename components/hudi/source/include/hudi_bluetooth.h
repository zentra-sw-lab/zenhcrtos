#ifndef __HUDI_BLUETOOTH_H__
#define __HUDI_BLUETOOTH_H__

#include "hudi_com.h"
#include <stdbool.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cpluscplus
extern "C" {
#endif

typedef enum
{
    HUDI_BLUETOOTH_EVT_CONNECT_RES = 0,             /*< ! arg : hudi_bluetooth_device_t*  */
    HUDI_BLUETOOTH_EVT_CONNECT_TIMEOUT,             /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_RECONNECTING,                /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_RECONNECTED,                 /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_DISCONNECT_RES,              /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED,        /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED,     /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_INQUIRY_COMPLETE,            /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_INQUIRING,                   /*< ! arg : NULL */
    HUDI_BLUETOOTH_EVT_INQUIRY_RES,                 /*< ! arg : hudi_bluetooth_device_t*  */
    HUDI_BLUETOOTH_EVT_GPI_STATUS,                  /*< ! arg : hudi_bluetooth_extio_input_t*  */
    HUDI_BLUETOOTH_EVT_BT_ADC_VOLTAGE,              /*< ! arg : hudi_bluetooth_adc_voltage_t* (pin + mV, wire LE)  */
    HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS,           /*< ! arg : hudi_bluetooth_hid_device_status_e  */
    HUDI_BLUETOOTH_EVT_INPUT_EVENT,                 /*< ! arg : hudi_bluetooth_input_event_t  */
    HUDI_BLUETOOTH_EVT_SPP_RX_PACKET,               /*< ! arg : hudi_bluetooth_spp_packet_t  */
    HUDI_BLUETOOTH_EVT_SPP_CONNECTED,               /*< ! arg : hudi_bluetooth_spp_packet_t  */
    HUDI_BLUETOOTH_EVT_SPP_DISCONNECT,              /*< ! arg : NULL  */
    HUDI_BLUETOOTH_EVT_DEV_STATUS_ACTIVE,           /*< ! arg : NULL  */

    // new events
    HUDI_BLUETOOTH_EVT_MUSIC_TRACKS_UPDATE,         /*< ! arg : hudi_bluetooth_music_track_detials_t* */
    HUDI_BLUETOOTH_EVT_CALL_STATUS_UPDATE,          /*< ! arg : hudi_bluetooth_call_status_e */
    HUDI_BLUETOOTH_EVT_FMRX_FREQUENCY_UPDATE,       /*< ! arg : uint16_t */
    HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE,       /*< ! arg : bool */
    HUDI_BLUETOOTH_EVT_BT_ON_STAT_UPDATE,           /*< ! arg : hudi_bluetooth_on_stat_e (CMD 0x09: 1=ACC, 2=冷开机) */
    HUDI_BLUETOOTH_EVT_A2DP_STATUS_UPDATE,          /*< ! arg : hudi_bluetooth_a2dp_playing_status_e */
    HUDI_BLUETOOTH_EVT_DATE_TIME_UPDATE,            /*< ! arg : hudi_bluetooth_date_time_t* */
    HUDI_BLUETOOTH_EVT_CALLING_SCO_STATUS_UPDATE,   /*< ! arg : hudi_bluetooth_calling_sco_status_e */
    HUDI_BLUETOOTH_EVT_TYPEC_STATUS,                /*< ! arg : hudi_bluetooth_typec_status_e */
    HUDI_BLUETOOTH_EVT_PWMFAN_STATUS,               /*< ! arg : hudi_bluetooth_pwmfan_status_e */
    HUDI_BLUETOOTH_EVT_MOTOR_CURRENT_LIMIT,         /*< ! arg : int (0: not limit, 1: limit) */
    HUDI_BLUETOOTH_EVT_A2DP_PLAYING_STATUS,         /*< ! arg : hudi_bluetooth_a2dp_playing_status_e */

    HUDI_BLUETOOTH_EVT_EBIKE_SIF_UPDATE,            /*< ! arg : hudi_bluetooth_ebike_sif_t* */
    HUDI_BLUETOOTH_EVT_EBIKE_LED_STATUS_UPDATE,     /*< ! arg : hudi_bluetooth_ebike_led_status_t* */
    HUDI_BLUETOOTH_EVT_BACKDET,                     /*< ! arg : hudi_bluetooth_backdet_status_e* */
	HUDI_BLUETOOTH_EVT_HID_BLE_SERVICE_READY,       /*< ! arg NULL: BLE HID 服务已就绪（ADV/描述符等，HBT_USB） */
    HUDI_BLUETOOTH_EVT_HID_TOUCH_READY,             /*< ! arg NULL: BLE HID 已连接，触摸可用（HBT_USB） */
    HUDI_BLUETOOTH_EVT_SOC_DATE_TIME_UPDATE,        /*< ! arg : hudi_bluetooth_date_time_t* */
    HUDI_BLUETOOTH_EVT_MAX,
} hudi_bluetooth_event_e;

typedef enum {
    HUDI_BLUETOOTH_CONNECT_REPORT_DISCONNECTED = 0,
    HUDI_BLUETOOTH_CONNECT_REPORT_CONNECTED = 1,
    HUDI_BLUETOOTH_CONNECT_REPORT_SHUTDOWN_REQUEST = 2,
} hudi_bluetooth_connect_report_e;
typedef enum {
    HUDI_BLUETOOTH_ON_STAT_ACC = 1,
    HUDI_BLUETOOTH_ON_STAT_COLD = 2,
} hudi_bluetooth_on_stat_e;

typedef enum
{
    HUDI_BLUETOOTH_STATUS_NONE = 0,
    HUDI_BLUETOOTH_STATUS_ACTIVE,
    HUDI_BLUETOOTH_STATUS_CONNECTED,
    HUDI_BLUETOOTH_STATUS_DISCONNECTED,
    HUDI_BLUETOOTH_STATUS_INQUIRY,
    HUDI_BLUETOOTH_STATUS_INQUIRY_COMPLETE,
} hudi_bluetooth_status_e;

typedef enum
{
    HUDI_BLUETOOTH_MODE_MASTER,
    HUDI_BLUETOOTH_MODE_SLAVE,
} hudi_bluetooth_mode_e;

#if defined(CONFIG_HSVC_BT_AC6966YY)
#ifndef HSVC_BT_IO_GROUP_NUM
#define HSVC_BT_IO_GROUP_NUM 16
#endif
#ifndef HSVC_BT_EXTIO_ENC
#define HSVC_BT_EXTIO_ENC(port_group, pin) ((HSVC_BT_IO_GROUP_NUM) * (port_group) + (pin))
#endif
typedef enum
{
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PA10  = HSVC_BT_EXTIO_ENC(0, 10),
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB0   = HSVC_BT_EXTIO_ENC(1, 0),
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB2   = HSVC_BT_EXTIO_ENC(1, 2),
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB9   = HSVC_BT_EXTIO_ENC(1, 9),
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB10  = HSVC_BT_EXTIO_ENC(1, 10),
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PC2   = HSVC_BT_EXTIO_ENC(2, 2),
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PC3   = HSVC_BT_EXTIO_ENC(2, 3),
} hudi_bluetooth_ac6966cgx_extio_e;
#else
typedef enum
{
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB10  = 6,
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB9   = 7,
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB2   = 13,
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB0   = 15,
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PC3   = 21,
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PC2   = 22,
    HUDI_BLUETOOTH_AC6956CGX_EXTIO_PA10  = 25,
} hudi_bluetooth_ac6966cgx_extio_e;
#endif /* CONFIG_HSVC_BT_AC6951C */

typedef enum
{
    HUDI_BLUETOOTH_EXTIO_FUNC_INPUT = 0,
    HUDI_BLUETOOTH_EXTIO_FUNC_OUTPUT,
    HUDI_BLUETOOTH_EXTIO_FUNC_PWM,
} hudi_bluetooth_extio_func_e;

typedef enum
{
    HUDI_BLUETOOTH_AUDIO_CH_LINEIN = 0,
    HUDI_BLUETOOTH_AUDIO_CH_SPDIF,
} hudi_bluetooth_audio_ch_e;

typedef enum
{
    HUDI_BLUETOOTH_AUDIO_CTRL_PLAY = 0,
    HUDI_BLUETOOTH_AUDIO_CTRL_NEXT,
    HUDI_BLUETOOTH_AUDIO_CTRL_PREV,
    HUDI_BLUETOOTH_AUDIO_CTRL_STOP,
    HUDI_BLUETOOTH_AUDIO_CTRL_VOL_UP,
    HUDI_BLUETOOTH_AUDIO_CTRL_VOL_DWOM,
    HUDI_BLUETOOTH_AUDIO_CTRL_MUTE,
    HUDI_BLUETOOTH_AUDIO_CTRL_UNMUTE,
} hudi_bluetooth_audio_ctrl_e;

typedef struct
{
    char mac[6];
    char name[128];
} hudi_bluetooth_device_t;

typedef struct
{
    int pinpad;
    int value;
} hudi_bluetooth_extio_input_t;

typedef struct
{
    uint8_t adc_pin;
    uint16_t voltage_mv;
    uint16_t dts_map_code;
} hudi_bluetooth_adc_voltage_t;

typedef struct
{
    unsigned short type;
    unsigned short code;
    unsigned int value;
} hudi_bluetooth_input_event_t;

typedef enum
{
    HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE = 1,
    HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD,
    HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE,
    HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE,
    HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL,
    HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY,
    HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP,
    HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI,
}hudi_bluetooth_hid_disc_type_e;

typedef enum 
{
    HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED,
    HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED,
} hudi_bluetooth_hid_device_status_e;

typedef struct 
{
    char *data;
    int len;
} hudi_bluetooth_spp_packet_t;

// new types
typedef enum {
    HUDI_BLUETOOTH_APP_TASK_DUMMY = 0,
    HUDI_BLUETOOTH_APP_TASK_IIS = 1,
    HUDI_BLUETOOTH_APP_TASK_BT = 2,
    HUDI_BLUETOOTH_APP_TASK_FMRX = 3,
    HUDI_BLUETOOTH_APP_TASK_SPDIF = 4,
    HUDI_BLUETOOTH_APP_TASK_AV_IN = 5,
} hudi_bluetooth_app_task_e;

typedef enum {
    HUDI_BLUETOOTH_CALL_STATUS_IDLE = 1,
    HUDI_BLUETOOTH_CALL_STATUS_CALL_IN = 2,
    HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT = 3,
    HUDI_BLUETOOTH_CALL_STATUS_IN_CALL = 4,
} hudi_bluetooth_call_status_e;

typedef enum {
    HUDI_BLUETOOTH_FMRX_DAC_OUTPUT_MONO = 0, // 单声道
    HUDI_BLUETOOTH_FMRX_DAC_OUTPUT_DUAL = 1, // 双声道
} hudi_bluetooth_fmrx_dac_output_way_e;

typedef enum {
    HUDI_BLUETOOTH_FMRX_DAC_EQ_NONE      = 0,  // 关闭
    HUDI_BLUETOOTH_FMRX_DAC_EQ_CLASSICAL = 1,  // 古典
    HUDI_BLUETOOTH_FMRX_DAC_EQ_POP       = 2,  // 流行
    HUDI_BLUETOOTH_FMRX_DAC_EQ_ROCK      = 3,  // 摇滚
    HUDI_BLUETOOTH_FMRX_DAC_EQ_JAZZ      = 4,  // 爵士
    HUDI_BLUETOOTH_FMRX_DAC_EQ_KNOCK     = 5,  // 敲打
} hudi_bluetooth_fmrx_dac_eq_mode_e;

typedef enum {
    HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_PREV = 1,
    HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_NEXT = 2,
    HUDI_BLUETOOTH_MUSIC_CTRL_PLAY = 3,
    HUDI_BLUETOOTH_MUSIC_CTRL_PAUSE = 4,
    HUDI_BLUETOOTH_MUSIC_CTRL_VOL_UP = 5,
    HUDI_BLUETOOTH_MUSIC_CTRL_VOL_DOWN = 6,
} hudi_bluetooth_music_ctrl_e;

typedef enum {
    HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME = 0,
    HUDI_BLUETOOTH_PBAP_ITEM_TYPE_DIAL = 1,
    HUDI_BLUETOOTH_PBAP_ITEM_TYPE_ANSWERED = 2,
    HUDI_BLUETOOTH_PBAP_ITEM_TYPE_MISSED = 3,
} hudi_bluetooth_pbap_item_type_e;

typedef enum {
    HUDI_BLUETOOTH_A2DP_STATUS_INITING = 0, //! @brief 正在初始化
    HUDI_BLUETOOTH_A2DP_STATUS_WAITING,     //! @brief 等待连接
    HUDI_BLUETOOTH_A2DP_STATUS_RECONN,      //! @brief 正在回连
    HUDI_BLUETOOTH_A2DP_STATUS_IDLE,        //! @brief 已连接、没有电话和音乐活动
    HUDI_BLUETOOTH_A2DP_STATUS_IN_CALL,     //! @brief 正在播放电话
    HUDI_BLUETOOTH_A2DP_STATUS_STREAMING,   //! @brief 正在播放音乐
    HUDI_BLUETOOTH_A2DP_PLAYING,            //! @brief 正在播放
    HUDI_BLUETOOTH_A2DP_PAUSED,             //! @brief 已暂停
} hudi_bluetooth_a2dp_playing_status_e;

typedef enum {
    HUDI_BLUETOOTH_TYPEC_STATUS_DC20V = 0,  //! @brief DC 20V
    HUDI_BLUETOOTH_TYPEC_STATUS_5V,         //! @brief TypeC 5V
    HUDI_BLUETOOTH_TYPEC_STATUS_9V,         //! @brief TypeC 9V
    HUDI_BLUETOOTH_TYPEC_STATUS_12V,        //! @brief TypeC 12V
    HUDI_BLUETOOTH_TYPEC_STATUS_15V,        //! @brief TypeC 15V
    HUDI_BLUETOOTH_TYPEC_STATUS_19V,        //! @brief TypeC 19V
} hudi_bluetooth_typec_status_e;

typedef enum {
    HUDI_BLUETOOTH_PWMFAN_STATUS_GOOD = 0,  //! @brief PWM Fan good
    HUDI_BLUETOOTH_PWMFAN_STATUS_ONEBAD,    //! @brief PWM Fan one bad
    HUDI_BLUETOOTH_PWMFAN_STATUS_TWOBAD,    //! @brief PWM Fan two bad
} hudi_bluetooth_pwmfan_status_e;

typedef enum {
    HUDI_BLUETOOTH_BACKDET_OFF = 0,
    HUDI_BLUETOOTH_BACKDET_ON,
} hudi_bluetooth_backdet_status_e;

typedef enum {
    HUDI_BLUETOOTH_FOT_ERR_NONE = 0x00,
    HUDI_BLUETOOTH_FOT_ERR_NO_UPDATA = 0x01,
    HUDI_BLUETOOTH_FOT_ERR_KEY = 0x02,
    HUDI_BLUETOOTH_FOT_ERR_FILE_FORMAT = 0x03,
    HUDI_BLUETOOTH_FOT_ERR_FILE_TAG = 0x04,
    HUDI_BLUETOOTH_FOT_ERR_FILE_DATA = 0x05,
    HUDI_BLUETOOTH_FOT_ERR_CRC_VERIFY = 0x06,
} hudi_bluetooth_fot_error_e;

//! @note should be free by users
typedef struct {
    uint16_t duration;
    size_t lyric_offset;
    size_t name_offset;
    size_t album_offset;
    size_t total_len;
    char str[1];
} hudi_bluetooth_music_track_detials_t;

typedef enum {
    HUDI_BLUETOOTH_MUSIC_PLAY_STATE_STOP = 0,
    HUDI_BLUETOOTH_MUSIC_PLAY_STATE_PLAYING,
    HUDI_BLUETOOTH_MUSIC_PLAY_STATE_PAUSED,
} hudi_bluetooth_music_play_state_e;

typedef struct {
    hudi_bluetooth_music_play_state_e state;
    uint16_t duration; // unit: ms
    uint16_t position; // unit: ms
} hudi_bluetooth_music_pos_t;

typedef struct {
    hudi_bluetooth_pbap_item_type_e type;
    size_t name_offset;
    size_t number_offset;
    size_t date_offset;
    size_t total_size;
    char str[1];
} hudi_bluetooth_pbap_item_t;

//! @note should be free by users
typedef struct {
	size_t len;
	char number[1];
} hudi_bluetooth_phone_number_t;

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} hudi_bluetooth_date_time_t;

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
} hudi_bluetooth_ebike_sif_t;

typedef struct {
    uint8_t left_turn_Signal;  //左转灯 ui显示的时候需要进行闪烁显示
    uint8_t right_turn_Signal; //右转灯 ui显示的时候需要进行闪烁显示
    uint8_t Headlight;         //大灯 ui显示的时常亮
    uint8_t Position_Light;    //示廓灯 ui显示的时常亮
    uint8_t low_beam;          //近光灯
} hudi_bluetooth_ebike_led_status_t;

typedef struct {
    uint16_t total_time;    // unit: s
    uint16_t current_time;  // unit: s
} hudi_bluetooth_music_playing_time_t;

typedef enum 
{
    HUDI_BLUETOOTH_CALLING_SCO_STATUS_DISCONNECTED,
    HUDI_BLUETOOTH_CALLING_SCO_STATUS_CONNECTED,
} hudi_bluetooth_calling_sco_status_e;

typedef enum {
    HUDI_BLUETOOTH_AUDIO_PATH_SPEAKER = 1,
    HUDI_BLUETOOTH_AUDIO_PATH_AUX,
    HUDI_BLUETOOTH_AUDIO_PATH_FM,
} hudi_bluetooth_audio_path_e;

typedef enum {
    HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_BLUETOOTH = 0,
    HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARPLAY,
    HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_ANDROID_AUTO,
    HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLIFE,	//开启主动连接carlife(手机连接前调用)
    HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_HICAR,
    HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLINK,
} hudi_bluetooth_rfcom_connect_mode_e;

typedef struct {
    char pin[4];
} hudi_bluetooth_pincode_t;

/**
* @brief   Pbap list
* @note    Only can be finalize with hudi_bluetooth_pbap_list_uninit
* @note    Only can be inited with hudi_bluetooth_pbap_list_init
*/
typedef struct {
    size_t count;
    size_t capacity;
    hudi_bluetooth_pbap_item_t** items;
} hudi_bluetooth_pbap_list_t;

/**
* @brief        Finalize bap list
* @param[in]    l          Pbap list
* @param[in]    capacity   Initial capacity, pass 0 to use default, default is 50
*/
static inline void hudi_bluetooth_pbap_list_init(hudi_bluetooth_pbap_list_t* l, size_t capacity) {
    memset(l, 0, sizeof(*l));
    if (capacity == 0)
        capacity = 50;

    hudi_bluetooth_pbap_item_t** items = (hudi_bluetooth_pbap_item_t**)malloc(capacity * sizeof(hudi_bluetooth_pbap_item_t*));
    assert(items);

    l->capacity = capacity;
    l->items = items;
}

/**
* @brief        Clear pbap list
* @param[in]    l Pbap list
*/
static inline void hudi_bluetooth_pbap_list_clear(hudi_bluetooth_pbap_list_t* l)
{
    for (size_t i = 0;i < l->count;++i) {
        free(l->items[i]);
        l->items[i] = NULL;
    }
    l->count = 0;
}

/**
* @brief        Finalize pbap list
* @param[in]    l Pbap list
*/
static inline void hudi_bluetooth_pbap_list_uninit(hudi_bluetooth_pbap_list_t* l)
{
    hudi_bluetooth_pbap_list_clear(l);
    free(l->items);
    l->items = NULL;
}

typedef int (*hudi_bluetooth_cb)(hudi_handle handle, hudi_bluetooth_event_e event, void *arg, void *user_data);
typedef int (*hudi_bluetooth_input_evt_cb)(hudi_bluetooth_input_event_t event);

/**
* @brief        Open hudi bluetooth instance
* @param[out]   handle  Output the handle of the instance
* @param[in]    module_id    Bluetooth module id
* @retval       0       Success
* @retval       other   Error
*/
int hudi_bluetooth_open(hudi_handle *handle);

/**
* @brief        Close hudi bluetooth instance
* @param[in]    handle  Handle of the instance
* @retval       0       Success
* @retval       other   Error
*/
int hudi_bluetooth_close(hudi_handle handle);

/**
* @brief       Bluetooth module ac6956cgx attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac6956cgx_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ac6955fgx attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac6955fgx_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ac632cgx attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac632gx_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ac695 attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac695_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ab5301 attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ab5301_attach(hudi_handle handle);

/**
* @brief       Bluetooth module yc8628 attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_yc8628_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ac6951c attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac6951c_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ac6966b attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac6966b_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ac6966yy attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ac6966yy_attach(hudi_handle handle);

/**
* @brief       Bluetooth module ab5602 attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_ab5602_attach(hudi_handle handle);

/**
* @brief       Bluetooth module hbt usb attach to hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_hbt_usb_attach(hudi_handle handle);

/**
* @brief Abort an in-flight hbt_usb attach wait for BT_STATE_ON (e.g. USB unplug).
*        Safe to call from sysnotify; attach returns failure promptly instead of ~65s.
*/
void hudi_bluetooth_hbt_usb_attach_abort(void);

/**
* @brief       Bluetooth module hbt usb deattach from hudi bluetooth layer
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_hbt_usb_deattach(hudi_handle handle);

typedef enum {
    HUDI_BLUETOOTH_HBT_USB_TRANSPORT_DUAL = 0,
    HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY,
    HUDI_BLUETOOTH_HBT_USB_TRANSPORT_BLE_ONLY,
} hudi_bluetooth_hbt_usb_transport_mode_e;

/**
* @brief Set HBT USB transport mode before attach/rf_on.
*        DUAL: Classic + BLE HID, CLASSIC_ONLY: BR/EDR profiles only,
*        BLE_ONLY: BLE HID only.
*/
int hudi_bluetooth_hbt_usb_transport_mode_set(hudi_bluetooth_hbt_usb_transport_mode_e mode);
int hudi_bluetooth_hbt_usb_transport_mode_get(hudi_bluetooth_hbt_usb_transport_mode_e *mode);

/**
 * UI role for one-firmware mode switch (implemented by hudi_bluetooth_hbt_usb_ex.c).
 * Maps to transport: BLE interconnect -> BLE_ONLY, BT music -> CLASSIC_ONLY,
 * BT source -> deattach path (stub for now).
 * Symbols are provided only when BR2_PACKAGE_BLUETOOTH_HBT_USB_EX is enabled.
 */
typedef enum {
    HUDI_BLUETOOTH_HBT_USB_ROLE_BLE_INTERCONNECT = 0,
    HUDI_BLUETOOTH_HBT_USB_ROLE_CLASSIC_MUSIC,
    HUDI_BLUETOOTH_HBT_USB_ROLE_BT_SOURCE,
} hudi_bluetooth_hbt_usb_role_e;

int hudi_bluetooth_hbt_usb_role_get(hudi_bluetooth_hbt_usb_role_e *role);
/**
 * @brief Prefetch UI role/transport before USB attach (adapter must be OFF).
 *        Used when SwitchRole arrives while dongle/hostap is not ready yet so cold
 *        attach starts in classic_only or ble_only instead of the boot default.
 */
int hudi_bluetooth_hbt_usb_prefetch_role(hudi_bluetooth_hbt_usb_role_e role);
/**
 * @brief Switch UI role: idle + cleanup, then short path (disable -> transport -> enable).
 *        BT_SOURCE reserved for deattach/reattach (returns -ENOTSUP until implemented).
 */
int hudi_bluetooth_hbt_usb_switch_role(hudi_handle handle, hudi_bluetooth_hbt_usb_role_e role);

/**
 * Classic cast RFCOMM listen scope (EX + AA_SPP only). Default NONE:
 * - ACAR: AA UUID only
 * - ICAR: iAP2 Device UUID + iCar (EC88) UUID
 * BT music CLASSIC role leaves this NONE so cast UUIDs are not advertised.
 */
typedef enum {
    HUDI_BLUETOOTH_HBT_USB_CAST_SPP_NONE = 0,
    HUDI_BLUETOOTH_HBT_USB_CAST_SPP_ACAR,
    HUDI_BLUETOOTH_HBT_USB_CAST_SPP_ICAR,
} hudi_bluetooth_hbt_usb_cast_spp_mode_e;

int hudi_bluetooth_hbt_usb_set_cast_spp_mode(hudi_handle handle,
    hudi_bluetooth_hbt_usb_cast_spp_mode_e mode);
int hudi_bluetooth_hbt_usb_get_cast_spp_mode(hudi_bluetooth_hbt_usb_cast_spp_mode_e *mode);

/**
* @brief Clear Classic autoreconnect RAM list and delete saved files (autoreconnect_list.conf,
*        last_bt_device.conf) under bt_config path. Next BT_STATE_ON load will see an empty list.
* @retval 0 Success or nothing to remove
* @retval -1 Feature disabled at build (no autoreconnect)
*/
int hudi_bluetooth_hbt_usb_autoreconnect_saved_clear(void);

/**
 * @brief Single-bond policy: when enabled, NV keeps at most one phone bond.
 *        New pairing replaces old; each BT ON boot prunes extras after delay.
 * @param enable 0 = keep all bonds, non-zero = single bond only
 */
int hudi_bluetooth_hbt_usb_single_bond_set(int enable);
int hudi_bluetooth_hbt_usb_single_bond_get(int *enable);

/**
* @brief Whether to start the UART polling thread when registering the notifier.
*        HBT USB uses stack callbacks only; UART chip backends need the poll thread.
*/
typedef enum {
    HUDI_BLUETOOTH_EVENT_USE_UART_POLL = 0,
    HUDI_BLUETOOTH_EVENT_NO_UART_POLL,
} hudi_bluetooth_event_register_mode_e;

/**
* @brief       Register a callback function for bluetooth event
* @param[in]   handle  Handle of the instance
* @param[in]   func    Callback function
* @param[in]   user_data Opaque pointer passed to @a func
* @param[in]   mode    HUDI_BLUETOOTH_EVENT_USE_UART_POLL or HUDI_BLUETOOTH_EVENT_NO_UART_POLL (e.g. HBT USB)
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_event_register(hudi_handle handle, hudi_bluetooth_cb func, void *user_data);
int hudi_bluetooth_event_register_by_mode(hudi_handle handle, hudi_bluetooth_cb func, void *user_data,
    hudi_bluetooth_event_register_mode_e mode);

/**
* @brief       Register a callback function for bluetooth input device(such as: ADC_KEY/IR Remote)
* @param[in]   handle  Handle of the instance
* @param[in]   func    Callback function
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_input_event_register(hudi_bluetooth_input_evt_cb func);

/**
* @brief       Power on bluetooth rf and inquiry bluetooth device
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_rf_on(hudi_handle handle);

/**
* @brief       Power off bluetooth rf
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_rf_off(hudi_handle handle);

/**
* @brief       主控同意蓝牙关机：发送 CMD 0x07（无 payload）。仅部分协议（如 AC6951C）实现。
* @note        收到 0x06 value=2 后，应先保存系统数据再调用本接口。
*/
int hudi_bluetooth_bt_shutdown_ack(hudi_handle handle);

/**
* @brief       scan bluetooth device and return scan result in event callback
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_scan_async(hudi_handle handle);

/**
* @brief       abort scan bluetooth device
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_scan_abort(hudi_handle handle);

/**
* @brief       Connect bluetooth device
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_connect(hudi_handle handle, char *device_mac);

/**
* @brief       disconnect bluetooth device
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_disconnect(hudi_handle handle);

/**
* @brief       ignore connncted bluetooth device
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_ignore(hudi_handle handle);

/**
* @brief       Set bluetooth volume
* @param[in]   handle  Handle of the instance
* @param[in]   vol     Volume vaule
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_volume_set(hudi_handle handle, int vol);

/**
* @brief       Get bluetooth volume
* @param[in]   handle  Handle of the instance
* @param[out]  vol     Volume vaule
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_volume_get(hudi_handle handle, int *vol);

/**
* @brief       Set bluetooth audio input channel
* @param[in]   handle  Handle of the instance
* @param[in]   ch      Audio channel
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_audio_input_ch_set(hudi_handle handle, hudi_bluetooth_audio_ch_e ch);

/**
* @brief       Get bluetooth audio input channel
* @param[in]   handle  Handle of the instance
* @param[out]  ch      Audio channel
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_audio_input_ch_get(hudi_handle handle, hudi_bluetooth_audio_ch_e *ch);

/**
* @brief       Ctrl bluetooth audio output (mute/unmute......)
* @param[in]   handle  Handle of the instance
* @param[in]   ctrl    Audio ctrlcmd
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_audio_output_ctrl(hudi_handle handle, hudi_bluetooth_audio_ctrl_e ctrl);

/**
* @brief       Switch bluetooth mode (master mode/ slave mode)
* @param[in]   handle  Handle of the instance
* @param[in]   mode    Audio channel
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_mode_switch(hudi_handle handle, hudi_bluetooth_mode_e mode);

/**
* @brief       Get bluetooth mode
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_mode_get(hudi_handle handle, hudi_bluetooth_mode_e *mode);

/**
* @brief       Get bluetooth device status
* @param[in]   handle  Handle of the instance
* @param[out]  sta     Bluetooth status
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_status_get(hudi_handle handle, hudi_bluetooth_status_e *status);

/**
* @brief       查询蓝牙模组开机方式：发 CMD 0x08（无 payload），等 CMD 0x09 应答
* @param[out]  on_stat  1=ACC 上电，2=蓝牙冷开机
* @note        仅 AC6966YY 等实现该命令的协议支持；未实现时返回 -1。
*/
int hudi_bluetooth_bt_on_stat_get(hudi_handle handle, uint8_t *on_stat);

/**
* @brief       Modified bluetooth name when setting bluetooth as soundbox(slave mode)
* @param[in]   handle  Handle of the instance
* @param[in]   name    Bluetooth name
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_localname_set(hudi_handle handle, char *name);

/**
* @brief       Get bluetooth name when setting bluetooth as soundbox(slave mode)
* @param[in]   handle  Handle of the instance
* @param[out]  name    Bluetooth name
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_localname_get(hudi_handle handle, char *name);

/**
* @brief       Get bluetooth firmware version
* @param[in]   handle  Handle of the instance
* @param[out]  version    Bluetooth firmware version
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_firmware_ver_get(hudi_handle handle, char *version);

/**
* @brief       Setup bluetooth extio pinpad function
* @param[in]   handle  Handle of the instance
* @param[in]   pinpad  Bluetooth extio pinpad
* @param[in]   func    Bluetooth extio function
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_extio_func_set(hudi_handle handle, int pinpad, hudi_bluetooth_extio_func_e func);

/**
* @brief       Get bluetooth extio input value when setup pinpad as input function
* @param[in]   handle  Handle of the instance
* @param[in]   pinpad  Bluetooth extio pinpad
* @param[out]  value   Bluetooth pinpad value
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_extio_input(hudi_handle handle, int pinpad, int *value);

/**
* @brief       Setup bluetooth extio output level when setup pinpad as output function
* @param[in]   handle  Handle of the instance
* @param[in]   pinpad  Bluetooth extio pinpad
* @param[in]   value   Bluetooth pinpad level
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_extio_output(hudi_handle handle, int pinpad, int value);


/**
* @brief       Setup bluetooth extio pwm freq and duty when setup pinpad as pwm function
* @param[in]   handle  Handle of the instance
* @param[in]   pinpad  Bluetooth extio pinpad
* @param[in]   freq    Pwm frequency (unit : khz Max 100Khz)
* @param[in]   duty    Pwm duty (uint : present Max 100 %)
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_extio_pwm_set(hudi_handle handle, int pinpad, int freq, int duty);

/**
* @brief       Set bluetooth extio level when bluetooth in standby
* @param[in]   handle  Handle of the instance
* @param[in]   pinset  bluetooth pinpad set
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_extio_standby_status_set(hudi_handle handle, int pinpad, int value);

/**
* @brief       Set bluetooth enter standby keycode
* @param[in]   handle  Handle of the instance
* @param[in]   standby_key  Standby keycode
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_standby_key_set(hudi_handle handle, int standby_key);

/**
* @brief       Bluetooth enter standby
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_standby_enter(hudi_handle handle);

/**
* @brief       Bluetooth reboot
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_reboot(hudi_handle handle);

/**
* @brief       Setup bluetooth ir usercode when bluetooth peripheral io as ir
* @param[in]   handle  Handle of the instance
* @param[in]   ir_usercode  Ir remote control's usercode
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_ir_usercode_set(hudi_handle handle, int ir_usercode);

/**
* @brief       Set bluetooth 2.4G signal channel bitmap
* @param[in]   handle  Handle of the instance
* @param[in]   bitmap  channel bitmap(80bit)
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_signal_channel_set(hudi_handle handle, char *bitmap);

/**
* @brief       Get bluetooth 2.4G signal channel bitmap
* @param[in]   handle  Handle of the instance
* @param[out]  bitmap  channel bitmap(80bit)
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_signal_channel_get(hudi_handle handle, char *bitmap);

/**
* @brief       Set Bluetooth HID discriptor as HID device 
* @param[in]   handle    Handle of the instance
* @param[in]   disc_type bluetooth_hid_disc_type
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type);

/**
* @brief       Send Bluetooth HID message in sync
* @param[in]   handle    Handle of the instance
* @param[in]   hid_msg   hid message buffer
* @param[in]   size      hid message buffer size
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_message_set(hudi_handle handle, char *hid_msg ,int size);

/**
* @brief       Send Bluetooth HID message in async
* @param[in]   handle    Handle of the instance
* @param[in]   hid_msg   hid message buffer
* @param[in]   size      hid message buffer size
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_message_set_async(hudi_handle handle, char *hid_msg ,int size);

/**
* @brief       Set Bluetooth HID device name 
* @param[in]   handle    Handle of the instance
* @param[in]   name      hid device name
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_device_name_set(hudi_handle handle, char *name);

/**
* @brief       Get Bluetooth HID device name 
* @param[in]   handle    Handle of the instance
* @param[out]  name      hid device name
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_device_name_get(hudi_handle handle, char *name);

/**
* @brief       Get connected HID peer address and remote name
* @param[in]   handle    Handle of the instance
* @param[out]  mac       6-byte peer MAC, can be NULL
* @param[out]  name      peer device name, can be NULL
* @param[in]   name_len  size of name buffer
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_peer_info_get(hudi_handle handle, unsigned char mac[6], char *name, int name_len);

/** Deferred BLE HID rf_on return code (wait HUDI_BLUETOOTH_EVT_HID_BLE_SERVICE_READY for hidSvcInit). */
#ifndef HUDI_BLUETOOTH_HID_RF_ON_DEFERRED
#define HUDI_BLUETOOTH_HID_RF_ON_DEFERRED 1
#endif

/**
* @brief       Open Bluetooth HID radio freq 
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_rf_on(hudi_handle handle);

/**
* @brief       Close Bluetooth HID radio freq 
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_rf_off(hudi_handle handle);

/**
* @brief       Get Bluetooth HID device connect or disconnect status  
* @param[in]   handle    Handle of the instance
* @param[out]  name      hid device name
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status);

/**
* @brief       Reset bluetooth factory setup 
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_factory_set(hudi_handle handle);

/**
* @brief       Disconnect bluetooth hid device and depair hid device
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_device_delete(hudi_handle handle);

/**
* @brief       Disconnect bluetooth hid device 
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_device_disconnect(hudi_handle handle);

/**
* @brief       Get battery level of bluetooth hid device 
* @param[in]   handle    Handle of the instance
* @param[out]  value     battery level. (unit : %)
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_hid_device_battery_level_get(hudi_handle handle, int *value);

/**
* @brief       Write data bypass to bluetooth spp(Serial Port Protocol) tx channel 
* @param[in]   handle    Handle of the instance
* @param[in]   data      
* @param[in]   size      data size
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_spp_write(hudi_handle handle, char *data, int size);

/**
* @brief       Get bluetooth mac addr 
* @param[in]   handle    Handle of the instance
* @param[in]   addr      mac_addr (6B)
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_mac_addr_get(hudi_handle handle, char *addr);

/**
* @brief       Set bluetooth mac addr 
* @param[in]   handle    Handle of the instance
* @param[in]   addr      mac_addr (6B)
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_mac_addr_set(hudi_handle handle, const char *addr);

/**
* @brief       Get host device name when bluetooth as slave role
* @param[in]   handle    Handle of the instance
* @param[in]   name      name
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_host_name_get(hudi_handle handle, char *name);

/**
* @brief       Get host device mac when bluetooth as slave role
* @param[in]   handle    Handle of the instance
* @param[in]   mac       mac addr
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_host_mac_get(hudi_handle handle, char *mac);

/**
* @brief       Reconnect host device when bluetooth as slave role
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_reconnect(hudi_handle handle);

// new interfaces

/**
* @brief       Set bluetooth app task
* @param[in]   handle    Handle of the instance
* @param[in]   task      Bluetooth app task
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_app_task_set(hudi_handle handle, hudi_bluetooth_app_task_e task);

/**
* @brief       Set bluetooth dac
* @param[in]   handle    Handle of the instance
* @param[in]   dac       Bluetooth dac
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_dac_set(hudi_handle handle, uint8_t dac);

/**
* @brief       Get bluetooth dac
* @param[in]   handle    Handle of the instance
* @param[out]  dac       Pointer to bluetooth dac
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_dac_get(hudi_handle handle, int *dac);

/**
* @brief       Bluetooth dial back
* @param[in]   handle    Handle of the instance
* @param[in]   len       Phone number len
* @param[in]   number    Phone number
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_dial_back(hudi_handle handle, size_t len, const char *number);

/**
* @brief       Get bluetooth call status
* @param[in]   handle    Handle of the instance
* @param[out]  status    Pointer to bluetooth call status
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e *status);

/**
* @brief       Answer the incoming call
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_call_answer(hudi_handle handle);

/**
* @brief       Reject the incoming call
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_call_reject(hudi_handle handle);

/**
* @brief       Get the currently phone number
* @param[in]   handle    Handle of the instance
* @param[out]  number    Pointer to phone number
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_phone_number_get(hudi_handle handle, hudi_bluetooth_phone_number_t** number);

/**
* @brief       Set enable bluetooth report music track detials
* @param[in]   handle    Handle of the instance
* @param[in]   enabled   True to enable and false to disable
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_report_music_track_detials_enabled_set(hudi_handle handle, bool enabled);

/**
* @brief       Set on/off bluetooth fmtx
* @param[in]   handle    Handle of the instance
* @param[in]   on        on if true and off if false
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_fmtx_on_set(hudi_handle handle, bool on);

/**
* @brief       Set bluetooth fmtx power
* @param[in]   handle    Handle of the instance
* @param[in]   power     power of fmtx
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_fmtx_power_set(hudi_handle handle, uint8_t power);

/**
* @brief       Set bluetooth fmtx frequency
* @param[in]   handle      Handle of the instance
* @param[in]   frequency   Frequency of fmtx
* @retval      0           Success
* @retval      other       Error
*/
int hudi_bluetooth_fmtx_frequency_set(hudi_handle handle, uint16_t frequency);

/**
* @brief       Get bluetooth fmtx frequency
* @param[in]   handle      Handle of the instance
* @param[out]  frequency   Pointer of Frequency
* @retval      0           Success
* @retval      other       Error
*/
int hudi_bluetooth_fmtx_frequency_get(hudi_handle handle, uint16_t* frequency);

/**
* @brief       Set on/off bluetooth fmrx
* @param[in]   handle    Handle of the instance
* @param[in]   on        on if true and off if false
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_fmrx_on_set(hudi_handle handle, bool on);

/**
* @brief       Bluetooth fmrx search
* @param[in]   handle    Handle of the instance
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_fmrx_search(hudi_handle handle);

/**
* @brief       Bluetooth fmrx search range set
* @param[in]   handle    Handle of the instance
* @param[in]   lower     Lower bound of the range
* @param[in]   upper     Upper bound of the range
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_fmrx_search_range_set(hudi_handle handle, uint16_t lower, uint16_t upper);

/**
* @brief       Set bluetooth fmrx dac output lr way
* @param[in]   handle      Handle of the instance
* @param[in]   output_way  Way to output
* @retval      0           Success
* @retval      other       Error
*/
int hudi_bluetooth_fmrx_dac_output_lr_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_output_way_e output_way);

/**
* @brief       Set bluetooth fmrx search power
* @param[in]   handle    Handle of the instance
* @param[in]   power     power of fmrx search
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_fmrx_search_power_set(hudi_handle handle, uint8_t power);

/**
* @brief       Set bluetooth fmrx dac eq mode
* @param[in]   handle      Handle of the instance
* @param[in]   mode        Mode of dac
* @retval      0           Success
* @retval      other       Error
*/
int hudi_bluetooth_fmrx_dac_eq_mode_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode);

/**
* @brief       Bluetooth music play ctrl
* @param[in]   handle      Handle of the instance
* @param[in]   ctrl        Control
* @retval      0           Success
* @retval      other       Error
*/
int hudi_bluetooth_music_play_ctrl(hudi_handle handle, hudi_bluetooth_music_ctrl_e ctrl);

/**
* @brief       Bluetooth key music
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_key_music(hudi_handle handle);
/**
* @brief       Bluetooth pbap name get
* @param[in]   handle   Handle of the instance
* @param[out]  l        Point to pbap list
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_pbap_name_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l);

/**
* @brief       Bluetooth pbap part get
* @param[in]   handle   Handle of the instance
* @param[out]  l        Point to pbap list
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_pbap_part_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l);

/**
* @brief       Bluetooth dtmf send
* @param[in]   handle  Handle of the instance
* @param[in]   ch      The character
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_dtmf_send(hudi_handle handle, char ch);

/**
* @brief       Get host date time
* @param[in]   handle   Handle of the instance
* @param[out]  date     Pointer of date
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_host_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date);

/**
* @brief       Save SOC date time to bluetooth for ACC-off timekeeping
* @param[in]   handle   Handle of the instance
* @param[in]   date     Pointer to SOC local date time
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_soc_date_time_set(hudi_handle handle, const hudi_bluetooth_date_time_t* date);

/**
* @brief       Get continued SOC date time from bluetooth
* @param[in]   handle   Handle of the instance
* @param[out]  date     Pointer to SOC local date time
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_soc_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date);

/**
* @brief       Get bluetooth a2dp status
* @param[in]   handle   Handle of the instance
* @param[out]  status   Pointer of status
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_a2dp_playing_status_get(hudi_handle handle, hudi_bluetooth_a2dp_playing_status_e* status);

/**
* @brief       Get bluetooth music playing time
* @param[in]   handle   Handle of the instance
* @param[out]  time     Pointer of playing time
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_music_playing_time_get(hudi_handle handle, hudi_bluetooth_music_playing_time_t* status);

/**
* @brief       Toggle bluetooth calling sco status
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_calling_sco_status_set(hudi_handle handle);

/**
* @brief       Get bluetooth calling sco status
* @param[in]   handle   Handle of the instance
* @param[out]  status   Pointer to status of calling sco
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_calling_sco_status_get(hudi_handle handle, hudi_bluetooth_calling_sco_status_e* status);

/**
* @brief       Set bluetooth calling sco active report (CMD 0xf6)
* @param[in]   handle      Handle of the instance
* @param[in]   sco_status  Current sco status: 0 disconnected, 1 connected
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_calling_sco_report_set(hudi_handle handle, int sco_status);

/**
* @brief       Set bluetooth pin code
* @param[in]   handle   Handle of the instance
* @param[in]   pin      Pincode of bluetooth
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_pincode_set(hudi_handle handle, const hudi_bluetooth_pincode_t* p);

/**
* @brief       Get bluetooth pin code
* @param[in]   handle   Handle of the instance
* @param[out]  pin      Pointer to pincode of bluetooth
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_pincode_get(hudi_handle handle, hudi_bluetooth_pincode_t* p);

/**
* @brief       Set bluetooth mute status
* @param[in]   handle   Handle of the instance
* @param[in]   status   Mute status, 0 to unmute
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_mute_set(hudi_handle handle, int status);

/**
* @brief       Set bluetooth power on
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_power_on(hudi_handle handle);

/**
* @brief       Set bluetooth power off
* @param[in]   handle   Handle of the instance
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_power_off(hudi_handle handle);   

/**
* @brief       Get bluetooth music pos
* @param[in]   handle   Handle of the instance
* @param[out]  pos      Pointer of the pos
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_music_pos_get(hudi_handle handle, hudi_bluetooth_music_pos_t* pos);

/**
* @brief       Set bluetooth audio path
* @param[in]   handle   Handle of the instance
* @param[in]   path     Audio path
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_audio_path_set(hudi_handle handle, hudi_bluetooth_audio_path_e path);

/**
* @brief       Get bluetooth audio path
* @param[in]   handle   Handle of the instance
* @param[out]  path     Pointer to audio path
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_audio_path_get(hudi_handle handle, hudi_bluetooth_audio_path_e* path);

/**
* @brief       Get bluetooth back detector status
* @param[in]   handle   Handle of the instance
* @param[out]  status   Pointer to back detector status
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_backdet_get(hudi_handle handle, hudi_bluetooth_backdet_status_e* status);

/**
* @brief       Start ota
* @param[in]   handle      Handle of the instance
* @param[in]   total_len   firmware total len
* @retval      0           Success
* @retval      other       Error
*/
int hudi_bluetooth_ota_start(hudi_handle handle, uint32_t total_len);

/**
* @brief       Write data in ota mode
* @param[in]   handle  Handle of the instance
* @param[in]   data    data
* @param[in]   len     data len
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_ota_write(hudi_handle handle, const uint8_t *data, uint32_t len);

/**
* @brief       Ota end
* @param[in]   handle  Handle of the instance
* @param[out]  end_len actual sent len
* @param[out]  error   fot error
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_ota_end(hudi_handle handle, uint32_t* end_len, hudi_bluetooth_fot_error_e* error);

/**
* @brief       Ota abort
* @param[in]   handle  Handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_ota_abort(hudi_handle handle);

/**
* @brief       Full Ota upgrade, including start and end
* @param[in]   handle    Handle of the instance
* @param[in]   firmware  Firmware
* @param[in]   len       Length of firmware
* @retval      0         Success
* @retval      other     Error
*/
int hudi_bluetooth_ota_upgrade(hudi_handle handle, const uint8_t *firmware, uint32_t len);

/**
* @brief       Get the progress of ota
* @param[in]   handle       Handle of the instance
* @param[out]  sent         Sent data len
* @param[out]  total        Total data len
* @param[out]  in_progress  True when in progress
* @retval      0            Success
* @retval      other        Error
*/
int hudi_bluetooth_ota_progress(hudi_handle handle, uint32_t *sent, uint32_t *total, bool* in_progress);

/**
* @brief       Set the mode of rfcom connection
* @param[in]   handle       Handle of the instance
* @param[in]   mode         mode
* @retval      0            Success
* @retval      other        Error
*/
int hudi_bluetooth_rfcom_connect_mode_set(hudi_handle handle, hudi_bluetooth_rfcom_connect_mode_e mode);

#ifdef __cplusplus
}
#endif

#endif
