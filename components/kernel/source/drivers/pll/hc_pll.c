#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <kernel/ld.h>
#include "pll_reg_struct.h"
#include "hc_pll.h"

#ifdef CONFIG_SOC_HC16XX
static void *ctrlreg[4] = {
	(void *)&SPLL_CTRL_REG,
	(void *)&APLL_CTRL_REG,
	(void *)&DPLL_CTRL_REG,
	(void *)&EPLL_CTRL_REG,
};
#elif defined(CONFIG_SOC_HC15XX)
static void *ctrlreg[4] = {
	(void *)&SPLL_CTRL_REG,
	(void *)&APLL_CTRL_REG,
	(void *)&DPLL_CTRL_REG,
};
#elif defined(CONFIG_SOC_HC17XX)
static void *ctrlreg[4] = {
	(void *)&SPLL_CTRL_REG,
	(void *)&APLL_CTRL_REG,
	(void *)&DPLL_CTRL_REG,
	(void *)&DEPLL_CTRL_REG,
};
#endif

pll_config_list_t pll_config_list[] = {
	/* Index 0 | Output: 198000000 Hz | VCO: 990000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{198000000, 20000, 30000, 4, 165, 0, 2214593, 25, 1, 5},

	/* Index 1 | Output: 198000000 Hz | VCO: 990000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{198000000, 10000, 30000, 4, 165, 0, 1107296, 25, 1, 5},

	/* Index 2 | Output: 198000000 Hz | VCO: 990000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{198000000, 6000, 30000, 4, 165, 0, 664378, 25, 1, 5},

	/* Index 3 | Output: 198000000 Hz | VCO: 990000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{198000000, 0, 0, 4, 165, 0, 0, 0, 1, 5},

	/* Index 4 | Output: 170000000 Hz | VCO: 850000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{170000000, 20000, 30000, 4, 141, 5592405, 1901418, 25, 1, 5},

	/* Index 5 | Output: 170000000 Hz | VCO: 850000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{170000000, 10000, 30000, 4, 141, 5592405, 950709, 25, 1, 5},

	/* Index 6 | Output: 170000000 Hz | VCO: 850000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{170000000, 6000, 30000, 4, 141, 5592405, 570425, 25, 1, 5},

	/* Index 7 | Output: 170000000 Hz | VCO: 850000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{170000000, 0, 0, 4, 141, 5592405, 0, 0, 1, 5},

	/* Index 8 | Output: 160000000 Hz | VCO: 960000000 Hz | Spread: 20000 ppm | ModRate: 50000 Hz */
	{160000000, 20000, 50000, 4, 160, 0, 3579139, 15, 1, 6},

	/* Index 9 | Output: 160000000 Hz | VCO: 960000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{160000000, 20000, 30000, 4, 160, 0, 2147484, 25, 1, 6},

	/* Index 10 | Output: 160000000 Hz | VCO: 960000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{160000000, 10000, 30000, 4, 160, 0, 1073742, 25, 1, 6},

	/* Index 11 | Output: 160000000 Hz | VCO: 960000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{160000000, 6000, 30000, 4, 160, 0, 644245, 25, 1, 6},

	/* Index 12 | Output: 160000000 Hz | VCO: 960000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{160000000, 0, 0, 4, 160, 0, 0, 0, 1, 6},

	/* Index 13 | Output: 148500000 Hz | VCO: 594000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{148500000, 20000, 30000, 4, 99, 0, 1328756, 25, 1, 4},

	/* Index 14 | Output: 148500000 Hz | VCO: 594000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{148500000, 10000, 30000, 4, 99, 0, 664378, 25, 1, 4},

	/* Index 15 | Output: 148500000 Hz | VCO: 594000000 Hz | Spread: 20000 ppm | ModRate: 40000 Hz */
	{148500000, 20000, 40000, 4, 99, 0, 1748363, 19, 1, 4},

	/* Index 16 | Output: 148500000 Hz | VCO: 594000000 Hz | Spread: 10000 ppm | ModRate: 40000 Hz */
	{148500000, 10000, 40000, 4, 99, 0, 874181, 19, 1, 4},

	/* Index 17 | Output: 148500000 Hz | VCO: 594000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{148500000, 6000, 30000, 4, 99, 0, 398627, 25, 1, 4},

	/* Index 18 | Output: 148500000 Hz | VCO: 594000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{148500000, 0, 0, 4, 99, 0, 0, 0, 1, 4},

	/* Index 19 | Output: 132000000 Hz | VCO: 528000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{132000000, 20000, 30000, 4, 88, 0, 1181116, 25, 1, 4},

	/* Index 20 | Output: 132000000 Hz | VCO: 528000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{132000000, 10000, 30000, 4, 88, 0, 590558, 25, 1, 4},

	/* Index 21 | Output: 132000000 Hz | VCO: 528000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{132000000, 6000, 30000, 4, 88, 0, 354335, 25, 1, 4},

	/* Index 22 | Output: 132000000 Hz | VCO: 528000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{132000000, 0, 0, 4, 88, 0, 0, 0, 1, 4},

	/* Index 23 | Output: 108000000 Hz | VCO: 540000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{108000000, 20000, 30000, 4, 90, 0, 1207960, 25, 1, 5},

	/* Index 24 | Output: 108000000 Hz | VCO: 540000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{108000000, 10000, 30000, 4, 90, 0, 603980, 25, 1, 5},

	/* Index 25 | Output: 108000000 Hz | VCO: 540000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{108000000, 6000, 30000, 4, 90, 0, 362388, 25, 1, 5},

	/* Index 26 | Output: 108000000 Hz | VCO: 540000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{108000000, 0, 0, 4, 90, 0, 0, 0, 1, 5},

	/* Index 27 | Output: 99000000 Hz | VCO: 594000000 Hz | Spread: 20000 ppm | ModRate: 30000 Hz */
	{99000000, 20000, 30000, 4, 99, 0, 1328756, 25, 1, 6},

	/* Index 28 | Output: 99000000 Hz | VCO: 594000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{99000000, 10000, 30000, 4, 99, 0, 664378, 25, 1, 6},

	/* Index 29 | Output: 99000000 Hz | VCO: 594000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{99000000, 6000, 30000, 4, 99, 0, 398627, 25, 1, 6},

	/* Index 30 | Output: 99000000 Hz | VCO: 594000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{99000000, 0, 0, 4, 99, 0, 0, 0, 1, 6},

	/* Index 31 | Output: 85000000 Hz | VCO: 595000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{85000000, 10000, 30000, 4, 99, 1398101, 665496, 25, 1, 7},

	/* Index 32 | Output: 85000000 Hz | VCO: 595000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{85000000, 6000, 30000, 4, 99, 1398101, 399298, 25, 1, 7},

	/* Index 33 | Output: 85000000 Hz | VCO: 595000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{85000000, 0, 0, 4, 99, 1398101, 0, 0, 1, 7},

	/* Index 34 | Output: 74250000 Hz | VCO: 594000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{74250000, 10000, 30000, 4, 99, 0, 664378, 25, 2, 4},

	/* Index 35 | Output: 74250000 Hz | VCO: 594000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{74250000, 6000, 30000, 4, 99, 0, 398627, 25, 2, 4},

	/* Index 36 | Output: 74250000 Hz | VCO: 594000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{74250000, 0, 0, 4, 99, 0, 0, 0, 2, 4},

	/* Index 37 | Output: 74000000 Hz | VCO: 592000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{74000000, 10000, 30000, 4, 98, 5592405, 662141, 25, 2, 4},

	/* Index 38 | Output: 74000000 Hz | VCO: 592000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{74000000, 6000, 30000, 4, 98, 5592405, 397284, 25, 2, 4},

	/* Index 39 | Output: 74000000 Hz | VCO: 592000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{74000000, 0, 0, 4, 98, 5592405, 0, 0, 2, 4},

	/* Index 40 | Output: 66000000 Hz | VCO: 594000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{66000000, 10000, 30000, 4, 99, 0, 664378, 25, 3, 3},

	/* Index 41 | Output: 66000000 Hz | VCO: 594000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{66000000, 6000, 30000, 4, 99, 0, 398627, 25, 3, 3},

	/* Index 42 | Output: 66000000 Hz | VCO: 594000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{66000000, 0, 0, 4, 99, 0, 0, 0, 3, 3},

	/* Index 43 | Output: 62000000 Hz | VCO: 620000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{62000000, 10000, 30000, 4, 103, 2796203, 693458, 25, 2, 5},

	/* Index 44 | Output: 62000000 Hz | VCO: 620000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{62000000, 6000, 30000, 4, 103, 2796203, 416075, 25, 2, 5},

	/* Index 45 | Output: 62000000 Hz | VCO: 620000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{62000000, 0, 0, 4, 103, 2796203, 0, 0, 2, 5},

	/* Index 46 | Output: 54000000 Hz | VCO: 540000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{54000000, 10000, 30000, 4, 90, 0, 603980, 25, 2, 5},

	/* Index 47 | Output: 54000000 Hz | VCO: 540000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{54000000, 6000, 30000, 4, 90, 0, 362388, 25, 2, 5},

	/* Index 48 | Output: 54000000 Hz | VCO: 540000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{54000000, 0, 0, 4, 90, 0, 0, 0, 2, 5},

	/* Index 49 | Output: 49000000 Hz | VCO: 588000000 Hz | Spread: 10000 ppm | ModRate: 30000 Hz */
	{49000000, 10000, 30000, 4, 98, 0, 657667, 25, 2, 6},

	/* Index 50 | Output: 49000000 Hz | VCO: 588000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{49000000, 6000, 30000, 4, 98, 0, 394600, 25, 2, 6},

	/* Index 51 | Output: 49000000 Hz | VCO: 588000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{49000000, 0, 0, 4, 98, 0, 0, 0, 2, 6},

	/* Index 52 | Output: 39600000 Hz | VCO: 594000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{39600000, 6000, 30000, 4, 99, 0, 398627, 25, 3, 5},

	/* Index 53 | Output: 39600000 Hz | VCO: 594000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{39600000, 0, 0, 4, 99, 0, 0, 0, 3, 5},

	/* Index 54 | Output: 33000000 Hz | VCO: 594000000 Hz | Spread: 6000 ppm | ModRate: 30000 Hz */
	{33000000, 6000, 30000, 4, 99, 0, 398627, 25, 3, 6},

	/* Index 55 | Output: 33000000 Hz | VCO: 594000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{33000000, 0, 0, 4, 99, 0, 0, 0, 3, 6},

	/* Index 56 | Output: 27000000 Hz | VCO: 567000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{27000000, 0, 0, 4, 94, 4194304, 0, 0, 3, 7},

	/* Index 57 | Output: 16000000 Hz | VCO: 576000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{16000000, 0, 0, 4, 96, 0, 0, 0, 6, 6},

	/* Index 58 | Output: 12000000 Hz | VCO: 588000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{12000000, 0, 0, 4, 98, 0, 0, 0, 7, 7},

	/* Index 59 | Output: 9000000 Hz | VCO: 441000000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{9000000, 0, 0, 4, 73, 4194304, 0, 0, 7, 7},

	/* Index 60 | Output: 6600000 Hz | VCO: 323400000 Hz | Spread: 0 ppm | ModRate: 0 Hz */
	{6600000, 0, 0, 4, 53, 7549747, 0, 0, 7, 7},
};

