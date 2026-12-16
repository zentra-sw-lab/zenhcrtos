#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <getopt.h>
#include <kernel/lib/console.h>
#include <pthread.h>
#include <string.h>
#include <uapi/linux/wireless.h>
#include <wpa_ctrl.h>
#include <errno.h>
#include <net/if.h>
#include <hcuapi/wireless_priv.h>

#define AIC_WIFI_ANDROID_PRIV_CMD  (SIOCDEVPRIVATE + 1)
#define AIC_WIFI_PRIV_CMD_BUF_SIZE 256

typedef struct aic_android_wifi_priv_cmd {
	char *buf;
	int used_len;
	int total_len;
} aic_android_wifi_priv_cmd;

#ifndef ETH_ALEN
#define ETH_ALEN 6
#endif

struct wpa_params {
	int argc;
	char **argv;
};

static bool g_p2p_thread_running = false;

extern int wpa_supplicant_main(int argc, char *argv[]);
extern int wpa_cli_main(int argc, char *argv[]);
extern int hostapd_main(int argc, char *argv[]);

extern int hostapd_cli_main(int argc, char *argv[]);
extern int iwpriv_main(int argc, char *argv[]);
extern int iwconfig_main(int argc, char *argv[]);
extern int iwlist_main(int argc, char *argv[]);

static pthread_t wpa_supplicant_tid;
static pthread_t hostapd_tid;

static int wifi_entry(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return 0;
}

static void wpa_params_destroy(struct wpa_params *params)
{
	int i = 0;
	if (params) {
		if (params->argv) {
			for (i = 0; i < params->argc; i++)
				free(params->argv[i]);
			free(params->argv);
		}
		free(params);
	}
}

static struct wpa_params *wpa_params_create(int argc, char **argv)
{
	struct wpa_params *params = (struct wpa_params *)calloc(1, sizeof(struct wpa_params));
	int i = 0;
	if (!params) {
		printf("%s:%d,Not enough memory", __func__, __LINE__);
		return NULL;
	}

	params->argc = argc;
	params->argv = (char **)calloc(argc + 1, sizeof(char *));
	if (!params->argv) {
		printf("%s:%d,Not enough memory", __func__, __LINE__);
		goto fail;
	}
	for (i = 0; i < argc; i++) {
		params->argv[i] = (char *)strdup(argv[i]);
		if (!params->argv[i]) {
			printf("%s:%d,Not enough memory", __func__, __LINE__);
			goto fail;
		}
	}
	params->argv[argc] = NULL;

	return params;
fail:

	wpa_params_destroy(params);
	return NULL;
}

static void *wpa_supplicant_thread(void *args)
{
	struct wpa_params *params = (struct wpa_params *)args;
	wpa_supplicant_main(params->argc, params->argv);
	wpa_params_destroy(params);
	printf("%s:exit\n", __func__);
	return NULL;
}

static void *hostapd_thread(void *args)
{
#ifndef BR2_PACKAGE_PREBUILTS_ECR6600U
	struct wpa_params *params = (struct wpa_params *)args;
	hostapd_main(params->argc, params->argv);
	wpa_params_destroy(params);
#endif
	return NULL;
}

static int wpa_start_helper(int argc, char **argv, pthread_t *tid, void *(*entry)(void *))
{
	pthread_attr_t attr;
	int stack_size = 128 * 1024;
	int ret = 0;
	struct wpa_params *params;
	params = wpa_params_create(argc, argv);
	if (!params) {
		return -1;
	}
	ret = pthread_attr_init(&attr);
	if (ret) {
		printf("Init pthread_attr_t error.\n");
		wpa_params_destroy(params);
		return -1;
	}

	ret = pthread_attr_setstacksize(&attr, stack_size);
	if (ret != 0) {
		printf("Set stack size error.\n");
		wpa_params_destroy(params);
		return -1;
	}

	ret = pthread_create(tid, &attr, entry, params);
	if (ret != 0) {
		printf("Create wpa_supplicant error.\n");
		wpa_params_destroy(params);
		return -1;
	}

	printf("Create thread success.\n");
	return 0;
}

static int wpa_supplicant_cmd(int argc, char **argv)
{
	optind = 0;
	opterr = 0;
	optopt = 0;
	return wpa_start_helper(argc, argv, &wpa_supplicant_tid, wpa_supplicant_thread);
}

static int hostapd_cmd(int argc, char **argv)
{
	optind = 0;
	opterr = 0;
	optopt = 0;
	return wpa_start_helper(argc, argv, &hostapd_tid, hostapd_thread);
}

static int wpa_cli_cmd(int argc, char **argv)
{
	optind = 0;
	opterr = 0;
	optopt = 0;

	return wpa_cli_main(argc, argv);
}

static int hostapd_cli_cmd(int argc, char **argv)
{
#ifdef BR2_PACKAGE_PREBUILTS_ECR6600U
	return 0;
#else
	optind = 0;
	opterr = 0;
	optopt = 0;

	return hostapd_cli_main(argc, argv);
#endif
}

static int iwpriv_cmd(int argc, char **argv)
{
	optind = 0;
	opterr = 0;
	optopt = 0;

	return iwpriv_main(argc, argv);
}

static int iwconfig_cmd(int argc, char **argv)
{
	optind = 0;
	opterr = 0;
	optopt = 0;

	return iwconfig_main(argc, argv);
}

static int iwlist_cmd(int argc, char **argv)
{
	optind = 0;
	opterr = 0;
	optopt = 0;

	return iwlist_main(argc, argv);
}

static int is_num_token(const char *s)
{
	size_t i;

	if (!s || !*s)
		return 0;

	i = 0;
	if (s[0] == '+' || s[0] == '-')
		i = 1;
	if (!s[i])
		return 0;

	for (; s[i]; i++) {
		if (s[i] < '0' || s[i] > '9')
			return 0;
	}

	return 1;
}

static int parse_int_token(const char *s, int *v)
{
	char *end = NULL;
	long t;

	if (!is_num_token(s) || !v)
		return -1;

	t = strtol(s, &end, 10);
	if (!end || *end != '\0')
		return -1;

	*v = (int)t;
	return 0;
}

static void txpower_set_help(void)
{
	printf("txpower_set [ifname] <delta_0.01dBm> [path]\n");
	printf("relative: each call adds to accumulated offset (unit 0.01dBm)\n");
	printf("offset=0 resets accumulated trim back to nominal\n");
	printf("range: per-path total -900~900; HW may reject if trim index OOR\n");
	printf("example: txpower_set 0 0     (reset to nominal)\n");
	printf("example: txpower_set -50 0   (reduce 0.5dBm)\n");
}

