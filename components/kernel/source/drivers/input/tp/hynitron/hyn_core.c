#include "hyn_core.h"
#define HYN_DRIVER_NAME  "hyn_tp"

static struct hyn_ts_data *hyn_data = NULL;
static const struct hyn_ts_fuc* hyn_fun = NULL;
static const struct of_device_id hyn_of_match_table[] = {
#if CONFIG_HC_HYNITRON_CST66XX
    {.compatible = "hyn,66xx", .data = &cst66xx_fuc,},   /*suport 36xx 35xx 66xx 68xx 148E*/
#endif
#if CONFIG_HC_HYNITRON_CST36XXES
    {.compatible = "hyn,36xxes", .data = &cst36xxes_fuc,}, /*suport 154es 3654es 3640es*/
#endif
#if CONFIG_HC_HYNITRON_CST3240
    {.compatible = "hyn,3240", .data = &cst3240_fuc,},   /*suport 3240 */
#endif
#if CONFIG_HC_HYNITRON_CST92XX
    {.compatible = "hyn,92xx", .data = &cst92xx_fuc,},   /*suport 9217、9220 */
#endif
#if CONFIG_HC_HYNITRON_CST3XX
    {.compatible = "hyn,3xx",  .data = &cst3xx_fuc,},    /*suport 340 348 328 128 140 148*/
#endif
#if CONFIG_HC_HYNITRON_CST7XX
    {.compatible = "hyn,7xx",  .data = &cst7xx_fuc,},    /*suport 726 826 836u*/
#endif
#if CONFIG_HC_HYNITRON_CST8XXT
    {.compatible = "hyn,8xxt", .data = &cst8xxT_fuc,},   /*suport 816t 816d 820 08C*/
#endif
#if CONFIG_HC_HYNITRON_CST226SE
    {.compatible = "hyn,226se", .data = &cst226se_fuc,}, /*suport 226se 8922*/
#endif
    {},
};
MODULE_DEVICE_TABLE(of, hyn_of_match_table);

static int hyn_check_ic(struct hyn_ts_data *ts_data)
{
    const char *compatible = NULL;

    if (fdt_get_property_string_index(ts_data->np, "compatible", 0, &compatible))
	    return -ENODEV;

    for (int i = 0; i < (sizeof(hyn_of_match_table) / sizeof(hyn_of_match_table[0])); i++) {
	    if (!strcmp(compatible, hyn_of_match_table[i].compatible)) {
		    hyn_fun = hyn_of_match_table[i].data;
		    break;
	    }
    }

    if(IS_ERR_OR_NULL(hyn_fun) || IS_ERR_OR_NULL(hyn_fun->tp_chip_init) 
        || hyn_fun->tp_chip_init(ts_data)){
        return -2;
    }
    ts_data->hyn_fuc_used = hyn_fun;
    return 0;
}

static int hyn_parse_dt(struct hyn_ts_data *ts_data)
{
    int ret = 0;
    int np;
    struct hyn_plat_data* dt = &ts_data->plat_data;
    HYN_ENTER();
    np = ts_data->np;
    if(np){
        u32 buf[8];

	if (fdt_get_property_string_index(np, "i2c-devpath", 0, &ts_data->client->adapter))
		return -ENODEV;

	if (fdt_get_property_u_32_index(np, "reg", 0, (u32 *)&ts_data->client->addr))
		return -ENODEV;
//vcc supply
//iovcc supply
//gpio info
	fdt_get_property_u_32_index(np, "reset-gpio", 0, &dt->reset_gpio);
	fdt_get_property_u_32_index(np, "irq-gpio", 0, &dt->irq_gpio);
        if(dt->reset_gpio < 0 || dt->irq_gpio < 0){
            HYN_ERROR("dts get gpio failed");
            return -ENODEV;
        }
        else{
            HYN_INFO("reset_gpio:%d irq_gpio:%d",dt->reset_gpio,dt->irq_gpio);
        }

//pin_ctl
// point info
        ret = of_property_read_u32(np, "max-touch-number", &dt->max_touch_num);
        ret |= of_property_read_u32(np, "pos-swap", &dt->swap_xy);
        ret |= of_property_read_u32(np, "posx-reverse", &dt->reverse_x);
        ret |= of_property_read_u32(np, "posy-reverse", &dt->reverse_y);
        ret |= of_property_read_u32_array(np, "display-coords", buf, 4);
        dt->x_resolution = buf[2];
        dt->y_resolution = buf[3];
        HYN_INFO("dts x_res = %d,y_res = %d,touch-number = %d swap_xy = %d reversex = %d reversey = %d",
                    dt->x_resolution,dt->y_resolution,dt->max_touch_num,dt->swap_xy,dt->reverse_x,dt->reverse_y);
        if(ret < 0){
            HYN_ERROR("dts get screen failed");
            return -EINVAL;
        }

// key info
        ret = of_property_read_u32(np, "key-number", &dt->key_num);
        if(ret>=0 && dt->key_num && dt->key_num<=8){
            ret |= of_property_read_u32(np, "key-y-coord", &dt->key_y_coords);
            ret |= of_property_read_u32_array(np, "key-x-coords", dt->key_x_coords, dt->key_num);
            ret |= of_property_read_u32_array(np, "keys", dt->key_code, dt->key_num);
            if(ret < 0){
                HYN_ERROR("dts get screen failed");
                return -EINVAL;
            }
        }
        else{
            HYN_INFO("key not config");
            dt->key_num = 0;
        }
        return 0;
    }
    else{
        HYN_ERROR("dts match failed");
        return -ENODEV;
    }
}

