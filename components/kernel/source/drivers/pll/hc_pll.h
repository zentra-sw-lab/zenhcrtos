#ifndef __HC_PLL_H__
#define __HC_PLL_H__
#include <kernel/io.h>
#include <kernel/ld.h>
#include <stdio.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <generated/br2_autoconf.h>


#include <stdint.h>
#include <stdbool.h>

#ifdef CONFIG_SOC_HC16XX
typedef enum __pll_id {
	SPLL = 0,
	APLL,
	DPLL,
	DEPLL,
	PLL_NULL,
}pll_id_e;
#elif defined(CONFIG_SOC_HC15XX)
typedef enum __pll_id {
	SPLL = 0,
	APLL,
	DPLL,
	PLL_NULL,
}pll_id_e;
#elif defined(CONFIG_SOC_HC17XX)
typedef enum __pll_id {
	SPLL = 0,
	APLL,
	DPLL,
	DEPLL,
	PLL_NULL,
} pll_id_e;

#endif

typedef struct __pll_config_list {
        int pll;
        int spread_percentage;
        int modulation_rate;

        int refdiv_core;
        int fbdiv_core;
        int frac_core;
        int frac_core_add;
        int ssg_level_tar;
        int postdiv1;
        int postdiv2;
} pll_config_list_t;

/*
 * freq: Hz
 * spread_percentage: ppm, e.g. 20000 means 2%
 * modulation_rate: Hz, e.g. 30000 means 30KHz
 */
int pll_config(pll_id_e pll_id, int freq, int spread_percentage,
	       int modulation_rate, bool enable);
int pll_get(pll_id_e pll_id, double *freq);
int pll_get_config_list_size(void);

#endif /* __HC_PLL_H__ */
