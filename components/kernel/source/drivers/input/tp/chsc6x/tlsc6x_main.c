/*
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * * VERSION        DATE            AUTHOR      Note
 *
 */

#include <linux/platform_device.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <hcuapi/i2c-master.h>
#include <kernel/drivers/input.h>
#include <asm/uaccess.h>
#include <linux/gpio.h>
#include <linux/regulator/consumer.h>
/* #include <soc/sprd/regulator.h> */
#include <linux/version.h>
#include <linux/sched.h>
#include <linux/kthread.h>
#include <linux/completion.h>
#include <linux/err.h>

#include <linux/proc_fs.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <asm/io.h>
#include <linux/pm_runtime.h>
#include <linux/types.h>
#ifdef SENSOR_HUB_PROX
#include <linux/shub_api.h>
#endif

#if defined(CONFIG_ADF)
#include <linux/notifier.h>
#include <video/adf_notifier.h>
#elif defined(CONFIG_FB)
#include <linux/notifier.h>
#include <linux/fb.h>
#elif defined(CONFIG_HAS_EARLYSUSPEND)
#include <linux/earlysuspend.h>
#endif

#ifdef TLSC_GESTURE
#include <linux/uaccess.h>
#endif

#include <linux/fs.h>

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
#include <linux/pm_wakeup.h>
#else
#endif

#include <linux/suspend.h>
#include <linux/string.h>
#include "tlsc6x_main.h"
#include <linux/module.h>
#include <hcuapi/gpio.h>
#include <kernel/lib/fdt_api.h>
#include <sys/unistd.h>
#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <fcntl.h>
#include <stdint.h>

#ifdef TLSC_GESTURE
static int tlsc6x_read_Gestruedata(void);
static unsigned char gesture_enable = 0;
static unsigned char gesture_state = 0;

//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
//static struct wakeup_source gesture_timeout_wakelock;
//#else
//static struct wake_lock gesture_timeout_wakelock;
//#endif

#define GESTURE_LEFT        0x20
#define GESTURE_RIGHT       0x21
#define GESTURE_UP          0x22
#define GESTURE_DOWN        0x23
#define GESTURE_DOUBLECLICK 0x24
#define GESTURE_O           0x30
#define GESTURE_W           0x31
#define GESTURE_M           0x32
#define GESTURE_E           0x33
#define GESTURE_C           0x34
#define GESTURE_S           0x46
#define GESTURE_V           0x54
#define GESTURE_Z           0x65
#define GESTURE_L           0x44
#endif


#define MAX_CHIP_ID   (10)
#define TS_NAME     "tlsc6x_ts"

int g_is_telink_comp = 0;
extern unsigned int g_mccode;
struct tlsc6x_data *g_tp_drvdata = NULL;
static struct i2c_client *this_client;
static unsigned char real_suspend_flag = 0;
int auto_upd_busy = 0;

//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
// static struct wakeup_source tlsc6x_wakelock;
//#else
//static struct wake_lock tlsc6x_wakelock;
//#endif

DEFINE_MUTEX(i2c_rw_access);

#if defined(CONFIG_ADF) || defined(CONFIG_FB)
static int tlsc6x_adf_suspend(void);
static int tlsc6x_adf_resume(void);
#elif defined(CONFIG_HAS_EARLYSUSPEND)
static void tlsc6x_ts_suspend(struct early_suspend *handler);
static void tlsc6x_ts_resume(struct early_suspend *handler);
#endif

#ifdef TLSC_ESD_HELPER_EN
static int tpd_esd_flag = 0;
static struct hrtimer tpd_esd_kthread_timer;
static DECLARE_WAIT_QUEUE_HEAD(tpd_esd_waiter);
#ifdef PX_FAST_RECOVERY
static int tpd_esd_flag_status = 0;
static struct hrtimer tpd_esd_kthread_timer_status;
static DECLARE_WAIT_QUEUE_HEAD(tpd_esd_waiter_status);
#endif
#endif

#ifdef TLSC_TPD_PROXIMITY
#ifdef ALSP_PROX
#define LTR_IOCTL_MAGIC 0x1C
#define LTR_IOCTL_GET_PFLAG     _IOR(LTR_IOCTL_MAGIC, 1, int)
#define LTR_IOCTL_GET_LFLAG     _IOR(LTR_IOCTL_MAGIC, 2, int)
#define LTR_IOCTL_SET_PFLAG     _IOW(LTR_IOCTL_MAGIC, 3, int)
#define LTR_IOCTL_SET_LFLAG     _IOW(LTR_IOCTL_MAGIC, 4, int)
#define LTR_IOCTL_GET_DATA      _IOW(LTR_IOCTL_MAGIC, 5, unsigned char)
#define LTR_IOCTL_GET_CHIPINFO  _IOR(LTR_IOCTL_MAGIC, 6, char)
#endif
unsigned char tpd_prox_old_state = 0;
static int tpd_prox_active = 0;

#ifdef SENSOR_HUB_PROX
static struct class *sprd_tpd_class;
static struct device *sprd_ps_cmd_dev;
#endif

//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
//static struct wakeup_source ps_timeout_wakelock;
//#else
//static struct wake_lock ps_timeout_wakelock;
//#endif

#endif


#ifdef TLSC_TOUCH_VKEY_MAPPING
struct tlsc6x_virtualkey vkeyslist[TLSC6X_VKEY_NUM] = {
    {80,   1500,   KEY_HOMEPAGE},//KEY_HOME
    {240,  1500,   KEY_MENU},
    {400,  1500,   KEY_BACK},
};
#endif

#ifdef TOUCH_VIRTUAL_KEYS
static ssize_t virtual_keys_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
    struct tlsc6x_data *data = i2c_get_clientdata(this_client);
    struct tlsc6x_platform_data *pdata = data->platform_data;

    return snprintf(buf, PAGE_SIZE, "%s:%s:%d:%d:%d:%d:%s:%s:%d:%d:%d:%d:%s:%s:%d:%d:%d:%d\n",
                    __stringify(EV_KEY), __stringify(KEY_APPSELECT),
                    pdata->virtualkeys[0], pdata->virtualkeys[1], pdata->virtualkeys[2],
                    pdata->virtualkeys[3]
                    , __stringify(EV_KEY), __stringify(KEY_HOMEPAGE), pdata->virtualkeys[4], pdata->virtualkeys[5],
                    pdata->virtualkeys[6], pdata->virtualkeys[7]
                    , __stringify(EV_KEY), __stringify(KEY_BACK), pdata->virtualkeys[8], pdata->virtualkeys[9],
                    pdata->virtualkeys[10], pdata->virtualkeys[11]);
}

static struct kobj_attribute virtual_keys_attr = {
    .attr = {
        .name = "virtualkeys.tlsc6x_touch",
        .mode = 0444,
    },
    .show = &virtual_keys_show,
};

static struct attribute *properties_attrs[] = {
    &virtual_keys_attr.attr,
    NULL
};

static struct attribute_group properties_attr_group = {
    .attrs = properties_attrs,
};

static void tlsc6x_virtual_keys_init(void)
{
    int ret = 0;
    struct kobject *properties_kobj;

    TLSC_FUNC_ENTER();

    properties_kobj = kobject_create_and_add("board_properties", NULL);
    //properties_kobj = kobject_create_and_add("board_properties", &g_tp_drvdata->input_dev->dev.kobj);
    if (properties_kobj) {
        ret = sysfs_create_group(properties_kobj, &properties_attr_group);
    }
    if (!properties_kobj || ret) {
        tlsc_err("failed to create board_properties\n");
    }
}

#endif

/*
    iic access interface
*/

#if CONFIG_CHSC6X_GETDATA_IN_INTERRUPT
/* Output trees whose .config predates the option */
#ifndef CONFIG_TP_IRQ_I2C_BAUDRATE
#define CONFIG_TP_IRQ_I2C_BAUDRATE 400000
#endif

static int tlsc6x_i2c_id = -1;
static u8 tlsc6x_irq_read_active;	/* set while tlsc6x_irq_read() owns the bus */
static struct hc_i2c_deferred tlsc6x_irq_read_req;
#endif

static int i2c_transfer(const char *i2c_devpath, struct i2c_msg_s *msgs, int num)
{
#if CONFIG_CHSC6X_GETDATA_IN_INTERRUPT
	/* Only tlsc6x_irq_read() owns the bus in interrupt context */
	if (tlsc6x_irq_read_active)
		return hc_i2c_transfer_noirq_speed(tlsc6x_i2c_id, msgs, num,
						   CONFIG_TP_IRQ_I2C_BAUDRATE);
#endif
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
			tlsc_err("error.retry = %d\n", retry);
			continue;
		}
		break;
	}

	close(fd);

	return ret;
}

int tlsc6x_i2c_read_sub(struct i2c_client *client, char *writebuf, int writelen, char *readbuf, int readlen)
{
	int ret = 0;

	if (client == NULL) {
		tlsc_err("[IIC][%s]i2c_client==NULL!\n", __func__);
		return -EINVAL;
	}

	if (readlen > 0) {
		if (writelen > 0) {
			struct i2c_msg_s msgs[] = {
				{
					.addr = client->addr,
					.flags = 0,
					.length = writelen,
					.buffer = writebuf,
				},
				{
					.addr = client->addr,
					.flags = I2C_M_RD,
					.length = readlen,
					.buffer = readbuf,
				},
			};
			ret = i2c_transfer(client->adapter, msgs, 2);
			if (ret < 0) {
				tlsc_err("[IIC]: i2c_transfer(2) error, addr= 0x%02x!!\n", writebuf[0]);
				tlsc_err("[IIC]: i2c_transfer(2) error, ret=%d, rlen=%d, wlen=%d!!\n", ret, readlen,
					 writelen);
			}
		} else {
			struct i2c_msg_s msgs[] = {
				{
					.addr = client->addr,
					.flags = I2C_M_RD,
					.length = readlen,
					.buffer = readbuf,
				},
			};
			ret = i2c_transfer(client->adapter, msgs, 1);
			if (ret < 0) {
				tlsc_err("[IIC]: i2c_transfer(read) error, ret=%d, rlen=%d, wlen=%d!!", ret, readlen,
					 writelen);
			}
		}
	}

	return ret;
}

/* fail : <0 */
int tlsc6x_i2c_read(struct i2c_client *client, char *writebuf, int writelen, char *readbuf, int readlen)
{
    int ret = 0;

    /* lock in this function so we can do direct mode iic transfer in debug fun */
#if (CONFIG_CHSC6X_GETDATA_IN_INTERRUPT)
    ret = tlsc6x_i2c_read_sub(client, writebuf, writelen, readbuf, readlen);
#else
    mutex_lock(&i2c_rw_access);

    ret = tlsc6x_i2c_read_sub(client, writebuf, writelen, readbuf, readlen);

    mutex_unlock(&i2c_rw_access);
#endif

    return ret;
}

/* fail : <0 */
int tlsc6x_i2c_write_sub(struct i2c_client *client, char *writebuf, int writelen)
{
    int ret = 0;

    if (client == NULL) {
        tlsc_err("[IIC][%s]i2c_client==NULL!\n", __func__);
        return -EINVAL;
    }

    if (writelen > 0) {
        struct i2c_msg_s msgs[] = {
            {
                .addr = client->addr,
                .flags = 0,
                .length = writelen,
                .buffer = writebuf,
            },
        };
        ret = i2c_transfer(client->adapter, msgs, 1);
        if (ret < 0) {
            tlsc_err("[IIC]: i2c_transfer(write) error, ret=%d!!\n", ret);
        }
    }

    return ret;

}

