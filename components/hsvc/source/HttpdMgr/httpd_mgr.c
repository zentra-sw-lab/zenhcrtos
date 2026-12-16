#include <errno.h>
#include <dirent.h>
#include <string.h>
#include <stdbool.h>
#include <sys/stat.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <log_inner.h>
#include <hsvc_cast.h>
#include <hsvc_fota.h>
#include <hsvc_hdmitx.h>
#include <hsvc_sys_mgr.h>
#include <hsvc_net_upg.h>
#include <hsvc_net_mgr.h>
#include <hsvc_property.h>
#include <hsvc_iptv_mgr.h>
#include <hsvc_cast_um.h>
#include <hsvc_cast_air.h>
#include <hsvc_cast_mira.h>
#include <hsvc_cast_dial.h>
#include <hsvc_cast_dlna.h>
#include "hsvc_httpd_mgr.h"
#include <hccast2/hccast_net.h>
#include <hccast2/hccast_httpd.h>
#include <hccast2/hccast_wifi_mgr.h>

typedef enum {
	HSVC_HTTPDMGR_TVMODE_480P = 1,
	HSVC_HTTPDMGR_TVMODE_576P,
	HSVC_HTTPDMGR_TVMODE_720P,
	HSVC_HTTPDMGR_TVMODE_1080P,
	HSVC_HTTPDMGR_TVMODE_4K,
	HSVC_HTTPDMGR_TVMODE_AUTO,
} HsvcHttpdMgrTvMode;

typedef struct {
	int airP2pCh;
	int mirrorRotate;
	int airP2pSwitchMode;
	int mirrorFullScreen;
	int mirrorAutoRotate;
	char productId[16];
	unsigned char tvMode;
	unsigned long firmwareVersion;
	HsvcPropertyWifiParam wifiParam;
	HsvcPropertyCastAircastMode aircastMode;
	HsvcPropertyCastMirrorMode mirrorMode;
	HsvcPropertyCastBrowserLang browserLang;
} HttpdProperty;

typedef struct {
	sem_t netSem;
	Identity umId;
	Identity upgId;
	Identity airId;
	Identity iptvId;
	Identity miraId;
	Identity dialId;
	Identity dlnaId;
	Identity propId;
	Identity fotaId;
	Identity sysMgrId;
	Identity netMgrId;
	Identity displayId;
	char apPwd[64];
	char devName[32];
	char upgUrl[256];
	unsigned char mac[6];
	bool wifiConnected;
	int fotaCheckSuc;
	int airPlaying;
	int dialPlaying;
	int dlnaPlaying;
	HttpdProperty httpdProp;
	hccast_httpd_wifi_scan_result_t scanResult;
} HttpdInstance;

static HttpdInstance g_httpdInst = {0};

static int HttpdMgrItoa(char *str, unsigned int val)
{
	int len = 0;
	unsigned t_val;
	char *p;
	char *first_dig;
	char temp;
	p = str;
	first_dig = p;

	do {
		t_val = (unsigned)(val % 0x0a);
		val /= 0x0a;
		*p++ = (char)(t_val + '0');
		len++;
	} while (val > 0);
	*p-- = '\0';

	do {
		temp = *p;
		*p   = *first_dig;
		*first_dig = temp;
		--p;
		++first_dig;
	} while (first_dig < p);
	return len;
}

static unsigned char MapHttpdMgrToHdmiTxTVMode(HsvcHttpdMgrTvMode mode)
{
	const unsigned char tvModeMap[] = {
		[0] = HSVC_HDMITX_TVMODE_480P,
		[HSVC_HTTPDMGR_TVMODE_480P] = HSVC_HDMITX_TVMODE_480P,
		[HSVC_HTTPDMGR_TVMODE_576P] = HSVC_HDMITX_TVMODE_576P,
		[HSVC_HTTPDMGR_TVMODE_720P] = HSVC_HDMITX_TVMODE_720P,
		[HSVC_HTTPDMGR_TVMODE_1080P] = HSVC_HDMITX_TVMODE_2K,
		[HSVC_HTTPDMGR_TVMODE_4K] = HSVC_HDMITX_TVMODE_4K,
		[HSVC_HTTPDMGR_TVMODE_AUTO] = HSVC_HDMITX_TVMODE_AUTO,
	};
	return mode <= HSVC_HTTPDMGR_TVMODE_AUTO ? tvModeMap[mode] : HSVC_HDMITX_TVMODE_480P;
}

