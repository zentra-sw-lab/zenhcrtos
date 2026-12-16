#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ffplayer_manager.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/snd.h>
#include <sys/ioctl.h>
#include <hcuapi/vidsink.h>
#include <stdbool.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <ctype.h>
#include <sys/epoll.h>
#include <sys/msg.h>
#include <hcuapi/kumsgq.h>
#include <hcuapi/common.h>
#else
#include <nuttx/wqueue.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <linux/ctype.h>
#endif
#include "avcodecid2str.c"
#include "config.h"
#include <hsvc_av.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>

#include <log_inner.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CONVSTR_MAXSIZE 1024
#define ROTATE_TYPE_NUM (ROTATE_TYPE_270 + 1)

#ifndef HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
#define HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE 0
#endif

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
#include "photo/hsvc_av_photo_player.h"
/* 1: random pick all effects, 0: sequential pick all effects */
int g_avPhotoEffectRandomMode = 1;
/* 0: follow random/sequential mode, else: force HsvcPhotoEffectType enum value */
int g_avPhotoEffectForcedIndex = 0;
#endif

static pthread_mutex_t g_avMtx = PTHREAD_MUTEX_INITIALIZER;
static HLIST_HEAD(g_avList);
static int g_msgId;
static pthread_t g_msgThread;
static bool g_msgThreadRunning;
static bool g_stopI2soSpectrum = 0;
static bool g_hasBackup = false;
static pthread_t g_i2soSpectrumThreadId = 0;
static const HsvcAvSetPlayerArgsReq g_defaultPlayerArgs = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
static int g_avSndDevs = AUDDEV_I2SO;

extern int *snd_spectrum_run(int *data, int ch, int bitdepth, int rate, int size, int *collumn_num);
extern void snd_spectrum_stop(void);

typedef struct {
	struct hlist_head list;
	unsigned int hash;
} AVTranscodeFail;

typedef struct {
	struct hlist_head list;
	HsvcAvTranscodeReq req;
	unsigned int hash;
	unsigned int order;
} AVTranscodePend;

typedef struct {
	struct hlist_head list;
	unsigned int hash;
	unsigned int order;
	int width;
	int height;
	int size;
	int exifRotate;
	int exifMirror;
	uint8_t *data;
	uint32_t opaque;
} AVTranscodeReady;

typedef struct {
	struct hlist_head list;
	int32_t sessionId;
	void *player;
	int multiMode;

	/* player args*/
	HCPlayerInitArgs initArgs;
	HsvcPropertyMultiDisSrc multiSrc;

	int closeVp;
	int fillBlack;
	int backstagePlay;
	HsvcAvStopDisplayPolicy displayPolicy;

	bool isAPE;
	bool isDSD;
	HsvcPhotoEffectType effectType;
	HsvcPhotoEffectType realEffectType; /* pass to the player */
	rotate_type_e displayRotateType;
	rotate_type_e initRotateOffset;
	rotate_type_e rotateType;

	/* transcode variables */
	struct hlist_head transcodePendList;
	struct hlist_head transcodeFailList;
	struct hlist_head transcodeReadyList;
	AVTranscodePend *transcodeNext;
	AVTranscodePend *transcodeProcessing;
	pthread_mutex_t transcodeListMtx;
	pthread_cond_t transcodeCond;
	pthread_mutex_t transcodeMtx;
	pthread_t transcodeThread;
	bool transcodeThreadRunning;
	bool transcodeThreadStop;
	bool eosPublished;
	unsigned int transcodeQueueSize;
	unsigned int latestOrder;

	bool firstFrameHasPublished;
	HsvcAvType mediaType;
	int isPlaying;
	char *subttBuf;

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	HsvcAvPhotoPlayer photoPlayer;
	pthread_t photoThread;
	bool photoPlayerInitialized;
	bool photoPipelineActive;
	volatile bool photoThreadRunning;
	volatile bool photoThreadStop;
	bool photoSwipeInteractive;
	int photoSourceWidth;
	int photoSourceHeight;
#endif

	struct stat stat_buf;
} AVSession;

typedef struct {
	bool valid;
	dis_type_e disType;
	dis_layer_e disLayer;
	int32_t ownerSessionId;
} AVBackupState;

static AVBackupState g_backupState = {
	.valid = false,
	.disType = DIS_TYPE_HD,
	.disLayer = DIS_LAYER_MAIN,
	.ownerSessionId = INVALID_SESSION_ID,
};

static int AVStop(int32_t sessionId, const HsvcAvStopReq *args);
static AVSession *GetAVSession(int32_t sessionId);
static AVSession *GetAVSessionLocked(int32_t sessionId);
static int Transcode(AVSession *avSession, HCPlayerTranscodeArgs *args, HsvcAvTranscodeReq *req);
static int GetScreenInfo(dis_screen_info_t *dis_area, AVSession *avSession);

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
static bool AVUsePhotoEffectPipeline(const AVSession *avSession);
static int AVPhotoPipelineCreate(AVSession *avSession, const char *uri);
static int AVPhotoPipelinePlay(AVSession *avSession);
static int AVPhotoPipelineStop(AVSession *avSession, HsvcAvStopDisplayPolicy policy);
static int AVPhotoPipelineDecodeBgra(void *opaque, const char *uri, int width, int height,
	HsvcPhotoDisplayMode displayMode, HsvcAvPhotoDecodedImage *out);
static void AVPhotoPipelineJoinThread(AVSession *avSession);
static void AVPhotoPipelineFirstFrame(void *opaque);
static void AVPhotoPipelinePaused(void *opaque);
static bool AVPhotoPipelineShouldStop(void *opaque);
static void AVPhotoPipelineSetOrient(AVSession *avSession);
static void AVPhotoPipelineSetZoomRect(AVSession *avSession, const av_area_t *baseSrc,
	const av_area_t *src, const av_area_t *dst);
static void AVPhotoPipelineApplyZoom(AVSession *avSession, const HsvcZoomInfo *zoomInfo);
static int AVPostPlayerMsg(HCPlayerMsgType type, int32_t sessionId, int val);
#endif

static int MediaPicBackup(AVSession *avSession);
static int MediaPicBackupFreeCurrent(void);
static bool MediaPicBackupOwnedBy(int32_t sessionId);
static int PicEffectEnable(bool enable);
static int DisShowOnOff(bool on_off, AVSession *avSession);
static HsvcAvStopDisplayPolicy ResolveStopDisplayPolicy(const AVSession *avSession, const HsvcAvStopReq *args);
static void ResolveStop2Args(HsvcAvStopDisplayPolicy policy, int *closeVp, int *fillBlack);
static void StopPresentation(AVSession *avSession, HsvcAvStopDisplayPolicy policy);

static img_dis_mode_e UnMapImageDisMode(HsvcPhotoDisplayMode e);
static inline rotate_type_e CalculateRotateTypeDiff(rotate_type_e init, rotate_type_e cur);
static inline HsvcAvRotateType MapRotateType(rotate_type_e rot);
static inline HsvcAvSyncType MapAvSyncType(HCPlayerSyncType sync);
static inline HCPlayerSyncType UnMapAvSyncType(HsvcAvSyncType sync);

static inline mirror_type_e AVMirrorFromFlipParam(const HsvcDisplayMgrFlipParam *param)
{
	if (param == NULL)
		return (mirror_type_e)0;
	return (mirror_type_e)((param->horizontalMirror ? 1 : 0) |
		(param->verticalMirror ? 2 : 0));
}

static void getFlipParamCallback(const Request *request, const Response *response)
{
	HsvcDisplayMgrFlipParam *param = (HsvcDisplayMgrFlipParam *)response->data;
	AVSession *avSession = (AVSession *)request->opaque;
	avSession->displayRotateType = (rotate_type_e)param->disRotateMode;
	avSession->initArgs.mirror_type = AVMirrorFromFlipParam(param);
}

static void getAudioOutputDeviceCallback(const Request *request, const Response *response)
{
	int *audioOutputDevice = (int *)request->opaque;
	*audioOutputDevice = (int)response->data;
}

static void getAudioDigitalOutputFormatCallback(const Request *request, const Response *response)
{
	int *audioDigitalOutputFormat = (int *)request->opaque;
	*audioDigitalOutputFormat = (int)response->data;
}

#ifdef __linux__
static void GetAVSndDevsParam(int *devs)
{
	char string[32] = {0};
	int snd_devs = 0;
	int fd = -1;

	fd = open("/proc/device-tree/hcrtos/spdif-out/status", O_RDONLY);
	if (fd >= 0) {
		read(fd, string, sizeof(string));
		close(fd);
	}
	if (!strcmp(string, "okay")) {
		snd_devs |= AUDDEV_SPO;
	}

	fd = open("/proc/device-tree/hcrtos/i2so/status", O_RDONLY);
	if (fd >= 0) {
		read(fd, string, sizeof(string));
		close(fd);
	}
	if (!strcmp(string, "okay")) {
		snd_devs |= AUDDEV_I2SO;
	}

	if (0 == snd_devs)
		snd_devs = AUDDEV_I2SO;

	*devs = snd_devs;
}
#else
#include <kernel/lib/fdt_api.h>

static void GetAVSndDevsParam(int *devs)
{
	int np;
	const char *st;
	int snd_devs = 0;

	np = fdt_node_probe_by_path("/hcrtos/spdif-out");
	if (np >= 0) {
		fdt_get_property_string_index(np, "status", 0, &st);
		if (!strcmp(st, "okay"))
			snd_devs |= AUDDEV_SPO;
	}

	np = fdt_node_probe_by_path("/hcrtos/i2so");
	if ( np>= 0) {
		fdt_get_property_string_index(np, "status", 0, &st);
		if (!strcmp(st, "okay"))
			snd_devs |= AUDDEV_I2SO;
	}

	if (0 == snd_devs)
		snd_devs = AUDDEV_I2SO;

	*devs = snd_devs;
}

#endif

static inline void HsvcPropertyDisArea_to_av_area(const HsvcPropertyDisArea *hsvcArea, av_area_t *avArea)
{
	avArea->x = hsvcArea->x;
	avArea->y = hsvcArea->y;
	avArea->w = hsvcArea->w;
	avArea->h = hsvcArea->h;
}

static inline void av_area_to_HsvcPropertyDisArea(const av_area_t *avArea, HsvcPropertyDisArea *hsvcArea)
{
	hsvcArea->x = avArea->x;
	hsvcArea->y = avArea->y;
	hsvcArea->w = avArea->w;
	hsvcArea->h = avArea->h;
}

static inline HsvcDisType MapAvDisType(dis_type_e disType)
{
	const int disTypeMap[] = {
		[DIS_TYPE_HD] = HSVC_DIS_TYPE_HD,
		[DIS_TYPE_UHD] = HSVC_DIS_TYPE_UHD,
		[DIS_TYPE_SD] = HSVC_DIS_TYPE_SD,
	};
	return disType <= DIS_TYPE_SD ? disTypeMap[disType] : HSVC_DIS_TYPE_HD;
}

static inline dis_type_e UnMapAvDisType(HsvcDisType disType)
{
	const int disTypeUnMap[] = {
		[HSVC_DIS_TYPE_HD] = DIS_TYPE_HD,
		[HSVC_DIS_TYPE_UHD] = DIS_TYPE_UHD,
		[HSVC_DIS_TYPE_SD] = DIS_TYPE_SD,
	};
	return disType <= HSVC_DIS_TYPE_SD ? disTypeUnMap[disType] : DIS_TYPE_HD;
}

static inline HsvcDisLayer MapAvDisLayer(dis_layer_e disLayer)
{
	switch (disLayer) {
	case DIS_LAYER_MAIN:
		return HSVC_DIS_LAYER_MAIN;
	case DIS_LAYER_AUXP:
		return HSVC_DIS_LAYER_AUXP;
	case DIS_LAYER_GMAS:
		return HSVC_DIS_LAYER_GMAS;
	case DIS_LAYER_GMAF:
		return HSVC_DIS_LAYER_GMAF;
	default:
		return HSVC_DIS_LAYER_MAIN;
	}
}

static inline dis_layer_e UnMapAvDisLayer(HsvcDisLayer disLayer)
{
	const int disLayerUnMap[] = {
		[HSVC_DIS_LAYER_MAIN] = DIS_LAYER_MAIN,
		[HSVC_DIS_LAYER_AUXP] = DIS_LAYER_AUXP,
		[HSVC_DIS_LAYER_GMAS] = DIS_LAYER_GMAS,
		[HSVC_DIS_LAYER_GMAF] = DIS_LAYER_GMAF,
	};
	return disLayer <= HSVC_DIS_LAYER_GMAF ? disLayerUnMap[disLayer] : DIS_LAYER_MAIN;
}

static inline HsvcPbpMode MapAvPbpMode(video_pbp_mode_e pbpMode)
{
	const int pbpModeMap[] = {
		[VIDEO_PBP_OFF] = HSVC_PBP_OFF,
		[VIDEO_PBP_2P_ON] = HSVC_PBP_2P_ON,
		[VIDEO_PBP_MULTI_SCREEN_ON] = HSVC_PBP_MULTI_SCREEN_ON,
	};
	return pbpMode <= VIDEO_PBP_MULTI_SCREEN_ON ? pbpModeMap[pbpMode] : HSVC_PBP_OFF;
}

static inline video_pbp_mode_e UnMapAvPbpMode(HsvcPbpMode pbpMode)
{
	const int pbpModeUnMap[] = {
		[HSVC_PBP_OFF] = VIDEO_PBP_OFF,
		[HSVC_PBP_2P_ON] = VIDEO_PBP_2P_ON,
		[HSVC_PBP_MULTI_SCREEN_ON] = VIDEO_PBP_MULTI_SCREEN_ON,
	};
	return pbpMode <= HSVC_PBP_MULTI_SCREEN_ON ? pbpModeUnMap[pbpMode] : VIDEO_PBP_OFF;
}

static inline rotate_type_e UnMapRotateType(HsvcAvRotateType rot)
{
	const int rotateUnMap[] = {
		[HSVC_AV_ROTATE_TYPE_0] = ROTATE_TYPE_0,
		[HSVC_AV_ROTATE_TYPE_90] = ROTATE_TYPE_90,
		[HSVC_AV_ROTATE_TYPE_180] = ROTATE_TYPE_180,
		[HSVC_AV_ROTATE_TYPE_270] = ROTATE_TYPE_270,
	};
	return rot <= HSVC_AV_ROTATE_TYPE_270 ? rotateUnMap[rot] : ROTATE_TYPE_0;
}

static inline rotate_type_e ComposeRotateType(rotate_type_e base, rotate_type_e offset)
{
	return (rotate_type_e)((base + offset) % ROTATE_TYPE_NUM);
}

static inline void SetPlayerArgs(HCPlayerInitArgs *init_args, const HsvcAvSetPlayerArgsReq *req)
{
	init_args->play_attached_file = req->playAttachedFile;
	init_args->img_dis_hold_time = req->imgDisHoldTime;
	init_args->gif_dis_interval = req->gifDisInterval;
	init_args->buffering_enable = req->bufferingEnable;
	init_args->buffering_start = req->bufferingStart;
	init_args->buffering_end = req->bufferingEnd;
	init_args->preview_enable = req->previewEnable;
	init_args->disable_audio = req->disableAudio;
	init_args->disable_video = req->disableVideo;
	init_args->mix_priority = req->mixPriority;
	init_args->mix_maximum_weight = req->mixMaximumWeight;
	init_args->is_cycleplay = req->isCycleplay;
	init_args->sync_type = UnMapAvSyncType(req->syncType);
	init_args->pbp_mode = UnMapAvPbpMode(req->pbpMode);
	init_args->dis_type = UnMapAvDisType(req->disType);
	init_args->dis_layer = UnMapAvDisLayer(req->disLayer);
	HsvcPropertyDisArea_to_av_area(&req->srcArea, &init_args->src_area);
	HsvcPropertyDisArea_to_av_area(&req->dstArea, &init_args->dst_area);
}

static void InitPlayerArgs(HCPlayerInitArgs *init_args)
{
	/*
	//Move to SetAVSessionArgs: Get flip param according to the dis tpye(HD or UHD)
	Request request = { 0 };
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
	request.data = init_args;
	request.data = 0;
	request.opaque = (uint32_t)init_args;
	Identity displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	SAMGR_SendRequestSync((const Identity *)&displayId, &request, getFlipParamCallback);
	*/

	SetPlayerArgs(init_args, &g_defaultPlayerArgs);
	GetAVSndDevsParam(&g_avSndDevs);

	init_args->uri = NULL;
	init_args->msg_id = 0;
	init_args->user_data = NULL;
	init_args->slave_mode = 0;
	init_args->snd_devs = g_avSndDevs;
	init_args->sync_type = 2;
	init_args->start_time = 0;
	init_args->callback = NULL;
	init_args->disable_audio = 0;
	init_args->disable_video = 0;
	init_args->b_aux_layer = 0;
	init_args->enable_audio_rate_play = 1;
	init_args->switch_audio_smooth = 0;
	init_args->audio_flush_thres = 0;
	init_args->bypass = 0;
	init_args->img_alpha_mode = ALPHA_BLEND_UNIFORM;
	init_args->decryption_key = NULL;
	init_args->img_effect = (image_effect_t){0};
	init_args->img_dis_mode = UnMapImageDisMode(HSVC_PHOTO_DIS_MODE_AUTO);
	init_args->rotate_enable = 1;
	init_args->transcode_config = (struct hcplayer_transcode_config){0};
	init_args->multi_grid.mode = 0;
	init_args->dis_type = DIS_TYPE_HD;
	init_args->dis_layer = DIS_LAYER_MAIN;

	int count = (int)(sizeof(init_args->multi_grid.block) / sizeof(init_args->multi_grid.block[0]));
	for (int i = 0; i < count; i++) {
		init_args->multi_grid.block[i] = (image_effect_t){0};
	}

}

static void SetMultiDisArgs(HsvcPropertyMultiDisSrc multiSrc, HCPlayerInitArgs *init_args)
{
	hsvc_log(HSVC_LL_NOTICE, "%s()", __func__);

	HsvcMultiDisSetting disSetting = { 0, };

	GetMultiDisSetting(multiSrc, &disSetting);

	init_args->pbp_mode = disSetting.pbpMode;
	if (VIDEO_PBP_MULTI_SCREEN_ON == disSetting.pbpMode)
		init_args->multi_screen_cfg = true;
	else
		init_args->multi_screen_cfg = false;
	init_args->multi_screen =  disSetting.screenMode;
	init_args->dis_type = disSetting.disType;
	init_args->dis_layer = disSetting.disLayer;
}

static void SetAVSessionArgs(AVSession *avSession, const HsvcAvSetPlayerArgsReq *req)
{
	rotate_type_e prevInitRotate = avSession->initArgs.rotate_type;
	avSession->closeVp = req->closeVp;
	avSession->fillBlack = req->fillBlack;
	avSession->backstagePlay = req->backstagePlay;
	avSession->displayPolicy = req->displayPolicy;

	SetPlayerArgs(&avSession->initArgs, req);

	/* Legacy: if multiSrc is set, it will override the above settings */
	if (req->multiSrc != MULTI_DIS_NONE) {
		SetMultiDisArgs(req->multiSrc, &avSession->initArgs);
	}

	//Move to SetAVSessionArgs: Get flip param according to the dis tpye(HD or UHD)
	Request request = { 0 };
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
	if (DIS_TYPE_HD == avSession->initArgs.dis_type)
		request.data = (void*)HSVC_DIS_TYPE_HD;
	else
		request.data = (void*)HSVC_DIS_TYPE_UHD;
	request.opaque = (uint32_t)avSession;
	Identity displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	SAMGR_SendRequestSync((const Identity *)&displayId, &request, getFlipParamCallback);
	rotate_type_e reqRotate = UnMapRotateType(req->rotateType);
	avSession->initRotateOffset = reqRotate;
	rotate_type_e initRotate = ComposeRotateType(avSession->displayRotateType, avSession->initRotateOffset);
	avSession->rotateType = (avSession->rotateType +
		CalculateRotateTypeDiff(prevInitRotate, initRotate)) % ROTATE_TYPE_NUM;
	avSession->initArgs.rotate_type = initRotate;
}

static void SetDefaultAVSessionArgs(AVSession *avSession)
{
	avSession->eosPublished = false;
	avSession->closeVp = g_defaultPlayerArgs.closeVp;
	avSession->fillBlack = g_defaultPlayerArgs.fillBlack;
	avSession->displayPolicy = g_defaultPlayerArgs.displayPolicy;
	avSession->realEffectType = HSVC_PHOTO_EFFECT_SHUTTERS;
	avSession->initRotateOffset = UnMapRotateType(g_defaultPlayerArgs.rotateType);
	InitPlayerArgs(&avSession->initArgs);
	avSession->displayRotateType = avSession->initArgs.rotate_type;
	avSession->rotateType = avSession->initArgs.rotate_type;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	hsvc_av_photo_player_init(&avSession->photoPlayer);
	AVPhotoPipelineSetOrient(avSession);
	hsvc_av_photo_player_set_decoder(&avSession->photoPlayer, AVPhotoPipelineDecodeBgra, avSession);
	hsvc_av_photo_player_set_first_frame_callback(&avSession->photoPlayer, AVPhotoPipelineFirstFrame, avSession);
	hsvc_av_photo_player_set_paused_callback(&avSession->photoPlayer, AVPhotoPipelinePaused, avSession);
	hsvc_av_photo_player_set_stop_callback(&avSession->photoPlayer, AVPhotoPipelineShouldStop, avSession);
	avSession->photoThread = 0;
	avSession->photoPlayerInitialized = true;
	avSession->photoPipelineActive = false;
	avSession->photoThreadRunning = false;
	avSession->photoThreadStop = false;
	avSession->photoSwipeInteractive = false;
#endif
}

