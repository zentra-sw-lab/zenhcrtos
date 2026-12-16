#include <errno.h>
#include <dirent.h>
#include <string.h>
#include <stdbool.h>
#include <sys/stat.h>
#ifdef __linux__
#include <ctype.h>
#include <sys/msg.h>
#else
#include <linux/ctype.h>
#endif
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <pthread.h>
#include <curl/curl.h>
#include <log_inner.h>
#include "hsvc_av.h"
#include <hsvc_cast.h>
#include "hsvc_net_mgr.h"
#include <hsvc_com_inner.h>
#include "hsvc_iptv_mgr.h"
#include <hsvc_property.h>
#include <hudi/hudi_display.h>
#include <hccast2/hccast_list.h>
#include <hccast2/hccast_iptv.h>



#define HSVC_IPTVMGR_USERCATE_HISTORY   "History"
#define HSVC_IPTVMGR_USERCATE_NUM       (1)
#define HSVC_IPTVMGR_HISTORY_VIDEO_NUM  (20)

#define HSVC_IPTVMGR_THUNB_DATASIZE     (24 * 1024)

#define HSVC_IPTVMGR_API_RETRY_COUNT    (3)

#define PROP_IPTV_REGION                "iptv.region"
#define PROP_IPTV_QUALITY_TYPE          "iptv.quality_type"
#define PROP_IPTV_HISTORY_VIDEO         "iptv.histroy_video"

#define HSVC_IPTVMGR_PREFETCH_AHEAD_PAGES (2U)

#define HSVC_IPTVMGR_CATALOG_INIT_CAP     (4)

typedef enum {
	USERCATE_ID_INVALID = 0,
	USERCATE_ID_HISTORY,
	USERCATE_ID_TRENDING,
	USERCATE_ID_SEARCH,
} IptvMgrUserCateId;

typedef enum {
	IPTVMGR_MSG_GET_CATE_ITEMS = 1,
	IPTVMGR_MSG_GET_SEARCH_AV_ITEMS,
	IPTVMGR_MSG_GET_CATE_AV_ITEMS,
	IPTVMGR_MSG_GET_PAGE_AV_ITEMS,
	IPTVMGR_MSG_PREFETCH_PAGE_AV_ITEMS,
	IPTVMGR_MSG_GET_THUMB_ITEMS,
	IPTVMGR_MSG_GET_AV_LINK,
	IPTVMGR_MSG_SET_PROPERTY,

	IPTVMGR_MSG_UNDEFINED,
} IptvMgrMsgType;

typedef enum {
	// 0: category, 1: video, 2: trend
	IPTVMGR_REQ_AV_CATE = 0,
	IPTVMGR_REQ_AV_VIDEO,
	IPTVMGR_REQ_AV_TREND,
} IptvMgrReqAVType;

typedef struct {
	long int type;
	void *data;
	int32_t sessionId;
} IptvMgrMsg;

typedef void (*dowloadCallback)(void *userData, void *downloadInfo, CURLcode retCode);

static int SendMsgNoWait(IptvMgrMsg *msg);

typedef struct {
	struct hlist_head list;
	char url[1024];
	char fileName[128];
	uint32_t dataPos;
	char data[HSVC_IPTVMGR_THUNB_DATASIZE];

	FILE *fp;
	unsigned int index;
	HsvcIptvMgrThumbType thumbType;
	void *userData;
	int32_t sessionId;
	dowloadCallback cb;
	pthread_t threadId;
	uint8_t downloadStop;
} HsvcIptvMgrDownloadInfo;

typedef struct {
	/* category id currently opened */
	char cateId[64];
	/* current data source type */
	IptvMgrUserCateId userCateId;
	/* last search key (valid when userCateId == USERCATE_ID_SEARCH) */
	char searchKey[256];
	/* current page start index in avItem->list (0-based) */
	unsigned int curStartIndex;
	/* current loaded item count in avItem->list */
	unsigned int loadedCount;
	/* fetch batch size (controls iptvConfig.page_max) */
	unsigned int fetchBatchSize;
	/* UI page size (items per notify/page) */
	unsigned int pageSize;
} HsvcIptvMgrCateInfo;

typedef struct {
	char id[32];
} HsvcIptvMgrHistroyVideoInfo;

typedef struct {
	unsigned int newIndex;
	unsigned int totalIndex;
	HsvcIptvMgrHistroyVideoInfo videoInfo[HSVC_IPTVMGR_HISTORY_VIDEO_NUM];
} HsvcIptvMgrHistroyInfo;

typedef struct {
	char region[8];
	HsvcIptvMgrQualityType qualityType;
	HsvcIptvMgrHistroyInfo histroyInfo;
} HsvcIptvMgrProperty;

typedef struct {
	struct hlist_head list;
	void *inst;
	int32_t sessionId;
	HsvcIptvMgrCateInfo cateInfo;
	hccast_iptv_channel_st *channelItem;
	hccast_iptv_info_list_st *avItem;
	hccast_iptv_app_config_st iptvConfig;
} IptvMgrSession;

typedef struct {
	int updated;
	int32_t updateSessionId;
	Identity netMgrId;
	HsvcMultiDisSetting disSetting;
	Identity avId;
	int32_t avSessionId;
} IptvInstance;

typedef struct {
	HsvcIptvMgrNotifyTopic *notify;
	int infoSize;
} IptvThumbTranscodeCtx;

static int g_msgId;
static pthread_t g_msgThread;
IptvInstance g_IptvInst = {0};
static bool g_msgThreadRunning;
static bool g_iptvIsDemo = false;
static HLIST_HEAD(g_iptvMgrList);
static HsvcIptvMgrProperty property;
static HLIST_HEAD(g_iptvMgrThumbList);
typedef struct {
	char name[HSVC_IPTVMGR_NAME_MAX_LEN];
	HsvcIptvMgrChannel *channels;
	uint32_t channelCnt;
	/* Internal use only */
	uint32_t channelCap;
} CatalogCategory;

typedef struct {
	char reg[HSVC_IPTVMGR_REG_MAX_LEN];
	CatalogCategory *cates;
	uint32_t cateCnt;
	/* Internal use only */
	uint32_t cateCap;
} CatalogRegion;

typedef struct {
	CatalogRegion *regions;
	uint32_t regionCnt;
	/* Internal use only */
	uint32_t regionCap;
	uint32_t curRegionIdx;
	uint32_t curCateIdx;
	uint32_t curChannelIdx;
} ChannelCatalog;

static ChannelCatalog g_iptvChannelCatalog = {0};
static pthread_mutex_t g_iptvMgrMtx = PTHREAD_MUTEX_INITIALIZER;
static char g_historyCateId[33 * HSVC_IPTVMGR_HISTORY_VIDEO_NUM + 1];

static int IptvMgrGetAbort(int32_t sessionId);
static int IptvMgrGetThumbAbort(int32_t sessionId);
static IptvMgrSession *GetIptvMgrSession(int32_t sessionId);
static int IptvMgrEventProcess(int event, void *param);

static void IptvMgrCatalogReset(ChannelCatalog *data) {
	if (!data) return;
	for (uint32_t r = 0; r < data->regionCnt; r++) {
		CatalogRegion *region = &data->regions[r];
		for (uint32_t c = 0; c < region->cateCnt; c++) {
			CatalogCategory *cate = &region->cates[c];
			if (cate->channels) free(cate->channels);
		}
		if (region->cates) free(region->cates);
	}
	if (data->regions) free(data->regions);
	memset(data, 0, sizeof(ChannelCatalog));
}

static CatalogRegion *IptvMgrCatalogFindRegion(ChannelCatalog *data, const char *reg) {
	if (!data || !reg) return NULL;
	for (uint32_t i = 0; i < data->regionCnt; i++) {
		if (strcmp(data->regions[i].reg, reg) == 0) return &data->regions[i];
	}
	return NULL;
}

static CatalogCategory *IptvMgrCatalogFindCategory(CatalogRegion *region, const char *cateName) {
	if (!region || !cateName) return NULL;
	for (uint32_t i = 0; i < region->cateCnt; i++) {
		if (strcmp(region->cates[i].name, cateName) == 0) return &region->cates[i];
	}
	return NULL;
}

static HsvcIptvMgrChannel *IptvMgrCatalogFindChannel(CatalogCategory *cate, const char *chId) {
	if (!cate || !chId) return NULL;
	for (uint32_t i = 0; i < cate->channelCnt; i++) {
		if (strcmp(cate->channels[i].id, chId) == 0) return &cate->channels[i];
	}
	return NULL;
}

static CatalogRegion *IptvMgrCatalogAddRegion(ChannelCatalog *data, const char *reg) {
	if (data->regionCnt >= data->regionCap) {
		uint32_t newCap = data->regionCap ? data->regionCap * 2 : HSVC_IPTVMGR_CATALOG_INIT_CAP;
		CatalogRegion *newRegions = (CatalogRegion *)realloc(data->regions, newCap * sizeof(CatalogRegion));
		if (!newRegions) return NULL;
		data->regions = newRegions;
		data->regionCap = newCap;
	}
	CatalogRegion *region = &data->regions[data->regionCnt];
	memset(region, 0, sizeof(CatalogRegion));
	strncpy(region->reg, reg, HSVC_IPTVMGR_REG_MAX_LEN - 1);
	data->regionCnt++;
	return region;
}

static CatalogCategory *IptvMgrCatalogAddCategory(CatalogRegion *region, const char *cateName) {
	if (region->cateCnt >= region->cateCap) {
		uint32_t newCap = region->cateCap ? region->cateCap * 2 : HSVC_IPTVMGR_CATALOG_INIT_CAP;
		CatalogCategory *newCates = (CatalogCategory *)realloc(region->cates, newCap * sizeof(CatalogCategory));
		if (!newCates) return NULL;
		region->cates = newCates;
		region->cateCap = newCap;
	}
	CatalogCategory *cate = &region->cates[region->cateCnt];
	memset(cate, 0, sizeof(CatalogCategory));
	strncpy(cate->name, cateName, HSVC_IPTVMGR_NAME_MAX_LEN - 1);
	region->cateCnt++;
	return cate;
}

static HsvcIptvMgrChannel *IptvMgrCatalogAddChannelInternal(CatalogCategory *cate, const char *chId, const char *chName) {
	if (cate->channelCnt >= cate->channelCap) {
		uint32_t newCap = cate->channelCap ? cate->channelCap * 2 : HSVC_IPTVMGR_CATALOG_INIT_CAP;
		HsvcIptvMgrChannel *newChs = (HsvcIptvMgrChannel *)realloc(cate->channels, newCap * sizeof(HsvcIptvMgrChannel));
		if (!newChs) return NULL;
		cate->channels = newChs;
		cate->channelCap = newCap;
	}
	HsvcIptvMgrChannel *ch = &cate->channels[cate->channelCnt];
	memset(ch, 0, sizeof(HsvcIptvMgrChannel));
	strncpy(ch->id, chId, HSVC_IPTVMGR_NAME_MAX_LEN - 1);
	strncpy(ch->name, chName, HSVC_IPTVMGR_NAME_MAX_LEN - 1);
	cate->channelCnt++;
	return ch;
}

static int IptvMgrCatalogAddChannel(ChannelCatalog *data, const char *reg, const char *cateName, const char *chId, const char *chName) {
	if (!data || !reg || !cateName || !chId || !chName) return -1;
	CatalogRegion *region = IptvMgrCatalogFindRegion(data, reg);
	if (!region) {
		region = IptvMgrCatalogAddRegion(data, reg);
		if (!region) return -1;
	}
	CatalogCategory *cate = IptvMgrCatalogFindCategory(region, cateName);
	if (!cate) {
		cate = IptvMgrCatalogAddCategory(region, cateName);
		if (!cate) return -1;
	}
	HsvcIptvMgrChannel *ch = IptvMgrCatalogFindChannel(cate, chId);
	if (!ch) {
		ch = IptvMgrCatalogAddChannelInternal(cate, chId, chName);
	}
	return ch ? 0 : -1;
}

static HsvcIptvMgrChannel *IptvMgrCatalogGetCurChannel(ChannelCatalog *data)
{
	if (!data || data->curRegionIdx >= data->regionCnt) return NULL;
	CatalogRegion *region = &data->regions[data->curRegionIdx];
	if (!region || data->curCateIdx >= region->cateCnt) return NULL;
	CatalogCategory *cate = &region->cates[data->curCateIdx];
	if (!cate || data->curChannelIdx >= cate->channelCnt) return NULL;
	return &cate->channels[data->curChannelIdx];
}

