/**
* @file
* @brief                hudi bluetooth interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <hcuapi/sci.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_bluetooth.h>
#include "hudi_bluetooth_inter.h"

#ifndef HUDI_BLUETOOTH_PARSE_TRACE
#define HUDI_BLUETOOTH_PARSE_TRACE 0
#endif

static hudi_bluetooth_input_evt_cb g_hudi_input_event_func = NULL;

#if HUDI_BLUETOOTH_PARSE_TRACE
static void _hudi_bluetooth_dump_bytes(const char *tag, const char *buf, int len)
{
    int i = 0;

    if (!tag)
    {
        tag = "BT BUF";
    }

    printf("%s[%d]: ", tag, len);
    for (i = 0; i < len; i++)
    {
        printf("%02x ", (unsigned char)buf[i]);
    }
    printf("\n");
}

static void _hudi_bluetooth_dump_rx_group(const char *old_buf, int old_len,
                                          const char *new_buf, int new_len,
                                          const char *merged_buf, int merged_len)
{
    printf("BT BUF MERGED INFO: old_len=%d new_len=%d total_len=%d\n",
           old_len, new_len, merged_len);
    _hudi_bluetooth_dump_bytes("BT BUF MERGED", merged_buf, merged_len);
}

static void _hudi_bluetooth_dump_wait_next(const char *buf, int len)
{
    _hudi_bluetooth_dump_bytes("BT PARSE WAIT NEXT", buf, len);
}
#else
static void _hudi_bluetooth_dump_bytes(const char *tag, const char *buf, int len)
{
    (void)tag;
    (void)buf;
    (void)len;
}

static void _hudi_bluetooth_dump_rx_group(const char *old_buf, int old_len,
                                          const char *new_buf, int new_len,
                                          const char *merged_buf, int merged_len)
{
    (void)old_buf;
    (void)old_len;
    (void)new_buf;
    (void)new_len;
    (void)merged_buf;
    (void)merged_len;
}

static void _hudi_bluetooth_dump_wait_next(const char *buf, int len)
{
    (void)buf;
    (void)len;
}
#endif

#ifdef __HCRTOS__

#include <kernel/lib/fdt_api.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/completion.h>
#include <kernel/delay.h>


static QueueHandle_t g_hudi_bluetooth_mutex = {0};
static int g_mutex_inited = 0;

static int g_hudi_sem_inited = 0;
static struct completion g_hudi_bluetooth_sem;

int _hudi_bluetooth_sem_init()
{
    if (g_hudi_sem_inited == 0)
    {
        init_completion(&g_hudi_bluetooth_sem);
        g_hudi_sem_inited = 1;
    }
    return 0;
}

/* timeout ->return 1; successful return 0 */
int _hudi_bluetooth_sem_timewait(int ms)
{
	unsigned long r;

	r = wait_for_completion_timeout(&g_hudi_bluetooth_sem, (unsigned long)ms);
	return r ? 0 : 1;
}

int _hudi_bluetooth_sem_post(void)
{
    complete(&g_hudi_bluetooth_sem);
    return 0;
}

static int _hudi_bluetooth_mutex_lock(void)
{
    if (g_mutex_inited == 0)
    {
        g_hudi_bluetooth_mutex = xSemaphoreCreateMutex();
        g_mutex_inited = 1;
    }
    xSemaphoreTake(g_hudi_bluetooth_mutex, portMAX_DELAY);
    return 0;
}

static int _hudi_bluetooth_mutex_unlock(void)
{
    xSemaphoreGive(g_hudi_bluetooth_mutex);
    return 0;
}

