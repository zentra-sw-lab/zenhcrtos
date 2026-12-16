#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

#include <assert.h>
#include <string.h>
#ifdef __linux__
#include <ctype.h>
#include <spawn.h>
#include <libusb-1.0/libusb.h>
#else
#include <linux/ctype.h>
#include <libusb.h>
#include <kernel/drivers/hcusb.h>
#include <uapi/hcuapi/wireless_priv.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <log_inner.h>
#include <hsvc_net_mgr.h>
#include <hsvc_property.h>
#include <hccast2/hccast_net.h>
#include <hccast2/hccast_wifi_mgr.h>
#include <samgr/utils_hsm.h>
#include <hudi/hudi_sysnotify.h>
#include <hcuapi/sys-blocking-notify.h>

#include <stdlib.h>
#include <sys/times.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>


#ifndef __linux__
/*
 * Some build variants may not link mira service implementation.
 * Provide a weak stub so this file can link even if the real symbol
 * is missing; a strong definition elsewhere will override this one.
 */
int __attribute__((weak)) hccast_mira_service_stop(void)
{
	return 0;
}
#endif

static void GetPropertyCallback(const Request *request, const Response *response);
static Identity g_id = INVALID_IDENTITY;

static int NoDeviceEnter(Hsm *sm, HsmEvent *ev);
static int DeviceActivatedEnter(Hsm *sm, HsmEvent *ev);
static int StaConnectingEnter(Hsm *sm, HsmEvent *ev);
static int StaScanningEnter(Hsm *sm, HsmEvent *ev);
static int P2pStaConnectingEnter(Hsm *sm, HsmEvent *ev);
static int P2pStaConnectedEnter(Hsm *sm, HsmEvent *ev);
static int StaConnectedExit(Hsm *sm, HsmEvent *ev);
static int P2pStaConnectedExit(Hsm *sm, HsmEvent *ev);
static int P2pStaScanningEnter(Hsm *sm, HsmEvent *ev);
static int P2pStaScanningExit(Hsm *sm, HsmEvent *ev);
static int P2pApScanningEnter(Hsm *sm, HsmEvent *ev);
static int SwitchingToAirP2pEnter(Hsm *sm, HsmEvent *ev);
static int SwitchingToP2pAirP2pEnter(Hsm *sm, HsmEvent *ev);
static int SwitchingToNormalEnter(Hsm *sm, HsmEvent *ev);
static int ApModeEnter(Hsm *sm, HsmEvent *ev);
static int P2pModeEnter(Hsm *sm, HsmEvent *ev);
static int P2pApModeEnter(Hsm *sm, HsmEvent *ev);
static int AirP2pModeEnter(Hsm *sm, HsmEvent *ev);
static int P2pAirP2pModeEnter(Hsm *sm, HsmEvent *ev);
static int NoDeviceProcess(Hsm *sm, HsmEvent *ev);
static int DeviceDetectedProcess(Hsm *sm, HsmEvent *ev);
static int DeviceActivatedProcess(Hsm *sm, HsmEvent *ev);
static int StaConnectingProcess(Hsm *sm, HsmEvent *ev);
static int StaConnectedProcess(Hsm *sm, HsmEvent *ev);
static int StaScanningProcess(Hsm *sm, HsmEvent *ev);
static int P2pStaConnectingProcess(Hsm *sm, HsmEvent *ev);
static int P2pStaConnectedProcess(Hsm *sm, HsmEvent *ev);
static int P2pStaScanningProcess(Hsm *sm, HsmEvent *ev);
static int P2pApScanningProcess(Hsm *sm, HsmEvent *ev);
static int SwitchingToAirP2pProcess(Hsm *sm, HsmEvent *ev);
static int SwitchingToP2pAirP2pProcess(Hsm *sm, HsmEvent *ev);
static int SwitchingToNormalProcess(Hsm *sm, HsmEvent *ev);
static int ApModeProcess(Hsm *sm, HsmEvent *ev);
static int P2pModeProcess(Hsm *sm, HsmEvent *ev);
static int P2pApModeProcess(Hsm *sm, HsmEvent *ev);
static int AirP2pModeProcess(Hsm *sm, HsmEvent *ev);
static int P2pAirP2pModeProcess(Hsm *sm, HsmEvent *ev);

enum {
	NETMGR_EV_DETECT_DEVICE,

	NETMGR_EV_ACTIVE_DEVICE,
	NETMGR_EV_INACTIVE_DEVICE,

	NETMGR_EV_DEVICE_PLUGIN,
	NETMGR_EV_DEVICE_PLUGOUT,

	NETMGR_EV_DISCONNECT,

	NETMGR_EV_CONNECT,
	NETMGR_EV_CONNECT_SUCCESS,
	NETMGR_EV_CONNECT_FAIL,
	NETMGR_EV_CONNECT_ABORT,

	NETMGR_EV_SCAN,
	NETMGR_EV_SCAN_FINISH,
	NETMGR_EV_SCAN_ABORT,

	NETMGR_EV_P2P_START_SVC,
	NETMGR_EV_P2P_STOP_SVC,

	NETMGR_EV_DLNA_START_SVC,
	NETMGR_EV_DLNA_STOP_SVC,

	NETMGR_EV_MIRA_START_SVC,
	NETMGR_EV_MIRA_STOP_SVC,

	NETMGR_EV_AIR_START_SVC,
	NETMGR_EV_AIR_STOP_SVC,

	NETMGR_EV_DIAL_START_SVC,
	NETMGR_EV_DIAL_STOP_SVC,

	NETMGR_EV_AIRP2P_START_SVC,
	NETMGR_EV_AIRP2P_STOP_SVC,
	NETMGR_EV_AIRP2P_RESET_SVC,

	NETMGR_EV_ICAR_START_SVC,
	NETMGR_EV_ICAR_STOP_SVC,

	NETMGR_EV_ACAR_START_SVC,
	NETMGR_EV_ACAR_STOP_SVC,

	NETMGR_EV_START_WPA,

	NETMGR_EV_DISABLE_P2P,
	NETMGR_EV_ENABLE_P2P,

	NETMGR_EV_DISABLE_HOSTAP,
	NETMGR_EV_ENABLE_HOSTAP,

	NETMGR_EV_P2P_CONNECT_FAIL,
	NETMGR_EV_P2P_CONNECTED,
	NETMGR_EV_P2P_CONNECTING,
	NETMGR_EV_P2P_DISCONNECTED,
};

enum {
	WPAS_WORK_MODE_NONE,
	WPAS_WORK_MODE_P2PAP,
	WPAS_WORK_MODE_P2PSTA,
	WPAS_WORK_MODE_APSTA,
	WPAS_WORK_MODE_P2P,
	WPAS_WORK_MODE_AP,
	WPAS_WORK_MODE_STA,
};

enum {
	SAVE_AP_LIST_NONE,
	SAVE_AP_LIST_ADD,
	SAVE_AP_LIST_DEL,
};

static const HsmStateProc netStates[] = {
	[HSVC_NETMGR_STATE_NODEVICE] =               { NoDeviceEnter,             NoDeviceProcess,             NULL, "S-NoDevice" },
	[HSVC_NETMGR_STATE_DEVICE_DETECTED] =        { NULL,                      DeviceDetectedProcess,       NULL, "S-DeviceDetected" },
	[HSVC_NETMGR_STATE_DEVICE_ACTIVATED] =       { DeviceActivatedEnter,      DeviceActivatedProcess,      NULL, "S-DeviceActivated" },
	[HSVC_NETMGR_STATE_STA_CONNECTING] =         { StaConnectingEnter,        StaConnectingProcess,        NULL, "S-StaConnecting" },
	[HSVC_NETMGR_STATE_STA_CONNECTED] =          { NULL,                      StaConnectedProcess,         NULL, "S-StaConnected" },
	[HSVC_NETMGR_STATE_STA_SCANNING] =           { StaScanningEnter,          StaScanningProcess,          NULL, "S-StaScanning" },
	[HSVC_NETMGR_STATE_P2PSTA_CONNECTING] =      { P2pStaConnectingEnter,     P2pStaConnectingProcess,     NULL, "S-P2pStaConnecting" },
	[HSVC_NETMGR_STATE_P2PSTA_CONNECTED] =       { P2pStaConnectedEnter,      P2pStaConnectedProcess,      NULL, "S-P2pStaConnected" },
	[HSVC_NETMGR_STATE_P2PSTA_SCANNING] =        { P2pStaScanningEnter,       P2pStaScanningProcess,       NULL, "S-P2pStaScanning" },
	[HSVC_NETMGR_STATE_P2PAP_SCANNING] =         { P2pApScanningEnter,        P2pApScanningProcess,        NULL, "S-P2pApScanning" },
	[HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P] =    { SwitchingToAirP2pEnter,    SwitchingToAirP2pProcess,    NULL, "S-SwitchingToAirP2p" },
	[HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P] = { SwitchingToP2pAirP2pEnter, SwitchingToP2pAirP2pProcess, NULL, "S-SwitchingToP2pAirP2p" },
	[HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL] =    { SwitchingToNormalEnter,    SwitchingToNormalProcess,    NULL, "S-SwitchingToNormal" },
	[HSVC_NETMGR_STATE_AP_MODE] =                { ApModeEnter,               ApModeProcess,               NULL, "S-ApMode" },
	[HSVC_NETMGR_STATE_P2P_MODE] =               { P2pModeEnter,              P2pModeProcess,              NULL, "S-P2pMode" },
	[HSVC_NETMGR_STATE_P2PAP_MODE] =             { P2pApModeEnter,            P2pApModeProcess,            NULL, "S-P2pApMode" },
	[HSVC_NETMGR_STATE_AIRP2P_MODE] =            { AirP2pModeEnter,           AirP2pModeProcess,           NULL, "S-AirP2pMode" },
	[HSVC_NETMGR_STATE_P2PAIRP2P_MODE] =         { P2pAirP2pModeEnter,        P2pAirP2pModeProcess,        NULL, "S-P2pAirP2pMode" },
};

static const HsmEventMap netEventMaps[] = {
	{ HSVC_NETMGR_STATE_NODEVICE,                NETMGR_EV_DETECT_DEVICE,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_NODEVICE,                NETMGR_EV_DEVICE_PLUGIN,         HSVC_NETMGR_STATE_DEVICE_DETECTED },

	{ HSVC_NETMGR_STATE_DEVICE_DETECTED,         NETMGR_EV_ACTIVE_DEVICE,         HSVC_NETMGR_STATE_DEVICE_ACTIVATED },
	{ HSVC_NETMGR_STATE_DEVICE_DETECTED,         NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },

	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_SCAN,                  HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_INACTIVE_DEVICE,       HSVC_NETMGR_STATE_DEVICE_DETECTED },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_ENABLE_HOSTAP,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_AIRP2P_START_SVC,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_ICAR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_DEVICE_ACTIVATED,        NETMGR_EV_ACAR_START_SVC,        HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_CONNECT_SUCCESS,       HSVC_NETMGR_STATE_STA_CONNECTED },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_CONNECT_FAIL,          HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_CONNECT_ABORT,         HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_SCAN,                  HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_INACTIVE_DEVICE,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTING,          NETMGR_EV_AIRP2P_START_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P },

	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_SCAN_ABORT,            HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_SCAN_FINISH,           HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_INACTIVE_DEVICE,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_SCANNING,            NETMGR_EV_AIRP2P_START_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P },

	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_DISCONNECT,            HSVC_NETMGR_STATE_DEVICE_DETECTED },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_INACTIVE_DEVICE,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_AIRP2P_START_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_AIR_STOP_SVC,          HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_DLNA_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_DIAL_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_DIAL_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_MIRA_START_SVC,        HSVC_NETMGR_STATE_P2P_MODE },
	{ HSVC_NETMGR_STATE_STA_CONNECTED,           NETMGR_EV_P2P_START_SVC,         HSVC_NETMGR_STATE_P2P_MODE },

	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_SCAN,                  HSVC_NETMGR_STATE_STA_SCANNING },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_CONNECT,               HSVC_NETMGR_STATE_STA_CONNECTING },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_INACTIVE_DEVICE,       HSVC_NETMGR_STATE_DEVICE_DETECTED },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_DISABLE_HOSTAP,        HSVC_NETMGR_STATE_DEVICE_ACTIVATED },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_AIRP2P_START_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_AIR_STOP_SVC,          HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_DLNA_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_ICAR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_ICAR_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_ACAR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_AP_MODE,                 NETMGR_EV_ACAR_STOP_SVC,         HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_SCAN,                  HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_ENABLE_P2P,            HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_DISABLE_P2P,           HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_P2P_CONNECTING,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_P2P_CONNECTED,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_P2P_CONNECT_FAIL,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_P2P_DISCONNECTED,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_MIRA_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_P2P_STOP_SVC,          HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2P_MODE,                NETMGR_EV_AIRP2P_START_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P },

	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_CONNECT_SUCCESS,       HSVC_NETMGR_STATE_P2PSTA_CONNECTED },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_CONNECT_FAIL,          HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_CONNECT_ABORT,         HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_SCAN,                  HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_INACTIVE_DEVICE,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_AIRP2P_START_SVC,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTING,       NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_DEVICE_PLUGOUT,        HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_SCAN_ABORT,            HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_SCAN_FINISH,           HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_CONNECT,               HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_INACTIVE_DEVICE,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_AIRP2P_START_SVC,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_DLNA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_MIRA_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_AIR_START_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_SCANNING,         NETMGR_EV_P2P_START_SVC,         HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DEVICE_PLUGOUT,       HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DISCONNECT,           HSVC_NETMGR_STATE_DEVICE_ACTIVATED },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_INACTIVE_DEVICE,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_CONNECT,              HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_SCAN,                 HSVC_NETMGR_STATE_P2PSTA_SCANNING },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DLNA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DLNA_STOP_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DISABLE_P2P,          HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_ENABLE_P2P,           HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_AIR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_AIR_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DIAL_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_DIAL_STOP_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_MIRA_STOP_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_P2P_CONNECTING,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_P2P_CONNECTED,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_P2P_CONNECT_FAIL,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_P2P_DISCONNECTED,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_AIRP2P_START_SVC,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_P2P_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PSTA_CONNECTED,         NETMGR_EV_P2P_STOP_SVC,         HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DEVICE_PLUGOUT,       HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_SCAN,                 HSVC_NETMGR_STATE_P2PAP_SCANNING },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_CONNECT,              HSVC_NETMGR_STATE_P2PSTA_CONNECTING },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_INACTIVE_DEVICE,      HSVC_NETMGR_STATE_DEVICE_DETECTED },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DISABLE_HOSTAP,       HSVC_NETMGR_STATE_DEVICE_ACTIVATED },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DISABLE_P2P,          HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_ENABLE_P2P,           HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_P2P_CONNECTING,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_P2P_CONNECTED,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_P2P_CONNECT_FAIL,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_P2P_DISCONNECTED,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DLNA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DLNA_STOP_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_MIRA_STOP_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_AIR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_AIR_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_P2P_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_P2P_STOP_SVC,         HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DIAL_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_DIAL_STOP_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_MODE,               NETMGR_EV_AIRP2P_START_SVC,     HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_DEVICE_PLUGOUT,       HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_SCAN_ABORT,           HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_SCAN_FINISH,          HSM_ST_PREVIOUS },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_CONNECT,              HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_INACTIVE_DEVICE,      HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_AIRP2P_START_SVC,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_DLNA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_AIR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_P2P_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAP_SCANNING,           NETMGR_EV_DIAL_START_SVC,       HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_AIRP2P_MODE,              NETMGR_EV_DEVICE_PLUGOUT,       HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_AIRP2P_MODE,              NETMGR_EV_AIRP2P_STOP_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL },
	{ HSVC_NETMGR_STATE_AIRP2P_MODE,              NETMGR_EV_AIRP2P_RESET_SVC,     HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P },

	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_DEVICE_PLUGOUT,       HSVC_NETMGR_STATE_NODEVICE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_START_WPA,            HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_DISABLE_P2P,          HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_ENABLE_P2P,           HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_P2P_CONNECTING,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_P2P_CONNECTED,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_P2P_CONNECT_FAIL,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_P2P_DISCONNECTED,     HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_AIRP2P_STOP_SVC,      HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL },
	{ HSVC_NETMGR_STATE_P2PAIRP2P_MODE,           NETMGR_EV_AIRP2P_RESET_SVC,     HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P },

	{ HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P,      NETMGR_EV_DEVICE_PLUGIN,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P,      NETMGR_EV_DLNA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P,      NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P,      NETMGR_EV_AIR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P,      NETMGR_EV_P2P_START_SVC,        HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P,   NETMGR_EV_DEVICE_PLUGIN,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P,   NETMGR_EV_DLNA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P,   NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P,   NETMGR_EV_AIR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P,   NETMGR_EV_P2P_START_SVC,        HSM_ST_IGNORE },

	{ HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL,      NETMGR_EV_DEVICE_PLUGIN,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL,      NETMGR_EV_DLNA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL,      NETMGR_EV_MIRA_START_SVC,       HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL,      NETMGR_EV_AIR_START_SVC,        HSM_ST_IGNORE },
	{ HSVC_NETMGR_STATE_SWITCHING_TO_NORMAL,      NETMGR_EV_P2P_START_SVC,        HSM_ST_IGNORE },

};

typedef struct {
	/* Hardware/driver capability flags. */
	bool isP2pStaSupported;
	bool isP2pApSupported;
	bool isAirP2pSupported;
	bool isP2pAirP2pSupported;
	bool is5GSupported;
	bool isP2pOnlySupported;
	bool isWpa3Supported;

	/* Software policy/config flags (configurable, but must not exceed HW capability). */
	bool isP2pAirP2pCoexistAllowed;
} WifiCaps;

typedef struct {
	bool isAutoActive;
	bool isAutoConnect;
	bool isPowerSaveByHw;
	bool isPowerSaveByPs;
} WifiSetting;

typedef struct {
	char name[16];
	char desc[16];
	hccast_net_wifi_model_e type;
} NetMgrWifiModel;

typedef struct {
	struct hlist_head list;
	hccast_wifi_ap_info_t info;
	struct hlist_head duplicatedListHead;
	unsigned int ssidHash;
	int connectOrder;
	bool isSaved;
	bool isConnected;
	bool isAutoConnect;
	bool isDuplicated;
} NetMgrApInfo;

typedef struct {
	int currReq;
	int numReq;
	HsvcNetMgrWifiConnectReq apConnectReq[CONFIG_HSVC_NETMGR_MAX_SAVED_AP];
} NetMgrConnectReq;

typedef struct {
	char ip[16];
	char netmask[16];
	char gateway[16];
	char dns[64];
	char deviceName[64];
	char airp2pIfname[32];
	unsigned char mac[6];
	unsigned char p2pMac[6];
} NetMgrNetInfo;

enum {
	//OPERATION_OF_PERIODIC_STA_NUM   = (0 << 0), // always need for hostapd
	PERIODIC_P2P_ENABLE_AUTO       = (1 << 1),
	PERIODIC_WIFI_CHECK_READY      = (1 << 2),
	PERIODIC_WIFI_CONNECT_AUTO     = (1 << 3),
	PERIODIC_P2P_CHECK_EXCEPTION   = (1 << 4),
	PERIODIC_WIFI_CHECK_CONNECTED  = (1 << 5),
	PERIODIC_P2P_SWITCH_CHANNEL    = (1 << 6),
};

enum {
	SVC_AIR 	= (1 << 0),
	SVC_AIRP2P 	= (1 << 1),
	SVC_DLNA 	= (1 << 2),
	SVC_DIAL 	= (1 << 3),
	SVC_P2P 	= (1 << 4),
	SVC_AP 		= (1 << 5),
	SVC_ICAR 	= (1 << 6),
	SVC_ACAR 	= (1 << 7),
};

