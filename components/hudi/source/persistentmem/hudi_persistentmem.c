/**
 * @file
 * @brief                hudi persistentmem interface
 * @par Copyright(c):    Hichip Semiconductor (c) 2024
 */

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <hcuapi/persistentmem.h>
#include <hcuapi/sysdata.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_persistentmem.h>

#include "hudi_persistentmem_inner.h"

static pthread_mutex_t g_hudi_persistentmem_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_persistentmem_mutex_lock()
{
    pthread_mutex_lock(&g_hudi_persistentmem_mutex);

    return 0;
}

static int _hudi_persistentmem_mutex_unlock()
{
    pthread_mutex_unlock(&g_hudi_persistentmem_mutex);

    return 0;
}

int hudi_persistentmem_node_get(hudi_handle handle, struct persistentmem_node *node)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    if (ioctl(inst->fd, PERSISTENTMEM_IOCTL_NODE_GET, node) < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem node get fail\n");
        _hudi_persistentmem_mutex_unlock();
        return -1;
    }

    _hudi_persistentmem_mutex_unlock();

    return 0;
}

int hudi_persistentmem_node_put(hudi_handle handle, struct persistentmem_node *node)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    if (ioctl(inst->fd, PERSISTENTMEM_IOCTL_NODE_PUT, node) < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem node put fail\n");
        _hudi_persistentmem_mutex_unlock();
        return -1;
    }

    _hudi_persistentmem_mutex_unlock();

    return 0;
}

int hudi_persistentmem_node_create(hudi_handle handle, struct persistentmem_node_create *node)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    if (ioctl(inst->fd, PERSISTENTMEM_IOCTL_NODE_CREATE, node) < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem node create fail\n");
        _hudi_persistentmem_mutex_unlock();
        return -1;
    }

    _hudi_persistentmem_mutex_unlock();

    return 0;
}

int hudi_persistentmem_node_delete(hudi_handle handle, unsigned short node_id)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    if (ioctl(inst->fd, PERSISTENTMEM_IOCTL_NODE_DELETE, node_id) < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem node delete fail\n");
        _hudi_persistentmem_mutex_unlock();
        return -1;
    }

    _hudi_persistentmem_mutex_unlock();

    return 0;
}

int hudi_persistentmem_open(hudi_handle *handle)
{
    hudi_persistentmem_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid persistentmem parameters\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    inst = (hudi_persistentmem_instance_t *)malloc(sizeof(hudi_persistentmem_instance_t));
    memset(inst, 0, sizeof(hudi_persistentmem_instance_t));

    inst->fd = open(HUDI_PERSISTENTMEM_DEV, O_SYNC | O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open persistentmem fail\n");
        free(inst);
        _hudi_persistentmem_mutex_unlock();
        return -1;
    }

    inst->inited = 1;
    *handle = inst;

    _hudi_persistentmem_mutex_unlock();

    return 0;
}

int hudi_persistentmem_close(hudi_handle handle)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    close(inst->fd);

    memset(inst, 0, sizeof(hudi_persistentmem_instance_t));
    free(inst);

    _hudi_persistentmem_mutex_unlock();

    return 0;
}

static inline bool kv_is_sysdata(const char *key)
{
    return strncmp(key, "sysdata.", 8) == 0;
}

static int kv_prepare_persistentmem_node(char *key, struct persistentmem_node *node, void *buf)
{
    struct sysdata *sysdata = (struct sysdata *)buf;
    node->id = PERSISTENTMEM_NODE_ID_SYSDATA;
    node->buf = buf;
    if (!strncmp(key, "sysdata.all", 11)) {
        node->offset = 0;
        node->size = sizeof(*sysdata);
    } else if (!strncmp(key, "sysdata.product_id", 18)) {
        node->offset = offsetof(struct sysdata, product_id);
        node->size = sizeof(sysdata->product_id);
    } else if (!strncmp(key, "sysdata.firmware_version", 24)) {
        node->offset = offsetof(struct sysdata, firmware_version);
        node->size = sizeof(sysdata->firmware_version);
    } else if (!strncmp(key, "sysdata.ota_detect_modes", 24)) {
        node->offset = offsetof(struct sysdata, ota_detect_modes);
        node->size = sizeof(sysdata->ota_detect_modes);
    } else if (!strncmp(key, "sysdata.tvtype", 14)) {
        node->offset = offsetof(struct sysdata, tvtype);
        node->size = sizeof(sysdata->tvtype);
    } else if (!strncmp(key, "sysdata.volume", 14)) {
        node->offset = offsetof(struct sysdata, volume);
        node->size = sizeof(sysdata->volume);
    } else if (!strncmp(key, "sysdata.flip_mode", 17)) {
        node->offset = offsetof(struct sysdata, flip_mode);
        node->size = sizeof(sysdata->flip_mode);
    } else if (!strncmp(key, "sysdata.lcd_pwm_backlight", 25)) {
        node->offset = offsetof(struct sysdata, lcd_pwm_backlight);
        node->size = sizeof(sysdata->lcd_pwm_backlight);
    } else if (!strncmp(key, "sysdata.lcd_pwm_vcom", 20)) {
        node->offset = offsetof(struct sysdata, lcd_pwm_vcom);
        node->size = sizeof(sysdata->lcd_pwm_vcom);
    } else if (!strncmp(key, "sysdata.adc_adjust_value", 24)) {
        node->offset = offsetof(struct sysdata, adc_adjust_value);
        node->size = sizeof(sysdata->adc_adjust_value);
    } else if (!strncmp(key, "sysdata.ota_doing", 17)) {
        node->offset = offsetof(struct sysdata, ota_doing);
        node->size = sizeof(sysdata->ota_doing);
    } else if (!strncmp(key, "sysdata.disp_rect_x", 19)) {
        node->offset = offsetof(struct sysdata, disp_rect_x);
        node->size = sizeof(sysdata->disp_rect_x);
    } else if (!strncmp(key, "sysdata.disp_rect_y", 19)) {
        node->offset = offsetof(struct sysdata, disp_rect_y);
        node->size = sizeof(sysdata->disp_rect_y);
    } else if (!strncmp(key, "sysdata.disp_rect_w", 19)) {
        node->offset = offsetof(struct sysdata, disp_rect_w);
        node->size = sizeof(sysdata->disp_rect_w);
    } else if (!strncmp(key, "sysdata.disp_rect_h", 19)) {
        node->offset = offsetof(struct sysdata, disp_rect_h);
        node->size = sizeof(sysdata->disp_rect_h);
    } else if (!strncmp(key, "sysdata.keystone_top_w", 22)) {
        node->offset = offsetof(struct sysdata, keystone_top_w);
        node->size = sizeof(sysdata->keystone_top_w);
    } else if (!strncmp(key, "sysdata.keystone_bottom_w", 25)) {
        node->offset = offsetof(struct sysdata, keystone_bottom_w);
        node->size = sizeof(sysdata->keystone_bottom_w);
    } else {
        return -1;
    }
    return 0;
}