int _hudi_bluetooth_dts_resource_parse(hudi_bluetooth_instance_t *inst)
{
    int ret = -1;
    const char *status = NULL;
    const char *path = NULL;
    int np = fdt_node_probe_by_path("/hcrtos/bluetooth");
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


static void _hudi_bluetooth_polling_thread(void *arg)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)arg;
    inst->polling_sem = (struct completion *)malloc(sizeof(struct completion));
    char rx_buf[UART_RX_BUFFER_SIZE] = {0};
    memset(rx_buf, 0, sizeof(rx_buf));
    struct pollfd fds[1];
    nfds_t nfds = 1;
    fds[0].fd = inst->fd;
    fds[0].events  = POLLIN | POLLRDNORM;
    fds[0].revents = 0;
    int ret  = -1;
    int poll_ret = -1;
    int byte_count = 0;
    int buf_offset = 0;
    int parsed_count = 0;

    init_completion(inst->polling_sem);
    while (!inst->polling_stop)
    {
        poll_ret = poll(fds, nfds, 500);
        if (poll_ret > 0)
        {
            if (fds[0].revents & (POLLRDNORM | POLLIN))
            {
                if (buf_offset >= UART_RX_BUFFER_SIZE)
                {
                    /* A retained parse error must not turn the next read into read(..., 0). */
                    hudi_log(HUDI_LL_ERROR, "Bluetooth RX buffer full, drop buffered data\n");
                    memset(rx_buf, 0, sizeof(rx_buf));
                    byte_count = 0;
                    buf_offset = 0;
                    parsed_count = 0;
                }

                int read_bytes = read(inst->fd, rx_buf + buf_offset, sizeof(rx_buf) - buf_offset);
                if (read_bytes > 0)
                {
                    byte_count = read_bytes + buf_offset;
                    _hudi_bluetooth_dump_rx_group(rx_buf, buf_offset,
                                                  rx_buf + buf_offset, read_bytes,
                                                  rx_buf, byte_count);
                }
                else if (read_bytes < 0)
                {
                    hudi_log(HUDI_LL_ERROR, "read error: %d\n", read_bytes);
                    continue;
                }
                /* read_bytes == 0 means EOF, byte_count keeps previous value */
            }

            if (byte_count > 0 && byte_count <= UART_RX_BUFFER_SIZE)
            {
                if (!inst->module || !inst->module->proto_parse)
                {
                    hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error\n");
                    break;
                }

                hudi_log(HUDI_LL_DEBUG, "proto_parse, byte_count %d\n", byte_count);
                ret = inst->module->proto_parse((hudi_handle)inst, rx_buf, byte_count, &parsed_count);
                if (ret < 0)
                {
                    /* ret < 0  frame parse error, parsed n byte or parsed n frames and last n byte */
                    hudi_log(HUDI_LL_DEBUG, "%s %d ret %d byte_count %d parsed_count %d\n",
                             __func__, __LINE__, ret, byte_count, parsed_count);
                    if(byte_count == parsed_count)
                    {
                        /* parsed n byte,but not a frame,remain n byte data into rx_buf and continue 
                         * read data in rx_buf */
                        buf_offset = parsed_count;
                        _hudi_bluetooth_dump_wait_next(rx_buf, buf_offset);
                    }

                    if(byte_count > parsed_count)
                    {
                        _hudi_bluetooth_dump_bytes("BT PARSE FAIL", rx_buf, byte_count);
                        /* parse n frames, n byte be left, memset n frames data ,remain n bytes 
                         * data into rx_buf */ 
                        buf_offset = byte_count - parsed_count; 
                        memset(rx_buf, 0 ,parsed_count);
                        memmove(rx_buf, rx_buf + parsed_count, buf_offset);
                        memset(rx_buf + buf_offset, 0, sizeof(rx_buf) - buf_offset);
                    }
                }
                else if (ret >= 0)
                {
                    if (parsed_count > 0 && byte_count > parsed_count)
                    {
                        /* parse success and tail bytes remain, keep them for next merge */
                        buf_offset = byte_count - parsed_count;
                        memmove(rx_buf, rx_buf + parsed_count, buf_offset);
                        memset(rx_buf + buf_offset, 0, sizeof(rx_buf) - buf_offset);
                        byte_count = buf_offset;
                        parsed_count = 0;
                    }
                    else
                    {
                        /* defensive clear for fully-consumed or inconsistent parser state */
                        if (byte_count > parsed_count && byte_count > 0)
                        {
                            int dropped = byte_count - parsed_count;
                            _hudi_bluetooth_dump_bytes("BT BUF NEW DROP", rx_buf + parsed_count, dropped);
                        }
                        byte_count = 0;
                        buf_offset = 0;
                        parsed_count = 0;
                        memset(rx_buf, 0, sizeof(rx_buf));
                        hudi_log(HUDI_LL_DEBUG, "reset rx_buf\n");
                    }
                }
            }
        }

        usleep(20 * 1000);
    }

    complete(inst->polling_sem);
    vTaskDelete(NULL);
    usleep(1000);

    return;
}

static int _hudi_bluetooth_polling_start(hudi_bluetooth_instance_t *inst)
{
    int ret = -1;
    ret = xTaskCreate(_hudi_bluetooth_polling_thread, "_hudi_bluetooth_polling_thread",
                      0x2000, (void *)inst, portPRI_TASK_NORMAL, NULL);
    inst->event_polling = 1;
    hudi_log(HUDI_LL_ERROR, "%s,%d\n", __func__, __LINE__);

    return ret;
}

