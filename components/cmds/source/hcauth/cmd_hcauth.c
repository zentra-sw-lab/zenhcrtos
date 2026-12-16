#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/delay.h>
#include <kernel/lib/console.h>

#include <libhcauth.h>

int hcauth_print(int argc, char * argv[])
{
    hcauth_feature_list_t list = {0};

    hcauth_feature_get(HCAUTH_FLASH_TYPE_NOR, 0, &list);

    printf("Feature List:\n");
    if (list.um_host)
    {
        printf("\tUM Host\n");
    }

    if (list.um_slave)
    {
        printf("\tUM Slave\n");
    }

    if (list.aircast)
    {
        printf("\tAirCast\n");
    }

    if (list.airp2p)
    {
        printf("\tAirP2P\n");
    }

    if (list.airp2p_nano)
    {
        printf("\tAirP2P-Nano\n");
    }

    if (list.dial)
    {
        printf("\tDIAL\n");
    }

    if (list.y2b)
    {
        printf("\tY2B\n");
    }

    if (list.hid)
    {
        printf("\tHID\n");
    }

    if (list.hid_multi)
    {
        printf("\tHID-M\n");
    }

    if (list.icar_wired)
    {
        printf("\tWired ICar\n");
    }

    if (list.icar_wireless)
    {
        printf("\tWireless ICar\n");
    }

    if (list.acar_wired)
    {
        printf("\tWired ACar\n");
    }

    if (list.acar_wireless)
    {
        printf("\tWireless ACar\n");
    }

    if (list.sing_bar)
    {
        printf("\tSing Bar\n");
    }

    if (list.isv_iptv)
    {
        printf("\tISV IPTV\n");
    }

    if (list.clf_wired)
    {
        printf("\tWired CLF\n");
    }

    if (list.clf_wireless)
    {
        printf("\tWireless CLF\n");
    }

    if (list.hicar_wired)
    {
        printf("\tWired HiCar\n");
    }

    if (list.hicar_wireless)
    {
        printf("\tWireless HiCar\n");
    }

    if (list.extscreen)
    {
        printf("\tExtScreen\n");
    }

    if (list.hcdrop)
    {
        printf("\tHCDrop\n");
    }

    return 0;
}

CONSOLE_CMD(hcauth, NULL, hcauth_print, CONSOLE_CMD_MODE_SELF, "hcauth verify")
