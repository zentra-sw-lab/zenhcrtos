#include <generated/br2_autoconf.h>
#include <asm/irqflags.h>
#include <asm/hazards.h>
#include <linux/compiler.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern unsigned long uxSchedulerSuspended;

void preempt_disable(void)
{
	int temp;

	do {
		__asm__ __volatile__("       .set    mips3                           \n"
				     "       ll      %0, %1                          \n"
				     "       addu    %0, 1                           \n"
				     "       sc      %0, %1                          \n"
				     "       .set    mips0                           \n"
				     : "=&r"(temp), "+m"(uxSchedulerSuspended));
	} while (unlikely(!temp));

	__asm__ __volatile__("" : : : "memory");
}

void preempt_enable_no_resched(void)
{
	int temp;

	__asm__ __volatile__("" : : : "memory");

	do {
		__asm__ __volatile__("       .set    mips3                           \n"
				     "       ll      %0, %1                          \n"
				     "       subu    %0, 1                           \n"
				     "       sc      %0, %1                          \n"
				     "       .set    mips0                           \n"
				     : "=&r"(temp), "+m"(uxSchedulerSuspended));
	} while (unlikely(!temp));
}

void preempt_enable(void)
{
	if (uxInterruptNesting)
		return preempt_enable_no_resched();
	xTaskResumeAll();
}

#if defined(CONFIG_CPU_MIPS74KEF)
void arch_local_irq_disable(void)
{
	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	noat						\n"
	"	.set	noreorder					\n"
	"	.set	mips32r2					\n"
	"	di							\n"
	"	" ____stringify(__irq_disable_hazard) "			\n"
	"	.set	pop						\n"
	: /* no outputs */
	: /* no inputs */
	: "memory");
}

void arch_local_irq_enable(void)
{
	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	noreorder					\n"
	"	.set	noat						\n"
	"	.set	mips32r2					\n"
	"	ei							\n"
	"	" ____stringify(__irq_enable_hazard) "			\n"
	"	.set	pop						\n"
	: /* no outputs */
	: /* no inputs */
	: "memory");
}

unsigned long arch_local_irq_save(void)
{
	unsigned long flags;

	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	noreorder					\n"
	"	.set	noat						\n"
	"	.set	mips32r2					\n"
	"	di	%[flags]					\n"
	"	andi	%[flags], 1					\n"
	"	" ____stringify(__irq_disable_hazard) "			\n"
	"	.set	pop						\n"
	: [flags] "=r" (flags)
	: /* no inputs */
	: "memory");

	return flags;
}

void arch_local_irq_restore(unsigned long flags)
{
	unsigned long __tmp1;

	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	noreorder					\n"
	"	.set	noat						\n"
	"	.set	mips32r2					\n"
	/*
	 * Slow, but doesn't suffer from a relatively unlikely race
	 * condition we're having since days 1.
	 */
	"	beqz	%[flags], 1f					\n"
	"	nop							\n"
	"	ei							\n"
	"	" ____stringify(__irq_disable_hazard) "			\n"
	"1:								\n"
	"	.set	pop						\n"
	: [flags] "=r" (__tmp1)
	: "0" (flags)
	: "memory");
}
#else

void arch_local_irq_disable(void)
{
	preempt_disable();

	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	noat						\n"
	"	mfc0	$1,$12						\n"
	"	ori	$1,0x1						\n"
	"	xori	$1,0x1						\n"
	"	.set	noreorder					\n"
	"	mtc0	$1,$12						\n"
	"	" ____stringify(__irq_disable_hazard) "			\n"
	"	.set	pop						\n"
	: /* no outputs */
	: /* no inputs */
	: "memory");

	preempt_enable_no_resched();
}

void arch_local_irq_enable(void)
{
	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	reorder						\n"
	"	.set	noat						\n"
	"	mfc0	$1,$12						\n"
	"	ori	$1,0x1						\n"
	"	mtc0	$1,$12						\n"
	"	" ____stringify(__irq_enable_hazard) "			\n"
	"	.set	pop						\n"
	: /* no outputs */
	: /* no inputs */
	: "memory");
}

unsigned long arch_local_irq_save(void)
{
	unsigned long flags;

	preempt_disable();

	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	reorder						\n"
	"	.set	noat						\n"
	"	mfc0	%[flags], $12					\n"
	"	ori	$1, %[flags], 0x1				\n"
	"	xori	$1, 0x1						\n"
	"	.set	noreorder					\n"
	"	mtc0	$1, $12						\n"
	"	" ____stringify(__irq_disable_hazard) "			\n"
	"	.set	pop						\n"
	: [flags] "=r" (flags)
	: /* no inputs */
	: "memory");

	preempt_enable_no_resched();

	return flags;
}

void arch_local_irq_restore(unsigned long flags)
{
	unsigned long __tmp1;

	preempt_disable();

	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	noreorder					\n"
	"	.set	noat						\n"
	"	mfc0	$1, $12						\n"
	"	andi	%[flags], 1					\n"
	"	ori	$1, 0x1						\n"
	"	xori	$1, 0x1						\n"
	"	or	%[flags], $1					\n"
	"	mtc0	%[flags], $12					\n"
	"	" ____stringify(__irq_disable_hazard) "			\n"
	"	.set	pop						\n"
	: [flags] "=r" (__tmp1)
	: "0" (flags)
	: "memory");

	preempt_enable_no_resched();
}

#endif
