#include <kernel/ld.h>
#include <kernel/io.h>
#include <linux/delay.h>
#include <cpu_func.h>

#define HCPU_CLK_SEL_IOBASE  ((uint32_t)&MSYSIO0 + 0x74)
#define HCPU_CLK_SEL_M 0x00000700
#define HCPU_CLK_SEL_S 8

#define HCPU_CLK_TRIG_IOBASE ((uint32_t)&MSYSIO0 + 0x74)
#define HCPU_CLK_TRIG_BIT BIT22

#define HCPU_CLK_CHECK_IOBASE ((uint32_t)&MSYSIO0 + 0x70)
#define HCPU_CLK_CHECK_M 0x00000700
#define HCPU_CLK_CHECK_V 7
#define HCPU_CLK_CHECK_S 8

#define HCPU_DIGPLL_SEL_IOBASE ((uint32_t)&MSYSIO0 + 0x7c)
#define HCPU_DIGPLL_HCPU_SEL_BIT BIT7

#define HCPU_DIG_PLL_IOBASE ((uint32_t)&MSYSIO0 + 0x380)

#define MHZ2MCTRL2(x) (((((x) * 10) - 27) / 27) | 0x8000)

unsigned hcpu_clk_config(unsigned clock_idx, unsigned cpu_dig_pll)
{
	uint32_t i;
	uint32_t mhz_clk_array[] = {594, 396, 297, 198, 198, 198, 198};

	if (clock_idx > 7)
		clock_idx = 7;

	if (clock_idx != 7) {
		REG32_SET_BITS(HCPU_CLK_SEL_IOBASE, clock_idx << HCPU_CLK_SEL_S, HCPU_CLK_SEL_M);
		REG32_SET_BIT(HCPU_CLK_TRIG_IOBASE, HCPU_CLK_TRIG_BIT);
		while (REG32_GET_FIELD(HCPU_CLK_CHECK_IOBASE, HCPU_CLK_CHECK) != clock_idx);

		return mhz_clk_array[clock_idx];
	}

	REG32_SET_BITS(HCPU_CLK_SEL_IOBASE, 0 << HCPU_CLK_SEL_S, HCPU_CLK_SEL_M);
	REG32_SET_BIT(HCPU_CLK_TRIG_IOBASE, HCPU_CLK_TRIG_BIT);
	while (REG32_GET_FIELD(HCPU_CLK_CHECK_IOBASE, HCPU_CLK_CHECK) != 0);

	REG32_SET_BIT(HCPU_DIGPLL_SEL_IOBASE, HCPU_DIGPLL_HCPU_SEL_BIT);
	REG32_SET_FIELD2(HCPU_DIG_PLL_IOBASE, 16, 16, MHZ2MCTRL2(cpu_dig_pll));

	for (i = 0; i < 10; i++)
		usleep(100);

	REG32_SET_BITS(HCPU_CLK_SEL_IOBASE, 7 << HCPU_CLK_SEL_S, HCPU_CLK_SEL_M);
	REG32_SET_BIT(HCPU_CLK_TRIG_IOBASE, HCPU_CLK_TRIG_BIT);

	return cpu_dig_pll;
}

unsigned mcpu_clk_config(unsigned clock_idx, unsigned cpu_dig_pll)
{
	/* HC15 platform does not support MCPU (single core) */
	(void)clock_idx;
	(void)cpu_dig_pll;
	return 0;
}