typedef struct {
	Hsm *sm;

	WifiCaps wifiCaps;
	WifiSetting wifiSetting;

	const NetMgrWifiModel *wifiModel;
	int svcBitmap;
	bool wifiIsInAirP2p;    /* 1: wifi is in airp2p; 0: wifi is in p2p */
	unsigned char wpasState;

	bool isDelayConnect;
	bool isStaConnected;
	bool isLastP2pConnect;
	int staNum;
	int evRet;

#ifdef CONFIG_HSVC_BT_HBT_USB
	/* BT classic music / A2DP: pause Mira P2P long-listen (keep SVC_P2P). */
	bool p2pListenHoldByBt;
#endif

	unsigned int operationOfPeriodic;

	unsigned int startTimeOfP2pAutoEnable;
	unsigned int delayTimeOfP2pAutoEnable;

#ifdef __linux__
	unsigned int startTimeOfChSwitch;
	unsigned int delayTimeOfChSwitch;
#endif

	pthread_mutex_t mtx;        // Hsm lock
	pthread_mutex_t netMtx;     // NetMgr lock
	pthread_cond_t cond;

	unsigned char wifiOnOff;
	HsvcPropertyWifiParam wifiParam;
	hccast_wifi_scan_result_t *apScanResult;

	struct hlist_head apScannedListHead;
	struct hlist_head apSavedListHead;
	int numSavedAp;
	int connectOrder;

	char devName[32];
	NetMgrApInfo *apConnecting;
	NetMgrApInfo lastApConnecting;
	NetMgrConnectReq connectReq;
	HsvcNetMgrWifiDisConnectReq disConnectReq;
	HsvcNetMgrWifiDelSaveApReq delSaveAPReq;
	NetMgrNetInfo netInfo;
	hccast_wifi_hostap_conf_t apConf;
	HsvcNetMgrAcsConfig acsConfig;
	HsvcNetMgrAcsStatus acsStatus;
	bool acsConfigValid;

	// Air svc callbacks
	HsvcNetMgrAirCb airCb;
} NetMgr;

static NetMgr *g_netMgr;

#if defined(CONFIG_HSVC_NETMGR_RTL8188FU) || \
	defined(CONFIG_HSVC_NETMGR_RTL8188EU) || \
	defined(CONFIG_HSVC_NETMGR_RTL8733BU) || \
	defined(CONFIG_HSVC_NETMGR_RTL8811CU) || \
	defined(CONFIG_HSVC_NETMGR_RTL8822CU) || \
	defined(CONFIG_HSVC_NETMGR_RTL8723AS) || \
	defined(CONFIG_HSVC_NETMGR_RTL8723BS) || \
	defined(CONFIG_HSVC_NETMGR_RTL8733BS) || \
	defined(CONFIG_HSVC_NETMGR_RTL8731AU) || \
	defined(CONFIG_HSVC_NETMGR_RTL8822CS)
#define NETMGR_RTL_WIFI_SUPPORT
#endif

static const NetMgrWifiModel wifiSupportList[] = {
#ifdef CONFIG_HSVC_NETMGR_RTL8188FU
	{ "rtl8188fu", "v0BDApF179", HCCAST_NET_WIFI_8188FTV },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8188EU
	{ "rtl8188eu", "v0BDAp0179", HCCAST_NET_WIFI_8188FTV },
	{ "rtl8188eu", "v0BDAp8179", HCCAST_NET_WIFI_8188FTV },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8733BU
	{ "rtl8733bu", "v0BDApB733", HCCAST_NET_WIFI_8733BU },
	{ "rtl8733bu", "v0BDApF72B", HCCAST_NET_WIFI_8733BU },
	{ "rtl8733bu", "v0BDAp8733", HCCAST_NET_WIFI_8733BU },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8811CU
	{ "rtl8811cu", "v0BDApC811", HCCAST_NET_WIFI_8811FTV },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8822CU
	{ "rtl8822cu", "v0BDApC812", HCCAST_NET_WIFI_8822CU },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8723AS
	{ "rtl8723as", "v024Cp8723", HCCAST_NET_WIFI_8188FTV },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8723BS
	{ "rtl8723bs", "v024CpB723", HCCAST_NET_WIFI_8188FTV },
#endif
#ifdef CONFIG_HSVC_NETMGR_ECR6600U
	{ "ecr6600u",  "v3452p6600", HCCAST_NET_WIFI_ECR6600U },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8733BS
	{ "rtl8733bs", "v024CpB733", HCCAST_NET_WIFI_8188FTV },
	{ "rtl8733bs", "v024Cd8733", HCCAST_NET_WIFI_8733BU },
#endif
#ifdef CONFIG_HSVC_NETMGR_ATBM6132CU
	{ "atbm6132cu", "v007Ap6162", HCCAST_NET_WIFI_ATBM6132C },
#endif
#ifdef CONFIG_HSVC_NETMGR_ATBM6132CS
	{ "atbm6132cs", "v007Ap6011", HCCAST_NET_WIFI_ATBM6132C },
#endif
#ifdef CONFIG_HSVC_NETMGR_TXW901
	{ "txw901", "v007Ap6011", HCCAST_NET_WIFI_TXW901 },
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8731AU
	{ "rtl8731au", "v0BDAp8731", HCCAST_NET_WIFI_8733BU },
#endif
#ifdef CONFIG_HSVC_NETMGR_AIC8800D
	{"aic8800d", "vA69Cp8D81", HCCAST_NET_WIFI_8800D},
	{"aic8800d", "vA69Cp8D41", HCCAST_NET_WIFI_8800D},
	{"aic8800ds", "vC8A1p0082", HCCAST_NET_WIFI_8800D},
#endif
#ifdef CONFIG_HSVC_NETMGR_RTL8822CS
	/* TODO */
#endif
};

static void SetupNewConnectRequest(NetMgr *netMgr, HsvcNetMgrWifiConnectReq *req);
static void SwitchP2pSvc(void);
static int HostapConfig(NetMgr *netMgr);
static int SaveDevNameProp(char *name);
static int P2PEnable(void);

static inline unsigned int BKDRHash(char *str, unsigned int hash)
{
	unsigned int seed = 131; // 31 131 1313 13131 131313 etc..
	while (*str)
		hash = hash * seed + (*str++);
	return (hash & 0x7FFFFFFF);
}

static inline hccast_wifi_encrypt_mode_e ConvertEncryptModeToHccast(HsvcPropertyWifiEncryptMode mode)
{
	const hccast_wifi_encrypt_mode_e encryptModeToHccastMap[] = {
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE] = HCCAST_WIFI_ENCRYPT_MODE_NONE,
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WEP] = HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP,
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2] = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES,
		[HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA3] = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE,
	};
	return mode <= HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA3 ? encryptModeToHccastMap[mode] : HCCAST_WIFI_ENCRYPT_MODE_NONE;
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

static inline int Channel2Freq(int chan)
{
	if (chan >= 1 && chan <= 14) {
		if (chan == 14)
			return 2484;
		else if (chan < 14)
			return 2407 + chan * 5;
	} else if (chan >= 36 && chan <= 177)
		return 5000 + chan * 5;
	else if (chan >= 182 && chan <= 196)
		return 4000 + chan * 5;

	return 0;
}

static inline int Freq2Channel(int freq)
{
	if (freq == 2484)
		return 14;
	else if (freq < 2484)
		return (freq - 2407) / 5;
	else if (freq >= 4910 && freq <= 4980)
		return (freq - 4000) / 5;
	else if (freq <= 45000)
		return (freq - 5000) / 5;
	else if (freq >= 58320 && freq <= 64800)
		return (freq - 56160) / 2160;
	else
		return 0;
}

static bool NetMgrAcsSupported(NetMgr *netMgr)
{
	return netMgr && netMgr->wifiModel &&
	       netMgr->wifiModel->type == HCCAST_NET_WIFI_8800D;
}

static void NetMgrPublishAcsNotify(HsvcNetMgrNotifyType type,
				   const HsvcNetMgrAcsStatus *status)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	notify.notifyType = type;
	if (status) {
		notify.acs.state = status->state;
		notify.acs.band = status->band;
		notify.acs.channel = status->selectedChannel;
		notify.acs.freq = status->selectedFreq;
		notify.acs.errCode = status->lastError;
		strncpy(notify.acs.errMsg, status->lastErrorMsg,
			sizeof(notify.acs.errMsg));
	}
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static void NetMgrSetAcsError(NetMgr *netMgr, HsvcNetMgrAcsError err,
			      const char *msg)
{
	netMgr->acsStatus.state = HSVC_NETMGR_ACS_STATE_FAILED;
	netMgr->acsStatus.lastError = err;
	snprintf(netMgr->acsStatus.lastErrorMsg,
		 sizeof(netMgr->acsStatus.lastErrorMsg), "%s", msg ? msg : "");
	NetMgrPublishAcsNotify(HSVC_NETMGR_NOTIFY_ACS_FAILED,
			       &netMgr->acsStatus);
}

static void NetMgrStartAcsStatus(NetMgr *netMgr)
{
	memset(&netMgr->acsStatus, 0, sizeof(netMgr->acsStatus));
	netMgr->acsStatus.state = HSVC_NETMGR_ACS_STATE_RUNNING;
	netMgr->acsStatus.band = netMgr->apConf.mode;
	netMgr->acsStatus.configuredChannel = netMgr->apConf.channel;
	NetMgrPublishAcsNotify(HSVC_NETMGR_NOTIFY_ACS_STARTED,
			       &netMgr->acsStatus);
}

static void NetMgrCompleteAcsStatus(NetMgr *netMgr)
{
	hccast_wifi_hostap_status_result_t result = { 0 };
	int channel = 0;

	if (!NetMgrAcsSupported(netMgr))
		return;

	if (hccast_wifi_mgr_hostap_get_status(&result) == 0)
		channel = result.channel;
	if (channel <= 0)
		channel = netMgr->apConf.channel;

	netMgr->acsStatus.state = HSVC_NETMGR_ACS_STATE_COMPLETED;
	netMgr->acsStatus.band = netMgr->apConf.mode;
	netMgr->acsStatus.configuredChannel = netMgr->apConf.channel;
	netMgr->acsStatus.selectedChannel = channel;
	netMgr->acsStatus.selectedFreq = Channel2Freq(channel);
	netMgr->acsStatus.lastError = HSVC_NETMGR_ACS_ERR_NONE;
	netMgr->acsStatus.lastErrorMsg[0] = '\0';

	NetMgrPublishAcsNotify(HSVC_NETMGR_NOTIFY_ACS_COMPLETED,
			       &netMgr->acsStatus);
	NetMgrPublishAcsNotify(HSVC_NETMGR_NOTIFY_AP_CHANNEL_CHANGED,
			       &netMgr->acsStatus);
}

static void NetMgrApplyAcsConfigToApConf(NetMgr *netMgr)
{
	HsvcNetMgrAcsConfig *cfg;

	if (!netMgr->acsConfigValid || !NetMgrAcsSupported(netMgr))
		return;

	cfg = &netMgr->acsConfig;
	netMgr->apConf.mode = cfg->band;
	netMgr->apConf.channel = cfg->channel;
	memset(netMgr->apConf.country_code, 0, sizeof(netMgr->apConf.country_code));
	if (cfg->countryCode[0])
		snprintf(netMgr->apConf.country_code,
			 sizeof(netMgr->apConf.country_code), "%s",
			 cfg->countryCode);

	netMgr->apConf.acs_flags = HCCAST_WIFI_HOSTAP_ACS_FLAG_EXCLUDE_DFS |
		HCCAST_WIFI_HOSTAP_ACS_FLAG_IEEE80211N |
		HCCAST_WIFI_HOSTAP_ACS_FLAG_IEEE80211AC |
		HCCAST_WIFI_HOSTAP_ACS_FLAG_IEEE80211AX;
	netMgr->apConf.acs_exclude_dfs = cfg->acsExcludeDfs ? 1 : 0;
	netMgr->apConf.ieee80211n = cfg->ieee80211n ? 1 : 0;
	netMgr->apConf.ieee80211ac = cfg->ieee80211ac ? 1 : 0;
	netMgr->apConf.ieee80211ax = cfg->ieee80211ax ? 1 : 0;
	memset(netMgr->apConf.chanlist, 0, sizeof(netMgr->apConf.chanlist));
	if (cfg->chanlist[0]) {
		netMgr->apConf.acs_flags |= HCCAST_WIFI_HOSTAP_ACS_FLAG_CHANLIST;
		snprintf(netMgr->apConf.chanlist, sizeof(netMgr->apConf.chanlist),
			 "%s", cfg->chanlist);
	}
	netMgr->apConf.acs_num_scans = 0;
	if (cfg->acsNumScans > 0) {
		netMgr->apConf.acs_flags |= HCCAST_WIFI_HOSTAP_ACS_FLAG_NUM_SCANS;
		netMgr->apConf.acs_num_scans = cfg->acsNumScans > 100 ?
			100 : cfg->acsNumScans;
	}
}

static void NetMgrSaveWifiParam(NetMgr *netMgr)
{
	HsvcPropertyWifiParam *req = malloc(sizeof(*req));
	Request request = { 0 };

	if (!req)
		return;

	memcpy(req, &netMgr->wifiParam, sizeof(*req));
	request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_PARAM;
	request.data = req;
	request.len = sizeof(*req);
	SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
}

static int NetMgrSetApAcsConfig(NetMgr *netMgr, HsvcNetMgrAcsConfigReq *req)
{
	if (!req)
		return -EINVAL;
	if (netMgr->wifiModel && !NetMgrAcsSupported(netMgr))
		return -ENOTSUP;
	if (req->config.band != HCCAST_WIFI_FREQ_MODE_24G &&
	    req->config.band != HCCAST_WIFI_FREQ_MODE_5G)
		return -EINVAL;

	netMgr->acsConfig = req->config;
	netMgr->acsConfigValid = true;
	netMgr->wifiParam.hostapInfo.wifiMode = req->config.band;
	if (req->config.band == HCCAST_WIFI_FREQ_MODE_24G)
		netMgr->wifiParam.hostapInfo.channel24G = req->config.channel;
	else
		netMgr->wifiParam.hostapInfo.channel5G = req->config.channel;

	HostapConfig(netMgr);
	if (req->persist)
		NetMgrSaveWifiParam(netMgr);
	if (req->applyNow) {
		int ret;
		if (netMgr->apConf.channel == 0)
			NetMgrStartAcsStatus(netMgr);
		ret = hccast_wifi_mgr_hostap_set_conf(&netMgr->apConf);
		if (ret && netMgr->apConf.channel == 0)
			NetMgrSetAcsError(netMgr, HSVC_NETMGR_ACS_ERR_HOSTAPD_CMD_FAIL,
					  "hostapd apply acs config failed");
		return ret;
	}

	return 0;
}

static void NetMgrFillAcsCaps(NetMgr *netMgr, HsvcNetMgrAcsCaps *caps)
{
	memset(caps, 0, sizeof(*caps));
	caps->band24GSupported = true;
	caps->band5GSupported = netMgr->wifiCaps.is5GSupported;
	if (!NetMgrAcsSupported(netMgr))
		return;

	caps->acsSupported = true;
	caps->countryCodeSupported = true;
	caps->chanlistSupported = true;
	caps->acsExcludeDfsSupported = true;
	caps->apRuntimeReconfigSupported = true;
	snprintf(caps->defaultCountry, sizeof(caps->defaultCountry), "%s", "CN");
}

static void NetMgrDefaultAcsConfig(NetMgr *netMgr, int band,
				   HsvcNetMgrAcsConfig *cfg)
{
	memset(cfg, 0, sizeof(*cfg));
	if (netMgr->acsConfigValid)
		*cfg = netMgr->acsConfig;

	cfg->band = band;
	cfg->channel = 0;
	cfg->ieee80211n = true;
	cfg->ieee80211ax = band == HCCAST_WIFI_FREQ_MODE_5G;
	cfg->ieee80211ac = band == HCCAST_WIFI_FREQ_MODE_5G;
	cfg->acsExcludeDfs = band == HCCAST_WIFI_FREQ_MODE_5G;
	if (!cfg->countryCode[0])
		snprintf(cfg->countryCode, sizeof(cfg->countryCode), "%s", "CN");
	if (!cfg->chanlist[0] && band == HCCAST_WIFI_FREQ_MODE_24G)
		snprintf(cfg->chanlist, sizeof(cfg->chanlist), "%s", "1-13");
}

static int NetMgrTriggerAcs(NetMgr *netMgr, HsvcNetMgrAcsApplyReq *req)
{
	int ret;
	(void)req;

	if (!NetMgrAcsSupported(netMgr))
		return -ENOTSUP;

	if (netMgr->acsConfigValid)
		netMgr->acsConfig.channel = 0;
	if (netMgr->apConf.mode == HCCAST_WIFI_FREQ_MODE_24G)
		netMgr->wifiParam.hostapInfo.channel24G = 0;
	else if (netMgr->apConf.mode == HCCAST_WIFI_FREQ_MODE_5G)
		netMgr->wifiParam.hostapInfo.channel5G = 0;
	HostapConfig(netMgr);

	NetMgrStartAcsStatus(netMgr);
	ret = hccast_wifi_mgr_hostap_set_conf(&netMgr->apConf);
	if (ret)
		NetMgrSetAcsError(netMgr, HSVC_NETMGR_ACS_ERR_HOSTAPD_CMD_FAIL,
				  "hostapd trigger acs failed");

	return ret;
}

static int WpasSwitchWorkMode(int mode)
{
	char ap_ifname[32] = "wlan0";
	char sta_ifname[32] = "wlan0";

	if (WPAS_WORK_MODE_P2PSTA == mode) {
		// ! P2P+STA

		if (hccast_wifi_mgr_get_hostap_status()) {
			hccast_wifi_mgr_hostap_stop();
		}
#ifdef __HCRTOS__
		if (g_netMgr->wpasState == WPAS_WORK_MODE_P2P) {
			hccast_wifi_wpa_stop();
		}

		if (!hccast_wifi_mgr_get_station_status()) {
			hccast_wifi_mgr_enter_sta_mode();
		}
#endif

		// Aic 8800D
		if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model()) {
			hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
			hccast_wifi_mgr_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
			hccast_net_set_if_updown(ap_ifname, HCCAST_NET_IF_DOWN);
			hccast_net_set_if_updown(sta_ifname, HCCAST_NET_IF_UP);
		}

		g_netMgr->wpasState = WPAS_WORK_MODE_P2PSTA;
	} else if (WPAS_WORK_MODE_P2PAP == mode) {
		// ! P2P+AP
#ifdef __HCRTOS__
		if (hccast_wifi_mgr_get_station_status()) {
			hccast_wifi_mgr_exit_sta_mode();
		}

		if (g_netMgr->wpasState == WPAS_WORK_MODE_P2P) {
			hccast_wifi_wpa_stop();
		}
#endif
		// Aic 8800D
		if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model()) {
			hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
			hccast_wifi_mgr_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
			hccast_net_set_if_updown(sta_ifname, HCCAST_NET_IF_DOWN);
			hccast_net_set_if_updown(ap_ifname, HCCAST_NET_IF_UP);
		}

		hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
		hccast_net_ifconfig(ap_ifname, HCCAST_HOSTAP_IP, HCCAST_HOSTAP_MASK, HCCAST_HOSTAP_GW);

		if (!hccast_wifi_mgr_get_hostap_status()) {
			hccast_wifi_mgr_hostap_start();
		} else if (2 == hccast_wifi_mgr_get_hostap_status()) { // current status is disable
			hccast_wifi_mgr_hostap_enable();
#ifdef __HCRTOS__
			hccast_wifi_mgr_udhcpd_stop();
			hccast_wifi_mgr_udhcpd_start();
#endif
		}

		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		HsvcNetMgrNotifyTopic notify = {0};
		notify.notifyType = HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		g_netMgr->wpasState = WPAS_WORK_MODE_P2PAP;
	} else if (WPAS_WORK_MODE_P2P == mode) {
		// ! P2P
		if (hccast_wifi_mgr_get_hostap_status()) {
			hccast_wifi_mgr_hostap_stop();
		}
#ifdef __HCRTOS__
		if (hccast_wifi_mgr_get_station_status()) {
			hccast_wifi_mgr_exit_sta_mode();
		}
		hccast_wifi_wpa_start();
#endif

		g_netMgr->wpasState = WPAS_WORK_MODE_P2P;
	} else if (WPAS_WORK_MODE_NONE == mode) {
		//! NONE
		if (hccast_wifi_mgr_get_hostap_status()) {
			hccast_wifi_mgr_hostap_stop();
		}
#ifdef __HCRTOS__
		if (hccast_wifi_mgr_get_station_status()) {
			hccast_wifi_mgr_exit_sta_mode();
		}

		hccast_wifi_wpa_stop();

		g_netMgr->wpasState = WPAS_WORK_MODE_NONE;
#endif
	}
	return 0;
}

static int HccastP2PCallback(hccast_p2p_state_e state, void *param1, void *param2)
{
	(void) param1;
	(void) param2;
	printf("state: %d\r\n", state);

	switch (state) {
	case HCCAST_P2P_STATE_CONNECTING: {
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_P2P_CONNECTING);
		g_netMgr->isLastP2pConnect = true;
#ifdef __linux__
		SwitchP2pSvc();
#endif
		break;
	}
	case HCCAST_P2P_STATE_GOT_IP: {
		uint32_t *ip = (uint32_t *)param1;
		if (ip) {
			HsmEvent ev = {
				.eventId = NETMGR_EV_P2P_CONNECTED,
				.len = 0,
				.data = (void *) *ip,
			};

			HsmSendEvent(g_netMgr->sm, &ev);
		}
		break;
	}
	case HCCAST_P2P_STATE_CONNECT_FAILED:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_P2P_CONNECT_FAIL);
		break;
	case HCCAST_P2P_STATE_DISCONNECTED: {
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_P2P_DISCONNECTED);
		break;
	}
	case HCCAST_P2P_STATE_LISTEN:
		break;
	default:
		break;
	}
}