static int MapQualityType(int mode)
{
	const int qualityTypeMap[] = {
		[HSVC_IPTVMGR_QUALITY_480P] = HCCAST_IPTV_VIDEO_480P,
		[HSVC_IPTVMGR_QUALITY_720P] = HCCAST_IPTV_VIDEO_720P,
		[HSVC_IPTVMGR_QUALITY_1080P] = HCCAST_IPTV_VIDEO_1080P,
	};
	return mode <= HSVC_IPTVMGR_QUALITY_1080P ? qualityTypeMap[mode] : HCCAST_IPTV_VIDEO_480P;
}

static int MapPageDirection(int mode)
{
	const int pageDirectionMap[] = {
		[HSVC_IPTVMGR_PAGE_CURR] = HCCAST_IPTV_PAGE_CURR,
		[HSVC_IPTVMGR_PAGE_PREV] = HCCAST_IPTV_PAGE_PREV,
		[HSVC_IPTVMGR_PAGE_NEXT] = HCCAST_IPTV_PAGE_NEXT,
	};
	return mode <= HSVC_IPTVMGR_PAGE_NEXT ? pageDirectionMap[mode] : HCCAST_IPTV_PAGE_CURR;
}

static char *MapThumbType(int mode)
{
	if (mode == HSVC_IPTVMGR_THUMB_DEFAULT)
		return "";
	else if (mode == HSVC_IPTVMGR_THUMB_MEDIUM)
		return "medium";
	else if (mode == HSVC_IPTVMGR_THUMB_HIGH)
		return "high";
	else if (mode == HSVC_IPTVMGR_THUMB_STANDARD)
		return "standard";
	else if (mode == HSVC_IPTVMGR_THUMB_MAXRES)
		return "maxres";
	return "";
}

static void MapThumbTypeToSize(HsvcIptvMgrThumbType type, int *w, int *h)
{
	switch (type) {
	case HSVC_IPTVMGR_THUMB_MEDIUM:
		*w = 320; *h = 180;
		break;
	case HSVC_IPTVMGR_THUMB_HIGH:
		*w = 480; *h = 360;
		break;
	case HSVC_IPTVMGR_THUMB_STANDARD:
		*w = 640; *h = 480;
		break;
	case HSVC_IPTVMGR_THUMB_MAXRES:
		*w = 1280; *h = 720;
		break;
	case HSVC_IPTVMGR_THUMB_DEFAULT:
	default:
		*w = 168; *h = 94;
		break;
	}
}

static void IptvMgrSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_IptvInst.disSetting.disType;
		aspect.layer = g_IptvInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static int IptvMgrSetConfig(int32_t sessionId)
{
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return -EINVAL;
	iptvMgrSession->iptvConfig.quality_option = MapQualityType(property.qualityType);
	snprintf(iptvMgrSession->iptvConfig.region, sizeof(iptvMgrSession->iptvConfig.region), "%s", property.region);
	hccast_iptv_config_set(iptvMgrSession->inst, &iptvMgrSession->iptvConfig);
	return 0;
}

static int IptvMgrAVIndexValid(int32_t sessionId, unsigned int index)
{
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return -1;
	if (iptvMgrSession->avItem == NULL)
		return -1;
	if (index < (unsigned int)iptvMgrSession->avItem->list.len)
		return 0;
	return 1;
}

static char *IptvMgrGetHistroyVideoId(int32_t sessionId)
{
	int i = property.histroyInfo.newIndex - 1;
	int totalNum = property.histroyInfo.totalIndex;
	memset(g_historyCateId, 0, sizeof(g_historyCateId));

	if (totalNum == 0)
		return NULL;
	if (i < 0)
		i = HSVC_IPTVMGR_HISTORY_VIDEO_NUM - 1;

	while (totalNum) {
		strncat(g_historyCateId, property.histroyInfo.videoInfo[i].id, sizeof(property.histroyInfo.videoInfo[i].id));
		strncat(g_historyCateId, ",", 1);
		i--;
		if (i < 0)
			i = HSVC_IPTVMGR_HISTORY_VIDEO_NUM - 1;
		totalNum--;
	}
	return g_historyCateId;
}

static void IptvMgrSavePropertyHistroyVideo(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	int len = sizeof(HsvcPropertyPutReq) + sizeof(HsvcIptvMgrHistroyInfo);
	HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)malloc(len);
	strncpy(req->name, PROP_IPTV_HISTORY_VIDEO, HSVC_PROPERTY_MAX_NAME_LEN);
	req->nameLen = strlen(PROP_IPTV_HISTORY_VIDEO) + 1;
	memcpy(req->value, &property.histroyInfo, sizeof(HsvcIptvMgrHistroyInfo));
	req->valueLen = sizeof(HsvcIptvMgrHistroyInfo);

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_PUT;
	request.data = (void *)req;
	request.len = len;
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
}

static void IptvMgrSavePropertyRegion(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	int len = sizeof(HsvcPropertyPutReq) + sizeof(property.region);
	HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)malloc(len);
	memset(req, 0, len);
	strncpy(req->name, PROP_IPTV_REGION, HSVC_PROPERTY_MAX_NAME_LEN);
	req->nameLen = strlen(PROP_IPTV_REGION) + 1;
	strncpy(req->value, property.region, sizeof(property.region));
	req->valueLen = sizeof(property.region);

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_PUT;
	request.data = (void *)req;
	request.len = len;
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
}

static void IptvMgrSavePropertyQualityType(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	int len = sizeof(HsvcPropertyPutReq) + sizeof(property.qualityType);
	HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)malloc(len);
	strncpy(req->name, PROP_IPTV_QUALITY_TYPE, HSVC_PROPERTY_MAX_NAME_LEN);
	req->nameLen = strlen(PROP_IPTV_QUALITY_TYPE) + 1;
	memcpy(req->value, &property.qualityType, sizeof(property.qualityType));
	req->valueLen = sizeof(property.qualityType);

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_PUT;
	request.data = (void *)req;
	request.len = len;
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
}

static int IptvMgrPropertyFactoryReset(void)
{
	memset(&property, 0, sizeof(HsvcIptvMgrProperty));
	property.qualityType = HSVC_IPTVMGR_QUALITY_1080P;
	strncpy(property.region, "US", sizeof(property.region));
	IptvMgrSavePropertyRegion();
	IptvMgrSavePropertyQualityType();
	IptvMgrSavePropertyHistroyVideo();
	return 0;
}

static void IptvMgrSaveHistroyVideoId(int32_t sessionId, char *videoId)
{
	bool cmpFlag = false;
	int i , j, index, totalNum;
	index = property.histroyInfo.newIndex;
	j = index - 1;
	totalNum = property.histroyInfo.totalIndex;
	property.histroyInfo.newIndex = (property.histroyInfo.newIndex + 1) % HSVC_IPTVMGR_HISTORY_VIDEO_NUM;

	// Filter for the same video ID
	while (totalNum) {
		if (cmpFlag || strcmp(property.histroyInfo.videoInfo[j].id, videoId) == 0) {
			i = j - 1;
			if (i < 0)
				i = HSVC_IPTVMGR_HISTORY_VIDEO_NUM - 1;
			strcpy(property.histroyInfo.videoInfo[j].id, property.histroyInfo.videoInfo[i].id);
			cmpFlag = true;
		}
		j--;
		if (j < 0)
			j = HSVC_IPTVMGR_HISTORY_VIDEO_NUM - 1;
		totalNum--;
	}

	if (property.histroyInfo.totalIndex < HSVC_IPTVMGR_HISTORY_VIDEO_NUM && !cmpFlag)
		property.histroyInfo.totalIndex++;

	snprintf(property.histroyInfo.videoInfo[index].id, sizeof(property.histroyInfo.videoInfo[index].id), "%s", videoId);

	IptvMgrSavePropertyHistroyVideo();
}

static HsvcIptvMgrNotifyType IptvMgrGetCateItems(int32_t sessionId, HsvcIptvMgrNotifyTopic **notify, uint32_t *pOutLen)
{
	int infoSize = 0;
	unsigned int i = 0;
	list_iterator_t *it = NULL;
	list_node_t *listNode = NULL;
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_FAIL;
	hccast_iptv_channel_st *channelItem = iptvMgrSession->channelItem;

	if (hccast_iptv_channel_get(iptvMgrSession->inst, &channelItem) == HCCAST_IPTV_RET_NO_ERROR) {
		/* Build live data structure */
		IptvMgrCatalogReset(&g_iptvChannelCatalog);
		list_node_t *node;
		list_iterator_t *it_build = list_iterator_new(&channelItem->list, LIST_HEAD);
		while ((node = list_iterator_next(it_build)))
		{
			hccast_iptv_channel_node_st *ch_node = (hccast_iptv_channel_node_st *)node->val;
			IptvMgrCatalogAddChannel(&g_iptvChannelCatalog, ch_node->region, ch_node->cate_name,
									 ch_node->channel_id, ch_node->channel_name);
		}
		list_iterator_destroy(it_build);

		/* Calculate total size for flat allocation */
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);

		/* 1. Regions array */
		infoSize += g_iptvChannelCatalog.regionCnt * sizeof(HsvcIptvMgrRegion);

		/* 2. Categories arrays (one array per region) */
		for (uint32_t r = 0; r < g_iptvChannelCatalog.regionCnt; r++) {
			CatalogRegion *reg = &g_iptvChannelCatalog.regions[r];
			infoSize += reg->cateCnt * sizeof(HsvcIptvMgrCategory);

			/* 3. Channels arrays (one array per category) */
			for (uint32_t c = 0; c < reg->cateCnt; c++) {
				CatalogCategory *cat = &reg->cates[c];
				infoSize += cat->channelCnt * sizeof(HsvcIptvMgrChannel);
			}
		}

		*notify = malloc(infoSize);
		if (*notify == NULL)
			return HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_FAIL;
		memset((*notify), 0, infoSize);
		if (pOutLen) *pOutLen = infoSize;

		/* Serialization: Pointers will be set to offsets within the same allocated block */
		uint8_t *ptr = (uint8_t *)(*notify);
		HsvcIptvMgrGetCateItemsResp *resp = &(*notify)->cateItems;

		/* Skip the Notify Header (already at *notify) */
		ptr += sizeof(HsvcIptvMgrNotifyTopic);

		/* Set Regions */
		resp->regionCnt = g_iptvChannelCatalog.regionCnt;
		if (resp->regionCnt > 0) {
			resp->regions = (HsvcIptvMgrRegion *)ptr;
			ptr += resp->regionCnt * sizeof(HsvcIptvMgrRegion);

			/* Fill Regions and set their Category pointers */
			for (uint32_t r = 0; r < resp->regionCnt; r++) {
				CatalogRegion *srcReg = &g_iptvChannelCatalog.regions[r];
				HsvcIptvMgrRegion *dstReg = &resp->regions[r];

				strncpy(dstReg->reg, srcReg->reg, HSVC_IPTVMGR_REG_MAX_LEN - 1);
				dstReg->cateCnt = srcReg->cateCnt;

				if (dstReg->cateCnt > 0) {
					dstReg->cates = (HsvcIptvMgrCategory *)ptr;
					ptr += dstReg->cateCnt * sizeof(HsvcIptvMgrCategory);

					/* Fill Categories and set their Channel pointers */
					for (uint32_t c = 0; c < dstReg->cateCnt; c++) {
						CatalogCategory *srcCat = &srcReg->cates[c];
						HsvcIptvMgrCategory *dstCat = &dstReg->cates[c];

						strncpy(dstCat->name, srcCat->name, HSVC_IPTVMGR_NAME_MAX_LEN - 1);
						dstCat->channelCnt = srcCat->channelCnt;

						if (dstCat->channelCnt > 0) {
							dstCat->channels = (HsvcIptvMgrChannel *)ptr;
							ptr += dstCat->channelCnt * sizeof(HsvcIptvMgrChannel);

							/* Fill Channels */
							for (uint32_t ch = 0; ch < dstCat->channelCnt; ch++) {
								HsvcIptvMgrChannel *srcCh = &srcCat->channels[ch];
								HsvcIptvMgrChannel *dstCh = &dstCat->channels[ch];
								strncpy(dstCh->id, srcCh->id, HSVC_IPTVMGR_NAME_MAX_LEN - 1);
								strncpy(dstCh->name, srcCh->name, HSVC_IPTVMGR_NAME_MAX_LEN - 1);
							}
						} else {
							dstCat->channels = NULL;
						}
					}
				} else {
					dstReg->cates = NULL;
				}
			}
		} else {
			resp->regions = NULL;
		}

		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_channel_get success. region num : %d, total size: %d\r\n", g_iptvChannelCatalog.regionCnt, infoSize);
		return HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_SUCCESS;
	} else {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		(*notify) = malloc(infoSize);
		if (*notify) {
			memset((*notify), 0, infoSize);
			if (pOutLen) *pOutLen = infoSize;
		}
		hsvc_log(HSVC_LL_ERROR, "hccast_iptv_channel_get failed\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_FAIL;
	}
}

