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

static const char help_init[] = "ab5301 classical bluetooth function test" ;

static int hudi_bluetooth_event_cb(hudi_handle handle, hudi_bluetooth_event_e event, void *arg, void *user_data)
{
    (void)handle;
    (void)arg;
    (void)user_data;
    printf("%s event: %d \n", __func__, event);

    if (event == HUDI_BLUETOOTH_EVT_SPP_RX_PACKET)
    {
        hudi_bluetooth_spp_packet_t *packet = (hudi_bluetooth_spp_packet_t*)arg;
        printf("SPP RX Buffer:");
        for (int i = 0 ; i < packet->len; i++)
        {
            printf("%02x ", (uint8_t)packet->data[i]);
        }
        printf("\n");
    }
    return 0;
}

static int hudi_bluetooth_handle_open_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    hudi_bluetooth_open(&g_bluetooth_handle);
    hudi_bluetooth_ab5301_attach(g_bluetooth_handle);
    hudi_bluetooth_event_register(g_bluetooth_handle, hudi_bluetooth_event_cb, NULL);

    return 0;
}

static int hudi_bluetooth_handle_close_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    hudi_bluetooth_close(g_bluetooth_handle);
    g_bluetooth_handle = NULL;
    return 0;
}



/* Setup bluetooth device rf onoff
 * usage : rf_onoff <onoff>  eg: rf_onoff 1
 */
static int hudi_bluetooth_rf_onoff_cb(int argc, char *argv[])
{
    (void)argc;
    int onoff = atoi(argv[1]);
    if (argc < 1)
    {
        printf("usage : rf_onoff <onoff> \n");
    }

    if (onoff)
    {
        hudi_bluetooth_rf_on(g_bluetooth_handle);
    }
    else
    {
        hudi_bluetooth_rf_off(g_bluetooth_handle);
    }

    return 0;
}

static int hudi_bluetooth_localname_get_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    char localname[32] = {0};

    hudi_bluetooth_localname_get(g_bluetooth_handle,localname);
    printf("localname : %s\n", localname);
    return 0;
}


/* carplay iap2 protocol test: when carplay connnect 2 iphone
* send iap2 data to iphone, iphone will response same data
* to spp rx buf
* */
char iap2[ ] = {0xFF, 0x55, 0x02, 0x00, 0xEE, 0x10};

static int hudi_bluetooth_spp_write_cb(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    hudi_bluetooth_spp_write(g_bluetooth_handle, iap2, sizeof(iap2));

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
    console_register_cmd(cmd, "rf_onff",  hudi_bluetooth_rf_onoff_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "localname_get",  hudi_bluetooth_localname_get_cb, CONSOLE_CMD_MODE_SELF, help_init);
    console_register_cmd(cmd, "spp_tx",  hudi_bluetooth_spp_write_cb, CONSOLE_CMD_MODE_SELF, help_init);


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
    console_init("Bluetooth_AB5301");

    bt_test_cmds_register(NULL);

    console_start();
    exit_console(0);
    return 0;

}


#else

static int hudi_bluetooth_entry(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return 0;
}

CONSOLE_CMD(hudi_bluetooth, NULL, hudi_bluetooth_entry, CONSOLE_CMD_MODE_SELF, "enter hudi bluetooth test")
CONSOLE_CMD(open, "hudi_bluetooth", hudi_bluetooth_handle_open_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(close, "hudi_bluetooth", hudi_bluetooth_handle_close_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(rf_onoff, "hudi_bluetooth", hudi_bluetooth_rf_onoff_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(localname_get, "hudi_bluetooth", hudi_bluetooth_localname_get_cb, CONSOLE_CMD_MODE_SELF, help_init)
CONSOLE_CMD(spp_tx, "hudi_bluetooth", hudi_bluetooth_spp_write_cb, CONSOLE_CMD_MODE_SELF, help_init)





#endif

