#include "hsvc_local_mp.hpp"
#include <cstdio>
#include <hsvc_fmgr_api.hpp>
#include <cstdlib>
#include <cstring>
#include <set>
#include <ctime>

namespace HSVC::LOCAL_MP
{

static void FmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request);

static const unsigned int kFmgrNoStopCount = 0xFFFFFFFFu;
static const unsigned int kFmgrPreviewFlushThreshold = 500;
static const uint32_t kFmgrEventQueueLen = 128;
static const uint32_t kMediaDirFirstDisplayTimeoutMs = 400;
static const uint8_t kFmgrEventPriNormal = 0;
static const uint8_t kFmgrEventPriUrgent = 1;

extern "C" {
int32_t get_var_idv_local_mp_filelist_dir_update();
void set_var_idv_local_mp_filelist_dir_update(int32_t value);
int32_t get_var_idv_local_mp_filelist_playlist_update();
void set_var_idv_local_mp_filelist_playlist_update(int32_t value);
}

static uint64_t GetNowMs()
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static const char *GetPathBaseName(const char *path)
{
	const char *lastSlash = strrchr(path, '/');
	if (lastSlash && *(lastSlash + 1) != '\0') {
		return lastSlash + 1;
	}
	return path;
}

static bool IsHiddenDirPath(const string &dirPath)
{
	const char *baseName = GetPathBaseName(dirPath.c_str());
	return baseName[0] == '.';
}

static bool IsSystemNoiseDirPath(const string &dirPath)
{
	const char *baseName = GetPathBaseName(dirPath.c_str());
	return strcmp(baseName, ".Spotlight-V100") == 0 ||
	       strcmp(baseName, "Android") == 0 ||
	       strcmp(baseName, "LOST.DIR") == 0 ||
	       strcmp(baseName, "System Volume Information") == 0 ||
	       strcmp(baseName, "RECYCLE.BIN") == 0;
}

static bool ShouldSkipMediaDirPath(const string &dirPath)
{
	return IsHiddenDirPath(dirPath) || IsSystemNoiseDirPath(dirPath);
}

static bool QueuePutEvent(MQueueId queueId, const FmgrEvent &event, uint8_t pri, int timeout = 0)
{
	return QUEUE_Put(queueId, &event, pri, timeout) == EC_SUCCESS;
}

static bool QueueTryPopEvent(MQueueId queueId, FmgrEvent &event)
{
	return QUEUE_TryPop(queueId, &event, nullptr) == EC_SUCCESS;
}

/* FmgrSessionMgr */
FmgrSessionMgr::FmgrSessionMgr(const char *sessionName) : mSessionName_(sessionName)
{
	int32_t sessionId = SAMGR_CreateSession(sessionName);
	if (sessionId > 0)
		mFmgrApi.OpenSession(sessionId);
	printf("[LOCAL_MP] FmgrSessionMgr created: %s\n", sessionName);
}

FmgrSessionMgr::~FmgrSessionMgr()
{
	if ((int32_t)mFmgrApi.GetSessionId() > 0)
	SAMGR_CloseSession(mFmgrApi.GetSessionId());
}

int FmgrSessionMgr::UpdateList(const char *path, int defaultSelectIdx, int maxFetch)
{
	mRootPath = path;

	unsigned int typeFilter, stopCount, flushThreshold;
	unsigned char isRecursiveScan;
	mFmgrApi.GetParams(typeFilter, isRecursiveScan, stopCount, flushThreshold);
	mFmgrApi.SetParams(0, false, 0, 0);
	mFmgrApi.SetParams(typeFilter, isRecursiveScan, stopCount, flushThreshold);

	mFmgrApi.NewFileList(mRootPath.c_str(), mDirCount, mTotal);

	const unsigned int BATCH_SIZE = 200;
	mItems.clear();
	mItems.reserve(mTotal);

	unsigned int fetched = 0;
	unsigned int target_count = mTotal;
	if (maxFetch >= 0 && (unsigned int)maxFetch < mTotal) {
		target_count = (unsigned int)maxFetch;
	}

	while (fetched < target_count) {
		unsigned int remaining = target_count - fetched;
		unsigned int batchNum = (remaining > BATCH_SIZE) ? BATCH_SIZE : remaining;
		std::vector<HsvcFmgrItem> batch;
		mFmgrApi.GetItems(fetched, batchNum, batch);
		for (auto &item : batch) {
			mItems.push_back(std::move(item));
		}
		fetched += batch.size();
		if (batch.size() == 0 || batch.size() < batchNum) {
			break;
		}
	}

	mItemsUpdated++;
	mSelectIdx = defaultSelectIdx;
	return 0;
}

int FmgrSessionMgr::GetItemFullPath(char *fullPath)
{
	return mFmgrApi.GetItemFullPath(mSelectIdx, mNumSubtt, fullPath);
}

