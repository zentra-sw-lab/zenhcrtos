#include "hsvc_local_mp.hpp"
#include "hsvc_property_api.hpp"
#include <hsvc_display_mgr_api.hpp>
#include <cstring>
#include <cinttypes>
#include <atomic>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HSVC::LOCAL_MP
{

static void FmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request);
static void AvNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request);

static void ApplyAvSessionRoleArgs(Av *av, bool isBack)
{
	if (!av) {
		return;
	}

	HsvcAvSetPlayerArgsReq args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	args.closeVp = 1;
	args.fillBlack = isBack ? 1 : 0;
	args.backstagePlay = isBack ? 1 : 0;
	args.disableVideo = isBack;
	int ret = av->mAvApi.SetPlayerArgs(args);
}

static bool IsSdStorageRoot(const string &rootPath)
{
	static const char prefix[] = "/media/";
	if (rootPath.compare(0, sizeof(prefix) - 1, prefix) != 0)
		return false;
	const char *name = rootPath.c_str() + sizeof(prefix) - 1;
	return strncmp(name, "mmc", 3) == 0;
}
extern "C" {
int32_t get_var_idv_local_mp_filelist_dir_update();
void set_var_idv_local_mp_filelist_dir_update(int32_t value);
}

/* SceneMgr */
SceneMgr &SceneMgr::Instance()
{
	static SceneMgr mgr;
	static std::atomic<bool> s_notify_subscribed{false};
	bool expected = false;
	if (s_notify_subscribed.compare_exchange_strong(expected, true)) {
		mgr.SubscribeFmgrNotify(true);
		mgr.SubscribeAvNotify(true);
	}
	return mgr;
}

SceneMgr::SceneMgr()
{

	HSVC::FmgrApi fmgrApi;
	fmgrApi.OpenSession(SAMGR_CreateSession("hsvclocalmp_storage_query"));
	fmgrApi.GetStorageCount(mUsbDeviceCount, mSdDeviceCount);
	SAMGR_CloseSession(fmgrApi.GetSessionId());
	printf("[LOCAL_MP] Initial storage state: USB=%u, SD=%u\n", mUsbDeviceCount, mSdDeviceCount);
}

SceneMgr::~SceneMgr()
{
	SubscribeFmgrNotify(false);
	SubscribeAvNotify(false);
}

int SceneMgr::SubscribeFmgrNotify(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = {
		.identity = INVALID_IDENTITY,
		.Notify = FmgrNotifyCallback,
	};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
	return 0;
}

int SceneMgr::SubscribeAvNotify(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = {
		.identity = INVALID_IDENTITY,
		.Notify = AvNotifyCallback,
	};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
	return 0;
}

void SceneMgr::SetFrontStorageRemovedCallback(FrontStorageRemovedCallback cb, void *user_data)
{
	mFrontStorageRemovedCb = cb;
	mFrontStorageRemovedCbUser = user_data;
}

int SceneMgr::FmgrInit(string rootPath, int fileFilter)
{
	/*
	 * 切盘黑屏优化：如果已有旧的 Fmgr 实例，先显式清理
	 * 确保所有扫描任务停止后再创建新实例
	 */
	if (mFmgr) {
		printf("[LOCAL_MP] FmgrInit: cleaning up existing instance before reinit\n");
		mFmgr->Shutdown();
		if (mFmgr->ShouldPreserveMediaCaches())
			SaveFmgrMediaCaches(*mFmgr);
		else
			ClearMediaCachesForRoot(mFmgr->mRootPath);
		delete mFmgr;
		mFmgr = nullptr;
	}

	mFmgr = new Fmgr(rootPath, fileFilter);
	return 0;
}
int SceneMgr::FmgrInitForFullPlaylist(string rootPath, int fileFilter)
{
	if (mFmgr) {
		printf("[LOCAL_MP] FmgrInitForFullPlaylist: cleaning up existing instance before reinit\n");
		mFmgr->Shutdown();
		if (mFmgr->ShouldPreserveMediaCaches())
			SaveFmgrMediaCaches(*mFmgr);
		else
			ClearMediaCachesForRoot(mFmgr->mRootPath);
		delete mFmgr;
		mFmgr = nullptr;
	}
	mFmgr = new Fmgr(rootPath, fileFilter, false);
	return 0;
}

int SceneMgr::FrontAvInit()
{
	if (!mFrontAv) {
		mFrontAv = new Av(HSVC_LOCAL_MP_SESSION_NAME_AV_FRONT, HSVC_LOCAL_MP_SESSION_NAME_PLAYLIST_FRONT);
		if (mFmgr) {
			mFrontAv->GetPlayList(mFmgr->mFilePreviewSession);
		}
		ApplyAvSessionRoleArgs(mFrontAv, false);
	}
	return 0;
}

int SceneMgr::BackAvInit()
{
	if (!mBackAv) {
		mBackAv = new Av(HSVC_LOCAL_MP_SESSION_NAME_AV_BACK, HSVC_LOCAL_MP_SESSION_NAME_PLAYLIST_BACK);
		if (mFmgr) {
			mBackAv->GetPlayList(mFmgr->mFilePreviewSession);
		}
		ApplyAvSessionRoleArgs(mBackAv, true);
	}
	return 0;
}

int SceneMgr::FmgrDeinit()
{
	if (mFmgr) {
		mFmgr->Shutdown();
		if (mFmgr->ShouldPreserveMediaCaches())
			SaveFmgrMediaCaches(*mFmgr);
		else
			ClearMediaCachesForRoot(mFmgr->mRootPath);
		delete mFmgr;
		mFmgr = nullptr;
	}
	return 0;
}
void SceneMgr::SaveFmgrMediaCaches(const Fmgr &fmgr)
{
	StorageMediaCache &storage = IsSdStorageRoot(fmgr.mRootPath)
		? mSdMediaCache : mUsbMediaCache;
	storage.rootPath = fmgr.mRootPath;
	storage.music = fmgr.mMusicCache;
	storage.video = fmgr.mVideoCache;
	storage.photo = fmgr.mPhotoCache;
	printf("[LOCAL_MP] Saved %s directory caches: music=%ld video=%ld photo=%ld\n",
	       IsSdStorageRoot(fmgr.mRootPath) ? "TF" : "USB",
	       (long)storage.music.dirs.size(), (long)storage.video.dirs.size(),
	       (long)storage.photo.dirs.size());
}
void SceneMgr::RestoreFmgrMediaCaches(Fmgr &fmgr)
{
	StorageMediaCache &storage = IsSdStorageRoot(fmgr.mRootPath)
		? mSdMediaCache : mUsbMediaCache;
	if (storage.rootPath != fmgr.mRootPath)
		return;
	fmgr.mMusicCache = storage.music;
	fmgr.mVideoCache = storage.video;
	fmgr.mPhotoCache = storage.photo;
	printf("[LOCAL_MP] Restored %s directory caches: music=%ld video=%ld photo=%ld\n",
	       IsSdStorageRoot(fmgr.mRootPath) ? "TF" : "USB",
	       (long)storage.music.dirs.size(), (long)storage.video.dirs.size(),
	       (long)storage.photo.dirs.size());
}
void SceneMgr::ClearMediaCachesForRoot(const string &rootPath)
{
	StorageMediaCache &storage = IsSdStorageRoot(rootPath)
		? mSdMediaCache : mUsbMediaCache;
	storage.Reset();
	printf("[LOCAL_MP] Cleared %s directory caches\n",
	       IsSdStorageRoot(rootPath) ? "TF" : "USB");
}

