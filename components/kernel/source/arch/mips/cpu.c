#include <generated/br2_autoconf.h>
#include <getopt.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <kernel/io.h>
#include <asm/irqflags.h>
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>
#include <hcuapi/standby.h>
#include <kernel/ld.h>
#include <kernel/module.h>
#include <freertos/FreeRTOS.h>
#include <freertos/timers.h>
#include <cpu_func.h>
#include <kernel/drivers/hc_cpu_clk.h>

unsigned int __cpu_clock_hz = 0;
unsigned int __cpu_clock_mhz = 0;
unsigned int __default_cpu_clock_hz = 0;
unsigned int __default_cpu_clock_mhz = 0;

static unsigned long ulIdlePercent = 0;

#define MHZ2MCTRL(x) (((((x) * 10) - 24) / 24) | 0x8000)
#define MHZ2MCTRL2(x) (((((x) * 10) - 27) / 27) | 0x8000)

#define mips32_get_c0_register(source, sel)                                    \
	({                                                                     \
		unsigned int __res;                                            \
		if (sel == 0)                                                  \
			__asm__ __volatile__("mfc0\t%0, " #source "\n\t"       \
					     : "=r"(__res));                   \
		else                                                           \
			__asm__ __volatile__(".set\tmips32\n\t"                \
					     "mfc0\t%0, " #source ", " #sel    \
					     "\n\t"                            \
					     ".set\tmips0\n\t"                 \
					     : "=r"(__res));                   \
		__res;                                                         \
	})

#define read_c0_ebase() mips32_get_c0_register($15, 1)

uint32_t get_processor_id(void)
{
	return read_c0_ebase() & 0x3;
}

void set_cpu_clock(unsigned clock_idx, unsigned cpu_dig_pll)
{
	set_scpu_clock(clock_idx, cpu_dig_pll);
#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	set_mcpu_clock(clock_idx, cpu_dig_pll);
#endif
}

void set_cpu_clock_default(int in_critical)
{
	set_scpu_clock_default(in_critical);
#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	set_mcpu_clock_default(in_critical);
#endif
}

#ifdef CONFIG_CPU_FREQ_DEFAULT_GOV_PERFORMANCE
static unsigned int cpu_freq_gov_mode = CPU_FREQ_GOV_PERFORMANCE;
#elif defined(CONFIG_CPU_FREQ_DEFAULT_GOV_USERSPACE)
static unsigned int cpu_freq_gov_mode = CPU_FREQ_GOV_USERSPACE;
#elif defined(CONFIG_CPU_FREQ_DEFAULT_GOV_ONDEMAND)
static unsigned int cpu_freq_gov_mode = CPU_FREQ_GOV_ONDEMAND;
#elif defined(CONFIG_CPU_FREQ_DEFAULT_GOV_CONSERVATIVE)
static unsigned int cpu_freq_gov_mode = CPU_FREQ_GOV_CONSERVATIVE;
#else
static unsigned int cpu_freq_gov_mode = CPU_FREQ_GOV_PERFORMANCE;
#endif
int set_cpu_freq_gov_mode(unsigned int mode)
{
	if (mode > CPU_FREQ_GOV_CONSERVATIVE)
		return -1;
	if (cpu_freq_gov_mode == mode)
		return 0;
#if defined(CONFIG_CPU_FREQ_GOV_USERSPACE)
	if (mode == CPU_FREQ_GOV_USERSPACE) {
		cpu_freq_gov_mode = mode;
		set_cpu_clock_default(0);
		return 0;
	}
#endif

#if defined(CONFIG_CPU_FREQ_GOV_PERFORMANCE)
	if (mode == CPU_FREQ_GOV_PERFORMANCE) {
		cpu_freq_gov_mode = mode;
		set_cpu_clock_default(0);
		return 0;
	}
#endif

#if defined(CONFIG_CPU_FREQ_GOV_ONDEMAND)
	if (mode == CPU_FREQ_GOV_ONDEMAND) {
		cpu_freq_gov_mode = mode;
		return 0;
	}
#endif

#if defined(CONFIG_CPU_FREQ_GOV_CONSERVATIVE)
	if (mode == CPU_FREQ_GOV_CONSERVATIVE) {
		cpu_freq_gov_mode = mode;
		return 0;
	}
#endif
	return -1;
}

unsigned int get_cpu_freq_gov_mode(void)
{
	return cpu_freq_gov_mode;
}

void get_cpu_gov_freq_idle(unsigned int *freq_mhz, unsigned long *idle_per)
{
	if (freq_mhz)
		*freq_mhz = __cpu_clock_mhz;

	if (idle_per)
		*idle_per = ulIdlePercent;
}

