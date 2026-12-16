#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_bt_api.hpp"

namespace HSVC
{

BtApi::BtApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
}

int BtApi::OpenSession(void)
{
    return SimpleRequest(HSVC_BT_MSG_OPEN_SESSION);
}

int BtApi::OpenRadioFreq(void)
{
	return SimpleRequest(HSVC_BT_MSG_OPEN_RADIO_FREQ);
}

int BtApi::CloseRadioFreq(void)
{
	return SimpleRequest(HSVC_BT_MSG_CLOSE_RADIO_FREQ);
}

int BtApi::Search(void)
{
	return SimpleRequest(HSVC_BT_MSG_SEARCH_DEVICE);
}

int BtApi::SearchAbort(void)
{
	return SimpleRequest(HSVC_BT_MSG_ABORT_SEARCH_DEVICE);
}

int BtApi::Disconnect(void)
{
	return SimpleRequest(HSVC_BT_MSG_DISCONNECT_DEVICE);
}

int BtApi::Connect(const char *name, const char *mac)
{
	HsvcBtDeviceReq *req = (HsvcBtDeviceReq *)::malloc(sizeof(HsvcBtDeviceReq));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(HsvcBtDeviceReq));
	memcpy(req->mac, mac, sizeof(req->mac));
	strncpy(req->name, name, sizeof(req->name) - 1);
	req->name[sizeof(req->name) - 1] = '\0';
	return SimpleRequest(HSVC_BT_MSG_CONNECT_DEVICE, req, sizeof(*req));
}

int BtApi::Ignore(const char *name, const char *mac)
{
	HsvcBtDeviceReq *req = (HsvcBtDeviceReq *)::malloc(sizeof(HsvcBtDeviceReq));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(HsvcBtDeviceReq));
	memcpy(req->mac, mac, sizeof(req->mac));
	strncpy(req->name, name, sizeof(req->name) - 1);
	req->name[sizeof(req->name) - 1] = '\0';
	return SimpleRequest(HSVC_BT_MSG_IGNORE_DEVICE, req, sizeof(*req));
}

int BtApi::Ignore()
{
	return SimpleRequest(HSVC_BT_MSG_IGNORE_PHONE);
}

int BtApi::HidIgnore()
{
	return SimpleRequest(HSVC_BT_MSG_IGNORE_HID_PHONE);
}

int BtApi::SetVolume(int volume)
{
	return SimpleRequest(HSVC_BT_MSG_SET_VOLUME, (void *)volume, 0);
}

int BtApi::GetVolume(void)
{
	return SimpleRequest(HSVC_BT_MSG_GET_VOLUME);
}
int BtApi::SetCallingScoReport(int sco_status)
{
	return SimpleRequest(HSVC_BT_MSG_SET_CALLING_SCO_REPORT, (void *)sco_status, 0);
}

int BtApi::SetDacGain(int gain)
{
	return SimpleRequest(HSVC_BT_MSG_SET_DAC_GAIN, (void *)gain, 0);
}
int BtApi::GetDacGain(void)
{
	return SimpleRequest(HSVC_BT_MSG_GET_DAC_GAIN);
}
int BtApi::SetAudioInputChannel(HsvcBtAudioChannel channel)
{
	return SimpleRequest(HSVC_BT_MSG_SET_AUDIO_INPUT_CH, (void *)channel, 0);
}

HsvcBtAudioChannel BtApi::GetAudioInputChannel(void)
{
	return (HsvcBtAudioChannel)SimpleRequest(HSVC_BT_MSG_GET_AUDIO_INPUT_CH);
}

struct GetLocalNameCallbackResult : CallbackResult
{
	std::vector<char> &name;
	GetLocalNameCallbackResult(std::vector<char> &name, int ret = -1)
		: name(name)
		, CallbackResult(ret) {}
};

int BtApi::GetLocalName(std::vector<char> &name)
{
	GetLocalNameCallbackResult result(name);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetLocalNameCallbackResult *>((void *)request->opaque);
		char *respName = (char *)response->data;
		if (!respName)
			return;
		auto len = strlen(respName) + 1;
		r->ret = 0;
		r->name.resize(len);
		std::copy(respName, respName + len, r->name.begin());
	};
	return SimpleRequest(HSVC_BT_MSG_GET_LOCALNAME, handler, result);
}

