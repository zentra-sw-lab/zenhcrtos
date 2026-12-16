/**
 * @file
 * @brief				Hichip Iptv Manager Service
 * @par Copyright(c):	Hichip Semiconductor (c) 2023
 */

#ifndef __HSVC_IPTVMGR_H__
#define __HSVC_IPTVMGR_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_IPTVMGR_SERVICE "IptvMgr"

#define HSVC_IPTVMGR_NAME_MAX_LEN  64
#define HSVC_IPTVMGR_REG_MAX_LEN   8

typedef enum {
	HSVC_IPTVMGR_MSG_OPEN_SESSION,
	HSVC_IPTVMGR_MSG_GET_CATE_ITEMS,
	HSVC_IPTVMGR_MSG_GET_SEARCH_AV_ITEMS,
	HSVC_IPTVMGR_MSG_GET_CATE_AV_ITEMS,
	HSVC_IPTVMGR_MSG_GET_PAGE_AV_ITEMS,
	HSVC_IPTVMGR_MSG_GET_THUMB,
	HSVC_IPTVMGR_MSG_GET_THUMB_ABORT_ALL,
	HSVC_IPTVMGR_MSG_GET_AV_LINK,
	HSVC_IPTVMGR_MSG_GET_ABORT,
	HSVC_IPTVMGR_MSG_GET_CONFIG,
	HSVC_IPTVMGR_MSG_SET_REGION,
	HSVC_IPTVMGR_MSG_SET_QUALITY_TYPE,
	HSVC_IPTVMGR_MSG_IS_DEMO,
	HSVC_IPTVMGR_MSG_FACTORY_RESET,
	HSVC_IPTVMGR_MSG_VERSION_UPDATE_SUCCESS,
	HSVC_IPTVMGR_MSG_VERSION_UPDATE_FAILED,
	HSVC_IPTVMGR_MSG_ALREADY_LATEST_VERSION,
} HsvcIptvMgrMsgType;

typedef enum {
	HSVC_IPTVMGR_THUMB_DEFAULT, // 120 * 90
	HSVC_IPTVMGR_THUMB_MEDIUM,
	HSVC_IPTVMGR_THUMB_HIGH,
	HSVC_IPTVMGR_THUMB_STANDARD,
	HSVC_IPTVMGR_THUMB_MAXRES,
} HsvcIptvMgrThumbType;

typedef enum {
	HSVC_IPTVMGR_QUALITY_480P,
	HSVC_IPTVMGR_QUALITY_720P,
	HSVC_IPTVMGR_QUALITY_1080P,
} HsvcIptvMgrQualityType;

typedef enum {
	HSVC_IPTVMGR_PAGE_CURR,
	HSVC_IPTVMGR_PAGE_PREV,
	HSVC_IPTVMGR_PAGE_NEXT,
} HsvcIptvMgrPageDirection;

typedef enum {
	HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_ABORT,
	HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_FAIL,
	HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_ABORT,
	HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL,
	HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_ABORT,
	HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_FAIL,
	HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_ABORT,
	HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL,
	HSVC_IPTVMGR_NOTIFY_GET_THUMB_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_GET_THUMB_ABORT,
	HSVC_IPTVMGR_NOTIFY_GET_THUMB_FAIL,
	HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_ABORT,
	HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL,
	HSVC_IPTVMGR_NOTIFY_INVALID_CERT,
	HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_SUCCESS,
	HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_FAILED,
} HsvcIptvMgrNotifyType;

typedef struct {
	char id[HSVC_IPTVMGR_NAME_MAX_LEN];
	char name[HSVC_IPTVMGR_NAME_MAX_LEN];
} HsvcIptvMgrChannel;

typedef struct {
	char name[HSVC_IPTVMGR_NAME_MAX_LEN];
	HsvcIptvMgrChannel *channels;
	uint32_t channelCnt;
} HsvcIptvMgrCategory;

typedef struct {
	char reg[HSVC_IPTVMGR_REG_MAX_LEN];
	HsvcIptvMgrCategory *cates;
	uint32_t cateCnt;
} HsvcIptvMgrRegion;

typedef struct {
	char avType; // 0: vod, 1: live
	char title[128];
	char duration[32];
	unsigned int index;
	unsigned long viewCount;
} HsvcIptvMgrAVItem;

typedef struct {
	/*
	 * Note: This structure uses a "Flat Allocation" model for efficient IPC transmission.
	 * All pointers (regions, cats, channels) point to addresses within the SINGLE memory block
	 * allocated for the notification message.
	 *
	 * Therefore, the receiver only needs to free the root pointer (the NotifyTopic or this struct's container),
	 * and DOES NOT need to recursively free 'regions', 'cats', or 'channels'.
	 */
	uint32_t regionCnt;
	HsvcIptvMgrRegion *regions;
} HsvcIptvMgrGetCateItemsResp;

typedef struct {
	char searchKey[256];
	unsigned int itemNumPerPage; // 1 - 10
} HsvcIptvMgrGetSearchAVItemsReq;

typedef struct {
	unsigned int num;
	unsigned int totalNum;
	uint8_t isEnd;
	HsvcIptvMgrAVItem AVItems[0];
} HsvcIptvMgrGetSearchAVItemsResp;

typedef struct {
	char cateId[64];
	unsigned int itemNumPerPage; // 1 - 10
} HsvcIptvMgrGetCateAVItemsReq;

typedef struct {
	unsigned int num;
	unsigned int totalNum;
	uint8_t isEnd;
	HsvcIptvMgrAVItem AVItems[0];
} HsvcIptvMgrGetCateAVItemsResp;

typedef struct {
	HsvcIptvMgrPageDirection direction;
} HsvcIptvMgrGetPageAVItemsReq;

typedef struct {
	unsigned int num;
	unsigned int totalNum;
	uint8_t isEnd;
	HsvcIptvMgrAVItem AVItems[0];
} HsvcIptvMgrGetPageAVItemsResp;

typedef struct {
	unsigned int index;
	HsvcIptvMgrThumbType thumbType;
} HsvcIptvMgrGetThumbReq;

typedef struct {
	unsigned int index;
	unsigned int dataSize;
	unsigned int width;
	unsigned int height;
	char data[0];
} HsvcIptvMgrGetThumbResp;

typedef struct {
	unsigned int index;
} HsvcIptvMgrGetAVLinkReq;

typedef struct {
	char url[3072];
	HsvcIptvMgrAVItem AVItems;
} HsvcIptvMgrGetAVLinkResp;

typedef struct {
	char region[8];
	HsvcIptvMgrQualityType qualityType;
} HsvcIptvMgrGetConfigResp;

typedef struct {
	char region[8];
} HsvcIptvMgrSetRegionReq;

typedef struct {
	HsvcIptvMgrQualityType qualityType;
} HsvcIptvMgrSetQualityTypeReq;

typedef struct {
	int32_t sessionId;
	HsvcIptvMgrNotifyType notifyType;
	union {
		HsvcIptvMgrGetAVLinkResp avLink;
		HsvcIptvMgrGetThumbResp thumbnail;
		HsvcIptvMgrGetCateItemsResp cateItems;
		HsvcIptvMgrGetCateAVItemsResp cateAVItems;
		HsvcIptvMgrGetPageAVItemsResp pageAVItems;
		HsvcIptvMgrGetSearchAVItemsResp searchAVItems;
	};
} HsvcIptvMgrNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif
