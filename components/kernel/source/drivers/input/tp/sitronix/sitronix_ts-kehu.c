/*
 * Sitronix Touchscreen Controller Driver
 *
 * Copyright (C) 2018 Sitronix Technology Co., Ltd.
 *  CT Chen <ct_chen@sitronix.com.tw>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include "sitronix_ts.h"
#include "sitronix_st7123.h"
#include <kernel/module.h>
#include <sys/unistd.h>
#include <errno.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/ld.h>
#include <kernel/drivers/input.h>
#include <hcuapi/input-event-codes.h>
#include <hcuapi/input.h>
#include <linux/jiffies.h>
#include <stdio.h>
#include <kernel/drivers/spi.h>
#include <nuttx/fs/fs.h>

#include <errno.h>
#include <kernel/drivers/spi.h>
#include <nuttx/fs/fs.h>
#include <hcuapi/spidev.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <kernel/lib/fdt_api.h>

#include <hcuapi/gpio.h>

#include <sys/types.h>
#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <stdint.h>
#include <hcuapi/i2c-master.h>
#include <freertos/semphr.h>


static int sitrinix_i2c_Read(struct hy46xx_ts_data *data, char *writebuf, int writelen, char *readbuf, int readlen)
{
    int ret;
    int fd;

    fd = open(data->i2c_devpath, O_RDWR);
    //fd = open("/dev/i2c2",O_RDWR);
    if (fd < 0)
    {
        return -1;
        printf("open i2c dev failed!!\n");
    }
    else
    {
        //  printf("open i2c dev success!!\n");
    }
#if 1
    if (writelen > 0)
    {
        struct i2c_transfer_s xfer_read;
        struct i2c_msg_s i2c_msg_read[2] = { 0 };

        i2c_msg_read[0].addr = (uint8_t)data->addr;
        i2c_msg_read[0].flags = 0x0;
        i2c_msg_read[0].buffer = writebuf;
        i2c_msg_read[0].length = writelen;

        i2c_msg_read[1].addr = (uint8_t)data->addr;
        i2c_msg_read[1].flags = 0x1;
        i2c_msg_read[1].buffer = readbuf;
        i2c_msg_read[1].length = readlen;

        xfer_read.msgv = i2c_msg_read;
        xfer_read.msgc = 2;

        ret = ioctl(fd, I2CIOC_TRANSFER, &xfer_read);

        if (ret < 0)
            dev_err(&client->dev, "f%s: i2c read error.\n", __func__);
    }

    else
    {
        struct i2c_transfer_s xfer_write;
        struct i2c_msg_s i2c_msg_write;

        i2c_msg_write.addr = (uint8_t)data->addr;
        i2c_msg_write.buffer = readbuf;
        i2c_msg_write.length = readlen;

        xfer_write.msgv = &i2c_msg_write;
        xfer_write.msgc = 1;

        ret = ioctl(fd, I2CIOC_TRANSFER, &xfer_write);
        if (ret < 0)
            dev_err(&client->dev, "%s:i2c read error.\n", __func__);
    }
#endif
    close(fd);

    return ret;
}

static int sitrinix_read_Touchdata(struct hy46xx_ts_data *data)
{
    struct ts_event *event = &data->event;
    unsigned char  buf[POINT_READ_BUF] = { 0 };
    int ret = -1;
    int i = 0;
    // unsigned char pointid = HY_MAX_ID;

    for (i = 0; i < POINT_READ_BUF; i++)
    {
        buf[i] = 0xff;
    }
    memset(event, 0, sizeof(struct ts_event));
    buf[0] = 0x00;
    buf[1] = 0x10;

//  printf("----start read touchdata----\n");

    ret = sitrinix_i2c_Read(data, buf, 2, buf, POINT_READ_BUF);
    if (ret < 0)
    {
        dev_err(&data->client->dev, "%s read touchdata failed.\n",
                __func__);
        return ret;
    }
#if 0
    for (i = 0; i < 9; i++)
    {
        printf("buf[%d]= 0x%x  ", i, buf[i]);
    }
#endif

//  printf("----read touchdata complate----\n");

    event->touch_point = 1;
    // for (i = 0; i < CFG_MAX_TOUCH_POINTS; i++) {
    //  pointid = (buf[HY_TOUCH_ID_POS + HY_TOUCH_STEP * i]) >> 4;
    //  if (pointid >= HY_MAX_ID)
    //      break;
    //  else{
    event->au16_x[0] = (unsigned short) (buf[HY_TOUCH_X_H_POS] & 0x0F) << 6 | (s16) buf[HY_TOUCH_X_L_POS];
    event->au16_y[0] = (unsigned short) (buf[HY_TOUCH_Y_H_POS] & 0x0F) << 6 | (s16) buf[HY_TOUCH_Y_L_POS];
    event->au8_touch_event[0] = buf[HY_TOUCH_EVENT_POS] >> 6;
    event->au8_finger_id[0] = (buf[HY_TOUCH_ID_POS]) >> 4;
    // }
#if 0
    printf("id=%d event=%d x=%d y=%d\n", event->au8_finger_id[0], event->au8_touch_event[0], event->au16_x[0], event->au16_y[0]);
#endif
    // }

    event->pressure = 0x05;

    if (buf[0] == 0x08) //-按下状态
    {
        input_mt_slot(data->input_dev, event->au8_finger_id[0]);
        input_report_abs(data->input_dev, ABS_MT_POSITION_X, event->au16_x[0]);
        input_report_abs(data->input_dev, ABS_MT_POSITION_Y, event->au16_y[0]);

        printf("report data success\n");
    }
    else
    {
        input_mt_slot(data->input_dev, event->au8_finger_id[0]);
        input_report_abs(data->input_dev, ABS_MT_TRACKING_ID, -1);
    }

    return 0;
}

void sitrinix_report_value(struct hy46xx_ts_data *data)
{
    struct ts_event *event = &data->event;
    int i;
    int uppoint = 0;
    for (i = 0; i < event->touch_point; i++)
    {
        if ((event->au16_x[i] < RESOLUTION_X) && (event->au16_y[i] < RESOLUTION_Y))
        {
            input_mt_slot(data->input_dev, event->au8_finger_id[i]);
            if (event->au8_touch_event[i] == 0 || event->au8_touch_event[i] == 2)
            {
                input_mt_report_slot_state(data->input_dev, MT_TOOL_FINGER, true);
                input_report_abs(data->input_dev, ABS_MT_TOUCH_MAJOR, event->pressure);
                input_report_abs(data->input_dev, ABS_MT_POSITION_X, event->au16_x[i]);
                input_report_abs(data->input_dev, ABS_MT_POSITION_Y, event->au16_y[i]);
            }
            else
            {
                uppoint++;
                input_mt_report_slot_state(data->input_dev, MT_TOOL_FINGER, false);
            }

        }
        else
        {
            input_mt_slot(data->input_dev, event->au8_finger_id[i]);
            input_mt_report_slot_state(data->input_dev, MT_TOOL_FINGER, false);
        }
#ifdef LINUX_OS
        input_mt_sync(data->input_dev);
#endif

        input_mt_sync_frame(data->input_dev);
        input_sync(data->input_dev);
    }

#if 0
    if (event->touch_point == uppoint)
        input_report_key(data->input_dev, BTN_TOUCH, 0);
    else
        input_report_key(data->input_dev, BTN_TOUCH, 1);

    input_sync(data->input_dev);
#endif

}


static void sitronix_work(void *param)
{
    struct hy46xx_ts_data *sitronix_ts = (struct hy46xx_ts_data*)param;

    sitrinix_read_Touchdata(sitronix_ts);
    //sitrinix_report_value(sitronix_ts);

    return;
}

static void sitronix_irq(uint32_t param)
{
    struct hy46xx_ts_data *sitronix_ts = (struct hy46xx_ts_data*)param;

    if (work_available(&sitronix_ts->work))
    {
        work_queue(HPWORK, &sitronix_ts->work, sitronix_work, (void *)sitronix_ts, 0);
    }
}

void sitronix_reset_tp(struct hy46xx_ts_data * param)
{
    gpio_set_output(param->reset, 0);
    usleep(10000);
    gpio_set_output(param->reset, 1);
    usleep(5000);
}



static int sitronix_ts_probe(void)
{
    int ret, np;
    gpio_pinset_t irq_pinset = GPIO_DIR_INPUT | GPIO_IRQ_FALLING;
    //gpio_pinset_t irq_pinset = GPIO_DIR_INPUT | GPIO_IRQ_RISING;
    struct hy46xx_ts_data *sitronix_ts;
    struct input_dev        *input_dev;

    sitronix_ts =  kzalloc(sizeof(*sitronix_ts), GFP_KERNEL);



    np = fdt_get_node_offset_by_path("/hcrtos/sitronix_ts");
    if (np < 0)
    {
        printf("no find sitronix_ts\n");
        ret = -ENOMEM;
    }
    else
    {
        printf("find sitronix_ts success!!\n");
    }

    if (fdt_get_property_u_32_index(np, "reset-gpio", 0, (u32 *)&sitronix_ts->reset))
        return -1;
    if (fdt_get_property_u_32_index(np, "irq-gpio", 0, (u32 *)&sitronix_ts->irq))
        return -1;
    if (fdt_get_property_u_32_index(np, "i2c-addr", 0, (u32 *)&sitronix_ts->addr))
        return -1;
    if (fdt_get_property_string_index(np, "i2c-devpath", 0, &sitronix_ts->i2c_devpath))
        return -1;

    gpio_configure(sitronix_ts->irq, irq_pinset);

    ret = gpio_irq_request(sitronix_ts->irq, sitronix_irq, (uint32_t)sitronix_ts);
    if (ret < 0)
    {
        printf("ERROR: gpio_irq_request() failed: %d\n", ret);
        goto err_probe;
    }
    gpio_irq_disable(sitronix_ts->irq);

    gpio_configure(sitronix_ts->reset, GPIO_DIR_OUTPUT);

    sitronix_reset_tp(sitronix_ts);
    usleep(200000);


    input_dev = input_allocate_device();

    input_dev->name = "sitronix_tp";
    __set_bit(EV_ABS, input_dev->evbit);
    __set_bit(EV_KEY, input_dev->evbit);
    __set_bit(BTN_TOUCH, input_dev->keybit);

    input_mt_init_slots(input_dev, CFG_MAX_TOUCH_POINTS, 0);
    input_set_abs_params(input_dev, ABS_MT_TOUCH_MAJOR, 0, 0XFF, 0, 0);
    input_set_abs_params(input_dev, ABS_MT_POSITION_X,  0, (RESOLUTION_X - 1), 0, 0);
    input_set_abs_params(input_dev, ABS_MT_POSITION_Y,  0, (RESOLUTION_Y - 1), 0, 0);

    sitronix_ts->input_dev = input_dev;
    ret = input_register_device(input_dev);


    gpio_irq_enable(sitronix_ts->irq);

//  sitrinix_read_Touchdata(sitronix_ts);

    return 0;


err_probe:
    return ret;
}


module_driver(hc_sitronix_driver, sitronix_ts_probe, NULL, 1)