static int hyn_poweron(struct hyn_ts_data *ts_data)
{
    int ret = 0;
    struct hyn_plat_data* dt = &ts_data->plat_data;
#if 0
    if(!IS_ERR_OR_NULL(hyn_data->plat_data.pinctl)){
        if(pinctrl_select_state(dt->pinctl, dt->pin_active)){
            HYN_ERROR("pin active set failed");
        }
    }

    ret = gpio_request(dt->irq_gpio, "hyn_irq_gpio");
    ret |= gpio_request(dt->reset_gpio, "hyn_reset_gpio");
    if(ret < 0){
        HYN_ERROR("gpio_request failed");
        goto GPIO_SET_FAILE;
    }
#endif

    ret = gpio_configure(dt->irq_gpio, GPIO_DIR_INPUT);
    ret |= gpio_configure(dt->reset_gpio, GPIO_DIR_OUTPUT);
    gpio_set_output(dt->reset_gpio, 0);
    if(ret < 0){
        HYN_ERROR("set gpio_direction failed");
        goto GPIO_SET_FAILE;
    }

    if(hyn_power_source_ctrl(hyn_data, 1)){
        HYN_ERROR("enable power failed");
    }
    mdelay(5);
    gpio_set_output(dt->reset_gpio, 1);
    return 0;
GPIO_SET_FAILE:
    return ret;
}

static int hyn_input_dev_init(struct hyn_ts_data *ts_data)
{
    int key_num = 0;//,ret =0;
    struct hyn_plat_data *dt = &ts_data->plat_data;
    struct input_dev *input_dev;

    HYN_ENTER(); 
    input_dev = input_allocate_device();
    if (!input_dev) {
        HYN_ERROR("Failed to allocate memory for input device");
        return -ENOMEM;
    }
    input_dev->name = HYN_DRIVER_NAME;
    input_set_drvdata(input_dev, ts_data);

    __set_bit(EV_SYN, input_dev->evbit);
    __set_bit(EV_ABS, input_dev->evbit);
    __set_bit(EV_KEY, input_dev->evbit);
    __set_bit(BTN_TOUCH, input_dev->keybit);
    __set_bit(INPUT_PROP_DIRECT, input_dev->propbit);

    for (key_num = 0; key_num < dt->key_num; key_num++)
			input_set_capability(input_dev, EV_KEY, dt->key_code[key_num]);
#if HYN_MT_PROTOCOL_B_EN
    set_bit(BTN_TOOL_FINGER,input_dev->keybit);
    //input_mt_init_slots(input_dev, dt->max_touch_num+1);
    input_mt_init_slots(input_dev, dt->max_touch_num+1, INPUT_MT_DIRECT);
#else
    input_dev->keybit[BIT_WORD(BTN_TOUCH)] = BIT_MASK(BTN_TOUCH);
#endif

	input_set_abs_params(input_dev, ABS_MT_TRACKING_ID, 0,  dt->max_touch_num, 0, 0); 
	input_set_abs_params(input_dev, ABS_MT_POSITION_X, 0, dt->x_resolution,0, 0);
	input_set_abs_params(input_dev, ABS_MT_POSITION_Y, 0, dt->y_resolution,0, 0);
	input_set_abs_params(input_dev, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_WIDTH_MAJOR, 0, 200, 0, 0);
    input_set_abs_params(input_dev, ABS_MT_PRESSURE, 0, 0xFF, 0, 0);

    ts_data->input_dev = input_dev;

    return 0;
}