static int txpower_set_cmd(int argc, char **argv)
{
	char *ifname = "wlan0";
	char cmd[64] = {0};
	char *iwargv[4];
	int offset = 0;
	int path = -1;

	if (argc < 2) {
		txpower_set_help();
		return -1;
	}

	if (is_num_token(argv[1])) {
		/* txpower_set <offset> [path] */
		if (parse_int_token(argv[1], &offset) < 0) {
			txpower_set_help();
			return -1;
		}
		if (argc == 2)
			snprintf(cmd, sizeof(cmd), "offset=%d", offset);
		else if (argc == 3) {
			if (parse_int_token(argv[2], &path) < 0 || path < 0) {
				txpower_set_help();
				return -1;
			}
			snprintf(cmd, sizeof(cmd), "offset=%d,path=%d", offset, path);
		}
		else {
			txpower_set_help();
			return -1;
		}
	} else {
		/* txpower_set <ifname> <offset> [path] */
		ifname = argv[1];
		if (parse_int_token(argv[2], &offset) < 0) {
			txpower_set_help();
			return -1;
		}
		if (argc == 3)
			snprintf(cmd, sizeof(cmd), "offset=%d", offset);
		else if (argc == 4) {
			if (parse_int_token(argv[3], &path) < 0 || path < 0) {
				txpower_set_help();
				return -1;
			}
			snprintf(cmd, sizeof(cmd), "offset=%d,path=%d", offset, path);
		}
		else {
			txpower_set_help();
			return -1;
		}
	}

	if (offset < -900 || offset > 900) {
		txpower_set_help();
		return -1;
	}

	iwargv[0] = "iwpriv";
	iwargv[1] = ifname;
	iwargv[2] = "txpower_set";
	iwargv[3] = cmd;

	optind = 0;
	opterr = 0;
	optopt = 0;

	return iwpriv_main(4, iwargv);
}

static void txpower_get_help(void)
{
	printf("txpower_get [ifname] [path]\n");
	printf("path: non-negative integer\n");
	printf("example: txpower_get\n");
	printf("example: txpower_get wlan0 0\n");
}

static int txpower_get_cmd(int argc, char **argv)
{
	char *ifname = "wlan0";
	char arg[16] = {0};
	char *iwargv[4];
	int iwargc = 3;
	int path = -1;

	if (argc > 3) {
		txpower_get_help();
		return -1;
	}

	if (argc == 2) {
		if (is_num_token(argv[1])) {
			if (parse_int_token(argv[1], &path) < 0 || path < 0) {
				txpower_get_help();
				return -1;
			}
			snprintf(arg, sizeof(arg), "path=%d", path);
			iwargc = 4;
		} else
			ifname = argv[1];
	} else if (argc == 3) {
		ifname = argv[1];
		if (parse_int_token(argv[2], &path) < 0 || path < 0) {
			txpower_get_help();
			return -1;
		}
		snprintf(arg, sizeof(arg), "path=%d", path);
		iwargc = 4;
	}

	iwargv[0] = "iwpriv";
	iwargv[1] = ifname;
	iwargv[2] = "txpower_get";
	iwargv[3] = arg;

	optind = 0;
	opterr = 0;
	optopt = 0;

	return iwpriv_main(iwargc, iwargv);
}

static int aic_wifi_send_priv_cmd(const char *ifname, const char *cmd_str,
				   char *resp, size_t resp_size)
{
	int sock;
	struct ifreq ifr;
	aic_android_wifi_priv_cmd priv_cmd;
	char buf[AIC_WIFI_PRIV_CMD_BUF_SIZE];
	int ret;

	if (!ifname || !cmd_str)
		return -1;

	sock = socket(PF_INET, SOCK_DGRAM, 0);
	if (sock < 0) {
		printf("aic priv cmd: socket failed: %s\n", strerror(errno));
		return -1;
	}

	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);

	if (ioctl(sock, SIOCGIFFLAGS, &ifr) != 0) {
		printf("aic priv cmd: read %s flags failed: %s\n",
		       ifname, strerror(errno));
		close(sock);
		return -1;
	}
	if (!(ifr.ifr_flags & IFF_UP)) {
		printf("aic priv cmd: %s is not up\n", ifname);
		close(sock);
		return -1;
	}

	memset(buf, 0, sizeof(buf));
	strncpy(buf, cmd_str, sizeof(buf) - 1);

	memset(&priv_cmd, 0, sizeof(priv_cmd));
	priv_cmd.buf = buf;
	priv_cmd.used_len = (int)strlen(buf);
	priv_cmd.total_len = (int)sizeof(buf);
	ifr.ifr_data = (void *)&priv_cmd;

	ret = ioctl(sock, AIC_WIFI_ANDROID_PRIV_CMD, &ifr);
	if (ret < 0) {
		printf("aic priv cmd: ioctl failed: %s\n", strerror(errno));
		close(sock);
		return -1;
	}

	if (resp && resp_size > 0) {
		strncpy(resp, buf, resp_size - 1);
		resp[resp_size - 1] = '\0';
	}

	close(sock);
	return 0;
}

static int is_band_token(const char *s)
{
	if (!s)
		return 0;

	return !strcmp(s, "2g") || !strcmp(s, "2.4g") || !strcmp(s, "5g") ||
	       !strcmp(s, "both");
}

static void txpwr_print_spec_notice(void)
{
	printf("WARNING: Do not exceed module spec max dBm per rate (see wifi txpwr_spec).\n");
	printf("         Exceeding limits degrades RF performance (EVM/ACLR/sensitivity).\n");
}

static void txpwr_print_spec_table_2g(void)
{
	printf("AIC8800D80 2.4G spec max TX power (TYP dBm, do not exceed):\n");
	printf("  11b 1M/11M:23  11g 6M:21  11g 54M:19\n");
	printf("  HT20 MCS0:20 MCS7:18   HT40 MCS0:20 MCS7:18\n");
	printf("  HE20 MCS0:20 MCS7:18 MCS9:16 MCS11:15\n");
	printf("  HE40 MCS0:20 MCS7:18 MCS9:16 MCS11:15\n");
}

static void txpwr_print_spec_table_5g(void)
{
	printf("AIC8800D80 5G spec max TX power (TYP dBm, do not exceed):\n");
	printf("  11g 6M:20  11g 54M:18\n");
	printf("  HT20 MCS0:20 MCS7:18   HT40 MCS0:20 MCS7:18\n");
	printf("  VHT80 MCS0:20 MCS9:17\n");
	printf("  HE20 MCS0:20 MCS7:18 MCS9:17 MCS11:15\n");
	printf("  HE40 MCS0:20 MCS7:18 MCS9:17 MCS11:15\n");
	printf("  HE80 MCS0:20 MCS7:18 MCS9:17 MCS11:15\n");
}