#ifdef CONFIG_HSVC_BT_HBT_USB
static int P2PEnable(void);
static int P2PListenPauseLocked(const char *tag)
{
	const char *t = tag ? tag : "hold";

	if (!g_netMgr)
		return -1;

	g_netMgr->p2pListenHoldByBt = true;
	/* Stop long-listen / FIND before uninit so ROC retries do not keep firing. */
	hccast_wifi_mgr_p2p_send_cmd("P2P_STOP_FIND");
	if (hccast_wifi_mgr_p2p_get_enable()) {
		hccast_wifi_mgr_p2p_set_enable(false);
		hccast_wifi_mgr_p2p_uninit();
	}
	hsvc_log(HSVC_LL_NOTICE,
		"[P2P_LISTEN_HOLD] pause (%s) SVC_P2P=%d (keep bitmap for resume)\n",
		t, (g_netMgr->svcBitmap & SVC_P2P) ? 1 : 0);
	return 0;
}

static int P2PListenResumeLocked(const char *tag)
{
	const char *t = tag ? tag : "release";

	if (!g_netMgr)
		return -1;

	g_netMgr->p2pListenHoldByBt = false;
	hsvc_log(HSVC_LL_NOTICE,
		"[P2P_LISTEN_HOLD] release (%s) SVC_P2P=%d -> P2PEnable\n",
		t, (g_netMgr->svcBitmap & SVC_P2P) ? 1 : 0);
	return P2PEnable();
}
#endif

static int P2PEnable(void)
{
	hccast_wifi_p2p_param_t p2p_param = {
		.state_cb = HccastP2PCallback,
	};

	if (!(g_netMgr->svcBitmap & SVC_P2P)) {
		return 0;
	}

#ifdef CONFIG_HSVC_BT_HBT_USB
	if (g_netMgr->p2pListenHoldByBt) {
		return 0;
	}
#endif

	if (g_netMgr->svcBitmap & SVC_AIRP2P) {
		snprintf(p2p_param.device_name, sizeof(p2p_param.device_name), "%.59s_p2p", g_netMgr->netInfo.deviceName);
	} else {
		snprintf(p2p_param.device_name, sizeof(p2p_param.device_name), "%.58s_mira", g_netMgr->netInfo.deviceName);
	}

	if (g_netMgr->svcBitmap & SVC_AIRP2P) {
		p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
	} else {
		int ch = 0;
		if (!g_netMgr->wifiCaps.isP2pOnlySupported)
			ch = hccast_wifi_mgr_get_current_freq();
		if (ch > 0) {
			if (hccast_wifi_mgr_get_hostap_status()) {
				// Some Special models P2P listen channel must be consistent with AP
				if (HCCAST_NET_WIFI_ATBM6132C == hccast_wifi_mgr_get_wifi_model()) {
					p2p_param.listen_channel = ch == 6 ? 1 : 6;
				} else if (1 == ch || 6 == ch || 11 == ch) {
					p2p_param.listen_channel = ch;
				} else {
					p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
				}
			} else if (ch >= 36) {
				p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
			} else if (ch >= 1 && ch < 6) {
				p2p_param.listen_channel = 6;
			} else if (ch >= 6 && ch < 11) {
				p2p_param.listen_channel = 11;
			} else if (ch >= 11 && ch <= 14) {
				p2p_param.listen_channel = 6;
			} else {
				p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
			}

			if (HCCAST_NET_WIFI_ECR6600U == hccast_wifi_mgr_get_wifi_model()) {
				p2p_param.listen_channel = ch;
			}
		} else {
			p2p_param.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
		}
	}

	hccast_net_set_if_updown("p2p0", HCCAST_NET_IF_UP);

	if (!hccast_wifi_mgr_p2p_get_enable()) {
		char p2p_ifname[32] = "P2P0";
		hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
		hccast_net_ifconfig(p2p_ifname, "128.0.0.1", "255.0.0.0", NULL);
		hccast_wifi_mgr_p2p_init(&p2p_param);
		hccast_wifi_mgr_p2p_set_enable(true);
	}
	return 0;
}

static int P2PDisable(void)
{
	if (!(g_netMgr->svcBitmap & SVC_P2P)) {
		return 0;
	}

	if (hccast_wifi_mgr_p2p_get_enable()) {
		hccast_wifi_mgr_p2p_set_enable(false);
		hccast_wifi_mgr_p2p_uninit();
	}

	hccast_net_set_if_updown("p2p0", HCCAST_NET_IF_DOWN);

	return 0;
}

static void NetMgrAirp2pMacFilter(uint32_t op)
{
#ifdef __HCRTOS__
	if (!g_netMgr)
		return;
	if (!(g_netMgr->svcBitmap & SVC_AIRP2P))
		return;
	if (!g_netMgr->wifiModel ||
	    g_netMgr->wifiModel->type != HCCAST_NET_WIFI_8800D)
		return;
	if (!g_netMgr->netInfo.airp2pIfname[0])
		return;

	switch (op) {
	case HSVC_NETMGR_AIRP2P_MAC_FILTER_CAST_ENTER:
		hccast_net_mac_filter_cast_enter(g_netMgr->netInfo.airp2pIfname);
		break;
	case HSVC_NETMGR_AIRP2P_MAC_FILTER_CAST_LEAVE:
		hccast_net_mac_filter_cast_leave(g_netMgr->netInfo.airp2pIfname);
		break;
	case HSVC_NETMGR_AIRP2P_MAC_FILTER_SET_WIDE:
		hccast_net_mac_filter_set_wide(g_netMgr->netInfo.airp2pIfname);
		break;
	default:
		break;
	}
#else
	(void)op;
#endif
}

static void SwitchAirp2pSvc(void)
{
#ifdef __linux__
	g_netMgr->operationOfPeriodic &= ~PERIODIC_P2P_SWITCH_CHANNEL;

	int state = 0;
	if (g_netMgr->airCb.setStateCb) {
		g_netMgr->airCb.setStateCb(&state, NULL);
	}

	state = 1;
	if (g_netMgr->airCb.setStateCb) {
		g_netMgr->airCb.setStateCb(&state, NULL);
	}

	if (g_netMgr->airCb.switchChCb) {
		g_netMgr->airCb.switchChCb(NULL, NULL);
	}

	P2PDisable();
#else
	if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model()) {
		P2PDisable();
	}
#endif
}

#ifdef __linux__
static void SwitchP2pSvc(void)
{
	g_netMgr->operationOfPeriodic  &= ~PERIODIC_P2P_SWITCH_CHANNEL;
	if (g_netMgr->airCb.stopAirp2pCb) {
		g_netMgr->airCb.stopAirp2pCb(NULL, NULL);
	}
}

static void SwitchRestore(void)
{
	g_netMgr->operationOfPeriodic |= PERIODIC_P2P_SWITCH_CHANNEL;

	if (g_netMgr->wifiIsInAirP2p) {
		// P2PEnable();
	} else {
		// if (g_netMgr->airCb.stopAirp2pCb) {
		// 	g_netMgr->airCb.stopAirp2pCb(NULL, NULL);
		// }
	}
}

static void ChSwitch2Airp2p(void)
{
	hccast_wifi_mgr_p2p_send_cmd("P2P_STOP_FIND");

	int state = 1;
	if (g_netMgr->airCb.setStateCb) {
		g_netMgr->airCb.setStateCb(&state, NULL);
	}

	if (g_netMgr->airCb.switchChCb) {
		g_netMgr->airCb.switchChCb(NULL, NULL);
	}
}

static void ChSwitch2P2p(void)
{
	hccast_wifi_mgr_p2p_send_cmd("P2P_LISTEN");
	int state = 0;
	if (g_netMgr->airCb.setStateCb) {
		g_netMgr->airCb.setStateCb(&state, NULL);
	}
}
#endif

static bool Airp2pDetectException(void)
{
	bool ret = false;

#if defined(__linux__)
	int fd = -1;
	char tmp[20] = {0};
	int len = 0;

	fd = open("/proc/net/hc/airp2p_exception", O_RDWR);
	if (fd < 0) {
		printf("%s open error.\n", __func__);
		return false;
	}

	len = read(fd, tmp, sizeof(tmp));
	if (len > 0) {
		if (!strncmp("1", tmp, 1)) {
			printf("Detect wifi exception, restore wifi device\n");
			write(fd, "0", 1);
			ret = true;
		}
	}

	close(fd);
#else
#if defined(CONFIG_HSVC_NETMGR_AIC8800D)
	extern int aicwf_wifi_get_exception(void);
	ret = aicwf_wifi_get_exception() > 2 ? true : false;
#elif defined(NETMGR_RTL_WIFI_SUPPORT)
	struct ifreq ifr;
	int skfd;

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		printf("%s socket error.\n", __func__);
		return false;
	}

	strncpy(ifr.ifr_name, g_netMgr->netInfo.airp2pIfname, IFNAMSIZ);
	ifr.ifr_metric = 0;
	if (ioctl(skfd, SIOCDEVPRIVATE + 6, &ifr) < 0) {
		printf("%s Detect wifi exception fail.\n", __func__);
		close(skfd);
		return false;
	}

	if (ifr.ifr_metric) {
		printf("Detect wifi exception, restore wifi device\n");
		ifr.ifr_metric = 0;
		ret = true;
		if (ioctl(skfd, SIOCDEVPRIVATE + 7, &ifr) < 0) {
			printf("%s Reset wifi exception fail.\n", __func__);
		}
	}

	close(skfd);
#endif
#endif
	return ret;
}

static int GetAirp2pConnectChannel(char *ifname)
{
#ifdef __HCRTOS__
	int ret = 0;
    struct ifreq ifr;
    int skfd;

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
        printf("%s socket error.\n", __func__);
        return 0;
    }

    strncpy(ifr.ifr_name, ifname, IFNAMSIZ);
    ifr.ifr_metric = 0;
    if (ioctl(skfd, IW_PRIV_AIRP2P_GET_CH, &ifr) < 0) {
        printf("%s fail.\n", __func__);
        close(skfd);
        return 0;
    }

    printf("%s: %d\n", __func__, ifr.ifr_metric);
    if (ifr.ifr_metric < 0) {
        close(skfd);
        return 0;
    }
    close(skfd);
    return ifr.ifr_metric;

#else
	return 0;
#endif
}

static int64_t get_time_usec(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

static int thread_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, int time_us)
{
	int64_t t = get_time_usec() + time_us;
	struct timespec tv = { .tv_sec = t / 1000000, .tv_nsec = (t % 1000000) * 1000 };
	int ret = pthread_cond_timedwait(cond, mutex, &tv);
	return ret;
}

static void NetMgrLock(NetMgr *netMgr)
{
	pthread_mutex_lock(&netMgr->netMtx);
}

static int NetMgrWait(NetMgr *netMgr, int timeout)
{
	int ret = 0;
	//pthread_mutex_lock(&netMgr->netMtx);
	if (timeout > 0)
		ret = thread_timedwait(&netMgr->cond, &netMgr->netMtx, timeout * 1000);
	else
		pthread_cond_wait(&netMgr->cond, &netMgr->netMtx);
	pthread_mutex_unlock(&netMgr->netMtx);
	return (ret == 0) ? EC_SUCCESS : EC_TIMEOUT;
}

static void NetMgrWakeup(NetMgr *netMgr)
{
	pthread_mutex_lock(&netMgr->netMtx);
	pthread_cond_signal(&netMgr->cond);
	pthread_mutex_unlock(&netMgr->netMtx);
}

static NetMgrApInfo *NewApConnecting(NetMgr *netMgr, HsvcNetMgrWifiConnectReq *req)
{
	NetMgrApInfo *ret = netMgr->apConnecting; /* Re-use the current one */
	if (!ret)
		ret = calloc(1, sizeof(*ret));
	if (!ret)
		return NULL;
	unsigned int ssidHash = BKDRHash(req->ssid, 0);
	ret->ssidHash = ssidHash;
	NetMgrApInfo *item, *next, *found = NULL, *found2 = NULL;
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		if (ssidHash == item->ssidHash) {
			found = item;
			break;
		}
	}

	hlist_for_each_entry_safe(item, next, &netMgr->apScannedListHead, list) {
		if (ssidHash == item->ssidHash) {
			found2 = item;
			break;
		}
	}

	// add duplicated flag for timeout longer than 25s
	if (found2) {
		if (!hlist_empty_careful(&found2->duplicatedListHead)) {
			ret->isDuplicated = true;
		} else {
			ret->isDuplicated = false;
		}
	} else {
		ret->isDuplicated = true;
	}

	if (found) {
		memcpy(&ret->info, &found->info, sizeof(ret->info));
		if (req->forceUpdatePwd)
			strncpy(ret->info.pwd, req->pwd, sizeof(ret->info.pwd));
		return ret;
	}

	if (found2) {
		memcpy(&ret->info, &found2->info, sizeof(ret->info));
		strncpy(ret->info.pwd, req->pwd, sizeof(ret->info.pwd));
		return ret;
	}
	memset(&ret->info, 0, sizeof(ret->info));
	strncpy(ret->info.ssid, req->ssid, sizeof(ret->info.ssid));
	strncpy(ret->info.pwd, req->pwd, sizeof(ret->info.pwd));
	ret->info.encryptMode = ConvertEncryptModeToHccast(req->encryptMode);
	ret->info.special_ap = 1;
	return ret;
}

static int SortByQuality(void *priv, struct hlist_head *a, struct hlist_head *b)
{
	(void)priv;
	NetMgrApInfo *ela, *elb;
	ela = hcontainer_of(a, NetMgrApInfo, list);
	elb = hcontainer_of(b, NetMgrApInfo, list);
	return (int)(elb->info.quality - ela->info.quality);
}

static int SortByConnectOrder(void *priv, struct hlist_head *a, struct hlist_head *b)
{
	(void)priv;
	NetMgrApInfo *ela, *elb;
	ela = hcontainer_of(a, NetMgrApInfo, list);
	elb = hcontainer_of(b, NetMgrApInfo, list);
	return (int)(elb->connectOrder - ela->connectOrder);
}

static void UpdateScannedApList(NetMgr *netMgr)
{
	if (!netMgr->apScanResult)
		netMgr->apScanResult = calloc(1, sizeof(hccast_wifi_scan_result_t));
	if (!netMgr->apScanResult)
		return;
	hccast_wifi_mgr_get_scan_result(netMgr->apScanResult);
	NetMgrApInfo *item, *next;
	hlist_for_each_entry_safe(item, next, &netMgr->apScannedListHead, list) {
		NetMgrApInfo *i, *n;
		hlist_for_each_entry_safe(i, n, &item->duplicatedListHead, list) {
			hlist_del(&i->list);
			free(i);
		}
		hlist_del(&item->list);
		free(item);
	}

	for (int i = 0; i < netMgr->apScanResult->ap_num; i++) {
		NetMgrApInfo *newAp = calloc(1, sizeof(NetMgrApInfo));
		if (!newAp)
			break;
		INIT_HLIST_HEAD(&newAp->duplicatedListHead);
		memcpy(&newAp->info, &netMgr->apScanResult->apinfo[i], sizeof(hccast_wifi_ap_info_t));
		newAp->ssidHash = BKDRHash(newAp->info.ssid, 0);
		NetMgrApInfo *item, *next, *found = NULL;
		hlist_for_each_entry_safe(item, next, &netMgr->apScannedListHead, list) {
			if (item->ssidHash == newAp->ssidHash) {
				found = item;
				break;
			}
		}
		if (found)
			hlist_add_tail(&newAp->list, &found->duplicatedListHead);
		else
			hlist_add_tail(&newAp->list, &netMgr->apScannedListHead);

		found = NULL;
		hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
			if (item->ssidHash == newAp->ssidHash) {
				found = item;
				break;
			}
		}
		if (found) {
			found->info.encryptMode = newAp->info.encryptMode;
			found->info.quality = newAp->info.quality;
		}
	}

	hlist_sort(NULL, &netMgr->apScannedListHead, SortByQuality);

	printf("Scan finished found AP (%d)\r\n", netMgr->apScanResult->ap_num);
	hlist_for_each_entry_safe(item, next, &netMgr->apScannedListHead, list) {
		printf(" - ssid: %s (quality %d)\r\n", item->info.ssid, item->info.quality);
	}
}

static bool AddSavedAp(NetMgr *netMgr)
{
	NetMgrApInfo *item, *next, *found = NULL;
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		item->isConnected = false;
		if (item->ssidHash == netMgr->apConnecting->ssidHash)
			found = item;
	}
	if (found) {
		memcpy(found->info.pwd, netMgr->apConnecting->info.pwd, sizeof(found->info.pwd));
		free(netMgr->apConnecting);
		netMgr->apConnecting = NULL;
		found->isSaved = true;
		found->isConnected = true;
		if (found == hlist_first_entry(&netMgr->apSavedListHead, typeof(*item), list) && found->isAutoConnect)
			return false;
		found->isAutoConnect = true;
		found->connectOrder = ++netMgr->connectOrder;
		hlist_sort(NULL, &netMgr->apSavedListHead, SortByConnectOrder);
		return true;
	} else {
		netMgr->apConnecting->isSaved = true;
		netMgr->apConnecting->isConnected = true;
		netMgr->apConnecting->isAutoConnect = true;
		netMgr->apConnecting->connectOrder = ++netMgr->connectOrder;
		hlist_add(&netMgr->apConnecting->list, &netMgr->apSavedListHead);
		netMgr->numSavedAp++;
		netMgr->apConnecting = NULL;
		if (netMgr->numSavedAp > CONFIG_HSVC_NETMGR_MAX_SAVED_AP) {
			item = hlist_last_entry(&netMgr->apSavedListHead, typeof(*item), list);
			hlist_del(&item->list);
			free(item);
			netMgr->numSavedAp--;
		}

		return true;
	}
}

static bool DelSaveAp(NetMgr *netMgr)
{
	bool ret = false;
	unsigned int ssidHash = BKDRHash(netMgr->delSaveAPReq.ssid, 0);
	NetMgrApInfo *item, *next;
	hlist_for_each_entry(item, &netMgr->apSavedListHead, list) {
		if (item->ssidHash == ssidHash) {
			hlist_del(&item->list);
			free(item);
			netMgr->numSavedAp--;
			ret = true;
			break;
		}
	}

	return ret;
}

static void UpdateSavedApList(NetMgr *netMgr, int op)
{
	bool needSaveProp = true;
	NetMgrApInfo *item, *next, *found = NULL;
	if (SAVE_AP_LIST_ADD == op) {
		if (!netMgr->apConnecting)
			return;
		needSaveProp = AddSavedAp(netMgr);
	} else if (SAVE_AP_LIST_DEL == op) {
		if (strlen(netMgr->delSaveAPReq.ssid) == 0)
			return;
		needSaveProp = DelSaveAp(netMgr);

		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		HsvcNetMgrNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_DEL_SAVE_AP;
		strncpy(notify.ssid, netMgr->delSaveAPReq.ssid, sizeof(notify.ssid));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	} else if (SAVE_AP_LIST_NONE == op) {
		// update flash
		needSaveProp = true;
	}

	if (!needSaveProp)
		return;

	HsvcPropertyWifiParam *req = malloc(sizeof(*req));
	if (!req)
		return;
	g_netMgr->wifiParam.apNum = 0;
	memset(&g_netMgr->wifiParam.apInfo, 0, sizeof(g_netMgr->wifiParam.apInfo));
	int i = 0;
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		memcpy(g_netMgr->wifiParam.apInfo[i].ssid, item->info.ssid, sizeof(item->info.ssid));
		memcpy(g_netMgr->wifiParam.apInfo[i].pwd, item->info.pwd, sizeof(item->info.pwd));
		g_netMgr->wifiParam.apInfo[i].encryptMode = ConvertEncryptModeToProperty(item->info.encryptMode);
		g_netMgr->wifiParam.apInfo[i].isHidden = item->info.special_ap ? 1 : 0;
		g_netMgr->wifiParam.apInfo[i].isAutoConnect = item->isAutoConnect;
		g_netMgr->wifiParam.apNum++;
		i++;
	}

	memcpy(req, &g_netMgr->wifiParam, sizeof(*req));
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_PARAM;
	request.data = req;
	request.len = sizeof(*req);
	SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
}

enum {
	NETMGR_WPS_ROLE_NONE = 0,
	NETMGR_WPS_ROLE_HOSTAP = 1,
	NETMGR_WPS_ROLE_STA = 2,
};

