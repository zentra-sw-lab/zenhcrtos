#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class AvApi : public BaseApi {
public:
	AvApi();
	~AvApi() = default;

	int OpenSession(uint32 sessionId);
	int OpenSession(uint32 sessionId, HsvcAvSetPlayerArgsReq &args);

	int Create(const char *uri, unsigned int numSubtt = 0, const char *const *subtt = nullptr,
		const char *uri2nd = nullptr, HsvcAvType avType = HSVC_AV_TYPE_UNSPECIFIED,
		unsigned int numExtAudio = 0, const char *const *extAudio = nullptr,
		const char *defaultAudioPath = nullptr);
	int Play(void);
	int CreateAndPlay(const char *uri, unsigned int numSubtt = 0, const char *const *subtt = nullptr,
		const char *uri2nd = nullptr, HsvcAvType avType = HSVC_AV_TYPE_UNSPECIFIED,
		unsigned int numExtAudio = 0, const char *const *extAudio = nullptr,
		const char *defaultAudioPath = nullptr);
	int Stop(void);
	int Stop(const HsvcAvStopReq& args);
	int Pause(void);
	int Resume(void);
	int Seek(unsigned int seconds);
	int SetPlayRate(float rate);
	int SetAudioTrack(int track);
	int SetVideoTrack(int track);
	int SetVideoEnable(bool enable);	// next video effect, If you want it to take effect immediately, you need to combine it with SetVideoTrack(-1)
	int SetSubttTrack(int track);
	unsigned int GetPosition(void);
	unsigned int GetDuration(void);
	int GetRotateType(void);

	struct GetAvInfoResult {
		uint32_t duration;
		int64_t fileSize;
		int64_t bitRate;
		bool isLive;
		int numOfVideo;
		int numOfAudio;
		int numOfSubtt;
		int currVideo;
		int currAudio;
		int currSubtt;
		std::vector<HsvcAvInfo> avInfo;
		void clear()
		{
			duration = 0;
			fileSize = 0;
			bitRate = 0;
			isLive = false;
			numOfVideo = 0;
			numOfAudio = 0;
			numOfSubtt = 0;
			currVideo = 0;
			currAudio = 0;
			currSubtt = 0;
			avInfo.clear();
		}
	};
	int GetAvInfo(GetAvInfoResult &avInfo);
	int GetCurrentVideoInfo(HsvcAvInfo &info);
	int GetMusicMetaInfo(HsvcAvGetMusicMetaInfoResp &info);
	int GetPhotoMetaInfo(HsvcAvGetPhotoMetaInfoResp &info);
	int GetAttachment(std::vector<unsigned char> &mjpg);

	struct TranscodeResult {
		TranscodeResult(const HsvcAvTranscodeResp &resp)
			: opaque(resp.opaque)
			, width(resp.width)
			, height(resp.height)
			, size(resp.size)
			, exifRotate(resp.exifRotate)
			, exifMirror(resp.exifMirror) {}
		uint32_t opaque;
		int width;
		int height;
		int size;
		int exifRotate;
		int exifMirror;
	};
	int TranscodeSync(HsvcAvTranscodeReq &inReq, TranscodeResult &out, std::vector<unsigned char> &data);
	int TranscodeAsync(HsvcAvTranscodeReq &inReq);
	int TranscodeAsyncWithPrio(HsvcAvTranscodeReq &inReq);
	int TranscodeAsyncSetQueueSize(int size);
	int TranscodeAsyncCancel(void);
	int TranscodeAsyncStop(void);
	int SpectrumStart(int numCol = 10, int refreshInterval = 100);
	int SpectrumStart(void);
	int SpectrumStop(void);
	int SetEffect(HsvcPhotoEffectType effect);
	int SetPhotoSwipeInteractive(bool enable);
	int SetPhotoSwipeProgress(int percent);
	int FinishPhotoSwipe(bool commit);
	int SetPhotoNeighbors(const char *prevUri, const char *nextUri);
	int PhotoForegroundDecoding(void);
	int SetDisplayMode(HsvcPhotoDisplayMode mode);
	int SetMultiGridMode(HsvcPhotoMultiGridMode grid);
	int PhotoClockwise(void);
	int PhotoAntiClockwise(void);
	int GetPhotoInfo(HsvcAvGetPhotoInfoResp &info);
	int SetPlayerArgs(HsvcAvSetPlayerArgsReq &req);
	int GetPlayerArgs(HsvcAvSetPlayerArgsReq &req);
	int GetlistIsEmpty(void);
};

}  // namespace HSVC
