#include <errno.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <kernel/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/module.h>
#include <kernel/lib/console.h>
#include <kernel/io.h>

#if (defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC16XX))
static int meminfo(int argc, char **argv)
{
	uint32_t size = 0, type = 0, frequency = 0, ic;

	type = REG32_GET_FIELD2(0xb8801000, 23, 1);
	size = REG32_GET_FIELD2(0xb8801000, 0, 3);
	frequency = REG32_GET_FIELD2(0xb8800070, 4, 3);

	type = type + 2;

	size = 16 << (size);

	switch (frequency) {
	case 0:
		frequency = 800;
		break;
	case 1:
		frequency = 1066;
		break;
	case 2:
		frequency = 1333;
		break;
	case 3:
		frequency = 1600;
		break;
	case 4:
		frequency = 600;
		break;
	default:
		break;
	}

	ic = REG8_READ(0xb8800003);
	if (REG16_GET_BIT(0xb880048a, BIT15)) {
		if (ic == 0x15) 
			frequency = REG16_GET_FIELD2(0xb880048a, 0, 15) * 12;
		else if (ic == 0x16)
			frequency = REG16_GET_FIELD2(0xb880048a, 0, 15) * 24;
	}

	printf("\nDDR Info:\n");
	printf("\ttype:DDR%ld\n", type);
	printf("\tsize:%ldM\n", size);
	printf("\tfreq:%ldMHz\n\n", frequency);

	return 0;
}
#elif CONFIG_SOC_HC17XX
static int meminfo(int argc, char **argv)
{
	#define REGSYS_BASE  0xb8800000
	#define DMCTRL_BASE  0xb8801000
	#define DDRPHY_BASE  0xb883e000

	uint32_t reg_480, reg_484, reg_488;
	uint32_t frac, n, ref_div;
	uint32_t frequency, type, size;
	uint32_t dcr, ddr_mode, cfg_mem, csize;

	reg_480 = REG32_READ(REGSYS_BASE + 0x480);
	reg_484 = REG32_READ(REGSYS_BASE + 0x484);
	reg_488 = REG32_READ(REGSYS_BASE + 0x488);

	frac = reg_484 & 0xFFFFFF;
	n = (reg_488 >> 16) & 0x1FFF;
	ref_div = reg_488 & 0x3F;

	if (ref_div == 0) {
		frequency = 0;
	} else {
		frequency = (24 * n) / ref_div;
		if (frac != 0) {
			uint32_t frac_contrib = (24 * (frac / 65536)) / (ref_div * 256);
			frequency += frac_contrib;
		}
	}

	dcr = REG32_READ(DDRPHY_BASE + 0x0044);
	ddr_mode = dcr & 0x7;

	switch (ddr_mode) {
	case 1:
		type = 1;
		break;
	case 2:
		type = 2;
		break;
	case 3:
		type = 3;
		break;
	default:
		type = 0;
		break;
	}

	cfg_mem = REG32_READ(DMCTRL_BASE + 0x0000);
	csize = cfg_mem & 0x7;

	switch (csize) {
	case 0:
		size = 16;
		break;
	case 1:
		size = 32;
		break;
	case 2:
		size = 64;
		break;
	case 3:
		size = 128;
		break;
	case 4:
		size = 256;
		break;
	case 5:
		size = 512;
		break;
	default:
		size = 0;
		break;
	}

	printf("\nDDR Info:\n");
	if (type > 0) {
		printf("\ttype:DDR%ld\n", type);
	} else {
		printf("\ttype:Unknown\n");
	}
	printf("\tsize:%ldM\n", size);
	printf("\tfreq:%ldMHz\n\n", frequency);

	return 0;
}
#endif

static int show_meminfo(void)
{
	return meminfo(0, NULL);
}

__initcall(show_meminfo);

CONSOLE_CMD(meminfo, NULL, meminfo, CONSOLE_CMD_MODE_SELF, "show memory info")
