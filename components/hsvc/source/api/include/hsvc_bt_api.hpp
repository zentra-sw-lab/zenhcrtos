#pragma once
#include "hsvc_api.hpp"
#include <vector>
#include <string>

namespace HSVC {

class BtApi : public BaseApi {
public:
	BtApi();
	~BtApi() = default;

	int OpenSession(void);
	int OpenRadioFreq(void);
	int CloseRadioFreq(void);
	int Search(void);
	int SearchAbort(void);
	int Disconnect(void);
	int Connect(const char *name, const char *mac);
	int Ignore(const char *name, const char *mac);
	int Ignore();
	int HidIgnore();
	int SetVolume(int volume);
	int SetCallingScoReport(int sco_status);
	int GetVolume(void);
	int SetDacGain(int gain);
	int GetDacGain(void);
	int SetAudioInputChannel(HsvcBtAudioChannel channel);
	HsvcBtAudioChannel GetAudioInputChannel(void);
	int GetLocalName(std::vector<char> &name);
	int SetLocalName(const char *name);
	int SetSlaveMode(void);
	int SetMasterMode(void);
	HsvcBtMode GetMode(void);
	HsvcBtModuleStatus GetStatus(void);
	int GetSavedDeviceList(std::vector<HsvcBtDeviceItem> &devices);
	int GetInquiryDeviceList(std::vector<HsvcBtDeviceItem> &devices);
	int SetExtioFunc(int pinpad, HsvcBtExtioFunc func);
	int GetExtioInputStatus(int pinpad);
	int SetExtioOutput(int pinpad, int value);
	int SetExtioPwm(int pinpad, int freq, int duty);
	int SetAudioOutputCtrl(HsvcBtAudioCtrl ctrl);
	int SetSignalChannel(const char *bitMap);
	int GetSignalChannel(std::vector<char> &bitMap);
	int GetMusicLyric(std::string &lyric);
	int GetMusicInfo(std::string &name, std::string &singer, std::string &album);
	int GetDeviceName(std::string &name);
	int GetContacts(std::vector<HsvcBtContactsItem> &contactsItems);
	int GetRecords(std::vector<HsvcBtCallLogItem> &records);
	int Dial(const char *number);
	int GetCallStatus(std::vector<int> &CallStatus);
	int GetCallingScoStatus(HsvcBtCallingScoStatus *status);
	int NextMusic();
	int PrevMusic();
	int PlayMusic();
	int PauseMusic();
	int AnswerPhone();
	int HangUpPhone();
	int Reconnect();
	int GetPhoneNumber(std::string &number);
	int GetBtMac(std::string &getmac);
	int SetBtDtmf(const char *dtmf);
	int SetAppTaskMode(int mode);
	int GetDateTime(HsvcBtGetDateTimeResp &dateTime);
	int SetSocDateTime(const HsvcBtGetDateTimeResp &dateTime);
	int GetSocDateTime(HsvcBtGetDateTimeResp &dateTime);
	int FmtxOnoff(bool onoff);
	int MuteSet(bool onoff);
	int FmtxSetFrequency(uint16_t freq);
	int FmtxSetPower(uint8 power);
	int VolumeUp();
	int VolumeDown();
	int MusicTrackDetialsEnable(bool enable);
	int SpeakerphoneEnabled();
	int GetBtInfo();
	int Reboot();
	int EqModeSet(uint8_t eq_mode);
	int BtShutdownAck(void);
	int PowerOff(void);
	int SetHidConfig(void);
	int HidRfOn(void);
	int HidRfOff(void);
	int SetRfcomConnectMode(HsvcBtRfcomConnectMode mode);
	int RfOn(void);
	int RfOff(void);
	int GetEbikeMeterStatus(HsvcBtEbikeMeterStatus &status);
	int GetEbikeLedStatus(HsvcBtEbikeLedStatus &status);
	int SetAudioPath(char path);
	int GetAudioPath(char &path);
	int GetBackdetStatus(char &backdet);
	int OtaCheck(const char *path, std::string &found_path);
	int OtaUpgrade(const char *path = NULL);
    private:
	// class ContactItem {
	// public:
	// 	std::string name;
	// 	std::string number;
	// 	bool match;
	// };
	// 	std::vector<ContactItem> contacts;

// private:
// 	void ContactsMatch(std::string match);
};

}  // namespace HSVC
#include "hsvc_api.hpp"