int BtApi::SetLocalName(const char *name)
{
	auto len = strlen(name) + 1;
	char *req = (char *)::malloc(len);
	if (!req)
		return -ENOMEM;
	req[0] = '\0';
	strcat(req, name);
	return SimpleRequest(HSVC_BT_MSG_SET_LOCALNAME, req, len);
}

int BtApi::SetSlaveMode(void)
{
	return SimpleRequest(HSVC_BT_MSG_SET_SLAVE_MODE);
}

int BtApi::GetBtInfo(void)
{
	return SimpleRequest(HSVC_BT_MSG_GET_INFO_NAME);
}


int BtApi::SetMasterMode(void)
{
	return SimpleRequest(HSVC_BT_MSG_SET_MASTER_MODE);
}

HsvcBtMode BtApi::GetMode(void)
{
	return (HsvcBtMode)SimpleRequest(HSVC_BT_MSG_GET_MODE);
}

HsvcBtModuleStatus BtApi::GetStatus(void)
{
	return (HsvcBtModuleStatus)SimpleRequest(HSVC_BT_MSG_GET_STATUS);
}

struct GetDeviceListCallbackResult : CallbackResult
{
	std::vector<HsvcBtDeviceItem> &devices;
	GetDeviceListCallbackResult(std::vector<HsvcBtDeviceItem> &devices, int ret = -1)
		: devices(devices)
		, CallbackResult(ret) {}
};

static void GetDeviceListCallback(const Request *request, const Response *response)
{
	auto r = static_cast<GetDeviceListCallbackResult*>((void *)request->opaque);
	HsvcBtGetDeviceListResp *resp = (HsvcBtGetDeviceListResp *)response->data;
	if (!resp) {
		r->ret = -1;
		return;
	}
	auto num = resp->num;
	r->ret = 0;
	r->devices.resize(num);
	for (auto i = 0; i < num; i++)
		r->devices[i] = resp->item[i];
}

int BtApi::GetSavedDeviceList(std::vector<HsvcBtDeviceItem> &devices)
{
	GetDeviceListCallbackResult result(devices);
	Handler handler = GetDeviceListCallback;
	return SimpleRequest(HSVC_BT_MSG_GET_SAVED_DEVICE_LIST, handler, result);
}

int BtApi::GetInquiryDeviceList(std::vector<HsvcBtDeviceItem> &devices)
{
	GetDeviceListCallbackResult result(devices);
	Handler handler = GetDeviceListCallback;
	return SimpleRequest(HSVC_BT_MSG_GET_INQUIRY_DEVICE_LIST, handler, result);
}

int BtApi::SetExtioFunc(int pinpad, HsvcBtExtioFunc func)
{
    HsvcBtExtioFuncReq *req = (HsvcBtExtioFuncReq *)::malloc(sizeof(HsvcBtExtioFuncReq));
    if (!req)
        return -ENOMEM;
    req->extio = (HsvcBtExtio)pinpad;
    req->func = func;
    return SimpleRequest(HSVC_BT_MSG_SET_EXTIO_FUNC, (void*)req ,0);
}

int BtApi::GetExtioInputStatus(int pinpad)
{
    return SimpleRequest(HSVC_BT_MSG_GET_EXTIO_INPUT_STATUS, (void*)pinpad, 0);
}

int BtApi::SetExtioOutput(int pinpad, int value)
{
   HsvcBtExtioItem *req = (HsvcBtExtioItem *)::malloc(sizeof(HsvcBtExtioItem));
   if (!req)
       return -ENOMEM;
   req->extio = (HsvcBtExtio)pinpad;
   req->value = value;
   return SimpleRequest(HSVC_BT_MSG_SET_EXTIO_OUTPUT, (void*)req, sizeof(HsvcBtExtioItem));
}

