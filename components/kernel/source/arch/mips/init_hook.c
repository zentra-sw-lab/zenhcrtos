#include <generated/br2_autoconf.h>
#include <string.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <unistd.h>

static unsigned int cache_patch_read = 0;
extern void _start(void);
extern int OsKHeapInit(void);
extern int OsKMmzInit(void);

void __attribute__((weak)) hardware_init_hook(void)
{
	REG32_WRITE((uint32_t)&SYSIO0 + 0x38, 0);
	REG32_WRITE((uint32_t)&SYSIO0 + 0x3c, 0);
	REG32_CLR_BIT((uint32_t)&SYSIO0 + 0x40, BIT2);
	REG32_CLR_BIT((uint32_t)0xb8870000, BIT25);
	/* keep ejtag only */
#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC16XX)
	REG32_SET_BIT((uint32_t)&STRAP_PIN_CTRL, BIT17 | BIT18 | BIT19 | BIT20 | BIT24 | BIT25 | BIT26);
#elif defined(CONFIG_SOC_HC17XX)
	REG32_SET_BIT((uint32_t)&STRAP_PIN_CTRL, BIT1 | BIT2 | BIT3 | BIT4 | BIT5 | BIT6 | BIT7 | BIT8 | BIT9 | BIT10);
#endif

#if defined(CONFIG_SYS_RST_WDT)
	REG32_SET_BIT((uint32_t)&SYSIO0 + 0x80, BIT23);
	usleep(1);
	REG32_CLR_BIT((uint32_t)&SYSIO0 + 0x80, BIT23);
#endif
	sys_hcprogrammer_check();
	return;
}

#define usec2tick(usec) ((usec)*27 / 128)
void __attribute__ ((section(".standby.text"))) hw_watchdog_reset(unsigned long delay_us)
{
	void *wdt_addr = (void *)&WDT0;

#if defined(CONFIG_SOC_HC17XX)
	REG32_WRITE(wdt_addr + 0x1c, 0x1ACCE551);
	REG32_WRITE(wdt_addr, 0 - usec2tick(delay_us));
	REG32_WRITE(wdt_addr + 4, 0x02);
	REG32_WRITE(wdt_addr + 8, 0xc100);
	REG32_WRITE(wdt_addr + 0x1c, 0);
#else
	REG32_WRITE(wdt_addr + 4, 0);
	REG32_WRITE(wdt_addr, 0 - usec2tick(delay_us));
	REG32_WRITE(wdt_addr + 4, 0x26);
#endif
}

void __attribute__ ((section(".standby.text"))) hw_watchdog_disable(void)
{
	void *wdt_addr = (void *)&WDT0;
#if defined(CONFIG_SOC_HC17XX)
	REG32_WRITE(wdt_addr + 0x1c, 0x1ACCE551);
	REG32_WRITE(wdt_addr + 8, 0xc1c1c1c1);
	REG32_WRITE(wdt_addr + 0x1c, 0);
#else
	REG32_WRITE(wdt_addr + 4, 0);
#endif
}

void __attribute__((weak)) ddr_256MB_space_mapping(void)
{
#if (defined CONFIG_CPU_MIPS32R1) && (defined CONFIG_SOC_HC16XX) && !(defined BR2_PACKAGE_APPS_AVP)
	REG32_CLR_BIT((uint32_t)&MSYSIO0 + 0x220, BIT24);
#else
	REG32_SET_BIT((uint32_t)&MSYSIO0 + 0x220, BIT24);
#endif
}