static HsvcAvSetPlayerArgsReq *AVGetPlayerArgs(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	HsvcAvSetPlayerArgsReq *resp;
	if (avSession == NULL)
		return NULL;

	resp = malloc(sizeof(*resp));
	if (resp == NULL)
		return NULL;

	*resp = g_defaultPlayerArgs;
	resp->playAttachedFile = avSession->initArgs.play_attached_file;
	resp->imgDisHoldTime = avSession->initArgs.img_dis_hold_time;
	resp->gifDisInterval = avSession->initArgs.gif_dis_interval;
	resp->bufferingEnable = avSession->initArgs.buffering_enable;
	resp->bufferingStart = avSession->initArgs.buffering_start;
	resp->bufferingEnd = avSession->initArgs.buffering_end;
	resp->previewEnable = avSession->initArgs.preview_enable;
	resp->closeVp = avSession->closeVp;
	resp->fillBlack = avSession->fillBlack;
	resp->backstagePlay = avSession->backstagePlay;
	resp->displayPolicy = avSession->displayPolicy;
	resp->disableAudio = avSession->initArgs.disable_audio;
	resp->disableVideo = avSession->initArgs.disable_video;
	resp->mixPriority = avSession->initArgs.mix_priority;
	resp->mixMaximumWeight = avSession->initArgs.mix_maximum_weight;
	resp->isCycleplay = avSession->initArgs.is_cycleplay;
	av_area_to_HsvcPropertyDisArea(&avSession->initArgs.src_area, &resp->srcArea);
	av_area_to_HsvcPropertyDisArea(&avSession->initArgs.dst_area, &resp->dstArea);
	resp->pbpMode = MapAvPbpMode(avSession->initArgs.pbp_mode);
	resp->multiSrc = avSession->multiSrc;
	resp->disType = MapAvDisType(avSession->initArgs.dis_type);
	resp->disLayer = MapAvDisLayer(avSession->initArgs.dis_layer);
	resp->syncType = MapAvSyncType(avSession->initArgs.sync_type);
	resp->rotateType = MapRotateType(
		CalculateRotateTypeDiff(avSession->displayRotateType, avSession->initArgs.rotate_type));
	return resp;
}

static void AVDoMsg(HCPlayerMsg *msg)
{
	int32_t sessionId = (int32_t)msg->user_data;
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->player == NULL && !avSession->photoPipelineActive)
		return;
#else
	if (avSession->player == NULL)
		return;
