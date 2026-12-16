#include <stdlib.h>
//#include <poll.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <stdint.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <string.h>
#include <hcuapi/sci.h>
#include <time.h>
#include "hudi/hudi_bluetooth.h"
//#include "hidalgo/hccast_hid.h"

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/completion.h>
#include <hcuapi/gpio.h>
#include <generated/br2_autoconf.h>
#include <hcuapi/input.h>
#else
#include <termios.h>
#include <signal.h>
#include "console.h"
#include <autoconf.h>
#include <linux/input.h>
#endif

static hudi_handle g_bluetooth_handle = NULL;

/* static const char help_init[] = "The SOC platform can simulate the device as a specific Ble HID device through configuration, \
                                such as a touch screen, mouse, keyboard, selfie stick (multifunctional button), etc. \
                                The mobile phone is connected to the Ble HID device, and the SOC platform can respond to Ble HID device\
                                related functions by sending specific Ble HID device data" ; */
static const char help_init[] = "";

uint8_t mouse_hid_message[] =
{
    0x01,
    0x08, 0x04, 0x00, 0x00
};

uint8_t keyboard_hid_message[] =
{
    0x02,
    0x00, 0x00, 0x04, 0x00,
    0x00, 0x00, 0x00, 0x00
};

uint8_t kbd_mouse_hid_message[] =
{
    0x02,
    0x00, 0x00, 0x04, 0x00,
    0x00, 0x00, 0x00, 0x00
};

uint8_t tp_mouse_hid_message[] =
{
    0x03,
    0x00, 0xde, 0x06, 0x20, 0x04
};

uint8_t tp_normal_hid_message[51] =
{
    0x04,
    0x03, 0x01, 0x5a, 0x02, 0x00, 0x01, 0x01, 0x00, 0x01, 0x00,
    0x03, 0x02, 0x5a, 0x02, 0x00, 0x02, 0x01, 0x00, 0x01, 0x00,
    0x03, 0x03, 0x5a, 0x02, 0x00, 0x03, 0x01, 0x00, 0x01, 0x00,
    0x03, 0x04, 0x5a, 0x02, 0x00, 0x04, 0x01, 0x00, 0x01, 0x00,
    0x03, 0x05, 0x5a, 0x02, 0x00, 0x05, 0x01, 0x00, 0x01, 0x00

};

/*
* func key hid report map :
* total 24 bits(3 bytes)
*
* byte 1 :
* bit0 ~ 7: report ID (0x2)
*
* byte 2 ~ 3:
* bit 0: Quit
* bit 1: Help
* bit 2: Volume Down
* bit 3: Volume Up
* bit 4: Tracking Decrement
* bit 5: tracking Increment
* bit 6: Scan Previous Track
* bit 7: Scan Next Track
* bit 8: Pause
* bit 9: Play
* bit 10 ~ 15: Reserve
*/
uint8_t func_key_hid_press_message[] =
{
    0x02, 
    0x08, 0x00
};

uint8_t func_key_hid_release_message[] =
{
    0x02, 
    0x00, 0x00
};

// static int hudi_bluetooth_event_cb(hudi_handle handle, hudi_bluetooth_event_e event, void *arg, void *user_data)
// {
//     (void)handle;
//     (void)arg;
//     (void)user_data;
//     printf("%s event: %d args: %d \n", __func__, event, (int)arg);
//     return 0;
// }

static int hudi_bluetooth_handle_open_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    hudi_bluetooth_open(&g_bluetooth_handle);
    hudi_bluetooth_ac632gx_attach(g_bluetooth_handle);
    // hudi_bluetooth_event_register(g_bluetooth_handle, hudi_bluetooth_event_cb, NULL);

    hudi_bluetooth_hid_rf_on(g_bluetooth_handle);

    return 0;
}

static int hudi_bluetooth_handle_close_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    hudi_bluetooth_hid_rf_off(g_bluetooth_handle);
    hudi_bluetooth_close(g_bluetooth_handle);
    g_bluetooth_handle = NULL;
    return 0;
}


