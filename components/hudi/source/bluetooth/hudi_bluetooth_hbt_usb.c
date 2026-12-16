#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <time.h>

#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_bluetooth.h>
#include "hudi_bluetooth_inter.h"
#include "hudi_bluetooth_hbt_usb_audio.h"

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
#endif

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#define HUDI_HBT_USB_FIRMWARE_VER_OUT 32
#define HUDI_HBT_USB_PBAP_TIMEOUT_MS 30000
#include <hbt/bt_api.h>
#include <hbt/bt_adapter.h>
#include <hbt/bt_config_path.h>
#include <hbt/bt_device.h>
#include <hbt/bt_classic_pairing.h>
#include <hbt/bt_ble_pairing.h>
#include <hbt/bt_classic_a2dp.h>
#include <hbt/bt_classic_hfp.h>
#include <hbt/bt_classic_hfp_client.h>
#include <hbt/bt_classic_avrcp.h>
#include <hbt/bt_classic_pbap.h>
#include <hbt/bt_ble_hid_device.h>
#include <hbt/bt_ble_gatt_server.h>
#include <hbt/bt_ble_advertising.h>
#include <hbt/bt_ble_conn.h>
#include <hbt/bt_hid_host.h>
#ifndef BT_USB_RECONNECT_TRACE_ENABLE
#define BT_USB_RECONNECT_TRACE_ENABLE 0
#endif
#ifndef USB_HOTPLUG_TRACE_ENABLE
#define USB_HOTPLUG_TRACE_ENABLE 0
#endif

int bt_ble_hid_reset(void);
#endif

#ifndef HUDI_HBT_USB_HID_TOUCH_TRACE
#define HUDI_HBT_USB_HID_TOUCH_TRACE 0
#endif
/* End-to-end Air/BLE touch debug: rate-limited NOTICE logs with [HID_TP_TRACE] prefix. */
#ifndef HUDI_HBT_USB_HID_TP_DEBUG
#define HUDI_HBT_USB_HID_TP_DEBUG 0
#endif
/*
 * Pair with apps-hcscreen CAST_HID_UNPAIR_ON_CAST_STOP.
 * 1: after hid_device_delete, wait for ACL down then wipe all bonds.
 * 0: original hid_device_delete (disconnect + delete current/last peer only).
 */
#ifndef HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
#define HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE 1
#endif

/* File-local log level remap:
 * - Enable remap to downgrade this file's NOTICE logs to INFO by default.
 * - Can be overridden at build time with:
 *   -DHUDI_HBT_USB_REMAP_NOTICE_TO_INFO=0
 *   -DHUDI_HBT_USB_NOTICE_LEVEL=HUDI_LL_NOTICE (or any other level)
 * NOTE:
 * - Do NOT redefine HUDI_LL_NOTICE itself; remap only at this file's hudi_log callsite.
 */
#ifndef HUDI_HBT_USB_REMAP_NOTICE_TO_INFO
#define HUDI_HBT_USB_REMAP_NOTICE_TO_INFO 0
#endif

#ifndef HUDI_HBT_USB_NOTICE_LEVEL
#define HUDI_HBT_USB_NOTICE_LEVEL HUDI_LL_INFO
#endif

#if HUDI_HBT_USB_REMAP_NOTICE_TO_INFO
#define HUDI_HBT_USB_LOG_LEVEL(_level) (((_level) == HUDI_LL_NOTICE) ? HUDI_HBT_USB_NOTICE_LEVEL : (_level))
#else
#define HUDI_HBT_USB_LOG_LEVEL(_level) (_level)
#endif

#ifdef hudi_log
#undef hudi_log
#endif
#define hudi_log(level, fmt, ...) \
    do { \
        hudi_log_level __hbt_usb_level = HUDI_HBT_USB_LOG_LEVEL(level); \
        if (__hbt_usb_level <= g_hudi_log_level) printf("[hudi][%d]" fmt, __LINE__, ##__VA_ARGS__); \
    } while (0)

typedef struct {
    hudi_bluetooth_instance_t *inst;
    bool adapter_enabled;
    bool ever_connected;
    bool profiles_inited;
#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    bt_addr_t last_peer;
#endif
} hudi_bluetooth_hbt_usb_ctx_t;

static hudi_bluetooth_hbt_usb_ctx_t g_bt_usb_ctx = { 0 };

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#define HUDI_HBT_USB_DEFAULT_COD 0x640420U /* Car audio style CoD used in hbt_tests enable flow */
/* After first profile registration, before caller sets scan mode (rf_apply order). */
#define HUDI_HBT_USB_PROFILES_INIT_DELAY_US (3 * 1000 * 1000)

void btif_dm_set_hudi_ble_only_skip_bredr_sdp(int enabled);
int btif_dm_get_hudi_ble_only_skip_bredr_sdp(void);
void btif_dm_set_profile_autorestore_default(int enabled);
int btif_dm_get_profile_autorestore_default(void);
void BleAdvertiserHciInterface_SetForceLegacyForTesting(bool enable);
void HciLayer_SetLocalBdaddrForTesting(const uint8_t *addr);

#ifndef HUDI_HBT_USB_MODE_CLASSIC_ONLY
#define HUDI_HBT_USB_MODE_CLASSIC_ONLY 0
#endif

#ifndef HUDI_HBT_USB_MODE_BLE_ONLY
#define HUDI_HBT_USB_MODE_BLE_ONLY 1
#endif

#ifndef HUDI_HBT_USB_MODE_DUAL
#define HUDI_HBT_USB_MODE_DUAL 0
#endif

#if ((HUDI_HBT_USB_MODE_CLASSIC_ONLY + HUDI_HBT_USB_MODE_BLE_ONLY + HUDI_HBT_USB_MODE_DUAL) != 1)
#error "Select exactly one HBT USB transport mode macro"
#endif

#if HUDI_HBT_USB_MODE_CLASSIC_ONLY
#define HUDI_HBT_USB_DEFAULT_TRANSPORT_MODE HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY
#elif HUDI_HBT_USB_MODE_BLE_ONLY
#define HUDI_HBT_USB_DEFAULT_TRANSPORT_MODE HUDI_BLUETOOTH_HBT_USB_TRANSPORT_BLE_ONLY
#elif HUDI_HBT_USB_MODE_DUAL
#define HUDI_HBT_USB_DEFAULT_TRANSPORT_MODE HUDI_BLUETOOTH_HBT_USB_TRANSPORT_DUAL
#endif

static hudi_bluetooth_hbt_usb_transport_mode_e g_hbt_usb_transport_mode =
    HUDI_HBT_USB_DEFAULT_TRANSPORT_MODE;
static int g_hbt_usb_saved_profile_autorestore_default = -1;
static int g_hbt_usb_saved_skip_bredr_sdp = -1;
static bool g_hbt_usb_ble_only_bonds_cleaned_after_on;
static bool g_hbt_usb_classic_only_ble_bonds_cleaned_after_on;
static bool g_hbt_usb_purge_peer_bond_busy;
/* Avoid Bond REMOVED -> delete -> DEV_UNPAIRED -> Bond REMOVED loops (HID leftovers). */
static bt_addr_t g_hbt_usb_purge_cooldown_addrs[4];
static int g_hbt_usb_purge_cooldown_count;
static uint32_t g_hbt_usb_purge_cooldown_ms[4];
#ifndef HUDI_HBT_USB_PURGE_COOLDOWN_MS
#define HUDI_HBT_USB_PURGE_COOLDOWN_MS 5000U
#endif

#define HUDI_HBT_USB_PUBLIC_ADDR_WAIT_MS 5000
#define HUDI_HBT_USB_PUBLIC_ADDR_POLL_MS 100

static const uint8_t g_hbt_usb_ble_only_fallback_public_addr[6] = {
    0x02, 0x48, 0x42, 0x54, 0x00, 0x03
};

/* Dual coexist: hbt_tests hudihid rf_on always sets force_legacy_adv=1 (even with classic_keep). */
static bool g_hbt_usb_dual_force_legacy_adv;

static bool _hbt_usb_mac_is_valid_unicast(const uint8_t addr[6])
{
    static const uint8_t zero[6] = { 0 };
    static const uint8_t bcast[6] = {
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff
    };

    return addr && memcmp(addr, zero, sizeof(zero)) != 0 &&
           memcmp(addr, bcast, sizeof(bcast)) != 0 &&
           (addr[0] & 0x01) == 0;
}

static int _hbt_usb_get_mac_addr_by_name(const char *ifname, uint8_t mac[6])
{
    int skfd;
    struct ifreq ifr;

    if (!ifname || !mac)
        return -1;

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
        return -1;

    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    ifr.ifr_name[IFNAMSIZ - 1] = '\0';

    if (ioctl(skfd, SIOCGIFHWADDR, &ifr) != 0) {
        close(skfd);
        return -1;
    }

    close(skfd);
    memcpy(mac, ifr.ifr_hwaddr.sa_data, 6);

    return _hbt_usb_mac_is_valid_unicast(mac) ? 0 : -1;
}

static int _hbt_usb_get_base_mac(uint8_t mac[6], const char **source)
{
    static const char *ifnames[] = {
        "wlan0",
        "wlan1",
        "p2p0",
        "eth0",
    };
    size_t i;

    for (i = 0; i < sizeof(ifnames) / sizeof(ifnames[0]); i++) {
        if (_hbt_usb_get_mac_addr_by_name(ifnames[i], mac) == 0) {
            if (source)
                *source = ifnames[i];
            return 0;
        }
    }

    if (source)
        *source = NULL;
    return -1;
}

static int _hbt_usb_wait_base_mac(uint8_t mac[6], const char **source, unsigned int *elapsed_ms)
{
    unsigned int waited_ms = 0;

    while (waited_ms <= HUDI_HBT_USB_PUBLIC_ADDR_WAIT_MS) {
        if (_hbt_usb_get_base_mac(mac, source) == 0) {
            if (elapsed_ms)
                *elapsed_ms = waited_ms;
            return 0;
        }

        if (waited_ms >= HUDI_HBT_USB_PUBLIC_ADDR_WAIT_MS)
            break;

        usleep(HUDI_HBT_USB_PUBLIC_ADDR_POLL_MS * 1000);
        waited_ms += HUDI_HBT_USB_PUBLIC_ADDR_POLL_MS;
    }

    if (elapsed_ms)
        *elapsed_ms = waited_ms;
    return -1;
}

static void _hbt_usb_make_public_bdaddr_from_mac(const uint8_t mac[6], uint8_t bdaddr[6])
{
    memcpy(bdaddr, mac, 6);
    bdaddr[0] &= 0xfc; /* public-style unicast address: clear multicast/local bits */
    bdaddr[4] += 1; 
    bdaddr[5] += 2;    /* keep BT address stable but different from Wi-Fi MAC */
    if (!_hbt_usb_mac_is_valid_unicast(bdaddr))
        memcpy(bdaddr, g_hbt_usb_ble_only_fallback_public_addr, 6);
}

static bool _hbt_usb_transport_classic_enabled(void)
{
    return g_hbt_usb_transport_mode == HUDI_BLUETOOTH_HBT_USB_TRANSPORT_DUAL ||
           g_hbt_usb_transport_mode == HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY;
}

static bool _hbt_usb_transport_ble_enabled(void)
{
    return g_hbt_usb_transport_mode == HUDI_BLUETOOTH_HBT_USB_TRANSPORT_DUAL ||
           g_hbt_usb_transport_mode == HUDI_BLUETOOTH_HBT_USB_TRANSPORT_BLE_ONLY;
}

static const char *_hbt_usb_transport_mode_name(void)
{
    switch (g_hbt_usb_transport_mode) {
    case HUDI_BLUETOOTH_HBT_USB_TRANSPORT_DUAL:
        return "dual";
    case HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY:
        return "classic_only";
    case HUDI_BLUETOOTH_HBT_USB_TRANSPORT_BLE_ONLY:
        return "ble_only";
    default:
        return "unknown";
    }
}

static bool _hbt_usb_ble_adv_dual_mode(void)
{
    return _hbt_usb_transport_classic_enabled() && _hbt_usb_transport_ble_enabled();
}

/*
 * hbt_tests: BleAdvertiserHciInterface_SetForceLegacyForTesting(true) on every hudihid rf_on,
 * including classic_keep+dual_flags. Product previously only did this in BLE-only, so dual used
 * extended ADV and iPhone often merged Classic+HID into one listing.
 */
static void _hbt_usb_dual_force_legacy_adv_apply(const char *caller_tag)
{
    const char *tag = caller_tag ? caller_tag : "dual_legacy_adv";

    if (!_hbt_usb_ble_adv_dual_mode())
        return;

    BleAdvertiserHciInterface_SetForceLegacyForTesting(true);
    g_hbt_usb_dual_force_legacy_adv = true;
}

static void _hbt_usb_dual_force_legacy_adv_restore(const char *caller_tag)
{
    const char *tag = caller_tag ? caller_tag : "dual_legacy_adv";

    if (!g_hbt_usb_dual_force_legacy_adv)
        return;

    BleAdvertiserHciInterface_SetForceLegacyForTesting(false);
    g_hbt_usb_dual_force_legacy_adv = false;
}

static void _hbt_usb_ble_only_compat_policy_apply(const char *caller_tag)
{
    const char *tag = caller_tag ? caller_tag : "ble_only_policy";

    if (_hbt_usb_transport_classic_enabled())
        return;

    if (g_hbt_usb_saved_profile_autorestore_default < 0)
        g_hbt_usb_saved_profile_autorestore_default = btif_dm_get_profile_autorestore_default();
    if (g_hbt_usb_saved_skip_bredr_sdp < 0)
        g_hbt_usb_saved_skip_bredr_sdp = btif_dm_get_hudi_ble_only_skip_bredr_sdp();

    btif_dm_set_profile_autorestore_default(0);
    btif_dm_set_hudi_ble_only_skip_bredr_sdp(1);
    BleAdvertiserHciInterface_SetForceLegacyForTesting(true);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: %s BLE-only compat policy apply autorestore=0 skip_bredr_sdp=%d->%d force_legacy_adv=1\n",
        tag, g_hbt_usb_saved_skip_bredr_sdp, btif_dm_get_hudi_ble_only_skip_bredr_sdp());
}

/*
 * hbt_tests: public_addr_set before enable so Classic ACL and BLE ADV share one public BD_ADDR.
 * Apply for BLE-only and dual; skip classic-only (no HID ADV identity to align).
 */
static void _hbt_usb_ble_only_apply_public_addr_for_pairing(const char *caller_tag)
{
    const char *tag = caller_tag ? caller_tag : "public_addr";
    const char *mac_source = NULL;
    uint8_t mac[6] = { 0 };
    uint8_t public_addr[6];
    unsigned int waited_ms = 0;
    const bool dual = _hbt_usb_ble_adv_dual_mode();

    if (!_hbt_usb_transport_ble_enabled())
        return;
    if (_hbt_usb_transport_classic_enabled() && !dual)
        return;

    if (_hbt_usb_wait_base_mac(mac, &mac_source, &waited_ms) == 0) {
        _hbt_usb_make_public_bdaddr_from_mac(mac, public_addr);
    } else {
        memcpy(public_addr, g_hbt_usb_ble_only_fallback_public_addr, sizeof(public_addr));
    }

    HciLayer_SetLocalBdaddrForTesting(public_addr);
}

static void _hbt_usb_ble_only_delete_restored_ble_bonds_after_on(const char *caller_tag)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int status;
    int removed = 0;
    int failed = 0;
    int i;
    const char *tag = caller_tag ? caller_tag : "ble_only_bond_cleanup";

    if (_hbt_usb_transport_classic_enabled() || g_hbt_usb_ble_only_bonds_cleaned_after_on)
        return;

    g_hbt_usb_ble_only_bonds_cleaned_after_on = true;
    status = bt_device_get_bonded_devices(list, &count);
    if (status != BT_STATUS_SUCCESS) {
        return;
    }
    if (count <= 0) {
        return;
    }

    for (i = 0; i < count; i++) {
        char addr_str[BT_ADDR_STR_LEN];

        if (list[i].type != BT_DEVICE_TYPE_BLE && list[i].type != BT_DEVICE_TYPE_DUAL)
            continue;

        bt_addr_to_string(&list[i].addr, addr_str);
        status = bt_device_delete_bonded_device(&list[i].addr);
        if (status == BT_STATUS_SUCCESS || status == BT_STATUS_BOND_NOT_FOUND) {
            removed++;
        } else {
            failed++;
        }
    }
}

/*
 * Classic-only: drop leftover BLE bonds from previous dual/BLE runs so NV keeps
 * at most classic peers (single-bond then prunes to one phone).
 */
static void _hbt_usb_classic_only_delete_restored_ble_bonds_after_on(const char *caller_tag)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int status;
    int removed = 0;
    int failed = 0;
    int i;
    const char *tag = caller_tag ? caller_tag : "classic_only_bond_cleanup";

    if (!_hbt_usb_transport_classic_enabled() || _hbt_usb_transport_ble_enabled() ||
        g_hbt_usb_classic_only_ble_bonds_cleaned_after_on)
        return;

    g_hbt_usb_classic_only_ble_bonds_cleaned_after_on = true;
    status = bt_device_get_bonded_devices(list, &count);
    if (status != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING,
            "hbt_usb: %s classic-only post-ON get bonded devices failed: %d\n", tag, status);
        return;
    }
    if (count <= 0) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: %s classic-only post-ON no restored bonds\n", tag);
        return;
    }

    for (i = 0; i < count; i++) {
        char addr_str[BT_ADDR_STR_LEN];

        if (list[i].type != BT_DEVICE_TYPE_BLE)
            continue;

        bt_addr_to_string(&list[i].addr, addr_str);
        status = bt_device_delete_bonded_device(&list[i].addr);
        if (status == BT_STATUS_SUCCESS || status == BT_STATUS_BOND_NOT_FOUND) {
            removed++;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: %s classic-only removed leftover BLE bond %s name=%s ret=%d\n",
                tag, addr_str, list[i].name[0] ? list[i].name : "(none)", status);
        } else {
            failed++;
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb: %s classic-only remove leftover BLE bond %s failed: %d\n",
                tag, addr_str, status);
        }
    }

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: %s classic-only post-ON BLE leftover cleanup done total=%d removed=%d failed=%d\n",
        tag, count, removed, failed);
}

static void _hbt_usb_ble_only_compat_policy_restore(const char *caller_tag)
{
    const char *tag = caller_tag ? caller_tag : "ble_only_policy";

    if (g_hbt_usb_saved_skip_bredr_sdp >= 0) {
        btif_dm_set_hudi_ble_only_skip_bredr_sdp(g_hbt_usb_saved_skip_bredr_sdp);
        BleAdvertiserHciInterface_SetForceLegacyForTesting(false);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: %s BLE-only compat policy restore skip_bredr_sdp=%d force_legacy_adv=0\n",
            tag, g_hbt_usb_saved_skip_bredr_sdp);
        g_hbt_usb_saved_skip_bredr_sdp = -1;
    } else if (!_hbt_usb_transport_classic_enabled()) {
        btif_dm_set_hudi_ble_only_skip_bredr_sdp(0);
        BleAdvertiserHciInterface_SetForceLegacyForTesting(false);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: %s BLE-only compat policy restore skip_bredr_sdp=0 force_legacy_adv=0 (fallback)\n",
            tag);
    }

    if (g_hbt_usb_saved_profile_autorestore_default >= 0) {
        btif_dm_set_profile_autorestore_default(g_hbt_usb_saved_profile_autorestore_default);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: %s BLE-only compat policy restore profile_autorestore=%d\n",
            tag, g_hbt_usb_saved_profile_autorestore_default);
        g_hbt_usb_saved_profile_autorestore_default = -1;
    }
}

static uint8_t _hbt_usb_ble_adv_flags(void)
{
    return _hbt_usb_ble_adv_dual_mode() ? 0x1AU : 0x06U;
}

static uint16_t _hbt_usb_hid_appearance_from_disc_type(hudi_bluetooth_hid_disc_type_e disc_type)
{
    switch (disc_type) {
    case HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE:
        return 0x03C2; /* Mouse */
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI:
        return 0x03C2; /* Touchpad 0x03C9*/
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE:
    default:
        return 0x03C1; /* Keyboard, preferred by iPhone for text input */
    }
}

static uint8_t _hbt_usb_hid_input_report_id_from_disc_type(hudi_bluetooth_hid_disc_type_e disc_type)
{
    switch (disc_type) {
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE:
        return 0x01; /* Built-in combo map: keyboard input report */
    case HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI:
        return 0x00; /* Single-report maps have no Report ID */
    default:
        return 0xff; /* Let HOGP derive from Report Map */
    }
}

static bool _hbt_usb_hid_disc_type_is_tp(hudi_bluetooth_hid_disc_type_e disc_type)
{
    return disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE ||
           disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL ||
           disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP ||
           disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI;
}

static void _hbt_usb_ble_adv_append_hid_fields(uint8_t *adv_data, uint8_t *adv_len, uint8_t adv_size,
    hudi_bluetooth_hid_disc_type_e disc_type)
{
    uint16_t appearance;

    if (!adv_data || !adv_len)
        return;

    if ((uint8_t)(*adv_len + 4U) <= adv_size) {
        adv_data[(*adv_len)++] = 0x03;
        adv_data[(*adv_len)++] = 0x03;
        adv_data[(*adv_len)++] = 0x12;
        adv_data[(*adv_len)++] = 0x18; /* Complete 16-bit UUID: HID Service 0x1812 */
    }

    if ((uint8_t)(*adv_len + 4U) <= adv_size) {
        appearance = _hbt_usb_hid_appearance_from_disc_type(disc_type);
        adv_data[(*adv_len)++] = 0x03;
        adv_data[(*adv_len)++] = 0x19;
        adv_data[(*adv_len)++] = (uint8_t)(appearance & 0xff);
        adv_data[(*adv_len)++] = (uint8_t)((appearance >> 8) & 0xff);
    }
}

static void _hbt_usb_log_ble_adv_payload(const char *label, const uint8_t *data, size_t len)
{
    char hex[3 * 31 + 1];
    size_t p = 0;
    size_t i;

    if (!label || !data)
        return;

    if (len > 31U)
        len = 31U;
    for (i = 0; i < len && p + 4U < sizeof(hex); i++)
        p += (size_t)snprintf(hex + p, sizeof(hex) - p, "%02X ", (unsigned)data[i]);
    if (p > 0U)
        hex[p - 1U] = '\0';
    else
        hex[0] = '\0';

    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: %s len=%u data=%s\n",
        label, (unsigned)len, hex);
}

static uint64_t _hbt_usb_trace_ms(void);
static void _hbt_usb_deattach_trace(const char *step);

/* BLE HID state (main.c Hudihid* parity) ??must precede adv lifecycle helpers below. */
/* BLE-only default keyboard until hccast_hid_desc_get provides real TP Report Map. */
static hudi_bluetooth_hid_disc_type_e g_hbt_usb_hid_disc_type = HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI;
static hudi_bluetooth_hid_device_status_e g_hbt_usb_hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
static bool g_hbt_usb_hid_inited;
static char g_hbt_usb_hid_name[32] = "HBT_HID";
static bt_addr_t g_hbt_usb_hid_peer_addr;
static bool g_hbt_usb_hid_peer_valid;
static char g_hbt_usb_hid_peer_name[128];
static bool g_hbt_usb_hid_peer_info_logged;
static bool g_hbt_usb_hid_peer_name_req;
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
static bool g_hbt_usb_hid_unpair_pending;
static bt_addr_t g_hbt_usb_hid_unpair_addr;
#endif
static bool g_hbt_usb_hid_adv_paused_for_connection;
static bool g_hbt_usb_hid_adv_restore_scheduled;
static bool g_hbt_usb_ble_conn_paired;
static bool g_hbt_usb_hid_ble_gatt_active;
static bt_addr_t g_hbt_usb_hid_ble_gatt_addr;
static bool g_hbt_usb_hid_activity_seen;
static bool g_hbt_usb_hid_classic_acl_valid;
static bt_addr_t g_hbt_usb_hid_classic_acl_addr;
static bool g_hbt_usb_hid_canonical_classic_valid;
static bt_addr_t g_hbt_usb_hid_canonical_classic_addr;
static bool g_hbt_usb_hid_classic_resume_pending;

/* main.c HUDIHID_IOS_* coexist Classic local-fallback (must precede adv lifecycle helpers) */
#ifndef HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS
#define HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS 5000
#endif
#ifndef HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS
#define HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS 14000
#endif
#ifndef HUDI_HBT_USB_IOS_CLASSIC_ACL_STABLE_DELAY_MS
#define HUDI_HBT_USB_IOS_CLASSIC_ACL_STABLE_DELAY_MS 1500
#endif
#ifndef HUDI_HBT_USB_IOS_BONDED_RECONNECT_SETTLE_TIMEOUT_MS
#define HUDI_HBT_USB_IOS_BONDED_RECONNECT_SETTLE_TIMEOUT_MS 1200
#endif
#ifndef HUDI_HBT_USB_IOS_BONDED_RECONNECT_MEDIA_DELAY_MS
#define HUDI_HBT_USB_IOS_BONDED_RECONNECT_MEDIA_DELAY_MS 800
#endif
#ifndef HUDI_HBT_USB_IOS_BONDED_RECONNECT_HFP_DELAY_MS
#define HUDI_HBT_USB_IOS_BONDED_RECONNECT_HFP_DELAY_MS 3000
#endif
#ifndef HUDI_HBT_USB_CLASSIC_PROFILE_FALLBACK
#define HUDI_HBT_USB_CLASSIC_PROFILE_FALLBACK 1
#endif

static bool g_hbt_usb_classic_profile_fallback = !!HUDI_HBT_USB_CLASSIC_PROFILE_FALLBACK;
static bool g_hbt_usb_classic_profile_connect_deferred;
static bool g_hbt_usb_classic_profile_connect_deferred_by_hid;
static bool g_hbt_usb_hid_ble_activity_resume_triggered;
/*
 * Dual BLE-first first-pair (iPhone often connects HID before Classic). CTKD may create a
 * Classic bond mid-session; that must NOT be treated as bonded-BLE-reconnect (1200/800ms).
 * Cleared on Classic-first ACL, Classic media up, BLE disconnect, or HID reset.
 */
static bool g_hbt_usb_ble_first_pair_session;

int btif_dm_get_hudihid_ios_coexist(void);
static bool _hbt_usb_hudihid_ios_coexist_enabled(void);
static bool _hbt_usb_should_gate_classic_for_ble_window(void);
static bool _hbt_usb_should_hold_classic_fallback(const bt_addr_t *classic_addr);
static int _hbt_usb_get_ble_settle_timeout_ms(void);
static void _hbt_usb_get_classic_fallback_delays(bool bonded_ble_reconnect, int *media_delay_ms,
    int *hfp_delay_ms);
static bool _hbt_usb_is_bonded_ble_reconnect_context(bt_addr_t *out_classic_addr);

/* True when TP* disc_type fell back to builtin mouse Report Map (align adv appearance with GATT). */
static bool g_hbt_usb_hid_builtin_mouse_fallback;
/* main.c HudihidStartBleAdvertisingForHid k_slave_conn_range_compat: AD 0x12, 0x09/0x09 = 11.25ms.
 * AIC often rejects 7.5ms post-connect param updates; phone reads PPC from scan_rsp. */
static const uint8_t g_hbt_usb_hid_slave_conn_range_compat[4] = { 0x09, 0x00, 0x09, 0x00 };
static const uint8_t g_hbt_usb_hid_tx_power_0dbm[1] = { 0x00 };

#ifndef HUDI_HBT_USB_POST_USB_RECONNECT_QUIESCE_MS
#define HUDI_HBT_USB_POST_USB_RECONNECT_QUIESCE_MS 2000
#endif
#ifndef HUDI_HBT_USB_BLE_ONLY_POST_USB_QUIESCE_MS
#define HUDI_HBT_USB_BLE_ONLY_POST_USB_QUIESCE_MS 500
#endif
#ifndef HUDI_HBT_USB_HID_ADV_RESTORE_DELAY_US
#define HUDI_HBT_USB_HID_ADV_RESTORE_DELAY_US 400000
#endif
#ifndef HUDI_HBT_USB_FIRST_PAIR_HID_ATTACH_GRACE_MS
#define HUDI_HBT_USB_FIRST_PAIR_HID_ATTACH_GRACE_MS 15000
#endif
#ifndef HUDI_HBT_USB_FIRST_PAIR_HID_POLL_MS
#define HUDI_HBT_USB_FIRST_PAIR_HID_POLL_MS 300
#endif
#ifndef HUDI_HBT_USB_HID_ADV_INTERVAL_MIN
#define HUDI_HBT_USB_HID_ADV_INTERVAL_MIN 80
#endif
#ifndef HUDI_HBT_USB_HID_ADV_INTERVAL_MAX
#define HUDI_HBT_USB_HID_ADV_INTERVAL_MAX 160
#endif
#ifndef HUDI_HBT_USB_HID_ADV_PRESTART_DELAY_US
#define HUDI_HBT_USB_HID_ADV_PRESTART_DELAY_US 20000
#endif
/*
 * Single-bond policy: keep at most one phone bond in NV (+ one autoreconnect entry).
 * 1 = new pairing replaces old; boot prunes extras. 0 = keep all bonded devices.
 * Runtime override: hudi_bluetooth_hbt_usb_single_bond_set().
 */
#ifndef HUDI_HBT_USB_SINGLE_BOND_DEFAULT
#define HUDI_HBT_USB_SINGLE_BOND_DEFAULT 1
#endif
#ifndef HUDI_HBT_USB_SINGLE_BOND_BOOT_DELAY_MS
#define HUDI_HBT_USB_SINGLE_BOND_BOOT_DELAY_MS 1500
#endif
#define HUDI_HBT_USB_SINGLE_BOND_KEEPER_FILE "hbt_usb_single_bond_keeper"
static bool g_hbt_usb_post_usb_reconnect_quiesce;
static bool g_hbt_usb_deattach_in_progress;
/* Set by USB DISCONNECT / attach_abort while attach waits for BT_STATE_ON (else 65s). */
static volatile bool g_hbt_usb_attach_abort;
static bool g_hbt_usb_hid_rf_on_adv_retry_pending;
static unsigned g_hbt_usb_hid_rf_on_adv_retry_gen;
static bool g_hbt_usb_wait_hid_attach_after_pair;
static unsigned g_hbt_usb_first_pair_poll_gen;
static bt_addr_t g_hbt_usb_first_pair_poll_addr;
static bool g_hbt_usb_single_bond_enabled = (HUDI_HBT_USB_SINGLE_BOND_DEFAULT != 0);
static bool g_hbt_usb_single_bond_boot_thread_armed;
static bt_addr_t g_hbt_usb_single_bond_nv_keeper;
static bool g_hbt_usb_single_bond_nv_keeper_valid;

#define HUDI_HBT_USB_HID_ADV_RESTORE_MAX_RETRY 3

static void _hbt_usb_request_hid_status_notify_async(hudi_bluetooth_hid_device_status_e status);
static void _hudi_bluetooth_on_ble_adv_state_changed(bool advertising);
static bool _hbt_usb_wait_adapter_enabled(int timeout_ms);
static void _hbt_usb_schedule_hid_adv_retry(const char *reason);
#if HUDI_HBT_USB_HID_TP_DEBUG
static void _hbt_usb_hid_trace_connected_gate(const char *caller);
static void _hbt_usb_hid_tp_trace_blocked(const char *reason, const char *detail);
#endif

/* Profile used for Appearance/CoD/ADV (align with resolved Report Map when TP falls back). */
static hudi_bluetooth_hid_disc_type_e _hbt_usb_hid_effective_disc_type(void)
{
    if (g_hbt_usb_hid_builtin_mouse_fallback)
        return HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE;
    return g_hbt_usb_hid_disc_type;
}

static uint32_t _hbt_usb_hid_cod_from_disc_type(hudi_bluetooth_hid_disc_type_e disc_type)
{
    switch (disc_type) {
    case HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI:
        return 0x000580U;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY:
        return 0x000540U;
    default:
        return 0x0005C0U;
    }
}

static void _hbt_usb_hid_apply_appearance_and_cod(const char *caller_tag)
{
    hudi_bluetooth_hid_disc_type_e disc = _hbt_usb_hid_effective_disc_type();
    /*
     * Appearance follows configured disc_type for TP*: even if Report Map fell back to
     * builtin mouse, keep Keyboard appearance so iPhone still offers Input device / touch.
     */
    uint16_t appearance = _hbt_usb_hid_disc_type_is_tp(g_hbt_usb_hid_disc_type)
        ? _hbt_usb_hid_appearance_from_disc_type(g_hbt_usb_hid_disc_type)
        : _hbt_usb_hid_appearance_from_disc_type(disc);
    uint32_t cod = _hbt_usb_hid_cod_from_disc_type(disc);
    int app_st = bt_adapter_set_appearance(appearance);
    int cod_st = BT_STATUS_SUCCESS;
    const char *tag = caller_tag ? caller_tag : "profile";

    if (!_hbt_usb_transport_classic_enabled())
        cod_st = bt_adapter_set_cod(cod);

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: %s appearance=0x%04x cod=0x%06x disc=%d effective=%d mouse_fallback=%d app_st=%d cod_st=%d\n",
        tag, appearance, (unsigned)(cod & 0xFFFFFFU), (int)g_hbt_usb_hid_disc_type, (int)disc,
        (int)g_hbt_usb_hid_builtin_mouse_fallback, app_st, cod_st);
}

static bool _hbt_usb_hid_append_ad_field(uint8_t *buf, uint8_t *buf_len, uint8_t type,
    const uint8_t *data, uint8_t data_len)
{
    if (!buf || !buf_len || !data || data_len == 0)
        return false;
    if ((uint8_t)(*buf_len + 2U + data_len) > 31U)
        return false;
    buf[(*buf_len)++] = (uint8_t)(data_len + 1U);
    buf[(*buf_len)++] = type;
    memcpy(&buf[*buf_len], data, data_len);
    *buf_len = (uint8_t)(*buf_len + data_len);
    return true;
}

static int _hbt_usb_hid_set_scan_rsp_slave_conn_range_compat(const char *adv_name,
    bool complete_name_in_adv)
{
    uint8_t scan_rsp[31];
    uint8_t scan_rsp_len = 0;
    uint8_t uuid16_list[2] = { 0x12, 0x18 };
    size_t name_len;
    int status;

    if (complete_name_in_adv) {
        (void)_hbt_usb_hid_append_ad_field(scan_rsp, &scan_rsp_len, 0x03, uuid16_list,
            sizeof(uuid16_list));
    } else if (adv_name && adv_name[0] != '\0') {
        name_len = strnlen(adv_name, 20);
        if (name_len > 0) {
            (void)_hbt_usb_hid_append_ad_field(scan_rsp, &scan_rsp_len, 0x09,
                (const uint8_t *)adv_name, (uint8_t)name_len);
        }
    }

    if (!_hbt_usb_hid_append_ad_field(scan_rsp, &scan_rsp_len, 0x12,
            g_hbt_usb_hid_slave_conn_range_compat,
            sizeof(g_hbt_usb_hid_slave_conn_range_compat)))
        return BT_STATUS_NOMEM;
    (void)_hbt_usb_hid_append_ad_field(scan_rsp, &scan_rsp_len, 0x0A, g_hbt_usb_hid_tx_power_0dbm,
        sizeof(g_hbt_usb_hid_tx_power_0dbm));

    status = bt_ble_set_scan_rsp_data(scan_rsp, scan_rsp_len);
    if (status == BT_STATUS_SUCCESS)
        _hbt_usb_log_ble_adv_payload("scan rsp (slave conn range compat)", scan_rsp, scan_rsp_len);
    return status;
}

static void _hbt_usb_hid_resolve_adv_name(char *adv_name, size_t adv_name_size)
{
    size_t base_len;

    if (!adv_name || adv_name_size == 0)
        return;

    adv_name[0] = '\0';
    base_len = strnlen(g_hbt_usb_hid_name, sizeof(g_hbt_usb_hid_name));
    if (base_len > 0) {
        (void)snprintf(adv_name, adv_name_size, "%.*s", (int)base_len, g_hbt_usb_hid_name);
        return;
    }

    if (bt_adapter_get_name(adv_name, adv_name_size) != BT_STATUS_SUCCESS || adv_name[0] == '\0')
        (void)snprintf(adv_name, adv_name_size, "HBT_USB-BLE");
}

static bool _hbt_usb_hid_build_adv_payload(hudi_bluetooth_hid_disc_type_e disc_type,
    const char *adv_name, uint8_t *adv_data, uint8_t *adv_len, uint8_t *scan_rsp,
    uint8_t *scan_rsp_len)
{
    const uint8_t flags = _hbt_usb_ble_adv_flags();
    uint8_t uuid16_list[2] = { 0x12, 0x18 };
    /* TP* always Keyboard ADV appearance even if effective disc fell back to mouse. */
    uint16_t appearance = _hbt_usb_hid_disc_type_is_tp(g_hbt_usb_hid_disc_type)
        ? _hbt_usb_hid_appearance_from_disc_type(g_hbt_usb_hid_disc_type)
        : _hbt_usb_hid_appearance_from_disc_type(disc_type);
    uint8_t app_field[2] = {
        (uint8_t)(appearance & 0xff),
        (uint8_t)((appearance >> 8) & 0xff),
    };
    size_t name_len;
    bool complete_name_in_adv = false;

    if (!adv_data || !adv_len || !scan_rsp || !scan_rsp_len || !adv_name)
        return false;

    *adv_len = 0;
    *scan_rsp_len = 0;
    name_len = strnlen(adv_name, 20);

    if (!_hbt_usb_hid_append_ad_field(adv_data, adv_len, 0x01, &flags, 1))
        return false;
    if (!_hbt_usb_hid_append_ad_field(adv_data, adv_len, 0x03, uuid16_list, sizeof(uuid16_list)))
        return false;
    if (!_hbt_usb_hid_append_ad_field(adv_data, adv_len, 0x19, app_field, sizeof(app_field)))
        return false;

    if (name_len > 0 && (size_t)(*adv_len) + 2U + name_len <= 31U) {
        if (_hbt_usb_hid_append_ad_field(adv_data, adv_len, 0x09, (const uint8_t *)adv_name,
                (uint8_t)name_len))
            complete_name_in_adv = true;
    }

    if (complete_name_in_adv) {
        (void)_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x03, uuid16_list,
            sizeof(uuid16_list));
        (void)_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x19, app_field,
            sizeof(app_field));
    } else if (name_len > 0) {
        (void)_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x09, (const uint8_t *)adv_name,
            (uint8_t)name_len);
        (void)_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x19, app_field,
            sizeof(app_field));
    } else {
        (void)_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x19, app_field,
            sizeof(app_field));
    }
    if (!_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x12,
            g_hbt_usb_hid_slave_conn_range_compat,
            sizeof(g_hbt_usb_hid_slave_conn_range_compat)))
        return false;
    (void)_hbt_usb_hid_append_ad_field(scan_rsp, scan_rsp_len, 0x0A, g_hbt_usb_hid_tx_power_0dbm,
        sizeof(g_hbt_usb_hid_tx_power_0dbm));

    return true;
}

static bool _hbt_usb_hid_owns_ble_advertising(void)
{
    return g_hbt_usb_hid_inited && _hbt_usb_transport_ble_enabled();
}

static void _hbt_usb_hid_reset_adv_lifecycle_state(void)
{
    g_hbt_usb_hid_adv_paused_for_connection = false;
    g_hbt_usb_hid_adv_restore_scheduled = false;
    g_hbt_usb_ble_conn_paired = false;
    g_hbt_usb_hid_ble_gatt_active = false;
    g_hbt_usb_hid_builtin_mouse_fallback = false;
    memset(&g_hbt_usb_hid_ble_gatt_addr, 0, sizeof(g_hbt_usb_hid_ble_gatt_addr));
    g_hbt_usb_hid_activity_seen = false;
    g_hbt_usb_hid_classic_resume_pending = false;
    g_hbt_usb_classic_profile_connect_deferred = false;
    g_hbt_usb_classic_profile_connect_deferred_by_hid = false;
    g_hbt_usb_hid_ble_activity_resume_triggered = false;
    g_hbt_usb_ble_first_pair_session = false;
    g_hbt_usb_wait_hid_attach_after_pair = false;
    g_hbt_usb_first_pair_poll_gen++;
    g_hbt_usb_post_usb_reconnect_quiesce = true;
    g_hbt_usb_hid_rf_on_adv_retry_pending = false;
    g_hbt_usb_hid_rf_on_adv_retry_gen++;
}

static int _hbt_usb_hid_start_ble_advertising_for_hid_ex(hudi_bluetooth_hid_disc_type_e disc_type,
    bool allow_while_paused)
{
    char adv_name[32];
    uint8_t adv_data[31];
    uint8_t adv_len = 0;
    uint8_t scan_rsp[31];
    uint8_t scan_rsp_len = 0;
    bt_ble_adv_params_t adv_params;
    bt_ble_adv_callbacks_t adv_callbacks;
    int status;
    int adv_try;

#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    /*
     * Dual/coexist (hbt_tests classic_keep+dual_flags=1): keep Classic discoverable and
     * start BLE HID ADV immediately so iPhone can find HID. Only non-dual paths wait for
     * Classic ACL/audio. BLE-only never sets waiting_classic.
     */
    if (_hbt_usb_transport_classic_enabled() && g_hbt_usb_ble_attach_adv_waiting_classic &&
        !_hbt_usb_ble_adv_dual_mode()) {
        return BT_STATUS_SUCCESS;
    }
    if (g_hbt_usb_ble_attach_adv_waiting_classic && _hbt_usb_ble_adv_dual_mode()) {
        g_hbt_usb_ble_attach_adv_waiting_classic = false;
    }
#endif

    if (g_hbt_usb_deattach_in_progress) {
        return BT_STATUS_UNSUPPORTED;
    }

    /*
     * Never stop/restart ADV while GATT is active (dual CTKD/Classic ACL race).
     * While ADV is paused for a connection, only disconnect-restore may restart it
     * (allow_while_paused=1). Dual Classic-window / hid_rf_on / retry keep 0 so they
     * cannot fight the live LE link ? same dual protection as before.
     */
    if (g_hbt_usb_hid_ble_gatt_active) {
        return BT_STATUS_SUCCESS;
    }
    if (g_hbt_usb_hid_adv_paused_for_connection && !allow_while_paused) {
        return BT_STATUS_SUCCESS;
    }

    _hbt_usb_dual_force_legacy_adv_apply("hid_adv");

    (void)bt_ble_stop_advertising();

    if (!_hbt_usb_wait_adapter_enabled(5000)) {
        return BT_STATUS_NOT_READY;
    }

    if (!_hbt_usb_transport_classic_enabled())
        (void)bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);

    _hbt_usb_hid_apply_appearance_and_cod("hid_adv");
    usleep(HUDI_HBT_USB_HID_ADV_PRESTART_DELAY_US);

    _hbt_usb_hid_resolve_adv_name(adv_name, sizeof(adv_name));
    if (!_hbt_usb_hid_build_adv_payload(_hbt_usb_hid_effective_disc_type(), adv_name, adv_data,
            &adv_len, scan_rsp, &scan_rsp_len)) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb hid adv: build payload failed\n");
        return BT_STATUS_NOMEM;
    }

    bt_ble_set_adv_flags_dual_mode(_hbt_usb_ble_adv_dual_mode());
    status = bt_ble_set_adv_data(adv_data, adv_len);
    if (status != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: set_adv_data failed: %d\n", status);
        return status;
    }
    _hbt_usb_log_ble_adv_payload("adv payload", adv_data, adv_len);

    status = bt_ble_set_scan_rsp_data(scan_rsp, scan_rsp_len);
    if (status != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: set_scan_rsp_data failed: %d\n", status);
        return status;
    }
    _hbt_usb_log_ble_adv_payload("scan rsp payload", scan_rsp, scan_rsp_len);

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.adv_interval_min = HUDI_HBT_USB_HID_ADV_INTERVAL_MIN;
    adv_params.adv_interval_max = HUDI_HBT_USB_HID_ADV_INTERVAL_MAX;
    adv_params.adv_type = 0;
    adv_params.own_addr_type = 0;
    adv_params.channel_map = 0x07;
    adv_params.adv_filter_policy = 0;
    memset(&adv_callbacks, 0, sizeof(adv_callbacks));
    adv_callbacks.on_adv_state_changed = _hudi_bluetooth_on_ble_adv_state_changed;

    status = BT_STATUS_FAIL;
    for (adv_try = 0; adv_try < 5; adv_try++) {
        static const unsigned adv_retry_delay_ms[] = { 0, 300, 800, 1500, 2500 };

        if (adv_try > 0) {
            if (!_hbt_usb_wait_adapter_enabled(3000)) {
                hudi_log(HUDI_LL_WARNING,
                    "hbt_usb hid adv: adapter lost before retry %d\n", adv_try);
                break;
            }
            usleep((useconds_t)adv_retry_delay_ms[adv_try] * 1000U);
        }
        status = bt_ble_start_advertising(&adv_params, &adv_callbacks);
        if (status == BT_STATUS_SUCCESS)
            break;
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: start try %d failed: %d\n", adv_try + 1, status);
    }
    if (status != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: start_advertising failed: %d\n", status);
        _hbt_usb_schedule_hid_adv_retry("start_advertising");
        return status;
    }

    (void)bt_ble_set_adv_data(adv_data, adv_len);
    (void)bt_ble_set_scan_rsp_data(scan_rsp, scan_rsp_len);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb hid adv: on name=\"%s\" flags=0x%02X slave_conn_range_compat=9/9 disc_type=%d\n",
        adv_name, (unsigned)adv_data[2], (int)disc_type);
    return BT_STATUS_SUCCESS;
}

/* Default callers (hid_rf_on / dual Classic window / retry): never fight paused connection ADV. */
static int _hbt_usb_hid_start_ble_advertising_for_hid(hudi_bluetooth_hid_disc_type_e disc_type)
{
    return _hbt_usb_hid_start_ble_advertising_for_hid_ex(disc_type, false);
}

static void *_hbt_usb_hid_stop_adv_thread(void *arg)
{
    bt_addr_t *addr = (bt_addr_t *)arg;
    char addr_str[BT_ADDR_STR_LEN];
    bool adv_on = false;
    int status;

    if (!addr)
        return NULL;

    usleep(1000);
    bt_addr_to_string(addr, addr_str);
    if (!g_hbt_usb_hid_adv_paused_for_connection || !g_hbt_usb_hid_ble_gatt_active) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid adv: async stop skipped %s paused=%d gatt_active=%d\n",
            addr_str, (int)g_hbt_usb_hid_adv_paused_for_connection,
            (int)g_hbt_usb_hid_ble_gatt_active);
        free(addr);
        return NULL;
    }
    if (!_hbt_usb_hid_owns_ble_advertising()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: async stop skipped %s (owner inactive)\n",
            addr_str);
        free(addr);
        return NULL;
    }
    if (bt_ble_is_advertising(&adv_on) == BT_STATUS_SUCCESS && !adv_on) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: async stop skipped %s (already stopped)\n",
            addr_str);
        free(addr);
        return NULL;
    }

    status = bt_ble_stop_advertising();
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: async stop after connect %s status=%d\n",
        addr_str, status);
    free(addr);
    return NULL;
}

static void *_hbt_usb_hid_restore_adv_thread(void *arg)
{
    bt_addr_t *addr = (bt_addr_t *)arg;
    char addr_str[BT_ADDR_STR_LEN];
    bool adv_on = false;
    int status = BT_STATUS_FAIL;
    int attempt;

    if (!addr)
        return NULL;

    usleep(HUDI_HBT_USB_HID_ADV_RESTORE_DELAY_US);
    bt_addr_to_string(addr, addr_str);

    if (!g_hbt_usb_hid_adv_paused_for_connection) {
        g_hbt_usb_hid_adv_restore_scheduled = false;
        free(addr);
        return NULL;
    }
    if (!_hbt_usb_hid_owns_ble_advertising()) {
        g_hbt_usb_hid_adv_paused_for_connection = false;
        g_hbt_usb_hid_adv_restore_scheduled = false;
        free(addr);
        return NULL;
    }
    if (g_hbt_usb_hid_ble_gatt_active) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: restore skipped %s (reconnected)\n", addr_str);
        g_hbt_usb_hid_adv_restore_scheduled = false;
        free(addr);
        return NULL;
    }
    if (bt_ble_is_advertising(&adv_on) == BT_STATUS_SUCCESS && adv_on) {
        g_hbt_usb_hid_adv_paused_for_connection = false;
        g_hbt_usb_hid_adv_restore_scheduled = false;
        free(addr);
        return NULL;
    }

    for (attempt = 0; attempt < HUDI_HBT_USB_HID_ADV_RESTORE_MAX_RETRY; attempt++) {
        if (attempt > 0) {
            (void)bt_ble_reset_advertiser();
            usleep((useconds_t)(500000 * attempt));
        }
        status = _hbt_usb_hid_start_ble_advertising_for_hid_ex(g_hbt_usb_hid_disc_type, true);
        if (status == BT_STATUS_SUCCESS)
            break;
    }

    if (status == BT_STATUS_SUCCESS)
        g_hbt_usb_hid_adv_paused_for_connection = false;
    g_hbt_usb_hid_adv_restore_scheduled = false;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: restore after disconnect %s status=%d\n",
        addr_str, status);
    free(addr);
    return NULL;
}

static void _hbt_usb_hid_stop_advertising_after_ble_connect(const bt_addr_t *addr)
{
    bt_addr_t *thread_addr;
    pthread_t tid;
    pthread_attr_t attr;
    char addr_str[BT_ADDR_STR_LEN];
    bool adv_on = false;

    if (!addr || !_hbt_usb_hid_owns_ble_advertising())
        return;

    bt_addr_to_string(addr, addr_str);
    if (bt_ble_is_advertising(&adv_on) == BT_STATUS_SUCCESS && !adv_on) {
        g_hbt_usb_hid_adv_paused_for_connection = true;
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid adv: connected %s, advertising already stopped\n", addr_str);
        return;
    }

    g_hbt_usb_hid_adv_paused_for_connection = true;
    thread_addr = (bt_addr_t *)calloc(1, sizeof(*thread_addr));
    if (!thread_addr) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: async stop alloc failed %s\n", addr_str);
        return;
    }
    *thread_addr = *addr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_hid_stop_adv_thread, thread_addr) != 0) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: async stop thread failed %s\n", addr_str);
        free(thread_addr);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: scheduled async stop for %s\n", addr_str);
    }
    pthread_attr_destroy(&attr);
}

static void _hbt_usb_hid_restore_advertising_after_ble_disconnect(const bt_addr_t *addr)
{
    bt_addr_t *thread_addr;
    pthread_t tid;
    pthread_attr_t attr;
    char addr_str[BT_ADDR_STR_LEN];
    bool adv_on = false;

    if (!addr || !g_hbt_usb_hid_adv_paused_for_connection)
        return;
    if (g_hbt_usb_hid_adv_restore_scheduled)
        return;

    bt_addr_to_string(addr, addr_str);
    if (!_hbt_usb_hid_owns_ble_advertising()) {
        g_hbt_usb_hid_adv_paused_for_connection = false;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: disconnect %s, keep adv off (inactive)\n",
            addr_str);
        return;
    }
    if (bt_ble_is_advertising(&adv_on) == BT_STATUS_SUCCESS && adv_on) {
        g_hbt_usb_hid_adv_paused_for_connection = false;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: disconnect %s, advertising already on\n",
            addr_str);
        return;
    }

    g_hbt_usb_hid_adv_restore_scheduled = true;
    thread_addr = (bt_addr_t *)calloc(1, sizeof(*thread_addr));
    if (!thread_addr) {
        g_hbt_usb_hid_adv_restore_scheduled = false;
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: async restore alloc failed %s\n", addr_str);
        return;
    }
    *thread_addr = *addr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_hid_restore_adv_thread, thread_addr) != 0) {
        g_hbt_usb_hid_adv_restore_scheduled = false;
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv: async restore thread failed %s\n", addr_str);
        free(thread_addr);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv: scheduled async restore for %s\n", addr_str);
    }
    pthread_attr_destroy(&attr);
}

#if HUDI_HBT_USB_HID_TP_DEBUG
static void _hbt_usb_hid_tp_trace_send(int ret, const uint8_t *data, int size, bool mouse_path)
{
    static uint32_t seq;
    static uint32_t suppressed;

    seq++;
    if (seq == 1U) {
        _hbt_usb_hid_trace_connected_gate("first_hid_send");
    }
    if (seq > 20U && (seq % 30U) != 0U) {
        suppressed++;
        return;
    }

    hudi_log(HUDI_LL_WARNING,
        "[HID_TP_TRACE] hud send#%u disc=%d inited=%d hid_sta=%d activity=%d peer=%d mouse=%d len=%d ret=%d "
        "b[0..7]=%02X %02X %02X %02X %02X %02X %02X %02X suppressed=%u\n",
        (unsigned)seq, (int)g_hbt_usb_hid_disc_type, (int)g_hbt_usb_hid_inited,
        (int)g_hbt_usb_hid_status, (int)g_hbt_usb_hid_activity_seen, (int)g_hbt_usb_hid_peer_valid,
        (int)mouse_path, size, ret,
        (unsigned)(data && size > 0 ? data[0] : 0),
        (unsigned)(data && size > 1 ? data[1] : 0),
        (unsigned)(data && size > 2 ? data[2] : 0),
        (unsigned)(data && size > 3 ? data[3] : 0),
        (unsigned)(data && size > 4 ? data[4] : 0),
        (unsigned)(data && size > 5 ? data[5] : 0),
        (unsigned)(data && size > 6 ? data[6] : 0),
        (unsigned)(data && size > 7 ? data[7] : 0),
        (unsigned)suppressed);
}
#endif

#if HUDI_HBT_USB_HID_TP_DEBUG
static void _hbt_usb_hid_trace_connected_gate(const char *caller)
{
    bt_ble_conn_status_t info;
    bt_ble_security_level_t sec = BT_BLE_SECURITY_LEVEL_UNKNOWN;
    char peer_str[BT_ADDR_STR_LEN] = "none";
    char gatt_str[BT_ADDR_STR_LEN] = "none";
    int conn_up = 0;
    int sec_query_ok = 0;
    int would_connect = 0;

    memset(&info, 0, sizeof(info));
    if (g_hbt_usb_hid_peer_valid)
        bt_addr_to_string(&g_hbt_usb_hid_peer_addr, peer_str);
    if (g_hbt_usb_hid_ble_gatt_active)
        bt_addr_to_string(&g_hbt_usb_hid_ble_gatt_addr, gatt_str);

    if (g_hbt_usb_hid_peer_valid &&
        bt_ble_get_connection_info(&g_hbt_usb_hid_peer_addr, &info) == BT_STATUS_SUCCESS &&
        info.state == BT_BLE_CONN_STATE_CONNECTED)
        conn_up = 1;

    if (g_hbt_usb_hid_peer_valid)
        sec_query_ok = (bt_ble_get_security_level(&g_hbt_usb_hid_peer_addr, &sec) == BT_STATUS_SUCCESS);

    would_connect = (g_hbt_usb_hid_inited && g_hbt_usb_hid_peer_valid && g_hbt_usb_hid_activity_seen &&
        conn_up && sec_query_ok && sec >= BT_BLE_SECURITY_LEVEL_2 &&
        g_hbt_usb_hid_status != HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED) ? 1 : 0;

    hudi_log(HUDI_LL_WARNING,
        "[HID_TP_TRACE] connected_gate@%s: inited=%d hid_sta=%d peer_valid=%d activity=%d "
        "gatt_active=%d conn_up=%d sec_query_ok=%d sec=%d would_connect=%d peer=%s gatt=%s\n",
        caller ? caller : "?",
        (int)g_hbt_usb_hid_inited, (int)g_hbt_usb_hid_status, (int)g_hbt_usb_hid_peer_valid,
        (int)g_hbt_usb_hid_activity_seen, (int)g_hbt_usb_hid_ble_gatt_active, conn_up, sec_query_ok,
        (int)sec, would_connect, peer_str, gatt_str);
}

static void _hbt_usb_hid_tp_trace_blocked(const char *reason, const char *detail)
{
    static uint32_t seq;
    static uint32_t suppressed;

    seq++;
    if (seq > 10U && (seq % 50U) != 0U) {
        suppressed++;
        return;
    }
    hudi_log(HUDI_LL_WARNING,
        "[HID_TP_TRACE] hid_connected blocked (%s): %s (suppressed=%u)\n",
        reason ? reason : "?", detail ? detail : "?", (unsigned)suppressed);
    _hbt_usb_hid_trace_connected_gate(reason);
}
#endif

static bool _hbt_usb_hid_find_connected_peer(bt_addr_t *out_addr);
static bool _hbt_usb_hid_peer_is_bonded(const bt_addr_t *peer);

static bool _hbt_usb_hid_peer_is_bonded(const bt_addr_t *peer)
{
    bt_bonded_device_t bonded[8];
    int n = (int)(sizeof(bonded) / sizeof(bonded[0]));
    int i;

    if (!peer)
        return false;
    if (bt_device_get_bonded_devices(bonded, &n) != BT_STATUS_SUCCESS)
        return false;
    for (i = 0; i < n; i++) {
        if (memcmp(bonded[i].addr.addr, peer->addr, 6) == 0)
            return true;
    }
    return false;
}

static void _hbt_usb_hid_maybe_notify_connected(const char *reason)
{
    bt_addr_t peer;
    bt_ble_conn_status_t info;
    bt_ble_security_level_t sec = BT_BLE_SECURITY_LEVEL_UNKNOWN;
    bool encrypted = false;
    bool bonded = false;

    if (!g_hbt_usb_hid_inited) {
#if HUDI_HBT_USB_HID_TP_DEBUG
        _hbt_usb_hid_tp_trace_blocked(reason, "inited/peer not ready");
#endif
        return;
    }

    if (g_hbt_usb_hid_status == HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED)
        return;

    if (_hbt_usb_transport_classic_enabled()) {
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED);
        return;
    }

    /*
     * BLE-only (Nova/Huawei): SMP bond != HID connect. Require 0x1812 GATT activity
     * (Report Map read / CCCD / output report) before reporting CONNECTED.
     */
    if (!g_hbt_usb_hid_activity_seen) {
#if HUDI_HBT_USB_HID_TP_DEBUG
        _hbt_usb_hid_tp_trace_blocked(reason,
            "no 0x1812 GATT activity (phone enable HID notify after encrypt)");
#endif
        return;
    }

    memset(&peer, 0, sizeof(peer));
    if (!_hbt_usb_hid_find_connected_peer(&peer)) {
        if (!g_hbt_usb_hid_peer_valid) {
#if HUDI_HBT_USB_HID_TP_DEBUG
            _hbt_usb_hid_tp_trace_blocked(reason, "BLE not connected");
#endif
            return;
        }
        peer = g_hbt_usb_hid_peer_addr;
        if (bt_ble_get_connection_info(&peer, &info) != BT_STATUS_SUCCESS ||
            info.state != BT_BLE_CONN_STATE_CONNECTED) {
#if HUDI_HBT_USB_HID_TP_DEBUG
            _hbt_usb_hid_tp_trace_blocked(reason, "BLE not connected");
#endif
            return;
        }
    }

    if (bt_ble_get_security_level(&peer, &sec) == BT_STATUS_SUCCESS &&
        sec >= BT_BLE_SECURITY_LEVEL_2) {
        encrypted = true;
    } else {
        /*
         * Reconnect uses existing LTK (ENCRYPTION_CHANGE) but pairing_complete
         * does not run, so the conn-cache security_level stays UNKNOWN.
         */
        bonded = _hbt_usb_hid_peer_is_bonded(&peer);
        if (bonded) {
            (void)bt_ble_set_security_level(&peer, BT_BLE_SECURITY_LEVEL_2);
            encrypted = true;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb hid status: bonded reconnect treat as encrypted (%s)\n",
                reason ? reason : "activity");
        }
    }

    if (encrypted) {
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid status: CONNECTED (%s, HID GATT activity)\n",
            reason ? reason : "activity");
#if HUDI_HBT_USB_HID_TP_DEBUG
        hudi_log(HUDI_LL_WARNING, "[HID_TP_TRACE] hid_connected OK (%s) sec=%d bonded=%d\n",
            reason ? reason : "?", (int)sec, (int)bonded);
        _hbt_usb_hid_trace_connected_gate("connected_ok");
#endif
        return;
    }
#if HUDI_HBT_USB_HID_TP_DEBUG
    hudi_log(HUDI_LL_WARNING,
        "[HID_TP_TRACE] hid_connected blocked (%s): sec=%d (need ENCRYPTED>=2)\n",
        reason ? reason : "?", (int)sec);
    _hbt_usb_hid_trace_connected_gate(reason);
#endif
}

/* hbt_tests/main.c: pairing failure list + GATT hint (same behavior, HUDI-local storage). */
typedef struct {
    bt_addr_t addr;
    int failure_count;
    uint32_t last_failure_time;
} hudi_hbt_usb_pairing_failure_entry_t;

typedef struct {
    bt_addr_t ble_alias;
    bt_addr_t classic_addr;
    bool valid;
} hudi_hbt_usb_canonical_alias_entry_t;

#define HUDI_HBT_USB_MAX_PAIRING_FAILURES 16
#define HUDI_HBT_USB_MAX_CANONICAL_ALIASES 16
static hudi_hbt_usb_pairing_failure_entry_t g_hbt_usb_pairing_failures[HUDI_HBT_USB_MAX_PAIRING_FAILURES];
static int g_hbt_usb_pairing_failure_count;
static hudi_hbt_usb_canonical_alias_entry_t g_hbt_usb_canonical_aliases[HUDI_HBT_USB_MAX_CANONICAL_ALIASES];
static pthread_mutex_t g_hbt_usb_canonical_alias_mtx = PTHREAD_MUTEX_INITIALIZER;

static bt_addr_t g_hbt_usb_last_le_addr;
static bt_addr_t g_hbt_usb_recent_gatt_addr;
static bool g_hbt_usb_recent_gatt_connected;
static bt_addr_t g_hbt_usb_pending_profile_connect_addr;
static bool g_hbt_usb_pending_profile_connect;
static bt_addr_t g_hbt_usb_connect_pairing_addr;
static bool g_hbt_usb_connect_pairing_pending;
static bool g_hbt_usb_incoming_connection;
static bool g_hbt_usb_hid_desc_pending;
static bool g_hbt_usb_hid_mouse_need_report_id;
static uint8_t g_hbt_usb_hid_mouse_report_id = 0;
static uint8_t g_hbt_usb_hid_touch_report_id = 0;
static bt_addr_t g_hbt_usb_ble_only_rejected_classic_addr;
static bool g_hbt_usb_ble_only_rejected_classic_valid;

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#ifndef HUDI_HBT_USB_BLE_HID_AFTER_CLASSIC_DELAY_US
#define HUDI_HBT_USB_BLE_HID_AFTER_CLASSIC_DELAY_US (800000) /* BLE HID start (~ms*1000) after Classic-window signal */
#endif
#ifndef HUDI_HBT_USB_BLE_HID_CLASSIC_FALLBACK_US
#define HUDI_HBT_USB_BLE_HID_CLASSIC_FALLBACK_US (5000000) /* BLE HID fallback if never reach Classic-window */
#endif
#ifndef HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
#define HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC 1
#endif
#ifndef HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
#define HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT 1
#endif
/*
 * After ACL + Classic audio ready (A2DP; optional HFP via HUDI_HBT_USB_BLE_ATTACH_ADV_REQUIRE_HFP),
 * wait before connectable BLE adv (HID).
 * Tune: -DHUDI_HBT_USB_BLE_ATTACH_ADV_AFTER_AUDIO_DELAY_US=2000000
 */
#ifndef HUDI_HBT_USB_BLE_ATTACH_ADV_AFTER_AUDIO_DELAY_US
#define HUDI_HBT_USB_BLE_ATTACH_ADV_AFTER_AUDIO_DELAY_US (1500000)
#endif
/* If A2DP/HFP never complete (e.g. phone without HFP), still allow HID adv. */
#ifndef HUDI_HBT_USB_BLE_ATTACH_ADV_FALLBACK_US
#define HUDI_HBT_USB_BLE_ATTACH_ADV_FALLBACK_US (25000000)
#endif
/*
 * 1 = require HFP client SLC before connectable BLE HID adv (with A2DP).
 * 0 = A2DP CONNECTED alone satisfies "Classic audio ready" (avoids long fallback when phone has no HFP).
 */
#ifndef HUDI_HBT_USB_BLE_ATTACH_ADV_REQUIRE_HFP
#define HUDI_HBT_USB_BLE_ATTACH_ADV_REQUIRE_HFP 0
#endif
static pthread_mutex_t g_hbt_usb_hid_defer_mtx = PTHREAD_MUTEX_INITIALIZER;
static bool g_hbt_usb_hid_rf_defer_pending;
static bool g_hbt_usb_hid_rf_defer_classic_gate;
static bool g_hbt_usb_hid_rf_defer_fallback_started;
static unsigned g_hbt_usb_hid_rf_defer_run_nonce;
static unsigned g_hbt_usb_hid_rf_defer_fallback_gen;
static bool g_hbt_usb_hid_rf_defer_impl_running;
static bool g_hbt_usb_hid_rf_defer_paired_reconnect;
static volatile int g_hbt_usb_hid_rf_on_force_count;
#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
/*
 * attach_hid prepares adv payload but skips start_advertising until Classic ACL is up and
 * A2DP + HFP (HF client / SLC) report ready, then a short settle delay ? reduces LE-before-BR/EDR races.
 */
static bool g_hbt_usb_ble_attach_adv_waiting_classic;
static pthread_mutex_t g_hbt_usb_ble_attach_adv_mtx = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_hbt_usb_ble_attach_adv_delay_gen;
static unsigned g_hbt_usb_ble_attach_adv_fb_gen;
#endif
#endif /* HUDI_BLUETOOTH_USE_HBT_USB */

typedef struct {
    const uint8_t *data;
    uint16_t len;
    uint8_t subclass;
} hbt_usb_hid_descriptor_t;

static void _hbt_usb_hid_scan_report_ids(const hbt_usb_hid_descriptor_t *desc,
    uint8_t *keyboard_id, uint8_t *mouse_id, uint8_t *touch_id)
{
    uint16_t i;

    if (keyboard_id)
        *keyboard_id = 0;
    if (mouse_id)
        *mouse_id = 0;
    if (touch_id)
        *touch_id = 0;
    if (!desc || !desc->data || desc->len == 0)
        return;

    for (i = 0; i + 5 < desc->len; ++i) {
        if (desc->data[i] == 0x09 && desc->data[i + 2] == 0xA1 &&
            desc->data[i + 3] == 0x01 && desc->data[i + 4] == 0x85) {
            switch (desc->data[i + 1]) {
            case 0x06: /* Keyboard */
                if (keyboard_id)
                    *keyboard_id = desc->data[i + 5];
                break;
            case 0x02: /* Mouse */
                if (mouse_id)
                    *mouse_id = desc->data[i + 5];
                break;
            case 0x04: /* Touch Screen */
            case 0x05: /* Touch Pad */
                if (touch_id)
                    *touch_id = desc->data[i + 5];
                break;
            default:
                break;
            }
        }
    }
}

static uint8_t _hbt_usb_hid_input_report_id_from_descriptor(hudi_bluetooth_hid_disc_type_e disc_type,
    const hbt_usb_hid_descriptor_t *desc)
{
    uint8_t keyboard_id = 0;
    uint8_t mouse_id = 0;
    uint8_t touch_id = 0;

    _hbt_usb_hid_scan_report_ids(desc, &keyboard_id, &mouse_id, &touch_id);

    switch (disc_type) {
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE:
        return keyboard_id ? keyboard_id : 0x01;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI:
        return touch_id ? touch_id : _hbt_usb_hid_input_report_id_from_disc_type(disc_type);
    case HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE:
        return mouse_id ? mouse_id : _hbt_usb_hid_input_report_id_from_disc_type(disc_type);
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY:
        return keyboard_id ? keyboard_id : _hbt_usb_hid_input_report_id_from_disc_type(disc_type);
    default:
        return _hbt_usb_hid_input_report_id_from_disc_type(disc_type);
    }
}

#define HBT_USB_HID_DESC_KBD_MOUSE 1
#define HBT_USB_HID_DESC_GROUP 2
/* Extended descriptor IDs for external hid descriptor providers. */
#define HBT_USB_HID_DESC_MOUSE 3
#define HBT_USB_HID_DESC_KEYBOARD 4
#define HBT_USB_HID_DESC_TP_MOUSE 5
#define HBT_USB_HID_DESC_TP_NORMAL 6
#define HBT_USB_HID_DESC_FUNC_KEY 7
#define HBT_USB_HID_DESC_TP_GROUP 8

typedef int (*hbt_usb_hid_desc_get_fn)(int type, char **data, int *len);
extern int hccast_hid_desc_get(int type, char **data, int *len) __attribute__((weak));
static hbt_usb_hid_desc_get_fn g_hid_desc_get = NULL;

#ifndef HUDI_HBT_USB_ENABLE_AUTORECONNECT
#define HUDI_HBT_USB_ENABLE_AUTORECONNECT 1
#endif
#if HUDI_HBT_USB_MODE_BLE_ONLY
#undef HUDI_HBT_USB_ENABLE_AUTORECONNECT
#define HUDI_HBT_USB_ENABLE_AUTORECONNECT 0
#undef HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
#define HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC 0
#undef HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
#define HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT 0
#endif
/*
 * Strategy macros must live **outside** `#if HUDI_HBT_USB_ENABLE_AUTORECONNECT`: if they only existed
 * inside that block, some TU preprocess edge cases treat them as undefined in `#if (A||B)` ? 0,
 * and autoreconnect silently falls back to profile-first despite intent.
 */
/*
 * Board CFLAGS often pass -DHUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST=0, which overrides a plain
 * #ifndef default. Unless HUDI_HBT_USB_AUTORECONNECT_FORCE_PROFILE_FIRST=1, treat COLD_BOOT=0 as
 * "unset" and default ACL-first + SDP on.
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_FORCE_PROFILE_FIRST
#define HUDI_HBT_USB_AUTORECONNECT_FORCE_PROFILE_FIRST 1
#endif
#if HUDI_HBT_USB_AUTORECONNECT_FORCE_PROFILE_FIRST
#ifdef HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST
#undef HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST
#endif
#define HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST 0
#else
#if defined(HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST) && (HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST == 0)
#undef HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST
#endif
#ifndef HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST
/*
 * 1 (default): ACL-first + SDP probe, ACL poll, long settle, then HFP/A2DP/AVRCP.
 * Profile-first only: -DHUDI_HBT_USB_AUTORECONNECT_FORCE_PROFILE_FIRST=1
 */
#define HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST 1
#endif
#endif
#ifndef HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST
#define HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST 0
#endif
#if (HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST || HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST)
#define HUDI_HBT_USB_AR_COMPILE_ACL_FIRST_PATH 1
#else
#define HUDI_HBT_USB_AR_COMPILE_ACL_FIRST_PATH 0
#endif

typedef enum {
    HBT_USB_AR_STAGE_NONE = 0,
    HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_CONNECT,
    HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_WAIT,
    HBT_USB_AR_STAGE_PROFILE_FIRST_HFP_CONNECT,
    HBT_USB_AR_STAGE_PROFILE_FIRST_AVRCP_CONNECT,
    HBT_USB_AR_STAGE_ACL_SETTLE,
    HBT_USB_AR_STAGE_READY_WAIT,
} hbt_usb_autoreconnect_stage_t;

static bool g_hbt_usb_outgoing_connection;
static bt_addr_t g_hbt_usb_outgoing_addr;
static hbt_usb_autoreconnect_stage_t g_hbt_usb_ar_stage;
static bt_addr_t g_hbt_usb_ar_stage_addr;

/*
 * Classic peer caches (ported from hbt_tests/main.c).
 * Used to avoid racing phone-driven AvOpen and to skip redundant local connects.
 */
static bt_addr_t s_hbt_usb_a2dp_connected_peer;
static bool s_hbt_usb_a2dp_connected_valid;
static bt_addr_t s_hbt_usb_a2dp_connecting_peer;
static bool s_hbt_usb_a2dp_connecting_valid;
static bt_addr_t s_hbt_usb_avrcp_connected_peer;
static bool s_hbt_usb_avrcp_connected_valid;
static bt_addr_t s_hbt_usb_hfp_connected_peer;
static bool s_hbt_usb_hfp_connected_valid;
/* HFP call indicators (ported from hbt_tests + ac6951c call_status mapping). */
static bt_hfp_client_call_t s_hbt_usb_hfp_call = BT_HFP_CLIENT_CALL_NO_CALLS_IN_PROGRESS;
static bt_hfp_client_callsetup_t s_hbt_usb_hfp_callsetup = BT_HFP_CLIENT_CALLSETUP_NONE;
static hudi_bluetooth_call_status_e s_hbt_usb_call_status = HUDI_BLUETOOTH_CALL_STATUS_IDLE;
static char s_hbt_usb_clip_number[64];
static bool s_hbt_usb_music_track_report_enabled = true;

#ifndef HUDI_HBT_USB_CLASSIC_INCOMING_PROFILE_FALLBACK_MS
/* main.c schedule_start_classic_profiles_delayed(..., 6000) for classic-only bonded incoming */
#define HUDI_HBT_USB_CLASSIC_INCOMING_PROFILE_FALLBACK_MS 6000
#endif

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
static void _hbt_usb_load_autoreconnect_list(void);
static void _hbt_usb_refresh_ble_hid_defer_policy_for_boot(void);
static void _hbt_usb_log_autoreconnect_stage_context(const char *tag, const bt_addr_t *addr);
#else
static void _hbt_usb_load_autoreconnect_list(void)
{
}

static void _hbt_usb_refresh_ble_hid_defer_policy_for_boot(void)
{
}

static void _hbt_usb_log_autoreconnect_stage_context(const char *tag, const bt_addr_t *addr)
{
    (void)tag;
    (void)addr;
}
#endif

static void _hbt_usb_hid_mark_peer(const bt_addr_t *addr);
static void _hbt_usb_hid_peer_name_refresh(const bt_addr_t *peer);
static void _hbt_usb_hid_request_peer_name_after_connect(void);
static int _hbt_usb_hid_fill_peer_name(const bt_addr_t *peer, char *name, int name_len);
static bool _hbt_usb_hid_find_connected_peer(bt_addr_t *out_addr);
static void _hbt_usb_hid_mark_disconnected_peer(const bt_addr_t *addr);
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
static void _hbt_usb_hid_wipe_bonds_for_unpair(const bt_addr_t *addr, const char *tag);
static void _hbt_usb_hid_finish_pending_unpair(const bt_addr_t *addr);
#endif
static void _hbt_usb_hid_try_update_status_from_connections(void);
static int _hbt_usb_map_disc_type_to_ext_types(hudi_bluetooth_hid_disc_type_e disc_type, int *types, int max_types);
static int _hbt_usb_hid_rf_on_impl(hudi_handle handle);
static int _hbt_usb_hid_start_ble_advertising_for_hid(hudi_bluetooth_hid_disc_type_e disc_type);
static int _hbt_usb_hid_start_ble_advertising_for_hid_ex(hudi_bluetooth_hid_disc_type_e disc_type,
    bool allow_while_paused);
static void _hbt_usb_hid_stop_advertising_after_ble_connect(const bt_addr_t *addr);
static void _hbt_usb_hid_restore_advertising_after_ble_disconnect(const bt_addr_t *addr);
static void _hbt_usb_hid_reset_adv_lifecycle_state(void);
static void _hbt_usb_hid_maybe_notify_connected(const char *reason);
static void _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid(void);
static void _hbt_usb_ble_hid_defer_maybe_start_fallback_watchdog_locked(void);
static bool _hbt_usb_ble_hid_should_hold_generic_gate_for_paired_reconnect(void);
static void _hbt_usb_ble_hid_defer_abort(void);
static void _hbt_usb_ble_hid_defer_try_run_after_delay(void);
#if defined(HUDI_BLUETOOTH_USE_HBT_USB) && HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
static void _hbt_usb_ble_attach_adv_shutdown_pending(void);
#endif

/* Boot keyboard report descriptor */
static const uint8_t g_hbt_usb_hid_desc_keyboard[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01,
    0x75, 0x08, 0x81, 0x01, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0
};

/* Boot mouse report descriptor */
static const uint8_t g_hbt_usb_hid_desc_mouse[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09,
    0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01,
    0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30,
    0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xC0, 0xC0
};

/* Simple combo descriptor (Report ID 1 keyboard, Report ID 2 mouse) */
static const uint8_t g_hbt_usb_hid_desc_kbd_mouse[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0xE0,
    0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00,
    0x25, 0x65, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0, 0x05, 0x01, 0x09,
    0x02, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19,
    0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81,
    0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09,
    0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81,
    0x06, 0xC0, 0xC0
};

/* hbt_tests/main.c: autoreconnect list + outgoing ACL marker */

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
#define HUDI_HBT_USB_AUTORECONNECT_LIST_FILE "autoreconnect_list.conf"
#define HUDI_HBT_USB_AUTORECONNECT_LEGACY_FILE "last_bt_device.conf"
#define HUDI_HBT_USB_AUTORECONNECT_MAX 8
#define HUDI_HBT_USB_AUTORECONNECT_TRY_MS 4000

/*
 * Optional gap (microseconds) between kicking HFP, A2DP, and AVRCP in autoreconnect / ACL path.
 * Reduces simultaneous SDP+RFCOMM+security load on some phones (helps avoid auth 0x05 races).
 * Set to 0 at build time to disable: -DHUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US=0
 */
#ifndef HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US
#define HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US 800000
#endif
/*
 * Autoreconnect Classic strategy (bonded peer, no ACL yet):
 * - COLD_BOOT_ACL_FIRST=1 (default): ACL-first; optional INCOMING_ACL_FIRST_MS wait for phone ACL (default 0 =
 *   skip), then bt_classic_sdp_query_service() on prio peer, poll ACL_WAIT_MS, long settle, profiles.
 * - Profile-first (main.c parity): -DHUDI_HBT_USB_AUTORECONNECT_FORCE_PROFILE_FIRST=1 (sets COLD_BOOT=0).
 * - BT_DEVICE_CONNECT_FIRST=1 also selects ACL-first path regardless of COLD_BOOT.
 * (Defaults for COLD_BOOT_ACL_FIRST / BT_DEVICE_CONNECT_FIRST are above, outside this `#if`.)
 * When cold_boot=0 and device_connect_first=0: profile-first / staged only.
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS
#define HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS 12000
#endif
#ifndef HUDI_HBT_USB_AUTORECONNECT_AFTER_ACL_SETTLE_US
#define HUDI_HBT_USB_AUTORECONNECT_AFTER_ACL_SETTLE_US (1200000)
#endif
/*
 * Optional: after BLE quiesce, poll for phone-initiated Classic ACL before ACL-first SDP (ms).
 * Default 0 = do not wait; set e.g. 8000 to prefer incoming ACL first (reduces local paging).
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_INCOMING_ACL_FIRST_MS
#define HUDI_HBT_USB_AUTORECONNECT_INCOMING_ACL_FIRST_MS 0
#endif
/*
 * ACL-first: after optional INCOMING window, one SDP query (ESP GAP get_remote_services analog).
 * 0 = poll ACL_WAIT_MS only (no SDP).
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_PROBE
#define HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_PROBE 0
#endif
/* 16-bit UUID for bt_classic_sdp_query_service (0x111F HFP AG on phone; try 0x110A A2DP Source if needed). */
#ifndef HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_UUID16
#define HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_UUID16 0x111F
#endif
/* ACL-first only: post-ACL settle before HFP/A2DP/AVRCP (PHY/coex; default 2s). */
#ifndef HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_AFTER_ACL_SETTLE_US
#define HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_AFTER_ACL_SETTLE_US (800000)
#endif
/* Before Classic autoreconnect: stop LE adv and drop all BLE ACLs (avoids BR+LE SMP vs HFP races). */
#ifndef HUDI_HBT_USB_AUTORECONNECT_BLE_QUIESCE
#define HUDI_HBT_USB_AUTORECONNECT_BLE_QUIESCE 1
#endif
/*
 * Extra idle after BLE quiesce before Classic profile-first / ACL work (dual-mode controllers).
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_POST_BLE_QUIESCE_US
#define HUDI_HBT_USB_AUTORECONNECT_POST_BLE_QUIESCE_US 800000
#endif
/*
 * Profile-first autoreconnect: 1 = A2DP then HFP then AVRCP. 0 = hbt_tests main.c order (HFP then A2DP then AVRCP).
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_A2DP_LEAD
#define HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_A2DP_LEAD 0
#endif
/* After ACL seen in profile-first poll, brief pause before long ACL_SETTLE (encryption / BR settle). */
#ifndef HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_POST_ACL_MINI_US
#define HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_POST_ACL_MINI_US 300000
#endif
/*
 * Profile-first: 1 = STAGED (A2DP CONNECTED then HFP/AVRCP). 0 = hbt_tests main.c (fire HFP/A2DP/AVRCP back-to-back).
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_STAGED
#define HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_STAGED 1
#endif
/* Shorter post-ACL settle when staged A2DP already CONNECTED (full 1.2s often races AVDTP crypto). */
#ifndef HUDI_HBT_USB_AUTORECONNECT_AFTER_ACL_SETTLE_STAGED_US
#define HUDI_HBT_USB_AUTORECONNECT_AFTER_ACL_SETTLE_STAGED_US (500000)
#endif

/*
 * After BT_STATE_ON, wait before the first Classic autoreconnect pass so HSVC can finish
 * rf_apply (CoD/HFP SDP), BLE attach/adv, initial profile registration ? reduces overlap with
 * phone-initiated LE first + dual-stack coex. Tune at build time e.g.
 * -DHUDI_HBT_USB_AUTORECONNECT_START_DELAY_MS=4000.
 */
#ifndef HUDI_HBT_USB_AUTORECONNECT_START_DELAY_MS
#define HUDI_HBT_USB_AUTORECONNECT_START_DELAY_MS 4000
#endif

typedef struct {
    bt_addr_t addr;
    int priority; /* 1 = highest */
} hudi_hbt_usb_autoreconnect_entry_t;

static bool g_hbt_usb_autoreconnect_enabled = true;
static hudi_hbt_usb_autoreconnect_entry_t g_hbt_usb_autoreconnect_list[HUDI_HBT_USB_AUTORECONNECT_MAX];
static int g_hbt_usb_autoreconnect_count;
/*
 * Set when autoreconnect thread has already called _hbt_usb_start_classic_profiles for
 * g_hbt_usb_ar_classic_profiles_addr; OnDeviceConnected (outgoing bonded) skips a duplicate call.
 */
static bool g_hbt_usb_ar_classic_profiles_started;
static bt_addr_t g_hbt_usb_ar_classic_profiles_addr;
/* Outgoing ACL: defer start_classic_profiles in callback while autoreconnect does ACL-first + settle. */
static bool g_hbt_usb_autoreconnect_acl_first_wait_phase;
static bool g_hbt_usb_autoreconnect_thread_armed;

#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
/*
 * BLE HID rf_on defer: during auto-reconnect only, postpone classic gate until
 * both A2DP + HFP (HF Client CONNECTED or SLC) report ready for **this** TRY peer.
 */
static bool g_hbt_usb_autoreconnect_cycle_active;
static bt_addr_t g_hbt_usb_autoreconnect_try_addr;
static bool g_hbt_usb_hid_ble_ar_audio_wait_active;
static bt_addr_t g_hbt_usb_hid_ble_ar_audio_wait_peer;
static bool g_hbt_usb_hid_ble_ar_a2dp_ok;
static bool g_hbt_usb_hid_ble_ar_hfp_ok;
#endif

static void _hbt_usb_add_device_to_priority_list(const bt_addr_t *addr, const char *caller);
static bool _hbt_usb_poll_a2dp_sink_connected(const bt_addr_t *peer, unsigned max_ms, bool *aborted_early);
static bool _hbt_usb_start_classic_profiles_autoreconnect_staged(const bt_addr_t *addr, const char *addr_str);
static void _hbt_usb_start_classic_profiles(const bt_addr_t *addr, const char *addr_str, bool a2dp_lead);
static void _hbt_usb_request_hid_status_notify_async(hudi_bluetooth_hid_device_status_e status);
static void _hbt_usb_schedule_start_classic_profiles_delayed(const bt_addr_t *addr, int delay_ms);
static void _hbt_usb_schedule_hudihid_classic_profiles_delayed(const bt_addr_t *addr, int media_delay_ms,
    int hfp_delay_ms);
static bool _hbt_usb_should_skip_local_a2dp_open(const bt_addr_t *addr);

#endif /* HUDI_HBT_USB_ENABLE_AUTORECONNECT */

/*
 * Classic coexist helpers are used by dual GATT/ACL paths even when autoreconnect is
 * compile-disabled (e.g. HUDI_HBT_USB_MODE_BLE_ONLY forces AR=0). Keep prototypes outside
 * the AR `#if` to avoid implicit-decl / conflicting-types build breaks.
 */
#if !HUDI_HBT_USB_MODE_BLE_ONLY
static void _hbt_usb_arm_coexist_classic_fallback(const bt_addr_t *addr, const char *tag);
static bool _hbt_usb_classic_media_already_up(const bt_addr_t *classic_addr);
static bool _hbt_usb_classic_hfp_already_up(const bt_addr_t *classic_addr);
static void _hbt_usb_resume_classic_profiles_delayed(int delay_ms);
static void _hbt_usb_schedule_classic_scan_restore_fallback(int delay_ms);
#endif

static int _hudi_bluetooth_hbt_usb_profiles_init(void);
static void _hudi_bluetooth_notify(hudi_bluetooth_event_e evt, void *arg);
static int _hbt_usb_pbap_prepare_peer(bt_addr_t *peer);

static const char *_hbt_usb_autoreconnect_stage_to_string(hbt_usb_autoreconnect_stage_t stage)
{
    switch (stage) {
    case HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_CONNECT:
        return "profile_first_a2dp_connect";
    case HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_WAIT:
        return "profile_first_a2dp_wait";
    case HBT_USB_AR_STAGE_PROFILE_FIRST_HFP_CONNECT:
        return "profile_first_hfp_connect";
    case HBT_USB_AR_STAGE_PROFILE_FIRST_AVRCP_CONNECT:
        return "profile_first_avrcp_connect";
    case HBT_USB_AR_STAGE_ACL_SETTLE:
        return "acl_settle";
    case HBT_USB_AR_STAGE_READY_WAIT:
        return "ready_wait";
    case HBT_USB_AR_STAGE_NONE:
    default:
        return "none";
    }
}

static void _hbt_usb_autoreconnect_stage_set(const bt_addr_t *addr, hbt_usb_autoreconnect_stage_t stage)
{
    g_hbt_usb_ar_stage = stage;
    if (addr)
        g_hbt_usb_ar_stage_addr = *addr;
    else
        memset(&g_hbt_usb_ar_stage_addr, 0, sizeof(g_hbt_usb_ar_stage_addr));
}

static void _hbt_usb_autoreconnect_stage_clear(void)
{
    g_hbt_usb_ar_stage = HBT_USB_AR_STAGE_NONE;
    memset(&g_hbt_usb_ar_stage_addr, 0, sizeof(g_hbt_usb_ar_stage_addr));
}

static bool _hbt_usb_autoreconnect_stage_matches(const bt_addr_t *addr)
{
    return addr && g_hbt_usb_ar_stage != HBT_USB_AR_STAGE_NONE &&
        bt_addr_equal(addr, &g_hbt_usb_ar_stage_addr);
}

static bool _hudi_hbt_usb_is_classic_bonded_device(const bt_addr_t *addr);
static bool _hbt_usb_is_bonded_peer_any(const bt_addr_t *addr);
static bool _hbt_usb_find_classic_bonded_for_peer(const bt_addr_t *hint, bt_addr_t *out_classic);
static bool _hbt_usb_bt_addr_is_nonzero(const bt_addr_t *a);
static bool _hbt_usb_addr_bytes_reversed_equal(const bt_addr_t *a, const bt_addr_t *b);
static bool _hbt_usb_lookup_classic_bond_list_addr(const bt_addr_t *hint, bt_addr_t *out_classic);
static void _hbt_usb_seed_autoreconnect_from_bonded_if_empty(const char *tag);

static void _hbt_usb_canonical_alias_bind_locked(const bt_addr_t *ble_alias, const bt_addr_t *classic_addr)
{
    int i;
    int free_idx = -1;

    for (i = 0; i < HUDI_HBT_USB_MAX_CANONICAL_ALIASES; i++) {
        if (!g_hbt_usb_canonical_aliases[i].valid) {
            if (free_idx < 0)
                free_idx = i;
            continue;
        }
        if (bt_addr_equal(&g_hbt_usb_canonical_aliases[i].ble_alias, ble_alias) ||
            bt_addr_equal(&g_hbt_usb_canonical_aliases[i].classic_addr, classic_addr)) {
            g_hbt_usb_canonical_aliases[i].ble_alias = *ble_alias;
            g_hbt_usb_canonical_aliases[i].classic_addr = *classic_addr;
            g_hbt_usb_canonical_aliases[i].valid = true;
            return;
        }
    }

    if (free_idx >= 0) {
        g_hbt_usb_canonical_aliases[free_idx].ble_alias = *ble_alias;
        g_hbt_usb_canonical_aliases[free_idx].classic_addr = *classic_addr;
        g_hbt_usb_canonical_aliases[free_idx].valid = true;
        return;
    }

    g_hbt_usb_canonical_aliases[0].ble_alias = *ble_alias;
    g_hbt_usb_canonical_aliases[0].classic_addr = *classic_addr;
    g_hbt_usb_canonical_aliases[0].valid = true;
}

static bool _hbt_usb_get_active_classic_context(bt_addr_t *out_classic)
{
    /*
     * Dual/coexist: prefer live Classic ACL over leftover last_peer (e.g. old iPad).
     * Aligns with hbt_tests classic_acl-first identity.
     */
    if (_hbt_usb_ble_adv_dual_mode() && out_classic && g_hbt_usb_hid_classic_acl_valid &&
        (_hudi_hbt_usb_is_classic_bonded_device(&g_hbt_usb_hid_classic_acl_addr) ||
         _hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_hid_classic_acl_addr))) {
        *out_classic = g_hbt_usb_hid_classic_acl_addr;
        return true;
    }
    if (out_classic && _hudi_hbt_usb_is_classic_bonded_device(&g_hbt_usb_outgoing_addr)) {
        *out_classic = g_hbt_usb_outgoing_addr;
        return true;
    }
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    if (out_classic && _hudi_hbt_usb_is_classic_bonded_device(&g_hbt_usb_autoreconnect_try_addr)) {
        *out_classic = g_hbt_usb_autoreconnect_try_addr;
        return true;
    }
#endif
    if (out_classic && _hudi_hbt_usb_is_classic_bonded_device(&g_hbt_usb_pending_profile_connect_addr)) {
        *out_classic = g_hbt_usb_pending_profile_connect_addr;
        return true;
    }
    if (out_classic && _hudi_hbt_usb_is_classic_bonded_device(&g_hbt_usb_connect_pairing_addr)) {
        *out_classic = g_hbt_usb_connect_pairing_addr;
        return true;
    }
    /* Dual: never use stale last_peer as BLE?Classic remap anchor (wrong phone). */
    if (_hbt_usb_ble_adv_dual_mode())
        return false;
    if (out_classic && _hudi_hbt_usb_is_classic_bonded_device(&g_bt_usb_ctx.last_peer)) {
        *out_classic = g_bt_usb_ctx.last_peer;
        return true;
    }
    return false;
}

/* Some NV/BLE paths store the same BD_ADDR with reversed byte order vs Classic bond list. */
static bool _hbt_usb_addr_bytes_reversed_equal(const bt_addr_t *a, const bt_addr_t *b)
{
    int i;

    if (!a || !b)
        return false;
    for (i = 0; i < 6; i++) {
        if (a->addr[i] != b->addr[5 - i])
            return false;
    }
    return true;
}

/*
 * Return the Classic/DUAL address as stored in the bond list for hint (exact or
 * byte-reversed). Never echo the BLE endian form back as "Classic".
 */
static bool _hbt_usb_lookup_classic_bond_list_addr(const bt_addr_t *hint, bt_addr_t *out_classic)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int i;

    if (!hint || !out_classic || !_hbt_usb_bt_addr_is_nonzero(hint))
        return false;
    memset(out_classic, 0, sizeof(*out_classic));
    if (bt_device_get_bonded_devices(list, &count) != BT_STATUS_SUCCESS || count <= 0)
        return false;
    for (i = 0; i < count; i++) {
        if (list[i].type != BT_DEVICE_TYPE_BREDR && list[i].type != BT_DEVICE_TYPE_DUAL &&
            list[i].type != 0)
            continue;
        if (bt_addr_equal(hint, &list[i].addr) ||
            _hbt_usb_addr_bytes_reversed_equal(hint, &list[i].addr)) {
            *out_classic = list[i].addr;
            return true;
        }
    }
    return false;
}

static bool _hbt_usb_try_resolve_canonical_classic_addr(const bt_addr_t *addr, bt_addr_t *out_classic)
{
    int i;
    bt_addr_t active_classic;
    bt_device_info_t device_info;

    if (!addr || !out_classic)
        return false;

    /* Prefer bond-list Classic identity (fixes BLE 0E:F5.. vs Classic e8:68.. alias bug). */
    if (_hbt_usb_lookup_classic_bond_list_addr(addr, out_classic))
        return true;

    pthread_mutex_lock(&g_hbt_usb_canonical_alias_mtx);
    for (i = 0; i < HUDI_HBT_USB_MAX_CANONICAL_ALIASES; i++) {
        if (!g_hbt_usb_canonical_aliases[i].valid)
            continue;
        if (!bt_addr_equal(addr, &g_hbt_usb_canonical_aliases[i].ble_alias))
            continue;
        *out_classic = g_hbt_usb_canonical_aliases[i].classic_addr;
        pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);
        {
            bt_addr_t bonded;

            if (_hbt_usb_lookup_classic_bond_list_addr(out_classic, &bonded))
                *out_classic = bonded;
        }
        return true;
    }
    pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);

    memset(&device_info, 0, sizeof(device_info));
    if (bt_device_get_info(addr, &device_info) == BT_STATUS_SUCCESS &&
        device_info.type == BT_DEVICE_TYPE_BLE) {
        /*
         * Dual/coexist (hbt_tests parity): only bind BLE RPA to the live Classic
         * ACL / session peer. Never remap onto an unrelated leftover bond.
         */
        if (_hbt_usb_ble_adv_dual_mode()) {
            if (g_hbt_usb_hid_classic_acl_valid &&
                _hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_hid_classic_acl_addr)) {
                active_classic = g_hbt_usb_hid_classic_acl_addr;
            } else if (!_hbt_usb_get_active_classic_context(&active_classic)) {
                return false;
            }
            {
                bt_addr_t bonded;

                if (_hbt_usb_lookup_classic_bond_list_addr(&active_classic, &bonded))
                    active_classic = bonded;
            }
            *out_classic = active_classic;
            if (_hbt_usb_bt_addr_is_nonzero(addr)) {
                pthread_mutex_lock(&g_hbt_usb_canonical_alias_mtx);
                _hbt_usb_canonical_alias_bind_locked(addr, &active_classic);
                pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);
            }
            return true;
        }
        if (_hbt_usb_get_active_classic_context(&active_classic)) {
            {
                bt_addr_t bonded;

                if (_hbt_usb_lookup_classic_bond_list_addr(&active_classic, &bonded))
                    active_classic = bonded;
            }
            *out_classic = active_classic;
            if (_hbt_usb_bt_addr_is_nonzero(addr)) {
                pthread_mutex_lock(&g_hbt_usb_canonical_alias_mtx);
                _hbt_usb_canonical_alias_bind_locked(addr, &active_classic);
                pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);
            }
            return true;
        }
    }

    return false;
}

static void _hbt_usb_bind_ble_alias_to_classic(const bt_addr_t *ble_alias, const bt_addr_t *classic_addr,
    const char *reason)
{
    char ble_str[BT_ADDR_STR_LEN];
    char classic_str[BT_ADDR_STR_LEN];
    bt_addr_t classic;
    bt_addr_t bonded;

    if (!ble_alias || !classic_addr || !_hbt_usb_bt_addr_is_nonzero(ble_alias) ||
        !_hbt_usb_bt_addr_is_nonzero(classic_addr))
        return;

    classic = *classic_addr;
    if (_hbt_usb_lookup_classic_bond_list_addr(classic_addr, &bonded))
        classic = bonded;
    if (!_hudi_hbt_usb_is_classic_bonded_device(&classic))
        return;

    pthread_mutex_lock(&g_hbt_usb_canonical_alias_mtx);
    _hbt_usb_canonical_alias_bind_locked(ble_alias, &classic);
    pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);

    if (_hbt_usb_transport_classic_enabled()) {
        g_hbt_usb_hid_canonical_classic_valid = true;
        g_hbt_usb_hid_canonical_classic_addr = classic;
    }

    bt_addr_to_string(ble_alias, ble_str);
    bt_addr_to_string(&classic, classic_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: canonical alias bind BLE %s -> Classic %s (%s)\n",
        ble_str, classic_str, reason ? reason : "unspecified");
}

static bool _hbt_usb_store_canonical_classic_addr(bt_addr_t *slot, const bt_addr_t *addr, const char *field_tag)
{
    bt_addr_t canonical;
    char addr_str[BT_ADDR_STR_LEN];

    if (!slot)
        return false;

    memset(slot, 0, sizeof(*slot));
    if (!addr)
        return false;

    if (_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical)) {
        *slot = canonical;
        return true;
    }

    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: skip non-canonical classic addr for %s: %s\n",
        field_tag ? field_tag : "field", addr_str);
    return false;
}

static void _hbt_usb_set_last_peer_if_classic(const bt_addr_t *addr, const bt_device_info_t *device_info,
    bool bonded_classic, const char *reason)
{
    bt_addr_t canonical;
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr)
        return;

    if (device_info && device_info->type == BT_DEVICE_TYPE_BLE) {
        bt_addr_to_string(addr, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: ignore BLE-only addr for last_peer %s (%s)\n",
            addr_str, reason ? reason : "unspecified");
        return;
    }

    if (!bonded_classic || !_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical) ||
        !_hudi_hbt_usb_is_classic_bonded_device(&canonical)) {
        bt_addr_to_string(addr, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: reject last_peer update for non-classic-bonded addr %s (%s)\n",
            addr_str, reason ? reason : "unspecified");
        return;
    }

    g_bt_usb_ctx.last_peer = canonical;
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
        hudi_log(HUDI_LL_WARNING,"%s: resources alread mount!\n", __func__);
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
        hudi_log(HUDI_LL_WARNING,"mount ok!\n");
        m_mount = 1;
    }

    return 0;
}

static bool _hudi_hbt_usb_has_pairing_failed(const bt_addr_t *addr)
{
    int i;
    bt_addr_t canonical;

    if (!addr)
        return false;
    if (!_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical))
        return false;
    for (i = 0; i < g_hbt_usb_pairing_failure_count; i++) {
        if (bt_addr_equal(&canonical, &g_hbt_usb_pairing_failures[i].addr))
            return g_hbt_usb_pairing_failures[i].failure_count >= 2;
    }
    return false;
}

static void _hudi_hbt_usb_record_pairing_failure(const bt_addr_t *addr)
{
    int i;
    bt_addr_t canonical;

    if (!addr)
        return;
    if (!_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical))
        return;
    for (i = 0; i < g_hbt_usb_pairing_failure_count; i++) {
        if (bt_addr_equal(&canonical, &g_hbt_usb_pairing_failures[i].addr)) {
            g_hbt_usb_pairing_failures[i].failure_count++;
            return;
        }
    }
    if (g_hbt_usb_pairing_failure_count < HUDI_HBT_USB_MAX_PAIRING_FAILURES) {
        g_hbt_usb_pairing_failures[g_hbt_usb_pairing_failure_count].addr = canonical;
        g_hbt_usb_pairing_failures[g_hbt_usb_pairing_failure_count].failure_count = 1;
        g_hbt_usb_pairing_failure_count++;
    }
}

static void _hudi_hbt_usb_clear_pairing_failure(const bt_addr_t *addr)
{
    int i, j;
    bt_addr_t canonical;
    bool have_canonical;

    if (!addr)
        return;
    have_canonical = _hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical);
    for (i = 0; i < g_hbt_usb_pairing_failure_count; i++) {
        if (bt_addr_equal(addr, &g_hbt_usb_pairing_failures[i].addr) ||
            (have_canonical && bt_addr_equal(&canonical, &g_hbt_usb_pairing_failures[i].addr))) {
            for (j = i; j < g_hbt_usb_pairing_failure_count - 1; j++)
                g_hbt_usb_pairing_failures[j] = g_hbt_usb_pairing_failures[j + 1];
            g_hbt_usb_pairing_failure_count--;
            return;
        }
    }
}

static bool _hbt_usb_addr_in_list(const bt_addr_t *list, int count, const bt_addr_t *addr)
{
    int i;

    if (!list || !addr)
        return false;
    for (i = 0; i < count; i++) {
        if (bt_addr_equal(&list[i], addr))
            return true;
    }
    return false;
}

static bool _hbt_usb_peer_addr_matches(const bt_addr_t *a, const bt_addr_t *b)
{
    bt_addr_t canonical_a;
    bt_addr_t canonical_b;
    bool have_a;
    bool have_b;

    if (!a || !b)
        return false;
    if (bt_addr_equal(a, b))
        return true;
    if (_hbt_usb_addr_bytes_reversed_equal(a, b))
        return true;
    have_a = _hbt_usb_try_resolve_canonical_classic_addr(a, &canonical_a);
    have_b = _hbt_usb_try_resolve_canonical_classic_addr(b, &canonical_b);
    if (have_a && have_b && bt_addr_equal(&canonical_a, &canonical_b))
        return true;
    if (have_a && bt_addr_equal(b, &canonical_a))
        return true;
    if (have_b && bt_addr_equal(a, &canonical_b))
        return true;
    return false;
}

static void _hbt_usb_clear_canonical_aliases_for_addrs(const bt_addr_t *targets, int target_count)
{
    int i;
    int t;

    if (!targets || target_count <= 0)
        return;

    pthread_mutex_lock(&g_hbt_usb_canonical_alias_mtx);
    for (i = 0; i < HUDI_HBT_USB_MAX_CANONICAL_ALIASES; i++) {
        if (!g_hbt_usb_canonical_aliases[i].valid)
            continue;
        for (t = 0; t < target_count; t++) {
            if (bt_addr_equal(&targets[t], &g_hbt_usb_canonical_aliases[i].ble_alias) ||
                bt_addr_equal(&targets[t], &g_hbt_usb_canonical_aliases[i].classic_addr)) {
                g_hbt_usb_canonical_aliases[i].valid = false;
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);
}

static void _hbt_usb_collect_peer_addrs_for_purge(const bt_addr_t *addr, bt_addr_t *out, int *count, int max)
{
    bt_bonded_device_t list[32];
    int bonded_count;
    int i;
    int j;
    int k;
    int pass;

    if (!addr || !out || !count || max <= 0 || *count >= max)
        return;

    if (!_hbt_usb_addr_in_list(out, *count, addr))
        out[(*count)++] = *addr;

    pthread_mutex_lock(&g_hbt_usb_canonical_alias_mtx);
    for (i = 0; i < HUDI_HBT_USB_MAX_CANONICAL_ALIASES; i++) {
        if (!g_hbt_usb_canonical_aliases[i].valid)
            continue;
        for (j = 0; j < *count; j++) {
            if (!bt_addr_equal(&out[j], &g_hbt_usb_canonical_aliases[i].ble_alias) &&
                !bt_addr_equal(&out[j], &g_hbt_usb_canonical_aliases[i].classic_addr))
                continue;
            if (*count < max &&
                !_hbt_usb_addr_in_list(out, *count, &g_hbt_usb_canonical_aliases[i].ble_alias))
                out[(*count)++] = g_hbt_usb_canonical_aliases[i].ble_alias;
            if (*count < max &&
                !_hbt_usb_addr_in_list(out, *count, &g_hbt_usb_canonical_aliases[i].classic_addr))
                out[(*count)++] = g_hbt_usb_canonical_aliases[i].classic_addr;
            break;
        }
    }
    pthread_mutex_unlock(&g_hbt_usb_canonical_alias_mtx);

    for (pass = 0; pass < 2; pass++) {
        bonded_count = 32;
        if (bt_device_get_bonded_devices(list, &bonded_count) != BT_STATUS_SUCCESS)
            break;
        for (i = 0; i < bonded_count && *count < max; i++) {
            for (k = 0; k < *count; k++) {
                if (_hbt_usb_peer_addr_matches(&list[i].addr, &out[k])) {
                    if (!_hbt_usb_addr_in_list(out, *count, &list[i].addr))
                        out[(*count)++] = list[i].addr;
                    break;
                }
            }
        }
    }
}

static bool _hbt_usb_should_purge_on_pairing_failure(int reason)
{
    return reason == 5 || reason == 9;
}

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
static void _hbt_usb_remove_peer_from_autoreconnect_list(const bt_addr_t *addr, const char *caller);
static void _hbt_usb_prune_autoreconnect_list_to_single_peer(const bt_addr_t *keep, const char *caller);
#endif

static bool _hbt_usb_single_bond_policy_enabled(void)
{
    return g_hbt_usb_single_bond_enabled;
}

static void _hbt_usb_single_bond_keeper_path(char *buf, size_t len)
{
    const char *base = bt_config_get_path();

    if (!base || base[0] == '\0')
        base = "/mnt/lfs/";
    (void)snprintf(buf, len, "%s%s", base, HUDI_HBT_USB_SINGLE_BOND_KEEPER_FILE);
}

static void _hbt_usb_save_single_bond_keeper(const bt_addr_t *addr)
{
    char path[256];
    char addr_str[BT_ADDR_STR_LEN];
    FILE *f;

    if (!addr || !_hbt_usb_bt_addr_is_nonzero(addr))
        return;

    g_hbt_usb_single_bond_nv_keeper = *addr;
    g_hbt_usb_single_bond_nv_keeper_valid = true;

    _hbt_usb_single_bond_keeper_path(path, sizeof(path));
    f = fopen(path, "w");
    if (!f) {
        hudi_log(HUDI_LL_WARNING,
            "hbt_usb: single-bond keeper save failed errno=%d\n", errno);
        return;
    }
    bt_addr_to_string(addr, addr_str);
    (void)fprintf(f, "%s\n", addr_str);
    (void)fclose(f);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: single-bond keeper saved %s -> %s\n", addr_str, path);
}

static void _hbt_usb_load_single_bond_keeper(void)
{
    char path[256];
    char line[BT_ADDR_STR_LEN + 4];
    FILE *f;
    bt_addr_t addr;
    size_t j;

    g_hbt_usb_single_bond_nv_keeper_valid = false;
    memset(&g_hbt_usb_single_bond_nv_keeper, 0, sizeof(g_hbt_usb_single_bond_nv_keeper));

    _hbt_usb_single_bond_keeper_path(path, sizeof(path));
    f = fopen(path, "r");
    if (!f)
        return;
    if (!fgets(line, (int)sizeof(line), f)) {
        (void)fclose(f);
        return;
    }
    (void)fclose(f);
    for (j = 0; j < sizeof(line); j++) {
        if (line[j] == '\n' || line[j] == '\r')
            line[j] = '\0';
    }
    if (bt_addr_from_string(line, &addr) != 0 || !_hbt_usb_bt_addr_is_nonzero(&addr))
        return;

    g_hbt_usb_single_bond_nv_keeper = addr;
    g_hbt_usb_single_bond_nv_keeper_valid = true;
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: single-bond keeper loaded %s from %s\n", line, path);
}

static int _hbt_usb_single_bond_primary_bond_index(const bt_bonded_device_t *list, int bonded_count)
{
    int i;
    int last_match = -1;

    if (!list || bonded_count <= 0)
        return -1;

    /* Classic-only: prefer BREDR/DUAL phone over leftover BLE HID. */
    if (_hbt_usb_transport_classic_enabled() && !_hbt_usb_transport_ble_enabled()) {
        for (i = 0; i < bonded_count; i++) {
            if (list[i].type == BT_DEVICE_TYPE_BREDR || list[i].type == BT_DEVICE_TYPE_DUAL)
                last_match = i;
        }
        if (last_match >= 0)
            return last_match;
    }

    /* BLE-only: prefer BLE/DUAL. */
    if (!_hbt_usb_transport_classic_enabled() && _hbt_usb_transport_ble_enabled()) {
        for (i = 0; i < bonded_count; i++) {
            if (list[i].type == BT_DEVICE_TYPE_BLE || list[i].type == BT_DEVICE_TYPE_DUAL)
                last_match = i;
        }
        if (last_match >= 0)
            return last_match;
    }

    /* Dual/coexist: prefer newest Classic/DUAL record; BLE identity expands via keeper set. */
    if (_hbt_usb_transport_classic_enabled() && _hbt_usb_transport_ble_enabled()) {
        for (i = 0; i < bonded_count; i++) {
            if (list[i].type == BT_DEVICE_TYPE_BREDR || list[i].type == BT_DEVICE_TYPE_DUAL)
                last_match = i;
        }
        if (last_match >= 0)
            return last_match;
        for (i = 0; i < bonded_count; i++) {
            if (list[i].type == BT_DEVICE_TYPE_BLE)
                last_match = i;
        }
        if (last_match >= 0)
            return last_match;
    }

    return (bonded_count > 1) ? (bonded_count - 1) : 0;
}

/* Same phone may appear as Classic + BLE (or RPA/identity) bond records. */
static bool _hbt_usb_bonded_entries_same_phone(const bt_bonded_device_t *a,
    const bt_bonded_device_t *b)
{
    if (!a || !b)
        return false;
    if (bt_addr_equal(&a->addr, &b->addr))
        return true;
    if (_hbt_usb_peer_addr_matches(&a->addr, &b->addr))
        return true;
    /* Coexist: Classic and BLE often share the same device name before alias bind. */
    if (a->name[0] && b->name[0] && strcmp(a->name, b->name) == 0)
        return true;
    return false;
}

static int _hbt_usb_count_unique_phone_peers(const bt_bonded_device_t *list, int count)
{
    bool seen[32];
    int unique = 0;
    int i;
    int j;

    if (!list || count <= 0)
        return 0;
    if (count > (int)(sizeof(seen) / sizeof(seen[0])))
        count = (int)(sizeof(seen) / sizeof(seen[0]));

    memset(seen, 0, sizeof(seen));
    for (i = 0; i < count; i++) {
        if (seen[i])
            continue;
        unique++;
        seen[i] = true;
        for (j = i + 1; j < count; j++) {
            if (!seen[j] && _hbt_usb_bonded_entries_same_phone(&list[i], &list[j]))
                seen[j] = true;
        }
    }
    return unique;
}

/*
 * Expand keeper addrs so one phone keeps both Classic and BLE NV records in coexist.
 */
static void _hbt_usb_single_bond_expand_keepers_for_same_phone(bt_addr_t *keepers,
    int *keeper_count, int max_keepers, const bt_bonded_device_t *list, int bonded_count)
{
    int progress = 1;

    if (!keepers || !keeper_count || !list || bonded_count <= 0 || max_keepers <= 0)
        return;

    while (progress && *keeper_count < max_keepers) {
        int i;

        progress = 0;
        for (i = 0; i < bonded_count && *keeper_count < max_keepers; i++) {
            int k;
            bool match = false;

            if (_hbt_usb_addr_in_list(keepers, *keeper_count, &list[i].addr))
                continue;

            for (k = 0; k < *keeper_count && !match; k++) {
                int ki;

                if (_hbt_usb_peer_addr_matches(&list[i].addr, &keepers[k])) {
                    match = true;
                    break;
                }
                for (ki = 0; ki < bonded_count; ki++) {
                    if (!bt_addr_equal(&list[ki].addr, &keepers[k]) &&
                        !_hbt_usb_peer_addr_matches(&list[ki].addr, &keepers[k]))
                        continue;
                    if (_hbt_usb_bonded_entries_same_phone(&list[i], &list[ki])) {
                        match = true;
                        break;
                    }
                }
            }

            if (match) {
                keepers[(*keeper_count)++] = list[i].addr;
                progress = 1;
            }
        }
    }
}

static bool _hbt_usb_addr_matches_any_keeper(const bt_addr_t *addr,
    const bt_addr_t *keepers, int keeper_count)
{
    int i;

    if (!addr || !keepers || keeper_count <= 0)
        return false;
    for (i = 0; i < keeper_count; i++) {
        if (bt_addr_equal(addr, &keepers[i]))
            return true;
        if (_hbt_usb_peer_addr_matches(addr, &keepers[i]))
            return true;
    }
    return false;
}

/*
 * Build the keeper address set for single-bond enforcement.
 * BLE bonds are stored under identity in NV; pairing callbacks may pass RPA.
 */
static void _hbt_usb_single_bond_build_keeper_set(const bt_addr_t *hint,
    bt_addr_t *keepers, int *keeper_count, int max_keepers)
{
    bt_bonded_device_t list[32];
    int bonded_count = 32;
    int i;

    if (!keepers || !keeper_count || max_keepers <= 0)
        return;

    *keeper_count = 0;
    if (hint && _hbt_usb_bt_addr_is_nonzero(hint))
        _hbt_usb_collect_peer_addrs_for_purge(hint, keepers, keeper_count, max_keepers);

    if (bt_device_get_bonded_devices(list, &bonded_count) != BT_STATUS_SUCCESS)
        bonded_count = 0;

    if (hint && _hbt_usb_bt_addr_is_nonzero(hint)) {
        if (bonded_count == 1) {
            if (*keeper_count < max_keepers &&
                !_hbt_usb_addr_in_list(keepers, *keeper_count, &list[0].addr))
                keepers[(*keeper_count)++] = list[0].addr;
        } else if (bonded_count > 1) {
            /* Newest bond is appended last in NV; always keep it on phone switch. */
            if (*keeper_count < max_keepers &&
                !_hbt_usb_addr_in_list(keepers, *keeper_count,
                    &list[bonded_count - 1].addr))
                keepers[(*keeper_count)++] = list[bonded_count - 1].addr;
            for (i = 0; i < bonded_count && *keeper_count < max_keepers; i++) {
                if (_hbt_usb_peer_addr_matches(&list[i].addr, hint) &&
                    !_hbt_usb_addr_in_list(keepers, *keeper_count, &list[i].addr))
                    keepers[(*keeper_count)++] = list[i].addr;
            }
        }
        _hbt_usb_single_bond_expand_keepers_for_same_phone(keepers, keeper_count,
            max_keepers, list, bonded_count);
    } else if (bonded_count > 0) {
        int primary = _hbt_usb_single_bond_primary_bond_index(list, bonded_count);

        if (primary >= 0 && *keeper_count < max_keepers &&
            !_hbt_usb_addr_in_list(keepers, *keeper_count, &list[primary].addr))
            keepers[(*keeper_count)++] = list[primary].addr;
        if (*keeper_count > 0)
            _hbt_usb_collect_peer_addrs_for_purge(&keepers[0], keepers, keeper_count, max_keepers);
        _hbt_usb_single_bond_expand_keepers_for_same_phone(keepers, keeper_count,
            max_keepers, list, bonded_count);
    }
}

static bool _hbt_usb_single_bond_pick_keeper(bt_addr_t *out_keeper)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int primary;
    int i;

    if (!out_keeper)
        return false;

    if (bt_device_get_bonded_devices(list, &count) == BT_STATUS_SUCCESS && count > 0) {
        if (g_hbt_usb_single_bond_nv_keeper_valid) {
            bt_device_info_t info;

            memset(&info, 0, sizeof(info));
            if (bt_device_get_info(&g_hbt_usb_single_bond_nv_keeper, &info) == BT_STATUS_SUCCESS) {
                *out_keeper = g_hbt_usb_single_bond_nv_keeper;
                return true;
            }
            for (i = 0; i < count; i++) {
                if (_hbt_usb_peer_addr_matches(&list[i].addr, &g_hbt_usb_single_bond_nv_keeper)) {
                    *out_keeper = list[i].addr;
                    return true;
                }
            }
        }
        primary = _hbt_usb_single_bond_primary_bond_index(list, count);
        if (primary >= 0) {
            *out_keeper = list[primary].addr;
            return true;
        }
    }

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    if (g_hbt_usb_autoreconnect_count > 0) {
        for (i = 0; i < g_hbt_usb_autoreconnect_count; i++) {
            bt_device_info_t info;

            memset(&info, 0, sizeof(info));
            if (bt_device_get_info(&g_hbt_usb_autoreconnect_list[i].addr, &info) == BT_STATUS_SUCCESS) {
                *out_keeper = g_hbt_usb_autoreconnect_list[i].addr;
                return true;
            }
        }
    }
#endif
    if (_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer)) {
        bt_device_info_t info;

        memset(&info, 0, sizeof(info));
        if (bt_device_get_info(&g_bt_usb_ctx.last_peer, &info) == BT_STATUS_SUCCESS) {
            *out_keeper = g_bt_usb_ctx.last_peer;
            return true;
        }
    }
    return false;
}

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
static void _hbt_usb_prune_autoreconnect_list_to_single_peer(const bt_addr_t *keep, const char *caller)
{
    int i;
    bt_addr_t keep_classic;
    const bt_addr_t *keep_eff = keep;
    char keep_str[BT_ADDR_STR_LEN];
    char keep_classic_str[BT_ADDR_STR_LEN];

    if (!keep || !_hbt_usb_bt_addr_is_nonzero(keep))
        return;

    /*
     * Dual/coexist: BLE pairing must not wipe Classic AR entries.
     * Resolve keep to Classic identity first (hbt_tests never prunes AR on BLE bond).
     */
    if (_hbt_usb_ble_adv_dual_mode()) {
        if (_hudi_hbt_usb_is_classic_bonded_device(keep)) {
            keep_eff = keep;
        } else if (_hbt_usb_try_resolve_canonical_classic_addr(keep, &keep_classic) &&
                   _hbt_usb_bt_addr_is_nonzero(&keep_classic)) {
            keep_eff = &keep_classic;
            bt_addr_to_string(keep, keep_str);
            bt_addr_to_string(&keep_classic, keep_classic_str);
        } else {
            bt_addr_to_string(keep, keep_str);
            return;
        }
    }

    for (i = g_hbt_usb_autoreconnect_count - 1; i >= 0; i--) {
        if (!_hbt_usb_peer_addr_matches(&g_hbt_usb_autoreconnect_list[i].addr, keep_eff))
            _hbt_usb_remove_peer_from_autoreconnect_list(&g_hbt_usb_autoreconnect_list[i].addr, caller);
    }
}
#endif

static void _hbt_usb_enforce_single_bond(const bt_addr_t *keep_addr, const char *reason_tag)
{
    bt_bonded_device_t list[32];
    int count = 32;
    bt_addr_t keepers[16];
    int keeper_count = 0;
    bt_addr_t keeper;
    char keeper_str[BT_ADDR_STR_LEN];
    int i;
    int removed = 0;
    int unique_phones = 0;
    const char *tag = reason_tag ? reason_tag : "single_bond";

    if (!_hbt_usb_single_bond_policy_enabled())
        return;

    if (bt_device_get_bonded_devices(list, &count) != BT_STATUS_SUCCESS)
        count = 0;

    unique_phones = _hbt_usb_count_unique_phone_peers(list, count);

    /*
     * Coexist: one phone often has 2 NV records (Classic + BLE). Count phones,
     * not raw bonds, so we do not prune the phone's second transport away.
     */
    if (!keep_addr || !_hbt_usb_bt_addr_is_nonzero(keep_addr)) {
        if (unique_phones <= 1) {
            if (count > 0) {
                _hbt_usb_single_bond_build_keeper_set(NULL, keepers, &keeper_count,
                    (int)(sizeof(keepers) / sizeof(keepers[0])));
                if (keeper_count > 0) {
                    g_bt_usb_ctx.last_peer = keepers[0];
                    g_bt_usb_ctx.ever_connected = true;
                    _hbt_usb_save_single_bond_keeper(&keepers[0]);
                }
            }
            return;
        }
    }

    _hbt_usb_single_bond_build_keeper_set(keep_addr, keepers, &keeper_count,
        (int)(sizeof(keepers) / sizeof(keepers[0])));
    if (keeper_count <= 0) {
        if (!_hbt_usb_single_bond_pick_keeper(&keeper))
            return;
        keepers[keeper_count++] = keeper;
        _hbt_usb_collect_peer_addrs_for_purge(&keeper, keepers, &keeper_count,
            (int)(sizeof(keepers) / sizeof(keepers[0])));
        _hbt_usb_single_bond_expand_keepers_for_same_phone(keepers, &keeper_count,
            (int)(sizeof(keepers) / sizeof(keepers[0])), list, count);
    } else {
        keeper = keepers[0];
    }

    bt_addr_to_string(&keeper, keeper_str);
    if (count <= 0) {
        if (bt_device_get_bonded_devices(list, &count) != BT_STATUS_SUCCESS)
            count = 0;
    }

    for (i = 0; i < count; i++) {
        char drop_str[BT_ADDR_STR_LEN];
        int st;
        int k;
        bool keep = false;

        if (_hbt_usb_addr_matches_any_keeper(&list[i].addr, keepers, keeper_count))
            continue;

        /* Name/alias grouping: do not drop the keeper phone's other transport. */
        for (k = 0; k < count && !keep; k++) {
            int kk;

            if (!_hbt_usb_addr_matches_any_keeper(&list[k].addr, keepers, keeper_count))
                continue;
            if (_hbt_usb_bonded_entries_same_phone(&list[i], &list[k]))
                keep = true;
            for (kk = 0; kk < keeper_count && !keep; kk++) {
                if (_hbt_usb_peer_addr_matches(&list[i].addr, &keepers[kk]))
                    keep = true;
            }
        }
        if (keep) {
            if (keeper_count < (int)(sizeof(keepers) / sizeof(keepers[0])) &&
                !_hbt_usb_addr_in_list(keepers, keeper_count, &list[i].addr))
                keepers[keeper_count++] = list[i].addr;
            continue;
        }

        bt_addr_to_string(&list[i].addr, drop_str);
        st = bt_device_delete_bonded_device(&list[i].addr);
        if (st == BT_STATUS_SUCCESS || st == BT_STATUS_BOND_NOT_FOUND) {
            removed++;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: single-bond [%s] removed extra bond %s ret=%d\n", tag, drop_str, st);
        } else {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb: single-bond [%s] remove extra bond %s failed: %d\n", tag, drop_str, st);
        }
    }

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    _hbt_usb_prune_autoreconnect_list_to_single_peer(&keeper, tag);
#endif

    count = 32;
    if (bt_device_get_bonded_devices(list, &count) == BT_STATUS_SUCCESS && count > 0) {
        int primary = _hbt_usb_single_bond_primary_bond_index(list, count);

        g_bt_usb_ctx.last_peer = list[(primary >= 0) ? primary : 0].addr;
        g_bt_usb_ctx.ever_connected = true;
        _hbt_usb_save_single_bond_keeper(&g_bt_usb_ctx.last_peer);
    } else if (_hbt_usb_bt_addr_is_nonzero(&keeper)) {
        g_bt_usb_ctx.last_peer = keeper;
        g_bt_usb_ctx.ever_connected = true;
        _hbt_usb_save_single_bond_keeper(&keeper);
    }

}

static void *_hbt_usb_single_bond_boot_thread(void *arg)
{
    (void)arg;

    (void)usleep((unsigned)HUDI_HBT_USB_SINGLE_BOND_BOOT_DELAY_MS * 1000U);
    g_hbt_usb_single_bond_boot_thread_armed = false;
    if (!_hbt_usb_single_bond_policy_enabled())
        return NULL;

    _hbt_usb_enforce_single_bond(NULL, "boot_prune");
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    _hbt_usb_seed_autoreconnect_from_bonded_if_empty("boot_prune");
    _hbt_usb_refresh_ble_hid_defer_policy_for_boot();
#endif
    return NULL;
}

static void _hbt_usb_schedule_single_bond_boot_prune(void)
{
    pthread_t tid;
    pthread_attr_t attr;

    if (!_hbt_usb_single_bond_policy_enabled() || g_hbt_usb_single_bond_boot_thread_armed)
        return;

    g_hbt_usb_single_bond_boot_thread_armed = true;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_single_bond_boot_thread, NULL) != 0) {
        g_hbt_usb_single_bond_boot_thread_armed = false;
        hudi_log(HUDI_LL_WARNING, "hbt_usb: single-bond boot prune thread failed\n");
    }
    pthread_attr_destroy(&attr);
}

static uint32_t _hbt_usb_now_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint32_t)(ts.tv_sec * 1000U + (uint32_t)(ts.tv_nsec / 1000000U));
}

static bool _hbt_usb_purge_in_cooldown(const bt_addr_t *addr)
{
    uint32_t now = _hbt_usb_now_ms();
    int i;

    if (!addr)
        return false;
    for (i = 0; i < g_hbt_usb_purge_cooldown_count; i++) {
        if (!_hbt_usb_peer_addr_matches(addr, &g_hbt_usb_purge_cooldown_addrs[i]))
            continue;
        if ((now - g_hbt_usb_purge_cooldown_ms[i]) < HUDI_HBT_USB_PURGE_COOLDOWN_MS)
            return true;
    }
    return false;
}

static void _hbt_usb_purge_mark_cooldown(const bt_addr_t *targets, int target_count)
{
    uint32_t now = _hbt_usb_now_ms();
    int i;

    for (i = 0; i < target_count; i++) {
        int slot = -1;
        int j;

        for (j = 0; j < g_hbt_usb_purge_cooldown_count; j++) {
            if (_hbt_usb_peer_addr_matches(&targets[i], &g_hbt_usb_purge_cooldown_addrs[j])) {
                slot = j;
                break;
            }
        }
        if (slot < 0) {
            if (g_hbt_usb_purge_cooldown_count <
                (int)(sizeof(g_hbt_usb_purge_cooldown_addrs) /
                      sizeof(g_hbt_usb_purge_cooldown_addrs[0]))) {
                slot = g_hbt_usb_purge_cooldown_count++;
            } else {
                slot = 0; /* overwrite oldest slot */
            }
            g_hbt_usb_purge_cooldown_addrs[slot] = targets[i];
        }
        g_hbt_usb_purge_cooldown_ms[slot] = now;
    }
}

/*
 * delete_from_stack=false: bond already removed by stack (pairing_complete reason=0).
 * Only clear HUDI caches ?? calling delete again re-fires DEV_UNPAIRED forever.
 */
static void _hbt_usb_purge_peer_bond_ex(const bt_addr_t *addr, const char *reason_tag,
    bool delete_from_stack)
{
    bt_addr_t targets[16];
    int target_count = 0;
    char addr_str[BT_ADDR_STR_LEN];
    int i;
    int deleted = 0;

    if (!addr)
        return;

    bt_addr_to_string(addr, addr_str);
    if (g_hbt_usb_purge_peer_bond_busy) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: purge peer bond skip reentrant %s (%s)\n",
            addr_str, reason_tag ? reason_tag : "unspecified");
        return;
    }
    if (_hbt_usb_purge_in_cooldown(addr)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: purge peer bond skip cooldown %s (%s)\n",
            addr_str, reason_tag ? reason_tag : "unspecified");
        return;
    }
    g_hbt_usb_purge_peer_bond_busy = true;

    _hbt_usb_collect_peer_addrs_for_purge(addr, targets, &target_count,
        (int)(sizeof(targets) / sizeof(targets[0])));

    if (delete_from_stack) {
        for (i = 0; i < target_count; i++) {
            int st = bt_device_delete_bonded_device(&targets[i]);
            char tstr[BT_ADDR_STR_LEN];

            bt_addr_to_string(&targets[i], tstr);
            if (st == BT_STATUS_SUCCESS || st == BT_STATUS_BOND_NOT_FOUND) {
                deleted++;
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: purge deleted bond %s ret=%d\n", tstr, st);
            } else {
                hudi_log(HUDI_LL_WARNING, "hbt_usb: purge delete bond %s failed: %d\n", tstr, st);
            }
        }
    }

    _hudi_hbt_usb_clear_pairing_failure(addr);

    if (_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer)) {
        for (i = 0; i < target_count; i++) {
            if (_hbt_usb_peer_addr_matches(&g_bt_usb_ctx.last_peer, &targets[i])) {
                memset(&g_bt_usb_ctx.last_peer, 0, sizeof(g_bt_usb_ctx.last_peer));
                g_bt_usb_ctx.ever_connected = false;
                break;
            }
        }
    }

    _hbt_usb_clear_canonical_aliases_for_addrs(targets, target_count);

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    for (i = g_hbt_usb_autoreconnect_count - 1; i >= 0; i--) {
        int j;

        for (j = 0; j < target_count; j++) {
            if (_hbt_usb_peer_addr_matches(&g_hbt_usb_autoreconnect_list[i].addr, &targets[j])) {
                _hbt_usb_remove_peer_from_autoreconnect_list(&g_hbt_usb_autoreconnect_list[i].addr,
                    reason_tag);
                break;
            }
        }
    }
#endif

    _hbt_usb_purge_mark_cooldown(targets, target_count);

    hudi_log(HUDI_LL_NOTICE, "hbt_usb: purge peer bond done %s targets=%d deleted=%d\n",
        addr_str, target_count, deleted);
    g_hbt_usb_purge_peer_bond_busy = false;
}

static void _hbt_usb_purge_peer_bond(const bt_addr_t *addr, const char *reason_tag)
{
    _hbt_usb_purge_peer_bond_ex(addr, reason_tag, true);
}

#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
static void _hbt_usb_hid_wipe_bonds_for_unpair(const bt_addr_t *addr, const char *tag)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int i;
    int st;
    int removed = 0;
    const char *reason = tag ? tag : "hid_unpair";

    if (addr && _hbt_usb_bt_addr_is_nonzero(addr))
        _hbt_usb_purge_peer_bond(addr, reason);
    if (_hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_last_le_addr) &&
        (!addr || !_hbt_usb_peer_addr_matches(addr, &g_hbt_usb_last_le_addr)))
        _hbt_usb_purge_peer_bond(&g_hbt_usb_last_le_addr, reason);

    if (bt_device_get_bonded_devices(list, &count) == BT_STATUS_SUCCESS) {
        for (i = 0; i < count; i++) {
            char s[BT_ADDR_STR_LEN];

            bt_addr_to_string(&list[i].addr, s);
            st = bt_device_delete_bonded_device(&list[i].addr);
            if (st == BT_STATUS_SUCCESS || st == BT_STATUS_BOND_NOT_FOUND || st == 19) {
                removed++;
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: %s wipe bonded %s type=%d ret=%d\n",
                    reason, s, (int)list[i].type, st);
            } else {
                hudi_log(HUDI_LL_WARNING,
                    "hbt_usb: %s wipe bonded %s type=%d failed: %d\n",
                    reason, s, (int)list[i].type, st);
            }
        }
    } else {
        count = 0;
    }

    st = bt_device_delete_all_bonded_devices();
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: %s delete_all_bonded_devices ret=%d listed=%d removed=%d\n",
        reason, st, count, removed);

    memset(&g_bt_usb_ctx.last_peer, 0, sizeof(g_bt_usb_ctx.last_peer));
    g_bt_usb_ctx.ever_connected = false;
}

static void _hbt_usb_hid_finish_pending_unpair(const bt_addr_t *addr)
{
    if (!g_hbt_usb_hid_unpair_pending)
        return;

    if (addr && _hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_hid_unpair_addr) &&
        !_hbt_usb_peer_addr_matches(addr, &g_hbt_usb_hid_unpair_addr))
        return;

    hudi_log(HUDI_LL_NOTICE, "hbt_usb: hid unpair after ACL down\n");
    _hbt_usb_hid_wipe_bonds_for_unpair(
        _hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_hid_unpair_addr) ?
            &g_hbt_usb_hid_unpair_addr : addr,
        "hid_unpair_after_disc");
    g_hbt_usb_hid_unpair_pending = false;
    memset(&g_hbt_usb_hid_unpair_addr, 0, sizeof(g_hbt_usb_hid_unpair_addr));
}
#endif

static void _hudi_bluetooth_hbt_usb_force_local_io_cap_none(const char *caller_tag)
{
    bt_io_cap_t io_cap = BT_IO_CAP_NONE;
    bt_api_property_t io_prop;
    int io_st;

    io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
    io_prop.len = sizeof(bt_io_cap_t);
    io_prop.val = &io_cap;
    io_st = bt_adapter_set_property(&io_prop);
    if (io_st != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_DEBUG, "hbt_usb: %s set LOCAL_IO_CAPS(BT_IO_CAP_NONE) st=%d\n",
            caller_tag ? caller_tag : "io_cap", io_st);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: %s LOCAL_IO_CAPS=BT_IO_CAP_NONE applied\n",
            caller_tag ? caller_tag : "io_cap");
    }
}

static void _hudi_bluetooth_hbt_usb_force_ble_io_cap_none(const char *caller_tag)
{
    bt_io_cap_t io_cap = BT_IO_CAP_NONE;
    bt_api_property_t io_prop;
    int io_st;

    io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS_BLE;
    io_prop.len = sizeof(bt_io_cap_t);
    io_prop.val = &io_cap;
    io_st = bt_adapter_set_property(&io_prop);
    if (io_st != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_DEBUG, "hbt_usb: %s set LOCAL_IO_CAPS_BLE(BT_IO_CAP_NONE) st=%d\n",
            caller_tag ? caller_tag : "ble_io_cap", io_st);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: %s LOCAL_IO_CAPS_BLE=BT_IO_CAP_NONE applied (Just Works SMP)\n",
            caller_tag ? caller_tag : "ble_io_cap");
    }
}

/*
 * IO caps must be applied after adapter/stack is ON. Pre-enable calls often get
 * BT_STATUS_NOT_READY(2) and leave default DisplayOnly -> Nova/Huawei HID encrypt fails.
 */
static void _hbt_usb_apply_ble_only_io_caps_with_retry(const char *caller_tag)
{
    int attempt;
    bool ble_ok = false;
    bool classic_ok = false;
    const char *tag = caller_tag ? caller_tag : "io_cap_retry";

    if (!_hbt_usb_transport_ble_enabled())
        return;

    for (attempt = 0; attempt < 50; attempt++) {
        bt_io_cap_t io_cap = BT_IO_CAP_NONE;
        bt_api_property_t io_prop;
        int io_st;

        if (!ble_ok) {
            io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS_BLE;
            io_prop.len = sizeof(bt_io_cap_t);
            io_prop.val = &io_cap;
            io_st = bt_adapter_set_property(&io_prop);
            if (io_st == BT_STATUS_SUCCESS)
                ble_ok = true;
        }
        if (!_hbt_usb_transport_classic_enabled() && !classic_ok) {
            io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
            io_prop.len = sizeof(bt_io_cap_t);
            io_prop.val = &io_cap;
            io_st = bt_adapter_set_property(&io_prop);
            if (io_st == BT_STATUS_SUCCESS)
                classic_ok = true;
        }
        if (ble_ok && (_hbt_usb_transport_classic_enabled() || classic_ok))
            break;
        usleep(100000);
    }

    if (ble_ok) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: %s LOCAL_IO_CAPS_BLE=BT_IO_CAP_NONE OK (attempts=%d)\n", tag, attempt + 1);
    } else {
        hudi_log(HUDI_LL_WARNING,
            "hbt_usb: %s LOCAL_IO_CAPS_BLE apply failed after retries (Nova encrypt may fail)\n", tag);
    }
    if (!_hbt_usb_transport_classic_enabled()) {
        if (classic_ok) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: %s LOCAL_IO_CAPS=BT_IO_CAP_NONE OK (attempts=%d)\n", tag, attempt + 1);
        } else {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb: %s LOCAL_IO_CAPS apply failed after retries\n", tag);
        }
    }
}

static void _hudi_bluetooth_hbt_usb_force_ble_only_io_caps(const char *caller_tag)
{
    if (!_hbt_usb_transport_ble_enabled())
        return;
    if (g_bt_usb_ctx.adapter_enabled) {
        _hbt_usb_apply_ble_only_io_caps_with_retry(caller_tag);
        return;
    }
    _hudi_bluetooth_hbt_usb_force_ble_io_cap_none(caller_tag);
    if (!_hbt_usb_transport_classic_enabled())
        _hudi_bluetooth_hbt_usb_force_local_io_cap_none(caller_tag);
}

/* main.c bleconnparam / scan_rsp PPC 9/9: 11.25ms interval for AIC8800 compat */
static void _hbt_usb_ble_request_conn_param_compat(const bt_addr_t *addr, const char *reason)
{
    bt_ble_conn_params_t params;
    bt_ble_conn_status_t info;
    int st;
    int prio_st;

    if (!addr)
        return;

    /* Prefer low-latency HID reverse-control over balanced/power-save. */
    prio_st = bt_ble_set_connection_priority(addr, BT_BLE_CONN_PRIORITY_HIGH);
    hudi_log((prio_st == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_DEBUG,
        "hbt_usb: conn priority HIGH %s st=%d (%s)\n",
        reason ? reason : "compat", prio_st,
        bt_get_error_string((bt_status_t)prio_st));

    memset(&params, 0, sizeof(params));
    params.min_conn_interval = 9;
    params.max_conn_interval = 9;
    params.conn_latency = 0;
    params.sup_timeout = 500;
    st = bt_ble_request_conn_param_update(addr, &params);
    hudi_log((st == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_DEBUG,
        "hbt_usb: conn param update %s 9/9 st=%d (%s)\n",
        reason ? reason : "compat", st, bt_get_error_string((bt_status_t)st));

    if (bt_ble_get_connection_info(addr, &info) == BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: conn info %s interval=%u latency=%u mtu=%u\n",
            reason ? reason : "compat",
            (unsigned)info.conn_interval, (unsigned)info.conn_latency,
            (unsigned)info.mtu);
    }
}

static void _hbt_usb_first_pair_hid_attach_cancel(void)
{
    g_hbt_usb_wait_hid_attach_after_pair = false;
    g_hbt_usb_first_pair_poll_gen++;
}

static void *_hbt_usb_first_pair_hid_attach_poll_thread(void *arg)
{
    unsigned gen = (unsigned)(uintptr_t)arg;
    bt_addr_t peer;
    unsigned waited_ms = 0;
    bool compat_requested = false;
    const unsigned poll_ms = (unsigned)HUDI_HBT_USB_FIRST_PAIR_HID_POLL_MS;
    const unsigned grace_ms = (unsigned)HUDI_HBT_USB_FIRST_PAIR_HID_ATTACH_GRACE_MS;

    peer = g_hbt_usb_first_pair_poll_addr;
    while (waited_ms < grace_ms) {
        bt_ble_conn_status_t info;
        bt_ble_security_level_t sec = BT_BLE_SECURITY_LEVEL_UNKNOWN;

        if (gen != g_hbt_usb_first_pair_poll_gen || !g_hbt_usb_wait_hid_attach_after_pair)
            return NULL;
        if (g_hbt_usb_hid_activity_seen) {
            _hbt_usb_hid_maybe_notify_connected("first_pair_poll_activity");
            _hbt_usb_first_pair_hid_attach_cancel();
            return NULL;
        }
        if (_hbt_usb_bt_addr_is_nonzero(&peer) &&
            bt_ble_get_connection_info(&peer, &info) == BT_STATUS_SUCCESS &&
            info.state == BT_BLE_CONN_STATE_CONNECTED) {
            /* Request 9/9 once. Repeating it every poll fights the phone
             * (0x000c <-> 0x0009) and floods HCI/logs. */
            if (!compat_requested) {
                _hbt_usb_ble_request_conn_param_compat(&peer, "first_pair_poll");
                compat_requested = true;
            }
            (void)bt_ble_set_security_level(&peer, BT_BLE_SECURITY_LEVEL_2);
            if (bt_ble_get_security_level(&peer, &sec) == BT_STATUS_SUCCESS &&
                sec >= BT_BLE_SECURITY_LEVEL_2)
                _hbt_usb_hid_maybe_notify_connected("first_pair_poll_encrypted");
        }
        usleep(poll_ms * 1000U);
        waited_ms += poll_ms;
    }
    if (gen == g_hbt_usb_first_pair_poll_gen && g_hbt_usb_wait_hid_attach_after_pair) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: first-pair HID attach grace expired; Nova/Huawei: tap Input device on phone BT settings\n");
    }
    return NULL;
}

static void _hbt_usb_first_pair_hid_attach_arm(const bt_addr_t *addr)
{
    pthread_t tid;
    pthread_attr_t attr;
    unsigned gen;

    if (!addr || !_hbt_usb_transport_ble_enabled() || !g_hbt_usb_hid_inited)
        return;

    g_hbt_usb_first_pair_poll_addr = *addr;
    g_hbt_usb_wait_hid_attach_after_pair = true;
    gen = ++g_hbt_usb_first_pair_poll_gen;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_first_pair_hid_attach_poll_thread,
            (void *)(uintptr_t)gen) != 0) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: first-pair HID attach poll thread failed\n");
    } else {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: first-pair HID attach poll armed grace=%ums poll=%ums\n",
            (unsigned)HUDI_HBT_USB_FIRST_PAIR_HID_ATTACH_GRACE_MS,
            (unsigned)HUDI_HBT_USB_FIRST_PAIR_HID_POLL_MS);
    }
    pthread_attr_destroy(&attr);
}

static bool _hbt_usb_is_ble_only_classic_addr(const bt_addr_t *addr, const bt_device_info_t *info)
{
    bt_device_info_t tmp;

    if (!addr || _hbt_usb_transport_classic_enabled())
        return false;
    if (info)
        return info->type == BT_DEVICE_TYPE_BREDR;
    memset(&tmp, 0, sizeof(tmp));
    return bt_device_get_info(addr, &tmp) == BT_STATUS_SUCCESS && tmp.type == BT_DEVICE_TYPE_BREDR;
}

/* ---------- Callbacks: parity with hbt_tests main.c (bt_api_test_main !g_api_initialized path) ---------- */

static void _hudi_bluetooth_on_pairing_request(const bt_addr_t *addr, bt_pairing_type_t type, uint32_t passkey,
    bt_io_cap_t io_cap)
{
    char addr_str[BT_ADDR_STR_LEN];
    int status = BT_STATUS_SUCCESS;
    bt_device_info_t device_info;
    bt_addr_t canonical_classic;
    bool is_ble_transport = false;

    if (!addr) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb trace: on_pairing_request addr=NULL\n");
        return;
    }
    bt_addr_to_string(addr, addr_str);
    memset(&device_info, 0, sizeof(device_info));
    memset(&canonical_classic, 0, sizeof(canonical_classic));
    if (bt_device_get_info(addr, &device_info) == BT_STATUS_SUCCESS) {
        is_ble_transport = (device_info.type == BT_DEVICE_TYPE_BLE);
    }
    /*
     * If you see USER_CONFIRMATION in kernel log but never this line, HBT HAL ssp_request_cb
     * did not invoke the app on_pairing_request (or pairing cb never registered).
     */
    hudi_log(HUDI_LL_ERROR, "hbt_usb trace: on_pairing_request entry %s type=%d passkey=%u io_cap=%d\n", addr_str,
        (int)type, (unsigned)passkey, (int)io_cap);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Pairing request from %s, type=%d, passkey=%u, io_cap=%d\n", addr_str,
        (int)type, (unsigned)passkey, (int)io_cap);

    if (is_ble_transport) {
        if (_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical_classic))
            _hbt_usb_bind_ble_alias_to_classic(addr, &canonical_classic, "unified_ssp_request");
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb:   unified SSP callback is carrying a BLE security request; skip Classic IO-cap override\n");

        if (type == BT_PAIRING_TYPE_SSP_NUMERIC_COMPARISON) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb:   BLE Numeric Comparison (passkey=%u); confirming on BLE path\n", (unsigned)passkey);
            status = bt_ble_confirm_pairing(addr, true);
        } else if (type == BT_PAIRING_TYPE_SSP_JUST_WORKS) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE Just Works / consent request\n");
            status = bt_ble_accept_pairing(addr, true);
        } else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_ENTRY) {
            if (passkey > 0 && passkey <= 999999) {
                status = bt_ble_input_passkey(addr, passkey);
                if (status == BT_STATUS_SUCCESS)
                    hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE passkey reply sent\n");
                else
                    hudi_log(HUDI_LL_WARNING, "hbt_usb:   BLE passkey reply failed %d\n", status);
            } else {
                hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE passkey entry required for %s (6-digit)\n", addr_str);
            }
        } else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_NOTIFICATION) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE passkey notification: %06u\n", (unsigned)passkey);
            status = BT_STATUS_SUCCESS;
        } else {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE pairing type %d fallback -> grant security\n", (int)type);
            status = bt_ble_accept_pairing(addr, true);
        }

        if (status != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb:   BLE pairing reply failed %d (%s)\n", status,
                bt_get_error_string((bt_status_t)status));
        }
        return;
    }

    /* Keep parity with rf_apply: force NoInputNoOutput to avoid DisplayYesNo auth mismatch on re-pair. */
    _hudi_bluetooth_hbt_usb_force_local_io_cap_none("pairing_request");

    if (type == BT_PAIRING_TYPE_SSP_NUMERIC_COMPARISON) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb:   Numeric Comparison (passkey=%u); tap Pair on phone if prompted\n", (unsigned)passkey);
        status = bt_classic_accept_pairing(addr, true);
        if (status != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb trace: bt_classic_accept_pairing(NC) failed st=%d (%s)\n", status,
                bt_get_error_string((bt_status_t)status));
        } else {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: bt_classic_accept_pairing(NC) OK\n");
        }
    } else if (type == BT_PAIRING_TYPE_SSP_JUST_WORKS) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Just Works pairing (stack auto-accept)\n");
        status = bt_classic_accept_pairing(addr, true);
        if (status != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb:   bt_classic_accept_pairing(JW) failed %d\n", status);
        }
    } else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_ENTRY) {
        if (passkey > 0 && passkey <= 999999) {
            status = bt_classic_passkey_reply(addr, true, passkey);
            if (status == BT_STATUS_SUCCESS)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb:   passkey reply sent\n");
            else
                hudi_log(HUDI_LL_WARNING, "hbt_usb:   passkey reply failed %d\n", status);
        } else {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   passkey entry required for %s (6-digit)\n", addr_str);
        }
    } else if (type == BT_PAIRING_TYPE_SSP_PASSKEY_NOTIFICATION) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Passkey notification: %06u\n", (unsigned)passkey);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   pairing type %d not auto-handled\n", (int)type);
        status = bt_classic_accept_pairing(addr, true);
        if (status != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb:   bt_classic_accept_pairing(default) failed %d\n", status);
        }
    }
}

static void _hudi_bluetooth_on_classic_passkey_request(const bt_addr_t *addr)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb trace: on_classic_passkey_request addr=NULL\n");
        return;
    }
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_ERROR, "hbt_usb trace: on_classic_passkey_request entry %s\n", addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Classic passkey input required from %s (manual entry if needed)\n", addr_str);
}

static bool _hbt_usb_bt_addr_is_nonzero(const bt_addr_t *a)
{
    static const bt_addr_t z;

    if (!a)
        return false;
    return memcmp(a, &z, sizeof(bt_addr_t)) != 0;
}

static void _hudi_bluetooth_on_ble_adv_state_changed(bool advertising)
{
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: BLE advertising state changed -> %s\n",
        advertising ? "ON" : "OFF");
}

#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT

static bool _hbt_usb_ble_attach_snap_classic_audio_ready(const bt_addr_t *peer, bool *a2dp_ok, bool *hfp_ok)
{
    bt_hfp_client_connection_state_t hst;
    bt_a2dp_connection_state_t ast;

    *a2dp_ok = false;
    *hfp_ok = false;
    if (!peer || !_hbt_usb_bt_addr_is_nonzero(peer))
        return false;
    if (bt_hfp_client_get_connection_state(peer, &hst) == BT_STATUS_SUCCESS) {
        if (hst == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
            hst == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED)
            *hfp_ok = true;
    }
    if (bt_a2dp_get_connection_state(&ast) == BT_STATUS_SUCCESS &&
        ast == BT_A2DP_CONNECTION_STATE_CONNECTED)
        *a2dp_ok = true;
#if HUDI_HBT_USB_BLE_ATTACH_ADV_REQUIRE_HFP
    return *a2dp_ok && *hfp_ok;
#else
    return *a2dp_ok;
#endif
}

static bool _hbt_usb_autoreconnect_snap_classic_profiles_ready(const bt_addr_t *peer, bool *a2dp_ok, bool *hfp_ok)
{
    bt_hfp_client_connection_state_t hst;
    bt_a2dp_connection_state_t ast;

    *a2dp_ok = false;
    *hfp_ok = false;
    if (!peer || !_hbt_usb_bt_addr_is_nonzero(peer))
        return false;
    if (bt_hfp_client_get_connection_state(peer, &hst) == BT_STATUS_SUCCESS) {
        if (hst == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
            hst == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED)
            *hfp_ok = true;
    }
    if (bt_a2dp_get_connection_state(&ast) == BT_STATUS_SUCCESS &&
        ast == BT_A2DP_CONNECTION_STATE_CONNECTED)
        *a2dp_ok = true;
    return *a2dp_ok && *hfp_ok;
}

static bool _hbt_usb_autoreconnect_wait_ready(const bt_addr_t *peer, unsigned max_ms, bool require_profiles,
    bool *out_connected, bool *out_a2dp_ok, bool *out_hfp_ok)
{
    unsigned waited_ms = 0;
    bool connected = false;
    bool a2dp_ok = false;
    bool hfp_ok = false;

    if (out_connected)
        *out_connected = false;
    if (out_a2dp_ok)
        *out_a2dp_ok = false;
    if (out_hfp_ok)
        *out_hfp_ok = false;

    while (waited_ms < max_ms) {
        connected = false;
        if (bt_device_is_connected(peer, &connected) == BT_STATUS_SUCCESS && connected) {
            if (!require_profiles || _hbt_usb_autoreconnect_snap_classic_profiles_ready(peer, &a2dp_ok, &hfp_ok)) {
                if (out_connected)
                    *out_connected = true;
                if (out_a2dp_ok)
                    *out_a2dp_ok = a2dp_ok;
                if (out_hfp_ok)
                    *out_hfp_ok = hfp_ok;
                return true;
            }
        }
        (void)usleep(150000);
        waited_ms += 150;
    }

    connected = false;
    if (bt_device_is_connected(peer, &connected) == BT_STATUS_SUCCESS && connected && require_profiles)
        (void)_hbt_usb_autoreconnect_snap_classic_profiles_ready(peer, &a2dp_ok, &hfp_ok);

    if (out_connected)
        *out_connected = connected;
    if (out_a2dp_ok)
        *out_a2dp_ok = a2dp_ok;
    if (out_hfp_ok)
        *out_hfp_ok = hfp_ok;
    return false;
}

static void _hbt_usb_ble_start_attach_adv_now_internal(bool require_audio_ready)
{
    bt_ble_adv_params_t adv_params;
    bt_ble_adv_callbacks_t adv_callbacks;
    bool adv_on = false;
    bool a2dp_ok = false;
    bool hfp_ok = false;
    bool connected = false;
    int ret;

    if (!_hbt_usb_transport_ble_enabled())
        return;

    if (!g_hbt_usb_ble_attach_adv_waiting_classic)
        return;

    ret = bt_ble_is_advertising(&adv_on);
    if (ret == BT_STATUS_SUCCESS && adv_on) {
        g_hbt_usb_ble_attach_adv_waiting_classic = false;
        return;
    }

    if (require_audio_ready) {
        if (!_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer) ||
            bt_device_is_connected(&g_bt_usb_ctx.last_peer, &connected) != BT_STATUS_SUCCESS || !connected)
            return;
        if (!_hbt_usb_ble_attach_snap_classic_audio_ready(&g_bt_usb_ctx.last_peer, &a2dp_ok, &hfp_ok)) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: BLE attach adv skip (Classic audio not ready a2dp=%d hfp=%d require_hfp=%d)\n",
                (int)a2dp_ok, (int)hfp_ok, HUDI_HBT_USB_BLE_ATTACH_ADV_REQUIRE_HFP);
            return;
        }
    } else {
        /* Fallback: start connectable adv if Classic ACL still up; else allow BLE-only attach. */
        if (_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer)) {
            if (bt_device_is_connected(&g_bt_usb_ctx.last_peer, &connected) != BT_STATUS_SUCCESS ||
                !connected)
                return;
        }
    }

    pthread_mutex_lock(&g_hbt_usb_ble_attach_adv_mtx);
    g_hbt_usb_ble_attach_adv_fb_gen++;
    pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.adv_interval_min = 160;
    adv_params.adv_interval_max = 320;
    adv_params.adv_type = 0;
    adv_params.own_addr_type = 0;
    adv_params.channel_map = 0x07;
    adv_params.adv_filter_policy = 0;
    memset(&adv_callbacks, 0, sizeof(adv_callbacks));
    adv_callbacks.on_adv_state_changed = _hudi_bluetooth_on_ble_adv_state_changed;

    {
        char adv_name[32];
        bool name_in_adv = false;

        if (bt_adapter_get_name(adv_name, sizeof(adv_name)) != BT_STATUS_SUCCESS)
            adv_name[0] = '\0';
        if (adv_name[0] == '\0')
            (void)snprintf(adv_name, sizeof(adv_name), "HBT_USB");
        /* attach_hid dual path puts complete local name in adv when it fits. */
        name_in_adv = (strnlen(adv_name, 20) > 0);
        ret = _hbt_usb_hid_set_scan_rsp_slave_conn_range_compat(adv_name, name_in_adv);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb: BLE attach adv set_scan_rsp (slave_conn_range_compat) failed: %d\n", ret);
        }
    }

    ret = bt_ble_start_advertising(&adv_params, &adv_callbacks);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: BLE connectable adv start (%s) ret=%d\n",
#if HUDI_HBT_USB_BLE_ATTACH_ADV_REQUIRE_HFP
        require_audio_ready ? "ACL+A2DP+HFP+settle" : "fallback / ACL-only",
#else
        require_audio_ready ? "ACL+A2DP+settle" : "fallback / ACL-only",
#endif
        ret);
    if (ret == BT_STATUS_SUCCESS || ret == BT_STATUS_DONE)
        g_hbt_usb_ble_attach_adv_waiting_classic = false;
}

static void *_hbt_usb_ble_attach_adv_delay_thread(void *arg)
{
    unsigned my_gen = (unsigned)(uintptr_t)arg;
    bool a2dp_ok;
    bool hfp_ok;
    bool connected;

    usleep(HUDI_HBT_USB_BLE_ATTACH_ADV_AFTER_AUDIO_DELAY_US);

    pthread_mutex_lock(&g_hbt_usb_ble_attach_adv_mtx);
    if (my_gen != g_hbt_usb_ble_attach_adv_delay_gen) {
        pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);
        return NULL;
    }
    pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);

    if (!g_hbt_usb_ble_attach_adv_waiting_classic)
        return NULL;
    if (!_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer) ||
        bt_device_is_connected(&g_bt_usb_ctx.last_peer, &connected) != BT_STATUS_SUCCESS || !connected)
        return NULL;
    if (!_hbt_usb_ble_attach_snap_classic_audio_ready(&g_bt_usb_ctx.last_peer, &a2dp_ok, &hfp_ok))
        return NULL;

    _hbt_usb_ble_start_attach_adv_now_internal(true);
    return NULL;
}

static void *_hbt_usb_ble_attach_adv_fb_thread(void *arg)
{
    unsigned my_fb = (unsigned)(uintptr_t)arg;

    usleep(HUDI_HBT_USB_BLE_ATTACH_ADV_FALLBACK_US);
    pthread_mutex_lock(&g_hbt_usb_ble_attach_adv_mtx);
    if (my_fb != g_hbt_usb_ble_attach_adv_fb_gen) {
        pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);
        return NULL;
    }
    pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);

    if (g_hbt_usb_ble_attach_adv_waiting_classic) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: BLE attach adv fallback timeout, starting adv without full audio readiness\n");
        _hbt_usb_ble_start_attach_adv_now_internal(false);
    }
    return NULL;
}

static void _hbt_usb_ble_attach_adv_arm_fallback_watchdog(void)
{
    pthread_t tid;
    unsigned fg;
    int e;

    pthread_mutex_lock(&g_hbt_usb_ble_attach_adv_mtx);
    g_hbt_usb_ble_attach_adv_fb_gen++;
    fg = g_hbt_usb_ble_attach_adv_fb_gen;
    pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);

    e = pthread_create(&tid, NULL, _hbt_usb_ble_attach_adv_fb_thread, (void *)(uintptr_t)fg);
    if (e != 0)
        hudi_log(HUDI_LL_ERROR, "hbt_usb: BLE attach adv fallback pthread_create failed %d\n", e);
    else
        (void)pthread_detach(tid);
}

static void _hbt_usb_ble_attach_adv_try_schedule_start(void)
{
    pthread_t tid;
    unsigned my_gen;
    int e;
    bool a2dp_ok;
    bool hfp_ok;
    bool connected = false;

    if (!g_hbt_usb_ble_attach_adv_waiting_classic)
        return;
    if (!_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer))
        return;
    if (bt_device_is_connected(&g_bt_usb_ctx.last_peer, &connected) != BT_STATUS_SUCCESS || !connected)
        return;
    if (!_hbt_usb_ble_attach_snap_classic_audio_ready(&g_bt_usb_ctx.last_peer, &a2dp_ok, &hfp_ok))
        return;

    pthread_mutex_lock(&g_hbt_usb_ble_attach_adv_mtx);
    g_hbt_usb_ble_attach_adv_delay_gen++;
    my_gen = g_hbt_usb_ble_attach_adv_delay_gen;
    pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);

    e = pthread_create(&tid, NULL, _hbt_usb_ble_attach_adv_delay_thread, (void *)(uintptr_t)my_gen);
    if (e != 0) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb: BLE attach adv delay pthread_create failed %d\n", e);
        return;
    }
    (void)pthread_detach(tid);
}

static void _hbt_usb_ble_maybe_start_delayed_attach_adv(void)
{
    bool adv_on = false;
    int ret;

    if (!g_hbt_usb_ble_attach_adv_waiting_classic)
        return;
    ret = bt_ble_is_advertising(&adv_on);
    if (ret == BT_STATUS_SUCCESS && adv_on) {
        g_hbt_usb_ble_attach_adv_waiting_classic = false;
        return;
    }
    _hbt_usb_ble_attach_adv_try_schedule_start();
}

static void _hbt_usb_ble_attach_adv_shutdown_pending(void)
{
    pthread_mutex_lock(&g_hbt_usb_ble_attach_adv_mtx);
    g_hbt_usb_ble_attach_adv_delay_gen++;
    g_hbt_usb_ble_attach_adv_fb_gen++;
    pthread_mutex_unlock(&g_hbt_usb_ble_attach_adv_mtx);
}
#else
static void _hbt_usb_ble_maybe_start_delayed_attach_adv(void)
{
}
#endif /* HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT */

static void _hudi_bluetooth_on_pairing_complete(const bt_addr_t *addr, bool success, int reason)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb trace: on_pairing_complete addr=NULL success=%d\n", success ? 1 : 0);
        return;
    }
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: on_pairing_complete %s success=%d reason=%d\n", addr_str,
        success ? 1 : 0, reason);

    if (success) {
        bool classic_bonded = _hudi_hbt_usb_is_classic_bonded_device(addr);

        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Pairing SUCCESS: %s\n", addr_str);
        _hudi_hbt_usb_clear_pairing_failure(addr);
        /*
         * Dual/coexist: bond-list lag right after key write can reject last_peer;
         * treat live Classic ACL as classic for this addr (hbt_tests ACL parity).
         */
        if (_hbt_usb_ble_adv_dual_mode() && !classic_bonded && g_hbt_usb_hid_classic_acl_valid &&
            bt_addr_equal(addr, &g_hbt_usb_hid_classic_acl_addr))
            classic_bonded = true;
        _hbt_usb_set_last_peer_if_classic(addr, NULL, classic_bonded, "classic_pairing_complete");
        /*
         * Dual/coexist: BLE bond complete is also delivered on Classic pairing_cb
         * (transport=LE). Do not run classic_pair_success single-bond/AR prune with
         * a BLE keeper ? that wiped autoreconnect_list (hbt_tests never does this).
         */
        if (_hbt_usb_ble_adv_dual_mode() && !classic_bonded) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: dual skip classic_pair_success single-bond for non-classic %s "
                "(BLE path uses ble_pair_success)\n",
                addr_str);
        } else {
            _hbt_usb_enforce_single_bond(addr, "classic_pair_success");
        }
    } else if (reason == 0) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Bond REMOVED for %s\n", addr_str);
        /* Stack already unpaired this addr. Local cache cleanup only ?? delete would
         * re-enter BTA_DM_DEV_UNPAIRED / HID VUP and spam CLASSIC_KEY_TRACE. */
        _hbt_usb_purge_peer_bond_ex(addr, "bond_removed", false);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Pairing FAILED: %s\n", addr_str);
        _hudi_hbt_usb_record_pairing_failure(addr);
        if (_hbt_usb_should_purge_on_pairing_failure(reason))
            _hbt_usb_purge_peer_bond(addr, "pairing_auth_failure");
    }

    if (!success && _hbt_usb_autoreconnect_stage_matches(addr)) {
        _hbt_usb_log_autoreconnect_stage_context("pairing/auth failure during", addr);
    }

    if (!success && reason != 0) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   reason: %d (%s)\n", reason,
            bt_get_error_string((bt_status_t)reason));
        if (reason == 9 || reason == 5)
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb:   HINT: stale bond cleared on device; retry pairing from phone\n");
    }

    if (g_hbt_usb_connect_pairing_pending && bt_addr_equal(addr, &g_hbt_usb_connect_pairing_addr))
        g_hbt_usb_connect_pairing_pending = false;

    if (g_hbt_usb_pending_profile_connect && bt_addr_equal(addr, &g_hbt_usb_pending_profile_connect_addr)) {
        bool was_incoming = g_hbt_usb_incoming_connection;
        bool connected = false;

        g_hbt_usb_pending_profile_connect = false;
        g_hbt_usb_incoming_connection = false;
        if (success) {
            if (bt_device_is_connected(addr, &connected) == BT_STATUS_SUCCESS && connected) {
                if (was_incoming) {
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
                    if (btif_dm_get_hudihid_ios_coexist()) {
                        if (_hbt_usb_should_gate_classic_for_ble_window()) {
                            int settle_timeout_ms = _hbt_usb_get_ble_settle_timeout_ms();
                            g_hbt_usb_hid_classic_resume_pending = true;
                            _hbt_usb_schedule_classic_scan_restore_fallback(settle_timeout_ms);
                        }
                        _hbt_usb_add_device_to_priority_list(addr, "pairing_complete_incoming");
                        if (!_hbt_usb_should_gate_classic_for_ble_window() &&
                            g_hbt_usb_classic_profile_fallback)
                            _hbt_usb_arm_coexist_classic_fallback(addr, "pairing_complete_incoming");
                    }
#endif
                } else {
                    hudi_log(HUDI_LL_NOTICE,
                        "hbt_usb: pairing completed (outgoing), wait 500ms before classic profiles\n");
                    usleep(500000);
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
                    _hbt_usb_start_classic_profiles(addr, addr_str, false);
#endif
                }
            } else {
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: pairing completed but ACL not connected, skip profile start\n");
            }
        } else {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: pairing failed, skip profile auto-connect\n");
        }
    }

    if (success) {
        if (_hbt_usb_ble_hid_should_hold_generic_gate_for_paired_reconnect()) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: keep BLE HID gate closed on pairing_complete during paired auto-reconnect\n");
        } else {
            _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
        }
        _hbt_usb_ble_maybe_start_delayed_attach_adv();
    }
}

static void _hudi_bluetooth_on_ble_pairing_request(const bt_addr_t *addr, bt_io_cap_t io_cap)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_t canonical_classic;
    int status;

    if (!addr) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb trace: on_ble_pairing_request addr=NULL\n");
        return;
    }
    g_hbt_usb_last_le_addr = *addr;
    if (_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical_classic))
        _hbt_usb_bind_ble_alias_to_classic(addr, &canonical_classic, "ble_pairing_request");
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: on_ble_pairing_request entry io_cap=%d\n", (int)io_cap);
    if (!_hbt_usb_transport_classic_enabled())
        _hbt_usb_apply_ble_only_io_caps_with_retry("ble_pairing_request");
    status = bt_ble_accept_pairing(addr, true);
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: BLE pairing request %s io_cap=%d accept_st=%d\n", addr_str, (int)io_cap,
        status);
    if (status != BT_STATUS_SUCCESS)
        hudi_log(HUDI_LL_WARNING, "hbt_usb:   bt_ble_accept_pairing failed: %s\n",
            bt_get_error_string((bt_status_t)status));
}

static void _hudi_bluetooth_on_ble_pairing_complete(const bt_addr_t *addr, int status)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_t canonical_classic;
    uint8_t role = BT_BLE_LINK_ROLE_UNKNOWN;

    if (!addr)
        return;
    g_hbt_usb_last_le_addr = *addr;
    if (_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical_classic))
        _hbt_usb_bind_ble_alias_to_classic(addr, &canonical_classic, "ble_pairing_complete");
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: BLE pairing %s: %s\n", (status == 0) ? "SUCCESS" : "FAILED",
        addr_str);

    if (status == 0) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   bonded\n");
        g_hbt_usb_ble_conn_paired = true;
        if (bt_ble_set_security_level(addr, BT_BLE_SECURITY_LEVEL_2) == BT_STATUS_SUCCESS)
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE conn cache security_level=ENCRYPTED(2)\n");
        if (bt_ble_get_link_role(addr, &role) == 0) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   link role: %s (role=%u)\n",
                (role == BT_BLE_LINK_ROLE_CENTRAL) ? "Central" :
                (role == BT_BLE_LINK_ROLE_PERIPHERAL) ? "Peripheral" : "Unknown",
                (unsigned)role);
        } else {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   link role: (get failed)\n");
        }
        _hudi_hbt_usb_clear_pairing_failure(addr);
        _hbt_usb_hid_mark_peer(addr);
        {
            char peer_name[128] = {0};
            _hbt_usb_hid_peer_name_refresh(addr);
            (void)_hbt_usb_hid_fill_peer_name(addr, peer_name, (int)sizeof(peer_name));
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   hid peer name='%s'\n",
                peer_name[0] ? peer_name : "(empty)");
        }
        _hbt_usb_ble_request_conn_param_compat(addr, "first_pair_bond");
        _hbt_usb_first_pair_hid_attach_arm(addr);
        _hbt_usb_enforce_single_bond(addr, "ble_pair_success");
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Nova/Huawei first-pair: bond done; waiting for phone 0x1812 HID access (Input device)\n");
        hudi_log(HUDI_LL_WARNING,
            "[HID_TP_TRACE] bond OK: if phone CCCD failed before encrypt, reopen Bluetooth Input device on phone\n");
#if HUDI_HBT_USB_HID_TP_DEBUG
        _hbt_usb_hid_trace_connected_gate("ble_pairing_complete");
        hudi_log(HUDI_LL_WARNING,
            "[HID_TP_TRACE] bond complete snapshot: activity=%d hid_sta=%d "
            "(expect CCCD write + post-bond GATT if phone enables Input device)\n",
            (int)g_hbt_usb_hid_activity_seen, (int)g_hbt_usb_hid_status);
#endif
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   BLE pairing failed status=%d\n", status);
        _hudi_hbt_usb_record_pairing_failure(addr);
        if (_hbt_usb_should_purge_on_pairing_failure(status))
            _hbt_usb_purge_peer_bond(addr, "ble_pairing_auth_failure");
#if HUDI_HBT_USB_HID_TP_DEBUG
        _hbt_usb_hid_trace_connected_gate("ble_pairing_failed");
#endif
    }
}

static void _hudi_bluetooth_on_ble_passkey_request(const bt_addr_t *addr)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: BLE passkey request addr=NULL\n");
        return;
    }
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: BLE passkey request from %s\n", addr_str);
}

static void _hudi_bluetooth_on_ble_gatt_connection_state_changed(const bt_addr_t *addr, bool connected)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_t canonical_classic;
    bool have_canonical_classic = false;

    if (!addr)
        return;
    g_hbt_usb_last_le_addr = *addr;
    bt_addr_to_string(addr, addr_str);
    memset(&canonical_classic, 0, sizeof(canonical_classic));

    if (connected) {
        if (_hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical_classic)) {
            have_canonical_classic = true;
            _hbt_usb_bind_ble_alias_to_classic(addr, &canonical_classic, "ble_gatt_connected");
        }
        g_hbt_usb_recent_gatt_addr = *addr;
        g_hbt_usb_recent_gatt_connected = true;
        g_hbt_usb_hid_ble_gatt_active = true;
        g_hbt_usb_hid_ble_gatt_addr = *addr;
        g_hbt_usb_hid_activity_seen = false;
        g_hbt_usb_hid_ble_activity_resume_triggered = false;
        /*
         * Coexist serialize: hold Classic fallback only while BLE GATT/SMP settles AND
         * Classic media is not already up. Classic-first AR then BLE-later must not
         * re-arm resume_after_ble_settle (that races A2DP and looks like Classic fail).
         * Compile only for DUAL: BLE_ONLY forces AR=0 and has no Classic coexist helpers.
         */
#if HUDI_HBT_USB_MODE_DUAL
        if (_hbt_usb_ble_adv_dual_mode()) {
            bt_addr_t classic_for_gate;
            bool classic_media_up;
            bool pre_bonded;
            bt_addr_t bonded_classic;

            memset(&classic_for_gate, 0, sizeof(classic_for_gate));
            memset(&bonded_classic, 0, sizeof(bonded_classic));
            if (have_canonical_classic)
                classic_for_gate = canonical_classic;
            else if (g_hbt_usb_hid_classic_acl_valid)
                classic_for_gate = g_hbt_usb_hid_classic_acl_addr;
            else if (_hbt_usb_find_classic_bonded_for_peer(addr, &bonded_classic)) {
                classic_for_gate = bonded_classic;
                _hbt_usb_bind_ble_alias_to_classic(addr, &bonded_classic, "ble_gatt_prebonded");
                have_canonical_classic = true;
                canonical_classic = bonded_classic;
            }
            /*
             * Android/iOS bonded reconnect often arrives on RPA before alias bind.
             * Do NOT mark first_pair when bond/keeper already exists (LTK path).
             */
            pre_bonded = g_hbt_usb_hid_classic_acl_valid ||
                (have_canonical_classic &&
                    _hudi_hbt_usb_is_classic_bonded_device(&canonical_classic)) ||
                _hbt_usb_is_bonded_peer_any(addr) ||
                (g_hbt_usb_single_bond_nv_keeper_valid &&
                    (_hbt_usb_peer_addr_matches(addr, &g_hbt_usb_single_bond_nv_keeper) ||
                        _hbt_usb_addr_bytes_reversed_equal(addr,
                            &g_hbt_usb_single_bond_nv_keeper) ||
                        bt_addr_equal(addr, &g_hbt_usb_single_bond_nv_keeper)));
            if (pre_bonded)
                g_hbt_usb_ble_first_pair_session = false;
            else
                g_hbt_usb_ble_first_pair_session = true;
            classic_media_up = _hbt_usb_classic_media_already_up(&classic_for_gate);
            /*
             * Android unpair/re-pair: Classic ACL/HFP often comes up first, then BLE
             * reattaches. Re-arming a 15s Classic hold here blocks A2DP (L2CAP reject)
             * and looks like "Classic cannot connect". Only serialize on BLE-first
             * settle / explicit HID defer ? not merely because Classic ACL is already up.
             */
            if (classic_media_up || _hbt_usb_classic_hfp_already_up(&classic_for_gate) ||
                (g_hbt_usb_hid_classic_acl_valid && pre_bonded &&
                    !g_hbt_usb_ble_first_pair_session)) {
                g_hbt_usb_ble_first_pair_session = false;
            } else {
                bool serialize = g_hbt_usb_classic_profile_connect_deferred_by_hid ||
                    g_hbt_usb_hid_rf_defer_pending || g_hbt_usb_ble_first_pair_session;
                if (serialize && !g_hbt_usb_hid_classic_resume_pending) {
                    int settle_timeout_ms = _hbt_usb_get_ble_settle_timeout_ms();
                    g_hbt_usb_classic_profile_connect_deferred_by_hid = true;
                    g_hbt_usb_hid_classic_resume_pending = true;
                    hudi_log(HUDI_LL_NOTICE,
                        "hbt_usb: coexist BLE GATT connected; hold Classic fallback until HID settle "
                        "(timeout=%dms classic_acl=%d first_pair=%d pre_bonded=%d deferred_by_hid=1)\n",
                        settle_timeout_ms, g_hbt_usb_hid_classic_acl_valid ? 1 : 0,
                        g_hbt_usb_ble_first_pair_session ? 1 : 0, pre_bonded ? 1 : 0);
                    _hbt_usb_schedule_classic_scan_restore_fallback(settle_timeout_ms);
                }
            }
        }
#endif /* HUDI_HBT_USB_MODE_DUAL */
        if (g_hbt_usb_hid_inited) {
            _hbt_usb_hid_mark_peer(addr);
            _hbt_usb_hid_stop_advertising_after_ble_connect(addr);
            if (!_hbt_usb_transport_classic_enabled()) {
                _hbt_usb_ble_request_conn_param_compat(addr, "gatt_connected");
                if (g_hbt_usb_wait_hid_attach_after_pair || g_hbt_usb_ble_conn_paired)
                    _hbt_usb_first_pair_hid_attach_arm(addr);
            }
            if (_hbt_usb_transport_classic_enabled())
                _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED);
        }
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: GATT client connected: %s (BLE)\n", addr_str);
#if HUDI_HBT_USB_HID_TP_DEBUG
        hudi_log(HUDI_LL_WARNING,
            "[HID_TP_TRACE] gatt_connect: activity reset to 0; watch for ReportMap/CCCD/InputReport reads\n");
        _hbt_usb_hid_trace_connected_gate("gatt_connected");
#endif
        if (_hudi_hbt_usb_has_pairing_failed(addr))
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   device had repeated BLE pairing failures\n");
    } else {
        if (bt_addr_equal(addr, &g_hbt_usb_recent_gatt_addr))
            g_hbt_usb_recent_gatt_connected = false;
        if (bt_addr_equal(addr, &g_hbt_usb_hid_ble_gatt_addr))
            g_hbt_usb_hid_ble_gatt_active = false;
        g_hbt_usb_hid_activity_seen = false;
        g_hbt_usb_hid_classic_resume_pending = false;
        g_hbt_usb_ble_first_pair_session = false;
        _hbt_usb_first_pair_hid_attach_cancel();
        if (g_hbt_usb_hid_inited) {
            _hbt_usb_hid_mark_disconnected_peer(addr);
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
            _hbt_usb_hid_finish_pending_unpair(addr);
#endif
            _hbt_usb_hid_restore_advertising_after_ble_disconnect(addr);
            _hbt_usb_hid_try_update_status_from_connections();
        }
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: GATT client disconnected: %s\n", addr_str);
#if HUDI_HBT_USB_HID_TP_DEBUG
        _hbt_usb_hid_trace_connected_gate("gatt_disconnected");
#endif
    }
}

static void _hudi_bluetooth_on_ble_conn_state_changed(const bt_ble_conn_status_t *status)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_t canonical_classic;

    if (!status)
        return;
    g_hbt_usb_last_le_addr = status->peer_addr;
    if (status->state == BT_BLE_CONN_STATE_CONNECTED &&
        _hbt_usb_try_resolve_canonical_classic_addr(&status->peer_addr, &canonical_classic))
        _hbt_usb_bind_ble_alias_to_classic(&status->peer_addr, &canonical_classic, "ble_conn_connected");
    bt_addr_to_string(&status->peer_addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: BLE conn state changed %s state=%d handle=%u reason=%u\n", addr_str,
        (int)status->state, (unsigned)status->conn_handle, (unsigned)status->disconnect_reason);
#if HUDI_HBT_USB_HID_TP_DEBUG
    if (status->state == BT_BLE_CONN_STATE_CONNECTED || status->state == BT_BLE_CONN_STATE_DISCONNECTED)
        _hbt_usb_hid_trace_connected_gate("ble_conn_state");
#endif
    if (!g_hbt_usb_hid_inited)
        return;

    if (status->state == BT_BLE_CONN_STATE_CONNECTED) {
        bt_ble_security_level_t sec = BT_BLE_SECURITY_LEVEL_UNKNOWN;

        g_hbt_usb_ble_conn_paired =
            (bt_ble_get_security_level(&status->peer_addr, &sec) == BT_STATUS_SUCCESS &&
                sec >= BT_BLE_SECURITY_LEVEL_2);
        _hbt_usb_hid_mark_peer(&status->peer_addr);
        if (!_hbt_usb_transport_classic_enabled())
            _hbt_usb_ble_request_conn_param_compat(&status->peer_addr, "ble_conn_up");
        if (_hbt_usb_transport_classic_enabled())
            _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED);
    } else if (status->state == BT_BLE_CONN_STATE_DISCONNECTED) {
        if (bt_addr_equal(&status->peer_addr, &g_hbt_usb_hid_ble_gatt_addr))
            g_hbt_usb_hid_ble_gatt_active = false;
        g_hbt_usb_hid_activity_seen = false;
        if (!g_hbt_usb_ble_conn_paired &&
            (status->disconnect_reason == 5U || status->disconnect_reason == 19U)) {
            _hbt_usb_purge_peer_bond(&status->peer_addr, "ble_disconnect_before_pair");
        }
        _hbt_usb_first_pair_hid_attach_cancel();
        g_hbt_usb_ble_conn_paired = false;
        _hbt_usb_hid_mark_disconnected_peer(&status->peer_addr);
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
        _hbt_usb_hid_finish_pending_unpair(&status->peer_addr);
#endif
        _hbt_usb_hid_restore_advertising_after_ble_disconnect(&status->peer_addr);
        _hbt_usb_hid_try_update_status_from_connections();
    }
}

static void _hudi_bluetooth_on_ble_mtu_changed(const bt_addr_t *addr, uint16_t mtu)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: [hbt_tests parity] MTU changed: %s -> mtu=%u\n", addr_str,
        (unsigned)mtu);
}

static const char *_hbt_usb_str_or_empty(const char *s)
{
    return s ? s : "";
}

static uint16_t _hbt_usb_u32_to_u16_sat(uint32_t v)
{
    return (v > 0xffffU) ? 0xffffU : (uint16_t)v;
}

static void _hbt_usb_notify_music_track_details(const char *lyric, const char *name, const char *album,
    uint32_t duration_ms)
{
    const char *lyric_s = _hbt_usb_str_or_empty(lyric);
    const char *name_s = _hbt_usb_str_or_empty(name);
    const char *album_s = _hbt_usb_str_or_empty(album);
    size_t lyric_len = strlen(lyric_s);
    size_t name_len = strlen(name_s);
    size_t album_len = strlen(album_s);
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;

    if (!inst || !inst->notifier) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP music details skipped (no notifier)\n");
        return;
    }

    size_t total_len = lyric_len + 1U + name_len + 1U + album_len + 1U;
    size_t total_size = sizeof(hudi_bluetooth_music_track_detials_t) + total_len;
    hudi_bluetooth_music_track_detials_t *details;

    details = (hudi_bluetooth_music_track_detials_t *)malloc(total_size);
    if (!details) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: AVRCP music details alloc failed\n");
        return;
    }

    memset(details, 0, total_size);
    details->duration = _hbt_usb_u32_to_u16_sat(duration_ms);
    details->total_len = total_len;
    details->lyric_offset = 0;
    memcpy(&details->str[details->lyric_offset], lyric_s, lyric_len + 1U);
    details->name_offset = details->lyric_offset + lyric_len + 1U;
    memcpy(&details->str[details->name_offset], name_s, name_len + 1U);
    details->album_offset = details->name_offset + name_len + 1U;
    memcpy(&details->str[details->album_offset], album_s, album_len + 1U);

    if (!s_hbt_usb_music_track_report_enabled) {
        free(details);
        return;
    }
    _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_MUSIC_TRACKS_UPDATE, details);
}

static void _hudi_bluetooth_on_avrcp_play_position_changed(const bt_addr_t *addr, uint32_t song_len_ms,
    uint32_t song_pos_ms)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP play position: %s len=%u ms pos=%u ms\n", addr_str,
        (unsigned)song_len_ms, (unsigned)song_pos_ms);
}

static void _hudi_bluetooth_on_avrcp_lyrics_changed(const bt_addr_t *addr, const char *lyric, uint32_t timestamp_ms)
{
    bt_avrcp_lyrics_info_t info;
    bt_avrcp_play_position_t pos;
    char addr_str[BT_ADDR_STR_LEN];
    uint32_t duration_ms = 0;
    const char *name;

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP lyrics: %s ts=%u lyric=%s\n", addr_str,
        (unsigned)timestamp_ms, (lyric && lyric[0] != '\0') ? lyric : "(empty)");

    memset(&info, 0, sizeof(info));
    memset(&pos, 0, sizeof(pos));
    if (bt_avrcp_get_play_position(&pos) == BT_STATUS_SUCCESS)
        duration_ms = pos.song_len_ms;
    /*
     * QQ Music car-BT lyrics: Title is the lyric line, Artist often holds
     * "song-artist". Prefer artist as track name for HSVC MUSIC_TRACK notify.
     */
    if (bt_avrcp_get_lyrics(&info) == BT_STATUS_SUCCESS) {
        name = (info.artist[0] != '\0') ? info.artist : info.title;
        _hbt_usb_notify_music_track_details(info.lyric, name, info.album, duration_ms);
    } else {
        _hbt_usb_notify_music_track_details(lyric, NULL, NULL, duration_ms);
    }
}
static void _hudi_bluetooth_on_avrcp_connection_state_changed(const bt_addr_t *addr, bt_avrcp_connection_state_t state)
{
    char addr_str[BT_ADDR_STR_LEN];
    const char *state_str = (state == BT_AVRCP_CONNECTION_STATE_DISCONNECTED) ? "DISCONNECTED" :
        (state == BT_AVRCP_CONNECTION_STATE_CONNECTED) ? "CONNECTED" : "UNKNOWN";

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP connection state: %s -> %s\n", addr_str, state_str);
    if (state == BT_AVRCP_CONNECTION_STATE_CONNECTED) {
        s_hbt_usb_avrcp_connected_peer = *addr;
        s_hbt_usb_avrcp_connected_valid = true;
    } else if (state == BT_AVRCP_CONNECTION_STATE_DISCONNECTED) {
        if (s_hbt_usb_avrcp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_avrcp_connected_peer)) {
            s_hbt_usb_avrcp_connected_valid = false;
            memset(&s_hbt_usb_avrcp_connected_peer, 0, sizeof(s_hbt_usb_avrcp_connected_peer));
        }
    }
}

static void _hudi_bluetooth_on_avrcp_play_state_changed(const bt_addr_t *addr, bt_avrcp_play_state_t state)
{
    char addr_str[BT_ADDR_STR_LEN];
    const char *state_str = (state == BT_AVRCP_PLAY_STATE_STOPPED) ? "STOPPED" :
        (state == BT_AVRCP_PLAY_STATE_PLAYING) ? "PLAYING" :
        (state == BT_AVRCP_PLAY_STATE_PAUSED) ? "PAUSED" :
        (state == BT_AVRCP_PLAY_STATE_FWD_SEEK) ? "FWD_SEEK" :
        (state == BT_AVRCP_PLAY_STATE_REV_SEEK) ? "REV_SEEK" : "UNKNOWN";

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP play state: %s -> %s\n", addr_str, state_str);
}

static void _hudi_bluetooth_on_avrcp_track_changed(const bt_addr_t *addr, const char *title, const char *artist,
    const char *album, const char *art_handle)
{
    char addr_str[BT_ADDR_STR_LEN];
    bt_avrcp_play_position_t pos;
    uint32_t duration_ms = 0;
    uint32_t song_pos_ms = 0;

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP track: %s\n", addr_str);
    if (title && title[0] != '\0')
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Title: %s\n", title);
    if (artist && artist[0] != '\0')
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Artist: %s\n", artist);
    if (album && album[0] != '\0')
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Album: %s\n", album);
    if (art_handle && art_handle[0] != '\0')
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Cover art handle: %s\n", art_handle);

    memset(&pos, 0, sizeof(pos));
    if (bt_avrcp_get_play_position(&pos) == BT_STATUS_SUCCESS) {
        duration_ms = pos.song_len_ms;
        song_pos_ms = pos.song_pos_ms;
    }

    /*
     * QQ Music "??????": Title carries the current lyric line. Mirror
     * AC695 MUSIC_TRACK_DETAILS.lyric by feeding Title into the HBT lyrics
     * cache; on_lyrics_changed then notifies HSVC with lyric filled.
     */
    if (title && title[0] != '\0') {
        int st = bt_avrcp_update_lyrics(addr, title, song_pos_ms);
        if (st != BT_STATUS_SUCCESS) {
            _hbt_usb_notify_music_track_details(title, artist, album, duration_ms);
        }
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP track notify music details (no lyric)\n");
        _hbt_usb_notify_music_track_details(NULL, artist && artist[0] ? artist : title, album,
            duration_ms);
    }
}

static void _hudi_bluetooth_on_avrcp_cover_art_psm(const bt_addr_t *addr, uint16_t psm)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP Cover Art PSM: %s -> 0x%04x (%u)\n", addr_str, (unsigned)psm,
        (unsigned)psm);
    if (psm == 0)
        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   PSM 0: cover art may be unavailable on remote\n");
}

static void _hudi_bluetooth_on_avrcp_cover_art_image(const bt_addr_t *addr, int status, const uint8_t *image_data,
    size_t image_len)
{
    char addr_str[BT_ADDR_STR_LEN];
    size_t display_len;
    size_t i;

    if (!addr)
        return;
    bt_addr_to_string(addr, addr_str);

    if (status == BT_STATUS_SUCCESS && image_data && image_len > 0) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP cover art: %s, %zu bytes\n", addr_str, image_len);
        if (image_len >= 4U) {
            if (image_data[0] == 0xffU && image_data[1] == 0xd8U)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb:   format: JPEG\n");
            else if (image_data[0] == 0x89U && image_data[1] == 0x50U && image_data[2] == 0x4eU &&
                image_data[3] == 0x47U)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb:   format: PNG\n");
            else if (image_data[0] == 0x47U && image_data[1] == 0x49U && image_data[2] == 0x46U)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb:   format: GIF\n");
            else
                hudi_log(HUDI_LL_NOTICE, "hbt_usb:   format: unknown %02X %02X %02X %02X\n",
                    (unsigned)image_data[0], (unsigned)image_data[1], (unsigned)image_data[2],
                    (unsigned)image_data[3]);
        }
        display_len = image_len < 16U ? image_len : 16U;
        if (display_len > 0U) {
            char hex[4 * 16 + 8];
            size_t p = 0;
            for (i = 0; i < display_len && p + 4U < sizeof(hex); i++)
                p += (size_t)snprintf(hex + p, sizeof(hex) - p, "%02X ", (unsigned)image_data[i]);
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   first bytes: %s\n", hex);
        }
    } else {
        const char *status_str = "ERROR";
        switch (status) {
        case BT_STATUS_SUCCESS:
            status_str = "SUCCESS (no data)";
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
            status_str = "BUSY";
            break;
        case BT_STATUS_FAIL:
            status_str = "FAIL";
            break;
        case BT_STATUS_DONE:
            status_str = "DONE";
            break;
        default:
            break;
        }
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP cover art: %s status=%s\n", addr_str, status_str);
        if (image_len > 0U)
            hudi_log(HUDI_LL_NOTICE, "hbt_usb:   note: %zu bytes with non-success status\n", image_len);
    }
}

/*
 * Same registration order as hbt_tests main.c bt_api_test_main() when !g_api_initialized,
 * before bt_adapter_enable(): AVRCP controller + now_playing + callbacks, classic/BLE pairing, GATT, BLE conn.
 */
static bool g_bt_usb_bt_api_pre_enable_done;
static bool g_hbt_usb_gatt_server_app_registered;
/*
 * HBT bt_hfp_reregister_service() returns NOT_READY until bt_hfp_register_callbacks() ran once
 * (internal s_hfp_initialized). HUDI only uses HF Client (bt_hfp_client_init); prime AG-side
 * registration with NULL callbacks once before reregister after COD.
 */
static bool g_hbt_usb_hfp_callbacks_primed_for_reregister;
/*
 * rf_apply runs on every rf_on while adapter is already ON (e.g. HSVC init then rename).
 * Repeating bt_hfp_reregister_service() tears down/recreates RFCOMM SDP while a phone may be
 * mid-SDP/L2CAP and triggers "con rsp - bad ID" / disconnect reason 0x22.
 */
static bool g_hbt_usb_rf_cod_hfp_reregister_done;

static uint64_t _hbt_usb_trace_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void _hbt_usb_deattach_trace(const char *step)
{
    hudi_log(HUDI_LL_NOTICE, "[USB_BT_TRACE] deattach+%s t=%llu\n",
        step ? step : "?", (unsigned long long)_hbt_usb_trace_ms());
}

static void _hudi_bluetooth_hbt_usb_wait_ble_adv_idle_for_quit(void)
{
    int timeout_ms = 3000;
    int interval_ms = 100;
    bool adv = false;
    int st;
    uint64_t enter_ms = _hbt_usb_trace_ms();

    _hbt_usb_deattach_trace("wait_ble_adv_idle ENTER");

    while (timeout_ms > 0) {
        st = bt_ble_is_advertising(&adv);
        /*
         * Exit when ADV is off, or when status API is not SUCCESS (e.g. NOT_READY=2
         * during USB disconnect). Spinning 3s on st=2/adv=0 blocks BT service thread
         * and stalls reconnect attach + HID init.
         */
        if (st != BT_STATUS_SUCCESS || !adv) {
            hudi_log(HUDI_LL_NOTICE,
                "[USB_BT_TRACE] wait_ble_adv_idle early-exit st=%d adv=%d elapsed=%llu\n",
                st, (int)adv, (unsigned long long)(_hbt_usb_trace_ms() - enter_ms));
            break;
        }
        /* More frequent trace during USB hotplug; hang often intersects WiFi bus-down. */
        if ((3000 - timeout_ms) % 200 == 0) {
            #if USB_HOTPLUG_TRACE_ENABLE
            hudi_log(HUDI_LL_NOTICE,
                "[USB_HOTPLUG_TRACE] wait_ble_adv_idle STILL_ON rem=%dms st=%d adv=%d elapsed=%llu (USB/WiFi teardown may race)\n",
                timeout_ms, st, (int)adv, (unsigned long long)(_hbt_usb_trace_ms() - enter_ms));
            #endif /* USB_HOTPLUG_TRACE_ENABLE */
            hudi_log(HUDI_LL_NOTICE,
                "[USB_BT_TRACE] wait_ble_adv_idle loop rem=%dms st=%d adv=%d elapsed=%llu\n",
                timeout_ms, st, (int)adv, (unsigned long long)(_hbt_usb_trace_ms() - enter_ms));
        }
        (void)bt_ble_stop_advertising();
        usleep(interval_ms * 1000);
        timeout_ms -= interval_ms;
    }

    (void)bt_ble_reset_advertiser();
}

static void _hudi_bluetooth_hbt_usb_wait_adapter_off_for_quit(void)
{
    /* Must cover bte_main_disable (HCI close + thread joins) + signal_down on
     * jni. 3s was shorter than disable and raced adapter_deinit/clean_up. */
    int timeout_ms = 15000;
    const int total_ms = 15000;
    int interval_ms = 100;
    bool enabled = false;

    while (timeout_ms > 0) {
        if (bt_adapter_is_enabled(&enabled) == BT_STATUS_SUCCESS && !enabled)
            return;
        usleep(interval_ms * 1000);
        timeout_ms -= interval_ms;
    }

    /*
     * USB already gone during combo re-enumerate: stack may never report OFF.
     * Force local flag so deattach can proceed to deinit/reattach instead of
     * blocking the BT service thread (which also blocks HID init messages).
     */
    g_bt_usb_ctx.adapter_enabled = false;

}

static bool _hbt_usb_wait_adapter_enabled(int timeout_ms)
{
    int interval_ms = 50;
    bool enabled = false;

    while (timeout_ms > 0) {
        if (g_hbt_usb_attach_abort || g_hbt_usb_deattach_in_progress) {

            return false;
        }
        if (bt_adapter_is_enabled(&enabled) == BT_STATUS_SUCCESS && enabled)
            return true;
        usleep((useconds_t)interval_ms * 1000U);
        timeout_ms -= interval_ms;
    }
    return false;
}

static void _hbt_usb_apply_post_usb_reconnect_quiesce(const char *tag)
{
    if (!g_hbt_usb_post_usb_reconnect_quiesce)
        return;

    g_hbt_usb_post_usb_reconnect_quiesce = false;
    {
        unsigned quiesce_ms = _hbt_usb_transport_classic_enabled() ?
            (unsigned)HUDI_HBT_USB_POST_USB_RECONNECT_QUIESCE_MS :
            (unsigned)HUDI_HBT_USB_BLE_ONLY_POST_USB_QUIESCE_MS;

        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: %s post-USB reconnect quiesce %ums (AIC8800 WiFi/BT shared USB)\n",
            tag ? tag : "hid", quiesce_ms);
        usleep((useconds_t)quiesce_ms * 1000U);
    }
}

static void *_hbt_usb_hid_adv_retry_thread(void *arg)
{
    unsigned gen = (unsigned)(uintptr_t)arg;
    hudi_handle handle;

    usleep((useconds_t)HUDI_HBT_USB_POST_USB_RECONNECT_QUIESCE_MS * 1000U);
    if (gen != g_hbt_usb_hid_rf_on_adv_retry_gen)
        return NULL;

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    g_hbt_usb_hid_rf_on_adv_retry_pending = false;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    if (g_hbt_usb_deattach_in_progress || g_hbt_usb_hid_inited || !g_bt_usb_ctx.inst)
        return NULL;

    if (!_hbt_usb_wait_adapter_enabled(5000)) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid adv retry: adapter still OFF, give up\n");
        return NULL;
    }

    handle = (hudi_handle)g_bt_usb_ctx.inst;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid adv retry: rerun hid_rf_on after USB/AirP2P recovery\n");
    (void)_hbt_usb_hid_rf_on_impl(handle);
    return NULL;
}

static void _hbt_usb_schedule_hid_adv_retry(const char *reason)
{
    pthread_t tid;
    pthread_attr_t attr;
    unsigned gen;

    if (g_hbt_usb_deattach_in_progress || !g_bt_usb_ctx.inst || g_hbt_usb_hid_inited) {
        return;
    }

    gen = ++g_hbt_usb_hid_rf_on_adv_retry_gen;
    g_hbt_usb_hid_rf_on_adv_retry_pending = true;
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: schedule hid adv retry gen=%u (%s)\n", gen, reason ? reason : "?");

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_hid_adv_retry_thread, (void *)(uintptr_t)gen) != 0) {
        g_hbt_usb_hid_rf_on_adv_retry_gen++;
        g_hbt_usb_hid_rf_on_adv_retry_pending = false;
        hudi_log(HUDI_LL_WARNING, "hbt_usb: hid adv retry thread create failed\n");
    }
    pthread_attr_destroy(&attr);
}

static void _hudi_bluetooth_hbt_usb_reset_runtime_flags_on_deattach(void)
{
    g_bt_usb_ctx.adapter_enabled = false;
    g_bt_usb_ctx.ever_connected = false;
    g_bt_usb_ctx.profiles_inited = false;
    memset(&g_bt_usb_ctx.last_peer, 0, sizeof(g_bt_usb_ctx.last_peer));

    g_bt_usb_bt_api_pre_enable_done = false;
    g_hbt_usb_gatt_server_app_registered = false;

    g_hbt_usb_pending_profile_connect = false;
    memset(&g_hbt_usb_pending_profile_connect_addr, 0, sizeof(g_hbt_usb_pending_profile_connect_addr));
    g_hbt_usb_connect_pairing_pending = false;
    memset(&g_hbt_usb_connect_pairing_addr, 0, sizeof(g_hbt_usb_connect_pairing_addr));
    g_hbt_usb_incoming_connection = false;
    memset(&g_hbt_usb_last_le_addr, 0, sizeof(g_hbt_usb_last_le_addr));
    g_hbt_usb_recent_gatt_connected = false;
    memset(&g_hbt_usb_recent_gatt_addr, 0, sizeof(g_hbt_usb_recent_gatt_addr));
    g_hbt_usb_ble_only_rejected_classic_valid = false;
    memset(&g_hbt_usb_ble_only_rejected_classic_addr, 0, sizeof(g_hbt_usb_ble_only_rejected_classic_addr));
    memset(g_hbt_usb_canonical_aliases, 0, sizeof(g_hbt_usb_canonical_aliases));
    g_hbt_usb_hid_inited = false;
    (void)bt_ble_hid_reset();
    g_hbt_usb_hid_desc_pending = true;
    g_hbt_usb_hid_peer_valid = false;
    g_hbt_usb_hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
    _hbt_usb_hid_reset_adv_lifecycle_state();
    g_hbt_usb_hfp_callbacks_primed_for_reregister = false;
    g_hbt_usb_rf_cod_hfp_reregister_done = false;
    _hbt_usb_ble_hid_defer_abort();
#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    _hbt_usb_ble_attach_adv_shutdown_pending();
    g_hbt_usb_ble_attach_adv_waiting_classic = false;
#endif
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    g_hbt_usb_outgoing_connection = false;
    memset(&g_hbt_usb_outgoing_addr, 0, sizeof(g_hbt_usb_outgoing_addr));
    _hbt_usb_autoreconnect_stage_clear();
    g_hbt_usb_autoreconnect_acl_first_wait_phase = false;
#endif
}

static void _hudi_bluetooth_hbt_usb_bt_api_pre_enable_register_once(void)
{
    int ret;

    if (g_bt_usb_bt_api_pre_enable_done) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: pre_enable_register_once skip (already done)\n");
        return;
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: pre_enable_register_once enter mode=%s\n",
        _hbt_usb_transport_mode_name());

    /* IO caps applied on BT_STATE_ON / hid_rf_on (stack must be ready). */

    if (_hbt_usb_transport_classic_enabled()) {
        ret = bt_avrcp_controller_init();
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb: bt_avrcp_controller_init failed: %d (%s)\n", ret,
                bt_get_error_string((bt_status_t)ret));
        } else {
            bt_avrcp_now_playing_info_t now_playing_info;

            ret = bt_avrcp_get_now_playing_info(&now_playing_info);
            if (ret == BT_STATUS_SUCCESS) {
                if (strlen(now_playing_info.title) > 0 || strlen(now_playing_info.artist) > 0 ||
                    strlen(now_playing_info.album) > 0 || strlen(now_playing_info.art_handle) > 0) {
                    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP current playing (at init):\n");
                    if (strlen(now_playing_info.title) > 0)
                        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Title: %s\n", now_playing_info.title);
                    if (strlen(now_playing_info.artist) > 0)
                        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Artist: %s\n", now_playing_info.artist);
                    if (strlen(now_playing_info.album) > 0)
                        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Album: %s\n", now_playing_info.album);
                    if (strlen(now_playing_info.art_handle) > 0)
                        hudi_log(HUDI_LL_NOTICE, "hbt_usb:   Cover handle: %s\n", now_playing_info.art_handle);
                } else {
                    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP: no current playing info at init\n");
                }
            } else {
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP: no current playing info at init\n");
            }

            {
                bt_avrcp_callbacks_t avrcp_callbacks = {
                    .on_connection_state_changed = _hudi_bluetooth_on_avrcp_connection_state_changed,
                    .on_play_state_changed = _hudi_bluetooth_on_avrcp_play_state_changed,
                    .on_track_changed = _hudi_bluetooth_on_avrcp_track_changed,
                    .on_play_position_changed = _hudi_bluetooth_on_avrcp_play_position_changed,
                    .on_lyrics_changed = _hudi_bluetooth_on_avrcp_lyrics_changed,
                    .on_cover_art_psm = _hudi_bluetooth_on_avrcp_cover_art_psm,
                    .on_cover_art_image = _hudi_bluetooth_on_avrcp_cover_art_image,
                };

                ret = bt_avrcp_register_callbacks(&avrcp_callbacks);
                if (ret != BT_STATUS_SUCCESS) {
                    hudi_log(HUDI_LL_WARNING, "hbt_usb: bt_avrcp_register_callbacks failed: %d (%s)\n", ret,
                        bt_get_error_string((bt_status_t)ret));
                } else {
                    hudi_log(HUDI_LL_NOTICE, "hbt_usb: AVRCP callbacks registered (hbt_tests parity)\n");
                }
            }
        }

        {
            bt_pairing_callbacks_t pairing_callbacks = {
                .on_pairing_request = _hudi_bluetooth_on_pairing_request,
                .on_pin_request = NULL,
                .on_passkey_request = _hudi_bluetooth_on_classic_passkey_request,
                .on_pairing_complete = _hudi_bluetooth_on_pairing_complete,
            };

            ret = bt_classic_register_pairing_callbacks(&pairing_callbacks);
            if (ret != BT_STATUS_SUCCESS) {
                hudi_log(HUDI_LL_WARNING,
                    "hbt_usb trace: bt_classic_register_pairing_callbacks FAILED ret=%d (%s)\n", ret,
                    bt_get_error_string((bt_status_t)ret));
            } else {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb trace: bt_classic_register_pairing_callbacks OK (on_pairing_request set)\n");
            }
        }
    }

    if (_hbt_usb_transport_ble_enabled()) {
        bt_ble_pairing_callbacks_t ble_pairing_callbacks = {
            .on_pairing_request = _hudi_bluetooth_on_ble_pairing_request,
            .on_passkey_request = _hudi_bluetooth_on_ble_passkey_request,
            .on_pairing_complete = _hudi_bluetooth_on_ble_pairing_complete,
        };

        ret = bt_ble_register_pairing_callbacks(&ble_pairing_callbacks);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb trace: bt_ble_register_pairing_callbacks FAILED ret=%d (%s)\n", ret,
                bt_get_error_string((bt_status_t)ret));
        } else {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: bt_ble_register_pairing_callbacks OK\n");
        }
    }

    /*
     * Do NOT call bt_ble_gatt_register_server_app() here ?? it runs before bt_adapter_enable()
     * while Bluedroid is still "bringing up the stack"; BTA_GATTS_AppRegister then times out
     * (registered=0) and bt_ble_hid_init / bt_ble_gatt_add_service later fail (NOT_READY).
     * Registration is deferred to _hudi_bluetooth_hbt_usb_ensure_gatt_server_app_registered():
     *   BT_STATE_ON callback, after bt_adapter_enable() in attach, and at hid_rf_on entry.
     */

    if (_hbt_usb_transport_ble_enabled()) {
        bt_ble_conn_callbacks_t conn_cb = {
            .on_conn_state_changed = _hudi_bluetooth_on_ble_conn_state_changed,
            .on_mtu_changed = _hudi_bluetooth_on_ble_mtu_changed,
            .on_phy_changed = NULL,
            .on_conn_params_changed = NULL,
        };

        ret = bt_ble_register_conn_callbacks(&conn_cb);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb: bt_ble_register_conn_callbacks failed: %d (%s)\n", ret,
                bt_get_error_string((bt_status_t)ret));
        } else {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: bt_ble_register_conn_callbacks OK (conn_cb=%p mtu_cb=%p)\n",
                _hudi_bluetooth_on_ble_conn_state_changed, _hudi_bluetooth_on_ble_mtu_changed);
        }
    }

    //_hudi_bluetooth_hbt_usb_force_local_io_cap_none("pre_enable_register");
    g_bt_usb_bt_api_pre_enable_done = true;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: pre_enable_register_once done\n");
}

/*
 * Correct order for BLE GATT server + HID over GATT:
 *   1) bt_adapter_init / register device callbacks
 *   2) bt_adapter_enable()  ?? stack starts asynchronously ("event_start_up_stack")
 *   3) wait until adapter reports enabled (BT_STATE_ON / bt_adapter_is_enabled)
 *   4) bt_ble_gatt_register_server_callbacks()
 *   5) bt_ble_gatt_register_server_app()  ?? BTA_GATTS_AppRegister; must complete before
 *   6) bt_ble_gatt_add_service / bt_ble_hid_init (uses GATTS_AddService on server_if)
 */
static void _hudi_bluetooth_hbt_usb_ensure_gatt_server_app_registered(void)
{
    int ret;
    const unsigned poll_ms = 200;
    const unsigned max_attempts = 150; /* ~30s */
    unsigned n;
    bool en;

    if (!_hbt_usb_transport_ble_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: skip GATT server app register in %s mode\n",
            _hbt_usb_transport_mode_name());
        return;
    }

    if (g_hbt_usb_gatt_server_app_registered)
        return;

    for (n = 0; n < max_attempts; n++) {
        en = false;
        if (bt_adapter_is_enabled(&en) != BT_STATUS_SUCCESS || !en) {
            usleep(poll_ms * 1000);
            continue;
        }

        {
            bt_gatt_server_callbacks_t gatt_server_callbacks = {
                .on_connection_state_changed = _hudi_bluetooth_on_ble_gatt_connection_state_changed,
            };

            ret = bt_ble_gatt_register_server_callbacks(&gatt_server_callbacks);
            if (ret != BT_STATUS_SUCCESS) {
                hudi_log(HUDI_LL_WARNING,
                    "hbt_usb: bt_ble_gatt_register_server_callbacks failed: %d (%s), retry\n", ret,
                    bt_get_error_string((bt_status_t)ret));
                usleep(poll_ms * 1000);
                continue;
            }

            ret = bt_ble_gatt_register_server_app();
            if (ret == BT_STATUS_SUCCESS || ret == BT_STATUS_DONE) {
                g_hbt_usb_gatt_server_app_registered = true;
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: bt_ble_gatt_register_server_app OK\n");
                return;
            }

            hudi_log(HUDI_LL_WARNING,
                "hbt_usb: bt_ble_gatt_register_server_app failed: %d (%s), retry\n", ret,
                bt_get_error_string((bt_status_t)ret));
        }
        usleep(poll_ms * 1000);
    }

    hudi_log(HUDI_LL_ERROR, "hbt_usb: bt_ble_gatt_register_server_app gave up after ~%u ms\n",
        max_attempts * poll_ms);
}

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC

static void _hbt_usb_ble_hid_autoreconnect_audio_snap_from_stack_locked(const bt_addr_t *peer)
{
    bt_hfp_client_connection_state_t hst;
    bt_a2dp_connection_state_t ast;

    g_hbt_usb_hid_ble_ar_a2dp_ok = false;
    g_hbt_usb_hid_ble_ar_hfp_ok = false;

    if (peer && bt_hfp_client_get_connection_state(peer, &hst) == BT_STATUS_SUCCESS) {
        if (hst == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
            hst == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED)
            g_hbt_usb_hid_ble_ar_hfp_ok = true;
    }

    if (bt_a2dp_get_connection_state(&ast) == BT_STATUS_SUCCESS &&
        ast == BT_A2DP_CONNECTION_STATE_CONNECTED)
        g_hbt_usb_hid_ble_ar_a2dp_ok = true;
}

static void _hbt_usb_ble_hid_autoreconnect_audio_try_gate(void)
{
    bool open_gate = false;

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    if (g_hbt_usb_hid_ble_ar_audio_wait_active && g_hbt_usb_hid_ble_ar_a2dp_ok &&
        g_hbt_usb_hid_ble_ar_hfp_ok) {
        g_hbt_usb_hid_ble_ar_audio_wait_active = false;
        memset(&g_hbt_usb_hid_ble_ar_audio_wait_peer, 0, sizeof(bt_addr_t));
        g_hbt_usb_hid_ble_ar_a2dp_ok = false;
        g_hbt_usb_hid_ble_ar_hfp_ok = false;
        open_gate = true;
    }
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
    if (open_gate) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: BLE HID classic gate opens after auto-reconnect A2DP+HFP CONNECTED(SLC OK)\n");
        _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
    }
}

static void _hbt_usb_ble_hid_autoreconnect_audio_cancel_locked(void)
{
    g_hbt_usb_hid_ble_ar_audio_wait_active = false;
    memset(&g_hbt_usb_hid_ble_ar_audio_wait_peer, 0, sizeof(bt_addr_t));
    g_hbt_usb_hid_ble_ar_a2dp_ok = false;
    g_hbt_usb_hid_ble_ar_hfp_ok = false;
}

static bool _hbt_usb_ble_hid_should_hold_generic_gate_for_paired_reconnect(void)
{
    bool hold_gate = false;

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    if (g_hbt_usb_hid_rf_defer_paired_reconnect && g_hbt_usb_autoreconnect_cycle_active)
        hold_gate = true;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    return hold_gate;
}

static void _hbt_usb_ble_hid_autoreconnect_finish_gate_if_idle(void)
{
    bool open_gate = false;

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    if (g_hbt_usb_hid_rf_defer_pending && g_hbt_usb_hid_rf_defer_paired_reconnect &&
        !g_hbt_usb_hid_ble_ar_audio_wait_active)
        open_gate = true;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    if (open_gate) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: BLE HID defer gate opens after auto-reconnect finished (no audio wait active)\n");
        _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
    }
}

static void _hbt_usb_ble_hid_autoreconnect_audio_arm(const bt_addr_t *peer)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (!peer)
        return;
    bt_addr_to_string(peer, addr_str);

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    g_hbt_usb_hid_ble_ar_audio_wait_active = true;
    memcpy(&g_hbt_usb_hid_ble_ar_audio_wait_peer, peer, sizeof(bt_addr_t));
    _hbt_usb_ble_hid_autoreconnect_audio_snap_from_stack_locked(peer);
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: BLE HID defer waits A2DP+HFP CONNECTED before gate (auto-reconnect peer=%s)\n",
        addr_str);

    _hbt_usb_ble_hid_autoreconnect_audio_try_gate();
}

#else

static bool _hbt_usb_ble_hid_should_hold_generic_gate_for_paired_reconnect(void)
{
    return false;
}

#endif /* HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC */

static void _hudi_bluetooth_on_a2dp_connection_state_changed(const bt_addr_t *addr, bt_a2dp_connection_state_t state)
{
    if (addr) {
        char addr_str[BT_ADDR_STR_LEN];
        const char *state_str = (state == BT_A2DP_CONNECTION_STATE_DISCONNECTED) ? "DISCONNECTED" :
            (state == BT_A2DP_CONNECTION_STATE_CONNECTING) ? "CONNECTING" :
            (state == BT_A2DP_CONNECTION_STATE_CONNECTED) ? "CONNECTED" :
            (state == BT_A2DP_CONNECTION_STATE_DISCONNECTING) ? "DISCONNECTING" : "UNKNOWN";

        bt_addr_to_string(addr, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: A2DP connection state: %s -> %s\n", addr_str, state_str);
        if (state == BT_A2DP_CONNECTION_STATE_CONNECTING) {
            s_hbt_usb_a2dp_connecting_peer = *addr;
            s_hbt_usb_a2dp_connecting_valid = true;
        } else if (state == BT_A2DP_CONNECTION_STATE_CONNECTED) {
            s_hbt_usb_a2dp_connected_peer = *addr;
            s_hbt_usb_a2dp_connected_valid = true;
            s_hbt_usb_a2dp_connecting_valid = false;
            memset(&s_hbt_usb_a2dp_connecting_peer, 0, sizeof(s_hbt_usb_a2dp_connecting_peer));
            if (g_hbt_usb_ble_first_pair_session) {
                g_hbt_usb_ble_first_pair_session = false;
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Classic A2DP up; clear BLE first-pair session\n");
            }
        } else if (state == BT_A2DP_CONNECTION_STATE_DISCONNECTED ||
                   state == BT_A2DP_CONNECTION_STATE_DISCONNECTING) {
            if (s_hbt_usb_a2dp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_a2dp_connected_peer)) {
                s_hbt_usb_a2dp_connected_valid = false;
                memset(&s_hbt_usb_a2dp_connected_peer, 0, sizeof(s_hbt_usb_a2dp_connected_peer));
            }
            if (s_hbt_usb_a2dp_connecting_valid && bt_addr_equal(addr, &s_hbt_usb_a2dp_connecting_peer)) {
                s_hbt_usb_a2dp_connecting_valid = false;
                memset(&s_hbt_usb_a2dp_connecting_peer, 0, sizeof(s_hbt_usb_a2dp_connecting_peer));
            }
        }
    }

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    bool kicked = false;

    if (addr) {
        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        if (g_hbt_usb_hid_ble_ar_audio_wait_active &&
            bt_addr_equal(addr, &g_hbt_usb_hid_ble_ar_audio_wait_peer)) {
            g_hbt_usb_hid_ble_ar_a2dp_ok = (state == BT_A2DP_CONNECTION_STATE_CONNECTED);
            kicked = true;
        }
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        if (kicked)
            _hbt_usb_ble_hid_autoreconnect_audio_try_gate();
    }
#endif
#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    if (state == BT_A2DP_CONNECTION_STATE_CONNECTED)
        _hbt_usb_ble_maybe_start_delayed_attach_adv();
#endif
#if !HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    (void)state;
#endif
}

static void _hudi_bluetooth_on_a2dp_audio_state_changed(const bt_addr_t *addr, bt_a2dp_audio_state_t state)
{
    (void)addr;
    (void)state;
}

static void _hudi_bluetooth_on_a2dp_audio_config_changed(const bt_addr_t *addr, uint32_t sample_rate, uint8_t channels)
{
    (void)addr;
    (void)sample_rate;
    (void)channels;
}

static void _hbt_usb_hfp_publish_call_status(void)
{
    hudi_bluetooth_call_status_e status = HUDI_BLUETOOTH_CALL_STATUS_IDLE;

    if (s_hbt_usb_hfp_call == BT_HFP_CLIENT_CALL_CALLS_IN_PROGRESS)
        status = HUDI_BLUETOOTH_CALL_STATUS_IN_CALL;
    else if (s_hbt_usb_hfp_callsetup == BT_HFP_CLIENT_CALLSETUP_INCOMING)
        status = HUDI_BLUETOOTH_CALL_STATUS_CALL_IN;
    else if (s_hbt_usb_hfp_callsetup == BT_HFP_CLIENT_CALLSETUP_OUTGOING ||
             s_hbt_usb_hfp_callsetup == BT_HFP_CLIENT_CALLSETUP_ALERTING)
        status = HUDI_BLUETOOTH_CALL_STATUS_CALL_OUT;

    if (status == HUDI_BLUETOOTH_CALL_STATUS_IDLE)
        s_hbt_usb_clip_number[0] = '\0';

    if (status == s_hbt_usb_call_status)
        return;
    s_hbt_usb_call_status = status;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: call status -> %d (call=%d setup=%d)\n",
        (int)status, (int)s_hbt_usb_hfp_call, (int)s_hbt_usb_hfp_callsetup);
    _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_CALL_STATUS_UPDATE, (void *)(uintptr_t)status);
}

static void _hbt_usb_hfp_reset_call_state(const char *reason)
{
    s_hbt_usb_hfp_call = BT_HFP_CLIENT_CALL_NO_CALLS_IN_PROGRESS;
    s_hbt_usb_hfp_callsetup = BT_HFP_CLIENT_CALLSETUP_NONE;
    s_hbt_usb_clip_number[0] = '\0';
    if (s_hbt_usb_call_status != HUDI_BLUETOOTH_CALL_STATUS_IDLE) {
        s_hbt_usb_call_status = HUDI_BLUETOOTH_CALL_STATUS_IDLE;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: call status reset (%s)\n", reason ? reason : "idle");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_CALL_STATUS_UPDATE,
            (void *)(uintptr_t)HUDI_BLUETOOTH_CALL_STATUS_IDLE);
    }
}

static void _hudi_bluetooth_on_hfp_client_call_changed(const bt_addr_t *addr, bt_hfp_client_call_t call)
{
    (void)addr;
    s_hbt_usb_hfp_call = call;
    _hbt_usb_hfp_publish_call_status();
}

static void _hudi_bluetooth_on_hfp_client_callsetup_changed(const bt_addr_t *addr,
    bt_hfp_client_callsetup_t callsetup)
{
    (void)addr;
    s_hbt_usb_hfp_callsetup = callsetup;
    _hbt_usb_hfp_publish_call_status();
}

static void _hudi_bluetooth_on_hfp_client_clip_changed(const bt_addr_t *addr, const char *number)
{
    (void)addr;
    if (number && number[0] != '\0') {
        snprintf(s_hbt_usb_clip_number, sizeof(s_hbt_usb_clip_number), "%s", number);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: CLIP number=%s\n", s_hbt_usb_clip_number);
    }
}

static int _hbt_usb_hfp_prepare_peer(bt_addr_t *peer)
{
    if (!peer)
        return BT_STATUS_PARM_INVALID;
    if (!_hbt_usb_transport_classic_enabled())
        return BT_STATUS_UNSUPPORTED;
    if (s_hbt_usb_hfp_connected_valid) {
        *peer = s_hbt_usb_hfp_connected_peer;
        return BT_STATUS_SUCCESS;
    }
    return _hbt_usb_pbap_prepare_peer(peer);
}

static void _hudi_bluetooth_on_hfp_client_connection_state_changed(const bt_addr_t *addr,
    bt_hfp_client_connection_state_t state, unsigned int peer_feat, unsigned int chld_feat)
{
    (void)peer_feat;
    (void)chld_feat;

    if (addr) {
        char addr_str[BT_ADDR_STR_LEN];
        const char *state_str = (state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTED) ? "DISCONNECTED" :
            (state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTING) ? "CONNECTING" :
            (state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED) ? "CONNECTED" :
            (state == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED) ? "SLC_CONNECTED" :
            (state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTING) ? "DISCONNECTING" : "UNKNOWN";

        bt_addr_to_string(addr, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: HFP Client connection state: %s -> %s\n", addr_str, state_str);
        if (state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
            state == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED) {
            s_hbt_usb_hfp_connected_peer = *addr;
            s_hbt_usb_hfp_connected_valid = true;
        } else if (state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTING ||
                   state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTED) {
            if (s_hbt_usb_hfp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_hfp_connected_peer)) {
                s_hbt_usb_hfp_connected_valid = false;
                memset(&s_hbt_usb_hfp_connected_peer, 0, sizeof(s_hbt_usb_hfp_connected_peer));
                _hbt_usb_hfp_reset_call_state("hfp_disconnect");
            }
        }
    }

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    bool kicked = false;

    if (addr) {
        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        if (g_hbt_usb_hid_ble_ar_audio_wait_active &&
            bt_addr_equal(addr, &g_hbt_usb_hid_ble_ar_audio_wait_peer)) {
            if (state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
                state == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED)
                g_hbt_usb_hid_ble_ar_hfp_ok = true;
            else if (state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTED ||
                     state == BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTING)
                g_hbt_usb_hid_ble_ar_hfp_ok = false;
            kicked = true;
        }
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        if (kicked)
            _hbt_usb_ble_hid_autoreconnect_audio_try_gate();
    }
#endif
#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    if (state == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
        state == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED)
        _hbt_usb_ble_maybe_start_delayed_attach_adv();
#endif
#if !HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    (void)state;
#endif
}

static int _hudi_bluetooth_hbt_usb_profiles_init(void)
{
    int ret = 0;

    if (g_bt_usb_ctx.profiles_inited)
        return 0;

    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: skip Classic profile init in %s mode\n",
            _hbt_usb_transport_mode_name());
        return 0;
    }

    bt_a2dp_callbacks_t a2dp_callbacks = {
        .on_connection_state_changed = _hudi_bluetooth_on_a2dp_connection_state_changed,
        .on_audio_state_changed = _hudi_bluetooth_on_a2dp_audio_state_changed,
        .on_audio_config_changed = _hudi_bluetooth_on_a2dp_audio_config_changed,
    };
    ret = bt_a2dp_register_callbacks(&a2dp_callbacks);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "bt_a2dp_register_callbacks failed: %d\n", ret);
    }
    ret = hudi_bluetooth_hbt_usb_audio_register_callbacks();
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt usb audio callback register failed: %d\n", ret);
    }

    if (!g_bt_usb_bt_api_pre_enable_done) {
        ret = bt_avrcp_controller_init();
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "bt_avrcp_controller_init failed: %d\n", ret);
        } else {
            bt_avrcp_callbacks_t avrcp_callbacks = { 0 };
            ret = bt_avrcp_register_callbacks(&avrcp_callbacks);
            if (ret != BT_STATUS_SUCCESS) {
                hudi_log(HUDI_LL_WARNING, "bt_avrcp_register_callbacks failed: %d\n", ret);
            }
        }
    }

    bt_hfp_client_callbacks_t hfp_callbacks = {
        .on_connection_state_changed = _hudi_bluetooth_on_hfp_client_connection_state_changed,
        .on_call_changed = _hudi_bluetooth_on_hfp_client_call_changed,
        .on_callsetup_changed = _hudi_bluetooth_on_hfp_client_callsetup_changed,
        .on_clip_changed = _hudi_bluetooth_on_hfp_client_clip_changed,
    };
    ret = bt_hfp_client_init(&hfp_callbacks);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "bt_hfp_client_init failed: %d\n", ret);
    }

    g_bt_usb_ctx.profiles_inited = true;
    usleep(HUDI_HBT_USB_PROFILES_INIT_DELAY_US);
    return 0;
}

static void _hudi_bluetooth_btaddr_to_hudi(const bt_addr_t *in, hudi_bluetooth_device_t *out)
{
    if (!in || !out)
        return;
    memcpy(out->mac, in->addr, sizeof(out->mac));
}

static int _hudi_bluetooth_parse_mac(const char *s, bt_addr_t *out)
{
    int i = 0;
    unsigned int v = 0;
    const char *p = s;

    if (!s || !out)
        return -1;

    memset(out, 0, sizeof(*out));
    for (i = 0; i < 6; ++i) {
        if (sscanf(p, "%2x", &v) != 1)
            return -1;
        out->addr[i] = (uint8_t)v;
        if (i < 5) {
            p = strchr(p, ':');
            if (!p)
                return -1;
            ++p;
        }
    }
#ifdef BT_ADDR_TYPE_PUBLIC
    out->type = BT_ADDR_TYPE_PUBLIC;
#endif
    return 0;
}

static void _hudi_bluetooth_notify(hudi_bluetooth_event_e evt, void *arg)
{
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;
    if (!inst || !inst->notifier)
        return;
    inst->notifier((hudi_handle)inst, evt, arg, inst->user_data);
}

/*
 * Deliver DEV_STATUS_ACTIVE / DEV_STATUS_DISCONNECTED notifiers off the BT adapter callback thread
 * so HSVC bt.c can block (rename + rf_on, etc.) without stalling pairing/HCI on the stack thread.
 */
typedef enum {
    HBT_USB_ADP_EVT_ACTIVE = 1,
    HBT_USB_ADP_EVT_DISCONNECTED,
    HBT_USB_ADP_EVT_CONNECTED,
    HBT_USB_ADP_EVT_DEV_DISCONNECTED_STATUS,
    HBT_USB_ADP_EVT_INQUIRY_RES,
    HBT_USB_ADP_EVT_INQUIRING,
    HBT_USB_ADP_EVT_INQUIRY_COMPLETE,
    HBT_USB_ADP_EVT_HID_STATUS,
    HBT_USB_ADP_EVT_HID_TOUCH_READY,
} hbt_usb_adapter_evt_t;

typedef struct {
    hbt_usb_adapter_evt_t type;
    hudi_bluetooth_device_t inquiry_res;
    hudi_bluetooth_hid_device_status_e hid_status;
} hbt_usb_adapter_evt_msg_t;

#define HBT_USB_ADP_EVT_QUEUE_CAP 16
static pthread_mutex_t g_hbt_usb_adp_evt_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_hbt_usb_adp_evt_cond = PTHREAD_COND_INITIALIZER;
static hbt_usb_adapter_evt_msg_t g_hbt_usb_adp_evt_q[HBT_USB_ADP_EVT_QUEUE_CAP];
static unsigned g_hbt_usb_adp_evt_q_len;
static unsigned g_hbt_usb_adp_evt_q_head;
static pthread_t g_hbt_usb_adp_evt_tid;
static bool g_hbt_usb_adp_evt_thread_started;

static void _hbt_usb_adp_evt_queue_clear(void)
{
    g_hbt_usb_adp_evt_q_len = 0;
    g_hbt_usb_adp_evt_q_head = 0;
}

static int _hbt_usb_adp_evt_enqueue(const hbt_usb_adapter_evt_msg_t *ev)
{
    hbt_usb_adapter_evt_msg_t msg;

    if (!ev)
        return -1;
    if (g_hbt_usb_adp_evt_q_len >= HBT_USB_ADP_EVT_QUEUE_CAP) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: adapter evt queue full, drop ev=%d\n", (int)ev->type);
        return -1;
    }
    msg = *ev;
    {
        unsigned tail = (g_hbt_usb_adp_evt_q_head + g_hbt_usb_adp_evt_q_len) % HBT_USB_ADP_EVT_QUEUE_CAP;

        g_hbt_usb_adp_evt_q[tail] = msg;
        g_hbt_usb_adp_evt_q_len++;
    }
    return 0;
}

static int _hbt_usb_adp_evt_dequeue(hbt_usb_adapter_evt_msg_t *out)
{
    if (g_hbt_usb_adp_evt_q_len == 0 || !out)
        return -1;
    *out = g_hbt_usb_adp_evt_q[g_hbt_usb_adp_evt_q_head];
    g_hbt_usb_adp_evt_q_head = (g_hbt_usb_adp_evt_q_head + 1) % HBT_USB_ADP_EVT_QUEUE_CAP;
    g_hbt_usb_adp_evt_q_len--;
    return 0;
}

static void *_hbt_usb_adapter_evt_worker(void *arg)
{
    hbt_usb_adapter_evt_msg_t ev;

    (void)arg;

    for (;;) {
        pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
        while (g_hbt_usb_adp_evt_q_len == 0)
            pthread_cond_wait(&g_hbt_usb_adp_evt_cond, &g_hbt_usb_adp_evt_mutex);
        (void)_hbt_usb_adp_evt_dequeue(&ev);
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);

        if (ev.type == HBT_USB_ADP_EVT_ACTIVE) {
            if (!g_bt_usb_ctx.adapter_enabled) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: adapter evt worker: skip stale DEV_STATUS_ACTIVE (adapter already OFF)\n");
                continue;
            }
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: adapter evt worker -> notifier(DEV_STATUS_ACTIVE)\n");
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_ACTIVE, NULL);
        } else if (ev.type == HBT_USB_ADP_EVT_DISCONNECTED) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: adapter evt worker -> notifier(DEV_STATUS_DISCONNECTED)\n");
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED, NULL);
        } else if (ev.type == HBT_USB_ADP_EVT_CONNECTED) {
            bool connected = true;

            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: adapter evt worker -> notifier(DEV_STATUS_CONNECTED/CONNECT_STATUS_UPDATE)\n");
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED, NULL);
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE, (void *)(uintptr_t)connected);
        } else if (ev.type == HBT_USB_ADP_EVT_DEV_DISCONNECTED_STATUS) {
            bool connected = false;

            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: adapter evt worker -> notifier(DEV_STATUS_DISCONNECTED/CONNECT_STATUS_UPDATE)\n");
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED, NULL);
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE, (void *)(uintptr_t)connected);
        } else if (ev.type == HBT_USB_ADP_EVT_INQUIRY_RES) {
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_INQUIRY_RES, &ev.inquiry_res);
        } else if (ev.type == HBT_USB_ADP_EVT_INQUIRING) {
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_INQUIRING, NULL);
        } else if (ev.type == HBT_USB_ADP_EVT_INQUIRY_COMPLETE) {
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_INQUIRY_COMPLETE, NULL);
        } else if (ev.type == HBT_USB_ADP_EVT_HID_STATUS) {
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS, (void *)(uintptr_t)ev.hid_status);
        } else if (ev.type == HBT_USB_ADP_EVT_HID_TOUCH_READY) {
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_HID_TOUCH_READY, NULL);
        }
    }

    return NULL;
}

/*
 * Long-lived thread: create once from hudi_bluetooth_hbt_usb_attach(), never joined.
 * Only delivers ACTIVE/DISCONNECTED to the registered notifier (bt.c) off the BT callback thread.
 */
static int _hbt_usb_adapter_evt_thread_start(void)
{
    int e;

    if (g_hbt_usb_adp_evt_thread_started)
        return 0;

    e = pthread_create(&g_hbt_usb_adp_evt_tid, NULL, _hbt_usb_adapter_evt_worker, NULL);
    if (e != 0) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb: pthread_create(adapter_evt_worker) failed %d\n", e);
        return -1;
    }
    (void)pthread_detach(g_hbt_usb_adp_evt_tid);
    g_hbt_usb_adp_evt_thread_started = true;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: adapter evt worker thread started at attach (persistent)\n");
    return 0;
}

static void _hbt_usb_request_active_notify_async(void)
{
    hbt_usb_adapter_evt_msg_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_ACTIVE;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR, "hbt_usb: fallback sync notify DEV_STATUS_ACTIVE\n");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_ACTIVE, NULL);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

/*
 * OFF supersedes any queued ACTIVE that has not been consumed yet.
 */
static void _hbt_usb_request_disconnected_notify_async(void)
{
    hbt_usb_adapter_evt_msg_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_DISCONNECTED;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR, "hbt_usb: fallback sync notify DEV_STATUS_DISCONNECTED\n");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED, NULL);
        return;
    }
    _hbt_usb_adp_evt_queue_clear();
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

static void _hbt_usb_request_connected_notify_async(void)
{
    hbt_usb_adapter_evt_msg_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_CONNECTED;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        bool connected = true;

        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR,
            "hbt_usb: fallback sync notify DEV_STATUS_CONNECTED/CONNECT_STATUS_UPDATE\n");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED, NULL);
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE, (void *)(uintptr_t)connected);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

static void _hbt_usb_request_device_disconnected_notify_async(void)
{
    hbt_usb_adapter_evt_msg_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_DEV_DISCONNECTED_STATUS;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        bool connected = false;

        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR,
            "hbt_usb: fallback sync notify DEV_STATUS_DISCONNECTED/CONNECT_STATUS_UPDATE\n");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED, NULL);
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE, (void *)(uintptr_t)connected);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

static void _hbt_usb_request_inquiry_res_notify_async(const hudi_bluetooth_device_t *inquiry_res)
{
    hbt_usb_adapter_evt_msg_t ev;

    if (!inquiry_res)
        return;
    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_INQUIRY_RES;
    ev.inquiry_res = *inquiry_res;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR, "hbt_usb: fallback sync notify INQUIRY_RES\n");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_INQUIRY_RES, (void *)inquiry_res);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

static void _hbt_usb_request_inquiry_state_notify_async(bool discovering)
{
    hbt_usb_adapter_evt_msg_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = discovering ? HBT_USB_ADP_EVT_INQUIRING : HBT_USB_ADP_EVT_INQUIRY_COMPLETE;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR, "hbt_usb: fallback sync notify discovery_state=%d\n", discovering ? 1 : 0);
        _hudi_bluetooth_notify(
            discovering ? HUDI_BLUETOOTH_EVT_INQUIRING : HUDI_BLUETOOTH_EVT_INQUIRY_COMPLETE, NULL);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

static void _hbt_usb_request_hid_touch_ready_notify_async(void)
{
    hbt_usb_adapter_evt_msg_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_HID_TOUCH_READY;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: fallback sync notify HID_TOUCH_READY\n");
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_HID_TOUCH_READY, NULL);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
}

static void _hbt_usb_request_hid_status_notify_async(hudi_bluetooth_hid_device_status_e status)
{
    hbt_usb_adapter_evt_msg_t ev;
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;
    hudi_bluetooth_hid_device_status_e prev_sta = g_hbt_usb_hid_status;
    bool enqueue_touch_ready = false;

    if (inst && inst->module)
        inst->module->hid_status = status;
    g_hbt_usb_hid_status = status;

    if (status == HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED &&
        prev_sta != HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED) {
        enqueue_touch_ready = true;
        if (g_hbt_usb_hid_peer_valid)
            _hbt_usb_hid_peer_name_refresh(&g_hbt_usb_hid_peer_addr);
        _hbt_usb_hid_request_peer_name_after_connect();
    }

    memset(&ev, 0, sizeof(ev));
    ev.type = HBT_USB_ADP_EVT_HID_STATUS;
    ev.hid_status = status;
    pthread_mutex_lock(&g_hbt_usb_adp_evt_mutex);
    if (!g_hbt_usb_adp_evt_thread_started) {
        pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
        hudi_log(HUDI_LL_ERROR, "hbt_usb: fallback sync notify HID_DEVICE_STATUS=%d\n", (int)status);
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS, (void *)(uintptr_t)status);
        if (enqueue_touch_ready)
            _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_HID_TOUCH_READY, NULL);
        return;
    }
    (void)_hbt_usb_adp_evt_enqueue(&ev);
    pthread_cond_signal(&g_hbt_usb_adp_evt_cond);
    pthread_mutex_unlock(&g_hbt_usb_adp_evt_mutex);
    if (enqueue_touch_ready)
        _hbt_usb_request_hid_touch_ready_notify_async();
}

static void _hudi_bluetooth_on_adapter_property_changed(int property_type, const void *value)
{
    (void)property_type;
    (void)value;
}

/*
 * hbt_tests/main.c is_classic_bonded_device(): used to log and mirror Classic ACL handling.
 */
static bool _hudi_hbt_usb_is_classic_bonded_device(const bt_addr_t *addr)
{
    bt_addr_t classic;

    if (!addr)
        return false;
    /* Accept exact or byte-reversed forms; identity comes from bond-list lookup. */
    return _hbt_usb_lookup_classic_bond_list_addr(addr, &classic);
}

/* Any bonded record (Classic/BLE/DUAL), including alias/RPA vs identity match. */
static bool _hbt_usb_is_bonded_peer_any(const bt_addr_t *addr)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int i;

    if (!addr || !_hbt_usb_bt_addr_is_nonzero(addr))
        return false;
    if (bt_device_get_bonded_devices(list, &count) != BT_STATUS_SUCCESS || count <= 0)
        return false;
    for (i = 0; i < count; i++) {
        if (bt_addr_equal(addr, &list[i].addr) ||
            _hbt_usb_peer_addr_matches(addr, &list[i].addr) ||
            _hbt_usb_addr_bytes_reversed_equal(addr, &list[i].addr))
            return true;
    }
    if (g_hbt_usb_single_bond_nv_keeper_valid &&
        (_hbt_usb_peer_addr_matches(addr, &g_hbt_usb_single_bond_nv_keeper) ||
            _hbt_usb_addr_bytes_reversed_equal(addr, &g_hbt_usb_single_bond_nv_keeper) ||
            bt_addr_equal(addr, &g_hbt_usb_single_bond_nv_keeper)))
        return true;
    return false;
}

/* Resolve Classic/DUAL bonded identity for a BLE RPA/identity (Android coexist reconnect). */
static bool _hbt_usb_find_classic_bonded_for_peer(const bt_addr_t *hint, bt_addr_t *out_classic)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int i;
    bt_addr_t canonical;

    if (!out_classic)
        return false;
    memset(out_classic, 0, sizeof(*out_classic));
    if (!hint || !_hbt_usb_bt_addr_is_nonzero(hint))
        return false;

    if (_hbt_usb_lookup_classic_bond_list_addr(hint, out_classic))
        return true;

    if (_hbt_usb_try_resolve_canonical_classic_addr(hint, &canonical) &&
        _hbt_usb_lookup_classic_bond_list_addr(&canonical, out_classic))
        return true;

    if (bt_device_get_bonded_devices(list, &count) != BT_STATUS_SUCCESS || count <= 0)
        return false;
    for (i = 0; i < count; i++) {
        if (list[i].type != BT_DEVICE_TYPE_BREDR && list[i].type != BT_DEVICE_TYPE_DUAL &&
            list[i].type != 0)
            continue;
        if (bt_addr_equal(hint, &list[i].addr) ||
            _hbt_usb_addr_bytes_reversed_equal(hint, &list[i].addr) ||
            _hbt_usb_peer_addr_matches(hint, &list[i].addr)) {
            *out_classic = list[i].addr;
            return true;
        }
    }
    if (g_hbt_usb_single_bond_nv_keeper_valid) {
        for (i = 0; i < count; i++) {
            if (list[i].type != BT_DEVICE_TYPE_BREDR && list[i].type != BT_DEVICE_TYPE_DUAL &&
                list[i].type != 0)
                continue;
            if (_hbt_usb_peer_addr_matches(&list[i].addr, &g_hbt_usb_single_bond_nv_keeper) ||
                bt_addr_equal(&list[i].addr, &g_hbt_usb_single_bond_nv_keeper) ||
                _hbt_usb_addr_bytes_reversed_equal(&list[i].addr,
                    &g_hbt_usb_single_bond_nv_keeper)) {
                *out_classic = list[i].addr;
                return true;
            }
        }
    }
    return false;
}

/*
 * Exported for HBT stack overlay (btif_dm.cc) ??main.c Hudihid* parity for Dual+iOS coexist.
 * BLE-only: always inactive (returns 0).
 */
static bool _hbt_usb_hudihid_ios_coexist_enabled(void)
{
    if (!_hbt_usb_transport_classic_enabled() || !_hbt_usb_transport_ble_enabled())
        return false;
    if (g_hbt_usb_hid_inited || g_hbt_usb_hid_rf_defer_pending ||
        g_hbt_usb_classic_profile_connect_deferred_by_hid ||
        g_hbt_usb_hid_adv_paused_for_connection || g_hbt_usb_hid_classic_resume_pending)
        return true;
    return false;
}

/* Classic A2DP already up for this peer ? do not re-serialize / re-arm fallback. */
static bool _hbt_usb_classic_media_already_up(const bt_addr_t *classic_addr)
{
    bt_a2dp_connection_state_t ast;

    if (!classic_addr || !_hbt_usb_bt_addr_is_nonzero(classic_addr))
        return false;
    if (s_hbt_usb_a2dp_connected_valid &&
        (bt_addr_equal(classic_addr, &s_hbt_usb_a2dp_connected_peer) ||
            _hbt_usb_addr_bytes_reversed_equal(classic_addr, &s_hbt_usb_a2dp_connected_peer) ||
            _hbt_usb_peer_addr_matches(classic_addr, &s_hbt_usb_a2dp_connected_peer)))
        return true;
    if (bt_a2dp_get_connection_state(&ast) == BT_STATUS_SUCCESS &&
        ast == BT_A2DP_CONNECTION_STATE_CONNECTED)
        return true;
    return false;
}

/* Classic HFP already up for this peer (exact / reversed / alias). */
static bool _hbt_usb_classic_hfp_already_up(const bt_addr_t *classic_addr)
{
    if (!s_hbt_usb_hfp_connected_valid || !classic_addr ||
        !_hbt_usb_bt_addr_is_nonzero(classic_addr))
        return false;
    return bt_addr_equal(classic_addr, &s_hbt_usb_hfp_connected_peer) ||
        _hbt_usb_addr_bytes_reversed_equal(classic_addr, &s_hbt_usb_hfp_connected_peer) ||
        _hbt_usb_peer_addr_matches(classic_addr, &s_hbt_usb_hfp_connected_peer);
}

/* main.c HudihidShouldHoldClassicFallback */
static bool _hbt_usb_should_hold_classic_fallback(const bt_addr_t *classic_addr)
{
    if (!(g_hbt_usb_hid_inited || _hbt_usb_transport_classic_enabled()))
        return false;
    if (g_hbt_usb_classic_profile_connect_deferred) {
        if (classic_addr) {
            char addr_str[BT_ADDR_STR_LEN];
            bt_addr_to_string(classic_addr, addr_str);
        }
        return true;
    }
    if (g_hbt_usb_hid_classic_resume_pending) {
        if (classic_addr) {
            char addr_str[BT_ADDR_STR_LEN];
            bt_addr_to_string(classic_addr, addr_str);
        }
        return true;
    }
    if (g_hbt_usb_pending_profile_connect && classic_addr &&
        bt_addr_equal(classic_addr, &g_hbt_usb_pending_profile_connect_addr)) {
        char addr_str[BT_ADDR_STR_LEN];
        bt_addr_to_string(classic_addr, addr_str);
        return true;
    }
    /*
     * iosdual / main.c coexist intent: serialize Classic A2DP open against an active
     * BLE GATT/SMP window. arm_coexist_classic_fallback() clears deferred_by_hid, so
     * Classic-first then BLE-later races previously fell through and opened A2DP during SMP.
     */
    if (_hbt_usb_ble_adv_dual_mode() && g_hbt_usb_hid_ble_gatt_active &&
        !g_hbt_usb_hid_activity_seen) {
        if (classic_addr && s_hbt_usb_a2dp_connected_valid &&
            bt_addr_equal(classic_addr, &s_hbt_usb_a2dp_connected_peer))
            return false;
        if (classic_addr) {
            char addr_str[BT_ADDR_STR_LEN];
            bt_addr_to_string(classic_addr, addr_str);
        }
        return true;
    }
    return false;
}

/* main.c hudihid_should_gate_classic_for_ble_window */
static bool _hbt_usb_should_gate_classic_for_ble_window(void)
{
    if (!_hbt_usb_hudihid_ios_coexist_enabled())
        return false;
    if (!g_hbt_usb_classic_profile_connect_deferred_by_hid)
        return false;
    /* Only serialize Classic profile startup when a real BLE GATT/SMP transaction is active. */
    return g_hbt_usb_hid_ble_gatt_active;
}

static bool _hbt_usb_is_bonded_ble_reconnect_context(bt_addr_t *out_classic_addr)
{
    bt_addr_t classic_addr;

    memset(&classic_addr, 0, sizeof(classic_addr));
    if (!_hbt_usb_hudihid_ios_coexist_enabled())
        return false;
    if (!g_hbt_usb_hid_ble_gatt_active)
        return false;
    /*
     * BLE-first first-pair + CTKD creates a Classic bond/ACL in-session. That is NOT a
     * bonded reconnect; keep 15s settle / 5s media (main.c Classic-first parity).
     */
    if (g_hbt_usb_ble_first_pair_session)
        return false;
    if (g_hbt_usb_wait_hid_attach_after_pair && !g_hbt_usb_hid_activity_seen)
        return false;

    if (g_hbt_usb_hid_peer_valid &&
        _hbt_usb_try_resolve_canonical_classic_addr(&g_hbt_usb_hid_peer_addr, &classic_addr)) {
        if (out_classic_addr)
            *out_classic_addr = classic_addr;
        return true;
    }
    /* main.c bond_list path: bonded BLE reconnect with RPA/identity. */
    if (_hbt_usb_find_classic_bonded_for_peer(&g_hbt_usb_hid_ble_gatt_addr, &classic_addr) ||
        (g_hbt_usb_hid_peer_valid &&
            _hbt_usb_find_classic_bonded_for_peer(&g_hbt_usb_hid_peer_addr, &classic_addr))) {
        if (out_classic_addr)
            *out_classic_addr = classic_addr;
        return true;
    }
    return false;
}

static int _hbt_usb_get_ble_settle_timeout_ms(void)
{
    bt_addr_t bonded_classic_addr;

    memset(&bonded_classic_addr, 0, sizeof(bonded_classic_addr));
    if (_hbt_usb_is_bonded_ble_reconnect_context(&bonded_classic_addr))
        return HUDI_HBT_USB_IOS_BONDED_RECONNECT_SETTLE_TIMEOUT_MS;
    return 15000;
}

static void _hbt_usb_get_classic_fallback_delays(bool bonded_ble_reconnect, int *media_delay_ms,
    int *hfp_delay_ms)
{
    if (!media_delay_ms || !hfp_delay_ms)
        return;
    if (bonded_ble_reconnect) {
        *media_delay_ms = HUDI_HBT_USB_IOS_BONDED_RECONNECT_MEDIA_DELAY_MS;
        *hfp_delay_ms = HUDI_HBT_USB_IOS_BONDED_RECONNECT_HFP_DELAY_MS;
        return;
    }
    *media_delay_ms = HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS;
    *hfp_delay_ms = HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS;
}

int btif_dm_get_hudihid_ios_coexist(void)
{
    return _hbt_usb_hudihid_ios_coexist_enabled() ? 1 : 0;
}

int btif_dm_is_hudihid_ble_gatt_active_for_addr(const bt_addr_t *addr)
{
    if (!btif_dm_get_hudihid_ios_coexist())
        return 0;
    if (!g_hbt_usb_hid_ble_gatt_active || !addr)
        return 0;
    return bt_addr_equal(addr, &g_hbt_usb_hid_ble_gatt_addr) ? 1 : 0;
}

int btif_dm_is_hudihid_ble_coexist_context_active_for_addr(const bt_addr_t *addr)
{
    if (!btif_dm_get_hudihid_ios_coexist())
        return 0;
    if (!g_hbt_usb_hid_ble_gatt_active || !addr)
        return 0;
    if (bt_addr_equal(addr, &g_hbt_usb_hid_ble_gatt_addr))
        return 1;
    if (g_hbt_usb_hid_classic_acl_valid && bt_addr_equal(addr, &g_hbt_usb_hid_classic_acl_addr))
        return 1;
    if (g_hbt_usb_hid_peer_valid && bt_addr_equal(addr, &g_hbt_usb_hid_peer_addr))
        return 1;
    if (_hudi_hbt_usb_is_classic_bonded_device(addr))
        return 1;
    return 0;
}

int btif_dm_is_hudihid_ble_coexist_context_active_for_addr_bytes(const uint8_t *addr)
{
    bt_addr_t tmp_addr;

    if (!addr)
        return 0;
    memset(&tmp_addr, 0, sizeof(tmp_addr));
    memcpy(tmp_addr.addr, addr, sizeof(tmp_addr.addr));
    return btif_dm_is_hudihid_ble_coexist_context_active_for_addr(&tmp_addr);
}

int btif_dm_is_hudihid_classic_acl_active(void)
{
    if (!btif_dm_get_hudihid_ios_coexist())
        return 0;
    return (g_hbt_usb_hid_classic_acl_valid || g_hbt_usb_hid_canonical_classic_valid) ? 1 : 0;
}

int btif_dm_get_hudihid_classic_acl_addr_bytes(uint8_t *addr)
{
    if (!addr)
        return 0;
    if (!btif_dm_get_hudihid_ios_coexist())
        return 0;
    if (g_hbt_usb_hid_classic_acl_valid) {
        memcpy(addr, g_hbt_usb_hid_classic_acl_addr.addr, sizeof(g_hbt_usb_hid_classic_acl_addr.addr));
        return 1;
    }
    if (g_hbt_usb_hid_canonical_classic_valid) {
        memcpy(addr, g_hbt_usb_hid_canonical_classic_addr.addr,
            sizeof(g_hbt_usb_hid_canonical_classic_addr.addr));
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
    if (_hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_last_le_addr)) {
        memcpy(addr, g_hbt_usb_last_le_addr.addr, sizeof(g_hbt_usb_last_le_addr.addr));
        return 1;
    }
    if (g_hbt_usb_hid_ble_gatt_active) {
        memcpy(addr, g_hbt_usb_hid_ble_gatt_addr.addr, sizeof(g_hbt_usb_hid_ble_gatt_addr.addr));
        return 1;
    }
    if (g_hbt_usb_hid_peer_valid) {
        memcpy(addr, g_hbt_usb_hid_peer_addr.addr, sizeof(g_hbt_usb_hid_peer_addr.addr));
        return 1;
    }
    return 0;
}

void bt_test_notify_ble_gatt_activity(const uint8_t *bda, uint16_t handle, bool is_read, bool is_cccd_write)
{
    bt_addr_t addr;

    (void)handle;
    (void)is_read;
    (void)is_cccd_write;
    if (!bda || !g_hbt_usb_hid_inited)
        return;
    memset(&addr, 0, sizeof(addr));
    memcpy(addr.addr, bda, sizeof(addr.addr));
    if (!g_hbt_usb_hid_activity_seen || is_cccd_write) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: HID GATT activity (read=%d cccd=%d handle=0x%04x)\n",
            is_read ? 1 : 0, is_cccd_write ? 1 : 0, (unsigned)handle);
    }
#if HUDI_HBT_USB_HID_TP_DEBUG
    if (is_cccd_write) {
        hudi_log(HUDI_LL_WARNING,
            "[HID_TP_TRACE] CCCD activity handle=0x%04x (phone HID notify subscribe step)\n",
            (unsigned)handle);
        _hbt_usb_hid_trace_connected_gate("cccd_write");
    } else if (is_read) {
        hudi_log(HUDI_LL_WARNING,
            "[HID_TP_TRACE] GATT read activity handle=0x%04x (ReportMap=0x0049 Input=0x0041 typical)\n",
            (unsigned)handle);
    }
#endif
    _hbt_usb_hid_mark_peer(&addr);
    g_hbt_usb_hid_activity_seen = true;
    _hbt_usb_first_pair_hid_attach_cancel();
    if (btif_dm_get_hudihid_ios_coexist() && g_hbt_usb_hid_rf_defer_pending &&
        g_hbt_usb_hid_classic_resume_pending) {
        g_hbt_usb_hid_classic_resume_pending = false;
        _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
    }
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    /* main.c HudihidMaybeResumeClassicOnBleActivity: early release Classic fallback on HID activity */
    if (_hbt_usb_hudihid_ios_coexist_enabled() &&
        g_hbt_usb_classic_profile_connect_deferred_by_hid &&
        g_hbt_usb_hid_classic_resume_pending &&
        g_hbt_usb_classic_profile_fallback &&
        !g_hbt_usb_hid_ble_activity_resume_triggered) {
        bt_addr_t classic_addr;

        /*
         * BLE-first CTKD first-pair: early GATT read/CCCD must not shrink settle to the
         * bonded-reconnect path (iPhone drops Classic ACL with 0x13 mid-SDP).
         */
        if (g_hbt_usb_ble_first_pair_session) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: HID BLE activity during first-pair; keep Classic fallback deferred "
                "(handle=0x%04x read=%d cccd=%d)\n",
                (unsigned)handle, is_read ? 1 : 0, is_cccd_write ? 1 : 0);
        } else if (_hbt_usb_try_resolve_canonical_classic_addr(&addr, &classic_addr) &&
            _hudi_hbt_usb_is_classic_bonded_device(&classic_addr)) {
            g_hbt_usb_hid_ble_activity_resume_triggered = true;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: HID BLE activity; resume Classic fallback early (handle=0x%04x read=%d cccd=%d)\n",
                (unsigned)handle, is_read ? 1 : 0, is_cccd_write ? 1 : 0);
            _hbt_usb_resume_classic_profiles_delayed(0);
        }
    }
#endif
    _hbt_usb_hid_maybe_notify_connected("stack_gatt_activity");
}

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
static void _hbt_usb_log_autoreconnect_stage_context(const char *tag, const bt_addr_t *addr)
{
    bool connected = false;
    bool a2dp_ok = false;
    bool hfp_ok = false;
    int conn_st;
    char addr_str[BT_ADDR_STR_LEN];
    bt_hfp_client_connection_state_t hst;
    bt_a2dp_connection_state_t ast;

    if (!addr)
        return;

    bt_addr_to_string(addr, addr_str);
    conn_st = bt_device_is_connected(addr, &connected);
    if (bt_hfp_client_get_connection_state(addr, &hst) == BT_STATUS_SUCCESS) {
        if (hst == BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED ||
            hst == BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED)
            hfp_ok = true;
    }
    if (bt_a2dp_get_connection_state(&ast) == BT_STATUS_SUCCESS &&
        ast == BT_A2DP_CONNECTION_STATE_CONNECTED)
        a2dp_ok = true;
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: %s auto-reconnect ctx peer=%s stage=%s conn_st=%d connected=%d "
        "a2dp=%d hfp=%d outgoing=%d acl_wait=%d profiles_started=%d\n",
        tag ? tag : "autoreconnect", addr_str,
        _hbt_usb_autoreconnect_stage_to_string(g_hbt_usb_ar_stage),
        conn_st, connected ? 1 : 0, a2dp_ok ? 1 : 0, hfp_ok ? 1 : 0,
        g_hbt_usb_outgoing_connection ? 1 : 0,
        g_hbt_usb_autoreconnect_acl_first_wait_phase ? 1 : 0,
        g_hbt_usb_ar_classic_profiles_started ? 1 : 0);
}

static void _hbt_usb_get_autoreconnect_path(char *buf, size_t len, const char *filename)
{
    const char *base = bt_config_get_path();

    if (!base)
        base = "";
    (void)snprintf(buf, len, "%s%s", base, filename);
}

static void _hbt_usb_ensure_config_dir_exists(const char *path)
{
    char dir[256];
    size_t n;
    size_t i;

    n = strlen(path);
    if (n >= sizeof(dir))
        return;
    memcpy(dir, path, n + 1);
    for (i = n; i > 0; i--) {
        if (dir[i - 1] == '/') {
            dir[i - 1] = '\0';
            if (dir[0] != '\0')
                (void)mkdir(dir, (mode_t)0755);
            break;
        }
    }
}

static void _hbt_usb_save_autoreconnect_list(void)
{
    char path[256];
    FILE *f;
    int i;

    _hbt_usb_get_autoreconnect_path(path, sizeof(path), HUDI_HBT_USB_AUTORECONNECT_LIST_FILE);
    _hbt_usb_ensure_config_dir_exists(path);
    f = fopen(path, "w");
    if (!f) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: Auto-reconnect [SAVE] failed errno=%d\n", errno);
        return;
    }
    for (i = 0; i < g_hbt_usb_autoreconnect_count; i++) {
        char addr_str[BT_ADDR_STR_LEN];

        bt_addr_to_string(&g_hbt_usb_autoreconnect_list[i].addr, addr_str);
        (void)fprintf(f, "%d %s\n", g_hbt_usb_autoreconnect_list[i].priority, addr_str);
    }
    (void)fclose(f);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [SAVE] %d devices -> %s\n", g_hbt_usb_autoreconnect_count,
        path);
}

static void _hbt_usb_load_autoreconnect_list(void)
{
    char line[80];
    char path[256];
    FILE *f;
    size_t j;

    _hbt_usb_get_autoreconnect_path(path, sizeof(path), HUDI_HBT_USB_AUTORECONNECT_LIST_FILE);
    f = fopen(path, "r");
    g_hbt_usb_autoreconnect_count = 0;
    if (!f) {
        _hbt_usb_get_autoreconnect_path(path, sizeof(path), HUDI_HBT_USB_AUTORECONNECT_LEGACY_FILE);
        f = fopen(path, "r");
        if (f && fgets(line, (int)sizeof(line), f)) {
            bt_addr_t addr;

            (void)fclose(f);
            for (j = 0; j < sizeof(line); j++) {
                if (line[j] == '\n' || line[j] == '\r')
                    line[j] = '\0';
            }
            if (bt_addr_from_string(line, &addr) == 0) {
                _hbt_usb_add_device_to_priority_list(&addr, "load_legacy_migrate");
                (void)unlink(path);
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [LOAD] migrated 1 device from legacy %s\n", path);
            }
        } else if (f) {
            (void)fclose(f);
        }
        return;
    }

    while (g_hbt_usb_autoreconnect_count < HUDI_HBT_USB_AUTORECONNECT_MAX && fgets(line, (int)sizeof(line), f)) {
        int prio = 1;
        char addr_str[BT_ADDR_STR_LEN];

        memset(addr_str, 0, sizeof(addr_str));
        for (j = 0; j < sizeof(line); j++) {
            if (line[j] == '\n' || line[j] == '\r') {
                line[j] = '\0';
                break;
            }
        }
        if (sscanf(line, "%d %17s", &prio, addr_str) == 2) {
            /* ok */
        } else if (sscanf(line, "%17s", addr_str) == 1 && strchr(addr_str, ':') != NULL) {
            prio = 1;
        } else {
            continue;
        }
        {
            bt_addr_t addr;

            if (bt_addr_from_string(addr_str, &addr) == 0) {
                g_hbt_usb_autoreconnect_list[g_hbt_usb_autoreconnect_count].addr = addr;
                g_hbt_usb_autoreconnect_list[g_hbt_usb_autoreconnect_count].priority = prio;
                g_hbt_usb_autoreconnect_count++;
            }
        }
    }
    (void)fclose(f);
    if (g_hbt_usb_autoreconnect_count > 0) {
        _hbt_usb_get_autoreconnect_path(path, sizeof(path), HUDI_HBT_USB_AUTORECONNECT_LIST_FILE);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [LOAD] %d devices from %s\n", g_hbt_usb_autoreconnect_count,
            path);
    }
}

/*
 * Cold boot / BLE-first sessions may leave autoreconnect_list.conf empty while bond NV
 * and single-bond keeper still have the Android Classic identity. Seed AR so coexist
 * reconnect does not ABORT with list_count=0.
 */
static void _hbt_usb_seed_autoreconnect_from_bonded_if_empty(const char *tag)
{
    bt_bonded_device_t list[32];
    int count = 32;
    int i;
    bt_addr_t pick;
    char addr_str[BT_ADDR_STR_LEN];
    const char *reason = tag ? tag : "bonded_seed";

    if (!_hbt_usb_transport_classic_enabled())
        return;
    if (g_hbt_usb_autoreconnect_count > 0)
        return;
    if (bt_device_get_bonded_devices(list, &count) != BT_STATUS_SUCCESS || count <= 0)
        return;

    memset(&pick, 0, sizeof(pick));
    if (g_hbt_usb_single_bond_nv_keeper_valid) {
        for (i = 0; i < count; i++) {
            if (list[i].type != BT_DEVICE_TYPE_BREDR && list[i].type != BT_DEVICE_TYPE_DUAL &&
                list[i].type != 0)
                continue;
            if (bt_addr_equal(&list[i].addr, &g_hbt_usb_single_bond_nv_keeper) ||
                _hbt_usb_peer_addr_matches(&list[i].addr, &g_hbt_usb_single_bond_nv_keeper) ||
                _hbt_usb_addr_bytes_reversed_equal(&list[i].addr,
                    &g_hbt_usb_single_bond_nv_keeper)) {
                pick = list[i].addr;
                break;
            }
        }
    }
    if (!_hbt_usb_bt_addr_is_nonzero(&pick)) {
        for (i = 0; i < count; i++) {
            if (list[i].type == BT_DEVICE_TYPE_BREDR || list[i].type == BT_DEVICE_TYPE_DUAL ||
                list[i].type == 0) {
                pick = list[i].addr;
                break;
            }
        }
    }
    if (!_hbt_usb_bt_addr_is_nonzero(&pick))
        return;

    bt_addr_to_string(&pick, addr_str);
    _hbt_usb_add_device_to_priority_list(&pick, reason);
}

static void _hbt_usb_prune_autoreconnect_list_to_classic_bonded(void)
{
    int i;
    int keep = 0;
    int old_count = g_hbt_usb_autoreconnect_count;
    bool changed = false;

    /*
     * Dual/coexist: hbt_tests only skips non-classic at connect-time; it does not
     * persist-prune. Bond list often lags right after Classic key write, which
     * previously emptied autoreconnect_list.conf.
     */
    if (_hbt_usb_ble_adv_dual_mode()) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Auto-reconnect [PRUNE] dual skip persist prune (list=%d; skip at connect)\n",
            g_hbt_usb_autoreconnect_count);
        return;
    }

    for (i = 0; i < old_count; i++) {
        hudi_hbt_usb_autoreconnect_entry_t entry = g_hbt_usb_autoreconnect_list[i];

        if (!_hudi_hbt_usb_is_classic_bonded_device(&entry.addr)) {
            char addr_str[BT_ADDR_STR_LEN];

            bt_addr_to_string(&entry.addr, addr_str);
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: Auto-reconnect [PRUNE] drop non-classic-bonded entry %s (old prio=%d)\n",
                addr_str, entry.priority);
            changed = true;
            continue;
        }

        if (keep != i)
            changed = true;
        g_hbt_usb_autoreconnect_list[keep] = entry;
        g_hbt_usb_autoreconnect_list[keep].priority = keep + 1;
        keep++;
    }

    if (!changed)
        return;

    for (i = keep; i < old_count; i++)
        memset(&g_hbt_usb_autoreconnect_list[i], 0, sizeof(g_hbt_usb_autoreconnect_list[i]));
    g_hbt_usb_autoreconnect_count = keep;
    _hbt_usb_save_autoreconnect_list();
}

static void _hbt_usb_refresh_ble_hid_defer_policy_for_boot(void)
{
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    g_hbt_usb_hid_rf_defer_paired_reconnect =
        (g_hbt_usb_autoreconnect_enabled && g_hbt_usb_autoreconnect_count > 0);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: BLE HID defer policy boot armed=%d (autoreconnect_enabled=%d list_count=%d)\n",
        g_hbt_usb_hid_rf_defer_paired_reconnect ? 1 : 0,
        g_hbt_usb_autoreconnect_enabled ? 1 : 0, g_hbt_usb_autoreconnect_count);
#endif
}

static void _hbt_usb_add_device_to_priority_list(const bt_addr_t *addr, const char *caller)
{
    int idx;
    int i;
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr)
        return;
    if (!caller)
        caller = "?";

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: Auto-reconnect [LIST_ENTER] caller=%s tid=%p list_count=%d\n", caller,
        (void *)pthread_self(), g_hbt_usb_autoreconnect_count);

    idx = -1;
    for (i = 0; i < g_hbt_usb_autoreconnect_count; i++) {
        if (bt_addr_equal(addr, &g_hbt_usb_autoreconnect_list[i].addr)) {
            idx = i;
            break;
        }
    }
    if (idx >= 0) {
        hudi_hbt_usb_autoreconnect_entry_t tmp;

        bt_addr_to_string(addr, addr_str);
        tmp = g_hbt_usb_autoreconnect_list[idx];
        for (i = idx; i > 0; i--)
            g_hbt_usb_autoreconnect_list[i] = g_hbt_usb_autoreconnect_list[i - 1];
        g_hbt_usb_autoreconnect_list[0] = tmp;
        g_hbt_usb_autoreconnect_list[0].priority = 1;
        for (i = 1; i < g_hbt_usb_autoreconnect_count; i++)
            g_hbt_usb_autoreconnect_list[i].priority = i + 1;
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Auto-reconnect [UPDATE] caller=%s %s -> priority 1 (was #%d)\n", caller, addr_str, idx + 1);
    } else {
        if (g_hbt_usb_autoreconnect_count >= HUDI_HBT_USB_AUTORECONNECT_MAX)
            g_hbt_usb_autoreconnect_count--;
        for (i = g_hbt_usb_autoreconnect_count; i > 0; i--)
            g_hbt_usb_autoreconnect_list[i] = g_hbt_usb_autoreconnect_list[i - 1];
        g_hbt_usb_autoreconnect_list[0].addr = *addr;
        g_hbt_usb_autoreconnect_list[0].priority = 1;
        g_hbt_usb_autoreconnect_count++;
        for (i = 1; i < g_hbt_usb_autoreconnect_count; i++)
            g_hbt_usb_autoreconnect_list[i].priority = i + 1;
        bt_addr_to_string(addr, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [ADD] caller=%s %s -> priority 1 (list=%d)\n", caller,
            addr_str, g_hbt_usb_autoreconnect_count);
    }
    _hbt_usb_save_autoreconnect_list();

    if (_hbt_usb_single_bond_policy_enabled()) {
        while (g_hbt_usb_autoreconnect_count > 1) {
            _hbt_usb_remove_peer_from_autoreconnect_list(
                &g_hbt_usb_autoreconnect_list[g_hbt_usb_autoreconnect_count - 1].addr,
                "single_bond_cap");
        }
    }
}

static void _hbt_usb_remove_peer_from_autoreconnect_list(const bt_addr_t *addr, const char *caller)
{
    int i;
    int j;
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr || g_hbt_usb_autoreconnect_count <= 0)
        return;

    for (i = 0; i < g_hbt_usb_autoreconnect_count; i++) {
        if (!_hbt_usb_peer_addr_matches(&g_hbt_usb_autoreconnect_list[i].addr, addr))
            continue;

        bt_addr_to_string(&g_hbt_usb_autoreconnect_list[i].addr, addr_str);
        for (j = i; j < g_hbt_usb_autoreconnect_count - 1; j++)
            g_hbt_usb_autoreconnect_list[j] = g_hbt_usb_autoreconnect_list[j + 1];
        g_hbt_usb_autoreconnect_count--;
        memset(&g_hbt_usb_autoreconnect_list[g_hbt_usb_autoreconnect_count], 0,
            sizeof(g_hbt_usb_autoreconnect_list[g_hbt_usb_autoreconnect_count]));
        for (j = 0; j < g_hbt_usb_autoreconnect_count; j++)
            g_hbt_usb_autoreconnect_list[j].priority = j + 1;
        _hbt_usb_save_autoreconnect_list();
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Auto-reconnect [REMOVE] caller=%s %s (list=%d)\n",
            caller ? caller : "?", addr_str, g_hbt_usb_autoreconnect_count);
        return;
    }
}

#if HUDI_HBT_USB_AUTORECONNECT_BLE_QUIESCE
/*
 * Parallel BLE (e.g. HID on a random RPA) while bringing up Classic HFP causes auth 0x0e/0x05
 * on some controllers; tear LE down first so Classic autoreconnect owns the radio/security window.
 */
static void _hbt_usb_ble_quiesce_for_classic_autoreconnect(void)
{
    bt_ble_conn_status_t list[8];
    unsigned wait_ms;
    int ret;

    if (!_hbt_usb_transport_ble_enabled())
        return;

    (void)bt_ble_stop_advertising();
    for (wait_ms = 0; wait_ms < 2500U; wait_ms += 100U) {
        uint8_t count = (uint8_t)(sizeof(list) / sizeof(list[0]));
        unsigned j;

        ret = bt_ble_get_all_connections(list, &count);
        if (ret != BT_STATUS_SUCCESS || count == 0U)
            break;
        for (j = 0; j < count && j < (unsigned)(sizeof(list) / sizeof(list[0])); j++) {
            char as[BT_ADDR_STR_LEN];

            bt_addr_to_string(&list[j].peer_addr, as);
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: Auto-reconnect [BLE_QUIESCE] disconnect LE %s before Classic ACL\n", as);
            (void)bt_ble_disconnect(&list[j].peer_addr);
        }
        (void)usleep(100000);
    }
    g_hbt_usb_recent_gatt_connected = false;
    memset(&g_hbt_usb_recent_gatt_addr, 0, sizeof(g_hbt_usb_recent_gatt_addr));
    (void)usleep(200000);
}
#endif

static bool _hbt_usb_poll_a2dp_sink_connected(const bt_addr_t *peer, unsigned max_ms, bool *aborted_early)
{
    unsigned w = 0;
    bool acl_seen = false;

    if (aborted_early)
        *aborted_early = false;

    while (w < max_ms) {
        bt_a2dp_connection_state_t ast;
        bool connected = false;

        /* Prefer callback cache: get_connection_state can lag / miss peer-scoped CONNECTED. */
        if (peer && s_hbt_usb_a2dp_connected_valid &&
            bt_addr_equal(peer, &s_hbt_usb_a2dp_connected_peer))
            return true;
        if (bt_a2dp_get_connection_state(&ast) == BT_STATUS_SUCCESS &&
            ast == BT_A2DP_CONNECTION_STATE_CONNECTED)
            return true;
        if (peer) {
            if (_hudi_hbt_usb_has_pairing_failed(peer)) {
                if (aborted_early)
                    *aborted_early = true;
                return false;
            }
            if (bt_device_is_connected(peer, &connected) == BT_STATUS_SUCCESS) {
                if (connected) {
                    acl_seen = true;
                } else if (acl_seen) {
                    if (aborted_early)
                        *aborted_early = true;
                    return false;
                }
            }
        }
        (void)usleep(150000);
        w += 150;
    }
    return false;
}

/*
 * Profile-first autoreconnect: bring A2DP sink up and wait CONNECTED before HFP/AVRCP so ACL+AVDTP
 * security can finish (avoids bta_dm_authentication_complete_cback result 0x05 on some phones).
 * Returns true if A2DP reported CONNECTED within AUTORECONNECT_ACL_WAIT_MS.
 */
static bool _hbt_usb_start_classic_profiles_autoreconnect_staged(const bt_addr_t *addr, const char *addr_str)
{
    int a2dp_ret;
    int hfp_ret;
    int avrcp_ret;
    bool a2dp_ok;
    bool a2dp_aborted_early = false;

    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: skip staged Classic profiles in %s mode\n",
            _hbt_usb_transport_mode_name());
        return false;
    }

    _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_CONNECT);
    a2dp_ret = bt_a2dp_connect(addr);
    if (a2dp_ret == BT_STATUS_SUCCESS)
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect STAGED step1 A2DP -> %s\n", addr_str);
    else
        hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect STAGED A2DP connect fail %d %s\n", a2dp_ret,
            bt_get_error_string((bt_status_t)a2dp_ret));

    _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_WAIT);
    a2dp_ok = _hbt_usb_poll_a2dp_sink_connected(addr, (unsigned)HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS,
        &a2dp_aborted_early);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect STAGED A2DP wait %s -> connected=%d\n", addr_str,
        a2dp_ok ? 1 : 0);
    if (!a2dp_ok) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: autoreconnect STAGED stop after A2DP failure %s (%s)\n", addr_str,
            a2dp_aborted_early ? "early_abort" : "timeout");
        return false;
    }

#if HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US > 0
    (void)usleep((unsigned)HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US);
#endif
    _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_HFP_CONNECT);
    hfp_ret = bt_hfp_client_connect(addr);
    if (hfp_ret == BT_STATUS_SUCCESS)
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect STAGED step2 HFP -> %s\n", addr_str);
    else
        hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect STAGED HFP connect fail %d %s\n", hfp_ret,
            bt_get_error_string((bt_status_t)hfp_ret));

#if HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US > 0
    (void)usleep((unsigned)HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US);
#endif
    _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_AVRCP_CONNECT);
    avrcp_ret = bt_avrcp_connect(addr);
    if (avrcp_ret == BT_STATUS_SUCCESS)
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect STAGED step3 AVRCP -> %s\n", addr_str);
    else
        hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect STAGED AVRCP connect fail %d %s\n", avrcp_ret,
            bt_get_error_string((bt_status_t)avrcp_ret));

    return a2dp_ok;
}

/*
 * Skip local A2DP open when peer already opening/up (main.c hudihid_coex_should_skip_local_a2dp_open).
 * Applied for classic-only delayed fallback as well to avoid racing phone-driven AvOpen.
 */
static bool _hbt_usb_should_skip_local_a2dp_open(const bt_addr_t *addr)
{
    if (!addr)
        return false;
    if (s_hbt_usb_a2dp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_a2dp_connected_peer))
        return true;
    if (s_hbt_usb_a2dp_connecting_valid && bt_addr_equal(addr, &s_hbt_usb_a2dp_connecting_peer))
        return true;
    return false;
}

typedef struct {
    bt_addr_t addr;
    int delay_ms;
} hbt_usb_delayed_classic_profile_connect_t;

static void *_hbt_usb_delayed_start_classic_profiles_thread(void *arg)
{
    hbt_usb_delayed_classic_profile_connect_t *ctx = (hbt_usb_delayed_classic_profile_connect_t *)arg;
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

    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Delayed Classic profile connect for %s in %dms\n", addr_str, delay_ms);
    (void)usleep((useconds_t)delay_ms * 1000U);

    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Delayed Classic profile connect skipped: classic disabled\n");
        return NULL;
    }

    if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Delayed Classic profile connect skipped: ACL no longer connected for %s\n",
            addr_str);
        return NULL;
    }

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: Delayed Classic profile connect: starting HFP/A2DP/AVRCP for %s\n", addr_str);
    _hbt_usb_start_classic_profiles(&addr, addr_str, false);
    return NULL;
}

/* main.c schedule_start_classic_profiles_delayed ?? classic-only / non-coexist bonded incoming fallback */
static void _hbt_usb_schedule_start_classic_profiles_delayed(const bt_addr_t *addr, int delay_ms)
{
    pthread_t tid;
    pthread_attr_t attr;
    hbt_usb_delayed_classic_profile_connect_t *ctx;
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr || !_hbt_usb_transport_classic_enabled())
        return;

    bt_addr_to_string(addr, addr_str);
    ctx = (hbt_usb_delayed_classic_profile_connect_t *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: Delayed Classic profile connect: alloc failed\n");
        return;
    }
    ctx->addr = *addr;
    ctx->delay_ms = delay_ms;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_delayed_start_classic_profiles_thread, ctx) != 0) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: Delayed Classic profile connect: thread create failed\n");
        free(ctx);
    } else {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Scheduled Delayed Classic profile connect for %s in %dms\n", addr_str, delay_ms);
    }
    pthread_attr_destroy(&attr);
}

typedef struct {
    bt_addr_t addr;
    int media_delay_ms;
    int hfp_delay_ms;
} hbt_usb_hudihid_classic_profile_connect_t;

/* main.c hudihid_start_classic_profiles_thread */
static void *_hbt_usb_hudihid_start_classic_profiles_thread(void *arg)
{
    hbt_usb_hudihid_classic_profile_connect_t *ctx = (hbt_usb_hudihid_classic_profile_connect_t *)arg;
    bt_addr_t addr;
    int media_delay_ms;
    int hfp_delay_ms;
    char addr_str[BT_ADDR_STR_LEN];
    bool connected = false;
    int stable_wait_ms = HUDI_HBT_USB_IOS_CLASSIC_ACL_STABLE_DELAY_MS;
    const int stable_poll_ms = 500;

    if (!ctx)
        return NULL;

    addr = ctx->addr;
    media_delay_ms = ctx->media_delay_ms;
    hfp_delay_ms = ctx->hfp_delay_ms;
    free(ctx);

    {
        bt_addr_t bonded;

        if (_hbt_usb_lookup_classic_bond_list_addr(&addr, &bonded))
            addr = bonded;
    }

    bt_addr_to_string(&addr, addr_str);
    if (media_delay_ms < 0)
        media_delay_ms = 0;
    if (hfp_delay_ms < media_delay_ms)
        hfp_delay_ms = media_delay_ms;

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: hudihid Classic profile connect for %s: media in %dms, HFP in %dms\n",
        addr_str, media_delay_ms, hfp_delay_ms);

    if (!_hbt_usb_transport_classic_enabled())
        return NULL;

    (void)usleep((useconds_t)media_delay_ms * 1000U);

    if (_hbt_usb_should_hold_classic_fallback(&addr)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid Classic media connect skipped: still holding fallback for %s\n",
            addr_str);
        return NULL;
    }
    if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid Classic media connect skipped: ACL no longer connected for %s\n",
            addr_str);
        return NULL;
    }

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: hudihid Classic media connect %s: ACL up, waiting %dms for settle\n",
        addr_str, stable_wait_ms);
    while (stable_wait_ms > 0) {
        (void)usleep((useconds_t)stable_poll_ms * 1000U);
        stable_wait_ms -= stable_poll_ms;
        if (_hbt_usb_should_hold_classic_fallback(&addr)) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: hudihid Classic media connect skipped during settle for %s\n", addr_str);
            return NULL;
        }
        connected = false;
        if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: hudihid Classic media connect skipped: ACL dropped for %s\n", addr_str);
            return NULL;
        }
    }

    if (_hbt_usb_should_skip_local_a2dp_open(&addr)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid Classic media connect skipped: A2DP already up/opening for %s "
            "(a2dp_conn=%d a2dp_connecting=%d avrcp=%d)\n",
            addr_str,
            (s_hbt_usb_a2dp_connected_valid && bt_addr_equal(&addr, &s_hbt_usb_a2dp_connected_peer)) ? 1 : 0,
            (s_hbt_usb_a2dp_connecting_valid && bt_addr_equal(&addr, &s_hbt_usb_a2dp_connecting_peer)) ? 1 : 0,
            (s_hbt_usb_avrcp_connected_valid && bt_addr_equal(&addr, &s_hbt_usb_avrcp_connected_peer)) ? 1 : 0);
    } else {
        int a2dp_ret = bt_a2dp_connect(&addr);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: hudihid A2DP connect %s: %s\n", addr_str,
            a2dp_ret == BT_STATUS_SUCCESS ? "initiated" : bt_get_error_string((bt_status_t)a2dp_ret));
        if (!(s_hbt_usb_avrcp_connected_valid && bt_addr_equal(&addr, &s_hbt_usb_avrcp_connected_peer))) {
            int avrcp_ret = bt_avrcp_connect(&addr);
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: hudihid AVRCP connect %s: %s\n", addr_str,
                avrcp_ret == BT_STATUS_SUCCESS ? "initiated" :
                    bt_get_error_string((bt_status_t)avrcp_ret));
        } else {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: hudihid AVRCP connect skipped: already connected for %s\n", addr_str);
        }
    }

    if (hfp_delay_ms > media_delay_ms)
        (void)usleep((useconds_t)(hfp_delay_ms - media_delay_ms) * 1000U);

    if (_hbt_usb_should_hold_classic_fallback(&addr)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid HFP connect skipped: still holding fallback for %s\n", addr_str);
        return NULL;
    }
    connected = false;
    if (bt_device_is_connected(&addr, &connected) != BT_STATUS_SUCCESS || !connected) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid HFP connect skipped: ACL no longer connected for %s\n", addr_str);
        return NULL;
    }
    if (_hbt_usb_classic_hfp_already_up(&addr)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid HFP connect skipped: already connected for %s\n", addr_str);
        return NULL;
    }
    /* If phone already drives media (AVRCP), do not block HFP on raced local A2DP. */
    if (!(s_hbt_usb_avrcp_connected_valid && bt_addr_equal(&addr, &s_hbt_usb_avrcp_connected_peer)) &&
        (!s_hbt_usb_a2dp_connected_valid || !bt_addr_equal(&addr, &s_hbt_usb_a2dp_connected_peer))) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: hudihid HFP connect skipped: A2DP not stable for %s\n", addr_str);
        return NULL;
    }

    {
        int hfp_ret = bt_hfp_client_connect(&addr);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: hudihid HFP connect %s: %s\n", addr_str,
            hfp_ret == BT_STATUS_SUCCESS ? "initiated" : bt_get_error_string((bt_status_t)hfp_ret));
    }
    return NULL;
}

/* main.c schedule_hudihid_classic_profiles_delayed */
static void _hbt_usb_schedule_hudihid_classic_profiles_delayed(const bt_addr_t *addr, int media_delay_ms,
    int hfp_delay_ms)
{
    pthread_t tid;
    pthread_attr_t attr;
    hbt_usb_hudihid_classic_profile_connect_t *ctx;
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr || !_hbt_usb_transport_classic_enabled())
        return;

    bt_addr_to_string(addr, addr_str);
    ctx = (hbt_usb_hudihid_classic_profile_connect_t *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: hudihid Classic profile connect: alloc failed\n");
        return;
    }
    ctx->addr = *addr;
    ctx->media_delay_ms = media_delay_ms;
    ctx->hfp_delay_ms = hfp_delay_ms;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_hudihid_start_classic_profiles_thread, ctx) != 0) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: hudihid Classic profile connect: thread create failed\n");
        free(ctx);
    } else {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Scheduled hudihid Classic fallback for %s media=%dms hfp=%dms\n",
            addr_str, media_delay_ms, hfp_delay_ms);
    }
    pthread_attr_destroy(&attr);
}

static void _hbt_usb_arm_coexist_classic_fallback(const bt_addr_t *addr, const char *tag)
{
    int media_delay_ms = HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_MEDIA_DELAY_MS;
    int hfp_delay_ms = HUDI_HBT_USB_IOS_CLASSIC_FALLBACK_HFP_DELAY_MS;
    bool bonded_ble_reconnect;
    bt_addr_t bonded_classic;
    bt_addr_t peer;
    char addr_str[BT_ADDR_STR_LEN];

    if (!addr || !g_hbt_usb_classic_profile_fallback)
        return;

    peer = *addr;
    if (_hbt_usb_lookup_classic_bond_list_addr(addr, &bonded_classic))
        peer = bonded_classic;

    bt_addr_to_string(&peer, addr_str);
    if (_hbt_usb_classic_media_already_up(&peer) && _hbt_usb_classic_hfp_already_up(&peer)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: coexist Classic fallback skip (%s) peer=%s (A2DP+HFP already up)\n",
            tag ? tag : "unspecified", addr_str);
        g_hbt_usb_classic_profile_connect_deferred = false;
        g_hbt_usb_classic_profile_connect_deferred_by_hid = false;
        g_hbt_usb_hid_classic_resume_pending = false;
        return;
    }

    memset(&bonded_classic, 0, sizeof(bonded_classic));
    bonded_ble_reconnect = _hbt_usb_is_bonded_ble_reconnect_context(&bonded_classic);
    if (bonded_ble_reconnect && _hbt_usb_bt_addr_is_nonzero(&bonded_classic))
        peer = bonded_classic;
    _hbt_usb_get_classic_fallback_delays(bonded_ble_reconnect, &media_delay_ms, &hfp_delay_ms);

    /* Clear hold flags before schedule so the worker does not self-abort (main.c). */
    g_hbt_usb_classic_profile_connect_deferred = false;
    g_hbt_usb_classic_profile_connect_deferred_by_hid = false;
    g_hbt_usb_hid_classic_resume_pending = false;
    g_hbt_usb_incoming_connection = false;
    g_hbt_usb_pending_profile_connect = false;

    bt_addr_to_string(&peer, addr_str);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: coexist Classic fallback arm (%s) peer=%s bonded_ble=%d media=%dms hfp=%dms "
        "acl_stable=%dms\n",
        tag ? tag : "unspecified", addr_str, bonded_ble_reconnect ? 1 : 0, media_delay_ms, hfp_delay_ms,
        HUDI_HBT_USB_IOS_CLASSIC_ACL_STABLE_DELAY_MS);
    _hbt_usb_schedule_hudihid_classic_profiles_delayed(&peer, media_delay_ms, hfp_delay_ms);
}

/* main.c HudihidResumeClassicProfilesDelayed (simplified for hudi product path) */
static void _hbt_usb_resume_classic_profiles_delayed(int delay_ms)
{
    bt_addr_t classic_addr;
    bool have_classic = false;
    bool bonded_ble_reconnect;
    bt_addr_t bonded_classic_addr;
    bool hold_for_ble_hid = false;

    (void)delay_ms;
    if (!g_hbt_usb_classic_profile_connect_deferred_by_hid) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: coexist resume skipped (not deferred_by_hid)\n");
        return;
    }

    memset(&bonded_classic_addr, 0, sizeof(bonded_classic_addr));
    bonded_ble_reconnect = _hbt_usb_is_bonded_ble_reconnect_context(&bonded_classic_addr);

    if (_hbt_usb_hudihid_ios_coexist_enabled() && g_hbt_usb_hid_ble_gatt_active &&
        !g_hbt_usb_hid_activity_seen && !bonded_ble_reconnect)
        hold_for_ble_hid = true;

    if (hold_for_ble_hid) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: keep Classic fallback deferred while BLE connected without HID activity\n");
        return;
    }

    g_hbt_usb_classic_profile_connect_deferred_by_hid = false;
    g_hbt_usb_classic_profile_connect_deferred = false;
    g_hbt_usb_hid_classic_resume_pending = false;

    if (!g_hbt_usb_classic_profile_fallback) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Classic fallback disabled on resume\n");
        return;
    }

    if (bonded_ble_reconnect && _hbt_usb_bt_addr_is_nonzero(&bonded_classic_addr)) {
        classic_addr = bonded_classic_addr;
        have_classic = true;
    } else if (g_hbt_usb_hid_classic_acl_valid) {
        classic_addr = g_hbt_usb_hid_classic_acl_addr;
        have_classic = true;
    } else if (g_hbt_usb_hid_peer_valid &&
        _hbt_usb_try_resolve_canonical_classic_addr(&g_hbt_usb_hid_peer_addr, &classic_addr)) {
        have_classic = true;
    } else if (_hbt_usb_hid_find_connected_peer(&classic_addr) &&
        _hbt_usb_try_resolve_canonical_classic_addr(&classic_addr, &classic_addr)) {
        have_classic = true;
    }

    if (have_classic) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: coexist resume Classic fallback first_pair=%d bonded_reconnect=%d\n",
            g_hbt_usb_ble_first_pair_session ? 1 : 0, bonded_ble_reconnect ? 1 : 0);
        _hbt_usb_arm_coexist_classic_fallback(&classic_addr, "resume_after_ble_settle");
    } else {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Classic fallback armed on resume, waiting for Classic peer address\n");
    }
}

static void *_hbt_usb_classic_scan_restore_fallback_thread(void *arg)
{
    int delay_ms = (int)(intptr_t)arg;

    if (delay_ms < 0)
        delay_ms = 0;
    (void)usleep((useconds_t)delay_ms * 1000U);

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: coexist settle timeout wakeup delay=%d deferred_by_hid=%d resume_pending=%d "
        "ble_gatt=%d activity=%d\n",
        delay_ms, g_hbt_usb_classic_profile_connect_deferred_by_hid ? 1 : 0,
        g_hbt_usb_hid_classic_resume_pending ? 1 : 0, g_hbt_usb_hid_ble_gatt_active ? 1 : 0,
        g_hbt_usb_hid_activity_seen ? 1 : 0);

    if (g_hbt_usb_classic_profile_connect_deferred_by_hid && g_hbt_usb_hid_classic_resume_pending)
        _hbt_usb_resume_classic_profiles_delayed(0);
    return NULL;
}

/* main.c HudihidScheduleClassicScanRestoreFallback */
static void _hbt_usb_schedule_classic_scan_restore_fallback(int delay_ms)
{
    pthread_t tid;
    pthread_attr_t attr;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, _hbt_usb_classic_scan_restore_fallback_thread,
            (void *)(intptr_t)delay_ms) != 0) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: Classic settle fallback thread create failed\n");
    }
    pthread_attr_destroy(&attr);
}

/*
 * Classic profiles toward bonded peer (not bt_device_connect).
 * a2dp_lead: true = A2DP then HFP then AVRCP (better for BR+LE / sink autoreconnect); false = main.c HFP first.
 */
static void _hbt_usb_start_classic_profiles(const bt_addr_t *addr, const char *addr_str, bool a2dp_lead)
{
    int hfp_ret;
    int a2dp_ret;
    int avrcp_ret;
    bool skip_a2dp;
    bool skip_hfp;
    bool skip_avrcp;

    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: skip Classic profile connect in %s mode\n",
            _hbt_usb_transport_mode_name());
        return;
    }

    skip_a2dp = _hbt_usb_should_skip_local_a2dp_open(addr);
    skip_hfp = (s_hbt_usb_hfp_connected_valid && addr &&
                bt_addr_equal(addr, &s_hbt_usb_hfp_connected_peer));
    skip_avrcp = (s_hbt_usb_avrcp_connected_valid && addr &&
                  bt_addr_equal(addr, &s_hbt_usb_avrcp_connected_peer));

    if (a2dp_lead) {
        if (skip_a2dp) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: autoreconnect A2DP connect (lead) skipped %s (already connecting/connected)\n",
                addr_str);
        } else {
            _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_CONNECT);
            a2dp_ret = bt_a2dp_connect(addr);
            if (a2dp_ret == BT_STATUS_SUCCESS)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect A2DP connect (lead) -> %s\n", addr_str);
            else
                hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect A2DP connect fail %d %s\n", a2dp_ret,
                    bt_get_error_string((bt_status_t)a2dp_ret));
        }

#if HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US > 0
        /* Dual/main.c: no inter-profile stagger. */
        if (!_hbt_usb_ble_adv_dual_mode())
            (void)usleep((unsigned)HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US);
#endif
        if (skip_hfp) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect HFP connect skipped %s (already connected)\n",
                addr_str);
        } else {
            _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_HFP_CONNECT);
            hfp_ret = bt_hfp_client_connect(addr);
            if (hfp_ret == BT_STATUS_SUCCESS)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect HFP connect -> %s\n", addr_str);
            else
                hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect HFP connect fail %d %s\n", hfp_ret,
                    bt_get_error_string((bt_status_t)hfp_ret));
        }
    } else {
        if (skip_hfp) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect HFP connect skipped %s (already connected)\n",
                addr_str);
        } else {
            _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_HFP_CONNECT);
            hfp_ret = bt_hfp_client_connect(addr);
            if (hfp_ret == BT_STATUS_SUCCESS)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect HFP connect -> %s\n", addr_str);
            else
                hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect HFP connect fail %d %s\n", hfp_ret,
                    bt_get_error_string((bt_status_t)hfp_ret));
        }

#if HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US > 0
        if (!_hbt_usb_ble_adv_dual_mode())
            (void)usleep((unsigned)HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US);
#endif
        if (skip_a2dp) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: autoreconnect A2DP connect skipped %s (already connecting/connected)\n",
                addr_str);
        } else {
            _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_A2DP_CONNECT);
            a2dp_ret = bt_a2dp_connect(addr);
            if (a2dp_ret == BT_STATUS_SUCCESS)
                hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect A2DP connect -> %s\n", addr_str);
            else
                hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect A2DP connect fail %d %s\n", a2dp_ret,
                    bt_get_error_string((bt_status_t)a2dp_ret));
        }
    }

#if HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US > 0
    if (!_hbt_usb_ble_adv_dual_mode())
        (void)usleep((unsigned)HUDI_HBT_USB_CLASSIC_PROFILE_STAGGER_US);
#endif
    if (skip_avrcp || skip_a2dp) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: autoreconnect AVRCP connect skipped %s (avrcp_up=%d a2dp_skip=%d)\n",
            addr_str, skip_avrcp ? 1 : 0, skip_a2dp ? 1 : 0);
    } else {
        _hbt_usb_autoreconnect_stage_set(addr, HBT_USB_AR_STAGE_PROFILE_FIRST_AVRCP_CONNECT);
        avrcp_ret = bt_avrcp_connect(addr);
        if (avrcp_ret == BT_STATUS_SUCCESS)
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: autoreconnect AVRCP connect -> %s\n", addr_str);
        else
            hudi_log(HUDI_LL_WARNING, "hbt_usb: autoreconnect AVRCP connect fail %d %s\n", avrcp_ret,
                bt_get_error_string((bt_status_t)avrcp_ret));
    }
}

static void _hbt_usb_try_connect_priority_list(void)
{
    int i;
    bool connected;

    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect skipped in %s mode\n",
            _hbt_usb_transport_mode_name());
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
        g_hbt_usb_autoreconnect_cycle_active = false;
        if (g_hbt_usb_hid_rf_defer_paired_reconnect && g_hbt_usb_hid_rf_defer_pending)
            _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
#endif
        return;
    }

    g_hbt_usb_ar_classic_profiles_started = false;
    _hbt_usb_autoreconnect_stage_clear();

#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    g_hbt_usb_autoreconnect_cycle_active = true;
#endif

    _hbt_usb_load_autoreconnect_list();
    (void)_hudi_bluetooth_hbt_usb_profiles_init();
    _hbt_usb_prune_autoreconnect_list_to_classic_bonded();
    _hbt_usb_seed_autoreconnect_from_bonded_if_empty("ar_start");
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [START] enabled=%d list_count=%d timeout=%dms\n",
        g_hbt_usb_autoreconnect_enabled ? 1 : 0, g_hbt_usb_autoreconnect_count, HUDI_HBT_USB_AUTORECONNECT_TRY_MS);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: Auto-reconnect [POLICY] eff_acl_first=%d cold_boot=%d device_connect_first=%d "
        "acl_sdp_probe=%d (%s)\n",
        HUDI_HBT_USB_AR_COMPILE_ACL_FIRST_PATH,
        HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST ? 1 : 0,
        HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST ? 1 : 0,
#if (HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST || HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST)
        HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_PROBE ? 1 : 0,
#else
        0,
#endif
        HUDI_HBT_USB_AR_COMPILE_ACL_FIRST_PATH ? "ACL-first path" : "profile-first path");
    if (g_hbt_usb_autoreconnect_count == 0) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [ABORT] no devices in priority list\n");
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
        g_hbt_usb_autoreconnect_cycle_active = false;
        if (g_hbt_usb_hid_rf_defer_paired_reconnect && g_hbt_usb_hid_rf_defer_pending) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: BLE HID defer gate opens (no paired reconnect target)\n");
            _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
        }
#endif
        return;
    }
    for (i = 0; i < g_hbt_usb_autoreconnect_count; i++) {
        bt_addr_t *addr;
        char addr_str[BT_ADDR_STR_LEN];
        bt_addr_t classic_peer;
        char classic_peer_str[BT_ADDR_STR_LEN];
        int st;
        bool profiles_kicked_early = false;
        bool staged_a2dp_ok = false;
        unsigned settle_us;

        addr = &g_hbt_usb_autoreconnect_list[i].addr;
        classic_peer = *addr;
        bt_addr_to_string(&classic_peer, addr_str);
        bt_addr_to_string(&classic_peer, classic_peer_str);
        if (!_hudi_hbt_usb_is_classic_bonded_device(&classic_peer)) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [SKIP] #%d %s (not bonded)\n", i + 1, addr_str);
            continue;
        }
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [TRY] #%d/%d %s (prio=%d)\n", i + 1,
            g_hbt_usb_autoreconnect_count, addr_str, g_hbt_usb_autoreconnect_list[i].priority);
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
        g_hbt_usb_autoreconnect_try_addr = classic_peer;
#endif
        g_hbt_usb_ar_classic_profiles_addr = classic_peer;
        _hbt_usb_autoreconnect_stage_clear();
        /* Set outgoing only when we page; if phone brings ACL first, keep false (incoming path). */
        g_hbt_usb_outgoing_connection = false;
        memset(&g_hbt_usb_outgoing_addr, 0, sizeof(g_hbt_usb_outgoing_addr));

        /*
         * Dual/coexist (hbt_tests classic_keep+dual_flags+classic_fallback): main.c has no
         * BLE quiesce before Classic AR ?? keep HID ADV up. Non-dual may still quiesce.
         */
#if HUDI_HBT_USB_AUTORECONNECT_BLE_QUIESCE
        if (!_hbt_usb_ble_adv_dual_mode())
        _hbt_usb_ble_quiesce_for_classic_autoreconnect();
#endif
#if HUDI_HBT_USB_AUTORECONNECT_POST_BLE_QUIESCE_US > 0
        if (!_hbt_usb_ble_adv_dual_mode())
        (void)usleep((unsigned)HUDI_HBT_USB_AUTORECONNECT_POST_BLE_QUIESCE_US);
#endif

        connected = false;
        st = bt_device_is_connected(&classic_peer, &connected);
#if HUDI_HBT_USB_AUTORECONNECT_INCOMING_ACL_FIRST_MS > 0
        if (st != BT_STATUS_SUCCESS || !connected) {
            unsigned incoming_ms = 0;

            while (incoming_ms < (unsigned)HUDI_HBT_USB_AUTORECONNECT_INCOMING_ACL_FIRST_MS) {
                (void)usleep(150000);
                incoming_ms += 150;
                connected = false;
                st = bt_device_is_connected(&classic_peer, &connected);
                if (st == BT_STATUS_SUCCESS && connected) {
                    hudi_log(HUDI_LL_NOTICE,
                        "hbt_usb: Auto-reconnect [ACL_INCOMING_FIRST] Classic ACL without local page %s (%ums)\n",
                        classic_peer_str, incoming_ms);
                    break;
                }
            }
        }
#endif

#if (HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST || HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST)
        if (st != BT_STATUS_SUCCESS || !connected) {
            unsigned waited_ms = 0;
            bool acl_up = false;

            g_hbt_usb_autoreconnect_acl_first_wait_phase = true;
#if HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_PROBE
            connected = false;
            st = bt_device_is_connected(&classic_peer, &connected);
            if (st == BT_STATUS_SUCCESS && connected) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect [ACL_SDP_SKIP] %s already connected before SDP probe; skip "
                    "bt_classic_sdp_query_service (avoid overlap with phone/stack SDP)\n",
                    classic_peer_str);
                acl_up = true;
            } else {
                int sdp_ret;
                bt_sdp_query_result_t sdp_res;

                memset(&sdp_res, 0, sizeof(sdp_res));
                sdp_ret = bt_classic_sdp_query_service(&classic_peer,
                    (uint16_t)HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_UUID16, &sdp_res);
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect [ACL_SDP_PROBE] bt_classic_sdp_query_service uuid=0x%04x %s ret=%d "
                    "found=%d (%s)\n",
                    (unsigned)HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_UUID16, classic_peer_str, sdp_ret,
                    sdp_res.found ? 1 : 0, bt_get_error_string((bt_status_t)sdp_ret));
            }
#else
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: Auto-reconnect [ACL_NO_SDP_PROBE] poll only %dms %s\n",
                HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS, classic_peer_str);
#endif
            while (!acl_up && waited_ms < HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS) {
                (void)usleep(150000);
                waited_ms += 150;
                connected = false;
                st = bt_device_is_connected(&classic_peer, &connected);
                if (st == BT_STATUS_SUCCESS && connected) {
                    acl_up = true;
                    break;
                }
            }
            if (!acl_up) {
                const char *acl_phase = HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_SDP_PROBE ? "SDP_probe+poll" : "poll";

                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect [ACL_TIMEOUT] #%d %s (no ACL in %d ms; phase=%s)\n", i + 1,
                    classic_peer_str, HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS, acl_phase);
                g_hbt_usb_autoreconnect_acl_first_wait_phase = false;
                g_hbt_usb_outgoing_connection = false;
                memset(&g_hbt_usb_outgoing_addr, 0, sizeof(g_hbt_usb_outgoing_addr));
                g_hbt_usb_ar_classic_profiles_started = false;
                continue;
            }
        }
#else
        /* main.c: profile-first reconnect (no bt_device_connect unless optional fallback). */
        if (st != BT_STATUS_SUCCESS || !connected) {
            unsigned waited_pf_ms = 0;
            bool acl_pf = false;

            g_hbt_usb_outgoing_connection = true;
            g_hbt_usb_outgoing_addr = classic_peer;
            g_hbt_usb_autoreconnect_acl_first_wait_phase = false;
            g_hbt_usb_ar_classic_profiles_started = true;
            /*
             * Dual: match main.c start_classic_profiles ?? fire HFP/A2DP/AVRCP back-to-back
             * (no STAGED wait). Non-dual keeps STAGED / A2DP-lead product paths.
             */
            if (_hbt_usb_ble_adv_dual_mode()) {
                staged_a2dp_ok = true;
                _hbt_usb_start_classic_profiles(&classic_peer, classic_peer_str, false);
                profiles_kicked_early = true;
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect [PROFILE_FIRST] HFP>A2DP>AVRCP dual/main.c parity "
                    "(no bt_device_connect), poll ACL %dms %s\n",
                    HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS, addr_str);
            } else {
#if HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_STAGED
                staged_a2dp_ok =
                    _hbt_usb_start_classic_profiles_autoreconnect_staged(&classic_peer, classic_peer_str);
#elif HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_A2DP_LEAD
            _hbt_usb_start_classic_profiles(&classic_peer, classic_peer_str, true);
#else
            _hbt_usb_start_classic_profiles(&classic_peer, classic_peer_str, false);
#endif
            profiles_kicked_early = true;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: Auto-reconnect [PROFILE_FIRST] %s (no bt_device_connect), poll ACL %dms %s\n",
#if HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_STAGED
                "STAGED_A2DP_wait_HFP_AV",
#elif HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_A2DP_LEAD
                "A2DP>HFP>AVRCP",
#else
                "HFP>A2DP>AVRCP",
#endif
                    HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS, addr_str);
            }
            while (waited_pf_ms < HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS) {
                (void)usleep(150000);
                waited_pf_ms += 150;
                connected = false;
                st = bt_device_is_connected(&classic_peer, &connected);
                if (st == BT_STATUS_SUCCESS && connected) {
                    acl_pf = true;
                    break;
                }
            }
#if HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_POST_ACL_MINI_US > 0
            if (acl_pf)
                (void)usleep((unsigned)HUDI_HBT_USB_AUTORECONNECT_PROFILE_FIRST_POST_ACL_MINI_US);
#endif
            if (!acl_pf) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect [PROFILE_FIRST_ACL_TIMEOUT] #%d %s (no ACL in %d ms)\n", i + 1,
                    addr_str, HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS);
                g_hbt_usb_ar_classic_profiles_started = false;
                profiles_kicked_early = false;
                g_hbt_usb_outgoing_connection = false;
                memset(&g_hbt_usb_outgoing_addr, 0, sizeof(g_hbt_usb_outgoing_addr));
                continue;
            }
        }
#endif

        settle_us = (unsigned)HUDI_HBT_USB_AUTORECONNECT_AFTER_ACL_SETTLE_US;
#if (HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST || HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST)
        settle_us = (unsigned)HUDI_HBT_USB_AUTORECONNECT_ACL_FIRST_AFTER_ACL_SETTLE_US;
#elif !(HUDI_HBT_USB_AUTORECONNECT_COLD_BOOT_ACL_FIRST || HUDI_HBT_USB_AUTORECONNECT_BT_DEVICE_CONNECT_FIRST)
        if (profiles_kicked_early && staged_a2dp_ok)
            settle_us = (unsigned)HUDI_HBT_USB_AUTORECONNECT_AFTER_ACL_SETTLE_STAGED_US;
#endif
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: Auto-reconnect [ACL_SETTLE] wait %u us (%s) %s\n", settle_us,
            (profiles_kicked_early && staged_a2dp_ok) ? "staged_short" : "full", classic_peer_str);
        _hbt_usb_autoreconnect_stage_set(&classic_peer, HBT_USB_AR_STAGE_ACL_SETTLE);
        (void)usleep(settle_us);
        g_hbt_usb_autoreconnect_acl_first_wait_phase = false;

        connected = false;
        st = bt_device_is_connected(&classic_peer, &connected);
        if (st != BT_STATUS_SUCCESS || !connected) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: Auto-reconnect [ACL_LOST] Classic ACL not up after settle for %s, skip profiles\n",
                classic_peer_str);
            g_hbt_usb_outgoing_connection = false;
            memset(&g_hbt_usb_outgoing_addr, 0, sizeof(g_hbt_usb_outgoing_addr));
            g_hbt_usb_ar_classic_profiles_started = false;
            continue;
        }

        if (!profiles_kicked_early) {
            g_hbt_usb_ar_classic_profiles_started = true;
            _hbt_usb_start_classic_profiles(&classic_peer, classic_peer_str, false);
        } else {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: Auto-reconnect [PROFILE_FIRST] skip duplicate HFP/A2DP/AVRCP after settle %s\n",
                classic_peer_str);
        }
        {
            bool require_profiles = false;
            bool a2dp_ok = false;
            bool hfp_ok = false;
            unsigned ready_wait_ms = (unsigned)HUDI_HBT_USB_AUTORECONNECT_TRY_MS;

#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
            require_profiles = g_hbt_usb_hid_rf_defer_paired_reconnect;
            if (require_profiles && ready_wait_ms < (unsigned)HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS)
                ready_wait_ms = (unsigned)HUDI_HBT_USB_AUTORECONNECT_ACL_WAIT_MS;
#endif
            connected = false;
            _hbt_usb_autoreconnect_stage_set(&classic_peer, HBT_USB_AR_STAGE_READY_WAIT);
            if (_hbt_usb_autoreconnect_wait_ready(&classic_peer, ready_wait_ms, require_profiles,
                    &connected, &a2dp_ok, &hfp_ok)) {
            hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [OK] connected to #%d %s\n", i + 1, classic_peer_str);
            g_hbt_usb_ar_classic_profiles_started = false;
            _hbt_usb_autoreconnect_stage_clear();
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
            g_hbt_usb_autoreconnect_cycle_active = false;
            _hbt_usb_ble_hid_autoreconnect_finish_gate_if_idle();
#endif
            return;
            }
            if (require_profiles && connected) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect [WAIT_NOT_READY] %s connected but profiles not ready "
                    "(A2DP=%d HFP=%d)\n",
                    classic_peer_str, a2dp_ok ? 1 : 0, hfp_ok ? 1 : 0);
            }
        }
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [TIMEOUT] #%d %s, try next\n", i + 1, classic_peer_str);
        g_hbt_usb_ar_classic_profiles_started = false;
        _hbt_usb_autoreconnect_stage_clear();
    }
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    g_hbt_usb_autoreconnect_cycle_active = false;
    if (g_hbt_usb_hid_rf_defer_paired_reconnect && g_hbt_usb_hid_rf_defer_pending) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: BLE HID defer gate opens after auto-reconnect DONE\n");
        _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
    }
#endif
    g_hbt_usb_ar_classic_profiles_started = false;
    _hbt_usb_autoreconnect_stage_clear();
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [DONE] all %d devices failed\n", g_hbt_usb_autoreconnect_count);
}

static void *_hbt_usb_autoreconnect_thread_entry(void *arg)
{
    (void)arg;
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    g_hbt_usb_autoreconnect_cycle_active = true;
#endif
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: Auto-reconnect [TRIGGER] BT ON, wait %d ms before first Classic try "
        "(HSVC/rf_apply/profiles settle)\n",
        HUDI_HBT_USB_AUTORECONNECT_START_DELAY_MS);
    (void)usleep((unsigned)(HUDI_HBT_USB_AUTORECONNECT_START_DELAY_MS * 1000U));
    _hbt_usb_try_connect_priority_list();
    return NULL;
}
#endif

static void _hudi_bluetooth_on_adapter_state_changed(bt_state_t state)
{
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;
    const char *state_str = (state == BT_STATE_ON) ? "BT_STATE_ON" :
        (state == BT_STATE_OFF) ? "BT_STATE_OFF" : "OTHER";

    hudi_log(HUDI_LL_NOTICE, "hbt_usb: on_adapter_state_changed entry state=%d (%s)\n", (int)state, state_str);

    if (!inst || !inst->module) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: on_adapter_state_changed exit early (inst=%p module=%p)\n",
            (void *)inst, inst ? (void *)inst->module : NULL);
        return;
    }

    if (state == BT_STATE_ON) {
        _hudi_bluetooth_hbt_usb_ensure_gatt_server_app_registered();
        g_bt_usb_ctx.adapter_enabled = true;
        inst->module->status = HUDI_BLUETOOTH_STATUS_ACTIVE;
        if (_hbt_usb_transport_ble_enabled()) {
            _hbt_usb_ble_only_compat_policy_apply("adapter_on");
            _hbt_usb_apply_ble_only_io_caps_with_retry("adapter_on");
            /*
             * Do not wipe NV bonds on every BT ON: phone keeps LTK but device drops keys
             * -> pairing looks OK yet encrypted HID (0x1812) access fails on Nova/Huawei.
             */
        }
        if (!_hbt_usb_transport_classic_enabled()) {
            int sm_st = bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
            hudi_log((sm_st == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
                "hbt_usb adapter_on: BLE-only set Classic scan NONE ret=%d\n", sm_st);
        }
        _hbt_usb_request_active_notify_async();
        if (g_hbt_usb_hid_rf_on_adv_retry_pending && _hbt_usb_transport_ble_enabled() &&
            !g_hbt_usb_hid_inited && g_bt_usb_ctx.inst) {
            _hbt_usb_schedule_hid_adv_retry("adapter_on");
        }

        _hbt_usb_classic_only_delete_restored_ble_bonds_after_on("adapter_on");
        _hbt_usb_schedule_single_bond_boot_prune();

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
        if (g_hbt_usb_autoreconnect_enabled) {
            pthread_t tid;
            pthread_attr_t attr;

            if (g_hbt_usb_autoreconnect_thread_armed) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb: Auto-reconnect skip duplicate BT_STATE_ON (thread already armed)\n");
            } else {
                g_hbt_usb_autoreconnect_thread_armed = true;
                pthread_attr_init(&attr);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
                if (pthread_create(&tid, &attr, _hbt_usb_autoreconnect_thread_entry, NULL) == 0)
                    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect thread started (main.c parity)\n");
                else {
                    hudi_log(HUDI_LL_WARNING, "hbt_usb: Auto-reconnect pthread_create failed, run inline\n");
                    (void)_hbt_usb_autoreconnect_thread_entry(NULL);
                }
                pthread_attr_destroy(&attr);
            }
        }
#endif
    } else if (state == BT_STATE_OFF) {
#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
        g_hbt_usb_ble_attach_adv_waiting_classic = false;
#endif
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
        _hbt_usb_ble_hid_defer_abort();
#endif
        hudi_bluetooth_hbt_usb_audio_cleanup();
        g_bt_usb_ctx.adapter_enabled = false;
        g_hbt_usb_ble_only_bonds_cleaned_after_on = false;
        g_hbt_usb_classic_only_ble_bonds_cleaned_after_on = false;
        inst->module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
        g_hbt_usb_rf_cod_hfp_reregister_done = false;
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
        g_hbt_usb_autoreconnect_thread_armed = false;
#endif
        g_hbt_usb_single_bond_boot_thread_armed = false;
        _hbt_usb_request_disconnected_notify_async();
    }
}

/* main.c OnDeviceFound: log RSSI/COD; HUDI still fills inquiry_res for notifier. */
static void _hudi_bluetooth_on_device_found(const bt_device_info_t *device)
{
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;
    char addr_str[BT_ADDR_STR_LEN];

    if (!inst || !inst->module || !device)
        return;

    bt_addr_to_string(&device->addr, addr_str);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: on_device_found %s rssi=%d cod=0x%06x type=%d\n", addr_str,
        (int)device->rssi, (unsigned)device->class_of_device, (int)device->type);
    if (device->name[0] != '\0')
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace:   name=%s\n", device->name);
    if (device->eir_data && device->eir_len > 0)
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace:   eir_len=%u (copy if needed; valid only in this cb)\n",
            (unsigned)device->eir_len);

    memset(&inst->module->inquiry_res, 0, sizeof(inst->module->inquiry_res));
    _hudi_bluetooth_btaddr_to_hudi(&device->addr, &inst->module->inquiry_res);
    if (device->name[0] != '\0') {
        strncpy(inst->module->inquiry_res.name, device->name, sizeof(inst->module->inquiry_res.name) - 1);
        inst->module->inquiry_res.name[sizeof(inst->module->inquiry_res.name) - 1] = '\0';
    }
    _hbt_usb_request_inquiry_res_notify_async(&inst->module->inquiry_res);
}

/*
 * Debug: increments on each Classic (non-BLE-only) on_device_connected entry.
 * If [UPDATE] prints twice with the same seq, suspect log duplication; if seq differs, double BT callback.
 */
static unsigned g_hbt_usb_dbg_classic_on_connected_seq;

/*
 * OnDeviceConnected: skip Classic HUDI logic only for BLE-only ACLs.
 *
 * Older code returned on gatt_hint_ble alone. That broke dual-mode peers: after a GATT
 * connection we set recent_gatt_*, then the BR/EDR ACL callback could still be suppressed
 * (gatt_hint true) while bt_device_get_info already reports DUAL/BREDR, so autoreconnect would
 * never arm/defer BLE HID gate for Classic. Pure BLE ACLs remain skipped when type == BLE.
 */
static void _hudi_bluetooth_on_device_connected(const bt_addr_t *addr)
{
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;
    char addr_str[BT_ADDR_STR_LEN];
    bt_addr_t canonical_classic;
    bool gatt_hint_ble;
    bt_device_info_t device_info;
    int st;
    bool is_pure_ble;
    bool bonded;
    bool is_outgoing = false;

    if (!inst || !inst->module || !addr)
        return;

    bt_addr_to_string(addr, addr_str);
    gatt_hint_ble = (g_hbt_usb_recent_gatt_connected && bt_addr_equal(addr, &g_hbt_usb_recent_gatt_addr));
    memset(&device_info, 0, sizeof(device_info));
    st = bt_device_get_info(addr, &device_info);
    is_pure_ble = (st == BT_STATUS_SUCCESS && device_info.type == BT_DEVICE_TYPE_BLE);

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: [ACL_EVT] on_device_connected BEGIN %s bt_device_get_info st=%d type=%d pure_ble=%d "
        "gatt_hint_ble=%d recent_gatt_connected=%d gatt_hint_same_addr=%d\n",
        addr_str, st, (st == BT_STATUS_SUCCESS) ? (int)device_info.type : -1, is_pure_ble ? 1 : 0,
        gatt_hint_ble ? 1 : 0, g_hbt_usb_recent_gatt_connected ? 1 : 0,
        bt_addr_equal(addr, &g_hbt_usb_recent_gatt_addr) ? 1 : 0);

    if (is_pure_ble) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: [ACL_EVT] SKIP Classic path (BLE-only ACL) %s gatt_hint=%d type=%d\n", addr_str,
            gatt_hint_ble ? 1 : 0, (st == BT_STATUS_SUCCESS) ? (int)device_info.type : -1);
        return;
    }

    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: [ACL_EVT] SKIP Classic path in %s mode for %s type=%d\n",
            _hbt_usb_transport_mode_name(), addr_str,
            (st == BT_STATUS_SUCCESS) ? (int)device_info.type : -1);
        if (_hbt_usb_is_ble_only_classic_addr(addr, (st == BT_STATUS_SUCCESS) ? &device_info : NULL)) {
            int disc_st = bt_device_disconnect(addr);
            g_hbt_usb_ble_only_rejected_classic_addr = *addr;
            g_hbt_usb_ble_only_rejected_classic_valid = true;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: [ACL_EVT] BLE-only rejects Classic ACL %s disconnect_st=%d\n",
                addr_str, disc_st);
        }
        return;
    }

    g_hbt_usb_dbg_classic_on_connected_seq++;
    bonded = _hudi_hbt_usb_is_classic_bonded_device(addr);
    canonical_classic = *addr;
    if (bonded && _hbt_usb_try_resolve_canonical_classic_addr(addr, &canonical_classic)) {
        if (_hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_last_le_addr))
            _hbt_usb_bind_ble_alias_to_classic(&g_hbt_usb_last_le_addr, &canonical_classic, "classic_acl");
        if (_hbt_usb_bt_addr_is_nonzero(&g_hbt_usb_recent_gatt_addr))
            _hbt_usb_bind_ble_alias_to_classic(&g_hbt_usb_recent_gatt_addr, &canonical_classic, "classic_acl");
    }
    if (_hbt_usb_transport_classic_enabled() && bonded) {
        g_hbt_usb_hid_classic_acl_valid = true;
        g_hbt_usb_hid_classic_acl_addr = canonical_classic;
    }
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb trace: on_device_connected Classic seq=%u %s bonded_classic=%d\n",
        g_hbt_usb_dbg_classic_on_connected_seq, addr_str, bonded ? 1 : 0);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace:   Classic Bluetooth connection established (main.c parity)\n");

#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    /*
     * main.c: Classic arrived before BLE GATT -> release BLE-first hold, use Classic-first.
     * Do this before any settle reschedule so CTKD BLE-first path stays distinct.
     */
    if (btif_dm_get_hudihid_ios_coexist() && !g_hbt_usb_hid_ble_gatt_active &&
        (g_hbt_usb_classic_profile_connect_deferred ||
         g_hbt_usb_classic_profile_connect_deferred_by_hid ||
         g_hbt_usb_hid_classic_resume_pending)) {
        g_hbt_usb_classic_profile_connect_deferred = false;
        g_hbt_usb_classic_profile_connect_deferred_by_hid = false;
        g_hbt_usb_hid_classic_resume_pending = false;
        g_hbt_usb_ble_first_pair_session = false;
    }

    _hbt_usb_add_device_to_priority_list(addr, "on_device_connected");

    if (_hbt_usb_autoreconnect_stage_matches(addr)) {
        _hbt_usb_log_autoreconnect_stage_context("ACL up during", addr);
    }

    is_outgoing = (g_hbt_usb_outgoing_connection && bt_addr_equal(addr, &g_hbt_usb_outgoing_addr));
    if (is_outgoing)
        g_hbt_usb_outgoing_connection = false;
#endif

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: [ACL_EVT] Classic ACL handling %s bonded=%d is_outgoing=%d (subpath: unbonded / bonded-in / bonded-out)\n",
        addr_str, bonded ? 1 : 0, is_outgoing ? 1 : 0);

    /*
     * Keep OnDeviceConnected behavior aligned with hbt_tests/main.c:
     * - Unbonded incoming: wait SSP / phone to continue, do not start profiles here.
     * - Bonded incoming: wait phone to push profiles, avoid SDP/security collision.
     * - Outgoing bonded: start classic profiles unless recent auth failures exist.
     */
    if (!bonded) {
        if (g_hbt_usb_connect_pairing_pending && bt_addr_equal(addr, &g_hbt_usb_connect_pairing_addr)) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb trace:   Pairing already in progress (connect command), wait OnPairingComplete\n");
            g_hbt_usb_pending_profile_connect_addr = *addr;
            g_hbt_usb_pending_profile_connect = true;
            g_hbt_usb_connect_pairing_pending = false;
        } else {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb trace:   Incoming unbonded connection, waiting SSP/phone profile connect\n");
            g_hbt_usb_pending_profile_connect_addr = *addr;
            g_hbt_usb_pending_profile_connect = true;
            g_hbt_usb_incoming_connection = true;
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
            if (_hbt_usb_should_gate_classic_for_ble_window()) {
                int settle_timeout_ms = _hbt_usb_get_ble_settle_timeout_ms();
                g_hbt_usb_hid_classic_resume_pending = true;
                _hbt_usb_schedule_classic_scan_restore_fallback(settle_timeout_ms);
            }
#endif
        }
        /* Wait OnPairingComplete for unbonded case. */
    inst->module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
    _hudi_bluetooth_btaddr_to_hudi(addr, &inst->module->connected_res);
        g_bt_usb_ctx.ever_connected = true;
        _hbt_usb_request_connected_notify_async();
        _hbt_usb_ble_maybe_start_delayed_attach_adv();
        return;
    } else if (!is_outgoing) {
        /*
         * main.c OnDeviceConnected bonded-incoming:
         * - coexist + BLE GATT active: hold until HID activity / settle timeout
         * - coexist + fallback: schedule_hudihid media/HFP delayed worker
         * - non-coexist / classic-only: schedule_start_classic_profiles_delayed(addr, 6000)
         */
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace:   Incoming bonded connection, local fallback policy active\n");
        g_hbt_usb_incoming_connection = true;
        (void)_hbt_usb_store_canonical_classic_addr(&g_hbt_usb_pending_profile_connect_addr, &canonical_classic,
            "pending_profile_connect_addr");
        g_hbt_usb_pending_profile_connect = true;
        inst->module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
        _hudi_bluetooth_btaddr_to_hudi(addr, &inst->module->connected_res);
        _hbt_usb_set_last_peer_if_classic(&canonical_classic, &device_info, true, "incoming_bonded_acl");
        g_bt_usb_ctx.ever_connected = true;
        _hbt_usb_request_connected_notify_async();
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
        if (btif_dm_get_hudihid_ios_coexist()) {
            if (_hbt_usb_should_gate_classic_for_ble_window()) {
                /*
                 * BLE-first first-pair: keep the original 15s settle. Do not reschedule a
                 * shorter bonded-reconnect timer when CTKD Classic ACL arrives mid-window.
                 */
                if (g_hbt_usb_ble_first_pair_session && g_hbt_usb_hid_classic_resume_pending) {
                } else {
                    int settle_timeout_ms = _hbt_usb_get_ble_settle_timeout_ms();

                    if (g_hbt_usb_ble_first_pair_session)
                        settle_timeout_ms = 15000;
                    g_hbt_usb_hid_classic_resume_pending = true;
                    _hbt_usb_schedule_classic_scan_restore_fallback(settle_timeout_ms);
                }
            } else if (g_hbt_usb_classic_profile_fallback) {
                _hbt_usb_arm_coexist_classic_fallback(&canonical_classic, "bonded_incoming");
            }
        } else if (g_hbt_usb_transport_mode == HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY ||
                   !_hbt_usb_hudihid_ios_coexist_enabled()) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb trace:   (Will delay our profile connect to avoid SDP/security collisions)\n");
            _hbt_usb_schedule_start_classic_profiles_delayed(&canonical_classic,
                HUDI_HBT_USB_CLASSIC_INCOMING_PROFILE_FALLBACK_MS);
        }
#endif
        if (_hbt_usb_ble_hid_should_hold_generic_gate_for_paired_reconnect()) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: keep BLE HID gate closed on incoming bonded ACL during paired auto-reconnect\n");
        } else {
            _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
        }
        _hbt_usb_ble_maybe_start_delayed_attach_adv();
        return;
    } else {
        if (_hudi_hbt_usb_has_pairing_failed(addr)) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb trace:   Skip auto profile connect due to previous pairing/auth failure\n");
        } else {
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
            if (g_hbt_usb_autoreconnect_acl_first_wait_phase &&
                bt_addr_equal(addr, &g_hbt_usb_outgoing_addr)) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb trace:   Outgoing bonded, ACL up, defer start_classic_profiles "
                    "(autoreconnect ACL-first settle)\n");
            } else if (g_hbt_usb_ar_classic_profiles_started &&
                bt_addr_equal(addr, &g_hbt_usb_ar_classic_profiles_addr)) {
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb trace:   Outgoing bonded, skip duplicate start_classic_profiles "
                    "(autoreconnect already initiated for %s)\n",
                    addr_str);
                g_hbt_usb_ar_classic_profiles_started = false;
            } else {
                hudi_log(HUDI_LL_NOTICE, "hbt_usb trace:   Outgoing bonded, start classic profiles now\n");
                _hbt_usb_start_classic_profiles(addr, addr_str, false);
            }
#endif
        }
    }

    inst->module->status = HUDI_BLUETOOTH_STATUS_CONNECTED;
    _hudi_bluetooth_btaddr_to_hudi(addr, &inst->module->connected_res);
    _hbt_usb_set_last_peer_if_classic(&canonical_classic, &device_info, bonded, "device_connected");
    g_bt_usb_ctx.ever_connected = true;

    _hbt_usb_request_connected_notify_async();
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    if (is_outgoing && g_hbt_usb_autoreconnect_cycle_active &&
        bt_addr_equal(addr, &g_hbt_usb_autoreconnect_try_addr) &&
        !_hudi_hbt_usb_has_pairing_failed(addr))
        _hbt_usb_ble_hid_autoreconnect_audio_arm(addr);
    else if (_hbt_usb_ble_hid_should_hold_generic_gate_for_paired_reconnect())
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: keep BLE HID gate closed on generic ACL event during paired auto-reconnect\n");
    else
#endif
        _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid();
    _hbt_usb_ble_maybe_start_delayed_attach_adv();
}

/* main.c OnDeviceDisconnected: log addr + reason (timeout hints in main). */
static void _hudi_bluetooth_on_device_disconnected(const bt_addr_t *addr, int reason)
{
    bool connected = false;
    hudi_bluetooth_instance_t *inst = g_bt_usb_ctx.inst;
    char addr_str[BT_ADDR_STR_LEN];

    if (!inst || !inst->module)
        return;

    if (addr) {
        bt_addr_to_string(addr, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: on_device_disconnected %s reason=%d\n", addr_str, reason);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: on_device_disconnected addr=NULL reason=%d\n", reason);
    }
    if (reason == 8 || reason == 19) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace:   hint: timeout-like disconnect (8/19); check profiles / pairing (main.c)\n");
    }

    if (addr && (g_hbt_usb_ble_only_rejected_classic_valid &&
        bt_addr_equal(addr, &g_hbt_usb_ble_only_rejected_classic_addr))) {
        g_hbt_usb_ble_only_rejected_classic_valid = false;
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace: ignore rejected Classic disconnect in BLE-only mode; keep BLE HID state\n");
        return;
    }

    if (addr && _hbt_usb_is_ble_only_classic_addr(addr, NULL)) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace: ignore Classic disconnect in BLE-only mode; keep BLE HID state\n");
        return;
    }

    if (addr) {
        if (g_hbt_usb_pending_profile_connect && bt_addr_equal(addr, &g_hbt_usb_pending_profile_connect_addr))
            g_hbt_usb_pending_profile_connect = false;
        if (g_hbt_usb_connect_pairing_pending && bt_addr_equal(addr, &g_hbt_usb_connect_pairing_addr))
            g_hbt_usb_connect_pairing_pending = false;
        if (s_hbt_usb_a2dp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_a2dp_connected_peer)) {
            s_hbt_usb_a2dp_connected_valid = false;
            memset(&s_hbt_usb_a2dp_connected_peer, 0, sizeof(s_hbt_usb_a2dp_connected_peer));
        }
        if (s_hbt_usb_a2dp_connecting_valid && bt_addr_equal(addr, &s_hbt_usb_a2dp_connecting_peer)) {
            s_hbt_usb_a2dp_connecting_valid = false;
            memset(&s_hbt_usb_a2dp_connecting_peer, 0, sizeof(s_hbt_usb_a2dp_connecting_peer));
        }
        if (s_hbt_usb_avrcp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_avrcp_connected_peer)) {
            s_hbt_usb_avrcp_connected_valid = false;
            memset(&s_hbt_usb_avrcp_connected_peer, 0, sizeof(s_hbt_usb_avrcp_connected_peer));
        }
        if (s_hbt_usb_hfp_connected_valid && bt_addr_equal(addr, &s_hbt_usb_hfp_connected_peer)) {
            s_hbt_usb_hfp_connected_valid = false;
            memset(&s_hbt_usb_hfp_connected_peer, 0, sizeof(s_hbt_usb_hfp_connected_peer));
            _hbt_usb_hfp_reset_call_state("acl_disconnect");
        }
        if (_hbt_usb_autoreconnect_stage_matches(addr)) {
            _hbt_usb_log_autoreconnect_stage_context("disconnect during", addr);
            _hbt_usb_autoreconnect_stage_clear();
        }
        if (g_hbt_usb_hid_classic_acl_valid) {
            bt_addr_t disc_classic;

            if (bt_addr_equal(addr, &g_hbt_usb_hid_classic_acl_addr) ||
                (_hbt_usb_try_resolve_canonical_classic_addr(addr, &disc_classic) &&
                    bt_addr_equal(&disc_classic, &g_hbt_usb_hid_classic_acl_addr))) {
                g_hbt_usb_hid_classic_acl_valid = false;
                memset(&g_hbt_usb_hid_classic_acl_addr, 0, sizeof(g_hbt_usb_hid_classic_acl_addr));
            }
        }
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        if (g_hbt_usb_hid_ble_ar_audio_wait_active &&
            bt_addr_equal(addr, &g_hbt_usb_hid_ble_ar_audio_wait_peer))
            _hbt_usb_ble_hid_autoreconnect_audio_cancel_locked();
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
#endif
#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
        if (_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer) && bt_addr_equal(addr, &g_bt_usb_ctx.last_peer))
            _hbt_usb_ble_attach_adv_shutdown_pending();
#endif
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
        if (g_hbt_usb_autoreconnect_acl_first_wait_phase && bt_addr_equal(addr, &g_hbt_usb_outgoing_addr))
            g_hbt_usb_autoreconnect_acl_first_wait_phase = false;
#endif
    }

    hudi_bluetooth_hbt_usb_audio_cleanup();

    inst->module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
    (void)connected;
    _hbt_usb_request_device_disconnected_notify_async();
}

/* main.c OnDiscoveryStateChanged: log + HUDI inquiry events. */
static void _hudi_bluetooth_on_discovery_state_changed(bool discovering)
{
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: on_discovery_state_changed %s\n",
        discovering ? "STARTED" : "STOPPED");
    _hbt_usb_request_inquiry_state_notify_async(discovering);
}

#define HUDI_HBT_USB_RF_ON_ADAPTER_WAIT_MS 5000
#define HUDI_HBT_USB_RF_ON_ADAPTER_POLL_MS 100

/*
 * Same pattern as hbt_tests bt_test_set_cod_car_audio(): set COD then re-publish HFP SDP
 * so phones recognize HFP after class change.
 */
static void _hudi_bluetooth_hbt_usb_set_cod_car_audio_reregister_hfp(void)
{
    int st = bt_adapter_set_cod(HUDI_HBT_USB_DEFAULT_COD);

    if (st != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: bt_adapter_set_cod(0x%06x) failed %d\n",
            (unsigned)HUDI_HBT_USB_DEFAULT_COD, st);
        return;
    }

    if (!g_hbt_usb_hfp_callbacks_primed_for_reregister) {
        int prime_st = bt_hfp_register_callbacks(NULL);
        if (prime_st != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb: bt_hfp_register_callbacks(NULL) prime failed %d (bt_hfp_reregister may return NOT_READY)\n",
                prime_st);
        } else {
            g_hbt_usb_hfp_callbacks_primed_for_reregister = true;
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb: primed bt_hfp_register_callbacks(NULL) for bt_hfp_reregister_service (HFP Client-only HUDI)\n");
        }
    }

    st = bt_hfp_reregister_service();
    if (st != BT_STATUS_SUCCESS)
        hudi_log(HUDI_LL_WARNING, "hbt_usb: bt_hfp_reregister_service failed %d\n", st);
    else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: HFP service re-registered after COD (bt_test_helper parity)\n");
        g_hbt_usb_rf_cod_hfp_reregister_done = true;
    }
}

/*
 * After adapter is ON: CoD -> profile init -> connectable+discoverable.
 * Used from rf_on (and attach enable); not from on_state_changed.
 * wait_timeout_ms==0: only act if already ON (no sleep).
 */
static void _hudi_bluetooth_hbt_usb_rf_apply_cod_profiles_scan(int wait_timeout_ms)
{
    bool en = false;
    int left = wait_timeout_ms;

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply enter wait_timeout_ms=%d (poll=%d)\n", wait_timeout_ms,
        HUDI_HBT_USB_RF_ON_ADAPTER_POLL_MS);

    for (;;) {
        if (bt_adapter_is_enabled(&en) == BT_STATUS_SUCCESS && en)
            break;
        if (left <= 0) {
            if (wait_timeout_ms > 0) {
                hudi_log(HUDI_LL_WARNING,
                    "hbt_usb trace: rf_apply adapter not ON within %d ms (CoD/profile/scan skipped)\n",
                    wait_timeout_ms);
            } else {
                hudi_log(HUDI_LL_WARNING,
                    "hbt_usb trace: rf_apply exit early (adapter OFF, wait_timeout_ms=0)\n");
            }
            return;
        }
        {
            int step = left > HUDI_HBT_USB_RF_ON_ADAPTER_POLL_MS ? HUDI_HBT_USB_RF_ON_ADAPTER_POLL_MS : left;
            usleep(step * 1000);
            left -= step;
        }
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply adapter ON -> IO_CAP / COD+HFP / profiles / scan\n");

    /*
     * Match hbt_tests DoEnable after adapter ON: NoInputNoOutput -> SSP tends to Just Works.
     * Without this, controller default IO cap (often DisplayOnly) can cause auth failure (HCI 0x05).
     */
    {
        bt_io_cap_t io_cap = BT_IO_CAP_NONE;
        bt_api_property_t io_prop;
        int io_st;

        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply bt_adapter_set_property(LOCAL_IO_CAPS NONE)\n");
        io_prop.type = BT_API_PROPERTY_LOCAL_IO_CAPS;
        io_prop.len = sizeof(bt_io_cap_t);
        io_prop.val = &io_cap;
        io_st = bt_adapter_set_property(&io_prop);
        if (io_st != BT_STATUS_SUCCESS)
            hudi_log(HUDI_LL_WARNING, "hbt_usb trace: rf_apply LOCAL_IO_CAPS failed st=%d\n", io_st);
        else
            hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply LOCAL_IO_CAPS OK\n");
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply _hudi_bluetooth_hbt_usb_profiles_init (before CoD/HFP SDP)\n");
    (void)_hudi_bluetooth_hbt_usb_profiles_init();

    if (g_hbt_usb_rf_cod_hfp_reregister_done) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace: rf_apply skip duplicate CoD + bt_hfp_reregister_service (already done this session)\n");
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply set_cod + bt_hfp_reregister_service\n");
        _hudi_bluetooth_hbt_usb_set_cod_car_audio_reregister_hfp();
    }

    {
        int sm_st = bt_adapter_set_scan_mode(BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE);
        if (sm_st != BT_STATUS_SUCCESS)
            hudi_log(HUDI_LL_WARNING, "hbt_usb trace: rf_apply set_scan_mode(CONNECTABLE_DISCOVERABLE) failed st=%d\n",
                sm_st);
        else
            hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply set_scan_mode(CONNECTABLE_DISCOVERABLE) OK\n");
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_apply done\n");
}

static hbt_usb_hid_descriptor_t _hbt_usb_get_hid_descriptor(hudi_bluetooth_hid_disc_type_e disc_type)
{
    hbt_usb_hid_descriptor_t out;
    int ext_types[3] = { 0 };
    int ext_type_cnt = 0;
    char *ext_desc_data = NULL;
    int ext_desc_len = 0;
    int i;

    memset(&out, 0, sizeof(out));
    g_hbt_usb_hid_builtin_mouse_fallback = false;
    ext_type_cnt = _hbt_usb_map_disc_type_to_ext_types(disc_type, ext_types, (int)(sizeof(ext_types) / sizeof(ext_types[0])));
    if (g_hid_desc_get && ext_type_cnt > 0) {
        for (i = 0; i < ext_type_cnt; i++) {
            ext_desc_data = NULL;
            ext_desc_len = 0;
            if (g_hid_desc_get(ext_types[i], &ext_desc_data, &ext_desc_len) == 0 &&
                ext_desc_data && ext_desc_len > 0) {
                out.data = (const uint8_t *)ext_desc_data;
                out.len = (uint16_t)ext_desc_len;
                if (disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE)
                    out.subclass = 0xC0;
                else if (disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD ||
                    disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY)
                    out.subclass = 0x40;
                else
                    out.subclass = 0x80;
                hudi_log(HUDI_LL_NOTICE,
                    "hbt_usb hid desc: disc_type=%d use external type=%d len=%u subclass=0x%02x\n",
                    (int)disc_type, ext_types[i], (unsigned)out.len, out.subclass);
                return out;
            }
        }
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid desc: disc_type=%d external lookup miss, fallback to builtin\n",
            (int)disc_type);
        if (_hbt_usb_hid_disc_type_is_tp(disc_type)) {
            g_hbt_usb_hid_builtin_mouse_fallback = true;
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb hid desc: TP mode needs external touch Report Map; adv will use mouse appearance\n");
        }
    }

    switch (disc_type) {
    case HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI:
        out.data = g_hbt_usb_hid_desc_mouse;
        out.len = (uint16_t)sizeof(g_hbt_usb_hid_desc_mouse);
        out.subclass = 0x80;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD:
    case HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY:
        out.data = g_hbt_usb_hid_desc_keyboard;
        out.len = (uint16_t)sizeof(g_hbt_usb_hid_desc_keyboard);
        out.subclass = 0x40;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE:
    default:
        out.data = g_hbt_usb_hid_desc_kbd_mouse;
        out.len = (uint16_t)sizeof(g_hbt_usb_hid_desc_kbd_mouse);
        out.subclass = 0xC0;
        break;
    }

    return out;
}

static int _hbt_usb_map_disc_type_to_ext_types(hudi_bluetooth_hid_disc_type_e disc_type, int *types, int max_types)
{
    int n = 0;
    if (!types || max_types <= 0)
        return 0;

    switch (disc_type) {
    case HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE:
        types[n++] = HBT_USB_HID_DESC_MOUSE;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD:
        types[n++] = HBT_USB_HID_DESC_KEYBOARD;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE:
        types[n++] = HBT_USB_HID_DESC_KBD_MOUSE;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE:
        types[n++] = HBT_USB_HID_DESC_TP_MOUSE;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL:
        types[n++] = HBT_USB_HID_DESC_TP_NORMAL;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY:
        types[n++] = HBT_USB_HID_DESC_FUNC_KEY;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP:
        types[n++] = HBT_USB_HID_DESC_TP_GROUP;
        break;
    case HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI:
        types[n++] = HBT_USB_HID_DESC_GROUP;
        break;
    default:
        break;
    }

    /* Backward-compatible fallbacks used by existing platforms (ac632gx/ac6956cgx_v2). */
    if (n < max_types &&
        (disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI ||
        disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_GROUP ||
        disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_NORMAL ||
        disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE)) {
        types[n++] = HBT_USB_HID_DESC_GROUP;
    }
    if (n < max_types &&
        (disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE ||
        disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_KEYBOARD ||
        disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_FUNC_KEY)) {
        types[n++] = HBT_USB_HID_DESC_KBD_MOUSE;
    }

    return n;
}

static int _hbt_usb_hid_apply_descriptor(hudi_bluetooth_hid_disc_type_e disc_type)
{
    hbt_usb_hid_descriptor_t desc = _hbt_usb_get_hid_descriptor(disc_type);
    int ret;
    uint16_t i;

    if (!desc.data || desc.len == 0)
        return -1;
    g_hbt_usb_hid_mouse_need_report_id = false;
    g_hbt_usb_hid_mouse_report_id = 0;
    g_hbt_usb_hid_touch_report_id = 0;
    for (i = 0; i + 5 < desc.len; ++i) {
        /* Mouse app collection pattern: 09 02 A1 01 85 <id> */
        if (desc.data[i] == 0x09 && desc.data[i + 1] == 0x02 &&
            desc.data[i + 2] == 0xA1 && desc.data[i + 3] == 0x01 &&
            desc.data[i + 4] == 0x85) {
            g_hbt_usb_hid_mouse_need_report_id = true;
            g_hbt_usb_hid_mouse_report_id = desc.data[i + 5];
        }
        /* Touch app collection pattern: 09 04 A1 01 85 <id> */
        if (desc.data[i] == 0x09 && desc.data[i + 1] == 0x04 &&
            desc.data[i + 2] == 0xA1 && desc.data[i + 3] == 0x01 &&
            desc.data[i + 4] == 0x85) {
            g_hbt_usb_hid_touch_report_id = desc.data[i + 5];
        }
    }
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid apply descriptor: disc_type=%d len=%u subclass=0x%02x\n",
        (int)disc_type, (unsigned)desc.len, desc.subclass);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb hid apply descriptor bytes[0..7]=%02X %02X %02X %02X %02X %02X %02X %02X\n",
        (unsigned int)desc.data[0],
        (unsigned int)((desc.len > 1) ? desc.data[1] : 0),
        (unsigned int)((desc.len > 2) ? desc.data[2] : 0),
        (unsigned int)((desc.len > 3) ? desc.data[3] : 0),
        (unsigned int)((desc.len > 4) ? desc.data[4] : 0),
        (unsigned int)((desc.len > 5) ? desc.data[5] : 0),
        (unsigned int)((desc.len > 6) ? desc.data[6] : 0),
        (unsigned int)((desc.len > 7) ? desc.data[7] : 0));
    ret = bt_ble_hid_set_report_descriptor(desc.data, desc.len);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid apply descriptor result: disc_type=%d ret=%d\n",
        (int)disc_type, ret);
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb hid apply descriptor report-id: mouse_need=%d mouse_id=0x%02X touch_id=0x%02X\n",
        (int)g_hbt_usb_hid_mouse_need_report_id,
        (unsigned int)g_hbt_usb_hid_mouse_report_id,
        (unsigned int)g_hbt_usb_hid_touch_report_id);
    if (ret == BT_STATUS_SUCCESS)
        _hbt_usb_hid_apply_appearance_and_cod("hid_apply_desc");
    return ret;
}

static void _hbt_usb_hid_mark_peer(const bt_addr_t *addr)
{
    if (!addr)
        return;
    g_hbt_usb_hid_peer_addr = *addr;
    g_hbt_usb_hid_peer_valid = true;
}

static void _hbt_usb_hid_peer_name_save(const char *name)
{
    if (!name || !name[0])
        return;
    snprintf(g_hbt_usb_hid_peer_name, sizeof(g_hbt_usb_hid_peer_name), "%s", name);
}

static void _hbt_usb_hid_peer_name_refresh(const bt_addr_t *peer)
{
    bt_device_info_t info;
    bt_bonded_device_t bonded[8];
    int n = (int)(sizeof(bonded) / sizeof(bonded[0]));
    int i;

    if (g_hbt_usb_hid_peer_name[0] || !peer)
        return;

    memset(&info, 0, sizeof(info));
    if (bt_device_get_info(peer, &info) == BT_STATUS_SUCCESS && info.name[0]) {
        _hbt_usb_hid_peer_name_save(info.name);
        return;
    }

    if (bt_device_get_bonded_devices(bonded, &n) != BT_STATUS_SUCCESS)
        return;
    for (i = 0; i < n; i++) {
        if (memcmp(bonded[i].addr.addr, peer->addr, 6) == 0 && bonded[i].name[0]) {
            _hbt_usb_hid_peer_name_save(bonded[i].name);
            return;
        }
    }
}

static void _hbt_usb_hid_peer_name_cb(const bt_addr_t *addr, const char *name, int status)
{
    char peer_str[BT_ADDR_STR_LEN];

    if (addr)
        bt_addr_to_string(addr, peer_str);
    else
        snprintf(peer_str, sizeof(peer_str), "(null)");

    if (name && name[0]) {
        _hbt_usb_hid_peer_name_save(name);
        g_hbt_usb_hid_peer_info_logged = false;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: hid peer name after connect addr=%s name='%s'\n",
            peer_str, name);
    } else {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb: hid peer name after connect addr=%s empty st=%d\n",
            peer_str, status);
    }
}

static void _hbt_usb_hid_request_peer_name_after_connect(void)
{
    bt_addr_t peer;
    int ret;

    if (g_hbt_usb_hid_peer_name[0] || g_hbt_usb_hid_peer_name_req)
        return;

    memset(&peer, 0, sizeof(peer));
    if (!_hbt_usb_hid_find_connected_peer(&peer)) {
        if (g_hbt_usb_hid_peer_valid)
            peer = g_hbt_usb_hid_peer_addr;
        else
            return;
    }

    g_hbt_usb_hid_peer_name_req = true;
    ret = bt_device_read_remote_name(&peer, _hbt_usb_hid_peer_name_cb);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: request peer GAP name after HID connect ret=%d\n", ret);
    if (ret != 0)
        g_hbt_usb_hid_peer_name_req = false;
}

static int _hbt_usb_hid_fill_peer_name(const bt_addr_t *peer, char *name, int name_len)
{
    if (!name || name_len <= 0)
        return 0;
    name[0] = '\0';

    if (g_hbt_usb_hid_peer_name[0]) {
        snprintf(name, (size_t)name_len, "%s", g_hbt_usb_hid_peer_name);
        return 1;
    }

    (void)peer;
    return 0;
}

static void _hbt_usb_hid_mark_disconnected_peer(const bt_addr_t *addr)
{
    if (!addr || !g_hbt_usb_hid_peer_valid)
        return;
    if (bt_addr_equal(addr, &g_hbt_usb_hid_peer_addr)) {
        g_hbt_usb_hid_peer_valid = false;
        g_hbt_usb_hid_peer_name[0] = '\0';
        g_hbt_usb_hid_peer_info_logged = false;
        g_hbt_usb_hid_peer_name_req = false;
    }
}

static bool _hbt_usb_hid_find_connected_peer(bt_addr_t *out_addr)
{
    bt_ble_conn_status_t list[8];
    uint8_t i;
    uint8_t count = (uint8_t)(sizeof(list) / sizeof(list[0]));
    int st;

    if (!out_addr)
        return false;
    if (!_hbt_usb_transport_ble_enabled())
        return false;

    if (g_hbt_usb_hid_peer_valid) {
        bt_ble_conn_status_t info;

        st = bt_ble_get_connection_info(&g_hbt_usb_hid_peer_addr, &info);
        if (st == BT_STATUS_SUCCESS && info.state == BT_BLE_CONN_STATE_CONNECTED) {
            *out_addr = g_hbt_usb_hid_peer_addr;
            return true;
        }
    }

    st = bt_ble_get_all_connections(list, &count);
    if (st != BT_STATUS_SUCCESS || count == 0)
        return false;

    for (i = 0; i < count; ++i) {
        if (list[i].state != BT_BLE_CONN_STATE_CONNECTED)
            continue;
        *out_addr = list[i].peer_addr;
        _hbt_usb_hid_mark_peer(out_addr);
        return true;
    }

    return false;
}

static void _hbt_usb_hid_try_update_status_from_connections(void)
{
    bt_addr_t peer;

    if (_hbt_usb_hid_find_connected_peer(&peer)) {
        char addr_str[BT_ADDR_STR_LEN];
        bt_addr_to_string(&peer, addr_str);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid status sync: connected peer=%s\n", addr_str);
        if (_hbt_usb_transport_classic_enabled()) {
            _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED);
        } else {
            _hbt_usb_hid_maybe_notify_connected("conn_sync");
        }
    } else {
        g_hbt_usb_hid_peer_valid = false;
        g_hbt_usb_hid_activity_seen = false;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid status sync: disconnected (no active BLE peer)\n");
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
    }
}

static void _hudi_bluetooth_on_hid_host_report(const bt_addr_t *addr, const uint8_t *report, uint16_t len,
    uint8_t protocol_mode, uint8_t sub_class)
{
    char addr_str[BT_ADDR_STR_LEN];

    if (addr)
        bt_addr_to_string(addr, addr_str);
    else
        snprintf(addr_str, sizeof(addr_str), "??:??:??:??:??:??");

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb hid host report: addr=%s len=%u mode=%u sub_class=%u%s\n", addr_str, (unsigned)len,
        (unsigned)protocol_mode, (unsigned)sub_class, report ? "" : " report=NULL");

    if (addr)
        _hbt_usb_hid_mark_peer(addr);
    g_hbt_usb_hid_activity_seen = true;
    _hbt_usb_hid_maybe_notify_connected("host_report");
}

static void _hudi_bluetooth_on_ble_hid_output_report(const uint8_t *report, uint16_t length)
{
    hudi_log(HUDI_LL_NOTICE, "hbt_usb ble hid output report len=%u%s\n", (unsigned)length,
        report ? "" : " report=NULL");

    g_hbt_usb_hid_activity_seen = true;
    _hbt_usb_hid_maybe_notify_connected("output_report");
}

static int hudi_bluetooth_hbt_usb_hid_rf_on(hudi_handle handle);

static int hudi_bluetooth_hbt_usb_hid_disc_set(hudi_handle handle, hudi_bluetooth_hid_disc_type_e disc_type)
{
    int ret = 0;

    (void)handle;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_disc_set: new_disc_type=%d hid_inited=%d\n",
        (int)disc_type, (int)g_hbt_usb_hid_inited);
    g_hbt_usb_hid_disc_type = disc_type;

    if (!_hbt_usb_transport_ble_enabled()) {
        g_hbt_usb_hid_desc_pending = true;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_disc_set saved only in %s mode\n",
            _hbt_usb_transport_mode_name());
        return BT_STATUS_DONE;
    }

    if (g_hbt_usb_hid_inited) {
        ret = _hbt_usb_hid_apply_descriptor(disc_type);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb hid_disc_set apply descriptor failed: %d\n", ret);
            return ret;
        }
        g_hbt_usb_hid_desc_pending = false;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_disc_set apply descriptor success: disc_type=%d\n", (int)disc_type);
    } else {
        g_hbt_usb_hid_desc_pending = true;
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_disc_set deferred: hid not inited, pending=1 descriptor will be applied in hid_rf_on (disc_type=%d)\n",
            (int)disc_type);
    }

    return 0;
}

static int hudi_bluetooth_hbt_usb_hid_message_set(hudi_handle handle, char *hid_msg, int size)
{
    int ret;
    uint8_t tmp[5];
    bool mouse_like_disc = false;

    if (!hid_msg || size <= 0) {
#if HUDI_HBT_USB_HID_TP_DEBUG
        hudi_log(HUDI_LL_WARNING, "[HID_TP_TRACE] hid_message_set reject: bad args size=%d\n", size);
#endif
        return -1;
    }

    if (!_hbt_usb_transport_ble_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_message_set ignored in %s mode\n",
            _hbt_usb_transport_mode_name());
#if HUDI_HBT_USB_HID_TP_DEBUG
        hudi_log(HUDI_LL_WARNING, "[HID_TP_TRACE] hid_message_set reject: not ble_only transport\n");
#endif
        return BT_STATUS_UNSUPPORTED;
    }

    /*
     * g_hbt_usb_hid_inited is cleared by hid_rf_off / deattach while HSVC may still
     * consider Cast HID "started" (hidSvcInit) and skip BTHidInitService on
     * DEV_STATUS_ACTIVE ?? touch reports then hit here with HID not inited.
     * Recover once via hid_rf_on (applies g_hbt_usb_hid_disc_type, incl. TP_MULTI).
     */
    if (!g_hbt_usb_hid_inited) {
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
        int r;

        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        g_hbt_usb_hid_rf_on_force_count++;
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        r = hudi_bluetooth_hbt_usb_hid_rf_on(handle);
        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        g_hbt_usb_hid_rf_on_force_count--;
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
#else
        int r = hudi_bluetooth_hbt_usb_hid_rf_on(handle);
#endif
        if (r != 0 || !g_hbt_usb_hid_inited) {
            hudi_log(HUDI_LL_WARNING,
                "hbt_usb hid_message_set ignored: hid not inited after rf_on ret=%d\n", r);
#if HUDI_HBT_USB_HID_TP_DEBUG
            hudi_log(HUDI_LL_WARNING,
                "[HID_TP_TRACE] hid_message_set reject: hid not inited after rf_on ret=%d\n", r);
#endif
            return -1;
        }
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_message_set: auto hid_rf_on ok (disc_type=%d pending=%d)\n",
            (int)g_hbt_usb_hid_disc_type, (int)g_hbt_usb_hid_desc_pending);
    }
    mouse_like_disc = (g_hbt_usb_hid_disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_MOUSE ||
        g_hbt_usb_hid_disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE ||
        g_hbt_usb_hid_disc_type == HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MOUSE);
    if (mouse_like_disc && size == 3) {
        uint16_t out_len;

        if (g_hbt_usb_hid_mouse_need_report_id && g_hbt_usb_hid_mouse_report_id != 0) {
            /*
             * HOGP carries Report ID in the Report Reference descriptor, but bt_ble_hid_send_input_report()
             * accepts caller buffers prefixed with Report ID for routing. The combo mouse report is
             * button + dx + dy + wheel, so keep wheel as 0 for legacy 3-byte HSVC touch events.
             */
            tmp[0] = g_hbt_usb_hid_mouse_report_id;
            tmp[1] = (uint8_t)hid_msg[0];
            tmp[2] = (uint8_t)hid_msg[1];
            tmp[3] = (uint8_t)hid_msg[2];
            tmp[4] = 0x00;
            out_len = 5;
        } else {
            tmp[0] = (uint8_t)hid_msg[0];
            tmp[1] = (uint8_t)hid_msg[1];
            tmp[2] = (uint8_t)hid_msg[2];
            tmp[3] = 0x00;
            out_len = 4;
        }
        ret = bt_ble_hid_send_input_report(tmp, out_len);
#if HUDI_HBT_USB_HID_TOUCH_TRACE
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_message_set normalized mouse report disc_type=%d id_need=%d id=0x%02X: in_len=%d out_len=%u data[0..4]=%02X %02X %02X %02X %02X\n",
            (int)g_hbt_usb_hid_disc_type, (int)g_hbt_usb_hid_mouse_need_report_id,
            (unsigned int)g_hbt_usb_hid_mouse_report_id, size, (unsigned)out_len,
            (unsigned int)tmp[0], (unsigned int)tmp[1], (unsigned int)tmp[2],
            (unsigned int)tmp[3], (unsigned int)tmp[4]);
#endif
    } else {
        ret = bt_ble_hid_send_input_report((const uint8_t *)hid_msg, (uint16_t)size);
    }
#if HUDI_HBT_USB_HID_TOUCH_TRACE
    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb hid_message_set: len=%d ret=%d data[0..3]=%02X %02X %02X %02X\n",
        size, ret,
        (unsigned char)hid_msg[0],
        (unsigned char)((size > 1) ? hid_msg[1] : 0),
        (unsigned char)((size > 2) ? hid_msg[2] : 0),
        (unsigned char)((size > 3) ? hid_msg[3] : 0));
#endif
#if HUDI_HBT_USB_HID_TP_DEBUG
    _hbt_usb_hid_tp_trace_send(ret, (const uint8_t *)hid_msg, size, mouse_like_disc);
#endif
    return ret;
}

static int hudi_bluetooth_hbt_usb_hid_message_set_async(hudi_handle handle, char *hid_msg, int size)
{
    return hudi_bluetooth_hbt_usb_hid_message_set(handle, hid_msg, size);
}

static int hudi_bluetooth_hbt_usb_hid_device_name_set(hudi_handle handle, char *name)
{
    int ret;

    (void)handle;

    if (!name)
        return -1;
    ret = bt_adapter_set_name(name);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_device_name_set bt_adapter_set_name failed: %d\n", ret);
    }
    snprintf(g_hbt_usb_hid_name, sizeof(g_hbt_usb_hid_name), "%s", name);
    g_hbt_usb_hid_name[sizeof(g_hbt_usb_hid_name) - 1] = '\0';
    return (ret == BT_STATUS_SUCCESS) ? 0 : ret;
}

static int hudi_bluetooth_hbt_usb_hid_device_name_get(hudi_handle handle, char *name)
{
    int ret;

    (void)handle;

    if (!name)
        return -1;
    ret = bt_adapter_get_name(name, sizeof(g_hbt_usb_hid_name));
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_device_name_get bt_adapter_get_name failed: %d\n", ret);
        snprintf(name, sizeof(g_hbt_usb_hid_name), "%s", g_hbt_usb_hid_name);
    } else {
        snprintf(g_hbt_usb_hid_name, sizeof(g_hbt_usb_hid_name), "%s", name);
    }
    snprintf(name, sizeof(g_hbt_usb_hid_name), "%s", g_hbt_usb_hid_name);
    return 0;
}

static int hudi_bluetooth_hbt_usb_hid_peer_info_get(hudi_handle handle, unsigned char mac[6],
                                                    char *name, int name_len)
{
    bt_addr_t peer;
    char peer_str[BT_ADDR_STR_LEN];

    (void)handle;

    memset(&peer, 0, sizeof(peer));
    if (!_hbt_usb_hid_find_connected_peer(&peer)) {
        if (g_hbt_usb_hid_peer_valid)
            peer = g_hbt_usb_hid_peer_addr;
        else
            return -1;
    }

    if (mac)
        memcpy(mac, peer.addr, 6);

    if (name && name_len > 0)
        (void)_hbt_usb_hid_fill_peer_name(&peer, name, name_len);

    if (!g_hbt_usb_hid_peer_info_logged) {
        g_hbt_usb_hid_peer_info_logged = true;
        bt_addr_to_string(&peer, peer_str);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_peer_info: addr=%s name='%s'\n",
            peer_str, (name && name[0]) ? name : "");
    }

    return 0;
}

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#ifdef __HCRTOS__
static int hid_peer_name_cmd(int argc, char **argv)
{
    bt_addr_t peer;
    char peer_str[BT_ADDR_STR_LEN];
    int force = 0;
    int connected;

    if (argc > 1 && argv[1] &&
        (!strcmp(argv[1], "read") || !strcmp(argv[1], "get")))
        force = 1;

    memset(&peer, 0, sizeof(peer));
    connected = _hbt_usb_hid_find_connected_peer(&peer) ? 1 : 0;
    if (!connected) {
        if (g_hbt_usb_hid_peer_valid)
            peer = g_hbt_usb_hid_peer_addr;
        else {
            printf("hid_peer_name: no connected peer\n");
            return 0;
        }
    }

    bt_addr_to_string(&peer, peer_str);
    printf("hid_peer_name: connected=%d addr=%s name='%s' hid_status=%d\n",
        connected, peer_str,
        g_hbt_usb_hid_peer_name[0] ? g_hbt_usb_hid_peer_name : "",
        (int)g_hbt_usb_hid_status);

    if (force || !g_hbt_usb_hid_peer_name[0]) {
        if (force)
            g_hbt_usb_hid_peer_name[0] = '\0';
        g_hbt_usb_hid_peer_name_req = false;
        _hbt_usb_hid_request_peer_name_after_connect();
        printf("hid_peer_name: GAP name requested, wait then run hid_peer_name again\n");
    }

    return 0;
}

CONSOLE_CMD(hid_peer_name, NULL, hid_peer_name_cmd, CONSOLE_CMD_MODE_SELF,"get connected HID peer name [read]")
#endif
#endif

static int _hbt_usb_hid_rf_on_impl(hudi_handle handle)
{
    bt_ble_hid_config_t config = {
        .vid = 0x0001,
        .pid = 0x0001,
        .version = 0x0100,
        .device_subclass = 0,
    };
    hbt_usb_hid_descriptor_t desc = _hbt_usb_get_hid_descriptor(g_hbt_usb_hid_disc_type);
    uint8_t input_report_id;
    int ret;

    (void)handle;
    if (!_hbt_usb_transport_ble_enabled())
        return BT_STATUS_UNSUPPORTED;

    /* Match hbt_tests hudihid rf_on: force legacy ADV for dual before any advertiser register. */
    _hbt_usb_dual_force_legacy_adv_apply("hid_rf_on");

    _hbt_usb_apply_post_usb_reconnect_quiesce("hid_rf_on");
    if (!_hbt_usb_wait_adapter_enabled(5000)) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on: adapter not enabled yet\n");
        _hbt_usb_schedule_hid_adv_retry("hid_rf_on_adapter");
        return BT_STATUS_NOT_READY;
    }

    _hbt_usb_apply_ble_only_io_caps_with_retry("hid_rf_on");

    if (g_hbt_usb_hid_name[0] != '\0') {
        int name_ret = bt_adapter_set_name(g_hbt_usb_hid_name);
    }

    config.device_subclass = desc.subclass;
    input_report_id = _hbt_usb_hid_input_report_id_from_descriptor(g_hbt_usb_hid_disc_type, &desc);
    config.input_report_id = input_report_id;
    _hbt_usb_hid_apply_appearance_and_cod("hid_rf_on");
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: disc_type=%d effective=%d subclass=0x%02x input_report_id=0x%02x desc_len=%u\n",
        (int)g_hbt_usb_hid_disc_type, (int)_hbt_usb_hid_effective_disc_type(), config.device_subclass,
        (unsigned)input_report_id, (unsigned)desc.len);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: desc_pending=%d hid_inited=%d\n",
        (int)g_hbt_usb_hid_desc_pending, (int)g_hbt_usb_hid_inited);

    if (g_hbt_usb_hid_inited) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_rf_on: HID already inited, skip duplicate GATT service init\n");

        ret = bt_ble_hid_register_output_callback(_hudi_bluetooth_on_ble_hid_output_report);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on register output callback failed: %d\n", ret);
            return ret;
        }
        bt_hid_host_register_report_callback(_hudi_bluetooth_on_hid_host_report);

        if (g_hbt_usb_hid_desc_pending) {
            ret = _hbt_usb_hid_apply_descriptor(g_hbt_usb_hid_disc_type);
            if (ret != BT_STATUS_SUCCESS) {
                hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on update descriptor failed: %d\n", ret);
                return ret;
            }
            g_hbt_usb_hid_desc_pending = false;
            hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: pending descriptor applied\n");
        }

        {
            bt_ble_conn_callbacks_t conn_cb = {
                .on_conn_state_changed = _hudi_bluetooth_on_ble_conn_state_changed,
                .on_mtu_changed = _hudi_bluetooth_on_ble_mtu_changed,
                .on_phy_changed = NULL,
                .on_conn_params_changed = NULL,
            };
            int conn_ret = bt_ble_register_conn_callbacks(&conn_cb);
            hudi_log((conn_ret == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
                "hbt_usb hid_rf_on re-register conn callbacks: ret=%d conn_cb=%p mtu_cb=%p\n",
                conn_ret, _hudi_bluetooth_on_ble_conn_state_changed, _hudi_bluetooth_on_ble_mtu_changed);
        }

        _hbt_usb_hid_try_update_status_from_connections();
        ret = _hbt_usb_hid_start_ble_advertising_for_hid(g_hbt_usb_hid_disc_type);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: restart advertising ret=%d\n", ret);
        if (ret != BT_STATUS_SUCCESS)
            _hbt_usb_schedule_hid_adv_retry("hid_rf_on_restart");
        return ret;
    }

    _hudi_bluetooth_hbt_usb_ensure_gatt_server_app_registered();
    if (!g_hbt_usb_gatt_server_app_registered) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb hid_rf_on: GATT server app not registered, skip bt_ble_hid_init\n");
        return -1;
    }

    ret = bt_ble_hid_reset();
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on bt_ble_hid_reset failed: %d\n", ret);
    }

    ret = bt_ble_hid_set_report_descriptor(desc.data, desc.len);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb hid_rf_on pre-set descriptor failed: %d\n", ret);
        return ret;
    }
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: descriptor pre-set before init len=%u\n",
        (unsigned)desc.len);

    ret = bt_ble_hid_init(&config);
    if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb hid_rf_on bt_ble_hid_init failed: %d\n", ret);
        return ret;
    }

    ret = bt_ble_hid_register_output_callback(_hudi_bluetooth_on_ble_hid_output_report);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on register output callback failed: %d\n", ret);
        return ret;
    }
    bt_hid_host_register_report_callback(_hudi_bluetooth_on_hid_host_report);
    ret = _hbt_usb_hid_start_ble_advertising_for_hid(g_hbt_usb_hid_disc_type);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on: start advertising failed: %d\n", ret);
        _hbt_usb_schedule_hid_adv_retry("hid_rf_on_start");
        return ret;
    }
    {
        bt_ble_conn_callbacks_t conn_cb = {
            .on_conn_state_changed = _hudi_bluetooth_on_ble_conn_state_changed,
            .on_mtu_changed = _hudi_bluetooth_on_ble_mtu_changed,
            .on_phy_changed = NULL,
            .on_conn_params_changed = NULL,
        };
        int conn_ret = bt_ble_register_conn_callbacks(&conn_cb);
        hudi_log((conn_ret == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
            "hbt_usb hid_rf_on re-register conn callbacks: ret=%d conn_cb=%p mtu_cb=%p\n",
            conn_ret, _hudi_bluetooth_on_ble_conn_state_changed, _hudi_bluetooth_on_ble_mtu_changed);
    }

    ret = _hbt_usb_hid_apply_descriptor(g_hbt_usb_hid_disc_type);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_on set descriptor failed: %d\n", ret);
        return ret;
    }
    g_hbt_usb_hid_desc_pending = false;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on: descriptor applied, pending cleared\n");

    g_hbt_usb_hid_inited = true;
    /* main.c hudihid rf_on: arm Classic defer-by-HID window for dual coexist */
    if (_hbt_usb_transport_classic_enabled()) {
        g_hbt_usb_classic_profile_connect_deferred = true;
        g_hbt_usb_classic_profile_connect_deferred_by_hid = true;
        g_hbt_usb_hid_classic_resume_pending = false;
        g_hbt_usb_hid_ble_activity_resume_triggered = false;
    }
    _hbt_usb_hid_try_update_status_from_connections();
    return 0;
}

#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
static void _hbt_usb_ble_hid_defer_abort_locked(void)
{
    g_hbt_usb_hid_rf_defer_pending = false;
    g_hbt_usb_hid_rf_defer_classic_gate = false;
    g_hbt_usb_hid_rf_defer_fallback_started = false;
    g_hbt_usb_hid_rf_defer_run_nonce++;
    g_hbt_usb_hid_rf_defer_fallback_gen++;
    g_hbt_usb_hid_rf_defer_impl_running = false;
    g_hbt_usb_hid_rf_defer_paired_reconnect = false;
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT && HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    _hbt_usb_ble_hid_autoreconnect_audio_cancel_locked();
    g_hbt_usb_autoreconnect_cycle_active = false;
#endif
}

static void *_hbt_usb_ble_hid_defer_fallback_thread(void *arg)
{
    unsigned my_gen = (unsigned)(uintptr_t)arg;

    usleep(HUDI_HBT_USB_BLE_HID_CLASSIC_FALLBACK_US);
    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    if (my_gen != g_hbt_usb_hid_rf_defer_fallback_gen || !g_hbt_usb_hid_rf_defer_pending ||
        g_hbt_usb_hid_inited) {
        g_hbt_usb_hid_rf_defer_fallback_started = false;
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        return NULL;
    }
    if (g_hbt_usb_hid_rf_defer_paired_reconnect && g_hbt_usb_autoreconnect_cycle_active) {
        g_hbt_usb_hid_rf_defer_fallback_started = false;
        _hbt_usb_ble_hid_defer_maybe_start_fallback_watchdog_locked();
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: BLE HID defer fallback waits for auto-reconnect cycle to finish\n");
        return NULL;
    }
    g_hbt_usb_hid_rf_defer_fallback_started = false;
    g_hbt_usb_hid_rf_defer_classic_gate = true;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: BLE HID defer fallback elapsed, opening classic gate\n");
    _hbt_usb_ble_hid_defer_try_run_after_delay();
    return NULL;
}

static void _hbt_usb_ble_hid_defer_maybe_start_fallback_watchdog_locked(void)
{
    pthread_t tid;
    unsigned fg;
    int e;

    if (g_hbt_usb_hid_rf_defer_fallback_started || !g_hbt_usb_hid_rf_defer_pending || g_hbt_usb_hid_inited)
        return;
    g_hbt_usb_hid_rf_defer_fallback_started = true;
    g_hbt_usb_hid_rf_defer_fallback_gen++;
    fg = g_hbt_usb_hid_rf_defer_fallback_gen;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    e = pthread_create(&tid, NULL, _hbt_usb_ble_hid_defer_fallback_thread, (void *)(uintptr_t)fg);
    if (e != 0) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb: BLE HID defer fallback pthread_create failed %d\n", e);
        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        g_hbt_usb_hid_rf_defer_fallback_started = false;
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        return;
    }
    (void)pthread_detach(tid);
    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
}

static void *_hbt_usb_ble_hid_defer_delay_thread(void *arg)
{
    unsigned my_nonce = (unsigned)(uintptr_t)arg;
    int r;

    usleep(HUDI_HBT_USB_BLE_HID_AFTER_CLASSIC_DELAY_US);

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    if (my_nonce != g_hbt_usb_hid_rf_defer_run_nonce) {
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        return NULL;
    }
    if (!g_hbt_usb_hid_rf_defer_pending || g_hbt_usb_hid_inited || !g_hbt_usb_hid_rf_defer_classic_gate ||
        !g_bt_usb_ctx.inst) {
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        return NULL;
    }
    if (g_hbt_usb_hid_rf_defer_impl_running) {
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        return NULL;
    }
    g_hbt_usb_hid_rf_defer_impl_running = true;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    r = _hbt_usb_hid_rf_on_impl((hudi_handle)g_bt_usb_ctx.inst);

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    g_hbt_usb_hid_rf_defer_impl_running = false;
    if (r == 0) {
        g_hbt_usb_hid_rf_defer_pending = false;
        g_hbt_usb_hid_rf_defer_paired_reconnect = false;
    }
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    if (r == 0) {
        _hudi_bluetooth_notify(HUDI_BLUETOOTH_EVT_HID_BLE_SERVICE_READY, NULL);
    } else {
        hudi_log(HUDI_LL_WARNING, "hbt_usb: deferred hid_rf_on_impl failed ret=%d (pending retained)\n", r);
    }

    return NULL;
}

static void _hbt_usb_ble_hid_defer_try_run_after_delay(void)
{
    pthread_t tid;
    unsigned n;
    int e;

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    if (!g_hbt_usb_hid_rf_defer_pending || g_hbt_usb_hid_inited)
        goto out_unlock;
    if (!g_hbt_usb_hid_rf_defer_classic_gate)
        goto out_unlock;
    if (g_hbt_usb_hid_rf_defer_impl_running)
        goto out_unlock;

    g_hbt_usb_hid_rf_defer_run_nonce++;
    n = g_hbt_usb_hid_rf_defer_run_nonce;
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    e = pthread_create(&tid, NULL, _hbt_usb_ble_hid_defer_delay_thread, (void *)(uintptr_t)n);
    if (e != 0) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb: BLE HID defer delay pthread_create failed %d\n", e);
        return;
    }
    (void)pthread_detach(tid);
    return;

out_unlock:
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
}

static void _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid(void)
{
    bool restore_dual_adv = false;

    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    g_hbt_usb_hid_rf_defer_classic_gate = true;
    /*
     * Dual: hid_rf_on already inited HID (no defer); AR may have quiesced ADV.
     * Restore connectable ADV only when LE is idle. Never restart ADV during an
     * active GATT/SMP window (pairing_complete CTKD + Classic ACL races).
     */
    if (_hbt_usb_ble_adv_dual_mode() && g_hbt_usb_hid_inited && !g_hbt_usb_hid_rf_defer_pending) {
        if (g_hbt_usb_hid_ble_gatt_active || g_hbt_usb_hid_adv_paused_for_connection) {
        } else {
            restore_dual_adv = true;
        }
    }
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);

    if (restore_dual_adv) {
        int r = _hbt_usb_hid_start_ble_advertising_for_hid(g_hbt_usb_hid_disc_type);

        return;
    }
    _hbt_usb_ble_hid_defer_try_run_after_delay();
}

static void _hbt_usb_ble_hid_defer_abort(void)
{
    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    _hbt_usb_ble_hid_defer_abort_locked();
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
}
#else /* !HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC */
static void _hbt_usb_ble_hid_mark_classic_window_for_deferred_hid(void)
{
}

static void _hbt_usb_ble_hid_defer_abort(void)
{
}

static void _hbt_usb_ble_hid_defer_try_run_after_delay(void)
{
}
#endif /* HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC */

static int hudi_bluetooth_hbt_usb_hid_rf_on(hudi_handle handle)
{
    int ret;

    //return 0;
    if (!_hbt_usb_transport_ble_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on ignored in %s mode\n",
            _hbt_usb_transport_mode_name());
        return BT_STATUS_UNSUPPORTED;
    }
    if (g_hbt_usb_deattach_in_progress) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on ignored during USB detach\n");
        return BT_STATUS_UNSUPPORTED;
    }

#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
    /*
     * Dual/coexist: do not defer hid_rf_on ?? iPhone needs BLE HID ADV during discover
     * (parity with hbt_tests classic_keep+dual_flags+rf_on). BLE-only never arms this
     * policy; Classic-only never reaches hid_rf_on.
     */
    if (g_hbt_usb_hid_rf_defer_paired_reconnect &&
        g_hbt_usb_hid_rf_on_force_count == 0 && !g_hbt_usb_hid_inited &&
        !g_hbt_usb_hid_rf_defer_classic_gate && !_hbt_usb_ble_adv_dual_mode()) {
        g_hbt_usb_hid_rf_defer_pending = true;
        _hbt_usb_ble_hid_defer_maybe_start_fallback_watchdog_locked();
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_rf_on: BLE HID deferred for paired reconnect (Classic/audio window first)\n");
        return HUDI_BLUETOOTH_HID_RF_ON_DEFERRED;
    }
    if (g_hbt_usb_hid_rf_defer_paired_reconnect && _hbt_usb_ble_adv_dual_mode()) {
        g_hbt_usb_hid_rf_defer_paired_reconnect = false;
        g_hbt_usb_hid_rf_defer_pending = false;
    } else {
        g_hbt_usb_hid_rf_defer_pending = false;
    }
    pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
#endif
    ret = _hbt_usb_hid_rf_on_impl(handle);
#if HUDI_HBT_USB_DEFER_BLE_HID_AFTER_CLASSIC
    if (ret == 0) {
        pthread_mutex_lock(&g_hbt_usb_hid_defer_mtx);
        g_hbt_usb_hid_rf_defer_paired_reconnect = false;
        pthread_mutex_unlock(&g_hbt_usb_hid_defer_mtx);
    }
#endif
    return ret;
}

int hudi_bluetooth_hbt_usb_hid_rf_on_ex(hudi_handle handle)
{
    if (!_hbt_usb_transport_ble_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_rf_on_ex ignored in %s mode\n",
            _hbt_usb_transport_mode_name());
        return BT_STATUS_UNSUPPORTED;
    }

    return _hbt_usb_hid_rf_on_impl(handle);
}

int hudi_bluetooth_hbt_usb_autoreconnect_saved_clear(void)
{
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    char path[256];

    g_hbt_usb_autoreconnect_count = 0;
    memset(g_hbt_usb_autoreconnect_list, 0, sizeof(g_hbt_usb_autoreconnect_list));

    _hbt_usb_get_autoreconnect_path(path, sizeof(path), HUDI_HBT_USB_AUTORECONNECT_LIST_FILE);
    if (unlink(path) != 0 && errno != ENOENT)
        hudi_log(HUDI_LL_WARNING, "hbt_usb: Auto-reconnect [CLEAR] unlink %s errno=%d\n", path, errno);
    _hbt_usb_get_autoreconnect_path(path, sizeof(path), HUDI_HBT_USB_AUTORECONNECT_LEGACY_FILE);
    if (unlink(path) != 0 && errno != ENOENT)
        hudi_log(HUDI_LL_WARNING, "hbt_usb: Auto-reconnect [CLEAR] unlink %s errno=%d\n", path, errno);

    hudi_log(HUDI_LL_NOTICE,
        "hbt_usb: Auto-reconnect [CLEAR] RAM list cleared; saved files removed (if present)\n");
    return 0;
#else
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: Auto-reconnect [CLEAR] not built (HUDI_HBT_USB_ENABLE_AUTORECONNECT=0)\n");
    return -1;
#endif
}

int hudi_bluetooth_hbt_usb_single_bond_set(int enable)
{
    g_hbt_usb_single_bond_enabled = (enable != 0);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: single-bond policy set to %d\n",
        g_hbt_usb_single_bond_enabled ? 1 : 0);
    if (g_hbt_usb_single_bond_enabled && g_bt_usb_ctx.adapter_enabled)
        _hbt_usb_enforce_single_bond(NULL, "runtime_enable");
    return 0;
}

int hudi_bluetooth_hbt_usb_single_bond_get(int *enable)
{
    if (!enable)
        return -1;
    *enable = g_hbt_usb_single_bond_enabled ? 1 : 0;
    return 0;
}

static int hudi_bluetooth_hbt_usb_hid_rf_off(hudi_handle handle)
{
    bt_addr_t peer_addr;
    bool has_peer = false;
    int ret = BT_STATUS_SUCCESS;

    if (!_hbt_usb_transport_ble_enabled()) {
        _hbt_usb_ble_hid_defer_abort();
        g_hbt_usb_hid_inited = false;
        g_hbt_usb_hid_desc_pending = true;
        g_hbt_usb_hid_peer_valid = false;
        _hbt_usb_hid_reset_adv_lifecycle_state();
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
        return BT_STATUS_DONE;
    }

    _hbt_usb_ble_hid_defer_abort();

    (void)handle;
    has_peer = _hbt_usb_hid_find_connected_peer(&peer_addr);
    if (has_peer) {
        ret = bt_ble_disconnect(&peer_addr);
        if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE && ret != BT_STATUS_PENDING) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb hid_rf_off bt_ble_disconnect failed: %d\n", ret);
        }
    }

    bt_ble_hid_register_output_callback(NULL);
    bt_hid_host_register_report_callback(NULL);
    g_hbt_usb_hid_inited = false;
    g_hbt_usb_hid_desc_pending = true;
    g_hbt_usb_hid_peer_valid = false;
    _hbt_usb_hid_reset_adv_lifecycle_state();
    (void)bt_ble_stop_advertising();
    _hbt_usb_dual_force_legacy_adv_restore("hid_rf_off");
    _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
    return ret;
}

static int hudi_bluetooth_hbt_usb_hid_device_status_get(hudi_handle handle, hudi_bluetooth_hid_device_status_e *sta)
{
    bt_addr_t peer_addr;
    bt_ble_conn_status_t list[8];
    uint8_t count = (uint8_t)(sizeof(list) / sizeof(list[0]));
    int list_ret;
    uint8_t i;
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;

    (void)handle;

    if (!sta)
        return -1;

    if (!_hbt_usb_transport_ble_enabled()) {
        g_hbt_usb_hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
        if (inst && inst->module)
            inst->module->hid_status = g_hbt_usb_hid_status;
        *sta = g_hbt_usb_hid_status;
        return 0;
    }

    list_ret = bt_ble_get_all_connections(list, &count);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_status_get: bt_ble_get_all_connections ret=%d count=%u\n",
        list_ret, (unsigned)count);
    if (list_ret == BT_STATUS_SUCCESS && count > 0) {
        for (i = 0; i < count; ++i) {
            char addr_str[BT_ADDR_STR_LEN];
            bt_addr_to_string(&list[i].peer_addr, addr_str);
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb hid_status_get: conn[%u] addr=%s state=%d handle=%u reason=%u\n",
                (unsigned)i, addr_str, (int)list[i].state,
                (unsigned)list[i].conn_handle, (unsigned)list[i].disconnect_reason);
        }
    }

    if (_hbt_usb_hid_find_connected_peer(&peer_addr)) {
        _hbt_usb_hid_mark_peer(&peer_addr);
        g_hbt_usb_hid_status = HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED;
    } else {
        g_hbt_usb_hid_peer_valid = false;
        g_hbt_usb_hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
    }
    if (inst && inst->module)
        inst->module->hid_status = g_hbt_usb_hid_status;
    *sta = g_hbt_usb_hid_status;
    return 0;
}

static int hudi_bluetooth_hbt_usb_hid_device_delete(hudi_handle handle)
{
    bt_addr_t peer_addr;
    bool has_peer = false;
    int ret = BT_STATUS_SUCCESS;
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
    const bt_addr_t *purge_addr = NULL;
#else
    int del_ret = BT_STATUS_BOND_NOT_FOUND;
#endif

    (void)handle;
    if (!_hbt_usb_transport_ble_enabled()) {
        g_hbt_usb_hid_peer_valid = false;
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
        g_hbt_usb_hid_peer_name[0] = '\0';
        g_hbt_usb_hid_peer_name_req = false;
#endif
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
        return BT_STATUS_DONE;
    }

    has_peer = _hbt_usb_hid_find_connected_peer(&peer_addr);
#if HUDI_HBT_USB_HID_UNPAIR_WIPE_ON_DELETE
    if (has_peer) {
        char addr_str[BT_ADDR_STR_LEN];

        ret = bt_ble_disconnect(&peer_addr);
        if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE && ret != BT_STATUS_PENDING) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb hid_device_delete bt_ble_disconnect failed: %d\n", ret);
        }
        g_hbt_usb_hid_unpair_pending = true;
        g_hbt_usb_hid_unpair_addr = peer_addr;
        _hbt_usb_hid_mark_disconnected_peer(&peer_addr);
        bt_addr_to_string(&peer_addr, addr_str);
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb hid_device_delete: disconnect %s, wipe bond after ACL down\n", addr_str);
    } else if (g_hbt_usb_hid_unpair_pending) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb hid_device_delete: unpair already pending\n");
    } else if (g_bt_usb_ctx.ever_connected) {
        purge_addr = &g_bt_usb_ctx.last_peer;
        _hbt_usb_hid_wipe_bonds_for_unpair(purge_addr, "hid_device_delete_idle");
    } else {
        _hbt_usb_hid_wipe_bonds_for_unpair(NULL, "hid_device_delete_idle");
    }

    g_hbt_usb_hid_peer_valid = false;
    g_hbt_usb_hid_peer_name[0] = '\0';
    g_hbt_usb_hid_peer_name_req = false;
    _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
    return (ret == BT_STATUS_SUCCESS || ret == BT_STATUS_DONE || ret == BT_STATUS_PENDING) ? 0 : ret;
#else
    if (has_peer) {
        ret = bt_ble_disconnect(&peer_addr);
        if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE && ret != BT_STATUS_PENDING) {
            hudi_log(HUDI_LL_WARNING, "hbt_usb hid_device_delete bt_ble_disconnect failed: %d\n", ret);
        }
        del_ret = bt_device_delete_bonded_device(&peer_addr);
    } else if (g_bt_usb_ctx.ever_connected) {
        del_ret = bt_device_delete_bonded_device(&g_bt_usb_ctx.last_peer);
    }

    if (del_ret != BT_STATUS_SUCCESS && del_ret != BT_STATUS_BOND_NOT_FOUND) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hid_device_delete delete_bonded_device failed: %d\n", del_ret);
        return del_ret;
    }

    g_hbt_usb_hid_peer_valid = false;
    _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
    return (ret == BT_STATUS_SUCCESS || ret == BT_STATUS_DONE || ret == BT_STATUS_PENDING) ? 0 : ret;
#endif
}

static int hudi_bluetooth_hbt_usb_hid_device_battery_level_get(hudi_handle handle, int *value)
{
    (void)handle;

    if (!value)
        return -1;
    *value = -1;
    return BT_STATUS_UNSUPPORTED;
}

static int hudi_bluetooth_hbt_usb_hid_device_disconnect(hudi_handle handle)
{
    bt_addr_t peer_addr;
    bool has_peer = false;
    int ret;

    (void)handle;
    if (!_hbt_usb_transport_ble_enabled()) {
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
        return BT_STATUS_DONE;
    }

    has_peer = _hbt_usb_hid_find_connected_peer(&peer_addr);
    if (!has_peer) {
        _hbt_usb_request_hid_status_notify_async(HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED);
        return BT_STATUS_DONE;
    }

    ret = bt_ble_disconnect(&peer_addr);
    if (ret == BT_STATUS_SUCCESS || ret == BT_STATUS_DONE || ret == BT_STATUS_PENDING) {
        _hbt_usb_hid_mark_disconnected_peer(&peer_addr);
        _hbt_usb_hid_try_update_status_from_connections();
        return 0;
    }
    hudi_log(HUDI_LL_WARNING, "hbt_usb hid_device_disconnect bt_ble_disconnect failed: %d\n", ret);
    return ret;
}

static int hudi_bluetooth_hbt_usb_rf_on(hudi_handle handle)
{
    bool already_on = false;
    int ret;
    int is_st;

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on enter handle=%p mode=%s\n",
        handle, _hbt_usb_transport_mode_name());

    is_st = bt_adapter_is_enabled(&already_on);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on bt_adapter_is_enabled st=%d already_on=%d\n", is_st,
        (int)already_on);

    if (is_st == BT_STATUS_SUCCESS && already_on) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on path adapter already ON -> rf_apply(0)\n");
        _hbt_usb_ble_only_compat_policy_apply("rf_on_already_on");
        _hudi_bluetooth_hbt_usb_force_ble_only_io_caps("rf_on_already_on");
        if (!_hbt_usb_transport_classic_enabled()) {
            uint32_t cod = 0xffffffffU;
            int cod_st = bt_adapter_set_cod(0x000000);
            int cod_get_st = bt_adapter_get_cod(&cod);
            hudi_log((cod_st == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
                "hbt_usb rf_on: BLE-only force CoD=0x000000 ret=%d readback_ret=%d cod=0x%06x\n",
                cod_st, cod_get_st, (unsigned)(cod & 0xFFFFFFU));
            (void)bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
        }
        if (_hbt_usb_transport_classic_enabled())
            _hudi_bluetooth_hbt_usb_rf_apply_cod_profiles_scan(0);
        else
            hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on skip Classic rf_apply in %s mode\n",
                _hbt_usb_transport_mode_name());
        if (_hbt_usb_transport_ble_enabled() && !g_hbt_usb_hid_inited)
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb trace: rf_on leaves BLE HID off until upper hid_disc_set/hid_rf_on (disc_type=%d)\n",
                (int)g_hbt_usb_hid_disc_type);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on exit OK (already ON)\n");
        return BT_STATUS_SUCCESS;
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on call bt_adapter_enable()\n");
    _hbt_usb_ble_only_apply_public_addr_for_pairing("rf_on_pre_enable");
    ret = bt_adapter_enable();
    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on bt_adapter_enable ret=%d\n", ret);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on exit (enable failed)\n");
        return ret;
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on -> rf_apply_cod_profiles_scan(wait_ms=%d)\n",
        HUDI_HBT_USB_RF_ON_ADAPTER_WAIT_MS);

    _hbt_usb_ble_only_compat_policy_apply("rf_on_post_enable");
    _hudi_bluetooth_hbt_usb_force_ble_only_io_caps("rf_on_post_enable");
    if (!_hbt_usb_transport_classic_enabled()) {
        uint32_t cod = 0xffffffffU;
        int cod_st = bt_adapter_set_cod(0x000000);
        int cod_get_st = bt_adapter_get_cod(&cod);
        hudi_log((cod_st == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
            "hbt_usb rf_on: BLE-only force CoD=0x000000 ret=%d readback_ret=%d cod=0x%06x\n",
            cod_st, cod_get_st, (unsigned)(cod & 0xFFFFFFU));
        (void)bt_adapter_set_scan_mode(BT_SCAN_MODE_NONE);
    }
    
    if (_hbt_usb_transport_classic_enabled())
        _hudi_bluetooth_hbt_usb_rf_apply_cod_profiles_scan(HUDI_HBT_USB_RF_ON_ADAPTER_WAIT_MS);
    else
        hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on skip Classic rf_apply in %s mode\n",
            _hbt_usb_transport_mode_name());

    if (_hbt_usb_transport_ble_enabled() && !g_hbt_usb_hid_inited)
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace: rf_on leaves BLE HID off until upper hid_disc_set/hid_rf_on (disc_type=%d)\n",
            (int)g_hbt_usb_hid_disc_type);

    hudi_log(HUDI_LL_NOTICE, "hbt_usb trace: rf_on exit OK ret=%d\n", ret);
    return ret;
}

static int hudi_bluetooth_hbt_usb_rf_off(hudi_handle handle)
{
    (void)handle;
    _hbt_usb_dual_force_legacy_adv_restore("rf_off");
    _hbt_usb_ble_only_compat_policy_restore("rf_off");
    return bt_adapter_disable();
}

int hudi_bluetooth_hbt_usb_deattach(hudi_handle handle)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    bt_ble_conn_callbacks_t empty_conn_cb = { 0 };
    bool enabled = false;

    if (!inst || !inst->inited) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb deattach: invalid handle\n");
        return -1;
    }

    hudi_log(HUDI_LL_NOTICE, "hbt_usb deattach: start quit flow\n");
    g_hbt_usb_deattach_in_progress = true;
    bt_stack_set_usb_transport_fast_teardown(1);

    /*
     * Keep the normal advertising stop path before transport-abort changes local
     * state. abort_pending_ops() clears s_advertising to wake blocked start paths;
     * doing that first makes wait_ble_adv_idle skip bt_ble_stop_advertising().
     */
    _hudi_bluetooth_hbt_usb_wait_ble_adv_idle_for_quit();
    bt_ble_advertising_abort_pending_ops();
    bt_hci_request_reader_exit("usb_deattach_enter");

    (void)bt_hid_host_register_report_callback(NULL);
    (void)bt_ble_hid_register_output_callback(NULL);
    (void)bt_device_register_callbacks(NULL);
    (void)bt_classic_register_pairing_callbacks(NULL);
    (void)bt_ble_register_pairing_callbacks(NULL);
    (void)bt_ble_register_conn_callbacks(&empty_conn_cb);
    (void)bt_ble_gatt_register_server_callbacks(NULL);

    if (g_hbt_usb_gatt_server_app_registered) {
        (void)bt_ble_gatt_deregister_server_app();
        g_hbt_usb_gatt_server_app_registered = false;
    }

    (void)bt_a2dp_cleanup();
    (void)bt_a2dp_src_cleanup();
    (void)bt_hfp_client_cleanup();
    (void)bt_avrcp_cleanup();
    hudi_bluetooth_hbt_usb_audio_cleanup();

    if (bt_adapter_is_enabled(&enabled) == BT_STATUS_SUCCESS && enabled) {
        (void)bt_adapter_disable();
        _hudi_bluetooth_hbt_usb_wait_adapter_off_for_quit();
    }
    (void)bt_adapter_deinit();

    _hudi_bluetooth_hbt_usb_reset_runtime_flags_on_deattach();
    if (inst->module) {
        inst->module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
        inst->module->hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
    }
    g_bt_usb_ctx.inst = NULL;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb deattach: done\n");
    g_hbt_usb_deattach_in_progress = false;
    bt_stack_set_usb_transport_fast_teardown(0);
    return 0;
}

static int hudi_bluetooth_hbt_usb_scan_async(hudi_handle handle)
{
    (void)handle;
    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb scan_async ignored in %s mode\n",
            _hbt_usb_transport_mode_name());
        return BT_STATUS_UNSUPPORTED;
    }
    return bt_device_start_discovery();
}

static int hudi_bluetooth_hbt_usb_scan_abort(hudi_handle handle)
{
    (void)handle;
    if (!_hbt_usb_transport_classic_enabled())
        return BT_STATUS_DONE;
    return bt_device_cancel_discovery();
}

static int hudi_bluetooth_hbt_usb_connect(hudi_handle handle, char *device_mac)
{
    bt_addr_t addr = { 0 };
    bt_addr_t canonical;
    (void)handle;
    if (!_hbt_usb_transport_classic_enabled()) {
        hudi_log(HUDI_LL_NOTICE, "hbt_usb connect ignored in %s mode\n",
            _hbt_usb_transport_mode_name());
        return BT_STATUS_UNSUPPORTED;
    }
    if (_hudi_bluetooth_parse_mac(device_mac, &addr) != 0)
        return -1;
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    g_hbt_usb_outgoing_connection = true;
    if (!_hbt_usb_store_canonical_classic_addr(&g_hbt_usb_outgoing_addr, &addr, "manual_connect_outgoing_addr"))
        g_hbt_usb_outgoing_addr = addr;
#endif
    g_hbt_usb_connect_pairing_pending = true;
    if (_hbt_usb_try_resolve_canonical_classic_addr(&addr, &canonical))
        g_hbt_usb_connect_pairing_addr = canonical;
    else
        g_hbt_usb_connect_pairing_addr = addr;
    return bt_device_connect(&addr);
}

static int hudi_bluetooth_hbt_usb_disconnect(hudi_handle handle)
{
    (void)handle;
    if (!_hbt_usb_transport_classic_enabled())
        return BT_STATUS_UNSUPPORTED;
    if (!g_bt_usb_ctx.ever_connected)
        return -1;
    return bt_device_disconnect(&g_bt_usb_ctx.last_peer);
}

static int hudi_bluetooth_hbt_usb_reconnect(hudi_handle handle)
{
    (void)handle;
    if (!_hbt_usb_transport_classic_enabled())
        return BT_STATUS_UNSUPPORTED;
    if (!g_bt_usb_ctx.ever_connected)
        return -1;
#if HUDI_HBT_USB_ENABLE_AUTORECONNECT
    g_hbt_usb_outgoing_connection = true;
    g_hbt_usb_outgoing_addr = g_bt_usb_ctx.last_peer;
#endif
    g_hbt_usb_connect_pairing_pending = true;
    g_hbt_usb_connect_pairing_addr = g_bt_usb_ctx.last_peer;
    return bt_device_connect(&g_bt_usb_ctx.last_peer);
}

static int hudi_bluetooth_hbt_usb_status_get(hudi_handle handle, hudi_bluetooth_status_e *sta)
{
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    bool enabled = false;
    int ret = bt_adapter_is_enabled(&enabled);
    if (ret != BT_STATUS_SUCCESS)
        return ret;

    if (!enabled) {
        inst->module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
    } else if (inst->module->status != HUDI_BLUETOOTH_STATUS_CONNECTED) {
        inst->module->status = HUDI_BLUETOOTH_STATUS_ACTIVE;
    }

    *sta = inst->module->status;
    return 0;
}


static hudi_bluetooth_pbap_item_type_e _hbt_usb_pbap_map_item_type(bt_pbap_item_type_t type)
{
    switch (type) {
    case BT_PBAP_ITEM_TYPE_NAME:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME;
    case BT_PBAP_ITEM_TYPE_DIAL:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_DIAL;
    case BT_PBAP_ITEM_TYPE_ANSWERED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_ANSWERED;
    case BT_PBAP_ITEM_TYPE_MISSED:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_MISSED;
    default:
        return HUDI_BLUETOOTH_PBAP_ITEM_TYPE_NAME;
    }
}

static void _hbt_usb_pbap_item_cb(const bt_addr_t *addr, const bt_pbap_item_t *item, void *user_data)
{
    hudi_bluetooth_pbap_list_t *list = (hudi_bluetooth_pbap_list_t *)user_data;
    (void)addr;

    if (!list || !item)
        return;
    HUDI_BLUETOOTH_PBAP_LIST_PUSH(list, {
        .type = _hbt_usb_pbap_map_item_type(item->type),
        .name_len = item->name_len,
        .name = item->name ? item->name : "",
        .phone_num_len = item->phone_num_len,
        .phone_num = item->phone_num ? item->phone_num : "",
        .date_len = item->date_len,
        .date = item->date ? item->date : "",
    });
}

static int _hbt_usb_pbap_prepare_peer(bt_addr_t *peer)
{
    bool enabled = false;
    bool connected = false;
    int ret;

    if (!_hbt_usb_transport_classic_enabled())
        return BT_STATUS_UNSUPPORTED;
    if (g_hbt_usb_deattach_in_progress || !g_bt_usb_ctx.inst)
        return BT_STATUS_NOT_READY;
    ret = bt_adapter_is_enabled(&enabled);
    if (ret != BT_STATUS_SUCCESS || !enabled)
        return ret != BT_STATUS_SUCCESS ? ret : BT_STATUS_NOT_READY;
    if (!_hbt_usb_bt_addr_is_nonzero(&g_bt_usb_ctx.last_peer))
        return BT_STATUS_NOT_READY;
    ret = bt_device_is_connected(&g_bt_usb_ctx.last_peer, &connected);
    if (ret != BT_STATUS_SUCCESS || !connected)
        return ret != BT_STATUS_SUCCESS ? ret : BT_STATUS_NOT_READY;
    *peer = g_bt_usb_ctx.last_peer;
    return BT_STATUS_SUCCESS;
}

static int hudi_bluetooth_hbt_usb_pbap_name_get(hudi_handle handle, hudi_bluetooth_pbap_list_t *list)
{
    bt_addr_t peer;
    int ret;
    (void)handle;

    if (!list)
        return BT_STATUS_PARM_INVALID;
    ret = _hbt_usb_pbap_prepare_peer(&peer);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb pbap phonebook: peer not ready ret=%d\n", ret);
        return ret;
    }
    ret = bt_pbap_pull_phonebook(&peer, _hbt_usb_pbap_item_cb, list, HUDI_HBT_USB_PBAP_TIMEOUT_MS);
    hudi_log((ret == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_ERROR,
        "hbt_usb pbap phonebook done ret=%d count=%zu\n", ret, list->count);
    return ret;
}

static int hudi_bluetooth_hbt_usb_pbap_part_get(hudi_handle handle, hudi_bluetooth_pbap_list_t *list)
{
    bt_addr_t peer;
    int ret;
    (void)handle;

    if (!list)
        return BT_STATUS_PARM_INVALID;
    ret = _hbt_usb_pbap_prepare_peer(&peer);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb pbap call history: peer not ready ret=%d\n", ret);
        return ret;
    }
    ret = bt_pbap_pull_call_history(&peer, _hbt_usb_pbap_item_cb, list, HUDI_HBT_USB_PBAP_TIMEOUT_MS);
    hudi_log((ret == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_ERROR,
        "hbt_usb pbap call history done ret=%d count=%zu\n", ret, list->count);
    return ret;
}
static int hudi_bluetooth_hbt_usb_localname_set(hudi_handle handle, char *name)
{
    int ret;
    (void)handle;

    hudi_log(HUDI_LL_NOTICE, "hbt_usb: set adapter name \"%s\"\n", name ? name : "(null)");
    ret = bt_adapter_set_name(name);
    if (ret != BT_STATUS_SUCCESS)
        hudi_log(HUDI_LL_WARNING, "hbt_usb: bt_adapter_set_name failed, ret=%d\n", ret);
    return ret;
}

static int hudi_bluetooth_hbt_usb_localname_get(hudi_handle handle, char *name)
{
    (void)handle;
    return bt_adapter_get_name(name, BLUETOOTH_LOCAL_NAME_LEN);
}

static int hudi_bluetooth_hbt_usb_mac_addr_get(hudi_handle handle, char *mac_addr)
{
    bt_addr_t addr = { 0 };
    int ret = 0;
    (void)handle;
    ret = bt_adapter_get_address(&addr);
    if (ret != BT_STATUS_SUCCESS)
        return ret;
    memcpy(mac_addr, addr.addr, 6);
    return 0;
}

/*
 * HBT app_api has no dedicated controller FW string; expose a stable tag plus BD_ADDR
 * (same source as mac_addr_get) for HSVC / UI (32-byte buffer convention).
 */
static int hudi_bluetooth_hbt_usb_firmware_ver_get(hudi_handle handle, char *version)
{
    bt_addr_t addr = { 0 };
    int ret;
    (void)handle;

    if (!version)
        return -1;

    ret = bt_adapter_get_address(&addr);
    if (ret != BT_STATUS_SUCCESS) {
        (void)snprintf(version, HUDI_HBT_USB_FIRMWARE_VER_OUT, "HBT_USB");
        return ret;
    }

    (void)snprintf(version, HUDI_HBT_USB_FIRMWARE_VER_OUT, "HBT_USB %02X:%02X:%02X:%02X:%02X:%02X",
        (unsigned)addr.addr[0], (unsigned)addr.addr[1], (unsigned)addr.addr[2],
        (unsigned)addr.addr[3], (unsigned)addr.addr[4], (unsigned)addr.addr[5]);
    version[HUDI_HBT_USB_FIRMWARE_VER_OUT - 1] = '\0';
    return 0;
}

static int hudi_bluetooth_hbt_usb_music_play_ctrl(hudi_handle handle, hudi_bluetooth_music_ctrl_e ctrl)
{
    (void)handle;

    switch (ctrl) {
    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_PREV:
        return bt_avrcp_previous();
    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_NEXT:
        return bt_avrcp_next();
    case HUDI_BLUETOOTH_MUSIC_CTRL_PLAY:
        return bt_avrcp_play();
    case HUDI_BLUETOOTH_MUSIC_CTRL_PAUSE:
        return bt_avrcp_pause();
    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_UP:
    case HUDI_BLUETOOTH_MUSIC_CTRL_VOL_DOWN:
    default:
        return -1;
    }
}

static int hudi_bluetooth_hbt_usb_music_pos_get(hudi_handle handle, hudi_bluetooth_music_pos_t *pos)
{
    bt_avrcp_play_position_t avrcp_pos;
    int ret;

    (void)handle;
    if (!pos)
        return -1;

    memset(&avrcp_pos, 0, sizeof(avrcp_pos));
    ret = bt_avrcp_get_play_position(&avrcp_pos);
    if (ret != BT_STATUS_SUCCESS)
        return ret;

    memset(pos, 0, sizeof(*pos));
    switch (avrcp_pos.play_state) {
    case BT_AVRCP_PLAY_STATE_PLAYING:
        pos->state = HUDI_BLUETOOTH_MUSIC_PLAY_STATE_PLAYING;
        break;
    case BT_AVRCP_PLAY_STATE_PAUSED:
        pos->state = HUDI_BLUETOOTH_MUSIC_PLAY_STATE_PAUSED;
        break;
    default:
        pos->state = HUDI_BLUETOOTH_MUSIC_PLAY_STATE_STOP;
        break;
    }
    pos->duration = _hbt_usb_u32_to_u16_sat(avrcp_pos.song_len_ms);
    pos->position = _hbt_usb_u32_to_u16_sat(avrcp_pos.song_pos_ms);
    return 0;
}
/* HSVC calls volume_set/get on BT active; HBT has no real volume path here (stub avoids inst errors). */
static int hudi_bluetooth_hbt_usb_volume_set(hudi_handle handle, int vol)
{
    (void)handle;
    (void)vol;
    return 0;
}

static int hudi_bluetooth_hbt_usb_volume_get(hudi_handle handle, int *vol)
{
    (void)handle;
    if (!vol)
        return -1;
    *vol = 0;
    return 0;
}

/* ---- HFP call / dial / CLIP (hbt_tests: hfp_answer/hangup/dial + PBAP already via pbap_*) ---- */
static int hudi_bluetooth_hbt_usb_dial_back(hudi_handle handle, size_t len, const char *number)
{
    bt_addr_t peer;
    char num_buf[64];
    int ret;
    (void)handle;

    if (!number || len == 0)
        return BT_STATUS_PARM_INVALID;
    if (len >= sizeof(num_buf))
        len = sizeof(num_buf) - 1;
    memcpy(num_buf, number, len);
    num_buf[len] = '\0';

    ret = _hbt_usb_hfp_prepare_peer(&peer);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb dial: peer not ready ret=%d\n", ret);
        return ret;
    }
    ret = bt_hfp_client_dial(&peer, num_buf);
    return ret;
}

static int hudi_bluetooth_hbt_usb_call_answer(hudi_handle handle)
{
    bt_addr_t peer;
    int ret;
    (void)handle;

    ret = _hbt_usb_hfp_prepare_peer(&peer);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb answer: peer not ready ret=%d\n", ret);
        return ret;
    }
    ret = bt_hfp_client_answer(&peer);
    return ret;
}

static int hudi_bluetooth_hbt_usb_call_reject(hudi_handle handle)
{
    bt_addr_t peer;
    int ret;
    (void)handle;

    /* HSVC HangUp maps to call_reject; hangup also rejects ringing (see HBT API). */
    ret = _hbt_usb_hfp_prepare_peer(&peer);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING, "hbt_usb hangup: peer not ready ret=%d\n", ret);
        return ret;
    }
    ret = bt_hfp_client_hangup(&peer);
    return ret;
}

static int hudi_bluetooth_hbt_usb_call_status_get(hudi_handle handle, hudi_bluetooth_call_status_e *status)
{
    (void)handle;
    if (!status)
        return BT_STATUS_PARM_INVALID;
    *status = s_hbt_usb_call_status;
    return 0;
}

static int hudi_bluetooth_hbt_usb_phone_number_get(hudi_handle handle, hudi_bluetooth_phone_number_t **out)
{
    size_t len;
    size_t total_size;
    hudi_bluetooth_phone_number_t *o;
    (void)handle;

    if (!out)
        return BT_STATUS_PARM_INVALID;
    len = strnlen(s_hbt_usb_clip_number, sizeof(s_hbt_usb_clip_number));
    total_size = sizeof(hudi_bluetooth_phone_number_t) + len;
    o = (hudi_bluetooth_phone_number_t *)malloc(total_size);
    if (!o)
        return -ENOMEM;
    memset(o, 0, total_size);
    o->len = len;
    if (len)
        memcpy(o->number, s_hbt_usb_clip_number, len);
    o->number[len] = '\0';
    *out = o;
    return 0;
}

static int hudi_bluetooth_hbt_usb_report_music_track_detials_enabled_set(hudi_handle handle, bool enabled)
{
    (void)handle;
    s_hbt_usb_music_track_report_enabled = enabled;
    hudi_log(HUDI_LL_NOTICE, "hbt_usb: music track/lyric report %s\n", enabled ? "on" : "off");
    return 0;
}

static int hudi_bluetooth_hbt_usb_dtmf_send(hudi_handle handle, char ch)
{
    (void)handle;
    (void)ch;
    /* HBT app_api currently has no bt_hfp_client_send_dtmf wrapper. */
    hudi_log(HUDI_LL_WARNING, "hbt_usb dtmf_send('%c'): not supported by HBT C API yet\n", ch);
    return BT_STATUS_UNSUPPORTED;
}
#endif

int hudi_bluetooth_hbt_usb_transport_mode_set(hudi_bluetooth_hbt_usb_transport_mode_e mode)
{
#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    bool enabled = false;

    if (bt_adapter_is_enabled(&enabled) == BT_STATUS_SUCCESS && enabled) {
        hudi_log(HUDI_LL_WARNING,
            "hbt_usb transport mode set rejected while adapter is enabled, current=%s\n",
            _hbt_usb_transport_mode_name());
        return -1;
    }

    switch (mode) {
    case HUDI_BLUETOOTH_HBT_USB_TRANSPORT_DUAL:
    case HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY:
    case HUDI_BLUETOOTH_HBT_USB_TRANSPORT_BLE_ONLY:
        g_hbt_usb_transport_mode = mode;
        hudi_log(HUDI_LL_NOTICE, "hbt_usb transport mode set: %s\n",
            _hbt_usb_transport_mode_name());
        return 0;
    default:
        return -1;
    }
#else
    (void)mode;
    return -1;
#endif
}

int hudi_bluetooth_hbt_usb_transport_mode_get(hudi_bluetooth_hbt_usb_transport_mode_e *mode)
{
#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    if (!mode)
        return -1;
    *mode = g_hbt_usb_transport_mode;
    return 0;
#else
    (void)mode;
    return -1;
#endif
}

static hudi_bluetooth_module_st g_hudi_bluetooth_hbt_usb_module = {
    .device_id = "HBT_USB",
    .baudrate = 0,
#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    .rf_on = hudi_bluetooth_hbt_usb_rf_on,
    .rf_off = hudi_bluetooth_hbt_usb_rf_off,
    .scan_async = hudi_bluetooth_hbt_usb_scan_async,
    .scan_abort = hudi_bluetooth_hbt_usb_scan_abort,
    .connect = hudi_bluetooth_hbt_usb_connect,
    .reconnect = hudi_bluetooth_hbt_usb_reconnect,
    .disconnect = hudi_bluetooth_hbt_usb_disconnect,
    .volume_set = hudi_bluetooth_hbt_usb_volume_set,
    .volume_get = hudi_bluetooth_hbt_usb_volume_get,
    .music_play_ctrl = hudi_bluetooth_hbt_usb_music_play_ctrl,
    .music_pos_get = hudi_bluetooth_hbt_usb_music_pos_get,
    .status_get = hudi_bluetooth_hbt_usb_status_get,
    .localname_set = hudi_bluetooth_hbt_usb_localname_set,
    .localname_get = hudi_bluetooth_hbt_usb_localname_get,
    .mac_addr_get = hudi_bluetooth_hbt_usb_mac_addr_get,
    .firmware_ver_get = hudi_bluetooth_hbt_usb_firmware_ver_get,
    .pbap_name_get = hudi_bluetooth_hbt_usb_pbap_name_get,
    .pbap_part_get = hudi_bluetooth_hbt_usb_pbap_part_get,
    .dial_back = hudi_bluetooth_hbt_usb_dial_back,
    .call_answer = hudi_bluetooth_hbt_usb_call_answer,
    .call_reject = hudi_bluetooth_hbt_usb_call_reject,
    .call_status_get = hudi_bluetooth_hbt_usb_call_status_get,
    .phone_number_get = hudi_bluetooth_hbt_usb_phone_number_get,
    .report_music_track_detials_enabled_set = hudi_bluetooth_hbt_usb_report_music_track_detials_enabled_set,
    .dtmf_send = hudi_bluetooth_hbt_usb_dtmf_send,
    .hid_disc_set = hudi_bluetooth_hbt_usb_hid_disc_set,
    .hid_message_set = hudi_bluetooth_hbt_usb_hid_message_set,
    .hid_message_set_async = hudi_bluetooth_hbt_usb_hid_message_set_async,
    .hid_device_name_set = hudi_bluetooth_hbt_usb_hid_device_name_set,
    .hid_device_name_get = hudi_bluetooth_hbt_usb_hid_device_name_get,
    .hid_peer_info_get = hudi_bluetooth_hbt_usb_hid_peer_info_get,
    .hid_rf_on = hudi_bluetooth_hbt_usb_hid_rf_on,
    .hid_rf_off = hudi_bluetooth_hbt_usb_hid_rf_off,
    .hid_device_status_get = hudi_bluetooth_hbt_usb_hid_device_status_get,
    .hid_device_delete = hudi_bluetooth_hbt_usb_hid_device_delete,
    .hid_device_battery_level_get = hudi_bluetooth_hbt_usb_hid_device_battery_level_get,
    .hid_device_disconnect = hudi_bluetooth_hbt_usb_hid_device_disconnect,
    .power_off = hudi_bluetooth_hbt_usb_deattach,
#endif
};

static int hudi_bluetooth_hbt_usb_attach_hid(hudi_handle handle)
{
    char local_name[BLUETOOTH_LOCAL_NAME_LEN] = {0};
    char ble_name[BLUETOOTH_LOCAL_NAME_LEN] = {0};
    uint8_t adv_data[31] = {0};
    uint8_t adv_len = 0;
    bt_ble_adv_params_t adv_params;
    bt_ble_adv_callbacks_t adv_callbacks;
    bool adv_on = false;
    int ret;
    int i;
    (void)handle;
    //return 0;
    if (!_hbt_usb_transport_ble_enabled())
        return BT_STATUS_UNSUPPORTED;

    ret = bt_adapter_get_name(local_name, sizeof(local_name));
    if (ret != BT_STATUS_SUCCESS || local_name[0] == '\0')
        snprintf(local_name, sizeof(local_name), "HBT_USB");

    snprintf(ble_name, sizeof(ble_name), "%s", local_name);
    ble_name[sizeof(ble_name) - 1] = '\0';

    if (!_hbt_usb_transport_classic_enabled()) {
        if (!g_hbt_usb_hid_inited) {
            ret = _hbt_usb_hid_rf_on_impl(handle);
            hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: BLE-only init HID GATT before adv ret=%d\n", ret);
            if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE)
                return ret;
        } else {
            ret = _hbt_usb_hid_start_ble_advertising_for_hid(g_hbt_usb_hid_disc_type);
            hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: BLE-only unified adv ret=%d\n", ret);
            if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE)
                return ret;
        }
        for (i = 0; i < 2; i++) {
            bt_ble_conn_status_t list[8];
            uint8_t count = (uint8_t)(sizeof(list) / sizeof(list[0]));
            int conn_ret = bt_ble_get_all_connections(list, &count);
            hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: get_all_connections ret=%d count=%u\n",
                conn_ret, (unsigned)count);
            usleep(100 * 1000);
        }
        return 0;
    }

    /* DoDualtest parity: dual-mode LE flags + BLE-visible LE suffix name. */
    bool complete_name_in_adv = false;
    adv_data[adv_len++] = 0x02;
    adv_data[adv_len++] = 0x01;
    adv_data[adv_len++] = _hbt_usb_ble_adv_flags();
    _hbt_usb_hid_apply_appearance_and_cod("attach_hid");
    /* TP* -> Keyboard appearance 0x03C1; do not follow mouse Report Map fallback. */
    _hbt_usb_ble_adv_append_hid_fields(adv_data, &adv_len, (uint8_t)sizeof(adv_data),
        _hbt_usb_hid_disc_type_is_tp(g_hbt_usb_hid_disc_type)
            ? g_hbt_usb_hid_disc_type
            : _hbt_usb_hid_effective_disc_type());
    {
        size_t name_len = strnlen(ble_name, sizeof(ble_name));
        size_t max_name_len = (sizeof(adv_data) > (size_t)adv_len + 2U) ?
            (sizeof(adv_data) - (size_t)adv_len - 2U) : 0U;
        if (name_len > max_name_len)
            name_len = max_name_len;
        if ((size_t)adv_len + 2U + name_len <= sizeof(adv_data)) {
            adv_data[adv_len++] = (uint8_t)(name_len + 1U);
            adv_data[adv_len++] = 0x09; /* Complete Local Name */
            memcpy(&adv_data[adv_len], ble_name, name_len);
            adv_len = (uint8_t)(adv_len + name_len);
            complete_name_in_adv = true;
        }
    }

    bt_ble_set_adv_flags_dual_mode(_hbt_usb_ble_adv_dual_mode());
    ret = bt_ble_set_adv_data(adv_data, adv_len);
    hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: set_adv_data ret=%d len=%u flags=0x%02X dual=%d name=%s\n",
        ret, (unsigned)adv_len, (unsigned)adv_data[2], (int)_hbt_usb_ble_adv_dual_mode(), ble_name);
    if (ret != BT_STATUS_SUCCESS)
        return ret;

    ret = _hbt_usb_hid_set_scan_rsp_slave_conn_range_compat(ble_name, complete_name_in_adv);
    if (ret != BT_STATUS_SUCCESS) {
        hudi_log(HUDI_LL_WARNING,
            "hbt_usb attach_hid: set_scan_rsp slave_conn_range_compat failed: %d\n", ret);
        return ret;
    }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.adv_interval_min = 160; /* 100ms */
    adv_params.adv_interval_max = 320; /* 200ms */
    adv_params.adv_type = 0;           /* connectable undirected */
    adv_params.own_addr_type = 0;      /* public */
    adv_params.channel_map = 0x07;
    adv_params.adv_filter_policy = 0;
    memset(&adv_callbacks, 0, sizeof(adv_callbacks));
    adv_callbacks.on_adv_state_changed = _hudi_bluetooth_on_ble_adv_state_changed;

#if HUDI_HBT_USB_START_BLE_ADV_AFTER_CLASSIC_CONNECT
    /* Dual: like hbt_tests rf_on ?? ADV now while Classic stays discoverable. */
    if (_hbt_usb_transport_classic_enabled() && !_hbt_usb_ble_adv_dual_mode()) {
        g_hbt_usb_ble_attach_adv_waiting_classic = true;
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb attach_hid: BLE connectable adv deferred until Classic ACL + A2DP/HFP + settle\n");
        _hbt_usb_ble_attach_adv_arm_fallback_watchdog();
        ret = bt_ble_is_advertising(&adv_on);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: is_advertising ret=%d on=%d (start deferred)\n", ret,
            (int)adv_on);
    } else {
        g_hbt_usb_ble_attach_adv_waiting_classic = false;
        ret = bt_ble_start_advertising(&adv_params, &adv_callbacks);
        if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE)
            return ret;

        ret = bt_ble_is_advertising(&adv_on);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: is_advertising ret=%d on=%d\n", ret, (int)adv_on);
    }
#else
    ret = bt_ble_start_advertising(&adv_params, &adv_callbacks);
    if (ret != BT_STATUS_SUCCESS && ret != BT_STATUS_DONE)
        return ret;

    ret = bt_ble_is_advertising(&adv_on);
#endif

    for (i = 0; i < 2; i++) {
        bt_ble_conn_status_t list[8];
        uint8_t count = (uint8_t)(sizeof(list) / sizeof(list[0]));
        int conn_ret = bt_ble_get_all_connections(list, &count);
        hudi_log(HUDI_LL_NOTICE, "hbt_usb attach_hid: get_all_connections ret=%d count=%u\n",
            conn_ret, (unsigned)count);
        usleep(100 * 1000);
    }

    return 0;
}

void hudi_bluetooth_hbt_usb_attach_abort(void)
{
#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    g_hbt_usb_attach_abort = true;
#endif
}

int hudi_bluetooth_hbt_usb_attach(hudi_handle handle)
{
    int ret = 0;
    
    hudi_bluetooth_instance_t *inst = (hudi_bluetooth_instance_t *)handle;
    if (!inst || !inst->inited) {
        hudi_log(HUDI_LL_ERROR, "bluetooth_inst not open\n");
        return -1;
    }

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    g_hbt_usb_attach_abort = false;
#endif
    hudi_bluetooth_module_register(handle, &g_hudi_bluetooth_hbt_usb_module);
    inst->module->status = HUDI_BLUETOOTH_STATUS_DISCONNECTED;
    inst->module->hid_status = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
    bt_ble_advertising_clear_transport_abort();
    hudi_log(HUDI_LL_NOTICE, "hbt_usb attach: transport mode=%s\n",
        _hbt_usb_transport_mode_name());

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    g_hid_desc_get = hccast_hid_desc_get;
    /* Set instance before bt_* callback registration to avoid losing early callbacks. */
    g_bt_usb_ctx.inst = inst;

    if (_hbt_usb_adapter_evt_thread_start() != 0) {
        hudi_log(HUDI_LL_ERROR, "hbt_usb: adapter evt worker start failed, attach abort\n");
        g_bt_usb_ctx.inst = NULL;
        return -1;
    }


	/* Set bluedroid config path before any BT init (default: /media/sda1/bluedroid/) */
    ret = api_user_data_resources_mount();
    if (ret) {
        hudi_log(HUDI_LL_ERROR, "ERROR: /mnt/lfs/ fail open");
			return 1;
    }

    {
        static const char *const config_paths[] = {
            "/mnt/lfs/bt_config.conf",
            "/mnt/lfs/bt_stack.conf",
            "/mnt/lfs/aicbt.conf",
        };
        size_t i;

        for (i = 0; i < sizeof(config_paths) / sizeof(config_paths[0]); i++) {
            struct stat st;
            int stat_ret;
            int stat_errno;
            int access_ret;
            int access_errno;

            memset(&st, 0, sizeof(st));
            errno = 0;
            stat_ret = stat(config_paths[i], &st);
            stat_errno = errno;
            errno = 0;
            access_ret = access(config_paths[i], R_OK);
            access_errno = errno;
            hudi_log((stat_ret == 0 && access_ret == 0) ?
                HUDI_LL_NOTICE : HUDI_LL_WARNING,
                "hbt_usb config probe: path=%s stat=%d stat_errno=%d "
                "access=%d access_errno=%d size=%ld mode=0%o\n",
                config_paths[i], stat_ret, stat_errno,
                access_ret, access_errno, (long)st.st_size,
                (unsigned int)st.st_mode);
        }
    }
    
	bt_config_set_path("/mnt/lfs/");
    usleep(4000);
    if (_hbt_usb_single_bond_policy_enabled())
        _hbt_usb_load_single_bond_keeper();
    //btif_dm_set_hudi_ble_only_skip_bredr_sdp(!_hbt_usb_transport_classic_enabled());
    if (_hbt_usb_transport_classic_enabled()) {
        _hbt_usb_load_autoreconnect_list();
        _hbt_usb_refresh_ble_hid_defer_policy_for_boot();
    } else {
        _hbt_usb_ble_hid_defer_abort();
    }
    if (_hbt_usb_single_bond_policy_enabled()) {
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb: single-bond policy enabled (default=%d); boot prune scheduled on BT ON\n",
            HUDI_HBT_USB_SINGLE_BOND_DEFAULT ? 1 : 0);
    }

    {
        bt_adapter_callbacks_t adapter_callbacks = {
            .on_state_changed = _hudi_bluetooth_on_adapter_state_changed,
            .on_property_changed = _hudi_bluetooth_on_adapter_property_changed,
        };

        bt_device_callbacks_t device_callbacks = {
            .on_device_found = _hudi_bluetooth_on_device_found,
            .on_device_connected = _hudi_bluetooth_on_device_connected,
            .on_device_disconnected = _hudi_bluetooth_on_device_disconnected,
            .on_discovery_state_changed = _hudi_bluetooth_on_discovery_state_changed,
        };

        int ret = bt_adapter_init(&adapter_callbacks);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_ERROR, "bt_adapter_init failed: %d\n", ret);
            g_bt_usb_ctx.inst = NULL;
            return ret;
        }
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace: bt_adapter_init OK (HAL pairing ssp_request from bt_classic_pairing)\n");

        if (_hbt_usb_transport_classic_enabled()) {
            ret = bt_device_register_callbacks(&device_callbacks);
            if (ret != BT_STATUS_SUCCESS) {
                hudi_log(HUDI_LL_ERROR, "bt_device_register_callbacks failed: %d\n", ret);
                g_bt_usb_ctx.inst = NULL;
                return ret;
            }
        } else {
            ret = bt_device_register_callbacks(NULL);
            hudi_log((ret == BT_STATUS_SUCCESS) ? HUDI_LL_NOTICE : HUDI_LL_WARNING,
                "hbt_usb attach: BLE-only skip Classic device callbacks ret=%d\n", ret);
        }

            _hudi_bluetooth_hbt_usb_bt_api_pre_enable_register_once();
            _hbt_usb_ble_only_apply_public_addr_for_pairing("attach_pre_enable");
            #if 1
            ret = bt_adapter_enable();
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_ERROR, "bt_adapter_enable failed: %d\n", ret);
            g_bt_usb_ctx.inst = NULL;
            return ret;
        }
        #endif
        hudi_log(HUDI_LL_NOTICE,
            "hbt_usb trace: bt_adapter_enable OK, BLE-only IO caps/scan NONE wait for BT_STATE_ON\n");
        {
            const int on_wait_ms = 65000;
            if (!_hbt_usb_wait_adapter_enabled(on_wait_ms)) {
                bool enabled = false;
                bool aborted = g_hbt_usb_attach_abort || g_hbt_usb_deattach_in_progress;

                (void)bt_adapter_is_enabled(&enabled);

                /*
                 * Rollback like a mini-deattach: USB may already be gone, and
                 * bta_dm can still be active=1 even when BT_STATE_ON never arrived.
                 * Fast teardown + deinit prevents next plug "Device already started".
                 */
                bt_stack_set_usb_transport_fast_teardown(1);
                (void)bt_adapter_disable();
                _hudi_bluetooth_hbt_usb_wait_adapter_off_for_quit();
                (void)bt_adapter_deinit();
                _hudi_bluetooth_hbt_usb_reset_runtime_flags_on_deattach();
                g_bt_usb_ctx.inst = NULL;
                g_hbt_usb_attach_abort = false;
                bt_stack_set_usb_transport_fast_teardown(0);
                return BT_STATUS_FAIL;
            }
        }
        if (_hbt_usb_transport_classic_enabled()) {
            _hudi_bluetooth_hbt_usb_rf_apply_cod_profiles_scan(HUDI_HBT_USB_RF_ON_ADAPTER_WAIT_MS);
        }

        if (_hbt_usb_transport_ble_enabled()) {
            hudi_log(HUDI_LL_NOTICE,
                "hbt_usb attach: BLE GATT/HID deferred to BT_STATE_ON or hid_rf_on (disc_type=%d)\n",
                (int)g_hbt_usb_hid_disc_type);
        }
        /* Declare classic SSP I/O capability before enable (avoid default DisplayYesNo in stack log). */
        //_hudi_bluetooth_hbt_usb_force_local_io_cap_none("attach");
    }
#else
    hudi_log(HUDI_LL_ERROR, "hbt usb backend is disabled. enable HUDI_BLUETOOTH_USE_HBT_USB\n");
    return -1;
#endif

    return 0;
}
