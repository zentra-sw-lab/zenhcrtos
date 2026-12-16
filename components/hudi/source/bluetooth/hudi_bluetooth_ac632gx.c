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

#define HCCAST_HID_DESC_KBD_MOUSE       (1)
#define HCCAST_HID_DESC_GROUP           (2)

#define HIDALGO_LIBRARY "/usr/lib/libhidalgo.so"

typedef enum
{
    CMD_ACK_OK = 0x00,
    CMD_ACK_ERROR = 0x01,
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
    CMD_GET_HOST_NAME = 0xc6,
    CMD_REPORT_HOST_NAME = 0xc7,
} hudi_bluetooth_ac632gx_cmd_id_e;

typedef struct
{
    unsigned short  frame_head;
    unsigned short  frame_len;
    unsigned char   frame_id;
    unsigned char   cmd_id;
    unsigned short  cmd_len;
    unsigned char   cmd_value[512];
    unsigned short  checksum;
} hudi_bluetooth_ac632gx_frame_t;

typedef int (*hccast_api_hid_desc_get)(int type, char **data, int *len);
static hccast_api_hid_desc_get g_hid_desc_get = NULL;

#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
static int _hudi_bluetooth_hid_dts_resource_parse(hudi_bluetooth_instance_t *inst)
{
    int ret = -1;
    const char *status = NULL;
    const char *path = NULL;
    int np = fdt_node_probe_by_path("/hcrtos/bluetooth-hid");
    if (np < 0)
    {
        return ret;
    }
    fdt_get_property_string_index(np, "status", 0, &status);
    fdt_get_property_string_index(np, "devpath", 0, &path);
    strcpy(inst->dts_res.status, status);
    strcpy(inst->dts_res.dev_path, path);
    if (!strcmp(status, "okay"))
    {
        ret = HUDI_BLUETOOTH_FRAME_OK;
    }

    return ret;
}

int __attribute__((weak)) hccast_hid_desc_get(int type, char **data, int *len)
{
    printf("[weak] %s\n", __func__);
    return -1;
}

#else
#include <dlfcn.h>

static int _hudi_bluetooth_dts_string_get(const char *path, char *string, int size)
{
    int ret = -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        return ret;
    }
    ret = read(fd, string, size);
    close(fd);
    return ret;
}

static int _hudi_bluetooth_hid_dts_resource_parse(hudi_bluetooth_instance_t *inst)
{
    int ret = -1;
    _hudi_bluetooth_dts_string_get(BLUETOOTH_HID_DEVICE_TREE_PATH "status", inst->dts_res.status, sizeof(inst->dts_res.status));
    if (!strcmp(inst->dts_res.status, "okay"))
    {
        _hudi_bluetooth_dts_string_get(BLUETOOTH_HID_DEVICE_TREE_PATH "devpath", inst->dts_res.dev_path, sizeof(inst->dts_res.dev_path));
        ret = 0;
    }

    return ret;
}
#endif

static void _hudi_bluetooth_ac632gx_checksum_calc(hudi_bluetooth_ac632gx_frame_t *frame)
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

    //data_len = (frame->cmd_len >> 8) | (frame->cmd_len & 0xff00);
    for (int i = 0; i < frame->cmd_len; i++)
    {
        sum += frame->cmd_value[i];
    }
    frame->checksum = sum;
}

static int _hudi_bluetooth_ac632gx_proto_framecheck(char *buf, int len)
{
    int ret = HUDI_BLUETOOTH_FRAME_INCOMPLETE;
    hudi_bluetooth_ac632gx_frame_t frame = {0};
    memset(&frame, 0, sizeof(hudi_bluetooth_ac632gx_frame_t));
    unsigned char *offset = (unsigned char *)buf;
    unsigned int temp = 0, temp1 = 0;

    if (len <= 0 || *offset != 0xac)
        return len <= 0 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;

    if (len == 1)
        return HUDI_BLUETOOTH_FRAME_INCOMPLETE;

    if (len < 10)
    {
        return (unsigned char)buf[1] == 0x69 ? HUDI_BLUETOOTH_FRAME_INCOMPLETE : HUDI_BLUETOOTH_FRAME_INVALID;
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

    if (frame.frame_len < 10 || frame.frame_len > UART_RX_BUFFER_SIZE)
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

    if (frame.cmd_len > frame.frame_len - 10 ||
        frame.cmd_len > sizeof(frame.cmd_value))
    {
        return HUDI_BLUETOOTH_FRAME_INVALID;
    }

    memcpy(frame.cmd_value, offset, frame.cmd_len);
    offset += frame.cmd_len;
    _hudi_bluetooth_ac632gx_checksum_calc(&frame);
    temp = 0;
    temp1 = (*offset++) & 0x00ff;
    temp = (*offset++) & 0x00ff;
    temp <<= 8;
    temp += temp1;
    if (frame.checksum == temp)
    {
        ret = 0;
    }
    else
    {
        ret = HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR;
    }
    return ret;
}

static int _hudi_bluetooth_ac632gx_proto_resync(char *buf, int len)
{
    int offset;
    int first_incomplete_offset = 0;

    for (offset = 1; offset + 1 < len; offset++)
    {
        if ((unsigned char)buf[offset] == 0xac &&
            (unsigned char)buf[offset + 1] == 0x69)
        {
            int ret = _hudi_bluetooth_ac632gx_proto_framecheck(buf + offset, len - offset);
            if (ret == HUDI_BLUETOOTH_FRAME_OK)
                return offset;
            if (ret == HUDI_BLUETOOTH_FRAME_INCOMPLETE && !first_incomplete_offset)
                first_incomplete_offset = offset;
        }
    }

    return -first_incomplete_offset;
}

static int _hudi_bluetooth_ac632gx_frame_fmt_package(char *buf, int len, hudi_bluetooth_ac632gx_frame_t *frame)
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
    _hudi_bluetooth_ac632gx_checksum_calc(frame);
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


static int _hudi_bluetooth_ac632gx_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    int name_len = 0;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    void *user_data = inst->user_data;
    hudi_bluetooth_ac632gx_frame_t frame = {0};
    hudi_bluetooth_module_st *module = inst->module;

#if 0
    printf("rx_buf: ");
    for (int i = 0; i < len; i++)
    {
        printf("%2x ", (uint8_t)buf[i]);
    }
    printf("\n");
#endif

    ret = _hudi_bluetooth_ac632gx_proto_framecheck(buf, len);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Protocal frame check error\n");
        return ret;
    }

    ret = _hudi_bluetooth_ac632gx_frame_fmt_package(buf, len, &frame);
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
        case CMD_REPORT_HID_DEVICE_NAME:
            memset(module->device_name, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->device_name, frame.cmd_value, frame.cmd_len);
            break;
        case CMD_REPORT_HID_DEVICE_STATUS:
            module->hid_status = frame.cmd_value[0];
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS, (void *)module->hid_status, user_data);
            break;
        case CMD_REPORT_HID_FW_VERSION:
            memset(module->firmware_ver, 0, BLUETOOTH_LOCAL_NAME_LEN);
            memcpy(module->firmware_ver, frame.cmd_value, frame.cmd_len);
            break;
        case CMD_REPORT_HID_BATTERY_LEVEL:
            module->battery_level = frame.cmd_value[0];
            break;
        case CMD_REPORT_HOST_NAME:
            memset(module->host_name, 0, sizeof(module->host_name));
            name_len = frame.cmd_len >= sizeof(module->host_name) ? (sizeof(module->host_name) - 1) : frame.cmd_len;
            memcpy(module->host_name, frame.cmd_value, name_len);
            break;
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
static int hudi_bluetooth_ac632gx_proto_parse(hudi_handle handle, char *buf, int len, int *parsed_count)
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
        frame_head = *p_offset & 0x00ff;
        p_offset++;

        frame_head <<= 8;
        frame_head |= *p_offset & 0x00ff;
        p_offset++;

        frame_len = *p_offset;  
        p_offset++;
        temp = *p_offset;
        temp <<= 8;
        frame_len |= temp;


        ret = _hudi_bluetooth_ac632gx_frame_parse(handle, buf, buf_len);
        /* ret < 0  frame parse error, parsed n byte or parsed n frame and last n byte */
        if (ret == HUDI_BLUETOOTH_FRAME_CHECKSUM_ERROR)
        {
            int sync_offset = _hudi_bluetooth_ac632gx_proto_resync(buf, buf_len);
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
static int _hudi_bluetooth_ac632gx_frame_fmt_parse2buf(hudi_bluetooth_ac632gx_frame_t *frame, char *buf)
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


static int _hudi_bluetooth_ac632gx_proto_write(hudi_handle handle, hudi_bluetooth_ac632gx_cmd_id_e proto_cmd, char *cmd_value, int cmd_len)
{
    char buf[1024] = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    hudi_bluetooth_module_st *module = inst->module;
    hudi_bluetooth_ac632gx_frame_t frame = {0};


    switch (proto_cmd)
    {
        case CMD_SET_HID_DESCRIPTOR:
            frame.cmd_len = cmd_len;
            break;
        case CMD_SET_HID_MESSAGE:
            frame.cmd_len = cmd_len;
            break;
        case CMD_SET_HID_DEVICE_NAME:
            frame.cmd_len = strlen(cmd_value) + 1;
            break;
        case CMD_GET_HID_DEVICE_NAME:
            frame.cmd_len = 0;
            break;
        case CMD_SET_HID_RADIO_FREQ_START:
            frame.cmd_len = 0;
            break;
        case CMD_SET_HID_RADIO_FREQ_STOP:
            frame.cmd_len = 0;
            break;
        case CMD_GET_HID_DEVICE_STATUS:
            frame.cmd_len = cmd_len;
            break;
        case CMD_GET_HID_FW_VERSION:
            frame.cmd_len = 0;
            break;
        case CMD_GET_HID_BATTERY_LEVEL:
            frame.cmd_len = 0;
            break;
        case CMD_SET_HID_DEVICE_DISCONNECT:
            frame.cmd_len = 0;
            break;
        default:
            break;
    }

    frame.frame_head = 0xac69;
    frame.frame_len = 10 + frame.cmd_len;
    frame.frame_id = 0x00;
    memcpy(frame.cmd_value, cmd_value, frame.cmd_len);
    frame.cmd_id = proto_cmd;
    _hudi_bluetooth_ac632gx_checksum_calc(&frame);

    _hudi_bluetooth_ac632gx_frame_fmt_parse2buf(&frame, buf);
#if 0
    printf("\ntx_buf:");
    for (int i = 0; i < frame.frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
    return hudi_bluetooth_write(handle, (uint8_t *)buf, frame.frame_len);

}

static int hudi_bluetooth_ac632gx_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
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

    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_DESCRIPTOR, desc_data, len);

    inst->module->desc_type = disc_type;
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac632gx_hid_msg_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac632gx_hid_msg_set_async(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_MESSAGE, hid_msg, size);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    return ret ;
}

