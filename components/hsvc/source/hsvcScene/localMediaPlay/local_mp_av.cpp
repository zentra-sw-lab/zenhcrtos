#include "hsvc_local_mp.hpp"
#include <hsvc_av_api.hpp>
#include <cstring>

namespace HSVC::LOCAL_MP
{

static HsvcAvType GetMediaType(int typeFilter)
{
	/* 仅支持单类媒体 */
	if (typeFilter & HSVC_FMGR_FILE_TYPE_VIDEO) {
		return HSVC_AV_TYPE_VIDEO;
	} else if (typeFilter & HSVC_FMGR_FILE_TYPE_MUSIC) {
		return HSVC_AV_TYPE_MUSIC;
	} else if (typeFilter & HSVC_FMGR_FILE_TYPE_PHOTO) {
		return HSVC_AV_TYPE_PHOTO;
	}
	return HSVC_AV_TYPE_UNSPECIFIED;
}

static string &GetSkipStartFilePath(Av &av) { static string paths[2]; return (&av == SceneMgr::Instance().mBackAv) ? paths[1] : paths[0]; }

static int SwitchRepeatAllDir(Av &av, int delta)
{
	Fmgr *fmgr = SceneMgr::Instance().mFmgr;
	const vector<MediaDirInfo> *dirs = !fmgr ? nullptr
		: av.mAvType == HSVC_AV_TYPE_VIDEO ? &fmgr->mVideoCache.dirs
		: av.mAvType == HSVC_AV_TYPE_MUSIC ? &fmgr->mMusicCache.dirs
		: av.mAvType == HSVC_AV_TYPE_PHOTO ? &fmgr->mPhotoCache.dirs
		: nullptr;
	int currentDirIdx = -1, dirCount = dirs ? (int)dirs->size() : 0;
	if (!dirs || dirCount <= 0) return -1;
	for (int i = 0; i < dirCount; i++)
		if ((*dirs)[i].fullPath == av.mPlayListSession.mRootPath) { currentDirIdx = i; break; }
	if (currentDirIdx < 0) return -1;
	string oldRootPath = av.mPlayListSession.mRootPath;
	int oldSelectIdx = av.mPlayListSession.mSelectIdx;
	av.mPlayListSession.mFmgrApi.SetParams(MediaTypeToFileFilter(av.mAvType), false, 0xFFFFFFFFu, 0);
	for (int step = 1; step <= dirCount; step++) {
		int targetDirIdx = (currentDirIdx + delta * step + dirCount) % dirCount;
		const string &targetPath = (*dirs)[targetDirIdx].fullPath;
		if (av.mPlayListSession.UpdateList(targetPath.c_str(), 0) != 0 || av.mPlayListSession.mTotal == 0) continue;
		if (delta < 0) av.mPlayListSession.mSelectIdx = (int)av.mPlayListSession.mTotal - 1;
		return 0;
	}
	av.mPlayListSession.UpdateList(oldRootPath.c_str(), oldSelectIdx);
	return -1;
}

Av::Av(const char *avSessionName, const char *playlistSessionName)
	: mPlayMode(REPEAT_ALL), mLastSkipDirection(SKIP_NONE), mConsecutiveSkipCount(0),
	  mIsPlaying(false), mPlayListSession(playlistSessionName), mAvType(HSVC_AV_TYPE_UNSPECIFIED)
{
	mAvInfo.clear();
	memset(&mMusicInfo, 0, sizeof(mMusicInfo));
	for (int i = 0; i < HSVC_LOCAL_MP_MAX_SUBTT_NUM; i++) {
		mSubttPath_[i] = nullptr;
	}
	mSessionId = SAMGR_CreateSession(avSessionName);
	printf("[LOCAL_MP] TRACE: CreateSession for %s -> mSessionId=%ld\n", avSessionName, (long int)mSessionId);
	Init();
}

Av::~Av()
{
	for (int i = 0; i < HSVC_LOCAL_MP_MAX_SUBTT_NUM; i++) {
		if (mSubttPath_[i] != nullptr) {
			::free(mSubttPath_[i]);
		}
	}
	mIsPlaying = false;
	mAvInfo.clear();
	memset(&mMusicInfo, 0, sizeof(mMusicInfo));
	SAMGR_CloseSession(mSessionId);
}

void Av::ClearSkipStartPath()
{
	GetSkipStartFilePath(*this).clear();
}

void Av::Init()
{
	HsvcAvSetPlayerArgsReq req = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	mAvApi.OpenSession(mSessionId, req);
	// TODO: binder注册
}

int Av::GetPlayList(FmgrSessionMgr &other)
{
	unsigned int typeFilter, stopCount, flushThreshold;
	unsigned char isRecursiveScan;
	char currentPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	char nextPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	mPlayListSession.GetItemFullPath(currentPath);

	other.mFmgrApi.GetParams(typeFilter, isRecursiveScan, stopCount, flushThreshold);
	mAvType = GetMediaType(typeFilter);
	int ret = mPlayListSession.SyncOtherSession(other);
	if (ret != 0) {
		return ret;
	}

	mPlayListSession.GetItemFullPath(nextPath);
	if (strcmp(currentPath, nextPath) != 0) {
		mConsecutiveSkipCount = 0;
		if (mPendingSeekPosition >= 0) {
			printf("[LOCAL_MP] GetPlayList: file changed, clear pending seek %d (%s -> %s)\n",
			       mPendingSeekPosition, currentPath, nextPath);
		}
		mPendingSeekPosition = -1;
	}
	return 0;
}

int Av::Play()
{
	char path[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	mPlayListSession.GetItemFullPath(path);
	unsigned int numSubtt = mPlayListSession.mNumSubtt;

	printf("[LOCAL_MP] TRACE: Play() - sessionId=%lu, path=%s, mediaType=%d\n", mSessionId, path, mAvType);

	char subttPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	for (unsigned int i = 0; i < numSubtt; i++) {
		mPlayListSession.mFmgrApi.GetSubttItemFullPath(mPlayListSession.mSelectIdx, i, subttPath);
		if (mSubttPath_[i] != nullptr) {
			::free(mSubttPath_[i]);
		}
		mSubttPath_[i] = ::strdup(subttPath);
	}
	printf("[LOCAL_MP] play %s, subtt num: %u\n", path, numSubtt);
	int ret = mAvApi.CreateAndPlay(path, numSubtt, mSubttPath_, nullptr, mAvType);
	if (ret == 0) {
		mIsPlaying = true;
		SceneMgr::Instance().ResetZoom();
		SceneMgr::Instance().ApplyCustomPlayerArea();
	} else {
		printf("[LOCAL_MP] ERROR: Play failed with ret=%d\n", ret);
	}
	return ret;
}

int Av::Stop()
{
	mIsPlaying = false;
	return mAvApi.Stop();
}

int Av::StopKeepPic()
{
	mIsPlaying = false;
	return mAvApi.Stop({ .closeVp = 0, .fillBlack = 0 });
}

int Av::Pause()
{
	mIsPlaying = false;
	return mAvApi.Pause();
}

int Av::Resume()
{
	mIsPlaying = true;
	return mAvApi.Resume();
}

int Av::Next()
{
	printf("[LOCAL_MP] TRACE: Next() - sessionId=%lu, mode=%d, idx=%d/%d\n", mSessionId, mPlayMode,
	       mPlayListSession.mSelectIdx, mPlayListSession.mTotal);
	mLastSkipDirection = SKIP_FORWARD;
	if (mPlayMode == ONESHOT) {
		mPlayListSession.mSelectIdx++;
		if (mPlayListSession.mSelectIdx >= (int)mPlayListSession.mTotal) {
			mPlayListSession.mSelectIdx = 0;
		}
		return Stop();
	}
	if (mPlayMode == REPEAT_ONE) {
		return this->Play();
	}
	if (mPlayMode == SHUFFLE) {
		mPlayListSession.mSelectIdx = rand() % mPlayListSession.mTotal;
	} else {
		mPlayListSession.mSelectIdx++;
		if (mPlayListSession.mSelectIdx >= (int)mPlayListSession.mTotal) {
			if (mPlayMode == REPEAT_ALL && SwitchRepeatAllDir(*this, 1) == 0) return this->Play();
			mPlayListSession.mSelectIdx = 0;
		} else {
		}
	}
	return this->Play();
}

int Av::Prev()
{
	mLastSkipDirection = SKIP_BACKWARD;
	if (mPlayMode == ONESHOT) {
		mPlayListSession.mSelectIdx--;
		if (mPlayListSession.mSelectIdx < 0) {
			mPlayListSession.mSelectIdx = mPlayListSession.mTotal - 1;
		}
		return Stop();
	}
	if (mPlayMode == REPEAT_ONE) {
		return this->Play();
	}
	if (mPlayMode == SHUFFLE) {
		mPlayListSession.mSelectIdx = rand() % mPlayListSession.mTotal;
	} else {
		mPlayListSession.mSelectIdx--;
		if (mPlayListSession.mSelectIdx < 0) {
			if (mPlayMode == REPEAT_ALL && SwitchRepeatAllDir(*this, -1) == 0) return this->Play();
			mPlayListSession.mSelectIdx = mPlayListSession.mTotal - 1;
		} else {
		}
	}
	return this->Play();
}

int Av::Seek(unsigned int seconds)
{
	return mAvApi.Seek(seconds);
}

int Av::Rotate()
{
	if (mIsPlaying) {
		Pause();
	}
	return mAvApi.PhotoClockwise();
}

bool Av::ToggleShuffle()
{
	if (mPlayMode == SHUFFLE) {
		mPlayMode = REPEAT_ALL; // 关闭随机，默认切到全部循环
		return false;
	} else {
		mPlayMode = SHUFFLE;
		return true;
	}
}

void Av::CycleRepeatMode()
{
	// 如果当前是随机模式，先关闭随机
	if (mPlayMode == SHUFFLE) {
		mPlayMode = REPEAT_ALL;
	}
	// 循环切换: ONESHOT -> SEQUENTIAL -> REPEAT_ONE -> REPEAT_ALL -> ONESHOT
	switch (mPlayMode) {
	case ONESHOT:
		mPlayMode = SEQUENTIAL;
		break;
	case SEQUENTIAL:
		mPlayMode = REPEAT_ONE;
		break;
	case REPEAT_ONE:
		mPlayMode = REPEAT_ALL;
		break;
	case REPEAT_ALL:
		mPlayMode = ONESHOT;
		break;
	default:
		mPlayMode = REPEAT_ALL;
		break;
	}
}

bool Av::IsShuffle()
{
	return mPlayMode == SHUFFLE;
}

int Av::GetRepeatModeForUI()
{
	if (mPlayMode == SHUFFLE) {
		return ONESHOT;
	}
	return mPlayMode;
}

void Av::OpenVideoOutput(void)
{
	unsigned int position = mAvApi.GetPosition();
	bool isPlaying = mIsPlaying;
	int videoTrack = mAvInfo.currVideo;

	mAvApi.SetVideoEnable(true);
	mPendingSeekPosition = (int)position;
	this->Play();
	mAvApi.SetVideoTrack(videoTrack);

	if (!isPlaying) {
		this->Pause();
	}
}

void Av::CloseVideoOutput(void)
{
	printf("[LOCAL_MP] CloseVideoOutput: disabling video track\n");
	mAvApi.SetVideoTrack(-1);
	mAvApi.SetVideoEnable(false);
}

int Av::SkipBadFile()
{
	char fullPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	string &startPath = GetSkipStartFilePath(*this);
	int total = (int)mPlayListSession.mTotal;
	int delta = (mLastSkipDirection == SKIP_BACKWARD) ? -1 : 1;

	if (++mConsecutiveSkipCount >= 3) {
		printf("[LOCAL_MP] open-fail fuse tripped: %d consecutive bad files, stop session=%lu\n",
		       mConsecutiveSkipCount, (unsigned long)mSessionId);
		ClearSkipStartPath();
		mConsecutiveSkipCount = 0;
		return Stop();
	}
	if (total <= 0) return Stop();
	if (startPath.empty()) { mPlayListSession.GetItemFullPath(fullPath); startPath = fullPath; }
	mPlayListSession.mSelectIdx += delta;
	if (mPlayListSession.mSelectIdx < 0 || mPlayListSession.mSelectIdx >= total) {
		if (mPlayMode != REPEAT_ALL || SwitchRepeatAllDir(*this, delta) != 0)
			mPlayListSession.mSelectIdx = (mPlayListSession.mSelectIdx + total) % total;
	}
	mPlayListSession.GetItemFullPath(fullPath);
	if (startPath == fullPath) { startPath.clear(); return Stop(); }

	return this->Play();
}

} // namespace HSVC::LOCAL_MP
