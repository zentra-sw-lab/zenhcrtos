#ifndef __HUDI_BLUETOOTH_INTER_H__
#define __HUDI_BLUETOOTH_INTER_H__

#include <hudi_com.h>
#include <hudi_bluetooth.h>

#define UART_RX_BUFFER_SIZE     1024
#define PROTO_FRAME_CMD_SIZE    128
#define BLUETOOTH_MAC_LEN       6
#define BLUETOOTH_NAME_LEN      128
#define BLUETOOTH_ADCKEY_MAX_NUM    16
#define BLUETOOTH_LOCAL_NAME_LEN    32
#define BLUETOOTH_MAX_VOLUME_RANGE   32
#define BLUETOOTH_DEVICE_TREE_PATH      "/proc/device-tree/bluetooth/"
#define BLUETOOTH_HID_DEVICE_TREE_PATH  "/proc/device-tree/bluetooth-hid/"

typedef enum
{
    /* The candidate frame needs more UART data before it can be verified. */
    HUDI_BLUETOOTH_FRAME_INCOMPLETE = -1,
    /* The candidate frame is complete and valid. */
    HUDI_BLUETOOTH_FRAME_OK = 0,
    /* The candidate frame header, length, or field layout is invalid. */
    HUDI_BLUETOOTH_FRAME_INVALID = 2,
    /* The candidate frame is complete but its checksum does not match. */
    HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR = 3,
} hudi_bluetooth_frame_status_e;

