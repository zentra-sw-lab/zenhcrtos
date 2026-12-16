#pragma once
#include "hsvc_api.hpp"
#include <string>
#include <vector>
#include <cstdint>
#include <set>
#include <atomic>
#include <pthread.h>
#include <memory>
#include <samgr/utils_queue.h>

#define HSVC_LOCAL_MP_SESSION_NAME_DIRLIST "hsvclocalmp_dirlist"
#define HSVC_LOCAL_MP_SESSION_NAME_FILELIST "hsvclocalmp_filelist"
#define HSVC_LOCAL_MP_SESSION_NAME_PLAYLIST_FRONT "hsvclocalmp_pic_playlist"
#define HSVC_LOCAL_MP_SESSION_NAME_PLAYLIST_BACK "hsvclocalmp_music_playlist"
#define HSVC_LOCAL_MP_SESSION_NAME_AV_FRONT "hsvclocalmp_av_front"
#define HSVC_LOCAL_MP_SESSION_NAME_AV_BACK "hsvclocalmp_av_back"
#define HSVC_LOCAL_MP_SESSION_NAME_MEDIADIR_SCAN "hsvclocalmp_mediadir_scan"
#define HSVC_LOCAL_MP_SESSION_NAME_DIRCHECK "hsvclocalmp_dircheck"

#define HSVC_LOCAL_MP_MAX_SUBTT_NUM 10

/* 目录级过滤相关常量 */
static const size_t kMediaDirFirstDisplayTarget = 8; /* 首屏目录显示目标数量（匹配可视区域 8 行） */
static const size_t kMediaDirFilterBatch = 32; /* 每批次过滤目录数量（减少调度开销） */
static const size_t kMediaDirUpdateThreshold = 8; /* 增量刷新阈值（减少中间态刷新） */

/* 断电恢复播放功能 - Property Key */
#define HSVC_LOCAL_MP_PROP_LAST_PLAYBACK "app.local_mp.last_pb"

/* 媒体类型 -> 文件过滤器转换（公共内联函数） */
inline unsigned int MediaTypeToFileFilter(int mediaType)
{
	switch (mediaType) {
	case HSVC_AV_TYPE_VIDEO:
		return HSVC_FMGR_FILE_TYPE_VIDEO;
	case HSVC_AV_TYPE_MUSIC:
		return HSVC_FMGR_FILE_TYPE_MUSIC;
	case HSVC_AV_TYPE_PHOTO:
		return HSVC_FMGR_FILE_TYPE_PHOTO;
	default:
		return HSVC_FMGR_FILE_TYPE_VIDEO;
	}
}

namespace HSVC::LOCAL_MP
{

/* 断电恢复播放 - 保存的播放状态结构体 */
struct SavedPlaybackState {
	int32_t mediaType; /* HSVC_AV_TYPE_VIDEO/MUSIC/PHOTO */
	char filePath[1024]; /* 完整文件路径，与 HSVC_FMGR_MAX_PATH_LEN 对齐 */

	SavedPlaybackState() : mediaType(0)
	{
		filePath[0] = '\0';
	}

	bool IsValid() const
	{
		return mediaType > 0 && filePath[0] != '\0';
	}
};

using std::string;
using std::vector;

enum NotifyStrategy {
	DEFAULT_NOTIFY_CB, /* 无自定义 notify callback */
	FORWARD_ADDITIONAL_NOTIFY_CB, /* 在内置 notify callback 之前处理 */
	BACKWARD_ADDITIONAL_NOTIFY_CB, /* 在内置 notify callback 之后处理 */
	COVER_NOTIFY_CB, /* 覆盖内置 notify callbcak 行为 */
};

using FrontStorageRemovedCallback = void (*)(void *user_data);

/* 媒体目录信息结构体 */
struct MediaDirInfo {
	string fullPath; /* 完整路径，用于逻辑 */
	string displayName; /* 显示名称，用于 UI */
};

/* 媒体分类缓存结构体 - 只保留最终结果数据 */
struct MediaCategoryCache {
	vector<MediaDirInfo> dirs; /* 过滤后的目录列表 */
	std::set<string> dirSet; /* 去重目录集合（fullPath） */
	bool isComplete = false; /* 扫描是否完成 */

