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

typedef enum
{
    CMD_SET_BT_CMD_ACK = 0x00,
    CMD_SET_BT_POWER_ON = 0x02,
    CMD_SET_BT_POWER_OFF = 0x03,
    CMD_REPORT_CONNECT_RESULTS = 0x04,
    CMD_REPORT_DISCONNECT_RESULTS = 0x05,
    CMD_SET_INQUIRY_START = 0x06,
    CMD_SET_INQUIRY_STOP = 0x07,
    CMD_SET_CONNECT = 0x08,
    CMD_SET_DISCONNECT = 0x09,
    CMD_REPORT_CONNECT_STATUS = 0x0a,
    CMD_REPORT_INQUIRY_COMPLETE = 0x0b,
    CMD_REPORT_INQUIRY_RESULTS = 0x0c,
    CMD_SET_BT_MUSIC_VOL_VALUE = 0x14,
    CMD_SET_AUDIO_CHANNEL_INPUT_SELECT = 0x11,
    CMD_SET_BT_POWER_ON_TO_RX = 0x40,
    CMD_SET_BT_POWER_ON_TO_TX = 0x41,
    CMD_GET_BT_CONNECT_STATE = 0x44,
    CMD_REPORT_BT_CONNECT_STATE = 0x45,
    CMD_GET_BT_RECIVER_STATUS = 0x48,
    CMD_REPORT_BT_RECIVER_STATUS = 0x49,
    CMD_SET_BT_CTRL_CMD = 0x4a,
    CMD_SET_BT_SPEAKER_ONOFF = 0xcb,
    CMD_SET_BT_GPIO_OUT = 0xc6,
    CMD_SET_MUTE_MODE = 0xc7,
    CMD_SET_CVBS_MODE = 0xc8,
    CMD_SET_BT_OUTPUT_LEVELS = 0xcc,
    CMD_SET_LCD_OPEN_CLOSE_STATUS = 0xd0,
    CMD_SET_PWM_BACKLIGHT_FREQ = 0xd1,
    CMD_SET_LED_RED_GREEN_STATUS = 0xd2,
    CMD_SET_MUTE_MODE_ONOFF_STATUS = 0xd3,
    CMD_SET_PWM_BACKLIGHT_DUTY = 0xd4,
    CMD_SET_PWM_FAN_FREQ = 0xd5,
    CMD_SET_PWM_FAN_DUTY = 0xd6,
    CMD_REPORT_TYPEC_INPUT_STATUS = 0xd7,
    CMD_GET_TYPEC_INPUT_STATUS = 0xd8,
    CMD_SET_DAC_OUTPUT_STATUS = 0xd9,
    CMD_SET_MOTOR_LIMIT_FLAG_STATUS = 0xda,
    CMD_SET_MOTOR_LIMIT_CHECK_TYPE_STATUS = 0xdc,
    CMD_REPORT_PWM_FAN_INPUT_STATUS = 0xdd,
    CMD_GET_PWM_FAN_INPUT_STATUS = 0xde,
    CMD_REPORT_MOTOR_CURRENT_LIMIT_STATUS = 0xdf,
    CMD_GET_MOTOR_CURRENT_LIMIT_STATUS = 0xe0,
    CMD_SET_BT_LOCAL_NAME = 0xa1,
    CMD_GET_BT_LOCAL_NAME = 0xa2,
    CMD_REPORT_BT_LOCAL_NAME = 0xa3,
    CMD_GET_BT_VERSION = 0xa4,
    CMD_REPORT_BT_VERSION = 0xa5,
    CMD_GET_BT_LOCAL_MAC_ADDR = 0xa6,
    CMD_REPORT_BT_LOCAL_MAC_ADDR = 0xa7,
} hudi_bluetooth_ac6966b_cmd_id_e;

typedef enum
{
    DEVICE_STATUS_DISCONNECTED = 0,
    DEVICE_STATUS_CONNECTED,
} hudi_bluetooth_dev_connect_sta_e;