int BtApi::SetExtioPwm(int pinpad, int freq, int duty)
{
	HsvcBtExtioPwmReq *req = (HsvcBtExtioPwmReq *)::malloc(sizeof(HsvcBtExtioPwmReq));
	if (!req)
		return -ENOMEM;
	req->pinpad = pinpad;
	req->freq = freq;
	req->duty = duty;
	return SimpleRequest(HSVC_BT_MSG_SET_EXTIO_PWM, (void *)req, sizeof(*req));
}
int BtApi::SetAudioOutputCtrl(HsvcBtAudioCtrl ctrl)
{
    return SimpleRequest(HSVC_BT_MSG_SET_AUDIO_OUTPUT_CTRL, (void*)ctrl, 0);
}

int BtApi::SetSignalChannel(const char *bitMap)
{
	char *req = (char *)::malloc(80);
	int len = 80;
	if (!req)
		return -ENOMEM;
	req[0] = '\0';
	memcpy(req, bitMap, 80);
	return SimpleRequest(HSVC_BT_MSG_SET_SIGNAL_CHANNEL, req, len);
}

struct GetSignalChannelCallbackResult : CallbackResult
{
	std::vector<char> &bitMap;
	GetSignalChannelCallbackResult (std::vector<char> &bitMap, int ret = -1)
		: bitMap(bitMap)
		, CallbackResult(ret) {}
};

static void GetSignalChannelCallback(const Request *request, const Response *response)
{
	auto r = static_cast<GetSignalChannelCallbackResult *>((void *)request->opaque);
	char *respMap = (char *)response->data;
	if (!respMap) {
		return;
	}
	auto len = response->len;
	r->ret = 0;
	r->bitMap.resize(len);
	std::copy(respMap, respMap + len, r->bitMap.begin());
}

int BtApi::GetSignalChannel(std::vector<char> &bitMap)
{
	GetSignalChannelCallbackResult result(bitMap);
	Handler handler = GetSignalChannelCallback;
	return SimpleRequest(HSVC_BT_MSG_GET_SIGNAL_CHANNEL, handler, result);
}

struct GetMusicLyricCallbackResult : CallbackResult
{
	std::string &lyric;
	GetMusicLyricCallbackResult (std::string &lyric, int ret = -1)
		: lyric(lyric)
		, CallbackResult(ret) {}
};

int BtApi::GetMusicLyric(std::string &lyric)
{
	GetMusicLyricCallbackResult result(lyric);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetMusicLyricCallbackResult *>((void *)request->opaque);
		HsvcBtMusicLyricResp *resp = (HsvcBtMusicLyricResp *)response->data;
		if (!resp) {
			return;
		}

		r->lyric.assign(resp->lyric, resp->lyric + resp->len);
	};
	return SimpleRequest(HSVC_BT_MSG_GET_MUSIC_LYRIC, handler, result);

}

struct GetMusicInfoCallbackResult : CallbackResult
{
	std::string &name;
	std::string &singer;
	std::string &album;
	GetMusicInfoCallbackResult (std::string &name, std::string &singer, std::string &album, int ret = -1)
		: name(name)
		, singer(singer)
		, album(album)
		, CallbackResult(ret) {}
};

int BtApi::GetMusicInfo(std::string &name, std::string &singer, std::string &album)
{
	GetMusicInfoCallbackResult result(name, singer, album);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetMusicInfoCallbackResult *>((void *)request->opaque);
		HsvcBtMusicInfoResp *resp = (HsvcBtMusicInfoResp *)response->data;
		if (!resp) {
			return;
		}

		r->name.assign(resp->buf + resp->nameOffset);
		r->singer.assign(resp->buf + resp->singerOffset);
		r->album.assign(resp->buf + resp->albumOffset);
	};
	return SimpleRequest(HSVC_BT_MSG_GET_MUSIC_INFO, handler, result);
}

struct GetDeviceNameCallbackResult : CallbackResult
{
	std::string &name;
	GetDeviceNameCallbackResult (std::string &name, int ret = -1)
		: name(name)
		, CallbackResult(ret) {}
};

