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


#define YC_FRAME_PAYLOAD_MAX_SIZE           255
#define YC_MIN_FRMAE_SIZE                   3
#define YC_PROTOCOL_FRAME_MAX_SIZE          (YC_FRAME_PAYLOAD_MAX_SIZE + YC_MIN_FRMAE_SIZE)
#define YC_PROTOCOL_TIMEOUT                 200

typedef enum
{
    PACKET_TYPE_CMD     = 0x01,
    PACKET_TYPE_EVENT   = 0x02,
} hudi_bluetooth_yc_packet_type;

typedef enum
{
    OPCODE_CMD_SET_LE_ADDR_REQ  = 0x01,
    OPCODE_CMD_SET_VISIBILITY   = 0x02,
    OPCODE_CMD_SET_LE_NAME      = 0x04,
    OPCODE_CMD_READ_LE_NAME     = 0x05,
    OPCODE_CMD_SET_UART_DATA    = 0x09,
    OPCODE_CMD_BLE_STATUS_REQ   = 0x0a,
    OPCODE_CMD_VERSION_REQ      = 0x10,
    OPCODE_CMD_BLE_DISCONNECT   = 0x12,
    OPCODE_CMD_RESET_CHIP_REQ   = 0x51,
} hudi_bluetooth_yc_opcode_cmd_e;

typedef enum
{
    OPCODE_EVENT_CONNECTED      = 0x02,
    OPCODE_EVENT_DISCONNECTED   = 0x05,
    OPCODE_EVENT_RESPONSE       = 0x06,
    OPCODE_EVENT_COMPLETE       = 0x09,
} hudi_bluetooth_yc_opcode_event_e;

typedef struct 
{
    uint8_t packet_type;
    uint8_t opcode;
    uint8_t length;
    uint8_t payload[YC_FRAME_PAYLOAD_MAX_SIZE];
} hudi_bluetooth_yc_frame_t;

static int g_current_opcode_cmd = 0;
static uint8_t g_user_mac_addr[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x01};

/**
* @brief       check buffer data with a whole frame
* @param[in]   buf      buffer data
* @param[in]   len      buffer data length
* @retval      0         a whole frame
* @retval      other     < 0 : n Byte, but not a frame; > 0: a frame but not correct 
*/
static int _hudi_bluetooth_yc_proto_framecheck(char *buf, int len)
{
    int ret = 0;
    unsigned char *offset = (unsigned char *)buf;
    hudi_bluetooth_yc_frame_t frame = {0};

    if (len < YC_MIN_FRMAE_SIZE)
    {
        ret = *offset == PACKET_TYPE_EVENT ? -1 : 2;
        return ret;
    }

    frame.packet_type = *offset++;
    if (frame.packet_type != PACKET_TYPE_EVENT)
    {
        ret = 2;
        return ret;
    }

    frame.opcode = *offset++;
    frame.length = *offset++;
#if 0
    if (frame.length > len - YC_MIN_FRMAE_SIZE)
    {
        ret = 2;
        return ret;
    }
#else
    if (len >= YC_MIN_FRMAE_SIZE && len < YC_MIN_FRMAE_SIZE + frame.length)
    {
        ret = -1;
    }

#if 0
    if (len > YC_MIN_FRMAE_SIZE + frame.length)
    {
        ret = -1;
    }
#endif
#endif
    
    return ret;
}

/**
* @brief       buffer data package to frame fmt 
* @param[in]   buf      buffer data
* @param[in]   len      buffer data length
* @param[out]  frame    frame data
* @retval      0         a whole frame, package successful 
* @retval      other     < 0 : n Byte, but not a frame; > 0: a frame but not correct 
*/
static int _hudi_bluetooth_yc_frame_fmt_package(char *buf, int len, hudi_bluetooth_yc_frame_t *frame)
{
    unsigned char *offset = (unsigned char *)buf;
    if (frame == NULL || buf == NULL || len <= 0)
        return -1;

    frame->packet_type = *offset++;
    frame->opcode = *offset++;

    if (frame->packet_type != PACKET_TYPE_EVENT)
    {
        return -1;
    }

    frame->length = *offset++;
    frame->length = frame->length > YC_FRAME_PAYLOAD_MAX_SIZE ? YC_FRAME_PAYLOAD_MAX_SIZE : frame->length;
    memcpy(frame->payload, offset, frame->length);

    return 0;
}

static int _hudi_bluetooth_yc_frame_parse(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    hudi_bluetooth_yc_frame_t frame = {0};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *) handle;
    hudi_bluetooth_module_st *module = inst->module;
    void *user_data = inst->user_data;
#if 0
    printf("rx_buf: ");
    for (int i = 0; i < len; i++)
    {
        printf("%2x ", (uint8_t)buf[i]);
    }
    printf("\n");
