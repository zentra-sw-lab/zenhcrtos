/**
* @file
* @brief                hudi bluetooth interface
* @par Copyright(c):    Hichip Semiconductor (c) 2026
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
#include <errno.h>
#include <stdarg.h>

#ifdef HC_RTOS
#include <kernel/io.h>
#include <kernel/types.h>
#include <kernel/vfs.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/event_groups.h>
#include <kernel/lib/console.h>
#include <kernel/elog.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/module.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/completion.h>
#include <kernel/delay.h>
#endif
#include <hcuapi/sci.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_bluetooth.h>
#include "hudi_bluetooth_inter.h"

typedef enum
{
    CMD_SET_BT_CMD_ACK = 0x00,
    CMD_SET_BT_POWER_ON = 0x02,
    CMD_SET_BT_POWER_OFF = 0x03,
    CMD_SET_INQUIRY_START = 0x06,
    CMD_SET_INQUIRY_STOP = 0x07,
    CMD_SET_CONNECT = 0x08,
    //CMD_GET_CONNECT_INFO = 0x08,
    CMD_SET_DISCONNECT = 0x09,
    CMD_SET_VOLUME_LEVEL = 0x0e,   //CMD_SET_BT_MUSIC_VOL_VALUE
    //CMD_SET_POWER_ON_TO_TX_NOT_ACTION = 0x10,
    CMD_SET_AUDIO_CHANNEL_INPUT_SELECT = 0x11,                      
    CMD_SET_DELETE_LAST_DEVICE = 0x20,  //unsupport
    CMD_SET_DELETE_ALL_DEVICE = 0x21,
    CMD_CLEAR_MAC_ADDR = 0x22,         //unsupport
    CMD_SET_MEMORY_CONNECTION = 0x23, //unsupport
    CMD_SET_SUPPORT_IRC_BLE = 0x24,   //unsupport
    CMD_SWITCH_VOICE_PROMPT = 0x25,  //unsupport
    CMD_SET_BT_POWER_ON_TO_RX = 0x40,
    CMD_SET_BT_POWER_ON_TO_TX = 0x41,
    CMD_GET_BT_CONNECT_STATE = 0x44,
    CMD_SET_BT_CTRL_CMD = 0x4a,
    //CMD_SET_BT_TONE_VOL_VALUE = 0x4f,
    CMD_SET_TONE_VOL_VALUE = 0x4f,
    CMD_SET_BT_LOCAL_NAME = 0xa1,
    CMD_GET_BT_LOCAL_NAME = 0xa2,
    CMD_GET_BT_VERSION = 0xa4,

    CMD_REPORT_CONNECT_RESULTS = 0x04,
    CMD_REPORT_DISCONNECT_RESULTS = 0x05,
    CMD_REPORT_CONNECT_STATUS = 0x45,
    CMD_REPORT_INQUIRY_COMPLETE = 0x0b,
    CMD_REPORT_INQUIRY_RESULTS = 0x0c,
    CMD_REPORT_BT_RX_OR_TX_MODE = 0x43,
    CMD_REPORT_BT_MUSIC_VOL_RESULTS = 0x4c,
    CMD_REPORT_BT_LOCAL_NAME = 0xa3,
    CMD_REPORT_BT_VERSION = 0xa5,
} hudi_bluetooth_ac6956fgx_cmd_id_e;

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
} hudi_bluetooth_ac6956fgx_frame_t;

static void _hudi_bluetooth_ac6956fgx_checksum_calc(hudi_bluetooth_ac6956fgx_frame_t *frame)
{
    unsigned short sum = 0;
    if (frame == NULL) return;
    
    sum += (frame->frame_head & 0x00ff);
    sum += (frame->frame_head >> 8);
    sum += (frame->frame_len & 0x00ff);
    sum += (frame->frame_len >> 8);
    sum += frame->frame_id;
    sum += frame->cmd_id;
    sum += frame->cmd_len;
    
    for (int i = 0; i < frame->cmd_len; i++)
        sum += frame->cmd_value[i];
        
    frame->checksum = sum;
}

static int _hudi_bluetooth_ac6956fgx_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ac6956fgx_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ac6956fgx_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < 9)  /* mini frame len */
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
    
    _hudi_bluetooth_ac6956fgx_checksum_calc(&frame);
    
    temp = 0;
    temp1 = (*offset++) & 0x00ff;
    temp = (*offset++) & 0x00ff;
    temp <<= 8;
    temp += temp1;
    
    if (frame.checksum == temp)
        ret = HUDI_BLUETOOTH_FRAME_OK;
    else
        ret = HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR;
        
    return ret;
}

