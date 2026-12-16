#include "pair_hw.h"
#include "pair_edid.h"

#include <hudi/hudi_hdmi.h>
#include <hcuapi/hdmi_rx.h>
#include <hcuapi/hdmi_tx.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>

/*
 * Source injects pair EDID via HDMI RX ioctl (same path as display_source).
 * Do NOT link hudi_hdmirx_* — Sink builds often omit HUDI_HDMIRX and would
 * fail at link time even though Sink never calls inject at runtime.
 */
int hsvc_hdmi_net_display_pair_inject_edid(const char *ssid)
{
	hdmi_rx_edid_data_t data;
	int fd;
	int ret;

	memset(&data, 0, sizeof(data));
	if (hnd_pair_edid_build(data.edid_data, ssid) != 0)
		return -1;

	fd = open("/dev/hdmi_rx", O_WRONLY);
	if (fd < 0) {
		printf("[hnd_pair] inject_edid open /dev/hdmi_rx failed errno=%d\n",
		       errno);
		return -2;
	}

	ret = ioctl(fd, HDMI_RX_SET_EDID, &data);
	close(fd);
	printf("[hnd_pair] inject_edid ret=%d ssid=%s\n", ret, ssid ? ssid : "(null)");
	return ret;
}

/* Sink reads pair SSID from HDMI TX EDID. */
int hsvc_hdmi_net_display_pair_read_ssid(char *ssid, size_t ssid_size)
{
	hudi_handle h = NULL;
	hdmi_edidinfo_t info;
	int ret;

	if (!ssid || ssid_size == 0)
		return -1;
	ssid[0] = '\0';
	memset(&info, 0, sizeof(info));
	if (hudi_hdmi_open(&h) != 0)
		return -2;
	ret = hudi_hdmi_edid_info_get(h, &info);
	hudi_hdmi_close(h);
	if (ret != 0 || info.raw_data.length < 128)
		return -3;
	return hnd_pair_edid_parse_ssid(info.raw_data.data, info.raw_data.length,
					ssid, ssid_size);
}
