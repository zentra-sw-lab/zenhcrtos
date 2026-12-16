#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <net/if.h>
#include <netinet/in.h>

#include <log_inner.h>
#include <samgr/samgr_lite.h>

#ifdef __HCRTOS__
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <uapi/hcuapi/wireless_priv.h>
#endif

#include "hsvc_hdmi_net_display.h"
#include "hdmi_net_display_runtime.h"
#include "pair_hw.h"

#define HND_DBG(bit, ll, logfmt, ...)                                                   \
	do {                                                                            \
		if (g_hdmiNetDisplayDebugMask & (uint32_t)(bit))                        \
			hsvc_log((ll), logfmt, ##__VA_ARGS__);                          \
	} while (0)

static volatile uint32_t g_hdmiNetDisplayDebugMask;

uint32_t hsvc_hdmi_net_display_debug_mask_get(void)
{
	return g_hdmiNetDisplayDebugMask;
}

typedef struct {
	pthread_mutex_t mutex;
	HsvcHdmiNetDisplayStatus status;
	HsvcHdmiNetDisplaySourceStartReq sourceReq;
	HsvcHdmiNetDisplaySinkStartReq sinkReq;
	bool isInitialized;
#ifdef __HCRTOS__
	TaskHandle_t workerTask;
#else
	pthread_t workerThread;
	bool workerThreadCreated;
#endif
} HdmiNetDisplayContext;

static HdmiNetDisplayContext g_hdmiNetDisplay;

static const char *GetTransportArg(HsvcHdmiNetDisplayTransportMode transportMode)
{
	switch (transportMode) {
	case HSVC_HDMI_NET_DISPLAY_TRANSPORT_TCP:
		return "tcp";
	case HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP:
		return "udp";
	case HSVC_HDMI_NET_DISPLAY_TRANSPORT_KCP:
		return "kcp";
	default:
		return "unknown";
	}
}

static int RunStopCommands(HsvcHdmiNetDisplayRole role)
{
	if (role == HSVC_HDMI_NET_DISPLAY_ROLE_SOURCE) {
		return hsvc_hdmi_net_display_source_stop();
	}

	return hsvc_hdmi_net_display_sink_stop();
}

static int SetApB2uFlags(const HsvcHdmiNetDisplayApB2uFlagsReq *req)
{
#ifdef __HCRTOS__
	struct iw_driver_cfg cfg = { 0 };
	struct ifreq ifr = { 0 };
	int skfd;
	int ret;
#endif

	if (req == NULL)
		return -1;

#ifdef __HCRTOS__
	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0) {
		hsvc_log(HSVC_LL_ERROR, "HdmiNetDisplay set AP B2U flags: socket failed");
		return -1;
	}

	cfg.cmd = IW_DRIVER_CFG_SET_AP_B2U_FLAGS;
	cfg.u.ap_b2u.src_flags = req->srcFlags;
	cfg.u.ap_b2u.fwd_flags = req->fwdFlags;

	strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ - 1);
	ifr.ifr_data = (char *)&cfg;

	ret = ioctl(skfd, IW_PRIV_DRIVER_CFG, &ifr);
	close(skfd);
	if (ret < 0) {
		hsvc_log(HSVC_LL_ERROR,
			 "HdmiNetDisplay set AP B2U flags failed: src=0x%02x fwd=0x%02x",
			 req->srcFlags, req->fwdFlags);
		return -1;
	}

	return 0;
#else
	return -1;
#endif
}

