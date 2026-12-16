#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdlib.h>

#include <string.h>

#ifdef __linux__
#include <ctype.h>
#include <mtd/mtd-user.h>
#else
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#include <kernel/lib/fdt_api.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <log_inner.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <hcuapi/hdmi_rx.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_hdmirx.h>
#include <hudi/hudi_sysnotify.h>
#include <hudi/hudi_gpio.h>
#include <hsvc_com_inner.h>
#include <hsvc_display_mgr.h>
#include <hsvc_hdmirx.h>
#include <hsvc_sys_mgr.h>

typedef struct{
	char head[16];
	char data[HDCP_KEY_LEN];
} HdcpKey;

static HsvcHdmiRxStatus g_hdmiRxStatus = { 0, };
static int g_registerEnable = 0;
static hudi_handle g_hdmiRxHdl = NULL;
static Identity g_displayId = INVALID_IDENTITY;
static Identity g_propId = INVALID_IDENTITY;
static HsvcDisplayMgrFlipParam g_hdmiRxFlipParam;
static HsvcHdmiRxInitArgs g_hdmiInitArgs = { 0, };
static HsvcZoomInfo g_hdmiZoomInfo = { 0, };
static HsvcMultiDisSetting g_hdmirxDisSet = { 0, };


static void HdmiRxSetAspect(void);
static void HdmiRxSetFlipMode(hudi_handle handle, rotate_type_e rotateType, mirror_type_e mirrorType);
static bool HdmiRxCecIfSupport(void);

#ifdef CONFIG_HSVC_HDMIRX_CEC
#include "hsvc_hdmirx_cec.c"
#endif

static bool HdmiRxCecIfSupport(void)
{
	bool support = false;
#ifdef CONFIG_HSVC_HDMIRX_CEC
	if (g_hdmiRxStatus.cecSupport)
		support = true;
	else
		support = false;
#else
	support = false;
#endif
	if (!support)
		hsvc_log(HSVC_LL_NOTICE, "%s(). Not support CEC!", __func__);

	return support;
}

__attribute__((weak)) int hudi_hdmirx_ms9601a_open(hudi_handle *handle)
{
	(void)handle;
	return 0;
}

__attribute__((weak)) int hudi_hdmirx_ms9601a_channel_set(hudi_handle handle, ms9601_idx_e index)
{
	(void)handle;
	(void)index;
	return 0;
}

__attribute__((weak)) int hudi_hdmirx_ms9601a_close(hudi_handle handle)
{
	(void)handle;
	return 0;
}

