#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <getopt.h>
#include <string.h>
#include <ctype.h>
#include <inttypes.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <hcfota.h>

#include <libfdt.h>
#include <libfdt_env.h>
#include <fdt.h>
#include "fdt_api.h"

#include <hcuapi/pinpad.h>

#include "util.h"

#define max(a, b)                                                              \
	({                                                                     \
		typeof(a) _a = a;                                              \
		typeof(b) _b = b;                                              \
		_a > _b ? _a : _b;                                             \
	})

enum {
	IH_COMP_NONE = 0, /*  No   Compression Used       */
	IH_COMP_GZIP, /* gzip  Compression Used       */
	IH_COMP_LZMA, /* lzma  Compression Used       */
};

enum {
	IH_DEVT_SPINOR = 0, /*  spi norflash       */
	IH_DEVT_SPINAND, /* spi nandflash       */
	IH_DEVT_PNAND, /* parallel nandflash       */
	IH_DEVT_EMMC, /* emmc or sd-card       */
	IH_DEVT_SPINOR1, /*  spi norflash 1      */
	IH_DEVT_SPINAND1, /* spi nandflash 1      */
	IH_DEVT_NONE, /*  none      */
};

enum {
	IH_ENTTRY_NORMAL = 0, /*  normal entry       */
	IH_ENTTRY_REMAP = 1, /*  remap entry       */
	IH_ENTTRY_DDRINFO = 2, /*  ddrinfo entry       */
	IH_ENTTRY_UPDATER = 3, /*  updater entry       */
	IH_ENTTRY_PARTINFO = 4, /*  partition info entry       */
};

static const char *map_entry_type[] = {
	[IH_ENTTRY_NORMAL] = "normal",
	[IH_ENTTRY_REMAP] = "remap",
	[IH_ENTTRY_DDRINFO] = "ddrinfo",
	[IH_ENTTRY_UPDATER] = "updater",
	[IH_ENTTRY_PARTINFO] = "partinfo",
};

static const char *map_device_type[] = {
	[IH_DEVT_SPINOR] = "spinor",
	[IH_DEVT_SPINAND] = "spinand",
	[IH_DEVT_PNAND] = "pnand",
	[IH_DEVT_EMMC] = "sdmmc",
	[IH_DEVT_SPINOR1] = "spinor1",
	[IH_DEVT_SPINAND1] = "spinand1",
	[IH_DEVT_NONE] = "(none)",
};

struct hgpt_header_s
{
	uint32_t offset;
	uint32_t size;
	uint32_t reserved[2];
	char name[16];
};

#define HGPT_MAGIC 0xe00ce00c
struct hgpt_ptable_s
{
	uint32_t magic;
	uint32_t revision;
	uint32_t hgpt_size;
	uint32_t num_partition_entries;
	uint32_t reserved[4];
	struct hgpt_header_s gpt_header[0];
};

extern uint32_t crc32(uint32_t crc, const uint8_t *p, uint32_t len);
extern int mkgpt(int argc, char *argv[]);
extern unsigned long long memparse(const char *ptr, char **retptr);

static const char *pinpad_names[] = {
    [PINPAD_L00] = "PINPAD_L00",
    [PINPAD_L01] = "PINPAD_L01",
    [PINPAD_L02] = "PINPAD_L02",
    [PINPAD_L03] = "PINPAD_L03",
    [PINPAD_L04] = "PINPAD_L04",
    [PINPAD_L05] = "PINPAD_L05",
    [PINPAD_L06] = "PINPAD_L06",
    [PINPAD_L07] = "PINPAD_L07",
    [PINPAD_L08] = "PINPAD_L08",
    [PINPAD_L09] = "PINPAD_L09",
    [PINPAD_L10] = "PINPAD_L10",
    [PINPAD_L11] = "PINPAD_L11",
    [PINPAD_L12] = "PINPAD_L12",
    [PINPAD_L13] = "PINPAD_L13",
    [PINPAD_L14] = "PINPAD_L14",
    [PINPAD_L15] = "PINPAD_L15",
    [PINPAD_L16] = "PINPAD_L16",
    [PINPAD_L17] = "PINPAD_L17",
    [PINPAD_L18] = "PINPAD_L18",
    [PINPAD_L19] = "PINPAD_L19",
    [PINPAD_L20] = "PINPAD_L20",
    [PINPAD_L21] = "PINPAD_L21",
    [PINPAD_L22] = "PINPAD_L22",
    [PINPAD_L23] = "PINPAD_L23",
    [PINPAD_L24] = "PINPAD_L24",
    [PINPAD_L25] = "PINPAD_L25",
    [PINPAD_L26] = "PINPAD_L26",
    [PINPAD_L27] = "PINPAD_L27",
    [PINPAD_L28] = "PINPAD_L28",
    [PINPAD_L29] = "PINPAD_L29",
    [PINPAD_L30] = "PINPAD_L30",
    [PINPAD_L31] = "PINPAD_L31",
    [PINPAD_B00] = "PINPAD_B00",
    [PINPAD_B01] = "PINPAD_B01",
    [PINPAD_B02] = "PINPAD_B02",
    [PINPAD_B03] = "PINPAD_B03",
    [PINPAD_B04] = "PINPAD_B04",
    [PINPAD_B05] = "PINPAD_B05",
    [PINPAD_B06] = "PINPAD_B06",
    [PINPAD_B07] = "PINPAD_B07",
    [PINPAD_B08] = "PINPAD_B08",
    [PINPAD_B09] = "PINPAD_B09",
    [PINPAD_B10] = "PINPAD_B10",
    [PINPAD_B11] = "PINPAD_B11",
    [PINPAD_B12] = "PINPAD_B12",
    [PINPAD_B13] = "PINPAD_B13",
    [PINPAD_B14] = "PINPAD_B14",
    [PINPAD_B15] = "PINPAD_B15",
    [PINPAD_B16] = "PINPAD_B16",
    [PINPAD_B17] = "PINPAD_B17",
    [PINPAD_B18] = "PINPAD_B18",
    [PINPAD_B19] = "PINPAD_B19",
    [PINPAD_B20] = "PINPAD_B20",
    [PINPAD_B21] = "PINPAD_B21",
    [PINPAD_B22] = "PINPAD_B22",
    [PINPAD_B23] = "PINPAD_B23",
    [PINPAD_B24] = "PINPAD_B24",
    [PINPAD_B25] = "PINPAD_B25",
    [PINPAD_B26] = "PINPAD_B26",
    [PINPAD_B27] = "PINPAD_B27",
    [PINPAD_B28] = "PINPAD_B28",
    [PINPAD_B29] = "PINPAD_B29",
    [PINPAD_B30] = "PINPAD_B30",
    [PINPAD_B31] = "PINPAD_B31",
    [PINPAD_R00] = "PINPAD_R00",
    [PINPAD_R01] = "PINPAD_R01",
    [PINPAD_R02] = "PINPAD_R02",
    [PINPAD_R03] = "PINPAD_R03",
    [PINPAD_R04] = "PINPAD_R04",
    [PINPAD_R05] = "PINPAD_R05",
    [PINPAD_R06] = "PINPAD_R06",
    [PINPAD_R07] = "PINPAD_R07",
    [PINPAD_R08] = "PINPAD_R08",
    [PINPAD_R09] = "PINPAD_R09",
    [PINPAD_R10] = "PINPAD_R10",
    [PINPAD_R11] = "PINPAD_R11",
    [PINPAD_R12] = "PINPAD_R12",
    [PINPAD_R13] = "PINPAD_R13",
    [PINPAD_R14] = "PINPAD_R14",
    [PINPAD_R15] = "PINPAD_R15",
    [PINPAD_R16] = "PINPAD_R16",
    [PINPAD_R17] = "PINPAD_R17",
    [PINPAD_R18] = "PINPAD_R18",
    [PINPAD_R19] = "PINPAD_R19",
    [PINPAD_R20] = "PINPAD_R20",
    [PINPAD_R21] = "PINPAD_R21",
    [PINPAD_R22] = "PINPAD_R22",
    [PINPAD_R23] = "PINPAD_R23",
    [PINPAD_R24] = "PINPAD_R24",
    [PINPAD_R25] = "PINPAD_R25",
    [PINPAD_R26] = "PINPAD_R26",
    [PINPAD_R27] = "PINPAD_R27",
    [PINPAD_R28] = "PINPAD_R28",
    [PINPAD_R29] = "PINPAD_R29",
    [PINPAD_R30] = "PINPAD_R30",
    [PINPAD_R31] = "PINPAD_R31",
    [PINPAD_T00] = "PINPAD_T00",
    [PINPAD_T01] = "PINPAD_T01",
    [PINPAD_T02] = "PINPAD_T02",
    [PINPAD_T03] = "PINPAD_T03",
    [PINPAD_T04] = "PINPAD_T04",
    [PINPAD_T05] = "PINPAD_T05",
    [PINPAD_T06] = "PINPAD_T06",
    [PINPAD_T07] = "PINPAD_T07",
    [PINPAD_T08] = "PINPAD_T08",
    [PINPAD_T09] = "PINPAD_T09",
    [PINPAD_T10] = "PINPAD_T10",
    [PINPAD_T11] = "PINPAD_T11",
    [PINPAD_T12] = "PINPAD_T12",
    [PINPAD_T13] = "PINPAD_T13",
    [PINPAD_T14] = "PINPAD_T14",
    [PINPAD_T15] = "PINPAD_T15",
    [PINPAD_T16] = "PINPAD_T16",
    [PINPAD_T17] = "PINPAD_T17",
    [PINPAD_T18] = "PINPAD_T18",
    [PINPAD_T19] = "PINPAD_T19",
    [PINPAD_T20] = "PINPAD_T20",
    [PINPAD_T21] = "PINPAD_T21",
    [PINPAD_T22] = "PINPAD_T22",
    [PINPAD_T23] = "PINPAD_T23",
    [PINPAD_T24] = "PINPAD_T24",
    [PINPAD_T25] = "PINPAD_T25",
    [PINPAD_T26] = "PINPAD_T26",
    [PINPAD_T27] = "PINPAD_T27",
    [PINPAD_T28] = "PINPAD_T28",
    [PINPAD_T29] = "PINPAD_T29",
    [PINPAD_T30] = "PINPAD_T30",
    [PINPAD_T31] = "PINPAD_T31",
    [PINPAD_MAX] = "PINPAD_MAX",
    [PINPAD_LVDS_DP0] = "PINPAD_LVDS_DP0",
    [PINPAD_LVDS_DN0] = "PINPAD_LVDS_DN0",
    [PINPAD_LVDS_DP1] = "PINPAD_LVDS_DP1",
    [PINPAD_LVDS_DN1] = "PINPAD_LVDS_DN1",
    [PINPAD_LVDS_DP2] = "PINPAD_LVDS_DP2",
    [PINPAD_LVDS_DN2] = "PINPAD_LVDS_DN2",
    [PINPAD_LVDS_DP3] = "PINPAD_LVDS_DP3",
    [PINPAD_LVDS_DN3] = "PINPAD_LVDS_DN3",
    [PINPAD_LVDS_CP0] = "PINPAD_LVDS_CP0",
    [PINPAD_LVDS_CN0] = "PINPAD_LVDS_CN0",
    [PINPAD_LVDS_RESERVED1] = "PINPAD_LVDS_RESERVED1",
    [PINPAD_LVDS_RESERVED2] = "PINPAD_LVDS_RESERVED2",
    [PINPAD_LVDS_RESERVED3] = "PINPAD_LVDS_RESERVED3",
    [PINPAD_LVDS_RESERVED4] = "PINPAD_LVDS_RESERVED4",
    [PINPAD_LVDS_RESERVED5] = "PINPAD_LVDS_RESERVED5",
    [PINPAD_LVDS_RESERVED6] = "PINPAD_LVDS_RESERVED6",
    [PINPAD_LVDS_DP4] = "PINPAD_LVDS_DP4",
    [PINPAD_LVDS_DN4] = "PINPAD_LVDS_DN4",
    [PINPAD_LVDS_DP5] = "PINPAD_LVDS_DP5",
    [PINPAD_LVDS_DN5] = "PINPAD_LVDS_DN5",
    [PINPAD_LVDS_DP6] = "PINPAD_LVDS_DP6",
    [PINPAD_LVDS_DN6] = "PINPAD_LVDS_DN6",
    [PINPAD_LVDS_DP7] = "PINPAD_LVDS_DP7",
    [PINPAD_LVDS_DN7] = "PINPAD_LVDS_DN7",
    [PINPAD_LVDS_CP1] = "PINPAD_LVDS_CP1",
    [PINPAD_LVDS_CN1] = "PINPAD_LVDS_CN1",
    [PINPAD_LVDS_RESERVED7] = "PINPAD_LVDS_RESERVED7",
    [PINPAD_LVDS_RESERVED8] = "PINPAD_LVDS_RESERVED8",
    [PINPAD_LVDS_RESERVED9] = "PINPAD_LVDS_RESERVED9",
    [PINPAD_LVDS_RESERVED10] = "PINPAD_LVDS_RESERVED10",
    [PINPAD_LVDS_RESERVED11] = "PINPAD_LVDS_RESERVED11",
    [PINPAD_LVDS_RESERVED12] = "PINPAD_LVDS_RESERVED12",
    [PINPAD_INVALID] = "PINPAD_INVALID",
};

