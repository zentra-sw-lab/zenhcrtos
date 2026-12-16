/**
* @file
* @brief                Hichip Bluetooth Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_BT_H__
#define __HSVC_BT_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_BT_SERVICE "BT"

typedef enum HsvcBtMsgType {
	HSVC_BT_MSG_OPEN_SESSION,
	HSVC_BT_MSG_OPEN_RADIO_FREQ,
	HSVC_BT_MSG_CLOSE_RADIO_FREQ,
	HSVC_BT_MSG_SEARCH_DEVICE,
	HSVC_BT_MSG_ABORT_SEARCH_DEVICE,
	HSVC_BT_MSG_DISCONNECT_DEVICE,
	HSVC_BT_MSG_CONNECT_DEVICE,
	HSVC_BT_MSG_IGNORE_DEVICE,
	HSVC_BT_MSG_IGNORE_PHONE,
	HSVC_BT_MSG_IGNORE_HID_PHONE,
	HSVC_BT_MSG_SET_VOLUME,
	HSVC_BT_MSG_GET_VOLUME,
	HSVC_BT_MSG_SET_AUDIO_INPUT_CH, // 10
	HSVC_BT_MSG_GET_AUDIO_INPUT_CH,
	HSVC_BT_MSG_GET_LOCALNAME,
	HSVC_BT_MSG_SET_LOCALNAME,
	HSVC_BT_MSG_SET_SLAVE_MODE,
	HSVC_BT_MSG_SET_MASTER_MODE,
	HSVC_BT_MSG_GET_MODE,
	HSVC_BT_MSG_GET_STATUS,
	HSVC_BT_MSG_GET_HID_STATUS,
	HSVC_BT_MSG_GET_SAVED_DEVICE_LIST,
	HSVC_BT_MSG_GET_INQUIRY_DEVICE_LIST,
	HSVC_BT_MSG_SET_EXTIO_FUNC, // 20
	HSVC_BT_MSG_GET_EXTIO_INPUT_STATUS,
	HSVC_BT_MSG_SET_EXTIO_OUTPUT,
	HSVC_BT_MSG_SET_AUDIO_OUTPUT_CTRL,
	HSVC_BT_MSG_STANDBY_ENTER,
	HSVC_BT_MSG_SET_SIGNAL_CHANNEL,
	HSVC_BT_MSG_GET_SIGNAL_CHANNEL,
	HSVC_BT_MSG_SET_BACKLIGHT_ONOFF,
	HSVC_BT_MSG_GET_INFO,
	HSVC_BT_MSG_RF_ON,
	HSVC_BT_MSG_RF_OFF, // 30
	HSVC_BT_MSG_SET_SPP_RX_CB,
	HSVC_BT_MSG_SPP_WRITE,
	HSVC_BT_MSG_SET_CONFIG,
	HSVC_BT_MSG_INIT_CAST_HID_SVC,
	HSVC_BT_MSG_DEINIT_CAST_HID_SVC,
	HSVC_BT_MSG_START_CAST_HID_SVC,
	HSVC_BT_MSG_STOP_CAST_HID_SVC,
	HSVC_BT_MSG_GET_HID_EVT_CB,
	HSVC_BT_MSG_RECONNECT,
	HSVC_BT_MSG_GET_INFO_NAME,
	HSVC_BT_MSG_SET_HID_CONFIG,
	// new msg types
	HSVC_BT_MSG_DIAL, // 拨号 40
	HSVC_BT_MSG_HANG_UP, // 挂电话
	HSVC_BT_MSG_ANSWER_CALL, // 接电话
	HSVC_BT_MSG_GET_CALL_STATUS, //
	HSVC_BT_MSG_GET_PHONENUMBER, // 获取电话号
	HSVC_BT_MSG_DTMF_SEND, // 发送DTMF信号通知
	HSVC_BT_MSG_RECONNECT_DEVICE, // 重新连接设备
	HSVC_BT_MSG_SYNC_CONTACTS, // 同步通讯录
	HSVC_BT_MSG_GET_DEVICE_INFO, // 获得链接的设备信息
	HSVC_BT_MSG_GET_MUSIC_INFO, // 获得正在播放的音乐信息
	HSVC_BT_MSG_MUSIC_PLAY_CTRL, // 音乐播放控制
	HSVC_BT_MSG_GET_VOICE_TO_PHONE, // 音频是否输出到手机
	HSVC_BT_MSG_SET_VOICE_TO_PHONE, // 设置音频输出到手机
	HSVC_BT_MSG_GET_CALL_LOG, // 获取通话记录
	HSVC_BT_MSG_GET_MUSIC_LYRIC, // 获取歌词
	HSVC_BT_MSG_SET_APP_TASK_MODE, // 设置应用任务模式
	HSVC_BT_MSG_GET_DATE_TIME, //获取时间
	HSVC_BT_MSG_FMTX_ONOFF, //fmtx开关
	HSVC_BT_MSG_MUTE_SET, //静音设置
	HSVC_BT_MSG_FMTX_SET_FREQUENCY, //fmtx频点
	HSVC_BT_MSG_FMTX_SET_POWER, //fmtx功率
	HSVC_BT_MSG_POWER_OFF, // 关闭主控电源
	HSVC_BT_MSG_MUSIC_TRACK_DETIALS_ENABLED, //能够获取歌词
	HSVC_BT_MSG_SPEAKERPHONE_ENABLED, //扬声器状态
	HSVC_BT_MSG_BT_REBOOT, // 重启蓝牙
	HSVC_BT_MSG_BT_EQ_MODE_SET, // 设置蓝牙_eq模式
	HSVC_BT_MSG_BT_HID_RF_ON, // 设置开启BLE蓝牙
	HSVC_BT_MSG_BT_HID_RF_OFF, // 设置关闭BLE蓝牙
	HSVC_BT_MSG_BT_SHUTDOWN_ACK, // 主控同意蓝牙关机，发协议 CMD 0x07（收到 0x06=2 且已保存数据后调用）
	HSVC_BT_MSG_SET_EXTIO_PWM, /**< CMD_SET_BT_PWM_PARAM：先 freq 再 duty，见 hudi_bluetooth_extio_pwm_set */
	HSVC_BT_MSG_GET_SPP_CONNECTED, // query current spp link state
	HSVC_BT_MSG_GET_EBIKE_METER_STATUS,
	HSVC_BT_MSG_GET_EBIKE_LED_STATUS,
	HSVC_BT_MSG_RFCOM_CONNECT_MODE_SET, // 设置rfcom连接模式
	HSVC_BT_MSG_AUDIO_PATH_SET, //设置输出音频路径
	HSVC_BT_MSG_AUDIO_PATH_GET, //获取输出音频路径
	HSVC_BT_MSG_BACKDET_GET, //获取后置检测状态
	HSVC_BT_MSG_OTA_CHECK, /**< 检测是否存在蓝牙升级固件 */
	HSVC_BT_MSG_OTA_UPGRADE,
	HSVC_BT_MSG_SET_DAC_GAIN,
	HSVC_BT_MSG_GET_DAC_GAIN,
	HSVC_BT_MSG_SET_SOC_DATE_TIME,
	HSVC_BT_MSG_GET_SOC_DATE_TIME,
	HSVC_BT_MSG_SET_CALLING_SCO_REPORT, //使能模块主动上报通话SCO状态(协议CMD 0xf6)
	HSVC_BT_MSG_GET_CALLING_SCO_STATUS,} HsvcBtMsgType;

