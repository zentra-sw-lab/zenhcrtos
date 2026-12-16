#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <displaylink/displaylink.h>
#include <log_inner.h>

#include <hsvc_displaylink.h>

static displaylink_handle_t *g_displaylink = NULL;

static HsvcDisplayLinkState ToHsvcState(displaylink_state_t state)
{
	return (HsvcDisplayLinkState)state;
}

static HsvcDisplayLinkAudioMode ToHsvcAudioMode(displaylink_audio_mode_t mode)
{
	return (HsvcDisplayLinkAudioMode)mode;
}

static HsvcDisplayLinkCodecType ToHsvcCodec(displaylink_codec_t codec)
{
	return (HsvcDisplayLinkCodecType)codec;
}

static HsvcDisplayLinkErrorType ToHsvcError(displaylink_error_t error)
{
	return (HsvcDisplayLinkErrorType)error;
}

static HsvcDisplayLinkVdecProfile ToHsvcVdecProfile(displaylink_vdec_profile_t profile)
{
	return (HsvcDisplayLinkVdecProfile)profile;
}

static const char *DisplayLinkCreateErrorName(displaylink_error_t error)
{
	switch (error) {
	case DISPLAYLINK_ERR_NONE:
		return "none";
	case DISPLAYLINK_ERR_AUTH_FAILED:
		return "auth_failed";
	case DISPLAYLINK_ERR_INIT_FAILED:
		return "init_failed";
	case DISPLAYLINK_ERR_USB_INIT_FAILED:
		return "usb_init_failed";
	case DISPLAYLINK_ERR_FRAMEBUFFER_FAILED:
		return "framebuffer_failed";
	case DISPLAYLINK_ERR_VDEC_FAILED:
		return "vdec_failed";
	case DISPLAYLINK_ERR_STREAM_SYNC_LOST:
		return "stream_sync_lost";
	case DISPLAYLINK_ERR_STREAM_TIMEOUT:
		return "stream_timeout";
	case DISPLAYLINK_ERR_DECODE_FAILED:
		return "decode_failed";
	case DISPLAYLINK_ERR_RECOVERY_FAILED:
		return "recovery_failed";
	default:
		return "unknown";
	}
}

static void FillHsvcStreamInfo(HsvcDisplayLinkStreamInfo *dst,
			       const displaylink_stream_info_t *src)
{
	if (dst == NULL || src == NULL)
		return;

	dst->codec = ToHsvcCodec(src->codec);
	dst->width = src->width;
	dst->height = src->height;
	dst->fps = src->fps;
	dst->flags = src->flags;
	dst->bitrate = src->bitrate;
}

static void FillHsvcRuntimeStatus(HsvcDisplayLinkRuntimeStatus *dst,
				  const displaylink_runtime_status_t *src)
{
	if (dst == NULL || src == NULL)
		return;

	memset(dst, 0, sizeof(*dst));
	dst->connected = src->connected;
	dst->hasFirstFrame = src->has_first_frame;
	dst->isRecovering = src->is_recovering;
	dst->hasError = src->has_error;
	dst->lastError = ToHsvcError(src->last_error);
	dst->uptimeMs = src->uptime_ms;
	dst->state = ToHsvcState(src->state);
	dst->audioMode = ToHsvcAudioMode(src->audio_mode);
	dst->vdecProfile = ToHsvcVdecProfile(src->vdec_profile);
	FillHsvcStreamInfo(&dst->streamInfo, &src->stream_info);
}

static void FillHsvcNotifyTopic(HsvcDisplayLinkNotifyTopic *dst,
				const displaylink_notify_topic_t *src)
{
	if (dst == NULL || src == NULL)
		return;

	memset(dst, 0, sizeof(*dst));
	dst->oldState = ToHsvcState(src->old_state);
	dst->newState = ToHsvcState(src->new_state);
	dst->connected = src->connected;
	dst->audioMode = ToHsvcAudioMode(src->audio_mode);
	dst->error = ToHsvcError(src->error);
	FillHsvcStreamInfo(&dst->streamInfo, &src->stream_info);
	memcpy(dst->reason, src->reason, sizeof(dst->reason));
}

static void PublishNotify(const HsvcDisplayLinkNotifyTopic *notify)
{
	Topic topic = TOPIC_HSVC_DISPLAYLINK_NOTIFY;

	if (notify == NULL)
		return;

	SAMGR_Publish(&topic, (uint8_t *)notify, sizeof(*notify));
}