	void Reset()
	{
		dirs.clear();
		dirSet.clear();
		isComplete = false;
	}
};

struct StorageMediaCache {
	string rootPath;
	MediaCategoryCache music;
	MediaCategoryCache video;
	MediaCategoryCache photo;
	void Reset()
	{
		rootPath.clear();
		music.Reset();
		video.Reset();
		photo.Reset();
	}
};
enum class MediaDirTaskType : uint8_t {
	ScanDir = 0,
	CommitHitDir,
};

struct MediaDirTask {
	MediaDirTaskType type;
	string path;
};

/* 目录扫描上下文 - 扫描过程中的临时状态（与缓存分离） */
struct MediaDirScanContext {
	vector<MediaDirTask> pendingTasks; /* 待执行任务栈，LIFO 控制目录优先 */
	std::set<string> queuedDirSet; /* 已入队目录去重集合 */
	bool isScanning = false; /* 是否正在扫描 */
	bool firstDisplayDone = false; /* 是否已完成首屏显示 */
	uint64_t firstDisplayDeadlineMs = 0; /* 首屏超时兜底发布时间 */

	void Reset()
	{
		pendingTasks.clear();
		queuedDirSet.clear();
		isScanning = false;
		firstDisplayDone = false;
		firstDisplayDeadlineMs = 0;
	}
};

struct FmgrSessionMgr {
    public:
	HSVC::FmgrApi mFmgrApi;
	vector<HsvcFmgrItem> mItems;
	unsigned int mItemsUpdated;
	unsigned int mTotal;
	unsigned int mDirCount;
	unsigned int mNumSubtt;
	int mSelectIdx;
	string mRootPath;

	FmgrSessionMgr(const char *sessionName);
	~FmgrSessionMgr();
	int UpdateList(const char *path, int defaultSelectIdx = 0, int maxFetch = -1);
	int GetItemFullPath(char *fullPath);

	/* 同步两个session的目录项 */
	int SyncOtherSession(FmgrSessionMgr &other);

    private:
	const char *mSessionName_;
};

enum class FmgrEventType : uint8_t {
	INIT = 0,
	CHANGE_MEDIA_TYPE,
	LOAD_MEDIA_DIRS,
	SELECT_MEDIA_DIR,
	FETCH_MORE_FILES,
	CONTINUE_MEDIA_DIR_SCAN,
	FMGR_NOTIFY,
	SHUTDOWN,
};

struct FmgrEvent {
	FmgrEventType type;
	int32_t intValue; /* mediaType or dirIdx */
	uint32_t startId;
	uint32_t count;
	HsvcFmgrNotifyTopic notify;
	uint32_t scanToken;
};

/* 文件管理子场景类 */
struct Fmgr {
    public:
	string mRootPath;
	FmgrSessionMgr mDirSession;
	FmgrSessionMgr mFilePreviewSession;
	FmgrSessionMgr mMediaDirSession; /* 专用于后台媒体文件扫描的 Session */
	vector<MediaDirInfo> mMediaDirs; /* 存储清洗后的最终目录列表 */
	int mSelectedMediaDirIdx; /* 记录当前选中的媒体目录索引 */
	int mCurrentMediaType; /* 当前媒体类型 (HSVC_AV_TYPE_VIDEO/MUSIC/PHOTO) */

	/* 三级缓存：音乐、视频、图片 */
	MediaCategoryCache mMusicCache;
	MediaCategoryCache mVideoCache;
	MediaCategoryCache mPhotoCache;

	Fmgr(string rootPath, int fileFilter, bool loadMediaDirsOnInit = true);
	~Fmgr();

	void LoadAllDirs(void);

	/* 更改过滤的多媒体文件类型，参考 HsvcAvType */
	int ChangeMediaType(int type);

	/* 更新选中的目录项，用于处理目录列表的点击事件 */
	int UpdateSelectDirItem(int selectDirIdx);

	/* 更新选中的文件项，用于处理文件列表的点击事件 */
	int UpdateSelectPreviewFileItem(int selectIdx);

	/* 加载包含指定媒体类型文件的目录列表 */
	int LoadMediaDirs(int mediaType);
	int EnsureMediaDirsLoaded(void);

	/* 选中媒体目录，联动右侧文件列表 */
	int SelectMediaDir(int dirIdx);

	/* 获取媒体目录数量 */
	int GetMediaDirCount(void);

	/* 获取媒体目录显示名称 */
	const char *GetMediaDirName(int idx);

	/* 获取线程安全视图（UI 只读，返回快照） */
	std::shared_ptr<vector<MediaDirInfo>> GetMediaDirsView(void) const;
	std::shared_ptr<vector<HsvcFmgrItem>> GetFileItemsView(void) const;
	void RequestFetchMoreFiles(uint32_t startId, uint32_t count);

	/* 获取当前媒体类型 */
	int GetCurrentMediaType(void);