static void release_all_finger(struct hyn_ts_data *ts_data)
{
    HYN_INFO();
    if(ts_data->report_id_flg){
#if HYN_MT_PROTOCOL_B_EN
        u8 i;
        for(i=0; i< ts_data->plat_data.max_touch_num; i++) {
            if(ts_data->report_id_flg & (1UL<<i)){
                // HYN_INFO("release %d",i);
                input_mt_slot(ts_data->input_dev, i);
                input_report_abs(ts_data->input_dev, ABS_MT_TRACKING_ID, -1);
                input_mt_report_slot_state(ts_data->input_dev, MT_TOOL_FINGER, false);
            }	
        }
        input_report_key(ts_data->input_dev, BTN_TOUCH, 0);
#else
        input_report_key(ts_data->input_dev, BTN_TOUCH, 0);
        input_mt_sync(ts_data->input_dev);
#endif
    }
    ts_data->report_id_flg = 0;
}

static void touch_updata(u8 idx,u8 event)
{
    struct ts_frame *rep_frame = &hyn_data->rp_buf;
    struct input_dev *dev = hyn_data->input_dev;
    u16 zpress = rep_frame->pos_info[idx].pres_z;
    if(zpress < 10){
        zpress = zpress+(rep_frame->pos_info[idx].pos_x&0x03) + (rep_frame->pos_info[idx].pos_y&0x03);
    }
    if(event){
        hyn_data->report_id_flg |= (1UL<< rep_frame->pos_info[idx].pos_id);
    }
#if HYN_MT_PROTOCOL_B_EN
    if(event){
        input_report_key(dev, BTN_TOUCH, 1);
        input_mt_slot(dev, rep_frame->pos_info[idx].pos_id);
        input_mt_report_slot_state(dev, MT_TOOL_FINGER, 1);
        input_report_abs(dev, ABS_MT_TRACKING_ID, rep_frame->pos_info[idx].pos_id);
        input_report_abs(dev, ABS_MT_POSITION_X, rep_frame->pos_info[idx].pos_x);
        input_report_abs(dev, ABS_MT_POSITION_Y, rep_frame->pos_info[idx].pos_y);
        input_report_abs(dev, ABS_MT_TOUCH_MAJOR, zpress>>3);
        input_report_abs(dev, ABS_MT_WIDTH_MAJOR, zpress>>3);
        input_report_abs(dev, ABS_MT_PRESSURE, zpress);
    }
    else{
        input_mt_slot(dev, rep_frame->pos_info[idx].pos_id);
        input_report_abs(dev, ABS_MT_TRACKING_ID, -1);
        input_mt_report_slot_state(dev, MT_TOOL_FINGER, 0);
    }
#else
    if(event){
        input_report_key(dev, BTN_TOUCH, 1);
        input_report_abs(dev, ABS_MT_PRESSURE, zpress);
        input_report_abs(dev, ABS_MT_TRACKING_ID, rep_frame->pos_info[idx].pos_id);
        input_report_abs(dev, ABS_MT_TOUCH_MAJOR, zpress>>3);
        // input_report_abs(dev, ABS_MT_WIDTH_MAJOR, zpress>>3);
        input_report_abs(dev, ABS_MT_POSITION_X, rep_frame->pos_info[idx].pos_x);
        input_report_abs(dev, ABS_MT_POSITION_Y, rep_frame->pos_info[idx].pos_y);
        input_mt_sync(dev);
    }
#endif
}

