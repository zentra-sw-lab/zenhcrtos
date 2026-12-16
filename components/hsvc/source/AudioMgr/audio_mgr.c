#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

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
#include <hsvc_audio_mgr.h>
#include <hudi/hudi_persistentmem.h>
#include <hudi/hudi_snd.h>
#include <hsvc_bt.h>

typedef struct AudioProperty {
	unsigned char outputDevice;
	unsigned char mappedOutputDevice;
	unsigned char digitalOutputFormat;
	unsigned char volume;
	unsigned char outputDuplicateMode;
	unsigned char lrBalanceOnOff;
	unsigned char eqOnOff;
	unsigned char eqMode;
	unsigned char twoToneOnOff;
	char lrBalanceParam;
	HsvcPropertyEqParam eqParam;
	HsvcPropertyTwoToneParam twoToneParam;
} AudioProperty;

static AudioProperty *g_prop;
static Identity g_id = INVALID_IDENTITY;
static void PropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request);
static int InitAudioProperty(void);

static void GetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DEVICE)
		g_prop->outputDevice = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_DIGITAL_OUTPUT_FORMAT)
		g_prop->digitalOutputFormat = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME)
		g_prop->volume = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DUPLICATE_MODE)
		g_prop->outputDuplicateMode = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_ONOFF)
		g_prop->lrBalanceOnOff = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_PARAM)
		g_prop->lrBalanceParam = (int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_ONOFF)
		g_prop->eqOnOff = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_MODE)
		g_prop->eqMode = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_ONOFF)
		g_prop->twoToneOnOff = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_PARAM)
		memcpy(&g_prop->eqParam, response->data, sizeof(HsvcPropertyEqParam));
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_PARAM)
		memcpy(&g_prop->twoToneParam, response->data, sizeof(HsvcPropertyTwoToneParam));
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_AUDIOMGR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	g_id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	if (InitAudioProperty())
		return FALSE;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = PropertyNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);
	return TRUE;
}

static void MapOutputDevice(void)
{
	int outputDevice = AUDSINK_SND_DEVBIT_I2SO;

	if (g_prop->outputDevice == HSVC_PROPERTY_AUDIO_OUTPUT_DEVICE_I2S) {
		outputDevice = AUDSINK_SND_DEVBIT_I2SO;
	} else if (g_prop->outputDevice == HSVC_PROPERTY_AUDIO_OUTPUT_DEVICE_SPDIF) {
		if (g_prop->digitalOutputFormat == HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_RAW)
			outputDevice = AUDSINK_SND_DEVBIT_SPO;
		else if (g_prop->digitalOutputFormat == HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_PCM)
			outputDevice = AUDSINK_SND_DEVBIT_I2SO | AUDSINK_SND_DEVBIT_SPO;
	}

	g_prop->mappedOutputDevice = outputDevice;
}

static int SetOutputDevice(unsigned int outputDevice)
{
	g_prop->outputDevice = outputDevice;
	MapOutputDevice();
}

static int SetDigitalOutputFormat(unsigned int format)
{
	g_prop->digitalOutputFormat = format;
	MapOutputDevice();
}

static int SetVolume(unsigned int volume)
{
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	int rc = hudi_snd_volume_set(handle, volume);
	hudi_snd_close(handle);
	g_prop->volume = volume;
	return rc;
}

static int GetVolume(void)
{
	uint8_t vol = 0;
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	int rc = hudi_snd_volume_get(handle, &vol);
	hudi_snd_close(handle);

	return (int)vol;
}

static void SetBluetoothVol(int vol)
{
	Identity btId = INVALID_IDENTITY;
	btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	if (INVALID_INDEX == btId.serviceId)
		return;

	Request request = {
		.msgId = HSVC_BT_MSG_SET_VOLUME,
		.data = (void*)vol,
	};
	SAMGR_SendRequest((const Identity*)&btId, &request, NULL);
}

static int SetSndMute(unsigned int mute)
{
	hudi_handle handle;
	int rc = 0;

	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;

	if (mute) {
		rc = hudi_snd_volume_set(handle, 0);
		SetBluetoothVol(0);
	}
	else {
		rc = hudi_snd_volume_set(handle, g_prop->volume);
		SetBluetoothVol(g_prop->volume);
	}

	if (rc < 0)
		return rc;

	rc = hudi_snd_mute_set(handle, mute);
	hudi_snd_close(handle);

	return rc;
}


static int SetOutputDuplicateMode(unsigned int duplicateMode)
{
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	int rc = hudi_snd_duplicate_mode_set(handle, duplicateMode);
	hudi_snd_close(handle);
	return rc;
}

static int SetOutputLrBalance(void)
{
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	int rc = hudi_snd_balance_set(handle, g_prop->lrBalanceOnOff, g_prop->lrBalanceParam);
	hudi_snd_close(handle);
	return rc;
}

static int SetOutputLrBalanceOnOff(unsigned int onOff)
{
	g_prop->lrBalanceOnOff = onOff;
	return SetOutputLrBalance();
}

