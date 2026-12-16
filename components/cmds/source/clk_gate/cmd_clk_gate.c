#include <getopt.h>
#include <stdint.h>
#include <stdio.h>

#include <generated/br2_autoconf.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/io.h>
#include <kernel/lib/console.h>

static void clk_gate_usage(const char *prog)
{
	printf("Usage: %s\n", prog);
	printf("       %s -h\n", prog);
	printf("       clk_gate_enable <idx|name>\n");
	printf("       clk_gate_disable <idx|name>\n");
}

static void clk_gate_ctrl_usage(const char *prog)
{
	printf("Usage: %s <idx|name>\n", prog);
	printf("       %s -h\n", prog);
	printf("Example:\n");
	printf("       %s 50\n", prog);
	printf("       %s USB0_CLK\n", prog);
}

static int clk_gate_parse_idx(const char *arg, int *gate)
{
	int value = 0;
	const char *p;

	if ((arg == NULL) || (gate == NULL) || (*arg == '\0'))
		return -1;

	for (p = arg; *p != '\0'; p++) {
		if ((*p < '0') || (*p > '9'))
			return -1;
		value = value * 10 + (*p - '0');
		if (value >= MAX_GATE)
			return -1;
	}

	*gate = value;
	return 0;
}

static char clk_gate_upper_char(char c)
{
	if ((c >= 'a') && (c <= 'z'))
		return c - ('a' - 'A');

	return c;
}

static int clk_gate_name_match(const char *arg, const char *name)
{
	if ((arg == NULL) || (name == NULL))
		return 0;

	while ((*arg != '\0') && (*name != '\0')) {
		if (clk_gate_upper_char(*arg) != clk_gate_upper_char(*name))
			return 0;
		arg++;
		name++;
	}

	return (*arg == '\0') && (*name == '\0');
}

static int clk_gate_parse_arg(const char *arg, int *gate)
{
	int i;
	struct hc_clk_gate_desc desc;

	if (clk_gate_parse_idx(arg, gate) == 0)
		return 0;

	for (i = 0; i < MAX_GATE; i++) {
		if (hc_clk_gate_get_desc(i, &desc) == 0 &&
		    clk_gate_name_match(arg, desc.name)) {
			*gate = i;
			return 0;
		}
	}

	return -1;
}

static int clk_gate_set_state(int gate, int enable)
{
	struct hc_clk_gate_desc desc;
	uint32_t reg_val;

	if (hc_clk_gate_get_desc(gate, &desc) != 0)
		return -1;
	if (!desc.valid)
		return -2;

	reg_val = REG32_READ(desc.reg_addr);
	if (enable)
		REG32_WRITE(desc.reg_addr, reg_val & ~BIT(desc.bit));
	else
		REG32_WRITE(desc.reg_addr, reg_val | BIT(desc.bit));

	reg_val = REG32_READ(desc.reg_addr);
	printf("%s %s: idx=%d reg=0x%08lx bit=%u raw=%lu state=%s\n",
	       enable ? "enable" : "disable",
	       desc.name, gate, (unsigned long)desc.reg_addr, (unsigned int)desc.bit,
	       (unsigned long)((reg_val >> desc.bit) & 0x1),
	       ((reg_val >> desc.bit) & 0x1) ? "disable" : "enable");

	return 0;
}

static void clk_gate_print_table_header(const char *title)
{
	printf("\n%s:\n", title);
	printf("%-4s | %-24s | %-10s | %-3s | %-3s | %-7s\n",
	       "idx", "name", "reg", "bit", "raw", "state");
	printf("-----+--------------------------+------------+-----+-----+--------\n");
}

static void clk_gate_print_status_table(int enable)
{
	int gate;
	struct hc_clk_gate_desc desc;
	uint32_t reg_val;
	uint32_t raw;

	clk_gate_print_table_header(enable ? "enable clock gates" : "disable clock gates");

	for (gate = 0; gate < MAX_GATE; gate++) {
		if (hc_clk_gate_get_desc(gate, &desc) != 0 || !desc.valid)
			continue;

		reg_val = REG32_READ(desc.reg_addr);
		raw = (reg_val >> desc.bit) & 0x1;
		if ((enable && raw) || (!enable && !raw))
			continue;

		printf("%-4d | %-24s | 0x%08lx | %-3u | %-3lu | %-7s\n",
		       gate, desc.name, (unsigned long)desc.reg_addr, (unsigned int)desc.bit,
		       (unsigned long)raw, raw ? "disable" : "enable");
	}
}