static void HsvcDisplayLinkNotifyCb(void *userdata, const displaylink_notify_topic_t *topic)
{
	HsvcDisplayLinkNotifyTopic notify;
	HsvcDisplayLinkNotifyType notify_type;

	(void)userdata;
	if (topic == NULL)
		return;

	switch (topic->notify_type) {
	case DISPLAYLINK_NOTIFY_STATE_CHANGED:
		notify_type = HSVC_DISPLAYLINK_NOTIFY_STATE_CHANGED;
		break;
	case DISPLAYLINK_NOTIFY_CONNECTION_CHANGED:
		notify_type = HSVC_DISPLAYLINK_NOTIFY_CONNECTION_CHANGED;
		break;
	case DISPLAYLINK_NOTIFY_STREAM_CONFIG_CHANGED:
		notify_type = HSVC_DISPLAYLINK_NOTIFY_STREAM_CONFIG_CHANGED;
		break;
	case DISPLAYLINK_NOTIFY_ERROR:
		notify_type = HSVC_DISPLAYLINK_NOTIFY_ERROR;
		break;
	case DISPLAYLINK_NOTIFY_AUDIO_STATE_CHANGED:
		notify_type = HSVC_DISPLAYLINK_NOTIFY_AUDIO_STATE_CHANGED;
		break;
	default:
		return;
	}

	FillHsvcNotifyTopic(&notify, topic);
	notify.notifyType = notify_type;
	PublishNotify(&notify);
}

