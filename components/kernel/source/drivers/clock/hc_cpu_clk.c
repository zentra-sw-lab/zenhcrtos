#include <generated/br2_autoconf.h>

#ifdef CONFIG_SOC_HC15XX
#include "hc_cpu_clk/hc15_cpu_clk.c"
#elif defined(CONFIG_SOC_HC16XX)
#include "hc_cpu_clk/hc16_cpu_clk.c"
#elif defined(CONFIG_SOC_HC17XX)
#include "hc_cpu_clk/hc17_cpu_clk.c"
#endif

#include <kernel/drivers/hc_cpu_clk.h>
#include <cpu_func.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <kernel/lib/fdt_api.h>

void set_mcpu_clock(unsigned clock_idx, unsigned cpu_dig_pll)
{
	unsigned clock;
	if (get_processor_id() == 0)
		return;

	taskENTER_CRITICAL();

	clock = mcpu_clk_config(clock_idx, cpu_dig_pll);
	if (clock == 0) {
		taskEXIT_CRITICAL();
		return;
	}

	__cpu_clock_hz = clock * 1000 * 1000;
	__cpu_clock_mhz = clock;

	taskEXIT_CRITICAL();
}

void set_mcpu_clock_default(int in_critical)
{
	unsigned clock;
	static u32 mcpu_clock = 0xffffffff;
	static u32 mcpu_dig_pll = 0xffffffff;

	if (get_processor_id() == 0)
		return;

	if (mcpu_clock == 0xffffffff) {
		int np = fdt_get_node_offset_by_path("/hcrtos/mcpu");
		if (np >= 0) {
			fdt_get_property_u_32_index(np, "mcpu-dig-pll-clk", 0, &mcpu_dig_pll);
			fdt_get_property_u_32_index(np, "clock", 0, &mcpu_clock);
		}
	}

	if (!in_critical)
		taskENTER_CRITICAL();

	clock = mcpu_clk_config(mcpu_clock, mcpu_dig_pll);
	if (clock == 0) {
		if (!in_critical)
			taskEXIT_CRITICAL();
		return;
	}
	__default_cpu_clock_hz = clock * 1000 * 1000;
	__default_cpu_clock_mhz = clock;
	__cpu_clock_hz = __default_cpu_clock_hz;
	__cpu_clock_mhz = __default_cpu_clock_mhz;

	if (!in_critical)
		taskEXIT_CRITICAL();
}

void set_scpu_clock(unsigned clock_idx, unsigned cpu_dig_pll)
{
	unsigned clock;
	if (get_processor_id() != 0)
		return;

	taskENTER_CRITICAL();

	clock = hcpu_clk_config(clock_idx, cpu_dig_pll);
	if (clock == 0) {
		taskEXIT_CRITICAL();
		return;
	}

	__cpu_clock_hz = clock * 1000 * 1000;
	__cpu_clock_mhz = clock;

	taskEXIT_CRITICAL();
}

void set_scpu_clock_default(int in_critical)
{
	unsigned clock;
	static u32 scpu_clock = 0xffffffff;
	static u32 scpu_dig_pll = 0xffffffff;

	if (get_processor_id() != 0)
		return;

	if (scpu_clock == 0xffffffff) {
		int np = fdt_get_node_offset_by_path("/hcrtos/scpu");
		if (np >= 0) {
			fdt_get_property_u_32_index(np, "scpu-dig-pll-clk", 0, &scpu_dig_pll);
			fdt_get_property_u_32_index(np, "clock", 0, &scpu_clock);
		}
	}

	if (!in_critical)
		taskENTER_CRITICAL();

	clock = hcpu_clk_config(scpu_clock, scpu_dig_pll);
	if (clock == 0) {
		if (!in_critical)
			taskEXIT_CRITICAL();
		return;
	}

	__default_cpu_clock_hz = clock * 1000 * 1000;
	__default_cpu_clock_mhz = clock;
	__cpu_clock_hz = __default_cpu_clock_hz;
	__cpu_clock_mhz = __default_cpu_clock_mhz;

	if (!in_critical)
		taskEXIT_CRITICAL();
}