#ifdef __linux__
static int GetDtsInt32(const char *path)
{
	int fd = open(path, O_RDONLY);
	int value = -1;
	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4) {
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static int GetDtsString(const char *path, char *string, int size)
{
	int fd = open(path, O_RDONLY);

	if (fd >= 0) {
		read(fd, string, size);
		close(fd);
		return 0;
	}
	return -1;
}
#endif

static void SetHdmiRxZoom(HsvcZoomInfo *zoomInfo)
{
	if (!g_hdmiRxHdl)
		return;

	struct vdec_dis_rect rect;
	rect.src_rect.x = zoomInfo->srcRect.x;
	rect.src_rect.y = zoomInfo->srcRect.y;
	rect.src_rect.w = zoomInfo->srcRect.w;
	rect.src_rect.h = zoomInfo->srcRect.h;
	rect.dst_rect.x = zoomInfo->dstRect.x;
	rect.dst_rect.y = zoomInfo->dstRect.y;
	rect.dst_rect.w = zoomInfo->dstRect.w;
	rect.dst_rect.h = zoomInfo->dstRect.h;

	hudi_hdmirx_display_rect_set(g_hdmiRxHdl, &rect);
}

static void  SetHdmiRxFlip(HsvcDisplayMgrFlipParam *flip)
{
	if (!flip)
		return;

	if (g_hdmiRxHdl && (HSVC_HDMIRX_STATUS_START == g_hdmiRxStatus.playStatus ||
			HSVC_HDMIRX_STATUS_PLAY == g_hdmiRxStatus.playStatus)) {
		HdmiRxSetFlipMode(g_hdmiRxHdl, (rotate_type_e)flip->disRotateMode,
			(mirror_type_e)flip->horizontalMirror);
	}
}

static void GetDisplayCallback(const Request *request, const Response *response)
{
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM: {
		HsvcDisplayMgrFlipParam *flipParam = (HsvcDisplayMgrFlipParam*)response->data;
		if (flipParam) {
			SetHdmiRxFlip(flipParam);
			memcpy(&g_hdmiRxFlipParam, flipParam, sizeof(HsvcDisplayMgrFlipParam));
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM: {
		HsvcZoomInfo *zoomInfo = (HsvcZoomInfo*)response->data;

		if (zoomInfo) {
			memcpy(&g_hdmiZoomInfo, zoomInfo, sizeof(HsvcZoomInfo));

			if (DIS_LAYER_AUXP == g_hdmirxDisSet.disLayer) {
				//Set the fixed output zoom for auxp layer.
				HsvcPropertyDisArea area;
				if (!GetAuxLayerZoomScreen(g_hdmirxDisSet.disType, &area)) {
					g_hdmiZoomInfo.dstRect.x = area.x;
					g_hdmiZoomInfo.dstRect.y = area.y;
					g_hdmiZoomInfo.dstRect.w = area.w;
					g_hdmiZoomInfo.dstRect.h = area.h;
				}
			}

			SetHdmiRxZoom(&g_hdmiZoomInfo);
		}

		break;
	}
	default:
		break;
	}
}

static void SysReboot(void)
{
	Request request = { .msgId = HSVC_SYSMGR_MSG_REBOOT };
	Identity id = SAMGR_GetIdentity(HSVC_SYSMGR_SERVICE, NULL);
	if (INVALID_INDEX != id.serviceId)
		SAMGR_SendRequest((const Identity *)&id, &request, NULL);
}

static int SetDisFlipParam(bool sync)
{
	Request request = { 0 };
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
	if (DIS_TYPE_HD == g_hdmirxDisSet.disType)
		request.data = (void*)HSVC_DIS_TYPE_HD;
	else
		request.data = (void*)HSVC_DIS_TYPE_UHD;

	if (sync)
		SAMGR_SendRequestSync((const Identity*)&g_displayId, &request, GetDisplayCallback);
	else
		SAMGR_SendRequest((const Identity*)&g_displayId, &request, GetDisplayCallback);

	return 0;
}

static int SetDisZoomParam(bool sync)
{
	Request request = { 0 };
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
	if (sync)
		SAMGR_SendRequestSync((const Identity*)&g_displayId, &request, GetDisplayCallback);
	else
		SAMGR_SendRequest((const Identity*)&g_displayId, &request, GetDisplayCallback);

	return 0;
}

static int GetHdmiRxInitInfo(void)
{
	g_hdmiRxStatus.switchType = HSVC_HDMIRX_SWITCH_TYPE_NONE;
	g_hdmiRxStatus.hdmiRxPort = -1;
#ifdef __HCRTOS__
	int np;
	const char *st;
	np = fdt_node_probe_by_path("/hcrtos/ms9601a");
	if (np >= 0) {
		fdt_get_property_string_index(np, "status", 0, &st);
		if (!strcmp(st, "okay")) {
			g_hdmiRxStatus.switchType = HSVC_HDMIRX_SWITCH_TYPE_MS9601;
		}
	}

	np = fdt_node_probe_by_path("/hcrtos/hdmi_rx");
	if (np >= 0) {
		fdt_get_property_string_index(np, "status", 0, &st);
		if (!strcmp(st, "okay")) {
			if (0 == fdt_get_property_string_index(np, "pinmux-cec", 0, &st)) {
				g_hdmiRxStatus.cecSupport = 1;
			}

			if (0 == fdt_get_property_string_index(np, "pinmux-hotplugin-1", 0, &st)) {
				if (g_hdmiRxStatus.switchType == HSVC_HDMIRX_SWITCH_TYPE_MS9601) {
					hsvc_log(HSVC_LL_ERROR, "%s:%d. choose correct hdmi switch!", __func__, __LINE__);
				}
				g_hdmiRxStatus.switchType = HSVC_HDMIRX_SWITCH_TYPE_SOC;
			}
		}
	}

#else
	char status[16] = {0};
	int fd = -1;
	GetDtsString("/proc/device-tree/i2c-gpio/ms9601a/status", status, sizeof(status));
	if (!strcmp(status, "okay")) {
		g_hdmiRxStatus.switchType = HSVC_HDMIRX_SWITCH_TYPE_MS9601;
	}

	fd = open("/proc/device-tree/hcrtos/hdmi_rx/pinmux-hotplugin-1", O_RDONLY);
	if (fd >= 0) {
		if (g_hdmiRxStatus.switchType == HSVC_HDMIRX_SWITCH_TYPE_MS9601) {
			hsvc_log(HSVC_LL_ERROR, "%s:%d. choose correct hdmi switch!", __func__, __LINE__);
		}
		g_hdmiRxStatus.switchType = HSVC_HDMIRX_SWITCH_TYPE_SOC;
		close(fd);
	}

	fd = open("/proc/device-tree/hcrtos/hdmi_rx/pinmux-cec", O_RDONLY);
	if (fd >= 0) {
		g_hdmiRxStatus.cecSupport = 1;
		close(fd);
	}

#endif
	if (0 == g_hdmiRxStatus.cecSupport) {
		printf("%s(). DTS not set pinmux-cec. not support CEC!\n", __func__);
	} else {
		printf("%s(). Support CEC!\n", __func__);
	}
	return 0;
}

static const hdmi_rx_audio_data_path_e g_audioTypeMap[] = {
	[HSVC_HDMIRX_AUDIO_BYPASS_TO_HDMI_TX] = HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_BYPASS_TO_I2SO] = HDMI_RX_AUDIO_BYPASS_TO_I2SO,
	[HSVC_HDMIRX_AUDIO_BYPASS_TO_SPDIF_OUT] = HDMI_RX_AUDIO_BYPASS_TO_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX] = HDMI_RX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT] = HDMI_RX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT] = HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM] = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_HDMI_TX] = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_SPDIF_OUT] = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO] = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX] = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT] = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_I2SO] = HDMI_RX_AUDIO_TO_I2SI_AND_I2SO,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX] = HDMI_RX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT] = HDMI_RX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_HDMI_TX] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_I2SO] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX,
	[HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT] = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	[HSVC_HDMIRX_AUDIO_DISABLE] = HDMI_RX_AUDIO_DISABLE,
};