/* ble hid device simulate configuration as mouse or other hid device
 * usage : hid_disc <hid_type>  eg: hid_disc 1
 * hid_type :
 * HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE = 1,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI,
 */
static int hudi_bluetooth_hid_disc_set_cb(int argc, char *argv[])
{
    int ret = -1;
    int hid_type = atoi(argv[1]);
    if (argc < 1)
    {
        printf("usage : hid_disc <hid_type>\n");
    }

    ret = hudi_bluetooth_hid_disc_set(g_bluetooth_handle, hid_type);

    return ret;
}


/* Configure to send corresponding HID device reports
 * usage : hid_msg <hid_type>  eg: hid_msg 1
 * hid_type :
 * HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE = 1,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP,
 * HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI,
 */
static int hudi_bluetooth_hid_msg_set_cb(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: %s <hex_byte1> [hex_byte2] ...\n", argv[0]);
        return -1;
    }

    int len = argc - 1;
    uint8_t *hid_report = malloc(len);
    if (!hid_report) {
        perror("malloc");
        return -1;
    }

    for (int i = 0; i < len; i++) {
        char *endptr;
        long val = strtol(argv[1 + i], &endptr, 16); // base 16

        if (endptr == argv[1 + i] || *endptr != '\0' || val < 0 || val > 0xFF) {
            printf("Invalid hex byte: %s\n", argv[1 + i]);
            free(hid_report);
            return -1;
        }
        hid_report[i] = (uint8_t)val;
    }

    int ret = hudi_bluetooth_hid_message_set(g_bluetooth_handle, (char *)hid_report, len);
    free(hid_report);

    return ret;
}

/* Setup corresponding HID device name
 * usage : hid_name_set <name>  eg: hid_name_set hc_mouse
 */
static int hudi_bluetooth_hid_device_name_set_cb(int argc, char *argv[])
{
    int ret = -1;
    char hid_name[32] = {0};
    if (argc < 1)
    {
        printf("usage : hid_name_set <hid_name>\n");
    }

    memcpy(hid_name, argv[1], 32);

    ret = hudi_bluetooth_hid_device_name_set(g_bluetooth_handle, hid_name);

    return ret;
}

/* Get corresponding HID device name
 * usage : hid_name_get
 */
static int hudi_bluetooth_hid_device_name_get_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    int ret = -1;
    char hid_name[32] = {0};

    ret = hudi_bluetooth_hid_device_name_get(g_bluetooth_handle, hid_name);

    printf("ble device name: %s \n", hid_name);

    return ret;
}

/* Get corresponding HID device name device status
 * usage : hid_status_get
 */
static int hudi_bluetooth_hid_device_status_get_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    int ret = -1;
    hudi_bluetooth_hid_device_status_e sta;

    ret = hudi_bluetooth_hid_device_status_get(g_bluetooth_handle, &sta);

    printf("ble device status: %d \n", sta);

    return ret;
}

/* Get bluetooth firmware version
 * usage : hid_fw_get
 */
static int hudi_bluetooth_hid_fw_get_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    int ret = -1;
    char fw_ver[32] = {0};

    ret = hudi_bluetooth_firmware_ver_get(g_bluetooth_handle, fw_ver);

    printf("ble fw ver: %s \n", fw_ver);

    return ret;
}

/* Setup ble hid device rf onoff
 * usage : hid_rf_onoff <onoff>  eg: hid_rf_onoff 1
 */
static int hudi_bluetooth_hid_rf_onoff_cb(int argc, char *argv[])
{
    (void)argc;
    int onoff = atoi(argv[1]);
    if (argc < 1)
    {
        printf("usage : hid_rf_onoff <onoff> \n");
    }

    if (onoff)
    {
        hudi_bluetooth_hid_rf_on(g_bluetooth_handle);
    }
    else
    {
        hudi_bluetooth_hid_rf_off(g_bluetooth_handle);
    }

    return 0;
}

/* Factory setting hid device configure
 * usage : hid_factory_set
 */