static int kv_put_sysdata(int fd, void *key, uint16_t key_len, void *value, uint16_t value_len)
{
    struct sysdata sysdata = { 0 };
    struct persistentmem_node node;
    if (kv_prepare_persistentmem_node(key, &node, &sysdata) < 0)
        return -1;
    memcpy(&sysdata, value, value_len);
    return ioctl(fd, PERSISTENTMEM_IOCTL_NODE_PUT, &node);
}

int hudi_persistentmem_kv_put(hudi_handle handle, void *key, uint16_t key_len, void *value, uint16_t value_len)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;
    int rc;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    if (kv_is_sysdata(key))
    {
        rc = kv_put_sysdata(inst->fd, key, key_len, value, value_len);
    }
    else
    {
        struct persistentmem_kv kv;
        kv.key = key;
        kv.key_len = key_len;
        kv.value = value;
        kv.value_len = value_len;
        rc = ioctl(inst->fd, PERSISTENTMEM_IOCTL_NODE_PUT_KV, &kv);
    }

    _hudi_persistentmem_mutex_unlock();

    return rc;
}

static int kv_get_sysdata(int fd, void *key, uint16_t key_len, void *value, uint16_t *value_len)
{
    struct sysdata sysdata = { 0 };
    struct persistentmem_node node;
    int rc;
    if ((rc = kv_prepare_persistentmem_node(key, &node, &sysdata)) < 0)
        return rc;
    if ((rc = ioctl(fd, PERSISTENTMEM_IOCTL_NODE_GET, &node)) < 0)
        return rc;
    memcpy(value, &sysdata, node.size);
    *value_len = node.size;
    return 0;
}

static int hudi_persistentmem_kv_get_locked(int fd, void *key, uint16_t key_len, void *value, uint16_t *value_len)
{
    if (kv_is_sysdata(key))
        return kv_get_sysdata(fd, key, key_len, value, value_len);

    int rc;
    struct persistentmem_kv kv;
    kv.key = key;
    kv.key_len = key_len;
    kv.value = value;
    kv.value_len = *value_len;
    if ((rc = ioctl(fd, PERSISTENTMEM_IOCTL_NODE_GET_KV, &kv)) < 0)
        return rc;
    *value_len = kv.value_len;
    return 0;
}

int hudi_persistentmem_kv_get(hudi_handle handle, void *key, uint16_t key_len, void *value, uint16_t *value_len)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();
    int rc = hudi_persistentmem_kv_get_locked(inst->fd, key, key_len, value, value_len);
    _hudi_persistentmem_mutex_unlock();

    return rc;
}

int hudi_persistentmem_kv_get_value_len(hudi_handle handle, void *key, uint16_t key_len, uint16_t *value_len)
{
    hudi_persistentmem_instance_t *inst = (hudi_persistentmem_instance_t *)handle;
    int rc;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Persistentmem not open\n");
        return -1;
    }

    _hudi_persistentmem_mutex_lock();

    struct persistentmem_kv kv;
    kv.key = key;
    kv.key_len = key_len;
    rc = ioctl(inst->fd, PERSISTENTMEM_IOCTL_NODE_GET_KV_VALUELEN, &kv);

    _hudi_persistentmem_mutex_unlock();

    if (rc < 0)
        return rc;

    *value_len = rc;
    return 0;
}