static void txpwr_print_type_max_hint(const char *band, int type)
{
	if (!strcmp(band, "2g")) {
		if (type == 0)
			printf("  type0(11b) ref max: 23 dBm (11b 1M/11M)\n");
		else if (type == 1)
			printf("  type1(highrate) ref max: 15~21 dBm (rate dependent, HE MCS11=15)\n");
		else
			printf("  type2(lowrate) ref max: 20 dBm (HT/HE MCS0)\n");
	} else if (!strcmp(band, "5g")) {
		if (type == 0)
			printf("  type0(lowrate) ref max: 20 dBm (HT/HE/VHT MCS0)\n");
		else if (type == 1)
			printf("  type1(highrate) ref max: 15~20 dBm (rate dependent, HE MCS11=15)\n");
		else
			printf("  type2(midrate) ref max: 17 dBm (HE MCS9 class)\n");
	}
}

static void txpwr_spec_help(void)
{
	printf("txpwr_spec [2g|5g]\n");
	printf("Show AIC8800D80 module max TX power (dBm) per rate from hardware spec.\n");
	printf("txpwr_lvl in driver is an index; compare with spec before increasing power.\n");
	printf("example: txpwr_spec\n");
	printf("example: txpwr_spec 2g\n");
}

static int txpwr_spec_cmd(int argc, char **argv)
{
	if (argc > 2) {
		txpwr_spec_help();
		return -1;
	}

	txpwr_print_spec_notice();
	printf("\n");

	if (argc == 1 || !strcmp(argv[1], "2g") || !strcmp(argv[1], "2.4g")) {
		txpwr_print_spec_table_2g();
		if (argc == 2)
			return 0;
		printf("\n");
	}

	if (argc == 1 || !strcmp(argv[1], "5g")) {
		txpwr_print_spec_table_5g();
		return 0;
	}

	txpwr_spec_help();
	return -1;
}

static void txpwrloss_set_help(void)
{
	printf("txpwrloss_set [ifname] <value>\n");
	printf("txpwrloss_set [ifname] 2g|5g <value>\n");
	printf("txpwrloss_set [ifname] both <2g_value> <5g_value>\n");
	printf("Band-wide tx power loss offset in normal mode (all rates in band).\n");
	printf("value examples: -10 (reduce), 10 (increase), 0 (reset)\n");
	printf("NOTE: Each rate has a spec max dBm limit; do not exceed (wifi txpwr_spec).\n");
	printf("example: txpwrloss_set -10\n");
	printf("example: txpwrloss_set wlan0 2g -10\n");
	printf("example: txpwrloss_set wlan0 5g -5\n");
	printf("example: txpwrloss_set wlan0 both -10 -5\n");
}

static int txpwrloss_set_cmd(int argc, char **argv)
{
	char *ifname = "wlan0";
	char cmd[96] = {0};
	int idx = 1;
	int value, val2g, val5g;
	int mode = 0; /* 0=both, 1=2g, 2=5g, 3=single value both */

	if (argc < 2) {
		txpwrloss_set_help();
		return -1;
	}

	if (!is_num_token(argv[1]) && !is_band_token(argv[1])) {
		ifname = argv[1];
		idx = 2;
	}

	if (idx >= argc) {
		txpwrloss_set_help();
		return -1;
	}

	if (!strcmp(argv[idx], "both")) {
		if (idx + 2 >= argc ||
		    parse_int_token(argv[idx + 1], &val2g) < 0 ||
		    parse_int_token(argv[idx + 2], &val5g) < 0) {
			txpwrloss_set_help();
			return -1;
		}
		snprintf(cmd, sizeof(cmd), "set_txpwrloss both %d %d", val2g, val5g);
		printf("txpwrloss_set: %s 2g=%d 5g=%d\n", ifname, val2g, val5g);
		mode = 0;
	} else if (!strcmp(argv[idx], "2g") || !strcmp(argv[idx], "2.4g") ||
		   !strcmp(argv[idx], "5g")) {
		const char *band = !strcmp(argv[idx], "2.4g") ? "2g" : argv[idx];

		if (idx + 1 >= argc || parse_int_token(argv[idx + 1], &value) < 0) {
			txpwrloss_set_help();
			return -1;
		}
		snprintf(cmd, sizeof(cmd), "set_txpwrloss %s %d", band, value);
		printf("txpwrloss_set: %s %s value=%d\n", ifname, band, value);
		mode = !strcmp(band, "5g") ? 2 : 1;
	} else {
		if (parse_int_token(argv[idx], &value) < 0) {
			txpwrloss_set_help();
			return -1;
		}
		snprintf(cmd, sizeof(cmd), "set_txpwrloss %d", value);
		printf("txpwrloss_set: %s value=%d ok\n", ifname, value);
		mode = 3;
	}

	if (aic_wifi_send_priv_cmd(ifname, cmd, NULL, 0) < 0)
		return -1;

	txpwr_print_spec_notice();
	if (mode == 0 || mode == 3) {
		printf("  2.4G rates: see wifi txpwr_spec 2g\n");
		printf("  5G rates:   see wifi txpwr_spec 5g\n");
	} else if (mode == 1) {
		printf("  see wifi txpwr_spec 2g for per-rate max dBm\n");
	} else {
		printf("  see wifi txpwr_spec 5g for per-rate max dBm\n");
	}

	return 0;
}

static void txpwrloss_get_help(void)
{
	printf("txpwrloss_get [ifname]\n");
	printf("Read current AIC8800 tx power loss settings and effective txpwr level.\n");
	printf("txpwr_lvl is the driver power level index (not measured dBm).\n");
	printf("example: txpwrloss_get\n");
	printf("example: txpwrloss_get wlan0\n");
}

