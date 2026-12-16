#include "app_config.h"

#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/poll.h>
#include <pthread.h>
#include <errno.h>
#include <string.h>
#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif

#include "lvgl/lvgl.h"
#include "com_api.h"
#include "app_log.h"
#include "hc_evdev.h"
#include <hudi/hudi_list.h>

static touchpad_info_t g_touchpad_info = {0};

static pthread_mutex_t hc_evdev_mutex = PTHREAD_MUTEX_INITIALIZER;

static bool g_evdev_ui_disable = false;

#define HC_EVDEV_POLL_TIMEOUT_MS    200

static int _hc_evdev_mutex_lock()
{
    pthread_mutex_lock(&hc_evdev_mutex);
    return 0;
}

static int _hc_evdev_mutex_unlock()
{
    pthread_mutex_unlock(&hc_evdev_mutex);
    return 0;
}

bool hc_evdev_ui_is_disable()
{
    return g_evdev_ui_disable;
}

void hc_evdev_ui_set_disable(bool disable)
{
    g_evdev_ui_disable = disable;
}


static int map(int x, int in_min, int in_max, int out_min, int out_max)
{
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

static int _hc_evdev_set_file(const char* file_path)
{
    int fd = 0;

    if (file_path)
    {
        fd = open(file_path, O_RDWR | O_NOCTTY);
        if (fd < 0)
        {
            app_log(LL_ERROR, "unable to open evdev_inst path");
            return -1;
        }
        fcntl(fd, F_SETFL, O_SYNC | O_NONBLOCK);
    }

    return fd;
}

#ifdef __linux__
#define DTS_TOUCHPAD_INFO_PATH      "/proc/device-tree/tp-info"
static int _hc_evdev_touchpad_dts_resource_parse(hc_evdev_instance_t *inst)
{
    int ret = -1;
    if (!inst)
    {
        return ret;
    }

    g_touchpad_info.w = api_dts_uint32_get(DTS_TOUCHPAD_INFO_PATH "/width");
    g_touchpad_info.h = api_dts_uint32_get(DTS_TOUCHPAD_INFO_PATH "/height");
    g_touchpad_info.h_invert = api_dts_uint32_get(DTS_TOUCHPAD_INFO_PATH "/h-invert");
    g_touchpad_info.v_invert = api_dts_uint32_get(DTS_TOUCHPAD_INFO_PATH "/v-invert");
    inst->dts_info = &g_touchpad_info;
    return 0;
}

bool hc_evdev_touchpad_capacity_get(void)
{
    bool ret = false ;
    if (access(DTS_TOUCHPAD_INFO_PATH, F_OK) == 0) {
        ret = true;
    }
    return ret ;
}

#else
#include <kernel/lib/fdt_api.h>
static int _hc_evdev_touchpad_dts_resource_parse(hc_evdev_instance_t *inst)
{
    int ret = -1;
    if (!inst)
    {
        return ret;
    }

    int np = fdt_get_node_offset_by_path("/hcrtos/tp-info/");
    if (np < 0)
    {
        return ret;
    }

    fdt_get_property_u_32_index(np, "width", 0, (u32 *)&g_touchpad_info.w);
    fdt_get_property_u_32_index(np, "height", 0, (u32 *)&g_touchpad_info.h);
    fdt_get_property_u_32_index(np, "h-invert", 0, (u32 *)&g_touchpad_info.h_invert);
    fdt_get_property_u_32_index(np, "v-invert", 0, (u32 *)&g_touchpad_info.v_invert);
    inst->dts_info = &g_touchpad_info;
    return 0;
}

bool hc_evdev_touchpad_capacity_get(void)
{
    bool ret = false ;
    int np = fdt_get_node_offset_by_path("/hcrtos/tp-info/");
    if (np >= 0)
    {
        ret = true;
    }

    return ret ;
}

#endif

static int _hc_evdev_poll_preproc(hc_evdev_instance_t *inst,
                                  struct pollfd *p_fds,
                                  int max_count,
                                  int *fd_snapshot,
                                  char (*path_snapshot)[32])
{
    if (!inst || !p_fds || max_count <= 0)
        return 0;

    memset(p_fds, 0, sizeof(struct pollfd) * max_count);
    if (fd_snapshot)
        memset(fd_snapshot, 0, sizeof(int) * max_count);
    if (path_snapshot)
        memset(path_snapshot, 0, 32 * max_count);

    _hc_evdev_mutex_lock();

    int count = 0;
    if (inst->device_list)
        count = (inst->device_list->len >= max_count) ? max_count : inst->device_list->len;

    for (int i = 0; i < count; i++)
    {
        hudi_list_node_t *node = hudi_list_at(inst->device_list, i);
        hc_evdev_device_t *device = node ? (hc_evdev_device_t *)node->val : NULL;
        if (!device)
            continue;

        if (fd_snapshot)
            fd_snapshot[i] = device->fd;
        if (path_snapshot)
            strncpy(path_snapshot[i], device->path, 31);

        p_fds[i].fd = device->fd;
        p_fds[i].events = POLLIN | POLLRDNORM | POLLERR | POLLHUP;
    }

    _hc_evdev_mutex_unlock();

    return count;
}

int hc_evdev_handle_init(hc_evdev_handle *handle, hc_evdev_type_e type)
{
    int ret = -1;
    hc_evdev_instance_t *inst = NULL;

    if (!handle)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    _hc_evdev_mutex_lock();

    inst = (hc_evdev_instance_t *)malloc(sizeof(hc_evdev_instance_t));
    memset(inst, 0, sizeof(hc_evdev_instance_t));

    inst->type = type;

    if (inst->type == HC_EVDEV_TYPE_TOUCHPAD)
    {
        _hc_evdev_touchpad_dts_resource_parse(inst);
    }

    *handle = inst;

    _hc_evdev_mutex_unlock();

    return 0;
}

int hc_evdev_handle_deinit(hc_evdev_handle handle)
{
    int ret = -1;
    hc_evdev_instance_t *inst = NULL;

    if (!handle)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    _hc_evdev_mutex_lock();

    inst = (hc_evdev_instance_t *)handle;

    if(inst->event_list)
    {
        hudi_list_destroy(inst->event_list);
        inst->event_list = NULL;
    }

    if(inst->device_list)
    {
        hudi_list_destroy(inst->device_list);
        inst->device_list = NULL;
    }


    memset(inst, 0, sizeof(hc_evdev_instance_t));
    free(inst);

    _hc_evdev_mutex_unlock();

    return 0;
}

static void _hc_evdev_event_free(void *val)
{
    hc_evdev_event_t *event = (hc_evdev_event_t *)val;
    if (!event)
    {
        return ;
    }

    free(event);
}

int hc_evdev_event_cb_register(hc_evdev_handle handle, hc_evdev_event_cb func, void *user_data)
{
    hudi_list_node_t *node = NULL;
    hc_evdev_event_t *new_event = NULL;

    if (!handle || !func)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    _hc_evdev_mutex_lock();

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)handle;

    if (inst->event_list == NULL)
    {
        inst->event_list = hudi_list_new();
        inst->event_list->free = _hc_evdev_event_free;
    }

    if (new_event == NULL)
    {
        new_event = (hc_evdev_event_t *)malloc(sizeof(hc_evdev_event_t));
        new_event->callback = func;
        new_event->user_data = user_data;
        node = hudi_list_node_new(new_event);
        hudi_list_rpush(inst->event_list, node);
    }

    _hc_evdev_mutex_unlock();

    return 0;
}

