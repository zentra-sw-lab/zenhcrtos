/*
 * Atomic operations that C can't guarantee us.  Useful for
 * resource counting etc..
 *
 * But use these as seldom as possible since they are much more slower
 * than regular operations.
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License.  See the file "COPYING" in the main directory of this archive
 * for more details.
 *
 * Copyright (C) 1996, 97, 99, 2000, 03, 04, 06 by Ralf Baechle
 */
#ifndef _ASM_ATOMIC_H
#define _ASM_ATOMIC_H

#include <freertos/FreeRTOS.h>
#include <freertos/atomic.h>
#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/irqflags.h>
#include <linux/spinlock.h>
#include <asm/atomic.h>

#define atomic_read(v)		(*(volatile int *)&(v)->counter)
#define atomic_set(v, i)	((v)->counter = (i))

#define ATOMIC_OP(op, c_op, asm_op)					      \
static __inline__ void atomic_##op(int i, atomic_t * v)			      \
{									      \
	int temp;						      \
								      \
	do {							      \
		__asm__ __volatile__(				      \
		"	.set	mips3				\n"   \
		"	ll	%0, %1		# atomic_" #op "\n"   \
		"	" #asm_op " %0, %2			\n"   \
		"	sc	%0, %1				\n"   \
		"	.set	mips0				\n"   \
		: "=&r" (temp), "+m" (v->counter)		      \
		: "Ir" (i));					      \
	} while (unlikely(!temp));				      \
}

#define ATOMIC_OP_RETURN(op, c_op, asm_op)				      \
static __inline__ int atomic_##op##_return(int i, atomic_t * v)		      \
{									      \
	int result;							      \
									      \
	smp_mb__before_llsc();						      \
									      \
	int temp;						      \
								      \
	do {							      \
		__asm__ __volatile__(				      \
		"	.set	mips3				\n"   \
		"	ll	%1, %2	# atomic_" #op "_return	\n"   \
		"	" #asm_op " %0, %1, %3			\n"   \
		"	sc	%0, %2				\n"   \
		"	.set	mips0				\n"   \
		: "=&r" (result), "=&r" (temp),			      \
		  "+m" (v->counter)		      		      \
		: "Ir" (i));					      \
	} while (unlikely(!result));				      \
								      \
	result = temp; result c_op i;				      \
									      \
	smp_llsc_mb();							      \
									      \
	return result;							      \
}

#define ATOMIC_OPS(op, c_op, asm_op)					      \
	ATOMIC_OP(op, c_op, asm_op)					      \
	ATOMIC_OP_RETURN(op, c_op, asm_op)

ATOMIC_OPS(add, +=, addu)
ATOMIC_OPS(sub, -=, subu)

ATOMIC_OP(and, &=, and)
ATOMIC_OP(or, |=, or)
ATOMIC_OP(xor, ^=, xor)

#undef ATOMIC_OPS
#undef ATOMIC_OP_RETURN
#undef ATOMIC_OP

/*
 * atomic_sub_if_positive - conditionally subtract integer from atomic variable
 * @i: integer value to subtract
 * @v: pointer of type atomic_t
 *
 * Atomically test @v and subtract @i if @v is greater or equal than @i.
 * The function returns the old value of @v minus @i.
 */
static __inline__ int atomic_sub_if_positive(int i, atomic_t * v)
{
	int result;

	smp_mb__before_llsc();

		int temp;

		__asm__ __volatile__(
		"	.set	mips3					\n"
		"1:	ll	%1, %2		# atomic_sub_if_positive\n"
		"	subu	%0, %1, %3				\n"
		"	bltz	%0, 1f					\n"
		"	sc	%0, %2					\n"
		"	.set	noreorder				\n"
		"	beqz	%0, 1b					\n"
		"	 subu	%0, %1, %3				\n"
		"	.set	reorder					\n"
		"1:							\n"
		"	.set	mips0					\n"
		: "=&r" (result), "=&r" (temp),
		  "+m" (v->counter)
		: "Ir" (i));

	smp_llsc_mb();

	return result;
}

static inline unsigned long __cmpxchg_local_generic(volatile void *ptr,
						    unsigned long old,
						    unsigned long new, int size)
{
	unsigned long flags = 0, prev = 0;

	local_irq_save(flags);
	switch (size) {
	case 1:
		prev = *(u8 *)ptr;
		if (prev == old)
			*(u8 *)ptr = (u8) new;
		break;
	case 2:
		prev = *(u16 *)ptr;
		if (prev == old)
			*(u16 *)ptr = (u16) new;
		break;
	case 4:
		prev = *(u32 *)ptr;
		if (prev == old)
			*(u32 *)ptr = (u32) new;
		break;
	case 8:
		prev = *(u64 *)ptr;
		if (prev == old)
			*(u64 *)ptr = (u64) new;
		break;
	}
	local_irq_restore(flags);
	return prev;
}