int BtApi::GetDeviceName(std::string &name)
{
	GetDeviceNameCallbackResult result(name);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetDeviceNameCallbackResult *>((void *)request->opaque);
		HsvcBtGetDeviceInfoResp *resp = (HsvcBtGetDeviceInfoResp *)response->data;
		if (!resp) {
			return;
		}

		r->name.assign(resp->name);
		r->ret = 0;
	};
	return SimpleRequest(HSVC_BT_MSG_GET_DEVICE_INFO, handler, result);
}

struct GetContactsCallbackResult : CallbackResult
{
	std::vector<HsvcBtContactsItem> &contactsItems;
	GetContactsCallbackResult (std::vector<HsvcBtContactsItem> &contactsItems, int ret = -1)
		: contactsItems(contactsItems)
		, CallbackResult(ret) {}

};

int BtApi::GetContacts(std::vector<HsvcBtContactsItem> &contactsItems)
{
    GetContactsCallbackResult result(contactsItems);//result(contacts);
    Handler handler = [](const Request *request, const Response *response) {
        auto r = static_cast<GetContactsCallbackResult *>((void *)request->opaque);
        HsvcBtSyncContactsResp *resp = (HsvcBtSyncContactsResp *)response->data;
        if (!resp || response->len < sizeof(resp->count)) {
            return;
        }

        size_t available = (response->len - sizeof(resp->count)) /
            sizeof(HsvcBtContactsItem);
        size_t len = resp->count < available ? resp->count : available;

        for (size_t i = 0; i < len; i++) {
            r->contactsItems.push_back(resp->items[i]);
        }
		r->ret = 0;
    };
    return SimpleRequest(HSVC_BT_MSG_SYNC_CONTACTS, handler, result);
}

struct GetRecordsCallbackResult : CallbackResult
{
	std::vector<HsvcBtCallLogItem> &records;
	GetRecordsCallbackResult (std::vector<HsvcBtCallLogItem> &records, int ret = -1)
		: records(records)
		, CallbackResult(ret) {}

};

int BtApi::GetRecords(std::vector<HsvcBtCallLogItem> &records)
{
	GetRecordsCallbackResult result(records);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetRecordsCallbackResult *>((void *)request->opaque);
		HsvcBtGetCallLogResp *resp = (HsvcBtGetCallLogResp *)response->data;
		if (!resp) {
			return;
		}

		size_t count = resp->count;

		for (int i = 0; i < count; i++) {
			r->records.push_back(resp->items[i]);
		}
		
	};
	return SimpleRequest(HSVC_BT_MSG_GET_CALL_LOG, handler, result);
}

int BtApi::Dial(const char *number)
{
	HsvcBtDialReq *req = (HsvcBtDialReq *)::malloc(sizeof(HsvcBtDialReq));
	if (!req)
		return -ENOMEM;
	req->number[0] = '\0';
	strncat(req->number, number, sizeof(req->number));
	return SimpleRequest(HSVC_BT_MSG_DIAL, req, sizeof(*req));
}

int BtApi::AnswerPhone()
{
	return SimpleRequest(HSVC_BT_MSG_ANSWER_CALL);
}

int BtApi::HangUpPhone()
{
	return SimpleRequest(HSVC_BT_MSG_HANG_UP);
}

struct GetCallStatusResult : CallbackResult
{
	std::vector<int> &CallStatus;
	GetCallStatusResult(std::vector<int> &CallStatus, int ret = -1)
		: CallStatus(CallStatus)
		, CallbackResult(ret) {}
};

int BtApi::GetCallStatus(std::vector<int> &CallStatus)
{
	GetCallStatusResult result(CallStatus);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetCallStatusResult *>((void *)request->opaque);
		int *Status = (int *)response->data;
		if (!Status)
			return;
		r->CallStatus.assign(Status, Status + response->len / sizeof(int));

	};
	return SimpleRequest(HSVC_BT_MSG_GET_CALL_STATUS, handler, result);
}