static int txpwrloss_get_cmd(int argc, char **argv)
{
	char *ifname = "wlan0";
	char resp[AIC_WIFI_PRIV_CMD_BUF_SIZE] = {0};
	int ctrl = 0, en2g = 0, val2g = 0, en5g = 0, val5g = 0;
	int txpwr2g = 0, txpwr5g = 0, link_txpwr = 0;
	unsigned int link_freq = 0, link_assoc = 0, ofst_en = 0;

	if (argc > 2) {
		txpwrloss_get_help();
		return -1;
	}
	if (argc == 2)
		ifname = argv[1];

	if (aic_wifi_send_priv_cmd(ifname, "get_txpwrloss", resp, sizeof(resp)) < 0)
		return -1;

	if (sscanf(resp,
		   "ctrl=%d en2g=%d val2g=%d en5g=%d val5g=%d "
		   "txpwr2g=%d txpwr5g=%d link_txpwr=%d link_freq=%u assoc=%u ofst_en=%u",
		   &ctrl, &en2g, &val2g, &en5g, &val5g,
		   &txpwr2g, &txpwr5g, &link_txpwr, &link_freq,
		   &link_assoc, &ofst_en) >= 7 ||
	    sscanf(resp,
		   "ctrl=%d en2g=%d val2g=%d en5g=%d val5g=%d "
		   "txpwr2g=%d txpwr5g=%d link_txpwr=%d link_freq=%u",
		   &ctrl, &en2g, &val2g, &en5g, &val5g,
		   &txpwr2g, &txpwr5g, &link_txpwr, &link_freq) >= 7) {
		printf("txpwrloss_get: %s\n", ifname);
		printf("  ctrl=%d\n", ctrl);
		printf("  2.4G: enable=%d loss_value=%d txpwr_lvl=%d\n",
		       en2g, val2g, txpwr2g);
		printf("  5G:   enable=%d loss_value=%d txpwr_lvl=%d\n",
		       en5g, val5g, txpwr5g);
		printf("  fine_ofst_enable=%u (see txpwrofst_get)\n", ofst_en);
		if (link_assoc)
			printf("  link: associated, freq=%u MHz txpwr_lvl=%d\n",
			       link_freq, link_txpwr);
		else if (link_freq > 0)
			printf("  channel: freq=%u MHz txpwr_lvl=%d (not associated)\n",
			       link_freq, link_txpwr);
		else
			printf("  note: use 2.4G/5G txpwr_lvl above (no AP link)\n");
	} else if (sscanf(resp, "ctrl=%d en2g=%d val2g=%d en5g=%d val5g=%d",
			  &ctrl, &en2g, &val2g, &en5g, &val5g) == 5) {
		printf("txpwrloss_get: %s\n", ifname);
		printf("  ctrl=%d\n", ctrl);
		printf("  2.4G: enable=%d loss_value=%d\n", en2g, val2g);
		printf("  5G:   enable=%d loss_value=%d\n", en5g, val5g);
		printf("  note: rebuild driver to show txpwr_lvl\n");
	} else {
		printf("txpwrloss_get: %s raw: %s\n", ifname, resp);
	}

	return 0;
}

static void txpwrofst_set_help(void)
{
	printf("txpwrofst_set [ifname] <2g|5g> <type> <chgrp> <ofst>\n");
	printf("Fine-grained tx power offset in normal mode (per band/rate/channel group).\n");
	printf("2.4G type: 0=11b, 1=ofdm_highrate, 2=ofdm_lowrate; chgrp: 0=ch1-4, 1=ch5-9, 2=ch10-13\n");
	printf("5G   type: 0=ofdm_lowrate, 1=ofdm_highrate, 2=ofdm_midrate; chgrp: 0..5\n");
	printf("NOTE: Do not push effective power above spec max dBm per rate (wifi txpwr_spec).\n");
	printf("example: txpwrofst_set wlan0 2g 1 0 -3\n");
	printf("example: txpwrofst_set wlan0 5g 1 0 -5\n");
}

static int txpwrofst_set_cmd(int argc, char **argv)
{
	char *ifname = "wlan0";
	char cmd[96] = {0};
	int idx = 1;
	const char *band;

	if (argc < 5) {
		txpwrofst_set_help();
		return -1;
	}

	if (!strcmp(argv[1], "2g") || !strcmp(argv[1], "2.4g") ||
	    !strcmp(argv[1], "5g")) {
		idx = 1;
	} else {
		ifname = argv[1];
		idx = 2;
	}

	if (idx + 3 >= argc) {
		txpwrofst_set_help();
		return -1;
	}

	band = !strcmp(argv[idx], "2.4g") ? "2g" : argv[idx];
	if (strcmp(band, "2g") && strcmp(band, "5g")) {
		txpwrofst_set_help();
		return -1;
	}

	snprintf(cmd, sizeof(cmd), "set_txpwrofst %s %s %s %s",
		 band, argv[idx + 1], argv[idx + 2], argv[idx + 3]);
	if (aic_wifi_send_priv_cmd(ifname, cmd, NULL, 0) < 0)
		return -1;

	printf("txpwrofst_set: %s %s type=%s chgrp=%s ofst=%s ok\n",
	       ifname, band, argv[idx + 1], argv[idx + 2], argv[idx + 3]);
	txpwr_print_spec_notice();
	txpwr_print_type_max_hint(band, atoi(argv[idx + 1]));
	printf("  full rate list: wifi txpwr_spec %s\n", band);
	return 0;
}

static int txpwrofst_get_enable(const char *ifname, unsigned int *en)
{
	char resp[AIC_WIFI_PRIV_CMD_BUF_SIZE] = {0};

	if (aic_wifi_send_priv_cmd(ifname, "get_txpwrofst", resp, sizeof(resp)) < 0)
		return -1;
	if (sscanf(resp, "en=%u", en) != 1)
		return -1;
	return 0;
}

static int txpwrofst_query_cell(const char *ifname, const char *band,
				  unsigned int type, unsigned int chgrp,
				  int *ofst, int *base, int *txpwr_lvl)
{
	char cmd[96] = {0};
	char resp[AIC_WIFI_PRIV_CMD_BUF_SIZE] = {0};
	char band_s[8] = {0};
	unsigned int t = 0, c = 0, en = 0;

	snprintf(cmd, sizeof(cmd), "get_txpwrofst %s %u %u", band, type, chgrp);
	if (aic_wifi_send_priv_cmd(ifname, cmd, resp, sizeof(resp)) < 0)
		return -1;

	if (sscanf(resp,
		   "en=%u ofst=%d base=%d txpwr_lvl=%d band=%7s type=%u chgrp=%u",
		   &en, ofst, base, txpwr_lvl, band_s, &t, &c) == 7)
		return 0;
	if (sscanf(resp, "en=%u ofst=%d band=%7s type=%u chgrp=%u",
		   &en, ofst, band_s, &t, &c) == 5) {
		*base = 0;
		*txpwr_lvl = 0;
		return 0;
	}
	return -1;
}

static void txpwrofst_dump_band_table(const char *ifname, const char *band,
				      unsigned int en)
{
	unsigned int type, chgrp;
	unsigned int chgrp_max = !strcmp(band, "5g") ? 6 : 3;
	const char *band_label = !strcmp(band, "5g") ? "5G" : "2.4G";
	int have_lvl = 0;

	printf("  %s (enable=%u):\n", band_label, en);
	for (type = 0; type < 3; type++) {
		printf("    type%u:", type);
		for (chgrp = 0; chgrp < chgrp_max; chgrp++) {
			int ofst = 0, base = 0, txpwr_lvl = 0;

			if (txpwrofst_query_cell(ifname, band, type, chgrp,
						 &ofst, &base, &txpwr_lvl) < 0) {
				printf(" chgrp%u:?", chgrp);
				continue;
			}
			if (base || txpwr_lvl) {
				have_lvl = 1;
				printf(" chgrp%u:ofst=%d base=%d lvl=%d",
				       chgrp, ofst, base, txpwr_lvl);
			} else {
				printf(" chgrp%u:ofst=%d", chgrp, ofst);
			}
		}
		printf("\n");
	}
	if (have_lvl)
		printf("    (lvl=base+ofst after band-wide loss; not measured dBm)\n");
}