typedef struct {
	char path[256]; /**< Full path to .dcf firmware; empty means auto-search */
} HsvcBtOtaReq;

typedef struct {
	int result; /**< 0: success, negative: error code */
	char path[256]; /**< 检测到的升级固件完整路径 */
} HsvcBtOtaCheckResp;

typedef enum HsvcBtNotifyType {
	HSVC_BT_NOTIFY_CONNECT_RES,
	HSVC_BT_NOTIFY_CONNECT_TIMEOUT,
	HSVC_BT_NOTIFY_RECONNECTING,
	HSVC_BT_NOTIFY_RECONNECTED,
	HSVC_BT_NOTIFY_DISCONNECT_RES,
	HSVC_BT_NOTIFY_DEV_STATUS_CONNECTED,
	HSVC_BT_NOTIFY_DEV_STATUS_DISCONNECTED,
	HSVC_BT_NOTIFY_INQUIRY_COMPLETE,
	HSVC_BT_NOTIFY_INQUIRING,
	HSVC_BT_NOTIFY_INQUIRY_RES,
	HSVC_BT_NOTIFY_GPIO_INPUT_STATUS,
	HSVC_BT_NOTIFY_INPUT_EVENT,
	HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE,
	HSVC_BT_NOTIFY_SPP_CONNECTED,
	HSVC_BT_NOTIFY_SPP_DISCONNECT,
	HSVC_BT_NOTIFY_HID_DEVICE_STATUS,
	HSVC_BT_NOTIFY_HID_TOUCH_READY,

	// new notify typs
	HSVC_BT_NOTIFY_CALL_TERMINATED,     // 通话终止
	HSVC_BT_NOTIFY_INCOMING_CALL,       // 有电话进来
	HSVC_BT_NOTIFY_OUTGOING_CALL,       // 打电话出去
	HSVC_BT_NOTIFY_ANSWER_CALL,         // 接电话
	HSVC_BT_NOTIFY_CONTACTS_UPDATED,    // 更新通讯录
	HSVC_BT_NOTIFY_MUSIC_INFO_UPDATED,  // 更新音乐信息
	HSVC_BT_NOTIFY_MUSIC_LYRIC_UPDATED, // 更新歌词
	HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_CONNECTED, // 连接状态更新-已连接
	HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_DISCONNECTED, // 连接状态更新-已断开
	HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_SHUTDOWN_REQUEST, // CMD 0x06 value=2：蓝牙请求关机
	HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_ACC_BOOT,       // CMD 0x06 value=3：ACC/低功耗唤醒主控
	HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_COLD_BOOT,      // CMD 0x06 value=4：蓝牙冷开机上电
	HSVC_BT_NOTIFY_CALL_STATUS_UPDATE,
	HSVC_BT_NOTIFY_A2DP_STATUS_UPDATE,  // 更新音乐播放状态
	HSVC_BT_NOTIFY_TIME_UPDATE,
	HSVC_BT_NOTIFY_CALLING_SCO_STATUS,
	HSVC_BT_NOTIFY_BT_ADC_VOLTAGE, /* 蓝牙上报 ADC：adc_pin + voltage_mv(mV)，载荷 btAdcVoltage */
	HSVC_BT_NOTIFY_EBIKE_METER_STATUS_UPDATE,
	HSVC_BT_NOTIFY_EBIKE_LED_STATUS_UPDATE,
	HSVC_BT_NOTIFY_OTA_PROGRESS_UPDATE,   /**< OTA 升级进度更新（0~100） */
	HSVC_BT_NOTIFY_OTA_RESULT_SUCCESS,    /**< OTA 升级成功 */
	HSVC_BT_NOTIFY_OTA_RESULT_FAILED,     /**< OTA 升级失败 */
	HSVC_BT_NOTIFY_SOC_TIME_UPDATE,       /**< 蓝牙主动上报续时后的 SOC 时间 */
} HsvcBtNotifyType;