int BtApi::GetCallingScoStatus(HsvcBtCallingScoStatus *status)
{
	if (!status)
		return -1;
	struct GetCallingScoStatusResult : CallbackResult
	{
		HsvcBtCallingScoStatus &status;
		GetCallingScoStatusResult(HsvcBtCallingScoStatus &s, int ret = -1)
			: status(s), CallbackResult(ret) {}
	} result(*status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetCallingScoStatusResult *>((void *)request->opaque);
		HsvcBtCallingScoStatus *s = (HsvcBtCallingScoStatus *)response->data;
		if (!s)
			return;
		r->status = *s;
	};
	return SimpleRequest(HSVC_BT_MSG_GET_CALLING_SCO_STATUS, handler, result);
}
int BtApi::NextMusic()
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_PLAY_CTRL, (void*)HSVC_BT_MUSIC_PLAY_NEXT, 0);
}

int BtApi::PrevMusic()
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_PLAY_CTRL, (void*)HSVC_BT_MUSIC_PLAY_PREV, 0);
}

int BtApi::PlayMusic()
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_PLAY_CTRL, (void*)HSVC_BT_MUSIC_CTRL_PLAY, 0);
}

int BtApi::PauseMusic()
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_PLAY_CTRL, (void*)HSVC_BT_MUSIC_CTRL_PAUSE, 0);
}

int BtApi::VolumeUp()
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_PLAY_CTRL, (void*)HSVC_BT_MUSIC_CTRL_VOLUME_UP, 0);
}

int BtApi::VolumeDown()
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_PLAY_CTRL, (void*)HSVC_BT_MUSIC_CTRL_VOLUME_DOWN, 0);
}

int BtApi::Reconnect()
{
	return SimpleRequest(HSVC_BT_MSG_RECONNECT_DEVICE);
}

struct GetPhoneNumberResult : CallbackResult
{
	std::string &number;
	GetPhoneNumberResult(std::string &number, int ret = -1)
		: number(number)
		, CallbackResult(ret) {}
};

int BtApi::GetPhoneNumber(std::string &number)
{
	GetPhoneNumberResult result(number);
	Handler handler = [](const Request *request, const Response *response)
	{

		auto *r = static_cast<GetPhoneNumberResult *>((void *)request->opaque);

		if (!response || !response->data)
			return;

		const size_t number_offset =
			offsetof(HsvcBtPhoneNumberResp, number);

		if (response->len < number_offset + 1)
			return;

		const auto *resp =
			static_cast<const HsvcBtPhoneNumberResp *>(response->data);

		size_t available = response->len - number_offset;
		size_t copy_len = resp->len;

		if (copy_len > available)
			copy_len = available;

		if (copy_len >= HSVC_BT_PHONE_NUMBER_COUNT)
			copy_len = HSVC_BT_PHONE_NUMBER_COUNT - 1;

		copy_len = strnlen(resp->number, copy_len);
		r->number.assign(resp->number, copy_len);
		r->ret = 0;
	};
	return SimpleRequest(HSVC_BT_MSG_GET_PHONENUMBER, handler, result);
}

struct GetBtMacResult : CallbackResult
{
	std::string &getmac;
	GetBtMacResult(std::string &getmac, int ret = -1)
		: getmac(getmac)
		, CallbackResult(ret) {}
};

int BtApi::GetBtMac(std::string &getmac)
{
	GetBtMacResult result(getmac);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetBtMacResult *>((void *)request->opaque);
		HsvcBtGetInfoResp *number = (HsvcBtGetInfoResp *)response->data;
		if (!number)
			return;
		r->getmac.assign(number->mac, number->mac + response->len);
	};
	return SimpleRequest(HSVC_BT_MSG_GET_INFO, handler, result);
}

int BtApi::SetBtDtmf(const char *dtmf)
{
	auto len = strlen(dtmf) + 1;
	char *req = (char *)::malloc(len);
	if (!req)
		return -ENOMEM;
	req[0] = '\0';
	strcat(req, dtmf);
	return SimpleRequest(HSVC_BT_MSG_DTMF_SEND, req, len);
}

int BtApi::SetAppTaskMode(int mode)
{
	return SimpleRequest(HSVC_BT_MSG_SET_APP_TASK_MODE, (void *)mode, 0);
}

