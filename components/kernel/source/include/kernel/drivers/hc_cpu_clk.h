#ifndef __KERNEL_DRIVERS_HC_CPU_CLK_H__
#define __KERNEL_DRIVERS_HC_CPU_CLK_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

unsigned hcpu_clk_config(unsigned clock_idx, unsigned cpu_dig_pll);

unsigned mcpu_clk_config(unsigned clock_idx, unsigned cpu_dig_pll);

void set_scpu_clock(unsigned clock_idx, unsigned cpu_dig_pll);

void set_mcpu_clock(unsigned clock_idx, unsigned cpu_dig_pll);

void set_scpu_clock_default(int in_critical);

void set_mcpu_clock_default(int in_critical);

#ifdef __cplusplus
}
#endif

#endif /* __KERNEL_DRIVERS_HC_CPU_CLK_H__ */
