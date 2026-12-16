/**
* @file
* @brief                Hichip Network Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_NETMGR_H__
#define __HSVC_NETMGR_H__

#include <stdbool.h>
#include "hsvc_com.h"
#include "hsvc_property.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_NETMGR_SERVICE "NETMGR"

typedef int (*svcCb)(void *in, void *out);

typedef enum {
	HSVC_NETMGR_STATE_NODEVICE,
	HSVC_NETMGR_STATE_DEVICE_DETECTED,
	HSVC_NETMGR_STATE_DEVICE_ACTIVATED,
	HSVC_NETMGR_STATE_STA_CONNECTING,
	HSVC_NETMGR_STATE_STA_CONNECTED,
	HSVC_NETMGR_STATE_STA_SCANNING,
	HSVC_NETMGR_STATE_P2PSTA_CONNECTING,
	HSVC_NETMGR_STATE_P2PSTA_CONNECTED,
	HSVC_NETMGR_STATE_P2PSTA_SCANNING,
	HSVC_NETMGR_STATE_P2PAP_SCANNING,
	HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P,
	HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P,
	HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL,
	HSVC_NETMGR_STATE_AP_MODE,
	HSVC_NETMGR_STATE_P2P_MODE,
	HSVC_NETMGR_STATE_P2PAP_MODE,
	HSVC_NETMGR_STATE_AIRP2P_MODE,
	HSVC_NETMGR_STATE_P2PAIRP2P_MODE,
} HsvcNetMgrState;

typedef enum HsvcNetMgrMsgType {
	// net
	HSVC_NETMGR_MSG_DETECT_DEVICE,
	HSVC_NETMGR_MSG_ACTIVE_DEVICE,
	HSVC_NETMGR_MSG_INACTIVE_DEVICE,
	HSVC_NETMGR_MSG_SCAN,
	HSVC_NETMGR_MSG_SCAN_ABORT,
	HSVC_NETMGR_MSG_CONNECT,
	HSVC_NETMGR_MSG_CONNECT_ABORT,
	HSVC_NETMGR_MSG_HOSTAP_ENABLE,
	HSVC_NETMGR_MSG_HOSTAP_DISABLE,
	HSVC_NETMGR_MSG_DISCONNECT,
	HSVC_NETMGR_MSG_HOSTAP_DEAUTHENTICATE,
	HSVC_NETMGR_MSG_HOSTAP_IS_STA_AUTHORIZED,
	HSVC_NETMGR_MSG_IP_TO_MAC,
	HSVC_NETMGR_MSG_GET_APLIST_INFO,
	HSVC_NETMGR_MSG_GET_NET_INFO,
	HSVC_NETMGR_MSG_DEL_SAVE_AP,
	HSVC_NETMGR_MSG_P2P_FUSE_CH,
	HSVC_NETMGR_MSG_SET_P2PAIRP2P_COEXIST_ALLOWED,
	HSVC_NETMGR_MSG_GET_AIRP2P_CONNECT_CHANNEL,
	HSVC_NETMGR_MSG_NET_IFCONFIG,

	// wpas
	HSVC_NETMGR_MSG_SET_AP_ACS_CONFIG = 0x210,
	HSVC_NETMGR_MSG_GET_AP_ACS_CONFIG,
	HSVC_NETMGR_MSG_GET_AP_ACS_CAPS,
	HSVC_NETMGR_MSG_TRIGGER_ACS,
	HSVC_NETMGR_MSG_SWITCH_BAND_ACS,
	HSVC_NETMGR_MSG_GET_ACS_STATUS,

	HSVC_NETMGR_MSG_HOSTAP_WPS_PBC = 0x220,
	HSVC_NETMGR_MSG_STA_WPS_PBC,
	HSVC_NETMGR_MSG_WPS_PBC_CANCEL,

	// SVC
	HSVC_NETMGR_MSG_P2P_ENABLE = 0x500,
	HSVC_NETMGR_MSG_P2P_ENABLE_AUTO,
	HSVC_NETMGR_MSG_P2P_DISABLE,
	HSVC_NETMGR_MSG_P2P_DISENABLE_AUTO,
	/*
	 * AIC8800 USB combo: Classic A2DP streaming + Mira long-listen ROC thrash
	 * the shared bus (remain_on_channel -EBUSY). request.data = (void *)1 hold /
	 * (void *)0 release. Keeps SVC_P2P so release can re-enable listen.
	 */
	HSVC_NETMGR_MSG_P2P_LISTEN_HOLD,
	HSVC_NETMGR_MSG_AIR_START_SVC,
	HSVC_NETMGR_MSG_AIR_STOP_SVC,
	HSVC_NETMGR_MSG_AIRP2P_START_SVC,
	HSVC_NETMGR_MSG_AIRP2P_STOP_SVC,
	HSVC_NETMGR_MSG_AIRP2P_RESET_SVC,
	HSVC_NETMGR_MSG_DLNA_START_SVC,
	HSVC_NETMGR_MSG_DLNA_STOP_SVC,
	HSVC_NETMGR_MSG_MIRA_START_SVC,
	HSVC_NETMGR_MSG_MIRA_STOP_SVC,
	HSVC_NETMGR_MSG_MIRA_RESET_SVC,
	HSVC_NETMGR_MSG_DIAL_START_SVC,
	HSVC_NETMGR_MSG_DIAL_STOP_SVC,
	HSVC_NETMGR_MSG_START_WPA,
	HSVC_NETMGR_MSG_ICAR_START_SVC,
	HSVC_NETMGR_MSG_ICAR_STOP_SVC,
	HSVC_NETMGR_MSG_ICAR_RESET_SVC,
	HSVC_NETMGR_MSG_ACAR_START_SVC,
	HSVC_NETMGR_MSG_ACAR_STOP_SVC,
	HSVC_NETMGR_MSG_ACAR_RESET_SVC,
	HSVC_NETMGR_MSG_SWITCH_AIRP2P_SVC,
	HSVC_NETMGR_MSG_SWITCH_P2P_SVC,
	HSVC_NETMGR_MSG_SWITCH_RESTORE,
	HSVC_NETMGR_MSG_AIRP2P_MAC_FILTER,

	// DEBUG
	HSVC_NETMGR_MSG_DEBUG = 0x910,
} HsvcNetMgrMsgType;