#endif

	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	HsvcAvNotifyTopic notify = {0};
	switch (msg->type) {
	case HCPLAYER_MSG_STATE_EOS: {
		if (avSession != NULL && !avSession->eosPublished) {
			avSession->eosPublished = true;
			notify.sessionId = sessionId;
			notify.notifyType = HSVC_AV_NOTIFY_STATE_EOS;
			notify.mediaType = avSession->mediaType;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		break;
	}

	case HCPLAYER_MSG_STATE_TRICK_EOS: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_STATE_TRICK_EOS;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_STATE_TRICK_BOS: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_STATE_TRICK_BOS;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_OPEN_FILE_FAILED: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_OPEN_FILE_FAILED;
		notify.mediaType = avSession->mediaType;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_ERR_UNDEFINED: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_ERR_UNDEFINED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_UNSUPPORT_FORMAT: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_UNSUPPORT_FORMAT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_BUFFERING: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_BUFFERING;
		snprintf(notify.extraInfo, sizeof(notify.extraInfo), "%d%%", msg->val);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_STATE_PLAYING: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_STATE_PLAYING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_STATE_PAUSED: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_STATE_PAUSED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_STATE_READY: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_STATE_READY;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_READ_TIMEOUT: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_READ_TIMEOUT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_UNSUPPORT_ALL_AUDIO: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO;
		if (avSession->multiMode) {
			snprintf(notify.extraInfo, sizeof(notify.extraInfo), "Unsupport Audio(%d)(%s)",
					msg->val, AVCodecId2Str(msg->val));
		} else {
			HCPlayerAudioInfo aInfo = {0};
			if (hcplayer_get_nth_audio_stream_info(avSession->player, msg->val, &aInfo) < 0)
				break;
			snprintf(notify.extraInfo, sizeof(notify.extraInfo), "Unsupport Audio(%d)(%s)",
					 aInfo.codec_id, AVCodecId2Str(aInfo.codec_id));
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_UNSUPPORT_ALL_VIDEO: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO;
		if (avSession->multiMode) {
			snprintf(notify.extraInfo, sizeof(notify.extraInfo), "Unsupport Video(%d)(%s)",
					 msg->val, AVCodecId2Str(msg->val));
		} else {
			HCPlayerVideoInfo vInfo = {0};
			if (hcplayer_get_nth_video_stream_info(avSession->player, msg->val, &vInfo) < 0)
				break;
			snprintf(notify.extraInfo, sizeof(notify.extraInfo), "Unsupport Video(%d)(%s)",
					 vInfo.codec_id, AVCodecId2Str(vInfo.codec_id));
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_UNSUPPORT_VIDEO_TYPE: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_UNSUPPORT_VIDEO_TYPE;
		HCPlayerVideoInfo vInfo = {0};
		if (hcplayer_get_nth_video_stream_info(avSession->player, msg->val, &vInfo) < 0)
			break;
		snprintf(notify.extraInfo, sizeof(notify.extraInfo), "Unsupport Video(%d)(%s)",
				 vInfo.codec_id, AVCodecId2Str(vInfo.codec_id));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_UNSUPPORT_AUDIO_TYPE: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_UNSUPPORT_AUDIO_TYPE;
		HCPlayerAudioInfo aInfo = {0};
		if (hcplayer_get_nth_audio_stream_info(avSession->player, msg->val, &aInfo) < 0)
			break;
		snprintf(notify.extraInfo, sizeof(notify.extraInfo), "Unsupport Audio(%d)(%s)",
				 aInfo.codec_id, AVCodecId2Str(aInfo.codec_id));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_AUDIO_DECODE_ERR: {
		printf("[AV audio decode err]\r\n");
		int ret = -1;
		int index = (int)msg->val;
		int numOfAudio = hcplayer_get_audio_streams_count(avSession->player);
		if (numOfAudio < 0)
			break;
		if (index >= 0 && (index + 1) < numOfAudio) {
			HCPlayerAudioInfo audioInfo;
			if (!hcplayer_get_cur_audio_stream_info(avSession->player, &audioInfo)) {
				if (audioInfo.index == index) {
					int idx = index + 1;
					while ((ret = hcplayer_change_audio_track(avSession->player, idx))) {
						idx++;
						if (idx >= numOfAudio)
							break;
					}
				}
			}
		}
		if (ret != 0) {
			hcplayer_change_audio_track(avSession->player, -1);
			notify.sessionId = sessionId;
			notify.notifyType = HSVC_AV_NOTIFY_AUDIO_DECODE_ERR;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		} else {
			notify.sessionId = sessionId;
			notify.notifyType = HSVC_AV_NOTIFY_MEDIA_INFO_UPDATED;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		break;
	}

	case HCPLAYER_MSG_VIDEO_DECODE_ERR: {
		printf("[AV video decode err]\r\n");
		int ret = -1;
		int index = (int)msg->val;
		int numOfVideo = hcplayer_get_video_streams_count(avSession->player);
		if (index >= 0 && numOfVideo > (index + 1)) {
			HCPlayerVideoInfo videoInfo;
			if (!hcplayer_get_cur_video_stream_info(avSession->player, &videoInfo)) {
				if (videoInfo.index == index) {
					int idx = index + 1;
					while ((ret = hcplayer_change_video_track(avSession->player, idx))) {
						idx++;
						if (idx >= numOfVideo)
							break;
					}
				}
			}
		}
		if (ret != 0) {
			hcplayer_change_video_track(avSession->player, -1);
			notify.sessionId = sessionId;
			notify.notifyType = HSVC_AV_NOTIFY_VIDEO_DECODE_ERR;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		} else {
			notify.sessionId = sessionId;
			notify.notifyType = HSVC_AV_NOTIFY_MEDIA_INFO_UPDATED;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		break;
	}

	case HCPLAYER_MSG_HTTP_FORBIDDEN: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_HTTP_FORBIDDEN;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_FIRST_VIDEO_FRAME_DECODED: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_DECODED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCPLAYER_MSG_FIRST_VIDEO_FRAME_SHOWED: {
		AVSession *avSession = GetAVSession(sessionId);
		notify.sessionId = sessionId;
		notify.notifyType = avSession->firstFrameHasPublished
			? HSVC_AV_NOTIFY_REPLAY_FIRST_VIDEO_FRAME_SHOWED
			: HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED;
		notify.mediaType = avSession->mediaType;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		avSession->firstFrameHasPublished = true;
		break;
	}

	case HCPLAYER_MSG_FIRST_VIDEO_FRAME_TRANSCODED: {
		notify.sessionId = sessionId;
		notify.notifyType = HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_TRANSCODED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	default:
		break;
	}
}

static void *AVMsgProc(void *arg)
{
	HCPlayerMsg msg;
	while (g_msgThreadRunning) {
#ifdef __linux__
		int fail = (msgrcv(g_msgId, (void *)&msg, sizeof(HCPlayerMsg) - sizeof(msg.type), 0, IPC_NOWAIT) == -1);
#else
		int fail = (xQueueReceive((QueueHandle_t)g_msgId, (void *)&msg, -1) != pdPASS);
#endif
		if (!g_msgThreadRunning)
			break;
		if (fail) {
			usleep(5000);
			continue;
		}
		AVDoMsg(&msg);
	}
	printf("[Exit AVMsgProc]\r\n");
	return NULL;
}

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
static int AVPostPlayerMsg(HCPlayerMsgType type, int32_t sessionId, int val)
{
	HCPlayerMsg msg = {0};
	msg.type = type;
	msg.user_data = (void *)sessionId;
	msg.val = val;
#ifdef __linux__
	int ret = msgsnd(g_msgId, (void *)&msg, sizeof(HCPlayerMsg) - sizeof(msg.type), 0);
	if (ret < 0) {
		ret = -errno;
	}
#else
	int ret = xQueueSendToBack((QueueHandle_t)g_msgId, &msg, 0) == pdPASS ? 0 : -EIO;
#endif
	return ret;
}
#endif

static int InitMsgId(void)
{
#ifdef __HCRTOS__
	g_msgId = (int)xQueueCreate((UBaseType_t)configPLAYER_QUEUE_LENGTH, sizeof(HCPlayerMsg));
	if (!g_msgId)
		return -EFAULT;
#else
	g_msgId = msgget(HSVCMKTAG('h', 'c', 'a', 'v'), 0666 | IPC_CREAT);
	if (g_msgId < 0)
		return -EFAULT;
#endif
	return 0;
}

static void DeleteMsgId(void)
{
#ifdef __HCRTOS__
	vQueueDelete((void *)g_msgId);
#else
	msgctl(g_msgId, IPC_RMID, NULL);
#endif
}

static int InitMsgProc(void)
{
	if (InitMsgId() < 0)
		return -EFAULT;
	g_msgThreadRunning = 1;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	if (pthread_create(&g_msgThread, &attr, AVMsgProc, NULL)) {
		pthread_attr_destroy(&attr);
		DeleteMsgId();
		return -EFAULT;
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static int DeleteMsgProc(void)
{
	HCPlayerMsg msg;
	msg.type = HCPLAYER_MSG_UNDEFINED;
	g_msgThreadRunning = 0;
#ifdef __linux__
	msgsnd(g_msgId, (void *)&msg, sizeof(HCPlayerMsg) - sizeof(msg.type), 0);
#else
	xQueueSendToBack((QueueHandle_t)g_msgId, &msg, 0);
#endif
	pthread_join(g_msgThread, NULL);
	DeleteMsgId();
}

static AVSession *GetAVSessionLocked(int32_t sessionId)
{
	AVSession *item, *next;
	AVSession *avSession = NULL;

	hlist_for_each_entry_safe(item, next, &g_avList, list)
	{
		if (item->sessionId == sessionId) {
			avSession = item;
			break;
		}
	}

	return avSession;
}

static AVSession *GetAVSession(int32_t sessionId)
{
	pthread_mutex_lock(&g_avMtx);
	AVSession *avSession = GetAVSessionLocked(sessionId);
	pthread_mutex_unlock(&g_avMtx);
	return avSession;
}

static void AVTerminateTranscode(AVSession *avSession)
{
	if (!avSession->transcodeThreadRunning)
		return;
	avSession->transcodeThreadStop = 1;
	pthread_mutex_lock(&avSession->transcodeListMtx);
	pthread_cond_signal(&avSession->transcodeCond);
	pthread_mutex_unlock(&avSession->transcodeListMtx);
	pthread_join(avSession->transcodeThread, NULL);

	AVTranscodeFail *fail, *f;
	hlist_for_each_entry_safe(fail, f, &avSession->transcodeFailList, list)
	{
		hlist_del(&fail->list);
		free(fail);
	}

	AVTranscodePend *pend, *next;
	hlist_for_each_entry_safe(pend, next, &avSession->transcodePendList, list)
	{
		hlist_del(&pend->list);
		free(pend);
	}
	AVTranscodeReady *ready, *n;
	hlist_for_each_entry_safe(ready, n, &avSession->transcodeReadyList, list)
	{
		hlist_del(&ready->list);
		if (ready->data)
			free(ready->data);
		free(ready);
	}
	pthread_mutex_destroy(&avSession->transcodeListMtx);
	pthread_cond_destroy(&avSession->transcodeCond);
	pthread_mutex_destroy(&avSession->transcodeMtx);
	avSession->transcodeNext = (AVTranscodePend *)&avSession->transcodePendList;
	avSession->transcodeProcessing = NULL;
	avSession->transcodeThreadStop = 0;
	avSession->transcodeThreadRunning = 0;
}

static void UnregisterAVSession(AVSession *avSession)
{
	bool deleteMsgProc = false;
	pthread_mutex_lock(&g_avMtx);
	hlist_del(&avSession->list);
	deleteMsgProc = hlist_empty(&g_avList);
	pthread_mutex_unlock(&g_avMtx);
	if (deleteMsgProc) {
		//hcplayer_deinit(); /* Never deinit to support multi-player */
		DeleteMsgProc();
	}
}

static void OnSessionCloseAV(int32_t sessionId, void *cookie)
{
	AVSession *avSession;

	if (cookie)
		avSession = (AVSession *)cookie;
	else
		avSession = GetAVSession(sessionId);

	if (avSession == NULL)
		return;

	AVStop(sessionId, &(HsvcAvStopReq){.closeVp = 1, .fillBlack = 0});
	AVTerminateTranscode(avSession);
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	AVPhotoPipelineJoinThread(avSession);
	if (avSession->photoPlayerInitialized) {
		hsvc_av_photo_player_deinit(&avSession->photoPlayer);
		avSession->photoPlayerInitialized = false;
	}
#endif
	if (MediaPicBackupOwnedBy(avSession->sessionId)) {
		DisShowOnOff(false, avSession);
		MediaPicBackupFreeCurrent();
	}

	UnregisterAVSession(avSession);
	free(avSession);
}

static int RegisterAVSession(AVSession *avSession, int32_t sessionId)
{
	INIT_HLIST_HEAD(&avSession->list);
	avSession->sessionId = sessionId;
	pthread_mutex_lock(&g_avMtx);
	if (hlist_empty(&g_avList)) {
		if (InitMsgProc() < 0) {
			pthread_mutex_unlock(&g_avMtx);
			return -EFAULT;
		}
		hcplayer_init(LOG_ERROR);
	}
	hlist_add_tail(&avSession->list, &g_avList);
	pthread_mutex_unlock(&g_avMtx);
	Binder binder = {
		.OnSessionClosed = OnSessionCloseAV,
		.cookie = avSession,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "AVPlayer");
	return 0;
}

static int AVOpenSession(int32_t sessionId, const HsvcAvSetPlayerArgsReq *req)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession) {
		if (req) {
			SetAVSessionArgs(avSession, req);
		}
		return 0;
	}
	avSession = malloc(sizeof(AVSession));
	if (avSession == NULL)
		return -ENOMEM;
	memset(avSession, 0, sizeof(AVSession));

	SetDefaultAVSessionArgs(avSession);

	if (req) {
		SetAVSessionArgs(avSession, req);
	}

	int ret = RegisterAVSession(avSession, sessionId);
	if (ret < 0) {
		free(avSession);
		return ret;
	}

	return 0;
}

static const unsigned char *SubtitleSkipPrefix(const unsigned char *str)
{
	if (!str)
		return NULL;

	int dot_count = 0;
	for (uint32_t i = 0; i < strlen(str); i++) {
		if (str[i] == ',')
			++dot_count;
		if (dot_count == 9 && (i + 1) < strlen(str))
			return str + i + 1;
	}
	return NULL;
}

static int PosToSkipBraces(const unsigned char *str)
{
	if (!str)
		return 0;

	size_t len = strlen(str);
	size_t pos = 0;

	while (pos < len) {
		if (str[pos] == '{') {
			size_t end = pos + 1;
			while (end < len && str[end] != '}') {
				end++;
			}
			if (end < len && str[end] == '}') {
				pos = end + 1;
			} else {
				break;
			}
        } else {
			break;
        }
	}

	return (int)pos;
}

static bool IsUtf8(const void *pBuffer, long size)
{
	unsigned char *start = (unsigned char *)pBuffer;
	unsigned char *end = (unsigned char *)pBuffer + size;
	while (start < end) {
		unsigned char byte = *start;
		if (byte < 0x80) { // ASCII
			start++;
		} else if (byte >= 0xC0 && byte < 0xE0) { // 2-byte UTF-8
			if (start + 1 >= end || (start[1] & 0xC0) != 0x80) {
				return false;
			}
			start += 2;
		} else if (byte >= 0xE0 && byte < 0xF0) { // 3-byte UTF-8
			if (start + 2 >= end || (start[1] & 0xC0) != 0x80 || (start[2] & 0xC0) != 0x80) {
				return false;
			}
			start += 3;
		} else if (byte >= 0xF0 && byte < 0xF8) { // 4-byte UTF-8
			if (start + 3 >= end || (start[1] & 0xC0) != 0x80 || (start[2] & 0xC0) != 0x80 ||
			    (start[3] & 0xC0) != 0x80) {
				return false;
			}
			start += 4;
		} else {
			return false; // Invalid byte
		}
	}
	return true;
}

static unsigned char *SubtitleConvert2Utf8(AVSession *avSession, const unsigned char *str)
{
	if (!str)
		return NULL;
	if (!avSession->subttBuf)
		avSession->subttBuf = malloc(CONVSTR_MAXSIZE);
	if (!avSession->subttBuf)
		return NULL;

	size_t strLen = strlen(str);
	unsigned char *out = avSession->subttBuf;
	uint16_t unicode;
	size_t si = 0, di = 0;

	if (IsUtf8(str, strLen)) {
		while ((si < strLen) && (di < (CONVSTR_MAXSIZE - 2))) {
			if (str[si] == '\\' && str[si + 1] == 'N') {
				out[di++] = '\n';
				si += 2;
			} else if (str[si] == '{') {
				int pos = PosToSkipBraces(str + si);
				if (pos) {
					si += pos;
				} else {
					out[di++] = str[si++];
				}
			} else {
				out[di++] = str[si++];
			}
		}
		out[di++] = '\0';
		return out;
	}

	while ((si < strLen) && (di < (CONVSTR_MAXSIZE - 4))) {
		if (str[si] < 0x80) {
			if (str[si] == '\\' && str[si + 1] == 'N') {
				unicode = '\n';
				si += 2;
			} else if (str[si] == '\\' && str[si + 1] == '\\' && str[si + 2] == 'N') {
				unicode = '\n';
				si += 3;
			} else if (str[si] == '{') {
				int pos = PosToSkipBraces(str + si);
				if (pos) {
					si += pos;
					continue;
				}
				unicode = str[si];
				si++;
			} else {
				unicode = str[si];
				si++;
			}
		} else if ((str[si] != 0xE0) && (str[si] >= 0x80) && (str[si] <= 0x9F)) {
			si += 1; /* control code, ignore it now. */
			continue;
		} else if ((str[si] == 0xE0) && (si < strLen - 1) && (str[si + 1] >= 0x80) && (str[si + 1] <= 0x9F)) {
			si += 2; /* control code, ignore them now. */
			continue;
		} else {
			if (si + 1 < strLen) {
				unicode = HsvcCommGBK2Unicode(str[si], str[si + 1]);
				if (unicode == 0)
					unicode = ' ';
				si += 2;
			} else {
				si++;
				continue;
			}
		}

		/* unicode to utf8 */
		if (unicode <= 0x7F) {
			out[di++] = (char)unicode;
		} else if (unicode <= 0x7FF) {
			out[di++] = (char)(0xC0 | ((unicode >> 6) & 0x1F));
			out[di++] = (char)(0x80 | (unicode & 0x3F));
		} else if (unicode <= 0xFFFF) {
			out[di++] = (char)(0xE0 | ((unicode >> 12) & 0x0F));
			out[di++] = (char)(0x80 | ((unicode >> 6) & 0x3F));
			out[di++] = (char)(0x80 | (unicode & 0x3F));
		} else if (unicode <= 0x10FFFF) {
			out[di++] = (char)(0xF0 | ((unicode >> 18) & 0x07));
			out[di++] = (char)(0x80 | ((unicode >> 12) & 0x3F));
			out[di++] = (char)(0x80 | ((unicode >> 6) & 0x3F));
			out[di++] = (char)(0x80 | (unicode & 0x3F));
		} else {
			continue;
		}
	}
	out[di++] = '\0';
	return out;
}

static void SubtitleCallback(HCPlayerCallbackType type, void *user_data, void *val)
{
	HCSubtitle *sub;
	uint32_t buf_size = 0;
	int32_t sessionId = (int32_t)user_data;
	sub = (HCSubtitle *)val;
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	if (type == HCPLAYER_CALLBACK_SUBTITLE_OFF) {
		HsvcAvNotifyTopic notify = {.sessionId = sessionId, .notifyType = HSVC_AV_NOTIFY_SUBTITLE_OFF};
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}
	if (type == HCPLAYER_CALLBACK_SUBTITLE_ON) {
		HsvcAvNotifyTopic *notify;
		if (sub->format == 0) {
			for (int i = 0; i < sub->num_rects; i++) {
				buf_size = sub->rects[i]->linesize[0] * sub->rects[i]->h;
				if (i > 0)
					break;
				notify = malloc(sizeof(*notify) + buf_size);
				if (notify == NULL) {
					printf("notify is NULL, failed to allocate memory, size: %lu\n", sizeof(*notify) + buf_size);
					return;
				}
				notify->subtt.size = buf_size;
				memcpy(notify->subtt.data, sub->rects[i]->data[0], buf_size);
				notify->subtt.type = HC_SUBTITLE_BITMAP;
				notify->subtt.width = sub->rects[i]->w;
				notify->subtt.height = sub->rects[i]->h;
				notify->sessionId = sessionId;
				notify->notifyType = HSVC_AV_NOTIFY_SUBTITLE_ON;
				notify->mediaType = HSVC_AV_TYPE_UNSPECIFIED;
				SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + notify->subtt.size);
			}
		} else if (sub->format == 1) {
			HCSubtitleRect *subRects = *sub->rects;
			AVSession *avSession = GetAVSessionLocked(sessionId);
			if (!avSession)
				return;
			const unsigned char *buf = NULL;
			if (subRects->type == HC_SUBTITLE_TEXT) {
				buf = subRects->text;
			} else if (subRects->type == HC_SUBTITLE_ASS) {
				buf = subRects->ass;
			}
			buf = SubtitleSkipPrefix(buf);
			buf = SubtitleConvert2Utf8(avSession, buf);
			if (!buf)
				return;
			buf_size = strlen(buf) + 1;
			notify = malloc(sizeof(*notify) + buf_size);
			if (notify == NULL) {
				printf("notify is NULL\n");
			}
			notify->subtt.size = buf_size;
			notify->subtt.type = subRects->type;
			memcpy(notify->subtt.data, buf, buf_size);
			notify->sessionId = sessionId;
			notify->notifyType = HSVC_AV_NOTIFY_SUBTITLE_ON;
			SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + notify->subtt.size);
		} else {
			printf("HCPLAYER_CALLBACK_SUBTITLE_ON: sub format %d\n", sub->format);
			return;
		}
	}
}

static void PublishSpectrumData(int32_t sessionId, int column, int *data)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	HsvcAvNotifyTopic *notify = malloc(sizeof(*notify) + column * (sizeof(int)));
	if (!notify)
		return;
	notify->sessionId = sessionId;
	notify->notifyType = HSVC_AV_NOTIFY_SPECTRUM_GET_DATA_DONE;
	notify->mediaType = HSVC_AV_TYPE_UNSPECIFIED;
	notify->spectrum_data.numCol = column;
	memcpy(notify->spectrum_data.data, data, notify->spectrum_data.numCol * (sizeof(int)));
	SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + column * (sizeof(int)));
}

static void *I2soSpectrumThread(void *args)
{
	HsvcSpectrumArgs *initArgs = (HsvcSpectrumArgs *)args;
	struct snd_hw_info hw_info = {0};
	struct kshm_info audio_read_hdl = {0};
	uint32_t bufSize = 300 * 1024;
	int fd = -1;
	int numCol = initArgs->numCol;
	int sessionId = initArgs->sessionId;
	int tmpBufferSize = 0;
	int ret = 0;
	int timeElapsed = 0;
	int startUp = 1;
	int *spectrumData = NULL;
	void *tmpBuffer = NULL;

	fd = open("/dev/sndC0i2so", O_WRONLY);
	if (fd < 0)
		goto err;
	ret = ioctl(fd, SND_IOCTL_SET_RECORD, bufSize);
	ret |= ioctl(fd, KSHM_HDL_ACCESS, &audio_read_hdl);
#ifdef __linux__
	int akshm_fd = open("/dev/kshmdev", O_RDONLY);
	if (akshm_fd < 0)
		goto err;
	ret |= ioctl(akshm_fd, KSHM_HDL_SET, &audio_read_hdl);
#endif
	if (ret) {
		ioctl(fd, SND_IOCTL_FREE_RECORD, 0);
		goto err;
	}

	while (!g_stopI2soSpectrum) {
		AvPktHd hdr = {0};
#ifdef __linux__
		while (read(akshm_fd, &hdr, sizeof(AvPktHd)) != sizeof(AvPktHd) && !g_stopI2soSpectrum) {
#else
		while (kshm_read((kshm_handle_t)&audio_read_hdl, &hdr, sizeof(AvPktHd)) != sizeof(AvPktHd) && !g_stopI2soSpectrum) {
#endif
			usleep(10 * 1000);
		}

		if (tmpBufferSize < hdr.size) {
			tmpBuffer = realloc(tmpBuffer, hdr.size);
			if (!tmpBuffer)
				break;
			tmpBufferSize = hdr.size;
		}
#ifdef __linux__
		while ((ret = read(akshm_fd, tmpBuffer, hdr.size)) != hdr.size && !g_stopI2soSpectrum) {
#else
		while ((ret = kshm_read((kshm_handle_t)&audio_read_hdl, tmpBuffer, hdr.size)) != hdr.size && !g_stopI2soSpectrum) {
#endif
			if (ret == KSHM_RESETED)
				break;
			usleep(20 * 1000);
		}

		if (ret == KSHM_RESETED)
			continue;

		ret = ioctl(fd, SND_IOCTL_GET_HW_INFO, &hw_info);
		if (ret || hw_info.pcm_params.channels == 0 || hw_info.pcm_params.bitdepth == 0 || hw_info.pcm_params.rate == 0)
			continue;

		spectrumData = snd_spectrum_run(tmpBuffer,
										hw_info.pcm_params.channels,
										(hw_info.pcm_params.bitdepth == 16) ? 16 : 24,
										hw_info.pcm_params.rate,
										hdr.size,
										&numCol);
		if (hw_info.pcm_params.bitdepth == 16)
			timeElapsed += ((hdr.size / hw_info.pcm_params.channels) >> 1) * 1000 / hw_info.pcm_params.rate;
		else
			timeElapsed += ((hdr.size / hw_info.pcm_params.channels) >> 2) * 1000 / hw_info.pcm_params.rate;
		if (startUp || timeElapsed >= initArgs->refreshInterval) {
			PublishSpectrumData(sessionId, numCol, spectrumData);
			timeElapsed = 0;
			startUp = 0;
		}
		usleep(8 * 1000);
	}
	ioctl(fd, SND_IOCTL_FREE_RECORD, 0);
	snd_spectrum_stop();

err:
	(void)args;
	if (fd >= 0)
		close(fd);
	if (initArgs)
		free(initArgs);
	if (tmpBuffer)
		free(tmpBuffer);
#ifdef __linux__
	if (akshm_fd > 0)
		close(akshm_fd);
#endif
	return NULL;
}

static void AVSpectrumStop(void)
{
	g_stopI2soSpectrum = 1;
	if (g_i2soSpectrumThreadId)
		pthread_join(g_i2soSpectrumThreadId, NULL);
	g_i2soSpectrumThreadId = 0;
	return;
}

static int AVSpectrumOpen(int sessionId, int column, int refreshInterval)
{
	pthread_attr_t attr;
	if (g_i2soSpectrumThreadId) {
		AVSpectrumStop();
	}

	HsvcSpectrumArgs *initArgs = (HsvcSpectrumArgs *)malloc(sizeof(HsvcSpectrumArgs));
	initArgs->sessionId = sessionId;
	initArgs->numCol = column;
	initArgs->refreshInterval = refreshInterval;
	g_stopI2soSpectrum = 0;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x1000);
	if (pthread_create(&g_i2soSpectrumThreadId, &attr, I2soSpectrumThread, (void *)initArgs)) {
		printf("pthread_create failed\n");
	}
	pthread_attr_destroy(&attr);

	return 0;
}

static void FreeSubttUris(char **ext_sub_uris, int num_subtt)
{
	if (ext_sub_uris != NULL) {
		for (int i = 0; i < num_subtt; i++) {
			if (ext_sub_uris[i] != NULL) {
				free(ext_sub_uris[i]);
			}
		}
		free(ext_sub_uris);
	}
}

static void FreeExtAudioSources(HCPlayerExtAudioSource *ext_audio_streams, int num_ext_audio)
{
	if (ext_audio_streams == NULL)
		return;

	for (int i = 0; i < num_ext_audio; i++) {
		free(ext_audio_streams[i].path);
		free(ext_audio_streams[i].uri);
	}
	free(ext_audio_streams);
}

static char **ExtractAndConcatSubtitles(HsvcAvCreateReq *req)
{
	char **ext_sub_uris = NULL;

	ext_sub_uris = (char **)malloc((req->numSubtt + 1) * sizeof(char *));
	if (ext_sub_uris == NULL)
		return NULL;

	for (int i = 0; i < req->numSubtt; i++) {
		char *subttName = (void *)req + req->offsetSubtt[i];
		unsigned int fullPathLen = strlen(subttName) + 1;
		ext_sub_uris[i] = (char *)malloc(fullPathLen);
		if (ext_sub_uris[i] == NULL) {
			for (int j = 0; j < i; j++) {
				free(ext_sub_uris[j]);
			}
			free(ext_sub_uris);
			return NULL;
		}
		snprintf(ext_sub_uris[i], fullPathLen, "%s", subttName);
	}

	ext_sub_uris[req->numSubtt] = NULL;
	return ext_sub_uris;
}

static HCPlayerExtAudioSource *ExtractExtAudioSources(HsvcAvCreateReq *req)
{
	HCPlayerExtAudioSource *ext_audio_streams = NULL;

	if (req->numExtAudio == 0)
		return NULL;

	ext_audio_streams = calloc(req->numExtAudio, sizeof(HCPlayerExtAudioSource));
	if (ext_audio_streams == NULL)
		return NULL;

	for (unsigned int i = 0; i < req->numExtAudio; i++) {
		char *audioName = (void *)req + req->offsetExtAudio[i];
		unsigned int fullPathLen = strlen(audioName) + 1;

		ext_audio_streams[i].path = malloc(fullPathLen);
		ext_audio_streams[i].uri = malloc(fullPathLen);
		if (ext_audio_streams[i].path == NULL || ext_audio_streams[i].uri == NULL) {
			FreeExtAudioSources(ext_audio_streams, req->numExtAudio);
			return NULL;
		}

		snprintf(ext_audio_streams[i].path, fullPathLen, "%s", audioName);
		snprintf(ext_audio_streams[i].uri, fullPathLen, "%s", audioName);
	}

	return ext_audio_streams;
}

static char *ExtractDefaultAudioPath(HsvcAvCreateReq *req)
{
	char *defaultAudioPath = NULL;
	char *audioName = NULL;
	unsigned int fullPathLen = 0;

	if (req->offsetDefaultAudio == 0)
		return NULL;

	audioName = (void *)req + req->offsetDefaultAudio;
	fullPathLen = strlen(audioName) + 1;
	defaultAudioPath = malloc(fullPathLen);
	if (defaultAudioPath == NULL)
		return NULL;

	snprintf(defaultAudioPath, fullPathLen, "%s", audioName);
	return defaultAudioPath;
}

static inline image_effect_t UnMapImageEffect(HsvcPhotoEffectType e, HsvcPhotoEffectType *realType)
{
	image_effect_t param = {0};
#if !HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (e > HSVC_PHOTO_EFFECT_RANDOM)
		e = HSVC_PHOTO_EFFECT_RANDOM;
#endif
	if (e == HSVC_PHOTO_EFFECT_RANDOM)
		*realType = *realType < HSVC_PHOTO_EFFECT_RANDOM ? *realType + 1 : HSVC_PHOTO_EFFECT_SHUTTERS;
	else if (e == HSVC_PHOTO_EFFECT_NULL)
		return param;
	else
		*realType = e;

	switch (*realType) {
	case HSVC_PHOTO_EFFECT_NULL:
		break;
	case HSVC_PHOTO_EFFECT_SHUTTERS:
		param.mode = IMG_SHOW_SHUTTERS;
		param.mode_param.shuttles_param.time = 20;
		param.mode_param.shuttles_param.direction = 0;
		param.mode_param.shuttles_param.type = 0;
		break;
	case HSVC_PHOTO_EFFECT_BRUSH:
	case HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM:
	case HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT:
	case HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP:
		param.mode = IMG_SHOW_BRUSH;
		param.mode_param.brush_param.time = 5;
		param.mode_param.brush_param.direction = 0;
		param.mode_param.brush_param.type = 0;
		break;
	case HSVC_PHOTO_EFFECT_SLIDE:
	case HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT:
	case HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT:
		param.mode = IMG_SHOW_SLIDE;
		param.mode_param.slide_param.time = 5;
		param.mode_param.slide_param.direction = 0;
		param.mode_param.slide_param.type = 0;
		break;
	case HSVC_PHOTO_EFFECT_MOSAIC:
		param.mode = IMG_SHOW_RANDOM;
		param.mode_param.random_param.time = 3;
		param.mode_param.random_param.type = 0;
		break;
	case HSVC_PHOTO_EFFECT_FADE:
		param.mode = IMG_SHOW_FADE;
		param.mode_param.fade_param.time = 1;
		param.mode_param.fade_param.type = 0;
		break;
	case HSVC_PHOTO_EFFECT_SLIDE2:
	case HSVC_PHOTO_EFFECT_PUSH_FROM_TOP:
	case HSVC_PHOTO_EFFECT_PUSH_FROM_BOTTOM:
		param.mode = IMG_SHOW_SLIDE2;
		param.mode_param.slide_param.time = 5;
		param.mode_param.slide_param.direction = 0;
		param.mode_param.slide_param.type = 0;
		break;
	case HSVC_PHOTO_EFFECT_RANDOM:
		break;
	default:
		param.mode = IMG_SHOW_FADE;
		param.mode_param.fade_param.time = 1;
		param.mode_param.fade_param.type = 0;
		break;
	}

	return param;
}

static int AVCreate(int32_t sessionId, HsvcAvCreateReq *req)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || req == NULL || !req->offsetUri)
		return -EINVAL;

	AVStop(sessionId, NULL);

	Request request = { 0 };

	/*
	// Move to SetAVSessionArgs: Get flip param according to the dis tpye(HD or UHD)
	request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
	request.data = 0;
	request.opaque = (uint32_t)(&avSession->initArgs);
	Identity displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	SAMGR_SendRequestSync((const Identity *)&displayId, &request, getFlipParamCallback);
	*/

	// When audio output device contain spdif and audio digital output device equal to RAW, open bypass
	int bypass = 0;
	Identity propertyId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	memset(&request, 0, sizeof(Request));
	int audioOutputDevice = 0;
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DEVICE;
	request.opaque = (uint32_t)(&audioOutputDevice);
	SAMGR_SendRequestSync((const Identity *)&propertyId, &request, getAudioOutputDeviceCallback);
	int audioDigitalOutputFormat = 0;
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_DIGITAL_OUTPUT_FORMAT;
	request.opaque = (uint32_t)&audioDigitalOutputFormat;
	SAMGR_SendRequestSync((const Identity *)&propertyId, &request, getAudioDigitalOutputFormatCallback);
	if ((audioOutputDevice & HSVC_PROPERTY_AUDIO_OUTPUT_DEVICE_SPDIF) && audioDigitalOutputFormat == HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_RAW) {
		bypass = 1;
	}
	avSession->initArgs.bypass = bypass;

	const char* filename = (void *)req + req->offsetUri;
	req->uri = filename;
	{
		const char *ext = strrchr(filename, '.');
		avSession->isDSD = ext && (strcasecmp(ext, ".dsf") == 0 ||
					 strcasecmp(ext, ".dff") == 0);
	}
	if (avSession->isDSD) {
		/* DSD output to i2so directly with freerun, no DMA header to reduce avsync preload hold */
		avSession->initArgs.sync_type =
			UnMapAvSyncType(HSVC_AV_SYNC_TYPE_FREERUN);
		hsvc_log(HSVC_LL_INFO, "DSD %s: sync FREERUN\n", filename);
	}
	avSession->multiMode = 0;
	avSession->initArgs.uri = req->uri;
	avSession->initArgs.user_data = (void *)sessionId;
	avSession->initArgs.msg_id = (int)g_msgId;
	avSession->initArgs.connect_timeout = 20000;
	avSession->initArgs.read_timeout = 40000;
	avSession->initArgs.img_effect = UnMapImageEffect(avSession->effectType, &avSession->realEffectType);
	if (avSession->initArgs.multi_grid.mode != 0) {
		int grid_num = 0;
		int mapping[] = { 0, 2, 3, 4, 9 };
		if (avSession->initArgs.multi_grid.mode >= 1 && avSession->initArgs.multi_grid.mode <= 4) {
			grid_num = mapping[avSession->initArgs.multi_grid.mode];
		}

		if (avSession->initArgs.img_effect.mode == IMG_SHOW_NULL) {
			avSession->initArgs.img_effect.mode = IMG_SHOW_NORMAL;
		}
		for (int i = 0; i < grid_num; i++) {
			memcpy(&avSession->initArgs.multi_grid.block[i], &avSession->initArgs.img_effect, sizeof(image_effect_t));
		}
	}
	avSession->mediaType = req->mediaType;
	if (req->mediaType == HSVC_AV_TYPE_MUSIC) {
		avSession->initArgs.img_dis_mode = UnMapImageDisMode(HSVC_PHOTO_DIS_MODE_FULLSCREEN);
	}
	avSession->firstFrameHasPublished = false;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (req->mediaType == HSVC_AV_TYPE_PHOTO && AVUsePhotoEffectPipeline(avSession)) {
		stat(filename, &avSession->stat_buf);
		return AVPhotoPipelineCreate(avSession, filename);
	}
#endif
	avSession->initArgs.callback = SubtitleCallback;
	if (req->numSubtt > 0) {
		avSession->initArgs.ext_subtitle_stream_num = req->numSubtt;
		avSession->initArgs.ext_sub_uris = ExtractAndConcatSubtitles(req);
		if (avSession->initArgs.ext_sub_uris == NULL)
			avSession->initArgs.ext_subtitle_stream_num = 0;
	}
	if (req->numExtAudio > 0) {
		avSession->initArgs.ext_audio_stream_num = req->numExtAudio;
		avSession->initArgs.ext_audio_streams = ExtractExtAudioSources(req);
		if (avSession->initArgs.ext_audio_streams == NULL) {
			avSession->initArgs.ext_audio_stream_num = 0;
		} else {
			avSession->initArgs.switch_audio_smooth = true;
			avSession->initArgs.default_audio_path = ExtractDefaultAudioPath(req);
		}
	}

	stat(filename, &avSession->stat_buf);
	if (!req->offsetUri2nd) {
		if (DIS_LAYER_AUXP == avSession->initArgs.dis_layer) {
			//Set the fixed output zoom for auxp layer.
			HCPlayerInitArgs initArgsTmp = avSession->initArgs;
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(initArgsTmp.dis_type, &area)) {
				initArgsTmp.dst_area.x = area.x;
				initArgsTmp.dst_area.y = area.y;
				initArgsTmp.dst_area.w = area.w;
				initArgsTmp.dst_area.h = area.h;
			}
			avSession->player = hcplayer_create(&initArgsTmp);
		} else {
			avSession->player = hcplayer_create(&avSession->initArgs);
		}

		if (req->numSubtt > 0) {
			FreeSubttUris(avSession->initArgs.ext_sub_uris, req->numSubtt);
			avSession->initArgs.ext_sub_uris = NULL;
		}
		if (req->numExtAudio > 0) {
			FreeExtAudioSources(avSession->initArgs.ext_audio_streams, req->numExtAudio);
			avSession->initArgs.ext_audio_streams = NULL;
			avSession->initArgs.ext_audio_stream_num = 0;
			free(avSession->initArgs.default_audio_path);
			avSession->initArgs.default_audio_path = NULL;
		}
		return 0;
	}

	HCPlayerInitArgs init_args2 = {0};
	avSession->multiMode = 1;
	req->uri2nd = (void *)req + req->offsetUri2nd;
	init_args2.uri = req->uri2nd;
	init_args2.sync_type = 2;
	init_args2.msg_id = (int)g_msgId;
	init_args2.user_data = (void *)sessionId;
	init_args2.bypass = bypass;
	init_args2.connect_timeout = 20000;
	init_args2.read_timeout = 40000;

	init_args2.pbp_mode = avSession->initArgs.pbp_mode;
	init_args2.dis_type = avSession->initArgs.dis_type;
	init_args2.dis_layer = avSession->initArgs.dis_layer;
	init_args2.multi_screen_cfg = avSession->initArgs.multi_screen_cfg;
	init_args2.multi_screen = avSession->initArgs.multi_screen;
	init_args2.snd_devs = avSession->initArgs.snd_devs;

	avSession->player = hcplayer_multi_create(&init_args2, &avSession->initArgs);
	if (req->numSubtt > 0) {
		FreeSubttUris(avSession->initArgs.ext_sub_uris, req->numSubtt);
		avSession->initArgs.ext_sub_uris = NULL;
	}
	if (req->numExtAudio > 0) {
		FreeExtAudioSources(avSession->initArgs.ext_audio_streams, req->numExtAudio);
		avSession->initArgs.ext_audio_streams = NULL;
		avSession->initArgs.ext_audio_stream_num = 0;
		free(avSession->initArgs.default_audio_path);
		avSession->initArgs.default_audio_path = NULL;
	}

	return 0;
}