/* fail : <0 */
int tlsc6x_i2c_write(struct i2c_client *client, char *writebuf, int writelen)
{
    int ret = 0;

    mutex_lock(&i2c_rw_access);
    ret = tlsc6x_i2c_write_sub(client, writebuf, writelen);
    mutex_unlock(&i2c_rw_access);

    return ret;

}

/* fail : <0 */
int tlsc6x_write_reg(struct i2c_client *client, u8 regaddr, u8 regvalue)
{
    unsigned char buf[2] = { 0 };

    buf[0] = regaddr;
    buf[1] = regvalue;

    return tlsc6x_i2c_write(client, buf, sizeof(buf));
}

/* fail : <0 */
int tlsc6x_read_reg(struct i2c_client *client, u8 regaddr, u8 *regvalue)
{
    return tlsc6x_i2c_read(client, &regaddr, 1, regvalue, 1);
}

#ifdef SENSOR_HUB_PROX
#if 0
static int shub_report_proximity_event(u32 value)
{
    s64 k_timestamp;
    struct shub_event_params event;

    k_timestamp = ktime_to_us(ktime_get_boottime());

    event.Cmd = 129;
    event.HandleID = 58;
    event.fdata[0] = value;
    event.fdata[1] = 0;
    event.fdata[2] = 0;
    event.Length = sizeof(struct shub_event_params);
    event.timestamp = k_timestamp;

    dev_info(&g_tp_drvdata->ps_input_dev->dev,
             "sizeof(struct shub_event_params = %zu\n",
             sizeof(struct shub_event_params));
    peri_send_sensor_event_to_iio((u8 *)&event,
                                  sizeof(struct shub_event_params));

    return 0;
}
#endif
#if 0
static int shub_report_proximity_flush_event(u32 value)
{
    s64 k_timestamp;
    struct shub_event_params event;

    k_timestamp = ktime_to_us(ktime_get_boottime());

    event.Cmd = 130;//flush
    event.HandleID = 58;
    event.fdata[0] = value;
    event.fdata[1] = 0;
    event.fdata[2] = 0;
    event.Length = sizeof(struct shub_event_params);
    event.timestamp = k_timestamp;

    dev_info(&g_tp_drvdata->ps_input_dev->dev,
             "sizeof(struct shub_event_params = %zu\n",
             sizeof(struct shub_event_params));
    peri_send_sensor_event_to_iio((u8 *)&event,
                                  sizeof(struct shub_event_params));

    return 0;
}
#endif
#endif

static void tlsc6x_clear_report_data(struct tlsc6x_data *drvdata)
{

#if MULTI_PROTOCOL_TYPE_B == MULTI_PROTOCOL_TYPE
    int i;
    for (i = 0; i < TS_MAX_FINGER; i++) {

        input_mt_slot(drvdata->input_dev, i);
        input_mt_report_slot_state(drvdata->input_dev, MT_TOOL_FINGER, false);
    }
    input_report_key(drvdata->input_dev, BTN_TOUCH, 0);
#elif MULTI_PROTOCOL_TYPE_A == MULTI_PROTOCOL_TYPE
    input_report_key(drvdata->input_dev, BTN_TOUCH, 0);
    input_mt_sync(drvdata->input_dev);
#endif

    input_sync(drvdata->input_dev);
}

void tlsc6x_irq_disable(void)
{
    TLSC_FUNC_ENTER();
    if (!g_tp_drvdata->irq_disabled) {
        gpio_irq_disable(g_tp_drvdata->platform_data->irq_gpio_number);
        g_tp_drvdata->irq_disabled = true;
    }
}

void tlsc6x_irq_enable(void)
{
    TLSC_FUNC_ENTER();
    if (g_tp_drvdata->irq_disabled) {
        gpio_irq_enable(g_tp_drvdata->platform_data->irq_gpio_number);
        g_tp_drvdata->irq_disabled = false;
    }
}

#ifdef TLSC_APK_DEBUG
static unsigned char send_data_flag = 0;
static unsigned char get_data_flag = 0;
static int send_count = 0;
static unsigned char get_data_buf[10] = {0};
static char buf_in[1026] = {0};
static char buf_out[1026] = {0};


void get_data_start(unsigned char *local_buf)
{
    u8 writebuf[4];

    g_tp_drvdata->esdHelperFreeze = 1;

    tlsc6x_set_dd_mode();
    {
        writebuf[0] = 0x9f;
        writebuf[1] = 0x22;
        writebuf[2] = local_buf[2];
        writebuf[3] = local_buf[3];
        tlsc6x_i2c_write(this_client, writebuf, 4);

        writebuf[0] = 0x9f;
        writebuf[1] = 0x20;
        writebuf[2] = 61;
        tlsc6x_i2c_write(this_client, writebuf, 3);

        writebuf[0] = 0x9f;
        writebuf[1] = 0x24;
        writebuf[2] = 0x01;
        tlsc6x_i2c_write(this_client, writebuf, 3);
    }
}

void get_data_stop(void)
{
    u8 writebuf[4];

    writebuf[0] = 0x9f;
    writebuf[1] = 0x22;
    writebuf[2] = 0xff;
    writebuf[3] = 0xff;
    tlsc6x_i2c_write(this_client, writebuf, 4);
    msleep(20);
    g_tp_drvdata->esdHelperFreeze = 0;
    send_data_flag = 0;
    tlsc6x_set_nor_mode();
}

int tssc_get_debug_info(struct i2c_client *i2c_client, char *p_data)
{
    char writebuf[10] = {0};
    short size = 61;
    static unsigned int cnt;
    unsigned char loop, k;
    unsigned char cmd[2];
    unsigned short check, rel_size;
    char buft[128];
    unsigned short *p16_buf = (unsigned short *)buft;
    cmd[0] = 1;

    loop = 0;
    rel_size = size * 2;

    while (loop++ < 2) {
        writebuf[0] = 0x9f;
        writebuf[1] = 0x26;
        tlsc6x_i2c_read(i2c_client, writebuf,  2, buft, rel_size + 2);  //124 2->checksum
        for (k = 0, check = 0; k < size; k++) {
            check += p16_buf[k];
        }
        if (check == p16_buf[size]) {
            p16_buf[size] = 0x5555;
            break;
        } else {
            p16_buf[size] = 0xaaaa;
        }
    }
    buft[124] = (cnt) & 0xff;
    buft[125] = (cnt >> 8) & 0xff;
    buft[126] = (cnt >> 16) & 0xff;
    buft[127] = (cnt >> 24) & 0xff;
    cnt++;

    memcpy(&buf_in[send_count * 128], buft, (sizeof(char) * 128));
    if (send_count++ >= 7) {
        memcpy(buf_out, buf_in, (sizeof(char) * 1024));
        memset(buf_in, 0xff, (sizeof(char) * 1024));
        send_count = 0;
        get_data_flag = 1;
    }

    {
        static unsigned char msk_o;
        unsigned char msk = 0;
        unsigned short *p_point = &p16_buf[61 - 5];
        unsigned char tcnt = buft[61 * 2 - 2] & 0xf;
        unsigned short x0 = p_point[0];
        unsigned char id0 = (x0 & 0x8000) >> 15;
        unsigned short y0;
        unsigned char id1;
        unsigned short x1;
        unsigned short y1;
        unsigned char mch;
        unsigned char act;

        x0 = x0 & 0x3fff;
        y0 = p_point[1];
        if (x0 > 0 && y0 > 0) {
            msk = 1 << id0;
        }
        x1 = p_point[2];
        id1 = (x1 & 0x8000) >> 15;
        x1 = x1 & 0x3fff;
        y1 = p_point[3];
        if (x1 > 0 && y1 > 0) {
            msk |= 1 << id1;
        }
        mch = msk ^ msk_o;
        if ((3 == mch) && (1 == tcnt)) {
            tcnt = 0;
            msk = 0;
            mch = msk_o;
            x0 = x1 = 0;
        }
        msk_o = msk;
        memset(p_data, 0xff, 18);

        p_data[0] = 0;
        p_data[1] = 0;

#ifdef TLSC_TPD_PROXIMITY
        if (tpd_prox_active) {
            if (p_point[0] & 0x4000) {
                p_data[1] = 0xC0;
            } else {
                p_data[1] = 0xE0;
            }
        }
#endif

        p_data[2] = tcnt;
        act = 0;
        if (x0 > 0 && y0 > 0) {
            act = (0 == (mch & (0x01 << id0))) ? 0x80 : 0;
        } else {
            id0 = !id1;
            act = 0x40;
        }
        p_data[3] = (act | (x0 >> 8));
        p_data[4] = (x0 & 0xff);
        p_data[5] = (id0 << 4) | (y0 >> 8);
        p_data[6] = (y0 & 0xff);
        p_data[7] = 0x0d;
        p_data[8] = 0x10;

        if (x1 > 0 && y1 > 0) {
            act = (0 == (mch & (0x01 << id1))) ? 0x80 : 0;
        } else {
            id1 = !id0;
            act = 0x40;
        }
        p_data[9] = (act | (x1 >> 8));
        p_data[10] = (x1 & 0xff);
        p_data[11] = (id1 << 4) | (y1 >> 8);
        p_data[12] = (y1 & 0xff);
        p_data[13] = 0x0d;
        p_data[14] = 0x10;
    }
    return 0;
}
#endif

#ifdef TLSC_TPD_PROXIMITY
static int tlsc6x_prox_ctrl(int enable)
{
    TLSC_FUNC_ENTER();
    if (enable == 1) {
        tpd_prox_active = 1;
        tlsc6x_write_reg(this_client, 0xb0, 0x01);
        //__pm_stay_awake(&ps_timeout_wakelock);
    } else if (enable == 0) {
        tpd_prox_active = 0;
        tlsc6x_write_reg(this_client, 0xb0, 0x00);
        //__pm_relax(&ps_timeout_wakelock);
    }
    tpd_prox_old_state = 0xe0;  /* default is far away*/

    return 1;
}

/*******************************ALSP**************************************/
#ifdef ALSP_PROX
static int tpd_ps_open(struct inode *inode, struct file *file)
{
    return 0;
}

static int tpd_ps_release(struct inode *inode, struct file *file)
{
    printk("%s disable tp face mode!\n", __func__);//debug
    return tlsc6x_prox_ctrl(0);
}

static long tpd_ps_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    int flag;
    void __user *argp = (void __user *)arg;
    char *strbuf = "LTR558ALS";
    switch (cmd) {
    case LTR_IOCTL_SET_PFLAG:
        if (copy_from_user(&flag, argp, sizeof(flag))) {
            return -EFAULT;
        }
        if (flag < 0 || flag > 1) {
            return -EINVAL;
        }
        printk("%s ioctl tp face mode! flag = %d\n", __func__, flag);//debug
        tlsc6x_prox_ctrl(flag);
        break;
    case LTR_IOCTL_GET_PFLAG:
        if (copy_to_user(argp, &flag, sizeof(flag))) {
            return -EFAULT;
        }
        break;
    case LTR_IOCTL_GET_CHIPINFO: {
        printk(KERN_ERR "%s: LTR_IOCTL_GET_CHIPINFO\n", __func__);
        if (copy_to_user(argp, strbuf, strlen(strbuf) + 1))
            return -EFAULT;
    }
    break;

    default:
        break;
    }

    return 0;
}