typedef struct
{
    unsigned short  frame_head;
    unsigned short  frame_len;
    unsigned char   frame_id;
    unsigned char   cmd_id;
    unsigned char   cmd_len;
    unsigned char   cmd_value[128];
    unsigned short  checksum;
} hudi_bluetooth_ac6966b_frame_t;

typedef struct
{
    int pinpad_lineout_det;
    int pinset_lineout_det;
    int pinpad_lcd_backlight;
    int pinset_lcd_backlight;
    int wifien_gpios;
    int wifien_gpios_value;
    int mute_gpios;
    int mute_gpios_value;
} ac6966b_dts_resource_t;

static ac6966b_dts_resource_t m_ac6966b_dts_res = {0};

#ifdef __HCRTOS__

#include <kernel/completion.h>
#include <kernel/lib/fdt_api.h>

static int _hudi_bluetooth_ac6966b_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    int np = fdt_node_probe_by_path("/hcrtos/bluetooth");
    if (np < 0)
    {
        return ret;
    }
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 0, (u32 *)&m_ac6966b_dts_res.pinpad_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lineout-det", 1, (u32 *)&m_ac6966b_dts_res.pinset_lineout_det);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 0, (u32 *)&m_ac6966b_dts_res.pinpad_lcd_backlight);
    fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 1, (u32 *)&m_ac6966b_dts_res.pinset_lcd_backlight);
    fdt_get_property_u_32_index(np, "wifien-gpios", 0, (u32 *)&m_ac6966b_dts_res.wifien_gpios);
    fdt_get_property_u_32_index(np, "wifien-gpios", 1, (u32 *)&m_ac6966b_dts_res.wifien_gpios_value);
    fdt_get_property_u_32_index(np, "mute-gpios", 0, (u32 *)&m_ac6966b_dts_res.mute_gpios);
    fdt_get_property_u_32_index(np, "mute-gpios", 1, (u32 *)&m_ac6966b_dts_res.mute_gpios_value);
    inst->dts_res.priv = &m_ac6966b_dts_res;

    return 0;
}

#else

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

static int _hudi_bluetooth_ac6966b_dts_parse(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    m_ac6966b_dts_res.pinpad_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 0);
    m_ac6966b_dts_res.pinset_lineout_det = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lineout-det", 1);
    m_ac6966b_dts_res.pinpad_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 0);
    m_ac6966b_dts_res.pinset_lcd_backlight = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "pinmux-lcd-backlight", 1);
    m_ac6966b_dts_res.wifien_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 0);
    m_ac6966b_dts_res.wifien_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "wifien-gpios", 1);
    m_ac6966b_dts_res.mute_gpios = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 0);
    m_ac6966b_dts_res.mute_gpios_value = _hudi_bluetooth_dts_uint32_get_by_index(BLUETOOTH_DEVICE_TREE_PATH "mute-gpios", 1);

    inst->dts_res.priv = &m_ac6966b_dts_res;

    return 0;
}

#endif

static void _hudi_bluetooth_ac6966b_checksum_calc(hudi_bluetooth_ac6966b_frame_t *frame)
{
    unsigned short sum = 0;
    if (frame == NULL)return;
    sum += (frame->frame_head & 0x00ff);
    sum += (frame->frame_head >> 8);
    sum += (frame->frame_len & 0x00ff);
    sum +=  (frame->frame_len >> 8);
    sum +=  frame->frame_id;
    sum +=  frame->cmd_id;
    sum +=  frame->cmd_len;
    for (int i = 0; i < frame->cmd_len; i++)
    {
        sum += frame->cmd_value[i];
    }
    frame->checksum = sum;
}

static int _hudi_bluetooth_ac6966b_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ac6966b_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ac6966b_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < 9)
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
    if (frame.frame_len < 9 || frame.frame_len > UART_RX_BUFFER_SIZE)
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
    if (frame.cmd_len > frame.frame_len - 9 ||
        frame.cmd_len >= PROTO_FRAME_CMD_SIZE)
    {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }
    memcpy(frame.cmd_value, offset, frame.cmd_len);
    offset += frame.cmd_len;
    _hudi_bluetooth_ac6966b_checksum_calc(&frame);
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