typedef struct
{
    char device_id [32];
    char device_name[32];
    char firmware_ver[32];
    char mac_addr[6];
    char host_name[32];
    char host_mac[6];
    int ret_code;
    int baudrate;
    int audio_volume;
    int audio_input_ch;
    int sync_flag;
    int sync_wait_report_cmd;
    int battery_level;
    int desc_type;
    int dac;
    uint16_t fmtx_freq;

    hudi_bluetooth_date_time_t date_time;
    hudi_bluetooth_date_time_t soc_date_time;
    hudi_bluetooth_music_playing_time_t music_playing_time;

    hudi_bluetooth_call_status_e call_status;
    hudi_bluetooth_a2dp_playing_status_e a2dp_playing_status;

    hudi_bluetooth_pbap_list_t* pbap_list;
    hudi_bluetooth_phone_number_t** output_phone_number;

    uint8_t signal_channelmap[10];
    hudi_bluetooth_mode_e mode;
    hudi_bluetooth_status_e status;
    uint8_t bt_on_stat;
    hudi_bluetooth_hid_device_status_e hid_status;
    hudi_bluetooth_device_t connected_res;
    hudi_bluetooth_device_t inquiry_res;
    hudi_bluetooth_extio_input_t input_pinset;
    hudi_bluetooth_adc_voltage_t adc_voltage_report;
    hudi_bluetooth_calling_sco_status_e calling_sco_status;
    hudi_bluetooth_pincode_t pincode;
    hudi_bluetooth_audio_path_e audio_path;
    hudi_bluetooth_ebike_sif_t ebike_sif;
    hudi_bluetooth_ebike_led_status_t ebike_led_status;

    hudi_bluetooth_backdet_status_e backdet;

    int (*proto_parse)(hudi_handle handle, char *buf, int len, int *buf_offset);
    int (*rf_on)(hudi_handle handle);
    int (*rf_off)(hudi_handle handle);
    int (*scan_async)(hudi_handle handle);
    int (*scan_abort)(hudi_handle handle);
    int (*connect)(hudi_handle handle, char *device_mac);
    int (*reconnect)(hudi_handle handle);
    int (*disconnect)(hudi_handle handle);
    int (*ignore)(hudi_handle handle);
    int (*volume_set)(hudi_handle handle, int vol);
    int (*volume_get)(hudi_handle handle, int *vol);
    int (*audio_input_ch_set)(hudi_handle handle, hudi_bluetooth_audio_ch_e ch);
    int (*audio_input_ch_get)(hudi_handle handle, hudi_bluetooth_audio_ch_e *ch);
    int (*audio_output_ctrl)(hudi_handle handle, hudi_bluetooth_audio_ctrl_e ctrl);
    int (*mode_switch)(hudi_handle handle, hudi_bluetooth_mode_e mode);
    int (*mode_get)(hudi_handle handle, hudi_bluetooth_mode_e *mode);
    int (*status_get)(hudi_handle handle, hudi_bluetooth_status_e *sta);
    int (*bt_on_stat_get)(hudi_handle handle, uint8_t *on_stat);
    int (*localname_set)(hudi_handle handle, char *name);
    int (*localname_get)(hudi_handle handle, char *name);
    int (*firmware_ver_get)(hudi_handle handle, char *version);
    int (*extio_func_set)(hudi_handle handle, int pinpad, hudi_bluetooth_extio_func_e func);
    int (*extio_input)(hudi_handle handle, int pinpad, int *value);
    int (*extio_output)(hudi_handle handle, int pinpad, int value);
    int (*extio_pwm_set)(hudi_handle handle, int pinpad, int freq, int duty);
    int (*standby_key_set)(hudi_handle handle, int standby_irkey);
    int (*standby_enter)(hudi_handle handle);
    int (*reboot)(hudi_handle handle);
    int (*ir_usercode_set)(hudi_handle handle, int usercode);
    int (*signal_ch_set)(hudi_handle handle, char *bitmap);
    int (*signal_ch_get)(hudi_handle handle, char *bitmap);
    int (*extio_standby_status_set)(hudi_handle handle, int pinpad, int value);
    int (*hid_disc_set)(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type);
    int (*hid_message_set)(hudi_handle handle, char *hid_msg, int size);
    int (*hid_message_set_async)(hudi_handle handle, char *hid_msg, int size);
    int (*hid_device_name_set)(hudi_handle handle, char *name);
    int (*hid_device_name_get)(hudi_handle handle, char *name);
    int (*hid_peer_info_get)(hudi_handle handle, unsigned char mac[6], char *name, int name_len);
    int (*hid_rf_on)(hudi_handle handle);
    int (*hid_rf_off)(hudi_handle handle);
    int (*hid_device_status_get)(hudi_handle handle, hudi_bluetooth_hid_device_status_e *sta);
    int (*factory_set)(hudi_handle handle);
    int (*hid_device_delete)(hudi_handle handle);
    int (*hid_device_battery_level_get)(hudi_handle handle, int *value);
	int (*hid_device_disconnect)(hudi_handle handle);
    int (*spp_write)(hudi_handle handle, char *data, int size);
    int (*mac_addr_get)(hudi_handle handle, char *mac_addr);
    int (*mac_addr_set)(hudi_handle handle, const char *mac_addr);
    int (*host_name_get)(hudi_handle handle, char *host_name);
    int (*host_mac_get)(hudi_handle handle, char *host_mac);

    int (*app_task_set)(hudi_handle handle, hudi_bluetooth_app_task_e);
    int (*dac_set)(hudi_handle handle, uint8_t);
    int (*dac_get)(hudi_handle handle, int *dac);
    int (*dial_back)(hudi_handle handle, size_t len, const char *number);

    int (*call_answer)(hudi_handle handle);
    int (*call_reject)(hudi_handle handle);
    int (*call_status_get)(hudi_handle handle, hudi_bluetooth_call_status_e* status);
    int (*report_music_track_detials_enabled_set)(hudi_handle handle, bool enabled);

    int (*music_play_ctrl)(hudi_handle handle, hudi_bluetooth_music_ctrl_e);
    int (*key_music)(hudi_handle handle);

    int (*fmtx_on_set)(hudi_handle handle, bool on);
    int (*fmtx_power_set)(hudi_handle handle, uint8_t power);

    int (*fmrx_on_set)(hudi_handle handle, bool on);

    int (*fmrx_search)(hudi_handle handle);

    int (*fmrx_dac_output_lr_set)(hudi_handle handle, hudi_bluetooth_fmrx_dac_output_way_e output_way);

    int (*fmrx_search_power_set)(hudi_handle handle, uint8_t power);

    int (*fmrx_dac_eq_mode_set)(hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode);

    int (*phone_number_get)(hudi_handle handle, hudi_bluetooth_phone_number_t** number);
    int (*pbap_name_get)(hudi_handle handle, hudi_bluetooth_pbap_list_t* l);
    int (*pbap_part_get)(hudi_handle handle, hudi_bluetooth_pbap_list_t* l);

    int (*fmtx_frequency_set)(hudi_handle handle, uint16_t frequency);
    int (*fmtx_frequency_get)(hudi_handle handle, uint16_t* frequency);

    int (*fmrx_search_range_set)(hudi_handle handle, uint16_t lower, uint16_t upper);

    int (*dtmf_send)(hudi_handle handle, char ch);

    int (*host_date_time_get)(hudi_handle handle, hudi_bluetooth_date_time_t* date_time);
    int (*soc_date_time_set)(hudi_handle handle, const hudi_bluetooth_date_time_t* date_time);
    int (*soc_date_time_get)(hudi_handle handle, hudi_bluetooth_date_time_t* date_time);
    int (*a2dp_playing_status_get)(hudi_handle handle, hudi_bluetooth_a2dp_playing_status_e* status);
    int (*music_playing_time_get)(hudi_handle handle, hudi_bluetooth_music_playing_time_t* time);

    int (*calling_sco_status_set)(hudi_handle handle);
    int (*calling_sco_status_get)(hudi_handle handle, hudi_bluetooth_calling_sco_status_e* s);
    int (*calling_sco_report_set)(hudi_handle handle, int sco_status);
    int (*pincode_set)(hudi_handle handle, const hudi_bluetooth_pincode_t* p);
    int (*pincode_get)(hudi_handle handle, hudi_bluetooth_pincode_t* p);
    int (*mute_set)(hudi_handle handle, int status);
    int (*power_on)(hudi_handle handle);
    int (*power_off)(hudi_handle handle);
    int (*bt_shutdown_ack)(hudi_handle handle);
    int (*music_pos_get)(hudi_handle handle, hudi_bluetooth_music_pos_t* pos);

    int (*audio_path_get)(hudi_handle handle, hudi_bluetooth_audio_path_e* path);
    int (*audio_path_set)(hudi_handle handle, hudi_bluetooth_audio_path_e path);

    int (*backdet_get)(hudi_handle handle, hudi_bluetooth_backdet_status_e* status);

    int (*ota_start)(hudi_handle handle, uint32_t total_len);
    int (*ota_write)(hudi_handle handle, const uint8_t *data, uint32_t len);
    int (*ota_end)(hudi_handle handle, uint32_t* end_len, hudi_bluetooth_fot_error_e* error);
    int (*ota_abort)(hudi_handle handle);
    int (*ota_upgrade)(hudi_handle handle, const uint8_t *firmware, uint32_t len);
    int (*ota_progress)(hudi_handle handle, uint32_t *sent, uint32_t *total, bool* in_progress);

    int (*rfcom_connect_mode_set)(hudi_handle handle, hudi_bluetooth_rfcom_connect_mode_e);
} hudi_bluetooth_module_st;

