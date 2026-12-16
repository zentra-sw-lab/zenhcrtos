#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <unistd.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <log_inner.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <hcuapi/fb.h>
#include <hudi/hudi_cvbsrx.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_flash.h>
#include <hudi/hudi_snd.h>
#include <hudi/hudi_snd_i2si.h>
#include <hudi/hudi_sysnotify.h>
#include <hsvc_com_inner.h>
#include <hsvc_display_mgr.h>
#include <hsvc_cvbsrx.h>
#include <hsvc_bt.h>
#include <hsvc_audio_mgr.h>
#include <hsvc_reverse.h>

#define TV_TYPE	TV_NTSC

static int g_cvbsGain;
static int g_registerEnable = 0;
static int g_cvbsRxVol = -1;
static bool g_tvDecStart = false;
static HsvcReverseDisInitArgs g_lastPndArgs;
static bool g_tvDecIsResume = false;
static int pnd_rotate = 0;
static int pnd_mirror = 0;
static volatile int g_trainigDone = 0;
static hudi_handle g_cvbsHdl = NULL;
static hudi_handle g_i2soHdl = NULL;
static hudi_handle g_i2siHdl = NULL;
static Identity g_displayId = INVALID_IDENTITY;
static Identity g_propId = INVALID_IDENTITY;
static HsvcCvbsRxInitArgs g_cvbsRxArgs = { 0, };
static int g_cvbsPlugin = 0;
static HsvcMultiDisSetting g_cvbsDisSet = { 0, };

static void CvbsRxSetAspect(void);
static void CvbsRxSetFlipMode(hudi_handle handle, rotate_type_e rotateType, mirror_type_e mirrorType);

static void GetDisplayCallback(const Request *request, const Response *response)
{
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM: {
		if (g_cvbsHdl) {
			HsvcDisplayMgrFlipParam *flipParam = (HsvcDisplayMgrFlipParam*)response->data;
			// printf("  \n  flipParam->disRotateMode = %d    flipParam->horizontalMirror = %d  \n",flipParam->disRotateMode,flipParam->horizontalMirror);
			CvbsRxSetFlipMode(g_cvbsHdl, (rotate_type_e)((flipParam->disRotateMode + pnd_rotate)%4),
				(mirror_type_e)(flipParam->horizontalMirror + pnd_mirror));
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM: {
		if (g_cvbsHdl) {
			HsvcZoomInfo *zoomInfo = (HsvcZoomInfo*)response->data;
			struct vdec_dis_rect rect;
			rect.src_rect.x = zoomInfo->srcRect.x;
			rect.src_rect.y = zoomInfo->srcRect.y;
			rect.src_rect.w = zoomInfo->srcRect.w;
			rect.src_rect.h = zoomInfo->srcRect.h;
			rect.dst_rect.x = zoomInfo->dstRect.x;
			rect.dst_rect.y = zoomInfo->dstRect.y;
			rect.dst_rect.w = zoomInfo->dstRect.w;
			rect.dst_rect.h = zoomInfo->dstRect.h;

			#if defined(CONFIG_HSVC_BT_AC6966YY)
			if (DIS_LAYER_AUXP == g_cvbsDisSet.disLayer) {
				//Set the fixed output zoom for auxp layer.
				HsvcPropertyDisArea area;
				if (!GetAuxLayerZoomScreen(g_cvbsDisSet.disType, &area)) {
					rect.dst_rect.x = area.x;
					rect.dst_rect.y = area.y;
					rect.dst_rect.w = area.w;
					rect.dst_rect.h = area.h;
				}
			}
			#endif

			hudi_cvbsrx_display_rect_set(g_cvbsHdl, &rect);
		}
		break;
	}
	default:
		break;
	}
}

static int SetDisFlipParam(void)
{
	Request request = { 0 };
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
	if (DIS_TYPE_HD == g_cvbsDisSet.disType)
		request.data = (void*)HSVC_DIS_TYPE_HD;
	else
		request.data = (void*)HSVC_DIS_TYPE_UHD;

	SAMGR_SendRequest((const Identity*)&g_displayId, &request, GetDisplayCallback);

	return 0;
}

static int SetDisZoomParam(void)
{
	Request request = { 0 };
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
	SAMGR_SendRequest((const Identity*)&g_displayId, &request, GetDisplayCallback);

	return 0;
}

static void GetPropertyCallback(const Request *request, const Response *response)
{
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_GAIN: {
		g_cvbsGain = (int)response->data;
		break;
	}
	default:
		break;
	}
}

