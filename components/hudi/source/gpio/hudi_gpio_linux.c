/**
 * @file
 * @brief                hudi get/set the GPIO value
 * @par Copyright(c):    Hichip Semiconductor (c) 2024
 */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <stdbool.h> //bool
#include <dirent.h>
#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_gpio.h>

/*
* Linux GPIO commands by shell:
* 
* Create GPIO 8 node: 
*     "echo 8 > /sys/class/gpio/export"
* Set GPIO 8 for input: 
*     "echo in > /sys/class/gpio/gpio8/direction"
* Get GPIO 8 level: 
*     "cat /sys/class/gpio/gpio8/value"
* Set GPIO 8 for output: 
*     "echo out > /sys/class/gpio/gpio8/direction"
* Set GPIO 8 high level: 
*     "echo 1 /sys/class/gpio/gpio8/value"
* Delete GPIO 8 node: 
*     "echo 8 > /sys/class/gpio/unexport"
* 
*/
static void _hudi_gpio_active(pinpad_e padctl)
{
    int fd = -1;
    char str_buf[64] = {0};

    sprintf(str_buf, "/sys/class/gpio/gpio%d", padctl);
    if (0 != access(str_buf, F_OK))
    {
        // "echo 8 > /sys/class/gpio/export"
        fd = open("/sys/class/gpio/export", O_WRONLY);
        if (fd < 0)
        {
            hudi_log(HUDI_LL_ERROR, "open gpio error");
            return;
        }
        sprintf(str_buf, "%d", padctl);
        if (write(fd, str_buf, strlen(str_buf)) < 0)
        {
            hudi_log(HUDI_LL_ERROR, "write error");
        }
        close(fd);
        usleep(10*1000);
    }
}

int hudi_gpio_configure(pinpad_e padctl, hudi_gpio_pinset_t pinset)
{
    int fd = -1;
    int ret = -1;
    char str_buf[64] = {0};

    if (padctl == HUDI_INVALID_VALUE_32)
        return ret;

    _hudi_gpio_active(padctl);

    // "echo in > /sys/class/gpio/gpio8/direction"
    sprintf(str_buf, "/sys/class/gpio/gpio%d/direction", padctl);
    fd = open(str_buf, O_WRONLY);
    if (fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "open gpio error");
        return ret;
    }

    if (HUDI_GPIO_DIR_INPUT == pinset)
        sprintf(str_buf, "in");
    else if (HUDI_GPIO_DIR_OUTPUT == pinset)
        sprintf(str_buf, "out");

    if (write(fd, str_buf, strlen(str_buf)) < 0)
        hudi_log(HUDI_LL_ERROR, "write error");
    else
        ret = 0;

    close(fd);

    return ret;
}

void hudi_gpio_output_set(pinpad_e padctl, bool val)
{
    int fd = -1;
    char str_buf[64] = {0};

    if (padctl == HUDI_INVALID_VALUE_32)
        return;

    _hudi_gpio_active(padctl);

    // "echo 1 > /sys/class/gpio/gpio8/value"
    sprintf(str_buf, "/sys/class/gpio/gpio%d/value", padctl);
    fd = open(str_buf, O_WRONLY);
    if (fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "open gpio error");
        return;
    }

    if (val)
        sprintf(str_buf, "1");
    else
        sprintf(str_buf, "0");

    if (write(fd, str_buf, strlen(str_buf)) < 0)
    {
        hudi_log(HUDI_LL_ERROR, "write error");
    }
    close(fd);

    return;
}

int hudi_gpio_input_get(pinpad_e padctl)
{
    int fd = -1;
    int ret = -1;
    int value = -1;
    char buffer[16] = {0};
    char str_buf[64] = {0};

    if (padctl == HUDI_INVALID_VALUE_32)
        return ret;

    _hudi_gpio_active(padctl);
    //"cat /sys/class/gpio/gpio8/value"
    sprintf(str_buf, "/sys/class/gpio/gpio%d/value", padctl);
    fd = open(str_buf, O_RDWR);

    if (fd < 0){
        hudi_log(HUDI_LL_ERROR, "open gpio error");
        return value;
    }

    ret = read(fd, buffer, sizeof(buffer));
    if (ret > 0)
    {
        value = atoi(buffer);
    }
    close(fd);
    
    return value;
}

void hudi_gpio_close(pinpad_e padctl)
{
    int fd = -1;
    char str_buf[64] = {0};

    if (padctl == HUDI_INVALID_VALUE_32)
        return;

    //"echo 8 > /sys/class/gpio/unexport"
    fd = open("/sys/class/gpio/unexport", O_WRONLY);
    if (fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "open gpio error");
        return;
    }
    sprintf(str_buf, "%d", padctl);
    if (write(fd, str_buf, strlen(str_buf)) < 0)
    {
        hudi_log(HUDI_LL_ERROR, "write error");
    }
    close(fd);

    return;
}