static int _hudi_bluetooth_ac6966b_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ac6966b_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ac6966b_frame_fmt_package(char *buf, int len, hudi_bluetooth_ac6966b_frame_t *frame)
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
    if (frame->cmd_len + 9 >= UART_RX_BUFFER_SIZE || frame->cmd_len >= PROTO_FRAME_CMD_SIZE)
    {
        return -1;
    }

    memcpy(frame->cmd_value, offset, frame->cmd_len);
    offset += frame->cmd_len;
    _hudi_bluetooth_ac6966b_checksum_calc(frame);
    temp = 0;
    temp1 = (*offset++) & 0x00ff;
    temp = (*offset++) & 0x00ff;
    temp <<= 8;
    temp += temp1;
    if (frame->checksum == temp)
        return 0;
    else
        return -1;
}

static int _hudi_bluetooth_ac6966b_frame_fmt_parse2buf(hudi_bluetooth_ac6966b_frame_t *frame, char *buf)
{
    *buf++ = frame->frame_head >> 8;
    *buf++ = frame->frame_head & 0x00ff;
    *buf++ = frame->frame_len & 0x00ff;
    *buf++ = frame->frame_len >> 8;
    *buf++ = frame->frame_id;
    *buf++ = frame->cmd_id;
    *buf++ = frame->cmd_len;
    memcpy(buf, frame->cmd_value, frame->cmd_len);
    buf += frame->cmd_len;
    *buf++ = frame->checksum & 0x00ff;
    *buf = frame->checksum >> 8;

    return 0;
}

static int _hudi_bluetooth_ac6966b_proto_write(hudi_handle handle, hudi_bluetooth_ac6966b_cmd_id_e proto_cmd, char *cmd_value)
{
    char buf[1024] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_ac6966b_frame_t frame = {0};

    switch (proto_cmd)
    {
        case CMD_SET_BT_POWER_ON:
            frame.cmd_len = 0;
            break;
        case CMD_SET_INQUIRY_START:
            frame.cmd_len = 0;
            break;
        case CMD_SET_CONNECT:
            frame.cmd_len = 0x06;
            break;
        case CMD_SET_BT_POWER_OFF:
            module->status = HUDI_BLUETOOTH_STATUS_NONE;
            break;
        case CMD_SET_AUDIO_CHANNEL_INPUT_SELECT:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_BT_CTRL_CMD:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_BT_MUSIC_VOL_VALUE:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_BT_POWER_ON_TO_RX:
            module->mode = HUDI_BLUETOOTH_MODE_SLAVE;
            break;
        case CMD_SET_BT_POWER_ON_TO_TX:
            module->mode = HUDI_BLUETOOTH_MODE_MASTER;
            break;
        case CMD_SET_BT_LOCAL_NAME:
            frame.cmd_len = strlen(cmd_value) + 1;
            break;
        case CMD_SET_BT_SPEAKER_ONOFF:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_BT_GPIO_OUT:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_MUTE_MODE:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_CVBS_MODE:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_BT_OUTPUT_LEVELS:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_LCD_OPEN_CLOSE_STATUS:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_PWM_BACKLIGHT_FREQ:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_LED_RED_GREEN_STATUS:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_MUTE_MODE_ONOFF_STATUS:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_PWM_BACKLIGHT_DUTY:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_PWM_FAN_FREQ:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_PWM_FAN_DUTY:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_DAC_OUTPUT_STATUS:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_MOTOR_LIMIT_FLAG_STATUS:
            frame.cmd_len = 0x01;
            break;
        case CMD_SET_MOTOR_LIMIT_CHECK_TYPE_STATUS:
            frame.cmd_len = 0x01;
            break;
        default:
            break;
    }

    frame.frame_head = 0xac69;
    frame.frame_len = 9 + frame.cmd_len;
    frame.frame_id = 0x00;
    memcpy(frame.cmd_value, cmd_value, frame.cmd_len);
    frame.cmd_id = proto_cmd;
    _hudi_bluetooth_ac6966b_checksum_calc(&frame);

    _hudi_bluetooth_ac6966b_frame_fmt_parse2buf(&frame, buf);
    return hudi_bluetooth_write(handle, buf, frame.frame_len);
}

