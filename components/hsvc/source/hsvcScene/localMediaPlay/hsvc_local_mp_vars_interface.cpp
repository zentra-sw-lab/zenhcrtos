#include "hsvc_local_mp.hpp"

using LMP = HSVC::LOCAL_MP::SceneMgr;

extern "C" {
bool get_var_idv_local_mp_music_has_album_art(void);
void set_var_idv_local_mp_music_has_album_art(bool value);
}

bool get_var_idv_local_mp_music_has_album_art(void)
{
	if (LMP::Instance().mFrontAv &&
	    LMP::Instance().mFrontAv->mAvType == HSVC_AV_TYPE_MUSIC) {
		return LMP::Instance().mFrontAv->mAvInfo.numOfVideo > 0;
	}
	return false;
}

void set_var_idv_local_mp_music_has_album_art(bool value)
{
	(void)value;
}

#ifdef __cplusplus
extern "C" {
#endif
#include <time.h>
#include <stdio.h>

#define CLOCKS_PER_300MS ((clock_t)(CLOCKS_PER_SEC * 3 / 10))

/**
 * @interface get_var
 * @var idv_local_mp_front_isplaying
 * @discription 获取当前播放状态
 */
bool get_var_idv_local_mp_front_isplaying()
{
	if (LMP::Instance().mFrontAv) {
		return LMP::Instance().mFrontAv->mIsPlaying;
	}
	return false;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_isplaying
 * @discription 设置当前播放状态
 */
void set_var_idv_local_mp_front_isplaying(bool value)
{
	if (LMP::Instance().mFrontAv) {
		if (value) {
			/* Resume 成功返回 0，失败则调用 Play 从当前索引播放 */
			if (LMP::Instance().mFrontAv->Resume() != 0) {
				LMP::Instance().mFrontAv->Play();
			}
		} else {
			LMP::Instance().mFrontAv->Pause();
		}
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_front_full_path
 * @discription 获取当前前台播放文件全路径
 */
const char *get_var_idv_local_mp_front_full_path()
{
	static char fullPath[HSVC_FMGR_MAX_PATH_LEN];
	if (LMP::Instance().mFrontAv) {
		LMP::Instance().mFrontAv->mPlayListSession.GetItemFullPath(fullPath);
		return fullPath;
	}
	return "";
}

/**
 * @interface set_var
 * @var idv_local_mp_front_full_path
 * @discription build in
 */
void set_var_idv_local_mp_front_full_path(const char *value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_curr_file
 * @discription 获取当前前台播放文件名
 */
const char *get_var_idv_local_mp_front_curr_file()
{
	if (LMP::Instance().mFrontAv) {
		HSVC::LOCAL_MP::FmgrSessionMgr &fSession = LMP::Instance().mFrontAv->mPlayListSession;
		if (fSession.mItems.size() > 0) {
			return fSession.mItems[fSession.mSelectIdx].name;
		}
	}
	return "";
}

/**
 * @interface set_var
 * @var idv_local_mp_front_curr_file
 * @discription build in
 */
void set_var_idv_local_mp_front_curr_file(const char *value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_play_index
 * @discription 获取当前前台播放文件位于播放列表的索引
 */
int32_t get_var_idv_local_mp_front_play_index()
{
	if (LMP::Instance().mFrontAv) {
		HSVC::LOCAL_MP::FmgrSessionMgr &fSession = LMP::Instance().mFrontAv->mPlayListSession;
		if (fSession.mSelectIdx < fSession.mItems.size()) {
			return fSession.mSelectIdx;
		}
	}
	return -1;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_play_index
 * @discription 设置当前前台播放文件位于播放列表的索引并播放
 */
void set_var_idv_local_mp_front_play_index(int32_t value)
{
	if (LMP::Instance().mFrontAv) {
		HSVC::LOCAL_MP::FmgrSessionMgr &fSession = LMP::Instance().mFrontAv->mPlayListSession;
		if (value < fSession.mItems.size()) {
			fSession.mSelectIdx = value;
			LMP::Instance().mFrontAv->Play();
		}
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_front_playlist_update
 * @discription 获取前台播放列表更新状态
 */
int32_t get_var_idv_local_mp_front_playlist_update()
{
	if (LMP::Instance().mFrontAv) {
		return LMP::Instance().mFrontAv->mPlayListSession.mItemsUpdated;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_playlist_update
 * @discription build in
 */
void set_var_idv_local_mp_front_playlist_update(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_usb_count
 * @discription 获取当前挂载的 USB 设备数量
 */
int32_t get_var_idv_local_mp_usb_count()
{
	return LMP::Instance().mUsbDeviceCount;
}

/**
 * @interface set_var
 * @var idv_local_mp_usb_count
 * @discription build in
 */
void set_var_idv_local_mp_usb_count(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_sd_count
 * @discription 获取当前挂载的 SD 设备数量
 */
int32_t get_var_idv_local_mp_sd_count()
{
	return LMP::Instance().mSdDeviceCount;
}

/**
 * @interface set_var
 * @var idv_local_mp_sd_count
 * @discription build in
 */
void set_var_idv_local_mp_sd_count(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_pic_width
 * @discription 获取当前前台播放画面的宽度
 */
int32_t get_var_idv_local_mp_front_pic_width()
{
	if (LMP::Instance().mFrontAv) {
		HSVC::AvApi::GetAvInfoResult &avinfo = LMP::Instance().mFrontAv->mAvInfo;
		if (avinfo.avInfo.size() > 0) {
			HsvcAvInfo &info = avinfo.avInfo.at(avinfo.currVideo);
			return info.width;
		}
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_pic_width
 * @discription build in
 */
void set_var_idv_local_mp_front_pic_width(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_pic_height
 * @discription 获取当前前台播放画面的高度
 */
int32_t get_var_idv_local_mp_front_pic_height()
{
	if (LMP::Instance().mFrontAv) {
		HSVC::AvApi::GetAvInfoResult &avinfo = LMP::Instance().mFrontAv->mAvInfo;
		if (avinfo.avInfo.size() > 0) {
			HsvcAvInfo &info = avinfo.avInfo.at(avinfo.currVideo);
			return info.height;
		}
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_pic_height
 * @discription build in
 */
void set_var_idv_local_mp_front_pic_height(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_filesize
 * @discription 获取当前前台播放文件大小
 */
int32_t get_var_idv_local_mp_front_filesize()
{
	if (LMP::Instance().mFrontAv) {
		return (int32_t)(LMP::Instance().mFrontAv->mAvInfo.fileSize);
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_filesize
 * @discription build in
 */
void set_var_idv_local_mp_front_filesize(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_position
 * @discription 获取当前前台播放进度
 */
int32_t get_var_idv_local_mp_front_position()
{
	static uint64_t lastTime;
	static int32_t cachedValue = 0;
	if (LMP::Instance().mFrontAv && LMP::Instance().mFrontAv->mIsPlaying) {
		struct timespec ts;
		clock_gettime(CLOCK_MONOTONIC, &ts);
		uint64_t now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
		if (now - lastTime >= 300) {
			cachedValue = LMP::Instance().mFrontAv->mAvApi.GetPosition();
			lastTime = now;
		}
	}
	return cachedValue;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_position
 * @discription 设置当前前台播放进度
 */
void set_var_idv_local_mp_front_position(int32_t value)
{
	if (LMP::Instance().mFrontAv) {
		auto av = LMP::Instance().mFrontAv;

		static uint64_t lastSeekMs = 0;
		struct timespec ts;
		clock_gettime(CLOCK_MONOTONIC, &ts);
		uint64_t nowMs = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
		if(av->mAvType == HSVC_AV_TYPE_MUSIC)
		{
			uint32_t throttleMs = 100;
			if (nowMs - lastSeekMs < throttleMs) {
				return;
			}
			lastSeekMs = nowMs;
		}


		av->mAvApi.Seek(value);
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_front_position_formatted
 * @discription 获取当前前台播放进度（格式化字符串，格式：HH:MM:SS）
 */
const char *get_var_idv_local_mp_front_position_formatted()
{
	static char formatted[16];
	int32_t totalSeconds = get_var_idv_local_mp_front_position();

	int32_t hours = totalSeconds / 3600;
	int32_t minutes = (totalSeconds % 3600) / 60;
	int32_t seconds = totalSeconds % 60;

	snprintf(formatted, sizeof(formatted), "%02ld:%02ld:%02ld",
		(long int)hours, (long int)minutes, (long int)seconds);
	return formatted;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_position_formatted
 * @discription build in
 */
void set_var_idv_local_mp_front_position_formatted(const char *value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_duration
 * @discription 获取当前前台播放文件总时长
 */
int32_t get_var_idv_local_mp_front_duration()
{
	int32_t ret = 1;
	if (LMP::Instance().mFrontAv) {
		ret = LMP::Instance().mFrontAv->mAvInfo.duration;
		// 防止除0
		if (ret <= 0) {
			ret = 1;
		}
	}
	return ret;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_duration
 * @discription build in
 */
void set_var_idv_local_mp_front_duration(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_duration_formatted
 * @discription 获取当前前台播放文件总时长（格式化字符串，格式：HH:MM:SS）
 */
const char *get_var_idv_local_mp_front_duration_formatted()
{
	static char formatted[16];
	int32_t totalSeconds = get_var_idv_local_mp_front_duration();

	int32_t hours = totalSeconds / 3600;
	int32_t minutes = (totalSeconds % 3600) / 60;
	int32_t seconds = totalSeconds % 60;

	snprintf(formatted, sizeof(formatted), "%02ld:%02ld:%02ld",
		(long int)hours, (long int)minutes, (long int)seconds);
	return formatted;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_duration_formatted
 * @discription build in
 */
void set_var_idv_local_mp_front_duration_formatted(const char *value)
{
}

// ============================================================================
// Filelist Vars 接口
// ============================================================================

/**
 * @interface get_var
 * @var idv_filelist_dir_count
 * @description 获取目录列表数量
 */
int32_t get_var_idv_local_mp_filelist_dir_count()
{
	if (LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->GetMediaDirCount();
	}
	return 0;
}

void set_var_idv_local_mp_filelist_dir_count(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_filelist_file_count
 * @description 获取文件列表数量
 */
int32_t get_var_idv_local_mp_filelist_file_count()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFrontAv->mPlayListSession.mTotal > 0)
		return (int32_t)LMP::Instance().mFrontAv->mPlayListSession.mTotal;
	if (LMP::Instance().mFmgr)
		return (int32_t)LMP::Instance().mFmgr->mFilePreviewSession.mTotal;
	return 0;
}

void set_var_idv_local_mp_filelist_file_count(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_filelist_playlist_update
 * @description 获取文件列表预览更新状态
 */
int32_t get_var_idv_local_mp_filelist_playlist_update()
{
	if (LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mFilePreviewSession.mItemsUpdated;
	}
	return 0;
}

void set_var_idv_local_mp_filelist_playlist_update(int32_t value)
{
	if (LMP::Instance().mFmgr) {
		LMP::Instance().mFmgr->mFilePreviewSession.mItemsUpdated = value;
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_filelist_dir_update
 * @description 获取目录列表更新状态 (建议在 LoadMediaDirs 完后递增)
 */
int32_t get_var_idv_local_mp_filelist_dir_update()
{
	if (LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mDirSession.mItemsUpdated;
	}
	return 0;
}

void set_var_idv_local_mp_filelist_dir_update(int32_t value)
{
	if (LMP::Instance().mFmgr) {
		LMP::Instance().mFmgr->mDirSession.mItemsUpdated = value;
	}
}

/**
 * @interface get_var
 * @var idv_filelist_media_type
 * @description 获取当前媒体类型 (1=VIDEO, 2=MUSIC, 3=PHOTO)
 */
int32_t get_var_idv_local_mp_filelist_media_type()
{
	if (LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->GetCurrentMediaType();
	}
	return 2; // 默认 MUSIC
}

/**
 * @interface set_var
 * @var idv_filelist_media_type
 * @description 切换媒体类型（不重新扫描目录列表，只更新文件列表）
 */
void set_var_idv_local_mp_filelist_media_type(int32_t value)
{
	if (LMP::Instance().mFmgr) {
		// 【性能优化】使用 ChangeMediaType 而非 LoadMediaDirs
		// ChangeMediaType 只更新过滤器并重新扫描当前目录的文件
		LMP::Instance().mFmgr->ChangeMediaType(value);
	}
}

/**
 * @interface get_var
 * @var idv_filelist_selected_dir
 * @description 获取当前选中目录索引
 */
int32_t get_var_idv_local_mp_filelist_selected_dir()
{
	if (LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->GetSelectedDirIdx();
	}
	return -1;
}

/**
 * @interface set_var
 * @var idv_filelist_selected_dir
 * @description 选中目录，联动刷新文件列表
 */
void set_var_idv_local_mp_filelist_selected_dir(int32_t value)
{
	if (LMP::Instance().mFmgr) {
		LMP::Instance().mFmgr->SelectMediaDir(value);
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_front_artist
 * @discription 获取当前前台播放的歌手名
 */
const char *get_var_idv_local_mp_front_artist()
{
	if (LMP::Instance().mFrontAv) {
		return LMP::Instance().mFrontAv->mMusicInfo.artist;
	}
	return "";
}

/**
 * @interface set_var
 * @var idv_local_mp_front_artist
 * @discription build in
 */
void set_var_idv_local_mp_front_artist(const char *value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_front_album
 * @discription 获取当前前台播放的专辑名
 */
const char *get_var_idv_local_mp_front_album()
{
	if (LMP::Instance().mFrontAv) {
		return LMP::Instance().mFrontAv->mMusicInfo.album;
	}
	return "";
}

/**
 * @interface set_var
 * @var idv_local_mp_front_album
 * @discription build in
 */
void set_var_idv_local_mp_front_album(const char *value)
{
}

// ============================================================================
// 播放模式 Vars 接口
// ============================================================================

/**
 * @interface get_var
 * @var idv_local_mp_front_is_shuffle
 * @description 获取是否随机播放模式
 */
bool get_var_idv_local_mp_front_is_shuffle()
{
	if (LMP::Instance().mFrontAv) {
		return LMP::Instance().mFrontAv->IsShuffle();
	}
	return false;
}

/**
 * @interface set_var
 * @var idv_local_mp_front_is_shuffle
 * @description 切换随机播放模式
 */
void set_var_idv_local_mp_front_is_shuffle(bool value)
{
	if (LMP::Instance().mFrontAv) {
		LMP::Instance().mFrontAv->ToggleShuffle();
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_front_repeat_mode
 * @description 获取循环模式 (0=关闭, 1=顺序, 2=单曲循环, 3=全部循环)
 */
int32_t get_var_idv_local_mp_front_repeat_mode()
{
	if (LMP::Instance().mFrontAv) {
		return LMP::Instance().mFrontAv->GetRepeatModeForUI();
	}
	return 3; // 默认 REPEAT_ALL
}

/**
 * @interface set_var
 * @var idv_local_mp_front_repeat_mode
 * @description 循环切换循环模式
 */
void set_var_idv_local_mp_front_repeat_mode(int32_t value)
{
	if (LMP::Instance().mFrontAv) {
		LMP::Instance().mFrontAv->CycleRepeatMode();
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_back_curr_file
 * @discription 获取当前后台播放文件名
 */
const char *get_var_idv_local_mp_back_curr_file()
{
	auto &mgr = LMP::Instance();
	HSVC::LOCAL_MP::Av *av = mgr.mBackAv ? mgr.mBackAv : mgr.mFrontAv;
	if (av) {
		HSVC::LOCAL_MP::FmgrSessionMgr &fSession = av->mPlayListSession;
		if (fSession.mItems.size() > 0) {
			return fSession.mItems[fSession.mSelectIdx].name;
		}
	}
	return "";
}

/**
 * @interface set_var
 * @var idv_local_mp_back_curr_file
 * @discription build in
 */
void set_var_idv_local_mp_back_curr_file(const char *value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_back_full_path
 * @discription 获取当前后台播放文件全路径
 */
const char *get_var_idv_local_mp_back_full_path()
{
	static char fullPath[HSVC_FMGR_MAX_PATH_LEN];
	fullPath[0] = '\0';
	auto &mgr = LMP::Instance();
	HSVC::LOCAL_MP::Av *av = mgr.mBackAv ? mgr.mBackAv : mgr.mFrontAv;
	if (av) {
		av->mPlayListSession.GetItemFullPath(fullPath);
	}
	return fullPath;
}

/**
 * @interface set_var
 * @var idv_local_mp_back_full_path
 * @discription build in
 */
void set_var_idv_local_mp_back_full_path(const char *value)
{
	(void)value;
}

/**
 * @interface get_var
 * @var idv_local_mp_back_isplaying
 * @discription 获取当前后台播放状态
 */
bool get_var_idv_local_mp_back_isplaying()
{
	auto &mgr = LMP::Instance();
	HSVC::LOCAL_MP::Av *av = mgr.mBackAv ? mgr.mBackAv : mgr.mFrontAv;
	if (av) {
		return av->mIsPlaying;
	}
	return false;
}

/**
 * @interface set_var
 * @var idv_local_mp_back_isplaying
 * @discription 设置当前后台播放状态
 */
void set_var_idv_local_mp_back_isplaying(bool value)
{
	auto &mgr = LMP::Instance();
	HSVC::LOCAL_MP::Av *av = mgr.mBackAv ? mgr.mBackAv : mgr.mFrontAv;
	if (av) {
		if (value) {
			av->Resume();
		} else {
			av->Pause();
		}
	}
}

/**
 * @interface get_var
 * @var idv_local_mp_dir_session_update
 * @discription 获取目录会话更新状态
 */
int32_t get_var_idv_local_mp_dir_session_update()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mDirSession.mItemsUpdated;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_dir_session_update
 * @discription build in
 */
void set_var_idv_local_mp_dir_session_update(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_dir_session_select_idx
 * @discription 获取目录会话选中索引
 */
int32_t get_var_idv_local_mp_dir_session_select_idx()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mDirSession.mSelectIdx;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_dir_session_select_idx
 * @discription build in
 */
void set_var_idv_local_mp_dir_session_select_idx(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_dir_session_total
 * @discription 获取目录会话总项数
 */
int32_t get_var_idv_local_mp_dir_session_total()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mDirSession.mTotal;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_dir_session_total
 * @discription build in
 */
void set_var_idv_local_mp_dir_session_total(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_file_preview_update
 * @discription 获取文件预览会话更新状态
 */
int32_t get_var_idv_local_mp_file_preview_update()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mFilePreviewSession.mItemsUpdated;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_file_preview_update
 * @discription build in
 */
void set_var_idv_local_mp_file_preview_update(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_file_preview_select_idx
 * @discription 获取文件预览会话选中索引
 */
int32_t get_var_idv_local_mp_file_preview_select_idx()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mFilePreviewSession.mSelectIdx;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_file_preview_select_idx
 * @discription build in
 */
void set_var_idv_local_mp_file_preview_select_idx(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_file_preview_total
 * @discription 获取文件预览会话总项数
 */
int32_t get_var_idv_local_mp_file_preview_total()
{
	if (LMP::Instance().mFrontAv && LMP::Instance().mFmgr) {
		return LMP::Instance().mFmgr->mFilePreviewSession.mTotal;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_local_mp_file_preview_total
 * @discription build in
 */
void set_var_idv_local_mp_file_preview_total(int32_t value)
{
}

/**
 * @interface get_var
 * @var idv_local_mp_zoom_rate_idx
 * @discription 获取当前缩放倍率索引 (0=0.5x, 1=0.75x, 2=1.0x, 3=1.5x, 4=2.0x)
 */
int32_t get_var_idv_local_mp_zoom_rate_idx()
{
	return LMP::Instance().mZoomRateIdx;
}

/**
 * @interface set_var
 * @var idv_local_mp_zoom_rate_idx
 * @discription build in
 */
void set_var_idv_local_mp_zoom_rate_idx(int32_t value)
{
}

#ifdef __cplusplus
}
#endif