static int AVCreateLocal(int32_t sessionId, HsvcAvCreateLocalReq *req)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || req == NULL || !req->readDataCallbackUri)
		return -EINVAL;

	AVStop(sessionId, NULL);

	HCPlayerInitArgs init_args = {0};

	init_args.readdata_opaque = req->opaqueUri;
	init_args.readdata_callback = req->readDataCallbackUri;
	init_args.uri = NULL;
	init_args.mix_priority = avSession->initArgs.mix_priority;
	init_args.mix_maximum_weight = avSession->initArgs.mix_maximum_weight;
	init_args.slave_mode = 0;
	init_args.snd_devs = g_avSndDevs;//AUDDEV_I2SO;
	init_args.sync_type = 2;
	init_args.user_data = (void *)sessionId;
	init_args.start_time = 0;
	init_args.buffering_enable = 0;
	init_args.play_attached_file = 1;
	init_args.msg_id = (int)g_msgId;
	init_args.img_dis_mode = 0;
	init_args.callback = NULL;
	init_args.disable_audio = 0;
	init_args.disable_video = 0;
	init_args.b_aux_layer = 0;
	init_args.enable_audio_rate_play = 0;
	init_args.switch_audio_smooth = 0;
	init_args.audio_flush_thres = 0;
	init_args.bypass = 0;
	init_args.img_dis_hold_time = 3000;
	init_args.gif_dis_interval = 200;
	init_args.img_alpha_mode = ALPHA_BLEND_UNIFORM;
	init_args.decryption_key = NULL;
	init_args.img_effect = (image_effect_t){0};
	init_args.transcode_config = (struct hcplayer_transcode_config){0};
	init_args.preview_enable = 0;
	init_args.rotate_enable = 1;
	init_args.rotate_type = avSession->initArgs.rotate_type;
	init_args.mirror_type = avSession->initArgs.mirror_type;
	init_args.multi_grid.mode = 0;

	init_args.pbp_mode = avSession->initArgs.pbp_mode;
	init_args.dis_type = avSession->initArgs.dis_type;
	init_args.dis_layer = avSession->initArgs.dis_layer;
	init_args.multi_screen_cfg = avSession->initArgs.multi_screen_cfg;
	init_args.multi_screen = avSession->initArgs.multi_screen;

	// When audio output device contain spdif and audio digital output device equal to RAW, open bypass
	int bypass = 0;
	Identity propertyId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	Request request = { 0 };
	int audioOutputDevice = 0;
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DEVICE;
	request.opaque = (uint32_t)&audioOutputDevice;
	SAMGR_SendRequestSync((const Identity *)&propertyId, &request, getAudioOutputDeviceCallback);
	int audioDigitalOutputFormat = 0;
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_DIGITAL_OUTPUT_FORMAT;
	request.opaque = (uint32_t)&audioDigitalOutputFormat;
	SAMGR_SendRequestSync((const Identity *)&propertyId, &request, getAudioDigitalOutputFormatCallback);
	if ((audioDigitalOutputFormat & HSVC_PROPERTY_AUDIO_OUTPUT_DEVICE_SPDIF) && audioOutputDevice == HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_RAW) {
		bypass = 1;
	}
	init_args.bypass = bypass;

	for (int i = 0; i < sizeof(init_args.multi_grid.block) / sizeof(init_args.multi_grid.block[0]); i++) {
		init_args.multi_grid.block[i] = (image_effect_t){0};
	}

	if (!req->readDataCallbackUri2nd) {
		avSession->player = hcplayer_create(&init_args);
		return 0;
	}

	HCPlayerInitArgs init_args2 = {0};
	avSession->multiMode = 1;
	init_args2.uri = NULL;
	init_args2.readdata_opaque = req->opaqueUri2nd;
	init_args2.readdata_callback = req->readDataCallbackUri2nd;
	init_args2.sync_type = 2;
	init_args2.snd_devs = g_avSndDevs;
	init_args2.msg_id = (int)g_msgId;
	init_args2.user_data = (void *)sessionId;
	init_args2.bypass = bypass;
	init_args2.mix_priority = avSession->initArgs.mix_priority;
	init_args2.mix_maximum_weight = avSession->initArgs.mix_maximum_weight;

	init_args2.pbp_mode = avSession->initArgs.pbp_mode;
	init_args2.dis_type = avSession->initArgs.dis_type;
	init_args2.dis_layer = avSession->initArgs.dis_layer;
	init_args2.multi_screen_cfg = avSession->initArgs.multi_screen_cfg;
	init_args2.multi_screen = avSession->initArgs.multi_screen;

	avSession->player = hcplayer_multi_create(&init_args2, &init_args);
	return 0;
}

static int AVPlay(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

	avSession->eosPublished = false;

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive) {
		int ret = AVPhotoPipelinePlay(avSession);
		avSession->isPlaying = ret == 0;
		return ret;
	}
#endif

	if (avSession->multiMode)
		hcplayer_multi_play(avSession->player);
	else
		hcplayer_play(avSession->player);
	avSession->isPlaying = true;
	return 0;
}

static int AVStop(int32_t sessionId, const HsvcAvStopReq *args)
{
	pthread_mutex_lock(&g_avMtx);
	AVSession *avSession = GetAVSessionLocked(sessionId);
	if (avSession == NULL) {
		pthread_mutex_unlock(&g_avMtx);
		return -EINVAL;
	}

	HsvcAvStopDisplayPolicy displayPolicy = ResolveStopDisplayPolicy(avSession, args);

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive) {
		int ret = AVPhotoPipelineStop(avSession, displayPolicy);
		avSession->isPlaying = false;
		pthread_mutex_unlock(&g_avMtx);
		return ret;
	}
#endif

	if (avSession->player == NULL) {
		pthread_mutex_unlock(&g_avMtx);
		return -EINVAL;
	}

	int closeVp = 0;
	int fillBlack = 0;
	ResolveStop2Args(displayPolicy, &closeVp, &fillBlack);

	if (avSession->multiMode)
		hcplayer_multi_destroy(avSession->player);
	else {
		hcplayer_stop2(avSession->player, closeVp, fillBlack);
		StopPresentation(avSession, displayPolicy);
	}
	avSession->rotateType = avSession->initArgs.rotate_type;
	avSession->player = NULL;
	avSession->isPlaying = false;
	AVSpectrumStop();
	if (avSession->subttBuf) {
		free(avSession->subttBuf);
		avSession->subttBuf = NULL;
	}
	pthread_mutex_unlock(&g_avMtx);
	return 0;
}

static int AVPause(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive) {
		if (avSession->eosPublished)
			return 0;
		int ret = hsvc_av_photo_player_pause(&avSession->photoPlayer);
		if (ret == 0)
			avSession->isPlaying = false;
		return ret;
	}
#endif

	if (avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	if (avSession->multiMode)
		hcplayer_multi_pause(avSession->player);
	else
		hcplayer_pause(avSession->player);
	pthread_mutex_unlock(&g_avMtx);
	avSession->isPlaying = false;
	return 0;
}

static int AVResume(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive) {
		bool wasPaused = hsvc_av_photo_player_is_paused(&avSession->photoPlayer);
		bool firstFrameShown = hsvc_av_photo_player_has_first_frame(&avSession->photoPlayer);
		int ret = hsvc_av_photo_player_resume(&avSession->photoPlayer);
		if (ret == 0) {
			avSession->rotateType = (rotate_type_e)hsvc_av_photo_player_get_rotate_type(&avSession->photoPlayer);
			avSession->isPlaying = true;
		}
		if (ret == 0 && wasPaused && firstFrameShown) {
			AVPostPlayerMsg(HCPLAYER_MSG_STATE_PLAYING, sessionId, 0);
		}
		return ret;
	}
#endif

	if (avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	if (avSession->multiMode)
		hcplayer_multi_play(avSession->player);
	else
		hcplayer_resume(avSession->player);
	pthread_mutex_unlock(&g_avMtx);
	avSession->isPlaying = true;
	return 0;
}

static int AVSeek(int32_t sessionId, unsigned int seconds)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	if (avSession->multiMode)
		hcplayer_multi_seek(avSession->player, seconds * 1000);
	else
		hcplayer_seek(avSession->player, seconds * 1000);
	pthread_mutex_unlock(&g_avMtx);
	return 0;
}

static int AVSetRate(int32_t sessionId, float rate)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	hcplayer_set_speed_rate(avSession->player, rate);
	pthread_mutex_unlock(&g_avMtx);
	return 0;
}

static int AVSetVideoTrack(int32_t sessionId, int index)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	int ret = hcplayer_change_video_track(avSession->player, index);
	pthread_mutex_unlock(&g_avMtx);
	return ret;
}

static int AVSetVideoEnable(int32_t sessionId, bool enable)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	avSession->initArgs.disable_video = !enable;
	pthread_mutex_unlock(&g_avMtx);
	return 0;
}

static int AVSetAudioTrack(int32_t sessionId, int index)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	int ret = hcplayer_change_audio_track(avSession->player, index);
	pthread_mutex_unlock(&g_avMtx);
	return ret;
}

static int AVSetSubttTrack(int32_t sessionId, int index)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	int ret = hcplayer_change_subtitle_track(avSession->player, index);
	pthread_mutex_unlock(&g_avMtx);
	return ret;
}

static uint32_t AVGetPosition(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	uint32_t position = 0;
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	if (avSession->multiMode)
		position = hcplayer_multi_position(avSession->player) / 1000;
	else
		position = hcplayer_get_position(avSession->player) / 1000;
	pthread_mutex_unlock(&g_avMtx);
	return position;
}

static uint32_t AVGetDuration(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	uint32_t duration = 0;
	if (avSession == NULL || avSession->player == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	if (avSession->multiMode)
		duration = hcplayer_multi_duration(avSession->player) / 1000;
	else
		duration = hcplayer_get_duration(avSession->player) / 1000;
	pthread_mutex_unlock(&g_avMtx);
	return duration;
}

static int AVGetPlayerMediaInfo(AVSession *avSession, HCPlayerMediaInfo *mediaInfo)
{
	int ret;
	HCPlayerMediaInfo audioMediaInfo = {0};

	if (!avSession || !avSession->player || !mediaInfo)
		return -EINVAL;

	if (!avSession->multiMode)
		return hcplayer_get_media_info(avSession->player, mediaInfo);

	ret = hcplayer_get_media_info(hcplayer_multi_get_vplayer(avSession->player), mediaInfo);
	if (ret < 0)
		ret = hcplayer_get_media_info(hcplayer_multi_get_aplayer(avSession->player), mediaInfo);
	if (ret < 0)
		return ret;

	if (!mediaInfo->is_live &&
		!hcplayer_get_media_info(hcplayer_multi_get_aplayer(avSession->player), &audioMediaInfo))
		mediaInfo->is_live = audioMediaInfo.is_live;

	return 0;
}

static HsvcAvGetAvInfoResp *AVGetAvInfo(int32_t sessionId)
{
	pthread_mutex_lock(&g_avMtx);
	AVSession *avSession = GetAVSessionLocked(sessionId);
	if (avSession == NULL || avSession->player == NULL) {
		pthread_mutex_unlock(&g_avMtx);
		return NULL;
	}

	void *videoPlayer = avSession->multiMode ? hcplayer_multi_get_vplayer(avSession->player) : avSession->player;
	void *audioPlayer = avSession->multiMode ? hcplayer_multi_get_aplayer(avSession->player) : avSession->player;
	void *infoPlayer = videoPlayer ? videoPlayer : audioPlayer;
	int numOfVideo = videoPlayer ? hcplayer_get_video_streams_count(videoPlayer) : 0;
	int numOfAudio = audioPlayer ? hcplayer_get_audio_streams_count(audioPlayer) : 0;
	int numOfSubtt = videoPlayer ? hcplayer_get_subtitle_streams_count(videoPlayer) : 0;
	int numOfInfo = numOfVideo + numOfAudio + numOfSubtt;
	if (numOfVideo < 0 || numOfAudio < 0 || numOfSubtt < 0) {
		numOfVideo = numOfVideo > 0 ? numOfVideo : 0;
		numOfAudio = numOfAudio > 0 ? numOfAudio : 0;
		numOfSubtt = numOfSubtt > 0 ? numOfSubtt : 0;
		numOfInfo = numOfVideo + numOfAudio + numOfSubtt;
	}
	int infoSize = sizeof(HsvcAvGetAvInfoResp) + numOfInfo * sizeof(HsvcAvInfo);
	HsvcAvGetAvInfoResp *resp = malloc(infoSize);
	if (!resp) {
		pthread_mutex_unlock(&g_avMtx);
		return NULL;
	}
	memset(resp, 0, infoSize);
	HCPlayerVideoInfo videoInfo;
	HCPlayerAudioInfo audioInfo;
	HCPlayerSubtitleInfo subttInfo;
	resp->fileSize = infoPlayer ? hcplayer_get_filesize(infoPlayer) : 0;
	if (avSession->multiMode)
		resp->duration = hcplayer_multi_duration(avSession->player) / 1000;
	else
		resp->duration = hcplayer_get_duration(avSession->player) / 1000;
	resp->numOfVideo = numOfVideo;
	resp->numOfAudio = numOfAudio;
	resp->numOfSubtt = numOfSubtt;
	resp->currVideo = -1;
	resp->currAudio = -1;
	resp->currSubtt = -1;
	HCPlayerMediaInfo mediaInfo = {0};
	if (infoPlayer && !hcplayer_get_media_info(infoPlayer, &mediaInfo)) {
		resp->bitRate = mediaInfo.bit_rate;
		resp->isLive = mediaInfo.is_live;
	}
	if (audioPlayer && audioPlayer != infoPlayer) {
		HCPlayerMediaInfo audioMediaInfo = {0};
		if (!hcplayer_get_media_info(audioPlayer, &audioMediaInfo)) {
			if (!resp->bitRate)
				resp->bitRate = audioMediaInfo.bit_rate;
			if (audioMediaInfo.is_live)
				resp->isLive = 1;
		}
	}
	if (resp->isLive)
		resp->duration = 0;
	if (numOfVideo && !hcplayer_get_cur_video_stream_info(videoPlayer, &videoInfo))
		resp->currVideo = videoInfo.index;
	if (numOfAudio && !hcplayer_get_cur_audio_stream_info(audioPlayer, &audioInfo))
		resp->currAudio = audioInfo.index;
	if (numOfSubtt && !hcplayer_get_cur_subtitle_stream_info(videoPlayer, &subttInfo))
		resp->currSubtt = subttInfo.index;
	for (int i = 0; i < numOfVideo; i++) {
		int ret = -1;
		if (i == resp->currVideo)
			ret = hcplayer_get_cur_video_stream_info(videoPlayer, &videoInfo);
		else
			ret = hcplayer_get_nth_video_stream_info(videoPlayer, i, &videoInfo);
		if (!ret) {
			resp->avInfo[i].index = i;
			memcpy(resp->avInfo[i].langCode, videoInfo.lang_code, 5);
			snprintf(resp->avInfo[i].type, sizeof(resp->avInfo[i].type), "%s",
					 AVCodecId2Str(videoInfo.codec_id));
			resp->avInfo[i].width = videoInfo.width;
			resp->avInfo[i].height = videoInfo.height;
			resp->avInfo[i].frameRate = videoInfo.frame_rate;
		}
	}
	for (int i = 0, j = numOfVideo; i < numOfAudio; i++, j++) {
		if (!hcplayer_get_nth_audio_stream_info(audioPlayer, i, &audioInfo)) {
			resp->avInfo[j].index = i;
			memcpy(resp->avInfo[j].langCode, audioInfo.lang_code, 5);
			snprintf(resp->avInfo[j].type, sizeof(resp->avInfo[j].type), "%s",
					 AVCodecId2Str(audioInfo.codec_id));
			resp->avInfo[j].channels = audioInfo.channels;
			resp->avInfo[j].sampleRate = audioInfo.sample_rate;
			resp->avInfo[j].depth = audioInfo.depth;
			resp->avInfo[j].isExternal = audioInfo.is_external;
		}
	}
	for (int i = 0, j = numOfVideo + numOfAudio; i < numOfSubtt; i++, j++) {
		if (!hcplayer_get_nth_subtitle_stream_info(videoPlayer, i, &subttInfo)) {
			resp->avInfo[j].index = i;
			memcpy(resp->avInfo[j].langCode, subttInfo.lang_code, 5);
			snprintf(resp->avInfo[j].type, sizeof(resp->avInfo[j].type), "%s",
					 AVCodecId2Str(subttInfo.codec_id));
		}
	}
	pthread_mutex_unlock(&g_avMtx);
	return resp;
}

static HsvcAvInfo *AVGetCurrVideoInfo(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return NULL;
	HCPlayerVideoInfo videoInfo;
	pthread_mutex_lock(&g_avMtx);
	int numOfVideo = hcplayer_get_video_streams_count(avSession->player);
	if (numOfVideo && !hcplayer_get_cur_video_stream_info(avSession->player, &videoInfo)) {
		pthread_mutex_unlock(&g_avMtx);

		HsvcAvInfo *resp = malloc(sizeof(HsvcAvInfo));
		if (!resp)
			return NULL;

		resp->index = videoInfo.index;
		memcpy(resp->langCode, videoInfo.lang_code, 5);
		snprintf(resp->type, sizeof(resp->type), "%s", AVCodecId2Str(videoInfo.codec_id));
		resp->width = videoInfo.width;
		resp->height = videoInfo.height;
		resp->frameRate = videoInfo.frame_rate;
		return resp;
	}
	pthread_mutex_unlock(&g_avMtx);
	return NULL;
}

static HsvcAvGetMusicMetaInfoResp *AVGetMusicMetaInfo(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return NULL;

	pthread_mutex_lock(&g_avMtx);
	HsvcAvGetMusicMetaInfoResp *resp = malloc(sizeof(*resp));
	if (!resp) {
		pthread_mutex_unlock(&g_avMtx);
		return NULL;
	}
	memset(resp, 0, sizeof(*resp));
	resp->fileSize = hcplayer_get_filesize(avSession->player);
	resp->duration = hcplayer_get_duration(avSession->player) / 1000;

	HCPlayerMediaInfo mediaInfo = { 0 };
	if (!hcplayer_get_media_info(avSession->player, &mediaInfo)) {
		if (mediaInfo.artist) {
			const char *buf = SubtitleConvert2Utf8(avSession, mediaInfo.artist);
			if (buf)
				strncat(resp->artist, buf, sizeof(resp->artist));
		} else {
			snprintf(resp->artist, sizeof(resp->artist), "Unknown");
		}
		if (mediaInfo.album) {
			const char *buf = SubtitleConvert2Utf8(avSession, mediaInfo.album);
			if (buf)
				strncat(resp->album, buf, sizeof(resp->album));
		} else {
			snprintf(resp->album, sizeof(resp->album), "Unknown");
		}
		if (mediaInfo.title)
			snprintf(resp->title, sizeof(resp->title), "%s", mediaInfo.title);
		if (mediaInfo.TYER)
			snprintf(resp->TYER, sizeof(resp->TYER), "%s", mediaInfo.TYER);
	}
	pthread_mutex_unlock(&g_avMtx);
	return resp;
}

static HsvcAvGetPhotoInfoResp *AVGetPhotoInfo(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return NULL;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->mediaType == HSVC_AV_TYPE_PHOTO && avSession->photoPlayerInitialized) {
		HsvcAvGetPhotoInfoResp *resp = (HsvcAvGetPhotoInfoResp *)malloc(sizeof(HsvcAvGetPhotoInfoResp));
		if (!resp) {
			return NULL;
		}
		memset(resp, 0, sizeof(*resp));
		resp->width = avSession->photoSourceWidth > 0 ?
			avSession->photoSourceWidth : avSession->photoPlayer.outputWidth;
		resp->height = avSession->photoSourceHeight > 0 ?
			avSession->photoSourceHeight : avSession->photoPlayer.outputHeight;
		resp->fileSize = avSession->stat_buf.st_size;
		resp->datetime = avSession->stat_buf.st_mtime;
		return resp;
	}
#endif
	if (avSession->player == NULL)
		return NULL;
	pthread_mutex_lock(&g_avMtx);
	HCPlayerVideoInfo videoinfo = {0};
	if (hcplayer_get_cur_video_stream_info(avSession->player, &videoinfo)) {
		pthread_mutex_unlock(&g_avMtx);
		return NULL;
	}
	HsvcAvGetPhotoInfoResp *resp = (HsvcAvGetPhotoInfoResp *)malloc(sizeof(HsvcAvGetPhotoInfoResp));
	if (!resp) {
		pthread_mutex_unlock(&g_avMtx);
		return NULL;
	}
	memset(resp, 0, sizeof(*resp));

	resp->width = videoinfo.width;
	resp->height = videoinfo.height;
	resp->fileSize = hcplayer_get_filesize(avSession->player);
	resp->datetime = avSession->stat_buf.st_mtime;
	pthread_mutex_unlock(&g_avMtx);
	return resp;
}

static HsvcAvGetPhotoMetaInfoResp *AVGetPhotoMetaInfo(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return NULL;

	pthread_mutex_lock(&g_avMtx);
	HsvcAvGetPhotoMetaInfoResp *resp = malloc(sizeof(*resp));
	if (!resp) {
		pthread_mutex_unlock(&g_avMtx);
		return NULL;
	}
	memset(resp, 0, sizeof(*resp));
	HCPlayerMediaInfo mediaInfo = {0};
	if (!hcplayer_get_media_info(avSession->player, &mediaInfo)) {
		if (mediaInfo.datetime)
			snprintf(resp->datetime, sizeof(resp->datetime), "%s", mediaInfo.datetime);
		if (mediaInfo.orientation)
			snprintf(resp->orientation, sizeof(resp->orientation), "%s", mediaInfo.orientation);
		if (mediaInfo.gpslatitude)
			snprintf(resp->gpslatitude, sizeof(resp->gpslatitude), "%s", mediaInfo.gpslatitude);
		if (mediaInfo.make)
			snprintf(resp->make, sizeof(resp->make), "%s", mediaInfo.make);
	}
	pthread_mutex_unlock(&g_avMtx);
	return resp;
}

static HsvcAvGetAttachmentResp *AVGetAttachment(int32_t sessionId)
{
	HsvcAvGetAttachmentResp *resp = NULL;
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || avSession->player == NULL)
		return NULL;

	pthread_mutex_lock(&g_avMtx);
	HCPlayerMediaInfo mediaInfo = {0};
	if (!hcplayer_get_media_info(avSession->player, &mediaInfo) &&
		mediaInfo.mjpg && mediaInfo.mjpg_size > 0) {
		int mjpgSize = mediaInfo.mjpg_size;
		resp = malloc(sizeof(*resp) + mjpgSize);
		if (!resp) {
			pthread_mutex_unlock(&g_avMtx);
			return NULL;
		}
		resp->mjpgSize = mjpgSize;
		memcpy(resp->mjpg, mediaInfo.mjpg, mjpgSize);
	}
	pthread_mutex_unlock(&g_avMtx);
	return resp;
}

static int UnMapTranscodeMode(int mode)
{
	const int transcodeModeMap[] = {
		[AV_TRANSCODE_MODE_FIT] = IMG_TRANSCODE_MODE_FIT,
		[AV_TRANSCODE_MODE_CENTER] = IMG_TRANSCODE_MODE_CENTER,
		[AV_TRANSCODE_MODE_STRETCH] = IMG_TRANSCODE_MODE_STRETCH,
	};
	return mode <= AV_TRANSCODE_MODE_STRETCH ? transcodeModeMap[mode] : IMG_TRANSCODE_MODE_CENTER;
}

static int UnMapTranscodeFormat(int format)
{
	const int transcodeFormatMap[] = {
		[AV_TRANSCODE_FORMAT_JPG] = IMG_TRANSCODE_JPG,
		[AV_TRANSCODE_FORMAT_BGRA] = IMG_TRANSCODE_BGRA,
		[AV_TRANSCODE_FORMAT_YUV420P] = IMG_TRANSCODE_YUV420P,
		[AV_TRANSCODE_FORMAT_YUV_Y_ONLY] = IMG_TRANSCODE_YUV_Y_ONLY,
	};
	return format <= AV_TRANSCODE_FORMAT_YUV_Y_ONLY ? transcodeFormatMap[format] : IMG_TRANSCODE_BGRA;
}

static int TranscodeInterrupt(void *param)
{
	AVSession *avSession = (AVSession *)param;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive && avSession->photoPlayerInitialized) {
		/* A swipe waits for the current JPEG decode. Aborting it makes the
		 * hardware report a decode error and the same photo is decoded again. */
		if (avSession->photoSwipeInteractive ||
		    hsvc_av_photo_player_swipe_interactive(&avSession->photoPlayer))
			return 0;
		if (hsvc_av_photo_player_should_interrupt_decode(&avSession->photoPlayer))
			return 1;
		if (avSession->photoThreadRunning && avSession->photoThreadStop &&
		    !hsvc_av_photo_player_decode_is_preload(&avSession->photoPlayer))
			return 1;
		if (hsvc_av_photo_player_decode_is_preload(&avSession->photoPlayer))
			return 0;
	}
#endif
	if (avSession->transcodeThreadStop)
		return 1;
	else
		return 0;
}

static int Transcode(AVSession *avSession, HCPlayerTranscodeArgs *args, HsvcAvTranscodeReq *req)
{
	memset(args, 0, sizeof(*args));
	if (req->uri[0] != '\0') {
		args->url = (char *)req->uri;
	} else if (req->readData && req->readSize > 0) {
		/* Transcode from memory buffer */
		args->url = NULL;
		args->read_data = (void *)req->readData;
		args->read_size = (int)req->readSize;
	} else {
		/* Invalid input */
		return -EINVAL;
	}
	args->render_width = req->width;
	args->render_height = req->height;
	if (req->explicit_start_time != 0.0)
		args->start_time = req->explicit_start_time;
	else
		args->start_time = (double)req->timePos * 1000.0;
	args->transcode_mode = UnMapTranscodeMode(req->mode);
	args->transcode_format = UnMapTranscodeFormat(req->format);
	args->interrupt_cb = TranscodeInterrupt;
	args->opaque = (void *)avSession;
	args->out = NULL;
	if (avSession->transcodeThreadRunning)
		pthread_mutex_lock(&avSession->transcodeMtx);
	int ret = hcplayer_pic_transcode2(args);
	if (avSession->transcodeThreadRunning)
		pthread_mutex_unlock(&avSession->transcodeMtx);
	return ret;
}

static HsvcAvTranscodeResp *AVTranscodeSync(int32_t sessionId, HsvcAvTranscodeReq *req)
{
	HsvcAvTranscodeResp *resp = NULL;
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return NULL;

	pthread_mutex_lock(&g_avMtx);
	HCPlayerTranscodeArgs args;
	int ret = Transcode(avSession, &args, req);
	pthread_mutex_unlock(&g_avMtx);

	if (!ret && args.out) {
		resp = malloc(sizeof(*resp) + args.out_size);
		if (resp) {
			resp->opaque = req->opaque;
			resp->width = args.out_width;
			resp->height = args.out_height;
			resp->size = args.out_size;
			//resp->exifRotate = req->mode == AV_TRANSCODE_MODE_CENTER ? ROTATE_TYPE_0 : args.out_rotate_type;
			//resp->exifMirror = req->mode == AV_TRANSCODE_MODE_CENTER ? 0 : args.out_mirror_type;
			memcpy(resp->data, args.out, args.out_size);
		}
	}

	if (args.out)
		free(args.out);

	return resp;
}

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
typedef struct {
	AVSession *avSession;
	void *stream;
	int outWidth;
	int outHeight;
	int outPitch;
	int dstWidth;
	int dstHeight;
	HsvcPhotoDisplayMode displayMode;
	rotate_type_e exifRotate;
	mirror_type_e exifMirror;
	bool decoderHandledCropOrient;
} AVPhotoPipelineStream;

static HsvcPhotoDisplayMode AVPhotoPipelineDisplayModeFromPlayer(const AVSession *avSession)
{
	switch (avSession->initArgs.img_dis_mode) {
	case IMG_DIS_FULLSCREEN:
		return HSVC_PHOTO_DIS_MODE_FULLSCREEN;
	case IMG_DIS_SCALE:
		return HSVC_PHOTO_DIS_MODE_SCALE;
	case IMG_DIS_REALSIZE:
		return HSVC_PHOTO_DIS_MODE_REALSIZE;
	case IMG_DIS_AUTO:
		return HSVC_PHOTO_DIS_MODE_AUTO;
	case IMG_DIS_CROP:
		return HSVC_PHOTO_DIS_MODE_CROP;
	case IMG_DIS_REALSIZE_BG:
		return HSVC_PHOTO_DIS_MODE_REALSIZE_BG;
	default:
		return HSVC_PHOTO_DIS_MODE_AUTO;
	}
}

static HCPicDecMode AVPhotoPipelineDecodeMode(HsvcPhotoDisplayMode displayMode)
{
	return displayMode == HSVC_PHOTO_DIS_MODE_CROP ? HC_PIC_DEC_MODE_CROP : HC_PIC_DEC_MODE_FIT;
}

static rotate_type_e AVPhotoPipelineExifRotateToCorrection(rotate_type_e rotate, mirror_type_e mirror)
{
	/*
	 * EXIF rotate and GE rotate use opposite 90/270 semantics. Keep the EXIF
	 * value in the photo pipeline's logical rotate space; the GE wrapper maps
	 * logical 90/270 to the hardware blit flags later.
	 */
	int normalized = rotate < 0 ? 0 : (int)rotate % ROTATE_TYPE_NUM;
	(void)mirror;
	return (rotate_type_e)normalized;
}

static void AVPhotoPipelineDecodedSurfaceFree(void *opaque, HsvcAvPhotoSurface *surface)
{
	(void)opaque;
	hsvc_av_photo_surface_free(surface);
}

static int AVPhotoPipelineNormalizeFrameDurationMs(int duration)
{
	if (duration > 10000)
		return duration / 1000;
	return duration;
}

static rotate_type_e AVPhotoPipelineRenderRotateType(AVSession *avSession)
{
	int rotate = hsvc_av_photo_player_get_render_rotate_type(&avSession->photoPlayer);
	int mirror = hsvc_av_photo_player_get_mirror_type(&avSession->photoPlayer);

	/*
	 * DisplayMgr may express mirrored portrait output as an equivalent
	 * rotate+mirror pair (for example rotate=3 -> rotate=1, mirror=1).
	 * The photo pipeline applies mirror itself, so use the logical rotate
	 * before that mirror decomposition.
	 */
	rotate %= ROTATE_TYPE_NUM;
	if (rotate < 0)
		rotate += ROTATE_TYPE_NUM;
	if (mirror == 1 || mirror == 2)
		rotate = (ROTATE_TYPE_NUM - rotate) % ROTATE_TYPE_NUM;
	return (rotate_type_e)rotate;
}

static bool AVPhotoPipelineRotateSwapsSize(rotate_type_e rotate)
{
	return rotate == ROTATE_TYPE_90 || rotate == ROTATE_TYPE_270;
}

static void AVPhotoPipelineResolveOutputSize(AVSession *avSession, int *width, int *height)
{
	if (!width || !height)
		return;

	dis_screen_info_t disArea = {0};
	if (GetScreenInfo(&disArea, avSession) == 0 && disArea.area.w > 0 && disArea.area.h > 0) {
		*width = disArea.area.w;
		*height = disArea.area.h;
		return;
	}

	if (avSession->initArgs.dst_area.w > 0 && avSession->initArgs.dst_area.h > 0) {
		*width = avSession->initArgs.dst_area.w;
		*height = avSession->initArgs.dst_area.h;
		return;
	}

	*width = avSession->photoPlayer.outputWidth > 0 ? avSession->photoPlayer.outputWidth : 1280;
	*height = avSession->photoPlayer.outputHeight > 0 ? avSession->photoPlayer.outputHeight : 720;
}

#ifndef HSVC_AV_PHOTO_RENDER_LONG_SIDE
#define HSVC_AV_PHOTO_RENDER_LONG_SIDE 1920
#endif

#ifndef HSVC_AV_PHOTO_RENDER_SHORT_SIDE
#define HSVC_AV_PHOTO_RENDER_SHORT_SIDE 1080
#endif

#ifndef HSVC_AV_PHOTO_LOGICAL_WIDTH
#define HSVC_AV_PHOTO_LOGICAL_WIDTH 1920
#endif

#ifndef HSVC_AV_PHOTO_LOGICAL_HEIGHT
#define HSVC_AV_PHOTO_LOGICAL_HEIGHT 1080
#endif

static int AVPhotoPipelineRoundDiv64(int64_t value, int divisor)
{
	if (divisor <= 0)
		return 0;
	if (value <= 0)
		return 1;
	return (int)((value + divisor / 2) / divisor);
}

static int AVPhotoPipelineScaleCoordinate(int value, int targetSize, int logicalSize)
{
	if (value <= 0)
		return 0;
	if (value >= logicalSize)
		return targetSize;
	return AVPhotoPipelineRoundDiv64((int64_t)value * targetSize, logicalSize);
}

static void AVPhotoPipelineMapLogicalDst(const av_area_t *logical, int targetWidth, int targetHeight,
	av_area_t *physical)
{
	if (!logical || !physical || targetWidth <= 0 || targetHeight <= 0)
		return;

	int left = AVPhotoPipelineScaleCoordinate(logical->x, targetWidth, HSVC_AV_PHOTO_LOGICAL_WIDTH);
	int top = AVPhotoPipelineScaleCoordinate(logical->y, targetHeight, HSVC_AV_PHOTO_LOGICAL_HEIGHT);
	int right = AVPhotoPipelineScaleCoordinate((int)logical->x + logical->w,
		targetWidth, HSVC_AV_PHOTO_LOGICAL_WIDTH);
	int bottom = AVPhotoPipelineScaleCoordinate((int)logical->y + logical->h,
		targetHeight, HSVC_AV_PHOTO_LOGICAL_HEIGHT);

	if (right <= left)
		right = left + 1;
	if (bottom <= top)
		bottom = top + 1;
	if (right > targetWidth)
		right = targetWidth;
	if (bottom > targetHeight)
		bottom = targetHeight;

	physical->x = (uint16_t)left;
	physical->y = (uint16_t)top;
	physical->w = (uint16_t)(right - left);
	physical->h = (uint16_t)(bottom - top);
}

static void AVPhotoPipelineScaleToSide(int width, int height, bool scaleLongSide, int *outWidth, int *outHeight)
{
	int longSide = width >= height ? width : height;
	int shortSide = width >= height ? height : width;
	int targetSide = scaleLongSide ? HSVC_AV_PHOTO_RENDER_LONG_SIDE : HSVC_AV_PHOTO_RENDER_SHORT_SIDE;

	if (!outWidth || !outHeight || width <= 0 || height <= 0 || targetSide <= 0) {
		return;
	}

	if ((scaleLongSide && longSide <= targetSide) || (!scaleLongSide && shortSide <= targetSide)) {
		*outWidth = width;
		*outHeight = height;
		return;
	}

	if (scaleLongSide) {
		if (width >= height) {
			*outWidth = targetSide;
			*outHeight = AVPhotoPipelineRoundDiv64((int64_t)height * targetSide, width);
		} else {
			*outWidth = AVPhotoPipelineRoundDiv64((int64_t)width * targetSide, height);
			*outHeight = targetSide;
		}
	} else {
		if (width >= height) {
			*outWidth = AVPhotoPipelineRoundDiv64((int64_t)width * targetSide, height);
			*outHeight = targetSide;
		} else {
			*outWidth = targetSide;
			*outHeight = AVPhotoPipelineRoundDiv64((int64_t)height * targetSide, width);
		}
	}
	if (*outWidth <= 0)
		*outWidth = 1;
	if (*outHeight <= 0)
		*outHeight = 1;
}

static void AVPhotoPipelineResolveRenderSize(int targetWidth, int targetHeight, int *renderWidth, int *renderHeight)
{
	if (!renderWidth || !renderHeight || targetWidth <= 0 || targetHeight <= 0)
		return;

	int longWidth = targetWidth;
	int longHeight = targetHeight;
	int shortWidth = targetWidth;
	int shortHeight = targetHeight;
	AVPhotoPipelineScaleToSide(targetWidth, targetHeight, true, &longWidth, &longHeight);
	AVPhotoPipelineScaleToSide(targetWidth, targetHeight, false, &shortWidth, &shortHeight);

	if ((int64_t)longWidth * longHeight >= (int64_t)shortWidth * shortHeight) {
		*renderWidth = longWidth;
		*renderHeight = longHeight;
	} else {
		*renderWidth = shortWidth;
		*renderHeight = shortHeight;
	}
}

static void AVPhotoPipelineApplyOutputRotate(AVSession *avSession, int *width, int *height)
{
	if (!width || !height)
		return;
	if (AVPhotoPipelineRotateSwapsSize(avSession->initArgs.rotate_type) && *width > *height) {
		int tmp = *width;
		*width = *height;
		*height = tmp;
	}
}

static void AVPhotoPipelineDecodeTargetSize(AVSession *avSession, HsvcPhotoDisplayMode displayMode,
	int width, int height, int *decodeWidth, int *decodeHeight)
{
	(void)displayMode;
	*decodeWidth = width;
	*decodeHeight = height;
	if (AVPhotoPipelineRotateSwapsSize(AVPhotoPipelineRenderRotateType(avSession))) {
		*decodeWidth = height;
		*decodeHeight = width;
	}
}

static int AVPhotoPipelineDivCeil64(int64_t value, int divisor)
{
	if (divisor <= 0)
		return 0;
	if (value <= 0)
		return 1;
	return (int)((value + divisor - 1) / divisor);
}

static int AVPhotoPipelineDivFloor64(int64_t value, int divisor)
{
	if (divisor <= 0)
		return 0;
	if (value <= 0)
		return 1;
	return (int)(value / divisor);
}

#ifndef HSVC_AV_PHOTO_STREAM_LAYOUT_WIDTH_ALIGN
#define HSVC_AV_PHOTO_STREAM_LAYOUT_WIDTH_ALIGN 8
#endif

#ifndef HSVC_AV_PHOTO_STREAM_LAYOUT_HEIGHT_ALIGN
#define HSVC_AV_PHOTO_STREAM_LAYOUT_HEIGHT_ALIGN 8
#endif

#ifndef HSVC_AV_PHOTO_STREAM_LAYOUT_MAX_WIDTH
#define HSVC_AV_PHOTO_STREAM_LAYOUT_MAX_WIDTH 1280
#endif

#ifndef HSVC_AV_PHOTO_STREAM_LAYOUT_MAX_HEIGHT
#define HSVC_AV_PHOTO_STREAM_LAYOUT_MAX_HEIGHT 720
#endif

#ifndef HSVC_AV_PHOTO_STREAM_LAYOUT_ASPECT_SNAP_MAX_DOWN_PIXELS
#define HSVC_AV_PHOTO_STREAM_LAYOUT_ASPECT_SNAP_MAX_DOWN_PIXELS 2
#endif

static int AVPhotoPipelineAlignUpWithin(int value, int limit, int align)
{
	if (value <= 0 || limit <= 0)
		return value;
	if (align <= 1)
		return value <= limit ? value : limit;
	int64_t aligned = ((int64_t)value + align - 1) / align * align;
	if (aligned <= limit)
		return (int)aligned;
	int roundedLimit = limit / align * align;
	if (roundedLimit > 0)
		return roundedLimit;
	return value <= limit ? value : limit;
}

static int AVPhotoPipelineGcdInt(int a, int b)
{
	if (a < 0)
		a = -a;
	if (b < 0)
		b = -b;
	while (b != 0) {
		int t = a % b;
		a = b;
		b = t;
	}
	return a > 0 ? a : 1;
}

static int AVPhotoPipelineLcmInt(int a, int b)
{
	if (a <= 0)
		return b > 0 ? b : 1;
	if (b <= 0)
		return a;
	int gcd = AVPhotoPipelineGcdInt(a, b);
	int64_t lcm = (int64_t)(a / gcd) * b;
	return lcm > INT32_MAX ? INT32_MAX : (int)lcm;
}

static int AVPhotoPipelineRatioKStep(int ratioValue, int align)
{
	if (align <= 1)
		return 1;
	return align / AVPhotoPipelineGcdInt(ratioValue, align);
}

static void AVPhotoPipelineStreamLayoutMaxSize(int targetWidth, int targetHeight, int *maxWidth, int *maxHeight)
{
	int limitWidth = HSVC_AV_PHOTO_STREAM_LAYOUT_MAX_WIDTH;
	int limitHeight = HSVC_AV_PHOTO_STREAM_LAYOUT_MAX_HEIGHT;

	if (targetWidth < targetHeight && limitWidth > limitHeight) {
		int tmp = limitWidth;
		limitWidth = limitHeight;
		limitHeight = tmp;
	}

	*maxWidth = targetWidth;
	*maxHeight = targetHeight;
	if (limitWidth > 0 && *maxWidth > limitWidth)
		*maxWidth = limitWidth;
	if (limitHeight > 0 && *maxHeight > limitHeight)
		*maxHeight = limitHeight;
	if (*maxWidth <= 0)
		*maxWidth = targetWidth;
	if (*maxHeight <= 0)
		*maxHeight = targetHeight;
}

static bool AVPhotoPipelineSnapStreamLayoutAspect(int targetWidth, int targetHeight,
	int *renderWidth, int *renderHeight)
{
	if (!renderWidth || !renderHeight || targetWidth <= 0 || targetHeight <= 0 ||
	    *renderWidth <= 0 || *renderHeight <= 0)
		return false;

	int gcd = AVPhotoPipelineGcdInt(targetWidth, targetHeight);
	int ratioW = targetWidth / gcd;
	int ratioH = targetHeight / gcd;
	if (ratioW <= 0 || ratioH <= 0)
		return false;

	int kStepW = AVPhotoPipelineRatioKStep(ratioW, HSVC_AV_PHOTO_STREAM_LAYOUT_WIDTH_ALIGN);
	int kStepH = AVPhotoPipelineRatioKStep(ratioH, HSVC_AV_PHOTO_STREAM_LAYOUT_HEIGHT_ALIGN);
	int kStep = AVPhotoPipelineLcmInt(kStepW, kStepH);
	int maxWidth = targetWidth;
	int maxHeight = targetHeight;
	AVPhotoPipelineStreamLayoutMaxSize(targetWidth, targetHeight, &maxWidth, &maxHeight);
	int maxK = maxWidth / ratioW;
	int maxKH = maxHeight / ratioH;
	if (maxKH < maxK)
		maxK = maxKH;
	maxK = maxK / kStep * kStep;
	if (maxK <= 0)
		return false;

	int needK = AVPhotoPipelineDivCeil64((int64_t)*renderWidth, ratioW);
	int needKH = AVPhotoPipelineDivCeil64((int64_t)*renderHeight, ratioH);
	if (needKH > needK)
		needK = needKH;
	int ceilK = (needK + kStep - 1) / kStep * kStep;
	if (ceilK > maxK)
		ceilK = maxK;

	int fitK = *renderWidth / ratioW;
	int fitKH = *renderHeight / ratioH;
	if (fitKH < fitK)
		fitK = fitKH;
	int floorK = fitK / kStep * kStep;
	if (floorK > maxK)
		floorK = maxK;

	int chosenK = ceilK;
	if (floorK > 0) {
		int floorW = ratioW * floorK;
		int floorH = ratioH * floorK;
		int downW = *renderWidth - floorW;
		int downH = *renderHeight - floorH;
		if (downW >= 0 && downH >= 0 &&
		    downW <= HSVC_AV_PHOTO_STREAM_LAYOUT_ASPECT_SNAP_MAX_DOWN_PIXELS &&
		    downH <= HSVC_AV_PHOTO_STREAM_LAYOUT_ASPECT_SNAP_MAX_DOWN_PIXELS) {
			chosenK = floorK;
		}
	}

	if (chosenK <= 0)
		return false;
	*renderWidth = ratioW * chosenK;
	*renderHeight = ratioH * chosenK;
	return true;
}

