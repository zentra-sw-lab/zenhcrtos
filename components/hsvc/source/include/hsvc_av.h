/**
 * @file
 * @brief                Hichip File Manager Service
 * @par Copyright(c):    Hichip Semiconductor (c) 2023
 */

#ifndef __HSVC_AV_H__
#define __HSVC_AV_H__

#include "hsvc_com.h"
#include "hsvc_property.h"
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_AV_SERVICE "AV"

#define HSVC_AV_MAX_URI_LEN (4096)

typedef enum {
	HSVC_AV_MSG_OPEN_SESSION,
	HSVC_AV_MSG_CREATE,
	HSVC_AV_MSG_PLAY,
	HSVC_AV_MSG_CREATE_AND_PLAY,
	HSVC_AV_MSG_CREATE_LOCAL_AND_PLAY,
	HSVC_AV_MSG_STOP,
	HSVC_AV_MSG_PAUSE,
	HSVC_AV_MSG_RESUME,
	HSVC_AV_MSG_SEEK,
	HSVC_AV_MSG_SET_PLAY_RATE,
	HSVC_AV_MSG_SET_AUDIO_TRACK,
	HSVC_AV_MSG_SET_VIDEO_TRACK,
	HSVC_AV_MSG_SET_SUBTT_TRACK,
	HSVC_AV_MSG_GET_POSITION,
	HSVC_AV_MSG_GET_DURATION,
	HSVC_AV_MSG_GET_AV_INFO,
	HSVC_AV_MSG_GET_CURRENT_VIDEO_INFO,
	HSVC_AV_MSG_GET_MUSIC_META_INFO,
	HSVC_AV_MSG_GET_PHOTO_META_INFO,
	HSVC_AV_MSG_GET_ATTACHMENT,
	HSVC_AV_MSG_TRANSCODE_SYNC,
	HSVC_AV_MSG_TRANSCODE_ASYNC,
	HSVC_AV_MSG_TRANSCODE_ASYNC_WITH_PRIO,
	HSVC_AV_MSG_TRANSCODE_ASYNC_SET_QUEUE_SIZE,
	HSVC_AV_MSG_TRANSCODE_ASYNC_CANCEL,
	HSVC_AV_MSG_TRANSCODE_ASYNC_STOP,
	HSVC_AV_MSG_SPECTRUM_START,
	HSVC_AV_MSG_SPECTRUM_STOP,

	HSVC_AV_MSG_SET_EFFECT,
	HSVC_AV_MSG_SET_DISPLAY_MODE,
	HSVC_AV_MSG_SET_MULTI_GRID_MODE,

	HSVC_AV_MSG_PHOTO_CLOCKWISE,
	HSVC_AV_MSG_PHOTO_ANTICLOCKWISE,
	HSVC_AV_MSG_GET_PHOTO_INFO,
	HSVC_AV_MSG_SET_PLAYER_ARGS,
	HSVC_AV_MSG_GET_PLAYER_ARGS,
	HSVC_AV_MSG_SET_VIDEO_ENABLE,

	HSVC_AV_MSG_GET_ROTATE_TYPE,
	HSVC_AV_MSG_SET_RECT,
	HSVC_AV_MSG_GET_LIST_IS_EMPTY,
	HSVC_AV_MSG_SET_PHOTO_SWIPE,
	HSVC_AV_MSG_SET_PHOTO_NEIGHBORS,
	HSVC_AV_MSG_GET_PHOTO_FOREGROUND_DECODING,
} HsvcAvMsgType;

typedef enum {
	HSVC_AV_PHOTO_SWIPE_CMD_INTERACTIVE = 0,
	HSVC_AV_PHOTO_SWIPE_CMD_PROGRESS,
	HSVC_AV_PHOTO_SWIPE_CMD_FINISH,
} HsvcAvPhotoSwipeCmd;

#define HSVC_AV_PHOTO_SWIPE_PACK(cmd, arg) \
	((void *)(unsigned long)(((unsigned)(cmd) & 0xffu) | (((unsigned)(arg) & 0xffffu) << 8)))