static HsvcHttpdMgrTvMode MapHdmiTxToHttpdMgrTVMode(unsigned char mode)
{
	const HsvcHttpdMgrTvMode tvModeToMgrTvModeMap[] = {
		[HSVC_HDMITX_TVMODE_AUTO] = HSVC_HTTPDMGR_TVMODE_AUTO,
		[HSVC_HDMITX_TVMODE_480P] = HSVC_HTTPDMGR_TVMODE_480P,
		[HSVC_HDMITX_TVMODE_576P] = HSVC_HTTPDMGR_TVMODE_576P,
		[HSVC_HDMITX_TVMODE_720P] = HSVC_HTTPDMGR_TVMODE_720P,
		[HSVC_HDMITX_TVMODE_2K] = HSVC_HTTPDMGR_TVMODE_1080P,
		[HSVC_HDMITX_TVMODE_4K] = HSVC_HTTPDMGR_TVMODE_4K,
	};
	return mode <= HSVC_HDMITX_TVMODE_4K ? tvModeToMgrTvModeMap[mode] : HSVC_HTTPDMGR_TVMODE_480P;
}

static inline hccast_wifi_encrypt_mode_e ConvertEncryptModeToHccast(HsvcPropertyWifiEncryptMode mode)
{
	const hccast_wifi_encrypt_mode_e encryptoModeToHccastMap[] = {
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE] = HCCAST_WIFI_ENCRYPT_MODE_NONE,
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WEP] = HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP,
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2] = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES,
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA3] = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE,
	};
	return mode <= HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA3 ? encryptoModeToHccastMap[mode] : HCCAST_WIFI_ENCRYPT_MODE_NONE;
}

static inline HsvcPropertyWifiEncryptMode ConvertEncryptModeToProperty(hccast_wifi_encrypt_mode_e mode)
{
	switch (mode) {
	case HCCAST_WIFI_ENCRYPT_MODE_NONE:
		return HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE;
	case HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP:     // fallthrough
	case HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP:
		return HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WEP;
	case HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_TKIP:
	case HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_AES:
	case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_TKIP:
	case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES:
		return HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2;
	case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE:
		return HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA3;
	case HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE:   // fallthrough
	default:
		break;
	}

	return HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE;
}

static void GetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID: {
		if (response->data) {
			strncpy(g_httpdInst.httpdProp.productId, (char *)response->data, sizeof(g_httpdInst.httpdProp.productId));
		}
		break;
	}

	case HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER: {
		if (response->data) {
			g_httpdInst.httpdProp.firmwareVersion = (uint32_t)response->data;
		}
		break;
	}

	case HSVC_PROPERTY_MSG_GET_CAST_BROWSER_LANGUAGE: {
		g_httpdInst.httpdProp.browserLang = (uint32_t)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_MODE: {
		g_httpdInst.httpdProp.mirrorMode = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_CAST_AIRCAST_MODE: {
		g_httpdInst.httpdProp.aircastMode = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_DISPLAY_TV_MODE: {
		g_httpdInst.httpdProp.tvMode = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_DEV_NAME: {
		memcpy(g_httpdInst.devName, response->data, sizeof(g_httpdInst.devName));
		printf("devName: %s\n", response->data);
		break;
	}

	case HSVC_PROPERTY_MSG_GET_WIFI_PARAM: {
		memcpy(&g_httpdInst.httpdProp.wifiParam, response->data, sizeof(HsvcPropertyWifiParam));
		break;
	}

	case HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL: {
		g_httpdInst.httpdProp.airP2pCh = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_AIRP2P_SWITCH_MODE: {
		g_httpdInst.httpdProp.airP2pSwitchMode = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN: {
		g_httpdInst.httpdProp.mirrorFullScreen = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE: {
		g_httpdInst.httpdProp.mirrorRotate = (unsigned int)response->data;
		break;
	}

	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE: {
		g_httpdInst.httpdProp.mirrorAutoRotate = (unsigned int)response->data;
		break;
	}

	default:
		break;
	}
}

static void GetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_NETMGR_MSG_GET_NET_INFO: {
		HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
		if (resp) {
			memcpy(g_httpdInst.apPwd, resp->ap.passwd, sizeof(g_httpdInst.apPwd));
			memcpy(g_httpdInst.devName, resp->devName, sizeof(g_httpdInst.devName));
			unsigned int tmp[6];
			int parsed = sscanf(resp->mac, "%02x:%02x:%02x:%02x:%02x:%02x", \
			&tmp[0], &tmp[1], &tmp[2], &tmp[3], &tmp[4], &tmp[5]);
			for (int i = 0; i < 6; i++) {
				g_httpdInst.mac[i] = (unsigned char)tmp[i];
			}
		}
		break;
	}

	case HSVC_NETMGR_MSG_GET_APLIST_INFO: {
		HsvcNetMgrWifiApList *resp = (HsvcNetMgrWifiApList *)response->data;
		memset(&g_httpdInst.scanResult, 0, sizeof(g_httpdInst.scanResult));
		if (resp) {
			g_httpdInst.scanResult.ap_num = resp->apNum;
			for (int i = 0; i < resp->apNum; i++) {
				g_httpdInst.scanResult.apinfo[i].quality = resp->apInfo[i].quality;
				g_httpdInst.scanResult.apinfo[i].isSaved = resp->apInfo[i].isSaved;
				g_httpdInst.scanResult.apinfo[i].isConnected = resp->apInfo[i].isConnected;
				g_httpdInst.scanResult.apinfo[i].encryptMode = ConvertEncryptModeToHccast(resp->apInfo[i].encryptMode);
				memcpy(g_httpdInst.scanResult.apinfo[i].ssid, resp->apInfo[i].ssid, sizeof(g_httpdInst.scanResult.apinfo[i].ssid));
			}
		}
		break;
	}

	default:
		break;
	}
}

static void GetCastAirCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_CAST_AIR_MSG_GET_PLAY_STATUS: {
		g_httpdInst.airPlaying = (unsigned int)response->data;
		break;
	}

	default:
		break;
	}
}

static void GetCastDialCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_CAST_DIAL_MSG_GET_PLAY_STATUS: {
		g_httpdInst.dialPlaying = (unsigned int)response->data;
		break;
	}

	default:
		break;
	}
}