static void _hudi_bluetooth_ac6966b_extio_preproc(hudi_handle handle, hudi_bluetooth_ac6966b_frame_t *frame)
{
    int status = 0;
    int pinpad = frame->cmd_value[0];
    int value = frame->cmd_value[1];
    if (pinpad == m_ac6966b_dts_res.pinpad_lineout_det)
    {
        hudi_bluetooth_status_get(handle, &status);
        if (status == HUDI_BLUETOOTH_STATUS_CONNECTED)
            return;

        int mute_prop = 1;
        if (!value) {
            hudi_bluetooth_extio_output(handle, m_ac6966b_dts_res.mute_gpios, mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout insert. LoudSpeaker mute\n");
        } else {
            hudi_bluetooth_extio_output(handle, m_ac6966b_dts_res.mute_gpios, !mute_prop);
            hudi_log(HUDI_LL_NOTICE, "Lineout pull out. LoudSpeaker unmute\n");
        }
    }
}

static int hudi_bluetooth_ac6966b_mute_set(hudi_handle handle, int mute)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)mute;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_MUTE_MODE, send_buf);
    return ret;
}

static int _hudi_bluetooth_ac6966b_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int temp_value = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ac6966b_frame_t frame = {0};
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_device_t *connected_data = &module->connected_res;
    hudi_bluetooth_device_t *inquiry_data = &module->inquiry_res;
    hudi_bluetooth_extio_input_t *input_pinset = &module->input_pinset;

    if (!inst || !inst->notifier)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth instance error\n");
        return ret;
    }

    ret = _hudi_bluetooth_ac6966b_proto_framecheck(buf, len);
    if (ret != 0)
    {
        return ret;
    }

    ret = _hudi_bluetooth_ac6966b_frame_fmt_package(buf, len, &frame);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "Frame format package error\n");
        return ret;
    }
    _hudi_bluetooth_sem_init();

    switch (frame.cmd_id)
    {
        case CMD_REPORT_CONNECT_STATUS:
            if (frame.cmd_value[0] == DEVICE_STATUS_CONNECTED)
            {
                module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED, NULL, user_data);
            }
            else
            {
                module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED, NULL, user_data);
            }
            break;
        case CMD_REPORT_CONNECT_RESULTS:
            memset(connected_data, 0, sizeof(hudi_bluetooth_device_t));
            memcpy(connected_data->mac, frame.cmd_value, BLUETOOTH_MAC_LEN);
            if (frame.cmd_len - BLUETOOTH_MAC_LEN < BLUETOOTH_NAME_LEN)
            {
                memcpy(connected_data->name, &frame.cmd_value[BLUETOOTH_MAC_LEN], frame.cmd_len - BLUETOOTH_MAC_LEN);
            }
            else
            {
                memcpy(connected_data->name, &frame.cmd_value[BLUETOOTH_MAC_LEN], BLUETOOTH_NAME_LEN);
                connected_data->name[BLUETOOTH_NAME_LEN - 1] = 0;
                hudi_log(HUDI_LL_WARNING, "Bluetooth device name too long \n");
            }

            if (module->mode == HUDI_BLUETOOTH_MODE_SLAVE)
            {
            }
            else
            {
                temp_value = 1;
                hudi_bluetooth_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_MUTE);
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED, NULL, user_data);
                module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_RES, (void *)connected_data, user_data);
            }
            break;
        case CMD_REPORT_INQUIRY_RESULTS:
            if (module->mode == HUDI_BLUETOOTH_MODE_MASTER)
            {
                memset(inquiry_data, 0, sizeof(hudi_bluetooth_device_t));
                int name_cnt = frame.cmd_len - BLUETOOTH_MAC_LEN - 1;
                memcpy(inquiry_data->mac, frame.cmd_value, BLUETOOTH_MAC_LEN);
                if (name_cnt < BLUETOOTH_NAME_LEN)
                {
                    memcpy(inquiry_data->name, &frame.cmd_value[BLUETOOTH_MAC_LEN + 1], name_cnt);
                }
                else
                {
                    memcpy(inquiry_data->name, &frame.cmd_value[BLUETOOTH_MAC_LEN + 1], BLUETOOTH_NAME_LEN);
                    inquiry_data->name[BLUETOOTH_NAME_LEN - 1] = 0;
                    hudi_log(HUDI_LL_WARNING, "Bluetooth device name too long \n");
                }

                module->status = HUDI_BLUETOOTH_STATUS_INQUIRY;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_INQUIRY_RES, (void *)inquiry_data, user_data);
            }
            break;
        case CMD_REPORT_DISCONNECT_RESULTS:
            if (module->mode == HUDI_BLUETOOTH_MODE_MASTER)
            {
                hudi_bluetooth_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_UNMUTE);
                module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DISCONNECT_RES, NULL, user_data);
            }
            break;
        case CMD_REPORT_INQUIRY_COMPLETE:
            if (module->mode == HUDI_BLUETOOTH_MODE_MASTER)
            {
                module->status = HUDI_BLUETOOTH_STATUS_INQUIRY_COMPLETE;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_INQUIRY_COMPLETE, NULL, user_data);
            }
            break;
            /*
        case CMD_REPORT_BT_GPI_STAT:
            memset(input_pinset, 0, sizeof(hudi_bluetooth_extio_input_t));
            memcpy(&input_pinset->pinpad, frame.cmd_value, 1);
            memcpy(&input_pinset->value, frame.cmd_value + 1, 1);
            _hudi_bluetooth_ac6966b_extio_preproc(handle, &frame);
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_GPI_STATUS, (void *)input_pinset, user_data);
            break;
            */
        case CMD_REPORT_BT_CONNECT_STATE:
            if (frame.cmd_value[0] == 1)
            {
                module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED, NULL, user_data);
            }
            else
            {
                module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED, NULL, user_data);
            }
            break;
        case CMD_REPORT_BT_RECIVER_STATUS:
            if (frame.cmd_value[0] == 1)
            {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_A2DP_PLAYING_STATUS, (void *)HUDI_BLUETOOTH_A2DP_PLAYING, user_data);
            }
            else
            {
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_A2DP_PLAYING_STATUS, (void *)HUDI_BLUETOOTH_A2DP_PAUSED, user_data);
            }
            break;
        case CMD_REPORT_TYPEC_INPUT_STATUS:
            {
                hudi_bluetooth_typec_status_e typec_status = frame.cmd_value[0];
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_TYPEC_STATUS, (void *)(unsigned long)typec_status, user_data);
            }
            break;
        case CMD_REPORT_PWM_FAN_INPUT_STATUS:
            {
                hudi_bluetooth_pwmfan_status_e fan_status = frame.cmd_value[0];
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_PWMFAN_STATUS, (void *)(unsigned long)fan_status, user_data);
            }
            break;
        case CMD_REPORT_MOTOR_CURRENT_LIMIT_STATUS:
            {
                int motor_limit = frame.cmd_value[0];
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_MOTOR_CURRENT_LIMIT, (void *)(unsigned long)motor_limit, user_data);
            }
            break;
        case CMD_SET_BT_CMD_ACK:
            break;
        case CMD_REPORT_BT_LOCAL_NAME:
            memset(module->device_name, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->device_name, frame.cmd_value, frame.cmd_len);
            _hudi_bluetooth_sem_post();
            break;
        case CMD_REPORT_BT_VERSION:
            memset(module->firmware_ver, 0, 32);
            memcpy(module->firmware_ver, frame.cmd_value, frame.cmd_len);
            _hudi_bluetooth_sem_post();
            break;
        case CMD_REPORT_BT_LOCAL_MAC_ADDR:
            //memcpy(module->local_mac, frame.cmd_value, 6);
            printf("BT loacal mac: 0x%2x 0x%2x 0x%2x 0x%2x 0x%2x 0x%2x!\n", 
            frame.cmd_value[0], frame.cmd_value[1], frame.cmd_value[2], \
            frame.cmd_value[3], frame.cmd_value[4], frame.cmd_value[5]);
			
        default :
            break;
    }

    return ret;
}