static int EnsureDisplayLinkHandle(void)
{
	static const displaylink_callbacks_t callbacks = {
		.on_notify = HsvcDisplayLinkNotifyCb,
		.on_status = NULL,
	};

	if (g_displaylink != NULL)
		return 0;

	g_displaylink = displaylink_create(&callbacks, NULL);
	if (g_displaylink == NULL) {
		displaylink_error_t error = displaylink_get_last_create_error();

		if (error == DISPLAYLINK_ERR_AUTH_FAILED) {
			hsvc_log(HSVC_LL_ERROR,
				 "displaylink_create failed: unauthorized extscreen feature");
			printf("[hsvcdisplaylink] create failed: unauthorized extscreen feature\n");
			return -EACCES;
		}

		hsvc_log(HSVC_LL_ERROR, "displaylink_create failed: %s(%d)",
			 DisplayLinkCreateErrorName(error), error);
		printf("[hsvcdisplaylink] create failed: %s(%d)\n",
		       DisplayLinkCreateErrorName(error), error);
		return -ENOMEM;
	}

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_DISPLAYLINK_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	Topic topic = TOPIC_HSVC_DISPLAYLINK_NOTIFY;

	SAMGR_AddTopic(&topic);
	if (EnsureDisplayLinkHandle() != 0)
		hsvc_log(HSVC_LL_WARNING, "DisplayLink handle init deferred");

	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	int ret;

	switch (msg->msgId) {
	case HSVC_DISPLAYLINK_MSG_START: {
		ret = EnsureDisplayLinkHandle();
		if (ret == 0)
			ret = displaylink_start(g_displaylink);
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYLINK_MSG_STOP: {
		ret = EnsureDisplayLinkHandle();
		if (ret == 0)
			ret = displaylink_stop(g_displaylink);
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYLINK_MSG_SET_AUDIO_MODE: {
		const HsvcDisplayLinkSetAudioModeReq *req =
			(const HsvcDisplayLinkSetAudioModeReq *)msg->data;
		if (req == NULL || msg->len < sizeof(*req)) {
			ret = -EINVAL;
		} else {
			ret = EnsureDisplayLinkHandle();
			if (ret == 0) {
				ret = displaylink_set_audio_mode(
					g_displaylink, (displaylink_audio_mode_t)req->mode);
			}
		}
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYLINK_MSG_SET_VDEC_PROFILE: {
		const HsvcDisplayLinkSetVdecProfileReq *req =
			(const HsvcDisplayLinkSetVdecProfileReq *)msg->data;
		if (req == NULL || msg->len < sizeof(*req)) {
			ret = -EINVAL;
		} else {
			ret = EnsureDisplayLinkHandle();
			if (ret == 0) {
				ret = displaylink_set_vdec_profile(
					g_displaylink, (displaylink_vdec_profile_t)req->profile);
			}
		}
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYLINK_MSG_GET_RUNTIME_STATUS: {
		displaylink_runtime_status_t runtime_status;
		HsvcDisplayLinkRuntimeStatus *status;

		ret = EnsureDisplayLinkHandle();
		if (ret != 0) {
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		ret = displaylink_get_runtime_status(g_displaylink, &runtime_status);
		if (ret != 0) {
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		status = (HsvcDisplayLinkRuntimeStatus *)malloc(sizeof(*status));
		if (status == NULL) {
			Response response = { .data = (void *)(intptr_t)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		FillHsvcRuntimeStatus(status, &runtime_status);
		Response response = { .data = (void *)status, .len = sizeof(*status) };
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_displaylinkService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_displaylinkService);
	hsvc_log(HSVC_LL_INFO, "Register DisplayLink Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
#include <kernel/lib/console.h>

static bool g_displaylink_notify_subscribed = false;

static void DisplayLinkNotifyConsoleCallback(Consumer *consumer, const Topic *topic,
					     const Request *request)
{
	const HsvcDisplayLinkNotifyTopic *notify;

	(void)consumer;
	(void)topic;
	if (request == NULL || request->data == NULL ||
	    request->len < (int)sizeof(HsvcDisplayLinkNotifyTopic))
		return;

	notify = (const HsvcDisplayLinkNotifyTopic *)request->data;
	switch (notify->notifyType) {
	case HSVC_DISPLAYLINK_NOTIFY_STATE_CHANGED:
		printf("[hsvcdisplaylink notify] state %d -> %d connected=%d\n",
		       notify->oldState, notify->newState, notify->connected);
		break;
	case HSVC_DISPLAYLINK_NOTIFY_CONNECTION_CHANGED:
		printf("[hsvcdisplaylink notify] connection connected=%d state=%d\n",
		       notify->connected, notify->newState);
		break;
	case HSVC_DISPLAYLINK_NOTIFY_STREAM_CONFIG_CHANGED:
		printf("[hsvcdisplaylink notify] stream codec=%d %ux%u fps=%u bitrate=%u flags=0x%x\n",
		       notify->streamInfo.codec,
		       (unsigned)notify->streamInfo.width,
		       (unsigned)notify->streamInfo.height,
		       (unsigned)notify->streamInfo.fps,
		       (unsigned)notify->streamInfo.bitrate,
		       (unsigned)notify->streamInfo.flags);
		break;
	case HSVC_DISPLAYLINK_NOTIFY_ERROR:
		printf("[hsvcdisplaylink notify] error=%d state=%d connected=%d\n",
		       notify->error, notify->newState, notify->connected);
		break;
	case HSVC_DISPLAYLINK_NOTIFY_AUDIO_STATE_CHANGED:
		printf("[hsvcdisplaylink notify] audio_mode=%d\n", notify->audioMode);
		break;
	default:
		printf("[hsvcdisplaylink notify] type=%d\n", notify->notifyType);
		break;
	}
}

static void DisplayLinkNotifyConsoleSubscribe(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAYLINK_NOTIFY;
	static Consumer consumer = {
		.identity = INVALID_IDENTITY,
		.Notify = DisplayLinkNotifyConsoleCallback,
	};

	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &consumer);
	else
		SAMGR_UnsubscribeTopic(&topic, &consumer);
}

static const char *DisplayLinkStateName(displaylink_state_t state)
{
	switch (state) {
	case DISPLAYLINK_STATE_IDLE:
		return "idle";
	case DISPLAYLINK_STATE_STARTING:
		return "starting";
	case DISPLAYLINK_STATE_WAIT_HOST:
		return "wait_host";
	case DISPLAYLINK_STATE_WAIT_STREAM:
		return "wait_stream";
	case DISPLAYLINK_STATE_RUNNING:
		return "running";
	case DISPLAYLINK_STATE_RECONFIGURING:
		return "reconfiguring";
	case DISPLAYLINK_STATE_RECOVERING:
		return "recovering";
	case DISPLAYLINK_STATE_ERROR:
		return "error";
	case DISPLAYLINK_STATE_STOPPING:
		return "stopping";
	default:
		return "unknown";
	}
}

static const char *DisplayLinkAudioModeName(displaylink_audio_mode_t mode)
{
	switch (mode) {
	case DISPLAYLINK_AUDIO_MODE_STEREO:
		return "stereo";
	case DISPLAYLINK_AUDIO_MODE_MONO_DOWNMIX:
		return "mono";
	case DISPLAYLINK_AUDIO_MODE_SWAP:
		return "swap";
	case DISPLAYLINK_AUDIO_MODE_INVERT_RIGHT:
		return "invert_r";
	default:
		return "unknown";
	}
}

static const char *DisplayLinkVdecProfileName(displaylink_vdec_profile_t profile)
{
	switch (profile) {
	case DISPLAYLINK_VDEC_PROFILE_CURRENT:
		return "current";
	case DISPLAYLINK_VDEC_PROFILE_MINIMAL:
		return "minimal";
	case DISPLAYLINK_VDEC_PROFILE_HSVC:
		return "hsvc";
	case DISPLAYLINK_VDEC_PROFILE_UVC_JPEG:
		return "uvc-jpeg";
	case DISPLAYLINK_VDEC_PROFILE_CAMERA_LIKE:
		return "camera-like";
	case DISPLAYLINK_VDEC_PROFILE_LEGACY:
		return "legacy";
	default:
		return "unknown";
	}
}

static const char *DisplayLinkCodecName(displaylink_codec_t codec)
{
	switch (codec) {
	case DISPLAYLINK_CODEC_MJPEG:
		return "mjpeg";
	case DISPLAYLINK_CODEC_H264:
		return "h264";
	default:
		return "unknown";
	}
}

static int DisplayLinkConsoleStart(int argc, char **argv)
{
	int ret;

	(void)argc;
	(void)argv;

	ret = EnsureDisplayLinkHandle();
	if (ret == 0)
		ret = displaylink_start(g_displaylink);
	else if (ret == -EACCES)
		printf("hsvcdisplaylink start unauthorized\n");

	printf("hsvcdisplaylink start ret=%d\n", ret);
	return ret;
}

static int DisplayLinkConsoleStop(int argc, char **argv)
{
	int ret;

	(void)argc;
	(void)argv;

	ret = EnsureDisplayLinkHandle();
	if (ret == 0)
		ret = displaylink_stop(g_displaylink);
	else if (ret == -EACCES)
		printf("hsvcdisplaylink stop unauthorized\n");

	printf("hsvcdisplaylink stop ret=%d\n", ret);
	return ret;
}

static int DisplayLinkConsoleStatus(int argc, char **argv)
{
	displaylink_runtime_status_t status;
	int ret;

	(void)argc;
	(void)argv;

	ret = EnsureDisplayLinkHandle();
	if (ret != 0) {
		printf("hsvcdisplaylink status ret=%d\n", ret);
		if (ret == -EACCES)
			printf("hsvcdisplaylink status unauthorized\n");
		return ret;
	}

	ret = displaylink_get_runtime_status(g_displaylink, &status);
	if (ret != 0) {
		printf("hsvcdisplaylink status ret=%d\n", ret);
		return ret;
	}

	printf("hsvcdisplaylink_status:\n");
	printf("  state=%s(%d) connected=%d first_frame=%d recovering=%d error=%d last_error=%d uptime=%u\n",
	       DisplayLinkStateName(status.state), status.state, status.connected,
	       status.has_first_frame, status.is_recovering, status.has_error,
	       status.last_error, (unsigned)status.uptime_ms);
	printf("  stream codec=%s(%d) %ux%u fps=%u bitrate=%u flags=0x%x\n",
	       DisplayLinkCodecName(status.stream_info.codec), status.stream_info.codec,
	       (unsigned)status.stream_info.width, (unsigned)status.stream_info.height,
	       (unsigned)status.stream_info.fps, (unsigned)status.stream_info.bitrate,
	       (unsigned)status.stream_info.flags);
	printf("  audio_mode=%s vdec_profile=%s\n",
	       DisplayLinkAudioModeName(status.audio_mode),
	       DisplayLinkVdecProfileName(status.vdec_profile));
	return 0;
}

static int DisplayLinkConsoleAudioMode(int argc, char **argv)
{
	displaylink_audio_mode_t mode;
	int ret;

	if (argc < 2 || !strcmp(argv[1], "status")) {
		displaylink_runtime_status_t status;

		ret = EnsureDisplayLinkHandle();
		if (ret != 0)
			return ret;
		ret = displaylink_get_runtime_status(g_displaylink, &status);
		if (ret != 0)
			return ret;
		printf("hsvcdisplaylink audio_mode %s\n",
		       DisplayLinkAudioModeName(status.audio_mode));
		printf("Usage: hsvcdisplaylink audio_mode stereo|mono|swap|invert_r|status\n");
		return 0;
	}

	if (!strcmp(argv[1], "stereo"))
		mode = DISPLAYLINK_AUDIO_MODE_STEREO;
	else if (!strcmp(argv[1], "mono"))
		mode = DISPLAYLINK_AUDIO_MODE_MONO_DOWNMIX;
	else if (!strcmp(argv[1], "swap"))
		mode = DISPLAYLINK_AUDIO_MODE_SWAP;
	else if (!strcmp(argv[1], "invert_r"))
		mode = DISPLAYLINK_AUDIO_MODE_INVERT_RIGHT;
	else
		return -EINVAL;

	ret = EnsureDisplayLinkHandle();
	if (ret == 0)
		ret = displaylink_set_audio_mode(g_displaylink, mode);

	printf("hsvcdisplaylink audio_mode %s ret=%d\n",
	       DisplayLinkAudioModeName(mode), ret);
	return ret;
}

static int DisplayLinkConsoleVdecProfile(int argc, char **argv)
{
	displaylink_vdec_profile_t profile;
	int ret;

	if (argc < 2 || !strcmp(argv[1], "status")) {
		displaylink_vdec_profile_t current;

		ret = EnsureDisplayLinkHandle();
		if (ret != 0)
			return ret;
		ret = displaylink_get_vdec_profile(g_displaylink, &current);
		if (ret != 0)
			return ret;
		printf("hsvcdisplaylink vdec_profile %s\n",
		       DisplayLinkVdecProfileName(current));
		printf("Usage: hsvcdisplaylink vdec_profile current|minimal|hsvc|uvc-jpeg|camera-like|legacy|status\n");
		return 0;
	}

	if (!strcmp(argv[1], "current"))
		profile = DISPLAYLINK_VDEC_PROFILE_CURRENT;
	else if (!strcmp(argv[1], "minimal"))
		profile = DISPLAYLINK_VDEC_PROFILE_MINIMAL;
	else if (!strcmp(argv[1], "hsvc"))
		profile = DISPLAYLINK_VDEC_PROFILE_HSVC;
	else if (!strcmp(argv[1], "uvc-jpeg"))
		profile = DISPLAYLINK_VDEC_PROFILE_UVC_JPEG;
	else if (!strcmp(argv[1], "camera-like"))
		profile = DISPLAYLINK_VDEC_PROFILE_CAMERA_LIKE;
	else if (!strcmp(argv[1], "legacy"))
		profile = DISPLAYLINK_VDEC_PROFILE_LEGACY;
	else
		return -EINVAL;

	ret = EnsureDisplayLinkHandle();
	if (ret == 0)
		ret = displaylink_set_vdec_profile(g_displaylink, profile);

	printf("hsvcdisplaylink vdec_profile %s ret=%d\n",
	       DisplayLinkVdecProfileName(profile), ret);
	return ret;
}

static int DisplayLinkConsoleNotify(int argc, char **argv)
{
	if (argc < 2 || !strcmp(argv[1], "status")) {
		printf("hsvcdisplaylink notify %s\n",
		       g_displaylink_notify_subscribed ? "on" : "off");
		printf("Usage: hsvcdisplaylink notify on|off|status\n");
		return 0;
	}

	if (!strcmp(argv[1], "on")) {
		if (!g_displaylink_notify_subscribed) {
			DisplayLinkNotifyConsoleSubscribe(true);
			g_displaylink_notify_subscribed = true;
		}
		printf("hsvcdisplaylink notify on\n");
		return 0;
	}

	if (!strcmp(argv[1], "off")) {
		if (g_displaylink_notify_subscribed) {
			DisplayLinkNotifyConsoleSubscribe(false);
			g_displaylink_notify_subscribed = false;
		}
		printf("hsvcdisplaylink notify off\n");
		return 0;
	}

	return -EINVAL;
}

CONSOLE_CMD(hsvcdisplaylink, NULL, NULL,
	    CONSOLE_CMD_MODE_SELF, "hsvc displaylink service control")
CONSOLE_CMD(start, "hsvcdisplaylink", DisplayLinkConsoleStart,
	    CONSOLE_CMD_MODE_SELF, "start displaylink service runtime")
CONSOLE_CMD(stop, "hsvcdisplaylink", DisplayLinkConsoleStop,
	    CONSOLE_CMD_MODE_SELF, "stop displaylink service runtime")
CONSOLE_CMD(status, "hsvcdisplaylink", DisplayLinkConsoleStatus,
	    CONSOLE_CMD_MODE_SELF, "show displaylink service runtime status")
CONSOLE_CMD(audio_mode, "hsvcdisplaylink", DisplayLinkConsoleAudioMode,
	    CONSOLE_CMD_MODE_SELF, "audio mode stereo|mono|swap|invert_r|status")
CONSOLE_CMD(vdec_profile, "hsvcdisplaylink", DisplayLinkConsoleVdecProfile,
	    CONSOLE_CMD_MODE_SELF, "vdec profile current|minimal|hsvc|uvc-jpeg|camera-like|legacy|status")
CONSOLE_CMD(notify, "hsvcdisplaylink", DisplayLinkConsoleNotify,
	    CONSOLE_CMD_MODE_SELF, "subscribe hsvc displaylink notify on|off|status")
#endif