static void PublishNotifyLocked(HsvcHdmiNetDisplayNotifyType notifyType)
{
	HsvcHdmiNetDisplayNotifyTopic notify = { 0 };
	Topic topic = TOPIC_HSVC_HDMI_NET_DISPLAY_NOTIFY;

	notify.notifyType = notifyType;
	notify.status = g_hdmiNetDisplay.status;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static void PublishStatusLocked(HsvcHdmiNetDisplayNotifyType notifyType)
{
	PublishNotifyLocked(notifyType);
}

void hsvc_hdmi_net_display_publish_hdmi_rx_hotplug(bool plugged_in)
{
	HsvcHdmiNetDisplayNotifyType notifyType;
	bool forward_source = false;

	if (!g_hdmiNetDisplay.isInitialized)
		return;

	notifyType = plugged_in ? HSVC_HDMI_NET_DISPLAY_NOTIFY_HDMI_RX_PLUGIN :
				  HSVC_HDMI_NET_DISPLAY_NOTIFY_HDMI_RX_PLUGOUT;

	pthread_mutex_lock(&g_hdmiNetDisplay.mutex);
	g_hdmiNetDisplay.status.hdmiRxPlugIn = plugged_in;
	forward_source = g_hdmiNetDisplay.status.running &&
			 g_hdmiNetDisplay.status.role == HSVC_HDMI_NET_DISPLAY_ROLE_SOURCE;
	PublishNotifyLocked(notifyType);
	pthread_mutex_unlock(&g_hdmiNetDisplay.mutex);

	if (forward_source)
		hsvc_hdmi_net_display_source_hdmi_rx_hotplug(plugged_in);
}

static void WorkerFailed(int ret)
{
	pthread_mutex_lock(&g_hdmiNetDisplay.mutex);
	g_hdmiNetDisplay.status.ret = ret;
	g_hdmiNetDisplay.status.lastError = ret;
	g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
	g_hdmiNetDisplay.status.running = false;
	memset(g_hdmiNetDisplay.status.serverIp, 0, sizeof(g_hdmiNetDisplay.status.serverIp));
	memset(&g_hdmiNetDisplay.sourceReq, 0, sizeof(g_hdmiNetDisplay.sourceReq));
	memset(&g_hdmiNetDisplay.sinkReq, 0, sizeof(g_hdmiNetDisplay.sinkReq));
	PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
#ifndef __HCRTOS__
	g_hdmiNetDisplay.workerThreadCreated = false;
#endif
	pthread_mutex_unlock(&g_hdmiNetDisplay.mutex);
}

#ifdef __HCRTOS__
static void HdmiNetDisplayWorker(void *args)
#else
static void *HdmiNetDisplayWorker(void *args)
#endif
{
	HsvcHdmiNetDisplayRole role;
	HsvcHdmiNetDisplaySourceStartReq sourceReq;
	HsvcHdmiNetDisplaySinkStartReq sinkReq;
	int ret = 0;

	(void)args;

	pthread_mutex_lock(&g_hdmiNetDisplay.mutex);
	role = g_hdmiNetDisplay.status.role;
	sourceReq = g_hdmiNetDisplay.sourceReq;
	sinkReq = g_hdmiNetDisplay.sinkReq;
	pthread_mutex_unlock(&g_hdmiNetDisplay.mutex);

	HND_DBG(HSVC_HDMI_NET_DISPLAY_DEBUG_WORKER, HSVC_LL_INFO,
		"HdmiNetDisplay worker: role=%d begin", (int)role);

	if (role == HSVC_HDMI_NET_DISPLAY_ROLE_SOURCE) {
		if (sourceReq.serverIp[0] == '\0') {
			snprintf(sourceReq.serverIp, sizeof(sourceReq.serverIp), "%s",
				 sourceReq.broadcastMode ? "255.255.255.255" : "192.168.61.1");
		}
		hsvc_log(HSVC_LL_NOTICE,
			 "HdmiNetDisplay start source: server=%s broadcast=%d audio=%u video=%d enc=%d acache=%d vcache=%d transport=%s",
			 sourceReq.serverIp, sourceReq.broadcastMode ? 1 : 0,
			 (unsigned int)sourceReq.audioPath, sourceReq.videoPath, sourceReq.encType,
			 sourceReq.audioCache, sourceReq.videoCache, GetTransportArg(sourceReq.transportMode));
		ret = hsvc_hdmi_net_display_source_start(&sourceReq);
	} else {
		hsvc_log(HSVC_LL_NOTICE, "HdmiNetDisplay start sink: transport=%s",
			 GetTransportArg(sinkReq.transportMode));
		ret = hsvc_hdmi_net_display_sink_start(&sinkReq);
	}

	if (ret) {
		HND_DBG(HSVC_HDMI_NET_DISPLAY_DEBUG_WORKER, HSVC_LL_WARNING,
			"HdmiNetDisplay worker: start failed ret=%d", ret);
		WorkerFailed(ret);
	} else {
		HND_DBG(HSVC_HDMI_NET_DISPLAY_DEBUG_WORKER, HSVC_LL_INFO,
			"HdmiNetDisplay worker: start ok role=%d", (int)role);
	}
#ifdef __HCRTOS__
	vTaskDelete(NULL);
#else
	pthread_mutex_lock(&g_hdmiNetDisplay.mutex);
	g_hdmiNetDisplay.workerThreadCreated = false;
	pthread_mutex_unlock(&g_hdmiNetDisplay.mutex);
	return NULL;
#endif
}

static int StartSourceServiceLocked(const HsvcHdmiNetDisplaySourceStartReq *req)
{
	int ret;

	if (req == NULL) {
		g_hdmiNetDisplay.status.lastError = -1;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return -1;
	}

	if (g_hdmiNetDisplay.status.running) {
		g_hdmiNetDisplay.status.lastError = -1;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return -1;
	}

	g_hdmiNetDisplay.sourceReq = *req;
	g_hdmiNetDisplay.status.ret = 0;
	g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_RUNNING;
	g_hdmiNetDisplay.status.role = HSVC_HDMI_NET_DISPLAY_ROLE_SOURCE;
	g_hdmiNetDisplay.status.transportMode = req->transportMode;
	g_hdmiNetDisplay.status.encType = req->encType;
	g_hdmiNetDisplay.status.lastError = 0;
	g_hdmiNetDisplay.status.running = true;
	g_hdmiNetDisplay.status.connected = false;
	snprintf(g_hdmiNetDisplay.status.serverIp, sizeof(g_hdmiNetDisplay.status.serverIp), "%s", req->serverIp);

	hsvc_log(HSVC_LL_NOTICE,
		 "HdmiNetDisplay source start requested: transport=%d enc=%d server=%s acache=%d vcache=%d",
		 req->transportMode, req->encType, req->serverIp, req->audioCache, req->videoCache);
#ifdef __HCRTOS__
	ret = xTaskCreate(HdmiNetDisplayWorker, "hdmi_net_display", 0x2000, NULL, portPRI_TASK_NORMAL,
			  &g_hdmiNetDisplay.workerTask);
	if (ret != pdPASS) {
		g_hdmiNetDisplay.workerTask = NULL;
		g_hdmiNetDisplay.status.ret = -1;
		g_hdmiNetDisplay.status.lastError = -1;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		g_hdmiNetDisplay.status.running = false;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return -1;
	}
#else
	ret = pthread_create(&g_hdmiNetDisplay.workerThread, NULL, HdmiNetDisplayWorker, NULL);
	if (ret != 0) {
		g_hdmiNetDisplay.workerThreadCreated = false;
		g_hdmiNetDisplay.status.ret = ret;
		g_hdmiNetDisplay.status.lastError = ret;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		g_hdmiNetDisplay.status.running = false;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return ret;
	}
	pthread_detach(g_hdmiNetDisplay.workerThread);
	g_hdmiNetDisplay.workerThreadCreated = true;
#endif
	PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_STATE);
	return 0;
}

