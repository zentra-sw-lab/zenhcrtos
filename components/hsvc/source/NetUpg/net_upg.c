#include <errno.h>
#include <dirent.h>
#include <string.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <semaphore.h>

#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <stdlib.h>
#include <pthread.h>
#include <curl/curl.h>
#include <log_inner.h>
#include <hsvc_net_upg.h>
#include <hsvc_property.h>
#include <cjson/cJSON.h>

#define MAX_PATH_LEN    256
#ifndef  CONFIG_HSVC_HTTP_UPGRADE_URL
	#define  CONFIG_HSVC_HTTP_UPGRADE_URL "http://172.16.12.81"
#endif    

#ifdef __linux__
//#define NETWORK_UPGRADE_URL "http://172.16.12.81/hccast/linux/%s/hos_projector/HCFOTA.jsonp"
#define NETWORK_UPGRADE_URL (CONFIG_HSVC_HTTP_UPGRADE_URL "/hccast/linux/%s/hcapp/HCFOTA.jsonp")
#else
//#define NETWORK_UPGRADE_URL "http://172.16.12.81/hccast/rtos/%s/hcprojector/HCFOTA.jsonp"
#define NETWORK_UPGRADE_URL (CONFIG_HSVC_HTTP_UPGRADE_URL "/hccast/rtos/%s/hcapp/HCFOTA.jsonp")
#endif

#define UPGRADE_DOWN_FILE "/tmp/upgarde.bin"

typedef struct{
	bool isDownload;
	bool isStop;
	pthread_t threadId;
	sem_t sem_exit;

	HsvcNetUpgUrlReqType reqType; //for upgrade
	HsvcNetUpgEventCb	eventCb;
	void *userData;
	bool blockMode;
	HsvcNetUpgSaveType saveType;
	uint32_t dataPos;
	uint8_t *data; //Valid if saveType=HSVC_NETUPG_SAVE_TYPE_MEM
	uint32_t size;
	char url[MAX_PATH_LEN];
	char file[MAX_PATH_LEN]; //Valid if saveType=HSVC_NETUPG_SAVE_TYPE_FILE
	FILE *fp; //Valid if saveType=HSVC_NETUPG_SAVE_TYPE_FILE
} HsvcNetUpgHdl;

static char g_upgFirmwareUrl[MAX_PATH_LEN];
static char g_upgProductId[128];
static uint32_t g_upgVersion;
static HsvcNetUpgHdl *g_upgHdl = NULL;

static uint32_t CurlWriteCb(void *data, uint32_t size, uint32_t nmemb, void *param)
{
	FILE* fp = NULL;
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)param;
	uint32_t realSize = size * nmemb;

	if (handle->isStop)
		return 0;

	fp = handle->fp;
	if (fp) {
		fwrite(data, size, nmemb, fp);
	} else {
		if (handle->data && (handle->dataPos + realSize <= handle->size)) {
			memcpy(handle->data + handle->dataPos, data, realSize);
		} else {
			printf("%s mem overlap\n", __func__);
			return 0; //stop download.
		}
	}

	//return the real size, else if network would not continue download ...
	handle->dataPos += realSize;
	if (handle->eventCb && handle->reqType == HSVC_NETUPG_URL_REQ_TYPE_RAW) {
		static int per_bak = -1;
		int per = (int)(handle->dataPos * 100 / handle->size);
		if (per_bak != per){
			handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_PROGRESS, (uint32_t)per,
				handle->userData);
		}
		per_bak = per;

	}

	return realSize;
}

static int CurlProgressCb(void *param,
                    curl_off_t dlTotal, curl_off_t dlNow,
                    curl_off_t ulTotal, curl_off_t ulNow)
{
	(void)dlTotal;
	(void)dlNow;
	(void)ulTotal;
	(void)ulNow;
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)param;

    //return 1, libcurl stop download
    if (handle->isStop)
        return 1;
    usleep(1000);    //yiet cpu 
    return 0;
}

static void ReleaseDownloadData(HsvcNetUpgHdl *handle)
{
	if (!handle)
		return;

	if (handle->data) {
		free(handle->data);
		handle->data = NULL;
	}

	if(0 == access(handle->file, F_OK)) {
		remove(handle->file);
		memset(handle->file, 0, sizeof(handle->file));
	}
}