#define cmpxchg(ptr, o, n)                                                     \
	((__typeof__(*(ptr)))__cmpxchg_local_generic(                          \
		(ptr), (unsigned long)(o), (unsigned long)(n),                 \
		sizeof(*(ptr))))

#define atomic_cmpxchg(v, o, n) (cmpxchg(&((v)->counter), (o), (n)))

static inline int atomic_xchg(atomic_t * v, int val)
{	
	int tmp = 0;
	unsigned long flags = arch_local_irq_save();
	tmp = atomic_read(v);
	atomic_set(v, val);
	arch_local_irq_restore(flags);
	return tmp;
}

#define atomic_long_read(v) atomic_read(v)
#define atomic_long_set(v, new) atomic_set(v, new)
#define atomic_long_dec(v) atomic_dec(v)
#define atomic_long_inc(v) atomic_inc(v)

#define atomic_dec_return(v) atomic_sub_return(1, (v))
#define atomic_inc_return(v) atomic_add_return(1, (v))

/*
 * atomic_sub_and_test - subtract value from variable and test result
 * @i: integer value to subtract
 * @v: pointer of type atomic_t
 *
 * Atomically subtracts @i from @v and returns
 * true if the result is zero, or false for all
 * other cases.
 */
#define atomic_sub_and_test(i, v) (atomic_sub_return((i), (v)) == 0)

/*
 * atomic_inc_and_test - increment and test
 * @v: pointer of type atomic_t
 *
 * Atomically increments @v by 1
 * and returns true if the result is zero, or false for all
 * other cases.
 */
#define atomic_inc_and_test(v) (atomic_inc_return(v) == 0)

/*
 * atomic_dec_and_test - decrement by 1 and test
 * @v: pointer of type atomic_t
 *
 * Atomically decrements @v by 1 and
 * returns true if the result is 0, or false for all other
 * cases.
 */
#define atomic_dec_and_test(v) (atomic_sub_return(1, (v)) == 0)

/*
 * atomic_dec_if_positive - decrement by 1 if old value positive
 * @v: pointer of type atomic_t
 */
#define atomic_dec_if_positive(v)	atomic_sub_if_positive(1, v)

/*
 * atomic_inc - increment atomic variable
 * @v: pointer of type atomic_t
 *
 * Atomically increments @v by 1.
 */
#define atomic_inc(v) atomic_add(1, (v))

/*
 * atomic_dec - decrement and test
 * @v: pointer of type atomic_t
 *
 * Atomically decrements @v by 1.
 */
#define atomic_dec(v) atomic_sub(1, (v))

/*
 * atomic_add_negative - add and test if negative
 * @v: pointer of type atomic_t
 * @i: integer value to add
 *
 * Atomically adds @i to @v and returns true
 * if the result is negative, or false when
 * result is greater than or equal to zero.
 */
#define atomic_add_negative(i, v) (atomic_add_return(i, (v)) < 0)

#define atomic64_or(a, b)                                                      \
	do {                                                                   \
		unsigned long flags = arch_local_irq_save();                   \
		(b)->counter |= (a);                                           \
		arch_local_irq_restore(flags);                                 \
	} while (0)

#define atomic64_read(v)                                                       \
	({                                                                     \
		s64 __counter;                                                 \
		unsigned long flags = arch_local_irq_save();                   \
		__counter = (v)->counter;                                      \
		arch_local_irq_restore(flags);                                 \
		__counter;                                                     \
	})

/**
 * __atomic_add_unless - add unless the number is a given value
 * @v: pointer of type atomic_t
 * @a: the amount to add to v...
 * @u: ...unless v is equal to u.
 *
 * Atomically adds @a to @v, so long as it was not @u.
 * Returns the old value of @v.
 */
static __inline__ int __atomic_add_unless(atomic_t *v, int a, int u)
{
	int c, old;
	c = atomic_read(v);
	for (;;) {
		if (unlikely(c == (u)))
			break;
		old = atomic_cmpxchg((v), c, c + (a));
		if (likely(old == c))
			break;
		c = old;
	}
	return c;
}

static inline int atomic_add_unless(atomic_t *v, int a, int u)
{
	return __atomic_add_unless(v, a, u) != u;
}

static inline int atomic_dec_and_lock(atomic_t *atomic, spinlock_t *lock)
{
	/* Subtract 1 from counter unless that drops it to 0 (ie. it was 1) */
	if (atomic_add_unless(atomic, -1, 1))
		return 0;

	/* Otherwise do it the slow way */
	spin_lock(lock);
	if (atomic_dec_and_test(atomic))
		return 1;
	spin_unlock(lock);
	return 0;
}

#endif /* _ASM_ATOMIC_H */
