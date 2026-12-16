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
#include <hcuapi/gpio.h>

int hudi_gpio_configure(pinpad_e padctl, hudi_gpio_pinset_t pinset)
{
    if (pinset == HUDI_GPIO_DIR_INPUT)
        return gpio_configure(padctl, GPIO_DIR_INPUT);
    else if (pinset == HUDI_GPIO_DIR_OUTPUT)
        return gpio_configure(padctl, GPIO_DIR_OUTPUT);
}

void hudi_gpio_output_set(pinpad_e padctl, bool val)
{
    gpio_set_output(padctl, val);
}

int hudi_gpio_input_get(pinpad_e padctl)
{
    return gpio_get_input(padctl);
}