#ifdef __linux__
static hdmi_rx_audio_data_path_e GetAudioPathParam(void)
{
	int fd = -1;
	char string[32] = {0};
	uint32_t outPath = 0;
	hdmi_rx_audio_data_path_new_t  audioPath = hdmi_rx_audio_data_path_new(AUDIO_INPUT_SPDIF, AUDIO_OUTPUT_I2SO);

	do {
		fd = open("/proc/device-tree/hcrtos/hdmi/status", O_RDONLY);
		if(fd >= 0){
			read(fd, string, sizeof(string));
			close(fd);
			if (!strcmp(string, "okay")) {
				audioPath = hdmi_rx_audio_data_path_new(AUDIO_INPUT_DIRECT, AUDIO_OUTPUT_BYPASS_TO_HDMI_TX);//HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX;
				return audioPath;
			}
		}

		memset(string, 0, sizeof(string));
		fd = open("/proc/device-tree/hcrtos/i2so/status", O_RDONLY);
		if(fd >= 0){
			read(fd, string, sizeof(string));
			close(fd);
			if (!strcmp(string, "okay")) {
				outPath |= AUDIO_OUTPUT_I2SO;
			}
		}

		memset(string, 0, sizeof(string));
		fd = open("/proc/device-tree/hcrtos/spdif-out/status", O_RDONLY);
		if(fd >= 0){
			read(fd, string, sizeof(string));
			close(fd);
			if (!strcmp(string, "okay")) {
				outPath |= AUDIO_OUTPUT_SPDIF;
			}
		}

	} while (0);

	if (outPath) {
		audioPath = hdmi_rx_audio_data_path_new(AUDIO_INPUT_SPDIF, outPath);
	}

	return audioPath;
}

#else
#include <kernel/lib/fdt_api.h>
static hdmi_rx_audio_data_path_e GetAudioPathParam(void)
{
	int np;
	const char *st = NULL;
	uint32_t outPath = 0;
	hdmi_rx_audio_data_path_new_t  audioPath =  hdmi_rx_audio_data_path_new(AUDIO_INPUT_SPDIF, AUDIO_OUTPUT_I2SO);

	do {
		np = fdt_node_probe_by_path("/hcrtos/hdmi");
		if(np >= 0) {
			fdt_get_property_string_index(np, "status", 0, &st);
			if (!strcmp(st, "okay")) {
				audioPath = hdmi_rx_audio_data_path_new(AUDIO_INPUT_DIRECT, AUDIO_OUTPUT_BYPASS_TO_HDMI_TX);//HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX;
				return audioPath;
			}
		}

		np = fdt_node_probe_by_path("/hcrtos/i2so");
		if(np >= 0) {
			fdt_get_property_string_index(np, "status", 0, &st);
			if (!strcmp(st, "okay")) {
				outPath |= AUDIO_OUTPUT_I2SO;
			}
		}

		np = fdt_node_probe_by_path("/hcrtos/spdif-out");
		if(np >= 0) {
			fdt_get_property_string_index(np, "status", 0, &st);
			if (!strcmp(st, "okay")) {
				outPath |= AUDIO_OUTPUT_SPDIF;
			}
		}
	} while (0);

	if (outPath) {
		audioPath = hdmi_rx_audio_data_path_new(AUDIO_INPUT_SPDIF,  outPath);
	}

	return audioPath;
}
#endif

static hdmi_rx_audio_data_path_e ConvertHdmiRxAudioPathType(HsvcHdmiRxAudioDataPath audioPath)
{
	int count = sizeof(g_audioTypeMap)/sizeof(g_audioTypeMap[0]);

	if ((int)audioPath < count)
		return g_audioTypeMap[audioPath];
	else
		return HDMI_RX_AUDIO_DISABLE;
}

static int HdmiRxAudioStart(void)
{
	hdmi_rx_audio_data_path_e hdmiRxAudio;

	if (HSVC_HDMIRX_AUDIO_DEFAULT == g_hdmiInitArgs.audioPath)
		hdmiRxAudio = GetAudioPathParam();
	else
		hdmiRxAudio = ConvertHdmiRxAudioPathType(g_hdmiInitArgs.audioPath);

	return hudi_hdmirx_audio_data_path_set(g_hdmiRxHdl, hdmiRxAudio);
}

static int HdmiRxAudioStop(void)
{
	return 0;
}

static void *CecStartTask(void *arg)
{
	HdmiCecStart();
}