int SceneMgr::FrontAvDeinit()
{
	if (mFrontAv) {
		Av* av = mFrontAv;
		mFrontAv = nullptr;   // 先置空，避免并发访问悬空指针
		av->Stop();
		delete av;
	}
	return 0;
}

int SceneMgr::BackAvDeinit()
{
	if (mBackAv) {
		Av* av = mBackAv;
		mBackAv = nullptr;    // 先置空，避免并发访问悬空指针
		av->Stop();
		delete av;
	}
	return 0;
}

void SceneMgr::ZoomIn()
{
	if (mZoomRateIdx < sizeof(mZoomRates) / sizeof(float) - 1) {
		mZoomRateIdx++;
		HSVC::DisMgrApi api;
		api.SetPlayerZoom(mZoomRates[mZoomRateIdx]);
		printf("[LOCAL_MP] zoom %f\n", mZoomRates[mZoomRateIdx]);
	}
}

void SceneMgr::ZoomOut()
{
	if (mZoomRateIdx > 0) {
		mZoomRateIdx--;
		HSVC::DisMgrApi api;
		api.SetPlayerZoom(mZoomRates[mZoomRateIdx]);
		printf("[LOCAL_MP] zoom %f\n", mZoomRates[mZoomRateIdx]);
	}
}

void SceneMgr::ResetZoom(void)
{
	mZoomRateIdx = 2;
	HSVC::DisMgrApi api;
	api.SetPlayerZoom(1.0f);
	printf("[LOCAL_MP] ResetZoom: reset to 1.0x\n");
}

void SceneMgr::SetCustomPlayerArea(const HsvcDisAreaParam *param)
{
	if (param) {
		mCustomAreaParam = *param;
		mCustomAreaConfigured = true;
		printf("[LOCAL_MP] SetCustomPlayerArea: configured (%dx%d at %d,%d)\n",
		       param->disArea.w, param->disArea.h, param->disArea.x, param->disArea.y);
	} else {
		mCustomAreaConfigured = false;
		HSVC::DisMgrApi api;
		api.ResetPlayerZoom();
		printf("[LOCAL_MP] SetCustomPlayerArea: cleared\n");
	}
}

void SceneMgr::ApplyCustomPlayerArea(void)
{
	if (!mCustomAreaConfigured || !mFrontAv)
		return;

	HSVC::DisMgrApi disApi;
	HsvcPropertyDisArea areaReturn = {0};
	int ret = disApi.SetPlayerArea(mCustomAreaParam, areaReturn);
	if (ret != 0) {
		printf("[LOCAL_MP] ApplyCustomPlayerArea: SetPlayerArea failed ret=%d\n", ret);
		return;
	}

	HsvcAvSetPlayerArgsReq args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	args.previewEnable = true;
	args.dstArea = areaReturn;
	mFrontAv->mAvApi.SetPlayerArgs(args);
	printf("[LOCAL_MP] ApplyCustomPlayerArea: applied area x=%d y=%d w=%d h=%d\n",
	       areaReturn.x, areaReturn.y, areaReturn.w, areaReturn.h);
}

void SceneMgr::SetBlockAvAutoAdvance(bool block)
{
	mBlockAvAutoAdvance = block;
	printf("[LOCAL_MP] SetBlockAvAutoAdvance: %d\n", (int)block);
}
bool SceneMgr::IsBlockAvAutoAdvance(void) const
{
	return mBlockAvAutoAdvance;
}
void SceneMgr::Rotate()
{
	if (mFrontAv && mFrontAv->mAvType == HSVC_AV_TYPE_PHOTO) {
		mFrontAv->Rotate();
	}
}

int SceneMgr::TransferToBack(void)
{
	if (!mFrontAv) {
		printf("[LOCAL_MP] No front AV to transfer\n");
		return -EINVAL;
	}

	if (mBackAv) {
		BackAvDeinit();
	}

	mFrontAv->CloseVideoOutput();

	mBackAv = mFrontAv;
	mFrontAv = nullptr;
	ApplyAvSessionRoleArgs(mBackAv, true);

	printf("[LOCAL_MP] TRACE: TransferToBack - mBackAv sessionId=%ld\n", (long int)mBackAv->mSessionId);
	return 0;
}

int SceneMgr::TransferToFront(void)
{
	if (!mBackAv) {
		printf("[LOCAL_MP] No back AV to transfer\n");
		return -EINVAL;
	}

	if (mFrontAv) {
		FrontAvDeinit();
	}

	mFrontAv = mBackAv;
	mBackAv = nullptr;
	ApplyAvSessionRoleArgs(mFrontAv, false);

	if (mFrontAv->mAvType != HSVC_AV_TYPE_MUSIC) {
		mFrontAv->OpenVideoOutput();
	}

	printf("[LOCAL_MP] TRACE: TransferToFront - mFrontAv sessionId=%ld\n", (long int)mFrontAv->mSessionId);
	return 0;
}

const char *SceneMgr::GetUsbPath(void)
{
	return mUsbPath;
}

const char *SceneMgr::GetSdPath(void)
{
	return mSdPath;
}

void SceneMgr::RefreshStoragePaths(void)
{
	DIR *dir;
	struct dirent *ptr;

	if ((dir = opendir("/media")) == NULL) {
		return;
	}

	while ((ptr = readdir(dir)) != NULL) {
		if (strcmp(ptr->d_name, ".") == 0 || strcmp(ptr->d_name, "..") == 0)
			continue;

		char fullPath[256];
		struct stat st;
		snprintf(fullPath, sizeof(fullPath), "/media/%s", ptr->d_name);
		if (stat(fullPath, &st) == 0 && S_ISDIR(st.st_mode)) {
			if (strstr(ptr->d_name, "mmc")) {
				bool changed = strcmp(mSdPath, fullPath) != 0;
				snprintf(mSdPath, sizeof(mSdPath), "/media/%s", ptr->d_name);
				if (changed)
					printf("[LOCAL_MP] Refresh: Found SD card at %s\n", mSdPath);
			} else {
				bool changed = strcmp(mUsbPath, fullPath) != 0;
				snprintf(mUsbPath, sizeof(mUsbPath), "/media/%s", ptr->d_name);
				if (changed)
					printf("[LOCAL_MP] Refresh: Found USB device at %s\n", mUsbPath);
			}
		}
	}
	closedir(dir);
}

/* ============================================================================
 * 断电恢复播放功能实现
 * ============================================================================ */

/* 从完整文件路径中提取根路径 (如 /media/usb0) */
static int ExtractRootPath(const char *filePath, char *rootPath, size_t rootPathLen)
{
	if (!filePath || !rootPath || rootPathLen == 0)
		return -1;

	/* 路径格式: /media/<device>/<subdir>/... */
	const char *mediaPrefix = "/media/";
	size_t prefixLen = strlen(mediaPrefix);

	if (strncmp(filePath, mediaPrefix, prefixLen) != 0)
		return -1;

	/* 查找设备名之后的第一个 '/' */
	const char *deviceStart = filePath + prefixLen;
	const char *nextSlash = strchr(deviceStart, '/');

	size_t copyLen;
	if (nextSlash) {
		copyLen = nextSlash - filePath;
	} else {
		copyLen = strlen(filePath);
	}

	if (copyLen >= rootPathLen)
		return -1;

	strncpy(rootPath, filePath, copyLen);
	rootPath[copyLen] = '\0';
	return 0;
}

static bool GetFrontAvRootPath(char *rootPath, size_t rootPathLen)
{
	if (!rootPath || rootPathLen == 0) {
		return false;
	}
	rootPath[0] = '\0';
	auto &mgr = SceneMgr::Instance();
	if (!mgr.mFrontAv) {
		return false;
	}
	char fullPath[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
	int ret = mgr.mFrontAv->mPlayListSession.GetItemFullPath(fullPath);
	if (ret != 0 || fullPath[0] == '\0') {
		const string &fallbackPath = mgr.mFrontAv->mPlayListSession.mRootPath;
		if (!fallbackPath.empty()) {
			strncpy(fullPath, fallbackPath.c_str(), sizeof(fullPath) - 1);
			fullPath[sizeof(fullPath) - 1] = '\0';
		}
	}
	if (fullPath[0] == '\0') {
		return false;
	}
	if (ExtractRootPath(fullPath, rootPath, rootPathLen) != 0) {
		rootPath[0] = '\0';
		return false;
	}
	return true;
}

int SceneMgr::SavePlaybackState(int mediaType, const char *filePath)
{
	if (!filePath || filePath[0] == '\0') {
		printf("[LOCAL_MP] SavePlaybackState: invalid filePath\n");
		return -1;
	}

	SavedPlaybackState state;
	state.mediaType = mediaType;
	strncpy(state.filePath, filePath, sizeof(state.filePath) - 1);
	state.filePath[sizeof(state.filePath) - 1] = '\0';

	HSVC::PropertyApiCommon propApi;
	int ret = propApi.PutProperty(HSVC_LOCAL_MP_PROP_LAST_PLAYBACK, &state, sizeof(state));
	if (ret == 0) {
		propApi.SaveAll();
		printf("[LOCAL_MP] SavePlaybackState: saved mediaType=%d, path=%s\n", mediaType, filePath);
	} else {
		printf("[LOCAL_MP] SavePlaybackState: failed to save, ret=%d\n", ret);
	}
	return ret;
}

int SceneMgr::LoadSavedPlaybackState(SavedPlaybackState &state)
{
	HSVC::PropertyApiCommon propApi;
	std::vector<char> data;

	int ret = propApi.GetProperty(HSVC_LOCAL_MP_PROP_LAST_PLAYBACK, data);
	if (ret != 0 || data.size() != sizeof(SavedPlaybackState)) {
		printf("[LOCAL_MP] LoadSavedPlaybackState: no valid state found\n");
		return -1;
	}

	memcpy(&state, data.data(), sizeof(SavedPlaybackState));

	if (!state.IsValid()) {
		printf("[LOCAL_MP] LoadSavedPlaybackState: state invalid\n");
		return -1;
	}

	printf("[LOCAL_MP] LoadSavedPlaybackState: mediaType=%d, path=%s\n", state.mediaType, state.filePath);
	return 0;
}

void SceneMgr::ClearSavedPlaybackState(void)
{
	SavedPlaybackState emptyState;
	HSVC::PropertyApiCommon propApi;
	propApi.PutProperty(HSVC_LOCAL_MP_PROP_LAST_PLAYBACK, &emptyState, sizeof(emptyState));
	propApi.SaveAll();
	printf("[LOCAL_MP] ClearSavedPlaybackState: cleared\n");
}

int SceneMgr::TryRestorePlayback(void)
{
	printf("[LOCAL_MP] TryRestorePlayback: starting...\n");

	SavedPlaybackState state;
	if (LoadSavedPlaybackState(state) != 0) {
		printf("[LOCAL_MP] TryRestorePlayback: no saved state\n");
		return -1;
	}

	RefreshStoragePaths();
	if (mUsbPath[0] == '\0' && mSdPath[0] == '\0') {
		printf("[LOCAL_MP] TryRestorePlayback: no storage device\n");
		ClearSavedPlaybackState();
		return -1;
	}

	if (access(state.filePath, F_OK) != 0) {
		printf("[LOCAL_MP] TryRestorePlayback: file not found: %s\n", state.filePath);
		ClearSavedPlaybackState();
		return -1;
	}

	char rootPath[256] = { 0 };
	if (ExtractRootPath(state.filePath, rootPath, sizeof(rootPath)) != 0) {
		printf("[LOCAL_MP] TryRestorePlayback: failed to extract root path\n");
		ClearSavedPlaybackState();
		return -1;
	}

	char dirPath[1024] = { 0 };
	strncpy(dirPath, state.filePath, sizeof(dirPath) - 1);
	char *lastSlash = strrchr(dirPath, '/');
	if (lastSlash) {
		*lastSlash = '\0';
	} else {
		printf("[LOCAL_MP] TryRestorePlayback: invalid file path format\n");
		ClearSavedPlaybackState();
		return -1;
	}

	unsigned int fileFilter = MediaTypeToFileFilter(state.mediaType);
	if (FmgrInit(rootPath, fileFilter) != 0) {
		printf("[LOCAL_MP] TryRestorePlayback: FmgrInit failed\n");
		ClearSavedPlaybackState();
		return -1;
	}

	mFmgr->mFilePreviewSession.mFmgrApi.SetParams(fileFilter, false, 0, 0);
	mFmgr->mFilePreviewSession.UpdateList(dirPath);

	if (FrontAvInit() != 0) {
		printf("[LOCAL_MP] TryRestorePlayback: FrontAvInit failed\n");
		FmgrDeinit();
		ClearSavedPlaybackState();
		return -1;
	}

	int targetIdx = -1;
	for (size_t i = 0; i < mFmgr->mFilePreviewSession.mItems.size(); ++i) {
		mFmgr->mFilePreviewSession.mSelectIdx = i;
		char itemPath[1024] = { 0 };
		if (mFmgr->mFilePreviewSession.GetItemFullPath(itemPath) == 0) {
			if (strcmp(itemPath, state.filePath) == 0) {
				targetIdx = i;
				break;
			}
		}
	}

	if (targetIdx < 0) {
		printf("[LOCAL_MP] TryRestorePlayback: file not found in list: %s\n", state.filePath);
		FrontAvDeinit();
		FmgrDeinit();
		ClearSavedPlaybackState();
		return -1;
	}

	mFmgr->mFilePreviewSession.mSelectIdx = targetIdx;
	mFrontAv->mPlayListSession.SyncOtherSession(mFmgr->mFilePreviewSession);

	int ret = mFrontAv->Play();
	if (ret != 0) {
		printf("[LOCAL_MP] TryRestorePlayback: Play failed, ret=%d\n", ret);
		FrontAvDeinit();
		FmgrDeinit();
		ClearSavedPlaybackState();
		return -1;
	}

	printf("[LOCAL_MP] TryRestorePlayback: success, mediaType=%d, file=%s\n", state.mediaType, state.filePath);
	return state.mediaType;
}

/* Static function */
static int isPathOnDrive(const char *path, const char *prefix, const char *drive)
{
	/* prefix usually is /media/ */
	int prefixLen = strlen(prefix);
	if (prefix[prefixLen] != '/')
		prefixLen++;
	int i = 0;
	for (;; i++) {
		if (drive[i] == '\0' || path[prefixLen + i] == '\0' || path[prefixLen + i] == '/' ||
		    path[prefixLen + i] != drive[i])
			break;
	}
	if (drive[i] == '\0' && (path[prefixLen + i] == '\0' || path[prefixLen + i] == '/'))
		return 1;
	return 0;
}

static void FmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (notify->notifyType != HSVC_FMGR_NOTIFY_LIST_UPDATED &&
	    notify->notifyType != HSVC_FMGR_NOTIFY_SCAN_FINISHED) {
	}

	if (SceneMgr::Instance().mFmgrCbStrategy == COVER_NOTIFY_CB && SceneMgr::Instance().mFmgrNotifyCb) {
		SceneMgr::Instance().mFmgrNotifyCb(consumer, topic, request);
		return;
	} else if (SceneMgr::Instance().mFmgrCbStrategy == FORWARD_ADDITIONAL_NOTIFY_CB &&
		   SceneMgr::Instance().mFmgrNotifyCb) {
		SceneMgr::Instance().mFmgrNotifyCb(consumer, topic, request);
	}

	SceneMgr::Instance().HandleFmgrNotify(notify);
	if (SceneMgr::Instance().mFmgrCbStrategy == BACKWARD_ADDITIONAL_NOTIFY_CB &&
	    SceneMgr::Instance().mFmgrNotifyCb) {
		SceneMgr::Instance().mFmgrNotifyCb(consumer, topic, request);
	}
}
void SceneMgr::HandleFmgrNotify(HsvcFmgrNotifyTopic *notify)
{
	if (!notify)
		return;
	if (notify->notifyType != HSVC_FMGR_NOTIFY_LIST_UPDATED &&
	    notify->notifyType != HSVC_FMGR_NOTIFY_SCAN_FINISHED) {
		printf("[LOCAL_MP] FmgrNotifyCallback: notifyType=%d, mountPoint=%s\n", notify->notifyType,
		       notify->mountPoint ? notify->mountPoint : "NULL");
	}

	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_MOUNT:
		SceneMgr::Instance().mUsbDeviceCount++;
		snprintf(SceneMgr::Instance().mUsbPath, sizeof(SceneMgr::Instance().mUsbPath), "/media/%s",
			 notify->mountPoint);
		printf("[LOCAL_MP] USB mounted: %s (count: %u)\n", notify->mountPoint,
		       SceneMgr::Instance().mUsbDeviceCount);
		break;

	case HSVC_FMGR_NOTIFY_SD_MOUNT:
		SceneMgr::Instance().mSdDeviceCount++;
		snprintf(SceneMgr::Instance().mSdPath, sizeof(SceneMgr::Instance().mSdPath), "/media/%s",
			 notify->mountPoint);
		printf("[LOCAL_MP] SD mounted: %s (count: %u)\n", notify->mountPoint,
		       SceneMgr::Instance().mSdDeviceCount);
		break;

	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT_SUCCESS: {
		if (SceneMgr::Instance().mUsbDeviceCount > 0)
			SceneMgr::Instance().mUsbDeviceCount--;
		SceneMgr::Instance().mUsbPath[0] = '\0';
		printf("[LOCAL_MP] USB unmounted\n");

		bool shouldNotifyUi = false;
		if (notify->mountPoint && notify->mountPoint[0] != '\0') {
			char rootPath[256] = { 0 };
			if (GetFrontAvRootPath(rootPath, sizeof(rootPath)) &&
			    isPathOnDrive(rootPath, "/media", notify->mountPoint)) {
				shouldNotifyUi = true;
			}
			/* 文件列表页当前显示的 U 盘被拔出时也通知 UI 跳转 main1 */
			if (!shouldNotifyUi && SceneMgr::Instance().mFmgr &&
			    isPathOnDrive(SceneMgr::Instance().mFmgr->mRootPath.c_str(), "/media", notify->mountPoint)) {
				shouldNotifyUi = true;
			}
		}

		/* 仅当当前文件列表/播放列表使用的正是被拔出的设备时才 FmgrDeinit，避免拔 SD 时清空正在显示 U 盘的文件列表 */
		if (SceneMgr::Instance().mFmgr && notify->mountPoint && notify->mountPoint[0] != '\0' &&
		    isPathOnDrive(SceneMgr::Instance().mFmgr->mRootPath.c_str(), "/media", notify->mountPoint)) {
			SceneMgr::Instance().mFmgr->Shutdown();
			SceneMgr::Instance().mFmgr->ClearAllMediaCaches();
			SceneMgr::Instance().FmgrDeinit();
		}
		SceneMgr::Instance().ClearMediaCachesForRoot(
			std::string("/media/") + (notify->mountPoint ? notify->mountPoint : ""));
		if (SceneMgr::Instance().mFrontAv) {
			if (isPathOnDrive(SceneMgr::Instance().mFrontAv->mPlayListSession.mRootPath.c_str(), "/media",
					  notify->mountPoint)) {
				SceneMgr::Instance().FrontAvDeinit();
			}
		}
		if (SceneMgr::Instance().mBackAv) {
			if (isPathOnDrive(SceneMgr::Instance().mBackAv->mPlayListSession.mRootPath.c_str(), "/media",
					  notify->mountPoint)) {
				SceneMgr::Instance().BackAvDeinit();
			}
		}

		if (shouldNotifyUi && SceneMgr::Instance().mFrontStorageRemovedCb) {
			SceneMgr::Instance().mFrontStorageRemovedCb(
				SceneMgr::Instance().mFrontStorageRemovedCbUser);
		}
		break;
	}

	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT_SUCCESS: {
		if (SceneMgr::Instance().mSdDeviceCount > 0)
			SceneMgr::Instance().mSdDeviceCount--;
		SceneMgr::Instance().mSdPath[0] = '\0';
		printf("[LOCAL_MP] SD unmounted\n");

		bool shouldNotifyUi = false;
		if (notify->mountPoint && notify->mountPoint[0] != '\0') {
			char rootPath[256] = { 0 };
			if (GetFrontAvRootPath(rootPath, sizeof(rootPath)) &&
			    isPathOnDrive(rootPath, "/media", notify->mountPoint)) {
				shouldNotifyUi = true;
			}
			/* 文件列表页当前显示的 SD 被拔出时也通知 UI 跳转 main1（与 U 盘行为一致） */
			if (!shouldNotifyUi && SceneMgr::Instance().mFmgr &&
			    isPathOnDrive(SceneMgr::Instance().mFmgr->mRootPath.c_str(), "/media", notify->mountPoint)) {
				shouldNotifyUi = true;
			}
		}

		/* 仅当当前文件列表/播放列表使用的正是被拔出的设备时才 FmgrDeinit，避免拔 SD 时清空正在显示 U 盘的文件列表 */
		if (SceneMgr::Instance().mFmgr && notify->mountPoint && notify->mountPoint[0] != '\0' &&
		    isPathOnDrive(SceneMgr::Instance().mFmgr->mRootPath.c_str(), "/media", notify->mountPoint)) {
			SceneMgr::Instance().mFmgr->Shutdown();
			SceneMgr::Instance().mFmgr->ClearAllMediaCaches();
			SceneMgr::Instance().FmgrDeinit();
		}
		SceneMgr::Instance().ClearMediaCachesForRoot(
			std::string("/media/") + (notify->mountPoint ? notify->mountPoint : ""));
		if (SceneMgr::Instance().mFrontAv) {
			if (isPathOnDrive(SceneMgr::Instance().mFrontAv->mPlayListSession.mRootPath.c_str(), "/media",
					  notify->mountPoint)) {
				SceneMgr::Instance().FrontAvDeinit();
			}
		}
		if (SceneMgr::Instance().mBackAv) {
			if (isPathOnDrive(SceneMgr::Instance().mBackAv->mPlayListSession.mRootPath.c_str(), "/media",
					  notify->mountPoint)) {
				SceneMgr::Instance().BackAvDeinit();
			}
		}

		if (shouldNotifyUi && SceneMgr::Instance().mFrontStorageRemovedCb) {
			SceneMgr::Instance().mFrontStorageRemovedCb(
				SceneMgr::Instance().mFrontStorageRemovedCbUser);
		}
		break;
	}

	case HSVC_FMGR_NOTIFY_USB_MOUNT_FAIL:
	case HSVC_FMGR_NOTIFY_SD_MOUNT_FAIL:
		printf("[LOCAL_MP] Storage mount failed: %s\n", notify->mountPoint);
		break;

	case HSVC_FMGR_NOTIFY_USB_UNMOUNT_FAIL:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT_FAIL:
		printf("[LOCAL_MP] Storage unmount failed: %s\n", notify->mountPoint);
		break;

	case HSVC_FMGR_NOTIFY_LIST_UPDATED: {
		auto &mgr = SceneMgr::Instance();
		if (!mgr.mFmgr)
			break;
		if (notify->sessionId == mgr.mFmgr->mMediaDirSession.mFmgrApi.GetSessionId()) {
			break;
		}
		FmgrEvent event = {};
		event.type = FmgrEventType::FMGR_NOTIFY;
		event.notify = *notify;
		event.scanToken = mgr.mFmgr->GetScanToken();
		mgr.mFmgr->EnqueueEvent(event);
		break;
	}

	case HSVC_FMGR_NOTIFY_SCAN_FINISHED: {
		auto &mgr = SceneMgr::Instance();
		if (!mgr.mFmgr)
			break;
		if (notify->sessionId == mgr.mFmgr->mMediaDirSession.mFmgrApi.GetSessionId()) {
			break;
		}
		FmgrEvent event = {};
		event.type = FmgrEventType::FMGR_NOTIFY;
		event.notify = *notify;
		event.scanToken = mgr.mFmgr->GetScanToken();
		mgr.mFmgr->EnqueueEvent(event);
		break;
	}

	default:
		break;
	}
}

static void AvNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	if (notify == NULL) {
		printf("[LOCAL_MP]%s:%d, av notify is NULL\n", __func__, __LINE__);
		return;
	}
	(void)consumer;
	(void)topic;

	Av *avHandler = nullptr;
	if (SceneMgr::Instance().mFrontAv &&
	    notify->sessionId == SceneMgr::Instance().mFrontAv->mAvApi.GetSessionId()) {
		avHandler = SceneMgr::Instance().mFrontAv;
	} else if (SceneMgr::Instance().mBackAv &&
		   notify->sessionId == SceneMgr::Instance().mBackAv->mAvApi.GetSessionId()) {
		avHandler = SceneMgr::Instance().mBackAv;
	}
	if (!avHandler)
		return;

	if (SceneMgr::Instance().mAvCbStrategy == COVER_NOTIFY_CB && SceneMgr::Instance().mAvNotifyCb) {
		SceneMgr::Instance().mAvNotifyCb(consumer, topic, request);
		return;
	} else if (SceneMgr::Instance().mAvCbStrategy == FORWARD_ADDITIONAL_NOTIFY_CB &&
		   SceneMgr::Instance().mAvNotifyCb) {
		SceneMgr::Instance().mAvNotifyCb(consumer, topic, request);
	}

	printf("[LOCAL_MP] AvNotifyCallback: notifyType=%d\n", notify->notifyType);

	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_TRICK_EOS:
	case HSVC_AV_NOTIFY_STATE_EOS: {
		if (SceneMgr::Instance().IsBlockAvAutoAdvance()) {
			printf("[LOCAL_MP] EOS ignored: block auto advance active\n");
			break;
		}
		printf("[LOCAL_MP] TRACE: %s EOS detected on sessionId=%lu, calling Next()\n",
		       (avHandler == SceneMgr::Instance().mFrontAv ? "FRONT" : "BACK"), notify->sessionId);
		avHandler->Next();
		break;
	}
	case HSVC_AV_NOTIFY_STATE_TRICK_BOS: {
		avHandler->Prev();
		break;
	}
	case HSVC_AV_NOTIFY_STATE_PLAYING: {
		avHandler->mIsPlaying = true;
		avHandler->mConsecutiveSkipCount = 0;
		avHandler->ClearSkipStartPath();
		avHandler->mAvApi.GetAvInfo(avHandler->mAvInfo);

		if (avHandler == SceneMgr::Instance().mFrontAv) {
			char fullPath[1024] = { 0 };
			avHandler->mPlayListSession.GetItemFullPath(fullPath);
			if (fullPath[0] != '\0') {
				SceneMgr::Instance().SavePlaybackState(avHandler->mAvType, fullPath);
			}
		}

		if (avHandler->mPendingSeekPosition >= 0) {
			avHandler->mAvApi.Seek((unsigned int)avHandler->mPendingSeekPosition);
			avHandler->mPendingSeekPosition = -1;
		}
		break;
	}
	case HSVC_AV_NOTIFY_STATE_PAUSED: {
		avHandler->mIsPlaying = false;
		break;
	}
	case HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED: {
		avHandler->mAvApi.GetAvInfo(avHandler->mAvInfo);
		if (avHandler == SceneMgr::Instance().mFrontAv) {
			SceneMgr::Instance().ApplyCustomPlayerArea();
		}
		break;
	}
	case HSVC_AV_NOTIFY_REPLAY_FIRST_VIDEO_FRAME_SHOWED: {
		// TODO: 逻辑处理
		break;
	}
	case HSVC_AV_NOTIFY_STATE_READY: {
		// TODO: 逻辑处理
		avHandler->mAvApi.GetMusicMetaInfo(avHandler->mMusicInfo);
		avHandler->mAvApi.GetAvInfo(avHandler->mAvInfo);
		break;
	}
	case HSVC_AV_NOTIFY_SUBTITLE_OFF: {
		// TODO: ui状态更新
		break;
	}
	case HSVC_AV_NOTIFY_SUBTITLE_ON: {
		// TODO: ui状态更新
		break;
	}
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
		printf("[LOCAL_MP] ERROR: Failed to open file\n");
		avHandler->SkipBadFile();
		break;
	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
		printf("[LOCAL_MP] ERROR: HTTP forbidden\n");
		avHandler->SkipBadFile();
		break;
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
		printf("[LOCAL_MP] ERROR: Undefined error\n");
		avHandler->SkipBadFile();
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
		printf("[LOCAL_MP] ERROR: Unsupported format\n");
		avHandler->SkipBadFile();
		break;
	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
		printf("[LOCAL_MP] WARNING: Video decode error (notifyType=%d). PlayerType=%d, waiting for fatal error\n",
		       notify->notifyType, avHandler->mAvType);
		/* 部分错误：不跳转，等待 UNSUPPORT_ALL_VIDEO 等致命错误 */
		break;
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR:
		printf("[LOCAL_MP] WARNING: Audio decode error (notifyType=%d). PlayerType=%d, waiting for fatal error\n",
		       notify->notifyType, avHandler->mAvType);
		/* 部分错误：不跳转，等待 UNSUPPORT_ALL_AUDIO 等致命错误 */
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO:
		printf("[LOCAL_MP] ERROR: Unsupport all video streams (notifyType=%d). PlayerType=%d\n",
		       notify->notifyType, avHandler->mAvType);
		if (avHandler->mAvType == HSVC_AV_TYPE_VIDEO) {
			avHandler->SkipBadFile();
		} else {
			printf("[LOCAL_MP] WARNING: Ignored video error for Music Player\n");
		}
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO:
		printf("[LOCAL_MP] ERROR: Unsupport all audio streams (notifyType=%d). PlayerType=%d\n",
		       notify->notifyType, avHandler->mAvType);
		if (avHandler->mAvType == HSVC_AV_TYPE_MUSIC) {
			avHandler->SkipBadFile();
		} else {
			printf("[LOCAL_MP] WARNING: Audio not supported, trying to get media info anyway for Video Player\n");
			avHandler->mAvApi.GetAvInfo(avHandler->mAvInfo);
		}
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_VIDEO_TYPE:
		printf("[LOCAL_MP] WARNING: Unsupport video type (notifyType=%d). PlayerType=%d, waiting for fatal error\n",
		       notify->notifyType, avHandler->mAvType);
		/* 部分错误：不跳转，等待 UNSUPPORT_ALL_VIDEO 致命错误 */
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_AUDIO_TYPE:
		printf("[LOCAL_MP] WARNING: Unsupport audio type (notifyType=%d). PlayerType=%d, waiting for fatal error\n",
		       notify->notifyType, avHandler->mAvType);
		/* 部分错误：不跳转，等待 UNSUPPORT_ALL_AUDIO 致命错误 */
		break;
	default:
		break;
	}

	if (SceneMgr::Instance().mAvCbStrategy == BACKWARD_ADDITIONAL_NOTIFY_CB && SceneMgr::Instance().mAvNotifyCb) {
		SceneMgr::Instance().mAvNotifyCb(consumer, topic, request);
	}
}

} // namespace HSVC::LOCAL_MP

#if 1
#include <kernel/lib/console.h>

using LMP = HSVC::LOCAL_MP::SceneMgr;
using HSVC::LOCAL_MP::NotifyStrategy;

static void CustomAvEventHandler(Consumer *consumer, const Topic *topic, const Request *request)
{
	printf("[%s]\n", __func__);
}

static void CustomFmgrEventHandler(Consumer *consumer, const Topic *topic, const Request *request)
{
	printf("[%s]\n", __func__);
}

static int AddCustomNotifyCb(int argc, char **argv)
{
	if (argc < 3) {
		printf("Usage: addnotifycb <fmgr strategy> <av strategy>, FORWARD_ADDITIONAL 1, BACKWARD_ADDITIONAL 2, COVER 3\n");
	}
	NotifyStrategy fmgrStrategy = (NotifyStrategy)atoi(argv[1]);
	NotifyStrategy avStrategy = (NotifyStrategy)atoi(argv[2]);
	LMP::Instance().mFmgrCbStrategy = fmgrStrategy;
	LMP::Instance().mAvCbStrategy = avStrategy;
	LMP::Instance().mFmgrNotifyCb = CustomFmgrEventHandler;
	LMP::Instance().mAvNotifyCb = CustomAvEventHandler;
}

static int EnterFmgrSubScene(int argc, char **argv)
{
	return LMP::Instance().FmgrInit("/media", HSVC_FMGR_FILE_TYPE_VIDEO);
}