static int hudi_bluetooth_ac632gx_hid_devname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_DEVICE_NAME, name, strlen(name) + 1);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(2000);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret ;
}

static int hudi_bluetooth_ac632gx_hid_devname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_GET_HID_DEVICE_NAME, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_hid_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_RADIO_FREQ_START, NULL, 0);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;

    return ret;
}

static int hudi_bluetooth_ac632gx_hid_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_RADIO_FREQ_STOP, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret ;
}

static int hudi_bluetooth_ac632gx_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_GET_HID_DEVICE_STATUS, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    *status = inst->module->hid_status;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_firmware_ver_get(hudi_handle handle, char *fw_version)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_GET_HID_FW_VERSION, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    memcpy(fw_version, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_factory_set(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_FACTORY_SETTING, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_hid_device_delete(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_DELETE_DEVICE, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_hid_battery_level_get(hudi_handle handle, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_GET_HID_BATTERY_LEVEL, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    *value = inst->module->battery_level;
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_hid_device_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_SET_HID_DEVICE_DISCONNECT , NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632GX protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(500);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "AC632CGX protocal cmd response timeout \n");
        return ret;
    }

    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_ac632gx_host_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_ac632gx_proto_write(handle, CMD_GET_HOST_NAME, NULL, 0);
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

    memcpy(name, inst->module->host_name, sizeof(inst->module->host_name));
    ret = inst->module->ret_code;
    return ret;
}

hudi_bluetooth_module_st m_ac632gx_module_inst =
{
    .device_id = "AC632GX",
#ifdef BLUETOOTH_AC632GX_PROTOCOL_VERSION_1
    .baudrate = 115200,
#else
    .baudrate = 2000000,
#endif
    .proto_parse = hudi_bluetooth_ac632gx_proto_parse,
    .hid_disc_set = hudi_bluetooth_ac632gx_hid_disc_set,
    .hid_message_set = hudi_bluetooth_ac632gx_hid_msg_set,
    .hid_message_set_async = hudi_bluetooth_ac632gx_hid_msg_set_async,
    .hid_device_name_set = hudi_bluetooth_ac632gx_hid_devname_set,
    .hid_device_name_get = hudi_bluetooth_ac632gx_hid_devname_get,
    .hid_rf_on = hudi_bluetooth_ac632gx_hid_rf_on,
    .hid_rf_off = hudi_bluetooth_ac632gx_hid_rf_off,
    .hid_device_status_get = hudi_bluetooth_ac632gx_hid_device_status_get,
    .firmware_ver_get = hudi_bluetooth_ac632gx_firmware_ver_get,
    .factory_set = hudi_bluetooth_ac632gx_factory_set,
    .hid_device_delete = hudi_bluetooth_ac632gx_hid_device_delete,
    .hid_device_battery_level_get = hudi_bluetooth_ac632gx_hid_battery_level_get,
    .hid_device_disconnect = hudi_bluetooth_ac632gx_hid_device_disconnect,
    .host_name_get = hudi_bluetooth_ac632gx_host_name_get,
};

int hudi_bluetooth_ac632gx_attach(hudi_handle handle)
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

    ret = _hudi_bluetooth_hid_dts_resource_parse(inst);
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

    hudi_bluetooth_module_register(handle, &m_ac632gx_module_inst);
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);
    return 0;
}
