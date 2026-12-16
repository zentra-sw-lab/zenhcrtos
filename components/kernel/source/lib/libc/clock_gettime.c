#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/portable/portmacro.h>
#include "_internal.h"

int clock_gettime(clockid_t clk_id, struct timespec *tp)
{
	time_t sec;
	long usec;

	if (clk_id == CLOCK_MONOTONIC) {
		/* 使用硬件高精度定时器，避免xTaskGetTickCount因中断延迟导致的计数不准确问题 */
		/* 直接获取timespec格式，减少计算量 */
		vPortTimerHrTickGetTimespec(tp);
		return 0;
	}

	if (tp) {
		vPortPlatformTimeGet(&sec, &usec);
		tp->tv_sec = sec;
		tp->tv_nsec = usec*1000;

		return 0;
	}

	return 0;
}