static int clk_gate_ctrl(int argc, char **argv, int enable)
{
	int ch;
	int gate;
	int ret;

#if !defined(CONFIG_SOC_HC15XX) && !defined(CONFIG_SOC_HC16XX) && !defined(CONFIG_SOC_HC17XX)
	printf("%s command is only supported on HC15XX/HC16XX/HC17XX.\n", argv[0]);
	return -1;
#endif

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "h")) != EOF) {
		switch (ch) {
		case 'h':
			clk_gate_ctrl_usage(argv[0]);
			return 0;
		default:
			printf("Invalid parameter: %c\n", ch);
			clk_gate_ctrl_usage(argv[0]);
			return -1;
		}
	}

	if (optind + 1 != argc) {
		clk_gate_ctrl_usage(argv[0]);
		return -1;
	}

	if (clk_gate_parse_arg(argv[optind], &gate) != 0) {
		printf("Invalid clock gate: %s\n", argv[optind]);
		return -1;
	}

	ret = clk_gate_set_state(gate, enable);
	if (ret == -2) {
		printf("Clock gate is not supported on this platform: %s\n", argv[optind]);
		return -1;
	}
	if (ret != 0)
		return -1;

	return 0;
}

static int clk_gate_enable_cmd(int argc, char **argv)
{
	return clk_gate_ctrl(argc, argv, 1);
}

static int clk_gate_disable_cmd(int argc, char **argv)
{
	return clk_gate_ctrl(argc, argv, 0);
}

static int clk_gate_status(int argc, char **argv)
{
	int ch;
	int gate;
	int i;
	int n = 0;
	struct hc_clk_gate_desc desc;
	/* 最多 8 个不同的时钟 gate 寄存器地址，动态收集，兼容各平台 */
	uint32_t addrs[8];
	int found;

#if !defined(CONFIG_SOC_HC15XX) && !defined(CONFIG_SOC_HC16XX) && !defined(CONFIG_SOC_HC17XX)
	printf("clk_gate command is only supported on HC15XX/HC16XX/HC17XX.\n");
	return -1;
#endif

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "h")) != EOF) {
		switch (ch) {
		case 'h':
			clk_gate_usage(argv[0]);
			return 0;
		default:
			printf("Invalid parameter: %c\n", ch);
			clk_gate_usage(argv[0]);
			return -1;
		}
	}

	/* 收集所有有效 gate 用到的寄存器地址（去重，保持顺序） */
	for (gate = 0; gate < MAX_GATE; gate++) {
		if (hc_clk_gate_get_desc(gate, &desc) != 0 || !desc.valid)
			continue;
		found = 0;
		for (i = 0; i < n; i++) {
			if (addrs[i] == desc.reg_addr) {
				found = 1;
				break;
			}
		}
		if (!found && n < (int)(sizeof(addrs) / sizeof(addrs[0])))
			addrs[n++] = desc.reg_addr;
	}

	printf("clock gate registers:\n");
	for (i = 0; i < n; i++)
		printf("  [0x%08lx] = 0x%08lx\n",
		       (unsigned long)addrs[i], (unsigned long)REG32_READ(addrs[i]));

	clk_gate_print_status_table(1);
	clk_gate_print_status_table(0);

	return 0;
}

CONSOLE_CMD(clk_gate, NULL, clk_gate_status, CONSOLE_CMD_MODE_SELF,
	    "dump clock gate status")
CONSOLE_CMD(clk_gate_enable, NULL, clk_gate_enable_cmd, CONSOLE_CMD_MODE_SELF,
	    "enable clock gate by idx or name")
CONSOLE_CMD(clk_gate_disable, NULL, clk_gate_disable_cmd, CONSOLE_CMD_MODE_SELF,
	    "disable clock gate by idx or name")
