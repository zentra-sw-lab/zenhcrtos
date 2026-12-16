/**
* @file
* @brief                Hichip File Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_FMGR_H__
#define __HSVC_FMGR_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_FMGR_SERVICE "FileManager"

#define HSVC_FMGR_MAX_PATH_LEN           (1024 - 5)
#define HSVC_FMGR_MAX_FILENAME_LEN       (128 - 4)

#define HSVC_FMGR_FILE_TYPE_DIR          (1 << 1)
#define HSVC_FMGR_FILE_TYPE_VIDEO        (1 << 2)
#define HSVC_FMGR_FILE_TYPE_MUSIC        (1 << 3)
#define HSVC_FMGR_FILE_TYPE_PHOTO        (1 << 4)
#define HSVC_FMGR_FILE_TYPE_TXT          (1 << 5)
#define HSVC_FMGR_FILE_TYPE_EBOOK        (1 << 6)
#define HSVC_FMGR_FILE_TYPE_OTHER        (1 << 7)
#define HSVC_FMGR_FILE_TYPE_ALL          (0x7fUL)

typedef enum {
	HSVC_FMGR_MSG_OPEN_SESSION,
	HSVC_FMGR_MSG_NEW_LIST,
	HSVC_FMGR_MSG_DELETE_LIST,
	HSVC_FMGR_MSG_GET_ITEMS,
	HSVC_FMGR_MSG_GET_ITEM_FULL_PATH,
	HSVC_FMGR_MSG_GET_SUBTT_ITEMS,
	HSVC_FMGR_MSG_GET_SUBTT_ITEM_FULL_PATH,
	HSVC_FMGR_MSG_GET_LISTINFO,
	HSVC_FMGR_MSG_GET_STORAGE_COUNT,
	HSVC_FMGR_MSG_GET_DIRECTORY_PATHS,
	HSVC_FMGR_MSG_NEW_MEDIA_SNAPSHOT,
	HSVC_FMGR_MSG_CLONE_MEDIA_SNAPSHOT,
} HsvcFmgrMsgType;

typedef enum {
	HSVC_FMGR_NOTIFY_USB_MOUNT,
	HSVC_FMGR_NOTIFY_USB_UNMOUNT,
	HSVC_FMGR_NOTIFY_USB_MOUNT_FAIL,
	HSVC_FMGR_NOTIFY_USB_UNMOUNT_FAIL,
	HSVC_FMGR_NOTIFY_SD_MOUNT,
	HSVC_FMGR_NOTIFY_SD_UNMOUNT,
	HSVC_FMGR_NOTIFY_SD_MOUNT_FAIL,
	HSVC_FMGR_NOTIFY_SD_UNMOUNT_FAIL,
	HSVC_FMGR_NOTIFY_USB_UNMOUNT_SUCCESS,
	HSVC_FMGR_NOTIFY_SD_UNMOUNT_SUCCESS,
	HSVC_FMGR_NOTIFY_LIST_UPDATED,
	HSVC_FMGR_NOTIFY_SCAN_FINISHED,
	HSVC_FMGR_NOTIFY_SCAN_CANCELLED,
} HsvcFmgrNotifyType;

typedef struct {
	HsvcFmgrNotifyType notifyType;
	char mountPoint[48];
	int32_t sessionId;
	unsigned int totalCount;
	unsigned int dirCount;
	unsigned int newCount;
} HsvcFmgrNotifyTopic;

typedef struct {
	unsigned int type;               /* see HSVC_FMGR_FILE_TYPE_<xxx> */
	unsigned int hash;
	char name[HSVC_FMGR_MAX_FILENAME_LEN];
} HsvcFmgrItem;

typedef struct {
	unsigned int typeFilter;        /* multiple Bits of HSVC_FMGR_FILE_TYPE_<xxx> */
	unsigned int stopCount;
	unsigned int flushThreshold;
	unsigned char isRecursiveScan;
	char path[HSVC_FMGR_MAX_PATH_LEN];
} HsvcFmgrNewListReq;

typedef struct {
	unsigned int dirCount;
	unsigned int totalCount;
} HsvcFmgrNewListResp;

#define HSVC_FMGR_MEDIA_TYPES (HSVC_FMGR_FILE_TYPE_MUSIC | HSVC_FMGR_FILE_TYPE_VIDEO | HSVC_FMGR_FILE_TYPE_PHOTO)
#define HSVC_FMGR_SNAPSHOT_PER_TYPE_MAX 20000u
typedef struct {
	int32_t sourceSessionId;
	unsigned int typeFilter; /* exactly one media type; no disk fallback */
} HsvcFmgrCloneMediaSnapshotReq;
typedef struct {
	unsigned int startId;
	unsigned int num;
} HsvcFmgrGetItemsReq;

typedef struct {
	unsigned int num;
	HsvcFmgrItem items[0];
} HsvcFmgrGetItemsResp;
#define HSVC_FMGR_DIRECTORY_BATCH_MAX 16
typedef struct {
	unsigned int num;
	char paths[0][HSVC_FMGR_MAX_PATH_LEN];
} HsvcFmgrDirectoryPathsResp;

typedef struct {
	unsigned int numSubtt;
	char path[HSVC_FMGR_MAX_PATH_LEN];
} HsvcFmgrGetItemFullPathResp;

typedef struct {
	unsigned int itemId;
	unsigned int startSubttId;
	unsigned int numSubtt;
} HsvcFmgrGetSubttItemsReq;

typedef struct {
	unsigned int num;
	HsvcFmgrItem items[0];
} HsvcFmgrGetSubttItemsResp;

typedef struct {
	unsigned int itemId;
	unsigned int subttId;
} HsvcFmgrGetSubttItemFullPathReq;

typedef struct {
	char path[HSVC_FMGR_MAX_PATH_LEN];
} HsvcFmgrGetSubttItemFullPathResp;

typedef struct {
	unsigned int usbCount;
	unsigned int sdCount;
} HsvcFmgrStorageCountResp;

#ifdef __cplusplus
}
#endif

#endif
