/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __LINUX_PREEMPT_H
#define __LINUX_PREEMPT_H

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

void preempt_disable(void);
void preempt_enable(void);
void preempt_enable_no_resched(void);
#define in_interrupt()		(xPortIsInISR())
#define preemptible()	(xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && !in_interrupt())
#define in_softirq()        in_interrupt()
#define in_atomic()         vTaskIsInCritical()
#define in_irq()           in_interrupt()

#endif /* __LINUX_PREEMPT_H */