static void *DataDownloadTask(void *args)
{
	int reloadCnt = 0;
	int error = 0;
	FILE *fp = NULL;
	CURLcode retCode;
	CURL *curl = NULL;
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)args;

	do {
		if (NULL == curl) {
			curl = curl_easy_init();
			if (NULL == curl) {
				error = 1;
				break;
			}
		}

		if (NULL == fp && strlen(handle->file)) {
			fp = fopen(handle->file, "wb+");
			if (!fp) {
				printf("%s(), line: %d. , open %s fail\n", __func__, __LINE__, handle->file);    
				error = 1;
				break;
			}
			handle->fp = fp;
        }

		hsvc_log(HSVC_LL_NOTICE, "%s(), url:%s\n", __func__, handle->url);

		curl_easy_reset(curl);

		curl_easy_setopt(curl, CURLOPT_URL, handle->url);

		/* send all data to this function  */
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteCb);

		/* we pass our 'down_param' struct to the callback function */
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *)handle);

		curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

		curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, CurlProgressCb);

		curl_easy_setopt(curl, CURLOPT_XFERINFODATA, (void *)handle);

		curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "gzip");

		curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5);  

		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1);  

		//do not vefificate host, else if curl_easy_perform return error: CURLE_PEER_FAILED_VERIFICATION
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0);  

		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0);  

		//enable log
		//curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);

		//for http erro code as tranfer fail
		curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);

		curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);

		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);

		/* send a request */
		retCode = curl_easy_perform(curl);

		if (retCode) {
			const char* pError = curl_easy_strerror(retCode);        
			printf("%s(), pError:%s(%d)!\n", __func__, pError, retCode);

			if (CURLE_OPERATION_TIMEDOUT == retCode) {
				printf("%s(), download timeout!\n", __func__);
				handle->isStop = true;
				error = 1;
				break;
			}
		} else {
			long httpCode = 0;
			curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

			if (200 == httpCode) {
				//network download OK!
				break;
			} else {
				printf("HTTP error：%ld\n", httpCode);
			}
		}

		if (reloadCnt >= 3) {
			error = 1;
			break;
		}

		reloadCnt++;

	} while (1);

	if (handle->fp){
		fflush(handle->fp);
		fsync(fileno(handle->fp));
		fclose(handle->fp);
		handle->fp = NULL;
	}

	if (handle->eventCb) {
		if (error) {
			handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_NETWORK_ERR, 0, handle->userData);

			//release malloc resource
			ReleaseDownloadData(handle);
		} else {
			if (HSVC_NETUPG_URL_REQ_TYPE_RAW == handle->reqType) {
				handle->eventCb(HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH, 
					(uint32_t)g_upgHdl, handle->userData);
					printf("%s(), download OK, file length:%ld!\n", __func__, handle->dataPos);  		
			}
		}
	}

    if (curl)
        curl_easy_cleanup(curl);

    //只在非阻塞模式下才需要信号量同步
    //阻塞模式下，DataDownloadTask是同步执行的，调用者会直接等待完成
    if (!handle->blockMode) {
        sem_post(&handle->sem_exit);
    }
	return NULL;
}

static void *DataDownloadOpen(void *args)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)malloc(sizeof(HsvcNetUpgHdl));
	if (!handle)
		return NULL;
	memset(handle, 0, sizeof(HsvcNetUpgHdl));

	handle->reqType = HSVC_NETUPG_URL_REQ_TYPE_RAW;
	if (sem_init(&handle->sem_exit, 0, 0) == -1){
		perror("sem_init");
		free(handle);
		return NULL;
	}

	return (void*)handle;
}

static int DataDownloadStart(void *args)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)args;
	handle->isStop = false;
	handle->dataPos = 0;

	if (handle->blockMode) {
		DataDownloadTask(handle);
	} else {
		pthread_t id = 0;
		pthread_attr_t attr;

		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, 0x4000);
		pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
		if (pthread_create(&id, &attr, DataDownloadTask, handle)) {
			printf("pthread_create DataDownloadTask fail\n");
			pthread_attr_destroy(&attr);
			return -1;
		}
		handle->threadId = id;
		pthread_attr_destroy(&attr);
	}

	return 0;
}

static int DataDownloadClose(void *downHandle)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)downHandle;
	if (!handle)
		return -1;

	if (handle->data) {
		free(handle->data);
	}

	sem_destroy(&handle->sem_exit);

	free(handle);
	return 0;
}

static int DataDownloadStop(void *downHandle)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)downHandle;
	if (!handle)
		return -1;

	handle->isStop = true;
	
	//只有在非阻塞模式且任务正在运行时才需要等待
	//阻塞模式下，DataDownloadTask是同步执行的，不需要等待
	if (!handle->blockMode && handle->dataPos > 0) {
		//检查线程是否有效（非阻塞模式下应该有线程ID）
		if (handle->threadId != 0) {
			sem_wait(&handle->sem_exit);
		}
	}

	return 0;
}