static int ExitFmgrSubScene(int argc, char **argv)
{
	return LMP::Instance().FmgrDeinit();
}

static int EnterFrontAvSubScene(int argc, char **argv)
{
	return LMP::Instance().FrontAvInit();
}

static int ExitFrontAvSubScene(int argc, char **argv)
{
	return LMP::Instance().FrontAvDeinit();
}

static int EnterBackAvSubScene(int argc, char **argv)
{
	return LMP::Instance().BackAvInit();
}

static int ExitBackAvSubScene(int argc, char **argv)
{
	return LMP::Instance().BackAvDeinit();
}

static int TestLoadAllDirs(int argc, char **argv)
{
	if (!LMP::Instance().mFmgr)
		return -1;
	LMP::Instance().mFmgr->LoadAllDirs();
	return 0;
}

static int TestViewAllDir(int argc, char **argv)
{
	if (!LMP::Instance().mFmgr)
		return -1;
	int index = 0;
	for (auto item : LMP::Instance().mFmgr->mDirSession.mItems) {
		printf("[%d] %s\n", index, item.name);
		index++;
	}
	return 0;
}

static int TestEnterDir(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: cd <dir idx>\n");
		return -1;
	}
	if (!LMP::Instance().mFmgr)
		return -1;
	int idx = atoi(argv[1]);
	LMP::Instance().mFmgr->UpdateSelectDirItem(idx);
}

static int TestViewCurDir(int argc, char **argv)
{
	if (!LMP::Instance().mFmgr)
		return -1;
	int index = 0;
	for (auto item : LMP::Instance().mFmgr->mFilePreviewSession.mItems) {
		printf("[%d] %s\n", index, item.name);
		index++;
	}
}

static int TestViewCurPath(int argc, char **argv)
{
	if (!LMP::Instance().mFmgr)
		return -1;
	char path[HSVC_FMGR_MAX_PATH_LEN];
	LMP::Instance().mFmgr->mDirSession.GetItemFullPath(path);
	printf("%s\n", path);
	return 0;
}

static int TestChangeMediaType(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: change <type id> VIDEO 1, MUSIC 2, PHOTO 3");
		return -1;
	}
	if (!LMP::Instance().mFmgr)
		return -1;
	int typeId = atoi(argv[1]);

	if (typeId < 1 || typeId > 3) {
		printf("Invalid media type. Use 1 for VIDEO, 2 for MUSIC, 3 for PHOTO\n");
		return -1;
	}

	LMP::Instance().mFmgr->ChangeMediaType(typeId);
	return 0;
}