static int _hudi_bluetooth_polling_stop(hudi_bluetooth_instance_t *inst)
{
    int ret = -1;
    inst->polling_stop = 1 ;
    ret = wait_for_completion_timeout(inst->polling_sem, 3000);
    if (ret <= 0)
    {
        hudi_log(HUDI_LL_ERROR, "polling stop timeout \n");
    }
    inst->event_polling = 0;
    if (inst->polling_sem)
    {
        free(inst->polling_sem);
    }
    return ret;
}

int hudi_bluetooth_uart_configure(int fd, int baudrate)
{
    struct sci_setting bt_sci;
    bt_sci.parity_mode = PARITY_NONE;
    bt_sci.bits_mode = bits_mode_default;
    switch (baudrate)
    {
        case 9600:
            ioctl(fd, SCIIOC_SET_BAUD_RATE_9600, NULL);
            break;
        case 115200:
            ioctl(fd, SCIIOC_SET_BAUD_RATE_115200, NULL);
            break;
        case 1500000:
            ioctl(fd, SCIIOC_SET_BAUD_RATE_1500000, NULL);
            break;
        case 2000000:
            ioctl(fd, SCIIOC_SET_BAUD_RATE_2000000, NULL);
            break;
        default:
            ioctl(fd, SCIIOC_SET_BAUD_RATE_115200, NULL);
            break;
    }
    ioctl(fd, SCIIOC_SET_SETTING, &bt_sci);
    return 0;
}

#else
#include <termios.h>
#include <semaphore.h>


static pthread_mutex_t g_hudi_bluetooth_mutex = PTHREAD_MUTEX_INITIALIZER;

static int g_hudi_sem_inited = 0;
static sem_t g_hudi_bluetooth_sem;
int _hudi_bluetooth_sem_init()
{
    if (g_hudi_sem_inited == 0)
    {
        sem_init(&g_hudi_bluetooth_sem, 0, 0);
        g_hudi_sem_inited = 1;
    }
    return 0;
}

/* timeout ruturn -1 ; successful return 0 */
int _hudi_bluetooth_sem_timewait(int ms)
{
	int ret;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    long secs = ms / 1000;
	long msec = ms % 1000;

    long add = 0;
	msec = msec * 1000 * 1000 + ts.tv_nsec;
	add = msec / (1000 * 1000 * 1000);
    ts.tv_sec += (add + secs);
	ts.tv_nsec = msec % (1000 * 1000 * 1000);

	ret = sem_trywait(&g_hudi_bluetooth_sem);
	if (ret == 0)
		return 0;

    ret = sem_timedwait(&g_hudi_bluetooth_sem, &ts);
    return ret;
}

int _hudi_bluetooth_sem_post(void)
{
    return sem_post(&g_hudi_bluetooth_sem);
}

static int _hudi_bluetooth_mutex_lock(void)
{
    pthread_mutex_lock(&g_hudi_bluetooth_mutex);
    return 0;
}

static int _hudi_bluetooth_mutex_unlock(void)
{
    pthread_mutex_unlock(&g_hudi_bluetooth_mutex);
    return 0;
}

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

int _hudi_bluetooth_dts_resource_parse(hudi_bluetooth_instance_t *inst)
{
    int ret = -1;
    _hudi_bluetooth_dts_string_get(BLUETOOTH_DEVICE_TREE_PATH "status", inst->dts_res.status, sizeof(inst->dts_res.status));
    if (!strcmp(inst->dts_res.status, "okay"))
    {
        _hudi_bluetooth_dts_string_get(BLUETOOTH_DEVICE_TREE_PATH "devpath", inst->dts_res.dev_path, sizeof(inst->dts_res.dev_path));
        ret = 0;
    }

    return ret;
}