static int _hudi_bluetooth_ac6956fgx_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ac6956fgx_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ac6956fgx_frame_fmt_package(char *buf, int len, hudi_bluetooth_ac6956fgx_frame_t *frame)
{
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;
    
    if (frame == NULL || buf == NULL || len <= 0)
        return -1;
        
    frame->frame_head = *offset++;
    frame->frame_head <<= 8;
    frame->frame_head += (*offset++);
    
    if (frame->frame_head != 0xac69)
        return -1;

    frame->frame_len = *offset++;
    temp = *offset++;
    frame->frame_len |= (temp >> 8);
    
    frame->frame_id = *offset++;
    frame->cmd_id = *offset++;
    frame->cmd_len = *offset++;
    
    if (frame->cmd_len + 9 >= UART_RX_BUFFER_SIZE || frame->cmd_len >= PROTO_FRAME_CMD_SIZE)
        return -1;

    memcpy(frame->cmd_value, offset, frame->cmd_len);
    offset += frame->cmd_len;
    
    _hudi_bluetooth_ac6956fgx_checksum_calc(frame);
    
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

static int _hudi_bluetooth_ac6956fgx_frame_fmt_parse2buf(hudi_bluetooth_ac6956fgx_frame_t *frame, char *buf)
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

static int _hudi_bluetooth_ac6956fgx_proto_write(hudi_handle handle, hudi_bluetooth_ac6956fgx_cmd_id_e proto_cmd, char *cmd_value)
{
    char buf[1024] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_ac6956fgx_frame_t frame = {0};

    switch (proto_cmd)
    {
        case CMD_SET_BT_POWER_ON:
        case CMD_SET_INQUIRY_STOP:
        case CMD_SET_DISCONNECT:
        case CMD_GET_BT_CONNECT_STATE:
        case CMD_SET_DELETE_LAST_DEVICE:
        case CMD_SET_DELETE_ALL_DEVICE:
        case CMD_SET_INQUIRY_START:
            frame.cmd_len = 0;
            break;
            
        case CMD_SET_CONNECT:
        case CMD_CLEAR_MAC_ADDR:
            frame.cmd_len = 0x06;
            break;
            
        case CMD_SET_BT_POWER_OFF:
            frame.cmd_len = 0;
            module->status = HUDI_BLUETOOTH_STATUS_NONE;
            break;
            
        case CMD_SET_MEMORY_CONNECTION:
        case CMD_SET_AUDIO_CHANNEL_INPUT_SELECT:
        case CMD_SET_VOLUME_LEVEL:
        case CMD_SET_TONE_VOL_VALUE:
        case CMD_SET_BT_CTRL_CMD:
        case CMD_SET_SUPPORT_IRC_BLE:
        case CMD_SWITCH_VOICE_PROMPT:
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
        default:
            break;
    }

    frame.frame_head = 0xac69;
    frame.frame_len = 9 + frame.cmd_len;
    frame.frame_id = 0x00;
    memcpy(frame.cmd_value, cmd_value, frame.cmd_len);
    frame.cmd_id = proto_cmd;
    _hudi_bluetooth_ac6956fgx_checksum_calc(&frame);

    _hudi_bluetooth_ac6956fgx_frame_fmt_parse2buf(&frame, buf);
    
    #if 0
    printf("tx_buf:");
    for (int i = 0; i < frame.frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
    #endif
    return hudi_bluetooth_write(handle, buf, frame.frame_len);
}

static int _hudi_bluetooth_ac6956fgx_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int temp_value = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ac6956fgx_frame_t frame = {0};
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_device_t *connected_data = &module->connected_res;
    hudi_bluetooth_device_t *inquiry_data = &module->inquiry_res;

    if (!inst || !inst->notifier)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth instance error\n");
        return ret;
    }

    ret = _hudi_bluetooth_ac6956fgx_proto_framecheck(buf, len);
    if (ret != 0)
    {
        #if 0
        printf("check_buf:");
        for (int i = 0; i < len; i++)
            printf(" %02x", (uint8_t)buf[i]);
        printf("\n");
        hudi_log(HUDI_LL_ERROR, "Protocol frame check error\n");
        #endif
        return ret;
    }

    ret = _hudi_bluetooth_ac6956fgx_frame_fmt_package(buf, len, &frame);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "Frame format package error\n");
        return ret;
    }
    
    #if 0
    printf("rx_buf:");
    for (int i = 0; i < len && i < frame.frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
    #endif
  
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
                //inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_RES, (void *)connected_data, user_data);
            }
            else
            {
                temp_value = 1;
                /* Sound output proirity : btSoundBox > earphone > loudspeaker 
                 * default output : loudspeaker. when btSoundBox connect, mute 
                 * btMoudle DAC(earphone and loudspeaker) output */
                //hudi_bluetooth_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_MUTE);
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED, NULL, user_data);
                module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
                inst->notifier(handle, HUDI_BLUETOOTH_EVT_CONNECT_RES, (void *)connected_data, user_data);
            }
            break;

        case CMD_REPORT_INQUIRY_RESULTS:
            /* special logic pay attention */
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
                //hudi_bluetooth_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_UNMUTE);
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
        
        case CMD_REPORT_BT_LOCAL_NAME:
            memset(module->device_name, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->device_name, frame.cmd_value, frame.cmd_len);
            _hudi_bluetooth_sem_post();
            break;
        case CMD_REPORT_BT_VERSION:
            memset(module->firmware_ver, 0, 32);
            memcpy(module->firmware_ver, frame.cmd_value, frame.cmd_len);
            _hudi_bluetooth_sem_post();
        default:
            break;
    }

    return ret;
}

