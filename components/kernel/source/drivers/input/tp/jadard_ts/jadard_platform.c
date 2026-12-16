#include "jadard_platform.h"

extern struct jadard_ts_data *pjadard_ts_data;
extern struct jadard_ic_data *pjadard_ic_data;

#ifdef CONFIG_JD_HID
extern struct jadard_i2c_hid *ihid;
#endif

static int i2c_transfer(const char *i2c_devpath, struct i2c_msg_s *msgs, int num)
{
	int fd = 0;
	int ret = 0;
	int retry = 3;

	struct i2c_transfer_s xfer;
	xfer.msgv = msgs;
	xfer.msgc = num;

	fd = open(i2c_devpath, O_RDWR);

	while (retry--) {
		ret = ioctl(fd, I2CIOC_TRANSFER, &xfer);
		if (ret < 0) {
			continue;
		}
		break;
	}

	close(fd);

	return ret;
}

int jadard_dev_set(struct jadard_ts_data *ts)
{
    ts->input_dev = input_allocate_device();

    if (ts->input_dev == NULL) {
        JD_E("%s: Failed to allocate input device\n", __func__);
        return -ENOMEM;
    }
    ts->input_dev->name = "jadard-tp";

    if (pjadard_ic_data->JD_STYLUS_EN) {
        ts->stylus_dev = input_allocate_device();

        if (ts->stylus_dev == NULL) {
            JD_E("%s: Failed to allocate input stylus_dev\n", __func__);
            input_free_device(ts->input_dev);
            return -ENOMEM;
        }
        ts->stylus_dev->name = "jadard-stylus";
    }

    return 0;
}

int jadard_input_register_device(struct input_dev *input_dev)
{
    return input_register_device(input_dev);
}

int jadard_parse_dt(struct jadard_ts_data *ts,
                    struct jadard_platform_data *pdata)
{
    int coords_size = 2;
    uint32_t coords[4] = {0};
    uint32_t ret, data;
    int np = ts->np;
    int dt = ts->np;

    ret = of_property_read_u32(dt, "jadard,panel-max-points", (u32*)&data);
    pjadard_ic_data->JD_MAX_PT = (!ret ? data : 5);
    ret = of_property_read_u32(dt, "jadard,int-is-edge", (u32*)&data);
    pjadard_ic_data->JD_INT_EDGE = (!ret ? (data > 0 ? true : false) : true);
    ret = of_property_read_u32(dt, "jadard,stylus", (u32*)&data);
    pjadard_ic_data->JD_STYLUS_EN = (!ret ? (data > 0 ? true : false) : false);

    JD_I("DT:MAX_PT = %d, INT_IS_EDGE = %d, STYLUS_EN = %d\n", pjadard_ic_data->JD_MAX_PT,
        pjadard_ic_data->JD_INT_EDGE, pjadard_ic_data->JD_STYLUS_EN);

    if (of_property_read_u32_array(dt, "jadard,panel-sense-nums", (u32*)coords, coords_size) == 0) {
        pjadard_ic_data->JD_X_NUM = coords[0];
        pjadard_ic_data->JD_Y_NUM = coords[1];
        JD_I("DT:panel-sense-num = %d, %d\n",
            pjadard_ic_data->JD_X_NUM, pjadard_ic_data->JD_Y_NUM);
    }else{
	    pjadard_ic_data->JD_X_NUM = 18;
	    pjadard_ic_data->JD_Y_NUM = 32;
	    JD_I("DT:panel-sense-num = %d, %d\n",
			    pjadard_ic_data->JD_X_NUM, pjadard_ic_data->JD_Y_NUM);
    }

    coords_size = 4;
    if (of_property_read_u32_array(dt, "jadard,panel-coords", (u32*)coords, coords_size) == 0) {
        pdata->abs_x_min = coords[0];
        pdata->abs_x_max = coords[1];
        pdata->abs_y_min = coords[2];
        pdata->abs_y_max = coords[3];
        pjadard_ic_data->JD_X_RES = pdata->abs_x_max;
        pjadard_ic_data->JD_Y_RES = pdata->abs_y_max;

        JD_I("DT:panel-coords = %d, %d, %d, %d\n", pdata->abs_x_min,
            pdata->abs_x_max, pdata->abs_y_min, pdata->abs_y_max);
    }else{
        pdata->abs_x_min = 0;
        pdata->abs_x_max = 720;
        pdata->abs_y_min = 0;
        pdata->abs_y_max = 1280;
        pjadard_ic_data->JD_X_RES = pdata->abs_x_max;
        pjadard_ic_data->JD_Y_RES = pdata->abs_y_max;

        JD_I("DT:panel-coords = %d, %d, %d, %d\n", pdata->abs_x_min,
            pdata->abs_x_max, pdata->abs_y_min, pdata->abs_y_max);
    }