/* msgValue for HSVC_NETMGR_MSG_AIRP2P_MAC_FILTER */
typedef enum {
	HSVC_NETMGR_AIRP2P_MAC_FILTER_CAST_ENTER = 0,
	HSVC_NETMGR_AIRP2P_MAC_FILTER_CAST_LEAVE,
	HSVC_NETMGR_AIRP2P_MAC_FILTER_SET_WIDE,
} HsvcNetMgrAirp2pMacFilterOp;

typedef enum {
	HSVC_NETMGR_NOTIFY_DEVICE_DETECTED,
	HSVC_NETMGR_NOTIFY_DEVICE_REMOVED,
	HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED,
	HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED,

	HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED = 0x100,
	HSVC_NETMGR_NOTIFY_WIFI_CONNECTING,
	HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS,
	HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL,
	HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR,
	HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND,
	HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT,
	HSVC_NETMGR_NOTIFY_WIFI_SCANNING,
	HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH,
	HSVC_NETMGR_NOTIFY_WIFI_DEL_SAVE_AP,

	HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE = 0x200,
	HSVC_NETMGR_NOTIFY_HOSTAP_DISABLE,
	HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM,
	HSVC_NETMGR_NOTIFY_ACS_STARTED = 0x210,
	HSVC_NETMGR_NOTIFY_ACS_COMPLETED,
	HSVC_NETMGR_NOTIFY_ACS_FAILED,
	HSVC_NETMGR_NOTIFY_AP_CHANNEL_CHANGED,

	HSVC_NETMGR_NOTIFY_WPS_PBC_ACTIVE = 0x230,
	HSVC_NETMGR_NOTIFY_WPS_SUCCESS,
	HSVC_NETMGR_NOTIFY_WPS_TIMEOUT,
	HSVC_NETMGR_NOTIFY_WPS_FAIL,

	HSVC_NETMGR_NOTIFY_P2P_CONNECTING = 0x300,
	HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED,
	HSVC_NETMGR_NOTIFY_P2P_GOT_IP,
	HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED,

	HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED = 0x400,
	HSVC_NETMGR_NOTIFY_AIRP2P_EXITED,
	HSVC_NETMGR_NOTIFY_AIRP2P_EXCEPTION,
	HSVC_NETMGR_NOTIFY_WPAS_STARTED,
} HsvcNetMgrNotifyType;

typedef struct {
	char ssid[64];
	char pwd[64];
	bool autoConnect;
	bool forceUpdatePwd;
	HsvcPropertyWifiEncryptMode encryptMode; /* Required only when ssid is user manual input */
} HsvcNetMgrWifiConnectReq;

typedef struct {
	int timeoutMs;     /* 0 => default 120000 */
	char bssid[18];    /* optional, STA only: aa:bb:... */
} HsvcNetMgrWpsPbcReq;

typedef struct {
	char ssid[64];
	bool autoConnect;
} HsvcNetMgrWifiDisConnectReq;

typedef enum {
	HSVC_NETMGR_ACS_STATE_IDLE = 0,
	HSVC_NETMGR_ACS_STATE_RUNNING,
	HSVC_NETMGR_ACS_STATE_COMPLETED,
	HSVC_NETMGR_ACS_STATE_FAILED,
} HsvcNetMgrAcsState;

typedef enum {
	HSVC_NETMGR_ACS_ERR_NONE = 0,
	HSVC_NETMGR_ACS_ERR_NOT_SUPPORTED,
	HSVC_NETMGR_ACS_ERR_INVALID_BAND,
	HSVC_NETMGR_ACS_ERR_INVALID_COUNTRY,
	HSVC_NETMGR_ACS_ERR_INVALID_CHANLIST,
	HSVC_NETMGR_ACS_ERR_HOSTAPD_CMD_FAIL,
	HSVC_NETMGR_ACS_ERR_TIMEOUT,
	HSVC_NETMGR_ACS_ERR_DRIVER_BUSY,
} HsvcNetMgrAcsError;