typedef enum {
	HSVC_BT_DEVICE_STATUS_DISCONNECTED,
	HSVC_BT_DEVICE_STATUS_CONNECTED,
} HsvcBtDeviceStatus;

typedef enum {
	HSVC_BT_MODE_MASTER,
	HSVC_BT_MODE_SLAVE,
} HsvcBtMode;

typedef enum {
	HSVC_BT_RFCOM_CONNECT_MODE_BLUETOOTH = 0,
	HSVC_BT_RFCOM_CONNECT_MODE_CARPLAY,
	HSVC_BT_RFCOM_CONNECT_MODE_ANDROID_AUTO,
	HSVC_BT_RFCOM_CONNECT_MODE_CARLIFE, //开启主动连接carlife(手机连接前调用)
	HSVC_BT_RFCOM_CONNECT_MODE_HICAR,
} HsvcBtRfcomConnectMode;

typedef enum {
	HSVC_BT_MODULE_STATUS_NONE,
	HSVC_BT_MODULE_STATUS_ACTIVE,
	HSVC_BT_MODULE_STATUS_CONNECTED,
	HSVC_BT_MODULE_STATUS_DISCONNECTED,
	HSVC_BT_MODULE_STATUS_INQUIRY,
	HSVC_BT_MODULE_STATUS_INQUIRY_COMPLETE,
} HsvcBtModuleStatus;