    if (fdt_get_property_string_index(np, "i2c-devpath", 0, &pjadard_ts_data->client->adapter))
	    return -ENODEV;

    if (fdt_get_property_u_32_index(np, "reg", 0, (u32 *)&pjadard_ts_data->client->addr))
	    return -ENODEV;

    fdt_get_property_u_32_index(np, "jadard,irq-gpio", 0, &pdata->gpio_irq);
    if (!gpio_is_valid(pdata->gpio_irq)) {
        JD_I("DT:gpio_irq value is not valid\n");
    }

    fdt_get_property_u_32_index(np, "jadard,rst-gpio", 0, &pdata->gpio_reset);
    if (!gpio_is_valid(pdata->gpio_reset)) {
        JD_I("DT:gpio_rst value is not valid\n");
    }

    JD_I("DT:gpio_irq = %d, gpio_rst = %d\n", pdata->gpio_irq, pdata->gpio_reset);

    return 0;
}

#ifdef CONFIG_JD_HID
int jadard_bus_read_single(uint8_t *data, uint16_t data_len, uint8_t toRetry)
{
    int retry;
    struct i2c_client *client = pjadard_ts_data->client;
    struct i2c_msg msg[] = {
        {
            .addr = client->addr,
            .flags = client->flags & I2C_M_TEN,
            .flags = client->flags | I2C_M_RD,
            .len = data_len,
            .buf = data,
        }
    };

    mutex_lock(&pjadard_ts_data->rw_lock);

    for (retry = 0; retry < toRetry; retry++) {
        if (i2c_transfer(client->adapter, msg, 1) == 1)
            break;

        msleep(10);
    }

    if (retry == toRetry) {
        JD_E("%s: i2c_read_block retry over %d\n",
          __func__, toRetry);
        mutex_unlock(&pjadard_ts_data->rw_lock);
        return -EIO;
    }

    mutex_unlock(&pjadard_ts_data->rw_lock);
    return 0;
}
#endif

int jadard_bus_read(uint8_t *cmd, uint8_t cmd_len, uint8_t *data, uint32_t data_len, uint8_t toRetry)
{
    int retry;
    struct i2c_client *client = pjadard_ts_data->client;
    struct i2c_msg_s msg[] = {
        {
            .addr = client->addr,
            .flags = 0,
            .length = cmd_len,
            .buffer = cmd,
        },
        {
            .addr = client->addr,
            .flags = I2C_M_RD,
            .length = data_len,
            .buffer = data,
        }
    };

    mutex_lock(&pjadard_ts_data->rw_lock);

    for (retry = 0; retry < toRetry; retry++) {
        if (i2c_transfer(client->adapter, msg, 2) == 2)
            break;

        msleep(10);
    }

    if (retry == toRetry) {
        JD_E("%s: i2c_read_block retry over %d\n",
          __func__, toRetry);
        mutex_unlock(&pjadard_ts_data->rw_lock);
        return -EIO;
    }

    mutex_unlock(&pjadard_ts_data->rw_lock);
    return 0;
}

int jadard_bus_write(uint8_t *cmd, uint8_t cmd_len, uint8_t *data, uint32_t data_len, uint8_t toRetry)
{
    int retry;
    uint8_t *buf = NULL;
    struct i2c_client *client = pjadard_ts_data->client;
    struct i2c_msg_s msg;

    mutex_lock(&pjadard_ts_data->rw_lock);

    buf = kzalloc((cmd_len + data_len) * sizeof(uint8_t), GFP_KERNEL);
    if (buf == NULL) {
        JD_E("%s: Memory alloc fail\n", __func__);
        mutex_unlock(&pjadard_ts_data->rw_lock);
        return -ENOMEM;
    }

    memset(&msg, 0, sizeof(struct i2c_msg));
    /* Set I2C packet info. */
    msg.addr = client->addr;
    msg.flags = 0;
    msg.length = cmd_len + data_len;
    msg.buffer = buf;

    memcpy(buf, cmd, cmd_len);
    memcpy(buf + cmd_len, data, data_len);

    for (retry = 0; retry < toRetry; retry++) {
        if (i2c_transfer(client->adapter, &msg, 1) == 1)
            break;

        msleep(10);
    }

    if (retry == toRetry) {
        JD_E("%s: i2c_write_block retry over %d\n",
          __func__, toRetry);
        kfree(buf);
        mutex_unlock(&pjadard_ts_data->rw_lock);
        return -EIO;
    }

    kfree(buf);
    mutex_unlock(&pjadard_ts_data->rw_lock);
    return 0;
}