static void txpwrofst_get_help(void)
{
	printf("txpwrofst_get [ifname]\n");
	printf("txpwrofst_get [ifname] <2g|5g>\n");
	printf("txpwrofst_get [ifname] <2g|5g> <type> <chgrp>\n");
	printf("Read fine-grained tx power offset settings.\n");
	printf("Without band/type/chgrp: dump full 2.4G+5G offset table.\n");
	printf("example: txpwrofst_get wlan0\n");
	printf("example: txpwrofst_get wlan0 2g\n");
	printf("example: txpwrofst_get wlan0 2g 1 0\n");
}

static int txpwrofst_get_cmd(int argc, char **argv)
{
	char *ifname = "wlan0";
	char cmd[96] = {0};
	char resp[AIC_WIFI_PRIV_CMD_BUF_SIZE] = {0};
	int idx = 1;
	unsigned int en = 0;
	int ofst = 0, base = 0, txpwr_lvl = 0;
	char band_s[8] = {0};
	unsigned int type = 0, chgrp = 0;
	const char *band = NULL;

	if (argc > 5) {
		txpwrofst_get_help();
		return -1;
	}

	if (argc >= 2 && (strcmp(argv[1], "2g") == 0 || strcmp(argv[1], "2.4g") == 0 ||
			  strcmp(argv[1], "5g") == 0)) {
		idx = 1;
	} else if (argc >= 2) {
		ifname = argv[1];
		idx = 2;
	}

	if (idx < argc) {
		if (!strcmp(argv[idx], "2g") || !strcmp(argv[idx], "2.4g"))
			band = "2g";
		else if (!strcmp(argv[idx], "5g"))
			band = "5g";
	}

	/* txpwrofst_get [wlan0] ¡ª dump full table */
	if (!band) {
		if (txpwrofst_get_enable(ifname, &en) < 0)
			return -1;
		printf("txpwrofst_get: %s enable=%u\n", ifname, en);
		txpwrofst_dump_band_table(ifname, "2g", en);
		txpwrofst_dump_band_table(ifname, "5g", en);
		printf("  per-cell detail: txpwrofst_get %s <2g|5g> <type> <chgrp>\n",
		       ifname);
		printf("  spec max dBm: wifi txpwr_spec\n");
		return 0;
	}

	/* txpwrofst_get [wlan0] 2g|5g ¡ª dump one band */
	if (idx + 2 >= argc) {
		if (txpwrofst_get_enable(ifname, &en) < 0)
			return -1;
		printf("txpwrofst_get: %s enable=%u\n", ifname, en);
		txpwrofst_dump_band_table(ifname, band, en);
		return 0;
	}

	/* txpwrofst_get [wlan0] 2g|5g type chgrp ¡ª single cell */
	snprintf(cmd, sizeof(cmd), "get_txpwrofst %s %s %s",
		 band, argv[idx + 1], argv[idx + 2]);
	if (aic_wifi_send_priv_cmd(ifname, cmd, resp, sizeof(resp)) < 0)
		return -1;

	if (sscanf(resp,
		   "en=%u ofst=%d base=%d txpwr_lvl=%d band=%7s type=%u chgrp=%u",
		   &en, &ofst, &base, &txpwr_lvl, band_s, &type, &chgrp) == 7) {
		printf("txpwrofst_get: %s\n", ifname);
		printf("  enable=%u\n", en);
		printf("  %s type=%u chgrp=%u ofst=%d base=%d txpwr_lvl=%d\n",
		       band_s, type, chgrp, ofst, base, txpwr_lvl);
		printf("  (txpwr_lvl=base+ofst after band-wide loss; not measured dBm)\n");
		printf("  do not exceed spec max dBm for this rate (wifi txpwr_spec)\n");
	} else if (sscanf(resp, "en=%u ofst=%d band=%7s type=%u chgrp=%u",
			  &en, &ofst, band_s, &type, &chgrp) == 5) {
		printf("txpwrofst_get: %s\n", ifname);
		printf("  enable=%u\n", en);
		printf("  %s type=%u chgrp=%u ofst=%d\n", band_s, type, chgrp, ofst);
		printf("  note: rebuild driver to show base/txpwr_lvl\n");
	} else {
		printf("txpwrofst_get: %s raw: %s\n", ifname, resp);
	}

	return 0;
}

static int log_level(int argc, char **argv)
{
	extern int wpa_debug_level;
	if (argc < 2) {
		printf("parameters error.\n");
		return -1;
	}
	wpa_debug_level = atoi(argv[1]);

	return 0;
}

static int get_best_channel(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	uint32_t val = 0;
	struct iwreq iwr;
	int ioctl_sock = -1;
	memset(&iwr, 0, sizeof(iwr));
	ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
	if (ioctl_sock < 0) {
		printf("socket[PF_INET,SOCK_DGRAM]");
		return -1;
	}

	strlcpy(iwr.ifr_name, "wlan0", IFNAMSIZ);
	iwr.u.data.pointer = &val;
	iwr.u.data.length = sizeof(val);
	if (ioctl(ioctl_sock, IW_PRIV_IOCTL_BEST_CHANNEL, &iwr) < 0) {
		printf("ioctl[IW_PRIV_IOCTL_BEST_CHANNEL]");
		close(ioctl_sock);
		return -1;
	}
	printf("%s:%d,2.4G: %lu, 5G: %lu\n", __func__, __LINE__, val & 0xFFFF, (val >> 16) & 0xFFFF);
	close(ioctl_sock);

	return 0;
}

static void link_help(void)
{
	printf("link [ifname]\n");
	printf("example: link\n");
	printf("example: link wlan0\n");
}

static void bitrate_help(void)
{
	printf("bitrate [ifname]\n");
	printf("example: bitrate\n");
	printf("example: bitrate wlan0\n");
}

static int lookup_private_subcmd(const char *ifname, const char *name, int *subcmd)
{
	int skfd;
	struct iwreq iwr;
	struct iw_priv_args priv[64];
	int i;

	if (!ifname || !name || !subcmd)
		return -1;

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0)
		return -1;

	memset(&iwr, 0, sizeof(iwr));
	strncpy(iwr.ifr_name, ifname, IFNAMSIZ - 1);
	iwr.u.data.pointer = (void *)priv;
	iwr.u.data.length = sizeof(priv) / sizeof(priv[0]);

	if (ioctl(skfd, SIOCGIWPRIV, &iwr) < 0) {
		close(skfd);
		return -1;
	}

	for (i = 0; i < iwr.u.data.length; i++) {
		if (strcmp(priv[i].name, name) == 0) {
			*subcmd = priv[i].cmd;
			close(skfd);
			return 0;
		}
	}

	close(skfd);
	return -1;
}