static int SetOutputLrBalanceParam(int lrBalanceIndex)
{
	g_prop->lrBalanceParam = lrBalanceIndex;
	return SetOutputLrBalance();
}

static int SetEqOnOff(unsigned int onOff)
{
	g_prop->eqOnOff = onOff;
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	int rc = hudi_snd_equalizer_set(handle, g_prop->eqOnOff);
	hudi_snd_close(handle);
	return rc;
}

static int SetEq(void)
{
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	for (int i = 0; i < HSVC_PROPERTY_AUDIO_MAX_EQ_BAND; i++) {
		HsvcPropertyEqBandInfo *info = &g_prop->eqParam.bandInfo[g_prop->eqMode][i];
		hudi_snd_equalizer_band_set(handle, i, info->cutoff, 14, info->gain);
	}
	hudi_snd_close(handle);
	return 0;
}

static int SetEqMode(unsigned int mode)
{
	g_prop->eqMode = mode;
	return SetEq();
}

static int SetEqParam(HsvcPropertyEqParam *param)
{
	g_prop->eqParam = *param;
	return SetEq();
}

static int SetTwoTone(void)
{
	hudi_handle handle;
	if (hudi_snd_open(&handle, g_prop->mappedOutputDevice))
		return -ENODEV;
	int rc = hudi_snd_dual_tone_set(handle, g_prop->twoToneOnOff, g_prop->twoToneParam.bass, g_prop->twoToneParam.treble, g_prop->twoToneParam.mode);
	hudi_snd_close(handle);
	return rc;
}

static int SetOutputTwoToneOnOff(unsigned int onOff)
{
	g_prop->twoToneOnOff = onOff;
	return SetTwoTone();
}

static int SetOutputTwoToneParam(HsvcPropertyTwoToneParam *param)
{
	g_prop->twoToneParam = *param;
	return SetTwoTone();
}

static void PropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_DEVICE)
		SetOutputDevice((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_DIGITAL_OUTPUT_FORMAT)
		SetDigitalOutputFormat((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME
	         || msgType == HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME)
		SetVolume((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_DUPLICATE_MODE)
		SetOutputDuplicateMode((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_LR_BALANCE_ONOFF)
		SetOutputLrBalanceOnOff((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_LR_BALANCE_PARAM)
		SetOutputLrBalanceParam((int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_ONOFF)
		SetEqOnOff((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_MODE)
		SetEqMode((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_PARAM)
		SetEqParam((HsvcPropertyEqParam *)&notify->eqParam);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_TWO_TONE_ONOFF)
		SetOutputTwoToneOnOff((unsigned int)notify->value);
	else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_TWO_TONE_PARAM)
		SetOutputTwoToneParam((HsvcPropertyTwoToneParam *)&notify->twoToneParam);
}

static void SetPropertyToDevice(const Request *request, const Response *response)
{
	MapOutputDevice();
	SetEqOnOff(g_prop->eqOnOff);
	SetVolume(g_prop->volume);
	SetOutputDuplicateMode(g_prop->outputDuplicateMode);
	SetOutputLrBalance();
	SetEq();
	SetTwoTone();
}

static int InitAudioProperty(void)
{
	g_prop = malloc(sizeof(*g_prop));
	if (!g_prop)
		return -ENOMEM;
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DEVICE;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_DIGITAL_OUTPUT_FORMAT;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DUPLICATE_MODE;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_ONOFF;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_PARAM;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_ONOFF;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_MODE;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_ONOFF;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_PARAM;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_PARAM;
	SAMGR_SendRequest((const Identity*)&g_id, &request, GetPropertyCallback);
	request.msgId = -1;
	SAMGR_SendRequest((const Identity*)&g_id, &request, SetPropertyToDevice);
	return 0;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_AUDIOMGR_MSG_SET_DIGITAL_OUTPUT_FORMAT: {
		int rc = SetDigitalOutputFormat((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_VOLUME: {
		int rc = SetVolume((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_GET_OUTPUT_VOLUME: {
		int vol = GetVolume();
		Response response = { .data = (void *)vol, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_MUTE: {
		int rc = SetSndMute((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_DUPLICATE_MODE: {
		int rc = SetOutputDuplicateMode((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_LR_BALANCE_ONOFF: {
		int rc = SetOutputLrBalanceOnOff((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_LR_BALANCE_PARAM: {
		int rc = SetOutputLrBalanceParam((int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_EQ_ONOFF: {
		int rc = SetEqOnOff((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_EQ_MODE: {
		int rc = SetEqMode((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_EQ_PARAM: {
		int rc = SetEqParam((HsvcPropertyEqParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_TWO_TONE_ONOFF: {
		int rc = SetOutputTwoToneOnOff((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_AUDIOMGR_MSG_SET_OUTPUT_TWO_TONE_PARAM: {
		int rc = SetOutputTwoToneParam((HsvcPropertyTwoToneParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_audioMgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_audioMgrService);
	hsvc_log(HSVC_LL_INFO, "Register AudioMgr Service");
}

SYSEX_SERVICE_INIT(Init);