void jadard_int_enable(bool enable)
{
    int irqnum = pjadard_ts_data->client->irq;
    unsigned long irqflags = 0;

    spin_lock_irqsave(&pjadard_ts_data->irq_active, irqflags);

    if (enable && (pjadard_ts_data->irq_enabled == 0)) {
        gpio_irq_enable(irqnum);
        pjadard_ts_data->irq_enabled = 1;
    } else if ((!enable) && (pjadard_ts_data->irq_enabled == 1)) {
        gpio_irq_disable(irqnum);
        pjadard_ts_data->irq_enabled = 0;
    }

    JD_I("irq_enable = %d\n", pjadard_ts_data->irq_enabled);
    spin_unlock_irqrestore(&pjadard_ts_data->irq_active, irqflags);
}

void jadard_gpio_set_value(int pin_num, uint8_t value)
{
    gpio_set_output(pin_num, value);
}

#if defined(CONFIG_JD_DB)
static int jadard_regulator_configure(struct jadard_platform_data *pdata)
{
    int retval;
    struct i2c_client *client = pjadard_ts_data->client;
    pdata->vcc_dig = regulator_get(&client->dev, "vdd");

    if (IS_ERR(pdata->vcc_dig)) {
        JD_E("%s: Failed to get regulator vdd\n",
          __func__);
        retval = PTR_ERR(pdata->vcc_dig);
        return retval;
    }

    pdata->vcc_ana = regulator_get(&client->dev, "avdd");

    if (IS_ERR(pdata->vcc_ana)) {
        JD_E("%s: Failed to get regulator avdd\n",
          __func__);
        retval = PTR_ERR(pdata->vcc_ana);
        regulator_put(pdata->vcc_ana);
        return retval;
    }

    return 0;
};

static int jadard_power_on(struct jadard_platform_data *pdata, bool on)
{
    int retval;

    if (on) {
        retval = regulator_enable(pdata->vcc_dig);

        if (retval) {
            JD_E("%s: Failed to enable regulator vdd\n",
              __func__);
            return retval;
        }

        msleep(100);
        retval = regulator_enable(pdata->vcc_ana);

        if (retval) {
            JD_E("%s: Failed to enable regulator avdd\n",
              __func__);
            regulator_disable(pdata->vcc_dig);
            return retval;
        }
    } else {
        regulator_disable(pdata->vcc_dig);
        regulator_disable(pdata->vcc_ana);
    }

    return 0;
}