struct GetBtDateTimeResult : CallbackResult
{
	HsvcBtGetDateTimeResp& dateTime;
	GetBtDateTimeResult(HsvcBtGetDateTimeResp& dateTime, int ret = -1)
		: dateTime(dateTime)
		, CallbackResult(ret) {}
};

int BtApi::GetDateTime(HsvcBtGetDateTimeResp& dateTime)
{
	GetBtDateTimeResult result(dateTime);

	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetBtDateTimeResult*>((void*)request->opaque);
		HsvcBtGetDateTimeResp *dateTime = (HsvcBtGetDateTimeResp *)response->data;
		if (!dateTime) return;
		memcpy(&r->dateTime, dateTime, sizeof(HsvcBtGetDateTimeResp));
		r->ret = 0;
	};

	return SimpleRequest(HSVC_BT_MSG_GET_DATE_TIME, handler, result);
}

int BtApi::SetSocDateTime(const HsvcBtGetDateTimeResp& dateTime)
{
	return SimpleRequest(HSVC_BT_MSG_SET_SOC_DATE_TIME,
		(void *)&dateTime, sizeof(dateTime));
}

int BtApi::GetSocDateTime(HsvcBtGetDateTimeResp& dateTime)
{
	GetBtDateTimeResult result(dateTime);

	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetBtDateTimeResult*>((void*)request->opaque);
		HsvcBtGetDateTimeResp *socDateTime =
			(HsvcBtGetDateTimeResp *)response->data;
		if (!socDateTime || response->len < sizeof(HsvcBtGetDateTimeResp))
			return;
		memcpy(&r->dateTime, socDateTime, sizeof(HsvcBtGetDateTimeResp));
		r->ret = 0;
	};

	return SimpleRequest(HSVC_BT_MSG_GET_SOC_DATE_TIME, handler, result);
}

int BtApi::FmtxOnoff(bool onoff)
{
	return SimpleRequest(HSVC_BT_MSG_FMTX_ONOFF, (void *)onoff, 0);
}

int BtApi::MuteSet(bool onoff)
{
	return SimpleRequest(HSVC_BT_MSG_MUTE_SET, (void *)onoff, 0);
}

int BtApi::FmtxSetFrequency(uint16_t freq)
{
	return SimpleRequest(HSVC_BT_MSG_FMTX_SET_FREQUENCY, (void *)freq, 0);
}

int BtApi::FmtxSetPower(uint8 power)
{
	return SimpleRequest(HSVC_BT_MSG_FMTX_SET_POWER, (void *)power, 0);
}

int BtApi::MusicTrackDetialsEnable(bool enable)
{
	return SimpleRequest(HSVC_BT_MSG_MUSIC_TRACK_DETIALS_ENABLED, (void*)enable, 0);
}

int BtApi::SpeakerphoneEnabled()
{
	return SimpleRequest(HSVC_BT_MSG_SPEAKERPHONE_ENABLED, (void*)0, 0);
}

int BtApi::Reboot()
{
	return SimpleRequest(HSVC_BT_MSG_BT_REBOOT, (void*)0, 0);
}

int BtApi::EqModeSet(uint8_t eq_mode)
{
	return SimpleRequest(HSVC_BT_MSG_BT_EQ_MODE_SET, (void *)eq_mode, 0);
}

int BtApi::SetHidConfig(void)
{
	return SimpleRequest(HSVC_BT_MSG_SET_HID_CONFIG);
}

int BtApi::HidRfOn(void)
{
	return SimpleRequest(HSVC_BT_MSG_BT_HID_RF_ON);
}

int BtApi::HidRfOff(void)
{
	return SimpleRequest(HSVC_BT_MSG_BT_HID_RF_OFF);
}
int BtApi::BtShutdownAck(void)
{
	return SimpleRequest(HSVC_BT_MSG_BT_SHUTDOWN_ACK, (void *)0, 0);
}

int BtApi::SetRfcomConnectMode(HsvcBtRfcomConnectMode mode)
{
	return SimpleRequest(HSVC_BT_MSG_RFCOM_CONNECT_MODE_SET, (void *)mode, 0);
}

int BtApi::PowerOff(void)
{
	return SimpleRequest(HSVC_BT_MSG_POWER_OFF, (void *)0, 0);
}