static int GetCvbsGain(void)
{
	Request request = { .msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_GAIN };
	SAMGR_SendRequestSync((const Identity*)&g_propId, &request, GetPropertyCallback);

	return 0;
}

/* audio path: cvbs audio--> ADC --> i2si-->i2so --> speaker
*   i2si : L01;
*   start i2si
*/
static int CvbsRxAudioStart(void)
{
	int channels = 2;
	int rate = 44100;
	int periods = 16;
	int bitDepth = 16;
	int periodSize = 1536;
	int align = SND_PCM_ALIGN_RIGHT;
	int readSize = periodSize;
	int ret = 0;
	snd_pcm_format_t format = SND_PCM_FORMAT_S16_LE;
	snd_pcm_access_t access = SND_PCM_ACCESS_RW_INTERLEAVED;

	if ((g_i2siHdl) && (g_i2soHdl))
		return 0;

	if (hudi_snd_i2si_open(&g_i2siHdl) < 0) {
		hsvc_log(HSVC_LL_ERROR, "Open /dev/sndC0i2si fail");
		return -1;
	}

	hsvc_log(HSVC_LL_NOTICE, "g_i2siHdl SND_IOCTL_START done");
	if (hudi_snd_open(&g_i2soHdl, AUDSINK_SND_DEVBIT_I2SO) < 0) {
		hsvc_log(HSVC_LL_ERROR, "Open /dev/sndC0i2so error");
		hudi_snd_i2si_close(g_i2siHdl);
		g_i2siHdl = NULL;
		return -1;
	}
	hudi_snd_mute_set(g_i2soHdl, 1);

	struct snd_pcm_params i2siParams = { 0 };
	i2siParams.access = access;
	i2siParams.format = format;
	i2siParams.sync_mode = AVSYNC_TYPE_FREERUN;
	i2siParams.align = align;
	i2siParams.rate = rate;
	i2siParams.channels = channels;
	i2siParams.period_size = periodSize;
	i2siParams.periods = periods;
	i2siParams.bitdepth = bitDepth;
	i2siParams.start_threshold = 1;
	i2siParams.pcm_source = SND_PCM_SOURCE_AUDPAD;
	i2siParams.pcm_dest = SND_PCM_DEST_BYPASS;
	ret = hudi_snd_i2si_start(g_i2siHdl, &i2siParams);
	if (ret < 0) {
		hsvc_log(HSVC_LL_ERROR, "SND_IOCTL_HW_PARAMS error");
		hudi_snd_i2si_close(g_i2siHdl);
		g_i2siHdl = NULL;
		return -1;
	}

	struct snd_pcm_params i2soParams = { 0 };
	i2soParams.access = access;
	i2soParams.format = format;
	i2soParams.sync_mode = AVSYNC_TYPE_FREERUN;
	i2soParams.align = align;
	i2soParams.rate = rate;
	i2soParams.channels = channels;
	i2soParams.period_size = readSize;
	i2soParams.periods = periods;
	i2soParams.bitdepth = bitDepth;
	i2soParams.start_threshold = 2;
	hudi_snd_start(g_i2soHdl, &i2soParams);

	hudi_snd_mute_set(g_i2soHdl, 0);

	return 0;
}

static void CvbsRxAudioStop(void)
{

	if (g_i2soHdl) {
		hudi_snd_mute_set(g_i2soHdl, 1);
		hudi_snd_stop(g_i2soHdl);
		hudi_snd_close(g_i2soHdl);
		g_i2soHdl = NULL;
	}

	if (g_i2siHdl) {
		hudi_snd_i2si_stop(g_i2siHdl);
		hudi_snd_i2si_close(g_i2siHdl);
		g_i2siHdl = NULL;
	}

	hudi_handle hld = NULL;
	if (0 == hudi_snd_open(&hld, AUDSINK_SND_DEVBIT_I2SO))
		hudi_snd_mute_set(hld, 0);
}

static int NotifyCvbsRxPlugin(unsigned long event_type, void *arg, void *user_data)
{
	(void)event_type;
	(void)arg;
	(void)user_data;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d.", __func__, __LINE__);

	Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
	HsvcCvbsRxNotifyTopic notify = { .status = HSVC_CVBSRX_NOTIFY_STATUS_PLUGIN };
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	if (g_cvbsRxArgs.audioPath)
		CvbsRxAudioStart();

	g_cvbsPlugin = 1;
	return 0;
}