int jadard_gpio_power_config(struct jadard_platform_data *pdata)
{
    int error;
    struct i2c_client *client = pjadard_ts_data->client;

    error = jadard_regulator_configure(pdata);
    if (error) {
        JD_E("Failed to intialize hardware\n");
        goto err_regulator_not_on;
    }

#ifdef JD_RST_PIN_FUNC
    if (gpio_is_valid(pdata->gpio_reset)) {
        error = gpio_request(pdata->gpio_reset, "jadard_reset_gpio");

        if (error) {
            JD_E("unable to request rst-gpio [%d]\n", pdata->gpio_reset);
            goto err_regulator_on;
        }

        error = gpio_direction_output(pdata->gpio_reset, 0);
        if (error) {
            JD_E("unable to set direction for rst-gpio [%d]\n", pdata->gpio_reset);
            goto err_gpio_reset_req;
        }
    } else {
        JD_E("rst-gpio [%d] is not valid\n", pdata->gpio_reset);
        goto err_regulator_on;
    }
#endif

    error = jadard_power_on(pdata, true);
    if (error) {
        JD_E("Failed to power on hardware\n");
        goto err_gpio_reset_req;
    }

    if (gpio_is_valid(pdata->gpio_irq)) {
        error = gpio_request(pdata->gpio_irq, "jadard_gpio_irq");

        if (error) {
            JD_E("unable to request irq-gpio [%d]\n", pdata->gpio_irq);
            goto err_power_on;
        }

        error = gpio_direction_input(pdata->gpio_irq);
        if (error) {
            JD_E("unable to set direction for irq-gpio [%d]\n", pdata->gpio_irq);
            goto err_gpio_irq_req;
        }

        client->irq = pdata->gpio_irq;
        pjadard_ts_data->jd_irq = (int)client->irq;
    } else {
        JD_E("irq-gpio [%d] is not valid\n", pdata->gpio_irq);
        goto err_power_on;
    }

    msleep(20);
#ifdef JD_RST_PIN_FUNC
    if (gpio_is_valid(pdata->gpio_reset)) {
        error = gpio_direction_output(pdata->gpio_reset, 1);

        if (error) {
            JD_E("unable to set direction for rst-gpio [%d]\n", pdata->gpio_reset);
            goto err_gpio_irq_req;
        }
        gpio_free(pdata->gpio_reset);
    } else {
        JD_E("rst-gpio [%d] is not valid\n", pdata->gpio_reset);
        goto err_gpio_irq_req;
    }
#endif

    return 0;

err_gpio_irq_req:
    if (gpio_is_valid(pdata->gpio_irq))
        gpio_free(pdata->gpio_irq);

err_power_on:
    jadard_power_on(pdata, false);
err_gpio_reset_req:
#ifdef JD_RST_PIN_FUNC
    if (gpio_is_valid(pdata->gpio_reset))
        gpio_free(pdata->gpio_reset);

err_regulator_on:
#endif
err_regulator_not_on:

    return error;
}

void jadard_gpio_power_deconfig(struct jadard_platform_data *pdata)
{
    /* Only QCOM DB platform using */
}