static void hyn_irq_report_work(struct work_struct *work)
{
    struct hyn_ts_data *ts_data = hyn_data;
    struct ts_frame *rep_frame = &hyn_data->rp_buf;
    struct input_dev *dev = hyn_data->input_dev;
    struct hyn_plat_data *dt = &hyn_data->plat_data;
    u16 xpos,ypos;
    int reprot_state_clr = 0;
    if(hyn_fun->tp_report()){
        HYN_INFO("Ignore illegal data");
        return;
    } 
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_lock(&ts_data->mutex_report);
#endif

    if(rep_frame->report_need & REPORT_KEY){ //key
#if KEY_USED_POS_REPORT
        rep_frame->pos_info[0].pos_id = 0;
        rep_frame->pos_info[0].pos_x = dt->key_x_coords[rep_frame->key_id];
        rep_frame->pos_info[0].pos_y = dt->key_y_coords;
        rep_frame->pos_info[0].pres_z = 100;
        touch_updata(0,rep_frame->key_state ? 1:0);
#else
        input_report_key(dev,dt->key_code[rep_frame->key_id],rep_frame->key_state ? 1:0); 
#endif
        if(rep_frame->key_state==0){
            reprot_state_clr = 1;
        } 
        input_sync(dev);
        HYN_INFO2("report keyid:%d keycode:%d",rep_frame->key_id,dt->key_code[rep_frame->key_id]);
    }

    if(rep_frame->report_need & REPORT_POS){ //pos
        u8 i;
        if(rep_frame->rep_num == 0){
            release_all_finger(ts_data);
            reprot_state_clr = 1;
        }
        else{
            u8 touch_down = 0;
            ts_data->report_id_flg = 0;
            for(i = 0; i < rep_frame->rep_num; i++){
                HYN_INFO2("id,%d,xy,%d,%d\n",rep_frame->pos_info[i].pos_id,rep_frame->pos_info[i].pos_x,rep_frame->pos_info[i].pos_y);
                if (dt->swap_xy) {
                    xpos = rep_frame->pos_info[i].pos_y;
                    ypos = rep_frame->pos_info[i].pos_x;
                    if (ypos > dt->x_resolution || xpos > dt->y_resolution) {
                        HYN_ERROR("Please check dts or FW config,maybe resolution or origin issue!!!");
                    }
                } else {
                    xpos = rep_frame->pos_info[i].pos_x;
                    ypos = rep_frame->pos_info[i].pos_y;
                    if (ypos > dt->y_resolution || xpos > dt->x_resolution) {
                        HYN_ERROR("Please check dts or FW config,maybe resolution or origin issue!!!");
                    }
                }
                if (rep_frame->pos_info[i].pos_id >= ts_data->plat_data.max_touch_num) {
                    continue;
                }
                if(dt->reverse_x){
                    xpos = dt->x_resolution-xpos;
                }
                if(dt->reverse_y){
                    ypos = dt->y_resolution-ypos;
                }
                rep_frame->pos_info[i].pos_x = xpos;
                rep_frame->pos_info[i].pos_y = ypos;
                touch_updata(i,rep_frame->pos_info[i].event? 1:0);
                if(rep_frame->pos_info[i].event) touch_down++;
            }
            if(touch_down==0){
                reprot_state_clr = 1;
                input_report_key(dev, BTN_TOUCH, 0);
#if HYN_MT_PROTOCOL_B_EN==0
                input_mt_sync(dev);
#endif
            }
        }
        input_sync(dev);
    }
    if(rep_frame->report_need & REPORT_PROX){
        hyn_proximity_report(ts_data->prox_state);
        reprot_state_clr = 1;
    }
#if (HYN_GESTURE_EN)
    if(rep_frame->report_need & REPORT_GES){
        hyn_gesture_report(ts_data);
        reprot_state_clr = 1;
    }
#endif 
    if(reprot_state_clr){
        rep_frame->report_need = REPORT_NONE;
    }
#ifndef CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    mutex_unlock(&ts_data->mutex_report);
#endif
}

