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



#define AC695_FRAME_CMD_BUFFER_SIZE           1024
#define AC695_MIN_FRMAE_SIZE                  10
#define AC695_PROTOCOL_FRAME_SIZE             (AC695_FRAME_CMD_BUFFER_SIZE + AC695_MIN_FRMAE_SIZE)
#define AC695_PROTOCOL_ACK_TIMEOUT            200         /*unit : ms*/



typedef enum
{
    CMD_ACK_OK = 0x00,
    CMD_ACK_ERROR = 0x01,
    CMD_SET_BT_RF_ON = 0x02,
    CMD_SET_BT_RF_OFF = 0x03,
    CMD_GET_BT_VERSION = 0xa4,
    CMD_REPORT_BT_VERSION = 0xa5,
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
    CMD_SET_DEVICE_RECONNECT = 0xd5,
    CMD_SET_DEVICE_DELETE = 0xce,
    CMD_REPORT_SPP_DISCONNECT = 0xcf,
    CMD_GET_DEVICE_STATUS = 0xd0,
    CMD_REPORT_DEVICE_STATUS = 0xd1,
    CMD_SET_BT_DAC = 0xd2,
} hudi_bluetooth_ac695_cmd_id_e;


typedef struct
{
    unsigned short  frame_head;
    unsigned short  frame_len;
    unsigned char   frame_id;
    unsigned char   cmd_id;
    unsigned short  cmd_len;
    unsigned char   cmd_value[AC695_FRAME_CMD_BUFFER_SIZE];
    unsigned short  checksum;
} hudi_bluetooth_ac695_frame_t;

static void _hudi_bluetooth_ac695_checksum_calc(hudi_bluetooth_ac695_frame_t *frame)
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

    for (int i = 0; i < frame->cmd_len; i++)
    {
        sum += frame->cmd_value[i];
    }
    frame->checksum = sum;
}

static int _hudi_bluetooth_ac695_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ac695_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ac695_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < AC695_MIN_FRMAE_SIZE)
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

    if (frame.frame_len < AC695_MIN_FRMAE_SIZE || frame.frame_len > AC695_PROTOCOL_FRAME_SIZE)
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

    if (frame.cmd_len > frame.frame_len - AC695_MIN_FRMAE_SIZE ||
        frame.cmd_len > sizeof(frame.cmd_value))
    {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }
    memcpy(frame.cmd_value, offset, frame.cmd_len);
    offset += frame.cmd_len;
    _hudi_bluetooth_ac695_checksum_calc(&frame);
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

static int _hudi_bluetooth_ac695_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ac695_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ac695_frame_fmt_package(char *buf, int len, hudi_bluetooth_ac695_frame_t *frame)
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
    _hudi_bluetooth_ac695_checksum_calc(frame);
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

static int _hudi_bluetooth_ac695_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int name_len = 0;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ac695_frame_t frame = {0};
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_spp_packet_t spp_packet = {0};

#if 0
    printf("rx_buf: ");
    for (int i = 0; i < len; i++)
    {
        printf("%2x ", (uint8_t)buf[i]);
    }
    printf("\n");
#endif

    ret = _hudi_bluetooth_ac695_proto_framecheck(buf, len);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Protocal frame check error\n");
        return ret;
    }

    ret = _hudi_bluetooth_ac695_frame_fmt_package(buf, len, &frame);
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
        case CMD_REPORT_SPP_CONNECT:
            spp_packet.data = frame.cmd_value;
            spp_packet.len = frame.cmd_len;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_CONNECTED, (void *)&spp_packet, user_data);
            break;
        case CMD_REPORT_BT_LOCAL_NAME:
            memset(module->device_name, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->device_name, frame.cmd_value, frame.cmd_len);
            break;
        case CMD_REPORT_BT_MAC_ADDR:
            memset(module->mac_addr, 0, 6);
            memcpy(module->mac_addr, frame.cmd_value, frame.cmd_len);
            break;
        case CMD_REPORT_SPP_RX_DATA:
            spp_packet.data = frame.cmd_value;
            spp_packet.len = frame.cmd_len;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_SPP_RX_PACKET, (void *)&spp_packet, user_data);
            break;
        case CMD_REPORT_HOST_NAME:
            memset(module->host_name, 0, sizeof(module->device_name));
            name_len = frame.cmd_len > 32 ? 32 : frame.cmd_len;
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
static int hudi_bluetooth_ac695_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
{
    unsigned short frame_head = 0;
    unsigned short temp = 0;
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

        ret = _hudi_bluetooth_ac695_frame_parse(handle, buf, buf_len);
        /* ret < 0  frame parse error, parsed n byte or parsed n frame and last n byte */
        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ac695_proto_resync(buf, buf_len);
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
 * not protocal frame member */
static int _hudi_bluetooth_ac695_frame_fmt_parse2buf(hudi_bluetooth_ac695_frame_t *frame, char *buf)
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


static int _hudi_bluetooth_ac695_proto_write(hudi_handle handle, hudi_bluetooth_ac695_cmd_id_e proto_cmd, char *cmd_value, int cmd_len)
{
    char buf[AC695_PROTOCOL_FRAME_SIZE] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_ac695_frame_t frame = {0};

    frame.frame_head = 0xac69;
    frame.cmd_len = cmd_len;
    frame.frame_len = 10 + frame.cmd_len;
    frame.frame_id = 0x00;
    if (cmd_value)
    {
        memcpy(frame.cmd_value, cmd_value, frame.cmd_len);
    }
    frame.cmd_id = proto_cmd;
    _hudi_bluetooth_ac695_checksum_calc(&frame);

    _hudi_bluetooth_ac695_frame_fmt_parse2buf(&frame, buf);

#if 0
    printf("tx_buf:");
    for (int i = 0; i < frame.frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
    return hudi_bluetooth_write(handle, (uint8_t *)buf, frame.frame_len);

}



static int hudi_bluetooth_ac695_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    //blue_handle = (hudi_bluetooth_instance_t *)handle;

    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_BT_RF_ON, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac695_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_BT_RF_OFF, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

#if 1
static int hudi_bluetooth_ac695_firmware_ver_get(hudi_handle handle, char *fw)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_GET_BT_VERSION, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    memcpy(fw, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac695_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_GET_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    *sta = inst->module->status;
    ret = inst->module->ret_code;
    return ret;
}



#endif



static int hudi_bluetooth_ac695_spp_write(hudi_handle handle, char *data, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_SPP_TX_DATA, data, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

#if 0
    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }
    ret = inst->module->ret_code;
#endif

    return ret;
}

static int hudi_bluetooth_ac695_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_BT_LOCAL_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac695_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_GET_BT_LOCAL_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}


