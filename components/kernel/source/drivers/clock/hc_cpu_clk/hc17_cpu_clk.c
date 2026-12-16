#include <kernel/ld.h>
#include <kernel/io.h>
#include <linux/delay.h>
#include <cpu_func.h>

#define MCPU_CLK_SEL_IOBASE  ((uint32_t)&MSYSIO0 + 0x74)
#define MCPU_CLK_SEL_M 0x00000700
#define MCPU_CLK_SEL_S 8

#define MCPU_CLK_TRIG_IOBASE ((uint32_t)&MSYSIO0 + 0x74)
#define MCPU_CLK_TRIG_BIT BIT22

#define MCPU_CLK_CHECK_IOBASE ((uint32_t)&MSYSIO0 + 0x70)
#define MCPU_CLK_CHECK_M 0x00000700
#define MCPU_CLK_CHECK_V 7
#define MCPU_CLK_CHECK_S 8

#define HCPU_CLK_SEL_IOBASE  ((uint32_t)&MSYSIO0 + 0x90)
#define HCPU_CLK_SEL_M 0x00000007
#define HCPU_CLK_SEL_S 0

#define ADPLL_SEL_IOBASE ((uint32_t)&MSYSIO0 + 0x98)
#define ADPLL_HCPU_SEL_BIT BIT31
#define ADPLL_MCPU_SEL_BIT BIT30

typedef enum __pll_id {
	MCPU_ADPLL = 0,
	HCPU_ADPLL,
	VE_ADPLL,
	DE_ADPLL,
	GE_ADPLL,
} apll_id_e;

static void *ctrlreg[5] = {
	(void *)&MCPU_ADPLL_REG,
	(void *)&HCPU_ADPLL_REG,
	(void *)&VE_ADPLL_REG,
	(void *)&DE_ADPLL_REG,
	(void *)&GE_ADPLL_REG,
};

void adpll_clk_set(apll_id_e id, int clock_freq)
{
	uint32_t base = (uint32_t)ctrlreg[id];
	if ((clock_freq > 1200) || (clock_freq < 240)) {
		return;
	}

	unsigned int adpll_tmp = (clock_freq * 262144) / 24;

	unsigned int adpll_n = adpll_tmp >> 18;
	unsigned int adpll_frac = adpll_tmp & 0x3FFFF;
	unsigned int apll_ctrl = (adpll_frac << 8) | adpll_n;

	REG32_WRITE(base + 0x00, apll_ctrl);
	REG32_SET_BIT(base + 0x08, BIT14|BIT15);

	while (REG32_GET_BIT(base + 0x0c, BIT30) == 0);
}

unsigned hcpu_clk_config(unsigned clock_idx, unsigned cpu_dig_pll)
{
	uint32_t hclk_array[] = {594, 396, 297, 198, 99, 24, 0};

	REG32_CLR_BIT(ADPLL_SEL_IOBASE, ADPLL_HCPU_SEL_BIT);

	if (clock_idx > 7)
		clock_idx = 7;

	if (clock_idx != 7) {
		REG32_SET_BITS(HCPU_CLK_SEL_IOBASE, clock_idx << HCPU_CLK_SEL_S, HCPU_CLK_SEL_M);
		return hclk_array[clock_idx];
	}

	REG32_SET_BITS(HCPU_CLK_SEL_IOBASE, 0 << HCPU_CLK_SEL_S, HCPU_CLK_SEL_M);

	adpll_clk_set(HCPU_ADPLL, cpu_dig_pll);

	REG32_SET_BIT(ADPLL_SEL_IOBASE, ADPLL_HCPU_SEL_BIT);

	return cpu_dig_pll;
}

unsigned mcpu_clk_config(unsigned clock_idx, unsigned cpu_dig_pll)
{
	uint32_t mclk_array[] = {594, 396, 297, 198, 99, 1188, 24};

	REG32_CLR_BIT(ADPLL_SEL_IOBASE, ADPLL_MCPU_SEL_BIT);

	if (clock_idx > 7)
		clock_idx = 7;

	if (clock_idx != 7) {
		REG32_SET_BITS(MCPU_CLK_SEL_IOBASE, clock_idx << MCPU_CLK_SEL_S, MCPU_CLK_SEL_M);
		REG32_SET_BIT(MCPU_CLK_TRIG_IOBASE, MCPU_CLK_TRIG_BIT);
		while (REG32_GET_FIELD(MCPU_CLK_CHECK_IOBASE, MCPU_CLK_CHECK) != clock_idx);
		return mclk_array[clock_idx];
	}

	REG32_SET_BITS(MCPU_CLK_SEL_IOBASE, 0 << MCPU_CLK_SEL_S, MCPU_CLK_SEL_M);
	REG32_SET_BIT(MCPU_CLK_TRIG_IOBASE, MCPU_CLK_TRIG_BIT);
	while (REG32_GET_FIELD(MCPU_CLK_CHECK_IOBASE, MCPU_CLK_CHECK) != 0);

	adpll_clk_set(MCPU_ADPLL, cpu_dig_pll);

	REG32_SET_BIT(ADPLL_SEL_IOBASE, ADPLL_MCPU_SEL_BIT);

	return cpu_dig_pll;
}