	/* 获取当前选中的目录索引 */
	int GetSelectedDirIdx(void);

	/* 清空所有媒体类型缓存 */
	void ClearAllMediaCaches(void);
	bool ShouldPreserveMediaCaches(void) const;

	/* 获取指定媒体类型对应的缓存引用 */
	MediaCategoryCache &GetCacheByMediaType(int mediaType);
	void HandleFilePreviewNotify(const HsvcFmgrNotifyTopic &notify);
	bool EnqueueEvent(const FmgrEvent &event);
	uint32_t GetScanToken(void) const;
	bool ShouldEnqueueFilePreviewNotify(const HsvcFmgrNotifyTopic &notify);
	void Shutdown(void);

    private:
	int mInitFileFilter;
	int mMediaScanType;
	std::atomic<bool> mLoadMediaDirsEnabled;
	std::atomic<bool> mLoadMediaDirsRequested;
	bool mSubscribed;
	MQueueId mEventQueue = nullptr;
	pthread_t mEventThread = 0;
	bool mEventThreadValid = false;
	std::atomic<uint32_t> mScanToken { 0 };
	std::atomic<bool> mIsShuttingDown{false};
	uint64_t mLastFilePreviewNotifyEnqueueMs = 0;
	bool mFilePreviewFirstBatchLoaded = false;
	bool mPreserveMediaCaches = true;

	/* 扫描上下文（临时状态） */
	MediaDirScanContext mScanContext;

	/* 线程安全视图（shared_ptr + pthread_mutex） */
	std::shared_ptr<vector<MediaDirInfo>> mMediaDirsView;
	std::shared_ptr<vector<HsvcFmgrItem>> mFileItemsView;
	mutable pthread_mutex_t mViewMutex = PTHREAD_MUTEX_INITIALIZER;

	void Init();
	void DoInit();
	void DoChangeMediaType(int type);
	void DoSelectMediaDir(int dirIdx);
	void DoFetchMoreFiles(uint32_t startId, uint32_t count);
	void ProcessEvent(const FmgrEvent &event);
	bool IsBackendThread(void) const;
	static void *EventThreadEntry(void *arg);
	void UpdateMediaDirsView(void);
	void UpdateFileItemsView(void);
	void DropQueuedEvents(bool dropMediaDirNotify, bool dropSelect, bool dropChange);
	void ResetFilePreviewState(void);
	void StartFilePreviewScan(const char *path);
	void EnqueueContinueMediaDirScan(uint32_t token);
	int ProbeDirOneLevel(const string &dirPath, vector<string> &childDirs, bool &hasDirectMedia);
	void CommitHitDir(const string &dirPath);
	void FinalizeMediaDirScan(void);
	void PushChildTasksDirectoryFirst(const vector<string> &childDirs, bool hasDirectMedia, const string &dirPath);

	/* 启动异步媒体文件扫描（从文件路径反推目录） */
	void StartAsyncMediaDirScan(int mediaType);

	/* 扫描下一个待处理目录 */
	void ScanNextPendingDir(void);

	/* 取消正在进行的目录扫描 */
	void CancelMediaDirScan(void);
};

/* 媒体播放子场景类 */
struct Av {
    public:
	enum PlayMode {
		SHUFFLE = -1, /* 随机播放，特殊值 */
		ONESHOT = 0, /* 关闭循环：播完一曲后停止 */
		SEQUENTIAL = 1, /* 顺序播放：播完后从头继续 */
		REPEAT_ONE = 2, /* 单曲循环 */
		REPEAT_ALL = 3, /* 全部循环/文件夹循环 */
	};

	enum SkipDirection {
		SKIP_NONE = 0,
		SKIP_FORWARD = 1,
		SKIP_BACKWARD = 2
	};

	PlayMode mPlayMode; /* TODO: 待完成 */
	SkipDirection mLastSkipDirection;
	int mConsecutiveSkipCount;
	bool mIsPlaying;
	int32_t mSessionId;
	HSVC::AvApi mAvApi;
	FmgrSessionMgr mPlayListSession;
	HsvcAvType mAvType;
	HSVC::AvApi::GetAvInfoResult mAvInfo;
	HsvcAvGetMusicMetaInfoResp mMusicInfo;
	int mPendingSeekPosition = -1; /* >=0 表示有待执行的 Seek（秒） */

	Av(const char *avSessionName, const char *playlistSessionName);
	~Av();
	int GetPlayList(FmgrSessionMgr &other);
	void ClearSkipStartPath();
	int Play();
	int Stop();
	int StopKeepPic(); /* 停止播放，但保持画面 */
	int Pause();
	int Resume();
	int Next();
	int Prev();
	int SkipBadFile();
	int Seek(unsigned int seconds);
	int Rotate();