#define HSVC_AV_PHOTO_SWIPE_UNPACK_CMD(data) ((int)((unsigned long)(data) & 0xffu))
#define HSVC_AV_PHOTO_SWIPE_UNPACK_ARG(data) ((int)(((unsigned long)(data) >> 8) & 0xffffu))

typedef struct {
	unsigned int offsetPrev;
	unsigned int offsetNext;
	char buf[0];
} HsvcAvSetPhotoNeighborsReq;

typedef enum {
	HSVC_AV_NOTIFY_STATE_EOS,
	HSVC_AV_NOTIFY_STATE_TRICK_EOS,
	HSVC_AV_NOTIFY_STATE_TRICK_BOS,
	HSVC_AV_NOTIFY_OPEN_FILE_FAILED,
	HSVC_AV_NOTIFY_ERR_UNDEFINED,
	HSVC_AV_NOTIFY_UNSUPPORT_FORMAT,
	HSVC_AV_NOTIFY_BUFFERING,
	HSVC_AV_NOTIFY_STATE_PLAYING,
	HSVC_AV_NOTIFY_STATE_PAUSED,
	HSVC_AV_NOTIFY_STATE_READY,
	HSVC_AV_NOTIFY_READ_TIMEOUT,
	HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO,
	HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO,
	HSVC_AV_NOTIFY_UNSUPPORT_VIDEO_TYPE,
	HSVC_AV_NOTIFY_UNSUPPORT_AUDIO_TYPE,
	HSVC_AV_NOTIFY_AUDIO_DECODE_ERR,
	HSVC_AV_NOTIFY_VIDEO_DECODE_ERR,
	HSVC_AV_NOTIFY_HTTP_FORBIDDEN,
	HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_DECODED,
	HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED,
	HSVC_AV_NOTIFY_REPLAY_FIRST_VIDEO_FRAME_SHOWED,
	HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_TRANSCODED,
	HSVC_AV_NOTIFY_MEDIA_INFO_UPDATED,
	HSVC_AV_NOTIFY_TRANSCODE_ASYNC_FINISHED_ONE,
	HSVC_AV_NOTIFY_SPECTRUM_GET_DATA_DONE,
	HSVC_AV_NOTIFY_SUBTITLE_OFF,
	HSVC_AV_NOTIFY_SUBTITLE_ON
} HsvcAvNotifyType;

typedef int (*AvReadDataCallback)(void *opaque, char *buf, int bufsize);

typedef enum {
	HSVC_SUBTITLE_NONE,
	HSVC_SUBTITLE_BITMAP,
	HSVC_SUBTITLE_TEXT,
	HSVC_SUBTITLE_ASS,
} HSVCAvSubtitleType;

typedef enum {
	HSVC_AV_TYPE_UNSPECIFIED = 0,
	HSVC_AV_TYPE_VIDEO,
	HSVC_AV_TYPE_MUSIC,
	HSVC_AV_TYPE_PHOTO
} HsvcAvType;

typedef struct {
	uint32_t opaque;
	int width;
	int height;
	int size;
	int exifRotate;
	int exifMirror;
	char data[0];
} HsvcAvTranscodeResp;

typedef struct {
	int numCol;
	int data[0];
} HsvcSpectrumData;

typedef struct {
	int sessionId;
	int numCol;
	int refreshInterval; // in ms
} HsvcSpectrumArgs;

typedef struct {
	uint16_t type; // 0: pic ;  others: text or ass or ....
	int width;
	int height;
	int size;
	uint8_t data[0];
} HsvcAvSubtitle;

typedef struct {
	int32_t sessionId;
	HsvcAvNotifyType notifyType;
	HsvcAvType mediaType;
	union {
		char extraInfo[128 - 8];
		HsvcAvTranscodeResp transcodeResponse;
		HsvcSpectrumData spectrum_data;
		HsvcAvSubtitle subtt;
	};
} HsvcAvNotifyTopic;