static int hudi_bluetooth_ac6966b_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
{
    unsigned short frame_head = 0;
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
            return -1;
        }

        p_offset = buf;
        frame_head = *p_offset & 0x00ff;
        p_offset++;

        frame_head <<= 8;
        frame_head |= *p_offset & 0x00ff;
        p_offset++;
        frame_len = *p_offset;
        p_offset++;
        frame_len |= (*p_offset << 8);
        p_offset++;

        ret = _hudi_bluetooth_ac6966b_frame_parse(handle, buf, buf_len);
        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ac6966b_proto_resync(buf, buf_len);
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
           if(offset > 0)
            {
                *parsed_count = offset;
            }
            else if (offset <= 0)
            {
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

static int hudi_bluetooth_ac6966b_rf_on(hudi_handle handle)
{
    int ret = -1;
    uint8_t value = 1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_SPEAKER_ONOFF, (char *) &value);
    usleep(50000);
    _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_INQUIRY_START, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_rf_off(hudi_handle handle)
{
    int ret = -1;
    uint8_t value = 0;
    _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_DISCONNECT, NULL);
    usleep(200000);
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_SPEAKER_ONOFF, (char *) &value);
    return ret;
}

static int hudi_bluetooth_ac6966b_scan_async(hudi_handle handle)
{
    int ret = -1;
    uint8_t value = 1;
    _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_SPEAKER_ONOFF, (char *) &value);
    usleep(50000);
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_INQUIRY_START, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_scan_abort(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_INQUIRY_STOP, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_connect(hudi_handle handle, char *device_mac)
{
    int ret = -1;
    uint8_t value = 1;
    _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_SPEAKER_ONOFF, (char *) &value);
    usleep(200000);
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_CONNECT, device_mac);
    return ret;
}

