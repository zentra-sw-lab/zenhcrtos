#ifndef _KERNEL_DRIVERS_HC_RTC_H_
#define _KERNEL_DRIVERS_HC_RTC_H_

#ifdef CONFIG_SOC_HC17XX /* HC17XX only */

#include <sys/types.h>
#include <time.h>
#include <stdint.h>
#include <kernel/soc/hc17xx/rtc_reg_struct.h>
#include <kernel/ld.h>

/* RTC clock frequency: 24MHz */
#define RTC_CLOCK_FREQ	24000000

/**
 * hc_rtc_time_set - Set RTC time by directly accessing hardware registers
 * @sec: seconds (Unix timestamp)
 * @usec: microseconds
 *
 * This function converts seconds and microseconds to 24MHz ticks and
 * writes directly to RTC hardware registers.
 * Used by vPortPlatformTimeSet() in port_timer.c
 */
static inline void hc_rtc_time_set(time_t sec, long usec)
{
	volatile rtc_reg_t *reg = (rtc_reg_t *)&HCRTC0;
	uint64_t count;

	/* Convert seconds and microseconds to 24MHz ticks
	 * 1 second = 24000000 ticks
	 * 1 microsecond = 24 ticks
	 */
	count = (uint64_t)sec * RTC_CLOCK_FREQ + (uint64_t)usec * 24;

	/* Write to load registers */
	reg->rtc_load_l_reg.val = (uint32_t)(count & 0xffffffff);
	reg->rtc_load_h_reg.val = (uint32_t)(count >> 32);

	/* Trigger update to load value into counter */
	reg->rtc_ctrl_reg.rtc_update = 1;
}

/**
 * hc_rtc_time_get - Get RTC time by directly accessing hardware registers
 * @sec: pointer to store seconds (Unix timestamp)
 * @usec: pointer to store microseconds
 *
 * This function reads 24MHz ticks from RTC hardware registers and
 * converts them to seconds and microseconds.
 * Used by vPortPlatformTimeGet() in port_timer.c
 */
static inline void hc_rtc_time_get(time_t *sec, long *usec)
{
	volatile rtc_reg_t *reg = (rtc_reg_t *)&HCRTC0;
	uint64_t count;
	uint32_t rem;

	if (!sec || !usec)
		return;

	/* Trigger capture to update read registers */
	reg->rtc_ctrl_reg.rtc_capture = 1;

	/* Read 64-bit tick count from hardware */
	count = (uint64_t)reg->rtc_cnt_read_l_reg.val;
	count |= (uint64_t)reg->rtc_cnt_read_h_reg.val << 32;

	/* Convert ticks to seconds and microseconds
	 * 1 second = 24000000 ticks
	 * 1 microsecond = 24 ticks
	 */
	*sec = (time_t)(count / RTC_CLOCK_FREQ);
	rem = (uint32_t)(count % RTC_CLOCK_FREQ);
	*usec = rem / 24;
}

/**
 * hc_rtc_time_get_timespec - Get RTC time in timespec format
 * @tp: pointer to struct timespec to store the time
 *
 * This function reads 24MHz ticks from RTC hardware registers and
 * converts them to seconds and nanoseconds in timespec format.
 * Used by vPortTimerHrTickGetTimespec() in port_timer.c
 */
static inline void hc_rtc_time_get_timespec(struct timespec *tp)
{
	volatile rtc_reg_t *reg = (rtc_reg_t *)&HCRTC0;
	uint64_t count;
	uint32_t rem;

	if (!tp)
		return;

	/* Trigger capture to update read registers */
	reg->rtc_ctrl_reg.rtc_capture = 1;

	/* Read 64-bit tick count from hardware */
	count = (uint64_t)reg->rtc_cnt_read_l_reg.val;
	count |= (uint64_t)reg->rtc_cnt_read_h_reg.val << 32;

	/* Convert ticks to seconds and nanoseconds
	 * 1 second = 24000000 ticks = 1000000000 nanoseconds
	 * 1 tick = 1000000000 / 24000000 = 1000 / 24 nanoseconds
	 */
	tp->tv_sec = (time_t)(count / RTC_CLOCK_FREQ);
	rem = (uint32_t)(count % RTC_CLOCK_FREQ);
	tp->tv_nsec = (rem * 1000ULL) / 24;
}

/**
 * hc_rtc_time_get_usec - Get RTC time in microseconds
 * @usec: pointer to store microseconds
 *
 * This function reads 24MHz ticks from RTC hardware registers and
 * converts them to microseconds.
 * Used by uxPortTimerHrTickGet() in port_timer.c
 */
static inline uint64_t hc_rtc_time_get_usec(void)
{
	volatile rtc_reg_t *reg = (rtc_reg_t *)&HCRTC0;
	uint64_t count;

	/* Trigger capture to update read registers */
	reg->rtc_ctrl_reg.rtc_capture = 1;

	/* Read 64-bit tick count from hardware */
	count = (uint64_t)reg->rtc_cnt_read_l_reg.val;
	count |= (uint64_t)reg->rtc_cnt_read_h_reg.val << 32;

	return count / 24;
}

/**
 * hc_rtc_time_get_usec_lo - Get RTC time in microseconds (low 32 bits)
 * @usec: pointer to store microseconds
 *
 * This function reads 24MHz ticks from RTC hardware registers and
 * converts them to microseconds (low 32 bits).
 * Used by uxPortTimerHrTickGetLo() in port_timer.c
 */
static inline uint32_t hc_rtc_time_get_usec_lo(void)
{
	volatile rtc_reg_t *reg = (rtc_reg_t *)&HCRTC0;
	uint32_t count;

	/* Trigger capture to update read registers */
	reg->rtc_ctrl_reg.rtc_capture = 1;

	/* Read 64-bit tick count from hardware */
	count = (uint32_t)reg->rtc_cnt_read_l_reg.val;
	return count / 24;
}

/**
 * hc_rtc_enable - Enable RTC counter
 *
 * This function enables the RTC counter by setting the rtc_cnt_en bit.
 * Used to start the RTC counter in timer initialization.
 */
static inline void hc_rtc_enable(void)
{
	volatile rtc_reg_t *reg = (rtc_reg_t *)&HCRTC0;
	reg->rtc_ctrl_reg.rtc_cnt_en = 1;
}

#endif /* CONFIG_SOC_HC17XX */

#endif /* _KERNEL_DRIVERS_HC_RTC_H_ */