int hc_evdev_event_cb_unregister(hc_evdev_handle handle, hc_evdev_event_cb func)
{
    hudi_list_node_t *node = NULL;
    hudi_list_node_t *match_node = NULL;
    hc_evdev_event_t *event = NULL;

    if (!handle || !func)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    _hc_evdev_mutex_lock();

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)handle;

    if(!inst->event_list)
    {
        _hc_evdev_mutex_unlock();
        return -1;
    }
    
    /* bug: len error */
    for (int i = 0; i < inst->event_list->len; i++)
    {
        node = hudi_list_at(inst->event_list, i);
        event = (hc_evdev_event_t *)node->val;
        if (event->callback == func)
        {
            match_node = node;
            break;
        }
    }

    if (match_node)
    {
        hudi_list_remove(inst->event_list, match_node);
    }

    _hc_evdev_mutex_unlock();

    return 0;
}

static void _hc_evdev_device_free(void *val)
{
    hc_evdev_device_t *device = (hc_evdev_device_t *)val;
    if (!device)
    {
        return ;
    }

    if (device->fd >= 0)
    {
        close(device->fd);
        device->fd = -1;
    }
    free(device);
}

int hc_evdev_device_add(hc_evdev_handle handle, const char * path)
{
    hudi_list_node_t *node = NULL;
    hc_evdev_device_t *new_device = NULL;

    if (!handle || !path)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    _hc_evdev_mutex_lock();

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)handle;

    if(inst->device_list == NULL)
    {
        inst->device_list = hudi_list_new();
        inst->device_list->free = _hc_evdev_device_free;
    }
    
    if(new_device == NULL)
    {
        new_device = (hc_evdev_device_t *)malloc(sizeof(hc_evdev_device_t));
        memset(new_device, 0, sizeof(hc_evdev_device_t));
        new_device->fd = _hc_evdev_set_file(path);
        if (new_device->fd < 0)
        {
            free(new_device);
            _hc_evdev_mutex_unlock();
            return -1;
        }
        strncpy(new_device->path, path, sizeof(new_device->path) - 1);
        node = hudi_list_node_new(new_device);
        hudi_list_rpush(inst->device_list,node);
    }

    _hc_evdev_mutex_unlock();

    return 0;
}