static int UpgDownloadEventCb(HsvcNetUpgNotifyType event, uint32_t param, void *usrData)
{
 	Topic topic = TOPIC_HSVC_NETUPG_NOTIFY;

 	if (HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH == event) {
 		HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)param;
		int notifyLen = 0;
		int length = 0;

		if (HSVC_NETUPG_SAVE_TYPE_FILE == g_upgHdl->saveType) {
			length = strlen(handle->file);
		}
		notifyLen = sizeof(HsvcNetUpgNotifyTopic) + length + 1;

		HsvcNetUpgNotifyTopic *notify = (HsvcNetUpgNotifyTopic*)malloc(notifyLen);
		memset(notify, 0, sizeof(HsvcNetUpgNotifyTopic));

		notify->notifyType = HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH;
		notify->value = handle->dataPos;
		notify->userData = usrData;

		if (HSVC_NETUPG_SAVE_TYPE_MEM == g_upgHdl->saveType) {
			notify->saveBuff.data = handle->data;
			notify->saveBuff.size = handle->size;
		} else {
			if (length) {
				notify->length = length + 1;
				strcpy(notify->saveFile, handle->file);
			}
		}

		SAMGR_Publish(&topic, (uint8_t *)notify, notifyLen);
		free(notify);

 	} else {
	 	HsvcNetUpgNotifyTopic notify;
	 	memset(&notify, 0, sizeof(notify));

		notify.notifyType = event;
		notify.value = param;
		notify.userData = usrData;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}
}

static void GetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID) {
		if (response->data) {
			strncpy(g_upgProductId, (char*)response->data, sizeof(g_upgProductId));
		}
	} else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER) {
		if (response->data) {
			g_upgVersion = (uint32_t)response->data;
		}
	}
}

static int GetUrlFileLength(char *url)
{
	double file_size = 0;
	CURL *curl = curl_easy_init();
	if (!curl)
    	return -1;

	curl_easy_reset(curl);
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "GET");
	curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

	//do not vefificate host, else if curl_easy_perform return error: CURLE_PEER_FAILED_VERIFICATION
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0);  
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0);  

	CURLcode retCode = curl_easy_perform(curl);    
	if (retCode == CURLE_OK) {
		curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &file_size);
	} else {
		const char* pError = curl_easy_strerror(retCode);        
		printf("%s(), pError:%s(%d)!\n", __func__, pError, retCode);
	}

	curl_easy_cleanup(curl);
	return (file_size >= 0) ? (int)file_size : -1;
}

//
static int UpgCheckHttpConfig(const char *inBuff, char *outBuf, uint32_t outLen)
{
	int errEvent = 0;

	//Get the product_id, version of upgrade config
	cJSON* cjsonObj = NULL;
	cJSON* cjsonForceUpgrade = NULL;
	cJSON* cjsonProduct = NULL;
	cJSON* cjsonVersion = NULL;
	cJSON* cjsonUrl = NULL;
	char* cjsonData = NULL;
	int skipLen = 0;
	int cjsonDataLen = 0;
	int i = 0;

	do {
		cjsonData = strstr(inBuff, "jsonp_callback(");
		if(cjsonData == NULL) {
			printf("%s can not parse cjsonData\n",__func__);
			errEvent = HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR;
			break;
		}

		skipLen = strlen("jsonp_callback(");
		cjsonData += skipLen;

		cjsonDataLen = strlen(cjsonData);
		for(i = cjsonDataLen; i >= 0; i--) {
			if(cjsonData[i] == ')') {
				cjsonData[i] = '\0';
				break;
			}
		}

		//printf("cjsonData:\n%s\n",cjsonData);
		cjsonObj = cJSON_Parse(cjsonData);
		if (!cjsonObj) {
			printf("%s(), line:%d. parse config json error\n", __func__, __LINE__);
			errEvent = HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR;
			break;
		}

		cjsonUrl = cJSON_GetObjectItem(cjsonObj, "url");
		cjsonVersion = cJSON_GetObjectItem(cjsonObj, "version");
		cjsonProduct = cJSON_GetObjectItem(cjsonObj, "product");
		cjsonForceUpgrade = cJSON_GetObjectItem(cjsonObj, "force_upgrade");
		if (!cjsonUrl || !cjsonVersion || !cjsonProduct || !cjsonForceUpgrade)	{
			printf("No upgrade file!\n");
			errEvent = HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR;
			break;
		}
		printf("web file:%s\n", cjsonUrl->valuestring);

		long long versionVal = atoll(cjsonVersion->valuestring);
		uint32_t webVersion = (uint32_t)versionVal;
		int forceUpgrade = (cjsonForceUpgrade->type == cJSON_True) ? 1 : 0;

		printf("web version: %u, local version:%u, web_product:%s, local_product:%s, forceUpgrade:%d\n", \
			(unsigned int)webVersion, (unsigned int)g_upgVersion, cjsonProduct->valuestring, g_upgProductId, forceUpgrade);

		if(forceUpgrade) {
			if(strcmp(cjsonProduct->valuestring, g_upgProductId) == 0)	{   
				if (webVersion <= g_upgVersion){
					printf("only old version, do not upgrade!\n");
					errEvent = HSVC_NETUPG_NOTIFY_UPG_VERSION_IS_OLD;
					break;
				}
			} else {
				printf("product name not match!\n");
				errEvent = HSVC_NETUPG_NOTIFY_UPG_PRODUCT_ID_MISMATCH;
				break;
			}
		} else {
			printf("not support force upgrade!\n");
			errEvent = HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR;
			break;
		}

		snprintf(outBuf, outLen, "%s", cjsonUrl->valuestring);
	} while (0);

	if (cjsonObj)
		cJSON_Delete(cjsonObj);

	return errEvent;
}

