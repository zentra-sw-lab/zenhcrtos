#ifndef _HCUAPI_WIRELESS_PRIV_H
#define _HCUAPI_WIRELESS_PRIV_H

#include <sys/ioctl.h>

#ifndef __KERNEL__
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define IW_PRIV_AIRP2P_CONF		(SIOCDEVPRIVATE + 5)
#define IW_PRIV_SET_EXCEP		(SIOCDEVPRIVATE + 6)
#define IW_PRIV_GET_EXCEP		(SIOCDEVPRIVATE + 7)
#define IW_PRIV_SCAN_CH			(SIOCDEVPRIVATE + 8)
#define IW_PRIV_SCAN_DURATION		(SIOCDEVPRIVATE + 9)
#define IW_PRIV_AIRP2P_GET_CH		(SIOCDEVPRIVATE + 10)
#define IW_PRIV_ADD_BONJOUR_SERVICE	(SIOCDEVPRIVATE + 11)
#define IW_PRIV_DEL_BONJOUR_SERVICE	(SIOCDEVPRIVATE + 12)
#define IW_PRIV_DRIVER_CFG		(SIOCDEVPRIVATE + 13)

/*
 * FW MAC RX filter (MM_SET_FILTER / FIF_*), via aic8800d driver.
 * Pass through struct iw_driver_cfg (cmd = IW_DRIVER_CFG_MAC_FILTER).
 */
enum iw_mac_filter_cmd {
	IW_MAC_FILTER_GET = 0,
	IW_MAC_FILTER_SET_RAW,		/* arg.fif_flags = raw FIF_* bitmask */
	IW_MAC_FILTER_SET_WIDE,		/* sniff / country discovery */
	IW_MAC_FILTER_SET_AWDL,		/* after airp2p connected */
	IW_MAC_FILTER_SET_DEFAULT,	/* driver default (0) */
	IW_MAC_FILTER_CAST_ENTER,	/* preset: mon full + FW awdl */
	IW_MAC_FILTER_CAST_LEAVE,	/* restore saved mon + FW filter */
};

struct iw_mac_filter_req {
	int cmd;
	uint32_t fif_flags;	/* in: SET_RAW; out: GET */
	int result;		/* driver return code */
};

/*
 * Host monitor soft-drop filter (driver RX path), not FW MM_SET_FILTER.
 * mode: 0=off, 1=ctl+null, 2=full (ctl+beacon/probe+null+non-AWDL)
 * Pass through struct iw_driver_cfg (cmd = IW_DRIVER_CFG_MON_FILTER).
 */
enum iw_mon_filter_cmd {
	IW_MON_FILTER_GET = 0,
	IW_MON_FILTER_SET,
};

struct iw_mon_filter_req {
	int cmd;
	int mode;
	int result;
};

enum iw_driver_cfg_cmd {
	IW_DRIVER_CFG_SET_AP_B2U_FLAGS = 1,
	IW_DRIVER_CFG_MAC_FILTER,
	IW_DRIVER_CFG_MON_FILTER,
	IW_DRIVER_CFG_HND_SSID_WATCH_SET,
	IW_DRIVER_CFG_HND_SSID_WATCH_GET,
	IW_DRIVER_CFG_GET_TEMP,		/* AIC chip temperature, degree C */
	IW_DRIVER_CFG_TEMP_CONTROL,	/* AIC runtime temp_control enable */
};

struct iw_chip_temp_req {
	int degree;		/* out: chip temperature in C */
	int result;		/* driver return code */
};

/*
 * Runtime temperature control (CONFIG_TEMP_CONTROL compiled in).
 * enable: 0=stop txpwrloss adjust, 1=enable. Pass through
 * struct iw_driver_cfg (cmd = IW_DRIVER_CFG_TEMP_CONTROL).
 */
enum iw_temp_control_cmd {
	IW_TEMP_CONTROL_GET = 0,
	IW_TEMP_CONTROL_SET,
};

struct iw_temp_control_req {
	int cmd;
	int enable;	/* in: SET 0/1; out: GET */
	int result;
};

/* Monitor-mode Beacon SSID watch (RTL8733BU). SET enable=0 stops matching. */
struct iw_hnd_ssid_watch {
	int enable;
	int hit;
	unsigned char channel; /* SET: 0=any; GET: DS IE or 0 */
	unsigned char bssid[6];
	char ssid[33];
};

struct iw_channel_range {
	/* if start = 1, end = 10 will scan 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 */
	unsigned char start;
	unsigned char end;
};

struct iw_scan_channels {
	int count;
	struct iw_channel_range channel[0];
};

struct iw_airp2p_conf {
    int period;
    int count;
    unsigned char ch_list[0];
};

struct iw_ap_b2u_flags {
	unsigned char src_flags;
	unsigned char fwd_flags;
};

struct iw_driver_cfg {
	int cmd;
	union {
		struct iw_ap_b2u_flags ap_b2u;
		struct iw_mac_filter_req mac_filter;
		struct iw_mon_filter_req mon_filter;
		struct iw_hnd_ssid_watch hnd_ssid;
		struct iw_chip_temp_req chip_temp;
		struct iw_temp_control_req temp_control;
	} u;
};

#define IW_BEST_CHANNEL_MAGIC	0x42434852u /* 'BCHR' */
#define IW_BEST_CHANNEL_VERSION	1
#define IW_BEST_CHANNEL_MAX_CH	64

struct iw_best_channel_entry {
	uint8_t channel;
	uint8_t reserved[3];
	uint32_t rx_count;
};

struct iw_best_channel_result {
	uint32_t magic;
	uint16_t version;
	uint16_t best_ch_24g;
	uint16_t best_ch_5g;
	uint16_t entry_count;
	uint32_t total_rx_count;
	struct iw_best_channel_entry entries[IW_BEST_CHANNEL_MAX_CH];
};

#ifdef __cplusplus
}
#endif

#endif /* _HCUAPI_WIRELESS_PRIV_H */
