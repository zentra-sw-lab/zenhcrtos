#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/types.h>
#include <time.h>
#include <kernel/ld.h>
#include <kernel/io.h>
#include <kernel/vfs.h>
#include <kernel/module.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include <kernel/soc/soc_common.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/soc/hc17xx/rtc_reg_struct.h>
#include <uapi/linux/rtc.h>

#include <linux/rtc.h>
#include <linux/time64.h>
#include <linux/math64.h>

#define CONFIG_HC_RTC_DEBUG

#define LOG_TAG "rtc"
#define ELOG_OUTPUT_LVL ELOG_LVL_ERROR
#include <kernel/elog.h>

#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC15XX)
#error "hc-rtc is not supported on HC16XX and HC15XX"
#endif

/* RTC clock frequency: 24MHz */
#define RTC_CLOCK_FREQ	24000000

/* RTC base address - HC17XX RTC register base */
#define RTC_BASE_ADDR	(&HCRTC0)

#ifdef CONFIG_HC_RTC_DEBUG
/* Custom ioctl for snapshot register (using unused RTC ioctl number) */
#define RTC_SNAPSHOT_READ	_IOR('p', 0x15, struct rtc_time)	/* Read snapshot time */
#define RTC_SNAPSHOT_CLEAR	_IO('p', 0x16)			/* Clear snapshot register */
#endif

struct rtc_device {
	rtc_reg_t *reg;
};

/* Forward declarations */
static int hc_rtc_read_snapshot(struct rtc_device *dev, struct rtc_time *tm);
static int hc_rtc_clear_snapshot(struct rtc_device *dev);

/*
 * Read current RTC time from hardware
 * Hardware stores 64-bit tick count (24MHz clock)
 * Convert to Unix timestamp (seconds) and then to rtc_time
 */
static int hc_rtc_read_time(struct rtc_device *dev, struct rtc_time *tm)
{
	uint64_t ticks;
	time64_t seconds;

	/* Enable RTC counter */
	dev->reg->rtc_ctrl_reg.rtc_cnt_en = 1;

	/* Trigger capture to update read registers */
	dev->reg->rtc_ctrl_reg.rtc_capture = 1;

	/* Read 64-bit tick count from hardware */
	ticks = (uint64_t)dev->reg->rtc_cnt_read_h_reg.val << 32;
	ticks |= (uint64_t)dev->reg->rtc_cnt_read_l_reg.val;

	/* Convert ticks to seconds (24MHz clock) */
	seconds = ticks / RTC_CLOCK_FREQ;

	/* Convert Unix timestamp to rtc_time */
	rtc_time64_to_tm(seconds, tm);

	return 0;
}

/*
 * Set RTC time to hardware
 * Convert rtc_time to Unix timestamp (seconds), then to ticks (24MHz clock)
 */
static int hc_rtc_set_time(struct rtc_device *dev, struct rtc_time *tm)
{
	time64_t seconds;
	uint64_t ticks;

	/* Convert rtc_time to Unix timestamp (seconds) */
	seconds = rtc_tm_to_time64(tm);

	/* Convert seconds to ticks (24MHz clock) */
	ticks = (uint64_t)seconds * RTC_CLOCK_FREQ;

	/* Write ticks to load registers */
	dev->reg->rtc_load_l_reg.val = (uint32_t)(ticks & 0xffffffff);
	dev->reg->rtc_load_h_reg.val = (uint32_t)(ticks >> 32);

	/* Trigger update to load value into counter */
	dev->reg->rtc_ctrl_reg.rtc_update = 1;

	/* Enable RTC counter */
	dev->reg->rtc_ctrl_reg.rtc_cnt_en = 1;

	return 0;
}

/*
 * Read snapshot time from hardware
 * Snapshot register is updated by hardware when watchdog resets the system
 */