static bool AVPhotoPipelineUseScaledStreamLayout(const AVSession *avSession)
{
	if (avSession == NULL)
		return false;
	/*
	 * Animated streams may use a smaller layout in single-grid mode so the
	 * framebuffer can scale them to the final output. Multi-grid composition
	 * requires every active frame to match the fixed cell rectangle exactly.
	 */
	return avSession->initArgs.multi_grid.mode == HSVC_PHOTO_GRID_1;
}

static void AVPhotoPipelineResolveStreamLayoutSize(AVSession *avSession, const HCPicDecArgs *args,
	int targetWidth, int targetHeight, HsvcPhotoDisplayMode displayMode, int *layoutWidth, int *layoutHeight)
{
	if (!layoutWidth || !layoutHeight)
		return;
	*layoutWidth = targetWidth;
	*layoutHeight = targetHeight;
	if (!avSession || !args || !args->stream || targetWidth <= 0 || targetHeight <= 0 ||
	    !AVPhotoPipelineUseScaledStreamLayout(avSession))
		return;

	int srcWidth = args->src_width > 0 ? args->src_width : args->out_width;
	int srcHeight = args->src_height > 0 ? args->src_height : args->out_height;
	if (srcWidth <= 0 || srcHeight <= 0)
		return;
	if (displayMode != HSVC_PHOTO_DIS_MODE_CROP &&
	    AVPhotoPipelineRotateSwapsSize(AVPhotoPipelineRenderRotateType(avSession))) {
		int tmp = srcWidth;
		srcWidth = srcHeight;
		srcHeight = tmp;
	}

	int renderWidth = targetWidth;
	int renderHeight = targetHeight;
	if (displayMode == HSVC_PHOTO_DIS_MODE_CROP) {
		if ((int64_t)srcWidth * targetHeight >= (int64_t)srcHeight * targetWidth) {
			renderHeight = srcHeight;
			renderWidth = AVPhotoPipelineDivFloor64((int64_t)srcHeight * targetWidth, targetHeight);
		} else {
			renderWidth = srcWidth;
			renderHeight = AVPhotoPipelineDivFloor64((int64_t)srcWidth * targetHeight, targetWidth);
		}
	} else {
		if ((int64_t)srcWidth * targetHeight >= (int64_t)srcHeight * targetWidth) {
			renderWidth = srcWidth;
			renderHeight = AVPhotoPipelineDivCeil64((int64_t)srcWidth * targetHeight, targetWidth);
		} else {
			renderHeight = srcHeight;
			renderWidth = AVPhotoPipelineDivCeil64((int64_t)srcHeight * targetWidth, targetHeight);
		}
	}

	if (renderWidth <= 0 || renderHeight <= 0)
		return;
	if (renderWidth > targetWidth || renderHeight > targetHeight) {
		renderWidth = targetWidth;
		renderHeight = targetHeight;
	}
	int maxWidth = targetWidth;
	int maxHeight = targetHeight;
	AVPhotoPipelineStreamLayoutMaxSize(targetWidth, targetHeight, &maxWidth, &maxHeight);
	bool snapped = AVPhotoPipelineSnapStreamLayoutAspect(targetWidth, targetHeight,
		&renderWidth, &renderHeight);
	if (!snapped) {
		renderWidth = AVPhotoPipelineAlignUpWithin(renderWidth, maxWidth,
			HSVC_AV_PHOTO_STREAM_LAYOUT_WIDTH_ALIGN);
		renderHeight = AVPhotoPipelineAlignUpWithin(renderHeight, maxHeight,
			HSVC_AV_PHOTO_STREAM_LAYOUT_HEIGHT_ALIGN);
	}
	*layoutWidth = renderWidth;
	*layoutHeight = renderHeight;
}

static bool AVPhotoPipelineSurfaceReusable(const HsvcAvPhotoSurface *surface, int width, int height)
{
	return surface != NULL && surface->pixels != NULL && surface->width == width && surface->height == height &&
		surface->pitch >= width * 4 && surface->format == HSVC_AV_PHOTO_SURFACE_BGRA8888;
}

static int AVPhotoPipelinePrepareSurface(HsvcAvPhotoSurface *surface, int width, int height)
{
	if (AVPhotoPipelineSurfaceReusable(surface, width, height))
		return 0;
	hsvc_av_photo_surface_free(surface);
	return hsvc_av_photo_surface_alloc(surface, width, height);
}

static int AVPhotoPipelineLayoutDecodedFrame(AVSession *avSession, const HsvcAvPhotoSurface *raw,
	HsvcAvPhotoSurface *out, int width, int height, HsvcPhotoDisplayMode displayMode,
	rotate_type_e exifRotate, mirror_type_e exifMirror, bool decoderHandledCropOrient, bool srcHasAlpha)
{
	int layoutRotateType = displayMode == HSVC_PHOTO_DIS_MODE_CROP && decoderHandledCropOrient ? ROTATE_TYPE_0 :
		AVPhotoPipelineRenderRotateType(avSession);
	int layoutMirrorType = displayMode == HSVC_PHOTO_DIS_MODE_CROP && decoderHandledCropOrient ? 0 :
		avSession->initArgs.mirror_type;
	bool reusedOutput = AVPhotoPipelineSurfaceReusable(out, width, height);
	int ret = AVPhotoPipelinePrepareSurface(out, width, height);
	if (ret < 0)
		return ret;
	ret = hsvc_av_photo_surface_layout_orient_alpha_with_context(&avSession->photoPlayer.effectCtx, raw, out,
		displayMode, exifRotate, exifMirror, layoutRotateType, layoutMirrorType, srcHasAlpha);
	if (ret < 0 && !reusedOutput)
		hsvc_av_photo_surface_free(out);
	return ret;
}

static int AVPhotoPipelineStreamRead(void *stream, HsvcAvPhotoSurface *out, int *ptsMs, int *durationMs, bool *eos)
{
	AVPhotoPipelineStream *ctx = (AVPhotoPipelineStream *)stream;
	if (ctx == NULL || ctx->stream == NULL || out == NULL || eos == NULL)
		return -EINVAL;

	HCPicDecFrame frame = {0};
	int ret = hcplayer_pic_dec_read(ctx->stream, &frame);
	if (ret < 0)
		return ret;
	if (frame.eos) {
		*eos = true;
		return 0;
	}
	if (frame.data == NULL || frame.data->data == NULL) {
		if (frame.data)
			hcplayer_pic_dec_data_free(frame.data);
		return -EIO;
	}

	HsvcAvPhotoSurface raw = {
		.width = ctx->outWidth,
		.height = ctx->outHeight,
		.pitch = ctx->outPitch > 0 ? ctx->outPitch : ctx->outWidth * 4,
		.pixels = frame.data->data,
	};
	ret = AVPhotoPipelineLayoutDecodedFrame(ctx->avSession, &raw, out, ctx->dstWidth, ctx->dstHeight,
		ctx->displayMode, ctx->exifRotate, ctx->exifMirror, ctx->decoderHandledCropOrient, false);
	hcplayer_pic_dec_data_free(frame.data);
	if (ret < 0)
		return ret;
	if (ptsMs)
		*ptsMs = frame.pts_ms;
	if (durationMs)
		*durationMs = AVPhotoPipelineNormalizeFrameDurationMs(frame.duration_ms);
	*eos = false;
	return 0;
}

static void AVPhotoPipelineStreamClose(void *stream)
{
	AVPhotoPipelineStream *ctx = (AVPhotoPipelineStream *)stream;
	if (ctx == NULL)
		return;
	if (ctx->stream)
		hcplayer_pic_dec_close(ctx->stream);
	free(ctx);
}

static int AVPhotoPipelineDecodeBgra(void *opaque, const char *uri, int width, int height,
	HsvcPhotoDisplayMode displayMode, HsvcAvPhotoDecodedImage *out)
{
	AVSession *avSession = (AVSession *)opaque;
	if (avSession == NULL || uri == NULL || out == NULL)
		return -EINVAL;

	HCPicDecArgs args = {0};
	int decodeWidth = width;
	int decodeHeight = height;
	AVPhotoPipelineDecodeTargetSize(avSession, displayMode, width, height, &decodeWidth, &decodeHeight);
	args.url = (char *)uri;
	args.dst_w = decodeWidth;
	args.dst_h = decodeHeight;
	args.mode = AVPhotoPipelineDecodeMode(displayMode);
	args.rotate = displayMode == HSVC_PHOTO_DIS_MODE_CROP ?
		AVPhotoPipelineRenderRotateType(avSession) : ROTATE_TYPE_0;
	args.mirror = displayMode == HSVC_PHOTO_DIS_MODE_CROP ? avSession->initArgs.mirror_type : (mirror_type_e)0;
	args.interrupt_cb = TranscodeInterrupt;
	args.opaque = (void *)avSession;

	struct timespec t0 = {0};
	struct timespec t1 = {0};
	int64_t costUs;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	int ret = hcplayer_pic_dec(&args);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	costUs = (int64_t)(t1.tv_sec - t0.tv_sec) * 1000000LL +
		((int64_t)t1.tv_nsec - (int64_t)t0.tv_nsec) / 1000LL;
	if (costUs < 0)
		costUs = 0;
	printf("\"%s\" cost %lld ms\n", uri, (long long)(costUs / 1000));
	if (ret < 0)
		return ret;
	if (args.src_width > 0 && args.src_height > 0) {
		avSession->photoSourceWidth = args.src_width;
		avSession->photoSourceHeight = args.src_height;
	}
	int outPitch = args.out_pitch > 0 ? args.out_pitch : args.out_width * 4;
	if (args.data == NULL || args.data->data == NULL || args.out_width <= 0 || args.out_height <= 0 ||
	    outPitch < args.out_width * 4 || args.out_size < outPitch * args.out_height) {
		if (args.data)
			hcplayer_pic_dec_data_free(args.data);
		if (args.stream)
			hcplayer_pic_dec_close(args.stream);
		return -EIO;
	}

	HsvcAvPhotoSurface original = {
		.width = args.out_width,
		.height = args.out_height,
		.pitch = outPitch,
		.pixels = args.data->data,
	};

	bool decoderHandledCropOrient = displayMode == HSVC_PHOTO_DIS_MODE_CROP && args.mode == HC_PIC_DEC_MODE_CROP;
	mirror_type_e exifMirrorType = decoderHandledCropOrient ? (mirror_type_e)0 : args.exif_mirror;
	rotate_type_e exifRotateType = decoderHandledCropOrient ? ROTATE_TYPE_0 :
		AVPhotoPipelineExifRotateToCorrection(args.exif_rotate, exifMirrorType);
	int layoutWidth = width;
	int layoutHeight = height;
	AVPhotoPipelineResolveStreamLayoutSize(avSession, &args, width, height, displayMode,
		&layoutWidth, &layoutHeight);
	ret = AVPhotoPipelineLayoutDecodedFrame(avSession, &original, &out->surface, layoutWidth, layoutHeight, displayMode,
		exifRotateType, exifMirrorType, decoderHandledCropOrient, args.has_alpha);
	hcplayer_pic_dec_data_free(args.data);
	if (ret < 0) {
		if (args.stream)
			hcplayer_pic_dec_close(args.stream);
		return ret;
	}

	out->durationMs = AVPhotoPipelineNormalizeFrameDurationMs(args.duration_ms);
	out->ptsMs = args.pts_ms;
	out->surfaceFree = AVPhotoPipelineDecodedSurfaceFree;
	if (args.stream) {
		AVPhotoPipelineStream *stream = (AVPhotoPipelineStream *)calloc(1, sizeof(*stream));
		if (!stream) {
			hsvc_av_photo_surface_free(&out->surface);
			hcplayer_pic_dec_close(args.stream);
			return -ENOMEM;
		}
		stream->avSession = avSession;
		stream->stream = args.stream;
		stream->outWidth = args.out_width;
		stream->outHeight = args.out_height;
		stream->outPitch = outPitch;
		stream->dstWidth = layoutWidth;
		stream->dstHeight = layoutHeight;
		stream->displayMode = displayMode;
		stream->exifRotate = exifRotateType;
		stream->exifMirror = exifMirrorType;
		stream->decoderHandledCropOrient = decoderHandledCropOrient;
		out->stream = stream;
		out->streamRead = AVPhotoPipelineStreamRead;
		out->streamClose = AVPhotoPipelineStreamClose;
	}
	return 0;
}

static bool AVUsePhotoEffectPipeline(const AVSession *avSession)
{
	return avSession != NULL && avSession->mediaType == HSVC_AV_TYPE_PHOTO && avSession->photoPlayerInitialized;
}

static void AVPhotoPipelineFirstFrame(void *opaque)
{
	AVSession *avSession = (AVSession *)opaque;
	if (avSession == NULL || avSession->photoThreadStop)
		return;
	AVPostPlayerMsg(HCPLAYER_MSG_FIRST_VIDEO_FRAME_SHOWED, avSession->sessionId, 0);
	AVPostPlayerMsg(HCPLAYER_MSG_STATE_PLAYING, avSession->sessionId, 0);
}

static void AVPhotoPipelinePaused(void *opaque)
{
	AVSession *avSession = (AVSession *)opaque;
	if (avSession == NULL || avSession->photoThreadStop)
		return;

	avSession->rotateType = (rotate_type_e)hsvc_av_photo_player_get_rotate_type(&avSession->photoPlayer);
	avSession->isPlaying = false;
	AVPostPlayerMsg(HCPLAYER_MSG_STATE_PAUSED, avSession->sessionId, 0);
}

static bool AVPhotoPipelineShouldStop(void *opaque)
{
	AVSession *avSession = (AVSession *)opaque;
	return avSession == NULL || avSession->photoThreadStop;
}

static void AVPhotoPipelineJoinThread(AVSession *avSession)
{
	if (avSession == NULL || avSession->photoThread == 0)
		return;
	if (pthread_equal(avSession->photoThread, pthread_self()))
		return;
	avSession->photoThreadStop = true;
	hsvc_av_photo_player_resume(&avSession->photoPlayer);
	pthread_join(avSession->photoThread, NULL);
	avSession->photoThread = 0;
	avSession->photoThreadRunning = false;
	avSession->photoThreadStop = false;
}

static void *AVPhotoPipelinePlayThread(void *arg)
{
	AVSession *avSession = (AVSession *)arg;
	int32_t sessionId = avSession->sessionId;
	int ret = hsvc_av_photo_player_play(&avSession->photoPlayer);
	bool stopped = avSession->photoThreadStop;
	bool publishEos = ret == 0 && !stopped && !avSession->eosPublished;
	bool publishOpenFailed = ret < 0 && !stopped;
	avSession->isPlaying = false;
	if (ret == 0 && !stopped) {
		if (publishEos) {
			AVPostPlayerMsg(HCPLAYER_MSG_STATE_EOS, sessionId, 0);
		}
	} else if (publishOpenFailed) {
		AVPostPlayerMsg(HCPLAYER_MSG_OPEN_FILE_FAILED, sessionId, ret);
	}
	avSession->photoThreadRunning = false;
	return NULL;
}

static void AVPhotoPipelineConfigure(AVSession *avSession)
{
	int targetWidth = 0;
	int targetHeight = 0;
	int renderWidth = 0;
	int renderHeight = 0;
	AVPhotoPipelineResolveOutputSize(avSession, &targetWidth, &targetHeight);
	AVPhotoPipelineApplyOutputRotate(avSession, &targetWidth, &targetHeight);
	renderWidth = targetWidth;
	renderHeight = targetHeight;
	AVPhotoPipelineResolveRenderSize(targetWidth, targetHeight, &renderWidth, &renderHeight);
	hsvc_av_photo_player_set_output(&avSession->photoPlayer, renderWidth, renderHeight);
	hsvc_av_photo_player_set_target(&avSession->photoPlayer, targetWidth, targetHeight);
	hsvc_av_photo_player_set_hold_ms(&avSession->photoPlayer, avSession->initArgs.img_dis_hold_time);
	hsvc_av_photo_player_set_effect(&avSession->photoPlayer, avSession->effectType);
	hsvc_av_photo_player_set_display_mode(&avSession->photoPlayer,
		AVPhotoPipelineDisplayModeFromPlayer(avSession));
	hsvc_av_photo_player_set_multi_grid_mode(&avSession->photoPlayer,
		(HsvcPhotoMultiGridMode)avSession->initArgs.multi_grid.mode);
	if (!avSession->photoPlayer.zoomRectValid &&
	    avSession->initArgs.src_area.w > 0 && avSession->initArgs.src_area.h > 0 &&
	    avSession->initArgs.dst_area.w > 0 && avSession->initArgs.dst_area.h > 0) {
		av_area_t physicalDst = {0};
		AVPhotoPipelineMapLogicalDst(&avSession->initArgs.dst_area,
			targetWidth, targetHeight, &physicalDst);
		AVPhotoPipelineSetZoomRect(avSession, &avSession->initArgs.src_area,
			&avSession->initArgs.src_area, &physicalDst);
	}
}

static void AVPhotoPipelineSetOrient(AVSession *avSession)
{
	hsvc_av_photo_player_set_rotate_type(&avSession->photoPlayer, avSession->initArgs.rotate_type);
	hsvc_av_photo_player_set_mirror_type(&avSession->photoPlayer, avSession->initArgs.mirror_type);
}

static bool AVPhotoPipelineAreaValid(const av_area_t *area)
{
	return area && area->w > 0 && area->h > 0;
}

static bool AVPhotoPipelineAspectDiffers(const av_area_t *a, const av_area_t *b)
{
	if (!AVPhotoPipelineAreaValid(a) || !AVPhotoPipelineAreaValid(b))
		return false;

	int64_t lhs = (int64_t)a->w * b->h;
	int64_t rhs = (int64_t)b->w * a->h;
	int64_t diff = lhs > rhs ? lhs - rhs : rhs - lhs;
	int64_t scale = lhs > rhs ? lhs : rhs;
	return scale > 0 && diff * 50 > scale;
}

static void AVPhotoPipelineSetZoomRect(AVSession *avSession, const av_area_t *baseSrc,
	const av_area_t *src, const av_area_t *dst)
{
	if (!avSession || !AVPhotoPipelineAreaValid(baseSrc) ||
	    !AVPhotoPipelineAreaValid(src) || !AVPhotoPipelineAreaValid(dst))
		return;

	hsvc_av_photo_player_set_zoom_rect(&avSession->photoPlayer,
		baseSrc->x, baseSrc->y, baseSrc->w, baseSrc->h,
		src->x, src->y, src->w, src->h,
		dst->x, dst->y, dst->w, dst->h);
}

static bool AVPhotoPipelineAreaExpandsBase(const av_area_t *area, const av_area_t *base)
{
	if (!AVPhotoPipelineAreaValid(area))
		return false;
	if (!AVPhotoPipelineAreaValid(base))
		return true;
	return area->w > base->w || area->h > base->h;
}

static void AVPhotoPipelineApplyZoom(AVSession *avSession, const HsvcZoomInfo *zoomInfo)
{
	if (!avSession || !zoomInfo)
		return;

	av_area_t srcArea = {0};
	av_area_t dstArea = {0};
	av_area_t physicalDst = {0};
	HsvcPropertyDisArea_to_av_area(&zoomInfo->srcRect, &srcArea);
	HsvcPropertyDisArea_to_av_area(&zoomInfo->dstRect, &dstArea);

	/*
	 * Photo already letterboxes into the session window (system 4:3/16:9).
	 * SetPlayerZoom may refit that window to the player aspect (photo app
	 * used to force 16:9), which shrinks a 4:3 dst into 16:9 until the next
	 * photo remaps from initArgs. Keep the original window aspect here.
	 */
	if (AVPhotoPipelineAspectDiffers(&dstArea, &avSession->initArgs.dst_area))
		dstArea = avSession->initArgs.dst_area;

	if (AVPhotoPipelineAreaExpandsBase(&srcArea, &avSession->initArgs.src_area))
		avSession->initArgs.src_area = srcArea;
	if (AVPhotoPipelineAreaExpandsBase(&dstArea, &avSession->initArgs.dst_area))
		avSession->initArgs.dst_area = dstArea;

	int targetWidth = 0;
	int targetHeight = 0;
	AVPhotoPipelineResolveOutputSize(avSession, &targetWidth, &targetHeight);
	AVPhotoPipelineApplyOutputRotate(avSession, &targetWidth, &targetHeight);
	AVPhotoPipelineMapLogicalDst(&dstArea, targetWidth, targetHeight, &physicalDst);

	hsvc_av_photo_player_set_target(&avSession->photoPlayer, targetWidth, targetHeight);
	AVPhotoPipelineSetZoomRect(avSession, &avSession->initArgs.src_area, &srcArea, &physicalDst);
	(void)hsvc_av_photo_player_refresh_zoom(&avSession->photoPlayer);
}