static int hudi_bluetooth_ac6966b_disconnect(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_DISCONNECT, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_volume_set(hudi_handle handle, int vol)
{
    int ret = -1;
    uint8_t value = (uint8_t)vol;
    char send_buf[1] = {0};
    //value = value / 3 >= BLUETOOTH_MAX_VOLUME_RANGE ? BLUETOOTH_MAX_VOLUME_RANGE : value / 3;
    send_buf[0] = value;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_MUSIC_VOL_VALUE, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_volume_get(hudi_handle handle, int *vol)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    *vol = inst->module->audio_volume;
    return 0;
}

static int hudi_bluetooth_ac6966b_audio_input_ch_set(hudi_handle handle, hudi_bluetooth_audio_ch_e  ch)
{
    int ret = -1;
    uint8_t value = 0;
    value = ch == HUDI_BLUETOOTH_AUDIO_CH_LINEIN ? 0 : 1 ;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_AUDIO_CHANNEL_INPUT_SELECT, (char *) &value);
    return ret;
}

static int hudi_bluetooth_ac6966b_audio_input_ch_get(hudi_handle handle, hudi_bluetooth_audio_ch_e   *ch)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    *ch = inst->module->audio_input_ch;
    return 0;
}

static int hudi_bluetooth_ac6966b_audio_output_ctrl(hudi_handle handle, hudi_bluetooth_audio_ctrl_e ctrl)
{
    int ret = -1;
    uint8_t value = 0;
    value = (uint8_t)ctrl;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_CTRL_CMD, (char *) &value);
    return ret ;
}