static void CecStartInit(void)
{
	pthread_t thread_id = 0;
	pthread_attr_t attr;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
	pthread_create(&thread_id, &attr, CecStartTask, NULL);
	pthread_attr_destroy(&attr);
}

static int NotifyHdmiRxPlugin(unsigned long event_type, void *arg, void *user_data)
{
	(void)event_type;
	(void)arg;
	(void)user_data;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d", __func__, __LINE__);

	g_hdmiRxStatus.plugIn = 1;
	Topic topic = TOPIC_HSVC_HDMIRX_NOTIFY;
	HsvcHdmiRxNotifyTopic notify = { .notifyType = HSVC_HDMIRX_NOTIFY_STATUS_PLUGIN };
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

#ifdef CONFIG_HSVC_HDMIRX_CEC
	if (HdmiRxCecIfSupport())
		CecStartInit();
#endif

	return 0;
}

static int NotifyHdmiRxPlugout(unsigned long event_type, void *arg, void *user_data)
{
	(void)event_type;
	(void)arg;
	(void)user_data;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d", __func__, __LINE__);

	g_hdmiRxStatus.plugIn = 0;
	Topic topic = TOPIC_HSVC_HDMIRX_NOTIFY;
	HsvcHdmiRxNotifyTopic notify = { .notifyType = HSVC_HDMIRX_NOTIFY_STATUS_PLUGOUT };
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

#ifdef CONFIG_HSVC_HDMIRX_CEC
	if (HdmiRxCecIfSupport())
		HdmiCecStop();
#endif

	return 0;
}

static int NotifyHdmiRxError(unsigned long event_type, void *arg, void *user_data)
{
	(void)event_type;
	(void)arg;
	(void)user_data;
	hsvc_log(HSVC_LL_ERROR, "%s:%d", __func__, __LINE__);

	return 0;
}

static void HdmiRxRegisterEvent(void)
{
	if (g_registerEnable)
		return;

	hudi_sysnotify_event_register(HDMI_RX_NOTIFY_CONNECT, NotifyHdmiRxPlugin, NULL);
	hudi_sysnotify_event_register(HDMI_RX_NOTIFY_DISCONNECT, NotifyHdmiRxPlugout, NULL);
	hudi_sysnotify_event_register(HDMI_RX_NOTIFY_ERR_INPUT, NotifyHdmiRxError, NULL);
	g_registerEnable = 1;
}

static void HdmiRxUnregisterEvent(void)
{
	if (!g_registerEnable)
		return;

	hudi_sysnotify_event_unregister(HDMI_RX_NOTIFY_CONNECT, NotifyHdmiRxPlugin, NULL);
	hudi_sysnotify_event_unregister(HDMI_RX_NOTIFY_DISCONNECT, NotifyHdmiRxPlugout, NULL);
	hudi_sysnotify_event_unregister(HDMI_RX_NOTIFY_ERR_INPUT, NotifyHdmiRxError, NULL);
	g_registerEnable = 0;
	g_hdmiRxStatus.plugIn = 0;
}

static void HdmiRxSetFlipMode(hudi_handle handle, rotate_type_e rotateType, mirror_type_e mirrorType)
{
	if (handle) {
		hudi_hdmirx_rotate_mode_set(handle, rotateType);
		hudi_hdmirx_mirror_mode_set(handle, mirrorType);
	}
}

static void NotifyDisplayCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (notify) {
			if (DIS_TYPE_HD == g_hdmirxDisSet.disType)
				memcpy(&g_hdmiRxFlipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
			else
				memcpy(&g_hdmiRxFlipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

			SetHdmiRxFlip(&g_hdmiRxFlipParam);
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		if (notify) {
			memcpy(&g_hdmiZoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));
			if (DIS_LAYER_AUXP == g_hdmirxDisSet.disLayer) {
				//Set the fixed output zoom for auxp layer.
				HsvcPropertyDisArea area;
				if (!GetAuxLayerZoomScreen(g_hdmirxDisSet.disType, &area)) {
					g_hdmiZoomInfo.dstRect.x = area.x;
					g_hdmiZoomInfo.dstRect.y = area.y;
					g_hdmiZoomInfo.dstRect.w = area.w;
					g_hdmiZoomInfo.dstRect.h = area.h;
				}
			}

			SetHdmiRxZoom(&g_hdmiZoomInfo);
		}
		break;
	}
	default:
		break;
	}
}

static void SubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = NotifyDisplayCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void HdmiRxSetAspect(void)
{
	hudi_handle disHdl = NULL;
	if (hudi_display_open(&disHdl))
		return;

	dis_aspect_mode_t aspect = { 0 };

	aspect.distype = g_hdmirxDisSet.disType;
	aspect.layer = g_hdmirxDisSet.disLayer;
	aspect.tv_mode = DIS_TV_16_9;
	aspect.dis_mode = DIS_NORMAL_SCALE;
	hudi_display_aspect_set(disHdl, &aspect);
	hudi_display_close(disHdl);
}

