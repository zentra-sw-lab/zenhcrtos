#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <kernel/notify.h>
#include <linux/notifier.h>
#include <hcuapi/sys-blocking-notify.h>
#include <hcuapi/spidev.h>
#include <linux/mtd/mtd.h>
#include <nuttx/mtd/mtd.h>
#include <nuttx/fs/fs.h>
#include <linux/spi/spi-mem.h>

#include <hudi/hudi_com.h>
#include <hudi/hudi_flash.h>

#include "crc32.h"
#include <hcuapi/sci.h>
#include <sys/ioctl.h>
#include "hc_h51xx.h"
#include "hc_h51xx_preboot.h"
#include <hcuapi/gpio.h>


#define SYNC_WORD  0x60
#define SYNC_WORD_LEN  1
#define H51XX_READ_UID 0xd0
#define H51XX_WRITE_UIDKEY 0xE0


#define MAX_SHORT_FRAME_SIZE (5 + 64) /* 5 bytes header + 64 bytes payload */
#define MAX_SHORT_DATA_FRAME_SIZE 64

#define MAX_LONG_FRAME_SIZE (5 + 512)
#define MAX_LONG_DATA_FRAME_SIZE 512

#define HCAUTH_GPIO_H51XX_RST       PINPAD_B21
//#define HCAUTH_GPIO_H51XX_POWER       PINPAD_R08


int g_uartfd = -1;
static uint16_t Generate_CRC16(uint8_t* buf, uint16_t size)
{
    unsigned short wCRC = 0x0000;
    unsigned short wCPoly = 0x1021;
    unsigned char wChar = 0;

    while (size--)
    {
        wChar = *(buf++);
        wCRC ^= (wChar << 8);
        for (int i = 0; i < 8; i++)
        {
            if (wCRC & 0x8000)
                wCRC = (wCRC << 1) ^ wCPoly;
            else
                wCRC = wCRC << 1;
        }
    }

    return (wCRC);
}

static void mcu_reset(void)
{
    //gpio_configure(HCAUTH_GPIO_H51XX_POWER, GPIO_DIR_OUTPUT);
    //gpio_set_output(HCAUTH_GPIO_H51XX_POWER, 1);
    //usleep(10 * 1000);
    gpio_configure(HCAUTH_GPIO_H51XX_RST, GPIO_DIR_OUTPUT);
    gpio_set_output(HCAUTH_GPIO_H51XX_RST, 0);
    usleep(30 * 1000);
    gpio_set_output(HCAUTH_GPIO_H51XX_RST, 1);
    //gpio_set_output(HCAUTH_GPIO_H51XX_POWER, 0);
}

static uint16_t uart_recv_data_timeout(uint8_t *data, uint16_t rxlen, uint16_t ms)
{
    struct pollfd fds[1];
    nfds_t nfds = 1;
    uint8_t byte = 0;
    static int count = 0;
    int ret = 0;
    int poll_time = ms;
    uint16_t j = 0, len = 0;

    fds[0].fd = g_uartfd;
    fds[0].events  = POLLIN;
    fds[0].revents = 0;

    for (j = 0; j < rxlen; j++)
    {
        ret = poll(fds, nfds, poll_time);
        if ((ret > 0) && (fds[0].revents == POLLIN))
        {
            read(g_uartfd, &data[j], 1);
            len++;
        }
    }

    return len;
}

int hc_h51xx_uart_init(long cmd)
{
    struct sci_setting sci;

    if (g_uartfd>0){
		//printf("uart is opened\n");
        close(g_uartfd);
    }
	
    g_uartfd = open("/dev/uart1", O_RDWR);
    if (g_uartfd < 0){
        printf("open uart error %d\n", g_uartfd);
        return -101;
    }
	
    sci.parity_mode = PARITY_EVEN;
    sci.bits_mode = bits_mode_default;
    ioctl(g_uartfd, cmd, NULL);
    ioctl(g_uartfd, SCIIOC_SET_SETTING, &sci);

    if (cmd == SCIIOC_SET_BAUD_RATE_115200)
    {//uart0 base = 0xB8818300; uart1 base = 0xB8818600
        REG8_WRITE(0xB8818600 + 19, 0);
        REG8_WRITE(0xB8818600 + 20, 0x2A);
        REG8_WRITE(0xB8818600 + 21, 0);
    }

    usleep(1 * 1000);
    return 0;
}