typedef struct {
	bool acsSupported;
	bool countryCodeSupported;
	bool chanlistSupported;
	bool acsExcludeDfsSupported;
	bool apRuntimeReconfigSupported;
	bool band24GSupported;
	bool band5GSupported;
	char defaultCountry[3];
} HsvcNetMgrAcsCaps;

typedef struct {
	int band;              /* HCCAST_WIFI_FREQ_MODE_24G/5G */
	int channel;           /* 0: ACS, >0: fixed channel */
	char countryCode[3];   /* ISO/IEC 3166-1 alpha-2, empty to keep default */
	char chanlist[64];     /* hostapd chanlist syntax, e.g. "1-13" */
	bool acsExcludeDfs;
	bool ieee80211n;
	bool ieee80211ac;
	bool ieee80211ax;
	int acsNumScans;       /* 0: hostapd default */
} HsvcNetMgrAcsConfig;

typedef struct {
	bool rollbackOnFail;
	unsigned int timeoutMs;
} HsvcNetMgrAcsApplyReq;

typedef struct {
	HsvcNetMgrAcsState state;
	int band;
	int configuredChannel; /* 0: ACS */
	int selectedChannel;
	int selectedFreq;
	HsvcNetMgrAcsError lastError;
	char lastErrorMsg[64];
} HsvcNetMgrAcsStatus;

typedef struct {
	HsvcNetMgrAcsConfig config;
	bool persist;
	bool applyNow;
} HsvcNetMgrAcsConfigReq;

typedef struct {
	int band;
	HsvcNetMgrAcsApplyReq apply;
} HsvcNetMgrSwitchBandAcsReq;

typedef struct {
	HsvcNetMgrAcsState state;
	int band;
	int channel;
	int freq;
	HsvcNetMgrAcsError errCode;
	char errMsg[64];
} HsvcNetMgrAcsNotifyInfo;

typedef struct {
	char ssid[64];
} HsvcNetMgrWifiDelSaveApReq;

typedef struct {
	char ssid[64];
	HsvcPropertyWifiEncryptMode encryptMode;
	int quality;
	bool isSaved;
	bool isConnected;
	bool isConnecting;
	bool isAutoConnect;
} HsvcNetMgrWifiApInfo;

typedef struct {
	unsigned char apNum;
	HsvcNetMgrWifiApInfo apInfo[0];
} HsvcNetMgrWifiApList;

typedef struct {
	int ret;
	HsvcNetMgrState state;
	char deviceName[64];
} HsvcNetMgrWifiSvc;

typedef struct {
	HsvcNetMgrState state;
	char devName[64];
	unsigned char mac[18];
	unsigned char p2pMac[18];
	bool isP2pSupported;
	bool isP2pOnlySupported;
	bool isAirp2pSupported;
	bool isP2pAirP2pCoexistAllowed;
	bool is5GSupported;
	bool isWpa3Supported;
	bool wifiOnOff;
	struct {
		char ssid[64];
		char ip[16];
		char netmask[16];
		char passwd[64];
		char gateway[16];
		char dns[64];
		char ifname[32];
		int freq;
		int quality;
		HsvcPropertyWifiEncryptMode encryptMode;
	} sta;
	struct {
		char ssid[64];
		char ip[16];
		char netmask[16];
		char passwd[64];
		char ifname[32];
		int freq;
		int staNum;
	} ap;
	struct {
		int freq;
		char mac[18];
		char ssid[64];
		char ifname[32];
		char passphrase[65];
		char ip[16];
	} p2p;
	struct {
		char ifname[32];
		char pin[8];
	} airp2p;
} HsvcNetMgrNetInfo;

typedef struct {
	unsigned int chBitMap;
} HsvcNetFuseP2pChReq;

typedef struct {
	bool track;
} HsvcNetMgrDebugReq;

typedef struct {
	int ip;
	int ch;
} HsvcNetMgrP2p;

typedef struct {
	char ifname[32];
	char devName[64];
} HsvcNetMgrAirp2pStartParam;

typedef struct {
	svcCb startAirp2pCb;
	svcCb stopAirp2pCb;
	svcCb switchChCb;
	svcCb setStateCb;
} HsvcNetMgrAirCb;

typedef struct {
	bool isP2pAirP2pCoexistAllowed;
} HsvcNetMgrWifiCapsCfgReq;

typedef struct {
	unsigned char mac[6];
} HsvcNetMgrHostapIsStaAuthorizedReq;

typedef struct {
	char ip[16];            /* IPv4 dotted string, e.g. "192.168.1.2" */
	char ifname[32];            /* optional; empty uses AP ifname */
} HsvcNetMgrIpToMacReq;

typedef struct {
	int ret;
	unsigned char mac[6];
} HsvcNetMgrIpToMacResp;

typedef struct {
	HsvcNetMgrNotifyType notifyType;
	union {
		char wifiModelName[128 - 4];
		char ip[16];
		char ssid[64];
		int value;
		HsvcNetMgrP2p p2p;
		HsvcNetMgrAcsNotifyInfo acs;
	};
} HsvcNetMgrNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif
