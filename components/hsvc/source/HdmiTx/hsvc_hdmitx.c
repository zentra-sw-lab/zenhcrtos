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
#include <kernel/lib/fdt_api.h>
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <log_inner.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_hdmi.h>
#include <hudi/hudi_sysnotify.h>
#include <hsvc_com_inner.h>
#include <hsvc_hdmitx.h>
#include <hsvc_property.h>

#define HDMITX_ERR_OPEN        (-1)
#define HDMITX_ERR_GET_EDID	   (-2)
#define DEFAULT_TV_TYPE	TV_LINE_1080_60
#define DAC_TYPE_CVBS	1
#define DAC_TYPE_VGA	2

typedef struct {
	bool plugIn;
	bool dualOutput;
	bool settingFlag;
	bool registerEvent;
	int dacType;
	unsigned char tvType; 
	HsvcHdmiTxTvMode tvMode;
	hdmi_edidinfo_t edidInfo;
	dis_type_e disType;
	dis_layer_e disLayer;
	pthread_mutex_t setMutex;
} HdmiTxInfo;

HdmiTxInfo g_hdmiTxInfo;
static Identity g_propId = INVALID_IDENTITY;

static int HdmiTxSetTvSys(HsvcHdmiTxTvMode tvMode, int timeOut);

/*
* Note: Upper application(User) pass TV mode to HMDI TX service,
* TV mode convert to TV type, TV type set to HDMI TX tv system.
* HDMI TX get EDID informatin to get TV sys, TV sys should convert
* to TV type.
* Set: TV mode -> TV type
* Get: TV sys -> TV type
*
* To be done: If get EDID fail for HDMI TX phy hardware is not ready 
* while system bootup, it may get EDID with task!!!
 */

static int NotifyHdmiTxPlugin(unsigned long eventType, void *arg, void *userData)
{
	(void)eventType;
	(void)arg;
	(void)userData;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d", __func__, __LINE__);

	g_hdmiTxInfo.plugIn = 1;
	return 0;
}

static int NotifyHdmiTxPlugout(unsigned long eventType, void *arg, void *userData)
{
	(void)eventType;
	(void)arg;
	(void)userData;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d", __func__, __LINE__);

	g_hdmiTxInfo.plugIn = 0;
	return 0;
}

static int NotifyHdmiTxReady(unsigned long eventType, void *arg, void *userData)
{
	(void)eventType;
	(void)arg;
	(void)userData;
	hdmi_edidinfo_t *edid = (hdmi_edidinfo_t *)arg;
	int rc;

	hsvc_log(HSVC_LL_NOTICE, "%s:%d, best tvsys:%d", __func__, __LINE__, edid->best_tvsys);

	pthread_mutex_lock(&g_hdmiTxInfo.setMutex);
	rc = memcmp(&g_hdmiTxInfo.edidInfo, edid, sizeof(hdmi_edidinfo_t));
	pthread_mutex_unlock(&g_hdmiTxInfo.setMutex);
	if (!rc) {
		hsvc_log(HSVC_LL_NOTICE, "%s(): same EDID, not need set TV sys\n", __func__);
		return 0;
	}

	HdmiTxSetTvSys((HsvcHdmiTxTvMode)(g_hdmiTxInfo.tvMode), 0);

	return 0;
}

static void HdmiTxRegisterEvent(void)
{
	if (g_hdmiTxInfo.registerEvent)
		return;

	hudi_sysnotify_event_register(HDMI_TX_NOTIFY_CONNECT, NotifyHdmiTxPlugin, NULL);
	hudi_sysnotify_event_register(HDMI_TX_NOTIFY_DISCONNECT, NotifyHdmiTxPlugout, NULL);
	hudi_sysnotify_event_register(HDMI_TX_NOTIFY_EDIDREADY, NotifyHdmiTxReady, NULL);
	g_hdmiTxInfo.registerEvent = true;
}

static void HdmiTxUnregisterEvent(void)
{
	if (!g_hdmiTxInfo.registerEvent)
		return;

	hudi_sysnotify_event_unregister(HDMI_TX_NOTIFY_CONNECT, NotifyHdmiTxPlugin, NULL);
	hudi_sysnotify_event_unregister(HDMI_TX_NOTIFY_DISCONNECT, NotifyHdmiTxPlugout, NULL);
	hudi_sysnotify_event_unregister(HDMI_TX_NOTIFY_EDIDREADY, NotifyHdmiTxReady, NULL);
	g_hdmiTxInfo.registerEvent = false;
}

static tvtype_e HdmiTxTvSysToTvType(tvsys_e tvSys)
{
	const tvtype_e tvSysMap[] = {
		[TVSYS_INVALID] = DEFAULT_TV_TYPE,
		[TVSYS_480I] = TV_NTSC,
		[TVSYS_480P] = TV_NTSC,
		[TVSYS_576I] = TV_PAL,
		[TVSYS_576P] = TV_PAL,
		[TVSYS_720P_50] = TV_LINE_720_30,
		[TVSYS_720P_60] = TV_LINE_720_30,
		[TVSYS_1080I_25] = TV_LINE_1080_25,
		[TVSYS_1080I_30] = TV_LINE_1080_30,
		[TVSYS_1080P_24] = TV_LINE_1080_24,
		[TVSYS_1080P_25] = TV_LINE_1080_25,
		[TVSYS_1080P_30] = TV_LINE_1080_30,
		[TVSYS_1080P_50] = TV_LINE_1080_50,
		[TVSYS_1080P_60] = TV_LINE_1080_60,
		[TVSYS_3840X2160P_30] = TV_LINE_3840X2160_30,
		[TVSYS_4096X2160P_30] = TV_LINE_3840X2160_30,
		[TVSYS_3840X1080P_60] = TV_LINE_3840X2160_30,
	};

	int count = sizeof(tvSysMap)/sizeof(tvSysMap[0]);
	if (count > (int)tvSys)
		return tvSysMap[(int)tvSys];
	else
		return DEFAULT_TV_TYPE;
}

static tvtype_e HdmiTxTvModeToTvType(HsvcHdmiTxTvMode tvMode)
{
	const tvtype_e tvModeToTvTypeMap[] = {
		[HSVC_HDMITX_TVMODE_AUTO] = DEFAULT_TV_TYPE,
		[HSVC_HDMITX_TVMODE_480P] = TV_NTSC,
		[HSVC_HDMITX_TVMODE_576P] = TV_PAL,
		[HSVC_HDMITX_TVMODE_720P] = TV_LINE_720_30,
		[HSVC_HDMITX_TVMODE_2K] = TV_LINE_1080_60,
		[HSVC_HDMITX_TVMODE_4K] = TV_LINE_3840X2160_30,
	};
	return tvMode <= HSVC_HDMITX_TVMODE_4K ? tvModeToTvTypeMap[tvMode] : DEFAULT_TV_TYPE;
}

static tvtype_e HdmiTxGetBestTvType(hdmi_edidinfo_t *edid)
{
	tvsys_e bestTvSys = edid->best_tvsys;
	return HdmiTxTvSysToTvType(bestTvSys);
}

static int HdmiTxReadEdid(hdmi_edidinfo_t *edid, int timeOut)
{
	int rc = 0;
	hudi_handle handle = NULL;

	do {
		if (hudi_hdmi_open(&handle)) {
			hsvc_log(HSVC_LL_ERROR, "hudi_hdmi_open() fail!");
			rc = HDMITX_ERR_OPEN;
			break;
		}

		int loopCnt = timeOut / 200;
		int sleepUs = 200 * 1000;
		do {
			rc = hudi_hdmi_edid_info_get(handle, edid);
			if (0 == rc)
				break;
			if (timeOut)
				usleep(sleepUs);
		} while ((loopCnt --) > 0);

		if (rc) {
			hsvc_log(HSVC_LL_ERROR, "hudi_hdmi_edid_info_get() fail!");
			rc = HDMITX_ERR_GET_EDID;
			break;
		}
		printf("%s(), best_tvsys:%d\n", __func__, (int)edid->best_tvsys);		
	} while (0);

	if (handle)
		hudi_hdmi_close(handle);

	return rc;
}