static void *_hudi_bluetooth_polling_thread(void *arg)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)arg;
    char rx_buf[UART_RX_BUFFER_SIZE] = {0};
    struct pollfd fds[1];
    nfds_t nfds = 1;
    fds[0].fd = inst->fd;
    fds[0].events  = POLLIN | POLLRDNORM;
    fds[0].revents = 0;
    int ret = -1;
    int poll_ret = -1;
    int byte_count = 0;
    int buf_offset = 0;
    int parsed_count = 0;

    while (!inst->polling_stop)
    {
        poll_ret = poll(fds, nfds, 500);
        if (poll_ret > 0)
        {
            if (fds[0].revents & (POLLRDNORM | POLLIN))
            {
                if (buf_offset >= UART_RX_BUFFER_SIZE)
                {
                    /* A retained parse error must not turn the next read into read(..., 0). */
                    hudi_log(HUDI_LL_ERROR, "Bluetooth RX buffer full, drop buffered data\n");
                    memset(rx_buf, 0, sizeof(rx_buf));
                    byte_count = 0;
                    buf_offset = 0;
                    parsed_count = 0;
                }

                int read_bytes = read(inst->fd, rx_buf + buf_offset, sizeof(rx_buf) - buf_offset);
                if (read_bytes > 0)
                {
                    byte_count = read_bytes + buf_offset;
                    _hudi_bluetooth_dump_rx_group(rx_buf, buf_offset,
                                                  rx_buf + buf_offset, read_bytes,
                                                  rx_buf, byte_count);
                }
                else if (read_bytes < 0)
                {
                    hudi_log(HUDI_LL_ERROR, "read error: %d\n", read_bytes);
                    continue;
                }
                /* read_bytes == 0 means EOF, byte_count keeps previous value */
            }

            if (byte_count > 0 && byte_count <= UART_RX_BUFFER_SIZE)
            {
                if (!inst->module || !inst->module->proto_parse)
                {
                    hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error\n");
                    break;
                }

                ret = inst->module->proto_parse((hudi_handle)inst, rx_buf, byte_count, &parsed_count);
                if (ret < 0)
                {
                    /* ret < 0  frame parse error, parsed n byte or parsed n frames and last n byte */
                    hudi_log(HUDI_LL_DEBUG, "%s %d ret %d byte_count %d parsed_count %d\n",
                             __func__, __LINE__, ret, byte_count, parsed_count);
                    if(byte_count == parsed_count)
                    {
                        /* parsed n byte,but not a frame,remain n byte data into rx_buf and continue 
                         * read data in rx_buf */
                        buf_offset = parsed_count;
                        _hudi_bluetooth_dump_wait_next(rx_buf, buf_offset);
                    }

                    if(byte_count > parsed_count)
                    {
                        _hudi_bluetooth_dump_bytes("BT PARSE FAIL", rx_buf, byte_count);
                        /* parse n frames, n byte be left, memset n frames data ,remain n bytes 
                         * data into rx_buf */ 
                        buf_offset = byte_count - parsed_count; 
                        memset(rx_buf, 0 ,parsed_count);
                        memmove(rx_buf, rx_buf + parsed_count, buf_offset);
                        memset(rx_buf + buf_offset, 0, sizeof(rx_buf) - buf_offset);
                    }
                }
                else if (ret >= 0)
                {
                    if (parsed_count > 0 && byte_count > parsed_count)
                    {
                        /* parse success and tail bytes remain, keep them for next merge */
                        buf_offset = byte_count - parsed_count;
                        memmove(rx_buf, rx_buf + parsed_count, buf_offset);
                        memset(rx_buf + buf_offset, 0, sizeof(rx_buf) - buf_offset);
                        byte_count = buf_offset;
                        parsed_count = 0;
                    }
                    else
                    {
                        /* defensive clear for fully-consumed or inconsistent parser state */
                        if (byte_count > parsed_count && byte_count > 0)
                        {
                            int dropped = byte_count - parsed_count;
                            _hudi_bluetooth_dump_bytes("BT BUF NEW DROP", rx_buf + parsed_count, dropped);
                        }
                        byte_count = 0;
                        buf_offset = 0;
                        parsed_count = 0;
                        memset(rx_buf, 0, sizeof(rx_buf));
                    }
                }
            }
        }
        usleep(20 * 1000);
    }

    usleep(1000);
    return NULL;
}

static int _hudi_bluetooth_polling_start(hudi_bluetooth_instance_t *inst)
{
    pthread_attr_t thread_attr;
    pthread_attr_init(&thread_attr);
    pthread_attr_setstacksize(&thread_attr, 0x2000);
    pthread_create(&inst->polling_tid, &thread_attr, _hudi_bluetooth_polling_thread, (void *)inst);
    pthread_attr_destroy(&thread_attr);

    inst->event_polling = 1;

    return 0;
}

static int _hudi_bluetooth_polling_stop(hudi_bluetooth_instance_t *inst)
{
    inst->polling_stop = 1;
    pthread_join(inst->polling_tid, NULL);
    inst->event_polling = 0;
    return 0;
}