static int hudi_bluetooth_ac6956fgx_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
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

        ret = _hudi_bluetooth_ac6956fgx_frame_parse(handle, buf, buf_len);
        /* ret < 0  frame parse error, parsed n byte or parsed n frame and last n byte */
        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ac6956fgx_proto_resync(buf, buf_len);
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

static int hudi_bluetooth_ac6956fgx_rf_on(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_BT_POWER_ON, NULL);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_rf_off(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_BT_POWER_OFF, NULL);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_scan_async(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_INQUIRY_START, NULL);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_scan_abort(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_INQUIRY_STOP, NULL);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_connect(hudi_handle handle, char *device_mac)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_CONNECT, device_mac);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_disconnect(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_DISCONNECT, NULL);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_ignore(hudi_handle handle)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_DELETE_ALL_DEVICE, NULL);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    *sta = inst->module->status;
    return 0;
}

static int hudi_bluetooth_ac6956fgx_volume_level_set(hudi_handle handle, int vol)
{
    int ret = -1;
    char vol_value = (char)vol;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_VOLUME_LEVEL, &vol_value);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_paired_dev_clear(hudi_handle handle, char *device_mac)
{
    int ret = -1;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_CLEAR_MAC_ADDR, device_mac);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_prompt_tone_volume_set(hudi_handle handle, int vol)
{
    int ret = -1;
    char vol_value = (char)vol;
    
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_TONE_VOL_VALUE, &vol_value);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    char soundbox_name[BLUETOOTH_LOCAL_NAME_LEN] = {0};
    if (name == NULL)
    {
        return ret;
    }
    memcpy(soundbox_name, name, strlen(name));
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_BT_LOCAL_NAME, soundbox_name);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_GET_BT_LOCAL_NAME, NULL);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6956FGX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(200);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6956FGX protocal cmd response timeout \n");
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    return ret;
}

static int hudi_bluetooth_ac6956fgx_firmware_ver_get(hudi_handle handle, char *version)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle,  CMD_GET_BT_VERSION, NULL);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6956FGX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(200);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC6956FGX protocal cmd response timeout \n");
        return ret;
    }

    memcpy(version, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    return ret;

}