static int hudi_bluetooth_hid_factory_set_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    hudi_bluetooth_factory_set(g_bluetooth_handle);
    return 0;
}

/* Disconnect and delete hid device pair
 * usage : hid_device_delete
 */
static int hudi_bluetooth_hid_device_delete_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    hudi_bluetooth_hid_device_delete(g_bluetooth_handle);
    return 0;
}

/* Get hid device battery level
 * usage : hid_device_battery_get
 */
static int hudi_bluetooth_hid_device_battery_get_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    int value = -1;
    hudi_bluetooth_hid_device_battery_level_get(g_bluetooth_handle, &value);
    printf("hid_device battery level : %d \n", value);
    return 0;
}


#ifdef __linux__

static struct termios stored_settings;
static void exit_console(int signo)
{
    printf("%s(), signo:%d\n", __func__, signo);
    tcsetattr (0, TCSANOW, &stored_settings);
    exit(0);
}

static void bt_test_cmds_register(struct console_cmd *cmd)
{
    console_register_cmd(cmd, "open", hudi_bluetooth_handle_open_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "close",  hudi_bluetooth_handle_close_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_disc", hudi_bluetooth_hid_disc_set_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_msg", hudi_bluetooth_hid_msg_set_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_name_set",  hudi_bluetooth_hid_device_name_set_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_name_get",  hudi_bluetooth_hid_device_name_get_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_status_get",  hudi_bluetooth_hid_device_status_get_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_fw_get",  hudi_bluetooth_hid_fw_get_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "hid_rf_onoff",  hudi_bluetooth_hid_rf_onoff_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "bluetooth_hid", hudi_bluetooth_hid_factory_set_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "bluetooth_hid", hudi_bluetooth_hid_device_delete_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "bluetooth_hid", hudi_bluetooth_hid_device_battery_get_cb, CONSOLE_CMD_MODE_SELF, help_init);


}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    struct termios new_settings;

    tcgetattr(0, &stored_settings);
    new_settings = stored_settings;
    //new_settings.c_lflag &= ~(ICANON | ECHO | ISIG);
    new_settings.c_lflag &= ~(ICANON | ECHO);
    new_settings.c_cc[VTIME] = 0;
    new_settings.c_cc[VMIN] = 1;
    tcsetattr(0, TCSANOW, &new_settings);

    signal(SIGTERM, exit_console);
    signal(SIGINT, exit_console);
    signal(SIGSEGV, exit_console);
    signal(SIGBUS, exit_console);
    console_init("bluetooth_hid");

    bt_test_cmds_register(NULL);

    console_start();
    exit_console(0);
    return 0;

}


#else

static int hudi_bluetooth_hid_entry(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return 0;
}

CONSOLE_CMD(bluetooth_hid, NULL, hudi_bluetooth_hid_entry, CONSOLE_CMD_MODE_SELF, "enter hudi bluetooth test")
CONSOLE_CMD(open, "bluetooth_hid", hudi_bluetooth_handle_open_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(close, "bluetooth_hid", hudi_bluetooth_handle_close_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_disc, "bluetooth_hid", hudi_bluetooth_hid_disc_set_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_msg, "bluetooth_hid", hudi_bluetooth_hid_msg_set_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_name_set, "bluetooth_hid", hudi_bluetooth_hid_device_name_set_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_name_get, "bluetooth_hid", hudi_bluetooth_hid_device_name_get_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_status_get, "bluetooth_hid", hudi_bluetooth_hid_device_status_get_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_fw_get, "bluetooth_hid", hudi_bluetooth_hid_fw_get_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_rf_onoff, "bluetooth_hid", hudi_bluetooth_hid_rf_onoff_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_factory_set, "bluetooth_hid", hudi_bluetooth_hid_factory_set_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_device_delete, "bluetooth_hid", hudi_bluetooth_hid_device_delete_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(hid_device_battery_get, "bluetooth_hid", hudi_bluetooth_hid_device_battery_get_cb, CONSOLE_CMD_MODE_SELF, help_init)




#endif