static volatile int g_wps_busy;
static volatile int g_wps_cancel;
static volatile int g_wps_role;
static int g_wps_timeout_ms;
static char g_wps_bssid[18];
static pthread_t g_wps_tid;

static void NetMgrWpsPublish(HsvcNetMgrNotifyType type, const char *ssid)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	notify.notifyType = type;
	if (ssid)
		strncpy(notify.ssid, ssid, sizeof(notify.ssid) - 1);
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static void NetMgrWpsSaveStaCred(NetMgr *netMgr, const hccast_wifi_wps_cred_t *cred)
{
	HsvcNetMgrWifiConnectReq req;

	if (!netMgr || !cred || !cred->ssid[0])
		return;

	memset(&req, 0, sizeof(req));
	strncpy(req.ssid, cred->ssid, sizeof(req.ssid) - 1);
	strncpy(req.pwd, cred->psk, sizeof(req.pwd) - 1);
	req.autoConnect = true;
	req.forceUpdatePwd = true;
	req.encryptMode = HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2;

	netMgr->apConnecting = NewApConnecting(netMgr, &req);
	if (!netMgr->apConnecting) {
		printf("[netmgr][wps] NewApConnecting failed\n");
		return;
	}
	UpdateSavedApList(netMgr, SAVE_AP_LIST_ADD);

	/* Keep display-test default SSID in sync. */
	strncpy(netMgr->devName, cred->ssid, sizeof(netMgr->devName) - 1);
	(void)SaveDevNameProp(netMgr->devName);
	printf("[netmgr][wps] saved ssid=%s psk_len=%u\n",
	       cred->ssid, (unsigned)strlen(cred->psk));
}

static void *NetMgrWpsHostapWaitThread(void *arg)
{
	(void)arg;
	int waited = 0;
	char status[512];

	while (!g_wps_cancel && waited < g_wps_timeout_ms) {
		memset(status, 0, sizeof(status));
		if (hccast_wifi_mgr_hostap_wps_get_status(status, sizeof(status)) == 0) {
			if (strstr(status, "Success") || strstr(status, "SUCCESS")) {
				printf("[netmgr][wps] hostap success:\n%s\n", status);
				NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_SUCCESS,
						 g_netMgr ? g_netMgr->apConf.ssid : NULL);
				g_wps_busy = 0;
				g_wps_role = NETMGR_WPS_ROLE_NONE;
				return NULL;
			}
			if (strstr(status, "Timed-out") || strstr(status, "Failed") ||
			    strstr(status, "Overlap")) {
				printf("[netmgr][wps] hostap fail:\n%s\n", status);
				NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_FAIL, NULL);
				g_wps_busy = 0;
				g_wps_role = NETMGR_WPS_ROLE_NONE;
				return NULL;
			}
		}
		usleep(1000 * 1000);
		waited += 1000;
	}

	if (g_wps_cancel) {
		(void)hccast_wifi_mgr_hostap_wps_cancel();
		NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_FAIL, NULL);
	} else {
		(void)hccast_wifi_mgr_hostap_wps_cancel();
		NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_TIMEOUT, NULL);
	}
	g_wps_busy = 0;
	g_wps_role = NETMGR_WPS_ROLE_NONE;
	return NULL;
}

static void *NetMgrWpsStaWaitThread(void *arg)
{
	(void)arg;
	int waited = 0;
	hccast_wifi_status_result_t st;
	hccast_wifi_wps_cred_t cred;

	while (!g_wps_cancel && waited < g_wps_timeout_ms) {
		memset(&st, 0, sizeof(st));
		if (hccast_wifi_mgr_sta_get_status(&st) == 0) {
			printf("[netmgr][wps] sta state=%s key_mgmt=%s ssid=%s\n",
			       st.wpa_state, st.key_mgmt, st.ssid);
			if (strcmp(st.wpa_state, "COMPLETED") == 0 &&
			    strstr(st.key_mgmt, "WPS") == NULL) {
				if (hccast_wifi_mgr_sta_wps_get_cred(&cred) == 0) {
					NetMgrWpsSaveStaCred(g_netMgr, &cred);
					NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_SUCCESS, cred.ssid);
				} else {
					/* Connected but cannot read psk; still notify with ssid. */
					NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_SUCCESS, st.ssid);
				}
				g_wps_busy = 0;
				g_wps_role = NETMGR_WPS_ROLE_NONE;
				return NULL;
			}
		}
		usleep(1000 * 1000);
		waited += 1000;
	}

	if (g_wps_cancel) {
		(void)hccast_wifi_mgr_sta_wps_cancel();
		NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_FAIL, NULL);
	} else {
		(void)hccast_wifi_mgr_sta_wps_cancel();
		NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_TIMEOUT, NULL);
	}
	g_wps_busy = 0;
	g_wps_role = NETMGR_WPS_ROLE_NONE;
	return NULL;
}

static int NetMgrStartHostapWpsPbc(NetMgr *netMgr, const HsvcNetMgrWpsPbcReq *req)
{
	int ret;
	pthread_attr_t attr;

	(void)netMgr;
	if (g_wps_busy)
		return -EBUSY;

	g_wps_cancel = 0;
	g_wps_timeout_ms = (req && req->timeoutMs > 0) ? req->timeoutMs : 120000;
	g_wps_role = NETMGR_WPS_ROLE_HOSTAP;
	g_wps_busy = 1;

	ret = hccast_wifi_mgr_hostap_wps_pbc();
	if (ret != 0) {
		g_wps_busy = 0;
		g_wps_role = NETMGR_WPS_ROLE_NONE;
		NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_FAIL, NULL);
		return ret;
	}

	NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_PBC_ACTIVE, NULL);
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&g_wps_tid, &attr, NetMgrWpsHostapWaitThread, NULL) != 0) {
		pthread_attr_destroy(&attr);
		g_wps_busy = 0;
		g_wps_role = NETMGR_WPS_ROLE_NONE;
		return -EAGAIN;
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static int NetMgrStartStaWpsPbc(NetMgr *netMgr, const HsvcNetMgrWpsPbcReq *req)
{
	int ret;
	pthread_attr_t attr;
	const char *bssid = NULL;

	(void)netMgr;
	if (g_wps_busy)
		return -EBUSY;

	g_wps_cancel = 0;
	g_wps_timeout_ms = (req && req->timeoutMs > 0) ? req->timeoutMs : 120000;
	memset(g_wps_bssid, 0, sizeof(g_wps_bssid));
	if (req && req->bssid[0]) {
		strncpy(g_wps_bssid, req->bssid, sizeof(g_wps_bssid) - 1);
		bssid = g_wps_bssid;
	}
	g_wps_role = NETMGR_WPS_ROLE_STA;
	g_wps_busy = 1;

	ret = hccast_wifi_mgr_sta_wps_pbc(bssid);
	if (ret != 0) {
		g_wps_busy = 0;
		g_wps_role = NETMGR_WPS_ROLE_NONE;
		NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_FAIL, NULL);
		return ret;
	}

	NetMgrWpsPublish(HSVC_NETMGR_NOTIFY_WPS_PBC_ACTIVE, NULL);
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&g_wps_tid, &attr, NetMgrWpsStaWaitThread, NULL) != 0) {
		pthread_attr_destroy(&attr);
		g_wps_busy = 0;
		g_wps_role = NETMGR_WPS_ROLE_NONE;
		return -EAGAIN;
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static int NetMgrWpsPbcCancel(void)
{
	g_wps_cancel = 1;
	if (g_wps_role == NETMGR_WPS_ROLE_HOSTAP)
		(void)hccast_wifi_mgr_hostap_wps_cancel();
	else if (g_wps_role == NETMGR_WPS_ROLE_STA)
		(void)hccast_wifi_mgr_sta_wps_cancel();
	return 0;
}

static int HccastWifiMgrCallback(hccast_wifi_event_e event, void *in, void *out)
{
	(void) in;
	(void) out;
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	switch (event) {
	case HCCAST_WIFI_DHCP_DISC: {
		hccast_udhcp_result_t *result = (hccast_udhcp_result_t *)out;
		if (result->stat) {
			hccast_net_ifconfig(result->ifname, result->ip, result->mask, result->gw);
			hccast_net_set_dns(result->ifname, result->dns);
			snprintf(g_netMgr->netInfo.ip, sizeof(g_netMgr->netInfo.ip), "%s", result->ip);
			snprintf(g_netMgr->netInfo.netmask, sizeof(g_netMgr->netInfo.netmask), "%s", result->mask);
			snprintf(g_netMgr->netInfo.gateway, sizeof(g_netMgr->netInfo.gateway), "%s", result->gw);
			snprintf(g_netMgr->netInfo.dns, sizeof(g_netMgr->netInfo.dns), "%s", result->dns);
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT_SUCCESS);
			notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS;
			strncpy(notify.ip, g_netMgr->netInfo.ip, sizeof(notify.ip));
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		} else {
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT_FAIL);
			notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL;
			strncpy(notify.ssid, g_netMgr->lastApConnecting.info.ssid, sizeof(notify.ssid));
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		break;
	}
	case HCCAST_WIFI_PWD_ERROR: {
		if (g_netMgr->lastApConnecting.isDuplicated) {
			printf("%s isDuplicated:%d\r\n", __func__, g_netMgr->lastApConnecting.isDuplicated);
			break;
		}
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT_FAIL);
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR;
		strncpy(notify.ssid, g_netMgr->lastApConnecting.info.ssid, sizeof(notify.ssid));
		memset(g_netMgr->lastApConnecting.info.ssid, 0, sizeof(g_netMgr->lastApConnecting.info.ssid));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
#if 0
	case HCCAST_WIFI_SSID_NOT_FOUND: {
		if (!g_netMgr->lastApConnecting.info.special_ap) {
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT_FAIL);
			notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND;
			strncpy(notify.ssid, g_netMgr->lastApConnecting.info.ssid, sizeof(notify.ssid));
			memset(g_netMgr->lastApConnecting.info.ssid, 0, sizeof(g_netMgr->lastApConnecting.info.ssid));
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		break;
	}
#endif
	case HCCAST_WIFI_DISCONNECT: {
		//HsmLock(g_netMgr->sm);
		if (g_netMgr->isStaConnected) {
			hccast_wifi_mgr_disconnect();
			//HsmSendEventId(g_netMgr->sm, NETMGR_EV_DISCONNECT);
			SetupNewConnectRequest(g_netMgr, NULL);
			if (g_netMgr->connectReq.numReq > 0)
				HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT);
		}
		//HsmUnLock(g_netMgr->sm);
		break;
	}
	case HCCAST_WIFI_HOSTAP_ENABLE: {
		if (g_netMgr->acsStatus.state == HSVC_NETMGR_ACS_STATE_RUNNING ||
		    g_netMgr->apConf.channel == 0)
			NetMgrCompleteAcsStatus(g_netMgr);
		break;
	}
	default:
		break;
	}
	return 0;
}

static int DevicePlugOut(Hsm *sm)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	if (!netMgr->wifiModel)
		return 0;

	if (netMgr->isStaConnected) {
		NetMgrApInfo *item, *next, *apConnected = NULL;
		hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
			item->isConnected = false;
		}
	}

	printf("remove %s\r\n", netMgr->wifiModel->name);
	hccast_wifi_mgr_set_wifi_model(0);

	hccast_wifi_mgr_op_abort();
	hccast_wifi_mgr_uninit();
	WpasSwitchWorkMode(WPAS_WORK_MODE_NONE);

	memset(&netMgr->wifiCaps, 0, sizeof(netMgr->wifiCaps));
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_NETMGR_NOTIFY_DEVICE_REMOVED;
	strncpy(notify.wifiModelName, netMgr->wifiModel->name, sizeof(notify.wifiModelName));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	netMgr->wifiModel = NULL;
	netMgr->isDelayConnect = false;
	netMgr->operationOfPeriodic = 0;
	return HSM_RC_OK;
}

static void SetDeviceCaps(NetMgr *netMgr)
{
	memset(&netMgr->wifiCaps, 0, sizeof(netMgr->wifiCaps));
	switch (netMgr->wifiModel->type) {
	case HCCAST_NET_WIFI_ATBM6132C:
	case HCCAST_NET_WIFI_8800D:
	case HCCAST_NET_WIFI_8733BU:
	case HCCAST_NET_WIFI_8822CU:
		netMgr->wifiCaps.isAirP2pSupported = true;
		netMgr->wifiCaps.isP2pAirP2pSupported = true;
		netMgr->wifiCaps.isP2pAirP2pCoexistAllowed = true;
	case HCCAST_NET_WIFI_8811FTV: // fallthrough
		netMgr->wifiCaps.is5GSupported = true;
	case HCCAST_NET_WIFI_8188FTV: // fallthrough
	case HCCAST_NET_WIFI_ECR6600U:
		netMgr->wifiCaps.isP2pApSupported = true;
		netMgr->wifiCaps.isP2pStaSupported = true;
	default:
		break;
	}

#ifdef __HCRTOS__
	netMgr->wifiCaps.isWpa3Supported = false;
	if (netMgr->wifiModel->type == HCCAST_NET_WIFI_ECR6600U ||
	    netMgr->wifiModel->type == HCCAST_NET_WIFI_8800D)
		netMgr->wifiCaps.isWpa3Supported = true;
#else
	netMgr->wifiCaps.isWpa3Supported = true;
#endif
}

static int GetMacAddrbyName(const char *ifname, unsigned char *mac)
{
	if (mac == NULL || ifname == NULL) {
		printf("%s %d: parameter invalid\n", __func__, __LINE__);
		return -1;
	}

	int skfd;
	struct ifreq ifr;

	if ((skfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
		printf("socket error: %s\n", strerror(errno));
		return -1;
	}

	strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
	ifr.ifr_name[IFNAMSIZ - 1] = '\0';

	if (ioctl(skfd, SIOCGIFHWADDR, &ifr) != 0) {
		printf("%s: ioctl SIOCGIFHWADDR failed for interface %s: %s\n",
		       __func__, ifname, strerror(errno));
		close(skfd);
		return -1;
	}

	memcpy(mac, ifr.ifr_hwaddr.sa_data, 6);

	close(skfd);

	return 0;
}

static int SaveDevNameProp(char *name)
{
	char *devName = (char *)malloc(32);
	if (!devName)
		return -1;
	memcpy(devName, name, sizeof(g_netMgr->devName));

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_DEV_NAME;
	request.data = (void *)devName;
	request.len = sizeof(g_netMgr->devName);
	SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
	return 0;
}

static void DeviceDetect(NetMgr *netMgr)
{
	char path[64];
	for (unsigned i = 0; i < ARRAY_SIZE(wifiSupportList); i++) {
		path[0] = '\0';
		snprintf(path, sizeof(path) - 1, "/dev/bus/usb/%s", wifiSupportList[i].desc);
		FILE *fp = fopen(path, "rb");
		if (!fp) {
			snprintf(path, sizeof(path) - 1, "/dev/bus/sdio/%s", wifiSupportList[i].desc);
			fp = fopen(path, "rb");
		}
		if (!fp)
			continue;
		fclose(fp);

		unsigned char mac[6] = {0};
		char name[32] = {0};
		hccast_wifi_mgr_get_ap_ifname(name, sizeof(name));
		if (GetMacAddrbyName(name, mac) == 0) {
			memcpy(netMgr->netInfo.mac, mac, sizeof(netMgr->netInfo.mac));
			HsmEvent ev = { .eventId = NETMGR_EV_DEVICE_PLUGIN, .len = 0, .data = (void *) &wifiSupportList[i] };
			HsmSendEvent(netMgr->sm, &ev);
			printf("detect wifi model: %s\n", wifiSupportList[i].name);
		}
		memset(mac, 0, sizeof(mac));
		memset(name, 0, sizeof(name));
		hccast_wifi_mgr_get_p2p_ifname(name, sizeof(name));
		if (GetMacAddrbyName(name, mac) == 0)
			memcpy(netMgr->netInfo.p2pMac, mac, sizeof(netMgr->netInfo.p2pMac));
		return;
	}
}

static int GetWifiBusPort(void)
{
	int bus_port = -1;
	int res;
	libusb_device **devs;
	struct libusb_device_descriptor desc;
	int cnt;
	int ret;
	char buf[32] = {0};

	res = libusb_init(NULL);
	libusb_set_option(NULL, LIBUSB_OPTION_LOG_LEVEL, LIBUSB_LOG_LEVEL_WARNING);

	if (res != 0) {
		printf("%s libusb_init failed: %s\n", __func__, libusb_error_name(res));
		return -1;
	}

	cnt = libusb_get_device_list(NULL, &devs);
	if (cnt > 0) {
		for (unsigned int j = 0; j < ARRAY_SIZE(wifiSupportList); j++) {
			for (int i = 0; i < cnt; i++) {
				ret = libusb_get_device_descriptor(devs[i], &desc);
				if (ret != LIBUSB_SUCCESS) {
					printf("Error getting enumerate device descriptor\n");
					continue;
				}

				memset(buf, 0, sizeof(buf));
				snprintf(buf, sizeof(buf), "v%04xp%04x", desc.idVendor, desc.idProduct);

				if (!strcasecmp(wifiSupportList[j].desc, buf)) {
					bus_port = libusb_get_bus_number(devs[i]);
					if (libusb_get_bus_number(devs[i]) == 1) {
						bus_port = 0;
					} else if (libusb_get_bus_number(devs[i]) == 2) {
						bus_port = 1;
					}

					printf("airp2p get wifi bus port: %d\n", bus_port);

					libusb_free_device_list(devs, 1);
					libusb_exit(NULL);
					return bus_port;
				}
			}
		}

		libusb_free_device_list(devs, 1);
	}

	libusb_exit(NULL);
	return bus_port;
}

static void WifiDevicePowerOnoff()
{
	int port = GetWifiBusPort();
	if (port >= 0) {
#ifdef __HCRTOS__
		hcusb_set_mode(port, MUSB_PERIPHERAL);
		usleep(100 * 1000);
		hcusb_set_mode(port, MUSB_HOST);
#else
		int fd = -1;
		if (port == 0) {
			fd = open("/sys/devices/platform/soc/18844000.usb/musb-hdrc.0.auto/mode", O_RDWR);
		} else if (port == 1) {
			fd = open("/sys/devices/platform/soc/18850000.usb/musb-hdrc.1.auto/mode", O_RDWR);
		}

		if (fd > 0) {
			write(fd, "peripheral", strlen("peripheral"));
			usleep(100 * 1000);
			write(fd, "host", strlen("host"));
			close(fd);
		}
#endif
	}
}

static HsmState NetMgrStateStart(Hsm *sm)
{
	(void) sm;
	printf("%s()\r\n", __func__);
	// HsmEnableTrace(sm, true);

	return HSVC_NETMGR_STATE_NODEVICE;
}

static int HostapConfig(NetMgr *netMgr)
{
	udhcp_conf_t udhcpd_conf = {
		.func               = NULL, // use hccast default cb, otherwise, use user defined cb
		.ifname             = UDHCP_IF_WLAN0,
		.ip_start_def       = CONFIG_HSVC_NETMGR_AP_IP_POOL_START,
		.ip_end_def         = CONFIG_HSVC_NETMGR_AP_IP_POOL_END,
		.ip_host_def        = CONFIG_HSVC_NETMGR_AP_HOST,
		.subnet_mask_def    = "255.255.255.0",
	};

	hccast_wifi_mgr_set_udhcpd_conf(udhcpd_conf);

	memset(&g_netMgr->apConf, 0, sizeof(g_netMgr->apConf));
	g_netMgr->apConf.hcar_en = 0;
	g_netMgr->apConf.mode = HCCAST_WIFI_FREQ_MODE_24G;
	g_netMgr->apConf.channel = CONFIG_HSVC_NETMGR_AP_24G_CH;
	snprintf(g_netMgr->apConf.ssid, sizeof(g_netMgr->apConf.ssid), "netMgr");
	snprintf(g_netMgr->apConf.pwd, sizeof(g_netMgr->apConf.pwd), "%s", CONFIG_HSVC_NETMGR_AP_PWD);

	g_netMgr->apConf.mode = netMgr->wifiParam.hostapInfo.wifiMode;
	if (netMgr->wifiParam.hostapInfo.wifiMode == HCCAST_WIFI_FREQ_MODE_24G) {
		g_netMgr->apConf.channel = netMgr->wifiParam.hostapInfo.channel24G;
	} else if (netMgr->wifiParam.hostapInfo.wifiMode == HCCAST_WIFI_FREQ_MODE_5G) {
		g_netMgr->apConf.channel = netMgr->wifiParam.hostapInfo.channel5G;
	}

	if (strlen(netMgr->wifiParam.hostapInfo.pwd) > 0)
		memcpy(g_netMgr->apConf.pwd, netMgr->wifiParam.hostapInfo.pwd, strlen(g_netMgr->apConf.pwd));

#ifdef CONFIG_HSVC_CAST_ICAR
	g_netMgr->apConf.hcar_en = 1;
#endif

	snprintf(g_netMgr->apConf.ssid, sizeof(g_netMgr->apConf.ssid), "%s", netMgr->netInfo.deviceName);
	NetMgrApplyAcsConfigToApConf(netMgr);

#ifdef __HCRTOS__
	hccast_wifi_mgr_hostap_store_conf(&g_netMgr->apConf);
#else
	hccast_wifi_mgr_hostap_set_conf(&g_netMgr->apConf);
#endif
}

static int StaConfig(NetMgr *netMgr)
{
	static udhcp_conf_t udhcpc_conf = {
#ifdef CONFIG_HSVC_NETMGR_AIC8800D
		.ifname = UDHCP_IF_WLAN1,
#else
		.ifname = UDHCP_IF_WLAN0,
#endif
		.option = UDHCPC_ABORT_IF_NO_LEASE,
	};

	snprintf(udhcpc_conf.priv.hostname, sizeof(udhcpc_conf.priv.hostname), "%s", netMgr->netInfo.deviceName);
	hccast_wifi_mgr_set_udhcpc_conf(udhcpc_conf);
}

static int NoDeviceEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	HsmSetPeriodic(sm, 500);
}