static void hyn_esdcheck_work(struct work_struct *work)
{
#if ESD_CHECK_EN
    int ret;
    HYN_ENTER(); 
    if(hyn_data->esd_block_cnt==0){
        ret = hyn_fun->tp_check_esd();
        HYN_INFO("esd:%04x",ret);
        if(hyn_data->esd_last_value != ret){
            hyn_data->esd_fail_cnt = 0;
            hyn_data->esd_last_value = ret;
        }
        else{
            hyn_data->esd_fail_cnt++;
            if(hyn_data->esd_fail_cnt > 2){
                hyn_data->esd_fail_cnt = 0;
                hyn_power_source_ctrl(hyn_data,0);
                mdelay(1);
                hyn_power_source_ctrl(hyn_data,1);
                hyn_fun->tp_rest();
                if(hyn_data->prox_is_enable){
                    hyn_fun->tp_prox_handle(1);
                }
                else if(hyn_data->gesture_is_enable){
                    hyn_fun->tp_set_workmode(GESTURE_MODE,1);
                }
                if(hyn_data->charge_is_enable){
                    hyn_fun->tp_set_workmode(CHARGE_ENTER,1);
                }
                if(hyn_data->glove_is_enable){
                    hyn_fun->tp_set_workmode(GLOVE_ENTER,1);
                }
            }
        }
    }
    else{
        hyn_data->esd_block_cnt--;
    }
    queue_delayed_work(hyn_data->hyn_workqueue, &hyn_data->esdcheck_work,
                           msecs_to_jiffies(1000));
#endif
}

static void hyn_resum(struct device *dev)
{
    int ret = 0;
    struct ts_frame *rep_frame;
    struct hyn_plat_data *dt;
    HYN_ENTER();
    if(IS_ERR_OR_NULL(hyn_data)){
        return;
    }
    rep_frame = &hyn_data->rp_buf;
    dt = &hyn_data->plat_data;
#if (HYN_WAKE_LOCK_EN==1)
    wake_unlock(&hyn_data->tp_wakelock);
#endif
#if 0
    if(!IS_ERR_OR_NULL(dt->pinctl)){
      pinctrl_select_state(dt->pinctl, dt->pin_active);  
    }
#endif
    hyn_power_source_ctrl(hyn_data, 1);
    hyn_fun->tp_resum();
    //Condition recovery
    if(hyn_data->prox_is_enable){
        hyn_fun->tp_prox_handle(1);
    }
    else if(hyn_data->gesture_is_enable){
        hyn_irq_set(hyn_data,DISABLE);
       // ret = disable_irq_wake(hyn_data->client->irq);
       // ret |= irq_set_irq_type(hyn_data->client->irq,hyn_data->plat_data.irq_gpio_flags); 
        if(ret < 0){
            HYN_ERROR("gesture irq_set_irq failed");
        }  
    }
    if(hyn_data->charge_is_enable){
        hyn_fun->tp_set_workmode(CHARGE_ENTER,1);
    }
    if(hyn_data->glove_is_enable){
        hyn_fun->tp_set_workmode(GLOVE_ENTER,1);
    }
    //compensate for lifting
    if(rep_frame->report_need & REPORT_KEY){
        input_report_key(hyn_data->input_dev,dt->key_code[rep_frame->key_id],0); 
    }
    if(rep_frame->report_need & REPORT_POS){
        release_all_finger(hyn_data);
        input_sync(hyn_data->input_dev);
    }
    rep_frame->report_need = REPORT_NONE;
    hyn_irq_set(hyn_data,ENABLE);
}

#if defined(CONFIG_FB) || defined(CONFIG_DRM)
static void hyn_suspend(struct device *dev)
#elif defined(CONFIG_HAS_EARLYSUSPEND)
static void hyn_suspend(struct device *dev)
{
    int ret = 0;
    HYN_ENTER();
    if(IS_ERR_OR_NULL(hyn_data)){
        return;
    }
#if (HYN_WAKE_LOCK_EN==1)
    wake_lock(&hyn_data->tp_wakelock);
#endif
    if(hyn_data->prox_is_enable ==1){
    }
    else if(hyn_data->gesture_is_enable){
        hyn_irq_set(hyn_data,DISABLE);
        ret = enable_irq_wake(hyn_data->client->irq);
        ret |= irq_set_irq_type(hyn_data->client->irq,IRQF_TRIGGER_FALLING|IRQF_NO_SUSPEND|IRQF_ONESHOT); 
        if(ret < 0){
            HYN_ERROR("gesture irq_set_irq failed");
        }  
        hyn_fun->tp_set_workmode(GESTURE_MODE,1);
        hyn_irq_set(hyn_data,ENABLE);
        hyn_power_source_ctrl(hyn_data, 1);
    }
    else{
        hyn_irq_set(hyn_data,DISABLE);
        hyn_fun->tp_supend();
        if(!IS_ERR_OR_NULL(hyn_data->plat_data.pinctl)){
            pinctrl_select_state(hyn_data->plat_data.pinctl, hyn_data->plat_data.pin_suspend);
        }
        hyn_power_source_ctrl(hyn_data, 0);
    }
}
#endif