static struct file_operations tpd_ps_fops = {
    .owner              = THIS_MODULE,
    .open               = tpd_ps_open,
    .release            = tpd_ps_release,
    .unlocked_ioctl     = tpd_ps_ioctl,
};
static struct miscdevice tpd_ps_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "ltr_558als",
    .fops = &tpd_ps_fops,
};
#endif

/*******************************ALSP**************************************/

/*******************************SENSOR_HUB********************************/
#ifdef SENSOR_HUB_PROX
static ssize_t tlsc6x_prox_enable_show(struct device *dev, struct device_attribute *attr, char *buf)
{
    return snprintf(buf, PAGE_SIZE, "ps enable %d\n", tpd_prox_active);
}

static ssize_t tlsc6x_prox_enable_store(struct device *dev, struct device_attribute *attr, const char *buf,
                                        size_t count)
{
    unsigned long enable = 0;

    TLSC_FUNC_ENTER();

    if ('1' == buf[0]) {
        enable = 1;
    } else  if ('0' == buf[0]) {
        enable = 0;
    }
    tlsc6x_prox_ctrl(enable);

    return count;

}

static DEVICE_ATTR(proximity, 0664, tlsc6x_prox_enable_show, tlsc6x_prox_enable_store);

/* default cmd interface(refer to sensor HAL):"/sys/class/sprd-tpd/device/proximity" */
static void tlsc6x_prox_cmd_path_init(void)
{
    sprd_tpd_class = class_create(THIS_MODULE, "sprd-tpd");
    if (IS_ERR(sprd_tpd_class)) {
        dev_err(&this_client->dev, "tlsc6x error::create class fail\n");
    } else {
        sprd_ps_cmd_dev = device_create(sprd_tpd_class, NULL, 0, NULL, "device");
        if (IS_ERR(sprd_ps_cmd_dev)) {
            dev_err(&this_client->dev, "tlsc6x error::create ges&ps cmd-io fail\n");
        } else {
            /* sys/class/sprd-tpd/device/proximity */
            if (device_create_file(sprd_ps_cmd_dev, &dev_attr_proximity) < 0) {
            }
        }
    }

}
#endif
/*******************************SENSOR_HUB********************************/
#endif

bool tlsc6x_touch_vkey_handled(u16 x, u16 y, u8 pointnum)
{
#ifdef TLSC_TOUCH_VKEY_MAPPING
    int i;
    static u8 key_status = 0;

    for(i = 0; i < TLSC6X_VKEY_NUM; i++)
    {
        if(x == vkeyslist[i].key_x && y == vkeyslist[i].key_y)
        {
            tlsc_info("x: = %d, y: = %d, tp_num=%d, key_status=%d\n", x, y, pointnum, key_status);
            if (1 == pointnum && key_status == 0) {
                input_report_key(g_tp_drvdata->input_dev, vkeyslist[i].code, 1);
                key_status = 1;
            } else if (0 == pointnum && key_status == 1) {
                input_report_key(g_tp_drvdata->input_dev, vkeyslist[i].code, 0);
                key_status = 0;
            }

            return true;
        }
    }
#endif

    return false;
}

static int tlsc6x_update_data(void)
{
    struct tlsc6x_data *data = g_tp_drvdata;
    union rpt_point_t* ppt;
    bool press = 0;
    u8 pointnum = 0;
    u8 buf[20] = { 0 };
    int ret = -1;
    int i;

#ifdef TLSC_TPD_PROXIMITY
    u8 state;
#endif

#ifdef TLSC_GESTURE
    if (gesture_enable && gesture_state) {

    //#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
        //__pm_wakeup_event(&gesture_timeout_wakelock, msecs_to_jiffies(2000));
    //#else
        //wake_lock_timeout(&gesture_timeout_wakelock, msecs_to_jiffies(2000));
    //#endif

        tlsc6x_read_Gestruedata();
        return 0 ;
    }
#endif

#ifdef TLSC_APK_DEBUG
    if (send_data_flag) {
        tssc_get_debug_info(this_client, buf);
    } else {
        ret = tlsc6x_i2c_read(this_client, buf, 1, buf, 18);
        if (ret < 0) {
            tlsc_err("%s read_data i2c_rxdata failed: %d\n", __func__, ret);
            return ret;
        }
    }
#else
    ret = tlsc6x_i2c_read(this_client, buf, 1, buf, 18);
    if (ret < 0) {
        tlsc_err("%s read_data i2c_rxdata failed: %d\n", __func__, ret);
        return ret;
    }
#endif

    pointnum = buf[2] & 0x07;
    ppt = (union rpt_point_t*)&buf[3];

#ifdef TLSC_TPD_PROXIMITY
    if (tpd_prox_active && (pointnum == 0)) {
        tlsc6x_read_reg(this_client, 0xb0, &state);
        if (0x01 != state) {
            tlsc6x_prox_ctrl(1);
        }
        tlsc_info("tpd-proximity code:%x\n", buf[1]);
        if ((buf[1] == 0xc0) && (tpd_prox_old_state != buf[1])) {
#ifdef SENSOR_HUB_PROX_B
            // shub_report_proximity_event(0);
#else
            input_report_abs(g_tp_drvdata->ps_input_dev, ABS_DISTANCE, 0);
            input_mt_sync(g_tp_drvdata->ps_input_dev);
            input_sync(g_tp_drvdata->ps_input_dev);
#endif
        } else if ((buf[1] == 0xe0) && (tpd_prox_old_state != buf[1])) {
#ifdef SENSOR_HUB_PROX_B
            //shub_report_proximity_event(0x40a00000);
#else
            input_report_abs(g_tp_drvdata->ps_input_dev, ABS_DISTANCE, 1);
            input_mt_sync(g_tp_drvdata->ps_input_dev);
            input_sync(g_tp_drvdata->ps_input_dev);
#endif
        }
        tpd_prox_old_state = buf[1];
        return 0;
    }
#endif

#if MULTI_PROTOCOL_TYPE_A == MULTI_PROTOCOL_TYPE
    for (i = 0; i < TS_MAX_FINGER; i++) {
        press = (0x04 == ppt->rp.event) ? false : true;
        if(ppt->rp.id != 0x0f)
        {
            if(tlsc6x_touch_vkey_handled((s16)(ppt->rp.x_h4 << 8) | ppt->rp.x_l8, (s16)(ppt->rp.y_h4 << 8) | ppt->rp.y_l8, pointnum))
            {
            } else {
                if(press) {
                    input_report_abs(data->input_dev, ABS_MT_TRACKING_ID, ppt->rp.id);
                    input_report_abs(data->input_dev, ABS_MT_POSITION_X, (s16)(ppt->rp.x_h4 << 8) | ppt->rp.x_l8);
                    input_report_abs(data->input_dev, ABS_MT_POSITION_Y, (s16)(ppt->rp.y_h4 << 8) | ppt->rp.y_l8);
                    //input_report_abs(data->input_dev, ABS_MT_PRESSURE, ppt->rp.pressure);
                    input_report_abs(data->input_dev, ABS_MT_TOUCH_MAJOR, ppt->rp.size);
                    //input_report_abs(data->input_dev, ABS_MT_WIDTH_MAJOR, ppt->rp.size);
                    input_report_key(data->input_dev, BTN_TOUCH, 1);
                    input_mt_sync(data->input_dev);
                } else {
                }
            }
        }
        ppt++;
    }
#elif MULTI_PROTOCOL_TYPE_B == MULTI_PROTOCOL_TYPE
    for (i = 0; i < TS_MAX_FINGER; i++) {
        press = (0x04 == ppt->rp.event) ? false : true;
        if(ppt->rp.id != 0x0f)
        {
            if(tlsc6x_touch_vkey_handled((s16)(ppt->rp.x_h4 << 8) | ppt->rp.x_l8, (s16)(ppt->rp.y_h4 << 8) | ppt->rp.y_l8, pointnum))
            {
            } else {
                input_mt_slot(data->input_dev, ppt->rp.id);
                input_mt_report_slot_state(data->input_dev, MT_TOOL_FINGER, press);
                if(press) {
                    input_report_abs(data->input_dev, ABS_MT_POSITION_X, (s16)(ppt->rp.x_h4 << 8) | ppt->rp.x_l8);
                    input_report_abs(data->input_dev, ABS_MT_POSITION_Y, (s16)(ppt->rp.y_h4 << 8) | ppt->rp.y_l8);
                    //input_report_abs(data->input_dev, ABS_MT_PRESSURE, ppt->rp.pressure);
                    input_report_abs(data->input_dev, ABS_MT_TOUCH_MAJOR, ppt->rp.size);
                    //input_report_abs(data->input_dev, ABS_MT_WIDTH_MAJOR, ppt->rp.size);
                    input_report_key(data->input_dev, BTN_TOUCH, 1);
		}
                else {
                }
            }
        }
        ppt++;
    }
#endif

    if (0 == pointnum) {
        tlsc6x_clear_report_data(data);
    } else {
        input_sync(data->input_dev);
    }

    return 0;
}

#ifdef TLSC_GESTURE
static int check_gesture(int gesture_id)
{
    int keycode = 0;
    struct tlsc6x_data *data = i2c_get_clientdata(this_client);

    pr_notice("[tlsc]%s: ges id:%d\n", __func__, gesture_id);
    switch (gesture_id) {
    case GESTURE_LEFT:
        keycode = KEY_LEFT;
        break;
    case GESTURE_RIGHT:
        keycode = KEY_RIGHT;
        break;
    case GESTURE_UP:
        keycode = KEY_UP;
        break;
    case GESTURE_DOWN:
        keycode = KEY_DOWN;
        break;
    case GESTURE_DOUBLECLICK:
        keycode = KEY_POWER;    //KEY_WAKEUP;
        break;
    case GESTURE_O:
        keycode = KEY_O;
        break;
    case GESTURE_W:
        keycode = KEY_W;
        break;
    case GESTURE_M:
        keycode = KEY_M;
        break;
    case GESTURE_E:
        keycode = KEY_E;
        break;
    case GESTURE_C:
        keycode = KEY_C;
        break;
    case GESTURE_S:
        keycode = KEY_S;
        break;
    case GESTURE_V:
        keycode = KEY_V;
        break;
    case GESTURE_Z:
        keycode = KEY_UP;
        break;
    case GESTURE_L:
        keycode = KEY_L;
        break;
    default:
        break;
    }
    if (keycode) {
        input_report_key(data->input_dev, keycode, 1);
        input_sync(data->input_dev);
        input_report_key(data->input_dev, keycode, 0);
        input_sync(data->input_dev);
    }
    return keycode;
}