typedef struct {
	char *uri;
	char *uri2nd;
	unsigned int offsetUri;
	unsigned int offsetUri2nd;
	unsigned int numSubtt;
	unsigned int numExtAudio;
	HsvcAvType mediaType;
	unsigned int offsetSubtt[10];
	unsigned int offsetExtAudio[10];
	unsigned int offsetDefaultAudio;
	char buf[0];
} HsvcAvCreateReq;

typedef struct {
	int index;
	char langCode[5];
	char type[16];
	int width;
	int height;
	float frameRate;
	int channels;
	int sampleRate;
	int depth;
	bool isExternal;
} HsvcAvInfo;

typedef struct {
	uint32_t duration; /* in seconds */
	int64_t fileSize;
	int64_t bitRate;
	uint8_t isLive;
	int numOfVideo;
	int numOfAudio;
	int numOfSubtt;
	int currVideo;
	int currAudio;
	int currSubtt;
	HsvcAvInfo avInfo[0]; /* Ordered by videos then audios then subtitles */
} HsvcAvGetAvInfoResp;

typedef struct {
	uint32_t duration; /* in seconds */
	int64_t fileSize;
	char artist[128]; /* only used in id3-mp3 */
	char album[128];  /* only used in id3-mp3 */
	char title[128];  /* only used in id3-mp3 */
	char TYER[128];	  /* only used in id3-mp3, the publish time of the mp3 */
} HsvcAvGetMusicMetaInfoResp;

typedef struct {
	char datetime[128];	   /* only used in exif-jpg, photo time */
	char orientation[128]; /* only used in exif-jpg, photo orientation */
	char gpslatitude[128]; /* only used in exif-jpg, photo location */
	char make[128];		   /* only used in exif-jpg, photographer. */
} HsvcAvGetPhotoMetaInfoResp;

typedef struct {
	int width;
	int height;
	time_t datetime;
	int64_t fileSize;
} HsvcAvGetPhotoInfoResp;

typedef struct {
	int mjpgSize;
	unsigned char mjpg[0];
} HsvcAvGetAttachmentResp;

typedef enum {
	/*
	 * Transcode display modes mirror HsvcPhotoDisplayMode so a transcoded
	 * still image can match the photo playback display effect.
	 *
	 * FIT: keep aspect ratio and fit the full image inside the target; padding
	 *      uses blurred background. Mirrors HSVC_PHOTO_DIS_MODE_AUTO.
	 * CENTER: keep aspect ratio, fill the target, and crop from center. Mirrors
	 *         HSVC_PHOTO_DIS_MODE_CROP.
	 * STRETCH: ignore aspect ratio and stretch to full target. Mirrors
	 *          HSVC_PHOTO_DIS_MODE_FULLSCREEN.
	 * SCALE: keep aspect ratio and fit the full image inside the target. Mirrors
	 *        HSVC_PHOTO_DIS_MODE_SCALE.
	 * REALSIZE: center the original-size image and scale if overflow. Mirrors
	 *           HSVC_PHOTO_DIS_MODE_REALSIZE.
	 * REALSIZE_BG: center the original-size image; scale if overflow; padding uses blurred
	 *              background. Mirrors HSVC_PHOTO_DIS_MODE_REALSIZE_BG.
	 */
	AV_TRANSCODE_MODE_FIT = 0,
	AV_TRANSCODE_MODE_CENTER,
	AV_TRANSCODE_MODE_STRETCH,
	AV_TRANSCODE_MODE_SCALE,
	AV_TRANSCODE_MODE_REALSIZE,
	AV_TRANSCODE_MODE_REALSIZE_BG,
} HsvcAvTranscodeMode;

typedef enum {
	AV_TRANSCODE_FORMAT_JPG,
	AV_TRANSCODE_FORMAT_BGRA,	 /* packed BGRA 8:8:8:8, 32bpp, BGRABGRA... */
	AV_TRANSCODE_FORMAT_YUV420P, /* planar YUV 4:2:0, 12bpp, (1 Cr & Cb sample per 2x2 Y samples), IMG_TRANSCODE_YUV420P is used for internal only */
	AV_TRANSCODE_FORMAT_YUV_Y_ONLY,
} HsvcAvTranscodeFormat;