int hc_evdev_device_remove(hc_evdev_handle handle, const char * path)
{
    hudi_list_node_t *node = NULL;
    hudi_list_node_t *match_node = NULL;
    hc_evdev_device_t * device = NULL;

    if (!handle || !path)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    _hc_evdev_mutex_lock();

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)handle;

    if(!inst->device_list || inst->device_list->len == 0)
    {
        app_log(LL_ERROR, "Invaild invocation");
        _hc_evdev_mutex_unlock();
        return -1;
    }

    for(int i = 0; i < inst->device_list->len; i++)
    {
        node = hudi_list_at(inst->device_list, i);
        device = (hc_evdev_device_t*)node->val;
        if(device && strcmp(device->path, path) == 0)
        {
            match_node = node;
            break;
        }
    }

    if (match_node)
    {
        hudi_list_remove(inst->device_list, match_node);
    }

    _hc_evdev_mutex_unlock();

    return 0;
}

int hc_evdev_device_count_get(hc_evdev_handle handle)
{
    if (!handle)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)handle;
   
    return inst->device_list->len;
}

int hc_evdev_handle_type_get(hc_evdev_handle handle, const char* path)
{
    hudi_list_node_t *node = NULL;
    hc_evdev_device_t *device = NULL;
    hc_evdev_type_e class_type = HC_EVDEV_TYPE_UNKOWN;

    if (!handle||!path)
    {
        app_log(LL_ERROR, "Invaild pararmeters");
        return -1;
    }

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)handle;

    _hc_evdev_mutex_lock();

    if(inst->device_list)
    {
        for(int i = 0; i< inst->device_list->len; i++)
        {
            node = hudi_list_at(inst->device_list, i);
            device = (hc_evdev_device_t *)node->val;
            if(strncmp(device->path, path, strlen(path)) == 0)
            {
                class_type = inst->type;
            }
        }
    }

    _hc_evdev_mutex_unlock();

    return class_type;
}