//Get firmware URL from http config
static int UpgGetFirmwareUrl(void *args, char *url, uint32_t size)
{
	int rc = 0;
	//HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)args;
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)malloc(sizeof(HsvcNetUpgHdl));
	memset(handle, 0, sizeof(HsvcNetUpgHdl));

	handle->eventCb = UpgDownloadEventCb;
	handle->saveType = HSVC_NETUPG_SAVE_TYPE_MEM;
	handle->reqType = HSVC_NETUPG_URL_REQ_TYPE_CONFIG;
	handle->blockMode = true;

	//注意：blockMode=true时，DataDownloadTask是同步执行的，不需要信号量同步

	char *tmpData = (char*)malloc(1024);
	handle->data = tmpData;
	handle->size = 1024;

	do {
		Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		if (INVALID_INDEX != id.serviceId) {
			Request request = { .msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID };
			SAMGR_SendRequestSync((const Identity *)&id, &request, GetPropertyCallback);

			request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER;
			SAMGR_SendRequestSync((const Identity *)&id, &request, GetPropertyCallback);
		}
		if (0 == strlen(handle->url)) //use default config URL
			snprintf(handle->url, MAX_PATH_LEN-1, NETWORK_UPGRADE_URL, g_upgProductId);

		if (DataDownloadStart(handle)) {
			handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR, 0, handle->userData);
			rc = -1;
			break;
		}

		int errEvent = UpgCheckHttpConfig(tmpData, url, size);
		if (errEvent) {
			handle->eventCb((HsvcNetUpgNotifyType)errEvent, 0, handle->userData);
			rc = -1;
			break;
		}

	} while (0);

	if (handle->data)
		free(handle->data);

	if (handle)
		free(handle);

	return rc;
}

static bool g_mmz_mem = false;
extern void *mmz_malloc(int id, size_t size);
extern void mmz_free(int id, void *ptr);
static void *UpgAlloc(uint32_t size)
{
	void *ptr = NULL;
	ptr = (void*)malloc(size);
#ifdef __HCRTOS__
	if (!ptr) {
		ptr = (void*)mmz_malloc(0, size);
		g_mmz_mem = true;
	} else
#endif
	{
		g_mmz_mem = false;
	}
	return ptr;
}

static void UgpFree(void* ptr)
{
	if (g_mmz_mem) {
#ifdef __HCRTOS__
		mmz_free(0, ptr);
#endif
	} else {
		free(ptr);
	}
}