int pll_get_config_list_size(void)
{
	return sizeof(pll_config_list) / sizeof(pll_config_list_t);
}

int pll_find_config_entry(int freq, int spread_percentage, int modulation_rate)
{
	int num = sizeof(pll_config_list) / sizeof(pll_config_list_t);

	for (int i = 0; i < num; i++) {
		if (freq == pll_config_list[i].pll &&
		    spread_percentage == pll_config_list[i].spread_percentage &&
		    modulation_rate == pll_config_list[i].modulation_rate)
			return i;
	}

	return -1;
}

void pll_config_with_list(pll_id_e pll_id, int list_num)
{
	pll_reg_t *reg = (pll_reg_t *)ctrlreg[pll_id];
	int pll = pll_config_list[list_num].pll;
        int refdiv_core = pll_config_list[list_num].refdiv_core;
        int fbdiv_core = pll_config_list[list_num].fbdiv_core;
        int frac_core = pll_config_list[list_num].frac_core;
        int postdiv1 = pll_config_list[list_num].postdiv1;
        int postdiv2 = pll_config_list[list_num].postdiv2;
	int spread_percentage = pll_config_list[list_num].spread_percentage;
	int modulation_rate = pll_config_list[list_num].modulation_rate;
	int frac_core_add = pll_config_list[list_num].frac_core_add;
	int ssg_level_tar = pll_config_list[list_num].ssg_level_tar;

	bool enable_spread = (spread_percentage > 0 && modulation_rate > 0);

	printf("freq = %d Hz\n", pll);
        printf("refdiv_core = %d\n", refdiv_core);
        printf("fbdiv_core = %d\n", fbdiv_core);
        printf("frac_core = %d\n", frac_core);
        printf("postdiv1 = %d\n", postdiv1);
        printf("postdiv2 = %d\n", postdiv2);
	if (enable_spread) {
		printf("spread_percentage = %d (ppm)\n", spread_percentage);
		printf("modulation_rate = %d Hz\n", modulation_rate);
		printf("frac_core_add = %d\n", frac_core_add);
		printf("ssg_level_tar = %d\n", ssg_level_tar);
	}

	reg->ctrl_reg1.pd_core = 1;

	reg->ctrl_reg1.ssg_enable = 0;
	reg->ctrl_reg1.dsmpd_core = 1;
	reg->ctrl_reg1.clksscg_sel = 0;
	reg->ctrl_reg1.ssg_conter_tar = 1;
	reg->ctrl_reg1.postdiv1_core = postdiv1;
	reg->ctrl_reg1.postdiv2_core = postdiv2;

	reg->ctrl_reg2.frac_core = frac_core;

	reg->ctrl_reg3.refdiv_core = refdiv_core;
	reg->ctrl_reg3.fbdiv_core = fbdiv_core;

	reg->ctrl_reg4.frac_core_add = frac_core_add;
	reg->ctrl_reg4.ssg_level_tar = ssg_level_tar;

	if (enable_spread) {
		reg->ctrl_reg1.ssg_enable = 1;
		reg->ctrl_reg1.clksscg_sel = 1;
		reg->ctrl_reg1.dsmpd_core = 0;
	}

	reg->ctrl_reg1.pd_core = 0;
}