static void *_hc_evdev_polling_thread(void * arg)
{
    int i = 0;
    struct input_event in;
    hudi_list_node_t *node = NULL;
    hc_evdev_event_t *evdev_event = NULL;
    struct pollfd pfd[HC_EVDEV_MAX] = {0};
    int fd_snapshot[HC_EVDEV_MAX] = {0};
    char path_snapshot[HC_EVDEV_MAX][32] = {{0}};
    touchpad_info_t *tp_info = NULL;

    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)arg;
    if (!inst || !inst->device_list)
    {
        return NULL;
    }

    tp_info = (touchpad_info_t*)inst->dts_info;
    int dev_count = 0;
    int nfds = 0;
    int pr = 0;
    bool need_refresh = true;
    while (1)
    {
        if (need_refresh)
        {
            dev_count = _hc_evdev_poll_preproc(inst, pfd, HC_EVDEV_MAX, fd_snapshot, path_snapshot);
            nfds = dev_count;
            need_refresh = false;
        }

        if (nfds <= 0)
        {
            usleep(HC_EVDEV_POLL_TIMEOUT_MS * 1000);
            need_refresh = true;
            continue;
        }

        pr = poll(pfd, nfds, HC_EVDEV_POLL_TIMEOUT_MS);
        if (pr < 0)
        {
            if (errno == EINTR)
                continue;
            usleep(10 * 1000);
            need_refresh = true;
            continue;
        }
        if (pr == 0)
        {
            /* timeout: allow periodic rescan / refresh */
            need_refresh = true;
            continue;
        }

        for (i = 0; i < dev_count; i++)
        {
            if (pfd[i].revents == 0)
                continue;

            if (pfd[i].revents & (POLLHUP | POLLERR | POLLNVAL))
            {
                if (path_snapshot[i][0])
                {
                    printf("evdev auto-remove: poll revents=0x%x path=%s fd=%d\n",
                           (unsigned)pfd[i].revents, path_snapshot[i], fd_snapshot[i]);
                    (void)hc_evdev_device_remove((hc_evdev_handle)inst, path_snapshot[i]);
                }
                need_refresh = true;
                continue;
            }

            if (!(pfd[i].revents & POLLIN))
                continue;

            int fd = fd_snapshot[i];
            if (fd <= 0)
            {
                need_refresh = true;
                continue;
            }

            ssize_t rr = read(fd, &in, sizeof(struct input_event));
            if (rr != sizeof(struct input_event))
            {
                if (rr < 0 && (errno == ENODEV || errno == EIO || errno == EBADF))
                {
                    if (path_snapshot[i][0])
                    {
                        printf("evdev auto-remove: read errno=%d(%s) path=%s fd=%d\n",
                               errno, strerror(errno), path_snapshot[i], fd_snapshot[i]);
                        (void)hc_evdev_device_remove((hc_evdev_handle)inst, path_snapshot[i]);
                    }
                    need_refresh = true;
                }
                continue;
            }

#if 0
            if (in.type == EV_SYN && in.code == 0 && in.value ==0)
            {
                int tick = custom_tick_get();
                printf("tick: %d\n", tick);
            }
#endif
            if (in.type == EV_REL)
            {
                if (in.code == REL_X)
                    inst->root_x += in.value;
                else if (in.code == REL_Y)
                    inst->root_y += in.value;
            }
            else if (in.type == EV_ABS)
            {
                if (in.code == ABS_X)
                {
                    inst->root_x = in.value;
                }
                else if (in.code == ABS_Y)
                {
                    inst->root_y = in.value;
                }
                else if (in.code == ABS_MT_POSITION_X)
                {
                    if (tp_info->h_invert)
                    {
                        /* Horizontal flipping of coord axis, update its axis */
                        inst->root_x = tp_info->w - 1 - in.value;
                    }
                    else
                    {
                        inst->root_x = in.value;
                    }
                }
                else if (in.code == ABS_MT_POSITION_Y)
                {
                    if (tp_info->v_invert)
                    {
                        inst->root_y = tp_info->h - 1 - in.value;
                    }
                    else
                    {
                        inst->root_y = in.value;
                    }
                }
                else if (in.code == ABS_MT_TRACKING_ID)
                {
                    if (in.value == -1)
                        inst->button = LV_INDEV_STATE_REL;
                    else if (in.value == 0)
                        inst->button = LV_INDEV_STATE_PR;
                }
            }
            else if (in.type == EV_KEY)
            {
                if (in.code == BTN_MOUSE || in.code == BTN_TOUCH)
                {
                    if (in.value == 0)
                        inst->button = LV_INDEV_STATE_REL;
                    else if (in.value == 1)
                        inst->button = LV_INDEV_STATE_PR;
                }
                else
                {

                    switch (in.code)
                    {
                        case KEY_BACKSPACE:
                            inst->key_val = LV_KEY_BACKSPACE;
                            break;
                        case KEY_OK:
                        case KEY_ENTER:
                            inst->key_val = LV_KEY_ENTER;
                            break;
                        case KEY_PREVIOUS:
                            inst->key_val = LV_KEY_PREV;
                            break;
                        case KEY_NEXT:
                            inst->key_val = LV_KEY_NEXT;
                            break;
                        case KEY_UP:
                            inst->key_val = LV_KEY_UP;
                            break;
                        case KEY_LEFT:
                            inst->key_val = LV_KEY_LEFT;
                            break;
                        case KEY_RIGHT:
                            inst->key_val = LV_KEY_RIGHT;
                            break;
                        case KEY_DOWN:
                            inst->key_val = LV_KEY_DOWN;
                            break;
                        case KEY_TAB:
                            inst->key_val = LV_KEY_NEXT;
                            break;
                        case KEY_EXIT:
                        case KEY_ESC:
                            inst->key_val = LV_KEY_ESC;
                            break;
                        default:
                            inst->key_val = 0;
                            break;
                    }
                    if (inst->key_val != 0)
                    {
                        /* Only record button state when actual output is produced to prevent widgets from refreshing */
                        inst->button = (in.value) ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
                    }
                }
            }

            /* if register inst->cb ,run this cb */

            if (inst->event_list)
            {
                for (int i = 0; i < inst->event_list->len; i++)
                {
                    node = hudi_list_at(inst->event_list, i);
                    evdev_event = (hc_evdev_event_t *)node->val;
                    if (evdev_event)
                    {
                        evdev_event->callback((void *)inst, &in, NULL, evdev_event->user_data);
                    }
                }
            }

            inst->event_ready = true;    
        }
    }

    return NULL;
}