int hudi_bluetooth_uart_configure(int fd, int baudrate)
{
    struct termios newtio, oldtio;

    if ( tcgetattr( fd, &oldtio) != 0)
    {
        return -1;
    }

    bzero( &newtio, sizeof( newtio ) );
    newtio.c_cflag |= CLOCAL | CREAD;
    newtio.c_cflag &= ~CSIZE;

    newtio.c_lflag  &= ~(ICANON | ECHO | ECHOE | ISIG);  /*Input*/
    newtio.c_oflag  &= ~OPOST;   /*Output*/

    newtio.c_cflag |= CS8;

    newtio.c_cflag &= ~PARENB;

    switch (baudrate)
    {
        case 2400:
            cfsetispeed(&newtio, B2400);
            cfsetospeed(&newtio, B2400);
            break;
        case 4800:
            cfsetispeed(&newtio, B4800);
            cfsetospeed(&newtio, B4800);
            break;
        case 9600:
            cfsetispeed(&newtio, B9600);
            cfsetospeed(&newtio, B9600);
            break;
        case 115200:
            cfsetispeed(&newtio, B115200);
            cfsetospeed(&newtio, B115200);
            break;
        case 1500000:
            cfsetispeed(&newtio, B1500000);
            cfsetospeed(&newtio, B1500000);
            break;
        case 2000000:
            cfsetispeed(&newtio, B2000000);
            cfsetospeed(&newtio, B2000000);
            break;
        default:
            cfsetispeed(&newtio, B9600);
            cfsetospeed(&newtio, B9600);
            break;
    }

    newtio.c_cflag &= ~CSTOPB;

    newtio.c_cc[VMIN]  = 1;
    newtio.c_cc[VTIME] = 0;

    tcflush(fd, TCIFLUSH);

    if ((tcsetattr(fd, TCSANOW, &newtio)) != 0)
    {
        return -1;
    }

    return 0;
}


#endif

int hudi_bluetooth_open(hudi_handle *handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invaild bluetooth pararmeters\n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    inst = (hudi_bluetooth_instance_t *)malloc(sizeof(hudi_bluetooth_instance_t));
    memset(inst, 0, sizeof(hudi_bluetooth_instance_t));

    _hudi_bluetooth_sem_init();
 
    inst->inited = 1;
    inst->polling_enabled = 1;
    *handle = inst;

    _hudi_bluetooth_mutex_unlock();

    return 0;
}

int hudi_bluetooth_close(hudi_handle handle)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open \n");
        return -1;
    }

    _hudi_bluetooth_mutex_lock();

    if (inst->event_polling)
    {
        _hudi_bluetooth_polling_stop(inst);
    }
    if (inst->fd > 0)
    {
        close(inst->fd);
    }
    memset(inst, 0, sizeof(hudi_bluetooth_instance_t));
    free(inst);

    _hudi_bluetooth_mutex_unlock();
    return 0;

}

int hudi_bluetooth_ac6956cgx_attach(hudi_handle handle)
{
#ifdef BLUETOOTH_AC6956CGX_PROTOCOL_VERSION_1
    return hudi_bluetooth_ac6956cgx_v1_attach(handle);
#elif defined(BLUETOOTH_AC6956CGX_PROTOCOL_VERSION_2)
    return hudi_bluetooth_ac6956cgx_v2_attach(handle);
#endif
}



int hudi_bluetooth_module_register(hudi_handle handle, hudi_bluetooth_module_st *module)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open \n");
        return -1;
    }

    inst->module = module;

    return 0;
}

int hudi_bluetooth_write(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open \n");
        return ret;
    }

    int sent = 0;
    int retry_budget_us = 100 * 1000;

    while (sent < len)
    {
        ret = write(inst->fd, buf + sent, len - sent);
        if (ret > 0)
        {
            sent += ret;
            continue;
        }

        if (retry_budget_us <= 0)
        {
            hudi_log(HUDI_LL_ERROR, "bluetooth write retry timeout, sent %d/%d errno %d\n",
                     sent, len, errno);
            return -1;
        }
        usleep(2000);
        retry_budget_us -= 2000;
    }

    return 0;

}

int hudi_bluetooth_read(hudi_handle handle, char *buf, int len)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open \n");
        return ret;
    }

    ret = read(inst->fd, buf, len);
    if (ret < 0)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth read error\n");
        return ret;
    }

    return 0;

}

int hudi_bluetooth_input_event_register(hudi_bluetooth_input_evt_cb func)
{
    if (func == NULL)
    {
        hudi_log(HUDI_LL_ERROR, "Invaild input parameters\n");
        return -1;
    }
    g_hudi_input_event_func = func;
    return 0;
}

int hudi_bluetooth_input_event_send(hudi_bluetooth_input_event_t event)
{
    if (g_hudi_input_event_func == NULL)
    {
        hudi_log(HUDI_LL_DEBUG, "Input event send error\n");
        return -1;
    }
    g_hudi_input_event_func(event);
    return 0;
}

int hudi_bluetooth_event_register_by_mode(hudi_handle handle, hudi_bluetooth_cb func, void *user_data,
    hudi_bluetooth_event_register_mode_e mode)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !func)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid param \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    inst->notifier = func;
    inst->user_data = user_data;
    if (mode == HUDI_BLUETOOTH_EVENT_USE_UART_POLL && inst->polling_enabled && !inst->event_polling)
    {
        _hudi_bluetooth_polling_start(inst);
    }

    _hudi_bluetooth_mutex_unlock();
    return ret;

}

