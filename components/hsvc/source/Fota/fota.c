#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <dirent.h>
#include <sys/stat.h>

#include <log_inner.h>
#include <hcfota.h>
#include <hsvc_fota.h>

#define MOUNT_ROOT_DIR ("/media")
#ifdef BR2_EXTERNAL_HCFOTA_FILENAME
  #define HCFOTA_FILENAME    BR2_EXTERNAL_HCFOTA_FILENAME
#else
  #define HCFOTA_FILENAME    "HCFOTA.bin"
#endif
#define NORFLASH_FILENAME    "spinorflash.bin"

typedef struct {
	int isUpgrade;
	const char *buffer;
	uint32_t bufLength;

	uint32_t userData;
	char url[128];
} HsvcFotaArgs;
static HsvcFotaArgs g_FotaArgs = { 0, };

static int FotaProcCallback(hcfota_report_event_e event, unsigned long param, unsigned long usrdata)
{
	Topic topic = TOPIC_HSVC_FOTA_NOTIFY;
	HsvcFotaNotifyTopic notify;

	notify.usrData = usrdata;
	notify.value = param;
	if (HCFOTA_REPORT_EVENT_DOWNLOAD_PROGRESS == event)
		notify.notifyType = HSVC_FOTA_NOTIFY_DOWNLOAD_PROGRESS;
	else if (HCFOTA_REPORT_EVENT_UPGRADE_PROGRESS == event)
		notify.notifyType = HSVC_FOTA_NOTIFY_UPGRADE_PROGRESS;

	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_FOTA_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	Topic topic = TOPIC_HSVC_FOTA_NOTIFY;
	SAMGR_AddTopic(&topic);

	return TRUE;
}

static int FotaErrConvert(int SysErr)
{
	int err = 0;

	switch (SysErr) {
	case HCFOTA_ERR_HEADER_CRC:
		err = HSVC_FOTA_ERR_HEADER_CRC;
		break;
	case HCFOTA_ERR_PAYLOAD_CRC:
		err = HSVC_FOTA_ERR_PAYLOAD_CRC;
		break;
	case HCFOTA_ERR_DOWNLOAD:
		err = HSVC_FOTA_ERR_DOWNLOAD;
		break;
	case HCFOTA_ERR_LOADFOTA:
		err = HSVC_FOTA_ERR_LOADFOTA;
		break;
	case HCFOTA_ERR_DECOMPRESSS:
		err = HSVC_FOTA_ERR_DECOMPRESSS;
		break;
	case HCFOTA_ERR_UPGRADE:
		err = HSVC_FOTA_ERR_UPGRADE;
		break;
	case HCFOTA_ERR_VERSION:
		err = HSVC_FOTA_ERR_VERSION;
		break;
	}

	return err;
}

/*
int hcfota_url_test(const char *url, hcfota_report_t report_cb, unsigned long usrdata)
{
	(void)url;
	int rc = 0;
	int per = 0;

	while(1) {
		if (report_cb){
			report_cb(HCFOTA_REPORT_EVENT_UPGRADE_PROGRESS, ++per, 0);
			if (100 == per)
				break;

			msleep(200);
		}
	}
	return rc;
}
*/
static void *FotaUpgradeTask(void *param)
{
	int rc;
	HsvcFotaArgs *args = (HsvcFotaArgs*)param;

	if (args->buffer && args->bufLength) {
		rc = hcfota_memory(args->buffer, args->bufLength,
			FotaProcCallback, args->userData);
	} else {
		printf("%s(), Ugrade: %s!!!!\n", __func__, args->url);
		rc = hcfota_url(args->url, FotaProcCallback, args->userData);
		//rc = hcfota_url_test(args->url, FotaProcCallback, args->userData);
	}
	args->isUpgrade = 0;

	return NULL;
}

static int FotaUpgradeStart(void *param)
{
    pthread_t threadId = 0;
    pthread_attr_t attr;
    HsvcFotaArgs *args = (HsvcFotaArgs*)param;
	args->isUpgrade = 1;

    //create the message task
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
    int rc = pthread_create(&threadId, &attr, FotaUpgradeTask, (void*)param);
    pthread_attr_destroy(&attr);

    return rc;
}

static int UpgradeGetFile(const char *dirPath, char *outUpgrade, int length)
{
    const char *upgradeFiles[] = {
        HCFOTA_FILENAME,
        NORFLASH_FILENAME,
    };

    int i;
    int upgradeCnt;
    struct stat st; 

    upgradeCnt = sizeof(upgradeFiles)/sizeof(upgradeFiles[0]);
    for (i = 0; i < upgradeCnt; i++){
        snprintf(outUpgrade, length, "%s/%s", (char *)dirPath, upgradeFiles[i]);
        if (-1 != stat(outUpgrade, &st))
            return 0;
    }

    return -1;
}

static int UpgradeGetDiskCount(void)
{
	DIR *dir = NULL;
	struct dirent *entry = NULL;
	int count = 0;

	dir = opendir(MOUNT_ROOT_DIR);
	if (!dir)
		return 0;

	while (dir) {
		entry = readdir(dir);
		if (!entry)
			break;

		if(!strcmp(entry->d_name, ".") ||
			!strcmp(entry->d_name, "..")) {
			//skip the upper dir
			continue;
		}

		if (strlen(entry->d_name) && entry->d_type == DT_DIR)
			count ++;
    }

	if (dir)
		closedir(dir);
    return count;
}