int BtApi::RfOn(void)
{
	return SimpleRequest(HSVC_BT_MSG_RF_ON);
}

int BtApi::RfOff(void)
{
	return SimpleRequest(HSVC_BT_MSG_RF_OFF);
}

struct GetEbikeMeterStatusResult : CallbackResult {
	HsvcBtEbikeMeterStatus &status;
	GetEbikeMeterStatusResult(HsvcBtEbikeMeterStatus &status, int ret = -1)
		: status(status)
		, CallbackResult(ret) {}
};

int BtApi::GetEbikeMeterStatus(HsvcBtEbikeMeterStatus &status)
{
	GetEbikeMeterStatusResult result(status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetEbikeMeterStatusResult *>((void *)request->opaque);
		if (!response->data || response->len < sizeof(HsvcBtEbikeMeterStatus)) {
			r->ret = (int)(intptr_t)response->data;
			return;
		}
		memcpy(&r->status, response->data, sizeof(HsvcBtEbikeMeterStatus));
		r->ret = 0;
	};
	return SimpleRequest(HSVC_BT_MSG_GET_EBIKE_METER_STATUS, handler, result);
}

struct GetEbikeLedStatusResult : CallbackResult
{
	HsvcBtEbikeLedStatus &status;
	GetEbikeLedStatusResult(HsvcBtEbikeLedStatus &status, int ret = -1)
		: status(status)
		, CallbackResult(ret) {}
};

int BtApi::GetEbikeLedStatus(HsvcBtEbikeLedStatus &status)
{
	GetEbikeLedStatusResult result(status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetEbikeLedStatusResult *>((void *)request->opaque);
		if (!response->data || response->len < sizeof(HsvcBtEbikeLedStatus)) {
			r->ret = (int)(intptr_t)response->data;
			return;
		}
		memcpy(&r->status, response->data, sizeof(HsvcBtEbikeLedStatus));
		r->ret = 0;
	};
	return SimpleRequest(HSVC_BT_MSG_GET_EBIKE_LED_STATUS, handler, result);
}

int BtApi::SetAudioPath(char path)
{
	return SimpleRequest(HSVC_BT_MSG_AUDIO_PATH_SET, (void *)path, 0);
}

int BtApi::GetAudioPath(char &path)
{
	return SimpleRequest(HSVC_BT_MSG_AUDIO_PATH_GET, (void *)&path, sizeof(char));
}

int BtApi::GetBackdetStatus(char &backdet)
{
	return SimpleRequest(HSVC_BT_MSG_BACKDET_GET, (void *)&backdet, sizeof(char));
}
struct OtaCheckResult : CallbackResult {
	std::string &found_path;
	OtaCheckResult(std::string &found_path, int ret = -1) : found_path(found_path), CallbackResult(ret)
	{
	}
};

int BtApi::OtaCheck(const char *path, std::string &found_path)
{
	HsvcBtOtaReq *req = (HsvcBtOtaReq *)::malloc(sizeof(HsvcBtOtaReq));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(HsvcBtOtaReq));
	if (path)
		strncpy(req->path, path, sizeof(req->path) - 1);

	OtaCheckResult result(found_path);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<OtaCheckResult *>((void *)request->opaque);
		HsvcBtOtaCheckResp *resp = (HsvcBtOtaCheckResp *)response->data;
		if (!resp)
			return;
		r->ret = resp->result;
		if (resp->result == 0) {
			r->found_path.assign(resp->path);
		}
	};
	return SimpleRequest(HSVC_BT_MSG_OTA_CHECK, handler, result, req, sizeof(*req));
}

int BtApi::OtaUpgrade(const char *path)
{
	HsvcBtOtaReq *req = (HsvcBtOtaReq *)::malloc(sizeof(HsvcBtOtaReq));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(HsvcBtOtaReq));
	if (path)
		strncpy(req->path, path, sizeof(req->path) - 1);
	return SimpleRequest(HSVC_BT_MSG_OTA_UPGRADE, req, sizeof(*req));
}

} // namespace HSVC