int hudi_bluetooth_event_register(hudi_handle handle, hudi_bluetooth_cb func, void *user_data)
{
    int ret = hudi_bluetooth_event_register_by_mode(handle,func,user_data,HUDI_BLUETOOTH_EVENT_USE_UART_POLL);
    return ret;
}
int hudi_bluetooth_rx_polling_start_early(hudi_handle handle)
{
    int ret = 0;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid param \n");
        return -1;
    }
    _hudi_bluetooth_mutex_lock();
    if (inst->polling_enabled && !inst->event_polling)
    {
        ret = _hudi_bluetooth_polling_start(inst);
    }
    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_polling_enable_set(hudi_handle handle, int enabled)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open \n");
        return -1;
    }

    _hudi_bluetooth_mutex_lock();
    inst->polling_enabled = !!enabled;
    _hudi_bluetooth_mutex_unlock();

    return 0;
}

int hudi_bluetooth_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->rf_on)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->rf_on(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->rf_off)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->rf_off(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_bt_shutdown_ack(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->bt_shutdown_ack)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error (bt_shutdown_ack)\n");
        return ret;
    }
    _hudi_bluetooth_mutex_lock();
    ret = inst->module->bt_shutdown_ack(handle);
    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_scan_async(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->scan_async)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->scan_async(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_scan_abort(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->scan_abort)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->scan_abort(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_connect(hudi_handle handle, char *device_mac)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->connect)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->connect(handle, device_mac);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->disconnect)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->disconnect(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ignore(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->ignore)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ignore(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}


int hudi_bluetooth_volume_set(hudi_handle handle, int vol)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->volume_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->volume_set(handle, vol);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_volume_get(hudi_handle handle, int *vol)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->volume_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->volume_get(handle, vol);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_audio_input_ch_set(hudi_handle handle, hudi_bluetooth_audio_ch_e  ch)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->audio_input_ch_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->audio_input_ch_set(handle, ch);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_audio_input_ch_get(hudi_handle handle, hudi_bluetooth_audio_ch_e *ch)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->audio_input_ch_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->audio_input_ch_get(handle, ch);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_audio_output_ctrl(hudi_handle handle, hudi_bluetooth_audio_ctrl_e ctrl)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->audio_output_ctrl)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->audio_output_ctrl(handle, ctrl);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_mode_switch(hudi_handle handle, hudi_bluetooth_mode_e mode)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->mode_switch)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->mode_switch(handle, mode);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_mode_get(hudi_handle handle, hudi_bluetooth_mode_e *mode)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->mode_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->mode_get(handle, mode);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_status_get(hudi_handle handle, hudi_bluetooth_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->status_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->status_get(handle, status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_bt_on_stat_get(hudi_handle handle, uint8_t *on_stat)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->bt_on_stat_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error (bt_on_stat_get)\n");
        return ret;
    }
    _hudi_bluetooth_mutex_lock();
    ret = inst->module->bt_on_stat_get(handle, on_stat);
    _hudi_bluetooth_mutex_unlock();
    return ret;
}
int hudi_bluetooth_localname_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->localname_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->localname_set(handle, name);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_localname_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->localname_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->localname_get(handle, name);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_firmware_ver_get(hudi_handle handle, char *version)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->firmware_ver_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->firmware_ver_get(handle, version);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_extio_func_set(hudi_handle handle, int pinpad, hudi_bluetooth_extio_func_e func)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->extio_func_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->extio_func_set(handle, pinpad, func);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_extio_input(hudi_handle handle, int pinpad, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->extio_input)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->extio_input(handle, pinpad, value);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_extio_output(hudi_handle handle, int pinpad, int value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->extio_output)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->extio_output(handle, pinpad, value);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_extio_pwm_set(hudi_handle handle, int pinpad, int freq, int duty)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->extio_pwm_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->extio_pwm_set(handle, pinpad, freq, duty);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_standby_key_set(hudi_handle handle, int standby_key)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->standby_key_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->standby_key_set(handle, standby_key);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_standby_enter(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->standby_enter)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->standby_enter(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_reboot(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->reboot)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->reboot(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ir_usercode_set(hudi_handle handle, int ir_usercode)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->ir_usercode_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ir_usercode_set(handle, ir_usercode);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_signal_channel_set(hudi_handle handle, char *bitmap)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->signal_ch_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->signal_ch_set(handle, bitmap);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_signal_channel_get(hudi_handle handle, char *bitmap)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->signal_ch_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->signal_ch_get(handle, bitmap);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_extio_standby_status_set(hudi_handle handle, int pinpad, int value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->extio_standby_status_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->extio_standby_status_set(handle, pinpad, value);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_disc_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_disc_set(handle, disc_type);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_message_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_message_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_message_set(handle, hid_msg, size);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_message_set_async(hudi_handle handle, char *hid_msg, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_message_set_async)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_message_set_async(handle, hid_msg, size);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}


int hudi_bluetooth_hid_device_name_set(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_device_name_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_device_name_set(handle, name);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_device_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_device_name_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_device_name_get(handle, name);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_peer_info_get(hudi_handle handle, unsigned char mac[6], char *name, int name_len)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_peer_info_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();
    ret = inst->module->hid_peer_info_get(handle, mac, name, name_len);
    _hudi_bluetooth_mutex_unlock();
    return ret;
}
int hudi_bluetooth_hid_rf_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_rf_on)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_rf_on(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_rf_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_rf_off)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_rf_off(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_device_status_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_device_status_get(handle, status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_factory_set(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->factory_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->factory_set(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_device_delete(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_device_delete)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_device_delete(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_device_battery_level_get(hudi_handle handle, int *value)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_device_battery_level_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_device_battery_level_get(handle, value);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_hid_device_disconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->hid_device_disconnect)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->hid_device_disconnect(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_spp_write(hudi_handle handle, char *data, int size)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->spp_write)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->spp_write(handle, data, size);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_mac_addr_get(hudi_handle handle, char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->mac_addr_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->mac_addr_get(handle, addr);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_mac_addr_set(hudi_handle handle, const char *addr)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->mac_addr_set)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->mac_addr_set(handle, addr);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_host_name_get(hudi_handle handle, char *name)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->host_name_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->host_name_get(handle, name);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_host_mac_get(hudi_handle handle, char *mac)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->host_mac_get)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->host_mac_get(handle, mac);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_reconnect(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited || !inst->module || !inst->module->reconnect)
    {
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");
        return ret;
    }

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->reconnect(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;

}

#define CHECK_INST(inst,interface) do{\
if (!inst || !inst->inited || !inst->module || !inst->module->interface)\
    {\
        hudi_log(HUDI_LL_ERROR, "Bluetooth inst operation error \n");\
        return ret;\
    }\
}while(0)

int hudi_bluetooth_app_task_set(hudi_handle handle, hudi_bluetooth_app_task_e task)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, app_task_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->app_task_set(handle, task);

    _hudi_bluetooth_mutex_unlock();
    return ret;

}

int hudi_bluetooth_dac_set(hudi_handle handle, uint8_t dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, dac_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->dac_set(handle, dac);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_dac_get(hudi_handle handle, int* dac)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;

    CHECK_INST(inst, dac_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->dac_get(handle, dac);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_dial_back(hudi_handle handle, size_t len, const char* number)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, dial_back);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->dial_back(handle, len, number);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e *status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, call_status_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->call_status_get(handle, status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_call_answer(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, call_answer);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->call_answer(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_call_reject(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, call_reject);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->call_reject(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_report_music_track_detials_enabled_set(hudi_handle handle, bool enabled)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, report_music_track_detials_enabled_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->report_music_track_detials_enabled_set(handle, enabled);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_music_play_ctrl(hudi_handle handle, hudi_bluetooth_music_ctrl_e ctrl)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, music_play_ctrl);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->music_play_ctrl(handle, ctrl);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_key_music(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, key_music);
    _hudi_bluetooth_mutex_lock();
    ret = inst->module->key_music(handle);
    _hudi_bluetooth_mutex_unlock();
    return ret;
}
int hudi_bluetooth_fmtx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmtx_on_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmtx_on_set(handle, on);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmtx_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmtx_power_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmtx_power_set(handle, power);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmrx_on_set(hudi_handle handle, bool on)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmrx_on_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmrx_on_set(handle, on);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmrx_search(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmrx_search);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmrx_search(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmrx_dac_output_lr_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_output_way_e output_way)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmrx_dac_output_lr_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmrx_dac_output_lr_set(handle, output_way);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmrx_search_power_set(hudi_handle handle, uint8_t power)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmrx_search_power_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmrx_search_power_set(handle, power);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmrx_dac_eq_mode_set(hudi_handle handle, hudi_bluetooth_fmrx_dac_eq_mode_e mode)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmrx_dac_eq_mode_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmrx_dac_eq_mode_set(handle, mode);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_pbap_name_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, pbap_name_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->pbap_name_get(handle, l);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_pbap_part_get(hudi_handle handle, hudi_bluetooth_pbap_list_t* l)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, pbap_part_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->pbap_part_get(handle, l);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_phone_number_get(hudi_handle handle, hudi_bluetooth_phone_number_t** number)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, phone_number_get);

    _hudi_bluetooth_mutex_lock();

    inst->module->output_phone_number = number;

    ret = inst->module->phone_number_get(handle, number);

    inst->module->output_phone_number = NULL;

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmtx_frequency_set(hudi_handle handle, uint16_t frequency)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmtx_frequency_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmtx_frequency_set(handle, frequency);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmtx_frequency_get(hudi_handle handle, uint16_t* frequency)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmtx_frequency_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmtx_frequency_get(handle, frequency);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_fmrx_search_range_set(hudi_handle handle, uint16_t lower, uint16_t upper)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, fmrx_search_range_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->fmrx_search_range_set(handle, lower, upper);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_dtmf_send(hudi_handle handle, char ch)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, dtmf_send);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->dtmf_send(handle, ch);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_host_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, host_date_time_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->host_date_time_get(handle, date);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_soc_date_time_set(hudi_handle handle, const hudi_bluetooth_date_time_t* date)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, soc_date_time_set);

    if (date == NULL)
        return -1;

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->soc_date_time_set(handle, date);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_soc_date_time_get(hudi_handle handle, hudi_bluetooth_date_time_t* date)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, soc_date_time_get);

    if (date == NULL)
        return -1;

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->soc_date_time_get(handle, date);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_a2dp_playing_status_get(hudi_handle handle, hudi_bluetooth_a2dp_playing_status_e* status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, a2dp_playing_status_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->a2dp_playing_status_get(handle, status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_music_playing_time_get(hudi_handle handle, hudi_bluetooth_music_playing_time_t* time)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, music_playing_time_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->music_playing_time_get(handle, time);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_calling_sco_status_set(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, calling_sco_status_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->calling_sco_status_set(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_calling_sco_report_set(hudi_handle handle, int sco_status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, calling_sco_report_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->calling_sco_report_set(handle, sco_status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}
int hudi_bluetooth_calling_sco_status_get(hudi_handle handle, hudi_bluetooth_calling_sco_status_e* s)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, calling_sco_status_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->calling_sco_status_get(handle, s);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_pincode_set(hudi_handle handle, const hudi_bluetooth_pincode_t* p)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, pincode_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->pincode_set(handle, p);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_pincode_get(hudi_handle handle, hudi_bluetooth_pincode_t* p)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, pincode_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->pincode_get(handle, p);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_mute_set(hudi_handle handle, int status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, mute_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->mute_set(handle, status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_power_on(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, power_on);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->power_on(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_power_off(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, power_off);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->power_off(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_music_pos_get(hudi_handle handle, hudi_bluetooth_music_pos_t* pos)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, music_pos_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->music_pos_get(handle, pos);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_audio_path_set(hudi_handle handle, hudi_bluetooth_audio_path_e path)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, audio_path_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->audio_path_set(handle, path);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_audio_path_get(hudi_handle handle, hudi_bluetooth_audio_path_e* path)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, audio_path_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->audio_path_get(handle, path);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_backdet_get(hudi_handle handle, hudi_bluetooth_backdet_status_e* status)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, audio_path_get);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->backdet_get(handle, status);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ota_start(hudi_handle handle, uint32_t total_len)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, ota_start);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ota_start(handle, total_len);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ota_write(hudi_handle handle, const uint8_t *data, uint32_t len)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, ota_write);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ota_write(handle, data, len);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ota_end(hudi_handle handle, uint32_t* end_len, hudi_bluetooth_fot_error_e* error)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, ota_end);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ota_end(handle, end_len, error);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ota_abort(hudi_handle handle)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, ota_abort);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ota_abort(handle);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ota_upgrade(hudi_handle handle, const uint8_t *firmware, uint32_t len)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, ota_upgrade);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->ota_upgrade(handle, firmware, len);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}

int hudi_bluetooth_ota_progress(hudi_handle handle, uint32_t *sent, uint32_t *total, bool* in_progress)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, ota_progress);

    /* Don't use mutex here to avoid deadlock with ota_upgrade.
     * Reading g_ota_ctx fields is safe without lock since they are
     * updated atomically by the OTA transfer thread. */
    ret = inst->module->ota_progress(handle, sent, total, in_progress);

    return ret;
}

int hudi_bluetooth_rfcom_connect_mode_set(hudi_handle handle, hudi_bluetooth_rfcom_connect_mode_e mode)
{
    int ret = -1;
    hudi_bluetooth_instance_t* inst = (hudi_bluetooth_instance_t*)handle;
    CHECK_INST(inst, rfcom_connect_mode_set);

    _hudi_bluetooth_mutex_lock();

    ret = inst->module->rfcom_connect_mode_set(handle, mode);

    _hudi_bluetooth_mutex_unlock();
    return ret;
}