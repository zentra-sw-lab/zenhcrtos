#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <getopt.h>
#include <kernel/lib/console.h>
#include <pthread.h>
#include <string.h>
#include <uapi/linux/wireless.h>
#include <wpa_ctrl.h>
#include <errno.h>
#include <hcuapi/wireless_priv.h>

extern int iw_main(int argc, char **argv);
#if 0
int genl_ctrl_list_main(int argc, char *argv[]);
static int genl_ctrl_list(int argc, char **argv)
{
    genl_ctrl_list_main(argc, argv);
    return 0;
}
#endif

static int iw_cmd(int argc, char **argv)
{
    iw_main(argc, argv);
    return 0;
}

CONSOLE_CMD(iw, "wifi", iw_cmd, CONSOLE_CMD_MODE_SELF, "iw commands")