typedef enum {
	HSVC_BT_AUDIO_CH_LINEIN,
	HSVC_BT_AUDIO_CH_SPDIF,
} HsvcBtAudioChannel;

#if defined(CONFIG_HSVC_BT_AC6966YY)
#ifndef HSVC_BT_IO_GROUP_NUM
#define HSVC_BT_IO_GROUP_NUM 16
#endif
#ifndef HSVC_BT_EXTIO_ENC
#define HSVC_BT_EXTIO_ENC(port_group, pin) ((HSVC_BT_IO_GROUP_NUM) * (port_group) + (pin))
#endif
typedef enum {
	HSVC_BT_EXTIO_PA5  = HSVC_BT_EXTIO_ENC(0, 5),
	HSVC_BT_EXTIO_PA6  = HSVC_BT_EXTIO_ENC(0, 6),
	HSVC_BT_EXTIO_PA10 = HSVC_BT_EXTIO_ENC(0, 10),
	HSVC_BT_EXTIO_PB0  = HSVC_BT_EXTIO_ENC(1, 0),
	HSVC_BT_EXTIO_PB2  = HSVC_BT_EXTIO_ENC(1, 2),
	HSVC_BT_EXTIO_PB9  = HSVC_BT_EXTIO_ENC(1, 9),
	HSVC_BT_EXTIO_PB10 = HSVC_BT_EXTIO_ENC(1, 10),
	HSVC_BT_EXTIO_PC2  = HSVC_BT_EXTIO_ENC(2, 2),
	HSVC_BT_EXTIO_PC3  = HSVC_BT_EXTIO_ENC(2, 3),
	HSVC_BT_EXTIO_PC4  = HSVC_BT_EXTIO_ENC(2, 4),
} HsvcBtExtio;
#else
typedef enum {
	HSVC_BT_EXTIO_PB10 = 6,
	HSVC_BT_EXTIO_PB9 = 7,
	HSVC_BT_EXTIO_PB2 = 13,
	HSVC_BT_EXTIO_PB0 = 15,
	HSVC_BT_EXTIO_PC3 = 21,
	HSVC_BT_EXTIO_PC2 = 22,
	HSVC_BT_EXTIO_PA10 = 25,
	HSVC_BT_EXTIO_PA8 = 8,
} HsvcBtExtio;
#endif /* CONFIG_HSVC_BT_AC6951C */

typedef enum {
	HSVC_BT_EXTIO_FUNC_INPUT = 0,
	HSVC_BT_EXTIO_FUNC_OUTPUT,
	HSVC_BT_EXTIO_FUNC_PWM,
} HsvcBtExtioFunc;

typedef enum {
	HSVC_BT_AUDIO_CTRL_PLAY = 0,
	HSVC_BT_AUDIO_CTRL_NEXT,
	HSVC_BT_AUDIO_CTRL_PREV,
	HSVC_BT_AUDIO_CTRL_STOP,
	HSVC_BT_AUDIO_CTRL_VOL_UP,
	HSVC_BT_AUDIO_CTRL_VOL_DWOM,
	HSVC_BT_AUDIO_CTRL_MUTE,
	HSVC_BT_AUDIO_CTRL_UNMUTE,
} HsvcBtAudioCtrl;

typedef enum {
	HSVC_BT_ROLE_SLAVE,
	HSVC_BT_ROLE_MASTER,
	HSVC_BT_ROLE_DUAL,
	HSVC_BT_ROLE_INVALID,
} HsvcBtRole;

typedef enum {
    HSVC_APP_TASK_DUMMY = 0,
    HSVC_APP_TASK_IIS = 1,
    HSVC_APP_TASK_BT = 2,
    HSVC_APP_TASK_FMRX = 3,
	HSVC_APP_TASK_SPDIF = 4,
	HSVC_APP_TASK_AV_IN = 5,
} HsvcBtAppTaskMode;

