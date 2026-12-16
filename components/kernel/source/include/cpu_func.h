#ifndef __CPU_LEGACY_H
#define __CPU_LEGACY_H

#include <kernel/ld.h>
static inline uint32_t get_chip_id(void)
{
	return (*(volatile uint32_t *)((uint32_t)&MSYSIO0)) >> 12;
}
extern int reset(void);
extern uint32_t get_processor_id(void);
extern void hw_watchdog_reset(unsigned long delay_us);
extern void hw_watchdog_disable(void);
extern int sys_hcprogrammer_check(void);
extern int sys_hcprogrammer_check_timeout(void);
extern unsigned long sys_time_from_boot(void);
extern void cache_flush(void *src, uint32_t len);
extern void cache_flush_invalidate(void *src, uint32_t len);
extern void cache_flush_all(void);
extern void cache_invalidate(void *src, uint32_t len);
extern void icache_invalidate(void *src, uint32_t len);
extern void irq_save_all(void);
extern void irq_restore_all(void);
extern void irq_save_av(void);
extern unsigned int __attribute__((noinline)) write_sync(void);
extern unsigned int is_amp(void);
extern unsigned int __cpu_clock_hz;
extern unsigned int __cpu_clock_mhz;
extern unsigned int __default_cpu_clock_hz;
extern unsigned int __default_cpu_clock_mhz;
void sys_strap_pin_ejtag_disable(void);
void sys_strap_pin_ejtag_enable(void);
extern void set_cpu_clock(unsigned clock_idx, unsigned cpu_dig_pll);
extern void set_cpu_clock_default(int in_critical);
#define get_cpu_clock() __cpu_clock_hz
#define flush_cache(a, b) cache_flush((void *)(a), (uint32_t)(b))

#define CPU_FREQ_GOV_PERFORMANCE  0
#define CPU_FREQ_GOV_USERSPACE    1
#define CPU_FREQ_GOV_ONDEMAND     2
#define CPU_FREQ_GOV_CONSERVATIVE 3
extern int set_cpu_freq_gov_mode(unsigned int mode);
extern unsigned int get_cpu_freq_gov_mode(void);
extern void get_cpu_gov_freq_idle(unsigned int *freq_mhz, unsigned long *idle_per);

#define SDBBP()     asm volatile(".word 0x1000ffff; nop;");
#define sdbbp()     asm volatile(".word 0x1000ffff; nop;");

#endif