#if defined(CONFIG_CPU_FREQ_GOV_ONDEMAND) || defined(CONFIG_CPU_FREQ_GOV_CONSERVATIVE)
#define max(a, b) (((a) > (b)) ? (a) : (b))
static void cpu_freq_governor_callback(TimerHandle_t pxTimer)
{
	ulIdlePercent = ulTaskGetIdleRunTimePercent2(1);
#if defined(CONFIG_CPU_FREQ_GOV_CONSERVATIVE)
	if (cpu_freq_gov_mode == CPU_FREQ_GOV_CONSERVATIVE) {
		if (ulIdlePercent > 80) {
			unsigned long clock = __cpu_clock_mhz;
			clock = clock * 95 / 100;
			clock = max(clock, 24);
			set_cpu_clock(7, clock);
		} else if (ulIdlePercent < 20) {
			set_cpu_clock_default(0);
			unsigned long clock = __cpu_clock_mhz;
			clock = clock * 105 / 100;
			if (clock >= __default_cpu_clock_mhz) {
				set_cpu_clock_default(0);
			} else {
				set_cpu_clock(7, clock);
			}
		}
	}
#endif
#if defined(CONFIG_CPU_FREQ_GOV_ONDEMAND)
	if (cpu_freq_gov_mode == CPU_FREQ_GOV_ONDEMAND) {
		if (ulIdlePercent > 80) {
			unsigned long clock = __cpu_clock_mhz;
			clock = clock * 95 / 100;
			clock = max(clock, 24);
			set_cpu_clock(7, clock);
		} else if (ulIdlePercent < 20) {
			set_cpu_clock_default(0);
		}
	}
#endif
#if 0
	static int log_delay;
	if (log_delay++ > 10) {
		printf("clk %u, idle %2lu\r\n", __cpu_clock_mhz, ulIdlePercent);
		log_delay = 0;
	}
#endif
}

static int cpu_freq_governor_init(void)
{
	TimerHandle_t timer =  xTimerCreate("FreqGov", 10, pdTRUE, NULL, cpu_freq_governor_callback);
	if (timer)
		xTimerStart(timer, 10);
	return 0;
}

__initcall(cpu_freq_governor_init);
#endif

int reset(void)
{
	void *wdt_addr = (void *)&WDT0;

	arch_local_irq_disable();
#ifdef CONFIG_SOC_HC17XX
	REG32_WRITE(wdt_addr + 0x1c, 0x1ACCE551);
	REG32_WRITE(wdt_addr, 0xfffffff0);
	REG32_WRITE(wdt_addr + 4, 0x02);
	REG32_WRITE(wdt_addr + 8, 0xc100);
	REG32_WRITE(wdt_addr + 0x1c, 0);
#else
	REG32_WRITE(wdt_addr, 0xfffffff0);
	REG32_WRITE(wdt_addr + 4, 0x26);
#endif
	asm volatile(".word 0x1000ffff; nop; nop;"); /* Wait for reboot */
}

static void print_usage(const char *prog)
{
	printf("Usage: %s [-ush]\n", prog);
	puts("  -u --upgrade  reboot enter usb upgrade\n"
	     "  -s --slot     reboot enter firmware slot [p|primary, s|secondary]\n"
	     "  -l --logo     reboot with boot feature showlogo [on, off]\n"
	     "  -f --feature  reboot with feature, 0: undef, 1: logo on, 2: logo off, 3: osdlogo on, 4: osdlogo off\n"
	     "  -h --help     print help usage\n");
}

static int do_reset(int argc, char **argv)
{
	int nr;
	int feature;
	unsigned long slot = REG8_READ((void *)&SYS_BOOTUP_SLOT_REG);

	nr = STANDBY_BOOTUP_SLOT_NR(slot);
	feature = STANDBY_BOOTUP_SLOT_FEATURE(slot);

	while (1) {
		static const struct option lopts[] = {
			{ "upgrade", 1, 0, 'u' },
			{ "slot",    1, 0, 's' },
			{ "logo",    1, 0, 'l' },
			{ "feature", 1, 0, 'f' },
			{ NULL, 0, 0, 0 },
		};
		int c;

		c = getopt_long(argc, argv, "us:l:f:h", lopts, NULL);

		if (c == -1)
			break;

		switch (c) {
		case 'u':
			REG16_WRITE((void *)&SYS_HCPROGRAMMER_FLAG_REG, 0x5991);
			break;
		case 's':
			if (!strcasecmp(optarg, "p") || !strcasecmp(optarg, "primary"))
				nr = STANDBY_BOOTUP_SLOT_NR_PRIMARY;
			else if (!strcasecmp(optarg, "s") || !strcasecmp(optarg, "secondary")) {
				nr = STANDBY_BOOTUP_SLOT_NR_SECONDARY;
			}
			break;
		case 'l':
			if (!strcasecmp(optarg, "on"))
				feature = STANDBY_BOOTUP_SLOT_FEATURE_LOGO_ON;
			else if (!strcasecmp(optarg, "off"))
				feature = STANDBY_BOOTUP_SLOT_FEATURE_LOGO_OFF;
			break;
		case 'f':
			feature = strtoll(optarg, NULL, 0);
			break;
		case 'h':
		default:
			print_usage(argv[0]);
			return 0;
		}
	}

	slot = STANDBY_BOOTUP_SLOT(nr, feature);
	REG8_WRITE((void *)&SYS_BOOTUP_SLOT_REG, slot);

	reset();
	return 0;
}

CONSOLE_CMD(reset, NULL, do_reset, CONSOLE_CMD_MODE_SELF, "reset system")
