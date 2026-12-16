#ifndef __HSVC_NETUPG_H__
#define __HSVC_NETUPG_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_NETUPG_SERVICE "NETUPG"

typedef enum {
	HSVC_NETUPG_SAVE_TYPE_MEM, //donwload to memory
	HSVC_NETUPG_SAVE_TYPE_FILE, //download to file
} HsvcNetUpgSaveType;

typedef enum {
	HSVC_NETUPG_NOTIFY_UPG_PROGRESS,
	HSVC_NETUPG_NOTIFY_UPG_NETWORK_ERR,
	HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR,
	HSVC_NETUPG_NOTIFY_UPG_VERSION_IS_OLD,
	HSVC_NETUPG_NOTIFY_UPG_PRODUCT_ID_MISMATCH,
	HSVC_NETUPG_NOTIFY_UPG_SERVER_FAIL,
	HSVC_NETUPG_NOTIFY_UPG_USER_STOP_DOWNLOAD,
	HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH,
	HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_OK,
	HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_FAIL,
} HsvcNetUpgNotifyType;

typedef enum {
	HSVC_NETUPG_URL_REQ_TYPE_URL_CHECK, //check upgrade url
	HSVC_NETUPG_URL_REQ_TYPE_CONFIG, //url is http config
	HSVC_NETUPG_URL_REQ_TYPE_RAW,  //url is firmware URL
} HsvcNetUpgUrlReqType;

typedef int (*HsvcNetUpgEventCb)(HsvcNetUpgNotifyType event, uint32_t param, void *usrData);

typedef enum {
	HSVC_NETUPG_MSG_UPGRADE_START,
	HSVC_NETUPG_MSG_UPGRADE_STOP,
	HSVC_NETUPG_MSG_DOWNLOAD_START,
	HSVC_NETUPG_MSG_DOWNLOAD_STOP,
	HSVC_NETUPG_MSG_GET_UPGRADE_URL,
} HsvcNetUpgMsgType;

typedef struct {
	HsvcNetUpgUrlReqType reqType;

	//The user data will pass back to user in callback function
	void *userData;

	HsvcNetUpgSaveType saveType;

	int fileLen; 
	char filePath[0]; //download to the filePath, else if download to memory!
} HsvcNetUpgArgs;

typedef struct
{
	//For download progress and other events
	HsvcNetUpgEventCb eventCb;

	//The user data will pass back to user in callback function
	void *userData;

	//blocked mode or none-block mode. The api 
	//return when download finished in block mode.
	bool blockMode;

	HsvcNetUpgSaveType saveType;

	//Valid if saveType=HSVC_NETUPG_SAVE_TYPE_MEM.Download URL data to the buffer
	uint8_t *data;
	//Valid if saveType=HSVC_NETUPG_SAVE_TYPE_MEM.The size of data buffer
	uint32_t size;

	//Download URL, the length of URL string.
	int urlLenth;
	//Valid if saveType=HSVC_NETUPG_SAVE_TYPE_FILE.Save to file, the length of file path string
	int fileLength;
	char path[0]; //For url string and file path string, urlLenth+1+fileLength+1
} HsvcNetUpgDataArgs;

typedef struct {
	char *data;
	uint32_t size;	
} HsvcNetUpgSaveArgs;

typedef struct {
	HsvcNetUpgNotifyType notifyType;
	void *userData;
	union {
		uint32_t value;
		HsvcNetUpgSaveArgs saveBuff;
	};

	int length;
	char saveFile[0];
} HsvcNetUpgNotifyTopic;

#ifdef __cplusplus
}
#endif


#endif //endif of #define __HSVC_NETUPG_H__