static void print_usage(const char *prog)
{
	printf("Usage: %s [-iodeap]\n", prog);
	puts("  -o --output    output file\n"
	     "  -u --upgrade   hcfota for upgrade\n"
	     "  -d --dtb       DTB binary\n"
	     "  -e --erasenor  erase entire nor chip\n"
	     "  -E --erasenor1  erase entire nor chip1\n"
	     "  -a --erasespinand erase entire spi nand chip\n"
	     "  -A --erasespinand1 erase entire spi nand chip1\n"
	     "  -b --eraseparallelnand erase entire parallel nand\n"
	     "  -r --raminit   ram init file\n"
	     "  -p --updater   updater file\n"
	     "  -s --skip      skip partition name\n"
	     "  -v --version   firmware version\n"
	     "  -P --product   product name\n"
	     "  -h --help      print this help\n");
}

static uint32_t get_filesize(const char *file)
{
	struct stat sb;

	if (!file)
		return 0;

	if (stat(file, &sb) == -1) {
		die("ERROR : can not open file %s\r\n", file);
		return 0;
	}
	return (uint32_t)sb.st_size;
}

struct parse_args {
	const char *wkdir;
	const char *dtb_path;
	const char *output;
	int for_upgrade;
	int erase_nor_chip;
	int erase_spinand_chip;
	int erase_spinand1_chip;
	int erase_pnand_chip;
	int version_check;
	const char *ddrinit;
	const char *updater;
	const char *skip_mtdname[100];
	int nb_skip_mtdname;
	uint32_t version;
	const char *product;
	const char *part_label_persistentmem;
	int erase_nor1_chip;
};

static int parse_input_args(struct parse_args *pa, int argc, char *argv[])
{
	while (1) {
		static const struct option lopts[] = {
			{ "output",    1, 0, 'o' },
			{ "upgrade",   0, 0, 'u' },
			{ "dtb",       1, 0, 'd' },
			{ "erasenor",  0, 0, 'e' },
			{ "erasenor1", 0, 0, 'E' },
			{ "erasespinand", 0, 0, 'a' },
			{ "erasespinand1", 0, 0, 'A' },
			{ "eraseparallelnand", 0, 0, 'b' },
			{ "versioncheck", 1, 0, 'c' },
			{ "ram",       1, 0, 'r' },
			{ "updater",   1, 0, 'p' },
			{ "skip",      1, 0, 's' },
			{ "version",   1, 0, 'v' },
			{ "product",   1, 0, 'P' },
			{ "wkdir",     1, 0, 'w' },
			{ NULL, 0, 0, 0 },
		};
		int c;

		c = getopt_long(argc, argv, "o:d:eEaAbuhr:p:s:v:P:w:", lopts, NULL);

		if (c == -1)
			break;

		switch (c) {
		case 'd':
			pa->dtb_path = optarg;
			break;
		case 'o':
			pa->output = optarg;
			break;
		case 'u':
			pa->for_upgrade = 1;
			break;
		case 'e':
			pa->erase_nor_chip = 1;
			break;
		case 'E':
			pa->erase_nor1_chip = 1;
			break;
		case 'a':
			pa->erase_spinand_chip = 1;
			break;
		case 'A':
			pa->erase_spinand1_chip = 1;
			break;
		case 'b':
			pa->erase_pnand_chip = 1;
			break;
		case 'c':
			pa->version_check = !!atoi(optarg);
			break;
		case 'r':
			pa->ddrinit = optarg;
			break;
		case 'p':
			pa->updater = optarg;
			break;
		case 's':
			pa->skip_mtdname[pa->nb_skip_mtdname] = optarg;
			printf("%s\r\n", pa->skip_mtdname[pa->nb_skip_mtdname]);
			pa->nb_skip_mtdname++;
			break;
		case 'v':
			pa->version = strtoul(optarg, NULL, 0);
			break;
		case 'P':
			pa->product = optarg;
			break;
		case 'w':
			pa->wkdir = optarg;
			break;
		case 'h':
		default:
			print_usage(argv[0]);
			return -1;
		}
	}
	return 0;
}