static int bitrate_cmd(int argc, char **argv)
{
	const char *ifname = "wlan0";
	int skfd;
	int subcmd = 0;
	struct iwreq iwr;
	char out[128] = {0};

	if (argc > 2) {
		bitrate_help();
		return -1;
	}
	if (argc == 2)
		ifname = argv[1];

	if (lookup_private_subcmd(ifname, "rate_get", &subcmd) < 0) {
		printf("bitrate: rate_get subcmd not found on %s\n", ifname);
		return -1;
	}

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		printf("bitrate: socket failed\n");
		return -1;
	}

	memset(&iwr, 0, sizeof(iwr));
	strncpy(iwr.ifr_name, ifname, IFNAMSIZ - 1);
	iwr.u.data.pointer = out;
	iwr.u.data.length = sizeof(out);
	iwr.u.data.flags = subcmd;

	if (ioctl(skfd, SIOCIWFIRSTPRIV + 0x0F, &iwr) < 0) {
		printf("bitrate: ioctl get failed on %s\n", ifname);
		close(skfd);
		return -1;
	}

	close(skfd);
	printf("%s", out);
	return 0;
}

static int link_cmd(int argc, char **argv)
{
	const char *ifname = "wlan0";
	int skfd = -1;
	struct iwreq iwr;
	u8 bssid[ETH_ALEN] = {0};
	char ssid[IW_ESSID_MAX_SIZE + 1] = {0};
	int freq = 0;

	if (argc > 2) {
		link_help();
		return -1;
	}
	if (argc == 2)
		ifname = argv[1];

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		printf("link: socket failed\n");
		return -1;
	}

	memset(&iwr, 0, sizeof(iwr));
	strncpy(iwr.ifr_name, ifname, IFNAMSIZ - 1);
	if (ioctl(skfd, SIOCGIWAP, &iwr) < 0) {
		printf("link: ioctl SIOCGIWAP failed for %s\n", ifname);
		close(skfd);
		return -1;
	}
	memcpy(bssid, iwr.u.ap_addr.sa_data, ETH_ALEN);

	if (memcmp(bssid, "\x00\x00\x00\x00\x00\x00", ETH_ALEN) == 0) {
		printf("Not connected.\n");
		close(skfd);
		return 0;
	}

	memset(&iwr, 0, sizeof(iwr));
	strncpy(iwr.ifr_name, ifname, IFNAMSIZ - 1);
	iwr.u.essid.pointer = ssid;
	iwr.u.essid.length = IW_ESSID_MAX_SIZE;
	iwr.u.essid.flags = 0;
	if (ioctl(skfd, SIOCGIWESSID, &iwr) == 0) {
		if (iwr.u.essid.length > 0 && iwr.u.essid.length <= IW_ESSID_MAX_SIZE)
			ssid[iwr.u.essid.length] = '\0';
		else
			ssid[0] = '\0';
	}

	memset(&iwr, 0, sizeof(iwr));
	strncpy(iwr.ifr_name, ifname, IFNAMSIZ - 1);
	if (ioctl(skfd, SIOCGIWFREQ, &iwr) == 0)
		freq = iwr.u.freq.m;

	printf("Connected to %02x:%02x:%02x:%02x:%02x:%02x\n",
	       bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
	if (ssid[0] != '\0')
		printf("SSID: %s\n", ssid);
	if (freq > 0)
		printf("freq: %d\n", freq);

	close(skfd);
	return 0;
}
static pthread_t g_p2p_thread = 0;
static struct wpa_ctrl *g_cmd_p2p_ifrecv = NULL;
static int64_t cmd_timestamp_listen = 0;

int cmd_p2p_ctrl_wpas_init(void)
{
	printf("Enter %s!\n", __func__);
	char ctrl_iface[64];
	int err = 0;

	if (g_cmd_p2p_ifrecv) {
		return 0;
	}

	snprintf(ctrl_iface, sizeof(ctrl_iface), "%s/%s", "/var/run/wpa_supplicant", "p2p0");

	printf("ctrl_iface: %s\n", ctrl_iface);

	g_cmd_p2p_ifrecv = wpa_ctrl_open(ctrl_iface, 9890);

	if (!g_cmd_p2p_ifrecv) {
		printf("g_p2p_ifrecv open error!\n");
		return -1;
	}

	err = wpa_ctrl_attach(g_cmd_p2p_ifrecv);

	if (err) {
		printf("g_p2p_ifrecv attach error!\n");
		wpa_ctrl_close(g_cmd_p2p_ifrecv);
		g_cmd_p2p_ifrecv = NULL;
		return -1;
	}

	return wpa_ctrl_get_fd(g_cmd_p2p_ifrecv);
}