static int hudi_bluetooth_ac6956fgx_mode_switch(hudi_handle handle, hudi_bluetooth_mode_e mode)
{
    int ret = -1;
    if (mode == HUDI_BLUETOOTH_MODE_MASTER)
    {
        ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_BT_POWER_ON_TO_TX, NULL);
    }
    else if (mode == HUDI_BLUETOOTH_MODE_SLAVE)
    {   
        ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_BT_POWER_ON_TO_RX, NULL);
    }
    return ret;
}

static int hudi_bluetooth_ac6956fgx_memory_connection(hudi_handle handle, int conn)
{
    int ret = -1;
    char conn_value = (char)conn;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_MEMORY_CONNECTION, &conn_value);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_irc_ble_support(hudi_handle handle, int support)
{
    int ret = -1;
    char value = (char)support;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_SUPPORT_IRC_BLE, &value);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_voice_prompt_support(hudi_handle handle, int support)
{
    int ret = -1;
    char value = (char)support;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SWITCH_VOICE_PROMPT, &value);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_audio_input_ch_set(hudi_handle handle, hudi_bluetooth_audio_ch_e  ch)
{
    int ret = -1;
    uint8_t value = 0;
    value = ch == HUDI_BLUETOOTH_AUDIO_CH_LINEIN ? 0 : 1 ;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_AUDIO_CHANNEL_INPUT_SELECT, (char *) &value);
    return ret;
}

static int hudi_bluetooth_ac6956fgx_audio_output_ctrl(hudi_handle handle, hudi_bluetooth_audio_ctrl_e ctrl)
{
    int ret = -1;
    uint8_t value = 0;
    value = (uint8_t)ctrl;
    ret = _hudi_bluetooth_ac6956fgx_proto_write(handle, CMD_SET_BT_CTRL_CMD, (char *) &value);  
    return ret ;
}

static int _hudi_bluetooth_ac6956fgx_board_configure(hudi_handle handle)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);

    hudi_bluetooth_ac6956fgx_audio_input_ch_set(handle, HUDI_BLUETOOTH_AUDIO_CH_SPDIF);
    // /* bluetooth firmware will close audio output to avoid sonic boom
    //  * so open audio output when open this module */
    hudi_bluetooth_ac6956fgx_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_UNMUTE);
    return 0;
}

/* Module instance definition */
hudi_bluetooth_module_st m_ac6956fgx_module_inst =
{
    .device_id = "AC6956FGX",
    .baudrate = 9600,
    .proto_parse = hudi_bluetooth_ac6956fgx_proto_parse,
    .rf_on = hudi_bluetooth_ac6956fgx_rf_on,
    .rf_off = hudi_bluetooth_ac6956fgx_rf_off,
    .scan_async = hudi_bluetooth_ac6956fgx_scan_async,
    .scan_abort = hudi_bluetooth_ac6956fgx_scan_abort,
    .connect = hudi_bluetooth_ac6956fgx_connect,
    .disconnect = hudi_bluetooth_ac6956fgx_disconnect,
    .ignore = hudi_bluetooth_ac6956fgx_ignore,
    .localname_set = hudi_bluetooth_ac6956fgx_localname_set,
    .localname_get = hudi_bluetooth_ac6956fgx_localname_get,
    .status_get = hudi_bluetooth_ac6956fgx_status_get,
    .mode_switch = hudi_bluetooth_ac6956fgx_mode_switch,
    .audio_input_ch_set = hudi_bluetooth_ac6956fgx_audio_input_ch_set,
    .audio_output_ctrl = hudi_bluetooth_ac6956fgx_audio_output_ctrl,
    .firmware_ver_get = hudi_bluetooth_ac6956fgx_firmware_ver_get,
};

int hudi_bluetooth_ac6956fgx_attach(hudi_handle handle)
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

    hudi_bluetooth_module_register(inst, &m_ac6956fgx_module_inst);
    _hudi_bluetooth_ac6956fgx_board_configure(inst);
    
    return 0;
}