void __attribute__((weak)) ddr_access_priority_init(void)
{
#ifdef CONFIG_SOC_HC16XX
	/* DE */
	*(volatile uint32_t *)0xb8801010 &= ~(1 << 22);
	*(volatile uint32_t *)0xb8801024 &= ~(0xff << 16);
	*(volatile uint32_t *)0xb8801024 |= (0x40 << 16);
	*(volatile uint32_t *)0xb880100c &= ~(0x3 << 28);
	*(volatile uint32_t *)0xb880100c |= (0x1 << 28);

	*(volatile uint32_t *)0xb8801010 &= ~(0x3 << 18);
	*(volatile uint32_t *)0xb8801020 &= ~(0xffff << 16);
	*(volatile uint32_t *)0xb8801020 |= (0x4040 << 16);
	*(volatile uint32_t *)0xb880100c &= ~(0xf << 20);
	*(volatile uint32_t *)0xb880100c |= (0xA << 20);

	/* VE */
	*(volatile uint32_t *)0xb8801010 &= ~(0x3 << 20);
	*(volatile uint32_t *)0xb8801024 &= ~(0xffff << 0);
	*(volatile uint32_t *)0xb8801024 |= (0xA0A0 << 0);
	*(volatile uint32_t *)0xb880100c &= ~(0xF << 24);
	*(volatile uint32_t *)0xb880100c |= (0xA << 24);

	//4K DE
	/**************************************************/
	*(volatile uint32_t *)0xb8801010 &= ~(0x1 << 26);
	*(volatile uint32_t *)0xb880107C &= ~(0xFF << 16);
	*(volatile uint32_t *)0xb880107C |= (0x10 << 16);
	*(volatile uint32_t *)0xb8801010 &= ~(0x3 << 4);
	//    *(volatile uint32_t *)0xb8801010 |= (0x2 << 4);
	*(volatile uint32_t *)0xb8801010 |= (0x0 << 4);

	*(volatile uint32_t *)0xb8801010 &= ~(0x1 << 28);
	*(volatile uint32_t *)0xb8801080 &= ~(0xFF);
	*(volatile uint32_t *)0xb8801080 |= (0x10);
	*(volatile uint32_t *)0xb8801010 &= ~(0x3 << 8);
	*(volatile uint32_t *)0xb8801010 |= (0x2<< 8);

	*(volatile uint32_t *)0xb8801010 &= ~(0x1 << 31);
	*(volatile uint32_t *)0xb8801080 &= ~(0xFF << 24);
	*(volatile uint32_t *)0xb8801080 |= (0x10 << 24);
	*(volatile uint32_t *)0xb8801010 &= ~(0x3 << 14);
	*(volatile uint32_t *)0xb8801010 |= (0x2 << 14);
	/**************************************************/
#elif defined(CONFIG_SOC_HC17XX)
	// 2026/3/3
	*(volatile uint32_t *)0xb880100c = 0xFFDF4050;//0xFFFF4050;
	*(volatile uint32_t *)0xb8801010 = 0xFF42FFDF;//0xFB42FFDF;
	*(volatile uint32_t *)0xb8801018 = 0x0F0004F0;//Modify de_osd's slice to prevent OSD flickering(0x0F0001F0->0x0F0004F0)2026_10_13
	*(volatile uint32_t *)0xb8801020 = 0xFF10FFFF;
	*(volatile uint32_t *)0xb8801078 = 0xFFFFFFF0;
	*(volatile uint32_t *)0xb880107C = 0xFF00FFFF;
	*(volatile uint32_t *)0xB8801834 = 0x88800F00;
#elif defined(CONFIG_SOC_HC15XX)
	*(volatile uint32_t *)0xb880100c = 0xefff4055;
	*(volatile uint32_t *)0xb8801010 &= 0xffffffef;
	*(volatile uint32_t *)0xb8801070 &= 0xffff00ff;
	*(volatile uint32_t *)0xb8801070 |= 0x00002000;
#endif
}

void __attribute__((weak)) cpu_clock_init(void)
{
	hw_watchdog_reset(50000);
	set_cpu_clock_default(1);
	hw_watchdog_disable();
}

static int platform_setup_setbit(unsigned long node, const char *uname,
					int depth, void *data)
{
	char *type = (char *)fdt_get_property_data_by_name(node, "device_type", NULL);
	char *st = (char *)fdt_get_property_data_by_name(node, "status", NULL);
	u32 i, nreg, base, offset, value;

	if (st!= NULL)
		if (strcmp(st, "disabled") == 0)
			return 0;

	if (type == NULL) {
		/*
		 * The longtrail doesn't have a device_type on the
		 * /memory node, so look for the node called /memory@0.
		 */
		if (depth != 1 ||
		    strcmp(uname, "hichip,hcrtos-setup-setbit") != 0)
			return 0;
	} else if (strcmp(type, "hichip,hcrtos-setup-setbit") != 0)
		return 0;

	nreg = 0;

	if (fdt_get_property_data_by_name(node, "reg_bit", &nreg) == NULL)
		nreg = 0;
	nreg /= 12;
	if (nreg == 0)
		return 0;

	for (i = 0; i < nreg; i++) {
		fdt_get_property_u_32_index(node, "reg_bit", i * 3 + 0, &base);
		fdt_get_property_u_32_index(node, "reg_bit", i * 3 + 1, &offset);
		fdt_get_property_u_32_index(node, "reg_bit", i * 3 + 2, &value);
		if (value == 1) {
			void *caddr = (void *)MIPS_UNCACHED_ADDR(base);
			REG32_SET_BIT(caddr, BIT(offset));
		} else if (value == 0) {
			void *caddr = (void *)MIPS_UNCACHED_ADDR(base);
			REG32_CLR_BIT(caddr, BIT(offset));
		}
	}

	return 0;
}