static int TestPlayMediaFile(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: select <file idx>\n");
		return -1;
	}
	if (!LMP::Instance().mFrontAv)
		return -1;
	int idx = atoi(argv[1]);
	LMP::Instance().mFmgr->UpdateSelectPreviewFileItem(idx);
	LMP::Instance().mFrontAv->mPlayListSession.SyncOtherSession(LMP::Instance().mFmgr->mFilePreviewSession);
	return LMP::Instance().mFrontAv->Play();
}

static int TestPlayUri(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: playuri <uri>\n");
		return -1;
	}
	if (!LMP::Instance().mFrontAv)
		return -1;
	LMP::Instance().mFrontAv->mAvApi.CreateAndPlay(argv[1]);
}

static int TestStop(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: stop <mode>, keep picture 1, fillblack 0");
		return -1;
	}
	int mode = atoi(argv[1]);
	if (!LMP::Instance().mFrontAv)
		return -1;
	if (mode == 1) {
		return LMP::Instance().mFrontAv->StopKeepPic();
	} else if (mode == 0) {
		return LMP::Instance().mFrontAv->Stop();
	}
}

static int TestPause(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	return LMP::Instance().mFrontAv->Pause();
}

static int TestPlayNext(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	return LMP::Instance().mFrontAv->Next();
}

static int TestPlayPrev(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	return LMP::Instance().mFrontAv->Prev();
}

static int TestResume(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	return LMP::Instance().mFrontAv->Resume();
}

static int TestSeek(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: seek <seconds>\n");
		return -1;
	}
	if (!LMP::Instance().mFrontAv)
		return -1;
	int seconds = atoi(argv[1]);
	return LMP::Instance().mFrontAv->Seek(seconds);
}

static int TestZoomIn(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	LMP::Instance().ZoomIn();
	return 0;
}

static int TestZoomOut(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	LMP::Instance().ZoomOut();
	return 0;
}

static int TestUpdatePlayList(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv || !LMP::Instance().mFmgr)
		return -1;
	LMP::Instance().mFrontAv->GetPlayList(LMP::Instance().mFmgr->mFilePreviewSession);
	return 0;
}

static int TestGetWidth(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	HSVC::AvApi::GetAvInfoResult &avinfo = LMP::Instance().mFrontAv->mAvInfo;
	HsvcAvInfo &info = avinfo.avInfo.at(avinfo.currVideo);
	printf("info width: %d\n", info.width);
}

static int TestPlaylist(int argc, char **argv)
{
	if (!LMP::Instance().mFrontAv)
		return -1;
	int index = 0;
	for (auto item : LMP::Instance().mFrontAv->mPlayListSession.mItems) {
		printf("[%d] %s\n", index, item.name);
		index++;
	}
}

/* Back AV test commands */
static int TestPlayMediaFileBack(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: bplay <file idx>\n");
		return -1;
	}
	if (!LMP::Instance().mBackAv)
		return -1;
	int idx = atoi(argv[1]);
	LMP::Instance().mFmgr->UpdateSelectPreviewFileItem(idx);
	LMP::Instance().mBackAv->mPlayListSession.SyncOtherSession(LMP::Instance().mFmgr->mFilePreviewSession);
	return LMP::Instance().mBackAv->Play();
}

static int TestPlayUriBack(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: bplayuri <uri>\n");
		return -1;
	}
	if (!LMP::Instance().mBackAv)
		return -1;
	LMP::Instance().mBackAv->mAvApi.CreateAndPlay(argv[1]);
}

static int TestStopBack(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: bstop <mode>, keep picture 1, fillblack 0");
		return -1;
	}
	int mode = atoi(argv[1]);
	if (!LMP::Instance().mBackAv)
		return -1;
	if (mode == 1) {
		return LMP::Instance().mBackAv->StopKeepPic();
	} else if (mode == 0) {
		return LMP::Instance().mBackAv->Stop();
	}
}

static int TestPauseBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	return LMP::Instance().mBackAv->Pause();
}

static int TestResumeBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	return LMP::Instance().mBackAv->Resume();
}

static int TestPlayNextBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	return LMP::Instance().mBackAv->Next();
}

static int TestPlayPrevBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	return LMP::Instance().mBackAv->Prev();
}

static int TestSeekBack(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: bseek <seconds>\n");
		return -1;
	}
	if (!LMP::Instance().mBackAv)
		return -1;
	int seconds = atoi(argv[1]);
	return LMP::Instance().mBackAv->Seek(seconds);
}

static int TestZoomInBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	LMP::Instance().ZoomIn();
	return 0;
}

static int TestZoomOutBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	LMP::Instance().ZoomOut();
	return 0;
}

static int TestUpdatePlayListBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv || !LMP::Instance().mFmgr)
		return -1;
	LMP::Instance().mBackAv->GetPlayList(LMP::Instance().mFmgr->mFilePreviewSession);
	return 0;
}

static int TestGetWidthBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	HSVC::AvApi::GetAvInfoResult &avinfo = LMP::Instance().mBackAv->mAvInfo;
	HsvcAvInfo &info = avinfo.avInfo.at(avinfo.currVideo);
	printf("info width: %d\n", info.width);
}

static int TestPlaylistBack(int argc, char **argv)
{
	if (!LMP::Instance().mBackAv)
		return -1;
	int index = 0;
	for (auto item : LMP::Instance().mBackAv->mPlayListSession.mItems) {
		printf("[%d] %s\n", index, item.name);
		index++;
	}
}

static int TestTransferToBack(int argc, char **argv)
{
	return LMP::Instance().TransferToBack();
}

static int TestTransferToFront(int argc, char **argv)
{
	return LMP::Instance().TransferToFront();
}