static void HdmiRxSetMultiDis(void)
{
	struct hdmi_rx_display_info disInfo = { 0 };

	disInfo.dis_type = g_hdmirxDisSet.disType;
	disInfo.dis_layer = g_hdmirxDisSet.disLayer;

	hudi_hdmirx_display_info_set(g_hdmiRxHdl, &disInfo);

	hudi_hdmirx_pbp_mode_set(g_hdmiRxHdl, g_hdmirxDisSet.pbpMode);

	if (VIDEO_PBP_MULTI_SCREEN_ON == g_hdmirxDisSet.pbpMode)
		hudi_hdmirx_multi_screen_set(g_hdmiRxHdl, g_hdmirxDisSet.screenMode);
}

#ifdef __HCRTOS__
static int GetMtdDevPath(char *devPath, int len, const char *partName)
{
	int partIdx = get_mtd_device_index_nm(partName);
	if (partIdx >= 0)
		snprintf(devPath, len, "/dev/mtdblock%d", partIdx);

	printf("%s(), line:%d, partname:%s, part_idx:%d\n", __func__, __LINE__, partName, partIdx);
	return partIdx;
}

#else //__linux__
/*
# cat /proc/mtd
dev:    size   erasesize  name
mtd0: 01000000 00001000 "nor"
mtd1: 00080000 00001000 "boot"
mtd2: 00010000 00001000 "dtb"
mtd3: 001a0000 00001000 "avp"
mtd4: 00300000 00001000 "linux"
mtd5: 00a80000 00001000 "rootfs"
mtd6: 0002f000 00001000 "eromfs"
mtd7: 00001000 00001000 "individual"
mtd8: 00020000 00001000 "persistentmem"
*/
static int GetMtdDevPath(char *devPath, int len, const char *partName)
{
	FILE *fp = fopen("/proc/mtd", "r");
	if (fp == NULL) {
		hsvc_log(HSVC_LL_ERROR, "Failed to open /proc/mtd");
		return -1;
	}

	int index = -1;
	char line[256];
	char name[64];

	while (fgets(line, sizeof(line), fp) != NULL) {
		if (sscanf(line, "mtd%d: %*x %*x \"%63[^\"]\"", &index, name) == 2) {
			if (strcmp(name, partName) == 0) {
				// dev/mtdX is char device, used for erase, read, write etc lower operations;
				// dev/mtdblockX is block device, used for mount higher operation.
				snprintf(devPath, len, "/dev/mtd%d", index);
				fclose(fp);
				return index;
			}
		}
	}

	fclose(fp);
	return -1;
}

#endif

static int SearchFile(char *rootDir, int level, char *file, char *outFile, int outLength) {
	DIR *dir = NULL;
	struct dirent *entry;
	struct stat statBuf;
	char path[512];

	if ((dir = opendir(rootDir)) == NULL) {
		hsvc_log(HSVC_LL_ERROR, "opendir %s fail!", rootDir);
		return -1;
	}

	while ((entry = readdir(dir)) != NULL) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
			continue;
		}

		snprintf(path, sizeof(path), "%s/%s", rootDir, entry->d_name);
		if (stat(path, &statBuf) == -1) {
			hsvc_log(HSVC_LL_ERROR, "stat %s fail!", path);
			continue;
		}

		if (S_ISREG(statBuf.st_mode)) {
			if (strstr(entry->d_name, file)) {
				strncpy(outFile, path, outLength);
				closedir(dir);
				return 0;
			}
		} else if (S_ISDIR(statBuf.st_mode) && (level != 0)) {
			int newLevel = (level < 0) ? -1 : level - 1;
			if (SearchFile(path, newLevel, file, outFile, outLength) == 0) {
				closedir(dir);
				return 0;
			}
		}
	}

	closedir(dir);
	return -1;
}

static int HdmiRxSaveHdcpKey(uint8_t *keyBuf, int length)
{
	int ret = -1;
	int fd = -1;
	char devPath[64] = { 0 };
	if (GetMtdDevPath(devPath, sizeof(devPath), "individual") < 0) {
		hsvc_log(HSVC_LL_NOTICE, "No hdcp key chunk!");
		return -1;
	}

	do {
		fd = open(devPath, O_RDWR);
		if (fd < 0) {
			hsvc_log(HSVC_LL_ERROR, "open %s failed", devPath);
			ret = -1;
			break;
		}

	#ifdef __linux__
		//step 1: erase the blcok
		struct mtd_info_user mtd;
		struct erase_info_user erase;

		ioctl(fd, MEMGETINFO, &mtd);
		hsvc_log(HSVC_LL_NOTICE, "mtd.erasesize=%d", mtd.erasesize);
		erase.start = 0;
		erase.length = mtd.erasesize;
		if (ioctl(fd, MEMERASE, &erase) < 0) {
			hsvc_log(HSVC_LL_ERROR, "erase %s failed", devPath);
			ret = -1;
			break;
		}
	#else
		//in fact, write mtd is OK without erasing.
		//but we do erase to ensure it reased to 0xff.
		struct mtd_geometry_s geo;
		struct mtd_eraseinfo_s eraseinfo;

		ioctl(fd, MTDIOC_GEOMETRY, &geo);
		hsvc_log(HSVC_LL_NOTICE, "geo.erasesize=%d", (int)geo.erasesize);
		eraseinfo.start = 0;
		eraseinfo.length = geo.erasesize;
		if (ioctl(fd, MTDIOC_MEMERASE, &eraseinfo) < 0) {
			hsvc_log(HSVC_LL_ERROR, "erase %s failed", devPath);
			ret = -1;
			break;
		}
	#endif

		//step 2: write the block
		if (length != write(fd, keyBuf, length)) {
			hsvc_log(HSVC_LL_ERROR, "write %s failed ", devPath);
			ret = -1;
			break;
		}
		else {
			printf("%s(), Write key to flash/individual success!\n", __func__);
			fsync(fd);
			ret = 0;
			break;
		}
	} while (0);

	if (fd > 0)
		close(fd);

	if (0 == ret) {
		//save flash ok, reboot?
		printf("%s(), reboot now!\n", __func__);
		SysReboot();
	}

	return ret;
}

