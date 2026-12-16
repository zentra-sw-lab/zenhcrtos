/******************************************************************************
 *
 *  HBT Application Layer API Test Program for RTOS
 *
 *  Description:   Interactive command-line test tool for HBT Application Layer API
 *                 Tests the wrapper layer APIs (bt_adapter, bt_device, bt_ble_*, etc.)
 *
 ******************************************************************************/

#include <hbt/bt_api.h>
#include <hbt/bt_adapter.h>	
#include <hbt/bt_device.h>
#include <hbt/bt_classic_pairing.h>
#include <hbt/bt_classic_eir.h>
#include <hbt/bt_classic_sdp.h>
#include <hbt/bt_rfcomm_socket.h>
#include <hbt/bt_classic_audio.h>
#include <hbt/bt_classic_hfp.h>
#include <hbt/bt_classic_a2dp.h>
#include <hbt/bt_classic_avrcp.h>
#include <hbt/bt_classic_pbap.h>
#include <hbt/bt_ble_scan.h>
#include <hbt/bt_ble_pairing.h>
#include <hbt/bt_ble_gatt_server.h>
#include <hbt/bt_ble_gatt_client.h>
#include <hbt/bt_ble_conn.h>
#include <hbt/bt_ble_advertising.h>
#include <hbt/bt_ble_ancs.h>
#include <hbt/bt_ble_hid_device.h>
#include <hbt/bt_hid_host.h>
#include <hbt/bt_debug.h>
#include "bt_test_helper.h"
#include "bt_test_audio_rtos.h"
#include "bt_test_sco_audio_rtos.h"
#include "ios_dual_arch_test.h"
#include <hbt/bt_classic_sco_audio.h> // For bt_sco_register_audio_callbacks
#include <hbt/bt_classic_hfp_client.h>  // For HFP Client API

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <sys/poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>
#include <malloc.h>
#include <kernel/lib/console.h>

static void Log(const char *fmt, ...);

/* btif runtime init-default switch for profile auto-restore. */
extern void btif_dm_set_profile_autorestore_default(int enabled);
extern int btif_dm_get_profile_autorestore_default(void);
extern void btif_dm_set_hudi_ble_only_skip_bredr_sdp(int enabled);
extern int btif_dm_get_hudi_ble_only_skip_bredr_sdp(void);
extern int bt_ble_reset_advertiser(void);
extern void BleAdvertiserHciInterface_SetForceLegacyForTesting(bool enable);
extern void BleAdvertisingManager_SetForceRandomAddressForTesting(bool enable);
extern void BleAdvertisingManager_SetStaticRandomAddressForTesting(const uint8_t *address);
extern void HciLayer_SetLocalBdaddrForTesting(const uint8_t *addr);
extern const char *bt_config_get_path(void);
extern void bt_config_set_path(const char *path);
static uint16_t HudihidAppearanceFromDiscType(int disc_type);
static uint32_t HudihidCodFromDiscType(int disc_type);


/* Forward declarations for BLE-only quick setup helper. */
static void DoEnable(char *p);
static void DoUnbond(char *p);
static void DoBleio(char *p);
static void DoBleadvflags(char *p);
static void DoHudihid(char *p);
static int HudihidStartBleAdvertisingForHid(int disc_type);
static bool HudihidAppendAdField(uint8_t *buf, uint8_t *buf_len, uint8_t type,
				   const uint8_t *data, uint8_t data_len);
/* Runtime flags referenced before their main definitions below. */
static bt_addr_t g_connect_pairing_addr;
static bool g_connect_pairing_pending;
static bool g_incoming_connection;
static bool g_outgoing_connection;
static bt_addr_t g_outgoing_addr;


/******************************************************************************
 **  Constants & Macros
 ******************************************************************************/

#define UNUSED __attribute__((unused))

/* Auto-reconnect: path from bt_config_get_path() + filename */
#define AUTORECONNECT_LIST_FILENAME "autoreconnect_list.conf"
#define AUTORECONNECT_LEGACY_FILENAME "last_bt_device.conf"
#define MAX_AUTORECONNECT_DEVICES 8
#define AUTORECONNECT_TRY_TIMEOUT_MS 4000

// Command processing macros
#define is_cmd(str) ((strlen(str) == strlen(cmd)) && strncmp((const char *)&cmd, str, strlen(str)) == 0)

/******************************************************************************
 **  Global State Variables
 ******************************************************************************/

static bool g_main_done = false;
static bool g_adapter_enabled = false;
static int bg_running = 0;
static bt_avrcp_play_position_t g_avrcp_play_position;
static bt_avrcp_lyrics_info_t g_avrcp_lyrics_info;
/* Private lyrics channel (phone/upper protocol -> bt_avrcp_update_lyrics). */
static bool g_private_lyrics_listen_running = false;
static int g_private_lyrics_listen_fd = -1;
static bool g_a2dp_initialized = false;
static bool g_a2dp_src_initialized = false;
/* Select which AV profile to init inside `init` command:
 * - default: A2DP Sink (existing behavior)
 * - when set: A2DP Source (for DUT -> BT speaker push PCM)
 */
static bool g_a2dp_src_init_mode = false;
static bool g_hfp_initialized = false;
static bool g_api_initialized = false;
static bool g_ble_advertising = false;
/* Dualtest profile init mode:
 * false(manual): dualtest explicitly inits A2DP/HFP
 * true(auto): rely on enable auto-restore service_mask, dualtest skips manual init
 */
static bool g_dualtest_use_auto_profile_restore = false;
static bool g_gatt_service_added = false;
static bool g_gatt_phone_service_added = false;  /* for bletest_phone (open GATT, phone built-in app) */
static bool g_dis_service_added = false;         /* DIS 0x180A for phone system compatibility */
static uint16_t g_dis_service_handle = 0;        /* DIS service handle */
static uint16_t g_dis_model_handle = 0;         /* DIS Model Number char handle for read callback */
static bool g_battery_service_added = false;    /* Battery Service 0x180F for phone system compatibility */
static uint16_t g_battery_service_handle = 0;    /* Battery service handle */
static uint16_t g_battery_level_handle = 0;     /* Battery Level char handle */
static bool g_hid_service_added = false;        /* HID Service 0x1812 */
static bool g_hid_service_encrypted = false;    /* true: HID service uses encrypted perms */
static uint16_t g_hid_service_handle = 0;        /* HID service handle */
static uint16_t g_gatt_service_handle = 0;       /* Custom GATT service handle */
static uint16_t g_hid_report_map_handle = 0;    /* HID Report Map char handle */
static uint16_t g_hid_info_handle = 0;          /* HID Information char handle */
static uint16_t g_hid_report_handle = 0;        /* HID Report char handle */
static uint16_t g_hid_ctrl_point_handle = 0;    /* HID Control Point char handle */
static uint16_t g_hid_proto_mode_handle = 0;    /* HID Protocol Mode char handle */
static uint8_t g_hid_input_report[3] = { 0x00, 0x00, 0x00 }; /* [buttons, dx, dy] */

/* bletest is intentionally a simple BLE peripheral, independent from HID tests. */
static bool g_bletest_simple_active = false;
static bool g_bletest_pair_on_connect = false;
static bool g_bletest_pairing_started = false;
static bool g_bletest_peer_connected = false;
static bt_addr_t g_bletest_pair_addr;

/* HUDI-like HID test state (for parity testing with HUDI HID APIs) */
static bool g_hudi_hid_inited = false;
static int g_hudi_hid_disc_type = 3; /* 1:mouse 2:keyboard 3:kbd_mouse */
static int g_hudi_hid_status = 0;    /* 0: disconnected, 1: connected */
static char g_hudi_hid_name[32] = "HBT_HID";
static bool g_hudi_hid_name_adv_only = false;
static bt_addr_t g_hudi_hid_peer_addr;
static bool g_hudi_hid_peer_valid = false;
static bool g_hudihid_adv_by_rf_on = false; /* rf_on started BLE adv; rf_off stops it */
static bool g_hudihid_adv_paused_for_connection = false;
static bool g_hudihid_keep_classic_on = false;
static bool g_hudihid_classic_profile_fallback = false;
static bool g_hudihid_dual_adv_flags = false;
static bool g_hudihid_random_addr = false;
static bool g_hudihid_custom_random_addr_valid = false;
static bt_addr_t g_hudihid_custom_random_addr;
static bool g_hudihid_public_addr_valid = false;
static bt_addr_t g_hudihid_public_addr;
static bool g_hudihid_classic_acl_valid = false;
static bt_addr_t g_hudihid_classic_acl_addr;
static bool g_hudihid_canonical_classic_valid = false;
static bt_addr_t g_hudihid_canonical_classic_addr;
static bool g_blehidonly_skip_bredr_sdp_active = false;
static bool g_classic_profile_connect_deferred = false;
static bool g_classic_profile_connect_deferred_by_hid = false;
static bool g_dualtest_suppress_enable_autoreconnect = false;
static bool g_hudihid_classic_resume_pending = false;
static bool g_hudihid_restore_classic_scan_after_hid = false;
static bt_scan_mode_t g_hudihid_saved_classic_scan_mode = BT_SCAN_MODE_NONE;


/* Auto-reconnect: when enabled, connect to devices in priority order on BT enable */
static bool g_autoreconnect_enabled = true;
/* Classic-only: defer BT-ON auto-reconnect until A2DP/HFP (or A2DP Src) is inited. */
static bool g_autoreconnect_pending_classic_profiles = false;

/* Priority list: priority 1 = highest (try first), stored in sorted order */
typedef struct {
	bt_addr_t addr;
	int priority;  /* 1 = highest */
} autoreconnect_entry_t;
static autoreconnect_entry_t g_autoreconnect_list[MAX_AUTORECONNECT_DEVICES];
static int g_autoreconnect_count = 0;

/* Cache A2DP connected peer from callback; connlist shows it when DM state lags */
static bt_addr_t s_a2dp_connected_peer;
static bool s_a2dp_connected_valid = false;
/* Coexist: track CONNECTING so local fallback does not race peer-driven AvOpen */
static bt_addr_t s_a2dp_connecting_peer;
static bool s_a2dp_connecting_valid = false;
/* Coexist: AVRCP up means phone already drives media path skip local A2DP open */
static bt_addr_t s_avrcp_connected_peer;
static bool s_avrcp_connected_valid = false;

/* Cache HFP Client connected peer for phone-call commands without an address */
static bt_addr_t s_hfp_connected_peer;
static bool s_hfp_connected_valid = false;

/* Cache A2DP Source connected peer */
static bt_addr_t s_a2dp_src_connected_peer;
static bool s_a2dp_src_connected_valid = false;
static bool s_a2dp_src_prefer_48k = true;

#define HUDIHID_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS 5000
#define HUDIHID_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS 14000
#define HUDIHID_IOS_CLASSIC_ACL_STABLE_DELAY_MS 1500
#define HUDIHID_IOS_BONDED_RECONNECT_SETTLE_TIMEOUT_MS 1200
#define HUDIHID_IOS_BONDED_RECONNECT_MEDIA_DELAY_MS 800
#define HUDIHID_IOS_BONDED_RECONNECT_HFP_DELAY_MS 3000

#define HUDIHID_BLE_ONLY_DISCOVERY_GRACE_MS 8000
static void Log(const char *fmt, ...);
static bt_addr_t g_pending_profile_connect_addr;
static bool g_pending_profile_connect;
static bool g_hudihid_ble_activity_seen = false;
static bool g_hudihid_ble_activity_resume_triggered = false;
static bool g_hudihid_ble_gatt_active = false;
static bool g_hudihid_wait_hid_attach_after_pair = false;
static bt_addr_t g_hudihid_ble_gatt_addr;
static bt_addr_t g_hudihid_last_le_addr;
int btif_dm_get_hudihid_ios_coexist(void);
#define HUDIHID_BLE_ALIAS_MAP_MAX 4
typedef struct {
	bool valid;
	bt_addr_t ble_alias_addr;
	bt_addr_t classic_canonical_addr;
} hudihid_ble_alias_map_entry_t;
static hudihid_ble_alias_map_entry_t g_hudihid_ble_alias_map[HUDIHID_BLE_ALIAS_MAP_MAX];
static bool HudiHidFindConnectedPeer(bt_addr_t *out_addr);
static bool resolve_classic_fallback_addr(const bt_addr_t *hint_addr, bt_addr_t *out_addr);
static bool is_classic_bonded_device(const bt_addr_t *addr);
static bool is_hudihid_confirmed_classic_addr(const bt_addr_t *addr);
static bool is_hudihid_allowed_classic_profile_addr(const bt_addr_t *addr);
static void schedule_hudihid_classic_profiles_delayed(const bt_addr_t *addr,
	int media_delay_ms, int hfp_delay_ms);
static void HudihidScheduleClassicScanRestoreFallback(int delay_ms);
static void HudiHidUpdateStatus(void);
static void HudiHidLogStatusSync(const char *reason, const bt_addr_t *addr);

static bool hudihid_is_hid_activity_handle(uint16_t handle)
{
	if (handle == 0)
		return false;
	if (handle == g_hid_report_map_handle ||
	    handle == g_hid_info_handle ||
	    handle == g_hid_report_handle ||
	    handle == g_hid_ctrl_point_handle ||
	    handle == g_hid_proto_mode_handle)
		return true;
	return false;
}

static bool hudihid_alias_bind_enabled(void)
{
	return btif_dm_get_hudihid_ios_coexist() ? true : false;
}

static bool bt_addr_is_zero(const bt_addr_t *addr)
{
	bt_addr_t zero_addr;

	if (!addr)
		return true;
	memset(&zero_addr, 0, sizeof(zero_addr));
	return bt_addr_equal(addr, &zero_addr);
}

static void hudihid_bind_ble_alias_to_classic(const bt_addr_t *ble_alias,
					      const bt_addr_t *classic_addr,
					      const char *reason)
{
	int slot = -1;
	char ble_str[BT_ADDR_STR_LEN];
	char classic_str[BT_ADDR_STR_LEN];

	if (!hudihid_alias_bind_enabled() || !ble_alias || !classic_addr || !reason)
		return;
	if (bt_addr_is_zero(ble_alias) || bt_addr_is_zero(classic_addr))
		return;
	if (!is_classic_bonded_device(classic_addr))
		return;

	for (int i = 0; i < HUDIHID_BLE_ALIAS_MAP_MAX; i++) {
		if (g_hudihid_ble_alias_map[i].valid &&
		    bt_addr_equal(&g_hudihid_ble_alias_map[i].ble_alias_addr, ble_alias)) {
			slot = i;
			break;
		}
		if (slot < 0 && !g_hudihid_ble_alias_map[i].valid)
			slot = i;
	}
	if (slot < 0)
		slot = 0;

	g_hudihid_ble_alias_map[slot].valid = true;
	g_hudihid_ble_alias_map[slot].ble_alias_addr = *ble_alias;
	g_hudihid_ble_alias_map[slot].classic_canonical_addr = *classic_addr;
	g_hudihid_canonical_classic_addr = *classic_addr;
	g_hudihid_canonical_classic_valid = true;

	bt_addr_to_string(ble_alias, ble_str);
	bt_addr_to_string(classic_addr, classic_str);
	Log("hudihid: canonical alias bind BLE %s -> Classic %s (%s, slot=%d)",
	    ble_str, classic_str, reason, slot);
}

static bool hudihid_try_resolve_canonical_classic_addr(const bt_addr_t *addr,
						       bt_addr_t *out_addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	char classic_str[BT_ADDR_STR_LEN];

	if (!out_addr)
		return false;
	memset(out_addr, 0, sizeof(*out_addr));

	if (!hudihid_alias_bind_enabled() || !addr)
		return false;

	if (is_classic_bonded_device(addr)) {
		*out_addr = *addr;
		bt_addr_to_string(addr, addr_str);
		Log("hudihid: canonical resolve direct Classic %s", addr_str);
		return true;
	}

	/* Classic-first: ACL already confirmed for this addr before bond list updates. */
	if (g_hudihid_classic_acl_valid &&
	    bt_addr_equal(addr, &g_hudihid_classic_acl_addr)) {
		*out_addr = *addr;
		bt_addr_to_string(addr, addr_str);
		Log("hudihid: canonical resolve confirmed Classic ACL %s", addr_str);
		return true;
	}

	for (int i = 0; i < HUDIHID_BLE_ALIAS_MAP_MAX; i++) {
		if (!g_hudihid_ble_alias_map[i].valid)
			continue;
		if (!bt_addr_equal(&g_hudihid_ble_alias_map[i].ble_alias_addr, addr))
			continue;
		*out_addr = g_hudihid_ble_alias_map[i].classic_canonical_addr;
		bt_addr_to_string(addr, addr_str);
		bt_addr_to_string(out_addr, classic_str);
		Log("hudihid: canonical resolve alias BLE %s -> Classic %s (slot=%d)",
		    addr_str, classic_str, i);
		return true;
	}

	/*
	 * Coexist only: ACL/session anchors must match the BLE peer identity.
	 * Never map an iPhone BLE RPA onto an unrelated leftover Classic bond
	 * (e.g. previous OPPO/iQOO entry) via "first BREDR bond" fallback.
	 */
	if (g_hudihid_classic_acl_valid &&
	    is_classic_bonded_device(&g_hudihid_classic_acl_addr) &&
	    bt_addr_equal(addr, &g_hudihid_classic_acl_addr)) {
		*out_addr = g_hudihid_classic_acl_addr;
		bt_addr_to_string(addr, addr_str);
		bt_addr_to_string(out_addr, classic_str);
		Log("hudihid: canonical resolve by current Classic ACL (same-addr) %s",
		    addr_str);
		return true;
	}

	if (g_hudihid_canonical_classic_valid &&
	    is_classic_bonded_device(&g_hudihid_canonical_classic_addr) &&
	    bt_addr_equal(addr, &g_hudihid_canonical_classic_addr)) {
		*out_addr = g_hudihid_canonical_classic_addr;
		bt_addr_to_string(addr, addr_str);
		bt_addr_to_string(out_addr, classic_str);
		Log("hudihid: canonical resolve by session anchor (same-addr) %s",
		    addr_str);
		return true;
	}

	if (resolve_classic_fallback_addr(addr, out_addr)) {
		bt_addr_to_string(addr, addr_str);
		bt_addr_to_string(out_addr, classic_str);
		Log("hudihid: canonical resolve fallback BLE %s -> Classic %s",
		    addr_str, classic_str);
		return true;
	}

	return false;
}

static bool hudihid_get_canonical_addr_for_state(const bt_addr_t *addr, bt_addr_t *out_addr)
{
	if (!out_addr)
		return false;
	memset(out_addr, 0, sizeof(*out_addr));

	if (!addr)
		return false;

	if (!hudihid_alias_bind_enabled()) {
		*out_addr = *addr;
		return true;
	}

	if (hudihid_try_resolve_canonical_classic_addr(addr, out_addr))
		return true;

	*out_addr = *addr;
	return true;
}

static bool hudihid_is_bonded_ble_reconnect_context(bt_addr_t *out_classic_addr)
{
	bt_addr_t classic_addr;
	char classic_addr_str[BT_ADDR_STR_LEN] = "(none)";

	memset(&classic_addr, 0, sizeof(classic_addr));

	if (!btif_dm_get_hudihid_ios_coexist())
		return false;
	if (!g_hudihid_ble_gatt_active)
		return false;
	if (g_hudihid_wait_hid_attach_after_pair && !g_hudihid_ble_activity_seen)
		return false;

	if (g_hudi_hid_peer_valid &&
	    hudihid_try_resolve_canonical_classic_addr(&g_hudi_hid_peer_addr, &classic_addr)) {
		if (out_classic_addr)
			*out_classic_addr = classic_addr;

		return true;
	}

	return false;
}

static bool HudihidShouldHoldClassicFallback(const bt_addr_t *classic_addr)
{
	if (!(g_hudi_hid_inited || g_hudihid_keep_classic_on))
		return false;
	if (g_classic_profile_connect_deferred) {
		if (classic_addr) {
			char addr_str[BT_ADDR_STR_LEN];
			bt_addr_to_string(classic_addr, addr_str);
			Log("  hudihid hold: deferred Classic profile connect still active for %s", addr_str);
		}
		return true;
	}
	if (g_hudihid_classic_resume_pending) {
		if (classic_addr) {
			char addr_str[BT_ADDR_STR_LEN];
			bt_addr_to_string(classic_addr, addr_str);
			Log("  hudihid hold: waiting for BLE HID pairing settle for %s", addr_str);
		}
		return true;
	}
	if (g_pending_profile_connect && classic_addr &&
	    bt_addr_equal(classic_addr, &g_pending_profile_connect_addr)) {
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(classic_addr, addr_str);
		Log("  hudihid hold: pending Classic profile connect state still set for %s", addr_str);
		return true;
	}
	return false;
}

int btif_dm_get_hudihid_ios_coexist(void)
{
	if (!g_hudihid_keep_classic_on)
		return 0;
	if (g_hudi_hid_inited || g_classic_profile_connect_deferred_by_hid ||
	    g_hudihid_restore_classic_scan_after_hid || g_hudihid_classic_resume_pending)
		return 1;
	return 0;
}

int btif_dm_is_hudihid_ble_gatt_active_for_addr(const bt_addr_t *addr)
{
	if (!btif_dm_get_hudihid_ios_coexist())
		return 0;
	if (!g_hudihid_ble_gatt_active || !addr)
		return 0;
	return bt_addr_equal(addr, &g_hudihid_ble_gatt_addr) ? 1 : 0;
}

int btif_dm_is_hudihid_ble_coexist_context_active_for_addr(const bt_addr_t *addr)
{
	if (!btif_dm_get_hudihid_ios_coexist())
		return 0;
	if (!g_hudihid_ble_gatt_active || !addr)
		return 0;
	if (bt_addr_equal(addr, &g_hudihid_ble_gatt_addr))
		return 1;
	if (g_hudihid_classic_acl_valid && bt_addr_equal(addr, &g_hudihid_classic_acl_addr))
		return 1;
	if (g_hudi_hid_peer_valid && bt_addr_equal(addr, &g_hudi_hid_peer_addr))
		return 1;
	if (is_classic_bonded_device(addr))
		return 1;
	return 0;
}

int btif_dm_is_hudihid_ble_coexist_context_active_for_addr_bytes(const uint8_t *addr)
{
	bt_addr_t tmp_addr;

	if (!addr)
		return 0;

	memcpy(tmp_addr.addr, addr, sizeof(tmp_addr.addr));
	return btif_dm_is_hudihid_ble_coexist_context_active_for_addr(&tmp_addr);
}

int btif_dm_is_hudihid_classic_acl_active(void)
{
	if (!btif_dm_get_hudihid_ios_coexist())
		return 0;
	return (g_hudihid_classic_acl_valid || g_hudihid_canonical_classic_valid) ? 1 : 0;
}

int btif_dm_get_hudihid_classic_acl_addr_bytes(uint8_t *addr)
{
	if (!addr)
		return 0;
	if (!btif_dm_get_hudihid_ios_coexist())
		return 0;
	if (g_hudihid_classic_acl_valid) {
		memcpy(addr, g_hudihid_classic_acl_addr.addr, sizeof(g_hudihid_classic_acl_addr.addr));
		return 1;
	}
	if (g_hudihid_canonical_classic_valid) {
		memcpy(addr, g_hudihid_canonical_classic_addr.addr,
		       sizeof(g_hudihid_canonical_classic_addr.addr));
		return 1;
	}
	return 0;
}

int btif_dm_get_hudihid_ble_current_addr_bytes(uint8_t *addr)
{
	if (!addr)
		return 0;
	if (!btif_dm_get_hudihid_ios_coexist())
		return 0;
	if (!bt_addr_is_zero(&g_hudihid_last_le_addr)) {
		memcpy(addr, g_hudihid_last_le_addr.addr, sizeof(g_hudihid_last_le_addr.addr));
		return 1;
	}
	if (g_hudihid_ble_gatt_active) {
		memcpy(addr, g_hudihid_ble_gatt_addr.addr, sizeof(g_hudihid_ble_gatt_addr.addr));
		return 1;
	}
	if (g_hudi_hid_peer_valid) {
		memcpy(addr, g_hudi_hid_peer_addr.addr, sizeof(g_hudi_hid_peer_addr.addr));
		return 1;
	}
	return 0;
}

static void WaitAdapterOffForQuit(void)
{
	const int timeout_ms = 8000;
	const int step_ms = 100;
	int remain = timeout_ms;

	while (g_adapter_enabled && remain > 0) {
		usleep((useconds_t)step_ms * 1000U);
		remain -= step_ms;
	}

	if (g_adapter_enabled) {
		Log("WARNING: timeout waiting adapter OFF before deinit (%d ms)", timeout_ms);
	} else {
		Log("Adapter is OFF, safe to deinit");
	}
}

static void WaitBleAdvIdleForQuit(void)
{
	const int timeout_ms = 4000;
	const int step_ms = 100;
	int remain = timeout_ms;
	bool adv = false;

	/* Best effort stop first, then wait until idle. */
	bt_ble_stop_advertising();

	while (remain > 0) {
		adv = false;
		if (bt_ble_is_advertising(&adv) == BT_STATUS_SUCCESS && !adv) {
			Log("BLE advertising is idle");
			g_ble_advertising = false;
			int rst_ok = bt_ble_reset_advertiser();
			Log("BLE advertiser reset on quit: ret=%d", rst_ok);
			return;
		}
		usleep((useconds_t)step_ms * 1000U);
		remain -= step_ms;
	}

	Log("WARNING: timeout waiting BLE advertising idle before quit (%d ms)", timeout_ms);
	int rst = bt_ble_reset_advertiser();
	Log("BLE advertiser force-reset after timeout: ret=%d", rst);
	return;
}

static void ResetRuntimeFlagsOnQuit(void)
{
	g_api_initialized = false;
	g_adapter_enabled = false;
	g_ble_advertising = false;
	g_a2dp_initialized = false;
	g_a2dp_src_initialized = false;
	g_hfp_initialized = false;
	g_gatt_service_added = false;
	g_gatt_phone_service_added = false;
	g_dis_service_added = false;
	g_dis_service_handle = 0;
	g_dis_model_handle = 0;
	g_battery_service_added = false;
	g_battery_service_handle = 0;
	g_battery_level_handle = 0;
	g_hid_service_added = false;
	g_hid_service_encrypted = false;
	g_hid_service_handle = 0;
	g_gatt_service_handle = 0;
	g_hid_report_map_handle = 0;
	g_hid_info_handle = 0;
	g_hid_report_handle = 0;
	g_hid_ctrl_point_handle = 0;
	g_hid_proto_mode_handle = 0;
	g_hudi_hid_inited = false;
	g_hudi_hid_status = 0;
	g_hudi_hid_name_adv_only = false;
	g_hudi_hid_peer_valid = false;
	g_hudihid_adv_by_rf_on = false;
	g_blehidonly_skip_bredr_sdp_active = false;
	memset(&g_hudi_hid_peer_addr, 0, sizeof(g_hudi_hid_peer_addr));
	s_a2dp_connected_valid = false;
	memset(&s_a2dp_connected_peer, 0, sizeof(s_a2dp_connected_peer));
	s_a2dp_connecting_valid = false;
	memset(&s_a2dp_connecting_peer, 0, sizeof(s_a2dp_connecting_peer));
	s_avrcp_connected_valid = false;
	memset(&s_avrcp_connected_peer, 0, sizeof(s_avrcp_connected_peer));
	s_a2dp_src_connected_valid = false;
	memset(&s_a2dp_src_connected_peer, 0, sizeof(s_a2dp_src_connected_peer));
	g_pending_profile_connect = false;
	memset(&g_pending_profile_connect_addr, 0, sizeof(g_pending_profile_connect_addr));
	g_connect_pairing_pending = false;
	memset(&g_connect_pairing_addr, 0, sizeof(g_connect_pairing_addr));
	g_incoming_connection = false;
	g_outgoing_connection = false;
	memset(&g_outgoing_addr, 0, sizeof(g_outgoing_addr));
	bg_running = 0;
	g_main_done = false;
}

/* Auto loop stress state (run command sequence in detached thread). */
static bool g_cmd_loop_running = false;

// HFP Client is now initialized via bt_hfp_client_init()

// Device list for discovered devices
typedef struct RemoteDevice {
	bt_addr_t addr;
	char name[249];
	int8_t rssi;
	uint32_t cod;
	bool is_ble;
	struct RemoteDevice *next;
} RemoteDevice_t;

static RemoteDevice_t *g_device_list = NULL;

// BLE device list
typedef struct BLEDevice {
	bt_addr_t addr;
	char name[249];
	int8_t rssi;
	uint8_t *adv_data;
	size_t adv_data_len;
	struct BLEDevice *next;
} BLEDevice_t;

static BLEDevice_t *g_ble_device_list = NULL;

/** SDP handle from sdpadd for sdpremove (0 = none). */
static uint32_t g_sdp_handle = 0;

/******************************************************************************
 **  Helper Functions
 ******************************************************************************/

static void Log(const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	printf("[bt_api_test] ");
	vprintf(fmt, args);
	printf("\n");
	fflush(stdout);
	va_end(args);
}

/* Verbose hudihid settle / empty-output spam. Default off; enable: hudihid dbg 1
 * or rebuild with -DBT_API_TEST_HUDIHID_DBG=1 */
#ifndef BT_API_TEST_HUDIHID_DBG
#define BT_API_TEST_HUDIHID_DBG 0
#endif
static int g_hudihid_dbg = BT_API_TEST_HUDIHID_DBG;

static void LogHudihidDbg(const char *fmt, ...)
{
	va_list args;

	if (!g_hudihid_dbg)
		return;
	va_start(args, fmt);
	printf("[bt_api_test] ");
	vprintf(fmt, args);
	printf("\n");
	fflush(stdout);
	va_end(args);
}

static void SkipBlanks(char **p)
{
	while (**p == ' ' || **p == '\t')
		(*p)++;
}

static void GetString(char **p, char *buffer, size_t max_len)
{
	SkipBlanks(p);
	size_t i = 0;
	while (**p != 0 && **p != ' ' && **p != '\t' && i < max_len - 1) {
		buffer[i++] = **p;
		(*p)++;
	}
	buffer[i] = 0;
}

static uint32_t GetInt(char **p, int default_value)
{
	uint32_t value = 0;
	bool use_default = true;
	char *endp;

	SkipBlanks(p);

	// Check for hexadecimal prefix (0x or 0X)
	if ((**p == '0' && (*(*p + 1) == 'x' || *(*p + 1) == 'X'))) {
		// Parse as hexadecimal
		value = (uint32_t)strtol(*p, &endp, 16);
		if (endp != *p) {
			use_default = false;
			*p = endp;
		}
	} else {
		// Parse as decimal
		while ((**p) <= '9' && (**p) >= '0') {
			value = value * 10 + (**p) - '0';
			use_default = false;
			(*p)++;
		}
	}

	return use_default ? (uint32_t)default_value : value;
}

typedef struct {
	int rounds;
	int cmd_interval_ms;
	int dump_every;
	int do_exit_at_end;
	int disable_wait_ms;
	int round_wait_ms;
} cmd_loop_args_t;

static int RunConsoleCmd(const char *cmd)
{
	char cmd_buf[128];
	if (!cmd || cmd[0] == '\0')
		return -1;
	snprintf(cmd_buf, sizeof(cmd_buf), "%s", cmd);
	cmd_buf[sizeof(cmd_buf) - 1] = '\0';
	Log("[cmdloop] run: %s", cmd_buf);
	return console_run_cmd(cmd_buf);
}

static void *CmdLoopThread(void *arg)
{
	cmd_loop_args_t *cfg = (cmd_loop_args_t *)arg;
	int rounds = (cfg && cfg->rounds > 0) ? cfg->rounds : 50;
	int interval_ms = (cfg && cfg->cmd_interval_ms >= 0) ? cfg->cmd_interval_ms : 200;
	int dump_every = (cfg && cfg->dump_every > 0) ? cfg->dump_every : 10;
	int do_exit_at_end = (cfg && cfg->do_exit_at_end) ? 1 : 0;
	int disable_to_deinit_wait_ms = (cfg && cfg->disable_wait_ms >= 0) ? cfg->disable_wait_ms : 300;
	int deinit_to_next_round_wait_ms = (cfg && cfg->round_wait_ms >= 0) ? cfg->round_wait_ms : 300;
	const char *per_round_cmds[] = {
		"bt_api_test",
		"init",
		"enable",
		"dualtest BT5",
		"connlist",
		"isbleadv",
		"mem",
		"disable",
		"mem",
		"quit",
		"mem",
	};
	const int per_round_cmds_num = (int)(sizeof(per_round_cmds) / sizeof(per_round_cmds[0]));

	Log("[cmdloop] start: rounds=%d interval=%dms dump_every=%d exit_at_end=%d",
		rounds, interval_ms, dump_every, do_exit_at_end);
	RunConsoleCmd("mem");
	for (int r = 1; r <= rounds; r++) {
		Log("[cmdloop] ===== round %d/%d =====", r, rounds);
		for (int i = 0; i < per_round_cmds_num; i++) {
			RunConsoleCmd(per_round_cmds[i]);
			if (interval_ms > 0)
				usleep((useconds_t)interval_ms * 1000U);
			if (strcmp(per_round_cmds[i], "disable") == 0)
				usleep((useconds_t)disable_to_deinit_wait_ms * 1000U);
		}
		usleep((useconds_t)deinit_to_next_round_wait_ms * 1000U);
		if ((r % dump_every) == 0) {
			RunConsoleCmd("dump");
			if (interval_ms > 0)
				usleep((useconds_t)interval_ms * 1000U);
		}
	}
	Log("[cmdloop] done: rounds=%d", rounds);
	if (do_exit_at_end)
		RunConsoleCmd("exit");
	g_cmd_loop_running = false;
	if (cfg)
		free(cfg);
	return NULL;
}

/** Parse hex string (e.g. "0102FF") into buf, return byte count; max_len in bytes. */
static int ParseHexString(char **p, uint8_t *buf, size_t max_len)
{
	SkipBlanks(p);
	int n = 0;
	while (n < (int)max_len) {
		char c1 = **p;
		if (c1 == '\0' || c1 == ' ' || c1 == '\t')
			break;
		(*p)++;
		char c2 = **p;
		if (c2 == '\0' || c2 == ' ' || c2 == '\t') {
			(*p)--;
			break;
		}
		(*p)++;
		if (!isxdigit((unsigned char)c1) || !isxdigit((unsigned char)c2))
			return -1;
		unsigned v = 0;
		v = (unsigned)(isalpha((unsigned char)c1) ? (tolower((unsigned char)c1) - 'a' + 10) : (c1 - '0'));
		v = v * 16 + (unsigned)(isalpha((unsigned char)c2) ? (tolower((unsigned char)c2) - 'a' + 10) : (c2 - '0'));
		buf[n++] = (uint8_t)v;
	}
	return n;
}

/** Log first bytes of a buffer as hex (for HID/GATT write/notify debug). */
static void LogHexDumpPreview(const char *prefix, const uint8_t *data, size_t len, size_t max_show)
{
	char line[200];
	char *q = line;
	size_t cap = sizeof(line);
	size_t n = (len > max_show) ? max_show : len;
	size_t i;

	if (!data || len == 0) {
		Log("%s: (empty)", prefix);
		return;
	}
	for (i = 0; i < n; i++) {
		int w = snprintf(q, cap - (size_t)(q - line), "%02X ", data[i]);
		if (w <= 0 || (size_t)(q - line) + (size_t)w >= cap)
			break;
		q += (size_t)w;
	}
	if (len > n) {
		(void)snprintf(q, cap - (size_t)(q - line), "... +%uB", (unsigned)(len - n));
	}
	Log("%s len=%u %s", prefix, (unsigned)len, line);
}

static int GetBdAddr(const char *str, bt_addr_t *addr)
{
	uint8_t *d = addr->addr;
	char *endp;
	for (int i = 0; i < 6; i++) {
		*d++ = (uint8_t)strtol(str, &endp, 16);
		if (*endp != ':' && i != 5) {
			return -1;
		}
		if (i < 5) {
			str = endp + 1;
		}
	}
	addr->type = BT_ADDR_TYPE_PUBLIC;
	return 0;
}

static bool ReadLine(char *buffer, size_t max_len)
{
	size_t pos = 0;
	int c;

	// Clear stdin error state to prevent infinite EOF loop
	clearerr(stdin);

	while (pos < max_len - 1) {
		c = getchar();

		// Handle EOF
		if (c == EOF) {
			if (pos == 0) {
				// If we haven't read anything yet, stdin might be in a bad state
				clearerr(stdin);
				// Give stdin a moment to recover
				usleep(10000); // 10ms delay
				c = getchar();
				if (c == EOF) {
					return false;
				}
			} else {
				// EOF after reading some characters - treat as end of line
				buffer[pos] = '\0';
				printf("\n");
				return true;
			}
		}

		// Handle backspace
		if (c == '\b' || c == 127) {
			if (pos > 0) {
				pos--;
				printf("\b \b");
				fflush(stdout);
			}
			continue;
		}

		// Handle Ctrl+C
		if (c == 3) {
			printf("^C\n");
			g_main_done = true;
			return false;
		}

		// Handle Enter
		if (c == '\r' || c == '\n') {
			buffer[pos] = '\0';
			printf("\n");
			return true;
		}

		// Skip null characters
		if (c == 0) {
			continue;
		}

		// Normal character
		if (c >= 32 && c < 127) {
			buffer[pos++] = (char)c;
			putchar(c);
			fflush(stdout);
		}
	}
	buffer[pos] = 0;
	return true;
}

// Read multiple lines until empty line (single newline with no content) or EOF
static bool ReadMultiLine(char *buffer, size_t max_len)
{
	size_t pos = 0;
	int c;
	bool line_has_content = false; // Track if current line has any content

	// Clear stdin error state
	clearerr(stdin);

	while (pos < max_len - 1) {
		c = getchar();

		// Handle EOF
		if (c == EOF) {
			if (pos == 0) {
				clearerr(stdin);
				usleep(10000);
				c = getchar();
				if (c == EOF) {
					return false;
				}
			} else {
				// EOF after reading - end of input
				buffer[pos] = '\0';
				if (pos > 0) {
					printf("\n");
				}
				return true;
			}
		}

		// Handle Ctrl+C
		if (c == 3) {
			printf("^C\n");
			g_main_done = true;
			return false;
		}

		// Handle Enter/Newline
		if (c == '\r' || c == '\n') {
			// If current line has no content, this is empty line - end of multi-line input
			if (!line_has_content) {
				buffer[pos] = '\0';
				return true;
			}

			// Store newline and continue reading next line
			if (pos < max_len - 1) {
				buffer[pos++] = '\n';
				printf("\n");
			}
			line_has_content = false; // Reset for next line
			continue;
		}

		// Handle backspace (only within current line)
		if (c == '\b' || c == 127) {
			if (pos > 0 && buffer[pos - 1] != '\n') {
				pos--;
				// If we deleted the last character, reset line_has_content
				if (pos == 0 || (pos > 0 && buffer[pos - 1] == '\n')) {
					line_has_content = false;
				}
				printf("\b \b");
				fflush(stdout);
			}
			continue;
		}

		// Skip null characters
		if (c == 0) {
			continue;
		}

		// Normal character - mark line as having content
		if (c >= 32 && c < 127) {
			buffer[pos++] = (char)c;
			putchar(c);
			fflush(stdout);
			line_has_content = true;
		}
	}

	buffer[pos] = '\0';
	return true;
}

static void AddDevice(const bt_addr_t *addr, const char *name, int8_t rssi, uint32_t cod, bool is_ble)
{
	// Check if device already exists
	RemoteDevice_t *dev;
	for (dev = g_device_list; dev != NULL; dev = dev->next) {
		if (bt_addr_equal(&dev->addr, addr)) {
			// Update existing device
			strncpy(dev->name, name, sizeof(dev->name) - 1);
			dev->name[sizeof(dev->name) - 1] = 0;
			dev->rssi = rssi;
			dev->cod = cod;
			return;
		}
	}

	// Add new device
	RemoteDevice_t *new_dev = (RemoteDevice_t *)malloc(sizeof(RemoteDevice_t));
	if (new_dev == NULL) {
		Log("Failed to allocate memory for device");
		return;
	}

	new_dev->addr = *addr;
	strncpy(new_dev->name, name, sizeof(new_dev->name) - 1);
	new_dev->name[sizeof(new_dev->name) - 1] = 0;
	new_dev->rssi = rssi;
	new_dev->cod = cod;
	new_dev->is_ble = is_ble;
	new_dev->next = g_device_list;
	g_device_list = new_dev;
}

void FlushDeviceList(void)
{
	RemoteDevice_t *dev;
	while (g_device_list != NULL) {
		dev = g_device_list->next;
		free(g_device_list);
		g_device_list = dev;
	}

	BLEDevice_t *ble_dev;
	while (g_ble_device_list != NULL) {
		ble_dev = g_ble_device_list->next;
		if (g_ble_device_list->adv_data != NULL) {
			free(g_ble_device_list->adv_data);
		}
		free(g_ble_device_list);
		g_ble_device_list = ble_dev;
	}
}

static void PrintDeviceList(void)
{
	Log("=== Classic Bluetooth Devices ===");
	int count = 0;
	RemoteDevice_t *dev;
	for (dev = g_device_list; dev != NULL; dev = dev->next) {
		if (!dev->is_ble) {
			char addr_str[BT_ADDR_STR_LEN];
			bt_addr_to_string(&dev->addr, addr_str);
			Log("  [%d] %s", count++, addr_str);
			if (dev->name[0] != '\0') {
				Log("      Name: %s", dev->name);
			}
			Log("      RSSI: %d dBm, COD: 0x%06x", dev->rssi, dev->cod);
		}
	}
	if (count == 0) {
		Log("  (no devices found)");
	}

	Log("=== BLE Devices ===");
	count = 0;
	for (dev = g_device_list; dev != NULL; dev = dev->next) {
		if (dev->is_ble) {
			char addr_str[BT_ADDR_STR_LEN];
			bt_addr_to_string(&dev->addr, addr_str);
			Log("  [%d] %s", count++, addr_str);
			if (dev->name[0] != '\0') {
				Log("      Name: %s", dev->name);
			}
			Log("      RSSI: %d dBm", dev->rssi);
		}
	}
	if (count == 0) {
		Log("  (no devices found)");
	}
}

/******************************************************************************
 **  Callback Functions
 ******************************************************************************/

static void add_device_to_priority_list(const bt_addr_t *addr);
static void try_connect_priority_list(void);
static void start_classic_profiles(const bt_addr_t *addr, const char *addr_str);
static void LogClassicProfileDiag(const char *tag);
static void schedule_autoreconnect_after_bt_on(void);

/* Pure classic path (no hudihid coexist): profile connects need A2DP/HFP ready. */
static bool classic_only_autoreconnect_needs_profiles(void)
{
	if (btif_dm_get_hudihid_ios_coexist())
		return false;
	if (g_hudi_hid_inited || g_hudihid_keep_classic_on)
		return false;
	return true;
}

static bool classic_profiles_ready_for_autoreconnect(void)
{
	return g_a2dp_initialized || g_hfp_initialized || g_a2dp_src_initialized;
}
static void *autoreconnect_thread_entry(void *arg)
{
	(void)arg;
	Log("Auto-reconnect: [TRIGGER] BT ON, wait 1.5s for bonded load... enabled=%d adapter=%d list_count=%d deferred=%d",
	    g_autoreconnect_enabled ? 1 : 0, g_adapter_enabled ? 1 : 0,
	    g_autoreconnect_count, g_classic_profile_connect_deferred ? 1 : 0);
	usleep(1500000);
	if (classic_only_autoreconnect_needs_profiles() &&
	    !classic_profiles_ready_for_autoreconnect()) {
		g_autoreconnect_pending_classic_profiles = true;
		Log("Auto-reconnect: [DEFER] classic-only profiles still not ready after BT ON wait; run 'init' first");
		return NULL;
	}
	try_connect_priority_list();
	return NULL;
}

static void schedule_autoreconnect_after_bt_on(void)
{
	pthread_t tid;
	pthread_attr_t attr;

	if (!g_autoreconnect_enabled || !g_adapter_enabled)
		return;
	if (g_dualtest_suppress_enable_autoreconnect) {
		return;
	}
	if (g_classic_profile_connect_deferred) {
		return;
	}
	if (classic_only_autoreconnect_needs_profiles() &&
	    !classic_profiles_ready_for_autoreconnect()) {
		g_autoreconnect_pending_classic_profiles = true;
		return;
	}

	g_autoreconnect_pending_classic_profiles = false;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, autoreconnect_thread_entry, NULL) == 0) {
		Log("Auto-reconnect: thread started");
	} else {
		Log("Auto-reconnect: failed to create thread, run inline");
		autoreconnect_thread_entry(NULL);
	}
	pthread_attr_destroy(&attr);
}

static void maybe_release_classic_only_autoreconnect_after_init(void)
{
	if (!g_autoreconnect_pending_classic_profiles)
		return;
	if (!g_autoreconnect_enabled || !g_adapter_enabled)
		return;
	if (!classic_profiles_ready_for_autoreconnect())
		return;

	Log("Auto-reconnect: [RELEASE] classic-only profiles ready after init; start deferred reconnect");
	schedule_autoreconnect_after_bt_on();
}

static void *autoreconnect_delayed_thread_entry(void *arg)
{
	int delay_ms = (int)(intptr_t)arg;
	if (delay_ms < 0)
		delay_ms = 0;
	Log("Auto-reconnect: [DELAY] wait %dms before profile restore...", delay_ms);
	usleep((useconds_t)delay_ms * 1000);
	if (g_classic_profile_connect_deferred) {
		Log("Auto-reconnect: [DELAY] still deferred, skip");
		return NULL;
	}
	try_connect_priority_list();
	return NULL;
}

static void schedule_autoreconnect_delayed(int delay_ms)
{
	pthread_t tid;
	pthread_attr_t attr;

	if (!g_autoreconnect_enabled || !g_adapter_enabled)
		return;

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, autoreconnect_delayed_thread_entry,
			   (void *)(intptr_t)delay_ms) == 0) {
		Log("Auto-reconnect: delayed restore scheduled");
	} else {
		Log("Auto-reconnect: delayed restore thread failed");
	}
	pthread_attr_destroy(&attr);
}

static const char *BtScanModeName(bt_scan_mode_t mode)
{
	switch (mode) {
	case BT_SCAN_MODE_NONE:
		return "NONE";
	case BT_SCAN_MODE_CONNECTABLE:
		return "CONNECTABLE";
	case BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE:
		return "CONNECTABLE_DISCOVERABLE";
	default:
		return "?";
	}
}

static bool HudihidShouldEnableBleOnlyHardGate(void)
{
	return g_blehidonly_skip_bredr_sdp_active &&
	       !g_hudihid_keep_classic_on &&
	       !g_hudihid_dual_adv_flags;
}

static void HudihidRestoreClassicScanIfNeeded(void)
{
	bt_scan_mode_t mode;

	if (!g_hudihid_restore_classic_scan_after_hid)
		return;

	mode = g_hudihid_saved_classic_scan_mode;
	if (mode == BT_SCAN_MODE_NONE && g_hudihid_keep_classic_on)
		mode = BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE;

	g_hudihid_restore_classic_scan_after_hid = false;
	g_hudihid_saved_classic_scan_mode = BT_SCAN_MODE_NONE;

	(void)bt_adapter_set_scan_mode(mode);
	(void)bt_test_set_discoverable((int)mode);
	Log("hudihid: Classic scan restored: %s", BtScanModeName(mode));
}

static bool hudihid_should_gate_classic_for_ble_window(void)
{
	if (!btif_dm_get_hudihid_ios_coexist())
		return false;
	if (!g_hudihid_keep_classic_on)
		return false;
	if (!g_classic_profile_connect_deferred_by_hid)
		return false;
	/* In coexist mode, do not delay a Classic-first connection just because BLE
	 * advertising is enabled. Only serialize Classic profile startup when a real
	 * BLE GATT/SMP transaction is already active. */
	return g_hudihid_ble_gatt_active;
}

static int hudihid_get_ble_settle_timeout_ms(void)
{
	bt_addr_t bonded_classic_addr;

	memset(&bonded_classic_addr, 0, sizeof(bonded_classic_addr));
	if (hudihid_is_bonded_ble_reconnect_context(&bonded_classic_addr))
		return HUDIHID_IOS_BONDED_RECONNECT_SETTLE_TIMEOUT_MS;
	return 15000;
}

static void hudihid_get_classic_fallback_delays(bool bonded_ble_reconnect,
						 int *media_delay_ms,
						 int *hfp_delay_ms)
{
	if (!media_delay_ms || !hfp_delay_ms)
		return;

	if (bonded_ble_reconnect) {
		*media_delay_ms = HUDIHID_IOS_BONDED_RECONNECT_MEDIA_DELAY_MS;
		*hfp_delay_ms = HUDIHID_IOS_BONDED_RECONNECT_HFP_DELAY_MS;
		return;
	}

	*media_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS;
	*hfp_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS;
}

static void HudihidResumeClassicProfilesDelayed(int delay_ms)
{
	(void)delay_ms;
	bt_addr_t peer_addr;
	bt_addr_t classic_addr;
	bool have_peer = false;
	bool have_classic = false;
	char classic_addr_str[BT_ADDR_STR_LEN] = "(none)";
	bool hold_for_ble_hid = false;
	bool bonded_ble_reconnect = false;
	bt_addr_t bonded_classic_addr;
	char bonded_classic_addr_str[BT_ADDR_STR_LEN] = "(none)";
	int media_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS;
	int hfp_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS;

	if (!g_classic_profile_connect_deferred_by_hid)
		return;

	memset(&bonded_classic_addr, 0, sizeof(bonded_classic_addr));
	bonded_ble_reconnect =
		hudihid_is_bonded_ble_reconnect_context(&bonded_classic_addr);
	hudihid_get_classic_fallback_delays(bonded_ble_reconnect, &media_delay_ms,
						      &hfp_delay_ms);
	if (bonded_ble_reconnect)
		bt_addr_to_string(&bonded_classic_addr, bonded_classic_addr_str);

	if (btif_dm_get_hudihid_ios_coexist() &&
	    g_hudihid_ble_gatt_active &&
	    !g_hudihid_ble_activity_seen &&
	    !bonded_ble_reconnect) {
		hold_for_ble_hid = true;
	}

	if (hold_for_ble_hid) {
		Log("hudihid: keep Classic fallback deferred while BLE is still connected without HID activity");
		return;
	}

	if (bonded_ble_reconnect) {
		Log("hudihid: bonded BLE reconnect detected for Classic %s; release Classic fallback without waiting for new BLE HID activity",
		    bonded_classic_addr_str);
	}

	HudihidRestoreClassicScanIfNeeded();
	g_classic_profile_connect_deferred_by_hid = false;
	g_classic_profile_connect_deferred = false;
	g_hudihid_classic_resume_pending = false;
	if (!g_hudihid_keep_classic_on) {
		Log("hudihid: Classic profile connect remains disabled (classic_keep=0)");
		return;
	}
	Log("hudihid: Classic scan restored");
	if (g_hudihid_classic_profile_fallback) {
		if (bonded_ble_reconnect && !bt_addr_is_zero(&bonded_classic_addr)) {
			classic_addr = bonded_classic_addr;
			have_classic = true;
			bt_addr_to_string(&classic_addr, classic_addr_str);
		} else {
			if (g_hudi_hid_peer_valid) {
				peer_addr = g_hudi_hid_peer_addr;
				have_peer = true;
			} else if (HudiHidFindConnectedPeer(&peer_addr)) {
				have_peer = true;
			}
			if (have_peer &&
			    resolve_classic_fallback_addr(&peer_addr, &classic_addr)) {
				have_classic = true;
				bt_addr_to_string(&classic_addr, classic_addr_str);
			}
			/*
			 * Coexist: do not call resolve_classic_fallback_addr(NULL).
			 * That previously remapped BLE peers onto leftover Classic bonds.
			 */
		}
	}
	if (g_hudihid_classic_profile_fallback && have_classic) {
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(&classic_addr, addr_str);
		Log("hudihid: scheduling local Classic fallback for %s after BLE HID pairing (bonded_ble_reconnect=%d media_delay=%d hfp_delay=%d)",
		    addr_str, bonded_ble_reconnect ? 1 : 0, media_delay_ms,
		    hfp_delay_ms);
		schedule_hudihid_classic_profiles_delayed(
			&classic_addr,
			media_delay_ms,
			hfp_delay_ms);
	} else if (g_hudihid_classic_profile_fallback) {
		Log("hudihid: local Classic fallback armed, waiting for Classic peer address");
	} else {
		Log("hudihid: Classic fallback disabled");
	}
}

static void *hudihid_restore_classic_scan_fallback_thread(void *arg)
{
	int delay_ms = (int)(intptr_t)arg;
	bool have_ble = false;

	if (delay_ms < 0)
		delay_ms = 0;
	usleep((useconds_t)delay_ms * 1000U);
	if (g_hudi_hid_peer_valid)
		have_ble = true;
	if (have_ble) {
		LogHudihidDbg("hudihid: HID settle timeout");
	}
	if (g_blehidonly_skip_bredr_sdp_active &&
	    g_hudihid_ble_gatt_active &&
	    !g_hudihid_ble_activity_seen &&
	    g_hudihid_classic_resume_pending) {
		LogHudihidDbg("hudihid: BLE-only discovery still active without HID handle activity; extend settle window by %dms to avoid racing delayed phone GATT discovery",
		    HUDIHID_BLE_ONLY_DISCOVERY_GRACE_MS);
		HudihidScheduleClassicScanRestoreFallback(HUDIHID_BLE_ONLY_DISCOVERY_GRACE_MS);
		return NULL;
	}

	if (g_classic_profile_connect_deferred_by_hid && g_hudihid_classic_resume_pending) {
		LogHudihidDbg("hudihid: no BLE pairing-complete seen after HID settle timeout; restore Classic scan only");
		HudihidResumeClassicProfilesDelayed(0);
	}
	return NULL;
}

static void HudihidScheduleClassicScanRestoreFallback(int delay_ms)
{
	pthread_t tid;
	pthread_attr_t attr;

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, hudihid_restore_classic_scan_fallback_thread,
			   (void *)(intptr_t)delay_ms) != 0) {
		Log("hudihid: Classic scan restore fallback thread failed");
	}
	pthread_attr_destroy(&attr);
}

static void OnAdapterStateChanged(bt_state_t state)
{
	Log("Adapter state changed: %s", (state == BT_STATE_ON) ? "ON" : "OFF");
	g_adapter_enabled = (state == BT_STATE_ON);
	if (state == BT_STATE_ON) {
		LogClassicProfileDiag("adapter ON");
		if (!g_a2dp_initialized && !g_hfp_initialized) {
			Log("[CLASSIC_DIAG] A2DP/HFP not ready yet. For classic-only: run 'init' after ON (or 'dualtest').");
			Log("[CLASSIC_DIAG] Bare 'enable'+'discoverable' only opens ACL/pairing; phone will drop without HF/A2DP Sink SDP.");
		}
	} else {
		g_autoreconnect_pending_classic_profiles = false;
	}

	if (state == BT_STATE_ON && g_autoreconnect_enabled) {
		schedule_autoreconnect_after_bt_on();
	}
}

static void OnAdapterPropertyChanged(int property_type, const void *value)
{
	Log("Adapter property changed: type=%d", property_type);
}

static void OnDeviceFound(const bt_device_info_t *device)
{
	if (device == NULL)
		return;

	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(&device->addr, addr_str);
	Log("Device found: %s", addr_str);
	if (device->name[0] != '\0') {
		Log("  Name: %s", device->name);
	}
	Log("  RSSI: %d dBm, COD: 0x%06x", device->rssi, device->class_of_device);

	AddDevice(&device->addr, device->name, device->rssi, device->class_of_device, false);
}

// Track recent GATT connections to help identify BLE ACL connections
static bt_addr_t g_recent_gatt_addr;
static bool g_recent_gatt_connected = false;
/* Track connect-command initiated bonding to avoid duplicate create_bond calls. */
static bool g_connect_pairing_pending = false;
/* true when connection was initiated by remote phone (incoming); false = we initiated */
static bool g_incoming_connection = false;
/* Track if we initiated the ACL connection (command or autoreconnect) to distinguish from incoming. */
static bool g_outgoing_connection = false;

static bool is_classic_bonded_device(const bt_addr_t *addr)
{
	bt_bonded_device_t list[32];
	int count = 32;
	int status = bt_device_get_bonded_devices(list, &count);
	if (status != BT_STATUS_SUCCESS) {
		return false;
	}

	for (int i = 0; i < count; i++) {
		if (!bt_addr_equal(addr, &list[i].addr)) {
			continue;
		}
		/* type=0 means unknown in some stacks; treat as bonded to avoid false negatives */
		if (list[i].type == BT_DEVICE_TYPE_BREDR ||
		    list[i].type == BT_DEVICE_TYPE_DUAL ||
		    list[i].type == 0) {
			return true;
		}
	}
	return false;
}

static bool is_hudihid_confirmed_classic_addr(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];

	if (!addr)
		return false;

	if (!(g_hudi_hid_inited || g_hudihid_keep_classic_on))
		return true;

	bt_addr_to_string(addr, addr_str);
	if (!g_hudihid_classic_acl_valid) {
		Log("  hudihid Classic fallback guard: reject %s (no confirmed Classic ACL yet)",
		    addr_str);
		return false;
	}

	if (!bt_addr_equal(addr, &g_hudihid_classic_acl_addr)) {
		char classic_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(&g_hudihid_classic_acl_addr, classic_str);
		Log("  hudihid Classic fallback guard: reject %s (confirmed Classic ACL is %s)",
		    addr_str, classic_str);
		return false;
	}

	return true;
}

static bool is_hudihid_allowed_classic_profile_addr(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];

	if (!addr)
		return false;

	if (!(g_hudi_hid_inited || g_hudihid_keep_classic_on))
		return true;

	if (is_hudihid_confirmed_classic_addr(addr))
		return true;

	bt_addr_to_string(addr, addr_str);
	if (is_classic_bonded_device(addr)) {
		Log("  hudihid Classic fallback guard: allow bonded Classic/Dual identity %s without current Classic ACL",
		    addr_str);
		return true;
	}

	Log("  hudihid Classic fallback guard: reject %s (not confirmed Classic ACL or bonded Classic/Dual identity)",
	    addr_str);
	return false;
}

static bool resolve_classic_fallback_addr(const bt_addr_t *hint_addr, bt_addr_t *out_addr)
{
	bt_bonded_device_t list[32];
	int count = 32;
	int status;
	bool coexist = (btif_dm_get_hudihid_ios_coexist() != 0);

	if (!out_addr)
		return false;

	memset(out_addr, 0, sizeof(*out_addr));

	if (hint_addr && is_classic_bonded_device(hint_addr)) {
		if (!is_hudihid_allowed_classic_profile_addr(hint_addr))
			return false;
		*out_addr = *hint_addr;
		return true;
	}

	if ((g_hudi_hid_inited || g_hudihid_keep_classic_on) &&
	    g_hudihid_classic_acl_valid &&
	    is_classic_bonded_device(&g_hudihid_classic_acl_addr)) {
		/*
		 * Coexist: only accept current Classic ACL when it matches the
		 * hint identity. Never remap a BLE peer onto an unrelated ACL.
		 */
		if (coexist &&
		    (!hint_addr || !bt_addr_equal(hint_addr, &g_hudihid_classic_acl_addr)))
			; /* fall through / reject below */
		else {
			*out_addr = g_hudihid_classic_acl_addr;
			return true;
		}
	}

	/* Coexist: never pick the first BREDR/DUAL bond when hint is unmatched. */
	if (coexist)
		return false;

	status = bt_device_get_bonded_devices(list, &count);
	if (status != BT_STATUS_SUCCESS || count <= 0)
		return false;

	for (int i = 0; i < count; i++) {
		if (list[i].type == BT_DEVICE_TYPE_BREDR ||
		    list[i].type == BT_DEVICE_TYPE_DUAL ||
		    list[i].type == 0) {
			*out_addr = list[i].addr;
			return true;
		}
	}

	return false;
}

static bool hudihid_should_early_resume_from_ble_activity(const bt_addr_t *addr)
{
	bt_addr_t classic_addr;

	if (!addr)
		return false;

	if (!btif_dm_get_hudihid_ios_coexist())
		return false;

	if (!g_classic_profile_connect_deferred_by_hid ||
	    !g_hudihid_classic_resume_pending ||
	    !g_hudihid_keep_classic_on ||
	    !g_hudihid_classic_profile_fallback)
		return false;

	if (!resolve_classic_fallback_addr(addr, &classic_addr))
		return false;

	if (!is_classic_bonded_device(&classic_addr))
		return false;

	return true;
}

static void HudihidMaybeResumeClassicOnBleActivity(const bt_addr_t *addr,
						   uint16_t handle,
						   bool is_read,
						   bool is_cccd_write)
{
	char addr_str[BT_ADDR_STR_LEN];
	bool hid_activity;

	if (!hudihid_should_early_resume_from_ble_activity(addr))
		return;

	hid_activity = hudihid_is_hid_activity_handle(handle);
	if (!hid_activity)
		return;

	g_hudihid_ble_activity_seen = true;
	g_hudihid_wait_hid_attach_after_pair = false;
	if (g_hudihid_ble_activity_resume_triggered)
		return;

	g_hudihid_ble_activity_resume_triggered = true;
	bt_addr_to_string(addr, addr_str);
	Log("hudihid: HID BLE activity seen peer=%s handle=0x%04x read=%d cccd=%d; resume Classic fallback early",
	    addr_str, (unsigned)handle, is_read ? 1 : 0, is_cccd_write ? 1 : 0);
	HudihidResumeClassicProfilesDelayed(0);
}

/******************************************************************************
 **  Auto-reconnect: multi-device priority list (commercial automotive style)
 **  File format: one line per device "priority addr" (priority 1 = try first)
 **  Legacy: "addr" only line treated as priority 1
 ******************************************************************************/

static void get_autoreconnect_path(char *buf, size_t len, const char *filename)
{
	const char *base = bt_config_get_path();
	snprintf(buf, len, "%s%s", base, filename);
}

static void ensure_config_dir_exists(const char *path)
{
	char dir[256];
	size_t n = strlen(path);
	if (n >= sizeof(dir)) return;
	memcpy(dir, path, n + 1);
	for (size_t i = n; i > 0; i--) {
		if (dir[i - 1] == '/') {
			dir[i - 1] = '\0';
			if (dir[0] != '\0')
				(void)mkdir(dir, 0755);
			break;
		}
	}
}

static void save_autoreconnect_list(void)
{
	char path[256];
	get_autoreconnect_path(path, sizeof(path), AUTORECONNECT_LIST_FILENAME);
	ensure_config_dir_exists(path);
	FILE *f = fopen(path, "w");
	if (!f) {
		Log("Auto-reconnect: [SAVE] failed errno=%d", errno);
		return;
	}
	for (int i = 0; i < g_autoreconnect_count; i++) {
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(&g_autoreconnect_list[i].addr, addr_str);
		fprintf(f, "%d %s\n", g_autoreconnect_list[i].priority, addr_str);
	}
	fclose(f);
	Log("Auto-reconnect: [SAVE] %d devices -> %s", g_autoreconnect_count, path);
}

static void clear_autoreconnect_list(void)
{
	char path[256];

	g_autoreconnect_count = 0;
	save_autoreconnect_list();

	get_autoreconnect_path(path, sizeof(path), AUTORECONNECT_LEGACY_FILENAME);
	(void)unlink(path);
	Log("Auto-reconnect: [CLEAR] priority list cleared");
}

static void load_autoreconnect_list(void)
{
	char line[80];
	char path[256];
	get_autoreconnect_path(path, sizeof(path), AUTORECONNECT_LIST_FILENAME);
	FILE *f = fopen(path, "r");
	g_autoreconnect_count = 0;
	if (!f) {
		/* Migrate from legacy single-device file */
		get_autoreconnect_path(path, sizeof(path), AUTORECONNECT_LEGACY_FILENAME);
		f = fopen(path, "r");
		if (f && fgets(line, sizeof(line), f)) {
			fclose(f);
			for (size_t i = 0; i < sizeof(line); i++) {
				if (line[i] == '\n' || line[i] == '\r') line[i] = '\0';
			}
			bt_addr_t addr;
			if (bt_addr_from_string(line, &addr) == 0) {
				add_device_to_priority_list(&addr);
				(void)unlink(path);
				Log("Auto-reconnect: [LOAD] migrated 1 device from legacy %s", path);
			}
		} else if (f) {
			fclose(f);
		}
		return;
	}

	while (g_autoreconnect_count < MAX_AUTORECONNECT_DEVICES && fgets(line, sizeof(line), f)) {
		int prio = 1;
		char addr_str[BT_ADDR_STR_LEN] = {0};
		/* Trim newline */
		for (size_t i = 0; i < sizeof(line); i++) {
			if (line[i] == '\n' || line[i] == '\r') {
				line[i] = '\0';
				break;
			}
		}
		if (sscanf(line, "%d %17s", &prio, addr_str) == 2) {
			/* Format: "priority addr" */
		} else if (sscanf(line, "%17s", addr_str) == 1 && strchr(addr_str, ':') != NULL) {
			/* Legacy: "addr" only */
			prio = 1;
		} else {
			continue;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) == 0) {
			bool duplicate = false;
			for (int i = 0; i < g_autoreconnect_count; i++) {
				if (bt_addr_equal(&addr, &g_autoreconnect_list[i].addr)) {
					Log("Auto-reconnect: [LOAD] skip duplicate %s (existing prio=%d, new prio=%d)",
					    addr_str, g_autoreconnect_list[i].priority, prio);
					duplicate = true;
					break;
				}
			}
			if (!duplicate) {
				g_autoreconnect_list[g_autoreconnect_count].addr = addr;
				g_autoreconnect_list[g_autoreconnect_count].priority = prio;
				g_autoreconnect_count++;
			}
		}
	}
	fclose(f);
	if (g_autoreconnect_count > 0) {
		get_autoreconnect_path(path, sizeof(path), AUTORECONNECT_LIST_FILENAME);
		Log("Auto-reconnect: [LOAD] %d devices from %s", g_autoreconnect_count, path);
	}
}

/* Add or move device to priority 1 (most recently used) */
static void add_device_to_priority_list(const bt_addr_t *addr)
{
	int idx = -1;
	for (int i = 0; i < g_autoreconnect_count; i++) {
		if (bt_addr_equal(addr, &g_autoreconnect_list[i].addr)) {
			idx = i;
			break;
		}
	}
	if (idx >= 0) {
		/* Move to front (priority 1), shift others */
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(addr, addr_str);
		autoreconnect_entry_t tmp = g_autoreconnect_list[idx];
		for (int i = idx; i > 0; i--)
			g_autoreconnect_list[i] = g_autoreconnect_list[i - 1];
		g_autoreconnect_list[0] = tmp;
		g_autoreconnect_list[0].priority = 1;
		for (int i = 1; i < g_autoreconnect_count; i++)
			g_autoreconnect_list[i].priority = i + 1;
		Log("Auto-reconnect: [UPDATE] %s -> priority 1 (was #%d)", addr_str, idx + 1);
	} else {
		/* Add new at front */
		if (g_autoreconnect_count >= MAX_AUTORECONNECT_DEVICES) {
			/* Remove last */
			g_autoreconnect_count--;
		}
		for (int i = g_autoreconnect_count; i > 0; i--)
			g_autoreconnect_list[i] = g_autoreconnect_list[i - 1];
		g_autoreconnect_list[0].addr = *addr;
		g_autoreconnect_list[0].priority = 1;
		g_autoreconnect_count++;
		for (int i = 1; i < g_autoreconnect_count; i++)
			g_autoreconnect_list[i].priority = i + 1;
		{
			char addr_str[BT_ADDR_STR_LEN];
			bt_addr_to_string(addr, addr_str);
			Log("Auto-reconnect: [ADD] %s -> priority 1 (list=%d)", addr_str, g_autoreconnect_count);
		}
	}
	save_autoreconnect_list();
}

static void remove_device_from_priority_list(const bt_addr_t *addr)
{
	int idx = -1;
	for (int i = 0; i < g_autoreconnect_count; i++) {
		if (bt_addr_equal(addr, &g_autoreconnect_list[i].addr)) {
			idx = i;
			break;
		}
	}
	if (idx >= 0) {
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(addr, addr_str);
		for (int i = idx; i < g_autoreconnect_count - 1; i++)
			g_autoreconnect_list[i] = g_autoreconnect_list[i + 1];
		g_autoreconnect_count--;
		save_autoreconnect_list();
		Log("Auto-reconnect: [REMOVE] %s (list=%d)", addr_str, g_autoreconnect_count);
	}
}

/* Try connect to devices in priority order; return when one succeeds or all fail */
static void try_connect_priority_list(void)
{
	if (g_classic_profile_connect_deferred) {
		return;
	}
	if (classic_only_autoreconnect_needs_profiles() &&
	    !classic_profiles_ready_for_autoreconnect()) {
		g_autoreconnect_pending_classic_profiles = true;
		return;
	}

	load_autoreconnect_list();
	Log("Auto-reconnect: [START] enabled=%d list_count=%d timeout=%dms",
	    g_autoreconnect_enabled, g_autoreconnect_count, AUTORECONNECT_TRY_TIMEOUT_MS);
	if (g_autoreconnect_count == 0) {
		Log("Auto-reconnect: [ABORT] no devices in priority list");
		return;
	}
	for (int i = 0; i < g_autoreconnect_count; i++) {
		bt_addr_t *addr = &g_autoreconnect_list[i].addr;
		char addr_str[BT_ADDR_STR_LEN];
		bool connected = false;
		bt_addr_to_string(addr, addr_str);
		if (bt_device_is_connected(addr, &connected) == BT_STATUS_SUCCESS) {
			Log("Auto-reconnect: [STATE] #%d %s connected=%d confirmed_classic=%d allowed_classic=%d",
			    i + 1, addr_str, connected ? 1 : 0,
			    is_hudihid_confirmed_classic_addr(addr) ? 1 : 0,
			    is_hudihid_allowed_classic_profile_addr(addr) ? 1 : 0);
		} else {
			Log("Auto-reconnect: [STATE] #%d %s connected=? confirmed_classic=%d allowed_classic=%d",
			    i + 1, addr_str, is_hudihid_confirmed_classic_addr(addr) ? 1 : 0,
			    is_hudihid_allowed_classic_profile_addr(addr) ? 1 : 0);
		}
		if (!is_classic_bonded_device(addr)) {
			Log("Auto-reconnect: [SKIP] #%d %s (not bonded)", i + 1, addr_str);
			continue;
		}
		Log("Auto-reconnect: [TRY] #%d/%d %s (prio=%d) ...", i + 1, g_autoreconnect_count, addr_str,
		    g_autoreconnect_list[i].priority);
		/* Track this as an outgoing connection to avoid 'incoming' logic in OnDeviceConnected */
		g_outgoing_connection = true;
		g_outgoing_addr = *addr;
		/* For bonded devices, use start_classic_profiles (same as 'connect' command) instead of
		 * bt_device_connect. bt_device_connect calls create_bond which can trigger re-pairing
		 * (USER_CONFIRMATION_REQUEST) and auth failure, causing phone to not show "connected"
		 * even when A2DP works. Direct profile connect avoids this. */
		start_classic_profiles(addr, addr_str);
		usleep(AUTORECONNECT_TRY_TIMEOUT_MS * 1000);
		connected = false;
		if (bt_device_is_connected(addr, &connected) == BT_STATUS_SUCCESS && connected) {
			Log("Auto-reconnect: [OK] connected to #%d %s", i + 1, addr_str);
			return;
		}
		Log("Auto-reconnect: [TIMEOUT] #%d %s, try next", i + 1, addr_str);
	}
	Log("Auto-reconnect: [DONE] all %d devices failed", g_autoreconnect_count);
}

/* Coexist only: skip local A2DP open when A2DP itself is already up/opening.
 * Do NOT treat AVRCP-only as "A2DP up" iPhone often brings AVRCP first while
 * AVDT fails (L2CAP bad ID); local media fallback must still try bt_a2dp_connect. */
static bool hudihid_coex_should_skip_local_a2dp_open(const bt_addr_t *addr)
{
	if (!addr || !btif_dm_get_hudihid_ios_coexist())
		return false;
	if (s_a2dp_connected_valid && bt_addr_equal(addr, &s_a2dp_connected_peer))
		return true;
	if (s_a2dp_connecting_valid && bt_addr_equal(addr, &s_a2dp_connecting_peer))
		return true;
	return false;
}

static void start_classic_profiles(const bt_addr_t *addr, const char *addr_str)
{
	if (!is_hudihid_allowed_classic_profile_addr(addr)) {
		Log("  Classic profile connect skipped for %s: not an allowed Classic profile address",
		    addr_str ? addr_str : "(null)");
		return;
	}

	if (g_classic_profile_connect_deferred) {
		Log("  Classic profile connect deferred for %s", addr_str);
		if (g_outgoing_connection && bt_addr_equal(addr, &g_outgoing_addr))
			g_outgoing_connection = false;
		return;
	}

	// Car/headset device should actively initiate HFP, A2DP, AVRCP after ACL is up
	if (g_a2dp_src_initialized) {
		int src_ret = bt_a2dp_src_connect(addr);
		if (src_ret == BT_STATUS_SUCCESS) {
			Log("  A2DP Source connect initiated to %s", addr_str);
		} else {
			Log("  A2DP Source connect failed: %s", bt_get_error_string((bt_status_t)src_ret));
		}
	}
	if (g_hfp_initialized) {
		int hfp_ret = bt_hfp_client_connect(addr);
		if (hfp_ret == BT_STATUS_SUCCESS) {
			Log("  HFP connect initiated to %s", addr_str);
		} else {
			Log("  HFP connect failed: %s", bt_get_error_string((bt_status_t)hfp_ret));
		}
	}
	if (g_a2dp_initialized) {
		if (hudihid_coex_should_skip_local_a2dp_open(addr)) {
			Log("  A2DP/AVRCP connect skipped for %s (coexist: already connecting/connected)",
			    addr_str);
		} else {
			Log("[COEX_A2DP_DEBUG] app_call site=start_classic_profiles peer=%s "
			    "coexist=%d -> bt_a2dp_connect",
			    addr_str, btif_dm_get_hudihid_ios_coexist());
			int a2dp_ret = bt_a2dp_connect(addr);
			if (a2dp_ret == BT_STATUS_SUCCESS) {
				Log("  A2DP connect initiated to %s", addr_str);
			} else {
				Log("  A2DP connect failed: %s", bt_get_error_string((bt_status_t)a2dp_ret));
			}
			int avrcp_ret = bt_avrcp_connect(addr);
			if (avrcp_ret == BT_STATUS_SUCCESS) {
				Log("  AVRCP connect initiated to %s", addr_str);
			} else {
				Log("  AVRCP connect failed: %s", bt_get_error_string((bt_status_t)avrcp_ret));
			}
		}
	}
	if (!g_a2dp_initialized && !g_hfp_initialized) {
		LogClassicProfileDiag("start_classic_profiles skipped");
		Log("  NOTE: Not a missing persist flag ??run 'init' after Adapter ON (classic-only) or 'dualtest'.");
	}
}

typedef struct {
	bt_addr_t addr;
	int delay_ms;
} delayed_classic_profile_connect_t;

typedef struct {
	bt_addr_t addr;
	int media_delay_ms;
	int hfp_delay_ms;
} hudihid_classic_profile_connect_t;

static void *delayed_start_classic_profiles_thread(void *arg)
{
	delayed_classic_profile_connect_t *ctx = (delayed_classic_profile_connect_t *)arg;
	bt_addr_t addr;
	int delay_ms;
	char addr_str[BT_ADDR_STR_LEN];
	bool connected = false;

	if (!ctx)
		return NULL;

	addr = ctx->addr;
	delay_ms = ctx->delay_ms;
	free(ctx);

	bt_addr_to_string(&addr, addr_str);
	if (delay_ms < 0)
		delay_ms = 0;
	Log("  Delayed Classic profile connect for %s in %dms", addr_str, delay_ms);
	usleep((useconds_t)delay_ms * 1000U);

	if (!is_hudihid_allowed_classic_profile_addr(&addr)) {
		Log("  Delayed Classic profile connect skipped: %s is not an allowed Classic profile address",
		    addr_str);
		return NULL;
	}

	if (g_classic_profile_connect_deferred) {
		Log("  Delayed Classic profile connect skipped: still deferred for %s", addr_str);
		return NULL;
	}

	if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
		Log("  Delayed Classic profile connect skipped: ACL no longer connected for %s", addr_str);
		return NULL;
	}

	Log("  Delayed Classic profile connect: starting HFP/A2DP/AVRCP for %s", addr_str);
	start_classic_profiles(&addr, addr_str);
	return NULL;
}

static void *hudihid_start_classic_profiles_thread(void *arg)
{
	hudihid_classic_profile_connect_t *ctx = (hudihid_classic_profile_connect_t *)arg;
	bt_addr_t addr;
	int media_delay_ms;
	int hfp_delay_ms;
	char addr_str[BT_ADDR_STR_LEN];
	bool connected = false;
	int stable_wait_ms = HUDIHID_IOS_CLASSIC_ACL_STABLE_DELAY_MS;
	const int stable_poll_ms = 500;

	if (!ctx)
		return NULL;

	addr = ctx->addr;
	media_delay_ms = ctx->media_delay_ms;
	hfp_delay_ms = ctx->hfp_delay_ms;
	free(ctx);

	bt_addr_to_string(&addr, addr_str);
	if (media_delay_ms < 0)
		media_delay_ms = 0;
	if (hfp_delay_ms < media_delay_ms)
		hfp_delay_ms = media_delay_ms;

	Log("  hudihid Classic profile connect for %s: media in %dms, HFP in %dms",
	    addr_str, media_delay_ms, hfp_delay_ms);
	if (!is_hudihid_allowed_classic_profile_addr(&addr)) {
		Log("  hudihid Classic profile connect skipped: %s is not an allowed Classic profile address",
		    addr_str);
		return NULL;
	}
	usleep((useconds_t)media_delay_ms * 1000U);

	if (!is_hudihid_allowed_classic_profile_addr(&addr)) {
		Log("  hudihid Classic media connect skipped: %s is no longer an allowed Classic profile address",
		    addr_str);
		return NULL;
	}

	if (HudihidShouldHoldClassicFallback(&addr)) {
		Log("  hudihid Classic media connect skipped: iOS coexist still holding fallback for %s",
		    addr_str);
		return NULL;
	}
	if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
		Log("  hudihid Classic media connect skipped: ACL no longer connected for %s", addr_str);
		return NULL;
	}
	Log("  hudihid Classic media connect %s: ACL is up, waiting %dms for pairing/profile push to settle",
	    addr_str, stable_wait_ms);
	while (stable_wait_ms > 0) {
		usleep((useconds_t)stable_poll_ms * 1000U);
		stable_wait_ms -= stable_poll_ms;
		if (HudihidShouldHoldClassicFallback(&addr)) {
			Log("  hudihid Classic media connect skipped during settle window: iOS coexist still holding fallback for %s",
			    addr_str);
			return NULL;
		}
		connected = false;
		if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
			Log("  hudihid Classic media connect skipped during settle window: ACL dropped for %s",
			    addr_str);
			return NULL;
		}
	}

	if (g_a2dp_initialized) {
		if (hudihid_coex_should_skip_local_a2dp_open(&addr)) {
			Log("  hudihid Classic media connect skipped: A2DP already up or opening for %s "
			    "(a2dp_conn=%d a2dp_connecting=%d avrcp=%d)",
			    addr_str,
			    (s_a2dp_connected_valid && bt_addr_equal(&addr, &s_a2dp_connected_peer)) ? 1 : 0,
			    (s_a2dp_connecting_valid && bt_addr_equal(&addr, &s_a2dp_connecting_peer)) ? 1 : 0,
			    (s_avrcp_connected_valid && bt_addr_equal(&addr, &s_avrcp_connected_peer)) ? 1 : 0);
		} else {
			Log("[COEX_A2DP_DEBUG] app_call site=hudihid_media_worker peer=%s "
			    "coexist=%d avrcp=%d -> bt_a2dp_connect",
			    addr_str, btif_dm_get_hudihid_ios_coexist(),
			    (s_avrcp_connected_valid && bt_addr_equal(&addr, &s_avrcp_connected_peer)) ? 1 : 0);
			Log("  hudihid Classic media connect start: peer=%s", addr_str);
			int a2dp_ret = bt_a2dp_connect(&addr);
			Log("  hudihid A2DP connect %s: %s", addr_str,
			    a2dp_ret == BT_STATUS_SUCCESS ? "initiated" : bt_get_error_string((bt_status_t)a2dp_ret));
			/* AVRCP often already pushed by phone; only open if not connected. */
			if (!(s_avrcp_connected_valid && bt_addr_equal(&addr, &s_avrcp_connected_peer))) {
				int avrcp_ret = bt_avrcp_connect(&addr);
				Log("  hudihid AVRCP connect %s: %s", addr_str,
				    avrcp_ret == BT_STATUS_SUCCESS ? "initiated"
								  : bt_get_error_string((bt_status_t)avrcp_ret));
			}
		}
	}

	if (hfp_delay_ms > media_delay_ms)
		usleep((useconds_t)(hfp_delay_ms - media_delay_ms) * 1000U);

	if (HudihidShouldHoldClassicFallback(&addr)) {
		return NULL;
	}
	connected = false;
	if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
		return NULL;
	}
	if (s_hfp_connected_valid && bt_addr_equal(&addr, &s_hfp_connected_peer)) {
		return NULL;
	}
	/* Coexist: if phone already drives media (AVRCP) wait for peer A2DP; do not
	 * block HFP forever on a raced local A2DP that never reaches CONNECTED. */
	if (g_a2dp_initialized &&
	    !(s_avrcp_connected_valid && bt_addr_equal(&addr, &s_avrcp_connected_peer)) &&
	    (!s_a2dp_connected_valid || !bt_addr_equal(&addr, &s_a2dp_connected_peer))) {
		Log("  hudihid HFP connect skipped: A2DP not stable for %s", addr_str);
		return NULL;
	}
	if (g_hfp_initialized) {
		Log("  hudihid HFP connect start: peer=%s recent_gatt_connected=%d a2dp_valid=%d a2dp_peer_match=%d",
		    addr_str, g_recent_gatt_connected ? 1 : 0,
		    s_a2dp_connected_valid ? 1 : 0,
		    (s_a2dp_connected_valid && bt_addr_equal(&addr, &s_a2dp_connected_peer)) ? 1 : 0);
		int hfp_ret = bt_hfp_client_connect(&addr);
		Log("  hudihid HFP connect %s: %s", addr_str,
		    hfp_ret == BT_STATUS_SUCCESS ? "initiated" : bt_get_error_string((bt_status_t)hfp_ret));
	}
	return NULL;
}

static void schedule_start_classic_profiles_delayed(const bt_addr_t *addr, int delay_ms)
{
	pthread_t tid;
	pthread_attr_t attr;
	delayed_classic_profile_connect_t *ctx;

	if (!addr)
		return;

	if (!is_hudihid_allowed_classic_profile_addr(addr)) {
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(addr, addr_str);
		Log("  Delayed Classic profile connect not scheduled: %s is not an allowed Classic profile address",
		    addr_str);
		return;
	}

	ctx = (delayed_classic_profile_connect_t *)calloc(1, sizeof(*ctx));
	if (!ctx) {
		Log("  Delayed Classic profile connect: alloc failed");
		return;
	}
	ctx->addr = *addr;
	ctx->delay_ms = delay_ms;

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, delayed_start_classic_profiles_thread, ctx) != 0) {
		Log("  Delayed Classic profile connect: thread create failed");
		free(ctx);
	}
	pthread_attr_destroy(&attr);
}

static void schedule_hudihid_classic_profiles_delayed(const bt_addr_t *addr, int media_delay_ms, int hfp_delay_ms)
{
	pthread_t tid;
	pthread_attr_t attr;
	hudihid_classic_profile_connect_t *ctx;

	if (!addr)
		return;

	if (!is_hudihid_allowed_classic_profile_addr(addr)) {
		char addr_str[BT_ADDR_STR_LEN];
		bt_addr_to_string(addr, addr_str);
		Log("  hudihid Classic profile connect not scheduled: %s is not an allowed Classic profile address",
		    addr_str);
		return;
	}

	ctx = (hudihid_classic_profile_connect_t *)calloc(1, sizeof(*ctx));
	if (!ctx) {
		Log("  hudihid Classic profile connect: alloc failed");
		return;
	}
	ctx->addr = *addr;
	ctx->media_delay_ms = media_delay_ms;
	ctx->hfp_delay_ms = hfp_delay_ms;

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, hudihid_start_classic_profiles_thread, ctx) != 0) {
		Log("  hudihid Classic profile connect: thread create failed");
		free(ctx);
	}
	pthread_attr_destroy(&attr);
}

// Track devices that have failed pairing to prevent repeated pairing attempts
typedef struct {
	bt_addr_t addr;
	int failure_count;
	uint32_t last_failure_time;  // Simple counter, can be replaced with actual timestamp if needed
} pairing_failure_entry_t;

#define MAX_PAIRING_FAILURES 16
static pairing_failure_entry_t g_pairing_failures[MAX_PAIRING_FAILURES];
static int g_pairing_failure_count = 0;

static int get_pairing_failure_count(const bt_addr_t *addr)
{
	bt_addr_t state_addr;

	if (!hudihid_get_canonical_addr_for_state(addr, &state_addr))
		return 0;
	for (int i = 0; i < g_pairing_failure_count; i++) {
		if (bt_addr_equal(&state_addr, &g_pairing_failures[i].addr)) {
			return g_pairing_failures[i].failure_count;
		}
	}
	return 0;
}

// Helper function to check if a device has failed pairing recently
static bool has_pairing_failed(const bt_addr_t *addr)
{
	bt_addr_t state_addr;

	if (!hudihid_get_canonical_addr_for_state(addr, &state_addr))
		return false;
	for (int i = 0; i < g_pairing_failure_count; i++) {
		if (bt_addr_equal(&state_addr, &g_pairing_failures[i].addr)) {
			// If failed more than 2 times, don't retry automatically
			return g_pairing_failures[i].failure_count >= 2;
		}
	}
	return false;
}

// Helper function to record a pairing failure
static void record_pairing_failure(const bt_addr_t *addr)
{
	bt_addr_t state_addr;

	if (!hudihid_get_canonical_addr_for_state(addr, &state_addr))
		return;
	// Find existing entry
	for (int i = 0; i < g_pairing_failure_count; i++) {
		if (bt_addr_equal(&state_addr, &g_pairing_failures[i].addr)) {
			g_pairing_failures[i].failure_count++;
			return;
		}
	}
	
	// Add new entry if there's space
	if (g_pairing_failure_count < MAX_PAIRING_FAILURES) {
		g_pairing_failures[g_pairing_failure_count].addr = state_addr;
		g_pairing_failures[g_pairing_failure_count].failure_count = 1;
		g_pairing_failure_count++;
	}
}

// Helper function to clear pairing failure record (when pairing succeeds)
static void clear_pairing_failure(const bt_addr_t *addr)
{
	bt_addr_t state_addr;

	if (!hudihid_get_canonical_addr_for_state(addr, &state_addr))
		return;
	for (int i = 0; i < g_pairing_failure_count; i++) {
		if (bt_addr_equal(&state_addr, &g_pairing_failures[i].addr)) {
			// Remove entry by shifting remaining entries
			for (int j = i; j < g_pairing_failure_count - 1; j++) {
				g_pairing_failures[j] = g_pairing_failures[j + 1];
			}
			g_pairing_failure_count--;
			return;
		}
	}
}

static void OnDeviceConnected(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_t canonical_classic_addr;
	bt_addr_t pending_addr;
	bt_addr_to_string(addr, addr_str);

	/* Hint only: when a dual phone already has GATT, a later Classic ACL for the same
	 * addr must NOT be forced to BLE path. */
	bool gatt_hint_ble = (g_recent_gatt_connected && bt_addr_equal(addr, &g_recent_gatt_addr));

	// Check device type. We need to distinguish between pure BLE and Dual mode.
	bt_device_info_t device_info;
	int status = bt_device_get_info(addr, &device_info);
	bool is_pure_ble = (status == BT_STATUS_SUCCESS && device_info.type == BT_DEVICE_TYPE_BLE);

	/* If this ACL was preceded by a GATT/BLE connection on the same address,
	 * this is a BLE ACL link - do NOT handle it as Classic Bluetooth.
	 * BLE-only debug tools (nRF Connect, BLE Debug Assistant, etc.) appear as
	 * gatt_hint_ble=true but is_pure_ble=false (device cache not yet populated).
	 * Treating them as Classic causes SSP/SMP conflicts and may disrupt both
	 * the BLE pairing and any active Classic BT connection.
	 *
	 * Coexist exception: Dual phones often keep GATT up while a real Classic
	 * ACL arrives on the same public identity. Skipping Classic path drops
	 * A2DP/HFP. Only ignore GATT-hint for known Classic/Dual identities. */
	if (gatt_hint_ble) {
		bool coexist_classic_acl =
			btif_dm_get_hudihid_ios_coexist() &&
			!is_pure_ble &&
			(is_classic_bonded_device(addr) ||
			 (status == BT_STATUS_SUCCESS &&
			  (device_info.type == BT_DEVICE_TYPE_BREDR ||
			   device_info.type == BT_DEVICE_TYPE_DUAL)));
		if (coexist_classic_acl) {
			Log("Device ACL connected (Classic/Dual): %s (GATT-hint ignored in coexist)",
			    addr_str);
		} else {
			Log("Device ACL connected (BLE): %s (GATT-hint: skipping Classic path)", addr_str);
			return;
		}
	}
	if (is_pure_ble) {
		Log("Device ACL connected (BLE): %s", addr_str);
		return;
	}

	// This appears to be a Classic Bluetooth connection (or Dual Mode)
	Log("Device connected (Classic): %s", addr_str);
	Log("  Classic Bluetooth connection established");
	if (g_hudi_hid_inited || g_hudihid_keep_classic_on) {
		g_hudihid_classic_acl_addr = *addr;
		g_hudihid_classic_acl_valid = true;
		g_hudihid_canonical_classic_addr = *addr;
		g_hudihid_canonical_classic_valid = true;
		Log("  hudihid coexistence: confirmed Classic ACL addr=%s", addr_str);
		if (hudihid_try_resolve_canonical_classic_addr(addr, &canonical_classic_addr) ||
		    is_classic_bonded_device(addr)) {
			if (bt_addr_is_zero(&canonical_classic_addr))
				canonical_classic_addr = *addr;
			if (g_recent_gatt_connected) {
				hudihid_bind_ble_alias_to_classic(
					&g_recent_gatt_addr, &canonical_classic_addr, "classic_acl_recent_gatt");
			}
			if (!bt_addr_is_zero(&g_hudihid_last_le_addr)) {
				hudihid_bind_ble_alias_to_classic(
					&g_hudihid_last_le_addr, &canonical_classic_addr, "classic_acl_last_le");
			}
			if (g_hudi_hid_peer_valid) {
				hudihid_bind_ble_alias_to_classic(
					&g_hudi_hid_peer_addr, &canonical_classic_addr, "classic_acl_hid_peer");
			}
			if (g_hudihid_ble_gatt_active) {
				hudihid_bind_ble_alias_to_classic(
					&g_hudihid_ble_gatt_addr, &canonical_classic_addr, "classic_acl_active_gatt");
			}
		}
	}

	bool hudihid_coexist = (btif_dm_get_hudihid_ios_coexist() != 0);
	if (hudihid_coexist) {
		if (!g_hudihid_ble_gatt_active &&
		    (g_classic_profile_connect_deferred ||
		     g_classic_profile_connect_deferred_by_hid ||
		     g_hudihid_classic_resume_pending)) {
			g_classic_profile_connect_deferred = false;
			g_classic_profile_connect_deferred_by_hid = false;
			g_hudihid_classic_resume_pending = false;
			Log("  hudihid coexistence: Classic arrived before BLE GATT; release initial BLE-first hold and use Classic-first startup");
		}
		Log("  hudihid coexistence: not adding Classic ACL to auto-reconnect yet");
	} else {
		add_device_to_priority_list(addr);
	}

	/* Check if we initiated this ACL connection. */
	bool is_outgoing = (g_outgoing_connection && bt_addr_equal(addr, &g_outgoing_addr));
	if (is_outgoing) {
		g_outgoing_connection = false;
	}

	/* For first-time connections, pair first and start profiles after successful bonding.
	 * This avoids racing profile security with ongoing SSP and improves Android/iPhone compatibility. */
	bool classic_bonded = is_classic_bonded_device(addr);
	if (!classic_bonded) {
		/* If pairing was already initiated by 'connect' command (create_bond),
		 * we just wait for OnPairingComplete. Do not call delete_bond again
		 * (already done in DoConnect). */
		if (g_connect_pairing_pending && bt_addr_equal(addr, &g_connect_pairing_addr)) {
			Log("  Pairing already in progress (from 'connect' command), waiting for completion...");
			hudihid_get_canonical_addr_for_state(addr, &pending_addr);
			g_pending_profile_connect_addr = pending_addr;
			g_pending_profile_connect = true;
			g_connect_pairing_pending = false;
			return;
		}

		/* Passive/incoming connection: phone initiated the ACL.
		 * The BT stack drives SSP automatically (IO_CAPABILITY_REQUEST /
		 * USER_CONFIRMATION_REQUEST). We must NOT call bt_classic_start_pairing
		 * here or we race with ongoing SSP -> BTM_SecBond "already busy"
		 * -> Authentication failure (status=9).
		 *
		 * After pairing, let the phone push A2DP/HFP by itself.
		 * Calling start_classic_profiles causes SDP timeout on iPhone. */
		Log("  Incoming connection: waiting for SSP; local Classic fallback will start after pairing if enabled.");
		hudihid_get_canonical_addr_for_state(addr, &pending_addr);
		g_pending_profile_connect_addr = pending_addr;
		g_pending_profile_connect = true;
		g_incoming_connection = true;
		if (hudihid_should_gate_classic_for_ble_window()) {
			int settle_timeout_ms = hudihid_get_ble_settle_timeout_ms();
			g_hudihid_classic_resume_pending = true;
			Log("  hudihid coexistence: BLE GATT/SMP already active; hold local Classic fallback until HID activity or timeout");
			Log("  hudihid coexistence: schedule Classic gate timeout=%dms", settle_timeout_ms);
			HudihidScheduleClassicScanRestoreFallback(settle_timeout_ms);
		}
		return;
	}

	/* It's a bonded device. If the connection was initiated by the phone (incoming),
	 * do NOT start profiles here. iPhone usually pushes A2DP/HFP itself.
	 * Initiating SDP from our side now can collide with ongoing SSP/encryption
	 * if the phone decides to re-authenticate (common with iPhone). */
	if (!is_outgoing) {
		Log("  Incoming connection from bonded device: local fallback policy active.");
		if (hudihid_coexist) {
			if (hudihid_should_gate_classic_for_ble_window()) {
				int settle_timeout_ms = hudihid_get_ble_settle_timeout_ms();
				g_hudihid_classic_resume_pending = true;
				Log("  hudihid coexistence: bonded Classic ACL accepted while BLE GATT/SMP is active; suppress local Classic fallback for now");
				Log("  hudihid coexistence: hold Classic profile scheduling until HID activity or timeout");
				Log("  hudihid coexistence: schedule Classic gate timeout=%dms", settle_timeout_ms);
				HudihidScheduleClassicScanRestoreFallback(settle_timeout_ms);
				g_incoming_connection = true;
				hudihid_get_canonical_addr_for_state(addr, &pending_addr);
				g_pending_profile_connect_addr = pending_addr;
				g_pending_profile_connect = true;
			} else if (g_hudihid_classic_profile_fallback) {
				int media_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS;
				int hfp_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS;
				hudihid_get_classic_fallback_delays(false, &media_delay_ms,
							      &hfp_delay_ms);
				Log("  hudihid coexistence: bonded Classic ACL accepted; use local fallback instead of waiting for phone push");
				Log("  hudihid coexistence: do not delete bond on active ACL because iOS shares identity with BLE");
				/* This path already has an explicit local fallback schedule.
				 * Do not leave the same addr marked as pending, or the delayed
				 * fallback worker will treat it as a hold condition and abort. */
				g_classic_profile_connect_deferred = false;
				g_classic_profile_connect_deferred_by_hid = false;
				g_hudihid_classic_resume_pending = false;
				HudihidRestoreClassicScanIfNeeded();
				g_incoming_connection = false;
				g_pending_profile_connect = false;
				Log("  hudihid coexistence: schedule local profile fallback after ACL settle %dms + media %dms, HFP in %dms",
				    HUDIHID_IOS_CLASSIC_ACL_STABLE_DELAY_MS,
				    media_delay_ms,
				    hfp_delay_ms);
				schedule_hudihid_classic_profiles_delayed(
					addr, media_delay_ms,
					hfp_delay_ms);
			} else {
				/* No local fallback. Keep the incoming/pending state so a later
				 * pairing completion can still drive the usual path if needed. */
				g_incoming_connection = true;
				hudihid_get_canonical_addr_for_state(addr, &pending_addr);
				g_pending_profile_connect_addr = pending_addr;
				g_pending_profile_connect = true;
				Log("  hudihid coexistence: local profile fallback disabled; wait for iPhone UI/system to push Classic profiles");
			}
		} else {
			/* Non-coexist path still relies on the delayed generic start path. */
			g_incoming_connection = true;
			hudihid_get_canonical_addr_for_state(addr, &pending_addr);
			g_pending_profile_connect_addr = pending_addr;
			g_pending_profile_connect = true;
			Log("  (Will delay our profile connect to avoid SDP/security collisions)");
			schedule_start_classic_profiles_delayed(addr, 6000);
		}
		return;
	}

	/* If authentication has already failed on this address, do not auto-start
	 * profiles here; otherwise repeated HFP/A2DP attempts can trigger endless
	 * reconnect/pairing-failed loops (especially with iPhone). */
	int classic_failures = get_pairing_failure_count(addr);
	if (classic_failures > 0) {
		Log("  Skip auto profile connect: previous pairing/auth failed %d time(s)", classic_failures);
		Log("  Please run 'pair %s' (or 'unbond %s' on both sides, then pair) and retry.", addr_str, addr_str);
		return;
	}

	start_classic_profiles(addr, addr_str);
}

static void OnDeviceDisconnected(const bt_addr_t *addr, int reason)
{
	char addr_str[BT_ADDR_STR_LEN];
	char anchor_addr_str[BT_ADDR_STR_LEN] = "(none)";
	bool stack_connected = false;
	int stack_query_status;
	bt_addr_to_string(addr, addr_str);
	Log("Device disconnected: %s, reason=%d", addr_str, reason);

	if (g_hudihid_classic_acl_valid &&
	    bt_addr_equal(addr, &g_hudihid_classic_acl_addr)) {
		g_hudihid_classic_acl_valid = false;
		if (g_hudihid_canonical_classic_valid)
			bt_addr_to_string(&g_hudihid_canonical_classic_addr, anchor_addr_str);
		Log("  hudihid coexistence: cleared confirmed Classic ACL addr=%s (session anchor retained=%d anchor=%s)",
		    addr_str, g_hudihid_canonical_classic_valid ? 1 : 0,
		    g_hudihid_canonical_classic_valid ? anchor_addr_str : "(none)");
	}

	if (g_pending_profile_connect && bt_addr_equal(addr, &g_pending_profile_connect_addr)) {
		g_pending_profile_connect = false;
	}
	if (g_connect_pairing_pending && bt_addr_equal(addr, &g_connect_pairing_addr)) {
		g_connect_pairing_pending = false;
	}

	// Common disconnect reasons:
	// 0x08 = Connection timeout (reason=8)
	// 0x13 = Connection timeout / Remote user terminated (reason=19)
	// 0x16 = Connection terminated by local host (reason=22)
	if (reason == 8 || reason == 19) {
		Log("  Connection timeout - this may happen if no services are active");
		Log("  Try running 'init' before connecting to initialize A2DP/HFP profiles");
	}
}

static void OnDiscoveryStateChanged(bool discovering)
{
	Log("Discovery state: %s", discovering ? "STARTED" : "STOPPED");
}

static void OnPairingRequest(const bt_addr_t *addr, bt_pairing_type_t type, uint32_t passkey, bt_io_cap_t io_cap)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_device_info_t device_info;
	bt_addr_t canonical_classic_addr;
	int status = BT_STATUS_SUCCESS;
	bt_addr_to_string(addr, addr_str);
	Log("Pairing request from %s, type=%d, passkey=%u, io_cap=%d", addr_str, type, passkey, io_cap);
	Log("[BLE_PAIRING_TRACE] main OnPairingRequest addr=%s type=%d passkey=%u io_cap=%d", addr_str, type, passkey, io_cap);

	if (hudihid_alias_bind_enabled() &&
	    bt_device_get_info(addr, &device_info) == BT_STATUS_SUCCESS &&
	    device_info.type == BT_DEVICE_TYPE_BLE) {
		g_hudihid_last_le_addr = *addr;
		Log("  hudihid coexistence: pairing request arrived on BLE path via unified callback");
		if (hudihid_try_resolve_canonical_classic_addr(addr, &canonical_classic_addr)) {
			hudihid_bind_ble_alias_to_classic(addr, &canonical_classic_addr,
							 "unified_pairing_request");
		} else {
			Log("  hudihid coexistence: no canonical Classic addr resolved yet for BLE pairing request");
		}
		if (type == BT_PAIRING_TYPE_SSP_NUMERIC_COMPARISON) {
			Log("  hudihid coexistence: BLE Numeric Comparison, confirm on BLE path");
			status = bt_ble_confirm_pairing(addr, true);
		} else if (type == BT_PAIRING_TYPE_SSP_JUST_WORKS) {
			Log("  hudihid coexistence: BLE Just Works, accept on BLE path");
			status = bt_ble_accept_pairing(addr, true);
		} else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_ENTRY) {
			if (passkey > 0 && passkey <= 999999) {
				Log("  hudihid coexistence: BLE passkey reply %u", passkey);
				status = bt_ble_input_passkey(addr, passkey);
			} else {
				Log("  hudihid coexistence: BLE passkey entry required for %s", addr_str);
				status = BT_STATUS_SUCCESS;
			}
		} else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_NOTIFICATION) {
			Log("  hudihid coexistence: BLE passkey notification %06u", passkey);
			status = BT_STATUS_SUCCESS;
		} else {
			Log("  hudihid coexistence: BLE pairing type %d fallback -> accept on BLE path", type);
			status = bt_ble_accept_pairing(addr, true);
		}
		if (status != BT_STATUS_SUCCESS) {
			Log("  hudihid coexistence: BLE reply failed status=%d (%s)",
			    status, bt_get_error_string((bt_status_t)status));
		}
		return;
	}

	// Auto-handle pairing requests for Classic Bluetooth
	// OnPairingRequest is specifically for Classic Bluetooth pairing (registered via bt_classic_register_pairing_callbacks)
	if (type == BT_PAIRING_TYPE_SSP_NUMERIC_COMPARISON) {
		/* Numeric Comparison is replied immediately in bt_classic_pairing.cc
		 * to avoid Android timeout. If phone still fails, try 'io 3' for JustWorks. */
		Log("  Numeric Comparison pairing (passkey=%u) - API wrapper auto-confirms", passkey);
		Log("  If phone shows code, please tap 'Pair' promptly on phone screen.");
	} else if (type == BT_PAIRING_TYPE_SSP_JUST_WORKS) {
		/* Just Works consent is also handled by stack fast-reply. */
		Log("  Just Works pairing request - API wrapper auto-accepts");
	} else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_ENTRY) {
		/* Some stacks may provide passkey=0 in request callback and ask app to input later. */
		if (passkey > 0 && passkey <= 999999) {
			Log("  Auto-inputting passkey: %u", passkey);
			int status = bt_classic_passkey_reply(addr, true, passkey);
			if (status == BT_STATUS_SUCCESS) {
				Log("  ?? Passkey input sent");
			} else {
				Log("  WARNING: Failed to input passkey (status=%d)", status);
			}
		} else {
			Log("  Passkey entry required. Use command: passkey %s <6-digit-code>", addr_str);
		}
	} else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_NOTIFICATION) {
		Log("  Passkey notification: %06u (enter this on the peer if prompted)", passkey);
	} else {
		Log("  Pairing type %d not auto-handled; waiting for stack/user flow", type);
	}
}

static void OnClassicPasskeyRequest(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("Classic passkey input required from %s", addr_str);
	Log("  Use command: passkey %s <6-digit-code>", addr_str);
}

static void OnPairingComplete(const bt_addr_t *addr, bool success, int reason)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);

	if (success) {
		Log("Pairing SUCCESS: %s", addr_str);
		clear_pairing_failure(addr);
	} else if (reason == 0) {
		/* status == BT_STATUS_SUCCESS but success == false means state is NONE */
		Log("Bond REMOVED for %s", addr_str);
		if (g_hudi_hid_inited || g_hudihid_keep_classic_on) {
			remove_device_from_priority_list(addr);
			Log("  hudihid coexistence: removed %s from Classic auto-reconnect list", addr_str);
		}
	} else {
		Log("Pairing FAILED: %s", addr_str);
		record_pairing_failure(addr);
		if (g_hudi_hid_inited || g_hudihid_keep_classic_on) {
			remove_device_from_priority_list(addr);
			Log("  hudihid coexistence: removed %s from Classic auto-reconnect list after auth failure", addr_str);
		}
	}

	if (!success && reason != 0) {
		Log("  reason: %d (%s)", reason, bt_get_error_string((bt_status_t)reason));
		if (reason == 9 || reason == 5) { /* BT_STATUS_AUTH_FAILURE or HCI_ERR_AUTH_FAILURE */
			Log("  HINT: Authentication failed. Please ensure you have 'Forgotten' this device on YOUR PHONE'S Bluetooth settings before retrying.");
		}
	}

	if (g_connect_pairing_pending && bt_addr_equal(addr, &g_connect_pairing_addr)) {
		g_connect_pairing_pending = false;
	}

	if (g_pending_profile_connect && bt_addr_equal(addr, &g_pending_profile_connect_addr)) {
		g_pending_profile_connect = false;
		bool was_incoming = g_incoming_connection;
		g_incoming_connection = false;
		if (success) {
			bool connected = false;
			if (bt_device_is_connected(addr, &connected) == BT_STATUS_SUCCESS && connected) {
				if (was_incoming) {
					Log("  Pairing completed (incoming).");
					if (g_hudi_hid_inited || g_hudihid_keep_classic_on) {
						if (hudihid_should_gate_classic_for_ble_window()) {
							int settle_timeout_ms = hudihid_get_ble_settle_timeout_ms();
							g_hudihid_classic_resume_pending = true;
							Log("  hudihid coexistence: clean Classic pairing complete while BLE GATT/SMP is active");
							Log("  hudihid coexistence: suppress Classic fallback until HID activity or timeout");
							Log("  hudihid coexistence: schedule Classic gate timeout=%dms", settle_timeout_ms);
							HudihidScheduleClassicScanRestoreFallback(settle_timeout_ms);
						} else {
							Log("  hudihid coexistence: clean Classic pairing complete; local fallback will drive profiles");
						}
						add_device_to_priority_list(addr);
						if (!hudihid_should_gate_classic_for_ble_window() &&
						    g_hudihid_classic_profile_fallback) {
							int media_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS;
							int hfp_delay_ms = HUDIHID_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS;
							hudihid_get_classic_fallback_delays(false, &media_delay_ms,
								      &hfp_delay_ms);
							schedule_hudihid_classic_profiles_delayed(
								addr,
								media_delay_ms,
								hfp_delay_ms);
						}
					}
				} else {
					Log("  Pairing completed successfully, waiting for link stability...");
					/* Wait a bit (500ms) after encryption is enabled before starting profiles.
					 * This prevents potential race conditions on some Android phones where
					 * SDP/Profile connect fails if initiated too quickly after bonding. */
					usleep(500000);
					Log("  Starting classic profiles now...");
					start_classic_profiles(addr, addr_str);
				}
			} else {
				Log("  Pairing completed but ACL not connected, skip auto profile connect");
			}
		} else {
			Log("  Pairing failed, skip profile auto-connect");
		}
	}
}

// BLE callbacks
static void OnBLEDeviceFound(const bt_ble_device_info_t *device)
{
	if (device == NULL)
		return;

	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(&device->addr, addr_str);
	Log("BLE device found: %s (%s)", addr_str,
	    device->addr.type == BT_ADDR_TYPE_PUBLIC ? "Public" : "Random");
	if (device->name[0] != '\0') {
		Log("  Name: %s", device->name);
	}
	Log("  RSSI: %d dBm", device->rssi);
	if (device->service_uuid_count > 0) {
		Log("  Services: %d", device->service_uuid_count);
	}

	// Add to device list
	RemoteDevice_t *new_dev = (RemoteDevice_t *)malloc(sizeof(RemoteDevice_t));
	if (new_dev == NULL) {
		Log("Failed to allocate memory for BLE device");
		return;
	}

	new_dev->addr = device->addr;
	strncpy(new_dev->name, device->name, sizeof(new_dev->name) - 1);
	new_dev->name[sizeof(new_dev->name) - 1] = 0;
	new_dev->rssi = device->rssi;
	new_dev->cod = 0;
	new_dev->is_ble = true;
	new_dev->next = g_device_list;
	g_device_list = new_dev;
}

static void OnBLEScanStateChanged(bool scanning)
{
	Log("BLE scan state: %s", scanning ? "STARTED" : "STOPPED");
}

static void OnBLEPasskeyRequest(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("BLE passkey request from %s", addr_str);
	Log("  Note: Passkey should be displayed on phone");
	Log("  For auto-pairing, passkey may be handled by OnPairingRequest callback");
	Log("  To manually input passkey, use command: passkey %s <6-digit-code>", addr_str);
	Log("  Example: passkey %s 123456", addr_str);
}

static void OnBLEPairingRequest(const bt_addr_t *addr, bt_io_cap_t io_cap)
{
	/* Respond immediately to avoid SMP_RSP_TIMEOUT; stack waits for app to call bt_ble_accept_pairing.
	 * Do NOT skip or delay based on has_pairing_failed(addr): we clear failure on GATT connect
	 * so each new connection gets one automatic accept. */
	bt_addr_t canonical_classic_addr;
	char addr_str[BT_ADDR_STR_LEN];
	int status;

	g_hudihid_last_le_addr = *addr;
	bt_addr_to_string(addr, addr_str);
	Log("BLE pairing request from %s, IO cap=%d", addr_str, io_cap);
	if (hudihid_try_resolve_canonical_classic_addr(addr, &canonical_classic_addr)) {
		hudihid_bind_ble_alias_to_classic(addr, &canonical_classic_addr,
						 "ble_pairing_request");
	}

	status = bt_ble_accept_pairing(addr, true);
	if (status == BT_STATUS_SUCCESS) {
		Log("  Pairing request accepted (responded immediately to avoid SMP timeout)");
	} else {
		Log("  WARNING: Failed to accept pairing: %s", bt_get_error_string(status));
	}
}

/* BLE pairing complete: may be called twice when bond fails after SMP success ??
 * 1) From BLE path with status=0 (SUCCESS); 2) From bond_state_changed(FAIL) with status=1.
 * Final bond state is decided by bond_state_changed; status=1 often means bond storage failed (e.g. read-only FS). */
static void OnBLEPairingComplete(const bt_addr_t *addr, int status)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_t canonical_classic_addr;
	g_hudihid_last_le_addr = *addr;
	bt_addr_to_string(addr, addr_str);
	Log("BLE pairing %s: %s", (status == 0) ? "SUCCESS" : "FAILED", addr_str);
	if (hudihid_try_resolve_canonical_classic_addr(addr, &canonical_classic_addr)) {
		hudihid_bind_ble_alias_to_classic(addr, &canonical_classic_addr,
						 "ble_pairing_complete");
	}
	if (g_bletest_simple_active && bt_addr_equal(addr, &g_bletest_pair_addr)) {
		g_bletest_pairing_started = false;
		Log("bletest: BLE pairing complete callback status=%d", status);
	}
	if (status == 0) {
		g_hudi_hid_peer_addr = *addr;
		g_hudi_hid_peer_valid = true;
		g_hudi_hid_status = 1;
		g_hudihid_wait_hid_attach_after_pair = true;
		Log("  ?? Device is now bonded and paired");
		Log("  Bonding information will be saved for future connections");
		/* HBT conn cache does not pull SMP state from stack; set so bleconninfo/status_get show sec>=2. */
		if (bt_ble_set_security_level(addr, BT_BLE_SECURITY_LEVEL_2) == BT_STATUS_SUCCESS) {
			Log("  (conn cache) security_level set to ENCRYPTED(2) for this peer");
		}
		uint8_t role = BT_BLE_LINK_ROLE_UNKNOWN;
		if (bt_ble_get_link_role(addr, &role) == 0) {
			Log("  Link role: %s (role=%u)",
			    role == BT_BLE_LINK_ROLE_CENTRAL ? "Central" :
			    role == BT_BLE_LINK_ROLE_PERIPHERAL ? "Peripheral" : "Unknown",
			    (unsigned)role);
		} else {
			Log("  Link role: (get failed, not connected?)");
		}
		// Clear any previous pairing failure records
		clear_pairing_failure(addr);
		if (g_hudi_hid_inited || g_blehidonly_skip_bredr_sdp_active || g_hudihid_adv_by_rf_on) {
			Log("  Nova/Huawei: BLE bond done; HID input is NOT auto-bound yet.");
			Log("  On phone: Bluetooth -> device info -> tap \"Input device\" to finish HID connect.");
			Log("  After that, expect GATTS READ/WRITE on HID (0x1812); then hudihid msg_set works.");
		}
		if (g_classic_profile_connect_deferred_by_hid) {
			if (g_hudihid_ble_activity_seen) {
				HudihidResumeClassicProfilesDelayed(3000);
			} else {
				Log("  hudihid: BLE pairing complete but no HID activity yet; keep Classic fallback deferred in first-pair window");
			}
		} else if (g_hudi_hid_inited) {
			HudihidRestoreClassicScanIfNeeded();
		}
	} else {
		Log("  ?? Pairing failed, device will remain 'Not Bonded'");
		Log("  Status code: %d", status);
		// Record pairing failure to prevent repeated automatic attempts
		record_pairing_failure(addr);
		char addr_str2[BT_ADDR_STR_LEN];
		bt_addr_to_string(addr, addr_str2);
		Log("  Note: After multiple failures, auto-pair is limited until next connection.");
		Log("  Reconnecting (disconnect then connect again) gives one fresh auto-pair chance.");
		Log("  To retry pairing manually now, use command: blepair %s", addr_str2);
	}
}

static void OnBLEAdvStateChanged(bool advertising)
{
	g_ble_advertising = advertising;
	Log("BLE advertising state: %s", advertising ? "STARTED" : "STOPPED");
	if (advertising) {
		Log("  Device is now discoverable and connectable via BLE");
		Log("  Other devices can scan and connect to this device");
	}
}

static bool HudihidOwnsBleAdvertising(void)
{
	return g_hudi_hid_inited || g_hudihid_adv_by_rf_on ||
	       g_blehidonly_skip_bredr_sdp_active;
}

static void *HudihidStopAdvertisingThread(void *arg)
{
	bt_addr_t *addr = (bt_addr_t *)arg;
	char addr_str[BT_ADDR_STR_LEN];
	int status;

	if (!addr)
		return NULL;

	/* Keep GATT/SMP callbacks hot; stop advertising outside the stack callback. */
	usleep(1000);
	bt_addr_to_string(addr, addr_str);
	if (!g_hudihid_adv_paused_for_connection || !g_hudihid_ble_gatt_active) {
		Log("hudihid: async stop advertising skipped for %s because BLE connection pause is no longer active paused=%d gatt_active=%d",
		    addr_str, g_hudihid_adv_paused_for_connection ? 1 : 0,
		    g_hudihid_ble_gatt_active ? 1 : 0);
		free(addr);
		return NULL;
	}
	if (!HudihidOwnsBleAdvertising()) {
		Log("hudihid: async stop advertising skipped for %s because owner is inactive", addr_str);
		free(addr);
		return NULL;
	}
	if (!g_ble_advertising) {
		Log("hudihid: async stop advertising skipped for %s because advertising already stopped", addr_str);
		free(addr);
		return NULL;
	}

	status = bt_ble_stop_advertising();
	Log("hudihid: async stop advertising after BLE connect %s status=%d owner rf_on=%d bleonly=%d hid_inited=%d",
	    addr_str, status, g_hudihid_adv_by_rf_on ? 1 : 0,
	    g_blehidonly_skip_bredr_sdp_active ? 1 : 0,
	    g_hudi_hid_inited ? 1 : 0);
	free(addr);
	return NULL;
}

static void *HudihidRestoreAdvertisingThread(void *arg)
{
	bt_addr_t *addr = (bt_addr_t *)arg;
	char addr_str[BT_ADDR_STR_LEN];
	int status = BT_STATUS_FAIL;
	int attempt;

	if (!addr)
		return NULL;

	/* Same as stop path: do not block GATT/SMP disconnect callbacks on main thread. */
	usleep(1500000);
	bt_addr_to_string(addr, addr_str);

	if (!g_hudihid_adv_paused_for_connection) {
		free(addr);
		return NULL;
	}
	if (!HudihidOwnsBleAdvertising()) {
		g_hudihid_adv_paused_for_connection = false;
		free(addr);
		return NULL;
	}
	if (g_hudihid_ble_gatt_active) {
		Log("hudihid: async restore advertising skipped for %s because BLE reconnected", addr_str);
		free(addr);
		return NULL;
	}
	if (g_ble_advertising) {
		g_hudihid_adv_paused_for_connection = false;
		free(addr);
		return NULL;
	}

	for (attempt = 0; attempt < 3; attempt++) {
		if (attempt > 0) {
			(void)bt_ble_reset_advertiser();
			usleep((useconds_t)(500000 * attempt));
		}
		status = HudihidStartBleAdvertisingForHid(g_hudi_hid_disc_type);
		if (status == BT_STATUS_SUCCESS)
			break;
	}

	if (status == BT_STATUS_SUCCESS) {
		g_hudihid_adv_by_rf_on = true;
		g_hudihid_adv_paused_for_connection = false;
	}
	Log("hudihid: BLE disconnected %s; restore advertising status=%d disc_type=%d rf_on=%d bleonly=%d hid_inited=%d",
	    addr_str, status, g_hudi_hid_disc_type,
	    g_hudihid_adv_by_rf_on ? 1 : 0,
	    g_blehidonly_skip_bredr_sdp_active ? 1 : 0,
	    g_hudi_hid_inited ? 1 : 0);
	free(addr);
	return NULL;
}

static void HudihidStopAdvertisingAfterBleConnect(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_t *thread_addr;
	pthread_t tid;
	pthread_attr_t attr;

	if (!HudihidOwnsBleAdvertising())
		return;

	bt_addr_to_string(addr, addr_str);
	if (!g_ble_advertising) {
		g_hudihid_adv_paused_for_connection = true;
		Log("hudihid: BLE connected %s; advertising already stopped (owner rf_on=%d bleonly=%d hid_inited=%d paused=%d)",
		    addr_str, g_hudihid_adv_by_rf_on ? 1 : 0,
		    g_blehidonly_skip_bredr_sdp_active ? 1 : 0,
		    g_hudi_hid_inited ? 1 : 0,
		    g_hudihid_adv_paused_for_connection ? 1 : 0);
		return;
	}

	g_hudihid_adv_paused_for_connection = true;
	thread_addr = (bt_addr_t *)calloc(1, sizeof(*thread_addr));
	if (!thread_addr) {
		Log("hudihid: BLE connected %s; async stop advertising alloc failed", addr_str);
		return;
	}
	*thread_addr = *addr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, HudihidStopAdvertisingThread, thread_addr) != 0) {
		Log("hudihid: BLE connected %s; async stop advertising thread create failed", addr_str);
		free(thread_addr);
	} else {
		Log("hudihid: BLE connected %s; scheduled async advertising stop owner rf_on=%d bleonly=%d hid_inited=%d",
		    addr_str, g_hudihid_adv_by_rf_on ? 1 : 0,
		    g_blehidonly_skip_bredr_sdp_active ? 1 : 0,
		    g_hudi_hid_inited ? 1 : 0);
	}
	pthread_attr_destroy(&attr);
}

static void HudihidRestoreAdvertisingAfterBleDisconnect(const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_t *thread_addr;
	pthread_t tid;
	pthread_attr_t attr;

	if (!g_hudihid_adv_paused_for_connection)
		return;

	bt_addr_to_string(addr, addr_str);
	if (!HudihidOwnsBleAdvertising()) {
		Log("hudihid: BLE disconnected %s; keep advertising stopped because owner is inactive", addr_str);
		g_hudihid_adv_paused_for_connection = false;
		return;
	}

	if (g_ble_advertising) {
		Log("hudihid: BLE disconnected %s; advertising already restored", addr_str);
		g_hudihid_adv_paused_for_connection = false;
		return;
	}

	thread_addr = (bt_addr_t *)calloc(1, sizeof(*thread_addr));
	if (!thread_addr) {
		Log("hudihid: BLE disconnected %s; async restore advertising alloc failed", addr_str);
		return;
	}
	*thread_addr = *addr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, HudihidRestoreAdvertisingThread, thread_addr) != 0) {
		Log("hudihid: BLE disconnected %s; async restore advertising thread create failed", addr_str);
		free(thread_addr);
	} else {
		Log("hudihid: BLE disconnected %s; scheduled async advertising restore", addr_str);
	}
	pthread_attr_destroy(&attr);
}
static void *BletestStartPairingThread(void *arg)
{
	bt_addr_t *addr = (bt_addr_t *)arg;
	char addr_str[BT_ADDR_STR_LEN];
	int status;

	if (!addr)
		return NULL;

	usleep(300000);
	bt_addr_to_string(addr, addr_str);
	if (!g_bletest_simple_active || !g_bletest_pair_on_connect) {
		Log("bletest: skip auto BLE pairing for %s because simple mode is inactive", addr_str);
		free(addr);
		return NULL;
	}
	if (!g_bletest_peer_connected || !bt_addr_equal(addr, &g_bletest_pair_addr)) {
		Log("bletest: skip auto BLE pairing for %s because peer is no longer connected", addr_str);
		g_bletest_pairing_started = false;
		free(addr);
		return NULL;
	}

	clear_pairing_failure(addr);
	status = bt_ble_start_pairing(addr);
	if (status == BT_STATUS_SUCCESS) {
		Log("bletest: BLE pairing initiated automatically for %s", addr_str);
	} else if (status == BT_STATUS_BUSY) {
		Log("bletest: BLE pairing already in progress for %s", addr_str);
	} else {
		Log("bletest: failed to start BLE pairing for %s: %s", addr_str, bt_get_error_string(status));
		g_bletest_pairing_started = false;
	}
	free(addr);
	return NULL;
}

static void BletestStartPairingAfterConnect(const bt_addr_t *addr)
{
	bt_addr_t *thread_addr;
	pthread_t tid;
	pthread_attr_t attr;
	char addr_str[BT_ADDR_STR_LEN];

	if (!addr || !g_bletest_simple_active || !g_bletest_pair_on_connect)
		return;

	bt_addr_to_string(addr, addr_str);
	if (g_bletest_pairing_started && bt_addr_equal(addr, &g_bletest_pair_addr)) {
		Log("bletest: auto pairing already scheduled for %s", addr_str);
		return;
	}

	thread_addr = (bt_addr_t *)calloc(1, sizeof(*thread_addr));
	if (!thread_addr) {
		Log("bletest: auto pairing alloc failed for %s", addr_str);
		return;
	}
	*thread_addr = *addr;
	g_bletest_pair_addr = *addr;
	g_bletest_peer_connected = true;
	g_bletest_pairing_started = true;

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, BletestStartPairingThread, thread_addr) != 0) {
		Log("bletest: auto pairing thread create failed for %s", addr_str);
		g_bletest_pairing_started = false;
		free(thread_addr);
	} else {
		Log("bletest: scheduled auto BLE pairing after connect for %s", addr_str);
	}
	pthread_attr_destroy(&attr);
}
// GATT server callbacks
static void OnGATTConnectionStateChanged(const bt_addr_t *addr, bool connected)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	if (connected) {
		// Track this GATT connection so OnDeviceConnected can identify BLE ACL
		bt_addr_t canonical_classic_addr;
		g_hudihid_last_le_addr = *addr;
		g_recent_gatt_addr = *addr;
		g_recent_gatt_connected = true;
		g_hudihid_ble_gatt_addr = *addr;
		g_hudihid_ble_gatt_active = true;
		g_hudihid_ble_activity_seen = false;
		g_hudihid_ble_activity_resume_triggered = false;
		g_hudi_hid_peer_addr = *addr;
		g_hudi_hid_peer_valid = true;
		g_hudi_hid_status = 1;
		HudihidStopAdvertisingAfterBleConnect(addr);
		if (hudihid_try_resolve_canonical_classic_addr(addr, &canonical_classic_addr)) {
			hudihid_bind_ble_alias_to_classic(addr, &canonical_classic_addr,
						 "gatt_connected");
		}
		if (btif_dm_get_hudihid_ios_coexist()) {
			HudiHidUpdateStatus();
			HudiHidLogStatusSync("gatt_connected", addr);
			if (g_hudi_hid_status) {
				Log("hudihid: HID ready via GATT connected for %s", addr_str);
			}
		}
		if (g_classic_profile_connect_deferred_by_hid && !g_hudihid_classic_resume_pending) {
			int settle_timeout_ms = hudihid_get_ble_settle_timeout_ms();
			g_hudihid_classic_resume_pending = true;
			Log("hudihid: BLE GATT connected; keeping Classic profile connect deferred until HID pairing settles (timeout=%dms)",
			    settle_timeout_ms);
			HudihidScheduleClassicScanRestoreFallback(settle_timeout_ms);
		}
		
		Log("GATT client connected: %s", addr_str);
		Log("  ?? This is a BLE GATT connection (not Classic Bluetooth)");
		Log("  Phone/device is now connected via BLE and can read/write characteristics");
		Log("  Connection should remain active as long as GATT services are available");

		// Check if this device has failed pairing multiple times
		if (g_bletest_simple_active && g_bletest_pair_on_connect) {
			Log("  bletest: simple BLE mode active; pairing will be started from connect callback");
			clear_pairing_failure(addr);
			BletestStartPairingAfterConnect(addr);
		} else if (has_pairing_failed(addr)) {
			Log("  ?? Device has failed pairing multiple times - automatic pairing disabled");
			Log("  To retry pairing manually, use command: blepair %s", addr_str);
			Log("  Note: GATT characteristics require encryption - phone will need to pair to access them");
			Log("  Pairing will be triggered when phone accesses encrypted characteristics");
		} else if (g_hudi_hid_inited || g_hudihid_adv_by_rf_on || g_blehidonly_skip_bredr_sdp_active) {
			/*
			 * HOGP peripheral pairing should be driven by the central when it
			 * reads/writes encrypted HID characteristics. Starting create_bond()
			 * here races the phone's own SMP procedure on some Android stacks and
			 * can produce BONDING -> FAILED immediately after GATT connects.
			 */
			Log("  hudihid: wait for phone-initiated BLE HID pairing after encrypted GATT access");
			Log("  If pairing does not start, retry manually with: blepair %s", addr_str);
		} else {
			// Do not actively call bt_ble_start_pairing here. 
			// Many BLE debugging assistants do not support immediate SMP pairing and 
			// forcing it can cause pairing failures that might disrupt the BT stack.
			// The phone/assistant will initiate pairing if it tries to access 
			// characteristics with encrypted permissions.
			Log("  Note: GATT characteristics require encryption - phone will need to pair to access them");
			Log("  If pairing doesn't start automatically, phone will trigger it when accessing characteristics");
			Log("  Tip: If phone doesn't show pairing prompt, try reading/writing a GATT characteristic");
			Log("  The encrypted permissions will force pairing automatically");
		}

	} else {
		// Clear GATT connection tracking
		if (bt_addr_equal(addr, &g_recent_gatt_addr)) {
			g_recent_gatt_connected = false;
		}
		if (bt_addr_equal(addr, &g_hudihid_ble_gatt_addr)) {
			g_hudihid_ble_gatt_active = false;
		}
		if (g_bletest_simple_active && bt_addr_equal(addr, &g_bletest_pair_addr)) {
			g_bletest_peer_connected = false;
			g_bletest_pairing_started = false;
		}
		g_hudihid_ble_activity_seen = false;
		g_hudihid_ble_activity_resume_triggered = false;
		g_hudihid_wait_hid_attach_after_pair = false;
		if (btif_dm_get_hudihid_ios_coexist()) {
			if (g_hudi_hid_peer_valid && bt_addr_equal(addr, &g_hudi_hid_peer_addr))
				g_hudi_hid_peer_valid = false;
			HudiHidUpdateStatus();
			HudiHidLogStatusSync("gatt_disconnected", addr);
		}
		if (g_classic_profile_connect_deferred_by_hid) {
			HudihidResumeClassicProfilesDelayed(0);
		}
		HudihidRestoreClassicScanIfNeeded();
		HudihidRestoreAdvertisingAfterBleDisconnect(addr);
		
		Log("GATT client disconnected: %s", addr_str);
		Log("  BLE GATT connection closed");
	}
}

void bt_test_notify_ble_gatt_activity(const uint8_t *bda, uint16_t handle,
				      bool is_read, bool is_cccd_write)
{
	bt_addr_t addr;

	if (!bda)
		return;

	memset(&addr, 0, sizeof(addr));
	memcpy(&addr, bda, sizeof(addr));
	HudihidMaybeResumeClassicOnBleActivity(&addr, handle, is_read, is_cccd_write);
}

static void OnBLEMTUChanged(const bt_addr_t *addr, uint16_t mtu)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("[bt_api_test] MTU changed: %s -> mtu=%u", addr_str, (unsigned)mtu);
}

static void OnBLEConnParamsChanged(const bt_ble_conn_status_t *status)
{
	if (!status) {
		Log("[bt_api_test] BLE conn params changed: status=NULL");
		return;
	}

	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(&status->peer_addr, addr_str);
	Log("[bt_api_test] BLE conn params changed: %s handle=0x%04x interval=0x%04x latency=0x%04x timeout=0x%04x mtu=%u phy=%u sec=%u state=%u reason=0x%02x",
	    addr_str, (unsigned)status->conn_handle, (unsigned)status->conn_interval,
	    (unsigned)status->conn_latency, (unsigned)status->conn_timeout,
	    (unsigned)status->mtu, (unsigned)status->phy,
	    (unsigned)status->security_level, (unsigned)status->state,
	    (unsigned)status->disconnect_reason);
}

static void HudiHidLogStatusSync(const char *reason, const bt_addr_t *addr)
{
	char addr_str[BT_ADDR_STR_LEN];

	if (!btif_dm_get_hudihid_ios_coexist())
		return;

	if (addr) {
		bt_addr_to_string(addr, addr_str);
		Log("hudihid hid status sync: %s peer=%s hid_status=%d peer_valid=%d recent_gatt=%d",
		    reason ? reason : "unspecified", addr_str, g_hudi_hid_status,
		    g_hudi_hid_peer_valid ? 1 : 0, g_recent_gatt_connected ? 1 : 0);
	} else {
		Log("hudihid hid status sync: %s peer=(none) hid_status=%d peer_valid=%d recent_gatt=%d",
		    reason ? reason : "unspecified", g_hudi_hid_status,
		    g_hudi_hid_peer_valid ? 1 : 0, g_recent_gatt_connected ? 1 : 0);
	}
}

static void OnBLEConnStateChanged(const bt_ble_conn_status_t *status)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_t canonical_classic_addr;

	if (!status) {
		Log("[bt_api_test] BLE conn state changed: status=NULL");
		return;
	}

	g_hudihid_last_le_addr = status->peer_addr;
	bt_addr_to_string(&status->peer_addr, addr_str);
	Log("[bt_api_test] BLE conn state changed: %s state=%u handle=0x%04x reason=0x%02x sec=%u",
	    addr_str, (unsigned)status->state, (unsigned)status->conn_handle,
	    (unsigned)status->disconnect_reason, (unsigned)status->security_level);

	if (g_bletest_simple_active) {
		if (status->state == BT_BLE_CONN_STATE_CONNECTED) {
			BletestStartPairingAfterConnect(&status->peer_addr);
		} else if (bt_addr_equal(&status->peer_addr, &g_bletest_pair_addr)) {
			g_bletest_peer_connected = false;
			g_bletest_pairing_started = false;
		}
	}

	if (status->state == BT_BLE_CONN_STATE_CONNECTED &&
	    hudihid_try_resolve_canonical_classic_addr(&status->peer_addr, &canonical_classic_addr)) {
		hudihid_bind_ble_alias_to_classic(&status->peer_addr, &canonical_classic_addr,
						 "ble_conn_connected");
	}

	if (!btif_dm_get_hudihid_ios_coexist())
		return;

	if (status->state == BT_BLE_CONN_STATE_CONNECTED) {
		g_hudi_hid_peer_addr = status->peer_addr;
		g_hudi_hid_peer_valid = true;
		HudiHidUpdateStatus();
		HudiHidLogStatusSync("ble_conn_connected", &status->peer_addr);
		if (g_hudi_hid_status) {
			Log("hudihid: HID ready via BLE conn-state for %s", addr_str);
		}
	} else {
		if (g_hudi_hid_peer_valid && bt_addr_equal(&status->peer_addr, &g_hudi_hid_peer_addr))
			g_hudi_hid_peer_valid = false;
		HudiHidUpdateStatus();
		HudiHidLogStatusSync("ble_conn_disconnected", &status->peer_addr);
	}
}

/* DIS (Device Information Service) read callback - returns fixed strings for phone compatibility */
static int OnGATTCharReadDIS(uint16_t char_handle, uint16_t offset, uint8_t *data, uint16_t *length)
{
	if (char_handle != g_dis_model_handle || *length == 0) return -1;
	const char *model = "MyBLEPhone";
	size_t len = strlen(model);
	if (offset >= len) {
		*length = 0;
		return 0;
	}
	size_t copy = len - offset;
	if (copy > *length) copy = *length;
	memcpy(data, model + offset, copy);
	*length = (uint16_t)copy;
	return 0;
}

/* Battery Service read callback - returns 100% battery level */
static int OnGATTCharReadBattery(uint16_t char_handle, uint16_t offset, uint8_t *data, uint16_t *length)
{
	if (char_handle != g_battery_level_handle || *length == 0) return -1;
	if (offset > 0) {
		*length = 0;
		return 0;
	}
	data[0] = 100;  /* 100% battery level */
	*length = 1;
	return 0;
}

/* HID Service read callback - returns Report Map and HID Information */
static int OnGATTCharWriteHID(uint16_t char_handle, const uint8_t *data, uint16_t length)
{
	Log("GATT HID Write: handle=0x%04x, len=%d", char_handle, length);
	if (data && length > 0)
		LogHexDumpPreview("  HID write data", data, length, 32);
	if (char_handle == g_hid_proto_mode_handle && data && length >= 1) {
		Log("  HID Protocol Mode set to 0x%02X", data[0]);
	}
	if (char_handle == g_hid_ctrl_point_handle && data && length >= 1) {
		Log("  HID Control Point value 0x%02X", data[0]);
	}
	if (length == 2 && data && char_handle != g_hid_proto_mode_handle &&
	    char_handle != g_hid_ctrl_point_handle) {
		Log("  (2-byte write: often CCCD 0x0001/notify on a different handle than above)");
	}
	return 0; // Accept writes (Control Point, Protocol Mode)
}

static int OnGATTCharReadHID(uint16_t char_handle, uint16_t offset, uint8_t *data, uint16_t *length)
{
	if (char_handle == g_hid_report_map_handle) {
		static const uint8_t hid_report_map[] = {
			0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
			0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03,
			0x81, 0x02, 0x75, 0x05, 0x95, 0x01, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
			0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
			0xC0, 0xC0
		};
		if (offset >= sizeof(hid_report_map)) {
			*length = 0;
			return 0;
		}
		size_t remain = sizeof(hid_report_map) - offset;
		if (remain > *length) remain = *length;
		memcpy(data, hid_report_map + offset, remain);
		*length = (uint16_t)remain;
		return 0;
	} else if (char_handle == g_hid_info_handle) {
		static const uint8_t hid_info[] = { 0x11, 0x01, 0x00, 0x03 }; // bcdHID=1.1, bCountryCode=0, Flags=RemoteWake | NormallyConnectable
		if (offset >= sizeof(hid_info)) {
			*length = 0;
			return 0;
		}
		size_t remain = sizeof(hid_info) - offset;
		if (remain > *length) remain = *length;
		memcpy(data, hid_info + offset, remain);
		*length = (uint16_t)remain;
		return 0;
	} else if (char_handle == g_hid_report_handle) {
		if (offset >= sizeof(g_hid_input_report)) {
			*length = 0;
			return 0;
		}
		size_t remain = sizeof(g_hid_input_report) - offset;
		if (remain > *length) remain = *length;
		memcpy(data, g_hid_input_report + offset, remain);
		*length = (uint16_t)remain;
		return 0;
	}
	return -1;
}

static int AddHIDMouseServiceInternal(bool encrypted)
{
	g_bletest_simple_active = false;
	g_bletest_pair_on_connect = false;
	g_bletest_pairing_started = false;
	g_bletest_peer_connected = false;

	uint16_t report_map_perm = encrypted ? BT_GATT_PERM_READ_ENCRYPTED : BT_GATT_PERM_READ;
	uint16_t input_report_perm = encrypted ? BT_GATT_PERM_READ_ENCRYPTED : BT_GATT_PERM_READ;
	uint16_t ctrl_point_perm = encrypted ? BT_GATT_PERM_WRITE_ENCRYPTED : BT_GATT_PERM_WRITE;
	uint16_t proto_mode_perm = encrypted ?
		(BT_GATT_PERM_READ_ENCRYPTED | BT_GATT_PERM_WRITE_ENCRYPTED) :
		(BT_GATT_PERM_READ | BT_GATT_PERM_WRITE);

	if (g_hid_service_added) {
		Log("  HID service already added (%s permissions)",
		    g_hid_service_encrypted ? "encrypted" : "open");
		if (encrypted && !g_hid_service_encrypted) {
			Log("  WARNING: bletest requested encrypted HID, but existing open HID service cannot be changed in-place");
		}
		return BT_STATUS_SUCCESS;
	}

	static const uint8_t hid_report_map[] = {
		0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
		0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03,
		0x81, 0x02, 0x75, 0x05, 0x95, 0x01, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
		0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06,
		0xC0, 0xC0
	};

	bt_gatt_char_def_t hid_chars[5] = {
		{ 0x2A4B, BT_GATT_CHAR_PROP_READ, report_map_perm, sizeof(hid_report_map), 0, 0, 0 }, /* Report Map */
		{ 0x2A4A, BT_GATT_CHAR_PROP_READ, BT_GATT_PERM_READ, 4, 0, 0, 0 },                   /* HID Information */
		{ 0x2A4D, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_NOTIFY, input_report_perm, 3, 0, 0, 0 }, /* Input Report */
		{ 0x2A4C, BT_GATT_CHAR_PROP_WRITE_NO_RESP, ctrl_point_perm, 1, 0, 0, 0 },             /* HID Control Point */
		{ 0x2A4E, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_WRITE_NO_RESP,
		  proto_mode_perm, 1, 0, 0, 0 }                                                       /* Protocol Mode */
	};
	bt_gatt_service_def_t hid_service = {
		.uuid = 0x1812, .is_primary = true, .chars = hid_chars, .char_count = 5
	};
	uint16_t hid_handle = 0;
	uint16_t hid_char_handles[5] = {0};
	int status = bt_ble_gatt_add_service(&hid_service, &hid_handle, hid_char_handles);
	if (status != BT_STATUS_SUCCESS) {
		Log("  WARNING: Failed to add HID service: %s", bt_get_error_string(status));
		return status;
	}

	g_hid_service_added = true;
	g_hid_service_encrypted = encrypted;
	g_hid_service_handle = hid_handle;
	g_hid_report_map_handle = hid_char_handles[0];
	g_hid_info_handle = hid_char_handles[1];
	g_hid_report_handle = hid_char_handles[2];
	g_hid_ctrl_point_handle = hid_char_handles[3];
	g_hid_proto_mode_handle = hid_char_handles[4];
	bt_ble_gatt_register_read_callback(g_hid_report_map_handle, OnGATTCharReadHID);
	bt_ble_gatt_register_read_callback(g_hid_info_handle, OnGATTCharReadHID);
	bt_ble_gatt_register_read_callback(g_hid_report_handle, OnGATTCharReadHID);
	bt_ble_gatt_register_write_callback(g_hid_ctrl_point_handle, OnGATTCharWriteHID);
	bt_ble_gatt_register_write_callback(g_hid_proto_mode_handle, OnGATTCharWriteHID);
	Log("  HID service added, svc=0x%04x report=0x%04x perms=%s",
	    hid_handle, g_hid_report_handle, encrypted ? "encrypted" : "open");
	return BT_STATUS_SUCCESS;
}

static int AddHIDMouseService(void)
{
	return AddHIDMouseServiceInternal(false);
}

static void RemoveLegacyHIDMouseServiceForHudihid(void)
{
	if (g_hid_service_added || g_hid_service_handle != 0) {
		if (g_hid_report_map_handle)
			bt_ble_gatt_register_read_callback(g_hid_report_map_handle, NULL);
		if (g_hid_info_handle)
			bt_ble_gatt_register_read_callback(g_hid_info_handle, NULL);
		if (g_hid_report_handle)
			bt_ble_gatt_register_read_callback(g_hid_report_handle, NULL);
		if (g_hid_ctrl_point_handle)
			bt_ble_gatt_register_write_callback(g_hid_ctrl_point_handle, NULL);
		if (g_hid_proto_mode_handle)
			bt_ble_gatt_register_write_callback(g_hid_proto_mode_handle, NULL);

		if (g_hid_service_handle) {
			int st = bt_ble_gatt_remove_service(g_hid_service_handle);
			Log("hudihid: removed legacy HID 0x1812 svc=0x%04x (%s)", g_hid_service_handle,
			    bt_get_error_string(st));
		}
		g_hid_service_added = false;
		g_hid_service_encrypted = false;
		g_hid_service_handle = 0;
		g_hid_report_map_handle = 0;
		g_hid_info_handle = 0;
		g_hid_report_handle = 0;
		g_hid_ctrl_point_handle = 0;
		g_hid_proto_mode_handle = 0;
	}

	if (g_dis_service_added || g_dis_service_handle != 0) {
		if (g_dis_model_handle)
			bt_ble_gatt_register_read_callback(g_dis_model_handle, NULL);
		if (g_dis_service_handle) {
			int st = bt_ble_gatt_remove_service(g_dis_service_handle);
			Log("hudihid: removed legacy DIS 0x180A svc=0x%04x (%s)", g_dis_service_handle,
			    bt_get_error_string(st));
		}
		g_dis_service_added = false;
		g_dis_service_handle = 0;
		g_dis_model_handle = 0;
	}

	if (g_gatt_phone_service_added || g_gatt_service_handle != 0) {
		if (g_gatt_service_handle) {
			int st = bt_ble_gatt_remove_service(g_gatt_service_handle);
			Log("hudihid: removed legacy custom GATT svc=0x%04x (%s)", g_gatt_service_handle,
			    bt_get_error_string(st));
		}
		g_gatt_phone_service_added = false;
		g_gatt_service_added = false;
		g_gatt_service_handle = 0;
	}
}

// GATT characteristic read callback example
static int OnGATTCharRead(uint16_t char_handle, uint16_t offset, uint8_t *data, uint16_t *length)
{
	Log("GATT characteristic read: handle=0x%04x, offset=%u, requested_len=%u", char_handle, offset, *length);

	// Example: Return different data based on characteristic handle
	// In real application, you would return actual data from your application
	if (*length > 0) {
		// Example data
		const char *response = "Hello from device!";
		size_t response_len = strlen(response);
		if (response_len > *length) {
			response_len = *length;
		}
		memcpy(data, response, response_len);
		*length = (uint16_t)response_len;
		Log("  Returning %u bytes: %.*s", *length, *length, data);
	}

	return 0; // Success
}

// GATT characteristic write callback example
/** GATT client notification callback (for gattsubscribe test). */
static void OnGATTNotifyTest(const bt_addr_t *addr, uint16_t char_handle, const uint8_t *data, uint16_t length)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("GATT notify from %s handle=0x%04x len=%u", addr_str, char_handle, length);
	if (length > 0 && length <= 64) {
		Log("  data:");
		for (uint16_t i = 0; i < length; i++) {
			printf("%02X ", data[i]);
		}
		printf("\n");
	}
}

static int OnGATTCharWrite(uint16_t char_handle, const uint8_t *data, uint16_t length)
{
	Log("GATT characteristic write: handle=0x%04x, len=%u", char_handle, length);

	// Log received data
	if (length > 0 && length <= 64) {
		Log("  Received data: ");
		for (uint16_t i = 0; i < length; i++) {
			printf("%02X ", data[i]);
		}
		printf("\n");

		// If data is printable, also show as string
		bool is_printable = true;
		for (uint16_t i = 0; i < length; i++) {
			if (data[i] < 32 || data[i] > 126) {
				is_printable = false;
				break;
			}
		}
		if (is_printable) {
			Log("  As string: %.*s", length, data);
		}
	}

	// In real application, you would process the data here
	// For example: update device state, send to other components, etc.

	return 0; // Success
}

// A2DP callbacks
static void OnA2DPConnectionStateChanged(const bt_addr_t *addr, bt_a2dp_connection_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str = (state == BT_A2DP_CONNECTION_STATE_DISCONNECTED)  ? "DISCONNECTED" :
				(state == BT_A2DP_CONNECTION_STATE_CONNECTING)	  ? "CONNECTING" :
				(state == BT_A2DP_CONNECTION_STATE_CONNECTED)	  ? "CONNECTED" :
				(state == BT_A2DP_CONNECTION_STATE_DISCONNECTING) ? "DISCONNECTING" :
										    "UNKNOWN";
	if (state == BT_A2DP_CONNECTION_STATE_CONNECTING) {
		s_a2dp_connecting_peer = *addr;
		s_a2dp_connecting_valid = true;
	} else if (state == BT_A2DP_CONNECTION_STATE_CONNECTED) {
		s_a2dp_connected_peer = *addr;
		s_a2dp_connected_valid = true;
		s_a2dp_connecting_valid = false;
	} else if (state == BT_A2DP_CONNECTION_STATE_DISCONNECTED ||
		   state == BT_A2DP_CONNECTION_STATE_DISCONNECTING) {
		s_a2dp_connected_valid = false;
		s_a2dp_connecting_valid = false;
	}
}

static void OnA2DPAudioStateChanged(const bt_addr_t *addr, bt_a2dp_audio_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str = (state == BT_A2DP_AUDIO_STATE_STOPPED)	      ? "STOPPED" :
				(state == BT_A2DP_AUDIO_STATE_STARTED)	      ? "STARTED" :
				(state == BT_A2DP_AUDIO_STATE_REMOTE_SUSPEND) ? "REMOTE_SUSPEND" :
										"UNKNOWN";
	Log("A2DP audio state: %s -> %s", addr_str, state_str);
}

static void OnA2DPAudioConfigChanged(const bt_addr_t *addr, uint32_t sample_rate, uint8_t channels)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("A2DP audio config: %s, sample_rate=%u, channels=%u", addr_str, sample_rate, channels);
}

// A2DP Source callbacks (DUT -> BT speaker push)
static void OnA2DPSrcConnectionStateChanged(const bt_addr_t *addr, bt_a2dp_src_connection_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str =
		(state == BT_A2DP_SRC_CONNECTION_STATE_DISCONNECTED)  ? "DISCONNECTED" :
		(state == BT_A2DP_SRC_CONNECTION_STATE_CONNECTING)     ? "CONNECTING" :
		(state == BT_A2DP_SRC_CONNECTION_STATE_CONNECTED)      ? "CONNECTED" :
		(state == BT_A2DP_SRC_CONNECTION_STATE_DISCONNECTING) ? "DISCONNECTING" :
		"UNKNOWN";
	Log("A2DP Source connection state: %s -> %s", addr_str, state_str);
	if (state == BT_A2DP_SRC_CONNECTION_STATE_CONNECTED) {
		s_a2dp_src_connected_peer = *addr;
		s_a2dp_src_connected_valid = true;
		if (s_a2dp_src_prefer_48k) {
			int cfg = bt_a2dp_src_set_codec_prefer_48k(addr);
			Log("A2DP Source set codec prefer 48k: status=%d", cfg);
		}
	} else if (state == BT_A2DP_SRC_CONNECTION_STATE_DISCONNECTED ||
		   state == BT_A2DP_SRC_CONNECTION_STATE_DISCONNECTING) {
		s_a2dp_src_connected_valid = false;
	}
}

static void OnA2DPSrcAudioStateChanged(const bt_addr_t *addr, bt_a2dp_src_audio_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str =
		(state == BT_A2DP_SRC_AUDIO_STATE_STOPPED)	      ? "STOPPED" :
		(state == BT_A2DP_SRC_AUDIO_STATE_STARTED)	      ? "STARTED" :
		(state == BT_A2DP_SRC_AUDIO_STATE_REMOTE_SUSPEND) ? "REMOTE_SUSPEND" :
		"UNKNOWN";
	Log("A2DP Source audio state: %s -> %s", addr_str, state_str);
}

static void OnA2DPSrcAudioConfigChanged(const bt_addr_t *addr, uint32_t sample_rate, uint8_t channels)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("A2DP Source audio config: %s, sample_rate=%u, channels=%u",
	    addr_str, sample_rate, channels);
}

// AVRCP callbacks
static void OnAVRCPConnectionStateChanged(const bt_addr_t *addr, bt_avrcp_connection_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str = (state == BT_AVRCP_CONNECTION_STATE_DISCONNECTED) ? "DISCONNECTED" :
				(state == BT_AVRCP_CONNECTION_STATE_CONNECTED)	  ? "CONNECTED" :
										    "UNKNOWN";
	Log("AVRCP connection state: %s -> %s", addr_str, state_str);
	if (state == BT_AVRCP_CONNECTION_STATE_CONNECTED) {
		s_avrcp_connected_peer = *addr;
		s_avrcp_connected_valid = true;
	} else if (state == BT_AVRCP_CONNECTION_STATE_DISCONNECTED) {
		if (s_avrcp_connected_valid && bt_addr_equal(addr, &s_avrcp_connected_peer))
			s_avrcp_connected_valid = false;
	}
}

static void OnAVRCPPlayStateChanged(const bt_addr_t *addr, bt_avrcp_play_state_t state)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_to_string(addr, addr_str);
    const char *state_str = (state == BT_AVRCP_PLAY_STATE_STOPPED) ? "STOPPED" :
        (state == BT_AVRCP_PLAY_STATE_PLAYING) ? "PLAYING" :
        (state == BT_AVRCP_PLAY_STATE_PAUSED) ? "PAUSED" :
        (state == BT_AVRCP_PLAY_STATE_FWD_SEEK) ? "FWD_SEEK" :
        (state == BT_AVRCP_PLAY_STATE_REV_SEEK) ? "REV_SEEK" : "UNKNOWN";
    g_avrcp_play_position.play_state = state;
    Log("AVRCP play state: %s -> %s", addr_str, state_str);
}

static void OnAVRCPPlayPositionChanged(const bt_addr_t *addr, uint32_t song_len_ms, uint32_t song_pos_ms)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_to_string(addr, addr_str);
    g_avrcp_play_position.song_len_ms = song_len_ms;
    g_avrcp_play_position.song_pos_ms = song_pos_ms;
    Log("AVRCP play position: %s -> len=%u ms pos=%u ms", addr_str, (unsigned)song_len_ms,
        (unsigned)song_pos_ms);
}

static void OnAVRCPLyricsChanged(const bt_addr_t *addr, const char *lyric, uint32_t timestamp_ms)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_to_string(addr, addr_str);
    if (lyric && lyric[0] != '\0') {
        Log("AVRCP lyrics: %s -> ts=%u ms", addr_str, (unsigned)timestamp_ms);
        Log("  Lyric: %s", lyric);
    } else {
        Log("AVRCP lyrics: %s -> cleared", addr_str);
    }
    memset(&g_avrcp_lyrics_info, 0, sizeof(g_avrcp_lyrics_info));
    if (bt_avrcp_get_lyrics(&g_avrcp_lyrics_info) != BT_STATUS_SUCCESS && lyric && lyric[0] != '\0') {
        snprintf(g_avrcp_lyrics_info.lyric, sizeof(g_avrcp_lyrics_info.lyric), "%s", lyric);
        g_avrcp_lyrics_info.timestamp_ms = timestamp_ms;
    }
}

static void OnAVRCPTrackChanged(const bt_addr_t *addr, const char *title, const char *artist, const char *album,
				const char *art_handle)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("AVRCP track changed: %s", addr_str);
	Log("  Title : %s", (title && strlen(title) > 0) ? title : "(not available)");
	Log("  Artist: %s", (artist && strlen(artist) > 0) ? artist : "(not available)");
	Log("  Album : %s", (album && strlen(album) > 0) ? album : "(not available)");
	Log("  Art   : %s", (art_handle && strlen(art_handle) > 0) ? art_handle : "(not available)");
	memset(&g_avrcp_lyrics_info, 0, sizeof(g_avrcp_lyrics_info));
	if (title && title[0] != '\0')
		snprintf(g_avrcp_lyrics_info.title, sizeof(g_avrcp_lyrics_info.title), "%s", title);
	if (artist && artist[0] != '\0')
		snprintf(g_avrcp_lyrics_info.artist, sizeof(g_avrcp_lyrics_info.artist), "%s", artist);
	if (album && album[0] != '\0')
		snprintf(g_avrcp_lyrics_info.album, sizeof(g_avrcp_lyrics_info.album), "%s", album);
}
static void OnAVRCPCoverArtPSM(const bt_addr_t *addr, uint16_t psm)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	Log("AVRCP Cover Art PSM: %s -> PSM: 0x%04x (%d)", addr_str, psm, psm);
	if (psm == 0) {
		Log("  Warning: PSM is 0, cover art feature may not be supported by remote device");
	} else {
		Log("  Cover art feature is available, you can use 'getcoverart' command");
	}
}

static void OnAVRCPCoverArtImage(const bt_addr_t *addr, int status, const uint8_t *image_data, size_t image_len)
{
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);

	if (status == BT_STATUS_SUCCESS && image_data && image_len > 0) {
		Log("AVRCP Cover Art Image: %s -> Received %zu bytes", addr_str, image_len);

		// Display image format information
		if (image_len >= 4) {
			// Check for common image formats
			if (image_data[0] == 0xFF && image_data[1] == 0xD8) {
				Log("  Image format: JPEG");
			} else if (image_data[0] == 0x89 && image_data[1] == 0x50 && image_data[2] == 0x4E &&
				   image_data[3] == 0x47) {
				Log("  Image format: PNG");
			} else if (image_data[0] == 0x47 && image_data[1] == 0x49 && image_data[2] == 0x46) {
				Log("  Image format: GIF");
			} else {
				Log("  Image format: Unknown (first 4 bytes: %02X %02X %02X %02X)", image_data[0],
				    image_data[1], image_data[2], image_data[3]);
			}
		}

		// Display first few bytes for debugging
		Log("  First 16 bytes: ");
		size_t display_len = (image_len < 16) ? image_len : 16;
		for (size_t i = 0; i < display_len; i++) {
			printf("%02X ", image_data[i]);
		}
		printf("\n");

		// Note: In a real application, you would save or display the image data here
		// Example: Save to file
		// FILE *fp = fopen("cover_art.jpg", "wb");
		// if (fp) {
		//     fwrite(image_data, 1, image_len, fp);
		//     fclose(fp);
		//     Log("  Image saved to cover_art.jpg");
		// }
	} else {
		const char *status_str;
		switch (status) {
		case BT_STATUS_SUCCESS:
			status_str = "SUCCESS (but no data)";
			break;
		case BT_STATUS_UNSUPPORTED:
			status_str = "UNSUPPORTED";
			break;
		case BT_STATUS_NOT_READY:
			status_str = "NOT_READY";
			break;
		case BT_STATUS_PARM_INVALID:
			status_str = "PARM_INVALID";
			break;
		case BT_STATUS_BUSY:
			status_str = "BUSY (request in progress)";
			break;
		case BT_STATUS_FAIL:
			status_str = "FAIL";
			break;
		case BT_STATUS_DONE:
			status_str = "DONE (connection closed)";
			break;
		default:
			status_str = "ERROR";
			break;
		}
		Log("AVRCP Cover Art Image: %s -> Status: %s", addr_str, status_str);
		if (image_len > 0) {
			Log("  Note: Status indicates failure but received %zu bytes", image_len);
		}
	}
}

// HFP Client callbacks
static void OnHfClientConnectionStateChanged(const bt_addr_t* addr, bt_hfp_client_connection_state_t state, unsigned int peer_feat, unsigned int chld_feat)
{
	if (!addr) return;
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str = (state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTED) ? "DISCONNECTED" :
				(state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTING) ? "CONNECTING" :
				(state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED) ? "CONNECTED" :
				(state == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED) ? "SLC_CONNECTED" :
				(state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTING) ? "DISCONNECTING" :
				"UNKNOWN";
	Log("HFP Client connection state: %s -> %s", addr_str, state_str);

	if (state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
	    state == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED) {
		s_hfp_connected_peer = *addr;
		s_hfp_connected_valid = true;
		Log("HFP Client cached peer: %s state=%s peer_feat=0x%x chld_feat=0x%x",
		    addr_str, state_str, peer_feat, chld_feat);
	} else if (state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTING ||
	           state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTED) {
		if (s_hfp_connected_valid && bt_addr_equal(addr, &s_hfp_connected_peer)) {
			s_hfp_connected_valid = false;
			memset(&s_hfp_connected_peer, 0, sizeof(s_hfp_connected_peer));
			Log("HFP Client cached peer cleared: %s state=%s", addr_str, state_str);
		}
	}
}

static void OnHfClientAudioStateChanged(const bt_addr_t* addr, bt_hfp_client_audio_state_t state)
{
	if (!addr) return;
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *state_str = (state == BT_HFP_CLIENT_AUDIO_STATE_DISCONNECTED) ? "DISCONNECTED" :
				(state == BT_HFP_CLIENT_AUDIO_STATE_CONNECTING) ? "CONNECTING" :
				(state == BT_HFP_CLIENT_AUDIO_STATE_CONNECTED) ? "CONNECTED" :
				(state == BT_HFP_CLIENT_AUDIO_STATE_CONNECTED_MSBC) ? "CONNECTED_MSBC" :
				"UNKNOWN";
	Log("HFP Client audio state: %s -> %s", addr_str, state_str);
}

static void OnHfClientCallChanged(const bt_addr_t* addr, bt_hfp_client_call_t call)
{
	if (!addr) return;
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *call_str = (call == BT_HFP_CLIENT_CALL_NO_CALLS_IN_PROGRESS) ? "NO_CALLS" :
				(call == BT_HFP_CLIENT_CALL_CALLS_IN_PROGRESS) ? "CALLS_IN_PROGRESS" :
				"UNKNOWN";
	Log("HFP Client call: %s -> %s", addr_str, call_str);
}

static void OnHfClientCallsetupChanged(const bt_addr_t* addr, bt_hfp_client_callsetup_t callsetup)
{
	if (!addr) return;
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *setup_str = (callsetup == BT_HFP_CLIENT_CALLSETUP_NONE) ? "NONE" :
				(callsetup == BT_HFP_CLIENT_CALLSETUP_INCOMING) ? "INCOMING" :
				(callsetup == BT_HFP_CLIENT_CALLSETUP_OUTGOING) ? "OUTGOING" :
				(callsetup == BT_HFP_CLIENT_CALLSETUP_ALERTING) ? "ALERTING" :
				"UNKNOWN";
	Log("HFP Client callsetup: %s -> %s", addr_str, setup_str);
}

static void OnHfClientCallheldChanged(const bt_addr_t* addr, bt_hfp_client_callheld_t callheld)
{
	if (!addr) return;
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *held_str = (callheld == BT_HFP_CLIENT_CALLHELD_NONE) ? "NONE" :
				(callheld == BT_HFP_CLIENT_CALLHELD_HOLD_AND_ACTIVE) ? "HOLD_AND_ACTIVE" :
				(callheld == BT_HFP_CLIENT_CALLHELD_HOLD) ? "HOLD" :
				"UNKNOWN";
	Log("HFP Client callheld: %s -> %s", addr_str, held_str);
}

static void OnHfClientVolumeChanged(const bt_addr_t* addr, bt_hfp_client_volume_type_t type, int volume)
{
	if (!addr) return;
	char addr_str[BT_ADDR_STR_LEN];
	bt_addr_to_string(addr, addr_str);
	const char *type_str = (type == BT_HFP_CLIENT_VOLUME_TYPE_SPK) ? "SPK" :
				(type == BT_HFP_CLIENT_VOLUME_TYPE_MIC) ? "MIC" :
				"UNKNOWN";
	Log("HFP Client volume: %s -> type=%s, volume=%d", addr_str, type_str, volume);
}

static void HfpAddrToStringOrUnknown(const bt_addr_t *addr, char *buf, size_t len)
{
	if (addr) {
		bt_addr_to_string(addr, buf);
	} else if (buf && len > 0) {
		snprintf(buf, len, "(null)");
	}
}

static const char *HfpClientCallStateStr(bt_hfp_client_call_state_t state)
{
	switch (state) {
	case BT_HFP_CLIENT_CALL_STATE_ACTIVE: return "ACTIVE";
	case BT_HFP_CLIENT_CALL_STATE_HELD: return "HELD";
	case BT_HFP_CLIENT_CALL_STATE_DIALING: return "DIALING";
	case BT_HFP_CLIENT_CALL_STATE_ALERTING: return "ALERTING";
	case BT_HFP_CLIENT_CALL_STATE_INCOMING: return "INCOMING";
	case BT_HFP_CLIENT_CALL_STATE_WAITING: return "WAITING";
	case BT_HFP_CLIENT_CALL_STATE_HELD_BY_RESP_HOLD: return "HELD_BY_RESP_HOLD";
	default: return "UNKNOWN";
	}
}

static const char *HfpClientCmdCompleteStr(bt_hfp_client_cmd_complete_t type)
{
	switch (type) {
	case BT_HFP_CLIENT_CMD_COMPLETE_OK: return "OK";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR: return "ERROR";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR_NO_CARRIER: return "NO_CARRIER";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR_BUSY: return "BUSY";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR_NO_ANSWER: return "NO_ANSWER";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR_DELAYED: return "DELAYED";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR_BLACKLISTED: return "BLACKLISTED";
	case BT_HFP_CLIENT_CMD_COMPLETE_ERROR_CME: return "CME";
	default: return "UNKNOWN";
	}
}

static void OnHfClientVrCmdChanged(const bt_addr_t* addr, bt_hfp_client_vr_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client VR: %s -> %s", addr_str, state == BT_HFP_CLIENT_VR_STATE_STARTED ? "STARTED" : "STOPPED");
}

static void OnHfClientNetworkStateChanged(const bt_addr_t* addr, bt_hfp_client_network_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client network: %s -> %s", addr_str, state == BT_HFP_CLIENT_NETWORK_STATE_AVAILABLE ? "AVAILABLE" : "NOT_AVAILABLE");
}

static void OnHfClientNetworkRoamingChanged(const bt_addr_t* addr, bt_hfp_client_service_type_t type)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client roaming: %s -> %s", addr_str, type == BT_HFP_CLIENT_SERVICE_TYPE_ROAMING ? "ROAMING" : "HOME");
}

static void OnHfClientNetworkSignalChanged(const bt_addr_t* addr, int signal_strength)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client signal: %s -> %d", addr_str, signal_strength);
}

static void OnHfClientBatteryLevelChanged(const bt_addr_t* addr, int battery_level)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client phone battery: %s -> %d", addr_str, battery_level);
}

static void OnHfClientCurrentOperatorChanged(const bt_addr_t* addr, const char* name)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client operator: %s -> %s", addr_str, name ? name : "(null)");
}

static void OnHfClientRespAndHoldChanged(const bt_addr_t* addr, bt_hfp_client_resp_and_hold_t resp_and_hold)
{
	char addr_str[BT_ADDR_STR_LEN];
	const char *state_str = (resp_and_hold == BT_HFP_CLIENT_RESP_AND_HOLD_HELD) ? "HELD" :
		(resp_and_hold == BT_HFP_CLIENT_RESP_AND_HOLD_ACCEPT) ? "ACCEPT" :
		(resp_and_hold == BT_HFP_CLIENT_RESP_AND_HOLD_REJECT) ? "REJECT" : "UNKNOWN";
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client response-hold: %s -> %s", addr_str, state_str);
}

static void OnHfClientClipChanged(const bt_addr_t* addr, const char* number)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client CLIP: %s number=%s", addr_str, number ? number : "(null)");
}

static void OnHfClientCallWaitingChanged(const bt_addr_t* addr, const char* number)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client call waiting: %s number=%s", addr_str, number ? number : "(null)");
}

static void OnHfClientCurrentCallsChanged(const bt_addr_t* addr, int index, bt_hfp_client_call_direction_t dir,
					  bt_hfp_client_call_state_t state, bt_hfp_client_call_mpty_type_t mpty, const char* number)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client current call: %s index=%d dir=%s state=%s mpty=%s number=%s",
	    addr_str, index,
	    dir == BT_HFP_CLIENT_CALL_DIRECTION_INCOMING ? "INCOMING" : "OUTGOING",
	    HfpClientCallStateStr(state),
	    mpty == BT_HFP_CLIENT_CALL_MPTY_TYPE_MULTI ? "MULTI" : "SINGLE",
	    number ? number : "(null)");
}

static void OnHfClientCmdCompleteChanged(const bt_addr_t* addr, bt_hfp_client_cmd_complete_t type, int cme)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client cmd complete: %s result=%s cme=%d", addr_str, HfpClientCmdCompleteStr(type), cme);
}

static void OnHfClientSubscriberInfoChanged(const bt_addr_t* addr, const char* name, bt_hfp_client_subscriber_service_type_t type)
{
	char addr_str[BT_ADDR_STR_LEN];
	const char *type_str = (type == BT_HFP_CLIENT_SERVICE_VOICE) ? "VOICE" :
		(type == BT_HFP_CLIENT_SERVICE_FAX) ? "FAX" : "UNKNOWN";
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client subscriber: %s name=%s type=%s", addr_str, name ? name : "(null)", type_str);
}

static void OnHfClientInBandRingToneChanged(const bt_addr_t* addr, bt_hfp_client_in_band_ring_state_t state)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client in-band ring: %s -> %s", addr_str,
	    state == BT_HFP_CLIENT_IN_BAND_RINGTONE_PROVIDED ? "PROVIDED" : "NOT_PROVIDED");
}

static void OnHfClientLastVoiceTagNumberChanged(const bt_addr_t* addr, const char* number)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client last voice tag: %s number=%s", addr_str, number ? number : "(null)");
}

static void OnHfClientRingIndicationChanged(const bt_addr_t* addr)
{
	char addr_str[BT_ADDR_STR_LEN];
	HfpAddrToStringOrUnknown(addr, addr_str, sizeof(addr_str));
	Log("HFP Client RING indication: %s", addr_str);
}
/******************************************************************************
 **  SCO Audio Callbacks (for phone call audio)
 ******************************************************************************/

static int ScoAudioInit(int sample_rate)
{
	Log("ScoAudioInit: sample_rate=%d Hz", sample_rate);

	// Initialize SCO audio using RTOS audio hardware (TELEPHONE_AUDIO channel)
	int ret = bt_test_sco_audio_rtos_init(sample_rate);
	if (ret == 0) {
		Log("ScoAudioInit: SCO audio initialized successfully (TELEPHONE_AUDIO channel)");
	} else {
		Log("ERROR: ScoAudioInit: Failed to initialize SCO audio, error=%d", ret);
	}

	return ret;
}

static int ScoAudioFeed(uint8_t *data, uint32_t length)
{
	// Feed PCM audio data to hardware for playback (phone call audio from remote)
	// This is called frequently during phone calls, so we minimize logging
	static int feed_count = 0;
	if ((feed_count++ % 128) == 0) {
		Log("ScoAudioFeed: len=%u bytes (call #%d)", length, feed_count);
	}

	// Call RTOS audio hardware API
	return bt_test_sco_audio_rtos_feed(data, length);
}

static int ScoAudioRecordData(uint8_t *output_buf, int output_buf_len)
{
	// Read PCM audio data from microphone for phone call (audio to remote)
	// This is called frequently during phone calls, so we minimize logging
	static int record_count = 0;
	if ((record_count++ % 128) == 0) {
		Log("ScoAudioRecordData: buf_len=%d bytes (call #%d)", output_buf_len, record_count);
	}

	// Call RTOS audio hardware API
	return bt_test_sco_audio_rtos_record_data(output_buf, output_buf_len);
}

static void ScoAudioClose(void)
{
	Log("ScoAudioClose: Closing SCO audio device");

	// Close SCO audio device
	bt_test_sco_audio_rtos_close();

	Log("ScoAudioClose: SCO audio device closed");
}

/******************************************************************************
 **  Audio Callbacks
 ******************************************************************************/

static bt_a2dp_audio_handle_t AudioCreate(int sample_rate, int bits_per_sample, int channel_type, int channel_count)
{
	Log("[A2DP_SINK_TRACE] AudioCreate ENTER rate=%d, bits=%d, type=%d, channels=%d", sample_rate,
	    bits_per_sample, channel_type, channel_count);

	// Convert channel_type to channel count if needed
	// channel_type: 0=mono, 1=stereo (typically)
	// channel_count: actual number of channels
	int channels = (channel_count > 0) ? channel_count : ((channel_type == 1) ? 2 : 1);

	// Calculate period_size (frames per period)
	// Typical values: 512, 1024, 2048 frames
	// For 44.1kHz, 1024 frames = ~23ms latency
	int period_size = 1024; // Default period size in frames

	Log("[A2DP_SINK_TRACE] AudioCreate before bt_test_audio_rtos_open channels=%d period=%d", channels,
	    period_size);
	int ret = bt_test_audio_rtos_open(sample_rate, channels, bits_per_sample, period_size);
	Log("[A2DP_SINK_TRACE] AudioCreate after bt_test_audio_rtos_open ret=%d", ret);
	if (ret != 0) {
		Log("ERROR: AudioCreate: Failed to open RTOS audio device, error=%d", ret);
		return NULL;
	}

	Log("AudioCreate: RTOS audio device opened successfully");
	// Return handle (we use a pointer to a static value as handle)
	static int audio_handle = 1;
	Log("[A2DP_SINK_TRACE] AudioCreate DONE handle=%p", (void *)(intptr_t)audio_handle);
	return (bt_a2dp_audio_handle_t)(intptr_t)audio_handle;
}

static void AudioDelete(bt_a2dp_audio_handle_t handle)
{
	(void)handle;
	// Close RTOS audio hardware
	bt_test_audio_rtos_close();

	Log("AudioDelete: RTOS audio device closed");
}

static void AudioStart(bt_a2dp_audio_handle_t handle)
{
	(void)handle;
	// Audio device is already open, just need to start playback
	// The RTOS audio driver should start automatically when data is fed
	// If explicit start is needed, it would be called here
	Log("AudioStart: RTOS audio playback started");
}

static void AudioStop(bt_a2dp_audio_handle_t handle)
{
	(void)handle;
	// Stop audio playback
	// The RTOS audio driver will stop when no more data is fed
	// If explicit stop is needed, it would be called here
	Log("AudioStop: RTOS audio playback stopped");
}

static void AudioPause(bt_a2dp_audio_handle_t handle)
{
	(void)handle;
	// Pause audio playback
	// Similar to stop, but may keep buffer state
	Log("AudioPause: RTOS audio playback paused");
}

static int AudioWriteData(bt_a2dp_audio_handle_t handle, uint8_t *data, uint32_t len)
{
	static int packet_count = 0;
	if (packet_count++ % 100 == 0) {
		Log("AudioWriteData: handle=%p, len=%u (packet #%d)", handle, len, packet_count);
	}

	// Check if audio device is open
	if (!bt_test_audio_rtos_is_open()) {
		Log("WARNING: AudioWriteData: Audio device not open, discarding data");
		return (int)len; // Return len to indicate "handled" (discarded)
	}

	// Feed audio data to RTOS hardware
	// PTS (Presentation Time Stamp) is set to 0 for now
	// In a real implementation, PTS would be calculated based on sample rate and frame count
	uint32_t pts = 0;
	int ret = bt_test_audio_rtos_feed(data, len, pts);

	if (ret != 0) {
		// Feed failed, but we return len to indicate data was "handled" (discarded)
		// The error is already logged in bt_test_audio_rtos_feed()
		return (int)len;
	}

	// Success - data was fed to hardware
	return (int)len;
}

static void AudioSetGain(bt_a2dp_audio_handle_t handle, float gain)
{
	Log("AudioSetGain: handle=%p, gain=%f", handle, gain);

	// Set audio gain/volume
	// The RTOS audio driver may have its own volume control API
	// For now, we just log the gain value
	// TODO: Implement volume control if RTOS audio driver supports it
	Log("AudioSetGain: Volume set to %.2f (RTOS audio driver volume control not yet implemented)", gain);
}

/******************************************************************************
 **  A2DP Source PCM Record Callbacks (DUT -> BT speaker)
 **  Note: Source encoder pulls PCM via record_read() (pull model).
 ******************************************************************************/
typedef struct {
	uint8_t *buf;
	uint32_t cap;
	uint32_t head;
	uint32_t tail;
	uint32_t len;
	pthread_mutex_t mu;
	pthread_cond_t cv;
} pcm_ring_t;

static pcm_ring_t s_src_rb;
static pthread_t s_src_cap_thread;
static bool s_src_cap_thread_running = false;
static bool s_src_cap_thread_stop = false;
static bool s_src_cap_log_once = false;
static uint32_t s_src_rb_high_wm = 0;

static void pcm_ring_reset(pcm_ring_t *rb)
{
	rb->head = 0;
	rb->tail = 0;
	rb->len = 0;
}

static void pcm_ring_init(pcm_ring_t *rb, uint32_t cap)
{
	memset(rb, 0, sizeof(*rb));
	rb->cap = cap;
	rb->buf = (uint8_t *)malloc(cap);
	pthread_mutex_init(&rb->mu, NULL);
	pthread_cond_init(&rb->cv, NULL);
	pcm_ring_reset(rb);
}

static void pcm_ring_deinit(pcm_ring_t *rb)
{
	if (rb->buf) {
		free(rb->buf);
		rb->buf = NULL;
	}
	pthread_cond_destroy(&rb->cv);
	pthread_mutex_destroy(&rb->mu);
	memset(rb, 0, sizeof(*rb));
}

static void pcm_ring_drop_oldest_locked(pcm_ring_t *rb, uint32_t drop)
{
	if (drop >= rb->len) {
		pcm_ring_reset(rb);
		return;
	}
	rb->tail = (rb->tail + drop) % rb->cap;
	rb->len -= drop;
}

static void pcm_ring_push(pcm_ring_t *rb, const uint8_t *data, uint32_t n)
{
	if (rb->buf == NULL || rb->cap == 0 || data == NULL || n == 0)
		return;

	pthread_mutex_lock(&rb->mu);

	/* If incoming chunk bigger than ring, keep newest tail. */
	if (n > rb->cap) {
		data += (n - rb->cap);
		n = rb->cap;
	}

	/* Ensure space by dropping oldest (avoid adding latency). */
	uint32_t space = rb->cap - rb->len;
	if (n > space) {
		pcm_ring_drop_oldest_locked(rb, n - space);
	}

	/* Copy in two segments if wrap. */
	uint32_t first = rb->cap - rb->head;
	if (first > n) first = n;
	memcpy(rb->buf + rb->head, data, first);
	if (n > first) {
		memcpy(rb->buf, data + first, n - first);
	}
	rb->head = (rb->head + n) % rb->cap;
	rb->len += n;

	pthread_cond_signal(&rb->cv);
	pthread_mutex_unlock(&rb->mu);
}

static uint32_t pcm_ring_pop(pcm_ring_t *rb, uint8_t *out, uint32_t n)
{
	if (rb->buf == NULL || rb->cap == 0 || out == NULL || n == 0)
		return 0;

	pthread_mutex_lock(&rb->mu);
	uint32_t take = (rb->len >= n) ? n : rb->len;
	uint32_t first = rb->cap - rb->tail;
	if (first > take) first = take;
	memcpy(out, rb->buf + rb->tail, first);
	if (take > first) {
		memcpy(out + first, rb->buf, take - first);
	}
	rb->tail = (rb->tail + take) % rb->cap;
	rb->len -= take;
	pthread_mutex_unlock(&rb->mu);
	return take;
}

static uint32_t pcm_ring_len(pcm_ring_t *rb)
{
	pthread_mutex_lock(&rb->mu);
	uint32_t n = rb->len;
	pthread_mutex_unlock(&rb->mu);
	return n;
}

static void *A2dpSrcCaptureThread(void *arg)
{
	(void)arg;
	/* Read in larger chunks to amortize IOCTL overhead. */
	enum { kReadChunk = 4096 };
	uint8_t tmp[kReadChunk];

	while (!s_src_cap_thread_stop) {
		/* If buffer is high, back off a bit to save CPU. */
		if (s_src_rb_high_wm != 0 && pcm_ring_len(&s_src_rb) >= s_src_rb_high_wm) {
			usleep(2000);
			continue;
		}

		int r = bt_test_audio_rtos_record_data(tmp, (int)sizeof(tmp));
		if (r > 0) {
			pcm_ring_push(&s_src_rb, tmp, (uint32_t)r);
			if (!s_src_cap_log_once) {
				Log("A2DP Source capture thread running: chunk=%u rb_cap=%u",
				    (unsigned)sizeof(tmp), (unsigned)s_src_rb.cap);
				s_src_cap_log_once = true;
			}
		} else {
			/* Non-blocking: no data yet, avoid busy-spin. */
			usleep(1000);
		}
	}
	return NULL;
}

static int A2dpSrcRecordOpen(int sample_rate, int channel, int bitdepth, int period_size)
{
	int ret;
	int actual_rate = 0;
	int actual_ch = 0;
	int actual_bits = 0;
	int actual_period = 0;

	Log("A2DP Source PCM open request: %d Hz, ch=%d, bits=%d, period_size=%d",
	    sample_rate, channel, bitdepth, period_size);
	ret = bt_test_audio_rtos_record_open(sample_rate, channel, bitdepth, period_size);
	if (ret == 0) {
		bt_test_audio_rtos_record_get_state(&actual_rate, &actual_ch, &actual_bits, &actual_period);
		Log("A2DP Source PCM open actual: %d Hz, ch=%d, bits=%d, period_size=%d",
		    actual_rate, actual_ch, actual_bits, actual_period);

		/* Start capture thread + ring buffer */
		uint32_t bytes_per_sec = (uint32_t)actual_rate * (uint32_t)actual_ch * 2U;
		uint32_t rb_cap = bytes_per_sec / 10U; /* ~100ms */
		//if (rb_cap < 32768U) rb_cap = 32768U;
		if (rb_cap > 262144U) rb_cap = 262144U;
		/* Align cap to 512 for easier debugging. */
		rb_cap = (rb_cap + 511U) & ~511U;

		if (s_src_rb.buf == NULL) {
			pcm_ring_init(&s_src_rb, rb_cap);
			s_src_rb_high_wm = (rb_cap * 3U) / 4U;
		} else {
			pthread_mutex_lock(&s_src_rb.mu);
			pcm_ring_reset(&s_src_rb);
			pthread_mutex_unlock(&s_src_rb.mu);
		}
		s_src_cap_thread_stop = false;
		s_src_cap_log_once = false;
		if (!s_src_cap_thread_running) {
			if (pthread_create(&s_src_cap_thread, NULL, A2dpSrcCaptureThread, NULL) == 0) {
				s_src_cap_thread_running = true;
			} else {
				Log("ERROR: failed to create capture thread");
			}
		}
	}
	return ret;
}

static void A2dpSrcRecordClose(void)
{
	Log("A2DP Source PCM close");
	if (s_src_cap_thread_running) {
		s_src_cap_thread_stop = true;
		pthread_join(s_src_cap_thread, NULL);
		s_src_cap_thread_running = false;
	}
	if (s_src_rb.buf != NULL) {
		pcm_ring_deinit(&s_src_rb);
	}
	bt_test_audio_rtos_record_close();
}

static int A2dpSrcRecordRead(uint8_t *output_buf, uint32_t output_buf_len)
{
	/* Return bytes read; negative on error. */
	static uint32_t s_read_cnt = 0;
	int n = 0;
	static bool s_silence_log_once = false;

	if (output_buf == NULL || output_buf_len == 0) {
		return 0;
	}

	/* Serve from ring buffer; inject silence if not enough. */
	uint32_t got = pcm_ring_pop(&s_src_rb, output_buf, output_buf_len);
	if (got < output_buf_len) {
		memset(output_buf + got, 0, output_buf_len - got);
		n = (int)output_buf_len;
		if (1)/*(!s_silence_log_once)*/ {
			Log("A2DP Source PCM read: rb underflow, injecting silence (need=%lu got=%lu)",
			    (unsigned long)output_buf_len, (unsigned long)got);
			s_silence_log_once = true;
		}
	} else {
		n = (int)got;
	}

out:
	if ((s_read_cnt++ % 512U) == 0U) {
		Log("A2DP Source PCM read: req=%lu ret=%d (cnt=%lu)",
		    (unsigned long)output_buf_len, n, (unsigned long)s_read_cnt);
	}
	return n;
}

static bt_a2dp_src_pcm_callbacks_t s_a2dp_src_audio_callbacks = {
	.audio_record_open = A2dpSrcRecordOpen,
	.audio_record_close = A2dpSrcRecordClose,
	.audio_record_read = A2dpSrcRecordRead,
};

static bt_a2dp_audio_callbacks_t s_audio_callbacks = {
	.audio_create = AudioCreate,
	.audio_delete = AudioDelete,
	.audio_start = AudioStart,
	.audio_stop = AudioStop,
	.audio_pause = AudioPause,
	.audio_write_data = AudioWriteData,
	.audio_set_gain = AudioSetGain,
};

/******************************************************************************
 **  Stack Dump and Trace Commands
 ******************************************************************************/

static void DoDump(char UNUSED *p)
{
	Log("=== Dumping Bluetooth Stack State ===");

	int ret = bt_debug_dump_stack(-1); // -1 means use stdout
	if (ret == 0) {
		Log("=== Stack State Dump Complete ===");
	} else {
		Log("ERROR: Failed to dump stack state");
		Log("  Make sure Bluetooth stack is initialized");
	}
}

static void DoTrace(char *p)
{
	SkipBlanks(&p);

	// Check if it's "show" command
	if (strncmp(p, "show", 4) == 0 && (p[4] == '\0' || p[4] == ' ' || p[4] == '\t')) {
		Log("=== Current Trace Levels ===");

		bt_debug_trace_levels_t levels;
		if (bt_debug_get_trace_levels(&levels) == 0) {
			Log("  BTM (Bluetooth Manager): %d", levels.btm);
			Log("  HCI: %d", levels.hci);
			Log("  L2CAP: %d", levels.l2cap);
			Log("  RFCOMM: %d", levels.rfcomm);
			Log("  AVDTP: %d", levels.avdt);
			Log("  AVRCP: %d", levels.avrc);
			Log("  A2DP: %d", levels.a2dp);
			Log("  SDP: %d", levels.sdp);
			Log("  SMP: %d", levels.smp);
			Log("  BTAPP (Application): %d", levels.btapp);
		} else {
			Log("ERROR: Failed to get trace levels");
		}
		Log("");
		Log("Trace Level Values:");
		Log("  0 = NONE (No trace messages)");
		Log("  1 = ERROR (Error condition trace messages)");
		Log("  2 = WARNING (Warning condition trace messages)");
		Log("  3 = API (API traces)");
		Log("  4 = EVENT (Debug messages for events)");
		Log("  5 = DEBUG (Full debug messages)");
		Log("  6 = VERBOSE (Verbose messages)");
		return;
	}

	// Parse module name
	char module[32];
	GetString(&p, module, sizeof(module));

	if (strlen(module) == 0) {
		Log("Usage: trace [all|<module>] <level>");
		Log("       trace show");
		Log("");
		Log("Modules: all, btm, hci, l2cap, rfcomm, avdt, avrc, a2dp, sdp, smp, btapp");
		Log("Level: 0=NONE, 1=ERROR, 2=WARNING, 3=API, 4=EVENT, 5=DEBUG, 6=VERBOSE");
		Log("");
		Log("Examples:");
		Log("  trace all 5        # Set all modules to DEBUG level");
		Log("  trace btm 6        # Set BTM to VERBOSE level");
		Log("  trace show         # Show current trace levels");
		return;
	}

	// Parse level
	int level = GetInt(&p, -1);
	if (level < 0 || level > 6) {
		Log("ERROR: Invalid trace level. Must be 0-6");
		Log("  0=NONE, 1=ERROR, 2=WARNING, 3=API, 4=EVENT, 5=DEBUG, 6=VERBOSE");
		return;
	}

	const char *level_names[] = { "NONE", "ERROR", "WARNING", "API", "EVENT", "DEBUG", "VERBOSE" };

	// Map module name to enum
	bt_debug_trace_module_t module_enum;
	if (strcmp(module, "all") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_ALL;
	} else if (strcmp(module, "btm") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_BTM;
	} else if (strcmp(module, "hci") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_HCI;
	} else if (strcmp(module, "l2cap") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_L2CAP;
	} else if (strcmp(module, "rfcomm") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_RFCOMM;
	} else if (strcmp(module, "avdt") == 0 || strcmp(module, "avdtp") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_AVDT;
	} else if (strcmp(module, "avrc") == 0 || strcmp(module, "avrcp") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_AVRC;
	} else if (strcmp(module, "a2dp") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_A2DP;
	} else if (strcmp(module, "sdp") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_SDP;
	} else if (strcmp(module, "smp") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_SMP;
	} else if (strcmp(module, "btapp") == 0 || strcmp(module, "app") == 0) {
		module_enum = BT_DEBUG_TRACE_MODULE_BTAPP;
	} else {
		Log("ERROR: Unknown module: %s", module);
		Log("Available modules: all, btm, hci, l2cap, rfcomm, avdt, avrc, a2dp, sdp, smp, btapp");
		return;
	}

	// Set trace level
	int old_level = bt_debug_set_trace_level(module_enum, (uint8_t)level);
	if (old_level >= 0) {
		if (module_enum == BT_DEBUG_TRACE_MODULE_ALL) {
			Log("?? All modules set to %s level (%d)", level_names[level], level);
		} else {
			Log("?? %s trace level: %d -> %d (%s)", module, old_level, level, level_names[level]);
		}
	} else {
		Log("ERROR: Failed to set trace level");
	}
}

/******************************************************************************
 **  Memory Info Command
 ******************************************************************************/
extern char *mem_stats(void);
static void DoMem(char *p)
{
	(void)p;

	char* mem_info = mem_stats();
    Log("mem_info = %s\n",mem_info);
    return;
}

/******************************************************************************
 **  Auto-reconnect Command
 ******************************************************************************/

static void DoAutoreconnect(char *p)
{
	char sub[16];
	GetString(&p, sub, sizeof(sub));

	if (sub[0] == '\0' || strcmp(sub, "list") == 0) {
		/* No arg or "list": show status and priority list */
		Log("Auto-reconnect: %s", g_autoreconnect_enabled ? "ON" : "OFF");
		load_autoreconnect_list();
		if (g_autoreconnect_count == 0) {
			Log("  Priority list: (empty)");
		} else {
			Log("  Priority list (%d devices, 1=try first):", g_autoreconnect_count);
			for (int i = 0; i < g_autoreconnect_count; i++) {
				char addr_str[BT_ADDR_STR_LEN];
				bt_addr_to_string(&g_autoreconnect_list[i].addr, addr_str);
				Log("    #%d %s", g_autoreconnect_list[i].priority, addr_str);
			}
		}
		Log("  Usage: autoreconnect on|off|now|add|remove|reorder");
		return;
	}

	if (strcmp(sub, "on") == 0) {
		g_autoreconnect_enabled = true;
		Log("Auto-reconnect: enabled (connect by priority when BT turns ON)");
		return;
	}
	if (strcmp(sub, "off") == 0) {
		g_autoreconnect_enabled = false;
		Log("Auto-reconnect: disabled");
		return;
	}
	if (strcmp(sub, "clear") == 0) {
		clear_autoreconnect_list();
		return;
	}
	if (strcmp(sub, "now") == 0) {
		if (!g_adapter_enabled) {
			Log("Auto-reconnect: Bluetooth must be enabled first");
			return;
		}
		if (classic_only_autoreconnect_needs_profiles() &&
		    !classic_profiles_ready_for_autoreconnect()) {
			g_autoreconnect_pending_classic_profiles = true;
			Log("Auto-reconnect: classic-only profiles not ready; run 'init' first");
			return;
		}
		try_connect_priority_list();
		return;
	}
	if (strcmp(sub, "add") == 0) {
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			Log("Usage: autoreconnect add <addr>");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address: %s", addr_str);
			return;
		}
		add_device_to_priority_list(&addr);
		Log("Auto-reconnect: added %s (priority 1)", addr_str);
		return;
	}
	if (strcmp(sub, "remove") == 0) {
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			Log("Usage: autoreconnect remove <addr>");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address: %s", addr_str);
			return;
		}
		remove_device_from_priority_list(&addr);
		Log("Auto-reconnect: removed %s", addr_str);
		return;
	}
	if (strcmp(sub, "reorder") == 0) {
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		int new_prio = GetInt(&p, -1);
		if (addr_str[0] == '\0' || new_prio < 1 || new_prio > MAX_AUTORECONNECT_DEVICES) {
			Log("Usage: autoreconnect reorder <addr> <1-%d>", MAX_AUTORECONNECT_DEVICES);
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address: %s", addr_str);
			return;
		}
		load_autoreconnect_list();
		int idx = -1;
		for (int i = 0; i < g_autoreconnect_count; i++) {
			if (bt_addr_equal(&addr, &g_autoreconnect_list[i].addr)) {
				idx = i;
				break;
			}
		}
		if (idx < 0) {
			Log("Auto-reconnect: %s not in list", addr_str);
			return;
		}
		autoreconnect_entry_t tmp = g_autoreconnect_list[idx];
		/* Remove from current position */
		for (int i = idx; i < g_autoreconnect_count - 1; i++)
			g_autoreconnect_list[i] = g_autoreconnect_list[i + 1];
		g_autoreconnect_count--;
		/* Insert at new position (1-based -> 0-based) */
		int insert_at = new_prio - 1;
		if (insert_at > g_autoreconnect_count)
			insert_at = g_autoreconnect_count;
		for (int i = g_autoreconnect_count; i > insert_at; i--)
			g_autoreconnect_list[i] = g_autoreconnect_list[i - 1];
		g_autoreconnect_list[insert_at] = tmp;
		g_autoreconnect_list[insert_at].priority = insert_at + 1;
		g_autoreconnect_count++;
		for (int i = 0; i < g_autoreconnect_count; i++)
			g_autoreconnect_list[i].priority = i + 1;
		save_autoreconnect_list();
		Log("Auto-reconnect: %s moved to priority %d", addr_str, new_prio);
		return;
	}

	Log("Usage: autoreconnect [on|off|clear|now|list|add|remove|reorder]");
}

static void DoBlehidonly(char *p)
{
	char adv_name[128];
	char disc_name[32];
	char cmd[192];
	const char *name = "HBT-IOS-BLE";
	const char *disc = "keyboard";

	GetString(&p, adv_name, sizeof(adv_name));
	GetString(&p, disc_name, sizeof(disc_name));

	if (adv_name[0] != '\0')
		name = adv_name;
	if (disc_name[0] != '\0')
		disc = disc_name;

	if (g_blehidonly_skip_bredr_sdp_active) {
		if (strcmp(disc, "keyboard") == 0 || strcmp(disc, "2") == 0) {
			Log("BLE-only temporary override: forcing requested keyboard profile to mouse for pairing-model comparison");
		}
		disc = "mouse";
	}

	Log("=== BLE HID only quick setup ===");
	Log("  adv_name=%s disc=%s", name, disc);
	Log("  BLE-only policy: no Classic profiles, HID CoD only, non-keyboard HID over BLE only");

	g_autoreconnect_enabled = false;
	Log("Auto-reconnect: disabled for BLE-only test");
	clear_autoreconnect_list();
	btif_dm_set_profile_autorestore_default(0);
	g_blehidonly_skip_bredr_sdp_active = true;
	btif_dm_set_hudi_ble_only_skip_bredr_sdp(1);
	BleAdvertiserHciInterface_SetForceLegacyForTesting(true);
	if (g_hudihid_public_addr_valid && g_hudihid_random_addr) {
		g_hudihid_random_addr = false;
		BleAdvertisingManager_SetForceRandomAddressForTesting(false);
		Log("BLE-only: public BD_ADDR override active, disabling static-random advertiser mode");
	}
	BleAdvertisingManager_SetForceRandomAddressForTesting(g_hudihid_random_addr ? 1 : 0);
	Log("BLE-only: init_default profile_autorestore=0");
	Log("BLE-only: skip_bredr_sdp=%d",
	    btif_dm_get_hudi_ble_only_skip_bredr_sdp());
	Log("BLE-only: force_legacy_adv=1");
	Log("BLE-only: advertiser address mode=%s",
	    g_hudihid_random_addr ? "static-random" : "fixed-public");
	if (g_hudihid_public_addr_valid) {
		char public_addr[BT_ADDR_STR_LEN];
		bt_addr_to_string(&g_hudihid_public_addr, public_addr);
		Log("BLE-only: controller public BD_ADDR override=%s", public_addr);
	} else {
		Log("BLE-only: controller public BD_ADDR override=(none)");
	}

	if (g_hudi_hid_inited || g_hudihid_adv_by_rf_on) {
		char rf_off_cmd[] = "rf_off";
		DoHudihid(rf_off_cmd);
	}

	{
		char unbond_all_cmd[] = "all";
		DoUnbond(unbond_all_cmd);
	}

	if (!g_adapter_enabled) {
		Log("BLE-only: enabling adapter...");
		DoEnable(NULL);
		/*
		 * bt_adapter_enable() is async. DoEnable() only requests bring-up;
		 * wait for BT_STATE_ON (shared USB/WiFi can make HCI + FWCFG slower).
		 */
		{
			int timeout_ms = 15000;
			const int interval_ms = 100;

			while (!g_adapter_enabled && timeout_ms > 0) {
				usleep(interval_ms * 1000);
				timeout_ms -= interval_ms;
			}
		}
		if (!g_adapter_enabled) {
			Log("BLE-only aborted: adapter is still OFF after wait "
			    "(HCI/FWCFG did not reach BT_STATE_ON)");
			return;
		}
		Log("BLE-only: adapter ON");
	}

	{
		char bleio_cmd[] = "3";
		char flags_cmd[] = "0";
		char keep_cmd[] = "classic_keep 0";
		char fallback_cmd[] = "classic_fallback 0";
		char dual_flags_cmd[] = "dual_flags 0";

		DoBleio(bleio_cmd);
		DoBleadvflags(flags_cmd);
		DoHudihid(keep_cmd);
		DoHudihid(fallback_cmd);
		DoHudihid(dual_flags_cmd);
	}

	snprintf(cmd, sizeof(cmd), "adv_name_set %s", name);
	DoHudihid(cmd);
	snprintf(cmd, sizeof(cmd), "disc_set %s", disc);
	DoHudihid(cmd);
	Log("BLE-only: requested HID profile='%s'", disc);
	{
		uint32_t cod = 0xffffffffU;
		uint32_t requested_cod = HudihidCodFromDiscType(g_hudi_hid_disc_type);
		int cod_status = bt_adapter_set_cod(requested_cod);
		int cod_get_status = bt_adapter_get_cod(&cod);
		Log("BLE-only: pre-rf_on HID CoD force status=%d requested=0x%06X readback_status=%d cod=0x%06X",
		    cod_status, requested_cod & 0xFFFFFFU, cod_get_status, cod & 0xFFFFFFU);
	}
	Log("BLE-only: adapter bring-up will be handled by hudihid rf_on after profile fields are set");
	{
		char rf_on_cmd[] = "rf_on";
		DoHudihid(rf_on_cmd);
	}

	Log("BLE-only quick setup done");
	Log("  next: pair phone with BLE name '%s'", name);
}

/******************************************************************************
 **  Command Table (one command -> one API, see APP_API_TEST_PLAN.md)
 ******************************************************************************/

typedef struct {
	const char *name;
	void (*handler)(char *p);
	const char *help;
	const char *api;
	const char *cat;  /* "common" | "EDR" | "BLE": shared / Classic BT (EDR) / BLE */
} ConsoleCommand;

static void DoHelp(char *p);
static void DoQuit(char *p);
static void DoBg(char *p);
static void DoInit(char *p);
static void DoInitSrc(char *p);
static void DoEnable(char *p);
static void DoDisable(char *p);
static void DoGetname(char *p);
static void DoSetname(char *p);
static void DoGetaddr(char *p);
static void DoIsenabled(char *p);
static void DoGetscanmode(char *p);
static void DoScan(char *p);
static void DoScanstop(char *p);
static void DoIsdiscovering(char *p);
static void DoList(char *p);
static void DoConnlist(char *p);
static void DoBonded(char *p);
static void DoClear(char *p);
static void DoDiscoverable(char *p);
static void DoGetcod(char *p);
static void DoSetcod(char *p);
static void DoSetappearance(char *p);
static void DoEirset(char *p);
static void DoEirget(char *p);
static void DoEirparse(char *p);
static void DoFastForward(char *p);
static void DoRewind(char *p);
static void DoPlay(char *p);
static void DoPause(char *p);
static void DoStop(char *p);
static void DoNext(char *p);
static void DoPrev(char *p);
static void DoVolume(char *p);
static void DoAvrcpState(char *p);
static void DoAvrcpMeta(char *p);
static void DoAvrcpPos(char *p);
static void DoLyrics(char *p);
static void DoAvrcpInfo(char *p);
static void DoGetcoverart(char *p);
static void DoTestcoverart(char *p);
static void DoConnect(char *p);
static void DoDisconnect(char *p);
static void DoA2dpSrcConnect(char *p);
static void DoA2dpSrcActive(char *p);
static void DoA2dpSrcStart(char *p);
static void DoA2dpSrcStop(char *p);
static void DoA2dpSrcRecordSource(char *p);
static void DoHfpConnect(char *p);
static void DoHfpDisconnect(char *p);
static void DoHfpAnswer(char *p);
static void DoHfpReject(char *p);
static void DoHfpHangup(char *p);
static void DoHfpCalls(char *p);
static void DoHfpAudioOn(char *p);
static void DoHfpAudioOff(char *p);
static void DoHfpDial(char *p);
static void DoIsconnected(char *p);
static void DoGetinfo(char *p);
static void DoUnbond(char *p);
static void DoPair(char *p);
static void DoSdpadd(char *p);
static void DoSdpremove(char *p);
static void DoSdpquery(char *p);
static void DoPbapContacts(char *p);
static void DoPbapCalls(char *p);
static void DoCarplayTest(char *p);
static void DoCarplayTestClient(char *p);
static void DoSetCarplayEirUuid(char *p);
static void DoRemoveCarplayEirUuid(char *p);

static void DoBlescan(char *p);
static void DoBlescanstop(char *p);
static void DoBlescanning(char *p);
static void DoBleconnect(char *p);
static void DoBledisconnect(char *p);
static void DoBleconn(char *p);
static void DoBleconninfo(char *p);
static void DoBleconnparam(char *p);
static void DoBlerssi(char *p);
static void DoBlepair(char *p);
static void DoBlewhitelist(char *p);
static void DoBleadvertise(char *p);
static void DoBleadvertisestop(char *p);
static void DoIsbleadv(char *p);
static void DoBleadvflags(char *p);
static void DoBletest(char *p);
static void DoDualtest(char *p);
static void DoDualprofilemode(char *p);
static void DoProfileAutorestore(char *p);
static void DoGattadd(char *p);
static void DoGattreadcb(char *p);
static void DoGattwritecb(char *p);
static void DoGattnotify(char *p);
static void DoGattindicate(char *p);
static void DoGattdiscsvc(char *p);
static void DoGattdiscchar(char *p);
static void DoGattread(char *p);
static void DoGattwrite(char *p);
static void DoGattsubscribe(char *p);
static void DoGattmtu(char *p);
static void DoHidreport(char *p);
static void DoHidmouse(char *p);
static void DoHidstress(char *p);
static void DoHidstress2(char *p);
static void DoPasskey(char *p);
static void DoIo(char *p);
static void DoBleio(char *p);
static void DoBlephy(char *p);
static void DoAncstest(char *p);
static void DoDump(char *p);
static void DoTrace(char *p);

void DoIosdual(char *p);

static const ConsoleCommand g_commands[] = {
	/* common: shared commands (adapter/device list/connect/pair etc.), usable for both EDR and BLE */
	{ "help",        DoHelp,             "Show this help (command -> API)",                    "??",                    "common" },
	{ "quit",        DoQuit,             "Exit program",                                       "??",                    "common" },
	{ "exit",        DoQuit,             "Exit program",                                       "??",                    "common" },
	{ "bg",          DoBg,               "Background running",                                  "??",                    "common" },
	{ "init",        DoInit,             "After enable ON: init A2DP Sink + HFP Client (classic-only)", "bt_a2dp_register_callbacks + bt_hfp_client_init", "common" },
	{ "init_src",    DoInitSrc,         "Initialize adapter + A2DP Source (DUT -> BT speaker)", "bt_adapter_init + bt_a2dp_src_*", "common" },
	{ "enable",      DoEnable,           "Enable Bluetooth adapter",                           "bt_adapter_enable",     "common" },
	{ "disable",     DoDisable,          "Disable Bluetooth adapter",                         "bt_adapter_disable",    "common" },
	{ "getname",     DoGetname,          "Get adapter name",                                   "bt_adapter_get_name",   "common" },
	{ "setname",     DoSetname,          "<name> Set adapter name",                            "bt_adapter_set_name",   "common" },
	{ "getaddr",     DoGetaddr,          "Get adapter address",                               "bt_adapter_get_address","common" },
	{ "isenabled",   DoIsenabled,        "Query adapter enabled state",                        "bt_adapter_is_enabled", "common" },
	{ "getscanmode", DoGetscanmode,      "Get scan mode",                                      "bt_adapter_get_scan_mode", "common" },
	{ "bonded",      DoBonded,           "List bonded devices",                                "bt_device_get_bonded_devices", "common" },
	{ "clear",       DoClear,            "Clear device list",                                  "bt_test_clear_device_list", "common" },
	{ "discoverable", DoDiscoverable,    "[mode] Set discoverable (0/1/2)",                    "bt_test_set_discoverable", "common" },
	{ "connect",     DoConnect,          "<addr> Connect device",                             "bt_device_connect",     "common" },
	{ "disconnect",  DoDisconnect,       "<addr> Disconnect only, bond kept (Classic + BLE)",            "bt_device_disconnect + bt_ble_disconnect", "common" },
	{ "a2dp_src_connect", DoA2dpSrcConnect, "<addr> Connect A2DP Source profile to BT speaker", "bt_a2dp_src_connect", "EDR" },
	{ "a2dp_src_active",  DoA2dpSrcActive,  "<addr> Set active A2DP Source output device", "bt_a2dp_src_set_active_device", "EDR" },
	{ "a2dp_src_start",   DoA2dpSrcStart,   "Start A2DP Source streaming (encoder pull PCM)", "bt_a2dp_src_start_stream", "EDR" },
	{ "a2dp_src_stop",    DoA2dpSrcStop,    "Stop A2DP Source streaming", "bt_a2dp_src_stop_stream", "EDR" },
	{ "a2dp_src_recsrc",  DoA2dpSrcRecordSource, "<audpad|audpadb|hdmirx> Set I2S RX pcm_source (may fix echo)", "bt_test_audio_rtos_record_set_source", "EDR" },
	{ "isconnected", DoIsconnected,      "<addr> Query connected",                             "bt_device_is_connected","common" },
	{ "getinfo",     DoGetinfo,          "<addr> Get device info",                            "bt_device_get_info",    "common" },
	{ "unbond",      DoUnbond,           "<addr|all> Remove bond",                             "bt_device_delete_bonded_device", "common" },
	{ "connlist",    DoConnlist,         "List EDR + BLE connections",                         "bt_device_is_connected + bt_ble_get_all_connections", "common" },
	{ "dump",        DoDump,             "Dump stack state",                                  "bt_debug_dump_stack",   "common" },
	{ "mem",         DoMem,              "Show heap usage (mallinfo)",                        "mallinfo()",            "common" },
	{ "trace",       DoTrace,            "[all|<module>] <level> | trace show",               "bt_debug_set_trace_level etc", "common" },
	{ "autoreconnect", DoAutoreconnect,  "[on|off|clear|now|list|add|remove|reorder] Multi-device priority reconnect", "autoreconnect_list.conf", "common" },
	/* EDR: Classic Bluetooth (scan/SDP/AVRCP/EIR/COD etc.) */
	{ "scan",        DoScan,             "Start Classic discovery",                            "bt_device_start_discovery", "EDR" },
	{ "scanstop",    DoScanstop,         "Stop Classic discovery",                             "bt_device_cancel_discovery", "EDR" },
	{ "isdiscovering", DoIsdiscovering,  "Query Classic discovery state",                     "bt_device_is_discovering", "EDR" },
	{ "list",        DoList,             "List discovered devices",                            "PrintDeviceList",       "EDR" },
	{ "getcod",      DoGetcod,           "Get Class of Device",                               "bt_test_get_cod",       "EDR" },
	{ "setcod",      DoSetcod,           "Set COD to Car Audio",                              "bt_test_set_cod_car_audio", "EDR" },
	{ "io",          DoIo,               "<0-4> Set Classic IO Cap (0:Disp, 1:YesNo, 2:Kbd, 3:None, 4:KbdDisp)", "bt_adapter_set_property", "EDR" },
	{ "eirset",      DoEirset,           "[name] [uuid...] Set EIR fields",                    "bt_classic_set_eir_fields", "EDR" },
	{ "eirget",      DoEirget,           "<addr> Get remote EIR",                              "bt_classic_get_remote_eir", "EDR" },
	{ "eirparse",    DoEirparse,         "<hex> Parse EIR hex",                                "bt_classic_parse_eir",  "EDR" },
	{ "play",        DoPlay,             "AVRCP Play",                                         "bt_avrcp_play",         "EDR" },
	{ "ff",          DoFastForward,      "AVRCP Fast Forward",                                 "bt_avrcp_fast_forward", "EDR" },
	{ "rew",         DoRewind,           "AVRCP Rewind",                                       "bt_avrcp_rewind",       "EDR" },
	{ "pause",       DoPause,            "AVRCP Pause",                                       "bt_avrcp_pause",        "EDR" },
	{ "next",        DoNext,             "AVRCP Next",                                         "bt_avrcp_next",         "EDR" },
	{ "prev",        DoPrev,             "AVRCP Previous",                                     "bt_avrcp_previous",     "EDR" },
	{ "volume",      DoVolume,           "<0-127> AVRCP set remote (phone) volume (reverse)",  "bt_avrcp_set_volume",   "EDR" },
	{ "testcoverart", DoTestcoverart,    "AVRCP Cover art test",                               "bt_avrcp_get_cover_art_image", "EDR" },
	{ "pair",        DoPair,             "<addr> Start pairing",                              "bt_classic_start_pairing", "EDR" },
	{ "sdpadd",      DoSdpadd,           "Add test SDP service",                              "bt_classic_sdp_add_service", "EDR" },
	{ "sdpremove",   DoSdpremove,        "<handle> Remove SDP service",                       "bt_classic_sdp_remove_service", "EDR" },
	{ "sdpquery",    DoSdpquery,         "<addr> [uuid] Query remote SDP",                    "bt_classic_sdp_query_service", "EDR" },
	{ "pbap_contacts", DoPbapContacts, "[addr] Pull PBAP phonebook contacts", "bt_pbap_pull_phonebook", "EDR" },
	{ "pbap_calls", DoPbapCalls, "[addr] Pull PBAP call history", "bt_pbap_pull_call_history", "EDR" },
	{ "carplay_test", DoCarplayTest,      "[channel] CarPlay iAP2 handshake test server (0=auto 1-30)", "bt_rfcomm_* + socket", "EDR" },
	{ "carplay_connect", DoCarplayTestClient, "<addr> [channel] CarPlay iAP2 handshake test client", "bt_rfcomm_* + socket", "EDR" },
	{ "set_eir_uuid", DoSetCarplayEirUuid, "<index> <uuid> Set custom EIR UUID (0-7, 32 hex)", "bt_classic_eir_add_custom_uuid", "EDR" },
	{ "remove_eir_uuid", DoRemoveCarplayEirUuid, "<index> Remove custom EIR UUID (0-7)",       "bt_classic_eir_remove_custom_uuid", "EDR" },
	/* BLE: Low Energy (scan/connect/GATT/advertise etc.); bledisconnect/bleconndisc share the same implementation */
	{ "setappearance", DoSetappearance,  "<val> Set BLE appearance (e.g. phone 0x0040, car 0x0280)", "bt_adapter_set_appearance", "BLE" },
	{ "blescan",     DoBlescan,          "[wl|whitelist] Start BLE scan; wl=whitelist only",   "bt_ble_start_scan",    "BLE" },
	{ "blescanstop", DoBlescanstop,      "Stop BLE scan",                                      "bt_ble_stop_scan",     "BLE" },
	{ "blescanning", DoBlescanning,      "Query BLE scan state",                               "bt_ble_is_scanning",    "BLE" },
	{ "bleconnect",  DoBleconnect,       "<addr> GATT client connect",                        "bt_ble_gatt_connect",   "BLE" },
	{ "bledisconnect", DoBledisconnect,  "<addr> BLE disconnect (client+server)",              "bt_ble_disconnect",     "BLE" },
	{ "bleconndisc", DoBledisconnect,    "<addr> BLE disconnect (alias of bledisconnect)",     "bt_ble_disconnect",     "BLE" },
	{ "bleconn",     DoBleconn,          "<addr> BLE connect",                                 "bt_ble_connect",        "BLE" },
	{ "bleconninfo", DoBleconninfo,      "<addr> BLE connection info",                        "bt_ble_get_connection_info", "BLE" },
	{ "bleconnparam", DoBleconnparam,    "<addr> [min] [max] [lat] [to] Conn param update",    "bt_ble_request_conn_param_update", "BLE" },
	{ "blerssi",     DoBlerssi,          "<addr> Read BLE RSSI",                              "bt_ble_read_rssi",      "BLE" },
	{ "blepair",     DoBlepair,          "<addr> Start BLE pairing",                           "bt_ble_start_pairing",  "BLE" },
	{ "blewhitelist", DoBlewhitelist,    "add|remove|clear [addr] BLE whitelist",             "bt_ble_whitelist_*",    "BLE" },
	{ "bleadvertise", DoBleadvertise,    "Start BLE advertising",                              "bt_ble_start_advertising", "BLE" },
	{ "bleadvertisestop", DoBleadvertisestop, "Stop BLE advertising",                          "bt_ble_stop_advertising", "BLE" },
	{ "isbleadv",    DoIsbleadv,         "Query BLE advertising state",                       "bt_ble_is_advertising", "BLE" },
	{ "bleadvflags", DoBleadvflags,     "[0|1] BLE-only(0) or dual-mode(1) adv Flags, no arg=query", "bt_ble_set_adv_flags_dual_mode", "BLE" },
	{ "bletest", DoBletest,  "Setup simple BLE-only peripheral (DIS+Battery+open GATT, auto pair)", "compound", "BLE" },
	{ "blehidonly",  DoBlehidonly,       "[(name) [keyboard|mouse|kbd_mouse]] One-shot pure BLE HID setup", "compound", "BLE" },
	{ "dualtest", DoDualtest, "Setup dual-mode (A2DP/HFP + BLE HID + GATT services)", "compound", "dual" },
	{ "dualprofilemode", DoDualprofilemode, "[auto|manual|show] Configure dualtest profile init source", "dualtest profile init mode", "dual" },
	{ "profile_autorestore", DoProfileAutorestore, "[0|1|show] Set init default for enable-time profile auto-restore", "btif_dm_set_profile_autorestore_default", "common" },
	{ "gattadd",     DoGattadd,          "Add GATT service",                                  "bt_ble_gatt_add_service", "BLE" },
	{ "gattreadcb",  DoGattreadcb,       "<handle> Register read callback",                   "bt_ble_gatt_register_read_callback", "BLE" },
	{ "gattwritecb", DoGattwritecb,      "<handle> Register write callback",                  "bt_ble_gatt_register_write_callback", "BLE" },
	{ "gattnotify",  DoGattnotify,       "<handle> <hex> Send notify",                         "bt_ble_gatt_notify",    "BLE" },
	{ "gattindicate", DoGattindicate,    "<handle> <hex> Send indicate",                      "bt_ble_gatt_indicate",  "BLE" },
	{ "gattdiscsvc", DoGattdiscsvc,      "<addr> Discover GATT services",                     "bt_ble_gatt_discover_services", "BLE" },
	{ "gattdiscchar", DoGattdiscchar,    "<addr> <svc_handle> Discover chars",                 "bt_ble_gatt_discover_characteristics", "BLE" },
	{ "gattread",    DoGattread,         "<addr> <handle> Read characteristic",               "bt_ble_gatt_read_characteristic", "BLE" },
	{ "gattwrite",   DoGattwrite,        "<addr> <handle> <hex> [0|1] Write char",             "bt_ble_gatt_write_characteristic", "BLE" },
	{ "gattsubscribe", DoGattsubscribe, "<addr> <handle> Subscribe notify",                   "bt_ble_gatt_subscribe_notification", "BLE" },
	{ "gattmtu",     DoGattmtu,          "<addr> [mtu] Request MTU",                          "bt_ble_gatt_request_mtu", "BLE" },
	{ "hidreport",   DoHidreport,        "<hex> Send HID input report via notify",            "bt_ble_gatt_notify",      "BLE" },
	{ "hidmouse",    DoHidmouse,         "<dx> <dy> [btn] Send 3-byte mouse report",          "bt_ble_gatt_notify",      "BLE" },
	{ "hidstress",   DoHidstress,        "<dx> <dy> [count] [interval_ms] [btn] Stress send HID reports", "bt_ble_gatt_notify", "BLE" },
	{ "hidstress2",  DoHidstress2,       "<dx> <dy> [move_count] [rounds] [interval_ms] [btn] Press-move-release stress", "bt_ble_gatt_notify", "BLE" },
	{ "hudihid",     DoHudihid,          "<subcmd> HUDI HID parity test (rf_on/off,disc_set,msg_set,name,status,disconnect,delete,battery)", "bt_ble_hid_* + bt_ble_disconnect + bt_device_delete_bonded_device", "BLE" },
	{ "iosdual",     DoIosdual,          "<subcmd> iPhone BLE HID + passive Classic coexist architecture test", "hudihid + dualtest orchestration", "dual" },
	{ "passkey",     DoPasskey,          "<addr> <code> Input passkey",                       "bt_ble_input_passkey",  "BLE" },
	{ "bleio",       DoBleio,            "<0-4> Set BLE IO Cap (0:Disp, 1:YesNo, 2:Kbd, 3:None, 4:KbdDisp)", "bt_adapter_set_property", "BLE" },
	{ "blephy",      DoBlephy,           "<addr> <1|2|3> Set PHY (1:1M, 2:2M, 3:Coded)",      "bt_ble_set_phy",        "BLE" },
	{ "ancstest",    DoAncstest,         "[addr] [notif_h] [data_h] Setup ANCS Client",      "bt_ble_ancs_*",         "BLE" },
	{ "stop", DoStop, "AVRCP stop", "bt_avrcp_stop", "EDR" },
	{ "avrcpstate", DoAvrcpState, "query AVRCP playback state", "bt_avrcp_get_playback_state", "EDR" },
	{ "avrcpmeta", DoAvrcpMeta, "query AVRCP metadata", "bt_avrcp_get_now_playing_info", "EDR" },
	{ "avrcppos", DoAvrcpPos, "query AVRCP state + position", "bt_avrcp_get_play_position", "EDR" },
	{ "lyrics", DoLyrics, "show/inject cached lyrics", "bt_avrcp_get_lyrics + bt_avrcp_update_lyrics", "EDR" },
	{ "avrcpinfo", DoAvrcpInfo, "query AVRCP state and metadata", "query AVRCP state and metadata", "EDR" },
	{ "getcoverart", DoGetcoverart, "getcoverart [handle]", "bt_avrcp_get_cover_art_image", "EDR" },
	{ "hfp_connect", DoHfpConnect, "hfp_connect <addr>", "bt_hfp_client_connect", "EDR" },
	{ "hfp_disconnect", DoHfpDisconnect, "hfp_disconnect [addr]", "bt_hfp_client_disconnect", "EDR" },
	{ "hfp_answer", DoHfpAnswer, "answer incoming call", "bt_hfp_client_answer", "EDR" },
	{ "hfp_reject", DoHfpReject, "reject incoming call", "bt_hfp_client_reject", "EDR" },
	{ "hfp_hangup", DoHfpHangup, "hang up call", "bt_hfp_client_hangup", "EDR" },
	{ "hfp_calls", DoHfpCalls, "query current calls", "bt_hfp_client_query_current_calls", "EDR" },
	{ "hfp_audio_on", DoHfpAudioOn, "connect SCO audio", "bt_hfp_client_connect_audio", "EDR" },
	{ "hfp_audio_off", DoHfpAudioOff, "disconnect SCO audio", "bt_hfp_client_disconnect_audio", "EDR" },
	{ "hfp_dial", DoHfpDial, "hfp_dial <number> [addr]", "bt_hfp_client_dial", "EDR" },
	{ NULL,          NULL,               NULL,                                                NULL,                     NULL }
};
static void DoHelp(char *p)
{
	(void)p;
	Log("=== Available Commands (command -> API) ===");
	Log("  [cat   ] command         - description  [API]");
	Log("  cat: common=shared  EDR=Classic BT  BLE=Low Energy");
	Log("  ---");
	for (int i = 0; g_commands[i].name != NULL; i++) {
		const char *cat = g_commands[i].cat ? g_commands[i].cat : "";
		Log("  [%-6s] %-14s - %s  [%s]", cat, g_commands[i].name, g_commands[i].help, g_commands[i].api);
	}
	Log("  (See APP_API_TEST_PLAN.md for full coverage)");
}

static void DoQuit(char *p)
{
	(void)p;
	g_main_done = true;
}

static void DoBg(char *p)
{
	(void)p;
	bg_running = 1;
	g_main_done = true;
}

static void DoInit(char *p)
{
	(void)p;

	if (!g_api_initialized) {
		Log("Initializing Bluetooth adapter and stack...");

		bt_adapter_callbacks_t adapter_callbacks = { .on_state_changed = OnAdapterStateChanged,
							     .on_property_changed = OnAdapterPropertyChanged };

		int status = bt_adapter_init(&adapter_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("ERROR: Failed to init adapter: %s", bt_get_error_string(status));
			return;
		}

		bt_device_callbacks_t device_callbacks = { .on_device_found = OnDeviceFound,
							   .on_device_connected = OnDeviceConnected,
							   .on_device_disconnected = OnDeviceDisconnected,
							   .on_discovery_state_changed =
								   OnDiscoveryStateChanged };
		status = bt_device_register_callbacks(&device_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register device callbacks: %s", bt_get_error_string(status));
		}

		status = bt_avrcp_controller_init();
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to init AVRCP Controller: %s", bt_get_error_string(status));
		}

		bt_avrcp_callbacks_t avrcp_callbacks = { .on_connection_state_changed =
								 OnAVRCPConnectionStateChanged,
							 .on_play_state_changed = OnAVRCPPlayStateChanged,
							 .on_track_changed = OnAVRCPTrackChanged,
							 .on_play_position_changed = OnAVRCPPlayPositionChanged,
							 .on_lyrics_changed = OnAVRCPLyricsChanged,
							 .on_cover_art_psm = OnAVRCPCoverArtPSM,
							 .on_cover_art_image = OnAVRCPCoverArtImage };
		status = bt_avrcp_register_callbacks(&avrcp_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register AVRCP callbacks: %s", bt_get_error_string(status));
		}

		bt_pairing_callbacks_t pairing_callbacks = { .on_pairing_request = OnPairingRequest,
							     .on_pin_request = NULL,
							     .on_passkey_request = OnClassicPasskeyRequest,
							     .on_pairing_complete = OnPairingComplete };
		status = bt_classic_register_pairing_callbacks(&pairing_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register pairing callbacks: %s", bt_get_error_string(status));
		}

		bt_ble_pairing_callbacks_t ble_pairing_callbacks = { .on_pairing_request = OnBLEPairingRequest,
								     .on_passkey_request = OnBLEPasskeyRequest,
								     .on_pairing_complete =
									     OnBLEPairingComplete };
		status = bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register BLE pairing callbacks: %s",
			    bt_get_error_string(status));
		}

		bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed =
									     OnGATTConnectionStateChanged };
		status = bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register GATT server callbacks: %s",
			    bt_get_error_string(status));
		}

		bt_ble_conn_callbacks_t conn_cb = { .on_conn_state_changed = OnBLEConnStateChanged,
						   .on_mtu_changed = OnBLEMTUChanged,
						   .on_phy_changed = NULL,
						   .on_conn_params_changed = OnBLEConnParamsChanged };
		bt_ble_register_conn_callbacks(&conn_cb);

		g_api_initialized = true;
		Log("Bluetooth adapter and stack initialized");
		Log("  You can now run 'enable' to turn on Bluetooth");
	} else {
		Log("Application Layer API already initialized (startup); bring up classic profiles if adapter ON");
	}

	LogClassicProfileDiag("init enter");

	if (g_api_initialized && g_adapter_enabled) {
		/* Default Just Works ??same as 0709 classic-only path */
		{
			bt_io_cap_t io_cap = BT_IO_CAP_NONE;
			bt_api_property_t io_prop;
			io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
			io_prop.len = sizeof(bt_io_cap_t);
			io_prop.val = &io_cap;
			int io_status = bt_adapter_set_property(&io_prop);
			if (io_status == BT_STATUS_SUCCESS) {
				Log("Classic IO Capability set to %d (Just Works default)", (int)io_cap);
			} else {
				Log("WARNING: Failed to set default Classic IO Cap: %s",
				    bt_get_error_string(io_status));
			}
		}

		if (!g_a2dp_src_init_mode) {
			if (!g_a2dp_initialized) {
				Log("Initializing A2DP Sink profile...");
				bt_a2dp_callbacks_t a2dp_callbacks = {
					.on_connection_state_changed = OnA2DPConnectionStateChanged,
					.on_audio_state_changed = OnA2DPAudioStateChanged,
					.on_audio_config_changed = OnA2DPAudioConfigChanged,
				};
				int status = bt_a2dp_register_callbacks(&a2dp_callbacks);
				if (status == BT_STATUS_SUCCESS) {
					Log("A2DP Sink profile initialized");
					int audio_status = bt_a2dp_register_audio_callbacks(&s_audio_callbacks);
					if (audio_status == BT_STATUS_SUCCESS) {
						Log("External audio callbacks registered");
					} else {
						Log("WARNING: Failed to register audio callbacks: %s",
						    bt_get_error_string(audio_status));
					}
					g_a2dp_initialized = true;
				} else {
					Log("ERROR: Failed to init A2DP Sink: %s", bt_get_error_string(status));
				}
			} else {
				Log("A2DP Sink already initialized");
			}
		} else {
			if (!g_a2dp_src_initialized) {
				Log("Initializing A2DP Source profile...");
				bt_a2dp_src_callbacks_t src_callbacks = {
					.on_connection_state_changed = OnA2DPSrcConnectionStateChanged,
					.on_audio_state_changed = OnA2DPSrcAudioStateChanged,
					.on_audio_config_changed = OnA2DPSrcAudioConfigChanged,
				};
				int status = bt_a2dp_src_register_callbacks(&src_callbacks, 1);
				if (status == BT_STATUS_SUCCESS) {
					Log("A2DP Source profile initialized");
					int audio_status =
						bt_a2dp_src_register_pcm_callbacks(&s_a2dp_src_audio_callbacks);
					if (audio_status == BT_STATUS_SUCCESS) {
						Log("A2DP Source PCM callbacks registered");
					} else {
						Log("WARNING: Failed to register A2DP Source PCM callbacks: %s",
						    bt_get_error_string(audio_status));
					}
					g_a2dp_src_initialized = true;
				} else {
					Log("ERROR: Failed to init A2DP Source: %s", bt_get_error_string(status));
				}
			} else {
				Log("A2DP Source already initialized");
			}
		}

		if (!g_a2dp_src_init_mode && !g_hfp_initialized) {
			Log("Initializing HFP Client profile...");
			static bt_sco_audio_callbacks_t sco_audio_callbacks = {
				.sco_audio_init = ScoAudioInit,
				.sco_audio_feed = ScoAudioFeed,
				.sco_audio_record_data = ScoAudioRecordData,
				.sco_audio_close = ScoAudioClose,
			};
			int sco_audio_status = bt_sco_register_audio_callbacks(&sco_audio_callbacks);
			if (sco_audio_status == 0) {
				Log("SCO audio callbacks registered");
			} else {
				Log("WARNING: Failed to register SCO audio callbacks: %d", sco_audio_status);
			}

			static bt_hfp_client_callbacks_t hf_client_callbacks = {
				.on_connection_state_changed = OnHfClientConnectionStateChanged,
				.on_audio_state_changed = OnHfClientAudioStateChanged,
				.on_vr_cmd_changed = OnHfClientVrCmdChanged,
				.on_network_state_changed = OnHfClientNetworkStateChanged,
				.on_network_roaming_changed = OnHfClientNetworkRoamingChanged,
				.on_network_signal_changed = OnHfClientNetworkSignalChanged,
				.on_battery_level_changed = OnHfClientBatteryLevelChanged,
				.on_current_operator_changed = OnHfClientCurrentOperatorChanged,
				.on_call_changed = OnHfClientCallChanged,
				.on_callsetup_changed = OnHfClientCallsetupChanged,
				.on_callheld_changed = OnHfClientCallheldChanged,
				.on_resp_and_hold_changed = OnHfClientRespAndHoldChanged,
				.on_clip_changed = OnHfClientClipChanged,
				.on_call_waiting_changed = OnHfClientCallWaitingChanged,
				.on_current_calls_changed = OnHfClientCurrentCallsChanged,
				.on_volume_changed = OnHfClientVolumeChanged,
				.on_cmd_complete_changed = OnHfClientCmdCompleteChanged,
				.on_subscriber_info_changed = OnHfClientSubscriberInfoChanged,
				.on_in_band_ring_tone_changed = OnHfClientInBandRingToneChanged,
				.on_last_voice_tag_number_changed = OnHfClientLastVoiceTagNumberChanged,
				.on_ring_indication_changed = OnHfClientRingIndicationChanged,
			};
			int hf_status = bt_hfp_client_init(&hf_client_callbacks);
			if (hf_status == BT_STATUS_SUCCESS) {
				Log("HFP Client profile initialized");
					Log("  Device now supports Hands-Free Client Profile (connect to phones)");
				g_hfp_initialized = true;
			} else {
				Log("ERROR: Failed to init HFP Client: %s", bt_get_error_string(hf_status));
			}
		} else if (!g_a2dp_src_init_mode) {
			Log("HFP Client already initialized");
		}

		LogClassicProfileDiag("init done");

		if (g_a2dp_src_initialized) {
			Log("A2DP Source ready (DUT -> BT speaker)");
			Log("    1) init_src");
			Log("    2) enable");
			Log("    3) connect <speaker_addr>   (creates ACL + bonding)");
			Log("    4) a2dp_src_connect <speaker_addr>");
			Log("    5) a2dp_src_active  <speaker_addr>");
			Log("    6) a2dp_src_start");
		} else if (g_a2dp_initialized && g_hfp_initialized) {
			Log("Both A2DP Sink and HFP Client profiles initialized (classic-only)");
			Log("  Next: setname / setcod / discoverable 2, then connect from phone");
		}
		maybe_release_classic_only_autoreconnect_after_init();
	} else if (g_api_initialized && !g_adapter_enabled) {
		Log("Bluetooth adapter initialized but not enabled");
		Log("  Run 'enable', wait for Adapter state ON, then run 'init' again to bring up A2DP/HFP");
		LogClassicProfileDiag("init deferred (adapter OFF)");
	}
}

static void DoEnable(char *p)
{
	(void)p;

	/* Ported from sdk_b100_aic8800d_0709: wait until Adapter ON before returning,
	 * so following setcod/setname/init/discoverable are not "not ready". */
	if (!g_api_initialized) {
		Log("WARNING: Bluetooth adapter not initialized, initializing now...");
		bt_adapter_callbacks_t adapter_callbacks = { .on_state_changed = OnAdapterStateChanged,
							     .on_property_changed = OnAdapterPropertyChanged };
		int init_status = bt_adapter_init(&adapter_callbacks);
		if (init_status != BT_STATUS_SUCCESS) {
			Log("ERROR: Failed to init adapter: %s", bt_get_error_string(init_status));
			Log("  Cannot enable Bluetooth without stack initialization");
			return;
		}
		bt_device_callbacks_t device_callbacks = { .on_device_found = OnDeviceFound,
							   .on_device_connected = OnDeviceConnected,
							   .on_device_disconnected = OnDeviceDisconnected,
							   .on_discovery_state_changed =
								   OnDiscoveryStateChanged };
		bt_device_register_callbacks(&device_callbacks);
		bt_avrcp_controller_init();
		bt_avrcp_callbacks_t avrcp_callbacks = { .on_connection_state_changed =
								 OnAVRCPConnectionStateChanged,
							 .on_play_state_changed = OnAVRCPPlayStateChanged,
							 .on_track_changed = OnAVRCPTrackChanged,
							 .on_play_position_changed = OnAVRCPPlayPositionChanged,
							 .on_lyrics_changed = OnAVRCPLyricsChanged,
							 .on_cover_art_psm = OnAVRCPCoverArtPSM,
							 .on_cover_art_image = OnAVRCPCoverArtImage };
		bt_avrcp_register_callbacks(&avrcp_callbacks);
		bt_pairing_callbacks_t pairing_callbacks = { .on_pairing_request = OnPairingRequest,
							     .on_pin_request = NULL,
							     .on_passkey_request = OnClassicPasskeyRequest,
							     .on_pairing_complete = OnPairingComplete };
		bt_classic_register_pairing_callbacks(&pairing_callbacks);
		bt_ble_pairing_callbacks_t ble_pairing_callbacks = { .on_pairing_request = OnBLEPairingRequest,
								     .on_passkey_request = OnBLEPasskeyRequest,
								     .on_pairing_complete =
									     OnBLEPairingComplete };
		bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);
		bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed =
									     OnGATTConnectionStateChanged };
		bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
		bt_ble_conn_callbacks_t conn_callbacks = { .on_conn_state_changed = OnBLEConnStateChanged,
							  .on_mtu_changed = OnBLEMTUChanged,
							  .on_phy_changed = NULL,
							  .on_conn_params_changed = OnBLEConnParamsChanged };
		bt_ble_register_conn_callbacks(&conn_callbacks);
		g_api_initialized = true;
		Log("Bluetooth stack initialized automatically");
	}

	if (!g_adapter_enabled) {
		int status = bt_adapter_enable();
		if (status == BT_STATUS_SUCCESS || status == BT_STATUS_DONE) {
			Log("Bluetooth enable initiated, waiting for adapter to turn ON...");

			int timeout_ms = 5000;
			int interval_ms = 100;
			while (!g_adapter_enabled && timeout_ms > 0) {
				usleep(interval_ms * 1000);
				timeout_ms -= interval_ms;
			}

			if (g_adapter_enabled) {
				Log("Adapter is ON");
				bt_io_cap_t io_cap = BT_IO_CAP_NONE;
				bt_api_property_t io_prop;
				io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
				io_prop.len = sizeof(bt_io_cap_t);
				io_prop.val = &io_cap;
				int io_status = bt_adapter_set_property(&io_prop);
				if (io_status == BT_STATUS_SUCCESS) {
					Log("Classic IO Capability set to %d (Just Works default)", (int)io_cap);
				} else {
					Log("WARNING: Failed to set default Classic IO Cap: %s",
					    bt_get_error_string(io_status));
				}

				if (g_blehidonly_skip_bredr_sdp_active) {
					uint32_t hid_cod = HudihidCodFromDiscType(g_hudi_hid_disc_type);
					(void)bt_adapter_set_cod(hid_cod);
					(void)bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
					(void)bt_test_set_discoverable(0);
					Log("BLE-only enable: skipped default Classic COD/discoverable");
					Log("BLE-only enable: CoD=0x%06X appearance=0x%04X disc_type=%d",
					    hid_cod & 0xFFFFFFU,
					    HudihidAppearanceFromDiscType(g_hudi_hid_disc_type),
					    g_hudi_hid_disc_type);
				} else {
					/* Classic default like 0709; user may still override with setcod/setname/init */
					if (bt_test_set_cod_car_audio() == 0) {
						Log("Class of Device set to Car Audio (0x640420)");
					} else {
						Log("WARNING: Failed to set Class of Device");
					}
					if (bt_test_set_discoverable(2) == 0) {
						Log("Device is now Connectable and Discoverable");
					} else {
						Log("WARNING: Failed to set scan mode");
					}
					LogClassicProfileDiag("enable ON");
					if (!g_a2dp_initialized && !g_hfp_initialized) {
						Log("[CLASSIC_DIAG] Profiles not up yet ??run 'init' next for A2DP/HFP (classic-only).");
					}
				}
			} else {
				Log("ERROR: Timeout waiting for adapter to turn ON");
			}
		} else {
			Log("Failed to enable: %s", bt_get_error_string((bt_status_t)status));
		}
	} else {
		Log("Bluetooth already enabled");
		LogClassicProfileDiag("enable already ON");
	}
}

static void DoDisable(char *p)
{
	(void)p;
	int status = bt_adapter_disable();
	if (status == BT_STATUS_SUCCESS || status == BT_STATUS_DONE) {
		Log("Adapter disable requested");
	} else {
		Log("Adapter disable failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoGetname(char *p)
{
	(void)p;
	char name[249] = {0};
	int status = bt_adapter_get_name(name, sizeof(name));
	if (status == BT_STATUS_SUCCESS) {
		Log("Adapter name: %s", name[0] ? name : "(empty)");
	} else {
		Log("Adapter get name failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoSetname(char *p)
{
	char name[249];
	GetString(&p, name, sizeof(name));
	if (name[0] == '\0') {
		Log("Usage: setname <name>");
		return;
	}
	int status = bt_adapter_set_name(name);
	if (status == BT_STATUS_SUCCESS) {
		Log("Adapter name set to: %s", name);
		if (g_ble_advertising) {
			/* BLE adv name is snapshotted at start; restart so scan shows new name. */
			Log("BLE advertising active, restarting so new name takes effect in scan...");
			bt_ble_stop_advertising();
			usleep(200000);
			bt_ble_adv_callbacks_t cbs = { .on_adv_state_changed = OnBLEAdvStateChanged };
			int r = bt_ble_start_advertising(NULL, &cbs);
			if (r == BT_STATUS_SUCCESS)
				Log("BLE advertising restarted with new name");
			else
				Log("BLE advertising restart failed: %s", bt_get_error_string((bt_status_t)r));
		} else {
			/* Classic name/EIR update is async on main thread */
			usleep(150000);
		}
	} else {
		Log("Failed to set name: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoGetaddr(char *p)
{
	(void)p;
	bt_addr_t addr;
	char addr_str[BT_ADDR_STR_LEN];
	memset(&addr, 0, sizeof(addr));
	int status = bt_adapter_get_address(&addr);
	if (status == BT_STATUS_SUCCESS) {
		bt_addr_to_string(&addr, addr_str);
		Log("Adapter address: %s", addr_str);
	} else {
		Log("Adapter get address failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoIsenabled(char *p)
{
	(void)p;
	bool enabled = false;
	int status = bt_adapter_is_enabled(&enabled);
	if (status == BT_STATUS_SUCCESS) {
		Log("Adapter enabled: %d", enabled ? 1 : 0);
	} else {
		Log("Adapter is_enabled failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoGetscanmode(char *p)
{
	(void)p;
	bt_scan_mode_t mode = BT_SCAN_MODE_NONE;
	int status = bt_adapter_get_scan_mode(&mode);
	if (status == BT_STATUS_SUCCESS) {
		Log("Scan mode: %s(%d)", BtScanModeName(mode), (int)mode);
	} else {
		Log("Get scan mode failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoScan(char *p)
	{
		(void)p;
		int status = bt_device_start_discovery();
		if (status == BT_STATUS_SUCCESS) {
			Log("Discovery started");
		} else {
			Log("Failed to start discovery: %s", bt_get_error_string(status));
		}
}

static void DoScanstop(char *p)
	{
		(void)p;
		int status = bt_device_cancel_discovery();
		if (status == BT_STATUS_SUCCESS) {
			Log("Discovery stopped");
		} else {
			Log("Failed to stop discovery: %s", bt_get_error_string(status));
		}
}

static void DoIsdiscovering(char *p)
	{
		(void)p;
		bool discovering = false;
		int status = bt_device_is_discovering(&discovering);
		if (status == BT_STATUS_SUCCESS) {
			Log("Classic discovery: %s", discovering ? "active" : "idle");
		} else {
			Log("Failed to get discovery state: %s", bt_get_error_string(status));
		}
}

static void DoList(char *p)
	{
		(void)p;
		PrintDeviceList();
}

static void DoConnlist(char *p)
	{
		(void)p;
		char addr_str[BT_ADDR_STR_LEN];

		/* Classic (EDR) connections: check bonded devices + A2DP callback cache (DM state may lag) */
		bt_bonded_device_t bonded[32];
		int bond_count = 32;
		int status = bt_device_get_bonded_devices(bonded, &bond_count);
		if (status == BT_STATUS_SUCCESS) {
			int n = 0;
			Log("Classic (EDR) connections: (checking %d bonded)", bond_count);
			for (int i = 0; i < bond_count; i++) {
				bool connected = false;
				if (bt_device_is_connected(&bonded[i].addr, &connected) == BT_STATUS_SUCCESS && connected) {
					bt_addr_to_string(&bonded[i].addr, addr_str);
					Log("  [%d] %s %s", n++, addr_str, bonded[i].name[0] ? bonded[i].name : "(none)");
				}
			}
			/* Show A2DP-connected peer from callback when DM has not yet reported connected (race) */
			if (s_a2dp_connected_valid) {
				bool already_shown = false;
				for (int i = 0; i < bond_count; i++) {
					if (memcmp(bonded[i].addr.addr, s_a2dp_connected_peer.addr, 6) != 0)
						continue;
					bool c = false;
					if (bt_device_is_connected(&bonded[i].addr, &c) == BT_STATUS_SUCCESS && c)
						already_shown = true;
					break;
				}
				if (!already_shown) {
					bt_addr_to_string(&s_a2dp_connected_peer, addr_str);
					Log("  [%d] %s (A2DP connected, DM state may lag)", n++, addr_str);
				}
			}
			if (n == 0)
				Log("  (none)");
		} else {
			Log("Classic (EDR) connections: (failed to get bonded: %s)", bt_get_error_string(status));
		}

		/* BLE connections */
		bt_ble_conn_status_t ble_list[8];
		uint8_t ble_count = 8;
		status = bt_ble_get_all_connections(ble_list, &ble_count);
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE connections: %u", (unsigned)ble_count);
			for (uint8_t i = 0; i < ble_count; i++) {
				bt_addr_to_string(&ble_list[i].peer_addr, addr_str);
				const char *s = (ble_list[i].state == BT_BLE_CONN_STATE_CONNECTED) ? "CONNECTED" : "OTHER";
				Log("  [%u] %s %s mtu=%u", (unsigned)i, addr_str, s, (unsigned)ble_list[i].mtu);
			}
		} else {
			Log("BLE connections: (failed: %s)", bt_get_error_string(status));
		}
	}

static void DoBonded(char *p)
	{
		(void)p;
		bt_bonded_device_t list[32];
		int count = 32;
		int status = bt_device_get_bonded_devices(list, &count);
		if (status == BT_STATUS_SUCCESS) {
			Log("Bonded devices: %d", count);
			for (int i = 0; i < count; i++) {
				char addr_str[BT_ADDR_STR_LEN];
				bt_addr_to_string(&list[i].addr, addr_str);
				Log("  [%d] %s name=%s type=%u", i, addr_str, list[i].name[0] ? list[i].name : "(none)", (unsigned)list[i].type);
			}
		} else {
			Log("Failed to get bonded devices: %s", bt_get_error_string(status));
		}
}

static void DoClear(char *p)
{
	(void)p;
	FlushDeviceList();
	Log("Device cache cleared");
}

static void DoDiscoverable(char *p)
{
	int mode = GetInt(&p, BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE);
	int status = bt_test_set_discoverable(mode);
	if (status == BT_STATUS_SUCCESS) {
		Log("Discoverable/scan mode set: %d", mode);
		LogClassicProfileDiag("discoverable");
		if (mode != 0 && !g_a2dp_initialized && !g_hfp_initialized) {
			Log("[CLASSIC_DIAG] WARN: discoverable without A2DP/HFP ??phone can pair then drop. Run 'init' after ON.");
		}
	} else {
		Log("Set discoverable failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoGetcod(char *p)
{
	(void)p;
	if (!g_adapter_enabled) {
		Log("ERROR: Bluetooth must be enabled first");
		return;
	}
	uint32_t cod = 0;
	if (bt_test_get_cod(&cod) == 0) {
		Log("Current Class of Device: 0x%06X", cod & 0xFFFFFFU);
		Log("  Service Class: 0x%02X", (cod >> 16) & 0xFF);
		Log("  Major Class: 0x%02X", (cod >> 8) & 0xFF);
		Log("  Minor Class: 0x%02X", cod & 0xFF);
	} else {
		Log("ERROR: Failed to read device class");
	}
}

static void DoSetcod(char *p)
{
	/* 0709 behavior: bare 'setcod' => Car Audio 0x640420.
	 * Optional override: setcod <hex> */
	char arg[16];
	GetString(&p, arg, sizeof(arg));

	if (!g_adapter_enabled) {
		Log("ERROR: Bluetooth must be enabled first (wait for Adapter ON)");
		return;
	}

	if (arg[0] == '\0') {
		int status = bt_test_set_cod_car_audio();
		if (status == 0) {
			Log("Class of Device set to Car Audio successfully");
			Log("  Full COD: 0x640420");
			Log("  Service: 0x64 (Rendering + Audio + Telephony)");
			Log("  Major: 0x04 (Audio/Video)");
			Log("  Minor: 0x20 (Car Audio)");
		} else {
			Log("ERROR: Failed to set COD (status=%d)", status);
		}
		return;
	}

	uint32_t cod = (uint32_t)strtoul(arg, NULL, 0);
	int status = bt_adapter_set_cod(cod);
	if (status == BT_STATUS_SUCCESS) {
		Log("Class of Device set: 0x%06X", cod & 0xFFFFFFU);
	} else {
		Log("Set CoD failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoSetappearance(char *p)
{
	uint16_t appearance = (uint16_t)GetInt(&p, -1);
	if (appearance == (uint16_t)0xFFFF) {
		Log("Usage: setappearance <hex_appearance>");
		return;
	}
	int status = bt_adapter_set_appearance(appearance);
	if (status == BT_STATUS_SUCCESS) {
		Log("Appearance set: 0x%04X", appearance);
	} else {
		Log("Set appearance failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoEirset(char *p)
	{
		(void)p;
		/* Set EIR fields (name + optional UUIDs). Usage: eirset [name] or eirset name 0x110B 0x111F */
		bt_eir_fields_t fields;
		memset(&fields, 0, sizeof(fields));
		char name_buf[249];
		GetString(&p, name_buf, sizeof(name_buf));
		if (name_buf[0] != '\0') {
			size_t nlen = strlen(name_buf);
			if (nlen >= sizeof(fields.name))
				nlen = sizeof(fields.name) - 1;
			memcpy(fields.name, name_buf, nlen);
			fields.name[nlen] = '\0';
		}
		uint8_t uuid_count = 0;
		while (uuid_count < 16) {
			uint32_t u = GetInt(&p, 0);
			if (u == 0)
				break;
			fields.service_uuids[uuid_count++] = (uint16_t)(u & 0xFFFF);
		}
		fields.service_uuid_count = uuid_count;
		int status = bt_classic_set_eir_fields(&fields);
		if (status == BT_STATUS_SUCCESS) {
			Log("EIR fields set: name='%s' uuid_count=%u", fields.name[0] ? fields.name : "(empty)", (unsigned)uuid_count);
		} else {
			Log("Failed to set EIR fields: %s", bt_get_error_string(status));
		}
}

static void DoEirget(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			Log("Usage: eirget <addr> (EIR comes from classic 'scan' discovery; run scan first)");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
			return;
		}
		bt_eir_data_t eir;
		eir.data = NULL;
		eir.length = 0;
		int status = bt_classic_get_remote_eir(&addr, &eir);
		if (status == BT_STATUS_SUCCESS && eir.data != NULL && eir.length > 0) {
			Log("EIR from %s: len=%zu", addr_str, eir.length);
			for (size_t i = 0; i < eir.length && i < 64; i++)
				printf("%02X ", eir.data[i]);
			if (eir.length > 64)
				printf("...");
			printf("\n");
			free(eir.data);
		} else if (status == BT_STATUS_SUCCESS) {
			Log("EIR from %s: no data (EIR is cached during classic 'scan'; run scan first, then eirget)", addr_str);
			if (eir.data)
				free(eir.data);
		} else {
			Log("Failed to get remote EIR: %s", bt_get_error_string(status));
		}
}

static void DoEirparse(char *p)
	{
		(void)p;
		uint8_t raw[256];
		int len = ParseHexString(&p, raw, sizeof(raw));
		if (len <= 0) {
			Log("Usage: eirparse <hex> (e.g. eirparse 09084D794E616D65)");
			return;
		}
		bt_eir_parsed_t out;
		memset(&out, 0, sizeof(out));
		int status = bt_classic_parse_eir(raw, (size_t)len, &out);
		if (status == BT_STATUS_SUCCESS) {
			Log("Parsed EIR: name='%s' mfg_len=%zu uuid_count=%u",
			    out.name[0] ? out.name : "(none)", out.manufacturer_data_len, (unsigned)out.service_uuid_count);
			for (uint8_t i = 0; i < out.service_uuid_count && i < BT_EIR_PARSED_UUID_MAX; i++)
				Log("  uuid[%u]=0x%04X", (unsigned)i, (unsigned)out.service_uuids[i]);
		} else {
			Log("Failed to parse EIR: %s", bt_get_error_string(status));
		}
}

static void DoCarplayTest(char *p)
	{
		if (!g_adapter_enabled) {
			Log("ERROR: Bluetooth must be enabled first");
			return;
		}
		int channel = (int)GetInt(&p, 0);
		if (channel < 0 || channel > 30) {
			Log("Usage: carplay_test [channel]");
			Log("  channel: 0 = auto-allocate (default), 1-30 = specific channel");
			Log("  Example: carplay_test 0   carplay_test 1");
			return;
		}
		Log("=== CarPlay iAP2 Handshake Test (Server Mode) ===");
		static const uint8_t iap2_handshake[] = { 0xFF, 0x55, 0x02, 0x00, 0xEE, 0x10 };
		const size_t iap2_len = sizeof(iap2_handshake);
		int flags = BT_RFCOMM_FLAG_ENCRYPT | BT_RFCOMM_FLAG_AUTH;
		int listen_fd = -1;
		int ret = bt_rfcomm_listen("iAP2", BT_RFCOMM_UUID_IAP2, channel, &listen_fd, flags, 0);
		if (ret != 0) {
			Log("CarPlay RFCOMM listen failed: %d", ret);
			return;
		}
		Log("RFCOMM server started, waiting for connection (30s)...");
		struct pollfd pfd = { .fd = listen_fd, .events = POLLIN };
		if (poll(&pfd, 1, 30000) <= 0 || !(pfd.revents & POLLIN)) {
			Log("Timeout or error waiting for connection");
			close(listen_fd);
			return;
		}
		/* Listen fd first receives 4-byte SCN (channel number), then connection signal when client connects. */
		int scn_val;
		ssize_t n = read(listen_fd, &scn_val, sizeof(scn_val));
		if (n != (ssize_t)sizeof(scn_val)) {
			Log("Failed to read SCN (n=%d)", (int)n);
			close(listen_fd);
			return;
		}
		Log("Channel allocated: %d, waiting for client...", scn_val);
		if (poll(&pfd, 1, 30000) <= 0 || !(pfd.revents & POLLIN)) {
			Log("Timeout waiting for client connection");
			close(listen_fd);
			return;
		}
		bt_rfcomm_connect_signal_t sig;
		n = read(listen_fd, &sig, sizeof(sig));
		if (n != (ssize_t)sizeof(sig) || sig.status != 0) {
			Log("Failed to read connection signal or status=%d", (int)(n == (ssize_t)sizeof(sig) ? sig.status : -1));
			close(listen_fd);
			return;
		}
		bt_addr_t peer;
		memcpy(peer.addr, sig.bd_addr, 6);
		peer.type = 0;
		int data_fd = bt_rfcomm_get_accept_socket_fd(sig.slot_id, &peer);
		if (data_fd <= 0)
			data_fd = listen_fd;
		Log("Connected, sending iAP2 handshake...");
		int flags_old = fcntl(data_fd, F_GETFL, 0);
		if (flags_old >= 0)
			fcntl(data_fd, F_SETFL, flags_old | O_NONBLOCK);
		ssize_t sent = write(data_fd, iap2_handshake, iap2_len);
		if (sent != (ssize_t)iap2_len) {
			Log("Send handshake failed");
			close(data_fd);
			if (data_fd != listen_fd) close(listen_fd);
			return;
		}
		pfd.fd = data_fd;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 5000) <= 0 || !(pfd.revents & POLLIN)) {
			Log("Timeout waiting for response");
			close(data_fd);
			if (data_fd != listen_fd) close(listen_fd);
			return;
		}
		uint8_t response[256];
		ssize_t received = read(data_fd, response, sizeof(response));
		/* Keep non-blocking for subsequent second handshake and identification */

		/* Optional: check for more data (e.g. iAP2 identification) within short window */
		if (received > 0) {
			struct pollfd pfd2 = { .fd = data_fd, .events = POLLIN };
			if (poll(&pfd2, 1, 200) > 0 && (pfd2.revents & POLLIN)) {
				uint8_t extra[128];
				ssize_t extra_n = read(data_fd, extra, sizeof(extra));
				if (extra_n > 0) {
					Log("iAP2 extra data received: %d bytes (e.g. identification)", (int)extra_n);
					if (received + extra_n <= (ssize_t)sizeof(response)) {
						memcpy(response + received, extra, (size_t)extra_n);
						received += extra_n;
					}
				}
			}
		}

		if (received < 0 || received == 0) {
			if (flags_old >= 0) fcntl(data_fd, F_SETFL, flags_old);
			close(data_fd);
			if (data_fd != listen_fd) close(listen_fd);
			Log("Read response failed or connection closed");
			return;
		}

		/* --- 1) Log response hex --- */
		{
			int i, len = (int)(received < 32 ? received : 32);
			char hexbuf[128];
			char *p = hexbuf;
			size_t cap = sizeof(hexbuf);
			for (i = 0; i < len && cap > 4; i++) {
				int n = sprintf(p, "%02X ", response[i]);
				if (n > 0) { p += n; cap -= (size_t)n; }
			}
			if (received > 32 && cap > 4) sprintf(p, "...");
			Log("iAP2 response (%d bytes): %s", (int)received, hexbuf);
		}

		/* --- 2) Simple iAP2 frame parse: first 2 bytes as length (BE or LE) --- */
		if (received >= 2) {
			unsigned int len_be = (unsigned int)((response[0] << 8) | response[1]);
			unsigned int len_le = (unsigned int)(response[0] | (response[1] << 8));
			if (response[0] == 0xFF && response[1] == 0x55) {
				if (received >= 4) {
					unsigned int payload_len_be = (unsigned int)((response[2] << 8) | response[3]);
					unsigned int payload_len_le = (unsigned int)(response[2] | (response[3] << 8));
					Log("iAP2 handshake prefix (FF 55); possible payload len BE=%u LE=%u", payload_len_be, payload_len_le);
				}
			} else if (len_be <= 2048 && (len_be == (unsigned int)received || len_be + 2 == (unsigned int)received))
				Log("possible iAP2 frame (2-byte BE length), len=%u", len_be);
			else if (len_le <= 2048 && (len_le == (unsigned int)received || len_le + 2 == (unsigned int)received))
				Log("possible iAP2 frame (2-byte LE length), len=%u", len_le);
		}

		int handshake_ok = (received >= (ssize_t)iap2_len && memcmp(response, iap2_handshake, iap2_len) == 0);

		/* --- 3) Second handshake: verify link can do multiple round-trips --- */
		int second_handshake_ok = 0;
		if (handshake_ok) {
			Log("Sending second iAP2 handshake (link stability)...");
			ssize_t sent2 = write(data_fd, iap2_handshake, iap2_len);
			if (sent2 == (ssize_t)iap2_len) {
				pfd.fd = data_fd;
				pfd.events = POLLIN;
				if (poll(&pfd, 1, 5000) > 0 && (pfd.revents & POLLIN)) {
					uint8_t resp2[64];
					ssize_t n2 = read(data_fd, resp2, sizeof(resp2));
					if (n2 == (ssize_t)iap2_len && memcmp(resp2, iap2_handshake, iap2_len) == 0) {
						second_handshake_ok = 1;
						Log("iAP2 second handshake PASSED (link stable)");
					} else {
						Log("iAP2 second handshake FAILED (n=%d or mismatch)", (int)n2);
					}
				} else {
					Log("iAP2 second handshake timeout");
				}
			} else {
				Log("iAP2 second handshake send failed");
			}
		}

		/* --- 4) Identification/Version exchange (placeholder; real format from iAP2 spec) --- */
		/* Placeholder: minimal "version/identification request" style; real format is proprietary. */
		static const uint8_t iap2_id_req_placeholder[] = { 0x00, 0x00, 0x00 }; /* format TBD per iAP2 spec */
		(void)write(data_fd, iap2_id_req_placeholder, sizeof(iap2_id_req_placeholder));
		pfd.fd = data_fd;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 1000) > 0 && (pfd.revents & POLLIN)) {
			uint8_t id_reply[128];
			ssize_t id_n = read(data_fd, id_reply, sizeof(id_reply));
			if (id_n > 0) {
				int i, lim = (int)(id_n < 24 ? id_n : 24);
				char hex[96];
				char *q = hex;
				for (i = 0; i < lim && (size_t)(q - hex) < sizeof(hex) - 4; i++)
					q += sprintf(q, "%02X ", id_reply[i]);
				if (id_n > 24) sprintf(q, "...");
				Log("iAP2 Identification/Version reply (%d bytes): %s", (int)id_n, hex);
			}
		} else {
			Log("iAP2 Identification/Version: no reply (placeholder request; see iAP2 spec for real format)");
		}

		if (flags_old >= 0)
			fcntl(data_fd, F_SETFL, flags_old);
		close(data_fd);
		if (data_fd != listen_fd)
			close(listen_fd);

		if (handshake_ok) {
			Log("CarPlay iAP2 handshake test PASSED");
			if (second_handshake_ok)
				Log("  (second handshake OK, link stable)");
		} else {
			Log("CarPlay iAP2 handshake test FAILED (response mismatch or too short)");
		}
	}

static void DoCarplayTestClient(char *p)
	{
		if (!g_adapter_enabled) {
			Log("ERROR: Bluetooth must be enabled first");
			return;
		}
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		int channel = (int)GetInt(&p, 0);
		if (addr_str[0] == '\0') {
			Log("Usage: carplay_connect <addr> [channel]");
			Log("  addr: XX:XX:XX:XX:XX:XX");
			Log("  channel: 0 = SDP (default), 1-30 = specific");
			return;
		}
		if (channel < 0 || channel > 30)
			channel = 0;
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address: %s", addr_str);
			return;
		}
		Log("=== CarPlay iAP2 RFCOMM Connect (Client Mode) ===");
		int flags = BT_RFCOMM_FLAG_ENCRYPT | BT_RFCOMM_FLAG_AUTH;
		int sock_fd = -1;
		int ret = bt_rfcomm_connect(&addr, BT_RFCOMM_UUID_IAP2_IPHONE, channel, &sock_fd, flags, 0);
		if (ret != 0) {
			Log("CarPlay RFCOMM connect failed: %d", ret);
			return;
		}
		Log("Waiting for RFCOMM setup (15s)...");
		struct pollfd pfd = { .fd = sock_fd, .events = POLLIN };
		bt_rfcomm_connect_signal_t sig;
		memset(&sig, 0, sizeof(sig));
		int scn_val = -1;
		int connected = 0;

		for (int step = 0; step < 2; step++) {
			if (poll(&pfd, 1, 15000) <= 0) break;
			uint8_t ev[sizeof(sig)];
			ssize_t n = read(sock_fd, ev, sizeof(ev));
			if (n == (ssize_t)sizeof(int)) {
				memcpy(&scn_val, ev, 4);
				Log("SDP Found Channel: %d", scn_val);
			} else if (n == (ssize_t)sizeof(sig)) {
				memcpy(&sig, ev, n);
				if (sig.status == 0) connected = 1;
				break;
			}
		}

		if (!connected) {
			Log("RFCOMM Connection failed or timed out.");
			close(sock_fd);
			return;
		}

		Log("RFCOMM Connected. Initiating iAP2 Handshake (Client Initiator)...");
		static const uint8_t iap2_handshake[] = { 0xFF, 0x55, 0x02, 0x00, 0xEE, 0x10 };
		const size_t iap2_len = sizeof(iap2_handshake);
		int status_first = 0;
		int status_second = 0;

		int flags_old = fcntl(sock_fd, F_GETFL, 0);
		if (flags_old >= 0) fcntl(sock_fd, F_SETFL, flags_old | O_NONBLOCK);

		// --- Phase 1: First Handshake (with Retry) ---
		for (int retry = 0; retry < 6 && !status_first; retry++) {
			Log(">> [iAP2] 1st Handshake (Try #%d): FF 55 02 00 EE 10", retry + 1);
			write(sock_fd, iap2_handshake, iap2_len);

			for (int wait = 0; wait < 20; wait++) {
				pfd.fd = sock_fd; pfd.events = POLLIN;
				if (poll(&pfd, 1, 100) > 0 && (pfd.revents & POLLIN)) {
					uint8_t buf[256];
					ssize_t n = read(sock_fd, buf, sizeof(buf));
					if (n > 0) {
						// Log hex dump
						char hex[768]; char *q = hex;
						for (int k = 0; k < n && k < 64; k++) q += sprintf(q, "%02X ", buf[k]);
						Log("<< [iAP2] First Resp (%d bytes): %s", (int)n, hex);

						// Parse potential iAP2 frame
						if (n >= 2 && buf[0] == 0xFF && buf[1] == 0x55) {
							unsigned int plen = (n >= 4) ? (unsigned int)((buf[2] << 8) | buf[3]) : 0;
							Log("   iAP2 Prefix detected (FF 55), Payload len BE: %d", plen);
						}

						if (n >= (ssize_t)iap2_len && memcmp(buf, iap2_handshake, iap2_len) == 0) {
							Log("   iAP2 handshake MATCHED!");
							status_first = 1;
							break;
						}
					} else if (n == 0) {
						Log("Connection closed by peer.");
						goto cleanup;
					}
				}
			}
		}

		// --- Phase 2: Second Handshake (Stability) ---
		if (status_first) {
			Log(">> [iAP2] 2nd Handshake (Stability Test)...");
			write(sock_fd, iap2_handshake, iap2_len);
			pfd.fd = sock_fd; pfd.events = POLLIN;
			if (poll(&pfd, 1, 3000) > 0 && (pfd.revents & POLLIN)) {
				uint8_t buf2[64];
				ssize_t n2 = read(sock_fd, buf2, sizeof(buf2));
				if (n2 >= (ssize_t)iap2_len && memcmp(buf2, iap2_handshake, iap2_len) == 0) {
					status_second = 1;
					Log("<< [iAP2] 2nd Handshake MATCHED! (Link Stable)");
				}
			}
		}

		// --- Phase 3: Monitoring for Extra Data (Identification etc.) ---
		if (status_first) {
			Log("Monitoring link for 5s for identification data...");
			uint32_t mon_start = (uint32_t)time(NULL);
			while ((uint32_t)time(NULL) - mon_start < 5) {
				pfd.fd = sock_fd; pfd.events = POLLIN;
				if (poll(&pfd, 1, 500) > 0 && (pfd.revents & POLLIN)) {
					uint8_t extra[128];
					ssize_t en = read(sock_fd, extra, sizeof(extra));
					if (en > 0) {
						char ehex[400]; char *eq = ehex;
						for (int m = 0; m < en && m < 32; m++) eq += sprintf(eq, "%02X ", extra[m]);
						Log("<< [iAP2] Extra Data (%d bytes): %s", (int)en, ehex);
					}
				}
			}
		}

		if (status_first) Log("CarPlay iAP2 Client Test: PASSED");
		else Log("CarPlay iAP2 Client Test: FAILED (Timeout)");

cleanup:
		if (flags_old >= 0) fcntl(sock_fd, F_SETFL, flags_old);
		close(sock_fd);
		Log("iAP2 communication test finished.");
	}

static void DoSetCarplayEirUuid(char *p)
	{
		if (!g_adapter_enabled) {
			Log("ERROR: Bluetooth must be enabled first");
			return;
		}
		int index = (int)GetInt(&p, -1);
		if (index < 0 || index >= 8) {
			Log("Usage: set_eir_uuid <index> <uuid>");
			Log("  index: 0-7 (slot in EIR custom UUID array)");
			Log("  uuid: 128-bit UUID, 32 hex digits (e.g. EC884348CD4140A29727575D50BF1FD3)");
			Log("  Example: set_eir_uuid 0 EC884348CD4140A29727575D50BF1FD3");
			Log("  Example: set_eir_uuid 1 FFCACADEAFDECADEDEFACADE00000000");
			return;
		}
		char uuid_str[64];
		GetString(&p, uuid_str, sizeof(uuid_str));
		if (strlen(uuid_str) != 32) {
			Log("ERROR: UUID must be exactly 32 hex digits (128 bits)");
			return;
		}
		uint8_t uuid_bytes[16];
		for (int i = 0; i < 16; i++) {
			char hex_byte[3] = { uuid_str[i * 2], uuid_str[i * 2 + 1], '\0' };
			char *endptr;
			unsigned long val = strtoul(hex_byte, &endptr, 16);
			if (*endptr != '\0' || val > 0xFF) {
				Log("ERROR: Invalid hex at position %d", i * 2);
				return;
			}
			uuid_bytes[i] = (uint8_t)val;
		}
		int status = bt_classic_eir_add_custom_uuid(uuid_bytes, (uint8_t)index);
		if (status == BT_STATUS_SUCCESS) {
			Log("EIR UUID set: index=%d", index);
		} else {
			Log("Failed to set EIR UUID: %s", bt_get_error_string(status));
		}
	}

static void DoRemoveCarplayEirUuid(char *p)
	{
		if (!g_adapter_enabled) {
			Log("ERROR: Bluetooth must be enabled first");
			return;
		}
		int index = (int)GetInt(&p, -1);
		if (index < 0 || index >= 8) {
			Log("Usage: remove_eir_uuid <index>");
			Log("  index: 0-7");
			Log("  Example: remove_eir_uuid 0");
			return;
		}
		int status = bt_classic_eir_remove_custom_uuid((uint8_t)index);
		if (status == BT_STATUS_SUCCESS) {
			Log("EIR UUID removed: index=%d", index);
		} else {
			Log("Failed to remove EIR UUID: %s", bt_get_error_string(status));
		}
	}

static const char *AvrcpPlayStateName(bt_avrcp_play_state_t state)
{
	switch (state) {
	case BT_AVRCP_PLAY_STATE_STOPPED: return "STOPPED";
	case BT_AVRCP_PLAY_STATE_PLAYING: return "PLAYING";
	case BT_AVRCP_PLAY_STATE_PAUSED: return "PAUSED";
	case BT_AVRCP_PLAY_STATE_FWD_SEEK: return "FWD_SEEK";
	case BT_AVRCP_PLAY_STATE_REV_SEEK: return "REV_SEEK";
	default: return "UNKNOWN";
	}
}
static void PrintAvrcpMeta(const bt_avrcp_now_playing_info_t *info)
{
	Log("AVRCP metadata:");
	Log("  Title : %s", info->title[0] ? info->title : "(not available)");
	Log("  Artist: %s", info->artist[0] ? info->artist : "(not available)");
	Log("  Album : %s", info->album[0] ? info->album : "(not available)");
	Log("  Art   : %s", info->art_handle[0] ? info->art_handle : "(not available)");
}

static void DoFastForward(char *p)
{
	(void)p;
	int status = bt_avrcp_fast_forward();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Fast Forward command sent");
	else
		Log("Failed to send AVRCP Fast Forward: %s", bt_get_error_string((bt_status_t)status));
}

static void DoRewind(char *p)
{
	(void)p;
	int status = bt_avrcp_rewind();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Rewind command sent");
	else
		Log("Failed to send AVRCP Rewind: %s", bt_get_error_string((bt_status_t)status));
}
static void DoPlay(char *p)
{
	(void)p;
	int status = bt_avrcp_play();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Play command sent");
	else
		Log("Failed to send AVRCP Play: %s", bt_get_error_string((bt_status_t)status));
}

static void DoPause(char *p)
	{
		(void)p;
	int status = bt_avrcp_pause();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Pause command sent");
	else
		Log("Failed to send AVRCP Pause: %s", bt_get_error_string((bt_status_t)status));
}

static void DoStop(char *p)
	{
		(void)p;
	int status = bt_avrcp_stop();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Stop command sent");
	else
		Log("Failed to send AVRCP Stop: %s", bt_get_error_string((bt_status_t)status));
}

static void DoNext(char *p)
	{
		(void)p;
	int status = bt_avrcp_next();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Next track command sent");
	else
		Log("Failed to send AVRCP Next: %s", bt_get_error_string((bt_status_t)status));
}

static void DoPrev(char *p)
	{
		(void)p;
	int status = bt_avrcp_previous();
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Previous track command sent");
	else
		Log("Failed to send AVRCP Previous: %s", bt_get_error_string((bt_status_t)status));
}

static void DoVolume(char *p)
{
	SkipBlanks(&p);
	int vol = GetInt(&p, -1);
	if (vol < 0 || vol > 127) {
		Log("Usage: volume <0-127>  (AVRCP Set Absolute Volume to phone)");
		return;
	}
	int status = bt_avrcp_set_volume(vol);
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP Set Volume %d sent to remote (phone)", vol);
	else
		Log("Failed to set AVRCP volume: %s", bt_get_error_string((bt_status_t)status));
}

static void DoAvrcpState(char *p)
	{
		(void)p;
	bt_avrcp_play_state_t play_state;
	int status = bt_avrcp_get_playback_state(&play_state);
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP playback state request sent, cached=%s", AvrcpPlayStateName(play_state));
	else
		Log("AVRCP playback state query failed: %s", bt_get_error_string((bt_status_t)status));
}

static void DoAvrcpMeta(char *p)
{
	(void)p;
	bt_avrcp_now_playing_info_t info;
	bt_avrcp_play_position_t pos;
	bt_avrcp_lyrics_info_t lyrics;
	memset(&info, 0, sizeof(info));
	memset(&pos, 0, sizeof(pos));
	memset(&lyrics, 0, sizeof(lyrics));
	int status = bt_avrcp_get_now_playing_info(&info);
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP metadata request sent; callback will refresh async if phone responds");
	else
		Log("AVRCP metadata request failed: %s; printing cached metadata", bt_get_error_string((bt_status_t)status));
	PrintAvrcpMeta(&info);
	if (bt_avrcp_get_play_position(&pos) == BT_STATUS_SUCCESS)
		Log("AVRCP position: state=%s len=%u pos=%u", AvrcpPlayStateName(pos.play_state),
		    (unsigned)pos.song_len_ms, (unsigned)pos.song_pos_ms);
	if (bt_avrcp_get_lyrics(&lyrics) == BT_STATUS_SUCCESS && lyrics.lyric[0] != '\0') {
		Log("AVRCP lyrics: ts=%u", (unsigned)lyrics.timestamp_ms);
		Log("  Lyric: %s", lyrics.lyric);
	}
}

static void DoAvrcpPos(char *p)
{
	(void)p;
	bt_avrcp_play_position_t pos;
	memset(&pos, 0, sizeof(pos));
	int status = bt_avrcp_get_play_position(&pos);
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP position: state=%s len=%u pos=%u", AvrcpPlayStateName(pos.play_state),
		    (unsigned)pos.song_len_ms, (unsigned)pos.song_pos_ms);
	else
		Log("AVRCP position query failed: %s", bt_get_error_string((bt_status_t)status));
}

static void DoLyrics(char *p)
{
	bt_avrcp_lyrics_info_t info;
	SkipBlanks(&p);
	if (p && *p != '\0') {
		int status = bt_avrcp_update_lyrics(NULL, p, 0);
		if (status == BT_STATUS_SUCCESS)
			Log("AVRCP lyrics injected: %s", p);
		else
			Log("AVRCP lyrics inject failed: %s", bt_get_error_string((bt_status_t)status));
		return;
	}

	memset(&info, 0, sizeof(info));
	if (bt_avrcp_get_lyrics(&info) != BT_STATUS_SUCCESS) {
		Log("AVRCP lyrics query failed");
		return;
	}
	if (info.lyric[0] != '\0') {
		Log("AVRCP lyrics cached: ts=%u", (unsigned)info.timestamp_ms);
		Log("  Title : %s", info.title[0] ? info.title : "(not available)");
		Log("  Artist: %s", info.artist[0] ? info.artist : "(not available)");
		Log("  Album : %s", info.album[0] ? info.album : "(not available)");
		Log("  Lyric : %s", info.lyric);
	} else {
		Log("AVRCP lyrics cached: (empty)");
	}
}

static void DoAvrcpInfo(char *p)
{
	DoAvrcpState(p);
	DoAvrcpMeta(p);
}

static void DoGetcoverart(char *p)
{
	char handle[sizeof(((bt_avrcp_now_playing_info_t *)0)->art_handle)];
	bt_avrcp_now_playing_info_t info;
	int status;

	GetString(&p, handle, sizeof(handle));
	if (handle[0] == '\0') {
		memset(&info, 0, sizeof(info));
		status = bt_avrcp_get_now_playing_info(&info);
		if (status != BT_STATUS_SUCCESS) {
			Log("Usage: getcoverart <handle>  (metadata query failed: %s)", bt_get_error_string((bt_status_t)status));
			return;
		}
		if (info.art_handle[0] == '\0') {
			Log("Usage: getcoverart <handle>  (no cached cover art handle; run avrcpmeta after music starts)");
			return;
		}
		snprintf(handle, sizeof(handle), "%s", info.art_handle);
	}

	status = bt_avrcp_get_cover_art_image(NULL, handle);
	if (status == BT_STATUS_SUCCESS)
		Log("AVRCP cover art request sent: handle=%s", handle);
	else
		Log("AVRCP cover art request failed: handle=%s status=%s", handle, bt_get_error_string((bt_status_t)status));
}

static void DoTestcoverart(char *p)
	{
		(void)p;
		// Comprehensive cover art test command
		Log("=== AVRCP Cover Art Test ===");
		Log("");

		// Step 1: Check AVRCP connection by trying to get playback state
		Log("Step 1: Checking AVRCP connection...");
		bt_avrcp_play_state_t play_state;
		int status = bt_avrcp_get_playback_state(&play_state);
		if (status != BT_STATUS_SUCCESS) {
			Log("  [FAIL] AVRCP not ready: %s", bt_get_error_string(status));
			Log("  Make sure:");
			Log("    1. Bluetooth adapter is enabled");
			Log("    2. AVRCP Controller is initialized");
			Log("    3. AVRCP is connected to a remote device");
			Log("    4. A2DP connection is established");
		} else {
			const char *state_str = (play_state == BT_AVRCP_PLAY_STATE_STOPPED)  ? "STOPPED" :
						(play_state == BT_AVRCP_PLAY_STATE_PLAYING)  ? "PLAYING" :
						(play_state == BT_AVRCP_PLAY_STATE_PAUSED)   ? "PAUSED" :
						(play_state == BT_AVRCP_PLAY_STATE_FWD_SEEK) ? "FWD_SEEK" :
						(play_state == BT_AVRCP_PLAY_STATE_REV_SEEK) ? "REV_SEEK" :
											       "UNKNOWN";
			Log("  [OK] AVRCP connected (Play state: %s)", state_str);
		}
		Log("");

		// Step 2: Get current playing info
		Log("Step 2: Getting current playing info...");
		bt_avrcp_now_playing_info_t now_playing_info;
		memset(&now_playing_info, 0, sizeof(now_playing_info));
		status = bt_avrcp_get_now_playing_info(&now_playing_info);

		if (status != BT_STATUS_SUCCESS) {
			Log("  [FAIL] Failed to get now playing info: %s", bt_get_error_string(status));
			Log("  Make sure a track is currently playing on the remote device");
		} else {
			Log("  [OK] Current track info retrieved");
			Log("    Title: %s",
			    strlen(now_playing_info.title) > 0 ? now_playing_info.title : "(not available)");
			Log("    Artist: %s",
			    strlen(now_playing_info.artist) > 0 ? now_playing_info.artist : "(not available)");
			Log("    Album: %s",
			    strlen(now_playing_info.album) > 0 ? now_playing_info.album : "(not available)");
			Log("    Cover Art Handle: %s",
			    strlen(now_playing_info.art_handle) > 0 ? now_playing_info.art_handle : "(not available)");
		}
		Log("");

		// Step 3: Check for cover art handle and request image
		Log("Step 3: Testing cover art image retrieval...");
		if (status == BT_STATUS_SUCCESS && strlen(now_playing_info.art_handle) > 0) {
			Log("  [OK] Cover art handle found: %s", now_playing_info.art_handle);
			Log("  Requesting cover art image...");

			status = bt_avrcp_get_cover_art_image(NULL, now_playing_info.art_handle);

			if (status == BT_STATUS_SUCCESS) {
				Log("  [OK] Cover art image request sent successfully");
				Log("");
				Log("  Test in progress...");
				Log("  Waiting for image data (will be delivered via callback)");
				Log("");
				Log("  Expected callback:");
				Log("    OnAVRCPCoverArtImage() - Will be called with:");
				Log("      - SUCCESS + image data: Test passed");
				Log("      - Error status: Check error message for details");
			} else {
				Log("  [FAIL] Failed to request cover art image: %s", bt_get_error_string(status));
				Log("");
				if (status == BT_STATUS_NOT_READY) {
					Log("  Troubleshooting:");
					Log("    1. Check if OnAVRCPCoverArtPSM callback was called");
					Log("       (PSM should be non-zero for cover art support)");
					Log("    2. Ensure AVRCP connection is active");
					Log("    3. Verify OBEX/BIP implementation is working");
				} else if (status == BT_STATUS_BUSY) {
					Log("  Another cover art request is already in progress");
					Log("  Wait for the current request to complete");
				} else if (status == BT_STATUS_PARM_INVALID) {
					Log("  Invalid art handle parameter");
				}
			}
		} else {
			Log("  [SKIP] No cover art handle available");
			Log("");
			Log("  Possible reasons:");
			Log("    1. Remote device doesn't support AVRCP Cover Art feature");
			Log("    2. Current track doesn't have cover art metadata");
			Log("    3. Cover art feature not enabled on remote device");
			Log("");
			Log("  To verify cover art support:");
			Log("    - Check OnAVRCPCoverArtPSM callback output");
			Log("    - PSM should be non-zero if cover art is supported");
			Log("    - If PSM is 0, the remote device doesn't support cover art");
		}
		Log("");
		Log("=== Test Complete ===");
		Log("Note: Check callback output (OnAVRCPCoverArtImage) for final test results");
}

static bool GetHfpPeerFromArg(char **pp, bt_addr_t *addr, char *addr_str, size_t addr_str_len, const char *usage)
{
	char input[32];

	if (!addr || !addr_str || addr_str_len == 0)
		return false;

	input[0] = '\0';
	if (pp && *pp)
		GetString(pp, input, sizeof(input));

	if (input[0] != '\0') {
		if (bt_addr_from_string(input, addr) != 0) {
			Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			return false;
		}
		snprintf(addr_str, addr_str_len, "%s", input);
		return true;
	}

	if (s_hfp_connected_valid) {
		*addr = s_hfp_connected_peer;
		bt_addr_to_string(addr, addr_str);
		return true;
	}

	Log("Usage: %s", usage);
	Log("No cached HFP peer yet. Connect phone HFP first or pass <addr>.");
	return false;
}

static void RunHfpPeerCommand(char *p, const char *label, int (*fn)(const bt_addr_t *), const char *usage)
{
	bt_addr_t addr;
	char addr_str[BT_ADDR_STR_LEN];
	if (!GetHfpPeerFromArg(&p, &addr, addr_str, sizeof(addr_str), usage))
		return;

	int status = fn(&addr);
			if (status == BT_STATUS_SUCCESS) {
		Log("%s sent to %s", label, addr_str);
			} else {
		Log("%s failed for %s: %s", label, addr_str, bt_get_error_string((bt_status_t)status));
	}
}

static void DoHfpConnect(char *p)
{
		bt_addr_t addr;
	char addr_str[BT_ADDR_STR_LEN];
	if (!GetHfpPeerFromArg(&p, &addr, addr_str, sizeof(addr_str), "hfp_connect <addr>"))
			return;

	int status = bt_hfp_client_connect(&addr);
		if (status == BT_STATUS_SUCCESS) {
		Log("HFP Client connect initiated to %s", addr_str);
		} else {
		Log("HFP Client connect failed for %s: %s", addr_str, bt_get_error_string((bt_status_t)status));
	}
}

static void DoHfpDisconnect(char *p)
{
	RunHfpPeerCommand(p, "HFP Client disconnect", bt_hfp_client_disconnect, "hfp_disconnect [addr]");
}

static void DoHfpAnswer(char *p)
{
	RunHfpPeerCommand(p, "HFP answer", bt_hfp_client_answer, "hfp_answer [addr]");
}

static void DoHfpReject(char *p)
{
	RunHfpPeerCommand(p, "HFP reject", bt_hfp_client_reject, "hfp_reject [addr]");
}

static void DoHfpHangup(char *p)
{
	RunHfpPeerCommand(p, "HFP hangup", bt_hfp_client_hangup, "hfp_hangup [addr]");
}

static void DoHfpCalls(char *p)
{
	RunHfpPeerCommand(p, "HFP current-calls query", bt_hfp_client_query_current_calls, "hfp_calls [addr]");
}

static void DoHfpAudioOn(char *p)
{
	RunHfpPeerCommand(p, "HFP SCO audio connect", bt_hfp_client_connect_audio, "hfp_audio_on [addr]");
}

static void DoHfpAudioOff(char *p)
{
	RunHfpPeerCommand(p, "HFP SCO audio disconnect", bt_hfp_client_disconnect_audio, "hfp_audio_off [addr]");
}

static void DoHfpDial(char *p)
{
	char number[64];
		bt_addr_t addr;
	char addr_str[BT_ADDR_STR_LEN];

	GetString(&p, number, sizeof(number));
	if (number[0] == '\0') {
		Log("Usage: hfp_dial <number> [addr]");
			return;
		}

	if (!GetHfpPeerFromArg(&p, &addr, addr_str, sizeof(addr_str), "hfp_dial <number> [addr]"))
			return;

	int status = bt_hfp_client_dial(&addr, number);
		if (status == BT_STATUS_SUCCESS) {
		Log("HFP dial sent to %s number=%s", addr_str, number);
		} else {
		Log("HFP dial failed for %s number=%s: %s", addr_str, number, bt_get_error_string((bt_status_t)status));
		}
	}

static void DoConnect(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			if (!g_adapter_enabled) {
				Log("ERROR: Bluetooth must be enabled first");
				return;
			}
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				/* If already bonded, just initiate profile connects.
				 * Using bt_device_connect() (create_bond) on bonded devices can trigger
				 * unwanted re-pairing or security collisions in some stacks. */
				if (is_classic_bonded_device(&addr)) {
					Log("Device is already bonded, initiating direct profile connections...");
					g_outgoing_connection = true;
					g_outgoing_addr = addr;
					start_classic_profiles(&addr, addr_str);
					return;
				}

				/* Keep existing bond for normal reconnect.
				 * If re-pairing is needed, user can run: unbond <addr> */
				int status = bt_device_connect(&addr);
				if (status == BT_STATUS_SUCCESS) {
					Log("Connection initiated to %s", addr_str);
					g_outgoing_connection = true;
					g_outgoing_addr = addr;
					/* bt_device_connect() triggers bonding path; remember this to avoid duplicate
					 * bt_classic_start_pairing() in OnDeviceConnected. */
					if (!is_classic_bonded_device(&addr)) {
						g_connect_pairing_addr = addr;
						g_connect_pairing_pending = true;
						g_pending_profile_connect_addr = addr;
						g_pending_profile_connect = true;
						Log("  Pairing is expected for this unbonded device, waiting for completion...");
						Log("  NOTE: Please ensure you have unpaired this device from your phone first!");
					}
				} else {
					Log("Failed to connect: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: connect <addr>");
		}
}

static void DoDisconnect(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				/* Request profile disconnections first to ensure the stack allows the ACL to close. */
				Log("Disconnecting profiles for %s...", addr_str);
				if (g_a2dp_src_initialized) {
					(void)bt_a2dp_src_disconnect(&addr);
				}
				(void)bt_hfp_client_disconnect(&addr);
				(void)bt_a2dp_disconnect(&addr);
				(void)bt_avrcp_disconnect(&addr);
				(void)bt_hfp_client_disconnect_audio(&addr);

				/* Give profiles a moment to process signaling */
				usleep(200000); 

				/* Request ACL disconnection (Classic + BLE) */
				int status_c = bt_device_disconnect(&addr);
				int status_b = bt_ble_disconnect(&addr);

				if (status_c == BT_STATUS_SUCCESS) {
					Log("Classic disconnection initiated for %s", addr_str);
				} else if (status_c != BT_STATUS_NOT_READY) {
					Log("Classic disconnect failed: %s", bt_get_error_string((bt_status_t)status_c));
				}

				if (status_b == BT_STATUS_SUCCESS) {
					Log("BLE disconnection initiated for %s", addr_str);
				} else if (status_b != BT_STATUS_NOT_READY) {
					Log("BLE disconnect failed: %s", bt_get_error_string((bt_status_t)status_b));
				}

				Log("  Note: Connection close is asynchronous. Use 'connlist' to verify final state.");
				Log("  If nothing happens, use 'unbond %s' to fully disconnect.", addr_str);
			} else {
				Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: disconnect <addr>");
		}
}

static void DoIsconnected(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				bool connected = false;
				int status = bt_device_is_connected(&addr, &connected);
				if (status == BT_STATUS_SUCCESS) {
					Log("Device %s: %s", addr_str, connected ? "connected" : "disconnected");
				} else {
					Log("Failed: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: isconnected <addr>");
		}
}

static void DoGetinfo(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				bt_device_info_t info;
				memset(&info, 0, sizeof(info));
				int status = bt_device_get_info(&addr, &info);
				if (status == BT_STATUS_SUCCESS) {
					Log("Device %s: name=%s rssi=%d cod=0x%06X type=%u",
					    addr_str, info.name[0] ? info.name : "(none)", info.rssi,
					    (unsigned)info.class_of_device, (unsigned)info.type);
				} else {
					Log("Failed to get info: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: getinfo <addr>");
		}
}

static void DoUnbond(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			/* Check if parameter is "all" to remove all bonded devices */
			if (strcmp(addr_str, "all") == 0) {
				bt_bonded_device_t list[32];
				int count = 32;
				int status = bt_device_get_bonded_devices(list, &count);
				if (status != BT_STATUS_SUCCESS) {
					Log("Failed to get bonded devices: %s", bt_get_error_string(status));
					return;
				}
				if (count == 0) {
					Log("No bonded devices to remove");
					return;
				}
				Log("Removing all %d bonded device(s)...", count);
				int success_count = 0;
				int fail_count = 0;
				for (int i = 0; i < count; i++) {
					char addr_str_tmp[BT_ADDR_STR_LEN];
					bt_addr_to_string(&list[i].addr, addr_str_tmp);
					status = bt_device_delete_bonded_device(&list[i].addr);
					if (status == BT_STATUS_SUCCESS) {
						Log("  [%d/%d] Bond removed for %s (%s)", i + 1, count, addr_str_tmp, 
						    list[i].name[0] ? list[i].name : "(none)");
						success_count++;
					} else {
						Log("  [%d/%d] Failed to unbond %s: %s", i + 1, count, addr_str_tmp, 
						    bt_get_error_string(status));
						fail_count++;
					}
				}
				Log("Unbond all completed: %d succeeded, %d failed", success_count, fail_count);
			} else {
				bt_addr_t addr;
				/* Use bt_addr_from_string so parsed order matches bonded list display (bt_addr_to_string) */
				if (bt_addr_from_string(addr_str, &addr) == 0) {
					int status = bt_device_delete_bonded_device(&addr);
					if (status == BT_STATUS_SUCCESS) {
						Log("Bond removed for %s", addr_str);
					} else if (status == BT_STATUS_BOND_NOT_FOUND) {
						Log("Device %s not in bonded list", addr_str);
						Log("  Tip: BLE bonds are stored by identity address; use the address from 'bonded' list, not the connection address (e.g. random) from 'bleconnlist'");
					} else {
						Log("Failed to unbond: %s", bt_get_error_string(status));
					}
				} else {
					Log("Invalid address. Use AA:BB:CC:DD:EE:FF or 'all'");
				}
			}
		} else {
			Log("Usage: unbond <addr|all>");
		}
	}

static void DoPair(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				int status = bt_classic_start_pairing(&addr);
				if (status == BT_STATUS_SUCCESS) {
					Log("Pairing initiated with %s", addr_str);
				} else {
					Log("Failed to start pairing: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: pair <addr>");
		}
}

static void DoSdpadd(char *p)
	{
		(void)p;
		/* Add a test SDP service record (Serial Port 0x1101). */
		bt_sdp_service_record_t record;
		memset(&record, 0, sizeof(record));
		record.service_uuid = 0x1101;  /* Serial Port */
		record.profile_uuid = 0x1101;
		record.rfcomm_channel = 0;     /* dynamic */
		record.l2cap_psm = 0;
		snprintf(record.service_name, sizeof(record.service_name), "BT_API_Test_SPP");
		uint32_t handle = 0;
		int status = bt_classic_sdp_add_service(&record, &handle);
		if (status == BT_STATUS_SUCCESS) {
			g_sdp_handle = handle;
			Log("SDP service added: handle=%lu UUID=0x1101 (Serial Port)", (unsigned long)handle);
		} else {
			Log("Failed to add SDP service: %s", bt_get_error_string(status));
		}
}

static void DoSdpremove(char *p)
	{
		(void)p;
		uint32_t handle = (uint32_t)GetInt(&p, (int)g_sdp_handle);
		if (handle == 0) {
			Log("Usage: sdpremove <handle> (or run sdpadd first, then sdpremove <handle>)");
			return;
		}
		int status = bt_classic_sdp_remove_service(handle);
		if (status == BT_STATUS_SUCCESS) {
			if (handle == g_sdp_handle)
				g_sdp_handle = 0;
			Log("SDP service removed: handle=%lu", (unsigned long)handle);
		} else {
			Log("Failed to remove SDP service: %s", bt_get_error_string(status));
		}
}

static void DoSdpquery(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint32_t uuid_val = GetInt(&p, 0x1101);
		if (addr_str[0] == '\0') {
			Log("Usage: sdpquery <addr> [uuid] (e.g. sdpquery AA:BB:CC:DD:EE:FF 0x1101)");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
			return;
		}
		bt_sdp_query_result_t result;
		memset(&result, 0, sizeof(result));
		int status = bt_classic_sdp_query_service(&addr, (uint16_t)(uuid_val & 0xFFFF), &result);
		if (status == BT_STATUS_SUCCESS) {
			if (result.found) {
				Log("SDP query %s UUID=0x%04X: found rfcomm=%u l2cap_psm=%u name=%s",
				    addr_str, (unsigned)(uint16_t)(uuid_val & 0xFFFF),
				    (unsigned)result.rfcomm_channel, (unsigned)result.l2cap_psm,
				    result.service_name[0] ? result.service_name : "(none)");
			} else {
				Log("SDP query %s UUID=0x%04X: not found", addr_str, (unsigned)(uint16_t)(uuid_val & 0xFFFF));
			}
		} else {
			Log("SDP query failed: %s", bt_get_error_string(status));
		}
}


static const char *PbapTestItemTypeName(bt_pbap_item_type_t type)
{
	switch (type) {
	case BT_PBAP_ITEM_TYPE_NAME:
		return "contact";
	case BT_PBAP_ITEM_TYPE_DIAL:
		return "dial";
	case BT_PBAP_ITEM_TYPE_ANSWERED:
		return "answered";
	case BT_PBAP_ITEM_TYPE_MISSED:
		return "missed";
	default:
		return "unknown";
	}
}

static void PbapTestItemCb(const bt_addr_t *addr, const bt_pbap_item_t *item, void *user_data)
{
	int *count = (int *)user_data;
	char addr_str[BT_ADDR_STR_LEN];

	if (!item || !count)
		return;
	if (addr)
		bt_addr_to_string(addr, addr_str);
	else
		snprintf(addr_str, sizeof(addr_str), "(none)");

	Log("PBAP item[%d] peer=%s type=%s(%d) name=\"%.*s\" number=\"%.*s\" date=\"%.*s\"",
	    *count, addr_str, PbapTestItemTypeName(item->type), (int)item->type,
	    (int)item->name_len, item->name ? item->name : "",
	    (int)item->phone_num_len, item->phone_num ? item->phone_num : "",
	    (int)item->date_len, item->date ? item->date : "");
	(*count)++;
}

static bool GetPbapPeerFromArg(char **pp, bt_addr_t *addr, char *addr_str, size_t addr_str_len, const char *usage)
{
	char input[32];

	if (!addr || !addr_str || addr_str_len == 0)
		return false;

	input[0] = '\0';
	if (pp && *pp)
		GetString(pp, input, sizeof(input));

	if (input[0] != '\0') {
		if (bt_addr_from_string(input, addr) != 0) {
			Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			return false;
		}
		snprintf(addr_str, addr_str_len, "%s", input);
		return true;
	}

	if (s_hfp_connected_valid) {
		*addr = s_hfp_connected_peer;
		bt_addr_to_string(addr, addr_str);
		return true;
	}
	if (s_a2dp_connected_valid) {
		*addr = s_a2dp_connected_peer;
		bt_addr_to_string(addr, addr_str);
		return true;
	}

	Log("Usage: %s", usage);
	Log("No cached Classic peer yet. Connect phone HFP/A2DP first or pass <addr>.");
	return false;
}

static void RunPbapTest(char *p, bool call_history)
{
	bt_addr_t addr;
	char addr_str[BT_ADDR_STR_LEN];
	bool connected = false;
	int count = 0;
	int status;

	if (!g_adapter_enabled) {
		Log("ERROR: Bluetooth must be enabled first");
		return;
	}
	if (!GetPbapPeerFromArg(&p, &addr, addr_str, sizeof(addr_str),
				call_history ? "pbap_calls [addr]" : "pbap_contacts [addr]"))
		return;

	status = bt_device_is_connected(&addr, &connected);
	if (status != BT_STATUS_SUCCESS || !connected) {
		Log("PBAP peer %s is not Classic-connected (status=%s connected=%d)",
		    addr_str, bt_get_error_string((bt_status_t)status), connected ? 1 : 0);
		Log("Run connect/init profile flow first, then retry.");
		return;
	}

	Log("PBAP %s pull start peer=%s timeout=30000ms",
	    call_history ? "call history" : "phonebook", addr_str);
	if (call_history)
		status = bt_pbap_pull_call_history(&addr, PbapTestItemCb, &count, 30000);
	else
		status = bt_pbap_pull_phonebook(&addr, PbapTestItemCb, &count, 30000);

	Log("PBAP %s pull done peer=%s status=%s(%d) count=%d",
	    call_history ? "call history" : "phonebook",
	    addr_str, bt_get_error_string((bt_status_t)status), status, count);
	if (status != BT_STATUS_SUCCESS) {
		Log("PBAP failure hints: confirm phone PBAP permission, phone is paired, and SDP 0x112F is present.");
		Log("You can run: sdpquery %s 0x112F", addr_str);
	}
}

static void DoPbapContacts(char *p)
{
	RunPbapTest(p, false);
}

static void DoPbapCalls(char *p)
{
	RunPbapTest(p, true);
}
static void DoBlescan(char *p)
	{
		char sub[16];
		GetString(&p, sub, sizeof(sub));
		bool use_whitelist = (strcmp(sub, "wl") == 0 || strcmp(sub, "whitelist") == 0);
		bt_ble_scan_params_t params = {
			.scan_interval = 0x0010, .scan_window = 0x0010, .active_scan = true, .filter_duplicates = true,
			.use_whitelist = use_whitelist
		};
		bt_ble_scan_callbacks_t callbacks = { .on_device_found = OnBLEDeviceFound,
						      .on_scan_state_changed = OnBLEScanStateChanged };
		int status = bt_ble_start_scan(&params, &callbacks);
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE scan started%s", use_whitelist ? " (whitelist only)" : "");
		} else {
			Log("Failed to start BLE scan: %s", bt_get_error_string(status));
		}
}

static void DoBlescanstop(char *p)
	{
		(void)p;
		int status = bt_ble_stop_scan();
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE scan stopped");
		} else {
			Log("Failed to stop BLE scan: %s", bt_get_error_string(status));
		}
}

static void DoBlescanning(char *p)
	{
		(void)p;
		bool scanning = false;
		int status = bt_ble_is_scanning(&scanning);
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE scan: %s", scanning ? "active" : "idle");
		} else {
			Log("Failed to get BLE scan state: %s", bt_get_error_string(status));
		}
}

static void DoBleconnect(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				int status = bt_ble_gatt_connect(&addr, NULL);
				if (status == BT_STATUS_SUCCESS) {
					Log("BLE connection initiated to %s", addr_str);
				} else {
					Log("Failed to connect: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: bleconnect <addr>");
		}
}

static void DoBledisconnect(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				/* Use bt_ble_disconnect so it works for both GATT client (outgoing)
				 * and GATT server (incoming, e.g. phone connected to us) connections. */
				int status = bt_ble_disconnect(&addr);
				if (status == BT_STATUS_SUCCESS) {
					Log("BLE disconnection initiated from %s", addr_str);
				} else {
					Log("Failed to disconnect: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: bledisconnect <addr>");
		}
}

static void DoBleconn(char *p)
	{
		(void)p;
		/* bt_ble_connect (BLE connection, not GATT client) */
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				int status = bt_ble_connect(&addr, NULL);
				if (status == BT_STATUS_SUCCESS) {
					Log("BLE connection (bt_ble_connect) initiated to %s", addr_str);
				} else {
					Log("Failed: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: bleconn <addr>");
		}
}

static void DoBleconninfo(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				bt_ble_conn_status_t info;
				memset(&info, 0, sizeof(info));
				int status = bt_ble_get_connection_info(&addr, &info);
				if (status == BT_STATUS_SUCCESS) {
					const char *state_str = (info.state == BT_BLE_CONN_STATE_DISCONNECTED) ? "DISCONNECTED" :
								(info.state == BT_BLE_CONN_STATE_CONNECTING) ? "CONNECTING" :
								(info.state == BT_BLE_CONN_STATE_CONNECTED) ? "CONNECTED" :
								(info.state == BT_BLE_CONN_STATE_DISCONNECTING) ? "DISCONNECTING" : "?";
					Log("BLE conn %s: state=%s handle=%u mtu=%u sec_level=%u interval=%u latency=%u timeout=%u",
					    addr_str, state_str, (unsigned)info.conn_handle, (unsigned)info.mtu,
					    (unsigned)info.security_level,
					    (unsigned)info.conn_interval, (unsigned)info.conn_latency, (unsigned)info.conn_timeout);
				} else {
					Log("Failed to get BLE connection info: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address.");
			}
		} else {
			Log("Usage: bleconninfo <addr>");
		}
}

static void DoBleconnparam(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint32_t min_i = GetInt(&p, 24);   /* 1.25ms units, 24 = 30ms */
		uint32_t max_i = GetInt(&p, 40);   /* 40 = 50ms */
		uint32_t lat   = GetInt(&p, 0);
		uint32_t to    = GetInt(&p, 500);  /* 10ms units, 500 = 5s */
		if (addr_str[0] == '\0') {
			Log("Usage: bleconnparam <addr> [min_interval] [max_interval] [latency] [timeout]");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address.");
			return;
		}
		bt_ble_conn_params_t params;
		params.min_conn_interval = (uint16_t)(min_i & 0xFFFF);
		params.max_conn_interval = (uint16_t)(max_i & 0xFFFF);
		params.conn_latency = (uint16_t)(lat & 0xFFFF);
		params.sup_timeout = (uint16_t)(to & 0xFFFF);
		int status = bt_ble_request_conn_param_update(&addr, &params);
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE connection parameter update requested for %s", addr_str);
		} else {
			Log("Failed: %s", bt_get_error_string(status));
		}
}

static void DoBlerssi(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				int8_t rssi = 0;
				int status = bt_ble_read_rssi(&addr, &rssi);
				if (status == BT_STATUS_SUCCESS) {
					Log("BLE RSSI %s: %d dBm", addr_str, (int)rssi);
				} else {
					Log("Failed to read BLE RSSI: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address.");
			}
		} else {
			Log("Usage: blerssi <addr>");
		}
}

static void DoBlepair(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				int status = bt_ble_start_pairing(&addr);
				if (status == BT_STATUS_SUCCESS) {
					Log("BLE pairing initiated with %s", addr_str);
				} else {
					Log("Failed to start BLE pairing: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address format. Use AA:BB:CC:DD:EE:FF");
			}
		} else {
			Log("Usage: blepair <addr>");
		}
}

static void DoBlewhitelist(char *p)
	{
		(void)p;
		char sub[16];
		GetString(&p, sub, sizeof(sub));
		if (strcmp(sub, "add") == 0) {
			char addr_str[32];
			GetString(&p, addr_str, sizeof(addr_str));
			if (addr_str[0] != '\0') {
				bt_addr_t addr;
				if (bt_addr_from_string(addr_str, &addr) == 0) {
					int status = bt_ble_whitelist_add(&addr);
					if (status == BT_STATUS_SUCCESS) {
						Log("Added %s to BLE whitelist", addr_str);
					} else {
						Log("Failed: %s", bt_get_error_string(status));
					}
				} else {
					Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
				}
			} else {
				Log("Usage: blewhitelist add <addr>");
			}
		} else if (strcmp(sub, "remove") == 0) {
			char addr_str[32];
			GetString(&p, addr_str, sizeof(addr_str));
			if (addr_str[0] != '\0') {
				bt_addr_t addr;
				if (bt_addr_from_string(addr_str, &addr) == 0) {
					int status = bt_ble_whitelist_remove(&addr);
					if (status == BT_STATUS_SUCCESS) {
						Log("Removed %s from BLE whitelist", addr_str);
					} else {
						Log("Failed: %s", bt_get_error_string(status));
					}
				} else {
					Log("Invalid address.");
				}
			} else {
				Log("Usage: blewhitelist remove <addr>");
			}
		} else if (strcmp(sub, "clear") == 0) {
			int status = bt_ble_whitelist_clear();
			if (status == BT_STATUS_SUCCESS) {
				Log("BLE whitelist cleared");
			} else {
				Log("Failed: %s", bt_get_error_string(status));
			}
		} else {
			Log("Usage: blewhitelist add|remove|clear [addr]");
		}
}

static void DoBleadvertise(char *p)
	{
		(void)p;
		if (!g_adapter_enabled) {
			Log("ERROR: Bluetooth must be enabled first");
		} else {
			Log("Starting BLE advertising...");
			Log("  Using BleAdvertisingManager for full BLE advertising support");
			Log("  Device will be discoverable via BLE (not Classic Bluetooth)");

			// Disable Classic Bluetooth discoverable mode to force BLE-only connection
			// This prevents phones from connecting via Classic Bluetooth
			Log("  Disabling Classic Bluetooth discoverable mode...");
			if (bt_test_set_discoverable(0) == 0) {
				Log("  ?? Classic Bluetooth discoverable mode disabled");
				Log("  Device will only be discoverable via BLE");
			} else {
				Log("  WARNING: Failed to disable Classic Bluetooth discoverable mode");
				Log("  Phone may still connect via Classic Bluetooth instead of BLE");
			}

			// Check if GATT services are added
			if (!g_gatt_service_added) {
				Log("  WARNING: No GATT services added yet!");
				Log("  Run 'gattadd' before advertising to ensure BLE connection works");
			} else {
				Log("  ?? GATT services are ready");
			}

			bt_ble_adv_callbacks_t callbacks = { .on_adv_state_changed = OnBLEAdvStateChanged };
			// Use default parameters (NULL)
			int status = bt_ble_start_advertising(NULL, &callbacks);
			if (status == BT_STATUS_SUCCESS) {
				Log("BLE advertising started");
				Log("  Device should be discoverable via BLE only");
				Log("  IMPORTANT: Make sure phone scans for BLE devices (not Classic Bluetooth)");
				Log("  If phone connects via Classic Bluetooth, check phone's scan mode");
				Log("  Make sure to run 'setname <name>' to set device name");
				Log("  Make sure to run 'gattadd' to add GATT services");

				// Check if callback was triggered (should see "BLE advertising state: STARTED")
				// If not, there might be a delay or the callback is in a different thread
				bool is_adv = false;
				if (bt_ble_is_advertising(&is_adv) == BT_STATUS_SUCCESS) {
					if (is_adv) {
						Log("  ?? Advertising confirmed active");
					} else {
						Log("  WARNING: Advertising state not yet active (callback may be delayed)");
						Log("  Wait a moment and check if 'BLE advertising state: STARTED' appears");
					}
				}
			} else {
				Log("Failed to start BLE advertising: %s", bt_get_error_string(status));
				if (status == BT_STATUS_NOT_READY) {
					Log("  BleAdvertisingManager may not be initialized");
					Log("  This usually happens if Bluetooth stack is not fully ready");
				}
			}
		}
}

static void DoBleadvertisestop(char *p)
	{
		(void)p;
		int status = bt_ble_stop_advertising();
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE advertising stopped");
		} else {
			Log("Failed to stop BLE advertising: %s", bt_get_error_string(status));
		}
}

static void DoIsbleadv(char *p)
	{
		(void)p;
		bool adv = false;
		int status = bt_ble_is_advertising(&adv);
		if (status == BT_STATUS_SUCCESS) {
			Log("BLE advertising: %s", adv ? "active" : "idle");
		} else {
			Log("Failed to get BLE advertising state: %s", bt_get_error_string(status));
		}
}

static void DoBleadvflags(char *p)
	{
		char arg[16];
		GetString(&p, arg, sizeof(arg));
		if (arg[0] == '\0') {
			bool dual = false;
			bt_ble_get_adv_flags_dual_mode(&dual);
			Log("BLE adv Flags: %s (0=BLE-only/BR/EDR Not Supported, 1=dual-mode/Simultaneous LE+BR/EDR)", dual ? "dual-mode(1)" : "BLE-only(0)");
			return;
		}
		if (strcmp(arg, "0") == 0) {
			bt_ble_set_adv_flags_dual_mode(false);
			Log("BLE adv Flags set to BLE-only (BR/EDR Not Supported). Restart advertising to apply.");
		} else if (strcmp(arg, "1") == 0) {
			bt_ble_set_adv_flags_dual_mode(true);
			Log("BLE adv Flags set to dual-mode (Simultaneous LE+BR/EDR). Restart advertising to apply.");
		} else {
			Log("Usage: bleadvflags [0|1]  (no arg = query)");
		}
	}

static void DoBletest(char *p)
	{
		char dev_name_buf[249];
		const char *dev_name = NULL;

		/* Optional parameter: device name. If not provided, use default. */
		GetString(&p, dev_name_buf, sizeof(dev_name_buf));
		if (dev_name_buf[0] == '\0') {
			dev_name = "BT5-BLE";
			Log("=== Setting up simple BLE peripheral (DIS + Battery + open GATT), name='%s' (default) ===",
			    dev_name);
		} else {
			dev_name = dev_name_buf;
			Log("=== Setting up simple BLE peripheral (DIS + Battery + open GATT), name='%s' ===",
			    dev_name);
		}

		int status;

		g_bletest_simple_active = true;
		g_bletest_pair_on_connect = true;
		g_bletest_pairing_started = false;
		g_bletest_peer_connected = false;
		memset(&g_bletest_pair_addr, 0, sizeof(g_bletest_pair_addr));

		// Step 1: Ensure adapter is initialized
		if (!g_api_initialized) {
			Log("Step 1: Initializing Bluetooth adapter...");
			bt_adapter_callbacks_t adapter_callbacks = { .on_state_changed = OnAdapterStateChanged,
						     .on_property_changed = OnAdapterPropertyChanged };
			status = bt_adapter_init(&adapter_callbacks);
			if (status != BT_STATUS_SUCCESS) {
				Log("ERROR: Failed to init adapter: %s", bt_get_error_string(status));
				return;
			}
			bt_device_callbacks_t device_callbacks = { .on_device_found = OnDeviceFound,
							   .on_device_connected = OnDeviceConnected,
							   .on_device_disconnected = OnDeviceDisconnected,
							   .on_discovery_state_changed = OnDiscoveryStateChanged };
			bt_device_register_callbacks(&device_callbacks);
			bt_ble_pairing_callbacks_t ble_pairing_callbacks = { .on_pairing_request = OnBLEPairingRequest,
									     .on_passkey_request = NULL,
									     .on_pairing_complete = OnBLEPairingComplete };
			bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);
			bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed = OnGATTConnectionStateChanged };
			status = bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
			if (status != BT_STATUS_SUCCESS) {
				Log("WARNING: Failed to register GATT server callbacks: %s", bt_get_error_string(status));
			} else {
				status = bt_ble_gatt_register_server_app();
				if (status != BT_STATUS_SUCCESS) {
					Log("WARNING: Failed to register GATT server app: %s", bt_get_error_string(status));
				}
			}
			bt_ble_conn_callbacks_t conn_cb2 = { .on_conn_state_changed = OnBLEConnStateChanged,
						    .on_mtu_changed = OnBLEMTUChanged,
						    .on_phy_changed = NULL,
						    .on_conn_params_changed = OnBLEConnParamsChanged };
			bt_ble_register_conn_callbacks(&conn_cb2);
			g_api_initialized = true;
			Log("  ?? Bluetooth adapter initialized");
		} else {
			Log("Step 1: Bluetooth adapter already initialized");
		}

		// Step 1.5: Always register BLE pairing callbacks (must be set before connection to avoid SMP_RSP_TIMEOUT)
		Log("Step 1.5: Registering BLE pairing callbacks (required for timely pairing response)...");
		bt_ble_pairing_callbacks_t ble_pairing_callbacks_phone2 = { .on_pairing_request = OnBLEPairingRequest,
									.on_passkey_request = NULL,
									.on_pairing_complete = OnBLEPairingComplete };
		status = bt_ble_register_pairing_callbacks(&ble_pairing_callbacks_phone2);
		if (status == BT_STATUS_SUCCESS) {
			Log("  ?? BLE pairing callbacks registered");
		} else {
			Log("  WARNING: Failed to register BLE pairing callbacks: %s", bt_get_error_string(status));
		}

		// Step 2: Ensure adapter is enabled
		if (!g_adapter_enabled) {
			Log("Step 2: Enabling Bluetooth adapter...");
			status = bt_adapter_enable();
			if (status == BT_STATUS_SUCCESS) {
				Log("  Bluetooth enable initiated, waiting...");
				int timeout_ms = 5000;
				int interval_ms = 100;
				while (!g_adapter_enabled && timeout_ms > 0) {
					usleep(interval_ms * 1000);
					timeout_ms -= interval_ms;
				}
				if (g_adapter_enabled) {
					Log("  ?? Bluetooth adapter enabled");
				} else {
					Log("  WARNING: Timeout waiting for adapter to enable");
					Log("  Continuing anyway...");
				}
			} else {
				Log("  WARNING: Failed to enable adapter: %s", bt_get_error_string(status));
				Log("  Continuing anyway...");
			}
		} else {
			Log("Step 2: Bluetooth adapter already enabled");
		}

		// Step 3: Set device name
		Log("Step 3: Setting device name to '%s'...", dev_name);
		status = bt_adapter_set_name(dev_name);
		if (status == BT_STATUS_SUCCESS) {
			Log("  ?? Device name set to '%s'", dev_name);
		} else {
			Log("  WARNING: Failed to set device name: %s", bt_get_error_string(status));
			Log("  Continuing anyway...");
		}

		/* Explicit BLE IO caps for SMP (stack may otherwise differ from Classic default).
		 * iPhone + Just Works: NoInputNoOutput is the usual low-friction choice. */
		{
			bt_io_cap_t ble_io = BT_IO_CAP_NONE;
			bt_api_property_t prop = { .type = BT_API_PROPERTY_LOCAL_IO_CAPS_BLE,
						     .len = sizeof(bt_io_cap_t),
						     .val = &ble_io };
			status = bt_adapter_set_property(&prop);
			if (status == BT_STATUS_SUCCESS) {
				Log("Step 3b: BLE IO Capability = NoInputNoOutput (LE SMP / iPhone-friendly)");
			} else {
				Log("  WARNING: BLE IO Cap not set (%s); try manually: bleio 3",
				    bt_get_error_string(status));
			}
		}

		// Step 4: Disable Classic Bluetooth discoverable
		Log("Step 4: Disabling Classic Bluetooth discoverable mode...");
		if (bt_test_set_discoverable(0) == 0) {
			Log("  ?? Classic Bluetooth discoverable mode disabled");
		} else {
			Log("  WARNING: Failed to disable Classic Bluetooth discoverable mode");
		}

		// Step 5: Register GATT server and BLE conn callbacks
		Log("Step 5: Registering GATT server and BLE conn callbacks...");
		bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed = OnGATTConnectionStateChanged };
		status = bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("  WARNING: Failed to register GATT server callbacks: %s", bt_get_error_string(status));
		} else {
			Log("  ?? GATT server callbacks registered");
			status = bt_ble_gatt_register_server_app();
			if (status != BT_STATUS_SUCCESS) {
				Log("  WARNING: Failed to register GATT server app: %s", bt_get_error_string(status));
			}
		}
		bt_ble_conn_callbacks_t conn_callbacks = { .on_conn_state_changed = OnBLEConnStateChanged,
						  .on_mtu_changed = OnBLEMTUChanged,
						  .on_phy_changed = NULL,
						  .on_conn_params_changed = OnBLEConnParamsChanged };
		status = bt_ble_register_conn_callbacks(&conn_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("  WARNING: Failed to register BLE conn callbacks: %s", bt_get_error_string(status));
		} else {
			Log("  ?? BLE conn callbacks registered");
		}

		// Step 6: Wait for GATT system (async registration needs time)
	Log("Step 6: Waiting for GATT system to be ready...");
	usleep(2000000); // 2 seconds (GATT server registration is async)

	// Step 7: Add simple Device Information Service (DIS), no HID dependency.
	Log("Step 7: Adding DIS Model Number (0x180A/0x2A24)...");
	if (!g_dis_service_added) {
		bt_gatt_char_def_t dis_chars[] = {
			{ 0x2A24, BT_GATT_CHAR_PROP_READ, BT_GATT_PERM_READ, 32, 0, 0, 0 }
		};
		bt_gatt_service_def_t dis_svc = {
			.uuid = 0x180A, .is_primary = true, .chars = dis_chars, .char_count = 1
		};
		uint16_t dis_char_handles[1];
		status = bt_ble_gatt_add_service(&dis_svc, &g_dis_service_handle, dis_char_handles);
		if (status == BT_STATUS_SUCCESS) {
			g_dis_service_added = true;
			g_dis_model_handle = dis_char_handles[0];
			bt_ble_gatt_register_read_callback(g_dis_model_handle, OnGATTCharReadDIS);
			Log("  DIS added, Model Number handle=0x%04x", g_dis_model_handle);
		} else {
			Log("  WARNING: Failed to add DIS service: %s", bt_get_error_string(status));
		}
	} else {
		Log("  DIS already added, Model Number handle=0x%04x", g_dis_model_handle);
	}

	// Step 8: Add Battery Service (0x180F) with retry
	Log("Step 8: Adding Battery Service (0x180F)...");
	if (!g_battery_service_added) {
		bt_gatt_char_def_t battery_chars[] = {
			{ 0x2A19, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_NOTIFY, BT_GATT_PERM_READ, 1, 0, 0, 0 }  /* Battery Level */
		};
		bt_gatt_service_def_t battery_svc = {
			.uuid = 0x180F, .is_primary = true, .chars = battery_chars, .char_count = 1
		};
		uint16_t battery_svc_handle;
		uint16_t battery_char_handles[1];
		
		int retry_count = 3;
		for (int retry = 0; retry < retry_count; retry++) {
			status = bt_ble_gatt_add_service(&battery_svc, &battery_svc_handle, battery_char_handles);
			if (status == BT_STATUS_SUCCESS) {
				g_battery_service_added = true;
				g_battery_service_handle = battery_svc_handle;
				g_battery_level_handle = battery_char_handles[0];
				bt_ble_gatt_register_read_callback(g_battery_level_handle, OnGATTCharReadBattery);
				Log("  ?? Battery Service added, Battery Level handle=0x%04x", g_battery_level_handle);
				break;
			} else {
				if (retry < retry_count - 1) {
					Log("  GATT system not ready, retrying Battery in 1s... (%d/%d)", retry + 1, retry_count);
					usleep(1000000); // Wait 1 second before retry
				} else {
					Log("  WARNING: Failed to add Battery Service after %d attempts: %s", retry_count, bt_get_error_string(status));
				}
			}
		}
	} else {
		Log("  Battery Service already added");
	}	

		Log("Step 8.5: Skipping HID and ANCS; bletest is simple BLE only");
		
		// Step 9: Add custom GATT service (open permissions)
		Log("Step 9: Adding custom GATT service (open permissions)...");
		if (!g_gatt_phone_service_added) {
			/* Customer requirement: Service 0xDD00, Chars 0xDD01(R/W), 0xDD02(N), 0xDD03(W_no_resp) */
			bt_gatt_char_def_t chars[3] = {
				{ 0xDD01, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_WRITE,
				  BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, 512, 0, 0, 0 },
				{ 0xDD02, BT_GATT_CHAR_PROP_NOTIFY,
				  BT_GATT_PERM_READ, 512, 0, 0, 0 },
				{ 0xDD03, BT_GATT_CHAR_PROP_WRITE_NO_RESP,
				  BT_GATT_PERM_WRITE, 512, 0, 0, 0 }
			};
			bt_gatt_service_def_t service = {
				.uuid = 0xDD00, .is_primary = true, .chars = chars, .char_count = 3
			};
			uint16_t service_handle;
			uint16_t char_handles[3];

			int retry_count = 3;


			for (int retry = 0; retry < retry_count; retry++) {
				status = bt_ble_gatt_add_service(&service, &service_handle, char_handles);
				if (status == BT_STATUS_SUCCESS) { 
					g_gatt_phone_service_added = true;
					Log("  ?? Custom GATT service added, handle=0x%04x", service_handle);
					Log("    Char 0xDD01 handle=0x%04x", char_handles[0]);
					Log("    Char 0xDD02 handle=0x%04x", char_handles[1]);
					Log("    Char 0xDD03 handle=0x%04x", char_handles[2]);
					Log("    Service UUID: 0xDD00");
					for (int i = 0; i < 3; i++) {
						bt_ble_gatt_register_read_callback(char_handles[i], OnGATTCharRead);
						bt_ble_gatt_register_write_callback(char_handles[i], OnGATTCharWrite);
					}
					Log("  ?? Read/write callbacks registered for 0xDD01, 0xDD02, 0xDD03");
					break;
				} else {
					if (status == BT_STATUS_NOT_READY && retry < retry_count - 1) {
						Log("  GATT system not ready, retrying in 1s... (%d/%d)", retry + 1, retry_count);
						usleep(1000000);
					} else {
						Log("  ERROR: Failed to add GATT service: %s", bt_get_error_string(status));
						if (retry == retry_count - 1) {
							Log("  All retry attempts failed");
							return;
						}
					}
				}
			}
		} else {
			Log("  Custom GATT service already added");
		}

		// Step 10: BLE-only mode (no Classic) ?? ensure Classic is not discoverable/connectable
		Log("Step 10: Ensuring BLE-only mode (Classic disabled)...");
		bt_ble_stop_advertising();
		bt_ble_set_adv_flags_dual_mode(false);  /* BLE-only: Flags BR/EDR Not Supported */
		// 1. Keep Classic non-discoverable and non-connectable so nRF/phone sees LE only
		bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
		bt_test_set_discoverable(0);  // Also ensure Classic off
		usleep(500000);  // 500ms so controller applies NONE before we advertise
		
		// 2. Generic Appearance for a simple BLE peripheral, not HID.
		bt_adapter_set_appearance(0x0000);
		
		// 3. Keep Classic CoD empty because this command is BLE-only.
		if (bt_adapter_set_cod(0x000000) == BT_STATUS_SUCCESS) {
			Log("  CoD set to 0x000000 (simple BLE-only)");
		} else {
			Log("  WARNING: Failed to set CoD");
		}
		
		usleep(200000); 
		
		Log("  ?? Classic BT disabled (scan mode NONE), BLE-only visible to phone");

		// Step 11: Set simple BLE advertising data; no HID UUID, no HID appearance, no Swift Pair.
		Log("Step 11: Setting simple BLE advertising data...");
		uint8_t adv_data[31];
		uint8_t adv_len = 0;
		
		/* Flags: LE General Discoverable + BR/EDR Not Supported. */
		adv_data[adv_len++] = 0x02;
		adv_data[adv_len++] = 0x01;
		adv_data[adv_len++] = 0x06;
		
		/* Complete List of 16-bit Service UUIDs: DIS (0x180A), Battery (0x180F). */
		adv_data[adv_len++] = 0x05;
		adv_data[adv_len++] = 0x03;
		adv_data[adv_len++] = 0x0A;
		adv_data[adv_len++] = 0x18;
		adv_data[adv_len++] = 0x0F;
		adv_data[adv_len++] = 0x18;
		
		const char *name = dev_name;
		uint8_t name_size = (uint8_t)strlen(name);
		bool name_in_adv = false;
		if (adv_len + 2 + name_size <= 31) {
			adv_data[adv_len++] = 1 + name_size;
			adv_data[adv_len++] = 0x09;
			memcpy(&adv_data[adv_len], name, name_size);
			adv_len += name_size;
			name_in_adv = true;
		}
		
		status = bt_ble_set_adv_data(adv_data, adv_len);
		if (status != BT_STATUS_SUCCESS) {
			Log("  WARNING: Failed to set adv data before start: %s", bt_get_error_string(status));
		} else {
			Log("  Simple BLE adv data set (%d bytes, name='%s', name_in_adv=%d, Flags=0x06)",
			    adv_len, name, name_in_adv ? 1 : 0);
			LogHexDumpPreview("  bletest adv payload", adv_data, adv_len, 31);
		}

		{
			/* Scan rsp: carry name when it does not fit in ADV, then keep 30-50ms preferred range if space allows. */
			static const uint8_t k_bletest_conn_range[4] = { 0x18, 0x00, 0x28, 0x00 };
			uint8_t scan_rsp[31];
			uint8_t scan_rsp_len = 0;
			bool scan_rsp_has_name = false;
			if (!name_in_adv) {
				uint8_t scan_name_size = name_size;
				uint8_t name_type = 0x09;
				if (scan_name_size > 29) {
					scan_name_size = 29;
					name_type = 0x08;
				}
				scan_rsp_has_name = HudihidAppendAdField(scan_rsp, &scan_rsp_len, name_type,
								       (const uint8_t *)name, scan_name_size);
			}
			if (HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x12, k_bletest_conn_range,
						 sizeof(k_bletest_conn_range)) || scan_rsp_len > 0) {
				(void)bt_ble_set_scan_rsp_data(scan_rsp, scan_rsp_len);
				Log("  BLE-only scan_rsp set (%d bytes, name_in_scan_rsp=%d, conn interval 0x18..0x28)",
				    scan_rsp_len, scan_rsp_has_name ? 1 : 0);
				LogHexDumpPreview("  bletest scan_rsp payload", scan_rsp, scan_rsp_len, 31);
			}
		}

		// Step 12: Start BLE advertising
		Log("Step 12: Starting simple BLE advertising (BLE-only, Public Addr)...");
		bt_ble_adv_params_t adv_params = {
			.adv_interval_min = 160, // 100ms
			.adv_interval_max = 320, // 200ms
			.adv_type = 0,           // Connectable undirected
			.own_addr_type = 0,      // 0 = Public Address (CRITICAL for Dual Mode consistency)
			.channel_map = 0x07,     
			.adv_filter_policy = 0
		};
		bt_ble_adv_callbacks_t callbacks = { .on_adv_state_changed = OnBLEAdvStateChanged };
		status = bt_ble_start_advertising(&adv_params, &callbacks);
		if (status == BT_STATUS_SUCCESS) {
			Log("  Simple BLE advertising started (Flags=0x06, no HID)");
			// Re-apply same adv data so controller has exact simple BLE config
			(void)bt_ble_set_adv_data(adv_data, adv_len);
			
			bool is_adv = false;
			if (bt_ble_is_advertising(&is_adv) == BT_STATUS_SUCCESS && is_adv) {
				Log("  BLE advertising confirmed active");
			} else {
				Log("  WARNING: Advertising may not be active");
			}
			Log("");
			Log("=== Simple BLE Peripheral - Setup Complete ===");
			Log("Device name: %s (BLE-only, no Classic, no HID)", dev_name);
			Log("Device type: simple LE peripheral; pairing starts automatically after connect.");
			Log("Services:");
			Log("  - DIS (0x180A): Device Information Service");
			Log("  - Battery (0x180F): Battery Service (100%%)");
			Log("  - Custom (0xDD00): Open GATT service");
			Log("");
			Log("Ready to accept BLE connections and pair automatically!");
		} else {
			Log("  ERROR: Failed to start BLE advertising: %s", bt_get_error_string(status));
		}
	}

static void DoBleio(char *p)
	{
		int cap = GetInt(&p, -1);
		if (cap >= 0 && cap <= 4) {
			bt_io_cap_t io_cap = (bt_io_cap_t)cap;
			bt_api_property_t prop;
			prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS_BLE;
			prop.len = sizeof(bt_io_cap_t);
			prop.val = &io_cap;
			int status = bt_adapter_set_property(&prop);
			if (status == BT_STATUS_SUCCESS) {
				Log("BLE IO Capability set to %d", cap);
			} else {
				Log("Failed to set BLE IO Cap: %s", bt_get_error_string(status));
			}
		} else {
			Log("Usage: bleio <0-4> (0:Disp, 1:YesNo, 2:Kbd, 3:None, 4:KbdDisp)");
		}
	}

static void DoIo(char *p)
	{
		int cap = GetInt(&p, -1);
		if (cap >= 0 && cap <= 4) {
			bt_io_cap_t io_cap = (bt_io_cap_t)cap;
			bt_api_property_t prop;
			prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
			prop.len = sizeof(bt_io_cap_t);
			prop.val = &io_cap;
			int status = bt_adapter_set_property(&prop);
			if (status == BT_STATUS_SUCCESS) {
				Log("Classic IO Capability set to %d", cap);
				if (cap == BT_IO_CAP_NONE) {
					Log("  IO_CAP_NONE selected: pairing tends to use Just Works (recommended for headunit tests)");
				}
			} else {
				Log("Failed to set Classic IO Cap: %s", bt_get_error_string(status));
			}
		} else {
			Log("Usage: io <0-4> (0:Disp, 1:YesNo, 2:Kbd, 3:None, 4:KbdDisp)");
		}
	}

static void DoBlephy(char *p)
	{
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		int phy = GetInt(&p, 1);
		if (addr_str[0] != '\0' && phy >= 1 && phy <= 3) {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				int status = bt_ble_set_phy(&addr, (uint8_t)phy, (uint8_t)phy, 0);
				if (status == BT_STATUS_SUCCESS) {
					Log("Requested PHY %d for %s", phy, addr_str);
				} else {
					Log("Failed to set PHY: %s", bt_get_error_string(status));
				}
			} else {
				Log("Invalid address.");
			}
		} else {
			Log("Usage: blephy <addr> <1|2|3> (1:1M, 2:2M, 3:Coded)");
		}
	}

static void OnANCSNotification(const bt_ble_ancs_notification_t* notif)
	{
		Log("  [APP_ANCS] Event:%d, Cat:%d, Count:%d, UID:%u", 
		    notif->event_id, notif->category_id, notif->category_count, notif->notification_uid);
		Log("  (Use 'ancsaction %u <0|1>' to interact)", notif->notification_uid);
	}

static void DoAncstest(char *p)
	{
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint16_t n_h = (uint16_t)GetInt(&p, 0);
		uint16_t d_h = (uint16_t)GetInt(&p, 0);
		
		bt_ble_ancs_init();
		bt_ble_ancs_register_callback(OnANCSNotification);
		Log("ANCS initialized and callback registered.");

		if (addr_str[0] != '\0' && n_h != 0 && d_h != 0) {
			bt_addr_t addr;
			if (bt_addr_from_string(addr_str, &addr) == 0) {
				bt_ble_ancs_subscribe(&addr, n_h, d_h);
				Log("Active subscription requested for %s (h:0x%X, 0x%X)", addr_str, n_h, d_h);
			}
		} else {
			Log("Usage: ancstest <addr> <notif_src_handle> <data_src_handle>");
			Log("  (Discovery part should be done via gattdiscsvc first)");
		}
	}

static void DoDualprofilemode(char *p)
{
	char arg[16];
	GetString(&p, arg, sizeof(arg));
	if (arg[0] == '\0' || strcmp(arg, "show") == 0) {
		Log("dualprofilemode: %s", g_dualtest_use_auto_profile_restore ? "auto" : "manual");
		Log("  auto  : dualtest skips A2DP/HFP manual init, rely on enable auto-restore");
		Log("  manual: dualtest explicitly initializes A2DP/HFP");
		return;
	}
	if (strcmp(arg, "auto") == 0) {
		g_dualtest_use_auto_profile_restore = true;
		Log("dualprofilemode set to auto");
		return;
	}
	if (strcmp(arg, "manual") == 0) {
		g_dualtest_use_auto_profile_restore = false;
		Log("dualprofilemode set to manual");
		return;
	}
	Log("Usage: dualprofilemode [auto|manual|show]");
}

static void DoProfileAutorestore(char *p)
{
	char arg[16];
	GetString(&p, arg, sizeof(arg));

	if (arg[0] == '\0' || strcmp(arg, "show") == 0) {
		int v = btif_dm_get_profile_autorestore_default();
		Log("init_default.profile_autorestore=%d", v ? 1 : 0);
		Log("  0: disable enable-time auto profile restore");
		Log("  1: enable enable-time auto profile restore");
		Log("  (set once, then run init/enable; no osi_property_set required)");
		return;
	}

	if (!(strcmp(arg, "0") == 0 || strcmp(arg, "1") == 0)) {
		Log("Usage: profile_autorestore [0|1|show]");
		return;
	}

	btif_dm_set_profile_autorestore_default((arg[0] == '1') ? 1 : 0);
	Log("set init default profile_autorestore=%c", arg[0]);
	Log("Take effect on next init/enable cycle.");
}

static void DoDualtest(char *p)
	{
		char dev_name_buf[249];
		const char *dev_name = NULL;
		char classic_name[249];
		char ble_name[249];

		GetString(&p, dev_name_buf, sizeof(dev_name_buf));
		if (dev_name_buf[0] == '\0') {
			dev_name = "BT5";
		} else {
			dev_name = dev_name_buf;
		}

		snprintf(classic_name, sizeof(classic_name), "%s-EDR", dev_name);
		snprintf(ble_name, sizeof(ble_name), "%s-LE", dev_name);

		Log("=== Setting up Dual Mode with DIFFERENT names ===");
		Log("Classic Name: %s", classic_name);
		Log("BLE Name:     %s", ble_name);
	Log("Profile init mode: %s", g_dualtest_use_auto_profile_restore ? "auto-restore" : "manual-init");

		int status;

		// 1. ?????????
		if (!g_api_initialized) {
			// Auto-initialize if not done
			bt_adapter_callbacks_t adapter_callbacks = { .on_state_changed = OnAdapterStateChanged,
								     .on_property_changed = OnAdapterPropertyChanged };
			int init_status = bt_adapter_init(&adapter_callbacks);
			if (init_status != BT_STATUS_SUCCESS) {
				Log("ERROR: Failed to init adapter: %s", bt_get_error_string(init_status));
				Log("  Cannot enable Bluetooth without stack initialization");
				return;
			}
			// Initialize other callbacks
			bt_device_callbacks_t device_callbacks = { .on_device_found = OnDeviceFound,
								   .on_device_connected = OnDeviceConnected,
								   .on_device_disconnected = OnDeviceDisconnected,
								   .on_discovery_state_changed =
									   OnDiscoveryStateChanged };
			bt_device_register_callbacks(&device_callbacks);
			bt_avrcp_controller_init();
			bt_avrcp_callbacks_t avrcp_callbacks = { .on_connection_state_changed =
									 OnAVRCPConnectionStateChanged,
								 .on_play_state_changed = OnAVRCPPlayStateChanged,
								 .on_track_changed = OnAVRCPTrackChanged,
							 .on_play_position_changed = OnAVRCPPlayPositionChanged,
							 .on_lyrics_changed = OnAVRCPLyricsChanged,
								 .on_cover_art_psm = OnAVRCPCoverArtPSM,
								 .on_cover_art_image = OnAVRCPCoverArtImage };
			bt_avrcp_register_callbacks(&avrcp_callbacks);
			bt_pairing_callbacks_t pairing_callbacks = { .on_pairing_request = OnPairingRequest,
								     .on_pin_request = NULL,
								     .on_passkey_request = OnClassicPasskeyRequest,
								     .on_pairing_complete = OnPairingComplete };
			bt_classic_register_pairing_callbacks(&pairing_callbacks);
			bt_ble_pairing_callbacks_t ble_pairing_callbacks = { .on_pairing_request = OnBLEPairingRequest,
									     .on_passkey_request = OnBLEPasskeyRequest,
									     .on_pairing_complete =
										     OnBLEPairingComplete };
			bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);
			bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed =
										     OnGATTConnectionStateChanged };
			bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
			bt_ble_conn_callbacks_t conn_callbacks = { .on_conn_state_changed = OnBLEConnStateChanged,
								  .on_mtu_changed = OnBLEMTUChanged,
								  .on_phy_changed = NULL,
								  .on_conn_params_changed = OnBLEConnParamsChanged };
			bt_ble_register_conn_callbacks(&conn_callbacks);
			g_api_initialized = true;
			Log("  ?? Bluetooth adapter initialized");
		}

		// 2. Enable adapter
		if (!g_adapter_enabled) {
			Log("Step 2: Enabling Bluetooth adapter...");
			g_dualtest_suppress_enable_autoreconnect = true;
			status = bt_adapter_enable();
			if (status == BT_STATUS_SUCCESS) {
				int timeout_ms = 5000;
				while (!g_adapter_enabled && timeout_ms > 0) {
					usleep(200000);
					timeout_ms -= 200;
				}
				if (g_adapter_enabled) Log("  ?? Bluetooth adapter enabled");
			}
			g_dualtest_suppress_enable_autoreconnect = false;
		}

		// 3. Set device name (Classic Bluetooth name)
		Log("Step 3: Setting Classic device name to '%s'...", classic_name);
		bt_adapter_set_name(classic_name);

		// 3.5 Set IO Capability to NoInputNoOutput (Just Works) for better compatibility
		Log("Step 3.5: Setting IO Capability to NoInputNoOutput (Just Works)...");
		bt_io_cap_t io_cap = BT_IO_CAP_NONE;
		bt_api_property_t io_prop;
		io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
		io_prop.len = sizeof(bt_io_cap_t);
		io_prop.val = &io_cap;
		bt_adapter_set_property(&io_prop);

		// 4. Classic Bluetooth configuration (CoD + scan mode)
		Log("Step 4: Configuring Classic Bluetooth...");
		
		// CoD: 0x240404 (Audio/Video, Wearable Headset Device)
		uint32_t cod = 0x240404;
		if (bt_adapter_set_cod(cod) == BT_STATUS_SUCCESS) {
			Log("  ?? CoD set to 0x240404");
		}


		// 5. Add SDP service records (A2DP only)
		// NOTE: Do NOT manually add an HFP SDP record!
		// bt_hfp_client_init internally calls btif_hf_client_execute_service,
		// which auto-registers an HFP SDP record with the correct RFCOMM SCN.
		// Adding another HFP SDP with a different SCN causes the phone to connect
		// to the wrong RFCOMM channel, resulting in PORT_ParNegInd errors.
		Log("Step 5: Adding SDP record for A2DP (HFP SDP is auto-registered by bt_hfp_client_init)...");
		bt_sdp_service_record_t a2dp_rec;
		memset(&a2dp_rec, 0, sizeof(a2dp_rec));
		a2dp_rec.service_uuid = 0x110D; // A2DP Sink
		a2dp_rec.profile_uuid = 0x110D;
		snprintf(a2dp_rec.service_name, sizeof(a2dp_rec.service_name), "A2DP Sink");
		uint32_t a2dp_handle = 0;
		bt_classic_sdp_add_service(&a2dp_rec, &a2dp_handle);


		if (g_dualtest_use_auto_profile_restore) {
			Log("Step 6: Auto-restore mode, skip manual A2DP/HFP init");
		} else {
			// 6. Initialize A2DP Sink profile callbacks
			if (!g_a2dp_initialized) {
				Log("Step 6: Initializing A2DP Sink profile callbacks...");
				bt_a2dp_callbacks_t a2dp_callbacks = {
					.on_connection_state_changed = OnA2DPConnectionStateChanged,
					.on_audio_state_changed = OnA2DPAudioStateChanged,
					.on_audio_config_changed = OnA2DPAudioConfigChanged,
				};
				status = bt_a2dp_register_callbacks(&a2dp_callbacks);
				if (status == BT_STATUS_SUCCESS) {
					Log("  ?? A2DP Sink profile initialized");
					
					// Register audio data callbacks (s_audio_callbacks is defined in main.c)
					status = bt_a2dp_register_audio_callbacks(&s_audio_callbacks);
					if (status == BT_STATUS_SUCCESS) {
						Log("  ?? External audio callbacks registered");
						g_a2dp_initialized = true;
					} else {
						Log("  WARNING: Failed to register audio callbacks: %s", bt_get_error_string(status));
					}
				} else {
					Log("  ERROR: Failed to init A2DP Sink: %s", bt_get_error_string(status));
				}
			} else {
				Log("Step 6: A2DP Sink already initialized");
			}

			// Step 6.5: Initialize HFP Client Profile
			if (!g_hfp_initialized) {
				Log("Step 6.5: Initializing HFP Client profile...");

				// Register SCO audio callbacks (phone call audio)
				static bt_sco_audio_callbacks_t sco_audio_callbacks = {
					.sco_audio_init = ScoAudioInit,
					.sco_audio_feed = ScoAudioFeed,
					.sco_audio_record_data = ScoAudioRecordData,
					.sco_audio_close = ScoAudioClose,
				};
				int sco_status = bt_sco_register_audio_callbacks(&sco_audio_callbacks);
				if (sco_status == 0) {
					Log("  ?? SCO audio callbacks registered (call audio)");
				} else {
					Log("  WARNING: Failed to register SCO audio callbacks: %d", sco_status);
				}

				// Initialize HFP Client
				static bt_hfp_client_callbacks_t hf_client_callbacks = {
					.on_connection_state_changed = OnHfClientConnectionStateChanged,
					.on_audio_state_changed = OnHfClientAudioStateChanged,
					.on_vr_cmd_changed = OnHfClientVrCmdChanged,
					.on_network_state_changed = OnHfClientNetworkStateChanged,
					.on_network_roaming_changed = OnHfClientNetworkRoamingChanged,
					.on_network_signal_changed = OnHfClientNetworkSignalChanged,
					.on_battery_level_changed = OnHfClientBatteryLevelChanged,
					.on_current_operator_changed = OnHfClientCurrentOperatorChanged,
					.on_call_changed = OnHfClientCallChanged,
					.on_callsetup_changed = OnHfClientCallsetupChanged,
					.on_callheld_changed = OnHfClientCallheldChanged,
					.on_resp_and_hold_changed = OnHfClientRespAndHoldChanged,
					.on_clip_changed = OnHfClientClipChanged,
					.on_call_waiting_changed = OnHfClientCallWaitingChanged,
					.on_current_calls_changed = OnHfClientCurrentCallsChanged,
					.on_volume_changed = OnHfClientVolumeChanged,
					.on_cmd_complete_changed = OnHfClientCmdCompleteChanged,
					.on_subscriber_info_changed = OnHfClientSubscriberInfoChanged,
					.on_in_band_ring_tone_changed = OnHfClientInBandRingToneChanged,
					.on_last_voice_tag_number_changed = OnHfClientLastVoiceTagNumberChanged,
					.on_ring_indication_changed = OnHfClientRingIndicationChanged,
				};
				int hf_status = bt_hfp_client_init(&hf_client_callbacks);
				if (hf_status == BT_STATUS_SUCCESS) {
					Log("  ?? HFP Client profile initialized");
					g_hfp_initialized = true;
				} else {
					Log("  ERROR: Failed to init HFP Client: %s", bt_get_error_string(hf_status));
				}
			} else {
				Log("Step 6.5: HFP Client already initialized");
			}
		}

		// Enable Classic BT connectable & discoverable scan mode
		bt_test_set_discoverable(BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE);
		Log("  ?? Classic scan mode: Connectable & Discoverable");

		// 7. BLE configuration: prepare GATT database
		Log("Step 7: Preparing GATT database...");
		usleep(1000000); // wait 1s for the stack to be ready for service-add requests

		// 7.1 Skip legacy DIS Model Number (0x180A/0x2A24) for phone HID compatibility test
		g_dis_service_added = false;
		g_dis_service_handle = 0;
		g_dis_model_handle = 0;
		Log("  Skip legacy DIS Model Number (0x180A/0x2A24)");


		// 7.2 Add HID mouse service (for BLE HID reverse control while A2DP is active)
		Log("Step 7.2: Adding HID Service (0x1812)...");
		AddHIDMouseService();

		// 7.3 Add custom GATT service (simulates a headset companion app)
		if (!g_gatt_phone_service_added) {
			bt_gatt_char_def_t chars[2] = {
				{ 0xDD11, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_NOTIFY, BT_GATT_PERM_READ, 20, 0, 0, 0 }, // Status/EQ
				{ 0xDD12, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_WRITE, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE, 20, 0, 0, 0 } // Control
			};
			bt_gatt_service_def_t service = { .uuid = 0xDD10, .is_primary = true, .chars = chars, .char_count = 2 };
			uint16_t svc_handle;
			uint16_t char_handles[2];
			
			status = bt_ble_gatt_add_service(&service, &svc_handle, char_handles);
			if (status == BT_STATUS_SUCCESS) {
				g_gatt_phone_service_added = true;
				g_gatt_service_handle = svc_handle;
				Log("    Char 0xDD11 handle=0x%04x", char_handles[0]);
				Log("    Char 0xDD12 handle=0x%04x", char_handles[1]);
				Log("    Service UUID: 0xDD10");
				Log("    Registering read/write callbacks...");
				Log("    Use 'gattreadcb 0x%04x' or 'gattwritecb 0x%04x' to register callbacks", char_handles[0],
					char_handles[0]);
				for (int i = 0; i < 2; i++) {
					bt_ble_gatt_register_read_callback(char_handles[i], OnGATTCharRead);
					bt_ble_gatt_register_write_callback(char_handles[i], OnGATTCharWrite);
				}
				Log("  ?? Custom GATT service (0xDD10) added");
			} else {
				Log("  WARNING: Failed to add GATT service (status=%d, %s)",
				    status, bt_get_error_string(status));
			}
		} else {
			Log("  Custom GATT service (0xDD10) was already marked as added, skip re-add");
		}

		// 8. Set BLE advertising data (Flags=0x1A, General Discoverable + Simultaneous BR/EDR)
		Log("Step 8: Starting BLE advertising (Flags=0x1A for Dual Mode)...");
		{
			bool adv_running = false;
			if (bt_ble_is_advertising(&adv_running) == BT_STATUS_SUCCESS && adv_running) {
				Log("  BLE advertising already active, stopping first for clean reconfigure...");
				bt_ble_stop_advertising();
				/* Wait advertising state settle-down to avoid 'Bluetooth busy'. */
				for (int i = 0; i < 20; i++) {
					usleep(100000); /* 100ms, total 2s */
					adv_running = false;
					if (bt_ble_is_advertising(&adv_running) == BT_STATUS_SUCCESS && !adv_running) {
						Log("  BLE advertising is now idle");
						break;
					}
				}
			}
		}
		uint8_t adv_data[31];
		uint8_t adv_len = 0;
		
		// Flags: 0x1A (0x02: General Discoverable | 0x08: Simu Controller | 0x10: Simu Host)
		// NOTE: bit2 (0x04) must be 0 to support Classic BT simultaneously
		adv_data[adv_len++] = 0x02;
		adv_data[adv_len++] = 0x01;
		adv_data[adv_len++] = 0x1A;
		
		// Complete Local Name (BLE-specific name)
		uint8_t b_name_len = (uint8_t)strlen(ble_name);
		if (adv_len + 2 + b_name_len <= 31) {
			adv_data[adv_len++] = b_name_len + 1;
			adv_data[adv_len++] = 0x09;
			memcpy(&adv_data[adv_len], ble_name, b_name_len);
			adv_len += b_name_len;
		}
		
		bt_ble_set_adv_flags_dual_mode(true);
		bt_ble_set_adv_data(adv_data, adv_len);

		bt_ble_adv_params_t adv_params = {
			.adv_interval_min = 160, // 100ms
			.adv_interval_max = 320, // 200ms
			.adv_type = 0,           // Connectable undirected
			.own_addr_type = 0,      // Public Addr
			.channel_map = 0x07,
			.adv_filter_policy = 0
		};
		bt_ble_adv_callbacks_t adv_callbacks = { .on_adv_state_changed = OnBLEAdvStateChanged };
		status = bt_ble_start_advertising(&adv_params, &adv_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("  First start advertising failed: %s", bt_get_error_string(status));
			Log("  Retry once after stop-and-wait...");
			bt_ble_stop_advertising();
			usleep(300000); /* 300ms */
			status = bt_ble_start_advertising(&adv_params, &adv_callbacks);
		}

		Log("");
		if (status == BT_STATUS_SUCCESS) {
			Log("=== DUAL MODE TEST READY ===");
			Log("Classic: CoD 0x240404, A2DP Sink Active, HFP Client %s",
			    g_hfp_initialized ? "Active" : "NOT initialized (check logs)");
			if (g_gatt_phone_service_added) {
				Log("BLE: GATT 0xDD10 Active, Flags 0x06 (BR/EDR Supported)");
			} else {
				Log("BLE: No custom GATT service (0xDD10) active (add_service failed earlier)");
			}
			Log("Device is now discoverable in both BR/EDR and LE scans.");

		} else {
			Log("  ERROR: Failed to start BLE advertising: %s", bt_get_error_string(status));
		}
		Log("--------------------------------------");
	}

static void DoGattadd(char *p)
	{
		(void)p;
		// Test GATT service addition (encrypted permissions - app_api matches stack, no MITM required)
		bt_gatt_char_def_t chars[3] = {
			{ 0xDD01, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_NOTIFY,
			  BT_GATT_PERM_READ | BT_GATT_PERM_READ_ENCRYPTED, 20, 0, 0, 0 },
			{ 0xDD02, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_WRITE,
			  BT_GATT_PERM_READ | BT_GATT_PERM_WRITE | BT_GATT_PERM_READ_ENCRYPTED | BT_GATT_PERM_WRITE_ENCRYPTED, 20, 0, 0, 0 },
			{ 0xDD03, BT_GATT_CHAR_PROP_READ | BT_GATT_CHAR_PROP_WRITE | BT_GATT_CHAR_PROP_NOTIFY,
			  BT_GATT_PERM_READ | BT_GATT_PERM_WRITE | BT_GATT_PERM_READ_ENCRYPTED | BT_GATT_PERM_WRITE_ENCRYPTED, 20, 0, 0, 0 }
		};
		bt_gatt_service_def_t service = { .uuid = 0xDD00, .is_primary = true, .chars = chars, .char_count = 3 };
		uint16_t service_handle;
		uint16_t char_handles[3];
		int status = bt_ble_gatt_add_service(&service, &service_handle, char_handles);
		if (status == BT_STATUS_SUCCESS) {
			g_gatt_service_added = true;
			g_gatt_service_handle = service_handle;
			Log("GATT service added and STARTED, handle=0x%04x", service_handle);
			Log("  ?? Service is now active and ready for connections");
			Log("  Note: Characteristics require encryption - phone must pair to access them");
			Log("  Service UUID: 0xDD00");
			Log("  Characteristic 0xDD01: READ, NOTIFY, handle=0x%04x", char_handles[0]);
			Log("  Characteristic 0xDD02: READ, WRITE, handle=0x%04x", char_handles[1]);
			Log("  Characteristic 0xDD03: READ, WRITE, NOTIFY, handle=0x%04x", char_handles[2]);
			Log("  Registering read/write callbacks...");
			Log("  Use 'gattreadcb 0x%04x' or 'gattwritecb 0x%04x' to register callbacks", char_handles[0],
			    char_handles[0]);
		} else {
			Log("Failed to add GATT service: %s", bt_get_error_string(status));
		}
}

static void DoGattreadcb(char *p)
	{
		(void)p;
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		if (char_handle == 0) {
			Log("Usage: gattreadcb <handle>");
			Log("  Example: gattreadcb 0x0003 (use handle from gattadd output)");
		} else {
			int status = bt_ble_gatt_register_read_callback(char_handle, OnGATTCharRead);
			if (status == BT_STATUS_SUCCESS) {
				Log("Read callback registered for characteristic handle 0x%04x", char_handle);
				Log("  When phone reads this characteristic, OnGATTCharRead will be called");
			} else {
				Log("Failed to register read callback: %s", bt_get_error_string(status));
			}
		}
}

static void DoGattwritecb(char *p)
	{
		(void)p;
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		if (char_handle == 0) {
			Log("Usage: gattwritecb <handle>");
			Log("  Example: gattwritecb 0x0005 (use handle from gattadd output)");
		} else {
			int status = bt_ble_gatt_register_write_callback(char_handle, OnGATTCharWrite);
			if (status == BT_STATUS_SUCCESS) {
				Log("Write callback registered for characteristic handle 0x%04x", char_handle);
				Log("  When phone writes to this characteristic, OnGATTCharWrite will be called");
			} else {
				Log("Failed to register write callback: %s", bt_get_error_string(status));
			}
		}
}

static void DoGattnotify(char *p)
	{
		(void)p;
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		uint8_t data[256];
		int len = ParseHexString(&p, data, sizeof(data));
		if (char_handle == 0) {
			Log("Usage: gattnotify <handle> <hexdata>");
			Log("  Example: gattnotify 0x0003 0102FF (notify all connected; addr optional later)");
		} else if (len < 0) {
			Log("Invalid hex data");
		} else {
			LogHexDumpPreview("GATT notify payload", data, (size_t)len, 32);
			int status = bt_ble_gatt_notify(char_handle, data, (uint16_t)len, NULL);
			if (status == BT_STATUS_SUCCESS) {
				Log("GATT notify sent, handle=0x%04x len=%d", char_handle, len);
			} else {
				Log("Failed to send GATT notify: %s", bt_get_error_string(status));
			}
		}
}

static void DoGattindicate(char *p)
	{
		(void)p;
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		uint8_t data[256];
		int len = ParseHexString(&p, data, sizeof(data));
		if (char_handle == 0) {
			Log("Usage: gattindicate <handle> <hexdata>");
			Log("  Example: gattindicate 0x0003 0102FF");
		} else if (len < 0) {
			Log("Invalid hex data");
		} else {
			int status = bt_ble_gatt_indicate(char_handle, data, (uint16_t)len, NULL);
			if (status == BT_STATUS_SUCCESS) {
				Log("GATT indicate sent, handle=0x%04x len=%d", char_handle, len);
			} else {
				Log("Failed to send GATT indicate: %s", bt_get_error_string(status));
			}
		}
}

static void DoGattdiscsvc(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			Log("Usage: gattdiscsvc <addr> (BLE GATT client: discover services)");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
			return;
		}
		bt_gatt_service_info_t services[16];
		uint8_t count = 16;
		int status = bt_ble_gatt_discover_services(&addr, services, &count);
		if (status == BT_STATUS_SUCCESS) {
			Log("GATT services on %s: %u", addr_str, (unsigned)count);
			for (uint8_t i = 0; i < count; i++) {
				Log("  [%u] uuid=0x%04X start=0x%04X end=0x%04X",
				    (unsigned)i, (unsigned)services[i].uuid,
				    (unsigned)services[i].start_handle, (unsigned)services[i].end_handle);
			}
		} else {
			Log("Failed to discover GATT services: %s", bt_get_error_string(status));
		}
}

static void DoGattdiscchar(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint16_t svc_handle = (uint16_t)GetInt(&p, 0);
		if (addr_str[0] == '\0' || svc_handle == 0) {
			Log("Usage: gattdiscchar <addr> <service_handle> (e.g. from gattdiscsvc start_handle)");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address.");
			return;
		}
		bt_gatt_char_info_t chars[24];
		uint8_t count = 24;
		int status = bt_ble_gatt_discover_characteristics(&addr, svc_handle, chars, &count);
		if (status == BT_STATUS_SUCCESS) {
			Log("GATT characteristics on %s svc=0x%04X: %u", addr_str, (unsigned)svc_handle, (unsigned)count);
			for (uint8_t i = 0; i < count; i++) {
				Log("  [%u] uuid=0x%04X handle=0x%04X value_handle=0x%04X props=0x%02X",
				    (unsigned)i, (unsigned)chars[i].uuid, (unsigned)chars[i].handle,
				    (unsigned)chars[i].value_handle, (unsigned)chars[i].properties);
			}
		} else {
			Log("Failed to discover characteristics: %s", bt_get_error_string(status));
		}
}

static void DoGattread(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		if (addr_str[0] == '\0' || char_handle == 0) {
			Log("Usage: gattread <addr> <char_handle>");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address.");
			return;
		}
		uint8_t data[256];
		uint16_t length = sizeof(data);
		int status = bt_ble_gatt_read_characteristic(&addr, char_handle, data, &length);
		if (status == BT_STATUS_SUCCESS) {
			Log("GATT read %s handle=0x%04X: len=%u", addr_str, (unsigned)char_handle, (unsigned)length);
			for (uint16_t i = 0; i < length && i < 64; i++)
				printf("%02X ", data[i]);
			if (length > 64)
				printf("...");
			printf("\n");
		} else {
			Log("Failed to read characteristic: %s", bt_get_error_string(status));
		}
}

static void DoGattwrite(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		uint8_t data[256];
		int len = ParseHexString(&p, data, sizeof(data));
		uint32_t with_rsp = GetInt(&p, 1);
		if (addr_str[0] == '\0' || char_handle == 0) {
			Log("Usage: gattwrite <addr> <char_handle> <hexdata> [0|1] (1=with response, default)");
			return;
		}
		if (len < 0) {
			Log("Invalid hex data");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address.");
			return;
		}
		int status = bt_ble_gatt_write_characteristic(&addr, char_handle, data, (uint16_t)len, with_rsp != 0);
		if (status == BT_STATUS_SUCCESS) {
			Log("GATT write %s handle=0x%04X len=%d with_response=%u", addr_str, (unsigned)char_handle, len, (unsigned)(with_rsp != 0));
		} else {
			Log("Failed to write characteristic: %s", bt_get_error_string(status));
		}
}

static void DoGattsubscribe(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint16_t char_handle = (uint16_t)GetInt(&p, 0);
		if (addr_str[0] == '\0' || char_handle == 0) {
			Log("Usage: gattsubscribe <addr> <char_handle> (subscribe to notifications)");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address.");
			return;
		}
		int status = bt_ble_gatt_subscribe_notification(&addr, char_handle, OnGATTNotifyTest);
		if (status == BT_STATUS_SUCCESS) {
			Log("Subscribed to notifications from %s handle=0x%04X (callback OnGATTNotifyTest)", addr_str, (unsigned)char_handle);
		} else {
			Log("Failed to subscribe: %s", bt_get_error_string(status));
		}
}

static void DoGattmtu(char *p)
	{
		(void)p;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		uint32_t mtu_val = GetInt(&p, 256);
		if (addr_str[0] == '\0') {
			Log("Usage: gattmtu <addr> [mtu] (default 256)");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid address.");
			return;
		}
		if (mtu_val < 23 || mtu_val > 512) {
			Log("MTU must be 23-512");
			return;
		}
		int status = bt_ble_gatt_request_mtu(&addr, (uint16_t)(mtu_val & 0xFFFF));
		if (status == BT_STATUS_SUCCESS) {
			Log("MTU exchange requested for %s: mtu=%lu", addr_str, (unsigned long)mtu_val);
		} else if (status == BT_STATUS_NOT_READY) {
			/* GATT client not initialized (we are GATT server, phone connected to us).
			 * Show current MTU from connection list if available. */
			bt_ble_conn_status_t info;
			if (bt_ble_get_connection_info(&addr, &info) == BT_STATUS_SUCCESS) {
				Log("Current MTU for %s: %u (we are GATT server; MTU is negotiated by the client)", addr_str, (unsigned)info.mtu);
				Log("  To request a larger MTU, use gattmtu when we connect as GATT client (bleconnect).");
			} else {
				Log("Failed to request MTU: %s", bt_get_error_string(status));
			}
		} else {
			Log("Failed to request MTU: %s", bt_get_error_string(status));
		}
}

static const uint8_t g_hudi_hid_desc_keyboard[] = {
	0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,
	0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01,
	0x75, 0x08, 0x81, 0x03, 0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01,
	0x29, 0x05, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x03, 0x95, 0x06,
	0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65,
	0x81, 0x00, 0xC0
};

static const uint8_t g_hudi_hid_desc_mouse[] = {
	0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
	0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
	0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
	0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
	0x81, 0x06, 0xC0, 0xC0
};

static const uint8_t g_hudi_hid_desc_kbd_mouse[] = {
	0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0xE0,
	0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
	0x95, 0x01, 0x75, 0x08, 0x81, 0x03, 0x95, 0x05, 0x75, 0x01, 0x05, 0x08,
	0x19, 0x01, 0x29, 0x05, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x03,
	0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x19, 0x00, 0x29, 0x65,
	0x81, 0x00, 0xC0, 0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02, 0x09,
	0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25,
	0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81,
	0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25,
	0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06, 0xC0, 0xC0
};

static int ParseHudiHidDiscType(const char *s)
{
	if (!s || s[0] == '\0') return 3;
	if (strcmp(s, "mouse") == 0 || strcmp(s, "1") == 0) return 1;
	if (strcmp(s, "keyboard") == 0 || strcmp(s, "2") == 0) return 2;
	if (strcmp(s, "kbd_mouse") == 0 || strcmp(s, "combo") == 0 || strcmp(s, "3") == 0) return 3;
	if (strcmp(s, "tp_mouse") == 0 || strcmp(s, "4") == 0) return 4;
	if (strcmp(s, "tp_normal") == 0 || strcmp(s, "5") == 0) return 5;
	if (strcmp(s, "func_key") == 0 || strcmp(s, "6") == 0) return 6;
	if (strcmp(s, "tp_group") == 0 || strcmp(s, "7") == 0) return 7;
	if (strcmp(s, "tp_multi") == 0 || strcmp(s, "8") == 0) return 8;
	return -1;
}

static bool HudiHidFindConnectedPeer(bt_addr_t *out_addr)
{
	bt_ble_conn_status_t list[8];
	uint8_t count = (uint8_t)(sizeof(list) / sizeof(list[0]));
	int st;

	if (!out_addr) return false;

	if (g_hudi_hid_peer_valid) {
		bt_ble_conn_status_t info;
		st = bt_ble_get_connection_info(&g_hudi_hid_peer_addr, &info);
		if (st == BT_STATUS_SUCCESS && info.state == BT_BLE_CONN_STATE_CONNECTED) {
			*out_addr = g_hudi_hid_peer_addr;
			return true;
		}
	}

	st = bt_ble_get_all_connections(list, &count);
	if (st != BT_STATUS_SUCCESS || count == 0) return false;

	for (uint8_t i = 0; i < count; ++i) {
		if (list[i].state != BT_BLE_CONN_STATE_CONNECTED) continue;
		*out_addr = list[i].peer_addr;
		g_hudi_hid_peer_addr = *out_addr;
		g_hudi_hid_peer_valid = true;
		return true;
	}
	return false;
}

static void HudiHidUpdateStatus(void)
{
	bt_addr_t peer;
	if (HudiHidFindConnectedPeer(&peer)) {
		g_hudi_hid_status = 1;
	} else {
		g_hudi_hid_status = 0;
		g_hudi_hid_peer_valid = false;
	}
}

static int HudiHidApplyDescriptor(int disc_type)
{
	const uint8_t *desc = NULL;
	uint16_t len = 0;

	switch (disc_type) {
	case 1:
	case 4:
	case 5:
	case 7:
	case 8:
		desc = g_hudi_hid_desc_mouse;
		len = (uint16_t)sizeof(g_hudi_hid_desc_mouse);
		break;
	case 2:
	case 6:
		desc = g_hudi_hid_desc_keyboard;
		len = (uint16_t)sizeof(g_hudi_hid_desc_keyboard);
		break;
	case 3:
	default:
		desc = g_hudi_hid_desc_kbd_mouse;
		len = (uint16_t)sizeof(g_hudi_hid_desc_kbd_mouse);
		break;
	}

	return bt_ble_hid_set_report_descriptor(desc, len);
}

static uint8_t HudiHidSubclassFromDiscType(int disc_type)
{
	switch (disc_type) {
	case 1:
	case 4:
	case 5:
	case 7:
	case 8:
		return 0x02; /* BLE HOGP pointing device */
	case 2:
	case 6:
		return 0x01; /* BLE HOGP keyboard */
	case 3:
	default:
		return 0x03; /* BLE HOGP combo */
	}
}

static uint8_t HudiHidInputReportIdFromDiscType(int disc_type)
{
	switch (disc_type) {
	case 3:
		return 0x01; /* kbd_mouse map: keyboard input report */
	case 1:
	case 2:
	case 4:
	case 5:
	case 6:
	case 7:
	case 8:
		return 0x00; /* single-report maps have no Report ID */
	default:
		return 0xff; /* fallback: derive from Report Map */
	}
}

static void OnHudiHidHostReport(const bt_addr_t *addr, const uint8_t *report, uint16_t len,
				uint8_t protocol_mode, uint8_t sub_class)
{
	char addr_str[BT_ADDR_STR_LEN];
	if (addr) {
		bt_addr_to_string(addr, addr_str);
		g_hudi_hid_peer_addr = *addr;
		g_hudi_hid_peer_valid = true;
	} else {
		snprintf(addr_str, sizeof(addr_str), "??:??:??:??:??:??");
	}
	g_hudi_hid_status = 1;
	Log("HUDI HID host report: %s len=%u mode=%u sub=%u%s", addr_str, (unsigned)len,
	    (unsigned)protocol_mode, (unsigned)sub_class, report ? "" : " report=NULL");
	if (report && len > 0)
		LogHexDumpPreview("  host report", report, len, 32);
}

static void OnHudiHidOutputReport(const uint8_t *report, uint16_t length)
{
	#if 0
	LogHudihidDbg("HUDI HID output report len=%u", (unsigned)length);
	if (report && length > 0)
		LogHexDumpPreview("  output report", report, length, 32);
	#endif
	HudiHidUpdateStatus();
}

static int HudihidEnsureBleReadyForGatt(void)
{
	int status;

	if (!g_api_initialized) {
		Log("hudihid: API not initialized (restart bt_api_test)");
		return BT_STATUS_NOT_READY;
	}
	if (!g_adapter_enabled) {
		Log("hudihid: enabling Bluetooth adapter...");
		status = bt_adapter_enable();
		if (status != BT_STATUS_SUCCESS) {
			Log("hudihid: bt_adapter_enable failed: %s", bt_get_error_string(status));
			return status;
		}
		int timeout_ms = 8000;
		const int interval_ms = 100;
		while (!g_adapter_enabled && timeout_ms > 0) {
			usleep(interval_ms * 1000);
			timeout_ms -= interval_ms;
		}
		if (!g_adapter_enabled) {
			Log("hudihid: timeout waiting for adapter ON (try: enable)");
			return BT_STATUS_NOT_READY;
		}
		Log("hudihid: adapter ON");
	}

	bt_ble_pairing_callbacks_t ble_pairing_callbacks = { .on_pairing_request = OnBLEPairingRequest,
							     .on_passkey_request = OnBLEPasskeyRequest,
							     .on_pairing_complete = OnBLEPairingComplete };
	(void)bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);

	bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed =
								      OnGATTConnectionStateChanged };
	status = bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
	if (status != BT_STATUS_SUCCESS) {
		Log("hudihid: WARN GATT server callbacks: %s", bt_get_error_string(status));
	}

	bt_ble_conn_callbacks_t conn_callbacks = { .on_conn_state_changed = OnBLEConnStateChanged,
						   .on_mtu_changed = OnBLEMTUChanged,
						   .on_phy_changed = NULL,
						   .on_conn_params_changed = OnBLEConnParamsChanged };
	(void)bt_ble_register_conn_callbacks(&conn_callbacks);

	status = bt_ble_gatt_register_server_app();
	if (status != BT_STATUS_SUCCESS) {
		Log("hudihid: bt_ble_gatt_register_server_app failed: %s", bt_get_error_string(status));
		return status;
	}

	{
		bt_io_cap_t ble_io = BT_IO_CAP_NONE;
		bt_api_property_t prop = { .type = BT_API_PROPERTY_LOCAL_IO_CAPS_BLE,
					   .len = sizeof(bt_io_cap_t),
					   .val = &ble_io };
		(void)bt_adapter_set_property(&prop);
	}

	return BT_STATUS_SUCCESS;
}

static uint16_t HudihidAppearanceFromDiscType(int disc_type)
{
	switch (disc_type) {
	case 1:
	case 4:
	case 5:
	case 7:
	case 8:
		return 0x03C2; /* Mouse */
	case 2:
	case 6:
		return 0x03C1; /* Keyboard */
	default:
		return 0x03C1; /* kbd_mouse: prefer keyboard for phone text input */
	}
}

static uint32_t HudihidCodFromDiscType(int disc_type)
{
	switch (disc_type) {
	case 1:
	case 4:
	case 5:
	case 7:
	case 8:
		return 0x000580; /* Peripheral, pointing device */
	case 2:
	case 6:
		return 0x000540; /* Peripheral, keyboard */
	default:
		return 0x0005C0; /* Peripheral, keyboard + pointing device */
	}
}

static bool HudihidDiscTypeIsKeyboardLike(int disc_type)
{
	switch (disc_type) {
	case 2:
	case 3:
	case 6:
		return true;
	default:
		return false;
	}
}

static bool HudihidAppendAdField(uint8_t *buf, uint8_t *buf_len, uint8_t type,
				    const uint8_t *data, uint8_t data_len)
{
	if (!buf || !buf_len)
		return false;
	if ((uint16_t)(*buf_len) + 2U + data_len > 31U)
		return false;
	buf[(*buf_len)++] = (uint8_t)(1U + data_len);
	buf[(*buf_len)++] = type;
	if (data_len > 0 && data)
		memcpy(&buf[*buf_len], data, data_len);
	*buf_len = (uint8_t)(*buf_len + data_len);
	return true;
}

static int HudihidStartBleAdvertisingForHid(int disc_type)
{
	int status;
	uint8_t adv_data[31];
	uint8_t adv_len = 0;
	uint8_t scan_rsp[31];
	uint8_t scan_rsp_len = 0;
	char name_buf[32];
	char short_name[16];
	const char *adv_name;
	size_t name_len;
	size_t short_name_len = 0;
	bool complete_name_in_adv = false;
	bool keyboard_like;
	uint8_t uuid16_list[4];
	uint8_t uuid16_len = 0;
	uint8_t app_field[2];
	static const uint8_t k_tx_power_0dbm[1] = { 0x00 };
	/* AD 0x12: prefer 30-50ms; AIC often rejects 7.5ms post-connect param updates. */
	static const uint8_t k_slave_conn_range_compat[4] = { 0x09, 0x00, 0x09, 0x00 };
	bt_scan_mode_t scan_mode = BT_SCAN_MODE_NONE;
	bool keep_classic;
	bool dual_adv_flags;
	bool restore_classic_after_hid;

	bt_ble_stop_advertising();
	if (bt_adapter_get_scan_mode(&scan_mode) != BT_STATUS_SUCCESS)
		scan_mode = BT_SCAN_MODE_NONE;
	keep_classic = g_hudihid_keep_classic_on;
	dual_adv_flags = keep_classic && g_hudihid_dual_adv_flags;
	restore_classic_after_hid = keep_classic && !dual_adv_flags;
	bt_ble_set_adv_flags_dual_mode(dual_adv_flags);
	if (restore_classic_after_hid) {
		g_hudihid_saved_classic_scan_mode = scan_mode;
		g_hudihid_restore_classic_scan_after_hid = true;
		Log("hudihid: Classic scan temporarily hidden for BLE HID pairing (saved=%s)",
		    BtScanModeName(scan_mode));
		bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
		bt_test_set_discoverable(0);
		usleep(300000);
	} else {
		g_hudihid_restore_classic_scan_after_hid = false;
		g_hudihid_saved_classic_scan_mode = BT_SCAN_MODE_NONE;
		if (keep_classic && dual_adv_flags) {
			if (scan_mode == BT_SCAN_MODE_NONE)
				scan_mode = BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE;
			(void)bt_adapter_set_scan_mode(scan_mode);
			(void)bt_test_set_discoverable((int)scan_mode);
			Log("hudihid: dual-mode coexist keeps Classic scan active: %s",
			    BtScanModeName(scan_mode));
		} else {
			bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
			bt_test_set_discoverable(0);
			usleep(300000);
		}
	}
	bt_adapter_set_appearance(HudihidAppearanceFromDiscType(disc_type));
	if (!keep_classic)
		(void)bt_adapter_set_cod(HudihidCodFromDiscType(disc_type));
	usleep(100000);
	keyboard_like = HudihidDiscTypeIsKeyboardLike(disc_type);

	{
		uint16_t app = HudihidAppearanceFromDiscType(disc_type);
		uuid16_list[uuid16_len++] = 0x12;
		uuid16_list[uuid16_len++] = 0x18;
		app_field[0] = (uint8_t)(app & 0xff);
		app_field[1] = (uint8_t)((app >> 8) & 0xff);
	}

	{
		const uint8_t flags = dual_adv_flags ? 0x1A : 0x06;
		if (!HudihidAppendAdField(adv_data, &adv_len, 0x01, &flags, 1))
			return BT_STATUS_NOMEM;
	}
	if (!HudihidAppendAdField(adv_data, &adv_len, 0x03, uuid16_list, uuid16_len))
		return BT_STATUS_NOMEM;
	if (!HudihidAppendAdField(adv_data, &adv_len, 0x19, app_field, sizeof(app_field)))
		return BT_STATUS_NOMEM;

	name_buf[0] = '\0';
	if (g_hudi_hid_name[0] != '\0') {
		adv_name = g_hudi_hid_name;
	} else {
		if (bt_adapter_get_name(name_buf, sizeof(name_buf)) != BT_STATUS_SUCCESS)
			name_buf[0] = '\0';
		adv_name = (name_buf[0] != '\0') ? name_buf : "HBT-HID";
	}
	name_len = strlen(adv_name);
	if (name_len > 20)
		name_len = 20;
	short_name[0] = '\0';
	if (name_len > 0 && adv_len + 2U + name_len <= 31U) {
		if (HudihidAppendAdField(adv_data, &adv_len, 0x09,
				       (const uint8_t *)adv_name, (uint8_t)name_len))
			complete_name_in_adv = true;
	} else if (name_len > 0) {
		size_t i;
		size_t cap = sizeof(short_name) - 1;
		size_t copy_len = name_len < cap ? name_len : cap;
		memcpy(short_name, adv_name, copy_len);
		short_name[copy_len] = '\0';
		for (i = 0; short_name[i] != '\0'; ++i) {
			if (short_name[i] == '-') {
				short_name[i] = '\0';
				break;
			}
		}
		if (strstr(adv_name, "-BLE") != NULL) {
			size_t base_len = strlen(short_name);
			const char *suffix = "-B";
			size_t suffix_len = strlen(suffix);
			if (base_len + suffix_len > cap)
				base_len = cap - suffix_len;
			memcpy(short_name + base_len, suffix, suffix_len + 1);
		}
		short_name_len = strlen(short_name);
		if (short_name_len > 0 && adv_len + 2U + short_name_len <= 31U) {
			(void)HudihidAppendAdField(adv_data, &adv_len, 0x08,
						  (const uint8_t *)short_name,
						  (uint8_t)short_name_len);
		}
	}
	if (complete_name_in_adv) {
		(void)HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x03,
					  uuid16_list, uuid16_len);
		(void)HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x12,
					  k_slave_conn_range_compat,
					  sizeof(k_slave_conn_range_compat));
		(void)HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x0A,
					  k_tx_power_0dbm,
					  sizeof(k_tx_power_0dbm));
	} else if (name_len > 0) {
		(void)HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x09,
					  (const uint8_t *)adv_name, (uint8_t)name_len);
		(void)HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x12,
					  k_slave_conn_range_compat,
					  sizeof(k_slave_conn_range_compat));
		(void)HudihidAppendAdField(scan_rsp, &scan_rsp_len, 0x0A,
					  k_tx_power_0dbm,
					  sizeof(k_tx_power_0dbm));
	}

	status = bt_ble_set_adv_data(adv_data, adv_len);
	if (status != BT_STATUS_SUCCESS) {
		Log("hudihid adv: set_adv_data failed: %s", bt_get_error_string(status));
		return status;
	}
	LogHexDumpPreview("hudihid adv payload", adv_data, adv_len, 31);
	status = bt_ble_set_scan_rsp_data(scan_rsp, scan_rsp_len);
	if (status != BT_STATUS_SUCCESS) {
		Log("hudihid adv: set_scan_rsp_data failed: %s", bt_get_error_string(status));
		return status;
	}
	Log("hudihid adv profile: disc_type=%d keyboard_like=%d cod=0x%06X appearance=0x%04X uuids=%s%s name_target=%s scan_rsp_ppc=30-50ms tx_power=0dBm",
	    disc_type,
	    keyboard_like ? 1 : 0,
	    HudihidCodFromDiscType(disc_type) & 0xFFFFFFU,
	    HudihidAppearanceFromDiscType(disc_type),
	    "1812",
	    dual_adv_flags ? " flags=dual(0x1A)" : " flags=ble-only(0x06)",
	    complete_name_in_adv ? "adv" : "scan_rsp");
	LogHexDumpPreview("hudihid scan_rsp payload", scan_rsp, scan_rsp_len, 31);

	{
		bt_ble_adv_params_t adv_params = {
			.adv_interval_min = 160,
			.adv_interval_max = 320,
			.adv_type = 0,
			.own_addr_type = g_hudihid_random_addr ? 1 : 0,
			.channel_map = 0x07,
			.adv_filter_policy = 0
		};
		Log("hudihid adv request: own_addr_type=%u (0=public,1=random) mode=%s",
		    adv_params.own_addr_type,
		    g_hudihid_random_addr ? "static-random" : "fixed-public");
		bt_ble_adv_callbacks_t callbacks = { .on_adv_state_changed = OnBLEAdvStateChanged };
		status = bt_ble_start_advertising(&adv_params, &callbacks);
	}
	if (status != BT_STATUS_SUCCESS) {
		Log("hudihid adv: start_advertising failed: %s", bt_get_error_string(status));
		return status;
	}
	(void)bt_ble_set_adv_data(adv_data, adv_len);
	(void)bt_ble_set_scan_rsp_data(scan_rsp, scan_rsp_len);
	Log("hudihid: BLE advertising on (Flags=0x%02x, short_name=\"%s\", name=\"%s\" in %s, %s, adv_dual=%d)",
	    dual_adv_flags ? 0x1A : 0x06,
	    short_name_len > 0 ? short_name : "(none)",
	    adv_name,
	    complete_name_in_adv ? "adv" : "scan_rsp",
	    restore_classic_after_hid ? "Classic hidden until HID connects" : "BLE-only single HID stack path",
	    dual_adv_flags ? 1 : 0);
	return BT_STATUS_SUCCESS;
}

static void DoHudihid(char *p)
{
	char sub[32];
	GetString(&p, sub, sizeof(sub));
	if (sub[0] == '\0' || strcmp(sub, "help") == 0) {
		Log("Usage: hudihid <subcmd> [args]");
		Log("  rf_on | rf_off   (rf_on: enable BT + GATT server + HOGP + BLE adv; no bletest needed)");
		Log("  disc_set <mouse|keyboard|kbd_mouse|tp_multi|1..8>  (default=3 kbd_mouse)");
		Log("  classic_keep <0|1>  restore Classic connectable/discoverable after BLE HID connects");
		Log("  classic_fallback <0|1>  active A2DP/HFP fallback after Classic ACL");
		Log("  dual_flags <0|1>    BLE adv Flags: 0=0x06 BLE-only adv (iPhone safer), 1=0x1A dual-mode");
		Log("  public_addr_set <addr|clear>  controller public BD_ADDR override before enable, e.g. 02:48:42:54:00:01");
		Log("  random_addr <0|1>   advertiser address: 0=fixed/public, 1=static random");
		Log("  random_addr_set <addr|clear>  set static random addr, e.g. C2:48:42:54:00:01");
		Log("  msg_set <hex> | msg_set_async <hex> | boot_msg_set <8-byte-hex>");
		Log("    keyboard: msg_set 8 bytes (mod,reserved,k1..k6); Report ID is in 0x2908, not notify value");
		Log("    press a: hudihid msg_set 0000040000000000  release: hudihid msg_set 0000000000000000");
		Log("    kbd_mouse mouse click: hudihid msg_set 0201000000 then hudihid msg_set 0200000000");
		Log("    enter:   hudihid msg_set 0000280000000000  then release line above");
		Log("  dualtest + hudihid: rf_on removes dualtest legacy DIS/HID/custom GATT; classic_keep restores Classic after HID");
		Log("  name_set <name> | adv_name_set <name> | name_get");
		Log("  status_get | device_disconnect [addr] | device_delete [addr] | battery_get");
		Log("  dbg [0|1]   verbose settle/output-report logs (default 0; no arg=query)");
		return;
	}

	if (strcmp(sub, "dbg") == 0) {
		int enable = GetInt(&p, -1);
		if (enable < 0) {
			Log("hudihid dbg: %d", g_hudihid_dbg ? 1 : 0);
			return;
		}
		g_hudihid_dbg = enable ? 1 : 0;
		Log("hudihid dbg set: %d", g_hudihid_dbg);
		return;
	}

	if (strcmp(sub, "rf_on") == 0) {
		bool ble_only_hard_gate;
		g_bletest_simple_active = false;
		g_bletest_pair_on_connect = false;
		g_bletest_pairing_started = false;
		g_bletest_peer_connected = false;
		if (g_hudi_hid_inited) {
			Log("hudihid rf_on: already active (use rf_off first to re-init)");
			return;
		}
		g_classic_profile_connect_deferred = true;
		g_classic_profile_connect_deferred_by_hid = true;
		g_hudihid_classic_resume_pending = false;
		ble_only_hard_gate = HudihidShouldEnableBleOnlyHardGate();
		btif_dm_set_hudi_ble_only_skip_bredr_sdp(ble_only_hard_gate ? 1 : 0);
		BleAdvertiserHciInterface_SetForceLegacyForTesting(true);
		if (g_hudihid_keep_classic_on) {
			Log("[COEX_FIRST_CONNECT] enabled: Classic-first when BLE GATT is idle; "
			    "BLE-first only when a BLE GATT/SMP transaction is already active");
		} else {
			Log("[COEX_FIRST_CONNECT] disabled: BLE HID-only mode keeps the existing BLE-first path");
		}
		Log("hudihid: mode gate ble_only_hard_gate=%d keep_classic=%d dual_flags=%d fallback=%d",
		    ble_only_hard_gate ? 1 : 0,
		    g_hudihid_keep_classic_on ? 1 : 0,
		    g_hudihid_dual_adv_flags ? 1 : 0,
		    g_hudihid_classic_profile_fallback ? 1 : 0);
		Log("hudihid: compat skip_bredr_sdp=%d force_legacy_adv=1",
		    btif_dm_get_hudi_ble_only_skip_bredr_sdp());
		int prep = HudihidEnsureBleReadyForGatt();
		if (prep != BT_STATUS_SUCCESS) {
			Log("hudihid rf_on aborted: %s", bt_get_error_string(prep));
			HudihidResumeClassicProfilesDelayed(0);
			return;
		}
		RemoveLegacyHIDMouseServiceForHudihid();
		if (g_hudi_hid_name[0] != '\0') {
			int name_st = bt_adapter_set_name(g_hudi_hid_name);
			if (name_st != BT_STATUS_SUCCESS)
				Log("hudihid rf_on name_set adapter failed: %s (adv name cache=%s)",
				    bt_get_error_string(name_st), g_hudi_hid_name);
			else
				Log("hudihid rf_on adapter name synced: %s", g_hudi_hid_name);
		}
		int st = HudiHidApplyDescriptor(g_hudi_hid_disc_type);
		if (st != BT_STATUS_SUCCESS) {
			Log("hudihid rf_on set descriptor failed: %s", bt_get_error_string(st));
			HudihidResumeClassicProfilesDelayed(0);
			return;
		}
		bt_ble_hid_config_t cfg = {
			.vid = 0x0001,
			.pid = 0x0001,
			.version = 0x0100,
			.device_subclass = HudiHidSubclassFromDiscType(g_hudi_hid_disc_type),
			.input_report_id = HudiHidInputReportIdFromDiscType(g_hudi_hid_disc_type),
		};
		st = bt_ble_hid_init(&cfg);
		if (st != BT_STATUS_SUCCESS && st != BT_STATUS_DONE) {
			Log("hudihid rf_on failed: %s", bt_get_error_string(st));
			HudihidResumeClassicProfilesDelayed(0);
			return;
		}
		st = bt_ble_hid_register_output_callback(OnHudiHidOutputReport);
		if (st != BT_STATUS_SUCCESS) {
			Log("hudihid rf_on register output cb failed: %s", bt_get_error_string(st));
			HudihidResumeClassicProfilesDelayed(0);
			return;
		}
		bt_hid_host_register_report_callback(OnHudiHidHostReport);
		g_hudi_hid_inited = true;
		HudiHidUpdateStatus();
		Log("hudihid rf_on ok (disc_type=%d)", g_hudi_hid_disc_type);
		int adv_st = HudihidStartBleAdvertisingForHid(g_hudi_hid_disc_type);
		if (adv_st == BT_STATUS_SUCCESS)
			g_hudihid_adv_by_rf_on = true;
		else {
			Log("hudihid: HID ok but advertising failed; try: bleadvertise");
			HudihidResumeClassicProfilesDelayed(0);
		}
		return;
	}

	if (strcmp(sub, "rf_off") == 0) {
		if (g_blehidonly_skip_bredr_sdp_active) {
			g_blehidonly_skip_bredr_sdp_active = false;
			btif_dm_set_hudi_ble_only_skip_bredr_sdp(0);
			BleAdvertiserHciInterface_SetForceLegacyForTesting(false);
			BleAdvertisingManager_SetForceRandomAddressForTesting(false);
			Log("hudihid: skip_bredr_sdp=%d",
			    btif_dm_get_hudi_ble_only_skip_bredr_sdp());
			Log("hudihid: force_legacy_adv=0");
			Log("hudihid: random advertiser address test override cleared");
		}
		if (g_hudihid_adv_by_rf_on) {
			g_hudihid_adv_paused_for_connection = false;
			(void)bt_ble_stop_advertising();
			g_hudihid_adv_by_rf_on = false;
		}
		bt_addr_t peer;
		if (HudiHidFindConnectedPeer(&peer)) {
			(void)bt_ble_disconnect(&peer);
		}
		(void)bt_ble_hid_register_output_callback(NULL);
		bt_hid_host_register_report_callback(NULL);
		g_hudi_hid_inited = false;
		g_hudi_hid_status = 0;
		g_hudi_hid_peer_valid = false;
		HudihidResumeClassicProfilesDelayed(0);
		Log("hudihid rf_off done");
		return;
	}

	if (strcmp(sub, "disc_set") == 0) {
		char t[32];
		GetString(&p, t, sizeof(t));
		int disc_type = ParseHudiHidDiscType(t);
		if (disc_type < 0) {
			Log("Invalid disc type: %s", t);
			return;
		}
		g_hudi_hid_disc_type = disc_type;
		if (g_hudi_hid_inited) {
			int st = HudiHidApplyDescriptor(g_hudi_hid_disc_type);
			if (st != BT_STATUS_SUCCESS) {
				Log("hudihid disc_set apply failed: %s", bt_get_error_string(st));
				return;
			}
		}
		Log("hudihid disc_set ok: %d", g_hudi_hid_disc_type);
		return;
	}

	if (strcmp(sub, "classic_keep") == 0) {
		int keep = GetInt(&p, -1);
		if (keep < 0) {
			Log("hudihid classic_keep: %d", g_hudihid_keep_classic_on ? 1 : 0);
			return;
		}
		g_hudihid_keep_classic_on = keep ? true : false;
		Log("hudihid classic_keep set: %d", g_hudihid_keep_classic_on ? 1 : 0);
		return;
	}

	if (strcmp(sub, "classic_fallback") == 0) {
		int enable = GetInt(&p, -1);
		if (enable < 0) {
			Log("hudihid classic_fallback: %d", g_hudihid_classic_profile_fallback ? 1 : 0);
			return;
		}
		g_hudihid_classic_profile_fallback = enable ? true : false;
		Log("hudihid classic_fallback set: %d", g_hudihid_classic_profile_fallback ? 1 : 0);
		return;
	}

	if (strcmp(sub, "dual_flags") == 0) {
		int enable = GetInt(&p, -1);
		if (enable < 0) {
			Log("hudihid dual_flags: %d", g_hudihid_dual_adv_flags ? 1 : 0);
			return;
		}
		g_hudihid_dual_adv_flags = enable ? true : false;
		Log("hudihid dual_flags set: %d", g_hudihid_dual_adv_flags ? 1 : 0);
		return;
	}

	if (strcmp(sub, "public_addr_set") == 0) {
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			if (g_hudihid_public_addr_valid) {
				char cur[BT_ADDR_STR_LEN];
				bt_addr_to_string(&g_hudihid_public_addr, cur);
				Log("hudihid public_addr_set: %s", cur);
			} else {
				Log("hudihid public_addr_set: controller default");
			}
			return;
		}
		if (strcmp(addr_str, "clear") == 0) {
			g_hudihid_public_addr_valid = false;
			memset(&g_hudihid_public_addr, 0, sizeof(g_hudihid_public_addr));
			HciLayer_SetLocalBdaddrForTesting(NULL);
			Log("hudihid public_addr_set cleared: controller default BD_ADDR will be kept on next enable");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid public address: %s", addr_str);
			Log("Usage: hudihid public_addr_set 02:48:42:54:00:01");
			return;
		}
		g_hudihid_public_addr = addr;
		g_hudihid_public_addr_valid = true;
		uint8_t raw_addr[6] = {
			addr.addr[5], addr.addr[4], addr.addr[3],
			addr.addr[2], addr.addr[1], addr.addr[0]
		};
		HciLayer_SetLocalBdaddrForTesting(raw_addr);
		g_hudihid_random_addr = false;
		BleAdvertisingManager_SetForceRandomAddressForTesting(false);
		char fixed[BT_ADDR_STR_LEN];
		bt_addr_to_string(&g_hudihid_public_addr, fixed);
		Log("hudihid public_addr_set ok: %s (public advertiser mode enabled)", fixed);
		Log("Restart adapter for this to take effect if Bluetooth is already ON");
		return;
	}

	if (strcmp(sub, "random_addr") == 0) {
		int enable = GetInt(&p, -1);
		if (enable < 0) {
			Log("hudihid random_addr: %d", g_hudihid_random_addr ? 1 : 0);
			return;
		}
		g_hudihid_random_addr = enable ? true : false;
		BleAdvertisingManager_SetForceRandomAddressForTesting(g_hudihid_random_addr ? 1 : 0);
		Log("hudihid random_addr set: %d (%s)", g_hudihid_random_addr ? 1 : 0,
		    g_hudihid_random_addr ? "static-random" : "fixed-public");
		return;
	}

	if (strcmp(sub, "random_addr_set") == 0) {
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			if (g_hudihid_custom_random_addr_valid) {
				char cur[BT_ADDR_STR_LEN];
				bt_addr_to_string(&g_hudihid_custom_random_addr, cur);
				Log("hudihid random_addr_set: %s", cur);
			} else {
				Log("hudihid random_addr_set: default derived static random");
			}
			return;
		}
		if (strcmp(addr_str, "clear") == 0) {
			g_hudihid_custom_random_addr_valid = false;
			memset(&g_hudihid_custom_random_addr, 0, sizeof(g_hudihid_custom_random_addr));
			BleAdvertisingManager_SetStaticRandomAddressForTesting(NULL);
			Log("hudihid random_addr_set cleared");
			return;
		}
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("Invalid static random address: %s", addr_str);
			Log("Usage: hudihid random_addr_set C2:48:42:54:00:01");
			return;
		}
		addr.addr[5] = (addr.addr[5] & 0x3F) | 0xC0;
		g_hudihid_custom_random_addr = addr;
		g_hudihid_custom_random_addr_valid = true;
		uint8_t raw_addr[6] = {
			addr.addr[5], addr.addr[4], addr.addr[3],
			addr.addr[2], addr.addr[1], addr.addr[0]
		};
		BleAdvertisingManager_SetStaticRandomAddressForTesting(raw_addr);
		g_hudihid_random_addr = true;
		BleAdvertisingManager_SetForceRandomAddressForTesting(true);
		char fixed[BT_ADDR_STR_LEN];
		bt_addr_to_string(&g_hudihid_custom_random_addr, fixed);
		Log("hudihid random_addr_set ok: %s (static random enabled)", fixed);
		return;
	}

	if (strcmp(sub, "msg_set") == 0 || strcmp(sub, "msg_set_async") == 0 ||
	    strcmp(sub, "boot_msg_set") == 0) {
		uint8_t report[64];
		int len;
		if (!g_hudi_hid_inited) {
			Log("hudihid not inited, run: hudihid rf_on");
			return;
		}
		len = ParseHexString(&p, report, sizeof(report));
		if (len <= 0) {
			Log("Usage: hudihid %s <hex>", sub);
			return;
		}
		if (strcmp(sub, "boot_msg_set") == 0) {
			if (len != 8) {
				Log("hudihid boot_msg_set requires exactly 8 bytes");
				return;
			}
			LogHexDumpPreview("hudihid boot_msg_set payload", report, (size_t)len, 64);
			int st = bt_ble_hid_send_boot_keyboard_report(report, (uint16_t)len);
			if (st == BT_STATUS_SUCCESS) {
				Log("hudihid boot_msg_set ok len=%d", len);
			} else {
				Log("hudihid boot_msg_set failed: %s", bt_get_error_string(st));
			}
			return;
		}
		LogHexDumpPreview("hudihid msg_set payload (caller buffer only)", report, (size_t)len, 64);
		int st = bt_ble_hid_send_input_report(report, (uint16_t)len);
		if (st == BT_STATUS_SUCCESS) {
			Log("hudihid %s ok caller_len=%d (actual ATT notify length is wire_len in [bt_ble_hid] line above)",
			    sub, len);
		} else {
			Log("hudihid %s failed: %s", sub, bt_get_error_string(st));
		}
		return;
	}

	if (strcmp(sub, "name_set") == 0) {
		char name[64];
		GetString(&p, name, sizeof(name));
		if (name[0] == '\0') {
			Log("Usage: hudihid name_set <name>");
			return;
		}
		int st = bt_adapter_set_name(name);
		snprintf(g_hudi_hid_name, sizeof(g_hudi_hid_name), "%s", name);
		g_hudi_hid_name_adv_only = false;
		if (st == BT_STATUS_SUCCESS) {
			Log("hudihid name_set ok: %s", g_hudi_hid_name);
		} else {
			Log("hudihid name_set adapter failed: %s (local cache updated)", bt_get_error_string(st));
		}
		return;
	}

	if (strcmp(sub, "adv_name_set") == 0) {
		char name[64];
		GetString(&p, name, sizeof(name));
		if (name[0] == '\0') {
			Log("Usage: hudihid adv_name_set <name>");
			return;
		}
		snprintf(g_hudi_hid_name, sizeof(g_hudi_hid_name), "%s", name);
		g_hudi_hid_name_adv_only = true;
		Log("hudihid adv_name_set ok: %s", g_hudi_hid_name);
		return;
	}

	if (strcmp(sub, "name_get") == 0) {
		char name[32] = {0};
		int st = bt_adapter_get_name(name, sizeof(name));
		if (st == BT_STATUS_SUCCESS && name[0] != '\0') {
			snprintf(g_hudi_hid_name, sizeof(g_hudi_hid_name), "%s", name);
		}
		Log("hudihid name: %s%s", g_hudi_hid_name,
		    (st == BT_STATUS_SUCCESS) ? "" : " (adapter_get_name failed)");
		return;
	}

	if (strcmp(sub, "status_get") == 0) {
		HudiHidUpdateStatus();
		Log("hudihid status: %s", g_hudi_hid_status ? "connected" : "disconnected");
		/* status_get only reflects BLE ACL "connected"; iOS Settings UI may still look broken
		 * until pairing + encryption complete (HOGP often needs sec>=2 for encrypted chars). */
		if (g_hudi_hid_status) {
			bt_addr_t addr;
			if (HudiHidFindConnectedPeer(&addr)) {
				char as[BT_ADDR_STR_LEN];
				bt_ble_conn_status_t info;
				bt_addr_to_string(&addr, as);
				if (bt_ble_get_connection_info(&addr, &info) == BT_STATUS_SUCCESS) {
					Log("  peer=%s mtu=%u sec_level=%u interval=%u lat=%u",
					    as, (unsigned)info.mtu, (unsigned)info.security_level,
					    (unsigned)info.conn_interval, (unsigned)info.conn_latency);
				} else {
					Log("  peer=%s (bt_ble_get_connection_info failed)", as);
				}
			}
		}
		return;
	}

	if (strcmp(sub, "device_disconnect") == 0) {
		bt_addr_t addr;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			if (bt_addr_from_string(addr_str, &addr) != 0) {
				Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
				return;
			}
		} else if (!HudiHidFindConnectedPeer(&addr)) {
			Log("No connected HID peer");
			g_hudi_hid_status = 0;
			return;
		}
		int st = bt_ble_disconnect(&addr);
		if (st == BT_STATUS_SUCCESS || st == BT_STATUS_DONE || st == BT_STATUS_PENDING) {
			g_hudi_hid_status = 0;
			g_hudi_hid_peer_valid = false;
			Log("hudihid device_disconnect accepted");
		} else {
			Log("hudihid device_disconnect failed: %s", bt_get_error_string(st));
		}
		return;
	}

	if (strcmp(sub, "device_delete") == 0) {
		bt_addr_t addr;
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] != '\0') {
			if (bt_addr_from_string(addr_str, &addr) != 0) {
				Log("Invalid address. Use AA:BB:CC:DD:EE:FF");
				return;
			}
		} else if (HudiHidFindConnectedPeer(&addr)) {
			(void)bt_ble_disconnect(&addr);
		} else if (g_recent_gatt_connected) {
			addr = g_recent_gatt_addr;
		} else {
			Log("No target addr. Usage: hudihid device_delete <addr>");
			return;
		}
		int st = bt_device_delete_bonded_device(&addr);
		if (st == BT_STATUS_SUCCESS || st == BT_STATUS_BOND_NOT_FOUND) {
			g_hudi_hid_status = 0;
			g_hudi_hid_peer_valid = false;
			Log("hudihid device_delete done (%s)",
			    (st == BT_STATUS_SUCCESS) ? "bond removed" : "bond not found");
		} else {
			Log("hudihid device_delete failed: %s", bt_get_error_string(st));
		}
		return;
	}

	if (strcmp(sub, "battery_get") == 0) {
		Log("hudihid battery_get: unsupported in HBT API test backend");
		return;
	}

	Log("Unknown hudihid subcmd: %s", sub);
	Log("Run: hudihid help");
}

static void DoHidreport(char *p)
{
	uint8_t report[8];
	int len = ParseHexString(&p, report, sizeof(report));
	if (len <= 0) {
		Log("Usage: hidreport <hex>");
		Log("  Example: hidreport 000A00  (buttons=0, dx=+10, dy=0)");
		return;
	}
	if (g_hid_report_handle == 0) {
		if (AddHIDMouseService() != BT_STATUS_SUCCESS || g_hid_report_handle == 0) {
			Log("HID report handle is invalid, run 'bletest' or 'dualtest' first");
			return;
		}
	}

	if (len >= 3) {
		memcpy(g_hid_input_report, report, 3);
	}
	LogHexDumpPreview("HID notify (hidreport)", report, (size_t)len, 16);
	int status = bt_ble_gatt_notify(g_hid_report_handle, report, (uint16_t)len, NULL);
	if (status == BT_STATUS_SUCCESS) {
		Log("HID report sent, handle=0x%04x len=%d", g_hid_report_handle, len);
	} else {
		Log("Failed to send HID report: %s", bt_get_error_string(status));
	}
}

static void DoHidmouse(char *p)
{
	char dx_str[16];
	char dy_str[16];
	char btn_str[16];
	GetString(&p, dx_str, sizeof(dx_str));
	GetString(&p, dy_str, sizeof(dy_str));
	GetString(&p, btn_str, sizeof(btn_str));
	if (dx_str[0] == '\0' || dy_str[0] == '\0') {
		Log("Usage: hidmouse <dx> <dy> [btn]");
		Log("  dx/dy range: -127..127, btn bitmask: 0..7 (L=1,R=2,M=4)");
		Log("  Example: hidmouse 20 -10 1");
		return;
	}
	if (g_hid_report_handle == 0) {
		if (AddHIDMouseService() != BT_STATUS_SUCCESS || g_hid_report_handle == 0) {
			Log("HID report handle is invalid, run 'bletest' or 'dualtest' first");
			return;
		}
	}

	long dx = strtol(dx_str, NULL, 10);
	long dy = strtol(dy_str, NULL, 10);
	long btn = (btn_str[0] == '\0') ? 0 : strtol(btn_str, NULL, 10);
	if (dx < -127 || dx > 127 || dy < -127 || dy > 127 || btn < 0 || btn > 7) {
		Log("Invalid value: dx/dy must be -127..127, btn 0..7");
		return;
	}

	uint8_t report[3];
	report[0] = (uint8_t)btn;
	report[1] = (uint8_t)((int8_t)dx);
	report[2] = (uint8_t)((int8_t)dy);
	memcpy(g_hid_input_report, report, sizeof(report));

	LogHexDumpPreview("HID notify (hidmouse)", report, sizeof(report), 8);
	int status = bt_ble_gatt_notify(g_hid_report_handle, report, sizeof(report), NULL);
	if (status == BT_STATUS_SUCCESS) {
		Log("HID mouse report sent: btn=%ld dx=%ld dy=%ld", btn, dx, dy);
	} else {
		Log("Failed to send HID mouse report: %s", bt_get_error_string(status));
	}
}

static void DoHidstress(char *p)
{
	char dx_str[16];
	char dy_str[16];
	GetString(&p, dx_str, sizeof(dx_str));
	GetString(&p, dy_str, sizeof(dy_str));
	long count = (long)GetInt(&p, 100);
	long interval_ms = (long)GetInt(&p, 10);
	long btn = (long)GetInt(&p, 0);

	if (dx_str[0] == '\0' || dy_str[0] == '\0') {
		Log("Usage: hidstress <dx> <dy> [count] [interval_ms] [btn]");
		Log("  Example: hidstress 4 0 300 8 0");
		Log("  Defaults: count=100 interval_ms=10 btn=0");
		return;
	}

	if (g_hid_report_handle == 0) {
		if (AddHIDMouseService() != BT_STATUS_SUCCESS || g_hid_report_handle == 0) {
			Log("HID report handle is invalid, run 'bletest' or 'dualtest' first");
			return;
		}
	}

	long dx = strtol(dx_str, NULL, 10);
	long dy = strtol(dy_str, NULL, 10);
	if (dx < -127 || dx > 127 || dy < -127 || dy > 127) {
		Log("Invalid value: dx/dy must be -127..127");
		return;
	}
	if (count < 1 || count > 100000) {
		Log("Invalid count: 1..100000");
		return;
	}
	if (interval_ms < 0 || interval_ms > 1000) {
		Log("Invalid interval_ms: 0..1000");
		return;
	}
	if (btn < 0 || btn > 7) {
		Log("Invalid btn: 0..7");
		return;
	}

	Log("HID stress start: dx=%ld dy=%ld count=%ld interval=%ldms btn=%ld",
	    dx, dy, count, interval_ms, btn);

	int ok = 0;
	int fail = 0;
	uint8_t report[3];
	report[0] = (uint8_t)btn;
	report[1] = (uint8_t)((int8_t)dx);
	report[2] = (uint8_t)((int8_t)dy);

	for (long i = 0; i < count; i++) {
		memcpy(g_hid_input_report, report, sizeof(report));
		int status = bt_ble_gatt_notify(g_hid_report_handle, report, sizeof(report), NULL);
		if (status == BT_STATUS_SUCCESS) {
			ok++;
		} else {
			fail++;
		}

		if ((i + 1) % 100 == 0 || i == count - 1) {
			Log("  progress: %ld/%ld ok=%d fail=%d", i + 1, count, ok, fail);
		}

		if (interval_ms > 0) {
			usleep((useconds_t)interval_ms * 1000U);
		}
	}

	Log("HID stress done: total=%ld ok=%d fail=%d", count, ok, fail);
}

static void DoHidstress2(char *p)
{
	char dx_str[16];
	char dy_str[16];
	GetString(&p, dx_str, sizeof(dx_str));
	GetString(&p, dy_str, sizeof(dy_str));
	long move_count = (long)GetInt(&p, 30);
	long rounds = (long)GetInt(&p, 50);
	long interval_ms = (long)GetInt(&p, 8);
	long btn = (long)GetInt(&p, 1);

	if (dx_str[0] == '\0' || dy_str[0] == '\0') {
		Log("Usage: hidstress2 <dx> <dy> [move_count] [rounds] [interval_ms] [btn]");
		Log("  Example: hidstress2 3 -2 40 80 8 1");
		Log("  Defaults: move_count=30 rounds=50 interval_ms=8 btn=1(left)");
		return;
	}

	if (g_hid_report_handle == 0) {
		if (AddHIDMouseService() != BT_STATUS_SUCCESS || g_hid_report_handle == 0) {
			Log("HID report handle is invalid, run 'bletest' or 'dualtest' first");
			return;
		}
	}

	long dx = strtol(dx_str, NULL, 10);
	long dy = strtol(dy_str, NULL, 10);
	if (dx < -127 || dx > 127 || dy < -127 || dy > 127) {
		Log("Invalid value: dx/dy must be -127..127");
		return;
	}
	if (move_count < 1 || move_count > 100000) {
		Log("Invalid move_count: 1..100000");
		return;
	}
	if (rounds < 1 || rounds > 100000) {
		Log("Invalid rounds: 1..100000");
		return;
	}
	if (interval_ms < 0 || interval_ms > 1000) {
		Log("Invalid interval_ms: 0..1000");
		return;
	}
	if (btn < 0 || btn > 7) {
		Log("Invalid btn: 0..7");
		return;
	}

	Log("HID stress2 start: dx=%ld dy=%ld move_count=%ld rounds=%ld interval=%ldms btn=%ld",
	    dx, dy, move_count, rounds, interval_ms, btn);

	int ok = 0;
	int fail = 0;
	uint8_t press_report[3] = { (uint8_t)btn, 0x00, 0x00 };
	uint8_t move_report[3] = { (uint8_t)btn, (uint8_t)((int8_t)dx), (uint8_t)((int8_t)dy) };
	uint8_t release_report[3] = { 0x00, 0x00, 0x00 };

	for (long r = 0; r < rounds; r++) {
		memcpy(g_hid_input_report, press_report, sizeof(press_report));
		if (bt_ble_gatt_notify(g_hid_report_handle, press_report, sizeof(press_report), NULL) == BT_STATUS_SUCCESS)
			ok++;
		else
			fail++;
		if (interval_ms > 0) usleep((useconds_t)interval_ms * 1000U);

		for (long i = 0; i < move_count; i++) {
			memcpy(g_hid_input_report, move_report, sizeof(move_report));
			if (bt_ble_gatt_notify(g_hid_report_handle, move_report, sizeof(move_report), NULL) == BT_STATUS_SUCCESS)
				ok++;
			else
				fail++;
			if (interval_ms > 0) usleep((useconds_t)interval_ms * 1000U);
		}

		memcpy(g_hid_input_report, release_report, sizeof(release_report));
		if (bt_ble_gatt_notify(g_hid_report_handle, release_report, sizeof(release_report), NULL) == BT_STATUS_SUCCESS)
			ok++;
		else
			fail++;
		if (interval_ms > 0) usleep((useconds_t)interval_ms * 1000U);

		if ((r + 1) % 10 == 0 || r == rounds - 1) {
			Log("  round: %ld/%ld ok=%d fail=%d", r + 1, rounds, ok, fail);
		}
	}

	Log("HID stress2 done: rounds=%ld move_count=%ld total_reports=%ld ok=%d fail=%d",
	    rounds, move_count, rounds * (move_count + 2), ok, fail);
}

static void DoPasskey(char *p)
	{
		(void)p;
		// Parse address
		char addr_str[32];
		GetString(&p, addr_str, sizeof(addr_str));
		if (addr_str[0] == '\0') {
			Log("Usage: passkey <addr> <code>");
			Log("  Example: passkey AA:BB:CC:DD:EE:FF 123456");
			Log("  Note: Passkey is a 6-digit code (000000-999999)");
			return;
		}

		char passkey_str[16];
		GetString(&p, passkey_str, sizeof(passkey_str));
		if (passkey_str[0] == '\0') {
			Log("ERROR: Missing passkey code");
			Log("  Usage: passkey <addr> <6-digit-code>");
			return;
		}

		size_t n = strlen(passkey_str);
		bool valid_digits = true;
		for (size_t i = 0; i < n; i++) {
			if (!isdigit((unsigned char)passkey_str[i])) {
				valid_digits = false;
				break;
			}
		}
		if (!valid_digits || n > 6) {
			Log("ERROR: Invalid passkey code: %s", passkey_str);
			Log("  Passkey must be a 6-digit number (000000-999999)");
			return;
		}

		uint32_t passkey = (uint32_t)strtoul(passkey_str, NULL, 10);
		if (passkey > 999999) {
			Log("ERROR: Invalid passkey code: %s", passkey_str);
			Log("  Passkey must be a 6-digit number (000000-999999)");
			return;
		}

		// Convert address string to bt_addr_t
		bt_addr_t addr;
		if (bt_addr_from_string(addr_str, &addr) != 0) {
			Log("ERROR: Invalid address format: %s", addr_str);
			Log("  Expected format: AA:BB:CC:DD:EE:FF");
			return;
		}

		Log("Inputting passkey %06u for device %s...", passkey, addr_str);

		// Try BLE passkey input first
		int status = bt_ble_input_passkey(&addr, passkey);
		if (status == BT_STATUS_SUCCESS) {
			Log("  ?? Passkey input sent (BLE)");
		} else {
			Log("  Note: BLE passkey input failed (status=%d), trying Classic...", status);
			// Try Classic passkey reply as fallback
			status = bt_classic_passkey_reply(&addr, true, passkey);
			if (status == BT_STATUS_SUCCESS) {
				Log("  ?? Passkey input sent (Classic)");
			} else {
				Log("  ERROR: Failed to input passkey (status=%d): %s", status, bt_get_error_string(status));
			}
		}
	}

static void DoInitSrc(char *p)
{
	(void)p;
	// Switch init mode to A2DP Source.
	g_a2dp_src_init_mode = true;

	// Avoid auto A2DP Sink / HFP profile connects in start_classic_profiles().
	// (Even if profiles were previously registered by calling 'init', we won't
	// initiate them in this test flow.)
	g_a2dp_initialized = false;
	g_hfp_initialized = false;

	// Ensure Source state starts clean.
	g_a2dp_src_initialized = false;

	// Re-use the existing stack init logic.
	DoInit(NULL);
}

static void DoA2dpSrcConnect(char *p)
{
	(void)p;
	char addr_str[32];
	GetString(&p, addr_str, sizeof(addr_str));
	if (addr_str[0] == '\0') {
		Log("Usage: a2dp_src_connect <addr>");
		return;
	}
	if (!g_adapter_enabled) {
		Log("ERROR: Bluetooth must be enabled first (run 'enable')");
		return;
	}
	if (!g_a2dp_src_initialized) {
		Log("ERROR: A2DP Source not initialized, run 'init_src' first");
		return;
	}
	bt_addr_t addr;
	if (bt_addr_from_string(addr_str, &addr) != 0) {
		Log("Invalid address format: %s (expected AA:BB:CC:DD:EE:FF)", addr_str);
		return;
	}

	int status = bt_a2dp_src_connect(&addr);
	if (status == BT_STATUS_SUCCESS) {
		Log("A2DP Source connect initiated to %s", addr_str);
	} else {
		Log("A2DP Source connect failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoA2dpSrcActive(char *p)
{
	(void)p;
	char addr_str[32];
	GetString(&p, addr_str, sizeof(addr_str));
	if (addr_str[0] == '\0') {
		Log("Usage: a2dp_src_active <addr>");
		return;
	}
	if (!g_a2dp_src_initialized) {
		Log("ERROR: A2DP Source not initialized, run 'init_src' first");
		return;
	}
	bt_addr_t addr;
	if (bt_addr_from_string(addr_str, &addr) != 0) {
		Log("Invalid address format: %s (expected AA:BB:CC:DD:EE:FF)", addr_str);
		return;
	}

	int status = bt_a2dp_src_set_active_device(&addr);
	if (status == BT_STATUS_SUCCESS) {
		Log("A2DP Source active device set to %s", addr_str);
	} else {
		Log("Failed to set active device: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoA2dpSrcStart(char *p)
{
	(void)p;
	if (!g_a2dp_src_initialized) {
		Log("ERROR: A2DP Source not initialized, run 'init_src' first");
		return;
	}
	int status = bt_a2dp_src_start_stream();
	if (status == BT_STATUS_SUCCESS) {
		Log("A2DP Source start requested");
	} else {
		Log("A2DP Source start failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoA2dpSrcStop(char *p)
{
	(void)p;
	if (!g_a2dp_src_initialized) {
		Log("ERROR: A2DP Source not initialized, run 'init_src' first");
		return;
	}
	int status = bt_a2dp_src_stop_stream();
	if (status == BT_STATUS_SUCCESS) {
		Log("A2DP Source stop requested");
	} else {
		Log("A2DP Source stop failed: %s", bt_get_error_string((bt_status_t)status));
	}
}

static void DoA2dpSrcRecordSource(char *p)
{
	SkipBlanks(&p);
	if (p == NULL || *p == '\0') {
		Log("Usage: a2dp_src_recsrc <audpad|audpadb|hdmirx>");
		return;
	}

	if (strcasecmp(p, "audpad") == 0) {
		bt_test_audio_rtos_record_set_source(BT_TEST_PCM_SOURCE_AUDPAD);
		Log("A2DP Source record pcm_source set to AUDPAD(%d)", BT_TEST_PCM_SOURCE_AUDPAD);
	} else if (strcasecmp(p, "audpadb") == 0) {
		bt_test_audio_rtos_record_set_source(BT_TEST_PCM_SOURCE_AUDPADB);
		Log("A2DP Source record pcm_source set to AUDPADB(%d)", BT_TEST_PCM_SOURCE_AUDPADB);
	} else if (strcasecmp(p, "hdmirx") == 0) {
		bt_test_audio_rtos_record_set_source(BT_TEST_PCM_SOURCE_HDMIRX);
		Log("A2DP Source record pcm_source set to HDMIRX(%d)", BT_TEST_PCM_SOURCE_HDMIRX);
	} else {
		Log("Usage: a2dp_src_recsrc <audpad|audpadb|hdmirx>");
	}
}

static void LogClassicProfileDiag(const char *tag)
{
	Log("[CLASSIC_DIAG] %s: adapter_on=%d api_init=%d a2dp_sink=%d hfp_client=%d a2dp_src=%d src_mode=%d",
	    tag ? tag : "?",
	    g_adapter_enabled ? 1 : 0,
	    g_api_initialized ? 1 : 0,
	    g_a2dp_initialized ? 1 : 0,
	    g_hfp_initialized ? 1 : 0,
	    g_a2dp_src_initialized ? 1 : 0,
	    g_a2dp_src_init_mode ? 1 : 0);
}

static void ProcessCommand(const char *line)
{
	char cmd[64];
	char *p = (char *)line;

	GetString(&p, cmd, sizeof(cmd));
	if (cmd[0] == '\0')
		return;

	for (int i = 0; g_commands[i].name != NULL; i++) {
		if (strcmp(cmd, g_commands[i].name) == 0) {
			g_commands[i].handler(p);
			return;
		}
	}
	Log("Unknown command: %s (type 'help' for available commands)", cmd);
}

void hbt_test_run_command(const char *line)
{
	ProcessCommand(line);
}

/******************************************************************************
 **  Main Entry Point
 ******************************************************************************/

static int api_user_data_resources_mount(void)
{
    static char m_mount = 0;
    char devPath[64];
    int ret = 0;

    if (m_mount)
    {
        printf("%s: resources alread mount!\n", __func__);
        return 0;
    }

	int partIdx = get_mtd_device_index_nm("user_data");
	if (partIdx >= 0)
		snprintf(devPath, sizeof(devPath), "/dev/mtdblock%d", partIdx);
	else
		return -1;

    if (ret >= 0)
        ret = mount(devPath, "/mnt/lfs", "littlefs", 0, NULL);

    if (ret >= 0)
    {
        printf("mount ok!\n");
        m_mount = 1;
    }

    return 0;
}


#ifdef __HCRTOS__
static int bt_api_test_main(int argc, char **argv)
{
#else
int main(void)
{
#endif
    int ret = 0;
	/* Set bluedroid config path before any BT init (default: /media/sda1/bluedroid/) */
    ret = api_user_data_resources_mount();
    if (ret) {
        Log("ERROR: /mnt/lfs/ fail open");
			return 1;
    }
    
	bt_config_set_path("/mnt/lfs/");

	Log("=== HBT Application Layer API Test Program ===");
	Log("Type 'help' for available commands, 'quit' to exit");
	Log("================================================");
	g_main_done = false;
	if (!g_api_initialized) {
		// Initialize adapter callbacks
		bt_adapter_callbacks_t adapter_callbacks = { .on_state_changed = OnAdapterStateChanged,
							     .on_property_changed = OnAdapterPropertyChanged };

		int status = bt_adapter_init(&adapter_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("ERROR: Failed to init adapter: %s", bt_get_error_string(status));
			return 1;
		}

		// Initialize device callbacks
		bt_device_callbacks_t device_callbacks = { .on_device_found = OnDeviceFound,
							   .on_device_connected = OnDeviceConnected,
							   .on_device_disconnected = OnDeviceDisconnected,
							   .on_discovery_state_changed = OnDiscoveryStateChanged };

		status = bt_device_register_callbacks(&device_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register device callbacks: %s", bt_get_error_string(status));
		}

		// Initialize AVRCP Controller
		status = bt_avrcp_controller_init();
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to init AVRCP Controller: %s", bt_get_error_string(status));
		}

		// Print current playing info before registering callbacks
		bt_avrcp_now_playing_info_t now_playing_info;
		status = bt_avrcp_get_now_playing_info(&now_playing_info);
		if (status == BT_STATUS_SUCCESS) {
			if (strlen(now_playing_info.title) > 0 || strlen(now_playing_info.artist) > 0 ||
			    strlen(now_playing_info.album) > 0 || strlen(now_playing_info.art_handle) > 0) {
				Log("Current playing info:");
				if (strlen(now_playing_info.title) > 0) {
					Log("  Title: %s", now_playing_info.title);
				}
				if (strlen(now_playing_info.artist) > 0) {
					Log("  Artist: %s", now_playing_info.artist);
				}
				if (strlen(now_playing_info.album) > 0) {
					Log("  Album: %s", now_playing_info.album);
				}
				if (strlen(now_playing_info.art_handle) > 0) {
					Log("  Cover Art Handle: %s", now_playing_info.art_handle);
				}
			} else {
				Log("No current playing info available");
			}
		}

		// Register AVRCP callbacks
		bt_avrcp_callbacks_t avrcp_callbacks = { .on_connection_state_changed = OnAVRCPConnectionStateChanged,
							 .on_play_state_changed = OnAVRCPPlayStateChanged,
							 .on_track_changed = OnAVRCPTrackChanged,
							 .on_play_position_changed = OnAVRCPPlayPositionChanged,
							 .on_lyrics_changed = OnAVRCPLyricsChanged,
							 .on_cover_art_psm = OnAVRCPCoverArtPSM,
							 .on_cover_art_image = OnAVRCPCoverArtImage };
		status = bt_avrcp_register_callbacks(&avrcp_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register AVRCP callbacks: %s", bt_get_error_string(status));
		} else {
			Log("AVRCP callbacks registered successfully");
		}

		// Initialize Classic pairing callbacks
		bt_pairing_callbacks_t pairing_callbacks = { .on_pairing_request = OnPairingRequest,
							     .on_pin_request = NULL,
							     .on_passkey_request = OnClassicPasskeyRequest,
							     .on_pairing_complete = OnPairingComplete };

		status = bt_classic_register_pairing_callbacks(&pairing_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register pairing callbacks: %s", bt_get_error_string(status));
		}

		// Initialize BLE pairing callbacks
		bt_ble_pairing_callbacks_t ble_pairing_callbacks = { .on_pairing_request = OnBLEPairingRequest,
								     .on_passkey_request = NULL,
								     .on_pairing_complete = OnBLEPairingComplete };

		status = bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register BLE pairing callbacks: %s", bt_get_error_string(status));
		}

		// Register GATT server callbacks (for connection state monitoring)
		bt_gatt_server_callbacks_t gatt_server_callbacks = { .on_connection_state_changed =
									     OnGATTConnectionStateChanged };
		status = bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
		if (status != BT_STATUS_SUCCESS) {
			Log("WARNING: Failed to register GATT server callbacks: %s", bt_get_error_string(status));
		} else {
			Log("GATT server callbacks registered - will receive connection/disconnection events");
			//status = bt_ble_gatt_register_server_app();
			if (status != BT_STATUS_SUCCESS) {
				Log("WARNING: Failed to register GATT server app: %s", bt_get_error_string(status));
			}
		}
		bt_ble_conn_callbacks_t conn_cb3 = { .on_conn_state_changed = NULL,
						     .on_mtu_changed = OnBLEMTUChanged,
						     .on_phy_changed = NULL,
						     .on_conn_params_changed = OnBLEConnParamsChanged };
		bt_ble_register_conn_callbacks(&conn_cb3);

		g_api_initialized = true;
	} else {
		Log("Application Layer API already initialized");
		bg_running = 0;
	}
	Log("?? Application Layer API initialized");
	Log("");
    
	// Main command loop
	// Main command loop
	while (!g_main_done && !bg_running) {
		char line[256];

		// Print prompt
		printf("> ");
		fflush(stdout);

		// Read command line
		if (!ReadLine(line, sizeof(line))) {
			break;
		}

		ProcessCommand(line);
	}

	if (!bg_running) {
		// Cleanup
		Log("Shutting down...");

		FlushDeviceList();

		// Close A2DP audio device if initialized
		if (g_a2dp_initialized) {
			Log("Closing A2DP audio device...");
			bt_test_audio_rtos_close();
		}

		// Unregister SCO audio callbacks (this will close the device if open)
		// This triggers ScoAudioClose() which calls bt_test_sco_audio_rtos_close()
		if (g_hfp_initialized) {
			Log("Unregistering SCO audio callbacks...");
			bt_sco_register_audio_callbacks(NULL);
		}

		// Unregister all callbacks to clean up resources
		Log("Unregistering device and pairing callbacks...");
		bt_device_register_callbacks(NULL);
		bt_classic_register_pairing_callbacks(NULL);
		bt_ble_register_pairing_callbacks(NULL);
		bt_hid_host_register_report_callback(NULL);

		/* Unregister BLE callback hooks that were installed by init/dualtest. */
		bt_ble_conn_callbacks_t empty_conn_cb = {0};
		bt_ble_register_conn_callbacks(&empty_conn_cb);
		bt_ble_gatt_register_server_callbacks(NULL);

		/* Best-effort: clear GATT char callbacks for test-added handles. */
		if (g_hid_report_map_handle) {
			bt_ble_gatt_register_read_callback(g_hid_report_map_handle, NULL);
		}
		if (g_hid_info_handle) {
			bt_ble_gatt_register_read_callback(g_hid_info_handle, NULL);
		}
		if (g_hid_report_handle) {
			bt_ble_gatt_register_read_callback(g_hid_report_handle, NULL);
		}
		if (g_hid_ctrl_point_handle) {
			bt_ble_gatt_register_write_callback(g_hid_ctrl_point_handle, NULL);
		}
		if (g_hid_proto_mode_handle) {
			bt_ble_gatt_register_write_callback(g_hid_proto_mode_handle, NULL);
		}

		/* Delete test-added GATT services before adapter disable/deinit. */
		if (g_hid_service_handle) {
			(void)bt_ble_gatt_remove_service(g_hid_service_handle);
			g_hid_service_handle = 0;
		}
		if (g_battery_service_handle) {
			(void)bt_ble_gatt_remove_service(g_battery_service_handle);
			g_battery_service_handle = 0;
		}
		if (g_dis_service_handle) {
			(void)bt_ble_gatt_remove_service(g_dis_service_handle);
			g_dis_service_handle = 0;
		}
		if (g_gatt_service_handle) {
			(void)bt_ble_gatt_remove_service(g_gatt_service_handle);
			g_gatt_service_handle = 0;
		}
		bt_ble_gatt_deregister_server_app();

		/* Explicit profile cleanup: avoid stale profile enabled_ state across sessions. */
		(void)bt_a2dp_cleanup();
		(void)bt_a2dp_src_cleanup();
		(void)bt_hfp_client_cleanup();
		(void)bt_avrcp_cleanup();

		Log("Stopping BLE advertising before quit...");
		WaitBleAdvIdleForQuit();

		if (g_adapter_enabled) {
			Log("Waiting for adapter OFF before deinit...");
		}
		bt_adapter_disable();
		WaitAdapterOffForQuit();
		bt_adapter_deinit();

		// Reset all runtime state so the next bt_api_test entry is clean.
		ResetRuntimeFlagsOnQuit();
		g_recent_gatt_connected = false;
		memset(&g_recent_gatt_addr, 0, sizeof(g_recent_gatt_addr));

		Log("Goodbye!");
	} else {
		Log("Bluetooth stack background running.");
	}

	return 0;
}

#ifdef __HCRTOS__
#include <kernel/lib/console.h>

static int cmdloop(int argc, char **argv)
{
	int rounds = 50;
	int interval_ms = 200;
	int dump_every = 10;
	int exit_at_end = 0;
	int disable_wait_ms = 300;
	int round_wait_ms = 300;
	pthread_t tid;
	pthread_attr_t attr;
	cmd_loop_args_t *cfg = NULL;

	if (argc > 1)
		rounds = atoi(argv[1]);
	if (argc > 2)
		interval_ms = atoi(argv[2]);
	if (argc > 3)
		dump_every = atoi(argv[3]);
	if (argc > 4)
		exit_at_end = atoi(argv[4]);
	if (argc > 5)
		disable_wait_ms = atoi(argv[5]);
	if (argc > 6)
		round_wait_ms = atoi(argv[6]);

	if (rounds < 1 || rounds > 1000) {
		printf("Usage: cmdloop [rounds] [interval_ms] [dump_every] [exit_at_end] [disable_wait_ms] [round_wait_ms]\n");
		printf("  rounds range: 1..1000\n");
		return -1;
	}
	if (interval_ms < 0 || interval_ms > 5000) {
		printf("Invalid interval_ms: 0..5000\n");
		return -1;
	}
	if (dump_every < 1 || dump_every > 1000) {
		printf("Invalid dump_every: 1..1000\n");
		return -1;
	}
	if (!(exit_at_end == 0 || exit_at_end == 1)) {
		printf("Invalid exit_at_end: 0 or 1\n");
		return -1;
	}
	if (disable_wait_ms < 0 || disable_wait_ms > 10000) {
		printf("Invalid disable_wait_ms: 0..10000\n");
		return -1;
	}
	if (round_wait_ms < 0 || round_wait_ms > 10000) {
		printf("Invalid round_wait_ms: 0..10000\n");
		return -1;
	}
	if (g_cmd_loop_running) {
		printf("cmdloop is already running\n");
		return -1;
	}

	cfg = (cmd_loop_args_t *)malloc(sizeof(*cfg));
	if (!cfg) {
		printf("cmdloop failed: no memory\n");
		return -1;
	}
	cfg->rounds = rounds;
	cfg->cmd_interval_ms = interval_ms;
	cfg->dump_every = dump_every;
	cfg->do_exit_at_end = exit_at_end;
	cfg->disable_wait_ms = disable_wait_ms;
	cfg->round_wait_ms = round_wait_ms;

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	g_cmd_loop_running = true;
	if (pthread_create(&tid, &attr, CmdLoopThread, cfg) != 0) {
		g_cmd_loop_running = false;
		free(cfg);
		pthread_attr_destroy(&attr);
		printf("cmdloop failed: pthread_create error\n");
		return -1;
	}
	pthread_attr_destroy(&attr);

	printf("cmdloop started: rounds=%d interval=%dms dump_every=%d exit_at_end=%d disable_wait=%dms round_wait=%dms\n",
		rounds, interval_ms, dump_every, exit_at_end, disable_wait_ms, round_wait_ms);
	printf("sequence: bt_api_test -> init -> enable -> dualtest BT5 -> connlist -> isbleadv -> mem -> disable -> mem -> quit -> mem\n");
	return 0;
}

CONSOLE_CMD(cmdloop, NULL, cmdloop, CONSOLE_CMD_MODE_SELF, "cmd loop")
CONSOLE_CMD(bt_api_test, NULL, bt_api_test_main, CONSOLE_CMD_MODE_SELF, "HBT Application Layer API Test Program")
#endif