static void *cmd_p2p_ctrl_thread(void *arg)
{
	// wext no support p2p go mode.
	//udhcpd_start(&g_p2p_udhcpd_conf);
	int fd = (int)arg;
	fd_set fds;
	FD_ZERO(&fds);
	FD_SET(fd, &fds);
	char aSend[256] = { 0 };
	char aResp[1024] = { 0 };
	size_t aRespN = 0;
	bool wps_flag = false;
	bool group_started = false;
	struct timeval tv = { 0, 0 };
	int err = 0;
	(void)arg;

	int p2p_state_curr = 0;
	int p2p_state_last = 0;

	while (g_p2p_thread_running) {
		FD_ZERO(&fds);
		FD_SET(fd, &fds);
		tv.tv_usec = 100 * 1000;
		err = select(fd + 1, &fds, NULL, NULL, &tv);

		if (err < 0) {
			if (errno == EINTR) {
				continue;
			}
			printf("select error!\n");
			break;
		}

		if (FD_ISSET(fd, &fds)) {
			aRespN = sizeof aResp - 1;
			err = wpa_ctrl_recv(g_cmd_p2p_ifrecv, aResp, &aRespN);
			if (err) {
				printf("wpa recv error!\n");
				break;
			}

			aResp[aRespN] = '\0';
			printf("[%s][%d] %s\n", __FUNCTION__, __LINE__, aResp);

			if (!strncmp(aResp + 3, P2P_EVENT_GO_NEG_REQUEST, strlen(P2P_EVENT_GO_NEG_REQUEST))) {
				// <3>P2P-GO-NEG-REQUEST 9a:ac:cc:96:2d:6b dev_passwd_id=4 go_intent=15
				printf("EVENT: P2P_EVENT_GO_NEG_REQUEST!\n");
			} else if (!strncmp(aResp + 3, P2P_EVENT_PROV_DISC_PBC_REQ,
					    strlen(P2P_EVENT_PROV_DISC_PBC_REQ))) {
				printf("Event: DISC PBC REQ!\n");
			} else if (!strncmp(aResp + 3, P2P_EVENT_GO_NEG_SUCCESS, strlen(P2P_EVENT_GO_NEG_SUCCESS))) {
				// P2P-GO-NEG-SUCCESS role=client freq=2437 ht40=1 peer_dev=9a:ac:cc:96:2d:6b peer_iface=9a:ac:cc:96:2d:6b wps_method=PBC
				printf("EVENT: P2P_EVENT_GO_NEG_SUCCESS!\n");
			} else if (!strncmp(aResp + 3, P2P_EVENT_INVITATION_ACCEPTED,
					    strlen(P2P_EVENT_INVITATION_ACCEPTED))) {
				// <3>P2P-INVITATION-ACCEPTED sa=9a:ac:cc:96:2d:6b persistent=1
				printf("Event: INVITATION ACCEPTED!\n");
			} else if (strstr(aResp + 3, "Trying to associate")) {
				printf("Event: TRYING TO ASSOCIATE!\n");
			} else if (!strncmp(aResp + 3, P2P_EVENT_GROUP_STARTED, strlen(P2P_EVENT_GROUP_STARTED))) {
				//<3>P2P-GROUP-STARTED p2p0 client ssid="DIRECT-XXX" freq=2462
				// psk=0d8a759a26a6cbe8c6ae7735ba39b4f3ff35b6c6002f3549e94003c34f88ffbe go_dev_addr=02:2e:2d:9d:78:58
				// [PERSISTENT] ip_addr=192.168.137.247 ip_mask=255.255.255.0 go_ip_addr=192.168.137.1
				printf("Event: GROUP STARTED!\n");
			} else if (!strncmp(aResp + 3, WPA_EVENT_CONNECTED, strlen(WPA_EVENT_CONNECTED))) {
				printf("Event: CONNECTED!\n");
			} else if (!strncmp(aResp + 3, WPA_EVENT_DISCONNECTED, strlen(WPA_EVENT_DISCONNECTED))) {
				printf("EVENT: DISCONNECT!\n");
			} else if (!strncmp(aResp + 3, AP_STA_CONNECTED, strlen(AP_STA_CONNECTED))) {
				printf("EVENT: AP-STA-CONNECTED!\n");
			} else if (!strncmp(aResp + 3, AP_STA_DISCONNECTED, strlen(AP_STA_DISCONNECTED))) {
				printf("EVENT: AP-STA-DISCONNECTED!\n");
			} else if (!strncmp(aResp + 3, P2P_EVENT_GROUP_FORMATION_FAILURE,
					    strlen(P2P_EVENT_GROUP_FORMATION_FAILURE))) {
				printf("EVENT: GROUP FORMATION FAILURE!\n");
			} else if (!strncmp(aResp + 3, P2P_EVENT_DEVICE_LOST, strlen(P2P_EVENT_DEVICE_LOST))) {
				printf("EVENT: DEVICE LOST!\n");
			} else if (!strncmp(aResp + 3, WPA_EVENT_TERMINATING, strlen(WPA_EVENT_TERMINATING))) {
				printf("WPA_EVENT_TERMINATING\n");
			} else if (!strncmp(aResp + 3, WPA_EVENT_SCAN_RESULTS, strlen(WPA_EVENT_SCAN_RESULTS))) {
				printf("EVENT: SCAN RESULTS!\n");
			}
		}
	}

	err = wpa_ctrl_detach(g_cmd_p2p_ifrecv);
	wpa_ctrl_close(g_cmd_p2p_ifrecv);
	g_cmd_p2p_ifrecv = NULL;
	g_p2p_thread_running = false;
}

static int p2p_thread_init(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	int fd = cmd_p2p_ctrl_wpas_init(); // need g_mira_param value.
	if (fd <= 0) {
		printf("P2P init failed!\n");
		return fd;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x4000);
	g_p2p_thread_running = true;
	if (pthread_create(&g_p2p_thread, NULL, cmd_p2p_ctrl_thread, (int *)fd) != 0) {
		printf("create p2p thread error!\n");
		return -1;
	}
	return 0;
}

static int p2p_thread_uninit(int argc, char **argv)
{
	g_p2p_thread_running = false;
}

#ifdef CONFIG_CMDS_RTWPRIV
extern int rtwpriv_main(int argc, char *argv[]);
#endif
#ifdef BR2_PACKAGE_PREBUILTS_ECR6600U
int fhost_reoder_discard_flag = 0;
int fhost_reoder_discard_change(int argc, char *argv[])
{
	fhost_reoder_discard_flag = !fhost_reoder_discard_flag;
	printf("fhost_reoder_discard_flag=%d\n", fhost_reoder_discard_flag);
	return 0;
}
CONSOLE_CMD(reoder, "net", fhost_reoder_discard_change, CONSOLE_CMD_MODE_SELF, "fhost_reoder_discard_change")
#endif

static void set_scan_ch_help(void)
{
	printf("set_scan_ch -i interface -t scan_duration -c [start,end] -c [start,end] ...\n");
}

static int set_scan_ch(int argc, char **argv)
{
	int ret = 0;
	int opt;
	int scan_duration = -1;
	struct iw_scan_channels *scan_ch = NULL;
	int ch_count = 0;
	char *interface = NULL;

	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 2) {
		set_scan_ch_help();
		return -1;
	}

	while ((opt = getopt(argc, argv, "i:c:t:")) != -1) {
		switch (opt) {
		case 'i':
			interface = optarg;
			break;
		case 't':
			scan_duration = atoi(optarg);
			break;
		case 'c': {
			int start, end;
			if (sscanf(optarg, "%d,%d", &start, &end) != 2) {
				set_scan_ch_help();
				return -1;
			}
			scan_ch = realloc(scan_ch, sizeof(struct iw_scan_channels) + (ch_count + 1) * sizeof(struct iw_channel_range));
			if (!scan_ch) {
				printf("Not enough memory\n");
				return -1;
			}
			scan_ch->channel[ch_count].start = start;
			scan_ch->channel[ch_count].end = end;
			ch_count++;
			break;
		}
		default:
			set_scan_ch_help();
			return -1;
		}
	}
	if (scan_ch) 
		scan_ch->count = ch_count;
	struct ifreq ifr;
	int skfd;

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		printf("%s socket error.\n", __func__);
		goto exit;
	}

	strncpy(ifr.ifr_name, interface? interface: "wlan0", IFNAMSIZ);
	if (scan_duration >= 0) {
		ifr.ifr_metric = scan_duration;
		if (ioctl(skfd, IW_PRIV_SCAN_DURATION, &ifr) < 0) {
			printf("%s Reset wifi exception fail.\n", __func__);
		}
	}

	ifr.ifr_data = (char *)scan_ch;
	if (ioctl(skfd, IW_PRIV_SCAN_CH, &ifr) < 0) {
		printf("%s Reset wifi exception fail.\n", __func__);
	}

	close(skfd);