static int NotifyCvbsRxPlugout(unsigned long event_type, void *arg, void *user_data)
{
	(void)event_type;
	(void)arg;
	(void)user_data;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d", __func__, __LINE__);

	Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
	HsvcCvbsRxNotifyTopic notify = { .status = HSVC_CVBSRX_NOTIFY_STATUS_PLUGOUT };
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	if (g_cvbsRxArgs.audioPath)
		CvbsRxAudioStop();

	g_cvbsPlugin = 0;

	return 0;
}

static int NotifyCvbsRxTraningDone(unsigned long event_type, void *arg, void *user_data)
{
	(void)event_type;
	(void)arg;
	(void)user_data;
	hsvc_log(HSVC_LL_NOTICE, "%s:%d", __func__, __LINE__);

	g_trainigDone = 1;
	return 0;
}

static void CvbsRxRegisterEvent(void)
{
	if (g_registerEnable)
		return;

	hudi_sysnotify_event_register(TVDEC_NOTIFY_CONNECT, NotifyCvbsRxPlugin, NULL);
	hudi_sysnotify_event_register(TVDEC_NOTIFY_DISCONNECT, NotifyCvbsRxPlugout, NULL);
	hudi_sysnotify_event_register(TVDEC_NOTIFY_TRAINING_FINISH, NotifyCvbsRxTraningDone, NULL);
	g_registerEnable = 1;
}

static void CvbsRxUnregisterEvent(void)
{
	if (!g_registerEnable)
		return;

	hudi_sysnotify_event_unregister(TVDEC_NOTIFY_CONNECT, NotifyCvbsRxPlugin, NULL);
	hudi_sysnotify_event_unregister(TVDEC_NOTIFY_DISCONNECT, NotifyCvbsRxPlugout, NULL);
	hudi_sysnotify_event_unregister(TVDEC_NOTIFY_TRAINING_FINISH, NotifyCvbsRxTraningDone, NULL);
	g_registerEnable = 0;
}

static void CvbsRxSetFlipMode(hudi_handle handle, rotate_type_e rotateType, mirror_type_e mirrorType)
{
	if (handle) {
		hudi_cvbsrx_data_path_set(handle, TVDEC_VIDEO_TO_DE_ROTATE);
		hudi_cvbsrx_rotate_mode_set(handle, rotateType);
		hudi_cvbsrx_mirror_mode_set(handle, mirrorType);
	}
}