#endif


    ret = _hudi_bluetooth_yc_proto_framecheck(buf, len);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Protocal frame check error\n");
        return ret;
    }

    ret = _hudi_bluetooth_yc_frame_fmt_package(buf, len, &frame);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_DEBUG, "Frame format package error\n");
        return ret;
    }

    switch (frame.opcode)
    {
        case OPCODE_EVENT_CONNECTED :
            module->hid_status = HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS, (void *)module->hid_status, user_data);
            break;
        case OPCODE_EVENT_DISCONNECTED :
            module->hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
            inst->notifier(handle, HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS, (void *)module->hid_status, user_data);
            break;
        case OPCODE_EVENT_RESPONSE :
            if (inst->module->sync_flag)
            {
                if (g_current_opcode_cmd == OPCODE_CMD_READ_LE_NAME)
                {
                    memset(module->device_name, 0, sizeof(module->device_name));
                    memcpy(module->device_name, &frame.payload[2], frame.length - 2);
                }
                else if (g_current_opcode_cmd == OPCODE_CMD_VERSION_REQ)
                {
                    memset(module->firmware_ver, 0, sizeof(module->firmware_ver));
                    memcpy(module->firmware_ver, &frame.payload[2], frame.length - 2);
                }
                else if (g_current_opcode_cmd == OPCODE_CMD_BLE_STATUS_REQ)
                {
                    if (frame.payload[2] == 0x20)
                    {
                        module->hid_status = HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED;
                    }
                    else if (frame.payload[2] == 0x04)
                    {
                        module->hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
                    }
                }
                module->ret_code = 0;
                _hudi_bluetooth_sem_post();
                hudi_log(HUDI_LL_DEBUG, "CMD ack ok\n");
            }
            break;
        case OPCODE_EVENT_COMPLETE :
            if (g_current_opcode_cmd == OPCODE_CMD_RESET_CHIP_REQ)
            {
                module->ret_code = 0;
                _hudi_bluetooth_sem_post();
                hudi_log(HUDI_LL_DEBUG, "CMD ack ok\n");
            }
            break;
        default :
            break;
    }

    return ret;

}


static int hudi_bluetooth_yc_protocol_parse(hudi_handle handle, char* buf, int len, int *parsed_count)
{
    int ret = 0;
    uint8_t packet_type = 0;
    uint8_t payload_len = 0;
    int frame_len = 0;
    int offset = 0;
    int remaining_len = len;
    unsigned char *p_offset = NULL;
    *parsed_count = 0;

    while (offset < len)
    {
        p_offset = (unsigned char *)(buf + offset);

        if (remaining_len < YC_MIN_FRMAE_SIZE)
        {
            break;
        }

        packet_type = p_offset[0];
        /* opcode = p_offset[1]; */
        payload_len = p_offset[2];
        frame_len = payload_len + YC_MIN_FRMAE_SIZE;

        if (packet_type != PACKET_TYPE_EVENT)
        {
            hudi_log(HUDI_LL_DEBUG, "Invalid packet type: %02x, skip 1 byte\n", packet_type);
            offset++;
            remaining_len--;
            continue;
        }

        if (remaining_len < frame_len)
        {
            break;
        }

        ret = _hudi_bluetooth_yc_frame_parse(handle, (char *)p_offset, frame_len);

        if (ret == 0)
        {
            offset += frame_len;
            remaining_len -= frame_len;
        }
        else
        {
            offset++;
            remaining_len--;
        }
    }

    *parsed_count = offset;
    return 0;
}

static int _hudi_bluetooth_yc_frame_fmt_serialize(hudi_bluetooth_yc_frame_t *frame, char *buf)
{
    *buf ++ = frame->packet_type;
    *buf ++ = frame->opcode;
    *buf ++ = frame->length;

    if (frame->length)
    {
        memcpy(buf, frame->payload, frame->length);
    }

    return 0;
}

static int _hudi_bluetooth_yc_protocol_write(hudi_handle handle, hudi_bluetooth_yc_opcode_cmd_e opcode, uint8_t *payload, uint8_t payload_len)
{
    int frame_len = 0;
    uint8_t buf[YC_PROTOCOL_FRAME_MAX_SIZE] = {0};
    hudi_bluetooth_yc_frame_t frame = {0};

    frame.packet_type = PACKET_TYPE_CMD;
    frame.opcode = opcode;
    frame.length = payload_len;
    frame_len = YC_MIN_FRMAE_SIZE + payload_len;
    if (payload)
    {
        memcpy(frame.payload, payload, payload_len);
    }

    _hudi_bluetooth_yc_frame_fmt_serialize(&frame, buf);

#if 0
    printf("tx_buf:");
    for (int i = 0; i < frame_len; i++)
        printf(" %02x", (uint8_t)buf[i]);
    printf("\n");
#endif
    g_current_opcode_cmd = opcode;
    return hudi_bluetooth_write(handle, (uint8_t *)buf, frame_len);

}

static int hudi_bluetooth_yc_hid_desc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
{
    return 0;
}