typedef struct
{
    char dev_path[16];
    char status[16];
    void *priv;
} bluetooth_dts_resource_t;

typedef struct {
    hudi_bluetooth_pbap_item_type_e type;
    size_t name_len;
    const char* name;
    size_t phone_num_len;
    const char* phone_num;
    size_t date_len;
    const char* date;
} hudi_bluetooth_pbap_list_args;

/**
* @brief       Push a pbap item
* @param[in]   l     Pbap list
* @param[in]   args  Arguments
*/
static inline void hudi_bluetooth_pbap_list_push(hudi_bluetooth_pbap_list_t* l, const hudi_bluetooth_pbap_list_args* args) {
    size_t name_len = args->name_len + 1;
    size_t number_len = args->phone_num_len + 1;
    size_t date_len = args->date_len + 1;

    size_t total_len = name_len + number_len + date_len;

    size_t total_size = sizeof(hudi_bluetooth_pbap_item_t) + total_len;

    hudi_bluetooth_pbap_item_t* i = (hudi_bluetooth_pbap_item_t*)malloc(total_size);
    assert(i);
    memset(i, 0, total_size);

    i->type = args->type;
    i->total_size = total_len;
    i->name_offset = 0;
    memcpy(&i->str[i->name_offset], args->name, args->name_len);
    i->str[i->name_offset + args->name_len] = '\0';

    i->number_offset = i->name_offset + name_len;
    memcpy(&i->str[i->number_offset], args->phone_num, args->phone_num_len);
    i->str[i->number_offset + args->phone_num_len] = '\0';

    i->date_offset = i->number_offset + number_len;
    memcpy(&i->str[i->date_offset], args->date, args->date_len);
    i->str[i->date_offset + args->date_len] = '\0';

    size_t next_count = l->count + 1;
    if (next_count >= l->capacity) {
        l->capacity <<= 1;
        if (l->capacity < next_count) {
            l->capacity = next_count;
        }

        hudi_bluetooth_pbap_item_t** nitems = (hudi_bluetooth_pbap_item_t**)realloc(l->items, l->capacity * sizeof(hudi_bluetooth_pbap_item_t*));
        assert(nitems);
        l->items = nitems;
    }

    l->items[l->count] = i;
    l->count = next_count;
}

