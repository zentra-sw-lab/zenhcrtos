#ifndef __HSVC_HDMI_NET_DISPLAY_RUNTIME_H__
#define __HSVC_HDMI_NET_DISPLAY_RUNTIME_H__

#include "hsvc_hdmi_net_display.h"

int hsvc_hdmi_net_display_source_start(const HsvcHdmiNetDisplaySourceStartReq *req);
int hsvc_hdmi_net_display_source_stop(void);
int hsvc_hdmi_net_display_source_hdmi_rx_hotplug(bool plugged_in);
int hsvc_hdmi_net_display_source_set_h264_enc_param(const HsvcHdmiNetDisplayH264EncParamReq *req);
int hsvc_hdmi_net_display_source_set_h264_adapt_field_mask(uint32_t field_mask);
int hsvc_hdmi_net_display_source_request_h264_idr(void);
int hsvc_hdmi_net_display_sink_set_viddec_show_mosaic_on_err(int enable);

int hsvc_hdmi_net_display_sink_start(const HsvcHdmiNetDisplaySinkStartReq *req);
int hsvc_hdmi_net_display_sink_stop(void);
bool hsvc_hdmi_net_display_sink_is_connected(void);
bool hsvc_hdmi_net_display_sink_is_audio_only_no_video(void);

/** Current debug log mask (set via HSVC_HDMI_NET_DISPLAY_MSG_SET_DEBUG / console). */
uint32_t hsvc_hdmi_net_display_debug_mask_get(void);

#endif