static int AVPhotoPipelineCreate(AVSession *avSession, const char *uri)
{
	avSession->rotateType = avSession->initArgs.rotate_type;
	/*
	 * Player zoom is per-photo state. Do not carry the previous photo's
	 * interactive zoom rectangle into the next photo. Configure will restore
	 * the session's base window area from initArgs below.
	 */
	avSession->photoPlayer.zoomRectValid = false;
	AVPhotoPipelineSetOrient(avSession);
	AVPhotoPipelineConfigure(avSession);
	avSession->photoPipelineActive = true;
	avSession->photoSourceWidth = 0;
	avSession->photoSourceHeight = 0;
	return hsvc_av_photo_player_create(&avSession->photoPlayer, uri);
}

static int AVPhotoPipelinePlay(AVSession *avSession)
{
	AVPhotoPipelineJoinThread(avSession);
	avSession->rotateType = avSession->initArgs.rotate_type;
	AVPhotoPipelineSetOrient(avSession);
	AVPhotoPipelineConfigure(avSession);
	hsvc_av_photo_player_set_swipe_interactive(&avSession->photoPlayer, avSession->photoSwipeInteractive);
	avSession->photoSwipeInteractive = false;
	avSession->photoThreadStop = false;
	avSession->photoThreadRunning = true;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x4000);
	int ret = pthread_create(&avSession->photoThread, &attr, AVPhotoPipelinePlayThread, avSession);
	pthread_attr_destroy(&attr);
	if (ret != 0) {
		avSession->photoThread = 0;
		avSession->photoThreadRunning = false;
		printf("[photo_pipeline] play thread create failed session=%d ret=%d\n", avSession->sessionId, ret);
		return -ret;
	}
	return 0;
}

static int AVPhotoPipelineStop(AVSession *avSession, HsvcAvStopDisplayPolicy policy)
{
	AVPhotoPipelineJoinThread(avSession);
	bool releaseDisplay = policy == HSVC_AV_STOP_DISPLAY_CLOSE_VP ||
		policy == HSVC_AV_STOP_DISPLAY_FILL_BLACK;
	int ret = hsvc_av_photo_player_stop(&avSession->photoPlayer, releaseDisplay);
	avSession->rotateType = avSession->initArgs.rotate_type;
	AVPhotoPipelineSetOrient(avSession);
	if (releaseDisplay)
		avSession->photoPipelineActive = false;
	return ret;
}
#endif

static int PublishTranscodeFinishedOne(int32_t sessionId, AVTranscodeReady *r)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	HsvcAvNotifyTopic *notify = malloc(sizeof(*notify) + r->size);
	if (!notify)
		return -ENOMEM;
	notify->sessionId = sessionId;
	notify->notifyType = HSVC_AV_NOTIFY_TRANSCODE_ASYNC_FINISHED_ONE;
	notify->mediaType = HSVC_AV_TYPE_UNSPECIFIED;
	notify->transcodeResponse.opaque = r->opaque;
	notify->transcodeResponse.width = r->width;
	notify->transcodeResponse.height = r->height;
	notify->transcodeResponse.size = r->size;
	notify->transcodeResponse.exifRotate = r->exifRotate;
	notify->transcodeResponse.exifMirror = r->exifMirror;
	memcpy(notify->transcodeResponse.data, r->data, r->size);
	SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + r->size);
	return 0;
}

static void *AVTranscodeProc(void *arg)
{
	AVSession *avSession = (AVSession *)arg;

	while (!avSession->transcodeThreadStop) {
		pthread_mutex_lock(&avSession->transcodeListMtx);
		if (hlist_empty(&avSession->transcodePendList)) {
			pthread_cond_wait(&avSession->transcodeCond, &avSession->transcodeListMtx);
			pthread_mutex_unlock(&avSession->transcodeListMtx);
			continue;
		}

		/* Peek one pending request */
		if (avSession->transcodeNext == (AVTranscodePend *)&avSession->transcodePendList)
			avSession->transcodeNext =
				hlist_first_entry(&avSession->transcodePendList, AVTranscodePend, list);
		avSession->transcodeProcessing = avSession->transcodeNext;
		avSession->transcodeNext = hlist_next_entry(avSession->transcodeNext, list);
		hlist_del(&avSession->transcodeProcessing->list);

		AVTranscodeFail *fail;
		AVTranscodeFail *foundInFail = NULL;
		hlist_for_each_entry(fail, &avSession->transcodeFailList, list)
		{
			if (avSession->transcodeProcessing->hash == fail->hash) {
				foundInFail = fail;
				break;
			}
		}

		if (foundInFail) {
			free(avSession->transcodeProcessing);
			avSession->transcodeProcessing = NULL;
			pthread_mutex_unlock(&avSession->transcodeListMtx);
			continue;
		}

		/* Drop too old pending requests */
		if ((avSession->latestOrder - avSession->transcodeProcessing->order) > avSession->transcodeQueueSize) {
			free(avSession->transcodeProcessing);
			avSession->transcodeProcessing = NULL;
			pthread_mutex_unlock(&avSession->transcodeListMtx);
			continue;
		}
		pthread_mutex_unlock(&avSession->transcodeListMtx);

		/* Trandcode */
		HCPlayerTranscodeArgs args;
		int ret = Transcode(avSession, &args, &avSession->transcodeProcessing->req);

		/* Publish and append to ready queue */
		pthread_mutex_lock(&avSession->transcodeListMtx);
		AVTranscodeReady *ready = malloc(sizeof(*ready));
		if (!ready || ret || !args.out) {
			if (args.out)
				free(args.out);
			if (ret || !args.out) {
				AVTranscodeFail *fail = malloc(sizeof(*fail));
				if (fail) {
					fail->hash = avSession->transcodeProcessing->hash;
					hlist_add_tail(&fail->list, &avSession->transcodeFailList);
				}
			}
			free(avSession->transcodeProcessing);
			avSession->transcodeProcessing = NULL;
			pthread_mutex_unlock(&avSession->transcodeListMtx);
			usleep(5000);
			continue;
		}
		ready->order = avSession->transcodeProcessing->order;
		ready->hash = avSession->transcodeProcessing->hash;
		ready->opaque = avSession->transcodeProcessing->req.opaque;
		ready->width = args.out_width;
		ready->height = args.out_height;
		ready->size = args.out_size;
		//ready->exifRotate = avSession->transcodeProcessing->req.mode == AV_TRANSCODE_MODE_CENTER ?  ROTATE_TYPE_0 : args.out_rotate_type;
		//ready->exifMirror = avSession->transcodeProcessing->req.mode == AV_TRANSCODE_MODE_CENTER ?  0 : args.out_mirror_type;
		ready->data = args.out;
		hlist_add_tail(&ready->list, &avSession->transcodeReadyList);
		free(avSession->transcodeProcessing);
		avSession->transcodeProcessing = NULL;
		PublishTranscodeFinishedOne(avSession->sessionId, ready);

		/* Drop too old ready requests */
		AVTranscodeReady *r, *n;
		hlist_for_each_entry_safe(r, n, &avSession->transcodeReadyList, list)
		{
			if ((avSession->latestOrder - r->order) > avSession->transcodeQueueSize) {
				hlist_del(&r->list);
				if (r->data)
					free(r->data);
				free(r);
			}
		}
		pthread_mutex_unlock(&avSession->transcodeListMtx);
		usleep(5000);
	}
}

static unsigned int GetOrder(void)
{
	static unsigned int order = 0;
	return order++;
}

static unsigned int BKDRHash(char *str, unsigned int hash)
{
	unsigned int seed = 131; // 31 131 1313 13131 131313 etc..
	while (*str)
		hash = hash * seed + (*str++);
	return (hash & 0x7FFFFFFF);
}

static void AVInitTranscodeThread(AVSession *avSession)
{
	pthread_attr_t attr;
	avSession->transcodeThreadRunning = 1;
	avSession->transcodeQueueSize = CONFIG_HSVC_AV_TRANSCODE_ASYNC_QUEUE_SIZE;
	INIT_HLIST_HEAD(&avSession->transcodeFailList);
	INIT_HLIST_HEAD(&avSession->transcodePendList);
	INIT_HLIST_HEAD(&avSession->transcodeReadyList);
	avSession->transcodeNext = (AVTranscodePend *)&avSession->transcodePendList;
	pthread_mutex_init(&avSession->transcodeListMtx, NULL);
	pthread_cond_init(&avSession->transcodeCond, NULL);
	pthread_mutex_init(&avSession->transcodeMtx, NULL);
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_create(&avSession->transcodeThread, &attr, AVTranscodeProc, avSession);
	pthread_attr_destroy(&attr);
}

static int AVTranscodeAsyncLocked(AVSession *avSession, HsvcAvTranscodeReq *req, int reorder)
{
	unsigned int hash = BKDRHash(req->uri, 0);

	if (avSession->transcodeProcessing && hash == avSession->transcodeProcessing->hash) {
		avSession->latestOrder = avSession->transcodeProcessing->order = GetOrder();
		return 0;
	}

	AVTranscodePend *pend;
	AVTranscodePend *foundInPend = NULL;
	hlist_for_each_entry(pend, &avSession->transcodePendList, list)
	{
		if (hash == pend->hash) {
			foundInPend = pend;
			break;
		}
	}

	if (foundInPend) {
		if (reorder)
			avSession->transcodeNext = foundInPend;
		avSession->latestOrder = foundInPend->order = GetOrder();
		return 0;
	}

	AVTranscodeReady *ready;
	AVTranscodeReady *foundInReady = NULL;
	hlist_for_each_entry(ready, &avSession->transcodeReadyList, list)
	{
		if (hash == ready->hash) {
			foundInReady = ready;
			break;
		}
	}

	if (foundInReady) {
		if (reorder) {
			unsigned int prevOrder = 0xffffffff;
			foundInPend = NULL;
			hlist_for_each_entry(pend, &avSession->transcodePendList, list)
			{
				if (pend->order > foundInReady->order && pend->order < prevOrder) {
					foundInPend = pend;
					prevOrder = pend->order;
				}
			}
			if (foundInPend)
				avSession->transcodeNext = foundInPend;
		}
		return PublishTranscodeFinishedOne(avSession->sessionId, foundInReady);
	}

	AVTranscodePend *newPend = malloc(sizeof(*newPend));
	if (!newPend)
		return -ENOMEM;
	newPend->req = *req;
	newPend->hash = hash;
	newPend->order = avSession->latestOrder = GetOrder();
	if (reorder)
		avSession->transcodeNext = newPend;
	hlist_add_tail(&newPend->list, &avSession->transcodePendList);
	pthread_cond_signal(&avSession->transcodeCond);

	return 0;
}

static int AVTranscodeAsync(int32_t sessionId, HsvcAvTranscodeReq *req, int reorder)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

	pthread_mutex_lock(&g_avMtx);
	if (!avSession->transcodeThreadRunning)
		AVInitTranscodeThread(avSession);
	pthread_mutex_lock(&avSession->transcodeListMtx);
	int ret = AVTranscodeAsyncLocked(avSession, req, reorder);
	pthread_mutex_unlock(&avSession->transcodeListMtx);
	pthread_mutex_unlock(&g_avMtx);
	return ret;
}

static int AVTranscodeAsyncSetQueueSize(int32_t sessionId, int size)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
	avSession->transcodeQueueSize = (unsigned int)size;
	return 0;
}

static int AVTranscodeAsyncCancel(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
	if (!avSession->transcodeThreadRunning)
		return 0;
	/* Interrupt only the current hcplayer_pic_transcode2() call without
	 * destroying the thread or clearing the queues. */
	avSession->transcodeThreadStop = 1;
	pthread_mutex_lock(&avSession->transcodeMtx);
	pthread_mutex_unlock(&avSession->transcodeMtx);
	avSession->transcodeThreadStop = 0;
	return 0;
}

static int AVTranscodeAsyncStop(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
	AVTerminateTranscode(avSession);
	return 0;
}

static img_dis_mode_e UnMapImageDisMode(HsvcPhotoDisplayMode e)
{
	const img_dis_mode_e imageDisModeMap[] = {
		[HSVC_PHOTO_DIS_MODE_FULLSCREEN] = IMG_DIS_FULLSCREEN,
		[HSVC_PHOTO_DIS_MODE_SCALE] = IMG_DIS_SCALE,
		[HSVC_PHOTO_DIS_MODE_REALSIZE] = IMG_DIS_REALSIZE,
		[HSVC_PHOTO_DIS_MODE_AUTO] = IMG_DIS_AUTO,
		[HSVC_PHOTO_DIS_MODE_CROP] = IMG_DIS_CROP,
		[HSVC_PHOTO_DIS_MODE_REALSIZE_BG] = IMG_DIS_REALSIZE_BG,
	};
	return e <= HSVC_PHOTO_DIS_MODE_REALSIZE_BG ? imageDisModeMap[e] : IMG_DIS_FULLSCREEN;
}

static int AVSetEffect(int32_t sessionId, int32_t effectType)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
	avSession->effectType = effectType;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPlayerInitialized)
		hsvc_av_photo_player_set_effect(&avSession->photoPlayer, (HsvcPhotoEffectType)effectType);
#endif
	return 0;
}

static int AVSetPhotoSwipe(int32_t sessionId, void *data)
{
	int cmd = HSVC_AV_PHOTO_SWIPE_UNPACK_CMD(data);
	int arg = HSVC_AV_PHOTO_SWIPE_UNPACK_ARG(data);
	AVSession *avSession = GetAVSession(sessionId);

	if (avSession == NULL)
		return -EINVAL;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (cmd == HSVC_AV_PHOTO_SWIPE_CMD_INTERACTIVE) {
		avSession->photoSwipeInteractive = arg != 0;
		if (avSession->photoPlayerInitialized)
			return hsvc_av_photo_player_set_swipe_interactive(&avSession->photoPlayer, arg != 0);
		return 0;
	}
	if (!avSession->photoPlayerInitialized)
		return -EINVAL;
	switch (cmd) {
	case HSVC_AV_PHOTO_SWIPE_CMD_PROGRESS:
		return hsvc_av_photo_player_set_swipe_progress(&avSession->photoPlayer, arg);
	case HSVC_AV_PHOTO_SWIPE_CMD_FINISH:
		return hsvc_av_photo_player_finish_swipe(&avSession->photoPlayer, arg != 0);
	default:
		return -EINVAL;
	}
#else
	(void)cmd;
	(void)arg;
	return -EINVAL;
#endif
}

static int AVSetPhotoNeighbors(int32_t sessionId, HsvcAvSetPhotoNeighborsReq *req)
{
	AVSession *avSession = GetAVSession(sessionId);
	const char *prevUri = NULL;
	const char *nextUri = NULL;

	if (avSession == NULL)
		return -EINVAL;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (!avSession->photoPlayerInitialized)
		return 0;
	if (req) {
		if (req->offsetPrev)
			prevUri = (const char *)req + req->offsetPrev;
		if (req->offsetNext)
			nextUri = (const char *)req + req->offsetNext;
	}
	return hsvc_av_photo_player_set_neighbors(&avSession->photoPlayer, prevUri, nextUri);
#else
	(void)req;
	return -EINVAL;
#endif
}

static int AVPhotoForegroundDecoding(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);

	if (avSession == NULL)
		return -EINVAL;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (!avSession->photoPlayerInitialized)
		return 0;
	return hsvc_av_photo_player_foreground_decoding(&avSession->photoPlayer) ? 1 : 0;
#else
	return 0;
#endif
}

static int AVSetDisplayMode(int32_t sessionId, int32_t disMode)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
	avSession->initArgs.img_dis_mode = UnMapImageDisMode(disMode);
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPlayerInitialized)
		hsvc_av_photo_player_set_display_mode(&avSession->photoPlayer, (HsvcPhotoDisplayMode)disMode);
#endif
	return 0;
}

static int AVSetMultiGridMode(int32_t sessionId, int32_t gridmode)
{
	int grid_num = 0;
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
	avSession->initArgs.multi_grid.mode = gridmode;
	switch (gridmode) {
		case 0:
			grid_num = 1;
		break;
		case 1:
			grid_num = 2;
		break;
		case 2:
			grid_num = 3;
		break;
		case 3:
			grid_num = 4;
		break;
		case 4:
			grid_num = 9;
		break;
		}

	if (avSession->initArgs.multi_grid.mode && avSession->initArgs.img_effect.mode == IMG_SHOW_NULL) {
		avSession->initArgs.img_effect.mode = IMG_SHOW_NORMAL;
	}
	for (int i = 0; i < grid_num; i++) {
		memcpy(&avSession->initArgs.multi_grid.block[i], &avSession->initArgs.img_effect, sizeof(image_effect_t));
	}
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPlayerInitialized)
		hsvc_av_photo_player_set_multi_grid_mode(&avSession->photoPlayer, (HsvcPhotoMultiGridMode)gridmode);
#endif
	return 0;
}

static int AVSetPlayerArgs(int32_t sessionId, const HsvcAvSetPlayerArgsReq *req)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL || req == NULL)
		return -EINVAL;
	SetAVSessionArgs(avSession, req);
	return 0;
}

static int MediaPicBackup(AVSession *avSession)
{
	int ret = -1;
	int distype = (int)avSession->initArgs.dis_type;// DIS_TYPE_HD;
	int fd;
	fd = open("/dev/dis", O_WRONLY);
	if (fd < 0) {
		return -1;
	}
	ret = ioctl(fd, DIS_BACKUP_MP, distype);
	close(fd);
	if (ret >= 0) {
		g_backupState.valid = true;
		g_backupState.disType = avSession->initArgs.dis_type;
		g_backupState.disLayer = avSession->initArgs.dis_layer;
		g_backupState.ownerSessionId = avSession->sessionId;
	}
	return ret;
}

static int MediaPicBackupFreeCurrent(void)
{
	if (!g_backupState.valid)
		return 0;

	int distype = (int)g_backupState.disType;
	int fd;
	fd = open("/dev/dis", O_WRONLY);
	if (fd < 0) {
		return -1;
	}
	ioctl(fd, DIS_FREE_BACKUP_MP, distype);
	close(fd);
	g_backupState.valid = false;
	g_backupState.ownerSessionId = INVALID_SESSION_ID;
	return 0;
}

static bool MediaPicBackupOwnedBy(int32_t sessionId)
{
	return g_backupState.valid && g_backupState.ownerSessionId == sessionId;
}

static int DisShowOnOff(bool on_off, AVSession *avSession)
{
	int fd = -1;
	struct dis_win_onoff winon = {0};

	fd = open("/dev/dis", O_WRONLY);
	if (fd < 0) {
		return -1;
	}

	winon.distype = avSession->initArgs.dis_type;
	winon.layer = avSession->initArgs.dis_layer;
	winon.on = on_off ? 1 : 0;

	ioctl(fd, DIS_SET_WIN_ONOFF, &winon);
	close(fd);

	return 0;
}

static int PicEffectEnable(bool enable)
{
	int vidsink_fd;

	vidsink_fd = open("/dev/vidsink", O_WRONLY);
	if (vidsink_fd < 0) {
		return -1;
	}

	if (enable) {
		ioctl(vidsink_fd, VIDSINK_ENABLE_IMG_EFFECT, 0);
	} else {
		ioctl(vidsink_fd, VIDSINK_DISABLE_IMG_EFFECT, 0);
	}

	if (vidsink_fd >= 0)
		close(vidsink_fd);

	return 0;
}

static inline void PicBackup(AVSession *avSession)
{
	if (MediaPicBackup(avSession) < 0)
		DisShowOnOff(false, avSession);
}

static HsvcAvStopDisplayPolicy ResolveStopDisplayPolicy(const AVSession *avSession, const HsvcAvStopReq *args)
{
	if (args && args->displayPolicy != HSVC_AV_STOP_DISPLAY_DEFAULT)
		return args->displayPolicy;

	if (avSession->displayPolicy != HSVC_AV_STOP_DISPLAY_DEFAULT)
		return avSession->displayPolicy;

	if (avSession->initArgs.disable_video)
		return HSVC_AV_STOP_DISPLAY_NONE;

	if (avSession->mediaType == HSVC_AV_TYPE_MUSIC &&
	    !avSession->initArgs.play_attached_file)
		return HSVC_AV_STOP_DISPLAY_NONE;

	int closeVp = args ? args->closeVp : avSession->closeVp;
	int fillBlack = args ? args->fillBlack : avSession->fillBlack;

	if (fillBlack)
		return HSVC_AV_STOP_DISPLAY_FILL_BLACK;
	if (closeVp)
		return HSVC_AV_STOP_DISPLAY_CLOSE_VP;

	/*
	 * Legacy compatibility:
	 * closeVp == 0 used to fall through to PicBackup() for video/photo sessions.
	 */
	return HSVC_AV_STOP_DISPLAY_KEEP_LAST;
}

static void ResolveStop2Args(HsvcAvStopDisplayPolicy policy, int *closeVp, int *fillBlack)
{
	switch (policy) {
	case HSVC_AV_STOP_DISPLAY_CLOSE_VP:
		*closeVp = 1;
		*fillBlack = 0;
		break;
	case HSVC_AV_STOP_DISPLAY_KEEP_LAST:
		*closeVp = 0;
		*fillBlack = 0;
		break;
	case HSVC_AV_STOP_DISPLAY_FILL_BLACK:
		*closeVp = 1;
		*fillBlack = 1;
		break;
	case HSVC_AV_STOP_DISPLAY_NONE:
	case HSVC_AV_STOP_DISPLAY_DEFAULT:
	default:
		*closeVp = 0;
		*fillBlack = 0;
		break;
	}
}