static int hudi_bluetooth_yc_hid_msg_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    char msg[512] = {0};
    int msg_len = size + 1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    /* add bluetooth handle */
    msg[0] = size > 3 ? 0x17: 0x13;
    memcpy(&msg[1], hid_msg, msg_len);
    /* modified report id */
    msg[1] = 0x00;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_SET_UART_DATA, msg, msg_len);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
        return ret;
    }

    return ret ;
}

static int hudi_bluetooth_yc_firmware_ver_get(hudi_handle handle, char *ver)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_VERSION_REQ, NULL, 0);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
        return ret;
    }

    ret = _hudi_bluetooth_sem_timewait(YC_PROTOCOL_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal cmd response timeout \n");
        return ret;
    }

    memcpy(ver, inst->module->firmware_ver, sizeof(inst->module->firmware_ver));
#if 1
    printf("BTVersion: ");
    for(int i = 0; i < strlen(ver); i++)
        printf("%02x", (uint8_t)ver[i]);

    printf("\n");
#endif
    ret = inst->module->ret_code;
    return ret;

}

static int hudi_bluetooth_yc_hid_rf_on(hudi_handle handle)
{
    int ret = -1;
    char data[1] = {0x04};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_SET_VISIBILITY, data, 1);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
    }

    return ret;
}

static int hudi_bluetooth_yc_hid_rf_off(hudi_handle handle)
{
    int ret = -1;
    char data[1] = {0x00};
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_SET_VISIBILITY, data, 1);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
    }

    return ret;
}
static int _hudi_bluetooth_mac_addr_increment(uint8_t *mac_addr)
{
    for (int i = 5; i >= 0; i--)
    {
        mac_addr[i]++;
        if (mac_addr[i] != 0x00)
            break;
    }

    return 0;
}


static int hudi_bluetooth_yc_hid_name_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    if (inst->module->device_name && strlen(inst->module->device_name))
    {
        if (strcmp(name, inst->module->device_name) == 0)
        {
            hudi_log(HUDI_LL_DEBUG, "HID same name setup");
            return ret ;
        }
    }

    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_SET_LE_NAME, name, strlen(name));

    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(YC_PROTOCOL_TIMEOUT);

    /* modified mac addr after setup le name */
    _hudi_bluetooth_mac_addr_increment(g_user_mac_addr);
#if 1
    for (int i = 0; i < 6; i++)
        printf("%02x ", (uint8_t)g_user_mac_addr[i]);

    printf("\n");
#endif
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_SET_LE_ADDR_REQ, g_user_mac_addr, sizeof(g_user_mac_addr));
    return ret;
}

static int hudi_bluetooth_yc_hid_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_READ_LE_NAME, 0, NULL);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(YC_PROTOCOL_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal cmd response timeout \n");
        return ret;
    }

    memcpy(name, inst->module->device_name, sizeof(inst->module->device_name));
    ret = inst->module->ret_code;
    return ret;
}

static int hudi_bluetooth_yc_hid_device_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 0;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_BLE_DISCONNECT, 0, NULL);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
    }

    return ret;
}

static int hudi_bluetooth_yc_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    inst->module->sync_flag = 1;
    ret = _hudi_bluetooth_yc_protocol_write(handle, OPCODE_CMD_BLE_STATUS_REQ, 0, NULL);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal write error\n");
    }

    ret = _hudi_bluetooth_sem_timewait(YC_PROTOCOL_TIMEOUT);
    if (ret != 0)
    {
        hudi_log(HUDI_LL_ERROR, "YC8628 protocal cmd response timeout \n");
        return ret;
    }

    *status = inst->module->hid_status;
    ret = inst->module->ret_code;
    return ret;
}

hudi_bluetooth_module_st m_yc_module_inst =
{
    .device_id = "YICHIP",
    .baudrate = 1500000,
    .proto_parse = hudi_bluetooth_yc_protocol_parse,
    .hid_disc_set = hudi_bluetooth_yc_hid_desc_set,
    .hid_message_set_async = hudi_bluetooth_yc_hid_msg_set,
    .hid_device_name_set = hudi_bluetooth_yc_hid_name_set,
    .hid_device_name_get = hudi_bluetooth_yc_hid_name_get,
    .hid_rf_on = hudi_bluetooth_yc_hid_rf_on,
    .hid_rf_off = hudi_bluetooth_yc_hid_rf_off,
    .hid_device_disconnect = hudi_bluetooth_yc_hid_device_disconnect,
    .firmware_ver_get = hudi_bluetooth_yc_firmware_ver_get,
    .hid_device_status_get = hudi_bluetooth_yc_hid_device_status_get,
};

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
        ret = 0;
    }

    return ret;
}
#else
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

int hudi_bluetooth_yc8628_attach(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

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

    hudi_bluetooth_module_register(handle, &m_yc_module_inst);
    hudi_bluetooth_uart_configure(inst->fd, inst->module->baudrate);
    return 0;
}