static int IptvMgrFetchNextBatch(int32_t sessionId, hccast_iptv_info_list_st **avItemOut)
{
	int apiRet = -1;
	unsigned int i = 0;
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL || avItemOut == NULL)
		return -1;

	HsvcIptvMgrCateInfo *cateInfo = &iptvMgrSession->cateInfo;

	*avItemOut = NULL;

	if (cateInfo->userCateId == USERCATE_ID_SEARCH) {
		if (cateInfo->searchKey[0] == '\0')
			return -1;

		hccast_iptv_search_req_st searchReq = { 0 };
		searchReq.key_word = cateInfo->searchKey;
		searchReq.option = HCCAST_IPTV_SEARCH_CONTINUE | HCCAST_IPTV_SEARCH_TYPE_VIDEO |
			HCCAST_IPTV_SEARCH_ORDER_RELEVANCE;

		for (i = 1; i < (HSVC_IPTVMGR_API_RETRY_COUNT + 1) && g_msgThreadRunning; i++) {
			apiRet = hccast_iptv_search_fetch_v2(iptvMgrSession->inst, &searchReq, avItemOut);
			if (!apiRet || apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
				break;
			hsvc_log(HSVC_LL_NOTICE, "search fetch count : %d\r\n", i);
			usleep(i * 500 * 1000);
		}
	} else {
		hccast_iptv_channel_req_st fetchReq = { 0 };
		fetchReq.type = 1;
		snprintf(fetchReq.channel_id, sizeof(fetchReq.channel_id), "%s", cateInfo->cateId);

		for (i = 1; i < (HSVC_IPTVMGR_API_RETRY_COUNT + 1) && g_msgThreadRunning; i++) {
			apiRet = hccast_iptv_channel_fetch(iptvMgrSession->inst, &fetchReq, avItemOut);
			if (!apiRet || apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
				break;
			hsvc_log(HSVC_LL_NOTICE, "page fetch count : %d\r\n", i);
			usleep(i * 500 * 1000);
		}
	}

	if (apiRet == HCCAST_IPTV_RET_NO_ERROR && *avItemOut != NULL) {
		iptvMgrSession->avItem = *avItemOut;
		return apiRet;
	}
	return apiRet;
}

static HsvcIptvMgrNotifyType IptvMgrGetSearchAVItems(int32_t sessionId, HsvcIptvMgrNotifyTopic **notify, HsvcIptvMgrGetSearchAVItemsReq *req)
{
	int apiRet = -1;
	int infoSize = 0;
	unsigned int i = 0;
	list_node_t *listNode = NULL;
	HsvcIptvMgrCateInfo *cateInfo = NULL;
	hccast_iptv_info_list_st *avItem = NULL;
	hccast_iptv_info_node_st *avNode = NULL;
	hccast_iptv_search_req_st searchReq = { 0 };
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL;

	cateInfo = &iptvMgrSession->cateInfo;
	cateInfo->userCateId = USERCATE_ID_SEARCH;
	snprintf(cateInfo->searchKey, sizeof(cateInfo->searchKey), "%s", req->searchKey);
	searchReq.key_word = req->searchKey;
	searchReq.option = HCCAST_IPTV_SEARCH_TYPE_VIDEO | HCCAST_IPTV_SEARCH_ORDER_RELEVANCE;

	if (req->itemNumPerPage > 10)
		req->itemNumPerPage = 10;
	cateInfo->pageSize = req->itemNumPerPage;
	cateInfo->fetchBatchSize = 30;
	if (atoi(iptvMgrSession->iptvConfig.page_max) != (int)cateInfo->fetchBatchSize) {
		snprintf(iptvMgrSession->iptvConfig.page_max, sizeof(iptvMgrSession->iptvConfig.page_max), "%d", cateInfo->fetchBatchSize);
		IptvMgrSetConfig(sessionId);
	}

	IptvMgrGetAbort(sessionId);

	for (i = 1; i < (HSVC_IPTVMGR_API_RETRY_COUNT + 1) && g_msgThreadRunning; i++) {
		apiRet = hccast_iptv_search_fetch_v2(iptvMgrSession->inst, &searchReq, NULL);
		if (!apiRet || apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
			break;
		hsvc_log(HSVC_LL_NOTICE, "search count : %d\r\n", i);
		usleep(i * 500 * 1000);
	}

	if (apiRet == HCCAST_IPTV_RET_NO_ERROR) {
		avItem = searchReq.list_node;
		cateInfo->curStartIndex = 0;
		iptvMgrSession->avItem = searchReq.list_node;
		cateInfo->loadedCount = (unsigned int)avItem->list.len;
		if ((unsigned int)avItem->info_num < req->itemNumPerPage)
			req->itemNumPerPage = (unsigned int)avItem->info_num;
		infoSize = sizeof(HsvcIptvMgrNotifyTopic) + req->itemNumPerPage * sizeof(HsvcIptvMgrAVItem);
		*notify = malloc(infoSize);
		if (*notify == NULL)
			return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL;
		memset((*notify), 0, infoSize);
		for (i = 0; i < req->itemNumPerPage; i++) {
			listNode = list_at(&avItem->list, i);
			avNode = (hccast_iptv_info_node_st *)listNode->val;
			if (avNode == NULL)
				break;
			(*notify)->searchAVItems.AVItems[i].index = i;
			(*notify)->searchAVItems.AVItems[i].avType = avNode->type;
			(*notify)->searchAVItems.AVItems[i].viewCount = avNode->viewCount;
			snprintf((*notify)->searchAVItems.AVItems[i].title, sizeof((*notify)->searchAVItems.AVItems[i].title), "%s", avNode->title);
			if (avNode->type == 0 && avNode->duration != NULL)
				snprintf((*notify)->searchAVItems.AVItems[i].duration, sizeof((*notify)->searchAVItems.AVItems[i].duration), "%s", avNode->duration);
			else
				snprintf((*notify)->searchAVItems.AVItems[i].duration, sizeof((*notify)->searchAVItems.AVItems[i].duration), "LIVE");
		}
		(*notify)->searchAVItems.num = req->itemNumPerPage;
		(*notify)->searchAVItems.totalNum = (unsigned int)avItem->list.len;
		(*notify)->searchAVItems.isEnd = 0;
		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_channel_get success\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_SUCCESS;
	} else if (apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE) {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		*notify = malloc(infoSize);
		if (*notify) {
			memset((*notify), 0, infoSize);
			(*notify)->searchAVItems.num = 0;
			(*notify)->searchAVItems.isEnd = 0;
		}
		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_channel_get aborted\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_ABORT;
	} else {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		*notify = malloc(infoSize);
		if (*notify) {
			memset((*notify), 0, infoSize);
			(*notify)->searchAVItems.num = 0;
			(*notify)->searchAVItems.isEnd = 0;
		}
		hsvc_log(HSVC_LL_ERROR, "hccast_iptv_channel_get failed\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL;
	}
}

static HsvcIptvMgrNotifyType IptvMgrGetCateAVItems(int32_t sessionId, HsvcIptvMgrNotifyTopic **notify, HsvcIptvMgrGetCateAVItemsReq *req)
{
	int apiRet = -1;
	int infoSize = 0;
	unsigned int i = 0;
	list_node_t *listNode = NULL;
	HsvcIptvMgrCateInfo *cateInfo = NULL;
	hccast_iptv_info_list_st *avItem = NULL;
	hccast_iptv_info_node_st *avNode = NULL;
	hccast_iptv_channel_req_st channelReq = { 0 };
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL;

	cateInfo = &iptvMgrSession->cateInfo;
	snprintf(cateInfo->cateId, sizeof(cateInfo->cateId), "%s", req->cateId);

	cateInfo->searchKey[0] = '\0';
	channelReq.type = IPTVMGR_REQ_AV_CATE;
	snprintf(channelReq.channel_id, sizeof(channelReq.channel_id), "%s", req->cateId);

	if (req->itemNumPerPage > 10)
		req->itemNumPerPage = 10;
	cateInfo->pageSize = req->itemNumPerPage;
	cateInfo->fetchBatchSize = 30;
	if (atoi(iptvMgrSession->iptvConfig.page_max) != (int)cateInfo->fetchBatchSize) {
		snprintf(iptvMgrSession->iptvConfig.page_max, sizeof(iptvMgrSession->iptvConfig.page_max), "%d", cateInfo->fetchBatchSize);
		IptvMgrSetConfig(sessionId);
	}

	IptvMgrGetAbort(sessionId);

	for (i = 1; i < (HSVC_IPTVMGR_API_RETRY_COUNT + 1) && g_msgThreadRunning; i++) {
		apiRet = hccast_iptv_channel_fetch(iptvMgrSession->inst, &channelReq, NULL);
		if (!apiRet || apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
			break;
		hsvc_log(HSVC_LL_NOTICE, "cate get count : %d\r\n", i);
		usleep(i * 500 * 1000);
	}

	if (apiRet == HCCAST_IPTV_RET_NO_ERROR) {
		avItem = channelReq.list_node;
		cateInfo->curStartIndex = 0;
		iptvMgrSession->avItem = channelReq.list_node;
		if ((unsigned int)avItem->info_num < req->itemNumPerPage)
			req->itemNumPerPage = (unsigned int)avItem->info_num;
		infoSize = sizeof(HsvcIptvMgrNotifyTopic) + req->itemNumPerPage * sizeof(HsvcIptvMgrAVItem);
		*notify = malloc(infoSize);
		if (*notify == NULL)
			return HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL;
		memset((*notify), 0, infoSize);
		for (i = 0; i < req->itemNumPerPage; i++) {
			listNode = list_at(&avItem->list, i);
			avNode = (hccast_iptv_info_node_st *)listNode->val;
			if (avNode == NULL)
				break;
			(*notify)->cateAVItems.AVItems[i].index = i;
			(*notify)->cateAVItems.AVItems[i].avType = avNode->type;
			(*notify)->cateAVItems.AVItems[i].viewCount = avNode->viewCount;
			snprintf((*notify)->cateAVItems.AVItems[i].title, sizeof((*notify)->cateAVItems.AVItems[i].title), "%s", avNode->title);
			if (avNode->type == 0 && avNode->duration != NULL)
				snprintf((*notify)->cateAVItems.AVItems[i].duration, sizeof((*notify)->cateAVItems.AVItems[i].duration), "%s", avNode->duration);
			else
				snprintf((*notify)->cateAVItems.AVItems[i].duration, sizeof((*notify)->cateAVItems.AVItems[i].duration), "LIVE");
		}
		(*notify)->cateAVItems.num = req->itemNumPerPage;
		cateInfo->loadedCount = (unsigned int)avItem->list.len;
		(*notify)->cateAVItems.totalNum = cateInfo->loadedCount;
		(*notify)->cateAVItems.isEnd = 0;
		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_channel_fetch success\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_SUCCESS;
	} else if (apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE) {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		*notify = malloc(infoSize);
		if (*notify) {
			memset((*notify), 0, infoSize);
			(*notify)->cateAVItems.num = 0;
			(*notify)->cateAVItems.isEnd = 0;
		}
		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_channel_fetch aborted\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_ABORT;
	} else {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		*notify = malloc(infoSize);
		if (*notify) {
			memset((*notify), 0, infoSize);
			(*notify)->cateAVItems.num = 0;
			(*notify)->cateAVItems.isEnd = 0;
		}
		hsvc_log(HSVC_LL_ERROR, "hccast_iptv_channel_fetch failed\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_FAIL;
	}
}

static HsvcIptvMgrNotifyType IptvMgrGetPageAVItems(int32_t sessionId, HsvcIptvMgrNotifyTopic **notify, HsvcIptvMgrGetPageAVItemsReq *req)
{
	int apiRet = -1;
	int infoSize = 0;
	unsigned int i = 0;
	unsigned int num = 0;
	unsigned int index = 0;
	unsigned int offset = 0;
	unsigned int newIndex = 0;
	list_node_t *listNode = NULL;
	HsvcIptvMgrCateInfo *cateInfo = NULL;
	hccast_iptv_info_list_st *avItem = NULL;
	hccast_iptv_info_node_st *avNode = NULL;
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL;

	cateInfo = &iptvMgrSession->cateInfo;
	avItem = iptvMgrSession->avItem;
	if (avItem != NULL)
		cateInfo->loadedCount = (unsigned int)avItem->list.len;
	else
		cateInfo->loadedCount = 0;

	if (cateInfo->loadedCount > 0 && cateInfo->pageSize > 0 && cateInfo->curStartIndex >= cateInfo->loadedCount) {
		cateInfo->curStartIndex = (cateInfo->loadedCount - 1) / cateInfo->pageSize * cateInfo->pageSize;
	}
	if (req->direction == HSVC_IPTVMGR_PAGE_PREV) {
		if (cateInfo->curStartIndex < cateInfo->pageSize)
			return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL;
		newIndex = cateInfo->curStartIndex - cateInfo->pageSize;
	} else if (req->direction == HSVC_IPTVMGR_PAGE_NEXT) {
		newIndex = cateInfo->curStartIndex + cateInfo->pageSize;
	} else {
		newIndex = cateInfo->curStartIndex;
	}

	if (avItem != NULL && newIndex < (unsigned int)avItem->list.len) {
		offset = newIndex;
		unsigned int avail = (unsigned int)avItem->list.len - offset;
		num = avail >= cateInfo->pageSize ? cateInfo->pageSize : avail;

		infoSize = sizeof(HsvcIptvMgrNotifyTopic) + num * sizeof(HsvcIptvMgrAVItem);
		*notify = malloc(infoSize);
		if (*notify == NULL)
			return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL;
		memset((*notify), 0, infoSize);

		index = newIndex;
		for (i = 0; i < num; i++, index++, offset++) {
			listNode = list_at(&avItem->list, offset);
			if (listNode == NULL)
				break;
			avNode = (hccast_iptv_info_node_st *)listNode->val;
			if (avNode == NULL)
				break;
			(*notify)->pageAVItems.AVItems[i].index = index;
			(*notify)->pageAVItems.AVItems[i].avType = avNode->type;
			(*notify)->pageAVItems.AVItems[i].viewCount = avNode->viewCount;
			snprintf((*notify)->pageAVItems.AVItems[i].title, sizeof((*notify)->pageAVItems.AVItems[i].title), "%s", avNode->title);
			if (avNode->type == 0 && avNode->duration != NULL)
				snprintf((*notify)->pageAVItems.AVItems[i].duration, sizeof((*notify)->pageAVItems.AVItems[i].duration), "%s", avNode->duration);
			else
				snprintf((*notify)->pageAVItems.AVItems[i].duration, sizeof((*notify)->pageAVItems.AVItems[i].duration), "LIVE");
		}
		(*notify)->pageAVItems.num = i;
		cateInfo->loadedCount = (unsigned int)avItem->list.len;
		(*notify)->pageAVItems.totalNum = cateInfo->loadedCount;
		(*notify)->pageAVItems.isEnd = 0;
		cateInfo->curStartIndex = newIndex;
		return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS;
	}

	if (req->direction == HSVC_IPTVMGR_PAGE_PREV)
		return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL;
	avItem = NULL;
	apiRet = IptvMgrFetchNextBatch(sessionId, &avItem);

	if (apiRet == HCCAST_IPTV_RET_NO_ERROR && avItem != NULL) {
		/* try again from cache after fetch */
		if (newIndex >= (unsigned int)avItem->list.len) {
			infoSize = sizeof(HsvcIptvMgrNotifyTopic);
			*notify = malloc(infoSize);
			if (*notify) {
				memset((*notify), 0, infoSize);
				(*notify)->pageAVItems.num = 0;
				cateInfo->loadedCount = (unsigned int)avItem->list.len;
				(*notify)->pageAVItems.totalNum = cateInfo->loadedCount;
				(*notify)->pageAVItems.isEnd = 1;
			}
			return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS;
		}

		offset = newIndex;
		unsigned int avail = (unsigned int)avItem->list.len - offset;
		num = avail >= cateInfo->pageSize ? cateInfo->pageSize : avail;

		infoSize = sizeof(HsvcIptvMgrNotifyTopic) + num * sizeof(HsvcIptvMgrAVItem);
		*notify = malloc(infoSize);
		if (*notify == NULL)
			return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL;
		memset((*notify), 0, infoSize);

		index = newIndex;
		for (i = 0; i < num; i++, index++, offset++) {
			listNode = list_at(&avItem->list, offset);
			if (listNode == NULL)
				break;
			avNode = (hccast_iptv_info_node_st *)listNode->val;
			if (avNode == NULL)
				break;
			(*notify)->pageAVItems.AVItems[i].index = index;
			(*notify)->pageAVItems.AVItems[i].avType = avNode->type;
			(*notify)->pageAVItems.AVItems[i].viewCount = avNode->viewCount;
			snprintf((*notify)->pageAVItems.AVItems[i].title, sizeof((*notify)->pageAVItems.AVItems[i].title), "%s", avNode->title);
			if (avNode->type == 0 && avNode->duration != NULL)
				snprintf((*notify)->pageAVItems.AVItems[i].duration, sizeof((*notify)->pageAVItems.AVItems[i].duration), "%s", avNode->duration);
			else
				snprintf((*notify)->pageAVItems.AVItems[i].duration, sizeof((*notify)->pageAVItems.AVItems[i].duration), "LIVE");
		}
		(*notify)->pageAVItems.num = i;
		cateInfo->loadedCount = (unsigned int)avItem->list.len;
		(*notify)->pageAVItems.totalNum = cateInfo->loadedCount;
		(*notify)->pageAVItems.isEnd = 0;
		cateInfo->curStartIndex = newIndex;
		return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS;
	} else if (apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE) {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		*notify = malloc(infoSize);
		if (*notify) {
			memset((*notify), 0, infoSize);
			(*notify)->pageAVItems.num = 0;
			(*notify)->pageAVItems.isEnd = 0;
		}
		return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_ABORT;
	}

	infoSize = sizeof(HsvcIptvMgrNotifyTopic);
	*notify = malloc(infoSize);
	if (*notify) {
		memset((*notify), 0, infoSize);
		(*notify)->pageAVItems.num = 0;
		(*notify)->pageAVItems.isEnd = 0;
	}
	return HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL;
}

static int IptvMgrPrefetchNextPage(int32_t sessionId)
{
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL || iptvMgrSession->avItem == NULL)
		return -EINVAL;
	hccast_iptv_info_list_st *avItem = NULL;
	int apiRet = IptvMgrFetchNextBatch(sessionId, &avItem);
	if (apiRet == HCCAST_IPTV_RET_NO_ERROR && avItem && avItem->info_num > 0) {
		hsvc_log(HSVC_LL_NOTICE, "prefetch next page success, list.len=%u, info_num=%d\r\n",
			 (unsigned int)avItem->list.len, avItem->info_num);
		return 0;
	}
	return -EFAULT;
}

static HsvcIptvMgrNotifyType IptvMgrGetAVLink(int32_t sessionId, HsvcIptvMgrNotifyTopic **notify, HsvcIptvMgrGetAVLinkReq *req)
{
	int apiRet = -1;
	int infoSize = 0;
	unsigned int i = 0;
	unsigned int offset = 0;
	list_node_t *listNode = NULL;
	HsvcIptvMgrCateInfo *cateInfo = NULL;
	hccast_iptv_info_list_st *avItem = NULL;
	hccast_iptv_info_node_st *avNode = NULL;
	hccast_iptv_info_req_st linkReq = { 0 };
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;

	infoSize = sizeof(HsvcIptvMgrNotifyTopic);
	*notify = malloc(infoSize);
	if (*notify == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;
	memset((*notify), 0, infoSize);

	cateInfo = &iptvMgrSession->cateInfo;
	(void)cateInfo;
	avItem = iptvMgrSession->avItem;
	if (avItem == NULL || req->index >= (unsigned int)avItem->list.len)
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;

	offset = req->index;
	listNode = list_at(&avItem->list, offset);
	if (listNode == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;
	avNode = (hccast_iptv_info_node_st *)listNode->val;
	if (avNode == NULL)
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;

	if (avNode->type == 2) {
		(*notify)->avLink.AVItems.avType = avNode->type;
		hsvc_log(HSVC_LL_ERROR, "hccast_iptv_link_fetch failed, avType : %d\r\n", avNode->type);
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;
	}

	snprintf(linkReq.id, sizeof(linkReq.id), "%s", avNode->id);
	for (i = 1; i < (HSVC_IPTVMGR_API_RETRY_COUNT + 1) && g_msgThreadRunning; i++) {
		apiRet = hccast_iptv_link_fetch(iptvMgrSession->inst, &linkReq, NULL);
		if (!apiRet || apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE)
			break;
		hsvc_log(HSVC_LL_NOTICE, "link get count : %d\r\n", i);
		usleep(i * 500 * 1000);
	}

	if (apiRet == HCCAST_IPTV_RET_NO_ERROR) {
		IptvMgrSaveHistroyVideoId(sessionId, avNode->id);
		snprintf((*notify)->avLink.url, sizeof((*notify)->avLink.url), "%s", linkReq.url);
		(*notify)->avLink.AVItems.index = req->index;
		(*notify)->avLink.AVItems.avType = avNode->type;
		(*notify)->avLink.AVItems.viewCount = avNode->viewCount;
		snprintf((*notify)->avLink.AVItems.title, sizeof((*notify)->avLink.AVItems.title), "%s", avNode->title);
		if (avNode->type == 0 && avNode->duration != NULL)
			snprintf((*notify)->avLink.AVItems.duration, sizeof((*notify)->avLink.AVItems.duration), "%s", avNode->duration);
		else
			snprintf((*notify)->avLink.AVItems.duration, sizeof((*notify)->avLink.AVItems.duration), "LIVE");
		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_link_fetch success\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_SUCCESS;
	} else if (apiRet == HCCAST_IPTV_RET_USER_ABORT_HANDLE) {
		hsvc_log(HSVC_LL_NOTICE, "hccast_iptv_link_fetch aborted\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_ABORT;
	} else {
		hsvc_log(HSVC_LL_ERROR, "hccast_iptv_link_fetch failed\r\n");
		return HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL;
	}
}

static void IptvMgrDoMsg(IptvMgrMsg *msg)
{
	int ret = 0;
	int32_t sessionId = (int32_t)msg->sessionId;
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return;

	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	switch (msg->type) {
	case IPTVMGR_MSG_GET_CATE_ITEMS: {
		HsvcIptvMgrNotifyTopic *notify = NULL;
		uint32_t len = 0;
		ret = IptvMgrGetCateItems(sessionId, &notify, &len);
		if (!notify)
			break;
		notify->sessionId = sessionId;
		notify->notifyType = ret;
		SAMGR_PublishDirect(&topic, (uint8_t *)notify, len);
		hsvc_log(HSVC_LL_NOTICE, "SAMGR_Publish notifyType : %d success\r\n", ret);
		break;
	}

	case IPTVMGR_MSG_GET_SEARCH_AV_ITEMS: {
		HsvcIptvMgrNotifyTopic *notify = NULL;
		ret = IptvMgrGetSearchAVItems(sessionId, &notify, (HsvcIptvMgrGetSearchAVItemsReq *)msg->data);
		free(msg->data);
		if (!notify)
			break;
		notify->sessionId = sessionId;
		notify->notifyType = ret;
		SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + notify->searchAVItems.num * sizeof(HsvcIptvMgrAVItem));
		hsvc_log(HSVC_LL_NOTICE, "SAMGR_Publish notifyType : %d success\r\n", ret);
		break;
	}

	case IPTVMGR_MSG_GET_CATE_AV_ITEMS: {
		HsvcIptvMgrNotifyTopic *notify = NULL;
		ret = IptvMgrGetCateAVItems(sessionId, &notify, (HsvcIptvMgrGetCateAVItemsReq *)msg->data);
		free(msg->data);
		if (!notify)
			break;
		notify->sessionId = sessionId;
		notify->notifyType = ret;
		SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + notify->cateAVItems.num * sizeof(HsvcIptvMgrAVItem));
		hsvc_log(HSVC_LL_NOTICE, "SAMGR_Publish notifyType : %d success\r\n", ret);
		break;
	}

	case IPTVMGR_MSG_GET_PAGE_AV_ITEMS: {
		HsvcIptvMgrNotifyTopic *notify = NULL;
		HsvcIptvMgrPageDirection direction = ((HsvcIptvMgrGetPageAVItemsReq *)msg->data)->direction;
		ret = IptvMgrGetPageAVItems(sessionId, &notify, (HsvcIptvMgrGetPageAVItemsReq *)msg->data);
		free(msg->data);
		if (!notify)
			break;
		notify->sessionId = sessionId;
		notify->notifyType = ret;
		SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + notify->pageAVItems.num * sizeof(HsvcIptvMgrAVItem));
		hsvc_log(HSVC_LL_NOTICE, "SAMGR_Publish notifyType : %d success\r\n", ret);

		if (ret == HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS &&
			direction == HSVC_IPTVMGR_PAGE_NEXT &&
			iptvMgrSession->avItem != NULL &&
			iptvMgrSession->cateInfo.pageSize > 0) {
			uint64_t needEnd64 =
				(uint64_t)iptvMgrSession->cateInfo.curStartIndex +
				(uint64_t)HSVC_IPTVMGR_PREFETCH_AHEAD_PAGES * (uint64_t)iptvMgrSession->cateInfo.pageSize;

			if ((uint64_t)iptvMgrSession->avItem->list.len <= needEnd64) {
				IptvMgrMsg prefetchMsg = { .type = IPTVMGR_MSG_PREFETCH_PAGE_AV_ITEMS, .data = NULL, .sessionId = sessionId };
				SendMsgNoWait(&prefetchMsg);
			}
		}
		break;
	}

	case IPTVMGR_MSG_PREFETCH_PAGE_AV_ITEMS: {
		(void)IptvMgrPrefetchNextPage(sessionId);
		break;
	}

	case IPTVMGR_MSG_GET_AV_LINK: {
		HsvcIptvMgrNotifyTopic *notify = NULL;
		ret = IptvMgrGetAVLink(sessionId, &notify, (HsvcIptvMgrGetAVLinkReq *)msg->data);
		free(msg->data);
		if (!notify)
			break;
		notify->sessionId = sessionId;
		notify->notifyType = ret;
		SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify));
		hsvc_log(HSVC_LL_NOTICE, "SAMGR_Publish notifyType : %d success\r\n", ret);
		break;
	}

	default:
		break;
	}
}

static void *IptvMgrMsgProc(void *arg)
{
	IptvMgrMsg msg;
	while (g_msgThreadRunning) {
#ifdef __linux__
		int fail = (msgrcv(g_msgId, (void *)&msg, sizeof(IptvMgrMsg) - sizeof(msg.type), 0, IPC_NOWAIT) == -1);
#else
		int fail = (xQueueReceive((QueueHandle_t)g_msgId, (void *)&msg, -1) != pdPASS);
#endif
		if (!g_msgThreadRunning)
			break;
		if (fail) {
			usleep(5000);
			continue;
		}
		IptvMgrDoMsg(&msg);
	}
	hsvc_log(HSVC_LL_NOTICE, "[Exit IptvMgrMsgProc]\r\n");
	return NULL;
}

static int InitMsgId(void)
{
#ifdef __linux__
	g_msgId = msgget(HSVCMKTAG('i', 'p', 't', 'v'), 0666 | IPC_CREAT);
	if (g_msgId < 0)
		return -EFAULT;
#else
	g_msgId = (int)xQueueCreate(100, sizeof(IptvMgrMsg));
	if (!g_msgId)
		return -EFAULT;
#endif
	return 0;
}

static void DeleteMsgId(void)
{
#ifdef __linux__
	msgctl(g_msgId, IPC_RMID, NULL);
#else
	vQueueDelete((void *)g_msgId);
#endif
}

static int SendMsg(IptvMgrMsg *msg)
{
#ifdef __linux__
	if (msgsnd(g_msgId, (void *)msg, sizeof(IptvMgrMsg) - sizeof(msg->type), 0) == -1) {
		hsvc_log(HSVC_LL_ERROR, "IptvMgr msgsnd failed");
		return -EFAULT;
	}
#else
	if (xQueueSend((QueueHandle_t)g_msgId, msg, 0) != pdTRUE) {
		hsvc_log(HSVC_LL_ERROR, "IptvMgr msgsnd failed");
		return -EFAULT;
	}
#endif
	return 0;
}

static int SendMsgNoWait(IptvMgrMsg *msg)
{
#ifdef __linux__
	if (msgsnd(g_msgId, (void *)msg, sizeof(IptvMgrMsg) - sizeof(msg->type), IPC_NOWAIT) == -1) {
		/* queue full or other error, just drop for prefetch */
		return -EFAULT;
	}
#else
	if (xQueueSend((QueueHandle_t)g_msgId, msg, 0) != pdTRUE) {
		return -EFAULT;
	}
#endif
	return 0;
}

static int InitMsgProc(void)
{
	if (InitMsgId() < 0)
		return -EFAULT;
	g_msgThreadRunning = 1;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x8000);
	if (pthread_create(&g_msgThread, &attr, IptvMgrMsgProc, NULL)) {
		pthread_attr_destroy(&attr);
		DeleteMsgId();
		return -EFAULT;
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static int DeleteMsgProc(void)
{
	IptvMgrMsg msg;
	memset(&msg, 0, sizeof(msg));
	msg.type = IPTVMGR_MSG_UNDEFINED;
	g_msgThreadRunning = 0;
#ifdef __linux__
	msgsnd(g_msgId, (void *)&msg, sizeof(IptvMgrMsg) - sizeof(msg.type), 0);
#else
	xQueueSendToBack((QueueHandle_t)g_msgId, &msg, 0);
#endif
	pthread_join(g_msgThread, NULL);
	DeleteMsgId();
	return 0;
}

static IptvMgrSession *GetIptvMgrSession(int32_t sessionId)
{
	IptvMgrSession *item, *next;
	IptvMgrSession *iptvMgrSession = NULL;

	pthread_mutex_lock(&g_iptvMgrMtx);
	hlist_for_each_entry_safe(item, next, &g_iptvMgrList, list) {
		if (item->sessionId == sessionId) {
			iptvMgrSession = item;
			break;
		}
	}
	pthread_mutex_unlock(&g_iptvMgrMtx);

	return iptvMgrSession;
}

static void OnSessionCloseIptvMgr(int32_t sessionId, void *cookie)
{
	IptvMgrSession *iptvMgrSession;

	if (cookie)
		iptvMgrSession = (IptvMgrSession *)cookie;
	else
		iptvMgrSession = GetIptvMgrSession(sessionId);

	if (iptvMgrSession == NULL)
		return;

	IptvMgrGetAbort(sessionId);
	hccast_iptv_app_deinit(iptvMgrSession->inst);
	IptvMgrGetThumbAbort(sessionId);
	pthread_mutex_lock(&g_iptvMgrMtx);
	hlist_del(&iptvMgrSession->list);
	free(iptvMgrSession);
	if (hlist_empty(&g_iptvMgrList)) {
		DeleteMsgProc();
	}
	pthread_mutex_unlock(&g_iptvMgrMtx);
}

static void IptvMgrGetPropertyCallback(const Request *request, const Response *response)
{
	HsvcPropertyGetResp *resp = (HsvcPropertyGetResp *)response->data;
	HsvcPropertyGetReq *req = (HsvcPropertyGetReq *)request->data;
	uint16_t msgId = request->msgId;
	if (msgId != HSVC_PROPERTY_MSG_GET)
		return;

	if (!strcmp(req->name, PROP_IPTV_HISTORY_VIDEO) && resp) {
		memcpy(&property.histroyInfo, resp->value, sizeof(HsvcIptvMgrHistroyInfo));
	} else if (!strcmp(req->name, PROP_IPTV_REGION)) {
		if (resp)
			strncpy(property.region, resp->value, sizeof(property.region));
		else
			strncpy(property.region, "US", sizeof(property.region));
	} else if (!strcmp(req->name, PROP_IPTV_QUALITY_TYPE)) {
		if (resp) {
			unsigned int temp;
			memcpy(&temp, resp->value, sizeof(unsigned int));
			property.qualityType = temp;
		} else {
			property.qualityType = HSVC_IPTVMGR_QUALITY_1080P;
		}
	}
}

static int IptvMgrInitProperty(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET;

	HsvcPropertyGetReq *req = malloc(sizeof(*req));
	if (req == NULL) return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->nameLen = strlen(PROP_IPTV_HISTORY_VIDEO) + 1;
	strncpy(req->name, PROP_IPTV_HISTORY_VIDEO, HSVC_PROPERTY_MAX_NAME_LEN);
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequestSync((const Identity*)&id, &request, IptvMgrGetPropertyCallback);

	req = malloc(sizeof(*req));
	if (req == NULL) return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->nameLen = strlen(PROP_IPTV_REGION) + 1;
	strncpy(req->name, PROP_IPTV_REGION, HSVC_PROPERTY_MAX_NAME_LEN);
	request.data = (void *)req;
	SAMGR_SendRequestSync((const Identity*)&id, &request, IptvMgrGetPropertyCallback);

	req = malloc(sizeof(*req));
	if (req == NULL) return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->nameLen = strlen(PROP_IPTV_QUALITY_TYPE) + 1;
	strncpy(req->name, PROP_IPTV_QUALITY_TYPE, HSVC_PROPERTY_MAX_NAME_LEN);
	request.data = (void *)req;
	SAMGR_SendRequestSync((const Identity*)&id, &request, IptvMgrGetPropertyCallback);
	return 0;
}

static int IptvMgrInit(int32_t sessionId)
{
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return -EINVAL;

	memset(&property, 0, sizeof(HsvcIptvMgrProperty));
	IptvMgrInitProperty();
	iptvMgrSession->inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
	hccast_iptv_config_get(iptvMgrSession->inst, &iptvMgrSession->iptvConfig);
	iptvMgrSession->iptvConfig.quality_option = MapQualityType(property.qualityType);
	snprintf(iptvMgrSession->iptvConfig.service_addr, sizeof(iptvMgrSession->iptvConfig.service_addr), "");
	snprintf(iptvMgrSession->iptvConfig.region, sizeof(iptvMgrSession->iptvConfig.region), "%s", property.region);
	hccast_iptv_app_init(iptvMgrSession->inst, &iptvMgrSession->iptvConfig, (hccast_iptv_notifier)IptvMgrEventProcess);
	g_IptvInst.updateSessionId = sessionId;
	g_IptvInst.updated = hccast_iptv_version_update(HCCAST_IPTV_APP_YT);
	return 0;
}

static int IptvMgrOpenSession(int32_t sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;
	if (GetIptvMgrSession(sessionId))
		return 0;
	IptvMgrSession *iptvMgrSession = malloc(sizeof(IptvMgrSession));
	if (iptvMgrSession == NULL)
		return -ENOMEM;
	memset(iptvMgrSession, 0, sizeof(IptvMgrSession));
	iptvMgrSession->sessionId = sessionId;
	pthread_mutex_lock(&g_iptvMgrMtx);
	if (hlist_empty(&g_iptvMgrList)) {
		if (InitMsgProc() < 0) {
			free(iptvMgrSession);
			return -EFAULT;
		}
	}
	hlist_add_tail(&iptvMgrSession->list, &g_iptvMgrList);
	pthread_mutex_unlock(&g_iptvMgrMtx);
	IptvMgrSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
	IptvMgrInit(sessionId);
	Binder binder = {
		.OnSessionClosed = OnSessionCloseIptvMgr,
		.cookie = iptvMgrSession,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "IPTVMGR");
	return 0;
}

static int IptvMgrGetAbort(int32_t sessionId)
{
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return -EINVAL;

	hccast_iptv_handle_abort(iptvMgrSession->inst);
	return 0;
}

static char *IptvMgrSelectThumbUrl(int32_t sessionId, HsvcIptvMgrGetThumbReq *req)
{
	char *url = NULL;
	unsigned int offset = 0;
	list_node_t *listNode = NULL;
	HsvcIptvMgrCateInfo *cateInfo = NULL;
	hccast_iptv_info_node_st *avNode = NULL;
	IptvMgrSession *iptvMgrSession = GetIptvMgrSession(sessionId);
	if (iptvMgrSession == NULL)
		return url;

	cateInfo = &iptvMgrSession->cateInfo;
	(void)cateInfo;
	if (iptvMgrSession->avItem == NULL || req->index >= (unsigned int)iptvMgrSession->avItem->list.len)
		return url;
	offset = req->index;
	listNode = list_at(&iptvMgrSession->avItem->list, offset);
	if (listNode == NULL)
		return url;
	avNode = (hccast_iptv_info_node_st *)listNode->val;
	if (avNode == NULL)
		return url;
	for (int i = 0; i < HCCAST_IPTV_THUMB_MAX; i++) {
		if (strstr(avNode->thumb[i].quality, MapThumbType(req->thumbType))) {
			url = avNode->thumb[i].url;
			hsvc_log(HSVC_LL_NOTICE, "thumbUrl : %s\r\n", url);
			return url;
		}
	}
	return url;
}

static void IptvThumbTranscodeCallback(const Request *request, const Response *response)
{
	IptvThumbTranscodeCtx *ctx = (IptvThumbTranscodeCtx *)((void *)request->opaque);
	HsvcAvTranscodeResp *resp = (HsvcAvTranscodeResp *)response->data;
	if (!ctx || !resp || resp->size <= 0)
		return;

	int infoSize = (int)sizeof(HsvcIptvMgrNotifyTopic) + resp->size;
	HsvcIptvMgrNotifyTopic *notify = (HsvcIptvMgrNotifyTopic *)malloc(infoSize);
	if (!notify)
		return;
	memset(notify, 0, infoSize);
	notify->thumbnail.width = resp->width;
	notify->thumbnail.height = resp->height;
	notify->thumbnail.dataSize = resp->size;
	memcpy(notify->thumbnail.data, resp->data, resp->size);

	ctx->notify = notify;
	ctx->infoSize = infoSize;
}

static HsvcIptvMgrNotifyTopic *IptvMgrThumbTranscodeToJpg(const HsvcIptvMgrDownloadInfo *downloadInfo, int *outInfoSize)
{
	if (outInfoSize)
		*outInfoSize = 0;
	if (!downloadInfo || downloadInfo->dataPos == 0)
		return NULL;

	if (g_IptvInst.avId.serviceId == INVALID_INDEX) {
		g_IptvInst.avId = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);
		if (g_IptvInst.avId.serviceId == INVALID_INDEX)
			return NULL;
	}
	if (g_IptvInst.avSessionId == INVALID_SESSION_ID) {
		g_IptvInst.avSessionId = SAMGR_CreateSession("iptv_thumb_transcode");
		Request openReq = { 0 };
		openReq.msgId = HSVC_AV_MSG_OPEN_SESSION;
		openReq.msgValue = (uint32_t)g_IptvInst.avSessionId;
		SAMGR_SendRequestSync((const Identity *)&g_IptvInst.avId, &openReq, NULL);
		if (g_IptvInst.avSessionId == INVALID_SESSION_ID)
			return NULL;
	}

	HsvcAvTranscodeReq req;
	memset(&req, 0, sizeof(req));
	MapThumbTypeToSize(downloadInfo->thumbType, &req.width, &req.height);
	req.timePos = 0;
	req.mode = AV_TRANSCODE_MODE_CENTER;
	req.format = AV_TRANSCODE_FORMAT_JPG;
	req.readData = (void *)downloadInfo->data;
	req.readSize = downloadInfo->dataPos;

	IptvThumbTranscodeCtx ctx;
	memset(&ctx, 0, sizeof(ctx));

	Request request = { 0 };
	request.msgId = HSVC_AV_MSG_TRANSCODE_SYNC;
	request.msgValue = (uint32_t)g_IptvInst.avSessionId;
	request.data = (void *)&req;
	request.opaque = (uint32_t)&ctx;
	SAMGR_SendRequestSync((const Identity *)&g_IptvInst.avId, &request, IptvThumbTranscodeCallback);

	if (ctx.notify && ctx.infoSize > (int)sizeof(HsvcIptvMgrNotifyTopic)) {
		if (outInfoSize)
			*outInfoSize = ctx.infoSize;
		return ctx.notify;
	}
	return NULL;
}

static void IptvMgrGetThumbCallback(void *userData, void *data, CURLcode retCode)
{
	int infoSize = 0;
	HsvcIptvMgrNotifyTopic *notify = NULL;
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	HsvcIptvMgrDownloadInfo *downloadInfo = (HsvcIptvMgrDownloadInfo *)data;
	int transInfoSize = 0;

	if (retCode == CURLE_ABORTED_BY_CALLBACK) {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		notify = malloc(infoSize);
		if (!notify)
			return;
		memset(notify, 0, infoSize);
		notify->thumbnail.index = (int)downloadInfo->index;
		notify->sessionId = downloadInfo->sessionId;
		notify->notifyType = HSVC_IPTVMGR_NOTIFY_GET_THUMB_ABORT;
		notify->thumbnail.dataSize = 0;
	} else if (retCode) {
		infoSize = sizeof(HsvcIptvMgrNotifyTopic);
		notify = malloc(infoSize);
		if (!notify)
			return;
		memset(notify, 0, infoSize);
		notify->thumbnail.index = (int)downloadInfo->index;
		notify->sessionId = downloadInfo->sessionId;
		notify->notifyType = HSVC_IPTVMGR_NOTIFY_GET_THUMB_FAIL;
		notify->thumbnail.dataSize = 0;
	} else {
		/* Success contract: thumbnail.data must always be transcoded JPG bytes. */
		notify = IptvMgrThumbTranscodeToJpg(downloadInfo, &transInfoSize);
		if (notify) {
			infoSize = transInfoSize;
			notify->sessionId = downloadInfo->sessionId;
			notify->thumbnail.index = (int)downloadInfo->index;
			notify->notifyType = HSVC_IPTVMGR_NOTIFY_GET_THUMB_SUCCESS;
		} else {
			infoSize = sizeof(HsvcIptvMgrNotifyTopic);
			notify = malloc(infoSize);
			if (!notify)
				return;
			memset(notify, 0, infoSize);
			notify->thumbnail.index = (int)downloadInfo->index;
			notify->sessionId = downloadInfo->sessionId;
			notify->notifyType = HSVC_IPTVMGR_NOTIFY_GET_THUMB_FAIL;
			notify->thumbnail.dataSize = 0;
		}
	}
	SAMGR_PublishDirect(&topic, (uint8_t *)notify, infoSize);
	hsvc_log(HSVC_LL_NOTICE, "SAMGR_Publish notifyType : %d success\r\n", notify->notifyType);
}

static uint32_t CurlWriteCallback(void *data, uint32_t size, uint32_t nmemb, void *param)
{
	FILE* fp = NULL;
	uint32_t realsize = size * nmemb;
	HsvcIptvMgrDownloadInfo *downloadInfo = (HsvcIptvMgrDownloadInfo *)param;
	if (downloadInfo->downloadStop)
		return 0;

	fp = downloadInfo->fp;
	if (fp) {
		fwrite(data, size, nmemb, fp);
	} else {
		if (downloadInfo->data && (downloadInfo->dataPos + realsize <= HSVC_IPTVMGR_THUNB_DATASIZE)) {
			memcpy((downloadInfo->data+downloadInfo->dataPos), data, realsize);
		} else {
			hsvc_log(HSVC_LL_ERROR, "%s mem overlap\n", __func__);
			return 0;
		}
	}

	// return the real size, else if network would not continue download ...
	downloadInfo->dataPos += realsize;
	return realsize;
}

static int CurlProgressCallback(void *param,
					curl_off_t dltotal, curl_off_t dlnow,
					curl_off_t ultotal, curl_off_t ulnow)
{
	HsvcIptvMgrDownloadInfo *downloadInfo = (HsvcIptvMgrDownloadInfo *)param;

	// return 1, libcurl stop download
	if (downloadInfo->downloadStop)
		return 1;
	usleep(1000);		// yiet cpu
	return 0;
}

static void *IptvMgrDownloadTask(void *param)
{
	FILE *fp = NULL;
	int curlReloadCount = 0;
	CURLcode retCode = CURLE_OK;
	CURL *curlHandle = curl_easy_init();
	HsvcIptvMgrDownloadInfo *downloadInfo = (HsvcIptvMgrDownloadInfo *)param;

	if (!curlHandle) {
		hsvc_log(HSVC_LL_ERROR, "%s(), line: %d. curl_easy_init fail\r\n", __func__, __LINE__);
		return NULL;
	}

	do {
		if (strlen(downloadInfo->fileName)) {
			fp = fopen(downloadInfo->fileName, "wb+");
			if (!fp) {
				hsvc_log(HSVC_LL_ERROR, "%s(), line: %d. , open %s fail\r\n", __func__, __LINE__, downloadInfo->fileName);
				break;
			}
			downloadInfo->fp = fp;
		}

		curl_easy_reset(curlHandle);
		curl_easy_setopt(curlHandle, CURLOPT_URL, downloadInfo->url);

		/* send all data to this function */
		curl_easy_setopt(curlHandle, CURLOPT_WRITEFUNCTION, CurlWriteCallback);
		/* we pass our 'downloadInfo' struct to the callback function */
		curl_easy_setopt(curlHandle, CURLOPT_WRITEDATA, (void *)downloadInfo);

		curl_easy_setopt(curlHandle, CURLOPT_NOPROGRESS, 0L);
		curl_easy_setopt(curlHandle, CURLOPT_XFERINFOFUNCTION, CurlProgressCallback);
		curl_easy_setopt(curlHandle, CURLOPT_XFERINFODATA, (void *)downloadInfo);

		curl_easy_setopt(curlHandle, CURLOPT_ACCEPT_ENCODING, "gzip");

		curl_easy_setopt(curlHandle, CURLOPT_MAXREDIRS, 5);
		curl_easy_setopt(curlHandle, CURLOPT_FOLLOWLOCATION, 1);

		//do not vefificate host, else if curl_easy_perform return error: CURLE_PEER_FAILED_VERIFICATION
		curl_easy_setopt(curlHandle, CURLOPT_SSL_VERIFYPEER, 0);
		curl_easy_setopt(curlHandle, CURLOPT_SSL_VERIFYHOST, 0);

		//enable log
		//curl_easy_setopt(curlHandle, CURLOPT_VERBOSE, 1L);

		curl_easy_setopt(curlHandle, CURLOPT_TIMEOUT, 60L);
		curl_easy_setopt(curlHandle, CURLOPT_CONNECTTIMEOUT, 20L);

		/* send a request */
		retCode = curl_easy_perform(curlHandle);

		if (fp) {
			fflush(fp);
			fsync(fileno(fp));
			fclose(fp);
		}
		if (retCode) {
			const char* pError = curl_easy_strerror(retCode);
			hsvc_log(HSVC_LL_ERROR, "%s(), pError:%s(%d)!\r\n", __func__, pError, retCode);
		} else {
			hsvc_log(HSVC_LL_INFO, "%s(), download OK, file length:%ld!\r\n", __func__, downloadInfo->dataPos);
		}
		curlReloadCount++;
	} while (retCode && (retCode != CURLE_ABORTED_BY_CALLBACK) && (curlReloadCount < 3));

	if (downloadInfo->cb)
		downloadInfo->cb(downloadInfo->userData, (void *)downloadInfo, retCode);

	if (curlHandle)
		curl_easy_cleanup(curlHandle);

	pthread_mutex_lock(&g_iptvMgrMtx);
	hlist_del(&downloadInfo->list);
	free(downloadInfo);
	pthread_mutex_unlock(&g_iptvMgrMtx);

	return NULL;
}

static int IptvMgrGetThumb(int32_t sessionId, HsvcIptvMgrGetThumbReq *req)
{
	if (IptvMgrAVIndexValid(sessionId, req->index) != 0)
		return -1;
	char *url = IptvMgrSelectThumbUrl(sessionId, req);
	if (url == NULL)
		return -1;
	HsvcIptvMgrDownloadInfo *downloadInfo = (HsvcIptvMgrDownloadInfo *)malloc(sizeof(HsvcIptvMgrDownloadInfo));
	if (downloadInfo == NULL)
		return -1;

	memset(downloadInfo, 0, sizeof(HsvcIptvMgrDownloadInfo));
	strncpy(downloadInfo->url, url, sizeof(downloadInfo->url));
	downloadInfo->sessionId = sessionId;
	downloadInfo->cb = IptvMgrGetThumbCallback;
	downloadInfo->index = req->index;
	downloadInfo->thumbType = req->thumbType;
	downloadInfo->userData = NULL;

	pthread_attr_t attr;
	pthread_t threadId = 0;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x4000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&threadId, &attr, IptvMgrDownloadTask, (void *)downloadInfo)) {
		hsvc_log(HSVC_LL_ERROR, "pthread_create IptvMgrDownloadTask fail\n");
		pthread_attr_destroy(&attr);
		return -1;
	}
	downloadInfo->threadId = threadId;
	pthread_mutex_lock(&g_iptvMgrMtx);
	hlist_add_tail(&downloadInfo->list, &g_iptvMgrThumbList);
	pthread_mutex_unlock(&g_iptvMgrMtx);
	pthread_attr_destroy(&attr);
	return 0;
}