static bool HdmiTxMatchTvSys(hdmi_edidinfo_t *edid, HsvcHdmiTxTvMode tvMode)
{
	tvtype_e supportTvType;
	tvtype_e tvType = HdmiTxTvModeToTvType(tvMode);

    for (int i = 0; i < edid->num_tvsys; i++ ) {
    	supportTvType = HdmiTxTvSysToTvType(edid->tvsys[i]);
    	if (supportTvType == tvType)
    		return true;
    }

    printf("%s(), No match TV type:%d, TV sys list:\n", __func__, (int)tvType);
    for (int i = 0; i < edid->num_tvsys; i++ ) {
    	printf("      Tv sys(%d): %d\n", i+1, (int)edid->tvsys[i]);
    }

    return false;
}

static bool TvTypeIsSame(tvtype_e tvType)
{
	hudi_handle handle = NULL;
	if (hudi_display_open(&handle))
		return false;

	dis_tvsys_t tvSysInfo = { 0, };
	tvSysInfo.distype = g_hdmiTxInfo.disType;
	tvSysInfo.layer = g_hdmiTxInfo.disLayer;
	if (hudi_display_tvsys_get(handle, &tvSysInfo)) {
		hudi_display_close(handle);
		return false;
	}

	hudi_display_close(handle);

	if (tvType == tvSysInfo.tvtype)
		return true;
	else 
		return false;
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

static int GetDacType(void)
{
	int dacType = -1;
#ifdef __HCRTOS__
	const char *status = NULL;
	int np = fdt_node_probe_by_path("/hcrtos/de-engine");
	if (np >= 0) {
		fdt_get_property_string_index(np, "status", 0, &status);
		if (!strcmp(status, "okay")) {
			fdt_get_property_u_32_index(np, "vga-output", 0, &dacType);
			if (dacType > 0) {
				dacType = DAC_TYPE_VGA;
			} else {
				fdt_get_property_u_32_index(np, "cvbs-output", 0, &dacType);
				if (dacType > 0) {
					dacType = DAC_TYPE_CVBS;
				}
			}
		}
	}
#else
	char status[16] = {0};
	GetDtsString("/proc/device-tree/hcrtos/de-engine/status", status, sizeof(status));
	if(!strcmp(status, "okay"))	{
		dacType = GetDtsInt32("/proc/device-tree/hcrtos/de-engine/vga-output");
		if (dacType > 0) {
			dacType = DAC_TYPE_VGA;
		} else {
			dacType = GetDtsInt32("/proc/device-tree/hcrtos/de-engine/cvbs-output");
			if (dacType > 0) {
				dacType = DAC_TYPE_CVBS;
			}
		}
	}
#endif
	return dacType;
}

static bool GetDualOutputEnable(void)
{
	int dualOutput = 0;
#ifdef __HCRTOS__
	const char *status = NULL;
	int np = fdt_node_probe_by_path("/hcrtos/de-engine");
	if (np >= 0) {
		fdt_get_property_string_index(np, "status", 0, &status);
		if (!strcmp(status, "okay"))
			fdt_get_property_u_32_index(np, "dual-output", 0, &dualOutput);
	}  
#else
	char status[16] = { 0 };
	GetDtsString("/proc/device-tree/hcrtos/de-engine/status", status, sizeof(status));
	if(!strcmp(status, "okay"))
		dualOutput = GetDtsInt32("/proc/device-tree/hcrtos/de-engine/dual-output");
#endif	
	return (bool)dualOutput;
}

static int DacRegister(hudi_handle handle, int dacType)
{
	dis_dac_param_t dacParam = { 0, };

	if (DAC_TYPE_CVBS == dacType) {
		dacParam.distype = DIS_TYPE_SD;
		dacParam.info.type = DIS_DAC_CVBS;
		dacParam.info.dac.enable = true;
		dacParam.info.dac.dacidx.cvbs.cv = (1 << 0);
		dacParam.info.dac.progressive = false;
	} else if (DAC_TYPE_VGA == dacType) {
		dacParam.distype = g_hdmiTxInfo.disType;
		dacParam.info.type = DIS_DAC_RGB;
		dacParam.info.dac.enable = true;
		dacParam.info.dac.progressive = true;
		dacParam.info.dac.dacidx.rgb.r = 4;
		dacParam.info.dac.dacidx.rgb.g = 2;
		dacParam.info.dac.dacidx.rgb.b = 1;
	} else {
		return -1;
	}

	return hudi_display_dac_register(handle, &dacParam);
}

static int DacUnregister(hudi_handle handle, int dacType)
{
	dis_dac_param_t dacParam = { 0, };

	if (DAC_TYPE_CVBS == dacType) {
		dacParam.distype = DIS_TYPE_SD;
		dacParam.info.type = DIS_DAC_CVBS;
	}
	else if (DAC_TYPE_VGA == dacType) {
		dacParam.distype = g_hdmiTxInfo.disType;
		dacParam.info.type = DIS_DAC_RGB;
	} else {
		return -1;
	}

	return hudi_display_dac_unregister(handle, &dacParam);	
}

static int SetSdTvSys(hudi_handle *handle, dis_tvsys_t *disTvSys)
{
	dis_tvsys_t tvSys = *disTvSys;

	tvSys.distype = DIS_TYPE_SD;
	if(tvSys.tvtype == TV_LINE_720_25 || tvSys.tvtype == TV_LINE_1080_25 ||
		tvSys.tvtype == TV_LINE_1080_50 || tvSys.tvtype == TV_PAL) {
		tvSys.tvtype = TV_PAL;
	}
	else if (tvSys.tvtype == TV_LINE_720_30 || tvSys.tvtype == TV_LINE_1080_30 ||
		tvSys.tvtype == TV_LINE_1080_60 || tvSys.tvtype == TV_LINE_4096X2160_30 ||
		tvSys.tvtype == TV_LINE_3840X2160_30 || tvSys.tvtype == TV_NTSC) {
		tvSys.tvtype = TV_NTSC;
	}
	else {
		printf("tvtype not common value, please do other choice again\n");
		return -1;
	}
	tvSys.progressive = false;

	return hudi_display_tvsys_set(handle, &tvSys);
}

static int HdmiTxDoTvSys(tvtype_e tvType)
{
	int ret = -1;
	hudi_handle handle = NULL;
	if (hudi_display_open(&handle))
		return -1;

	dis_tvsys_t disTvSys = { 0, };
	disTvSys.distype = g_hdmiTxInfo.disType;
	disTvSys.layer = g_hdmiTxInfo.disLayer;
	disTvSys.tvtype = tvType;
	disTvSys.progressive = 0;
	switch (tvType)
	{
	case TV_LINE_720_25:
	case TV_LINE_720_30:
	case TV_LINE_1080_50:
	case TV_LINE_1080_60:
	case TV_LINE_4096X2160_30:
	case TV_LINE_3840X2160_30:
		disTvSys.progressive = 1;
		break;
	default: 
		break;
	}

	if (g_hdmiTxInfo.dualOutput) {
		DacUnregister(handle, g_hdmiTxInfo.dacType);
		ret = hudi_display_tvsys_set(handle, &disTvSys);
		SetSdTvSys(handle, &disTvSys);
		DacRegister(handle, g_hdmiTxInfo.dacType);
	} else {
		ret = hudi_display_tvsys_set(handle, &disTvSys);
	}

	hudi_display_close(handle);
	return ret;
}

static void SendSetTvSysNotify(tvtype_e tvType)
{
	Topic topic = TOPIC_HSVC_HDMITX_NOTIFY;
	HsvcHdmiTxNotifyTopic notify;
	notify.msgType = HSVC_HDMITX_MSG_SET_TV_MODE;
	notify.value = (unsigned int)g_hdmiTxInfo.disType;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int HdmiTxSetTvSys(HsvcHdmiTxTvMode tvMode, int timeOut)
{
	int save = 0;
	int ret = 0;
	tvtype_e realTvType = DEFAULT_TV_TYPE;
	hdmi_edidinfo_t edidInfo = { 0, };
	Request request = { 0 };	

	printf("%s(), tvMode:%d\n", __func__, (int)tvMode);

	if (g_hdmiTxInfo.settingFlag) {
		return true;
	}
	pthread_mutex_lock(&g_hdmiTxInfo.setMutex);
	g_hdmiTxInfo.settingFlag = true;
	do {
		ret = HdmiTxReadEdid(&edidInfo, timeOut);
		if (0 == ret) {
			if (HSVC_HDMITX_TVMODE_AUTO == tvMode) {
				realTvType = HdmiTxGetBestTvType(&edidInfo);
			} else {
				if (HdmiTxMatchTvSys(&edidInfo, tvMode)) {
					realTvType = HdmiTxTvModeToTvType(tvMode);
				} else {
					realTvType = HdmiTxGetBestTvType(&edidInfo);
				}
			}
			g_hdmiTxInfo.edidInfo = edidInfo;
		} else if (HDMITX_ERR_OPEN == ret){
			break;
		} else {
			//Get edid fail(may be time out), set the default tv type of persistantmem
			realTvType = g_hdmiTxInfo.tvType;
		}

		if (tvMode != g_hdmiTxInfo.tvMode) {
			//save TV sys app storage data
			memset(&request, 0, sizeof(request));
			request.msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_TV_MODE;
			request.data = (void*)tvMode;
			SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);

			g_hdmiTxInfo.tvMode = tvMode;
			save = 1;
		}

		printf("%s(), realTvType:%d\n", __func__, (int)realTvType);

		if (TvTypeIsSame(realTvType)) {
			printf("%s(), same TV type, not need reset!\n", __func__);
			break;
		} else {
			if (!HdmiTxDoTvSys(realTvType)) {
				//save TV sys to sys storage data
				memset(&request, 0, sizeof(request));
				request.msgId = HSVC_PROPERTY_MSG_SET_SYSTEM_TV_TYPE;
				request.data = (void*)realTvType;
				SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);

				g_hdmiTxInfo.tvType = (unsigned char)realTvType;
				save = 1;

				SendSetTvSysNotify(realTvType);
			}
		}

		if (save) {
			memset(&request, 0, sizeof(request));
			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);
		}
	} while (0);

	g_hdmiTxInfo.settingFlag = false;
	pthread_mutex_unlock(&g_hdmiTxInfo.setMutex);

	return ret;
}