static int hudi_bluetooth_ac6966b_mode_switch(hudi_handle handle, hudi_bluetooth_mode_e mode)
{
    int ret = -1;
    uint8_t value = 1;
    uint8_t mute = 0;
    if (mode == HUDI_BLUETOOTH_MODE_MASTER)
    {
        _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_POWER_ON, NULL);
        usleep(50000);
        _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_MUTE_MODE, (char *) &mute);
        usleep(50000);
        ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_POWER_ON_TO_TX, NULL);
    }
    else if (mode == HUDI_BLUETOOTH_MODE_SLAVE)
    {
        ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_POWER_ON_TO_RX, NULL);
    }
    return ret;
}

static int hudi_bluetooth_ac6966b_mode_get(hudi_handle handle, hudi_bluetooth_mode_e *mode)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    *mode = inst->module->mode;
    return 0;
}

static int hudi_bluetooth_ac6966b_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    *sta = inst->module->status;
    return 0;
}

static int hudi_bluetooth_ac6966b_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    char soundbox_name[BLUETOOTH_LOCAL_NAME_LEN] = {0};
    if (name == NULL)
    {
        return ret;
    }
    memcpy(soundbox_name, name, strlen(name));
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_LOCAL_NAME, soundbox_name);
    return ret ;
}

static int hudi_bluetooth_ac6966b_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_BT_LOCAL_NAME, NULL);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966B protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(200);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966B protocal cmd response timeout \n");
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    return ret;
}

static int hudi_bluetooth_ac6966b_firmware_ver_get(hudi_handle handle, char *version)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_BT_VERSION, NULL);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966B protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(200);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966B protocal cmd response timeout \n");
        return ret;
    }

    memcpy(version, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    return ret;
}


static int hudi_bluetooth_ac6966b_local_mac_get(hudi_handle handle, char *mac)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_BT_LOCAL_MAC_ADDR, NULL);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6966B protocal write error\n");
        return ret;
    }

//    memcpy(mac, inst->module->local_mac, 6);
    return ret;
}

static int hudi_bluetooth_ac6966b_extio_input(hudi_handle handle, int pinpad, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_extio_input_t *input_gpio = &inst->module->input_pinset;
    if (pinpad == input_gpio->pinpad)
    {
        *value = input_gpio->value;
        ret = 0;
    }

    return ret;
}

static int hudi_bluetooth_ac6966b_extio_output(hudi_handle handle, int pinpad, int value)
{
    int ret = -1;
    char write_buf[2] = {0};
    write_buf[0] = (char)pinpad;
    write_buf[1] = (char)value;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_GPIO_OUT, write_buf);

    return ret;
}

static int hudi_bluetooth_ac6966b_power_on(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_POWER_ON, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_power_off(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_POWER_OFF, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_output_levels_set(hudi_handle handle, int level)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)level;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_OUTPUT_LEVELS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_lcd_status_set(hudi_handle handle, int status)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)status;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_LCD_OPEN_CLOSE_STATUS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_pwm_backlight_freq_set(hudi_handle handle, int freq)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)freq;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_PWM_BACKLIGHT_FREQ, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_pwm_backlight_duty_set(hudi_handle handle, int duty)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)duty;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_PWM_BACKLIGHT_DUTY, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_pwm_fan_freq_set(hudi_handle handle, int freq)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)freq;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_PWM_FAN_FREQ, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_pwm_fan_duty_set(hudi_handle handle, int duty)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)duty;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_PWM_FAN_DUTY, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_typec_status_get(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_TYPEC_INPUT_STATUS, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_dac_output_set(hudi_handle handle, int status)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)status;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_DAC_OUTPUT_STATUS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_motor_limit_flag_set(hudi_handle handle, int status)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)status;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_MOTOR_LIMIT_FLAG_STATUS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_motor_limit_check_type_set(hudi_handle handle, int type)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)type;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_MOTOR_LIMIT_CHECK_TYPE_STATUS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_pwmfan_status_get(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_PWM_FAN_INPUT_STATUS, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_motor_current_limit_get(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_MOTOR_CURRENT_LIMIT_STATUS, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_led_status_set(hudi_handle handle, int status)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)status;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_LED_RED_GREEN_STATUS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_mute_onoff_status_set(hudi_handle handle, int status)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)status;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_MUTE_MODE_ONOFF_STATUS, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_connect_state_get(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_BT_CONNECT_STATE, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_receiver_status_get(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_GET_BT_RECIVER_STATUS, NULL);
    return ret;
}