static int UpgradeSearchFile(const char *dirPath, char *outUpgrade, int length)
{
	if (dirPath) {
		return UpgradeGetFile(dirPath, outUpgrade, length);
	} else {
		DIR *dir = NULL;
		struct dirent *entry = NULL;
		char usbPath[128];
		int ret = -1;

		dir = opendir(MOUNT_ROOT_DIR);
		if (!dir)
			return -1;

		while (dir) {
			entry = readdir(dir);
			if (!entry)
				break;

			if(!strcmp(entry->d_name, ".") ||
				!strcmp(entry->d_name, "..")) {
				//skip the upper dir
				continue;
			}

			if (strlen(entry->d_name) && entry->d_type == DT_DIR) {
				snprintf(usbPath, sizeof(usbPath)-1, "%s/%s", MOUNT_ROOT_DIR, entry->d_name);
				if (!UpgradeGetFile(usbPath, outUpgrade, length)) {
					ret = 0;
					break;
				}
			}
	    }

		if (dir)
			closedir(dir);
	    return ret;
	}
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_FOTA_MSG_OPEN_SESSION: {
		break;
	}

	case HSVC_FOTA_MSG_URL_PATH_NAME_GET: {
		int rc = -1;
		char usbPath[128] = { 0, };

		rc = UpgradeSearchFile(NULL, usbPath, sizeof(usbPath)-1);

		if (0 == rc) {
			int length = sizeof(HsvcFotaUrlArgs) + strlen(usbPath) + 1;
			HsvcFotaUrlArgs *url = (HsvcFotaUrlArgs *)malloc(length);

			url->urlLength = strlen(usbPath) + 1;
			strncpy(url->urlPath, usbPath, strlen(usbPath)+1);

			Response response = { .data = (void *)url, .len = length };
			SAMGR_SendResponse(msg, &response);
		} else {
			Response response = { .data = (void *)NULL, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}

		break;
	}

	case HSVC_FOTA_MSG_URL_CHECK: {
		int rc = -1;
		if (g_FotaArgs.isUpgrade) {
			rc = HSVC_FOTA_ERR_UPGRADING;
		} else {
			memset(&g_FotaArgs, 0, sizeof(g_FotaArgs));
			HsvcFotaUrlArgs *param = (HsvcFotaUrlArgs *)msg->data;

			if (param->urlLength) {
				rc = hcfota_url_checkonly(param->urlPath, param->userData);
				rc = FotaErrConvert(rc);
			} else {
				char usbPath[128];
				rc = UpgradeSearchFile(NULL, usbPath, sizeof(usbPath)-1);
				if (!rc) {
					rc = hcfota_url_checkonly(usbPath, param->userData);
					rc = FotaErrConvert(rc);
				}
			}
			
		}

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_FOTA_MSG_MEM_CHECK: {
		int rc = -1;
		if (g_FotaArgs.isUpgrade) {
			rc = HSVC_FOTA_ERR_UPGRADING;
		} else {
			memset(&g_FotaArgs, 0, sizeof(g_FotaArgs));
			HsvcFotaMemArgs *param = (HsvcFotaMemArgs *)msg->data;
			rc = hcfota_memory_checkonly(param->buffer, param->bufLength,param->userData);
			rc = FotaErrConvert(rc);
		}

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_FOTA_MSG_URL_START: {
		int rc = -1;
		if (g_FotaArgs.isUpgrade) {
			rc = HSVC_FOTA_ERR_UPGRADING;
		} else {
			HsvcFotaUrlArgs *param = (HsvcFotaUrlArgs *)msg->data;
			memset(&g_FotaArgs, 0, sizeof(g_FotaArgs));

			g_FotaArgs.userData = param->userData;
			if (param->urlLength) {
				strncpy(g_FotaArgs.url, param->urlPath, sizeof(g_FotaArgs.url));
			} else {
				char usbPath[128];
				rc = UpgradeSearchFile(NULL, usbPath, sizeof(usbPath)-1);
				if (!rc)
					strncpy(g_FotaArgs.url, usbPath, sizeof(g_FotaArgs.url));
			}

			if (strlen(g_FotaArgs.url)) {
				rc = FotaUpgradeStart((void*)&g_FotaArgs);
				rc = FotaErrConvert(rc);
			}
		}

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	
	case HSVC_FOTA_MSG_MEM_START: {
		int rc = -1;
		if (g_FotaArgs.isUpgrade) {
			rc = HSVC_FOTA_ERR_UPGRADING;
		} else {
			HsvcFotaMemArgs *param = (HsvcFotaMemArgs *)msg->data;

			g_FotaArgs.buffer = param->buffer;
			g_FotaArgs.bufLength = param->bufLength;
			g_FotaArgs.userData = param->userData;

			rc = FotaUpgradeStart((void*)&g_FotaArgs);
			rc = FotaErrConvert(rc);
		}

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_FOTA_MSG_GET_DISK_COUNT: {
		int count = UpgradeGetDiskCount();
		Response response = { .data = (void *)count, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_fotaService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_fotaService);
	hsvc_log(HSVC_LL_INFO, "Register Fota Service");
}

SYSEX_SERVICE_INIT(Init);
