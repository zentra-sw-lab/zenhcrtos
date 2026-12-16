#include <cstdio>
#include <cstring>

#include <kernel/lib/console.h>

#include <hsvc/hsvc_displaylink_api.hpp>
#include <hsvc/hsvc_service.h>
#include <libhcauth.h>

static bool g_apps_displaylink_notify_subscribed = false;

static const char *displaylink_notify_name(HsvcDisplayLinkNotifyType type)
{
	switch (type) {
	case HSVC_DISPLAYLINK_NOTIFY_STATE_CHANGED:
		return "state_changed";
	case HSVC_DISPLAYLINK_NOTIFY_CONNECTION_CHANGED:
		return "connection_changed";
	case HSVC_DISPLAYLINK_NOTIFY_STREAM_CONFIG_CHANGED:
		return "stream_config_changed";
	case HSVC_DISPLAYLINK_NOTIFY_ERROR:
		return "error";
	case HSVC_DISPLAYLINK_NOTIFY_AUDIO_STATE_CHANGED:
		return "audio_state_changed";
	default:
		return "unknown";
	}
}

static const char *displaylink_state_name(HsvcDisplayLinkState state)
{
	switch (state) {
	case HSVC_DISPLAYLINK_STATE_IDLE:
		return "idle";
	case HSVC_DISPLAYLINK_STATE_STARTING:
		return "starting";
	case HSVC_DISPLAYLINK_STATE_WAIT_HOST:
		return "wait_host";
	case HSVC_DISPLAYLINK_STATE_WAIT_STREAM:
		return "wait_stream";
	case HSVC_DISPLAYLINK_STATE_RUNNING:
		return "running";
	case HSVC_DISPLAYLINK_STATE_RECONFIGURING:
		return "reconfiguring";
	case HSVC_DISPLAYLINK_STATE_RECOVERING:
		return "recovering";
	case HSVC_DISPLAYLINK_STATE_ERROR:
		return "error";
	case HSVC_DISPLAYLINK_STATE_STOPPING:
		return "stopping";
	default:
		return "unknown";
	}
}

static const char *displaylink_audio_mode_name(HsvcDisplayLinkAudioMode mode)
{
	switch (mode) {
	case HSVC_DISPLAYLINK_AUDIO_MODE_STEREO:
		return "stereo";
	case HSVC_DISPLAYLINK_AUDIO_MODE_MONO_DOWNMIX:
		return "mono";
	case HSVC_DISPLAYLINK_AUDIO_MODE_SWAP:
		return "swap";
	case HSVC_DISPLAYLINK_AUDIO_MODE_INVERT_RIGHT:
		return "invert_r";
	default:
		return "unknown";
	}
}

static const char *displaylink_vdec_profile_name(HsvcDisplayLinkVdecProfile profile)
{
	switch (profile) {
	case HSVC_DISPLAYLINK_VDEC_PROFILE_CURRENT:
		return "current";
	case HSVC_DISPLAYLINK_VDEC_PROFILE_MINIMAL:
		return "minimal";
	case HSVC_DISPLAYLINK_VDEC_PROFILE_HSVC:
		return "hsvc";
	case HSVC_DISPLAYLINK_VDEC_PROFILE_UVC_JPEG:
		return "uvc-jpeg";
	case HSVC_DISPLAYLINK_VDEC_PROFILE_CAMERA_LIKE:
		return "camera-like";
	case HSVC_DISPLAYLINK_VDEC_PROFILE_LEGACY:
		return "legacy";
	default:
		return "unknown";
	}
}

static const char *displaylink_codec_name(HsvcDisplayLinkCodecType codec)
{
	switch (codec) {
	case HSVC_DISPLAYLINK_CODEC_MJPEG:
		return "mjpeg";
	case HSVC_DISPLAYLINK_CODEC_H264:
		return "h264";
	default:
		return "unknown";
	}
}

static void apps_displaylink_notify_callback(Consumer *consumer,
	const Topic *topic, const Request *request)
{
	const HsvcDisplayLinkNotifyTopic *notify;

	(void)consumer;
	(void)topic;
	if (request == nullptr || request->data == nullptr ||
		request->len < (int)sizeof(HsvcDisplayLinkNotifyTopic))
		return;

	notify = static_cast<const HsvcDisplayLinkNotifyTopic *>(request->data);
	printf("[apps-displaylink] notify=%s old=%d new=%d connected=%d "
		"audio=%d error=%d codec=%d %ux%u fps=%u bitrate=%u flags=0x%x reason=%s\n",
		displaylink_notify_name(notify->notifyType),
		notify->oldState, notify->newState, notify->connected,
		notify->audioMode, notify->error, notify->streamInfo.codec,
		(unsigned)notify->streamInfo.width,
		(unsigned)notify->streamInfo.height,
		(unsigned)notify->streamInfo.fps,
		(unsigned)notify->streamInfo.bitrate,
		(unsigned)notify->streamInfo.flags,
		notify->reason);
}