static int DeviceActivatedEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	netMgr->operationOfPeriodic &= ~PERIODIC_WIFI_CHECK_CONNECTED;
	HsmSetPeriodic(sm, 500);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED;
	strncpy(notify.wifiModelName, netMgr->wifiModel->name, sizeof(notify.wifiModelName));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int StaConnectingEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	printf("connect ap\r\n");
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	WpasSwitchWorkMode(WPAS_WORK_MODE_STA);
	HsmSetPeriodic(sm, 200);
	HsmSetMaxStayTime(sm, 25000, HSM_ST_PREVIOUS);
	if (netMgr->connectReq.currReq >= netMgr->connectReq.numReq)
		return HSM_RC_ERROR;

	HsvcNetMgrWifiConnectReq *req = &netMgr->connectReq.apConnectReq[netMgr->connectReq.currReq];
	netMgr->apConnecting = NewApConnecting(netMgr, req);

	if (!netMgr->apConnecting)
		return HSM_RC_ERROR;

	netMgr->lastApConnecting = *netMgr->apConnecting;
	if (netMgr->lastApConnecting.info.special_ap)
		HsmSetMaxStayTime(sm, 45000, HSM_ST_PREVIOUS);
	netMgr->connectReq.currReq++;
	netMgr->operationOfPeriodic |= PERIODIC_WIFI_CHECK_CONNECTED;
	hccast_wifi_mgr_connect(&netMgr->apConnecting->info);
	return HSM_RC_OK;
}

static int StaScanningEnter(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	printf("scan ap\r\n");
	WpasSwitchWorkMode(WPAS_WORK_MODE_STA);
	hccast_wifi_mgr_scan();
	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}

static int P2pStaConnectingEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	int ret = HSM_RC_ERROR;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);

	HsmSetPeriodic(sm, 200);
	HsmSetMaxStayTime(sm, 45000, HSM_ST_PREVIOUS);

	P2PDisable();
	if (netMgr->connectReq.currReq >= netMgr->connectReq.numReq)
		goto EXIT;
	HsvcNetMgrWifiConnectReq *req = &netMgr->connectReq.apConnectReq[netMgr->connectReq.currReq];
	netMgr->apConnecting = NewApConnecting(netMgr, req);
	if (!netMgr->apConnecting)
		goto EXIT;
	netMgr->lastApConnecting = *netMgr->apConnecting;

	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECTING;
	snprintf(notify.ssid, sizeof(notify.ssid), "%s", netMgr->lastApConnecting.info.ssid);
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	WpasSwitchWorkMode(WPAS_WORK_MODE_P2PSTA);
	if (netMgr->lastApConnecting.info.special_ap || netMgr->lastApConnecting.isDuplicated)
		HsmSetMaxStayTime(sm, 45000, HSM_ST_PREVIOUS);
	else
		HsmSetMaxStayTime(sm, 25000, HSM_ST_PREVIOUS);

	netMgr->connectReq.currReq++;
	netMgr->operationOfPeriodic |= PERIODIC_WIFI_CHECK_CONNECTED;
	hccast_wifi_mgr_connect(&netMgr->apConnecting->info);

	ret = HSM_RC_OK;

EXIT:
	netMgr->isLastP2pConnect = false;
	return ret;
}

static int P2pStaConnectedEnter(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	netMgr->isStaConnected = true;
	// dot switch to sta mode
	P2PEnable();
	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}

static int P2pStaScanningEnter(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	P2PDisable();
	WpasSwitchWorkMode(WPAS_WORK_MODE_P2PSTA);
	hccast_wifi_mgr_scan();
	HsmSetPeriodic(sm, 200);
	return HSM_RC_OK;
}

static int P2pStaConnectedExit(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	return HSM_RC_OK;
}

static int StaConnectedExit(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	return HSM_RC_OK;
}

static int P2pStaScanningExit(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	return HSM_RC_OK;
}

static int P2pApScanningEnter(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	P2PDisable();
	WpasSwitchWorkMode(WPAS_WORK_MODE_P2PAP);
	hccast_wifi_mgr_scan();
	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}

static int SwitchingToAirP2pEnter(Hsm *sm, HsmEvent *ev)
{
	(void) ev;
	printf("SwitchingToAirP2pEnter...\r\n");
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
#ifdef __HCRTOS__
	if (hccast_wifi_mgr_get_station_status()) {
		netMgr->isStaConnected = false;
		hccast_wifi_mgr_disconnect();
		hccast_wifi_mgr_udhcpc_stop();
	}
#endif

	P2PDisable();
	netMgr->isLastP2pConnect = false;
	if (netMgr->wpasState != WPAS_WORK_MODE_NONE) {
		WpasSwitchWorkMode(WPAS_WORK_MODE_NONE);
		WifiDevicePowerOnoff();
	} else {
		HsmSendEventId(sm, NETMGR_EV_DEVICE_PLUGIN);
	}

	HsmSetPeriodic(sm, 1000);
	HsmSetMaxStayTime(sm, 10000, HsmGetPrevState(sm));
	return HSM_RC_OK;
}

static int SwitchingToP2pAirP2pEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	printf("SwitchingToP2pAirP2p...\r\n");
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
#ifdef __HCRTOS__
	if (hccast_wifi_mgr_get_station_status()) {
		netMgr->isStaConnected = false;
		hccast_wifi_mgr_disconnect();
		hccast_wifi_mgr_udhcpc_stop();
	}
#endif

	P2PDisable();
	netMgr->isLastP2pConnect = false;
	if (netMgr->wpasState != WPAS_WORK_MODE_NONE) {
		WpasSwitchWorkMode(WPAS_WORK_MODE_NONE);
		WifiDevicePowerOnoff();
	} else {
		HsmSendEventId(sm, NETMGR_EV_DEVICE_PLUGIN);
	}

	HsmSetPeriodic(sm, 1000);
	HsmSetMaxStayTime(sm, 10000, HsmGetPrevState(sm));
	return HSM_RC_OK;
}

static int SwitchingToNormalEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	printf("SwitchingToNormalEnter...\r\n");
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	netMgr->isLastP2pConnect = false;
	NetMgrAirp2pMacFilter(HSVC_NETMGR_AIRP2P_MAC_FILTER_CAST_LEAVE);
	if (netMgr->wpasState != WPAS_WORK_MODE_NONE) {
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		HsvcNetMgrNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_NETMGR_NOTIFY_AIRP2P_EXITED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		WpasSwitchWorkMode(WPAS_WORK_MODE_NONE);
		WifiDevicePowerOnoff();
	} else {
		HsmSendEventId(sm, NETMGR_EV_DEVICE_PLUGIN);
	}

	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}

static int ApModeEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	printf("startup ap\r\n");
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	WpasSwitchWorkMode(WPAS_WORK_MODE_P2PAP);
	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}

static int P2pModeEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	WpasSwitchWorkMode(WPAS_WORK_MODE_P2P);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = {0};
	notify.notifyType = HSVC_NETMGR_NOTIFY_WPAS_STARTED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	netMgr->isLastP2pConnect = false;
	P2PEnable();
	return HSM_RC_OK;
}

static int P2pApModeEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	P2PDisable();
	WpasSwitchWorkMode(WPAS_WORK_MODE_P2PAP);
	P2PEnable();
	netMgr->isLastP2pConnect = false;
	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}

static int AirP2pModeEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	HsmSetPeriodic(sm, 1000);

	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	return HSM_RC_OK;
}

static int P2pAirP2pModeEnter(Hsm *sm, HsmEvent *ev)
{
	(void) sm;
	(void) ev;
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	HsmSetPeriodic(sm, 1000);

	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

#ifdef __linux__
	struct timespec start;
	clock_gettime(CLOCK_MONOTONIC, &start);
	netMgr->startTimeOfChSwitch = start.tv_sec * 1000 + start.tv_nsec / 1000000;
	netMgr->delayTimeOfChSwitch = 1000;
#endif
	return HSM_RC_OK;
}

static int NoDeviceProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);

	switch (ev->eventId) {
	case HSM_EV_PERIODIC:
		DeviceDetect(netMgr);
		break;
	case NETMGR_EV_DETECT_DEVICE:
		DeviceDetect(netMgr);
		break;
	case NETMGR_EV_DEVICE_PLUGIN: {
		if (netMgr->devName[0] == '\0') {
			snprintf(netMgr->netInfo.deviceName, sizeof(netMgr->netInfo.deviceName), "%s_%02x%02x%02x", \
			         CONFIG_HSVC_NETMGR_AP_PREFIX, netMgr->netInfo.mac[3], netMgr->netInfo.mac[4], netMgr->netInfo.mac[5]);
			SaveDevNameProp(netMgr->netInfo.deviceName);
		} else {
			snprintf(netMgr->netInfo.deviceName, sizeof(netMgr->netInfo.deviceName), "%s", netMgr->devName);
		}

		assert(netMgr->wifiModel == NULL);
		netMgr->wifiModel = (const NetMgrWifiModel *)ev->data;
		SetDeviceCaps(netMgr);
		hccast_wifi_mgr_set_wifi_model(netMgr->wifiModel->type);
		hccast_wifi_mgr_init(HccastWifiMgrCallback);
		if (netMgr->wifiModel->type == HCCAST_NET_WIFI_8800D) {
			hccast_wifi_mgr_set_ap_ifname("wlan0");
			hccast_wifi_mgr_set_sta_ifname("wlan1");
			hccast_wifi_mgr_set_p2p_ifname("p2p0");
			snprintf(netMgr->netInfo.airp2pIfname, sizeof(netMgr->netInfo.airp2pIfname), "%s", "wlan2");
		} else {
			snprintf(netMgr->netInfo.airp2pIfname, sizeof(netMgr->netInfo.airp2pIfname), "%s", "wlan0");
		}

		HostapConfig(netMgr);
		StaConfig(netMgr);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		HsvcNetMgrNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_NETMGR_NOTIFY_DEVICE_DETECTED;
		strncpy(notify.wifiModelName, netMgr->wifiModel->name, sizeof(notify.wifiModelName));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		if (netMgr->wifiSetting.isAutoActive || g_netMgr->wifiOnOff)
			HsmSendEventId(sm, NETMGR_EV_ACTIVE_DEVICE);
		break;
	}
	default:
		break;
	}

	return HSM_RC_OK;
}

static int DeviceDetectedProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_ACTIVE_DEVICE: {
		if (netMgr->wifiSetting.isPowerSaveByHw)
			hccast_wifi_mgr_power_on(HCCAST_WIFI_PM_MODE_HW);
		else if (netMgr->wifiSetting.isPowerSaveByPs)
			hccast_wifi_mgr_power_on(HCCAST_WIFI_PM_MODE_PS);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_ONOFF;
		request.data = (void *)1;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);

		netMgr->wifiOnOff = 1;
		if (!netMgr->isDelayConnect) {
			if (netMgr->numSavedAp > 0) {
				int i = 0;
				HsvcNetMgrWifiConnectReq *req;
				netMgr->connectReq.currReq = 0;
				netMgr->connectReq.numReq = 0;
				NetMgrApInfo *item, *next;
				hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
					if (!item->isAutoConnect)
						continue;
					req = &netMgr->connectReq.apConnectReq[i++];
					strncpy(req->ssid, item->info.ssid, sizeof(req->ssid));
					strncpy(req->pwd, item->info.pwd, sizeof(req->pwd));
					req->encryptMode = ConvertEncryptModeToProperty(item->info.encryptMode);
					netMgr->connectReq.numReq++;
				}
				if (netMgr->connectReq.numReq > 0) {
					Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
					HsvcNetMgrNotifyTopic notify = { 0 };
					notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECTING;
					snprintf(notify.ssid, sizeof(notify.ssid), "%s", req->ssid);
					SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
					HsmSendEventId(sm, NETMGR_EV_CONNECT);
				}
			}
		} else {
			HsmSendEventId(sm, NETMGR_EV_SCAN);
			netMgr->isDelayConnect = false;
		}
		break;
	}
	default:
		break;
	}

	return HSM_RC_OK;
}

static int DeviceActivatedProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if (netMgr->operationOfPeriodic & PERIODIC_WIFI_CONNECT_AUTO) {
			netMgr->operationOfPeriodic &= ~PERIODIC_WIFI_CONNECT_AUTO;
			if (netMgr->numSavedAp > 0) {
				int i = 0;
				HsvcNetMgrWifiConnectReq *req;
				g_netMgr->connectReq.currReq = 0;
				g_netMgr->connectReq.numReq = 0;
				NetMgrApInfo *item, *next;
				hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
					if (!item->isAutoConnect)
						continue;
					req = &g_netMgr->connectReq.apConnectReq[i++];
					strncpy(req->ssid, item->info.ssid, sizeof(req->ssid));
					strncpy(req->pwd, item->info.pwd, sizeof(req->pwd));
					req->encryptMode = ConvertEncryptModeToProperty(item->info.encryptMode);
					g_netMgr->connectReq.numReq++;
				}
				if (g_netMgr->connectReq.numReq > 0)
					HsmSendEventId(sm, NETMGR_EV_CONNECT);
			}
		}
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_CONNECT:
		if (netMgr->wifiCaps.isP2pStaSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PSTA_CONNECTING);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_STA_CONNECTING);
		break;
	case NETMGR_EV_SCAN:
		if (netMgr->wifiCaps.isP2pStaSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PSTA_SCANNING);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_STA_SCANNING);
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_SCANNING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_INACTIVE_DEVICE: {
		if (netMgr->wifiSetting.isPowerSaveByHw)
			hccast_wifi_mgr_power_off(HCCAST_WIFI_PM_MODE_HW);
		else if (netMgr->wifiSetting.isPowerSaveByPs)
			hccast_wifi_mgr_power_off(HCCAST_WIFI_PM_MODE_PS);
		netMgr->wifiOnOff = 0;
		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_SET_WIFI_ONOFF;
		request.data = (void *)0;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_id, &request, NULL);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		HsvcNetMgrNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED;
		strncpy(notify.wifiModelName, netMgr->wifiModel->name, sizeof(notify.wifiModelName));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case NETMGR_EV_DIAL_START_SVC: // fallthrough
	case NETMGR_EV_AIR_START_SVC: // fallthrough
	case NETMGR_EV_DLNA_START_SVC: // fallthrough
	case NETMGR_EV_ICAR_START_SVC: // fallthrough
	case NETMGR_EV_ACAR_START_SVC: // fallthrough
		if (netMgr->wifiCaps.isP2pApSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PAP_MODE);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_AP_MODE);
		break;
	case NETMGR_EV_P2P_START_SVC: // fallthrough
	case NETMGR_EV_MIRA_START_SVC: // fallthrough
	case NETMGR_EV_ENABLE_HOSTAP: // fallthrough
		if (netMgr->wifiCaps.isP2pApSupported && !netMgr->wifiCaps.isP2pOnlySupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PAP_MODE);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2P_MODE);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		if (netMgr->wifiCaps.isP2pAirP2pCoexistAllowed)
			HsmChangeState(sm, HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P);
		else if (netMgr->wifiCaps.isAirP2pSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int StaConnectingProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case HSM_EV_PERIODIC:
		if (netMgr->operationOfPeriodic & PERIODIC_WIFI_CHECK_CONNECTED) {
			if (hccast_wifi_mgr_get_connect_status()) {
				hccast_wifi_mgr_udhcpc_stop();
				hccast_wifi_mgr_udhcpc_start();
				netMgr->operationOfPeriodic &= ~PERIODIC_WIFI_CHECK_CONNECTED;
			}
		}
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_CONNECT_FAIL:
		printf("TODO: stop connecting\r\n");
		break;
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_CONNECT_ABORT:
		hccast_wifi_mgr_disconnect();
		break;
	case NETMGR_EV_SCAN:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_SCAN);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
	case NETMGR_EV_CONNECT_SUCCESS: // fallthrough
		UpdateSavedApList(netMgr, SAVE_AP_LIST_ADD);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static void ProcessWifiDisconnect(NetMgr *netMgr)
{
	netMgr->isStaConnected = false;
	hccast_wifi_mgr_disconnect();
	hccast_wifi_mgr_udhcpc_stop();
	NetMgrApInfo *item, *next;
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		if (item->isConnected) {
			item->isConnected = false;
			if (!netMgr->disConnectReq.autoConnect)
				item->isAutoConnect = false;
			break;
		}
	}
	UpdateSavedApList(netMgr, SAVE_AP_LIST_NONE);

	memset(&netMgr->netInfo.ip, 0, sizeof(netMgr->netInfo.ip));
	memset(&netMgr->netInfo.netmask, 0, sizeof(netMgr->netInfo.netmask));
	memset(&netMgr->netInfo.gateway, 0, sizeof(netMgr->netInfo.gateway));
	memset(&netMgr->netInfo.dns, 0, sizeof(netMgr->netInfo.dns));

	if (netMgr->svcBitmap & SVC_AIRP2P) {
		return;
	}

	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int StaConnectedProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case NETMGR_EV_DISCONNECT:
		ProcessWifiDisconnect(netMgr);
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int StaScanningProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case HSM_EV_PERIODIC:
		printf("TODO: check scan finish or not\r\n");
		break;
	case NETMGR_EV_SCAN_ABORT:
		printf("TODO: scan abort\r\n");
		break;
	case NETMGR_EV_SCAN_FINISH:
		printf("TODO: scan finished, update ap list\r\n");
		break;
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int P2pStaConnectingProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case HSM_EV_PERIODIC:
		if (netMgr->operationOfPeriodic & PERIODIC_WIFI_CHECK_CONNECTED) {
			if (hccast_wifi_mgr_get_connect_status()) {
				hccast_wifi_mgr_udhcpc_stop();
				hccast_wifi_mgr_udhcpc_start();
				netMgr->operationOfPeriodic &= ~PERIODIC_WIFI_CHECK_CONNECTED;
			}
		}
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case HSM_EV_TIMEOUT: { // fallthrough
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		HsvcNetMgrNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT;
		strncpy(notify.ssid, g_netMgr->lastApConnecting.info.ssid, sizeof(notify.ssid));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}
	case NETMGR_EV_CONNECT_FAIL: // fallthrough
		hccast_wifi_mgr_disconnect();
		if (netMgr->connectReq.currReq < netMgr->connectReq.numReq)
			HsmRestartState(sm);
		break;
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_CONNECT_ABORT:
		hccast_wifi_mgr_disconnect();
		break;
	case NETMGR_EV_SCAN:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_SCAN);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		HsmSendEventId(sm, NETMGR_EV_CONNECT_ABORT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
	case NETMGR_EV_CONNECT_SUCCESS: // fallthrough
		UpdateSavedApList(netMgr, SAVE_AP_LIST_ADD);
		break;
	default:
		break;
	}

	return HSM_RC_OK;
}