static void GetCastDlnaCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_CAST_DLNA_MSG_GET_PLAY_STATUS: {
		g_httpdInst.dlnaPlaying = (unsigned int)response->data;
		break;
	}

	default:
		break;
	}
}

static void GetNetUpgCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_NETUPG_MSG_GET_UPGRADE_URL: {
		memcpy(g_httpdInst.upgUrl, response->data, sizeof(g_httpdInst.upgUrl));
		break;
	}

	default:
		break;
	}
}

static void GetFotaCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_FOTA_MSG_MEM_CHECK: {
		g_httpdInst.fotaCheckSuc = (int)response->data;
		break;
	}

	default:
		break;
	}
}

static int HttpdMgrEventProcess(int event, void *in, void *out)
{
	int ret = 0;

	switch (event) {
	case HCCAST_HTTPD_GET_DEV_PRODUCT_ID: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);
		strcpy((char*)in, &g_httpdInst.httpdProp.productId);
		printf("product_id: %s\n", (char*)in);
		break;
	}

	case HCCAST_HTTPD_GET_DEV_VERSION: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);
		HttpdMgrItoa((char *)in, g_httpdInst.httpdProp.firmwareVersion);
		printf("version: %s\n", (char *)in);
		break;
	}

	case HCCAST_HTTPD_GET_MIRROR_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_MODE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);
		ret = g_httpdInst.httpdProp.mirrorMode;
		break;
	}

	case HCCAST_HTTPD_SET_MIRROR_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_MODE, .data = (void *)in };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.mirrorMode = (unsigned int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_AIRCAST_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_AIRCAST_MODE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);
		ret = g_httpdInst.httpdProp.aircastMode;
		break;
	}

	case HCCAST_HTTPD_SET_AIRCAST_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_SET_CAST_AIRCAST_MODE, .data = (void *)in };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.aircastMode = (unsigned int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_BROWSER_LANGUAGE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_BROWSER_LANGUAGE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);
		ret = g_httpdInst.httpdProp.browserLang;
		break;
	}

	case HCCAST_HTTPD_SET_BROWSER_LANGUAGE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_SET_CAST_BROWSER_LANGUAGE, .data = (void *)in };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.browserLang = (unsigned int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_SYS_RESOLUTION: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_TV_MODE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);
		ret = MapHdmiTxToHttpdMgrTVMode(g_httpdInst.httpdProp.tvMode);
		break;
	}

	case HCCAST_HTTPD_SET_SYS_RESOLUTION: {
		unsigned char tvMode = MapHttpdMgrToHdmiTxTVMode((HsvcHttpdMgrTvMode)in);
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_TV_MODE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (tvMode != HSVC_HDMITX_TVMODE_AUTO && tvMode == g_httpdInst.httpdProp.tvMode) {
			printf("%s(), same tvMode : %d, not change TV mode\n", __func__, tvMode);
			break;
		}
		g_httpdInst.httpdProp.tvMode = tvMode;

		request.msgId = HSVC_HDMITX_MSG_SET_TV_MODE;
		request.data = (void *)&tvMode;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_DEVICE_MAC: {
		Request request = { .msgId = HSVC_NETMGR_MSG_GET_NET_INFO };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, GetNetInfoCallback);
		memcpy(in, g_httpdInst.mac, sizeof(g_httpdInst.mac));
		break;
	}

	case HCCAST_HTTPD_GET_DEVICE_NAME: {
		Request request = { .msgId = HSVC_NETMGR_MSG_GET_NET_INFO };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, GetNetInfoCallback);
		memcpy(in, g_httpdInst.devName, sizeof(g_httpdInst.devName));
		break;
	}

	case HCCAST_HTTPD_SET_DEVICE_NAME: {
		char *devName = malloc(sizeof(g_httpdInst.devName));
		memcpy(devName, in, sizeof(g_httpdInst.devName));
		memcpy(g_httpdInst.devName, in, sizeof(g_httpdInst.devName));
		Request request = { .msgId = HSVC_PROPERTY_MSG_SET_DEV_NAME, .data = (void *)devName, .len = sizeof(g_httpdInst.devName) };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_SYSMGR_MSG_REBOOT;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.sysMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_DEVICE_PSK: {
		Request request = { .msgId = HSVC_NETMGR_MSG_GET_NET_INFO };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, GetNetInfoCallback);
		memcpy(in, g_httpdInst.apPwd, sizeof(g_httpdInst.apPwd));
		break;
	}

	case HCCAST_HTTPD_SET_DEVICE_PSK: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_WIFI_PARAM };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		HsvcPropertyWifiParam *req = malloc(sizeof(*req));
		if (!req)
			break;
		strncpy(g_httpdInst.httpdProp.wifiParam.hostapInfo.pwd, (char *)in, sizeof(g_httpdInst.httpdProp.wifiParam.hostapInfo.pwd));
		memcpy(req, &g_httpdInst.httpdProp.wifiParam, sizeof(*req));

		request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_PARAM;
		request.data = req;
		request.len = sizeof(*req);
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_SYSMGR_MSG_REBOOT;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.sysMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_SET_SYS_RESTART: {
		Request request = { .msgId = HSVC_SYSMGR_MSG_REBOOT };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.sysMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_SET_SYS_RESET: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_FACTORY_RESET };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_IPTVMGR_MSG_FACTORY_RESET;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.iptvId, &request, NULL);

		request.msgId = HSVC_CAST_UM_MSG_FACTORY_RESET;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.umId, &request, NULL);

		request.msgId = HSVC_SYSMGR_MSG_REBOOT;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.sysMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_WIFI_AP_DISCONNECT: {
		Request request = { .msgId = HSVC_NETMGR_MSG_DISCONNECT };
		SAMGR_SendRequest((const Identity *)&g_httpdInst.netMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_CHECK_AP_SAVE: {
		ret = -1;
		break;
	}

	case HCCAST_HTTPD_WIFI_AP_CONNECT: {
		hccast_httpd_wifi_ap_info_t *conAp = (hccast_httpd_wifi_ap_info_t *)in;
		if (!conAp)
			return -1;

		HsvcNetMgrWifiConnectReq *req = malloc(sizeof(*req));
		if (!req)
			return -1;
		memset(req, 0, sizeof(*req));
		if (strlen(conAp->pwd) == 0)
			req->forceUpdatePwd = false;
		else
			req->forceUpdatePwd = true;
		req->autoConnect = true;
		strncpy(req->pwd, conAp->pwd, sizeof(req->pwd));
		strncpy(req->ssid, conAp->ssid, sizeof(req->ssid));
		req->encryptMode = ConvertEncryptModeToProperty(conAp->encryptMode);
		Request request = { .msgId = HSVC_NETMGR_MSG_CONNECT, .data = (void *)req, .len = sizeof(*req) };
		SAMGR_SendRequest((const Identity *)&g_httpdInst.netMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_WIFI_SCAN: {
		if (in == NULL)
			break;
		Request request = { .msgId = HSVC_NETMGR_MSG_SCAN };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, NULL);

		sem_wait(&g_httpdInst.netSem);

		request.msgId = HSVC_NETMGR_MSG_GET_APLIST_INFO;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, GetNetInfoCallback);
		memcpy((hccast_wifi_scan_result_t *)in, &g_httpdInst.scanResult, sizeof(g_httpdInst.scanResult));
		break;
	};

	case HCCAST_HTTPD_DELETE_WIFI_INFO: {
		hccast_wifi_ap_info_t *del_ap = (hccast_wifi_ap_info_t *)in;
		if (!del_ap)
			return -1;

		HsvcNetMgrWifiDelSaveApReq *req = malloc(sizeof(*req));
		memset(req, 0, sizeof(*req));
		strncpy(req->ssid, del_ap->ssid, sizeof(req->ssid));
		Request request = { .msgId = HSVC_NETMGR_MSG_DEL_SAVE_AP, .data = (void *)req, .len = sizeof(*req) };
		SAMGR_SendRequest((const Identity *)&g_httpdInst.netMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_CUR_WIFI_INFO: {
		// noting to do
		break;
	}

	case HCCAST_HTTPD_GET_WIFI_FREQ_MODE_EN: {
		int model = hccast_wifi_mgr_get_wifi_model();
		if (HCCAST_NET_WIFI_8800D == model) {
			ret = 0;
		} else if (model) {
			if (HCCAST_WIFI_FREQ_MODE_5G == hccast_wifi_mgr_freq_support_mode())
				ret = 1;
			else
				ret = 0;
		}
		break;
	}

	case HCCAST_HTTPD_GET_WIFI_FREQ_MODE: {
		ret = hccast_wifi_mgr_get_current_freq_mode();
		break;
	}

	case HCCAST_HTTPD_SET_WIFI_FREQ_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_WIFI_PARAM };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		HsvcPropertyWifiParam *req = malloc(sizeof(*req));
		if (!req)
			break;
		g_httpdInst.httpdProp.wifiParam.hostapInfo.wifiMode = (int)in;
		memcpy(req, &g_httpdInst.httpdProp.wifiParam, sizeof(*req));

		request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_PARAM;
		request.data = req;
		request.len = sizeof(*req);
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_SYSMGR_MSG_REBOOT;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.sysMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_WIFI_HS_CHANNEL: {
		ret = hccast_wifi_mgr_get_current_freq();
		break;
	}

	case HCCAST_HTTPD_GET_WIFI_HS_CHANNEL_BY_FREQ_MODE: {
		int wifiMode = (int)in;
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_WIFI_PARAM };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (wifiMode == HCCAST_WIFI_FREQ_MODE_24G)
			ret = g_httpdInst.httpdProp.wifiParam.hostapInfo.channel24G;
		else if (wifiMode == HCCAST_WIFI_FREQ_MODE_5G)
			ret = g_httpdInst.httpdProp.wifiParam.hostapInfo.channel5G;
		break;
	}

	case HCCAST_HTTPD_SET_WIFI_HS_CHANNEL: {
		int wifiCh = (int)in;
		int wifiMode = hccast_wifi_mgr_get_current_freq_mode();
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_WIFI_PARAM };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (HCCAST_WIFI_FREQ_MODE_24G == wifiMode && g_httpdInst.httpdProp.wifiParam.hostapInfo.channel24G == wifiCh)
			return 0;
		else if (HCCAST_WIFI_FREQ_MODE_5G == wifiMode && g_httpdInst.httpdProp.wifiParam.hostapInfo.channel5G == wifiCh)
			return 0;

		if (wifiCh >= 0 && wifiCh <= 14)
		{
			g_httpdInst.httpdProp.wifiParam.hostapInfo.channel24G = wifiCh;
		}
		else if (wifiCh >= 34 && wifiCh <= 196)
		{
			g_httpdInst.httpdProp.wifiParam.hostapInfo.channel5G = wifiCh;
		}
		HsvcPropertyWifiParam *req = malloc(sizeof(*req));
		if (!req)
			break;
		memcpy(req, &g_httpdInst.httpdProp.wifiParam, sizeof(*req));

		request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_PARAM;
		request.data = req;
		request.len = sizeof(*req);
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);

		request.msgId = HSVC_SYSMGR_MSG_REBOOT;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.sysMgrId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_WIFI_CONNECT_STATUS: {
		Request request = { .msgId = HSVC_NETMGR_MSG_GET_NET_INFO };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, GetNetInfoCallback);

		if (g_httpdInst.scanResult.ap_num > 0 && g_httpdInst.scanResult.apinfo[0].isConnected == true)
			ret = 1;
		else
			ret = 0;
		break;
	}

	case HCCAST_HTTPD_GET_CUR_WIFI_SSID: {
		Request request = { .msgId = HSVC_NETMGR_MSG_GET_NET_INFO };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, GetNetInfoCallback);

		if (g_httpdInst.scanResult.ap_num > 0 && g_httpdInst.scanResult.apinfo[0].isConnected == true) {
			memcpy((char *)in, g_httpdInst.scanResult.apinfo[0].ssid, sizeof(g_httpdInst.scanResult.apinfo[0].ssid));
			ret = 1;
		} else {
			ret = 0;
		}
		break;
	}

	case HCCAST_HTTPD_GET_NOT_SUPPORT_4K: {
		// TODO: NOT_SUPPORT_4K
		break;
	}

	case HCCAST_HTTPD_WIFI_STAT_CHECK_BUSY: {
		// nothing to do
		break;
	}

	case HCCAST_HTTPD_GET_UPLOAD_DATA_START: {
		Request request = { .msgId = HSVC_NETMGR_MSG_HOSTAP_ENABLE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.netMgrId, &request, NULL);
		request.msgId = HSVC_CAST_MIRA_MSG_STOP_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.miraId, &request, NULL);
		request.msgId = HSVC_CAST_DIAL_MSG_STOP_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.dialId, &request, NULL);
		request.msgId = HSVC_CAST_DLNA_MSG_STOP_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.dlnaId, &request, NULL);
		request.msgId = HSVC_CAST_AIR_MSG_STOP_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.airId, &request, NULL);

		Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
		HsvcHttpdMgrNotifyTopic notify = {0};
		notify.notifyType = HSVC_HTTPDMGR_GET_UPLOAD_DATA_START;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_HTTPD_GET_UPLOAD_DATA_FAILED: {
		Request request = { .msgId = HSVC_CAST_MIRA_MSG_START_SVC };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.miraId, &request, NULL);
		request.msgId = HSVC_CAST_DIAL_MSG_START_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.dialId, &request, NULL);
		request.msgId = HSVC_CAST_DLNA_MSG_START_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.dlnaId, &request, NULL);
		request.msgId = HSVC_CAST_AIR_MSG_START_SVC;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.airId, &request, NULL);

		Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
		HsvcHttpdMgrNotifyTopic notify = {0};
		notify.notifyType = HSVC_HTTPDMGR_GET_UPLOAD_DATA_FAIL;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_HTTPD_SHOW_PROGRESS: {
		Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
		HsvcHttpdMgrNotifyTopic notify = {0};
		notify.notifyType = HSVC_HTTPDMGR_NOTIFY_SHOW_PROGRESS;
		notify.value = (int)in;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_HTTPD_MSG_UPGRADE_BAD_RES: {
		// nothing to do
		break;
	}

	case HCCAST_HTTPD_MSG_UPLOAD_DATA_SUC: {
		hccast_web_upload_info_st *info = (hccast_web_upload_info_st *)in;
		if (info) {
			printf("upload len: %d\n", info->length);
			printf("upload buf: %p\n", info->buf);
		}
		HsvcFotaMemArgs *req = malloc(sizeof(*req));
		if (!req)
			break;
		memset(req, 0, sizeof(*req));
		req->buffer = info->buf;
		req->bufLength = info->length;

		Request request = { .msgId = HSVC_FOTA_MSG_MEM_CHECK, .data = (void *)req, .len = sizeof(*req) };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.fotaId, &request, GetFotaCallback);
		if (g_httpdInst.fotaCheckSuc) {
			Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
			HsvcHttpdMgrNotifyTopic notify = {0};
			notify.notifyType = HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_FAIL;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		}

		HsvcFotaMemArgs *req2 = malloc(sizeof(*req2));
		if (!req)
			break;
		memset(req2, 0, sizeof(*req2));
		req2->buffer = info->buf;
		req2->bufLength = info->length;
		request.msgId = HSVC_FOTA_MSG_MEM_START;
		request.data = (void *)req2;
		request.len = sizeof(*req2);
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.fotaId, &request, NULL);

		Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
		HsvcHttpdMgrNotifyTopic notify = {0};
		notify.notifyType = HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_SUC;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_HTTPD_GET_UPGRADE_URL: {
		Request request = { .msgId = HSVC_NETUPG_MSG_GET_UPGRADE_URL };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.upgId, &request, GetNetUpgCallback);
		memcpy(in, g_httpdInst.upgUrl, sizeof(g_httpdInst.upgUrl));
		break;
	}

	case HCCAST_HTTPD_START_ONLINE_UPGRADE: {
		Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
		HsvcHttpdMgrNotifyTopic notify = {0};
		notify.notifyType = HSVC_HTTPDMGR_START_ONLINE_UPGRADE;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_HTTPD_MSG_USER_UPGRADE_ABORT: {
		Request request = { .msgId = HSVC_NETUPG_MSG_UPGRADE_STOP };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.upgId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_CUR_SCENE_PLAY: {
		Request request = { .msgId = HSVC_CAST_AIR_MSG_GET_PLAY_STATUS };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.miraId, &request, GetCastAirCallback);

		request.msgId = HSVC_CAST_DIAL_MSG_GET_PLAY_STATUS;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.dialId, &request, GetCastDialCallback);

		request.msgId = HSVC_CAST_DLNA_MSG_GET_PLAY_STATUS;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.dlnaId, &request, GetCastDlnaCallback);

		if (g_httpdInst.airPlaying == true || g_httpdInst.dialPlaying == true || g_httpdInst.dlnaPlaying == true)
			ret = 1;
		else
			ret = 0;
		break;
	}

	case HCCAST_HTTPD_STOP_MIRA_SERVICE: {
		Request request = { .msgId = HSVC_CAST_MIRA_MSG_STOP_SVC };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.miraId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_START_MIRA_SERVICE: {
		Request request = { .msgId = HSVC_CAST_MIRA_MSG_START_SVC };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.miraId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_MIRROR_ROTATION: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		ret = g_httpdInst.httpdProp.mirrorRotate;
		break;
	}

	case HCCAST_HTTPD_SET_MIRROR_ROTATION: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (g_httpdInst.httpdProp.mirrorRotate == (int)in)
			break;

		request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE;
		request.data = (void *)in;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.mirrorRotate = (int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_MIRROR_VSCREEN_AUTO_ROTATION: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		ret = g_httpdInst.httpdProp.mirrorAutoRotate;
		break;
	}

	case HCCAST_HTTPD_SET_MIRROR_VSCREEN_AUTO_ROTATION: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (g_httpdInst.httpdProp.mirrorAutoRotate == (int)in)
			break;

		request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE;
		request.data = (void *)in;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.mirrorAutoRotate = (int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_MIRROR_FULL_SCREEN: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		ret = g_httpdInst.httpdProp.mirrorFullScreen;
		break;
	}

	case HCCAST_HTTPD_SET_MIRROR_FULL_SCREEN: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (g_httpdInst.httpdProp.mirrorFullScreen == (int)in)
			break;

		request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN;
		request.data = (void *)in;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.mirrorFullScreen = (int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

// AIRP2P_SUPPORT
	case HCCAST_HTTPD_GET_AIRP2P_CHANNEL: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		ret = g_httpdInst.httpdProp.airP2pCh;
		break;
	}

	case HCCAST_HTTPD_SET_AIRP2P_CHANNEL: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (g_httpdInst.httpdProp.airP2pCh == (int)in)
			break;

		request.msgId = HSVC_PROPERTY_MSG_SET_AIRP2P_CHANNEL;
		request.data = (void *)in;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.airP2pCh = (int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	case HCCAST_HTTPD_GET_AIRP2P_SWITCH_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_AIRP2P_SWITCH_MODE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		ret = g_httpdInst.httpdProp.airP2pSwitchMode;
		break;
	}

	case HCCAST_HTTPD_SET_AIRP2P_SWITCH_MODE: {
		Request request = { .msgId = HSVC_PROPERTY_MSG_GET_AIRP2P_SWITCH_MODE };
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, GetPropertyCallback);

		if (g_httpdInst.httpdProp.airP2pSwitchMode == (int)in)
			break;

		request.msgId = HSVC_PROPERTY_MSG_SET_AIRP2P_CHANNEL;
		request.data = (void *)in;
		request.len = 0;
		SAMGR_SendRequestSync((const Identity *)&g_httpdInst.propId, &request, NULL);
		g_httpdInst.httpdProp.airP2pSwitchMode = (int)in;

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_httpdInst.propId, &request, NULL);
		break;
	}

	default:
		break;
	}

	return ret;
}