static int StartSinkServiceLocked(const HsvcHdmiNetDisplaySinkStartReq *req)
{
	int ret;

	if (req == NULL) {
		g_hdmiNetDisplay.status.lastError = -1;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return -1;
	}

	if (g_hdmiNetDisplay.status.running) {
		g_hdmiNetDisplay.status.lastError = -1;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return -1;
	}

	g_hdmiNetDisplay.sinkReq = *req;
	g_hdmiNetDisplay.status.ret = 0;
	g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_RUNNING;
	g_hdmiNetDisplay.status.role = HSVC_HDMI_NET_DISPLAY_ROLE_SINK;
	g_hdmiNetDisplay.status.transportMode = req->transportMode;
	g_hdmiNetDisplay.status.encType = HSVC_HDMI_NET_DISPLAY_ENC_MJPEG;
	g_hdmiNetDisplay.status.lastError = 0;
	g_hdmiNetDisplay.status.running = true;
	g_hdmiNetDisplay.status.connected = false;
	memset(g_hdmiNetDisplay.status.serverIp, 0, sizeof(g_hdmiNetDisplay.status.serverIp));

	hsvc_log(HSVC_LL_NOTICE,
		 "HdmiNetDisplay sink start requested: transport=%d",
		 req->transportMode);
#ifdef __HCRTOS__
	ret = xTaskCreate(HdmiNetDisplayWorker, "hdmi_net_display", 0x2000, NULL, portPRI_TASK_NORMAL,
			  &g_hdmiNetDisplay.workerTask);
	if (ret != pdPASS) {
		g_hdmiNetDisplay.workerTask = NULL;
		g_hdmiNetDisplay.status.ret = -1;
		g_hdmiNetDisplay.status.lastError = -1;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		g_hdmiNetDisplay.status.running = false;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return -1;
	}
#else
	ret = pthread_create(&g_hdmiNetDisplay.workerThread, NULL, HdmiNetDisplayWorker, NULL);
	if (ret != 0) {
		g_hdmiNetDisplay.workerThreadCreated = false;
		g_hdmiNetDisplay.status.ret = ret;
		g_hdmiNetDisplay.status.lastError = ret;
		g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_ERROR;
		g_hdmiNetDisplay.status.running = false;
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
		return ret;
	}
	pthread_detach(g_hdmiNetDisplay.workerThread);
	g_hdmiNetDisplay.workerThreadCreated = true;
#endif
	PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_STATE);
	return 0;
}