static int P2pStaConnectedProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if ((netMgr->svcBitmap & SVC_P2P) && !netMgr->isLastP2pConnect) {
			if (netMgr->operationOfPeriodic & PERIODIC_P2P_ENABLE_AUTO) {
				struct timespec end;
				clock_gettime(CLOCK_MONOTONIC, &end);
				unsigned int diff = (end.tv_sec * 1000 + end.tv_nsec / 1000000) - netMgr->startTimeOfP2pAutoEnable;

				if (diff >= netMgr->delayTimeOfP2pAutoEnable) {
					netMgr->operationOfPeriodic &= ~PERIODIC_P2P_ENABLE_AUTO;
					HsmSendEventId(g_netMgr->sm, NETMGR_EV_ENABLE_P2P);
				}
			}
		}
		break;
	}
	case NETMGR_EV_DISCONNECT: {
		ProcessWifiDisconnect(netMgr);
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		netMgr->disConnectReq.autoConnect = true;
		HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
	case NETMGR_EV_DISABLE_P2P:
		P2PDisable();
		if (g_netMgr->isLastP2pConnect == true) {
			netMgr->isLastP2pConnect = false;
			SetupNewConnectRequest(g_netMgr, NULL);
			HsmSendEventId(sm, NETMGR_EV_CONNECT);
		}
		break;
	case NETMGR_EV_ENABLE_P2P:
		P2PEnable();
		break;
	case NETMGR_EV_P2P_CONNECTING:
		netMgr->isStaConnected = false;
		hccast_wifi_mgr_disconnect();
		hccast_wifi_mgr_udhcpc_stop();
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECTING;
		notify.value = 1;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_CONNECTED:
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_GOT_IP;
		notify.p2p.ip = (int)ev->data;
		notify.p2p.ch = hccast_wifi_mgr_get_current_freq_p2p();
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_CONNECT_FAIL:
		//P2PDisable();
		netMgr->isLastP2pConnect = false;
		SetupNewConnectRequest(g_netMgr, NULL);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_DISCONNECTED:
		//P2PDisable();
		// netMgr->isLastP2pConnect = false;
		// SetupNewConnectRequest(g_netMgr, NULL);
		// HsmSendEventId(sm, NETMGR_EV_CONNECT);
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_SCAN:
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_SCANNING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_MIRA_START_SVC: {
		if (netMgr->wifiCaps.isP2pOnlySupported > 0) {
			netMgr->isStaConnected = false;
			hccast_wifi_mgr_disconnect();
			hccast_wifi_mgr_udhcpc_stop();
			HsmSendEventId(sm, NETMGR_EV_DISCONNECT);
			HsmSendEventId(sm, NETMGR_EV_MIRA_START_SVC);
		}
		break;
	}
	default:
		break;
	}
	return HSM_RC_OK;
}
static int P2pStaScanningProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		int scanFinished = !hccast_wifi_mgr_get_scan_status();
		if (scanFinished)
			HsmSendEventId(sm, NETMGR_EV_SCAN_FINISH);
		break;
	}
	case NETMGR_EV_SCAN_ABORT:
		hccast_wifi_mgr_op_abort_scan();
		break;
	case NETMGR_EV_SCAN_FINISH:
		UpdateScannedApList(netMgr);
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}
static int P2pApScanningProcess(Hsm *sm, HsmEvent *ev)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		int finish = !hccast_wifi_mgr_get_scan_status();
		if (finish) {
			HsmSendEventId(sm, NETMGR_EV_SCAN_FINISH);
		}
		break;
	}
	case NETMGR_EV_SCAN_ABORT:
		hccast_wifi_mgr_op_abort_scan();
		break;
	case NETMGR_EV_SCAN_FINISH: {
		UpdateScannedApList(netMgr);
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case NETMGR_EV_CONNECT:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_CONNECT);
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		HsmSendEventId(sm, NETMGR_EV_SCAN_ABORT);
		HsmSendEventId(sm, NETMGR_EV_AIRP2P_START_SVC);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int SwitchingToAirP2pProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if (netMgr->operationOfPeriodic & PERIODIC_WIFI_CHECK_READY) {
			unsigned char mac[6] = {0};
			char ifname[32] = {0};
			hccast_wifi_mgr_get_ap_ifname(ifname, sizeof(ifname));
			if (!GetMacAddrbyName(ifname, mac)) {
				if (g_netMgr->svcBitmap & SVC_AIRP2P) {
					if (netMgr->wifiCaps.isP2pAirP2pCoexistAllowed > 0) {
						HsmChangeState(sm, HSVC_NETMGR_STATE_P2PAIRP2P_MODE);
					} else {
						HsmChangeState(sm, HSVC_NETMGR_STATE_AIRP2P_MODE);
					}
				} else {
					NetMgrWakeup(netMgr);
					HsmChangeState(netMgr->sm, HSVC_NETMGR_STATE_DEVICE_DETECTED);
					SetupNewConnectRequest(g_netMgr, NULL);
					if (g_netMgr->connectReq.numReq > 0) {
						netMgr->isDelayConnect = false;
					}
					HsmSendEventId(sm, NETMGR_EV_ACTIVE_DEVICE);
				}
				netMgr->operationOfPeriodic &= ~ PERIODIC_WIFI_CHECK_READY;
			}
		}
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT: // fallthrough
		printf("NETMGR_EV_DEVICE_PLUGOUT\r\n");
		break;
	case NETMGR_EV_DEVICE_PLUGIN: {
		printf("NETMGR_EV_DEVICE_PLUGIN\r\n");
		netMgr->operationOfPeriodic |= PERIODIC_WIFI_CHECK_READY;
		break;
	}
	default:
		break;
	}
	return HSM_RC_OK;
}

static int SwitchingToP2pAirP2pProcess(Hsm *sm, HsmEvent *ev)
{
	return SwitchingToAirP2pProcess(sm, ev);
}

static int SwitchingToNormalProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if (netMgr->operationOfPeriodic & PERIODIC_WIFI_CHECK_READY) {
			unsigned char mac[6] = {0};
			char ifname[32] = {0};
			hccast_wifi_mgr_get_ap_ifname(ifname, sizeof(ifname));
			if (!GetMacAddrbyName(ifname, mac)) {
				if (g_netMgr->svcBitmap & SVC_AIRP2P) {
					if (netMgr->wifiCaps.isP2pAirP2pCoexistAllowed > 0) {
						HsmChangeState(sm, HSVC_NETMGR_STATE_P2PAIRP2P_MODE);
					} else {
						HsmChangeState(sm, HSVC_NETMGR_STATE_AIRP2P_MODE);
					}
				} else {
					HsmChangeState(netMgr->sm, HSVC_NETMGR_STATE_DEVICE_DETECTED);
					SetupNewConnectRequest(g_netMgr, NULL);
					if (g_netMgr->connectReq.numReq > 0) {
						netMgr->isDelayConnect = false;
					}
					HsmSendEventId(sm, NETMGR_EV_ACTIVE_DEVICE);
				}
				netMgr->operationOfPeriodic &= ~ PERIODIC_WIFI_CHECK_READY;
			}
		}
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT: // fallthrough
		printf("NETMGR_EV_DEVICE_PLUGOUT\r\n");
		break;
	case NETMGR_EV_DEVICE_PLUGIN: {
		printf("NETMGR_EV_DEVICE_PLUGIN\r\n");
#ifdef __linux__
		hccast_wifi_mgr_hostap_set_conf(&netMgr->apConf);
		StaConfig(netMgr);
#endif
		netMgr->operationOfPeriodic |= PERIODIC_WIFI_CHECK_READY;
		break;
	}
	default:
		break;
	}
	return HSM_RC_OK;
}

static int ApModeProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	HsvcNetMgrNotifyTopic notify = {0};
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;

	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		int currNum = hccast_wifi_mgr_hostap_get_sta_num(NULL);
		if (netMgr->staNum != currNum) {
			notify.notifyType = HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM;
			notify.value = currNum;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			netMgr->staNum = currNum;
		}
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_P2P_START_SVC: // fallthrough
	case NETMGR_EV_MIRA_START_SVC: // fallthrough
	case NETMGR_EV_ENABLE_HOSTAP: // fallthrough
		if (netMgr->wifiCaps.isP2pApSupported && !netMgr->wifiCaps.isP2pOnlySupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PAP_MODE);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2P_MODE);
		break;
	case NETMGR_EV_DISABLE_HOSTAP:
		hccast_wifi_mgr_hostap_disable();
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		WpasSwitchWorkMode(WPAS_WORK_MODE_NONE);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int P2pModeProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if ((netMgr->svcBitmap & SVC_P2P) && !netMgr->isLastP2pConnect) {
			if (netMgr->operationOfPeriodic & PERIODIC_P2P_ENABLE_AUTO) {
				struct timespec end;
				clock_gettime(CLOCK_MONOTONIC, &end);
				unsigned int diff = (end.tv_sec * 1000 + end.tv_nsec / 1000000) - netMgr->startTimeOfP2pAutoEnable;

				if (diff >= netMgr->delayTimeOfP2pAutoEnable) {
					netMgr->operationOfPeriodic &= ~PERIODIC_P2P_ENABLE_AUTO;
					HsmSendEventId(g_netMgr->sm, NETMGR_EV_ENABLE_P2P);
				}
			}
		}
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_SCAN:
		if (netMgr->wifiCaps.isP2pStaSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PSTA_SCANNING);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_STA_SCANNING);
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_SCANNING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_CONNECT:
		if (netMgr->wifiCaps.isP2pStaSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PSTA_CONNECTING);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_STA_CONNECTING);
		break;
	case NETMGR_EV_DISABLE_P2P:
		P2PDisable();
		break;
	case NETMGR_EV_ENABLE_P2P:
		P2PEnable();
		break;
	case NETMGR_EV_P2P_CONNECTING:
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECTING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_CONNECTED:
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_GOT_IP;
		notify.p2p.ip = (int)ev->data;
		notify.p2p.ch = hccast_wifi_mgr_get_current_freq_p2p();
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_CONNECT_FAIL:
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_DISCONNECTED:
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_AIR_START_SVC: // fallthrough
	case NETMGR_EV_DLNA_START_SVC: // fallthrough
	case NETMGR_EV_DIAL_START_SVC:
		if (netMgr->wifiCaps.isP2pApSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_P2PAP_MODE);
		else
			HsmChangeState(sm, HSVC_NETMGR_STATE_AP_MODE);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int P2pApModeProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	HsvcNetMgrNotifyTopic notify = {0};
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;

	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		int currNum = hccast_wifi_mgr_hostap_get_sta_num(NULL);
		if (netMgr->staNum != currNum) {
			notify.notifyType = HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM;
			notify.value = currNum;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			netMgr->staNum = currNum;
		}

		if ((netMgr->svcBitmap & SVC_P2P) && !netMgr->isLastP2pConnect) {
			if (netMgr->operationOfPeriodic & PERIODIC_P2P_ENABLE_AUTO) {
				struct timespec end;
				clock_gettime(CLOCK_MONOTONIC, &end);
				unsigned int diff = (end.tv_sec * 1000 + end.tv_nsec / 1000000) - netMgr->startTimeOfP2pAutoEnable;

				if (diff >= netMgr->delayTimeOfP2pAutoEnable) {
					netMgr->operationOfPeriodic &= ~PERIODIC_P2P_ENABLE_AUTO;
					HsmSendEventId(g_netMgr->sm, NETMGR_EV_ENABLE_P2P);
				}
			}
		}
		break;
	}
	case NETMGR_EV_DISABLE_P2P:
		P2PDisable();
		break;
	case NETMGR_EV_ENABLE_P2P:
		P2PEnable();
		break;
	case NETMGR_EV_P2P_CONNECTING:
		hccast_wifi_mgr_hostap_disable();
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECTING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_CONNECTED:
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_GOT_IP;
		notify.p2p.ip = (int)ev->data;
		notify.p2p.ch = hccast_wifi_mgr_get_current_freq_p2p();
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_CONNECT_FAIL:
		//P2PDisable();
		//HsmRestartState(sm);
		hccast_wifi_mgr_hostap_enable();
		netMgr->isLastP2pConnect = false;
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_DISCONNECTED:
		//P2PDisable();
		//HsmRestartState(sm);
		hccast_wifi_mgr_hostap_enable();
		netMgr->isLastP2pConnect = false;
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_MIRA_START_SVC:
		if (netMgr->wifiCaps.isP2pOnlySupported > 0) {
			HsmChangeState(sm, HSVC_NETMGR_STATE_DEVICE_ACTIVATED);
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_MIRA_START_SVC);
		} else {
			P2PEnable();
		}
		break;
	case NETMGR_EV_SCAN:             // fallthrough
		notify.notifyType = HSVC_NETMGR_NOTIFY_WIFI_SCANNING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_AIRP2P_START_SVC:
		if (netMgr->wifiCaps.isP2pAirP2pCoexistAllowed)
			HsmChangeState(sm, HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P);
		else if (netMgr->wifiCaps.isAirP2pSupported)
			HsmChangeState(sm, HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P);
		break;
	case NETMGR_EV_DISABLE_HOSTAP:
		hccast_wifi_mgr_hostap_disable();
		break;
	case NETMGR_EV_INACTIVE_DEVICE:
		WpasSwitchWorkMode(WPAS_WORK_MODE_NONE);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int AirP2pModeProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };
	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if ((netMgr->svcBitmap & SVC_P2P)) {
			if (netMgr->operationOfPeriodic & PERIODIC_P2P_CHECK_EXCEPTION) {
				if (Airp2pDetectException()) {
					netMgr->operationOfPeriodic &= ~PERIODIC_P2P_CHECK_EXCEPTION;
					notify.notifyType = HSVC_NETMGR_NOTIFY_AIRP2P_EXCEPTION;
					SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
					break;
				}
			}
		}
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_AIRP2P_STOP_SVC:
		NetMgrWakeup(netMgr);
		break;
	case NETMGR_EV_AIRP2P_RESET_SVC:
		HsmChangeState(sm, HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int P2pAirP2pModeProcess(Hsm *sm, HsmEvent *ev)
{
	NetMgr *netMgr = (NetMgr *)HsmGetUserData(sm);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	HsvcNetMgrNotifyTopic notify = { 0 };

	switch (ev->eventId) {
	case HSM_EV_PERIODIC: {
		if ((netMgr->svcBitmap & SVC_P2P)) {
			struct timespec end;
#ifdef __linux__
			if (netMgr->operationOfPeriodic & PERIODIC_P2P_SWITCH_CHANNEL) {
				clock_gettime(CLOCK_MONOTONIC, &end);
				unsigned int diff = (end.tv_sec * 1000 + end.tv_nsec / 1000000) - netMgr->startTimeOfChSwitch;
				if (diff >= netMgr->delayTimeOfChSwitch) {
					netMgr->startTimeOfChSwitch = end.tv_sec * 1000 + end.tv_nsec / 1000000;
					if (netMgr->wifiIsInAirP2p) {
						ChSwitch2P2p(); // switch airp2p
						netMgr->wifiIsInAirP2p = 0;
					} else {
						ChSwitch2Airp2p(); // switch p2p
						netMgr->wifiIsInAirP2p = 1;
					}
				}
			}
#endif
			if (netMgr->operationOfPeriodic & PERIODIC_P2P_CHECK_EXCEPTION) {
				if (Airp2pDetectException()) {
					netMgr->operationOfPeriodic &= ~PERIODIC_P2P_CHECK_EXCEPTION;
					notify.notifyType = HSVC_NETMGR_NOTIFY_AIRP2P_EXCEPTION;
					SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
					break;
				}
			}

			if (netMgr->operationOfPeriodic & PERIODIC_P2P_ENABLE_AUTO) {
				clock_gettime(CLOCK_MONOTONIC, &end);
				unsigned int diff = (end.tv_sec * 1000 + end.tv_nsec / 1000000) - netMgr->startTimeOfP2pAutoEnable;

				if (diff >= netMgr->delayTimeOfP2pAutoEnable) {
					netMgr->operationOfPeriodic &= ~PERIODIC_P2P_ENABLE_AUTO;
					HsmSendEventId(g_netMgr->sm, NETMGR_EV_ENABLE_P2P);
				}
			}
		}
		break;
	}
	case NETMGR_EV_START_WPA: {
		WpasSwitchWorkMode(WPAS_WORK_MODE_P2P);
		notify.notifyType = HSVC_NETMGR_NOTIFY_WPAS_STARTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		netMgr->isLastP2pConnect = false;
		break;
	}
	case NETMGR_EV_DEVICE_PLUGOUT:
		DevicePlugOut(sm);
		break;
	case NETMGR_EV_DISABLE_P2P:
		P2PDisable();
		break;
	case NETMGR_EV_ENABLE_P2P: // later mira
		if (netMgr->wpasState != WPAS_WORK_MODE_P2P) {
			WpasSwitchWorkMode(WPAS_WORK_MODE_P2P);
		}
		P2PEnable();

#ifdef __linux__
		// must fist p2p then air for hclinux
		if (netMgr->airCb.startAirp2pCb) {
			HsvcNetMgrAirp2pStartParam param = {0};

			snprintf(param.ifname, sizeof(param.ifname), "%s", netMgr->netInfo.airp2pIfname);
			snprintf(param.devName, sizeof(param.devName), "%s", netMgr->netInfo.deviceName);
			netMgr->airCb.startAirp2pCb((void *)&param, NULL);
		}
#endif

		netMgr->operationOfPeriodic |= PERIODIC_P2P_SWITCH_CHANNEL;
		break;
	case NETMGR_EV_P2P_CONNECTING: {
		if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model())
			notify.value = 1;
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECTING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case NETMGR_EV_P2P_CONNECTED: {
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_GOT_IP;
		notify.p2p.ip = (int)ev->data;
		notify.p2p.ch = hccast_wifi_mgr_get_current_freq_p2p();
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case NETMGR_EV_P2P_CONNECT_FAIL:
		P2PDisable();
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case NETMGR_EV_P2P_DISCONNECTED: { // rtos to start airp2p
		P2PDisable();
		notify.notifyType = HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case NETMGR_EV_AIRP2P_STOP_SVC:
		NetMgrWakeup(netMgr);
		break;
	case NETMGR_EV_AIRP2P_RESET_SVC:
		HsmChangeState(sm, HSVC_NETMGR_STATE_SWITCHING_TO_P2PAIRP2P);
		break;
	default:
		break;
	}
	return HSM_RC_OK;
}

static int WifiNotification(unsigned long event_type, void *dev, void *user_data)
{
	NetMgr *netMgr = (NetMgr *)user_data;
	struct removable_notify_info *notify_info = (struct removable_notify_info *)dev;
	unsigned i;

	for (i = 0; i < ARRAY_SIZE(wifiSupportList); i++) {
		if (!strncmp(wifiSupportList[i].desc, notify_info->devname, strlen(notify_info->devname)))
			break;
	}
	if (i == ARRAY_SIZE(wifiSupportList))
		return 0;
	if (event_type == USB_DEV_NOTIFY_CONNECT ||
	    event_type == SDIO_DEV_NOTIFY_CONNECT) {
		unsigned char mac[6] = {0};
		char name[32] = {0};
		hccast_wifi_mgr_get_ap_ifname(name, sizeof(name));
		if (GetMacAddrbyName(name, mac) == 0) {
			memcpy(netMgr->netInfo.mac, mac, sizeof(netMgr->netInfo.mac));
			HsmEvent ev = { .eventId = NETMGR_EV_DEVICE_PLUGIN, .len = 0, .data = (void *) &wifiSupportList[i] };
			HsmSendEvent(netMgr->sm, &ev);
			printf("wifi model connect: %s\n", wifiSupportList[i].name);
		}
		memset(mac, 0, sizeof(mac));
		memset(name, 0, sizeof(name));
		hccast_wifi_mgr_get_p2p_ifname(name, sizeof(name));
		if (GetMacAddrbyName(name, mac) == 0)
			memcpy(netMgr->netInfo.p2pMac, mac, sizeof(netMgr->netInfo.p2pMac));
	} else if (event_type == USB_DEV_NOTIFY_DISCONNECT ||
	           event_type == SDIO_DEV_NOTIFY_DISCONNECT) {
		printf("wifi model disconnect: %s\n", wifiSupportList[i].name);
		#ifdef CONFIG_HSVC_BT_HBT_USB
		/* Soft-stop P2P listen ASAP (ctrl iface). Full P2PDisable runs via
		 * DEVICE_PLUGOUT avoid calling uninit here while ROC may still
		 * hold rtnl; driver force_bus_down must fail ROC first. */
		printf("[USB_HOTPLUG_TRACE] plugout soft-stop: P2P_STOP_FIND\n");
		hccast_wifi_mgr_p2p_send_cmd("P2P_STOP_FIND");
		#endif
		HsmSendEventId(netMgr->sm, NETMGR_EV_DEVICE_PLUGOUT);
	}

	return 0;
}

static void GetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_WIFI_PARAM) {
		memcpy(&g_netMgr->wifiParam, response->data, sizeof(HsvcPropertyWifiParam));
		for (int i = g_netMgr->wifiParam.apNum - 1; i >= 0; i--) {
			NetMgrApInfo *newAp = calloc(1, sizeof(NetMgrApInfo));
			if (!newAp)
				break;
			INIT_HLIST_HEAD(&newAp->duplicatedListHead);
			memcpy(newAp->info.ssid, g_netMgr->wifiParam.apInfo[i].ssid, sizeof(newAp->info.ssid));
			memcpy(newAp->info.pwd, g_netMgr->wifiParam.apInfo[i].pwd, sizeof(newAp->info.pwd));
			newAp->info.encryptMode = ConvertEncryptModeToHccast(g_netMgr->wifiParam.apInfo[i].encryptMode);
			newAp->info.special_ap = g_netMgr->wifiParam.apInfo[i].isHidden ? 1 : 0;
			newAp->isAutoConnect = g_netMgr->wifiParam.apInfo[i].isAutoConnect;
			newAp->isSaved = true;
			newAp->connectOrder = ++g_netMgr->connectOrder;
			newAp->ssidHash = BKDRHash(g_netMgr->wifiParam.apInfo[i].ssid, 0);
			hlist_add(&newAp->list, &g_netMgr->apSavedListHead); /* insert to head */
			g_netMgr->numSavedAp++;
		}
	} else if (msgId == HSVC_PROPERTY_MSG_GET_WIFI_ONOFF) {
		g_netMgr->wifiOnOff = (unsigned int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_DEV_NAME) {
		memcpy(g_netMgr->devName, response->data, sizeof(g_netMgr->devName));
	}
}

static void PropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	if (!g_netMgr || !request || !request->data)
		return;

	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	switch (notify->msgType) {
	case HSVC_PROPERTY_MSG_SET_WIFI_PARAM:
		memcpy(&g_netMgr->wifiParam, &notify->wifiParam, sizeof(g_netMgr->wifiParam));
		/* Refresh AP runtime config in NetMgr immediately after property update. */
		HostapConfig(g_netMgr);
		break;
	case HSVC_PROPERTY_MSG_SET_DEV_NAME:
		memcpy(g_netMgr->devName, notify->devName, sizeof(g_netMgr->devName));
		snprintf(g_netMgr->netInfo.deviceName, sizeof(g_netMgr->netInfo.deviceName), "%s", g_netMgr->devName);
		HostapConfig(g_netMgr);
		StaConfig(g_netMgr);
		break;
	default:
		break;
	}
}

static int StartUpNetScript(void)
{
#ifdef __linux__
	pid_t pid;
	int ret;
	char *envp[] = {NULL};
	char *argv[] = { "/bin/sh", "-c", "/etc/wifiprobe.sh", NULL };

	ret = posix_spawn(&pid, "/bin/sh", NULL, NULL, argv, envp);
	if (ret != 0) {
		errno = ret;
		perror("posix_spawn failed");
		exit(EXIT_FAILURE);
	}
#endif

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_NETMGR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	NetMgr *netMgr = calloc(1, sizeof(NetMgr));
	if (!netMgr)
		return FALSE;
	memset(netMgr, 0, sizeof(NetMgr));
	const HsmConfig config = {
		.stateProc = netStates,
		.maxState = ARRAY_SIZE(netStates),
		.eventMap = netEventMaps,
		.maxEventMap = ARRAY_SIZE(netEventMaps),
		.initFunc = NetMgrStateStart,
		.userData = netMgr,
		.eventQueueSize = 20,
		.stackSize = 0x800,
		.priority = PRI_NORMAL,
	};
	netMgr->sm = HsmCreate(&config);
	if (!netMgr->sm) {
		free(netMgr);
		return FALSE;
	}

#ifdef CONFIG_HSVC_NETMGR_AUTO_ACTIVE
	netMgr->wifiSetting.isAutoActive = true;
#endif
	INIT_HLIST_HEAD(&netMgr->apScannedListHead);
	INIT_HLIST_HEAD(&netMgr->apSavedListHead);
	pthread_mutex_init(&netMgr->mtx, NULL);
	pthread_mutex_init(&netMgr->netMtx, NULL);
	pthread_cond_init(&netMgr->cond, NULL);
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	SAMGR_AddTopic(&topic);
	hudi_sysnotify_event_register(USB_DEV_NOTIFY_CONNECT, WifiNotification, netMgr);
	hudi_sysnotify_event_register(SDIO_DEV_NOTIFY_CONNECT, WifiNotification, netMgr);
	hudi_sysnotify_event_register(USB_DEV_NOTIFY_DISCONNECT, WifiNotification, netMgr);
	hudi_sysnotify_event_register(SDIO_DEV_NOTIFY_DISCONNECT, WifiNotification, netMgr);
	g_netMgr = netMgr;

	g_id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_WIFI_PARAM;
	SAMGR_SendRequestSync((const Identity *)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_WIFI_ONOFF;
	SAMGR_SendRequestSync((const Identity *)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DEV_NAME;
	SAMGR_SendRequestSync((const Identity *)&g_id, &request, GetPropertyCallback);

	Topic propTopic = TOPIC_HSVC_PROPERTY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = PropertyNotifyCallback };
	SAMGR_SubscribeTopic(&propTopic, &c1);

	HsmSendEventId(netMgr->sm, NETMGR_EV_DETECT_DEVICE);

	return TRUE;
}

static void CopyApInfo(HsvcNetMgrWifiApInfo *dst, NetMgrApInfo *src)
{
	strncpy(dst->ssid, src->info.ssid, sizeof(dst->ssid));
	dst->encryptMode = ConvertEncryptModeToProperty(src->info.encryptMode);
	dst->quality = src->info.quality;
	dst->isConnected = src->isConnected;
	dst->isSaved = src->isSaved;
	dst->isAutoConnect = src->isAutoConnect;
}

static HsvcNetMgrWifiApList *GetApListInfo(NetMgr *netMgr)
{
	int apNum = 0;
	NetMgrApInfo *item, *next, *apConnected = NULL;
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		if (item->isConnected) {
			apConnected = item;
			apNum++;
			break;
		}
	}

	hlist_for_each_entry_safe(item, next, &netMgr->apScannedListHead, list) {
		if (apConnected && apConnected->ssidHash == item->ssidHash)
			continue;
		apNum++;
	}

	unsigned int connectingHash = 0;
	if (HsmGetState(netMgr->sm) == HSVC_NETMGR_STATE_P2PSTA_CONNECTING
	    || HsmGetState(netMgr->sm) == HSVC_NETMGR_STATE_STA_CONNECTING) {
		connectingHash = BKDRHash(netMgr->lastApConnecting.info.ssid, 0);

		if (netMgr->lastApConnecting.info.special_ap) apNum++;
		if (!apNum) apNum = 1;
	}

	HsvcNetMgrWifiApList *resp = calloc(1, sizeof(*resp) + apNum * sizeof(HsvcNetMgrWifiApInfo));
	if (!resp)
		return NULL;
	resp->apNum = apNum;
	int i = 0;
	/* connected ap */
	if (apConnected) {
		hccast_wifi_signal_poll_result_t result = { 0 };
		hccast_wifi_mgr_get_signal_poll(&result);
		apConnected->info.quality = result.quality;
		CopyApInfo(&resp->apInfo[i++], apConnected);
	}
	/*connecting ap */
	if (connectingHash) {
		HsvcNetMgrWifiApInfo *dst = &resp->apInfo[i++];
		snprintf(dst->ssid, sizeof(dst->ssid), "%s", netMgr->lastApConnecting.info.ssid);
		dst->isConnecting = true;
	}
	/* saved ap */
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		if (apConnected && apConnected->ssidHash == item->ssidHash)
			continue;
		if (connectingHash && connectingHash == item->ssidHash)
			continue;
		NetMgrApInfo *it, *n;
		hlist_for_each_entry_safe(it, n, &netMgr->apScannedListHead, list) {
			if (it->ssidHash == item->ssidHash) {
				CopyApInfo(&resp->apInfo[i++], item);
				if (item->ssidHash == connectingHash) {
					resp->apInfo[i - 1].isConnecting = true;
				}
				break;
			}
		}
	}

	/* other scanned ap */
	hlist_for_each_entry_safe(item, next, &netMgr->apScannedListHead, list) {
		if (apConnected && apConnected->ssidHash == item->ssidHash)
			continue;
		if (connectingHash && connectingHash == item->ssidHash)
			continue;
		NetMgrApInfo *it, *n;
		bool found = 0;
		hlist_for_each_entry_safe(it, n, &netMgr->apSavedListHead, list) {
			if (it->ssidHash == item->ssidHash) {
				found = true;
				break;
			}
		}
		if (found)
			continue;

		CopyApInfo(&resp->apInfo[i++], item);
		if (item->ssidHash == connectingHash) {
			resp->apInfo[i - 1].isConnecting = true;
		}
	}

	if (connectingHash && i == 0) {
		CopyApInfo(&resp->apInfo[i++], &netMgr->lastApConnecting);
		resp->apInfo[i - 1].isSaved = true;
		resp->apInfo[i - 1].isConnecting = true;
	}

	return resp;
}