int hc_h51xx_preboot_burn(void)
{
    int ret = 0;
    uint8_t i = 0;
    uint8_t Rxbuf[4] = {0};
    uint8_t tmpBuf[64] = {0};
    uint32_t addr = 0, h51xx_fw_Len = 0;
    uint16_t RxCRC = 0, dwCRC = 0, timeout_ms = 0, len = 0;
    uint8_t shortbuf[MAX_SHORT_FRAME_SIZE] = {0};

	printf("start burn preboot ...\n");
    ret = hc_h51xx_uart_init(SCIIOC_SET_BAUD_RATE_115200);
    if (ret != 0){
		printf("set uart 115200 fail ...\n");
        return ret;
    }

    do
    {
        mcu_reset();
        shortbuf[0] = SYNC_WORD;
        for (i = 0; i < 200; i++)
        {
            write(g_uartfd, shortbuf, SYNC_WORD_LEN);
            usleep(1 * 1000);
            uart_recv_data_timeout(Rxbuf, 1, 2);
            if (Rxbuf[0] == SYNC_WORD)
            {
                break;
            }
            usleep(1 * 1000);
        }
    }
    while (Rxbuf[0] != SYNC_WORD);

    h51xx_fw_Len = sizeof(h51xx_preboot);
    while (addr < h51xx_fw_Len)
    {
        shortbuf[0] = 0x40;
        shortbuf[1] = (uint8_t)(addr);
        shortbuf[2] = (uint8_t)(addr >> 8);
        shortbuf[3] = (uint8_t)(addr >> 16);
        shortbuf[4] = (uint8_t)(addr >> 24);

        memcpy(tmpBuf, &h51xx_preboot[addr], MAX_SHORT_DATA_FRAME_SIZE);
        dwCRC = Generate_CRC16(tmpBuf, MAX_SHORT_DATA_FRAME_SIZE);

        memcpy(&shortbuf[5], tmpBuf, MAX_SHORT_DATA_FRAME_SIZE);
        write(g_uartfd, shortbuf, MAX_SHORT_FRAME_SIZE);
        usleep(10 * 1000);
        if ((addr % 4096) == 0)
        {
            timeout_ms = 20;
        }
        else
        {
            timeout_ms = 10;
        }
        len = uart_recv_data_timeout(Rxbuf, 2, timeout_ms);
        if (len == 2)
        {
            RxCRC = ((uint16_t)Rxbuf[1] << 8) | (uint16_t)Rxbuf[0];
        }

        if (dwCRC != RxCRC)
        {
        	printf("preboot CRC fail\n");
            return -102;
        }
        addr += MAX_SHORT_DATA_FRAME_SIZE;
    }
    shortbuf[0] = 0x50;
    write(g_uartfd, shortbuf, 1);
    usleep(10 * 1000);

	printf("burn preboot success\n");

    return 0;
}

int hc_h51xx_data_burn(uint8_t *data, unsigned int datalen)
{
    uint32_t addr = 0;
    uint8_t Rxbuf[4] = {0}, retry = 0;
    uint8_t buf[MAX_LONG_FRAME_SIZE] = {0};
    uint16_t len = 0, dwCRC = 0, RxCRC = 0, timeout_ms = 0;

	if (hc_h51xx_uart_init(SCIIOC_SET_BAUD_RATE_1500000) != 0){
		printf("set uart 115200 fail ...\n");
		return -1;
	}

    while (addr < datalen)
    {
        buf[0] = 0x40;
        buf[1] = (uint8_t)(addr);
        buf[2] = (uint8_t)(addr >> 8);
        buf[3] = (uint8_t)(addr >> 16);
        buf[4] = (uint8_t)(addr >> 24);

        memcpy(&buf[5], &data[addr], MAX_LONG_DATA_FRAME_SIZE);
        dwCRC = Generate_CRC16(&buf[5], MAX_LONG_DATA_FRAME_SIZE);

        write(g_uartfd, buf, MAX_LONG_FRAME_SIZE);
        usleep(10 * 1000);
        if ((addr % 4096) == 0)
        {
            timeout_ms = 100;
        }
        else
        {
            timeout_ms = 50;
        }
        len = uart_recv_data_timeout(Rxbuf, 2, timeout_ms);
        if (len == 2)
        {
            RxCRC = ((uint16_t)Rxbuf[1] << 8) | (uint16_t)Rxbuf[0];
        }

        if (dwCRC != RxCRC)
        {
        	printf("firmware CRC fail\n");
            return -105;
        }

        addr += MAX_LONG_DATA_FRAME_SIZE;
    }
    buf[0] = 0x50;
    write(g_uartfd, buf, 1);
    usleep(5 * 1000);
    close(g_uartfd);
    g_uartfd = -1;

    return 0;
}


