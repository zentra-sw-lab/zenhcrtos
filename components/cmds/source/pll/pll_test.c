#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <math.h>
#include <kernel/delay.h>
#include <kernel/lib/console.h>

/**
 *
 * PLL test file
 * For testing PLL configuration functionality
 */

#include <stdio.h>
#include "hc_pll.h"


static void print_config_info(int index, bool verbose)
{
	extern pll_config_list_t pll_config_list[];
	pll_config_list_t *cfg = &pll_config_list[index];

	/* 配置表字段单位：pll(Hz)、spread_percentage(ppm)、modulation_rate(Hz)，转换后显示 */
	printf("频率: %.1f MHz\n", cfg->pll / 1e6);
	printf("展频: %.1f‰ (%.3f%%)\n", cfg->spread_percentage / 1000.0, cfg->spread_percentage / 10000.0);
	printf("调制速率: %d KHz\n", cfg->modulation_rate / 1000);

	if (verbose) {
		printf("寄存器参数:\n");
		printf("  refdiv_core: %d\n", cfg->refdiv_core);
		printf("  fbdiv_core: %d\n", cfg->fbdiv_core);
		printf("  frac_core: %d\n", cfg->frac_core);
		printf("  postdiv1: %d\n", cfg->postdiv1);
		printf("  postdiv2: %d\n", cfg->postdiv2);
		if (cfg->spread_percentage > 0) {
			printf("  frac_core_add: %d\n", cfg->frac_core_add);
			printf("  ssg_level_tar: %d\n", cfg->ssg_level_tar);
		}
	}
}

static int test_single_config(pll_id_e pll_id, int index, double *actual_freq)
{
	extern void pll_config_with_list(pll_id_e pll_id, int list_num);

	pll_config_with_list(pll_id, index);

	REG32_SET_BITS(0xb8800090, 0x02 << 26, 0x03 << 26);

	return 0;
}

static void print_list_test_usage(const char *cmd_name)
{
	printf("用法: %s [选项]\n\n", cmd_name);

	if (strcmp(cmd_name, "pll_test_list") == 0) {
		printf("选项:\n");
		printf("  -i, --index <num>   配置表索引 (0-34), 必需参数\n");
		printf("  -p, --pll <num>     PLL ID (0-3), 默认 3 (DEPLL)\n");
		printf("  -v, --verbose       详细输出模式\n");
		printf("  -h, --help          显示此帮助信息\n\n");
		printf("示例:\n");
		printf("  %s -i 0              # 测试索引0 (50MHz不带展频)\n", cmd_name);
		printf("  %s -i 7 -v           # 测试索引7, 详细输出\n", cmd_name);
		printf("  %s --index 12 --pll 3  # 长选项格式\n", cmd_name);
	}
}

int test_pll_config_list_single(int argc, char **argv)
{
	extern pll_config_list_t pll_config_list[];
	int index = -1;
	int pll_id = DEPLL;
	bool verbose = false;
	int ret;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "index",   required_argument, 0, 'i' },
			{ "pll",     required_argument, 0, 'p' },
			{ "verbose", no_argument,       0, 'v' },
			{ "help",    no_argument,       0, 'h' },
			{ NULL,      0,                 0, 0 },
		};
		int c;

		c = getopt_long(argc, argv, "i:p:vh", lopts, NULL);

		if (c == -1)
			break;

		switch (c) {
		case 'i':
			index = atoi(optarg);
			break;
		case 'p':
			pll_id = atoi(optarg);
			if (pll_id < 0 || pll_id > 3) {
				printf("错误: PLL ID 必须在 0-3 之间\n");
				return -1;
			}
			break;
		case 'v':
			verbose = true;
			break;
		case 'h':
		default:
			print_list_test_usage("pll_test_list");
			return 0;
		}
	}

	if (index < 0) {
		printf("错误: 必须指定配置表索引 (-i)\n\n");
		print_list_test_usage("pll_test_list");
		return -1;
	}

	int max_index = pll_get_config_list_size() - 1;
	if (index < 0 || index > max_index) {
		printf("错误: 配置表索引必须在 0-%d 之间\n", max_index);
		return -1;
	}

	//const char *pll_names[] = { "SPLL", "APLL", "DPLL", "DEPLL/EPLL" };
	printf("========== 配置表项测试 [索引 %d] ==========\n", index);
	print_config_info(index, verbose);

	double actual_freq = 0.0;
	ret = test_single_config(pll_id, index, &actual_freq);
	if (ret < 0) {
		return ret;
	}
}

CONSOLE_CMD(pll_test_list, NULL, test_pll_config_list_single, CONSOLE_CMD_MODE_SELF, "test single config from pll_config_list")