static void NotifyDisplayCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (g_cvbsHdl) {
			HsvcDisplayMgrFlipParam *flipParam;
			if (DIS_TYPE_HD == g_cvbsDisSet.disType)
				flipParam = &notify->flipInfo.params[0];
			else
				flipParam = &notify->flipInfo.params[1];

			CvbsRxSetFlipMode(g_cvbsHdl, (rotate_type_e)flipParam->disRotateMode,
				(mirror_type_e)flipParam->horizontalMirror);
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		if (g_cvbsHdl) {
			CvbsRxSetAspect();

			HsvcZoomInfo *zoomInfo = &notify->zoomInfo;
			struct vdec_dis_rect rect;
			rect.src_rect.x = zoomInfo->srcRect.x;
			rect.src_rect.y = zoomInfo->srcRect.y;
			rect.src_rect.w = zoomInfo->srcRect.w;
			rect.src_rect.h = zoomInfo->srcRect.h;
			rect.dst_rect.x = zoomInfo->dstRect.x;
			rect.dst_rect.y = zoomInfo->dstRect.y;
			rect.dst_rect.w = zoomInfo->dstRect.w;
			rect.dst_rect.h = zoomInfo->dstRect.h;

			#if defined(CONFIG_HSVC_BT_AC6966YY)
			if (DIS_LAYER_AUXP == g_cvbsDisSet.disLayer) {
				//Set the fixed output zoom for auxp layer.
				HsvcPropertyDisArea area;
				if (!GetAuxLayerZoomScreen(g_cvbsDisSet.disType, &area)) {
					rect.dst_rect.x = area.x;
					rect.dst_rect.y = area.y;
					rect.dst_rect.w = area.w;
					rect.dst_rect.h = area.h;
				}
			}
			#endif

			hudi_cvbsrx_display_rect_set(g_cvbsHdl, &rect);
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

static void SetAutoMute(bool mute)
{
	hudi_handle hdl = NULL;

	do {
		if (hudi_snd_open(&hdl, AUDSINK_SND_DEVBIT_I2SO))
			break;

		uint8_t volume = 0;
		hudi_snd_volume_get(hdl, &volume);
		if (0 == volume)
			break;

		if (mute){
			//Enable sound auto mute. Then sound would auto
			//set mute if no audio data.
			hudi_snd_auto_mute_set(hdl, 1);
		} else {
			//Disable sound auto mute first if set unmute.
			hudi_snd_auto_mute_set(hdl, 0);
		}
	} while (0);

	if (hdl)
		hudi_snd_close(hdl);
}

static void CvbsRxSetAspect(void)
{
	hudi_handle disHdl = NULL;
	if (hudi_display_open(&disHdl))
		return;

	dis_aspect_mode_t aspect = { 0 };

	aspect.distype = g_cvbsDisSet.disType;
	aspect.layer = g_cvbsDisSet.disLayer;
	#if defined(CONFIG_HSVC_BT_AC6966YY)
	aspect.tv_mode = DIS_TV_AUTO;
	#else
	aspect.tv_mode = DIS_TV_16_9;
	#endif
	aspect.dis_mode = DIS_NORMAL_SCALE;
	hudi_display_aspect_set(disHdl, &aspect);
	hudi_display_close(disHdl);
}

static void CvbsRxSetMultiDis(HsvcCvbsRxInitArgs *args)
{
	struct tvdec_display_info disInfo = { 0 };

	disInfo.dis_type = g_cvbsDisSet.disType;
	disInfo.dis_layer = g_cvbsDisSet.disLayer;

	hudi_cvbsrx_display_info_set(g_cvbsHdl, &disInfo);

	hudi_cvbsrx_pbp_mode_set(g_cvbsHdl, g_cvbsDisSet.pbpMode);

	if (VIDEO_PBP_MULTI_SCREEN_ON == g_cvbsDisSet.pbpMode)
		hudi_cvbsrx_multi_screen_set(g_cvbsHdl, g_cvbsDisSet.screenMode);
}

static int CvbsBtSetChannel(HsvcBtAudioChannel ch)
{
	Identity btId = INVALID_IDENTITY;
	btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	if (INVALID_INDEX == btId.serviceId)
		return -1;

	Request request = {
		.msgId = HSVC_BT_MSG_SET_AUDIO_INPUT_CH,
		.data = (void*)ch,
	};
	SAMGR_SendRequest((const Identity*)&btId, &request, NULL);
	return 0;
}

static HsvcBtAudioChannel g_btChannel = HSVC_BT_AUDIO_CH_LINEIN;
static void GetBtCallback(const Request *request, const Response *response)
{
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_BT_MSG_GET_AUDIO_INPUT_CH: {
		g_btChannel = (HsvcBtAudioChannel)response->data;
		break;
	}
	default:
		break;
	}
}

static int CvbsBtGetChannel(void)
{
	Identity btId = INVALID_IDENTITY;
	btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	if (INVALID_INDEX == btId.serviceId)
		return -1;

	Request request = {
		.msgId = HSVC_BT_MSG_GET_AUDIO_INPUT_CH,
	};
	SAMGR_SendRequestSync((const Identity*)&btId, &request, GetBtCallback);
	return (int)g_btChannel;
}

static void CvbsInitTrainingValue(hudi_handle *cvbsHld)
{
	if (!cvbsHld)
		return;

	hudi_handle flashHdl = NULL;
	if (!hudi_flash_open(&flashHdl, HUDI_FLASH_TYPE_NOR)) {
		uint8_t flashData[16] = { 0, };

		int rc = hudi_flash_otp_read(flashHdl, HUDI_FLASH_OTP_REG3, 0,
					flashData, sizeof(flashData));
		hudi_flash_close(flashHdl);
		if (rc)
			return;

		//check if the traning flag is valid, 0xdeadbeef flag
		if ( 0xde == flashData[1] && 0xad == flashData[2] &&
			0xbe == flashData[3] && 0xef == flashData[4]) {
			if (flashData[0] > 10 && flashData[0] < 0xf0)
				hudi_cvbsrx_training_dc_offset_set(cvbsHld, flashData[0]);
			else
				hudi_cvbsrx_training_dc_offset_set(cvbsHld, 0x80);
		}
	}
}

static int CvbsRxStart(Request *msg)
{
	bool reverse_switch = msg->data && msg->len == sizeof(HsvcReverseDisInitArgs);
	if (g_cvbsHdl || hudi_cvbsrx_open(&g_cvbsHdl))
		return -ENODEV;

	HsvcReverseDisInitArgs *reverse_args = reverse_switch ?
		(HsvcReverseDisInitArgs *)msg->data : NULL;
	HsvcCvbsRxInitArgs *args = reverse_switch ? NULL :
		(HsvcCvbsRxInitArgs *)msg->data;

	GetMultiDisSetting(MULTI_DIS_CVBS_RX, &g_cvbsDisSet);

	g_cvbsPlugin = 0;

	CvbsRxSetAspect();

	if (args)
		memcpy(&g_cvbsRxArgs, args, sizeof(HsvcCvbsRxInitArgs));

	SubDisplayNotifyTopic(true);

	CvbsRxRegisterEvent();

	CvbsBtSetChannel(HSVC_BT_AUDIO_CH_LINEIN);

	//set flip mode
	if (reverse_args) {
		pnd_rotate = (rotate_type_e)reverse_args->rotate;
		pnd_mirror = (mirror_type_e)reverse_args->mirror;
	}
	SetDisFlipParam();

	SetDisZoomParam();

	SetAutoMute(false);

	CvbsInitTrainingValue(g_cvbsHdl);

	CvbsRxSetMultiDis(args);

	GetCvbsGain();

	hudi_cvbsrx_brightness_set(g_cvbsHdl, g_cvbsGain);

	int start_ret = hudi_cvbsrx_start(g_cvbsHdl, TV_TYPE);
	if (reverse_switch && start_ret < 0) {
		hudi_cvbsrx_close(g_cvbsHdl);
		CvbsRxUnregisterEvent();
		g_cvbsHdl = NULL;
		SubDisplayNotifyTopic(false);
		return start_ret;
	}

	g_tvDecStart = true;
	if (reverse_switch)
		g_tvDecIsResume = true;
	return 0;
}


static int PND_Revrese_CvbsRxStart(Request *msg)
{
    Identity PropertyId = INVALID_IDENTITY;
    Request request ;
	if (g_cvbsHdl || hudi_cvbsrx_open(&g_cvbsHdl))
		return -ENODEV;

	HsvcReverseDisInitArgs *args = (HsvcReverseDisInitArgs *)msg->data;
	if (args)
		g_lastPndArgs = *args;
	//printf("\n args->rotate = %d  args->mirror = %d args->dis_layer = %d\n",args->rotate,args->mirror,args->dis_layer);
	int resLen = sizeof(HsvcMultiDisSrc);
	PropertyId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	if (INVALID_INDEX == PropertyId.serviceId) {
		printf("get HSVC_PROPERTY_SERVICE err\n");
		return -1;
	}

	HsvcMultiDisSrc *Flip = malloc(sizeof(HsvcMultiDisSrc));

    request.msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_MULTI_SCREEN;
    Flip->multiSrc = MULTI_DIS_CVBS_RX;
    Flip->disType = HSVC_DIS_TYPE_HD;
	if((HsvcDisLayer)args->dis_layer == HSVC_DIS_LAYER_AUXP){
     Flip->disLayer = HSVC_DIS_LAYER_AUXP;
    }else if((HsvcDisLayer)args->dis_layer == HSVC_DIS_LAYER_MAIN){
	 Flip->disLayer = HSVC_DIS_LAYER_MAIN;
	}
    request.data = Flip;
    request.len = resLen;
    SAMGR_SendRequest((const Identity*)&PropertyId, &request, NULL);

	GetMultiDisSetting(MULTI_DIS_CVBS_RX, &g_cvbsDisSet);
	g_cvbsPlugin = 0;

	CvbsRxSetAspect();

	// if (args)
	// 	memcpy(&g_cvbsRxArgs, args, sizeof(HsvcCvbsRxInitArgs));
	// SubDisplayNotifyTopic(true);
	CvbsRxRegisterEvent();
	CvbsBtSetChannel(HSVC_BT_AUDIO_CH_LINEIN);
	//set flip mode	
	pnd_rotate = (rotate_type_e)args->rotate;
	pnd_mirror = (mirror_type_e)args->mirror;
	SetDisFlipParam();

	SetDisZoomParam();

	SetAutoMute(false);

	CvbsInitTrainingValue(g_cvbsHdl);

	CvbsRxSetMultiDis(args);

	GetCvbsGain();

	hudi_cvbsrx_brightness_set(g_cvbsHdl, g_cvbsGain);

	hudi_cvbsrx_stop_mode_set(g_cvbsHdl, 1);
	if (args->ispause) {
		hudi_cvbsrx_tv_dec_pause(g_cvbsHdl);
	}
	hudi_cvbsrx_start(g_cvbsHdl, TV_TYPE);

	g_tvDecStart = true;

	return g_tvDecStart;
}


static void GetAudioCallback(const Request *request, const Response *response)
{
	(void)response;
	uint16_t msgId = request->msgId;

	switch (msgId) {
	case HSVC_AUDIOMGR_MSG_GET_OUTPUT_VOLUME: {
		g_cvbsRxVol = (int)response->data;
		break;
	}
	default:
		break;
	}
}

//While exit CVBS rx, BT should set audio channel to SPDIF, 
//It may set the BT volume again, other wise there may be no sound!!!
static void CvbsBtSetVolume(void)
{
	Identity btId = INVALID_IDENTITY;
	btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	if (INVALID_INDEX == btId.serviceId)
		return;

	Identity audId = INVALID_IDENTITY;
	audId = SAMGR_GetIdentity(HSVC_AUDIOMGR_SERVICE, NULL);
	if (INVALID_INDEX == audId.serviceId)
		return;

	Request request = {
		0,
	};
	request.msgId = HSVC_AUDIOMGR_MSG_GET_OUTPUT_VOLUME;
	SAMGR_SendRequestSync((const Identity*)&audId, &request, GetAudioCallback);

	if (g_cvbsRxVol >= 0) {
		request.msgId = HSVC_BT_MSG_SET_VOLUME;
		request.data = (void*)g_cvbsRxVol;
		SAMGR_SendRequest((const Identity*)&btId, &request, NULL);
	}
}

static int CvbsRxStop(bool keep_bt_channel)
{
	if (!g_cvbsHdl)
		return -1;

	g_cvbsPlugin = 0;

	if (g_cvbsRxArgs.audioPath)
		CvbsRxAudioStop();

	if (!keep_bt_channel && !CvbsBtSetChannel(HSVC_BT_AUDIO_CH_SPDIF)) {
		//Wait for BT switch audio channel SPDIF OK, other wise can not
		//set bluetooth volume(Because BT also in audio channel line in)!
		int channel = 0;
		int count = 0;
		while (count++ < 10) {
			channel = CvbsBtGetChannel();
			if (1 == channel || -1 == channel)
				break;
			usleep(50*1000);
		}
		if (count >= 10)
			printf("%s(), Get BT audio channel timeout!\n", __func__);

		CvbsBtSetVolume();
	}

	SubDisplayNotifyTopic(false);

	SetAutoMute(true);

	hudi_cvbsrx_stop(g_cvbsHdl);
	hudi_cvbsrx_close(g_cvbsHdl);

	CvbsRxUnregisterEvent();
	g_cvbsHdl = NULL;
	g_tvDecStart = false;
	g_tvDecIsResume = false;
	return 0;
}

static int CvbsRxStop_PND(void)
{
	if (!g_cvbsHdl)
		return -1;

	g_cvbsPlugin = 0;

	hudi_cvbsrx_stop(g_cvbsHdl);
	hudi_cvbsrx_close(g_cvbsHdl);

	CvbsRxUnregisterEvent();
	g_cvbsHdl = NULL;
	g_tvDecStart = false;

	return g_tvDecStart;
}

static void CvbsRxTrainigCheck(int timeoutMs)
{
	int timeoutUnit = 100;
	int timeoutCount = timeoutMs/timeoutUnit;

	while (!g_trainigDone && timeoutCount > 0) {
		usleep(timeoutUnit*1000);
		timeoutCount--;
	}

	if (g_trainigDone) {
		struct tvdec_training_result res = { 0, };
		hudi_cvbsrx_training_result_get(g_cvbsHdl, &res);

		Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
		HsvcCvbsRxNotifyTopic notify = { .status = HSVC_CVBSRX_NOTIFY_STATUS_TRAINING_OK,
									.value = (unsigned int)res.dc_offset_val};
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		hsvc_log(HUDI_LL_NOTICE, "%s(), training OK:%d", __func__, res.dc_offset_val);
		if (res.dc_offset_val > 10 && res.dc_offset_val < 0xf0) {
			hudi_handle flashHdl = NULL;
			if (!hudi_flash_open(&flashHdl, HUDI_FLASH_TYPE_NOR)) {

				uint8_t flashData[256] = { 0, };
				hudi_flash_otp_read(flashHdl, HUDI_FLASH_OTP_REG3, 0,
					flashData, sizeof(flashData));

				bool writeFlash = 1;
				if (0xde == flashData[1] && 0xad == flashData[2] &&
					0xbe == flashData[3] && 0xef == flashData[4]) {
					if (flashData[0] != (uint8_t)res.dc_offset_val)
						writeFlash = 0;
				}

				if (writeFlash) {
					flashData[0] = (uint8_t)res.dc_offset_val;
					//write training OK flag: 0xdeadbeef
					flashData[1] = 0xde;
					flashData[2] = 0xad;
					flashData[3] = 0xbe;
					flashData[4] = 0xef;
					hudi_flash_otp_write(flashHdl, HUDI_FLASH_OTP_REG3, 0,
						flashData, sizeof(flashData));
				}

				hudi_flash_close(flashHdl);
			}
		}
	} else {
		hsvc_log(HUDI_LL_ERROR, "%s(), training timeout!", __func__);
		Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
		HsvcCvbsRxNotifyTopic notify = { .status = HSVC_CVBSRX_NOTIFY_STATUS_TRAINING_FAIL };
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}

}

static int CvbsRxTrainig(void)
{
	if (g_cvbsHdl || hudi_cvbsrx_open(&g_cvbsHdl))
		return -ENODEV;

	g_trainigDone = 0;

	CvbsRxRegisterEvent();

	//use original color bar image(no rotation)
	hudi_cvbsrx_data_path_set(g_cvbsHdl, TVDEC_VIDEO_TO_DE);

	hudi_cvbsrx_start(g_cvbsHdl, TV_TYPE);
	hudi_cvbsrx_brightness_set(g_cvbsHdl, 50);

	SubDisplayNotifyTopic(true);

	Request request = { .msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_CVBS_GAIN, .data = 50};
	SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);
	hudi_cvbsrx_training_dc_offset_set(g_cvbsHdl, 0x80);

	hsvc_log(HUDI_LL_NOTICE, "%s(), training start!", __func__);
	hudi_cvbsrx_training_start(g_cvbsHdl, TV_TYPE);

	CvbsRxTrainigCheck(10000);

	hudi_cvbsrx_stop(g_cvbsHdl);
	hudi_cvbsrx_close(g_cvbsHdl);

	CvbsRxUnregisterEvent();

	SubDisplayNotifyTopic(false);
	g_tvDecStart = false;

	g_cvbsHdl = NULL;

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CVBSRX_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	g_displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	g_propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);

	Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
	SAMGR_AddTopic(&topic);

	return TRUE;
}

