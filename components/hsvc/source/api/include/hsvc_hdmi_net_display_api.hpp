#pragma once

#include <cstdint>

#include "hsvc_api.hpp"

namespace HSVC {

class HdmiNetDisplayApi : public BaseApi {
public:
	HdmiNetDisplayApi();
	~HdmiNetDisplayApi() = default;

	int StartSource(const HsvcHdmiNetDisplaySourceStartReq &req);
	int StartSink(const HsvcHdmiNetDisplaySinkStartReq &req);
	int UpdateH264EncParam(const HsvcHdmiNetDisplayH264EncParamReq &req);
	int SetH264AdaptFieldMask(uint32_t fieldMask);
	/** Request next encoded H264 frame to be I/IDR (source must be running, H264 path). */
	int RequestH264Idr();
	/** VIDDEC_SET_SHOW_MASAIC_ON_ERR (sink role only; source returns failure). */
	int SetViddecShowMosaicOnErr(int enable);
	/** Set AP B2U flags (broadcast/multicast to unicast) via driver hook. */
	int SetApB2uFlags(uint8_t srcFlags, uint8_t fwdFlags);
	/** Inject HNDP pair SSID into HDMI RX EDID (source side). */
	int PairInjectEdid(const char *ssid);
	/**
	 * Read pair SSID from HDMI TX EDID (sink side).
	 * Returns 0=hit (fills ssid), 1=not pair, <0=error/no EDID.
	 */
	int PairReadSsid(char *ssid, size_t ssidSize);
	int Stop();
	int GetStatus(HsvcHdmiNetDisplayStatus &status);
	int SetDebugMask(uint32_t mask);
};

} // namespace HSVC