static int hc_rtc_read_snapshot(struct rtc_device *dev, struct rtc_time *tm)
{
	uint64_t ticks;
	time64_t seconds;

	/* Read 64-bit snapshot tick count from hardware */
	ticks = (uint64_t)dev->reg->rtc_snapshot_h_reg.val << 32;
	ticks |= (uint64_t)dev->reg->rtc_snapshot_l_reg.val;

	/* Convert ticks to seconds (24MHz clock) */
	seconds = ticks / RTC_CLOCK_FREQ;

	/* Convert Unix timestamp to rtc_time */
	rtc_time64_to_tm(seconds, tm);

	return 0;
}

/*
 * Clear snapshot register
 */
static int hc_rtc_clear_snapshot(struct rtc_device *dev)
{
	/* Clear snapshot register */
	dev->reg->rtc_ctrl_reg.rtc_snapshot_clr = 1;
	return 0;
}

static int rtc_ioctl(struct file *filep, int cmd, unsigned long arg)
{
	struct inode *inode = filep->f_inode;
	struct rtc_device *dev = inode->i_private;
	struct rtc_time tm;
	void __user *uarg = (void __user *)arg;
	int err = 0;

	if (!dev) {
		return -EIO;
	}

	switch (cmd) {
	case RTC_RD_TIME:
		err = hc_rtc_read_time(dev, &tm);
		if (err < 0)
			return err;
		err = rtc_valid_tm(&tm);
		if (err < 0) {
			log_e("read_time: rtc_time isn't valid\n");
			return err;
		}
		memcpy(uarg, &tm, sizeof(tm));
		break;

	case RTC_SET_TIME:
		memcpy(&tm, uarg, sizeof(tm));
		err = rtc_valid_tm(&tm);
		if (err != 0) {
			log_e("set_time: rtc_time isn't valid\n");
			return err;
		}
		/* Calculate day of week */
		{
			int days;
			int secs;
			time64_t time64 = rtc_tm_to_time64(&tm);
			days = div_s64_rem(time64, 86400, &secs);
			/* day of the week, 1970-01-01 was a Thursday */
			tm.tm_wday = (days + 4) % 7;
		}
		err = hc_rtc_set_time(dev, &tm);
		if (err < 0)
			return err;
		break;

	case RTC_ALM_READ:
	case RTC_ALM_SET:
	case RTC_AIE_ON:
	case RTC_AIE_OFF:
		/* Hardware does not support alarm */
		return -EIO;

#ifdef CONFIG_HC_RTC_DEBUG
	case RTC_SNAPSHOT_READ:
		err = hc_rtc_read_snapshot(dev, &tm);
		if (err < 0)
			return err;
		memcpy(uarg, &tm, sizeof(tm));
		break;

	case RTC_SNAPSHOT_CLEAR:
		err = hc_rtc_clear_snapshot(dev);
		if (err < 0)
			return err;
		break;
#endif

	default:
		return -EINVAL;
	}

	return err;
}

static int rtc_open(struct file *filep)
{
	return 0;
}

static int rtc_close(struct file *filep)
{
	return 0;
}

static ssize_t rtc_read(struct file *filep, char *buf, size_t size)
{
	return 0;
}

static ssize_t rtc_write(struct file *filep, const char *buf, size_t size)
{
	return 0;
}

static const struct file_operations rtc_fops = {
	.open = rtc_open,
	.close = rtc_close,
	.read = rtc_read,
	.write = rtc_write,
	.seek = NULL,
	.ioctl = rtc_ioctl,
	.poll = NULL
#ifndef CONFIG_DISABLE_PSEUDOFS_OPERATIONS
	,
	.unlink = NULL
#endif
};

static struct rtc_device *dev;

static int rtc_init(void)
{
	dev = malloc(sizeof(struct rtc_device));
	if (!dev)
		return -ENOMEM;
	memset(dev, 0, sizeof(struct rtc_device));

	hc_clk_enable(RTC_CLK);

	dev->reg = (rtc_reg_t *)RTC_BASE_ADDR;;

	/* Start up RTC counter */
	dev->reg->rtc_ctrl_reg.rtc_cnt_en = 1;

	register_driver("/dev/rtc", &rtc_fops, 0666, dev);

	return 0;
}

module_arch(rtc, rtc_init, NULL, 0)