typedef struct {
	char uri[HSVC_AV_MAX_URI_LEN];
	int width;
	int height;
	unsigned int timePos; /* in seconds, used when explicit_start_time == 0 */
	HsvcAvTranscodeMode mode;
	HsvcAvTranscodeFormat format;
	uint32_t opaque;
	void *readData;
	uint32_t readSize;
	/**
	 * If non-zero: passed to HCPlayer start_time directly — (0,1) is duration ratio,
	 * >= 1 is milliseconds. When zero, start_time = timePos * 1000 (legacy).
	 */
	double explicit_start_time;
} HsvcAvTranscodeReq;

typedef struct {
	void *opaqueUri;
	void *opaqueUri2nd;
	AvReadDataCallback readDataCallbackUri;
	AvReadDataCallback readDataCallbackUri2nd;
} HsvcAvCreateLocalReq;

typedef enum {
	HSVC_PHOTO_EFFECT_NULL = 0,
	HSVC_PHOTO_EFFECT_SHUTTERS,
	HSVC_PHOTO_EFFECT_BRUSH,
	HSVC_PHOTO_EFFECT_SLIDE,
	HSVC_PHOTO_EFFECT_MOSAIC,
	HSVC_PHOTO_EFFECT_FADE,
	HSVC_PHOTO_EFFECT_SLIDE2,
	HSVC_PHOTO_EFFECT_RANDOM,
	HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM,
	HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT,
	HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP,
	HSVC_PHOTO_EFFECT_BOX_TOP_LEFT,
	HSVC_PHOTO_EFFECT_BOX_TOP_RIGHT,
	HSVC_PHOTO_EFFECT_BOX_BOTTOM_RIGHT,
	HSVC_PHOTO_EFFECT_BOX_BOTTOM_LEFT,
	HSVC_PHOTO_EFFECT_BOX_TOP_CENTER,
	HSVC_PHOTO_EFFECT_BOX_RIGHT_CENTER,
	HSVC_PHOTO_EFFECT_BOX_BOTTOM_CENTER,
	HSVC_PHOTO_EFFECT_BOX_LEFT_CENTER,
	HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_IN,
	HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_OUT,
	HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT,
	HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT,
	HSVC_PHOTO_EFFECT_PUSH_FROM_TOP,
	HSVC_PHOTO_EFFECT_PUSH_FROM_BOTTOM,
	HSVC_PHOTO_EFFECT_INSERT_SPIN_CLOCKWISE,
	HSVC_PHOTO_EFFECT_INSERT_SPIN_COUNTERCLOCKWISE,
	HSVC_PHOTO_EFFECT_INSERT_CENTER,
	HSVC_PHOTO_EFFECT_INSERT_TOP_LEFT,
	HSVC_PHOTO_EFFECT_INSERT_TOP_RIGHT,
	HSVC_PHOTO_EFFECT_INSERT_BOTTOM_LEFT,
	HSVC_PHOTO_EFFECT_INSERT_BOTTOM_RIGHT,
	HSVC_PHOTO_EFFECT_ROCHADE_RIGHT,
	HSVC_PHOTO_EFFECT_ROCHADE_LEFT,
	HSVC_PHOTO_EFFECT_ROCHADE_UP,
	HSVC_PHOTO_EFFECT_ROCHADE_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_UP,
	HSVC_PHOTO_EFFECT_WAVE_LEFT,
	HSVC_PHOTO_EFFECT_WAVE_RIGHT,
	HSVC_PHOTO_EFFECT_WAVE_LEFT_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_LEFT_UP,
	HSVC_PHOTO_EFFECT_WAVE_RIGHT_UP,
	HSVC_PHOTO_EFFECT_WAVE_RIGHT_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_IN,
	HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_IN,
	HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_OUT,
	HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_OUT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_LEFT_TO_RIGHT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_RIGHT_TO_LEFT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_TO_BOTTOM,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_TO_TOP,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_LEFT_TO_BOTTOM_RIGHT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_RIGHT_TO_BOTTOM_LEFT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_LEFT_TO_TOP_RIGHT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_RIGHT_TO_TOP_LEFT,
	HSVC_PHOTO_EFFECT_WAVE_SINE_RIGHT,
	HSVC_PHOTO_EFFECT_WAVE_SINE_LEFT,
	HSVC_PHOTO_EFFECT_WAVE_SINE_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_SINE_UP,
	HSVC_PHOTO_EFFECT_WAVE_RANDOM_RIGHT,
	HSVC_PHOTO_EFFECT_WAVE_RANDOM_LEFT,
	HSVC_PHOTO_EFFECT_WAVE_RANDOM_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_RANDOM_UP,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_TOP_TO_BOTTOM,
	HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP,
	HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT,
	HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT,
	HSVC_PHOTO_EFFECT_WAVE_TRI_DOWN,
	HSVC_PHOTO_EFFECT_WAVE_TRI_UP,
	HSVC_PHOTO_EFFECT_RECT_CENTER_OUT,
	HSVC_PHOTO_EFFECT_RECT_EDGES_IN,
	HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_IN,
	HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_OUT,
	HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_IN,
	HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_OUT,
	HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CW,
	HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CCW,
	HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CW,
	HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CCW,
	HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CW,
	HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CCW,
	HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CW,
	HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CCW,
	HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CW_CCW,
	HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CCW_CW,
	HSVC_PHOTO_EFFECT_OLD_SPLIT_4_ROTATE_OUT_BOTTOM_CCW_CW,
	HSVC_PHOTO_EFFECT_NEW_SPLIT_4_ROTATE_IN_BOTTOM_CCW_CW,
	HSVC_PHOTO_EFFECT_WAVE_DIAMOND_CENTER_OUT,
	HSVC_PHOTO_EFFECT_WAVE_DIAMOND_EDGES_IN,
	HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_CLOCKWISE,
	HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_COUNTERCLOCKWISE,
	HSVC_PHOTO_EFFECT_2_5D_FLIP_CARD,
	HSVC_PHOTO_EFFECT_2_5D_PAGE_CURL,
	HSVC_PHOTO_EFFECT_2_5D_DOOR_OPEN,
	HSVC_PHOTO_EFFECT_2_5D_GALLERY_STACK,
	HSVC_PHOTO_EFFECT_2_5D_CUBE_TURN,
	HSVC_PHOTO_EFFECT_MAX,
} HsvcPhotoEffectType;