static int HdmiRxReadHdcpKey(uint8_t *keyBuf, int length)
{
	DIR *dir = NULL;
	struct dirent *entry = NULL;
	char keyFile[128] = { 0, };

	if (0 == SearchFile("/media", 1, "hdmirxkey", keyFile, sizeof(keyFile))) {
		printf("%s(), find keyfile:%s\n", __func__, keyFile);
		int fd = open(keyFile, O_RDWR);
		if (fd < 0) {
			hsvc_log(HSVC_LL_ERROR, "open hdmi key file: %s fail!", keyFile);
			return -1;
		}

		int readRet = read(fd, keyBuf, length);
		close(fd);
		if (length != readRet)
		{
			hsvc_log(HSVC_LL_ERROR, "read file: %s fail!", keyFile);
			return -1;
		} else {
			return 0;
		}

	} else {
		return -1;
	}
}

#if 0
static void dump_buf(char *tag, uint8_t *buf, int len)
{
	int i;

	printf("******%s*******\n", tag);
	for (i = 0; i < len; i++)
	{
		if (i % 16 == 0)
			printf("\n");
		printf("%02x ", buf[i]);
	}
	printf("\n\n");
}
#endif

static int HdmiRxLoadHdcpKey(uint8_t *keyBuf, int bufLength)
{
	char devPath[64] = { 0 };
	if (GetMtdDevPath(devPath, sizeof(devPath), "individual") < 0) {
		hsvc_log(HSVC_LL_NOTICE, "No hdcp key chunk!");
		return -1;
	}

	int fd = open(devPath, O_RDONLY);
	if (fd < 0) {
		hsvc_log(HSVC_LL_ERROR, "Open %s failed!", devPath);
		return -1;
	}
	read(fd, keyBuf, bufLength);
	close(fd);

	return 0;
}

static bool HdcpKeyIsValid(const char *keyBuf)
{
	if (keyBuf[0] == 'h' && keyBuf[1] ==  'd' &&
		keyBuf[2] == 'c' && keyBuf[3] ==  'p')
		return true;
	else
		return false;
}

static int HdmiRxSetHdcpKey(void)
{
	static int hdcpKeySet = 0;
	if (hdcpKeySet)
		return 0;
	hdcpKeySet = 1;

	//check if there is flash chunk for storing the hdcp key
	HdcpKey hdcpKey = { 0, };
	if (HdmiRxLoadHdcpKey((uint8_t*)&hdcpKey, sizeof(HdcpKey))) {
		hsvc_log(HSVC_LL_ERROR, "%s():No hdmi rx hdcp key chunk!", __func__);
		return -1;
	}

	//dump_buf("read chunk",  hdcpKey.data, sizeof(hdcpKey.data));

	if (!HdcpKeyIsValid(hdcpKey.head)) {
		printf("%s(): Re-set hdcp key...\n", __func__);
	#if 1
		// Not valid key, try to get hdcp key form USB/MMC storage device.
		// and then save hdcp key to flash.
		// This is a demo, the user can change the method of saving hdcp key.
		memset(&hdcpKey, 0, sizeof(HdcpKey));
		if (HdmiRxReadHdcpKey(hdcpKey.data, sizeof(hdcpKey.data))){
			hsvc_log(HSVC_LL_ERROR, "%s(): Get hdmi rx hdcp key from USB fail!", __func__);
			return -1;
		}

		hdcpKey.head[0] = 'h';
		hdcpKey.head[1] = 'd';
		hdcpKey.head[2] = 'c';
		hdcpKey.head[3] = 'p';
		//dump_buf("read udisk",  (char*)&hdcpKey, sizeof(HdcpKey));
		HdmiRxSaveHdcpKey((uint8_t*)&hdcpKey, sizeof(HdcpKey));
	#else
		return -1;
	#endif
	}

	struct hdmi_rx_hdcp_key hdmiHdcpKey = { 0, };
	hdmiHdcpKey.b_encrypted = true;
	hdmiHdcpKey.seed = 0; // the encryption seed set by the Customer, 16bit
	memcpy(hdmiHdcpKey.hdcp_key, hdcpKey.data, sizeof(hdcpKey.data));
	int rc = hudi_hdmirx_hdcp_key_set(g_hdmiRxHdl, &hdmiHdcpKey);
	printf("%s(), set HDCP key %s!\n", __func__, rc ? "fail" : "OK");
	return rc;
}