exit:
	if(scan_ch)
		free(scan_ch);
		
	return ret;
}

static int wf_p2p_add_service_bonjour(int argc, char **argv)
{
	int ret = 0;
	int opt;
	int scan_duration = -1;
	struct iw_scan_channels *scan_ch = NULL;
	int ch_count = 0;
	char *interface = NULL;

	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 2) {
		printf("[%s][%d]param err\n",__FUNCTION__,__LINE__);
		return -1;
	}
	struct ifreq ifr;
	int skfd;

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		printf("%s socket error.\n", __func__);
		return -1;
	}

	strncpy(ifr.ifr_name, "p2p0", IFNAMSIZ);
	ifr.ifr_ifru.ifru_data = argv[1];
	if (ioctl(skfd, IW_PRIV_ADD_BONJOUR_SERVICE, &ifr) < 0) {
		printf("%s Reset wifi exception fail.\n", __func__);
	}

	close(skfd);
		
	return ret;
}

static int wf_p2p_del_service_bonjour(int argc, char **argv)
{
	int ret = 0;
	int opt;
	int scan_duration = -1;
	struct iw_scan_channels *scan_ch = NULL;
	int ch_count = 0;
	char *interface = NULL;

	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 2) {
		printf("[%s][%d]param err\n",__FUNCTION__,__LINE__);
		return -1;
	}
	struct ifreq ifr;
	int skfd;

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		printf("%s socket error.\n", __func__);
		return -1;
	}

	strncpy(ifr.ifr_name, "p2p0", IFNAMSIZ);
	ifr.ifr_ifru.ifru_data = argv[1];
	if (ioctl(skfd, IW_PRIV_DEL_BONJOUR_SERVICE, &ifr) < 0) {
		printf("%s Reset wifi exception fail.\n", __func__);
	}

	close(skfd);
		
	return ret;
}



#if defined(BR2_PACKAGE_PREBUILTS_ATBM6132CU) || defined(BR2_PACKAGE_PREBUILTS_ATBM6132CS)
extern u32 atbm_printk_mask;
static int set_atbm_printk_mask(int argc, char **argv)
{
    atbm_printk_mask = (u32)strtol(argv[1], NULL, 16);
    printf("atbm_printk_mask: 0x%08x\n", atbm_printk_mask);
    return 0;
}
#endif

CONSOLE_CMD(wifi, NULL, wifi_entry, CONSOLE_CMD_MODE_SELF, "enter wifi test utilities")
CONSOLE_CMD(wpa_supplicant, "wifi", wpa_supplicant_cmd, CONSOLE_CMD_MODE_SELF, "wpa_supplicant daemon")
CONSOLE_CMD(hostapd, "wifi", hostapd_cmd, CONSOLE_CMD_MODE_SELF, "hostapd daemon")
CONSOLE_CMD(wpa_cli, "wifi", wpa_cli_cmd, CONSOLE_CMD_MODE_SELF, "wpa_cli command")
CONSOLE_CMD(hostapd_cli, "wifi", hostapd_cli_cmd, CONSOLE_CMD_MODE_SELF, "hostpad_cli command")
CONSOLE_CMD(iwpriv, "wifi", iwpriv_cmd, CONSOLE_CMD_MODE_SELF, "iwpriv command")
CONSOLE_CMD(iwconfig, "wifi", iwconfig_cmd, CONSOLE_CMD_MODE_SELF, "iwconfig command")
CONSOLE_CMD(iwlist, "wifi", iwlist_cmd, CONSOLE_CMD_MODE_SELF, "iwconfig command")
CONSOLE_CMD(txpower_set, "wifi", txpower_set_cmd, CONSOLE_CMD_MODE_SELF, "set wifi tx power offset")
CONSOLE_CMD(txpower_get, "wifi", txpower_get_cmd, CONSOLE_CMD_MODE_SELF, "get wifi tx power")
CONSOLE_CMD(txpwrloss_set, "wifi", txpwrloss_set_cmd, CONSOLE_CMD_MODE_SELF, "set AIC8800 txpwrloss (normal mode)")
CONSOLE_CMD(txpwrloss_get, "wifi", txpwrloss_get_cmd, CONSOLE_CMD_MODE_SELF, "get AIC8800 txpwrloss (normal mode)")
CONSOLE_CMD(txpwrofst_set, "wifi", txpwrofst_set_cmd, CONSOLE_CMD_MODE_SELF, "set AIC8800 fine txpwr offset (normal mode)")
CONSOLE_CMD(txpwrofst_get, "wifi", txpwrofst_get_cmd, CONSOLE_CMD_MODE_SELF, "get AIC8800 fine txpwr offset (normal mode)")
CONSOLE_CMD(txpwr_spec, "wifi", txpwr_spec_cmd, CONSOLE_CMD_MODE_SELF, "show AIC8800 max TX power spec per rate (dBm)")
CONSOLE_CMD(log_level, "wifi", log_level, CONSOLE_CMD_MODE_SELF, "set log level")
CONSOLE_CMD(get_best_channel, "wifi", get_best_channel, CONSOLE_CMD_MODE_SELF, "set log level")
CONSOLE_CMD(link, "wifi", link_cmd, CONSOLE_CMD_MODE_SELF, "show link status (iw equivalent)")
CONSOLE_CMD(bitrate, "wifi", bitrate_cmd, CONSOLE_CMD_MODE_SELF, "show tx/rx bitrate")
CONSOLE_CMD(p2p_thread, "wifi", p2p_thread_init, CONSOLE_CMD_MODE_SELF, "p2p recv pthread")
CONSOLE_CMD(wpa_supplicant_event_disassoc, "wifi", p2p_thread_uninit, CONSOLE_CMD_MODE_SELF, "p2p recv pthread exit")
#ifdef CONFIG_CMDS_RTWPRIV
CONSOLE_CMD(rtwpriv, NULL, rtwpriv_main, CONSOLE_CMD_MODE_SELF, "rtwpriv tool")
#endif
CONSOLE_CMD(scan_ch, "wifi", set_scan_ch, CONSOLE_CMD_MODE_SELF, "set scan channel and duration time")
CONSOLE_CMD(p2p_service_add_bonjour, "wifi", wf_p2p_add_service_bonjour, CONSOLE_CMD_MODE_SELF, "p2p add service bonjour")
CONSOLE_CMD(p2p_service_del_bonjour, "wifi", wf_p2p_del_service_bonjour, CONSOLE_CMD_MODE_SELF, "p2p del service bonjour")

#if defined(BR2_PACKAGE_PREBUILTS_ATBM6132CU) || defined(BR2_PACKAGE_PREBUILTS_ATBM6132CS)
CONSOLE_CMD(atbm_printk_mask, "wifi", set_atbm_printk_mask, CONSOLE_CMD_MODE_SELF, "set atbm_printk_mask")
#endif