static int hudi_bluetooth_ac6966b_receiver_playstatus_set(hudi_handle handle, int status)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)status;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_BT_CTRL_CMD, send_buf);
    return ret;
}

static int hudi_bluetooth_ac6966b_cvbs_mode_set(hudi_handle handle, int mode)
{
    int ret = -1;
    char send_buf[1] = {0};
    send_buf[0] = (char)mode;
    ret = _hudi_bluetooth_ac6966b_proto_write(handle, CMD_SET_CVBS_MODE, send_buf);
    return ret;
}

static int _hudi_bluetooth_ac6966b_configure(hudi_handle handle)
{
    ac6966b_dts_resource_t *node_attr = NULL;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;

    _hudi_bluetooth_ac6966b_dts_parse(handle);
    node_attr = (ac6966b_dts_resource_t *)inst->dts_res.priv;

    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);

    //hudi_bluetooth_ac6966b_extio_output(handle, node_attr->wifien_gpios, node_attr->wifien_gpios_value);
    //hudi_bluetooth_ac6966b_extio_output(handle, node_attr->mute_gpios, node_attr->mute_gpios_value);

    hudi_bluetooth_ac6966b_audio_input_ch_set(handle, HUDI_BLUETOOTH_AUDIO_CH_SPDIF);
    hudi_bluetooth_ac6966b_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_UNMUTE);

    return 0;
}

hudi_bluetooth_module_st m_ac6966b_module_inst =
{
    .device_id = "AC6966B",
    .baudrate = 115200,
    .proto_parse = hudi_bluetooth_ac6966b_proto_parse,
    .rf_on = hudi_bluetooth_ac6966b_rf_on,
    .rf_off = hudi_bluetooth_ac6966b_rf_off,
    .scan_async = hudi_bluetooth_ac6966b_scan_async,
    .scan_abort = hudi_bluetooth_ac6966b_scan_abort,
    .connect = hudi_bluetooth_ac6966b_connect,
    .disconnect = hudi_bluetooth_ac6966b_disconnect,
    .volume_set = hudi_bluetooth_ac6966b_volume_set,
    .volume_get = hudi_bluetooth_ac6966b_volume_get,
    .audio_input_ch_set = hudi_bluetooth_ac6966b_audio_input_ch_set,
    .audio_input_ch_get = hudi_bluetooth_ac6966b_audio_input_ch_get,
    //.audio_output_ctrl = hudi_bluetooth_ac6966b_audio_output_ctrl,
    .mode_switch = hudi_bluetooth_ac6966b_mode_switch,
    .mode_get = hudi_bluetooth_ac6966b_mode_get,
    .status_get = hudi_bluetooth_ac6966b_status_get,
    .extio_input = hudi_bluetooth_ac6966b_extio_input,
    //.extio_output = hudi_bluetooth_ac6966b_extio_output,
    .localname_set = hudi_bluetooth_ac6966b_localname_set,
    .localname_get = hudi_bluetooth_ac6966b_localname_get,
    .firmware_ver_get = hudi_bluetooth_ac6966b_firmware_ver_get,
    .mac_addr_get = hudi_bluetooth_ac6966b_local_mac_get,
    .mute_set = hudi_bluetooth_ac6966b_mute_set,
    .power_on = hudi_bluetooth_ac6966b_power_on,
    .power_off = hudi_bluetooth_ac6966b_power_off,
};

int hudi_bluetooth_ac6966b_attach(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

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

    hudi_bluetooth_module_register(inst, &m_ac6966b_module_inst);
    _hudi_bluetooth_ac6966b_configure(inst);
    return 0;
}