static void hyn_updata_fw_work(struct work_struct *work)
{
    int ret = 0;
    if(!IS_ERR_OR_NULL(hyn_data->fw_updata_addr)){
        ret = hyn_fun->tp_updata_fw(hyn_data->fw_updata_addr,hyn_data->fw_updata_len);
    }
    else{
        HYN_ERROR("fw_updata_addr is erro");
    }
}

static void hyn_resum_work(struct work_struct *work)
{
    if(IS_ERR_OR_NULL(hyn_data)){
        return;
    }
    hyn_resum(hyn_data->dev);
}

#if CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
/*
 * Runs with the I2C bus owned: either directly from hyn_irq_handler() when the
 * bus is idle, or right after another device's transfer on the same bus ends
 * (normally in the I2C transfer-done interrupt; see hc_i2c_run_or_defer() for
 * the interrupt state).
 */
static void hyn_irq_read(void *arg)
{
	struct hyn_ts_data *ts_data = (struct hyn_ts_data *)arg;

	ts_data->irq_read_active = 1;
	hyn_irq_report_work(NULL);
	ts_data->irq_read_active = 0;
}
#endif

static void hyn_irq_handler(uint32_t data)
{
#if CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
	/* 0: read done now, 1: read queued behind the transfer on the wire */
	if (hc_i2c_run_or_defer(hyn_data->i2c_id, &hyn_data->irq_read) >= 0)
		return;
#endif
	atomic_set(&hyn_data->hyn_irq_flg,1);
    if(hyn_data->work_mode < DIFF_MODE){
         queue_work(hyn_data->hyn_workqueue,&hyn_data->work_report);
        //hyn_data->esd_block_cnt = 2;
        //flush_workqueue(hyn_data->hyn_workqueue);
        //hyn_irq_report_work(NULL);
    }
    else{
        wake_up(&hyn_data->wait_irq);
    }

    return;
}

#if defined(CONFIG_FB) || defined(CONFIG_DRM)
#ifndef FB_EARLY_EVENT_BLANK
#define FB_EARLY_EVENT_BLANK  FB_EVENT_BLANK
#endif
static int fb_notifier_callback(struct notifier_block *self, unsigned long event, void *data)
{
    if(IS_ERR_OR_NULL(data)){
        HYN_INFO("data is invlid don't handle");
        return 0;
    }
    {
#if defined(CONFIG_FB)
        int blank_value = *((int *)(((struct fb_event *)data)->data));
        const unsigned long event_enum[2] = {FB_EARLY_EVENT_BLANK, FB_EVENT_BLANK};   
        const int blank_enum[2] = {FB_BLANK_POWERDOWN, FB_BLANK_UNBLANK};
#elif defined(CONFIG_DRM)
    #if defined(CONFIG_DRM_PANEL)
        int blank_value = *((int *)(((struct drm_panel_notifier *)data)->data));
        const unsigned long event_enum[2] = {DRM_PANEL_EARLY_EVENT_BLANK, DRM_PANEL_EVENT_BLANK};
        const int blank_enum[2] = {DRM_PANEL_BLANK_POWERDOWN, DRM_PANEL_BLANK_UNBLANK};
    #else //CONFIG_DRM_PANEL
        int blank_value = *((int *)(((struct msm_drm_notifier *)data)->data));
        const unsigned long event_enum[2] = {MSM_DRM_EARLY_EVENT_BLANK, MSM_DRM_EVENT_BLANK};
        const int blank_enum[2] = {MSM_DRM_BLANK_POWERDOWN, MSM_DRM_BLANK_UNBLANK};
    #endif //CONFIG_DRM_PANEL
#endif //CONFIG_DRM

    HYN_INFO("notifier,event:%lu,blank:%d", event, blank_value);
    if(hyn_data->old_fb_state == blank_value || (event != event_enum[0] && event != event_enum[1])){
        HYN_INFO("don't care");
        return 0;
    }

    if (blank_enum[1] == blank_value) {
        queue_work(hyn_data->hyn_workqueue, &hyn_data->work_resume);
    } else{
        cancel_work_sync(&hyn_data->work_resume);
        hyn_suspend(hyn_data->dev);
    } 

    hyn_data->old_fb_state = blank_value;
    return 0;
    }
}
#elif defined(CONFIG_HAS_EARLYSUSPEND)
static void hyn_ts_early_suspend(struct early_suspend *handler)
{
    hyn_suspend(hyn_data->dev);
}
static void hyn_ts_late_resume(struct early_suspend *handler)
{
    hyn_resum(hyn_data->dev);
}
#endif