static int IptvMgrGetThumbAbort(int32_t sessionId)
{
	HsvcIptvMgrDownloadInfo *downloadInfo, *next;
	pthread_mutex_lock(&g_iptvMgrMtx);
	hlist_for_each_entry_safe(downloadInfo, next, &g_iptvMgrThumbList, list) {
		if (downloadInfo->sessionId == sessionId) {
			downloadInfo->downloadStop = 1;
		}
	}
	pthread_mutex_unlock(&g_iptvMgrMtx);
	return 0;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_IPTVMGR_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_IPTV, &g_IptvInst.disSetting);
		int ret = IptvMgrOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_CATE_ITEMS: {
		if (g_IptvInst.updated <= 0) {
			Response response = { .data = (void *)-EAGAIN, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		IptvMgrMsg iptvMgrMsg = {.type = IPTVMGR_MSG_GET_CATE_ITEMS, .data = NULL, .sessionId = sessionId};
		int ret = SendMsg(&iptvMgrMsg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_SEARCH_AV_ITEMS: {
		HsvcIptvMgrGetSearchAVItemsReq *req = (HsvcIptvMgrGetSearchAVItemsReq *)malloc(sizeof(HsvcIptvMgrGetSearchAVItemsReq));
		if (req == NULL)
			break;
		memset(req, 0, sizeof(HsvcIptvMgrGetSearchAVItemsReq));
		memcpy(req, msg->data, sizeof(HsvcIptvMgrGetSearchAVItemsReq));
		IptvMgrMsg iptvMgrMsg = { .type = IPTVMGR_MSG_GET_SEARCH_AV_ITEMS, .data = (void *)req, .sessionId = sessionId };
		int ret = SendMsg(&iptvMgrMsg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_CATE_AV_ITEMS: {
		HsvcIptvMgrGetCateAVItemsReq *req = (HsvcIptvMgrGetCateAVItemsReq *)malloc(sizeof(HsvcIptvMgrGetCateAVItemsReq));
		if (req == NULL)
			break;
		memset(req, 0, sizeof(HsvcIptvMgrGetCateAVItemsReq));
		memcpy(req, msg->data, sizeof(HsvcIptvMgrGetCateAVItemsReq));
		IptvMgrMsg iptvMgrMsg = { .type = IPTVMGR_MSG_GET_CATE_AV_ITEMS, .data = (void *)req, .sessionId = sessionId };
		int ret = SendMsg(&iptvMgrMsg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_PAGE_AV_ITEMS: {
		HsvcIptvMgrGetPageAVItemsReq *req = (HsvcIptvMgrGetPageAVItemsReq *)malloc(sizeof(HsvcIptvMgrGetPageAVItemsReq));
		if (req == NULL)
			break;
		memset(req, 0, sizeof(HsvcIptvMgrGetPageAVItemsReq));
		memcpy(req, msg->data, sizeof(HsvcIptvMgrGetPageAVItemsReq));
		IptvMgrMsg iptvMgrMsg = { .type = IPTVMGR_MSG_GET_PAGE_AV_ITEMS, .data = (void *)req, .sessionId = sessionId };
		int ret = SendMsg(&iptvMgrMsg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_ABORT: {
		int ret = IptvMgrGetAbort(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_AV_LINK: {
		Response response = { 0 };
		HsvcIptvMgrGetAVLinkReq *req = (HsvcIptvMgrGetAVLinkReq *)msg->data;
		if (IptvMgrAVIndexValid(sessionId, req->index) == 0) {
			req = NULL;
			req = (HsvcIptvMgrGetAVLinkReq *)malloc(sizeof(HsvcIptvMgrGetAVLinkReq));
			if (req == NULL)
				break;
			memcpy(req, msg->data, sizeof(HsvcIptvMgrGetAVLinkReq));
			IptvMgrMsg iptvMgrMsg = { .type = IPTVMGR_MSG_GET_AV_LINK, .data = (void *)req, .sessionId = sessionId };
			SendMsg(&iptvMgrMsg);
			response.data = NULL;
			response.len = 0;
		} else {
			response.data = (void *)-1;
			response.len = 0;
		}
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_THUMB: {
		HsvcIptvMgrGetThumbReq *req = (HsvcIptvMgrGetThumbReq *)msg->data;
		int ret = IptvMgrGetThumb(sessionId, req);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_THUMB_ABORT_ALL: {
		int ret = IptvMgrGetThumbAbort(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_GET_CONFIG: {
		HsvcIptvMgrGetConfigResp *resp = (HsvcIptvMgrGetConfigResp *)malloc(sizeof(HsvcIptvMgrGetConfigResp));
		if (resp == NULL)
			break;
		memset(resp, 0, sizeof(HsvcIptvMgrGetConfigResp));
		strncpy(resp->region, property.region, sizeof(resp->region));
		resp->qualityType = property.qualityType;
		Response response = { .data = (void *)resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_SET_REGION: {
		HsvcIptvMgrSetRegionReq *req = (HsvcIptvMgrSetRegionReq *)msg->data;
		if (strcmp(property.region, req->region) != 0) {
			strncpy(property.region, req->region, sizeof(property.region));
			IptvMgrSavePropertyRegion();
			IptvMgrSetConfig(sessionId);
		}
		Response response = { .data = NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_SET_QUALITY_TYPE: {
		HsvcIptvMgrSetQualityTypeReq *req = (HsvcIptvMgrSetQualityTypeReq *)msg->data;
		if (property.qualityType != req->qualityType) {
			property.qualityType = req->qualityType;
			IptvMgrSavePropertyQualityType();
			IptvMgrSetConfig(sessionId);
		}
		Response response = { .data = NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_IS_DEMO: {
		Response response = { .data = (void *)g_iptvIsDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_FACTORY_RESET: {
		IptvMgrPropertyFactoryReset();
		Response response = {.data = NULL, .len = 0};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_IPTVMGR_MSG_VERSION_UPDATE_SUCCESS: {
		sessionId = g_IptvInst.updateSessionId;
		void *inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
		hccast_iptv_app_deinit(inst);
		hccast_iptv_service_app_deinit(HCCAST_IPTV_APP_YT);
		hccast_iptv_service_app_init(HCCAST_IPTV_APP_YT);

		IptvMgrSession *item, *next;
		bool sessionActive = false;
		pthread_mutex_lock(&g_iptvMgrMtx);
		hlist_for_each_entry_safe(item, next, &g_iptvMgrList, list) {
			if (item->sessionId == sessionId) {
				hccast_iptv_app_init(item->inst, &item->iptvConfig, NULL);
				sessionActive = true;
				break;
			}
		}
		pthread_mutex_unlock(&g_iptvMgrMtx);

		g_IptvInst.updated = true;
		if (sessionActive) {
			Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
			HsvcIptvMgrNotifyTopic notify = {
				.sessionId = sessionId,
				.notifyType = HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_SUCCESS,
			};
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		g_IptvInst.updateSessionId = INVALID_SESSION_ID;
		break;
	}

	case HSVC_IPTVMGR_MSG_VERSION_UPDATE_FAILED: {
		sessionId = g_IptvInst.updateSessionId;
		g_IptvInst.updated = true;
		if (GetIptvMgrSession(sessionId)) {
			Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
			HsvcIptvMgrNotifyTopic notify = {
				.sessionId = sessionId,
				.notifyType = HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_FAILED,
			};
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		g_IptvInst.updateSessionId = INVALID_SESSION_ID;
		break;
	}

	case HSVC_IPTVMGR_MSG_ALREADY_LATEST_VERSION: {
		sessionId = g_IptvInst.updateSessionId;
		if (GetIptvMgrSession(sessionId)) {
			IptvMgrMsg iptvMgrMsg = {.type = IPTVMGR_MSG_GET_CATE_ITEMS, .data = NULL, .sessionId = sessionId};
			SendMsg(&iptvMgrMsg);
		}
		g_IptvInst.updated = true;
		g_IptvInst.updateSessionId = INVALID_SESSION_ID;
		break;
	}

	default: {
		Response response = { .data = (void *)-1, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	}

	return TRUE;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_IPTVMGR_SERVICE;
}

static int IptvMgrEventProcess(int event, void *param)
{
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	HsvcIptvMgrNotifyTopic notify;
	int ret = 0;

	switch (event) {
	case HCCAST_IPTV_EVT_INVALID_CERT: {
		g_iptvIsDemo = true;
		printf("%s(), line:%d. HCCAST_IPTV_EVT_INVALID_CERT\n", __func__, __LINE__);
		notify.notifyType = HSVC_IPTVMGR_NOTIFY_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_SUCCESS: {
		hccast_iptv_version_update_set(HCCAST_IPTV_APP_YT, (hccast_iptv_update_st *)param);
		printf("%s(), line:%d. HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_SUCCESS\n", __func__, __LINE__);
		Request request = { .msgId = HSVC_IPTVMGR_MSG_VERSION_UPDATE_SUCCESS };
		Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
		SAMGR_SendRequest((const Identity*)&id, &request, NULL);
		break;
	}

	case HCCAST_IPTV_EVT_ALREADY_LATEST_VERSION: {
		hccast_iptv_version_update_set(HCCAST_IPTV_APP_YT, NULL);
		printf("%s(), line:%d. HCCAST_IPTV_EVT_ALREADY_LATEST_VERSION\n", __func__, __LINE__);
		Request request = { .msgId = HSVC_IPTVMGR_MSG_ALREADY_LATEST_VERSION };
		Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
		SAMGR_SendRequest((const Identity*)&id, &request, NULL);
		break;
	}

	case HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_FAILED: {
		printf("%s(), line:%d. HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_FAILED\n", __func__, __LINE__);
		Request request = { .msgId = HSVC_IPTVMGR_MSG_VERSION_UPDATE_FAILED };
		Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
		SAMGR_SendRequest((const Identity*)&id, &request, NULL);
		break;
	}

	default:
		break;
	}

	return ret;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	void *inst = NULL;
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	SAMGR_AddTopic(&topic);
	hccast_iptv_service_init();
	hccast_iptv_service_app_init(HCCAST_IPTV_APP_YT);
	inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
	hccast_iptv_app_init(inst, NULL, (hccast_iptv_notifier)IptvMgrEventProcess);

	g_IptvInst.updated = false;
	g_IptvInst.updateSessionId = INVALID_SESSION_ID;
	g_IptvInst.netMgrId.serviceId = INVALID_INDEX;
	g_IptvInst.avId.serviceId = INVALID_INDEX;
	g_IptvInst.avSessionId = INVALID_SESSION_ID;
	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_iptvMgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_iptvMgrService);
	hsvc_log(HSVC_LL_INFO, "Register IptvMgr Service");
}

SYSEX_SERVICE_INIT(Init);

#include <kernel/lib/console.h>

static int TestSetLogLevel(int argc, char *argv[])
{
	int logLevel = -1;
	hccast_iptv_app_config_st hccast_iptv_config = {0};
	void *inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
	hccast_iptv_config_get(inst, &hccast_iptv_config);
	printf("log level : %d", hccast_iptv_config.log_level);
	if (argc >= 2) {
		logLevel = atoi(argv[1]);
		hccast_iptv_config.log_level = logLevel;
		printf(" --> %d", hccast_iptv_config.log_level);
	}
	printf("\r\n");
	snprintf(hccast_iptv_config.service_addr, sizeof(hccast_iptv_config.service_addr), "");
	hccast_iptv_config_set(inst, &hccast_iptv_config);

	return 0;
}

CONSOLE_CMD(iptvmgr, NULL, NULL, CONSOLE_CMD_MODE_SELF, "iptvmgr entry")
CONSOLE_CMD(setloglevel, "iptvmgr", TestSetLogLevel, CONSOLE_CMD_MODE_SELF, "set log level <0 - 7> (HSVC_LL_WARNING 2, HSVC_LL_NOTICE 3, HSVC_LL_DEBUG 5)")

#ifdef CONFIG_HSVC_IPTVMGR_CMDS
static int32_t g_sessionId;

#include <hsvc_net_mgr.h>
static int ActiveTest(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = { 0 };
	request.msgId = HSVC_NETMGR_MSG_ACTIVE_DEVICE;
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);
	return 0;
}
static int IptvMgrConnectWifi(int argc, char *argv[])
{
	ActiveTest();
	Identity id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	HsvcNetMgrWifiConnectReq *req = malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	strcpy(req->ssid, "中文测试");
	strcpy(req->pwd, "steed2018");
	req->autoConnect = true;
	req->encryptMode = HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2;
	Request request = {
		.msgId = HSVC_NETMGR_MSG_CONNECT,
		.len = sizeof(*req),
		.data = (void *)req,
	};
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);
	return 0;
}

static void IptvMgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcIptvMgrNotifyTopic *notify = (HsvcIptvMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_SUCCESS:
		printf("[Notify get cate items success]\r\n");
		for (unsigned int r = 0; r < notify->cateItems.regionCnt; r++) {
			HsvcIptvMgrRegion *region = &notify->cateItems.regions[r];
			printf("region : %s, cateCnt : %u\r\n", region->reg, region->cateCnt);
			for (unsigned int c = 0; c < region->cateCnt; c++) {
				HsvcIptvMgrCategory *cate = &region->cates[c];
				printf("  cate : %s, channelCnt : %u\r\n", cate->name, cate->channelCnt);
				for (unsigned int ch = 0; ch < cate->channelCnt; ch++) {
					printf("    id : %s, name : %s\r\n", cate->channels[ch].id, cate->channels[ch].name);
				}
			}
		}
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_FAIL:
		printf("[Notify get cate items fail]\r\n");
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_SUCCESS:
		printf("[Notify get search av items success]\r\n");
		printf("totalNum : %d\r\n", notify->searchAVItems.totalNum);
		for (unsigned int i = 0; i < notify->searchAVItems.num; i++) {
			printf("title : %s, duration : %s, avType : %d, index : %d, viewCount : %ld\r\n", \
			notify->searchAVItems.AVItems[i].title, notify->searchAVItems.AVItems[i].duration, \
			notify->searchAVItems.AVItems[i].avType, notify->searchAVItems.AVItems[i].index, notify->searchAVItems.AVItems[i].viewCount);
		}
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_SUCCESS:
		printf("[Notify get av items success]\r\n");
		printf("totalNum : %d\r\n", notify->cateAVItems.totalNum);
		for (unsigned int i = 0; i < notify->cateAVItems.num; i++) {
			printf("title : %s, duration : %s, avType : %d, index : %d, viewCount : %ld\r\n", \
			notify->cateAVItems.AVItems[i].title, notify->cateAVItems.AVItems[i].duration, \
			notify->cateAVItems.AVItems[i].avType, notify->cateAVItems.AVItems[i].index, notify->cateAVItems.AVItems[i].viewCount);
		}
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS:
		printf("[Notify get av items success]\r\n");
		printf("totalNum : %d\r\n", notify->pageAVItems.totalNum);
		for (unsigned int i = 0; i < notify->pageAVItems.num; i++) {
			printf("title : %s, duration : %s, avType : %d, index : %d, viewCount : %ld\r\n", \
			notify->pageAVItems.AVItems[i].title, notify->pageAVItems.AVItems[i].duration, \
			notify->pageAVItems.AVItems[i].avType, notify->pageAVItems.AVItems[i].index, notify->pageAVItems.AVItems[i].viewCount);
		}
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_ABORT:
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_ABORT:
	case HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_ABORT:
		printf("[Notify get av items abort]\r\n");
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_FAIL:
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL:
	case HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL:
		printf("[Notify get av items fail]\r\n");
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_SUCCESS:
		printf("[Notify get av link success]\r\n");
		printf("url : %s\r\n", notify->avLink.url);
		printf("title : %s, duration : %s, avType : %d, index : %d, viewCount : %ld\r\n", \
		notify->avLink.AVItems.title, notify->avLink.AVItems.duration, \
		notify->avLink.AVItems.avType, notify->avLink.AVItems.index, notify->avLink.AVItems.viewCount);
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_ABORT:
		printf("[Notify get av link abort]\r\n");
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL:
		printf("[Notify get av link fail]\r\n");
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_THUMB_SUCCESS:
		printf("[Notify get thumb success]\r\n");
		printf("index : %d, size : %d\r\n", notify->thumbnail.index, notify->thumbnail.dataSize);
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_THUMB_ABORT:
		printf("[Notify get thumb abort]\r\n");
		break;

	case HSVC_IPTVMGR_NOTIFY_GET_THUMB_FAIL:
		printf("[Notify get thumb fail]\r\n");
		break;

	default:
		break;
	}
}

static int TestNotify(int argc, char *argv[])
{
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = IptvMgrNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);
	return 0;
}

static void OpenSessionRequestReceived(const Request *request, const Response *response)
{
	int ret = (int)response->data;
	if (ret < 0) {
		printf("[OpenSession Request Received] request process failed ret = %d\r\n", ret);
	} else {
		printf("[OpenSession Request Received] request process success\r\n");
	}
}

static int TestOpenSession(int argc, char *argv[])
{
	g_sessionId = SAMGR_CreateSession("iptv");
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_OPEN_SESSION,
		.len = 0,
		.data = NULL,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, OpenSessionRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[OpenSession SendRequest errCode = %d]\r\n", result);
	}

	return 0;
}

static int TestCloseSession(int argc, char *argv[])
{
	SAMGR_CloseSession(g_sessionId);
	return 0;
}

static void GetCateItemsRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
	printf("[downloading]\r\n");
}

static int TestGetCateItems(int argc, char *argv[])
{
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_CATE_ITEMS,
		.len = 0,
		.data = NULL,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetCateItemsRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[GetCateItems SendRequest errCode = %d]\r\n", result);
	}

	return 0;
}

static void GetSearchAVItemsRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
	printf("[downloading]\r\n");
}

static int TestGetSearchAVItems(int argc, char *argv[])
{
	if (argc != 3) {
		printf("%s <searchKey> <itemNumPerPage>\r\n", argv[0]);
		return -1;
	}
	HsvcIptvMgrGetSearchAVItemsReq *req = malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	req->itemNumPerPage = atoi(argv[2]);
	snprintf(req->searchKey, sizeof(req->searchKey), "%s", argv[1]);
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_SEARCH_AV_ITEMS,
		.len = sizeof(*req),
		.data = req,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetSearchAVItemsRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[GetSearchAVItems SendRequest errCode = %d]\r\n", result);
	}

	return 0;
}

static void GetCateAVItemsRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
	printf("[downloading]\r\n");
}

static int TestGetCateAVItems(int argc, char *argv[])
{
	if (argc != 3) {
		printf("%s <cateId> <itemNumPerPage>\r\n", argv[0]);
		return -1;
	}
	HsvcIptvMgrGetCateAVItemsReq *req = (HsvcIptvMgrGetCateAVItemsReq *)malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	snprintf(req->cateId, sizeof(req->cateId), "%s", argv[1]);
	req->itemNumPerPage = atoi(argv[2]);
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_CATE_AV_ITEMS,
		.len = sizeof(*req),
		.data = req,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetCateAVItemsRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void GetPageAVItemsRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
}

static int TestGetPageAVItems(int argc, char *argv[])
{
	if (argc != 2) {
		printf("%s <direction>\r\n", argv[0]);
		return -1;
	}
	HsvcIptvMgrGetPageAVItemsReq *req = (HsvcIptvMgrGetPageAVItemsReq *)malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	req->direction = atoi(argv[1]);;
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_PAGE_AV_ITEMS,
		.len = sizeof(*req),
		.data = req,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetPageAVItemsRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void GetAbortRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
}

static int TestGetAbort(int argc, char *argv[])
{
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_ABORT,
		.len = 0,
		.data = NULL,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetAbortRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void GetAVLinkRequestReceived(const Request *request, const Response *response)
{
	void *resp = response->data;
	printf("[%s]\r\n", __func__);
	if (resp == NULL) {
		printf("[downloading]\r\n");
	} else {
		int ret = (int)resp;
		if (ret == -1)
			printf("[parameter error]\r\n");
	}
}

static int TestGetAVLink(int argc, char *argv[])
{
	if (argc != 2) {
		printf("%s <index>\r\n", argv[0]);
		return -1;
	}
	HsvcIptvMgrGetAVLinkReq *req = (HsvcIptvMgrGetAVLinkReq *)malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	req->index = atoi(argv[1]);
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_AV_LINK,
		.len = sizeof(*req),
		.data = req,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetAVLinkRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void GetThumbRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
}

static int TestGetThumb(int argc, char *argv[])
{
	if (argc != 2) {
		printf("%s <index>\r\n", argv[0]);
		return -1;
	}
	HsvcIptvMgrGetThumbReq *req = (HsvcIptvMgrGetThumbReq *)malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	req->index = atoi(argv[1]);
	req->thumbType = HSVC_IPTVMGR_THUMB_DEFAULT;
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_THUMB,
		.len = sizeof(*req),
		.data = req,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetThumbRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void GetThumbAbortAllRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
}

static int TestGetThumbAbortAll(int argc, char *argv[])
{
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_THUMB_ABORT_ALL,
		.len = 0,
		.data = NULL,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetThumbAbortAllRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void GetConfigRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
	HsvcIptvMgrGetConfigResp *resp = (HsvcIptvMgrGetConfigResp *)response->data;
	if (resp) {
		printf("region : %s, qualityType : %d\r\n", resp->region, resp->qualityType);
	}
}

static int TestGetConfig(int argc, char *argv[])
{
	Request request = {
		.msgId = HSVC_IPTVMGR_MSG_GET_CONFIG,
		.len = 0,
		.data = NULL,
		.msgValue = g_sessionId
	};

	Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
	int result = SAMGR_SendRequest((const Identity*)&id, &request, GetConfigRequestReceived);
	if (result != EC_SUCCESS) {
		printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
	}

	return 0;
}

static void SetConfigRequestReceived(const Request *request, const Response *response)
{
	printf("[%s]\r\n", __func__);
}

static int TestSetConfig(int argc, char *argv[])
{
	if (argc == 1) {
		printf("%s <region> <qualityType>\r\n", argv[0]);
		return -1;
	}
	if (argc >= 2) {
		char *region = malloc(8);
		Request request = {
			.msgId = HSVC_IPTVMGR_MSG_SET_REGION,
			.len = 8,
			.data = region,
			.msgValue = g_sessionId
		};
		strcpy(region, argv[1]);

		Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
		int result = SAMGR_SendRequest((const Identity*)&id, &request, SetConfigRequestReceived);
		if (result != EC_SUCCESS) {
			printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
		}
	}
	if (argc >= 3) {
		HsvcIptvMgrSetQualityTypeReq *req = (HsvcIptvMgrSetQualityTypeReq *)malloc(sizeof(*req));
		req->qualityType = atoi(argv[2]);
		Request request = {
			.msgId = HSVC_IPTVMGR_MSG_SET_QUALITY_TYPE,
			.len = sizeof(*req),
			.data = req,
			.msgValue = g_sessionId
		};

		Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
		int result = SAMGR_SendRequest((const Identity*)&id, &request, NULL);
		if (result != EC_SUCCESS) {
			printf("[%s SendRequest errCode = %d]\r\n", __func__, result);
		}
	}

	return 0;
}

static int TestSetApiKey(int argc, char *argv[])
{
	hccast_iptv_app_config_st hccast_iptv_config = {0};
	void *inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
	hccast_iptv_config_get(inst, &hccast_iptv_config);
	if (argc >= 2) {
		snprintf(hccast_iptv_config.api_key, sizeof(hccast_iptv_config.api_key), "%s", argv[1]);
		printf("set api key: %s\r\n", hccast_iptv_config.api_key);
	}
	snprintf(hccast_iptv_config.service_addr, sizeof(hccast_iptv_config.service_addr), "");
	hccast_iptv_config_set(inst, &hccast_iptv_config);

	return 0;
}

CONSOLE_CMD(notify, "iptvmgr", TestNotify, CONSOLE_CMD_MODE_SELF, "setup notify listening")
CONSOLE_CMD(opensession, "iptvmgr", TestOpenSession, CONSOLE_CMD_MODE_SELF, "open session test")
CONSOLE_CMD(closesession, "iptvmgr", TestCloseSession, CONSOLE_CMD_MODE_SELF, "close session test")
CONSOLE_CMD(getcateitems, "iptvmgr", TestGetCateItems, CONSOLE_CMD_MODE_SELF, "get cate items test")
CONSOLE_CMD(getsearchavitems, "iptvmgr", TestGetSearchAVItems, CONSOLE_CMD_MODE_SELF, "get search av items test")
CONSOLE_CMD(getcateavitems, "iptvmgr", TestGetCateAVItems, CONSOLE_CMD_MODE_SELF, "get cate av items test")
CONSOLE_CMD(getpageavitems, "iptvmgr", TestGetPageAVItems, CONSOLE_CMD_MODE_SELF, "get page av items test")
CONSOLE_CMD(getabort, "iptvmgr", TestGetAbort, CONSOLE_CMD_MODE_SELF, "get abort")
CONSOLE_CMD(getavlink, "iptvmgr", TestGetAVLink, CONSOLE_CMD_MODE_SELF, "get av link")
CONSOLE_CMD(getthumb, "iptvmgr", TestGetThumb, CONSOLE_CMD_MODE_SELF, "get thumb")
CONSOLE_CMD(getthumbabortall, "iptvmgr", TestGetThumbAbortAll, CONSOLE_CMD_MODE_SELF, "get thumb abort all")
CONSOLE_CMD(connectwifi, "iptvmgr", IptvMgrConnectWifi, CONSOLE_CMD_MODE_SELF, "connect wifi 中文测试")
CONSOLE_CMD(getconfig, "iptvmgr", TestGetConfig, CONSOLE_CMD_MODE_SELF, "get config <region> <qualityType>")
CONSOLE_CMD(setconfig, "iptvmgr", TestSetConfig, CONSOLE_CMD_MODE_SELF, "set config <region> <qualityType>")
CONSOLE_CMD(setapikey, "iptvmgr", TestSetApiKey, CONSOLE_CMD_MODE_SELF, "set api key")
#endif