static int StopServiceLocked(void)
{
	int ret;

	if (!g_hdmiNetDisplay.status.running) {
		return 0;
	}

	ret = RunStopCommands(g_hdmiNetDisplay.status.role);
	g_hdmiNetDisplay.status.ret = ret;
	g_hdmiNetDisplay.status.state = ret ? HSVC_HDMI_NET_DISPLAY_STATE_ERROR : HSVC_HDMI_NET_DISPLAY_STATE_IDLE;
	g_hdmiNetDisplay.status.lastError = ret;
	g_hdmiNetDisplay.status.running = ret ? true : false;
	g_hdmiNetDisplay.status.connected = false;
	memset(g_hdmiNetDisplay.status.serverIp, 0, sizeof(g_hdmiNetDisplay.status.serverIp));
	if (!ret) {
		memset(&g_hdmiNetDisplay.sourceReq, 0, sizeof(g_hdmiNetDisplay.sourceReq));
		memset(&g_hdmiNetDisplay.sinkReq, 0, sizeof(g_hdmiNetDisplay.sinkReq));
		hsvc_log(HSVC_LL_NOTICE, "HdmiNetDisplay stop requested");
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_STATE);
	} else {
		hsvc_log(HSVC_LL_ERROR, "HdmiNetDisplay stop failed: ret=%d", ret);
		PublishStatusLocked(HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR);
	}
	return ret;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_HDMI_NET_DISPLAY_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	memset(&g_hdmiNetDisplay, 0, sizeof(g_hdmiNetDisplay));
	pthread_mutex_init(&g_hdmiNetDisplay.mutex, NULL);
	g_hdmiNetDisplay.status.state = HSVC_HDMI_NET_DISPLAY_STATE_IDLE;
	g_hdmiNetDisplay.isInitialized = true;

	Topic topic = TOPIC_HSVC_HDMI_NET_DISPLAY_NOTIFY;
	SAMGR_AddTopic(&topic);
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int ret = 0;

	(void)service;
	if (!g_hdmiNetDisplay.isInitialized || msg == NULL) {
		return FALSE;
	}

	pthread_mutex_lock(&g_hdmiNetDisplay.mutex);
	HND_DBG(HSVC_HDMI_NET_DISPLAY_DEBUG_MSG, HSVC_LL_INFO, "HdmiNetDisplay msg id=0x%x",
		(unsigned int)msg->msgId);
	switch ((int32_t)msg->msgId) {
	case HSVC_HDMI_NET_DISPLAY_MSG_START_SOURCE:
		ret = StartSourceServiceLocked((const HsvcHdmiNetDisplaySourceStartReq *)msg->data);
		break;
	case HSVC_HDMI_NET_DISPLAY_MSG_START_SINK:
		ret = StartSinkServiceLocked((const HsvcHdmiNetDisplaySinkStartReq *)msg->data);
		break;
	case HSVC_HDMI_NET_DISPLAY_MSG_STOP:
		ret = StopServiceLocked();
		break;
	case HSVC_HDMI_NET_DISPLAY_MSG_GET_STATUS: {
		HsvcHdmiNetDisplayStatus *resp = malloc(sizeof(*resp));
		if (resp != NULL) {
			*resp = g_hdmiNetDisplay.status;
			resp->connected = resp->running &&
					  resp->role == HSVC_HDMI_NET_DISPLAY_ROLE_SINK &&
					  hsvc_hdmi_net_display_sink_is_connected();
			resp->audioOnlyNoVideo = resp->running &&
						 resp->role == HSVC_HDMI_NET_DISPLAY_ROLE_SINK &&
						 hsvc_hdmi_net_display_sink_is_audio_only_no_video();
			Response response = { .data = resp, .len = sizeof(*resp) };
			SAMGR_SendResponse(msg, &response);
		} else {
			ret = -1;
			Response response = { .data = NULL, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_HDMI_NET_DISPLAY_MSG_SET_H264_ENC_PARAM:
		ret = hsvc_hdmi_net_display_source_set_h264_enc_param(
			(const HsvcHdmiNetDisplayH264EncParamReq *)msg->data);
		break;
	case HSVC_HDMI_NET_DISPLAY_MSG_SET_H264_ADAPT_FIELDS: {
		const HsvcHdmiNetDisplayH264AdaptFieldReq *p =
			(const HsvcHdmiNetDisplayH264AdaptFieldReq *)msg->data;

		if (p == NULL) {
			ret = -1;
			break;
		}
		ret = hsvc_hdmi_net_display_source_set_h264_adapt_field_mask(p->fieldMask);
		break;
	}
	case HSVC_HDMI_NET_DISPLAY_MSG_REQUEST_H264_IDR:
		ret = hsvc_hdmi_net_display_source_request_h264_idr();
		break;
	case HSVC_HDMI_NET_DISPLAY_MSG_SET_DEBUG: {
		const HsvcHdmiNetDisplayDebugReq *dbg = (const HsvcHdmiNetDisplayDebugReq *)msg->data;

		if (dbg == NULL) {
			ret = -1;
			break;
		}
		g_hdmiNetDisplayDebugMask = dbg->mask;
		hsvc_log(HSVC_LL_NOTICE, "HdmiNetDisplay debug mask = 0x%08x", (unsigned int)dbg->mask);
		ret = 0;
		break;
	}
	case HSVC_HDMI_NET_DISPLAY_MSG_SET_VIDDEC_SHOW_MOSAIC_ON_ERR: {
		const HsvcHdmiNetDisplayViddecShowMosaicOnErrReq *p =
			(const HsvcHdmiNetDisplayViddecShowMosaicOnErrReq *)msg->data;

		if (p == NULL) {
			ret = -1;
			break;
		}
		if (!g_hdmiNetDisplay.status.running) {
			ret = -1;
			break;
		}
		/* This control applies to sink-side viddec only. */
		if (g_hdmiNetDisplay.status.role != HSVC_HDMI_NET_DISPLAY_ROLE_SINK) {
			ret = -1;
			break;
		}
		ret = hsvc_hdmi_net_display_sink_set_viddec_show_mosaic_on_err(p->enable);
		break;
	}
	case HSVC_HDMI_NET_DISPLAY_MSG_SET_AP_B2U_FLAGS:
		ret = SetApB2uFlags((const HsvcHdmiNetDisplayApB2uFlagsReq *)msg->data);
		break;
	case HSVC_HDMI_NET_DISPLAY_MSG_PAIR_INJECT_EDID: {
		const HsvcHdmiNetDisplayPairInjectEdidReq *p =
			(const HsvcHdmiNetDisplayPairInjectEdidReq *)msg->data;

		if (p == NULL) {
			ret = -1;
			break;
		}
		ret = hsvc_hdmi_net_display_pair_inject_edid(p->ssid);
		break;
	}
	case HSVC_HDMI_NET_DISPLAY_MSG_PAIR_READ_SSID: {
		HsvcHdmiNetDisplayPairReadSsidResp *resp = malloc(sizeof(*resp));

		if (resp == NULL) {
			ret = -1;
			Response response = { .data = NULL, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memset(resp, 0, sizeof(*resp));
		resp->result = hsvc_hdmi_net_display_pair_read_ssid(resp->ssid,
								    sizeof(resp->ssid));
		{
			Response response = { .data = resp, .len = sizeof(*resp) };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	default:
		ret = -1;
		break;
	}
	pthread_mutex_unlock(&g_hdmiNetDisplay.mutex);

	if (msg->msgId != HSVC_HDMI_NET_DISPLAY_MSG_GET_STATUS &&
	    msg->msgId != HSVC_HDMI_NET_DISPLAY_MSG_PAIR_READ_SSID) {
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
	}
	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x1000, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_hdmiNetDisplayService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_hdmiNetDisplayService);
	hsvc_log(HSVC_LL_INFO, "Register HdmiNetDisplay Service");
}

SYSEX_SERVICE_INIT(Init);