static HsvcNetMgrNetInfo *GetNetInfo(NetMgr *netMgr)
{
	HsvcNetMgrNetInfo *resp = calloc(1, sizeof(*resp));
	if (!resp)
		return NULL;

	resp->state = HsmGetState(g_netMgr->sm);
	if ((netMgr->svcBitmap & SVC_AIRP2P) && (resp->state != HSVC_NETMGR_STATE_P2PAIRP2P_MODE\
	                                         && resp->state != HSVC_NETMGR_STATE_AIRP2P_MODE)) {
		resp->state = HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P;
	}

	if ((resp->state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED \
	     || resp->state == HSVC_NETMGR_STATE_STA_CONNECTED) \
	    && netMgr->isStaConnected) {
		strncpy(resp->sta.ip, netMgr->netInfo.ip, sizeof(resp->sta.ip));
		strncpy(resp->sta.netmask, netMgr->netInfo.netmask, sizeof(resp->sta.netmask));
		strncpy(resp->sta.gateway, netMgr->netInfo.gateway, sizeof(resp->sta.gateway));
		strncpy(resp->sta.dns, netMgr->netInfo.dns, sizeof(resp->sta.dns));
		strncpy(resp->sta.ssid, netMgr->lastApConnecting.info.ssid, sizeof(resp->sta.ssid));
		strncpy(resp->sta.passwd, netMgr->lastApConnecting.info.pwd, sizeof(resp->sta.passwd));

		hccast_wifi_signal_poll_result_t result = { 0 };
		hccast_wifi_mgr_get_signal_poll(&result);
		resp->sta.freq = result.frequency;
		resp->sta.quality = result.quality;
		resp->sta.encryptMode = ConvertEncryptModeToProperty(netMgr->lastApConnecting.info.encryptMode);
	}

	if (resp->state == HSVC_NETMGR_STATE_P2PSTA_CONNECTING \
	    || resp->state == HSVC_NETMGR_STATE_STA_CONNECTING \
	   ) {
		if (netMgr->connectReq.numReq > 0) {
			strncpy(resp->sta.ssid, netMgr->lastApConnecting.info.ssid, sizeof(resp->sta.ssid));
		}
	}
	strncpy(resp->ap.ip, CONFIG_HSVC_NETMGR_AP_HOST, sizeof(resp->ap.ip));
	strncpy(resp->ap.netmask, "255.255.255.0", sizeof(resp->ap.netmask));
	snprintf(resp->ap.ssid, sizeof(resp->ap.ssid), "%s", netMgr->apConf.ssid);
	resp->ap.staNum = netMgr->staNum;

	if (netMgr->acsStatus.state == HSVC_NETMGR_ACS_STATE_COMPLETED &&
	    netMgr->acsStatus.selectedFreq > 0) {
		resp->ap.freq = netMgr->acsStatus.selectedFreq;
	} else if (netMgr->wifiParam.hostapInfo.wifiMode == HCCAST_WIFI_FREQ_MODE_24G) {
		resp->ap.freq = Channel2Freq(netMgr->wifiParam.hostapInfo.channel24G);
	} else {
		resp->ap.freq = Channel2Freq(netMgr->wifiParam.hostapInfo.channel5G);
	}

	if (strlen(netMgr->wifiParam.hostapInfo.pwd) > 0) {
		strncpy(resp->ap.passwd, netMgr->wifiParam.hostapInfo.pwd, sizeof(resp->ap.ssid));
	} else {
		strncpy(resp->ap.passwd, CONFIG_HSVC_NETMGR_AP_PWD, sizeof(resp->ap.ssid));
	}

	if (netMgr->isLastP2pConnect) {
		resp->p2p.freq = Channel2Freq(hccast_wifi_mgr_get_current_freq_p2p());
	}
	if (netMgr->wifiCaps.isP2pApSupported || netMgr->wifiCaps.isP2pStaSupported || netMgr->wifiCaps.isP2pAirP2pCoexistAllowed) {
		resp->isP2pSupported = true;
	}
	if (netMgr->wifiCaps.isAirP2pSupported || netMgr->wifiCaps.isP2pAirP2pCoexistAllowed) {
		resp->isAirp2pSupported = true;
	}
	resp->isP2pAirP2pCoexistAllowed = netMgr->wifiCaps.isP2pAirP2pCoexistAllowed;

	resp->wifiOnOff = netMgr->wifiOnOff;
	resp->is5GSupported = netMgr->wifiCaps.is5GSupported;
	resp->isP2pOnlySupported = netMgr->wifiCaps.isP2pOnlySupported;
	resp->isWpa3Supported = netMgr->wifiCaps.isWpa3Supported;
	snprintf(resp->devName, sizeof(resp->devName), "%s", netMgr->netInfo.deviceName);
	snprintf((char *)resp->mac, sizeof(resp->mac), "%02x:%02x:%02x:%02x:%02x:%02x",
	         netMgr->netInfo.mac[0], netMgr->netInfo.mac[1], netMgr->netInfo.mac[2],
	         netMgr->netInfo.mac[3], netMgr->netInfo.mac[4], netMgr->netInfo.mac[5]);
	snprintf((char *)resp->p2pMac, sizeof(resp->p2pMac), "%02x:%02x:%02x:%02x:%02x:%02x",
	         netMgr->netInfo.p2pMac[0], netMgr->netInfo.p2pMac[1], netMgr->netInfo.p2pMac[2],
	         netMgr->netInfo.p2pMac[3], netMgr->netInfo.p2pMac[4], netMgr->netInfo.p2pMac[5]);

	char ifname[32] = {0};
	hccast_wifi_mgr_get_ap_ifname(ifname, sizeof(ifname));
	snprintf(resp->ap.ifname, sizeof(resp->ap.ifname), "%s", ifname);
	hccast_wifi_mgr_get_sta_ifname(ifname, sizeof(ifname));
	snprintf(resp->sta.ifname, sizeof(resp->sta.ifname), "%s", ifname);
	hccast_wifi_mgr_get_p2p_ifname(ifname, sizeof(ifname));
	snprintf(resp->p2p.ifname, sizeof(resp->p2p.ifname), "%s", ifname);
	snprintf(resp->airp2p.ifname, sizeof(resp->airp2p.ifname), "%s", netMgr->netInfo.airp2pIfname);

	snprintf(resp->airp2p.pin, sizeof(resp->airp2p.pin), CONFIG_HSVC_CAST_AIRP2P_PIN);

	return resp;
}