	/* 播放模式控制接口 */
	bool ToggleShuffle(); /* 切换随机播放，返回切换后的状态 */
	void CycleRepeatMode(); /* 循环切换循环模式 */
	bool IsShuffle(); /* 获取是否随机模式 */
	int GetRepeatModeForUI(); /* 获取循环模式（供UI表达式使用） */
	void OpenVideoOutput(void);
	void CloseVideoOutput(void);

    private:
	char *mSubttPath_[HSVC_LOCAL_MP_MAX_SUBTT_NUM];
	void Init();
};

/* 子场景管理类 */
struct SceneMgr {
    public:
	/* File Manager subscene */
	Fmgr *mFmgr = nullptr;

	/* AV subscene */
	Av *mFrontAv = nullptr; /* 前台播放 */
	Av *mBackAv = nullptr; /* 后台播放 */

	int mZoomRateIdx = 2;
	float mZoomRates[5] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };

	unsigned int mUsbDeviceCount = 0;
	unsigned int mSdDeviceCount = 0;

	void (*mFmgrNotifyCb)(Consumer *consumer, const Topic *topic, const Request *request) = nullptr;
	void (*mAvNotifyCb)(Consumer *consumer, const Topic *topic, const Request *request) = nullptr;
	NotifyStrategy mFmgrCbStrategy = DEFAULT_NOTIFY_CB;
	NotifyStrategy mAvCbStrategy = DEFAULT_NOTIFY_CB;
	FrontStorageRemovedCallback mFrontStorageRemovedCb = nullptr;
	void *mFrontStorageRemovedCbUser = nullptr;

	static SceneMgr &Instance(void);

	int SubscribeFmgrNotify(bool subscribe);
	void HandleFmgrNotify(HsvcFmgrNotifyTopic *notify);
	int SubscribeAvNotify(bool subscribe);
	int FmgrInit(string rootPath, int fileFilter = HSVC_FMGR_FILE_TYPE_ALL);
	int FmgrInitForFullPlaylist(string rootPath, int fileFilter = HSVC_FMGR_FILE_TYPE_ALL);
	int FrontAvInit(void);
	int BackAvInit(void);
	int FmgrDeinit(void);
	int FrontAvDeinit(void);
	int BackAvDeinit(void);
	void SetFrontStorageRemovedCallback(FrontStorageRemovedCallback cb, void *user_data);
	void ZoomIn(void);
	void ZoomOut(void);
	void ResetZoom(void);
	void Rotate(void);

	SceneMgr(const SceneMgr &) = delete;
	SceneMgr &operator=(const SceneMgr &) = delete;
	int TransferToBack(void);
	int TransferToFront(void);

	const char *GetUsbPath(void);
	const char *GetSdPath(void);

	void RefreshStoragePaths(void);

	/* 断电恢复播放功能 - 公共接口 */
	int TryRestorePlayback(void); /* 尝试恢复播放，系统启动时调用，返回媒体类型或-1 */
	void ClearSavedPlaybackState(void); /* 清除保存的播放状态 */
	int SavePlaybackState(int mediaType, const char *filePath); /* 保存播放状态 */

	/* 自定义播放区域管理（通用接口，不限媒体类型） */
	void SetCustomPlayerArea(const HsvcDisAreaParam *param); /* param=nullptr 清除 */
	void ApplyCustomPlayerArea(void); /* 应用已保存的区域到当前前台 Av session */
	void SetBlockAvAutoAdvance(bool block); /* 倒车等场景下禁止 EOS 自动切歌/切图 */
	bool IsBlockAvAutoAdvance(void) const;

	char mUsbPath[48] = { 0 };
	char mSdPath[48] = { 0 };
	StorageMediaCache mUsbMediaCache;
	StorageMediaCache mSdMediaCache;
	void SaveFmgrMediaCaches(const Fmgr &fmgr);
	void RestoreFmgrMediaCaches(Fmgr &fmgr);
	void ClearMediaCachesForRoot(const string &rootPath);

    private:
	SceneMgr();
	~SceneMgr();

	/* 断电恢复播放功能 - 私有方法 */
	int LoadSavedPlaybackState(SavedPlaybackState &state); /* 加载保存的状态 */

	/* 自定义播放区域 */
	HsvcDisAreaParam mCustomAreaParam;
	bool mCustomAreaConfigured = false;
	bool mBlockAvAutoAdvance = false;
};

} // namespace HSVC::LOCAL_MP