typedef enum {
    HSVC_BT_A2DP_STATUS_INITING = 0, //! @brief 正在初始化
    HSVC_BT_A2DP_STATUS_WAITING,     //! @brief 等待连接
    HSVC_BT_A2DP_STATUS_RECONN,      //! @brief 正在回连
    HSVC_BT_A2DP_STATUS_IDLE,        //! @brief 已连接、没有电话和音乐活动
    HSVC_BT_A2DP_STATUS_IN_CALL,     //! @brief 正在播放电话
    HSVC_BT_A2DP_STATUS_STREAMING,   //! @brief 正在播放音乐
} HsvcBtA2dpStatus;

typedef enum {
	HSVC_BT_CALLING_SCO_PHONE,      //打电话声音从手机出
	HSVC_BT_CALLING_SCO_BT,			//打电话声音从蓝牙出
} HsvcBtCallingScoStatus;

typedef struct {
	int index;
	char mac[6];
	char name[128];
	HsvcBtDeviceStatus status;
} HsvcBtDeviceItem;

typedef struct {
	int type;
	int code;
	int value;
} HsvcBtInputEvent;

typedef struct {
	char pwd[64];
	char name[64];
	HsvcBtRole role;
	uint32_t baudRate;
} HsvcBtConfigReq;

typedef struct {
	int (*sppRxPacket)(unsigned char *data, unsigned int len);
} HsvcBtSetSppRxCbReq;

typedef struct {
	char mac[6];
	char name[128];
} HsvcBtDeviceReq;
/* connnect / disconnect / ingnore req */

typedef struct {
	HsvcBtExtio extio;
	HsvcBtExtioFunc func;
} HsvcBtExtioFuncReq;

typedef struct {
	char *buf;
	int length;
} HsvcBtSppData;

typedef struct {
	char uuid[16];
	int length;
} HsvcBtSppUuid;

typedef struct {
	int status;
	char name[64];
} HsvcBtHidDevSta;

typedef struct {
    uint16_t duration;
    size_t lyric_offset;
    size_t name_offset;
    size_t album_offset;
    size_t total_len;
    char str[1];
} HsvcBtMusicTrack;

typedef struct {
	HsvcBtExtio extio;
	int value;
} HsvcBtExtioItem;
typedef struct {
	int pinpad;
	int freq;
	int duty;
} HsvcBtExtioPwmReq;
typedef struct {
	uint8_t adc_pin;
	uint16_t voltage_mv;
	uint16_t dts_map_code;
} HsvcBtBtAdcVoltage;

typedef struct {
	uint8_t device_no;
	uint16_t seq_code;

	int8_t P;
	int8_t ride_mode;
	int8_t side_bracket;
	int8_t pass_protectiont;
	int8_t speed_limiting;
	int8_t is_charging;
	int8_t overspeed;

	int8_t motor_phase_loss;
	int8_t boost;
	int8_t cruise;
	int8_t undervoltage_protection;
	int8_t controller_failure;
	int8_t handle_failure;
	int8_t hall_fault;
	int8_t push_cart_sign_6km;
	int8_t frequency_conversion;

	int8_t anti_flying_vehicle_protection;
	int8_t move_charging;
	int8_t controller_protection;
	int8_t brake;
	int8_t motor_working;
	int8_t speed_gear;

	int8_t speed_limit;
	int8_t electronic_brake;
	int8_t reverse_sitter;
	int8_t locked_rotor_protection;
	int8_t overcurrent_protection;
	int8_t enable_ekk_standby_power_supply;
	int8_t speed_protocol;
	int8_t enable_push_to_talk;
	int8_t current_mark_70;
	int8_t cloud_powered;

	int8_t electric_current;
	uint32_t speed_V;
	int8_t battery_percent;
	int8_t battery_type;
	int8_t electric_percent;

	int8_t V36;
	int8_t V48;
	int8_t V60;
	int8_t V64;
	int8_t V72;
	int8_t V80;
	int8_t V84;
	int8_t V96;
	int8_t V108;

	int8_t time_minute;
	int8_t time_minute_has;
	int8_t time_hour;
	int8_t time_hour_has;

	uint32_t circumscribed_hall;
	int8_t sif_left_turn;
	int8_t sif_right_turn;
	int8_t mode;

	int8_t brake_failure;
	int8_t hibernate;
	int8_t double_battery;

	int8_t tire_pressure;
	int8_t cushion;
	int8_t battery_over_vol;
	int8_t battery_over_cur;
	int8_t battery_over_temp;
	int8_t battery_vol_type;
	float battery_vol;

	double cur_mileage;
	double total_mileage;
} HsvcBtEbikeMeterStatus;

typedef struct {
	uint8_t left_turn_Signal;
	uint8_t right_turn_Signal;
	uint8_t Headlight;
	uint8_t Position_Light;
	uint8_t low_beam;
} HsvcBtEbikeLedStatus;
/* extio output request */

typedef struct {
	unsigned int num;
	HsvcBtDeviceItem item[0];
} HsvcBtGetDeviceListResp;
/* get saveList / inquiryList and return it */

typedef struct {
	char name[64];
	unsigned char mac[6];
	unsigned char version[32];
} HsvcBtGetInfoResp;

typedef struct {
	int (*eventCallback)(unsigned int, char *, unsigned int);
} HsvcBtGetHidEvtCbResp;

typedef struct {
	size_t len;
	char number[1];
} HsvcBtPhoneNumberResp;

// response of HSVC_BT_MSG_GET_MUSIC_INFO and HSVC_BT_NOTIFY_MUSIC_INFO_UPDATED
typedef struct {
	size_t len;
	size_t nameOffset;   
	size_t singerOffset; 
	size_t albumOffset;  
	char buf [1];
} HsvcBtMusicInfoResp;

// response of HSVC_BT_NOTIFY_MUSIC_LYRIC_UPDATED and HSVC_BT_MSG_GET_MUSIC_LYRIC
typedef struct {
	size_t len;
	char lyric[1];
} HsvcBtMusicLyricResp;

#define HSVC_BT_PHONE_NUMBER_COUNT (50)
// response of HSVC_BT_NOTIFY_INCOMING_CALL and HSVC_BT_OUTGOING_CALL
typedef struct {
	char number[HSVC_BT_PHONE_NUMBER_COUNT];
} HsvcBtCallResp;

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} HsvcBtGetDateTimeResp;

typedef struct {
	uint8_t progress; /**< OTA 升级进度，0~100 */
} HsvcBtOtaProgress;

typedef struct {
	HsvcBtNotifyType notifyType;
	union {
		HsvcBtDeviceItem deviceItem;
		HsvcBtInputEvent inputEvent;
		HsvcBtExtioItem extioItem;
		HsvcBtBtAdcVoltage btAdcVoltage;
		HsvcBtGetInfoResp info;
		HsvcBtSppUuid sppUuid;
		HsvcBtHidDevSta hidDevSta;
		HsvcBtMusicTrack musicinfotrack;

		HsvcBtCallResp call; // 电话
		int callStatus; // 电话状态，见 hudi_bluetooth_call_status_e
		HsvcBtMusicInfoResp musicInfo; // 音乐
		HsvcBtMusicLyricResp lyric; // 歌词
		HsvcBtA2dpStatus a2dpStatus;
		HsvcBtGetDateTimeResp time;
		HsvcBtCallingScoStatus scoStatus;
		HsvcBtEbikeMeterStatus ebikeMeterStatus;
		HsvcBtEbikeLedStatus ebikeLedStatus;
		HsvcBtOtaProgress otaProgress; /**< OTA 升级进度 */
	};
} HsvcBtNotifyTopic;

/* new msg types
 * HSVC_BT_MSG_DIAL                   // 拨号
 * HSVC_BT_MSG_HANG_UP                // 挂电话
 * HSVC_BT_MSG_ANSWER_CALL            // 接电话
 * HSVC_BT_MSG_SYNC_CONTACTS          // 同步通讯录
 * (X) HSVC_BT_MSG_SWITCH_CH          // 切换音频通道 // 没有切换音频通道的消息
 * HSVC_BT_MSG_GET_DEVICE_INFO        // 获得链接的设备信息
 * HSVC_BT_MSG_GET_MUSIC_INFO         // 获得正在播放的音乐信息
 * HSVC_BT_MSG_MUSIC_PLAY_CTRL        // 音乐播放控制 // 可能要合并到 HSVC_BT_MSG_AUDIO_CTRL 中
 *     * HSVC_BT_MSG_MUSIC_PLAY/      // 播放
 *     * HSVC_BT_MSG_MUSIC_PAUSE      // 暂停
 *     * HSVC_BT_MSG_MUSIC_PLAY_PREV  // 上一首
 *     * HSVC_BT_MSG_MUSIC_PLAY_NEXT  // 下一首
 * HSVC_BT_MSG_GET_VOICE_TO_PHONE     // 音频是否输出到手机
 * HSVC_BT_MSG_SET_VOICE_TO_PHONE     // 设置音频输出到手机
 *     * HSVC_BT_VOICE_TO_PHONE_ON    // 开启
 *     * HSVC_BT_VOICE_TO_PHONE_OFF   // 关闭
 * HSVC_BT_MSG_GET_CALL_LOG           // 获取通话记录
 * HSVC_BT_MSG_GET_MUSIC_LYRIC        // 获取当前歌词
 */

/* new notify types
 * HSVC_BT_NOTIFY_CALL_TERMINATED    // 通话终止
 * HSVC_BT_NOTIFY_INCOMING_CALL      // 有电话进来
 * HSVC_BT_NOTIFY_OUTGOING_CALL      // 打电话出去
 * HSVC_BT_NOTIFY_ANSWER_CALL        // 接电话
 * HSVC_BT_NOTIFY_CONTACTS_UPDATED   // 更新通讯录
 * HSVC_BT_NOTIFY_MUSIC_INFO_UPDATED // 更新音乐信息
 *     * 歌名
 *     * 歌手名
 *     * 专辑名
 * HSVC_BT_NOTIFY_MUSIC_LYRIC_UPDATED // 更新歌词
 */

// request of HSVC_BT_MSG_DIAL
typedef struct {
	char number[HSVC_BT_PHONE_NUMBER_COUNT];
} HsvcBtDialReq;

typedef struct {
	char number[HSVC_BT_PHONE_NUMBER_COUNT];
	char name[128];
} HsvcBtContactsItem;

// response of HSVC_BT_MSG_SYNC_CONTACTS
typedef struct {
	size_t count;
	HsvcBtContactsItem items[1];
} HsvcBtSyncContactsResp;

typedef struct {
	unsigned int type;
	char number[HSVC_BT_PHONE_NUMBER_COUNT];
	char name[128];
	char data[128];
	char date_str[128];
	char time_str[128];
} HsvcBtCallLogItem;

// response of HSVC_BT_MSG_GET_CALL_LOG
typedef struct {
	size_t count;
	HsvcBtCallLogItem items[1];
} HsvcBtGetCallLogResp;

// response of HSVC_BT_MSG_GET_DEVICE_INFO
typedef struct {
	char number[HSVC_BT_PHONE_NUMBER_COUNT];
	size_t len;
	char name[1];
} HsvcBtGetDeviceInfoResp;

// 发送 HSVC_BT_MSG_MUSIC_PLAY_CTRL 请求的时候，
// 将 `request` 的 `data` 成员设置为下列值之一，并将 `len` 成员设置为0
typedef enum {
	HSVC_BT_MUSIC_PLAY_PREV ,
	HSVC_BT_MUSIC_PLAY_NEXT ,
	HSVC_BT_MUSIC_CTRL_PLAY ,
	HSVC_BT_MUSIC_CTRL_PAUSE ,
	HSVC_BT_MUSIC_CTRL_VOLUME_UP ,
	HSVC_BT_MUSIC_CTRL_VOLUME_DOWN
} HsvcBtMusicPlayCtrl;

typedef enum {
	HSVC_BT_VOICE_TO_PHONE_OFF = 0,
	HSVC_BT_VOICE_TO_PHONE_ON,
} HsvcBtVoiceToPhone;
int hsvc_bt_key_music_event(void);
#ifdef __cplusplus
}
#endif

#endif