static void SetupNewConnectRequest(NetMgr *netMgr, HsvcNetMgrWifiConnectReq *req)
{
	int i = 0;
	NetMgrApInfo *item, *next, *found = NULL;
	HsvcNetMgrWifiConnectReq *r;

	netMgr->connectReq.numReq = 0;
	netMgr->connectReq.currReq = 0;
	netMgr->disConnectReq.autoConnect = true;

	if (req == NULL) {
		hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
			if (!item->isAutoConnect)
				continue;
			r = &netMgr->connectReq.apConnectReq[i++];
			strncpy(r->ssid, item->info.ssid, sizeof(r->ssid));
			strncpy(r->pwd, item->info.pwd, sizeof(r->pwd));
			r->encryptMode = ConvertEncryptModeToProperty(item->info.encryptMode);
			netMgr->connectReq.numReq++;
		}
		return;
	}

	unsigned int ssidHash = BKDRHash(req->ssid, 0);
	hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
		if (item->ssidHash == ssidHash) {
			found = item;
			break;
		}
	}
	if (found != NULL && !req->forceUpdatePwd) {
		r = &netMgr->connectReq.apConnectReq[i++];
		strncpy(r->ssid, found->info.ssid, sizeof(r->ssid));
		strncpy(r->pwd, found->info.pwd, sizeof(r->pwd));
		r->encryptMode = ConvertEncryptModeToProperty(found->info.encryptMode);
		netMgr->connectReq.numReq++;

		hlist_for_each_entry_safe(item, next, &netMgr->apSavedListHead, list) {
			if (!item->isAutoConnect || item == found)
				continue;
			r = &netMgr->connectReq.apConnectReq[i++];
			strncpy(r->ssid, item->info.ssid, sizeof(r->ssid));
			strncpy(r->pwd, item->info.pwd, sizeof(r->pwd));
			r->encryptMode = ConvertEncryptModeToProperty(item->info.encryptMode);
			netMgr->connectReq.numReq++;
		}
	} else {
		netMgr->connectReq.numReq = 1;
		netMgr->connectReq.currReq = 0;
		netMgr->connectReq.apConnectReq[0] = *req;
	}
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	int32_t msgId = (int32_t)msg->msgId;
	struct timeval start, end;
	gettimeofday(&start, NULL);
	switch (msgId) {
	case HSVC_NETMGR_MSG_DETECT_DEVICE:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DETECT_DEVICE);
		break;
	case HSVC_NETMGR_MSG_ACTIVE_DEVICE:
		g_netMgr->isDelayConnect = !!msg->data;
		g_netMgr->operationOfPeriodic |= PERIODIC_WIFI_CONNECT_AUTO;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ACTIVE_DEVICE);
		break;
	case HSVC_NETMGR_MSG_INACTIVE_DEVICE:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_INACTIVE_DEVICE);
		break;
	case HSVC_NETMGR_MSG_SCAN:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_SCAN);
		break;
	case HSVC_NETMGR_MSG_CONNECT: {
		HsvcNetMgrWifiConnectReq *req = (HsvcNetMgrWifiConnectReq *)msg->data;
		SetupNewConnectRequest(g_netMgr, req);
		if (g_netMgr->connectReq.numReq > 0)
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT);
		break;
	}
	case HSVC_NETMGR_MSG_DISCONNECT: {
		HsvcNetMgrWifiDisConnectReq *req = (HsvcNetMgrWifiDisConnectReq *)msg->data;
		if (req)
			g_netMgr->disConnectReq = *req;
		else
			memset(&g_netMgr->disConnectReq, 0, sizeof(g_netMgr->disConnectReq));
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DISCONNECT);
		break;
	}
	case HSVC_NETMGR_MSG_GET_APLIST_INFO: {
		HsvcNetMgrWifiApList *resp = GetApListInfo(g_netMgr);
		if (!resp)
			break;
		Response response = { .data = resp, .len = sizeof(*resp) + resp->apNum * sizeof(HsvcNetMgrWifiApInfo) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_NETMGR_MSG_SCAN_ABORT:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_SCAN_ABORT);
		break;
	case HSVC_NETMGR_MSG_CONNECT_ABORT:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_CONNECT_ABORT);
		break;
	case HSVC_NETMGR_MSG_P2P_ENABLE_AUTO: {
		int periodicInMs = (int)msg->data;
		if (!hccast_wifi_mgr_p2p_get_enable()) {
			struct timespec start;
			clock_gettime(CLOCK_MONOTONIC, &start);
			g_netMgr->startTimeOfP2pAutoEnable = start.tv_sec * 1000 + start.tv_nsec / 1000000;
			g_netMgr->delayTimeOfP2pAutoEnable = periodicInMs;
			g_netMgr->operationOfPeriodic |= PERIODIC_P2P_ENABLE_AUTO;
		}
		break;
	}
	case HSVC_NETMGR_MSG_P2P_DISENABLE_AUTO: {
		HsmLock(g_netMgr->sm);
		if (g_netMgr->operationOfPeriodic & PERIODIC_P2P_ENABLE_AUTO) {
			g_netMgr->operationOfPeriodic &= ~PERIODIC_P2P_ENABLE_AUTO;
		}

		P2PDisable();	// need sync bitmap, no send eventId
		HsmUnLock(g_netMgr->sm);
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DISABLE_P2P);
		#ifdef CONFIG_HSVC_BT_HBT_USB
		g_netMgr->p2pListenHoldByBt = false;
		#endif
		break;
	}
	case HSVC_NETMGR_MSG_P2P_ENABLE: {
		HsmLock(g_netMgr->sm);
		g_netMgr->svcBitmap |= SVC_P2P;
		P2PEnable(); // need sync messagehandle, no send eventId
		HsmUnLock(g_netMgr->sm);
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ENABLE_P2P);
		break;
	}
	case HSVC_NETMGR_MSG_P2P_DISABLE: {
		HsmLock(g_netMgr->sm);
		if (g_netMgr->operationOfPeriodic & PERIODIC_P2P_ENABLE_AUTO) {
			g_netMgr->operationOfPeriodic &= ~PERIODIC_P2P_ENABLE_AUTO;
		}

		P2PDisable();	// need sync bitmap, no send eventId
		g_netMgr->svcBitmap &= ~SVC_P2P;
		HsmUnLock(g_netMgr->sm);
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DISABLE_P2P);
		#ifdef CONFIG_HSVC_BT_HBT_USB
		g_netMgr->p2pListenHoldByBt = false;
		#endif
		break;
	}
	#ifdef CONFIG_HSVC_BT_HBT_USB
	case HSVC_NETMGR_MSG_P2P_LISTEN_HOLD: {
		int hold = (int)(intptr_t)msg->data;

		HsmLock(g_netMgr->sm);
		if (hold)
			(void)P2PListenPauseLocked("msg");
		else
			(void)P2PListenResumeLocked("msg");
		HsmUnLock(g_netMgr->sm);
		break;
	}
	#endif
	case HSVC_NETMGR_MSG_DIAL_START_SVC: {
		HsvcNetMgrWifiSvc *svc = calloc(1, sizeof(HsvcNetMgrWifiSvc));
		g_netMgr->svcBitmap |= SVC_DIAL;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DIAL_START_SVC);
		break;
	}
	case HSVC_NETMGR_MSG_DIAL_STOP_SVC:
		g_netMgr->svcBitmap &= ~SVC_DIAL;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DIAL_STOP_SVC);
		break;
	case HSVC_NETMGR_MSG_AIR_START_SVC:
		g_netMgr->svcBitmap |= SVC_AIR;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_AIR_START_SVC);
		break;
	case HSVC_NETMGR_MSG_AIR_STOP_SVC:
		g_netMgr->svcBitmap &= ~SVC_AIR;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_AIR_STOP_SVC);
		break;
	case HSVC_NETMGR_MSG_DLNA_START_SVC: {
		HsvcNetMgrWifiSvc *svc = calloc(1, sizeof(HsvcNetMgrWifiSvc));
		g_netMgr->svcBitmap |= SVC_DLNA;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DLNA_START_SVC);
		break;
	}
	case HSVC_NETMGR_MSG_DLNA_STOP_SVC: {
		g_netMgr->svcBitmap &= ~SVC_DLNA;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DLNA_STOP_SVC);
		break;
	}
	case HSVC_NETMGR_MSG_MIRA_START_SVC: {
		g_netMgr->svcBitmap |= SVC_P2P;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_MIRA_START_SVC);
		break;
	}
	case HSVC_NETMGR_MSG_MIRA_STOP_SVC: {
		if (g_netMgr->isLastP2pConnect) {
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_P2P_DISCONNECTED);
		}
		g_netMgr->svcBitmap &= ~SVC_P2P;
		break;
	}
	case HSVC_NETMGR_MSG_MIRA_RESET_SVC: {
		if (g_netMgr->isLastP2pConnect) {
			HsmSendEventId(g_netMgr->sm, NETMGR_EV_P2P_DISCONNECTED);
		}
		break;
	}
	case HSVC_NETMGR_MSG_AIRP2P_RESET_SVC:
	case HSVC_NETMGR_MSG_AIRP2P_START_SVC: {
		int16_t id = NETMGR_EV_AIRP2P_START_SVC;
		HsvcNetMgrAirCb *req = (HsvcNetMgrAirCb *)msg->data;

		g_netMgr->operationOfPeriodic |= PERIODIC_P2P_CHECK_EXCEPTION;
		g_netMgr->svcBitmap |= SVC_AIRP2P;
		if (msg->msgId == HSVC_NETMGR_MSG_AIRP2P_START_SVC) {
			id = NETMGR_EV_AIRP2P_START_SVC;
			memcpy(&g_netMgr->airCb, req, sizeof(HsvcNetMgrAirCb));
		} else if (msg->msgId == HSVC_NETMGR_MSG_AIRP2P_RESET_SVC) {
			id = NETMGR_EV_AIRP2P_RESET_SVC;
		}
		HsmSendEventId(g_netMgr->sm, id);
		break;
	}
	case HSVC_NETMGR_MSG_AIRP2P_STOP_SVC: {
		g_netMgr->svcBitmap &= ~SVC_AIRP2P;
		NetMgrLock(g_netMgr);
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_AIRP2P_STOP_SVC);
		NetMgrWait(g_netMgr, 5000);
		break;
	}
	case HSVC_NETMGR_MSG_START_WPA:
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_START_WPA);
		break;

	case HSVC_NETMGR_MSG_HOSTAP_ENABLE:
		g_netMgr->svcBitmap |= SVC_AP;
		if (NetMgrAcsSupported(g_netMgr) && g_netMgr->apConf.channel == 0 &&
		    g_netMgr->acsStatus.state != HSVC_NETMGR_ACS_STATE_RUNNING)
			NetMgrStartAcsStatus(g_netMgr);
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ENABLE_HOSTAP);
		break;

	case HSVC_NETMGR_MSG_HOSTAP_DISABLE:
		g_netMgr->svcBitmap &= ~SVC_AP;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DISABLE_HOSTAP);
		break;

	case HSVC_NETMGR_MSG_SET_AP_ACS_CONFIG: {
		int ret = NetMgrSetApAcsConfig(g_netMgr,
			(HsvcNetMgrAcsConfigReq *)msg->data);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_GET_AP_ACS_CONFIG: {
		HsvcNetMgrAcsConfig *resp = calloc(1, sizeof(*resp));
		if (!resp)
			break;
		if (g_netMgr->acsConfigValid) {
			*resp = g_netMgr->acsConfig;
		} else {
			int band = g_netMgr->wifiParam.hostapInfo.wifiMode;
			if (band != HCCAST_WIFI_FREQ_MODE_24G &&
			    band != HCCAST_WIFI_FREQ_MODE_5G)
				band = HCCAST_WIFI_FREQ_MODE_5G;
			NetMgrDefaultAcsConfig(g_netMgr, band, resp);
			if (band == HCCAST_WIFI_FREQ_MODE_24G)
				resp->channel = g_netMgr->wifiParam.hostapInfo.channel24G;
			else
				resp->channel = g_netMgr->wifiParam.hostapInfo.channel5G;
		}
		Response response = { .data = resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_GET_AP_ACS_CAPS: {
		HsvcNetMgrAcsCaps *resp = calloc(1, sizeof(*resp));
		if (!resp)
			break;
		NetMgrFillAcsCaps(g_netMgr, resp);
		Response response = { .data = resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_TRIGGER_ACS: {
		int ret = NetMgrTriggerAcs(g_netMgr,
			(HsvcNetMgrAcsApplyReq *)msg->data);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_SWITCH_BAND_ACS: {
		HsvcNetMgrSwitchBandAcsReq *req =
			(HsvcNetMgrSwitchBandAcsReq *)msg->data;
		HsvcNetMgrAcsConfigReq cfgReq = { 0 };
		int ret;
		if (!req) {
			ret = -EINVAL;
		} else {
			NetMgrDefaultAcsConfig(g_netMgr, req->band, &cfgReq.config);
			cfgReq.persist = false;
			cfgReq.applyNow = false;
			ret = NetMgrSetApAcsConfig(g_netMgr, &cfgReq);
			if (!ret)
				ret = NetMgrTriggerAcs(g_netMgr, &req->apply);
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_GET_ACS_STATUS: {
		HsvcNetMgrAcsStatus *resp = calloc(1, sizeof(*resp));
		if (!resp)
			break;
		*resp = g_netMgr->acsStatus;
		Response response = { .data = resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_HOSTAP_WPS_PBC: {
		int ret = NetMgrStartHostapWpsPbc(g_netMgr,
			(const HsvcNetMgrWpsPbcReq *)msg->data);
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_STA_WPS_PBC: {
		int ret = NetMgrStartStaWpsPbc(g_netMgr,
			(const HsvcNetMgrWpsPbcReq *)msg->data);
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_WPS_PBC_CANCEL: {
		int ret = NetMgrWpsPbcCancel();
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_GET_NET_INFO: {
		HsvcNetMgrNetInfo *resp = GetNetInfo(g_netMgr);
		if (!resp)
			break;
		Response response = { .data = resp, .len = sizeof(*resp)};
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_NETMGR_MSG_DEL_SAVE_AP: {
		HsvcNetMgrWifiDelSaveApReq *req = (HsvcNetMgrWifiDelSaveApReq *)msg->data;
		if (!req)
			break;
		g_netMgr->delSaveAPReq = *req;
		UpdateSavedApList(g_netMgr, SAVE_AP_LIST_DEL);
		break;
	}
	case HSVC_NETMGR_MSG_DEBUG: {
		HsvcNetMgrDebugReq *req = (HsvcNetMgrDebugReq *)msg->data;
		if (req) {
			bool onOff = req->track;
			HsmEnableTrace(g_netMgr->sm, onOff);
			break;
		}
	}
	case HSVC_NETMGR_MSG_P2P_FUSE_CH: {
		HsvcNetFuseP2pChReq *req = (HsvcNetFuseP2pChReq *)msg->data;
		if (req) {
			hccast_wifi_mgr_p2p_channel_fuse(req->chBitMap);
		}
		break;
	}
	case HSVC_NETMGR_MSG_ICAR_START_SVC: {
		g_netMgr->svcBitmap |= SVC_ICAR;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ICAR_START_SVC);
		break;
	}
	case HSVC_NETMGR_MSG_ICAR_STOP_SVC: {
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ICAR_STOP_SVC);
		g_netMgr->svcBitmap &= ~SVC_ICAR;
		break;
	}
	case HSVC_NETMGR_MSG_ACAR_START_SVC: {
		g_netMgr->svcBitmap |= SVC_ACAR;
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ACAR_START_SVC);
		break;
	}
	case HSVC_NETMGR_MSG_ACAR_STOP_SVC: {
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_ACAR_STOP_SVC);
		g_netMgr->svcBitmap &= ~SVC_ACAR;
		break;
	}

	case HSVC_NETMGR_MSG_SET_P2PAIRP2P_COEXIST_ALLOWED: {
		int ret = 0;
		HsvcNetMgrWifiCapsCfgReq *req = (HsvcNetMgrWifiCapsCfgReq *)msg->data;
		if (!req) {
			ret = -1;
		} else if (!g_netMgr->wifiCaps.isP2pAirP2pSupported && g_netMgr->wifiCaps.isP2pAirP2pCoexistAllowed) {
			hsvc_log(HSVC_LL_INFO, "P2P+AirP2P not supported, ignore coexist policy update");
			ret = -1;
		} else {
			g_netMgr->wifiCaps.isP2pAirP2pCoexistAllowed = req->isP2pAirP2pCoexistAllowed;
			ret = 0;
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_HOSTAP_DEAUTHENTICATE: {
		int ret = hccast_wifi_mgr_hostap_deauthenticate_all();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_HOSTAP_IS_STA_AUTHORIZED: {
		HsvcNetMgrHostapIsStaAuthorizedReq *req = (HsvcNetMgrHostapIsStaAuthorizedReq *)msg->data;
		int ret = 0;
		if (req) {
			ret = hccast_wifi_mgr_hostap_is_sta_authorized(req->mac);
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_IP_TO_MAC: {
		HsvcNetMgrIpToMacReq *req = (HsvcNetMgrIpToMacReq *)msg->data;
		HsvcNetMgrIpToMacResp *resp = calloc(1, sizeof(*resp));
		char ifname[32] = {0};

		if (!resp)
			break;

		resp->ret = -1;
		if (req && req->ip[0] != '\0') {
			if (req->ifname[0] != '\0') {
				strncpy(ifname, req->ifname, sizeof(ifname) - 1);
			} else {
				hccast_wifi_mgr_get_ap_ifname(ifname, sizeof(ifname));
			}
			if (ifname[0] != '\0') {
				resp->ret = hccast_net_ip_to_mac(ifname, req->ip, resp->mac);
			}
		}
		Response response = { .data = resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_SWITCH_AIRP2P_SVC: {
		HsmLock(g_netMgr->sm);
		SwitchAirp2pSvc();
		HsmUnLock(g_netMgr->sm);
		break;
	}

#ifdef __linux__
	case HSVC_NETMGR_MSG_SWITCH_P2P_SVC: {
		HsmLock(g_netMgr->sm);
		SwitchP2pSvc();
		HsmUnLock(g_netMgr->sm);
		break;
	}

	case HSVC_NETMGR_MSG_SWITCH_RESTORE: {
		HsmLock(g_netMgr->sm);
		SwitchRestore();
		HsmUnLock(g_netMgr->sm);
		break;
	}
#endif

	case HSVC_NETMGR_MSG_GET_AIRP2P_CONNECT_CHANNEL: {
		int ret = GetAirp2pConnectChannel(g_netMgr->netInfo.airp2pIfname);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_NETMGR_MSG_AIRP2P_MAC_FILTER:
		NetMgrAirp2pMacFilter(msg->msgValue);
		break;

	default:
		break;
	}

	if ((g_netMgr->wpasState == WPAS_WORK_MODE_P2PAP || g_netMgr->wpasState == WPAS_WORK_MODE_AP \
	     || g_netMgr->wpasState == WPAS_WORK_MODE_APSTA) \
	    && !(g_netMgr->svcBitmap)) {
		HsmSendEventId(g_netMgr->sm, NETMGR_EV_DISABLE_HOSTAP);
	}

	gettimeofday(&end, NULL);
	long elapsed = (end.tv_sec - start.tv_sec) * 1000000 + (end.tv_usec - start.tv_usec);
	printf("netMgr %ld take %ld us\n", msgId, elapsed);
	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_netMgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	StartUpNetScript();
	SAMGR_GetInstance()->RegisterService(&g_netMgrService);
	hsvc_log(HSVC_LL_INFO, "Register NetMgr Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static void NetMgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_DETECTED:
		printf("[wifi detected %s]\r\n", notify->wifiModelName);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
		printf("[wifi removed %s]\r\n", notify->wifiModelName);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		printf("[wifi activated %s]\r\n", notify->wifiModelName);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED:
		printf("[wifi in-activated %s]\r\n", notify->wifiModelName);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		printf("[wifi ap disconnected]\r\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
		printf("[wifi ap connect ssid [%s] timeout]\r\n", notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		printf("[wifi ap connect ssid [%s] success]\r\n", notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
		printf("[wifi ap connect ssid [%s] got ip failed]\r\n", notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
		printf("[wifi ap connect ssid [%s] password error]\r\n", notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		printf("[wifi ap connect ssid [%s] ssid not found]\r\n", notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCANNING:
		printf("[wifi scan]\r\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
		printf("[wifi scan finish]\r\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
		printf("[wifi ap connecting %s]\r\n", notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_EXCEPTION:
		printf("[airp2p exception]\r\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DEL_SAVE_AP:
		printf("[wifi del save ap %s]\r\n", notify->ssid);
		break;
	default:
		break;
	}
}

static int NotifyTest(int argc, char *argv[])
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = NetMgrNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);
	return 0;
}

static int ActiveTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = { 0 };
	request.msgId = HSVC_NETMGR_MSG_ACTIVE_DEVICE,
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int ScanTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = { 0 };
	request.msgId = HSVC_NETMGR_MSG_SCAN,
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int ConnectTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	HsvcNetMgrWifiConnectReq *req = malloc(sizeof(*req));
	if (argc <= 1) {
		printf("connect ssid [pwd] [encryptType]\n");
		return -1;
	}
	memset(req, 0, sizeof(*req));
	strcpy(req->ssid, argv[1]);
	if (argc >= 3) {
		strcpy(req->pwd, argv[2]);
		req->forceUpdatePwd = true;
	}
	if (argc >= 4) {
		req->encryptMode = atoi(argv[3]);
	}
	Request request = {
		.msgId = HSVC_NETMGR_MSG_CONNECT,
		.len = sizeof(*req),
		.data = (void *)req,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int DisconnectTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	HsvcNetMgrWifiDisConnectReq *req = malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	//strcpy(req->ssid, argv[1]);
	Request request = {
		.msgId = HSVC_NETMGR_MSG_DISCONNECT,
		.len = sizeof(*req),
		.data = (void *)req,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static void GetApListCallback(const Request *request, const Response *response)
{
	HsvcNetMgrWifiApList *resp = (HsvcNetMgrWifiApList *)response->data;
	if (resp == NULL) {
		printf("[Get ApList failed]\r\n");
		return;
	}

	printf("Total Ap: (%d)\r\n", resp->apNum);

	printf("Connected Ap:\r\n");
	for (int i = 0; i < resp->apNum; i++) {
		if (resp->apInfo[i].isConnected) {
			printf("    ssid: %s (Quality %d)\r\n", resp->apInfo[i].ssid, resp->apInfo[i].quality);
			break;
		}
	}
	printf("Saved Ap:\r\n");
	for (int i = 0; i < resp->apNum; i++) {
		if (resp->apInfo[i].isConnected)
			continue;
		else if (resp->apInfo[i].isSaved)
			printf("    ssid: %s (Quality %d)\r\n", resp->apInfo[i].ssid, resp->apInfo[i].quality);
	}
	printf("Scanned Ap:\r\n");
	for (int i = 0; i < resp->apNum; i++) {
		if (resp->apInfo[i].isConnected)
			continue;
		else if (resp->apInfo[i].isSaved)
			continue;
		else
			printf("    ssid: %s (Quality %d)\r\n", resp->apInfo[i].ssid, resp->apInfo[i].quality);
	}
}

static int GetApListTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_NETMGR_MSG_GET_APLIST_INFO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, GetApListCallback);
	return 0;
}

static void GetApInfoCallback(const Request *request, const Response *response)
{
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	if (resp == NULL) {
		printf("[Get ApInfo failed]\r\n");
		return;
	}

	printf("\r\n");
	printf("type:       %d\n", resp->state);
	printf("state:      %d\n", resp->state);
	printf("devName:    %s\n", resp->devName);
	printf("mac:        %s\n", resp->mac);
	printf("wifiOnOff:  %d\n", resp->wifiOnOff);
	printf("5GSupp:     %d\n", resp->is5GSupported);

	if (resp->state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED) {
		printf("ip:         %s\n", resp->sta.ip);
		printf("netmask:    %s\n", resp->sta.netmask);
		printf("gateway:    %s\n", resp->sta.gateway);
		printf("passwd:     %s\n", resp->sta.passwd);
		printf("dns:        %s\n", resp->sta.dns);
		printf("freq:       %d\n", resp->sta.freq);
		printf("quality:    %d\n", resp->sta.quality);
		printf("encMode:    %d\n", resp->sta.encryptMode);
		printf("ssid:       %s\n", resp->sta.ssid);
	}

	printf("freq:       %d\n", resp->ap.freq);
	printf("ssid:       %s\n", resp->ap.ssid);
	printf("ip:         %s\n", resp->ap.ip);
	printf("netmask:    %s\n", resp->ap.netmask);
	printf("passwd:     %s\n", resp->ap.passwd);
	printf("p2p freq:   %d\n", resp->p2p.freq);
}

static int GetNetInfoTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_NETMGR_MSG_GET_NET_INFO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, GetApInfoCallback);
	return 0;
}

static int CancelTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	HsvcNetMgrWifiDelSaveApReq *req = malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	if (argc <= 1) {
		printf("cancel ssid\r\n");
		return -1;
	}
	strcpy(req->ssid, argv[1]);
	Request request = {
		.msgId = HSVC_NETMGR_MSG_DEL_SAVE_AP,
		.len = sizeof(*req),
		.data = (void *)req,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int TraceTest(int argc, char *argv[])
{
	int onOff = atoi(argv[1]);
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	HsvcNetMgrDebugReq *req = malloc(sizeof(*req));
	if (req) {
		req->track = !!onOff;
	}

	Request request = {
		.msgId = HSVC_NETMGR_MSG_DEBUG,
		.len = req ? sizeof(*req) : 0,
		.data = (void *)req,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int EnApTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_NETMGR_MSG_HOSTAP_ENABLE,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int DisApTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_NETMGR_MSG_HOSTAP_DISABLE,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(netmgr, NULL, NULL, CONSOLE_CMD_MODE_SELF, "netmgr entry")
CONSOLE_CMD(notify, "netmgr", NotifyTest, CONSOLE_CMD_MODE_SELF, "notify test")
CONSOLE_CMD(active, "netmgr", ActiveTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(scan, "netmgr", ScanTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(connect, "netmgr", ConnectTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(disconnect, "netmgr", DisconnectTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(aplist, "netmgr", GetApListTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(netinfo, "netmgr", GetNetInfoTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(trace, "netmgr", TraceTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(cancel, "netmgr", CancelTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(enap, "netmgr", EnApTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
CONSOLE_CMD(disap, "netmgr", DisApTest, CONSOLE_CMD_MODE_SELF, "active wifi model")
#endif