int FmgrSessionMgr::SyncOtherSession(FmgrSessionMgr &other)
{
	unsigned int typeFilter, stopCount, flushThreshold;
	unsigned char isRecursiveScan;
	other.mFmgrApi.GetParams(typeFilter, isRecursiveScan, stopCount, flushThreshold);
	mFmgrApi.SetParams(typeFilter, isRecursiveScan, stopCount, 0);

	string rootPath = other.mRootPath;
	if (rootPath.empty()) {
		char fullPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
		unsigned int numSubtt = 0;
		if (other.mFmgrApi.GetItemFullPath(other.mSelectIdx, numSubtt, fullPath) == 0) {
			char *lastSlash = ::strrchr(fullPath, '/');
			if (lastSlash) {
				*lastSlash = '\0';
				rootPath = fullPath;
			}
		}
		printf("[LOCAL_MP] SyncOtherSession: extracted rootPath = %s\n", rootPath.c_str());
	}
	if (rootPath.empty()) {
		printf("[LOCAL_MP] SyncOtherSession: empty rootPath, skip UpdateList\n");
		return -1;
	}

	UpdateList(rootPath.c_str(), other.mSelectIdx);
	return 0;
}

/* Fmgr */
Fmgr::Fmgr(string rootPath, int fileFilter, bool loadMediaDirsOnInit)
	: mRootPath(rootPath), mInitFileFilter(fileFilter), mMediaScanType(fileFilter),
	  mLoadMediaDirsEnabled(loadMediaDirsOnInit), mLoadMediaDirsRequested(false), mSubscribed(false),
	  mDirSession(HSVC_LOCAL_MP_SESSION_NAME_DIRLIST), mFilePreviewSession(HSVC_LOCAL_MP_SESSION_NAME_FILELIST),
	  mMediaDirSession(HSVC_LOCAL_MP_SESSION_NAME_MEDIADIR_SCAN),
	  mSelectedMediaDirIdx(-1), mCurrentMediaType(fileFilter)
{
	SceneMgr::Instance().RestoreFmgrMediaCaches(*this);
	mEventQueue = QUEUE_Create("hsvc_local_mp_fmgr", sizeof(FmgrEvent), kFmgrEventQueueLen);
	if (mEventQueue) {
		if (pthread_create(&mEventThread, nullptr, EventThreadEntry, this) == 0) {
			mEventThreadValid = true;
		}
	}
	Init();
}

Fmgr::~Fmgr()
{
	Shutdown();
}

int Fmgr::ChangeMediaType(int type)
{
	printf("[LOCAL_MP] ChangeMediaType: type=%d\n", type);
	if (IsBackendThread()) {
		DoChangeMediaType(type);
		return 0;
	}

	FmgrEvent event = {};
	event.type = FmgrEventType::CHANGE_MEDIA_TYPE;
	event.intValue = type;
	EnqueueEvent(event);
	return 0;
}