static int tlsc6x_read_Gestruedata(void)
{
    int ret = -1;
    int gestrue_id = 0;
    u8 buf[4] = {0xd3, 0xd3};

    msleep(5);
    ret = tlsc6x_i2c_read(this_client, buf, 1, buf, 3);

    if (ret < 0) {
        pr_err("%s read_data i2c_rxdata failed: %d\n", __func__, ret);
        return ret;
    }
    pr_notice("[tlsc]%s: ges(buf[0]:%d,buf[1]:%d) Enter\n", __func__, buf[0], buf[1]);
    gestrue_id = buf[0];
    check_gesture(gestrue_id);

    return 0;
}
#endif

static void tlsc6x_irq_report_work(struct work_struct *work)
{
    tlsc6x_update_data();
}

#if CONFIG_CHSC6X_GETDATA_IN_INTERRUPT
/*
 * Runs with the I2C bus owned: either directly from
 * touch_event_thread_handler() when the bus is idle, or right after another
 * device's transfer on the same bus ends (normally in the I2C transfer-done
 * interrupt; see hc_i2c_run_or_defer() for the interrupt state). The GPIO
 * interrupt stays disabled until the touch data has been read.
 */
static void tlsc6x_irq_read(void *arg)
{
	tlsc6x_irq_read_active = 1;
	tlsc6x_update_data();
	tlsc6x_irq_read_active = 0;

	gpio_irq_enable(g_tp_drvdata->platform_data->irq_gpio_number);
}
#endif

static void touch_event_thread_handler(uint32_t data)
{
#if CONFIG_CHSC6X_GETDATA_IN_INTERRUPT
	gpio_irq_disable(g_tp_drvdata->platform_data->irq_gpio_number);

	/* 0: read done now, 1: read queued behind the transfer on the wire */
	if (hc_i2c_run_or_defer(tlsc6x_i2c_id, &tlsc6x_irq_read_req) >= 0)
		return;

	gpio_irq_enable(g_tp_drvdata->platform_data->irq_gpio_number);
#endif
	queue_work(g_tp_drvdata->tlsc6x_workqueue, &g_tp_drvdata->work_report);

	return;
}

void tlsc6x_tpd_reset_force(void)
{
    struct tlsc6x_platform_data *pdata = g_tp_drvdata->platform_data;

    TLSC_FUNC_ENTER();
    gpio_configure(pdata->reset_gpio_number, GPIO_DIR_OUTPUT);
    gpio_set_output(pdata->reset_gpio_number, 1);
    tlsc6x_irq_disable();
    usleep_range(10000, 11000);
    gpio_set_output(pdata->reset_gpio_number, 0);
    msleep(20);
    gpio_set_output(pdata->reset_gpio_number, 1);
    msleep(30);
    tlsc6x_irq_enable();
}

void tlsc6x_tpd_reset_active(void)
{
    struct tlsc6x_platform_data *pdata = g_tp_drvdata->platform_data;

    TLSC_FUNC_ENTER();

    gpio_configure(pdata->reset_gpio_number, GPIO_DIR_OUTPUT);
    gpio_set_output(pdata->reset_gpio_number, 1);
    gpio_set_output(pdata->reset_gpio_number, 0);
    msleep(20);
    gpio_set_output(pdata->reset_gpio_number, 1);
    msleep(2);

}

static void tlsc6x_tpd_reset(void)
{
    TLSC_FUNC_ENTER();
    if (g_tp_drvdata->needKeepRamCode) {
        return;
    }

    tlsc6x_tpd_reset_force();
}

static int tlsc6x_do_suspend(void)
{
    TLSC_FUNC_ENTER();

#ifdef TLSC_TPD_PROXIMITY
    if (tpd_prox_active) {
        real_suspend_flag = 0;
        return 0;
    }
#endif

#ifdef TLSC_ESD_HELPER_EN
    hrtimer_cancel(&tpd_esd_kthread_timer);
#ifdef PX_FAST_RECOVERY
    hrtimer_cancel(&tpd_esd_kthread_timer_status);
#endif
#endif

#ifdef TLSC_GESTURE
    if (gesture_enable == 1) {
        tlsc6x_irq_disable();
        gesture_state = 0x01;
        enable_irq_wake(g_tp_drvdata->platform_data->irq_gpio_number);
        if(tlsc6x_write_reg(this_client, 0xd0, 0x01) < 0) {
        tlsc_err("tlsc6x error::enter gesture fail!\n");
    }
        tlsc6x_irq_enable();
        //__pm_stay_awake(&gesture_timeout_wakelock);
        real_suspend_flag = 1;
        return 0;
    }
#endif

    tlsc6x_irq_disable();

    if (tlsc6x_write_reg(this_client, 0xa5, 0x03) < 0) {
        tlsc_err("tlsc6x error::enter suspend fail!\n");
    }
    real_suspend_flag = 1;
    tlsc6x_clear_report_data(g_tp_drvdata);
    return 0;
}

static int tlsc6x_do_resume(void)
{
    TLSC_FUNC_ENTER();
#ifdef TLSC_ESD_HELPER_EN
    if (real_suspend_flag) {
        hrtimer_start(&tpd_esd_kthread_timer, ktime_set(3, 0), HRTIMER_MODE_REL);
    #ifdef PX_FAST_RECOVERY
        hrtimer_start(&tpd_esd_kthread_timer_status, ktime_set(2, 0), HRTIMER_MODE_REL);
    #endif
    }
#endif

    queue_work(g_tp_drvdata->tp_resume_workqueue, &g_tp_drvdata->resume_work);
    return 0;
}

#if defined(CONFIG_ADF) || (defined(CONFIG_FB))
static int tlsc6x_adf_suspend(void)
{
    TLSC_FUNC_ENTER();

    return tlsc6x_do_suspend();
}

static int tlsc6x_adf_resume(void)
{
    TLSC_FUNC_ENTER();

    return tlsc6x_do_resume();
}
#elif defined(CONFIG_HAS_EARLYSUSPEND)
static void tlsc6x_ts_suspend(struct early_suspend *handler)
{
    TLSC_FUNC_ENTER();

    tlsc6x_do_suspend();
}

static void tlsc6x_ts_resume(struct early_suspend *handler)
{
    TLSC_FUNC_ENTER();

    tlsc6x_do_resume();
}
#endif

static void tlsc6x_resume_work(struct work_struct *work)
{
    TLSC_FUNC_ENTER();

#ifdef TLSC_TPD_PROXIMITY
    tlsc6x_prox_ctrl(tpd_prox_active);
    if (tpd_prox_active && (real_suspend_flag == 0)) {
        tlsc6x_write_reg(this_client, 0xa0, 0xa0);
        msleep(1);
        return;
    }
#endif

#ifdef TLSC_GESTURE
    if (gesture_enable == 1) {
        disable_irq_wake(g_tp_drvdata->platform_data->irq_gpio_number);
        tlsc6x_irq_disable();
        gesture_state = 0;
        tlsc6x_write_reg(this_client, 0xD0, 0x00);
        //__pm_relax(&gesture_timeout_wakelock);
    }
#endif

    tlsc6x_tpd_reset();

#ifdef TLSC_APK_DEBUG
    if (send_data_flag) {
        msleep(30);
        get_data_start(get_data_buf);
    }
#endif

    if (g_tp_drvdata->needKeepRamCode) {    /* need wakeup cmd in this mode */
        tlsc6x_write_reg(this_client, 0xa5, 0x00);
    }

    tlsc6x_clear_report_data(g_tp_drvdata);

    tlsc6x_irq_enable();

    real_suspend_flag = 0;
}

#if defined(CONFIG_ADF)
/*
 * touchscreen's suspend and resume state should rely on screen state,
 * as fb_notifier and early_suspend are all disabled on our platform,
 * we can only use adf_event now
 */
static int ts_adf_event_handler(struct notifier_block *nb, unsigned long action, void *data)
{

    struct adf_notifier_event *event = data;
    int adf_event_data;

    if (action != ADF_EVENT_BLANK) {
        return NOTIFY_DONE;
    }
    adf_event_data = *(int *)event->data;
    tlsc_info("receive adf event with adf_event_data=%d", adf_event_data);

    switch (adf_event_data) {
    case DRM_MODE_DPMS_ON:
        tlsc6x_adf_resume();
        break;
    case DRM_MODE_DPMS_OFF:
        tlsc6x_adf_suspend();
        break;
    default:
        tlsc_info("receive adf event with error data, adf_event_data=%d", adf_event_data);
        break;
    }

    return NOTIFY_OK;
}
#elif defined(CONFIG_FB)
static int ts_fb_event_handler(struct notifier_block *nb, unsigned long action, void *data)
{

    struct fb_event *event = data;
    int fb_event_data;

    if (action != FB_EVENT_BLANK) {
        return NOTIFY_DONE;
    }
    fb_event_data = *(int *)event->data;
    tlsc_info("receive fb event with adf_event_data=%d", fb_event_data);

    switch (fb_event_data) {
    case FB_BLANK_UNBLANK:
        tlsc6x_adf_resume();
        break;
    case FB_BLANK_POWERDOWN:
        tlsc6x_adf_suspend();
        break;
    default:
        tlsc_info("receive fb event with error data, fb_event_data=%d", fb_event_data);
        break;
    }

    return NOTIFY_OK;
}

#endif

static int tlsc6x_hw_init(struct tlsc6x_data *drvdata)
{
    struct tlsc6x_platform_data *pdata = drvdata->platform_data;

    TLSC_FUNC_ENTER();

    gpio_configure(pdata->reset_gpio_number, GPIO_DIR_OUTPUT);
    gpio_set_output(pdata->reset_gpio_number, 1);

    gpio_configure(pdata->irq_gpio_number, GPIO_DIR_INPUT);

    return 0;
OUT:

    return -EPERM;
}

static struct tlsc6x_platform_data *tlsc6x_parse_dt(const char *path)
{
    int ret;
    struct tlsc6x_platform_data *pdata;

    TLSC_FUNC_ENTER();

    pdata = kzalloc(sizeof(*pdata), GFP_KERNEL);
    if (!pdata) {
        dev_err(dev, "Could not allocate struct tlsc6x_platform_data");
        return NULL;
    }

    int np = fdt_get_node_offset_by_path(path);

    if (fdt_get_property_string_index(np, "i2c-devpath", 0, &g_tp_drvdata->client->adapter))
	    return NULL;

    if (fdt_get_property_u_32_index(np, "reg", 0, (u32 *)&g_tp_drvdata->client->addr))
	    return NULL;

    fdt_get_property_u_32_index(np, "tlsc6x,reset-gpio", 0, &pdata->reset_gpio_number);

    fdt_get_property_u_32_index(np, "tlsc6x,irq-gpio", 0, &pdata->irq_gpio_number);

#ifdef TOUCH_VIRTUAL_KEYS
    ret = of_property_read_u32(np, "have-virtualkey", &pdata->have_virtualkey);
    if (ret)dev_err(dev, "have-virtualkey undefined!");

    if (pdata->have_virtualkey) {
        ret = of_property_read_u32_array(np, "virtualkeys", pdata->virtualkeys, 12);
    if (ret) {
        dev_err(dev, "fail to get virtualkeys\n");
        }
    }
#endif

    ret = fdt_get_property_u_32_index(np, "TP_MAX_X", 0, &pdata->x_res_max);
    if (ret) {
        dev_err(dev, "fail to get TP_MAX_X\n");
        goto fail;
    }

    ret = fdt_get_property_u_32_index(np, "TP_MAX_Y", 0, &pdata->y_res_max);
    if (ret) {
        dev_err(dev, "fail to get TP_MAX_Y\n");
        goto fail;
    }