static int hudi_bluetooth_ac695_mac_addr_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_GET_BT_MAC_ADDR, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    memcpy(addr, inst->module->mac_addr, sizeof(inst->module->mac_addr));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac695_host_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_GET_HOST_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    memcpy(name, inst->module->host_name, sizeof(inst->module->host_name));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac695_host_mac_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_GET_HOST_MAC, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    memcpy(addr, inst->module->host_mac, sizeof(inst->module->host_mac));
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac695_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_DEVICE_DISCONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac695_reconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_DEVICE_RECONNECT, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_ac695_ignore(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac695_proto_write(handle, CMD_SET_DEVICE_DELETE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(AC695_PROTOCOL_ACK_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC695 protocol cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;

}

static void *_hudi_bluetooth_ac695_status_check_task(void *param)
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
    pthread_create(&id, &attr,_hudi_bluetooth_ac695_status_check_task, (void*)handle);
    pthread_attr_destroy(&attr);
}


hudi_bluetooth_module_st m_ac695_module_inst =
{
    .device_id = "AC695",
    .baudrate = 115200,
    .proto_parse = hudi_bluetooth_ac695_proto_parse,
    .rf_on = hudi_bluetooth_ac695_rf_on,
    .rf_off = hudi_bluetooth_ac695_rf_off,
    .firmware_ver_get = hudi_bluetooth_ac695_firmware_ver_get,
    .spp_write = hudi_bluetooth_ac695_spp_write,
    .localname_set = hudi_bluetooth_ac695_localname_set,
    .localname_get = hudi_bluetooth_ac695_localname_get,
    .mac_addr_get = hudi_bluetooth_ac695_mac_addr_get,
    .host_name_get = hudi_bluetooth_ac695_host_name_get,
    .host_mac_get = hudi_bluetooth_ac695_host_mac_get,
    .reconnect = hudi_bluetooth_ac695_reconnect,
    .disconnect = hudi_bluetooth_ac695_disconnect,
    .ignore = hudi_bluetooth_ac695_ignore,
    .status_get = hudi_bluetooth_ac695_status_get,
};

int hudi_bluetooth_ac695_attach(hudi_handle handle)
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

    hudi_bluetooth_module_register(handle, &m_ac695_module_inst);
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);
    _hudi_bluetooth_status_check(handle);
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

static void _hudi_bluetooth_ac695_checksum_get(bluetooth_frame *frame)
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

static int _hudi_bluetooth_ac695_frame_fmt_parse(bluetooth_frame *frame, char *buf)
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

static int _hudi_bluetooth_ac695_gain_set(hudi_handle handle, hudi_bluetooth_ac695_cmd_id_e proto_cmd, int cmd_value, int cmd_len)
{
    char buf[AC695_PROTOCOL_FRAME_SIZE] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    bluetooth_frame frame = {0};

    frame.frame_head = 0xac69;
    frame.cmd_len = cmd_len;
    frame.frame_len = 10 + frame.cmd_len;
    frame.frame_id = 0x00;
    frame.cmd_value= cmd_value;

    frame.cmd_id = proto_cmd;
    printf("_hudi_bluetooth_ac695_gain_set: %x, %x\n", frame.cmd_id, frame.cmd_value);
    _hudi_bluetooth_ac695_checksum_get(&frame);

    _hudi_bluetooth_ac695_frame_fmt_parse(&frame, buf);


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
    _hudi_bluetooth_ac695_gain_set(blue_handle, CMD_SET_BT_DAC, gain, 1);

    return 0;
}

CONSOLE_CMD(blue_gain, "NULL", blue_gain, CONSOLE_CMD_MODE_SELF, "blue_gain 0/10/20/30")
#endif