static int HdmiRxStart(HsvcHdmiRxInitArgs *args)
{
	GetMultiDisSetting(MULTI_DIS_HDMI_RX, &g_hdmirxDisSet);

	HdmiRxAudioStart();

	SetDisFlipParam(true);

	SetDisZoomParam(true);

	HdmiRxRegisterEvent();

	hudi_hdmirx_stop_mode_set(g_hdmiRxHdl, 0);

	hudi_hdmirx_video_data_path_set(g_hdmiRxHdl, HDMI_RX_VIDEO_TO_DE_ROTATE);

	hudi_hdmirx_video_enc_quality_set(g_hdmiRxHdl, JPEG_ENC_QUALITY_TYPE_ULTRA_HIGH_QUALITY);

	HdmiRxSetMultiDis();

	HdmiRxSetHdcpKey();

	HdmiRxSetAspect();

	if (hudi_hdmirx_start(g_hdmiRxHdl))
		return -1;

	g_hdmiRxStatus.playStatus = HSVC_HDMIRX_STATUS_PLAY;

	return 0;
}

static int HdmiRxResume(hudi_handle handle)
{
	HdmiRxSetAspect();

	if (handle) {
		HsvcDisplayMgrFlipParam *flip = &g_hdmiRxFlipParam;

		hudi_hdmirx_resume(handle);

		if (hudi_hdmirx_video_data_path_set(handle, HDMI_RX_VIDEO_TO_DE_ROTATE))
			return -1;

		HdmiRxSetFlipMode(handle, (rotate_type_e)flip->disRotateMode,
			(mirror_type_e)flip->horizontalMirror);
		/*
		//To be done, scale
		*/
		g_hdmiRxStatus.playStatus = HSVC_HDMIRX_STATUS_PLAY;
	}

	return 0;
}


static void HdmiRxSetPort(hudi_handle hldHdmi, HsvcHdmiRxInitArgs *args)
{
	if (g_hdmiRxStatus.hdmiRxPort == args->hdmiSwitchPort)
		return;

	if (HSVC_HDMIRX_SWITCH_TYPE_GPIO == g_hdmiRxStatus.switchType) {
		pinpad_e gpioNo = (pinpad_e)HSVC_GET_HDMIRX_GPIO_NO(args->hdmiSwitchGpio);
		bool gpioActive = (bool)HSVC_GET_HDMIRX_GPIO_ACTIVE(args->hdmiSwitchGpio);
		if (0 == args->hdmiSwitchPort) {
			hudi_gpio_configure(gpioNo, HUDI_GPIO_DIR_OUTPUT);
			hudi_gpio_output_set(gpioNo, gpioActive);
		} else {
			hudi_gpio_configure(gpioNo, HUDI_GPIO_DIR_OUTPUT);
			hudi_gpio_output_set(gpioNo, !gpioActive);
		}
	} else if (HSVC_HDMIRX_SWITCH_TYPE_MS9601 == g_hdmiRxStatus.switchType) {
		hudi_handle handle = NULL;
		hudi_hdmirx_ms9601a_open(&handle);
		if (handle) {
			if (0 == args->hdmiSwitchPort)
				hudi_hdmirx_ms9601a_channel_set(handle, MS9601_PORT_0);
			else
				hudi_hdmirx_ms9601a_channel_set(handle, MS9601_PORT_1);
			hudi_hdmirx_ms9601a_close(handle);
		}
	} else if (HSVC_HDMIRX_SWITCH_TYPE_SOC == g_hdmiRxStatus.switchType) {
		if (hldHdmi) {
			hudi_hdmirx_soc_channel_set(hldHdmi, args->hdmiSwitchPort);
		}
	}

	g_hdmiRxStatus.hdmiRxPort = args->hdmiSwitchPort;
}


static int HdmiRxEnter(Request *msg)
{
	HsvcHdmiRxInitArgs *args = (HsvcHdmiRxInitArgs*)msg->data;
	if (!args)
		return -1;

	memcpy(&g_hdmiInitArgs, args, sizeof(HsvcHdmiRxInitArgs));

	if (!g_hdmiRxHdl) {
		if (hudi_hdmirx_open(&g_hdmiRxHdl)) {
			hsvc_log(HSVC_LL_ERROR, "hudi_hdmirx_open fail!");
			return -ENODEV;
		}
		HdmiRxSetPort(g_hdmiRxHdl, args);

		g_hdmiRxStatus.playStatus = HSVC_HDMIRX_STATUS_START;
		HdmiRxRegisterEvent();

		HdmiRxStart(args);
	} else {
		if (HSVC_HDMIRX_STATUS_PAUSE == g_hdmiRxStatus.playStatus)
			HdmiRxResume(g_hdmiRxHdl);
	}

#ifdef CONFIG_HSVC_HDMIRX_CEC
	if (HdmiRxCecIfSupport())
		CecStartInit();
#endif

	return 0;
}