/*
 * Effect pair for the left/right swipe between photos, selected by
 * BR2_PACKAGE_HSVC_AV_PHOTO_SWITCH_EFFECT* (default: zoom push through
 * the axis). Only meaningful with the photo effect pipeline enabled.
 */
HsvcPhotoEffectType hsvc_av_photo_switch_effect_next(void);
HsvcPhotoEffectType hsvc_av_photo_switch_effect_prev(void);

typedef enum {
	/*
	 * FULLSCREEN: ignore aspect ratio and stretch to full target.
	 * SCALE: keep aspect ratio and fit the full image inside the target.
	 * REALSIZE: center the original-size image and scale if overflow.
	 * AUTO: keep aspect ratio and fit the full image inside the target; padding
	 *      uses blurred background.
	 * CROP: keep aspect ratio, fill the target, and crop from center.
	 * REALSIZE_BG: center the original-size image; scale if overflow; padding uses blurred
	 *              background.
	 */
	HSVC_PHOTO_DIS_MODE_FULLSCREEN = 0,
	HSVC_PHOTO_DIS_MODE_SCALE,
	HSVC_PHOTO_DIS_MODE_REALSIZE,
	HSVC_PHOTO_DIS_MODE_AUTO,
	HSVC_PHOTO_DIS_MODE_CROP,
	/** Center 1:1 with blurred letterbox (maps to IMG_DIS_REALSIZE_BG). */
	HSVC_PHOTO_DIS_MODE_REALSIZE_BG,
} HsvcPhotoDisplayMode;

typedef enum {
	HSVC_PHOTO_GRID_1 = 0,
	HSVC_PHOTO_GRID_2,
	HSVC_PHOTO_GRID_3,
	HSVC_PHOTO_GRID_4,
	HSVC_PHOTO_GRID_9,
} HsvcPhotoMultiGridMode;