static void setup_dtb(const char *dtb_path)
{
	size_t len;
	char *dtb;
	dtb = utilfdt_read(dtb_path, &len);
	if (!dtb)
		die("could not read: %s\n", dtb_path);

	fdt_setup(dtb);
}

static int find_persistentmem(struct parse_args *pa)
{
	int np;
	const char *mtdname = NULL;
	np = fdt_get_node_offset_by_path("/hcrtos/persistentmem");
	if (np < 0) {
		fprintf(stderr, "cannot find persistentmem in DTS\n");
		return -1;
	}

	if (fdt_get_property_string_index(np, "mtdname", 0, &mtdname)) {
		fprintf(stderr, "cannot find mtdname property in /hcrtos/persistentmem in DTS\n");
		return -1;
	}
	pa->part_label_persistentmem = mtdname;
	return 0;
}

static void fixup_spinor_enable(struct hcfota_header *h)
{
	int np;
	np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash");
	if (np < 0) {
		h->spinor_en_cs0 = 0;
	} else {
		int np2 = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np2, "part-num", 0, &npart);

		const char *status = NULL;
		if ((!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) || (npart == 0)) {
			h->spinor_en_cs0 = 0;
		} else {
			h->spinor_en_cs0 = 1;
		}
		uint32_t reg = 0;
		if (fdt_get_property_u_32_index(np, "reg", 0, &reg) != 0)
			h->spinor_cs0_reg  = 0;
		else
			h->spinor_cs0_reg = reg;
	}
}

static void fixup_spinor_enable1(struct hcfota_header *h)
{
	int np;
	np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash1");
	if (np < 0) {
		h->spinor_en_cs1 = 0;
	} else {
		int np2 = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash1/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np2, "part-num", 0, &npart);

		const char *status = NULL;
		if ((!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) || (npart == 0)) {
			h->spinor_en_cs1 = 0;
		} else {
			h->spinor_en_cs1 = 1;
		}
		uint32_t reg = 1;
		if (fdt_get_property_u_32_index(np, "reg", 0, &reg) != 0)
			h->spinor_cs1_reg  = 1;
		else
			h->spinor_cs1_reg = reg;
	}
}

static void fixup_spinand_enable(struct hcfota_header *h)
{
	int np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash");
	if (np < 0) {
		h->spinand_en_cs0 = 0;
	} else {
		int np2 = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np2, "part-num", 0, &npart);

		const char *status = NULL;
		if ((!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) || (npart == 0)) {
			h->spinand_en_cs0 = 0;
		} else {
			h->spinand_en_cs0 = 1;
		}
		uint32_t reg = 0;
		if (fdt_get_property_u_32_index(np, "reg", 0, &reg) != 0)
			h->spinand_cs0_reg = 0;
		else
			h->spinand_cs0_reg = reg;
	}
}

static void fixup_spinand_enable1(struct hcfota_header *h)
{
	int np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash1");
	if (np < 0) {
		h->spinand_en_cs1 = 0;
	} else {
		int np2 = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash1/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np2, "part-num", 0, &npart);

		const char *status = NULL;
		if ((!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) || (npart == 0)) {
			h->spinand_en_cs1 = 0;
		} else {
			h->spinand_en_cs1 = 1;
		}
		uint32_t reg = 1;
		if (fdt_get_property_u_32_index(np, "reg", 0, &reg) != 0)
			h->spinand_cs1_reg = 1;
		else
			h->spinand_cs1_reg = reg;
	}
}