static void OnSessionCloseCvbsRx(int32_t sessionId, void *cookie)
{
	CvbsRxStop(false);
}

static int CvbsRxOpenSession(int32_t sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	Binder binder = {
		.OnSessionClosed = OnSessionCloseCvbsRx,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CVBSRX");

	return 0;
}

static int PND_Revrese_CvbsRx_Resume(Request *msg)
{
	struct tvdec_training_result res = {
		0,
	};
	int retry;
	if (!g_cvbsHdl)
		return -1;
	hudi_cvbsrx_tv_dec_resume(g_cvbsHdl);
	g_tvDecIsResume = true;
	HsvcReverseDisInitArgs *args = (HsvcReverseDisInitArgs *)msg->data;
	if (args) {
		g_lastPndArgs.rotate = args->rotate;
		g_lastPndArgs.mirror = args->mirror;
		pnd_rotate = (rotate_type_e)args->rotate;
		pnd_mirror = (mirror_type_e)args->mirror;
	}

	GetMultiDisSetting(MULTI_DIS_CVBS_RX, &g_cvbsDisSet);
	CvbsRxSetAspect();
	SetDisFlipParam();
	SetDisZoomParam();

	for (retry = 0; retry < 6; ++retry) {
		memset(&res, 0, sizeof(res));
		if (hudi_cvbsrx_training_result_get(g_cvbsHdl, &res) == 0 &&
		    res.status == TVDEC_TRAINING_STATUS_SUCCESS)
			return g_tvDecIsResume;
		usleep(100000);
	}

	CvbsRxStop_PND();
	{
		Request req = { 0 };
		req.msgId = HSVC_CVBSRX_MSG_START_PND;
		req.data = &g_lastPndArgs;
		PND_Revrese_CvbsRxStart(&req);
	}
	return g_tvDecIsResume;
}

static int PND_Revrese_CvbsRx_Pause(void)
{
	if (!g_cvbsHdl)
		return -1;
	hudi_cvbsrx_tv_dec_pause(g_cvbsHdl);
	g_tvDecIsResume = false;
	return g_tvDecIsResume;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	int32_t sessionId = (int32_t)msg->msgValue;

	switch (msg->msgId) {
	case HSVC_CVBSRX_MSG_OPEN_SESSION: {
		int ret = CvbsRxOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_START: {
		int ret = CvbsRxStart(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CVBSRX_MSG_START_PND: {
		int ret = PND_Revrese_CvbsRxStart(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CVBSRX_MSG_STOP: {
		int ret = CvbsRxStop(msg->data != NULL);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CVBSRX_MSG_STOP_PND: {
		int ret = CvbsRxStop_PND();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_GET_PLUGIN: {
		Response response = { .data = (void *)g_cvbsPlugin, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_GET_TV_DEC_STATUS: {
		Response response = { .data = (void *)g_tvDecStart, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_SET_TRAINING_DC: {
		unsigned char val = (unsigned char)msg->data;
		hudi_handle flashHdl = NULL;
		int rc = -1;

		if (!hudi_flash_open(&flashHdl, HUDI_FLASH_TYPE_NOR)) {

			uint8_t flashData[256] = { 0, };
			hudi_flash_otp_read(flashHdl, HUDI_FLASH_OTP_REG3, 0,
				flashData, sizeof(flashData));
			flashData[0] = (uint8_t)val;
			//write training OK flag: 0xdeadbeef
			flashData[1] = 0xde;
			flashData[2] = 0xad;
			flashData[3] = 0xbe;
			flashData[4] = 0xef;

			hudi_flash_otp_write(flashHdl, HUDI_FLASH_OTP_REG3, 0,
				flashData, sizeof(flashData));
			hudi_flash_close(flashHdl);
			rc = 0;
		}

		printf("%s(), line:%d. Set CVBS training DC[%d] %s!\n", __func__, __LINE__,
			(int)val, rc ? "Fail" : "OK");

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_GET_TRAINING_DC: {
		hudi_handle flashHdl = NULL;
		int getOk = 0;

		uint8_t traninigDC = 0x80;

		if (!hudi_flash_open(&flashHdl, HUDI_FLASH_TYPE_NOR)) {
			uint8_t flashData[16] = {
				0,
			};

			int rc = hudi_flash_otp_read(flashHdl, HUDI_FLASH_OTP_REG3, 0, flashData, sizeof(flashData));
			hudi_flash_close(flashHdl);
			if (!rc) {
				//check if the traning flag is valid, 0xdeadbeef flag
				if (0xde == flashData[1] && 0xad == flashData[2] && 0xbe == flashData[3] &&
				    0xef == flashData[4]) {
					if (flashData[0] > 10 && flashData[0] < 0xf0) {
						traninigDC = flashData[0];
						getOk = 1;
					}
				}
			}
		}

		printf("%s(), line:%d. Get CVBS training DC[%d] %s!\n", __func__, __LINE__, (int)traninigDC,
		       getOk ? "OK" : "Fail");

		Response response = { .data = (void *)traninigDC, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CVBSRX_MSG_RESUME: {
		int ret = PND_Revrese_CvbsRx_Resume(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_PAUSE: {
		int ret = PND_Revrese_CvbsRx_Pause();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CVBSRX_MSG_GET_TV_DEC_IS_RESUME_STATUS: {
		Response response = { .data = (void *)g_tvDecIsResume, .len = 0 };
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
	return config;
}

static Service g_cvbsRxService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_cvbsRxService);
	hsvc_log(HSVC_LL_INFO, "Register CvbsRx Service");
}

SYSEX_SERVICE_INIT(Init);