static void subscribe_displaylink_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAYLINK_NOTIFY;
	Consumer consumer = {
		.identity = INVALID_IDENTITY,
		.Notify = apps_displaylink_notify_callback,
		.rpcPriv = 0,
	};

	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &consumer);
	else
		SAMGR_UnsubscribeTopic(&topic, &consumer);
}

static int apps_displaylink_start(int argc, char **argv)
{
	HSVC::DisplayLinkApi api;
	int ret;

	(void)argc;
	(void)argv;

	if (!g_apps_displaylink_notify_subscribed) {
		subscribe_displaylink_notify_topic(true);
		g_apps_displaylink_notify_subscribed = true;
	}

	ret = api.Start();
	printf("apps_displaylink start ret=%d\n", ret);
	return ret;
}

static int apps_displaylink_stop(int argc, char **argv)
{
	HSVC::DisplayLinkApi api;
	int ret;

	(void)argc;
	(void)argv;

	ret = api.Stop();
	printf("apps_displaylink stop ret=%d\n", ret);
	return ret;
}

static int apps_displaylink_status(int argc, char **argv)
{
	HSVC::DisplayLinkApi api;
	HsvcDisplayLinkRuntimeStatus status;
	int ret;

	(void)argc;
	(void)argv;

	ret = api.GetRuntimeStatus(status);
	if (ret != 0) {
		printf("apps_displaylink status ret=%d\n", ret);
		return ret;
	}

	printf("apps_displaylink status:\n");
	printf("  state=%s(%d) connected=%d first_frame=%d recovering=%d error=%d last_error=%d uptime=%u\n",
		displaylink_state_name(status.state), status.state, status.connected,
		status.hasFirstFrame, status.isRecovering, status.hasError,
		status.lastError, (unsigned)status.uptimeMs);
	printf("  stream codec=%s(%d) %ux%u fps=%u bitrate=%u flags=0x%x\n",
		displaylink_codec_name(status.streamInfo.codec), status.streamInfo.codec,
		(unsigned)status.streamInfo.width, (unsigned)status.streamInfo.height,
		(unsigned)status.streamInfo.fps, (unsigned)status.streamInfo.bitrate,
		(unsigned)status.streamInfo.flags);
	printf("  audio_mode=%s vdec_profile=%s notify=%s\n",
		displaylink_audio_mode_name(status.audioMode),
		displaylink_vdec_profile_name(status.vdecProfile),
		g_apps_displaylink_notify_subscribed ? "on" : "off");
	return 0;
}

static int apps_displaylink_notify(int argc, char **argv)
{
	if (argc < 2 || !strcmp(argv[1], "status")) {
		printf("apps_displaylink notify %s\n",
		       g_apps_displaylink_notify_subscribed ? "on" : "off");
		printf("Usage: %s on|off|status\n", argv[0]);
		return 0;
	}

	if (!strcmp(argv[1], "on")) {
		if (!g_apps_displaylink_notify_subscribed) {
			subscribe_displaylink_notify_topic(true);
			g_apps_displaylink_notify_subscribed = true;
		}
		printf("apps_displaylink notify on\n");
		return 0;
	}

	if (!strcmp(argv[1], "off")) {
		if (g_apps_displaylink_notify_subscribed) {
			subscribe_displaylink_notify_topic(false);
			g_apps_displaylink_notify_subscribed = false;
		}
		printf("apps_displaylink notify off\n");
		return 0;
	}

	printf("Usage: %s on|off|status\n", argv[0]);
	return -1;
}