static void *UpgDownloadTask(void *args)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)args;

	do {
		//check url
		if (HSVC_NETUPG_URL_REQ_TYPE_URL_CHECK == handle->reqType) {
			if (UpgGetFirmwareUrl(args, g_upgFirmwareUrl, sizeof(g_upgFirmwareUrl))) {
				handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_FAIL, 0, handle->userData);
			} else {
				strncpy(handle->url, g_upgFirmwareUrl, MAX_PATH_LEN-1);
				if (GetUrlFileLength(handle->url) <= 0) {
					printf("%s error:%s\n", __func__, handle->url);
					handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_FAIL, 0, handle->userData);
				} else {
					handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_OK, 0, handle->userData);
				}
			}
			break;
		}

		//step1: download upgrade http config
		if (HSVC_NETUPG_URL_REQ_TYPE_CONFIG == handle->reqType) {
			if (UpgGetFirmwareUrl(args, g_upgFirmwareUrl, sizeof(g_upgFirmwareUrl)))
				break;

			strncpy(handle->url, g_upgFirmwareUrl, MAX_PATH_LEN-1);
		}

		int fileLen = GetUrlFileLength(handle->url);
		if (fileLen <= 0) {
			handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_SERVER_FAIL, 0, handle->userData);
			break;
		}

		//step2: reconfig some args for OTA firmware downloading
		handle->reqType = HSVC_NETUPG_URL_REQ_TYPE_RAW;
		handle->dataPos = 0;
		handle->data = 0;
		handle->size = fileLen;

		if (HSVC_NETUPG_SAVE_TYPE_MEM == handle->saveType) {
			char *firmBuff = (char *)UpgAlloc(fileLen);
			if (NULL == firmBuff) {
				printf("upgade mallc fail:%d\n", fileLen);
				handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_NETWORK_ERR, 0, handle->userData);
				break;
			}
			handle->data = firmBuff;
		} else {
			if (0 == strlen(handle->file))
		 		strncpy(handle->file, UPGRADE_DOWN_FILE, MAX_PATH_LEN-1);
		}

		//step3: download OTA firmware.
		if (DataDownloadStart(handle)) {
			handle->eventCb(HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR, 0, handle->userData);
		}
	} while (0);
	
	handle->isDownload = false;
	return NULL;
}

static int UpgDownloadStart(void *args)
{
    pthread_t id = 0;
    pthread_attr_t attr;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
    if(pthread_create(&id, &attr, UpgDownloadTask, args)) {
    	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)args;
    	handle->isDownload = false;
        pthread_attr_destroy(&attr);
        return -1;
    }
    pthread_attr_destroy(&attr);

    return 0;
}

static void *UpgOpen(HsvcNetUpgArgs *args)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)malloc(sizeof(HsvcNetUpgHdl));
	memset(handle, 0, sizeof(HsvcNetUpgHdl));

	handle->eventCb = UpgDownloadEventCb;
	handle->userData = args->userData;
	handle->saveType = args->saveType;
	handle->reqType = args->reqType;
	if (args->fileLen > 0) {
		strncpy(handle->file, args->filePath, MAX_PATH_LEN);

		if (args->fileLen >= MAX_PATH_LEN) {
			printf("%s(), file name length %d overflow!\n", __func__, args->fileLen);
			free(handle);
			return NULL;
		}
	}
	handle->blockMode = true;

	if (sem_init(&handle->sem_exit, 0, 0) == -1){
		perror("sem_init");
		free(handle);
		return NULL;
	}

	return (void*)handle;
}

static int UpgStart(void *downHandle)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)downHandle;

	if (handle->isDownload)
		return 0;
	handle->isDownload = true;

	return UpgDownloadStart(handle);
}

static int UpgClose(void *downHandle)
{
	HsvcNetUpgHdl *handle = (HsvcNetUpgHdl*)downHandle;

	ReleaseDownloadData(handle);

	return DataDownloadClose(downHandle);
}

static int UpgStop(void *downHandle)
{
	return DataDownloadStop(downHandle);
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_NETUPG_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	Topic topic = TOPIC_HSVC_NETUPG_NOTIFY;
	SAMGR_AddTopic(&topic);

	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	//int32_t sessionId = (int32_t)msg->msgValue;

	switch (msg->msgId) {
	case HSVC_NETUPG_MSG_UPGRADE_START: {
		int	ret = -1;
		g_upgHdl = (HsvcNetUpgHdl*)UpgOpen((HsvcNetUpgArgs*)msg->data);
		if (g_upgHdl)
			ret = UpgStart(g_upgHdl);

		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_NETUPG_MSG_UPGRADE_STOP: {
		int ret = -1;
		if (g_upgHdl) {
			UpgStop(g_upgHdl);
			ret = UpgClose(g_upgHdl);
			g_upgHdl = NULL;
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_NETUPG_MSG_GET_UPGRADE_URL: {
		int ret = -1;
		char *url = malloc(MAX_PATH_LEN);
		Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		if (INVALID_INDEX != id.serviceId) {
			Request request = { .msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID };
			SAMGR_SendRequestSync((const Identity *)&id, &request, GetPropertyCallback);
		}
		snprintf(url, MAX_PATH_LEN-1, NETWORK_UPGRADE_URL, g_upgProductId);
		Response response = { .data = (void *)url, .len = MAX_PATH_LEN };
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
	(void)service;
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 30, SHARED_TASK };
	return config;
}

static Service g_netUpgService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_netUpgService);
	hsvc_log(HSVC_LL_INFO, "Register network download(Upgrade) Service");
}

SYSEX_SERVICE_INIT(Init);