/**
* @brief       Push a pbap item
* @param[in]   L     Pbap list
* @param[in]   ARGS  Arguments
*/
#define HUDI_BLUETOOTH_PBAP_LIST_PUSH(L, ...) (hudi_bluetooth_pbap_list_push(L, &(hudi_bluetooth_pbap_list_args)__VA_ARGS__))

typedef struct
{
    int inited;
    int fd;
    int polling_enabled;
    int event_polling;
    int polling_stop;
    long int polling_tid;
    void *polling_sem;
    void *user_data;
    hudi_bluetooth_module_st *module;
    hudi_bluetooth_cb notifier;
    bluetooth_dts_resource_t dts_res;
} hudi_bluetooth_instance_t;



int _hudi_bluetooth_sem_init();
int _hudi_bluetooth_sem_timewait(int ms);
int _hudi_bluetooth_sem_post(void);
int _hudi_bluetooth_dts_resource_parse(hudi_bluetooth_instance_t *inst);
int hudi_bluetooth_rx_polling_start_early(hudi_handle handle);


/**
* @brief       Register specific bluetooth module instance to hudi interface layer
* @param[in]   handle  Handle of the instance
* @param[in]   module  Bluetooth module instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_module_register(hudi_handle handle, hudi_bluetooth_module_st *module);

/**
* @brief       Write data to bluetooth fd
* @param[in]   handle  Handle of the instance
* @param[in]   buf     Write buffer pointer
* @param[in]   len     Write buffer size
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_write(hudi_handle handle, char *buf, int len);

/**
* @brief       Read data from bluetooth fd
* @param[in]   handle  Handle of the instance
* @param[in]   buf     Read buffer pointer
* @param[in]   len     Read buffer size
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_read(hudi_handle handle, char *buf, int len);


/**
* @brief       Send bluetooth input device event
* @param[in]   handle  Handle of the instance
* @param[in]   func    Callback function
* @retval      0       Success
* @retval      other   Error
*/
int hudi_bluetooth_input_event_send(hudi_bluetooth_input_event_t event);

/**
* @brief       Configure bluetooth uart baudrate
* @param[in]   fd       file fd
* @param[in]   baudrate uart baudrate
* @retval      0        Success
* @retval      other    Error
*/
int hudi_bluetooth_uart_configure(int fd, int baudrate);


#endif