static int platform_setup_setreg(unsigned long node, const char *uname,
				 int depth, void *data)
{
	char *type = (char *)fdt_get_property_data_by_name(node, "device_type", NULL);
	char *st = (char *)fdt_get_property_data_by_name(node, "status", NULL);
	u32 i, nreg, base, value;

	if (st!= NULL)
		if (strcmp(st, "disabled") == 0)
			return 0;

	if (type == NULL) {
		if (depth != 1 ||
		    strcmp(uname, "hichip,hcrtos-setup-setreg") != 0)
			return 0;
	} else if (strcmp(type, "hichip,hcrtos-setup-setreg") != 0)
		return 0;

	nreg = 0;

	if (fdt_get_property_data_by_name(node, "reg_value", &nreg) == NULL)
		nreg = 0;
	nreg /= 8;
	if (nreg == 0)
		return 0;

	for (i = 0; i < nreg; i++) {
		fdt_get_property_u_32_index(node, "reg_value", i * 2 + 0, &base);
		fdt_get_property_u_32_index(node, "reg_value", i * 2 + 1, &value);
		if (base != 0) {
			void *caddr = (void *)MIPS_UNCACHED_ADDR(base);
			REG32_WRITE(caddr, value);
		}
	}

	return 0;
}

unsigned int __attribute__((noinline)) write_sync(void)
{
	unsigned int ret = 0;

	if (cache_patch_read) {
		/* for the last write ops before this read ops */
		asm("   sync");
		ret = *(unsigned int *)cache_patch_read;
		asm("   sync");
	}

	return ret;
}

unsigned int __attribute__((weak)) is_amp(void)
{
	return 0;
}

/* Constructors are called in reverse order of the list. */
//__attribute__((weak)) void __do_global_ctors_aux(void)
//{
//}

void sys_strap_pin_ejtag_disable(void)
{
	void *strap_pin_addr = (void *)&STRAP_PIN_CTRL;
#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC16XX)
	REG32_SET_BIT(strap_pin_addr, BIT16);
#elif defined(CONFIG_SOC_HC17XX)
	REG32_SET_BIT(strap_pin_addr, BIT0);
#endif
}

void sys_strap_pin_ejtag_enable(void)
{
	void *strap_pin_addr = (void *)&STRAP_PIN_CTRL;
#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC16XX)
	REG32_CLR_BIT(strap_pin_addr, BIT16);
#elif defined(CONFIG_SOC_HC17XX)
	REG32_CLR_BIT(strap_pin_addr, BIT0);
#endif
}

static void disabled_strap_pin(void)
{
	void *strap_pin_addr = (void *)&STRAP_PIN_CTRL;
#ifdef CONFIG_SOC_HC17XX
	REG32_SET_BIT(strap_pin_addr, BIT1); //disabled sflash cs/clk/mosi/miso pin
	REG32_SET_BIT(strap_pin_addr, BIT2); //disabled uart0 strap pin
	REG32_SET_BIT(strap_pin_addr, BIT3); //disabled sflash csj strap pin
	REG32_SET_BIT(strap_pin_addr, BIT4); //disabled sflash holdj strap pin
	REG32_SET_BIT(strap_pin_addr, BIT8); //disabled sflash wj strap pin
#elif defined(CONFIG_SOC_HC16XX)
	REG32_SET_BIT(strap_pin_addr, BIT17); //disabled sflash cs/clk/mosi/miso pin
	REG32_SET_BIT(strap_pin_addr, BIT18); //disabled uart0 strap pin
	REG32_SET_BIT(strap_pin_addr, BIT19); //disabled sflash csj strap pin
	REG32_SET_BIT(strap_pin_addr, BIT20); //disabled sflash holdj strap pin
	REG32_SET_BIT(strap_pin_addr, BIT24); //disabled sflash wj strap pin
#elif defined(CONFIG_SOC_HC15XX)
	REG32_SET_BIT(strap_pin_addr, BIT18); //disabled uart0 strap pin
	REG32_SET_BIT(strap_pin_addr, BIT19); //disabled uart0 strap pin
#endif
}

void __attribute__((weak)) software_init_hook(void)
{
	cache_patch_read = MIPS_UNCACHED_ADDR((int)_start);
	ddr_256MB_space_mapping();
	ddr_access_priority_init();
	fdt_early_setup();
	cpu_clock_init();
	sys_hcprogrammer_check();
	OsKHeapInit();
	OsKMmzInit();
	fdt_setup();

	of_scan_flat_dt(platform_setup_setbit, NULL);
	of_scan_flat_dt(platform_setup_setreg, NULL);

	disabled_strap_pin();

	//__do_global_ctors_aux();
	sys_hcprogrammer_check();
}