    return pdata;

fail:
    kfree(pdata);

    return NULL;
}

#if defined TLSC_APK_DEBUG
/* 0:success */
/* 1: no file OR open fail */
/* 2: wrong file size OR read error */
/* -1:op-fial */
int tlsc6x_proc_cfg_update(u8 *dir, int behave)
{
    int ret = 1;
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 10, 0))
    u8 *pbt_buf = NULL;
    u32 fileSize;
    mm_segment_t old_fs;
    static struct file *file = NULL;

    TLSC_FUNC_ENTER();
    tlsc_info("tlsc6x proc-file:%s\n", dir);

    file = filp_open(dir, O_RDONLY, 0);

    if (IS_ERR(file)) {
        tlsc_err("tlsc6x proc-file:open error!\n");
    } else {
        ret = 2;
        old_fs = get_fs();
        set_fs(KERNEL_DS);
        fileSize = file->f_op->llseek(file, 0, SEEK_END);
        tlsc_info("tlsc6x proc-file, size:%d\n", fileSize);
        pbt_buf = kmalloc(fileSize, GFP_KERNEL);

        file->f_op->llseek(file, 0, SEEK_SET);
        if (fileSize == vfs_read(file, (char *)pbt_buf, fileSize, &file->f_pos)) {//kernel_read
            tlsc_info("tlsc6x proc-file, read ok1!\n");
            ret = 3;
        }

        if (ret == 3) {
            auto_upd_busy = 1;
            tlsc6x_irq_disable();
            msleep(1000);
//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
            //__pm_wakeup_event(&tlsc6x_wakelock, msecs_to_jiffies(2000));
//#else
            //wake_lock_timeout(&tlsc6x_wakelock, msecs_to_jiffies(2000));
//#endif
            if (behave == 0) {
                if (fileSize == 204) {
                    ret = tlsx6x_update_running_cfg((u16 *) pbt_buf);
                } else if (fileSize > 0x400) {
                    tlsc6x_load_ext_binlib((u8 *) pbt_buf, (u16) fileSize);
                }
            } else if (behave == 1) {
                if (fileSize == 204) {
                    ret = tlsx6x_update_burn_cfg((u16 *) pbt_buf);
                } else if (fileSize > 0x400) {
                    ret = tlsc6x_update_f_combboot((u8 *) pbt_buf, (u16) fileSize);
                }
                tlsc6x_tpd_reset();
            }
            tlsc6x_irq_enable();
            auto_upd_busy = 0;
        }

        filp_close(file, NULL);
        set_fs(old_fs);

        kfree(pbt_buf);
    }
#endif

    return ret;
}

#endif

#ifdef TLSC_ATTR_GROUP_DEBUG
#ifdef TLSC_APK_DEBUG
unsigned char proc_out_len;
unsigned char proc_out_buf[256];

unsigned char debug_type;
unsigned char iic_reg[2];
unsigned char sync_flag_addr[3];
unsigned char sync_buf_addr[2];
unsigned char reg_len;

static struct proc_dir_entry *tlsc6x_proc_entry = NULL;

static int debug_read(char *writebuf, int writelen, char *readbuf, int readlen)
{
    int ret = 0;

    mutex_lock(&i2c_rw_access);
    tlsc6x_set_dd_mode_sub();

    ret = tlsc6x_i2c_read_sub(this_client, writebuf, writelen, readbuf, readlen);

    tlsc6x_set_nor_mode_sub();
    mutex_unlock(&i2c_rw_access);
    if (ret > 0) {
        ret = readlen;
    }
    return ret;
}

static int debug_write(char *writebuf, int writelen)
{
    int ret = 0;

    mutex_lock(&i2c_rw_access);
    tlsc6x_set_dd_mode_sub();

    ret = tlsc6x_i2c_write_sub(this_client, writebuf, writelen);

    tlsc6x_set_nor_mode_sub();
    mutex_unlock(&i2c_rw_access);
    if (ret > 0) {
        ret = writelen;
    }
    return ret;
}

static int debug_read_sync(char *writebuf, int writelen, char *readbuf, int readlen)
{
    int ret = 0;
    int retryTime;

    mutex_lock(&i2c_rw_access);
    tlsc6x_set_dd_mode_sub();
    sync_flag_addr[2] = 1;
    ret = tlsc6x_i2c_write_sub(this_client, sync_flag_addr, 3);

    retryTime = 100;
    do {
        ret = tlsc6x_i2c_read_sub(this_client, sync_flag_addr, 2, &sync_flag_addr[2], 1);
        if (ret < 0) {
            mutex_unlock(&i2c_rw_access);
            return ret;
        }
        retryTime--;
    } while (retryTime > 0 && sync_flag_addr[2] == 1);
    if (retryTime == 0 && sync_flag_addr[2] == 1) {
        mutex_unlock(&i2c_rw_access);
        return -EFAULT;
    }
    if (ret >= 0) {
        /* read data */
        ret = tlsc6x_i2c_read_sub(this_client, sync_buf_addr, 2, readbuf, readlen);
    }

    tlsc6x_set_nor_mode_sub();
    mutex_unlock(&i2c_rw_access);
    if (ret > 0) {
        ret = readlen;
    }
    return ret;
}
#ifdef TLSC_TPD_PROXIMITY
static int tlsc6x_prox_ctrl(int enable);
#endif
static int tlsc6x_rawdata_test_3535allch(u8 *buf, int len)
{
    int ret;
    int retryTime;
    u8 writebuf[4];
    buf[len] = '\0';
    ret = 0;
    tlsc6x_irq_disable();
    g_tp_drvdata->esdHelperFreeze = 1;
    tlsc6x_tpd_reset();
    printk("jiejianadd:tlsc6x_rawdata_test_3535allch\n");
    if (tlsc6x_load_ext_binlib((u8 *) &buf[2], len - 2)) {
        ret = -EIO;
    }
    msleep(30);

    mutex_lock(&i2c_rw_access);
    //write addr
    writebuf[0] = 0x9F;
    writebuf[1] = 0x20;
    writebuf[2] = 48;
    writebuf[3] = 0xFF;
    ret = tlsc6x_i2c_write_sub(this_client, writebuf, 4);
    writebuf[0] = 0x9F;
    writebuf[1] = 0x24;
    writebuf[2] = 1;

    ret = tlsc6x_i2c_write_sub(this_client, writebuf, 3);
    retryTime = 100;
    do {
        ret = tlsc6x_i2c_read_sub(this_client, writebuf, 2, &writebuf[2], 1);
        if (ret < 0) {
            break;
        }
        retryTime--;
        msleep(30);
    } while (retryTime > 0 && writebuf[2] == 1);

    if (ret >= 0) {
        writebuf[0] = 0x9F;
        writebuf[1] = 0x26;
        ret = tlsc6x_i2c_read_sub(this_client, writebuf, 2, proc_out_buf, 96);
        if (ret >= 0) {
            proc_out_len = 96;
        }
    }

    mutex_unlock(&i2c_rw_access);

    tlsc6x_tpd_reset();

    g_tp_drvdata->esdHelperFreeze = 0;
    tlsc6x_irq_enable();
    return ret;
}

static ssize_t tlsc6x_proc_write(struct file *filp, const char __user *buff, size_t len, loff_t *data)
{
    int ret;
    int buflen = len;
    unsigned char *local_buf;
    if (buflen > 4100) {
        return -EFAULT;
    }
    local_buf = kmalloc(buflen + 1, GFP_KERNEL);
    if (local_buf == NULL) {
        tlsc_err("%s,Can not malloc the buf!\n", __func__);
        return -EFAULT;
    }
    if (copy_from_user(local_buf, buff, buflen)) {
        tlsc_err("%s:copy from user error\n", __func__);
        return -EFAULT;
    }
    ret = 0;
    debug_type = local_buf[0];
    /* format:cmd+para+data0+data1+data2... */
    switch (local_buf[0]) {
    case 0:     /* cfg version */
        proc_out_len = 4;
        proc_out_buf[0] = g_tlsc6x_cfg_ver;
        proc_out_buf[1] = g_tlsc6x_cfg_ver >> 8;
        proc_out_buf[2] = g_tlsc6x_cfg_ver >> 16;
        proc_out_buf[3] = g_tlsc6x_cfg_ver >> 24;
        break;
    case 1:
        local_buf[buflen] = '\0';
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 10, 0))
        if (tlsc6x_proc_cfg_update(&local_buf[2], 0) < 0) {
            len = -EIO;
        }
#endif
        break;
    case 2:
        local_buf[buflen] = '\0';
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 10, 0))

        if (tlsc6x_proc_cfg_update(&local_buf[2], 1) < 0) {
            len = -EIO;
        }
#endif
        break;
    case 3:
        ret = debug_write(&local_buf[1], len - 1);
        break;
    case 4:     /* read */
        reg_len = local_buf[1];
        iic_reg[0] = local_buf[2];
        iic_reg[1] = local_buf[3];
        break;
    case 5:     /* read with sync */
        ret = debug_write(&local_buf[1], 4);    /* write size */
        if (ret >= 0) {
            ret = debug_write(&local_buf[5], 4);    /* write addr */
        }
        sync_flag_addr[0] = local_buf[9];
        sync_flag_addr[1] = local_buf[10];
        sync_buf_addr[0] = local_buf[11];
        sync_buf_addr[1] = local_buf[12];
        break;
    case 8: // Force reset ic
        tlsc6x_tpd_reset_force();
        break;
    case 9: // Force reset ic
        ret = tlsc6x_rawdata_test_3535allch(local_buf, buflen);
        break;
    case 14:    /* e, esd control */
        g_tp_drvdata->esdHelperFreeze = (int)local_buf[1];
        break;
    case 15:
        memset(get_data_buf, 0x00, (sizeof(char) * 8));
        memcpy(get_data_buf, local_buf, (sizeof(char) * 8));
        get_data_start(get_data_buf);

        send_data_flag = 1;
        send_count = 0;
        get_data_flag = 0;
        break;
    case 16:
        get_data_stop();
        break;
    default:
        break;
    }
    if (ret < 0) {
        len = ret;
    }
    kfree(local_buf);
    return len;
}