#else
int jadard_gpio_power_config(struct jadard_platform_data *pdata)
{
    int error = 0;
    struct i2c_client *client = pjadard_ts_data->client;

#ifdef JD_RST_PIN_FUNC
    if (gpio_is_valid(pdata->gpio_reset)) {
//        error = gpio_request(pdata->gpio_reset, "jadard_reset_gpio");
//        if (error) {
//            JD_E("unable to request rst-gpio [%d]\n", pdata->gpio_reset);
//            return error;
//        }

	gpio_configure(pdata->gpio_reset, GPIO_DIR_OUTPUT);
        gpio_set_output(pdata->gpio_reset, 0);
        if (error) {
            JD_E("unable to set direction for rst-gpio [%d]\n", pdata->gpio_reset);
//            gpio_free(pdata->gpio_reset);
            return error;
        }
    } else {
        JD_E("rst-gpio [%d] is not valid\n", pdata->gpio_reset);
        return error;
    }
#endif

    if (gpio_is_valid(pdata->gpio_irq)) {
#if 0
        error = gpio_request(pdata->gpio_irq, "jadard_gpio_irq");

        if (error) {
            JD_E("unable to request irq-gpio [%d]\n", pdata->gpio_irq);
#ifdef JD_RST_PIN_FUNC
            if (gpio_is_valid(pdata->gpio_reset)) {
//                gpio_free(pdata->gpio_reset);
            }
#endif
            return error;
        }
#endif

	error = gpio_configure(pdata->gpio_irq, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
        if (error) {
            JD_E("unable to set direction for irq-gpio [%d]\n", pdata->gpio_irq);
//            gpio_free(pdata->gpio_irq);
#ifdef JD_RST_PIN_FUNC
            if (gpio_is_valid(pdata->gpio_reset)) {
//                gpio_free(pdata->gpio_reset);
            }
#endif
            return error;
        }

        client->irq = pdata->gpio_irq;
        pjadard_ts_data->jd_irq = client->irq;
    } else {
        JD_E("irq-gpio [%d] is not valid\n", pdata->gpio_irq);
#ifdef JD_RST_PIN_FUNC
        if (gpio_is_valid(pdata->gpio_reset)) {
 //           gpio_free(pdata->gpio_reset);
        }
#endif
        return error;
    }

    msleep(20);
#ifdef JD_RST_PIN_FUNC
    if (gpio_is_valid(pdata->gpio_reset)) {
        gpio_set_output(pdata->gpio_reset, 1);

        if (error) {
            JD_E("unable to set direction for rst-gpio [%d]\n", pdata->gpio_reset);
    //        gpio_free(pdata->gpio_reset);
            if (gpio_is_valid(pdata->gpio_irq)) {
     //           gpio_free(pdata->gpio_irq);
            }
            return error;
        }
      //  gpio_free(pdata->gpio_reset);
    } else {
        JD_E("rst-gpio [%d] is not valid\n", pdata->gpio_reset);
        if (gpio_is_valid(pdata->gpio_irq)) {
       //     gpio_free(pdata->gpio_irq);
        }
        return error;
    }
#endif

    return error;
}

void jadard_gpio_power_deconfig(struct jadard_platform_data *pdata)
{
    /* Only MTK plateform using */
}

#endif

static void deel_data_func(struct work_struct *work)
{
       struct jadard_ts_data *ptr = container_of(
               (void *)work, struct jadard_ts_data, ddeel_data_work);

	jadard_ts_work((struct jadard_ts_data *)ptr);

	jadard_int_enable(true);
}

//irqreturn_t jadard_ts_isr_func(int irq, void *ptr)
static void jadard_ts_isr_func(uint32_t ptr)
{
#ifndef CONFIG_JD_HID
#ifdef JD_ZERO_FLASH
    if (pjadard_ts_data->fw_ready == true) {
        jadard_ts_work((struct jadard_ts_data *)ptr);
    }
#else
	jadard_int_enable(false);

	struct jadard_ts_data *ts = (struct jadard_ts_data *)ptr;
	queue_delayed_work(ts->worker->wq, &ts->ddeel_data_work, 0);
#endif
#else
    if (ihid->ready) {
        jadard_i2c_hid_work((struct jadard_i2c_hid *)ptr);
    }
#endif
    return ;
}

int jadard_int_register_trigger(void)
{
    int ret = JD_NO_ERR;
    struct i2c_client *client = pjadard_ts_data->client;

#ifndef CONFIG_JD_HID
    JD_I("%s edge triiger\n", __func__);
    gpio_configure(client->irq, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
    ret = gpio_irq_request(client->irq, jadard_ts_isr_func, (uint32_t)pjadard_ts_data);
#else
    if (pjadard_ic_data->JD_INT_EDGE) {
        JD_I("%s edge triiger\n", __func__);
        ret = request_threaded_irq(client->irq, NULL, jadard_ts_isr_func,
                                    IRQF_TRIGGER_FALLING | IRQF_ONESHOT, client->name, ihid);
    } else {
        JD_I("%s level trigger\n", __func__);
        ret = request_threaded_irq(client->irq, NULL, jadard_ts_isr_func,
                                    IRQF_TRIGGER_LOW | IRQF_ONESHOT, client->name, ihid);
    }
#endif
    return ret;
}

void jadard_int_en_set(bool enable)
{
    struct jadard_ts_data *ts = pjadard_ts_data;

    if (enable) {
        if (jadard_int_register_trigger() == 0) {
            ts->irq_enabled = 1;
        }
    } else {
        jadard_int_enable(false);
        free_irq(ts->client->irq, ts);
    }
}

int jadard_ts_register_interrupt(void)
{
    struct jadard_ts_data *ts = pjadard_ts_data;
    struct i2c_client *client = pjadard_ts_data->client;
    int ret = 0;
    ts->irq_enabled = 0;

    if (client->irq) {

		ts->worker = zalloc(sizeof(struct work_struct));
		ts->worker->wq = create_singlethread_workqueue("jadard");
		INIT_DELAYED_WORK(&ts->ddeel_data_work, deel_data_func);

        ret = jadard_int_register_trigger();

        if (ret == 0) {
            ts->irq_enabled = 1;
            JD_I("%s: irq enabled at IRQ: %d\n", __func__, client->irq);
        } else {
            JD_E("%s: request_irq failed\n", __func__);
        }
    } else {
        JD_I("%s: client->irq is empty.\n", __func__);
    }

    return ret;
}

void jadard_ts_free_interrupt(void)
{
    struct jadard_ts_data *ts = pjadard_ts_data;

    free_irq(ts->client->irq, ts);
}

static int jadard_common_suspend(struct device *dev)
{
    struct jadard_ts_data *ts = dev_get_drvdata(dev);

    jadard_chip_common_suspend(ts);

    return 0;
}

static int jadard_common_resume(struct device *dev)
{
#ifndef JD_RESUME_NOT_WAIT_FW
    struct jadard_ts_data *ts = dev_get_drvdata(dev);

    JD_I("%s: enter \n", __func__);
    jadard_chip_common_resume(ts);
#endif
    return 0;
}

#if defined(JD_CONFIG_DRM) || defined(JD_CONFIG_DRM_V2)
int jadard_drm_check_dt(struct jadard_ts_data *ts)
{
    struct device_node *dt = ts->dev->of_node;
    struct device_node *node = NULL;
    struct drm_panel *panel = NULL;
    int i = 0;
    int count = 0;

    count = of_count_phandle_with_args(dt, "panel", NULL);
    if (count <= 0) {
        JD_I("%s: find drm_panel count(%d) fail\n", __func__, count);
        return 0;
    }
    JD_I("%s: find drm_panel count(%d)\n", __func__, count);
    for (i = 0; i < count; i++) {
        node = of_parse_phandle(dt, "panel", i);
        JD_I("DRM:node = %p\n", node);
        panel = of_drm_find_panel(node);
        JD_I("DRM:panel = %p\n", panel);

        of_node_put(node);
        if (!IS_ERR(panel)) {
            JD_I("%s: find drm_panel successfully\n", __func__);
            ts->active_panel = panel;
            return 0;
        }
    }

    JD_E("%s: no find drm_panel\n", __func__);

    return 0;
}
#endif

#if defined(JD_CONFIG_FB)
#ifdef JD_CONFIG_DRM_V2
int jadard_drm_notifier_callback(enum panel_event_notifier_tag tag,
                                struct panel_event_notification *notification,  void *data)
{
    JD_I("DRM: %s\n", __func__);

    if (!notification) {
        JD_I("Invalid notification");
        return 0;
    }

    switch (notification->notif_type) {
    case DRM_PANEL_EVENT_UNBLANK:
        if (notification->notif_data.early_trigger) {
#if defined(JD_RESUME_NOT_WAIT_FW)
            JD_I("resume: TP_RESUME_THREAD\n");
            queue_delayed_work(pjadard_ts_data->jadard_resume_wq,
                &pjadard_ts_data->jadard_resume_work,
                msecs_to_jiffies(JD_RESUME_DELAY_TIME));
#else
            JD_I("resume notification early commit");
#endif
        } else {
#if defined(JD_RESUME_NOT_WAIT_FW)
            JD_I("resume: late event Skipped\n");
#else
            JD_I("resume: TP_RESUME\n");
            jadard_common_resume(pjadard_ts_data->dev);
#endif
        }
        break;
    case DRM_PANEL_EVENT_BLANK:
        if (notification->notif_data.early_trigger)
            jadard_common_suspend(pjadard_ts_data->dev);
        else
            JD_I("suspend notification late commit");
        break;
    default:
        JD_I("notification serviced :%d",notification->notif_type);
        break;
    }

    return 0;
}
#else

#ifdef JD_CONFIG_DRM
int jadard_fb_notifier_callback(struct notifier_block *self,
                            unsigned long event, void *data)
{
    struct drm_panel_notifier *evdata = data;
    int *blank;
    struct jadard_ts_data *ts =
        container_of(self, struct jadard_ts_data, fb_notif);
    JD_I("DRM: %s\n", __func__);

    if (evdata && evdata->data &&
        ((event == DRM_PANEL_EARLY_EVENT_BLANK) || (event == DRM_PANEL_EVENT_BLANK)) &&
        ts != NULL && ts->dev != NULL) {
        blank = evdata->data;
        JD_I("DRM event:%lu, blank:%d\n", event, *blank);

        switch (*blank) {
        case DRM_PANEL_BLANK_UNBLANK:
            if (DRM_PANEL_EARLY_EVENT_BLANK == event) {
#if defined(JD_RESUME_NOT_WAIT_FW)
                JD_I("resume: event = %lu, TP_RESUME_THREAD\n", event);
                queue_delayed_work(ts->jadard_resume_wq, &ts->jadard_resume_work,
                    msecs_to_jiffies(JD_RESUME_DELAY_TIME));
#else
                JD_I("resume: event = %lu, Skipped\n", event);
#endif
            } else if (DRM_PANEL_EVENT_BLANK == event) {
#if defined(JD_RESUME_NOT_WAIT_FW)
                JD_I("resume: event = %lu, Skipped\n", event);
#else
                JD_I("resume: event = %lu, TP_RESUME\n", event);
                jadard_common_resume(ts->dev);
#endif
            }
            break;

        case DRM_PANEL_BLANK_POWERDOWN:
            if (DRM_PANEL_EARLY_EVENT_BLANK == event) {
                JD_I("suspend: event = %lu, TP_SUSPEND\n", event);
                jadard_common_suspend(ts->dev);
            } else if (DRM_PANEL_EVENT_BLANK == event) {
                JD_I("suspend: event = %lu, Skipped\n", event);
            }
            break;
        }
    }

    return 0;
}
#else
#ifdef JD_CONFIG_DRM_MSM
int jadard_fb_notifier_callback(struct notifier_block *self,
                            unsigned long event, void *data)
{
    struct fb_event *evdata = data;
    int *blank;
    struct jadard_ts_data *ts =
        container_of(self, struct jadard_ts_data, fb_notif);
    JD_I("MSM_DRM: %s\n", __func__);

    if (evdata && evdata->data &&
        ((event == MSM_DRM_EARLY_EVENT_BLANK) || (event == MSM_DRM_EVENT_BLANK)) &&
        ts != NULL && ts->dev != NULL) {
        blank = evdata->data;
        JD_I("MSM_DRM event:%lu, blank:%d\n", event, *blank);

        switch (*blank) {
        case MSM_DRM_BLANK_UNBLANK:
            if (MSM_DRM_EARLY_EVENT_BLANK == event) {
#if defined(JD_RESUME_NOT_WAIT_FW)
                JD_I("resume: event = %lu, TP_RESUME_THREAD\n", event);
                queue_delayed_work(ts->jadard_resume_wq, &ts->jadard_resume_work,
                    msecs_to_jiffies(JD_RESUME_DELAY_TIME));
#else
                JD_I("resume: event = %lu, Skipped\n", event);
#endif
            } else if (MSM_DRM_EVENT_BLANK == event) {
#if defined(JD_RESUME_NOT_WAIT_FW)
                JD_I("resume: event = %lu, Skipped\n", event);
#else
                JD_I("resume: event = %lu, TP_RESUME\n", event);
                jadard_common_resume(ts->dev);
#endif
            }
            break;

        case MSM_DRM_BLANK_POWERDOWN:
            if (MSM_DRM_EARLY_EVENT_BLANK == event) {
                JD_I("suspend: event = %lu, TP_SUSPEND\n", event);
                jadard_common_suspend(ts->dev);
            } else if (MSM_DRM_EVENT_BLANK == event) {
                JD_I("suspend: event = %lu, Skipped\n", event);
            }
            break;
        }
    }

    return 0;
}
#else
int jadard_fb_notifier_callback(struct notifier_block *self,
                            unsigned long event, void *data)
{
    struct fb_event *evdata = data;
    int *blank;
    struct jadard_ts_data *ts =
        container_of(self, struct jadard_ts_data, fb_notif);
    JD_I("FB: %s\n", __func__);

    if (evdata && evdata->data &&
        ((event == FB_EARLY_EVENT_BLANK) || (event == FB_EVENT_BLANK)) &&
        ts != NULL && ts->dev != NULL) {
        blank = evdata->data;
        JD_I("FB event:%lu, blank:%d\n", event, *blank);

        switch (*blank) {
        case FB_BLANK_UNBLANK:
            if (FB_EARLY_EVENT_BLANK == event) {
#if defined(JD_RESUME_NOT_WAIT_FW)
                JD_I("resume: event = %lu, TP_RESUME_THREAD\n", event);
                queue_delayed_work(ts->jadard_resume_wq, &ts->jadard_resume_work,
                    msecs_to_jiffies(JD_RESUME_DELAY_TIME));
#else
                JD_I("resume: event = %lu, Skipped\n", event);
#endif
            } else if (FB_EVENT_BLANK == event) {
#if defined(JD_RESUME_NOT_WAIT_FW)
                JD_I("resume: event = %lu, Skipped\n", event);
#else
                JD_I("resume: event = %lu, TP_RESUME\n", event);
                jadard_common_resume(ts->dev);
#endif
            }
            break;

        case FB_BLANK_POWERDOWN:
        case FB_BLANK_HSYNC_SUSPEND:
        case FB_BLANK_VSYNC_SUSPEND:
        case FB_BLANK_NORMAL:
            if (FB_EARLY_EVENT_BLANK == event) {
                JD_I("suspend: event = %lu, TP_SUSPEND\n", event);
                jadard_common_suspend(ts->dev);
            } else if (FB_EVENT_BLANK == event) {
                JD_I("suspend: event = %lu, Skipped\n", event);
            }
            break;
        }
    }

    return 0;
}
#endif /* JD_CONFIG_DRM_MSM */
#endif /* JD_CONFIG_DRM */
#endif /* JD_CONFIG_DRM_V2 */
#endif /* defined(JD_CONFIG_FB) */

int jadard_chip_common_probe(const char *path)
{
    struct jadard_ts_data *ts = NULL;

    JD_I("%s:Enter \n", __func__);

//    if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) {
//        JD_E("%s: i2c check functionality error\n", __func__);
//        return -ENODEV;
//    }

    ts = kzalloc(sizeof(struct jadard_ts_data), GFP_KERNEL);
    if (ts == NULL) {
        JD_E("%s: allocate jadard_ts_data failed\n", __func__);
        return -ENOMEM;
    }

    struct i2c_client *client = kzalloc(sizeof(struct i2c_client), GFP_KERNEL);
    ts->client = client;
   // ts->dev = &client->dev;
    ts->spi = NULL;
//    i2c_set_clientdata(client, ts);

    mutex_init(&ts->rw_lock);
    pjadard_ts_data = ts;
    spin_lock_init(&ts->irq_active);

    ts->np = fdt_get_node_offset_by_path(path);

    return jadard_chip_common_init();
}

int jadard_chip_common_remove(struct i2c_client *client)
{
    jadard_chip_common_deinit();

    return 0;
}

#if 0
static const struct i2c_device_id jadard_common_ts_id[] = {
    {JADARD_common_NAME, 0 },
    {}
};

static const struct dev_pm_ops jadard_common_pm_ops = {
#if (!defined(JD_CONFIG_FB)) && (!defined(JD_CONFIG_DRM)) && (!defined(JD_CONFIG_DRM_V2))
    .suspend = jadard_common_suspend,
    .resume  = jadard_common_resume,
#endif
};
#endif

#ifdef CONFIG_OF
static struct of_device_id jadard_match_table[] = {
    {.compatible = "jadard,jdcommon" },
    {},
};
#else
#define jadard_match_table NULL
#endif

#if 0
static struct i2c_driver jadard_common_driver = {
    .id_table   = jadard_common_ts_id,
    .probe      = jadard_chip_common_probe,
    .remove     = jadard_chip_common_remove,
    .driver     = {
        .name = JADARD_common_NAME,
        .owner = THIS_MODULE,
        .of_match_table = jadard_match_table,
#ifdef CONFIG_PM
        .pm             = &jadard_common_pm_ops,
#endif
    },
};
#endif

#if defined(__JADARD_KMODULE__)
int jadard_common_init(void)
{
    JD_I("I2C Jadard kmodule common touch panel driver init\n");

    i2c_add_driver(&jadard_common_driver);

    return 0;
}

void jadard_common_exit(void)
{
    i2c_del_driver(&jadard_common_driver);
}

#else
static int __init jadard_common_init(void)
{
    JD_I("I2C Jadard common touch panel driver init\n");

#ifndef CONFIG_JD_DB
    jadard_chip_common_probe("/hcrtos/jadard_ts@68");
#endif

    return 0;
}

#if defined(CONFIG_JD_DB)
void jadard_workarround_init(void)
{
    JD_I("I2C jadard_workarround_init by Driver\n");

    i2c_add_driver(&jadard_common_driver);
}
#endif

//static void __exit jadard_common_exit(void)
//{
//    i2c_del_driver(&jadard_common_driver);
//}

//module_init(jadard_common_init);
//module_exit(jadard_common_exit);
//
//MODULE_DESCRIPTION("Jadard_common driver");
//MODULE_LICENSE("GPL");

#endif

module_driver(jadard_common_init,jadard_common_init,NULL,1)