static int apps_displaylink_audio_mode(int argc, char **argv)
{
	HSVC::DisplayLinkApi api;
	HsvcDisplayLinkRuntimeStatus status;
	HsvcDisplayLinkAudioMode mode;
	int ret;

	if (argc < 2 || !strcmp(argv[1], "status")) {
		ret = api.GetRuntimeStatus(status);
		if (ret != 0)
			return ret;
		printf("apps_displaylink audio_mode %s\n",
		       displaylink_audio_mode_name(status.audioMode));
		printf("Usage: %s stereo|mono|swap|invert_r|status\n", argv[0]);
		return 0;
	}

	if (!strcmp(argv[1], "stereo"))
		mode = HSVC_DISPLAYLINK_AUDIO_MODE_STEREO;
	else if (!strcmp(argv[1], "mono"))
		mode = HSVC_DISPLAYLINK_AUDIO_MODE_MONO_DOWNMIX;
	else if (!strcmp(argv[1], "swap"))
		mode = HSVC_DISPLAYLINK_AUDIO_MODE_SWAP;
	else if (!strcmp(argv[1], "invert_r"))
		mode = HSVC_DISPLAYLINK_AUDIO_MODE_INVERT_RIGHT;
	else {
		printf("Usage: %s stereo|mono|swap|invert_r|status\n", argv[0]);
		return -1;
	}

	ret = api.SetAudioMode(mode);
	printf("apps_displaylink audio_mode %s ret=%d\n",
	       displaylink_audio_mode_name(mode), ret);
	return ret;
}

static int apps_displaylink_vdec_profile(int argc, char **argv)
{
	HSVC::DisplayLinkApi api;
	HsvcDisplayLinkRuntimeStatus status;
	HsvcDisplayLinkVdecProfile profile;
	int ret;

	if (argc < 2 || !strcmp(argv[1], "status")) {
		ret = api.GetRuntimeStatus(status);
		if (ret != 0)
			return ret;
		printf("apps_displaylink vdec_profile %s\n",
		       displaylink_vdec_profile_name(status.vdecProfile));
		printf("Usage: %s current|minimal|hsvc|uvc-jpeg|camera-like|legacy|status\n",
		       argv[0]);
		return 0;
	}

	if (!strcmp(argv[1], "current"))
		profile = HSVC_DISPLAYLINK_VDEC_PROFILE_CURRENT;
	else if (!strcmp(argv[1], "minimal"))
		profile = HSVC_DISPLAYLINK_VDEC_PROFILE_MINIMAL;
	else if (!strcmp(argv[1], "hsvc"))
		profile = HSVC_DISPLAYLINK_VDEC_PROFILE_HSVC;
	else if (!strcmp(argv[1], "uvc-jpeg"))
		profile = HSVC_DISPLAYLINK_VDEC_PROFILE_UVC_JPEG;
	else if (!strcmp(argv[1], "camera-like"))
		profile = HSVC_DISPLAYLINK_VDEC_PROFILE_CAMERA_LIKE;
	else if (!strcmp(argv[1], "legacy"))
		profile = HSVC_DISPLAYLINK_VDEC_PROFILE_LEGACY;
	else {
		printf("Usage: %s current|minimal|hsvc|uvc-jpeg|camera-like|legacy|status\n",
		       argv[0]);
		return -1;
	}

	ret = api.SetVdecProfile(profile);
	printf("apps_displaylink vdec_profile %s ret=%d\n",
	       displaylink_vdec_profile_name(profile), ret);
	return ret;
}

CONSOLE_CMD(apps_displaylink, NULL, NULL,
	CONSOLE_CMD_MODE_SELF, "apps displaylink control")
CONSOLE_CMD(start, "apps_displaylink", apps_displaylink_start,
	CONSOLE_CMD_MODE_SELF, "subscribe notify and start apps displaylink")
CONSOLE_CMD(stop, "apps_displaylink", apps_displaylink_stop,
	CONSOLE_CMD_MODE_SELF, "stop apps displaylink")
CONSOLE_CMD(status, "apps_displaylink", apps_displaylink_status,
	CONSOLE_CMD_MODE_SELF, "show apps displaylink runtime status")
CONSOLE_CMD(notify, "apps_displaylink", apps_displaylink_notify,
	CONSOLE_CMD_MODE_SELF, "apps displaylink notify on|off|status")
CONSOLE_CMD(audio_mode, "apps_displaylink", apps_displaylink_audio_mode,
	CONSOLE_CMD_MODE_SELF, "audio mode stereo|mono|swap|invert_r|status")
CONSOLE_CMD(vdec_profile, "apps_displaylink", apps_displaylink_vdec_profile,
	CONSOLE_CMD_MODE_SELF, "vdec profile current|minimal|hsvc|uvc-jpeg|camera-like|legacy|status")