static ssize_t tlsc6x_proc_read(struct file *filp, char __user *page, size_t len, loff_t *pos)
{
    int ret = 0;
    if (*pos != 0) {
        return 0;
    }
    switch (debug_type) {
    case 0:     /* version information */
        proc_out_len = 4;
        proc_out_buf[0] = g_tlsc6x_cfg_ver;
        proc_out_buf[1] = g_tlsc6x_cfg_ver >> 8;
        proc_out_buf[2] = g_tlsc6x_cfg_ver >> 16;
        proc_out_buf[3] = g_tlsc6x_cfg_ver >> 24;
        if (copy_to_user(page, proc_out_buf, proc_out_len)) {
            ret = -EFAULT;
        } else {
            ret = proc_out_len;
        }
        break;
    case 1:
        break;
    case 2:
        break;
    case 3:
        break;
    case 4:
        len = debug_read(iic_reg, reg_len, proc_out_buf, len);
        if (len > 0) {
            if (copy_to_user(page, proc_out_buf, len)) {
                ret = -EFAULT;
            } else {
                ret = len;
            }
        } else {
            ret = len;
        }
        break;
    case 5:
        len = debug_read_sync(iic_reg, reg_len, proc_out_buf, len);
        if (len > 0) {
            if (copy_to_user(page, proc_out_buf, len)) {
                ret = -EFAULT;
            } else {
                ret = len;
            }
        } else {
            ret = len;
        }
        break;
    case 9:
        if (proc_out_buf > 0) {
            if (copy_to_user(page, proc_out_buf, len)) {
                ret = -EFAULT;
            } else {
                ret = proc_out_len;
            }
        }
        break;
    case 15:
        if (1 == get_data_flag) {
            get_data_flag = 0;
            if (copy_to_user(page, buf_out, len)) {
                ret = -EFAULT;
            } else {
                ret = len;
            }
        } else {
            ret = -EFAULT;
        }

        break;
    default:
        break;
    }
    if (ret > 0) {
        *pos += ret;
    }

    return ret;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static struct proc_ops tlsc6x_proc_ops = {
    .proc_read = tlsc6x_proc_read,
    .proc_write = tlsc6x_proc_write,
};
#else
static struct file_operations tlsc6x_proc_ops = {
    .owner = THIS_MODULE,
    .read = tlsc6x_proc_read,
    .write = tlsc6x_proc_write,
};
#endif

void tlsc6x_release_apk_debug_channel(void)
{
    if (tlsc6x_proc_entry) {
#if (LINUX_VERSION_CODE > KERNEL_VERSION(3, 10, 0))
        proc_remove(tlsc6x_proc_entry);
#else
        remove_proc_entry("tlsc6x-debug", NULL);
#endif
    }
}

int tlsc6x_create_apk_debug_channel(struct i2c_client *client)
{
#if (LINUX_VERSION_CODE > KERNEL_VERSION(3, 10, 0))
    tlsc6x_proc_entry = proc_create("tlsc6x-debug", 0777, NULL, &tlsc6x_proc_ops);
#else
    tlsc6x_proc_entry = create_proc_entry("tlsc6x-debug", 0777, NULL);
#endif
    if (tlsc6x_proc_entry == NULL) {
        dev_err(&client->dev, "Couldn't create proc entry!\n");
        return -ENOMEM;
    }
    dev_info(&client->dev, "Create proc entry success!\n");

    return 0;
}
#endif

static ssize_t show_tlsc_version(struct device *dev,
                                 struct device_attribute *attr,
                                 char *buf)
{
    u8 reg[2];
    u8 readBuf[4];
    char *ptr = buf;
    u16 vender_id, project_id;
    mutex_lock(&i2c_rw_access);
    tlsc6x_set_dd_mode_sub();

    reg[0] = 0x80;
    reg[1] = 0x04;
    tlsc6x_i2c_read_sub(this_client, reg, 2, readBuf, 2);
    ptr += sprintf(ptr, "The boot version is %04X.\n", (readBuf[0] + (readBuf[1] << 8)));

    if (g_mccode == 0) {
        reg[0] = 0xD6;
        reg[1] = 0xE0;
    } else {
        reg[0] = 0x9E;
        reg[1] = 0x00;
    }
    tlsc6x_i2c_read_sub(this_client, reg, 2, readBuf, 4);
    ptr += sprintf(ptr, "The config version is %d.\n", readBuf[3] >> 2);

    //vender_id = readBuf[1]>>1;
    vender_id = (readBuf[1] >> 1) | ((readBuf[2] & 0xc0) << 1);
    project_id = (((readBuf[1] & 1) << 8) | readBuf[0]) | ((readBuf[2] & 0x30) << 5);
    ptr += sprintf(ptr, "The vender id is %d, the project id is %d,the vender name is ", vender_id, project_id);

    switch (vender_id) {
    case 1:
        ptr += sprintf(ptr, "xufang");
        break;
    case 2:
        ptr += sprintf(ptr, "xuri");
        break;
    case 3:
        ptr += sprintf(ptr, "yuye");
        break;
    case 26:
        ptr += sprintf(ptr, "hz");
        break;
    case 29:
        ptr += sprintf(ptr, "dawosi");
        break;
    default:
        ptr += sprintf(ptr, "unknown");
        break;
    }
    ptr += sprintf(ptr, ".\n");

    tlsc6x_set_nor_mode_sub();
    mutex_unlock(&i2c_rw_access);


    return (ptr - buf);
}

static ssize_t store_tlsc_version(struct device *dev,
                                  struct device_attribute *attr, const char *buf, size_t count)
{

    return -EPERM;
}

static ssize_t show_tlsc_info(struct device *dev,
                              struct device_attribute *attr,
                              char *buf)
{
    char *ptr = buf;
    ptr += sprintf(ptr, "Max finger number is %0d.\n", TS_MAX_FINGER);
    ptr += sprintf(ptr, "Int irq is %d.\n", g_tp_drvdata->platform_data->irq_gpio_number);
    ptr += sprintf(ptr, "I2c address is 0x%02X(0x%02X).\n", this_client->addr, (this_client->addr) << 1);

    return (ptr - buf);
}

static ssize_t store_tlsc_info(struct device *dev,
                               struct device_attribute *attr, const char *buf, size_t count)
{

    return -EPERM;
}

static ssize_t show_tlsc_ps(struct device *dev,
                            struct device_attribute *attr,
                            char *buf)
{
    char *ptr = buf;
#ifdef TLSC_TPD_PROXIMITY

    ptr += sprintf(ptr, "%d\n", tpd_prox_active);
#else
    ptr += sprintf(ptr, "No proximity function.\n");
#endif

    return (ptr - buf);
}

static ssize_t store_tlsc_ps(struct device *dev,
                             struct device_attribute *attr, const char *buf, size_t count)
{
#ifdef TLSC_TPD_PROXIMITY
    if (buf[0] == '0') {
        tlsc6x_prox_ctrl(0);
        //ps off

    } else if (buf[0] == '1') {
        //ps on
        tlsc6x_prox_ctrl(1);
    }
#endif
    return count;
}

static ssize_t show_tlsc_esd(struct device *dev,
                             struct device_attribute *attr,
                             char *buf)
{
    char *ptr = buf;
#ifdef TLSC_ESD_HELPER_EN

    ptr += sprintf(ptr, "%d\n", g_tp_drvdata->esdHelperFreeze);
#else
    ptr += sprintf(ptr, "No esd function.\n");
#endif

    return (ptr - buf);
}

static ssize_t store_tlsc_esd(struct device *dev,
                              struct device_attribute *attr, const char *buf, size_t count)
{
#ifdef TLSC_ESD_HELPER_EN
    if (buf[0] == '0') {
        g_tp_drvdata->esdHelperFreeze = 0;
        //esd on

    } else if (buf[0] == '1') {
        //esd off
        g_tp_drvdata->esdHelperFreeze = 1;
    }
#endif
    return count;
}

static ssize_t show_tlsc_reset(struct device *dev,
                               struct device_attribute *attr,
                               char *buf)
{
    return -EPERM;
}

static ssize_t store_tlsc_reset(struct device *dev,
                                struct device_attribute *attr, const char *buf, size_t count)
{
    if (buf[0] == '1') {
        tlsc6x_tpd_reset_force();
    }

    return count;
}

static ssize_t show_tlsc_lcm_test(struct device *dev,
                                  struct device_attribute *attr,
                                  char *buf)
{
    return -EPERM;
}

static ssize_t store_tlsc_lcm_test(struct device *dev,
                                   struct device_attribute *attr, const char *buf, size_t count)
{
    int ret = 0;

    if (buf[0] == '1') {
        g_tp_drvdata->esdHelperFreeze = 1;
        ret = tlsc6x_write_reg(this_client, 0xa5, 0x03);
        if (ret < 0) {
            tlsc_err("tlsc6x error::setup lcm_test fail!\n");
        }
    } else if (buf[0] == '0') {
        g_tp_drvdata->esdHelperFreeze = 0;
        ret = tlsc6x_write_reg(this_client, 0xa5, 0x00);
    }

    return count;
}


static ssize_t show_tlsc_gesture(struct device *dev,
                                 struct device_attribute *attr,
                                 char *buf)
{
    char *ptr = buf;
#ifdef TLSC_GESTURE

    ptr += sprintf(ptr, "%d\n", gesture_enable);
#else
    ptr += sprintf(ptr, "No gesture function.\n");
#endif

    return (ptr - buf);
}

static ssize_t store_tlsc_gesture(struct device *dev,
                                  struct device_attribute *attr, const char *buf, size_t count)
{
#ifdef TLSC_GESTURE
    if (buf[0] == '0') {
        //gesture off
        gesture_enable = 0;

    } else if (buf[0] == '1') {
        //gesture on
        gesture_enable = 1;
    }
#endif
    return count;
}
u8 readFlashbuf[204];


static ssize_t show_tlsc_debug_flash(struct device *dev,
                                     struct device_attribute *attr,
                                     char *buf)
{
    char *ptr = buf;
    int i;

    for (i = 0; i < 204; i++) {
        ptr += sprintf(ptr, "%d,", readFlashbuf[i]);
    }

    ptr += sprintf(ptr, "\n");

    return (ptr - buf);
}

extern unsigned char fw_fcode_burn[2024];

int writeFlash(u8 *buf, u16 addr, int len)
{
    auto_upd_busy = 1;
    tlsc6x_irq_disable();
    if (tlsc6x_download_ramcode(fw_fcode_burn, sizeof(fw_fcode_burn))) {
        tlsc_err("Tlsc6x:write flash error:ram-code error!\n");
        return -EPERM;
    }

    if (tlsc6x_write_burn_space((unsigned char *)buf, addr, len)) {
        tlsc_err("Tlsc6x:write flash  fail!\n");
        return -EPERM;
    }
    tlsc6x_set_nor_mode();

    tlsc6x_tpd_reset();

    auto_upd_busy = 0;

    tlsc6x_irq_enable();
    return 0;
}

int readFlash(u16 addr, int len)
{
    auto_upd_busy = 1;
    tlsc6x_irq_disable();
    if (tlsc6x_download_ramcode(fw_fcode_burn, sizeof(fw_fcode_burn))) {
        tlsc_err("Tlsc6x:write flash error:ram-code error!\n");
        return -EPERM;
    }

    if (tlsc6x_read_burn_space((unsigned char *)readFlashbuf, addr, len)) {
        tlsc_err("Tlsc6x:write flash  fail!\n");
        return -EPERM;
    }
    tlsc6x_set_nor_mode();

    tlsc6x_tpd_reset();

    auto_upd_busy = 0;

    tlsc6x_irq_enable();
    return 0;
}

static ssize_t store_tlsc_debug_flash(struct device *dev,
                                      struct device_attribute *attr, const char *buf, size_t count)
{
    u8 wbuf[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (buf[0] == '0') {
        //gesture off


    } else if (buf[0] == '1') {
        //gesture on
        tlsc_info("not support!\n");
    } else if (buf[0] == '2') {
        //gesture on
        writeFlash(wbuf, 0, 16);
    } else if (buf[0] == '3') {
        //gesture on
        writeFlash(wbuf, 0x8000, 16);
    } else if (buf[0] == '4') {
        //gesture on
        readFlash(0xF000, 204);
    } else if (buf[0] == '5') {
        //gesture on
        readFlash(0, 204);
    } else if (buf[0] == '6') {
        //gesture on
        readFlash(0x8000, 204);
    }

    return count;
}

static ssize_t show_tlsc_fw_update(struct device *dev,
                                   struct device_attribute *attr, char *buf)
{
    char *ptr = buf;
    int ret;
    u8 *pupd;
    const struct firmware *fw = NULL;
    char fwname[50] = { 0 };

    snprintf(fwname, sizeof(fwname), "chsc_ctp_fw.bin");
    ret = request_firmware(&fw, fwname, &this_client->dev);
    if (ret) {
        ptr += sprintf(ptr, "Update fail, unable to open firmware %s\n", fwname);
        return (ptr - buf);
    } else {
        ptr += sprintf(ptr, "open %s success,firmware size is %lu\n", fwname, fw->size); //or %d
    }
    tlsc6x_irq_disable();
    g_tp_drvdata->esdHelperFreeze = 1;
    if (fw->size > (64 * 1024)) {
        ptr += sprintf(ptr, "fw->size is %lu, too big file(>64KB)\n", fw->size);
        goto exit;
    }

    /* alloc successive memory */
    pupd = kzalloc(fw->size, GFP_KERNEL);
    if (!pupd) {
        ptr += sprintf(ptr, "Update fail, kzalloc %lu bytes fail\n", fw->size);
        goto exit;
    }

    memcpy(pupd, fw->data, fw->size);
    if (fw->size == 204) {
        ret = tlsx6x_update_burn_cfg((u16 *)pupd);
        if (ret == 0) {
            ptr += sprintf(ptr, "update cfg success\n");
        } else {
            ptr += sprintf(ptr, "update cfg failed\n");
        }
    } else if (fw->size > 0x400) {
        ret = tlsc6x_update_f_combboot((u8 *)pupd, (u16)fw->size);
        if (ret == 0) {
            ptr += sprintf(ptr, "update boot success\n");
        } else {
            ptr += sprintf(ptr, "update boot failed\n");
        }
    }
    tlsc6x_tpd_reset_force();
    kfree(pupd);

exit:
    g_tp_drvdata->esdHelperFreeze = 0;
    tlsc6x_irq_enable();
    release_firmware(fw);
    return (ptr - buf);

}

static ssize_t store_tlsc_fw_update(struct device *dev,
                                    struct device_attribute *attr, const char *buf, size_t count)
{

    return -EPERM;
}

static DEVICE_ATTR(tlsc_flash_ctl, 0664, show_tlsc_debug_flash, store_tlsc_debug_flash);
static DEVICE_ATTR(tlsc_version, 0664, show_tlsc_version, store_tlsc_version);
static DEVICE_ATTR(tlsc_tp_info, 0664, show_tlsc_info, store_tlsc_info);
static DEVICE_ATTR(tlsc_ps_ctl, 0664, show_tlsc_ps, store_tlsc_ps);
static DEVICE_ATTR(tlsc_esd_ctl, 0664, show_tlsc_esd, store_tlsc_esd);
static DEVICE_ATTR(tlsc_reset_ctl, 0664, show_tlsc_reset, store_tlsc_reset);
static DEVICE_ATTR(tlsc_lcm_ctl, 0664, show_tlsc_lcm_test, store_tlsc_lcm_test);
static DEVICE_ATTR(tlsc_gs_ctl, 0664, show_tlsc_gesture, store_tlsc_gesture);
static DEVICE_ATTR(tlsc_fw_update, 0664, show_tlsc_fw_update, store_tlsc_fw_update);

static struct attribute *tlsc_attrs[] = {
    &dev_attr_tlsc_version.attr,
    &dev_attr_tlsc_tp_info.attr,
    &dev_attr_tlsc_ps_ctl.attr,
    &dev_attr_tlsc_esd_ctl.attr,
    &dev_attr_tlsc_reset_ctl.attr,
    &dev_attr_tlsc_lcm_ctl.attr,
    &dev_attr_tlsc_gs_ctl.attr,
    &dev_attr_tlsc_flash_ctl.attr,
    &dev_attr_tlsc_fw_update.attr,
    NULL, // Can not delete this line!!! The phone will reset.
};
static struct attribute_group tlsc_attr_group = {
    .attrs = tlsc_attrs,
};
#endif

#ifdef TLSC_ESD_HELPER_EN
unsigned char g_tlsc6x_esdtar = 0x36;
unsigned char g_tlsc6x_esdactive = 0;

static int esd_check_work(void)
{
    int ret = -1;
    u8 test_val = 0;

    TLSC_FUNC_ENTER();

    g_tlsc6x_esdactive = 0;

    if (g_tp_drvdata->esdHelperFreeze) {
        g_tlsc6x_esdactive = 1;
        return 1;
    }

    ret = tlsc6x_read_reg(this_client, 0xa3, &test_val);

    if (ret < 0) {      /* maybe confused by some noise,so retry is make sense. */
        msleep(10);
        ret = tlsc6x_read_reg(this_client, 0xa3, &test_val);
    }

    if (ret >= 0) {
        if (g_tlsc6x_esdtar != test_val) {
            ret = -1;
        }
    }
    if (ret < 0) {
        tlsc6x_tpd_reset_force();

        tlsc6x_clear_report_data(g_tp_drvdata);

        tlsc_err("read 0xa3 fail \n");

#ifdef TLSC_TPD_PROXIMITY
        tlsc6x_prox_ctrl(tpd_prox_active);
#endif
    }

#ifdef TLSC_TPD_PROXIMITY
    if (tpd_prox_active) {
        /* ps-function enabled, but tp lost this cmd  */
        if (tlsc6x_read_reg(this_client, 0xb0, &test_val) >= 0) {
            if (test_val != 0x01) {
                tlsc6x_prox_ctrl(tpd_prox_active);
            }
        }
    }
#endif

    g_tlsc6x_esdactive = 1;

    return ret;
}

static int esd_checker_handler(void *unused)
{
    ktime_t ktime;

    do {
        wait_event_interruptible(tpd_esd_waiter, tpd_esd_flag != 0);
        tpd_esd_flag = 0;

        ktime = ktime_set(3, 0);
        hrtimer_start(&tpd_esd_kthread_timer, ktime, HRTIMER_MODE_REL);

        if (g_tp_drvdata->esdHelperFreeze) {
            continue;
        }
#if defined TLSC_APK_DEBUG
        if (auto_upd_busy) {
            continue;
        }
#endif
        esd_check_work();

    } while (!kthread_should_stop());

    return 0;
}

enum hrtimer_restart tpd_esd_kthread_hrtimer_func(struct hrtimer *timer)
{
    tpd_esd_flag = 1;
    wake_up_interruptible(&tpd_esd_waiter);

    return HRTIMER_NORESTART;
}

#ifdef PX_FAST_RECOVERY
static int esd_checker_handler_status(void *unused)
{
    static int esd_check_loop ;

    ktime_t ktime;

    esd_check_loop = 0;

    do {
        wait_event_interruptible(tpd_esd_waiter_status, tpd_esd_flag_status != 0);
        tpd_esd_flag_status = 0;

        ktime = ktime_set(2, 0);
        hrtimer_start(&tpd_esd_kthread_timer_status, ktime, HRTIMER_MODE_REL);

        if (g_tp_drvdata->esdHelperFreeze) {
            continue;
        }
#if defined TLSC_APK_DEBUG
        if (auto_upd_busy) {
            continue;
        }
#endif
        if (1 != g_tlsc6x_esdactive) {
            esd_check_loop++;
        } else {
            esd_check_loop = 0;
        }

        if (0 == g_tp_drvdata->esdHelperFreeze) {
            if (esd_check_loop > 1) {
                tlsc6x_tpd_reset();
                tlsc_err("esd_check_loop > 1 \n");
#ifdef TLSC_TPD_PROXIMITY
                tlsc6x_prox_ctrl(tpd_prox_active);
#endif
                esd_check_loop = 0;
            }
        }

    } while (!kthread_should_stop());

    return 0;
}

enum hrtimer_restart tpd_esd_kthread_hrtimer_func_status(struct hrtimer *timer)
{
    tpd_esd_flag_status = 1;
    wake_up_interruptible(&tpd_esd_waiter_status);

    return HRTIMER_NORESTART;
}
#endif
#endif

static int tlsc6x_request_irq_work(void)
{
    int ret = 0;

#if CONFIG_CHSC6X_GETDATA_IN_INTERRUPT
    tlsc6x_i2c_id = hc_i2c_devpath_to_id(g_tp_drvdata->client->adapter);
    if (tlsc6x_i2c_id < 0)
        tlsc_err("invalid i2c-devpath %s, touch data read in task\n", g_tp_drvdata->client->adapter);
    hc_i2c_deferred_init(&tlsc6x_irq_read_req, tlsc6x_irq_read, NULL);
#endif

    gpio_configure(g_tp_drvdata->platform_data->irq_gpio_number, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
    ret = gpio_irq_request(g_tp_drvdata->platform_data->irq_gpio_number, touch_event_thread_handler, 0);

    INIT_WORK(&g_tp_drvdata->work_report, tlsc6x_irq_report_work);
    g_tp_drvdata->tlsc6x_workqueue = create_singlethread_workqueue("tlsc6x_wq");

#if 0
    this_client->irq = gpio_to_irq(g_tp_drvdata->platform_data->irq_gpio_number);

    tlsc_info("The irq node num is %d", this_client->irq);

    ret = request_threaded_irq(this_client->irq,
                               NULL, touch_event_thread_handler,
                               IRQF_TRIGGER_FALLING | IRQF_ONESHOT | IRQF_NO_SUSPEND,
                               "tlsc6x_tpd_irq", NULL);

    ret = devm_request_threaded_irq(this_client->dev,
                                    this_client->irq, NULL, touch_event_thread_handler,
                                    IRQF_TRIGGER_FALLING | IRQF_ONESHOT | IRQF_NO_SUSPEND,
                                    "this_client->name", g_tp_drvdata);
#endif


    if (ret < 0) {
        tlsc_err("Request irq thread error!");
        return  ret;
    }

    return ret;
}

static int tlsc6x_probe(const char *path)
{
#if defined(CONFIG_ADF) || defined(CONFIG_FB)
	int ret = -1;
#endif

#ifdef TLSC_ESD_HELPER_EN
	ktime_t ktime;
#ifdef PX_FAST_RECOVERY
	ktime_t ktime_status;
#endif
#endif

	int err = 0;
	int reset_count;
	struct input_dev *input_dev;
	struct tlsc6x_platform_data *pdata = NULL;

	TLSC_FUNC_ENTER();

	struct i2c_client *client = kzalloc(sizeof(*client), GFP_KERNEL);

	g_tp_drvdata = kzalloc(sizeof(*g_tp_drvdata), GFP_KERNEL);  /* auto clear */
	if (!g_tp_drvdata) {
		err = -ENOMEM;
		goto exit_alloc_data_failed;
	}

	g_tp_drvdata->client = client;

	pdata = tlsc6x_parse_dt(path);
	if (pdata == NULL) {
		err = -ENOMEM;
		tlsc_err("%s: no platform data!!!\n", __func__);
		goto exit_alloc_platform_data_failed;
	}

	this_client = client;
	g_tp_drvdata->platform_data = pdata;

	err = tlsc6x_hw_init(g_tp_drvdata);
	if (err < 0) {
		goto exit_gpio_request_failed;
	}

	reset_count = 0;
	g_is_telink_comp = -EINVAL;
	while (++reset_count <= 2) {
		tlsc6x_tpd_reset();
		g_is_telink_comp = tlsc6x_tp_dect(client);
		if (TLSC_DRV_ERR_OK == g_is_telink_comp) {
			break;
		}
	}

	g_tp_drvdata->needKeepRamCode = g_needKeepRamCode;

	if (TLSC_DRV_ERR_OK == g_is_telink_comp) {
		tlsc6x_tpd_reset();
	} else {
		tlsc_err("tlsc6x:%s, no tlsc6x!\n", __func__);
		err = -ENODEV;
		goto exit_chip_check_failed;
	}

	input_dev = input_allocate_device();
	if (!input_dev) {
		err = -ENOMEM;
		dev_err(&client->dev, "tlsc6x error::failed to allocate input device\n");
		goto exit_input_dev_alloc_failed;
	}
	g_tp_drvdata->input_dev = input_dev;

	__set_bit(ABS_MT_TOUCH_MAJOR, input_dev->absbit);
	__set_bit(ABS_MT_POSITION_X, input_dev->absbit);
	__set_bit(ABS_MT_POSITION_Y, input_dev->absbit);
	__set_bit(ABS_MT_WIDTH_MAJOR, input_dev->absbit);
	__set_bit(KEY_MENU, input_dev->keybit);
	__set_bit(KEY_BACK, input_dev->keybit);
	__set_bit(KEY_HOMEPAGE, input_dev->keybit);
	__set_bit(BTN_TOUCH, input_dev->keybit);
	__set_bit(INPUT_PROP_DIRECT, input_dev->propbit);

#ifdef TLSC_GESTURE
	input_set_capability(input_dev, EV_KEY, KEY_POWER);
	input_set_capability(input_dev, EV_KEY, KEY_LEFT);
	input_set_capability(input_dev, EV_KEY, KEY_RIGHT);
	input_set_capability(input_dev, EV_KEY, KEY_UP);
	input_set_capability(input_dev, EV_KEY, KEY_DOWN);
	input_set_capability(input_dev, EV_KEY, KEY_D);
	input_set_capability(input_dev, EV_KEY, KEY_O);
	input_set_capability(input_dev, EV_KEY, KEY_W);
	input_set_capability(input_dev, EV_KEY, KEY_M);
	input_set_capability(input_dev, EV_KEY, KEY_E);
	input_set_capability(input_dev, EV_KEY, KEY_C);
	input_set_capability(input_dev, EV_KEY, KEY_S);
	input_set_capability(input_dev, EV_KEY, KEY_V);
	input_set_capability(input_dev, EV_KEY, KEY_Z);
	__set_bit(KEY_LEFT,  input_dev->keybit);
	__set_bit(KEY_RIGHT,  input_dev->keybit);
	__set_bit(KEY_UP,  input_dev->keybit);
	__set_bit(KEY_DOWN,  input_dev->keybit);
	__set_bit(KEY_D,  input_dev->keybit);
	__set_bit(KEY_O,  input_dev->keybit);
	__set_bit(KEY_W,  input_dev->keybit);
	__set_bit(KEY_M,  input_dev->keybit);
	__set_bit(KEY_E,  input_dev->keybit);
	__set_bit(KEY_C,  input_dev->keybit);
	__set_bit(KEY_S,  input_dev->keybit);
	__set_bit(KEY_V,  input_dev->keybit);
	__set_bit(KEY_Z,  input_dev->keybit);
#endif

#if MULTI_PROTOCOL_TYPE_B == MULTI_PROTOCOL_TYPE
	input_mt_init_slots(input_dev, TS_MAX_FINGER, 0);
#elif MULTI_PROTOCOL_TYPE_A == MULTI_PROTOCOL_TYPE
	input_set_abs_params(input_dev, ABS_MT_TRACKING_ID, 0, 255, 0, 0);
#endif
	input_set_abs_params(input_dev, ABS_MT_POSITION_X, 0, pdata->x_res_max, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_POSITION_Y, 0, pdata->y_res_max, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_TOUCH_MAJOR, 0, 15, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_WIDTH_MAJOR, 0, 15, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_PRESSURE, 0, 127, 0, 0);
	input_set_abs_params(input_dev, ABS_DISTANCE, 0, 1, 0, 0);  /* give this capability aways */
	set_bit(EV_ABS, input_dev->evbit);
	set_bit(EV_KEY, input_dev->evbit);

	input_dev->name = "tlsc6x_tp";

	err = input_register_device(input_dev);
	if (err) {
		dev_err(&client->dev, "tlsc6x error::failed to register input device: %s\n", input_dev->name);
		goto exit_input_register_device_failed;
	}

#ifdef TLSC_TPD_PROXIMITY
#ifdef SENSOR_HUB_PROX
	tlsc6x_prox_cmd_path_init();
#endif

	//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
	// wakeup_source_create("ps_timeout_wakelock");
	//wakeup_source_add(&ps_timeout_wakelock);
	//#else
	//wake_lock_init(&ps_timeout_wakelock, WAKE_LOCK_SUSPEND, "ps_timeout_wakelock");
	// #endif

	g_tp_drvdata->ps_input_dev = input_allocate_device();
	if (!g_tp_drvdata->ps_input_dev) {
		err = -ENOMEM;
		dev_err(&client->dev, "tlsc6x error::failed to allocate ps-input device\n");
		goto exit_input_register_device_failed;
	}
	g_tp_drvdata->ps_input_dev->name = "proximity_tp";
	set_bit(EV_ABS, g_tp_drvdata->ps_input_dev->evbit);
	input_set_capability(g_tp_drvdata->ps_input_dev, EV_ABS, ABS_DISTANCE);
	input_set_abs_params(g_tp_drvdata->ps_input_dev, ABS_DISTANCE, 0, 1, 0, 0);
	err = input_register_device(g_tp_drvdata->ps_input_dev);
	if (err) {
		dev_err(&client->dev, "tlsc6x error::failed to register ps-input device: %s\n", dev_name(&client->dev));
		goto exit_input_register_device_failed;
	}

#ifdef ALSP_PROX
	tlsc_info("enter alsp!\r\n");
	err = misc_register(&tpd_ps_device);
	if (err) {
		printk("%s: tlsc6x_ps_device register failed\n", __func__);
		goto exit_input_register_device_failed;
	}
#endif
#endif

#ifdef TOUCH_VIRTUAL_KEYS
	if (pdata->have_virtualkey) {
		printk("entry:tlsc6x_virtual_keys_init\n");
		tlsc6x_virtual_keys_init();
	}
#endif

#ifdef TLSC_GESTURE
	//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
	//wakeup_source_create("gesture_timeout_wakelock");
	//wakeup_source_add(&gesture_timeout_wakelock);
	//#else
	// wake_lock_init(&gesture_timeout_wakelock, WAKE_LOCK_SUSPEND, "gesture_timeout_wakelock");
	//#endif
#endif

	INIT_WORK(&g_tp_drvdata->resume_work, tlsc6x_resume_work);
	g_tp_drvdata->tp_resume_workqueue = create_singlethread_workqueue("tlsc6x_resume_work");
	if (!g_tp_drvdata->tp_resume_workqueue) {
		err = -ESRCH;
		goto exit_input_register_device_failed;
	}

	//#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0))
	//wakeup_source_create("tlsc6x_wakelock");
	//wakeup_source_add(&tlsc6x_wakelock);
	// #else
	// wake_lock_init(&tlsc6x_wakelock, WAKE_LOCK_SUSPEND, "tlsc6x_wakelock");
	//#endif

	err = tlsc6x_request_irq_work();
	if (err < 0) {
		dev_err(&client->dev, "tlsc6x error::request irq failed %d\n", err);
		goto exit_irq_request_failed;
	}
#if defined(CONFIG_ADF)
	g_tp_drvdata->fb_notif.notifier_call = ts_adf_event_handler;
	g_tp_drvdata->fb_notif.priority = 1000;
	ret = adf_register_client(&g_tp_drvdata->fb_notif);
	if (ret) {
		dev_err(&client->dev, "tlsc6x error::unable to register fb_notifier: %d", ret);
	}
#elif defined(CONFIG_FB)
	g_tp_drvdata->fb_notif.notifier_call = ts_fb_event_handler;
	ret = fb_register_client(&g_tp_drvdata->fb_notif);
	if (ret) {
		dev_err(&client->dev, "tlsc6x error::unable to register fb_notifier: %d", ret);
	}
#elif defined(CONFIG_HAS_EARLYSUSPEND)
	g_tp_drvdata->early_suspend.level = EARLY_SUSPEND_LEVEL_BLANK_SCREEN + 1;
	g_tp_drvdata->early_suspend.suspend = tlsc6x_ts_suspend;
	g_tp_drvdata->early_suspend.resume = tlsc6x_ts_resume;
	register_early_suspend(&g_tp_drvdata->early_suspend);
#endif

#ifdef TLSC_APK_DEBUG
	tlsc6x_create_apk_debug_channel(client);
#endif

#ifdef TLSC_ATTR_GROUP_DEBUG
	err = sysfs_create_group(&client->dev.kobj, &tlsc_attr_group);
	if (err < 0) {
		tlsc_err("Can not create sysfs group!");
	}
#endif

#ifdef TLSC_ESD_HELPER_EN
	/* esd issue: i2c monitor thread */
	ktime = ktime_set(30, 0);

	hrtimer_init(&tpd_esd_kthread_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	tpd_esd_kthread_timer.function = tpd_esd_kthread_hrtimer_func;
	hrtimer_start(&tpd_esd_kthread_timer, ktime, HRTIMER_MODE_REL);
	kthread_run(esd_checker_handler, 0, "tlsc6x_esd_helper");

#ifdef PX_FAST_RECOVERY
	ktime_status = ktime_set(30, 0);
	hrtimer_init(&tpd_esd_kthread_timer_status, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	tpd_esd_kthread_timer_status.function = tpd_esd_kthread_hrtimer_func_status;
	hrtimer_start(&tpd_esd_kthread_timer_status, ktime_status, HRTIMER_MODE_REL);
	kthread_run(esd_checker_handler_status, 0, "tlsc6x_esd_helper_status");
#endif
#endif

	return 0;

exit_irq_request_failed:
	input_unregister_device(input_dev);
#ifdef TLSC_TPD_PROXIMITY
	if (g_tp_drvdata->ps_input_dev) {
		input_unregister_device(g_tp_drvdata->ps_input_dev);
	}
#endif

exit_input_register_device_failed:
exit_input_dev_alloc_failed:
exit_chip_check_failed:
exit_gpio_request_failed:
exit_alloc_data_failed:
exit_alloc_platform_data_failed:

	return err;
}

static int __init tlsc6x_init(void)
{
    tlsc_info("%s: ++\n", __func__);

    return tlsc6x_probe("/hcrtos/tlsc6x_ts@2e");
}

module_driver(tlsc6x_init, tlsc6x_init, NULL, 1)

MODULE_DESCRIPTION("Chipsemi touchscreen driver");
MODULE_LICENSE("GPL");