static int hyn_ts_remove(struct i2c_client *client);
static int hyn_ts_probe(const char* path)
{
    int ret = 0;
    struct hyn_ts_data *ts_data = 0;

    HYN_ENTER();
    HYN_INFO(HYN_DRIVER_VERSION);

    if(!IS_ERR_OR_NULL(hyn_data)){
        HYN_ERROR("other dev is insmode");
        return -ENOMEM;
    }
    ts_data = kzalloc(sizeof(*ts_data), GFP_KERNEL);
    if (!ts_data) {
        HYN_ERROR("alloc ts data failed");
        return -ENOMEM;
    }

    ts_data->np = fdt_get_node_offset_by_path(path);
    ts_data->rp_buf.key_id = 0xFF;
    ts_data->work_mode = NOMAL_MODE;
    ts_data->log_level = 0;
    
    hyn_data = ts_data;

    ts_data->client = kzalloc(sizeof(struct i2c_client), GFP_KERNEL);
    if (!ts_data->client) {
        HYN_ERROR("alloc ts data failed");
        return -ENOMEM;
    }

#if (I2C_USE_DMA==2)
    ts_data->dev->coherent_dma_mask = DMA_BIT_MASK(32);
    ts_data->dma_buff_va = (u8 *)dma_alloc_coherent(ts_data->dev,
		    2048, &ts_data->dma_buff_pa, GFP_KERNEL);
    if (!ts_data->dma_buff_va) {
	    HYN_ERROR("Allocate I2C DMA Buffer fail");
    }
#endif
    ret = hyn_parse_dt(ts_data);
    if(ret){
        HYN_ERROR("hyn_parse_dt failed");
        goto FREE_RESOURCE;
    }

    ret = hyn_poweron(ts_data);
    if(ret){
        HYN_ERROR("hyn_poweron failed");
        goto FREE_RESOURCE;
    }
    // spin_lock_init(&ts_data->irq_lock);
    mutex_init(&ts_data->mutex_report);
    mutex_init(&ts_data->mutex_bus);
    mutex_init(&ts_data->mutex_fs);
    init_waitqueue_head(&ts_data->wait_irq);

    ret = hyn_check_ic(ts_data);
    if(ret){
        HYN_ERROR("hyn_check_ic failed");
        goto FREE_RESOURCE;
    }

    INIT_WORK(&ts_data->work_report,hyn_irq_report_work);
    INIT_WORK(&ts_data->work_updata_fw,hyn_updata_fw_work);
    INIT_WORK(&ts_data->work_resume,hyn_resum_work);
    INIT_DELAYED_WORK(&ts_data->esdcheck_work,hyn_esdcheck_work);

    ts_data->hyn_workqueue = create_singlethread_workqueue("hyn_wq");
    if (IS_ERR_OR_NULL(ts_data->hyn_workqueue)){
        HYN_ERROR("create work queue failed");
        goto FREE_RESOURCE;
    }
    
    ret = hyn_input_dev_init(ts_data);
    if(ret){
        if(!IS_ERR_OR_NULL(ts_data->input_dev)){
            input_set_drvdata(ts_data->input_dev, NULL);
            input_free_device(ts_data->input_dev);
            ts_data->input_dev = NULL;
        }
        HYN_ERROR("hyn_input_dev_init failed");
        goto FREE_RESOURCE;
    }
    ret = input_register_device(ts_data->input_dev);
    if(ret){
        HYN_ERROR("input_register_device failed");
        goto FREE_RESOURCE;
    }

#if (HYN_WAKE_LOCK_EN==1)
    wake_lock_init(&ts_data->tp_wakelock, WAKE_LOCK_SUSPEND, "suspend_tp_lock");
#endif

#if (HYN_GESTURE_EN)
    ret = hyn_gesture_init(ts_data);
    if(ret){
        HYN_ERROR("gesture_init failed");
        goto FREE_RESOURCE;
    }
#endif

#if CONFIG_HC_HYNITRON_GETDATA_IN_INTERRUPT
    ts_data->i2c_id = hc_i2c_devpath_to_id(ts_data->client->adapter);
    if(ts_data->i2c_id < 0){
        HYN_ERROR("invalid i2c-devpath %s, touch data read in task", ts_data->client->adapter);
    }
    hc_i2c_deferred_init(&ts_data->irq_read, hyn_irq_read, ts_data);
#endif

    gpio_configure(ts_data->plat_data.irq_gpio, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
    ret = gpio_irq_request(ts_data->plat_data.irq_gpio, hyn_irq_handler, (uint32_t)ts_data);
    if(ret){
        HYN_ERROR("request_threaded_irq failed");
        goto FREE_RESOURCE;
    }
    atomic_set(&ts_data->irq_is_disable,ENABLE);
    hyn_irq_set(ts_data , DISABLE);

#if defined(CONFIG_FB)
    HYN_INFO("fb_notif_register");
    ts_data->fb_notif.notifier_call = fb_notifier_callback;
    ret = fb_register_client(&ts_data->fb_notif);
    if (ret) {
        HYN_ERROR("register fb_notifier failed: %d", ret);
    }
#elif defined(CONFIG_DRM)
    ts_data->fb_notif.notifier_call = fb_notifier_callback;
#if defined(CONFIG_DRM_PANEL)
    HYN_INFO("drm_panel register");
    {
        int i,count;
        struct device_node *node;
        struct drm_panel *panel;
        struct device_node *np = ts_data->dev->of_node;
        count = of_count_phandle_with_args(np, "panel", NULL);
        ts_data->active_panel = NULL;
        if (count > 0){
            for (i = 0; i < count; i++) {
                node = of_parse_phandle(np, "panel", i);
                panel = of_drm_find_panel(node);
                of_node_put(node);
                if (!IS_ERR(panel)) {
                    ts_data->active_panel = panel;
                    break;
                }
            }
        }
        if(IS_ERR_OR_NULL(ts_data->active_panel)){
            HYN_ERROR("node cant not find DRM panel ");
        }
    }
    if(!IS_ERR_OR_NULL(ts_data->active_panel)){
        ret = drm_panel_notifier_register(ts_data->active_panel,&ts_data->fb_notif);
        if(ret < 0){
             HYN_ERROR("drm_panel_notifier_register failed: %d", ret);
        }
    }
#else
    HYN_INFO("msm_drm_register");
    ret = msm_drm_register_client(&ts_data->fb_notif);
    if(ret < 0){
        HYN_ERROR("msm_drm_register_client failed: %d", ret);
    }
#endif
#elif defined(CONFIG_HAS_EARLYSUSPEND)
    ts_data->early_suspend.level = EARLY_SUSPEND_LEVEL_BLANK_SCREEN + 1;
    ts_data->early_suspend.suspend = hyn_ts_early_suspend;
    ts_data->early_suspend.resume = hyn_ts_late_resume;
    register_early_suspend(&ts_data->early_suspend);
#endif
#if (HYN_APK_DEBUG_EN)
    hyn_create_sysfs(ts_data);
    hyn_tool_fs_int(ts_data);
#endif
    hyn_proximity_int(ts_data);
    hyn_irq_set(ts_data,ENABLE);
    hyn_esdcheck_switch(ts_data,ENABLE);

#if HYN_POWER_ON_UPDATA
    if(ts_data->need_updata_fw){
        queue_work(ts_data->hyn_workqueue,&ts_data->work_updata_fw);
    }
#endif
    return 0;
FREE_RESOURCE:
    return -1;
}

static int __init hyn_ts_init(void)
{
    int ret = 0;
    HYN_ENTER();
    ret = hyn_ts_probe("/hcrtos/hynitron@5A");
    if (ret) {
        HYN_ERROR("add i2c driver failed");
        return -ENODEV;
    }
    return 0;
}

module_driver(hyn_ts_init, hyn_ts_init, NULL, 1)

MODULE_AUTHOR("Hynitron Driver Team");
MODULE_DESCRIPTION("Hynitron Touchscreen Driver");
MODULE_LICENSE("GPL v2");