CONSOLE_CMD(hsvclocalmp, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hsvc scene local mp entry")
CONSOLE_CMD(
	addnotifycb, "hsvclocalmp", AddCustomNotifyCb, CONSOLE_CMD_MODE_SELF,
	"register custom notify callback: addnotifycb <fmgr strategy> <av strategy>, FORWARD_ADDITIONAL 1, BACKWARD_ADDITIONAL 2, COVER 3")

/* sub scene ctrl */
CONSOLE_CMD(enterfmgr, "hsvclocalmp", EnterFmgrSubScene, CONSOLE_CMD_MODE_SELF, "enter fmgr sub scene")
CONSOLE_CMD(exitfmgr, "hsvclocalmp", ExitFmgrSubScene, CONSOLE_CMD_MODE_SELF, "exit fmgr sub scene")
CONSOLE_CMD(enterfrontav, "hsvclocalmp", EnterFrontAvSubScene, CONSOLE_CMD_MODE_SELF, "enter front av sub scene")
CONSOLE_CMD(exitfrontav, "hsvclocalmp", ExitFrontAvSubScene, CONSOLE_CMD_MODE_SELF, "exit front av sub scene")
CONSOLE_CMD(enterbackav, "hsvclocalmp", EnterBackAvSubScene, CONSOLE_CMD_MODE_SELF, "enter back av sub scene")
CONSOLE_CMD(exitbackav, "hsvclocalmp", ExitBackAvSubScene, CONSOLE_CMD_MODE_SELF, "exit back av sub scene")

/* fmgr sub scene */
CONSOLE_CMD(loadalldirs, "hsvclocalmp", TestLoadAllDirs, CONSOLE_CMD_MODE_SELF, "load all dirs")
CONSOLE_CMD(viewalldir, "hsvclocalmp", TestViewAllDir, CONSOLE_CMD_MODE_SELF, "view all dirs")
CONSOLE_CMD(cd, "hsvclocalmp", TestEnterDir, CONSOLE_CMD_MODE_SELF, "change current filelist: cd <dir idx>")
CONSOLE_CMD(ls, "hsvclocalmp", TestViewCurDir, CONSOLE_CMD_MODE_SELF, "select a file")
CONSOLE_CMD(pwd, "hsvclocalmp", TestViewCurPath, CONSOLE_CMD_MODE_SELF, "view current path")
CONSOLE_CMD(setmptype, "hsvclocalmp", TestChangeMediaType, CONSOLE_CMD_MODE_SELF,
	    "set media type: setmptype <type id> VIDEO 1, MUSIC 2, PHOTO 3")

/* av sub scene */
CONSOLE_CMD(play, "hsvclocalmp", TestPlayMediaFile, CONSOLE_CMD_MODE_SELF, "play a file from playlist: play <file idx>")
CONSOLE_CMD(playuri, "hsvclocalmp", TestPlayUri, CONSOLE_CMD_MODE_SELF, "play a file by uri: playuri <uri>")
CONSOLE_CMD(stop, "hsvclocalmp", TestStop, CONSOLE_CMD_MODE_SELF,
	    "stop playing: stop <mode>, keep picture 1, fillblack 0")
CONSOLE_CMD(pause, "hsvclocalmp", TestPause, CONSOLE_CMD_MODE_SELF, "pause playing")
CONSOLE_CMD(resume, "hsvclocalmp", TestResume, CONSOLE_CMD_MODE_SELF, "resume playing")
CONSOLE_CMD(next, "hsvclocalmp", TestPlayNext, CONSOLE_CMD_MODE_SELF, "play next file")
CONSOLE_CMD(prev, "hsvclocalmp", TestPlayPrev, CONSOLE_CMD_MODE_SELF, "play prev file")
CONSOLE_CMD(seek, "hsvclocalmp", TestSeek, CONSOLE_CMD_MODE_SELF, "seek to a position: seek <seconds>")
CONSOLE_CMD(zoomin, "hsvclocalmp", TestZoomIn, CONSOLE_CMD_MODE_SELF, "zoom in")
CONSOLE_CMD(zoomout, "hsvclocalmp", TestZoomOut, CONSOLE_CMD_MODE_SELF, "zoom out")
CONSOLE_CMD(updateplaylist, "hsvclocalmp", TestUpdatePlayList, CONSOLE_CMD_MODE_SELF,
	    "Set the current preview file list as the playlist")

CONSOLE_CMD(getwidth, "hsvclocalmp", TestGetWidth, CONSOLE_CMD_MODE_SELF,
	    "Set the current preview file list as the playlist")
CONSOLE_CMD(getplaylist, "hsvclocalmp", TestPlaylist, CONSOLE_CMD_MODE_SELF, "Get playlist")

/* back av sub scene */
CONSOLE_CMD(bplay, "hsvclocalmp", TestPlayMediaFileBack, CONSOLE_CMD_MODE_SELF,
	    "play a file from back playlist: bplay <file idx>")
CONSOLE_CMD(bplayuri, "hsvclocalmp", TestPlayUriBack, CONSOLE_CMD_MODE_SELF, "play a file by back uri: bplayuri <uri>")
CONSOLE_CMD(bstop, "hsvclocalmp", TestStopBack, CONSOLE_CMD_MODE_SELF,
	    "stop back playing: bstop <mode>, keep picture 1, fillblack 0")
CONSOLE_CMD(bpause, "hsvclocalmp", TestPauseBack, CONSOLE_CMD_MODE_SELF, "pause back playing")
CONSOLE_CMD(bresume, "hsvclocalmp", TestResumeBack, CONSOLE_CMD_MODE_SELF, "resume back playing")
CONSOLE_CMD(bnext, "hsvclocalmp", TestPlayNextBack, CONSOLE_CMD_MODE_SELF, "play back next file")
CONSOLE_CMD(bprev, "hsvclocalmp", TestPlayPrevBack, CONSOLE_CMD_MODE_SELF, "play back prev file")
CONSOLE_CMD(bseek, "hsvclocalmp", TestSeekBack, CONSOLE_CMD_MODE_SELF, "seek back to a position: bseek <seconds>")
CONSOLE_CMD(bzoomin, "hsvclocalmp", TestZoomInBack, CONSOLE_CMD_MODE_SELF, "zoom in back")
CONSOLE_CMD(bzoomout, "hsvclocalmp", TestZoomOutBack, CONSOLE_CMD_MODE_SELF, "zoom out back")
CONSOLE_CMD(bupdateplaylist, "hsvclocalmp", TestUpdatePlayListBack, CONSOLE_CMD_MODE_SELF,
	    "Set the current preview file list as the back playlist")
CONSOLE_CMD(bgetwidth, "hsvclocalmp", TestGetWidthBack, CONSOLE_CMD_MODE_SELF, "Get back video width")
CONSOLE_CMD(bgetplaylist, "hsvclocalmp", TestPlaylistBack, CONSOLE_CMD_MODE_SELF, "Get back playlist")

/* front/back transfer */
CONSOLE_CMD(toback, "hsvclocalmp", TestTransferToBack, CONSOLE_CMD_MODE_SELF, "transfer front av to back")
CONSOLE_CMD(tofront, "hsvclocalmp", TestTransferToFront, CONSOLE_CMD_MODE_SELF, "transfer back av to front")

/**
 * @brief 命令行模拟测试说明
 *
 * 进入系统后，先执行 hsvclocalmp 进入子菜单
 * 使用 enterfmgr 进入文件管理子场景，此时可以使用 fmgr sub scene 的相关命令，操作如下：
 * 首先使用 loadalldirs ，递归读取设置的根目录下的所有目录，使用 viewalldir 显示出来
 * 使用 cd <目录索引> 获取更新指定目录下的文件列表，目录索引通过 viewalldir 显示
 * 使用 ls 查看 cd 的目录下的文件列表（受过滤器影响），pwd 显示当前文件列表所在的目录
 * 使用 setmptype <媒体类型> 过滤指定类型的媒体文件
 * 使用 exitfmgr 退出文件管理子场景，注意这会关闭相关的session，需要进入媒体播放场景后使用，否则无法同步播放列表
 *
 * 使用 enterfrontav 进入前台媒体播放子场景，此时可以使用 av sub scene 的相关命令
 * 其中使用 play <文件索引> 播放指定文件，文件索引通过ls获取
 * 使用 exitfrontav 退出前台媒体播放子场景
 *
 * 使用 enterbackav 进入后台媒体播放子场景，此时可以使用 back av sub scene 的相关命令
 * 所有后台命令都以 'b' 开头，如：bplay, bstop, bnext 等
 * 其中使用 bplay <文件索引> 播放指定文件，文件索引通过ls获取
 * 使用 exitbackav 退出后台媒体播放子场景
 *
 * Notify Callback支持自定义，并提供3种策略，详情见HSVC::LOCAL_MP::NotifyStrategy的定义
 * addnotifycb用于测试不同策略的notify callback处理流程
 */
#endif