/**
 * common read cb for different input event device class
 */
void lv_evdev_read(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    hc_evdev_instance_t *inst = (hc_evdev_instance_t *)drv->user_data;
    touchpad_info_t *tp_info = NULL;

    if(g_evdev_ui_disable)
        return;

    if (inst->event_ready == false)
        return;

    if (drv->type == LV_INDEV_TYPE_KEYPAD)
    {
        /* No data retrieved */
        data->key = inst->key_val;
        data->state = inst->button;
        return;
    }

    if (drv->type != LV_INDEV_TYPE_POINTER)
        return;

    tp_info = (touchpad_info_t*)inst->dts_info;
    if(tp_info)
    {
        data->point.x = map(inst->root_x, 0, tp_info->w, 0, drv->disp->driver->hor_res);
        data->point.y = map(inst->root_y, 0, tp_info->h, 0, drv->disp->driver->ver_res);
    }
    else 
    {
        data->point.x = inst->root_x;
        data->point.y = inst->root_y;
    }

    data->state = inst->button;

    if (data->point.x < 0)
        data->point.x = 0;
    if (data->point.y < 0)
        data->point.y = 0;
    if (data->point.x >= drv->disp->driver->hor_res)
        data->point.x = drv->disp->driver->hor_res - 1;
    if (data->point.y >= drv->disp->driver->ver_res)
        data->point.y = drv->disp->driver->ver_res - 1;

    inst->event_ready = false;

    return ;
}


int hc_evdev_polling_start(hc_evdev_handle handle)
{
    pthread_t tid;
    pthread_attr_t thread_attr;
    pthread_attr_init(&thread_attr);
#ifdef __HCRTOS__
    struct sched_param params = {.sched_priority = 16};
    pthread_attr_setschedparam(&thread_attr, &params);
#endif
    pthread_attr_setdetachstate(&thread_attr,PTHREAD_CREATE_DETACHED); //release task resource itself
    pthread_create(&tid, &thread_attr, _hc_evdev_polling_thread, (void *)handle);
    pthread_attr_destroy(&thread_attr);

    return 0;
}


