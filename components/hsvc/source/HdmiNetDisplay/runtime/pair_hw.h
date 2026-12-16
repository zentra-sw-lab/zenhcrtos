#ifndef HND_PAIR_HW_H
#define HND_PAIR_HW_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Inject pair EDID into HDMI RX. Returns 0 on success, <0 on failure. */
int hsvc_hdmi_net_display_pair_inject_edid(const char *ssid);

/*
 * Read SSID from HDMI TX EDID.
 * Returns: 0=pair hit, 1=EDID present but not pair, <0=error/no EDID.
 */
int hsvc_hdmi_net_display_pair_read_ssid(char *ssid, size_t ssid_size);

#ifdef __cplusplus
}
#endif

#endif /* HND_PAIR_HW_H */