static void StopPresentation(AVSession *avSession, HsvcAvStopDisplayPolicy policy)
{
	switch (policy) {
	case HSVC_AV_STOP_DISPLAY_CLOSE_VP:
	case HSVC_AV_STOP_DISPLAY_FILL_BLACK:
		MediaPicBackupFreeCurrent();
		PicEffectEnable(false);
		break;
	case HSVC_AV_STOP_DISPLAY_KEEP_LAST:
		PicBackup(avSession);
		break;
	case HSVC_AV_STOP_DISPLAY_NONE:
	case HSVC_AV_STOP_DISPLAY_DEFAULT:
	default:
		break;
	}
}

static inline rotate_type_e ClockwiseRotate(rotate_type_e prev)
{
	switch (prev) {
	case ROTATE_TYPE_0:
		return ROTATE_TYPE_90;
		break;
	case ROTATE_TYPE_90:
		return ROTATE_TYPE_180;
		break;
	case ROTATE_TYPE_180:
		return ROTATE_TYPE_270;
		break;
	case ROTATE_TYPE_270:
		return ROTATE_TYPE_0;
		break;
	}
	return ROTATE_TYPE_0;
}

static inline rotate_type_e AntiClockwiseRotate(rotate_type_e prev)
{
	switch (prev) {
	case ROTATE_TYPE_0:
		return ROTATE_TYPE_270;
		break;
	case ROTATE_TYPE_90:
		return ROTATE_TYPE_0;
		break;
	case ROTATE_TYPE_180:
		return ROTATE_TYPE_90;
		break;
	case ROTATE_TYPE_270:
		return ROTATE_TYPE_180;
		break;
	}
	return ROTATE_TYPE_0;
}

static inline rotate_type_e CalculateRotateTypeDiff(rotate_type_e init, rotate_type_e cur)
{
	return (rotate_type_e)(cur + ROTATE_TYPE_NUM - init) % ROTATE_TYPE_NUM;
}

static int AVPhotoRotateClockwise(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive) {
		int ret = hsvc_av_photo_player_rotate_clockwise(&avSession->photoPlayer);
		if (ret == 0)
			avSession->rotateType = (rotate_type_e)hsvc_av_photo_player_get_rotate_type(&avSession->photoPlayer);
		return ret;
	}
#endif

	if (avSession->player == NULL)
		return -EINVAL;
	pthread_mutex_lock(&g_avMtx);
	PicBackup(avSession);
	avSession->rotateType = ClockwiseRotate(avSession->rotateType);
	int ret = hcplayer_change_rotate_type(avSession->player, avSession->rotateType);
	pthread_mutex_unlock(&g_avMtx);
	return ret;
}

static int AVPhotoRotateAnticlockwise(int32_t sessionId)
{
	AVSession *avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;

#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive) {
		int ret = hsvc_av_photo_player_rotate_anticlockwise(&avSession->photoPlayer);
		if (ret == 0)
			avSession->rotateType = (rotate_type_e)hsvc_av_photo_player_get_rotate_type(&avSession->photoPlayer);
		return ret;
	}
#endif

	if (avSession->player == NULL)
		return -EINVAL;
	pthread_mutex_lock(&g_avMtx);
	PicBackup(avSession);
	avSession->rotateType = AntiClockwiseRotate(avSession->rotateType);
	int ret = hcplayer_change_rotate_type(avSession->player, avSession->rotateType);
	pthread_mutex_unlock(&g_avMtx);
	return ret;
}

static int GetScreenInfo(dis_screen_info_t *dis_area, AVSession *avSession)
{
	int fd;
	fd = open("/dev/dis", O_WRONLY);
	if (fd < 0) {
		return -1;
	}
	dis_area->distype = avSession->initArgs.dis_type;
	ioctl(fd, DIS_GET_SCREEN_INFO, dis_area);
	close(fd);
	return 0;
}

static inline HsvcAvRotateType MapRotateType(rotate_type_e rot)
{
	const int rotateMap[] = {
		[ROTATE_TYPE_0] = HSVC_AV_ROTATE_TYPE_0,
		[ROTATE_TYPE_90] = HSVC_AV_ROTATE_TYPE_90,
		[ROTATE_TYPE_180] = HSVC_AV_ROTATE_TYPE_180,
		[ROTATE_TYPE_270] = HSVC_AV_ROTATE_TYPE_270,
	};
	return rot <= ROTATE_TYPE_270 ? rotateMap[rot] : HSVC_AV_ROTATE_TYPE_0;
}

static inline HsvcAvSyncType MapAvSyncType(HCPlayerSyncType sync)
{
	const int syncMap[] = {
		[HCPLAYER_FREERUN] = HSVC_AV_SYNC_TYPE_FREERUN,
		[HCPLAYER_VIDEO_MASTER] = HSVC_AV_SYNC_TYPE_VIDEO_MASTER,
		[HCPLAYER_AUDIO_MASTER] = HSVC_AV_SYNC_TYPE_AUDIO_MASTER,
		[HCPLAYER_SYNC_STC] = HSVC_AV_SYNC_TYPE_SYNC_STC,
		[HCPLAYER_SYNC_STC_SLAVE] = HSVC_AV_SYNC_TYPE_SYNC_STC_SLAVE,
	};
	return sync <= HCPLAYER_SYNC_STC_SLAVE ? syncMap[sync] : HSVC_AV_SYNC_TYPE_AUDIO_MASTER;
}

static inline HCPlayerSyncType UnMapAvSyncType(HsvcAvSyncType sync)
{
	const int syncMap[] = {
		[HSVC_AV_SYNC_TYPE_FREERUN] = HCPLAYER_FREERUN,
		[HSVC_AV_SYNC_TYPE_VIDEO_MASTER] = HCPLAYER_VIDEO_MASTER,
		[HSVC_AV_SYNC_TYPE_AUDIO_MASTER] = HCPLAYER_AUDIO_MASTER,
		[HSVC_AV_SYNC_TYPE_SYNC_STC] = HCPLAYER_SYNC_STC,
		[HSVC_AV_SYNC_TYPE_SYNC_STC_SLAVE] = HCPLAYER_SYNC_STC_SLAVE,
	};
	return sync <= HSVC_AV_SYNC_TYPE_SYNC_STC_SLAVE ? syncMap[sync] : HCPLAYER_AUDIO_MASTER;
}

static int AVGetRotateType(int32_t sessionId)
{
	AVSession* avSession = GetAVSession(sessionId);
	if (avSession == NULL)
		return -EINVAL;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
	if (avSession->photoPipelineActive)
		return MapRotateType((rotate_type_e)hsvc_av_photo_player_get_rotate_type(&avSession->photoPlayer));
#endif
	return MapRotateType(avSession->rotateType);
}

static int AVSetRect(const HsvcZoomInfo *zoomInfo)
{
	vdec_dis_rect_t rect = {
		{ zoomInfo->srcRect.x, zoomInfo->srcRect.y, zoomInfo->srcRect.w, zoomInfo->srcRect.h },
		{ zoomInfo->dstRect.x, zoomInfo->dstRect.y, zoomInfo->dstRect.w, zoomInfo->dstRect.h }
	};
	void *arg;
	AVSession *item, *next;
	pthread_mutex_lock(&g_avMtx);
	hlist_for_each_entry_safe(item, next, &g_avList, list) {
		//Do not zoom aux layer!
		if (item->initArgs.dis_layer != DIS_LAYER_MAIN)
			continue;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
		if (item->photoPipelineActive) {
			AVPhotoPipelineApplyZoom(item, zoomInfo);
			continue;
		}
#endif
		if (item->player != NULL) {
			if (item->multiMode)
				arg = hcplayer_multi_get_vplayer(item->player);
			else
				arg = item->player;
			hcplayer_set_display_rect(arg, &rect);
			HsvcPropertyDisArea_to_av_area(&zoomInfo->srcRect, &item->initArgs.src_area);
			HsvcPropertyDisArea_to_av_area(&zoomInfo->dstRect, &item->initArgs.dst_area);
		}
	}
	pthread_mutex_unlock(&g_avMtx);
	return 0;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	int ret = 0;
	Response response = {.len = 0};

	(void)service;
	switch (msg->msgId) {
	case HSVC_AV_MSG_OPEN_SESSION:
		ret = AVOpenSession(sessionId, (HsvcAvSetPlayerArgsReq *)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_CREATE:
		ret = AVCreate(sessionId, (HsvcAvCreateReq *)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_CREATE_AND_PLAY:
		ret = AVCreate(sessionId, (HsvcAvCreateReq *)msg->data);
		if (ret == 0)
			ret = AVPlay(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_CREATE_LOCAL_AND_PLAY:
		ret = AVCreateLocal(sessionId, (HsvcAvCreateLocalReq *)msg->data);
		if (ret == 0)
			ret = AVPlay(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_PLAY:
		ret = AVPlay(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_STOP:
		ret = AVStop(sessionId, (HsvcAvStopReq *)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_PAUSE:
		ret = AVPause(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_RESUME:
		ret = AVResume(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_SEEK:
		ret = AVSeek(sessionId, (unsigned int)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_GET_POSITION:
		ret = AVGetPosition(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_GET_DURATION:
		ret = AVGetDuration(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_GET_AV_INFO: {
		HsvcAvGetAvInfoResp *resp;
		resp = AVGetAvInfo(sessionId);
		if (resp == NULL)
			break;
		int numOfInfo = resp->numOfVideo + resp->numOfAudio + resp->numOfSubtt;
		Response response = {.data = resp, .len = sizeof(*resp) + numOfInfo * sizeof(HsvcAvInfo)};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_AV_MSG_GET_CURRENT_VIDEO_INFO: {
		HsvcAvInfo *resp;
		resp = AVGetCurrVideoInfo(sessionId);
		if (resp == NULL)
			break;
		Response response = {.data = resp, .len = sizeof(*resp)};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_AV_MSG_GET_MUSIC_META_INFO: {
		HsvcAvGetMusicMetaInfoResp *resp;
		resp = AVGetMusicMetaInfo(sessionId);
		if (resp == NULL)
			break;
		Response response = {.data = resp, .len = sizeof(HsvcAvGetMusicMetaInfoResp)};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_AV_MSG_GET_PHOTO_META_INFO: {
		HsvcAvGetPhotoMetaInfoResp *resp;
		resp = AVGetPhotoMetaInfo(sessionId);
		if (resp == NULL)
			break;
		Response response = {.data = resp, .len = sizeof(HsvcAvGetPhotoMetaInfoResp)};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_AV_MSG_GET_ATTACHMENT: {
		HsvcAvGetAttachmentResp *resp;
		resp = AVGetAttachment(sessionId);
		if (resp == NULL)
			break;
		Response response = {.data = resp, .len = sizeof(*resp) + resp->mjpgSize};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_AV_MSG_SET_PLAY_RATE:
		ret = AVSetRate(sessionId, *(float *)&msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_SET_AUDIO_TRACK:
		ret = AVSetAudioTrack(sessionId, (int)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_SET_VIDEO_TRACK:
		ret = AVSetVideoTrack(sessionId, (int)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_SET_VIDEO_ENABLE:
		ret = AVSetVideoEnable(sessionId, (bool)(intptr_t)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_SET_SUBTT_TRACK:
		ret = AVSetSubttTrack(sessionId, (int)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_TRANSCODE_SYNC: {
		HsvcAvTranscodeResp *resp = AVTranscodeSync(sessionId, (HsvcAvTranscodeReq *)msg->data);
		if (resp == NULL)
			break;
		Response response = {.data = (void *)resp, .len = sizeof(*resp) + resp->size};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_AV_MSG_TRANSCODE_ASYNC:
		ret = AVTranscodeAsync(sessionId, (HsvcAvTranscodeReq *)msg->data, 0);
		goto send_ret;
		break;

	case HSVC_AV_MSG_TRANSCODE_ASYNC_WITH_PRIO:
		ret = AVTranscodeAsync(sessionId, (HsvcAvTranscodeReq *)msg->data, 1);
		goto send_ret;
		break;

	case HSVC_AV_MSG_TRANSCODE_ASYNC_SET_QUEUE_SIZE:
		ret = AVTranscodeAsyncSetQueueSize(sessionId, (int)msg->data);
		goto send_ret;
		break;

	case HSVC_AV_MSG_TRANSCODE_ASYNC_CANCEL:
		ret = AVTranscodeAsyncCancel(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_TRANSCODE_ASYNC_STOP:
		ret = AVTranscodeAsyncStop(sessionId);
		goto send_ret;
		break;

	case HSVC_AV_MSG_SPECTRUM_START: {
		AVSession *avSession = GetAVSession(sessionId);
		HsvcSpectrumArgs *initArgs = (HsvcSpectrumArgs *)msg->data;
		int numCol = 10, refreshInterval = 100;
		if (initArgs) {
			numCol = initArgs->numCol;
			refreshInterval = initArgs->refreshInterval;
		}
		if (avSession && avSession->isDSD)
			refreshInterval = 250;
		else if (avSession && avSession->isAPE)
			refreshInterval <<= 1;
		ret = AVSpectrumOpen(sessionId, numCol, refreshInterval);
		goto send_ret;
		break;
	}

	case HSVC_AV_MSG_SPECTRUM_STOP:
		AVSpectrumStop();
		goto send_ret;
		break;

	case HSVC_AV_MSG_SET_EFFECT:
		ret = AVSetEffect(sessionId, (int32_t)msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_SET_PHOTO_SWIPE:
		ret = AVSetPhotoSwipe(sessionId, msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_SET_PHOTO_NEIGHBORS:
		ret = AVSetPhotoNeighbors(sessionId, (HsvcAvSetPhotoNeighborsReq *)msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_GET_PHOTO_FOREGROUND_DECODING:
		ret = AVPhotoForegroundDecoding(sessionId);
		goto send_ret;
		break;
	case HSVC_AV_MSG_SET_DISPLAY_MODE:
		ret = AVSetDisplayMode(sessionId, (int32_t)msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_SET_MULTI_GRID_MODE:
		ret = AVSetMultiGridMode(sessionId, (int32_t)msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_PHOTO_CLOCKWISE:
		ret = AVPhotoRotateClockwise(sessionId);
		goto send_ret;
		break;
	case HSVC_AV_MSG_PHOTO_ANTICLOCKWISE:
		ret = AVPhotoRotateAnticlockwise(sessionId);
		goto send_ret;
		break;
	case HSVC_AV_MSG_GET_PHOTO_INFO: {
		HsvcAvGetPhotoInfoResp *resp = AVGetPhotoInfo(sessionId);
		if (resp == NULL) {
			ret = -EINVAL;
			printf("[AV] get photo info failed session=%d ret=%d\n", sessionId, ret);
			goto send_ret;
		}
		Response response = {.data = resp, .len = sizeof(*resp)};
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AV_MSG_SET_PLAYER_ARGS:
		ret = AVSetPlayerArgs(sessionId, (HsvcAvSetPlayerArgsReq *)msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_GET_PLAYER_ARGS: {
		HsvcAvSetPlayerArgsReq *resp = AVGetPlayerArgs(sessionId);
		if (resp == NULL)
			break;
		Response response = {.data = resp, .len = sizeof(*resp)};
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AV_MSG_GET_ROTATE_TYPE:
		ret = AVGetRotateType(sessionId);
		goto send_ret;
		break;
	case HSVC_AV_MSG_SET_RECT:
		ret = AVSetRect((HsvcZoomInfo *)msg->data);
		goto send_ret;
		break;
	case HSVC_AV_MSG_GET_LIST_IS_EMPTY:
		ret = hlist_empty(&g_avList);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	default:
		ret = -1;
		goto send_ret;
		break;
	}

	return TRUE;

send_ret:
	response.data = (void *)ret;
	SAMGR_SendResponse(msg, &response);
	return TRUE;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_AV_SERVICE;
}

static void DisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_MSG_SET_PLAYER_ZOOM: {
		vdec_dis_rect_t rect = {
			{ notify->zoomInfo.srcRect.x, notify->zoomInfo.srcRect.y, notify->zoomInfo.srcRect.w, notify->zoomInfo.srcRect.h },
			{ notify->zoomInfo.dstRect.x, notify->zoomInfo.dstRect.y, notify->zoomInfo.dstRect.w, notify->zoomInfo.dstRect.h }
		};
		AVSession *item, *next;

		pthread_mutex_lock(&g_avMtx);
		hlist_for_each_entry_safe(item, next, &g_avList, list) {
			//Do not zoom aux layer!
			if (item->initArgs.dis_layer != DIS_LAYER_MAIN)
				continue;
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
			if (item->photoPipelineActive) {
				AVPhotoPipelineApplyZoom(item, &notify->zoomInfo);
				continue;
			}
#endif
			if (item->player != NULL) {
				void *arg = item->player;
				if (item->multiMode)
					arg = hcplayer_multi_get_vplayer(item->player);
				hcplayer_set_display_rect(arg, &rect);
				if (item->mediaType == HSVC_AV_TYPE_VIDEO && item->isPlaying) {
				} else {
					ExecuteSetDisZoom(&notify->zoomInfo);
				}
				ExecuteSetAspect(&notify->aspectMode);
				HsvcPropertyDisArea_to_av_area(&notify->zoomInfo.srcRect, &item->initArgs.src_area);
				HsvcPropertyDisArea_to_av_area(&notify->zoomInfo.dstRect, &item->initArgs.dst_area);
			}
		}
		pthread_mutex_unlock(&g_avMtx);
		break;
	}
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		void *arg;
		AVSession *item, *next;
		pthread_mutex_lock(&g_avMtx);
		hlist_for_each_entry_safe(item, next, &g_avList, list) {
			HsvcDisplayMgrFlipParam *flipParam;
			if (DIS_TYPE_HD == item->initArgs.dis_type) {
				flipParam = &notify->flipInfo.params[0];
			} else {
				flipParam = &notify->flipInfo.params[1];
			}

			rotate_type_e newDisplayRotate = (rotate_type_e)flipParam->disRotateMode;
			rotate_type_e prevInitRotate = item->initArgs.rotate_type;
			item->displayRotateType = newDisplayRotate;
			item->initArgs.rotate_type = ComposeRotateType(item->displayRotateType, item->initRotateOffset);
			item->rotateType = (CalculateRotateTypeDiff(prevInitRotate, item->rotateType)
				+ item->initArgs.rotate_type) % ROTATE_TYPE_NUM;
			item->initArgs.mirror_type = AVMirrorFromFlipParam(flipParam);
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
			if (item->photoPipelineActive) {
				AVPhotoPipelineSetOrient(item);
				(void)hsvc_av_photo_player_refresh(&item->photoPlayer);
				continue;
			}
#endif
			if (item->multiMode)
				arg = hcplayer_multi_get_vplayer(item->player);
			else
				arg = item->player;
			hcplayer_change_rotate_mirror_type(arg, item->rotateType,
				item->initArgs.mirror_type);
		}
		pthread_mutex_unlock(&g_avMtx);
		break;
	}

	default:
		break;

	}
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	SAMGR_AddTopic(&topic);

	Topic topicDisplay = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = {.identity = INVALID_IDENTITY, .Notify = DisplayNotifyCallback};
	SAMGR_SubscribeTopic(&topicDisplay, &c1);
	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = {LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK};
	(void)service;
	return config;
}

static Service g_avService = {GetName, Initialize, MessageHandle, GetTaskConfig};

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_avService);
	hsvc_log(HSVC_LL_INFO, "Register AV Service");
}

SYSEX_SERVICE_INIT(Init);

#ifdef __HCRTOS__
#if HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
#include <kernel/lib/console.h>

static int AVPhotoEffectRandomModeCmd(int argc, char *argv[])
{
	if (argc >= 2)
		g_avPhotoEffectRandomMode = atoi(argv[1]) ? 1 : 0;
	if (!g_avPhotoEffectRandomMode && argc >= 3) {
		int seq = atoi(argv[2]);
		if (seq < 1 || seq > 98) {
			printf("[av] invalid sequential start %d, valid range: 1..98\n", seq);
			return -1;
		}
		hsvc_av_photo_effect_set_sequential_index((unsigned int)(seq - 1));
		printf("[av] photo effect sequential start=%d\n", seq);
	}
	printf("[av] photo effect random mode=%d (%s)\n", g_avPhotoEffectRandomMode,
		g_avPhotoEffectRandomMode ? "random" : "sequential");
	return 0;
}

static bool AVPhotoEffectTypeValid(int value)
{
	return value >= HSVC_PHOTO_EFFECT_SHUTTERS && value < HSVC_PHOTO_EFFECT_MAX &&
		value != HSVC_PHOTO_EFFECT_RANDOM;
}

static int AVPhotoEffectForceCmd(int argc, char *argv[])
{
	if (argc < 2) {
		printf("usage: photo_effect <0|effect_type>\n");
		printf("  0: restore random/sequential\n");
		printf("  effect_type: force HsvcPhotoEffectType enum value\n");
		return 0;
	}

	int value = atoi(argv[1]);
	if (value == 0) {
		g_avPhotoEffectForcedIndex = 0;
		printf("[av] photo effect force cleared, mode=%s\n",
			g_avPhotoEffectRandomMode ? "random" : "sequential");
		return 0;
	}
	if (!AVPhotoEffectTypeValid(value)) {
		printf("[av] invalid photo effect type %d\n", value);
		return -1;
	}

	g_avPhotoEffectForcedIndex = value;
	printf("[av] photo effect forced type=%d(%s)\n", value, hsvc_av_photo_effect_name((HsvcPhotoEffectType)value));
	return 0;
}

CONSOLE_CMD(av, NULL, NULL, CONSOLE_CMD_MODE_SELF, "av service entry")
CONSOLE_CMD(photo_effect_random, "av", AVPhotoEffectRandomModeCmd, CONSOLE_CMD_MODE_SELF,
	"set photo effect random mode: 0=sequential [start] 1=random")
CONSOLE_CMD(photo_effect, "av", AVPhotoEffectForceCmd, CONSOLE_CMD_MODE_SELF,
	"force photo effect type: 0=restore <type>=HsvcPhotoEffectType")
#endif
#endif