static void NetMgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)topic;
	(void)consumer;
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		g_httpdInst.wifiConnected = false;
		break;

	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		g_httpdInst.wifiConnected = true;
		break;

	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
		sem_post(&g_httpdInst.netSem);
		break;

	default:
		break;
	}
}

static void HttpdMgrSubNetMgrNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = NetMgrNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static int HttpdMgrStartService(void)
{
	HttpdMgrSubNetMgrNotifyTopic(true);
	hccast_httpd_service_start();
	return 0;
}

static int HttpdMgrStopService(void)
{
	HttpdMgrSubNetMgrNotifyTopic(false);
	hccast_httpd_service_stop();
	return 0;
}

static void OnSessionCloseHttpdMgr(int32_t sessionId, void *cookie)
{
	sem_post(&g_httpdInst.netSem);
	HttpdMgrStopService();
	sem_destroy(&g_httpdInst.netSem);
}

static int HttpdMgrOpenSession(int32_t sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	sem_init(&g_httpdInst.netSem, 0, 0);

	Binder binder = {
		.OnSessionClosed = OnSessionCloseHttpdMgr,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "HTTPDMGR");
	return 0;
}

static int HttpdMgrInstanceInit(void)
{
	memset(&g_httpdInst, 0, sizeof(HttpdInstance));
	g_httpdInst.umId = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	g_httpdInst.iptvId = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	g_httpdInst.fotaId = SAMGR_GetIdentity(HSVC_FOTA_SERVICE, NULL);
	g_httpdInst.upgId = SAMGR_GetIdentity(HSVC_NETUPG_SERVICE, NULL);
	g_httpdInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	g_httpdInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	g_httpdInst.sysMgrId = SAMGR_GetIdentity(HSVC_SYSMGR_SERVICE, NULL);
	g_httpdInst.airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	g_httpdInst.miraId = SAMGR_GetIdentity(HSVC_CAST_MIRA_SERVICE, NULL);
	g_httpdInst.dialId = SAMGR_GetIdentity(HSVC_CAST_DIAL_SERVICE, NULL);
	g_httpdInst.dlnaId = SAMGR_GetIdentity(HSVC_CAST_DLNA_SERVICE, NULL);
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_HTTPDMGR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	void *inst = NULL;
	Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
	SAMGR_AddTopic(&topic);
	HttpdMgrInstanceInit();
	hccast_httpd_service_init(HttpdMgrEventProcess);
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_HTTPDMGR_MSG_OPEN_SESSION: {
		int ret = HttpdMgrOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_HTTPDMGR_MSG_START_SVC: {
		int ret = HttpdMgrStartService();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_HTTPDMGR_MSG_STOP_SVC: {
		int ret = HttpdMgrStopService();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	default: {
		Response response = { .data = (void *)-1, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_httpdMgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_httpdMgrService);
	hsvc_log(HSVC_LL_INFO, "Register HttpdMgr Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static int32_t g_httpdConsoleSessionId = INVALID_SESSION_ID;

static int HttpdMgrConsoleStart(int argc, char *argv[])
{
	int ret;

	(void)argc;
	(void)argv;

	if (hccast_httpd_service_is_started()) {
		printf("httpd: already started\n");
		return 0;
	}

	if (g_httpdConsoleSessionId == INVALID_SESSION_ID) {
		g_httpdConsoleSessionId = SAMGR_CreateSession("HttpdConsole");
		if (g_httpdConsoleSessionId == INVALID_SESSION_ID) {
			printf("httpd: create session failed\n");
			return -1;
		}

		ret = HttpdMgrOpenSession(g_httpdConsoleSessionId);
		if (ret) {
			printf("httpd: open session failed: %d\n", ret);
			SAMGR_CloseSession(g_httpdConsoleSessionId);
			g_httpdConsoleSessionId = INVALID_SESSION_ID;
			return ret;
		}
	}

	ret = HttpdMgrStartService();
	printf("httpd: start %s\n", ret ? "failed" : "success");
	return ret;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(httpd, NULL, NULL, CONSOLE_CMD_MODE_SELF, "httpd manager entry")
CONSOLE_CMD(start, "httpd", HttpdMgrConsoleStart, CONSOLE_CMD_MODE_SELF, "start HTTPD service")
#endif
