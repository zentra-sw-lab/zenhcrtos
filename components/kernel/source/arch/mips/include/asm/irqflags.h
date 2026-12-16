#ifndef ___MIPS_ASM_IRQFLAGS_H
#define ___MIPS_ASM_IRQFLAGS_H

#ifndef __ASSEMBLY__

#include <generated/br2_autoconf.h>
#include <asm/hazards.h>
#define ____stringify_1(x...)     #x
#define ____stringify(x...)       ____stringify_1(x)

#define ARCH_IRQ_DISABLED 0
#define ARCH_IRQ_ENABLED 1

void arch_local_irq_disable(void);
unsigned long arch_local_irq_save(void);
void arch_local_irq_restore(unsigned long flags);
void arch_local_irq_enable(void);

static inline unsigned long arch_local_save_flags(void)
{
	unsigned long flags;

	__asm__ __volatile__(
	"	.set	push						\n"
	"	.set	reorder						\n"
	"	mfc0	%[flags], $12					\n"
	"	.set	pop						\n"
	: [flags] "=r" (flags));

	return flags;
}


static inline int arch_irqs_disabled_flags(unsigned long flags)
{
	return !(flags & 1);
}

static inline int arch_irqs_disabled(void)
{
        return arch_irqs_disabled_flags(arch_local_save_flags());
}

#endif /* #ifndef __ASSEMBLY__ */

#endif /* _ASM_IRQFLAGS_H */