typedef enum {
	HSVC_PBP_OFF,
	HSVC_PBP_2P_ON,
	HSVC_PBP_MULTI_SCREEN_ON
} HsvcPbpMode;

typedef enum
{
	HSVC_AV_ROTATE_TYPE_0,
	HSVC_AV_ROTATE_TYPE_90,
	HSVC_AV_ROTATE_TYPE_180,
	HSVC_AV_ROTATE_TYPE_270,
} HsvcAvRotateType;

typedef enum {
	HSVC_AV_STOP_DISPLAY_DEFAULT = 0,
	HSVC_AV_STOP_DISPLAY_NONE,
	HSVC_AV_STOP_DISPLAY_CLOSE_VP,
	HSVC_AV_STOP_DISPLAY_KEEP_LAST,
	HSVC_AV_STOP_DISPLAY_FILL_BLACK,
} HsvcAvStopDisplayPolicy;

typedef enum
{
	HSVC_AV_SYNC_TYPE_FREERUN,
	HSVC_AV_SYNC_TYPE_VIDEO_MASTER,
	HSVC_AV_SYNC_TYPE_AUDIO_MASTER,
	HSVC_AV_SYNC_TYPE_SYNC_STC,
	HSVC_AV_SYNC_TYPE_SYNC_STC_SLAVE,
} HsvcAvSyncType;

typedef struct {
	int playAttachedFile;
	int imgDisHoldTime;
	int gifDisInterval;
	int closeVp;
	int fillBlack;
	int backstagePlay;
	int bufferingEnable;
	int bufferingStart;
	int bufferingEnd;
	bool previewEnable;
	bool disableAudio;
	bool disableVideo;
	HsvcPropertyDisArea srcArea;
	HsvcPropertyDisArea dstArea;

	HsvcPropertyMultiDisSrc  multiSrc;
	HsvcDisType disType;
	HsvcDisLayer disLayer;
	HsvcPbpMode pbpMode;
	HsvcAvRotateType rotateType;
	HsvcAvSyncType syncType;
	HsvcAvStopDisplayPolicy displayPolicy;
	int mixPriority;
	bool mixMaximumWeight;
	bool isCycleplay;
} HsvcAvSetPlayerArgsReq;

typedef struct {
	int closeVp;
	int fillBlack;
	/*
	 * Preferred explicit policy for stop-time presentation handling.
	 * When set to HSVC_AV_STOP_DISPLAY_DEFAULT, AV will map legacy
	 * closeVp/fillBlack values for compatibility.
	 */
	HsvcAvStopDisplayPolicy displayPolicy;
} HsvcAvStopReq;

#define HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER \
	((HsvcAvSetPlayerArgsReq){                     \
		.playAttachedFile = 1,                     \
		.imgDisHoldTime = 3000,                    \
		.gifDisInterval = 50,                      \
		.closeVp = 1,                              \
		.fillBlack = 0,                            \
		.backstagePlay = 0,                        \
		.bufferingEnable = 0,                      \
		.bufferingStart = 0,                       \
		.bufferingEnd = 0,                         \
		.previewEnable = false,						\
		.disableAudio = false,                    \
		.disableVideo = false,                    \
		.srcArea = {0, 0, 0, 0},                                        \
		.dstArea = {0, 0, 0, 0},                                        \
		.multiSrc = MULTI_DIS_NONE,                \
		.disType = HSVC_DIS_TYPE_HD,               \
		.disLayer = HSVC_DIS_LAYER_MAIN,           \
		.pbpMode = HSVC_PBP_OFF,                   \
		.rotateType = HSVC_AV_ROTATE_TYPE_0,                   \
		.syncType = HSVC_AV_SYNC_TYPE_AUDIO_MASTER,            \
		.displayPolicy = HSVC_AV_STOP_DISPLAY_DEFAULT,         \
		.mixPriority = 0,                                      \
		.mixMaximumWeight = false,                             \
		.isCycleplay = false,								   \
	})

#ifdef __cplusplus
}
#endif

#endif