static void *SetTvSysThread(void *arg)
{
	HsvcHdmiTxTvMode tvMode  = (HsvcHdmiTxTvMode)arg;

	HdmiTxSetTvSys(tvMode, 3000);

	return NULL;
}

static void SetTvSysStart(uint32_t arg)
{
	pthread_t thread_id = 0;
	pthread_attr_t attr;    

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
	pthread_create(&thread_id, &attr, SetTvSysThread, (void*)arg);
	pthread_attr_destroy(&attr);
}

static void GetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	switch (msgId) {
	case HSVC_PROPERTY_MSG_GET_DISPLAY_TV_MODE:
		g_hdmiTxInfo.tvMode = (HsvcHdmiTxTvMode)response->data;
		SetTvSysStart((uint32_t)(g_hdmiTxInfo.tvMode));
		break;
	case HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE:
		g_hdmiTxInfo.tvType = (unsigned char)response->data;
		break;
	default:
		break;
	}
}

static int InitHdmiTxProperty(void)
{
	HsvcMultiDisSetting disSetting = { 0, };

	GetMultiDisSetting(MULTI_DIS_HDMI_TX, &disSetting);

	memset(&g_hdmiTxInfo, 0, sizeof(g_hdmiTxInfo));

	g_hdmiTxInfo.disType = disSetting.disType;
	g_hdmiTxInfo.disLayer = disSetting.disLayer;
	g_hdmiTxInfo.dualOutput = GetDualOutputEnable();
	g_hdmiTxInfo.dacType = GetDacType();

	pthread_mutex_init(&g_hdmiTxInfo.setMutex, NULL);

	Request request = { 0 };

	request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetPropertyCallback);

	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_TV_MODE;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetPropertyCallback);
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_HDMITX_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	HdmiTxRegisterEvent();

	g_propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	if (InitHdmiTxProperty())
		return FALSE;

	Topic topic = TOPIC_HSVC_HDMITX_NOTIFY;
	SAMGR_AddTopic(&topic);

	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	//int32_t sessionId = (int32_t)msg->msgValue;

	switch (msg->msgId) {
	case HSVC_HDMITX_MSG_SET_TV_MODE: {
		int	ret = HdmiTxSetTvSys((HsvcHdmiTxTvMode)msg->data, 0);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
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

static Service g_hdmiTxService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	hudi_handle handle = NULL;
	if (hudi_hdmi_open(&handle)) {
		hsvc_log(HSVC_LL_ERROR, "%s(), hudi_hdmi_open() fail!", __func__);
		return;
	}
	hudi_hdmi_close(handle);

	SAMGR_GetInstance()->RegisterService(&g_hdmiTxService);
	hsvc_log(HSVC_LL_INFO, "Register HdmiTx Service");
}

SYSEX_SERVICE_INIT(Init);
