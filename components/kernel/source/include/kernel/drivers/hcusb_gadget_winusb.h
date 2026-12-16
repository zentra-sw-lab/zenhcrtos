#ifndef __HCUSB_GADGET_WINUSB_H__
#define __HCUSB_GADGET_WINUSB_H__

#include <linux/types.h>
#include <stdint.h>

#define HCUSB_WINUSB_STRING_MAX        64
#define HCUSB_WINUSB_COMPAT_ID_MAX     16
#define HCUSB_WINUSB_EXT_PROP_DATA_MAX 128

/*
 * WinUSB v2 per-instance configuration.
 *
 * Usage model:
 *   1. Call hcusb_gadget_winusb_get_default_config(&cfg) first.
 *   2. Override only the fields your application wants to change.
 *   3. Pass the final cfg into init_v2() / specified_init_v2().
 *
 * Field groups:
 *   - USB device identity / descriptor fields:
 *       vid, pid, device_bcd, manufacturer, product, serial
 *   - WinUSB / WCID related descriptor fields:
 *       wcid_vendor_code, interface_name, compat_id,
 *       ext_prop_name, ext_prop_data
 *   - Internal driver runtime tuning fields:
 *       rx_idle_timeout_ms, hostout_buf_sz
 *   - Legacy-compatible reserved fields:
 *       hostout_buf_cnt, hostin_buf_sz
 *
 * Note:
 *   hostout_buf_cnt and hostin_buf_sz are currently kept only for
 *   compatibility / future expansion. The current runtime ignores them.
 */
struct hcusb_gadget_winusb_config {
	/* USB device descriptor fields. */
	uint16_t vid;
	uint16_t pid;
	uint16_t device_bcd;

	/* WCID / OS descriptor related fields. */
	uint8_t wcid_vendor_code;

	/* USB string / interface descriptor content. */
	const char *manufacturer;
	const char *product;
	const char *serial;
	const char *interface_name;
	const char *compat_id;
	const char *ext_prop_name;
	const char *ext_prop_data;

	/* Internal driver runtime tuning fields. */
	uint32_t rx_idle_timeout_ms;
	uint32_t hostout_buf_sz;

	/* Reserved for legacy compatibility / future expansion. */
	/* Reserved for future expansion, ignored by current runtime. */
	uint32_t hostout_buf_cnt;
	/* Reserved for future expansion, ignored by current runtime. */
	uint32_t hostin_buf_sz;
};

/*
 * Fill cfg with the current default WinUSB settings.
 *
 * The defaults come from the legacy/global WinUSB template and weak hooks.
 * Typical v2 applications should call this first, then override selected
 * fields before passing the config into init_v2().
 */
void hcusb_gadget_winusb_get_default_config(
	struct hcusb_gadget_winusb_config *cfg);

/*
 * Refactored WinUSB gadget API (recommended for new code).
 *
 * These APIs use the explicit config-struct based v2 flow and are intended
 * for the multi-instance / per-port WinUSB gadget design introduced by the
 * refactor.
 *
 * Pairing rule:
 *   - init_v2() <-> deinit_v2()
 *   - specified_init_v2() <-> specified_deinit_v2()
 *
 * Do not mix these APIs with the legacy init/deinit family below.
 */
int hcusb_gadget_winusb_init_v2(
	const struct hcusb_gadget_winusb_config *cfg);
int hcusb_gadget_winusb_specified_init_v2(const char *udc_name,
	const struct hcusb_gadget_winusb_config *cfg);
void hcusb_gadget_winusb_deinit_v2(void);
int hcusb_gadget_winusb_specified_deinit_v2(const char *udc_name);

/*
 * Legacy WinUSB gadget API (compatibility only).
 *
 * These APIs are kept for older application code and legacy single-instance
 * style usage. New code should prefer the v2 API family above.
 *
 * Legacy compatibility mode keeps the historical single-instance model and
 * the historical alias node "/dev/winusb". Do not extend new application
 * features on top of this API family.
 *
 * Pairing rule:
 *   - init() <-> deinit()
 *   - specified_init() <-> specified_deinit()
 *
 * Do not mix these APIs with the refactored v2 init/deinit family above.
 */
int hcusb_gadget_winusb_init(void);
void hcusb_gadget_winusb_deinit(void);
int hcusb_gadget_winusb_specified_init(const char *udc_name);
int hcusb_gadget_winusb_specified_deinit(const char *udc_name);

/*
 * note :
 *      These are weak hooks that may be implemented at application level.
 * brief :
 *      Configure internal WinUSB buffer layout.
 */
int get_config_usb_winusb_gadget_hostout_buf_sz(void);
/* Reserved weak hooks, currently ignored by runtime. */
int get_config_usb_winusb_gadget_hostout_buf_cnt(void);
int get_config_usb_winusb_gadget_hostin_buf_sz(void);
int get_config_usb_winusb_gadget_rx_idle_timeout_ms(void);

#endif /* __HCUSB_GADGET_WINUSB_H__ */