int pll_config(pll_id_e pll_id, int freq, int spread_percentage,
		int modulation_rate, bool enable)
{
	int list_idx;

#ifndef CONFIG_SOC_HC17XX
	enable = false;
#endif

	if (pll_id < SPLL || pll_id >= PLL_NULL) {
		printf("Error: invalid pll_id %d\n", pll_id);
		return -1;
	}

	if (freq <= 0) {
		printf("Error: freq must be greater than 0 Hz, got %d Hz\n", freq);
		return -1;
	}

	if (enable && (spread_percentage < 0 || spread_percentage > 50000)) {
		printf("Error: spread_percentage must be between 0 and 50000 (ppm), got %d\n",
		       spread_percentage);
		return -1;
	}

	if (enable && modulation_rate != 0 &&
	    (modulation_rate < 5000 || modulation_rate > 300000)) {
		printf("Error: modulation_rate must be between 5000 and 300000 Hz, got %d Hz\n",
		       modulation_rate);
		return -1;
	}

	if (!enable && (spread_percentage != 0 || modulation_rate != 0)) {
		printf("Error: spread_percentage and modulation_rate must be 0 when enable is false\n");
		return -1;
	}

	if ((spread_percentage % 1000) != 0) {
		printf("Error: spread_percentage %d must be a multiple of 1000 (1000 ppm steps)\n",
		       spread_percentage);
		return -1;
	}

	if ((modulation_rate % 1000) != 0) {
		printf("Error: modulation_rate %d must be a multiple of 1000 Hz\n",
		       modulation_rate);
		return -1;
	}

	list_idx = pll_find_config_entry(freq, spread_percentage, modulation_rate);
	if (list_idx < 0) {
		printf("Error: no pll_config_list entry for freq %d Hz, spread %d (ppm), mod %d Hz\n",
		       freq, spread_percentage, modulation_rate);
		return -1;
	}

	pll_config_with_list(pll_id, list_idx);

	return 0;
}

int pll_get(pll_id_e pll_id, double *freq)
{
	pll_reg_t *reg;
	uint32_t frac_core;
	int refdiv;
	int fbdiv;
	int postdiv1;
	int postdiv2;
	double fbdiv_with_frac;
	double vco_freq;

	if (!freq || pll_id < SPLL || pll_id >= PLL_NULL)
		return -1;

	reg = (pll_reg_t *)ctrlreg[pll_id];
	if (!reg)
		return -1;

	postdiv1 = reg->ctrl_reg1.postdiv1_core;
	postdiv2 = reg->ctrl_reg1.postdiv2_core;
	refdiv = reg->ctrl_reg3.refdiv_core;
	fbdiv = reg->ctrl_reg3.fbdiv_core;
	frac_core = reg->ctrl_reg2.frac_core;

	if (refdiv == 0 || postdiv1 == 0 || postdiv2 == 0)
		return -1;

	fbdiv_with_frac = (double)fbdiv +
			  (double)frac_core / (double)(1 << 23);

	vco_freq = (24.0 * fbdiv_with_frac) / (double)refdiv;

	*freq = vco_freq / ((double)postdiv1 * (double)postdiv2);

	return 0;
}