static void fixup_nand_enable(struct hcfota_header *h)
{
	int np = fdt_get_node_offset_by_path("/hcrtos/nand");
	if (np < 0) {
		h->pnand_en = 0;
	} else {
		int np2 = fdt_get_node_offset_by_path("/hcrtos/nand/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np2, "part-num", 0, &npart);

		const char *status = NULL;
		if ((!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) || (npart == 0)) {
			h->pnand_en = 0;
		} else {
			h->pnand_en = 1;
		}
	}
}

static void fixup_sdmmc_enable(struct hcfota_header *h)
{
	int np = fdt_get_node_offset_by_path("/hcrtos/mmc");
	if (np < 0) {
		h->emmc_v20_left_en = 0;
		h->emmc_v20_top_en = 0;
		h->emmc_v30_en = 0;
		return;
	}

	const char *status = NULL;
	if (!fdt_get_property_string_index(np, "status", 0, &status) &&
	    !strcmp(status, "disabled")) {
		h->emmc_v20_left_en = 0;
		h->emmc_v20_top_en = 0;
		h->emmc_v30_en = 0;
		return;
	}

	uint32_t pinpad = 0;
	uint32_t pinmux = 0;
	if (fdt_get_property_u_32_index(np, "pinmux-active", 0, &pinpad) != 0)
		pinpad = 0;
	if (fdt_get_property_u_32_index(np, "pinmux-active", 1, &pinmux) != 0)
		pinpad = 0;

	if (pinpad >= 96 && pinpad <= 101) {
		/* Top */
		if (pinmux == 4) {
			h->emmc_v20_left_en = 0;
			h->emmc_v20_top_en = 1;
			h->emmc_v30_en = 0;
		} else {
			h->emmc_v20_left_en = 0;
			h->emmc_v20_top_en = 0;
			h->emmc_v30_en = 1;
		}
	} else {
		/* Left */
		h->emmc_v20_left_en = 1;
		h->emmc_v20_top_en = 0;
		h->emmc_v30_en = 0;
	}
}

static void find_spinor0_cs_gpio(struct hcfota_header *h)
{
	int np;
	np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash");
	if (np < 0) {
		h->spinor_gpio_cs0 = PINPAD_INVALID;
	} else {
		if (fdt_get_property_u_32_index(np, "cs-gpio", 0, (u32 *)&h->spinor_gpio_cs0)) {
			h->spinor_gpio_cs0 = PINPAD_INVALID;
		}
	}
}

static void find_spinor1_cs_gpio(struct hcfota_header *h)
{
	int np;
	np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash1");
	if (np < 0) {
		h->spinor_gpio_cs1 = PINPAD_INVALID;
	} else {
		if (fdt_get_property_u_32_index(np, "cs-gpio", 0, (u32 *)&h->spinor_gpio_cs1)) {
			h->spinor_gpio_cs1 = PINPAD_INVALID;
		}
	}
}

static void find_spinand0_cs_gpio(struct hcfota_header *h)
{
	int np;
	np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash");
	if (np < 0) {
		h->spinand_gpio_cs0 = PINPAD_INVALID;
	} else {
		if (fdt_get_property_u_32_index(np, "cs-gpio", 0, (u32 *)&h->spinand_gpio_cs0)) {
			h->spinand_gpio_cs0 = PINPAD_INVALID;
		}
	}
}

static void find_spinand1_cs_gpio(struct hcfota_header *h)
{
	int np;
	np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash1");
	if (np < 0) {
		h->spinand_gpio_cs1 = PINPAD_INVALID;
	} else {
		if (fdt_get_property_u_32_index(np, "cs-gpio", 0, (u32 *)&h->spinand_gpio_cs1)) {
			h->spinand_gpio_cs1 = PINPAD_INVALID;
		}
	}
}

static const char *get_file_path(struct parse_args *pa, const char *filename)
{
	static char filepath[4096];
	if (!filename)
		return NULL;
	if (!strcasecmp(filename, "null"))
		return NULL;
	memset(filepath, 0, sizeof(filepath));
	if (pa->wkdir) {
		if (strrchr(pa->wkdir, '\\'))
			sprintf(filepath, "%s\\%s", pa->wkdir, filename);
		else
			sprintf(filepath, "%s/%s", pa->wkdir, filename);
		return filepath;
	}

	sprintf(filepath, "%s", pa->dtb_path);
	char *tmp = strrchr(filepath, '/');
	if (tmp == NULL)
		tmp = strrchr(filepath, '\\');
	if (tmp == NULL) {
		memset(filepath, 0, sizeof(filepath));
		sprintf(filepath, "%s", filename);
	} else {
		if (strrchr(filepath, '\\'))
			sprintf(tmp, "\\%s", filename);
		else
			sprintf(tmp, "/%s", filename);
	}
	return filepath;
}

static const char *get_output_path(struct parse_args *pa, const char **path2nd)
{
	static char str[4096];
	static char str2[4096];
	const char *output = pa->output;
	const char *product = pa->product;
	uint32_t version = pa->version;
	const char *pstr2 = NULL;
	int for_upgrade = pa->for_upgrade;

	memset(str, 0, sizeof(str));
	memset(str2, 0, sizeof(str2));
	if (output) {
		sprintf(str, "%s", output);
		sprintf(str2, "%s", output);
		pstr2 = &str2[0];
		char *tmp = strrchr(str2, '.');
		if (for_upgrade)
			sprintf(strrchr(str, '.'), "%s", ".ota.bin");

		if (version & 0xff000000) {
			if (for_upgrade)
				sprintf(tmp, "_%s_%u.ota.bin", product, version);
			else
				sprintf(tmp, "_%s_%u.bin", product, version);
		} else {
			if (for_upgrade)
				sprintf(tmp, "_%s_v%d.%d.%d.ota.bin", product, version >> 16, (version >> 8) & 0xff, version & 0xff);
			else
				sprintf(tmp, "_%s_v%d.%d.%d.bin", product, version >> 16, (version >> 8) & 0xff, version & 0xff);
		}
	} else {
		sprintf(str, "%s", pa->dtb_path);
		char *tmp = strrchr(str, '/');
		if (tmp == NULL) {
			memset(str, 0, sizeof(str));
			if (version & 0xff000000) {
				if (for_upgrade)
					sprintf(str, "HCFOTA_%s_%u.ota.bin", product, version);
				else
					sprintf(str, "HCFOTA_%s_%u.bin", product, version);
			} else {
				if (for_upgrade)
					sprintf(str, "HCFOTA_%s_v%d.%d.%d.ota.bin", product, version >> 16, (version >> 8) & 0xff, version & 0xff);
				else
					sprintf(str, "HCFOTA_%s_v%d.%d.%d.bin", product, version >> 16, (version >> 8) & 0xff, version & 0xff);
			}
		} else {
			if (version & 0xff000000) {
				if (for_upgrade)
					sprintf(tmp, "/HCFOTA_%s_%u.ota.bin", product, version);
				else
					sprintf(tmp, "/HCFOTA_%s_%u.bin", product, version);
			} else {
				if (for_upgrade)
					sprintf(tmp, "/HCFOTA_%s_v%d.%d.%d.ota.bin", product, version >> 16, (version >> 8) & 0xff, version & 0xff);
				else
					sprintf(tmp, "/HCFOTA_%s_v%d.%d.%d.bin", product, version >> 16, (version >> 8) & 0xff, version & 0xff);
			}
		}
	}
	*path2nd = pstr2;
	return str;
}

static void print_entry_info(union hcfota_entry *e, struct hcfota_entry_info *i)
{
	printf("insert entry (%d)  :\r\n", e->upgrade.index);
	printf("\tdevice type      : %s\r\n", map_device_type[e->upgrade.dev_type]);
	printf("\tentry type       : %s\r\n", map_entry_type[e->upgrade.entry_type]);
	printf("\tpartname         : %s\r\n", i->names[e->upgrade.index]);
	printf("\tupgrade enable   : %s\r\n", e->upgrade.upgrade_enable ? "TRUE" : "FALSE");
	printf("\tfilesize         : %d(0x%x)\r\n", e->upgrade.length, e->upgrade.length);
	printf("\tpartition offset : %d(0x%x)\r\n", e->upgrade.offset_in_dev, e->upgrade.offset_in_dev);
	if (e->upgrade.erase_length == (unsigned int)INT_MAX)
	printf("\tpartition size   : (more than INT_MAX)\r\n");
	else
	printf("\tpartition size   : %d(0x%x)\r\n", e->upgrade.erase_length, e->upgrade.erase_length);
}

static void print_args(int argc, char *argv[])
{
	for (int i = 0; i < argc; i++)
		printf("%s ", argv[i]);
	printf("\r\n");
}

int main(int argc, char *argv[])
{
	struct hcfota_header h = { 0 };
	struct hcfota_payload_header ph = { 0 };
	union hcfota_entry e = { 0 };
	union hcfota_entry e_persistentmem = { 0 };
	struct hcfota_entry_info entry_info = { 0 };
	struct parse_args pa = { 0 };
	uint32_t entry_number = 0;
	uint32_t offset_in_payload = 0;
	void *payload = NULL;
	const char *filename_persistentmem = NULL;
	const char *partname_persistentmem = NULL;

	print_args(argc, argv);

	if (parse_input_args(&pa, argc, argv) < 0)
		return -1;

	if (!pa.dtb_path) {
		print_usage(argv[0]);
		return EXIT_FAILURE;
	}

	setup_dtb(pa.dtb_path);
	if (find_persistentmem(&pa) < 0) {
		printf("Can not find persistentmem partition\r\n");
		return EXIT_FAILURE;
	}

	h.spinor_cs0_reg  = 0;
	h.spinor_cs1_reg  = 1;
	h.spinand_cs0_reg  = 0;
	h.spinand_cs1_reg  = 1;
	fixup_spinor_enable(&h);
	fixup_spinor_enable1(&h);
	fixup_spinand_enable(&h);
	fixup_spinand_enable1(&h);
	fixup_nand_enable(&h);
	fixup_sdmmc_enable(&h);
	find_spinor0_cs_gpio(&h);
	find_spinor1_cs_gpio(&h);
	find_spinand0_cs_gpio(&h);
	find_spinand1_cs_gpio(&h);

	const char *output_path2 = NULL;
	const char *output_path = get_output_path(&pa, &output_path2);
	printf("Generate %s\r\n", output_path);
	if (output_path2)
		printf("Generate %s\r\n", output_path2);

	if (pa.ddrinit != NULL && get_filesize(pa.ddrinit) != -1) {
		memset(&e, 0, sizeof(e));
		e.upgrade.length = get_filesize(pa.ddrinit);
		e.upgrade.index = entry_number;
		e.upgrade.dev_index = -1;
		e.upgrade.dev_type = IH_DEVT_NONE;
		e.upgrade.upgrade_enable = 0;
		e.upgrade.offset_in_payload = offset_in_payload;
		e.upgrade.erase_length = 0;
		e.upgrade.entry_type = IH_ENTTRY_DDRINFO;
		e.upgrade.offset_in_dev = -1;
		if (e.upgrade.length > 0) {
			payload = realloc(payload, offset_in_payload + e.upgrade.length);
			FILE *fp = fopen(pa.ddrinit, "rb");
			fseek(fp, 0, SEEK_SET);
			int ret = fread(payload + offset_in_payload, 1, e.upgrade.length, fp);
			if (ret != e.upgrade.length)
				printf("Error read %s!\n", pa.ddrinit);
			fclose(fp);
		}

		snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "ddrinfo");
		ph.entry[entry_number] = e;
		print_entry_info(&e, &entry_info);
		offset_in_payload += e.upgrade.length;
		entry_number++;
	}

	if (pa.updater != NULL && get_filesize(pa.updater) != -1) {
		memset(&e, 0, sizeof(e));
		e.upgrade.length = get_filesize(pa.updater);
		e.upgrade.index = entry_number;
		e.upgrade.dev_index = -1;
		e.upgrade.dev_type = IH_DEVT_NONE;
		e.upgrade.upgrade_enable = 0;
		e.upgrade.offset_in_payload = offset_in_payload;
		e.upgrade.erase_length = 0;
		e.upgrade.entry_type = IH_ENTTRY_UPDATER;
		e.upgrade.offset_in_dev = -1;
		if (e.upgrade.length > 0) {
			payload = realloc(payload, offset_in_payload + e.upgrade.length);
			FILE *fp = fopen(pa.updater, "rb");
			fseek(fp, 0, SEEK_SET);
			int ret = fread(payload + offset_in_payload, 1, e.upgrade.length, fp);
			if (ret != e.upgrade.length)
				printf("Error read %s!\n", pa.updater);
			fclose(fp);
		}

		snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "updater");
		ph.entry[entry_number] = e;
		print_entry_info(&e, &entry_info);
		offset_in_payload += e.upgrade.length;
		entry_number++;
	}

	do {
		int np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash");
		if (np < 0)
			break;

		const char *status = NULL;
		if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) {
			break;
		}

		np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np, "part-num", 0, &npart);

		for (unsigned i = 1; i <= npart; i++) {
			u32 offset = 0;
			u32 size = 0;
			u32 part_upgrade = 1;
			char strbuf[512];
			const char *filename = NULL;
			const char *filepath = NULL;
			const char *partname = NULL;
			uint32_t filesize = 0;

			memset(strbuf, 0, sizeof(strbuf));
			snprintf(strbuf, sizeof(strbuf), "part%d-reg", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &offset);
			fdt_get_property_u_32_index(np, strbuf, 1, &size);
			snprintf(strbuf, sizeof(strbuf), "part%d-label", i);
			if (fdt_get_property_string_index(np, strbuf, 0, &partname))
				continue;
			snprintf(strbuf, sizeof(strbuf), "part%d-filename", i);
			fdt_get_property_string_index(np, strbuf, 0, &filename);
			snprintf(strbuf, sizeof(strbuf), "part%d-upgrade", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &part_upgrade);

			if (!part_upgrade)
				continue;

			filepath = get_file_path(&pa, filename);
			filesize = get_filesize(filepath);
			if (filesize > size && size != 0) {
				printf("Error: The size of %s is %d(0x%x), which is bigger than partition size %d(0x%x)!\n", filename, filesize, filesize, size, size);
				printf("Error: Please increase the partitions size or make the file %s smaller!\n", filename);
				exit(1);
			}

			int skip = 0;
			for (int j = 0; j < pa.nb_skip_mtdname; j++) {
				if (!pa.skip_mtdname[j])
					continue;
				if (!strncmp(partname, pa.skip_mtdname[j], max(strlen(partname), strlen(pa.skip_mtdname[j])))) {
					skip = 1;
					break;
				}
			}
			if (skip) {
				printf("skipping %s\r\n", partname);
				continue;
			}

			if (partname && !strncmp(partname, pa.part_label_persistentmem, max(strlen(partname), strlen(pa.part_label_persistentmem)))) {
				h.ignore_version_update = 1;
				filename_persistentmem = filename;
				partname_persistentmem = partname;
				memset(&e_persistentmem, 0, sizeof(e_persistentmem));
				e_persistentmem.upgrade.dev_index = -1;
				e_persistentmem.upgrade.dev_type = IH_DEVT_SPINOR;
				e_persistentmem.upgrade.upgrade_enable = 1;
				e_persistentmem.upgrade.erase_length = size;
				e_persistentmem.upgrade.entry_type = IH_ENTTRY_NORMAL;
				e_persistentmem.upgrade.offset_in_dev = offset;
				/* to be appended at the last entry */
				continue;
			}

			memset(&e, 0, sizeof(e));
			e.upgrade.length = filesize;
			e.upgrade.index = entry_number;
			e.upgrade.dev_index = -1;
			e.upgrade.dev_type = IH_DEVT_SPINOR;
			e.upgrade.upgrade_enable = 1;
			e.upgrade.offset_in_payload = offset_in_payload;
			e.upgrade.erase_length = size;
			e.upgrade.entry_type = IH_ENTTRY_NORMAL;
			e.upgrade.offset_in_dev = offset;
			if (filesize > 0) {
				payload = realloc(payload, offset_in_payload + filesize);
				FILE *fp = fopen(filepath, "rb");
				fseek(fp, 0, SEEK_SET);
				int ret = fread(payload + offset_in_payload, 1, filesize, fp);
				if (ret != filesize)
					die("Error read %s!\n", filepath);
				fclose(fp);
			}

			snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
			ph.entry[entry_number] = e;
			print_entry_info(&e, &entry_info);
			offset_in_payload += filesize;
			entry_number++;
		}
	} while (0);

	do {
		int np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash1");
		if (np < 0)
			break;

		const char *status = NULL;
		if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) {
			break;
		}

		np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nor_flash1/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np, "part-num", 0, &npart);

		for (unsigned i = 1; i <= npart; i++) {
			u32 offset = 0;
			u32 size = 0;
			u32 part_upgrade = 1;
			char strbuf[512];
			const char *filename = NULL;
			const char *filepath = NULL;
			const char *partname = NULL;
			uint32_t filesize = 0;

			memset(strbuf, 0, sizeof(strbuf));
			snprintf(strbuf, sizeof(strbuf), "part%d-reg", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &offset);
			fdt_get_property_u_32_index(np, strbuf, 1, &size);
			snprintf(strbuf, sizeof(strbuf), "part%d-label", i);
			if (fdt_get_property_string_index(np, strbuf, 0, &partname))
				continue;
			snprintf(strbuf, sizeof(strbuf), "part%d-filename", i);
			fdt_get_property_string_index(np, strbuf, 0, &filename);
			snprintf(strbuf, sizeof(strbuf), "part%d-upgrade", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &part_upgrade);

			if (!part_upgrade)
				continue;

			filepath = get_file_path(&pa, filename);
			filesize = get_filesize(filepath);
			if (filesize > size && size != 0) {
				printf("Error: The size of %s is %d(0x%x), which is bigger than partition size %d(0x%x)!\n", filename, filesize, filesize, size, size);
				printf("Error: Please increase the partitions size or make the file %s smaller!\n", filename);
				exit(1);
			}

			int skip = 0;
			for (int j = 0; j < pa.nb_skip_mtdname; j++) {
				if (!pa.skip_mtdname[j])
					continue;
				if (!strncmp(partname, pa.skip_mtdname[j], max(strlen(partname), strlen(pa.skip_mtdname[j])))) {
					skip = 1;
					break;
				}
			}
			if (skip) {
				printf("skipping %s\r\n", partname);
				continue;
			}

			if (partname && !strncmp(partname, pa.part_label_persistentmem, max(strlen(partname), strlen(pa.part_label_persistentmem)))) {
				h.ignore_version_update = 1;
				filename_persistentmem = filename;
				partname_persistentmem = partname;
				memset(&e_persistentmem, 0, sizeof(e_persistentmem));
				e_persistentmem.upgrade.dev_index = -1;
				e_persistentmem.upgrade.dev_type = IH_DEVT_SPINOR1;
				e_persistentmem.upgrade.upgrade_enable = 1;
				e_persistentmem.upgrade.erase_length = size;
				e_persistentmem.upgrade.entry_type = IH_ENTTRY_NORMAL;
				e_persistentmem.upgrade.offset_in_dev = offset;
				/* to be appended at the last entry */
				continue;
			}

			memset(&e, 0, sizeof(e));
			e.upgrade.length = filesize;
			e.upgrade.index = entry_number;
			e.upgrade.dev_index = -1;
			e.upgrade.dev_type = IH_DEVT_SPINOR1;
			e.upgrade.upgrade_enable = 1;
			e.upgrade.offset_in_payload = offset_in_payload;
			e.upgrade.erase_length = size;
			e.upgrade.entry_type = IH_ENTTRY_NORMAL;
			e.upgrade.offset_in_dev = offset;
			if (filesize > 0) {
				payload = realloc(payload, offset_in_payload + filesize);
				FILE *fp = fopen(filepath, "rb");
				fseek(fp, 0, SEEK_SET);
				int ret = fread(payload + offset_in_payload, 1, filesize, fp);
				if (ret != filesize)
					die("Error read %s!\n", filepath);
				fclose(fp);
			}

			snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
			ph.entry[entry_number] = e;
			print_entry_info(&e, &entry_info);
			offset_in_payload += filesize;
			entry_number++;
		}
	} while (0);

	do {
		int np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash");
		if (np < 0)
			break;

		const char *status = NULL;
		if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) {
			break;
		}

		np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np, "part-num", 0, &npart);

		for (unsigned i = 1; i <= npart; i++) {
			u32 offset = 0;
			u32 size = 0;
			u32 part_upgrade = 1;
			char strbuf[512];
			const char *filename = NULL;
			const char *filepath = NULL;
			const char *partname = NULL;
			uint32_t filesize = 0;

			memset(strbuf, 0, sizeof(strbuf));
			snprintf(strbuf, sizeof(strbuf), "part%d-reg", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &offset);
			fdt_get_property_u_32_index(np, strbuf, 1, &size);
			snprintf(strbuf, sizeof(strbuf), "part%d-label", i);
			if (fdt_get_property_string_index(np, strbuf, 0, &partname))
				continue;
			snprintf(strbuf, sizeof(strbuf), "part%d-filename", i);
			fdt_get_property_string_index(np, strbuf, 0, &filename);
			snprintf(strbuf, sizeof(strbuf), "part%d-upgrade", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &part_upgrade);

			if (!part_upgrade)
				continue;

			filepath = get_file_path(&pa, filename);
			filesize = get_filesize(filepath);
			if (filesize > size && size != 0) {
				printf("Error: The size of %s is %d(0x%x), which is bigger than partition size %d(0x%x)!\n", filename, filesize, filesize, size, size);
				printf("Error: Please increase the partitions size or make the file %s smaller!\n", filename);
				exit(1);
			}

			int skip = 0;
			for (int j = 0; j < pa.nb_skip_mtdname; j++) {
				if (!pa.skip_mtdname[j])
					continue;
				if (!strncmp(partname, pa.skip_mtdname[j], max(strlen(partname), strlen(pa.skip_mtdname[j])))) {
					skip = 1;
					break;
				}
			}
			if (skip) {
				printf("skipping %s\r\n", partname);
				continue;
			}

			if (partname && !strncmp(partname, pa.part_label_persistentmem, max(strlen(partname), strlen(pa.part_label_persistentmem)))) {
				h.ignore_version_update = 1;
				filename_persistentmem = filename;
				partname_persistentmem = partname;
				memset(&e_persistentmem, 0, sizeof(e_persistentmem));
				e_persistentmem.upgrade.dev_index = -1;
				e_persistentmem.upgrade.dev_type = IH_DEVT_SPINAND;
				e_persistentmem.upgrade.upgrade_enable = 1;
				e_persistentmem.upgrade.erase_length = size;
				e_persistentmem.upgrade.entry_type = IH_ENTTRY_NORMAL;
				e_persistentmem.upgrade.offset_in_dev = offset;
				/* to be appended at the last entry */
				continue;
			}

			memset(&e, 0, sizeof(e));
			e.upgrade.length = filesize;
			e.upgrade.index = entry_number;
			e.upgrade.dev_index = -1;
			e.upgrade.dev_type = IH_DEVT_SPINAND;
			e.upgrade.upgrade_enable = 1;
			e.upgrade.offset_in_payload = offset_in_payload;
			e.upgrade.erase_length = size;
			e.upgrade.entry_type = IH_ENTTRY_NORMAL;
			e.upgrade.offset_in_dev = offset;
			if (filesize > 0) {
				payload = realloc(payload, offset_in_payload + filesize);
				FILE *fp = fopen(filepath, "rb");
				fseek(fp, 0, SEEK_SET);
				int ret = fread(payload + offset_in_payload, 1, filesize, fp);
				if (ret != filesize)
					die("Error read %s!\n", filepath);
				fclose(fp);
			}

			snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
			ph.entry[entry_number] = e;
			print_entry_info(&e, &entry_info);
			offset_in_payload += filesize;
			entry_number++;
		}
	} while (0);

	do {
		int np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash1");
		if (np < 0)
			break;

		const char *status = NULL;
		if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) {
			break;
		}

		np = fdt_get_node_offset_by_path("/hcrtos/sfspi/spi_nand_flash1/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np, "part-num", 0, &npart);

		for (unsigned i = 1; i <= npart; i++) {
			u32 offset = 0;
			u32 size = 0;
			u32 part_upgrade = 1;
			char strbuf[512];
			const char *filename = NULL;
			const char *filepath = NULL;
			const char *partname = NULL;
			uint32_t filesize = 0;

			memset(strbuf, 0, sizeof(strbuf));
			snprintf(strbuf, sizeof(strbuf), "part%d-reg", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &offset);
			fdt_get_property_u_32_index(np, strbuf, 1, &size);
			snprintf(strbuf, sizeof(strbuf), "part%d-label", i);
			if (fdt_get_property_string_index(np, strbuf, 0, &partname))
				continue;
			snprintf(strbuf, sizeof(strbuf), "part%d-filename", i);
			fdt_get_property_string_index(np, strbuf, 0, &filename);
			snprintf(strbuf, sizeof(strbuf), "part%d-upgrade", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &part_upgrade);

			if (!part_upgrade)
				continue;

			filepath = get_file_path(&pa, filename);
			filesize = get_filesize(filepath);
			if (filesize > size && size != 0) {
				printf("Error: The size of %s is %d(0x%x), which is bigger than partition size %d(0x%x)!\n", filename, filesize, filesize, size, size);
				printf("Error: Please increase the partitions size or make the file %s smaller!\n", filename);
				exit(1);
			}

			int skip = 0;
			for (int j = 0; j < pa.nb_skip_mtdname; j++) {
				if (!pa.skip_mtdname[j])
					continue;
				if (!strncmp(partname, pa.skip_mtdname[j], max(strlen(partname), strlen(pa.skip_mtdname[j])))) {
					skip = 1;
					break;
				}
			}
			if (skip) {
				printf("skipping %s\r\n", partname);
				continue;
			}

			if (partname && !strncmp(partname, pa.part_label_persistentmem, max(strlen(partname), strlen(pa.part_label_persistentmem)))) {
				h.ignore_version_update = 1;
				filename_persistentmem = filename;
				partname_persistentmem = partname;
				memset(&e_persistentmem, 0, sizeof(e_persistentmem));
				e_persistentmem.upgrade.dev_index = -1;
				e_persistentmem.upgrade.dev_type = IH_DEVT_SPINAND1;
				e_persistentmem.upgrade.upgrade_enable = 1;
				e_persistentmem.upgrade.erase_length = size;
				e_persistentmem.upgrade.entry_type = IH_ENTTRY_NORMAL;
				e_persistentmem.upgrade.offset_in_dev = offset;
				/* to be appended at the last entry */
				continue;
			}

			memset(&e, 0, sizeof(e));
			e.upgrade.length = filesize;
			e.upgrade.index = entry_number;
			e.upgrade.dev_index = -1;
			e.upgrade.dev_type = IH_DEVT_SPINAND1;
			e.upgrade.upgrade_enable = 1;
			e.upgrade.offset_in_payload = offset_in_payload;
			e.upgrade.erase_length = size;
			e.upgrade.entry_type = IH_ENTTRY_NORMAL;
			e.upgrade.offset_in_dev = offset;
			if (filesize > 0) {
				payload = realloc(payload, offset_in_payload + filesize);
				FILE *fp = fopen(filepath, "rb");
				fseek(fp, 0, SEEK_SET);
				int ret = fread(payload + offset_in_payload, 1, filesize, fp);
				if (ret != filesize)
					die("Error read %s!\n", filepath);
				fclose(fp);
			}

			snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
			ph.entry[entry_number] = e;
			print_entry_info(&e, &entry_info);
			offset_in_payload += filesize;
			entry_number++;
		}
	} while (0);

	do {
		int np = fdt_get_node_offset_by_path("/hcrtos/nand");
		if (np < 0)
			break;

		const char *status = NULL;
		if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		    !strcmp(status, "disabled")) {
			break;
		}

		np = fdt_get_node_offset_by_path("/hcrtos/nand/partitions");
		u32 npart = 0;
		fdt_get_property_u_32_index(np, "part-num", 0, &npart);

		for (unsigned i = 1; i <= npart; i++) {
			u32 offset = 0;
			u32 size = 0;
			u32 part_upgrade = 1;
			char strbuf[512];
			const char *filename = NULL;
			const char *filepath = NULL;
			const char *partname = NULL;
			uint32_t filesize = 0;

			memset(strbuf, 0, sizeof(strbuf));
			snprintf(strbuf, sizeof(strbuf), "part%d-reg", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &offset);
			fdt_get_property_u_32_index(np, strbuf, 1, &size);
			snprintf(strbuf, sizeof(strbuf), "part%d-label", i);
			if (fdt_get_property_string_index(np, strbuf, 0, &partname))
				continue;
			snprintf(strbuf, sizeof(strbuf), "part%d-filename", i);
			fdt_get_property_string_index(np, strbuf, 0, &filename);
			snprintf(strbuf, sizeof(strbuf), "part%d-upgrade", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &part_upgrade);

			if (!part_upgrade)
				continue;

			filepath = get_file_path(&pa, filename);
			filesize = get_filesize(filepath);
			if (filesize > size && size != 0) {
				printf("Error: The size of %s is %d(0x%x), which is bigger than partition size %d(0x%x)!\n", filename, filesize, filesize, size, size);
				printf("Error: Please increase the partitions size or make the file %s smaller!\n", filename);
				exit(1);
			}

			int skip = 0;
			for (int j = 0; j < pa.nb_skip_mtdname; j++) {
				if (!pa.skip_mtdname[j])
					continue;
				if (!strncmp(partname, pa.skip_mtdname[j], max(strlen(partname), strlen(pa.skip_mtdname[j])))) {
					skip = 1;
					break;
				}
			}
			if (skip) {
				printf("skipping %s\r\n", partname);
				continue;
			}

			if (partname && !strncmp(partname, pa.part_label_persistentmem, max(strlen(partname), strlen(pa.part_label_persistentmem)))) {
				h.ignore_version_update = 1;
				filename_persistentmem = filename;
				partname_persistentmem = partname;
				memset(&e_persistentmem, 0, sizeof(e_persistentmem));
				e_persistentmem.upgrade.dev_index = -1;
				e_persistentmem.upgrade.dev_type = IH_DEVT_PNAND;
				e_persistentmem.upgrade.upgrade_enable = 1;
				e_persistentmem.upgrade.erase_length = size;
				e_persistentmem.upgrade.entry_type = IH_ENTTRY_NORMAL;
				e_persistentmem.upgrade.offset_in_dev = offset;
				/* to be appended at the last entry */
				continue;
			}

			memset(&e, 0, sizeof(e));
			e.upgrade.length = filesize;
			e.upgrade.index = entry_number;
			e.upgrade.dev_index = -1;
			e.upgrade.dev_type = IH_DEVT_PNAND;
			e.upgrade.upgrade_enable = 1;
			e.upgrade.offset_in_payload = offset_in_payload;
			e.upgrade.erase_length = size;
			e.upgrade.entry_type = IH_ENTTRY_NORMAL;
			e.upgrade.offset_in_dev = offset;
			if (filesize > 0) {
				payload = realloc(payload, offset_in_payload + filesize);
				FILE *fp = fopen(filepath, "rb");
				fseek(fp, 0, SEEK_SET);
				int ret = fread(payload + offset_in_payload, 1, filesize, fp);
				if (ret != filesize)
					die("Error read %s!\n", filepath);
				fclose(fp);
			}

			snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
			ph.entry[entry_number] = e;
			print_entry_info(&e, &entry_info);
			offset_in_payload += filesize;
			entry_number++;
		}
	} while (0);

	do {
		int np = fdt_get_node_offset_by_path("/hcrtos/external_partitions");
		if (np < 0)
			break;

		char hgptbuf[4096] = { 0 };
  		struct hgpt_ptable_s *ptbl = (struct hgpt_ptable_s *)hgptbuf;
		ptbl->magic = HGPT_MAGIC;

		np = fdt_get_node_offset_by_path("/hcrtos/external_partitions/sd_mmc");
		unsigned long long totalsize = 0;
		const char *totalsizeStr = NULL;
		if (np >= 0) {
			fdt_get_property_string_index(np, "size", 0, &totalsizeStr);
			if (totalsizeStr) {
				char *s = (char *)totalsizeStr;
				totalsize = memparse(s, &s);
			}
		}

		np = fdt_get_node_offset_by_path("/hcrtos/external_partitions");

		char tmp[256];
		int mkgpt_argc = 0;
		char *mkgpt_argv[100] = { 0 };

		mkgpt_argv[mkgpt_argc++] = (char *)strdup("mkgpt");

		unsigned long long offset = 0;

		/* GPT partition */
		offset += 0x100000;
		mkgpt_argv[mkgpt_argc++] = (char *)strdup("-a");
		mkgpt_argv[mkgpt_argc++] = (char *)strdup("0x100000");

		u32 npart = 0;
		fdt_get_property_u_32_index(np, "part-num", 0, &npart);
		for (unsigned i = 1; i <= npart; i++) {
			u32 size = 0;
			u32 part_upgrade = 1;
			char strbuf[512];
			bool hide = 0;
			const char *offsetstr = NULL;
			const char *partname = NULL;
			const char *filename = NULL;
			const char *filepath = NULL;
			const char *strsize = NULL;
			u32 filesize = 0;

			memset(strbuf, 0, sizeof(strbuf));
			snprintf(strbuf, sizeof(strbuf), "part%d-size", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &size);
			snprintf(strbuf, sizeof(strbuf), "part%d-strsize", i);
			fdt_get_property_string_index(np, strbuf, 0, &strsize);
			snprintf(strbuf, sizeof(strbuf), "part%d-label", i);
			if (fdt_get_property_string_index(np, strbuf, 0, &partname))
				continue;
			snprintf(strbuf, sizeof(strbuf), "part%d-filename", i);
			fdt_get_property_string_index(np, strbuf, 0, &filename);
			snprintf(strbuf, sizeof(strbuf), "part%d-upgrade", i);
			fdt_get_property_u_32_index(np, strbuf, 0, &part_upgrade);
			snprintf(strbuf, sizeof(strbuf), "part%d-hide", i);
			hide = fdt_property_read_bool(np, strbuf);
			snprintf(strbuf, sizeof(strbuf), "part%d-offset", i);
			fdt_get_property_string_index(np, strbuf, 0, &offsetstr);

			if (offsetstr) {
				char *s = (char *)offsetstr;
				offset = memparse(s, &s);
			}

			unsigned long long llsize = size;
			if (llsize == 0) {
				if (strsize) {
					char *s = (char *)strsize;
					llsize = memparse(s, &s);
				}
			}
			if (llsize == 0) {
				if (totalsize == 0) {
					die("No total size for the sdmmc, can not accept partition size 0 for %s\r\n", partname);
					exit(1);
				}
				llsize = totalsize - offset - 0x100000; /* remain 1MB at the last for the backup GPT */
			}
			if (llsize > INT_MAX)
				size = INT_MAX;

			if (hide) {
				struct hgpt_header_s hgpt = { 0 };
				hgpt.offset = (uint32_t)offset;
				hgpt.size = (uint32_t)llsize;
				strncat(hgpt.name, partname, sizeof(hgpt.name) - 1);
				ptbl->gpt_header[ptbl->num_partition_entries++] = hgpt;
			} else {
				sprintf(tmp, "%llu@%llu{%s}", llsize, offset, partname);
				mkgpt_argv[mkgpt_argc++] = (char *)strdup("-p");
				mkgpt_argv[mkgpt_argc++] = (char *)strdup(tmp);
			}

			if (!part_upgrade) {
				offset += llsize;
				continue;
			}

			filepath = get_file_path(&pa, filename);
			filesize = get_filesize(filepath);
			if (filesize > llsize) {
				printf("Error: The size of %s is %d(0x%x), which is bigger than partition size %lld(0x%llx)!\n", filename, filesize, filesize, llsize, llsize);
				printf("Error: Please increase the partitions size or make the file %s smaller!\n", filename);
				exit(1);
			}

			int skip = 0;
			for (int j = 0; j < pa.nb_skip_mtdname; j++) {
				if (!pa.skip_mtdname[j])
					continue;
				if (!strncmp(partname, pa.skip_mtdname[j], max(strlen(partname), strlen(pa.skip_mtdname[j])))) {
					skip = 1;
					break;
				}
			}
			if (skip) {
				printf("skipping %s\r\n", partname);
				continue;
			}

			if (partname && !strncmp(partname, pa.part_label_persistentmem, max(strlen(partname), strlen(pa.part_label_persistentmem)))) {
				h.ignore_version_update = 1;
				filename_persistentmem = filename;
				partname_persistentmem = partname;
				memset(&e_persistentmem, 0, sizeof(e_persistentmem));
				e_persistentmem.upgrade.dev_index = -1;
				e_persistentmem.upgrade.dev_type = IH_DEVT_EMMC;
				e_persistentmem.upgrade.upgrade_enable = 1;
				e_persistentmem.upgrade.erase_length = size;
				e_persistentmem.upgrade.entry_type = IH_ENTTRY_NORMAL;
				e_persistentmem.upgrade.offset_in_dev = offset;
				/* to be appended at the last entry */
				offset += llsize;
				continue;
			}

			memset(&e, 0, sizeof(e));
			e.upgrade.length = filesize;
			e.upgrade.index = entry_number;
			e.upgrade.dev_index = -1;
			e.upgrade.dev_type = IH_DEVT_EMMC;
			e.upgrade.upgrade_enable = (filesize == 0) ? 0 : 1;
			e.upgrade.offset_in_payload = offset_in_payload;
			e.upgrade.erase_length = size;
			e.upgrade.entry_type = IH_ENTTRY_NORMAL;
			e.upgrade.offset_in_dev = offset;
			if (filesize > 0) {
				payload = realloc(payload, offset_in_payload + filesize);
				FILE *fp = fopen(filepath, "rb");
				fseek(fp, 0, SEEK_SET);
				int ret = fread(payload + offset_in_payload, 1, filesize, fp);
				if (ret != filesize)
					die("Error read %s!\n", filepath);
				fclose(fp);
			}

			snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
			ph.entry[entry_number] = e;
			print_entry_info(&e, &entry_info);
			offset_in_payload += filesize;
			offset += llsize;
			entry_number++;
		}

		if (totalsize == 0)
			totalsize = offset;

		/* GPT */
		const char *partname = "GPT";
		const char *filename = "SDMMC.gpt";
		const char *filepath = get_file_path(&pa, filename);
		sprintf(tmp, "%s", filepath);
		mkgpt_argv[mkgpt_argc++] = (char *)strdup("-d");
		mkgpt_argv[mkgpt_argc++] = (char *)strdup(tmp);
		if (totalsizeStr)
			sprintf(tmp, "%s", totalsizeStr);
		else
			sprintf(tmp, "%llu", totalsize);
		mkgpt_argv[mkgpt_argc++] = (char *)strdup("-s");
		mkgpt_argv[mkgpt_argc++] = (char *)strdup(tmp);
		print_args(mkgpt_argc, mkgpt_argv);
		mkgpt(mkgpt_argc, mkgpt_argv);

		uint32_t filesize = get_filesize(filepath);
		memset(&e, 0, sizeof(e));
		e.upgrade.length = filesize;
		e.upgrade.index = entry_number;
		e.upgrade.dev_index = -1;
		e.upgrade.dev_type = IH_DEVT_EMMC;
		e.upgrade.upgrade_enable = 1;
		e.upgrade.offset_in_payload = offset_in_payload;
		e.upgrade.erase_length = 0x100000 - 4096;
		e.upgrade.entry_type = IH_ENTTRY_NORMAL;
		e.upgrade.offset_in_dev = 0;
		if (filesize > 0) {
			payload = realloc(payload, offset_in_payload + filesize);
			FILE *fp = fopen(filepath, "rb");
			fseek(fp, 0, SEEK_SET);
			int ret = fread(payload + offset_in_payload, 1, filesize, fp);
			if (ret != filesize)
				die("Error read %s!\n", filepath);
			fclose(fp);
		}
		snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname);
		ph.entry[entry_number] = e;
		print_entry_info(&e, &entry_info);
		offset_in_payload += filesize;
		entry_number++;

		/* HGPT for the hidden partitions */
		filesize = sizeof(*ptbl) + ptbl->num_partition_entries * sizeof(ptbl->gpt_header[0]);
		filesize = ((filesize + 511) / 512 ) * 512;
		memset(&e, 0, sizeof(e));
		e.upgrade.length = filesize;
		e.upgrade.index = entry_number;
		e.upgrade.dev_index = -1;
		e.upgrade.dev_type = IH_DEVT_EMMC;
		e.upgrade.upgrade_enable = 1;
		e.upgrade.offset_in_payload = offset_in_payload;
		e.upgrade.erase_length = 4096;
		e.upgrade.entry_type = IH_ENTTRY_NORMAL;
		e.upgrade.offset_in_dev = 0x100000 - 4096;
		if (filesize > 0) {
			payload = realloc(payload, offset_in_payload + filesize);
			memcpy(payload + offset_in_payload, ptbl, filesize);
		}

		offset_in_payload += filesize;
		snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", "HGPT");
		ph.entry[entry_number] = e;
		print_entry_info(&e, &entry_info);
		entry_number++;

		for (int i = 0; i < mkgpt_argc; i++)
			free(mkgpt_argv[i]);
	} while (0);

	/* process the persistentmem partition */
	if (partname_persistentmem) {
		const char *filepath = NULL;
		uint32_t filesize = 0;
		filepath = get_file_path(&pa, filename_persistentmem);
		filesize = get_filesize(filepath);
		e_persistentmem.upgrade.length = filesize;
		e_persistentmem.upgrade.index = entry_number;
		e_persistentmem.upgrade.offset_in_payload = offset_in_payload;
		if (filesize > 0) {
			payload = realloc(payload, offset_in_payload + filesize);
			FILE *fp = fopen(filepath, "rb");
			fseek(fp, 0, SEEK_SET);
			int ret = fread(payload + offset_in_payload, 1, filesize, fp);
			if (ret != filesize)
				die("Error read %s!\n", filepath);
			fclose(fp);
		}

		offset_in_payload += filesize;
		snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "%s", partname_persistentmem);
		ph.entry[entry_number] = e_persistentmem;
		print_entry_info(&e_persistentmem, &entry_info);
		entry_number++;
	}

	/* process the partinfo, only for HCProgrammer to display the part names */
	memset(&e, 0, sizeof(e));
	e.upgrade.length = sizeof(entry_info);
	e.upgrade.index = entry_number;
	e.upgrade.dev_index = -1;
	e.upgrade.dev_type = IH_DEVT_NONE;
	e.upgrade.upgrade_enable = 0;
	e.upgrade.offset_in_payload = offset_in_payload;
	e.upgrade.erase_length = 0;
	e.upgrade.entry_type = IH_ENTTRY_PARTINFO;
	e.upgrade.offset_in_dev = -1;
	snprintf(entry_info.names[entry_number], sizeof(entry_info.names[entry_number]), "partinfo");
	payload = realloc(payload, offset_in_payload + e.upgrade.length);
	memcpy(payload + offset_in_payload, &entry_info, sizeof(entry_info));
	offset_in_payload += e.upgrade.length;
	ph.entry[entry_number] = e;
	print_entry_info(&e, &entry_info);
	entry_number++;

	ph.entry_number = entry_number;

	h.compress_type = IH_COMP_NONE;
	if (pa.for_upgrade) {
		h.ignore_version_check = 0;
	} else {
		h.ignore_version_check = !pa.version_check;
	}

	h.version = pa.version;
	h.erase_nor_chip = pa.erase_nor_chip;
	h.erase_nor1_chip = pa.erase_nor1_chip;
	h.erase_spinand_chip = pa.erase_spinand_chip;
	h.erase_spinand1_chip = pa.erase_spinand1_chip;
	h.erase_pnand_chip = pa.erase_pnand_chip;

	h.uncompressed_length = sizeof(ph) + offset_in_payload;
	if (pa.product[0] != '\0')
		snprintf((char *)&h.board[0], sizeof(h.board), "%s", pa.product);
	h.payload_size = sizeof(ph) + offset_in_payload;

	uint32_t crc = crc32(0, (const uint8_t *)&ph, sizeof(ph));
	crc = crc32(crc, (const uint8_t *)payload, offset_in_payload);
	ph.crc = crc;

	crc = crc32(0, (const uint8_t *)&h, sizeof(h));
	crc = crc32(crc, (const uint8_t *)&ph, sizeof(ph));
	crc = crc32(crc, (const uint8_t *)payload, offset_in_payload);
	h.crc = crc;

	size_t fota_size = sizeof(h) + sizeof(ph) + offset_in_payload;
	void *fota = malloc(fota_size);
	memcpy(fota + 0, &h, sizeof(h));
	memcpy(fota + sizeof(h), &ph, sizeof(ph));
	memcpy(fota + sizeof(h) + sizeof(ph), payload, offset_in_payload);

	FILE *fp = fopen(output_path, "wb");
	if (!fp) {
		printf("Error create file %s!\n", output_path);
		return -1;
	}
	fwrite(fota, fota_size, 1, fp);
	fclose(fp);

	if (output_path2) {
		fp = fopen(output_path2, "wb");
		if (!fp) {
			printf("Error create file %s!\n", output_path2);
		}

		fwrite(fota, fota_size, 1, fp);
		fclose(fp);
	}

	printf("header->ignore_version_check  : %s\r\n", h.ignore_version_check ? "TRUE" : "FALSE");
	printf("header->ignore_version_update : %s\r\n", h.ignore_version_update ? "TRUE" : "FALSE");
	printf("header->spinor0_en(cs%d)       : %s\r\n", h.spinor_cs0_reg, h.spinor_en_cs0 ? "TRUE" : "FALSE");
	printf("header->spinor1_en(cs%d)       : %s\r\n", h.spinor_cs1_reg, h.spinor_en_cs1 ? "TRUE" : "FALSE");
	printf("header->spinand0_en(cs%d)      : %s\r\n", h.spinand_cs0_reg, h.spinand_en_cs0 ? "TRUE" : "FALSE");
	printf("header->spinand1_en(cs%d)      : %s\r\n", h.spinand_cs1_reg, h.spinand_en_cs1 ? "TRUE" : "FALSE");
	printf("header->pnand_en              : %s\r\n", h.pnand_en ? "TRUE" : "FALSE");
	printf("header->emmc_v20_left_en      : %s\r\n", h.emmc_v20_left_en ? "TRUE" : "FALSE");
	printf("header->emmc_v20_top_en       : %s\r\n", h.emmc_v20_top_en ? "TRUE" : "FALSE");
	printf("header->emmc_v30_en           : %s\r\n", h.emmc_v30_en ? "TRUE" : "FALSE");
	printf("header->spinor_gpio_cs0       : %s\r\n", pinpad_names[h.spinor_gpio_cs0]);
	printf("header->spinor_gpio_cs1       : %s\r\n", pinpad_names[h.spinor_gpio_cs1]);
	printf("header->spinand_gpio_cs0      : %s\r\n", pinpad_names[h.spinand_gpio_cs0]);
	printf("header->spinand_gpio_cs1      : %s\r\n", pinpad_names[h.spinand_gpio_cs1]);

	printf("Generate %s done!\r\n", output_path);
	if (output_path2)
		printf("Generate %s done!\r\n", output_path2);

	return 0;
}