int Fmgr::UpdateSelectDirItem(int selectDirIdx)
{
	mDirSession.mSelectIdx = selectDirIdx;
	char path[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	if (mDirSession.GetItemFullPath(path) != 0) {
		printf("[LOCAL_MP] Failed to get path for dir index %d\n", mDirSession.mSelectIdx);
		return -1;
	}
	printf("[LOCAL_MP] select index=%d, path=%s\n", selectDirIdx, path);

	ResetFilePreviewState();
	mFilePreviewSession.UpdateList(path, 0, 32);
	return 0;
}

int Fmgr::UpdateSelectPreviewFileItem(int selectIdx)
{
	mFilePreviewSession.mSelectIdx = selectIdx;
	return 0;
}

void Fmgr::Init()
{
	if (IsBackendThread()) {
		DoInit();
		return;
	}

	FmgrEvent event = {};
	event.type = FmgrEventType::INIT;
	EnqueueEvent(event);
}

bool Fmgr::IsBackendThread() const
{
	if (!mEventThreadValid) {
		return false;
	}
	return pthread_equal(pthread_self(), mEventThread) != 0;
}

uint32_t Fmgr::GetScanToken(void) const
{
	return mScanToken.load();
}

bool Fmgr::ShouldEnqueueFilePreviewNotify(const HsvcFmgrNotifyTopic &notify)
{
	if (notify.notifyType == HSVC_FMGR_NOTIFY_SCAN_FINISHED) {
		return true;
	}
	uint64_t now = GetNowMs();
	if (now - mLastFilePreviewNotifyEnqueueMs < 50) {
		return false;
	}
	mLastFilePreviewNotifyEnqueueMs = now;
	return true;
}

void Fmgr::DropQueuedEvents(bool dropMediaDirNotify, bool dropSelect, bool dropChange)
{
	if (!mEventQueue) {
		return;
	}
	std::vector<FmgrEvent> kept;
	FmgrEvent ev = {};
	while (QueueTryPopEvent(mEventQueue, ev)) {
		bool drop = false;
		if (dropSelect && ev.type == FmgrEventType::SELECT_MEDIA_DIR) {
			drop = true;
		} else if (dropChange && ev.type == FmgrEventType::CHANGE_MEDIA_TYPE) {
			drop = true;
		} else if (dropChange && ev.type == FmgrEventType::CONTINUE_MEDIA_DIR_SCAN) {
			drop = true;
		} else if (dropMediaDirNotify && ev.type == FmgrEventType::FMGR_NOTIFY &&
			   ev.notify.sessionId == mMediaDirSession.mFmgrApi.GetSessionId()) {
			drop = true;
		}
		if (!drop) {
			kept.push_back(ev);
		}
	}
	for (auto &ev : kept) {
		QueuePutEvent(mEventQueue, ev, kFmgrEventPriNormal);
	}
}

void *Fmgr::EventThreadEntry(void *arg)
{
	Fmgr *self = static_cast<Fmgr *>(arg);
	if (!self) {
		return nullptr;
	}
	while (!self->mIsShuttingDown.load()) {
		FmgrEvent event = {};
		if (QUEUE_Pop(self->mEventQueue, &event, nullptr, -1) != EC_SUCCESS) {
			continue;
		}
		if (event.type == FmgrEventType::SHUTDOWN) {
			break;
		}
		self->ProcessEvent(event);
	}
	return nullptr;
}

bool Fmgr::EnqueueEvent(const FmgrEvent &event)
{
	if (!mEventQueue || mIsShuttingDown) {
		return false;
	}
	bool isFilePreviewNotify = (event.type == FmgrEventType::FMGR_NOTIFY &&
				    event.notify.sessionId == mFilePreviewSession.mFmgrApi.GetSessionId());
	bool urgent = (event.type == FmgrEventType::SELECT_MEDIA_DIR ||
		       event.type == FmgrEventType::CHANGE_MEDIA_TYPE ||
		       event.type == FmgrEventType::FETCH_MORE_FILES ||
		       isFilePreviewNotify);

	if (isFilePreviewNotify && !ShouldEnqueueFilePreviewNotify(event.notify)) {
		return false;
	}

	uint8_t pri = urgent ? kFmgrEventPriUrgent : kFmgrEventPriNormal;
	if (QueuePutEvent(mEventQueue, event, pri)) {
		return true;
	}

	if (urgent) {
		DropQueuedEvents(true, true, true);
		return QueuePutEvent(mEventQueue, event, kFmgrEventPriUrgent);
	}

	return false;
}

void Fmgr::Shutdown()
{
	if (mIsShuttingDown.exchange(true)) {
		return;
	}

	printf("[LOCAL_MP] Shutdown: stopping all sessions...\n");

	if (mEventQueue) {
		FmgrEvent ev = {};
		while (QueueTryPopEvent(mEventQueue, ev)) {
		}

		FmgrEvent event = {};
		event.type = FmgrEventType::SHUTDOWN;
		QueuePutEvent(mEventQueue, event, kFmgrEventPriUrgent);
	}

	if (mEventThreadValid) {
		pthread_join(mEventThread, nullptr);
		mEventThreadValid = false;
		mEventThread = 0;
	}
	CancelMediaDirScan();
	mFilePreviewSession.mFmgrApi.DeleteList();
	mDirSession.mFmgrApi.DeleteList();
	if (mEventQueue) {
		QUEUE_Destroy(mEventQueue);
		mEventQueue = nullptr;
	}

	printf("[LOCAL_MP] Shutdown: complete\n");
}

void Fmgr::ProcessEvent(const FmgrEvent &event)
{
	if (mIsShuttingDown && event.type != FmgrEventType::SHUTDOWN) {
		return;
	}
	switch (event.type) {
	case FmgrEventType::INIT:
		DoInit();
		break;
	case FmgrEventType::CHANGE_MEDIA_TYPE:
		DoChangeMediaType(event.intValue);
		break;
	case FmgrEventType::LOAD_MEDIA_DIRS:
		mLoadMediaDirsRequested.store(false);
		if (!mLoadMediaDirsEnabled.exchange(true))
			LoadMediaDirs(mCurrentMediaType);
		break;
	case FmgrEventType::SELECT_MEDIA_DIR:
		DoSelectMediaDir(event.intValue);
		break;
	case FmgrEventType::FETCH_MORE_FILES:
		DoFetchMoreFiles(event.startId, event.count);
		break;
	case FmgrEventType::CONTINUE_MEDIA_DIR_SCAN:
		if (event.scanToken != mScanToken.load()) {
			break;
		}
		ScanNextPendingDir();
		break;
	case FmgrEventType::FMGR_NOTIFY:
		if (event.scanToken != mScanToken.load()) {
			break;
		}
		if (event.notify.sessionId == mFilePreviewSession.mFmgrApi.GetSessionId()) {
			HandleFilePreviewNotify(event.notify);
		}
		break;
	case FmgrEventType::SHUTDOWN:
	default:
		break;
	}
}

void Fmgr::DoInit()
{
	mDirSession.mFmgrApi.SetParams(HSVC_FMGR_FILE_TYPE_DIR, true);
	mFilePreviewSession.mFmgrApi.SetParams(mInitFileFilter, false);
	ResetFilePreviewState();

	printf("[LOCAL_MP] Fmgr initialized\n");

	if (mLoadMediaDirsEnabled.load()) {
	LoadMediaDirs(mInitFileFilter);
	} else {
		printf("[LOCAL_MP] Media directory scan deferred for full playlist mode\n");
	}
}

void Fmgr::DoChangeMediaType(int type)
{
	if (type == mCurrentMediaType) {
		printf("[LOCAL_MP] DoChangeMediaType: ignore duplicated type=%d\n", type);
		return;
	}

	mCurrentMediaType = type;
	mSelectedMediaDirIdx = -1;
	mMediaDirs.clear();
	UpdateMediaDirsView();

	unsigned int fileFilter = MediaTypeToFileFilter(type);

	CancelMediaDirScan();
	mFilePreviewSession.mFmgrApi.DeleteList();
	mFilePreviewSession.mItems.clear();
	mFilePreviewSession.mTotal = 0;
	mFilePreviewSession.mDirCount = 0;
	mFilePreviewSession.mItemsUpdated++;
	mFilePreviewSession.mSelectIdx = 0;
	ResetFilePreviewState();
	UpdateFileItemsView();
	int32_t playlistVer = get_var_idv_local_mp_filelist_playlist_update();
	set_var_idv_local_mp_filelist_playlist_update(playlistVer + 1);
	int32_t dirVer = get_var_idv_local_mp_filelist_dir_update();
	set_var_idv_local_mp_filelist_dir_update(dirVer + 1);

	mFilePreviewSession.mFmgrApi.SetParams(fileFilter, false, kFmgrNoStopCount, kFmgrPreviewFlushThreshold);

	if (mLoadMediaDirsEnabled.load())
	LoadMediaDirs(type);
	else
		printf("[LOCAL_MP] Media directory scan remains deferred: type=%d\n", type);
}

void Fmgr::DoSelectMediaDir(int dirIdx)
{
	if (dirIdx < 0 || dirIdx >= (int)mMediaDirs.size()) {
		printf("[LOCAL_MP] SelectMediaDir: invalid index %d\n", dirIdx);
		return;
	}

	mSelectedMediaDirIdx = dirIdx;
	const string &targetPath = mMediaDirs[dirIdx].fullPath;

	printf("[LOCAL_MP] SelectMediaDir: idx=%d, path=%s\n", dirIdx, targetPath.c_str());

	StartFilePreviewScan(targetPath.c_str());
}

void Fmgr::UpdateMediaDirsView(void)
{
	auto newView = std::make_shared<vector<MediaDirInfo>>(mMediaDirs);
	pthread_mutex_lock(&mViewMutex);
	mMediaDirsView = newView;
	pthread_mutex_unlock(&mViewMutex);
}

void Fmgr::UpdateFileItemsView(void)
{
	auto newView = std::make_shared<vector<HsvcFmgrItem>>(mFilePreviewSession.mItems);
	pthread_mutex_lock(&mViewMutex);
	mFileItemsView = newView;
	pthread_mutex_unlock(&mViewMutex);
}

void Fmgr::DoFetchMoreFiles(uint32_t startId, uint32_t count)
{
	if (count == 0 || startId < mFilePreviewSession.mItems.size()) {
		return;
	}
	std::vector<HsvcFmgrItem> batch;
	mFilePreviewSession.mFmgrApi.GetItems(startId, count, batch);
	if (batch.empty()) {
		return;
	}
	for (auto &item : batch) {
		mFilePreviewSession.mItems.push_back(std::move(item));
	}
	mFilePreviewSession.mItemsUpdated++;
	UpdateFileItemsView();
	int32_t playlistVer = get_var_idv_local_mp_filelist_playlist_update();
	set_var_idv_local_mp_filelist_playlist_update(playlistVer + 1);
}

void Fmgr::RequestFetchMoreFiles(uint32_t startId, uint32_t count)
{
	if (IsBackendThread()) {
		DoFetchMoreFiles(startId, count);
		return;
	}
	FmgrEvent event = {};
	event.type = FmgrEventType::FETCH_MORE_FILES;
	event.startId = startId;
	event.count = count;
	EnqueueEvent(event);
}

void Fmgr::LoadAllDirs(void)
{
	printf("[LOCAL_MP] Loading all directories\n");
	mDirSession.UpdateList(this->mRootPath.c_str(), 0);
}

int Fmgr::LoadMediaDirs(int mediaType)
{
	mCurrentMediaType = mediaType;
	printf("[LOCAL_MP] LoadMediaDirs: mediaType=%d\n", mediaType);

	unsigned int fileFilter = MediaTypeToFileFilter(mediaType);
	MediaCategoryCache &cache = GetCacheByMediaType(mediaType);

	mFilePreviewSession.mFmgrApi.SetParams(fileFilter, false, kFmgrNoStopCount, kFmgrPreviewFlushThreshold);

	bool shouldSelect = false;
	if (!cache.dirs.empty()) {
		printf("[LOCAL_MP] Using cached dirs: %ld items\n", (long int)cache.dirs.size());
		mMediaDirs = cache.dirs;
		mSelectedMediaDirIdx = -1;
		UpdateMediaDirsView();
		shouldSelect = !mMediaDirs.empty();
	}

	if (shouldSelect) {
		DoSelectMediaDir(0);
	}

	if (!cache.isComplete) {
		printf("[LOCAL_MP] Starting async media dir scan\n");
		StartAsyncMediaDirScan(mediaType);
	}

	return 0;
}

int Fmgr::SelectMediaDir(int dirIdx)
{
	if (IsBackendThread()) {
		DoSelectMediaDir(dirIdx);
		return 0;
	}

	FmgrEvent event = {};
	event.type = FmgrEventType::SELECT_MEDIA_DIR;
	event.intValue = dirIdx;
	EnqueueEvent(event);
	return 0;
}

int Fmgr::GetMediaDirCount(void)
{
	auto dirs = GetMediaDirsView();
	return dirs ? (int)dirs->size() : 0;
}

const char *Fmgr::GetMediaDirName(int idx)
{
	auto dirs = GetMediaDirsView();
	if (!dirs || idx < 0 || idx >= (int)dirs->size()) {
		return "";
	}
	return (*dirs)[idx].displayName.c_str();
}

int Fmgr::GetCurrentMediaType(void)
{
	return mCurrentMediaType;
}

int Fmgr::GetSelectedDirIdx(void)
{
	return mSelectedMediaDirIdx;
}

std::shared_ptr<vector<MediaDirInfo>> Fmgr::GetMediaDirsView(void) const
{
	pthread_mutex_lock(&mViewMutex);
	auto result = mMediaDirsView ? mMediaDirsView : std::make_shared<vector<MediaDirInfo>>();
	pthread_mutex_unlock(&mViewMutex);
	return result;
}

std::shared_ptr<vector<HsvcFmgrItem>> Fmgr::GetFileItemsView(void) const
{
	pthread_mutex_lock(&mViewMutex);
	auto result = mFileItemsView ? mFileItemsView : std::make_shared<vector<HsvcFmgrItem>>();
	pthread_mutex_unlock(&mViewMutex);
	return result;
}

void Fmgr::ClearAllMediaCaches(void)
{
	mPreserveMediaCaches = false;
	mMusicCache.Reset();
	mVideoCache.Reset();
	mPhotoCache.Reset();
	printf("[LOCAL_MP] All media caches cleared\n");
}
bool Fmgr::ShouldPreserveMediaCaches(void) const
{
	return mPreserveMediaCaches;
}

MediaCategoryCache &Fmgr::GetCacheByMediaType(int mediaType)
{
	switch (mediaType) {
	case HSVC_AV_TYPE_VIDEO:
		return mVideoCache;
	case HSVC_AV_TYPE_MUSIC:
		return mMusicCache;
	case HSVC_AV_TYPE_PHOTO:
		return mPhotoCache;
	default:
		return mMusicCache;
	}
}

void Fmgr::EnqueueContinueMediaDirScan(uint32_t token)
{
	FmgrEvent event = {};
	event.type = FmgrEventType::CONTINUE_MEDIA_DIR_SCAN;
	event.scanToken = token;
	EnqueueEvent(event);
}

int Fmgr::ProbeDirOneLevel(const string &dirPath, vector<string> &childDirs, bool &hasDirectMedia)
{
	childDirs.clear();
	hasDirectMedia = false;

	unsigned int fileFilter = MediaTypeToFileFilter(mMediaScanType);
	unsigned int combinedFilter = HSVC_FMGR_FILE_TYPE_DIR | fileFilter;

	mMediaDirSession.mFmgrApi.SetParams(combinedFilter, false, 0, 0);

	unsigned int dirCount = 0;
	unsigned int totalCount = 0;
	int ret = mMediaDirSession.mFmgrApi.NewFileList(dirPath.c_str(), dirCount, totalCount);
	if (ret != 0) {
		printf("[LOCAL_MP] ProbeDirOneLevel: NewFileList failed, path=%s, ret=%d\n",
		       dirPath.c_str(), ret);
		mMediaDirSession.mFmgrApi.DeleteList();
		return ret;
	}

	hasDirectMedia = totalCount > dirCount;

	static const unsigned int kMediaDirProbeBatch = 128;
	unsigned int fetched = 0;
	while (fetched < dirCount) {
		unsigned int batchCount = dirCount - fetched;
		if (batchCount > kMediaDirProbeBatch) {
			batchCount = kMediaDirProbeBatch;
		}

		vector<HsvcFmgrItem> batch;
		mMediaDirSession.mFmgrApi.GetItems(fetched, batchCount, batch);
		if (batch.empty()) {
			break;
		}

		for (size_t i = 0; i < batch.size(); ++i) {
			if (batch[i].type != HSVC_FMGR_FILE_TYPE_DIR) {
				continue;
			}

			char subDirPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
			unsigned int numSubtt = 0;
			unsigned int itemIndex = fetched + (unsigned int)i;
			if (mMediaDirSession.mFmgrApi.GetItemFullPath(itemIndex, numSubtt, subDirPath) != 0) {
				printf("[LOCAL_MP] ProbeDirOneLevel: GetItemFullPath failed, parent=%s, item=%u\n",
				       dirPath.c_str(), itemIndex);
				continue;
			}

			if (subDirPath[0] == '\0' || dirPath == subDirPath) {
				continue;
			}

			/* 过滤隐藏/系统噪音目录，避免首屏被无效目录树拖慢 */
			if (ShouldSkipMediaDirPath(subDirPath)) {
				continue;
			}

			if (mScanContext.queuedDirSet.insert(subDirPath).second) {
				childDirs.push_back(subDirPath);
			}
		}

		fetched += (unsigned int)batch.size();
		if (batch.size() < batchCount) {
			break;
		}
	}

	mMediaDirSession.mFmgrApi.DeleteList();
	return 0;
}

int Fmgr::EnsureMediaDirsLoaded(void)
{
	if (mLoadMediaDirsEnabled.load() || mLoadMediaDirsRequested.exchange(true))
		return 0;
	if (IsBackendThread()) {
		mLoadMediaDirsRequested.store(false);
		mLoadMediaDirsEnabled.store(true);
		return LoadMediaDirs(mCurrentMediaType);
	}
	FmgrEvent event = {};
	event.type = FmgrEventType::LOAD_MEDIA_DIRS;
	if (!EnqueueEvent(event)) {
		mLoadMediaDirsRequested.store(false);
		return -1;
	}
	return 0;
}
void Fmgr::CommitHitDir(const string &dirPath)
{
	MediaCategoryCache &cache = GetCacheByMediaType(mMediaScanType);
	if (!cache.dirSet.insert(dirPath).second) {
		return;
	}

	MediaDirInfo info;
	info.fullPath = dirPath;

	const char *lastSlash = strrchr(dirPath.c_str(), '/');
	if (lastSlash && *(lastSlash + 1) != '\0') {
		info.displayName = lastSlash + 1;
	} else {
		info.displayName = dirPath;
	}

	cache.dirs.push_back(info);

	if (!mScanContext.firstDisplayDone) {
		if (cache.dirs.size() >= kMediaDirFirstDisplayTarget) {
			mScanContext.firstDisplayDone = true;
			mMediaDirs = cache.dirs;
			UpdateMediaDirsView();
			int32_t ver = get_var_idv_local_mp_filelist_dir_update();
			set_var_idv_local_mp_filelist_dir_update(ver + 1);
			if (!(mSelectedMediaDirIdx >= 0 && mSelectedMediaDirIdx < (int)mMediaDirs.size()) &&
			    !mMediaDirs.empty()) {
				DoSelectMediaDir(0);
			}
			printf("[LOCAL_MP] First display: %ld dirs\n", (long int)cache.dirs.size());
		}
		return;
	}

	if (cache.dirs.size() > mMediaDirs.size()) {
		size_t pendingUpdate = cache.dirs.size() - mMediaDirs.size();
		if (pendingUpdate >= kMediaDirUpdateThreshold) {
			mMediaDirs = cache.dirs;
			UpdateMediaDirsView();
			int32_t ver = get_var_idv_local_mp_filelist_dir_update();
			set_var_idv_local_mp_filelist_dir_update(ver + 1);
			if (!(mSelectedMediaDirIdx >= 0 && mSelectedMediaDirIdx < (int)mMediaDirs.size()) &&
			    !mMediaDirs.empty()) {
				DoSelectMediaDir(0);
			}
			printf("[LOCAL_MP] Incremental update: %ld dirs\n", (long int)cache.dirs.size());
		}
	}
}

void Fmgr::FinalizeMediaDirScan(void)
{
	MediaCategoryCache &cache = GetCacheByMediaType(mMediaScanType);
	cache.isComplete = true;
	mScanContext.isScanning = false;

	if (!cache.dirs.empty()) {
		bool needPublish = !mScanContext.firstDisplayDone || mMediaDirs.size() != cache.dirs.size();
		if (needPublish) {
			mMediaDirs = cache.dirs;
			UpdateMediaDirsView();
			int32_t ver = get_var_idv_local_mp_filelist_dir_update();
			set_var_idv_local_mp_filelist_dir_update(ver + 1);
		}

		if (!(mSelectedMediaDirIdx >= 0 && mSelectedMediaDirIdx < (int)mMediaDirs.size())) {
			DoSelectMediaDir(0);
		}
	} else {
		bool dirChanged = !mMediaDirs.empty();
		mMediaDirs.clear();
		mSelectedMediaDirIdx = -1;
		UpdateMediaDirsView();

		mFilePreviewSession.mFmgrApi.DeleteList();
		mFilePreviewSession.mItems.clear();
		mFilePreviewSession.mTotal = 0;
		mFilePreviewSession.mDirCount = 0;
		mFilePreviewSession.mItemsUpdated++;
		mFilePreviewSession.mSelectIdx = 0;
		ResetFilePreviewState();
		UpdateFileItemsView();

		if (dirChanged) {
			int32_t dirVer = get_var_idv_local_mp_filelist_dir_update();
			set_var_idv_local_mp_filelist_dir_update(dirVer + 1);
		}
		int32_t playlistVer = get_var_idv_local_mp_filelist_playlist_update();
		set_var_idv_local_mp_filelist_playlist_update(playlistVer + 1);
	}

	printf("[LOCAL_MP] Media dir scan complete: type=%d, dirs_found=%ld, view_count=%ld\n",
	       mMediaScanType, (long int)cache.dirs.size(), (long int)mMediaDirs.size());

	mScanContext.Reset();
}

void Fmgr::PushChildTasksDirectoryFirst(const vector<string> &childDirs, bool hasDirectMedia, const string &dirPath)
{
	/* 目录优先：先压当前目录命中提交，再逆序压子目录，LIFO 执行时会先跑子目录 */
	if (hasDirectMedia) {
		mScanContext.pendingTasks.push_back({ MediaDirTaskType::CommitHitDir, dirPath });
	}

	for (auto it = childDirs.rbegin(); it != childDirs.rend(); ++it) {
		mScanContext.pendingTasks.push_back({ MediaDirTaskType::ScanDir, *it });
	}
}

void Fmgr::StartAsyncMediaDirScan(int mediaType)
{
	if (mScanContext.isScanning) {
		printf("[LOCAL_MP] Media dir scan already in progress for type=%d\n", mediaType);
		return;
	}

	CancelMediaDirScan();

	bool hasExistingDisplay = !mMediaDirs.empty();
	mScanContext.Reset();
	mScanContext.isScanning = true;
	mScanContext.firstDisplayDone = hasExistingDisplay;

	MediaCategoryCache &cache = GetCacheByMediaType(mediaType);
	cache.Reset();

	printf("[LOCAL_MP] Starting media dir scan (directory-first, internal-event driven) for type=%d\n",
	       mediaType);
	mMediaScanType = mediaType;
	uint32_t token = mScanToken.fetch_add(1) + 1;
	mScanContext.firstDisplayDeadlineMs = GetNowMs() + kMediaDirFirstDisplayTimeoutMs;

	mScanContext.pendingTasks.push_back({ MediaDirTaskType::ScanDir, mRootPath });
	mScanContext.queuedDirSet.insert(mRootPath);

	EnqueueContinueMediaDirScan(token);
}

void Fmgr::CancelMediaDirScan(void)
{
	if (mScanContext.isScanning) {
		mScanContext.isScanning = false;
	}
	long int sessionId = (long int)mMediaDirSession.mFmgrApi.GetSessionId();
	if (sessionId > 0) {
		mMediaDirSession.mFmgrApi.DeleteList();
	}
	mScanContext.Reset();
}

void Fmgr::ScanNextPendingDir(void)
{
	if (!mScanContext.isScanning) {
		return;
	}

	if (mScanContext.pendingTasks.empty()) {
		FinalizeMediaDirScan();
		return;
	}

	MediaDirTask task = mScanContext.pendingTasks.back();
	mScanContext.pendingTasks.pop_back();

	switch (task.type) {
	case MediaDirTaskType::ScanDir: {
		vector<string> childDirs;
		bool hasDirectMedia = false;
		if (ProbeDirOneLevel(task.path, childDirs, hasDirectMedia) == 0) {
			PushChildTasksDirectoryFirst(childDirs, hasDirectMedia, task.path);
		}
		break;
	}
	case MediaDirTaskType::CommitHitDir:
		CommitHitDir(task.path);
		break;
	default:
		break;
	}

	if (!mScanContext.firstDisplayDone) {
		MediaCategoryCache &cache = GetCacheByMediaType(mMediaScanType);
		uint64_t nowMs = GetNowMs();
		if (!cache.dirs.empty() && mScanContext.firstDisplayDeadlineMs != 0 &&
		    nowMs >= mScanContext.firstDisplayDeadlineMs) {
			mScanContext.firstDisplayDone = true;
			mMediaDirs = cache.dirs;
			UpdateMediaDirsView();
			int32_t ver = get_var_idv_local_mp_filelist_dir_update();
			set_var_idv_local_mp_filelist_dir_update(ver + 1);
			if (!(mSelectedMediaDirIdx >= 0 && mSelectedMediaDirIdx < (int)mMediaDirs.size()) &&
			    !mMediaDirs.empty()) {
				DoSelectMediaDir(0);
			}
			printf("[LOCAL_MP] First display timeout fallback: dirs=%ld, timeout=%u\n",
			       (long int)cache.dirs.size(), (unsigned int)kMediaDirFirstDisplayTimeoutMs);
		}
	}

	if (mScanContext.pendingTasks.empty()) {
		FinalizeMediaDirScan();
		return;
	}

	EnqueueContinueMediaDirScan(mScanToken.load());
}

void Fmgr::HandleFilePreviewNotify(const HsvcFmgrNotifyTopic &notify)
{
	if (notify.notifyType != HSVC_FMGR_NOTIFY_LIST_UPDATED &&
	    notify.notifyType != HSVC_FMGR_NOTIFY_SCAN_FINISHED) {
		return;
	}

	const uint32_t MAX_REASONABLE_COUNT = 1000000;
	if (notify.totalCount > MAX_REASONABLE_COUNT) {
		printf("[LOCAL_MP] WARNING: Invalid totalCount=%ld, ignoring\n", (long int)notify.totalCount);
		return;
	}

	mFilePreviewSession.mTotal = notify.totalCount;

	if (notify.notifyType == HSVC_FMGR_NOTIFY_LIST_UPDATED) {
		if (!mFilePreviewFirstBatchLoaded && notify.totalCount > 0) {
			const uint32_t INITIAL_FETCH = 30;
			uint32_t fetch_count =
				(notify.totalCount > INITIAL_FETCH) ? INITIAL_FETCH : notify.totalCount;
			mFilePreviewSession.mItems.clear();
			mFilePreviewSession.mFmgrApi.GetItems(0, fetch_count, mFilePreviewSession.mItems);
			mFilePreviewSession.mItemsUpdated++;
			UpdateFileItemsView();
			int32_t playlistVer = get_var_idv_local_mp_filelist_playlist_update();
			set_var_idv_local_mp_filelist_playlist_update(playlistVer + 1);
			mFilePreviewFirstBatchLoaded = true;
			printf("[LOCAL_MP] Fetched initial %ld items\n", (long int)fetch_count);
		}
	} else if (notify.notifyType == HSVC_FMGR_NOTIFY_SCAN_FINISHED) {
		if (notify.totalCount > 0) {
			uint32_t fetch_count = mFilePreviewSession.mItems.empty()
				? (notify.totalCount > 30 ? 30 : notify.totalCount)
				: (uint32_t)mFilePreviewSession.mItems.size();
			mFilePreviewSession.mItems.clear();
			mFilePreviewSession.mFmgrApi.GetItems(0, fetch_count, mFilePreviewSession.mItems);
			mFilePreviewSession.mItemsUpdated++;
			UpdateFileItemsView();
			int32_t playlistVer = get_var_idv_local_mp_filelist_playlist_update();
			set_var_idv_local_mp_filelist_playlist_update(playlistVer + 1);
			mFilePreviewFirstBatchLoaded = true;
			printf("[LOCAL_MP] Scan finished, refreshed %ld items (total=%ld)\n",
				(long int)fetch_count, (long int)notify.totalCount);
		}
	}

	if (notify.notifyType == HSVC_FMGR_NOTIFY_SCAN_FINISHED) {
		printf("[LOCAL_MP] Scan finished, total=%ld\n", (long int)notify.totalCount);
	}
}

void Fmgr::ResetFilePreviewState(void)
{
	mFilePreviewFirstBatchLoaded = false;
	mLastFilePreviewNotifyEnqueueMs = 0;
}

void Fmgr::StartFilePreviewScan(const char *path)
{
	if (!path || path[0] == '\0') {
		return;
	}

	ResetFilePreviewState();

	unsigned int fileFilter = MediaTypeToFileFilter(mCurrentMediaType);


	mFilePreviewSession.mRootPath = path;
	mFilePreviewSession.mFmgrApi.SetParams(fileFilter, true, 32, 0);
	mFilePreviewSession.UpdateList(path, 0, 32);
	UpdateFileItemsView();
	int32_t playlistVer = get_var_idv_local_mp_filelist_playlist_update();
	set_var_idv_local_mp_filelist_playlist_update(playlistVer + 1);
	mFilePreviewFirstBatchLoaded = true;

	printf("[LOCAL_MP] First screen: %ld items loaded\n", (long int)mFilePreviewSession.mItems.size());
	mFilePreviewSession.mFmgrApi.SetParams(fileFilter, true, kFmgrNoStopCount, kFmgrPreviewFlushThreshold);
	unsigned int dirCount = 0;
	unsigned int totalCount = 0;
	mFilePreviewSession.mFmgrApi.NewFileList(path, dirCount, totalCount);

	mFilePreviewSession.mTotal = totalCount;
}

} // namespace HSVC::LOCAL_MP