static void HdmiRxStop(hudi_handle handle)
{
	if (handle) {
		hudi_hdmirx_stop(handle);
		hudi_hdmirx_close(handle);
		g_hdmiRxStatus.playStatus = HSVC_HDMIRX_STATUS_STOP;
	}
}

static void HdmiRxPause(hudi_handle handle)
{
	if (handle) {
		hudi_hdmirx_pause(handle);
		g_hdmiRxStatus.playStatus = HSVC_HDMIRX_STATUS_PAUSE;
	}
}

static int HdmiRxStopProc(void)
{
	if (g_hdmiRxHdl) {
		HdmiRxAudioStop();
		HdmiRxStop(g_hdmiRxHdl);
		HdmiRxUnregisterEvent();
		g_hdmiRxHdl = NULL;
	}
	return 0;
}

static int HdmiRxLeave(void)
{
	if (!g_hdmiRxHdl)
		return -ENODEV;

	if (HSVC_HDMIRX_SWITCH_TYPE_MS9601 == g_hdmiRxStatus.switchType ||
		HSVC_HDMIRX_SWITCH_TYPE_SOC == g_hdmiRxStatus.switchType) {
		HdmiRxStopProc();
	} else {
		HdmiRxPause(g_hdmiRxHdl);
	}

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_HDMIRX_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	g_displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	g_propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);

	Topic topic = TOPIC_HSVC_HDMIRX_NOTIFY;
	SAMGR_AddTopic(&topic);

	SubDisplayNotifyTopic(true);

	GetHdmiRxInitInfo();

#ifdef CONFIG_HSVC_HDMIRX_CEC
	if (HdmiRxCecIfSupport())
		HdmiCecInit();
#endif

	return TRUE;
}

static void OnSessionCloseHdmiRx(int32_t sessionId, void *cookie)
{
	HdmiRxLeave();
}

static int HdmiRxOpenSession(int32_t sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	Binder binder = {
		.OnSessionClosed = OnSessionCloseHdmiRx,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "HDMIRX");

	return 0;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	int32_t sessionId = (int32_t)msg->msgValue;

	switch (msg->msgId) {
	case HSVC_HDMIRX_MSG_OPEN_SESSION: {
		int ret = HdmiRxOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_HDMIRX_MSG_START: {
		int ret = HdmiRxEnter(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_HDMIRX_MSG_STOP: {
		int ret = HdmiRxLeave();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_HDMIRX_MSG_EXIT: {
		int ret = HdmiRxStopProc();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_HDMIRX_MSG_GET_STATUS: {
		int length = sizeof(HsvcHdmiRxStatus);
		HsvcHdmiRxStatus *status = (HsvcHdmiRxStatus *)malloc(length);
		memcpy(status, &g_hdmiRxStatus, length);
		Response response = { .data = (void *)status, .len = length };
		SAMGR_SendResponse(msg, &response);
		break;
	}
#ifdef CONFIG_HSVC_HDMIRX_CEC
	case HSVC_HDMIRX_CEC_MSG_KEY_VOL_UP:
	case HSVC_HDMIRX_CEC_MSG_KEY_VOL_DOWN:
	case HSVC_HDMIRX_CEC_MSG_KEY_MUTE:
	case HSVC_HDMIRX_CEC_MSG_KEY_UP:
	case HSVC_HDMIRX_CEC_MSG_KEY_DOWN:
	case HSVC_HDMIRX_CEC_MSG_KEY_LEFT:
	case HSVC_HDMIRX_CEC_MSG_KEY_RIGHT:
	case HSVC_HDMIRX_CEC_MSG_KEY_ENTER:
	case HSVC_HDMIRX_CEC_MSG_KEY_EXIT: {
		int ret = 0;
		if (HdmiRxCecIfSupport()) {
			ret = HdmiCecKeyProc((HsvcHdmiRxMsgType)msg->msgId);
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_GET_ACTIVE: {
		unsigned int value = 0;
		if (HdmiRxCecIfSupport()) {
			if (HSVC_HDMIRX_STATUS_STOP == g_hdmiRxStatus.playStatus ||
				HSVC_HDMIRX_STATUS_PAUSE == g_hdmiRxStatus.playStatus ||
				!CEC_DEV_IS_ACTIVE())
				value = 0;
			else
				value = 1;
		}

		Response response = { .data = (void *)value, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_STANDBY: {
		int ret = 0;
		if (HdmiRxCecIfSupport())
			ret = HdmiCecEnterStandby();

		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
#endif
	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	(void)service;
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 30, SHARED_TASK };
	return config;
}

static Service g_hdmiRxService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_hdmiRxService);
	hsvc_log(HSVC_LL_INFO, "Register HdmiRx Service");
}

SYSEX_SERVICE_INIT(Init);
